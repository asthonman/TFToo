//========= Copyright Valve Corporation, All rights reserved. ============//
#include "cbase.h"
#ifdef CLIENT_DLL
#include "c_tf_player.h"
#else
#include "tf_player.h"
#include "tf_dropped_weapon.h"
#include "tf_weaponbase_grenade.h"
#endif
#include "tf_mercenary_arsenal.h"
#include "tf_weaponbase.h"
#include "activitylist.h"
#include "tf_item_schema.h"
#include "tf_item_constants.h"

#define MERC_PICKUP_RADIUS 96.0f

static bool MercClassStarts( const char *pszClass, const char *pszPrefix )
{
	if ( !pszClass || !pszPrefix )
		return false;
	return V_strncmp( pszClass, pszPrefix, V_strlen( pszPrefix ) ) == 0;
}

static bool MercClassHas( const char *pszClass, const char *pszFragment )
{
	return pszClass && pszFragment && V_stristr( pszClass, pszFragment ) != NULL;
}

int Mercenary_DefaultSlot( const CTFWeaponBase *pWeapon )
{
	if ( !pWeapon )
		return 0;

	switch ( pWeapon->GetWeaponID() )
	{
	case TF_WEAPON_PISTOL:
	case TF_WEAPON_PISTOL_SCOUT:
	case TF_WEAPON_REVOLVER:
	case TF_WEAPON_SMG:
	case TF_WEAPON_CHARGED_SMG:
	case TF_WEAPON_SYRINGEGUN_MEDIC:
	case TF_WEAPON_NAILGUN:
	case TF_WEAPON_TRANQ:
	case TF_WEAPON_HANDGUN_SCOUT_PRIMARY:
	case TF_WEAPON_HANDGUN_SCOUT_SECONDARY:
	case TF_WEAPON_CROSSBOW:
	case TF_WEAPON_MEDIGUN:
	case TF_WEAPON_LUNCHBOX:
	case TF_WEAPON_BUFF_ITEM:
		return 1;

	case TF_WEAPON_SHOTGUN_PRIMARY:
	case TF_WEAPON_SHOTGUN_SOLDIER:
	case TF_WEAPON_SHOTGUN_HWG:
	case TF_WEAPON_SHOTGUN_PYRO:
	case TF_WEAPON_SHOTGUN_BUILDING_RESCUE:
	case TF_WEAPON_SCATTERGUN:
	case TF_WEAPON_SODA_POPPER:
	case TF_WEAPON_PEP_BRAWLER_BLASTER:
	case TF_WEAPON_SENTRY_REVENGE:
	case TF_WEAPON_AK:
		return 2;

	case TF_WEAPON_MINIGUN:
	case TF_WEAPON_FLAMETHROWER:
	case TF_WEAPON_FLAMETHROWER_ROCKET:
	case TF_WEAPON_FLAME_BALL:
	case TF_WEAPON_FLAREGUN:
	case TF_WEAPON_FLAREGUN_REVENGE:
	case TF_WEAPON_SNIPERRIFLE:
	case TF_WEAPON_SNIPERRIFLE_DECAP:
	case TF_WEAPON_SNIPERRIFLE_CLASSIC:
	case TF_WEAPON_COMPOUND_BOW:
	case TF_WEAPON_RAYGUN:
	case TF_WEAPON_DRG_POMSON:
	case TF_WEAPON_LASER_POINTER:
	case TF_WEAPON_MECHANICAL_ARM:
		return 3;

	case TF_WEAPON_ROCKETLAUNCHER:
	case TF_WEAPON_ROCKETLAUNCHER_DIRECTHIT:
	case TF_WEAPON_PARTICLE_CANNON:
	case TF_WEAPON_GRENADELAUNCHER:
	case TF_WEAPON_CANNON:
	case TF_WEAPON_PIPEBOMBLAUNCHER:
	case TF_WEAPON_GRENADE_NORMAL:
	case TF_WEAPON_GRENADE_CONCUSSION:
	case TF_WEAPON_GRENADE_NAIL:
	case TF_WEAPON_GRENADE_MIRV:
	case TF_WEAPON_GRENADE_MIRV_DEMOMAN:
	case TF_WEAPON_GRENADE_NAPALM:
	case TF_WEAPON_GRENADE_GAS:
	case TF_WEAPON_GRENADE_EMP:
	case TF_WEAPON_GRENADE_CALTROP:
	case TF_WEAPON_GRENADE_HEAL:
	case TF_WEAPON_GRENADE_JAR:
	case TF_WEAPON_GRENADE_JAR_MILK:
	case TF_WEAPON_GRENADE_JAR_GAS:
	case TF_WEAPON_GRENADE_THROWABLE:
	case TF_WEAPON_JAR:
	case TF_WEAPON_JAR_MILK:
	case TF_WEAPON_JAR_GAS:
	case TF_WEAPON_CLEAVER:
		return 4;
	}

	int iType = pWeapon->GetTFWpnData().m_iWeaponType;
	if ( iType == TF_WPN_TYPE_MELEE || iType == TF_WPN_TYPE_MELEE_ALLCLASS )
		return 0;
	if ( iType == TF_WPN_TYPE_GRENADE )
		return 4;

	return pWeapon->GetTFWpnData().iSlot;
}

