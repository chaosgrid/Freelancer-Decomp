// CBaseOp and the CDirective*Op classes of the pub::AI interface: default and copy constructors
// and Validate(), and the CSetFlagParams, CSetPersonalityParams and CSetZoneBehaviorParams
// records.
//
// The declarations are in DirectiveOps.h.
//
// Retail: Common.dll, class pub::AI::BaseOp and its subclasses.

#include "Common/DirectiveOps.h"
#include "Common/IObjInspectImpl.h"
#include <windows.h>
#include <cstdio>
#include <cstring>

namespace pub { namespace AI {

// ============================================================================
// CBaseOp
// ============================================================================

// Retail: 0x062a8740
CBaseOp::CBaseOp(OpType type)
    : OperationType(type)
    , Priority(0)
{
}

// Retail: 0x062a8760
CBaseOp::CBaseOp(CBaseOp const&) = default;

// ============================================================================
// Directive operations
// ============================================================================

CDirectiveGotoOp::CDirectiveGotoOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_GOTO_OP)
    , GotoKind(GOTO_KIND_NONE)
    , Destination{0.0f, 0.0f, 0.0f}
    , TargetID(0)
    , SplineP1X(0), SplineP1Y(0), SplineP1Z(0), SplineP2X(0)
    , SplineP2Y(0), SplineP2Z(0), SplineP0X(0), SplineP0Y(0)
    , SplineP0Z(0), SplineP3X(0), SplineP3Y(0), SplineP3Z(0)
    , ArrivalRange(500.0f)
    , MaxSpeed(-1.0f)
    , FlyThrough(0), Field59(1), GotoCruise(0), GotoNoCruise(0)
    , TetherObjectID(0)
    , TetherNearRange(200.0f)
    , TetherFarRange(500.0f)
    , TetherCruiseRatio(0.0f)
    , DisableAvoidance(0)
{
}

CDirectiveGotoOp::CDirectiveGotoOp(CDirectiveGotoOp const&) = default;

// Retail: 0x062daea0
bool CDirectiveGotoOp::Validate()
{
    // The original's NaN-safe squared-magnitude checks reduce to plain "!= 0.0f" comparisons
    // (NaN compares unequal to everything, including itself).
    if (TargetID != 0 &&
        (Destination.x != 0.0f || Destination.y != 0.0f || Destination.z != 0.0f))
        return false;
    if (ArrivalRange < 0.0f)
        return false;
    if (GotoCruise != 0 && GotoNoCruise != 0)
        return false;
    if (TetherFarRange < TetherNearRange)
        return false;
    return true;
}

CDirectiveFollowOp::CDirectiveFollowOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_FOLLOW_OP)
    , TargetID(0)
    , FollowDistance(150.0f)
    , FollowOffsetX(0.0f)
    , FollowOffsetY(0.0f)
    , FollowOffsetZ(0.0f)
    , EngageRange(400.0f)
{
}

CDirectiveFollowOp::CDirectiveFollowOp(CDirectiveFollowOp const&) = default;

bool CDirectiveFollowOp::Validate()
{
    return TargetID != 0;
}

// Retail: 0x062dafb0
CDirectiveFaceOp::CDirectiveFaceOp()
    // The original leaves Orientation unset; here it starts at zero.
    : CBaseOp(OP_TYPE_DIRECTIVE_FACE_OP)
    , Mode(0)
    , TargetID(0)
    , FacePoint{0.0f, 0.0f, 0.0f}
    , Orientation(0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f)
    , KillEngine(1)
{
}

// Retail: 0x062a8b70
CDirectiveFaceOp::CDirectiveFaceOp(CDirectiveFaceOp const&) = default;

// Retail: 0x062dafe0
bool CDirectiveFaceOp::Validate()
{
    if (Mode == 0)
        return false;
    if (Mode == 1 && TargetID == 0)
        return false;
    return true;
}

CDirectiveStrafeOp::CDirectiveStrafeOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_STRAFE_OP)
    , TargetID(0)
{
}

CDirectiveStrafeOp::CDirectiveStrafeOp(CDirectiveStrafeOp const&) = default;

bool CDirectiveStrafeOp::Validate()
{
    return TargetID != 0;
}

CDirectiveTrailOp::CDirectiveTrailOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_TRAIL_OP)
    , TargetID(0)
    , TrailDistance(150.0f)
    , Field14(0.0f)
    , Field18(0.0f)
{
}

CDirectiveTrailOp::CDirectiveTrailOp(CDirectiveTrailOp const&) = default;

bool CDirectiveTrailOp::Validate()
{
    return TargetID != 0;
}

CDirectiveRamOp::CDirectiveRamOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_RAM_OP)
    , TargetID(0)
{
}

