// MoveIdea: the idea that flies the ship to a point, along a direction or toward a watched
// object and stops it there, with the MoveMode, MoveTargetKind and MoveStopStyle values it uses.
// The constructor, slot and setter notes are below the includes.
//
// Retail: Common.dll, class MoveIdea.

#pragma once

#include "Idea.h"  // BaseIdea, StopIdea (m_EmbeddedStop)

#include <cstddef>

// MoveIdea::Mode (+0x34), selected by SetMode. Picks the thrust equipment the idea throttles
// with (SetThrottleScale: THRUST_EQUIP_ENGINE / THRUST_EQUIP_TRADELANE / THRUST_EQUIP_CRUISE) and
// which ThrustManager throttle Update drives (cruise for 2, engine for the rest).
enum MoveMode
{
    MOVE_MODE_ENGINE = 0,
    MOVE_MODE_TRADELANE = 1,
    MOVE_MODE_CRUISE = 2,
};

// MoveIdea::m_TargetKind48 (+0x48), stamped by the four target setters.
enum MoveTargetKind
{
    MOVE_TARGET_NONE = 0,
    MOVE_TARGET_OBJECT = 1,      // SetWatchObject
    MOVE_TARGET_POINT = 2,       // SetPosition
    MOVE_TARGET_DIRECTION = 3,   // SetDirection / SetDirectionFrom
};

// MoveIdea::m_StopStyle (+0x44, SetField44), the stopping-speed lookahead Update uses once the
// target is within reach (see m_StopStyle below). GotoBehavior stores `m_FlyThrough ? 2 : 0`.
enum MoveStopStyle
{
    MOVE_STOP_THROTTLE_CUT = 0,   // SetThrottle(0), lookahead FUN_062e5ab0
    MOVE_STOP_IDEA = 1,          // the embedded StopIdea, lookahead FUN_062e58f0
    MOVE_STOP_FLY_THROUGH = 2,    // no lookahead, nothing stopped
};

// ============================================================================
// MoveIdea : public BaseIdea -- ".?AVMoveIdea@@", ctor FUN_062d4e60, 0x78 bytes.
// ============================================================================
// Ctor: zeroes Watcher (+0x14), Position/Direction (+0x1c/+0x28), Mode (+0x34),
// +0x44, m_TargetKind48, m_Offset4c, +0x58, +0x5c/+0x60; +0x38 = pi, +0x3c = 200.0f,
// +0x40 = 1.0f, +0x59 = 1; builds the StopIdea at +0x64 inline (vptr 063a0448,
// rel+0x0c untouched).
//
// Slot 0, LAB_062d4f20: BaseIdea's guard and stores, then
//   .text:062d4f55 Object->get_angular_speed_XY(0.0f, 1.0f) (vt+0xf0) -> +0x60
//   .text:062d4f68 Object->get_speed(1.0f, 1)              (vt+0xd8) -> +0x5c
//   .text:062d4f83 m_EmbeddedStop.SetContext(Object, Handle, Context)
//
// Slot 1, LAB_062d4fa0 (596 instructions): the mid-body `PUSH EBX` (062d50e5) /
// `POP EBX` (062d5325) shift every later [ESP+disp] by four. Handle+0x14fc is the
// AITarget block: its (radius, centre) pair is refreshed at most once per tick
// through the gate byte Handle[0x157a] (062d4fc8/062d4fed), and its +0x84 is the
// owner's IObjInspect*. Returns 0 steering, 1 arrived (Commit() called), 2 cruise
// gate refused, 3 no Object.
//
// Slot 3, LAB_062d6540 (`MOV AX,0x6; RET`), shared with MatchThrottle2Idea's slot 3.
//
// Slot 4, LAB_062d56b0:
//   Handle->Thrust.SetNudgeDirection(zero)                       (FUN_062e8ce0)
//   if (Mode != 1 && 0 <= m_StopStyle && m_StopStyle <= 1)           (signed JL/JG)
//       SetThrottle(0.0f, 0); SetThrottle(0.0f, 2);              (FUN_062e89a0)
//   then [[Context+0xc]]+0x64 = 0 and +0x200..+0x208 = {0,0,0}.
//
// ----------------------------------------------------------------------------
// Non-virtual setters and their /OPT:ICF folds. Retail calls them by address,
// and most share an address with an unrelated class's identical method, so
// Ghidra labels the call sites with the other owner's name. Ownership comes from
// the receivers: GotoBehavior+0x2c and TrailBehavior+0x148 are MoveIdeas (their
// ctors call FUN_062d4e60 on them), and TrailBehavior's block at
// .text:062cb03a-062cb068 calls five setters in a row on EBP+0x148.
//   .text:063275f0 `MOV [ECX+0x38],EAX; RET 4`  also TextRenderContext::set_origin_h
//   .text:062a66b0 `MOV [ECX+0x3c],EAX; RET 4`  also DeviceTRC::bind_to_dc,
//                                              CAsteroidField::set_system
//   .text:062a33e0 `MOV [ECX+0x40],EAX; RET 4`  also CAsteroidCube::set_state
//   .text:062d88b0 `MOV [ECX+0x44],EAX; RET 4`  21 call sites, linker glue
//   .text:062d5a10 `MOV [ECX+0x58],AL;  RET 4`
// ============================================================================
class CMoveIdea : public CBaseIdea  // retail: MoveIdea
{
public:
    CMoveIdea();

