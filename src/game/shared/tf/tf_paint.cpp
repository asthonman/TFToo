//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Game-side replacement for Emulsion's engine paintmap and blob stream.
// Stamps are a networked log (80 events). The coat itself is a luxel atlas,
// one chart per plane. Luxels draw with vertex color on paint/prop_paint_puddle.
// Nitric swaps to an UnlitGeneric gas-cloud material (the PBR shader does not
// draw on this mesh) and keeps coverage in the alpha. Flying blobs are the
// render_blobs isosurface.
// The coat you see is the luxel atlas.
//
//=============================================================================
#include "cbase.h"
#include "tf_paint.h"
#include "tf_paint_atlas.h"
#include "engine/IEngineTrace.h"
#include "igamesystem.h"
#include "movevars_shared.h"
#include "vphysics_interface.h"
#include "vcollide.h"

#ifdef CLIENT_DLL
#include "c_tf_player.h"
#include "model_types.h"
#include "materialsystem/imaterialsystem.h"
#include "materialsystem/imesh.h"
#include "materialsystem/imaterial.h"
#include "texture_group_names.h"
#include "cliententitylist.h"
#include "c_baseanimating.h"
#include "baseviewmodel_shared.h"
#include "econ_wearable.h"
#include "physpropclientside.h"
#include "iefx.h"
#include "particle_parse.h"
#include "particles_new.h"
#include "particles/particles.h"
#include "ragdoll.h"
#include "vphysics/friction.h"
#define CTFPaintMap C_TFPaintMap
#else
#include "tf_player.h"
#include "tf_obj.h"
#include "physics_shared.h"
#include "physics.h"
#include "collisionutils.h"
#include "recipientfilter.h"
#include "particle_system.h"
#include "materialsystem/imaterialsystem.h"
#include "materialsystem/imaterial.h"
#include "texture_group_names.h"
#include "engine/IStaticPropMgr.h"
#include "basegrenade_shared.h"
#include "tf_projectile_base.h"
#include "tf_weaponbase_rocket.h"
#include "tf_weaponbase_grenadeproj.h"
#include "props.h"
#endif

#include "materialsystem/imaterialvar.h"
#include "particle_parse.h"
#include "tier0/memdbgon.h"

ConVar tf_paint_enabled( "tf_paint_enabled", "1", FCVAR_REPLICATED, "Mobility gels affect movement and can be fired." );
ConVar tf_paint_trace_radius( "tf_paint_trace_radius", "26", FCVAR_REPLICATED, "Extra reach when testing if a player is standing in gel." );
ConVar tf_paint_speed( "tf_paint_speed", "600", FCVAR_REPLICATED, "Max ground speed on propulsion gel." );
ConVar tf_paint_speed_accel( "tf_paint_speed_accel", "5", FCVAR_REPLICATED, "Ground acceleration on propulsion gel." );
ConVar tf_paint_speed_friction( "tf_paint_speed_friction", "0.85", FCVAR_REPLICATED, "Friction scale on propulsion gel." );
ConVar tf_paint_stick_speed( "tf_paint_stick_speed", "150", FCVAR_REPLICATED, "Move speed on adhesion gel." );
ConVar tf_paint_bounce_min( "tf_paint_bounce_min", "500", FCVAR_REPLICATED, "Minimum launch speed off repulsion gel." );
ConVar tf_paint_bounce_wall( "tf_paint_bounce_wall", "150", FCVAR_REPLICATED, "Minimum launch speed off a repulsion-gel wall." );
ConVar tf_paint_splat_radius( "tf_paint_splat_radius", "48", FCVAR_REPLICATED, "Radius of a blob splat. Emulsion uses 48." );
ConVar tf_paint_grease_lifetime( "tf_paint_grease_lifetime", "5", FCVAR_REPLICATED, "Seconds a grease-gun splat stays before it is removed." );
ConVar tf_paint_ice_time( "tf_paint_ice_time", "2", FCVAR_REPLICATED, "Seconds of ice physics after a grease blob hits an enemy." );
ConVar tf_paint_ice_friction( "tf_paint_ice_friction", "0.05", FCVAR_REPLICATED, "Ground friction scale while iced." );
ConVar tf_paint_ice_accel( "tf_paint_ice_accel", "0.2", FCVAR_REPLICATED, "Ground acceleration scale while iced." );
ConVar tf_paint_glue_time( "tf_paint_glue_time", "2", FCVAR_REPLICATED, "Seconds an enemy stays glued after a direct hit. Must stay shorter than the glue gun attack interval. Puddles refresh a shorter coat." );
ConVar tf_paint_repulse_enemy_time( "tf_paint_repulse_enemy_time", "3", FCVAR_REPLICATED, "Seconds repulsion gel stays on an enemy player." );
ConVar tf_paint_repulse_ally_time( "tf_paint_repulse_ally_time", "5", FCVAR_REPLICATED, "Seconds repulsion gel stays on an ally, enemy building, or physics prop." );
ConVar tf_paint_propulsion_force( "tf_paint_propulsion_force", "400", FCVAR_REPLICATED, "Speed added to a physics prop when propulsion gel coats it. The direction is random." );
ConVar tf_paint_no_fade( "tf_paint_no_fade", "0", FCVAR_REPLICATED | FCVAR_CHEAT, "If non-zero, gel splats on surfaces never fade. Requires sv_cheats 1." );

// Timed surface coats store a die time. 0 already means the splat lasts until it is erased.
static bool TFPaint_SurfaceExpired( float die )
{
	if ( tf_paint_no_fade.GetBool() )
		return false;
	return die > 0.f && gpGlobals->curtime >= die;
}

static const char *const s_pszPaintSounds[] =
{
	"Player.EnterBouncePaint",
	"Player.ExitBouncePaint",
	"Player.EnterSpeedPaint",
	"Player.ExitSpeedPaint",
	"Player.EnterStickPaint",
	"Player.ExitStickPaint",
	"Player.JumpPowerUse",
	"Paintgun.Fire",
	"Paint.Splat",
	"Paint.Drip",
	"Paint.StepLeft",
	"Paint.StepRight",
	"PaintBlob.Impact",
	"PaintBlob.ImpactDrip",
	"PaintBlob.ImpactLoop",
	"PaintBlob.Inception",
	"PaintBomb.Splat",
	"Paint.MegaSplat",
	"Paint.HeavyFlow",
	"Paint.MediumFlow",
	"Paint.Waterfall",
	"Paint.GelFlow",
	"WeightedCube.JumpPowerActivateShort",
	"WeightedCube.JumpPowerActivateLong",
};

void TFPaint_GetColor( int type, int &r, int &g, int &b, int team )
{
	int gel = type & 0x0F;
	if ( team <= 0 )
		team = ( type >> 4 ) & 0x0F;

	switch ( gel )
	{
	case BOUNCE_POWER:	r = 0;   g = 165; b = 255; break;
	case SPEED_POWER:
		// Cream Spirit. RED 195 108 45, BLU 184 128 53.
		// Not blue means the other team, same as the speed check.
		if ( team == TF_TEAM_BLUE )
		{
			r = 184; g = 128; b = 53;
		}
		else
		{
			r = 195; g = 108; b = 45;
		}
		break;
	case PORTAL_POWER:	r = 0;   g = 200; b = 33;  break;
	case FIFTH_POWER:	r = 0;   g = 0;   b = 0;   break;
	case SIXTH_POWER:
		// Grease, not propulsion gel. Team colors are the paint
		// "An Air of Debonair" (RED #654740, BLU #28394D).
		if ( team == TF_TEAM_BLUE )
		{
			r = 40; g = 57; b = 77;
		}
		else if ( team == TF_TEAM_RED )
		{
			r = 101; g = 71; b = 64;
		}
		else
		{
			r = 112; g = 82; b = 44;
		}
		break;
	case SEVENTH_POWER:	r = 255; g = 255; b = 255; break;
	case EIGHTH_POWER:	r = 60;  g = 200; b = 60;  break;
	case NINTH_POWER:	r = 231; g = 181; b = 59;  break;
	case NO_POWER:		r = 16;  g = 16;  b = 16;  break;
	default:			r = 255; g = 255; b = 255; break;
	}
}

const char *TFPaint_Name( int type )
{
	switch ( type )
	{
	case BOUNCE_POWER:	return "Repulsion gel";
	case SPEED_POWER:	return "Propulsion gel";
	case PORTAL_POWER:	return "Adhesion gel";
	case FIFTH_POWER:	return "Nitric fluid";
	case SIXTH_POWER:	return "Grease";
	case SEVENTH_POWER:	return "Glue";
	case EIGHTH_POWER:	return "Healing salve";
	case NINTH_POWER:	return "Power putty";
	case NO_POWER:		return "Cleansing gel";
	default:			return "Gel";
	}
}

void TFPaint_PlaySound( CBaseEntity *pEnt, const char *pszSound )
{
#ifdef GAME_DLL
	if ( pEnt && pszSound && pszSound[0] )
		pEnt->EmitSound( pszSound );
#else
	(void)pEnt;
	(void)pszSound;
#endif
}

// $nodecal (MATERIAL_VAR_SUPPRESS_DECALS) and SURF_NODECALS.
// trace_t is a typedef, so this stays out of the header.
static bool TFPaint_SurfaceBlocksPaint( const trace_t &tr )
{
	if ( tr.surface.flags & SURF_NODECALS )
		return true;

	if ( !materials )
		return false;

	const char *pszName = tr.surface.name;
	if ( !pszName || !pszName[0] )
		return false;

	IMaterial *pMat = materials->FindMaterial( pszName, TEXTURE_GROUP_OTHER, false );
	if ( !pMat || pMat->IsErrorMaterial() )
		return false;

	if ( pMat->GetMaterialVarFlag( MATERIAL_VAR_SUPPRESS_DECALS ) )
		return true;

	bool bFound = false;
	IMaterialVar *pVar = pMat->FindVar( "$nodecal", &bFound, false );
	if ( bFound && pVar && pVar->GetIntValue() != 0 )
		return true;

	return false;
}

//-----------------------------------------------------------------------------
class CTFPaintMap : public CBaseEntity
{
	DECLARE_CLASS( CTFPaintMap, CBaseEntity );
	DECLARE_NETWORKCLASS();

public:
	CTFPaintMap();
	~CTFPaintMap();

	virtual void Spawn( void );
#ifdef GAME_DLL
	virtual int UpdateTransmitState( void );
#endif

#ifdef CLIENT_DLL
	virtual int DrawModel( int flags );
	virtual void ClientThink( void );
	virtual void OnDataChanged( DataUpdateType_t updateType );
	virtual RenderGroup_t GetRenderGroup( void ) { return RENDER_GROUP_TRANSLUCENT_ENTITY; }
	// This SDK has no SetRenderBounds. The coat has to draw anywhere on the map.
	virtual void GetRenderBounds( Vector &mins, Vector &maxs )
	{
		mins.Init( -MAX_COORD_FLOAT, -MAX_COORD_FLOAT, -MAX_COORD_FLOAT );
		maxs.Init( MAX_COORD_FLOAT, MAX_COORD_FLOAT, MAX_COORD_FLOAT );
	}
#else
	virtual void Think( void );
	void PaintSphere( const Vector &pos, const Vector &normal, int type, float radius, float flCoatLife, int iTeam, bool bForce, CBaseEntity *pOwner = NULL );
	void EraseSphere( const Vector &pos, float radius );
	void AddBlob( const Vector &pos, const Vector &vel, int type, CBaseEntity *pOwner, float flCoatLife );
	void ReplayStamps( void );
	void AddTimedCoat( const Vector &pos, const Vector &normal, int type, float radius, float lifetime, bool bNitric, CBaseEntity *pOwner );
	void EraseCoatsNear( const Vector &pos, float radius );
	void IgniteNitricSegment( const Vector &start, const Vector &end );
	void IgniteNitricAt( const Vector &pos, float extra );
	void ClearDebuffCoat( CBaseEntity *pEnt );
#endif

	TFPaintContact_t Query( const Vector &origin, float extra );
	int StampTeamNear( const Vector &origin, int type );
	TFPaintStampInfo_t StampInfoNear( const Vector &origin, int type, float extra );

	int		CoatEntIndex( int i ) const { return ( i >= 0 && i < TF_PAINT_ENTITY_COAT_MAX ) ? m_nCoatEnt[i] : 0; }
	float	CoatDie( int i ) const { return ( i >= 0 && i < TF_PAINT_ENTITY_COAT_MAX ) ? m_flCoatDie[i] : 0.f; }
	int		CoatType( int i ) const { return ( i >= 0 && i < TF_PAINT_ENTITY_COAT_MAX ) ? m_nCoatType[i] : 0; }
	int		CoatTeam( int i ) const { return ( i >= 0 && i < TF_PAINT_ENTITY_COAT_MAX ) ? m_nCoatTeam[i] : 0; }
#ifdef GAME_DLL
	void	NoteEntityCoat( CBaseEntity *pEnt, float flUntil, int type, int team );
	void	ExtendTeamEffects( const Vector &origin, float flRadius, int iTeam, float flAdd );
	CBaseEntity *StampOwnerNear( const Vector &origin, int type );
	bool	BounceOffCoatedBody( CBaseEntity *pEnt, IPhysicsObject *pPhys );
	bool	LaunchPhysicsProp( CBaseEntity *pEnt, IPhysicsObject *pPhys, const Vector &contact, const Vector &nOutward, const Vector &preVelocity, bool bNudge );
#endif

	static CTFPaintMap *Get() { return s_pMap; }

private:
	static CTFPaintMap *s_pMap;

	CNetworkArray( Vector, m_vecStampPos, TF_PAINT_STAMP_MAX );
	CNetworkArray( Vector, m_vecStampNormal, TF_PAINT_STAMP_MAX );
	CNetworkArray( int, m_nStampType, TF_PAINT_STAMP_MAX );
	CNetworkArray( int, m_nStampTeam, TF_PAINT_STAMP_MAX );
	CNetworkArray( float, m_flStampRadius, TF_PAINT_STAMP_MAX );
	// 0 means the splat lasts until erased. Grease gun stamps store an absolute time.
	CNetworkArray( float, m_flStampDie, TF_PAINT_STAMP_MAX );
	CNetworkVar( int, m_nStampCursor );

	CNetworkArray( Vector, m_vecBlobPos, TF_PAINT_BLOB_MAX );
	CNetworkArray( int, m_nBlobType, TF_PAINT_BLOB_MAX );
	// Entindex of a player, building, or physics prop wearing propulsion or
	// repulsion gel. 0 is empty. Type is the gel, team is who painted it.
	CNetworkArray( int, m_nCoatEnt, TF_PAINT_ENTITY_COAT_MAX );
	CNetworkArray( float, m_flCoatDie, TF_PAINT_ENTITY_COAT_MAX );
	CNetworkArray( int, m_nCoatType, TF_PAINT_ENTITY_COAT_MAX );
	CNetworkArray( int, m_nCoatTeam, TF_PAINT_ENTITY_COAT_MAX );

	CTFPaintAtlas m_Atlas;

#ifndef CLIENT_DLL
	Vector	m_vecBlobVel[TF_PAINT_BLOB_MAX];
	float	m_flBlobDie[TF_PAINT_BLOB_MAX];
	float	m_flBlobCoatLife[TF_PAINT_BLOB_MAX];
	EHANDLE	m_hBlobOwner[TF_PAINT_BLOB_MAX];
	EHANDLE	m_hStampOwner[TF_PAINT_STAMP_MAX];
	// Length each stamp and entity coat was given. Not networked.
	float	m_flStampLife[TF_PAINT_STAMP_MAX];
	float	m_flCoatDuration[TF_PAINT_ENTITY_COAT_MAX];
	int		m_iBlobCursor;
	float	m_flNextSplatSound;
	float	m_flNextCoatExpire;
	void	PushStamp( const Vector &pos, const Vector &normal, int type, float radius, float flCoatLife, int iTeam, CBaseEntity *pOwner = NULL );
	void	PlaySplatSound( const Vector &pos );

	struct ChemCoat_t
	{
		Vector	pos;
		Vector	normal;
		float	radius;
		float	die;
		float	life;
		float	nextBurn;
		int		type;
		int		nFlames;
		bool	nitric;
		bool	grease;
		bool	ignited;
		bool	onWater;
		EHANDLE	owner;
		EHANDLE	fx;
		EHANDLE	flames[96];
	};
	CUtlVector< ChemCoat_t > m_ChemCoats;
	void	ThinkCoats( void );
	void	ThinkWater( void );
	void	EnsureCoatRoom( void );
	void	AddGreaseCoat( const Vector &pos, const Vector &normal, float radius, float lifetime, CBaseEntity *pOwner, bool bOnWater );
	void	IgniteCoat( int index, bool bCutDuration );
	void	SpreadIgniteFromNitric( const Vector &pos, float radius, int iTeam );
	void	PullStampDieToCoat( int index );
	void	IgniteEnemyStamps( const Vector &pos, float radius, int iTeam );
	void	ClearCoatFlames( ChemCoat_t &coat );
	void	BurnCoat( ChemCoat_t &coat );
	void	RemoveCoat( int index );

	struct BouncedProp_t
	{
		EHANDLE prop;
		EHANDLE owner;
		float until;
		float next;
	};
	CUtlVector< BouncedProp_t > m_BouncedProps;
	float	m_flNextPropScan;
	void	ThinkProps( void );
	void	NoteBouncedProp( CBaseEntity *pProp, CBaseEntity *pOwner );
	CBaseEntity *BounceCoatOwnerNear( const Vector &pos );
#endif

#ifdef CLIENT_DLL
	int		m_nAppliedCursor;
	Vector	m_vecBlobSeen[TF_PAINT_BLOB_MAX];
	int		m_nBlobSeen[TF_PAINT_BLOB_MAX];
	struct Pop_t
	{
		Vector pos;
		Vector normal;
		int type;
		float time;
	};
	Pop_t	m_Pops[16];
	int		m_iPop;
	bool	m_bHaveSeen;
	void	ApplyNetworkStamps( void );
	void	NotePop( const Vector &pos, const Vector &normal, int type );
	void	DrawDisc( const Vector &pos, const Vector &normal, float radius, int type, int alpha, bool additive );
	void	DrawStampDecals( const Vector &eye );
	void	ProjectRepulsionDecals( void );
	void	DecalRepulsionCoats( void );
	void	UpdateGreaseBlobs( void );
	void	KillGreaseBlob( int slot, int splatGel );
	CNewParticleEffect *m_pGreaseFx[TF_PAINT_BLOB_MAX];
	Vector	m_vecGreaseAnchor[TF_PAINT_BLOB_MAX];
	struct PropPaintRec_t
	{
		EHANDLE ent;
		int serial;
	};
	CUtlVector< PropPaintRec_t > m_PropPaint;
	float	m_flNextPropPaint;
	int		m_nPropPaintCursor;
#endif
};

CTFPaintMap *CTFPaintMap::s_pMap = NULL;

IMPLEMENT_NETWORKCLASS_ALIASED( TFPaintMap, DT_TFPaintMap )

BEGIN_NETWORK_TABLE( CTFPaintMap, DT_TFPaintMap )
#ifdef CLIENT_DLL
	RecvPropArray( RecvPropVector( RECVINFO( m_vecStampPos[0] ) ), m_vecStampPos ),
	RecvPropArray( RecvPropVector( RECVINFO( m_vecStampNormal[0] ) ), m_vecStampNormal ),
	RecvPropArray3( RECVINFO_ARRAY( m_nStampType ), RecvPropInt( RECVINFO( m_nStampType[0] ) ) ),
	RecvPropArray3( RECVINFO_ARRAY( m_nStampTeam ), RecvPropInt( RECVINFO( m_nStampTeam[0] ) ) ),
	RecvPropArray( RecvPropFloat( RECVINFO( m_flStampRadius[0] ) ), m_flStampRadius ),
	RecvPropArray( RecvPropFloat( RECVINFO( m_flStampDie[0] ) ), m_flStampDie ),
	RecvPropInt( RECVINFO( m_nStampCursor ) ),
	RecvPropArray( RecvPropVector( RECVINFO( m_vecBlobPos[0] ) ), m_vecBlobPos ),
	RecvPropArray3( RECVINFO_ARRAY( m_nBlobType ), RecvPropInt( RECVINFO( m_nBlobType[0] ) ) ),
	RecvPropArray3( RECVINFO_ARRAY( m_nCoatEnt ), RecvPropInt( RECVINFO( m_nCoatEnt[0] ) ) ),
	RecvPropArray( RecvPropFloat( RECVINFO( m_flCoatDie[0] ) ), m_flCoatDie ),
	RecvPropArray3( RECVINFO_ARRAY( m_nCoatType ), RecvPropInt( RECVINFO( m_nCoatType[0] ) ) ),
	RecvPropArray3( RECVINFO_ARRAY( m_nCoatTeam ), RecvPropInt( RECVINFO( m_nCoatTeam[0] ) ) ),
#else
	SendPropArray( SendPropVector( SENDINFO_ARRAY( m_vecStampPos ), -1, SPROP_COORD ), m_vecStampPos ),
	SendPropArray( SendPropVector( SENDINFO_ARRAY( m_vecStampNormal ), -1, SPROP_NOSCALE ), m_vecStampNormal ),
	SendPropArray3( SENDINFO_ARRAY3( m_nStampType ), SendPropInt( SENDINFO_ARRAY( m_nStampType ), 4, SPROP_UNSIGNED ) ),
	SendPropArray3( SENDINFO_ARRAY3( m_nStampTeam ), SendPropInt( SENDINFO_ARRAY( m_nStampTeam ), 4, SPROP_UNSIGNED ) ),
	SendPropArray( SendPropFloat( SENDINFO_ARRAY( m_flStampRadius ), 10, SPROP_ROUNDDOWN, 0.0f, 256.0f ), m_flStampRadius ),
	SendPropArray( SendPropFloat( SENDINFO_ARRAY( m_flStampDie ) ), m_flStampDie ),
	SendPropInt( SENDINFO( m_nStampCursor ), 32, SPROP_UNSIGNED ),
	SendPropArray( SendPropVector( SENDINFO_ARRAY( m_vecBlobPos ), -1, SPROP_COORD ), m_vecBlobPos ),
	SendPropArray3( SENDINFO_ARRAY3( m_nBlobType ), SendPropInt( SENDINFO_ARRAY( m_nBlobType ), 8, SPROP_UNSIGNED ) ),
	SendPropArray3( SENDINFO_ARRAY3( m_nCoatEnt ), SendPropInt( SENDINFO_ARRAY( m_nCoatEnt ), 16, SPROP_UNSIGNED ) ),
	SendPropArray( SendPropFloat( SENDINFO_ARRAY( m_flCoatDie ) ), m_flCoatDie ),
	SendPropArray3( SENDINFO_ARRAY3( m_nCoatType ), SendPropInt( SENDINFO_ARRAY( m_nCoatType ), 8, SPROP_UNSIGNED ) ),
	SendPropArray3( SENDINFO_ARRAY3( m_nCoatTeam ), SendPropInt( SENDINFO_ARRAY( m_nCoatTeam ), 8, SPROP_UNSIGNED ) ),
#endif
END_NETWORK_TABLE()

LINK_ENTITY_TO_CLASS( tf_paint_map, CTFPaintMap );

CTFPaintMap::CTFPaintMap()
{
	s_pMap = this;
#ifdef CLIENT_DLL
	m_iPop = 0;
	m_bHaveSeen = false;
	m_nAppliedCursor = 0;
	m_flNextPropPaint = 0.f;
	m_nPropPaintCursor = -1;
	for ( int i = 0; i < TF_PAINT_BLOB_MAX; ++i )
	{
		m_nBlobSeen[i] = 0;
		m_vecBlobSeen[i].Init();
		m_pGreaseFx[i] = NULL;
		m_vecGreaseAnchor[i].Init();
	}
	for ( int i = 0; i < 16; ++i )
	{
		m_Pops[i].type = 0;
		m_Pops[i].time = 0.f;
	}
#else
	m_iBlobCursor = 0;
	m_flNextSplatSound = 0.f;
	m_flNextCoatExpire = 0.f;
	m_flNextPropScan = 0.f;
	for ( int i = 0; i < TF_PAINT_BLOB_MAX; ++i )
	{
		m_vecBlobVel[i].Init();
		m_flBlobDie[i] = 0.f;
		m_flBlobCoatLife[i] = 0.f;
		m_hBlobOwner[i] = NULL;
	}
	for ( int i = 0; i < TF_PAINT_STAMP_MAX; ++i )
		m_hStampOwner[i] = NULL;
#endif
}

CTFPaintMap::~CTFPaintMap()
{
#ifdef CLIENT_DLL
	for ( int i = 0; i < TF_PAINT_BLOB_MAX; ++i )
		KillGreaseBlob( i, -1 );
#endif
	if ( s_pMap == this )
		s_pMap = NULL;
}

