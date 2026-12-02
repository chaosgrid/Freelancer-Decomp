// pub::AI::BaseOp and the directive operations derived from it (goto, follow, face, strafe, trail,
// ram, tractor, formation, evade, dock, launch, delay, guide, ...), with the parameter structs
// SetFlagParams, SetPersonalityParams and SetZoneBehaviorParams.
//
// Implemented in AI/common_directiveops.cpp.
//
// Retail: Common.dll, class pub::AI::BaseOp and its subclasses.

#pragma once

#include "common_pubtypes.h"
#include "common_personality.h" // Personality (SetPersonalityParams)

namespace pub { namespace AI {

// ============================================================================
// BaseOp — base class for directive operations
// ============================================================================

// Retail exports only the OP_TYPE ctor (.text:062a8740), the copy ctor (.text:062a8760)
// and the vftable (.rdata:0639e0d0), whose single slot is _purecall: validate() is pure and
// there is no virtual destructor. operator= is deleted so the compiler does not emit and
// export one (retail has none).
class COMMON_API BaseOp
{
public:
    BaseOp(OP_TYPE Type);
    BaseOp(BaseOp const& Other);
    BaseOp& operator=(BaseOp const& Other) = delete;

    virtual bool validate() = 0;   // vftable slot 0 (+0x00)

    OP_TYPE  OpType;               // +0x04  operation type
    // +0x08  0. The directive's priority (DirectivePriority values): Server.dll
    // pub::AI::SubmitDirective copies it into word 1 of the IDirectiveInfo it hands to
    // IBehaviorManager::set_current_directive -- the word set_directive_priority rewrites --
    // and Content's [ObjList] directives default a 0 to the ship's own priority.
    // A raw dword because every producer stores plain numbers.
    uint32_t Priority;
};

static_assert(offsetof(BaseOp, Priority) == 0x08, "BaseOp +0x08");
static_assert(sizeof(BaseOp) == 0x0C, "BaseOp size");

// ============================================================================
// Directive operations
// ============================================================================
//
// Layouts from each op's default ctor (Common.dll.c 0x7AE20-0x7B2A0), copy ctor
// (0x48A60-0x48EE0) and validate() (0x7AE60-0x7B360); the comment column is the ctor
// default. Unnamed fields are Field_XX by offset. Names come from the consumers
// (GotoBehavior / DockBehavior / GuideBehavior / ... OnApplyDirective), Content's [ObjList]
// parsers and Server's SubmitDirective.
//
// "Tether" fields: an optional object the ship keeps company with. Its id is watched by the
// behaviour's 0x1c-byte proximity watcher (ProxWatcherInit, FUN_062c29f0), which caps the
// speed by the near / far ranges and reports zone changes through
// ContentCallback::tether_object_event (Content's Cnd_TetherBroke). The cruise ratio is a
// float stored in an integer field (0 = derive it from the two ships' speeds).
//
// Retail exports per op: default ctor, copy ctor, vftable and the virtual validate(). The
// Directive* ops are classes, the three Set*Params structs. No operator= or destructor is
// exported, so operator= is deleted (see BaseOp).

class COMMON_API DirectiveGotoOp : public BaseOp
{
public:
    // +0x0C: 0 = fly to TargetId, 1 = to Destination, 2 = along the spline (Content's
    // GotoShip / GotoVec / GotoSpline); GotoBehavior::OnApplyDirective fails any other value.
    int32_t GotoKind;              // +0x0C  3
    Vector  Destination;           // +0x10  0,0,0 (validate rejects NaN components)
    int32_t TargetId;              // +0x1C  0     object to fly to (validate: no Destination with it)
    // +0x20..+0x4C: the spline's four control points as float bits, in memory order P1, P2,
    // P0, P3 (GotoBehavior builds the ICRSplineSegment from +0x38 / +0x20 / +0x2c / +0x44).
    uint32_t SplineP1X;            // +0x20  0
    uint32_t SplineP1Y;            // +0x24  0
    uint32_t SplineP1Z;            // +0x28  0
    uint32_t SplineP2X;            // +0x2C  0
    uint32_t SplineP2Y;            // +0x30  0
    uint32_t SplineP2Z;            // +0x34  0
    uint32_t SplineP0X;            // +0x38  0
    uint32_t SplineP0Y;            // +0x3C  0
    uint32_t SplineP0Z;            // +0x40  0
    uint32_t SplineP3X;            // +0x44  0
    uint32_t SplineP3Y;            // +0x48  0
    uint32_t SplineP3Z;            // +0x4C  0
    float   ArrivalRange;          // +0x50  500.0  (validate: must be >= 0)
    // +0x54: speed limit; above 1e-5 GotoBehavior turns it into its MaxThrottle through
    // get_projected_throttle, otherwise full throttle.
    float   MaxSpeed;              // +0x54  -1.0
    // +0x58: set = no stop at the destination (the Move / SplineMove Ideas get StopStyle 2,
    // "no slow-down"); Content's patrols and guides set it, the player's HUD goto clears it.
    uint8_t bFlyThrough;           // +0x58  0
    // +0x59  1. GotoBehavior::OnApplyDirective copies it to GotoBehavior+0x367 (.text:062fe86c)
    // and through FUN_062d5a10 to MoveIdea+0x58; no instruction in common.dll reads either copy.
    uint8_t Field_59;
    uint8_t bGotoCruise;           // +0x5A  0     "goto_cruise": force cruise on
    uint8_t bGotoNoCruise;         // +0x5B  0     "goto_no_cruise": force cruise off (validate: not both)
    uint32_t TetherObjectId;       // +0x5C  0
    float   TetherNearRange;       // +0x60  200.0
    float   TetherFarRange;        // +0x64  500.0  (validate: must be >= TetherNearRange)
    uint32_t TetherCruiseRatio;    // +0x68  0     float bits
    // +0x6C: set = the pathfinder's obstacle avoidance is switched off for this goto
    // (Behavior::SetAvoidanceAllowed(bDisableAvoidance == 0, 3)).
    uint8_t bDisableAvoidance;     // +0x6C  0

