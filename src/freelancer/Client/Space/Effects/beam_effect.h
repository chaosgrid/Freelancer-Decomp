// The beam effect: a laser beam drawn as camera-facing cross-billboard geometry.
//
// Declares the beam archetype blob (BeamEffectArch, 0x7c bytes (retail 0x80), read from the effect ini) and
// CBeamEffect (RTTI .?AUBeamEffect@@, vtable PTR_LAB_005d9dac). The geometry goes into
// g_EffectVertexBatch (effect_vertex_batch.h); the texture nickname is "code_beam".
//
// Retail: freelancer.exe, Client\space\Effect.cpp (class BeamEffect).

#pragma once

#include "Space/Effects/effect_base.h"
#include "X86Math/X86Math.h"

#include <cstddef>

class INIReader;

// g_EffectVertexBatch is DAT_00674c7c.
//
// Beam archetype blob (FUN_0042e430 / FUN_0042e4a0 / FUN_0042e850) — sizeof 0x7c (retail 0x80).
// Pointed by CBeamEffect::Arch. INI keys → offsets; geometry names kept where
// builders already read them (m_SegmentMode / m_UVMode* = type / head|trail_texture).
struct BeamEffectArch
{
    char* m_Nickname;            // +0x00  StringAlloc'd (CacheString in retail)
    int m_SegmentMode;           // +0x04  0=BeamSpear → single, 1=BeamBolt → multi
    int m_UVModeV;               // +0x08  head_texture: star=1 → V∈{0,.5}, else {.5,1}
    int m_UVModeU;               // +0x0C  trail_texture: thin=1 → U∈{0,.45}, else {.55,1}
    float m_ColorCoreR;          // +0x10  tip_color
    float m_ColorCoreG;          // +0x14
    float m_ColorCoreB;          // +0x18
    float m_ColorMidR;           // +0x1C  tail_color
    float m_ColorMidG;           // +0x20
    float m_ColorMidB;           // +0x24
    float m_ColorOuterR;         // +0x28  core_color
    float m_ColorOuterG;         // +0x2C
    float m_ColorOuterB;         // +0x30
    float m_ColorBand1R;         // +0x34  sec_core_color
    float m_ColorBand1G;         // +0x38
    float m_ColorBand1B;         // +0x3C
    float m_ColorTipR;           // +0x40  outter_color
    float m_ColorTipG;           // +0x44
    float m_ColorTipB;           // +0x48
    float m_ColorBand2R;         // +0x4C  sec_outter_color
    float m_ColorBand2G;         // +0x50
    float m_ColorBand2B;         // +0x54
    float m_IntensityScale0;     // +0x58  head_brightness
    float m_IntensityScale1;     // +0x5C  trail_brightness
    float m_Radius0;             // +0x60  tip_length
    float m_Radius1;             // +0x64  tail_length
    float m_RadiusMid;           // +0x68  core_length
    float m_RadiusNear;          // +0x6C  core_width
    float m_SecCoreWidth;        // +0x70  sec_core_width (FUN_0042e920 Bolt clamp)
    float m_RadiusTip;           // +0x74  head_width
    float m_RadiusNearAlt;       // +0x78  flash_size
    // Retail's blob is 0x80 bytes: FUN_0042e430 also stores 1.0 at +0x7C, which nothing reads;
    // the port leaves that float out.

    // FUN_0042e430 — default TrailAppearance / BeamEffectArch (all 1.0f).
    void InitDefaults();
    // FUN_0042e920 — clamp lengths vs core_width and brightness to [0.01, 1].
    void Clamp();
    // FUN_0042e4a0 — one INI value into an open BeamSpear/Bolt arch.
    bool ParseValue(INIReader* reader);
};
static_assert(sizeof(BeamEffectArch) == 0x7C, "BeamEffectArch 0x7C (retail 0x80)");

