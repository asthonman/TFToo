//==================================================================================================
//
// Physically Based Rendering shader for brushes and models
// Adopted from Zombie Master: Reborn, modified for SFM compatibility
// https://github.com/zm-reborn/zmr-game/
//
//==================================================================================================

// Includes for all shaders
#include "BaseVSShader.h"
#include "cpp_shader_constant_register_map.h"
#include "mathlib/mathlib.h"

#include "vtf/vtf.h"

// Includes for PS30 and the ps20b path (dxlevel 90 / ToGL have no shader model 3)
#include "pbr_vs30.inc"
#include "pbr_ps30.inc"
#include "pbr_vs20.inc"
#include "pbr_ps20b.inc"
#include "pbr_decal_vs30.inc"
#include "pbr_decal_vs20.inc"

// Defining samplers
const Sampler_t SAMPLER_BASETEXTURE = SHADER_SAMPLER0;
const Sampler_t SAMPLER_NORMAL = SHADER_SAMPLER1;
const Sampler_t SAMPLER_ENVMAP = SHADER_SAMPLER2;
const Sampler_t SAMPLER_LIGHTWARP = SHADER_SAMPLER3;
const Sampler_t SAMPLER_THICKNESS = SHADER_SAMPLER3;
const Sampler_t SAMPLER_SHADOWDEPTH = SHADER_SAMPLER4;
const Sampler_t SAMPLER_RANDOMROTATION = SHADER_SAMPLER5;
const Sampler_t SAMPLER_FLASHLIGHT = SHADER_SAMPLER6;
const Sampler_t SAMPLER_LIGHTMAP = SHADER_SAMPLER7;
const Sampler_t SAMPLER_COMPRESS = SHADER_SAMPLER8;
const Sampler_t SAMPLER_STRETCH = SHADER_SAMPLER9;
const Sampler_t SAMPLER_MRAO = SHADER_SAMPLER10;
const Sampler_t SAMPLER_EMISSIVE = SHADER_SAMPLER11;
const Sampler_t SAMPLER_SPECULAR = SHADER_SAMPLER12;
const Sampler_t SAMPLER_SSAO = SHADER_SAMPLER13;
const Sampler_t SAMPLER_BUMPCOMPRESS = SHADER_SAMPLER14;
const Sampler_t SAMPLER_BUMPSTRETCH = SHADER_SAMPLER15;

// Convars
static ConVar mat_fullbright("mat_fullbright", "0", FCVAR_CHEAT);
static ConVar mat_specular("mat_specular", "1", FCVAR_NONE);
static ConVar mat_pbr_parallaxmap("mat_pbr_parallaxmap", "1");

// Variables for this shader
struct PBR_Vars_t
{
    PBR_Vars_t()
    {
        memset(this, 0xFF, sizeof(*this));
    }

    int baseTexture;
    int baseColor;
    int normalTexture;
    int bumpMap;
    int bumpMapFrame;
    int envMap;
    int baseTextureFrame;
    int baseTextureTransform;
    int useParallax;
    int parallaxDepth;
    int parallaxCenter;
    int alphaTestReference;
    int flashlightTexture;
    int flashlightTextureFrame;
    int emissionTexture;
    int mraoTexture;
    int useEnvAmbient;
    int specularTexture;
    int lightwarpTexture;
    int thicknessTexture;
    int metalnessFactor;
    int roughnessFactor;
    int emissiveFactor;
    int specularFactor;
    int aoFactor;
    int ssaoFactor;
    int sssColor;
    int sssIntensity;
    int sssPowerScale;
    int compressTexture;
    int bumpCompressTexture;
    int stretchTexture;
    int bumpStretchTexture;
    int sheen;
    int sheenColor;
    int sheenColor2;
    int sheenColor3;
};