    DirectiveGotoOp();
    DirectiveGotoOp(DirectiveGotoOp const& Other);
    DirectiveGotoOp& operator=(DirectiveGotoOp const& Other) = delete;

    bool validate() override;
};

static_assert(offsetof(DirectiveGotoOp, GotoKind) == 0x0C, "DirectiveGotoOp +0x0C");
static_assert(offsetof(DirectiveGotoOp, Destination) == 0x10, "DirectiveGotoOp +0x10");
static_assert(offsetof(DirectiveGotoOp, ArrivalRange) == 0x50, "DirectiveGotoOp +0x50");
static_assert(offsetof(DirectiveGotoOp, bDisableAvoidance) == 0x6C, "DirectiveGotoOp +0x6C");
static_assert(sizeof(DirectiveGotoOp) == 0x70, "DirectiveGotoOp size");

class COMMON_API DirectiveFollowOp : public BaseOp
{
public:
    uint   TargetId;               // +0x0C  0      object to follow (validate: != 0)
    float  FollowDistance;         // +0x10  150.0
    // +0x14..+0x1C: the offset from the leader FollowBehavior hands to set_follow_offset
    // (Content's Follow / Guide "offset" values, Server's FollowOffset).
    float  FollowOffsetX;          // +0x14  0.0
    float  FollowOffsetY;          // +0x18  0.0
    float  FollowOffsetZ;          // +0x1C  0.0
    float  EngageRange;            // +0x20  400.0  FollowBehavior's readiness range

    DirectiveFollowOp();
    DirectiveFollowOp(DirectiveFollowOp const& Other);
    DirectiveFollowOp& operator=(DirectiveFollowOp const& Other) = delete;

