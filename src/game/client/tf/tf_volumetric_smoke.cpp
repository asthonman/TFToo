//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Volumetric smoke, adapted from Admer456's halflife-smoke.
// Particles form a soft volume, slow down as they spread, and a bullet or
// blast knocks a hole through them instead of drawing one sprite.
//
//=============================================================================//
#include "cbase.h"
#include "tf_volumetric_smoke.h"
#include "c_baseentity.h"
#include "model_types.h"
#include "materialsystem/imaterialsystem.h"
#include "materialsystem/imaterial.h"
#include "materialsystem/imesh.h"

#include "tier0/memdbgon.h"

enum SmokeState_t
{
	SMOKE_FORMING = 0,
	SMOKE_SPREADING,
	SMOKE_DISSIPATING,
	SMOKE_INACTIVE,
	SMOKE_SHOT,
};

struct SmokeParticle_t
{
	Vector		pos;
	Vector		vel;
	float		radius;
	float		spawn;
	float		life;
	float		fade;
	SmokeState_t state;
	Vector		light;
	float		nextLight;
};

struct SmokeCloud_t
{
	Vector		origin;
	Vector		mins;
	Vector		maxs;
	Vector		color;
	EHANDLE		anchor;
	bool		active;
	CUtlVector< SmokeParticle_t > particles;
};

static const int SMOKE_MAX_CLOUDS = 12;
static const int SMOKE_MAX_PARTICLES = 400;
static const float SMOKE_ALPHA_SCALE = 0.42f;

static CUtlVector< SmokeCloud_t > s_Clouds;

static float SmokeAlpha( const SmokeParticle_t &p, float time )
{
	switch ( p.state )
	{
	case SMOKE_INACTIVE:
		return 0.f;
	case SMOKE_FORMING:
		return ( time - p.spawn ) / p.fade;
	case SMOKE_SHOT:
		return p.fade * p.fade;
	case SMOKE_DISSIPATING:
	{
		const float death = p.spawn + p.life;
		return ( death - time ) / p.fade;
	}
	default:
		return 1.f;
	}
}

static void SmokeTouchGround( SmokeParticle_t &p, float dt )
{
	if ( !( UTIL_PointContents( p.pos ) & MASK_SOLID ) )
		return;

	p.pos -= p.vel * dt;
	p.vel.x *= 0.4f;
	p.vel.y *= 0.4f;
	if ( p.vel.z < 0.f )
		p.vel.z = -p.vel.z * 0.25f;
}

static void SmokeUpdateParticle( SmokeParticle_t &p, float time, float dt )
{
	p.pos += p.vel * dt;
	SmokeTouchGround( p, dt );

	const float death = p.spawn + p.life;
	switch ( p.state )
	{
	case SMOKE_FORMING:
		p.vel -= p.vel * dt * 0.2f;
		p.radius += p.radius * dt * 0.03f;
		if ( time - p.spawn > p.fade )
			p.state = SMOKE_SPREADING;
		break;
	case SMOKE_SPREADING:
		p.vel -= p.vel * dt * 0.1f;
		p.radius += p.radius * dt * 0.025f;
		if ( ( death - time ) <= p.fade )
			p.state = SMOKE_DISSIPATING;
		break;
	case SMOKE_DISSIPATING:
		p.radius += p.radius * dt * 0.06f;
		p.vel.z += ( 1.f - SmokeAlpha( p, time ) ) * dt * 20.f;
		if ( time >= death )
			p.state = SMOKE_INACTIVE;
		break;
	case SMOKE_SHOT:
		p.radius += dt * 200.f;
		p.fade -= dt * 5.f;
		if ( p.fade < 0.f )
			p.state = SMOKE_INACTIVE;
		break;
	default:
		break;
	}
}

static void SmokeExpandBounds( SmokeCloud_t &cloud, const Vector &pos, float radius )
{
	const Vector extent( radius, radius, radius );
	VectorMin( cloud.mins, pos - extent, cloud.mins );
	VectorMax( cloud.maxs, pos + extent, cloud.maxs );
}

static SmokeCloud_t *SmokeFindAnchor( C_BaseEntity *pAnchor )
{
	if ( !pAnchor )
		return NULL;
	for ( int i = 0; i < s_Clouds.Count(); ++i )
	{
		if ( s_Clouds[i].active && s_Clouds[i].anchor.Get() == pAnchor )
			return &s_Clouds[i];
	}
	return NULL;
}

