//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Items that are not in vanilla TF2 live in scripts/items/items_mod.txt.
// Definition ids are "b1", "b2", ... and the schema stores them as 0xB000+N.
// This file does not describe those items. It only makes the local inventory
// treat them as owned, because there is no backpack item for them.
//
// Compiled by #include from tf_item_schema.cpp. Do not also add this file to
// the Visual Studio project or the symbols will be defined twice.
//
//=============================================================================//

#include "cbase.h"
#include "newitemdefinitions.h"
#include "tf_item_schema.h"
#include "econ_item_view.h"

static bool NewItem_SharesLoadoutSlot( CTFItemDefinition *pA, CTFItemDefinition *pB )
{
	if ( !pA || !pB )
		return false;

	for ( int iClass = TF_FIRST_NORMAL_CLASS; iClass < TF_CLASS_COUNT_ALL; ++iClass )
	{
		if ( !pA->CanBeUsedByClass( iClass ) || !pB->CanBeUsedByClass( iClass ) )
			continue;

		const int iSlot = pA->GetLoadoutSlot( iClass );
		if ( iSlot >= 0 && iSlot == pB->GetLoadoutSlot( iClass ) )
			return true;
	}

	return false;
}

// The selection panel equips the first base item in a slot by clearing the
// slot. Later base items in that slot have to be real loadout entries.
static bool NewItem_IsFirstStockBaseItem( CTFItemDefinition *pDef )
{
	if ( !pDef || !pDef->IsBaseItem() || !GetItemSchema() )
		return false;

	const CEconItemSchema::BaseItemDefinitionMap_t &mapItems = GetItemSchema()->GetBaseItemDefinitionMap();
	for ( int it = 0; it != mapItems.InvalidIndex(); it = mapItems.NextInorder( it ) )
	{
		CTFItemDefinition *pOther = static_cast<CTFItemDefinition *>( mapItems[it] );
		if ( !pOther || !pOther->IsBaseItem() )
			continue;

		if ( pOther->GetDefinitionIndex() == pDef->GetDefinitionIndex() )
			return true;

		if ( NewItem_SharesLoadoutSlot( pDef, pOther ) )
			return false;
	}

	return true;
}

static bool NewItem_IsChemistPropulsionUnlock( CTFItemDefinition *pDef )
{
	// Propulsion gel, healing salve, and power putty are not weapons and not base items.
	// Each still has to be equippable in a chemist blueprint slot, one copy per slot.
	if ( !pDef || pDef->IsBaseItem() )
		return false;

	const char *pszLog = pDef->GetLogClassname();
	if ( !pszLog )
		return false;
	if ( !Q_strnicmp( pszLog, "chem_propulsion", 15 ) )
		return true;
	if ( !Q_strnicmp( pszLog, "chem_salve", 10 ) )
		return true;
	if ( !Q_strnicmp( pszLog, "chem_putty", 10 ) )
		return true;
	return !Q_strnicmp( pszLog, "chem_lubricant", 14 );
}

// Hats and other misc-slot items. Not taunts, and not a weapon that happens
// to sit in a wearable slot.
static bool NewItem_IsCosmetic( CTFItemDefinition *pDef )
{
	if ( !pDef || pDef->IsActingAsAWeapon() )
		return false;
	if ( pDef->IsActingAsAWearable() )
		return true;

	const char *pszClass = pDef->GetItemClass();
	if ( pszClass && !Q_strnicmp( pszClass, "tf_wearable", 11 ) )
		return true;

	return IsMiscSlot( pDef->GetDefaultLoadoutSlot() );
}

// items_mod weapons are owned whether or not a prefab remembered act_as_weapon.
static bool NewItem_IsLoadoutWeapon( CTFItemDefinition *pDef )
{
	if ( !pDef )
		return false;
	if ( pDef->IsActingAsAWeapon() )
		return true;
	if ( pDef->IsBaseItem() )
		return false;

	const int iSlot = pDef->GetDefaultLoadoutSlot();
	return iSlot == LOADOUT_POSITION_PRIMARY
		|| iSlot == LOADOUT_POSITION_SECONDARY
		|| iSlot == LOADOUT_POSITION_MELEE;
}

static bool NewItem_NeedsOwnedId( CTFItemDefinition *pDef )
{
	if ( !pDef || NewItem_IsFirstStockBaseItem( pDef ) )
		return false;

	if ( NewItem_IsLoadoutWeapon( pDef )
		|| NewItem_IsCosmetic( pDef )
		|| NewItem_IsChemistPropulsionUnlock( pDef )
		|| pDef->IsBaseItem() )
		return true;

	// A prefab that failed to fill act_as_weapon still has a slot. It has to
	// be selectable or the click clears the slot instead of equipping it.
	return pDef->GetDefaultLoadoutSlot() >= 0;
}

static CTFItemDefinition *NewItem_Definition( item_definition_index_t iIndex )
{
	if ( !IsNewItemDefinitionIndex( iIndex ) )
		return NULL;

	CEconItemDefinition *pDef = GetItemSchema()->GetItemDefinition( iIndex );
	if ( !pDef || pDef->GetDefinitionIndex() != iIndex )
		return NULL;

	return static_cast<CTFItemDefinition *>( pDef );
}

