//========= Copyright Valve Corporation, All rights reserved. ============//
// Mercenary dropped-weapon arsenal. Include from a cpp after the TF player header.
//=============================================================================
#ifndef TF_MERCENARY_ARSENAL_H
#define TF_MERCENARY_ARSENAL_H
#ifdef _WIN32
#pragma once
#endif

#include "ai_activity.h"

class CTFPlayer;
class CTFWeaponBase;

int			Mercenary_DefaultSlot( const CTFWeaponBase *pWeapon );
const char	*Mercenary_HoldName( const CTFWeaponBase *pWeapon );
Activity	Mercenary_TranslateActivity( CTFPlayer *pPlayer, Activity actDesired );

#ifdef GAME_DLL
void		Mercenary_PickupThink( CTFPlayer *pPlayer );
bool		Mercenary_TryManualPickup( CTFPlayer *pPlayer );
bool		Mercenary_ShouldKeep( CTFWeaponBase *pWeapon );
bool		Mercenary_HasArsenalMelee( CTFPlayer *pPlayer );
bool		Mercenary_GivePackAmmo( CTFPlayer *pPlayer, float flRatio );
#endif

#endif // TF_MERCENARY_ARSENAL_H