static SmokeCloud_t *SmokeAllocCloud()
{
	for ( int i = 0; i < s_Clouds.Count(); ++i )
	{
		if ( !s_Clouds[i].active )
			return &s_Clouds[i];
	}
	if ( s_Clouds.Count() >= SMOKE_MAX_CLOUDS )
		return NULL;
	return &s_Clouds[ s_Clouds.AddToTail() ];
}

static void SmokeAddParticle( SmokeCloud_t &cloud, const Vector &pos, const Vector &vel, float radius, float life )
{
	if ( cloud.particles.Count() >= SMOKE_MAX_PARTICLES )
		return;

	const int idx = cloud.particles.AddToTail();
	SmokeParticle_t &p = cloud.particles[idx];
	p.pos = pos;
	p.vel = vel;
	p.radius = radius;
	p.spawn = gpGlobals->curtime;
	p.life = life;
	p.fade = MIN( 2.0f, life * 0.35f );
	if ( p.fade < 0.4f )
		p.fade = 0.4f;
	p.state = SMOKE_FORMING;
	p.light.Init( 0.75f, 0.75f, 0.75f );
	p.nextLight = gpGlobals->curtime;
	SmokeExpandBounds( cloud, pos, radius );
}

static bool SmokeRayAABB( const SmokeCloud_t &cloud, const Vector &start, const Vector &delta, float &outT )
{
	if ( start.x >= cloud.mins.x && start.x <= cloud.maxs.x &&
		 start.y >= cloud.mins.y && start.y <= cloud.maxs.y &&
		 start.z >= cloud.mins.z && start.z <= cloud.maxs.z )
	{
		outT = 0.f;
		return true;
	}

	float tmin = 0.f;
	float tmax = 1.f;
	const float *s = &start.x;
	const float *d = &delta.x;
	const float *mn = &cloud.mins.x;
	const float *mx = &cloud.maxs.x;
	for ( int a = 0; a < 3; ++a )
	{
		if ( fabsf( d[a] ) < 0.0001f )
		{
			if ( s[a] < mn[a] || s[a] > mx[a] )
				return false;
			continue;
		}
		float inv = 1.f / d[a];
		float t1 = ( mn[a] - s[a] ) * inv;
		float t2 = ( mx[a] - s[a] ) * inv;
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
	outT = tmin;
	return tmax >= 0.f && tmin <= 1.f;
}

static bool SmokeRaySphere( const Vector &start, const Vector &dir, const Vector &center, float radius, float &outT )
{
	const Vector L = start - center;
	const float r2 = radius * radius * 0.25f;
	const float a = DotProduct( dir, dir );
	const float b = 2.f * DotProduct( dir, L );
	const float c = DotProduct( L, L ) - r2;
	const float disc = b * b - 4.f * a * c;
	if ( disc < 0.f || a == 0.f )
		return false;
	const float root = sqrtf( disc );
	float t0 = ( -b - root ) / ( 2.f * a );
	float t1 = ( -b + root ) / ( 2.f * a );
	if ( t0 > t1 )
	{
		const float swap = t0;
		t0 = t1;
		t1 = swap;
	}
	if ( t0 < 0.f )
		t0 = t1;
	if ( t0 < 0.f )
		return false;
	outT = t0;
	return true;
}

void VolumetricSmoke_Spawn( const Vector &origin, float radius, float particleSize, float life, const Vector &color, C_BaseEntity *pAnchor )
{
	SmokeCloud_t *pExisting = SmokeFindAnchor( pAnchor );
	SmokeCloud_t *pCloud = pExisting ? pExisting : SmokeAllocCloud();
	if ( !pCloud )
		return;

	if ( !pExisting )
	{
		pCloud->particles.RemoveAll();
		pCloud->origin = origin;
		pCloud->color = color;
		pCloud->anchor = pAnchor;
		pCloud->active = true;
		pCloud->mins = origin;
		pCloud->maxs = origin;
	}

	float rows = 2.f * ( radius / MAX( particleSize, 1.f ) );
	int count = (int)( rows * rows * rows * 0.65f );
	if ( count < 24 )
		count = 24;
	if ( count > SMOKE_MAX_PARTICLES )
		count = SMOKE_MAX_PARTICLES;

	for ( int i = 0; i < count; ++i )
	{
		Vector rnd( random->RandomFloat( -1.f, 1.f ), random->RandomFloat( -1.f, 1.f ), random->RandomFloat( -1.f, 1.f ) );
		rnd.z += 0.9f;
		VectorNormalize( rnd );
		const float along = random->RandomFloat( 0.f, 1.f );
		const Vector offset = rnd * along;
		const float vary = random->RandomFloat( 0.f, life * 0.25f );
		SmokeAddParticle( *pCloud,
			origin + offset * radius * 0.35f,
			offset * 15.f,
			particleSize * random->RandomFloat( 0.6f, 2.2f ),
			life + vary - along * ( life * 0.3f ) );
	}
}

void VolumetricSmoke_Emit( C_BaseEntity *pAnchor, const Vector &origin, const Vector &velocity, int count, const Vector &color, float life )
{
	SmokeCloud_t *pCloud = SmokeFindAnchor( pAnchor );
	if ( !pCloud )
	{
		VolumetricSmoke_Spawn( origin, 48.f, 24.f, life, color, pAnchor );
		pCloud = SmokeFindAnchor( pAnchor );
		if ( !pCloud )
			return;
	}

	for ( int i = 0; i < count; ++i )
	{
		Vector rnd( random->RandomFloat( -1.f, 1.f ), random->RandomFloat( -1.f, 1.f ), random->RandomFloat( 0.f, 1.f ) );
		VectorNormalize( rnd );
		SmokeAddParticle( *pCloud,
			origin + rnd * random->RandomFloat( 0.f, 12.f ),
			velocity + rnd * random->RandomFloat( 8.f, 24.f ),
			random->RandomFloat( 16.f, 34.f ),
			life * random->RandomFloat( 0.75f, 1.1f ) );
	}
}

void VolumetricSmoke_TraceBullet( const Vector &start, const Vector &end, float force )
{
	const Vector delta = end - start;
	const float travel = delta.Length();
	if ( travel < 1.f )
		return;
	const Vector dir = delta / travel;

	for ( int c = 0; c < s_Clouds.Count(); ++c )
	{
		SmokeCloud_t &cloud = s_Clouds[c];
		if ( !cloud.active )
			continue;
		float boxT;
		if ( !SmokeRayAABB( cloud, start, delta, boxT ) || boxT * travel > travel )
			continue;

		for ( int i = 0; i < cloud.particles.Count(); ++i )
		{
			SmokeParticle_t &p = cloud.particles[i];
			if ( p.state == SMOKE_INACTIVE || p.state == SMOKE_SHOT )
				continue;
			float hitT;
			if ( !SmokeRaySphere( start, dir, p.pos, p.radius, hitT ) || hitT > travel )
				continue;

			const Vector hit = start + dir * hitT;
			Vector normal = hit - p.pos;
			const float nlen = normal.Length();
			if ( nlen > 0.01f )
				normal /= nlen;
			else
				normal = dir;
			p.vel -= normal * ( force / MAX( p.radius, 1.f ) ) * 50.f;
			p.state = SMOKE_SHOT;
			p.fade = 1.f;
		}
	}
}

void VolumetricSmoke_Push( const Vector &origin, float radius, float force )
{
	const float r2 = radius * radius;
	for ( int c = 0; c < s_Clouds.Count(); ++c )
	{
		SmokeCloud_t &cloud = s_Clouds[c];
		if ( !cloud.active )
			continue;
		for ( int i = 0; i < cloud.particles.Count(); ++i )
		{
			SmokeParticle_t &p = cloud.particles[i];
			if ( p.state == SMOKE_INACTIVE || p.state == SMOKE_SHOT )
				continue;
			Vector away = p.pos - origin;
			const float d2 = away.LengthSqr();
			if ( d2 > r2 )
				continue;
			float dist = sqrtf( d2 );
			if ( dist < 8.f )
				dist = 8.f;
			away /= dist;
			const float scale = 1.f - ( dist / radius );
			p.vel += away * force * scale;
			if ( scale > 0.65f )
			{
				p.state = SMOKE_SHOT;
				p.fade = 1.f;
			}
		}
	}
}

static void SmokeSimulate( float dt )
{
	if ( dt <= 0.f )
		return;
	if ( dt > 0.1f )
		dt = 0.1f;

	const float time = gpGlobals->curtime;
	for ( int c = s_Clouds.Count() - 1; c >= 0; --c )
	{
		SmokeCloud_t &cloud = s_Clouds[c];
		if ( !cloud.active )
			continue;

		if ( cloud.anchor.GetSerialNumber() != 0 && cloud.anchor.Get() == NULL )
		{
			for ( int i = 0; i < cloud.particles.Count(); ++i )
			{
				SmokeParticle_t &p = cloud.particles[i];
				if ( p.state == SMOKE_FORMING || p.state == SMOKE_SPREADING )
				{
					p.state = SMOKE_DISSIPATING;
					p.life = ( time - p.spawn ) + p.fade;
				}
			}
			cloud.anchor = NULL;
		}

		bool any = false;
		cloud.mins = cloud.origin;
		cloud.maxs = cloud.origin;
		for ( int i = 0; i < cloud.particles.Count(); ++i )
		{
			SmokeParticle_t &p = cloud.particles[i];
			if ( p.state == SMOKE_INACTIVE )
				continue;
			any = true;
			SmokeUpdateParticle( p, time, dt );
			if ( p.state == SMOKE_INACTIVE )
				continue;
			if ( time >= p.nextLight )
			{
				Vector lit = engine->GetLightForPointFast( p.pos, true );
				lit.x = clamp( lit.x, 0.f, 1.f );
				lit.y = clamp( lit.y, 0.f, 1.f );
				lit.z = clamp( lit.z, 0.f, 1.f );
				p.light = lit * 0.65f + Vector( 0.35f, 0.35f, 0.35f );
				p.nextLight = time + 0.25f;
			}
			SmokeExpandBounds( cloud, p.pos, p.radius );
		}
		if ( !any )
		{
			cloud.particles.RemoveAll();
			cloud.active = false;
			cloud.anchor = NULL;
		}
	}
}

class C_VolumetricSmokeRenderer : public C_BaseEntity
{
public:
	DECLARE_CLASS( C_VolumetricSmokeRenderer, C_BaseEntity );

	C_VolumetricSmokeRenderer();
	virtual bool ShouldDraw( void );
	virtual int DrawModel( int flags );
	virtual void GetRenderBounds( Vector &mins, Vector &maxs );
	virtual void ClientThink( void );

	bool WasDrawing( void ) const { return m_bWasDrawing; }
	void SetWasDrawing( bool bDraw ) { m_bWasDrawing = bDraw; }

private:
	IMaterial *m_pMaterial;
	bool m_bWasDrawing;
};

C_VolumetricSmokeRenderer::C_VolumetricSmokeRenderer()
{
	m_pMaterial = NULL;
	m_bWasDrawing = false;
}

bool C_VolumetricSmokeRenderer::ShouldDraw( void )
{
	for ( int i = 0; i < s_Clouds.Count(); ++i )
	{
		if ( s_Clouds[i].active )
			return true;
	}
	return false;
}

void C_VolumetricSmokeRenderer::GetRenderBounds( Vector &mins, Vector &maxs )
{
	mins.Init( -4096.f, -4096.f, -4096.f );
	maxs.Init( 4096.f, 4096.f, 4096.f );
}

void C_VolumetricSmokeRenderer::ClientThink( void )
{
	SetNextClientThink( CLIENT_THINK_ALWAYS );
}

int C_VolumetricSmokeRenderer::DrawModel( int flags )
{
	if ( flags & STUDIO_SHADOWDEPTHTEXTURE )
		return 0;
	if ( !ShouldDraw() )
		return 0;

	if ( !m_pMaterial )
	{
		m_pMaterial = materials->FindMaterial( "tftoo/effects/volumetric_smoke", TEXTURE_GROUP_CLIENT_EFFECTS );
		if ( m_pMaterial )
			m_pMaterial->IncrementReferenceCount();
	}
	if ( !m_pMaterial || m_pMaterial->IsErrorMaterial() )
		return 0;

	CMatRenderContextPtr pRenderContext( materials );
	pRenderContext->Bind( m_pMaterial );

	Vector camForward, camRight, camUp;
	pRenderContext->GetWorldSpaceCameraVectors( &camForward, &camRight, &camUp );
	(void)camForward;

	const float time = gpGlobals->curtime;
	for ( int c = 0; c < s_Clouds.Count(); ++c )
	{
		SmokeCloud_t &cloud = s_Clouds[c];
		if ( !cloud.active )
			continue;

		int nDraw = 0;
		for ( int i = 0; i < cloud.particles.Count(); ++i )
		{
			if ( cloud.particles[i].state != SMOKE_INACTIVE )
				++nDraw;
		}
		if ( nDraw <= 0 )
			continue;

		IMesh *pMesh = pRenderContext->GetDynamicMesh( true, NULL, NULL, m_pMaterial );
		CMeshBuilder mb;
		mb.Begin( pMesh, MATERIAL_QUADS, nDraw );
		for ( int i = 0; i < cloud.particles.Count(); ++i )
		{
			const SmokeParticle_t &p = cloud.particles[i];
			if ( p.state == SMOKE_INACTIVE )
				continue;

			float alpha = SmokeAlpha( p, time ) * SMOKE_ALPHA_SCALE;
			if ( alpha < 0.f )
				alpha = 0.f;
			if ( alpha > SMOKE_ALPHA_SCALE )
				alpha = SMOKE_ALPHA_SCALE;

			const unsigned char rc = (unsigned char)clamp( cloud.color.x * p.light.x * 255.f, 0.f, 255.f );
			const unsigned char gc = (unsigned char)clamp( cloud.color.y * p.light.y * 255.f, 0.f, 255.f );
			const unsigned char bc = (unsigned char)clamp( cloud.color.z * p.light.z * 255.f, 0.f, 255.f );
			const unsigned char ac = (unsigned char)clamp( alpha * 255.f, 0.f, 255.f );

			const float half = p.radius * 0.5f;
			const Vector width = camRight * half;
			const Vector height = camUp * half;
			const Vector lowLeft = p.pos - width - height;
			const Vector lowRight = p.pos + width - height;
			const Vector topRight = p.pos + width + height;
			const Vector topLeft = p.pos - width + height;

			mb.Position3fv( topLeft.Base() );
			mb.Color4ub( rc, gc, bc, ac );
			mb.TexCoord2f( 0, 0.f, 0.f );
			mb.AdvanceVertex();

			mb.Position3fv( lowLeft.Base() );
			mb.Color4ub( rc, gc, bc, ac );
			mb.TexCoord2f( 0, 0.f, 1.f );
			mb.AdvanceVertex();

			mb.Position3fv( lowRight.Base() );
			mb.Color4ub( rc, gc, bc, ac );
			mb.TexCoord2f( 0, 1.f, 1.f );
			mb.AdvanceVertex();

			mb.Position3fv( topRight.Base() );
			mb.Color4ub( rc, gc, bc, ac );
			mb.TexCoord2f( 0, 1.f, 0.f );
			mb.AdvanceVertex();
		}
		mb.End();
		pMesh->Draw();
	}
	return 1;
}

static CHandle< C_VolumetricSmokeRenderer > s_hRenderer;

class CVolumetricSmokeSystem : public CAutoGameSystemPerFrame
{
public:
	CVolumetricSmokeSystem() : CAutoGameSystemPerFrame( "CVolumetricSmokeSystem" ) {}

	virtual void Update( float frametime )
	{
		SmokeSimulate( frametime );
		if ( !s_hRenderer )
			return;

		bool bAny = false;
		for ( int i = 0; i < s_Clouds.Count(); ++i )
		{
			if ( s_Clouds[i].active )
			{
				bAny = true;
				break;
			}
		}

		C_BasePlayer *pPlayer = C_BasePlayer::GetLocalPlayer();
		if ( pPlayer && bAny )
			s_hRenderer->SetAbsOrigin( pPlayer->EyePosition() );

		// SetAbsOrigin does not move the leaf bounds. Refresh them while a cloud
		// is up, or walking away from the first puff culls every later one.
		if ( bAny || bAny != s_hRenderer->WasDrawing() )
		{
			s_hRenderer->UpdateVisibility();
			s_hRenderer->SetWasDrawing( bAny );
		}
	}

	virtual void LevelInitPostEntity( void )
	{
		s_Clouds.RemoveAll();
		if ( s_hRenderer )
			return;
		C_VolumetricSmokeRenderer *pRenderer = new C_VolumetricSmokeRenderer;
		if ( pRenderer->InitializeAsClientEntity( NULL, RENDER_GROUP_TRANSLUCENT_ENTITY ) )
		{
			s_hRenderer = pRenderer;
			pRenderer->SetNextClientThink( CLIENT_THINK_ALWAYS );
		}
		else
		{
			pRenderer->Release();
		}
	}

	virtual void LevelShutdownPreEntity( void )
	{
		s_Clouds.RemoveAll();
		if ( s_hRenderer )
		{
			s_hRenderer->Release();
			s_hRenderer = NULL;
		}
	}
};

static CVolumetricSmokeSystem s_VolumetricSmokeSystem;
