// pub::AI::BaseOp and the directive operations derived from it (goto, follow, face, strafe, trail,
// ram, tractor, formation, evade, dock, launch, delay, guide, ...), with the parameter structs
// SetFlagParams, SetPersonalityParams and SetZoneBehaviorParams.
//
// Implemented in AI/DirectiveOps.cpp.
//
// Retail: Common.dll, class pub::AI::BaseOp and its subclasses.

#pragma once

#include "PubTypes.h"
#include "Personality.h" // Personality (SetPersonalityParams)

namespace pub { namespace AI {

// ============================================================================
// BaseOp — base class for directive operations
// ============================================================================

// Retail exports only the OP_TYPE ctor (.text:062a8740), the copy ctor (.text:062a8760)
// and the vftable (.rdata:0639e0d0), whose single slot is _purecall: validate() is pure and
// there is no virtual destructor. The assignment is protected: only the assignments of the ops
// that are copied whole (goto, follow, dock) use it.
// Retail size 0xc.
class COMMON_API CBaseOp  // retail: BaseOp
{
public:
    CBaseOp(OpType type);
    CBaseOp(CBaseOp const& other);

    virtual bool Validate() = 0;   // vftable slot 0 (+0x00)

    OpType  OperationType;               // +0x04  operation type
    // +0x08  0. The directive's priority (DirectivePriority values): Server.dll
    // pub::AI::SubmitDirective copies it into word 1 of the IDirectiveInfo it hands to
    // IBehaviorManager::set_current_directive -- the word set_directive_priority rewrites --
    // and Content's [ObjList] directives default a 0 to the ship's own priority.
    // A raw dword because every producer stores plain numbers.
    uint32_t Priority;

protected:
    CBaseOp& operator=(CBaseOp const& other) = default;
};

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
// behaviour's 0x1c-byte proximity watcher (ProximityWatcher::Init, FUN_062c29f0), which caps the
// speed by the near / far ranges and reports zone changes through
// ContentCallback::tether_object_event (Content's Cnd_TetherBroke). The cruise ratio is a
// float stored in an integer field (0 = derive it from the two ships' speeds).
//
// Retail exports per op: default ctor, copy ctor, vftable and the virtual validate(). The
// Directive* ops are classes, the three Set*Params structs. The goto, follow and dock ops,
// which behaviours keep and copy whole, have a defaulted operator=; the others delete it.

class COMMON_API CDirectiveGotoOp : public CBaseOp  // retail: DirectiveGotoOp
{
public:
    // +0x0C: 0 = fly to TargetId, 1 = to Destination, 2 = along the spline (Content's
    // GotoShip / GotoVec / GotoSpline); GotoBehavior::OnApplyDirective fails any other value.
    int32_t GotoKind;              // +0x0C  3
    Vector  Destination;           // +0x10  0,0,0 (validate rejects NaN components)
    int32_t TargetID;              // +0x1C  0     object to fly to (validate: no Destination with it)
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
    // +0x54: speed limit; above 1e-5 GotoBehavior turns it into its m_MaxThrottle through
    // get_projected_throttle, otherwise full throttle.
    float   MaxSpeed;              // +0x54  -1.0
    // +0x58: set = no stop at the destination (the Move / SplineMove Ideas get StopStyle 2,
    // "no slow-down"); Content's patrols and guides set it, the player's HUD goto clears it.
    uint8_t FlyThrough;           // +0x58  0
    // +0x59  1. GotoBehavior::OnApplyDirective copies it to GotoBehavior+0x367 (.text:062fe86c)
    // and through FUN_062d5a10 to MoveIdea+0x58; no instruction in common.dll reads either copy.
    uint8_t Field59;
    uint8_t GotoCruise;           // +0x5A  0     "goto_cruise": force cruise on
    uint8_t GotoNoCruise;         // +0x5B  0     "goto_no_cruise": force cruise off (validate: not both)
    uint32_t TetherObjectID;       // +0x5C  0
    float   TetherNearRange;       // +0x60  200.0
    float   TetherFarRange;        // +0x64  500.0  (validate: must be >= tetherNearRange)
    uint32_t TetherCruiseRatio;    // +0x68  0     float bits
    // +0x6C: set = the pathfinder's obstacle avoidance is switched off for this goto
    // (Behavior::SetAvoidanceAllowed(disableAvoidance == 0, 3)).
    uint8_t DisableAvoidance;     // +0x6C  0