// Beginning the shader
BEGIN_VS_SHADER(PBR, "PBR shader")

    // Setting up vmt parameters
    BEGIN_SHADER_PARAMS;
        SHADER_PARAM(ALPHATESTREFERENCE, SHADER_PARAM_TYPE_FLOAT, "0", "");
        SHADER_PARAM(ENVMAP, SHADER_PARAM_TYPE_ENVMAP, "", "Set the cubemap for this material.");
        SHADER_PARAM(MRAOTEXTURE, SHADER_PARAM_TYPE_TEXTURE, "", "Texture with metalness in R, roughness in G, ambient occlusion in B.");
        SHADER_PARAM(EMISSIONTEXTURE, SHADER_PARAM_TYPE_TEXTURE, "", "Emission texture");
        SHADER_PARAM(NORMALTEXTURE, SHADER_PARAM_TYPE_TEXTURE, "", "Normal texture (deprecated, use $bumpmap)");
        SHADER_PARAM(BUMPMAP, SHADER_PARAM_TYPE_TEXTURE, "", "Normal texture");
        SHADER_PARAM(BUMPFRAME, SHADER_PARAM_TYPE_INTEGER, "0", "Frame number for $bumpmap")
        SHADER_PARAM(USEENVAMBIENT, SHADER_PARAM_TYPE_BOOL, "0", "Use the cubemaps to compute ambient light.");
        SHADER_PARAM(SPECULARTEXTURE, SHADER_PARAM_TYPE_TEXTURE, "", "Specular F0 RGB map");
        SHADER_PARAM(LIGHTWARPTEXTURE, SHADER_PARAM_TYPE_TEXTURE, "", "Lightwarp Texture" );
        SHADER_PARAM(THICKNESSTEXTURE, SHADER_PARAM_TYPE_TEXTURE, "", "Thickness map for SSS" );
        SHADER_PARAM(PARALLAX, SHADER_PARAM_TYPE_BOOL, "0", "Use Parallax Occlusion Mapping.");
        SHADER_PARAM(PARALLAXDEPTH, SHADER_PARAM_TYPE_FLOAT, "0.0030", "Depth of the Parallax Map");
        SHADER_PARAM(PARALLAXCENTER, SHADER_PARAM_TYPE_FLOAT, "0.5", "Center depth of the Parallax Map");
        SHADER_PARAM(METALNESSFACTOR, SHADER_PARAM_TYPE_FLOAT, "1.0", "Metalness factor");
        SHADER_PARAM(ROUGHNESSFACTOR, SHADER_PARAM_TYPE_FLOAT, "1.0", "Roughness factor");
        SHADER_PARAM(EMISSIVEFACTOR, SHADER_PARAM_TYPE_FLOAT, "1.0", "Emissive factor" );
        SHADER_PARAM(SPECULARFACTOR, SHADER_PARAM_TYPE_FLOAT, "1.0", "Specular factor" );
        SHADER_PARAM(AOFACTOR, SHADER_PARAM_TYPE_FLOAT, "1.0", "Ambient occlusion factor");
        SHADER_PARAM(SSAOFACTOR, SHADER_PARAM_TYPE_FLOAT, "1.0", "Screen space ambient occlusion factor");
        SHADER_PARAM(SSSCOLOR, SHADER_PARAM_TYPE_COLOR, "[1 1 1]", "Subsurface scattering color");
        SHADER_PARAM(SSSINTENSITY, SHADER_PARAM_TYPE_FLOAT, "1.0", "SSS intensity");
        SHADER_PARAM(SSSPOWERSCALE, SHADER_PARAM_TYPE_FLOAT, "1.0", "SSS power scale");
        SHADER_PARAM(COMPRESS, SHADER_PARAM_TYPE_TEXTURE, "", "Compression wrinklemap");
        SHADER_PARAM(BUMPCOMPRESS, SHADER_PARAM_TYPE_TEXTURE, "", "Stretch bumpmap" );
        SHADER_PARAM(STRETCH, SHADER_PARAM_TYPE_TEXTURE, "", "Stretch wrinklemap");
        SHADER_PARAM(BUMPSTRETCH, SHADER_PARAM_TYPE_TEXTURE, "", "Compression bumpmap" );
        // Thin-film reflection. 0 leaves F0 unchanged. The three colors are a gasoline sheen.
        SHADER_PARAM(SHEEN, SHADER_PARAM_TYPE_FLOAT, "0.0", "Thin-film amount. 0 disables the sheen.");
        SHADER_PARAM(SHEENCOLOR, SHADER_PARAM_TYPE_COLOR, "[0 0 0]", "Film color at a facing angle");
        SHADER_PARAM(SHEENCOLOR2, SHADER_PARAM_TYPE_COLOR, "[0 0 0]", "Film color at a mid angle");
        SHADER_PARAM(SHEENCOLOR3, SHADER_PARAM_TYPE_COLOR, "[0 0 0]", "Film color at a grazing angle");
    END_SHADER_PARAMS;

    // Setting up variables for this shader
    void SetupVars(PBR_Vars_t &info)
    {
        info.baseTexture = BASETEXTURE;
        info.baseColor = COLOR;
        info.normalTexture = NORMALTEXTURE;
        info.bumpMap = BUMPMAP;
        info.bumpMapFrame = BUMPFRAME;
        info.baseTextureFrame = FRAME;
        info.baseTextureTransform = BASETEXTURETRANSFORM;
        info.alphaTestReference = ALPHATESTREFERENCE;
        info.flashlightTexture = FLASHLIGHTTEXTURE;
        info.flashlightTextureFrame = FLASHLIGHTTEXTUREFRAME;
        info.envMap = ENVMAP;
        info.emissionTexture = EMISSIONTEXTURE;
        info.mraoTexture = MRAOTEXTURE;
        info.useEnvAmbient = USEENVAMBIENT;
        info.specularTexture = SPECULARTEXTURE;
        info.lightwarpTexture = LIGHTWARPTEXTURE;
        info.thicknessTexture = THICKNESSTEXTURE;
        info.useParallax = PARALLAX;
        info.parallaxDepth = PARALLAXDEPTH;
        info.parallaxCenter = PARALLAXCENTER;
        info.metalnessFactor = METALNESSFACTOR;
        info.roughnessFactor = ROUGHNESSFACTOR;
        info.emissiveFactor = EMISSIVEFACTOR;
        info.specularFactor = SPECULARFACTOR;
        info.aoFactor = AOFACTOR;
        info.ssaoFactor = SSAOFACTOR;
        info.sssColor = SSSCOLOR;
        info.sssIntensity = SSSINTENSITY;
        info.sssPowerScale = SSSPOWERSCALE;
        info.compressTexture = COMPRESS;
        info.bumpCompressTexture = BUMPCOMPRESS;
        info.stretchTexture = STRETCH;
        info.bumpStretchTexture = BUMPSTRETCH;
        info.sheen = SHEEN;
        info.sheenColor = SHEENCOLOR;
        info.sheenColor2 = SHEENCOLOR2;
        info.sheenColor3 = SHEENCOLOR3;
    };

    // Initializing parameters
    SHADER_INIT_PARAMS()
    {
        // Puddles are dynamic overlays, not studio models. $model would ask for
        // a compressed skinned vertex format that mesh does not have.
        if ( IS_FLAG_SET( MATERIAL_VAR_DECAL ) )
            CLEAR_FLAGS( MATERIAL_VAR_MODEL );
        // Fallback for changed parameter
        if (params[NORMALTEXTURE]->IsDefined())
            params[BUMPMAP]->SetStringValue(params[NORMALTEXTURE]->GetStringValue());

        // Dynamic lights need a bumpmap. paint/prop_paint_normal ships with the mod;
        // dev/flat_normal does not.
        if (!params[BUMPMAP]->IsDefined())
            params[BUMPMAP]->SetStringValue("paint/prop_paint_normal");

        // White mask, so the metalness / roughness / ao factors win.
        if (!params[MRAOTEXTURE]->IsDefined())
            params[MRAOTEXTURE]->SetStringValue("paint/prop_paint");

        // PBR relies heavily on envmaps
        if (!params[ENVMAP]->IsDefined())
            params[ENVMAP]->SetStringValue("env_cubemap");

        // If using wrinklemaps, all the textures need to be filled in
        if (params[COMPRESS]->IsDefined() || params[BUMPCOMPRESS]->IsDefined() ||
            params[STRETCH]->IsDefined() || params[BUMPSTRETCH]->IsDefined())
        {
            if (!params[COMPRESS]->IsDefined())
                params[COMPRESS]->SetStringValue(params[BASETEXTURE]->GetStringValue());
            if (!params[BUMPCOMPRESS]->IsDefined())
                params[BUMPCOMPRESS]->SetStringValue(params[BUMPMAP]->GetStringValue());
        
            if (!params[STRETCH]->IsDefined())
                params[STRETCH]->SetStringValue(params[BASETEXTURE]->GetStringValue());
            if (!params[BUMPSTRETCH]->IsDefined())
                params[BUMPSTRETCH]->SetStringValue(params[BUMPMAP]->GetStringValue());
        }

        // Check if the hardware supports flashlight border color
        if (g_pHardwareConfig->SupportsBorderColor())
        {
            params[FLASHLIGHTTEXTURE]->SetStringValue("effects/flashlight_border");
        }
        else
        {
            params[FLASHLIGHTTEXTURE]->SetStringValue("effects/flashlight001");
        }

        InitIntParam( BUMPFRAME, params, 0 );

        InitFloatParam( METALNESSFACTOR, params, 1.0f );
        InitFloatParam( ROUGHNESSFACTOR, params, 1.0f );
        InitFloatParam( EMISSIVEFACTOR, params, 1.0f );
        InitFloatParam( SPECULARFACTOR, params, 1.0f );
        InitFloatParam( AOFACTOR, params, 1.0f );
        InitFloatParam( SSAOFACTOR, params, 1.0f );
        InitFloatParam( SSSINTENSITY, params, 1.0f );
        InitFloatParam( SSSPOWERSCALE, params, 1.0f );
        InitFloatParam( SHEEN, params, 0.0f );

        if ( !params[SSSCOLOR]->IsDefined() )
            params[SSSCOLOR]->SetVecValue( 1.0f, 1.0f, 1.0f, 1.0f );
        if ( !params[SHEENCOLOR]->IsDefined() )
            params[SHEENCOLOR]->SetVecValue( 0.0f, 0.0f, 0.0f, 0.0f );
        if ( !params[SHEENCOLOR2]->IsDefined() )
            params[SHEENCOLOR2]->SetVecValue( 0.0f, 0.0f, 0.0f, 0.0f );
        if ( !params[SHEENCOLOR3]->IsDefined() )
            params[SHEENCOLOR3]->SetVecValue( 0.0f, 0.0f, 0.0f, 0.0f );
    };

    // dxlevel 80 has neither ps_3_0 nor ps_2_b.
    SHADER_FALLBACK
    {
        if ( !g_pHardwareConfig->SupportsShaderModel_3_0() && !g_pHardwareConfig->SupportsPixelShaders_2_b() )
            return "VertexLitGeneric";
        return 0;
    };

    SHADER_INIT
    {
        PBR_Vars_t info;
        SetupVars(info);

        Assert(info.flashlightTexture >= 0);
        LoadTexture(info.flashlightTexture, TEXTUREFLAGS_SRGB);

        Assert(info.bumpMap >= 0);
        LoadBumpMap(info.bumpMap);

        Assert(info.envMap >= 0);
        int envMapFlags = g_pHardwareConfig->GetHDRType() == HDR_TYPE_NONE ? TEXTUREFLAGS_SRGB : 0;
        envMapFlags |= TEXTUREFLAGS_ALL_MIPS;
        LoadCubeMap(info.envMap, envMapFlags);

        if (info.emissionTexture >= 0 && params[EMISSIONTEXTURE]->IsDefined())
            LoadTexture(info.emissionTexture, TEXTUREFLAGS_SRGB);

        Assert(info.mraoTexture >= 0);
        LoadTexture(info.mraoTexture, 0);

        if (params[info.baseTexture]->IsDefined())
        {
            LoadTexture(info.baseTexture, TEXTUREFLAGS_SRGB);
        }

        if (params[info.specularTexture]->IsDefined())
        {
            LoadTexture(info.specularTexture, TEXTUREFLAGS_SRGB);
        }

        if (params[info.lightwarpTexture]->IsDefined())
        {
            LoadTexture(info.lightwarpTexture);
        }

        if (params[info.thicknessTexture]->IsDefined())
        {
            LoadTexture(info.thicknessTexture);
        }

        // If compress is present this means all wrinklemap textures should be present
        if (params[info.compressTexture]->IsDefined())
        {
            LoadTexture(info.compressTexture, TEXTUREFLAGS_SRGB);
            LoadTexture(info.bumpCompressTexture);
            LoadTexture(info.stretchTexture, TEXTUREFLAGS_SRGB);
            LoadTexture(info.bumpStretchTexture);
        }

        if (IS_FLAG_SET(MATERIAL_VAR_DECAL))
        {
            // Same mesh as the gel quads. Lighting is the envmap, not a lightmap
            // and not the model light cache.
        }
        else if (IS_FLAG_SET(MATERIAL_VAR_MODEL)) // Set material var2 flags specific to models
        {
            SET_FLAGS2(MATERIAL_VAR2_SUPPORTS_HW_SKINNING);             // Required for skinning
            SET_FLAGS2(MATERIAL_VAR2_DIFFUSE_BUMPMAPPED_MODEL);         // Required for dynamic lighting
            SET_FLAGS2(MATERIAL_VAR2_NEEDS_TANGENT_SPACES);             // Required for dynamic lighting
            SET_FLAGS2(MATERIAL_VAR2_LIGHTING_VERTEX_LIT);              // Required for dynamic lighting
            SET_FLAGS2(MATERIAL_VAR2_NEEDS_BAKED_LIGHTING_SNAPSHOTS);   // Required for ambient cube
            SET_FLAGS2(MATERIAL_VAR2_SUPPORTS_FLASHLIGHT);              // Required for flashlight
            SET_FLAGS2(MATERIAL_VAR2_USE_FLASHLIGHT);                   // Required for flashlight
        }
        else // Set material var2 flags specific to brushes
        {
            SET_FLAGS2(MATERIAL_VAR2_LIGHTING_LIGHTMAP);                // Required for lightmaps
            SET_FLAGS2(MATERIAL_VAR2_LIGHTING_BUMPED_LIGHTMAP);         // Required for lightmaps
            SET_FLAGS2(MATERIAL_VAR2_SUPPORTS_FLASHLIGHT);              // Required for flashlight
            SET_FLAGS2(MATERIAL_VAR2_USE_FLASHLIGHT);                   // Required for flashlight
        }
    };

    // Drawing the shader
    SHADER_DRAW
    {
        // Flashlight is a second additive pass. The overlay is already blended.
        if ( IS_FLAG_SET( MATERIAL_VAR_DECAL ) && UsingFlashlight( params ) )
            return;

        PBR_Vars_t info;
        SetupVars(info);

        // Setting up booleans
        bool bHasBaseTexture = (info.baseTexture != -1) && params[info.baseTexture]->IsTexture();
        bool bHasNormalTexture = (info.bumpMap != -1) && params[info.bumpMap]->IsTexture();
        bool bHasMraoTexture = (info.mraoTexture != -1) && params[info.mraoTexture]->IsTexture();
        bool bHasEmissionTexture = (info.emissionTexture != -1) && params[info.emissionTexture]->IsTexture();
        bool bHasEnvTexture = (info.envMap != -1) && params[info.envMap]->IsTexture();
        bool bIsAlphaTested = IS_FLAG_SET(MATERIAL_VAR_ALPHATEST) != 0;
        bool bDecal = IS_FLAG_SET(MATERIAL_VAR_DECAL) != 0;
        bool bHasFlashlight = !bDecal && UsingFlashlight(params);
        bool bHasColor = (info.baseColor != -1) && params[info.baseColor]->IsDefined();
        // dxlevel 90 and ToGL (92) report no SM3. ps30 is unchanged when this is true.
        const bool bSM30 = g_pHardwareConfig->SupportsShaderModel_3_0();
        bool bLightMapped = !bDecal && !IS_FLAG_SET(MATERIAL_VAR_MODEL);
        // Overlays have no baked lighting. The cubemap is the ambient.
        bool bUseEnvAmbient = bDecal || ((info.useEnvAmbient != -1) && (params[info.useEnvAmbient]->GetIntValue() == 1));
        bool bHasSpecularTexture = !bDecal && (info.specularTexture != -1) && params[info.specularTexture]->IsTexture();
        bool bThicknessTexture = !bDecal && !bLightMapped && (info.thicknessTexture != -1) && params[info.thicknessTexture]->IsTexture();
        // Can't have lightwarp and SSS together
        bool bLightwarpTexture = !bDecal && !bThicknessTexture && (info.lightwarpTexture != -1) && params[info.lightwarpTexture]->IsTexture();
        // Only supported on models
        bool bWrinkleMapping = !bDecal && !bLightMapped && (info.compressTexture != -1) && params[info.compressTexture]->IsDefined();

        // Determining whether we're dealing with a fully opaque material
        BlendType_t nBlendType = EvaluateBlendRequirements(info.baseTexture, true);
        bool bFullyOpaque = (nBlendType != BT_BLENDADD) && (nBlendType != BT_BLEND) && !bIsAlphaTested;

        if (IsSnapshotting())
        {
            // If alphatest is on, enable it
            pShaderShadow->EnableAlphaTest(bIsAlphaTested);

            if (info.alphaTestReference != -1 && params[info.alphaTestReference]->GetFloatValue() > 0.0f)
            {
                pShaderShadow->AlphaFunc(SHADER_ALPHAFUNC_GEQUAL, params[info.alphaTestReference]->GetFloatValue());
            }

            if (bHasFlashlight )
            {
                pShaderShadow->EnableBlending(true);
                pShaderShadow->BlendFunc(SHADER_BLEND_ONE, SHADER_BLEND_ONE); // Additive blending
            }
            else if (bDecal)
            {
                pShaderShadow->EnableDepthWrites(false);
                pShaderShadow->EnableDepthTest(true);
                pShaderShadow->EnableCulling(false);
                pShaderShadow->EnableBlending(true);
                pShaderShadow->BlendFunc(SHADER_BLEND_SRC_ALPHA, SHADER_BLEND_ONE_MINUS_SRC_ALPHA);
                pShaderShadow->EnableAlphaWrites(false);
                pShaderShadow->EnablePolyOffset(SHADER_POLYOFFSET_DECAL);
            }
            else
            {
                SetDefaultBlendingShadowState(info.baseTexture, true);
            }

            int nShadowFilterMode = bHasFlashlight ? g_pHardwareConfig->GetShadowFilterMode() : 0;

            // Setting up samplers
            pShaderShadow->EnableTexture(SAMPLER_BASETEXTURE, true);    // Basecolor texture
            pShaderShadow->EnableSRGBRead(SAMPLER_BASETEXTURE, true);   // Basecolor is sRGB
            pShaderShadow->EnableTexture(SAMPLER_EMISSIVE, true);       // Emission texture
            pShaderShadow->EnableSRGBRead(SAMPLER_EMISSIVE, true);      // Emission is sRGB
            pShaderShadow->EnableTexture(SAMPLER_LIGHTMAP, true);       // Lightmap texture
            pShaderShadow->EnableSRGBRead(SAMPLER_LIGHTMAP, false);     // Lightmaps aren't sRGB
            pShaderShadow->EnableTexture(SAMPLER_MRAO, true);           // MRAO texture
            pShaderShadow->EnableSRGBRead(SAMPLER_MRAO, false);         // MRAO isn't sRGB
            pShaderShadow->EnableTexture(SAMPLER_NORMAL, true);         // Normal texture
            pShaderShadow->EnableSRGBRead(SAMPLER_NORMAL, false);       // Normals aren't sRGB
            pShaderShadow->EnableTexture(SAMPLER_SPECULAR, true);       // Specular F0 texture
            pShaderShadow->EnableSRGBRead(SAMPLER_SPECULAR, true);      // Specular F0 is sRGB
            pShaderShadow->EnableTexture(SAMPLER_SSAO, true);           // SSAO texture
            pShaderShadow->EnableSRGBRead(SAMPLER_SSAO, true);         // SSAO is sRGB

            // If the flashlight is on, set up its textures
            if (bHasFlashlight)
            {
                pShaderShadow->EnableTexture(SAMPLER_SHADOWDEPTH, true);        // Shadow depth map
                pShaderShadow->SetShadowDepthFiltering(SAMPLER_SHADOWDEPTH);
                pShaderShadow->EnableSRGBRead(SAMPLER_SHADOWDEPTH, false);
                pShaderShadow->EnableTexture(SAMPLER_RANDOMROTATION, true);     // Noise map
                pShaderShadow->EnableTexture(SAMPLER_FLASHLIGHT, true);         // Flashlight cookie
                pShaderShadow->EnableSRGBRead(SAMPLER_FLASHLIGHT, true);
            }

            // Setting up envmap
            if (bHasEnvTexture)
            {
                pShaderShadow->EnableTexture(SAMPLER_ENVMAP, true); // Envmap
                if (g_pHardwareConfig->GetHDRType() == HDR_TYPE_NONE)
                {
                    pShaderShadow->EnableSRGBRead(SAMPLER_ENVMAP, true); // Envmap is only sRGB with HDR disabled?
                }
            }

            // Thickness (SSS)
            if (bThicknessTexture)
            {
                pShaderShadow->EnableTexture(SAMPLER_THICKNESS, true); 
                pShaderShadow->EnableSRGBRead(SAMPLER_THICKNESS, false);
            }     
            // Lightwarp
            else if (bLightwarpTexture)
            {
                pShaderShadow->EnableTexture(SAMPLER_LIGHTWARP, true); 
                pShaderShadow->EnableSRGBRead(SAMPLER_LIGHTWARP, false);
            }

            // Wrinkle mapping
            if (bWrinkleMapping)
            {
                pShaderShadow->EnableTexture(SAMPLER_COMPRESS, true); 
                pShaderShadow->EnableSRGBRead(SAMPLER_COMPRESS, true);
                pShaderShadow->EnableTexture(SAMPLER_STRETCH, true); 
                pShaderShadow->EnableSRGBRead(SAMPLER_STRETCH, true);
                pShaderShadow->EnableTexture(SAMPLER_BUMPCOMPRESS, true); 
                pShaderShadow->EnableSRGBRead(SAMPLER_BUMPCOMPRESS, false);
                pShaderShadow->EnableTexture(SAMPLER_BUMPCOMPRESS, true); 
                pShaderShadow->EnableSRGBRead(SAMPLER_BUMPCOMPRESS, false);
            }

            // Enabling sRGB writing
            // See common_ps_fxc.h line 349
            // PS2b shaders and up write sRGB
            pShaderShadow->EnableSRGBWrite(true);

            if (bDecal)
            {
                // Same mesh as PaintGel: position, normal, color, one UV, tangent.
                pShaderShadow->VertexShaderVertexFormat( VERTEX_POSITION | VERTEX_NORMAL | VERTEX_COLOR, 1, NULL, 4 );
            }
            else if (IS_FLAG_SET(MATERIAL_VAR_MODEL))
            {
                // Position, normal, vertex color (coverage), and compression.
                unsigned int flags = VERTEX_POSITION | VERTEX_NORMAL | VERTEX_COLOR | VERTEX_FORMAT_COMPRESSED;
                pShaderShadow->VertexShaderVertexFormat(flags, 1, 0, 0);
            }
            else
            {
                // The vertex shader always reads COLOR0, so the declaration has to carry it.
                unsigned int flags = VERTEX_POSITION | VERTEX_NORMAL | VERTEX_COLOR;
                pShaderShadow->VertexShaderVertexFormat(flags, 3, 0, 0);
            }
        
            int useParallax = params[info.useParallax]->GetIntValue();
            // Parallax needs c27 and a 20-step loop. ps20b uses c27 for sheen.
            if (!bSM30 || !mat_pbr_parallaxmap.GetBool() || bWrinkleMapping || bDecal)
            {
                useParallax = 0;
            }

            // This SDK has no g-buffer. Never take the world-normal path.
            bool bWorldNormal = false;

            if ( bSM30 )
            {
                if ( bDecal )
                {
                    DECLARE_STATIC_VERTEX_SHADER(pbr_decal_vs30);
                    SET_STATIC_VERTEX_SHADER(pbr_decal_vs30);
                }
                else
                {
                    DECLARE_STATIC_VERTEX_SHADER(pbr_vs30);
                    SET_STATIC_VERTEX_SHADER_COMBO(WORLD_NORMAL, bWorldNormal);
                    SET_STATIC_VERTEX_SHADER_COMBO(LIGHTMAPPED, bLightMapped);
                    SET_STATIC_VERTEX_SHADER(pbr_vs30);
                }

                DECLARE_STATIC_PIXEL_SHADER(pbr_ps30);
                SET_STATIC_PIXEL_SHADER_COMBO(FLASHLIGHT, bHasFlashlight);
                SET_STATIC_PIXEL_SHADER_COMBO(FLASHLIGHTDEPTHFILTERMODE, nShadowFilterMode);
                SET_STATIC_PIXEL_SHADER_COMBO(LIGHTMAPPED, bLightMapped);
                SET_STATIC_PIXEL_SHADER_COMBO(USEENVAMBIENT, bUseEnvAmbient);
                SET_STATIC_PIXEL_SHADER_COMBO(EMISSIVE, bHasEmissionTexture);
                SET_STATIC_PIXEL_SHADER_COMBO(SPECULAR, bHasSpecularTexture);
                SET_STATIC_PIXEL_SHADER_COMBO(PARALLAXOCCLUSION, useParallax);
                SET_STATIC_PIXEL_SHADER_COMBO(WORLD_NORMAL, bWorldNormal);
                SET_STATIC_PIXEL_SHADER_COMBO(LIGHTWARPTEXTURE, bLightwarpTexture);
                SET_STATIC_PIXEL_SHADER_COMBO(WRINKLEMAP, bWrinkleMapping);
                SET_STATIC_PIXEL_SHADER_COMBO(SUBSURFACESCATTERING, bThicknessTexture);
                SET_STATIC_PIXEL_SHADER(pbr_ps30);
            }
            else
            {
                if ( bDecal )
                {
                    DECLARE_STATIC_VERTEX_SHADER(pbr_decal_vs20);
                    SET_STATIC_VERTEX_SHADER(pbr_decal_vs20);
                }
                else
                {
                    DECLARE_STATIC_VERTEX_SHADER(pbr_vs20);
                    SET_STATIC_VERTEX_SHADER_COMBO(WORLD_NORMAL, bWorldNormal);
                    SET_STATIC_VERTEX_SHADER_COMBO(LIGHTMAPPED, bLightMapped);
                    SET_STATIC_VERTEX_SHADER(pbr_vs20);
                }

                DECLARE_STATIC_PIXEL_SHADER(pbr_ps20b);
                SET_STATIC_PIXEL_SHADER_COMBO(FLASHLIGHT, bHasFlashlight);
                SET_STATIC_PIXEL_SHADER_COMBO(FLASHLIGHTDEPTHFILTERMODE, nShadowFilterMode);
                SET_STATIC_PIXEL_SHADER_COMBO(LIGHTMAPPED, bLightMapped);
                SET_STATIC_PIXEL_SHADER_COMBO(USEENVAMBIENT, bUseEnvAmbient);
                SET_STATIC_PIXEL_SHADER_COMBO(EMISSIVE, bHasEmissionTexture);
                SET_STATIC_PIXEL_SHADER_COMBO(SPECULAR, bHasSpecularTexture);
                SET_STATIC_PIXEL_SHADER_COMBO(PARALLAXOCCLUSION, useParallax);
                SET_STATIC_PIXEL_SHADER_COMBO(WORLD_NORMAL, bWorldNormal);
                SET_STATIC_PIXEL_SHADER_COMBO(LIGHTWARPTEXTURE, bLightwarpTexture);
                SET_STATIC_PIXEL_SHADER_COMBO(WRINKLEMAP, bWrinkleMapping);
                SET_STATIC_PIXEL_SHADER_COMBO(SUBSURFACESCATTERING, bThicknessTexture);
                SET_STATIC_PIXEL_SHADER(pbr_ps20b);
            }

            // Setting up fog
            if (bDecal)
                pShaderShadow->FogMode( SHADER_FOGMODE_DISABLED );
            else if (bHasFlashlight)
                FogToBlack();
            else
                DefaultFog(); // I think this is correct

            // HACK HACK HACK - enable alpha writes all the time so that we have them for underwater stuff
            if (!bDecal)
                pShaderShadow->EnableAlphaWrites(bFullyOpaque);
        }
        else // Not snapshotting -- begin dynamic state
        {
            bool bLightingOnly = mat_fullbright.GetInt() == 2 && !IS_FLAG_SET(MATERIAL_VAR_NO_DEBUG_OVERRIDE);

            // Setting up albedo texture
            if (bHasBaseTexture)
            {
                BindTexture(SAMPLER_BASETEXTURE, info.baseTexture, info.baseTextureFrame);
            }
            else
            {
                pShaderAPI->BindStandardTexture(SAMPLER_BASETEXTURE, TEXTURE_GREY);
            }

            // Setting up vmt color
            Vector4D color( 0, 0, 0, 0 );
            if (bHasColor)
            {
                params[info.baseColor]->GetVecValue(color.Base(), 3);
            }
            else
            {
                color.Init( 1, 1, 1 );
            }
            pShaderAPI->SetPixelShaderConstant(PSREG_SELFILLUMTINT, color.Base());

            // Setting up environment map
            if (bHasEnvTexture)
            {
                BindTexture(SAMPLER_ENVMAP, info.envMap, 0);
            }
            else
            {
                pShaderAPI->BindStandardTexture(SAMPLER_ENVMAP, TEXTURE_BLACK);
            }

            // Setting up emissive texture
            if (bHasEmissionTexture)
            {
                BindTexture(SAMPLER_EMISSIVE, info.emissionTexture, 0);
            }
            else
            {
                pShaderAPI->BindStandardTexture(SAMPLER_EMISSIVE, TEXTURE_BLACK);
            }

            // Setting up normal map
            if (bHasNormalTexture)
            {
                BindTexture(SAMPLER_NORMAL, info.bumpMap, info.bumpMapFrame);
            }
            else
            {
                pShaderAPI->BindStandardTexture(SAMPLER_NORMAL, TEXTURE_NORMALMAP_FLAT);
            }

            // Setting up mrao map
            if (bHasMraoTexture)
            {
                BindTexture(SAMPLER_MRAO, info.mraoTexture, 0);
            }
            else
            {
                pShaderAPI->BindStandardTexture(SAMPLER_MRAO, TEXTURE_WHITE);
            }

            if (bHasSpecularTexture)
            {
                BindTexture(SAMPLER_SPECULAR, info.specularTexture, 0);
            }
            else
            {
                pShaderAPI->BindStandardTexture(SAMPLER_SPECULAR, TEXTURE_BLACK);
            }

            if (bThicknessTexture)
            {
                BindTexture(SAMPLER_THICKNESS, info.thicknessTexture, 0);
            }
            else if (bLightwarpTexture)
            {
                BindTexture(SAMPLER_LIGHTWARP, info.lightwarpTexture, 0);
            }

            if (bWrinkleMapping)
            {
                BindTexture(SAMPLER_COMPRESS, info.compressTexture, 0);
                BindTexture(SAMPLER_STRETCH, info.stretchTexture, 0);
                BindTexture(SAMPLER_BUMPCOMPRESS, info.bumpCompressTexture, 0);
                BindTexture(SAMPLER_BUMPSTRETCH, info.bumpStretchTexture, 0);
            }

            // Getting the light state
            LightState_t lightState;
            pShaderAPI->GetDX9LightState(&lightState);

            // Brushes don't need ambient cubes or dynamic lights
            if (!IS_FLAG_SET(MATERIAL_VAR_MODEL))
            {
                lightState.m_bAmbientLight = false;
                lightState.m_nNumLights = 0;
            }

            // Setting up the flashlight related textures and variables
            FlashlightState_t flashlightState;
            VMatrix flashlightWorldToTexture;
            bool bFlashlightShadows = false;
            if (bHasFlashlight)
            {
                Assert(info.flashlightTexture >= 0 && info.flashlightTextureFrame >= 0);
                Assert(params[info.flashlightTexture]->IsTexture());
                BindTexture(SAMPLER_FLASHLIGHT, info.flashlightTexture, info.flashlightTextureFrame);
                ITexture *pFlashlightDepthTexture;
                flashlightState = pShaderAPI->GetFlashlightStateEx(flashlightWorldToTexture, &pFlashlightDepthTexture);
                bFlashlightShadows = flashlightState.m_bEnableShadows && (pFlashlightDepthTexture != NULL);

                SetFlashLightColorFromState(flashlightState, pShaderAPI, false, PSREG_FLASHLIGHT_COLOR);

                if (pFlashlightDepthTexture && g_pConfig->ShadowDepthTexture() && flashlightState.m_bEnableShadows)
                {
                    BindTexture(SAMPLER_SHADOWDEPTH, pFlashlightDepthTexture, 0);
                    pShaderAPI->BindStandardTexture(SAMPLER_RANDOMROTATION, TEXTURE_SHADOW_NOISE_2D);
                }
            }

            // Getting fog info
            MaterialFogMode_t fogType = pShaderAPI->GetSceneFogMode();
            int fogIndex = (fogType == MATERIAL_FOG_LINEAR_BELOW_FOG_Z) ? 1 : 0;

            // Getting skinning info
            int numBones = pShaderAPI->GetCurrentNumBones();

            // Some debugging stuff
            bool bWriteDepthToAlpha = false;
            bool bWriteWaterFogToAlpha = false;
            if (bFullyOpaque)
            {
                bWriteDepthToAlpha = pShaderAPI->ShouldWriteDepthToDestAlpha();
                bWriteWaterFogToAlpha = (fogType == MATERIAL_FOG_LINEAR_BELOW_FOG_Z);
                AssertMsg(!(bWriteDepthToAlpha && bWriteWaterFogToAlpha),
                        "Can't write two values to alpha at the same time.");
            }

            float vEyePos_SpecExponent[4];
            pShaderAPI->GetWorldSpaceCameraPosition(vEyePos_SpecExponent);

            // Determining the max level of detail for the envmap
            int iEnvMapLOD = 6;
            auto envTexture = params[info.envMap]->GetTextureValue();
            if (envTexture)
            {
                // Get power of 2 of texture width
                int width = envTexture->GetMappingWidth();
                int mips = 0;
                while (width >>= 1)
                    ++mips;

                // Cubemap has 4 sides so 2 mips less
                iEnvMapLOD = mips;
            }

            // Dealing with very high and low resolution cubemaps
            if (iEnvMapLOD > 12)
                iEnvMapLOD = 12;
            if (iEnvMapLOD < 4)
                iEnvMapLOD = 4;

            // This has some spare space
            vEyePos_SpecExponent[3] = iEnvMapLOD;
            pShaderAPI->SetPixelShaderConstant(PSREG_EYEPOS_SPEC_EXPONENT, vEyePos_SpecExponent, 1);

            // Setting lightmap texture
            if (bLightMapped)
                s_pShaderAPI->BindStandardTexture(SAMPLER_LIGHTMAP, TEXTURE_LIGHTMAP);

            // Setting up dynamic vertex shader
            int nDynamicLights = bDecal ? 0 : lightState.m_nNumLights;
            if ( bSM30 )
            {
                if ( bDecal )
                {
                    DECLARE_DYNAMIC_VERTEX_SHADER(pbr_decal_vs30);
                    SET_DYNAMIC_VERTEX_SHADER(pbr_decal_vs30);
                }
                else
                {
                    DECLARE_DYNAMIC_VERTEX_SHADER(pbr_vs30);
                    SET_DYNAMIC_VERTEX_SHADER_COMBO(DOWATERFOG, fogIndex);
                    SET_DYNAMIC_VERTEX_SHADER_COMBO(SKINNING, numBones > 0);
                    SET_DYNAMIC_VERTEX_SHADER_COMBO(COMPRESSED_VERTS, (int)vertexCompression);
                    SET_DYNAMIC_VERTEX_SHADER_COMBO(NUM_LIGHTS, nDynamicLights);
                    SET_DYNAMIC_VERTEX_SHADER(pbr_vs30);
                }

                DECLARE_DYNAMIC_PIXEL_SHADER(pbr_ps30);
                SET_DYNAMIC_PIXEL_SHADER_COMBO(NUM_LIGHTS, nDynamicLights);
                SET_DYNAMIC_PIXEL_SHADER_COMBO(WRITEWATERFOGTODESTALPHA, bWriteWaterFogToAlpha);
                SET_DYNAMIC_PIXEL_SHADER_COMBO(WRITE_DEPTH_TO_DESTALPHA, bWriteDepthToAlpha);
                SET_DYNAMIC_PIXEL_SHADER_COMBO(PIXELFOGTYPE, pShaderAPI->GetPixelFogCombo());
                SET_DYNAMIC_PIXEL_SHADER_COMBO(FLASHLIGHTSHADOWS, bFlashlightShadows);
                SET_DYNAMIC_PIXEL_SHADER_COMBO(UBERLIGHT, 0);
                SET_DYNAMIC_PIXEL_SHADER(pbr_ps30);
            }
            else
            {
                if ( bDecal )
                {
                    DECLARE_DYNAMIC_VERTEX_SHADER(pbr_decal_vs20);
                    SET_DYNAMIC_VERTEX_SHADER(pbr_decal_vs20);
                }
                else
                {
                    DECLARE_DYNAMIC_VERTEX_SHADER(pbr_vs20);
                    SET_DYNAMIC_VERTEX_SHADER_COMBO(DOWATERFOG, fogIndex);
                    SET_DYNAMIC_VERTEX_SHADER_COMBO(SKINNING, numBones > 0);
                    SET_DYNAMIC_VERTEX_SHADER_COMBO(COMPRESSED_VERTS, (int)vertexCompression);
                    SET_DYNAMIC_VERTEX_SHADER_COMBO(NUM_LIGHTS, nDynamicLights);
                    SET_DYNAMIC_VERTEX_SHADER(pbr_vs20);
                }

                DECLARE_DYNAMIC_PIXEL_SHADER(pbr_ps20b);
                SET_DYNAMIC_PIXEL_SHADER_COMBO(NUM_LIGHTS, nDynamicLights);
                SET_DYNAMIC_PIXEL_SHADER_COMBO(WRITEWATERFOGTODESTALPHA, bWriteWaterFogToAlpha);
                SET_DYNAMIC_PIXEL_SHADER_COMBO(WRITE_DEPTH_TO_DESTALPHA, bWriteDepthToAlpha);
                SET_DYNAMIC_PIXEL_SHADER_COMBO(PIXELFOGTYPE, pShaderAPI->GetPixelFogCombo());
                SET_DYNAMIC_PIXEL_SHADER_COMBO(FLASHLIGHTSHADOWS, bFlashlightShadows);
                SET_DYNAMIC_PIXEL_SHADER_COMBO(UBERLIGHT, 0);
                SET_DYNAMIC_PIXEL_SHADER(pbr_ps20b);
            }

            // Setting up base texture transform
            SetVertexShaderTextureTransform(VERTEX_SHADER_SHADER_SPECIFIC_CONST_0, info.baseTextureTransform);

            // Handle mat_fullbright 2 (diffuse lighting only)
            if (bLightingOnly)
            {
                pShaderAPI->BindStandardTexture(SAMPLER_BASETEXTURE, TEXTURE_GREY); // Basecolor
            }

            // Handle mat_specular 0 (no envmap reflections)
            if (!mat_specular.GetBool())
            {
                pShaderAPI->BindStandardTexture(SAMPLER_ENVMAP, TEXTURE_BLACK); // Envmap
            }

            // Sending fog info to the pixel shader
            pShaderAPI->SetPixelShaderFogParams(PSREG_FOG_PARAMS);

            // No SSAO texture on this SDK.
            pShaderAPI->BindStandardTexture( SAMPLER_SSAO, TEXTURE_WHITE );

            // Metalness, roughtness, ambient occlusion, SSAO Factors
            float vMRAOFactors[4] =
            {
                GetFloatParam( info.metalnessFactor, params, 1.0f ),
                GetFloatParam( info.roughnessFactor, params, 1.0f ),
                GetFloatParam( info.aoFactor, params, 1.0f ),
                GetFloatParam( info.ssaoFactor, params, 1.0f )
            };
            pShaderAPI->SetPixelShaderConstant( bSM30 ? PSREG_PBR_MRAO_FACTORS : PSREG_PBR_MRAO_FACTORS_PS20B, vMRAOFactors, 1 );

            // Emissive, specular factors, SSS intensity and power scale 
            float vExtraFactors[4] =
            {
                GetFloatParam( info.emissiveFactor, params, 1.0f ),
                GetFloatParam( info.specularFactor, params, 1.0f ),
                GetFloatParam( info.sssIntensity, params, 1.0f ),
                GetFloatParam( info.sssPowerScale, params, 1.0f ),
            };
            pShaderAPI->SetPixelShaderConstant( bSM30 ? PSREG_PBR_EXTRA_FACTORS : PSREG_PBR_EXTRA_FACTORS_PS20B, vExtraFactors, 1 );

            if ( bSM30 )
            {
                float vSSSColor[4] = { 0, 0, 0, 0 };
                if ( info.sssColor != -1 )
                    params[info.sssColor]->GetVecValue( vSSSColor, 3 );
                pShaderAPI->SetPixelShaderConstant( PSREG_PBR_SSS_COLOR, vSSSColor, 1 );
            }

            float vSheen0[4] = { 0, 0, 0, 0 };
            float vSheen1[4] = { 0, 0, 0, 0 };
            float vSheen2[4] = { 0, 0, 0, 0 };
            if ( info.sheenColor != -1 )
                params[info.sheenColor]->GetVecValue( vSheen0, 3 );
            if ( info.sheenColor2 != -1 )
                params[info.sheenColor2]->GetVecValue( vSheen1, 3 );
            if ( info.sheenColor3 != -1 )
                params[info.sheenColor3]->GetVecValue( vSheen2, 3 );
            // VMT colors are gamma, the same space as the gas particles. F0 is linear.
            vSheen0[0] = GammaToLinear( vSheen0[0] );
            vSheen0[1] = GammaToLinear( vSheen0[1] );
            vSheen0[2] = GammaToLinear( vSheen0[2] );
            vSheen1[0] = GammaToLinear( vSheen1[0] );
            vSheen1[1] = GammaToLinear( vSheen1[1] );
            vSheen1[2] = GammaToLinear( vSheen1[2] );
            vSheen2[0] = GammaToLinear( vSheen2[0] );
            vSheen2[1] = GammaToLinear( vSheen2[1] );
            vSheen2[2] = GammaToLinear( vSheen2[2] );
            vSheen0[3] = GetFloatParam( info.sheen, params, 0.0f );

            // This SDK's shaderlib has no per-snapshot PI_ command buffer. Upload here,
            // before sheen. ps20b flashlight sheen lives in c22, and CommitPixelShaderLighting
            // writes c20-c25. The flashlight combo does not read the light array.
            pShaderAPI->SetPixelShaderStateAmbientLightCube( PSREG_AMBIENT_CUBE );
            if ( !bHasFlashlight )
                pShaderAPI->CommitPixelShaderLighting( PSREG_LIGHT_INFO_ARRAY );
            SetModulationPixelShaderDynamicState_LinearColorSpace_LinearScale( PSREG_DIFFUSE_MODULATION, pShaderAPI->GetLightMapScaleFactor() );

            pShaderAPI->SetPixelShaderConstant( bSM30 ? PSREG_PBR_SHEEN_0 : PSREG_PBR_SHEEN_0_PS20B, vSheen0, 1 );
            pShaderAPI->SetPixelShaderConstant( bSM30 ? PSREG_PBR_SHEEN_1 : PSREG_PBR_SHEEN_1_PS20B, vSheen1, 1 );
            int nSheen2Reg = PSREG_PBR_SHEEN_2;
            if ( !bSM30 )
                nSheen2Reg = bHasFlashlight ? PSREG_PBR_SHEEN_2_PS20B_FLASH : PSREG_PBR_SHEEN_2_PS20B_LIGHT;
            pShaderAPI->SetPixelShaderConstant( nSheen2Reg, vSheen2, 1 );

            // More flashlight related stuff
            if (bHasFlashlight)
            {
                float atten[4], pos[4], tweaks[4];
                SetFlashLightColorFromState(flashlightState, pShaderAPI, false, PSREG_FLASHLIGHT_COLOR);

                BindTexture(SAMPLER_FLASHLIGHT, flashlightState.m_pSpotlightTexture, flashlightState.m_nSpotlightTextureFrame);

                // Set the flashlight attenuation factors
                atten[0] = flashlightState.m_fConstantAtten;
                atten[1] = flashlightState.m_fLinearAtten;
                atten[2] = flashlightState.m_fQuadraticAtten;
                atten[3] = flashlightState.m_FarZ;
                pShaderAPI->SetPixelShaderConstant(PSREG_FLASHLIGHT_ATTENUATION, atten, 1);

                // Set the flashlight origin
                pos[0] = flashlightState.m_vecLightOrigin[0];
                pos[1] = flashlightState.m_vecLightOrigin[1];
                pos[2] = flashlightState.m_vecLightOrigin[2];
                pShaderAPI->SetPixelShaderConstant(PSREG_FLASHLIGHT_POSITION_RIM_BOOST, pos, 1);

                pShaderAPI->SetPixelShaderConstant(PSREG_FLASHLIGHT_TO_WORLD_TEXTURE, flashlightWorldToTexture.Base(), 4);

                // Tweaks associated with a given flashlight
                tweaks[0] = ShadowFilterFromState(flashlightState);
                tweaks[1] = ShadowAttenFromState(flashlightState);
                HashShadow2DJitter(flashlightState.m_flShadowJitterSeed, &tweaks[2], &tweaks[3]);
                pShaderAPI->SetPixelShaderConstant(PSREG_ENVMAP_TINT__SHADOW_TWEAKS, tweaks, 1);
            }

            // c27 stays empty on ps20b so FXC can park literals. Parallax is SM3 only.
            if ( bSM30 )
            {
                float flParams[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
                flParams[0] = GetFloatParam(info.parallaxDepth, params, 3.0f);
                flParams[1] = GetFloatParam(info.parallaxCenter, params, 3.0f);
                pShaderAPI->SetPixelShaderConstant(PSREG_SHADER_CONTROLS, flParams, 1);
            }

        }

        // Actually draw the shader
       Draw();
    };

// Closing it off
END_SHADER;