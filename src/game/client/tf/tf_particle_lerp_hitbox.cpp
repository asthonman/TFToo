//========= Copyright Valve Corporation, All rights reserved. ============//
//
// TF2's particles library has no "Movement Lerp to Hitbox". Position on
// Model Random still writes a hitbox index and hitbox-relative coordinates.
// This operator pulls each particle back onto that same spot as the model moves.
//
//===========================================================================//
#include "cbase.h"
#include "particles/particles.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

class C_OP_LerpToHitbox : public CParticleOperatorInstance
{
	DECLARE_PARTICLE_OPERATOR( C_OP_LerpToHitbox );

public:
	int m_nControlPointNumber;
	float m_flLifeTimeLerpStart;
	float m_flLifeTimeLerpEnd;

	uint32 GetWrittenAttributes( void ) const
	{
		return PARTICLE_ATTRIBUTE_XYZ_MASK | PARTICLE_ATTRIBUTE_PREV_XYZ_MASK;
	}

	uint32 GetReadAttributes( void ) const
	{
		return PARTICLE_ATTRIBUTE_XYZ_MASK | PARTICLE_ATTRIBUTE_PREV_XYZ_MASK |
			PARTICLE_ATTRIBUTE_HITBOX_RELATIVE_XYZ_MASK | PARTICLE_ATTRIBUTE_HITBOX_INDEX_MASK |
			PARTICLE_ATTRIBUTE_LIFE_DURATION_MASK | PARTICLE_ATTRIBUTE_CREATION_TIME_MASK;
	}

	virtual uint64 GetReadControlPointMask() const
	{
		return (uint64)1 << m_nControlPointNumber;
	}

	virtual void InitParams( CParticleSystemDefinition *pDef, CDmxElement *pElement )
	{
		(void)pDef;
		(void)pElement;
		m_nControlPointNumber = clamp( m_nControlPointNumber, 0, MAX_PARTICLE_CONTROL_POINTS - 1 );
	}

	virtual void Operate( CParticleCollection *pParticles, float flOpStrength, void *pContext ) const;
};

DEFINE_PARTICLE_OPERATOR( C_OP_LerpToHitbox, "Movement Lerp to Hitbox", OPERATOR_GENERIC );

BEGIN_PARTICLE_OPERATOR_UNPACK( C_OP_LerpToHitbox )
	DMXELEMENT_UNPACK_FIELD( "control point number", "0", int, m_nControlPointNumber )
	DMXELEMENT_UNPACK_FIELD( "lifetime lerp start", "0", float, m_flLifeTimeLerpStart )
	DMXELEMENT_UNPACK_FIELD( "lifetime lerp end", "1", float, m_flLifeTimeLerpEnd )
END_PARTICLE_OPERATOR_UNPACK( C_OP_LerpToHitbox )

void C_OP_LerpToHitbox::Operate( CParticleCollection *pParticles, float flOpStrength, void *pContext ) const
{
	(void)pContext;
	if ( !pParticles || pParticles->m_nActiveParticles <= 0 || flOpStrength <= 0.f )
		return;

	pParticles->UpdateHitBoxInfo( m_nControlPointNumber );
	const CModelHitBoxesInfo &info = pParticles->m_ControlPointHitBoxes[ m_nControlPointNumber ];
	if ( info.m_nNumHitBoxes <= 0 || !info.m_pHitBoxes )
		return;

	// Position on Model Random stores 0..1 in the box, then scales the box by
	// the model scale before transforming. The cached mins are unscaled.
	float flModelScale = 1.f;
	if ( pParticles->m_ControlPoints[ m_nControlPointNumber ].m_pObject )
	{
		EHANDLE *phEnt = reinterpret_cast< EHANDLE * >( pParticles->m_ControlPoints[ m_nControlPointNumber ].m_pObject );
		C_BaseEntity *pEnt = phEnt ? phEnt->Get() : NULL;
		if ( pEnt && !pEnt->IsBrushModel() )
		{
			C_BaseAnimating *pAnim = pEnt->GetBaseAnimating();
			if ( pAnim )
				flModelScale = pAnim->GetModelScale();
		}
	}
	if ( flModelScale < 0.01f )
		flModelScale = 1.f;

	const float flNow = pParticles->m_flCurTime;
	const float flStart = m_flLifeTimeLerpStart;
	const float flEnd = m_flLifeTimeLerpEnd;

	for ( int i = 0; i < pParticles->m_nActiveParticles; ++i )
	{
		const float life = pParticles->GetFloatAttributeValue( PARTICLE_ATTRIBUTE_LIFE_DURATION, i );
		const float born = pParticles->GetFloatAttributeValue( PARTICLE_ATTRIBUTE_CREATION_TIME, i );
		float t = ( life > 0.001f ) ? ( flNow - born ) / life : 1.f;
		if ( t < 0.f )
			t = 0.f;
		else if ( t > 1.f )
			t = 1.f;

		float amt;
		if ( flEnd <= flStart )
			amt = ( t >= flEnd ) ? 1.f : 0.f;
		else if ( t <= flStart )
			amt = 0.f;
		else if ( t >= flEnd )
			amt = 1.f;
		else
			amt = ( t - flStart ) / ( flEnd - flStart );
		amt *= flOpStrength;
		if ( amt <= 0.f )
			continue;

		const int box = *pParticles->GetIntAttributePtr( PARTICLE_ATTRIBUTE_HITBOX_INDEX, i );
		if ( box < 0 || box >= info.m_nNumHitBoxes )
			continue;

		const ModelHitBoxInfo_t &hb = info.m_pHitBoxes[ box ];
		const Vector rel = pParticles->GetVectorAttributeValue( PARTICLE_ATTRIBUTE_HITBOX_RELATIVE_XYZ, i );
		Vector local;
		local.x = Lerp( rel.x, hb.m_vecBoxMins.x * flModelScale, hb.m_vecBoxMaxes.x * flModelScale );
		local.y = Lerp( rel.y, hb.m_vecBoxMins.y * flModelScale, hb.m_vecBoxMaxes.y * flModelScale );
		local.z = Lerp( rel.z, hb.m_vecBoxMins.z * flModelScale, hb.m_vecBoxMaxes.z * flModelScale );

		Vector world;
		VectorTransform( local, hb.m_Transform, world );

		float *pXYZ = pParticles->GetFloatAttributePtrForWrite( PARTICLE_ATTRIBUTE_XYZ, i );
		float *pPrev = pParticles->GetFloatAttributePtrForWrite( PARTICLE_ATTRIBUTE_PREV_XYZ, i );
		const Vector cur( pXYZ[0], pXYZ[4], pXYZ[8] );
		const Vector prev( pPrev[0], pPrev[4], pPrev[8] );
		const Vector delta = ( world - cur ) * amt;
		SetVectorAttribute( pXYZ, cur + delta );
		SetVectorAttribute( pPrev, prev + delta );
	}
}

void AddTFLerpToHitbox( void )
{
	static bool s_bAdded = false;
	if ( s_bAdded )
		return;
	s_bAdded = true;
	REGISTER_PARTICLE_OPERATOR( FUNCTION_OPERATOR, C_OP_LerpToHitbox );
}
