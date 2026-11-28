// The JumpShipEffect, the 0xdc-byte object a client ship keeps at +0x188 while it jumps
// (FClientShipGameobj::JumpEffect), and the JumpGateEffect a gate solar keeps.
//
// Built by FUN_00543530 (FUN_00503440(ship, gate solar)) or FUN_00543630 (FUN_005038c0(ship)),
// destroyed by FUN_00503a80 + operator delete (FUN_005437d0 case 0, FUN_00543530, FUN_00543630
// and the Ship dtor FUN_005444a0). Also declares the [JumpGateEffect] / [JumpShipEffect] loader and
// the descriptor records it builds.
//
// Retail: freelancer.exe, Client\Space\JumpEffect.cpp (path string .rdata 0x005da80c).

#pragma once

#include "common_csys.h"
#include "common_id.h"
#include "common_archetype.h" // CacheString
#include "Space/Effects/effect_base.h" // FEffectCompanion

#include <cstddef>

struct ISoundSource;          // soundmanager.h
struct FParticleEffect;       // particle_effect.h
struct FGameLight;            // engine_light.h
struct FGateTunnel;           // gate_tunnel.h
class FClientShipGameobj;     // client_gameobj.h

//   - FUN_00502ba0 is JumpGateEffect's constructor ("null solar passed to JumpGateEffect
//     constructor"): looks up its node by nickname (default "jump_effect_default") in the
//     list FUN_005020a0 builds, then resolves hardpoints via FindHardpoint_PS.
//   - FUN_00502b00 lazily default-constructs the global JumpShipEffectDesc ("no
//     JumpShipEffectDesc was loaded, creating a default").


// One glow ring of a [JumpGateEffect] section (0xc bytes, five of them). FUN_00502a80 is its
// constructor, not a destructor: ID_String::clear on +0, CacheString::clear on +4, return
// this (the loader FUN_005020a0 runs it on each of the five). Keys:
// glow_ring_effect (+0, CreateID), glow_ring_hp (+4, StringAlloc), glow_create_time (+8).
struct FJumpGateGlowRing
{
    ID_String Effect;  // +0x00
    CacheString Hp;    // +0x04
    float CreateTime;  // +0x08

    FJumpGateGlowRing()
    {
        Effect.clear();
        Hp.clear();
    }
};
static_assert(sizeof(FJumpGateGlowRing) == 0xc, "glow ring 0xc");

// The payload of one DAT_00674fd8 list node (the node is operator new(0x70): next, prev, then
// this 0x68-byte record, filled by FUN_005020a0 from a [JumpGateEffect] section and copied in
// by FUN_005048a0). Offsets from the loader's stack record [ESP+0x24] and from the readers
// FUN_00502ba0 (+0x00, +0x04.., +0x40) and FUN_00503440 (+0x44..+0x63).
struct FJumpEffectDesc
{
    ID_String Nickname;               // +0x00  nickname
    FJumpGateGlowRing Rings[5];       // +0x04
    int RingCount;                    // +0x40  min of the three per-ring key counts
    float JumpOutTime;                // +0x44  jump_out_time
    float JumpOutTunnelTime;          // +0x48  jump_out_tunnel_time
    float JumpInTunnelTime;           // +0x4c  jump_in_tunnel_time
    float JumpInTime;                 // +0x50  jump_in_time
    float KillTimeBeforeDone;         // +0x54  kill_time_before_done
    ID_String JumpTunnelEffect;       // +0x58  jump_tunnel_effect
    ID_String JumpTunnel;             // +0x5c  jump_tunnel (a GateTunnel id)
    unsigned char JumpAmbient[3];     // +0x60  jump_ambient (three ftol'd floats)
    unsigned char JumpBackgroundColor[3]; // +0x63 jump_background_color
    unsigned char Pad66[2];
};
static_assert(sizeof(FJumpEffectDesc) == 0x68, "jump effect desc 0x68 (list node 0x70)");

// JumpShipEffectDesc (retail name -- see FUN_00502b00's embedded warning string).
// operator_new(0x14) = 5 consecutive ID_String fields, each ID_String::clear()'d by
// FUN_00502b00's default-construction path. The [JumpShipEffect] loader FUN_005020a0 fills
// Ids[1] jump_out_effect, Ids[2] jump_in_effect, Ids[3] jump_done_effect_player, Ids[4]
// jump_done_effect_nonplayer; Ids[0] is never written by it (meaning unknown).
struct JumpShipEffectDesc
{
    ID_String Ids[5];

    // Retail's lazy-default-construct path (FUN_00502b00) explicitly clears all 5 ids
    // rather than relying on ID_String's (trivial) default state.
    JumpShipEffectDesc()
    {
        for (int Index = 0; Index < 5; ++Index)
            Ids[Index].clear();
    }
};

// The 0x10-byte effect companion {slot0, ISoundSource*, particle, GameLight}. Its destructor is
// FUN_00502d90 (CliEffectCompanionClear).
struct FJumpFxCompanion : FEffectCompanion
{
    FJumpFxCompanion()
    {
        EffectArch = nullptr;
        Sound = nullptr;
        Effect = nullptr;
        Light = nullptr;
    }
    ~FJumpFxCompanion();