    bool validate() override;
};

static_assert(offsetof(DirectiveFollowOp, TargetId) == 0x0C, "DirectiveFollowOp +0x0C");
static_assert(sizeof(DirectiveFollowOp) == 0x24, "DirectiveFollowOp size");

// Field meanings from FaceBehavior's directive handler (Common .text:062c8b30): Mode 1
// watches TargetId, 2 faces FacePoint, 3 takes Orientation, 4 has no target; any other
// mode fails. The copy ctor (.text:062a8b70) copies FacePoint as a Vector and Orientation
// as a Matrix (9 dwords). Content's [ObjList] "Face" parser writes OBJECT -> 1 / POINT -> 2.
class COMMON_API DirectiveFaceOp : public BaseOp
{
public:
    int32_t  Mode;                 // +0x0C  0  (validate: != 0)
    uint     TargetId;             // +0x10  0  mode 1 object (validate: != 0)
    Vector   FacePoint;            // +0x14  0,0,0  mode 2 point
    Matrix   Orientation;          // +0x20  mode 3; not written by retail default ctor
    uint8_t  bKillEngine;          // +0x44  1  FaceBehavior: SetEngineActive(bKillEngine == 0) on engage

    DirectiveFaceOp();
    DirectiveFaceOp(DirectiveFaceOp const& Other);
    DirectiveFaceOp& operator=(DirectiveFaceOp const& Other) = delete;

    bool validate() override;
};

static_assert(offsetof(DirectiveFaceOp, Mode) == 0x0C, "DirectiveFaceOp +0x0C");
static_assert(offsetof(DirectiveFaceOp, FacePoint) == 0x14, "DirectiveFaceOp +0x14");
static_assert(offsetof(DirectiveFaceOp, Orientation) == 0x20, "DirectiveFaceOp +0x20");
static_assert(offsetof(DirectiveFaceOp, bKillEngine) == 0x44, "DirectiveFaceOp +0x44");
static_assert(sizeof(DirectiveFaceOp) == 0x48, "DirectiveFaceOp size");

class COMMON_API DirectiveStrafeOp : public BaseOp
{
public:
    uint   TargetId;               // +0x0C  0      object to strafe past (validate: != 0)

    DirectiveStrafeOp();
    DirectiveStrafeOp(DirectiveStrafeOp const& Other);
    DirectiveStrafeOp& operator=(DirectiveStrafeOp const& Other) = delete;

    bool validate() override;
};

static_assert(offsetof(DirectiveStrafeOp, TargetId) == 0x0C, "DirectiveStrafeOp +0x0C");
static_assert(sizeof(DirectiveStrafeOp) == 0x10, "DirectiveStrafeOp size");

class COMMON_API DirectiveTrailOp : public BaseOp
{
public:
    uint   TargetId;               // +0x0C  0      object to trail (validate: != 0)
    float  TrailDistance;          // +0x10  150.0
    // +0x14 / +0x18  0.0: written by the ctor and the client's HUD trail request (0); copied by
    // the copy ctor. TrailBehavior::OnApplyDirective reads only +0x0c / +0x10.
    float  Field_14;
    float  Field_18;

    DirectiveTrailOp();
    DirectiveTrailOp(DirectiveTrailOp const& Other);
    DirectiveTrailOp& operator=(DirectiveTrailOp const& Other) = delete;

    bool validate() override;
};

static_assert(offsetof(DirectiveTrailOp, TargetId) == 0x0C, "DirectiveTrailOp +0x0C");
static_assert(sizeof(DirectiveTrailOp) == 0x1C, "DirectiveTrailOp size");

class COMMON_API DirectiveRamOp : public BaseOp
{
public:
    uint   TargetId;               // +0x0C  0      object to ram

    DirectiveRamOp();
    DirectiveRamOp(DirectiveRamOp const& Other);
    DirectiveRamOp& operator=(DirectiveRamOp const& Other) = delete;