const char *Mercenary_HoldName( const CTFWeaponBase *pWeapon )
{
	if ( !pWeapon )
		return "CROWBAR";

	switch ( pWeapon->GetWeaponID() )
	{
	case TF_WEAPON_PISTOL:
	case TF_WEAPON_PISTOL_SCOUT:
	case TF_WEAPON_HANDGUN_SCOUT_PRIMARY:
	case TF_WEAPON_HANDGUN_SCOUT_SECONDARY:
		return "PISTOL_MERCENARY";
	case TF_WEAPON_REVOLVER:
	case TF_WEAPON_TRANQ:
		return "REVOLVER_MERCENARY";
	case TF_WEAPON_SMG:
	case TF_WEAPON_CHARGED_SMG:
		return "TOMMYGUN_MERCENARY";
	case TF_WEAPON_SYRINGEGUN_MEDIC:
	case TF_WEAPON_NAILGUN:
		return "NAILGUN";
	case TF_WEAPON_SHOTGUN_PRIMARY:
	case TF_WEAPON_SHOTGUN_SOLDIER:
	case TF_WEAPON_SHOTGUN_HWG:
	case TF_WEAPON_SHOTGUN_PYRO:
	case TF_WEAPON_SHOTGUN_BUILDING_RESCUE:
	case TF_WEAPON_SENTRY_REVENGE:
		return "SHOTGUN";
	case TF_WEAPON_SCATTERGUN:
	case TF_WEAPON_SODA_POPPER:
	case TF_WEAPON_PEP_BRAWLER_BLASTER:
		return "SUPERSHOTGUN";
	case TF_WEAPON_AK:
		return "ASSAULT_RIFLE";
	case TF_WEAPON_MINIGUN:
		return "CHAINGUN";
	case TF_WEAPON_FLAMETHROWER:
	case TF_WEAPON_FLAMETHROWER_ROCKET:
	case TF_WEAPON_FLAME_BALL:
	case TF_WEAPON_FLAREGUN:
	case TF_WEAPON_FLAREGUN_REVENGE:
		return "FLAMETHROWER";
	case TF_WEAPON_SNIPERRIFLE:
	case TF_WEAPON_SNIPERRIFLE_DECAP:
	case TF_WEAPON_SNIPERRIFLE_CLASSIC:
	case TF_WEAPON_COMPOUND_BOW:
	case TF_WEAPON_RAYGUN:
	case TF_WEAPON_DRG_POMSON:
	case TF_WEAPON_LASER_POINTER:
	case TF_WEAPON_MECHANICAL_ARM:
		return "RAILGUN";
	case TF_WEAPON_ROCKETLAUNCHER:
	case TF_WEAPON_ROCKETLAUNCHER_DIRECTHIT:
	case TF_WEAPON_PARTICLE_CANNON:
		return "ROCKETLAUNCHER";
	case TF_WEAPON_GRENADELAUNCHER:
	case TF_WEAPON_CANNON:
	case TF_WEAPON_PIPEBOMBLAUNCHER:
		return "CHINA_LAKE";
	case TF_WEAPON_KNIFE:
		return "KNIFE";
	}

	int iType = pWeapon->GetTFWpnData().m_iWeaponType;
	if ( iType == TF_WPN_TYPE_GRENADE )
		return "DYNAMITE";
	if ( iType == TF_WPN_TYPE_MELEE || iType == TF_WPN_TYPE_MELEE_ALLCLASS )
		return "CROWBAR";
	return "";
}

static Activity MercTryActivity( CBaseAnimating *pOwner, const char *pszName )
{
	if ( !pOwner || !pszName || !pszName[0] )
		return ACT_INVALID;

	int iIndex = ActivityList_IndexForName( pszName );
	if ( iIndex < 0 )
		return ACT_INVALID;

	Activity act = (Activity)iIndex;
	if ( pOwner->SelectWeightedSequence( act ) < 0 )
		return ACT_INVALID;
	return act;
}

