//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: 
//
//=============================================================================

#include "cbase.h"
#include "tf_weapon_spellbook.h"
#include "tf_item_inventory.h"
#include "decals.h"
#include "tf_gamerules.h"
#include "tf_pumpkin_bomb.h"
#include "attribute_manager.h"
#include "tf_weapon_pipebomblauncher.h"

// Client specific.
#ifdef CLIENT_DLL
	#include "c_basedoor.h"
	#include "c_tf_player.h"
	#include "IEffects.h"
	#include "bone_setup.h"
	#include "c_tf_gamestats.h"
	#include "iclientmode.h"
	#include <vgui_controls/AnimationController.h>
	#include "econ_notifications.h"
	#include "gc_clientsystem.h"
	#include "tf_logic_halloween_2014.h"
	#include "tf_hud_itemeffectmeter.h"
	#include "dlight.h"
	#include "iefx.h"
	#include "engine/ivdebugoverlay.h"
	extern void AddSubKeyNamed( KeyValues *pKeys, const char *pszName );
// Server specific.
#else
	#include "doors.h"
	#include "tf_player.h"
	#include "tf_ammo_pack.h"
	#include "tf_gamestats.h"
	#include "ilagcompensationmanager.h"
	#include "collisionutils.h"
	#include "particle_parse.h"
	#include "tf_projectile_base.h"
	#include "tf_gamerules.h"
	#include "tf_fx.h"
	#include "takedamageinfo.h"
	#include "halloween/zombie/zombie.h"
	#include "halloween/eyeball_boss/eyeball_boss.h"
	#include "halloween/halloween_base_boss.h"
	#include "entity_healthkit.h"
	#include "eyeball_boss/teleport_vortex.h"
	#include "in_buttons.h"
	#include "halloween/merasmus/merasmus.h"
	#include "tf_weapon_grenade_pipebomb.h"
	#include "tf_obj_dispenser.h"
	#include "tf_weapon_flamethrower.h"
#endif

ConVar tf_test_spellindex( "tf_test_spellindex", "-1", FCVAR_CHEAT | FCVAR_REPLICATED, "Set to index to always get a specific spell" );
#ifdef GAME_DLL
ConVar tf_halloween_kart_rocketspell_speed( "tf_halloween_kart_rocketspell_speed", "1500", FCVAR_CHEAT );
ConVar tf_halloween_kart_rocketspell_lifetime( "tf_halloween_kart_rocketspell_lifetime", "0.5f", FCVAR_CHEAT );
ConVar tf_halloween_kart_rocketspell_force( "tf_halloween_kart_rocketspell_force", "900.0f", FCVAR_CHEAT );
#endif

extern ConVar tf_eyeball_boss_hover_height;
extern ConVar tf_halloween_kart_normal_speed;
extern ConVar tf_halloween_kart_dash_speed;
//=============================================================================
//
// Weapon Tables
//

// SpellBook --
IMPLEMENT_NETWORKCLASS_ALIASED( TFSpellBook, DT_TFWeaponSpellBook )

	BEGIN_NETWORK_TABLE( CTFSpellBook, DT_TFWeaponSpellBook )
#ifdef CLIENT_DLL
	RecvPropInt( RECVINFO( m_iSelectedSpellIndex ) ),
	RecvPropInt( RECVINFO( m_iSpellCharges ) ),
	RecvPropFloat( RECVINFO( m_flTimeNextSpell ) ),
	RecvPropBool( RECVINFO( m_bFiredAttack ) ),
#else
	SendPropInt( SENDINFO( m_iSelectedSpellIndex ) ),
	SendPropInt( SENDINFO( m_iSpellCharges ) ),
	SendPropFloat( SENDINFO( m_flTimeNextSpell ) ),
	SendPropBool( SENDINFO( m_bFiredAttack ) ),
#endif

	END_NETWORK_TABLE()

	BEGIN_PREDICTION_DATA( CTFSpellBook )
	END_PREDICTION_DATA()

	LINK_ENTITY_TO_CLASS( tf_weapon_spellbook, CTFSpellBook );
PRECACHE_WEAPON_REGISTER( tf_weapon_spellbook );
// -- SpellBook

#define SPELL_EMPTY		-1
#define SPELL_UNKNOWN	-2
#define SPELL_BOXING_GLOVE "models/props_halloween/hwn_spell_boxing_glove.mdl"

//=============================================================================
// Spell Data Structures
//=============================================================================
enum SpellType_t
{
	SPELL_ROCKET,
	SPELL_JAR,		// Explodes on Contact
	SPELL_SELF,
};

struct spell_data_t
{
	spell_data_t( 
		const char *pSpellUiName, 
		int iSpellCharges, 
		SpellType_t eSpelltype, 
		const char *pSpellEntityName,  
		bool (*pCastSpell)(CTFPlayer*), 
		const char *pszCastSound, 
		float flSpeedScale, 
		int iCastContext, 
		int iSpellContext,
		const char *pIconName,
		bool bAutoCast = false
	) {
		m_pSpellUiName = pSpellUiName;
		m_eSpellType = eSpelltype;
		m_pSpellEntityName = pSpellEntityName;
		m_iSpellCharges = iSpellCharges;
		m_pCastSpell = pCastSpell;
		m_pszCastSound = pszCastSound;
		m_flSpeedScale = flSpeedScale;
		m_iCastContext = iCastContext;
		m_iSpellContext = iSpellContext;
		m_pIconName = pIconName;
		m_bAutoCast = bAutoCast;
	}

	const char * m_pSpellUiName;
	SpellType_t m_eSpellType;
	const char *m_pSpellEntityName;
	int m_iSpellCharges;
	const char *m_pszCastSound;
	float m_flSpeedScale;
	int m_iCastContext;	// context for the spell caster
	int m_iSpellContext; // context for enemies who witness the spell

	bool (*m_pCastSpell)(CTFPlayer*);
	const char *m_pIconName;
	bool m_bAutoCast;
};

static const spell_data_t g_NormalSpellList[] =
{
	spell_data_t( "#TF_Spell_Fireball",			2,		SPELL_ROCKET,	"tf_projectile_spellfireball",			NULL,	"Halloween.spell_fireball_cast", 1.f,MP_CONCEPT_PLAYER_CAST_BOMB_HEAD_CURSE,	MP_CONCEPT_PLAYER_SPELL_BOMB_HEAD_CURSE,		"spellbook_fireball" ),
	spell_data_t( "#TF_Spell_Bats",				2,		SPELL_JAR,		"tf_projectile_spellbats",				NULL,	"Halloween.spell_bat_cast", 1.f,	MP_CONCEPT_PLAYER_CAST_MERASMUS_ZAP,		MP_CONCEPT_PLAYER_SPELL_MERASMUS_ZAP,	"spellbook_bats" ),
	spell_data_t( "#TF_Spell_OverHeal",			1,		SPELL_SELF,		NULL,	CTFSpellBook::CastSelfHeal,				"Halloween.spell_overheal", 1.f,	MP_CONCEPT_PLAYER_CAST_SELF_HEAL,			MP_CONCEPT_PLAYER_SPELL_SELF_HEAL,		"spellbook_overheal" ),
	spell_data_t( "#TF_Spell_MIRV",				1,		SPELL_JAR,		"tf_projectile_spellmirv",				NULL,	"Halloween.spell_mirv_cast", 1.f,	MP_CONCEPT_PLAYER_CAST_MIRV,				MP_CONCEPT_PLAYER_SPELL_MIRV,			"spellbook_mirv" ),																													
	spell_data_t( "#TF_Spell_BlastJump",		2,		SPELL_SELF,		NULL,	CTFSpellBook::CastRocketJump,			"Halloween.spell_blastjump", 1.f,	MP_CONCEPT_PLAYER_CAST_BLAST_JUMP,			MP_CONCEPT_PLAYER_SPELL_BLAST_JUMP,		"spellbook_blastjump"),
	spell_data_t( "#TF_Spell_Stealth",			1,		SPELL_SELF,		NULL,	CTFSpellBook::CastSelfStealth,			"Halloween.spell_stealth", 1.f,		MP_CONCEPT_PLAYER_CAST_STEALTH,				MP_CONCEPT_PLAYER_SPELL_STEALTH,		"spellbook_stealth"),
	spell_data_t( "#TF_Spell_Teleport",			2,		SPELL_JAR,		"tf_projectile_spelltransposeteleport",	NULL,	"Halloween.spell_teleport", 1.f,	MP_CONCEPT_PLAYER_CAST_TELEPORT,			MP_CONCEPT_PLAYER_SPELL_TELEPORT,		"spellbook_teleport"),
};

static const int g_NavMeshSpells = 2; // Number of spells in this list that require a navmesh, they must be at the end of this array
static const spell_data_t g_RareSpellList[] =
{
	spell_data_t( "#TF_Spell_LightningBall",	1,		SPELL_ROCKET,	"tf_projectile_lightningorb",			NULL,	"Halloween.spell_lightning_cast", 0.4f,	MP_CONCEPT_PLAYER_CAST_LIGHTNING_BALL,		MP_CONCEPT_PLAYER_SPELL_LIGHTNING_BALL,		"spellbook_lightning"),
	spell_data_t( "#TF_Spell_Athletic",			1,		SPELL_SELF,		NULL,	CTFSpellBook::CastSelfSpeedBoost,		"Halloween.spell_athletic", 1.f,	MP_CONCEPT_PLAYER_CAST_MOVEMENT_BUFF,			MP_CONCEPT_PLAYER_SPELL_MOVEMENT_BUFF,		"spellbook_athletic"),
	spell_data_t( "#TF_Spell_Meteor",			1,		SPELL_JAR,		"tf_projectile_spellmeteorshower",		NULL,	"Halloween.spell_meteor_cast", 1.f,	MP_CONCEPT_PLAYER_CAST_METEOR_SWARM,			MP_CONCEPT_PLAYER_SPELL_METEOR_SWARM,		"spellbook_meteor"),
	spell_data_t( "#TF_Spell_SpawnBoss",		1,		SPELL_JAR,		"tf_projectile_spellspawnboss",			NULL,	"Halloween.Merasmus_Spell", 1.f,	MP_CONCEPT_PLAYER_CAST_MONOCULOUS,				MP_CONCEPT_PLAYER_SPELL_MONOCULOUS,			"spellbook_boss"),
	spell_data_t( "#TF_Spell_SkeletonHorde",	1,		SPELL_JAR,		"tf_projectile_spellspawnhorde",		NULL,	"Halloween.spell_skeleton_horde_cast", 1.f,	MP_CONCEPT_PLAYER_CAST_SKELETON_HORDE,	MP_CONCEPT_PLAYER_SPELL_SKELETON_HORDE,		"spellbook_skeleton"),
};

static const spell_data_t g_KartSpellList[] =
{
	// Kart Spells
	spell_data_t( "#TF_Spell_Fireball",			1,		SPELL_ROCKET,	"tf_projectile_spellkartorb",			NULL, "Halloween.spell_fireball_cast", 1.f,		MP_CONCEPT_PLAYER_CAST_MERASMUS_ZAP,		MP_CONCEPT_PLAYER_SPELL_MERASMUS_ZAP, "../hud/Punchglove_icon" ),
	spell_data_t( "#TF_Spell_BlastJump",		1,		SPELL_SELF,		NULL,	CTFSpellBook::CastKartRocketJump,			"Halloween.spell_blastjump", 1.f,	MP_CONCEPT_PLAYER_CAST_BLAST_JUMP,			MP_CONCEPT_PLAYER_SPELL_BLAST_JUMP,		"../hud/Parachute_icon"),
	spell_data_t( "#TF_Spell_OverHeal",			1,		SPELL_SELF,		NULL,	CTFSpellBook::CastKartUber,				"Halloween.spell_overheal", 1.f,		MP_CONCEPT_PLAYER_CAST_SELF_HEAL,			MP_CONCEPT_PLAYER_SPELL_SELF_HEAL,		"spellbook_overheal" ),
	spell_data_t( "#TF_Spell_BombHead",			1,		SPELL_SELF,		NULL,	CTFSpellBook::CastKartBombHead,				"Halloween.spell_overheal", 1.f,	MP_CONCEPT_PLAYER_CAST_FIREBALL,		MP_CONCEPT_PLAYER_SPELL_FIREBALL,		"../hud/bombhead_icon" ),
};

// Wheel of Fate. Not rolled by the Halloween book. Witch cards only.
// Icons are the death_wheel materials the wheel HUD shows for that wedge.
static const spell_data_t g_FateSpellList[] =
{
	spell_data_t( "#TF_Spell_HeadFate",		1, SPELL_JAR,	"tf_projectile_spellheadfate",		NULL,							"Halloween.MerasmusWheelBigHead",		1.f, MP_CONCEPT_PLAYER_CAST_METEOR_SWARM,	MP_CONCEPT_PLAYER_SPELL_METEOR_SWARM,	"..\\HUD\\death_wheel_5" ),
	spell_data_t( "#TF_Spell_JarateRain",	1, SPELL_JAR,	"tf_projectile_spelljaraterain",	NULL,							"Halloween.MerasmusWheelJarate",		1.f, MP_CONCEPT_PLAYER_CAST_METEOR_SWARM,	MP_CONCEPT_PLAYER_SPELL_METEOR_SWARM,	"..\\HUD\\death_wheel_whammy" ),
	spell_data_t( "#TF_Spell_Uber",			1, SPELL_SELF,	NULL,								CTFSpellBook::CastUber,		"Halloween.MerasmusWheelUber",			1.f, MP_CONCEPT_PLAYER_CAST_SELF_HEAL,		MP_CONCEPT_PLAYER_SPELL_SELF_HEAL,		"..\\HUD\\death_wheel_6" ),
	spell_data_t( "#TF_Spell_LowGravity",	1, SPELL_JAR,	"tf_projectile_spelllowgravity",	NULL,							"Halloween.MerasmusWheelGravity",		1.f, MP_CONCEPT_PLAYER_CAST_TELEPORT,		MP_CONCEPT_PLAYER_SPELL_TELEPORT,		"..\\HUD\\death_wheel_4" ),
	spell_data_t( "#TF_Spell_SuperJump",	1, SPELL_SELF,	NULL,								CTFSpellBook::CastSuperJump,	"Halloween.MerasmusWheelSuperJump",		1.f, MP_CONCEPT_PLAYER_CAST_MOVEMENT_BUFF,	MP_CONCEPT_PLAYER_SPELL_MOVEMENT_BUFF,	"..\\HUD\\death_wheel_1" ),
	spell_data_t( "#TF_Spell_Crits",		1, SPELL_SELF,	NULL,								CTFSpellBook::CastCrits,		"Halloween.MerasmusWheelCrits",			1.f, MP_CONCEPT_PLAYER_CAST_SELF_HEAL,		MP_CONCEPT_PLAYER_SPELL_SELF_HEAL,		"..\\HUD\\death_wheel_7" ),
	spell_data_t( "#TF_Spell_SuperSpeed",	1, SPELL_SELF,	NULL,								CTFSpellBook::CastSuperSpeed,	"Halloween.MerasmusWheelSuperSpeed",	1.f, MP_CONCEPT_PLAYER_CAST_MOVEMENT_BUFF,	MP_CONCEPT_PLAYER_SPELL_MOVEMENT_BUFF,	"..\\HUD\\death_wheel_3" ),
	spell_data_t( "#TF_Spell_BleedBurn",	1, SPELL_SELF,	NULL,								CTFSpellBook::CastBleedBurn,	"Halloween.MerasmusWheelBurn",			1.f, MP_CONCEPT_PLAYER_CAST_FIREBALL,		MP_CONCEPT_PLAYER_SPELL_FIREBALL,		"..\\HUD\\death_wheel_whammy" ),
	// Appended. The witch catalog addresses the entries above by +0..+7.
	spell_data_t( "#TF_Spell_Dance",		1, SPELL_JAR,	"tf_projectile_spelldance",			NULL,							"Halloween.dance_howl",					1.f, MP_CONCEPT_PLAYER_CAST_MERASMUS_ZAP,	MP_CONCEPT_PLAYER_SPELL_MERASMUS_ZAP,	"..\\HUD\\death_wheel_8" ),
	spell_data_t( "#TF_Spell_BleedBurn",	1, SPELL_JAR,	"tf_projectile_spellbleed",			NULL,							"Halloween.MerasmusWheelBurn",			1.f, MP_CONCEPT_PLAYER_CAST_FIREBALL,		MP_CONCEPT_PLAYER_SPELL_FIREBALL,		"..\\HUD\\death_wheel_whammy" ),
};

// Do not allow all spells in doomsday
static const int g_doomsdayNormalSpellIndexList[] =
{
	0,	//Fireball
	0,	//Fireball x2
	2,	//overheal
	4,	//Jump
	5,	//Stealth
	6,	//Teleport
	6,	//Teleport
};

static const int g_doomsdayRareSpellIndexList[] =
{
	ARRAYSIZE( g_NormalSpellList ) + 0,		// Lightning
	ARRAYSIZE( g_NormalSpellList ) + 1,		// Mini
	ARRAYSIZE( g_NormalSpellList ) + 2,		// Meteor
	ARRAYSIZE( g_NormalSpellList ) + 0,		// Lightning
	ARRAYSIZE( g_NormalSpellList ) + 1,		// Mini
	ARRAYSIZE( g_NormalSpellList ) + 2,		// Meteor
	ARRAYSIZE( g_NormalSpellList ) + 3		// Boss / Monoculus.  Smaller chance
};

// Regular SpellList
// summons removed. Teleport is allowed; its check box stops it in map gaps.
static const int g_generalSpellIndexList[] =
{
	0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 6, 6, 6, 6,
	ARRAYSIZE ( g_NormalSpellList ) + 0, 
	ARRAYSIZE ( g_NormalSpellList ) + 1, 
	ARRAYSIZE ( g_NormalSpellList ) + 2
};

int GetTotalSpellCount( CTFPlayer *pPlayer )
{
	int iSpellCount = ARRAYSIZE( g_NormalSpellList ) + ARRAYSIZE( g_RareSpellList );
	if ( pPlayer && pPlayer->m_Shared.InCond( TF_COND_HALLOWEEN_KART ) )
	{
		iSpellCount += ARRAYSIZE( g_KartSpellList );
	}
	return iSpellCount;
}

bool IsRareSpell( int iSpellIndex )
{
	if ( tf_test_spellindex.GetInt() > 0 )
	{
		iSpellIndex = tf_test_spellindex.GetInt();
	}

	return ( ( iSpellIndex >= ARRAYSIZE( g_NormalSpellList ) ) && ( iSpellIndex < ARRAYSIZE( g_NormalSpellList ) + ARRAYSIZE( g_RareSpellList ) ) );
}

const spell_data_t* GetSpellData( int iSpellIndex )
{
	if ( tf_test_spellindex.GetInt() > -1 )
	{
		iSpellIndex = tf_test_spellindex.GetInt();
	}

	if ( iSpellIndex < 0 )
		return NULL;

	const int nNormalSpellCount = ARRAYSIZE( g_NormalSpellList );
	if ( iSpellIndex < nNormalSpellCount )
		return &g_NormalSpellList[ iSpellIndex ];

	const int nRareSpellRange = nNormalSpellCount + ARRAYSIZE( g_RareSpellList );
	if ( iSpellIndex < nRareSpellRange )
		return &g_RareSpellList[ iSpellIndex - nNormalSpellCount ];

	const int nKartSpellRange = nRareSpellRange + ARRAYSIZE( g_KartSpellList );
	if ( iSpellIndex < nKartSpellRange )
		return &g_KartSpellList[ iSpellIndex - nRareSpellRange];

	const int nFateSpellRange = nKartSpellRange + ARRAYSIZE( g_FateSpellList );
	if ( iSpellIndex < nFateSpellRange )
		return &g_FateSpellList[ iSpellIndex - nKartSpellRange ];

	return NULL;
}

//-----------------------------------------------------------------------------
// Witch. Four equipped spells. Defaults are stealth, teleport, fireball, lightning.
// Blast jump is not a card. Gilded Glory replaces Teleport with it.
//-----------------------------------------------------------------------------
struct witch_spell_catalog_t
{
	int m_iGameIndex;
	int m_iManaCost;
	int m_iHomeSlot;
	const char *m_pszStem;
	const char *m_pszIcon;
};

static const witch_spell_catalog_t s_WitchCatalog[WITCH_SPELL_TYPE_COUNT] =
{
	{ 5,										50,		0,	"spell_stealth",	"spellbook_stealth" },
	{ 6,										50,		1,	"spell_teleport",	"spellbook_teleport" },
	{ 0,										50,		2,	"spell_fireball",	"spellbook_fireball" },
	{ ARRAYSIZE( g_NormalSpellList ) + 0,		75,		3,	"spell_lightning",	"spellbook_lightning" },
	{ 4,										25,		-1,	"spell_blastjump",	"spellbook_blastjump" },
	{ ARRAYSIZE( g_NormalSpellList ) + 1,		75,		-1,	"spell_athletic",	"spellbook_athletic" },
	{ 3,										25,		-1,	"spell_mirv",		"spellbook_mirv" },
	{ 1,										50,		-1,	"spell_bats",		"spellbook_bats" },
	{ 2,										100,	-1,	"spell_overheal",	"spellbook_overheal" },
	{ ARRAYSIZE( g_NormalSpellList ) + 2,		100,	-1,	"spell_meteor",		"spellbook_meteor" },
	{ ARRAYSIZE( g_NormalSpellList ) + ARRAYSIZE( g_RareSpellList ) + ARRAYSIZE( g_KartSpellList ) + 0, 75, -1, "spell_headfate", "..\\HUD\\death_wheel_5" },
	{ ARRAYSIZE( g_NormalSpellList ) + ARRAYSIZE( g_RareSpellList ) + ARRAYSIZE( g_KartSpellList ) + 1, 75, -1, "spell_jaraterain", "..\\HUD\\death_wheel_whammy" },
	{ ARRAYSIZE( g_NormalSpellList ) + ARRAYSIZE( g_RareSpellList ) + ARRAYSIZE( g_KartSpellList ) + 2, 100, -1, "spell_uber", "..\\HUD\\death_wheel_6" },
	{ ARRAYSIZE( g_NormalSpellList ) + ARRAYSIZE( g_RareSpellList ) + ARRAYSIZE( g_KartSpellList ) + 3, 75, -1, "spell_lowgravity", "..\\HUD\\death_wheel_4" },
	{ ARRAYSIZE( g_NormalSpellList ) + ARRAYSIZE( g_RareSpellList ) + ARRAYSIZE( g_KartSpellList ) + 4, 50, -1, "spell_superjump", "..\\HUD\\death_wheel_1" },
	{ ARRAYSIZE( g_NormalSpellList ) + ARRAYSIZE( g_RareSpellList ) + ARRAYSIZE( g_KartSpellList ) + 5, 100, -1, "spell_crits", "..\\HUD\\death_wheel_7" },
	{ ARRAYSIZE( g_NormalSpellList ) + ARRAYSIZE( g_RareSpellList ) + ARRAYSIZE( g_KartSpellList ) + 6, 75, -1, "spell_superspeed", "..\\HUD\\death_wheel_3" },
	{ ARRAYSIZE( g_NormalSpellList ) + ARRAYSIZE( g_RareSpellList ) + ARRAYSIZE( g_KartSpellList ) + 7, 50, -1, "spell_bleedburn", "..\\HUD\\death_wheel_whammy" },
};

int GetWitchSpellCount( void )
{
	return WITCH_SPELL_SLOTS;
}

int WitchSpellDefaultForMenuSlot( int menuSlot )
{
	switch ( menuSlot )
	{
	case 0:		return WITCH_SPELL_STEALTH;
	case 1:		return WITCH_SPELL_TELEPORT;
	case 2:		return WITCH_SPELL_FIREBALL;
	case 3:		return WITCH_SPELL_LIGHTNING;
	default:	return WITCH_SPELL_STEALTH;
	}
}

int WitchSpellFromLogName( const char *pszLog )
{
	if ( !pszLog || !pszLog[0] )
		return -1;

	for ( int i = 0; i < WITCH_SPELL_TYPE_COUNT; ++i )
	{
		const char *pszStem = s_WitchCatalog[i].m_pszStem;
		const int n = Q_strlen( pszStem );
		if ( !Q_strnicmp( pszLog, pszStem, n ) && ( pszLog[n] == '\0' || pszLog[n] == '_' ) )
			return i;
	}
	return -1;
}

static bool ItemReplacesTeleportWithBlastJump( const CEconItemView *pItem )
{
	if ( !pItem || !pItem->IsValid() )
		return false;

	static CSchemaAttributeDefHandle pAttr( "replaces teleport with blast jump" );
	float flReplace = 0.f;
	return FindAttribute_UnsafeBitwiseCast<attrib_value_t>( pItem, pAttr, &flReplace ) && flReplace != 0.f;
}

bool WitchReplacesTeleportWithBlastJump( CTFPlayer *pPlayer )
{
#ifdef GAME_DLL
	if ( !pPlayer )
		return false;
	return ItemReplacesTeleportWithBlastJump( pPlayer->GetLoadoutItem( TF_CLASS_WITCH, LOADOUT_POSITION_SECONDARY ) );
#else
	(void)pPlayer;
	if ( !TFInventoryManager() )
		return false;
	return ItemReplacesTeleportWithBlastJump( TFInventoryManager()->GetItemInLoadoutForClass( TF_CLASS_WITCH, LOADOUT_POSITION_SECONDARY ) );
#endif
}

bool WitchSpellIsDeckOnly( int spell )
{
	return spell == WITCH_SPELL_UBER || spell == WITCH_SPELL_CRITS;
}

int WitchSpellEffective( int spell, CTFPlayer *pPlayer )
{
	// An old blast-jump card is just teleport. The gun is what turns it on.
	if ( spell == WITCH_SPELL_BLASTJUMP )
		spell = WITCH_SPELL_TELEPORT;
	if ( spell == WITCH_SPELL_TELEPORT && WitchReplacesTeleportWithBlastJump( pPlayer ) )
		return WITCH_SPELL_BLASTJUMP;
	return spell;
}

const char *WitchSpellBlueprintLogName( int spell, int menuSlot )
{
	if ( menuSlot < 0 || menuSlot >= WITCH_SPELL_SLOTS )
		menuSlot = 0;
	if ( spell < 0 || spell >= WITCH_SPELL_TYPE_COUNT )
		spell = WitchSpellDefaultForMenuSlot( menuSlot );

	// The unsuffixed name is the stock spell for that slot. Copies that move it use _N.
	static const char *s_psz[WITCH_SPELL_TYPE_COUNT][WITCH_SPELL_SLOTS] =
	{
		{ "spell_stealth", "spell_stealth_2", "spell_stealth_3", "spell_stealth_4" },
		{ "spell_teleport_1", "spell_teleport", "spell_teleport_3", "spell_teleport_4" },
		{ "spell_fireball_1", "spell_fireball_2", "spell_fireball", "spell_fireball_4" },
		{ "spell_lightning_1", "spell_lightning_2", "spell_lightning_3", "spell_lightning" },
		{ "spell_blastjump_1", "spell_blastjump_2", "spell_blastjump_3", "spell_blastjump_4" },
		{ "spell_athletic_1", "spell_athletic_2", "spell_athletic_3", "spell_athletic_4" },
		{ "spell_mirv_1", "spell_mirv_2", "spell_mirv_3", "spell_mirv_4" },
		{ "spell_bats_1", "spell_bats_2", "spell_bats_3", "spell_bats_4" },
		{ "spell_overheal_1", "spell_overheal_2", "spell_overheal_3", "spell_overheal_4" },
		{ "spell_meteor_1", "spell_meteor_2", "spell_meteor_3", "spell_meteor_4" },
		{ "spell_headfate_1", "spell_headfate_2", "spell_headfate_3", "spell_headfate_4" },
		{ "spell_jaraterain_1", "spell_jaraterain_2", "spell_jaraterain_3", "spell_jaraterain_4" },
		{ "spell_uber_1", "spell_uber_2", "spell_uber_3", "spell_uber_4" },
		{ "spell_lowgravity_1", "spell_lowgravity_2", "spell_lowgravity_3", "spell_lowgravity_4" },
		{ "spell_superjump_1", "spell_superjump_2", "spell_superjump_3", "spell_superjump_4" },
		{ "spell_crits_1", "spell_crits_2", "spell_crits_3", "spell_crits_4" },
		{ "spell_superspeed_1", "spell_superspeed_2", "spell_superspeed_3", "spell_superspeed_4" },
		{ "spell_bleedburn_1", "spell_bleedburn_2", "spell_bleedburn_3", "spell_bleedburn_4" },
	};
	return s_psz[spell][menuSlot];
}

const char *WitchSpellHudIcon( int spell )
{
	if ( spell < 0 || spell >= WITCH_SPELL_TYPE_COUNT )
		return "";
	return s_WitchCatalog[spell].m_pszIcon;
}

int WitchSpellInSlot( CTFPlayer *pPlayer, int menuSlot )
{
	if ( menuSlot < 0 || menuSlot >= WITCH_SPELL_SLOTS )
		menuSlot = 0;

	// The loadout screen writes the inventory immediately. The spell she can
	// cast is whatever was in this slot at the last spawn or resupply.
	if ( pPlayer && pPlayer->IsPlayerClass( TF_CLASS_WITCH )
		&& pPlayer->m_Shared.GetActiveBlueprintClass() == TF_CLASS_WITCH )
	{
		const int snapped = pPlayer->m_Shared.GetActiveBlueprint( menuSlot );
		if ( snapped >= 0 && snapped < WITCH_SPELL_TYPE_COUNT && !WitchSpellIsDeckOnly( snapped ) )
			return snapped;
	}

	CEconItemView *pItem = NULL;
#ifdef GAME_DLL
	if ( pPlayer )
		pItem = pPlayer->GetLoadoutItem( TF_CLASS_WITCH, LOADOUT_POSITION_PDA_SLOT1 + menuSlot );
#else
	(void)pPlayer;
	if ( TFInventoryManager() )
		pItem = TFInventoryManager()->GetItemInLoadoutForClass( TF_CLASS_WITCH, LOADOUT_POSITION_PDA_SLOT1 + menuSlot );
#endif
	const int spell = WitchSpellFromLogName( TFInventoryItemLogName( pItem ) );
	if ( spell < 0 || WitchSpellIsDeckOnly( spell ) )
		return WitchSpellEffective( WitchSpellDefaultForMenuSlot( menuSlot ), pPlayer );
	return WitchSpellEffective( spell, pPlayer );
}

// Remote clients do not have her loadout. The selected slot's spell id is networked.
static int WitchSpellForPlayerSlot( CTFPlayer *pPlayer, int menuSlot )
{
	if ( menuSlot < 0 || menuSlot >= WITCH_SPELL_SLOTS )
		menuSlot = 0;
	if ( !pPlayer )
		return WitchSpellDefaultForMenuSlot( menuSlot );

#ifdef CLIENT_DLL
	if ( !pPlayer->IsLocalPlayer() )
	{
		if ( menuSlot == pPlayer->m_Shared.GetWitchSpell() )
		{
			const int iType = pPlayer->m_Shared.GetWitchSpellType();
			if ( iType >= 0 && iType < WITCH_SPELL_TYPE_COUNT )
				return iType;
		}
		return WitchSpellDefaultForMenuSlot( menuSlot );
	}
#endif
	return WitchSpellInSlot( pPlayer, menuSlot );
}

static const spell_data_t *WitchSpellDataForSlot( CTFPlayer *pPlayer, int iSlot )
{
	const int spell = WitchSpellForPlayerSlot( pPlayer, iSlot );
	if ( spell < 0 || spell >= WITCH_SPELL_TYPE_COUNT )
		return NULL;
	return GetSpellData( s_WitchCatalog[spell].m_iGameIndex );
}

int GetWitchSpellGameIndex( CTFPlayer *pPlayer, int iSlot )
{
	const int spell = WitchSpellForPlayerSlot( pPlayer, iSlot );
	if ( spell < 0 || spell >= WITCH_SPELL_TYPE_COUNT )
		return -1;
	return s_WitchCatalog[spell].m_iGameIndex;
}

int GetWitchSpellManaCost( CTFPlayer *pPlayer, int iSlot )
{
	const int spell = WitchSpellForPlayerSlot( pPlayer, iSlot );
	if ( spell < 0 || spell >= WITCH_SPELL_TYPE_COUNT )
		return 100;
	return s_WitchCatalog[spell].m_iManaCost;
}

// Raw attribute, then the same rewrite the cloak drain uses.
// 0.6 becomes about 0.714, which is 40% more cloak from a full meter.
static float WitchCloakConsumeFactor( CTFPlayer *pPlayer )
{
	float flFactor = 1.0f;
	if ( !pPlayer )
		return flFactor;

	CALL_ATTRIB_HOOK_FLOAT_ON_OTHER( pPlayer, flFactor, mult_cloak_meter_consume_rate );
	if ( flFactor <= 0.0f || flFactor >= 1.0f )
		return 1.0f;

	return 1.0f / ( 2.0f - flFactor );
}

int GetWitchSpellManaCostForPlayer( CTFPlayer *pPlayer, int iSlot )
{
	const int iCost = GetWitchSpellManaCost( pPlayer, iSlot );
	if ( !pPlayer || iCost <= 0 )
		return iCost;

	// Overheal, meteor storm, UberCharge, and Crit Boost stay at full price.
	const spell_data_t *pSpell = WitchSpellDataForSlot( pPlayer, iSlot );
	if ( pSpell && ( pSpell->m_pCastSpell == &CTFSpellBook::CastSelfHeal
		|| pSpell->m_pCastSpell == &CTFSpellBook::CastUber
		|| pSpell->m_pCastSpell == &CTFSpellBook::CastCrits
		|| ( pSpell->m_pSpellEntityName && !Q_stricmp( pSpell->m_pSpellEntityName, "tf_projectile_spellmeteorshower" ) ) ) )
		return iCost;

	const float flFactor = WitchCloakConsumeFactor( pPlayer );
	if ( flFactor >= 1.0f )
		return iCost;

	const int iAdjusted = (int)( iCost * flFactor + 0.5f );
	return iAdjusted > 0 ? iAdjusted : 1;
}

float WitchTeleportChargeFraction( CTFPlayer *pPlayer )
{
	if ( !pPlayer )
		return 0.f;

	const float flBegin = pPlayer->m_Shared.GetWitchChargeBegin();
	if ( flBegin <= 0.f )
		return 0.f;

	return clamp( ( gpGlobals->curtime - flBegin ) / TF_PIPEBOMB_MAX_CHARGE_TIME, 0.f, 1.f );
}

float GetWitchSpellDurationScale( CTFPlayer *pPlayer )
{
	if ( !pPlayer || !pPlayer->IsPlayerClass( TF_CLASS_WITCH ) )
		return 1.0f;

	// A deck cast stores L'Etranger times Lucky here, then projectiles keep that copy.
	const float flOverride = pPlayer->m_Shared.GetDeckScaleOverride();
	if ( flOverride > 0.f )
		return flOverride;

	float flRaw = 1.0f;
	CALL_ATTRIB_HOOK_FLOAT_ON_OTHER( pPlayer, flRaw, mult_cloak_meter_consume_rate );
	if ( flRaw <= 0.0f || flRaw >= 1.0f )
		return 1.0f;

	// Inverse of the consume rewrite. 0.6 -> 1.4, the +40% cloak duration.
	return 2.0f - flRaw;
}

