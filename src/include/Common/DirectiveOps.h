// pub::AI::CBaseOp and the directive operations derived from it (goto, follow, face, strafe,
// trail, ram, tractor, formation, evade, dock, launch, delay, guide, ...), with the parameter
// structs CSetFlagParams, CSetPersonalityParams and CSetZoneBehaviorParams.
//
// Implemented in AI/DirectiveOps.cpp.
//
// Retail: Common.dll, class pub::AI::BaseOp and its subclasses.

#pragma once

#include "PubTypes.h"
#include "Personality.h"

namespace pub { namespace AI {

// ============================================================================
// CBaseOp — base class for directive operations
// ============================================================================

// Validate() is pure and there is no virtual destructor. The assignment is protected: only the
// assignments of the ops that are copied whole (goto, follow, dock) use it.
class COMMON_API CBaseOp  // retail: BaseOp
{
public:
    CBaseOp(OpType type);
    CBaseOp(CBaseOp const& other);

    virtual bool Validate() = 0;

    OpType  OperationType;               // operation type
    // Starts at 0. The directive's priority (DirectivePriority values): Server.dll
    // pub::AI::SubmitDirective copies it into word 1 of the IDirectiveInfo it hands to
    // IBehaviorManager::SetCurrentDirective -- the word SetDirectivePriority rewrites --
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
// The field comments give each field's default value (after its offset in the classes with
// layout asserts). Fields whose meaning is not known are named after their offset (FieldXX).
//
// "Tether" fields: an optional object the ship keeps company with. Its id is watched by the
// behaviour's proximity watcher (ProximityWatcher::Init), which caps the speed by the near /
// far ranges and reports zone changes through CContentCallback::TetherObjectEvent (Content's
// Cnd_TetherBroke). The cruise ratio is a float stored in an integer field (0 = derive it from
// the two ships' speeds).
//
// Each op has a default constructor, a copy constructor and the virtual Validate(). The
// CDirective* ops are classes, the three CSet*Params structs. The goto, follow and dock ops,
// which behaviours keep and copy whole, have a defaulted operator=; the others delete it.

class COMMON_API CDirectiveGotoOp : public CBaseOp  // retail: DirectiveGotoOp
{
public:
    // +0x0C: GOTO_KIND_OBJECT = fly to TargetID, GOTO_KIND_POINT = to Destination,
    // GOTO_KIND_SPLINE = along the spline (Content's GotoShip / GotoVec / GotoSpline);
    // CGotoBehavior::OnApplyDirective fails any other value.
    int32_t GotoKind;              // +0x0C  GOTO_KIND_NONE
    Vector  Destination;           // +0x10  0,0,0 (Validate counts a NaN component as set)
    int32_t TargetID;              // +0x1C  0     object to fly to (Validate: no Destination with it)
    // +0x20..+0x4C: the spline's four control points as float bits, in memory order P1, P2,
    // P0, P3 (CGotoBehavior builds the ICRSplineSegment from +0x38 / +0x20 / +0x2c / +0x44).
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
    float   ArrivalRange;          // +0x50  500.0  (Validate: must be >= 0)
    // +0x54: speed limit; above 1e-5 CGotoBehavior turns it into its m_MaxThrottle through
    // GetProjectedThrottle, otherwise full throttle.
    float   MaxSpeed;              // +0x54  -1.0
    // +0x58: set = no stop at the destination (the move and spline-move Ideas get the
    // "no slow-down" m_StopStyle); Content's patrols and guides set it, the player's HUD goto
    // clears it.
    uint8_t FlyThrough;           // +0x58  0
    // +0x59  1. CGotoBehavior::OnApplyDirective copies it into the behavior and on into its
    // CMoveIdea; nothing reads either copy.
    uint8_t Field59;
    uint8_t GotoCruise;           // +0x5A  0     "goto_cruise": force cruise on
    uint8_t GotoNoCruise;         // +0x5B  0     "goto_no_cruise": force cruise off (Validate: not both)
    uint32_t TetherObjectID;       // +0x5C  0
    float   TetherNearRange;       // +0x60  200.0
    float   TetherFarRange;        // +0x64  500.0  (Validate: must be >= TetherNearRange)
    float   TetherCruiseRatio;     // +0x68  0.0    the cruise speed ratio near the tether
    // +0x6C: set = the pathfinder's obstacle avoidance is switched off for this goto
    // (CBehavior::SetAvoidanceAllowed(DisableAvoidance == 0, both AvoidanceMask bits)).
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

class COMMON_API CDirectiveFollowOp : public CBaseOp  // retail: DirectiveFollowOp
{
public:
    Uint   TargetID;               // 0      object to follow (Validate: != 0)
    float  FollowDistance;
    // The offset from the leader CFollowBehavior hands to SetFollowOffset (Content's Follow /
    // Guide "offset" values, Server's m_FollowOffset).
    float  FollowOffsetX;
    float  FollowOffsetY;
    float  FollowOffsetZ;
    float  EngageRange;            // 400.0  CFollowBehavior's readiness range