Activity Mercenary_TranslateActivity( CTFPlayer *pPlayer, Activity actDesired )
{
	if ( !pPlayer || !pPlayer->GetModelPtr() )
		return ACT_INVALID;

	CTFWeaponBase *pWeapon = dynamic_cast<CTFWeaponBase *>( pPlayer->GetActiveWeapon() );
	if ( !pWeapon )
		return ACT_INVALID;

	const char *pszHold = pWeapon->GetTFWpnData().m_szMercHold;
	if ( !pszHold || !pszHold[0] )
		pszHold = Mercenary_HoldName( pWeapon );
	if ( !pszHold || !pszHold[0] )
		return ACT_INVALID;

	const char *pszAct = ActivityList_NameForIndex( actDesired );
	if ( !pszAct || V_strncmp( pszAct, "ACT_MP_", 7 ) != 0 )
		return ACT_INVALID;

	char szState[128];
	V_strncpy( szState, pszAct + 7, sizeof( szState ) );

	static const char *s_pszSuffixes[] =
	{
		"_PRIMARYFIRE_DEPLOYED",
		"_SECONDARYFIRE_DEPLOYED",
		"_PRIMARYFIRE",
		"_SECONDARYFIRE",
		"_PRIMARY",
		"_SECONDARY",
		"_MELEE_ALLCLASS",
		"_MELEE",
		"_ITEM1",
		"_ITEM2",
		"_ITEM3",
		"_ITEM4",
		"_PDA",
		"_BUILDING",
		"_DEPLOYED",
		"_GRENADE",
		"_ALLCLASS",
	};

	for ( int i = 0; i < ARRAYSIZE( s_pszSuffixes ); ++i )
	{
		int nSuffix = V_strlen( s_pszSuffixes[i] );
		int nState = V_strlen( szState );
		if ( nState > nSuffix && V_stricmp( szState + nState - nSuffix, s_pszSuffixes[i] ) == 0 )
		{
			szState[nState - nSuffix] = '\0';
			break;
		}
	}

	if ( !szState[0] )
		return ACT_INVALID;
	if ( V_stricmp( szState, "WALK" ) == 0 )
		V_strncpy( szState, "RUN", sizeof( szState ) );
	else if ( V_stricmp( szState, "JUMP" ) == 0 )
		V_strncpy( szState, "JUMP_FLOAT", sizeof( szState ) );
	else if ( V_strncmp( szState, "ATTACK_AIRWALK", 14 ) == 0 )
		V_strncpy( szState, "ATTACK_STAND", sizeof( szState ) );

	char szTry[192];
	Activity act = ACT_INVALID;

	if ( V_stristr( pszAct, "DEPLOYED" ) && FStrEq( pszHold, "RAILGUN" ) )
	{
		if ( V_stristr( szState, "CROUCH" ) && V_stristr( szState, "IDLE" ) )
			act = MercTryActivity( pPlayer, "ACT_MERC_CROUCH_RAILGUN_DEPLOYED_IDLE" );
		else if ( V_stristr( szState, "ATTACK" ) )
			act = MercTryActivity( pPlayer, "ACT_MERC_ATTACK_STAND_RAILGUN_DEPLOYED" );
		else if ( V_stristr( szState, "IDLE" ) )
			act = MercTryActivity( pPlayer, "ACT_MERC_RAILGUN_DEPLOYED_IDLE" );
		if ( act == ACT_INVALID )
			act = MercTryActivity( pPlayer, "ACT_MERC_RAILGUN_DEPLOYED" );
		if ( act != ACT_INVALID )
			return act;
	}

	if ( ( FStrEq( pszHold, "FLAMETHROWER" ) || FStrEq( pszHold, "CHAINSAW" ) ) && V_strncmp( szState, "ATTACK_", 7 ) == 0 )
	{
		V_snprintf( szTry, sizeof( szTry ), "ACT_MERC_%s_%s_%s", pszHold, szState, pszHold );
		act = MercTryActivity( pPlayer, szTry );
		if ( act != ACT_INVALID )
			return act;
	}

	V_snprintf( szTry, sizeof( szTry ), "ACT_MERC_%s_%s", szState, pszHold );
	return MercTryActivity( pPlayer, szTry );
}

#ifdef GAME_DLL

enum
{
	MERC_EXEMPT = 0,
	MERC_MELEE,
	MERC_GIVE,
};

struct MercDropConvert_t
{
	int			result;
	const char	*pszClass;
	int			nGrenades;
};

static int MercDroppedTotal( CTFDroppedWeapon *pDrop )
{
	if ( !pDrop )
		return 0;
	int n = 0;
	if ( pDrop->GetAmmo() > 0 )
		n += pDrop->GetAmmo();
	if ( pDrop->GetClip() > 0 )
		n += pDrop->GetClip();
	return n;
}

static int MercGrenadeStack( CTFDroppedWeapon *pDrop )
{
	int n = pDrop ? pDrop->GetClip() : 1;
	if ( n < 0 )
		n = pDrop ? pDrop->GetAmmo() : 1;
	if ( n < 1 )
		n = 1;
	if ( n > 4 )
		n = 4;
	return n;
}