// flStored > 0 is a snapshot taken while the deck override was armed.
// 0 means this was not a deck cast, so read the live scale.
static float SpellDurationScale( CTFPlayer *pPlayer, float flStored )
{
	if ( flStored > 0.f )
		return flStored;
	return GetWitchSpellDurationScale( pPlayer );
}

const char *GetWitchSpellUiName( CTFPlayer *pPlayer, int iSlot )
{
	const spell_data_t *pSpell = WitchSpellDataForSlot( pPlayer, iSlot );
	if ( !pSpell || !pSpell->m_pSpellUiName )
		return "";

	return pSpell->m_pSpellUiName;
}

const char *GetWitchSpellIcon( CTFPlayer *pPlayer, int iSlot )
{
	const int spell = WitchSpellForPlayerSlot( pPlayer, iSlot );
	return WitchSpellHudIcon( spell );
}

bool IsWitchSpellStealth( CTFPlayer *pPlayer, int iSlot )
{
	const spell_data_t *pSpell = WitchSpellDataForSlot( pPlayer, iSlot );
	return pSpell && pSpell->m_pCastSpell == &CTFSpellBook::CastSelfStealth;
}

bool IsWitchSpellOverheal( CTFPlayer *pPlayer, int iSlot )
{
	const spell_data_t *pSpell = WitchSpellDataForSlot( pPlayer, iSlot );
	return pSpell && pSpell->m_pCastSpell == &CTFSpellBook::CastSelfHeal;
}

bool IsWitchSpellTeleport( CTFPlayer *pPlayer, int iSlot )
{
	const spell_data_t *pSpell = WitchSpellDataForSlot( pPlayer, iSlot );
	return pSpell && pSpell->m_pSpellEntityName && !Q_stricmp( pSpell->m_pSpellEntityName, "tf_projectile_spelltransposeteleport" );
}

float GetWitchTeleportManaCost( CTFPlayer *pPlayer, int iSlot )
{
	const float flBase = (float)GetWitchSpellManaCostForPlayer( pPlayer, iSlot );
	if ( !IsWitchSpellTeleport( pPlayer, iSlot ) )
		return flBase;

	return flBase + WitchTeleportChargeFraction( pPlayer ) * 50.f;
}

// Stealth, athletic, blast jump, and spellbook Uber only affect her, so they fire on the press.
// Everything else waits for the release so the arc or circle can show.
// Deck Uber is an ally circle. A lucky Stealth or Athletic card holds too, so teammates see the 250.
static bool SpellDataHasPreview( const spell_data_t *pSpell )
{
	if ( !pSpell )
		return false;
	if ( pSpell->m_pCastSpell == &CTFSpellBook::CastSelfStealth
		|| pSpell->m_pCastSpell == &CTFSpellBook::CastSelfSpeedBoost
		|| pSpell->m_pCastSpell == &CTFSpellBook::CastRocketJump
		|| pSpell->m_pCastSpell == &CTFSpellBook::CastUber )
		return false;
	return true;
}

bool WitchSpellHasPreview( CTFPlayer *pPlayer, int iSlot )
{
	return SpellDataHasPreview( WitchSpellDataForSlot( pPlayer, iSlot ) );
}

// Overheal is a 250 sphere. Meteor shower spreads SPELL_METEOR_AOE from the impact.
// Head Fate and low gravity use that same splash. Rocket spells use their projectile splash.
static const float SPELL_METEOR_AOE = 200.f;

static float SpellDataPreviewRadius( const spell_data_t *pSpell )
{
	if ( !pSpell )
		return 0.f;
	if ( pSpell->m_pCastSpell == &CTFSpellBook::CastSelfHeal
		|| pSpell->m_pCastSpell == &CTFSpellBook::CastSuperJump
		|| pSpell->m_pCastSpell == &CTFSpellBook::CastSuperSpeed
		|| pSpell->m_pCastSpell == &CTFSpellBook::CastBleedBurn
		|| pSpell->m_pCastSpell == &CTFSpellBook::CastCrits )
		return 250.f;
	if ( pSpell->m_pSpellEntityName )
	{
		const char *pszEnt = pSpell->m_pSpellEntityName;
		if ( !Q_stricmp( pszEnt, "tf_projectile_spellmeteorshower" )
			|| !Q_stricmp( pszEnt, "tf_projectile_spelljaraterain" )
			|| !Q_stricmp( pszEnt, "tf_projectile_spellheadfate" )
			|| !Q_stricmp( pszEnt, "tf_projectile_spelllowgravity" ) )
			return SPELL_METEOR_AOE;
		if ( !Q_stricmp( pszEnt, "tf_projectile_spelldance" )
			|| !Q_stricmp( pszEnt, "tf_projectile_spellbleed" ) )
			return 250.f;
	}
	if ( pSpell->m_eSpellType == SPELL_ROCKET )
		return 200.f;
	if ( pSpell->m_eSpellType == SPELL_JAR && pSpell->m_pSpellEntityName && !Q_stricmp( pSpell->m_pSpellEntityName, "tf_projectile_spellbats" ) )
		return 250.f;
	return 0.f;
}

float WitchSpellPreviewRadius( CTFPlayer *pPlayer, int iSlot )
{
	return SpellDataPreviewRadius( WitchSpellDataForSlot( pPlayer, iSlot ) );
}

static bool SpellDataIsTeamVisible( const spell_data_t *pSpell )
{
	if ( !pSpell )
		return false;
	if ( pSpell->m_pCastSpell == &CTFSpellBook::CastSelfHeal
		|| pSpell->m_pCastSpell == &CTFSpellBook::CastSuperJump
		|| pSpell->m_pCastSpell == &CTFSpellBook::CastSuperSpeed
		|| pSpell->m_pCastSpell == &CTFSpellBook::CastCrits )
		return true;
	if ( !pSpell->m_pSpellEntityName )
		return false;
	if ( !Q_stricmp( pSpell->m_pSpellEntityName, "tf_projectile_spellmeteorshower" )
		|| !Q_stricmp( pSpell->m_pSpellEntityName, "tf_projectile_spelljaraterain" )
		|| !Q_stricmp( pSpell->m_pSpellEntityName, "tf_projectile_spellheadfate" )
		|| !Q_stricmp( pSpell->m_pSpellEntityName, "tf_projectile_spelllowgravity" ) )
		return true;
	return false;
}

bool WitchSpellIsTeamVisible( CTFPlayer *pPlayer, int iSlot )
{
	return SpellDataIsTeamVisible( WitchSpellDataForSlot( pPlayer, iSlot ) );
}

//-----------------------------------------------------------------------------
// Deck of Fate. Uber and Crit Boost weigh 5. Dance weighs 3. Lucky weighs 1.
// Lucky is not cast. It waits 2 seconds, then the next spell crits. Wide buffs
// triple radius instead of duration. Stealth and Athletic triple duration and
// share Overheal's 250. Blast Jump does not. Halloween charge counts carry over,
// and double when lucky if that count was already more than one.
// Overheal is a rare roll, not a common one. Skeleton Horde and Monoculus are
// rare rolls only while the map has a nav mesh, and they are not loadout spells.
//-----------------------------------------------------------------------------
static const int s_nDeckWeight[DECK_COUNT] =
{
	10, 10, 10, 10, 5, 10, 10, 5, 10, 10, 3, 1
};

static const float s_flDeckCooldown[DECK_COUNT] =
{
	8.f, 14.f, 12.f, 10.f, 22.f, 12.f, 8.f, 22.f, 10.f, 8.f, 4.f, 2.f
};

static int DeckFateBase( void )
{
	return ARRAYSIZE( g_NormalSpellList ) + ARRAYSIZE( g_RareSpellList ) + ARRAYSIZE( g_KartSpellList );
}

static int DeckSpellIndexForCard( int iCard )
{
	int iOff = -1;
	switch ( iCard )
	{
	case DECK_HEADFATE:		iOff = 0; break;
	case DECK_JARATE:		iOff = 1; break;
	case DECK_UBER:			iOff = 2; break;
	case DECK_LOWGRAVITY:	iOff = 3; break;
	case DECK_SUPERJUMP:	iOff = 4; break;
	case DECK_CRITS:		iOff = 5; break;
	case DECK_SUPERSPEED:	iOff = 6; break;
	case DECK_DANCE:		iOff = 8; break;
	case DECK_BLEED:		iOff = 9; break;
	default:				return -1;
	}
	return DeckFateBase() + iOff;
}

bool WitchUsingDeck( CTFPlayer *pPlayer )
{
	if ( !pPlayer || !pPlayer->IsPlayerClass( TF_CLASS_WITCH ) )
		return false;

	for ( int i = 0; i < MAX_WEAPONS; ++i )
	{
		CBaseCombatWeapon *pWeapon = pPlayer->GetWeapon( i );
		if ( pWeapon && FClassnameIs( pWeapon, "tf_weapon_pda_deck" ) )
			return true;
	}
	return false;
}

static const spell_data_t *DeckResolvedSpell( CTFPlayer *pPlayer )
{
	if ( !pPlayer )
		return NULL;

	const int iCard = pPlayer->m_Shared.GetDeckCard();
	if ( iCard < 0 || iCard >= DECK_COUNT || iCard == DECK_LUCKY )
		return NULL;

	int iIndex = -1;
	if ( iCard == DECK_COMMON || iCard == DECK_RARE )
		iIndex = pPlayer->m_Shared.GetDeckRoll();
	else
		iIndex = DeckSpellIndexForCard( iCard );
	return GetSpellData( iIndex );
}

static bool DeckSpellIsPureSelf( const spell_data_t *pSpell )
{
	if ( !pSpell || !pSpell->m_pCastSpell )
		return false;
	return pSpell->m_pCastSpell == &CTFSpellBook::CastSelfStealth
		|| pSpell->m_pCastSpell == &CTFSpellBook::CastSelfSpeedBoost;
}

// Wide non-damaging areas. Lucky triples this radius and does not triple the duration.
// Splash projectiles (fireball, bats, meteor) are not in this list.
static bool DeckSpellIsWideBuff( const spell_data_t *pSpell )
{
	if ( !pSpell )
		return false;
	if ( pSpell->m_pCastSpell == &CTFSpellBook::CastSelfHeal
		|| pSpell->m_pCastSpell == &CTFSpellBook::CastSuperJump
		|| pSpell->m_pCastSpell == &CTFSpellBook::CastSuperSpeed
		|| pSpell->m_pCastSpell == &CTFSpellBook::CastCrits
		|| pSpell->m_pCastSpell == &CTFSpellBook::CastUber )
		return true;
	if ( !pSpell->m_pSpellEntityName )
		return false;
	const char *pszEnt = pSpell->m_pSpellEntityName;
	return !Q_stricmp( pszEnt, "tf_projectile_spelljaraterain" )
		|| !Q_stricmp( pszEnt, "tf_projectile_spellheadfate" )
		|| !Q_stricmp( pszEnt, "tf_projectile_spelllowgravity" );
}

static float DeckRadiusMul( CTFPlayer *pPlayer )
{
	if ( !pPlayer )
		return 1.f;
	const float fl = pPlayer->m_Shared.GetDeckRadiusScale();
	return fl > 1.f ? fl : 1.f;
}

static bool DeckCardHasPreview( CTFPlayer *pPlayer )
{
	if ( !pPlayer )
		return false;
	const int iCard = pPlayer->m_Shared.GetDeckCard();
	if ( iCard == DECK_NONE || iCard == DECK_LUCKY || iCard < 0 || iCard >= DECK_COUNT )
		return false;
	if ( iCard == DECK_UBER )
		return true;
	const spell_data_t *pSpell = DeckResolvedSpell( pPlayer );
	if ( pPlayer->m_Shared.IsDeckLucky() && DeckSpellIsPureSelf( pSpell ) )
		return true;
	return SpellDataHasPreview( pSpell );
}

static float DeckCardPreviewRadius( CTFPlayer *pPlayer )
{
	if ( !pPlayer )
		return 0.f;

	const spell_data_t *pSpell = DeckResolvedSpell( pPlayer );
	if ( pPlayer->m_Shared.IsDeckLucky() && DeckSpellIsPureSelf( pSpell ) )
		return 250.f;

	float flRadius = 0.f;
	if ( pPlayer->m_Shared.GetDeckCard() == DECK_UBER )
		flRadius = 250.f;
	else
		flRadius = SpellDataPreviewRadius( pSpell );

	if ( flRadius > 0.f && pPlayer->m_Shared.IsDeckLucky() && DeckSpellIsWideBuff( pSpell ) )
		flRadius *= 3.f;
	return flRadius;
}

static bool DeckCardIsTeamVisible( CTFPlayer *pPlayer )
{
	if ( !pPlayer )
		return false;
	const spell_data_t *pSpell = DeckResolvedSpell( pPlayer );
	if ( pPlayer->m_Shared.IsDeckLucky() && DeckSpellIsPureSelf( pSpell ) )
		return true;
	if ( pPlayer->m_Shared.GetDeckCard() == DECK_UBER )
		return true;
	return SpellDataIsTeamVisible( pSpell );
}

int GetDeckShuffleCost( CTFPlayer *pPlayer )
{
	const int iCost = 50;
	const float flFactor = WitchCloakConsumeFactor( pPlayer );
	if ( flFactor >= 1.0f )
		return iCost;

	const int iAdjusted = (int)( iCost * flFactor + 0.5f );
	return iAdjusted > 0 ? iAdjusted : 1;
}

const char *GetDeckCardIcon( CTFPlayer *pPlayer )
{
	if ( !pPlayer )
		return "..\\hud\\deck_back";

	const int iCard = pPlayer->m_Shared.GetDeckCard();
	if ( iCard == DECK_LUCKY )
		return "..\\hud\\deck_lucky";
	if ( iCard < 0 || iCard >= DECK_COUNT )
		return "..\\hud\\deck_back";

	const spell_data_t *pSpell = DeckResolvedSpell( pPlayer );
	if ( pSpell && pSpell->m_pIconName && pSpell->m_pIconName[0] )
		return pSpell->m_pIconName;
	return "..\\hud\\deck_back";
}

#ifdef GAME_DLL
static bool MapHasSpellNavMesh( void )
{
	return TheNavMesh && TheNavMesh->GetNavAreaCount() > 0;
}

// Overheal is index 2 of the common list. The deck treats it as rare.
static int DeckRollCommon( void )
{
	const int nCommon = ARRAYSIZE( g_NormalSpellList ) - 1;
	int iRoll = random->RandomInt( 0, nCommon - 1 );
	if ( iRoll >= 2 )
		++iRoll;
	return iRoll;
}

static int DeckRollRare( void )
{
	const int nBase = ARRAYSIZE( g_NormalSpellList );
	// Lightning, athletic, meteor, overheal. The last two rare spells need a nav mesh.
	const int nSummons = MapHasSpellNavMesh() ? g_NavMeshSpells : 0;
	const int nPool = 4 + nSummons;
	const int iPick = random->RandomInt( 0, nPool - 1 );
	if ( iPick < 3 )
		return nBase + iPick;
	if ( iPick == 3 )
		return 2;
	return nBase + ( iPick - 1 );
}

static int DeckChargesForSpell( const spell_data_t *pSpell, bool bLucky )
{
	int nCharges = 1;
	if ( pSpell && pSpell->m_iSpellCharges > 1 )
		nCharges = pSpell->m_iSpellCharges;
	if ( bLucky && nCharges > 1 )
		nCharges *= 2;
	return nCharges;
}

static void DeckDeal( CTFPlayer *pPlayer )
{
	if ( !pPlayer )
		return;

	const bool bLucky = pPlayer->m_Shared.IsDeckLucky();
	int nTotal = 0;
	for ( int i = 0; i < DECK_COUNT; ++i )
	{
		if ( bLucky && ( i == DECK_DANCE || i == DECK_LUCKY ) )
			continue;
		nTotal += s_nDeckWeight[i];
	}
	if ( nTotal <= 0 )
		return;

	int nPick = random->RandomInt( 0, nTotal - 1 );
	int iCard = 0;
	for ( ; iCard < DECK_COUNT; ++iCard )
	{
		if ( bLucky && ( iCard == DECK_DANCE || iCard == DECK_LUCKY ) )
			continue;
		nPick -= s_nDeckWeight[iCard];
		if ( nPick < 0 )
			break;
	}
	if ( iCard >= DECK_COUNT )
		iCard = DECK_COMMON;

	int iRoll = 0;
	if ( iCard == DECK_COMMON )
		iRoll = DeckRollCommon();
	else if ( iCard == DECK_RARE )
		iRoll = DeckRollRare();
	else if ( iCard != DECK_LUCKY )
		iRoll = DeckSpellIndexForCard( iCard );

	if ( iCard == DECK_LUCKY )
	{
		pPlayer->m_Shared.SetDeckLucky( true );
		pPlayer->m_Shared.SetDeckCard( DECK_LUCKY );
		pPlayer->m_Shared.SetDeckRoll( 0 );
		pPlayer->m_Shared.SetDeckCharges( 0 );
		pPlayer->m_Shared.SetDeckReady( gpGlobals->curtime + s_flDeckCooldown[DECK_LUCKY] );
		pPlayer->EmitSound( "Halloween.spelltick_set" );
		return;
	}

	const spell_data_t *pSpell = GetSpellData( iRoll );
	pPlayer->m_Shared.SetDeckCard( iCard );
	pPlayer->m_Shared.SetDeckRoll( iRoll );
	pPlayer->m_Shared.SetDeckCharges( DeckChargesForSpell( pSpell, bLucky ) );
	pPlayer->m_Shared.SetDeckReady( 0.f );
	pPlayer->EmitSound( "Halloween.spelltick_set" );
}

static bool WitchDeckCommit( CTFPlayer *pPlayer );

void WitchDeckShuffle( CTFPlayer *pPlayer )
{
	if ( !pPlayer || !WitchUsingDeck( pPlayer ) )
		return;
	if ( pPlayer->m_Shared.GetDeckCard() == DECK_NONE || pPlayer->m_Shared.GetDeckCard() == DECK_LUCKY || pPlayer->m_Shared.GetDeckCard() >= DECK_COUNT )
		return;
	if ( pPlayer->m_Shared.GetDeckReady() > gpGlobals->curtime )
		return;
	if ( pPlayer->m_Shared.IsWitchManaExhausted() )
		return;

	const float flCost = (float)GetDeckShuffleCost( pPlayer );
	if ( pPlayer->m_Shared.GetSpyCloakMeter() < flCost )
		return;

	float flMeter = pPlayer->m_Shared.GetSpyCloakMeter() - flCost;
	if ( flMeter <= 0.f )
	{
		flMeter = 0.f;
		pPlayer->m_Shared.SetWitchManaExhausted( true );
	}
	pPlayer->m_Shared.SetSpyCloakMeter( flMeter );
	DeckDeal( pPlayer );
}

void WitchDeckThink( CTFPlayer *pPlayer )
{
	if ( !pPlayer )
		return;

	if ( !pPlayer->IsAlive() )
	{
		pPlayer->m_Shared.SetDeckNeedsDeal( true );
		return;
	}

	if ( !WitchUsingDeck( pPlayer ) )
		return;

	if ( pPlayer->m_Shared.DeckNeedsDeal() )
	{
		pPlayer->m_Shared.SetDeckCard( DECK_NONE );
		pPlayer->m_Shared.SetDeckReady( 0.f );
		pPlayer->m_Shared.SetDeckLucky( false );
		pPlayer->m_Shared.SetDeckCharges( 0 );
		pPlayer->m_Shared.SetDeckNeedsDeal( false );
	}

	// Lucky shows for its 2 seconds, then the modified spell is dealt. The flag stays.
	if ( pPlayer->m_Shared.GetDeckCard() == DECK_LUCKY && pPlayer->m_Shared.GetDeckReady() <= gpGlobals->curtime )
		pPlayer->m_Shared.SetDeckCard( DECK_NONE );

	if ( pPlayer->m_Shared.GetDeckCard() == DECK_NONE && pPlayer->m_Shared.GetDeckReady() <= gpGlobals->curtime )
		DeckDeal( pPlayer );
}
#endif

bool WitchDeckOnSpecial( CTFPlayer *pPlayer )
{
	if ( !pPlayer )
		return false;

	const int iCard = pPlayer->m_Shared.GetDeckCard();
	if ( iCard == DECK_NONE || iCard == DECK_LUCKY || iCard < 0 || iCard >= DECK_COUNT || pPlayer->m_Shared.GetDeckReady() > gpGlobals->curtime )
	{
#ifdef CLIENT_DLL
		pPlayer->EmitSound( "Player.DenyWeaponSelection" );
#endif
		return false;
	}

	if ( DeckCardHasPreview( pPlayer ) )
	{
		pPlayer->m_Shared.SetWitchHoldingCast( true );
		pPlayer->m_Shared.SetWitchChargeBegin( 0.f );
		return true;
	}

	pPlayer->m_Shared.SetNextStealthTime( gpGlobals->curtime + 0.5f );
	CTFSpellBook::PlayWitchThrowViewmodel( pPlayer );
#ifdef GAME_DLL
	WitchDeckCommit( pPlayer );
#endif
	return true;
}

void WitchDeckOnRelease( CTFPlayer *pPlayer )
{
	if ( !pPlayer )
		return;

	const int iCard = pPlayer->m_Shared.GetDeckCard();
	if ( iCard == DECK_NONE || iCard == DECK_LUCKY || iCard < 0 || iCard >= DECK_COUNT || pPlayer->m_Shared.GetDeckReady() > gpGlobals->curtime )
		return;

	const spell_data_t *pSpell = DeckResolvedSpell( pPlayer );
	if ( pSpell && pSpell->m_pSpellEntityName && !Q_stricmp( pSpell->m_pSpellEntityName, "tf_projectile_spelltransposeteleport" )
		&& WitchTeleportSpawnBlocked( pPlayer ) )
	{
#ifdef CLIENT_DLL
		pPlayer->EmitSound( "Player.DenyWeaponSelection" );
#endif
		return;
	}

	pPlayer->m_Shared.SetNextStealthTime( gpGlobals->curtime + 0.5f );
	CTFSpellBook::PlayWitchThrowViewmodel( pPlayer );
#ifdef GAME_DLL
	WitchDeckCommit( pPlayer );
#endif
}

static float SpellTossRightOffset( CTFPlayer *pPlayer )
{
	float fRight = 7.f;
	CTFWeaponBase *pWeapon = pPlayer ? pPlayer->GetActiveTFWeapon() : NULL;
	if ( pWeapon && pWeapon->IsViewModelFlipped() )
		fRight *= -1.f;
	return fRight;
}

// The 32x32x36 box is tested 32 units out along her eyes, not at the hand.
// A point that close to a wall she is already touching used to miss the wall.
bool WitchTeleportSpawnBlocked( CTFPlayer *pPlayer )
{
	if ( !pPlayer )
		return false;

	Vector vecForward;
	AngleVectors( pPlayer->EyeAngles(), &vecForward );

	unsigned int nMask = MASK_PLAYERSOLID_BRUSHONLY;
	if ( pPlayer->GetTeamNumber() == TF_TEAM_RED )
		nMask |= CONTENTS_BLUETEAM;
	else if ( pPlayer->GetTeamNumber() == TF_TEAM_BLUE )
		nMask |= CONTENTS_REDTEAM;

	CTraceFilterWorldOnly filter;
	const Vector vecEye = pPlayer->EyePosition();
	const Vector vecCheck = vecEye + vecForward * 32.f;

	trace_t ray;
	UTIL_TraceLine( vecEye, vecCheck, nMask, &filter, &ray );
	if ( ray.startsolid || ray.fraction < 1.f )
		return true;

	// Same box the projectile sweeps. Its center sits on that point.
	const Vector vecMins( -16.f, -16.f, -18.f );
	const Vector vecMaxs( 16.f, 16.f, 18.f );
	trace_t box;
	UTIL_TraceHull( vecCheck, vecCheck, vecMins, vecMaxs, nMask, &filter, &box );
	if ( box.startsolid || box.allsolid )
		return true;

	// Pressed against a surface and looking into it. The ray can miss a
	// wall her hull is already touching if she aims along the face.
	Vector vecAim = vecForward;
	vecAim.z = 0.f;
	if ( vecAim.LengthSqr() > 0.01f )
	{
		VectorNormalize( vecAim );
		const Vector vecStart = pPlayer->GetAbsOrigin() + Vector( 0.f, 0.f, 2.f );
		trace_t touch;
		UTIL_TraceHull( vecStart, vecStart + vecAim * 2.f, pPlayer->GetPlayerMins(), pPlayer->GetPlayerMaxs(), nMask, &filter, &touch );
		if ( touch.startsolid || ( touch.fraction < 1.f && touch.plane.normal.Dot( vecAim ) < 0.f ) )
			return true;
	}

	return false;
}

int GetSpellIndexFromContext( int iContext )
{
	const int nNormalSpellCount = ARRAYSIZE( g_NormalSpellList );
	for ( int i=0; i<nNormalSpellCount; ++i )
	{
		if ( g_NormalSpellList[i].m_iSpellContext == iContext )
		{
			return i;
		}
	}

	const int nRareSpellCount = ARRAYSIZE( g_RareSpellList );
	for ( int i=0; i<nRareSpellCount; ++i )
	{
		if ( g_RareSpellList[i].m_iSpellContext == iContext )
		{
			return i + nNormalSpellCount;
		}
	}

	return -1;
}

//=============================================================================
#ifdef CLIENT_DLL
//=============================================================================
// Hold-to-aim preview. Drawn for the Witch and her teammates only.
//=============================================================================
static void DrawPreviewCircle( const Vector &center, float flRadius, int r, int g, int b )
{
	if ( !debugoverlay || flRadius <= 0.f )
		return;
	const int nSegs = 24;
	Vector prev = center + Vector( flRadius, 0.f, 2.f );
	for ( int i = 1; i <= nSegs; ++i )
	{
		const float a = ( float )i / ( float )nSegs * M_PI * 2.f;
		Vector next = center + Vector( cosf( a ) * flRadius, sinf( a ) * flRadius, 2.f );
		debugoverlay->AddLineOverlay( prev, next, r, g, b, false, 0.05f );
		prev = next;
	}
}

// Splash is a volume, so the private previews are three great circles.
static void DrawPreviewRing( const Vector &center, const Vector &axisU, const Vector &axisV, float flRadius, int r, int g, int b )
{
	const int nSegs = 24;
	Vector prev = center + axisU * flRadius;
	for ( int i = 1; i <= nSegs; ++i )
	{
		const float a = ( float )i / ( float )nSegs * M_PI * 2.f;
		Vector next = center + axisU * ( cosf( a ) * flRadius ) + axisV * ( sinf( a ) * flRadius );
		debugoverlay->AddLineOverlay( prev, next, r, g, b, false, 0.05f );
		prev = next;
	}
}

static void DrawPreviewSphere( const Vector &center, float flRadius, int r, int g, int b )
{
	if ( !debugoverlay || flRadius <= 0.f )
		return;
	const Vector ax( 1.f, 0.f, 0.f );
	const Vector ay( 0.f, 1.f, 0.f );
	const Vector az( 0.f, 0.f, 1.f );
	DrawPreviewRing( center, ax, ay, flRadius, r, g, b );
	DrawPreviewRing( center, ax, az, flRadius, r, g, b );
	DrawPreviewRing( center, ay, az, flRadius, r, g, b );
}

void DrawWitchSpellPreview( CTFPlayer *pWitch )
{
	if ( !pWitch || !pWitch->IsAlive() || !pWitch->m_Shared.IsWitchHoldingCast() )
		return;
	C_TFPlayer *pLocal = C_TFPlayer::GetLocalTFPlayer();
	if ( !pLocal )
		return;

	const bool bDeck = WitchUsingDeck( pWitch );
	const spell_data_t *pSpell = NULL;
	bool bTeamVisible = false;
	float flRadius = 0.f;
	if ( bDeck )
	{
		if ( !DeckCardHasPreview( pWitch ) )
			return;
		pSpell = DeckResolvedSpell( pWitch );
		if ( !pSpell )
			return;
		bTeamVisible = DeckCardIsTeamVisible( pWitch );
		flRadius = DeckCardPreviewRadius( pWitch );
	}
	else
	{
		const int iSpell = pWitch->m_Shared.GetWitchSpell();
		if ( !WitchSpellHasPreview( pWitch, iSpell ) )
			return;
		bTeamVisible = WitchSpellIsTeamVisible( pWitch, iSpell );
		flRadius = WitchSpellPreviewRadius( pWitch, iSpell );
		pSpell = GetSpellData( GetWitchSpellGameIndex( pWitch, iSpell ) );
		if ( !pSpell )
			return;
	}

	// Meteor and Overheal are team coordination tools. Everything else is private.
	if ( bTeamVisible )
	{
		if ( pLocal->GetTeamNumber() != pWitch->GetTeamNumber() )
			return;
	}
	else if ( pLocal != pWitch )
	{
		return;
	}

	if ( pSpell->m_eSpellType == SPELL_SELF )
	{
		if ( flRadius <= 0.f )
			return;
		// Bleed is the hostile circle. The other self casts are buffs, drawn like Overheal.
		if ( pSpell->m_pCastSpell == &CTFSpellBook::CastBleedBurn )
			DrawPreviewCircle( pWitch->GetAbsOrigin(), flRadius, 220, 40, 40 );
		else
			DrawPreviewCircle( pWitch->GetAbsOrigin(), flRadius, 80, 200, 255 );
		return;
	}

	// Rockets: only the landing splash circle (no arc). Jars keep the ballistic line.
	const bool bRocket = ( pSpell->m_eSpellType == SPELL_ROCKET );

	Vector vecForward, vecRight, vecUp;
	AngleVectors( pWitch->EyeAngles(), &vecForward, &vecRight, &vecUp );
	Vector vecSrc = pWitch->Weapon_ShootPosition() + ( vecUp * -9.f ) + ( vecRight * SpellTossRightOffset( pWitch ) ) + ( vecForward * 3.f );
	Vector vecVel = ( ( vecForward * 1000.f ) + ( vecUp * 200.f ) ) * pSpell->m_flSpeedScale;
	if ( bRocket )
		vecVel = vecForward * 1000.f * pSpell->m_flSpeedScale;
	else if ( pSpell->m_pSpellEntityName && !Q_stricmp( pSpell->m_pSpellEntityName, "tf_projectile_spelltransposeteleport" ) )
	{
		// Sticky curve: 900 at a tap, 2400 after the same 4 second charge.
		const float flSpeed = RemapValClamped( WitchTeleportChargeFraction( pWitch ), 0.f, 1.f, TF_PIPEBOMB_MIN_CHARGE_VEL, TF_PIPEBOMB_MAX_CHARGE_VEL );
		vecVel = vecForward * flSpeed + vecUp * 200.f;
	}

	// Rocket hull is small; a 8-unit box matches the projectile body for wall clipping.
	const Vector vecMins( -8.f, -8.f, -8.f );
	const Vector vecMaxs( 8.f, 8.f, 8.f );

	const float flGravity = 800.f;
	const float flStep = 0.05f;
	Vector pos = vecSrc;
	Vector vel = vecVel;
	Vector land = pos;
	for ( int i = 0; i < 60; ++i )
	{
		Vector next = pos + vel * flStep;
		if ( !bRocket )
			vel.z -= flGravity * flStep;
		trace_t tr;
		if ( bRocket )
			UTIL_TraceHull( pos, next, vecMins, vecMaxs, MASK_SOLID_BRUSHONLY, pWitch, COLLISION_GROUP_NONE, &tr );
		else
			UTIL_TraceLine( pos, next, MASK_SOLID_BRUSHONLY, pWitch, COLLISION_GROUP_NONE, &tr );
		if ( !bRocket && debugoverlay )
			debugoverlay->AddLineOverlay( pos, tr.endpos, 255, 220, 80, false, 0.05f );
		land = tr.endpos;
		if ( tr.fraction < 1.f )
			break;
		pos = next;
	}
	if ( flRadius > 0.f )
	{
		// Meteor and jarate rain mark a patch of ground. Head Fate and low gravity are a 3D splash.
		const char *pszEnt = pSpell->m_pSpellEntityName;
		const bool bMeteor = pszEnt && !Q_stricmp( pszEnt, "tf_projectile_spellmeteorshower" );
		const bool bJarate = pszEnt && !Q_stricmp( pszEnt, "tf_projectile_spelljaraterain" );
		const bool bHead = pszEnt && !Q_stricmp( pszEnt, "tf_projectile_spellheadfate" );
		const bool bGrav = pszEnt && !Q_stricmp( pszEnt, "tf_projectile_spelllowgravity" );
		const bool bBleed = pszEnt && !Q_stricmp( pszEnt, "tf_projectile_spellbleed" );
		const bool bDance = pszEnt && !Q_stricmp( pszEnt, "tf_projectile_spelldance" );
		if ( bMeteor )
			DrawPreviewCircle( land, flRadius, 255, 140, 40 );
		else if ( bJarate )
			DrawPreviewCircle( land, flRadius, 230, 200, 40 );
		else if ( bHead )
			DrawPreviewSphere( land, flRadius, 255, 120, 180 );
		else if ( bGrav )
			DrawPreviewSphere( land, flRadius, 140, 190, 255 );
		else if ( bBleed )
			DrawPreviewSphere( land, flRadius, 220, 40, 40 );
		else if ( bDance )
			DrawPreviewSphere( land, flRadius, 180, 80, 220 );
		else
			DrawPreviewSphere( land, flRadius, 255, 140, 40 );
	}
}
//=============================================================================
// Ui Hud
//=============================================================================
extern ConVar cl_hud_minmode;

DECLARE_HUDELEMENT_DEPTH( CHudSpellMenu, 2 );
CHudSpellMenu::CHudSpellMenu( const char *pElementName ) : CHudElement( pElementName ), BaseClass ( NULL, "HudSpellMenu" )
{
	Panel *pParent = g_pClientMode->GetViewport();
	SetParent( pParent );

	SetHiddenBits( HIDEHUD_MISCSTATUS | HIDEHUD_HEALTH | HIDEHUD_PLAYERDEAD );

	m_iNextRollTime = 0;
	m_flRollTickGap = 0.05f;
	m_bTickSoundA = false;

	m_bKillstreakMeterDrawing = false;

	m_iRestX = 0;
	m_iRestY = 0;
	m_bRestPosSaved = false;

	m_pSpellIcon = new vgui::ImagePanel( this, "SpellIcon" );
	m_pKeyBinding = new CExLabel( this, "ActionText", "" );

	ListenForGameEvent( "inventory_updated" );
	ListenForGameEvent( "localplayer_respawn" );
	ListenForGameEvent( "localplayer_changeclass" );
	ListenForGameEvent( "post_inventory_application" );
}

//-----------------------------------------------------------------------------
void CHudSpellMenu::ApplySchemeSettings( vgui::IScheme *pScheme )
{
	if ( !m_bRestPosSaved )
	{
		GetPos( m_iRestX, m_iRestY );
		m_bRestPosSaved = true;
	}

	BaseClass::ApplySchemeSettings( pScheme );

	KeyValues *pConditions = NULL;
	if ( m_bKillstreakMeterDrawing )
	{
		pConditions = new KeyValues( "conditions" );
		if ( pConditions )
		{
			AddSubKeyNamed( pConditions, "if_killstreak_visible" );
		}
	}

	// load control settings...
	LoadControlSettings( "resource/UI/HudSpellSelection.res", NULL, NULL, pConditions );
	SetVisible( false );
	UpdateSpellText( -1, -1 );

	if ( pConditions )
	{
		pConditions->deleteThis();
	}
}