CDirectiveRamOp::CDirectiveRamOp(CDirectiveRamOp const&) = default;

bool CDirectiveRamOp::Validate()
{
    return TargetID != 0;
}

CDirectiveTractorBeamOp::CDirectiveTractorBeamOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_TRACTOR_BEAM_OP)
    , TargetID(0)
    , Field10(1){
}

CDirectiveTractorBeamOp::CDirectiveTractorBeamOp(CDirectiveTractorBeamOp const&) = default;

bool CDirectiveTractorBeamOp::Validate()
{
    return TargetID != 0;
}

CDirectiveFormationOp::CDirectiveFormationOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_FORMATION_OP)
{
}

CDirectiveFormationOp::CDirectiveFormationOp(CDirectiveFormationOp const&) = default;

// Retail: 0x0627a710
bool CDirectiveFormationOp::Validate()
{
    return true;
}

CDirectiveEvadeOp::CDirectiveEvadeOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_EVADE_OP)
    , ThreatID(0)
{
}

CDirectiveEvadeOp::CDirectiveEvadeOp(CDirectiveEvadeOp const&) = default;

// Retail: 0x062db1a0
bool CDirectiveEvadeOp::Validate()
{
    return ThreatID != 0;
}

CDirectiveDrasticEvadeOp::CDirectiveDrasticEvadeOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_DRASTIC_EVADE_OP)
    , Mode(0)
    , Nudge()
    , Duration(1.0f)
    , Field20(0)
    , Field24(0)
    , Field28(0)
    , Field2C(0)
{
}

CDirectiveDrasticEvadeOp::CDirectiveDrasticEvadeOp(CDirectiveDrasticEvadeOp const&) = default;

// Retail: 0x0627a710
bool CDirectiveDrasticEvadeOp::Validate()
{
    return true;
}

CDirectiveDockOp::CDirectiveDockOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_DOCK_OP)
    , DockObjectID(0)
    , NextRingID(0)
    , HasDockPortIndex(0)    , DockPortIndex(-1)
    , TetherObjectID(0)
    , TetherNearRange(200.0f)
    , TetherFarRange(500.0f)
    , TetherCruiseRatio(0.0f)
{
}

CDirectiveDockOp::CDirectiveDockOp(CDirectiveDockOp const&) = default;

// Retail: 0x062db100
bool CDirectiveDockOp::Validate()
{
    if (DockObjectID == 0)
        return false;
    if (HasDockPortIndex != 0 && DockPortIndex == -1)
        return false;
    if (TetherFarRange < TetherNearRange)
        return false;
    return true;
}

CDirectiveLaunchOp::CDirectiveLaunchOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_LAUNCH_OP)
    , LaunchObjectID(0)
    , DockPortIndex(-1)
    , TerminalType(TERM_NONE)
{
}

CDirectiveLaunchOp::CDirectiveLaunchOp(CDirectiveLaunchOp const&) = default;

// Retail: 0x062db160
bool CDirectiveLaunchOp::Validate()
{
    if (LaunchObjectID == 0)
        return false;
    if (DockPortIndex == -1)
        return false;
    return TerminalType != TERM_NONE;
}

CDirectiveInstantTradelaneOp::CDirectiveInstantTradelaneOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_INSTANT_TRADELANE_OP)
    , TradeLaneID(0)
    , ExitRingID(0)
    , LaneSpeed(0)
{
}

CDirectiveInstantTradelaneOp::CDirectiveInstantTradelaneOp(CDirectiveInstantTradelaneOp const&) = default;

bool CDirectiveInstantTradelaneOp::Validate()
{
    return TradeLaneID != 0;
}

CDirectiveDelayOp::CDirectiveDelayOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_DELAY_OP)
    , DelaySeconds(0.0f)
{
}

CDirectiveDelayOp::CDirectiveDelayOp(CDirectiveDelayOp const&) = default;

// Retail: 0x062db1d0
bool CDirectiveDelayOp::Validate()
{
    return DelaySeconds != 0.0f;
}

CDirectiveCancelOp::CDirectiveCancelOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_CANCEL_OP)
{
}

CDirectiveCancelOp::CDirectiveCancelOp(CDirectiveCancelOp const&) = default;

// Retail: 0x0627a710
bool CDirectiveCancelOp::Validate()
{
    return true;
}

// Retail: 0x062db250
CDirectiveWaitForShip::CDirectiveWaitForShip()
    : CBaseOp(OP_TYPE_DIRECTIVE_WAIT_FOR_SHIP)
    , ShipID(0)
    , Field10(0)
{
}

CDirectiveWaitForShip::CDirectiveWaitForShip(CDirectiveWaitForShip const&) = default;

// Retail: 0x062db270
bool CDirectiveWaitForShip::Validate()
{
    return ShipID != 0;
}

