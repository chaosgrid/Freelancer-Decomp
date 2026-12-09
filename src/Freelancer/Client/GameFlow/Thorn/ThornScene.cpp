// Thorn_Scene: the object a SCENE entity is bound to (room ambient colour, fog and reverb
// facets). The class is declared in ThornScene.h.
//
// The room ambient colour and the room fog state are defined here too.
//
// Retail: freelancer.exe, class Thorn_Scene.

#include "ThornScene.h"
#include "Port/BitCast.h"

#include "DALib/DALib.h"
#include "Common/NewCharDB.h"
#include "Common/RTCSlider.h"
#include "Common/Graphics/EngineLight.h"
#include "Core/GameOptions.h"
#include "Common/Graphics/OpenGL.h"
#include "Render/IRenderPipeline.h"
#include "SoundManager/SoundManager.h"

#include <math.h>
#include <string.h>
#include <cstdint>
#include <cstring>

// Retail: 0x00556f20
void GFSetSceneAmbient(float r, float g, float b)
{
    unsigned char rgb[3];
    if (GetGameOption(GAME_OPT_LIGHTING) == 0)
    {
        rgb[0] = 0xff;
        rgb[1] = 0xff;
        rgb[2] = 0xff;
        EngineLightSetAmbientRGBBytes(rgb);
        return;
    }
    // Per channel * 255.0 (.rdata 0x005c89c0) + 0.5 (.rdata 0x005c75e8), floor, low byte kept.
    rgb[0] = (unsigned char)(
        (int)floor((double)r * 255.0 + 0.5));
    rgb[1] = (unsigned char)(
        (int)floor((double)g * 255.0 + 0.5));
    rgb[2] = (unsigned char)(
        (int)floor((double)b * 255.0 + 0.5));
    EngineLightSetAmbientRGBBytes(rgb);
}

// ---------------------------------------------------------------------------
// DAT_0066d2a8 -- the room fog state.
// ---------------------------------------------------------------------------

GFFogState g_GFFog = {0, 0, 0.0f, 0.0f, 0.0f, 0, 0};

void GFFogReset()
{
    // FUN_004546d0 (and the static initializer LAB_00454220, same seven stores).
    g_GFFog.On = 0;
    g_GFFog.Color = 0;
    g_GFFog.Start = 0.0f;
    g_GFFog.End = 0.0f;
    g_GFFog.Density = 0.0f;
    g_GFFog.TableMode = 0;
    g_GFFog.VertexMode = 0;
}

void GFFogSetOn(unsigned char on)
{
    // LAB_00454450: RtcSlider::is_enabled("fog") is always asked first; on only when both.
    bool const slider = RtcSlider::IsEnabled("fog");
    g_GFFog.On = (on != 0 && slider) ? 1 : 0;
}

bool GFFogIsActive()
{
    // FUN_00454700 (LAB_00454480 writes the same answer through its out byte).
    if (g_GFFog.On == 0)
        return false;
    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0)
        return false;
    if (GetGameOption(GAME_OPT_NEBULA) == 0)
        return false;
    if (g_GFFog.TableMode == 0)
        return true;
    // The call's result is not looked at.
    unsigned long ability = 0;
    DALib::g_Pipeline->QueryDeviceAbility(0xd, &ability);
    return ability != 0;
}

void GFFogSetColor(int const* rgb3)
{
    // LAB_00454500: the low byte of each int, 0x00RRGGBB.
    unsigned const r = (unsigned)rgb3[0] & 0xff;
    unsigned const g = (unsigned)rgb3[1] & 0xff;
    unsigned const b = (unsigned)rgb3[2] & 0xff;
    g_GFFog.Color = (((r << 8) | g) << 8) | b;
}

// Retail: 0x00454530
void GFFogGetColor(int* rgb3)
{
    rgb3[0] = (int)((g_GFFog.Color >> 16) & 0xff);
    rgb3[1] = (int)((g_GFFog.Color >> 8) & 0xff);
    rgb3[2] = (int)(g_GFFog.Color & 0xff);
}

