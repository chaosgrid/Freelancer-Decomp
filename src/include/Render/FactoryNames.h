// Factory registration names of the RENDER DLLs: the strings RegisterComponent and CreateInstance
// take, not interface ids (those are in dacom_iids.h).
//
// Sources: docs/re/render.md and docs/re/shading.md. The names are retail's; none were invented.

#pragma once

// Factory registration names for RENDER DLLs -- the strings RegisterComponent /
// CreateInstance take, not interface ids (those are in dacom_iids.h).
// Sources: docs/re/render.md, docs/re/shading.md.
// Do not invent names.

namespace Render
{
namespace Factory
{
    // RP8
    static const char g_DirectX8[] = "DirectX8";
    // RP9 (port-only Direct3D 9 mirror of RP8; docs/re/rp9.md)
    static const char g_DirectX9[] = "DirectX9";

    // Shading libraries / services
    static const char g_TextureLibrary[] = "TextureLibrary";
    static const char g_MaterialLibrary[] = "MaterialLibrary";
    static const char g_MaterialBatcher[] = "MaterialBatcher";
    static const char g_MaterialAnimation[] = "MaterialAnimation";
    static const char g_BatchedMaterial[] = "BatchedMaterial";

    // Shading IMaterial types
    static const char g_DcDt[] = "DcDt";
    static const char g_DcDtEc[] = "DcDtEc";
    static const char g_DcDtOcOt[] = "DcDtOcOt";
    static const char g_DcDtEcOcOt[] = "DcDtEcOcOt";
    static const char g_DcDtTwo[] = "DcDtTwo";
    static const char g_DcDtEcTwo[] = "DcDtEcTwo";
    static const char g_DcDtOcOtTwo[] = "DcDtOcOtTwo";
    static const char g_DcDtEcOcOtTwo[] = "DcDtEcOcOtTwo";
    static const char g_DcDtEt[] = "DcDtEt";
    static const char g_EcEt[] = "EcEt";
    static const char g_EcEtTwo[] = "EcEtTwo";
    static const char g_AtmosphereMaterial[] = "AtmosphereMaterial";
    static const char g_Nebula[] = "Nebula";
    static const char g_NebulaTwo[] = "NebulaTwo";
    static const char g_NullMaterial[] = "NullMaterial";
    static const char g_LightMap[] = "LightMap";
    static const char g_DetailMapMaterial[] = "DetailMapMaterial";
    static const char g_DetailMap2Dm1Msk2PassMaterial[] = "DetailMap2Dm1Msk2PassMaterial";
    static const char g_IllumDetailMapMaterial[] = "IllumDetailMapMaterial";
    static const char g_Masked2DetailMapMaterial[] = "Masked2DetailMapMaterial";
    static const char g_BtDetailMapMaterial[] = "BtDetailMapMaterial";
    static const char g_BtDetailMapTwoMaterial[] = "BtDetailMapTwoMaterial";

    // RendComp
    static const char g_RenderManager[] = "RenderManager";
    static const char g_TriMesh[] = "TriMesh";
    static const char g_SphereMesh[] = "SphereMesh";
    static const char g_VMesh[] = "VMesh";
    static const char g_VMeshLibrary[] = "VMeshLibrary";
    static const char g_VMeshWire[] = "VMeshWire";

    // ximage
    static const char g_BigImage[] = "BigImage";

    // flmaterials
    static const char g_BackdropMaterial[] = "BackdropMaterial";
    static const char g_StarsphereMaterial[] = "StarsphereMaterial";
    static const char g_CloakMaterial[] = "CloakMaterial";
    static const char g_ColorizeMaterial[] = "ColorizeMaterial";
    static const char g_EngineGlowMaterial[] = "EngineGlowMaterial";
    static const char g_EnvMapMaterial[] = "EnvMapMaterial";
    static const char g_ExclusionZoneMaterial[] = "ExclusionZoneMaterial";
    static const char g_GlassMaterial[] = "GlassMaterial";
    static const char g_HighGlassMaterial[] = "HighGlassMaterial";
    static const char g_GFGlassMaterial[] = "GFGlassMaterial";
    static const char g_HUDIconMaterial[] = "HUDIconMaterial";
    static const char g_HUDAnimMaterial[] = "HUDAnimMaterial";
    static const char g_NomadMaterial[] = "NomadMaterial";
    static const char g_NomadMaterialNoBendy[] = "NomadMaterialNoBendy";
    static const char g_PlanetWaterMaterial[] = "PlanetWaterMaterial";
    static const char g_ShadowMaterial[] = "ShadowMaterial";
    static const char g_VisibleCounterMaterial[] = "VisibleCounterMaterial";
    static const char g_WireMaterial[] = "WireMaterial";
    static const char g_WireMaterial2[] = "WireMaterial2";
    static const char g_FLAppearance[] = "FLAppearance";
}
}
