// The JumpShipEffect, the 0xdc-byte object a client ship keeps at +0x188 while it jumps
// (CClientShipGameobj::m_JumpEffect), and the m_JumpGateEffect a gate solar keeps.
//
// Built by FUN_00543530 (FUN_00503440(ship, gate solar)) or FUN_00543630 (FUN_005038c0(ship)),
// destroyed by FUN_00503a80 + operator delete (FUN_005437d0 case 0, FUN_00543530, FUN_00543630
// and the Ship dtor FUN_005444a0). Also declares the [m_JumpGateEffect] / [JumpShipEffect] loader and
// the descriptor records it builds.
//
// Retail: freelancer.exe, Client\Space\m_JumpEffect.cpp (path string .rdata 0x005da80c).

#pragma once

#include "common_csys.h"
#include "common_id.h"
#include "common_archetype.h" // CacheString
#include "Space/Effects/effect_base.h" // EffectCompanion

#include <cstddef>

struct ISoundSource;          // soundmanager.h
struct CParticleEffect;       // particle_effect.h
struct CGameLight;            // engine_light.h
struct CGateTunnel;           // gate_tunnel.h
class CClientShipGameobj;     // client_gameobj.h

//   - FUN_00502ba0 is m_JumpGateEffect's constructor ("null solar passed to m_JumpGateEffect
//     constructor"): looks up its node by nickname (default "jump_effect_default") in the
//     list FUN_005020a0 builds, then resolves hardpoints via FindHardpoint_PS.
//   - FUN_00502b00 lazily default-constructs the global JumpShipEffectDesc ("no
//     JumpShipEffectDesc was loaded, creating a default").


// One glow ring of a [m_JumpGateEffect] section (0xc bytes, five of them). FUN_00502a80 is its
// constructor, not a destructor: ID_String::clear on +0, CacheString::clear on +4, return
// this (the loader FUN_005020a0 runs it on each of the five). Keys:
// glow_ring_effect (+0, CreateID), glow_ring_hp (+4, StringAlloc), glow_create_time (+8).
struct JumpGateGlowRing
{
    IDString effect;  // +0x00
    CacheString hp;    // +0x04
    float createTime;  // +0x08

    JumpGateGlowRing()
    {
        effect.Clear();
        hp.Clear();
    }
};
static_assert(sizeof(JumpGateGlowRing) == 0xc, "glow ring 0xc");

// The payload of one DAT_00674fd8 list node (the node is operator new(0x70): next, prev, then
// this 0x68-byte record, filled by FUN_005020a0 from a [m_JumpGateEffect] section and copied in
// by FUN_005048a0). Offsets from the loader's stack record [ESP+0x24] and from the readers
// FUN_00502ba0 (+0x00, +0x04.., +0x40) and FUN_00503440 (+0x44..+0x63).
struct JumpEffectDesc
{
    IDString nickname;               // +0x00  nickname
    JumpGateGlowRing rings[5];       // +0x04
    int ringCount;                    // +0x40  min of the three per-ring key counts
    float jumpOutTime;                // +0x44  jump_out_time
    float jumpOutTunnelTime;          // +0x48  jump_out_tunnel_time
    float jumpInTunnelTime;           // +0x4c  jump_in_tunnel_time
    float jumpInTime;                 // +0x50  jump_in_time
    float killTimeBeforeDone;         // +0x54  kill_time_before_done
    IDString jumpTunnelEffect;       // +0x58  jump_tunnel_effect
    IDString jumpTunnel;             // +0x5c  jump_tunnel (a GateTunnel id)
    unsigned char jumpAmbient[3];     // +0x60  jump_ambient (three ftol'd floats)
    unsigned char jumpBackgroundColor[3]; // +0x63 jump_background_color
    unsigned char Pad66[2];
};
static_assert(sizeof(JumpEffectDesc) == 0x68, "jump effect desc 0x68 (list node 0x70)");