    CDirectiveFollowOp();
    CDirectiveFollowOp(CDirectiveFollowOp const& other);
    CDirectiveFollowOp& operator=(CDirectiveFollowOp const& other) = default;

    bool Validate() override;  // retail: validate
};

// CFaceBehavior's directive handler reads Mode as a FaceKind: FACE_KIND_OBJECT watches
// TargetID, FACE_KIND_POINT faces FacePoint, FACE_KIND_ORIENTATION takes Orientation,
// FACE_KIND_AHEAD has no target; any other mode fails. Content's [ObjList] "Face" parser
// writes OBJECT -> FACE_KIND_OBJECT / POINT -> FACE_KIND_POINT.
class COMMON_API CDirectiveFaceOp : public CBaseOp  // retail: DirectiveFaceOp
{
public:
    int32_t  Mode;                 // 0  (Validate: != 0)
    Uint     TargetID;             // 0  FACE_KIND_OBJECT object (Validate: != 0 in that mode)
    Vector   FacePoint;            // 0,0,0  FACE_KIND_POINT point
    Matrix   Orientation;          // FACE_KIND_ORIENTATION; the original's default ctor leaves it unset
    uint8_t  KillEngine;          // 1  CFaceBehavior: SetEngineActive(KillEngine == 0) on engage

    CDirectiveFaceOp();
    CDirectiveFaceOp(CDirectiveFaceOp const& other);
    CDirectiveFaceOp& operator=(CDirectiveFaceOp const& other) = delete;

    bool Validate() override;  // retail: validate
};

class COMMON_API CDirectiveStrafeOp : public CBaseOp  // retail: DirectiveStrafeOp
{
public:
    Uint   TargetID;               // 0      object to strafe past (Validate: != 0)

    CDirectiveStrafeOp();
    CDirectiveStrafeOp(CDirectiveStrafeOp const& other);
    CDirectiveStrafeOp& operator=(CDirectiveStrafeOp const& other) = delete;

    bool Validate() override;  // retail: validate
};

class COMMON_API CDirectiveTrailOp : public CBaseOp  // retail: DirectiveTrailOp
{
public:
    Uint   TargetID;               // 0      object to trail (Validate: != 0)
    float  TrailDistance;
    // 0.0: written by the ctor and the client's HUD trail request (0); copied by the copy
    // ctor. CTrailBehavior::OnApplyDirective reads only TargetID and TrailDistance.
    float  Field14;
    float  Field18;

    CDirectiveTrailOp();
    CDirectiveTrailOp(CDirectiveTrailOp const& other);
    CDirectiveTrailOp& operator=(CDirectiveTrailOp const& other) = delete;

    bool Validate() override;  // retail: validate
};

class COMMON_API CDirectiveRamOp : public CBaseOp  // retail: DirectiveRamOp
{
public:
    Uint   TargetID;               // 0      object to ram

    CDirectiveRamOp();
    CDirectiveRamOp(CDirectiveRamOp const& other);
    CDirectiveRamOp& operator=(CDirectiveRamOp const& other) = delete;

    bool Validate() override;  // retail: validate
};

class COMMON_API CDirectiveTractorBeamOp : public CBaseOp  // retail: DirectiveTractorBeamOp
{
public:
    Uint    TargetID;              // 0      object to tractor (Validate: != 0)
    // 1. Content's CObjListTractorBeam::SetTarget writes its bool argument (PatrolGuides passes
    // false); CLootBehavior::OnApplyDirective copies it into a member nothing reads.
    uint8_t Field10;

    CDirectiveTractorBeamOp();
    CDirectiveTractorBeamOp(CDirectiveTractorBeamOp const& other);
    CDirectiveTractorBeamOp& operator=(CDirectiveTractorBeamOp const& other) = delete;

    bool Validate() override;  // retail: validate
};

class COMMON_API CDirectiveFormationOp : public CBaseOp  // retail: DirectiveFormationOp
{
public:
    // No fields beyond CBaseOp.