//=============================================================================
void CHudSpellMenu::OnTick( void )
{
	bool bKillstreakMeterDrawing = false;
	CHudItemEffectMeter *pMeter = NULL;
	for ( int i = 0; i < IHudItemEffectMeterAutoList::AutoList().Count(); ++i )
	{
		pMeter = static_cast<CHudItemEffectMeter*>( IHudItemEffectMeterAutoList::AutoList()[i] );
		if ( pMeter->IsKillstreakMeter() ) // we found the killstreak meter
		{
			if ( pMeter->IsEnabled() )
			{
				bKillstreakMeterDrawing = true;
			}
			break;
		}
	}

	if ( m_bKillstreakMeterDrawing != bKillstreakMeterDrawing )
	{
		m_bKillstreakMeterDrawing = bKillstreakMeterDrawing;
		InvalidateLayout( false, true );
	}

	vgui::ivgui()->RemoveTickSignal( GetVPanel() );
}

//=============================================================================
void CHudSpellMenu::FireGameEvent( IGameEvent * event )
{
	if ( FStrEq( event->GetName(), "post_inventory_application" ) ||
		 FStrEq( event->GetName(), "localplayer_respawn" ) ||
		 FStrEq( event->GetName(), "localplayer_changeclass" ) ||
		 FStrEq( event->GetName(), "inventory_updated" ) )
	{
		vgui::ivgui()->AddTickSignal( GetVPanel(), 10 );
	}
}

//=============================================================================
void CHudSpellMenu::PlaceBesideManaMeter( void )
{
	int iIconX = 0, iIconY = 0, iIconW = 26, iIconH = 26;
	if ( m_pSpellIcon )
		m_pSpellIcon->GetBounds( iIconX, iIconY, iIconW, iIconH );

	int iRight = iIconX + iIconW;
	vgui::Panel *pCount = FindChildByName( "CountText", true );
	if ( pCount )
	{
		int cx, cy, cw, ch;
		pCount->GetBounds( cx, cy, cw, ch );
		if ( cx + cw > iRight )
			iRight = cx + cw;
	}

	int mx = 0, my = 0, mw = 0, mh = 0;
	bool bFound = false;
	for ( int i = 0; i < IHudItemEffectMeterAutoList::AutoList().Count(); ++i )
	{
		CHudItemEffectMeter *pMeter = static_cast< CHudItemEffectMeter * >( IHudItemEffectMeterAutoList::AutoList()[i] );
		if ( !pMeter )
			continue;

		const char *pszLabel = pMeter->GetLabelText();
		if ( !pszLabel || !FStrEq( pszLabel, "#TF_Mana" ) )
			continue;

		pMeter->GetBounds( mx, my, mw, mh );
		bFound = ( mw > 0 && mh > 0 );
		break;
	}

	int x, y;
	if ( bFound )
	{
		const int iGap = scheme()->GetProportionalScaledValueEx( GetScheme(), 6 );
		x = mx - iRight - iGap;
		y = my + ( mh - iIconH ) / 2 - iIconY;
	}
	else if ( GetParent() )
	{
		x = GetParent()->GetWide() - scheme()->GetProportionalScaledValueEx( GetScheme(), 280 );
		y = GetParent()->GetTall() - scheme()->GetProportionalScaledValueEx( GetScheme(), 70 );
	}
	else
	{
		return;
	}

	if ( x < 0 )
		x = 0;

	SetPos( x, y );
}

//=============================================================================
bool CHudSpellMenu::ShouldDraw( void )
{
	C_TFPlayer *pPlayer = C_TFPlayer::GetLocalTFPlayer();
	const bool bWitch = pPlayer && pPlayer->IsAlive() && pPlayer->IsPlayerClass( TF_CLASS_WITCH )
		&& !pPlayer->m_Shared.InCond( TF_COND_HALLOWEEN_GHOST_MODE );

	if ( bWitch )
	{
		if ( CTFMinigameLogic::GetMinigameLogic() && CTFMinigameLogic::GetMinigameLogic()->GetActiveMinigame() && TFGameRules() && ( TFGameRules()->State_Get() != GR_STATE_RND_RUNNING ) )
			return false;

		if ( WitchUsingDeck( pPlayer ) )
		{
			if ( m_pSpellIcon )
				m_pSpellIcon->SetImage( GetDeckCardIcon( pPlayer ) );
			if ( m_pKeyBinding )
				m_pKeyBinding->SetVisible( false );
			if ( ( pPlayer->m_Shared.GetDeckCard() == DECK_NONE && pPlayer->m_Shared.GetDeckReady() > gpGlobals->curtime )
				|| pPlayer->m_Shared.GetDeckCard() == DECK_LUCKY )
			{
				const float flRemain = pPlayer->m_Shared.GetDeckReady() - gpGlobals->curtime;
				int nSec = (int)flRemain;
				if ( flRemain > (float)nSec )
					++nSec;
				if ( nSec < 1 )
					nSec = 1;
				SetDialogVariable( "counttext", nSec );
			}
			else if ( pPlayer->m_Shared.GetDeckCharges() > 0 )
			{
				SetDialogVariable( "counttext", pPlayer->m_Shared.GetDeckCharges() );
			}
			else
			{
				SetDialogVariable( "counttext", "" );
			}
			PlaceBesideManaMeter();
			return CHudElement::ShouldDraw();
		}

		const int iSlot = pPlayer->m_Shared.GetWitchSpell();
		UpdateSpellText( GetWitchSpellGameIndex( pPlayer, iSlot ), GetWitchSpellManaCostForPlayer( pPlayer, iSlot ) );
		PlaceBesideManaMeter();
		return CHudElement::ShouldDraw();
	}

	if ( m_bRestPosSaved )
	{
		int x, y;
		GetPos( x, y );
		if ( x != m_iRestX || y != m_iRestY )
			SetPos( m_iRestX, m_iRestY );
	}

	if ( TFGameRules() && TFGameRules()->IsUsingSpells() )
	{
		if ( CTFMinigameLogic::GetMinigameLogic() && CTFMinigameLogic::GetMinigameLogic()->GetActiveMinigame() && ( TFGameRules()->State_Get() != GR_STATE_RND_RUNNING ) )
			return false;

		C_TFPlayer *pPlayer = C_TFPlayer::GetLocalTFPlayer();
		if ( pPlayer && pPlayer->IsAlive() && !pPlayer->m_Shared.InCond( TF_COND_HALLOWEEN_GHOST_MODE ) )
		{
			CTFSpellBook *pSpellBook = dynamic_cast<CTFSpellBook*>( pPlayer->GetEntityForLoadoutSlot( LOADOUT_POSITION_ACTION ) );
			if ( pSpellBook )
			{
				UpdateSpellText( pSpellBook->m_iSelectedSpellIndex, pSpellBook->m_iSpellCharges );
				return CHudElement::ShouldDraw();
			}
		}
	}
	return false;
}
//=============================================================================
void CHudSpellMenu::UpdateSpellText( int iSpellIndex, int iChargeCount )
{
	if ( iSpellIndex == SPELL_EMPTY || ( iChargeCount <= 0 && iSpellIndex != SPELL_UNKNOWN ) )
	{
		SetDialogVariable( "counttext", "..." );
		//SetDialogVariable( "selectedspell", g_pVGuiLocalize->Find( pSpellData->m_pSpellUiName ) );
		m_pSpellIcon->SetImage( "spellbook_nospell" );
		m_flRollTickGap = 0.01f;
		m_iNextRollTime = 0;
		m_pKeyBinding->SetVisible( false );
		return;
	}

	m_pSpellIcon->SetVisible( true );

	C_TFPlayer *pLocalPlayer = C_TFPlayer::GetLocalTFPlayer();
	if ( !pLocalPlayer )
		return;

	static wchar_t wLabel[256];

	if ( iSpellIndex == SPELL_UNKNOWN )
	{
		if ( m_iNextRollTime > gpGlobals->curtime )
			return;
		m_iNextRollTime = gpGlobals->curtime + m_flRollTickGap;
		m_flRollTickGap += 0.015f;
		static int s_iRandSpell = 0;
		s_iRandSpell = ( s_iRandSpell + 1 ) % GetTotalSpellCount( pLocalPlayer );
		const spell_data_t *pSpellData = GetSpellData( s_iRandSpell );
		SetDialogVariable( "counttext", "?" );
		m_pSpellIcon->SetImage( pSpellData->m_pIconName );

		pLocalPlayer->EmitSound( m_bTickSoundA ? "Halloween.spelltick_a" : "Halloween.spelltick_b" );
		m_bTickSoundA = !m_bTickSoundA;
				
		m_iPrevSelectedSpell = SPELL_UNKNOWN;
		m_pKeyBinding->SetVisible( false );
	}
	else
	{
		m_flRollTickGap = 0.01f;
		m_iNextRollTime = 0;
		const spell_data_t *pSpellData = GetSpellData( iSpellIndex );
		if ( pSpellData )
		{
			SetDialogVariable( "counttext", iChargeCount );
			m_pSpellIcon->SetImage( pSpellData->m_pIconName );
			if ( m_iPrevSelectedSpell != iSpellIndex && iSpellIndex != SPELL_EMPTY )
			{
				pLocalPlayer->EmitSound( "Halloween.spelltick_set" );
			}
			m_iPrevSelectedSpell = iSpellIndex;
			if ( pLocalPlayer->IsPlayerClass( TF_CLASS_WITCH ) )
			{
				m_pKeyBinding->SetVisible( false );
				vgui::Panel *pCount = FindChildByName( "CountText", true );
				const int iCost = GetWitchSpellManaCostForPlayer( pLocalPlayer, pLocalPlayer->m_Shared.GetWitchSpell() );
				int nCasts = 0;
				if ( iCost > 0 )
					nCasts = (int)( pLocalPlayer->m_Shared.GetSpyCloakMeter() / (float)iCost );
				SetDialogVariable( "counttext", nCasts );
				if ( pCount )
					pCount->SetVisible( true );
			}
			else
			{
				vgui::Panel *pCount = FindChildByName( "CountText", true );
				if ( pCount )
					pCount->SetVisible( true );

				m_pKeyBinding->SetVisible( !cl_hud_minmode.GetBool() );

				// Action Key Text
				wchar_t wKeyReplaced[256];
				UTIL_ReplaceKeyBindings( g_pVGuiLocalize->Find( "#TF_Spell_Action" ), 0, wKeyReplaced, sizeof( wKeyReplaced ) );
				SetDialogVariable( "actiontext", wKeyReplaced );
			}
		}
	}
}

//-----------------------------------------------------------------------------
// CEquipSpellbookNotification
//-----------------------------------------------------------------------------
void CEquipSpellbookNotification::Accept()
{
	m_bHasTriggered = true;
		
	CPlayerInventory *pLocalInv = TFInventoryManager()->GetLocalInventory();
	if ( !pLocalInv )
	{
		MarkForDeletion();
		return;
	}

	C_TFPlayer *pLocalPlayer = C_TFPlayer::GetLocalTFPlayer();
	if ( !pLocalPlayer )
	{
		MarkForDeletion();
		return;
	}

	// try to equip non-stock-spellbook first
	static CSchemaItemDefHandle pItemDef_Spellbook( "Basic Spellbook" );
	static CSchemaItemDefHandle pItemDef_Diary( "Secret Diary" );
	static CSchemaItemDefHandle pItemDef_FancySpellbook( "Halloween Spellbook" );

	Assert( pItemDef_Spellbook );
	Assert( pItemDef_Diary );
	Assert( pItemDef_FancySpellbook );

	CEconItemView *pSpellBook = NULL;

	if ( pItemDef_Spellbook && pItemDef_Diary && pItemDef_FancySpellbook )
	{
		for ( int i = 0 ; i < pLocalInv->GetItemCount() ; ++i )
		{
			CEconItemView *pItem = pLocalInv->GetItem( i );
			Assert( pItem );
			if ( pItem->GetItemDefinition() == pItemDef_Spellbook 
				|| pItem->GetItemDefinition() == pItemDef_Diary 
				|| pItem->GetItemDefinition() == pItemDef_FancySpellbook 
			) {
				pSpellBook = pItem;
				break;
			}
		}
	}

	// Default item becomes a spellbook in this mode
	itemid_t iItemId = INVALID_ITEM_ID;
	if ( pSpellBook )
	{
		iItemId = pSpellBook->GetItemID();
	}

	TFInventoryManager()->EquipItemInLoadout( pLocalPlayer->GetPlayerClass()->GetClassIndex(), LOADOUT_POSITION_ACTION, iItemId );
	
	// Tell the GC to tell server that we should respawn if we're in a respawn room

	MarkForDeletion();
}

//===========================================================================================
void CEquipSpellbookNotification::UpdateTick()
{
	C_TFPlayer *pLocalPlayer = C_TFPlayer::GetLocalTFPlayer();
	if ( pLocalPlayer )
	{
		CTFSpellBook *pSpellBook = dynamic_cast<CTFSpellBook*>( pLocalPlayer->Weapon_OwnsThisID( TF_WEAPON_SPELLBOOK ) );
		if ( pSpellBook )
		{
			MarkForDeletion();
		}
	}
}
#endif // CLIENT_DLL

//===========================================================================================
//
// CTFSpellBook
//
//===========================================================================================
CTFSpellBook::CTFSpellBook()
{
	m_iSelectedSpellIndex = -1;
	m_iSpellCharges = 0;
	m_flTimeNextSpell = 0;
	m_bFiredAttack = false;
#ifdef CLIENT_DLL
	m_flTimeNextErrorSound = 0;
	m_hHandEffect = NULL;
	m_hHandEffectWeapon = NULL;
#endif // CLIENT_DLL

#ifdef GAME_DLL
	m_pStoredLastWpn = NULL;
	m_iPreviouslyCastSpell = -1;
#endif // GAME_DLL
}

void CTFSpellBook::Precache()
{
	PrecacheScriptSound( "Halloween.Merasmus_Spell" );
	PrecacheScriptSound( "Weapon_SniperRailgun_Large.SingleCrit" );
	PrecacheScriptSound( "Halloween.spelltick_a" );
	PrecacheScriptSound( "Halloween.spelltick_b" );
	PrecacheScriptSound( "Halloween.spelltick_set" );

	PrecacheScriptSound( "Halloween.spell_athletic" );
	PrecacheScriptSound( "Halloween.spell_bat_cast" );
	PrecacheScriptSound( "Halloween.spell_bat_impact" );
	PrecacheScriptSound( "Halloween.spell_blastjump" );
	PrecacheScriptSound( "Halloween.spell_fireball_cast" );
	PrecacheScriptSound( "Halloween.spell_fireball_impact" );
	PrecacheScriptSound( "Halloween.spell_lightning_cast" );
	PrecacheScriptSound( "Halloween.spell_lightning_impact" );
	PrecacheScriptSound( "Halloween.spell_meteor_cast" );
	PrecacheScriptSound( "Halloween.spell_meteor_impact" );
	PrecacheScriptSound( "Halloween.spell_mirv_cast" );
	PrecacheScriptSound( "Halloween.spell_mirv_explode_primary" );
	PrecacheScriptSound( "Halloween.spell_mirv_explode_secondary" );
	PrecacheScriptSound( "Halloween.spell_skeleton_horde_cast" );
	PrecacheScriptSound( "Halloween.spell_skeleton_horde_rise" );
	PrecacheScriptSound( "Halloween.spell_spawn_boss" );
	PrecacheScriptSound( "Halloween.spell_stealth" );
	PrecacheScriptSound( "Halloween.spell_teleport" );
	PrecacheScriptSound( "Halloween.spell_overheal" );
	PrecacheScriptSound( "Halloween.MerasmusWheelBigHead" );
	PrecacheScriptSound( "Halloween.MerasmusWheelShrunkHead" );
	PrecacheScriptSound( "Halloween.MerasmusWheelJarate" );
	PrecacheScriptSound( "Halloween.MerasmusWheelUber" );
	PrecacheScriptSound( "Halloween.MerasmusWheelGravity" );
	PrecacheScriptSound( "Halloween.MerasmusWheelSuperJump" );
	PrecacheScriptSound( "Halloween.MerasmusWheelCrits" );
	PrecacheScriptSound( "Halloween.MerasmusWheelSuperSpeed" );
	PrecacheScriptSound( "Halloween.MerasmusWheelBurn" );
	PrecacheSound( "misc/halloween/merasmus_appear.wav" );

	// The MIRV is a cannonball. Its first impact otherwise force-loads a
	// physics sound inside the projectile think and stalls that think.
	PrecacheModel( "models/weapons/w_models/w_cannonball.mdl" );
	PrecacheModel( "models/props_halloween/pumpkin_explode.mdl" );
	PrecacheModel( "models/props_halloween/pumpkin_explode_teamcolor.mdl" );
	PrecacheScriptSound( "Halloween.PumpkinExplode" );
	PrecacheSound( "physics/metal/metal_solid_impact_soft1.wav" );
	PrecacheSound( "physics/metal/metal_solid_impact_soft2.wav" );
	PrecacheSound( "physics/metal/metal_solid_impact_soft3.wav" );
	PrecacheSound( "physics/metal/metal_solid_impact_soft4.wav" );

	PrecacheParticleSystem( "merasmus_zap" );
	PrecacheParticleSystem( "spell_cast_wheel_red" );
	PrecacheParticleSystem( "spell_cast_wheel_blue" );
	PrecacheParticleSystem( "Explosion_bubbles" );
	PrecacheParticleSystem( "ExplosionCore_buildings" );
	PrecacheParticleSystem( "water_splash01" );
	PrecacheParticleSystem( "healshot_trail_blue" );
	PrecacheParticleSystem( "healshot_trail_red" );
	PrecacheParticleSystem( "xms_snowburst" );
	PrecacheParticleSystem( "bomibomicon_ring" );
	PrecacheParticleSystem( "bombinomicon_burningdebris" );
	PrecacheParticleSystem( "merasmus_tp_bits" );
	PrecacheParticleSystem( "spell_fireball_tendril_parent_red" );
	PrecacheParticleSystem( "spell_fireball_tendril_parent_blue" );
	PrecacheParticleSystem( "spell_fireball_small_blue" );
	PrecacheParticleSystem( "spell_fireball_small_red" );
	PrecacheParticleSystem( "spell_lightningball_parent_blue" );
	PrecacheParticleSystem( "spell_lightningball_parent_red" );
	PrecacheParticleSystem( "spell_lightningball_hit_blue" );
	PrecacheParticleSystem( "spell_lightningball_hit_red" );
	
	PrecacheParticleSystem( "eyeboss_tp_vortex" );
	PrecacheParticleSystem( "eyeboss_tp_player" );
	PrecacheParticleSystem( "spell_overheal_red" );
	PrecacheParticleSystem( "spell_overheal_blue" );
	PrecacheParticleSystem( "spell_teleport_red" );
	PrecacheParticleSystem( "spell_teleport_blue" );
	PrecacheParticleSystem( "spell_batball_red" );
	PrecacheParticleSystem( "spell_batball_blue" );
	PrecacheParticleSystem( "spell_batball_throw_red" );
	PrecacheParticleSystem( "spell_batball_throw_blue" );
	PrecacheParticleSystem( "spell_batball_impact_red" );
	PrecacheParticleSystem( "spell_batball_impact_blue" );
	
	PrecacheParticleSystem( "spell_pumpkin_mirv_goop_red" );
	PrecacheParticleSystem( "spell_pumpkin_mirv_goop_blue" );
	PrecacheParticleSystem( "spell_skeleton_goop_green" );

	PrecacheParticleSystem( "spellbook_rainbow" );
	PrecacheParticleSystem( "spellbook_major_burning" );
	PrecacheParticleSystem( "spellbook_minor_burning" );
	PrecacheModel( "models/props_mvm/mvm_human_skull_collide.mdl" );
	PrecacheModel( "models/props_lakeside_event/bomb_temp_hat.mdl" );
	PrecacheModel( SPELL_BOXING_GLOVE );
	PrecacheModel( "models/props_halloween/bombonomicon.mdl" ); // bomb head spell
	PrecacheParticleSystem( "halloween_rockettrail" );
	PrecacheParticleSystem( "ExplosionCore_MidAir" );

#ifdef GAME_DLL
	UTIL_PrecacheOther( "tf_projectile_jar" );
	UTIL_PrecacheOther( "tf_projectile_spellheadfate" );
	UTIL_PrecacheOther( "tf_spell_headfatefield" );
	UTIL_PrecacheOther( "tf_projectile_spelljaraterain" );
	UTIL_PrecacheOther( "tf_projectile_spelllowgravity" );
	UTIL_PrecacheOther( "tf_spell_jaraterainspawner" );
	UTIL_PrecacheOther( "tf_spell_timedbuff" );
#endif

#ifdef GAME_DLL
	CEyeballBoss::PrecacheEyeballBoss();
	CZombie::PrecacheZombie();
#endif // GAME_DLL

	BaseClass::Precache();
}

//-----------------------------------------------------------------------------
void CTFSpellBook::PrimaryAttack()
{
	// cast spell
	if ( m_flTimeNextSpell > gpGlobals->curtime )
		return;

	CTFPlayer *pPlayer = GetTFPlayerOwner();
	if ( !pPlayer )
		return;

	bool bCastSuccessful = false;
	
	bCastSuccessful = CanCastSpell( pPlayer );

	if ( bCastSuccessful ) 
	{
#ifdef GAME_DLL
		SpeakSpellConceptIfAllowed();
		CalcIsAttackCritical();
		
		// We need to do this before PrimaryAttack so we use the right spell index
		if ( pPlayer->m_Shared.InCond( TF_COND_HALLOWEEN_KART ) )
		{
			CastKartSpell();
			pPlayer->DoAnimationEvent( PLAYERANIMEVENT_CUSTOM_GESTURE, ACT_KART_ACTION_SHOOT );
		}
		else
		{
			CastSpell( pPlayer, m_iSelectedSpellIndex );
			BaseClass::PrimaryAttack();
		}
#endif
		
#ifdef GAME_DLL
		// set a default time cast time if none added
		if ( m_flTimeNextSpell < gpGlobals->curtime )
		{
			m_flTimeNextSpell = gpGlobals->curtime + 0.5f;
		}
#endif // GAME_DLL
	}
#ifdef CLIENT_DLL
	else
	{
		if ( m_flTimeNextErrorSound < gpGlobals->curtime )
		{
			m_flTimeNextErrorSound = gpGlobals->curtime + 0.5f;
			pPlayer->EmitSound( "Player.DenyWeaponSelection" );
		}
	}
#endif // CLIENT_DLL
}

//-----------------------------------------------------------------------------
void CTFSpellBook::ItemBusyFrame( void )
{
#ifdef CLIENT_DLL
	if ( m_hHandEffectWeapon && m_hHandEffect )
		return;

	CTFPlayer *pPlayer = GetTFPlayerOwner();
	if ( !pPlayer )
		return;

	if ( IsFirstPersonView() )
	{
		m_hHandEffectWeapon = pPlayer->GetViewModel();
	}
	else
	{
		m_hHandEffectWeapon = pPlayer;
	}

	if ( !m_hHandEffectWeapon )
		return;

	if ( UsingViewModel() && !g_pClientMode->ShouldDrawViewModel() )
	{
		// Prevent effects when the ViewModel is hidden with r_drawviewmodel=0
		return;
	}

	C_BaseAnimating* pBase = (C_BaseAnimating*)m_hHandEffectWeapon.Get();
	int iAttachment = pBase->C_BaseAnimating::LookupAttachment( "effect_hand_R" );

	// Start the muzzle flash, if a system hasn't already been started.
	if ( iAttachment > 0 )
	{
		const char *pszEffectName = GetHandEffect( GetAttributeContainer()->GetItem(), m_iSelectedSpellIndex >= ARRAYSIZE( g_NormalSpellList ) );
		if ( pszEffectName )
		{
			m_hHandEffect = pBase->ParticleProp()->Create( pszEffectName, PATTACH_POINT_FOLLOW, iAttachment );
		}
	}
	else
	{
		if ( m_hHandEffect )
		{
			m_hHandEffectWeapon->ParticleProp()->StopEmission( m_hHandEffect );
			m_hHandEffectWeapon = NULL;
			m_hHandEffect		= NULL;
		}
	}
#endif
}

//-----------------------------------------------------------------------------
void CTFSpellBook::ItemHolsterFrame( void )
{
#ifdef CLIENT_DLL
	if ( !m_hHandEffectWeapon )
		return;

	// Stop the muzzle flash.
	if ( m_hHandEffect )
	{
		m_hHandEffectWeapon->ParticleProp()->StopEmission( m_hHandEffect );
		m_hHandEffectWeapon = NULL;
		m_hHandEffect		= NULL;
	}
#endif

#ifdef GAME_DLL
	m_bFiredAttack = false;
#endif
}

//-----------------------------------------------------------------------------
void CTFSpellBook::ItemPostFrame( void )
{
	BaseClass::ItemPostFrame();

#ifdef CLIENT_DLL
	// attempt to attack then switch back
	if ( !m_bFiredAttack && m_iSpellCharges > 0 )
	{
		PrimaryAttack();

		if ( m_hHandEffect )
		{
			m_hHandEffectWeapon->ParticleProp()->StopEmission( m_hHandEffect );
			m_hHandEffectWeapon = NULL;
			m_hHandEffect		= NULL;
		}
	}
#endif

#ifdef GAME_DLL
	if ( tf_test_spellindex.GetInt() > -1 )
	{
		SetSelectedSpell( tf_test_spellindex.GetInt() );
	}

	// attempt to attack then switch back
	if ( !m_bFiredAttack && m_iSpellCharges > 0 )
	{
		PrimaryAttack();
		m_bFiredAttack = true;
	}
	else
	{
		if ( m_flTimeNextSpell > gpGlobals->curtime )
			return;

		CTFPlayer *pPlayer = GetTFPlayerOwner();
		if ( !pPlayer )
			return;

		if ( pPlayer->Weapon_Switch( pPlayer->GetLastWeapon() ) )
		{
			if ( m_pStoredLastWpn != NULL && pPlayer->Weapon_CanSwitchTo( m_pStoredLastWpn.Get() ) )
			{
				pPlayer->Weapon_SetLast( m_pStoredLastWpn.Get() );
				m_pStoredLastWpn = NULL;
			}
			else
			{
				pPlayer->Weapon_SetLast( NULL );
			}
			m_bFiredAttack = false;
		}
	}
#endif //GAME_DLL
}

//-----------------------------------------------------------------------------
/* static */ const char* CTFSpellBook::GetHandEffect( CEconItemView *pItem, int iTier )
{
	// if fancy spellbook //1069
	int defIndex = pItem->GetItemDefIndex();
	if ( defIndex == 1069 )
	{
		if ( iTier > 0 )
		{
			return "spellbook_major_burning";
		}
		else
		{
			return "spellbook_minor_burning";
		}
	}		
	else if ( defIndex == 5605 ) // secret diary
	{
		return "spellbook_rainbow";
	}
	else   // else Basic SpellBook
	{
		if ( iTier > 0 )
		{
			return "spellbook_major_fire";
		}
		else
		{
			return "spellbook_minor_fire";
		}
	}
}

//-----------------------------------------------------------------------------
bool CTFSpellBook::HasASpellWithCharges() 
{ 
	return tf_test_spellindex.GetInt() > -1 || m_iSpellCharges > 0 || m_iSelectedSpellIndex == SPELL_UNKNOWN;
}

//-----------------------------------------------------------------------------
bool CTFSpellBook::CanCastSpell( CTFPlayer *pPlayer )
{
	if ( !pPlayer->m_Shared.InCond( TF_COND_HALLOWEEN_KART) && !pPlayer->CanAttack() )
		return false;

	if ( pPlayer->m_Shared.InCond( TF_COND_HALLOWEEN_THRILLER ) )
		return false;

	if ( tf_test_spellindex.GetInt() > -1 && tf_test_spellindex.GetInt() < GetTotalSpellCount( pPlayer ) )
		return true;

	return m_iSpellCharges > 0 && m_iSelectedSpellIndex >= 0 && m_iSelectedSpellIndex < GetTotalSpellCount( pPlayer );
}

//-----------------------------------------------------------------------------
void CTFSpellBook::PaySpellCost( CTFPlayer *pPlayer )
{
	m_iSpellCharges--;
}


//-----------------------------------------------------------------------------
void CTFSpellBook::ClearSpell()
{
	m_iSpellCharges = 0;
#ifdef GAME_DLL
	// If rolling for a spell, clear that too
	m_iNextSpell = SPELL_EMPTY;
#endif // GAME_DLL
}
//-----------------------------------------------------------------------------
CBaseEntity *CTFSpellBook::FireJar( CTFPlayer *pPlayer )
{
#ifdef GAME_DLL
	if ( pPlayer->m_Shared.InCond( TF_COND_HALLOWEEN_KART ) )
	{
		TossJarThink();
	}
	else
	{
		SetContextThink( &CTFJar::TossJarThink, gpGlobals->curtime + 0.01f, "TOSS_JAR_THINK" );
	}
#endif
	return NULL;
}

//-----------------------------------------------------------------------------
// The spellbook draws and idles like the Spy disguise kit. A cast does not.
// She fires with another weapon out, so only the attack is swapped for the
// spell throw, and only while a cast is in progress. Leaving it on would turn
// her gun's idle and draw into the kit's.
//-----------------------------------------------------------------------------
static int s_nWitchSpellActivityDepth = 0;

void CTFSpellBook::BeginWitchSpellActivities()
{
	s_nWitchSpellActivityDepth++;
}

void CTFSpellBook::EndWitchSpellActivities()
{
	if ( s_nWitchSpellActivityDepth > 0 )
		s_nWitchSpellActivityDepth--;
}

Activity CTFSpellBook::GetWitchSpellActivityOverride( int iTeam, Activity actBase )
{
	(void)iTeam;

	if ( s_nWitchSpellActivityDepth <= 0 )
		return actBase;

	// Not the book's disguise-kit click. c_spy_arms plays this as spell_fire.
	if ( actBase == ACT_VM_PRIMARYATTACK )
		return ACT_SPELL_VM_FIRE;

	return actBase;
}

//-----------------------------------------------------------------------------
// The gun stays out. Ask it for a primary attack while the spell throw is
// forced on, so the arms play ACT_SPELL_VM_FIRE. Client and server both run
// this from the predicted cast.
//-----------------------------------------------------------------------------
void CTFSpellBook::PlayWitchThrowViewmodel( CTFPlayer *pPlayer )
{
	if ( !pPlayer || !pPlayer->IsPlayerClass( TF_CLASS_WITCH ) )
		return;

	CBaseCombatWeapon *pWeapon = pPlayer->GetActiveWeapon();
	if ( !pWeapon )
		return;

	BeginWitchSpellActivities();
	pWeapon->SendWeaponAnim( ACT_VM_PRIMARYATTACK );
	EndWitchSpellActivities();

	// SendWeaponAnim looks the sequence up on the weapon. In first person that
	// model is the arms, which is where spell_fire lives. If that missed, the
	// gun's own fire is what just played. Put the toss on instead.
	if ( pWeapon->GetActivity() != ACT_SPELL_VM_FIRE )
	{
		int iSeq = pWeapon->SelectWeightedSequence( ACT_SPELL_VM_FIRE );
		if ( iSeq < 0 )
			iSeq = pWeapon->LookupSequence( "spell_fire" );

		if ( iSeq >= 0 )
		{
			pWeapon->SetActivity( ACT_SPELL_VM_FIRE );
			pWeapon->SetSequence( iSeq );
			pWeapon->SendViewModelAnim( iSeq );
		}
		else
		{
			CBaseViewModel *pFallback = pPlayer->GetViewModel( 0 );
			if ( pFallback )
			{
				iSeq = pFallback->SelectWeightedSequence( ACT_SPELL_VM_FIRE );
				if ( iSeq < 0 )
					iSeq = pFallback->LookupSequence( "spell_fire" );
				if ( iSeq >= 0 )
					pFallback->SendViewModelMatchingSequence( iSeq );
			}
		}
	}

	// WeaponIdle calls SendWeaponAnim( ACT_VM_IDLE ) the moment this elapses
	// and would wipe the throw. Client and server must store the same time.
	CBaseViewModel *pVM = pPlayer->GetViewModel( 0 );
	float flDur = 0.8f;
	if ( pVM )
	{
		float flSeq = pVM->SequenceDuration();
		if ( flSeq > flDur )
			flDur = flSeq;
	}
	else
	{
		float flSeq = pWeapon->SequenceDuration();
		if ( flSeq > flDur )
			flDur = flSeq;
	}

	float flHold = gpGlobals->curtime + flDur;
	if ( pWeapon->GetWeaponIdleTime() < flHold )
		pWeapon->SetWeaponIdleTime( flHold );
}

#ifdef GAME_DLL
//-----------------------------------------------------------------------------
void CTFSpellBook::TossJarThink( void )
{
	CTFPlayer *pPlayer = GetTFPlayerOwner();
	if ( !pPlayer )
		return;

	// Self casts
	const spell_data_t *pSpellData = GetSpellData( m_iPreviouslyCastSpell );
	if ( !pSpellData )
		return;

	if ( pSpellData->m_eSpellType == SPELL_SELF )
	{
		// Self casts
		if ( TFGameRules() )
		{
			TFGameRules()->HaveAllPlayersSpeakConceptIfAllowed( pSpellData->m_iSpellContext, ( pPlayer->GetTeamNumber() == TF_TEAM_RED ) ? TF_TEAM_BLUE : TF_TEAM_RED );
		}
		// Play a sound immediately for self-cast spells
		EmitSound( pSpellData->m_pszCastSound );
		pSpellData->m_pCastSpell( pPlayer );
		return;
	}

	Vector vecForward, vecRight, vecUp;
	AngleVectors( pPlayer->EyeAngles(), &vecForward, &vecRight, &vecUp );

	float fRight = SpellTossRightOffset( pPlayer );
	Vector vecSrc = pPlayer->Weapon_ShootPosition();
	// Make spell toss position at the hand
	vecSrc = vecSrc + ( vecUp * -9.0f ) + ( vecRight * fRight ) + ( vecForward * 3.0f );

	Vector vecVelocity = GetVelocityVector( vecForward, vecRight, vecUp ) * pSpellData->m_flSpeedScale;
	if ( pSpellData->m_pSpellEntityName && !Q_stricmp( pSpellData->m_pSpellEntityName, "tf_projectile_spelltransposeteleport" ) )
	{
		const float flSpeed = RemapValClamped( WitchTeleportChargeFraction( pPlayer ), 0.f, 1.f, TF_PIPEBOMB_MIN_CHARGE_VEL, TF_PIPEBOMB_MAX_CHARGE_VEL );
		vecVelocity = vecForward * flSpeed + vecUp * 200.f;
	}
	QAngle angForward = pPlayer->EyeAngles();

	// Halloween Hack
	// Eye Angles slighty higher
	if ( pPlayer->m_Shared.InCond( TF_COND_HALLOWEEN_KART ) )
	{
		// Add More up for Jar
		angForward = pPlayer->GetAbsAngles();
		if ( pSpellData->m_eSpellType == SPELL_JAR )
		{
			angForward.x -= 10.0f;
		}

		AngleVectors( angForward, &vecForward, &vecRight, &vecUp );
		vecVelocity = vecForward * tf_halloween_kart_rocketspell_speed.GetFloat();
	}

	trace_t trace;	
	Vector vecEye = pPlayer->EyePosition();
	CTraceFilterSimple traceFilter( this, COLLISION_GROUP_NONE );
	UTIL_TraceHull( vecEye, vecSrc, -Vector(8,8,8), Vector(8,8,8), MASK_SOLID_BRUSHONLY, &traceFilter, &trace );

	// If we started in solid, don't let them fire at all
	if ( trace.startsolid )
		return;

	// Play a sound when we actually cast the projectile
	EmitSound( pSpellData->m_pszCastSound );

	switch ( pSpellData->m_eSpellType )
	{
	case SPELL_ROCKET :
		{
			//QAngle angForward;
			//GetProjectileFireSetup( pPlayer, Vector(0,0,0), &vecSrc, &angForward, false );
			CreateSpellRocket( trace.endpos, angForward, vecVelocity, GetAngularImpulse(), pPlayer, GetTFWpnData() );
		}
		break;
	case SPELL_JAR :
		{
			CreateSpellJar( trace.endpos, angForward, vecVelocity, GetAngularImpulse(), pPlayer, GetTFWpnData() );
		}
		break;
	case SPELL_SELF :
		break;
	}
}