void CTFPaintMap::Spawn( void )
{
	BaseClass::Spawn();

	PrecacheModel( "models/weapons/w_models/w_bat.mdl" );
	SetModel( "models/weapons/w_models/w_bat.mdl" );

	for ( int i = 0; i < ARRAYSIZE( s_pszPaintSounds ); ++i )
		PrecacheScriptSound( s_pszPaintSounds[i] );
	PrecacheScriptSound( "Weapon_FlameThrower.AirBurstAttack" );
	PrecacheParticleSystem( "burningplayer_red" );
	PrecacheParticleSystem( "burningplayer_blue" );
	PrecacheParticleSystem( "burningplayer_corpse" );
	PrecacheParticleSystem( "pyro_blast" );
	PrecacheParticleSystem( "new_flame" );
	PrecacheParticleSystem( "grease_paint_blob" );
	PrecacheParticleSystem( "grease_paint_blob_red" );
	PrecacheParticleSystem( "grease_paint_blob_blue" );
	PrecacheParticleSystem( "paint_splat_bounce_01_B" );
	PrecacheParticleSystem( "glue_paint_blob" );
	PrecacheParticleSystem( "glue_stuck_blob" );
	PrecacheParticleSystem( "glue_blob_pop" );
	PrecacheParticleSystem( "repulse_stuck_blob" );
	PrecacheParticleSystem( "putty_stuck_blob" );
	PrecacheParticleSystem( "gooped" );
	PrecacheParticleSystem( "gooped_brick" );
	PrecacheParticleSystem( "gooped_resupply" );
	PrecacheParticleSystem( "gooped_guarddog" );
	PrecacheParticleSystem( "propulsion_gel_coat" );

	SetSolid( SOLID_NONE );
	SetMoveType( MOVETYPE_NONE );
	SetSize( vec3_origin, vec3_origin );
	AddEffects( EF_NOSHADOW | EF_NORECEIVESHADOW );
	SetRenderMode( kRenderTransAlpha );
	SetRenderColor( 255, 255, 255, 255 );
	SetAbsOrigin( vec3_origin );
	m_Atlas.Clear();

#ifndef CLIENT_DLL
	m_nStampCursor = 0;
	for ( int i = 0; i < TF_PAINT_STAMP_MAX; ++i )
	{
		m_vecStampPos.Set( i, vec3_origin );
		m_vecStampNormal.Set( i, Vector( 0, 0, 1 ) );
		m_nStampType.Set( i, 0 );
		m_nStampTeam.Set( i, 0 );
		m_flStampRadius.Set( i, 0.f );
		m_flStampDie.Set( i, 0.f );
		m_hStampOwner[i] = NULL;
		m_flStampLife[i] = 0.f;
	}
	for ( int i = 0; i < TF_PAINT_BLOB_MAX; ++i )
	{
		m_vecBlobPos.Set( i, vec3_origin );
		m_nBlobType.Set( i, 0 );
	}
	for ( int i = 0; i < TF_PAINT_ENTITY_COAT_MAX; ++i )
	{
		m_nCoatEnt.Set( i, 0 );
		m_flCoatDie.Set( i, 0.f );
		m_nCoatType.Set( i, 0 );
		m_nCoatTeam.Set( i, 0 );
		m_flCoatDuration[i] = 0.f;
	}
	SetNextThink( gpGlobals->curtime + 0.05f );
#else
	m_nAppliedCursor = 0;
	SetNextClientThink( CLIENT_THINK_ALWAYS );
#endif

	s_pMap = this;
}

#ifndef CLIENT_DLL
int CTFPaintMap::UpdateTransmitState( void )
{
	return SetTransmitState( FL_EDICT_ALWAYS );
}
#endif

TFPaintContact_t CTFPaintMap::Query( const Vector &origin, float extra )
{
	if ( !tf_paint_enabled.GetBool() )
		return TFPaintContact_t();

#ifdef CLIENT_DLL
	// Prediction asks before the render think. Catch the log up first so
	// movement and the coat read the same charts. Pops are recorded once,
	// on the apply that consumes the cursor.
	ApplyNetworkStamps();
#endif
	return m_Atlas.Query( origin, extra );
}

int CTFPaintMap::StampTeamNear( const Vector &origin, int type )
{
	return StampInfoNear( origin, type, 28.f ).team;
}

TFPaintStampInfo_t CTFPaintMap::StampInfoNear( const Vector &origin, int type, float extra )
{
	TFPaintStampInfo_t info;
#ifdef CLIENT_DLL
	ApplyNetworkStamps();
#endif
	if ( extra < 0.f )
		extra = 0.f;

	int cur = m_nStampCursor;
	int start = ( cur > TF_PAINT_STAMP_MAX ) ? ( cur - TF_PAINT_STAMP_MAX ) : 0;
	const int want = type + 1;
	float best = 1.0e12f;
	for ( int s = start; s < cur; ++s )
	{
		int slot = s % TF_PAINT_STAMP_MAX;
		if ( m_nStampType[slot] != want )
			continue;
		float die = m_flStampDie[slot];
		if ( TFPaint_SurfaceExpired( die ) )
			continue;
		float rad = m_flStampRadius[slot] + extra;
		float d2 = ( origin - m_vecStampPos[slot] ).LengthSqr();
		if ( d2 > rad * rad || d2 >= best )
			continue;
		best = d2;
		info.found = true;
		info.team = m_nStampTeam[slot];
		info.die = die;
	}
	return info;
}

#ifndef CLIENT_DLL
// Same nearest-stamp walk as StampInfoNear. extra 28 matches QueryStampTeam.
CBaseEntity *CTFPaintMap::StampOwnerNear( const Vector &origin, int type )
{
	int cur = m_nStampCursor;
	int start = ( cur > TF_PAINT_STAMP_MAX ) ? ( cur - TF_PAINT_STAMP_MAX ) : 0;
	const int want = type + 1;
	const float extra = 28.f;
	float best = 1.0e12f;
	CBaseEntity *pBest = NULL;
	for ( int s = start; s < cur; ++s )
	{
		int slot = s % TF_PAINT_STAMP_MAX;
		if ( m_nStampType[slot] != want )
			continue;
		float die = m_flStampDie[slot];
		if ( TFPaint_SurfaceExpired( die ) )
			continue;
		float rad = m_flStampRadius[slot] + extra;
		float d2 = ( origin - m_vecStampPos[slot] ).LengthSqr();
		if ( d2 > rad * rad || d2 >= best )
			continue;
		best = d2;
		pBest = m_hStampOwner[slot].Get();
	}
	return pBest;
}
#endif

static const char s_PropPaintDecal[] = "paint/prop_paint";

bool TFPaint_IsWaterSurface( const Vector &pos, const Vector &normal )
{
	Vector n = normal;
	if ( n.NormalizeInPlace() < 0.1f )
		n.Init( 0.f, 0.f, 1.f );
	const bool bUnder = ( enginetrace->GetPointContents( pos - n * 2.f ) & MASK_WATER ) != 0;
	const bool bOver = ( enginetrace->GetPointContents( pos + n * 6.f ) & MASK_WATER ) != 0;
	if ( bUnder && !bOver )
		return true;
	const bool bAt = ( enginetrace->GetPointContents( pos ) & MASK_WATER ) != 0;
	return bAt && !bOver;
}

// One flamethrower hurtbox flame per ignited luxel. Control point 0 is the
// muzzle, so it stays inside the surface. The fire the hurtboxes use is
// control point 1. The entity has to exist on the client or that particle
// never appears.
#ifndef CLIENT_DLL
static int s_nPaintFlames = 0;
#endif

#ifdef CLIENT_DLL
#define CPaintLuxelFlame C_PaintLuxelFlame
#endif

class CPaintLuxelFlame : public CBaseEntity
{
	DECLARE_CLASS( CPaintLuxelFlame, CBaseEntity );
	DECLARE_NETWORKCLASS();
public:
	CPaintLuxelFlame()
	{
		m_flFlameDie = 0.f;
#ifdef CLIENT_DLL
		m_pFire = NULL;
		m_flShowDuration = 0.f;
#else
		m_bCounted = false;
#endif
	}

#ifndef CLIENT_DLL
	void SetFlameDie( float flDie ) { m_flFlameDie = flDie; }
#endif

	CNetworkVar( float, m_flFlameDie );

#ifdef CLIENT_DLL
	virtual void OnDataChanged( DataUpdateType_t updateType )
	{
		BaseClass::OnDataChanged( updateType );
		if ( updateType != DATA_UPDATE_CREATED )
			return;
		if ( !m_pFire )
			m_pFire = ParticleProp()->Create( "new_flame", PATTACH_CUSTOMORIGIN );
		SetNextClientThink( CLIENT_THINK_ALWAYS );
	}

	virtual void ClientThink( void )
	{
		if ( !m_pFire )
			return;

		Vector fwd, right, up;
		AngleVectors( GetAbsAngles(), &fwd, &right, &up );
		const Vector firePos = GetAbsOrigin();
		// CP0 is the flamethrower muzzle. Bury it so that sprite is not the
		// puddle. CP1 is the hurtbox fire, which is the particle that should show.
		const Vector muzzlePos = firePos - fwd * 24.f;

		m_pFire->SetControlPoint( 0, muzzlePos );
		m_pFire->SetControlPointOrientation( 0, fwd, right, up );
		m_pFire->SetControlPointDensity( 0, 0.f );
		m_pFire->SetControlPointRadius( 0, 0.f );
		m_pFire->SetControlPointDuration( 0, 0.f );
		m_pFire->SetControlPointVelocity( 0, vec3_origin );

		// Latch the coat's remaining time the first frame it arrives. Shrinking
		// this every think makes the hurtbox particle die early.
		if ( m_flShowDuration <= 0.f && m_flFlameDie > gpGlobals->curtime )
		{
			m_flShowDuration = m_flFlameDie - gpGlobals->curtime;
			if ( m_flShowDuration < 0.2f )
				m_flShowDuration = 0.2f;
		}
		const float duration = ( m_flShowDuration > 0.2f ) ? m_flShowDuration : 0.2f;

		m_pFire->SetControlPoint( 1, firePos );
		m_pFire->SetControlPointDensity( 1, 1.f );
		m_pFire->SetControlPointRadius( 1, 12.f );
		m_pFire->SetControlPointDuration( 1, duration );
		m_pFire->SetControlPointVelocity( 1, fwd * 20.f );
		m_pFire->SetControlPointIndex( 1 );

		SetNextClientThink( CLIENT_THINK_ALWAYS );
	}

	virtual void UpdateOnRemove( void )
	{
		if ( m_pFire )
		{
			ParticleProp()->StopEmissionAndDestroyImmediately( m_pFire );
			m_pFire = NULL;
		}
		BaseClass::UpdateOnRemove();
	}

private:
	CNewParticleEffect *m_pFire;
	float m_flShowDuration;
#else
	virtual void Spawn( void )
	{
		BaseClass::Spawn();
		SetMoveType( MOVETYPE_NONE );
		SetSolid( SOLID_NONE );
		AddEffects( EF_NODRAW );
		const float box = 12.f;
		UTIL_SetSize( this, Vector( -box, -box, 0.f ), Vector( box, box, 48.f ) );
		if ( !m_bCounted )
		{
			m_bCounted = true;
			++s_nPaintFlames;
		}
	}

	virtual void UpdateOnRemove( void )
	{
		if ( m_bCounted )
		{
			m_bCounted = false;
			if ( s_nPaintFlames > 0 )
				--s_nPaintFlames;
		}
		BaseClass::UpdateOnRemove();
	}

	virtual int UpdateTransmitState( void )
	{
		return SetTransmitState( FL_EDICT_PVSCHECK );
	}

	bool m_bCounted;
#endif
};

IMPLEMENT_NETWORKCLASS_ALIASED( PaintLuxelFlame, DT_PaintLuxelFlame )

BEGIN_NETWORK_TABLE( CPaintLuxelFlame, DT_PaintLuxelFlame )
#ifdef CLIENT_DLL
	RecvPropFloat( RECVINFO( m_flFlameDie ) ),
#else
	SendPropFloat( SENDINFO( m_flFlameDie ) ),
#endif
END_NETWORK_TABLE()

LINK_ENTITY_TO_CLASS( tf_paint_flame, CPaintLuxelFlame );

#ifndef CLIENT_DLL
void TFPaint_SetFlameDie( CBaseEntity *pFlame, float flDie )
{
	if ( !pFlame )
		return;
	static_cast< CPaintLuxelFlame * >( pFlame )->SetFlameDie( flDie );
}
#endif

#ifdef CLIENT_DLL
#undef CPaintLuxelFlame
#endif

#ifdef CLIENT_DLL

IMaterial *TFPaint_NitricSheenMaterial( int team )
{
	static IMaterial *s_pRed = NULL;
	static IMaterial *s_pBlu = NULL;
	if ( !s_pRed )
	{
		s_pRed = materials->FindMaterial( "paint/nitric_pbr_red", TEXTURE_GROUP_CLIENT_EFFECTS, false );
		s_pBlu = materials->FindMaterial( "paint/nitric_pbr_blue", TEXTURE_GROUP_CLIENT_EFFECTS, false );
		if ( s_pRed && !s_pRed->IsErrorMaterial() )
			s_pRed->IncrementReferenceCount();
		if ( s_pBlu && !s_pBlu->IsErrorMaterial() )
			s_pBlu->IncrementReferenceCount();
	}

	IMaterial *pMat = ( team == TF_TEAM_BLUE ) ? s_pBlu : s_pRed;
	if ( !pMat || pMat->IsErrorMaterial() )
		return NULL;
	return pMat;
}

IMaterial *TFPaint_PaintGelMaterial( void )
{
	static IMaterial *s_pGel = NULL;
	static bool s_bLooked = false;
	if ( !s_bLooked )
	{
		s_bLooked = true;
		s_pGel = materials->FindMaterial( "paint/paintgel", TEXTURE_GROUP_CLIENT_EFFECTS, false );
		if ( s_pGel && !s_pGel->IsErrorMaterial() )
			s_pGel->IncrementReferenceCount();
		else
			s_pGel = NULL;
	}
	return s_pGel;
}

// Draw_DecalIndexFromName falls back to some other decal when the name is missing.
static bool TFPaint_IsPropPaintDecal( const char *pszName )
{
	if ( !pszName )
		return false;
	const int n = Q_strlen( pszName );
	if ( n < 10 )
		return false;
	return Q_stricmp( pszName + ( n - 10 ), "prop_paint" ) == 0;
}

void CTFPaintMap::NotePop( const Vector &pos, const Vector &normal, int type )
{
	Pop_t &pop = m_Pops[m_iPop % 16];
	pop.pos = pos;
	pop.normal = normal;
	pop.type = type;
	pop.time = gpGlobals->curtime;
	++m_iPop;
}

void CTFPaintMap::ApplyNetworkStamps( void )
{
	int cur = m_nStampCursor;
	int prevApplied = m_nAppliedCursor;
	int windowStart = ( cur > TF_PAINT_STAMP_MAX ) ? ( cur - TF_PAINT_STAMP_MAX ) : 0;

	bool bExpired = false;
	static bool s_bNoFade = false;
	const bool bNoFade = tf_paint_no_fade.GetBool();
	if ( bNoFade != s_bNoFade )
	{
		s_bNoFade = bNoFade;
		bExpired = true;
	}
	for ( int s = windowStart; s < cur; ++s )
	{
		int slot = s % TF_PAINT_STAMP_MAX;
		float die = m_flStampDie[slot];
		if ( TFPaint_SurfaceExpired( die ) && m_nStampType[slot] > 0 )
		{
			bExpired = true;
			break;
		}
	}

	bool bRewound = ( cur < prevApplied );
	bool bGap = ( !bRewound && ( cur - prevApplied ) > TF_PAINT_STAMP_MAX );
	int applied = prevApplied;
	if ( bExpired || bRewound || bGap )
	{
		m_Atlas.Clear();
		applied = windowStart;
		// A rewind or a gap bigger than the log is a late join. Don't pop the backlog.
		// An expiry rebuild still pops only stamps past the cursor we had already drawn.
		if ( bRewound || bGap )
			prevApplied = applied;
	}

	int behind = cur - prevApplied;
	bool bEffects = ( behind >= 1 && behind <= 3 );

	for ( int s = applied; s < cur; ++s )
	{
		int slot = s % TF_PAINT_STAMP_MAX;
		int stored = m_nStampType[slot];
		if ( stored <= 0 )
			continue;
		float die = m_flStampDie[slot];
		if ( TFPaint_SurfaceExpired( die ) )
			continue;
		int type = stored - 1;
		float radius = m_flStampRadius[slot];
		Vector pos = m_vecStampPos[slot];
		Vector n = m_vecStampNormal[slot];
		if ( type == NO_POWER || n.LengthSqr() < 0.01f )
		{
			m_Atlas.Erase( pos, radius );
			continue;
		}
		m_Atlas.Stamp( pos, n, type, radius, m_nStampTeam[slot] );
		if ( bEffects && s >= prevApplied )
			NotePop( pos, n, type | ( ( m_nStampTeam[slot] & 0x0F ) << 4 ) );
	}
	m_nAppliedCursor = cur;
}

void CTFPaintMap::DecalRepulsionCoats( void )
{
	if ( !tf_paint_enabled.GetBool() )
		return;

	static int s_decal = -1;
	static float s_nextLookup = 0.f;
	if ( s_decal < 0 )
	{
		if ( gpGlobals->curtime < s_nextLookup )
			return;
		s_nextLookup = gpGlobals->curtime + 1.f;
		const int idx = effects->Draw_DecalIndexFromName( (char *)s_PropPaintDecal );
		const char *pszName = ( idx >= 0 ) ? effects->Draw_DecalNameFromIndex( idx ) : NULL;
		if ( !TFPaint_IsPropPaintDecal( pszName ) )
			return;
		s_decal = idx;
	}

	// One decal per coat. Refreshing the timer paints them again.
	struct Seen_t
	{
		EHANDLE ent;
		float die;
	};
	static CUtlVector< Seen_t > s_Seen;

	for ( int i = s_Seen.Count() - 1; i >= 0; --i )
	{
		if ( !s_Seen[i].ent.Get() || s_Seen[i].die <= gpGlobals->curtime )
			s_Seen.FastRemove( i );
	}

	CUtlVector< CBaseEntity * > want;
	for ( int i = 1; i <= gpGlobals->maxClients; ++i )
	{
		CTFPlayer *pPlayer = ToTFPlayer( UTIL_PlayerByIndex( i ) );
		if ( pPlayer && pPlayer->m_Shared.InRepulseGel() )
			want.AddToTail( pPlayer );
	}
	for ( int i = 0; i < TF_PAINT_ENTITY_COAT_MAX; ++i )
	{
		if ( CoatDie( i ) <= gpGlobals->curtime || CoatType( i ) != BOUNCE_POWER )
			continue;
		CBaseEntity *pEnt = cl_entitylist->GetBaseEntity( CoatEntIndex( i ) );
		if ( pEnt )
			want.AddToTail( pEnt );
	}

	for ( int w = 0; w < want.Count(); ++w )
	{
		CBaseEntity *pEnt = want[w];
		if ( !pEnt || !pEnt->GetModel() )
			continue;
		// Players keep the gel in movement and in the goop particles.
		// A studio decal on a custom class reads as a leftover coat overlay.
		if ( ToTFPlayer( pEnt ) )
			continue;
		float die = 0.f;
		CTFPlayer *pPlayer = ToTFPlayer( pEnt );
		if ( pPlayer && pPlayer->m_Shared.InRepulseGel() )
			die = pPlayer->m_Shared.GetRepulseGelUntil();
		for ( int i = 0; i < TF_PAINT_ENTITY_COAT_MAX; ++i )
		{
			CBaseEntity *pCoat = cl_entitylist->GetBaseEntity( CoatEntIndex( i ) );
			if ( pCoat == pEnt && CoatType( i ) == BOUNCE_POWER && CoatDie( i ) > die )
				die = CoatDie( i );
		}
		if ( die <= gpGlobals->curtime )
			continue;

		bool bHave = false;
		for ( int s = 0; s < s_Seen.Count(); ++s )
		{
			if ( s_Seen[s].ent.Get() == pEnt && s_Seen[s].die >= die - 0.05f )
			{
				bHave = true;
				break;
			}
		}
		if ( bHave )
			continue;

		const Vector center = pEnt->WorldSpaceCenter();
		float bounds = pEnt->BoundingRadius();
		if ( bounds < 24.f )
			bounds = 24.f;
		const Vector start = center + Vector( 0.f, 0.f, bounds + 16.f );
		const Vector end = center - Vector( 0.f, 0.f, 8.f );
		trace_t tr;
		memset( &tr, 0, sizeof( tr ) );
		pEnt->AddDecal( start, end, center, 0, s_decal, true, tr );

		Seen_t rec;
		rec.ent = pEnt;
		rec.die = die;
		s_Seen.AddToTail( rec );
	}
}

void CTFPaintMap::ProjectRepulsionDecals( void )
{
	if ( !tf_paint_enabled.GetBool() )
		return;

	const int cur = m_nStampCursor;
	const int start = ( cur > TF_PAINT_STAMP_MAX ) ? ( cur - TF_PAINT_STAMP_MAX ) : 0;

	for ( int i = m_PropPaint.Count() - 1; i >= 0; --i )
	{
		if ( !m_PropPaint[i].ent.Get() || m_PropPaint[i].serial < start )
			m_PropPaint.Remove( i );
	}

	// Walking onto an old puddle still needs a pass. A new stamp scans immediately.
	if ( gpGlobals->curtime < m_flNextPropPaint && m_nPropPaintCursor == cur )
		return;
	m_flNextPropPaint = gpGlobals->curtime + 0.1f;
	m_nPropPaintCursor = cur;

	static int s_decal = -1;
	static float s_nextLookup = 0.f;
	if ( s_decal < 0 )
	{
		if ( gpGlobals->curtime < s_nextLookup )
			return;
		s_nextLookup = gpGlobals->curtime + 1.f;
		const int idx = effects->Draw_DecalIndexFromName( (char *)s_PropPaintDecal );
		const char *pszName = ( idx >= 0 ) ? effects->Draw_DecalNameFromIndex( idx ) : NULL;
		if ( !TFPaint_IsPropPaintDecal( pszName ) )
			return;
		s_decal = idx;
	}

	struct Live_t
	{
		Vector pos;
		float rad;
		int serial;
	};
	Live_t live[TF_PAINT_STAMP_MAX];
	int nLive = 0;
	for ( int s = start; s < cur; ++s )
	{
		const int slot = s % TF_PAINT_STAMP_MAX;
		const int stored = m_nStampType[slot];
		if ( stored - 1 != BOUNCE_POWER )
			continue;
		const float die = m_flStampDie[slot];
		if ( TFPaint_SurfaceExpired( die ) )
			continue;
		float rad = m_flStampRadius[slot];
		if ( rad < 8.f )
			rad = 8.f;
		live[nLive].pos = m_vecStampPos[slot];
		live[nLive].rad = rad;
		live[nLive].serial = s;
		++nLive;
	}
	if ( nLive <= 0 )
		return;

	int budget = 4;
	C_BaseEntityIterator it;
	for ( C_BaseEntity *pEnt = it.Next(); pEnt && budget > 0; pEnt = it.Next() )
	{
		if ( pEnt == this || pEnt->entindex() <= 0 )
			continue;
		if ( !pEnt->GetModel() || modelinfo->GetModelType( pEnt->GetModel() ) != mod_studio )
			continue;
		if ( pEnt->IsEffectActive( EF_NODRAW ) )
			continue;

		const char *pszClass = pEnt->GetClassname();
		// Players keep the gel in movement. A studio decal on a custom class
		// reads as a leftover coat overlay.
		if ( ToTFPlayer( pEnt ) )
			continue;
		const bool bProp = pszClass && ( !Q_strnicmp( pszClass, "prop_physics", 12 ) || !Q_strnicmp( pszClass, "prop_dynamic", 12 ) || !Q_strnicmp( pszClass, "prop_ragdoll", 12 ) || !Q_strnicmp( pszClass, "tf_ragdoll", 10 ) );
		if ( !pEnt->IsBaseObject() && !bProp )
			continue;

		const Vector origin = pEnt->GetAbsOrigin();
		const Vector center = pEnt->WorldSpaceCenter();
		float bounds = pEnt->BoundingRadius();
		if ( bounds < 24.f )
			bounds = 24.f;

		for ( int i = 0; i < nLive && budget > 0; ++i )
		{
			const float reach = live[i].rad + bounds;
			const float r2 = reach * reach;
			if ( origin.DistToSqr( live[i].pos ) > r2 && center.DistToSqr( live[i].pos ) > r2 )
				continue;

			bool bHave = false;
			for ( int r = 0; r < m_PropPaint.Count(); ++r )
			{
				if ( m_PropPaint[r].serial == live[i].serial && m_PropPaint[r].ent.Get() == pEnt )
				{
					bHave = true;
					break;
				}
			}
			if ( bHave )
				continue;

			Vector dir = center - live[i].pos;
			if ( dir.NormalizeInPlace() < 0.1f )
				dir.Init( 0.f, 0.f, 1.f );
			const Vector start = center - dir * ( bounds + 16.f );
			const Vector end = center + dir * 8.f;
			trace_t tr;
			memset( &tr, 0, sizeof( tr ) );
			pEnt->AddDecal( start, end, live[i].pos, 0, s_decal, true, tr );

			PropPaintRec_t rec;
			rec.ent = pEnt;
			rec.serial = live[i].serial;
			m_PropPaint.AddToTail( rec );
			--budget;
		}
	}
}

// Propulsion gel on props, buildings, weapons, dropped hats, and the corpse.
// Living players keep their own particles. Worn cosmetics stay clean until the
// hat falls off. CP1 scales the blob count by hitbox area. CP2 is the gel color.
static const char *const s_pszPropulsionBlobs = "propulsion_gel_coat";

struct PropulsionBlob_t
{
	EHANDLE ent;
	HPARTICLEFFECT fx;
	int model;
	bool touched;
};