    CDirectiveFormationOp();
    CDirectiveFormationOp(CDirectiveFormationOp const& other);
    CDirectiveFormationOp& operator=(CDirectiveFormationOp const& other) = delete;

    bool Validate() override;  // retail: validate
};

class COMMON_API CDirectiveEvadeOp : public CBaseOp  // retail: DirectiveEvadeOp
{
public:
    Uint   ThreatID;               // 0      threat to evade

    CDirectiveEvadeOp();
    CDirectiveEvadeOp(CDirectiveEvadeOp const& other);
    CDirectiveEvadeOp& operator=(CDirectiveEvadeOp const& other) = delete;

    bool Validate() override;  // retail: validate
};

class COMMON_API CDirectiveDrasticEvadeOp : public CBaseOp  // retail: DirectiveDrasticEvadeOp
{
public:
    // CDrasticEvadeBehavior's DrasticEvadeMode (DrasticEvadeBehavior.h): DRASTIC_EVADE_NUDGE (0)
    // nudges sideways along Nudge.x / Nudge.y for Duration seconds, DRASTIC_EVADE_REVERSE (1)
    // runs full reverse throttle for Duration, other values end at once. Validate() always
    // returns true.
    Uint     Mode;
    // Copied whole into the behavior only in mode 0; its z is not used there. Never sent to a
    // client (SETDIRECTIVE carries no drastic-evade op); only the ctors write it.
    Vector   Nudge;
    float    Duration;
    // 0: written by the ctor and copied by the copy ctor; CDrasticEvadeBehavior reads none of
    // them.
    uint32_t Field20;
    uint32_t Field24;
    uint32_t Field28;
    uint32_t Field2C;

    CDirectiveDrasticEvadeOp();
    CDirectiveDrasticEvadeOp(CDirectiveDrasticEvadeOp const& other);
    CDirectiveDrasticEvadeOp& operator=(CDirectiveDrasticEvadeOp const& other) = delete;

    bool Validate() override;  // retail: validate
};

class COMMON_API CDirectiveDockOp : public CBaseOp  // retail: DirectiveDockOp
{
public:
    Uint     DockObjectID;         // +0x0C  0      object to dock with
    // +0x10: with a trade-lane ring as DockObjectID, the ring the ship continues to (Content's
    // Dock second value, "NONE" = 0); CDockBehavior keeps it as m_LaneNextRing.
    Uint     NextRingID;           // +0x10  0
    // +0x14: DockPortIndex is given (every writer sets both; Validate: not with index -1);
    // CDockBehavior otherwise picks its own port.
    uint8_t  HasDockPortIndex;    // +0x14  0     (+0x15..+0x17 padding)
    int32_t  DockPortIndex;        // +0x18  -1
    int32_t  TetherObjectID;       // +0x1C  0
    float    TetherNearRange;      // +0x20  200.0
    float    TetherFarRange;       // +0x24  500.0  (Validate: must be >= TetherNearRange)
    float    TetherCruiseRatio;    // +0x28  0.0    > 0: the cruise speed ratio near the tether

    CDirectiveDockOp();
    CDirectiveDockOp(CDirectiveDockOp const& other);
    CDirectiveDockOp& operator=(CDirectiveDockOp const& other) = default;

    bool Validate() override;  // retail: validate
};

static_assert(offsetof(CDirectiveDockOp, DockObjectID) == 0x0C, "CDirectiveDockOp +0x0C");
static_assert(offsetof(CDirectiveDockOp, DockPortIndex) == 0x18, "CDirectiveDockOp +0x18");
static_assert(offsetof(CDirectiveDockOp, TetherNearRange) == 0x20, "CDirectiveDockOp +0x20");
static_assert(sizeof(CDirectiveDockOp) == 0x2C, "CDirectiveDockOp size");

class COMMON_API CDirectiveLaunchOp : public CBaseOp  // retail: DirectiveLaunchOp
{
public:
    Uint    LaunchObjectID;        // 0      object to launch from (Validate: != 0)
    int32_t DockPortIndex;         // -1     (Validate: != -1); CLaunchBehavior's dock port index
    // A TerminalType (IObjInspect.h), TERM_NONE .. TERM_JUMP from Content's Launch keywords
    // NONE / BERTH / PAD / MOOR_SMALL / MOOR_MEDIUM / MOOR_LARGE / RING / JUMP_GATE
    // (Validate: != TERM_NONE).
    int32_t TerminalType;

