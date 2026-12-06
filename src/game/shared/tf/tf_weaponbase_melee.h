//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Weapon Base Melee 
//
//=============================================================================

#ifndef TF_WEAPONBASE_MELEE_H
#define TF_WEAPONBASE_MELEE_H
#ifdef _WIN32
#pragma once
#endif

#include "tf_shareddefs.h"
#include "tf_weaponbase.h"

#if defined( CLIENT_DLL )
#define CTFWeaponBaseMelee C_TFWeaponBaseMelee
extern ConVar cl_crosshair_file;
#endif

//=============================================================================
//
// Weapon Base Melee Class
//
class CTFWeaponBaseMelee : public CTFWeaponBase
{
public:

	DECLARE_CLASS( CTFWeaponBaseMelee, CTFWeaponBase );
	DECLARE_NETWORKCLASS(); 
	DECLARE_PREDICTABLE();

#if !defined( CLIENT_DLL ) 
	DECLARE_DATADESC();
#endif

	CTFWeaponBaseMelee();

	// We say yes to this so the weapon system lets us switch to it.
	virtual bool	HasPrimaryAmmo()								{ return true; }
	virtual bool	CanBeSelected()									{ return true; }
	virtual void	Precache();
	virtual void	ItemPreFrame();
	virtual void	ItemPostFrame();
	virtual void	Spawn();
	virtual void	PrimaryAttack();
	virtual void	SecondaryAttack();
	virtual bool	Holster( CBaseCombatWeapon *pSwitchingTo );
	virtual int		GetWeaponID( void ) const						{ return TF_WEAPON_NONE; }
	virtual int		GetSwingRange( void );
	virtual void	WeaponReset( void );
	virtual bool	CanHolster( void ) const;

	virtual bool	CalcIsAttackCriticalHelper( void );
	virtual bool	CalcIsAttackCriticalHelperNoCrits( void );

	virtual void	DoViewModelAnimation( void );

	virtual bool	DoSwingTrace( trace_t &trace );
	virtual void	Smack( void );
	virtual float	GetSmackTime( int iWeaponMode );
	virtual void	DoMeleeDamage( CBaseEntity* ent, trace_t& trace );
	virtual void	DoMeleeDamage( CBaseEntity* ent, trace_t& trace, float flDamageMod );

	virtual float	GetMeleeDamage( CBaseEntity *pTarget, int* piDamageType, int* piCustomDamage );

#ifndef CLIENT_DLL
	virtual float	GetForceScale( void );
	virtual int		GetDamageCustom( void ) { return TF_DMG_CUSTOM_NONE; }
#endif

	// Call when we hit an entity. Use for special weapon effects on hit.
	virtual void	OnEntityHit( CBaseEntity *pEntity, CTakeDamageInfo *info );

	virtual void	SendPlayerAnimEvent( CTFPlayer *pPlayer );

	bool			ConnectedHit( void ) { return m_bConnected; }

	virtual char const		*GetShootSound( int iIndex ) const;

public:	

	CTFWeaponInfo	*m_pWeaponInfo;

protected:

	virtual void	Swing( CTFPlayer *pPlayer );
	virtual void	PlaySwingSound( void );

protected:

	float	m_flSmackTime;
	bool	m_bConnected;
	bool	m_bMiniCrit;

#ifdef GAME_DLL
	CUtlVector< CHandle< CTFPlayer > > m_potentialVictimVector;
#endif

private:
	bool DoSwingTraceInternal( trace_t &trace, bool bCleave, CUtlVector< trace_t >* pTargetTraceVector );
	bool OnSwingHit( trace_t &trace );

	CTFWeaponBaseMelee( const CTFWeaponBaseMelee & ) {}
};

#ifdef CLIENT_DLL
#define CTFResupplyWeapon C_TFResupplyWeapon
#define CTFResupplyMiniWeapon C_TFResupplyMiniWeapon
#define CTFResupplyMegaWeapon C_TFResupplyMegaWeapon
#endif

//=============================================================================
// Resupply melee. Occupies the melee anim slot so a pulse can play
// a named swing. +attack throws a lunchbox in the medium ammo pack
// model (swing L) and +attack2 a lunchbox in the medium health kit
// model (swing R). The aura plays swing U. She gets a throw back by
// picking up her own lunchbox. All three play the resupply locker
// sound. Neither traces or deals damage.
//=============================================================================
class CTFResupplyWeapon : public CTFWeaponBaseMelee
{
public:
	DECLARE_CLASS( CTFResupplyWeapon, CTFWeaponBaseMelee );
	DECLARE_NETWORKCLASS();
	DECLARE_PREDICTABLE();