    bool validate() override;
};

static_assert(offsetof(DirectiveRamOp, TargetId) == 0x0C, "DirectiveRamOp +0x0C");
static_assert(sizeof(DirectiveRamOp) == 0x10, "DirectiveRamOp size");

class COMMON_API DirectiveTractorBeamOp : public BaseOp
{
public:
    uint    TargetId;              // +0x0C  0      object to tractor (validate: != 0)
    // +0x10  1 (+0x11..+0x13 padding). Content's FObjListTractorBeam::SetTarget (FUN_06f28df0)
    // writes its bool argument (PatrolGuides passes false); LootBehavior::OnApplyDirective
    // copies it to LootBehavior+0x16c (.text:062cee35), which nothing reads.
    uint8_t Field_10;

    DirectiveTractorBeamOp();
    DirectiveTractorBeamOp(DirectiveTractorBeamOp const& Other);
    DirectiveTractorBeamOp& operator=(DirectiveTractorBeamOp const& Other) = delete;

    bool validate() override;
};

static_assert(offsetof(DirectiveTractorBeamOp, TargetId) == 0x0C, "DirectiveTractorBeamOp +0x0C");
static_assert(offsetof(DirectiveTractorBeamOp, Field_10) == 0x10, "DirectiveTractorBeamOp +0x10");
static_assert(sizeof(DirectiveTractorBeamOp) == 0x14, "DirectiveTractorBeamOp size");

class COMMON_API DirectiveFormationOp : public BaseOp
{
public:
    // No fields beyond BaseOp.

    DirectiveFormationOp();
    DirectiveFormationOp(DirectiveFormationOp const& Other);
    DirectiveFormationOp& operator=(DirectiveFormationOp const& Other) = delete;

    bool validate() override;
};

static_assert(sizeof(DirectiveFormationOp) == 0x0C, "DirectiveFormationOp size");

class COMMON_API DirectiveEvadeOp : public BaseOp
{
public:
    uint   ThreatId;               // +0x0C  0      threat to evade

    DirectiveEvadeOp();
    DirectiveEvadeOp(DirectiveEvadeOp const& Other);
    DirectiveEvadeOp& operator=(DirectiveEvadeOp const& Other) = delete;

    bool validate() override;
};

static_assert(offsetof(DirectiveEvadeOp, ThreatId) == 0x0C, "DirectiveEvadeOp +0x0C");
static_assert(sizeof(DirectiveEvadeOp) == 0x10, "DirectiveEvadeOp size");

class COMMON_API DirectiveDrasticEvadeOp : public BaseOp
{
public:
    // +0x0C: DrasticEvadeBehavior's mode (LAB_062c87c0 / LAB_062c8800): 0 = nudge sideways
    // along m_Nudge.x / m_Nudge.y for Duration seconds, 1 = full reverse throttle for Duration,
    // other values end at once. validate() always returns true.
    uint     Mode;                 // +0x0C  0
    // +0x10: copied whole into the behavior only in mode 0; its z is not used there. Never sent
    // to a client (SETDIRECTIVE carries no drastic-evade op); only the ctors write it.
    Vector   m_Nudge;              // +0x10  0, 0, 0
    float    Duration;             // +0x1C  1.0
    // +0x20..+0x2C  0: written by the ctor, copied by the copy ctor; DrasticEvadeBehavior
    // reads only +0x0c..+0x1c.
    uint32_t Field_20;             // +0x20  0; ctor/copy ctor only, DrasticEvadeBehavior reads +0x0c..+0x1c
    uint32_t Field_24;             // +0x24  0; ctor/copy ctor only, DrasticEvadeBehavior reads +0x0c..+0x1c
    uint32_t Field_28;             // +0x28  0; ctor/copy ctor only, DrasticEvadeBehavior reads +0x0c..+0x1c
    uint32_t Field_2C;             // +0x2C  0; ctor/copy ctor only, DrasticEvadeBehavior reads +0x0c..+0x1c

    DirectiveDrasticEvadeOp();
    DirectiveDrasticEvadeOp(DirectiveDrasticEvadeOp const& Other);
    DirectiveDrasticEvadeOp& operator=(DirectiveDrasticEvadeOp const& Other) = delete;

