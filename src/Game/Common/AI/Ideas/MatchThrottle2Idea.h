// MatchThrottle2Idea: the idea that matches a watched ship's throttle (and optionally its cruise
// and nudge) to hold station on it. The RTTI, vtable and layout notes are below the includes.
//
// Retail: Common.dll, class MatchThrottle2Idea.

#pragma once

#include "Idea.h"  // BaseIdea

#include <cstddef>

// ============================================================================
// MatchThrottle2Idea : public BaseIdea -- RTTI COL 063a9a48 at [vtable-4] of
// .rdata:063a047c names ".?AVMatchThrottle2Idea@@"; its ClassHierarchyDescriptor
// (063a9a38, numBaseClasses 2) is [MatchThrottle2Idea, BaseIdea]. Ctor FUN_062d5aa0,
// sizeof 0x5c. Embedded at TrailBehavior+0x2c and at +0x34 of the FUN_062cb2b0
// family (FollowBehavior, FormationBehavior).
//
// Its layout is not MoveIdea's: the ctor never writes +0x28, stores pi/4 as a float
// at +0x34, and nothing reads +0x48. MoveIdea's setters FUN_062d5760/5840/5890/58f0/
// 5980 are not its methods (every call site's receiver is a MoveIdea).
//
// The class matches the watched ship's throttle (and optionally its cruise and
// nudge): Update measures the distance and closing speed to the watched object,
// converts them through the owner's thrust model (IObjInspect get_projected_throttle,
// get_speed, get_time_to_accelerate, get_distance_travelled) into a throttle and
// drives the ThrustManager with it.
//
// Vtable .rdata:063a047c, six slots:
//   0 LAB_062d5b50 SetContext   1 LAB_062d5ce0 Update   2 LAB_062d5bf0 Slot2
//   3 LAB_062d6540 GetKind (6, folded with MoveIdea's)  4 LAB_062d6550 Commit
//   5 .text:0632c0c0 BaseIdea::Slot5
// Non-virtual members: FUN_062d65f0 SetWatchAndPosition, FUN_062d6670
// SetWatchAndDistance, FUN_062d6700..062d6740 the five one-store setters, and
// BaseIdea::PublishTargetID (FUN_062d4e50, called on TrailBehavior+0x2c).
// ============================================================================
class CMatchThrottle2Idea : public CBaseIdea  // retail: MatchThrottle2Idea
{
public:
    // FUN_062d5aa0 (.text:062d5aa0-062d5b48).
    CMatchThrottle2Idea();

    // Slot 0, LAB_062d5b50 (RET 0xc): rejects a null Object or Handle; otherwise
    // stores the three, Attached = 1, and seeds m_Speed4c / m_Speed50 from the
    // owner's thrust model (cruise and engine).
    bool SetContext(IObjRW* inObject, SystemManager* inHandle, IBehaviorManager* inContext) override;

    // Slot 1, LAB_062d5ce0 (RET 4, 677 instructions).
    int Update(float deltaTime) override;

    // Slot 2, LAB_062d5bf0 (RET 4, argument unread): engage or drop cruise to
    // follow the watched ship.
    void SyncCruise(float deltaTime) override;

    // Slot 3, LAB_062d6540 `MOV AX,0x6; RET` -- the same address as MoveIdea's.
    short GetKind() const override { return 6; }

    // Slot 4, LAB_062d6550 (RET 0).
    void Commit() override;

    // FUN_062d65f0 (RET 8): watch Object, aim at Point, m_Distance28 = 0, and mirror
    // the watched object's position into PathfindManager::m_CachedTargetPosition.
    void SetWatchAndPosition(void const* object, Vector const& point);

    // FUN_062d6670 (RET 8): watch Object, Position = 0, m_Distance28 = Distance, and
    // the same mirror.
    void SetWatchAndDistance(void const* object, float distance);

    // FUN_062d6700 / 062d6710 / 062d6720 / 062d6730: `MOV AL,[ESP+4]; MOV
    // [ECX+0x38+n],AL; RET 4` -- the raw argument byte is stored, not normalised
    // (FollowBehavior::Slot27 passes m_KeepThrottleOnCommit's byte through at 062cd205-062cd210).
    void SetMatchCruise(unsigned char value) { m_MatchCruise = value; }
    void SetKeepThrottleOnCommit(unsigned char value) { m_KeepThrottleOnCommit = value; }
    void SetMatchNudge(unsigned char value) { m_MatchNudge = value; }
    void SetAllowAfterburner(unsigned char value) { m_AllowAfterburner = value; }