    CDirectiveGotoOp();
    CDirectiveGotoOp(CDirectiveGotoOp const& other);
    CDirectiveGotoOp& operator=(CDirectiveGotoOp const& other) = default;

    bool Validate() override;  // retail: validate
};

static_assert(offsetof(CDirectiveGotoOp, GotoKind) == 0x0C, "CDirectiveGotoOp +0x0C");
static_assert(offsetof(CDirectiveGotoOp, Destination) == 0x10, "CDirectiveGotoOp +0x10");
static_assert(offsetof(CDirectiveGotoOp, ArrivalRange) == 0x50, "CDirectiveGotoOp +0x50");
static_assert(offsetof(CDirectiveGotoOp, DisableAvoidance) == 0x6C, "CDirectiveGotoOp +0x6C");
static_assert(sizeof(CDirectiveGotoOp) == 0x70, "CDirectiveGotoOp size");

// Retail size 0x24.
class COMMON_API CDirectiveFollowOp : public CBaseOp  // retail: DirectiveFollowOp
{
public:
    Uint   TargetID;               // +0x0C  0      object to follow (validate: != 0)
    float  FollowDistance;         // +0x10  150.0
    // +0x14..+0x1C: the offset from the leader FollowBehavior hands to set_follow_offset
    // (Content's Follow / Guide "offset" values, Server's m_FollowOffset).
    float  FollowOffsetX;          // +0x14  0.0
    float  FollowOffsetY;          // +0x18  0.0
    float  FollowOffsetZ;          // +0x1C  0.0
    float  EngageRange;            // +0x20  400.0  FollowBehavior's readiness range

    CDirectiveFollowOp();
    CDirectiveFollowOp(CDirectiveFollowOp const& other);
    CDirectiveFollowOp& operator=(CDirectiveFollowOp const& other) = default;

    bool Validate() override;  // retail: validate
};

// Field meanings from FaceBehavior's directive handler (Common .text:062c8b30): Mode 1
// watches TargetId, 2 faces facePoint, 3 takes Orientation, 4 has no target; any other
// mode fails. The copy ctor (.text:062a8b70) copies facePoint as a Vector and Orientation
// as a Matrix (9 dwords). Content's [ObjList] "Face" parser writes OBJECT -> 1 / POINT -> 2.
// Retail size 0x48.
class COMMON_API CDirectiveFaceOp : public CBaseOp  // retail: DirectiveFaceOp
{
public:
    int32_t  Mode;                 // +0x0C  0  (validate: != 0)
    Uint     TargetID;             // +0x10  0  mode 1 object (validate: != 0)
    Vector   FacePoint;            // +0x14  0,0,0  mode 2 point
    Matrix   Orientation;          // +0x20  mode 3; not written by retail default ctor
    uint8_t  KillEngine;          // +0x44  1  FaceBehavior: SetEngineActive(killEngine == 0) on engage

    CDirectiveFaceOp();
    CDirectiveFaceOp(CDirectiveFaceOp const& other);
    CDirectiveFaceOp& operator=(CDirectiveFaceOp const& other) = delete;

    bool Validate() override;  // retail: validate
};

// Retail size 0x10.
class COMMON_API CDirectiveStrafeOp : public CBaseOp  // retail: DirectiveStrafeOp
{
public:
    Uint   TargetID;               // +0x0C  0      object to strafe past (validate: != 0)

    CDirectiveStrafeOp();
    CDirectiveStrafeOp(CDirectiveStrafeOp const& other);
    CDirectiveStrafeOp& operator=(CDirectiveStrafeOp const& other) = delete;

    bool Validate() override;  // retail: validate
};

// Retail size 0x1c.
class COMMON_API CDirectiveTrailOp : public CBaseOp  // retail: DirectiveTrailOp
{
public:
    Uint   TargetID;               // +0x0C  0      object to trail (validate: != 0)
    float  TrailDistance;          // +0x10  150.0
    // +0x14 / +0x18  0.0: written by the ctor and the client's HUD trail request (0); copied by
    // the copy ctor. TrailBehavior::OnApplyDirective reads only +0x0c / +0x10.
    float  Field14;
    float  Field18;