    bool validate() override;
};

static_assert(offsetof(DirectiveDrasticEvadeOp, Mode) == 0x0C, "DirectiveDrasticEvadeOp +0x0C");
static_assert(offsetof(DirectiveDrasticEvadeOp, m_Nudge) == 0x10, "DirectiveDrasticEvadeOp +0x10");
static_assert(offsetof(DirectiveDrasticEvadeOp, Duration) == 0x1C, "DirectiveDrasticEvadeOp +0x1C");
static_assert(sizeof(DirectiveDrasticEvadeOp) == 0x30, "DirectiveDrasticEvadeOp size");

class COMMON_API DirectiveDockOp : public BaseOp
{
public:
    uint     DockObjectId;         // +0x0C  0      object to dock with
    // +0x10: with a trade-lane ring as DockObjectId, the ring the ship continues to (Content's
    // Dock second value, "NONE" = 0); DockBehavior keeps it as LaneNextRing.
    int32_t  NextRingId;           // +0x10  0
    // +0x14: DockPortIndex is given (every writer sets both; validate: not with index -1);
    // DockBehavior otherwise picks its own port.
    uint8_t  bHasDockPortIndex;    // +0x14  0     (+0x15..+0x17 padding)
    int32_t  DockPortIndex;        // +0x18  -1
    int32_t  TetherObjectId;       // +0x1C  0
    float    TetherNearRange;      // +0x20  200.0
    float    TetherFarRange;       // +0x24  500.0  (validate: must be >= TetherNearRange)
    int32_t  TetherCruiseRatio;    // +0x28  0     float bits

    DirectiveDockOp();
    DirectiveDockOp(DirectiveDockOp const& Other);
    DirectiveDockOp& operator=(DirectiveDockOp const& Other) = delete;

    bool validate() override;
};

static_assert(offsetof(DirectiveDockOp, DockObjectId) == 0x0C, "DirectiveDockOp +0x0C");
static_assert(offsetof(DirectiveDockOp, DockPortIndex) == 0x18, "DirectiveDockOp +0x18");
static_assert(offsetof(DirectiveDockOp, TetherNearRange) == 0x20, "DirectiveDockOp +0x20");
static_assert(sizeof(DirectiveDockOp) == 0x2C, "DirectiveDockOp size");

class COMMON_API DirectiveLaunchOp : public BaseOp
{
public:
    uint    LaunchObjectId;        // +0x0C  0      object to launch from (validate: != 0)
    int32_t DockPortIndex;         // +0x10  -1     (validate: != -1); LaunchBehavior's DockPortIndex
    // +0x14: Content's Launch terminal kind, NONE / BERTH / PAD / MOOR_SMALL / MOOR_MEDIUM /
    // MOOR_LARGE / RING / JUMP_GATE = 0..7 (validate: != 0).
    int32_t TerminalType;          // +0x14  0

    DirectiveLaunchOp();
    DirectiveLaunchOp(DirectiveLaunchOp const& Other);
    DirectiveLaunchOp& operator=(DirectiveLaunchOp const& Other) = delete;

    bool validate() override;
};

static_assert(offsetof(DirectiveLaunchOp, LaunchObjectId) == 0x0C, "DirectiveLaunchOp +0x0C");
static_assert(sizeof(DirectiveLaunchOp) == 0x18, "DirectiveLaunchOp size");

class COMMON_API DirectiveInstantTradelaneOp : public BaseOp
{
public:
    uint    TradeLaneId;           // +0x0C  0      tradelane to use (validate: != 0)
    // +0x10: InstantTradeLaneBehavior's exit ring (go_tradelane's second ring); 0 lets
    // get_lane_start find it.
    int32_t ExitRingId;            // +0x10  0
    // +0x14: float bits, go_tradelane's Speed (InstantTradeLaneBehavior::LaneSpeed).
    int32_t LaneSpeed;             // +0x14  0

