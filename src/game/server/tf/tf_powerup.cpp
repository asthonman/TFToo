//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: CTF AmmoPack.
//
//=============================================================================//
#include "cbase.h"
#include "items.h"
#include "tf_gamerules.h"
#include "tf_shareddefs.h"
#include "tf_player.h"
#include "tf_team.h"
#include "engine/IEngineSound.h"
#include "filesystem.h"
#include "tf_powerup.h"
#include "bot/tf_bot.h"

//=============================================================================
float PackRatios[POWERUP_SIZES] =
{
	0.2,	// SMALL
	0.5,	// MEDIUM
	1.0,	// FULL
};

//=============================================================================
//
// CTF Powerup tables.
//

BEGIN_DATADESC( CTFPowerup )

	// Keyfields.
	DEFINE_KEYFIELD( m_bDisabled, FIELD_BOOLEAN, "StartDisabled" ),
	DEFINE_KEYFIELD( m_iszModel, FIELD_STRING, "powerup_model" ),
	DEFINE_KEYFIELD( m_bAutoMaterialize, FIELD_BOOLEAN, "AutoMaterialize" ),

	// Inputs.
	DEFINE_INPUTFUNC( FIELD_VOID, "Enable", InputEnable ),
	DEFINE_INPUTFUNC( FIELD_VOID, "Disable", InputDisable ),
	DEFINE_INPUTFUNC( FIELD_VOID, "Toggle", InputToggle ),

	DEFINE_FIELD( m_hHeldOrigin, FIELD_EHANDLE ),
	DEFINE_FIELD( m_hCarrierCopy, FIELD_EHANDLE ),
	DEFINE_FIELD( m_bDogCarried, FIELD_BOOLEAN ),
	DEFINE_FIELD( m_bCopyClaimed, FIELD_BOOLEAN ),
	DEFINE_FIELD( m_flCarryTimeLeft, FIELD_FLOAT ),
	DEFINE_THINKFUNC( DogDropExpireThink ),

	// Outputs.

END_DATADESC();