    CDirectiveLaunchOp();
    CDirectiveLaunchOp(CDirectiveLaunchOp const& other);
    CDirectiveLaunchOp& operator=(CDirectiveLaunchOp const& other) = delete;

    bool Validate() override;  // retail: validate
};

// retail: DirectiveInstantTradelaneOp
class COMMON_API CDirectiveInstantTradelaneOp : public CBaseOp
{
public:
    Uint    TradeLaneID;           // 0      tradelane to use (Validate: != 0)
    // CInstantTradeLaneBehavior's exit ring (GoTradelane's second ring); 0 lets GetLaneStart
    // find it.
    int32_t ExitRingID;
    // Float bits, GoTradelane's speed (CInstantTradeLaneBehavior's lane speed).
    int32_t LaneSpeed;

    CDirectiveInstantTradelaneOp();
    CDirectiveInstantTradelaneOp(CDirectiveInstantTradelaneOp const& other);
    CDirectiveInstantTradelaneOp& operator=(CDirectiveInstantTradelaneOp const& other) = delete;

    bool Validate() override;  // retail: validate
};

class COMMON_API CDirectiveDelayOp : public CBaseOp  // retail: DirectiveDelayOp
{
public:
    float  DelaySeconds;           // 0.0    (Validate: != 0.0)

    CDirectiveDelayOp();
    CDirectiveDelayOp(CDirectiveDelayOp const& other);
    CDirectiveDelayOp& operator=(CDirectiveDelayOp const& other) = delete;

    bool Validate() override;  // retail: validate
};

class COMMON_API CDirectiveCancelOp : public CBaseOp  // retail: DirectiveCancelOp
{
public:
    // No fields beyond CBaseOp.

    CDirectiveCancelOp();
    CDirectiveCancelOp(CDirectiveCancelOp const& other);
    CDirectiveCancelOp& operator=(CDirectiveCancelOp const& other) = delete;

    bool Validate() override;  // retail: validate
};

class COMMON_API CDirectiveWaitForShip : public CBaseOp  // retail: DirectiveWaitForShip
{
public:
    Uint     ShipID;               // 0      ship to wait for
    // The original's default ctor leaves it unset (here it starts at zero); only the copy ctor
    // writes it, and nothing reads it.
    uint32_t Field10;

    CDirectiveWaitForShip();
    CDirectiveWaitForShip(CDirectiveWaitForShip const& other);
    CDirectiveWaitForShip& operator=(CDirectiveWaitForShip const& other) = delete;

    bool Validate() override;  // retail: validate
};

// retail: DirectiveWaitForPlayerManeuverOp
class COMMON_API CDirectiveWaitForPlayerManeuverOp : public CBaseOp
{
public:
    // Passed to BehaviorTypes::GetBehaviorID() in Validate(). The original's default ctor
    // leaves it unset; here it starts null.
    char const* BehaviorName;

    CDirectiveWaitForPlayerManeuverOp();
    CDirectiveWaitForPlayerManeuverOp(CDirectiveWaitForPlayerManeuverOp const& other);
    CDirectiveWaitForPlayerManeuverOp& operator=(CDirectiveWaitForPlayerManeuverOp const& other) = delete;

    bool Validate() override;  // retail: validate
};

class COMMON_API CDirectiveIdleOp : public CBaseOp  // retail: DirectiveIdleOp
{
public:
    // No fields beyond CBaseOp.

    CDirectiveIdleOp();
    CDirectiveIdleOp(CDirectiveIdleOp const& other);
    CDirectiveIdleOp& operator=(CDirectiveIdleOp const& other) = delete;

    bool Validate() override;  // retail: validate
};

// Embeds a CDirectiveGotoOp and a CDirectiveFollowOp by value; Validate() requires both
// embedded ops to pass.
class COMMON_API CDirectiveGuideOp : public CBaseOp  // retail: DirectiveGuideOp
{
public:
    CDirectiveGotoOp   GotoParams;
    CDirectiveFollowOp FollowParams;
    // CGuideBehavior::OnApplyDirective copies each of these into its own member of the same
    // name. GotoParams.TetherObjectID is the escorted ship.
    uint8_t StartFollowing;       // 1     the escort starts out following (Content's SetGuide)
    float   SampleInterval;        // 10.0  seconds between progress samples
    float   CourseAngleThreshold;  // pi/8  escort heading error for "on course"
    // 3. Content's Guide parsers write value 14 / 12 of the [ObjList] line
    // (MissionObjList.cpp); CGuideBehavior::OnApplyDirective stores it in a member nothing
    // reads.
    int32_t FieldAC;
    float   ProgressHighThreshold; // 10.0  distance closed per sample that counts as catching up
    float   ProgressLowThreshold;  // -10.0 below this the escort counts as falling behind
    float   GuideRange;            // 400.0 OnEvaluateReadiness's range to the escort

