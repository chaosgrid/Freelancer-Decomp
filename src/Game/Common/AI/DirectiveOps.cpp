// BaseOp and the Directive*Op classes of the pub::AI interface: default and copy constructors and
// validate(), and the SetFlagParams, SetPersonalityParams and SetZoneBehaviorParams records.
//
// The declarations are in DirectiveOps.h.
//
// Retail: Common.dll, class pub::AI::BaseOp and its subclasses.

#include "Common/DirectiveOps.h"
#include "Common/IObjInspectImpl.h" // BehaviorTypes::get_behavior_id
#include <windows.h> // OutputDebugStringA
#include <cstdio>    // snprintf
#include <cstring>   // memcpy

namespace pub { namespace AI {

// ============================================================================
// BaseOp
// ============================================================================

CBaseOp::CBaseOp(OpType type)
    : OperationType(type)
    , Priority(0)
{
}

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
    , TetherCruiseRatio(0)
    , DisableAvoidance(0)
{
}

CDirectiveGotoOp::CDirectiveGotoOp(CDirectiveGotoOp const&) = default;

bool CDirectiveGotoOp::Validate()
{
    // Common.dll.c 0x7aea0 — the NaN-safe-squared-magnitude checks in retail
    // collapse to plain "!= 0.0f" comparisons under IEEE-754 (NaN compares
    // unequal to everything, including itself).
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

CDirectiveFaceOp::CDirectiveFaceOp()
    // .text:062dafb0 stores Mode, TargetId, facePoint (z, y, x) and m_KillEngine = 1 only;
    // Orientation stays as it was. The port zeroes it (over-initialisation).
    : CBaseOp(OP_TYPE_DIRECTIVE_FACE_OP)
    , Mode(0)
    , TargetID(0)
    , FacePoint{0.0f, 0.0f, 0.0f}
    , Orientation(0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f)
    , KillEngine(1)
{
}

// .text:062a8b70: BaseOp words, Mode, TargetId, facePoint (3 dwords), Orientation
// (REP MOVSD 9), the byte at +0x44.
CDirectiveFaceOp::CDirectiveFaceOp(CDirectiveFaceOp const&) = default;

bool CDirectiveFaceOp::Validate()
{
    // Common.dll.c 0x7afe0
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

bool CDirectiveFormationOp::Validate()
{
    return true; // Common.dll.c 0x1a710 (shared with Cancel/DrasticEvade/Idle)
}

CDirectiveEvadeOp::CDirectiveEvadeOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_EVADE_OP)
    , ThreatID(0)
{
}

CDirectiveEvadeOp::CDirectiveEvadeOp(CDirectiveEvadeOp const&) = default;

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

bool CDirectiveDrasticEvadeOp::Validate()
{
    return true; // Common.dll.c 0x1a710 (shared with Cancel/Formation/Idle)
}

CDirectiveDockOp::CDirectiveDockOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_DOCK_OP)
    , DockObjectID(0)
    , NextRingID(0)
    , HasDockPortIndex(0)    , DockPortIndex(-1)
    , TetherObjectID(0)
    , TetherNearRange(200.0f)
    , TetherFarRange(500.0f)
    , TetherCruiseRatio(0)
{
}

CDirectiveDockOp::CDirectiveDockOp(CDirectiveDockOp const&) = default;

bool CDirectiveDockOp::Validate()
{
    // Common.dll.c 0x7b100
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
    , TerminalType(0)
{
}

CDirectiveLaunchOp::CDirectiveLaunchOp(CDirectiveLaunchOp const&) = default;

bool CDirectiveLaunchOp::Validate()
{
    // Common.dll.c 0x7b160
    if (LaunchObjectID == 0)
        return false;
    if (DockPortIndex == -1)
        return false;
    return TerminalType != 0;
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

bool CDirectiveDelayOp::Validate()
{
    return DelaySeconds != 0.0f;
}

CDirectiveCancelOp::CDirectiveCancelOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_CANCEL_OP)
{
}

CDirectiveCancelOp::CDirectiveCancelOp(CDirectiveCancelOp const&) = default;

bool CDirectiveCancelOp::Validate()
{
    return true; // Common.dll.c 0x1a710 (shared with DrasticEvade/Formation/Idle)
}

CDirectiveWaitForShip::CDirectiveWaitForShip()
    : CBaseOp(OP_TYPE_DIRECTIVE_WAIT_FOR_SHIP)
    , ShipID(0)
    , Field10(0)
{
}

CDirectiveWaitForShip::CDirectiveWaitForShip(CDirectiveWaitForShip const&) = default;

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

bool CDirectiveWaitForPlayerManeuverOp::Validate()
{
    // Common.dll.c 0x7b230
    int id = BehaviorTypes::GetBehaviorID(BehaviorName);
    return id < 0x15 && id != -1;
}

CDirectiveIdleOp::CDirectiveIdleOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_IDLE_OP)
{
}

CDirectiveIdleOp::CDirectiveIdleOp(CDirectiveIdleOp const&) = default;

bool CDirectiveIdleOp::Validate()
{
    return true; // Common.dll.c 0x1a710 (shared with Cancel/DrasticEvade/Formation)
}

// DirectiveGuideOp — Common.dll.c 0x7b2a0. Embeds a default-constructed
// DirectiveGotoOp at +0x0C and a default-constructed DirectiveFollowOp at
// +0x7C (retail writes the latter's fields inline rather than calling
// DirectiveFollowOp's ctor, but the values it writes are byte-for-byte
// DirectiveFollowOp's own defaults).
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

bool CDirectiveGuideOp::Validate()
{
    // Common.dll.c 0x7b350 — dispatches through both embedded objects' own
    // (real) vtables; calling their validate() directly is equivalent.
    return GotoParams.Validate() && FollowParams.Validate();
}

// ============================================================================
// Parameter structs
// ============================================================================
// SetFlagParams and SetZoneBehaviorParams derive from BaseOp too: their copy ctors
// (RVA 0x48DA0 / 0x48D10) patch BaseOp's vftable, then their own. See PubAI.h.

CSetFlagParams::CSetFlagParams()
    : CBaseOp(OP_TYPE_SET_FLAG_PARAMS)
    , FlagID(2)
    , Enabled(0){
}

CSetFlagParams::CSetFlagParams(CSetFlagParams const&) = default;

bool CSetFlagParams::Validate()
{
    return FlagID != 2;
}

CSetPersonalityParams::CSetPersonalityParams()
    : CBaseOp(OP_TYPE_SET_PERSONALITY_PARAMS)
    , StateGraphID(-1)
    , ContentCallbackObject((CContentCallback*)-1)
    , DirectiveCallbackObject((CDirectiveCallback*)-1)
    , SetPersonality(0)
    , Value()
{
}

CSetPersonalityParams::CSetPersonalityParams(CSetPersonalityParams const&) = default;

bool CSetPersonalityParams::Validate()
{
    // RVA 0x7ad50
    return StateGraphID != -1;
}

CSetZoneBehaviorParams::CSetZoneBehaviorParams()
    // .text:062dad60 writes neither Mode nor the box; the port zeroes them (over-initialisation).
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

CSetZoneBehaviorParams::CSetZoneBehaviorParams(CSetZoneBehaviorParams const&) = default;

bool CSetZoneBehaviorParams::Validate()
{
    // .text:062dad90. A NaN radius passes; a NaN target sum fails.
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
// ContentCallback -- the ten virtuals are header-inline (PubAI.h), as in
// retail, which compiled and exported them in each module that saw the header.
// ============================================================================

// ============================================================================
// DirectiveCallback
// ============================================================================

// Pure in retail (no DirectiveCallback vftable exists); nothing to define here.

}} // namespace pub::AI