void GFFogSetRangeValue(const float* start, const float* end, const float* density)
{
    // LAB_00454570 reads all three values before publishing any global.
    float const newStart = *start;
    float const newEnd = *end;
    float const newDensity = *density;
    g_GFFog.Start = newStart;
    g_GFFog.End = newEnd;
    g_GFFog.Density = newDensity;
}

// Retail: 0x004545a0
void GFFogGetRange(float* start, float* end, float* density)
{
    *start = g_GFFog.Start;
    *end = g_GFFog.End;
    *density = g_GFFog.Density;
}

void GFFogSetMode(unsigned char table, unsigned mode)
{
    // LAB_004545d0: the mode goes to the table slot or the vertex slot, the other is zeroed.
    if (table != 0)
    {
        g_GFFog.TableMode = mode;
        g_GFFog.VertexMode = 0;
        return;
    }
    g_GFFog.TableMode = 0;
    g_GFFog.VertexMode = mode;
}

void GFFogGetMode(unsigned char* table, unsigned* mode)
{
    // LAB_00454600: a non-zero vertex mode wins.
    if (g_GFFog.VertexMode != 0)
    {
        *table = 0;
        *mode = g_GFFog.VertexMode;
        return;
    }
    *table = 1;
    *mode = g_GFFog.TableMode;
}

void GFFogApply()
{
    // FUN_00454760 -> FUN_00454250(this = DAT_0066d2a8). The gate is FUN_00454700's, inlined.
    if (!GFFogIsActive())
    {
        Win3DDisable(WIN3D_FOG);
        return;
    }
    IRenderPipeline* pipe = DALib::g_Pipeline;
    pipe->SetRenderState(D3DRS_FOGENABLE, 1);
    pipe->SetRenderState(D3DRS_FOGCOLOR, (int)g_GFFog.Color);
    pipe->SetRenderState(D3DRS_FOGSTART, BitCast<int>(g_GFFog.Start));
    pipe->SetRenderState(D3DRS_FOGEND, BitCast<int>(g_GFFog.End));
    pipe->SetRenderState(D3DRS_FOGDENSITY, BitCast<int>(g_GFFog.Density));
    pipe->SetRenderState(D3DRS_FOGTABLEMODE, (int)g_GFFog.TableMode);
    pipe->SetRenderState(D3DRS_FOGVERTEXMODE, (int)g_GFFog.VertexMode);
}

// Retail copies 0xf dwords from Desc+0x44 to a local and keeps the first three;
// the other twelve are never read.
// Retail: 0x00454390
CThornScene::CThornScene(Csys const& scriptFrame, GFScript* inOwner, ThornEntitySnap const* desc)
    : CThornComponent(scriptFrame, inOwner, desc)
{
    unsigned int blob[15];
    int index = 0;
    for (index = 0; index < 15; ++index)
        blob[index] = desc->SceneBlob[index];
    memcpy(&m_Ambient, blob, sizeof(m_Ambient));
}

// Retail: 0x00454450
Genresult DACOM_API CThornScene::SetOn(unsigned char on)
{
    GFFogSetOn(on);
    return GR_OK;
}

// LAB_00454480. The FUN_00454700 answer (the fog really in effect), not the stored byte.
Genresult DACOM_API CThornScene::GetOn(unsigned char* outOn)
{
    *outOn = GFFogIsActive() ? 1 : 0;
    return GR_OK;
}

// Retail: 0x00454500
Genresult DACOM_API CThornScene::SetColor(int const* rgb3)
{
    GFFogSetColor(rgb3);
    return GR_OK;
}

// Retail: 0x00454530
Genresult DACOM_API CThornScene::GetColor(int* outRGB3)
{
    GFFogGetColor(outRGB3);
    return GR_OK;
}