	CTFResupplyWeapon() {}

	virtual void	Precache( void );
	virtual void	Spawn( void );
	virtual void	Equip( CBaseCombatCharacter *pOwner );
	virtual bool	Deploy( void );
	virtual void	ItemPostFrame( void );
	virtual void	PrimaryAttack( void );
	virtual void	SecondaryAttack( void );
	virtual void	UpdateOnRemove( void );
	virtual const char *GetViewModel( int iViewModel = 0 ) const;
	virtual const char *GetWorldModel( void ) const;

#ifdef CLIENT_DLL
	virtual bool	ShouldDraw( void ) { return false; }
#endif

	// Animation only. The aura calls this after it resupplies someone else.
	void			PlayPulseSwing( void );

	// How many chunks the throw meter draws. Stock is two packs, mini is
	// four, mega is one bar.
	virtual int		GetThrowChargeCount( void ) const { return 2; }

protected:
	// 100 meter. Stock spends 50 (two throws). A throw comes back in 30 seconds.
	virtual float	GetThrowCost( void ) const { return TF_RESUPPLY_THROW_COST; }
	// powerupsize_t: 0 small, 1 medium, 2 full.
	virtual int		GetThrownPackSize( void ) const { return 1; }

private:
	void			HideMesh( void );
	void			ThrowPack( bool bAmmo, char chSwing );
	// chSwing is L (primary), R (secondary), or U (pulse).
	void			PlaySwing( char chSwing );

	// One of each. Throwing that kind again deletes the previous one.
	EHANDLE			m_hThrownHealth;
	EHANDLE			m_hThrownAmmo;

	CTFResupplyWeapon( const CTFResupplyWeapon & ) {}
};

// Four small lunchboxes. Same throw, quarter of the meter each.
class CTFResupplyMiniWeapon : public CTFResupplyWeapon
{
public:
	DECLARE_CLASS( CTFResupplyMiniWeapon, CTFResupplyWeapon );
	DECLARE_NETWORKCLASS();
	DECLARE_PREDICTABLE();

	CTFResupplyMiniWeapon() {}

	virtual int		GetThrowChargeCount( void ) const { return 4; }

protected:
	virtual float	GetThrowCost( void ) const { return TF_RESUPPLY_THROW_MAX * 0.25f; }
	virtual int		GetThrownPackSize( void ) const { return 0; }

private:
	CTFResupplyMiniWeapon( const CTFResupplyMiniWeapon & ) {}
};

// One large lunchbox. The whole meter.
class CTFResupplyMegaWeapon : public CTFResupplyWeapon
{
public:
	DECLARE_CLASS( CTFResupplyMegaWeapon, CTFResupplyWeapon );
	DECLARE_NETWORKCLASS();
	DECLARE_PREDICTABLE();

	CTFResupplyMegaWeapon() {}

	virtual int		GetThrowChargeCount( void ) const { return 1; }

protected:
	virtual float	GetThrowCost( void ) const { return TF_RESUPPLY_THROW_MAX; }
	virtual int		GetThrownPackSize( void ) const { return 2; }

private:
	CTFResupplyMegaWeapon( const CTFResupplyMegaWeapon & ) {}
};

#ifdef CLIENT_DLL
#define CTFBrickSlamWeapon C_TFBrickSlamWeapon
#endif

//=============================================================================
// Brick's melee. Primary fire plays attack*_MELEE_L.
// In the air the gesture holds at 1.033s (smash_slow_start's end) until he
// lands. The hurtbox opens then: one tick on the ground, or until he lands
// if he is still airborne. For the first 1.033s in the air he does not fall.
// After that he drops and can air-strafe, but he cannot step or jump.
// Right click is not this weapon. Grow is a player-level meter.
//=============================================================================
class CTFBrickSlamWeapon : public CTFWeaponBaseMelee
{
public:
	DECLARE_CLASS( CTFBrickSlamWeapon, CTFWeaponBaseMelee );
	DECLARE_NETWORKCLASS();
	DECLARE_PREDICTABLE();

	CTFBrickSlamWeapon();

