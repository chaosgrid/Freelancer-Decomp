// Thorn_Scene: the object a SCENE entity of a Thorn script is bound to. RTTI .?AUThorn_Scene@@.
//
// The room ambient colour (GFSetSceneAmbient) and the room fog state (g_GFFog, GfFog*) are
// declared here too.
//
// Retail: freelancer.exe, class Thorn_Scene.

#pragma once

// operator new(0x78) in FUN_0044d630, ctor FUN_00454390, identity vtable 0x005cdfec.
//
// A scene carries the ambient colour of the room (+0x6c, the first three dwords of the entity's
// 0x3c-byte tail) and answers Thorn's fog and reverb facets. Neither facet looks at the object:
// fog reads and writes the room fog state DAT_0066d2a8 (g_GFFog, below), reverb goes
// straight to DALib::g_Sound's EAX preview. Its identity table is Thorn_Component's defaults plus
// two stdcall slots of its own, 23 / 24 (the ambient colour set / get).
//
// The spawn (FUN_0044ed90, entity type 9) remembers the last scene it made and hands it to every
// spawned object through identity slot 19; RoomObject's ambient override (FUN_00559590) reads the
// colour at +0x6c of the scene it was given.
//
// NAME. The C++ name is the RTTI name, Thorn_Scene, with the F prefix. It is an exe-only class
// (its RTTI and vtable live in freelancer.exe) and must not be confused with thorn.dll's own
// scene, FThornScene (src/Thorn/ThornScene.h) -- nothing crosses between the two.

#include "EngBase/IEngineInstance.h" // InstanceIndex / ArchetypeIndex
#include "GameFlow/Thorn/gf_thorn_component.h"
#include "../../Common/ColorRGB.h"

// FUN_00556f20(r, g, b) (cdecl, three floats by value): the scene ambient. With the LIGHTING
// game option off it is full white; otherwise each channel is floor(c * 255 + 0.5) truncated to
// a byte. Either way the three bytes go to FUN_00410240 (D3DRS_AMBIENT). Callers are the
// RoomControl draw passes (room_control.cpp).
void GFSetSceneAmbient(float r, float g, float b);

// DAT_0066d2a8 -- the room fog state (ScriptFog unit). The Thorn fog facet (vtable
// 0x005cdec0, LAB_00454450 .. LAB_00454600) writes it, FUN_00454250 applies it once per room
// draw (FUN_00454760), FUN_00454700 tells the per-object draw whether fog is on, and the
// RoomControl ctor clears it (FUN_004546d0).
struct GFFogState
{
    unsigned char on;       // +0x00 DAT_0066d2a8
    unsigned color;          // +0x04 DAT_0066d2ac, 0x00RRGGBB
    float start;             // +0x08 DAT_0066d2b0
    float end;               // +0x0c DAT_0066d2b4
    float density;           // +0x10 DAT_0066d2b8
    unsigned tableMode;      // +0x14 DAT_0066d2bc
    unsigned vertexMode;     // +0x18 DAT_0066d2c0
};

extern GFFogState g_GFFog;

void GFFogReset();                                           // FUN_004546d0 / LAB_00454220
void GFFogSetOn(unsigned char on);                          // LAB_00454450
bool GFFogIsActive();                                        // FUN_00454700 / LAB_00454480
void GFFogSetColor(int const* rgb3);                         // LAB_00454500
void GFFogGetColor(int* rgb3);                               // LAB_00454530
void GFFogSetRangeValue(const float* start, const float* end, const float* density);   // LAB_00454570
void GFFogGetRange(float* start, float* end, float* density); // LAB_004545a0
void GFFogSetMode(unsigned char table, unsigned mode);      // LAB_004545d0
void GFFogGetMode(unsigned char* table, unsigned* mode);    // LAB_00454600
void GFFogApply();                                           // FUN_00454760 -> FUN_00454250

struct CThornScene : CThornComponent
{
    // FUN_00454390 (thiscall, RET 0xc).
    CThornScene(Csys const& scriptFrame, GFScript* inOwner, ThornEntitySnap const* desc);

    // IFogControl (0x005cdec0; none of them reads `this`)
    Genresult DACOM_API SetOn(unsigned char on) override;                         // 3  LAB_00454450
    Genresult DACOM_API GetOn(unsigned char* outOn) override;                     // 4  LAB_00454480
    Genresult DACOM_API SetColor(int const* rgb3) override;                       // 5  LAB_00454500
    Genresult DACOM_API GetColor(int* outRGB3) override;                          // 6  LAB_00454530
    Genresult DACOM_API SetRange(float start, float end, float density) override; // 7  LAB_00454570
    Genresult DACOM_API GetRange(float* outStart, float* outEnd,
                                 float* outDensity) override;                     // 8  LAB_004545a0
    Genresult DACOM_API SetTableMode(unsigned char table, unsigned int mode) override; // 9 LAB_004545d0
    Genresult DACOM_API GetTableMode(unsigned char* outTable,
                                     unsigned int* outMode) override;             // 10 LAB_00454600
    Genresult DACOM_API SetPacked(ThornFog8 const* packed) override;             // 11 FUN_00454640
    Genresult DACOM_API GetPacked(ThornFog8* out) override;                      // 12 FUN_00454690
    Genresult DACOM_API SetRangeValue(const float* start, const float* end,
                                      const float* density) override; // modern 13 +0x34

    // IReverbControl (0x005cdeac)
    Genresult DACOM_API SetReverb(unsigned int environment, float volume, float decay,
                                  float damping) override;                        // 3  LAB_00454790
    Genresult DACOM_API GetReverb(float* outEnvironment, float* outVolume, float* outDecay,
                                  float* outDamping) override;                    // 4  LAB_004547c0

    // identity tail
    InstanceIndex GetEngineInstance() override;                                           // 17 FUN_00450870

    // The scene's own identity slots (stdcall, `this` on the stack). No caller of either is
    // known in Freelancer.exe; the RoomObject reads +0x6c directly.
    virtual Genresult DACOM_API SetAmbient(float const* rgb3);                    // 23 LAB_00453ec0
    virtual Genresult DACOM_API GetAmbient(float* outRGB3);                       // 24 LAB_00454770

    // +0x6c: three values copied from the scene blob. The room draw (FRoomObject::
    // GetAmbientOverride, FUN_00559590) reads them as integers 0..255 and divides by 255.
    // They stay declared float because slots 23 / 24 are copies shared in retail with the
    // Thorn_Psys geo slots 3 / 5 (LAB_00453ec0, LAB_00454770), which copy floats: with an int
    // declaration the two are different functions and the vtable no longer points at the shared
    // psys bodies.
    ColorRGB m_Ambient;
};
