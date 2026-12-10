// The blinking light ("FlashLight") a light equipment item on a room prop carries, and the set
// of them a room object prop keeps.
//
// Retail: freelancer.exe, beside Client\supt\LightsCamera.cpp (no path string of its own).

#pragma once

#include "Common/Csys.h"

#include <list>

struct ICamera;
class CHardpointSummary;

namespace Archetype
{
    struct ICliObj;
}

// Built from a light equipment item's client companion (CCliEQLightArchetype).
struct FlashLight
{
    explicit FlashLight(Archetype::ICliObj* companion);

    // The explicit form the room flashlights use: m_Color / m_MinColor by pointer, then
    // period, starting phase, blink duration, bulb size and glow size. The flare cone is left
    // 0.
    FlashLight(Vector const* inColor, Vector const* inMinColor, float period, float inPhase,
                float blinkDuration, float inBulbSize, float inGlowSize);

    // m_Orient = frame's matrix, m_Pos its position.
    void SetFrame(Csys const& frame);

    // Advance the blink phase by delta * m_Rate (wrapped into
    // [0, 1)) and rebuild both colours from it.
    void Update(float delta);

    // The first flare pass (the "shine" texture): a camera-facing quad of half-size
    // m_GlowSize in m_GlowColor, scaled by the flare cone term when m_FlareConeOuterCos >
    // m_FlareConeInnerCos. Nothing for a black m_GlowColor.
    void DrawShine(ICamera* camera);
    // The second pass (the "bulb" texture): a camera-facing quad
    // of half-size m_BulbSize in m_BlendColor. Nothing for a black m_BlendColor.
    void DrawBulb(ICamera* camera);

private:
    Vector m_Color;              // companion "color"
    Vector m_MinColor;           // companion "min_color"
    Vector m_BlendColor;         // m_MinColor + t * (m_Color - m_MinColor)
    Vector m_GlowColor;          // t * m_Color
    float m_Rate;                // 1 / (avg_delay jittered by rand to 0.9 .. 1.1)
    float m_Phase;               // rand() / 32768 at construction
    float m_BulbSize;            // companion "bulb_size"
    float m_GlowSize;            // companion "glow_size"
    float m_BlinkFraction;       // min(blink_duration, period) / period, 1 when no period
    float m_FlareConeOuterCos;   // companion "flare_cone" (second value)
    float m_FlareConeInnerCos;   // companion "flare_cone" (first value)
    Matrix m_Orient;
    Vector m_Pos;

public:
    void SetOrient(Matrix const& orient) { m_Orient = orient; }
    void SetPos(Vector const& pos) { m_Pos = pos; }
};

// The heap pair each list node of FlashLightSet holds.
struct FlashLightEntry
{
    FlashLight* Light;
    int HardpointIndex;        // index into the owner's CHardpointSummary
};

// The flash lights of one owner, each bound to a hardpoint.
struct FlashLightSet
{
    FlashLightSet();
    // Delete every light and entry, then the list.
    ~FlashLightSet();

    // Delete every light and entry and empty the list.
    void Clear();
    // A new light for companion bound to hardpointIndex.
    void Add(Archetype::ICliObj* companion, int hardpointIndex);
    // Place every light on its hardpoint's current world
    // frame and advance it by delta.
    void Update(CHardpointSummary const* hardpoints, float delta);
    // The first 0x20 lights into DrawFlashlightFlares.
    void Draw(ICamera* camera);

private:
    std::list<FlashLightEntry*> m_Entries;
};

// The flashlight flares: the GAME_OPT_EFFECTS_GROUP and GAME_OPT_FLASHLIGHTS options and a
// non-empty list, then two quad passes over it (DrawShine with the "shine" texture, then
// DrawBulb with the "bulb" texture) between the viewport, camera and state setup and the state
// restore. Callers: FlashLightSet::Draw and the room draw.
void DrawFlashlightFlares(FlashLight* const* lights, int count, ICamera* camera);

// The flare textures ("bulb" and "shine" in fx\efx.txm), texture records from
// ITextureLibrary2's FindTextureByCRC. Null outside a base.
extern void* g_FlashlightBulbTexture;
extern void* g_FlashlightShineTexture;

// Load both flare textures. Called on entering a base.
void LoadFlashlightTextures();
// Release them (ReleaseTextureRecord) and clear the globals.
void ReleaseFlashlightTextures();