//-----------------------------------------------------------------------------
// Purpose:
//-----------------------------------------------------------------------------
void CTFSpellBook::CreateSpellRocket( const Vector &position, const QAngle &angles, const Vector &velocity, 
	const AngularImpulse &angVelocity, CBaseCombatCharacter *pOwner, const CTFWeaponInfo &weaponInfo )
{
	const spell_data_t* pSpellData = GetSpellData( m_iPreviouslyCastSpell );
	if ( !pSpellData )
	{
		return;
	}

	ASSERT( pSpellData->m_eSpellType == SPELL_ROCKET );
	CTFProjectile_Rocket *pRocket = static_cast<CTFProjectile_Rocket*>( CBaseEntity::CreateNoSpawn( pSpellData->m_pSpellEntityName, position, angles, pOwner ) );
	if ( pRocket )
	{
		pRocket->SetOwnerEntity( pOwner );
		pRocket->SetLauncher( this ); 

		Vector vForward;
		AngleVectors( angles, &vForward, NULL, NULL );
		pRocket->SetAbsVelocity( vForward * velocity.Length() );

		pRocket->SetDamage( weaponInfo.GetWeaponData(TF_WEAPON_PRIMARY_MODE).m_nDamage );
		pRocket->ChangeTeam( pOwner ? pOwner->GetTeamNumber() : TEAM_UNASSIGNED );
		CTFPlayer *pTFOwner = ToTFPlayer( pOwner );
		pRocket->SetCritical( IsCurrentAttackACrit() || ( pTFOwner && ( pTFOwner->m_Shared.IsCritBoosted() || pTFOwner->m_Shared.IsDeckForceCrit() ) ) );

		IPhysicsObject *pPhysicsObject = pRocket->VPhysicsGetObject();
		if ( pPhysicsObject )
		{
			pPhysicsObject->AddVelocity( &velocity, &angVelocity );
		}

		DispatchSpawn( pRocket );
	}
}
//-----------------------------------------------------------------------------
void CTFSpellBook::CreateSpellJar( const Vector &position, const QAngle &angles, const Vector &velocity, 
	const AngularImpulse &angVelocity, CBaseCombatCharacter *pOwner, const CTFWeaponInfo &weaponInfo )
{
	const spell_data_t* pSpellData = GetSpellData( m_iPreviouslyCastSpell );
	if ( !pSpellData )
	{
		return;
	}

	ASSERT( pSpellData->m_eSpellType == SPELL_JAR );
	CTFProjectile_Jar *pGrenade = static_cast<CTFProjectile_Jar*>( CBaseEntity::CreateNoSpawn( pSpellData->m_pSpellEntityName, position, angles, pOwner ) );
	if ( pGrenade )
	{
		// Set the pipebomb mode before calling spawn, so the model & associated vphysics get setup properly.
		pGrenade->SetPipebombMode();
		DispatchSpawn( pGrenade );

		IPhysicsObject *pPhys = pGrenade->VPhysicsGetObject();
		if ( pPhys )
		{
			pPhys->SetMass( 5.0f );
		}

		pGrenade->InitGrenade( velocity, vec3_origin, pOwner, weaponInfo );
		pGrenade->m_flFullDamage = 0;
		pGrenade->ApplyLocalAngularVelocityImpulse( vec3_origin );
		CTFPlayer *pTFOwner = ToTFPlayer( pOwner );
		pGrenade->SetCritical( IsCurrentAttackACrit() || ( pTFOwner && ( pTFOwner->m_Shared.IsCritBoosted() || pTFOwner->m_Shared.IsDeckForceCrit() ) ) );		
	}
}

//-----------------------------------------------------------------------------
void CTFSpellBook::RollNewSpell( int iTier, bool bForceReroll /*= false*/ )
{
	// do not do anything if we already have a spell for low tier, always roll for high tier
	if ( m_iSpellCharges > 0 && iTier == 0 && !bForceReroll )
		return;

	CTFPlayer *pPlayer = GetTFPlayerOwner();
	if ( !pPlayer )
		return;

	int iNextSpell = SPELL_EMPTY;
	// Halloween 2014
	// This is dumb, make spell lists better somehow
	if ( pPlayer->m_Shared.InCond( TF_COND_HALLOWEEN_KART ) )
	{
		iNextSpell = RandomInt( ARRAYSIZE( g_NormalSpellList ) + ARRAYSIZE( g_RareSpellList ), GetTotalSpellCount( pPlayer ) - 1 );
	}
	else if ( iTier == 0 )
	{
		// Doomsday has special spell list
		if ( TFGameRules() && TFGameRules()->GetHalloweenScenario( ) == CTFGameRules::HALLOWEEN_SCENARIO_DOOMSDAY )
		{
			iNextSpell = g_doomsdayNormalSpellIndexList[ RandomInt( 0, ARRAYSIZE( g_doomsdayNormalSpellIndexList ) - 1 ) ];
		}
		// Helltower has normal spell list
		else if ( TFGameRules() && TFGameRules()->GetHalloweenScenario( ) == CTFGameRules::HALLOWEEN_SCENARIO_HIGHTOWER )
		{
			iNextSpell = RandomInt( 0, ARRAYSIZE( g_NormalSpellList ) - 1 );
		}
		// everyone else uses special list
		else
		{
			iNextSpell = g_generalSpellIndexList[ RandomInt( 0, ARRAYSIZE( g_generalSpellIndexList ) - 1 ) ];
		}
	}
	else // rare spell should not be the else
	{	
		// Doomsday has special spell list
		if ( TFGameRules() && TFGameRules()->GetHalloweenScenario( ) == CTFGameRules::HALLOWEEN_SCENARIO_DOOMSDAY )
		{
			iNextSpell = g_doomsdayRareSpellIndexList[ RandomInt( 0, ARRAYSIZE( g_doomsdayRareSpellIndexList ) - 1 ) ];
		}
		else
		{
			// g_NavMeshSpells
			// If there's no Nav mesh do not allow the upper range of spells (summons)
			int iIndexReduction = 1;
			if ( ( TheNavMesh == NULL ) || ( TheNavMesh->GetNavAreaCount() <= 0 ) )
			{
				iIndexReduction += g_NavMeshSpells;
			}
			iNextSpell = RandomInt( ARRAYSIZE( g_NormalSpellList ), GetTotalSpellCount( pPlayer ) - 1 );
		}
	}
	
	const float flRollTime = 2.f;

	m_iNextSpell = iNextSpell;
	SetSelectedSpell( SPELL_UNKNOWN );
	SetContextThink( &CTFSpellBook::RollNewSpellFinish, gpGlobals->curtime + flRollTime, "SpellRollFinish" );
}

//-----------------------------------------------------------------------------
void CTFSpellBook::RollNewSpellFinish( void )
{
	SetSelectedSpell( m_iNextSpell );

	if ( m_iNextSpell < 0 )
		return;

	// response rules
	CTFPlayer *pPlayer = GetTFPlayerOwner();
	if ( !pPlayer )
	{
		return;
	}
	int iConcept = MP_CONCEPT_NONE;
	if ( m_iNextSpell < ARRAYSIZE( g_NormalSpellList ) )
	{
		iConcept = MP_CONCEPT_PLAYER_SPELL_PICKUP_COMMON;
	}
	else
	{
		iConcept = MP_CONCEPT_PLAYER_SPELL_PICKUP_RARE;
	}

	if ( iConcept != MP_CONCEPT_NONE )
	{
		pPlayer->SpeakConceptIfAllowed( iConcept );
	}
}

//-----------------------------------------------------------------------------
void CTFSpellBook::SetSelectedSpell( int index )
{
	m_iSelectedSpellIndex = index;

	const spell_data_t *pSpellData = GetSpellData( m_iSelectedSpellIndex );
	m_iSpellCharges = pSpellData ? pSpellData->m_iSpellCharges : 0;

	if ( pSpellData && pSpellData->m_bAutoCast )
	{
		PrimaryAttack();
	}
}
//-----------------------------------------------------------------------------
void CTFSpellBook::SpeakSpellConceptIfAllowed()
{
	CTFPlayer *pPlayer = GetTFPlayerOwner();
	if ( !pPlayer || m_iSpellCharges <= 0 )
		return;

	const spell_data_t *pSpellData = GetSpellData( m_iSelectedSpellIndex );
	if ( pSpellData )
	{
		pPlayer->SpeakConceptIfAllowed( pSpellData->m_iCastContext );
	}
}

//------------------------------------------------------------------------------------------------------------------------------------
// KART FUNCTIONS
//------------------------------------------------------------------------------------------------------------------------------------
void CTFSpellBook::CastKartSpell()
{
#ifdef GAME_DLL
	// cast spell time
	if ( m_flTimeNextSpell > gpGlobals->curtime )
		return;

	CTFPlayer *pPlayer = GetTFPlayerOwner();
	if ( !pPlayer )
		return;

	if ( m_iSpellCharges <= 0 )
	{
		if ( tf_test_spellindex.GetInt() < 0 || tf_test_spellindex.GetInt() > GetTotalSpellCount( pPlayer ) )
			return;
	}
	
	// Save off what we cast for jar think
	PaySpellCost( pPlayer );

	m_iPreviouslyCastSpell = m_iSelectedSpellIndex;
	FireProjectile( pPlayer );

	m_flTimeNextSpell = gpGlobals->curtime + 0.5f;

	// Create one off spell effect in front of the player
	Vector origin = pPlayer->GetAbsOrigin();
	CPVSFilter filter( origin );

	if ( GetTeamNumber() == TF_TEAM_RED )
	{
		TE_TFParticleEffect( filter, 0.0, "spell_cast_wheel_red", origin + Vector( 0, 0, 100 ), vec3_angle, pPlayer, PATTACH_ABSORIGIN_FOLLOW );
	}
	else
	{
		TE_TFParticleEffect( filter, 0.0, "spell_cast_wheel_blue", origin + Vector( 0, 0, 100 ), vec3_angle, pPlayer, PATTACH_ABSORIGIN_FOLLOW );
	}

#endif
}

//-----------------------------------------------------------------------------
// Individual spells
//-----------------------------------------------------------------------------
bool CTFSpellBook::CastSpell( CTFPlayer *pPlayer, int iSpellIndex )
{
	if ( CanCastSpell( pPlayer ) )	
	{
		PaySpellCost( pPlayer );
		const spell_data_t *pSpellData = GetSpellData( m_iSelectedSpellIndex );
		if ( !pSpellData)
			return false;

		if ( IsRareSpell( iSpellIndex ) )
		{
			if ( TFGameRules() && TFGameRules()->IsHalloweenScenario( CTFGameRules::HALLOWEEN_SCENARIO_HIGHTOWER ) )
			{
				pPlayer->AwardAchievement( ACHIEVEMENT_TF_HALLOWEEN_HELLTOWER_RARE_SPELL );
			}
		}

		// Save off what we cast for jar think
		m_iPreviouslyCastSpell = m_iSelectedSpellIndex;

		// Create one off spell effect in front of the player
		Vector origin = pPlayer->GetAbsOrigin();
		CPVSFilter filter( origin );

		//const spell_data_t *pSpellData = GetSpellData( m_iSelectedSpellIndex );
		if ( pSpellData && !FStrEq( pSpellData->m_pSpellUiName, "#TF_Spell_Stealth" ) )	// do NOT create for Stealth
		{
			if ( GetTeamNumber() == TF_TEAM_RED )
			{
				TE_TFParticleEffect( filter, 0.0, "spell_cast_wheel_red", origin + Vector( 0, 0, 100 ), vec3_angle, pPlayer, PATTACH_ABSORIGIN_FOLLOW );
			}
			else
			{
				TE_TFParticleEffect( filter, 0.0, "spell_cast_wheel_blue", origin + Vector( 0, 0, 100 ), vec3_angle, pPlayer, PATTACH_ABSORIGIN_FOLLOW );
			}
		}
		return true;
	}
	return false;
}

//-----------------------------------------------------------------------------
// Witch. The book is hidden and has no charges. Fire the chosen spell now.
//-----------------------------------------------------------------------------
void CTFSpellBook::PlayWitchCastEffects( CTFPlayer *pPlayer, const char *pszCastSound )
{
	if ( !pPlayer || !pPlayer->IsPlayerClass( TF_CLASS_WITCH ) )
		return;

	if ( pszCastSound && pszCastSound[0] )
		pPlayer->EmitSound( pszCastSound );

	// Same circle the Halloween book draws around the caster. Stealth used to skip it.
	Vector origin = pPlayer->GetAbsOrigin();
	CPVSFilter filter( origin );
	const char *pszEffect = ( pPlayer->GetTeamNumber() == TF_TEAM_RED ) ? "spell_cast_wheel_red" : "spell_cast_wheel_blue";
	TE_TFParticleEffect( filter, 0.0, pszEffect, origin + Vector( 0, 0, 100 ), vec3_angle, pPlayer, PATTACH_ABSORIGIN_FOLLOW );

	if ( pPlayer->LookupAttachment( "bip_hand_R" ) > 0 )
		DispatchParticleEffect( "spellbook_minor_fire", PATTACH_POINT_FOLLOW, pPlayer, "bip_hand_R" );
	else if ( pPlayer->LookupAttachment( "weapon_bone" ) > 0 )
		DispatchParticleEffect( "spellbook_minor_fire", PATTACH_POINT_FOLLOW, pPlayer, "weapon_bone" );

	// Body gesture. Same throw the spellbook used before the kit swap.
	// First person never draws the player; the arms are
	// PlayWitchThrowViewmodel, from the predicted cast.
	pPlayer->DoAnimationEvent( PLAYERANIMEVENT_CUSTOM_GESTURE, ACT_MP_THROW );
}

bool CTFSpellBook::CastSpellIndex( int iSpellIndex )
{
	if ( !GetSpellData( iSpellIndex ) )
		return false;

	CTFPlayer *pPlayer = GetTFPlayerOwner();
	if ( !pPlayer )
		return false;

	m_iSelectedSpellIndex = iSpellIndex;
	m_iPreviouslyCastSpell = iSpellIndex;

	if ( pPlayer->IsPlayerClass( TF_CLASS_WITCH ) && WitchTeleportSpawnBlocked( pPlayer ) )
	{
		const spell_data_t *pSpellData = GetSpellData( iSpellIndex );
		if ( pSpellData && pSpellData->m_pSpellEntityName && !Q_stricmp( pSpellData->m_pSpellEntityName, "tf_projectile_spelltransposeteleport" ) )
			return false;
	}

	PlayWitchCastEffects( pPlayer, NULL );
	TossJarThink();
	return true;
}

#endif

//-----------------------------------------------------------------------------
#ifdef GAME_DLL
// A timed attribute or gravity change. Recasting the same thing extends it.
// Removing one buff does not strip another that is still running.
class CWitchTimedBuff : public CBaseEntity
{
public:
	DECLARE_CLASS( CWitchTimedBuff, CBaseEntity );

	enum
	{
		KIND_ATTRIB = 0,
		KIND_GRAVITY = 1,
	};

	CWitchTimedBuff()
	{
		m_iKind = KIND_ATTRIB;
		m_flValue = 0.f;
		m_flExpire = 0.f;
		m_flSavedGravity = 0.f;
		m_iszAttrib = NULL_STRING;
		m_bSpawnCounter = false;
	}

	static CWitchTimedBuff *Find( CTFPlayer *pTarget, int iKind, const char *pszAttrib )
	{
		const char *pszWant = pszAttrib ? pszAttrib : "";
		CBaseEntity *pEnt = NULL;
		while ( ( pEnt = gEntList.FindEntityByClassname( pEnt, "tf_spell_timedbuff" ) ) != NULL )
		{
			CWitchTimedBuff *pBuff = static_cast< CWitchTimedBuff * >( pEnt );
			if ( pBuff->m_hTarget.Get() != pTarget || pBuff->m_iKind != iKind )
				continue;
			if ( pBuff->m_bSpawnCounter != pTarget->m_iSpawnCounter )
				continue;
			if ( iKind == KIND_ATTRIB && Q_stricmp( STRING( pBuff->m_iszAttrib ), pszWant ) != 0 )
				continue;
			return pBuff;
		}
		return NULL;
	}

	static void ApplyAttrib( CTFPlayer *pTarget, const char *pszAttrib, float flValue, float flDuration )
	{
		if ( !pTarget || !pszAttrib || flDuration <= 0.f )
			return;

		CWitchTimedBuff *pBuff = Find( pTarget, KIND_ATTRIB, pszAttrib );
		if ( !pBuff )
		{
			pBuff = static_cast< CWitchTimedBuff * >( CBaseEntity::Create( "tf_spell_timedbuff", pTarget->GetAbsOrigin(), vec3_angle, pTarget ) );
			if ( !pBuff )
				return;
			pBuff->m_hTarget = pTarget;
			pBuff->m_iKind = KIND_ATTRIB;
			pBuff->m_iszAttrib = AllocPooledString( pszAttrib );
			pBuff->m_flValue = flValue;
			pBuff->m_bSpawnCounter = pTarget->m_iSpawnCounter;
			pTarget->m_Shared.ApplyAttributeToPlayer( pszAttrib, flValue );
		}
		else if ( pBuff->m_flValue != flValue )
		{
			pBuff->m_flValue = flValue;
			pTarget->m_Shared.ApplyAttributeToPlayer( pszAttrib, flValue );
		}

		const float flExpire = gpGlobals->curtime + flDuration;
		if ( flExpire > pBuff->m_flExpire )
			pBuff->m_flExpire = flExpire;
	}

	static void ApplyGravity( CTFPlayer *pTarget, float flGravity, float flDuration )
	{
		if ( !pTarget || flDuration <= 0.f )
			return;

		CWitchTimedBuff *pBuff = Find( pTarget, KIND_GRAVITY, NULL );
		if ( !pBuff )
		{
			pBuff = static_cast< CWitchTimedBuff * >( CBaseEntity::Create( "tf_spell_timedbuff", pTarget->GetAbsOrigin(), vec3_angle, pTarget ) );
			if ( !pBuff )
				return;
			pBuff->m_hTarget = pTarget;
			pBuff->m_iKind = KIND_GRAVITY;
			pBuff->m_flSavedGravity = pTarget->GetGravity();
			pBuff->m_bSpawnCounter = pTarget->m_iSpawnCounter;
			pTarget->SetGravity( flGravity );
		}

		const float flExpire = gpGlobals->curtime + flDuration;
		if ( flExpire > pBuff->m_flExpire )
			pBuff->m_flExpire = flExpire;
	}

	void Spawn() OVERRIDE
	{
		BaseClass::Spawn();
		SetContextThink( &CWitchTimedBuff::BuffThink, gpGlobals->curtime + 0.05f, "BuffThink" );
	}

	void BuffThink()
	{
		CTFPlayer *pTarget = ToTFPlayer( m_hTarget.Get() );
		if ( !pTarget || !pTarget->IsAlive() || pTarget->m_iSpawnCounter != m_bSpawnCounter || gpGlobals->curtime >= m_flExpire )
		{
			UTIL_Remove( this );
			return;
		}
		SetContextThink( &CWitchTimedBuff::BuffThink, gpGlobals->curtime + 0.1f, "BuffThink" );
	}

	void UpdateOnRemove() OVERRIDE
	{
		CTFPlayer *pTarget = ToTFPlayer( m_hTarget.Get() );
		m_hTarget = NULL;
		if ( pTarget )
		{
			CBaseEntity *pEnt = NULL;
			bool bKeep = false;
			while ( ( pEnt = gEntList.FindEntityByClassname( pEnt, "tf_spell_timedbuff" ) ) != NULL )
			{
				CWitchTimedBuff *pOther = static_cast< CWitchTimedBuff * >( pEnt );
				if ( pOther == this || pOther->m_hTarget.Get() != pTarget || pOther->m_iKind != m_iKind )
					continue;
				if ( m_iKind == KIND_ATTRIB && Q_stricmp( STRING( pOther->m_iszAttrib ), STRING( m_iszAttrib ) ) != 0 )
					continue;
				if ( pOther->m_flExpire > gpGlobals->curtime )
				{
					bKeep = true;
					break;
				}
			}

			if ( !bKeep )
			{
				if ( m_iKind == KIND_GRAVITY )
					pTarget->SetGravity( m_flSavedGravity );
				else if ( m_iszAttrib != NULL_STRING )
					pTarget->m_Shared.RemoveAttributeFromPlayer( STRING( m_iszAttrib ) );
			}
		}
		BaseClass::UpdateOnRemove();
	}

private:
	EHANDLE m_hTarget;
	int m_iKind;
	string_t m_iszAttrib;
	float m_flValue;
	float m_flExpire;
	float m_flSavedGravity;
	bool m_bSpawnCounter;
};

LINK_ENTITY_TO_CLASS( tf_spell_timedbuff, CWitchTimedBuff );

enum
{
	SPELL_HIT_ALL = 0,
	SPELL_HIT_ALLIES,
	SPELL_HIT_ENEMIES,
};

typedef void ( *SpellPlayerFn )( CTFPlayer *pCaster, CTFPlayer *pTarget, float flDuration );

static void ForSpellPlayers( CTFPlayer *pCaster, const Vector &origin, float flRadius, int nTeamMode, float flDuration, SpellPlayerFn pfn )
{
	if ( !pCaster || !pfn || flRadius <= 0.f )
		return;

	CTraceFilterIgnorePlayers traceFilter( pCaster, COLLISION_GROUP_PROJECTILE );
	CBaseEntity *pList[MAX_PLAYERS_ARRAY_SAFE];
	const int n = UTIL_EntitiesInSphere( pList, ARRAYSIZE( pList ), origin, flRadius, FL_CLIENT | FL_FAKECLIENT );
	for ( int i = 0; i < n; ++i )
	{
		CTFPlayer *pTarget = ToTFPlayer( pList[i] );
		if ( !pTarget || !pTarget->IsAlive() )
			continue;
		if ( pTarget->m_Shared.InCond( TF_COND_PHASE ) || pTarget->m_Shared.InCond( TF_COND_PASSTIME_INTERCEPTION ) )
			continue;

		const bool bAlly = ( pTarget->GetTeamNumber() == pCaster->GetTeamNumber() );
		if ( nTeamMode == SPELL_HIT_ALLIES && !bAlly )
			continue;
		if ( nTeamMode == SPELL_HIT_ENEMIES && bAlly )
			continue;

		trace_t trace;
		UTIL_TraceLine( origin, pTarget->WorldSpaceCenter(), ( MASK_SHOT & ~( CONTENTS_HITBOX ) ), &traceFilter, &trace );
		if ( trace.DidHitWorld() )
			continue;

		pfn( pCaster, pTarget, flDuration );
	}
}

static void SpellApplyJump( CTFPlayer *pCaster, CTFPlayer *pTarget, float flDuration )
{
	(void)pCaster;
	CWitchTimedBuff::ApplyAttrib( pTarget, "major increased jump height", 3.f, flDuration );
	CWitchTimedBuff::ApplyAttrib( pTarget, "cancel falling damage", 1.f, flDuration );
}

static void SpellApplySpeed( CTFPlayer *pCaster, CTFPlayer *pTarget, float flDuration )
{
	(void)pCaster;
	CWitchTimedBuff::ApplyAttrib( pTarget, "major move speed bonus", 2.f, flDuration );
}

#ifdef GAME_DLL
static bool s_bDeckSpellCrit = false;
#endif

static void SpellApplyBleedBurn( CTFPlayer *pCaster, CTFPlayer *pTarget, float flDuration )
{
	if ( !pCaster || !pTarget || pTarget->m_Shared.IsInvulnerable() )
		return;

	const bool bCrit = s_bDeckSpellCrit || pCaster->m_Shared.IsDeckForceCrit();
	// MakeBleed asserts if the weapon is null. The gun she is holding is enough.
	CTFWeaponBase *pWeapon = pCaster->GetActiveTFWeapon();
	pTarget->m_Shared.Burn( pCaster, pWeapon, flDuration, bCrit );
	if ( pWeapon )
		pTarget->m_Shared.MakeBleed( pCaster, pWeapon, flDuration, TF_BLEEDING_DMG, false, TF_DMG_CUSTOM_BLEEDING, bCrit );
}

static void SpellApplyCritBoost( CTFPlayer *pCaster, CTFPlayer *pTarget, float flDuration )
{
	if ( !pTarget )
		return;
	pTarget->m_Shared.AddCond( TF_COND_CRITBOOSTED_PUMPKIN, flDuration, pCaster );
}

static void SpellApplyMiniCritBoost( CTFPlayer *pCaster, CTFPlayer *pTarget, float flDuration )
{
	if ( !pTarget )
		return;
	pTarget->m_Shared.AddCond( TF_COND_OFFENSEBUFF, flDuration, pCaster );
}

static void SpellApplyUber( CTFPlayer *pCaster, CTFPlayer *pTarget, float flDuration )
{
	if ( !pTarget )
		return;
	pTarget->m_Shared.AddCond( TF_COND_INVULNERABLE, flDuration, pCaster );
}

static void SpellPlaySelfCircle( CTFPlayer *pPlayer, const char *pszRed, const char *pszBlue )
{
	if ( !pPlayer )
		return;
	const Vector origin = pPlayer->GetAbsOrigin();
	CPVSFilter filter( origin );
	const char *pszEffect = ( pPlayer->GetTeamNumber() == TF_TEAM_RED ) ? pszRed : pszBlue;
	TE_TFParticleEffect( filter, 0.0, pszEffect, origin, vec3_angle, pPlayer, PATTACH_ABSORIGIN_FOLLOW );
}

static void SpellApplyStealthShare( CTFPlayer *pCaster, CTFPlayer *pTarget, float flDuration )
{
	if ( !pTarget || pTarget == pCaster )
		return;
	pTarget->TakeHealth( 40, DMG_GENERIC );
	pTarget->m_Shared.AddCond( TF_COND_STEALTHED_USER_BUFF, flDuration, pCaster );
}

static void SpellApplyAthleticShare( CTFPlayer *pCaster, CTFPlayer *pTarget, float flDuration )
{
	if ( !pTarget || pTarget == pCaster )
		return;
	pTarget->TakeHealth( 100, DMG_GENERIC );
	pTarget->m_Shared.AddCond( TF_COND_HALLOWEEN_TINY, flDuration, pCaster );
	pTarget->m_Shared.AddCond( TF_COND_HALLOWEEN_SPEED_BOOST, flDuration, pCaster );
}

static void DeckApplyLuckySelf( CTFPlayer *pPlayer, const spell_data_t *pSpell )
{
	if ( !pPlayer || !pSpell || !pSpell->m_pCastSpell )
		return;

	SpellPlayerFn pfn = NULL;
	float flDuration = 0.f;
	if ( pSpell->m_pCastSpell == &CTFSpellBook::CastSelfStealth )
	{
		pfn = SpellApplyStealthShare;
		flDuration = 8.f * GetWitchSpellDurationScale( pPlayer );
	}
	else if ( pSpell->m_pCastSpell == &CTFSpellBook::CastSelfSpeedBoost )
	{
		pfn = SpellApplyAthleticShare;
		flDuration = 20.f * GetWitchSpellDurationScale( pPlayer );
	}
	if ( !pfn )
		return;

	ForSpellPlayers( pPlayer, pPlayer->GetAbsOrigin(), 250.f, SPELL_HIT_ALLIES, flDuration, pfn );
	SpellPlaySelfCircle( pPlayer, "spell_overheal_red", "spell_overheal_blue" );
}
#endif

//-----------------------------------------------------------------------------
bool CTFSpellBook::CastUber( CTFPlayer *pPlayer )
{
#ifdef GAME_DLL
	if ( !pPlayer )
		return false;
	const float flDuration = 4.f * GetWitchSpellDurationScale( pPlayer );
	pPlayer->m_Shared.AddCond( TF_COND_INVULNERABLE, flDuration, pPlayer );
	SpellPlaySelfCircle( pPlayer, "spell_overheal_red", "spell_overheal_blue" );
#endif
	return true;
}

//-----------------------------------------------------------------------------
bool CTFSpellBook::CastSuperJump( CTFPlayer *pPlayer )
{
#ifdef GAME_DLL
	if ( !pPlayer )
		return false;
	const float flDuration = 10.f * GetWitchSpellDurationScale( pPlayer );
	ForSpellPlayers( pPlayer, pPlayer->GetAbsOrigin(), 250.f * DeckRadiusMul( pPlayer ), SPELL_HIT_ALLIES, flDuration, SpellApplyJump );
	SpellPlaySelfCircle( pPlayer, "spell_overheal_red", "spell_overheal_blue" );
#endif
	return true;
}

//-----------------------------------------------------------------------------
bool CTFSpellBook::CastCrits( CTFPlayer *pPlayer )
{
#ifdef GAME_DLL
	if ( !pPlayer )
		return false;

	const bool bCritBoosted = pPlayer->m_Shared.IsCritBoosted();
	const bool bMiniBoosted = pPlayer->m_Shared.InCond( TF_COND_OFFENSEBUFF )
		|| pPlayer->m_Shared.InCond( TF_COND_NOHEALINGDAMAGEBUFF )
		|| pPlayer->m_Shared.InCond( TF_COND_ENERGY_BUFF );
	bool bRandomCrit = false;
	if ( !bCritBoosted && !bMiniBoosted )
	{
		CTFWeaponBase *pWeapon = pPlayer->GetActiveTFWeapon();
		if ( pWeapon )
		{
			pWeapon->CalcIsAttackCritical();
			bRandomCrit = pWeapon->IsCurrentAttackACrit();
		}
	}

	const float flDuration = 5.f * GetWitchSpellDurationScale( pPlayer );
	const bool bFullCrits = bCritBoosted || bMiniBoosted || bRandomCrit;
	ForSpellPlayers( pPlayer, pPlayer->GetAbsOrigin(), 250.f * DeckRadiusMul( pPlayer ), SPELL_HIT_ALLIES, flDuration, bFullCrits ? SpellApplyCritBoost : SpellApplyMiniCritBoost );
	SpellPlaySelfCircle( pPlayer, "spell_overheal_red", "spell_overheal_blue" );
#endif
	return true;
}

//-----------------------------------------------------------------------------
bool CTFSpellBook::CastSuperSpeed( CTFPlayer *pPlayer )
{
#ifdef GAME_DLL
	if ( !pPlayer )
		return false;
	const float flDuration = 8.f * GetWitchSpellDurationScale( pPlayer );
	ForSpellPlayers( pPlayer, pPlayer->GetAbsOrigin(), 250.f * DeckRadiusMul( pPlayer ), SPELL_HIT_ALLIES, flDuration, SpellApplySpeed );
	SpellPlaySelfCircle( pPlayer, "spell_overheal_red", "spell_overheal_blue" );
#endif
	return true;
}

//-----------------------------------------------------------------------------
bool CTFSpellBook::CastBleedBurn( CTFPlayer *pPlayer )
{
#ifdef GAME_DLL
	if ( !pPlayer )
		return false;
	const float flDuration = 6.f * GetWitchSpellDurationScale( pPlayer );
	ForSpellPlayers( pPlayer, pPlayer->GetAbsOrigin(), 250.f, SPELL_HIT_ENEMIES, flDuration, SpellApplyBleedBurn );
	const Vector origin = pPlayer->GetAbsOrigin();
	CPVSFilter filter( origin );
	TE_TFParticleEffect( filter, 0.0, "heavy_ring_of_fire", origin, vec3_angle );
#endif
	return true;
}

#ifdef GAME_DLL
static bool WitchDeckCommit( CTFPlayer *pPlayer )
{
	if ( !pPlayer )
		return false;

	const int iCard = pPlayer->m_Shared.GetDeckCard();
	if ( iCard == DECK_NONE || iCard == DECK_LUCKY || iCard < 0 || iCard >= DECK_COUNT )
		return false;
	if ( pPlayer->m_Shared.GetDeckReady() > gpGlobals->curtime )
		return false;

	const bool bWasLucky = pPlayer->m_Shared.IsDeckLucky();
	const spell_data_t *pSpell = DeckResolvedSpell( pPlayer );
	const bool bWide = DeckSpellIsWideBuff( pSpell );
	const bool bSelf = DeckSpellIsPureSelf( pSpell );

	float flMul = 1.f;
	if ( bWasLucky && !bWide )
		flMul = 3.f;

	pPlayer->m_Shared.SetDeckScaleOverride( 0.f );
	const float flBase = GetWitchSpellDurationScale( pPlayer );
	pPlayer->m_Shared.SetDeckScaleOverride( flBase * flMul );
	pPlayer->m_Shared.SetDeckRadiusScale( ( bWasLucky && bWide ) ? 3.f : 0.f );
	pPlayer->m_Shared.SetDeckForceCrit( bWasLucky );

	bool bOk = true;
	if ( iCard == DECK_UBER )
	{
		const float flDuration = 4.f * GetWitchSpellDurationScale( pPlayer );
		ForSpellPlayers( pPlayer, pPlayer->GetAbsOrigin(), 250.f * DeckRadiusMul( pPlayer ), SPELL_HIT_ALLIES, flDuration, SpellApplyUber );
		SpellPlaySelfCircle( pPlayer, "spell_overheal_red", "spell_overheal_blue" );
		CTFSpellBook::PlayWitchCastEffects( pPlayer, "Halloween.MerasmusWheelUber" );
	}
	else if ( iCard == DECK_DANCE )
	{
		bOk = pPlayer->CastWitchSpellIndex( DeckSpellIndexForCard( DECK_DANCE ) );
		if ( bOk )
		{
			const float flDuration = 4.f * GetWitchSpellDurationScale( pPlayer );
			pPlayer->m_Shared.AddCond( TF_COND_HALLOWEEN_THRILLER, flDuration, pPlayer );
			pPlayer->Taunt();
		}
	}
	else
	{
		int iIndex = pPlayer->m_Shared.GetDeckRoll();
		if ( iCard != DECK_COMMON && iCard != DECK_RARE )
			iIndex = DeckSpellIndexForCard( iCard );
		bOk = pPlayer->CastWitchSpellIndex( iIndex );
	}

	if ( bOk && bWasLucky && bSelf )
		DeckApplyLuckySelf( pPlayer, pSpell );

	pPlayer->m_Shared.SetDeckScaleOverride( 0.f );
	pPlayer->m_Shared.SetDeckRadiusScale( 0.f );
	pPlayer->m_Shared.SetDeckForceCrit( false );

	if ( !bOk )
		return false;

	const int nCharges = pPlayer->m_Shared.GetDeckCharges();
	if ( nCharges > 1 )
	{
		pPlayer->m_Shared.SetDeckCharges( nCharges - 1 );
		return true;
	}

	pPlayer->m_Shared.SetDeckLucky( false );
	pPlayer->m_Shared.SetDeckCharges( 0 );
	pPlayer->m_Shared.SetDeckCard( DECK_NONE );
	pPlayer->m_Shared.SetDeckReady( gpGlobals->curtime + s_flDeckCooldown[iCard] * ( bWasLucky ? 0.5f : 1.f ) );
	return true;
}
#endif