    // FUN_062d6740: `MOV EAX,[ESP+4]; MOV [ECX+0x58],EAX; RET 4`.
    void SetCatchUpRange(float range) { m_CatchUpRange58 = range; }

    // .text:063275d0 `MOV [ECX+0x34],EAX; RET 4` (ICF-folded; one call site on this
    // class, TrailBehavior::SetContext at .text:062ca5cf with pi).
    void SetMaxBearing(float angle) { m_MaxBearing34 = angle; }

    // ---- own fields (+0x14..+0x5b) ----
    BaseWatcher m_Watcher;          // +0x14  the ship being matched
    Vector m_Position;              // +0x1c  Update: the watched centre; FUN_062d65f0: the point
    float m_Distance28;             // +0x28  standoff distance; NOT written by the ctor
    float m_Speed2c;                // +0x2c  ctor 0; Update: m_Speed4c / m_Speed50 or a travel distance
    float m_ThrottleBias30;         // +0x30  ctor 0; Update's throttle correction
    float m_MaxBearing34;           // +0x34  ctor pi/4 (0x3f490fdb)
    unsigned char m_MatchCruise;   // +0x38  ctor 1: follow the watched ship's cruise (SyncCruise, Update's
                                  // is_cruise_active query)
    unsigned char m_KeepThrottleOnCommit; // +0x39  ctor 0: Commit leaves throttle and cruise alone when set
    unsigned char m_MatchNudge;    // +0x3a  ctor 0: copy the watched ship's nudge vector
    unsigned char m_AllowAfterburner; // +0x3b  ctor 0: afterburner allowed (else SetThrustersActive(false) unless
                                     // Timers[4] is active)
    unsigned char m_AllowCatchUp;  // +0x3c  ctor 1: catch up (throttle 1.2, cruise) beyond m_CatchUpRange58
    unsigned char m_CatchingUp;    // +0x3d  catching up this tick (Update writes it); SyncCruise keeps cruise while set
    float m_ClosingFloor40;         // +0x40  ctor -200.0f
    float m_ClosingBias44;          // +0x44  ctor -0.5f
    float m_Field48;                // +0x48  ctor 0.05f (0x3d4ccccd); no reader in this class's code
    float m_Speed4c;                // +0x4c  SetContext: cruise-type speed + 300
    float m_Speed50;                // +0x50  SetContext: engine-type speed + 50
    float m_ClosingWindow54;        // +0x54  ctor 5.0f
    float m_CatchUpRange58;         // +0x58  ctor 500.0f; FUN_062d6740
};
static_assert(offsetof(CMatchThrottle2Idea, m_Watcher) == 0x14, "CMatchThrottle2Idea::Watcher offset");
static_assert(offsetof(CMatchThrottle2Idea, m_Position) == 0x1c, "CMatchThrottle2Idea::Position offset");
static_assert(offsetof(CMatchThrottle2Idea, m_Distance28) == 0x28, "CMatchThrottle2Idea::Distance28 offset");
static_assert(offsetof(CMatchThrottle2Idea, m_Speed2c) == 0x2c, "CMatchThrottle2Idea::Speed2c offset");
static_assert(offsetof(CMatchThrottle2Idea, m_ThrottleBias30) == 0x30, "CMatchThrottle2Idea::ThrottleBias30 offset");
static_assert(offsetof(CMatchThrottle2Idea, m_MaxBearing34) == 0x34, "CMatchThrottle2Idea::MaxBearing34 offset");
static_assert(offsetof(CMatchThrottle2Idea, m_MatchCruise) == 0x38, "CMatchThrottle2Idea::bMatchCruise offset");
static_assert(offsetof(CMatchThrottle2Idea, m_CatchingUp) == 0x3d, "CMatchThrottle2Idea::bCatchingUp offset");
static_assert(offsetof(CMatchThrottle2Idea, m_ClosingFloor40) == 0x40, "CMatchThrottle2Idea::ClosingFloor40 offset");
static_assert(offsetof(CMatchThrottle2Idea, m_Field48) == 0x48, "CMatchThrottle2Idea::Field48 offset");
static_assert(offsetof(CMatchThrottle2Idea, m_Speed4c) == 0x4c, "CMatchThrottle2Idea::Speed4c offset");
static_assert(offsetof(CMatchThrottle2Idea, m_ClosingWindow54) == 0x54, "CMatchThrottle2Idea::ClosingWindow54 offset");
static_assert(offsetof(CMatchThrottle2Idea, m_CatchUpRange58) == 0x58, "CMatchThrottle2Idea::CatchUpRange58 offset");
static_assert(sizeof(CMatchThrottle2Idea) == 0x5c, "CMatchThrottle2Idea size (operator-new-free embed; next member at +0x5c in every owner)");