    FJumpFxCompanion(FJumpFxCompanion const&) = delete;
    FJumpFxCompanion& operator=(FJumpFxCompanion const&) = delete;
};
static_assert(sizeof(FJumpFxCompanion) == 0x10, "effect companion 0x10");

// One glow ring of a JumpGateEffect (0x24 bytes, five at +0x2c). Constructor LAB_00502de0,
// destructor FUN_00502e00 (the companion's FUN_00502d90 body inlined).
struct FJumpGateRingFx
{
    unsigned char bCreated;  // +0x00  FUN_00502f00 sets it when the ring's effect is made
    unsigned char Pad01[3];
    float CreateTime;        // +0x04  descriptor ring +8
    Vector Position;         // +0x08  the ring hardpoint (FindHardpoint_PS, parent space)
    FJumpFxCompanion Fx;     // +0x14

    FJumpGateRingFx();
};
static_assert(sizeof(FJumpGateRingFx) == 0x24, "gate ring 0x24");

class FClientSolarGameobj; // client_gameobj.h

// The JumpGateEffect a jump gate / hole solar keeps at +0x204 (operator new(0xe0)): built by
// the solar notify or, as a temporary, by FUN_00503440.
struct FJumpGateEffect
{
    // FUN_00502ba0.
    explicit FJumpGateEffect(FClientSolarGameobj* Solar);
    // FUN_00502e40. Callers: the solar dtor and notify, and inline in FUN_00503440.
    ~FJumpGateEffect();

    FJumpGateEffect(FJumpGateEffect const&) = delete;
    FJumpGateEffect& operator=(FJumpGateEffect const&) = delete;

    // FUN_00502f00 -- the per-frame update. Caller: the solar update FUN_00547880 when the
    // solar has one. The clock runs until bFire; each ring
    // whose create time the clock has passed starts its effect once, at its hardpoint.
    void Update(float Dt);

    FJumpEffectDesc* Desc;             // +0x00  the DAT_00674fd8 record, or null
    FClientSolarGameobj* Solar;        // +0x04
    float Clock;                       // +0x08  FUN_00502f00 advances it
    Vector JumpOutPosition;            // +0x0c  the archetype's JumpOutHp (parent space)
    unsigned char bFire;               // +0x18  FUN_00503380 sets it
    unsigned char Pad19[3];
    FJumpFxCompanion Fx;               // +0x1c
    FJumpGateRingFx Rings[5];          // +0x2c

    // FUN_00503380 -- bFire = 1. Caller: the solar notify.
    void Fire();
};
static_assert(offsetof(FJumpGateEffect, JumpOutPosition) == 0x0c, "JumpGateEffect +0x0c");
static_assert(offsetof(FJumpGateEffect, bFire) == 0x18, "JumpGateEffect +0x18");
static_assert(offsetof(FJumpGateEffect, Fx) == 0x1c, "JumpGateEffect +0x1c");
static_assert(offsetof(FJumpGateEffect, Rings) == 0x2c, "JumpGateEffect rings +0x2c");
static_assert(sizeof(FJumpGateEffect) == 0xe0, "JumpGateEffect operator_new(0xe0)");

struct FJumpShipEffect
{
    // FUN_005038c0 -- the no-gate constructor.
    explicit FJumpShipEffect(FClientShipGameobj* Ship);
    // FUN_00503440 -- the constructor for a jump through GateSolar (a jump gate / hole solar
    // gameobj). Caller: FUN_00543530 (client_gameobj.cpp).
    FJumpShipEffect(FClientShipGameobj* Ship, FClientSolarGameobj* GateSolar);
    // FUN_00503a80.
    ~FJumpShipEffect();

    FJumpShipEffect(FJumpShipEffect const&) = delete;
    FJumpShipEffect& operator=(FJumpShipEffect const&) = delete;

    // FUN_00503e20 -- the camera-shake amplitude for the ship's jump state, unrounded. Caller:
    // FHudCamera::UpdateShake.
    double ShakeAmplitude() const;

    // The four state hooks FUN_005437d0 (FClientShipGameobj::SetJumpState) calls. Its case 3
    // calls a fifth that the linker folded into an empty function (0x00401e90), so there is
    // nothing to port for it.
    // FUN_00503ea0, state 1: with a tunnel, tunnel state 1 and the tunnel effect (+0x18)
    // started at +0xa8 into FxB.
    void StartJumpOut();
    // FUN_00504210, state 2: tunnel state 2; FxB moved onto the ship, and the
    // descriptor's jump_out_effect started at the ship into FxA and moved onto the ship too.
    void EnterTunnel();
    // FUN_00504470, state 4: tunnel state 3; the descriptor's jump_in_effect
    // started at the ship into FxC and moved onto it; +0xd8 = 1.
    void StartJumpIn();
    // FUN_00504640, state 5: tunnel state 0; the descriptor's jump done
    // effect (player or non-player) started on the ship into FxD.
    void FinishJump();