    // Slot 0, LAB_062d4f20.
    bool SetContext(IObjRW* inObject, SystemManager* inHandle, IBehaviorManager* inContext) override;

    // Slot 1, LAB_062d4fa0. Returns 0/1/2/3 (see above).
    int Update(float deltaTime) override;

    short GetKind() const override { return 6; }

    // Slot 4, LAB_062d56b0.
    void Commit() override;

    // ---- Non-virtual setters (see the fold table above). ----

    // FUN_062d5840, RET 4. m_TargetKind48 = 2, Position = Pos, then mirrors
    // Position into the owning slot array at `[[Context+0xc]]+0x200..+0x208`.
    void SetPosition(Vector const& pos);

    // FUN_062d5890, RET 4. m_TargetKind48 = 3, Direction = Dir, then renormalizes
    // Direction in place (no zero-length guard, matching retail).
    void SetDirection(Vector const& dir);

    // FUN_062d58f0, RET 4. m_TargetKind48 = 3, Direction = -(Src+0x08, Src+0x14,
    // Src+0x20) -- a foreign object's basis-vector column -- then renormalizes.
    void SetDirectionFrom(Matrix const* src);

    // FUN_062d5760, RET 4. m_TargetKind48 = 1 and Watcher.set(Object+8) when
    // Object is non-null, else m_TargetKind48 = 0 and Watcher.set(nullptr). Then
    // mirrors the watched object's id into the slot array's +0x64 and its
    // position into +0x200..+0x208 (or zeroes both when cleared).
    void SetWatchObject(void const* object);

    // FUN_062d5980, RET 4. The Mode 0/1/2 transition machine -- see the .cpp
    // for the exact branch table. Ends with Mode = NewMode on every path.
    void SetMode(int newMode);

    // Folded at .text:063275f0 (= TextRenderContext::set_origin_h).
    // m_MaxThrustBearing = Value. Most call sites pass 0x40490fdb (pi, the ctor
    // default); DockBehavior passes 0x3eb2b8c3 at .text:062c4400.
    void SetAngle38(float value);

    // Folded at .text:062a66b0 (= DeviceTRC::bind_to_dc). m_ArrivalRange =
    // Value. Retail passes a dword straight through, so callers holding the
    // value as raw bits must reinterpret rather than convert.
    void SetRange3c(float value);

    // Folded at .text:062a33e0 (= CmnAsteroid::CAsteroidCube::set_state).
    // Throttle = Value.
    void SetScale40(float value);

    // FUN_062d5a20, RET 4. Throttle = Object->get_projected_throttle(Value, T)
    // (vt+0xd4 via FUN_062e5b70), T chosen by Mode: 0 -> 1 (Engine), 1 -> 3
    // (Tradelane), 2 -> 4 (Cruise). Retail's default arm forwards Value's raw float
    // bits as the enum; reproduced (see the .cpp).
    void SetThrottleScale(float value);

    // Folded at .text:062d88b0. m_StopStyle = Value (callers pass 0 and 2).
    void SetField44(int value);

    // Folded at .text:062d5a10. m_Field58 = the raw byte (GotoBehavior::Slot10
    // passes op+0x59 unnormalised).
    void SetField58(unsigned char value);

    // .text:062d5a70: m_KillEngineOffBearing = the raw byte. One call site,
    // .text:062c43f4, on DockBehavior's MoveIdea (EDI = ESI+0x30 at .text:062c4380).
    void SetField59(unsigned char value);