    DirectiveInstantTradelaneOp();
    DirectiveInstantTradelaneOp(DirectiveInstantTradelaneOp const& Other);
    DirectiveInstantTradelaneOp& operator=(DirectiveInstantTradelaneOp const& Other) = delete;

    bool validate() override;
};

static_assert(offsetof(DirectiveInstantTradelaneOp, TradeLaneId) == 0x0C, "DirectiveInstantTradelaneOp +0x0C");
static_assert(sizeof(DirectiveInstantTradelaneOp) == 0x18, "DirectiveInstantTradelaneOp size");

class COMMON_API DirectiveDelayOp : public BaseOp
{
public:
    float  DelaySeconds;           // +0x0C  0.0    (validate: != 0.0)

    DirectiveDelayOp();
    DirectiveDelayOp(DirectiveDelayOp const& Other);
    DirectiveDelayOp& operator=(DirectiveDelayOp const& Other) = delete;

    bool validate() override;
};

static_assert(offsetof(DirectiveDelayOp, DelaySeconds) == 0x0C, "DirectiveDelayOp +0x0C");
static_assert(sizeof(DirectiveDelayOp) == 0x10, "DirectiveDelayOp size");

class COMMON_API DirectiveCancelOp : public BaseOp
{
public:
    // No fields beyond BaseOp.

    DirectiveCancelOp();
    DirectiveCancelOp(DirectiveCancelOp const& Other);
    DirectiveCancelOp& operator=(DirectiveCancelOp const& Other) = delete;

    bool validate() override;
};

static_assert(sizeof(DirectiveCancelOp) == 0x0C, "DirectiveCancelOp size");

class COMMON_API DirectiveWaitForShip : public BaseOp
{
public:
    uint     ShipId;               // +0x0C  0      ship to wait for
    uint32_t Field_10;             // +0x10  not written by the retail default ctor (062db250); copy ctor only; no
                                   // reader

    DirectiveWaitForShip();
    DirectiveWaitForShip(DirectiveWaitForShip const& Other);
    DirectiveWaitForShip& operator=(DirectiveWaitForShip const& Other) = delete;

    bool validate() override;
};

static_assert(offsetof(DirectiveWaitForShip, ShipId) == 0x0C, "DirectiveWaitForShip +0x0C");
static_assert(sizeof(DirectiveWaitForShip) == 0x14, "DirectiveWaitForShip size");

class COMMON_API DirectiveWaitForPlayerManeuverOp : public BaseOp
{
public:
    // Passed to BehaviorTypes::get_behavior_id() in validate().
    char const* BehaviorName;      // +0x0C  not written by retail default ctor

    DirectiveWaitForPlayerManeuverOp();
    DirectiveWaitForPlayerManeuverOp(DirectiveWaitForPlayerManeuverOp const& Other);
    DirectiveWaitForPlayerManeuverOp& operator=(DirectiveWaitForPlayerManeuverOp const& Other) = delete;

    bool validate() override;
};

static_assert(offsetof(DirectiveWaitForPlayerManeuverOp, BehaviorName) == 0x0C, "DirectiveWaitForPlayerManeuverOp +0x0C");
static_assert(sizeof(DirectiveWaitForPlayerManeuverOp) == 0x10, "DirectiveWaitForPlayerManeuverOp size");

class COMMON_API DirectiveIdleOp : public BaseOp
{
public:
    // No fields beyond BaseOp.

    DirectiveIdleOp();
    DirectiveIdleOp(DirectiveIdleOp const& Other);
    DirectiveIdleOp& operator=(DirectiveIdleOp const& Other) = delete;