static int MercThrowableCount( CTFDroppedWeapon *pDrop )
{
	int n = 1;
	if ( !pDrop )
		return 1;
	if ( pDrop->GetClip() > 1 )
		n = pDrop->GetClip();
	else if ( pDrop->GetAmmo() > 1 )
		n = pDrop->GetAmmo();
	float flCharge = pDrop->GetChargeLevel();
	if ( flCharge > 0.0f )
		n = MAX( n, (int)( flCharge * 4.0f + 0.5f ) );
	return clamp( n, 1, 4 );
}

static bool MercItemIsMelee( const CEconItemDefinition *pDef )
{
	if ( !pDef )
		return false;

	const CTFItemDefinition *pTF = dynamic_cast<const CTFItemDefinition *>( pDef );
	if ( !pTF )
		return false;

	for ( int iClass = TF_FIRST_NORMAL_CLASS; iClass < TF_LAST_NORMAL_CLASS; ++iClass )
	{
		if ( pTF->GetLoadoutSlot( iClass ) == LOADOUT_POSITION_MELEE )
			return true;
	}
	return false;
}

static bool MercIsExemptClass( const char *pszClass )
{
	if ( !pszClass || !pszClass[0] )
		return true;
	if ( MercClassHas( pszClass, "pda" ) )
		return true;
	if ( MercClassHas( pszClass, "spellbook" ) )
		return true;
	if ( MercClassHas( pszClass, "builder" ) )
		return true;
	if ( MercClassHas( pszClass, "invis" ) )
		return true;
	if ( MercClassHas( pszClass, "parachute" ) )
		return true;
	if ( MercClassHas( pszClass, "grapplinghook" ) )
		return true;
	if ( MercClassHas( pszClass, "jetboots" ) )
		return true;
	if ( MercClassHas( pszClass, "rocketpack" ) )
		return true;
	if ( MercClassHas( pszClass, "passtime" ) )
		return true;
	if ( FStrEq( pszClass, "tf_weapon_flag" ) )
		return true;
	if ( MercClassHas( pszClass, "_projectile" ) )
		return true;
	// Knives and wrenches stay on the ground. They are not a crowbar.
	if ( MercClassHas( pszClass, "knife" ) || MercClassHas( pszClass, "kunai" ) || MercClassHas( pszClass, "icicle" ) )
		return true;
	if ( MercClassHas( pszClass, "wrench" ) || FStrEq( pszClass, "tf_weapon_robot_arm" ) )
		return true;
	return false;
}

