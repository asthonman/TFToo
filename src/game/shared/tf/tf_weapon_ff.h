//========= Copyright Valve Corporation, All rights reserved. ============//
// Fortress Forever style weapons the Mercenary receives from dropped guns.
// GetWeaponID stays on the parent so damage types and kill icons keep working.
//=============================================================================
#ifndef TF_WEAPON_FF_H
#define TF_WEAPON_FF_H
#ifdef _WIN32
#pragma once
#endif

#include "tf_weapon_rocketlauncher.h"
#include "tf_weapon_pipebomblauncher.h"
#include "tf_weapon_grenadelauncher.h"
#include "tf_weapon_shotgun.h"
#include "tf_weapon_syringegun.h"
#include "tf_weapon_pistol.h"
#include "tf_weapon_revolver.h"
#include "tf_weapon_smg.h"
#include "tf_weapon_minigun.h"
#include "tf_weapon_sniperrifle.h"
#include "tf_weapon_raygun.h"
#include "tf_weapon_flamethrower.h"
#include "tf_weapon_club.h"
#include "tf_weapon_knife.h"
#include "tf_weapon_wrench.h"

#ifdef CLIENT_DLL
#define CTFFFRpg				C_TFFFRpg
#define CTFFFPipe				C_TFFFPipe
#define CTFFFGrenadeLauncher	C_TFFFGrenadeLauncher
#define CTFFFShotgun			C_TFFFShotgun
#define CTFFFSuperShotgun		C_TFFFSuperShotgun
#define CTFFFJumpgun			C_TFFFJumpgun
#define CTFFFNailgun			C_TFFFNailgun
#define CTFFFSuperNailgun		C_TFFFSuperNailgun
#define CTFFFPistol				C_TFFFPistol
#define CTFFFRevolver			C_TFFFRevolver
#define CTFFFTranq				C_TFFFTranq
#define CTFFFTommygun			C_TFFFTommygun
#define CTFFFAssaultRifle		C_TFFFAssaultRifle
#define CTFFFAssaultCannon		C_TFFFAssaultCannon
#define CTFFFSniperRifle		C_TFFFSniperRifle
#define CTFFFRailgun			C_TFFFRailgun
#define CTFFFFlameThrower		C_TFFFFlameThrower
#define CTFFFMedkit				C_TFFFMedkit
#define CTFFFCrowbar			C_TFFFCrowbar
#define CTFFFKnife				C_TFFFKnife
#define CTFFFSpanner			C_TFFFSpanner
#endif

class CTFFFRpg : public CTFRocketLauncher
{
public:
	DECLARE_CLASS( CTFFFRpg, CTFRocketLauncher );
	DECLARE_NETWORKCLASS();
	DECLARE_PREDICTABLE();
	virtual void ModifyProjectile( CBaseEntity *pProj );
};

class CTFFFPipe : public CTFPipebombLauncher
{
public:
	DECLARE_CLASS( CTFFFPipe, CTFPipebombLauncher );
	DECLARE_NETWORKCLASS();
	DECLARE_PREDICTABLE();
	virtual void	PrimaryAttack( void );
	virtual float	GetProjectileSpeed( void );
	virtual bool	HasAnyAmmo( void );
};

class CTFFFGrenadeLauncher : public CTFGrenadeLauncher
{
public:
	DECLARE_CLASS( CTFFFGrenadeLauncher, CTFGrenadeLauncher );
	DECLARE_NETWORKCLASS();
	DECLARE_PREDICTABLE();
	virtual bool	CanCharge( void ) { return false; }
	virtual float	GetProjectileSpeed( void ) { return 900.0f; }
};

class CTFFFShotgun : public CTFShotgun
{
public:
	DECLARE_CLASS( CTFFFShotgun, CTFShotgun );
	DECLARE_NETWORKCLASS();
	DECLARE_PREDICTABLE();
};

class CTFFFSuperShotgun : public CTFScatterGun
{
public:
	DECLARE_CLASS( CTFFFSuperShotgun, CTFScatterGun );
	DECLARE_NETWORKCLASS();
	DECLARE_PREDICTABLE();
	virtual bool Reload( void );
protected:
	virtual void IncrementAmmo( void );
};

