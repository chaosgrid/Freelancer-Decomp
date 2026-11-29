// Thorn_Scene: the object a SCENE entity of a Thorn script is bound to. RTTI .?AUThorn_Scene@@.
//
// The room ambient colour (GfSetSceneAmbient) and the room fog state (G_GfFog, GfFog*) are
// declared here too.
//
// Retail: freelancer.exe, class Thorn_Scene.

#pragma once

// operator new(0x78) in FUN_0044d630, ctor FUN_00454390, identity vtable 0x005cdfec.
//
// A scene carries the ambient colour of the room (+0x6c, the first three dwords of the entity's
// 0x3c-byte tail) and answers Thorn's fog and reverb facets. Neither facet looks at the object:
// fog reads and writes the room fog state DAT_0066d2a8 (G_GfFog, below), reverb goes
// straight to DALib::Sound's EAX preview. Its identity table is Thorn_Component's defaults plus
// two stdcall slots of its own, 23 / 24 (the ambient colour set / get).
//
// The spawn (FUN_0044ed90, entity type 9) remembers the last scene it made and hands it to every
// spawned object through identity slot 19; RoomObject's ambient override (FUN_00559590) reads the
// colour at +0x6c of the scene it was given.
//
// NAME. The C++ name is the RTTI name, Thorn_Scene, with the F prefix. It is an exe-only class
// (its RTTI and vtable live in freelancer.exe) and must not be confused with thorn.dll's own
// scene, FThornScene (src/Thorn/ThornScene.h) -- nothing crosses between the two.

#include "engine/engine_instance.h" // InstanceIndex / ArchetypeIndex
#include "GameFlow/Thorn/gf_thorn_component.h"
#include "color_rgb.h"

// FUN_00556f20(r, g, b) (cdecl, three floats by value): the scene ambient. With the LIGHTING
// game option off it is full white; otherwise each channel is floor(c * 255 + 0.5) truncated to
// a byte. Either way the three bytes go to FUN_00410240 (D3DRS_AMBIENT). Callers are the
// RoomControl draw passes (room_control.cpp).
void GfSetSceneAmbient(float R, float G, float B);

// DAT_0066d2a8 -- the room fog state (ScriptFog unit). The Thorn fog facet (vtable
// 0x005cdec0, LAB_00454450 .. LAB_00454600) writes it, FUN_00454250 applies it once per room
// draw (FUN_00454760), FUN_00454700 tells the per-object draw whether fog is on, and the
// RoomControl ctor clears it (FUN_004546d0).
struct FGfFogState
{
    unsigned char bOn;       // +0x00 DAT_0066d2a8
    unsigned Color;          // +0x04 DAT_0066d2ac, 0x00RRGGBB
    float Start;             // +0x08 DAT_0066d2b0
    float End;               // +0x0c DAT_0066d2b4
    float Density;           // +0x10 DAT_0066d2b8
    unsigned TableMode;      // +0x14 DAT_0066d2bc
    unsigned VertexMode;     // +0x18 DAT_0066d2c0
};

extern FGfFogState G_GfFog;

void GfFogReset();                                           // FUN_004546d0 / LAB_00454220
void GfFogSetOn(unsigned char bOn);                          // LAB_00454450
bool GfFogIsActive();                                        // FUN_00454700 / LAB_00454480
void GfFogSetColor(int const* Rgb3);                         // LAB_00454500
void GfFogGetColor(int* Rgb3);                               // LAB_00454530
void GfFogSetRange(float Start, float End, float Density);
void GfFogSetRangeValue(const float* Start, const float* End, const float* Density);   // LAB_00454570
void GfFogGetRange(float* Start, float* End, float* Density); // LAB_004545a0
void GfFogSetMode(unsigned char bTable, unsigned Mode);      // LAB_004545d0
void GfFogGetMode(unsigned char* bTable, unsigned* Mode);    // LAB_00454600
void GfFogApply();                                           // FUN_00454760 -> FUN_00454250

struct FThorn_Scene : FThornComponent
{
    // FUN_00454390 (thiscall, RET 0xc).
    FThorn_Scene(Csys const& ScriptFrame, FGfScript* InOwner, FThornEntitySnap const* Desc);

    // IFogControl (0x005cdec0; none of them reads `this`)
    GENRESULT DACOM_API SetOn(unsigned char On) override;                         // 3  LAB_00454450
    GENRESULT DACOM_API GetOn(unsigned char* OutOn) override;                     // 4  LAB_00454480
    GENRESULT DACOM_API SetColor(int const* Rgb3) override;                       // 5  LAB_00454500
    GENRESULT DACOM_API GetColor(int* OutRgb3) override;                          // 6  LAB_00454530
    GENRESULT DACOM_API SetRange(float Start, float End, float Density) override; // 7  LAB_00454570
    GENRESULT DACOM_API GetRange(float* OutStart, float* OutEnd,
                                 float* OutDensity) override;                     // 8  LAB_004545a0
    GENRESULT DACOM_API SetTableMode(unsigned char Table, unsigned int Mode) override; // 9 LAB_004545d0
    GENRESULT DACOM_API GetTableMode(unsigned char* OutTable,
                                     unsigned int* OutMode) override;             // 10 LAB_00454600
    GENRESULT DACOM_API SetPacked(FThornFog8 const* Packed) override;             // 11 FUN_00454640
    GENRESULT DACOM_API GetPacked(FThornFog8* Out) override;                      // 12 FUN_00454690
    GENRESULT DACOM_API SetRangeValue(const float* Start, const float* End,
                                      const float* Density) override; // modern 13 +0x34

    // IReverbControl (0x005cdeac)
    GENRESULT DACOM_API SetReverb(unsigned int Environment, float Volume, float Decay,
                                  float Damping) override;                        // 3  LAB_00454790
    GENRESULT DACOM_API GetReverb(float* OutEnvironment, float* OutVolume, float* OutDecay,
                                  float* OutDamping) override;                    // 4  LAB_004547c0

    // identity tail
    InstanceIndex GetEngineInstance() override;                                           // 17 FUN_00450870

    // The scene's own identity slots (stdcall, `this` on the stack). No caller of either is
    // known in Freelancer.exe; the RoomObject reads +0x6c directly.
    virtual GENRESULT DACOM_API SetAmbient(float const* Rgb3);                    // 23 LAB_00453ec0
    virtual GENRESULT DACOM_API GetAmbient(float* OutRgb3);                       // 24 LAB_00454770

    // +0x6c: three values copied from the scene blob. The room draw (FRoomObject::
    // GetAmbientOverride, FUN_00559590) reads them as integers 0..255 and divides by 255.
    // They stay declared float because slots 23 / 24 are copies shared in retail with the
    // Thorn_Psys geo slots 3 / 5 (LAB_00453ec0, LAB_00454770), which copy floats: with an int
    // declaration the two are different functions and the vtable no longer points at the shared
    // psys bodies.
    FColorRGB Ambient;
};