    CDirectiveTrailOp();
    CDirectiveTrailOp(CDirectiveTrailOp const& other);
    CDirectiveTrailOp& operator=(CDirectiveTrailOp const& other) = delete;

    bool Validate() override;  // retail: validate
};

// Retail size 0x10.
class COMMON_API CDirectiveRamOp : public CBaseOp  // retail: DirectiveRamOp
{
public:
    Uint   TargetID;               // +0x0C  0      object to ram

    CDirectiveRamOp();
    CDirectiveRamOp(CDirectiveRamOp const& other);
    CDirectiveRamOp& operator=(CDirectiveRamOp const& other) = delete;

    bool Validate() override;  // retail: validate
};

// Retail size 0x14.
class COMMON_API CDirectiveTractorBeamOp : public CBaseOp  // retail: DirectiveTractorBeamOp
{
public:
    Uint    TargetID;              // +0x0C  0      object to tractor (validate: != 0)
    // +0x10  1 (+0x11..+0x13 padding). Content's FObjListTractorBeam::SetTarget (FUN_06f28df0)
    // writes its bool argument (PatrolGuides passes false); LootBehavior::OnApplyDirective
    // copies it to LootBehavior+0x16c (.text:062cee35), which nothing reads.
    uint8_t Field10;

    CDirectiveTractorBeamOp();
    CDirectiveTractorBeamOp(CDirectiveTractorBeamOp const& other);
    CDirectiveTractorBeamOp& operator=(CDirectiveTractorBeamOp const& other) = delete;

    bool Validate() override;  // retail: validate
};

// Retail size 0xc.
class COMMON_API CDirectiveFormationOp : public CBaseOp  // retail: DirectiveFormationOp
{
public:
    // No fields beyond BaseOp.

    CDirectiveFormationOp();
    CDirectiveFormationOp(CDirectiveFormationOp const& other);
    CDirectiveFormationOp& operator=(CDirectiveFormationOp const& other) = delete;

    bool Validate() override;  // retail: validate
};

// Retail size 0x10.
class COMMON_API CDirectiveEvadeOp : public CBaseOp  // retail: DirectiveEvadeOp
{
public:
    Uint   ThreatID;               // +0x0C  0      threat to evade

    CDirectiveEvadeOp();
    CDirectiveEvadeOp(CDirectiveEvadeOp const& other);
    CDirectiveEvadeOp& operator=(CDirectiveEvadeOp const& other) = delete;

    bool Validate() override;  // retail: validate
};

// Retail size 0x30.
class COMMON_API CDirectiveDrasticEvadeOp : public CBaseOp  // retail: DirectiveDrasticEvadeOp
{
public:
    // +0x0C: DrasticEvadeBehavior's mode (LAB_062c87c0 / LAB_062c8800): 0 = nudge sideways
    // along nudge.x / nudge.y for Duration seconds, 1 = full reverse throttle for Duration,
    // other values end at once. validate() always returns true.
    Uint     Mode;                 // +0x0C  0
    // +0x10: copied whole into the behavior only in mode 0; its z is not used there. Never sent
    // to a client (SETDIRECTIVE carries no drastic-evade op); only the ctors write it.
    Vector   Nudge;              // +0x10  0, 0, 0
    float    Duration;             // +0x1C  1.0
    // +0x20..+0x2C  0: written by the ctor, copied by the copy ctor; DrasticEvadeBehavior
    // reads only +0x0c..+0x1c.
    uint32_t Field20;             // +0x20  0; ctor/copy ctor only, DrasticEvadeBehavior reads +0x0c..+0x1c
    uint32_t Field24;             // +0x24  0; ctor/copy ctor only, DrasticEvadeBehavior reads +0x0c..+0x1c
    uint32_t Field28;             // +0x28  0; ctor/copy ctor only, DrasticEvadeBehavior reads +0x0c..+0x1c
    uint32_t Field2C;             // +0x2C  0; ctor/copy ctor only, DrasticEvadeBehavior reads +0x0c..+0x1c

    CDirectiveDrasticEvadeOp();
    CDirectiveDrasticEvadeOp(CDirectiveDrasticEvadeOp const& other);
    CDirectiveDrasticEvadeOp& operator=(CDirectiveDrasticEvadeOp const& other) = delete;