    CDirectiveGuideOp();
    CDirectiveGuideOp(CDirectiveGuideOp const& other);
    CDirectiveGuideOp& operator=(CDirectiveGuideOp const& other) = delete;

    bool Validate() override;  // retail: validate
};

// ============================================================================
// Parameter structs for IBehaviorManager methods
// ============================================================================
// These derive from CBaseOp.

struct COMMON_API CSetFlagParams : public CBaseOp  // retail: SetFlagParams
{
    int32_t  FlagID;               // 2      (Validate: != 2)
    uint8_t  Enabled;               // 0

    CSetFlagParams();
    CSetFlagParams(CSetFlagParams const& other);
    CSetFlagParams& operator=(CSetFlagParams const& other) = delete;

    bool Validate() override;  // retail: validate
};

// Embeds a Personality by value. The one consumer, Server.dll pub::AI::SubmitState, passes
// StateGraphID to IBehaviorManager::SetStateGraph(id, false), DirectiveCallbackObject /
// ContentCallbackObject to SetDirectiveCallback / SetContentCallback unless -1, and Value to
// SetPersonality when the SetPersonality byte is set. Content fills the callbacks with its NPC
// objects' callback subobjects or 0.
struct COMMON_API CSetPersonalityParams : public CBaseOp  // retail: SetPersonalityParams
{
    int32_t            StateGraphID;             // -1 (Validate: != -1)
    CContentCallback*   ContentCallbackObject;    // (CContentCallback*)-1 = keep
    CDirectiveCallback* DirectiveCallbackObject;  // (CDirectiveCallback*)-1 = keep
    uint8_t            SetPersonality;          // 0
    Personality Value;

    CSetPersonalityParams();
    CSetPersonalityParams(CSetPersonalityParams const& other);
    CSetPersonalityParams& operator=(CSetPersonalityParams const& other) = delete;

    bool Validate() override;  // retail: validate
};

// Field names follow PathfindManager::UserZone (PathfindManager.h), which Server.dll
// pub::AI::SubmitState builds from these fields; Content's mission [ObjList]
// "StayInRange" parser fills them.
struct COMMON_API CSetZoneBehaviorParams : public CBaseOp  // retail: SetZoneBehaviorParams
{
    // The values of ZoneInvertMode.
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
        ZONE_BOX = 1,      // oriented box BoxMin..BoxMax
        ZONE_OBJECT = 2,   // sphere around the live position of the object TargetID names
    };
    // A ZoneMode. The original's default ctor leaves it unset; here it starts at ZONE_SPHERE.
    int32_t Mode;
    // An InvertMode; starts at INVERT_CLEAR_USER_ZONE, for which Validate skips its checks.
    int32_t ZoneInvertMode;
    Vector  TargetPoint;           // 0,0,0  sphere centre
    Uint    TargetID;              // 0      object of ZONE_OBJECT
    // Box corners of ZONE_BOX. The original's default ctor leaves them unset; here they start
    // at zero.
    Vector  BoxMin;
    Vector  BoxMax;
    float   Radius;                // 0.0    (Validate: != 0.0)

    CSetZoneBehaviorParams();
    CSetZoneBehaviorParams(CSetZoneBehaviorParams const& other);
    CSetZoneBehaviorParams& operator=(CSetZoneBehaviorParams const& other) = delete;

    bool Validate() override;  // retail: validate
};

}} // namespace pub::AI

// CFaceBehavior::m_TargetKind, written by OnApplyDirective from CDirectiveFaceOp::Mode
// (Content's [ObjList] Face keywords give FACE_KIND_OBJECT and FACE_KIND_POINT) and switched on
// by Update.
enum FaceKind
{
    FACE_KIND_NONE = 0,          // the ctor value; Update only runs the shared tail
    FACE_KIND_OBJECT = 1,        // face the object m_TargetWatcher watches
    FACE_KIND_POINT = 2,         // face m_TargetPosition
    FACE_KIND_ORIENTATION = 3,   // face along orientation
    FACE_KIND_AHEAD = 4,         // keep facing the ship's own forward axis
};
