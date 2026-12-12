//========= Copyright Valve Corporation, All rights reserved. ============//
//
// TF2's particles library is built without USE_BLOBULATOR, so render_blobs
// was never registered. This installs that renderer.
//
// The surface is Portal 2's blobulator field (blobulator/light_bucket and
// implicit/userfunctions.cpp):
//   rSq = dist^2 * fieldScale^2 * (1 / (sqrt(2) * cutoff))^2
//   f   = 0.25 + rSq^2 - rSq
// summed over nearby particles, with the isosurface at the threshold that
// puts one particle's surface on its render radius. cube_width is the grid
// step. Sprites are only the fallback when the field does not cross.
//
//===========================================================================//
#include "cbase.h"
#include "particles/particles.h"
#include "materialsystem/imaterialsystem.h"
#include "materialsystem/imesh.h"
#include "tier1/strtools.h"

#include "tier0/memdbgon.h"

static ConVar r_render_blobs( "r_render_blobs", "1", FCVAR_ARCHIVE, "Draw particles that use the render_blobs renderer." );

class C_OP_RenderBlobs : public CParticleRenderOperatorInstance
{
	DECLARE_PARTICLE_OPERATOR( C_OP_RenderBlobs );

public:
	float m_cubeWidth;
	float m_cutoffRadius;
	float m_renderRadius;

	uint32 GetWrittenAttributes( void ) const
	{
		return 0;
	}

	uint32 GetReadAttributes( void ) const
	{
		return PARTICLE_ATTRIBUTE_XYZ_MASK | PARTICLE_ATTRIBUTE_RADIUS_MASK |
			PARTICLE_ATTRIBUTE_TINT_RGB_MASK | PARTICLE_ATTRIBUTE_ALPHA_MASK |
			PARTICLE_ATTRIBUTE_ROTATION_MASK | PARTICLE_ATTRIBUTE_YAW_MASK |
			PARTICLE_ATTRIBUTE_SEQUENCE_NUMBER_MASK;
	}

	virtual void Render( IMatRenderContext *pRenderContext, CParticleCollection *pParticles, void *pContext ) const;

	virtual bool IsBatchable() const
	{
		return false;
	}
};

DEFINE_PARTICLE_OPERATOR( C_OP_RenderBlobs, "render_blobs", OPERATOR_SINGLETON );

BEGIN_PARTICLE_RENDER_OPERATOR_UNPACK( C_OP_RenderBlobs )
	DMXELEMENT_UNPACK_FIELD( "cube_width", "1.0f", float, m_cubeWidth )
	DMXELEMENT_UNPACK_FIELD( "cutoff_radius", "3.3f", float, m_cutoffRadius )
	DMXELEMENT_UNPACK_FIELD( "render_radius", "1.3f", float, m_renderRadius )
END_PARTICLE_OPERATOR_UNPACK( C_OP_RenderBlobs )

static unsigned char BlobByte( float fl )
{
	if ( fl <= 0.f )
		return 0;
	// Remap writes 0-1. Color Random and a few operators write 0-255, and
	// treating those as "already 1" turns every chemical white.
	if ( fl > 1.f )
	{
		if ( fl >= 255.f )
			return 255;
		return (unsigned char)fl;
	}
	return (unsigned char)( fl * 255.f );
}

static const int s_edgeTable[256] =
{
	0, 265, 515, 778, 1030, 1295, 1541, 1804,
	2060, 2309, 2575, 2822, 3082, 3331, 3593, 3840,
	400, 153, 915, 666, 1430, 1183, 1941, 1692,
	2460, 2197, 2975, 2710, 3482, 3219, 3993, 3728,
	560, 825, 51, 314, 1590, 1855, 1077, 1340,
	2620, 2869, 2111, 2358, 3642, 3891, 3129, 3376,
	928, 681, 419, 170, 1958, 1711, 1445, 1196,
	2988, 2725, 2479, 2214, 4010, 3747, 3497, 3232,
	1120, 1385, 1635, 1898, 102, 367, 613, 876,
	3180, 3429, 3695, 3942, 2154, 2403, 2665, 2912,
	1520, 1273, 2035, 1786, 502, 255, 1013, 764,
	3580, 3317, 4095, 3830, 2554, 2291, 3065, 2800,
	1616, 1881, 1107, 1370, 598, 863, 85, 348,
	3676, 3925, 3167, 3414, 2650, 2899, 2137, 2384,
	1984, 1737, 1475, 1226, 966, 719, 453, 204,
	4044, 3781, 3535, 3270, 3018, 2755, 2505, 2240,
	2240, 2505, 2755, 3018, 3270, 3535, 3781, 4044,
	204, 453, 719, 966, 1226, 1475, 1737, 1984,
	2384, 2137, 2899, 2650, 3414, 3167, 3925, 3676,
	348, 85, 863, 598, 1370, 1107, 1881, 1616,
	2800, 3065, 2291, 2554, 3830, 4095, 3317, 3580,
	764, 1013, 255, 502, 1786, 2035, 1273, 1520,
	2912, 2665, 2403, 2154, 3942, 3695, 3429, 3180,
	876, 613, 367, 102, 1898, 1635, 1385, 1120,
	3232, 3497, 3747, 4010, 2214, 2479, 2725, 2988,
	1196, 1445, 1711, 1958, 170, 419, 681, 928,
	3376, 3129, 3891, 3642, 2358, 2111, 2869, 2620,
	1340, 1077, 1855, 1590, 314, 51, 825, 560,
	3728, 3993, 3219, 3482, 2710, 2975, 2197, 2460,
	1692, 1941, 1183, 1430, 666, 915, 153, 400,
	3840, 3593, 3331, 3082, 2822, 2575, 2309, 2060,
	1804, 1541, 1295, 1030, 778, 515, 265, 0,
};