    // FUN_00503cd0 -- the per-frame update. Caller: the ship update FUN_00545050
    // (FClientShipGameobj::update), with its clamped step. States
    // 2/3 advance the tunnel; in state 4, once the clock passes JumpInTime - KillTimeBeforeDone,
    // the tunnel effect FxB is stopped and released and +0x6d latches.
    void Update(float Dt);

    JumpShipEffectDesc* Desc;        // +0x00  FUN_00502b00 / DAT_00674fd0
    // +0x04 .. +0x20 -- FUN_00503440 copies them from the gate's FJumpEffectDesc (+0x44..+0x63;
    // JumpOutTime is 0 when the gate's type has bit 0x800). FUN_00503e20 divides by JumpOutTime
    // in state 1 and by JumpInTime in state 4, against the clock at +0x70.
    float JumpOutTime;                 // +0x04  ctor 0
    float JumpOutTunnelTime;           // +0x08  ctor 5.0f
    float JumpInTunnelTime;            // +0x0c  ctor 5.0f
    float JumpInTime;                  // +0x10  FUN_005038c0 0.5f, FUN_00503440 0
    float KillTimeBeforeDone;          // +0x14  ctor 0.5f
    ID_String TunnelEffect;            // +0x18  clear(); FUN_00503440: jump_tunnel_effect
    unsigned char const* Ambient;      // +0x1c  &desc jump_ambient (FUN_00503440), else 0
    unsigned char const* Color;        // +0x20  &desc jump_background_color; FUN_00504880
    FGateTunnel* Tunnel;               // +0x24  the GateTunnel (FUN_004fedd0), player only
    FJumpFxCompanion FxA;              // +0x28
    FJumpFxCompanion FxB;              // +0x38
    FJumpFxCompanion FxC;              // +0x48
    FJumpFxCompanion FxD;              // +0x58  also linked into the ship's +0x28 effect list
    FClientShipGameobj* Ship;          // +0x68
    unsigned char Field_0x6c;          // +0x6c  0 by FUN_005038c0 / FUN_00503440; no reader found
    unsigned char bTunnelEffectKilled;          // +0x6d  ctor 0; FUN_00503cd0 sets 1, FUN_00503ea0 0
    unsigned char Pad6e[2];
    float Clock;                  // +0x70  ctor 0; the effect's clock (FUN_00503e20)
    // +0x74 / +0x80 -- where the ship comes out of the jump: FUN_00543630 copies its Vector and
    // Matrix arguments here; FUN_005437d0 case 4 hands both to CShip::jump_in /
    // CObject::beam_object.
    Vector JumpInPosition;             // +0x74
    Matrix JumpInOrientation;          // +0x80
    unsigned DestSystem;               // +0xa4  FUN_00503440: the gate CSolar's +0x1b4 (player)
    Transform GateHardpointFrame;              // +0xa8  identity; FUN_00503440: the gate hardpoint
    unsigned char bSkipFirstJumpInTick;          // +0xd8  ctor 0; FUN_00503cd0 clears it
    unsigned char Padd9[3];
};
static_assert(offsetof(FJumpShipEffect, TunnelEffect) == 0x18, "JumpShipEffect +0x18");
static_assert(offsetof(FJumpShipEffect, Color) == 0x20, "JumpShipEffect colour +0x20");
static_assert(offsetof(FJumpShipEffect, FxA) == 0x28, "JumpShipEffect +0x28");
static_assert(offsetof(FJumpShipEffect, FxD) == 0x58, "JumpShipEffect +0x58");
static_assert(offsetof(FJumpShipEffect, Ship) == 0x68, "JumpShipEffect ship +0x68");
static_assert(offsetof(FJumpShipEffect, Clock) == 0x70, "JumpShipEffect +0x70");
static_assert(offsetof(FJumpShipEffect, JumpInPosition) == 0x74, "JumpShipEffect +0x74");
static_assert(offsetof(FJumpShipEffect, JumpInOrientation) == 0x80, "JumpShipEffect +0x80");
static_assert(offsetof(FJumpShipEffect, DestSystem) == 0xa4, "JumpShipEffect +0xa4");
static_assert(offsetof(FJumpShipEffect, GateHardpointFrame) == 0xa8, "JumpShipEffect transform +0xa8");
static_assert(offsetof(FJumpShipEffect, bSkipFirstJumpInTick) == 0xd8, "JumpShipEffect +0xd8");
static_assert(sizeof(FJumpShipEffect) == 0xdc, "JumpShipEffect operator_new(0xdc)");

// FUN_00502b00 -- DAT_00674fd0, the JumpShipEffectDesc the [JumpShipEffect] section
// of the jump-effect INI (FUN_005020a0) loads; the first call without one warns
// and news a default (five cleared ids).
JumpShipEffectDesc* JumpShipEffectDescGet();

// FUN_005020a0 (caller: the space init FUN_0054ab40) --
// reads the [Data] jump_effect INI: every [JumpGateEffect] section is appended to the
// DAT_00674fd8 record list, a [JumpShipEffect] section replaces DAT_00674fd0.
void JumpEffectIniLoad();

// FUN_00502aa0 (caller: the space teardown) -- empties the
// DAT_00674fd8 list and frees DAT_00674fd0.
void JumpEffectDescsClear();
