// Thorn_Scene: the object a SCENE entity is bound to (room ambient colour, fog and reverb
// facets). The class is declared in gf_thorn_scene.h.
//
// The room ambient colour and the room fog state are defined here too.
//
// Retail: freelancer.exe, class Thorn_Scene.

#include "GameFlow/Thorn/gf_thorn_scene.h"

#include "DALib.h"
#include "common_newchar.h"
#include "Common/Graphics/engine_light.h"
#include "Core/game_options.h"
#include "Interface/win3d_immediate.h"
#include "render/IRenderPipeline.h"
#include "soundmanager.h"

#include <math.h>
#include <string.h>
#include <cstdint>
#include <cstring>

void GfSetSceneAmbient(float R, float G, float B)
{
    // FUN_00556f20.
    unsigned char Rgb[3];
    if (GetGameOption(kGameOptLighting) == 0)
    {
        Rgb[0] = 0xff;
        Rgb[1] = 0xff;
        Rgb[2] = 0xff;
        EngineLightSetAmbientRgbBytes(Rgb);
        return;
    }
    // Per channel * 255.0 (.rdata 0x005c89c0) + 0.5 (.rdata 0x005c75e8), floor, low byte kept.
    Rgb[0] = static_cast<unsigned char>(
        static_cast<int>(floor(static_cast<double>(R) * 255.0 + 0.5)));
    Rgb[1] = static_cast<unsigned char>(
        static_cast<int>(floor(static_cast<double>(G) * 255.0 + 0.5)));
    Rgb[2] = static_cast<unsigned char>(
        static_cast<int>(floor(static_cast<double>(B) * 255.0 + 0.5)));
    EngineLightSetAmbientRgbBytes(Rgb);
}

// ---------------------------------------------------------------------------
// DAT_0066d2a8 -- the room fog state.
// ---------------------------------------------------------------------------

FGfFogState G_GfFog = {0, 0, 0.0f, 0.0f, 0.0f, 0, 0};

void GfFogReset()
{
    // FUN_004546d0 (and the static initializer LAB_00454220, same seven stores).
    G_GfFog.bOn = 0;
    G_GfFog.Color = 0;
    G_GfFog.Start = 0.0f;
    G_GfFog.End = 0.0f;
    G_GfFog.Density = 0.0f;
    G_GfFog.TableMode = 0;
    G_GfFog.VertexMode = 0;
}

void GfFogSetOn(unsigned char bOn)
{
    // LAB_00454450: RtcSlider::is_enabled("fog") is always asked first; on only when both.
    bool const bSlider = RtcSlider::is_enabled("fog");
    G_GfFog.bOn = (bOn != 0 && bSlider) ? 1 : 0;
}

bool GfFogIsActive()
{
    // FUN_00454700 (LAB_00454480 writes the same answer through its out byte).
    if (G_GfFog.bOn == 0)
        return false;
    if (GetGameOption(kGameOptEffectsGroup) == 0)
        return false;
    if (GetGameOption(kGameOptNebula) == 0)
        return false;
    if (G_GfFog.TableMode == 0)
        return true;
    // The call's result is not looked at.
    unsigned long Ability = 0;
    DALib::Pipeline->QueryDeviceAbility(0xd, &Ability);
    return Ability != 0;
}

void GfFogSetColor(int const* Rgb3)
{
    // LAB_00454500: the low byte of each int, 0x00RRGGBB.
    unsigned const R = static_cast<unsigned>(Rgb3[0]) & 0xffu;
    unsigned const G = static_cast<unsigned>(Rgb3[1]) & 0xffu;
    unsigned const B = static_cast<unsigned>(Rgb3[2]) & 0xffu;
    G_GfFog.Color = (((R << 8) | G) << 8) | B;
}

void GfFogGetColor(int* Rgb3)
{
    // LAB_00454530.
    Rgb3[0] = static_cast<int>((G_GfFog.Color >> 16) & 0xffu);
    Rgb3[1] = static_cast<int>((G_GfFog.Color >> 8) & 0xffu);
    Rgb3[2] = static_cast<int>(G_GfFog.Color & 0xffu);
}

void GfFogSetRange(float Start, float End, float Density)
{
    // LAB_00454570.
    GfFogSetRangeValue(&Start, &End, &Density);
}