//=============================================================================
//
// CTF Powerup functions.
//

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
CTFPowerup::CTFPowerup()
{
	m_bDisabled = false;
	m_bRespawning = false;
	m_bAutoMaterialize = true;
	m_bThrownSingleInstance = false;
	m_bDogCarried = false;
	m_bCopyClaimed = false;

	m_iszModel = NULL_STRING;

	m_flThrowerTouchTime = -1;
	m_flCarryTimeLeft = -1.f;

	UseClientSideAnimation();
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
void CTFPowerup::Spawn( void )
{
	Precache();
	SetModel( GetPowerupModel() );

	BaseClass::Spawn();

	BaseClass::SetOriginalSpawnOrigin( GetAbsOrigin() );
	BaseClass::SetOriginalSpawnAngles( GetAbsAngles() );

	VPhysicsDestroyObject();
	SetMoveType( MOVETYPE_NONE );
	SetSolidFlags( FSOLID_NOT_SOLID | FSOLID_TRIGGER );

	if ( m_bDisabled )
	{
		SetDisabled( true );
	}

	m_bRespawning = false;

	ResetSequence( LookupSequence("idle") );

	// CItem::Spawn points touch at itself. Copies need our override so a
	// player pickup can start the world pack's respawn.
	SetTouch( &CTFPowerup::ItemTouch );
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
void CTFPowerup::Precache()
{
	PrecacheModel( GetPowerupModel() );
	BaseClass::Precache();
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
CBaseEntity* CTFPowerup::Respawn( void )
{
	m_bRespawning = true;
	CBaseEntity *pReturn = BaseClass::Respawn();

	// Override the respawn time
	SetNextThink( gpGlobals->curtime + GetRespawnDelay() );

	return pReturn;
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
void CTFPowerup::Materialize( void )
{
	if ( !m_bAutoMaterialize )
	{
		return;
	}

	Materialize_Internal();
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
void CTFPowerup::Materialize_Internal( void )
{
	if ( !m_bDisabled && IsEffectActive( EF_NODRAW ) )
	{
		// changing from invisible state to visible.
		EmitSound( "Item.Materialize" );
		RemoveEffects( EF_NODRAW );
	}

	m_bRespawning = false;
	SetTouch( &CTFPowerup::ItemTouch );
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
bool CTFPowerup::ValidTouch( CBasePlayer *pPlayer )
{
	// Is the item enabled?
	if ( IsDisabled() )
	{
		return false;
	}

	// Only touch a live player.
	if ( !pPlayer || !pPlayer->IsPlayer() || !pPlayer->IsAlive() )
	{
		return false;
	}

	// Team number and does it match?
	int iTeam = GetTeamNumber();
	if ( iTeam && ( pPlayer->GetTeamNumber() != iTeam ) )
	{
		return false;
	}

	// enemies in mann vs machine can't pick up any powerups
	if ( TFGameRules()->IsMannVsMachineMode() && pPlayer->GetTeamNumber() == TF_TEAM_PVE_INVADERS )
	{
		return false;
	}

	return true;
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
bool CTFPowerup::MyTouch( CBasePlayer *pPlayer )
{
	return false;
}

//-----------------------------------------------------------------------------
// Purpose:
//-----------------------------------------------------------------------------
void CTFPowerup::DropSingleInstance( Vector &vecLaunchVel, CBaseCombatCharacter *pThrower, float flThrowerTouchDelay, float flResetTime /*= 0.1f*/ )
{
//	SetSize( Vector(-8,-8,-8), Vector(8,8,8) );
	SetMoveType( MOVETYPE_FLYGRAVITY, MOVECOLLIDE_FLY_BOUNCE );
	SetAbsVelocity( vecLaunchVel );	
	SetSolid( SOLID_BBOX );
	if ( flResetTime )
	{
		ActivateWhenAtRest( flResetTime );
	}

	m_bThrownSingleInstance = true;
	AddSpawnFlags( SF_NORESPAWN );

	SetOwnerEntity( pThrower );
	m_flThrowerTouchTime = gpGlobals->curtime + flThrowerTouchDelay;

	// Guard dog drops of a world copy last 10s. A lunchbox (or a copy
	// already counting down) keeps the time it had when it was grabbed.
	if ( m_bDogCarried || m_hHeldOrigin.Get() )
	{
		float flDelay = 10.f;
		if ( m_flCarryTimeLeft >= 0.f )
		{
			flDelay = m_flCarryTimeLeft;
			m_flCarryTimeLeft = -1.f;
		}
		SetContextThink( &CTFPowerup::DogDropExpireThink, gpGlobals->curtime + flDelay, "DogDropExpire" );
	}
	else
	{
		SetContextThink( &CBaseEntity::SUB_Remove, gpGlobals->curtime + GetLifeTime(), "PowerupRemoveThink" );
	}
}

//-----------------------------------------------------------------------------
// Purpose: Hide a world pickup while the guard dog carries a copy of it.
//-----------------------------------------------------------------------------
void CTFPowerup::HoldForCopy( CTFPowerup *pCopy )
{
	m_hCarrierCopy = pCopy;
	m_bRespawning = true;

	SetTouch( NULL );
	SetThink( NULL );
	SetNextThink( TICK_NEVER_THINK );
	SetContextThink( NULL, 0.f, "PowerupRemoveThink" );
	SetContextThink( NULL, 0.f, "DogDropExpire" );

	AddEffects( EF_NODRAW );
	VPhysicsDestroyObject();
	SetMoveType( MOVETYPE_NONE );
	SetSolid( SOLID_NONE );
}

//-----------------------------------------------------------------------------
// Purpose:
//-----------------------------------------------------------------------------
void CTFPowerup::SetHeldOrigin( CTFPowerup *pOrigin )
{
	m_hHeldOrigin = pOrigin;
	// Spawn can touch with CItem::ItemTouch before our override is installed.
	// A removal in that window is a pickup, not a drop timeout.
	m_bCopyClaimed = true;
}

//-----------------------------------------------------------------------------
// Purpose: Map packs that pop back in after their respawn timer. Thrown
// lunchboxes and packs that only vanish (AutoMaterialize off) are not these.
//-----------------------------------------------------------------------------
bool CTFPowerup::RespawnsAtOrigin( void ) const
{
	if ( m_bThrownSingleInstance )
		return false;

	if ( !m_bAutoMaterialize )
		return false;

	if ( HasSpawnFlags( SF_NORESPAWN ) )
		return false;

	return true;
}

//-----------------------------------------------------------------------------
// Purpose: Called when the guard dog (or its hook) takes this pickup.
//-----------------------------------------------------------------------------
void CTFPowerup::PrepareForCarry( void )
{
	// Freeze whatever vanish timer is already running. It does not tick
	// while carried, and dropping does not start it over.
	float flLeft = -1.f;
	const char *pszTimers[] = { "PowerupRemoveThink", "DogDropExpire" };
	for ( int i = 0; i < ARRAYSIZE( pszTimers ); i++ )
	{
		float flNext = GetNextThink( pszTimers[i] );
		if ( flNext == TICK_NEVER_THINK || flNext <= 0.f )
			continue;

		float flRem = flNext - gpGlobals->curtime;
		if ( flRem < 0.f )
			flRem = 0.f;
		if ( flLeft < 0.f || flRem < flLeft )
			flLeft = flRem;
	}
	if ( flLeft >= 0.f )
		m_flCarryTimeLeft = flLeft;

	m_bDogCarried = true;
	m_bCopyClaimed = false;
	SetThink( NULL );
	SetNextThink( TICK_NEVER_THINK );
	SetContextThink( NULL, TICK_NEVER_THINK, "PowerupRemoveThink" );
	SetContextThink( NULL, TICK_NEVER_THINK, "DogDropExpire" );
}

//-----------------------------------------------------------------------------
// Purpose:
//-----------------------------------------------------------------------------
void CTFPowerup::ItemTouch( CBaseEntity *pOther )
{
	// Claim before the base touch, which UTIL_Remove's us on a successful
	// pickup and runs UpdateOnRemove before returning.
	if ( m_hHeldOrigin.Get() )
		m_bCopyClaimed = true;

	BaseClass::ItemTouch( pOther );

	if ( !IsMarkedForDeletion() )
		m_bCopyClaimed = false;
}

//-----------------------------------------------------------------------------
// Purpose:
//-----------------------------------------------------------------------------
void CTFPowerup::UpdateOnRemove( void )
{
	CTFPowerup *pOrigin = dynamic_cast< CTFPowerup * >( m_hHeldOrigin.Get() );
	m_hHeldOrigin = NULL;
	if ( pOrigin && !pOrigin->IsMarkedForDeletion() && pOrigin->m_hCarrierCopy.Get() == this )
	{
		if ( m_bCopyClaimed )
			pOrigin->RespawnFromCarrier();
		else
			pOrigin->ReleaseHeldNow();
	}

	CTFPowerup *pCopy = dynamic_cast< CTFPowerup * >( m_hCarrierCopy.Get() );
	m_hCarrierCopy = NULL;
	if ( pCopy )
		pCopy->m_hHeldOrigin = NULL;

	BaseClass::UpdateOnRemove();
}

//-----------------------------------------------------------------------------
// Purpose: Dropped copy timed out. Removal puts the world pickup back.
//-----------------------------------------------------------------------------
void CTFPowerup::DogDropExpireThink( void )
{
	UTIL_Remove( this );
}

//-----------------------------------------------------------------------------
// Purpose: World pickup returns immediately. Used when the dog's copy expires.
//-----------------------------------------------------------------------------
void CTFPowerup::ReleaseHeldNow( void )
{
	m_hCarrierCopy = NULL;

	// Lunchboxes, death-dropped spells, and packs that do not materialize
	// again just disappear. Don't send them home.
	if ( !RespawnsAtOrigin() )
	{
		UTIL_Remove( this );
		return;
	}

	Respawn();
	SetThink( NULL );
	SetNextThink( TICK_NEVER_THINK );
	Materialize_Internal();
}

//-----------------------------------------------------------------------------
// Purpose: Someone took the dog's copy. Start the usual respawn delay.
//-----------------------------------------------------------------------------
void CTFPowerup::RespawnFromCarrier( void )
{
	m_hCarrierCopy = NULL;
	Respawn();
}

//-----------------------------------------------------------------------------
// Purpose:
//-----------------------------------------------------------------------------
void CTFPowerup::InputEnable( inputdata_t &inputdata )
{
	SetDisabled( false );
}

//-----------------------------------------------------------------------------
// Purpose:
//-----------------------------------------------------------------------------
void CTFPowerup::InputDisable( inputdata_t &inputdata )
{
	SetDisabled( true );
}

//-----------------------------------------------------------------------------
// Purpose:
//-----------------------------------------------------------------------------
bool CTFPowerup::IsDisabled( void )
{
	return m_bDisabled;
}

//-----------------------------------------------------------------------------
// Purpose:
//-----------------------------------------------------------------------------
void CTFPowerup::InputToggle( inputdata_t &inputdata )
{
	if ( m_bDisabled )
	{
		SetDisabled( false );
	}
	else
	{
		SetDisabled( true );
	}
}

//-----------------------------------------------------------------------------
// Purpose:
//-----------------------------------------------------------------------------
void CTFPowerup::SetDisabled( bool bDisabled )
{
	m_bDisabled = bDisabled;

	if ( bDisabled )
	{
		AddEffects( EF_NODRAW );
	}
	else
	{
		// only turn it back on if we're not in the middle of respawning
		if ( !m_bRespawning )
		{
            RemoveEffects( EF_NODRAW );
		}
		else if ( !m_bAutoMaterialize && !m_hCarrierCopy.Get() )
		{
			// We wait for a set-enabled to re-materialize if we were 
			// set to not auto-materialize
			Materialize_Internal();
		}
	}
}

//-----------------------------------------------------------------------------
// Purpose:
//-----------------------------------------------------------------------------
const char *CTFPowerup::GetPowerupModel( void )
{
	if ( m_iszModel != NULL_STRING )
	{
		if ( g_pFullFileSystem->FileExists( STRING( m_iszModel ), "GAME" ) )
		{
			return ( STRING( m_iszModel ) );
		}
	}

	return GetDefaultPowerupModel();
}

//-----------------------------------------------------------------------------
// Purpose:
//-----------------------------------------------------------------------------
bool CTFPowerup::ItemCanBeTouchedByPlayer( CBasePlayer *pPlayer )
{
	if ( pPlayer == GetOwnerEntity() )
	{
		if ( ( m_flThrowerTouchTime > 0 ) && ( gpGlobals->curtime < m_flThrowerTouchTime ) )
		{
			return false;
		}
	}

	return BaseClass::ItemCanBeTouchedByPlayer( pPlayer );
}