static CUtlVector< PropulsionBlob_t > s_PropulsionBlobs;

static float PropulsionBlobScale( C_BaseAnimating *pAnim )
{
	// A small bottle is about this much hitbox surface. Bigger models emit more
	// blobs of the same size, so a sentry reads as the same coat as a vial.
	const float kBottle = 120.f;
	float area = 0.f;
	if ( pAnim )
	{
		CStudioHdr *pHdr = pAnim->GetModelPtr();
		if ( pHdr && pHdr->IsValid() && pHdr->numhitboxsets() > 0 )
		{
			int set = pAnim->GetHitboxSet();
			if ( set < 0 || set >= pHdr->numhitboxsets() )
				set = 0;
			mstudiohitboxset_t *pSet = pHdr->pHitboxSet( set );
			if ( pSet )
			{
				for ( int i = 0; i < pSet->numhitboxes; ++i )
				{
					mstudiobbox_t *pBox = pSet->pHitbox( i );
					if ( !pBox )
						continue;
					Vector ext = pBox->bbmax - pBox->bbmin;
					ext.x = fabsf( ext.x );
					ext.y = fabsf( ext.y );
					ext.z = fabsf( ext.z );
					area += 2.f * ( ext.x * ext.y + ext.y * ext.z + ext.z * ext.x );
				}
			}
		}
		if ( area < 1.f )
		{
			Vector mins, maxs;
			pAnim->GetRenderBounds( mins, maxs );
			Vector ext = maxs - mins;
			ext.x = fabsf( ext.x );
			ext.y = fabsf( ext.y );
			ext.z = fabsf( ext.z );
			area = 2.f * ( ext.x * ext.y + ext.y * ext.z + ext.z * ext.x );
		}
	}
	float scale = ( area > 1.f ) ? ( area / kBottle ) : 1.f;
	if ( scale < 0.5f )
		scale = 0.5f;
	if ( scale > 16.f )
		scale = 16.f;
	return scale;
}

static bool PropulsionBlob_WornCosmetic( const char *cls )
{
	if ( !cls || !cls[0] )
		return false;
	if ( !V_stricmp( cls, "wearable_item" ) )
		return true;
	if ( V_strnicmp( cls, "tf_wearable", 11 ) )
		return false;
	if ( !V_strnicmp( cls, "tf_wearable_demoshield", 22 ) )
		return false;
	if ( !V_strnicmp( cls, "tf_wearable_razorback", 21 ) )
		return false;
	if ( !V_strnicmp( cls, "tf_wearable_robot_arm", 21 ) )
		return false;
	return true;
}

// Coat stored on this entity. Does not walk to the owner, so a coated engineer
// does not paint every building they own.
static bool PropulsionOnEntity( CBaseEntity *pEnt, int &team )
{
	team = 0;
	CTFPaintMap *pMap = CTFPaintMap::Get();
	if ( !pMap || !pEnt )
		return false;
	const int idx = pEnt->entindex();
	if ( idx <= 0 )
		return false;
	for ( int i = 0; i < TF_PAINT_ENTITY_COAT_MAX; ++i )
	{
		if ( pMap->CoatEntIndex( i ) != idx || pMap->CoatDie( i ) <= gpGlobals->curtime )
			continue;
		if ( pMap->CoatType( i ) != SPEED_POWER )
			continue;
		team = pMap->CoatTeam( i );
		return true;
	}
	return false;
}

static bool PropulsionBlob_Want( C_BaseEntity *pEnt, int &team )
{
	team = 0;
	if ( !pEnt || pEnt->IsPlayer() || pEnt->IsDormant() || !pEnt->GetModel() )
		return false;
	if ( pEnt->IsEffectActive( EF_NODRAW ) )
		return false;

	const char *cls = pEnt->GetClassname();
	if ( PropulsionBlob_WornCosmetic( cls ) )
		return false;

	C_BaseEntity *pGel = pEnt;
	C_TFPlayer *pLocal = C_TFPlayer::GetLocalTFPlayer();
	const bool bViewModel = cls && !V_stricmp( cls, "tf_viewmodel" );
	if ( bViewModel )
	{
		CBaseViewModel *pVM = static_cast< CBaseViewModel * >( pEnt );
		pGel = pVM->GetOwner();
		if ( !pLocal || pGel != pLocal || pLocal->ShouldDraw() )
			return false;
	}

	const bool bWeaponWearable = cls && ( !V_strnicmp( cls, "tf_wearable_demoshield", 22 ) || !V_strnicmp( cls, "tf_wearable_razorback", 21 ) || !V_strnicmp( cls, "tf_wearable_robot_arm", 21 ) );
	const bool bInherit = bViewModel || pEnt->IsBaseCombatWeapon() || bWeaponWearable
		|| dynamic_cast< C_EconWearableGib * >( pEnt ) || dynamic_cast< C_PhysPropClientside * >( pEnt );

	int type = NO_POWER;
	if ( bInherit )
	{
		if ( !TFPaint_QueryGelCoat( pGel, type, team ) || type != SPEED_POWER )
			return false;
	}
	else if ( !PropulsionOnEntity( pEnt, team ) )
	{
		return false;
	}

	if ( bViewModel )
		return true;

	if ( pEnt->IsBaseCombatWeapon() )
	{
		C_TFPlayer *pOwner = ToTFPlayer( pEnt->GetOwnerEntity() );
		if ( pOwner )
		{
			if ( pOwner->GetActiveWeapon() != pEnt )
				return false;
			if ( pOwner == pLocal && !pOwner->ShouldDraw() )
				return false;
		}
		return true;
	}

	if ( pEnt->IsBaseObject() )
		return true;
	if ( cls && !V_strnicmp( cls, "prop_physics", 12 ) )
		return true;
	if ( cls && ( !V_stricmp( cls, "tf_dropped_weapon" ) || !V_stricmp( cls, "tf_ragdoll" ) ) )
		return true;
	if ( cls && ( !V_strnicmp( cls, "tf_wearable_demoshield", 22 ) || !V_strnicmp( cls, "tf_wearable_razorback", 21 ) || !V_strnicmp( cls, "tf_wearable_robot_arm", 21 ) ) )
		return true;
	if ( dynamic_cast< C_EconWearableGib * >( pEnt ) )
		return true;
	if ( dynamic_cast< C_PhysPropClientside * >( pEnt ) )
		return true;
	return false;
}

static void PropulsionBlob_Stop( PropulsionBlob_t &rec )
{
	CNewParticleEffect *pEffect = rec.fx;
	if ( pEffect )
	{
		C_BaseEntity *pOwner = pEffect->GetOwner();
		if ( pOwner )
			pOwner->ParticleProp()->StopEmissionAndDestroyImmediately( pEffect );
		else
			pEffect->StopEmission( false, true );
	}
	rec.fx = NULL;
	rec.ent = NULL;
}

static void TintActiveParticles( CNewParticleEffect *pEffect, int r, int g, int b )
{
	if ( !pEffect )
		return;
	const Vector tint( r * ( 1.f / 255.f ), g * ( 1.f / 255.f ), b * ( 1.f / 255.f ) );
	const int n = pEffect->m_nActiveParticles;
	for ( int i = 0; i < n; ++i )
	{
		float *pTint = pEffect->GetFloatAttributePtrForWrite( PARTICLE_ATTRIBUTE_TINT_RGB, i );
		if ( pTint )
			SetVectorAttribute( pTint, tint );
	}
}

static void UpdatePropulsionBlobs( void )
{
	if ( !tf_paint_enabled.GetBool() )
	{
		for ( int i = s_PropulsionBlobs.Count() - 1; i >= 0; --i )
		{
			PropulsionBlob_Stop( s_PropulsionBlobs[i] );
			s_PropulsionBlobs.FastRemove( i );
		}
		return;
	}

	for ( int i = 0; i < s_PropulsionBlobs.Count(); ++i )
		s_PropulsionBlobs[i].touched = false;

	C_BaseEntityIterator it;
	for ( C_BaseEntity *pEnt = it.Next(); pEnt; pEnt = it.Next() )
	{
		int team = 0;
		if ( !PropulsionBlob_Want( pEnt, team ) )
			continue;

		int slot = -1;
		for ( int i = 0; i < s_PropulsionBlobs.Count(); ++i )
		{
			if ( s_PropulsionBlobs[i].ent.Get() == pEnt )
			{
				slot = i;
				break;
			}
		}
		if ( slot < 0 )
		{
			PropulsionBlob_t rec;
			rec.ent = pEnt;
			rec.fx = NULL;
			rec.model = -1;
			rec.touched = false;
			slot = s_PropulsionBlobs.AddToTail( rec );
		}

		PropulsionBlob_t &rec = s_PropulsionBlobs[slot];
		rec.touched = true;

		const int model = pEnt->GetModelIndex();
		CNewParticleEffect *pEffect = rec.fx;
		if ( pEffect && rec.model != model )
		{
			PropulsionBlob_Stop( rec );
			pEffect = NULL;
			rec.ent = pEnt;
		}
		if ( !pEffect )
		{
			rec.fx = pEnt->ParticleProp()->Create( s_pszPropulsionBlobs, PATTACH_ABSORIGIN_FOLLOW );
			rec.model = model;
			rec.ent = pEnt;
			pEffect = rec.fx;
		}
		if ( !pEffect )
			continue;

		C_BaseAnimating *pAnim = dynamic_cast< C_BaseAnimating * >( pEnt );
		const float scale = PropulsionBlobScale( pAnim );
		int r, g, b;
		TFPaint_GetColor( SPEED_POWER, r, g, b, team );
		// CP1.x is the emitter's count scale. CP2 is the gel color, 0-255.
		// The remap operator misses these, so the tint is written directly too.
		pEffect->SetControlPoint( 1, Vector( scale, scale, scale ) );
		pEffect->SetControlPoint( 2, Vector( r, g, b ) );
		TintActiveParticles( pEffect, r, g, b );
	}

	for ( int i = s_PropulsionBlobs.Count() - 1; i >= 0; --i )
	{
		if ( s_PropulsionBlobs[i].touched )
			continue;
		PropulsionBlob_Stop( s_PropulsionBlobs[i] );
		s_PropulsionBlobs.FastRemove( i );
	}
}

void CTFPaintMap::ClientThink( void )
{
	SetNextClientThink( CLIENT_THINK_ALWAYS );
	UpdateVisibility();
	ApplyNetworkStamps();

	if ( !m_bHaveSeen )
	{
		for ( int i = 0; i < TF_PAINT_BLOB_MAX; ++i )
		{
			m_nBlobSeen[i] = m_nBlobType[i];
			m_vecBlobSeen[i] = m_vecBlobPos[i];
		}
		m_bHaveSeen = true;
		UpdateGreaseBlobs();
		return;
	}

	for ( int i = 0; i < TF_PAINT_BLOB_MAX; ++i )
	{
		if ( m_nBlobSeen[i] > 0 && m_nBlobType[i] <= 0 )
		{
			int packed = m_nBlobSeen[i];
			int gel = ( packed & 0x0F ) - 1;
			int team = ( packed >> 4 ) & 0x0F;
			NotePop( m_vecBlobSeen[i], Vector( 0, 0, 1 ), gel | ( team << 4 ) );
			if ( gel == SIXTH_POWER || gel == SEVENTH_POWER )
				KillGreaseBlob( i, gel );
		}
		m_nBlobSeen[i] = m_nBlobType[i];
		m_vecBlobSeen[i] = m_vecBlobPos[i];
	}

	UpdateGreaseBlobs();
	ProjectRepulsionDecals();
	DecalRepulsionCoats();
	UpdatePropulsionBlobs();
}

void CTFPaintMap::OnDataChanged( DataUpdateType_t updateType )
{
	BaseClass::OnDataChanged( updateType );
	s_pMap = this;
	if ( updateType == DATA_UPDATE_CREATED )
	{
		m_nAppliedCursor = 0;
		m_Atlas.Clear();
		SetNextClientThink( CLIENT_THINK_ALWAYS );
	}
}

void CTFPaintMap::DrawDisc( const Vector &pos, const Vector &normal, float radius, int type, int alpha, bool additive )
{
	if ( radius < 1.f || alpha <= 0 )
		return;

	static IMaterial *s_pSplat = NULL;
	static IMaterial *s_pBlob = NULL;
	if ( !s_pSplat )
	{
		s_pSplat = materials->FindMaterial( "paint/prop_paint_puddle", TEXTURE_GROUP_CLIENT_EFFECTS, false );
		if ( !s_pSplat || s_pSplat->IsErrorMaterial() )
			s_pSplat = materials->FindMaterial( "tftoo/paint/splat", TEXTURE_GROUP_CLIENT_EFFECTS, false );
		s_pBlob = materials->FindMaterial( "tftoo/paint/blob", TEXTURE_GROUP_CLIENT_EFFECTS, false );
		if ( s_pBlob && !s_pBlob->IsErrorMaterial() )
			s_pBlob->IncrementReferenceCount();
	}
	IMaterial *pMat = additive ? s_pBlob : s_pSplat;
	IMaterial *pSheen = NULL;
	if ( !additive && ( type & 0x0F ) == FIFTH_POWER )
		pSheen = TFPaint_NitricSheenMaterial( ( type >> 4 ) & 0x0F );
	if ( pSheen )
		pMat = pSheen;
	if ( !pMat || pMat->IsErrorMaterial() )
		return;

	Vector n = normal;
	if ( n.LengthSqr() < 0.01f )
		n.Init( 0, 0, 1 );
	VectorNormalize( n );

	Vector tangent;
	if ( fabsf( n.z ) > 0.9f )
		tangent = CrossProduct( Vector( 0, 1, 0 ), n );
	else
		tangent = CrossProduct( Vector( 0, 0, 1 ), n );
	VectorNormalize( tangent );
	Vector bitangent = CrossProduct( n, tangent );

	int r = 255, g = 255, b = 255;
	if ( !pSheen )
		TFPaint_GetColor( type, r, g, b );

	const int segs = 8;
	const float kTau = 6.2831853f;
	Vector center = pos + n * 0.6f;

	CMatRenderContextPtr pRenderContext( materials );
	pRenderContext->Bind( pMat );
	pRenderContext->MatrixMode( MATERIAL_MODEL );
	pRenderContext->PushMatrix();
	pRenderContext->LoadIdentity();
	matrix3x4_t ident;
	SetIdentityMatrix( ident );
	pRenderContext->LoadBoneMatrix( 0, ident );
	const VertexFormat_t fmt = pMat->GetVertexFormat();
	const bool bNormal = ( fmt & VERTEX_NORMAL ) != 0;
	const bool bTangent = ( ( fmt & USER_DATA_SIZE_MASK ) >> USER_DATA_SIZE_BIT ) >= 4;
	float tangentUser[4] = { tangent.x, tangent.y, tangent.z, 1.f };
	IMesh *pMesh = pRenderContext->GetDynamicMesh( true, NULL, NULL, pMat );
	CMeshBuilder mb;
	mb.Begin( pMesh, MATERIAL_TRIANGLES, segs );

	for ( int s = 0; s < segs; ++s )
	{
		float a0 = (float)s / (float)segs * kTau;
		float a1 = (float)( s + 1 ) / (float)segs * kTau;
		Vector p0 = center + tangent * ( cosf( a0 ) * radius ) + bitangent * ( sinf( a0 ) * radius );
		Vector p1 = center + tangent * ( cosf( a1 ) * radius ) + bitangent * ( sinf( a1 ) * radius );

		mb.Position3fv( center.Base() );
		if ( bNormal )
			mb.Normal3fv( n.Base() );
		mb.Color4ub( r, g, b, alpha );
		mb.TexCoord2f( 0, 0.5f, 0.5f );
		if ( bTangent )
			mb.UserData( tangentUser );
		mb.AdvanceVertex();

		mb.Position3fv( p0.Base() );
		if ( bNormal )
			mb.Normal3fv( n.Base() );
		mb.Color4ub( r, g, b, 0 );
		mb.TexCoord2f( 0, 0.5f + cosf( a0 ) * 0.5f, 0.5f + sinf( a0 ) * 0.5f );
		if ( bTangent )
			mb.UserData( tangentUser );
		mb.AdvanceVertex();

		mb.Position3fv( p1.Base() );
		if ( bNormal )
			mb.Normal3fv( n.Base() );
		mb.Color4ub( r, g, b, 0 );
		mb.TexCoord2f( 0, 0.5f + cosf( a1 ) * 0.5f, 0.5f + sinf( a1 ) * 0.5f );
		if ( bTangent )
			mb.UserData( tangentUser );
		mb.AdvanceVertex();
	}

	mb.End();
	pMesh->Draw();
	pRenderContext->MatrixMode( MATERIAL_MODEL );
	pRenderContext->PopMatrix();
}

// One soft disc per stamp, pushed out of the surface toward the camera.
// The luxel atlas is the gameplay coat. This is the decal you actually see,
// including when the chart faces into the brush.
void CTFPaintMap::DrawStampDecals( const Vector &eye )
{
	int cur = m_nStampCursor;
	int start = 0;
	if ( cur > TF_PAINT_STAMP_MAX )
		start = cur - TF_PAINT_STAMP_MAX;

	for ( int s = start; s < cur; ++s )
	{
		const int slot = s % TF_PAINT_STAMP_MAX;
		const int stored = m_nStampType[slot];
		if ( stored <= 0 )
			continue;

		const float die = m_flStampDie[slot];
		if ( TFPaint_SurfaceExpired( die ) )
			continue;

		const int type = stored - 1;
		if ( type == NO_POWER )
			continue;

		Vector n = m_vecStampNormal[slot];
		if ( n.NormalizeInPlace() < 0.1f )
			continue;

		const Vector pos = m_vecStampPos[slot];
		if ( ( eye - pos ).LengthSqr() > 1800.f * 1800.f )
			continue;
		// Sit on the camera side of the surface, so a downward normal still
		// paints the floor instead of the quad being clipped inside the brush.
		if ( DotProduct( n, eye - pos ) < 0.f )
			n = -n;

		float rad = m_flStampRadius[slot];
		if ( rad < 8.f )
			rad = 8.f;
		if ( rad > 220.f )
			rad = 220.f;

		const int packed = type | ( ( m_nStampTeam[slot] & 0x0F ) << 4 );
		DrawDisc( pos + n * 1.35f, n, rad, packed, 220, false );
	}
}

int CTFPaintMap::DrawModel( int flags )
{
	if ( flags & STUDIO_SHADOWDEPTHTEXTURE )
		return 0;
	if ( !tf_paint_enabled.GetBool() )
		return 0;

	C_BasePlayer *pLocal = C_BasePlayer::GetLocalPlayer();
	Vector eye = GetAbsOrigin();
	Vector camRight( 1, 0, 0 ), camUp( 0, 0, 1 );
	if ( pLocal )
	{
		eye = pLocal->EyePosition();
		AngleVectors( pLocal->EyeAngles(), NULL, &camRight, &camUp );
	}

	ApplyNetworkStamps();
	// The atlas is clipped to real faces. The old full-radius disc sat on the
	// impact plane and hung in the air past every edge.
	m_Atlas.Draw( eye );

	static IMaterial *s_pBlob = NULL;
	if ( !s_pBlob )
	{
		s_pBlob = materials->FindMaterial( "tftoo/paint/blob", TEXTURE_GROUP_CLIENT_EFFECTS, false );
		if ( s_pBlob && !s_pBlob->IsErrorMaterial() )
			s_pBlob->IncrementReferenceCount();
	}
	IMaterial *pBlob = s_pBlob;
	if ( pBlob && !pBlob->IsErrorMaterial() )
	{
		CMatRenderContextPtr pRenderContext( materials );
		pRenderContext->Bind( pBlob );
		pRenderContext->MatrixMode( MATERIAL_MODEL );
		pRenderContext->PushMatrix();
		pRenderContext->LoadIdentity();
		matrix3x4_t ident;
		SetIdentityMatrix( ident );
		pRenderContext->LoadBoneMatrix( 0, ident );
		for ( int i = 0; i < TF_PAINT_BLOB_MAX; ++i )
		{
			if ( m_nBlobType[i] <= 0 )
				continue;
			int packed = m_nBlobType[i];
			int gel = ( packed & 0x0F ) - 1;
			int team = ( packed >> 4 ) & 0x0F;
			// Grease is the sprite-sheet blob. Keep the flat quad only if that effect failed to spawn.
			if ( ( gel == SIXTH_POWER || gel == SEVENTH_POWER ) && m_pGreaseFx[i] && m_pGreaseFx[i]->m_nActiveParticles > 0 )
				continue;
			int r, g, b;
			TFPaint_GetColor( gel, r, g, b, team );
			const float rad = 7.f;
			Vector c = m_vecBlobPos[i];
			Vector p0 = c - camRight * rad - camUp * rad;
			Vector p1 = c + camRight * rad - camUp * rad;
			Vector p2 = c + camRight * rad + camUp * rad;
			Vector p3 = c - camRight * rad + camUp * rad;

			IMesh *pMesh = pRenderContext->GetDynamicMesh( true, NULL, NULL, pBlob );
			CMeshBuilder mb;
			mb.Begin( pMesh, MATERIAL_TRIANGLES, 2 );
			mb.Position3fv( p0.Base() ); mb.Color4ub( r, g, b, 40 ); mb.TexCoord2f( 0, 0, 1 ); mb.AdvanceVertex();
			mb.Position3fv( p1.Base() ); mb.Color4ub( r, g, b, 40 ); mb.TexCoord2f( 0, 1, 1 ); mb.AdvanceVertex();
			mb.Position3fv( p2.Base() ); mb.Color4ub( r, g, b, 220 ); mb.TexCoord2f( 0, 1, 0 ); mb.AdvanceVertex();
			mb.Position3fv( p0.Base() ); mb.Color4ub( r, g, b, 40 ); mb.TexCoord2f( 0, 0, 1 ); mb.AdvanceVertex();
			mb.Position3fv( p2.Base() ); mb.Color4ub( r, g, b, 220 ); mb.TexCoord2f( 0, 1, 0 ); mb.AdvanceVertex();
			mb.Position3fv( p3.Base() ); mb.Color4ub( r, g, b, 40 ); mb.TexCoord2f( 0, 0, 0 ); mb.AdvanceVertex();
			mb.End();
			pMesh->Draw();
		}
		pRenderContext->MatrixMode( MATERIAL_MODEL );
		pRenderContext->PopMatrix();
	}

	for ( int i = 0; i < 16; ++i )
	{
		float age = gpGlobals->curtime - m_Pops[i].time;
		if ( m_Pops[i].time <= 0.f || age < 0.f || age > 0.35f )
			continue;
		float u = age / 0.35f;
		float rad = 10.f + u * 36.f;
		int alpha = (int)( 180.f * ( 1.f - u ) );
		DrawDisc( m_Pops[i].pos, m_Pops[i].normal, rad, m_Pops[i].type, alpha, true );
	}

	return 1;
}

static const char *GreaseBlobParticle( int team )
{
	if ( team == TF_TEAM_RED )
		return "grease_paint_blob_red";
	if ( team == TF_TEAM_BLUE )
		return "grease_paint_blob_blue";
	return "grease_paint_blob";
}

void CTFPaintMap::KillGreaseBlob( int slot, int splatGel )
{
	if ( slot < 0 || slot >= TF_PAINT_BLOB_MAX )
		return;

	if ( m_pGreaseFx[slot] )
	{
		ParticleProp()->StopEmissionAndDestroyImmediately( m_pGreaseFx[slot] );
		m_pGreaseFx[slot] = NULL;
	}

	if ( splatGel == SEVENTH_POWER )
		DispatchParticleEffect( "glue_blob_pop", m_vecBlobSeen[slot], vec3_angle );
	else if ( splatGel == SIXTH_POWER )
		DispatchParticleEffect( "paint_splat_bounce_01_B", m_vecBlobSeen[slot], vec3_angle );
}

void CTFPaintMap::UpdateGreaseBlobs( void )
{
	for ( int i = 0; i < TF_PAINT_BLOB_MAX; ++i )
	{
		const int packed = m_nBlobType[i];
		const int gel = ( packed & 0x0F ) - 1;
		const int team = ( packed >> 4 ) & 0x0F;
		const bool bSprite = ( gel == SIXTH_POWER || gel == SEVENTH_POWER );
		if ( packed <= 0 || !bSprite )
		{
			KillGreaseBlob( i, -1 );
			continue;
		}

		const Vector pos = m_vecBlobPos[i];
		const char *pszName = ( gel == SEVENTH_POWER ) ? "glue_paint_blob" : GreaseBlobParticle( team );
		const bool bJump = m_pGreaseFx[i] && ( pos - m_vecGreaseAnchor[i] ).LengthSqr() > ( 128.f * 128.f );
		if ( bJump )
			KillGreaseBlob( i, -1 );

		if ( !m_pGreaseFx[i] )
		{
			if ( !g_pParticleSystemMgr->FindParticleSystem( pszName ) )
				continue;
			m_pGreaseFx[i] = ParticleProp()->Create( pszName, PATTACH_CUSTOMORIGIN );
			if ( !m_pGreaseFx[i] )
				continue;
		}

		m_pGreaseFx[i]->SetControlPoint( 0, pos );
		m_pGreaseFx[i]->SetSortOrigin( pos );
		m_vecGreaseAnchor[i] = pos;
		int r, g, b;
		TFPaint_GetColor( gel, r, g, b, team );
		m_pGreaseFx[i]->SetControlPoint( 2, Vector( r, g, b ) );
		TintActiveParticles( m_pGreaseFx[i], r, g, b );
	}
}