//-----------------------------------------------------------------------------
bool CTFSpellBook::CastSelfHeal( CTFPlayer *pPlayer )
{
#ifdef GAME_DLL
	Vector origin = pPlayer->GetAbsOrigin();
	CPVSFilter filter( origin );
	const char* pszEffectName = pPlayer->GetTeamNumber() == TF_TEAM_RED ? "spell_overheal_red" : "spell_overheal_blue";
	TE_TFParticleEffect( filter, 0.0, pszEffectName, origin, vec3_angle, pPlayer, PATTACH_ABSORIGIN_FOLLOW );
	
	//pPlayer->EmitSound( "BaseExplosionEffect.Sound" );

	// Collect players and cause knockback to enemies
	// Treat this trace exactly like radius damage
	CTraceFilterIgnorePlayers traceFilter( pPlayer, COLLISION_GROUP_PROJECTILE );

	// Splash pee on everyone nearby.
	CBaseEntity *pListOfEntities[MAX_PLAYERS_ARRAY_SAFE];
	int iEntities = UTIL_EntitiesInSphere( pListOfEntities, ARRAYSIZE( pListOfEntities ), origin, 250.0f * DeckRadiusMul( pPlayer ), FL_CLIENT | FL_FAKECLIENT | FL_NPC );
	for ( int i = 0; i < iEntities; ++i )
	{
		CBaseCombatCharacter *pBaseTarget = NULL;
		CTFPlayer *pTarget = ToTFPlayer( pListOfEntities[i] );
		if ( !pTarget )
		{
			pBaseTarget = dynamic_cast<CBaseCombatCharacter*>( pListOfEntities[i] );
		}
		else
		{
			pBaseTarget = pTarget;
		}

		if ( !pBaseTarget || !pTarget || !pTarget->IsAlive() )
			continue;

		// Do a quick trace to see if there's any geometry in the way.
		trace_t trace;
		UTIL_TraceLine( origin, pBaseTarget->GetAbsOrigin(), ( MASK_SHOT & ~( CONTENTS_HITBOX ) ), &traceFilter, &trace );
		if ( trace.DidHitWorld() )
			continue;

		Vector vecDir = pBaseTarget->WorldSpaceCenter() - origin;
		VectorNormalize( vecDir );

		// help allies
		if ( pBaseTarget->GetTeamNumber() == pPlayer->GetTeamNumber() )
		{
			pBaseTarget->TakeHealth( 50, DMG_GENERIC );
			
			if ( pTarget )
			{
				const float flScale = GetWitchSpellDurationScale( pPlayer );
				pTarget->m_Shared.AddCond( TF_COND_INVULNERABLE_USER_BUFF, 1.f * flScale, pPlayer );
				pTarget->m_Shared.AddCond( TF_COND_HALLOWEEN_QUICK_HEAL, 3.f * flScale, pPlayer );
			}
		}
		else // knockback enemies
		{
			if ( pTarget )
			{
				pTarget->ApplyGenericPushbackImpulse( vecDir * 300.0f, pPlayer );
			}
			else
			{
				pBaseTarget->ApplyAbsVelocityImpulse( vecDir * 300.0f );
			}
		}
	}

#endif
	return true;
}
//-----------------------------------------------------------------------------
bool CTFSpellBook::CastRocketJump( CTFPlayer *pPlayer )
{
#ifdef GAME_DLL
	const float flBlastRadius = 100.f;

	// Set z to zero then add impulse
	// make this proper jumping later
	Vector vel = pPlayer->GetAbsVelocity();
	if ( vel.z < 0 )
	{
		vel.z = 0;
	}
	pPlayer->SetAbsVelocity( vel );

	Vector vForward( 0, 0, 800 );
	pPlayer->ApplyAbsVelocityImpulse( vForward );
	// Same 75% fall resistance as leaving a jump pad, including that landing.
	pPlayer->SetJumpPadFallResist( true );
		
	const Vector& origin = pPlayer->GetAbsOrigin();
	CPVSFilter filter( origin );
	TE_TFParticleEffect( filter, 0.0, "bombinomicon_burningdebris", origin, vec3_angle );
	TE_TFParticleEffect( filter, 0.0, "heavy_ring_of_fire", origin, vec3_angle );
	DispatchParticleEffect( "rocketjump_smoke", PATTACH_POINT_FOLLOW, pPlayer, "foot_L" );
	DispatchParticleEffect( "rocketjump_smoke", PATTACH_POINT_FOLLOW, pPlayer, "foot_R" );

	// Give a little health to compensate for fall damage
	pPlayer->TakeHealth( 25, DMG_GENERIC );

	// Collect players and cause knockback to enemies
	// Treat this trace exactly like radius damage
	CTraceFilterIgnorePlayers traceFilter( pPlayer, COLLISION_GROUP_PROJECTILE );

	// Splash pee on everyone nearby.
	CBaseEntity *pListOfEntities[MAX_PLAYERS_ARRAY_SAFE];
	int iEntities = UTIL_EntitiesInSphere( pListOfEntities, ARRAYSIZE( pListOfEntities ), origin, flBlastRadius, FL_CLIENT | FL_FAKECLIENT | FL_NPC );
	for ( int i = 0; i < iEntities; ++i )
	{
		CBaseCombatCharacter *pBaseTarget = NULL;
		CTFPlayer *pTarget = ToTFPlayer( pListOfEntities[i] );
		if ( !pTarget )
		{
			pBaseTarget = dynamic_cast<CBaseCombatCharacter*>( pListOfEntities[i] );
		}
		else
		{
			pBaseTarget = pTarget;
		}

		if ( !pBaseTarget || !pTarget || !pTarget->IsAlive() || pBaseTarget->GetTeamNumber() == pPlayer->GetTeamNumber() )
			continue;

		// Do a quick trace to see if there's any geometry in the way.
		trace_t trace;
		UTIL_TraceLine( origin, pBaseTarget->GetAbsOrigin(), ( MASK_SHOT & ~( CONTENTS_HITBOX ) ), &traceFilter, &trace );
		if ( trace.DidHitWorld() )
			continue;

		Vector vecDir = pBaseTarget->WorldSpaceCenter() - origin;
		VectorNormalize( vecDir );

		pBaseTarget->RemoveFlag( FL_ONGROUND );
		
		if ( pTarget )
		{
			pTarget->ApplyGenericPushbackImpulse( vecDir * 800.0f, pPlayer );
		}
		else
		{
			pBaseTarget->ApplyAbsVelocityImpulse( vecDir * 800.0f );
		}
	}

	CTakeDamageInfo info;
	info.SetAttacker( pPlayer );
	info.SetInflictor( pPlayer ); 
	info.SetDamage( 20.f );
	info.SetDamageCustom( TF_DMG_CUSTOM_SPELL_BLASTJUMP );
	info.SetDamagePosition( origin );
	info.SetDamageType( DMG_BLAST );

	CTFRadiusDamageInfo radiusinfo( &info, origin, flBlastRadius, pPlayer );
	TFGameRules()->RadiusDamage( radiusinfo );

#endif
	return true;
}

//-----------------------------------------------------------------------------
bool CTFSpellBook::CastSelfSpeedBoost( CTFPlayer *pPlayer )
{
#ifdef GAME_DLL
	// Give a little health
	pPlayer->TakeHealth( 100, DMG_GENERIC );

	const float flDuration = 20.f * GetWitchSpellDurationScale( pPlayer );
	pPlayer->m_Shared.AddCond( TF_COND_HALLOWEEN_TINY, flDuration, pPlayer );
	pPlayer->m_Shared.AddCond( TF_COND_HALLOWEEN_SPEED_BOOST, flDuration, pPlayer );
#endif
	return true;
}

//-----------------------------------------------------------------------------
bool CTFSpellBook::CastSelfStealth( CTFPlayer *pPlayer )
{
#ifdef GAME_DLL
	// Grant a small amount of health
	pPlayer->TakeHealth( 40, DMG_GENERIC );
	const float flDuration = 8.f * GetWitchSpellDurationScale( pPlayer );
	pPlayer->m_Shared.AddCond( TF_COND_STEALTHED_USER_BUFF, flDuration, pPlayer );
#endif
	return true;
}

//********************************************************************************************************************************
//-----------------------------------------------------------------------------
// Kart Self Spells
//-----------------------------------------------------------------------------
bool CTFSpellBook::CastKartRocketJump( CTFPlayer *pPlayer )
{
#ifdef GAME_DLL
	const float flBlastRadius = 250.f;

	// Set z to zero then add impulse
	// make this proper jumping later
	Vector vel = pPlayer->GetAbsVelocity();
	if ( vel.z < 0 )
	{
		vel.z = 0;
	}
	pPlayer->SetAbsVelocity( vel );

	Vector vForward( 0, 0, 1200 );
	pPlayer->ApplyAbsVelocityImpulse( vForward );

	const Vector& origin = pPlayer->GetAbsOrigin();
	CPVSFilter filter( origin );
	TE_TFParticleEffect( filter, 0.0, "bombinomicon_burningdebris", origin, vec3_angle );
	TE_TFParticleEffect( filter, 0.0, "heavy_ring_of_fire", origin, vec3_angle );
	DispatchParticleEffect( "rocketjump_smoke", PATTACH_POINT_FOLLOW, pPlayer, "foot_L" );
	DispatchParticleEffect( "rocketjump_smoke", PATTACH_POINT_FOLLOW, pPlayer, "foot_R" );

	// Give a little health to compensate for fall damage
	//pPlayer->TakeHealth( 25, DMG_GENERIC );
	pPlayer->RemoveFlag( FL_ONGROUND );
	pPlayer->m_Shared.AddCond( TF_COND_PARACHUTE_ACTIVE );

	// Collect players and cause knockback to enemies
	// Treat this trace exactly like radius damage
	CTraceFilterIgnorePlayers traceFilter( pPlayer, COLLISION_GROUP_PROJECTILE );

	// Trace entity radius
	CBaseEntity *pListOfEntities[MAX_PLAYERS_ARRAY_SAFE];
	int iEntities = UTIL_EntitiesInSphere( pListOfEntities, ARRAYSIZE( pListOfEntities ), origin, flBlastRadius, FL_CLIENT | FL_FAKECLIENT | FL_NPC );
	for ( int i = 0; i < iEntities; ++i )
	{
		CTFPlayer *pTarget = ToTFPlayer( pListOfEntities[i] );
		
		if ( !pTarget || !pTarget->IsAlive() || pTarget->GetTeamNumber() == pPlayer->GetTeamNumber() )
			continue;

		// Do a quick trace to see if there's any geometry in the way.
		trace_t trace;
		UTIL_TraceLine( origin, pTarget->GetAbsOrigin(), ( MASK_SHOT & ~( CONTENTS_HITBOX ) ), &traceFilter, &trace );
		if ( trace.DidHitWorld() )
			continue;

		Vector vecDir = pTarget->WorldSpaceCenter() - origin;
		vecDir.NormalizeInPlace();
		vecDir.z += 0.5f;
		pTarget->AddHalloweenKartPushEvent( pPlayer, pPlayer->GetEntityForLoadoutSlot( LOADOUT_POSITION_ACTION ), pPlayer->GetEntityForLoadoutSlot( LOADOUT_POSITION_ACTION ), vecDir * tf_halloween_kart_normal_speed.GetFloat(), 30.0f );
	}
#endif
	return true;
}

bool CTFSpellBook::CastKartUber( CTFPlayer *pPlayer )
{
#ifdef GAME_DLL
	Vector origin = pPlayer->GetAbsOrigin();
	CPVSFilter filter( origin );
	const char* pszEffectName = pPlayer->GetTeamNumber() == TF_TEAM_RED ? "spell_overheal_red" : "spell_overheal_blue";
	TE_TFParticleEffect( filter, 0.0, pszEffectName, origin, vec3_angle, pPlayer, PATTACH_ABSORIGIN_FOLLOW );

	//pPlayer->EmitSound( "BaseExplosionEffect.Sound" );

	// Collect players and cause knockback to enemies
	// Treat this trace exactly like radius damage
	CTraceFilterIgnorePlayers traceFilter( pPlayer, COLLISION_GROUP_PROJECTILE );

	pPlayer->m_Shared.AddCond( TF_COND_INVULNERABLE_USER_BUFF, 7, pPlayer );
	pPlayer->AddKartDamage( -50 ); //Heal
#endif
	return true;
}


bool CTFSpellBook::CastKartBombHead( CTFPlayer *pPlayer )
{
#ifdef GAME_DLL
	pPlayer->m_Shared.AddCond( TF_COND_HALLOWEEN_BOMB_HEAD, 10, pPlayer );
#endif
	return true;
}

//************************************************************************************************************************
// Spell Projectiles
//************************************************************************************************************************
class CTFProjectile_SpellFireball : public CTFProjectile_Rocket
{
public:
	DECLARE_CLASS( CTFProjectile_SpellFireball, CTFProjectile_Rocket );
	DECLARE_NETWORKCLASS();

	virtual int			GetWeaponID( void ) const			{ return TF_WEAPON_SPELLBOOK_PROJECTILE; }
	virtual float		GetDamageRadius() const				{ return 200.0f; }
	virtual int			GetCustomDamageType() const OVERRIDE	{ return m_bIsMeteor ? TF_DMG_CUSTOM_SPELL_METEOR : TF_DMG_CUSTOM_SPELL_FIREBALL; }

	void				SetMeteor( bool bIsMeteor ) { m_bIsMeteor = bIsMeteor; }

	CTFProjectile_SpellFireball()
	{
		m_bIsMeteor = false;
#ifdef GAME_DLL
		m_pszExplodeParticleName = "bombinomicon_burningdebris";
		m_flStoredScale = 0.f;
#endif // GAME_DLL
	}
	
#ifdef GAME_DLL
	virtual void Spawn() OVERRIDE
	{
		m_flStoredScale = 0.f;
		if ( CTFPlayer *pOwner = ToTFPlayer( GetOwnerEntity() ) )
			m_flStoredScale = pOwner->m_Shared.GetDeckScaleOverride();
		SetModelScale( GetFireballScale() );
		BaseClass::Spawn();
	}
	virtual int UpdateTransmitState() OVERRIDE { return SetTransmitState( FL_EDICT_PVSCHECK ); }

	virtual void RocketTouch( CBaseEntity *pOther ) OVERRIDE
	{
		Assert( pOther );
		if ( !pOther || !pOther->IsSolid() || pOther->IsSolidFlagSet( FSOLID_VOLUME_CONTENTS ) || pOther->IsFuncLOD() )
			return;

		if ( pOther->GetParent() == GetOwnerEntity() )
			return;

		// Handle hitting skybox (disappear).
		const trace_t *pTrace = &CBaseEntity::GetTouchTrace();

		if( pTrace->surface.flags & SURF_SKY )
		{
			UTIL_Remove( this );
			return;
		}

		// pass through ladders
		if( pTrace->surface.flags & CONTENTS_LADDER )
			return;

		if ( !ShouldTouchNonWorldSolid( pOther, pTrace ) )
			return;

		Explode( pTrace );

		UTIL_Remove( this );
	}

	virtual void Explode( const trace_t *pTrace )
	{
		SetModelName( NULL_STRING );//invisible
		AddSolidFlags( FSOLID_NOT_SOLID );

		m_takedamage = DAMAGE_NO;

		// Pull out of the wall a bit.
		if ( pTrace->fraction != 1.0 )
		{
			SetAbsOrigin( pTrace->endpos + ( pTrace->plane.normal * 1.0f ) );
		}

		CTFPlayer *pThrower = ToTFPlayer( GetOwnerEntity() );
		if ( pThrower )
		{
			const Vector &vecOrigin = GetAbsOrigin();

			// Any effects from the initial explosion
			if ( InitialExplodeEffects( pThrower, pTrace ) )
			{
				// Particle
				if ( GetExplodeEffectParticle() )
				{	
					CPVSFilter filter( vecOrigin );
					TE_TFParticleEffect( filter, 0.0, GetExplodeEffectParticle(), vecOrigin, vec3_angle );
				}

				// Sounds
				if ( GetExplodeEffectSound() )
				{
					EmitSound( GetExplodeEffectSound() );
				}

				// Treat this trace exactly like radius damage
				CTraceFilterIgnorePlayers traceFilter( pThrower, COLLISION_GROUP_PROJECTILE );

				// Splash pee on everyone nearby.
				CBaseEntity *pListOfEntities[MAX_PLAYERS_ARRAY_SAFE];
				int iEntities = UTIL_EntitiesInSphere( pListOfEntities, ARRAYSIZE( pListOfEntities ), vecOrigin, GetDamageRadius(), FL_CLIENT | FL_FAKECLIENT | FL_NPC );
				for ( int i = 0; i < iEntities; ++i )
				{
					CBaseCombatCharacter *pBasePlayer = NULL;
					CTFPlayer *pPlayer = ToTFPlayer( pListOfEntities[i] );
					if ( !pPlayer )
					{
						pBasePlayer = dynamic_cast<CBaseCombatCharacter*>( pListOfEntities[i] );
					}
					else
					{
						pBasePlayer = pPlayer;
					}

					if ( !pBasePlayer || !pPlayer || !pPlayer->IsAlive() )
						continue;

					// Do a quick trace to see if there's any geometry in the way.
					trace_t trace;
					UTIL_TraceLine( vecOrigin, pPlayer->WorldSpaceCenter(), ( MASK_SHOT & ~( CONTENTS_HITBOX ) ), &traceFilter, &trace );
					//debugoverlay->AddLineOverlay( vecOrigin, pPlayer->WorldSpaceCenter(), 255, 0, 0, false, 10 );
					if ( trace.DidHitWorld() )
						continue;

					// Effects on the individual players
					ExplodeEffectOnTarget( pThrower, pPlayer, pBasePlayer );
				}

				if ( TFGameRules() )
				{
					TFGameRules()->HaveAllPlayersSpeakConceptIfAllowed( MP_CONCEPT_PLAYER_SPELL_FIREBALL, ( pThrower->GetTeamNumber() == TF_TEAM_RED ) ? TF_TEAM_BLUE : TF_TEAM_RED );
				}

				CTakeDamageInfo info;
				info.SetAttacker( pThrower );
				info.SetInflictor( this ); 
				info.SetWeapon( GetLauncher() );
				info.SetDamage( 10.f );
				info.SetDamageCustom( GetCustomDamageType() );
				info.SetDamagePosition( vecOrigin );
				// Meteor keeps a flat blast. Fireball uses the rocket splash
				// curve: half damage at the edge, then the rocket distance mod.
				int iBlastType = DMG_BLAST;
				if ( !m_bIsMeteor )
					iBlastType |= DMG_HALF_FALLOFF | DMG_USEDISTANCEMOD;
				info.SetDamageType( iBlastType );

				CTFRadiusDamageInfo radiusinfo( &info, vecOrigin, GetDamageRadius(), NULL );
				TFGameRules()->RadiusDamage( radiusinfo );
			}
			else
			{
				pThrower->EmitSound( "Player.DenyWeaponSelection" );
			}
		}

		// Grenade remove
		//SetContextThink( &CBaseGrenade::SUB_Remove, gpGlobals->curtime, "RemoveThink" );

		// Remove the rocket.
		UTIL_Remove( this );
		
		SetTouch( NULL );
		AddEffects( EF_NODRAW );
		SetAbsVelocity( vec3_origin );
	}	

	virtual const char *GetProjectileModelName( void ) { return ""; } // We dont have a model by default, and that's OK
	
	virtual bool		InitialExplodeEffects( CTFPlayer *pThrower, const trace_t *pTrace ) { return true; }
	virtual void		ExplodeEffectOnTarget( CTFPlayer *pThrower, CTFPlayer *pTarget, CBaseCombatCharacter *pBaseTarget )
	{
		// Teammates are skipped. She is not: splash hurts the caster.
		if ( pBaseTarget != pThrower && pBaseTarget->GetTeamNumber() == GetTeamNumber() )
			return;

		if ( pTarget )
		{
			if ( pTarget->m_Shared.IsInvulnerable() )
				return;

			if ( pTarget->m_Shared.InCond( TF_COND_PHASE ) || pTarget->m_Shared.InCond( TF_COND_PASSTIME_INTERCEPTION ) )
				return;

			pTarget->m_Shared.SelfBurn( 5.0f, IsCritical() );
		}

		const trace_t *pTrace = &CBaseEntity::GetTouchTrace();
		trace_t *pNewTrace = const_cast<trace_t*>( pTrace );

		CBaseEntity *pInflictor = GetLauncher();
		CTakeDamageInfo info;
		info.SetAttacker( pThrower );
		info.SetInflictor( this ); 
		info.SetWeapon( pInflictor );
		float flDamage = 100.f;
		int iDmgType = DMG_BURN;
		// Same two steps as a rocket: splash falls to half at the edge, and
		// OnTakeDamage applies the rocket distance modifier (512 units is
		// full damage, close is +25%, far is -50%). Direct impact skips splash.
		if ( !m_bIsMeteor )
		{
			iDmgType |= DMG_USEDISTANCEMOD;
			const bool bDirect = ( pTrace->m_pEnt == pBaseTarget );
			if ( !bDirect )
			{
				const float flToCenter = ( pBaseTarget->WorldSpaceCenter() - GetAbsOrigin() ).Length();
				const float flToOrigin = ( pBaseTarget->GetAbsOrigin() - GetAbsOrigin() ).Length();
				const float flDist = MIN( flToCenter, flToOrigin );
				flDamage = RemapValClamped( flDist, 0.f, GetDamageRadius(), flDamage, flDamage * 0.5f );
			}
		}
		info.SetDamage( flDamage );
		info.SetDamageCustom( GetCustomDamageType() );
		info.SetDamagePosition( GetAbsOrigin() );
		info.SetDamageType( iDmgType );

		// Hurt 'em.
		Vector dir;
		AngleVectors( GetAbsAngles(), &dir );
		pBaseTarget->DispatchTraceAttack( info, dir, pNewTrace );
		ApplyMultiDamage();


		Vector vecDir = pBaseTarget->WorldSpaceCenter() - GetAbsOrigin();
		VectorNormalize( vecDir );
		vecDir.z = 0.1f;

		if ( pTarget )
		{
			pTarget->ApplyGenericPushbackImpulse( vecDir * 5, pThrower );
		}
	}

	virtual const char *GetExplodeEffectParticle() const	{ return m_pszExplodeParticleName; }
	void SetExplodeParticleName( const char *pszName )		{ m_pszExplodeParticleName = pszName; }
	virtual const char *GetExplodeEffectSound()	const		{ return "Halloween.spell_fireball_impact"; }
#endif

#ifdef CLIENT_DLL
	virtual const char *GetTrailParticleName( void )
	{ 
		return GetTeamNumber() == TF_TEAM_BLUE ? "spell_fireball_small_blue" : "spell_fireball_small_red";
	}
#endif

protected:
	virtual float GetFireballScale() const { return 0.01f; }

private:
	bool m_bIsMeteor;

#ifdef GAME_DLL
	const char *m_pszExplodeParticleName;
	float m_flStoredScale;
#endif // GAME_DLL
};

// Fireball
IMPLEMENT_NETWORKCLASS_ALIASED( TFProjectile_SpellFireball, DT_TFProjectile_SpellFireball )
	BEGIN_NETWORK_TABLE( CTFProjectile_SpellFireball, DT_TFProjectile_SpellFireball )
	END_NETWORK_TABLE()

LINK_ENTITY_TO_CLASS( tf_projectile_spellfireball, CTFProjectile_SpellFireball );
PRECACHE_WEAPON_REGISTER( tf_projectile_spellfireball);


// *************************************************************************************************************************
class CTFProjectile_SpellBats : public CTFProjectile_Jar
{
public:
	DECLARE_CLASS( CTFProjectile_SpellBats, CTFProjectile_Jar );
	DECLARE_NETWORKCLASS();

	virtual int			GetWeaponID( void ) const			{ return TF_WEAPON_SPELLBOOK_PROJECTILE; }
	virtual float		GetDamageRadius() const				{ return 250.0f; }
	virtual float		GetModelScale() const				{ return 0.01f; }
	virtual int			GetCustomDamageType() const OVERRIDE	{ return TF_DMG_CUSTOM_SPELL_BATS; }

#ifdef GAME_DLL
	float m_flStoredScale;
	float m_flStoredRadius;

	void CaptureDeckScale( void )
	{
		m_flStoredScale = 0.f;
		m_flStoredRadius = 1.f;
		CTFPlayer *pOwner = ToTFPlayer( GetOwnerEntity() );
		if ( pOwner )
		{
			m_flStoredScale = pOwner->m_Shared.GetDeckScaleOverride();
			const float flRadius = pOwner->m_Shared.GetDeckRadiusScale();
			if ( flRadius > 1.f )
				m_flStoredRadius = flRadius;
		}
	}

	virtual void Spawn( void )
	{
		CaptureDeckScale();
		SetModelScale( GetModelScale() );
		BaseClass::Spawn();
	}

	//-----------------------------------------------------------------------------
	// Lightning Ball / Base
	//-----------------------------------------------------------------------------
	virtual void Explode( trace_t *pTrace, int bitsDamageType ) OVERRIDE
	{
		SetModelName( NULL_STRING );//invisible
		AddSolidFlags( FSOLID_NOT_SOLID );

		m_takedamage = DAMAGE_NO;

		// Pull out of the wall a bit.
		if ( pTrace->fraction != 1.0 )
		{
			SetAbsOrigin( pTrace->endpos + ( pTrace->plane.normal * 1.0f ) );
		}

		CTFPlayer *pThrower = ToTFPlayer( GetThrower() );

		if ( pThrower )
		{
			const Vector& vecOrigin = GetAbsOrigin();

			// Any effects from the initial explosion
			if ( InitialExplodeEffects( pThrower, pTrace ) )
			{
				// Particle
				if ( GetExplodeEffectParticle() )
				{	
					CPVSFilter filter( vecOrigin );
					TE_TFParticleEffect( filter, 0.0, GetExplodeEffectParticle(), vecOrigin, vec3_angle );
				}

				// Sounds
				if ( GetExplodeEffectSound() )
				{
					EmitSound( GetExplodeEffectSound() );
				}

				// Treat this trace exactly like radius damage
				CTraceFilterIgnorePlayers traceFilter( pThrower, COLLISION_GROUP_PROJECTILE );

				// Splash pee on everyone nearby.
				CBaseEntity *pListOfEntities[MAX_PLAYERS_ARRAY_SAFE];
				int iEntities = UTIL_EntitiesInSphere( pListOfEntities, ARRAYSIZE( pListOfEntities ), vecOrigin, GetDamageRadius(), FL_CLIENT | FL_FAKECLIENT | FL_NPC );
				for ( int i = 0; i < iEntities; ++i )
				{
					CBaseCombatCharacter *pBasePlayer = NULL;
					CTFPlayer *pPlayer = ToTFPlayer( pListOfEntities[i] );
					if ( !pPlayer )
					{
						pBasePlayer = dynamic_cast<CBaseCombatCharacter*>( pListOfEntities[i] );
					}
					else
					{
						pBasePlayer = pPlayer;
					}

					if ( !pBasePlayer || !pBasePlayer->IsAlive() )
						continue;

					// Do a quick trace to see if there's any geometry in the way.
					trace_t trace;
					UTIL_TraceLine( GetAbsOrigin(), pBasePlayer->GetAbsOrigin(), ( MASK_SHOT & ~( CONTENTS_HITBOX ) ), &traceFilter, &trace );
					if ( trace.DidHitWorld() )
						continue;

					// Effects on the individual players
					ExplodeEffectOnTarget( pThrower, pPlayer, pBasePlayer );
				}

				if ( TFGameRules() )
				{
					TFGameRules()->HaveAllPlayersSpeakConceptIfAllowed( MP_CONCEPT_PLAYER_SPELL_MERASMUS_ZAP, ( pThrower->GetTeamNumber() == TF_TEAM_RED ) ? TF_TEAM_BLUE : TF_TEAM_RED );
				}

				ApplyBlastDamage( pThrower, vecOrigin );
			}
			else
			{
				pThrower->EmitSound( "Player.DenyWeaponSelection" );
			}
		}

		SetContextThink( &CBaseGrenade::SUB_Remove, gpGlobals->curtime, "RemoveThink" );
		SetTouch( NULL );

		AddEffects( EF_NODRAW );
		SetAbsVelocity( vec3_origin );
	}

	virtual void ApplyBlastDamage( CTFPlayer *pThrower, Vector vecOrigin )
	{
		CTakeDamageInfo info;
		info.SetAttacker( pThrower );
		info.SetInflictor( this ); 
		info.SetWeapon( GetLauncher() );
		info.SetDamage( 10.f );
		info.SetDamageCustom( GetCustomDamageType() );
		info.SetDamagePosition( vecOrigin );
		info.SetDamageType( DMG_BLAST );

		CTFRadiusDamageInfo radiusinfo( &info, vecOrigin, GetDamageRadius(), NULL );
		TFGameRules()->RadiusDamage( radiusinfo );
	}

	virtual bool InitialExplodeEffects( CTFPlayer *pThrower, const trace_t *pTrace )
	{
		// Added Particle
		Vector vecOrigin = GetAbsOrigin();
		// Particle
		CPVSFilter filter( vecOrigin );
		TE_TFExplosion( filter, 0.0f, vecOrigin, pTrace->plane.normal, TF_WEAPON_GRENADE_PIPEBOMB, kInvalidEHandleExplosion, -1, SPECIAL1, INVALID_STRING_INDEX );

		return true;
	}

	virtual void ExplodeEffectOnTarget( CTFPlayer *pThrower, CTFPlayer *pTarget, CBaseCombatCharacter *pBaseTarget )
	{
		// Teammates are skipped. She is not: splash hurts the caster.
		if ( pBaseTarget != pThrower && pBaseTarget->GetTeamNumber() == GetTeamNumber() )
			return;

		if ( pTarget )
		{
			if ( pTarget->m_Shared.IsInvulnerable() )
				return;

			if ( pTarget->m_Shared.InCond( TF_COND_PHASE ) || pTarget->m_Shared.InCond( TF_COND_PASSTIME_INTERCEPTION ) )
				return;

			// Stun the target
			pTarget->m_Shared.StunPlayer( 0.5, 0.5, TF_STUN_MOVEMENT, pThrower );
		}

		Vector vecDir = pBaseTarget->WorldSpaceCenter() - GetAbsOrigin();
		VectorNormalize( vecDir );

		if ( pTarget )
		{
			pTarget->ApplyGenericPushbackImpulse( vecDir * 200.0f + Vector(0, 0, 800 ), pThrower );
			const char* pszEffectName = GetTeamNumber() == TF_TEAM_RED ? "spell_batball_red" : "spell_batball_blue";
			DispatchParticleEffect( pszEffectName, PATTACH_ABSORIGIN_FOLLOW, pTarget );

			CTFSpellBook *pSpellBook = dynamic_cast< CTFSpellBook* >( pThrower->GetEntityForLoadoutSlot( LOADOUT_POSITION_ACTION ) );
			CTFWeaponBase *pBleedWeapon = pSpellBook;
			// The Witch has no action-slot spellbook, so the swarm never bled. Use the gun she is holding.
			if ( !pBleedWeapon && pThrower->IsPlayerClass( TF_CLASS_WITCH ) )
				pBleedWeapon = pThrower->GetActiveTFWeapon();
			if ( pBleedWeapon )
			{
				pTarget->m_Shared.MakeBleed( pThrower, pBleedWeapon, 3.0f * SpellDurationScale( pThrower, m_flStoredScale ), TF_BLEEDING_DMG, false, TF_DMG_CUSTOM_BLEEDING, IsCritical() );
			}
		}
		else
		{
			pBaseTarget->ApplyAbsVelocityImpulse( vecDir * 1000.0f );
		}

		const trace_t *pTrace = &CBaseEntity::GetTouchTrace();
		trace_t *pNewTrace = const_cast<trace_t*>( pTrace );

		CBaseEntity *pInflictor = GetLauncher();
		CTakeDamageInfo info;
		info.SetAttacker( pThrower );
		info.SetInflictor( this ); 
		info.SetWeapon( pInflictor );
		info.SetDamage( 40 );
		info.SetDamageCustom( GetCustomDamageType() );
		info.SetDamagePosition( GetAbsOrigin() );
		info.SetDamageType( DMG_BURN );

		// Hurt 'em.
		Vector dir;
		AngleVectors( GetAbsAngles(), &dir );
		pBaseTarget->DispatchTraceAttack( info, dir, pNewTrace );
		ApplyMultiDamage();
	}

	virtual const char *GetExplodeEffectParticle() const	{ return GetTeamNumber() == TF_TEAM_RED ? "spell_batball_impact_red" : "spell_batball_impact_blue"; }
	virtual const char *GetExplodeEffectSound()	const		{ return "Halloween.spell_bat_impact"; }
#endif

#ifdef CLIENT_DLL
	virtual const char*	GetTrailParticleName( void ) { return GetTeamNumber() == TF_TEAM_RED ? "spell_batball_throw_red" : "spell_batball_throw_blue"; }
#endif
};

IMPLEMENT_NETWORKCLASS_ALIASED( TFProjectile_SpellBats, DT_TFProjectile_SpellBats )
	BEGIN_NETWORK_TABLE( CTFProjectile_SpellBats, DT_TFProjectile_SpellBats )
	END_NETWORK_TABLE()

	LINK_ENTITY_TO_CLASS( tf_projectile_spellbats, CTFProjectile_SpellBats );
PRECACHE_WEAPON_REGISTER( tf_projectile_spellbats );

// *************************************************************************************************************************
#ifdef GAME_DLL
// Airblast still turns the projectile around, but the summoned boss or
// skeletons stay on the caster's team.
static void DeflectSpellKeepSummonTeam( CTFGrenadePipebombProjectile *pProjectile, CBaseEntity *pDeflectedBy, Vector &vecDir )
{
	const int nTeam = pProjectile->GetTeamNumber();
	CBaseCombatCharacter *pThrower = pProjectile->GetThrower();
	CBaseEntity *pLauncher = pProjectile->GetLauncher();

	pProjectile->CTFGrenadePipebombProjectile::Deflected( pDeflectedBy, vecDir );

	pProjectile->ChangeTeam( nTeam );
	pProjectile->SetThrower( pThrower );
	pProjectile->SetLauncher( pLauncher );
}
#endif

class CTFProjectile_SpellSpawnZombie : public CTFProjectile_SpellBats
{
public:
	DECLARE_CLASS( CTFProjectile_SpellSpawnZombie, CTFProjectile_SpellBats );
	DECLARE_NETWORKCLASS();

	CTFProjectile_SpellSpawnZombie()
	{
#ifdef GAME_DLL
		m_skeletonType = 0;
#endif // GAME_DLL
	}