    bool Validate() override;  // retail: validate
};

class COMMON_API CDirectiveDockOp : public CBaseOp  // retail: DirectiveDockOp
{
public:
    Uint     DockObjectID;         // +0x0C  0      object to dock with
    // +0x10: with a trade-lane ring as DockObjectId, the ring the ship continues to (Content's
    // Dock second value, "NONE" = 0); DockBehavior keeps it as LaneNextRing.
    int32_t  NextRingID;           // +0x10  0
    // +0x14: dockPortIndex is given (every writer sets both; validate: not with index -1);
    // DockBehavior otherwise picks its own port.
    uint8_t  HasDockPortIndex;    // +0x14  0     (+0x15..+0x17 padding)
    int32_t  DockPortIndex;        // +0x18  -1
    int32_t  TetherObjectID;       // +0x1C  0
    float    TetherNearRange;      // +0x20  200.0
    float    TetherFarRange;       // +0x24  500.0  (validate: must be >= tetherNearRange)
    int32_t  TetherCruiseRatio;    // +0x28  0     float bits

    CDirectiveDockOp();
    CDirectiveDockOp(CDirectiveDockOp const& other);
    CDirectiveDockOp& operator=(CDirectiveDockOp const& other) = default;

    bool Validate() override;  // retail: validate
};

static_assert(offsetof(CDirectiveDockOp, DockObjectID) == 0x0C, "CDirectiveDockOp +0x0C");
static_assert(offsetof(CDirectiveDockOp, DockPortIndex) == 0x18, "CDirectiveDockOp +0x18");
static_assert(offsetof(CDirectiveDockOp, TetherNearRange) == 0x20, "CDirectiveDockOp +0x20");
static_assert(sizeof(CDirectiveDockOp) == 0x2C, "CDirectiveDockOp size");

// Retail size 0x18.
class COMMON_API CDirectiveLaunchOp : public CBaseOp  // retail: DirectiveLaunchOp
{
public:
    Uint    LaunchObjectID;        // +0x0C  0      object to launch from (validate: != 0)
    int32_t DockPortIndex;         // +0x10  -1     (validate: != -1); LaunchBehavior's dockPortIndex
    // +0x14: Content's Launch terminal kind, NONE / BERTH / PAD / MOOR_SMALL / MOOR_MEDIUM /
    // MOOR_LARGE / RING / JUMP_GATE = 0..7 (validate: != 0).
    int32_t TerminalType;          // +0x14  0

    CDirectiveLaunchOp();
    CDirectiveLaunchOp(CDirectiveLaunchOp const& other);
    CDirectiveLaunchOp& operator=(CDirectiveLaunchOp const& other) = delete;

    bool Validate() override;  // retail: validate
};

// retail: DirectiveInstantTradelaneOp
// Retail size 0x18.
class COMMON_API CDirectiveInstantTradelaneOp : public CBaseOp
{
public:
    Uint    TradeLaneID;           // +0x0C  0      tradelane to use (validate: != 0)
    // +0x10: InstantTradeLaneBehavior's exit ring (go_tradelane's second ring); 0 lets
    // get_lane_start find it.
    int32_t ExitRingID;            // +0x10  0
    // +0x14: float bits, go_tradelane's Speed (InstantTradeLaneBehavior::laneSpeed).
    int32_t LaneSpeed;             // +0x14  0

    CDirectiveInstantTradelaneOp();
    CDirectiveInstantTradelaneOp(CDirectiveInstantTradelaneOp const& other);
    CDirectiveInstantTradelaneOp& operator=(CDirectiveInstantTradelaneOp const& other) = delete;

    bool Validate() override;  // retail: validate
};

// Retail size 0x10.
class COMMON_API CDirectiveDelayOp : public CBaseOp  // retail: DirectiveDelayOp
{
public:
    float  DelaySeconds;           // +0x0C  0.0    (validate: != 0.0)

    CDirectiveDelayOp();
    CDirectiveDelayOp(CDirectiveDelayOp const& other);
    CDirectiveDelayOp& operator=(CDirectiveDelayOp const& other) = delete;

    bool Validate() override;  // retail: validate
};

// Retail size 0xc.
class COMMON_API CDirectiveCancelOp : public CBaseOp  // retail: DirectiveCancelOp
{
public:
    // No fields beyond BaseOp.