static void MercConvertClass( const char *pszClass, CTFDroppedWeapon *pDrop, const CEconItemDefinition *pDef, MercDropConvert_t *pOut )
{
	pOut->result = MERC_EXEMPT;
	pOut->pszClass = NULL;
	pOut->nGrenades = 0;

	if ( MercIsExemptClass( pszClass ) )
		return;

	if ( MercClassStarts( pszClass, "tf_weapon_ff_" ) )
	{
		pOut->result = ( MercClassHas( pszClass, "ff_knife" ) || MercClassHas( pszClass, "ff_crowbar" ) || MercClassHas( pszClass, "ff_spanner" ) ) ? MERC_MELEE : MERC_GIVE;
		pOut->pszClass = pszClass;
		return;
	}

	if ( MercClassStarts( pszClass, "tf_weapon_grenade_" ) )
	{
		pOut->result = MERC_GIVE;
		pOut->pszClass = pszClass;
		pOut->nGrenades = MercGrenadeStack( pDrop );
		return;
	}

	if ( FStrEq( pszClass, "tf_weapon_rocketlauncher_fireball" ) )
	{
		pOut->result = MERC_GIVE;
		pOut->pszClass = "tf_weapon_ff_flame";
		return;
	}
	if ( FStrEq( pszClass, "tf_weapon_crossbow" ) )
	{
		pOut->result = MERC_GIVE;
		pOut->pszClass = "tf_weapon_ff_medkit";
		return;
	}
	if ( MercClassStarts( pszClass, "tf_weapon_rocketlauncher" ) || FStrEq( pszClass, "tf_weapon_particle_cannon" ) )
	{
		pOut->result = MERC_GIVE;
		pOut->pszClass = "tf_weapon_ff_rpg";
		return;
	}
	if ( FStrEq( pszClass, "tf_weapon_pipebomblauncher" ) )
	{
		pOut->result = MERC_GIVE;
		pOut->pszClass = "tf_weapon_ff_pipe";
		return;
	}
	if ( FStrEq( pszClass, "tf_weapon_grenadelauncher" ) || FStrEq( pszClass, "tf_weapon_cannon" ) )
	{
		pOut->result = MERC_GIVE;
		pOut->pszClass = "tf_weapon_ff_gl";
		return;
	}
	if ( FStrEq( pszClass, "tf_weapon_soda_popper" ) || FStrEq( pszClass, "tf_weapon_pep_brawler_blaster" ) )
	{
		pOut->result = MERC_GIVE;
		pOut->pszClass = "tf_weapon_ff_jumpgun";
		return;
	}
	if ( FStrEq( pszClass, "tf_weapon_scattergun" ) )
	{
		pOut->result = MERC_GIVE;
		pOut->pszClass = "tf_weapon_ff_ssg";
		return;
	}
	if ( MercClassStarts( pszClass, "tf_weapon_shotgun" ) )
	{
		pOut->result = MERC_GIVE;
		pOut->pszClass = "tf_weapon_ff_shotgun";
		return;
	}
	if ( MercClassHas( pszClass, "syringegun" ) || FStrEq( pszClass, "tf_weapon_nailgun" ) )
	{
		pOut->result = MERC_GIVE;
		pOut->pszClass = "tf_weapon_ff_nailgun";
		return;
	}
	if ( MercClassHas( pszClass, "smg" ) || FStrEq( pszClass, "tf_weapon_typewriter" ) )
	{
		pOut->result = MERC_GIVE;
		pOut->pszClass = "tf_weapon_ff_tommy";
		return;
	}
	if ( FStrEq( pszClass, "tf_weapon_ak" ) )
	{
		pOut->result = MERC_GIVE;
		pOut->pszClass = "tf_weapon_ff_ar";
		return;
	}
	if ( FStrEq( pszClass, "tf_weapon_tranq" ) )
	{
		pOut->result = MERC_GIVE;
		pOut->pszClass = "tf_weapon_ff_tranq";
		return;
	}
	if ( MercClassStarts( pszClass, "tf_weapon_pistol" ) || MercClassStarts( pszClass, "tf_weapon_handgun_scout" ) )
	{
		pOut->result = MERC_GIVE;
		pOut->pszClass = "tf_weapon_ff_pistol";
		return;
	}
	if ( FStrEq( pszClass, "tf_weapon_revolver" ) )
	{
		pOut->result = MERC_GIVE;
		pOut->pszClass = "tf_weapon_ff_revolver";
		return;
	}
	if ( FStrEq( pszClass, "tf_weapon_minigun" ) )
	{
		pOut->result = MERC_GIVE;
		pOut->pszClass = "tf_weapon_ff_ac";
		return;
	}
	if ( MercClassStarts( pszClass, "tf_weapon_flamethrower" ) || MercClassStarts( pszClass, "tf_weapon_flaregun" ) )
	{
		pOut->result = MERC_GIVE;
		pOut->pszClass = "tf_weapon_ff_flame";
		return;
	}
	if ( MercClassStarts( pszClass, "tf_weapon_sniperrifle" ) )
	{
		pOut->result = MERC_GIVE;
		pOut->pszClass = "tf_weapon_ff_sniper";
		return;
	}
	// The mercenary model has no bow animations, so the huntsman becomes the railgun.
	if ( FStrEq( pszClass, "tf_weapon_compound_bow" ) || FStrEq( pszClass, "tf_weapon_raygun" ) || FStrEq( pszClass, "tf_weapon_drg_pomson" )
		|| FStrEq( pszClass, "tf_weapon_laser_pointer" ) || FStrEq( pszClass, "tf_weapon_mechanical_arm" ) )
	{
		pOut->result = MERC_GIVE;
		pOut->pszClass = "tf_weapon_ff_rail";
		return;
	}
	if ( FStrEq( pszClass, "tf_weapon_medigun" ) || MercClassStarts( pszClass, "tf_weapon_lunchbox" ) || FStrEq( pszClass, "tf_weapon_buff_item" )
		|| FStrEq( pszClass, "tf_weapon_moneybag" ) || FStrEq( pszClass, "tf_weapon_protectionbag" ) || FStrEq( pszClass, "tf_weapon_speakeasy" ) )
	{
		pOut->result = MERC_GIVE;
		pOut->pszClass = "tf_weapon_ff_medkit";
		return;
	}
	if ( FStrEq( pszClass, "tf_weapon_greasegun" ) || FStrEq( pszClass, "tf_weapon_gluegun" ) || FStrEq( pszClass, "tf_weapon_paintgun" ) || FStrEq( pszClass, "tf_weapon_helper" ) )
	{
		int n = 0;
		int nAmmo = MercDroppedTotal( pDrop );
		if ( nAmmo > 0 )
			n = clamp( (int)( ( (float)nAmmo / 200.0f ) * 4.0f + 0.5f ), 1, 4 );
		if ( n <= 0 )
			return;
		pOut->result = MERC_GIVE;
		pOut->pszClass = "tf_weapon_grenade_caltrop";
		pOut->nGrenades = n;
		return;
	}
	if ( FStrEq( pszClass, "tf_weapon_sapper" ) )
	{
		pOut->result = MERC_GIVE;
		pOut->pszClass = "tf_weapon_grenade_emp";
		pOut->nGrenades = 4;
		return;
	}
	if ( FStrEq( pszClass, "tf_weapon_jar_gas" ) )
	{
		pOut->result = MERC_GIVE;
		pOut->pszClass = "tf_weapon_grenade_napalm";
		pOut->nGrenades = MercThrowableCount( pDrop );
		return;
	}
	if ( FStrEq( pszClass, "tf_weapon_jar" ) || FStrEq( pszClass, "tf_weapon_jar_milk" ) )
	{
		pOut->result = MERC_GIVE;
		pOut->pszClass = "tf_weapon_grenade_gas";
		pOut->nGrenades = MercThrowableCount( pDrop );
		return;
	}
	if ( FStrEq( pszClass, "tf_weapon_cleaver" ) )
	{
		pOut->result = MERC_GIVE;
		pOut->pszClass = "tf_weapon_grenade_nail";
		pOut->nGrenades = MercThrowableCount( pDrop );
		return;
	}
	if ( FStrEq( pszClass, "tf_weapon_boomerang" ) )
	{
		// Sniper secondary, but it is still a melee weapon.
		pOut->result = MERC_MELEE;
		pOut->pszClass = "tf_weapon_ff_crowbar";
		return;
	}
	if ( FStrEq( pszClass, "tf_weapon_throwable_brick" ) || FStrEq( pszClass, "tf_weapon_throwable" ) )
	{
		pOut->result = MERC_GIVE;
		pOut->pszClass = "tf_weapon_grenade_normal";
		pOut->nGrenades = MercThrowableCount( pDrop );
		return;
	}

	if ( MercItemIsMelee( pDef ) )
	{
		pOut->result = MERC_MELEE;
		pOut->pszClass = "tf_weapon_ff_crowbar";
		return;
	}
}

