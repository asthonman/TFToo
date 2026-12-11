//========= Copyright Valve Corporation, All rights reserved. ============//
#include "cbase.h"
#include "tf_weapon_ff.h"

#ifdef CLIENT_DLL
#include "c_tf_player.h"
#else
#include "tf_player.h"
#endif

// ---------- tables ----------

CREATE_SIMPLE_WEAPON_TABLE( TFFFRpg, tf_weapon_ff_rpg )
CREATE_SIMPLE_WEAPON_TABLE( TFFFPipe, tf_weapon_ff_pipe )
CREATE_SIMPLE_WEAPON_TABLE( TFFFGrenadeLauncher, tf_weapon_ff_gl )
CREATE_SIMPLE_WEAPON_TABLE( TFFFShotgun, tf_weapon_ff_shotgun )
CREATE_SIMPLE_WEAPON_TABLE( TFFFSuperShotgun, tf_weapon_ff_ssg )
CREATE_SIMPLE_WEAPON_TABLE( TFFFJumpgun, tf_weapon_ff_jumpgun )
CREATE_SIMPLE_WEAPON_TABLE( TFFFNailgun, tf_weapon_ff_nailgun )
CREATE_SIMPLE_WEAPON_TABLE( TFFFSuperNailgun, tf_weapon_ff_sng )
CREATE_SIMPLE_WEAPON_TABLE( TFFFPistol, tf_weapon_ff_pistol )
CREATE_SIMPLE_WEAPON_TABLE( TFFFRevolver, tf_weapon_ff_revolver )
CREATE_SIMPLE_WEAPON_TABLE( TFFFTranq, tf_weapon_ff_tranq )
CREATE_SIMPLE_WEAPON_TABLE( TFFFTommygun, tf_weapon_ff_tommy )
CREATE_SIMPLE_WEAPON_TABLE( TFFFAssaultRifle, tf_weapon_ff_ar )
CREATE_SIMPLE_WEAPON_TABLE( TFFFAssaultCannon, tf_weapon_ff_ac )
CREATE_SIMPLE_WEAPON_TABLE( TFFFSniperRifle, tf_weapon_ff_sniper )
CREATE_SIMPLE_WEAPON_TABLE( TFFFRailgun, tf_weapon_ff_rail )
CREATE_SIMPLE_WEAPON_TABLE( TFFFFlameThrower, tf_weapon_ff_flame )
CREATE_SIMPLE_WEAPON_TABLE( TFFFMedkit, tf_weapon_ff_medkit )
CREATE_SIMPLE_WEAPON_TABLE( TFFFCrowbar, tf_weapon_ff_crowbar )
CREATE_SIMPLE_WEAPON_TABLE( TFFFKnife, tf_weapon_ff_knife )
CREATE_SIMPLE_WEAPON_TABLE( TFFFSpanner, tf_weapon_ff_spanner )

void CTFFFRpg::ModifyProjectile( CBaseEntity *pProj )
{
	BaseClass::ModifyProjectile( pProj );
	if ( !pProj )
		return;

	// Fortress Forever rockets leave the barrel at 1000, not TF2's 1100.
	Vector vecVel = pProj->GetAbsVelocity();
	float flSpeed = vecVel.Length();
	if ( flSpeed > 1.0f )
		pProj->SetAbsVelocity( vecVel * ( 1000.0f / flSpeed ) );
}

void CTFFFPipe::PrimaryAttack( void )
{
	if ( m_iClip1 <= 0 && UsesClipsForAmmo1() )
		return;
	if ( m_flNextPrimaryAttack > gpGlobals->curtime )
		return;
	if ( !CanAttack() )
		return;

	// Immediate fire. Speed stays at the uncharged minimum (900).
	m_iWeaponMode = TF_WEAPON_PRIMARY_MODE;
	SetInternalChargeBeginTime( gpGlobals->curtime );
	LaunchGrenade();
}

float CTFFFPipe::GetProjectileSpeed( void )
{
	return 900.0f;
}

bool CTFFFPipe::HasAnyAmmo( void )
{
	// Empty launcher stays selectable while pipes are still out, so they can be detonated.
	if ( GetPipeBombCount() > 0 )
		return true;
	return BaseClass::HasAnyAmmo();
}