static const int s_triTable[4096] =
{
	-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	0, 8, 3, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	0, 1, 9, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	1, 8, 3, 9, 8, 1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	1, 2, 10, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	0, 8, 3, 1, 2, 10, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	9, 2, 10, 0, 2, 9, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	2, 8, 3, 2, 10, 8, 10, 9, 8, -1, -1, -1, -1, -1, -1, -1,
	3, 11, 2, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	0, 11, 2, 8, 11, 0, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	1, 9, 0, 2, 3, 11, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	1, 11, 2, 1, 9, 11, 9, 8, 11, -1, -1, -1, -1, -1, -1, -1,
	3, 10, 1, 11, 10, 3, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	0, 10, 1, 0, 8, 10, 8, 11, 10, -1, -1, -1, -1, -1, -1, -1,
	3, 9, 0, 3, 11, 9, 11, 10, 9, -1, -1, -1, -1, -1, -1, -1,
	9, 8, 10, 10, 8, 11, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	4, 7, 8, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	4, 3, 0, 7, 3, 4, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	0, 1, 9, 8, 4, 7, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	4, 1, 9, 4, 7, 1, 7, 3, 1, -1, -1, -1, -1, -1, -1, -1,
	1, 2, 10, 8, 4, 7, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	3, 4, 7, 3, 0, 4, 1, 2, 10, -1, -1, -1, -1, -1, -1, -1,
	9, 2, 10, 9, 0, 2, 8, 4, 7, -1, -1, -1, -1, -1, -1, -1,
	2, 10, 9, 2, 9, 7, 2, 7, 3, 7, 9, 4, -1, -1, -1, -1,
	8, 4, 7, 3, 11, 2, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	11, 4, 7, 11, 2, 4, 2, 0, 4, -1, -1, -1, -1, -1, -1, -1,
	9, 0, 1, 8, 4, 7, 2, 3, 11, -1, -1, -1, -1, -1, -1, -1,
	4, 7, 11, 9, 4, 11, 9, 11, 2, 9, 2, 1, -1, -1, -1, -1,
	3, 10, 1, 3, 11, 10, 7, 8, 4, -1, -1, -1, -1, -1, -1, -1,
	1, 11, 10, 1, 4, 11, 1, 0, 4, 7, 11, 4, -1, -1, -1, -1,
	4, 7, 8, 9, 0, 11, 9, 11, 10, 11, 0, 3, -1, -1, -1, -1,
	4, 7, 11, 4, 11, 9, 9, 11, 10, -1, -1, -1, -1, -1, -1, -1,
	9, 5, 4, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	9, 5, 4, 0, 8, 3, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	0, 5, 4, 1, 5, 0, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	8, 5, 4, 8, 3, 5, 3, 1, 5, -1, -1, -1, -1, -1, -1, -1,
	1, 2, 10, 9, 5, 4, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	3, 0, 8, 1, 2, 10, 4, 9, 5, -1, -1, -1, -1, -1, -1, -1,
	5, 2, 10, 5, 4, 2, 4, 0, 2, -1, -1, -1, -1, -1, -1, -1,
	2, 10, 5, 3, 2, 5, 3, 5, 4, 3, 4, 8, -1, -1, -1, -1,
	9, 5, 4, 2, 3, 11, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	0, 11, 2, 0, 8, 11, 4, 9, 5, -1, -1, -1, -1, -1, -1, -1,
	0, 5, 4, 0, 1, 5, 2, 3, 11, -1, -1, -1, -1, -1, -1, -1,
	2, 1, 5, 2, 5, 8, 2, 8, 11, 4, 8, 5, -1, -1, -1, -1,
	10, 3, 11, 10, 1, 3, 9, 5, 4, -1, -1, -1, -1, -1, -1, -1,
	4, 9, 5, 0, 8, 1, 8, 10, 1, 8, 11, 10, -1, -1, -1, -1,
	5, 4, 0, 5, 0, 11, 5, 11, 10, 11, 0, 3, -1, -1, -1, -1,
	5, 4, 8, 5, 8, 10, 10, 8, 11, -1, -1, -1, -1, -1, -1, -1,
	9, 7, 8, 5, 7, 9, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	9, 3, 0, 9, 5, 3, 5, 7, 3, -1, -1, -1, -1, -1, -1, -1,
	0, 7, 8, 0, 1, 7, 1, 5, 7, -1, -1, -1, -1, -1, -1, -1,
	1, 5, 3, 3, 5, 7, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	9, 7, 8, 9, 5, 7, 10, 1, 2, -1, -1, -1, -1, -1, -1, -1,
	10, 1, 2, 9, 5, 0, 5, 3, 0, 5, 7, 3, -1, -1, -1, -1,
	8, 0, 2, 8, 2, 5, 8, 5, 7, 10, 5, 2, -1, -1, -1, -1,
	2, 10, 5, 2, 5, 3, 3, 5, 7, -1, -1, -1, -1, -1, -1, -1,
	7, 9, 5, 7, 8, 9, 3, 11, 2, -1, -1, -1, -1, -1, -1, -1,
	9, 5, 7, 9, 7, 2, 9, 2, 0, 2, 7, 11, -1, -1, -1, -1,
	2, 3, 11, 0, 1, 8, 1, 7, 8, 1, 5, 7, -1, -1, -1, -1,
	11, 2, 1, 11, 1, 7, 7, 1, 5, -1, -1, -1, -1, -1, -1, -1,
	9, 5, 8, 8, 5, 7, 10, 1, 3, 10, 3, 11, -1, -1, -1, -1,
	5, 7, 0, 5, 0, 9, 7, 11, 0, 1, 0, 10, 11, 10, 0, -1,
	11, 10, 0, 11, 0, 3, 10, 5, 0, 8, 0, 7, 5, 7, 0, -1,
	11, 10, 5, 7, 11, 5, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	10, 6, 5, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	0, 8, 3, 5, 10, 6, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	9, 0, 1, 5, 10, 6, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	1, 8, 3, 1, 9, 8, 5, 10, 6, -1, -1, -1, -1, -1, -1, -1,
	1, 6, 5, 2, 6, 1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	1, 6, 5, 1, 2, 6, 3, 0, 8, -1, -1, -1, -1, -1, -1, -1,
	9, 6, 5, 9, 0, 6, 0, 2, 6, -1, -1, -1, -1, -1, -1, -1,
	5, 9, 8, 5, 8, 2, 5, 2, 6, 3, 2, 8, -1, -1, -1, -1,
	2, 3, 11, 10, 6, 5, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	11, 0, 8, 11, 2, 0, 10, 6, 5, -1, -1, -1, -1, -1, -1, -1,
	0, 1, 9, 2, 3, 11, 5, 10, 6, -1, -1, -1, -1, -1, -1, -1,
	5, 10, 6, 1, 9, 2, 9, 11, 2, 9, 8, 11, -1, -1, -1, -1,
	6, 3, 11, 6, 5, 3, 5, 1, 3, -1, -1, -1, -1, -1, -1, -1,
	0, 8, 11, 0, 11, 5, 0, 5, 1, 5, 11, 6, -1, -1, -1, -1,
	3, 11, 6, 0, 3, 6, 0, 6, 5, 0, 5, 9, -1, -1, -1, -1,
	6, 5, 9, 6, 9, 11, 11, 9, 8, -1, -1, -1, -1, -1, -1, -1,
	5, 10, 6, 4, 7, 8, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	4, 3, 0, 4, 7, 3, 6, 5, 10, -1, -1, -1, -1, -1, -1, -1,
	1, 9, 0, 5, 10, 6, 8, 4, 7, -1, -1, -1, -1, -1, -1, -1,
	10, 6, 5, 1, 9, 7, 1, 7, 3, 7, 9, 4, -1, -1, -1, -1,
	6, 1, 2, 6, 5, 1, 4, 7, 8, -1, -1, -1, -1, -1, -1, -1,
	1, 2, 5, 5, 2, 6, 3, 0, 4, 3, 4, 7, -1, -1, -1, -1,
	8, 4, 7, 9, 0, 5, 0, 6, 5, 0, 2, 6, -1, -1, -1, -1,
	7, 3, 9, 7, 9, 4, 3, 2, 9, 5, 9, 6, 2, 6, 9, -1,
	3, 11, 2, 7, 8, 4, 10, 6, 5, -1, -1, -1, -1, -1, -1, -1,
	5, 10, 6, 4, 7, 2, 4, 2, 0, 2, 7, 11, -1, -1, -1, -1,
	0, 1, 9, 4, 7, 8, 2, 3, 11, 5, 10, 6, -1, -1, -1, -1,
	9, 2, 1, 9, 11, 2, 9, 4, 11, 7, 11, 4, 5, 10, 6, -1,
	8, 4, 7, 3, 11, 5, 3, 5, 1, 5, 11, 6, -1, -1, -1, -1,
	5, 1, 11, 5, 11, 6, 1, 0, 11, 7, 11, 4, 0, 4, 11, -1,
	0, 5, 9, 0, 6, 5, 0, 3, 6, 11, 6, 3, 8, 4, 7, -1,
	6, 5, 9, 6, 9, 11, 4, 7, 9, 7, 11, 9, -1, -1, -1, -1,
	10, 4, 9, 6, 4, 10, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	4, 10, 6, 4, 9, 10, 0, 8, 3, -1, -1, -1, -1, -1, -1, -1,
	10, 0, 1, 10, 6, 0, 6, 4, 0, -1, -1, -1, -1, -1, -1, -1,
	8, 3, 1, 8, 1, 6, 8, 6, 4, 6, 1, 10, -1, -1, -1, -1,
	1, 4, 9, 1, 2, 4, 2, 6, 4, -1, -1, -1, -1, -1, -1, -1,
	3, 0, 8, 1, 2, 9, 2, 4, 9, 2, 6, 4, -1, -1, -1, -1,
	0, 2, 4, 4, 2, 6, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	8, 3, 2, 8, 2, 4, 4, 2, 6, -1, -1, -1, -1, -1, -1, -1,
	10, 4, 9, 10, 6, 4, 11, 2, 3, -1, -1, -1, -1, -1, -1, -1,
	0, 8, 2, 2, 8, 11, 4, 9, 10, 4, 10, 6, -1, -1, -1, -1,
	3, 11, 2, 0, 1, 6, 0, 6, 4, 6, 1, 10, -1, -1, -1, -1,
	6, 4, 1, 6, 1, 10, 4, 8, 1, 2, 1, 11, 8, 11, 1, -1,
	9, 6, 4, 9, 3, 6, 9, 1, 3, 11, 6, 3, -1, -1, -1, -1,
	8, 11, 1, 8, 1, 0, 11, 6, 1, 9, 1, 4, 6, 4, 1, -1,
	3, 11, 6, 3, 6, 0, 0, 6, 4, -1, -1, -1, -1, -1, -1, -1,
	6, 4, 8, 11, 6, 8, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	7, 10, 6, 7, 8, 10, 8, 9, 10, -1, -1, -1, -1, -1, -1, -1,
	0, 7, 3, 0, 10, 7, 0, 9, 10, 6, 7, 10, -1, -1, -1, -1,
	10, 6, 7, 1, 10, 7, 1, 7, 8, 1, 8, 0, -1, -1, -1, -1,
	10, 6, 7, 10, 7, 1, 1, 7, 3, -1, -1, -1, -1, -1, -1, -1,
	1, 2, 6, 1, 6, 8, 1, 8, 9, 8, 6, 7, -1, -1, -1, -1,
	2, 6, 9, 2, 9, 1, 6, 7, 9, 0, 9, 3, 7, 3, 9, -1,
	7, 8, 0, 7, 0, 6, 6, 0, 2, -1, -1, -1, -1, -1, -1, -1,
	7, 3, 2, 6, 7, 2, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	2, 3, 11, 10, 6, 8, 10, 8, 9, 8, 6, 7, -1, -1, -1, -1,
	2, 0, 7, 2, 7, 11, 0, 9, 7, 6, 7, 10, 9, 10, 7, -1,
	1, 8, 0, 1, 7, 8, 1, 10, 7, 6, 7, 10, 2, 3, 11, -1,
	11, 2, 1, 11, 1, 7, 10, 6, 1, 6, 7, 1, -1, -1, -1, -1,
	8, 9, 6, 8, 6, 7, 9, 1, 6, 11, 6, 3, 1, 3, 6, -1,
	0, 9, 1, 11, 6, 7, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	7, 8, 0, 7, 0, 6, 3, 11, 0, 11, 6, 0, -1, -1, -1, -1,
	7, 11, 6, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	7, 6, 11, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	3, 0, 8, 11, 7, 6, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	0, 1, 9, 11, 7, 6, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	8, 1, 9, 8, 3, 1, 11, 7, 6, -1, -1, -1, -1, -1, -1, -1,
	10, 1, 2, 6, 11, 7, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	1, 2, 10, 3, 0, 8, 6, 11, 7, -1, -1, -1, -1, -1, -1, -1,
	2, 9, 0, 2, 10, 9, 6, 11, 7, -1, -1, -1, -1, -1, -1, -1,
	6, 11, 7, 2, 10, 3, 10, 8, 3, 10, 9, 8, -1, -1, -1, -1,
	7, 2, 3, 6, 2, 7, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	7, 0, 8, 7, 6, 0, 6, 2, 0, -1, -1, -1, -1, -1, -1, -1,
	2, 7, 6, 2, 3, 7, 0, 1, 9, -1, -1, -1, -1, -1, -1, -1,
	1, 6, 2, 1, 8, 6, 1, 9, 8, 8, 7, 6, -1, -1, -1, -1,
	10, 7, 6, 10, 1, 7, 1, 3, 7, -1, -1, -1, -1, -1, -1, -1,
	10, 7, 6, 1, 7, 10, 1, 8, 7, 1, 0, 8, -1, -1, -1, -1,
	0, 3, 7, 0, 7, 10, 0, 10, 9, 6, 10, 7, -1, -1, -1, -1,
	7, 6, 10, 7, 10, 8, 8, 10, 9, -1, -1, -1, -1, -1, -1, -1,
	6, 8, 4, 11, 8, 6, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	3, 6, 11, 3, 0, 6, 0, 4, 6, -1, -1, -1, -1, -1, -1, -1,
	8, 6, 11, 8, 4, 6, 9, 0, 1, -1, -1, -1, -1, -1, -1, -1,
	9, 4, 6, 9, 6, 3, 9, 3, 1, 11, 3, 6, -1, -1, -1, -1,
	6, 8, 4, 6, 11, 8, 2, 10, 1, -1, -1, -1, -1, -1, -1, -1,
	1, 2, 10, 3, 0, 11, 0, 6, 11, 0, 4, 6, -1, -1, -1, -1,
	4, 11, 8, 4, 6, 11, 0, 2, 9, 2, 10, 9, -1, -1, -1, -1,
	10, 9, 3, 10, 3, 2, 9, 4, 3, 11, 3, 6, 4, 6, 3, -1,
	8, 2, 3, 8, 4, 2, 4, 6, 2, -1, -1, -1, -1, -1, -1, -1,
	0, 4, 2, 4, 6, 2, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	1, 9, 0, 2, 3, 4, 2, 4, 6, 4, 3, 8, -1, -1, -1, -1,
	1, 9, 4, 1, 4, 2, 2, 4, 6, -1, -1, -1, -1, -1, -1, -1,
	8, 1, 3, 8, 6, 1, 8, 4, 6, 6, 10, 1, -1, -1, -1, -1,
	10, 1, 0, 10, 0, 6, 6, 0, 4, -1, -1, -1, -1, -1, -1, -1,
	4, 6, 3, 4, 3, 8, 6, 10, 3, 0, 3, 9, 10, 9, 3, -1,
	10, 9, 4, 6, 10, 4, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	4, 9, 5, 7, 6, 11, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	0, 8, 3, 4, 9, 5, 11, 7, 6, -1, -1, -1, -1, -1, -1, -1,
	5, 0, 1, 5, 4, 0, 7, 6, 11, -1, -1, -1, -1, -1, -1, -1,
	11, 7, 6, 8, 3, 4, 3, 5, 4, 3, 1, 5, -1, -1, -1, -1,
	9, 5, 4, 10, 1, 2, 7, 6, 11, -1, -1, -1, -1, -1, -1, -1,
	6, 11, 7, 1, 2, 10, 0, 8, 3, 4, 9, 5, -1, -1, -1, -1,
	7, 6, 11, 5, 4, 10, 4, 2, 10, 4, 0, 2, -1, -1, -1, -1,
	3, 4, 8, 3, 5, 4, 3, 2, 5, 10, 5, 2, 11, 7, 6, -1,
	7, 2, 3, 7, 6, 2, 5, 4, 9, -1, -1, -1, -1, -1, -1, -1,
	9, 5, 4, 0, 8, 6, 0, 6, 2, 6, 8, 7, -1, -1, -1, -1,
	3, 6, 2, 3, 7, 6, 1, 5, 0, 5, 4, 0, -1, -1, -1, -1,
	6, 2, 8, 6, 8, 7, 2, 1, 8, 4, 8, 5, 1, 5, 8, -1,
	9, 5, 4, 10, 1, 6, 1, 7, 6, 1, 3, 7, -1, -1, -1, -1,
	1, 6, 10, 1, 7, 6, 1, 0, 7, 8, 7, 0, 9, 5, 4, -1,
	4, 0, 10, 4, 10, 5, 0, 3, 10, 6, 10, 7, 3, 7, 10, -1,
	7, 6, 10, 7, 10, 8, 5, 4, 10, 4, 8, 10, -1, -1, -1, -1,
	6, 9, 5, 6, 11, 9, 11, 8, 9, -1, -1, -1, -1, -1, -1, -1,
	3, 6, 11, 0, 6, 3, 0, 5, 6, 0, 9, 5, -1, -1, -1, -1,
	0, 11, 8, 0, 5, 11, 0, 1, 5, 5, 6, 11, -1, -1, -1, -1,
	6, 11, 3, 6, 3, 5, 5, 3, 1, -1, -1, -1, -1, -1, -1, -1,
	1, 2, 10, 9, 5, 11, 9, 11, 8, 11, 5, 6, -1, -1, -1, -1,
	0, 11, 3, 0, 6, 11, 0, 9, 6, 5, 6, 9, 1, 2, 10, -1,
	11, 8, 5, 11, 5, 6, 8, 0, 5, 10, 5, 2, 0, 2, 5, -1,
	6, 11, 3, 6, 3, 5, 2, 10, 3, 10, 5, 3, -1, -1, -1, -1,
	5, 8, 9, 5, 2, 8, 5, 6, 2, 3, 8, 2, -1, -1, -1, -1,
	9, 5, 6, 9, 6, 0, 0, 6, 2, -1, -1, -1, -1, -1, -1, -1,
	1, 5, 8, 1, 8, 0, 5, 6, 8, 3, 8, 2, 6, 2, 8, -1,
	1, 5, 6, 2, 1, 6, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	1, 3, 6, 1, 6, 10, 3, 8, 6, 5, 6, 9, 8, 9, 6, -1,
	10, 1, 0, 10, 0, 6, 9, 5, 0, 5, 6, 0, -1, -1, -1, -1,
	0, 3, 8, 5, 6, 10, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	10, 5, 6, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	11, 5, 10, 7, 5, 11, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	11, 5, 10, 11, 7, 5, 8, 3, 0, -1, -1, -1, -1, -1, -1, -1,
	5, 11, 7, 5, 10, 11, 1, 9, 0, -1, -1, -1, -1, -1, -1, -1,
	10, 7, 5, 10, 11, 7, 9, 8, 1, 8, 3, 1, -1, -1, -1, -1,
	11, 1, 2, 11, 7, 1, 7, 5, 1, -1, -1, -1, -1, -1, -1, -1,
	0, 8, 3, 1, 2, 7, 1, 7, 5, 7, 2, 11, -1, -1, -1, -1,
	9, 7, 5, 9, 2, 7, 9, 0, 2, 2, 11, 7, -1, -1, -1, -1,
	7, 5, 2, 7, 2, 11, 5, 9, 2, 3, 2, 8, 9, 8, 2, -1,
	2, 5, 10, 2, 3, 5, 3, 7, 5, -1, -1, -1, -1, -1, -1, -1,
	8, 2, 0, 8, 5, 2, 8, 7, 5, 10, 2, 5, -1, -1, -1, -1,
	9, 0, 1, 5, 10, 3, 5, 3, 7, 3, 10, 2, -1, -1, -1, -1,
	9, 8, 2, 9, 2, 1, 8, 7, 2, 10, 2, 5, 7, 5, 2, -1,
	1, 3, 5, 3, 7, 5, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	0, 8, 7, 0, 7, 1, 1, 7, 5, -1, -1, -1, -1, -1, -1, -1,
	9, 0, 3, 9, 3, 5, 5, 3, 7, -1, -1, -1, -1, -1, -1, -1,
	9, 8, 7, 5, 9, 7, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	5, 8, 4, 5, 10, 8, 10, 11, 8, -1, -1, -1, -1, -1, -1, -1,
	5, 0, 4, 5, 11, 0, 5, 10, 11, 11, 3, 0, -1, -1, -1, -1,
	0, 1, 9, 8, 4, 10, 8, 10, 11, 10, 4, 5, -1, -1, -1, -1,
	10, 11, 4, 10, 4, 5, 11, 3, 4, 9, 4, 1, 3, 1, 4, -1,
	2, 5, 1, 2, 8, 5, 2, 11, 8, 4, 5, 8, -1, -1, -1, -1,
	0, 4, 11, 0, 11, 3, 4, 5, 11, 2, 11, 1, 5, 1, 11, -1,
	0, 2, 5, 0, 5, 9, 2, 11, 5, 4, 5, 8, 11, 8, 5, -1,
	9, 4, 5, 2, 11, 3, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	2, 5, 10, 3, 5, 2, 3, 4, 5, 3, 8, 4, -1, -1, -1, -1,
	5, 10, 2, 5, 2, 4, 4, 2, 0, -1, -1, -1, -1, -1, -1, -1,
	3, 10, 2, 3, 5, 10, 3, 8, 5, 4, 5, 8, 0, 1, 9, -1,
	5, 10, 2, 5, 2, 4, 1, 9, 2, 9, 4, 2, -1, -1, -1, -1,
	8, 4, 5, 8, 5, 3, 3, 5, 1, -1, -1, -1, -1, -1, -1, -1,
	0, 4, 5, 1, 0, 5, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	8, 4, 5, 8, 5, 3, 9, 0, 5, 0, 3, 5, -1, -1, -1, -1,
	9, 4, 5, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	4, 11, 7, 4, 9, 11, 9, 10, 11, -1, -1, -1, -1, -1, -1, -1,
	0, 8, 3, 4, 9, 7, 9, 11, 7, 9, 10, 11, -1, -1, -1, -1,
	1, 10, 11, 1, 11, 4, 1, 4, 0, 7, 4, 11, -1, -1, -1, -1,
	3, 1, 4, 3, 4, 8, 1, 10, 4, 7, 4, 11, 10, 11, 4, -1,
	4, 11, 7, 9, 11, 4, 9, 2, 11, 9, 1, 2, -1, -1, -1, -1,
	9, 7, 4, 9, 11, 7, 9, 1, 11, 2, 11, 1, 0, 8, 3, -1,
	11, 7, 4, 11, 4, 2, 2, 4, 0, -1, -1, -1, -1, -1, -1, -1,
	11, 7, 4, 11, 4, 2, 8, 3, 4, 3, 2, 4, -1, -1, -1, -1,
	2, 9, 10, 2, 7, 9, 2, 3, 7, 7, 4, 9, -1, -1, -1, -1,
	9, 10, 7, 9, 7, 4, 10, 2, 7, 8, 7, 0, 2, 0, 7, -1,
	3, 7, 10, 3, 10, 2, 7, 4, 10, 1, 10, 0, 4, 0, 10, -1,
	1, 10, 2, 8, 7, 4, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	4, 9, 1, 4, 1, 7, 7, 1, 3, -1, -1, -1, -1, -1, -1, -1,
	4, 9, 1, 4, 1, 7, 0, 8, 1, 8, 7, 1, -1, -1, -1, -1,
	4, 0, 3, 7, 4, 3, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	4, 8, 7, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	9, 10, 8, 10, 11, 8, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	3, 0, 9, 3, 9, 11, 11, 9, 10, -1, -1, -1, -1, -1, -1, -1,
	0, 1, 10, 0, 10, 8, 8, 10, 11, -1, -1, -1, -1, -1, -1, -1,
	3, 1, 10, 11, 3, 10, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	1, 2, 11, 1, 11, 9, 9, 11, 8, -1, -1, -1, -1, -1, -1, -1,
	3, 0, 9, 3, 9, 11, 1, 2, 9, 2, 11, 9, -1, -1, -1, -1,
	0, 2, 11, 8, 0, 11, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	3, 2, 11, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	2, 3, 8, 2, 8, 10, 10, 8, 9, -1, -1, -1, -1, -1, -1, -1,
	9, 10, 2, 0, 9, 2, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	2, 3, 8, 2, 8, 10, 0, 1, 8, 1, 10, 8, -1, -1, -1, -1,
	1, 10, 2, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	1, 3, 8, 9, 1, 8, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	0, 9, 1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	0, 3, 8, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
	-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1,
};
static const int s_cornerBit[8] = { 1, 2, 8, 4, 16, 32, 128, 64 };
static const int s_cornerOfs[8][3] =
{
	{ 0, 0, 0 }, { 1, 0, 0 }, { 0, 1, 0 }, { 1, 1, 0 },
	{ 0, 0, 1 }, { 1, 0, 1 }, { 0, 1, 1 }, { 1, 1, 1 },
};
static const int s_edgeA[12] = { 0, 1, 2, 0, 4, 5, 6, 4, 0, 1, 3, 2 };
static const int s_edgeB[12] = { 1, 3, 3, 2, 5, 7, 7, 6, 4, 5, 7, 6 };