    // ---- Fields. m_Field58 has no reader in MoveIdea's code (062d4e60-062d5a80). ----
    BaseWatcher m_Watcher;        // +0x14, ends +0x1c.
    Vector m_Position;              // +0x1c, ends +0x28. Written by SetPosition()
                                   // (which also stamps m_TargetKind48 = 2) and
                                   // mirrored into the owning slot array.
    Vector m_Direction;               // +0x28, ends +0x34. Written by
                                     // SetDirection()/SetDirectionFrom() (both
                                     // stamp m_TargetKind48 = 3), always kept
                                     // normalized by those setters.
    int m_Mode;                         // +0x34. Ctor-zeroed. SetMode()'s 0/1/2
                                       // transition state; Commit() compares it
                                       // against 1.
    // +0x38. Ctor default PI (0x40490fdb); SetAngle38().
    // Update() FCOMPs BearingAngleToPoint(Object, Goal) against it (062d5422,
    // 062d55fe): strictly below -> thrust toward Goal (SetThrottle at 062d543a /
    // 062d5667); otherwise cruise is dropped (062d544e) or the throttle is cut to 0
    // and the engine switched per m_KillEngineOffBearing (062d5683-062d569f).
    float m_MaxThrustBearing;
    // +0x3c. Ctor default 200.0f; SetRange3c(). Update()
    // commits and returns 1 when the squared target distance is below its square
    // (062d50b4-062d50dc), and adds it to the stopping lookahead at 062d5340.
    float m_ArrivalRange;
    // +0x40. Ctor default 1.0f; SetScale40(), and
    // SetThrottleScale() stores get_projected_throttle into it. Update() passes it as
    // ThrustManager::SetThrottle's throttle (062d5435-062d543a cruise, 062d560b the
    // cap of the engine throttle) and scales the nudge direction by it (062d5511).
    float m_Throttle;
    // +0x44. Ctor-zeroed; SetField44(). How Update() slows down
    // once the stopping lookahead reaches the target while still moving:
    // 0 = throttle cut (SetThrottle(0), lookahead FUN_062e5ab0), 1 = m_EmbeddedStop
    // (StopIdea) Update, lookahead FUN_062e58f0; 2 (any other) = no
    // lookahead, nothing done, and Mode 2 is not dropped near the target
    // (062d51e5). Commit() zeroes both throttles only for 0..1 (062d56e4).
    int m_StopStyle;
    int m_TargetKind48;                           // +0x48. Ctor-zeroed. 0 = nothing,
                                                 // 1 = watched object, 2 = fixed point,
                                                 // 3 = direction vector -- stamped by
                                                 // the four target setters above.
    Vector m_Offset4c;                              // +0x4c, ends +0x58. Ctor-zeroed.
                                                   // An offset in the owner's frame:
                                                   // Update() rotates it into world
                                                   // space (TransformMatrix Source,
                                                   // .text:062d5023) and adds it to
                                                   // the cached nav centre.
    unsigned char m_Field58;                              // +0x58. Ctor-zeroed; SetField58() (ICF fold .text:062d5a10)
                                                        // stores Goto's +0x367 here; no reader
    // +0x59. Ctor default 1; SetField59(). Read only at 062d5692:
    // when the bearing is not below m_MaxThrustBearing, Update() calls
    // ThrustManager::SetEngineActive(m_KillEngineOffBearing == 0).
    unsigned char m_KillEngineOffBearing;
    float m_MaxSpeed5c;                                         // +0x5c. Ctor-zeroed;
                                                               // SetContext() fills it from
                                                               // Object->get_speed(1.0f, 1).
    float m_MaxAngularSpeedXY60;                                  // +0x60. Ctor-zeroed;
                                                                 // SetContext() fills it from
                                                                 // Object->
                                                                 // get_angular_speed_XY(0,1).
    CStopIdea m_EmbeddedStop;         // +0x64, ends +0x78.
};
static_assert(offsetof(CMoveIdea, m_Watcher) == 0x14, "CMoveIdea::Watcher offset");
static_assert(offsetof(CMoveIdea, m_Position) == 0x1c, "CMoveIdea::Position offset");
static_assert(offsetof(CMoveIdea, m_Direction) == 0x28, "CMoveIdea::Direction offset");
static_assert(offsetof(CMoveIdea, m_Mode) == 0x34, "CMoveIdea::Mode offset");
static_assert(offsetof(CMoveIdea, m_MaxThrustBearing) == 0x38, "CMoveIdea::MaxThrustBearing offset");
static_assert(offsetof(CMoveIdea, m_ArrivalRange) == 0x3c, "CMoveIdea::ArrivalRange offset");
static_assert(offsetof(CMoveIdea, m_Throttle) == 0x40, "CMoveIdea::Throttle offset");
static_assert(offsetof(CMoveIdea, m_StopStyle) == 0x44, "CMoveIdea::StopStyle offset");
static_assert(offsetof(CMoveIdea, m_TargetKind48) == 0x48, "CMoveIdea::TargetKind48 offset");
static_assert(offsetof(CMoveIdea, m_Offset4c) == 0x4c, "CMoveIdea::Offset4c offset");
static_assert(offsetof(CMoveIdea, m_Field58) == 0x58, "CMoveIdea::Field58 offset");
static_assert(offsetof(CMoveIdea, m_KillEngineOffBearing) == 0x59, "CMoveIdea::bKillEngineOffBearing offset");
static_assert(offsetof(CMoveIdea, m_MaxSpeed5c) == 0x5c, "CMoveIdea::MaxSpeed5c offset");
static_assert(offsetof(CMoveIdea, m_MaxAngularSpeedXY60) == 0x60, "CMoveIdea::MaxAngularSpeedXY60 offset");
static_assert(offsetof(CMoveIdea, m_EmbeddedStop) == 0x64, "CMoveIdea::EmbeddedStop offset");
static_assert(sizeof(CMoveIdea) == 0x78, "CMoveIdea size 0x78");