bool CTFFFSuperShotgun::Reload( void )
{
	m_bReloadsSingly = true;
	return CTFWeaponBase::Reload();
}

void CTFFFSuperShotgun::IncrementAmmo( void )
{
	CTFPlayer *pPlayer = GetTFPlayerOwner();
	if ( !pPlayer || m_bReloadedThroughAnimEvent )
		return;

	for ( int i = 0; i < 2; ++i )
	{
		if ( pPlayer->GetAmmoCount( m_iPrimaryAmmoType ) <= 0 )
			break;
		if ( m_iClip1 >= GetMaxClip1() )
			break;
		m_iClip1++;
		pPlayer->RemoveAmmo( 1, m_iPrimaryAmmoType );
	}
}

#ifdef GAME_DLL
void CTFFFTranq::ApplyOnHitAttributes( CBaseEntity *pVictimBaseEntity, CTFPlayer *pAttacker, const CTakeDamageInfo &info )
{
	BaseClass::ApplyOnHitAttributes( pVictimBaseEntity, pAttacker, info );

	CTFPlayer *pVictim = ToTFPlayer( pVictimBaseEntity );
	if ( !pVictim || !pAttacker || !pVictim->IsAlive() )
		return;
	if ( pVictim->GetTeamNumber() == pAttacker->GetTeamNumber() )
		return;

	pVictim->m_Shared.StunPlayer( 2.0f, 0.5f, TF_STUN_MOVEMENT, pAttacker );
}
#endif

void CTFFFAssaultRifle::PrimaryAttack( void )
{
	// Full auto. The Mercenary's own AK stays a burst rifle.
	CTFWeaponBaseGun::PrimaryAttack();
}

void CTFFFSniperRifle::ItemPostFrame( void )
{
	CTFPlayer *pOwner = ToTFPlayer( GetOwner() );
	bool bMoving = pOwner && pOwner->GetAbsVelocity().Length2D() > 5.0f;
	if ( bMoving )
		m_flChargedDamage = 0.0f;

	BaseClass::ItemPostFrame();

	if ( bMoving )
		m_flChargedDamage = 0.0f;
}

void CTFFFFlameThrower::SecondaryAttack( void )
{
	CTFPlayer *pOwner = ToTFPlayer( GetOwner() );
	if ( !pOwner || !CanAttack() )
		return;
	if ( m_flNextSecondaryAttack > gpGlobals->curtime )
		return;
	if ( pOwner->GetWaterLevel() >= WL_Eyes )
		return;

	const int iCost = 20;
	if ( pOwner->GetAmmoCount( m_iPrimaryAmmoType ) < iCost )
		return;

	// Incendiary cannon shot. Not an airblast.
	m_iWeaponMode = TF_WEAPON_SECONDARY_MODE;
	FireFlare( pOwner );
	pOwner->RemoveAmmo( iCost, m_iPrimaryAmmoType );
	m_flNextSecondaryAttack = gpGlobals->curtime + 1.25f;
	m_iWeaponMode = TF_WEAPON_PRIMARY_MODE;
}

void CTFFFMedkit::Smack( void )
{
	BaseClass::Smack();

#ifdef GAME_DLL
	trace_t tr;
	if ( !DoSwingTrace( tr ) || !tr.m_pEnt )
		return;

	CTFPlayer *pOwner = GetTFPlayerOwner();
	CTFPlayer *pOther = ToTFPlayer( tr.m_pEnt );
	if ( !pOwner || !pOther || pOther == pOwner || !pOther->IsAlive() )
		return;

	if ( pOther->GetTeamNumber() == pOwner->GetTeamNumber() )
	{
		int iCap = (int)( pOther->GetMaxHealth() * 1.5f );
		int iRoom = iCap - pOther->GetHealth();
		if ( iRoom > 0 )
			pOther->TakeHealth( MIN( 40, iRoom ), DMG_IGNORE_MAXHEALTH );
	}
	else
	{
		pOther->m_Shared.MakeBleed( pOwner, this, 5.0f );
	}
#endif
}