// Retail object through FUN_004f9540's last write at +0x80.
// Transform at +0x10; BaseWatcher at +0x44 (FUN_004f9450 ADD ECX,0x44).
// Link node at +0x60/+0x64/+0x68 (LinkToTypeList); type id at +0x5C.
// CBeamEffect::m_BeamFlags (+0x70).
enum BeamEffectFlag
{
    BEAM_FLAG_VISIBLE = 0x1,     // frustum / pbubble visibility (UpdateVisibility)
    BEAM_FLAG_HIT = 0x2,         // CBeamEffect::SetHitFlags bHit
    BEAM_FLAG_HIT_PLAYER = 0x4,   // CBeamEffect::SetHitFlags bHitPlayer
    BEAM_FLAG_USE_LOOK_DIR = 0x8   // the projectile effect's bUseLookDir
};

struct CBeamEffect : CEffectBase
{
    explicit CBeamEffect(unsigned typeID); // FUN_004f9540: increments DAT_00674f58
    unsigned char Start(EffectArch* effectArch) override;
    void Kill() override;
    float GetWorldPos(Vector* out) override;
    unsigned char IsAlive() override { return 1; }
    unsigned char UpdateVisibility(float dt, CSpaceCamera* cam) override;
    unsigned char TickDraw(float dt, CSpaceCamera* cam) override;
    unsigned char BuildGeometry(CSpaceCamera* cam) override;
    ~CBeamEffect() override;

    BeamEffectArch* m_Arch;         // +0x6C  from EffectArch.m_VisBeam
    unsigned char m_BeamFlags;       // // +0x70  bit0 visible, bit1 hit, bit2 hit the player,
                                   //        bit3 use look dir
    float m_CullRadius;              // +0x74  = 50.0; slot +8 hands it out as the sphere radius
    float m_Age;                     // +0x78  = -1.0; restarts at 0, then grows by dt per tick
    float m_FadeTimeLeft;            // +0x7C  = -1.0 (none); the kill sets 0.3, intensity / 0.3
    float m_ExtendTime;              // +0x80  = 0.1; the beam reaches full length at Age == this

    // FUN_004fa270 — single-segment cross-billboard builder.
    int BuildSingleSegment(Transform const* worldXform, float t, float intensity);

    // FUN_004fb1e0 — multi-segment builder. Retail reuses frame slots: B4 lands at ESP+0x94 through
    // a SUB ESP alias, and m_C3 over UvU1's slot once UvU1 is dead.
    int BuildMultiSegment(Transform const* worldXform, float t, float intensity);

    // FUN_004fc8b0
    void SetProgressFromSpeed(float speed);

    // FUN_004fc8f0 -- m_BeamFlags bit 1 = bHit, bit 2 = bHitPlayer (the other bits kept). Caller: Beam
    // slot 101 LAB_0053f690 with (1, Other == player).
    void SetHitFlags(bool hit, bool hitPlayer);
};

static_assert(sizeof(CBeamEffect) == 0x84, "BeamEffect 0x84");
static_assert(offsetof(CBeamEffect, m_LocalXform) == 0x10, "xform @ +0x10");
static_assert(offsetof(CBeamEffect, m_Watcher) == 0x44, "BaseWatcher @ +0x44");
static_assert(offsetof(CBeamEffect, m_RefCount) == 0x58, "ref @ +0x58");
static_assert(offsetof(CBeamEffect, m_EffectTypeID) == 0x5c, "type @ +0x5c");
static_assert(offsetof(CBeamEffect, m_LinkPrev) == 0x60, "link @ +0x60");
static_assert(offsetof(CBeamEffect, m_Arch) == 0x6c, "Arch @ +0x6c");
static_assert(offsetof(CBeamEffect, m_BeamFlags) == 0x70, "Flags @ +0x70");

struct EffectArch; // vis_effect_arch.h
struct CSpaceCamera; // space_camera.h

extern int g_BeamEffectLiveCount; // DAT_00674f58
extern void* g_BeamEffectTexture; // DAT_00674f54 — TexShape* from g_EffectShapeDB.Find("code_beam")
