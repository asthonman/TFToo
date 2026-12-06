//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: CTF AmmoPack.
//
//=============================================================================//
#ifndef TF_POWERUP_H
#define TF_POWERUP_H

#ifdef _WIN32
#pragma once
#endif

#include "items.h"


#define TF_POWERUP_LIFETIME		30.0f		// normal powerup timeout


enum powerupsize_t
{
	POWERUP_SMALL,
	POWERUP_MEDIUM,
	POWERUP_FULL,

	POWERUP_SIZES,
};

extern float PackRatios[POWERUP_SIZES];

//=============================================================================
//
// CTF Powerup class.
//

class CTFPowerup : public CItem
{
public:
	DECLARE_CLASS( CTFPowerup, CItem );

	CTFPowerup();

	void			Spawn( void );
	CBaseEntity*	Respawn( void );
	virtual void	Precache();
	void			Materialize( void );
	virtual bool	ValidTouch( CBasePlayer *pPlayer );
	virtual bool	MyTouch( CBasePlayer *pPlayer );

	void			DropSingleInstance( Vector &vecLaunchVel, CBaseCombatCharacter *pThrower, float flThrowerTouchDelay, float flResetTime = 0.1f );

	// World pickup stays gone while the guard dog carries a copy of it.
	// Only packs that reappear on their own get a copy. Lunchboxes and
	// pickups with AutoMaterialize off just vanish when the drop timer ends.
	void			HoldForCopy( CTFPowerup *pCopy );
	void			SetHeldOrigin( CTFPowerup *pOrigin );
	void			PrepareForCarry( void );
	bool			RespawnsAtOrigin( void ) const;

	bool			IsDisabled( void );
	void			SetDisabled( bool bDisabled );

	virtual float	GetRespawnDelay( void ) { return g_pGameRules->FlItemRespawnTime( this ); }

	// Input handlers
	void			InputEnable( inputdata_t &inputdata );
	void			InputDisable( inputdata_t &inputdata );
	void			InputToggle( inputdata_t &inputdata );

	virtual powerupsize_t	GetPowerupSize( void ) { return POWERUP_FULL; }

	virtual const char *GetPowerupModel( void );
	virtual const char *GetDefaultPowerupModel( void ) = 0;

	virtual bool	ItemCanBeTouchedByPlayer( CBasePlayer *pPlayer );

	virtual float	GetLifeTime() { return TF_POWERUP_LIFETIME; }

	virtual void	ItemTouch( CBaseEntity *pOther );
	virtual void	UpdateOnRemove( void );

protected:
	void			Materialize_Internal( void );
	void			DogDropExpireThink( void );
	void			ReleaseHeldNow( void );
	void			RespawnFromCarrier( void );

	bool			m_bDisabled;
	bool			m_bRespawning;
	bool			m_bThrownSingleInstance;
	bool			m_bAutoMaterialize;
	bool			m_bDogCarried;
	bool			m_bCopyClaimed;

	string_t		m_iszModel;

	float			m_flThrowerTouchTime;
	// Seconds left on a vanish timer, frozen while the dog carries it. -1 if none.
	float			m_flCarryTimeLeft;

	EHANDLE			m_hHeldOrigin;
	EHANDLE			m_hCarrierCopy;

	DECLARE_DATADESC();
};

#endif // TF_POWERUP_H