static const int kBlobMax = 96;
static const int kGrid = 22;

struct BlobIn_t
{
	Vector p;
	float surf;
	unsigned char c[4];
};

struct BlobVert_t
{
	Vector p;
	Vector n;
	unsigned char c[4];
};

static BlobIn_t s_blobIn[kBlobMax];
static int s_nBlobIn;
static float s_renderR;
static float s_cutoffR;
static float s_threshold;
static float s_scalerSq;
static float s_field[kGrid][kGrid][kGrid];
static unsigned char s_fieldC[kGrid][kGrid][kGrid][3];
static BlobVert_t s_blobVerts[8000];
static int s_nBlobVerts;

static float BlobContrib( const BlobIn_t &b, const Vector &at, float &outW, int &outR, int &outG, int &outB )
{
	outW = 0.f;
	Vector d = at - b.p;
	const float dist2 = d.LengthSqr();
	const float k = ( b.surf > 0.05f ) ? ( s_renderR / b.surf ) : 1.f;
	const float scaled = dist2 * k * k;
	if ( scaled > s_cutoffR * s_cutoffR )
		return 0.f;
	const float rSq = scaled * s_scalerSq;
	const float f = 0.25f + rSq * rSq - rSq;
	if ( f > 0.f )
	{
		outW = f;
		outR = b.c[0];
		outG = b.c[1];
		outB = b.c[2];
	}
	return f;
}