CDirectiveWaitForPlayerManeuverOp::CDirectiveWaitForPlayerManeuverOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_WAIT_FOR_PLAYER_MANEUVER_OP)
    , BehaviorName(nullptr)
{
}

CDirectiveWaitForPlayerManeuverOp::CDirectiveWaitForPlayerManeuverOp(CDirectiveWaitForPlayerManeuverOp const&) = default;

// Retail: 0x062db230
bool CDirectiveWaitForPlayerManeuverOp::Validate()
{
    int id = BehaviorTypes::GetBehaviorID(BehaviorName);
    return id < 0x15 && id != -1;
}

CDirectiveIdleOp::CDirectiveIdleOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_IDLE_OP)
{
}

CDirectiveIdleOp::CDirectiveIdleOp(CDirectiveIdleOp const&) = default;

// Retail: 0x0627a710
bool CDirectiveIdleOp::Validate()
{
    return true;
}

// Embeds a default-constructed CDirectiveGotoOp and a default-constructed CDirectiveFollowOp
// (the original writes the latter's fields inline rather than calling its constructor, with
// the same defaults).
// Retail: 0x062db2a0
CDirectiveGuideOp::CDirectiveGuideOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_GUIDE_OP)
    , GotoParams()
    , FollowParams()
    , StartFollowing(1)    , SampleInterval(10.0f)
    , CourseAngleThreshold(0.3926991f)
    , FieldAC(3)
    , ProgressHighThreshold(10.0f)
    , ProgressLowThreshold(-10.0f)
    , GuideRange(400.0f)
{
}

CDirectiveGuideOp::CDirectiveGuideOp(CDirectiveGuideOp const&) = default;

// Retail: 0x062db350
bool CDirectiveGuideOp::Validate()
{
    // The original calls both embedded Validate()s through their vtables; calling them
    // directly is equivalent.
    return GotoParams.Validate() && FollowParams.Validate();
}

// ============================================================================
// Parameter structs
// ============================================================================
// The parameter records derive from CBaseOp too.

// Retail: 0x062dadf0
CSetFlagParams::CSetFlagParams()
    : CBaseOp(OP_TYPE_SET_FLAG_PARAMS)
    , FlagID(2)
    , Enabled(0){
}

// Retail: 0x062a89e0
CSetFlagParams::CSetFlagParams(CSetFlagParams const&) = default;

// Retail: 0x062dae10
bool CSetFlagParams::Validate()
{
    return FlagID != 2;
}

// Retail: 0x062dad10
CSetPersonalityParams::CSetPersonalityParams()
    : CBaseOp(OP_TYPE_SET_PERSONALITY_PARAMS)
    , StateGraphID(-1)
    , ContentCallbackObject((CContentCallback*)-1)
    , DirectiveCallbackObject((CDirectiveCallback*)-1)
    , SetPersonality(0)
    , Value()
{
}

// Retail: 0x062a8930
CSetPersonalityParams::CSetPersonalityParams(CSetPersonalityParams const&) = default;

// Retail: 0x062dad50
bool CSetPersonalityParams::Validate()
{
    return StateGraphID != -1;
}

// Retail: 0x062dad60
CSetZoneBehaviorParams::CSetZoneBehaviorParams()
    // The original leaves Mode and the box unset; here they start at zero.
    : CBaseOp(OP_TYPE_SET_ZONE_BEHAVIOR_PARAMS)
    , Mode(0)
    , ZoneInvertMode(INVERT_CLEAR_USER_ZONE)
    , TargetPoint{0.0f, 0.0f, 0.0f}
    , TargetID(0)
    , BoxMin{0.0f, 0.0f, 0.0f}
    , BoxMax{0.0f, 0.0f, 0.0f}
    , Radius(0.0f)
{
}

// Retail: 0x062a8980
CSetZoneBehaviorParams::CSetZoneBehaviorParams(CSetZoneBehaviorParams const&) = default;

// Retail: 0x062dad90
bool CSetZoneBehaviorParams::Validate()
{
    // A NaN radius passes; a NaN target sum fails.
    if (ZoneInvertMode == INVERT_CLEAR_USER_ZONE)
        return true;

    if (Radius == 0.0f)
        return false;
    if (TargetID == 0)
    {
        return ((double)TargetPoint.x * TargetPoint.x + (double)TargetPoint.y * TargetPoint.y) +
               (double)TargetPoint.z * TargetPoint.z > 0.0;
    }
    return true;
}

// ============================================================================
// CContentCallback -- the ten virtuals are inline in PubAI.h.
// ============================================================================

// ============================================================================
// CDirectiveCallback
// ============================================================================

// An abstract interface; nothing to define here.

}} // namespace pub::AI