	virtual void	Precache( void );
	virtual void	Spawn( void );
	virtual void	Equip( CBaseCombatCharacter *pOwner );
	virtual bool	Deploy( void );
	virtual bool	Holster( CBaseCombatWeapon *pSwitchingTo = NULL );
	virtual bool	CanHolster( void ) const;
	virtual void	ItemPostFrame( void );
	virtual void	PrimaryAttack( void );
	virtual const char *GetViewModel( int iViewModel = 0 ) const;
	virtual const char *GetWorldModel( void ) const;

	bool			IsSlamming( void ) const { return m_bSlamming; }
	// Airborne past 1.033s, so the swing holds instead of finishing.
	bool			IsSlamFrozen( void ) const;
	// True once 1.033s have passed. That is smash_slow_start's end.
	bool			HasSlamImpacted( void ) const;
	int				SlamSequence( void ) const { return m_iSlamSequence; }

#ifdef CLIENT_DLL
	virtual bool	ShouldDraw( void ) { return false; }
#endif

private:
	void			HideMesh( void );
	void			StartSlam( void );
	void			UpdateSlam( void );
	void			EndSlam( void );
#ifdef GAME_DLL
	void			SlamDamage( void );
	CUtlVector<EHANDLE> m_hSlamVictims;
	// Ground swings get one damage tick, the way a kill taunt does.
	bool			m_bSlamGroundSwingDone;
	// Set if any frame of this swing was airborne, including the windup.
	// The landing tick is on the ground, and that hit can still crit.
	bool			m_bSlamAerial;
	// Highest downward speed while this swing was still in the air.
	// Landing clears fall velocity before the weapon's post frame.
	float			m_flSlamPeakFall;
#endif

	CNetworkVar( bool, m_bSlamming );
	// Predicted on the client too. The freeze and the hurtbox both key off
	// this clock, and a missed prediction used to let the swing play through.
	CNetworkVar( int, m_iSlamSequence );
	CNetworkVar( float, m_flSlamStartTime );

	CTFBrickSlamWeapon( const CTFBrickSlamWeapon & ) {}
};

#ifdef CLIENT_DLL
#define CTFWeaponDemoShield C_TFWeaponDemoShield
#endif

//-----------------------------------------------------------------------------
// Demoman shields, as a melee. Mouse2 charges (SecondaryAttack already calls
// DoClassSpecialSkill). Mouse1 is the stock swing, which cancels the charge.
// Any shield in the loadout still provides its attributes. Charge only starts
// while this weapon is the active one.
//-----------------------------------------------------------------------------
class CTFWeaponDemoShield : public CTFWeaponBaseMelee
{
public:
	DECLARE_CLASS( CTFWeaponDemoShield, CTFWeaponBaseMelee );
	DECLARE_NETWORKCLASS();
	DECLARE_PREDICTABLE();

	CTFWeaponDemoShield();

	virtual void	Precache( void );
	virtual void	Equip( CBaseCombatCharacter *pOwner );
	virtual void	UpdateOnRemove( void );
	virtual void	PrimaryAttack( void );
	virtual void	ItemPostFrame( void );
	virtual bool	Holster( CBaseCombatWeapon *pSwitchingTo );

	void	DoSpecialAction( CTFPlayer *pPlayer );
	void	EndSpecialAction( CTFPlayer *pPlayer );
	bool	CanCharge( CTFPlayer *pPlayer );
	void	DoCharge( CTFPlayer *pPlayer );
	void	ShieldBash( CTFPlayer *pPlayer, float flCurrentChargeMeter );
	float	CalculateChargeDamage( float flCurrentChargeMeter );
	Vector	GetShieldDamageForce( float flCurrentChargeMeter );
	void	HaterTryLatch( CTFPlayer *pOwner, CTFPlayer *pVictim );

private:
	void	HaterReleaseLatch( CTFPlayer *pOwner );
	void	HaterMaintainLatch( void );
	void	HaterLatchThink( void );

#ifdef GAME_DLL
	bool	m_bImpactedSomething;
	bool	m_bBiteFromCharge;
	bool	m_bHaterLatched;
	float	m_flNextHaterSlow;
#endif

	CTFWeaponDemoShield( const CTFWeaponDemoShield & ) {}
};

CTFWeaponDemoShield *GetEquippedDemoShield( CTFPlayer *pPlayer );

#endif // TF_WEAPONBASE_MELEE_H