static int MercAmmoForClass( const char *pszClass )
{
	if ( !pszClass )
		return -1;
	if ( MercClassHas( pszClass, "ff_shotgun" ) || MercClassHas( pszClass, "ff_ssg" ) || MercClassHas( pszClass, "ff_jumpgun" )
		|| MercClassHas( pszClass, "ff_pistol" ) || MercClassHas( pszClass, "ff_revolver" ) || MercClassHas( pszClass, "ff_tommy" )
		|| MercClassHas( pszClass, "ff_ar" ) || MercClassHas( pszClass, "ff_ac" ) )
		return TF_AMMO_FF_SHELL;
	if ( MercClassHas( pszClass, "ff_nail" ) || MercClassHas( pszClass, "ff_sng" ) || MercClassHas( pszClass, "ff_sniper" ) || MercClassHas( pszClass, "ff_tranq" ) )
		return TF_AMMO_FF_NAIL;
	if ( MercClassHas( pszClass, "ff_rpg" ) || MercClassHas( pszClass, "ff_pipe" ) || MercClassHas( pszClass, "ff_gl" ) )
		return TF_AMMO_FF_ROCKET;
	if ( MercClassHas( pszClass, "ff_flame" ) )
		return TF_AMMO_FF_CELL;
	return -1;
}

static int MercMagForAmmo( int iAmmo )
{
	switch ( iAmmo )
	{
	case TF_AMMO_FF_SHELL:	return 8;
	case TF_AMMO_FF_NAIL:	return 25;
	case TF_AMMO_FF_ROCKET:	return 4;
	case TF_AMMO_FF_CELL:	return 25;
	}
	return 0;
}

static int MercDroppedBonus( CTFDroppedWeapon *pDrop )
{
	if ( !pDrop )
		return 0;
	int n = 0;
	if ( pDrop->GetAmmo() > 0 )
		n += MAX( 1, pDrop->GetAmmo() / 4 );
	if ( pDrop->GetClip() > 0 )
		n += MAX( 1, pDrop->GetClip() / 2 );
	return n;
}

static CTFWeaponBase *MercFindWeapon( CTFPlayer *pPlayer, const char *pszClass )
{
	if ( !pPlayer || !pszClass )
		return NULL;

	for ( int i = 0; i < MAX_WEAPONS; ++i )
	{
		CTFWeaponBase *pWeapon = dynamic_cast<CTFWeaponBase *>( pPlayer->GetWeapon( i ) );
		if ( pWeapon && FStrEq( pWeapon->GetClassname(), pszClass ) )
			return pWeapon;
	}
	return NULL;
}