	virtual float		GetDamageRadius()	const			{ return 1.0f; }
	virtual void		SetCustomPipebombModel()			{ SetModel( "models/props_mvm/mvm_human_skull_collide.mdl" ); }
	virtual float		GetModelScale() const				{ return 1.0f; }
	virtual int			GetCustomDamageType() const OVERRIDE { return TF_DMG_CUSTOM_SPELL_SKELETON; }

#ifdef GAME_DLL

	virtual void Deflected( CBaseEntity *pDeflectedBy, Vector &vecDir ) OVERRIDE
	{
		DeflectSpellKeepSummonTeam( this, pDeflectedBy, vecDir );
	}

	virtual void VPhysicsCollision( int index, gamevcollisionevent_t *pEvent ) { }
	virtual void PipebombTouch( CBaseEntity *pOther ) { }

	virtual void Explode( trace_t *pTrace, int bitsDamageType ) OVERRIDE
	{
		// no owner? spawn skeletons anyways
		if ( !GetThrower() )
		{
			InitialExplodeEffects( NULL, pTrace );
			
			// Particle
			if ( GetExplodeEffectParticle() )
			{	
				CPVSFilter filter( GetAbsOrigin() );
				TE_TFParticleEffect( filter, 0.0, GetExplodeEffectParticle(), GetAbsOrigin(), vec3_angle );
			}

			// Sounds
			if ( GetExplodeEffectSound() )
			{
				EmitSound( GetExplodeEffectSound() );
			}

			SetContextThink( &CBaseGrenade::SUB_Remove, gpGlobals->curtime, "RemoveThink" );
			SetTouch( NULL );

			AddEffects( EF_NODRAW );
			SetAbsVelocity( vec3_origin );

			return;
		}

		BaseClass::Explode( pTrace, bitsDamageType );
	}

	virtual bool InitialExplodeEffects( CTFPlayer *pThrower, const trace_t *pTrace ) OVERRIDE
	{
		// Pull in a little
		Vector vSpawnPoint = ( pTrace->endpos + ( pTrace->plane.normal * 2.0f ) );
		CZombie::SpawnAtPos( vSpawnPoint, 30.0f, GetTeamNumber(), pThrower, (CZombie::SkeletonType_t)m_skeletonType );
		return true;
	}
	virtual void		ExplodeEffectOnTarget( CTFPlayer *pThrower, CTFPlayer *pTarget, CBaseCombatCharacter *pBaseTarget ) { }
	virtual const char *GetExplodeEffectParticle() const
	{
		if ( GetTeamNumber() == TF_TEAM_HALLOWEEN )
		{
			return "spell_skeleton_goop_green";
		}

		return GetTeamNumber() == TF_TEAM_RED ? "spell_pumpkin_mirv_goop_red" : "spell_pumpkin_mirv_goop_blue";
	}
	virtual const char *GetExplodeEffectSound()	const	{ return "Cleaver.ImpactFlesh"; }

	void SetSkeletonType ( int iType ) { m_skeletonType = iType; }

	int m_skeletonType;
#endif

#ifdef CLIENT_DLL
	virtual const char*			GetTrailParticleName( void ) { return "unusual_bubbles_green_fumes"; }
#endif
};

// Spawn Zombie
IMPLEMENT_NETWORKCLASS_ALIASED( TFProjectile_SpellSpawnZombie, DT_TFProjectile_SpellSpawnZombie )
	BEGIN_NETWORK_TABLE( CTFProjectile_SpellSpawnZombie, DT_TFProjectile_SpellSpawnZombie )
	END_NETWORK_TABLE()

	LINK_ENTITY_TO_CLASS( tf_projectile_spellspawnzombie, CTFProjectile_SpellSpawnZombie );
PRECACHE_WEAPON_REGISTER( tf_projectile_spellspawnzombie );

#ifdef GAME_DLL

CBaseEntity* CreateSpellSpawnZombie( CBaseCombatCharacter *pCaster, const Vector& vSpawnPosition, int nSkeletonType )
{
	Vector offset = RandomVector( -32, 32 );
	offset.z = 16;
	CTFProjectile_SpellSpawnZombie *pGrenade = static_cast<CTFProjectile_SpellSpawnZombie*>( CBaseEntity::CreateNoSpawn( "tf_projectile_spellspawnzombie", vSpawnPosition + offset, RandomAngle( 0, 360 ), pCaster ) );
	if ( pGrenade )
	{
		// Set the pipebomb mode before calling spawn, so the model & associated vphysics get setup properly.
		pGrenade->SetPipebombMode();
		DispatchSpawn( pGrenade );

		Vector vecImpulse = RandomVector( -1, 1 );
		VectorNormalize( vecImpulse );
		vecImpulse.z = RandomFloat( 1.0f, 1.6f );
		Vector vecVelocity = vecImpulse * RandomFloat( 250.0f, 300.0f );

		AngularImpulse angVelocity = AngularImpulse( 300, 300, 100 );
		pGrenade->InitGrenade( vecVelocity, angVelocity, pCaster, 0, 0 );
		pGrenade->ApplyLocalAngularVelocityImpulse( angVelocity );
		pGrenade->SetDetonateTimerLength( RandomFloat( 2.f, 2.5f ) );

		pGrenade->SetSkeletonType( nSkeletonType );
	}

	return pGrenade;
}

#endif

// *************************************************************************************************************************
class CTFProjectile_SpellSpawnHorde : public CTFProjectile_SpellBats
{
public:
	DECLARE_CLASS( CTFProjectile_SpellSpawnHorde, CTFProjectile_SpellBats );
	DECLARE_NETWORKCLASS();

	virtual float		GetDamageRadius()	const			{ return 1.0f; }
	virtual void		SetCustomPipebombModel()			{ SetModel( "models/props_mvm/mvm_human_skull_collide.mdl" ); }
	virtual float		GetModelScale() const				{ return 1.0f; }
	virtual int			GetCustomDamageType() const OVERRIDE { return TF_DMG_CUSTOM_SPELL_SKELETON; }

#ifdef GAME_DLL
	virtual void Deflected( CBaseEntity *pDeflectedBy, Vector &vecDir ) OVERRIDE
	{
		DeflectSpellKeepSummonTeam( this, pDeflectedBy, vecDir );
	}

	//virtual void VPhysicsCollision( int index, gamevcollisionevent_t *pEvent ) { }
	//virtual void PipebombTouch( CBaseEntity *pOther ) { }

	virtual bool InitialExplodeEffects( CTFPlayer *pThrower, const trace_t *pTrace ) OVERRIDE
	{
		// The Witch's book is not in the action slot. The horde does not use it.
		if ( !pThrower )
			return false;

		for ( int i = 0; i < 3; i++ )
		{
			CreateSpellSpawnZombie( pThrower, GetAbsOrigin(), 0 );
		}

		if ( TFGameRules() )
		{
			TFGameRules()->HaveAllPlayersSpeakConceptIfAllowed( MP_CONCEPT_PLAYER_SPELL_SKELETON_HORDE, ( pThrower->GetTeamNumber() == TF_TEAM_RED ) ? TF_TEAM_BLUE : TF_TEAM_RED );
		}

		return true;
	}
	virtual void		ExplodeEffectOnTarget( CTFPlayer *pThrower, CTFPlayer *pTarget, CBaseCombatCharacter *pBaseTarget ) { }
	virtual const char *GetExplodeEffectParticle() const	{ return GetTeamNumber() == TF_TEAM_RED ? "spell_pumpkin_mirv_goop_red" : "spell_pumpkin_mirv_goop_blue"; }
	virtual const char *GetExplodeEffectSound()	const	{ return "Halloween.spell_skeleton_horde_rise"; }
#endif

#ifdef CLIENT_DLL
	virtual const char*			GetTrailParticleName( void ) { return "unusual_bubbles_green_fumes"; }
#endif
};

// Spawn Horde of Skels
IMPLEMENT_NETWORKCLASS_ALIASED( TFProjectile_SpellSpawnHorde, DT_TFProjectile_SpellSpawnHorde )
	BEGIN_NETWORK_TABLE( CTFProjectile_SpellSpawnHorde, DT_TFProjectile_SpellSpawnHorde )
	END_NETWORK_TABLE()

	LINK_ENTITY_TO_CLASS( tf_projectile_spellspawnhorde, CTFProjectile_SpellSpawnHorde );
PRECACHE_WEAPON_REGISTER( tf_projectile_spellspawnhorde);


// *************************************************************************************************************************
class CTFProjectile_SpellPumpkin : public CTFProjectile_SpellBats
{
public:
	DECLARE_CLASS( CTFProjectile_SpellPumpkin, CTFProjectile_SpellBats );
	DECLARE_NETWORKCLASS();

	CTFProjectile_SpellPumpkin ()
	{
#ifdef GAME_DLL
		m_flImpactTime = gpGlobals->curtime + 1.0f;
#endif
	}
	virtual float		GetDamageRadius()	const			{ return 1.0f; }
	virtual void		SetCustomPipebombModel()			{ SetModel( "models/weapons/w_models/w_cannonball.mdl" ); }
	virtual float		GetModelScale() const				{ return 0.75f; }
	virtual int			GetCustomDamageType() const OVERRIDE	{ return TF_DMG_CUSTOM_SPELL_MIRV; }
#ifdef GAME_DLL
	virtual void Deflected( CBaseEntity *pDeflectedBy, Vector &vecDir ) OVERRIDE
	{
		// Airblast pushes it. It stays on the caster's team.
		DeflectSpellKeepSummonTeam( this, pDeflectedBy, vecDir );
	}

	// ignore collisions early in its lifetime
	virtual void VPhysicsCollision( int index, gamevcollisionevent_t *pEvent ) 
	{
		if ( gpGlobals->curtime < m_flImpactTime )
			return;
		BaseClass::VPhysicsCollision( index, pEvent );
	}
	virtual void PipebombTouch( CBaseEntity *pOther )
	{
		if ( gpGlobals->curtime < m_flImpactTime )
			return;
		BaseClass::PipebombTouch( pOther );
	}

	virtual void ApplyBlastDamage ( CTFPlayer *pThrower, Vector vecOrigin ) { }

	virtual bool InitialExplodeEffects( CTFPlayer *pThrower, const trace_t *pTrace ) OVERRIDE
	{
		// Spawn a pumkin bomb here
		// Set the angles to what I want
		QAngle angle(0, RandomFloat( 0, 360 ) ,0);
		CTFPumpkinBomb *pGrenade = static_cast<CTFPumpkinBomb*>( CBaseEntity::CreateNoSpawn( "tf_pumpkin_bomb", GetAbsOrigin(), angle, NULL ) );
		if ( pGrenade )
		{
			pGrenade->SetInitParams( 0.60, 80.0f, 200.0f, GetTeamNumber(), 40.0f + RandomFloat(0 , 1.0f) );
			DispatchSpawn( pGrenade );
			pGrenade->SetSpell( true );
		}

		if ( TFGameRules() )
		{
			TFGameRules()->HaveAllPlayersSpeakConceptIfAllowed( MP_CONCEPT_PLAYER_SPELL_MIRV, ( pThrower->GetTeamNumber() == TF_TEAM_RED ) ? TF_TEAM_BLUE : TF_TEAM_RED );
		}

		return true;
	}
	virtual void		ExplodeEffectOnTarget( CTFPlayer *pThrower, CTFPlayer *pTarget, CBaseCombatCharacter *pBaseTarget ) { }
	virtual const char *GetExplodeEffectParticle() const	{ return GetTeamNumber() == TF_TEAM_RED ? "spell_pumpkin_mirv_goop_red" : "spell_pumpkin_mirv_goop_blue"; }
	virtual const char *GetExplodeEffectSound()	const	{ return "Halloween.spell_mirv_explode_secondary"; }

	float m_flImpactTime;
#endif

#ifdef CLIENT_DLL
	virtual const char*			GetTrailParticleName( void ) { return "unusual_bubbles_green_fumes"; }
#endif
};

IMPLEMENT_NETWORKCLASS_ALIASED( TFProjectile_SpellPumpkin, DT_TFProjectile_SpellPumpkin )
	BEGIN_NETWORK_TABLE( CTFProjectile_SpellPumpkin, DT_TFProjectile_SpellPumpkin)
	END_NETWORK_TABLE()

	LINK_ENTITY_TO_CLASS( tf_projectile_spellpumpkin, CTFProjectile_SpellPumpkin );
PRECACHE_WEAPON_REGISTER( tf_projectile_spellpumpkin);


// *************************************************************************************************************************
class CTFProjectile_SpellMirv : public CTFProjectile_SpellBats
{
public:
	DECLARE_CLASS( CTFProjectile_SpellMirv, CTFProjectile_SpellBats );
	DECLARE_NETWORKCLASS();

	virtual float		GetDamageRadius()	const			{ return 1.0f; }
	virtual void		SetCustomPipebombModel()			{ SetModel( "models/weapons/w_models/w_cannonball.mdl" ); }
	virtual float		GetModelScale() const				{ return 0.9f; }
	virtual int			GetCustomDamageType() const OVERRIDE	{ return TF_DMG_CUSTOM_SPELL_MIRV; }

#ifdef GAME_DLL
	virtual void Deflected( CBaseEntity *pDeflectedBy, Vector &vecDir ) OVERRIDE
	{
		DeflectSpellKeepSummonTeam( this, pDeflectedBy, vecDir );
	}

	//virtual void VPhysicsCollision( int index, gamevcollisionevent_t *pEvent ) { }
	//virtual void PipebombTouch( CBaseEntity *pOther ) { }

	virtual bool InitialExplodeEffects( CTFPlayer *pThrower, const trace_t *pTrace ) OVERRIDE
	{
		// Spawn a tonne of extra grenades (mirv style).
		// The Witch's book is not in the action slot, so don't require one.
		// The bomblets carry no weapon damage; the pumpkin bomb sets its own.
		if ( !pThrower )
			return false;

		CTFSpellBook *pSpellBook = dynamic_cast< CTFSpellBook* >( pThrower->GetEntityForLoadoutSlot( LOADOUT_POSITION_ACTION ) );

		// Create bomblets
		Vector offset = Vector( 0, -100, 400 );

		for ( int i = 0; i < 6; i++ )
		{
			AngularImpulse angVelocity = AngularImpulse( 0, 0, RandomFloat( 100, 300) );

			switch ( i )
			{
				case 0: offset = Vector(  75,  110, 400 ); break;
				case 1: offset = Vector(  75, -110, 400 ); break;
				case 2: offset = Vector( -75,  110, 400 ); break;
				case 3: offset = Vector( -75, -110, 400 ); break;
				case 4: offset = Vector( 135,  0, 400 ); break;
				case 5: offset = Vector( -135, 0, 400 ); break;
			}

			CTFProjectile_SpellPumpkin *pGrenade = static_cast<CTFProjectile_SpellPumpkin*>( CBaseEntity::CreateNoSpawn( "tf_projectile_spellpumpkin", GetAbsOrigin(), pThrower->EyeAngles(), pThrower ) );
			if ( pGrenade )
			{
				// Set the pipebomb mode before calling spawn, so the model & associated vphysics get setup properly.
				pGrenade->SetPipebombMode();
				DispatchSpawn( pGrenade );
				if ( pSpellBook )
					pGrenade->InitGrenade( offset, angVelocity, pThrower, pSpellBook->GetTFWpnData() );
				else
					pGrenade->InitGrenade( offset, angVelocity, pThrower, 0, 0.f );
				pGrenade->m_flFullDamage = 0;
				pGrenade->ApplyLocalAngularVelocityImpulse( angVelocity );
				pGrenade->SetDetonateTimerLength( 2.0f + 0.05f * i );
				pGrenade->SetCritical( IsCritical() );
			}
		}

		if ( TFGameRules() )
		{
			TFGameRules()->HaveAllPlayersSpeakConceptIfAllowed( MP_CONCEPT_PLAYER_SPELL_MIRV, ( pThrower->GetTeamNumber() == TF_TEAM_RED ) ? TF_TEAM_BLUE : TF_TEAM_RED );
		}

		return true;
	}
	virtual void		ExplodeEffectOnTarget( CTFPlayer *pThrower, CTFPlayer *pTarget, CBaseCombatCharacter *pBaseTarget ) { }
	virtual const char *GetExplodeEffectParticle() const	{ return GetTeamNumber() == TF_TEAM_RED ? "spell_pumpkin_mirv_goop_red" : "spell_pumpkin_mirv_goop_blue"; }
	virtual const char *GetExplodeEffectSound()	const	{ return "Halloween.spell_mirv_explode_primary"; }
#endif

#ifdef CLIENT_DLL
	virtual const char*			GetTrailParticleName( void ) { return "unusual_bubbles_green_fumes"; }
#endif
};

IMPLEMENT_NETWORKCLASS_ALIASED( TFProjectile_SpellMirv, DT_TFProjectile_SpellMirv )
	BEGIN_NETWORK_TABLE( CTFProjectile_SpellMirv, DT_TFProjectile_SpellMirv)
	END_NETWORK_TABLE()

	LINK_ENTITY_TO_CLASS( tf_projectile_spellmirv, CTFProjectile_SpellMirv );
PRECACHE_WEAPON_REGISTER( tf_projectile_spellmirv);

// *************************************************************************************************************************
class CTFProjectile_SpellSpawnBoss : public CTFProjectile_SpellBats
{
public:
	DECLARE_CLASS( CTFProjectile_SpellSpawnBoss, CTFProjectile_SpellBats );
	DECLARE_NETWORKCLASS();

	virtual float		GetDamageRadius()	const			{ return 1.0f; }
	virtual void		SetCustomPipebombModel()			{ SetModel( "models/props_mvm/mvm_human_skull_collide.mdl" ); }
	virtual float		GetModelScale() const				{ return 1.5f; }
	virtual int			GetCustomDamageType() const OVERRIDE { return TF_DMG_CUSTOM_SPELL_MONOCULUS; }

#ifdef GAME_DLL

		virtual void Deflected( CBaseEntity *pDeflectedBy, Vector &vecDir ) OVERRIDE
		{
			DeflectSpellKeepSummonTeam( this, pDeflectedBy, vecDir );
		}

		//virtual void		Explode( trace_t *pTrace, int bitsDamageType );	
		virtual bool InitialExplodeEffects( CTFPlayer *pThrower, const trace_t *pTrace ) OVERRIDE
		{
			const Vector &vContactPoint = pTrace->endpos;
			CHalloweenBaseBoss *pBoss = CHalloweenBaseBoss::SpawnBossAtPos( HALLOWEEN_BOSS_MONOCULUS, vContactPoint, pThrower->GetTeamNumber(), pThrower );
			if ( pBoss )
			{
				float flDesiredHeight = tf_eyeball_boss_hover_height.GetFloat();

				const Vector &vMins = pBoss->WorldAlignMins();
				const Vector &vMaxs = pBoss->WorldAlignMaxs();
				Vector vSize = vMaxs - vMins;

				float flBossHeight = vSize.z;
				float flBossHalfX = 0.5f * vSize.x;
				float flBossHalfY = 0.5f * vSize.y;

				static Vector vTest[] =
				{
					Vector( 0, 0, flBossHeight ),
					Vector( flBossHalfX, flBossHalfY, flBossHeight ),
					Vector( -flBossHalfX, -flBossHalfY, flBossHeight ),
					Vector( flBossHalfX, -flBossHalfY, flBossHeight ),
					Vector( -flBossHalfX, flBossHalfY, flBossHeight )
				};

				bool bFoundValidSpawnPos = false;
				for ( int i=0; i<ARRAYSIZE( vTest ); ++i )
				{
					trace_t result;
					float bloat = 5.0f;
					Vector vStart = vContactPoint + vTest[i] + 30.f * pTrace->plane.normal;
					Vector vEnd = vStart + Vector( 0, 0, flDesiredHeight );

					CTraceFilterNoNPCsOrPlayer filter( pBoss, COLLISION_GROUP_NONE );
					UTIL_TraceHull( vStart, vEnd, vMins - Vector( bloat, bloat, 0 ), vMaxs + Vector( bloat, bloat, bloat ), MASK_SOLID | CONTENTS_PLAYERCLIP, &filter, &result );
					if ( !result.startsolid )
					{
						pBoss->SetAbsOrigin( result.endpos );
						bFoundValidSpawnPos = true;
						//NDebugOverlay::SweptBox( vStart, vEnd, vMins - Vector( bloat, bloat, 0 ), vMaxs + Vector( bloat, bloat, bloat ), vec3_angle, 0, 255, 0, 0, 5.f );
						//NDebugOverlay::Sphere( result.endpos, 10.f, 0, 255, 0, true, 5.f );
						
						break;
					}
					else
					{
						// Maybe we should play fail sound here?
						//NDebugOverlay::SweptBox( vStart, vEnd, vMins - Vector( bloat, bloat, 0 ), vMaxs + Vector( bloat, bloat, bloat ), vec3_angle, 255, 0, 0, 0, 5.f );
						//NDebugOverlay::Sphere( result.endpos, 10.f, 255, 0, 0, true, 5.f );
					}
				}

				// couldn't find any valid position
				if ( !bFoundValidSpawnPos )
				{
					UTIL_Remove( pBoss );
					pBoss = NULL;
				}
			}

			// refund the player the spell
			if ( !pBoss )
			{
				CTFSpellBook *pSpellBook = dynamic_cast< CTFSpellBook* >( pThrower->GetEntityForLoadoutSlot( LOADOUT_POSITION_ACTION ) );
				if ( pSpellBook )
				{
					pSpellBook->SetSelectedSpell( GetSpellIndexFromContext( MP_CONCEPT_PLAYER_SPELL_MONOCULOUS ) );
				}
				else if ( WitchUsingDeck( pThrower ) && pThrower->m_Shared.GetDeckCard() == DECK_NONE )
				{
					pThrower->m_Shared.SetDeckCard( DECK_RARE );
					pThrower->m_Shared.SetDeckRoll( GetSpellIndexFromContext( MP_CONCEPT_PLAYER_SPELL_MONOCULOUS ) );
					pThrower->m_Shared.SetDeckCharges( 1 );
					pThrower->m_Shared.SetDeckReady( 0.f );
				}

				return false;
			}

			if ( TFGameRules() )
			{
				TFGameRules()->HaveAllPlayersSpeakConceptIfAllowed( MP_CONCEPT_PLAYER_SPELL_MONOCULOUS, ( pThrower->GetTeamNumber() == TF_TEAM_RED ) ? TF_TEAM_BLUE : TF_TEAM_RED );
			}

			return true;
		}
		virtual void		ExplodeEffectOnTarget( CTFPlayer *pThrower, CTFPlayer *pTarget, CBaseCombatCharacter *pBaseTarget ) { }
		virtual const char *GetExplodeEffectParticle() const	{ return "eyeboss_death"; }
		virtual const char *GetExplodeEffectSound()	const	{ return "Halloween.spell_spawn_boss"; }
#endif

#ifdef CLIENT_DLL
	virtual const char*			GetTrailParticleName( void ) { return "unusual_bubbles_green_fumes"; }
#endif
};

// Spawn Boss
IMPLEMENT_NETWORKCLASS_ALIASED( TFProjectile_SpellSpawnBoss, DT_TFProjectile_SpellSpawnBoss )
	BEGIN_NETWORK_TABLE( CTFProjectile_SpellSpawnBoss, DT_TFProjectile_SpellSpawnBoss )
	END_NETWORK_TABLE()

	LINK_ENTITY_TO_CLASS( tf_projectile_spellspawnboss, CTFProjectile_SpellSpawnBoss );
PRECACHE_WEAPON_REGISTER( tf_projectile_spellspawnboss );


// *************************************************************************************************************************
#ifdef GAME_DLL
class CTFSpell_MeteorShowerSpawner : public CBaseEntity
{
public:
	DECLARE_DATADESC();
	DECLARE_CLASS( CTFSpell_MeteorShowerSpawner, CBaseEntity );

	CTFSpell_MeteorShowerSpawner() : m_flFinishTime( 0.f ), m_bCrit( false ), m_flScale( 0.f ) {}
	void SetCrit( bool bCrit ) { m_bCrit = bCrit; }
	void SetDurationScale( float flScale ) { m_flScale = flScale; }

	virtual void Spawn() OVERRIDE
	{
		CTFPlayer *pOwner = ToTFPlayer( GetOwnerEntity() );
		const float flScale = ( m_flScale > 0.f ) ? m_flScale : GetWitchSpellDurationScale( pOwner );
		m_flFinishTime = gpGlobals->curtime + 4.f * flScale;
		SetContextThink( &CTFSpell_MeteorShowerSpawner::MeteorShowerThink, gpGlobals->curtime, "MeteorShowerThink" );
	}

	void MeteorShowerThink( void )
	{
		CTFPlayer *pPlayer = ToTFPlayer( GetOwnerEntity() );
		if ( pPlayer && m_flFinishTime > gpGlobals->curtime )
		{
			// the owner changed team? remove this
			if ( pPlayer->GetTeamNumber() != GetTeamNumber() )
			{
				UTIL_Remove( this );
				return;
			}

			// Determine our "height" offset range based on surface normal
			Vector vecDir = Vector( 0.f, 0.f, 1.f );
			float flOffsetMin = 400.f;
			float flOffsetMax = 500.f;
			if ( m_vecImpactNormal.z <= -0.6f )	// Ceiling?
			{
				flOffsetMin = 45.f;
				flOffsetMax = 60.f;
				vecDir.z = -1.f;
			}
			const float flRange = SPELL_METEOR_AOE;
			const float flRandomAngleOffset = 75.f;

			const int nNumToSpawn = random->RandomInt( 1, 2 );
			for ( int i = 0; i < nNumToSpawn; ++i )
			{
				// Vary start point away from surface center
				Vector vecOnPlane = Vector( RandomFloat( -flRange, flRange ), RandomFloat( -flRange, flRange ), 0.f ).Normalized();
				Vector vecPointOnPlane = GetAbsOrigin() + random->RandomFloat( -flRange, flRange ) * vecOnPlane;
				const float flOffsetFromPlane = random->RandomFloat( flOffsetMin, flOffsetMax );
				Vector vecEmit = vecPointOnPlane + flOffsetFromPlane * vecDir;

				// debugoverlay->AddLineOverlay( GetAbsOrigin(), vecEmit, 255, 0, 0, false, 10 );

				Vector vecVelocity = Vector( RandomFloat( -flRandomAngleOffset, flRandomAngleOffset ), RandomFloat( -flRandomAngleOffset, flRandomAngleOffset ), -700.f );

				// Check for a spot
				trace_t trace;
				UTIL_TraceLine( GetAbsOrigin(), vecEmit, ( MASK_SHOT & ~( CONTENTS_HITBOX ) ), NULL, COLLISION_GROUP_NONE, &trace );
				if ( !trace.DidHit() )
				{
					SpawnMeteor( pPlayer, trace.endpos, vec3_angle, vecVelocity );
				}
				else
				{
					// Pull back and try again
					vecEmit = trace.endpos + ( trace.plane.normal * 1.0f );
					SpawnMeteor( pPlayer, vecEmit, vec3_angle, vecVelocity );
				}
			}

			SetContextThink( &CTFSpell_MeteorShowerSpawner::MeteorShowerThink, gpGlobals->curtime + 0.2f, "MeteorShowerThink" );
			return;
		}

		UTIL_Remove( this );
	}

	void SpawnMeteor( CTFPlayer *pOwner, const Vector &origin, const QAngle &angles, const Vector &velocity )
	{
		CTFProjectile_SpellFireball *pRocket = static_cast< CTFProjectile_SpellFireball* >( CBaseEntity::CreateNoSpawn( "tf_projectile_spellfireball", origin, angles, pOwner ) );
		if ( pRocket )
		{
			pRocket->SetOwnerEntity( pOwner );
			pRocket->SetLauncher( pOwner ); 
			pRocket->SetAbsVelocity( velocity );
			pRocket->SetDamage( 50.f );
			pRocket->SetMeteor( true );
			pRocket->SetCritical( m_bCrit || ( pOwner && pOwner->m_Shared.IsCritBoosted() ) );
			pRocket->ChangeTeam( GetTeamNumber() );
			const char *pszParticle = GetTeamNumber() == TF_TEAM_BLUE ? "spell_fireball_tendril_parent_blue" : "spell_fireball_tendril_parent_red";
			pRocket->SetExplodeParticleName( pszParticle );

			IPhysicsObject *pPhysicsObject = pRocket->VPhysicsGetObject();
			if ( pPhysicsObject )
			{
				pPhysicsObject->AddVelocity( &velocity, NULL );
			}

			DispatchSpawn( pRocket );
		}
	}

	void SetImpaceNormal( Vector &vecNormal ) { m_vecImpactNormal = vecNormal; }

private:
	float m_flFinishTime;
	float m_flScale;
	Vector m_vecImpactNormal;
	bool m_bCrit;
};

// Meteor Shower
LINK_ENTITY_TO_CLASS( tf_spell_meteorshowerspawner, CTFSpell_MeteorShowerSpawner );

BEGIN_DATADESC( CTFSpell_MeteorShowerSpawner )
END_DATADESC()
#endif // GAME_DLL

// *************************************************************************************************************************
class CTFProjectile_SpellMeteorShower : public CTFProjectile_SpellBats
{
public:
	DECLARE_CLASS( CTFProjectile_SpellMeteorShower, CTFProjectile_SpellBats );
	DECLARE_NETWORKCLASS();

	virtual float		GetModelScale() const				{ return 0.01f; }

#ifdef GAME_DLL
	virtual void Explode( trace_t *pTrace, int bitsDamageType ) OVERRIDE
	{
		m_takedamage = DAMAGE_NO;

		// Pull out of the wall a bit.
		if ( pTrace->fraction != 1.0 )
		{
			SetAbsOrigin( pTrace->endpos + ( pTrace->plane.normal * 1.0f ) );
		}

		Vector vecOrigin = GetAbsOrigin();

		// Particle
		if ( GetExplodeEffectParticle() )
		{	
			CPVSFilter filter( vecOrigin );
			TE_TFParticleEffect( filter, 0.0, GetExplodeEffectParticle(), vecOrigin, vec3_angle );
		}

		// Sounds
		if ( GetExplodeEffectSound() )
		{
			EmitSound( GetExplodeEffectSound() );
		}

		CTFSpell_MeteorShowerSpawner *pSpawner = static_cast< CTFSpell_MeteorShowerSpawner* >( CBaseEntity::CreateNoSpawn( "tf_spell_meteorshowerspawner", vecOrigin, vec3_angle, GetThrower() ) );
		if ( pSpawner )
		{
			pSpawner->SetImpaceNormal( pTrace->plane.normal );
			pSpawner->SetCrit( IsCritical() );
			pSpawner->SetDurationScale( m_flStoredScale );
			pSpawner->ChangeTeam( GetTeamNumber() );
			DispatchSpawn( pSpawner );
		}

		if ( TFGameRules() )
		{
			CTFPlayer *pThrower = ToTFPlayer( GetOwnerEntity() );
			if ( pThrower )
			{
				TFGameRules()->HaveAllPlayersSpeakConceptIfAllowed( MP_CONCEPT_PLAYER_SPELL_METEOR_SWARM, ( pThrower->GetTeamNumber() == TF_TEAM_RED ) ? TF_TEAM_BLUE : TF_TEAM_RED );
			}
		}

		SetModelName( NULL_STRING );
		AddSolidFlags( FSOLID_NOT_SOLID );
		SetTouch( NULL );
		AddEffects( EF_NODRAW );
		SetAbsVelocity( vec3_origin );

		SetContextThink( &CBaseGrenade::SUB_Remove, gpGlobals->curtime, "RemoveThink" );
	}

	virtual const char *GetExplodeEffectParticle() const	{ return "bomibomicon_ring"; }
	virtual const char *GetExplodeEffectSound()	const		{ return "Halloween.spell_meteor_impact"; }
#endif // GAME_DLL

#ifdef CLIENT_DLL
	virtual const char *GetTrailParticleName( void )
	{ 
		return GetTeamNumber() == TF_TEAM_BLUE ? "spell_fireball_small_blue" : "spell_fireball_small_red";
	}
#endif
};

// Meteor Shower
IMPLEMENT_NETWORKCLASS_ALIASED( TFProjectile_SpellMeteorShower, DT_TFProjectile_SpellMeteorShower )
	BEGIN_NETWORK_TABLE( CTFProjectile_SpellMeteorShower, DT_TFProjectile_SpellMeteorShower)
	END_NETWORK_TABLE()

LINK_ENTITY_TO_CLASS( tf_projectile_spellmeteorshower, CTFProjectile_SpellMeteorShower );
PRECACHE_WEAPON_REGISTER( tf_projectile_spellmeteorshower );


// *************************************************************************************************************************
// Head Fate. Meteor-sized splash that lingers. Enemies grow, allies shrink.
// *************************************************************************************************************************
#ifdef GAME_DLL
static const float SPELL_HEADFATE_LINGER = 5.f;

static void ApplyHeadFate( CTFPlayer *pThrower, CTFPlayer *pTarget, float flDuration )
{
	if ( !pThrower || !pTarget || flDuration <= 0.f )
		return;
	if ( pTarget->m_Shared.InCond( TF_COND_PHASE ) || pTarget->m_Shared.InCond( TF_COND_PASSTIME_INTERCEPTION ) )
		return;

	if ( pTarget->GetTeamNumber() == pThrower->GetTeamNumber() )
	{
		CWitchTimedBuff::ApplyAttrib( pTarget, "head scale", 0.5f, flDuration );
		CWitchTimedBuff::ApplyAttrib( pTarget, "voice pitch scale", 1.3f, flDuration );
	}
	else
	{
		CWitchTimedBuff::ApplyAttrib( pTarget, "head scale", 3.f, flDuration );
		CWitchTimedBuff::ApplyAttrib( pTarget, "voice pitch scale", 0.85f, flDuration );
	}
}

class CTFSpell_HeadFateField : public CBaseEntity
{
public:
	DECLARE_DATADESC();
	DECLARE_CLASS( CTFSpell_HeadFateField, CBaseEntity );

	CTFSpell_HeadFateField() : m_flFinishTime( 0.f ), m_flScale( 0.f ), m_flUsedScale( 1.f ), m_flRadius( SPELL_METEOR_AOE ) {}
	void SetDurationScale( float flScale ) { m_flScale = flScale; }
	void SetRadius( float flRadius ) { if ( flRadius > 0.f ) m_flRadius = flRadius; }

	virtual void Spawn() OVERRIDE
	{
		CTFPlayer *pOwner = ToTFPlayer( GetOwnerEntity() );
		m_flUsedScale = ( m_flScale > 0.f ) ? m_flScale : GetWitchSpellDurationScale( pOwner );
		m_flFinishTime = gpGlobals->curtime + SPELL_HEADFATE_LINGER * m_flUsedScale;
		if ( pOwner && pOwner->GetTeamNumber() == GetTeamNumber() )
			CatchPlayers( pOwner );
		SetContextThink( &CTFSpell_HeadFateField::FieldThink, gpGlobals->curtime + 0.1f, "HeadFateThink" );
	}