    bool validate() override;
};

static_assert(sizeof(DirectiveIdleOp) == 0x0C, "DirectiveIdleOp size");

// DirectiveGuideOp — Common.dll.c 0x7B060 (default ctor). Embeds a DirectiveGotoOp and a
// DirectiveFollowOp by value, each with its own vtable; validate() calls both embedded
// validate()s through their vtables.
class COMMON_API DirectiveGuideOp : public BaseOp
{
public:
    DirectiveGotoOp   GotoParams;      // +0x0C  size 0x70
    DirectiveFollowOp FollowParams;    // +0x7C  size 0x24
    // GuideBehavior::OnApplyDirective (LAB_062cfc70) copies each of these into its own
    // member of the same name. GotoParams.TetherObjectId is the escorted ship.
    uint8_t bStartFollowing;       // +0xA0  1     the escort starts out following (Content's SetGuide)
    float   SampleInterval;        // +0xA4  10.0  seconds between progress samples
    float   CourseAngleThreshold;  // +0xA8  0.3927  (pi/8) escort heading error for "on course"
    // +0xAC  3. Content's Guide parsers write value 14 / 12 of the [ObjList] line
    // (MissionObjList.cpp); GuideBehavior::OnApplyDirective FILDs it into GuideBehavior+0x110,
    // which nothing reads.
    int32_t Field_AC;
    float   ProgressHighThreshold; // +0xB0  10.0  distance closed per sample that counts as catching up
    float   ProgressLowThreshold;  // +0xB4  -10.0 below this the escort counts as falling behind
    float   GuideRange;            // +0xB8  400.0 OnEvaluateReadiness's range to the escort

    DirectiveGuideOp();
    DirectiveGuideOp(DirectiveGuideOp const& Other);
    DirectiveGuideOp& operator=(DirectiveGuideOp const& Other) = delete;

    bool validate() override;
};

static_assert(offsetof(DirectiveGuideOp, GotoParams) == 0x0C, "DirectiveGuideOp +0x0C");
static_assert(offsetof(DirectiveGuideOp, FollowParams) == 0x7C, "DirectiveGuideOp +0x7C");
static_assert(offsetof(DirectiveGuideOp, bStartFollowing) == 0xA0, "DirectiveGuideOp +0xA0");
static_assert(offsetof(DirectiveGuideOp, GuideRange) == 0xB8, "DirectiveGuideOp +0xB8");
static_assert(sizeof(DirectiveGuideOp) == 0xBC, "DirectiveGuideOp size");

// ============================================================================
// Parameter structs for IBehaviorManager methods
// ============================================================================
// These derive from BaseOp: their copy ctors (Common.dll.c 0x48DA0 / 0x48D10) set
// BaseOp's vftable and then their own. Default ctors 0x7B3C0 / 0x7B330, validate()
// 0x7B3F0 / 0x7B360.

struct COMMON_API SetFlagParams : public BaseOp
{
    int32_t  FlagId;               // +0x0C  2      (validate: != 2)
    uint8_t  bValue;               // +0x10  0     (+0x11..+0x13 padding)

    SetFlagParams();
    SetFlagParams(SetFlagParams const& Other);
    SetFlagParams& operator=(SetFlagParams const& Other) = delete;

    bool validate() override;
};

static_assert(offsetof(SetFlagParams, FlagId) == 0x0C, "SetFlagParams +0x0C");
static_assert(offsetof(SetFlagParams, bValue) == 0x10, "SetFlagParams +0x10");
static_assert(sizeof(SetFlagParams) == 0x14, "SetFlagParams size");

// SetPersonalityParams — Common.dll.c 0x7AD10 (default ctor) / 0x48930 (copy ctor, flat
// copy of the embedded Personality's 0xF6 dwords). Embeds a Personality by value.
// Field meanings from the one consumer, Server.dll pub::AI::SubmitState: +0x0C ->
// IBehaviorManager::set_state_graph(id, false); +0x14 / +0x10 -> set_directive_callback /
// set_content_callback unless -1; byte +0x18 gates set_personality(Value). Content fills
// the callbacks with its NPC objects' callback subobjects or 0.
struct COMMON_API SetPersonalityParams : public BaseOp
{
    int32_t            StateGraphId;             // +0x0C  -1 (validate: != -1)
    ContentCallback*   ContentCallbackObject;    // +0x10  (ContentCallback*)-1 = keep
    DirectiveCallback* DirectiveCallbackObject;  // +0x14  (DirectiveCallback*)-1 = keep
    uint8_t            bSetPersonality;          // +0x18  0  (+0x19..+0x1B padding)
    Personality Value;              // +0x1C  size 0x3D8

