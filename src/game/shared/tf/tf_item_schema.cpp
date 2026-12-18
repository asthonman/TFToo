//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: 
//
// $NoKeywords: $
//=============================================================================//

#include "cbase.h"
#include "game_item_schema.h"
#include "schemainitutils.h"
#include "tf_shareddefs.h"
#include "tf_item_tools.h"
#include "in_buttons.h"
#include "econ_holidays.h"
#include "tf_quest_map.h"
#include "tf_quest_map_node.h"
#include "econ_quests.h"
#include "econ_paintkit.h"
#include "newitemdefinitions.h"

	#include "econ_item_system.h"
	#include "tf_quest_restriction.h"
	#include "engine/IEngineSound.h"

	extern ISoundEmitterSystemBase *soundemitterbase;

#ifdef CLIENT_DLL
	#include "materialsystem/itexturecompositor.h"
#endif

extern const char *s_pszMatchGroups[];

//-----------------------------------------------------------------------------
// All-class cosmetics only equip on Madcap through Guard Dog when every
// region they take is a hat, medal, disconnected floating item, or flair.
// A shirt that also takes a hat does not qualify, and neither does a weapon
// with no region (the passtime jack is one of those). Taunts are not copied
// here. After the scene list loads, a class gets one only if its model has
// the sequence that scene will play.
//-----------------------------------------------------------------------------
static bool CustomClassMayEquipAllClassItem( const CTFItemDefinition *pDef )
{
	if ( !pDef )
		return false;

	const int iSlot = pDef->GetDefaultLoadoutSlot();
	if ( iSlot >= LOADOUT_POSITION_TAUNT && iSlot <= LOADOUT_POSITION_TAUNT8 )
		return false;

	CEconItemSchema *pSchema = GetItemSchema();
	if ( !pSchema )
		return false;

	const equip_region_mask_t unAllowed =
		pSchema->GetEquipRegionBitMaskByName( "hat" )
		| pSchema->GetEquipRegionBitMaskByName( "medal" )
		| pSchema->GetEquipRegionBitMaskByName( "disconnected_floating_item" )
		| pSchema->GetEquipRegionBitMaskByName( "flair" );

	const equip_region_mask_t unMask = pDef->GetEquipRegionMask();
	return unMask != 0 && ( unMask & ~unAllowed ) == 0;
}

// For a particular set of KeyValues, ensure that all of the one-level-deep subkeys are a subset of the values in testKeys.
// This ensures that there are no typos in the keynames. 
static bool ValidateKeysAreSubset( KeyValues* kv, const CUtlVector<const char *>& testKeys, CUtlVector<CUtlString> *pVecErrors )
{
	int numTestEntries = testKeys.Count();
	Assert(numTestEntries >= 0);
	if (numTestEntries == 0) 
		return true;

	// This currently is inefficient, it's O(len(_keyvalues) * len(_testKeys)). It could easily be made faster for large N, but for small lengths
	// cache dominates. It also has the nice property that it will show up on the profiler if it's a problem.
	for ( KeyValues *pKey = kv->GetFirstSubKey(); pKey; pKey = pKey->GetNextKey() )
	{
		bool matchAny = false;
		const char* testVal = pKey->GetName();

		for ( auto it = testKeys.begin(); it != testKeys.end(); ++it ) {
			if (0 == V_stricmp((*it), testVal)) {
				matchAny = true;
				break;
			}
		}

		if (!matchAny) 
		{
			if (pVecErrors) 
			{
				CUtlString choices(CFmtStr("Unexpected key '%s', expected one of: ", testVal));
				int numTestEntriesLessOne = numTestEntries - 1;
				for (int i = 0; i < numTestEntriesLessOne; ++i) 
				{
					choices.Append(CFmtStr("\"%s\", ", testKeys[i]));
				}

				choices.Append(CFmtStr("\"%s\".", testKeys[numTestEntriesLessOne]));
				pVecErrors->AddToTail(choices);
			}

			return false;
		}
	}

	return true;
}

template < typename ReturnType, typename DefIndexType >
ReturnType* GetDefinitionByDefIndex( const CUtlMap< DefIndexType, ReturnType* >& map, DefIndexType defindex )
{
	auto idx = map.Find( defindex );
	if ( idx == map.InvalidIndex() )
		return NULL;

	return map[ idx ];
}

template < typename ReturnType, typename DefIndexType >
const ReturnType* GetDefinitionByDefIndex( const CUtlMap< DefIndexType, const ReturnType* >& map, DefIndexType defindex )
{
	auto idx = map.Find( defindex );
	if ( idx == map.InvalidIndex() )
		return NULL;

	return map[ idx ];
}

bool SchemaMMGroup_t::IsCategoryValid() const
{
	FOR_EACH_VEC( m_vecModes, i )
	{
		if ( m_vecModes[i]->PassesRestrictions() )
			return true;
	}

	return false;
}