// JumpShipEffectDesc (retail name -- see FUN_00502b00's embedded warning string).
// operator_new(0x14) = 5 consecutive ID_String fields, each ID_String::clear()'d by
// FUN_00502b00's default-construction path. The [JumpShipEffect] loader FUN_005020a0 fills
// Ids[1] jump_out_effect, Ids[2] jump_in_effect, Ids[3] jump_done_effect_player, Ids[4]
// jump_done_effect_nonplayer; Ids[0] is never written by it (meaning unknown).
struct JumpShipEffectDesc
{
    IDString ids[5];

    // Retail's lazy-default-construct path (FUN_00502b00) explicitly clears all 5 ids
    // rather than relying on ID_String's (trivial) default state.
    JumpShipEffectDesc()
    {
        for (int index = 0; index < 5; ++index)
            ids[index].Clear();
    }
};

// The 0x10-byte effect companion {slot0, ISoundSource*, particle, GameLight}. Its destructor is
// FUN_00502d90 (EffectCompanion::Clear).
struct JumpFXCompanion : EffectCompanion
{
    JumpFXCompanion()
    {
        m_EffectArch = nullptr;
        m_Sound = nullptr;
        m_Effect = nullptr;
        m_Light = nullptr;
    }
    ~JumpFXCompanion();

    JumpFXCompanion(JumpFXCompanion const&) = delete;
    JumpFXCompanion& operator=(JumpFXCompanion const&) = delete;
};
static_assert(sizeof(JumpFXCompanion) == 0x10, "effect companion 0x10");

// One glow ring of a m_JumpGateEffect (0x24 bytes, five at +0x2c). Constructor LAB_00502de0,
// destructor FUN_00502e00 (the companion's FUN_00502d90 body inlined).
struct JumpGateRingFX
{
    unsigned char created;  // +0x00  FUN_00502f00 sets it when the ring's effect is made
    unsigned char Pad01[3];
    float createTime;        // +0x04  descriptor ring +8
    Vector position;         // +0x08  the ring hardpoint (FindHardpoint_PS, parent space)
    JumpFXCompanion fx;     // +0x14

    JumpGateRingFX();
};
static_assert(sizeof(JumpGateRingFX) == 0x24, "gate ring 0x24");

class CClientSolarGameobj; // client_gameobj.h

// The m_JumpGateEffect a jump gate / hole solar keeps at +0x204 (operator new(0xe0)): built by
// the solar notify or, as a temporary, by FUN_00503440.
struct JumpGateEffect
{
    // FUN_00502ba0.
    explicit JumpGateEffect(CClientSolarGameobj* solar);
    // FUN_00502e40. Callers: the solar dtor and notify, and inline in FUN_00503440.
    ~JumpGateEffect();

    JumpGateEffect(JumpGateEffect const&) = delete;
    JumpGateEffect& operator=(JumpGateEffect const&) = delete;

    // FUN_00502f00 -- the per-frame update. Caller: the solar update FUN_00547880 when the
    // solar has one. The clock runs until m_Fire; each ring
    // whose create time the clock has passed starts its effect once, at its hardpoint.
    void Update(float dt);

    JumpEffectDesc* m_Desc;             // +0x00  the DAT_00674fd8 record, or null
    CClientSolarGameobj* m_Solar;        // +0x04
    float m_Clock;                       // +0x08  FUN_00502f00 advances it
    Vector m_JumpOutPosition;            // +0x0c  the archetype's m_JumpOutHP (parent space)
    unsigned char m_Fire;               // +0x18  FUN_00503380 sets it
    unsigned char Pad19[3];
    JumpFXCompanion m_FX;               // +0x1c
    JumpGateRingFX m_Rings[5];          // +0x2c