static float BlobFieldAt( const Vector &at, unsigned char *rgb )
{
	float sum = 0.f;
	float wr = 0.f, wg = 0.f, wb = 0.f, wsum = 0.f;
	for ( int i = 0; i < s_nBlobIn; ++i )
	{
		float w;
		int r, g, b;
		sum += BlobContrib( s_blobIn[i], at, w, r, g, b );
		if ( w > 0.f )
		{
			wr += w * r;
			wg += w * g;
			wb += w * b;
			wsum += w;
		}
	}
	if ( rgb )
	{
		if ( wsum > 0.001f )
		{
			rgb[0] = (unsigned char)clamp( (int)( wr / wsum ), 0, 255 );
			rgb[1] = (unsigned char)clamp( (int)( wg / wsum ), 0, 255 );
			rgb[2] = (unsigned char)clamp( (int)( wb / wsum ), 0, 255 );
		}
		else
		{
			rgb[0] = rgb[1] = rgb[2] = 255;
		}
	}
	return sum;
}

static void BlobPushVert( const Vector &p, const Vector &n, const unsigned char *c )
{
	if ( s_nBlobVerts >= (int)ARRAYSIZE( s_blobVerts ) )
		return;
	BlobVert_t &v = s_blobVerts[s_nBlobVerts++];
	v.p = p;
	v.n = n;
	v.c[0] = c[0];
	v.c[1] = c[1];
	v.c[2] = c[2];
	v.c[3] = 230;
}

