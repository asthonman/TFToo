//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Mobility gels (Emulsion / Portal 2 paint), stored in the game DLL.
// TF2 has no paintmap sampler, so the stamps are a network log and the coat
// itself lives in a lightmap-scale atlas (see tf_paint_atlas).
//
//=============================================================================
#ifndef TF_PAINT_H
#define TF_PAINT_H
#ifdef _WIN32
#pragma once
#endif

#include "bspflags.h"

// Same order as emulsion-sdk paint_enum.h. Do not renumber.
enum PaintPowerType
{
	BOUNCE_POWER = 0,
	REFLECT_POWER,
	SPEED_POWER,
	PORTAL_POWER,		// adhesion / stick gel (Emulsion's green gel)
	NO_POWER,			// erase
	FIFTH_POWER,
	SIXTH_POWER,
	SEVENTH_POWER,
	EIGHTH_POWER,		// healing salve
	NINTH_POWER,		// power putty
	// Not a count. Left as the last emulsion power so old compares stay put.
	PAINT_POWER_TYPE_COUNT = SEVENTH_POWER
};

#define TF_PAINT_STAMP_MAX	80
#define TF_PAINT_BLOB_MAX	48
#define TF_PAINT_ENTITY_COAT_MAX	16
// Thrown propulsion gel. An ally coat lasts half of this.
#define TF_PROPULSION_PUDDLE_TIME	30.f

// Collision is this far out along the surface normal. Drawing stays on the face.
#define TF_GEL_COLLISION_LIFT	4.f

struct TFPaintContact_t
{
	int		type;
	Vector	pos;
	Vector	normal;
	bool	painted;

	TFPaintContact_t()
	{
		type = NO_POWER;
		pos.Init();
		normal.Init( 0.f, 0.f, 1.f );
		painted = false;
	}
};

class CBaseEntity;

extern ConVar tf_paint_enabled;
extern ConVar tf_paint_trace_radius;
extern ConVar tf_paint_speed;
extern ConVar tf_paint_speed_accel;
extern ConVar tf_paint_speed_friction;
extern ConVar tf_paint_stick_speed;
extern ConVar tf_paint_bounce_min;
extern ConVar tf_paint_bounce_wall;
extern ConVar tf_paint_splat_radius;
extern ConVar tf_paint_grease_lifetime;
extern ConVar tf_paint_ice_time;
extern ConVar tf_paint_ice_friction;
extern ConVar tf_paint_ice_accel;
extern ConVar tf_paint_glue_time;
extern ConVar tf_paint_repulse_enemy_time;
extern ConVar tf_paint_repulse_ally_time;

void TFPaint_GetColor( int type, int &r, int &g, int &b, int team = 0 );
const char *TFPaint_Name( int type );

// Gel decals stick to world brushes and static props. The trace is MASK_SHOT
// with no hitboxes, so players and bullet-pass materials (CONTENTS_GRATE)
// are not a surface. Dynamic props and func_brush are not either.
#define TF_PAINT_VIS_MASK ( MASK_SHOT & ~( CONTENTS_HITBOX ) )

TFPaintContact_t TFPaint_Query( const Vector &origin, float extra );

// Team that painted the nearest stamp of this type covering origin. 0 if none.
int TFPaint_QueryStampTeam( const Vector &origin, int type );

struct TFPaintStampInfo_t
{
	bool	found;
	int		team;
	float	die;		// absolute time, 0 = until erased

	TFPaintStampInfo_t()
	{
		found = false;
		team = 0;
		die = 0.f;
	}
};

// extra is added to the stamp radius. 28 matches QueryStampTeam.
TFPaintStampInfo_t TFPaint_QueryStampInfo( const Vector &origin, int type, float extra = 28.f );

#ifdef GAME_DLL
// Who painted the nearest stamp of this type. NULL if the splat has no owner.
CBaseEntity *TFPaint_QueryStampOwner( const Vector &origin, int type );
#endif

// flCoatLife is how long the splat stays. 0 lasts until something erases it.
// Grease gun passes tf_paint_grease_lifetime. pOwner is who fired the blob.
// iTeam is stored on the stamp so grease can speed allies and ice enemies.
void TFPaint_AddBlob( const Vector &pos, const Vector &vel, int type, CBaseEntity *pOwner = NULL, float flCoatLife = 0.f );
void TFPaint_PaintSphere( const Vector &pos, const Vector &normal, int type, float radius, float flCoatLife = 0.f, int iTeam = 0, bool bForce = false, CBaseEntity *pOwner = NULL );
void TFPaint_EraseSphere( const Vector &pos, float radius );
void TFPaint_PlaySound( CBaseEntity *pEnt, const char *pszSound );

// Timed chemist coats. Repulsion is BOUNCE_POWER. Nitric fluid is FIFTH_POWER.
// Grease and nitric are the only gels that stick to a water surface.
void TFPaint_AddTimedCoat( const Vector &pos, const Vector &normal, int type, float radius, float lifetime, bool bNitric, CBaseEntity *pOwner );
void TFPaint_EraseCoatsNear( const Vector &pos, float radius );
// Drop a debuff coat on this player. Allied propulsion speed and a Brick's
// repulsion buff are left alone.
void TFPaint_ClearDebuffCoat( CBaseEntity *pEnt );
void TFPaint_IgniteNitricSegment( const Vector &start, const Vector &end );
// Any impact (bullet, projectile, melee, blast) within extra units of a nitric
// or grease puddle lights it.
void TFPaint_IgniteNitricAt( const Vector &pos, float extra );

// True when pos sits on a water plane: water just under it, air just over it.
bool TFPaint_IsWaterSurface( const Vector &pos, const Vector &normal );