    CDirectiveCancelOp();
    CDirectiveCancelOp(CDirectiveCancelOp const& other);
    CDirectiveCancelOp& operator=(CDirectiveCancelOp const& other) = delete;

    bool Validate() override;  // retail: validate
};

// Retail size 0x14.
class COMMON_API CDirectiveWaitForShip : public CBaseOp  // retail: DirectiveWaitForShip
{
public:
    Uint     ShipID;               // +0x0C  0      ship to wait for
    uint32_t Field10;             // +0x10  not written by the retail default ctor (062db250); copy ctor only; no
                                   // reader

    CDirectiveWaitForShip();
    CDirectiveWaitForShip(CDirectiveWaitForShip const& other);
    CDirectiveWaitForShip& operator=(CDirectiveWaitForShip const& other) = delete;

    bool Validate() override;  // retail: validate
};

// retail: DirectiveWaitForPlayerManeuverOp
// Retail size 0x10.
class COMMON_API CDirectiveWaitForPlayerManeuverOp : public CBaseOp
{
public:
    // Passed to BehaviorTypes::get_behavior_id() in validate().
    char const* BehaviorName;      // +0x0C  not written by retail default ctor

    CDirectiveWaitForPlayerManeuverOp();
    CDirectiveWaitForPlayerManeuverOp(CDirectiveWaitForPlayerManeuverOp const& other);
    CDirectiveWaitForPlayerManeuverOp& operator=(CDirectiveWaitForPlayerManeuverOp const& other) = delete;

    bool Validate() override;  // retail: validate
};

// Retail size 0xc.
class COMMON_API CDirectiveIdleOp : public CBaseOp  // retail: DirectiveIdleOp
{
public:
    // No fields beyond BaseOp.

    CDirectiveIdleOp();
    CDirectiveIdleOp(CDirectiveIdleOp const& other);
    CDirectiveIdleOp& operator=(CDirectiveIdleOp const& other) = delete;

    bool Validate() override;  // retail: validate
};

// DirectiveGuideOp — Common.dll.c 0x7B060 (default ctor). Embeds a DirectiveGotoOp and a
// DirectiveFollowOp by value, each with its own vtable; validate() calls both embedded
// validate()s through their vtables.
// Retail size 0xbc.
class COMMON_API CDirectiveGuideOp : public CBaseOp  // retail: DirectiveGuideOp
{
public:
    CDirectiveGotoOp   GotoParams;      // +0x0C  size 0x70
    CDirectiveFollowOp FollowParams;    // +0x7C  size 0x24
    // GuideBehavior::OnApplyDirective (LAB_062cfc70) copies each of these into its own
    // member of the same name. gotoParams.TetherObjectID is the escorted ship.
    uint8_t StartFollowing;       // +0xA0  1     the escort starts out following (Content's SetGuide)
    float   SampleInterval;        // +0xA4  10.0  seconds between progress samples
    float   CourseAngleThreshold;  // +0xA8  0.3927  (pi/8) escort heading error for "on course"
    // +0xAC  3. Content's Guide parsers write value 14 / 12 of the [ObjList] line
    // (MissionObjList.cpp); the original's GuideBehavior::OnApplyDirective stores it in an
    // unread member, and nothing in the port reads it.
    int32_t FieldAC;
    float   ProgressHighThreshold; // +0xB0  10.0  distance closed per sample that counts as catching up
    float   ProgressLowThreshold;  // +0xB4  -10.0 below this the escort counts as falling behind
    float   GuideRange;            // +0xB8  400.0 OnEvaluateReadiness's range to the escort

    CDirectiveGuideOp();
    CDirectiveGuideOp(CDirectiveGuideOp const& other);
    CDirectiveGuideOp& operator=(CDirectiveGuideOp const& other) = delete;

    bool Validate() override;  // retail: validate
};

// ============================================================================
// Parameter structs for IBehaviorManager methods
// ============================================================================
// These derive from BaseOp: their copy ctors (Common.dll.c 0x48DA0 / 0x48D10) set
// BaseOp's vftable and then their own. Default ctors 0x7B3C0 / 0x7B330, validate()
// 0x7B3F0 / 0x7B360.

// Retail size 0x14.
struct COMMON_API CSetFlagParams : public CBaseOp  // retail: SetFlagParams
{
    int32_t  FlagID;               // +0x0C  2      (validate: != 2)
    uint8_t  Enabled;               // +0x10  0     (+0x11..+0x13 padding)