void TFPaint_ClearDebuffCoat( CBaseEntity *pEnt )
{
	(void)pEnt;
}

#else // server

static void ThinkPropulsionSlip( void );

static bool TFPaint_IsPhysicsProp( CBaseEntity *pEnt )
{
	if ( !pEnt )
		return false;
	const char *pszClass = pEnt->GetClassname();
	return pszClass && !Q_strnicmp( pszClass, "prop_physics", 12 );
}

// Static props the engine will not trace: solid 0 in the map. 2fort places
// about half of its prop_static entities this way (computers, chairs, crates).
// Their VMTs also set $nodecal, which is about studio decals, not this overlay.
static CUtlVector< ICollideable * > s_StaticProps;
static bool s_bStaticPropsReady = false;

static void TFPaint_ResetStaticProps( void )
{
	s_StaticProps.RemoveAll();
	s_bStaticPropsReady = false;
}

static void TFPaint_EnsureStaticProps( void )
{
	if ( s_bStaticPropsReady || !staticpropmgr )
		return;
	s_bStaticPropsReady = true;
	staticpropmgr->GetAllStaticProps( &s_StaticProps );
}

static bool TFPaint_RayHitsAABB( const Vector &start, const Vector &end, const Vector &mins, const Vector &maxs, float &outFrac )
{
	const Vector dir = end - start;
	float tmin = 0.f;
	float tmax = 1.f;
	for ( int axis = 0; axis < 3; ++axis )
	{
		const float delta = dir[axis];
		const float origin = start[axis];
		if ( fabsf( delta ) < 1.0e-8f )
		{
			if ( origin < mins[axis] || origin > maxs[axis] )
				return false;
			continue;
		}
		const float inv = 1.f / delta;
		float t1 = ( mins[axis] - origin ) * inv;
		float t2 = ( maxs[axis] - origin ) * inv;
		if ( t1 > t2 )
		{
			const float swap = t1;
			t1 = t2;
			t2 = swap;
		}
		if ( t1 > tmin )
			tmin = t1;
		if ( t2 < tmax )
			tmax = t2;
		if ( tmin > tmax )
			return false;
	}
	if ( tmax < 0.f || tmin > 1.f )
		return false;
	outFrac = ( tmin < 0.f ) ? 0.f : tmin;
	return true;
}

// Engine traces report a solid static prop as worldspawn with hitbox = index + 1.
static bool TFPaint_IsStaticPropTrace( const trace_t &tr )
{
	if ( !tr.m_pEnt )
		return false;
	if ( staticpropmgr && staticpropmgr->IsStaticProp( tr.m_pEnt ) )
		return true;
	return tr.m_pEnt->IsWorld() && tr.hitbox > 0;
}

// Non-solid static props are not in the spatial partition. Trace the model's
// vcollide so a splat can sit on the mesh instead of the wall behind it.
static void TFPaint_IncludeNonSolidStaticProps( const Vector &start, const Vector &end, trace_t &tr )
{
	if ( !staticpropmgr || !modelinfo || !physcollision )
		return;
	if ( tr.startsolid )
		return;
	if ( start.DistToSqr( end ) < 0.25f )
		return;

	TFPaint_EnsureStaticProps();
	if ( s_StaticProps.Count() <= 0 )
		return;

	Ray_t ray;
	ray.Init( start, end );
	float best = tr.fraction;
	trace_t bestTr;
	int bestIndex = -1;
	bool bFound = false;
	memset( &bestTr, 0, sizeof( bestTr ) );

	for ( int i = 0; i < s_StaticProps.Count(); ++i )
	{
		ICollideable *pCol = s_StaticProps[i];
		if ( !pCol || pCol->GetSolid() != SOLID_NONE )
			continue;

		Vector bmin, bmax;
		pCol->WorldSpaceSurroundingBounds( &bmin, &bmax );
		float aabbFrac = 1.f;
		if ( !TFPaint_RayHitsAABB( start, end, bmin, bmax, aabbFrac ) || aabbFrac >= best )
			continue;

		const int modelIndex = pCol->GetCollisionModelIndex();
		if ( modelIndex < 0 )
			continue;
		vcollide_t *pCollide = modelinfo->GetVCollide( modelIndex );
		if ( !pCollide || pCollide->solidCount <= 0 )
			continue;

		const Vector &origin = pCol->GetCollisionOrigin();
		const QAngle &angles = pCol->GetCollisionAngles();
		int solids = pCollide->solidCount;
		if ( solids > 32 )
			solids = 32;
		for ( int s = 0; s < solids; ++s )
		{
			if ( !pCollide->solids[s] )
				continue;
			trace_t propTr;
			memset( &propTr, 0, sizeof( propTr ) );
			propTr.fraction = 1.f;
			physcollision->TraceBox( ray, pCollide->solids[s], origin, angles, &propTr );
			if ( propTr.startsolid || propTr.fraction >= best || propTr.fraction >= 1.f )
				continue;
			best = propTr.fraction;
			bestTr = propTr;
			bestIndex = i;
			bFound = true;
		}
	}

	if ( !bFound )
		return;

	const float fraction = bestTr.fraction;
	const Vector endpos = bestTr.endpos;
	const cplane_t plane = bestTr.plane;
	memset( &tr, 0, sizeof( tr ) );
	tr.fraction = fraction;
	tr.endpos = endpos;
	tr.plane = plane;
	tr.contents = CONTENTS_SOLID;
	tr.hitbox = bestIndex + 1;
	tr.m_pEnt = UTIL_EntityByIndex( 0 );
	if ( tr.plane.normal.LengthSqr() < 0.01f )
	{
		tr.plane.normal = start - end;
		VectorNormalize( tr.plane.normal );
	}
}

// Grease and glue skip teammates so the blob can still paint the wall behind
// them. Repulsion gel coats allies too, plus enemy buildings and physics props.
class CTraceFilterPaintBlob : public CTraceFilterSimple
{
public:
	CTraceFilterPaintBlob( const IHandleEntity *pass, CBaseEntity *pOwner, bool bHitAllies )
		: CTraceFilterSimple( pass, COLLISION_GROUP_NONE ), m_pOwner( pOwner ), m_bHitAllies( bHitAllies ) {}

	virtual bool ShouldHitEntity( IHandleEntity *pHandle, int contentsMask )
	{
		CBaseEntity *pEnt = EntityFromEntityHandle( pHandle );
		if ( !pEnt )
			return false;
		if ( pEnt->IsPlayer() )
		{
			if ( !m_pOwner || pEnt == m_pOwner )
				return false;
			if ( !m_bHitAllies && pEnt->GetTeamNumber() == m_pOwner->GetTeamNumber() )
				return false;
			return true;
		}
		if ( !m_bHitAllies )
			return CTraceFilterSimple::ShouldHitEntity( pHandle, contentsMask );

		if ( pEnt->IsBaseObject() )
		{
			if ( m_pOwner && pEnt->GetTeamNumber() == m_pOwner->GetTeamNumber() )
				return false;
			return true;
		}
		const char *pszClass = pEnt->GetClassname();
		if ( pszClass && !Q_strnicmp( pszClass, "prop_physics", 12 ) )
			return true;
		return false;
	}

private:
	CBaseEntity *m_pOwner;
	bool m_bHitAllies;
};

// Decals stick to world brushes and static props. Players, dynamic props,
// physics props, and func_brush are not surfaces, so the trace goes through them.
// Grease and nitric also stop on water.
class CTraceFilterPaintDecal : public CTraceFilter
{
public:
	explicit CTraceFilterPaintDecal( bool bHitWater = false ) : m_bHitWater( bHitWater ) {}

	virtual bool ShouldHitEntity( IHandleEntity *pHandle, int contentsMask )
	{
		if ( !pHandle )
			return false;
		if ( staticpropmgr->IsStaticProp( pHandle ) )
			return true;

		CBaseEntity *pEnt = EntityFromEntityHandle( pHandle );
		if ( !pEnt || pEnt->IsPlayer() )
			return false;
		if ( m_bHitWater )
		{
			const char *psz = pEnt->GetClassname();
			if ( psz && V_stristr( psz, "water" ) )
				return true;
		}
		// Worldspawn only. func_brush is a brush entity and is not a gel surface.
		return pEnt->IsWorld();
	}

	virtual TraceType_t GetTraceType() const
	{
		// Static props are passed through ShouldHitEntity, unlike TRACE_EVERYTHING.
		return TRACE_EVERYTHING_FILTER_PROPS;
	}

	bool m_bHitWater;
};

// $compilepassbullets becomes CONTENTS_GRATE on brushes. Props keep the
// material flag even when their collision contents are still solid.
static bool TFPaint_SurfacePassBullets( const trace_t &tr )
{
	if ( tr.contents & CONTENTS_GRATE )
		return true;
	if ( !materials )
		return false;

	const char *pszName = tr.surface.name;
	if ( !pszName || !pszName[0] )
		return false;

	IMaterial *pMat = materials->FindMaterial( pszName, TEXTURE_GROUP_OTHER, false );
	if ( !pMat || pMat->IsErrorMaterial() )
		return false;

	bool bFound = false;
	IMaterialVar *pVar = pMat->FindVar( "$compilepassbullets", &bFound, false );
	if ( bFound && pVar && pVar->GetIntValue() != 0 )
		return true;
	// vbsp treats this as nodraw plus pass-bullets.
	pVar = pMat->FindVar( "$compileinvisible", &bFound, false );
	return bFound && pVar && pVar->GetIntValue() != 0;
}

// Keep going until a surface a bullet would stop on. A grate in the middle
// of the segment is not the splash.
static void TFPaint_TraceThrough( const Vector &start, const Vector &end, const Vector &mins, const Vector &maxs, trace_t &tr, bool bHitWater = false )
{
	CTraceFilterPaintDecal filter( bHitWater );
	Vector from = start;
	memset( &tr, 0, sizeof( tr ) );
	tr.fraction = 1.f;
	unsigned int mask = TF_PAINT_VIS_MASK;
	if ( bHitWater )
		mask |= MASK_WATER;

	for ( int i = 0; i < 8; ++i )
	{
		UTIL_TraceHull( from, end, mins, maxs, mask, &filter, &tr );
		TFPaint_IncludeNonSolidStaticProps( from, end, tr );
		if ( tr.startsolid )
		{
			if ( TFPaint_SurfacePassBullets( tr ) )
			{
				Vector dir = end - from;
				if ( dir.NormalizeInPlace() < 0.1f )
					return;
				from += dir * 4.f;
				if ( DotProduct( end - from, dir ) <= 0.f )
				{
					tr.fraction = 1.f;
					return;
				}
				continue;
			}
			// Stepped out of a grate into the next real surface.
			if ( i > 0 )
			{
				tr.startsolid = false;
				tr.fraction = 0.f;
				tr.endpos = from;
			}
			return;
		}
		if ( tr.fraction >= 1.f )
			return;
		if ( !TFPaint_SurfacePassBullets( tr ) )
			return;

		Vector dir = end - from;
		const float remain = dir.NormalizeInPlace();
		if ( remain < 1.f )
			break;
		const float step = tr.fraction * remain + 1.f;
		if ( step >= remain - 0.5f )
			break;
		from += dir * step;
	}

	tr.fraction = 1.f;
}

void TFPaint_TraceDecal( const Vector &start, const Vector &end, const Vector &mins, const Vector &maxs, trace_t &tr )
{
	TFPaint_TraceThrough( start, end, mins, maxs, tr );
}

bool TFPaint_SplashBlocked( const Vector &from, const Vector &to )
{
	if ( from.DistToSqr( to ) < 1.f )
		return false;

	// Brushes compiled with $compilepassbullets are CONTENTS_GRATE. Leave them
	// out of the mask, then step through any prop that still uses the material.
	const unsigned int mask = MASK_SOLID_BRUSHONLY & ~CONTENTS_GRATE;
	Vector start = from;
	for ( int i = 0; i < 8; ++i )
	{
		trace_t tr;
		UTIL_TraceLine( start, to, mask, NULL, COLLISION_GROUP_NONE, &tr );
		if ( tr.startsolid )
		{
			if ( !TFPaint_SurfacePassBullets( tr ) )
				return true;
			Vector dir = to - start;
			if ( dir.NormalizeInPlace() < 0.1f )
				return false;
			start += dir * 8.f;
			if ( DotProduct( to - start, dir ) <= 0.f )
				return false;
			continue;
		}
		if ( tr.fraction >= 1.f )
			return false;
		if ( !TFPaint_SurfacePassBullets( tr ) )
			return true;

		Vector dir = to - start;
		const float remain = dir.NormalizeInPlace();
		if ( remain < 1.f )
			return false;
		const float step = tr.fraction * remain + 2.f;
		if ( step >= remain - 0.5f )
			return false;
		start += dir * step;
	}
	return false;
}

// A hit is a decal surface only when it is a world brush or a static prop.
// Players are never a surface, even if a projectile stopped on one.
static bool TFPaint_TraceIsDecalSurface( const trace_t &tr, bool bForce, bool bAllowWater = false )
{
	if ( tr.fraction >= 1.f || tr.startsolid )
		return false;
	if ( tr.surface.flags & SURF_SKY )
		return false;
	// Water materials are $nodecal. Grease and nitric coat that plane anyway.
	if ( bAllowWater && ( tr.contents & MASK_WATER ) )
		return true;
	if ( TFPaint_SurfacePassBullets( tr ) )
		return false;

	// Solid static props come back as worldspawn with a hitbox. Their materials
	// set $nodecal because the studio decal shader is unsupported. Gel is an
	// overlay, so that flag does not apply. Non-solid props are filled in above.
	if ( TFPaint_IsStaticPropTrace( tr ) )
		return true;

	if ( tr.m_pEnt )
	{
		if ( tr.m_pEnt->IsPlayer() || !tr.m_pEnt->IsWorld() )
			return false;
	}

	if ( !bForce && TFPaint_SurfaceBlocksPaint( tr ) )
		return false;
	return true;
}

// Find the brush or static prop a splat should stick to. pos may be a player
// the projectile actually touched; that is not where the decal goes.
static bool TFPaint_ResolveDecalSurface( const Vector &pos, const Vector &hintNormal, float reach, bool bForce, Vector &outPos, Vector &outNormal, bool bHitWater = false )
{
	if ( reach < 8.f )
		reach = 8.f;

	Vector n = hintNormal;
	if ( n.LengthSqr() < 0.01f )
		n.Init( 0.f, 0.f, 1.f );
	VectorNormalize( n );

	const Vector along[2] = { -n, n };
	const float nearReach = ( reach < 24.f ) ? reach : 24.f;
	const float passes[2] = { nearReach, reach };
	for ( int pass = 0; pass < 2; ++pass )
	{
		if ( pass == 1 && reach <= nearReach + 1.f )
			break;
		for ( int i = 0; i < 2; ++i )
		{
			const Vector start = pos - along[i] * 2.f;
			const Vector end = pos + along[i] * passes[pass];
			trace_t tr;
			TFPaint_TraceThrough( start, end, vec3_origin, vec3_origin, tr, bHitWater );
			if ( !TFPaint_TraceIsDecalSurface( tr, bForce, bHitWater ) )
				continue;
			outPos = tr.endpos;
			outNormal = tr.plane.normal;
			if ( outNormal.LengthSqr() < 0.01f )
				outNormal = -along[i];
			return true;
		}
	}

	static const Vector dirs[6] =
	{
		Vector( 0, 0, -1 ), Vector( 0, 0, 1 ),
		Vector( 1, 0, 0 ), Vector( -1, 0, 0 ),
		Vector( 0, 1, 0 ), Vector( 0, -1, 0 ),
	};
	float best = reach;
	bool found = false;
	for ( int i = 0; i < 6; ++i )
	{
		trace_t tr;
		TFPaint_TraceThrough( pos, pos + dirs[i] * reach, vec3_origin, vec3_origin, tr, bHitWater );
		if ( !TFPaint_TraceIsDecalSurface( tr, bForce, bHitWater ) )
			continue;
		const float dist = tr.fraction * reach;
		if ( dist < best )
		{
			best = dist;
			outPos = tr.endpos;
			outNormal = tr.plane.normal;
			if ( outNormal.LengthSqr() < 0.01f )
				outNormal = -dirs[i];
			found = true;
		}
	}
	return found;
}

// A jar that falls through the surface still detonates on the pool floor.
// Grease and nitric belong on the water, not under it.
static bool TFPaint_LiftOntoWater( const Vector &pos, float reach, Vector &outPos, Vector &outNormal )
{
	if ( reach < 32.f )
		reach = 32.f;
	if ( reach > 512.f )
		reach = 512.f;

	const Vector above( 0.f, 0.f, 4.f );
	if ( ( enginetrace->GetPointContents( pos + above ) & MASK_WATER ) == 0 )
		return false;

	Vector top = pos;
	bool bLeft = false;
	for ( float z = 8.f; z <= reach; z += 8.f )
	{
		const Vector p = pos + Vector( 0.f, 0.f, z );
		if ( ( enginetrace->GetPointContents( p ) & MASK_WATER ) == 0 )
		{
			top = p;
			bLeft = true;
			break;
		}
	}
	if ( !bLeft )
		return false;

	for ( float z = 0.f; z <= 24.f; z += 1.f )
	{
		const Vector p = top - Vector( 0.f, 0.f, z );
		if ( ( enginetrace->GetPointContents( p ) & MASK_WATER ) != 0 )
		{
			outPos = p + Vector( 0.f, 0.f, 1.f );
			outNormal.Init( 0.f, 0.f, 1.f );
			return true;
		}
	}
	return false;
}

void CTFPaintMap::PaintSphere( const Vector &pos, const Vector &normal, int type, float radius, float flCoatLife, int iTeam, bool bForce, CBaseEntity *pOwner )
{
	if ( !tf_paint_enabled.GetBool() )
		return;
	if ( type == NO_POWER )
	{
		EraseSphere( pos, radius );
		return;
	}
	if ( radius < 4.f )
		radius = 4.f;
	if ( radius > 250.f )
		radius = 250.f;

	Vector n = normal;
	if ( n.LengthSqr() < 0.01f )
		n.Init( 0, 0, 1 );
	VectorNormalize( n );

	Vector stampPos = pos;
	Vector stampN = n;
	float reach = radius;
	if ( reach < 24.f )
		reach = 24.f;
	if ( reach > 128.f )
		reach = 128.f;
	const bool bHitWater = ( type == FIFTH_POWER || type == SIXTH_POWER );
	// A player contact is not a decal. Move the splat onto the brush or static prop.
	if ( !TFPaint_ResolveDecalSurface( pos, n, reach, bForce, stampPos, stampN, bHitWater ) && !bForce )
		return;

	bool bOnWater = false;
	if ( bHitWater )
	{
		Vector waterPos, waterN;
		if ( TFPaint_LiftOntoWater( stampPos, 512.f, waterPos, waterN ) )
		{
			stampPos = waterPos;
			stampN = waterN;
			bOnWater = true;
		}
		else
		{
			if ( stampN.z < 0.f )
				stampN = -stampN;
			bOnWater = TFPaint_IsWaterSurface( stampPos, stampN );
			if ( !bOnWater && TFPaint_IsWaterSurface( stampPos, Vector( 0.f, 0.f, 1.f ) ) )
			{
				stampN.Init( 0.f, 0.f, 1.f );
				bOnWater = true;
			}
		}
	}

	PushStamp( stampPos, stampN, type, radius, flCoatLife, iTeam, pOwner );
	if ( type == SIXTH_POWER )
		AddGreaseCoat( stampPos, stampN, radius, flCoatLife, pOwner, bOnWater );
	// One splat. Replaying the whole log here is what hitches the server
	// every time propulsion or grease drips a new puddle.
	const int slot = ( m_nStampCursor - 1 ) % TF_PAINT_STAMP_MAX;
	const float die = ( slot >= 0 ) ? m_flStampDie[slot] : 0.f;
	if ( !tf_paint_no_fade.GetBool() && die > 0.f && ( m_flNextCoatExpire <= 0.f || die < m_flNextCoatExpire ) )
		m_flNextCoatExpire = die;
	m_Atlas.Stamp( stampPos, stampN, type, radius, iTeam );
}

void CTFPaintMap::PushStamp( const Vector &pos, const Vector &normal, int type, float radius, float flCoatLife, int iTeam, CBaseEntity *pOwner )
{
	int cursor = m_nStampCursor;
	int slot = cursor % TF_PAINT_STAMP_MAX;
	int stored = type + 1;
	if ( stored < 1 )
		stored = 1;
	if ( stored > 15 )
		stored = 15;
	float r = radius;
	if ( r < 0.f )
		r = 0.f;
	if ( r > 250.f )
		r = 250.f;

	float die = 0.f;
	if ( flCoatLife > 0.f )
		die = gpGlobals->curtime + flCoatLife;

	if ( iTeam < 0 )
		iTeam = 0;
	if ( iTeam > 15 )
		iTeam = 15;

	m_vecStampPos.Set( slot, pos );
	m_vecStampNormal.Set( slot, normal );
	m_nStampType.Set( slot, stored );
	m_nStampTeam.Set( slot, iTeam );
	m_flStampRadius.Set( slot, r );
	m_flStampDie.Set( slot, die );
	m_flStampLife[slot] = ( flCoatLife > 0.f ) ? flCoatLife : 0.f;
	// A reused slot must not keep the painter of the stamp it replaced.
	m_hStampOwner[slot] = pOwner;
	m_nStampCursor = cursor + 1;
}

void CTFPaintMap::EraseSphere( const Vector &pos, float radius )
{
	float r2 = radius;
	if ( r2 < 8.f )
		r2 = 8.f;
	if ( r2 > 250.f )
		r2 = 250.f;
	// An erase is an event. Zeroing an old slot would delete it from the log
	// and the client would replay the gel that was supposed to be gone.
	PushStamp( pos, vec3_origin, NO_POWER, r2, 0.f, 0 );
	m_Atlas.Erase( pos, r2 );
}

void CTFPaintMap::ReplayStamps( void )
{
	m_Atlas.Clear();

	int cur = m_nStampCursor;
	int start = 0;
	if ( cur > TF_PAINT_STAMP_MAX )
		start = cur - TF_PAINT_STAMP_MAX;

	float flNext = 0.f;
	for ( int s = start; s < cur; ++s )
	{
		int slot = s % TF_PAINT_STAMP_MAX;
		int stored = m_nStampType[slot];
		if ( stored <= 0 )
			continue;

		float die = m_flStampDie[slot];
		if ( TFPaint_SurfaceExpired( die ) )
			continue;
		if ( !tf_paint_no_fade.GetBool() && die > 0.f && ( flNext <= 0.f || die < flNext ) )
			flNext = die;

		int type = stored - 1;
		float radius = m_flStampRadius[slot];
		Vector pos = m_vecStampPos[slot];
		Vector n = m_vecStampNormal[slot];
		if ( type == NO_POWER || n.LengthSqr() < 0.01f )
		{
			m_Atlas.Erase( pos, radius );
			continue;
		}
		m_Atlas.Stamp( pos, n, type, radius, m_nStampTeam[slot] );
	}

	m_flNextCoatExpire = flNext;
}

void CTFPaintMap::AddBlob( const Vector &pos, const Vector &vel, int type, CBaseEntity *pOwner, float flCoatLife )
{
	if ( !tf_paint_enabled.GetBool() )
		return;

	int slot = -1;
	for ( int i = 0; i < TF_PAINT_BLOB_MAX; ++i )
	{
		if ( m_nBlobType[i] <= 0 )
		{
			slot = i;
			break;
		}
	}
	if ( slot < 0 )
	{
		slot = m_iBlobCursor % TF_PAINT_BLOB_MAX;
		++m_iBlobCursor;
	}

	int team = 0;
	if ( pOwner )
		team = pOwner->GetTeamNumber();
	m_vecBlobPos.Set( slot, pos );
	m_vecBlobVel[slot] = vel;
	m_nBlobType.Set( slot, ( ( type + 1 ) & 0x0F ) | ( ( team & 0x0F ) << 4 ) );
	m_flBlobDie[slot] = gpGlobals->curtime + 8.0f;
	m_flBlobCoatLife[slot] = flCoatLife;
	m_hBlobOwner[slot] = pOwner;
}

void CTFPaintMap::PlaySplatSound( const Vector &pos )
{
	if ( gpGlobals->curtime < m_flNextSplatSound )
		return;

	CPASAttenuationFilter sndFilter( pos, SNDLVL_70dB );
	EmitSound_t ep;
	ep.m_pSoundName = "Paint.Splat";
	ep.m_flVolume = 0.55f;
	ep.m_SoundLevel = SNDLVL_70dB;
	ep.m_pOrigin = &pos;
	EmitSound( sndFilter, entindex(), ep );
	m_flNextSplatSound = gpGlobals->curtime + 0.07f;
}

// A propulsion coat drips the painter's gel. Same spacing, size, and poll
// rate as the puddles the thrown vial leaves in the air.
struct PropulsionCoat_t
{
	EHANDLE ent;
	EHANDLE owner;
	float until;
	float span;
	int team;
	Vector last;
};

static CUtlVector< PropulsionCoat_t > s_PropulsionCoats;

