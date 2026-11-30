//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Second detail layer for propulsion and repulsion gel, and the puddle tint.
// GelCoatAlpha drives $detailblendfactor2. The shader multiplies that by the
// alpha of paint/prop_paint, so the splat holes stay transparent.
// GelCoatTint drives $detailtint2 from the chemical on this entity.
// PaintColor drives $color on the puddle and the prop decal.
//
//=============================================================================//

#include "cbase.h"
#include "functionproxy.h"
#include "iclientrenderable.h"
#include "tf_paint.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

static bool s_bProxyColor = false;
static float s_flProxyColor[3] = { 1.0f, 1.0f, 1.0f };

void TFPaint_SetProxyColor( int r, int g, int b )
{
	s_bProxyColor = true;
	s_flProxyColor[0] = clamp( r, 0, 255 ) * ( 1.0f / 255.0f );
	s_flProxyColor[1] = clamp( g, 0, 255 ) * ( 1.0f / 255.0f );
	s_flProxyColor[2] = clamp( b, 0, 255 ) * ( 1.0f / 255.0f );
}

void TFPaint_ClearProxyColor( void )
{
	s_bProxyColor = false;
}

static bool GelCoat_Color( void *pBind, float tint[3] )
{
	tint[0] = 1.0f;
	tint[1] = 1.0f;
	tint[2] = 1.0f;

	if ( s_bProxyColor )
	{
		tint[0] = s_flProxyColor[0];
		tint[1] = s_flProxyColor[1];
		tint[2] = s_flProxyColor[2];
		return true;
	}

	IClientRenderable *pRend = (IClientRenderable *)pBind;
	C_BaseEntity *pEnt = ( pRend && pRend->GetIClientUnknown() ) ? pRend->GetIClientUnknown()->GetBaseEntity() : NULL;
	int type = NO_POWER;
	int team = 0;
	if ( !pEnt || !TFPaint_QueryGelCoat( pEnt, type, team ) )
		return false;

	int r, g, b;
	TFPaint_GetColor( type, r, g, b, team );
	tint[0] = r * ( 1.0f / 255.0f );
	tint[1] = g * ( 1.0f / 255.0f );
	tint[2] = b * ( 1.0f / 255.0f );
	return true;
}

//-----------------------------------------------------------------------------
// $detailblendfactor2. 0 hides the coat. 1 lets the texture alpha mask it.
//-----------------------------------------------------------------------------
class CGelCoatAlphaProxy : public CResultProxy
{
public:
	virtual bool Init( IMaterial *pMaterial, KeyValues *pKeyValues )
	{
		return CResultProxy::Init( pMaterial, pKeyValues );
	}

	virtual void OnBind( void *pC_BaseEntity )
	{
		float tint[3];
		SetFloatResult( GelCoat_Color( pC_BaseEntity, tint ) ? 1.0f : 0.0f );
	}
};

//-----------------------------------------------------------------------------
// $detailtint2. Chemical color, or white when this entity is not coated.
//-----------------------------------------------------------------------------
class CGelCoatTintProxy : public CResultProxy
{
public:
	virtual bool Init( IMaterial *pMaterial, KeyValues *pKeyValues )
	{
		return CResultProxy::Init( pMaterial, pKeyValues );
	}

	virtual void OnBind( void *pC_BaseEntity )
	{
		float tint[3];
		GelCoat_Color( pC_BaseEntity, tint );
		if ( m_pResult )
			m_pResult->SetVecValue( tint[0], tint[1], tint[2] );
	}
};

//-----------------------------------------------------------------------------
// $color on paint/prop_paint and paint/prop_paint_puddle.
//-----------------------------------------------------------------------------
class CPaintColorProxy : public CResultProxy
{
public:
	virtual bool Init( IMaterial *pMaterial, KeyValues *pKeyValues )
	{
		return CResultProxy::Init( pMaterial, pKeyValues );
	}

	virtual void OnBind( void *pC_BaseEntity )
	{
		float tint[3];
		GelCoat_Color( pC_BaseEntity, tint );
		if ( m_pResult )
			m_pResult->SetVecValue( tint[0], tint[1], tint[2] );
	}
};

// Old single proxy. Still drives both vars if a material has not been split.
class CGelCoatProxy : public CResultProxy
{
public:
	CGelCoatProxy() : m_pBlend( NULL ), m_pTint( NULL ) {}

	virtual bool Init( IMaterial *pMaterial, KeyValues *pKeyValues )
	{
		bool bFound = false;
		m_pBlend = pMaterial->FindVar( "$detailblendfactor2", &bFound, false );
		bFound = false;
		m_pTint = pMaterial->FindVar( "$detailtint2", &bFound, false );
		return m_pBlend != NULL;
	}

	virtual void OnBind( void *pC_BaseEntity )
	{
		float tint[3];
		const bool bCoated = GelCoat_Color( pC_BaseEntity, tint );
		if ( m_pBlend )
			m_pBlend->SetFloatValue( bCoated ? 1.0f : 0.0f );
		if ( m_pTint )
			m_pTint->SetVecValue( tint[0], tint[1], tint[2] );
	}

	virtual IMaterial *GetMaterial()
	{
		return m_pBlend ? m_pBlend->GetOwningMaterial() : NULL;
	}

private:
	IMaterialVar *m_pBlend;
	IMaterialVar *m_pTint;
};

EXPOSE_INTERFACE( CGelCoatAlphaProxy, IMaterialProxy, "GelCoatAlpha" IMATERIAL_PROXY_INTERFACE_VERSION );
EXPOSE_INTERFACE( CGelCoatTintProxy, IMaterialProxy, "GelCoatTint" IMATERIAL_PROXY_INTERFACE_VERSION );
EXPOSE_INTERFACE( CPaintColorProxy, IMaterialProxy, "PaintColor" IMATERIAL_PROXY_INTERFACE_VERSION );
EXPOSE_INTERFACE( CGelCoatProxy, IMaterialProxy, "GelCoat" IMATERIAL_PROXY_INTERFACE_VERSION );