    // FUN_00503380 -- m_Fire = 1. Caller: the solar notify.
    void Fire();
};
static_assert(offsetof(JumpGateEffect, m_JumpOutPosition) == 0x0c, "JumpGateEffect +0x0c");
static_assert(offsetof(JumpGateEffect, m_Fire) == 0x18, "JumpGateEffect +0x18");
static_assert(offsetof(JumpGateEffect, m_FX) == 0x1c, "JumpGateEffect +0x1c");
static_assert(offsetof(JumpGateEffect, m_Rings) == 0x2c, "JumpGateEffect rings +0x2c");
static_assert(sizeof(JumpGateEffect) == 0xe0, "JumpGateEffect operator_new(0xe0)");

struct JumpShipEffect
{
    // FUN_005038c0 -- the no-gate constructor.
    explicit JumpShipEffect(CClientShipGameobj* ship);
    // FUN_00503440 -- the constructor for a jump through GateSolar (a jump gate / hole solar
    // gameobj). Caller: FUN_00543530 (client_gameobj.cpp).
    JumpShipEffect(CClientShipGameobj* ship, CClientSolarGameobj* gateSolar);
    // FUN_00503a80.
    ~JumpShipEffect();

    JumpShipEffect(JumpShipEffect const&) = delete;
    JumpShipEffect& operator=(JumpShipEffect const&) = delete;

    // FUN_00503e20 -- the camera-shake amplitude for the ship's jump state, unrounded. Caller:
    // CHUDCamera::UpdateShake.
    double ShakeAmplitude() const;

    // The four state hooks FUN_005437d0 (CClientShipGameobj::SetJumpState) calls. Its case 3
    // calls a fifth that the linker folded into an empty function (0x00401e90), so there is
    // nothing to port for it.
    // FUN_00503ea0, state 1: with a tunnel, tunnel state 1 and the tunnel effect (+0x18)
    // started at +0xa8 into m_FXB.
    void StartJumpOut();
    // FUN_00504210, state 2: tunnel state 2; m_FXB moved onto the ship, and the
    // descriptor's jump_out_effect started at the ship into m_FXA and moved onto the ship too.
    void EnterTunnel();
    // FUN_00504470, state 4: tunnel state 3; the descriptor's jump_in_effect
    // started at the ship into m_FXC and moved onto it; +0xd8 = 1.
    void StartJumpIn();
    // FUN_00504640, state 5: tunnel state 0; the descriptor's jump done
    // effect (player or non-player) started on the ship into m_FXD.
    void FinishJump();

    // FUN_00503cd0 -- the per-frame update. Caller: the ship update FUN_00545050
    // (CClientShipGameobj::update), with its clamped step. States
    // 2/3 advance the tunnel; in state 4, once the clock passes JumpInTime - KillTimeBeforeDone,
    // the tunnel effect m_FXB is stopped and released and +0x6d latches.
    void Update(float dt);