static void NotePropulsionCoat( CBaseEntity *pEnt, int team, float until, CBaseEntity *pOwner )
{
	if ( !pEnt || until <= gpGlobals->curtime )
		return;
	const float span = until - gpGlobals->curtime;
	for ( int i = 0; i < s_PropulsionCoats.Count(); ++i )
	{
		PropulsionCoat_t &rec = s_PropulsionCoats[i];
		if ( rec.ent.Get() != pEnt )
			continue;
		if ( rec.until <= gpGlobals->curtime )
			rec.span = 0.f;
		if ( until > rec.until )
			rec.until = until;
		if ( span > rec.span )
			rec.span = span;
		rec.team = team;
		rec.owner = pOwner;
		return;
	}
	PropulsionCoat_t rec;
	rec.ent = pEnt;
	rec.until = until;
	rec.span = span;
	rec.team = team;
	rec.owner = pOwner;
	rec.last = vec3_origin;
	s_PropulsionCoats.AddToTail( rec );
}

static void ThinkPropulsionCoats( void )
{
	static float s_flNext = 0.f;
	if ( gpGlobals->curtime < s_flNext )
		return;
	s_flNext = gpGlobals->curtime + 0.08f;

	for ( int i = s_PropulsionCoats.Count() - 1; i >= 0; --i )
	{
		PropulsionCoat_t &rec = s_PropulsionCoats[i];
		CBaseEntity *pEnt = rec.ent.Get();
		CTFPlayer *pPlayer = ToTFPlayer( pEnt );
		if ( !pPlayer || !pPlayer->IsAlive() || gpGlobals->curtime >= rec.until )
		{
			s_PropulsionCoats.FastRemove( i );
			continue;
		}

		const Vector pos = pPlayer->GetAbsOrigin();
		const bool bFirst = ( rec.last == vec3_origin );
		if ( !bFirst && ( pos - rec.last ).LengthSqr() <= ( 20.f * 20.f ) )
			continue;

		trace_t tr;
		TFPaint_TraceDecal( pos + Vector( 0.f, 0.f, 8.f ), pos + Vector( 0.f, 0.f, -512.f ), vec3_origin, vec3_origin, tr );
		if ( tr.fraction < 1.f && !( tr.surface.flags & SURF_SKY ) )
		{
			TFPaint_PaintSphere( tr.endpos, tr.plane.normal, SPEED_POWER, 36.f, TF_PROPULSION_PUDDLE_TIME, rec.team, false, rec.owner.Get() );
			rec.last = pos;
		}
	}
}

void CTFPaintMap::Think( void )
{
	SetNextThink( gpGlobals->curtime );

	static bool s_bNoFade = false;
	const bool bNoFade = tf_paint_no_fade.GetBool();
	if ( bNoFade != s_bNoFade )
	{
		s_bNoFade = bNoFade;
		ReplayStamps();
	}
	else if ( !bNoFade && m_flNextCoatExpire > 0.f && gpGlobals->curtime >= m_flNextCoatExpire )
		ReplayStamps();

	const float dt = Clamp( gpGlobals->frametime, 0.f, 0.05f );
	if ( dt <= 0.f )
		return;

	const float gravity = GetCurrentGravity();
	const float blobR = 3.0f;
	const float splatR = tf_paint_splat_radius.GetFloat();
	Vector mins( -blobR, -blobR, -blobR );
	Vector maxs( blobR, blobR, blobR );

	for ( int i = 0; i < TF_PAINT_BLOB_MAX; ++i )
	{
		int packed = m_nBlobType[i];
		if ( ( packed & 0x0F ) <= 0 )
			continue;

		if ( gpGlobals->curtime > m_flBlobDie[i] || m_vecBlobPos[i].z < -2048.f )
		{
			m_nBlobType.Set( i, 0 );
			m_flBlobCoatLife[i] = 0.f;
			m_hBlobOwner[i] = NULL;
			continue;
		}

		m_vecBlobVel[i].z -= gravity * dt;
		Vector next = m_vecBlobPos[i] + m_vecBlobVel[i] * dt;

		const bool bStickyShot = ( m_flBlobCoatLife[i] > 0.f );
		const int typeNow = ( packed & 0x0F ) - 1;
		const bool bRepulseShot = ( typeNow == BOUNCE_POWER );
		const bool bSpeedShot = ( typeNow == SPEED_POWER );
		const bool bCoatWater = ( typeNow == FIFTH_POWER || typeNow == SIXTH_POWER );
		if ( bCoatWater )
		{
			const int c0 = enginetrace->GetPointContents( m_vecBlobPos[i] );
			const int c1 = enginetrace->GetPointContents( next );
			if ( ( c1 & MASK_WATER ) && ( c0 & MASK_WATER ) == 0 )
			{
				Vector a = m_vecBlobPos[i];
				Vector b = next;
				for ( int s = 0; s < 6; ++s )
				{
					const Vector mid = ( a + b ) * 0.5f;
					if ( enginetrace->GetPointContents( mid ) & MASK_WATER )
						b = mid;
					else
						a = mid;
				}
				const int team = ( packed >> 4 ) & 0x0F;
				PaintSphere( a, Vector( 0.f, 0.f, 1.f ), typeNow, splatR, m_flBlobCoatLife[i], team, true, m_hBlobOwner[i].Get() );
				PlaySplatSound( a );
				m_nBlobType.Set( i, 0 );
				m_flBlobCoatLife[i] = 0.f;
				m_hBlobOwner[i] = NULL;
				continue;
			}
		}
		trace_t tr;
		TFPaint_TraceThrough( m_vecBlobPos[i], next, mins, maxs, tr, bCoatWater );

		if ( bStickyShot || bRepulseShot || bSpeedShot )
		{
			trace_t entTr;
			CBaseEntity *pOwner = m_hBlobOwner[i].Get();
			CTraceFilterPaintBlob entFilter( this, pOwner, bRepulseShot || bSpeedShot );
			UTIL_TraceHull( m_vecBlobPos[i], next, mins, maxs, MASK_SHOT, &entFilter, &entTr );
			const bool bEntCloser = entTr.fraction < 1.f && ( tr.fraction >= 1.f || entTr.fraction <= tr.fraction + 0.001f );
			if ( bEntCloser && entTr.m_pEnt && !staticpropmgr->IsStaticProp( entTr.m_pEnt ) )
			{
				int team = ( packed >> 4 ) & 0x0F;
				const int type = typeNow;

				if ( bRepulseShot && TFPaint_CoatWithRepulsion( entTr.m_pEnt, pOwner ) )
				{
					PlaySplatSound( entTr.endpos );
					m_nBlobType.Set( i, 0 );
					m_flBlobCoatLife[i] = 0.f;
					m_hBlobOwner[i] = NULL;
					continue;
				}

				if ( bSpeedShot && !ToTFPlayer( entTr.m_pEnt ) && TFPaint_CoatWithPropulsion( entTr.m_pEnt, pOwner ) )
				{
					PlaySplatSound( entTr.endpos );
					m_nBlobType.Set( i, 0 );
					m_flBlobCoatLife[i] = 0.f;
					m_hBlobOwner[i] = NULL;
					continue;
				}

				CTFPlayer *pVictim = ToTFPlayer( entTr.m_pEnt );
				if ( pVictim )
				{
					// Not the painter's team, so this is the other team.
					if ( pVictim->IsAlive() && pVictim->GetTeamNumber() != team )
					{
						if ( type == SEVENTH_POWER )
							pVictim->m_Shared.AddGlue( tf_paint_glue_time.GetFloat(), pOwner );
						else
						{
							if ( type == SIXTH_POWER )
								pVictim->m_Shared.AddGreaseDebuff( tf_paint_ice_time.GetFloat(), pOwner );
							else if ( type == SPEED_POWER )
							{
								pVictim->m_Shared.AddIcePhysics( tf_paint_ice_time.GetFloat(), pOwner );
								NotePropulsionCoat( pVictim, team, gpGlobals->curtime + tf_paint_ice_time.GetFloat(), pOwner );
							}
							else if ( type != BOUNCE_POWER )
								pVictim->m_Shared.AddIcePhysics( tf_paint_ice_time.GetFloat(), pOwner );
							// Repulsion is the bounce coat, not a wet drip.
							if ( type != BOUNCE_POWER )
								pVictim->m_Shared.AddWet( 10.f, pOwner );
						}
						PlaySplatSound( entTr.endpos );
					}
					// The player is not where the decal goes. If this step also
					// reached a brush or static prop, fall through and stamp that.
					if ( !TFPaint_TraceIsDecalSurface( tr, false, bCoatWater ) )
					{
						Vector push = m_vecBlobVel[i];
						if ( push.NormalizeInPlace() < 0.1f )
							push = next - m_vecBlobPos[i];
						VectorNormalize( push );
						float skip = pVictim->BoundingRadius();
						if ( skip < 24.f )
							skip = 24.f;
						m_vecBlobPos.Set( i, entTr.endpos + push * ( skip + 8.f ) );
						continue;
					}
				}
				else if ( entTr.m_pEnt->IsBaseObject() )
				{
					// Grease coats every building it hits. Allied coats speed the
					// building. Enemy coats speed sappers and the red tape, and
					// let fire catch. They do not get the allied combat buffs.
					if ( type == SIXTH_POWER )
					{
						const float flLife = m_flBlobCoatLife[i];
						PaintSphere( entTr.m_pEnt->GetAbsOrigin(), Vector( 0.f, 0.f, 1.f ), type, 96.f, flLife, team, true, pOwner );
						PaintSphere( entTr.m_pEnt->WorldSpaceCenter(), Vector( 0.f, 0.f, 1.f ), type, 96.f, flLife, team, true, pOwner );
					}
					if ( tr.fraction >= 1.f )
					{
						m_nBlobType.Set( i, 0 );
						m_flBlobCoatLife[i] = 0.f;
						m_hBlobOwner[i] = NULL;
						continue;
					}
				}
			}
		}

		if ( tr.startsolid )
		{
			// Inside a brush. Keep the glob moving; do not treat that as a splat,
			// and do not stick it to a player we started overlapping.
			m_vecBlobPos.Set( i, next );
			continue;
		}

		if ( tr.fraction < 1.f )
		{
			if ( TFPaint_TraceIsDecalSurface( tr, false, bCoatWater ) )
			{
				int team = ( packed >> 4 ) & 0x0F;
				int type = ( packed & 0x0F ) - 1;

				if ( type == NO_POWER )
					EraseSphere( tr.endpos, splatR );
				else
					PaintSphere( tr.endpos, tr.plane.normal, type, splatR, m_flBlobCoatLife[i], team, false, m_hBlobOwner[i].Get() );

				PlaySplatSound( tr.endpos );
			}

			// Sky, $nodecal, and anything that is not a brush or static prop
			// do not get a splat. Players were already stepped through above.
			m_nBlobType.Set( i, 0 );
			m_flBlobCoatLife[i] = 0.f;
			m_hBlobOwner[i] = NULL;
			continue;
		}

		m_vecBlobPos.Set( i, next );
	}

	ThinkCoats();
	ThinkWater();
	ThinkPropulsionSlip();
	ThinkPropulsionCoats();
	ThinkProps();
}

void CTFPaintMap::AddTimedCoat( const Vector &pos, const Vector &normal, int type, float radius, float lifetime, bool bNitric, CBaseEntity *pOwner )
{
	if ( !tf_paint_enabled.GetBool() )
		return;
	if ( radius < 16.f )
		radius = 16.f;

	Vector n = normal;
	if ( n.LengthSqr() < 0.01f )
		n.Init( 0.f, 0.f, 1.f );
	VectorNormalize( n );
	// The coat's decal is the brush or static prop, not whoever the jar hit.
	Vector stampPos, stampN;
	float reach = radius;
	if ( reach < 48.f )
		reach = 48.f;
	if ( reach > 160.f )
		reach = 160.f;
	if ( !TFPaint_ResolveDecalSurface( pos, n, reach, false, stampPos, stampN, type == FIFTH_POWER || type == SIXTH_POWER ) )
		return;

	bool bOnWater = false;
	if ( type == FIFTH_POWER || type == SIXTH_POWER )
	{
		Vector waterPos, waterN;
		if ( TFPaint_LiftOntoWater( stampPos, 512.f, waterPos, waterN ) )
		{
			stampPos = waterPos;
			stampN = waterN;
			bOnWater = true;
		}
		else
		{
			if ( stampN.z < 0.f )
				stampN = -stampN;
			bOnWater = TFPaint_IsWaterSurface( stampPos, stampN );
		}
	}

	EnsureCoatRoom();

	ChemCoat_t coat;
	coat.pos = stampPos;
	coat.normal = stampN;
	coat.radius = radius;
	coat.die = gpGlobals->curtime + lifetime;
	coat.life = lifetime;
	coat.nextBurn = 0.f;
	coat.type = type;
	coat.nFlames = 0;
	coat.nitric = bNitric;
	coat.grease = ( type == SIXTH_POWER );
	coat.ignited = false;
	coat.onWater = bOnWater;
	coat.owner = pOwner;
	coat.fx = NULL;
	m_ChemCoats.AddToTail( coat );
	int team = 0;
	if ( pOwner )
		team = pOwner->GetTeamNumber();
	PaintSphere( stampPos, stampN, type, radius, lifetime, team, false, pOwner );
}

void CTFPaintMap::EraseCoatsNear( const Vector &pos, float radius )
{
	const float r2 = radius * radius;
	for ( int i = m_ChemCoats.Count() - 1; i >= 0; --i )
	{
		if ( m_ChemCoats[i].pos.DistToSqr( pos ) <= r2 )
			RemoveCoat( i );
	}
	EraseSphere( pos, radius );
}

static bool TFPaint_PointSubmerged( const Vector &pos )
{
	return ( enginetrace->GetPointContents( pos ) & MASK_WATER ) != 0;
}

extern ConVar tf_paint_luxel;

static void TFPaint_CollectLuxels( const Vector &pos, const Vector &normal, float radius, CUtlVector< Vector > &out )
{
	out.RemoveAll();
	float luxel = tf_paint_luxel.GetFloat();
	if ( luxel < 8.f )
		luxel = 8.f;
	if ( luxel > 64.f )
		luxel = 64.f;

	Vector n = normal;
	if ( n.NormalizeInPlace() < 0.1f )
		n.Init( 0.f, 0.f, 1.f );

	Vector up( 0.f, 0.f, 1.f );
	if ( fabsf( n.z ) > 0.9f )
		up.Init( 0.f, 1.f, 0.f );
	Vector tangent = CrossProduct( up, n );
	VectorNormalize( tangent );
	Vector bitangent = CrossProduct( n, tangent );

	const float planeU = DotProduct( pos, tangent );
	const float planeV = DotProduct( pos, bitangent );
	const int iu = (int)floorf( planeU / luxel );
	const int iv = (int)floorf( planeV / luxel );
	int radCells = (int)ceilf( radius / luxel );
	if ( radCells < 1 )
		radCells = 1;

	int budget = 256 - s_nPaintFlames;
	if ( budget < 1 )
		return;
	if ( budget > 96 )
		budget = 96;

	int step = 1;
	const float area = 3.1416f * radius * radius;
	const float cellArea = luxel * luxel;
	if ( cellArea > 1.f && area / cellArea > (float)budget )
	{
		step = (int)ceilf( sqrtf( ( area / cellArea ) / (float)budget ) );
		if ( step < 1 )
			step = 1;
	}

	for ( int y = -radCells; y <= radCells; y += step )
	{
		for ( int x = -radCells; x <= radCells; x += step )
		{
			const float cx = ( iu + x ) + 0.5f;
			const float cy = ( iv + y ) + 0.5f;
			const float dx = cx * luxel - planeU;
			const float dy = cy * luxel - planeV;
			if ( dx * dx + dy * dy > radius * radius )
				continue;
			out.AddToTail( pos + tangent * dx + bitangent * dy + n * 6.f );
			if ( out.Count() >= budget )
				return;
		}
	}
}

static bool TFPaint_FlameHits( CBaseEntity *pEnt, CBaseEntity *pFlame )
{
	if ( !pEnt || !pFlame )
		return false;
	const Vector c = pFlame->GetAbsOrigin();
	const Vector p = pEnt->WorldSpaceCenter();
	if ( fabsf( p.x - c.x ) > 28.f || fabsf( p.y - c.y ) > 28.f )
		return false;
	if ( p.z < c.z - 24.f || p.z > c.z + 72.f )
		return false;
	return true;
}

void CTFPaintMap::EnsureCoatRoom( void )
{
	if ( m_ChemCoats.Count() >= 64 )
		RemoveCoat( 0 );
}

void CTFPaintMap::AddGreaseCoat( const Vector &pos, const Vector &normal, float radius, float lifetime, CBaseEntity *pOwner, bool bOnWater )
{
	for ( int i = 0; i < m_ChemCoats.Count(); ++i )
	{
		ChemCoat_t &old = m_ChemCoats[i];
		if ( !old.grease || old.onWater != bOnWater )
			continue;
		if ( old.pos.DistToSqr( pos ) > 48.f * 48.f )
			continue;
		if ( lifetime > 0.f )
		{
			const float die = gpGlobals->curtime + lifetime;
			if ( old.die <= 0.f || die > old.die )
				old.die = die;
			if ( lifetime > old.life )
				old.life = lifetime;
		}
		if ( radius > old.radius )
			old.radius = radius;
		return;
	}

	EnsureCoatRoom();
	ChemCoat_t coat;
	coat.pos = pos;
	coat.normal = normal;
	coat.radius = radius;
	coat.die = ( lifetime > 0.f ) ? gpGlobals->curtime + lifetime : 0.f;
	coat.life = ( lifetime > 0.f ) ? lifetime : 0.f;
	coat.nextBurn = 0.f;
	coat.type = SIXTH_POWER;
	coat.nFlames = 0;
	coat.nitric = false;
	coat.grease = true;
	coat.ignited = false;
	coat.onWater = bOnWater;
	coat.owner = pOwner;
	coat.fx = NULL;
	m_ChemCoats.AddToTail( coat );
}

void CTFPaintMap::ClearCoatFlames( ChemCoat_t &coat )
{
	for ( int i = 0; i < coat.nFlames; ++i )
	{
		if ( coat.flames[i].Get() )
			UTIL_Remove( coat.flames[i] );
		coat.flames[i] = NULL;
	}
	coat.nFlames = 0;
	if ( coat.fx.Get() )
	{
		UTIL_Remove( coat.fx );
		coat.fx = NULL;
	}
}

void CTFPaintMap::ClearDebuffCoat( CBaseEntity *pEnt )
{
	if ( !pEnt )
		return;
	const int idx = pEnt->entindex();
	if ( idx <= 0 )
		return;
	CTFPlayer *pPlayer = ToTFPlayer( pEnt );
	for ( int i = 0; i < TF_PAINT_ENTITY_COAT_MAX; ++i )
	{
		if ( m_nCoatEnt[i] != idx || m_flCoatDie[i] <= gpGlobals->curtime )
			continue;
		const int gel = m_nCoatType[i];
		if ( gel == SPEED_POWER && pPlayer && pPlayer->m_Shared.InPropulsionSpeed() )
			continue;
		if ( gel == BOUNCE_POWER && pPlayer && pPlayer->m_Shared.HasRepulseBuff() )
			continue;
		m_flCoatDie.Set( i, gpGlobals->curtime );
	}
}

void TFPaint_ClearDebuffCoat( CBaseEntity *pEnt )
{
	CTFPaintMap *pMap = CTFPaintMap::Get();
	if ( pMap )
		pMap->ClearDebuffCoat( pEnt );
}

// Puddles and coats sitting in water come off, same as a player washing off.
void CTFPaintMap::ThinkWater( void )
{
	int cur = m_nStampCursor;
	int start = ( cur > TF_PAINT_STAMP_MAX ) ? ( cur - TF_PAINT_STAMP_MAX ) : 0;
	for ( int s = start; s < cur; ++s )
	{
		const int slot = s % TF_PAINT_STAMP_MAX;
		if ( m_nStampType[slot] <= 0 )
			continue;
		if ( ( m_nStampType[slot] - 1 ) == NO_POWER )
			continue;
		if ( TFPaint_SurfaceExpired( m_flStampDie[slot] ) )
			continue;
		Vector n = m_vecStampNormal[slot];
		if ( n.NormalizeInPlace() < 0.1f )
			n.Init( 0.f, 0.f, 1.f );
		const int gel = m_nStampType[slot] - 1;
		// Grease and nitric are allowed to sit on the water plane.
		if ( ( gel == FIFTH_POWER || gel == SIXTH_POWER ) && TFPaint_IsWaterSurface( m_vecStampPos[slot], n ) )
			continue;
		const Vector sample = m_vecStampPos[slot] + n * 8.f;
		if ( !TFPaint_PointSubmerged( sample ) )
			continue;
		const Vector pos = m_vecStampPos[slot];
		const float rad = m_flStampRadius[slot];
		m_nStampType.Set( slot, 0 );
		m_flStampDie.Set( slot, gpGlobals->curtime );
		EraseSphere( pos, rad );
	}

	for ( int i = m_ChemCoats.Count() - 1; i >= 0; --i )
	{
		ChemCoat_t &coat = m_ChemCoats[i];
		if ( coat.onWater )
		{
			if ( !TFPaint_IsWaterSurface( coat.pos, coat.normal ) )
				RemoveCoat( i );
			continue;
		}
		Vector n = coat.normal;
		if ( n.NormalizeInPlace() < 0.1f )
			n.Init( 0.f, 0.f, 1.f );
		if ( TFPaint_PointSubmerged( coat.pos + n * 8.f ) )
			RemoveCoat( i );
	}

	for ( int i = 0; i < TF_PAINT_ENTITY_COAT_MAX; ++i )
	{
		if ( m_nCoatEnt[i] <= 0 || m_flCoatDie[i] <= gpGlobals->curtime )
			continue;
		CBaseEntity *pEnt = UTIL_EntityByIndex( m_nCoatEnt[i] );
		if ( !pEnt )
			continue;
		if ( !TFPaint_PointSubmerged( pEnt->WorldSpaceCenter() ) )
			continue;
		m_flCoatDie.Set( i, gpGlobals->curtime );
		CTFPlayer *pPlayer = ToTFPlayer( pEnt );
		if ( pPlayer )
		{
			pPlayer->m_Shared.WashChemicalBuffs();
			pPlayer->m_Shared.WashChemicalDebuffs();
		}
	}

	for ( int o = 0; o < IBaseObjectAutoList::AutoList().Count(); ++o )
	{
		CBaseObject *pObj = static_cast< CBaseObject * >( IBaseObjectAutoList::AutoList()[o] );
		if ( !pObj || pObj->IsCarried() )
			continue;
		if ( TFPaint_PointSubmerged( pObj->WorldSpaceCenter() ) || TFPaint_PointSubmerged( pObj->GetAbsOrigin() + Vector( 0.f, 0.f, 8.f ) ) )
			pObj->ClearLubricant();
	}
}

void CTFPaintMap::RemoveCoat( int index )
{
	if ( index < 0 || index >= m_ChemCoats.Count() )
		return;
	ClearCoatFlames( m_ChemCoats[index] );
	EraseSphere( m_ChemCoats[index].pos, m_ChemCoats[index].radius );
	m_ChemCoats.Remove( index );
}

void CTFPaintMap::PullStampDieToCoat( int index )
{
	if ( index < 0 || index >= m_ChemCoats.Count() )
		return;
	const ChemCoat_t &coat = m_ChemCoats[index];
	const int want = coat.type + 1;
	int cur = m_nStampCursor;
	int start = ( cur > TF_PAINT_STAMP_MAX ) ? ( cur - TF_PAINT_STAMP_MAX ) : 0;
	bool bChanged = false;
	for ( int s = start; s < cur; ++s )
	{
		const int slot = s % TF_PAINT_STAMP_MAX;
		if ( m_nStampType[slot] != want )
			continue;
		if ( m_vecStampPos[slot].DistToSqr( coat.pos ) > 48.f * 48.f )
			continue;
		if ( m_flStampDie[slot] > coat.die )
		{
			m_flStampDie.Set( slot, coat.die );
			bChanged = true;
		}
	}
	if ( bChanged )
		ReplayStamps();
}

void Chemist_IgniteEnemyPoison( const Vector &pos, float radius, int iTeam );

void CTFPaintMap::IgniteEnemyStamps( const Vector &pos, float radius, int iTeam )
{
	if ( iTeam <= 0 )
		return;

	int cur = m_nStampCursor;
	int start = ( cur > TF_PAINT_STAMP_MAX ) ? ( cur - TF_PAINT_STAMP_MAX ) : 0;
	for ( int s = start; s < cur; ++s )
	{
		const int slot = s % TF_PAINT_STAMP_MAX;
		const int power = m_nStampType[slot] - 1;
		// Erase stamps and empty slots are not a chemical.
		if ( power < BOUNCE_POWER || power > NINTH_POWER || power == NO_POWER )
			continue;
		if ( m_nStampTeam[slot] == iTeam || m_nStampTeam[slot] <= 0 )
			continue;
		float die = m_flStampDie[slot];
		if ( TFPaint_SurfaceExpired( die ) )
			continue;
		const float stampRadius = m_flStampRadius[slot];
		const float reach = radius + stampRadius;
		if ( m_vecStampPos[slot].DistToSqr( pos ) > reach * reach )
			continue;

		// A coat of this puddle is already in the list (and already lit, or about to be).
		bool bHave = false;
		for ( int c = 0; c < m_ChemCoats.Count(); ++c )
		{
			if ( m_ChemCoats[c].type != power )
				continue;
			if ( m_ChemCoats[c].pos.DistToSqr( m_vecStampPos[slot] ) < 48.f * 48.f )
			{
				bHave = true;
				break;
			}
		}
		if ( bHave )
			continue;

		// Dropping the oldest coat would shift indices the caller is still using.
		if ( m_ChemCoats.Count() >= 64 )
			continue;

		ChemCoat_t coat;
		coat.pos = m_vecStampPos[slot];
		coat.normal = m_vecStampNormal[slot];
		if ( coat.normal.LengthSqr() < 0.01f )
			coat.normal.Init( 0.f, 0.f, 1.f );
		coat.radius = stampRadius;
		coat.die = die;
		coat.life = m_flStampLife[slot];
		coat.nextBurn = 0.f;
		coat.type = power;
		coat.nFlames = 0;
		coat.nitric = ( power == FIFTH_POWER );
		coat.grease = ( power == SIXTH_POWER );
		coat.ignited = false;
		coat.onWater = false;
		coat.owner = m_hStampOwner[slot].Get();
		coat.fx = NULL;
		m_ChemCoats.AddToTail( coat );
		IgniteCoat( m_ChemCoats.Count() - 1, true );
	}
}