    CSetFlagParams();
    CSetFlagParams(CSetFlagParams const& other);
    CSetFlagParams& operator=(CSetFlagParams const& other) = delete;

    bool Validate() override;  // retail: validate
};

// SetPersonalityParams — Common.dll.c 0x7AD10 (default ctor) / 0x48930 (copy ctor, flat
// copy of the embedded Personality's 0xF6 dwords). Embeds a Personality by value.
// Field meanings from the one consumer, Server.dll pub::AI::SubmitState: +0x0C ->
// IBehaviorManager::set_state_graph(id, false); +0x14 / +0x10 -> set_directive_callback /
// set_content_callback unless -1; byte +0x18 gates set_personality(Value). Content fills
// the callbacks with its NPC objects' callback subobjects or 0.
// Retail size 0x3f4.
struct COMMON_API CSetPersonalityParams : public CBaseOp  // retail: SetPersonalityParams
{
    int32_t            StateGraphID;             // +0x0C  -1 (validate: != -1)
    CContentCallback*   ContentCallbackObject;    // +0x10  (ContentCallback*)-1 = keep
    CDirectiveCallback* DirectiveCallbackObject;  // +0x14  (DirectiveCallback*)-1 = keep
    uint8_t            SetPersonality;          // +0x18  0  (+0x19..+0x1B padding)
    Personality Value;              // +0x1C  size 0x3D8

    CSetPersonalityParams();
    CSetPersonalityParams(CSetPersonalityParams const& other);
    CSetPersonalityParams& operator=(CSetPersonalityParams const& other) = delete;

    bool Validate() override;  // retail: validate
};

// Field names follow PathfindManager::UserZone (PathfindManager.h), which Server.dll
// pub::AI::SubmitState builds from these fields; Content's mission [ObjList]
// "StayInRange" parser fills them.
// Retail size 0x40.
struct COMMON_API CSetZoneBehaviorParams : public CBaseOp  // retail: SetZoneBehaviorParams
{
    // The values of invertMode.
    enum InvertMode
    {
        INVERT_NORMAL = 0,
        INVERT_INVERTED = 1,
        INVERT_CLEAR_USER_ZONE = 2,
    };
    // The values of Mode (also PathfindManager::UserZone::Mode).
    enum ZoneMode
    {
        ZONE_SPHERE = 0,   // sphere at TargetPoint / Radius
        ZONE_BOX = 1,      // oriented box boxMin..boxMax
        ZONE_OBJECT = 2,   // sphere around the live position of the object TargetId names
    };
    int32_t Mode;                  // +0x0C  0 sphere (TargetPoint, Radius), 1 box (boxMin..boxMax),
                                   //        2 live object (TargetId, Radius).
                                   //        Not written by the retail default ctor.
    int32_t ZoneInvertMode;            // +0x10  2      0 normal, 1 inverted, 2 clear the user zone
                                   //        (validate skips its checks)
    Vector  TargetPoint;           // +0x14  0,0,0  sphere centre
    Uint    TargetID;              // +0x20  0      object of mode 2
    Vector  BoxMin;                // +0x24  box corners of mode 1; not written by the
    Vector  BoxMax;                // +0x30  retail default ctor
    float   Radius;                // +0x3C  0.0    (validate: != 0.0)

    CSetZoneBehaviorParams();
    CSetZoneBehaviorParams(CSetZoneBehaviorParams const& other);
    CSetZoneBehaviorParams& operator=(CSetZoneBehaviorParams const& other) = delete;

    bool Validate() override;  // retail: validate
};

}} // namespace pub::AI

// FaceBehavior::m_TargetKind (+0x2c), written by OnApplyDirective from DirectiveFaceOp::Mode
// (Content's [ObjList] Face keywords give OBJECT 1 and POINT 2) and switched on by Update.
enum FaceKind
{
    FACE_KIND_NONE = 0,          // the ctor value; Update only runs the shared tail
    FACE_KIND_OBJECT = 1,        // face the object m_TargetWatcher watches
    FACE_KIND_POINT = 2,         // face m_TargetPosition
    FACE_KIND_ORIENTATION = 3,   // face along orientation
    FACE_KIND_AHEAD = 4,         // keep facing the ship's own forward axis
};
