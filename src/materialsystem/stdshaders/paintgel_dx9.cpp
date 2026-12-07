// Portal 2's lightmappedpaint, under a new shader name.
// The engine will not let game_shader_dx9 replace a stock shader, and it will
// not give the game DLL the paintmap pages that shader samples.

#include "BaseVSShader.h"
#include "cpp_shader_constant_register_map.h"

#include "paintgel_vs30.inc"
#include "paintgel_ps30.inc"
#include "paintgel_vs20.inc"
#include "paintgel_ps20b.inc"

#include "tier0/memdbgon.h"

BEGIN_VS_SHADER( PaintGel, "Portal 2 gel coat" )

	BEGIN_SHADER_PARAMS
		SHADER_PARAM( ENVMAP, SHADER_PARAM_TYPE_ENVMAP, "env_cubemap", "env map" )
	END_SHADER_PARAMS

	SHADER_INIT_PARAMS()
	{
		if ( !params[ENVMAP]->IsDefined() )
			params[ENVMAP]->SetStringValue( "env_cubemap" );
		SET_FLAGS( MATERIAL_VAR_TRANSLUCENT );
		SET_FLAGS( MATERIAL_VAR_NOCULL );
	}

	SHADER_FALLBACK
	{
		if ( !g_pHardwareConfig->SupportsShaderModel_3_0() && !g_pHardwareConfig->SupportsPixelShaders_2_b() )
			return "UnlitGeneric";
		return 0;
	}

	SHADER_INIT
	{
		if ( params[ENVMAP]->IsDefined() )
			LoadCubeMap( ENVMAP );
	}

	SHADER_DRAW
	{
		bool bHasEnv = params[ENVMAP]->IsTexture();
		const bool bSM30 = g_pHardwareConfig->SupportsShaderModel_3_0();

		if ( IsSnapshotting() )
		{
			pShaderShadow->EnableDepthWrites( false );
			pShaderShadow->EnableDepthTest( true );
			pShaderShadow->EnableCulling( false );
			pShaderShadow->EnableBlending( true );
			pShaderShadow->BlendFunc( SHADER_BLEND_SRC_ALPHA, SHADER_BLEND_ONE_MINUS_SRC_ALPHA );
			pShaderShadow->EnableAlphaWrites( false );
			// The mesh is already lifted off the face. Decal slope bias on top
			// of that pushed the coat through the brush.

			pShaderShadow->EnableTexture( SHADER_SAMPLER0, true );
			if ( bHasEnv && g_pHardwareConfig->GetHDRType() == HDR_TYPE_NONE )
				pShaderShadow->EnableSRGBRead( SHADER_SAMPLER0, true );
			pShaderShadow->EnableSRGBWrite( true );

			pShaderShadow->VertexShaderVertexFormat( VERTEX_POSITION | VERTEX_NORMAL | VERTEX_COLOR, 1, NULL, 4 );

			if ( bSM30 )
			{
				DECLARE_STATIC_VERTEX_SHADER( paintgel_vs30 );
				SET_STATIC_VERTEX_SHADER( paintgel_vs30 );

				DECLARE_STATIC_PIXEL_SHADER( paintgel_ps30 );
				SET_STATIC_PIXEL_SHADER( paintgel_ps30 );
			}
			else
			{
				DECLARE_STATIC_VERTEX_SHADER( paintgel_vs20 );
				SET_STATIC_VERTEX_SHADER( paintgel_vs20 );

				DECLARE_STATIC_PIXEL_SHADER( paintgel_ps20b );
				SET_STATIC_PIXEL_SHADER( paintgel_ps20b );
			}

			pShaderShadow->FogMode( SHADER_FOGMODE_DISABLED );
		}
		else
		{
			if ( bHasEnv )
				BindTexture( SHADER_SAMPLER0, ENVMAP );
			else
				pShaderAPI->BindStandardTexture( SHADER_SAMPLER0, TEXTURE_BLACK );

			float vEye[4] = { 0, 0, 0, 0 };
			pShaderAPI->GetWorldSpaceCameraPosition( vEye );
			pShaderAPI->SetPixelShaderConstant( PSREG_EYEPOS_SPEC_EXPONENT, vEye, 1 );

			if ( bSM30 )
			{
				DECLARE_DYNAMIC_VERTEX_SHADER( paintgel_vs30 );
				SET_DYNAMIC_VERTEX_SHADER( paintgel_vs30 );

				DECLARE_DYNAMIC_PIXEL_SHADER( paintgel_ps30 );
				SET_DYNAMIC_PIXEL_SHADER( paintgel_ps30 );
			}
			else
			{
				DECLARE_DYNAMIC_VERTEX_SHADER( paintgel_vs20 );
				SET_DYNAMIC_VERTEX_SHADER( paintgel_vs20 );

				DECLARE_DYNAMIC_PIXEL_SHADER( paintgel_ps20b );
				SET_DYNAMIC_PIXEL_SHADER( paintgel_ps20b );
			}
		}
	}

END_SHADER