void CTFPaintMap::SpreadIgniteFromNitric( const Vector &pos, float radius, int iTeam )
{
	if ( iTeam <= 0 )
		return;

	CUtlVector< int > ignite;
	for ( int i = 0; i < m_ChemCoats.Count(); ++i )
	{
		ChemCoat_t &other = m_ChemCoats[i];
		if ( other.ignited )
			continue;
		CBaseEntity *pOther = other.owner.Get();
		const int otherTeam = pOther ? pOther->GetTeamNumber() : 0;
		if ( otherTeam == iTeam || otherTeam <= 0 )
			continue;
		const float reach = radius + other.radius;
		if ( pos.DistToSqr( other.pos ) > reach * reach )
			continue;
		ignite.AddToTail( i );
	}
	for ( int n = 0; n < ignite.Count(); ++n )
		IgniteCoat( ignite[n], true );

	IgniteEnemyStamps( pos, radius, iTeam );
	Chemist_IgniteEnemyPoison( pos, radius, iTeam );
}

void CTFPaintMap::IgniteCoat( int index, bool bCutDuration )
{
	if ( index < 0 || index >= m_ChemCoats.Count() )
		return;
	if ( m_ChemCoats[index].ignited )
		return;
	// A direct light only catches nitric and grease. Enemy chemicals lit by
	// that nitric are the ones whose remaining time is cut in half.
	if ( !bCutDuration && !m_ChemCoats[index].nitric && !m_ChemCoats[index].grease )
		return;

	m_ChemCoats[index].ignited = true;
	if ( bCutDuration && m_ChemCoats[index].die > gpGlobals->curtime )
	{
		const float flRemain = m_ChemCoats[index].die - gpGlobals->curtime;
		m_ChemCoats[index].die = gpGlobals->curtime + flRemain * 0.5f;
		PullStampDieToCoat( index );
	}
	else if ( !bCutDuration && m_ChemCoats[index].die > 0.f && m_ChemCoats[index].die < gpGlobals->curtime + 1.f )
	{
		// Nitric keeps the rest of its timer. A hit in the last moment still burns.
		m_ChemCoats[index].die = gpGlobals->curtime + 1.f;
	}

	const Vector pos = m_ChemCoats[index].pos;
	const Vector normal = m_ChemCoats[index].normal;
	const float radius = m_ChemCoats[index].radius;
	const float die = m_ChemCoats[index].die;
	const bool bNitric = m_ChemCoats[index].nitric;
	CBaseEntity *pOwner = m_ChemCoats[index].owner.Get();
	const int team = pOwner ? pOwner->GetTeamNumber() : 0;

	Vector n = normal;
	if ( n.NormalizeInPlace() < 0.1f )
		n.Init( 0.f, 0.f, 1.f );
	const Vector vecFire = pos + n * 8.f;
	DispatchParticleEffect( "pyro_blast", vecFire, vec3_angle );

	CUtlVector< Vector > cells;
	TFPaint_CollectLuxels( pos, n, radius, cells );
	QAngle ang;
	VectorAngles( n, ang );
	m_ChemCoats[index].nFlames = 0;
	for ( int i = 0; i < cells.Count() && m_ChemCoats[index].nFlames < 96; ++i )
	{
		if ( s_nPaintFlames >= 256 )
			break;
		CPaintLuxelFlame *pFlame = static_cast< CPaintLuxelFlame * >( CBaseEntity::Create( "tf_paint_flame", cells[i], ang, this ) );
		if ( !pFlame )
			continue;
		pFlame->SetFlameDie( die );
		m_ChemCoats[index].flames[m_ChemCoats[index].nFlames] = pFlame;
		m_ChemCoats[index].nFlames++;
	}

	CPASAttenuationFilter sndFilter( vecFire, SNDLVL_NORM );
	EmitSound_t ep;
	ep.m_pSoundName = "Weapon_FlameThrower.AirBurstAttack";
	ep.m_flVolume = 0.8f;
	ep.m_SoundLevel = SNDLVL_NORM;
	ep.m_pOrigin = &vecFire;
	EmitSound( sndFilter, entindex(), ep );

	if ( bNitric )
		SpreadIgniteFromNitric( pos, radius, team );
}

void CTFPaintMap::BurnCoat( ChemCoat_t &coat )
{
	if ( gpGlobals->curtime < coat.nextBurn )
		return;
	// One flamethrower tick, shared by every luxel of this puddle.
	coat.nextBurn = gpGlobals->curtime + 0.075f;

	CBaseEntity *pAttacker = coat.owner.Get();
	if ( !pAttacker )
		pAttacker = this;
	const int team = pAttacker->GetTeamNumber();
	const float r2 = coat.radius * coat.radius;

	for ( int p = 1; p <= gpGlobals->maxClients; ++p )
	{
		CTFPlayer *pPlayer = ToTFPlayer( UTIL_PlayerByIndex( p ) );
		if ( !pPlayer || !pPlayer->IsAlive() )
			continue;
		if ( pPlayer->GetTeamNumber() == team )
		{
			// The chemist is hurt by their own burning nitric. Allies are not.
			CTFPlayer *pOwner = ToTFPlayer( pAttacker );
			if ( !coat.nitric || pPlayer != pOwner )
				continue;
		}
		if ( pPlayer->m_Shared.IsInvulnerable() )
			continue;

		bool bHit = false;
		if ( coat.nFlames <= 0 )
		{
			bHit = pPlayer->GetAbsOrigin().DistToSqr( coat.pos ) <= r2
				|| pPlayer->WorldSpaceCenter().DistToSqr( coat.pos ) <= r2;
		}
		else
		{
			for ( int f = 0; f < coat.nFlames; ++f )
			{
				if ( TFPaint_FlameHits( pPlayer, coat.flames[f].Get() ) )
				{
					bHit = true;
					break;
				}
			}
		}
		if ( !bHit )
			continue;

		CTakeDamageInfo info( this, pAttacker, 13.f, DMG_BURN | DMG_PREVENT_PHYSICS_FORCE );
		info.SetDamageCustom( TF_DMG_CUSTOM_BURNING );
		pPlayer->TakeDamage( info );
		if ( !pPlayer->IsAlive() )
			continue;
		CTFPlayer *pOwner = ToTFPlayer( pAttacker );
		pPlayer->m_Shared.Burn( pOwner, NULL, 0.4f );
		if ( coat.nitric && pOwner )
			pPlayer->m_Shared.NoteNitricBurnAssist( pOwner );
	}

	for ( int o = 0; o < IBaseObjectAutoList::AutoList().Count(); ++o )
	{
		CBaseObject *pObj = static_cast< CBaseObject * >( IBaseObjectAutoList::AutoList()[o] );
		if ( !pObj || !pObj->IsAlive() || pObj->IsPlacing() || pObj->IsCarried() )
			continue;
		if ( pObj->m_takedamage == DAMAGE_NO )
			continue;
		if ( pObj->GetTeamNumber() == team )
			continue;

		bool bHit = false;
		if ( coat.nFlames <= 0 )
		{
			bHit = pObj->GetAbsOrigin().DistToSqr( coat.pos ) <= r2
				|| pObj->WorldSpaceCenter().DistToSqr( coat.pos ) <= r2;
		}
		else
		{
			for ( int f = 0; f < coat.nFlames; ++f )
			{
				if ( TFPaint_FlameHits( pObj, coat.flames[f].Get() ) )
				{
					bHit = true;
					break;
				}
			}
		}
		if ( !bHit )
			continue;

		CTakeDamageInfo info( this, pAttacker, 13.f, DMG_BURN | DMG_PREVENT_PHYSICS_FORCE );
		info.SetDamageCustom( TF_DMG_CUSTOM_BURNING );
		pObj->TakeDamage( info );
	}
}

void CTFPaintMap::IgniteNitricSegment( const Vector &start, const Vector &end )
{
	const Vector seg = end - start;
	const float segLenSqr = seg.LengthSqr();
	for ( int i = 0; i < m_ChemCoats.Count(); ++i )
	{
		ChemCoat_t &coat = m_ChemCoats[i];
		if ( ( !coat.nitric && !coat.grease ) || coat.ignited )
			continue;

		float t = 0.f;
		if ( segLenSqr > 1.f )
		{
			t = DotProduct( coat.pos - start, seg ) / segLenSqr;
			if ( t < 0.f )
				t = 0.f;
			if ( t > 1.f )
				t = 1.f;
		}
		const Vector closest = start + seg * t;
		if ( closest.DistToSqr( coat.pos ) > ( coat.radius + 32.f ) * ( coat.radius + 32.f ) )
			continue;

		IgniteCoat( i, false );
	}
}

void CTFPaintMap::IgniteNitricAt( const Vector &pos, float extra )
{
	if ( extra < 0.f )
		extra = 0.f;
	for ( int i = 0; i < m_ChemCoats.Count(); ++i )
	{
		ChemCoat_t &coat = m_ChemCoats[i];
		if ( ( !coat.nitric && !coat.grease ) || coat.ignited )
			continue;
		const float lim = coat.radius + extra;
		if ( coat.pos.DistToSqr( pos ) > lim * lim )
			continue;
		IgniteCoat( i, false );
	}
}

void CTFPaintMap::ThinkCoats( void )
{
	if ( m_ChemCoats.Count() <= 0 )
		return;

	for ( int i = m_ChemCoats.Count() - 1; i >= 0; --i )
	{
		ChemCoat_t &coat = m_ChemCoats[i];
		if ( coat.die > 0.f && gpGlobals->curtime >= coat.die )
		{
			RemoveCoat( i );
			continue;
		}

		// Nitric and grease light when a burning player walks through them.
		// Other chemicals only burn after a lit nitric puddle has caught them.
		if ( !coat.ignited && ( coat.nitric || coat.grease ) )
		{
			const float r2 = coat.radius * coat.radius;
			bool bIgnite = false;
			for ( int p = 1; p <= gpGlobals->maxClients && !bIgnite; ++p )
			{
				CTFPlayer *pPlayer = ToTFPlayer( UTIL_PlayerByIndex( p ) );
				if ( !pPlayer || !pPlayer->IsAlive() )
					continue;
				if ( pPlayer->GetAbsOrigin().DistToSqr( coat.pos ) > r2 )
					continue;
				if ( pPlayer->m_Shared.InCond( TF_COND_BURNING ) )
					bIgnite = true;
			}
			if ( bIgnite )
				IgniteCoat( i, false );
		}

		if ( i < 0 || i >= m_ChemCoats.Count() || !m_ChemCoats[i].ignited )
			continue;

		BurnCoat( m_ChemCoats[i] );
	}
}

static float TFPaint_SpeedDamage( float flSpeed )
{
	// gDefaultPlayerImpactDamageTable linear steps. First entry is the minimum.
	static const float flMin2[6] = {
		150.f * 150.f, 250.f * 250.f, 450.f * 450.f,
		550.f * 550.f, 700.f * 700.f, 1000.f * 1000.f
	};
	static const float flDmg[6] = { 5.f, 10.f, 20.f, 50.f, 100.f, 500.f };
	const float s2 = flSpeed * flSpeed;
	if ( s2 < flMin2[0] )
		return 0.f;
	if ( s2 >= flMin2[5] )
		return flDmg[5];
	for ( int i = 0; i < 5; ++i )
	{
		if ( s2 < flMin2[i + 1] )
		{
			const float t = ( s2 - flMin2[i] ) / ( flMin2[i + 1] - flMin2[i] );
			return flDmg[i] + ( flDmg[i + 1] - flDmg[i] ) * t;
		}
	}
	return flDmg[5];
}

struct TFPaintSmashPair_t
{
	EHANDLE mover;
	EHANDLE victim;
	float next;
};
static CUtlVector< TFPaintSmashPair_t > s_SmashPairs;

static bool TFPaint_SmashCooling( CBaseEntity *pMover, CBaseEntity *pVictim )
{
	for ( int i = s_SmashPairs.Count() - 1; i >= 0; --i )
	{
		TFPaintSmashPair_t &rec = s_SmashPairs[i];
		if ( !rec.mover.Get() || gpGlobals->curtime >= rec.next )
		{
			s_SmashPairs.FastRemove( i );
			continue;
		}
		if ( rec.mover.Get() == pMover && rec.victim.Get() == pVictim )
			return true;
	}
	return false;
}

void TFPaint_SmashEnemies( CBaseEntity *pMover, const Vector &origin, const Vector &velocity, float radius, CBaseEntity *pAttacker )
{
	if ( !pMover || radius <= 0.f )
		return;
	if ( !pAttacker )
		pAttacker = pMover;

	const float dmg = TFPaint_SpeedDamage( velocity.Length() );
	if ( dmg < 1.f )
		return;

	const int team = pAttacker->GetTeamNumber();

	const float r2 = radius * radius;
	for ( int i = 1; i <= gpGlobals->maxClients; ++i )
	{
		CTFPlayer *pPlayer = ToTFPlayer( UTIL_PlayerByIndex( i ) );
		if ( !pPlayer || !pPlayer->IsAlive() || pPlayer == pMover )
			continue;
		if ( pPlayer->m_Shared.IsInvulnerable() )
			continue;
		if ( pPlayer->GetTeamNumber() == team )
			continue;
		if ( pPlayer->WorldSpaceCenter().DistToSqr( origin ) > r2 && pPlayer->GetAbsOrigin().DistToSqr( origin ) > r2 )
			continue;
		if ( TFPaint_SmashCooling( pMover, pPlayer ) )
			continue;

		CTakeDamageInfo info( pMover, pAttacker, dmg, DMG_CRUSH );
		pPlayer->TakeDamage( info );

		TFPaintSmashPair_t rec;
		rec.mover = pMover;
		rec.victim = pPlayer;
		rec.next = gpGlobals->curtime + 0.35f;
		s_SmashPairs.AddToTail( rec );
	}

	for ( int o = 0; o < IBaseObjectAutoList::AutoList().Count(); ++o )
	{
		CBaseObject *pObj = static_cast< CBaseObject * >( IBaseObjectAutoList::AutoList()[o] );
		if ( !pObj || pObj == pMover || !pObj->IsAlive() || pObj->IsPlacing() || pObj->IsCarried() )
			continue;
		if ( pObj->m_takedamage == DAMAGE_NO )
			continue;
		if ( pObj->GetTeamNumber() == team )
			continue;
		if ( pObj->WorldSpaceCenter().DistToSqr( origin ) > r2 && pObj->GetAbsOrigin().DistToSqr( origin ) > r2 )
			continue;
		if ( TFPaint_SmashCooling( pMover, pObj ) )
			continue;

		CTakeDamageInfo info( pMover, pAttacker, dmg, DMG_CRUSH );
		pObj->TakeDamage( info );

		TFPaintSmashPair_t rec;
		rec.mover = pMover;
		rec.victim = pObj;
		rec.next = gpGlobals->curtime + 0.35f;
		s_SmashPairs.AddToTail( rec );
	}
}

void CTFPaintMap::NoteBouncedProp( CBaseEntity *pProp, CBaseEntity *pOwner )
{
	// Long enough for the hop to land. Refreshing this every scan was what
	// kept SetVelocity running and the scrape going.
	const float until = gpGlobals->curtime + 1.15f;
	const float next = gpGlobals->curtime + 0.12f;
	for ( int i = 0; i < m_BouncedProps.Count(); ++i )
	{
		if ( m_BouncedProps[i].prop.Get() == pProp )
		{
			m_BouncedProps[i].until = until;
			m_BouncedProps[i].next = next;
			if ( pOwner )
				m_BouncedProps[i].owner = pOwner;
			return;
		}
	}

	BouncedProp_t rec;
	rec.prop = pProp;
	rec.owner = pOwner;
	rec.until = until;
	rec.next = next;
	m_BouncedProps.AddToTail( rec );
}

CBaseEntity *CTFPaintMap::BounceCoatOwnerNear( const Vector &pos )
{
	CBaseEntity *pBest = NULL;
	float best = 1.0e12f;
	for ( int i = 0; i < m_ChemCoats.Count(); ++i )
	{
		const ChemCoat_t &coat = m_ChemCoats[i];
		if ( coat.type != BOUNCE_POWER )
			continue;
		const float lim = coat.radius + 64.f;
		const float d2 = coat.pos.DistToSqr( pos );
		if ( d2 > lim * lim || d2 >= best )
			continue;
		best = d2;
		pBest = coat.owner.Get();
	}
	return pBest;
}

void CTFPaintMap::ThinkProps( void )
{
	for ( int i = m_BouncedProps.Count() - 1; i >= 0; --i )
	{
		CBaseEntity *pProp = m_BouncedProps[i].prop.Get();
		if ( !pProp || gpGlobals->curtime >= m_BouncedProps[i].until )
		{
			m_BouncedProps.FastRemove( i );
			continue;
		}

		IPhysicsObject *pPhys = pProp->VPhysicsGetObject();
		if ( !pPhys )
			continue;

		Vector vel;
		AngularImpulse ang;
		pPhys->GetVelocity( &vel, &ang );
		CBaseEntity *pAttacker = m_BouncedProps[i].owner.Get();
		if ( !pAttacker )
			pAttacker = pProp;

		const Vector size = pProp->WorldAlignMaxs() - pProp->WorldAlignMins();
		float rad = size.Length() * 0.35f;
		if ( rad < 48.f )
			rad = 48.f;
		if ( rad > 120.f )
			rad = 120.f;
		TFPaint_SmashEnemies( pProp, pProp->WorldSpaceCenter(), vel, rad, pAttacker );
	}

	if ( gpGlobals->curtime < m_flNextPropScan )
		return;
	m_flNextPropScan = gpGlobals->curtime + 0.05f;
	if ( !tf_paint_enabled.GetBool() )
		return;

	CBaseEntity *pEnt = NULL;
	while ( ( pEnt = gEntList.FindEntityByClassname( pEnt, "prop_physics*" ) ) != NULL )
	{
		if ( pEnt->GetMoveType() != MOVETYPE_VPHYSICS )
			continue;

		IPhysicsObject *pPhys = pEnt->VPhysicsGetObject();
		if ( !pPhys || !pPhys->IsMoveable() )
			continue;
		if ( pPhys->GetGameFlags() & FVPHYSICS_PLAYER_HELD )
			continue;

		Vector mins, maxs;
		pEnt->CollisionProp()->WorldSpaceAABB( &mins, &maxs );
		const Vector feet( ( mins.x + maxs.x ) * 0.5f, ( mins.y + maxs.y ) * 0.5f, mins.z + 1.f );

		TFPaintContact_t hit = TFPaint_Query( feet, 36.f );
		if ( !hit.painted || hit.type != BOUNCE_POWER )
			hit = TFPaint_Query( pEnt->WorldSpaceCenter(), 48.f );
		if ( !hit.painted || hit.type != BOUNCE_POWER )
			hit = TFPaint_Query( pEnt->GetAbsOrigin(), 36.f );

		Vector vel;
		pPhys->GetVelocity( &vel, NULL );

		if ( hit.painted && hit.type == BOUNCE_POWER )
		{
			Vector n = hit.normal;
			if ( n.NormalizeInPlace() < 0.1f )
				n.Init( 0.f, 0.f, 1.f );
			const Vector contact = ( hit.pos.LengthSqr() > 1.f ) ? hit.pos : feet;
			if ( LaunchPhysicsProp( pEnt, pPhys, contact, n, vel, true ) )
				continue;
		}

		// Gel on the prop itself. Pop it off the ground it is actually resting on.
		// A midair sample must not fire or the top of a hop becomes another shove.
		if ( TFPaint_IsRepulsionCoated( pEnt ) )
		{
			trace_t tr;
			UTIL_TraceLine( feet + Vector( 0.f, 0.f, 6.f ), feet - Vector( 0.f, 0.f, 28.f ), MASK_SOLID, pEnt, COLLISION_GROUP_NONE, &tr );
			if ( tr.startsolid || ( tr.fraction < 1.f && tr.plane.normal.z > 0.45f ) )
			{
				Vector n( 0.f, 0.f, 1.f );
				Vector support = feet;
				if ( !tr.startsolid && tr.plane.normal.z > 0.45f )
				{
					n = tr.plane.normal;
					support = tr.endpos;
				}
				if ( LaunchPhysicsProp( pEnt, pPhys, support, n, vel, true ) )
					continue;
			}
		}

		BounceOffCoatedBody( pEnt, pPhys );
	}
}

static CTFPaintMap *TFPaint_Ensure( void )
{
	if ( CTFPaintMap::Get() )
		return CTFPaintMap::Get();

	CBaseEntity *pEnt = CreateEntityByName( "tf_paint_map" );
	if ( !pEnt )
		return NULL;
	DispatchSpawn( pEnt );
	return CTFPaintMap::Get();
}

class CTFPaintSystem : public CAutoGameSystem
{
public:
	CTFPaintSystem() : CAutoGameSystem( "TFPaint" ) {}
	virtual void LevelInitPreEntity( void )
	{
		TFPaint_ResetStaticProps();
		// Not listed in scripts/decals_subrect.txt. Precache puts the material
		// on the engine decal table so studio decals can resolve it by name.
		engine->PrecacheDecal( s_PropPaintDecal, true );
	}
	virtual void LevelShutdownPostEntity( void )
	{
		TFPaint_ResetStaticProps();
	}
	virtual void LevelInitPostEntity( void ) { TFPaint_Ensure(); }
};
static CTFPaintSystem s_TFPaintSystem;

CBaseEntity *TFPaint_QueryStampOwner( const Vector &origin, int type )
{
	CTFPaintMap *pMap = CTFPaintMap::Get();
	if ( !pMap )
		return NULL;
	return pMap->StampOwnerNear( origin, type );
}

#endif // GAME_DLL

TFPaintContact_t TFPaint_Query( const Vector &origin, float extra )
{
	CTFPaintMap *pMap = CTFPaintMap::Get();
	if ( !pMap )
		return TFPaintContact_t();
	return pMap->Query( origin, extra );
}

int TFPaint_QueryStampTeam( const Vector &origin, int type )
{
	CTFPaintMap *pMap = CTFPaintMap::Get();
	if ( !pMap )
		return 0;
	return pMap->StampTeamNear( origin, type );
}

TFPaintStampInfo_t TFPaint_QueryStampInfo( const Vector &origin, int type, float extra )
{
	CTFPaintMap *pMap = CTFPaintMap::Get();
	if ( !pMap )
		return TFPaintStampInfo_t();
	return pMap->StampInfoNear( origin, type, extra );
}

void TFPaint_AddBlob( const Vector &pos, const Vector &vel, int type, CBaseEntity *pOwner, float flCoatLife )
{
#ifdef GAME_DLL
	CTFPaintMap *pMap = TFPaint_Ensure();
	if ( pMap )
		pMap->AddBlob( pos, vel, type, pOwner, flCoatLife );
#else
	(void)pos; (void)vel; (void)type; (void)pOwner; (void)flCoatLife;
#endif
}

void TFPaint_PaintSphere( const Vector &pos, const Vector &normal, int type, float radius, float flCoatLife, int iTeam, bool bForce, CBaseEntity *pOwner )
{
#ifdef GAME_DLL
	CTFPaintMap *pMap = TFPaint_Ensure();
	if ( pMap )
		pMap->PaintSphere( pos, normal, type, radius, flCoatLife, iTeam, bForce, pOwner );
#else
	(void)pos; (void)normal; (void)type; (void)radius; (void)flCoatLife; (void)iTeam; (void)bForce; (void)pOwner;
#endif
}

void TFPaint_EraseSphere( const Vector &pos, float radius )
{
#ifdef GAME_DLL
	CTFPaintMap *pMap = TFPaint_Ensure();
	if ( pMap )
		pMap->EraseSphere( pos, radius );
#else
	(void)pos; (void)radius;
#endif
}

void TFPaint_AddTimedCoat( const Vector &pos, const Vector &normal, int type, float radius, float lifetime, bool bNitric, CBaseEntity *pOwner )
{
#ifdef GAME_DLL
	CTFPaintMap *pMap = TFPaint_Ensure();
	if ( pMap )
		pMap->AddTimedCoat( pos, normal, type, radius, lifetime, bNitric, pOwner );
#else
	(void)pos; (void)normal; (void)type; (void)radius; (void)lifetime; (void)bNitric; (void)pOwner;
#endif
}

