// CThornScene: the object a SCENE entity of a Thorn script is bound to.
//
// The room ambient colour (GFSetSceneAmbient) and the room fog state (g_GFFog, GfFog*) are
// declared here too.
//
// Retail: freelancer.exe, class Thorn_Scene.

#pragma once

// A scene carries the ambient colour of the room (m_Ambient, the first three values of the
// entity's scene blob) and answers Thorn's fog and reverb facets. Neither facet looks at the
// object: fog reads and writes the room fog state (g_GFFog, below), reverb goes straight to
// DALib::g_Sound's reverb preview. It adds SetAmbient / GetAmbient of its own.
//
// The spawn (GFScript::Spawn) remembers the last scene it made and hands it to every spawned
// object through SetScene; CRoomObject::GetAmbientOverride reads the colour of the scene it was
// given.
//
// NAME. This is an exe-only class and must not be confused with thorn.dll's own scene,
// ThornScene (src/Engine/Thorn/ThornScene.h) -- nothing crosses between the two.

#include "EngBase/IEngineInstance.h"
#include "ThornComponent.h"
#include "Common/ColorRGB.h"

// The scene ambient. With the LIGHTING game option off it is full white; otherwise each channel
// is floor(c * 255 + 0.5) truncated to a byte. Either way the three bytes go to
// EngineLightSetAmbientRGBBytes (D3DRS_AMBIENT). Callers are the RoomControl draw passes
// (RoomControl.cpp).
void GFSetSceneAmbient(float r, float g, float b);

// The room fog state. The Thorn fog facet (CThornScene) writes it, GFFogApply applies it once
// per room draw, GFFogIsActive tells the per-object draw whether fog is on, and the RoomControl
// constructor clears it (GFFogReset).
struct GFFogState
{
    unsigned char On;
    unsigned Color;          // 0x00RRGGBB
    float Start;
    float End;
    float Density;
    unsigned TableMode;
    unsigned VertexMode;
};

extern GFFogState g_GFFog;

void GFFogReset();
void GFFogSetOn(unsigned char on);
bool GFFogIsActive();
void GFFogSetColor(int const* rgb3);
void GFFogGetColor(int* rgb3);
void GFFogSetRangeValue(const float* start, const float* end, const float* density);
void GFFogGetRange(float* start, float* end, float* density);
void GFFogSetMode(unsigned char table, unsigned mode);
void GFFogGetMode(unsigned char* table, unsigned* mode);
void GFFogApply();

struct CThornScene : CThornComponent
{
    CThornScene(Csys const& scriptFrame, GFScript* inOwner, ThornEntitySnap const* desc);

    // IFogControl (none of them reads the object)
    Genresult DACOM_API SetOn(unsigned char on) override;
    Genresult DACOM_API GetOn(unsigned char* outOn) override;
    Genresult DACOM_API SetColor(int const* rgb3) override;
    Genresult DACOM_API GetColor(int* outRGB3) override;
    Genresult DACOM_API SetRange(float start, float end, float density) override;
    Genresult DACOM_API GetRange(float* outStart, float* outEnd,
                                 float* outDensity) override;
    Genresult DACOM_API SetTableMode(unsigned char table, unsigned int mode) override;
    Genresult DACOM_API GetTableMode(unsigned char* outTable,
                                     unsigned int* outMode) override;
    Genresult DACOM_API SetPacked(ThornFog8 const* packed) override;
    Genresult DACOM_API GetPacked(ThornFog8* out) override;
    Genresult DACOM_API SetRangeValue(const float* start, const float* end,
                                      const float* density) override;

    // IReverbControl
    Genresult DACOM_API SetReverb(unsigned int environment, float volume, float decay,
                                  float damping) override;
    Genresult DACOM_API GetReverb(float* outEnvironment, float* outVolume, float* outDecay,
                                  float* outDamping) override;

    // CThornComponent
    InstanceIndex GetEngineInstance() override;

    // The scene's own virtual functions. Nothing calls either; CRoomObject reads m_Ambient
    // directly.
    virtual Genresult DACOM_API SetAmbient(float const* rgb3);
    virtual Genresult DACOM_API GetAmbient(float* outRGB3);

    // The original shares the bodies of SetAmbient / GetAmbient with CThornPsys::SetPosition /
    // GetPosition, which copy floats; that is why m_Ambient is declared float.
private:
    // Three values copied from the scene blob. The room draw (CRoomObject::GetAmbientOverride)
    // reads them as integers 0..255 and divides by 255; SetAmbient / GetAmbient copy them as
    // floats.
    ColorRGB m_Ambient;
};