    SetPersonalityParams();
    SetPersonalityParams(SetPersonalityParams const& Other);
    SetPersonalityParams& operator=(SetPersonalityParams const& Other) = delete;

    bool validate() override;
};

static_assert(offsetof(SetPersonalityParams, StateGraphId) == 0x0C, "SetPersonalityParams +0x0C");
static_assert(offsetof(SetPersonalityParams, DirectiveCallbackObject) == 0x14, "SetPersonalityParams +0x14");
static_assert(offsetof(SetPersonalityParams, bSetPersonality) == 0x18, "SetPersonalityParams +0x18");
static_assert(offsetof(SetPersonalityParams, Value) == 0x1C, "SetPersonalityParams +0x1C");
static_assert(sizeof(SetPersonalityParams) == 0x3F4, "SetPersonalityParams size");

// Field names follow PathfindManager::UserZone (common_pathfind.h), which Server.dll
// pub::AI::SubmitState builds from these fields; Content's mission [ObjList]
// "StayInRange" parser fills them.
struct COMMON_API SetZoneBehaviorParams : public BaseOp
{
    // The values of InvertMode.
    enum EInvertMode
    {
        kInvertNormal = 0,
        kInvertInverted = 1,
        kInvertClearUserZone = 2,
    };
    // The values of Mode (also PathfindManager::UserZone::Mode).
    enum EZoneMode
    {
        kZoneSphere = 0,   // sphere at TargetPoint / Radius
        kZoneBox = 1,      // oriented box BoxMin..BoxMax
        kZoneObject = 2,   // sphere around the live position of the object TargetId names
    };
    int32_t Mode;                  // +0x0C  0 sphere (TargetPoint, Radius), 1 box (BoxMin..BoxMax),
                                   //        2 live object (TargetId, Radius).
                                   //        Not written by the retail default ctor.
    int32_t InvertMode;            // +0x10  2      0 normal, 1 inverted, 2 clear the user zone
                                   //        (validate skips its checks)
    Vector  TargetPoint;           // +0x14  0,0,0  sphere centre
    uint    TargetId;              // +0x20  0      object of mode 2
    Vector  BoxMin;                // +0x24  box corners of mode 1; not written by the
    Vector  BoxMax;                // +0x30  retail default ctor
    float   Radius;                // +0x3C  0.0    (validate: != 0.0)

    SetZoneBehaviorParams();
    SetZoneBehaviorParams(SetZoneBehaviorParams const& Other);
    SetZoneBehaviorParams& operator=(SetZoneBehaviorParams const& Other) = delete;

    bool validate() override;
};

static_assert(offsetof(SetZoneBehaviorParams, Mode) == 0x0C, "SetZoneBehaviorParams +0x0C");
static_assert(offsetof(SetZoneBehaviorParams, TargetPoint) == 0x14, "SetZoneBehaviorParams +0x14");
static_assert(offsetof(SetZoneBehaviorParams, TargetId) == 0x20, "SetZoneBehaviorParams +0x20");
static_assert(offsetof(SetZoneBehaviorParams, BoxMin) == 0x24, "SetZoneBehaviorParams +0x24");
static_assert(offsetof(SetZoneBehaviorParams, BoxMax) == 0x30, "SetZoneBehaviorParams +0x30");
static_assert(offsetof(SetZoneBehaviorParams, Radius) == 0x3C, "SetZoneBehaviorParams +0x3C");
static_assert(sizeof(SetZoneBehaviorParams) == 0x40, "SetZoneBehaviorParams size");

}} // namespace pub::AI