    JumpShipEffectDesc* m_Desc;        // +0x00  FUN_00502b00 / DAT_00674fd0
    // +0x04 .. +0x20 -- FUN_00503440 copies them from the gate's JumpEffectDesc (+0x44..+0x63;
    // JumpOutTime is 0 when the gate's type has bit 0x800). FUN_00503e20 divides by JumpOutTime
    // in state 1 and by JumpInTime in state 4, against the clock at +0x70.
    float m_JumpOutTime;                 // +0x04  ctor 0
    float m_JumpOutTunnelTime;           // +0x08  ctor 5.0f
    float m_JumpInTunnelTime;            // +0x0c  ctor 5.0f
    float m_JumpInTime;                  // +0x10  FUN_005038c0 0.5f, FUN_00503440 0
    float m_KillTimeBeforeDone;          // +0x14  ctor 0.5f
    IDString m_TunnelEffect;            // +0x18  clear(); FUN_00503440: jump_tunnel_effect
    unsigned char const* m_Ambient;      // +0x1c  &desc jump_ambient (FUN_00503440), else 0
    unsigned char const* m_Color;        // +0x20  &desc jump_background_color; FUN_00504880
    CGateTunnel* m_Tunnel;               // +0x24  the GateTunnel (FUN_004fedd0), player only
    JumpFXCompanion m_FXA;              // +0x28
    JumpFXCompanion m_FXB;              // +0x38
    JumpFXCompanion m_FXC;              // +0x48
    JumpFXCompanion m_FXD;              // +0x58  also linked into the ship's +0x28 effect list
    CClientShipGameobj* m_Ship;          // +0x68
    unsigned char Field_0x6c;          // +0x6c  0 by FUN_005038c0 / FUN_00503440; no reader found
    unsigned char m_TunnelEffectKilled;          // +0x6d  ctor 0; FUN_00503cd0 sets 1, FUN_00503ea0 0
    unsigned char Pad6e[2];
    float m_Clock;                  // +0x70  ctor 0; the effect's clock (FUN_00503e20)
    // +0x74 / +0x80 -- where the ship comes out of the jump: FUN_00543630 copies its Vector and
    // Matrix arguments here; FUN_005437d0 case 4 hands both to CShip::jump_in /
    // CObject::beam_object.
    Vector m_JumpInPosition;             // +0x74
    Matrix m_JumpInOrientation;          // +0x80
    unsigned m_DestSystem;               // +0xa4  FUN_00503440: the gate CSolar's +0x1b4 (player)
    Transform m_GateHardpointFrame;              // +0xa8  identity; FUN_00503440: the gate hardpoint
    unsigned char m_SkipFirstJumpInTick;          // +0xd8  ctor 0; FUN_00503cd0 clears it
    unsigned char m_Padd9[3];
};
static_assert(offsetof(JumpShipEffect, m_TunnelEffect) == 0x18, "JumpShipEffect +0x18");
static_assert(offsetof(JumpShipEffect, m_Color) == 0x20, "JumpShipEffect colour +0x20");
static_assert(offsetof(JumpShipEffect, m_FXA) == 0x28, "JumpShipEffect +0x28");
static_assert(offsetof(JumpShipEffect, m_FXD) == 0x58, "JumpShipEffect +0x58");
static_assert(offsetof(JumpShipEffect, m_Ship) == 0x68, "JumpShipEffect ship +0x68");
static_assert(offsetof(JumpShipEffect, m_Clock) == 0x70, "JumpShipEffect +0x70");
static_assert(offsetof(JumpShipEffect, m_JumpInPosition) == 0x74, "JumpShipEffect +0x74");
static_assert(offsetof(JumpShipEffect, m_JumpInOrientation) == 0x80, "JumpShipEffect +0x80");
static_assert(offsetof(JumpShipEffect, m_DestSystem) == 0xa4, "JumpShipEffect +0xa4");
static_assert(offsetof(JumpShipEffect, m_GateHardpointFrame) == 0xa8, "JumpShipEffect transform +0xa8");
static_assert(offsetof(JumpShipEffect, m_SkipFirstJumpInTick) == 0xd8, "JumpShipEffect +0xd8");
static_assert(sizeof(JumpShipEffect) == 0xdc, "JumpShipEffect operator_new(0xdc)");

// FUN_00502b00 -- DAT_00674fd0, the JumpShipEffectDesc the [JumpShipEffect] section
// of the jump-effect INI (FUN_005020a0) loads; the first call without one warns
// and news a default (five cleared ids).
JumpShipEffectDesc* JumpShipEffectDescGet();

// FUN_005020a0 (caller: the space init FUN_0054ab40) --
// reads the [Data] m_JumpEffect INI: every [m_JumpGateEffect] section is appended to the
// DAT_00674fd8 record list, a [JumpShipEffect] section replaces DAT_00674fd0.
void JumpEffectINILoad();

// FUN_00502aa0 (caller: the space teardown) -- empties the
// DAT_00674fd8 list and frees DAT_00674fd0.
void JumpEffectDescsClear();