static Vector BlobNormal( const Vector &at, float step )
{
	const float e = step * 0.45f;
	const float dx = BlobFieldAt( at + Vector( e, 0, 0 ), NULL ) - BlobFieldAt( at - Vector( e, 0, 0 ), NULL );
	const float dy = BlobFieldAt( at + Vector( 0, e, 0 ), NULL ) - BlobFieldAt( at - Vector( 0, e, 0 ), NULL );
	const float dz = BlobFieldAt( at + Vector( 0, 0, e ), NULL ) - BlobFieldAt( at - Vector( 0, 0, e ), NULL );
	// Field is higher inside. The coat faces out.
	Vector g( -dx, -dy, -dz );
	if ( g.NormalizeInPlace() < 0.001f )
		g.Init( 0.f, 0.f, 1.f );
	return g;
}

static int BlobBuildSurface( const Vector &origin, float step )
{
	s_nBlobVerts = 0;
	const int n = kGrid;
	Vector cornerPos[8];
	float cornerF[8];
	unsigned char cornerC[8][3];

	for ( int z = 0; z < n - 1 && s_nBlobVerts < (int)ARRAYSIZE( s_blobVerts ) - 15; ++z )
	{
		for ( int y = 0; y < n - 1 && s_nBlobVerts < (int)ARRAYSIZE( s_blobVerts ) - 15; ++y )
		{
			for ( int x = 0; x < n - 1 && s_nBlobVerts < (int)ARRAYSIZE( s_blobVerts ) - 15; ++x )
			{
				int cube = 0;
				for ( int c = 0; c < 8; ++c )
				{
					const int cx = x + s_cornerOfs[c][0];
					const int cy = y + s_cornerOfs[c][1];
					const int cz = z + s_cornerOfs[c][2];
					cornerF[c] = s_field[cx][cy][cz];
					cornerC[c][0] = s_fieldC[cx][cy][cz][0];
					cornerC[c][1] = s_fieldC[cx][cy][cz][1];
					cornerC[c][2] = s_fieldC[cx][cy][cz][2];
					cornerPos[c] = origin + Vector( cx * step, cy * step, cz * step );
					if ( cornerF[c] < s_threshold )
						cube |= s_cornerBit[c];
				}
				const int bits = s_edgeTable[cube];
				if ( !bits )
					continue;

				Vector epos[12];
				unsigned char ecol[12][3];
				bool eok[12];
				memset( eok, 0, sizeof( eok ) );
				for ( int e = 0; e < 12; ++e )
				{
					if ( ( bits & ( 1 << e ) ) == 0 )
						continue;
					const int a = s_edgeA[e];
					const int b = s_edgeB[e];
					float fa = cornerF[a];
					float fb = cornerF[b];
					float denom = fb - fa;
					float t = ( fabsf( denom ) > 1.0e-6f ) ? ( s_threshold - fa ) / denom : 0.5f;
					if ( t < 0.f )
						t = 0.f;
					if ( t > 1.f )
						t = 1.f;
					epos[e] = cornerPos[a] + ( cornerPos[b] - cornerPos[a] ) * t;
					for ( int k = 0; k < 3; ++k )
						ecol[e][k] = (unsigned char)( cornerC[a][k] + ( cornerC[b][k] - cornerC[a][k] ) * t );
					eok[e] = true;
				}

				const int row = cube * 16;
				for ( int i = 0; i < 16 && s_triTable[row + i] >= 0; i += 3 )
				{
					const int i0 = s_triTable[row + i];
					const int i1 = s_triTable[row + i + 1];
					const int i2 = s_triTable[row + i + 2];
					if ( i0 < 0 || i1 < 0 || i2 < 0 || !eok[i0] || !eok[i1] || !eok[i2] )
						break;
					Vector nrm = BlobNormal( ( epos[i0] + epos[i1] + epos[i2] ) * ( 1.f / 3.f ), step );
					BlobPushVert( epos[i0], nrm, ecol[i0] );
					BlobPushVert( epos[i1], nrm, ecol[i1] );
					BlobPushVert( epos[i2], nrm, ecol[i2] );
				}
			}
		}
	}
	return s_nBlobVerts / 3;
}