void TFPaint_EraseCoatsNear( const Vector &pos, float radius )
{
#ifdef GAME_DLL
	CTFPaintMap *pMap = TFPaint_Ensure();
	if ( pMap )
		pMap->EraseCoatsNear( pos, radius );
#else
	(void)pos; (void)radius;
#endif
}

void TFPaint_IgniteNitricSegment( const Vector &start, const Vector &end )
{
#ifdef GAME_DLL
	CTFPaintMap *pMap = CTFPaintMap::Get();
	if ( pMap )
		pMap->IgniteNitricSegment( start, end );
#else
	(void)start; (void)end;
#endif
}

void TFPaint_IgniteNitricAt( const Vector &pos, float extra )
{
#ifdef GAME_DLL
	CTFPaintMap *pMap = CTFPaintMap::Get();
	if ( pMap )
		pMap->IgniteNitricAt( pos, extra );
#else
	(void)pos; (void)extra;
#endif
}

#ifndef CLIENT_DLL
static CUtlVector< EHANDLE > s_KillIconReflect;
#endif

void TFPaint_NoteKillIconReflect( CBaseEntity *pEnt )
{
#ifndef CLIENT_DLL
	if ( !pEnt )
		return;
	for ( int i = s_KillIconReflect.Count() - 1; i >= 0; --i )
	{
		CBaseEntity *pNoted = s_KillIconReflect[i].Get();
		if ( !pNoted )
		{
			s_KillIconReflect.FastRemove( i );
			continue;
		}
		if ( pNoted == pEnt )
			return;
	}
	s_KillIconReflect.AddToTail( pEnt );
#else
	(void)pEnt;
#endif
}

bool TFPaint_KillIconWasReflected( const CBaseEntity *pEnt )
{
#ifndef CLIENT_DLL
	if ( !pEnt )
		return false;
	for ( int i = 0; i < s_KillIconReflect.Count(); ++i )
	{
		if ( s_KillIconReflect[i].Get() == pEnt )
			return true;
	}
	return false;
#else
	(void)pEnt;
	return false;
#endif
}

bool TFPaint_ReflectProjectile( CBaseEntity *pEnt, const Vector &hitPos, const Vector &nOutward, bool bForce )
{
	if ( !pEnt || !tf_paint_enabled.GetBool() )
		return false;

	TFPaintContact_t hit;
	if ( !bForce )
	{
		hit = TFPaint_Query( hitPos, 16.f );
		if ( hit.type != BOUNCE_POWER )
			return false;
	}

	Vector n = nOutward;
	if ( n.LengthSqr() < 0.01f )
		n = bForce ? Vector( 0.f, 0.f, 1.f ) : hit.normal;
	if ( n.NormalizeInPlace() < 0.1f )
		return false;

	Vector vel = pEnt->GetAbsVelocity();
	IPhysicsObject *pPhys = pEnt->VPhysicsGetObject();
	AngularImpulse ang( 0, 0, 0 );
	if ( pPhys && vel.LengthSqr() < 100.f )
		pPhys->GetVelocity( &vel, &ang );

	const float into = DotProduct( vel, n );
	// Already leaving the surface. A second check after a bounce must not reverse it again.
	if ( into >= -1.f )
		return false;

	const float flSpeed = vel.Length();
	Vector out = vel - 2.f * into * n;
	const float flOut = out.Length();
	if ( flSpeed > 1.f )
	{
		if ( flOut > 1.f )
			out *= flSpeed / flOut;
		else
			out = n * flSpeed;
	}

	pEnt->SetGroundEntity( NULL );
	pEnt->SetAbsOrigin( hitPos + n * 8.f );
	pEnt->SetAbsVelocity( out );
	if ( pPhys )
	{
		AngularImpulse zero( 0, 0, 0 );
		pPhys->SetVelocity( &out, &zero );
		pPhys->Wake();
	}

#ifndef CLIENT_DLL
	// Any gel bounce of a brick, including a floor puddle. Airblast already sets GetDeflected().
	const char *pszClass = pEnt->GetClassname();
	if ( pszClass && FStrEq( pszClass, "tf_projectile_throwable_brick" ) )
		TFPaint_NoteKillIconReflect( pEnt );
#endif
	return true;
}

bool TFPaint_IsRepulsionCoated( CBaseEntity *pEnt )
{
	if ( !pEnt || !tf_paint_enabled.GetBool() )
		return false;

	CTFPlayer *pPlayer = ToTFPlayer( pEnt );
	if ( pPlayer )
		return pPlayer->m_Shared.InRepulseGel();

	CTFPaintMap *pMap = CTFPaintMap::Get();
	if ( !pMap )
		return false;
	const int idx = pEnt->entindex();
	if ( idx <= 0 )
		return false;
	for ( int i = 0; i < TF_PAINT_ENTITY_COAT_MAX; ++i )
	{
		if ( pMap->CoatEntIndex( i ) == idx && pMap->CoatDie( i ) > gpGlobals->curtime && pMap->CoatType( i ) == BOUNCE_POWER )
			return true;
	}
	return false;
}

bool TFPaint_QueryGelCoat( CBaseEntity *pEnt, int &type, int &team )
{
	type = NO_POWER;
	team = 0;
	if ( !pEnt || !tf_paint_enabled.GetBool() )
		return false;

	CTFPaintMap *pMap = CTFPaintMap::Get();
	if ( !pMap )
		return false;

	CBaseEntity *pCur = pEnt;
	for ( int hop = 0; pCur && hop < 8; ++hop )
	{
		const int idx = pCur->entindex();
		if ( idx > 0 )
		{
			for ( int i = 0; i < TF_PAINT_ENTITY_COAT_MAX; ++i )
			{
				if ( pMap->CoatEntIndex( i ) != idx || pMap->CoatDie( i ) <= gpGlobals->curtime )
					continue;
				const int gel = pMap->CoatType( i );
				if ( gel != SPEED_POWER && gel != BOUNCE_POWER )
					continue;
				type = gel;
				team = pMap->CoatTeam( i );
				return true;
			}
		}

		CBaseEntity *pNext = pCur->GetOwnerEntity();
		if ( !pNext || pNext == pCur )
			pNext = pCur->GetMoveParent();
		if ( !pNext || pNext == pCur )
			break;
		pCur = pNext;
	}
	return false;
}

bool TFPaint_WearsEnemyRepulsion( CBaseEntity *pEnt )
{
	CTFPlayer *pPlayer = ToTFPlayer( pEnt );
	if ( !pPlayer || !tf_paint_enabled.GetBool() )
		return false;
	if ( !pPlayer->m_Shared.InRepulseGel() || pPlayer->m_Shared.HasRepulseBuff() )
		return false;
	int type = NO_POWER;
	int team = 0;
	if ( !TFPaint_QueryGelCoat( pPlayer, type, team ) || type != BOUNCE_POWER )
		return false;
	return team > 0 && team != pPlayer->GetTeamNumber();
}

Vector TFPaint_GelObjectBounceVelocity( const Vector &preVelocity, const Vector &surfaceNormal )
{
	// PropPaintPowerUser::ActivateBouncePower. sv_wall_bounce_trade 0.73,
	// bounce_paint_wall_jump_upward_speed 275, bounce_paint_min_speed from
	// tf_paint_bounce_min. Straight-up hops get a little sideways speed.
	const float flTrade = 0.73f;
	const float flWallUp = 275.f;
	const float flMin = tf_paint_bounce_min.GetFloat();
	const Vector vUp( 0.f, 0.f, 1.f );

	Vector n = surfaceNormal;
	if ( n.NormalizeInPlace() < 0.1f )
		n = vUp;

	Vector velocity = preVelocity;
	velocity -= n * DotProduct( velocity, n );
	velocity -= vUp * DotProduct( velocity, vUp );

	const float flNormDot = DotProduct( vUp, n );
	float flBounceScale = 0.f;
	Vector vBounceVel( 0.f, 0.f, 0.f );
	if ( flNormDot > -0.1f )
	{
		flBounceScale = 1.f - flNormDot;
		vBounceVel += vUp * flWallUp * flBounceScale;
	}
	else
	{
		Vector vOut = n - vUp * flNormDot;
		if ( vOut.NormalizeInPlace() > 0.1f )
		{
			flBounceScale = DotProduct( vOut, n );
			vBounceVel += vOut * flWallUp * flBounceScale;
		}
	}

	const float fWallBounceScale = flTrade + ( ( 1.f - flBounceScale ) * ( 1.f - flTrade ) );
	vBounceVel += n * flMin * fWallBounceScale;
	if ( vBounceVel.x == 0.f && vBounceVel.y == 0.f )
		vBounceVel += Vector( RandomFloat( -80.f, 80.f ), RandomFloat( -80.f, 80.f ), 0.f );

	Vector bounceDir = vBounceVel;
	if ( bounceDir.NormalizeInPlace() > 0.01f )
		velocity -= bounceDir * DotProduct( velocity, bounceDir );
	velocity += vBounceVel;
	return velocity;
}

#ifndef CLIENT_DLL
// Airblast's team change, without IncrementDeflected, so there is no mini-crit.
static void TFPaint_ClaimNoCrit( CBaseEntity *pProj, CTFPlayer *pNew )
{
	if ( !pProj || !pNew )
		return;

	pProj->ChangeTeam( pNew->GetTeamNumber() );
	pProj->SetOwnerEntity( pNew );

	CBaseGrenade *pGren = dynamic_cast< CBaseGrenade * >( pProj );
	if ( pGren )
		pGren->SetThrower( pNew );

	CBaseProjectile *pBase = dynamic_cast< CBaseProjectile * >( pProj );
	if ( pBase )
		pBase->SetLauncher( pNew->GetActiveWeapon() );

	CTFWeaponBaseGrenadeProj *pPipe = dynamic_cast< CTFWeaponBaseGrenadeProj * >( pProj );
	if ( pPipe )
		pPipe->SetLauncher( pNew->GetActiveWeapon() );

	CTFBaseRocket *pRocket = dynamic_cast< CTFBaseRocket * >( pProj );
	if ( pRocket )
	{
		pRocket->SetLauncher( pNew->GetActiveWeapon() );
		pRocket->OnRepulseClaim( pNew );
	}

	CTFBaseProjectile *pBaseProj = dynamic_cast< CTFBaseProjectile * >( pProj );
	if ( pBaseProj )
		pBaseProj->SetScorer( pNew );

	pProj->EmitSound( "Weapon_FlameThrower.AirBurstAttack" );
}
#endif

bool TFPaint_ReflectOffCoated( CBaseEntity *pProj, CBaseEntity *pHit, const Vector &hitPos )
{
	if ( !pProj || !pHit || !TFPaint_IsRepulsionCoated( pHit ) )
		return false;

	Vector n = hitPos - pHit->WorldSpaceCenter();
	if ( n.LengthSqr() < 1.f )
		n = pProj->GetAbsOrigin() - pHit->WorldSpaceCenter();
	if ( !TFPaint_ReflectProjectile( pProj, hitPos, n, true ) )
		return false;

#ifndef CLIENT_DLL
	// Enemy shots off a friendly Brick change teams like an airblast, but
	// GetDeflected() stays 0 so the hit is not a mini-crit. Any projectile
	// that leaves a coated Brick still uses the airblast kill icon.
	CTFPlayer *pBrick = ToTFPlayer( pHit );
	if ( pBrick && pBrick->IsPlayerClass( TF_CLASS_BRICK ) )
		TFPaint_NoteKillIconReflect( pProj );
	if ( pBrick && pBrick->m_Shared.HasRepulseBuff() && pProj->GetTeamNumber() != pBrick->GetTeamNumber() )
		TFPaint_ClaimNoCrit( pProj, pBrick );
#endif
	return true;
}

#ifndef CLIENT_DLL

static float RepulsionCoatSeconds( CBaseEntity *pEnt, int painterTeam )
{
	if ( !pEnt )
		return 0.f;

	CTFPlayer *pPlayer = ToTFPlayer( pEnt );
	if ( pPlayer )
	{
		if ( !pPlayer->IsAlive() )
			return 0.f;
		if ( pPlayer->GetTeamNumber() != painterTeam )
			return tf_paint_repulse_enemy_time.GetFloat();
		return tf_paint_repulse_ally_time.GetFloat();
	}

	if ( pEnt->IsBaseObject() )
	{
		if ( pEnt->GetTeamNumber() == painterTeam )
			return 0.f;
		return tf_paint_repulse_ally_time.GetFloat();
	}

	const char *pszClass = pEnt->GetClassname();
	if ( pszClass && !Q_strnicmp( pszClass, "prop_physics", 12 ) )
		return tf_paint_repulse_ally_time.GetFloat();
	return 0.f;
}

void CTFPaintMap::NoteEntityCoat( CBaseEntity *pEnt, float flUntil, int type, int team )
{
	if ( !pEnt )
		return;
	const int idx = pEnt->entindex();
	if ( idx <= 0 )
		return;

	const float span = flUntil - gpGlobals->curtime;
	int slot = -1;
	int oldSlot = 0;
	float oldest = 1.0e12f;
	for ( int i = 0; i < TF_PAINT_ENTITY_COAT_MAX; ++i )
	{
		const int cur = m_nCoatEnt[i];
		const float die = m_flCoatDie[i];
		if ( cur == idx )
		{
			const int oldType = m_nCoatType[i];
			const float oldDie = die;
			m_nCoatType.Set( i, type );
			m_nCoatTeam.Set( i, team );
			// A different gel replaces the timer. The same gel only refreshes if longer.
			if ( oldType != type || flUntil > oldDie )
				m_flCoatDie.Set( i, flUntil );
			if ( oldType != type || oldDie <= gpGlobals->curtime )
				m_flCoatDuration[i] = ( span > 0.f ) ? span : 0.f;
			else if ( span > m_flCoatDuration[i] )
				m_flCoatDuration[i] = span;
			return;
		}
		if ( cur <= 0 || die <= gpGlobals->curtime )
		{
			slot = i;
			break;
		}
		if ( die < oldest )
		{
			oldest = die;
			oldSlot = i;
		}
	}
	if ( slot < 0 )
		slot = oldSlot;
	m_nCoatEnt.Set( slot, idx );
	m_flCoatDie.Set( slot, flUntil );
	m_nCoatType.Set( slot, type );
	m_nCoatTeam.Set( slot, team );
	m_flCoatDuration[slot] = ( span > 0.f ) ? span : 0.f;
}

static void TFPaint_WakeProp( CBaseEntity *pEnt )
{
	CPhysicsProp *pProp = dynamic_cast< CPhysicsProp * >( pEnt );
	if ( pProp )
		pProp->WakePlayerCollision();
}

bool TFPaint_CoatWithRepulsion( CBaseEntity *pEnt, CBaseEntity *pPainter )
{
	if ( !pEnt )
		return false;
	int team = pPainter ? pPainter->GetTeamNumber() : 0;
	const float seconds = RepulsionCoatSeconds( pEnt, team );
	if ( seconds <= 0.f )
		return false;

	const float until = gpGlobals->curtime + seconds;
	CTFPlayer *pPlayer = ToTFPlayer( pEnt );
	if ( pPlayer )
	{
		const bool bBuff = pPlayer->IsPlayerClass( TF_CLASS_BRICK )
			&& pPlayer->GetTeamNumber() == team;
		pPlayer->m_Shared.AddRepulseGel( seconds, bBuff, pPainter );
	}

	CTFPaintMap *pMap = TFPaint_Ensure();
	if ( pMap )
		pMap->NoteEntityCoat( pEnt, until, BOUNCE_POWER, team );
	return true;
}

struct PropulsionSlip_t
{
	EHANDLE ent;
	EHANDLE owner;
	float until;
	float span;
	int material;
	bool applied;
};

static CUtlVector< PropulsionSlip_t > s_PropulsionSlip;

static float PropulsionCoatSeconds( CBaseEntity *pEnt, int painterTeam )
{
	if ( !pEnt )
		return 0.f;

	CTFPlayer *pPlayer = ToTFPlayer( pEnt );
	if ( pPlayer )
	{
		if ( pPlayer->GetTeamNumber() == painterTeam )
			return TF_PROPULSION_PUDDLE_TIME * 0.5f;
		return tf_paint_repulse_enemy_time.GetFloat();
	}

	if ( pEnt->IsBaseObject() )
	{
		if ( pEnt->GetTeamNumber() == painterTeam )
			return 0.f;
		return tf_paint_repulse_ally_time.GetFloat();
	}

	const char *pszClass = pEnt->GetClassname();
	if ( pszClass && ( !Q_strnicmp( pszClass, "prop_physics", 12 ) || !Q_stricmp( pszClass, "tf_dropped_weapon" ) ) )
		return tf_paint_repulse_ally_time.GetFloat();
	return 0.f;
}

static void PropulsionRestoreSlip( PropulsionSlip_t &rec )
{
	CBaseEntity *pEnt = rec.ent.Get();
	if ( !pEnt || !rec.applied || rec.material < 0 )
		return;
	IPhysicsObject *pPhys = pEnt->VPhysicsGetObject();
	if ( pPhys )
		pPhys->SetMaterialIndex( rec.material );
}

static void ThinkPropulsionSlip( void )
{
	for ( int i = s_PropulsionSlip.Count() - 1; i >= 0; --i )
	{
		PropulsionSlip_t &rec = s_PropulsionSlip[i];
		CBaseEntity *pEnt = rec.ent.Get();
		if ( pEnt && ( enginetrace->GetPointContents( pEnt->WorldSpaceCenter() ) & MASK_WATER ) )
			rec.until = gpGlobals->curtime;
		if ( !pEnt || gpGlobals->curtime >= rec.until )
		{
			PropulsionRestoreSlip( rec );
			s_PropulsionSlip.FastRemove( i );
		}
	}
}

static bool RepairNode_Near( const Vector &a, const Vector &b, float flRadiusSqr )
{
	return a.DistToSqr( b ) <= flRadiusSqr;
}

void CTFPaintMap::ExtendTeamEffects( const Vector &origin, float flRadius, int iTeam, float flAdd )
{
	if ( flAdd <= 0.f || flRadius <= 0.f || iTeam <= 0 )
		return;

	const float flRadiusSqr = flRadius * flRadius;

	int cur = m_nStampCursor;
	int start = ( cur > TF_PAINT_STAMP_MAX ) ? ( cur - TF_PAINT_STAMP_MAX ) : 0;
	for ( int s = start; s < cur; ++s )
	{
		const int slot = s % TF_PAINT_STAMP_MAX;
		if ( m_nStampTeam[slot] != iTeam || m_nStampType[slot] <= 0 )
			continue;
		if ( ( m_nStampType[slot] - 1 ) == NO_POWER )
			continue;
		if ( !RepairNode_Near( m_vecStampPos[slot], origin, flRadiusSqr ) )
			continue;
		const float flDie = RepairNodeExtendDeadline( m_flStampDie[slot], m_flStampLife[slot], flAdd );
		if ( flDie != m_flStampDie[slot] )
			m_flStampDie.Set( slot, flDie );
	}

	for ( int i = 0; i < m_ChemCoats.Count(); ++i )
	{
		ChemCoat_t &coat = m_ChemCoats[i];
		CBaseEntity *pOwner = coat.owner.Get();
		if ( !pOwner || pOwner->GetTeamNumber() != iTeam )
			continue;
		if ( !RepairNode_Near( coat.pos, origin, flRadiusSqr ) )
			continue;
		coat.die = RepairNodeExtendDeadline( coat.die, coat.life, flAdd );
	}

	for ( int i = 0; i < TF_PAINT_ENTITY_COAT_MAX; ++i )
	{
		if ( m_nCoatEnt[i] <= 0 || m_nCoatTeam[i] != iTeam )
			continue;
		CBaseEntity *pEnt = UTIL_EntityByIndex( m_nCoatEnt[i] );
		if ( !pEnt )
			continue;
		if ( !RepairNode_Near( pEnt->GetAbsOrigin(), origin, flRadiusSqr ) && !RepairNode_Near( pEnt->WorldSpaceCenter(), origin, flRadiusSqr ) )
			continue;

		// A coat on an enemy is their debuff. Props have no team; the painter's does.
		CTFPlayer *pPlayer = ToTFPlayer( pEnt );
		if ( pPlayer )
		{
			if ( pPlayer->GetTeamNumber() != iTeam )
				continue;
		}
		else if ( pEnt->IsBaseObject() )
		{
			if ( pEnt->GetTeamNumber() != iTeam )
				continue;
		}
		else if ( !TFPaint_IsPhysicsProp( pEnt ) )
		{
			continue;
		}

		const float flDie = RepairNodeExtendDeadline( m_flCoatDie[i], m_flCoatDuration[i], flAdd );
		if ( flDie != m_flCoatDie[i] )
			m_flCoatDie.Set( i, flDie );
	}
}

void TFPaint_ExtendTeamEffects( const Vector &origin, float flRadius, int iTeam, float flAdd )
{
	CTFPaintMap *pMap = CTFPaintMap::Get();
	if ( pMap )
		pMap->ExtendTeamEffects( origin, flRadius, iTeam, flAdd );

	if ( flAdd <= 0.f || flRadius <= 0.f || iTeam <= 0 )
		return;

	const float flRadiusSqr = flRadius * flRadius;
	for ( int i = 0; i < s_PropulsionCoats.Count(); ++i )
	{
		PropulsionCoat_t &rec = s_PropulsionCoats[i];
		CBaseEntity *pEnt = rec.ent.Get();
		if ( !pEnt || rec.team != iTeam )
			continue;
		CTFPlayer *pPlayer = ToTFPlayer( pEnt );
		if ( pPlayer && pPlayer->GetTeamNumber() != iTeam )
			continue;
		if ( pEnt->IsBaseObject() && pEnt->GetTeamNumber() != iTeam )
			continue;
		if ( !pPlayer && !pEnt->IsBaseObject() && !TFPaint_IsPhysicsProp( pEnt ) )
			continue;
		if ( !RepairNode_Near( pEnt->WorldSpaceCenter(), origin, flRadiusSqr ) )
			continue;
		rec.until = RepairNodeExtendDeadline( rec.until, rec.span, flAdd );
	}

	for ( int i = 0; i < s_PropulsionSlip.Count(); ++i )
	{
		PropulsionSlip_t &rec = s_PropulsionSlip[i];
		CBaseEntity *pEnt = rec.ent.Get();
		CBaseEntity *pOwner = rec.owner.Get();
		if ( !pEnt || !pOwner || pOwner->GetTeamNumber() != iTeam )
			continue;
		if ( !TFPaint_IsPhysicsProp( pEnt ) )
			continue;
		if ( !RepairNode_Near( pEnt->WorldSpaceCenter(), origin, flRadiusSqr ) )
			continue;
		rec.until = RepairNodeExtendDeadline( rec.until, rec.span, flAdd );
	}
}

bool TFPaint_CoatWithPropulsion( CBaseEntity *pEnt, CBaseEntity *pPainter )
{
	if ( !pEnt )
		return false;
	const int team = pPainter ? pPainter->GetTeamNumber() : 0;
	const float seconds = PropulsionCoatSeconds( pEnt, team );
	if ( seconds <= 0.f )
		return false;

	const float until = gpGlobals->curtime + seconds;
	CTFPaintMap *pMap = TFPaint_Ensure();
	if ( pMap )
		pMap->NoteEntityCoat( pEnt, until, SPEED_POWER, team );

	CTFPlayer *pPlayer = ToTFPlayer( pEnt );
	if ( pPlayer )
	{
		if ( pPlayer->GetTeamNumber() == team )
		{
			pPlayer->m_Shared.AddPropulsionSpeed( seconds, pPainter );
			pPlayer->m_Shared.AddCond( TF_COND_SPEED_BOOST, seconds );
			NotePropulsionCoat( pPlayer, team, until, pPainter );
			return true;
		}
		pPlayer->m_Shared.AddIcePhysics( seconds, pPainter );
		NotePropulsionCoat( pPlayer, team, until, pPainter );
		return true;
	}

	IPhysicsObject *pPhys = pEnt->VPhysicsGetObject();
	int slot = -1;
	for ( int i = 0; i < s_PropulsionSlip.Count(); ++i )
	{
		if ( s_PropulsionSlip[i].ent.Get() == pEnt )
		{
			slot = i;
			break;
		}
	}
	const bool bShove = ( slot < 0 ) || ( gpGlobals->curtime >= s_PropulsionSlip[slot].until );
	if ( slot < 0 )
	{
		PropulsionSlip_t rec;
		rec.ent = pEnt;
		rec.owner = pPainter;
		rec.until = until;
		rec.span = seconds;
		rec.material = pPhys ? pPhys->GetMaterialIndex() : -1;
		rec.applied = false;
		slot = s_PropulsionSlip.AddToTail( rec );
	}
	else
	{
		if ( s_PropulsionSlip[slot].until <= gpGlobals->curtime )
			s_PropulsionSlip[slot].span = 0.f;
		if ( until > s_PropulsionSlip[slot].until )
			s_PropulsionSlip[slot].until = until;
		if ( seconds > s_PropulsionSlip[slot].span )
			s_PropulsionSlip[slot].span = seconds;
		s_PropulsionSlip[slot].owner = pPainter;
	}

	PropulsionSlip_t &rec = s_PropulsionSlip[slot];
	if ( pPhys && !rec.applied )
	{
		int ice = physprops ? physprops->GetSurfaceIndex( "ice" ) : -1;
		if ( ice > 0 )
			pPhys->SetMaterialIndex( ice );
		if ( pPhys->IsMoveable() )
			pPhys->Wake();
		rec.applied = true;
	}

	// One shove per coat. A refresh while it is still slippery does not shove again.
	if ( bShove && pPhys && pPhys->IsMoveable() && !( pPhys->GetGameFlags() & FVPHYSICS_PLAYER_HELD ) )
	{
		Vector dir( RandomFloat( -1.f, 1.f ), RandomFloat( -1.f, 1.f ), RandomFloat( 0.15f, 0.55f ) );
		if ( dir.LengthSqr() < 0.01f )
			dir.Init( 1.f, 0.f, 0.25f );
		VectorNormalize( dir );
		Vector vel;
		AngularImpulse ang;
		pPhys->GetVelocity( &vel, &ang );
		// Wake before the shove, so a player already in the box is skipped.
		TFPaint_WakeProp( pEnt );
		vel += dir * tf_paint_propulsion_force.GetFloat();
		ang.x += RandomFloat( -90.f, 90.f );
		ang.y += RandomFloat( -90.f, 90.f );
		ang.z += RandomFloat( -90.f, 90.f );
		pPhys->Wake();
		pPhys->SetVelocity( &vel, &ang );
	}

	// A building's physics object is not moveable, so the shove above never runs.
	// Portal speed gel is ice. The one slide is the same shove a coated sentry
	// already gets when it fires.
	if ( bShove && pEnt->IsBaseObject() )
	{
		CBaseObject *pObj = static_cast< CBaseObject * >( pEnt );
		Vector aim( RandomFloat( -1.f, 1.f ), RandomFloat( -1.f, 1.f ), 0.f );
		if ( aim.NormalizeInPlace() < 0.1f )
			aim.Init( 1.f, 0.f, 0.f );
		pObj->ApplyIceFireRecoil( aim );
	}
	return true;
}