	void FieldThink( void )
	{
		CTFPlayer *pThrower = ToTFPlayer( GetOwnerEntity() );
		if ( !pThrower || pThrower->GetTeamNumber() != GetTeamNumber() || gpGlobals->curtime >= m_flFinishTime )
		{
			UTIL_Remove( this );
			return;
		}

		CatchPlayers( pThrower );
		SetContextThink( &CTFSpell_HeadFateField::FieldThink, gpGlobals->curtime + 0.1f, "HeadFateThink" );
	}

private:
	bool AlreadyCaught( CBaseEntity *pEnt ) const
	{
		for ( int i = 0; i < m_caught.Count(); ++i )
		{
			if ( m_caught[i].Get() == pEnt )
				return true;
		}
		return false;
	}

	void CatchPlayers( CTFPlayer *pThrower )
	{
		const Vector origin = GetAbsOrigin();
		CTraceFilterIgnorePlayers traceFilter( pThrower, COLLISION_GROUP_PROJECTILE );
		CBaseEntity *pList[MAX_PLAYERS_ARRAY_SAFE];
		const int n = UTIL_EntitiesInSphere( pList, ARRAYSIZE( pList ), origin, m_flRadius, FL_CLIENT | FL_FAKECLIENT );
		for ( int i = 0; i < n; ++i )
		{
			CTFPlayer *pTarget = ToTFPlayer( pList[i] );
			if ( !pTarget || !pTarget->IsAlive() || AlreadyCaught( pTarget ) )
				continue;

			trace_t trace;
			UTIL_TraceLine( origin, pTarget->GetAbsOrigin(), ( MASK_SHOT & ~( CONTENTS_HITBOX ) ), &traceFilter, &trace );
			if ( trace.DidHitWorld() )
				continue;

			m_caught.AddToTail( pTarget );
			ApplyHeadFate( pThrower, pTarget, SPELL_HEADFATE_LINGER * m_flUsedScale );
		}
	}

	float m_flFinishTime;
	float m_flScale;
	float m_flUsedScale;
	float m_flRadius;
	CUtlVector<EHANDLE> m_caught;
};

LINK_ENTITY_TO_CLASS( tf_spell_headfatefield, CTFSpell_HeadFateField );

BEGIN_DATADESC( CTFSpell_HeadFateField )
END_DATADESC()
#endif // GAME_DLL

class CTFProjectile_SpellHeadFate : public CTFProjectile_SpellBats
{
public:
	DECLARE_CLASS( CTFProjectile_SpellHeadFate, CTFProjectile_SpellBats );
	DECLARE_NETWORKCLASS();

	virtual float		GetDamageRadius() const				{ return SPELL_METEOR_AOE; }
	virtual int			GetCustomDamageType() const OVERRIDE	{ return TF_DMG_CUSTOM_NONE; }

#ifdef GAME_DLL
	virtual bool InitialExplodeEffects( CTFPlayer *pThrower, const trace_t *pTrace ) OVERRIDE
	{
		(void)pTrace;
		CTFSpell_HeadFateField *pField = static_cast< CTFSpell_HeadFateField * >( CBaseEntity::CreateNoSpawn( "tf_spell_headfatefield", GetAbsOrigin(), vec3_angle, pThrower ) );
		if ( pField )
		{
			pField->SetDurationScale( m_flStoredScale );
			pField->SetRadius( SPELL_METEOR_AOE * m_flStoredRadius );
			pField->ChangeTeam( GetTeamNumber() );
			DispatchSpawn( pField );
		}
		return true;
	}

	virtual void ApplyBlastDamage( CTFPlayer *pThrower, Vector vecOrigin ) OVERRIDE
	{
		(void)pThrower;
		(void)vecOrigin;
	}

	virtual void ExplodeEffectOnTarget( CTFPlayer *pThrower, CTFPlayer *pTarget, CBaseCombatCharacter *pBaseTarget ) OVERRIDE
	{
		(void)pThrower;
		(void)pTarget;
		(void)pBaseTarget;
	}

	virtual const char *GetExplodeEffectParticle() const	{ return "bomibomicon_ring"; }
	virtual const char *GetExplodeEffectSound() const		{ return "Halloween.MerasmusWheelShrunkHead"; }
#endif

#ifdef CLIENT_DLL
	virtual const char *GetTrailParticleName( void ) { return GetTeamNumber() == TF_TEAM_RED ? "spell_fireball_small_red" : "spell_fireball_small_blue"; }
#endif
};

IMPLEMENT_NETWORKCLASS_ALIASED( TFProjectile_SpellHeadFate, DT_TFProjectile_SpellHeadFate )
	BEGIN_NETWORK_TABLE( CTFProjectile_SpellHeadFate, DT_TFProjectile_SpellHeadFate )
	END_NETWORK_TABLE()

LINK_ENTITY_TO_CLASS( tf_projectile_spellheadfate, CTFProjectile_SpellHeadFate );
PRECACHE_WEAPON_REGISTER( tf_projectile_spellheadfate );


// *************************************************************************************************************************
#ifdef GAME_DLL
class CTFSpell_JarateRainSpawner : public CBaseEntity
{
public:
	DECLARE_DATADESC();
	DECLARE_CLASS( CTFSpell_JarateRainSpawner, CBaseEntity );

	CTFSpell_JarateRainSpawner() : m_flFinishTime( 0.f ), m_flScale( 0.f ), m_flRadiusScale( 1.f ) {}
	void SetDurationScale( float flScale ) { m_flScale = flScale; }
	void SetRadiusScale( float flScale ) { if ( flScale > 0.f ) m_flRadiusScale = flScale; }

	virtual void Spawn() OVERRIDE
	{
		CTFPlayer *pOwner = ToTFPlayer( GetOwnerEntity() );
		const float flScale = ( m_flScale > 0.f ) ? m_flScale : GetWitchSpellDurationScale( pOwner );
		m_flFinishTime = gpGlobals->curtime + 4.f * flScale;
		SetContextThink( &CTFSpell_JarateRainSpawner::JarateRainThink, gpGlobals->curtime, "JarateRainThink" );
	}

	void JarateRainThink( void )
	{
		CTFPlayer *pPlayer = ToTFPlayer( GetOwnerEntity() );
		if ( pPlayer && m_flFinishTime > gpGlobals->curtime )
		{
			if ( pPlayer->GetTeamNumber() != GetTeamNumber() )
			{
				UTIL_Remove( this );
				return;
			}

			Vector vecDir = Vector( 0.f, 0.f, 1.f );
			float flOffsetMin = 400.f;
			float flOffsetMax = 500.f;
			if ( m_vecImpactNormal.z <= -0.6f )
			{
				flOffsetMin = 45.f;
				flOffsetMax = 60.f;
				vecDir.z = -1.f;
			}
			const float flRange = 200.f * m_flRadiusScale;
			const float flRandomAngleOffset = 75.f;
			const int nNumToSpawn = random->RandomInt( 1, 2 );
			for ( int i = 0; i < nNumToSpawn; ++i )
			{
				Vector vecOnPlane = Vector( RandomFloat( -flRange, flRange ), RandomFloat( -flRange, flRange ), 0.f ).Normalized();
				Vector vecPointOnPlane = GetAbsOrigin() + random->RandomFloat( -flRange, flRange ) * vecOnPlane;
				const float flOffsetFromPlane = random->RandomFloat( flOffsetMin, flOffsetMax );
				Vector vecEmit = vecPointOnPlane + flOffsetFromPlane * vecDir;
				Vector vecVelocity = Vector( RandomFloat( -flRandomAngleOffset, flRandomAngleOffset ), RandomFloat( -flRandomAngleOffset, flRandomAngleOffset ), -700.f );

				trace_t trace;
				UTIL_TraceLine( GetAbsOrigin(), vecEmit, ( MASK_SHOT & ~( CONTENTS_HITBOX ) ), NULL, COLLISION_GROUP_NONE, &trace );
				if ( !trace.DidHit() )
					SpawnJar( pPlayer, trace.endpos, vec3_angle, vecVelocity );
				else
					SpawnJar( pPlayer, trace.endpos + ( trace.plane.normal * 1.0f ), vec3_angle, vecVelocity );
			}

			SetContextThink( &CTFSpell_JarateRainSpawner::JarateRainThink, gpGlobals->curtime + 0.2f, "JarateRainThink" );
			return;
		}

		UTIL_Remove( this );
	}

	void SpawnJar( CTFPlayer *pOwner, const Vector &origin, const QAngle &angles, const Vector &velocity )
	{
		CTFProjectile_Jar *pJar = static_cast< CTFProjectile_Jar * >( CBaseEntity::CreateNoSpawn( "tf_projectile_jar", origin, angles, pOwner ) );
		if ( !pJar )
			return;

		pJar->SetPipebombMode();
		DispatchSpawn( pJar );

		AngularImpulse angImpulse( RandomFloat( -300.f, 300.f ), RandomFloat( -300.f, 300.f ), RandomFloat( -300.f, 300.f ) );
		pJar->InitGrenade( velocity, angImpulse, pOwner, 0, JAR_EXPLODE_RADIUS );
		pJar->m_flFullDamage = 0;
		pJar->ApplyLocalAngularVelocityImpulse( angImpulse );
		pJar->ChangeTeam( GetTeamNumber() );
	}

	void SetImpactNormal( const Vector &vecNormal ) { m_vecImpactNormal = vecNormal; }

private:
	float m_flFinishTime;
	float m_flScale;
	float m_flRadiusScale;
	Vector m_vecImpactNormal;
};

LINK_ENTITY_TO_CLASS( tf_spell_jaraterainspawner, CTFSpell_JarateRainSpawner );

BEGIN_DATADESC( CTFSpell_JarateRainSpawner )
END_DATADESC()
#endif // GAME_DLL

class CTFProjectile_SpellJarateRain : public CTFProjectile_SpellBats
{
public:
	DECLARE_CLASS( CTFProjectile_SpellJarateRain, CTFProjectile_SpellBats );
	DECLARE_NETWORKCLASS();

	virtual float		GetModelScale() const				{ return 0.01f; }
	virtual float		GetDamageRadius() const				{ return 200.0f; }
	virtual int			GetCustomDamageType() const OVERRIDE	{ return TF_DMG_CUSTOM_NONE; }

#ifdef GAME_DLL
	virtual void Explode( trace_t *pTrace, int bitsDamageType ) OVERRIDE
	{
		(void)bitsDamageType;
		m_takedamage = DAMAGE_NO;

		if ( pTrace->fraction != 1.0 )
			SetAbsOrigin( pTrace->endpos + ( pTrace->plane.normal * 1.0f ) );

		const Vector vecOrigin = GetAbsOrigin();
		CPVSFilter filter( vecOrigin );
		TE_TFParticleEffect( filter, 0.0, "bomibomicon_ring", vecOrigin, vec3_angle );
		EmitSound( "Halloween.spell_meteor_impact" );

		CTFSpell_JarateRainSpawner *pSpawner = static_cast< CTFSpell_JarateRainSpawner * >( CBaseEntity::CreateNoSpawn( "tf_spell_jaraterainspawner", vecOrigin, vec3_angle, GetThrower() ) );
		if ( pSpawner )
		{
			pSpawner->SetImpactNormal( pTrace->plane.normal );
			pSpawner->SetDurationScale( m_flStoredScale );
			pSpawner->SetRadiusScale( m_flStoredRadius );
			pSpawner->ChangeTeam( GetTeamNumber() );
			DispatchSpawn( pSpawner );
		}

		SetModelName( NULL_STRING );
		AddSolidFlags( FSOLID_NOT_SOLID );
		SetTouch( NULL );
		AddEffects( EF_NODRAW );
		SetAbsVelocity( vec3_origin );
		SetContextThink( &CBaseGrenade::SUB_Remove, gpGlobals->curtime, "RemoveThink" );
	}
#endif

#ifdef CLIENT_DLL
	virtual const char *GetTrailParticleName( void )
	{
		return GetTeamNumber() == TF_TEAM_BLUE ? "spell_fireball_small_blue" : "spell_fireball_small_red";
	}
#endif
};

IMPLEMENT_NETWORKCLASS_ALIASED( TFProjectile_SpellJarateRain, DT_TFProjectile_SpellJarateRain )
	BEGIN_NETWORK_TABLE( CTFProjectile_SpellJarateRain, DT_TFProjectile_SpellJarateRain )
	END_NETWORK_TABLE()

LINK_ENTITY_TO_CLASS( tf_projectile_spelljaraterain, CTFProjectile_SpellJarateRain );
PRECACHE_WEAPON_REGISTER( tf_projectile_spelljaraterain );


// *************************************************************************************************************************
// Low gravity. Tossed. Everyone in the splash floats. Enemies are also easier to knock back.
// *************************************************************************************************************************
class CTFProjectile_SpellLowGravity : public CTFProjectile_SpellBats
{
public:
	DECLARE_CLASS( CTFProjectile_SpellLowGravity, CTFProjectile_SpellBats );
	DECLARE_NETWORKCLASS();

	virtual float		GetDamageRadius() const
	{
#ifdef GAME_DLL
		return SPELL_METEOR_AOE * ( m_flStoredRadius > 1.f ? m_flStoredRadius : 1.f );
#else
		return SPELL_METEOR_AOE;
#endif
	}
	virtual int			GetCustomDamageType() const OVERRIDE	{ return TF_DMG_CUSTOM_NONE; }

#ifdef GAME_DLL
	virtual bool InitialExplodeEffects( CTFPlayer *pThrower, const trace_t *pTrace ) OVERRIDE
	{
		(void)pThrower;
		(void)pTrace;
		return true;
	}

	virtual void ApplyBlastDamage( CTFPlayer *pThrower, Vector vecOrigin ) OVERRIDE
	{
		(void)pThrower;
		(void)vecOrigin;
	}

	virtual void ExplodeEffectOnTarget( CTFPlayer *pThrower, CTFPlayer *pTarget, CBaseCombatCharacter *pBaseTarget ) OVERRIDE
	{
		(void)pBaseTarget;
		if ( !pThrower || !pTarget )
			return;
		if ( pTarget->m_Shared.InCond( TF_COND_PHASE ) || pTarget->m_Shared.InCond( TF_COND_PASSTIME_INTERCEPTION ) )
			return;

		const float flDuration = 8.f * SpellDurationScale( pThrower, m_flStoredScale );
		CWitchTimedBuff::ApplyGravity( pTarget, 0.25f, flDuration );
		if ( pTarget->GetTeamNumber() != pThrower->GetTeamNumber() )
			CWitchTimedBuff::ApplyAttrib( pTarget, "damage force reduction", 2.f, flDuration );
	}

	virtual const char *GetExplodeEffectParticle() const
	{
		return GetTeamNumber() == TF_TEAM_RED ? "spell_teleport_red" : "spell_teleport_blue";
	}
	virtual const char *GetExplodeEffectSound() const		{ return "Halloween.spell_teleport"; }
#endif

#ifdef CLIENT_DLL
	virtual const char *GetTrailParticleName( void ) { return "merasmus_tp_bits"; }
#endif
};

IMPLEMENT_NETWORKCLASS_ALIASED( TFProjectile_SpellLowGravity, DT_TFProjectile_SpellLowGravity )
	BEGIN_NETWORK_TABLE( CTFProjectile_SpellLowGravity, DT_TFProjectile_SpellLowGravity )
	END_NETWORK_TABLE()

LINK_ENTITY_TO_CLASS( tf_projectile_spelllowgravity, CTFProjectile_SpellLowGravity );
PRECACHE_WEAPON_REGISTER( tf_projectile_spelllowgravity );


// *************************************************************************************************************************
// Dance Off. Thrown at enemies. She also dances herself when the card is cast.
// *************************************************************************************************************************
class CTFProjectile_SpellDance : public CTFProjectile_SpellBats
{
public:
	DECLARE_CLASS( CTFProjectile_SpellDance, CTFProjectile_SpellBats );
	DECLARE_NETWORKCLASS();

	virtual float		GetDamageRadius() const				{ return 250.0f; }
	virtual float		GetModelScale() const				{ return 0.01f; }
	virtual int			GetCustomDamageType() const OVERRIDE	{ return TF_DMG_CUSTOM_NONE; }

#ifdef GAME_DLL
	virtual bool InitialExplodeEffects( CTFPlayer *pThrower, const trace_t *pTrace ) OVERRIDE
	{
		(void)pThrower;
		(void)pTrace;
		return true;
	}

	virtual void ApplyBlastDamage( CTFPlayer *pThrower, Vector vecOrigin ) OVERRIDE
	{
		(void)pThrower;
		(void)vecOrigin;
	}

	virtual void ExplodeEffectOnTarget( CTFPlayer *pThrower, CTFPlayer *pTarget, CBaseCombatCharacter *pBaseTarget ) OVERRIDE
	{
		(void)pBaseTarget;
		if ( !pThrower || !pTarget )
			return;
		if ( pTarget->GetTeamNumber() == pThrower->GetTeamNumber() )
			return;
		if ( pTarget->m_Shared.InCond( TF_COND_PHASE ) || pTarget->m_Shared.InCond( TF_COND_PASSTIME_INTERCEPTION ) )
			return;

		const float flDuration = 4.f * SpellDurationScale( pThrower, m_flStoredScale );
		pTarget->m_Shared.AddCond( TF_COND_HALLOWEEN_THRILLER, flDuration, pThrower );
		pTarget->Taunt();
	}

	virtual const char *GetExplodeEffectParticle() const	{ return "bomibomicon_ring"; }
	virtual const char *GetExplodeEffectSound() const		{ return "Halloween.dance_howl"; }
#endif

#ifdef CLIENT_DLL
	virtual const char *GetTrailParticleName( void ) { return GetTeamNumber() == TF_TEAM_RED ? "spell_fireball_small_red" : "spell_fireball_small_blue"; }
#endif
};

IMPLEMENT_NETWORKCLASS_ALIASED( TFProjectile_SpellDance, DT_TFProjectile_SpellDance )
	BEGIN_NETWORK_TABLE( CTFProjectile_SpellDance, DT_TFProjectile_SpellDance )
	END_NETWORK_TABLE()

LINK_ENTITY_TO_CLASS( tf_projectile_spelldance, CTFProjectile_SpellDance );
PRECACHE_WEAPON_REGISTER( tf_projectile_spelldance );


// *************************************************************************************************************************
// Thrown bleed and afterburn. Enemies only. The spellbook card is still the circle.
// *************************************************************************************************************************
class CTFProjectile_SpellBleed : public CTFProjectile_SpellBats
{
public:
	DECLARE_CLASS( CTFProjectile_SpellBleed, CTFProjectile_SpellBats );
	DECLARE_NETWORKCLASS();

	virtual float		GetDamageRadius() const				{ return 250.0f; }
	virtual float		GetModelScale() const				{ return 0.01f; }
	virtual int			GetCustomDamageType() const OVERRIDE	{ return TF_DMG_CUSTOM_NONE; }

#ifdef GAME_DLL
	virtual bool InitialExplodeEffects( CTFPlayer *pThrower, const trace_t *pTrace ) OVERRIDE
	{
		(void)pThrower;
		(void)pTrace;
		return true;
	}

	virtual void ApplyBlastDamage( CTFPlayer *pThrower, Vector vecOrigin ) OVERRIDE
	{
		(void)pThrower;
		(void)vecOrigin;
	}

	virtual void ExplodeEffectOnTarget( CTFPlayer *pThrower, CTFPlayer *pTarget, CBaseCombatCharacter *pBaseTarget ) OVERRIDE
	{
		(void)pBaseTarget;
		if ( !pThrower || !pTarget )
			return;
		if ( pTarget->GetTeamNumber() == pThrower->GetTeamNumber() )
			return;

		s_bDeckSpellCrit = IsCritical();
		SpellApplyBleedBurn( pThrower, pTarget, 6.f * SpellDurationScale( pThrower, m_flStoredScale ) );
		s_bDeckSpellCrit = false;
	}

	virtual const char *GetExplodeEffectParticle() const	{ return "heavy_ring_of_fire"; }
	virtual const char *GetExplodeEffectSound() const		{ return "Halloween.MerasmusWheelBurn"; }
#endif

#ifdef CLIENT_DLL
	virtual const char *GetTrailParticleName( void ) { return GetTeamNumber() == TF_TEAM_RED ? "spell_fireball_small_red" : "spell_fireball_small_blue"; }
#endif
};

IMPLEMENT_NETWORKCLASS_ALIASED( TFProjectile_SpellBleed, DT_TFProjectile_SpellBleed )
	BEGIN_NETWORK_TABLE( CTFProjectile_SpellBleed, DT_TFProjectile_SpellBleed )
	END_NETWORK_TABLE()

LINK_ENTITY_TO_CLASS( tf_projectile_spellbleed, CTFProjectile_SpellBleed );
PRECACHE_WEAPON_REGISTER( tf_projectile_spellbleed );


// *************************************************************************************************************************
#ifdef GAME_DLL
//-----------------------------------------------------------------------------
// Same exchange the teleport spell does when its projectile hits a living enemy.
// Positions swap, each keeps their own angles, velocities swap.
//-----------------------------------------------------------------------------
void WitchSwapPlacesWithEnemy( CTFPlayer *pWitch, CTFPlayer *pEnemy )
{
	if ( !pWitch || !pEnemy || pWitch == pEnemy )
		return;
	if ( !pWitch->IsAlive() || !pEnemy->IsAlive() )
		return;
	if ( pEnemy->GetTeamNumber() == pWitch->GetTeamNumber() )
		return;

	const Vector vecWitch = pWitch->GetAbsOrigin();
	const Vector vecEnemy = pEnemy->GetAbsOrigin();
	const QAngle angWitch = pWitch->GetAbsAngles();
	const QAngle angEnemy = pEnemy->GetAbsAngles();
	const Vector velWitch = pWitch->GetAbsVelocity();
	const Vector velEnemy = pEnemy->GetAbsVelocity();

	CPVSFilter filterWitch( vecWitch );
	TE_TFParticleEffect( filterWitch, 0.0, "eyeboss_tp_player", vecWitch, vec3_angle );
	CPVSFilter filterEnemy( vecEnemy );
	TE_TFParticleEffect( filterEnemy, 0.0, "eyeboss_tp_player", vecEnemy, vec3_angle );

	pWitch->Teleport( &vecEnemy, &angWitch, &velEnemy );
	pEnemy->Teleport( &vecWitch, &angEnemy, &velWitch );
	pWitch->SetGroundEntity( NULL );
	pEnemy->SetGroundEntity( NULL );

	pWitch->SetFOV( pWitch, 0, 0.3f, 120 );
	color32 fadeColor = { 255, 255, 255, 100 };
	UTIL_ScreenFade( pWitch, fadeColor, 0.25, 0.4, FFADE_IN );
	UTIL_ScreenFade( pEnemy, fadeColor, 0.25, 0.4, FFADE_IN );

	if ( TFGameRules() )
	{
		TFGameRules()->HaveAllPlayersSpeakConceptIfAllowed( MP_CONCEPT_PLAYER_SPELL_TELEPORT, ( pWitch->GetTeamNumber() == TF_TEAM_RED ) ? TF_TEAM_BLUE : TF_TEAM_RED );
	}
}
#endif

class CTFProjectile_SpellTransposeTeleport : public CTFProjectile_SpellBats
{
public:
	DECLARE_CLASS( CTFProjectile_SpellTransposeTeleport, CTFProjectile_SpellBats );
	DECLARE_NETWORKCLASS();

	virtual void Spawn( void )
	{
		SetModelScale( 0.01f );
		BaseClass::Spawn();
		SetCollisionGroup( COLLISION_GROUP_PLAYER_MOVEMENT );
#ifdef GAME_DLL
		m_bTeleportExploded = false;
		m_bTeleportCheckHasPos = false;
		m_flSpawnTime = gpGlobals->curtime;
		// Owner is still set here. InitGrenade clears it and stores the thrower after Spawn.
		CTFPlayer *pCaster = ToTFPlayer( GetOwnerEntity() );
		m_flRefundMana = 0.f;
		if ( pCaster && pCaster->IsPlayerClass( TF_CLASS_WITCH ) )
		{
			int iSlot = pCaster->m_Shared.GetWitchSpell();
			m_flRefundMana = GetWitchTeleportManaCost( pCaster, iSlot );
		}
		// Record the hand position this frame so the first sweep covers the cast, not the frame after.
		SetContextThink( &CTFProjectile_SpellTransposeTeleport::RecordPosThink, gpGlobals->curtime, "RecordThink" );
#endif
	}

	// FIX
	virtual int			GetWeaponID( void ) const			{ return TF_PROJECTILE_SPELL; }
	virtual float		GetDamageRadius()	const			{ return 5.0f; }
	virtual int			GetCustomDamageType() const OVERRIDE { return TF_DMG_CUSTOM_SPELL_TELEPORT; }
	virtual bool		IsDeflectable() OVERRIDE { return false; }

	virtual unsigned int PhysicsSolidMaskForEntity( void ) const
	{
		return BaseClass::PhysicsSolidMaskForEntity() | CONTENTS_PLAYERCLIP;
	}

#ifdef GAME_DLL
	// The projectile itself keeps its normal flight. This box only asks
	// whether a 32x32x36 axis-aligned hull could have come along.
	bool SweepTeleportCheckBox( void )
	{
		if ( m_bTeleportExploded )
			return true;

		const Vector vecEnd = GetAbsOrigin();
		if ( !m_bTeleportCheckHasPos )
		{
			m_vecTeleportCheckPos = vecEnd;
			m_bTeleportCheckHasPos = true;
			return false;
		}

		// Enemy players along the flight. The world sweep below does not see them.
		{
			class CTraceFilterTeleportEnemy : public CTraceFilterSimple
			{
			public:
				CTraceFilterTeleportEnemy( const IHandleEntity *passentity, int iTeam )
					: CTraceFilterSimple( passentity, COLLISION_GROUP_NONE ), m_iTeam( iTeam ) {}

				virtual bool ShouldHitEntity( IHandleEntity *pServerEntity, int contentsMask ) OVERRIDE
				{
					CBaseEntity *pEntity = EntityFromEntityHandle( pServerEntity );
					if ( !pEntity || !pEntity->IsPlayer() || !pEntity->IsAlive() )
						return false;
					return pEntity->GetTeamNumber() != m_iTeam;
				}

				int m_iTeam;
			};

			CTraceFilterTeleportEnemy filterEnemy( this, GetTeamNumber() );
			trace_t trPlayer;
			const Vector vecMins( -8.f, -8.f, -8.f );
			const Vector vecMaxs( 8.f, 8.f, 8.f );
			UTIL_TraceHull( m_vecTeleportCheckPos, vecEnd, vecMins, vecMaxs, MASK_PLAYERSOLID, &filterEnemy, &trPlayer );
			if ( trPlayer.m_pEnt && trPlayer.m_pEnt->IsPlayer() )
			{
				Explode( &trPlayer, GetDamageType() );
				return true;
			}
		}

		// 32 x 32 x 36. The bottom face sits on the projectile, which is also
		// where her feet land, so the clear space and the teleport match.
		const Vector vecMins( -16.f, -16.f, 0.f );
		const Vector vecMaxs( 16.f, 16.f, 36.f );

		unsigned int nMask = MASK_PLAYERSOLID_BRUSHONLY;
		if ( GetTeamNumber() == TF_TEAM_RED )
			nMask |= CONTENTS_BLUETEAM;
		else if ( GetTeamNumber() == TF_TEAM_BLUE )
			nMask |= CONTENTS_REDTEAM;

		trace_t tr;
		CTraceFilterWorldOnly filter;
		UTIL_TraceHull( m_vecTeleportCheckPos, vecEnd, vecMins, vecMaxs, nMask, &filter, &tr );

		if ( !tr.DidHit() && !tr.startsolid )
		{
			m_vecTeleportCheckPos = vecEnd;
			return false;
		}

		if ( tr.surface.flags & SURF_SKY )
		{
			if ( HitWithinCastWindow() )
				FizzleEarlyHit();
			else
				UTIL_Remove( this );
			return true;
		}

		if ( tr.startsolid )
		{
			tr.endpos = m_vecTeleportCheckPos;
			tr.fraction = 0.f;
			Vector vecDir = vecEnd - m_vecTeleportCheckPos;
			VectorNormalize( vecDir );
			tr.plane.normal = -vecDir;
		}

		Explode( &tr, GetDamageType() );
		return true;
	}

	bool HitWithinCastWindow( void ) const
	{
		return ( gpGlobals->curtime - m_flSpawnTime ) <= 0.104f;
	}

	// Too close. No teleport. Give back what the cast spent.
	void FizzleEarlyHit( void )
	{
		if ( m_bTeleportExploded )
			return;

		m_bTeleportExploded = true;

		CTFPlayer *pThrower = ToTFPlayer( GetThrower() );
		if ( !pThrower )
			pThrower = ToTFPlayer( GetOwnerEntity() );

		if ( pThrower )
		{
			if ( pThrower->IsPlayerClass( TF_CLASS_WITCH ) )
			{
				if ( m_flRefundMana > 0.f )
				{
					float flMeter = pThrower->m_Shared.GetSpyCloakMeter() + m_flRefundMana;
					if ( flMeter > 100.f )
						flMeter = 100.f;
					pThrower->m_Shared.SetSpyCloakMeter( flMeter );
					if ( flMeter > 0.f )
						pThrower->m_Shared.SetWitchManaExhausted( false );
				}
			}
			else
			{
				CTFSpellBook *pBook = dynamic_cast<CTFSpellBook *>( pThrower->Weapon_OwnsThisID( TF_WEAPON_SPELLBOOK ) );
				if ( pBook )
					pBook->m_iSpellCharges = pBook->m_iSpellCharges + 1;
			}

			pThrower->EmitSound( "Player.DenyWeaponSelection" );
		}

		UTIL_Remove( this );
	}

	virtual void Explode( trace_t *pTrace, int bitsDamageType ) OVERRIDE
	{
		if ( m_bTeleportExploded )
			return;

		// A body in the way is a real cast. Only a wall inside the window fizzles.
		CTFPlayer *pHit = ToTFPlayer( pTrace->m_pEnt );
		const bool bEnemy = pHit && pHit->IsAlive() && pHit->GetTeamNumber() != GetTeamNumber();
		if ( !bEnemy && HitWithinCastWindow() )
		{
			FizzleEarlyHit();
			return;
		}

		m_bTeleportExploded = true;
		BaseClass::Explode( pTrace, bitsDamageType );
	}

	void RecordPosThink( void )
	{
		if ( SweepTeleportCheckBox() )
			return;

		m_vecTrailingPos.AddToTail( GetAbsOrigin() );

		// Only retain 5 positions
		if ( m_vecTrailingPos.Count() > 5 )
		{
			m_vecTrailingPos.Remove( 0 );
		}

		SetContextThink( &CTFProjectile_SpellTransposeTeleport::RecordPosThink, gpGlobals->curtime + 0.05f, "RecordThink" );
	}

	bool DuckHullFits( CTFPlayer *pPlayer, const Vector &vecOrigin, unsigned int nMask, ITraceFilter *pFilter )
	{
		trace_t tr;
		UTIL_TraceHull( vecOrigin, vecOrigin, VEC_DUCK_HULL_MIN_SCALED( pPlayer ), VEC_DUCK_HULL_MAX_SCALED( pPlayer ), nMask, pFilter, &tr );
		return !tr.startsolid && !tr.allsolid;
	}

	// The check box already hit. Put her where a crouched hull fits, or on the
	// impact itself if nothing larger is clear.
	bool FindTeleportDestination( CTFPlayer *pThrower, const trace_t *pTrace, Vector *pOut )
	{
		unsigned int nMask = pThrower->GetTeamNumber() == TF_TEAM_RED ? CONTENTS_BLUETEAM : CONTENTS_REDTEAM;
		nMask |= MASK_PLAYERSOLID;
		CTraceFilterIgnoreTeammates filter( this, COLLISION_GROUP_PLAYER_MOVEMENT, GetTeamNumber() );

		Vector vecImpact = pTrace->endpos;
		if ( pTrace->fraction < 1.0f )
			vecImpact += pTrace->plane.normal * 4.0f;

		// The check hull's bottom is the projectile origin, and that is her feet.
		const Vector vecFeet = vecImpact;

		CUtlVector< Vector > candidates;
		candidates.AddToTail( vecFeet );

		Vector vecBack = pTrace->plane.normal;
		if ( vecBack.LengthSqr() < 0.01f )
			vecBack = m_vecTeleportCheckPos - vecImpact;
		VectorNormalize( vecBack );
		for ( int i = 1; i <= 8; ++i )
			candidates.AddToTail( vecFeet + vecBack * ( i * 8.0f ) );

		FOR_EACH_VEC_BACK( m_vecTrailingPos, i )
			candidates.AddToTail( m_vecTrailingPos[i] );

		FOR_EACH_VEC( candidates, i )
		{
			if ( DuckHullFits( pThrower, candidates[i], nMask, &filter ) )
			{
				*pOut = candidates[i];
				return true;
			}
		}

		*pOut = vecFeet;
		return true;
	}

	void SnapTeleportCrouch( CTFPlayer *pPlayer )
	{
		// Arriving crouched. If she is not holding crouch, movement stands her
		// back up unless the ceiling or a wall is in the way.
		pPlayer->AddFlag( FL_DUCKING );
		pPlayer->m_Local.m_bDucked = true;
		pPlayer->m_Local.m_bDucking = false;
		pPlayer->m_Local.m_bInDuckJump = false;
		pPlayer->m_Local.m_flDucktime = 1000.0f;
		pPlayer->m_Local.m_flDuckJumpTime = 0.0f;
		pPlayer->m_Local.m_flJumpTime = 0.0f;
		pPlayer->SetViewOffset( VEC_DUCK_VIEW_SCALED( pPlayer ) );
		pPlayer->SetCollisionBounds( VEC_DUCK_HULL_MIN_SCALED( pPlayer ), VEC_DUCK_HULL_MAX_SCALED( pPlayer ) );
	}

	virtual bool InitialExplodeEffects( CTFPlayer *pThrower, const trace_t *pTrace ) OVERRIDE
	{
		if ( !pThrower->IsAlive() )
			return false;

		// Grant a small amount of health
		pThrower->TakeHealth( 30, DMG_GENERIC );

		CTFPlayer *pHit = ToTFPlayer( pTrace->m_pEnt );
		if ( pHit && pHit->IsAlive() && pHit != pThrower && pHit->GetTeamNumber() != pThrower->GetTeamNumber() )
		{
			CTakeDamageInfo info;
			info.SetAttacker( pThrower );
			info.SetInflictor( this );
			info.SetWeapon( GetLauncher() );
			info.SetDamage( 50.f );
			info.SetDamageCustom( GetCustomDamageType() );
			info.SetDamagePosition( pHit->WorldSpaceCenter() );
			info.SetDamageType( DMG_BLAST );
			pHit->TakeDamage( info );

			if ( pHit->IsAlive() )
			{
				WitchSwapPlacesWithEnemy( pThrower, pHit );
				return true;
			}
		}

		Vector vecDest;
		FindTeleportDestination( pThrower, pTrace, &vecDest );

		const Vector vecOrigin = pThrower->GetAbsOrigin();
		CPVSFilter pvsFilter( vecOrigin );
		TE_TFParticleEffect( pvsFilter, 0.0, GetExplodeEffectParticle(), vecOrigin, vec3_angle );

		Vector vecStop( vec3_origin );
		pThrower->Teleport( &vecDest, &pThrower->GetAbsAngles(), &vecStop );
		pThrower->SetGroundEntity( NULL );
		SnapTeleportCrouch( pThrower );

		pThrower->SetFOV( pThrower, 0, 0.3f, 120 );

		color32 fadeColor = {255,255,255,100};
		UTIL_ScreenFade( pThrower, fadeColor, 0.25, 0.4, FFADE_IN );

		if ( TFGameRules() )
		{
			TFGameRules()->HaveAllPlayersSpeakConceptIfAllowed( MP_CONCEPT_PLAYER_SPELL_TELEPORT, ( pThrower->GetTeamNumber() == TF_TEAM_RED ) ? TF_TEAM_BLUE : TF_TEAM_RED );
		}

		return true;
	}
	virtual void ExplodeEffectOnTarget( CTFPlayer *pThrower, CTFPlayer *pTarget, CBaseCombatCharacter *pBaseTarget )
	{
		// ...
	}
	virtual const char *GetExplodeEffectParticle() const	{ return "eyeboss_tp_player"; }
	virtual const char *GetExplodeEffectSound()	const	{ return "Building_Teleporter.Ready"; }
#endif

#ifdef CLIENT_DLL
	virtual const char*			GetTrailParticleName( void ) { return GetTeamNumber() == TF_TEAM_RED ? "spell_teleport_red" : "spell_teleport_blue"; }
#endif

private:
#ifdef GAME_DLL
	CUtlVector< Vector > m_vecTrailingPos;
	Vector m_vecTeleportCheckPos;
	bool m_bTeleportCheckHasPos;
	bool m_bTeleportExploded;
	float m_flSpawnTime;
	float m_flRefundMana;
#endif
};