static void MercStripMelee( CTFPlayer *pPlayer )
{
	for ( int i = 0; i < MAX_WEAPONS; ++i )
	{
		CTFWeaponBase *pWeapon = dynamic_cast<CTFWeaponBase *>( pPlayer->GetWeapon( i ) );
		if ( !pWeapon || pWeapon->GetSlot() != 0 )
			continue;
		if ( pPlayer->GetActiveWeapon() == pWeapon )
			pPlayer->SwitchToNextBestWeapon( pWeapon );
		pPlayer->Weapon_Detach( pWeapon );
		UTIL_Remove( pWeapon );
	}
}

static bool MercGiveConverted( CTFPlayer *pPlayer, const MercDropConvert_t &conv, CTFDroppedWeapon *pDrop )
{
	if ( !conv.pszClass || ( conv.result != MERC_GIVE && conv.result != MERC_MELEE ) )
		return false;

	const bool bGrenade = MercClassStarts( conv.pszClass, "tf_weapon_grenade_" );
	const bool bMelee = conv.result == MERC_MELEE;

	if ( bMelee )
		MercStripMelee( pPlayer );

	CTFWeaponBase *pExisting = bMelee ? NULL : MercFindWeapon( pPlayer, conv.pszClass );
	if ( pExisting )
	{
		if ( bGrenade )
		{
			int nMax = pExisting->GetMaxClip1();
			if ( nMax < 1 )
				nMax = 4;
			pExisting->m_iClip1 = MIN( nMax, pExisting->Clip1() + MAX( 1, conv.nGrenades ) );
		}
		else
		{
			int iAmmo = MercAmmoForClass( conv.pszClass );
			int nGive = MercMagForAmmo( iAmmo ) + MercDroppedBonus( pDrop );
			if ( iAmmo >= 0 && nGive > 0 )
				pPlayer->GiveAmmo( nGive, iAmmo, true, kAmmoSource_Pickup );
		}
	}
	else
	{
		CBaseCombatWeapon *pActive = pPlayer->GetActiveWeapon();
		int iAmmo = MercAmmoForClass( conv.pszClass );
		int nBefore = ( iAmmo >= 0 ) ? pPlayer->GetAmmoCount( iAmmo ) : 0;
		CBaseEntity *pGiven = pPlayer->GiveNamedItem( conv.pszClass, 0, NULL, true );
		if ( !pGiven )
			return false;

		CTFWeaponBase *pWeapon = dynamic_cast<CTFWeaponBase *>( pGiven );
		if ( pWeapon && bGrenade )
		{
			int nMax = pWeapon->GetMaxClip1();
			if ( nMax < 1 )
				nMax = 4;
			pWeapon->m_iClip1 = clamp( conv.nGrenades, 1, nMax );
		}
		else if ( !bMelee )
		{
			// A belt weapon's first give writes default_clip over the pool.
			// Keep whichever pile is larger, then add a bit of what was on the drop.
			int nGive = MercDroppedBonus( pDrop );
			if ( iAmmo >= 0 )
			{
				int nAfter = pPlayer->GetAmmoCount( iAmmo );
				int nWant = MAX( nBefore, nAfter ) + nGive;
				if ( nWant > nAfter )
					pPlayer->GiveAmmo( nWant - nAfter, iAmmo, true, kAmmoSource_Pickup );
			}
		}

		if ( bMelee && pWeapon )
		{
			pPlayer->Weapon_Switch( pWeapon );
		}
		else if ( pActive && pActive != pPlayer->GetActiveWeapon() && !pActive->IsMarkedForDeletion() )
		{
			pPlayer->Weapon_Switch( pActive );
		}
	}

	pPlayer->EmitSound( "BaseCombatCharacter.AmmoPickup" );
	return true;
}

static bool MercConvertDrop( CTFPlayer *pPlayer, CTFDroppedWeapon *pDrop, bool bAllowMelee )
{
	if ( !pPlayer || !pDrop || pDrop->IsMarkedForDeletion() )
		return false;
	if ( !pDrop->GetItem() || !pDrop->GetItem()->IsValid() )
		return false;

	const CEconItemDefinition *pDef = pDrop->GetItem()->GetStaticData();
	const char *pszClass = pDef ? pDef->GetItemClass() : NULL;
	MercDropConvert_t conv;
	MercConvertClass( pszClass, pDrop, pDef, &conv );

	if ( conv.result == MERC_EXEMPT )
		return false;
	if ( conv.result == MERC_MELEE && !bAllowMelee )
		return false;

	if ( !MercGiveConverted( pPlayer, conv, pDrop ) )
		return false;

	UTIL_Remove( pDrop );
	return true;
}

