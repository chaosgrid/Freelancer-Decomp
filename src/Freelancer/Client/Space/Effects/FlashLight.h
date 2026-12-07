// The blinking light ("FlashLight") a light equipment item on a room prop carries, and the set
// of them a Gf::ObjectProp keeps at +0x74.
//
// Retail: freelancer.exe, 0x00557700..0x005585d0, Client\supt\LightsCamera.cpp's neighbourhood
// (no path string of its own).

#pragma once

#include "Common/Csys.h"

#include <list>

struct ICamera;
class CHardpointSummary;

namespace Archetype
{
    struct ICliObj;
}

// sizeof 0x7c (operator new(0x7c) at 0x00558351). Built from a CliEQLight companion
// (Archetype::Light's Root+0x04, CliArch.cpp CCliEQLightArchetype).
struct FlashLight
{
    // FUN_00557700.
    explicit FlashLight(Archetype::ICliObj* companion);

    // FUN_00557630 -- the explicit form the room flashlights use
    // (FUN_0044a3a0): Color / m_MinColor by pointer, then period, starting phase, blink duration,
    // bulb size and glow size. The flare cone is left 0.
    FlashLight(Vector const* inColor, Vector const* inMinColor, float period, float inPhase,
                float blinkDuration, float inBulbSize, float inGlowSize);

    // FUN_00557810 -- +0x4c = Frame's matrix (its +0x0c), +0x70 its
    // position (its +0x00).
    void SetFrame(Csys const& frame);

    // FUN_00557860 -- advance the blink phase by Delta * Rate (wrapped into
    // [0, 1)) and rebuild both colours from it.
    void Update(float delta);

    // FUN_005579b0 -- the first flare pass (the "shine" texture): a
    // camera-facing quad of half-size m_GlowSize in m_GlowColor, scaled by the flare cone term when
    // +0x44 > +0x48. Nothing for a black m_GlowColor.
    void DrawShine(ICamera* camera);
    // FUN_00557d70 -- the second pass (the "bulb" texture): a camera-facing quad
    // of half-size m_BulbSize in m_BlendColor. Nothing for a black m_BlendColor.
    void DrawBulb(ICamera* camera);

private:
    Vector m_Color;              // +0x00 companion +0x54 "color"
    Vector m_MinColor;           // +0x0c companion +0x6c "min_color"
    Vector m_BlendColor;         // +0x18 m_MinColor + t * (Color - m_MinColor)
    Vector m_GlowColor;          // +0x24 t * Color
    float m_Rate;                // +0x30 1 / (avg_delay jittered by rand to 0.9 .. 1.1)
    float m_Phase;               // +0x34 rand() / 32768 at construction
    float m_BulbSize;            // +0x38 companion +0x78 "bulb_size"
    float m_GlowSize;            // +0x3c companion +0x7c "glow_size"
    float m_BlinkFraction;       // +0x40 min(blink_duration, period) / period, 1 when no period
    float m_FlareConeOuterCos;   // +0x44 companion +0x8c "flare_cone" (second value)
    float m_FlareConeInnerCos;   // +0x48 companion +0x90 "flare_cone" (first value)
    Matrix m_Orient;             // +0x4c
    Vector m_Pos;                // +0x70

public:
    void SetOrient(Matrix const& orient) { m_Orient = orient; }
    void SetPos(Vector const& pos) { m_Pos = pos; }
};

// The heap pair each list node of FlashLightSet holds (operator new(8) at 0x0055832c).
struct FlashLightEntry
{
    FlashLight* Light;        // +0x00
    int HardpointIndex;        // +0x04 index into the owner's HardpointSummary
};

// Retail: an allocator byte, then a VC6 std::list<FlashLightEntry*> (head +0x04, size +0x08).
struct FlashLightSet
{
    // FUN_00558180.
    FlashLightSet();
    // FUN_005581b0 -- delete every light and entry, then the list.
    ~FlashLightSet();

    // FUN_005582a0 -- delete every light and entry and empty the list.
    void Clear();
    // FUN_00558310 -- a new light for Companion bound to HardpointIndex.
    void Add(Archetype::ICliObj* companion, int hardpointIndex);
    // FUN_00558470 -- place every light on its hardpoint's current world
    // frame and advance it by Delta.
    void Update(CHardpointSummary const* hardpoints, float delta);
    // FUN_00558580 -- the first 0x20 lights into FUN_00558000.
    void Draw(ICamera* camera);

private:
    std::list<FlashLightEntry*> m_Entries;
};

// FUN_00558000 -- the flashlight flares: the EFFECTS and FLASHLIGHTS options and a non-empty
// list, then two quad passes over it -- FUN_005579b0 with the "shine" texture, then
// FUN_00557d70 with the "bulb" texture -- between viewport / camera / state setup and the state
// restore. Callers: FUN_00558580 and the room draw FUN_0044b570 (RoomControl +0x81c / +0x101c).
void DrawFlashlightFlares(FlashLight* const* lights, int count, ICamera* camera);

// DAT_006799c0 / DAT_006799c4 -- the flare textures ("bulb" and "shine" in fx\efx.txm), texture
// records of ITextureLibrary2 slot 12. Null outside a base.
extern void* g_FlashlightBulbTexture;
extern void* g_FlashlightShineTexture;

// FUN_00557550 -- load both flare textures. Caller: FUN_005588a0 (entering a base).
void LoadFlashlightTextures();
// FUN_005575e0 -- release them (TextureLib slot 14) and clear the globals. Caller: FUN_00558a50.
void ReleaseFlashlightTextures();