#ifdef GAME_DLL
// Brushes and static props only. Players, dynamic props, and func_brush are skipped.
void TFPaint_TraceDecal( const Vector &start, const Vector &end, const Vector &mins, const Vector &maxs, trace_t &tr );
// True when a real wall blocks a gel splash. $compilepassbullets (CONTENTS_GRATE) does not.
bool TFPaint_SplashBlocked( const Vector &from, const Vector &to );
#endif

// Bounce a projectile off repulsion gel instead of its normal surface hit.
// Speed is kept. nOutward points out of the solid. Returns true if it bounced.
// bForce skips the world-gel test so a coated player, building, or prop can bounce it.
bool TFPaint_ReflectProjectile( CBaseEntity *pEnt, const Vector &hitPos, const Vector &nOutward, bool bForce = false );

// True while this player, building, or physics prop is wearing repulsion gel.
bool TFPaint_IsRepulsionCoated( CBaseEntity *pEnt );

// Propulsion or repulsion gel on this entity, or on an owner/parent (weapons,
// cosmetics, viewmodels). type is SPEED_POWER or BOUNCE_POWER. team is the painter.
bool TFPaint_QueryGelCoat( CBaseEntity *pEnt, int &type, int &team );

// Enemy repulsion coat. Allies and a Brick's friendly buff are not trampolines.
bool TFPaint_WearsEnemyRepulsion( CBaseEntity *pEnt );

// Portal 2 PropPaintPowerUser::ActivateBouncePower. No new cvars: trade 0.73,
// wall-up 275, and tf_paint_bounce_min (500). The player wall-jump helper is not
// copied; that is aim assist, not how a coated cube leaves a surface.
Vector TFPaint_GelObjectBounceVelocity( const Vector &preVelocity, const Vector &surfaceNormal );

#ifdef CLIENT_DLL
class IRagdoll;
class CGameTrace;
// Gibs, dropped hats, and the client ragdoll. Ice while propulsion remains,
// and the cube bounce while repulsion remains. pContact is a touch trace, or
// NULL to read the friction snapshot.
void TFPaint_ClientCoatTick( CBaseEntity *pEnt, IRagdoll *pRagdoll, const CGameTrace *pContact );
#endif

#ifdef CLIENT_DLL
class IMaterial;
// Nitric coats. NULL if the PBR material failed to load.
IMaterial *TFPaint_NitricSheenMaterial( int team );
// Portal 2 lightmappedpaint, as PaintGel. NULL until that shader is built.
IMaterial *TFPaint_PaintGelMaterial( void );
// One disc at a time. The puddle material's PaintColor proxy reads this
// because every puddle shares one material.
void TFPaint_SetProxyColor( int r, int g, int b );
void TFPaint_ClearProxyColor( void );
#endif

// Bounce pProj off a coated body. Returns false if pHit is not coated or the
// projectile is already leaving. A miss still means "do not apply the hit."
bool TFPaint_ReflectOffCoated( CBaseEntity *pProj, CBaseEntity *pHit, const Vector &hitPos );

// A gel bounce that should use the airblast kill icon. GetDeflected() stays 0,
// so the hit is not a mini-crit. The list is server-only; the client returns false.
void TFPaint_NoteKillIconReflect( CBaseEntity *pEnt );
bool TFPaint_KillIconWasReflected( const CBaseEntity *pEnt );

#ifdef GAME_DLL
// Enemy players last tf_paint_repulse_enemy_time. Allies, enemy buildings,
// and physics props last tf_paint_repulse_ally_time. Allied buildings are skipped.
bool TFPaint_CoatWithRepulsion( CBaseEntity *pEnt, CBaseEntity *pPainter );

// Propulsion gel. Allies get a speed boost for half the puddle's life, and
// that coat leaves the painter's puddles behind as they move. Enemy players,
// enemy buildings, and physics props lose friction for the same windows
// repulsion uses.
bool TFPaint_CoatWithPropulsion( CBaseEntity *pEnt, CBaseEntity *pPainter );
// True while a propulsion coat is still making this entity slippery.
bool TFPaint_InPropulsionIce( const CBaseEntity *pEnt );

// Launch a moveable physics prop off repulsion gel. nOutward points out of the
// surface. preVelocity is the incoming speed (zero uses the object's current
// velocity). bForce skips the world-gel test for a coated prop or coated body.
bool TFPaint_BouncePhysicsObject( CBaseEntity *pProp, const Vector &contact, const Vector &nOutward, const Vector &preVelocity, bool bForce = false );

// The gel still on pPlayer at death. Repulsion wins over propulsion. Grease ice
// is not propulsion. until is an absolute curtime.
bool TFPaint_ReadDeathGel( CBaseEntity *pPlayer, int &type, int &team, float &until );
// Same coat, for the time still left. Propulsion ices a moveable object and does
// not shove it again.
void TFPaint_ApplyDeathGel( CBaseEntity *pEnt, CBaseEntity *pPlayer );

// Repair node. Puddles, chem coats, and teammate coats inside flRadius gain
// flAdd seconds on their deadline, and not past the length they were given.
void TFPaint_ExtendTeamEffects( const Vector &origin, float flRadius, int iTeam, float flAdd );
#endif

#ifdef GAME_DLL
// HL2DM player linear impact table, interpolated by speed squared. Min 150 ups.
// Damages enemies of pAttacker. Cooldown is per mover and victim.
void TFPaint_SmashEnemies( CBaseEntity *pMover, const Vector &origin, const Vector &velocity, float radius, CBaseEntity *pAttacker );
#endif

#endif // TF_PAINT_H
