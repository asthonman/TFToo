//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Second detail layer for propulsion and repulsion gel.
// GelCoat drives $detailblendfactor2 (visible only while coated) and
// $detailtint2 (the painter's gel color).
//
//=============================================================================//

#include "cbase.h"
#include "functionproxy.h"
#include "tf_paint.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

//-----------------------------------------------------------------------------
// Visibility is $detailblendfactor2. Tint is the gel coating this entity
// (or its owner / move parent, so weapons and cosmetics follow the player).
//-----------------------------------------------------------------------------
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
		float flBlend = 0.0f;
		float tint[3] = { 0.0f, 0.0f, 0.0f };

		C_BaseEntity *pEnt = BindArgToEntity( pC_BaseEntity );
		int type = NO_POWER;
		int team = 0;
		if ( pEnt && TFPaint_QueryGelCoat( pEnt, type, team ) )
		{
			flBlend = 1.0f;
			int r, g, b;
			TFPaint_GetColor( type, r, g, b, team );
			tint[0] = r * ( 1.0f / 255.0f );
			tint[1] = g * ( 1.0f / 255.0f );
			tint[2] = b * ( 1.0f / 255.0f );
		}

		if ( m_pBlend )
			m_pBlend->SetFloatValue( flBlend );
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

EXPOSE_INTERFACE( CGelCoatProxy, IMaterialProxy, "GelCoat" IMATERIAL_PROXY_INTERFACE_VERSION );
