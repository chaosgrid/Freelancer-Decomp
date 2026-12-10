// The beam effect: a laser beam drawn as camera-facing cross-billboard geometry.
//
// Declares the beam archetype (BeamEffectArch, read from the effect ini) and CBeamEffect. The
// geometry goes into g_EffectVertexBatch (EffectVertexBatch.h); the texture nickname is
// "code_beam".
//
// Retail: freelancer.exe, Client\space\Effect.cpp (class BeamEffect).

#pragma once

#include "EffectBase.h"
#include "X86Math/X86Math.h"

#include <cstddef>

class INIReader;

// The beam archetype that CBeamEffect::m_Arch points to, one per BeamSpear / BeamBolt section
// of the effect ini. Each member names its INI key.
struct BeamEffectArch
{
    // The section a beam comes from, which picks its geometry builder.
    enum SegmentModeType : int
    {
        SEGMENT_SPEAR = 0,     // [BeamSpear]: a single segment
        SEGMENT_BOLT = 1,      // [BeamBolt]: several segments
    };

    char* Nickname;            // StringAlloc'd (a CacheString in the original)
    SegmentModeType SegmentMode;
    int UVModeV;               // head_texture: star=1 → V∈{0,.5}, else {.5,1}
    int UVModeU;               // trail_texture: thin=1 → U∈{0,.45}, else {.55,1}
    float ColorCoreR;          // tip_color
    float ColorCoreG;
    float ColorCoreB;
    float ColorMidR;           // tail_color
    float ColorMidG;
    float ColorMidB;
    float ColorOuterR;         // core_color
    float ColorOuterG;
    float ColorOuterB;
    float ColorBand1R;         // sec_core_color
    float ColorBand1G;
    float ColorBand1B;
    float ColorTipR;           // outter_color
    float ColorTipG;
    float ColorTipB;
    float ColorBand2R;         // sec_outter_color
    float ColorBand2G;
    float ColorBand2B;
    float IntensityScale0;     // head_brightness
    float IntensityScale1;     // trail_brightness
    float Radius0;             // tip_length
    float Radius1;             // tail_length
    float RadiusMid;           // core_length
    float RadiusNear;          // core_width
    float SecCoreWidth;        // sec_core_width (clamped for BeamBolt)
    float RadiusTip;           // head_width
    float RadiusNearAlt;       // flash_size
    // The original has one more float here that the defaults set to 1.0; nothing reads it.

    // Default TrailAppearance / BeamEffectArch (all 1.0f).
    void InitDefaults();
    // Clamp lengths vs core_width and brightness to [0.01, 1].
    void Clamp();
    // One INI value into an open BeamSpear/Bolt arch.
    bool ParseValue(INIReader* reader);
};

// The bits of CBeamEffect::m_BeamFlags.
enum BeamEffectFlag
{
    BEAM_FLAG_VISIBLE = 0x1,     // frustum / pbubble visibility (UpdateVisibility)
    BEAM_FLAG_HIT = 0x2,         // CBeamEffect::SetHitFlags hit
    BEAM_FLAG_HIT_PLAYER = 0x4,   // CBeamEffect::SetHitFlags hitPlayer
    BEAM_FLAG_USE_LOOK_DIR = 0x8   // the projectile effect's use-look-dir flag
};

struct CBeamEffect : CEffectBase
{
    // Increments g_BeamEffectLiveCount.
    explicit CBeamEffect(unsigned typeID);
    unsigned char Start(EffectArch* effectArch) override;
    void Kill() override;
    float GetWorldPos(Vector* out) override;
    unsigned char IsAlive() override { return 1; }
    unsigned char UpdateVisibility(float dt, CSpaceCamera* cam) override;
    unsigned char TickDraw(float dt, CSpaceCamera* cam) override;
    unsigned char BuildGeometry(CSpaceCamera* cam) override;
    ~CBeamEffect() override;

private:
    BeamEffectArch* m_Arch;         // from EffectArch.VisBeam
    // BeamEffectFlag bits: visible, hit, hit the player, use look dir.
    unsigned char m_BeamFlags;
    float m_CullRadius;              // = 50.0; GetWorldPos hands it out as the sphere radius
    float m_Age;                     // = -1.0; restarts at 0, then grows by dt per tick
    float m_FadeTimeLeft;            // = -1.0 (none); the kill sets 0.3, intensity / 0.3
    float m_ExtendTime;              // = 0.1; the beam reaches full length at m_Age == this

public:
    // Single-segment cross-billboard builder.
    int BuildSingleSegment(Transform const* worldXform, float t, float intensity);

    // Multi-segment builder.
    int BuildMultiSegment(Transform const* worldXform, float t, float intensity);

    void SetProgressFromSpeed(float speed);

    // m_BeamFlags bit 1 = hit, bit 2 = hitPlayer (the other bits kept). Caller: the beam
    // munition's hit handler with (true, other == player).
    void SetHitFlags(bool hit, bool hitPlayer);

    // m_BeamFlags bit 3 = useLookDir (the other bits kept). Caller: the beam munition's
    // ActivateEffects.
    void SetUseLookDir(unsigned char useLookDir)
    {
        m_BeamFlags = (unsigned char)(
            (((useLookDir << 3) ^ m_BeamFlags) & BEAM_FLAG_USE_LOOK_DIR) ^ m_BeamFlags);
    }
};

struct EffectArch; // VisEffectArch.h
struct CSpaceCamera; // SpaceCamera.h

extern int g_BeamEffectLiveCount;
// The TexShape* from g_EffectShapeDB.Find("code_beam").
extern void* g_BeamEffectTexture;