class CTFFFJumpgun : public CTFScatterGun
{
public:
	DECLARE_CLASS( CTFFFJumpgun, CTFScatterGun );
	DECLARE_NETWORKCLASS();
	DECLARE_PREDICTABLE();
};

class CTFFFNailgun : public CTFSyringeGun
{
public:
	DECLARE_CLASS( CTFFFNailgun, CTFSyringeGun );
	DECLARE_NETWORKCLASS();
	DECLARE_PREDICTABLE();
};

class CTFFFSuperNailgun : public CTFSyringeGun
{
public:
	DECLARE_CLASS( CTFFFSuperNailgun, CTFSyringeGun );
	DECLARE_NETWORKCLASS();
	DECLARE_PREDICTABLE();
};

class CTFFFPistol : public CTFPistol
{
public:
	DECLARE_CLASS( CTFFFPistol, CTFPistol );
	DECLARE_NETWORKCLASS();
	DECLARE_PREDICTABLE();
};

class CTFFFRevolver : public CTFRevolver
{
public:
	DECLARE_CLASS( CTFFFRevolver, CTFRevolver );
	DECLARE_NETWORKCLASS();
	DECLARE_PREDICTABLE();
};

class CTFFFTranq : public CTFRevolver
{
public:
	DECLARE_CLASS( CTFFFTranq, CTFRevolver );
	DECLARE_NETWORKCLASS();
	DECLARE_PREDICTABLE();
#ifdef GAME_DLL
	virtual void ApplyOnHitAttributes( CBaseEntity *pVictimBaseEntity, CTFPlayer *pAttacker, const CTakeDamageInfo &info );
#endif
};

class CTFFFTommygun : public CTFSMG
{
public:
	DECLARE_CLASS( CTFFFTommygun, CTFSMG );
	DECLARE_NETWORKCLASS();
	DECLARE_PREDICTABLE();
};

class CTFFFAssaultRifle : public CTFWeaponAK
{
public:
	DECLARE_CLASS( CTFFFAssaultRifle, CTFWeaponAK );
	DECLARE_NETWORKCLASS();
	DECLARE_PREDICTABLE();
	virtual void PrimaryAttack( void );
};

class CTFFFAssaultCannon : public CTFMinigun
{
public:
	DECLARE_CLASS( CTFFFAssaultCannon, CTFMinigun );
	DECLARE_NETWORKCLASS();
	DECLARE_PREDICTABLE();
};

class CTFFFSniperRifle : public CTFSniperRifle
{
public:
	DECLARE_CLASS( CTFFFSniperRifle, CTFSniperRifle );
	DECLARE_NETWORKCLASS();
	DECLARE_PREDICTABLE();
	virtual void ItemPostFrame( void );
};

class CTFFFRailgun : public CTFRaygun
{
public:
	DECLARE_CLASS( CTFFFRailgun, CTFRaygun );
	DECLARE_NETWORKCLASS();
	DECLARE_PREDICTABLE();
};

class CTFFFFlameThrower : public CTFFlameThrower
{
public:
	DECLARE_CLASS( CTFFFFlameThrower, CTFFlameThrower );
	DECLARE_NETWORKCLASS();
	DECLARE_PREDICTABLE();
	virtual void SecondaryAttack( void );
};

class CTFFFMedkit : public CTFClub
{
public:
	DECLARE_CLASS( CTFFFMedkit, CTFClub );
	DECLARE_NETWORKCLASS();
	DECLARE_PREDICTABLE();
	virtual void Smack( void );
};

class CTFFFCrowbar : public CTFClub
{
public:
	DECLARE_CLASS( CTFFFCrowbar, CTFClub );
	DECLARE_NETWORKCLASS();
	DECLARE_PREDICTABLE();
};

class CTFFFKnife : public CTFKnife
{
public:
	DECLARE_CLASS( CTFFFKnife, CTFKnife );
	DECLARE_NETWORKCLASS();
	DECLARE_PREDICTABLE();
};

class CTFFFSpanner : public CTFWrench
{
public:
	DECLARE_CLASS( CTFFFSpanner, CTFWrench );
	DECLARE_NETWORKCLASS();
	DECLARE_PREDICTABLE();
};

#endif // TF_WEAPON_FF_H