// Ice for the time still left. No shove: the living player already took that.
static void PropulsionIceOnly( CBaseEntity *pEnt, CBaseEntity *pPainter, float until )
{
	if ( !pEnt || until <= gpGlobals->curtime )
		return;
	IPhysicsObject *pPhys = pEnt->VPhysicsGetObject();
	int slot = -1;
	for ( int i = 0; i < s_PropulsionSlip.Count(); ++i )
	{
		if ( s_PropulsionSlip[i].ent.Get() == pEnt )
		{
			slot = i;
			break;
		}
	}
	const float seconds = until - gpGlobals->curtime;
	if ( slot < 0 )
	{
		PropulsionSlip_t rec;
		rec.ent = pEnt;
		rec.owner = pPainter;
		rec.until = until;
		rec.span = seconds;
		rec.material = pPhys ? pPhys->GetMaterialIndex() : -1;
		rec.applied = false;
		slot = s_PropulsionSlip.AddToTail( rec );
	}
	else
	{
		if ( until > s_PropulsionSlip[slot].until )
			s_PropulsionSlip[slot].until = until;
		if ( seconds > s_PropulsionSlip[slot].span )
			s_PropulsionSlip[slot].span = seconds;
		s_PropulsionSlip[slot].owner = pPainter;
	}
	PropulsionSlip_t &rec = s_PropulsionSlip[slot];
	if ( pPhys && !rec.applied )
	{
		int ice = physprops ? physprops->GetSurfaceIndex( "ice" ) : -1;
		if ( ice > 0 )
			pPhys->SetMaterialIndex( ice );
		if ( pPhys->IsMoveable() )
			pPhys->Wake();
		rec.applied = true;
	}
}

bool TFPaint_ReadDeathGel( CBaseEntity *pEnt, int &type, int &team, float &until )
{
	type = NO_POWER;
	team = 0;
	until = 0.f;
	CTFPlayer *pPlayer = ToTFPlayer( pEnt );
	if ( !pPlayer )
		return false;

	const float now = gpGlobals->curtime;
	if ( pPlayer->m_Shared.GetRepulseGelUntil() > now )
	{
		int gel = NO_POWER;
		int gelTeam = 0;
		TFPaint_QueryGelCoat( pPlayer, gel, gelTeam );
		type = BOUNCE_POWER;
		team = ( gelTeam > 0 ) ? gelTeam : pPlayer->GetTeamNumber();
		until = pPlayer->m_Shared.GetRepulseGelUntil();
		return true;
	}

	if ( pPlayer->m_Shared.GetPropulsionSpeedUntil() > now )
	{
		int gel = NO_POWER;
		int gelTeam = 0;
		TFPaint_QueryGelCoat( pPlayer, gel, gelTeam );
		type = SPEED_POWER;
		team = ( gelTeam > 0 ) ? gelTeam : pPlayer->GetTeamNumber();
		until = pPlayer->m_Shared.GetPropulsionSpeedUntil();
		return true;
	}

	// Enemy propulsion is ice. Grease is the same ice and is not this gel.
	if ( !pPlayer->m_Shared.InGreaseDebuff() && pPlayer->m_Shared.GetIceUntil() > now )
	{
		int gel = NO_POWER;
		int gelTeam = 0;
		TFPaint_QueryGelCoat( pPlayer, gel, gelTeam );
		type = SPEED_POWER;
		team = gelTeam;
		until = pPlayer->m_Shared.GetIceUntil();
		return true;
	}
	return false;
}

void TFPaint_ApplyDeathGel( CBaseEntity *pEnt, CBaseEntity *pPlayer )
{
	if ( !pEnt )
		return;
	int type = NO_POWER;
	int team = 0;
	float until = 0.f;
	if ( !TFPaint_ReadDeathGel( pPlayer, type, team, until ) )
		return;
	CTFPaintMap *pMap = TFPaint_Ensure();
	if ( pMap )
		pMap->NoteEntityCoat( pEnt, until, type, team );
	if ( type == SPEED_POWER )
		PropulsionIceOnly( pEnt, pPlayer, until );
}

bool TFPaint_InPropulsionIce( const CBaseEntity *pEnt )
{
	if ( !pEnt )
		return false;
	for ( int i = 0; i < s_PropulsionSlip.Count(); ++i )
	{
		if ( s_PropulsionSlip[i].ent.Get() == pEnt && gpGlobals->curtime < s_PropulsionSlip[i].until )
			return true;
	}
	return false;
}

bool CTFPaintMap::LaunchPhysicsProp( CBaseEntity *pEnt, IPhysicsObject *pPhys, const Vector &contact, const Vector &nOutward, const Vector &preVelocity, bool bNudge )
{
	if ( !pEnt || !pPhys || !tf_paint_enabled.GetBool() )
		return false;
	if ( !pPhys->IsMoveable() )
		return false;
	if ( pPhys->GetGameFlags() & FVPHYSICS_PLAYER_HELD )
		return false;

	Vector n = nOutward;
	if ( n.NormalizeInPlace() < 0.1f )
		n.Init( 0.f, 0.f, 1.f );

	Vector vel = preVelocity;
	if ( vel.LengthSqr() < 100.f * 100.f )
		pPhys->GetVelocity( &vel, NULL );

	const float into = DotProduct( vel, n );
	const bool bImpact = ( into < -40.f );
	const bool bResting = ( vel.LengthSqr() < 90.f * 90.f );
	// Sliding across the coat is not another bounce.
	if ( !bImpact && !bResting )
		return false;

	// Feet-to-surface distance. The atlas query reaches well above a splat, so a
	// hop's apex still "hits" the gel. A real contact is close to the plane.
	// Impacts may be anywhere on a tall prop; the diagonal covers that.
	Vector mins, maxs;
	pEnt->CollisionProp()->WorldSpaceAABB( &mins, &maxs );
	const Vector feet( ( mins.x + maxs.x ) * 0.5f, ( mins.y + maxs.y ) * 0.5f, mins.z + 1.f );
	const float gap = DotProduct( feet - contact, n );
	const float span = ( maxs - mins ).Length() + 16.f;
	const bool bNear = ( gap > -16.f && gap < 36.f );
	if ( bImpact )
	{
		if ( gap > span )
			return false;
	}
	else if ( !bNear )
	{
		return false;
	}

	for ( int i = 0; i < m_BouncedProps.Count(); ++i )
	{
		if ( m_BouncedProps[i].prop.Get() == pEnt && gpGlobals->curtime < m_BouncedProps[i].next )
			return false;
	}

	Vector out = TFPaint_GelObjectBounceVelocity( vel, n );

	// Before the nudge, so a player the prop is already inside stays ignored.
	TFPaint_WakeProp( pEnt );

	// Asleep objects ignore SetVelocity, and a resting contact eats a shove that
	// never leaves the surface. Think nudges the prop clear, then writes the
	// velocity. A collision callback cannot teleport safely; queue the write
	// for after the solver or it is overwritten by the contact response.
	const bool bCallback = PhysIsInCallback();
	if ( !bCallback )
		pPhys->Wake();
	if ( bNudge && !bCallback )
	{
		Vector pos;
		QAngle angles;
		pPhys->GetPosition( &pos, &angles );
		pos += n * 12.f;
		pPhys->SetPosition( pos, angles, true );
		pPhys->Wake();
		pEnt->SetAbsOrigin( pEnt->GetAbsOrigin() + n * 12.f );
	}

	AngularImpulse spin( 0, 0, 0 );
	pPhys->SetVelocityInstantaneous( &out, &spin );
	if ( bCallback )
		PhysCallbackSetVelocity( pPhys, out );
	pEnt->SetAbsVelocity( out );
	pEnt->SetGroundEntity( NULL );
	NoteBouncedProp( pEnt, BounceCoatOwnerNear( contact ) );
	// Emulsion: small props use the short cube bounce, heavy ones the long set.
	const char *pszBounce = ( pPhys->GetMass() >= 35.f ) ? "WeightedCube.JumpPowerActivateLong" : "WeightedCube.JumpPowerActivateShort";
	TFPaint_PlaySound( pEnt, pszBounce );
	return true;
}

bool CTFPaintMap::BounceOffCoatedBody( CBaseEntity *pEnt, IPhysicsObject *pPhys )
{
	if ( !pEnt || !pPhys )
		return false;

	Vector mins, maxs;
	pEnt->CollisionProp()->WorldSpaceAABB( &mins, &maxs );

	CBaseEntity *pCoat = NULL;
	float best = 1.0e12f;
	const Vector origin = pEnt->WorldSpaceCenter();

	for ( int i = 1; i <= gpGlobals->maxClients; ++i )
	{
		CTFPlayer *pPlayer = ToTFPlayer( UTIL_PlayerByIndex( i ) );
		if ( !pPlayer || pPlayer == pEnt || !pPlayer->m_Shared.InRepulseGel() )
			continue;
		Vector pmin, pmax;
		pPlayer->CollisionProp()->WorldSpaceAABB( &pmin, &pmax );
		pmin -= Vector( 12.f, 12.f, 12.f );
		pmax += Vector( 12.f, 12.f, 12.f );
		if ( !IsBoxIntersectingBox( mins, maxs, pmin, pmax ) )
			continue;
		const float d2 = origin.DistToSqr( pPlayer->WorldSpaceCenter() );
		if ( d2 >= best )
			continue;
		best = d2;
		pCoat = pPlayer;
	}
	for ( int i = 0; i < TF_PAINT_ENTITY_COAT_MAX; ++i )
	{
		if ( m_flCoatDie[i] <= gpGlobals->curtime || m_nCoatType[i] != BOUNCE_POWER )
			continue;
		CBaseEntity *pOther = UTIL_EntityByIndex( m_nCoatEnt[i] );
		if ( !pOther || pOther == pEnt )
			continue;
		Vector pmin, pmax;
		pOther->CollisionProp()->WorldSpaceAABB( &pmin, &pmax );
		pmin -= Vector( 12.f, 12.f, 12.f );
		pmax += Vector( 12.f, 12.f, 12.f );
		if ( !IsBoxIntersectingBox( mins, maxs, pmin, pmax ) )
			continue;
		const float d2 = origin.DistToSqr( pOther->WorldSpaceCenter() );
		if ( d2 >= best )
			continue;
		best = d2;
		pCoat = pOther;
	}
	if ( !pCoat )
		return false;

	Vector n = origin - pCoat->WorldSpaceCenter();
	if ( n.NormalizeInPlace() < 0.1f )
		n.Init( 0.f, 0.f, 1.f );

	// Gap is measured from the prop's feet to this point. Use the face that
	// is actually against the coated body, or a tall prop fails the near test.
	Vector contact = origin;
	if ( n.z > 0.7f )
		contact.z = mins.z;
	else if ( n.z < -0.7f )
		contact.z = maxs.z;

	Vector vel;
	pPhys->GetVelocity( &vel, NULL );
	if ( !LaunchPhysicsProp( pEnt, pPhys, contact, n, vel, true ) )
		return false;
	// Credit the body we bounced off, not whoever painted the floor nearby.
	NoteBouncedProp( pEnt, pCoat );
	return true;
}

bool TFPaint_BouncePhysicsObject( CBaseEntity *pProp, const Vector &contact, const Vector &nOutward, const Vector &preVelocity, bool bForce )
{
	if ( !pProp )
		return false;
	IPhysicsObject *pPhys = pProp->VPhysicsGetObject();
	if ( !pPhys )
		return false;

	Vector n = nOutward;
	if ( !bForce )
	{
		TFPaintContact_t hit = TFPaint_Query( contact, 20.f );
		if ( !hit.painted || hit.type != BOUNCE_POWER )
			hit = TFPaint_Query( contact + n * 8.f, 24.f );
		if ( !hit.painted || hit.type != BOUNCE_POWER )
			return false;
		if ( hit.normal.LengthSqr() > 0.01f )
			n = hit.normal;
	}

	CTFPaintMap *pMap = CTFPaintMap::Get();
	if ( !pMap )
		return false;
	return pMap->LaunchPhysicsProp( pProp, pPhys, contact, n, preVelocity, false );
}

//-----------------------------------------------------------------------------
// Continuous blob sprayer. Angles aim the stream.
//-----------------------------------------------------------------------------
class CEnvPaintSprayer : public CPointEntity
{
	DECLARE_CLASS( CEnvPaintSprayer, CPointEntity );
public:
	void Spawn( void );
	void Think( void );
	void InputTurnOn( inputdata_t &input );
	void InputTurnOff( inputdata_t &input );

	int		m_nPaintType;
	float	m_flPerSecond;
	float	m_flSpeed;
	float	m_flRadius;
	int		m_bStartOn;
	bool	m_bOn;
	float	m_flAcc;

	DECLARE_DATADESC();
};

LINK_ENTITY_TO_CLASS( env_paint_sprayer, CEnvPaintSprayer );

BEGIN_DATADESC( CEnvPaintSprayer )
	DEFINE_KEYFIELD( m_nPaintType, FIELD_INTEGER, "paint_type" ),
	DEFINE_KEYFIELD( m_flPerSecond, FIELD_FLOAT, "blobs_per_second" ),
	DEFINE_KEYFIELD( m_flSpeed, FIELD_FLOAT, "speed" ),
	DEFINE_KEYFIELD( m_flRadius, FIELD_FLOAT, "radius" ),
	DEFINE_KEYFIELD( m_bStartOn, FIELD_INTEGER, "start_on" ),
	DEFINE_INPUTFUNC( FIELD_VOID, "TurnOn", InputTurnOn ),
	DEFINE_INPUTFUNC( FIELD_VOID, "TurnOff", InputTurnOff ),
END_DATADESC()

void CEnvPaintSprayer::Spawn( void )
{
	BaseClass::Spawn();
	if ( m_flPerSecond <= 0.f )
		m_flPerSecond = 8.f;
	if ( m_flSpeed <= 0.f )
		m_flSpeed = 700.f;
	if ( m_flRadius <= 0.f )
		m_flRadius = 48.f;
	m_bOn = ( m_bStartOn != 0 );
	m_flAcc = 0.f;
	SetNextThink( gpGlobals->curtime + 0.05f );
}

void CEnvPaintSprayer::InputTurnOn( inputdata_t &input )
{
	(void)input;
	m_bOn = true;
}

void CEnvPaintSprayer::InputTurnOff( inputdata_t &input )
{
	(void)input;
	m_bOn = false;
}

void CEnvPaintSprayer::Think( void )
{
	SetNextThink( gpGlobals->curtime + 0.05f );
	if ( !m_bOn || !tf_paint_enabled.GetBool() )
		return;

	m_flAcc += 0.05f * m_flPerSecond;
	if ( m_flAcc > 6.f )
		m_flAcc = 6.f;

	Vector forward;
	AngleVectors( GetAbsAngles(), &forward );
	while ( m_flAcc >= 1.f )
	{
		m_flAcc -= 1.f;
		Vector vel = forward * m_flSpeed;
		vel.x += RandomFloat( -30.f, 30.f );
		vel.y += RandomFloat( -30.f, 30.f );
		TFPaint_AddBlob( GetAbsOrigin(), vel, m_nPaintType );
	}
}

//-----------------------------------------------------------------------------
// Map-placed gel. Keyfields match emulsion's paint_sphere.
//-----------------------------------------------------------------------------
class CPaintSphere : public CPointEntity
{
	DECLARE_CLASS( CPaintSphere, CPointEntity );
public:
	void Spawn( void );
	void Paint( void );
	void InputPaint( inputdata_t &inputdata );

	int		m_nPaintType;
	float	m_flRad;

	DECLARE_DATADESC();
};

LINK_ENTITY_TO_CLASS( paint_sphere, CPaintSphere );

BEGIN_DATADESC( CPaintSphere )
	DEFINE_KEYFIELD( m_nPaintType, FIELD_INTEGER, "paint_type" ),
	DEFINE_KEYFIELD( m_flRad, FIELD_FLOAT, "radius" ),
	DEFINE_INPUTFUNC( FIELD_VOID, "Paint", InputPaint ),
END_DATADESC()

void CPaintSphere::Spawn( void )
{
	BaseClass::Spawn();
	if ( m_flRad <= 0.f )
		m_flRad = 128.f;
	// Map entities spawn before LevelInitPostEntity. Ensure the paint map, then paint.
	Paint();
}

void CPaintSphere::Paint( void )
{
	static const Vector dirs[6] =
	{
		Vector( 1, 0, 0 ), Vector( -1, 0, 0 ),
		Vector( 0, 1, 0 ), Vector( 0, -1, 0 ),
		Vector( 0, 0, 1 ), Vector( 0, 0, -1 ),
	};

	float rad = m_flRad;
	if ( rad > 256.f )
		rad = 256.f;

	for ( int i = 0; i < 6; ++i )
	{
		trace_t tr;
		const bool bWater = ( m_nPaintType == FIFTH_POWER || m_nPaintType == SIXTH_POWER );
		TFPaint_TraceThrough( GetAbsOrigin(), GetAbsOrigin() + dirs[i] * m_flRad,
			Vector( -2, -2, -2 ), Vector( 2, 2, 2 ), tr, bWater );
		if ( TFPaint_TraceIsDecalSurface( tr, false, bWater ) )
		{
			if ( m_nPaintType == NO_POWER )
				TFPaint_EraseSphere( tr.endpos, rad );
			else
				TFPaint_PaintSphere( tr.endpos, tr.plane.normal, m_nPaintType, rad );
		}
	}
}

void CPaintSphere::InputPaint( inputdata_t &inputdata )
{
	(void)inputdata;
	Paint();
}

#endif // GAME_DLL

#ifdef CLIENT_DLL
struct ClientGelIce_t
{
	EHANDLE ent;
	int material;
};

struct ClientGelBounce_t
{
	EHANDLE ent;
	float next;
};

static CUtlVector< ClientGelIce_t > s_ClientGelIce;
static CUtlVector< ClientGelBounce_t > s_ClientGelBounce;

static void ClientGelPruneIce( void )
{
	for ( int i = s_ClientGelIce.Count() - 1; i >= 0; --i )
	{
		if ( !s_ClientGelIce[i].ent.Get() )
			s_ClientGelIce.FastRemove( i );
	}
}

static void ClientGelPruneBounce( void )
{
	for ( int i = s_ClientGelBounce.Count() - 1; i >= 0; --i )
	{
		if ( !s_ClientGelBounce[i].ent.Get() )
			s_ClientGelBounce.FastRemove( i );
	}
}

static bool ClientGelBounceReady( CBaseEntity *pEnt )
{
	ClientGelPruneBounce();
	for ( int i = 0; i < s_ClientGelBounce.Count(); ++i )
	{
		if ( s_ClientGelBounce[i].ent.Get() == pEnt )
			return gpGlobals->curtime >= s_ClientGelBounce[i].next;
	}
	return true;
}

static void ClientGelBounceNote( CBaseEntity *pEnt )
{
	for ( int i = 0; i < s_ClientGelBounce.Count(); ++i )
	{
		if ( s_ClientGelBounce[i].ent.Get() == pEnt )
		{
			s_ClientGelBounce[i].next = gpGlobals->curtime + 0.12f;
			return;
		}
	}
	ClientGelBounce_t rec;
	rec.ent = pEnt;
	rec.next = gpGlobals->curtime + 0.12f;
	s_ClientGelBounce.AddToTail( rec );
}

static void ClientGelSetIce( CBaseEntity *pEnt, IPhysicsObject **ppPhys, int nPhys, bool bIce )
{
	if ( !pEnt || nPhys <= 0 )
		return;

	ClientGelPruneIce();
	int slot = -1;
	for ( int i = 0; i < s_ClientGelIce.Count(); ++i )
	{
		if ( s_ClientGelIce[i].ent.Get() == pEnt )
			slot = i;
	}

	if ( !bIce )
	{
		if ( slot < 0 )
			return;
		const int mat = s_ClientGelIce[slot].material;
		for ( int i = 0; i < nPhys; ++i )
		{
			if ( ppPhys[i] )
				ppPhys[i]->SetMaterialIndex( mat );
		}
		s_ClientGelIce.FastRemove( slot );
		return;
	}

	int ice = physprops ? physprops->GetSurfaceIndex( "ice" ) : -1;
	if ( ice <= 0 || !ppPhys[0] )
		return;
	if ( slot < 0 )
	{
		ClientGelIce_t rec;
		rec.ent = pEnt;
		rec.material = ppPhys[0]->GetMaterialIndex();
		slot = s_ClientGelIce.AddToTail( rec );
	}
	for ( int i = 0; i < nPhys; ++i )
	{
		if ( ppPhys[i] )
			ppPhys[i]->SetMaterialIndex( ice );
	}
}

static bool ClientGelBounceObject( IPhysicsObject *pPhys, const Vector &normal, bool bAllowRest )
{
	if ( !pPhys || !pPhys->IsMoveable() )
		return false;
	if ( pPhys->GetGameFlags() & FVPHYSICS_PLAYER_HELD )
		return false;

	Vector n = normal;
	if ( n.NormalizeInPlace() < 0.1f )
		return false;

	Vector vel;
	AngularImpulse ang;
	pPhys->GetVelocity( &vel, &ang );
	const float into = DotProduct( vel, n );
	const bool bImpact = ( into < -40.f );
	const bool bResting = ( vel.LengthSqr() < 90.f * 90.f );
	// A ragdoll always has a slow bone. Resting hops are for a single gib or hat.
	if ( !bImpact && !( bAllowRest && bResting ) )
		return false;

	Vector out = TFPaint_GelObjectBounceVelocity( vel, n );
	pPhys->SetVelocity( &out, &ang );
	return true;
}

void TFPaint_ClientCoatTick( CBaseEntity *pEnt, IRagdoll *pRagdoll, const CGameTrace *pContact )
{
	if ( !pEnt || !tf_paint_enabled.GetBool() )
		return;

	IPhysicsObject *objs[32];
	int nObj = 0;
	if ( IPhysicsObject *pSelf = pEnt->VPhysicsGetObject() )
		objs[nObj++] = pSelf;
	if ( pRagdoll )
	{
		const int nBones = pRagdoll->RagdollBoneCount();
		for ( int i = 0; i < nBones && nObj < 32; ++i )
		{
			IPhysicsObject *pBone = pRagdoll->GetElement( i );
			if ( pBone )
				objs[nObj++] = pBone;
		}
	}
	if ( nObj <= 0 )
		return;

	int type = NO_POWER;
	int team = 0;
	const bool bCoat = TFPaint_QueryGelCoat( pEnt, type, team );
	ClientGelSetIce( pEnt, objs, nObj, bCoat && type == SPEED_POWER );
	if ( !bCoat || type != BOUNCE_POWER || !ClientGelBounceReady( pEnt ) )
		return;

	bool bBounced = false;
	const bool bAllowRest = ( pRagdoll == NULL );
	if ( pContact && pContact->fraction < 1.f && !pContact->startsolid )
	{
		bBounced = ClientGelBounceObject( objs[0], pContact->plane.normal, bAllowRest );
	}
	else
	{
		for ( int i = 0; i < nObj && !bBounced; ++i )
		{
			IPhysicsObject *pPhys = objs[i];
			if ( !pPhys )
				continue;
			IPhysicsFrictionSnapshot *pSnap = pPhys->CreateFrictionSnapshot();
			if ( !pSnap )
				continue;
			while ( pSnap->IsValid() )
			{
				Vector n;
				pSnap->GetSurfaceNormal( n );
				n = -n;
				if ( ClientGelBounceObject( pPhys, n, bAllowRest ) )
				{
					bBounced = true;
					break;
				}
				pSnap->NextFrictionData();
			}
			pPhys->DestroyFrictionSnapshot( pSnap );
		}
	}

	if ( bBounced )
	{
		ClientGelBounceNote( pEnt );
		pEnt->SetGroundEntity( NULL );
	}
}
#endif