static void BlobSheetUV( int sequence, float &u0, float &v0, float &u1, float &v1 )
{
	static const float s_cell[4][4] =
	{
		{ 0.00390625f, 0.00390625f, 0.49609375f, 0.49609375f },
		{ 0.50390625f, 0.00390625f, 0.99609375f, 0.49609375f },
		{ 0.00390625f, 0.50390625f, 0.49609375f, 0.99609375f },
		{ 0.50390625f, 0.50390625f, 0.99609375f, 0.99609375f },
	};
	const int cell = sequence & 3;
	u0 = s_cell[cell][0];
	v0 = s_cell[cell][1];
	u1 = s_cell[cell][2];
	v1 = s_cell[cell][3];
}

static void BlobDrawSprites( IMatRenderContext *pRenderContext, CParticleCollection *pParticles, IMaterial *pMaterial, const ParticleRenderData_t *pSortList, int nParticles, bool bBlobSheet )
{
	size_t xyzStride = 0, rgbStride = 0, rotStride = 0, yawStride = 0, seqStride = 0;
	const fltx4 *xyz = pParticles->GetM128AttributePtr( PARTICLE_ATTRIBUTE_XYZ, &xyzStride );
	const fltx4 *rgb = pParticles->GetM128AttributePtr( PARTICLE_ATTRIBUTE_TINT_RGB, &rgbStride );
	const fltx4 *rot = pParticles->GetM128AttributePtr( PARTICLE_ATTRIBUTE_ROTATION, &rotStride );
	const fltx4 *yaw = pParticles->GetM128AttributePtr( PARTICLE_ATTRIBUTE_YAW, &yawStride );
	const fltx4 *seq = pParticles->GetM128AttributePtr( PARTICLE_ATTRIBUTE_SEQUENCE_NUMBER, &seqStride );

	Vector camForward, camRight, camUp;
	pRenderContext->GetWorldSpaceCameraVectors( &camForward, &camRight, &camUp );
	(void)camForward;

	if ( pMaterial->IsSpriteCard() )
	{
		const int nBatch = 64;
		while ( nParticles > 0 )
		{
			const int nDraw = MIN( nParticles, nBatch );
			nParticles -= nDraw;
			IMesh *pMesh = pRenderContext->GetDynamicMesh( true );
			CMeshBuilder mb;
			mb.Begin( pMesh, MATERIAL_TRIANGLES, nDraw * 4, nDraw * 6 );
			int vertex = 0;
			const bool bSecond = mb.TextureCoordinateSize( 4 ) > 0;
			for ( int i = 0; i < nDraw; ++i )
			{
				const ParticleRenderData_t *pRender = --pSortList;
				const int hParticle = pRender->m_nIndex;
				const int nGroup = hParticle / 4;
				const int nOffset = hParticle & 3;
				const int xyzIndex = nGroup * (int)xyzStride;
				const float x = SubFloat( xyz[xyzIndex], nOffset );
				const float y = SubFloat( xyz[xyzIndex + 1], nOffset );
				const float z = SubFloat( xyz[xyzIndex + 2], nOffset );
				const int rgbIndex = nGroup * (int)rgbStride;
				const unsigned char rc = BlobByte( SubFloat( rgb[rgbIndex], nOffset ) );
				const unsigned char gc = BlobByte( SubFloat( rgb[rgbIndex + 1], nOffset ) );
				const unsigned char bc = BlobByte( SubFloat( rgb[rgbIndex + 2], nOffset ) );
				const unsigned char ac = pRender->m_nAlpha;
				float rad = pRender->m_flRadius;
				if ( !( rad > 0.5f ) )
					rad = s_renderR > 0.5f ? s_renderR : 8.f;
				const float flRot = SubFloat( rot[nGroup * (int)rotStride], nOffset );
				const float flYaw = SubFloat( yaw[nGroup * (int)yawStride], nOffset );
				const int sequence = (int)SubFloat( seq[nGroup * (int)seqStride], nOffset );
				float u0 = 0.f, v0 = 0.f, u1 = 1.f, v1 = 1.f;
				if ( bBlobSheet )
					BlobSheetUV( sequence, u0, v0, u1, v1 );
				static const float s_corner[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
				for ( int c = 0; c < 4; ++c )
				{
					mb.Position3f( x, y, z );
					mb.Color4ub( rc, gc, bc, ac );
					mb.TexCoord4f( 0, u0, v0, u1, v1 );
					mb.TexCoord4f( 1, 0.f, 0.f, 0.f, 0.f );
					mb.TexCoord4f( 2, 0.f, flRot, rad, flYaw );
					if ( mb.TextureCoordinateSize( 3 ) > 0 )
						mb.TexCoord2f( 3, s_corner[c][0], s_corner[c][1] );
					if ( bSecond )
						mb.TexCoord4f( 4, 0.f, 0.f, 0.f, 0.f );
					mb.AdvanceVertex();
				}
				mb.FastIndex( vertex );
				mb.FastIndex( vertex + 1 );
				mb.FastIndex( vertex + 2 );
				mb.FastIndex( vertex );
				mb.FastIndex( vertex + 2 );
				mb.FastIndex( vertex + 3 );
				vertex += 4;
			}
			mb.End();
			pMesh->Draw();
			g_pParticleSystemMgr->TallyParticlesRendered( nDraw * 4, nDraw * 6 );
		}
		return;
	}

	IMesh *pMesh = pRenderContext->GetDynamicMesh( true );
	CMeshBuilder mb;
	mb.Begin( pMesh, MATERIAL_TRIANGLES, nParticles * 2 );
	for ( int i = 0; i < nParticles; ++i )
	{
		const ParticleRenderData_t *pRender = --pSortList;
		const int hParticle = pRender->m_nIndex;
		const int nGroup = hParticle / 4;
		const int nOffset = hParticle & 3;
		const int xyzIndex = nGroup * (int)xyzStride;
		Vector c( SubFloat( xyz[xyzIndex], nOffset ), SubFloat( xyz[xyzIndex + 1], nOffset ), SubFloat( xyz[xyzIndex + 2], nOffset ) );
		float rad = pRender->m_flRadius;
		if ( !( rad > 0.5f ) )
			rad = s_renderR > 0.5f ? s_renderR : 8.f;
		const int rgbIndex = nGroup * (int)rgbStride;
		const unsigned char rc = BlobByte( SubFloat( rgb[rgbIndex], nOffset ) );
		const unsigned char gc = BlobByte( SubFloat( rgb[rgbIndex + 1], nOffset ) );
		const unsigned char bc = BlobByte( SubFloat( rgb[rgbIndex + 2], nOffset ) );
		const unsigned char ac = pRender->m_nAlpha;
		Vector p0 = c - camRight * rad - camUp * rad;
		Vector p1 = c + camRight * rad - camUp * rad;
		Vector p2 = c + camRight * rad + camUp * rad;
		Vector p3 = c - camRight * rad + camUp * rad;
		mb.Position3fv( p0.Base() ); mb.Color4ub( rc, gc, bc, ac ); mb.TexCoord2f( 0, 0, 1 ); mb.AdvanceVertex();
		mb.Position3fv( p1.Base() ); mb.Color4ub( rc, gc, bc, ac ); mb.TexCoord2f( 0, 1, 1 ); mb.AdvanceVertex();
		mb.Position3fv( p2.Base() ); mb.Color4ub( rc, gc, bc, ac ); mb.TexCoord2f( 0, 1, 0 ); mb.AdvanceVertex();
		mb.Position3fv( p0.Base() ); mb.Color4ub( rc, gc, bc, ac ); mb.TexCoord2f( 0, 0, 1 ); mb.AdvanceVertex();
		mb.Position3fv( p2.Base() ); mb.Color4ub( rc, gc, bc, ac ); mb.TexCoord2f( 0, 1, 0 ); mb.AdvanceVertex();
		mb.Position3fv( p3.Base() ); mb.Color4ub( rc, gc, bc, ac ); mb.TexCoord2f( 0, 0, 0 ); mb.AdvanceVertex();
	}
	mb.End();
	pMesh->Draw();
}

void C_OP_RenderBlobs::Render( IMatRenderContext *pRenderContext, CParticleCollection *pParticles, void *pContext ) const
{
	(void)pContext;
	if ( !r_render_blobs.GetBool() || !pParticles || !pParticles->m_pDef )
		return;

	IMaterial *pMaterial = pParticles->m_pDef->GetMaterial();
	if ( !pMaterial || pMaterial->IsErrorMaterial() )
		return;

	CParticleVisibilityData vis;
	vis.m_flAlphaVisibility = 1.f;
	vis.m_flRadiusVisibility = 1.f;
	vis.m_flCameraBias = 0.f;
	vis.m_bUseVisibility = false;

	int nParticles = 0;
	const ParticleRenderData_t *pSortList = pParticles->GetRenderList( pRenderContext, false, &nParticles, &vis );
	if ( nParticles <= 0 || !pSortList )
		return;

	const float cube = ( m_cubeWidth > 0.05f ) ? m_cubeWidth : 1.f;
	const float renderMul = ( m_renderRadius > 0.05f ) ? m_renderRadius : 1.3f;
	float cutoffMul = ( m_cutoffRadius > renderMul ) ? m_cutoffRadius : ( renderMul + 0.05f );
	s_renderR = cube * renderMul;
	s_cutoffR = cube * cutoffMul;
	const float scaler = 1.f / ( 1.41421356f * s_cutoffR );
	s_scalerSq = scaler * scaler;
	const float srs = s_renderR * s_renderR * s_scalerSq;
	s_threshold = 0.25f + srs * srs - srs;

	size_t xyzStride = 0, rgbStride = 0;
	const fltx4 *xyz = pParticles->GetM128AttributePtr( PARTICLE_ATTRIBUTE_XYZ, &xyzStride );
	const fltx4 *rgb = pParticles->GetM128AttributePtr( PARTICLE_ATTRIBUTE_TINT_RGB, &rgbStride );

	s_nBlobIn = 0;
	const ParticleRenderData_t *pWalk = pSortList;
	int nLeft = nParticles;
	Vector bmin( 1.0e12f, 1.0e12f, 1.0e12f );
	Vector bmax( -1.0e12f, -1.0e12f, -1.0e12f );
	while ( nLeft > 0 && s_nBlobIn < kBlobMax )
	{
		const ParticleRenderData_t *pRender = --pWalk;
		--nLeft;
		const int hParticle = pRender->m_nIndex;
		const int nGroup = hParticle / 4;
		const int nOffset = hParticle & 3;
		const int xyzIndex = nGroup * (int)xyzStride;
		BlobIn_t &b = s_blobIn[s_nBlobIn];
		b.p.Init( SubFloat( xyz[xyzIndex], nOffset ), SubFloat( xyz[xyzIndex + 1], nOffset ), SubFloat( xyz[xyzIndex + 2], nOffset ) );
		float surf = pRender->m_flRadius;
		if ( !( surf > 0.5f ) )
			surf = s_renderR;
		b.surf = surf;
		const int rgbIndex = nGroup * (int)rgbStride;
		b.c[0] = BlobByte( SubFloat( rgb[rgbIndex], nOffset ) );
		b.c[1] = BlobByte( SubFloat( rgb[rgbIndex + 1], nOffset ) );
		b.c[2] = BlobByte( SubFloat( rgb[rgbIndex + 2], nOffset ) );
		b.c[3] = pRender->m_nAlpha;
		const float reach = surf * ( s_cutoffR / s_renderR );
		Vector reachV( reach, reach, reach );
		Vector p0 = b.p - reachV;
		Vector p1 = b.p + reachV;
		VectorMin( p0, bmin, bmin );
		VectorMax( p1, bmax, bmax );
		++s_nBlobIn;
	}

	const bool bBlobSheet = V_stristr( pMaterial->GetName(), "paint_blob_sheet" ) != NULL;
	pRenderContext->MatrixMode( MATERIAL_MODEL );
	pRenderContext->PushMatrix();
	pRenderContext->LoadIdentity();

	int nTris = 0;
	if ( s_nBlobIn > 0 )
	{
		float step = cube;
		Vector ext = bmax - bmin;
		const float longest = MAX( ext.x, MAX( ext.y, ext.z ) );
		if ( longest > step * ( kGrid - 2 ) )
			step = longest / (float)( kGrid - 2 );
		if ( step < 0.35f )
			step = 0.35f;

		for ( int z = 0; z < kGrid; ++z )
		{
			for ( int y = 0; y < kGrid; ++y )
			{
				for ( int x = 0; x < kGrid; ++x )
				{
					Vector at = bmin + Vector( x * step, y * step, z * step );
					unsigned char col[3];
					s_field[x][y][z] = BlobFieldAt( at, col );
					s_fieldC[x][y][z][0] = col[0];
					s_fieldC[x][y][z][1] = col[1];
					s_fieldC[x][y][z][2] = col[2];
				}
			}
		}
		nTris = BlobBuildSurface( bmin, step );
	}

	if ( nTris > 0 )
	{
		IMaterial *pDraw = pMaterial;
		if ( pDraw->IsSpriteCard() )
		{
			static IMaterial *s_pGel = NULL;
			if ( !s_pGel )
				s_pGel = materials->FindMaterial( "tftoo/paint/gel", TEXTURE_GROUP_CLIENT_EFFECTS, false );
			if ( s_pGel && !s_pGel->IsErrorMaterial() )
				pDraw = s_pGel;
		}
		pRenderContext->Bind( pDraw );
		const VertexFormat_t fmt = pDraw->GetVertexFormat();
		const bool bNormal = ( fmt & VERTEX_NORMAL ) != 0;
		int left = nTris;
		int base = 0;
		while ( left > 0 )
		{
			const int batch = MIN( left, 400 );
			IMesh *pMesh = pRenderContext->GetDynamicMesh( true, NULL, NULL, pDraw );
			CMeshBuilder mb;
			mb.Begin( pMesh, MATERIAL_TRIANGLES, batch );
			for ( int i = 0; i < batch * 3; ++i )
			{
				const BlobVert_t &v = s_blobVerts[base + i];
				mb.Position3fv( v.p.Base() );
				if ( bNormal )
					mb.Normal3fv( v.n.Base() );
				mb.Color4ub( v.c[0], v.c[1], v.c[2], v.c[3] );
				mb.TexCoord2f( 0, 0.5f, 0.5f );
				mb.AdvanceVertex();
			}
			mb.End();
			pMesh->Draw();
			base += batch * 3;
			left -= batch;
			g_pParticleSystemMgr->TallyParticlesRendered( batch * 3, batch );
		}
	}
	else
	{
		pRenderContext->Bind( pMaterial );
		BlobDrawSprites( pRenderContext, pParticles, pMaterial, pSortList, nParticles, bBlobSheet );
	}

	pRenderContext->MatrixMode( MATERIAL_MODEL );
	pRenderContext->PopMatrix();
}

void AddTFBlobRenderer( void )
{
	static bool s_bAdded = false;
	if ( s_bAdded )
		return;
	s_bAdded = true;
	REGISTER_PARTICLE_OPERATOR( FUNCTION_RENDERER, C_OP_RenderBlobs );
}