// Retail: 0x00454570
Genresult DACOM_API CThornScene::SetRange(float start, float end, float density)
{
    return SetRangeValue(&start, &end, &density);
}

Genresult DACOM_API CThornScene::SetRangeValue(const float* start, const float* end, const float* density)
{
    GFFogSetRangeValue(start, end, density);
    return GR_OK;
}

// Retail: 0x004545a0
Genresult DACOM_API CThornScene::GetRange(float* outStart, float* outEnd, float* outDensity)
{
    GFFogGetRange(outStart, outEnd, outDensity);
    return GR_OK;
}

// Retail: 0x004545d0
Genresult DACOM_API CThornScene::SetTableMode(unsigned char table, unsigned int mode)
{
    GFFogSetMode(table, mode);
    return GR_OK;
}

// Retail: 0x00454600
Genresult DACOM_API CThornScene::GetTableMode(unsigned char* outTable, unsigned int* outMode)
{
    GFFogGetMode(outTable, outMode);
    return GR_OK;
}

// Through the facet's own vtable, in this order.
// Retail: 0x00454640
Genresult DACOM_API CThornScene::SetPacked(ThornFog8 const* packed)
{
    IFogControl* const fog = static_cast<IFogControl*>(this);
    fog->SetOn(packed->On);
    fog->SetColor(packed->Color);
    float rangeValues[3];
    std::memcpy(rangeValues, &packed->Start, sizeof(rangeValues));
    fog->SetRangeValue(&rangeValues[0], &rangeValues[1], &rangeValues[2]);
    fog->SetTableMode(packed->Table, packed->Mode);
    return GR_OK;
}

// Retail: 0x00454690
Genresult DACOM_API CThornScene::GetPacked(ThornFog8* out)
{
    IFogControl* const fog = static_cast<IFogControl*>(this);
    float* const range = &out->Start;
    fog->GetOn(&out->On);
    fog->GetColor(out->Color);
    fog->GetRange(&range[0], &range[1], &range[2]);
    fog->GetTableMode(&out->Table, &out->Mode);
    return GR_OK;
}

// DALib::g_Sound slot 11 with the four dwords as given.
// Retail: 0x00454790
Genresult DACOM_API CThornScene::SetReverb(unsigned int environment, float volume, float decay,
                                           float damping)
{
    if (DALib::g_Sound != nullptr)
        DALib::g_Sound->SetEaxPreview((int)environment, volume, decay, damping);
    return GR_OK;
}

// DALib::g_Sound slot 12.
// Retail: 0x004547c0
Genresult DACOM_API CThornScene::GetReverb(float* outEnvironment, float* outVolume,
                                           float* outDecay, float* outDamping)
{
    if (DALib::g_Sound != nullptr)
        DALib::g_Sound->GetEaxPreview(reinterpret_cast<unsigned long*>(outEnvironment),
                                    reinterpret_cast<unsigned long*>(outVolume),
                                    reinterpret_cast<unsigned long*>(outDecay),
                                    reinterpret_cast<unsigned long*>(outDamping));
    return GR_OK;
}

// Retail: 0x00450870
InstanceIndex CThornScene::GetEngineInstance()
{
    return (intptr_t)(-1);
}

// LAB_00453ec0 (ICF-shared with Thorn_Psys geo slot 3).
Genresult DACOM_API CThornScene::SetAmbient(float const* rgb3)
{
    m_Ambient.r = rgb3[0];
    m_Ambient.g = rgb3[1];
    m_Ambient.b = rgb3[2];
    return GR_OK;
}

// LAB_00454770 (ICF-shared with Thorn_Psys geo slot 5).
Genresult DACOM_API CThornScene::GetAmbient(float* outRGB3)
{
    outRGB3[0] = m_Ambient.r;
    outRGB3[1] = m_Ambient.g;
    outRGB3[2] = m_Ambient.b;
    return GR_OK;
}