void GfFogSetRangeValue(const float* Start, const float* End, const float* Density)
{
    // LAB_00454570 loads all three DWORDs before publishing any global.
    unsigned int RangeWords[3];
    std::memcpy(&RangeWords[0], Start, sizeof(RangeWords[0]));
    std::memcpy(&RangeWords[1], End, sizeof(RangeWords[1]));
    std::memcpy(&RangeWords[2], Density, sizeof(RangeWords[2]));
    std::memcpy(&G_GfFog.Start, &RangeWords[0], sizeof(RangeWords[0]));
    std::memcpy(&G_GfFog.End, &RangeWords[1], sizeof(RangeWords[1]));
    std::memcpy(&G_GfFog.Density, &RangeWords[2], sizeof(RangeWords[2]));
}

void GfFogGetRange(float* Start, float* End, float* Density)
{
    // LAB_004545a0.
    *Start = G_GfFog.Start;
    *End = G_GfFog.End;
    *Density = G_GfFog.Density;
}

void GfFogSetMode(unsigned char bTable, unsigned Mode)
{
    // LAB_004545d0: the mode goes to the table slot or the vertex slot, the other is zeroed.
    if (bTable != 0)
    {
        G_GfFog.TableMode = Mode;
        G_GfFog.VertexMode = 0;
        return;
    }
    G_GfFog.TableMode = 0;
    G_GfFog.VertexMode = Mode;
}

void GfFogGetMode(unsigned char* bTable, unsigned* Mode)
{
    // LAB_00454600: a non-zero vertex mode wins.
    if (G_GfFog.VertexMode != 0)
    {
        *bTable = 0;
        *Mode = G_GfFog.VertexMode;
        return;
    }
    *bTable = 1;
    *Mode = G_GfFog.TableMode;
}

void GfFogApply()
{
    // FUN_00454760 -> FUN_00454250(this = DAT_0066d2a8). The gate is FUN_00454700's, inlined.
    if (!GfFogIsActive())
    {
        Win3DDisable(kWin3DFog); // FUN_00421ed0
        return;
    }
    IRenderPipeline* Pipe = DALib::Pipeline;
    int Bits = 0;
    Pipe->SetRenderState(D3DRS_FOGENABLE, 1);
    Pipe->SetRenderState(D3DRS_FOGCOLOR, static_cast<int>(G_GfFog.Color));
    memcpy(&Bits, &G_GfFog.Start, sizeof(Bits));
    Pipe->SetRenderState(D3DRS_FOGSTART, Bits);
    memcpy(&Bits, &G_GfFog.End, sizeof(Bits));
    Pipe->SetRenderState(D3DRS_FOGEND, Bits);
    memcpy(&Bits, &G_GfFog.Density, sizeof(Bits));
    Pipe->SetRenderState(D3DRS_FOGDENSITY, Bits);
    Pipe->SetRenderState(D3DRS_FOGTABLEMODE, static_cast<int>(G_GfFog.TableMode));
    Pipe->SetRenderState(D3DRS_FOGVERTEXMODE, static_cast<int>(G_GfFog.VertexMode));
}

// FUN_00454390. Retail copies 0xf dwords from Desc+0x44 to a local and keeps the first three;
// the other twelve are never read.
FThorn_Scene::FThorn_Scene(Csys const& ScriptFrame, FGfScript* InOwner, FThornEntitySnap const* Desc)
    : FThornComponent(ScriptFrame, InOwner, Desc)
{
    unsigned int Blob[15];
    int Index = 0;
    for (Index = 0; Index < 15; ++Index)
        Blob[Index] = Desc->SceneBlob[Index];
    memcpy(&Ambient, Blob, sizeof(Ambient));
}

// LAB_00454450.
GENRESULT DACOM_API FThorn_Scene::SetOn(unsigned char On)
{
    GfFogSetOn(On);
    return GR_OK;
}

// LAB_00454480. The FUN_00454700 answer (the fog really in effect), not the stored byte.
GENRESULT DACOM_API FThorn_Scene::GetOn(unsigned char* OutOn)
{
    *OutOn = GfFogIsActive() ? 1 : 0;
    return GR_OK;
}

// LAB_00454500.
GENRESULT DACOM_API FThorn_Scene::SetColor(int const* Rgb3)
{
    GfFogSetColor(Rgb3);
    return GR_OK;
}