void Mercenary_PickupThink( CTFPlayer *pPlayer )
{
	if ( !pPlayer || !pPlayer->IsAlive() || !pPlayer->IsPlayerClass( TF_CLASS_MERCENARY ) )
		return;
	if ( pPlayer->IsTaunting() )
		return;

	const CUtlVector<IDroppedWeaponAutoList *> &list = IDroppedWeaponAutoList::AutoList();
	for ( int i = 0; i < list.Count(); ++i )
	{
		CTFDroppedWeapon *pDrop = static_cast<CTFDroppedWeapon *>( list[i] );
		if ( !pDrop || pDrop->IsMarkedForDeletion() )
			continue;
		if ( pPlayer->WorldSpaceCenter().DistToSqr( pDrop->WorldSpaceCenter() ) > ( MERC_PICKUP_RADIUS * MERC_PICKUP_RADIUS ) )
			continue;
		MercConvertDrop( pPlayer, pDrop, false );
	}
}

bool Mercenary_TryManualPickup( CTFPlayer *pPlayer )
{
	if ( !pPlayer || !pPlayer->IsAlive() || !pPlayer->CanAttack() )
		return false;

	Vector vecForward;
	AngleVectors( pPlayer->EyeAngles(), &vecForward );

	trace_t tr;
	UTIL_TraceLine( pPlayer->EyePosition(), pPlayer->EyePosition() + vecForward * TF_WEAPON_PICKUP_RANGE, MASK_SOLID | CONTENTS_DEBRIS, pPlayer, COLLISION_GROUP_NONE, &tr );

	CTFDroppedWeapon *pDrop = dynamic_cast<CTFDroppedWeapon *>( tr.m_pEnt );
	if ( !pDrop || pDrop->IsMarkedForDeletion() )
		return false;
	if ( pPlayer->EyePosition().DistToSqr( pDrop->GetAbsOrigin() ) > Square( TF_WEAPON_PICKUP_RANGE ) )
		return false;

	return MercConvertDrop( pPlayer, pDrop, true );
}

bool Mercenary_ShouldKeep( CTFWeaponBase *pWeapon )
{
	if ( !pWeapon )
		return false;
	const char *pszClass = pWeapon->GetClassname();
	if ( pszClass && MercClassStarts( pszClass, "tf_weapon_ff_" ) )
		return true;
	if ( dynamic_cast<CTFWeaponBaseGrenade *>( pWeapon ) != NULL )
		return true;
	return false;
}

bool Mercenary_HasArsenalMelee( CTFPlayer *pPlayer )
{
	if ( !pPlayer )
		return false;
	for ( int i = 0; i < MAX_WEAPONS; ++i )
	{
		CTFWeaponBase *pWeapon = dynamic_cast<CTFWeaponBase *>( pPlayer->GetWeapon( i ) );
		if ( !pWeapon )
			continue;
		const char *pszClass = pWeapon->GetClassname();
		if ( pszClass && ( FStrEq( pszClass, "tf_weapon_ff_crowbar" ) || FStrEq( pszClass, "tf_weapon_ff_knife" ) || FStrEq( pszClass, "tf_weapon_ff_spanner" ) ) )
			return true;
	}
	return false;
}

bool Mercenary_GivePackAmmo( CTFPlayer *pPlayer, float flRatio )
{
	if ( !pPlayer || !pPlayer->IsPlayerClass( TF_CLASS_MERCENARY ) || flRatio <= 0.0f )
		return false;

	bool bGave = false;
	const int aPools[] = { TF_AMMO_FF_SHELL, TF_AMMO_FF_NAIL, TF_AMMO_FF_ROCKET, TF_AMMO_FF_CELL };
	for ( int i = 0; i < ARRAYSIZE( aPools ); ++i )
	{
		int nMax = pPlayer->GetMaxAmmo( aPools[i] );
		if ( nMax <= 0 )
			continue;
		int nGive = (int)ceil( nMax * flRatio );
		if ( nGive > 0 && pPlayer->GiveAmmo( nGive, aPools[i], true, kAmmoSource_Pickup ) > 0 )
			bGave = true;
	}

	for ( int i = 0; i < MAX_WEAPONS; ++i )
	{
		CTFWeaponBaseGrenade *pGrenade = dynamic_cast<CTFWeaponBaseGrenade *>( pPlayer->GetWeapon( i ) );
		if ( !pGrenade || !pGrenade->UsesClipsForAmmo1() )
			continue;
		int nMax = pGrenade->GetMaxClip1();
		if ( nMax <= 0 || pGrenade->Clip1() >= nMax )
			continue;
		int nGive = MAX( 1, (int)ceil( nMax * flRatio ) );
		pGrenade->m_iClip1 = MIN( nMax, pGrenade->Clip1() + nGive );
		bGave = true;
	}

	return bGave;
}

#endif // GAME_DLL