// Spawn Boss
IMPLEMENT_NETWORKCLASS_ALIASED( TFProjectile_SpellTransposeTeleport, SpellTransposeTeleport )
	BEGIN_NETWORK_TABLE( CTFProjectile_SpellTransposeTeleport, SpellTransposeTeleport )
	END_NETWORK_TABLE()

	LINK_ENTITY_TO_CLASS( tf_projectile_spelltransposeteleport, CTFProjectile_SpellTransposeTeleport );
PRECACHE_WEAPON_REGISTER( tf_projectile_spelltransposeteleport );

#ifdef GAME_DLL
void RemoveAll2013HalloweenTeleportSpellsInMidFlight( void )
{
	CBaseEntity *pTeleport = NULL;
	while ( ( pTeleport = gEntList.FindEntityByClassname( pTeleport, "tf_projectile_spelltransposeteleport" ) ) != NULL )
	{
		UTIL_Remove( pTeleport );
	}
}
#endif

// *************************************************************************************************************************
class CTFProjectile_SpellLightningOrb : public CTFProjectile_SpellFireball
{
public:
	DECLARE_CLASS( CTFProjectile_SpellLightningOrb, CTFProjectile_SpellFireball );
	DECLARE_NETWORKCLASS();

#ifdef GAME_DLL
	float m_flSelfDamageTime;
#endif

	~CTFProjectile_SpellLightningOrb()
	{
#ifdef CLIENT_DLL
		if ( m_pTrailParticle )
		{
			ParticleProp()->StopEmissionAndDestroyImmediately( m_pTrailParticle );
			m_pTrailParticle = NULL;
		}
#endif // CLIENT_DLL
	}

#ifdef GAME_DLL

	virtual void Spawn() OVERRIDE
	{
		// Owner is set before DispatchSpawn. Read it first in case the base spawn clears it.
		CTFPlayer *pOwner = ToTFPlayer( GetOwnerEntity() );
		const float flLife = 5.f * GetWitchSpellDurationScale( pOwner );

		BaseClass::Spawn();

		// We dont want to collide with anything but the world
		SetSolid( SOLID_NONE );

		SetExplodeParticleName( GetTeamNumber() == TF_TEAM_BLUE ? "drg_cow_explosioncore_charged_blue" : "drg_cow_explosioncore_charged" );
		m_flSelfDamageTime = gpGlobals->curtime + 0.5f;
		SetContextThink( &CTFProjectile_SpellLightningOrb::ZapThink, gpGlobals->curtime + 0.25f, "ZapThink" );
		SetContextThink( &CTFProjectile_SpellLightningOrb::VortexThink, gpGlobals->curtime + 0.2f, "VortexThink" );
		SetContextThink( &CTFProjectile_SpellLightningOrb::ExplodeAndRemove, gpGlobals->curtime + flLife, "ExplodeAndRemoveThink" );
		SetDamage( 20.f );
	}

	virtual const char *GetProjectileModelName( void ) { return ""; } // We dont have a model by default, and that's OK

	virtual float		GetDamageRadius()	const			{ return 200.f; }
	virtual int			GetCustomDamageType() const OVERRIDE { return TF_DMG_CUSTOM_SPELL_LIGHTNING; }

	virtual void RocketTouch( CBaseEntity *pOther ) OVERRIDE
	{
		Assert( pOther );
		if ( !pOther || !pOther->IsSolid() || pOther->IsSolidFlagSet( FSOLID_VOLUME_CONTENTS ) || pOther->IsFuncLOD() )
			return;

		const trace_t *pTrace = &CBaseEntity::GetTouchTrace();
		// Bounce off the world
		if ( pOther->IsWorld() )
		{
			Vector vIntoSurface = pTrace->plane.normal * pTrace->plane.normal.Dot( GetAbsVelocity() );
			SetAbsVelocity( GetAbsVelocity() + ( -1.5f * vIntoSurface ) );
			return;
		}

		// Handle hitting skybox (disappear).
		if ( pTrace->surface.flags & SURF_SKY )
		{
			UTIL_Remove( this );
			return;
		}

		// pass through ladders
		if( pTrace->surface.flags & CONTENTS_LADDER )
			return;

		if ( !ShouldTouchNonWorldSolid( pOther, pTrace ) )
			return;

		if ( pOther->IsPlayer() )
			return;

		// Spell ends when we run into something
		ExplodeAndRemove();
		return;
	}
	
	virtual bool InitialExplodeEffects( CTFPlayer *pThrower, const trace_t *pTrace ) OVERRIDE
	{
		Zap( 16 );

		return true;
	}

	virtual const char *GetExplodeEffectSound()	const		{ return "Halloween.spell_lightning_impact"; }
	virtual void ExplodeEffectOnTarget( CTFPlayer *pThrower, CTFPlayer *pTarget, CBaseCombatCharacter *pBaseTarget ) OVERRIDE
	{}

	void ExplodeAndRemove()
	{
		// Particle
		if ( GetExplodeEffectParticle() )
		{	
			CPVSFilter filter( GetAbsOrigin() );
			TE_TFParticleEffect( filter, 0.0, GetExplodeEffectParticle(), GetAbsOrigin(), vec3_angle );

			EmitSound( filter, entindex(), GetExplodeEffectSound() );
		}

		// Go out with a bang
		Zap( 16 );
			
		SetContextThink( &CBaseGrenade::SUB_Remove, gpGlobals->curtime, "RemoveThink" );
		return;
	}

	void ZapThink()
	{
		Zap( 2 );
		SetContextThink( &CTFProjectile_SpellLightningOrb::ZapThink, gpGlobals->curtime + RandomFloat( 0.25f, 0.35f ), "ZapThink" );
	}

	void Zap( int nNumToZap )
	{
		CBaseEntity *pOwner = GetOwnerEntity();

		if ( !pOwner )
			return;
		
		CTakeDamageInfo info;
		info.SetAttacker( pOwner );
		info.SetInflictor( this ); 
		info.SetWeapon( GetLauncher() );
		info.SetDamage( GetDamage() );
		info.SetDamageCustom( GetCustomDamageType() );
		info.SetDamagePosition( GetAbsOrigin() );
		info.SetDamageType( DMG_BURN );

		CBaseEntity *pListOfEntities[5];
		int iEntities = UTIL_EntitiesInSphere( pListOfEntities, 5, GetAbsOrigin(), GetDamageRadius(), FL_CLIENT | FL_FAKECLIENT | FL_NPC );

		// Shuffle the list
		for( int i = iEntities - 1; i > 0; --i )
		{
			V_swap( pListOfEntities[i], pListOfEntities[ RandomInt( 0, i ) ] );
		}

		// Zap as many targets as we're told to, if we can
		int nHits = 0;
		for ( int i = 0; i < iEntities && nHits < nNumToZap; ++i )
		{
			CBaseEntity* pTarget = pListOfEntities[i];

			if ( !pTarget )
				continue;

			if ( !pTarget->IsAlive() )
				continue;

			const bool bCaster = ( pTarget == pOwner );
			// The orb spawns on the caster. It can hit them only after it has left.
			if ( bCaster )
			{
				if ( gpGlobals->curtime < m_flSelfDamageTime )
					continue;
			}
			else if ( pOwner->InSameTeam( pTarget ) )
			{
				continue;
			}

			if ( bCaster )
			{
				trace_t selfTrace;
				UTIL_TraceLine( GetAbsOrigin(), pTarget->WorldSpaceCenter(), MASK_SOLID_BRUSHONLY, this, COLLISION_GROUP_NONE, &selfTrace );
				if ( selfTrace.fraction < 1.f && !selfTrace.startsolid )
					continue;
			}
			else if ( !FVisible( pTarget, MASK_OPAQUE ) )
			{
				continue;
			}

			CTFPlayer *pTFPlayer = ToTFPlayer( pTarget );
			if ( pTFPlayer )
			{
				if ( pTFPlayer->m_Shared.InCond( TF_COND_PHASE ) || pTFPlayer->m_Shared.InCond( TF_COND_PASSTIME_INTERCEPTION ) )
					continue;

				if ( pTFPlayer->m_Shared.IsInvulnerable() )
					continue;
			}

			trace_t trace;
			if ( !bCaster )
			{
				CTraceFilterIgnoreTeammates tracefilter( this, COLLISION_GROUP_NONE, GetTeamNumber() );
				UTIL_TraceLine( GetAbsOrigin(), pTarget->GetAbsOrigin(), ( MASK_SHOT & ~( CONTENTS_HITBOX ) ), &tracefilter, &trace );
				if ( trace.DidHitWorld() )
					continue;
			}
			else
			{
				// The teammate filter ignores the caster, so that trace hits the world behind them.
				UTIL_TraceLine( GetAbsOrigin(), pTarget->WorldSpaceCenter(), MASK_SHOT & ~( CONTENTS_HITBOX ), this, COLLISION_GROUP_NONE, &trace );
			}

			// Shoot a beam at them
			CPVSFilter filter( pTarget->WorldSpaceCenter() );
			Vector vStart = WorldSpaceCenter();
			Vector vEnd = pTarget->EyePosition();
			const char *pszHitEffect = GetTeamNumber() == TF_TEAM_BLUE ? "spell_lightningball_hit_blue" : "spell_lightningball_hit_red";
			te_tf_particle_effects_control_point_t controlPoint = { PATTACH_ABSORIGIN, vEnd };
			TE_TFParticleEffectComplex( filter, 0.0f, pszHitEffect, vStart, QAngle( 0, 0, 0 ), NULL, &controlPoint, pTFPlayer, PATTACH_CUSTOMORIGIN );

			// Hurt 'em.
			Vector dir;
			AngleVectors( GetAbsAngles(), &dir );
			pTarget->DispatchTraceAttack( info, dir, &trace );
			ApplyMultiDamage();

			++nHits;
		}

		// We zapped someone.  Play a sound
		if ( nHits > 0 )
		{
			pOwner->EmitSound( "TFPlayer.MedicChargedDeath" );

			if ( TFGameRules() )
			{
				CTFPlayer *pThrower = ToTFPlayer( GetOwnerEntity() );
				if ( pThrower )
				{
					TFGameRules()->HaveAllPlayersSpeakConceptIfAllowed( MP_CONCEPT_PLAYER_SPELL_LIGHTNING_BALL, ( pThrower->GetTeamNumber() == TF_TEAM_RED ) ? TF_TEAM_BLUE : TF_TEAM_RED );
				}
			}
		}
	}

	void VortexThink( void )
	{
		const int nMaxEnts = 32;

		Vector vecPos = GetAbsOrigin();
		CBaseEntity	*pObjects[ nMaxEnts ];
		int nCount = UTIL_EntitiesInSphere( pObjects, nMaxEnts, vecPos, GetDamageRadius(), FL_CLIENT | FL_NPC );

		// NDebugOverlay::Sphere( vecPos, GetDamageRadius(), 0, 255, 0, false, 0.35f );

		// Iterate through sphere's contents
		for ( int i = 0; i < nCount; i++ )
		{
			CBaseCombatCharacter *pEntity = pObjects[i]->MyCombatCharacterPointer();
			if ( !pEntity )
				continue;

			if ( InSameTeam( pEntity ) )
				continue;

			if ( !FVisible( pEntity, MASK_OPAQUE ) )
				continue;

 			// Draw player toward us
			Vector vecSourcePos = pEntity->GetAbsOrigin();
			Vector vecTargetPos = GetAbsOrigin();
			Vector vecVelocity = ( vecTargetPos - vecSourcePos ) * 2.f;
			vecVelocity.z += 50.f;

			if ( pEntity->GetFlags() & FL_ONGROUND )
			{
				vecVelocity.z += 150.f;
				pEntity->SetGroundEntity( NULL );
				pEntity->SetGroundChangeTime( gpGlobals->curtime + 0.5f );
			}

			pEntity->Teleport( NULL, NULL, &vecVelocity );
		}

		SetContextThink( &CTFProjectile_SpellLightningOrb::VortexThink, gpGlobals->curtime + 0.2f, "VortexThink" );
		return;
	}
#endif

#ifdef CLIENT_DLL
	virtual const char *GetTrailParticleName( void )		{ return NULL; } // CRUTGUN!
	virtual void CreateTrails( void )
	{
		BaseClass::CreateTrails();

		if ( !m_pTrailParticle )
		{
			m_pTrailParticle = ParticleProp()->Create( ( GetTeamNumber() == TF_TEAM_BLUE ? "spell_lightningball_parent_blue" : "spell_lightningball_parent_red" ), PATTACH_ABSORIGIN_FOLLOW );
		}
	}

private:
	CNewParticleEffect *m_pTrailParticle;
#endif // CLIENT_DLL
};

// Lightning ball
IMPLEMENT_NETWORKCLASS_ALIASED( TFProjectile_SpellLightningOrb, DT_TFProjectile_SpellLightningOrb )
	BEGIN_NETWORK_TABLE( CTFProjectile_SpellLightningOrb, DT_TFProjectile_SpellLightningOrb )
	END_NETWORK_TABLE()

LINK_ENTITY_TO_CLASS( tf_projectile_lightningorb, CTFProjectile_SpellLightningOrb );
PRECACHE_WEAPON_REGISTER( tf_projectile_lightningorb);


#ifdef CLIENT_DLL
	#define CTFHellZap C_TFHellZap
#endif

#ifdef GAME_DLL
	#include "tf_obj_dispenser.h"
	#include "particle_parse.h"
	#include "tf_fx.h"
#endif

class CTFHellZap : public CBaseEntity 
{
	DECLARE_CLASS( CTFHellZap, CBaseEntity )
	DECLARE_NETWORKCLASS();
	DECLARE_DATADESC();
public:
	CTFHellZap()
#ifdef GAME_DLL
		: m_eType( ZAP_ON_TOUCH )
#endif
	{}
#ifdef GAME_DLL

	enum EZapperType
	{
		ZAP_ON_TOUCH,
		ZAP_ON_TEST,
	};

	virtual void Spawn()
	{
		m_bEnabled = true;

		if ( m_iszCustomTouchTrigger != NULL_STRING )
		{
			m_hTouchTrigger = dynamic_cast<CDispenserTouchTrigger *> ( gEntList.FindEntityByName( NULL, m_iszCustomTouchTrigger ) );

			if ( m_hTouchTrigger.Get() != NULL )
			{
				Assert( m_hTouchTrigger->GetOwnerEntity() == NULL );
				m_hTouchTrigger->SetOwnerEntity( this );	//owned
			}
		}
	}

	void ZapAllTouching()
	{
		FOR_EACH_VEC_BACK( m_vecZapTargets, i )
		{
			CBaseEntity* pZapTarget = m_vecZapTargets[i].Get();
			// Remove targets that have disappeared
			if ( !pZapTarget )
			{
				m_vecZapTargets.Remove( i );
				continue;
			}

			// Shoot a beam at them
			CPVSFilter filter( pZapTarget->WorldSpaceCenter() );
			Vector vStart = WorldSpaceCenter();
			Vector vEnd = pZapTarget->WorldSpaceCenter();
			te_tf_particle_effects_control_point_t controlPoint = { PATTACH_CUSTOMORIGIN, vEnd };
			TE_TFParticleEffectComplex( filter, 0.0f, m_iszParticleName.ToCStr(), vStart, QAngle( 0, 0, 0 ), NULL, &controlPoint, this, PATTACH_CUSTOMORIGIN );
		}
	}

	void ZapThink()
	{
		ZapAllTouching();

		// Keep zapping if we have targets
		if ( m_vecZapTargets.Count() )
		{
			SetContextThink( &CTFHellZap::ZapThink, gpGlobals->curtime + 0.25f, "ZapThink" );
		}
	}

	virtual void StartTouch( CBaseEntity *pEntity )
	{
		m_vecZapTargets.AddToTail( pEntity );

		if ( m_eType == ZAP_ON_TOUCH )
		{
			SetContextThink( &CTFHellZap::ZapThink, gpGlobals->curtime, "ZapThink" );
		}
	}

	virtual void EndTouch( CBaseEntity *pEntity )
	{
		int nIndex = m_vecZapTargets.Find( pEntity );
		if( nIndex != m_vecZapTargets.InvalidIndex() )
		{
			m_vecZapTargets.Remove( nIndex );
		}

		// No more targets.  Stop thinking!
		if ( m_vecZapTargets.Count() == 0 && m_eType == ZAP_ON_TOUCH )
		{
			SetContextThink( NULL, 0, "ZapThink" );
		}
	}

	void InputEnable( inputdata_t &inputdata )
	{
		m_bEnabled = true;

		if ( m_vecZapTargets.Count() > 0 && m_eType == ZAP_ON_TOUCH )
		{
			SetContextThink( &CTFHellZap::ZapThink, gpGlobals->curtime, "ZapThink" );
		}
	}

	void InputDisable( inputdata_t &inputdata )
	{
		m_bEnabled = false;
		SetContextThink( NULL, 0, "ZapThink" );
	}

	void InputZapAllTouching( inputdata_t &inputdata )
	{
		ZapAllTouching();
	}
private:

	EZapperType m_eType;
	bool	m_bEnabled;
	EHANDLE m_hTouchTrigger;
	string_t m_iszCustomTouchTrigger;
	string_t m_iszParticleName;
	CUtlVector< EHANDLE > m_vecZapTargets;
#endif
};


BEGIN_DATADESC( CTFHellZap )
#ifdef GAME_DLL
 	DEFINE_INPUTFUNC( FIELD_VOID, "Enable", InputEnable ),
	DEFINE_INPUTFUNC( FIELD_VOID, "Disable", InputDisable ),
	DEFINE_INPUTFUNC( FIELD_VOID, "ZapTouching", InputZapAllTouching ),

	DEFINE_KEYFIELD( m_iszCustomTouchTrigger, FIELD_STRING, "touch_trigger" ),
	DEFINE_KEYFIELD( m_iszParticleName, FIELD_STRING, "ParticleEffect" ),
	DEFINE_KEYFIELD( m_eType, FIELD_INTEGER, "ZapperType" ),
#endif
END_DATADESC()

LINK_ENTITY_TO_CLASS( halloween_zapper, CTFHellZap );
IMPLEMENT_NETWORKCLASS_ALIASED( TFHellZap, DT_TFHellZap )

BEGIN_NETWORK_TABLE( CTFHellZap, DT_TFHellZap )
END_NETWORK_TABLE()


//*******************************************************************************************************************************************************
// Kart Spells
//*******************************************************************************************************************************************************
class CTFProjectile_SpellKartOrb: public CTFProjectile_SpellFireball
{
public:
	DECLARE_CLASS( CTFProjectile_SpellKartOrb, CTFProjectile_SpellFireball );
	DECLARE_NETWORKCLASS();

#ifdef GAME_DLL
	virtual void Spawn() OVERRIDE
	{
		BaseClass::Spawn();
		SetContextThink( &CTFProjectile_SpellKartOrb::ExplodeAndRemove, gpGlobals->curtime + tf_halloween_kart_rocketspell_lifetime.GetFloat(), "ExplodeAndRemoveThink" );
		SetContextThink( &CTFProjectile_SpellKartOrb::MoveChecking, gpGlobals->curtime + 0.05f, "MoveCheckingThink" );

		SetModel( SPELL_BOXING_GLOVE );
		SetModelScale( 2.5f );

		Vector mins( -20, -20, 0 );
		Vector maxs( 20, 20, 20 );
		UTIL_SetSize( this, mins, maxs );
	}

	virtual void RocketTouch( CBaseEntity *pOther ) OVERRIDE
	{
		Assert( pOther );
		if ( !pOther || !pOther->IsSolid() || pOther->IsSolidFlagSet( FSOLID_VOLUME_CONTENTS ) || pOther->IsFuncLOD() )
			return;

		// Handle hitting skybox (disappear).
		const trace_t *pTrace = &CBaseEntity::GetTouchTrace();
		if ( pTrace->surface.flags & SURF_SKY )
		{
			UTIL_Remove( this );
			return;
		}

		// Bounce off the world
		if ( pOther->IsWorld() )
		{
			Vector vOld = GetAbsVelocity();
			//float flSpeed = vOld.Length();
			Vector vNew = ( -2.0f * pTrace->plane.normal.Dot( vOld ) * pTrace->plane.normal + vOld );
			vNew.NormalizeInPlace();
			vNew *= tf_halloween_kart_rocketspell_speed.GetFloat();
			SetAbsVelocity( vNew );
			return;
		}

		// pass through ladders
		if ( pTrace->surface.flags & CONTENTS_LADDER )
			return;

		if ( !ShouldTouchNonWorldSolid( pOther, pTrace ) )
			return;

		if ( pOther->IsPlayer() )
			ExplodeAndRemove();

		// Spell ends when we run into something
		//ExplodeAndRemove();
		return;
	}

	void MoveChecking ()
	{
		// do a short trace down, if nothing is there, add a bit of downward velocity
		trace_t pTrace;
		Vector vecSpot = GetAbsOrigin() ;
		UTIL_TraceLine( vecSpot, vecSpot - Vector(0, 0, 32), MASK_SOLID, this, COLLISION_GROUP_NONE, &pTrace );

		if ( pTrace.fraction >= 1.0  )
		{
			// Start moving down
			SetAbsVelocity( GetAbsVelocity() - Vector( 0, 0, 128 ) );
		}
		
		SetContextThink( &CTFProjectile_SpellKartOrb::MoveChecking, gpGlobals->curtime + 0.05f, "MoveCheckingThink" );
	}

	void ExplodeAndRemove()
	{
		// Handle hitting skybox (disappear).
		const trace_t *pTrace = &CBaseEntity::GetTouchTrace();

		if ( pTrace->surface.flags & SURF_SKY )
		{
			UTIL_Remove( this );
			return;
		}

		// pass through ladders
		if ( pTrace->surface.flags & CONTENTS_LADDER )
			return;

		Explode( pTrace );

		UTIL_Remove( this );
	}

	// We dont deal actual damage, just Car damage
	virtual void Explode( const trace_t *pTrace )
	{
		SetModelName( NULL_STRING );//invisible
		AddSolidFlags( FSOLID_NOT_SOLID );

		m_takedamage = DAMAGE_NO;

		// Pull out of the wall a bit.
		if ( pTrace->fraction != 1.0 )
		{
			SetAbsOrigin( pTrace->endpos + ( pTrace->plane.normal * 1.0f ) );
		}

		CTFPlayer *pThrower = ToTFPlayer( GetOwnerEntity() );
		if ( pThrower )
		{
			const Vector &vecOrigin = GetAbsOrigin();

			// Any effects from the initial explosion
			if ( InitialExplodeEffects( pThrower, pTrace ) )
			{
				// Particle
				if ( GetExplodeEffectParticle() )
				{
					CPVSFilter filter( vecOrigin );
					TE_TFParticleEffect( filter, 0.0, GetExplodeEffectParticle(), vecOrigin, vec3_angle );
				}

				// Sounds
				if ( GetExplodeEffectSound() )
				{
					EmitSound( GetExplodeEffectSound() );
				}

				// Treat this trace exactly like radius damage
				CTraceFilterIgnorePlayers traceFilter( pThrower, COLLISION_GROUP_PROJECTILE );

				// Splash pee on everyone nearby.
				CBaseEntity *pListOfEntities[MAX_PLAYERS_ARRAY_SAFE];
				int iEntities = UTIL_EntitiesInSphere( pListOfEntities, ARRAYSIZE( pListOfEntities ), vecOrigin, GetDamageRadius(), FL_CLIENT | FL_FAKECLIENT | FL_NPC );
				for ( int i = 0; i < iEntities; ++i )
				{
					CBaseCombatCharacter *pBasePlayer = NULL;
					CTFPlayer *pPlayer = ToTFPlayer( pListOfEntities[i] );
					if ( !pPlayer )
					{
						pBasePlayer = dynamic_cast<CBaseCombatCharacter*>( pListOfEntities[i] );
					}
					else
					{
						pBasePlayer = pPlayer;
					}

					if ( !pBasePlayer || !pPlayer || !pPlayer->IsAlive() || InSameTeam(pPlayer) )
						continue;

					// Do a quick trace to see if there's any geometry in the way.
					trace_t trace;
					UTIL_TraceLine( vecOrigin, pPlayer->WorldSpaceCenter(), ( MASK_SHOT & ~( CONTENTS_HITBOX ) ), &traceFilter, &trace );
					//debugoverlay->AddLineOverlay( vecOrigin, pPlayer->WorldSpaceCenter(), 255, 0, 0, false, 10 );
					if ( trace.DidHitWorld() )
						continue;

					// Effects on the individual players
					//ExplodeEffectOnTarget( pThrower, pPlayer, pBasePlayer );

					// Apply Car Damage and a force
					Vector vecDir = pPlayer->WorldSpaceCenter() - GetAbsOrigin();
					vecDir.NormalizeInPlace();
					Vector vecForward, vecRight, vecUp;
					AngleVectors( pPlayer->GetAnimRenderAngles(), &vecForward, &vecRight, &vecUp );
					vecDir += ( vecUp * 0.5f );
					pPlayer->AddHalloweenKartPushEvent( pThrower, this, pThrower->GetEntityForLoadoutSlot( LOADOUT_POSITION_ACTION ), vecDir * tf_halloween_kart_rocketspell_force.GetFloat(), 50.0f );
				}
			}
			else
			{
				pThrower->EmitSound( "Player.DenyWeaponSelection" );
			}
		}
	}

	virtual const char *GetExplodeEffectParticle() const	{ return "ExplosionCore_MidAir"; }
#endif

#ifdef CLIENT_DLL
	virtual const char *GetTrailParticleName( void )
	{
		return "halloween_rockettrail";
	}
#endif
};

// Kart Spell Orbs
IMPLEMENT_NETWORKCLASS_ALIASED( TFProjectile_SpellKartOrb, DT_TFProjectile_SpellKartOrb )
BEGIN_NETWORK_TABLE( CTFProjectile_SpellKartOrb, DT_TFProjectile_SpellKartOrb )
END_NETWORK_TABLE()

LINK_ENTITY_TO_CLASS( tf_projectile_spellkartorb, CTFProjectile_SpellKartOrb );
PRECACHE_WEAPON_REGISTER( tf_projectile_spellkartorb );

class CTFProjectile_SpellKartBats : public CTFProjectile_SpellBats
{
public:
	DECLARE_CLASS( CTFProjectile_SpellKartBats, CTFProjectile_SpellBats );
	DECLARE_NETWORKCLASS();

#ifdef GAME_DLL
	virtual void ApplyBlastDamage( CTFPlayer *pThrower, Vector vecOrigin )
	{
		
	}

	virtual void ExplodeEffectOnTarget( CTFPlayer *pThrower, CTFPlayer *pTarget, CBaseCombatCharacter *pBaseTarget )
	{
		if ( pBaseTarget->GetTeamNumber() == GetTeamNumber() )
			return;

		if ( !pTarget )
			return;

		if ( pTarget->m_Shared.IsInvulnerable() )
			return;

		if ( pTarget->m_Shared.InCond( TF_COND_PHASE ) || pTarget->m_Shared.InCond( TF_COND_PASSTIME_INTERCEPTION ) )
			return;

		// Stun the target
		pTarget->m_Shared.StunPlayer( 0.5, 0.5, TF_STUN_MOVEMENT, pThrower );

		Vector vecDir = pBaseTarget->WorldSpaceCenter() - GetAbsOrigin();
		VectorNormalize( vecDir );
		Vector vecForward, vecRight, vecUp;
		AngleVectors( pTarget->GetAnimRenderAngles(), &vecForward, &vecRight, &vecUp );
		vecDir += ( vecUp * 0.5f );

		if ( pTarget )
		{
			pTarget->AddHalloweenKartPushEvent( pThrower, this, pThrower->GetEntityForLoadoutSlot( LOADOUT_POSITION_ACTION ), vecDir * tf_halloween_kart_normal_speed.GetFloat() * 1.10f, 45.0f );

			const char* pszEffectName = GetTeamNumber() == TF_TEAM_RED ? "spell_batball_red" : "spell_batball_blue";
			DispatchParticleEffect( pszEffectName, PATTACH_ABSORIGIN_FOLLOW, pTarget );
		}
	}
#endif
};


IMPLEMENT_NETWORKCLASS_ALIASED( TFProjectile_SpellKartBats, DT_TFProjectile_SpellKartBats )
BEGIN_NETWORK_TABLE( CTFProjectile_SpellKartBats, DT_TFProjectile_SpellKartBats )
END_NETWORK_TABLE()

LINK_ENTITY_TO_CLASS( tf_projectile_spellkartbats, CTFProjectile_SpellKartBats );
PRECACHE_WEAPON_REGISTER( tf_projectile_spellkartbats );

//// *************************************************************************************************************************
//class CTFProjectile_SpellKartPumpkin : public CTFProjectile_SpellPumpkin
//{
//public:
//	DECLARE_CLASS( CTFProjectile_SpellKartPumpkin, CTFProjectile_SpellPumpkin );
//	DECLARE_NETWORKCLASS();
//
//#ifdef GAME_DLL
//	virtual bool InitialExplodeEffects( CTFPlayer *pThrower, const trace_t *pTrace ) OVERRIDE
//	{
//		// Spawn a pumkin bomb here
//		// Set the angles to what I want
//		QAngle angle( 0, RandomFloat( 0, 360 ), 0 );
//		CTFPumpkinBomb *pGrenade = static_cast<CTFPumpkinBomb*>( CBaseEntity::CreateNoSpawn( "tf_pumpkin_bomb", GetAbsOrigin(), angle, NULL ) );
//		if ( pGrenade )
//		{
//			pGrenade->SetInitParams( 0.60, 80.0f, 200.0f, GetTeamNumber(), 40.0f + RandomFloat( 0, 1.0f ) );
//			DispatchSpawn( pGrenade );
//			pGrenade->SetSpell( true );
//			pGrenade->TakeDamage( CTakeDamageInfo( pThrower, pThrower, 10.f, DMG_CRUSH ) );
//		}
//
//		if ( TFGameRules() )
//		{
//			TFGameRules()->HaveAllPlayersSpeakConceptIfAllowed( MP_CONCEPT_PLAYER_SPELL_MIRV, ( pThrower->GetTeamNumber() == TF_TEAM_RED ) ? TF_TEAM_BLUE : TF_TEAM_RED );
//		}
//
//		return true;
//	}
//#endif
//};
//
//IMPLEMENT_NETWORKCLASS_ALIASED( TFProjectile_SpellKartPumpkin, DT_TFProjectile_SpellKartPumpkin )
//BEGIN_NETWORK_TABLE( CTFProjectile_SpellKartPumpkin, DT_TFProjectile_SpellKartPumpkin )
//END_NETWORK_TABLE()
//
//LINK_ENTITY_TO_CLASS( tf_projectile_spellkartpumpkin, CTFProjectile_SpellKartPumpkin );
//PRECACHE_WEAPON_REGISTER( tf_projectile_spellkartpumpkin );
//
////*************
//// *************************************************************************************************************************
//class CTFProjectile_SpellKartMirv : public CTFProjectile_SpellMirv
//{
//public:
//	DECLARE_CLASS( CTFProjectile_SpellKartMirv, CTFProjectile_SpellMirv );
//	DECLARE_NETWORKCLASS();
//
//#ifdef GAME_DLL
//		
//	virtual bool InitialExplodeEffects( CTFPlayer *pThrower, const trace_t *pTrace ) OVERRIDE
//	{
//		// Spawn a tonne of extra grenades (mirv style)
//		CTFSpellBook *pSpellBook = dynamic_cast<CTFSpellBook*>( pThrower->GetEntityForLoadoutSlot( LOADOUT_POSITION_ACTION ) );
//		if ( !pSpellBook )
//			return false;
//
//		// Create bomblets
//		Vector offset = Vector( 0, -100, 400 );
//
//		for ( int i = 0; i < 6; i++ )
//		{
//			AngularImpulse angVelocity = AngularImpulse( 0, 0, RandomFloat( 100, 300 ) );
//
//			switch ( i )
//			{
//			case 0: offset = Vector( 75, 110, 400 ); break;
//			case 1: offset = Vector( 75, -110, 400 ); break;
//			case 2: offset = Vector( -75, 110, 400 ); break;
//			case 3: offset = Vector( -75, -110, 400 ); break;
//			case 4: offset = Vector( 135, 0, 400 ); break;
//			case 5: offset = Vector( -135, 0, 400 ); break;
//			}
//
//			CTFProjectile_SpellPumpkin *pGrenade = static_cast<CTFProjectile_SpellPumpkin*>( CBaseEntity::CreateNoSpawn( "tf_projectile_spellkartpumpkin", GetAbsOrigin(), pThrower->EyeAngles(), pThrower ) );
//			if ( pGrenade )
//			{
//				// Set the pipebomb mode before calling spawn, so the model & associated vphysics get setup properly.
//				pGrenade->SetPipebombMode();
//				DispatchSpawn( pGrenade );
//				pGrenade->InitGrenade( offset, angVelocity, pThrower, pSpellBook->GetTFWpnData() );
//				pGrenade->m_flFullDamage = 0;
//				pGrenade->ApplyLocalAngularVelocityImpulse( angVelocity );
//				pGrenade->SetDetonateTimerLength( 2.0f + 0.05f * i );
//			}
//		}
//
//		if ( TFGameRules() )
//		{
//			TFGameRules()->HaveAllPlayersSpeakConceptIfAllowed( MP_CONCEPT_PLAYER_SPELL_MIRV, ( pThrower->GetTeamNumber() == TF_TEAM_RED ) ? TF_TEAM_BLUE : TF_TEAM_RED );
//		}
//
//		return true;
//	}
//#endif
//};
//
//IMPLEMENT_NETWORKCLASS_ALIASED( TFProjectile_SpellKartMirv, DT_TFProjectile_SpellKartMirv )
//BEGIN_NETWORK_TABLE( CTFProjectile_SpellKartMirv, DT_TFProjectile_SpellKartMirv )
//END_NETWORK_TABLE()
//
//LINK_ENTITY_TO_CLASS( tf_projectile_spellkartmirv, CTFProjectile_SpellKartMirv );
//PRECACHE_WEAPON_REGISTER( tf_projectile_spellkartmirv );