// LAB_00454530.
GENRESULT DACOM_API FThorn_Scene::GetColor(int* OutRgb3)
{
    GfFogGetColor(OutRgb3);
    return GR_OK;
}

// LAB_00454570.
GENRESULT DACOM_API FThorn_Scene::SetRange(float Start, float End, float Density)
{
    return SetRangeValue(&Start, &End, &Density);
}

GENRESULT DACOM_API FThorn_Scene::SetRangeValue(const float* Start, const float* End, const float* Density)
{
    GfFogSetRangeValue(Start, End, Density);
    return GR_OK;
}

// LAB_004545a0.
GENRESULT DACOM_API FThorn_Scene::GetRange(float* OutStart, float* OutEnd, float* OutDensity)
{
    GfFogGetRange(OutStart, OutEnd, OutDensity);
    return GR_OK;
}

// LAB_004545d0.
GENRESULT DACOM_API FThorn_Scene::SetTableMode(unsigned char Table, unsigned int Mode)
{
    GfFogSetMode(Table, Mode);
    return GR_OK;
}

// LAB_00454600.
GENRESULT DACOM_API FThorn_Scene::GetTableMode(unsigned char* OutTable, unsigned int* OutMode)
{
    GfFogGetMode(OutTable, OutMode);
    return GR_OK;
}

// FUN_00454640. Through the facet's own vtable, in this order.
GENRESULT DACOM_API FThorn_Scene::SetPacked(FThornFog8 const* Packed)
{
    IFogControl* const Fog = static_cast<IFogControl*>(this);
    Fog->SetOn(Packed->On);
    Fog->SetColor(Packed->Color);
    float RangeValues[3];
    std::memcpy(RangeValues, &Packed->Start, sizeof(RangeValues));
    Fog->SetRangeValue(&RangeValues[0], &RangeValues[1], &RangeValues[2]);
    Fog->SetTableMode(Packed->Table, Packed->Mode);
    return GR_OK;
}

// FUN_00454690.
GENRESULT DACOM_API FThorn_Scene::GetPacked(FThornFog8* Out)
{
    IFogControl* const Fog = static_cast<IFogControl*>(this);
    float* const Range = &Out->Start;
    Fog->GetOn(&Out->On);
    Fog->GetColor(Out->Color);
    Fog->GetRange(&Range[0], &Range[1], &Range[2]);
    Fog->GetTableMode(&Out->Table, &Out->Mode);
    return GR_OK;
}

// LAB_00454790. DALib::Sound slot 11 with the four dwords as given.
GENRESULT DACOM_API FThorn_Scene::SetReverb(unsigned int Environment, float Volume, float Decay,
                                           float Damping)
{
    if (DALib::Sound != nullptr)
        DALib::Sound->SetEaxPreview(static_cast<int>(Environment), Volume, Decay, Damping);
    return GR_OK;
}

// LAB_004547c0. DALib::Sound slot 12.
GENRESULT DACOM_API FThorn_Scene::GetReverb(float* OutEnvironment, float* OutVolume,
                                           float* OutDecay, float* OutDamping)
{
    if (DALib::Sound != nullptr)
        DALib::Sound->GetEaxPreview(reinterpret_cast<unsigned long*>(OutEnvironment),
                                    reinterpret_cast<unsigned long*>(OutVolume),
                                    reinterpret_cast<unsigned long*>(OutDecay),
                                    reinterpret_cast<unsigned long*>(OutDamping));
    return GR_OK;
}

// FUN_00450870.
InstanceIndex FThorn_Scene::GetEngineInstance()
{
    return static_cast<intptr_t>(-1);
}

// LAB_00453ec0 (ICF-shared with Thorn_Psys geo slot 3).
GENRESULT DACOM_API FThorn_Scene::SetAmbient(float const* Rgb3)
{
    Ambient.r = Rgb3[0];
    Ambient.g = Rgb3[1];
    Ambient.b = Rgb3[2];
    return GR_OK;
}

// LAB_00454770 (ICF-shared with Thorn_Psys geo slot 5).
GENRESULT DACOM_API FThorn_Scene::GetAmbient(float* OutRgb3)
{
    OutRgb3[0] = Ambient.r;
    OutRgb3[1] = Ambient.g;
    OutRgb3[2] = Ambient.b;
    return GR_OK;
}