CEconItemView *NewItem_AlwaysOwnedView( item_definition_index_t iIndex )
{
	CTFItemDefinition *pDef = NewItem_Definition( iIndex );
	if ( !pDef )
		return NULL;

	static CUtlVector<CEconItemView *> s_Views;
	FOR_EACH_VEC( s_Views, i )
	{
		if ( s_Views[i] && s_Views[i]->GetItemDefIndex() == iIndex )
			return s_Views[i];
	}

	CEconItemView *pView = new CEconItemView();
	pView->Init( iIndex, AE_USE_SCRIPT_VALUE, AE_USE_SCRIPT_VALUE, 0 );
	if ( !pView->IsValid() )
	{
		delete pView;
		return NULL;
	}
	// Stock weapons keep INVALID_ITEM_ID so choosing them clears the slot.
	// Every other items_mod weapon or cosmetic needs an id the local loadout
	// can store. There is no Steam item, and none is required.
	if ( NewItem_NeedsOwnedId( pDef ) )
		pView->SetItemID( NewItem_FakeItemID( iIndex ) );
	s_Views.AddToTail( pView );
	return pView;
}

CEconItemView *NewItem_ViewForFakeItemID( itemid_t id )
{
	if ( !NewItem_IsFakeItemID( id ) )
		return NULL;

	return NewItem_AlwaysOwnedView( NewItem_DefIndexFromFakeItemID( id ) );
}

CEconItemView *NewItem_AlwaysOwnedViewForLogName( const char *pszLogOrName )
{
	if ( !pszLogOrName || !pszLogOrName[0] || !GetItemSchema() )
		return NULL;

	const CEconItemSchema::ItemDefinitionMap_t &mapItems = GetItemSchema()->GetItemDefinitionMap();
	FOR_EACH_MAP_FAST( mapItems, i )
	{
		CTFItemDefinition *pDef = static_cast<CTFItemDefinition *>( mapItems[i] );
		if ( !pDef )
			continue;

		const char *pszLog = pDef->GetLogClassname();
		const bool bLog = pszLog && !Q_stricmp( pszLog, pszLogOrName );
		const bool bName = pDef->GetDefinitionName() && !Q_stricmp( pDef->GetDefinitionName(), pszLogOrName );
		if ( !bLog && !bName )
			continue;

		return NewItem_AlwaysOwnedView( pDef->GetDefinitionIndex() );
	}

	return NULL;
}

static bool NewItem_RawClassCanUse( CTFItemDefinition *pDef, int iClass )
{
	if ( !pDef || !GetItemSchema() )
		return false;

	const CUtlVector<const char *> &names = GetItemSchema()->GetClassUsabilityStrings();
	if ( iClass < 0 || iClass >= names.Count() || !names[iClass] || !names[iClass][0] )
		return false;

	KeyValues *pKV = pDef->GetRawDefinition();
	KeyValues *pClasses = pKV ? pKV->FindKey( "used_by_classes" ) : NULL;
	if ( !pClasses )
		return false;

	for ( KeyValues *pClass = pClasses->GetFirstSubKey(); pClass; pClass = pClass->GetNextKey() )
	{
		if ( !Q_stricmp( pClass->GetName(), names[iClass] ) )
			return true;
	}

	return false;
}

// The per-class slot is what the loadout searches. If that bit never got set,
// the authored class and item_slot are still on the definition.
static int NewItem_UsableSlot( CTFItemDefinition *pDef, int iClass )
{
	if ( !pDef )
		return LOADOUT_POSITION_INVALID;

	if ( pDef->CanBeUsedByClass( iClass ) )
	{
		const int iSlot = pDef->GetLoadoutSlot( iClass );
		if ( iSlot >= 0 )
			return iSlot;
		return pDef->GetDefaultLoadoutSlot();
	}

	if ( !NewItem_RawClassCanUse( pDef, iClass ) )
		return LOADOUT_POSITION_INVALID;

	if ( pDef->GetDefaultLoadoutSlot() >= 0 )
		return pDef->GetDefaultLoadoutSlot();

	KeyValues *pKV = pDef->GetRawDefinition();
	const char *pszSlot = pKV ? pKV->GetString( "item_slot", "" ) : "";
	if ( !pszSlot || !pszSlot[0] )
		return LOADOUT_POSITION_INVALID;
	if ( !V_strcmp( pszSlot, "head" ) )
		pszSlot = "misc";

	EEquipType_t eEquip = pDef->GetEquipType();
	if ( eEquip == EQUIP_TYPE_INVALID )
		eEquip = EQUIP_TYPE_CLASS;
	return StringFieldToInt( pszSlot, GetItemSchema()->GetLoadoutStrings( eEquip ), true );
}

void NewItem_AddStockItemsForSlot( int iClass, int iSlot, CUtlVector<CEconItemView *> *pList )
{
	if ( !pList )
		return;

	const CEconItemSchema::ItemDefinitionMap_t &mapItems = GetItemSchema()->GetItemDefinitionMap();
	FOR_EACH_MAP_FAST( mapItems, i )
	{
		CTFItemDefinition *pDef = static_cast<CTFItemDefinition *>( mapItems[i] );
		if ( !pDef || !IsNewItemDefinitionIndex( pDef->GetDefinitionIndex() ) )
			continue;

		// Hidden items exist so a classname can be given. They are not a second
		// loadout entry for the same gun.
		if ( pDef->IsHidden() )
			continue;

		if ( NewItem_UsableSlot( pDef, iClass ) != iSlot )
			continue;

		// The selection panel appends the first base item itself. Extra
		// stock blueprints that share the slot (speed pad, jump pad) are
		// listed here so they can be equipped.
		if ( pDef->IsBaseItem() && NewItem_IsFirstStockBaseItem( pDef ) )
			continue;

		const item_definition_index_t iIndex = pDef->GetDefinitionIndex();
		bool bAlready = false;
		FOR_EACH_VEC( *pList, n )
		{
			if ( (*pList)[n] && (*pList)[n]->GetItemDefIndex() == iIndex )
			{
				bAlready = true;
				break;
			}
		}
		if ( bAlready )
			continue;

		CEconItemView *pView = NewItem_AlwaysOwnedView( iIndex );
		if ( pView )
			pList->AddToTail( pView );
	}
}