//-----------------------------------------------------------------------------
// Purpose: Returns true if the vector contains a set of items that matches the inputs for this recipe
//			Note it will fail if the vector contains extra items that aren't needed.
//
//-----------------------------------------------------------------------------
bool CTFCraftingRecipeDefinition::ItemListMatchesInputs( CUtlVector<CEconItem*> *vecCraftingItems, KeyValues *out_pkvCraftParams, bool bIgnoreSlop, CUtlVector<uint64> *vecChosenItems ) const
{
	VPROF_BUDGET( "CTFCraftingRecipeDefinition::ItemListMatchesInputs()", VPROF_BUDGETGROUP_STEAM );

	CUtlVector<CEconItem*> vecTmp;
	vecTmp = *vecCraftingItems;

	int hack_iForcedClass = -1,
		hack_iForcedSlot = LOADOUT_POSITION_INVALID;
	const CEconItemSetDefinition *hack_pForcedItemSetDef = NULL;

	int *iForcedClass = NULL,
		*iForcedSlot = NULL;
	const CEconItemSetDefinition **ppForcedItemSetDef = NULL;

	if ( out_pkvCraftParams )
	{
		iForcedClass = &hack_iForcedClass;
		iForcedSlot = &hack_iForcedSlot;
		ppForcedItemSetDef = &hack_pForcedItemSetDef;
	}

	// If we require all items to be used by the same class, find the matching classes for all items
	CBitVec<LOADOUT_COUNT> iCUForAllItems;
	if ( m_bRequiresAllSameClass )
	{
		iCUForAllItems.SetAll();
		for ( int iVC = 0; iVC < vecCraftingItems->Count(); iVC++ )
		{
			const CTFItemDefinition *pDef = GetItemSchema()->GetTFItemDefinition( vecCraftingItems->Element(iVC)->GetDefinitionIndex() );
			const CBitVec<LOADOUT_COUNT> *pDefCU = pDef->GetClassUsability();
			if ( pDefCU )
			{
				iCUForAllItems.And( *pDefCU, &iCUForAllItems );
			}
		}

		// If we didn't find a single class that all items can be used by, we're done
		if ( iCUForAllItems.IsAllClear() )
			return false;
	}

	CBitVec<LOADOUT_COUNT> bvSlotCoverage;
	bvSlotCoverage.SetAll();

	for ( int i = 0; i < m_InputItemsCriteria.Count(); i++ )
	{
		int32 iDefFound = -1;

		// Find the required count of each item
		for ( int iItem = 0; iItem < vecTmp.Count(); iItem++ )
		{
			CTFItemDefinition *pItemDef = GetItemSchema()->GetTFItemDefinition( vecTmp[iItem]->GetDefinitionIndex() );
			if ( m_InputItemsCriteria[i].BEvaluate( pItemDef ) )
			{
				if ( m_bRequiresAllSameSlot )
				{
					CBitVec<LOADOUT_COUNT> bvSlots;
					pItemDef->FilloutSlotUsage( &bvSlots );
					bvSlotCoverage.And( bvSlots, &bvSlotCoverage );

					// If we have no slots that are used by all our weapons, we're done
					if ( bvSlotCoverage.IsAllClear() )
						return false;
				}

				if ( iForcedClass && m_iCacheClassUsageForOutputFromItem == i )
				{
					// If the item def has a class_token_id key, we use that. Otherwise, we find a class that uses it.
					const char *pszToken = pItemDef->GetClassToken();
					if ( pszToken && pszToken[0] )
					{
						*iForcedClass = StringFieldToInt( pszToken, GetItemSchema()->GetClassUsabilityStrings() );
					}
					else if ( *iForcedClass == -1 )
					{
						const CBitVec<LOADOUT_COUNT> *pCU;
						if ( m_bRequiresAllSameClass )
						{
							// We need to find the first class that can use all the items
							pCU = &iCUForAllItems;
						}
						else
						{
							pCU = pItemDef->GetClassUsability();
						}

						// Find the first class
						if ( pCU )
						{
							for ( int iCU = 0; iCU < LOADOUT_COUNT; iCU++ )
							{
								if ( pCU->IsBitSet(iCU) )
								{
									*iForcedClass = iCU;
									break;
								}
							}
						}

						// If we need to be the same class, but couldn't find a common class across the items, we're done.
						if ( m_bRequiresAllSameClass && *iForcedClass == -1 )
							return false;
					}
				}

				if ( ppForcedItemSetDef && m_iCacheSetForOutputFromItem == i )
				{
					// If they've passed in a set item, remember it's set index

					// Abort if they somehow have an item here that doesn't have a set index
					const CEconItemSetDefinition *pItemSetDef = pItemDef->GetItemSetDefinition();
					if ( !pItemSetDef )
						return false;

					*ppForcedItemSetDef = pItemSetDef;
				}

				if ( iForcedSlot && m_iCacheSlotUsageForOutputFromItem == i )
				{
					// If the item def has a slot_token_id key, we use that. Otherwise, we find the first class that uses it.
					const char *pszToken = pItemDef->GetSlotToken();
					if ( pszToken && pszToken[0] )
					{
						*iForcedSlot = StringFieldToInt( pszToken, GetItemSchema()->GetLoadoutStrings( EQUIP_TYPE_CLASS ) );
					}
					else if ( *iForcedSlot == LOADOUT_POSITION_INVALID )
					{
						// If we have a forced class, we find the slot that class uses. Otherwise, we find the first slot used.
						if ( iForcedClass )
						{
							*iForcedSlot = pItemDef->GetLoadoutSlot( *iForcedClass );
						}
						else
						{
							*iForcedSlot = pItemDef->GetLoadoutSlot( 0 );
						}
					}
				}

				// Matched. Remove the item and continue
				iDefFound = pItemDef->GetDefinitionIndex();

				if ( vecChosenItems )
				{
					vecChosenItems->AddToTail( vecTmp[iItem]->GetItemID() );
				}

				vecTmp.Remove(iItem);
				break;
			}
		}

		if ( iDefFound == -1 )
			return false;

		// If we want dupes of the above item, look for them
		int iDupes = (int)m_InputItemDupeCounts[i];
		if ( iDupes > 1 )
		{
			iDupes--;
			for ( int iItem = vecTmp.Count()-1; iItem >= 0; iItem-- )
			{
				if ( (int)vecTmp[iItem]->GetDefinitionIndex() == iDefFound )
				{
					vecTmp.Remove(iItem);
					iDupes--;
				}
			}

			if ( iDupes != 0 )
				return false;
		}
	}

	if ( out_pkvCraftParams )
	{
		out_pkvCraftParams->SetInt( "forced_class", hack_iForcedClass );
		out_pkvCraftParams->SetInt( "forced_slot", hack_iForcedSlot );

		if ( hack_pForcedItemSetDef )
		{
			out_pkvCraftParams->SetString( "forced_set_def_name", hack_pForcedItemSetDef->m_strName );
		}
	}

	// We've only matched if there aren't any leftover items, or we're ignoring slop
	return ( vecTmp.Count() == 0 || bIgnoreSlop );
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
bool CTFCraftingRecipeDefinition::CanMatchAgainstBackpack( CUtlVector<CEconItem*> *vecAllItems, CUtlVector<CEconItem*> vecItemsByClass[ LOADOUT_COUNT ], CUtlVector<CEconItem*> vecItemsBySlot[ CLASS_LOADOUT_POSITION_COUNT ], CUtlVector<uint64> *vecChosenItems ) const
{
	// If we require all the same class, examine the class lists individually
	if ( m_bRequiresAllSameClass )
	{
		for (int iClass = 0; iClass < CLASS_LOADOUT_POSITION_COUNT; iClass++ )
		{
			if ( !vecItemsByClass[iClass].Count() )
				continue;

			if ( CheckSubItemListAgainstBackpack( &vecItemsByClass[iClass], vecChosenItems ) )
				return true;
		}

		return false;
	}

	// If we require all the same slot, examine the slot lists individually
	if ( m_bRequiresAllSameSlot )
	{
		for (int iSlot = 0; iSlot < CLASS_LOADOUT_POSITION_COUNT; iSlot++ )
		{
			if ( !vecItemsBySlot[iSlot].Count() )
				continue;

			if ( CheckSubItemListAgainstBackpack( &vecItemsBySlot[iSlot], vecChosenItems ) )
				return true;
		}

		return false;
	}

	return CheckSubItemListAgainstBackpack( vecAllItems, vecChosenItems );
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
bool CTFCraftingRecipeDefinition::CheckSubItemListAgainstBackpack( CUtlVector<CEconItem*> *vecCraftingItems, CUtlVector<uint64> *vecChosenItems ) const
{
	CUtlVector<CEconItem*> vecTmp;
	vecTmp = *vecCraftingItems;

	CBitVec<LOADOUT_COUNT> bvSlotCoverage;
	bvSlotCoverage.SetAll();

	int iForcedClass = 0;
	int iForcedSlot = 0;

	for ( int i = 0; i < m_InputItemsCriteria.Count(); i++ )
	{
		int32 iDefFound = -1;

		// Find the required count of each item
		for ( int iItem = 0; iItem < vecTmp.Count(); iItem++ )
		{
			CTFItemDefinition *pItemDef = GetItemSchema()->GetTFItemDefinition( vecTmp[iItem]->GetDefinitionIndex() );
			if ( m_InputItemsCriteria[i].BEvaluate( pItemDef ) )
			{
				if ( m_iCacheClassUsageForOutputFromItem == i )
				{
					// If the item def has a class_token_id key, we use that. Otherwise, we find a class that uses it.
					const char *pszToken = pItemDef->GetClassToken();
					if ( pszToken && pszToken[0] )
					{
						iForcedClass = StringFieldToInt( pszToken, GetItemSchema()->GetClassUsabilityStrings() );
					}
					else if ( iForcedClass == -1 )
					{
						const CBitVec<LOADOUT_COUNT> *pCU;
						if ( m_bRequiresAllSameClass )
						{
							// We need to find the first class that can use all the items
							pCU = pItemDef->GetClassUsability();//&iCUForAllItems;
						}
						else
						{
							pCU = pItemDef->GetClassUsability();
						}

						// Find the first class
						if ( pCU )
						{
							for ( int iCU = 0; iCU < LOADOUT_COUNT; iCU++ )
							{
								if ( pCU->IsBitSet(iCU) )
								{
									iForcedClass = iCU;
									break;
								}
							}
						}

						// If we need to be the same class, but couldn't find a common class across the items, we're done.
						if ( m_bRequiresAllSameClass && iForcedClass == -1 )
							return false;
					}
				}

				if ( iForcedSlot && m_iCacheSlotUsageForOutputFromItem == i )
				{
					// If the item def has a slot_token_id key, we use that. Otherwise, we find the first class that uses it.
					const char *pszToken = pItemDef->GetSlotToken();
					if ( pszToken && pszToken[0] )
					{
						iForcedSlot = StringFieldToInt( pszToken, GetItemSchema()->GetLoadoutStrings( EQUIP_TYPE_CLASS ) );
					}
					else if ( iForcedSlot == LOADOUT_POSITION_INVALID )
					{
						// If we have a forced class, we find the slot that class uses. Otherwise, we find the first slot used.
						if ( iForcedClass )
						{
							iForcedSlot = pItemDef->GetLoadoutSlot( iForcedClass );
						}
						else
						{
							iForcedSlot = pItemDef->GetLoadoutSlot( 0 );
						}
					}
				}

				// Found a match.
				iDefFound = pItemDef->GetDefinitionIndex();
				bool bValidMatch = true;

				// If we want dupes of the above item, look for them before settling on this item.
				int iDupes = (int)m_InputItemDupeCounts[i];
				if ( iDupes > 1 )
				{
					CUtlVector<int> vecDupeItems;

					// We've already found one of the items.
					iDupes--;
					for ( int iDupeItem = vecTmp.Count()-1; iDupeItem >= 0 && iDupes > 0; iDupeItem-- )
					{
						// Ignore the item we first found
						if ( iDupeItem == iItem )
							continue;

						if ( (int)vecTmp[iDupeItem]->GetDefinitionIndex() == iDefFound )
						{
							vecDupeItems.AddToTail( iDupeItem );
							iDupes--;
						}
					}

					bValidMatch = (iDupes == 0);
					if ( bValidMatch )
					{
						// We found all the dupes we wanted, so remove them all
						FOR_EACH_VEC( vecDupeItems, iDupeItem )
						{
							if ( vecChosenItems )
							{
								vecChosenItems->AddToTail( vecTmp[ vecDupeItems[iDupeItem] ]->GetItemID() );
							}
							vecTmp.Remove( vecDupeItems[iDupeItem] );
						}
					}
				}

				if ( bValidMatch )
				{
					if ( vecChosenItems )
					{
						vecChosenItems->AddToTail( vecTmp[iItem]->GetItemID() );
					}
					vecTmp.Remove(iItem);
					break;
				}
			}
		}

		if ( iDefFound == -1 )
			return false;
	}

	return true;
}


//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
static char *DupPerClassString( const char *psz )
{
	if ( !psz || !psz[0] )
		return NULL;

	const int nLength = V_strlen( psz ) + 1;
	char *pszOut = new char[ nLength ];
	V_strncpy( pszOut, psz, nLength );
	return pszOut;
}

// Every non-NULL entry is a string this function allocated. Slots used to
// alias each other, and the old code freed them with delete instead of
// delete[]. That corrupted the heap, and the Madcap/Chemist slots (allocated
// last) were the ones that faulted in UpdateModelToClass.
static void FreePerClassStrings( const char *(&outputArray)[LOADOUT_COUNT] )
{
	for ( int i = 0; i < LOADOUT_COUNT; ++i )
	{
		const char *psz = outputArray[i];
		if ( !psz )
			continue;

		for ( int j = i; j < LOADOUT_COUNT; ++j )
		{
			if ( outputArray[j] == psz )
				outputArray[j] = NULL;
		}

		delete[] const_cast<char *>( psz );
	}
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
static void InitPerClassStringArray( KeyValues *pPerClassData, const char *(&outputArray)[LOADOUT_COUNT] )
{
	if ( !pPerClassData )
		return;

	FreePerClassStrings( outputArray );

	const char* pszBaseName = pPerClassData->GetString( "basename", NULL );

	for ( int i = TF_FIRST_NORMAL_CLASS; i < TF_LAST_NORMAL_CLASS; i++ )
	{
		char* pszOut = NULL;

		CUtlString strClassString( pPerClassData->GetString( GetItemSchema()->GetClassUsabilityStrings()[i], NULL ) );

		// If there's a class specific string defined, use that
		if ( !strClassString.IsEmpty() )
		{
			pszOut = DupPerClassString( strClassString.Get() );
		}
		else if ( pszBaseName )
		{
			// If we have a basename specified, use that to construct our class-specific string
			// ( ex. models/badge_%s.mdl turns into models/badge_scout.mdl, etc. )

			// So this is fun.  ClassUsabilityStrings refers to the "Demoman", but the vast majority of his models are whatever_demo.mdl
			// The RIGHT fix would be to either: 
			//		1) change all the model and content files to whatever_demoman.mdl
			//		2) fixup the schema so every reference to "demoman" is changed to "demo" and update GetClassUsabilityStrings
			//				and fix everything that breaks
			// But we're not doing that right now.  If this class is the TF_CLASS_DEMOMAN, just force "demo"
			// Custom classes wear a donor body, so they use that class's mesh
			// instead of a path that was never authored (items/Chemist/...).
			const int iModelClass = TF_DisplayModelDonorClass( i );
			const char *pszToken = "scout";
			if ( iModelClass >= 0 && iModelClass < LOADOUT_COUNT )
			{
				const char *pszClassToken = GetItemSchema()->GetClassUsabilityStrings()[iModelClass];
				if ( pszClassToken && pszClassToken[0] )
					pszToken = pszClassToken;
			}

			CFmtStr fmtStr;
			if ( iModelClass == TF_CLASS_DEMOMAN )
			{
				fmtStr.sprintf( pszBaseName, "demo", "demo", "demo" );
			}
			else
			{
				fmtStr.sprintf( pszBaseName, pszToken, pszToken, pszToken );
			}

			pszOut = DupPerClassString( fmtStr.Get() );
		}

		outputArray[i] = pszOut;
	}

	// Class 0 is not a player. Give it its own copy of the first real mesh.
	// Aliasing this to another slot is what left a dangling pointer after the
	// next pass freed that slot.
	if ( outputArray[0] == NULL )
	{
		for ( int i = TF_FIRST_NORMAL_CLASS; i < TF_LAST_NORMAL_CLASS; ++i )
		{
			if ( outputArray[i] && outputArray[i][0] )
			{
				outputArray[0] = DupPerClassString( outputArray[i] );
				break;
			}
		}
	}
}


//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
static bool InitPerClassStringVectorArray( KeyValues *pPerClassData, CUtlVector< const char * > (&outputArray)[LOADOUT_COUNT], CUtlVector<CUtlString>* pVecErrors )
{
	if ( pPerClassData )
	{
		if ( !ValidateKeysAreSubset( pPerClassData, GetItemSchema()->GetClassUsabilityStrings(), pVecErrors ) )
		{
			return false;
		}

		for ( int i = 1; i < LOADOUT_COUNT; i++ )
		{
			KeyValues *pClassKey = pPerClassData->FindKey( GetItemSchema()->GetClassUsabilityStrings()[i] );
			if ( pClassKey )
			{
				// check single line case
				const char *pszValue = pClassKey->GetString();
				if ( pszValue && *pszValue )
				{
					outputArray[i].AddToTail( pszValue );
				}
				
				// check multi line case
				FOR_EACH_SUBKEY( pClassKey, pValueKey )
				{
					pszValue = pValueKey->GetString();
					if ( pszValue && *pszValue )
					{
						outputArray[i].AddToTail( pszValue );
					}
				}
			}
		}
	}

	return true;
}


//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
CRandomChanceString::CRandomChanceString()
{
	m_unTotalChance = 0;
}


//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
void CRandomChanceString::AddString( const char *pszString, int nChance )
{
	Assert( nChance > 0 );
	std::pair< const char *, int > toAdd( pszString, nChance );
	m_vecChoices.AddToTail( toAdd );
	m_unTotalChance += nChance;
}


//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
const char *CRandomChanceString::GetRandomString() const
{
	int nRandomRoll = RandomInt( 1, m_unTotalChance );
	int nStartWindow = 0;
	FOR_EACH_VEC( m_vecChoices, i )
	{
		int nEndWindow = nStartWindow + m_vecChoices[i].second;
		if ( nRandomRoll > nStartWindow && nRandomRoll <= nEndWindow )
		{
			return m_vecChoices[i].first;
		}
		nStartWindow = nEndWindow;
	}

	return NULL;
}


//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
static bool ParseRandomChanceStringFromKV( KeyValues *pClassKey, CRandomChanceString *pOut )
{
	Assert( pClassKey );
	Assert( pOut );

	// check single line case
	const char *pszName = pClassKey->GetString();
	if ( pszName && *pszName )
	{
		// there's only one choice
		pOut->AddString( pszName, 1 );
	}
	else
	{
		// check multi line case
		FOR_EACH_SUBKEY( pClassKey, pValueKey )
		{
			const char *pszChoice = pValueKey->GetName();
			int nChance = pValueKey->GetInt();
			if ( pszChoice && *pszChoice && nChance > 0 )
			{
				pOut->AddString( pszChoice, nChance );
			}
		}
	}

	return true;
}


//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
bool InitPerClassRandomChanceStringArray( KeyValues *pPerClassData, CRandomChanceString (&outputArray)[LOADOUT_COUNT], CUtlVector<CUtlString>* pVecErrors )
{
	if ( pPerClassData )
	{
		if ( !ValidateKeysAreSubset( pPerClassData, GetItemSchema()->GetClassUsabilityStrings(), pVecErrors ) )
		{
			return false;
		}

		for ( int i = 0; i < LOADOUT_COUNT; i++ )
		{
			KeyValues *pClassKey = pPerClassData->FindKey( GetItemSchema()->GetClassUsabilityStrings()[i] );
			if ( pClassKey )
			{
				ParseRandomChanceStringFromKV( pClassKey, &outputArray[i] );
			}
		}
	}

	return true;
}


CTFTauntInfo::CTFTauntInfo()
{
	for ( int i=0; i<LOADOUT_COUNT; ++i )
	{
		m_pszProp[i] = NULL;
		m_pszPropIntroScene[i] = NULL;
		m_pszPropOutroScene[i] = NULL;
	}

	m_pszParticleAttachment = NULL;

	m_flTauntSeparationForwardDistance = 0;
	m_flTauntSeparationRightDistance = 0;
	m_flMinTauntTime = 2.f;
	m_bIsPartnerTaunt = false;
	m_bStopTauntIfMoved = false;

	m_nFOV = 0;
	m_flCameraDist = 0;
	m_flCameraDistUp = -15;
}


//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
bool CTFTauntInfo::InitTauntInputRemap( KeyValues *pKV, CUtlVector<TauntInputRemap_t>( &outputArray ), CUtlVector<CUtlString> *pVecErrors )
{
	static const char *s_pszAllowedTauntInputButtonNames[] =
	{
		"IN_ATTACK",
		"IN_ATTACK2",
		"IN_FORWARD",
		"IN_BACK"
	};
	static int s_iAllowedTauntInputButtons[] =
	{
		IN_ATTACK,
		IN_ATTACK2,
		IN_FORWARD,
		IN_BACK
	};
	COMPILE_TIME_ASSERT( ARRAYSIZE( s_pszAllowedTauntInputButtonNames ) == ARRAYSIZE( s_iAllowedTauntInputButtons ) );

	FOR_EACH_SUBKEY( pKV, pButtonKey )
	{
		const char *pszButtonName = pButtonKey->GetName();
		int iButton = 0;
		for ( int i=0; i<ARRAYSIZE( s_pszAllowedTauntInputButtonNames ); i++ )
		{
			if ( !V_strcmp( pszButtonName, s_pszAllowedTauntInputButtonNames[i] ) )
			{
				iButton = s_iAllowedTauntInputButtons[i];
				break;
			}
		}

		if ( iButton == 0 )
		{
			AssertMsg( 0, "Taunt input button [%s] is not valid.\n", pszButtonName );
			return false;
		}

		KeyValues *pPressedKey = pButtonKey->FindKey( "pressed" );
		KeyValues *pReleasedKey = pButtonKey->FindKey( "released" );
		if ( pPressedKey || pReleasedKey )
		{
			int iNew = outputArray.AddToTail();
			outputArray[iNew].m_iButton = iButton;

			if ( !InitPerClassStringVectorArray( pPressedKey, outputArray[iNew].m_vecButtonPressedScenes, pVecErrors ) )
				return false;

			if ( !InitPerClassStringVectorArray( pReleasedKey, outputArray[iNew].m_vecButtonReleasedScenes, pVecErrors ) )
				return false;
		}
	}

	return true;
}


//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
bool CTFTauntInfo::BInitFromKV( KeyValues *pKV, CUtlVector<CUtlString> *pVecErrors )
{
	FOR_EACH_SUBKEY( pKV, pSubKey )
	{
		const char *pszKeyName = pSubKey->GetName();
		if ( !V_strcmp( pszKeyName, "custom_taunt_scene_per_class" ) )
		{
			if ( !InitPerClassStringVectorArray( pSubKey, m_vecIntroScenes, pVecErrors ) )
				return false;
		}
		else if ( !V_strcmp( pszKeyName, "custom_taunt_outro_scene_per_class" ) )
		{
			if ( !InitPerClassStringVectorArray( pSubKey, m_vecOutroScenes, pVecErrors ) ) 
				return false;
		}
		else if ( !V_strcmp( pszKeyName, "custom_partner_taunt_per_class" ) )
		{
			if ( !InitPerClassStringVectorArray( pSubKey, m_vecPartnerTauntInitiatorScenes, pVecErrors ) ) 
				return false;
			if ( !InitPerClassStringVectorArray( pSubKey, m_vecPartnerTauntReceiverScenes, pVecErrors ) )
				return false;
		}
		else if ( !V_strcmp( pszKeyName, "custom_partner_taunt_initiator_per_class" ) )
		{
			if ( !InitPerClassStringVectorArray( pSubKey, m_vecPartnerTauntInitiatorScenes, pVecErrors ) )
				return false;
		}
		else if ( !V_strcmp( pszKeyName, "custom_partner_taunt_receiver_per_class" ) )
		{
			if ( !InitPerClassStringVectorArray( pSubKey, m_vecPartnerTauntReceiverScenes, pVecErrors ) )
				return false;
		}
		else if ( !V_strcmp( pszKeyName, "custom_taunt_input_remap" ) )
		{
			if ( !InitTauntInputRemap( pSubKey, m_vecTauntInputRemap, pVecErrors ) )
			{
				return false;
			}
		}
		else if ( !V_strcmp( pszKeyName, "custom_taunt_prop_input_remap" ) )
		{
			if ( !InitTauntInputRemap( pSubKey, m_vecTauntPropInputRemap, pVecErrors ) )
			{
				return false;
			}
		}
		else if ( !V_strcmp( pszKeyName, "custom_taunt_prop_per_class" ) )
		{
			InitPerClassStringArray( pSubKey, m_pszProp );
		}
		else if ( !V_strcmp( pszKeyName, "custom_taunt_prop_scene_per_class" ) )
		{
			InitPerClassStringArray( pSubKey, m_pszPropIntroScene );
		}
		else if ( !V_strcmp( pszKeyName, "custom_taunt_prop_outro_scene_per_class" ) )
		{
			InitPerClassStringArray( pSubKey, m_pszPropOutroScene );
		}
		else if ( !V_strcmp( pszKeyName, "taunt_separation_forward_distance" ) )
		{
			m_flTauntSeparationForwardDistance = pSubKey->GetFloat();
		}
		else if ( !V_strcmp( pszKeyName, "taunt_separation_right_distance" ) )
		{
			m_flTauntSeparationRightDistance = pSubKey->GetFloat();
		}
		else if ( !V_strcmp( pszKeyName, "min_taunt_time" ) )
		{
			m_flMinTauntTime = pSubKey->GetFloat();
		}
		else if ( !V_strcmp( pszKeyName, "is_partner_taunt" ) )
		{
			m_bIsPartnerTaunt = pSubKey->GetBool();
		}
		else if ( !V_strcmp( pszKeyName, "stop_taunt_if_moved" ) )
		{
			m_bStopTauntIfMoved = pSubKey->GetBool();
		}
		else if ( !V_strcmp( pszKeyName, "fov" ) )
		{
			m_nFOV = pSubKey->GetInt();
		}
		else if ( !V_strcmp( pszKeyName, "camera_dist" ) )
		{
			m_flCameraDist = pSubKey->GetFloat();
		}
		else if ( !V_strcmp( pszKeyName, "camera_dist_up" ) )
		{
			m_flCameraDistUp = pSubKey->GetFloat();
		}
		else if ( !V_strcmp( pszKeyName, "particle_attachment" ) )
		{
			m_pszParticleAttachment = pSubKey->GetString();
		}
		else
		{
			AssertMsg( 0, "'%s' key is invalid", pszKeyName );
			return false;
		}
	}

	return true;
}




//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
void CTFItemDefinition::InternalInitialize()
{
	m_bValidPaintkitsGenerated = false;
	m_eEquipType = EQUIP_TYPE_INVALID;
	m_iDefaultLoadoutSlot = LOADOUT_POSITION_INVALID;
	m_iAnimationSlot = -1;

	m_vbClassUsability.ClearAll();
	for ( int i = 0; i < ARRAYSIZE( m_iLoadoutSlots ); i++ )
	{
		m_iLoadoutSlots[i] = LOADOUT_POSITION_INVALID;
		m_pszPlayerDisplayModel[i] = NULL;
		m_pszPlayerDisplayModelAlt[i] = NULL;
	}

	m_pTauntData = NULL;

	m_pszAdText = NULL;
	m_pszAdResFile = NULL;

#ifdef CLIENT_DLL
	m_bHasDetailedIcon = false;
	m_bCanBackpackInspect = true;
#endif // CLIENT_DLL
}
#include "filesystem.h"

//-----------------------------------------------------------------------------
// Custom classes only equip a taunt when their player model has the sequence
// the scene will play. The scene used is the same donor order as
// CTFPlayer::PlayTauntSceneFromItem (pyro first, then the rest of the nine).
//-----------------------------------------------------------------------------
static const char *CustomClassPlayerModel( int iClass )
{
	switch ( iClass )
	{
	case TF_CLASS_MADCAP:	return "models/player/scout.mdl";
	case TF_CLASS_MOBSTER:	return "models/vip_mobster/player/mobster.mdl";
	case TF_CLASS_RESUPPLY:	return "models/alaxe/tf2/actors/cabinette.mdl";
	case TF_CLASS_BRICK:	return "models/alaxe/tf2/actors/brick_mann.mdl";
	case TF_CLASS_WITCH:	return "models/player/spy.mdl";
	case TF_CLASS_GUARDDOG:	return "models/player/hwm/guard_dog_v1.mdl";
	case TF_CLASS_CHEMIST:		return "models/player/engineer.mdl";
	case TF_CLASS_MERCENARY:	return "models/player/mercenary.mdl";
	}
	return NULL;
}

static int TauntSceneDonorClass( const CTFTauntInfo *pTaunt, int iClass )
{
	if ( !pTaunt )
		return -1;

	// Same order as CTFPlayer::DonorTauntClass. A class with its own intro
	// scene plays that. Otherwise borrow pyro, then the rest of the nine.
	if ( iClass >= 0 && iClass < LOADOUT_COUNT && pTaunt->GetIntroSceneCount( iClass ) > 0 )
		return iClass;

	static const int s_nDonors[] =
	{
		TF_CLASS_PYRO,
		TF_CLASS_SCOUT,
		TF_CLASS_HEAVYWEAPONS,
		TF_CLASS_SOLDIER,
		TF_CLASS_DEMOMAN,
		TF_CLASS_ENGINEER,
		TF_CLASS_MEDIC,
		TF_CLASS_SNIPER,
		TF_CLASS_SPY,
	};

	for ( int i = 0; i < ARRAYSIZE( s_nDonors ); ++i )
	{
		const int iDonor = s_nDonors[i];
		if ( iDonor >= 0 && iDonor < LOADOUT_COUNT && pTaunt->GetIntroSceneCount( iDonor ) > 0 )
			return iDonor;
	}

	return -1;
}

static bool ReadBoundedString( const byte *data, int nSize, int nAbs, char *szOut, int nOut )
{
	if ( !data || !szOut || nOut < 2 || nAbs < 0 || nAbs >= nSize )
		return false;

	int n = 0;
	while ( n < nOut - 1 && nAbs + n < nSize )
	{
		const unsigned char c = data[nAbs + n];
		if ( c == '\0' )
			break;
		if ( c < 32 || c > 126 )
			return false;
		szOut[n++] = (char)c;
	}

	if ( n == 0 || nAbs + n >= nSize )
		return false;

	szOut[n] = '\0';
	return true;
}

static bool ModelHasTauntSequenceName( const CUtlVector<CUtlString> &sequences, const char *pszName )
{
	if ( !pszName || !pszName[0] )
		return false;

	FOR_EACH_VEC( sequences, i )
	{
		if ( !V_stricmp( sequences[i].Get(), pszName ) )
			return true;
	}
	return false;
}

static void CollectTauntSequencesFromModel( const char *pszModel, CUtlVector<CUtlString> &sequences, CUtlVector<CUtlString> &visited, int nDepth )
{
	if ( !pszModel || !pszModel[0] || nDepth > 6 || !g_pFullFileSystem )
		return;

	FOR_EACH_VEC( visited, i )
	{
		if ( !V_stricmp( visited[i].Get(), pszModel ) )
			return;
	}
	visited.AddToTail( pszModel );

	CUtlBuffer buf( 0, 0, CUtlBuffer::READ_ONLY );
	if ( !g_pFullFileSystem->ReadFile( pszModel, "GAME", buf ) )
		return;

	const byte *data = (const byte *)buf.Base();
	const int nSize = buf.TellPut();
	if ( nSize < 400 || data[0] != 'I' || data[1] != 'D' || data[2] != 'S' || data[3] != 'T' )
		return;

	const int nSeq = *(const int *)( data + 188 );
	const int nSeqIndex = *(const int *)( data + 192 );
	if ( nSeq < 0 || nSeq > 4096 || nSeqIndex < 0 || nSeqIndex >= nSize )
		return;

	for ( int i = 0; i < nSeq; ++i )
	{
		const int o = nSeqIndex + i * 212;
		if ( o + 8 > nSize )
			break;

		const int nLabel = *(const int *)( data + o + 4 );
		char szName[128];
		if ( !ReadBoundedString( data, nSize, o + nLabel, szName, sizeof( szName ) ) )
			continue;
		if ( !V_stristr( szName, "taunt" ) )
			continue;
		if ( !ModelHasTauntSequenceName( sequences, szName ) )
			sequences.AddToTail( szName );
	}

	const int nIncludes = *(const int *)( data + 336 );
	const int nIncludeIndex = *(const int *)( data + 340 );
	if ( nIncludes < 0 || nIncludes > 32 || nIncludeIndex < 0 || nIncludeIndex >= nSize )
		return;

	for ( int i = 0; i < nIncludes; ++i )
	{
		const int o = nIncludeIndex + i * 8;
		if ( o + 8 > nSize )
			break;
		const int nName = *(const int *)( data + o + 4 );
		char szInclude[260];
		if ( !ReadBoundedString( data, nSize, o + nName, szInclude, sizeof( szInclude ) ) )
			continue;
		CollectTauntSequencesFromModel( szInclude, sequences, visited, nDepth + 1 );
	}
}

static const CUtlVector<CUtlString> &CustomClassTauntSequences( int iClass )
{
	static CUtlVector<CUtlString> s_Sequences[TF_CLASS_COUNT_ALL];
	static bool s_bLoaded[TF_CLASS_COUNT_ALL];

	if ( iClass < 0 || iClass >= TF_CLASS_COUNT_ALL )
	{
		static CUtlVector<CUtlString> s_Empty;
		return s_Empty;
	}

	if ( !s_bLoaded[iClass] )
	{
		s_bLoaded[iClass] = true;
		CUtlVector<CUtlString> visited;
		CollectTauntSequencesFromModel( CustomClassPlayerModel( iClass ), s_Sequences[iClass], visited, 0 );
	}

	return s_Sequences[iClass];
}

static bool IsSequenceNameChar( unsigned char c )
{
	return ( c >= 'a' && c <= 'z' ) || ( c >= 'A' && c <= 'Z' ) || ( c >= '0' && c <= '9' ) || c == '_';
}

static bool SceneNameMatchesModel( const char *pszName, const CUtlVector<CUtlString> &sequences )
{
	if ( ModelHasTauntSequenceName( sequences, pszName ) )
		return true;

	// conga.vcd plays taunt_conga. The filename drops the taunt_ prefix.
	char szPrefixed[160];
	V_snprintf( szPrefixed, sizeof( szPrefixed ), "taunt_%s", pszName );
	return ModelHasTauntSequenceName( sequences, szPrefixed );
}

static bool SceneFileReferencesSequence( const char *pszScene, const CUtlVector<CUtlString> &sequences )
{
	if ( !pszScene || !pszScene[0] )
		return false;

	char szBase[128];
	V_FileBase( pszScene, szBase, sizeof( szBase ) );

	CUtlBuffer buf( 0, 0, CUtlBuffer::READ_ONLY );
	if ( !g_pFullFileSystem || !g_pFullFileSystem->ReadFile( pszScene, "GAME", buf ) )
		return SceneNameMatchesModel( szBase, sequences );

	// Sequence names are identifiers inside the scene ("taunt_laugh",
	// taunt_highFiveStart). A whole-line scan never exact-matches them.
	const byte *data = (const byte *)buf.Base();
	const int nSize = buf.TellPut();
	bool bSawTauntName = false;
	for ( int i = 0; i < nSize; )
	{
		if ( !IsSequenceNameChar( data[i] ) )
		{
			++i;
			continue;
		}

		const int nStart = i;
		while ( i < nSize && IsSequenceNameChar( data[i] ) )
			++i;

		const int nLen = i - nStart;
		if ( nLen < 4 || nLen >= 96 )
			continue;

		char szToken[96];
		V_memcpy( szToken, data + nStart, nLen );
		szToken[nLen] = '\0';
		if ( !V_stristr( szToken, "taunt" ) )
			continue;
		bSawTauntName = true;
		if ( ModelHasTauntSequenceName( sequences, szToken ) )
			return true;
	}

	// A scene that names a taunt sequence this model does not have cannot play.
	// No name at all (unread or binary) falls back to the filename.
	if ( bSawTauntName )
		return false;

	return SceneNameMatchesModel( szBase, sequences );
}

static bool CustomClassCanPlayTaunt( int iClass, const CTFTauntInfo *pTaunt, bool bDonorClassCanUse )
{
	const CUtlVector<CUtlString> &sequences = CustomClassTauntSequences( iClass );
	if ( sequences.Count() == 0 )
		return bDonorClassCanUse;

	const int iDonor = TauntSceneDonorClass( pTaunt, iClass );
	if ( iDonor < 0 )
		return false;

	const int nScenes = pTaunt->GetIntroSceneCount( iDonor );
	if ( nScenes <= 0 )
		return false;

	for ( int iScene = 0; iScene < nScenes; ++iScene )
	{
		if ( !SceneFileReferencesSequence( pTaunt->GetIntroScene( iDonor, iScene ), sequences ) )
			return false;
	}

	return true;
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
bool CTFItemDefinition::BInitFromKV( KeyValues *pKVItem, CUtlVector<CUtlString> *pVecErrors )
{
	CEconItemDefinition::BInitFromKV( pKVItem, pVecErrors );

	// Our superclass should initialize our raw definition, including any prefab work.
	KeyValues *pKVInitValues = GetRawDefinition();
	Assert( pKVInitValues );

	// Reset default properties.
	InternalInitialize();

	CUtlDict< EEquipType_t > dictEquipType;
	dictEquipType.Insert( "account", EQUIP_TYPE_ACCOUNT );
	dictEquipType.Insert( "class", EQUIP_TYPE_CLASS );
	// Default to class equip type
	const char *pszEquipType = pKVInitValues->GetString( "equip_type", "class" );
	auto idx = dictEquipType.Find( pszEquipType );
	if ( idx != dictEquipType.InvalidIndex() )
	{
		m_eEquipType = dictEquipType[ idx ];
	}
	SCHEMA_INIT_CHECK( m_eEquipType != EQUIP_TYPE_INVALID,
		"Item definition %i \"%s\" used uknown equip type: %s!", GetDefinitionIndex(), GetItemBaseName(), pszEquipType );

	// Get the default loadout slot
	const char *pszLoadoutSlot = pKVInitValues->GetString("item_slot", "");
	if ( *pszLoadoutSlot )
	{
		if ( !V_strcmp( pszLoadoutSlot, "head" ) )
		{
			pszLoadoutSlot = "misc";
		}

		m_iDefaultLoadoutSlot = StringFieldToInt( pszLoadoutSlot, GetItemSchema()->GetLoadoutStrings( m_eEquipType ), true );
		SCHEMA_INIT_CHECK(
			m_iDefaultLoadoutSlot >= 0,
			"Item definition %i \"%s\" used unknown loadout slot: %s!", GetDefinitionIndex(), GetItemBaseName(), pszLoadoutSlot );
	}
	
	// Class usability--use our copy of kv item
	KeyValues *pClasses = pKVInitValues->FindKey( "used_by_classes" );
	if ( pClasses )
	{
		KeyValues *pKVClass = pClasses->GetFirstSubKey();
		while ( pKVClass )
		{
			int iClass = StringFieldToInt( pKVClass->GetName(), GetItemSchema()->GetClassUsabilityStrings() );
			if ( iClass > -1 )
			{
				m_vbClassUsability.Set(iClass);
				m_iLoadoutSlots[iClass] = m_iDefaultLoadoutSlot;

				// If the value is "1", the class uses this item in the default loadout slot.
				const char *pszValue = pKVClass->GetString();
				if ( pszValue[0] != '1' )
				{
					int iSlot = StringFieldToInt( pszValue, GetItemSchema()->GetLoadoutStrings( EQUIP_TYPE_CLASS ) );
					Assert( iSlot != -1 );
					if ( iSlot != -1 )
					{
						m_iLoadoutSlots[iClass] = iSlot;
					}
				}
			}

			pKVClass = pKVClass->GetNextKey();
		}

		// add "all_class" if applicable
		if ( CanBeUsedByAllClasses() )
		{
			KeyValues *pKVAllClassKey = new KeyValues( "all_class", "all_class", "1" );
			pClasses->AddSubKey( pKVAllClassKey );
		}

		// All-class items only list the original nine. Copying every one of them
		// onto Madcap through Guard Dog also equipped the passtime jack, and
		// body cosmetics those models cannot wear. A cosmetic copies only when
		// every region it takes is a hat, medal, disconnected floating item, or
		// flair. Taunts are decided later, once the scene list is loaded, and
		// only if that class's model has the sequence.
		if ( CanBeUsedByAllClasses() && CustomClassMayEquipAllClassItem( this ) )
		{
			for ( int iClass = TF_CLASS_MADCAP; iClass <= TF_CLASS_MERCENARY; ++iClass )
			{
				m_vbClassUsability.Set( iClass );
				m_iLoadoutSlots[iClass] = m_iDefaultLoadoutSlot;
			}
		}
	}

	// Verify that no items are set up to be equipped in a wearable slot for some classes and a
	// non-wearable slot other times. "Is this in a wearable slot?" is used to determine whether
	// or not content can be allowed to stream, so we don't allow an item to overlap.
	bool bHasAnyWearableSlots = false,
		 bHasAnyNonwearableSlots = false;

	for ( int i = 0; i < LOADOUT_COUNT; i++ )
	{
		if ( m_iLoadoutSlots[i] != LOADOUT_POSITION_INVALID )
		{
			const bool bThisIsWearableSlot = IsWearableSlot( m_iLoadoutSlots[i] );

			(bThisIsWearableSlot ? bHasAnyWearableSlots : bHasAnyNonwearableSlots) = true;
		}
	}

	SCHEMA_INIT_CHECK(
		!(bHasAnyWearableSlots && bHasAnyNonwearableSlots),
		"Item definition %i \"%s\" used in both wearable and not wearable slots!", GetDefinitionIndex(), GetItemBaseName() );

	// "anim_slot"
	const char *pszAnimSlot = pKVInitValues->GetString("anim_slot");
	if ( pszAnimSlot && pszAnimSlot[0] )
	{
		if ( Q_stricmp(pszAnimSlot, "FORCE_NOT_USED") == 0 )
		{
			m_iAnimationSlot = -2;
		}
		else
		{
			m_iAnimationSlot = StringFieldToInt( pszAnimSlot, GetItemSchema()->GetWeaponTypeSubstrings() );
		}
	}

	InitPerClassStringArray( pKVInitValues->FindKey( "model_player_per_class" ), m_pszPlayerDisplayModel );
	InitPerClassStringArray( pKVInitValues->FindKey( "model_player_per_class_alt" ), m_pszPlayerDisplayModelAlt );

#if defined DEBUG && defined CLIENT_DLL
	for ( int i = 0; i < m_vbClassUsability.GetNumBits(); i++ )
	{
		if ( m_vbClassUsability[i] && m_pszPlayerDisplayModel[ i ] )
		{
		//	SCHEMA_INIT_CHECK( g_pFullFileSystem->FileExists( m_pszPlayerDisplayModel[ i ] ), "Missing model %s specified in model_player_per_class in item %s", m_pszPlayerDisplayModel[ i ], GetItemBaseName() );
		}
	}
#endif

	KeyValues *pTauntKV = pKVInitValues->FindKey( "taunt" );
	if ( pTauntKV )
	{
		Assert( !m_pTauntData );
		m_pTauntData = new CTFTauntInfo();
		SCHEMA_INIT_CHECK(
			m_pTauntData->BInitFromKV( pTauntKV, pVecErrors ),
			"Item definition %i \"%s\" failed to initialize taunt data!", GetDefinitionIndex(), GetItemBaseName() 
		);

		// Weapons such as the Thermal Thruster also carry a taunt block. Only
		// real taunt items should gain or lose a custom class here.
		const bool bTauntSlot = m_iDefaultLoadoutSlot >= LOADOUT_POSITION_TAUNT && m_iDefaultLoadoutSlot <= LOADOUT_POSITION_TAUNT8;
		if ( bTauntSlot )
		{
			for ( int iClass = TF_CLASS_MADCAP; iClass <= TF_CLASS_MERCENARY; ++iClass )
			{
				const bool bDonorClassCanUse =
					( iClass == TF_CLASS_MADCAP && m_vbClassUsability.IsBitSet( TF_CLASS_SCOUT ) ) ||
					( iClass == TF_CLASS_WITCH && m_vbClassUsability.IsBitSet( TF_CLASS_SPY ) ) ||
					( iClass == TF_CLASS_CHEMIST && m_vbClassUsability.IsBitSet( TF_CLASS_ENGINEER ) );
				if ( CustomClassCanPlayTaunt( iClass, m_pTauntData, bDonorClassCanUse ) )
				{
					m_vbClassUsability.Set( iClass );
					m_iLoadoutSlots[iClass] = m_iDefaultLoadoutSlot;
				}
				else
				{
					m_vbClassUsability.Clear( iClass );
					m_iLoadoutSlots[iClass] = LOADOUT_POSITION_INVALID;
				}
			}
		}
	}

	if ( GetDefinitionIndex() == 7509 && !pTauntKV )
	{
		KeyValuesDumpAsDevMsg( pKVItem );
	}

	// Stomp duplicate properties.
	if ( !m_pszPlayerDisplayModel[0] )
	{
		m_pszPlayerDisplayModel[0] = GetBasePlayerDisplayModel();
	}

	// Auto-generated tags based on slot/class.
	m_vecTags.AddToTail( GetItemSchema()->GetHandleForTag( CFmtStr( "auto__slot_%s", pszLoadoutSlot ).Get() ) );

	for ( int i = 0; i < m_vbClassUsability.GetNumBits(); i++ )
	{
		if ( m_vbClassUsability[i] )
		{
			m_vecTags.AddToTail( GetItemSchema()->GetHandleForTag( CFmtStr( "auto__class_%s", GetItemSchema()->GetClassUsabilityStrings()[i] ).Get() ) );
		}
	}

	m_bChanceRestricted = pKVInitValues->GetBool( "chance_restricted" );

	m_pszAdText = pKVInitValues->GetString( "ad_text", NULL );
	m_pszAdResFile = pKVInitValues->GetString( "ad_res_file", "Resource/UI/econ/ItemAdDefault.res" );

#ifdef CLIENT_DLL
	m_bHasDetailedIcon = pKVInitValues->GetBool( "has_detailed_icon" );
	m_bCanBackpackInspect = !pKVInitValues->GetBool( "disable_backpack_inspect" );
#endif // CLIENT_DLL

	return SCHEMA_INIT_SUCCESS();
}

#if defined(CLIENT_DLL) || defined(GAME_DLL)
//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
bool CTFItemDefinition::BInitFromTestItemKVs( int iNewDefIndex, KeyValues *pKVItem, CUtlVector<CUtlString>* pVecErrors )
{
	if ( !CEconItemDefinition::BInitFromTestItemKVs( iNewDefIndex, pKVItem, pVecErrors ) )
		return false;

	// Use the tester's class usage choices, even when testing existing items
	m_vbClassUsability.ClearAll();
	int iClassUsage = pKVItem->GetInt( "class_usage", 0 );
	for ( int i = 0; i < LOADOUT_COUNT; i++ )
	{
		if ( iClassUsage & (1 << i) || (iClassUsage & 1) )
		{
			m_vbClassUsability.Set(i);
			m_iLoadoutSlots[i] = m_iDefaultLoadoutSlot;
		}
	}

	// Initialize player display model.
	for ( int i = 0; i < LOADOUT_COUNT; i++ )
	{
		m_pszPlayerDisplayModel[i] = NULL;
		m_pszPlayerDisplayModelAlt[i] = NULL;
	}

	InitPerClassStringArray( pKVItem->FindKey( "model_player_per_class" ), m_pszPlayerDisplayModel );
	InitPerClassStringArray( pKVItem->FindKey( "model_player_per_class_alt" ), m_pszPlayerDisplayModelAlt );

	KeyValues *pTauntKV = pKVItem->FindKey( "taunt" );
	if ( pTauntKV )
	{
		Assert( !m_pTauntData );
		m_pTauntData = new CTFTauntInfo();
		if ( !m_pTauntData->BInitFromKV( pTauntKV, pVecErrors ) )
			return false;
	}

	// Stomp duplicate properties.
	if ( !m_pszPlayerDisplayModel[0] )
	{
		m_pszPlayerDisplayModel[0] = GetBasePlayerDisplayModel();
	}

	return true;
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
void CTFItemDefinition::CopyPolymorphic( const CEconItemDefinition *pSourceDef )
{
	Assert( dynamic_cast<const CTFItemDefinition *>( pSourceDef ) != NULL );

	*this = *(const CTFItemDefinition *)pSourceDef;
}
#endif // defined(CLIENT_DLL) || defined(GAME_DLL)

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
void CTFStyleInfo::BInitFromKV( KeyValues *pKVStyle, CUtlVector<CUtlString> *pVecErrors )
{
	Assert( pKVStyle );

	m_iSkins[ TF_TEAM_RED ] = pKVStyle->GetInt( "skin_red", 0 );
	m_iSkins[ TF_TEAM_BLUE ] = pKVStyle->GetInt( "skin_blu", 0 );

	m_iViewmodelSkins[ TF_TEAM_RED ] = pKVStyle->GetInt( "v_skin_red", -1 );
	m_iViewmodelSkins[ TF_TEAM_BLUE ] = pKVStyle->GetInt( "v_skin_blu", -1 );

	const char *pszPlayerModel = pKVStyle->GetString( "model_player", NULL );
	if ( pszPlayerModel )
	{
		for ( int i = 0; i < LOADOUT_COUNT; i++ )
		{
			m_pszPlayerDisplayModel[0][i] = pszPlayerModel;
		}
	}
	else
	{	
		InitPerClassStringArray( pKVStyle->FindKey( "model_player_per_class" ), m_pszPlayerDisplayModel[0] );
		InitPerClassStringArray( pKVStyle->FindKey( "model_player_per_class_red" ), m_pszPlayerDisplayModel[0] );
		InitPerClassStringArray( pKVStyle->FindKey( "model_player_per_class_blue" ), m_pszPlayerDisplayModel[1] );
	}

	CEconStyleInfo::BInitFromKV( pKVStyle, pVecErrors );
}

#if defined(CLIENT_DLL) || defined(GAME_DLL)
//-----------------------------------------------------------------------------
// Purpose:
//-----------------------------------------------------------------------------
void CTFItemDefinition::GeneratePrecacheModelStrings( bool bDynamicLoad, CUtlVector<const char *> *out_pVecModelStrings ) const
{
	Assert( out_pVecModelStrings );

	// Is this definition supposed to use dynamic-loaded content or precache it?
	if ( !bDynamicLoad || !IsContentStreamable() )
	{
		// Parent class base meshes, if relevant.
		CEconItemDefinition::GeneratePrecacheModelStrings( bDynamicLoad, out_pVecModelStrings );

		for ( int i = 0; i < LOADOUT_COUNT; i++ )
		{
			// Per-class models.
			const char *pszModel = GetPlayerDisplayModel(i);
			if ( pszModel && pszModel[0] )
			{
				out_pVecModelStrings->AddToTail( pszModel );
			}
			
			// Per-class alt-models
			const char *pszModelAlt = GetPlayerDisplayModelAlt(i);
			if ( pszModelAlt && pszModelAlt[0] )
			{
				out_pVecModelStrings->AddToTail( pszModelAlt );
			}

			// Per-class custom taunt prop
			if ( GetTauntData() )
			{
				const char *pszCustomTauntProp = GetTauntData()->GetProp(i);
				if ( pszCustomTauntProp && pszCustomTauntProp[0] )
				{
					out_pVecModelStrings->AddToTail( pszCustomTauntProp );
				}
			}
		}

		const char *pszModel = GetWorldDisplayModel();
		if ( pszModel && pszModel[0] )
		{
			out_pVecModelStrings->AddToTail( pszModel );
		}
	}
}

//-----------------------------------------------------------------------------
// Purpose:
//-----------------------------------------------------------------------------
void CTFStyleInfo::GeneratePrecacheModelStringsForStyle( CUtlVector<const char *> *out_pVecModelStrings ) const
{
	Assert( out_pVecModelStrings );

	for ( int i = 0; i < ARRAYSIZE( m_pszPlayerDisplayModel ); i++ )
	{
		for ( int j = 0; j < ARRAYSIZE( m_pszPlayerDisplayModel[i] ); j++ )
		{
			const char* pszModelName = m_pszPlayerDisplayModel[i][j];
			if ( pszModelName && *pszModelName )
			{
				out_pVecModelStrings->AddToTail( pszModelName );
			}
		}
	}

	CEconStyleInfo::GeneratePrecacheModelStringsForStyle( out_pVecModelStrings );
}
#endif // defined(CLIENT_DLL) || defined(GAME_DLL)

//-----------------------------------------------------------------------------
// Purpose:
//-----------------------------------------------------------------------------
const char *CTFStyleInfo::GetPlayerDisplayModel( int iClass, int iTeam ) const
{
	if ( iClass < 0 || iClass >= ARRAYSIZE( m_pszPlayerDisplayModel[0] ) )
		return NULL;

	// Madcap, Witch, and Chemist wear a donor body. Their own style slot was
	// never a mesh that shipped, and reading it is what faulted in
	// UpdateModelToClass. Use the donor slot before touching theirs.
	const int iDonor = TF_DisplayModelDonorClass( iClass );
	if ( iDonor != iClass && iDonor >= 0 && iDonor < ARRAYSIZE( m_pszPlayerDisplayModel[0] ) )
		iClass = iDonor;

	const int iTeamSlot = ( iTeam == TF_TEAM_BLUE ) ? 1 : 0;
	const char *pszModel = m_pszPlayerDisplayModel[iTeamSlot][iClass];
	if ( ( !pszModel || !pszModel[0] ) && iTeamSlot == 1 )
		pszModel = m_pszPlayerDisplayModel[0][iClass];

	return ( pszModel && pszModel[0] ) ? pszModel : NULL;
}

//-----------------------------------------------------------------------------
// Purpose: Return the load-out slot that this item must be placed into
//-----------------------------------------------------------------------------
int CTFItemDefinition::GetLoadoutSlot( int iLoadoutClass ) const
{
	if ( iLoadoutClass == GEconItemSchema().GetAccountIndex() )
	{
		return GetDefaultLoadoutSlot();
	}

	if ( iLoadoutClass <= 0 || iLoadoutClass >= LOADOUT_COUNT )
		return m_iDefaultLoadoutSlot;

	return m_iLoadoutSlots[iLoadoutClass];
}

void CTFItemDefinition::RestrictToChemistBlueprint( void )
{
	m_vbClassUsability.ClearAll();
	for ( int i = 0; i < LOADOUT_COUNT; ++i )
		m_iLoadoutSlots[i] = LOADOUT_POSITION_INVALID;

	m_vbClassUsability.Set( TF_CLASS_CHEMIST );
	m_iLoadoutSlots[TF_CLASS_CHEMIST] = LOADOUT_POSITION_PDA_SLOT1;
	m_iDefaultLoadoutSlot = LOADOUT_POSITION_PDA_SLOT1;
}

//-----------------------------------------------------------------------------
// Purpose: Returns true if this item is in a wearable slot, or is acting as a wearable
//-----------------------------------------------------------------------------
bool CTFItemDefinition::IsAWearable() const
{
	if ( IsWearableSlot( GetDefaultLoadoutSlot() ) && !IsActingAsAWeapon() )
		return true;

	if ( IsActingAsAWearable() )
		return true;

	return false;
}

//-----------------------------------------------------------------------------
// Purpose: Returns true if the content for this item view should be streamed. If false,
//			it should be preloaded.
//-----------------------------------------------------------------------------
ConVar item_enable_content_streaming( "item_enable_content_streaming", "1", FCVAR_DEVELOPMENTONLY | FCVAR_REPLICATED );

bool CTFItemDefinition::IsContentStreamable() const
{
#if defined( WITH_STREAMABLE_WEAPONS )
    extern ConVar tf_loadondemand_default;

    // If we support streamable weapons and loadondemand_default is true, then we do not want to restrict demand loading
    // to wearables only, so skip that check.
    if (!tf_loadondemand_default.GetBool())
#endif
    {
        if (!IsAWearable())
            return false;
    }
	return item_enable_content_streaming.GetBool()
		&& CEconItemDefinition::IsContentStreamable();
}

//-----------------------------------------------------------------------------
// Purpose: Lazy-populate m_vecValidPaintkitDefs with all of the paintkits that
//			can be applied to this item def.
//-----------------------------------------------------------------------------
const CUtlVector< uint32 >& CTFItemDefinition::GetValidPaintkits() const
{
	if ( !m_bValidPaintkitsGenerated )
	{
		m_bValidPaintkitsGenerated = true;
		auto& mapDefs = GetProtoScriptObjDefManager()->GetDefinitionMapForType( DEF_TYPE_PAINTKIT_DEFINITION );
		FOR_EACH_MAP_FAST( mapDefs, i )
		{
			const CPaintKitDefinition* pDef = (const CPaintKitDefinition*)mapDefs[ i ];
			if ( pDef->CanApplyToItem( GetDefinitionIndex() ) )
			{
				m_vecValidPaintkitDefs.AddToTail( pDef->GetDefIndex() );
			}
		}
	}

	return m_vecValidPaintkitDefs;
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
void CTFItemDefinition::FilloutSlotUsage( CBitVec<LOADOUT_COUNT> *pBV ) const
{
	pBV->ClearAll();

	for ( int i = 0; i < LOADOUT_COUNT; i++ )
	{
		if ( m_iLoadoutSlots[i] == LOADOUT_POSITION_INVALID )
			continue;

		// The bit vector is sized for classes, which is smaller than the slot
		// list once blueprint slots exist. Crafting never asks about those.
		if ( m_iLoadoutSlots[i] < 0 || m_iLoadoutSlots[i] >= LOADOUT_COUNT )
			continue;

		pBV->Set( m_iLoadoutSlots[i] );
	}
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
bool CTFItemDefinition::CanBeUsedByAllClasses( void ) const
{
	// Right now, Civilian isn't a real class. Extras such as Madcap are not part of
	// "all class" either; that set is still the original nine.
	for ( int iClass = TF_CLASS_SCOUT; iClass <= TF_CLASS_ENGINEER; iClass++ )
	{
		if ( !CanBeUsedByClass(iClass) )
			return false;
	}
	return true;
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
bool CTFItemDefinition::CanBePlacedInSlot( int nSlot ) const
{
	for ( int i = 0; i < LOADOUT_COUNT; i++ )
	{
		if ( m_iLoadoutSlots[i] == nSlot )
			return true;
	}
	return false;
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
bool CTFRequiredQuestItemsSet::BInitFromKV( KeyValues *pKV, CUtlVector<CUtlString> *pVecErrors )
{
	KeyValues* pKVQualifyingItems = pKV->FindKey( "qualifying_items" );
	if ( pKVQualifyingItems )
	{
		FOR_EACH_TRUE_SUBKEY( pKVQualifyingItems, pItem )
		{
			m_vecQualifyingItemDefs.AddToTail( pItem->GetInt( "defindex", INVALID_ITEM_DEF_INDEX ) );
		}
	}

	m_LoanerItemDef = pKV->GetInt( "loaner_defindex", INVALID_ITEM_DEF_INDEX );

	return SCHEMA_INIT_SUCCESS();
}

//-----------------------------------------------------------------------------
// Purpose: Make sure all the defindexes point to actual item defs
//-----------------------------------------------------------------------------
bool CTFRequiredQuestItemsSet::BPostInit( CUtlVector<CUtlString> *pVecErrors )
{
	// Verify all of the item defindex
	FOR_EACH_VEC( m_vecQualifyingItemDefs, i )
	{
		const CEconItemDefinition* pItemDef = GetItemSchema()->GetItemDefinition( m_vecQualifyingItemDefs[ i ] );
		SCHEMA_INIT_CHECK( pItemDef != NULL, "No item definition for defindex %d!", m_vecQualifyingItemDefs[ i ] );
	}

	const CEconItemDefinition* pItemDef = GetItemSchema()->GetItemDefinition( m_LoanerItemDef );
	SCHEMA_INIT_CHECK( pItemDef != NULL, "No item definition for defindex %d!", m_LoanerItemDef );

	return SCHEMA_INIT_SUCCESS();
}

//-----------------------------------------------------------------------------
// Purpose: Given a vector of item defs, check if it contains ANY of our qualifying items
//-----------------------------------------------------------------------------
bool CTFRequiredQuestItemsSet::OwnsRequiredItems( const CUtlVector< item_definition_index_t >& vecOwnedItemDefs ) const
{
	FOR_EACH_VEC( vecOwnedItemDefs, i )
	{
		FOR_EACH_VEC( m_vecQualifyingItemDefs, j )
		{
			if ( vecOwnedItemDefs[ i ] == m_vecQualifyingItemDefs[ j ] )
				return true;
		}
	}

	return false;
}






//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
// Used to convert strings to ints for class usability
struct PlayerClassInfo_t
{
	const char	*m_pchName;
	const char	*m_pchLocalizationKey;
};

static PlayerClassInfo_t gs_PlayerClassData[] =
{
	{ "Undefined",	"#TF_Class_Name_Undefined" },
	{ "Scout",		"#TF_Class_Name_Scout" },
	{ "Sniper",		"#TF_Class_Name_Sniper" },
	{ "Soldier",	"#TF_Class_Name_Soldier" },
	{ "Demoman",	"#TF_Class_Name_Demoman" },
	{ "Medic",		"#TF_Class_Name_Medic" },
	{ "Heavy",		"#TF_Class_Name_HWGuy" },
	{ "Pyro",		"#TF_Class_Name_Pyro" },
	{ "Spy",		"#TF_Class_Name_Spy" },
	{ "Engineer",	"#TF_Class_Name_Engineer" },
	{ "Madcap",		"#TF_Class_Name_Madcap" },
	{ "Mobster",	"#TF_Class_Name_Mobster" },
	{ "Resupply",	"#TF_Class_Name_Resupply" },
	{ "Brick",		"#TF_Class_Name_Brick" },
	{ "Witch",		"#TF_Class_Name_Witch" },
	{ "GuardDog",	"#TF_Class_Name_GuardDog" },
	{ "Chemist",	"#TF_Class_Name_Chemist" },
	{ "Mercenary",	"#TF_Class_Name_Mercenary" },
	{ "Invalid",	"" }						// lots of code loops over these classes based on LOADOUT_COUNT, which is wrong, but this allows them to do it safely
};
COMPILE_TIME_ASSERT( ARRAYSIZE( gs_PlayerClassData ) == LOADOUT_COUNT );
COMPILE_TIME_ASSERT( LOADOUT_COUNT == TF_CLASS_COUNT_ALL );

bool BIsPlayerClassValid( int iClass )
{
	return iClass >= 0 && iClass < ARRAYSIZE( gs_PlayerClassData );
}

const char *GetPlayerClassName( int iClass )
{
	if ( !BIsPlayerClassValid( iClass ) )
		return NULL;

	return gs_PlayerClassData[ iClass ].m_pchName;
}

const char *GetPlayerClassLocalizationKey( int iClass )
{
	if ( !BIsPlayerClassValid( iClass ) )
		return NULL;

	return gs_PlayerClassData[ iClass ].m_pchLocalizationKey;
}

itemid_t GetAssociatedQuestID( const IEconItemInterface *pEconItem )
{
	static CSchemaAttributeDefHandle pLoanerIDLowAttrib( "quest loaner id low" );
	static CSchemaAttributeDefHandle pLoanerIDHiAttrib( "quest loaner id hi" );
	if ( !pLoanerIDLowAttrib || !pLoanerIDHiAttrib )
		return INVALID_ITEM_ID;

	itemid_t questItemID = INVALID_ITEM_ID;
	uint32 nLow, nHi;
	if ( pEconItem->FindAttribute( pLoanerIDLowAttrib, &nLow ) && pEconItem->FindAttribute( pLoanerIDHiAttrib, &nHi ) )
	{
		// Reconstruct the itemID
		itemid_t nIDLow = 0x00000000FFFFFFFF & (itemid_t)nLow;
		itemid_t nIDHi =  0xFFFFFFFF00000000 & (itemid_t)nHi << 32;
		questItemID = nIDLow | nIDHi;
	}

	return questItemID;
}

// Loadout positions
const char *g_szLoadoutStrings[] = 
{
	// Weapons & Equipment
	"primary",		// LOADOUT_POSITION_PRIMARY = 0,
	"secondary",	// LOADOUT_POSITION_SECONDARY,
	"melee",		// LOADOUT_POSITION_MELEE,
	"utility",		// LOADOUT_POSITION_UTILITY,
	"building",		// LOADOUT_POSITION_BUILDING,
	"pda",			// LOADOUT_POSITION_PDA,
	"pda2",			// LOADOUT_POSITION_PDA2,

	// Wearables
	"head",			// LOADOUT_POSITION_HEAD,
	"misc",			// LOADOUT_POSITION_MISC,
	"action",		// LOADOUT_POSITION_ACTION,
	"",				// LOADOUT_POSITION_MISC2

	"taunt",		// LOADOUT_POSITION_TAUNT
	"",				// LOADOUT_POSITION_TAUNT2
	"",				// LOADOUT_POSITION_TAUNT3
	"",				// LOADOUT_POSITION_TAUNT4
	"",				// LOADOUT_POSITION_TAUNT5
	"",				// LOADOUT_POSITION_TAUNT6
	"",				// LOADOUT_POSITION_TAUNT7
	"",				// LOADOUT_POSITION_TAUNT8,
	"pda_slot1",	// LOADOUT_POSITION_PDA_SLOT1,
	"pda_slot2",	// LOADOUT_POSITION_PDA_SLOT2,
	"pda_slot3",	// LOADOUT_POSITION_PDA_SLOT3,
	"pda_slot4",	// LOADOUT_POSITION_PDA_SLOT4,

};
COMPILE_TIME_ASSERT( ARRAYSIZE( g_szLoadoutStrings ) <= CLASS_LOADOUT_POSITION_COUNT );	// we don't support mapping directly to slots like "misc2", "taunt2-8", etc.

// Loadout positions used to display loadout slots to players (localized)
const char *g_szLoadoutStringsForDisplay[] =
{
	// Weapons & Equipment
	"#LoadoutSlot_Primary",		// LOADOUT_POSITION_PRIMARY = 0,
	"#LoadoutSlot_Secondary",	// LOADOUT_POSITION_SECONDARY,
	"#LoadoutSlot_Melee",		// LOADOUT_POSITION_MELEE,
	"#LoadoutSlot_Grenade",		// LOADOUT_POSITION_UTILITY,
	"#LoadoutSlot_Building",	// LOADOUT_POSITION_BUILDING,
	"#LoadoutSlot_pda",			// LOADOUT_POSITION_PDA,
	"#LoadoutSlot_pda2",		// LOADOUT_POSITION_PDA2

	// Wearables
	"#LoadoutSlot_Misc",		// LOADOUT_POSITION_HEAD
	"#LoadoutSlot_Misc",		// LOADOUT_POSITION_MISC
	"#LoadoutSlot_Action",		// LOADOUT_POSITION_ACTION
	"#LoadoutSlot_Misc",		// LOADOUT_POSITION_MISC2
	
	"#LoadoutSlot_Taunt",		// LOADOUT_POSITION_TAUNT,
	"#LoadoutSlot_Taunt2",		// LOADOUT_POSITION_TAUNT2,
	"#LoadoutSlot_Taunt3",		// LOADOUT_POSITION_TAUNT3,
	"#LoadoutSlot_Taunt4",		// LOADOUT_POSITION_TAUNT4,
	"#LoadoutSlot_Taunt5",		// LOADOUT_POSITION_TAUNT5,
	"#LoadoutSlot_Taunt6",		// LOADOUT_POSITION_TAUNT6,
	"#LoadoutSlot_Taunt7",		// LOADOUT_POSITION_TAUNT7,
	"#LoadoutSlot_Taunt8",		// LOADOUT_POSITION_TAUNT8,
	"#TF_Loadout_Blueprint",	// LOADOUT_POSITION_PDA_SLOT1,
	"#TF_Loadout_Blueprint",	// LOADOUT_POSITION_PDA_SLOT2,
	"#TF_Loadout_Blueprint",	// LOADOUT_POSITION_PDA_SLOT3,
	"#TF_Loadout_Blueprint",	// LOADOUT_POSITION_PDA_SLOT4,

};
COMPILE_TIME_ASSERT( ARRAYSIZE( g_szLoadoutStringsForDisplay ) == CLASS_LOADOUT_POSITION_COUNT );

// Loadout positions
const char *g_szAccountLoadoutStrings[] = 
{
	"quest",
	""
	""
};
COMPILE_TIME_ASSERT( ARRAYSIZE( g_szAccountLoadoutStrings ) <= ACCOUNT_LOADOUT_POSITION_COUNT );	// we don't support mapping directly to slots like "misc2", "taunt2-8", etc.

// Loadout positions used to display loadout slots to players (localized)
const char *g_szAccountLoadoutStringsForDisplay[] =
{
	"#LoadoutSlot_Account1",
	"#LoadoutSlot_Account2",
	"#LoadoutSlot_Account3",
};
COMPILE_TIME_ASSERT( ARRAYSIZE( g_szAccountLoadoutStringsForDisplay ) == ACCOUNT_LOADOUT_POSITION_COUNT );

// Weapon types
const char *g_szWeaponTypeSubstrings[] =
{
	// Weapons & Equipment
	"PRIMARY",
	"SECONDARY",
	"MELEE",
	"GRENADE",
	"BUILDING",
	"PDA",
	"ITEM1",
	"ITEM2",
	"HEAD",
	"MISC",
	"MELEE_ALLCLASS",
	"SECONDARY2",
	"PRIMARY2",
	"ITEM3",
	"ITEM4",
	"PASSTIME_BALL"
};
COMPILE_TIME_ASSERT( ARRAYSIZE( g_szWeaponTypeSubstrings ) == TF_WPN_TYPE_COUNT );

CTFItemSchema::CTFItemSchema()
	: m_mapQuestObjectiveConditions( DefLessFunc( ObjectiveConditionDefIndex_t ) )
	, m_mapWars( DefLessFunc( WarDefinitionMap_t::KeyType_t ) )
	, m_mapGameCategories( DefLessFunc( GameCategoryMap_t::KeyType_t ) )
	, m_mapMMGroups( DefLessFunc( MMGroupMap_t::KeyType_t ) )
{
	// Runs at global constructor time, please don't put anything in here, especially asserts
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
void CTFItemSchema::Reset()
{
	m_vecMvMMaps.Purge();
	m_vecMvMMissions.Purge();
	m_vecMvMTours.Purge();
	m_mapGameCategories.PurgeAndDeleteElements();

	CEconItemSchema::Reset();
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
void CTFItemSchema::InitializeStringTable( const char **ppStringTable, unsigned int unStringCount, CUtlVector<const char *> *out_pvecStringTable )
{
	Assert( ppStringTable != NULL );
	Assert( out_pvecStringTable != NULL );
	Assert( out_pvecStringTable->Size() == 0 );

	for ( unsigned int i = 0; i < unStringCount; i++ )
	{
		Assert( ppStringTable[i] != NULL );
		out_pvecStringTable->AddToTail( ppStringTable[i] );
	}
}

//-----------------------------------------------------------------------------
// Purpose: Fold scripts/items/items_mod.txt into the schema KeyValues.
// Items there are the mod's own. They use the same fields as items_game.txt.
//-----------------------------------------------------------------------------
static void MergeItemsModFile( KeyValues *pKVRawDefinition )
{
	if ( !pKVRawDefinition )
		return;

	KeyValues *pMod = new KeyValues( "items_game" );
	if ( !pMod->LoadFromFile( g_pFullFileSystem, "scripts/items/items_mod.txt", "GAME" ) )
	{
		pMod->deleteThis();
		return;
	}

	KeyValues *pSrcAttrs = pMod->FindKey( "attributes" );
	if ( pSrcAttrs )
	{
		KeyValues *pDstAttrs = pKVRawDefinition->FindKey( "attributes", true );
		FOR_EACH_TRUE_SUBKEY( pSrcAttrs, pAttr )
		{
			if ( !pDstAttrs->FindKey( pAttr->GetName() ) )
			{
				pDstAttrs->AddSubKey( pAttr->MakeCopy() );
			}
		}
	}

	KeyValues *pSrcItems = pMod->FindKey( "items" );
	if ( pSrcItems )
	{
		KeyValues *pDstItems = pKVRawDefinition->FindKey( "items", true );
		FOR_EACH_TRUE_SUBKEY( pSrcItems, pItem )
		{
			if ( !pDstItems->FindKey( pItem->GetName() ) )
			{
				pDstItems->AddSubKey( pItem->MakeCopy() );
			}
		}
	}

	pMod->deleteThis();
}

//-----------------------------------------------------------------------------
// Purpose: Parses game specific items_master data.
//-----------------------------------------------------------------------------
bool CTFItemSchema::BInitSchema( KeyValues *pKVRawDefinition, CUtlVector<CUtlString> *pVecErrors )
{
	// First time through, prepare string tables. Must happen before calling parent BInitSchema.
	if ( m_vecClassUsabilityStrings.Size() == 0 )
	{
		// Special case, since player class data is an array of structs, not an array of strings
		for ( unsigned int i = 0; i < ARRAYSIZE( gs_PlayerClassData ); i++ )
		{
			m_vecClassUsabilityStrings.AddToTail( gs_PlayerClassData[i].m_pchName );
		}
		Assert( m_vecClassUsabilityStrings.Size() == LOADOUT_COUNT );
	
		InitializeStringTable( &g_szLoadoutStrings[0],				ARRAYSIZE(g_szLoadoutStrings),				&m_vecClassLoadoutStrings );
		Assert( m_vecClassLoadoutStrings.Size() <= CLASS_LOADOUT_POSITION_COUNT );

		InitializeStringTable( &g_szLoadoutStringsForDisplay[0],	ARRAYSIZE(g_szLoadoutStringsForDisplay),	&m_vecClassLoadoutStringsForDisplay );
		Assert( m_vecClassLoadoutStringsForDisplay.Size() == CLASS_LOADOUT_POSITION_COUNT );

		InitializeStringTable( &g_szAccountLoadoutStrings[0],		ARRAYSIZE(g_szAccountLoadoutStrings),				&m_vecAccountLoadoutStrings );
		Assert( m_vecAccountLoadoutStrings.Size() <= ACCOUNT_LOADOUT_POSITION_COUNT );

		InitializeStringTable( &g_szAccountLoadoutStringsForDisplay[0],	ARRAYSIZE(g_szAccountLoadoutStringsForDisplay),	&m_vecAccountLoadoutStringsForDisplay );
		Assert( m_vecAccountLoadoutStringsForDisplay.Size() == ACCOUNT_LOADOUT_POSITION_COUNT );

		InitializeStringTable( &g_szWeaponTypeSubstrings[0],		ARRAYSIZE(g_szWeaponTypeSubstrings),		&m_vecWeaponTypeSubstrings );
		Assert( m_vecWeaponTypeSubstrings.Size() == TF_WPN_TYPE_COUNT );
	}

	// scripts/items/items_mod.txt is the mod schema: new attributes and the
	// b-prefixed items. Merged before init so they parse with everything else.
	MergeItemsModFile( pKVRawDefinition );

	SCHEMA_INIT_SUBSTEP( CEconItemSchema::BInitSchema( pKVRawDefinition, pVecErrors ) );

	// Shipped items_game.txt used to end at Guard Dog, with the account index
	// on 16. Later classes land on that index. ExtendLastValidClass moves the
	// account index if a class lands on it. items_game.txt is updated too.
	ExtendLastValidClass( TF_CLASS_MERCENARY );
	ExtendLastValidItemSlot( (equipped_slot_t)( CLASS_LOADOUT_POSITION_COUNT - 1 ) );

	KeyValues *pKVMvmMaps = pKVRawDefinition->FindKey( "mvm_maps" );
	SCHEMA_INIT_SUBSTEP( BInitMvmMissions( pKVMvmMaps, pVecErrors ) );

	KeyValues *pKVMvmTours = pKVRawDefinition->FindKey( "mvm_tours" );
	SCHEMA_INIT_SUBSTEP( BInitMvmTours( pKVMvmTours, pVecErrors ) );

	KeyValues *pKVMMCats = pKVRawDefinition->FindKey( "matchmaking_categories" );
	SCHEMA_INIT_SUBSTEP( BInitMMCategories( pKVMMCats, pVecErrors ) );

	KeyValues *pKVMasterMaps = pKVRawDefinition->FindKey( "master_maps_list" );
	SCHEMA_INIT_SUBSTEP( BInitMaps( pKVMasterMaps, pVecErrors ) );

	KeyValues *pKVMaps = pKVRawDefinition->FindKey( "maps" );
	SCHEMA_INIT_SUBSTEP( BInitGameModes( pKVMaps, pVecErrors ) );
	SCHEMA_INIT_SUBSTEP( BPostInitMaps( pVecErrors ) );

	// This needs to happen BEFORE we get the quest objectives since they're going to reference these.
	KeyValues *pKVQuestObjectiveConditions = pKVRawDefinition->FindKey( "quest_objective_conditions" );
	SCHEMA_INIT_SUBSTEP( BInitQuestObjectiveConditions( pKVQuestObjectiveConditions, pVecErrors ) );

	KeyValues* pKVWarDefs = pKVRawDefinition->FindKey( "war_definitions" );
	SCHEMA_INIT_SUBSTEP( BInitWarDefs( pKVWarDefs, pVecErrors ) );

#ifdef GAME_DLL
	IGameEvent * event = gameeventmanager->CreateEvent( "schema_updated" );
	if ( event )
	{
		gameeventmanager->FireEvent( event, true );
	}
#elif defined( CLIENT_DLL )
	IGameEvent * event = gameeventmanager->CreateEvent( "schema_updated" );
	if ( event )
	{
		gameeventmanager->FireEventClientSide( event );
	}
#endif

	return SCHEMA_INIT_SUCCESS();
}

bool CTFItemSchema::BPostSchemaInit( CUtlVector<CUtlString> *pVecErrors )
{
	bool bAllSuccessful = true;
	bAllSuccessful &= CEconItemSchema::BPostSchemaInit( pVecErrors );

	// Jarate, Mad Milk, and every reskin of either. They are chemist
	// blueprints now, not sniper or scout secondaries.
	const CEconItemSchema::ItemDefinitionMap_t &mapItems = GetItemDefinitionMap();
	FOR_EACH_MAP_FAST( mapItems, i )
	{
		CTFItemDefinition *pDef = static_cast<CTFItemDefinition *>( mapItems[i] );
		if ( !pDef )
			continue;
		const char *pszClass = pDef->GetItemClass();
		if ( !pszClass )
			continue;
		if ( V_stricmp( pszClass, "tf_weapon_jar" ) && V_stricmp( pszClass, "tf_weapon_jar_milk" ) )
			continue;
		pDef->RestrictToChemistBlueprint();
	}

	return bAllSuccessful;
}


const char CTFItemSchema::k_rchOverrideItemLevelDescStringAttribName[] = "override item level desc string";

const char CTFItemSchema::k_rchMvMTicketItemDefName[] = "Tour of Duty Ticket";
const char CTFItemSchema::k_rchMvMSquadSurplusVoucherItemDefName[] = "MvM Squad Surplus Voucher";
const char CTFItemSchema::k_rchMvMPowerupBottleItemDefName[] = "Power Up Canteen (MvM)";
const char CTFItemSchema::k_rchMvMChallengeCompletedMaskAttribName[] = "mvm completed challenges bitmask";
const char CTFItemSchema::k_rchLadderPassItemDefName[] = "Competitive Matchmaking Official";

//-----------------------------------------------------------------------------
// Purpose:
//-----------------------------------------------------------------------------
const char *s_pszGameModes[] =
{
	"payload",					// kGameCategory_Escort
	"ctf",						// kGameCategory_CTF
	"attack_defense",			// kGameCategory_AttackDefense
	"koth",						// kGameCategory_Koth
	"capture_point",			// kGameCategory_CP
	"payload_race",				// kGameCategory_EscortRace
	"event_mix",				// kGameCategory_EventMix
	"special_delivery",			// kGameCategory_SD
	"",							// kGameCategory_Quickplay
	"event_24_7",				// kGameCategory_Event247,
	"arena",					// kGameCategory_Arena
	"robot_destruction",		// kGameCategory_RobotDestruction
	"powerup",					// kGameCategory_Powerup
	"featured",					// kGameCategory_Featured
	"passtime",					// kGameCategory_Passtime
	"community_update",			// kGameCategory_Community_Update
	"misc",						// kGameCategory_Misc
	"competitive_6v6",			// kGameCategory_Competitive_6v6
	"other",					// kGameCategory_Other
	"halloween",				// kGameCategory_Halloween
	"specialevent_placeholder",	// kGameCategory_Competitive_12v12
	"christmas"					// kGameCategory_Christmas
};
COMPILE_TIME_ASSERT( ARRAYSIZE( s_pszGameModes ) == eNumGameCategories );

static const char *s_pszQuickplayMatchTypes[] =
{
	"advanced_only",			// kQuickplay_AdvancedUsersOnly (default)
	"all_users",				// kQuickplay_AllUsers
	"disabled",					// kQuickplay_Disabled
};
COMPILE_TIME_ASSERT( ARRAYSIZE( s_pszQuickplayMatchTypes ) == kQuickplayTypeCount );

static const char *s_pszMvMBadgeContractPointsAttributes[] =
{
	NULL, // we don't support normal for contract
	"mvm contract points intermediate",
	"mvm contract points advanced",
	"mvm contract points expert",
	NULL, // should we do haunted?
};
COMPILE_TIME_ASSERT( ARRAYSIZE( s_pszMvMBadgeContractPointsAttributes ) == k_EMvMChallengeDifficultyLastValid );

const char *CTFItemSchema::GetMvMBadgeContractPointsAttributeName( EMvMChallengeDifficulty difficulty )
{
	if ( difficulty != k_EMvMChallengeDifficulty_Invalid )
		return s_pszMvMBadgeContractPointsAttributes[ difficulty - 1 ];

	return NULL;
}

static const char *s_pszMvMBadgeContractLevelAttributes[] =
{
	NULL, // we don't support normal for contract
	"mvm contract level intermediate",
	"mvm contract level advanced",
	"mvm contract level expert",
	NULL, // should we do haunted?
};
COMPILE_TIME_ASSERT( ARRAYSIZE( s_pszMvMBadgeContractLevelAttributes ) == k_EMvMChallengeDifficultyLastValid );

const char *CTFItemSchema::GetMvMBadgeContractLevelAttributeName( EMvMChallengeDifficulty difficulty )
{
	if ( difficulty != k_EMvMChallengeDifficulty_Invalid )
		return s_pszMvMBadgeContractLevelAttributes[ difficulty - 1 ];

	return NULL;
}

const char* s_pszMMTypes[] =
{
	"special_events",
	"core",
	"alternative",
	"competitive_6v6",
	"specialevent_placeholder",
};
COMPILE_TIME_ASSERT( ARRAYSIZE( s_pszMMTypes ) == kMatchmakingTypeCount );

bool CTFItemSchema::BInitMMCategories( KeyValues *pKVCategories, CUtlVector<CUtlString> *pVecErrors )
{
	m_mapMMGroups.PurgeAndDeleteElements();

	FOR_EACH_TRUE_SUBKEY( pKVCategories, pKVCategory )
	{
		int nCatType = StringFieldToInt( pKVCategory->GetName(), s_pszMMTypes, ARRAYSIZE( s_pszMMTypes ) );
		SCHEMA_INIT_CHECK( nCatType != -1, "BInitMMCategories: unknown mm category type '%s'", pKVCategory->GetName() );
		EMatchmakingGroupType eType = (EMatchmakingGroupType)nCatType;

		SchemaMMGroup_t *pCat = m_mapMMGroups[ m_mapMMGroups.Insert( eType, new SchemaMMGroup_t() ) ];
		pCat->m_pszName = pKVCategory->GetName();
		pCat->m_eMMGroup = eType;
		pCat->m_pszLocalizedName = pKVCategory->GetString( "localized_name" );
		pCat->m_nMaxExcludes = pKVCategory->GetInt( "max_excludes", -1 );
		SCHEMA_INIT_CHECK( pCat->m_nMaxExcludes != -1, "BInitMMCategories: missing 'max_excludes' for mm category type '%s'", pKVCategory->GetName() );

		KeyValues* pKVValidMatchGroups = pKVCategory->FindKey( "valid_match_groups" );
		if ( pKVValidMatchGroups )
		{
			FOR_EACH_SUBKEY( pKVValidMatchGroups, pKVGroup )
			{
				ETFMatchGroup eGroup = (ETFMatchGroup)StringFieldToInt( pKVGroup->GetName(), s_pszMatchGroups, (int)ETFMatchGroup_ARRAYSIZE, false );
				pCat->m_bitsValidMMGroups.Set( eGroup, 1 );
			}
		}
	}

	return SCHEMA_INIT_SUCCESS();
}

bool SchemaGameCategory_t::PassesRestrictions() const
{
	if ( m_vecRestrictions.Count() <= 0 )
		return true;

	FOR_EACH_VEC( m_vecRestrictions, i )
	{
		switch ( m_vecRestrictions[i].m_eType )
		{
		case kMatchmakingGameModeRestrictionType_Holiday:
			if ( UTIL_IsHolidayActive( m_vecRestrictions[i].m_nValue ) )
				return true;
			break;
		case kMatchmakingGameModeRestrictionType_Operation:
			if ( GetItemSchema() )
			{
				for ( int iOperation = GetItemSchema()->GetOperationDefinitions().First();
				      GetItemSchema()->GetOperationDefinitions().IsValidIndex( iOperation );
				      iOperation = GetItemSchema()->GetOperationDefinitions().Next( iOperation ) )
				{
					CEconOperationDefinition *pOperation = GetItemSchema()->GetOperationDefinitions()[iOperation];
					if ( pOperation && pOperation->IsActive() )
					{
						if ( Q_stricmp( pOperation->GetName(), m_vecRestrictions[i].m_strValue ) == 0 )
							return true;
					}
				}
			}
			break;
		default:
			break;
		}
	}

	return false;
}


//-----------------------------------------------------------------------------
// Purpose:
//-----------------------------------------------------------------------------
bool CTFItemSchema::BInitGameModes( KeyValues *pKVMaps, CUtlVector<CUtlString> *pVecErrors )
{
	m_mapGameCategories.PurgeAndDeleteElements();

	if ( NULL == pKVMaps )
		return true;

	FOR_EACH_TRUE_SUBKEY( pKVMaps, pKVGameMode )
	{
		int iGameType = StringFieldToInt( pKVGameMode->GetName(), s_pszGameModes, ARRAYSIZE( s_pszGameModes ) );
		SCHEMA_INIT_CHECK( iGameType != -1,
			"BInitMaps(): unknown game type '%s'", pKVGameMode->GetName() );

		EGameCategory eGameType = (EGameCategory)iGameType;

		SchemaGameCategory_t* pGameMode = m_mapGameCategories[ m_mapGameCategories.Insert( eGameType, new SchemaGameCategory_t() ) ];
		pGameMode->m_eGameCategory = eGameType;
		pGameMode->m_pszLocalizedName = pKVGameMode->GetString( "localized_name", NULL );
		pGameMode->m_pszLocalizedDesc = pKVGameMode->GetString( "localized_desc", NULL );
		pGameMode->m_pszListImage	  = pKVGameMode->GetString( "list_image", NULL );
		pGameMode->m_pszName		  = pKVGameMode->GetName();
		pGameMode->m_pszMMType		  = pKVGameMode->GetString( "mm_type" );
		int nMMType = StringFieldToInt( pKVGameMode->GetString( "mm_type" ), s_pszMMTypes, ARRAYSIZE( s_pszMMTypes ) );
		if ( nMMType != (int)kMatchmakingType_None )
		{
			EMatchmakingGroupType eMMType = (EMatchmakingGroupType)nMMType;
			auto idx = m_mapMMGroups.Find( eMMType );
			SCHEMA_INIT_CHECK( idx != m_mapMMGroups.InvalidIndex(), "mm_type '%s' does not have a matchmaking_categories entry", pKVGameMode->GetString( "mm_type" ) );
			SCHEMA_INIT_CHECK( pGameMode->m_pszLocalizedName != NULL, "game mode '%s' missing localized name!", pKVGameMode->GetName() );
			SCHEMA_INIT_CHECK( pGameMode->m_pszLocalizedDesc != NULL, "game mode '%s' missing localized desc!", pKVGameMode->GetName() );
			SCHEMA_INIT_CHECK( pGameMode->m_pszListImage != NULL, "game mode '%s' missing list image!", pKVGameMode->GetName() );
			pGameMode->m_pMMGroup = m_mapMMGroups[ idx ];
			m_mapMMGroups[ idx ]->m_vecModes.AddToTail( pGameMode );

			KeyValues *pKVRestrictions = pKVGameMode->FindKey( "restrictions" );
			if ( pKVRestrictions )
			{
				FOR_EACH_SUBKEY( pKVRestrictions, pKVRestriction )
				{
					EMatchmakingGameModeRestrictionType eType = kMatchmakingGameModeRestrictionType_None;
					int nValue = -1;
					const char *pszValue = NULL;

					const char *pszType = pKVRestriction->GetName();
					if ( Q_stricmp( pszType, "holiday" ) == 0 )
					{
						eType = kMatchmakingGameModeRestrictionType_Holiday;
						nValue = UTIL_GetHolidayForString( pKVRestriction->GetString() );
					}
					else if ( Q_stricmp( pszType, "operation" ) == 0 )
					{
						eType = kMatchmakingGameModeRestrictionType_Operation;
						pszValue = pKVRestriction->GetString();
					}

					if ( eType != kMatchmakingGameModeRestrictionType_None )
					{
						int iIndex = pGameMode->m_vecRestrictions.AddToTail();
						pGameMode->m_vecRestrictions[iIndex].m_eType = eType;
						pGameMode->m_vecRestrictions[iIndex].m_nValue = nValue;
						pGameMode->m_vecRestrictions[iIndex].m_strValue = pszValue;
					}
				}
			}
		}

		KeyValues *pKVMapList = pKVGameMode->FindKey( "maplist" );
		if ( pKVMapList )
		{
			FOR_EACH_TRUE_SUBKEY( pKVMapList, pKVMap )
			{
				MapDef_t* pMap = const_cast< MapDef_t* >( GetMasterMapDefByName( pKVMap->GetString( "name" ) ) );
				SCHEMA_INIT_CHECK ( pMap != NULL, "Map %s listed in game mode %s doesn't exist!", pKVMap->GetString( "name" ), pGameMode->m_pszName );
				pMap->m_vecAssociatedGameCategories.AddToTail( eGameType );
				pGameMode->AddMap( pMap, pKVMap->GetBool( "enabled" ) );
			}
		}

		SCHEMA_INIT_CHECK( pGameMode->m_vecEnabledMaps.Count(), "BInitMaps(): ERROR!! No valid maps for game type %s (at least one must be \"enabled\" in _maps.txt).", pKVGameMode->GetName() );
	}
	return SCHEMA_INIT_SUCCESS();
}

//-----------------------------------------------------------------------------
// Purpose:
//-----------------------------------------------------------------------------
bool CTFItemSchema::BInitMaps( KeyValues *pKVMaps, CUtlVector<CUtlString> *pVecErrors )
{
	m_vecMasterListOfMaps.PurgeAndDeleteElements();

	FOR_EACH_TRUE_SUBKEY( pKVMaps, pKVMap )
	{
		const char* pszMapStampname = pKVMap->GetString( "maptoken", "" );
		MapDef_t* pMap = new MapDef_t( pszMapStampname );

		pMap->pszMapName = pKVMap->GetString( "name", NULL );
		SCHEMA_INIT_CHECK( pMap->pszMapName != NULL,
			"BInitMaps(): missing map name for master map entry %s.", pKVMap->GetName() );
	
		pMap->m_nDefIndex				= V_atoi( pKVMap->GetName() );
		pMap->pszMapNameLocKey			= pKVMap->GetString( "localizedname", NULL );

		SCHEMA_INIT_CHECK( (pMap->mapStampDef == NULL) == (pszMapStampname[0] == '\0'),
			"BInitGameModes(): unable to find map stamp definition '%s' for map '%s'.", pszMapStampname, pMap->pszMapName );
				
		pMap->pszMapNameLocKey			= pKVMap->GetString( "localizedname", NULL );
		pMap->pszAuthorsLocKey			= pKVMap->GetString( "authors", NULL );
		pMap->pszStrangePrefixLocKey	= pKVMap->GetString( "strangeprefixtoken", NULL );
		pMap->m_nStatsIdentifier		= pKVMap->GetInt( "statsidentifier", -1 );

		// initialize from optional "tags" block
		KeyValues *pKVTags = pKVMap->FindKey( "tags" );
		if ( pKVTags )
		{
			FOR_EACH_SUBKEY( pKVTags, pKVTag )
			{
				pMap->vecTags.AddToTail( GetHandleForTag( pKVTag->GetName() ) );
			}
		}

		// Init rolling match tags
		pKVTags = pKVMap->FindKey( "rolling_match_tags" );
		if ( pKVTags )
		{
			FOR_EACH_SUBKEY( pKVTags, pKVTag )
			{
				pMap->m_vecRollingMatchTags.AddToTail( GetHandleForTag( pKVTag->GetName() ) );
			}
		}
		
		// Init rolling match targets
		pKVTags = pKVMap->FindKey( "rolling_match_target_tags" );
		if ( pKVTags )
		{
			FOR_EACH_SUBKEY( pKVTags, pKVTag )
			{
				pMap->m_vecRollingMatchTargets.AddToTail( { GetHandleForTag( pKVTag->GetName() ), pKVTag->GetFloat( "weight", 1.f ) } );
			}
		}

		m_vecMasterListOfMaps.AddToTail( pMap );
	}

	return true;
}

bool CTFItemSchema::BPostInitMaps( CUtlVector<CUtlString> *pVecErrors )
{
	//
	// Go through each map and check if any of the other maps have a matching tag.  If it does,
	// add it as a map that we could roll for a rolling match "next map" vote.  We're doing this
	// now so we don't compute it every time choose maps to vote on
	//
	FOR_EACH_VEC( m_vecMasterListOfMaps, i )
	{
		MapDef_t* pMapOuter = m_vecMasterListOfMaps[ i ];

		bool bRequiredToHaveRollingMatchTags = false;

		// Some maps dont need to have rolling match tags (ex. MvM, the "invalid map", maps we choose because reasons )
		FOR_EACH_VEC( pMapOuter->m_vecAssociatedGameCategories, j )
		{
			const SchemaGameCategory_t* pCategory = GetItemSchema()->GetGameCategory( pMapOuter->m_vecAssociatedGameCategories[j] );

			if ( !pCategory )
			{
				continue;
			}

			const SchemaMMGroup_t* pMMGroup = pCategory->m_pMMGroup;
			if ( !pMMGroup )
			{
				continue;
			}

			if ( pCategory->m_vecEnabledMaps.Find( pMapOuter ) == pCategory->m_vecEnabledMaps.InvalidIndex() )
			{
				continue;
			}

			if ( pMMGroup->m_bitsValidMMGroups.IsBitSet( k_eTFMatchGroup_Casual_12v12 ) )
			{
				bRequiredToHaveRollingMatchTags = true;
				break;
			}
		}

		if ( !bRequiredToHaveRollingMatchTags )
			continue;

		//
		//	For each map, figure out which maps it can vote into.  Use the highest weight if it's
		//	in multiple groups.
		//
		FOR_EACH_VEC( pMapOuter->m_vecRollingMatchTargets, j )
		{
			// Figure out how many maps match this tag so we can get the weighting right
			const MapDef_t::WeightedNextMapTargets_t& tag = pMapOuter->m_vecRollingMatchTargets[ j ];
			CUtlVector< MapDef_t* > vecMatchedMaps;
			FOR_EACH_VEC( m_vecMasterListOfMaps, k )
			{
				MapDef_t *pCandidate = m_vecMasterListOfMaps[ k ];

				// Don't have ourselves as a potential target
				if ( m_vecMasterListOfMaps[ k ]->m_nDefIndex == pMapOuter->m_nDefIndex )
					continue;

				bool bEnabled = false;
				FOR_EACH_VEC( pCandidate->m_vecAssociatedGameCategories, idxCandidateCategory )
				{
					const SchemaGameCategory_t* pCategory = GetItemSchema()->GetGameCategory( pCandidate->m_vecAssociatedGameCategories[idxCandidateCategory] );

					if ( pCategory && pCategory->m_vecEnabledMaps.Find( pCandidate ) != pCategory->m_vecEnabledMaps.InvalidIndex() )
					{
						bEnabled = true;
						break;
					}
				}

				if ( !bEnabled )
				{
					continue;
				}

				if ( m_vecMasterListOfMaps[ k ]->BHasRollingMatchTag( tag.m_tag ) )
				{
					vecMatchedMaps.AddToTail( m_vecMasterListOfMaps[ k ] );
				}
			}

			// Add each map to THIS map's list
			float flTargetIndividualWeight = tag.m_flWeight / (float)vecMatchedMaps.Count();
			FOR_EACH_VEC( vecMatchedMaps, k )
			{
				pMapOuter->AddMapAsTargetWithWeight( { vecMatchedMaps[ k ]->m_nDefIndex, flTargetIndividualWeight } );
			}

			//
			// Normalize the weights so we can do scaling later on
			//
			float flMaxWeight = 0.f;
			FOR_EACH_VEC( pMapOuter->m_vecRollingMatchMaps, k )
			{
				flMaxWeight = Max( pMapOuter->m_vecRollingMatchMaps[ k ].m_flWeight, flMaxWeight );
			}

			// Normalize
			FOR_EACH_VEC( pMapOuter->m_vecRollingMatchMaps, k )
			{
				pMapOuter->m_vecRollingMatchMaps[ k ].m_flWeight = pMapOuter->m_vecRollingMatchMaps[ k ].m_flWeight / flMaxWeight;
			}
		}

		// We only have to roll one-less than the amount needed because the current map is always selected
		SCHEMA_INIT_CHECK( pMapOuter->m_vecRollingMatchMaps.Count() >= NEXT_MAP_VOTE_OPTIONS - 1, "Not enough maps with matching tags for map %s",
						   pMapOuter->pszMapName );
	}

	return true;
}


//-----------------------------------------------------------------------------
// Purpose: Inits data for quest objective conditions
//-----------------------------------------------------------------------------
bool CTFItemSchema::BInitQuestObjectiveConditions( KeyValues *pKVConditionsBlock, CUtlVector<CUtlString> *pVecErrors )
{
	m_mapQuestObjectiveConditions.PurgeAndDeleteElements();

	SCHEMA_INIT_CHECK( pKVConditionsBlock != NULL, "No quest objective conditions block found!" );

	FOR_EACH_TRUE_SUBKEY( pKVConditionsBlock, pKVCondition )
	{
		CQuestObjectiveConditionsDefinition *pNewCondition = new CQuestObjectiveConditionsDefinition();
		SCHEMA_INIT_SUBSTEP( pNewCondition->BInitFromKV( pKVCondition, pVecErrors ) );

		m_mapQuestObjectiveConditions.Insert( pNewCondition->GetDefIndex(), pNewCondition );
	}

	return SCHEMA_INIT_SUCCESS();
}

//-----------------------------------------------------------------------------
// Purpose: Post init for all quest objective conditions
//-----------------------------------------------------------------------------
bool CTFItemSchema::BObjectiveConditionsPostInit( CUtlVector<CUtlString> *pVecErrors )
{
	FOR_EACH_MAP_FAST( m_mapQuestObjectiveConditions, i )
	{
		SCHEMA_INIT_SUBSTEP( m_mapQuestObjectiveConditions[ i ]->BPostInit( pVecErrors ) );
	}

	return SCHEMA_INIT_SUCCESS();
}

//-----------------------------------------------------------------------------
// Purpose: Init all war definitions
//-----------------------------------------------------------------------------
bool CTFItemSchema::BInitWarDefs( KeyValues *pKVWarDefs, CUtlVector<CUtlString> *pVecErrors )
{
	m_mapWars.PurgeAndDeleteElements();

	FOR_EACH_TRUE_SUBKEY( pKVWarDefs, pKVWar )
	{
		CWarDefinition* pNewWarDef = new CWarDefinition();
		SCHEMA_INIT_SUBSTEP( pNewWarDef->BInitFromKV( pKVWar, pVecErrors ) );

		m_mapWars.Insert( pNewWarDef->GetDefIndex(), pNewWarDef );
	}

	return SCHEMA_INIT_SUCCESS();
}

//-----------------------------------------------------------------------------
// Purpose: Inits data for MVM maps / missions
//-----------------------------------------------------------------------------
bool CTFItemSchema::BInitMvmMissions( KeyValues *pKVMvmMaps, CUtlVector<CUtlString> *pVecErrors )
{
	m_vecMvMMaps.RemoveAll();
	m_vecMvMMissions.RemoveAll();

	if ( NULL == pKVMvmMaps )
		return true;

	// initialize the rewards sections
	bool bResult = true;
	
	FOR_EACH_TRUE_SUBKEY( pKVMvmMaps, pKVMap )
	{
		int nMapIndex = m_vecMvMMaps.AddToTail();
		MvMMap_t &map = m_vecMvMMaps[nMapIndex];
		map.m_sMap = pKVMap->GetName();
		int nMapNameLen = strlen( map.m_sMap.Get() );
		map.m_sDisplayName = pKVMap->GetString( "display_name" );

		// Locate missions
		KeyValues *pKVMissions = pKVMap->FindKey( "missions" );
		if ( pKVMissions )
		{
			// Parse mission subkeys
			FOR_EACH_TRUE_SUBKEY( pKVMissions, pKVMission )
			{
				int nMissionIndex = m_vecMvMMissions.AddToTail();		// global mission index (not map-specific)
				MvMMission_t &mission = m_vecMvMMissions[nMissionIndex];
				map.m_vecMissions.AddToTail( nMissionIndex );			// index from map -> global mission list
				mission.m_sPop = pKVMission->GetName();
				mission.m_iDisplayMapIndex = nMapIndex;
				mission.m_sDisplayName = pKVMission->GetString( "display_name" );
				mission.m_sMode = pKVMission->GetString( "mode" );
				mission.m_sMapNameActual = pKVMission->GetString( "map_file_override", map.m_sMap.Get() );
				const char *pszDiff = pKVMission->GetString( "difficulty", "" );
				mission.m_eDifficulty = GetMvMChallengeDifficultyByInternalName( pszDiff );
				mission.m_unMannUpPoints = pKVMission->GetInt( "mannup_points" );
				if ( mission.m_eDifficulty == k_EMvMChallengeDifficulty_Invalid )
				{
					pVecErrors->AddToTail( CUtlString( CFmtStr(
						"MvM mission '%s' on map %s has missing or invalid 'difficulty' value", mission.m_sPop.Get(), map.m_sMap.Get() ) ) );
					bResult = false;
					continue;
				}

				// Pop filenames are required to obey a naming convention.
				if ( ( Q_stricmp( mission.m_sPop.Get(), map.m_sMap.Get() ) != 0 )
					&& ( Q_strnicmp( mission.m_sPop.Get(), map.m_sMap.Get(), nMapNameLen ) != 0
					|| mission.m_sPop.Get()[nMapNameLen] != '_' ) )
				{
					pVecErrors->AddToTail( CUtlString( CFmtStr(
						"MvM mission '%s' on map %s does not obey map prefix naming convention", mission.m_sPop.Get(), map.m_sMap.Get() ) ) );
					bResult = false;
					continue;
				}
			}
		}
		SCHEMA_INIT_CHECK( map.m_vecMissions.Count() > 0,
			"MvM map %s doesn't have any associated missions", map.m_sMap.Get() );
	}

	return bResult;
}

//-----------------------------------------------------------------------------
// Purpose: Inits data for MVM tours (sets of missions)
//-----------------------------------------------------------------------------
bool CTFItemSchema::BInitMvmTours( KeyValues *pKVMvmTours, CUtlVector<CUtlString> *pVecErrors )
{
	m_vecMvMTours.RemoveAll();

	if ( NULL == pKVMvmTours )
		return true;

	// initialize the rewards sections
	bool bResult = true;
	
	FOR_EACH_TRUE_SUBKEY( pKVMvmTours, pKVTour )
	{
		MvMTour_t tour;
		tour.m_sTourInternalName = pKVTour->GetName();
		SCHEMA_INIT_CHECK( FindMvmMissionByName( tour.m_sTourInternalName.Get() ) < 0,
			"Duplicate MvM tour \"%s\"", tour.m_sTourInternalName.Get() );

		tour.m_sTourNameLocalizationToken = pKVTour->GetString( "tour_name" );
		SCHEMA_INIT_CHECK( tour.m_sTourNameLocalizationToken.Get() && tour.m_sTourNameLocalizationToken.Get()[0] == '#',
			"MvM tour \"%s\" didn't specify valid localization token for 'tour_name'", tour.m_sTourInternalName.Get() );
				
		const char *pszBadgeItemDefName = pKVTour->GetString( "badge_item_def" );
		tour.m_pBadgeItemDef = pszBadgeItemDefName ? GetItemSchema()->GetItemDefinitionByName( pszBadgeItemDefName ) : NULL;
		SCHEMA_INIT_CHECK( (pszBadgeItemDefName == NULL) == (tour.m_pBadgeItemDef == NULL),
			"MvM tour \"%s\" specified invalid badge definition name '%s'", tour.m_sTourInternalName.Get(), pszBadgeItemDefName );

		const char *pszDiff = pKVTour->GetString( "difficulty", "" );
		tour.m_eDifficulty = GetMvMChallengeDifficultyByInternalName( pszDiff );
		SCHEMA_INIT_CHECK( tour.m_eDifficulty != k_EMvMChallengeDifficulty_Invalid,
			"MvM tour \"%s\" specified invalid difficulty '%s'", tour.m_sTourInternalName.Get(), pszDiff );

		tour.m_bIsNew = pKVTour->GetBool( "is_new", false );

		tour.m_sLootImageName = pKVTour->GetString( "loot_image" );
		SCHEMA_INIT_CHECK( tour.m_sTourNameLocalizationToken.Get() && tour.m_sTourNameLocalizationToken.Get()[0] == '#',
			"MvM tour \"%s\" didn't specify valid localization token for 'tour_name'", tour.m_sTourInternalName.Get() );



		// Locate missions
		tour.m_nAllChallengesBits = 0;

		KeyValues *pKVMissions = pKVTour->FindKey( "missions" );
		if ( pKVMissions )
		{
			bool bContainsNonBitMissions = false;		// does this contain any missions with bit set to -1 (practice)?
			bool bContainsBitMissions = false;			// does this contain any missions with bit set to anything besides -1 (non-practice)?

			// Parse mission values
			FOR_EACH_VALUE( pKVMissions, pKVMission )
			{
				const char *pszMissionName = pKVMission->GetName();
				int iMissionBit = pKVMission->GetInt();

				// Bounds check our bits. -1 is valid because it means "don't track".
				SCHEMA_INIT_CHECK( iMissionBit >= -1 && iMissionBit <= 31,
					"MvM tour \"%s\" mission \"%s\" specifies invalid tour completion bit %i", tour.m_sTourInternalName.Get(), pszMissionName, iMissionBit );

				// Find our mission information to link to.
				int iMissionIndex = FindMvmMissionByName( pszMissionName );
				SCHEMA_INIT_CHECK( m_vecMvMMissions.IsValidIndex( iMissionIndex ),
					"MvM tour \"%s\" unable to locate mission \"%s\"", tour.m_sTourInternalName.Get(), pszMissionName );

				// Make sure the same tour doesn't contain both badge-adjusting missions and non-adjusting
				// missions.
				bContainsNonBitMissions |= (iMissionBit == -1);
				bContainsBitMissions |= (iMissionBit != -1);

				SCHEMA_INIT_CHECK( !bContainsNonBitMissions || !bContainsBitMissions,
					"MvM tour \"%s\" mission \"%s\" contains both practice (-1 bit) and non-practice missions", tour.m_sTourInternalName.Get(), pszMissionName );

				// Make sure we haven't already used this bit for this tour.
				if ( iMissionBit >= 0 )
				{
					uint32 unMask = 1U << (unsigned int)iMissionBit;
					SCHEMA_INIT_CHECK( (tour.m_nAllChallengesBits & unMask) == 0,
						"MvM tour \"%s\" mission \"%s\" re-uses bit %i", tour.m_sTourInternalName.Get(), pszMissionName, iMissionBit );

					tour.m_nAllChallengesBits |= unMask;
				}

				// Success for this mission.
				MvMTourMission_t mission;
				mission.m_iMissionIndex = iMissionIndex;
				mission.m_iBadgeSlot = iMissionBit;

				tour.m_vecMissions.AddToTail( mission );
			}
		}

		SCHEMA_INIT_CHECK( tour.m_vecMissions.Count() > 0,
			"MvM tour \"%s\" has no missions specified", tour.m_sTourInternalName.Get() );

		m_vecMvMTours.AddToTail( tour );
	}

	return bResult;
}

//-----------------------------------------------------------------------------
const CQuestObjectiveConditionsDefinition* CTFItemSchema::GetQuestObjectiveConditionByDefIndex( ObjectiveConditionDefIndex_t nDefIndex ) const
{
	return GetDefinitionByDefIndex< CQuestObjectiveConditionsDefinition, ObjectiveConditionDefIndex_t >( m_mapQuestObjectiveConditions, nDefIndex );
}


//-----------------------------------------------------------------------------
const CWarDefinition *CTFItemSchema::GetWarDefinitionByIndex( war_definition_index_t nDefIndex ) const
{
	return GetDefinitionByDefIndex< const CWarDefinition, war_definition_index_t >( m_mapWars, nDefIndex );
}

//-----------------------------------------------------------------------------
const CWarDefinition *CTFItemSchema::GetWarDefinitionByName( const char* pszDefName ) const
{
	FOR_EACH_MAP_FAST( m_mapWars, i )
	{
		if ( !V_stricmp( pszDefName, m_mapWars[i]->GetDefName() ) )
		{
			return m_mapWars[i];
		}
	}

	return NULL;
}

//-----------------------------------------------------------------------------
const char *CTFItemSchema::GetMvmMissionName( int iChallengeIndex ) const
{
	if ( iChallengeIndex == k_iMvmMissionIndex_Any )
		return "(any)";

	if ( m_vecMvMMissions.IsValidIndex( iChallengeIndex ) )
		return m_vecMvMMissions[iChallengeIndex].m_sPop.Get();

	Assert( iChallengeIndex == k_iMvmMissionIndex_NotInSchema );
	return "(invalid)";
	
}

//-----------------------------------------------------------------------------
int CTFItemSchema::FindMvmMissionByName( const char *pszMissionName ) const
{
	if ( pszMissionName == NULL || *pszMissionName == '\0' )
		return k_iMvmMissionIndex_Any;

	FOR_EACH_VEC( m_vecMvMMissions, i )
	{
		if ( !V_stricmp( m_vecMvMMissions[i].m_sPop.Get(), pszMissionName ) )
			return i;
	}
	return k_iMvmMissionIndex_NotInSchema;
}

//-----------------------------------------------------------------------------
int CTFItemSchema::FindMvmTourByName( const char *pszTourName ) const
{
	if ( pszTourName == NULL || *pszTourName == '\0' )
		return k_iMvmTourIndex_Empty;

	FOR_EACH_VEC( m_vecMvMTours, i )
	{
		if ( !V_stricmp( m_vecMvMTours[i].m_sTourInternalName.Get(), pszTourName ) )
			return i;
	}
	return k_iMvmTourIndex_NotInSchema;
}

//-----------------------------------------------------------------------------
int CTFItemSchema::FindMvmMissionInTour( int idxTour, int idxMissionInSchema ) const
{
	if ( idxTour < 0 || idxTour >= m_vecMvMTours.Count() )
		return -1;
	const MvMTour_t &tour = m_vecMvMTours[idxTour];
	FOR_EACH_VEC( tour.m_vecMissions, i )
	{
		if ( tour.m_vecMissions[i].m_iMissionIndex == idxMissionInSchema )
			return i;
	}

	// Not found
	return -1;
}

//-----------------------------------------------------------------------------
int CTFItemSchema::GetMvmMissionBadgeSlotForTour( int idxTour, int idxMissionInSchema ) const
{
	int idxMissionInTour = FindMvmMissionInTour( idxTour, idxMissionInSchema );
	if ( idxMissionInTour < 0 )
		return -1;
	int iBadgeSlot = m_vecMvMTours[idxTour].m_vecMissions[ idxMissionInTour ].m_iBadgeSlot;
	Assert( iBadgeSlot >= 0 );
	return iBadgeSlot;
}



//-----------------------------------------------------------------------------
const MapDef_t *CTFItemSchema::GetMasterMapDefByName( const char *pszSearchName ) const
{
	FOR_EACH_VEC( m_vecMasterListOfMaps, i )
	{
		if ( !V_stricmp( m_vecMasterListOfMaps[i]->pszMapName, pszSearchName ) )
			return m_vecMasterListOfMaps[i];
	}

	return NULL;
}

//-----------------------------------------------------------------------------
const MapDef_t *CTFItemSchema::GetMasterMapDefByIndex( MapDefIndex_t unIndex ) const
{
	FOR_EACH_VEC( m_vecMasterListOfMaps, i )
	{
		if ( m_vecMasterListOfMaps[i]->m_nDefIndex == unIndex )
			return m_vecMasterListOfMaps[i];
	}

	return NULL;
}

const SchemaGameCategory_t* CTFItemSchema::GetGameCategory( EGameCategory eType ) const
{
	return GetDefinitionByDefIndex< SchemaGameCategory_t, EGameCategory >( m_mapGameCategories, eType );
}

const SchemaMMGroup_t* CTFItemSchema::GetMMGroup( EMatchmakingGroupType eCat ) const
{
	return GetDefinitionByDefIndex< SchemaMMGroup_t, EMatchmakingGroupType >( m_mapMMGroups, eCat );
}

#ifdef TF_CLIENT_DLL
//-----------------------------------------------------------------------------
// Purpose: Returns the number of actual "real" items referenced by the item definition
// (i.e. items that would take up space in the backpack).  Overriding this here
// to account for map stamps and any other TF-specific item types.
//-----------------------------------------------------------------------------
int CTFItemSchema::CalculateNumberOfConcreteItems( const CEconItemDefinition *pItemDef )
{
	AssertMsg( pItemDef, "NULL item definition!  This should not happen!" );
	if ( !pItemDef )
		return 0;

	if ( pItemDef->GetItemClass() && !Q_strcmp( pItemDef->GetItemClass(), "map_token" ) )
		return 0;

	return CEconItemSchema::CalculateNumberOfConcreteItems( pItemDef );
}
#endif // TF_CLIENT_DLL

RTime32 CTFItemSchema::GetCustomExpirationDate( const char *pszExpirationDate ) const
{
	if ( !V_stricmp( pszExpirationDate, "end_of_halloween" ) )
		return EconHolidays_TerribleHack_GetHalloweenEndData();

	return CEconItemSchema::GetCustomExpirationDate( pszExpirationDate );
}

EMvMChallengeDifficulty GetMvMChallengeDifficultyByInternalName( const char *pszEnglishID )
{
	if ( !Q_stricmp( pszEnglishID, "normal" ) )
		return k_EMvMChallengeDifficulty_Normal;
	if ( !Q_stricmp( pszEnglishID, "intermediate" ) )
		return k_EMvMChallengeDifficulty_Intermediate;
	if ( !Q_stricmp( pszEnglishID, "advanced" ) )
		return k_EMvMChallengeDifficulty_Advanced;
	if ( !Q_stricmp( pszEnglishID, "expert" ) )
		return k_EMvMChallengeDifficulty_Expert;
	if ( !Q_stricmp( pszEnglishID, "haunted" ) )
		return k_EMvMChallengeDifficulty_Haunted;
	return k_EMvMChallengeDifficulty_Invalid;
}

const char *GetMvMChallengeDifficultyLocName( EMvMChallengeDifficulty eDifficulty )
{
	switch ( eDifficulty )
	{
		default:
			AssertMsg( false, "Bogus challenge difficulty" );
		case k_EMvMChallengeDifficulty_Normal:
			return "#TF_MvM_Normal";
		case k_EMvMChallengeDifficulty_Intermediate:
			return "#TF_MvM_Intermediate";
		case k_EMvMChallengeDifficulty_Advanced:
			return "#TF_MvM_Advanced";
		case k_EMvMChallengeDifficulty_Expert:
			return "#TF_MvM_Expert";
		case k_EMvMChallengeDifficulty_Haunted:
			return "#TF_MvM_Haunted";
	}
}

//-----------------------------------------------------------------------------
// Purpose:
//-----------------------------------------------------------------------------
bool CTFItemSchema::BCanStrangeFilterApplyToStrangeSlotInItem( uint32 /*strange_event_restriction_t*/ unRestrictionType, uint32 unRestrictionValue, const IEconItemInterface *pItem, int iStrangeSlot, uint32 *out_pOptionalScoreType ) const
{
	uint32 unStrangeScoreType;
	if ( !CEconItemSchema::BCanStrangeFilterApplyToStrangeSlotInItem( unRestrictionType, unRestrictionValue, pItem, iStrangeSlot, &unStrangeScoreType ) )
		return false;

	// do not apply to operation type trackers.  Makes no sense and is not intended
	if ( unStrangeScoreType == kKillEaterEvent_CosmeticOperationContractsCompleted
		|| unStrangeScoreType == kKillEaterEvent_CosmeticOperationKills
		|| unStrangeScoreType == kKillEaterEvent_CosmeticOperationContractsPoints
		|| unStrangeScoreType == kKillEaterEvent_CosmeticOperationBonusPoints
		|| unStrangeScoreType == kKillEaterEvent_ContractPointsEarned
		|| unStrangeScoreType == kKillEaterEvent_ContractPointsContributedToFriends
	) {
		return false;
	}

	// Items that can't be restored cannot have filters applied
	static CSchemaAttributeDefHandle pAttrDef_CannotRestore( "cannot restore" );
	if ( pAttrDef_CannotRestore && pItem->FindAttribute( pAttrDef_CannotRestore ) )
		return false;

	// Operation Passes cannot have filters
	static CSchemaAttributeDefHandle pAttrDef_IsOperationPass( "is_operation_pass" );
	if ( pAttrDef_IsOperationPass && pItem->FindAttribute( pAttrDef_IsOperationPass ) )
		return false;

	// Strange filters can never apply to gifts-given-out. It doesn't make any sense in any event, but
	// we also only use this for the Spirit of Giving, and didn't really intend for that to be customizable
	// like this.
	if ( unStrangeScoreType == kKillEaterEvent_GiftsGiven )
		return false;

	if ( unRestrictionType == kStrangeEventRestriction_Map )
	{
		const MapDef_t *pSchemaMap = GetItemSchema()->GetMasterMapDefByIndex( unRestrictionValue );
		if ( !pSchemaMap )
			return false;

		if ( unStrangeScoreType == kKillEaterEvent_UnderwaterKill )
		{
			// Don't allow this filter to apply to underwater kills if it's set to filter to a level where
			// no-one can go underwater.
			if ( !pSchemaMap->vecTags.HasElement( GetItemSchema()->GetHandleForTag( "map_has_deep_water" ) ) )
				return false;
		}
		else if ( unStrangeScoreType == kKillEaterEvent_DefenderKill )
		{
			// All TF game modes besides arena have some sort of objective that will count for defender
			// kills -- a flag, a capture point, or a cart.
			const SchemaGameCategory_t* pArenaCategory = GetGameCategory( kGameCategory_Arena );
			FOR_EACH_VEC( pArenaCategory->m_vecEnabledMaps, i )
			{
				if ( pSchemaMap == pArenaCategory->m_vecEnabledMaps[ i ] )
				{
					return false;
				}
			}
		}
	}
	else if (unRestrictionType == kStrangeEventRestriction_Competitive)
	{
		// Get the Current Competitive Season? Assuming its just season 1 right now
		// Just put this in the Schema somewhere I assume
		//return true;
	}

	if ( out_pOptionalScoreType )
	{
		*out_pOptionalScoreType = unStrangeScoreType;
	}

	return true;
}

//-----------------------------------------------------------------------------
// Purpose:
//-----------------------------------------------------------------------------
IEconTool *CTFItemSchema::CreateEconToolImpl( const char *pszToolType, const char *pszUseString, const char *pszUsageRestriction, item_capabilities_t unCapabilities, KeyValues *pUsageKV )
{
	if ( pszToolType )
	{
		if ( !V_stricmp( pszToolType, "tf_spellbook_page" ) )
		{
			// Error checking -- make sure we aren't setting properties in the schema that we don't support.
			if ( pszUsageRestriction )					return NULL;
				
			return new CEconTool_TFSpellbookPage( pszToolType, unCapabilities );
		}

		if ( !V_stricmp( pszToolType, "tf_event_enable" ) )
		{
			// Error checking -- make sure we aren't setting properties in the schema that we don't support.
			if ( pszUsageRestriction )					return NULL;
			if ( unCapabilities != ITEM_CAP_NONE )		return NULL;
			if ( pUsageKV )								return NULL;

			return new CEconTool_TFEventEnableHalloween( pszToolType, pszUseString );
		}
	}

	return CEconItemSchema::CreateEconToolImpl( pszToolType, pszUseString, pszUsageRestriction, unCapabilities, pUsageKV );
}



//-----------------------------------------------------------------------------
// Purpose: Register an item definition that does not live in items_game.txt.
//-----------------------------------------------------------------------------
bool CEconItemSchema::AddRuntimeItemDefinition( KeyValues *pKVItem, CUtlVector<CUtlString> *pVecErrors )
{
	if ( !pKVItem )
		return false;

	const bool bNewSchema = ItemDefIndexIsNewSchema( pKVItem->GetName() );
	const int nItemIndex = bNewSchema
		? (int)ItemDefIndexFromAltId( pKVItem->GetName() )
		: Q_atoi( pKVItem->GetName() );
	if ( bNewSchema && !IsNewItemDefinitionIndex( (item_definition_index_t)nItemIndex ) )
		return false;
	if ( nItemIndex <= 0 )
		return false;
	if ( m_mapItems.IsValidIndex( m_mapItems.Find( nItemIndex ) ) )
		return false;
	if ( pKVItem->GetString( "name", NULL ) && GetItemDefinitionByName( pKVItem->GetString( "name" ) ) )
		return false;

	CEconItemDefinition *pItemDef = CreateEconItemDefinition();
	const int nMapIndex = m_mapItems.Insert( nItemIndex, pItemDef );
	m_mapItemsSorted.Insert( nItemIndex, pItemDef );

	if ( !pItemDef->BInitFromKV( pKVItem, pVecErrors ) )
	{
		m_mapItemsSorted.Remove( nItemIndex );
		m_mapItems.RemoveAt( nMapIndex );
		delete pItemDef;
		return false;
	}

	m_mapItemsName.Insert( pItemDef->GetDefinitionName(), pItemDef );
	if ( pItemDef->IsBaseItem() )
	{
		m_mapBaseItems.Insert( nItemIndex, pItemDef );
	}
	return true;
}

//-----------------------------------------------------------------------------
// Purpose: Hand an existing unique out as a class's stock weapon.
//-----------------------------------------------------------------------------
void CEconItemSchema::NoteRuntimeBaseItem( CEconItemDefinition *pItemDef )
{
	if ( !pItemDef )
		return;

	const int nItemIndex = pItemDef->GetDefinitionIndex();
	if ( !m_mapBaseItems.IsValidIndex( m_mapBaseItems.Find( nItemIndex ) ) )
	{
		m_mapBaseItems.Insert( nItemIndex, pItemDef );
	}
}

// Local ownership for items_mod.txt. Included here, not listed in the vpc,
// so an existing Visual Studio project picks it up without a project regen.
// Do not also add newitemdefinitions.cpp to the project.
#include "newitemdefinitions.cpp"

