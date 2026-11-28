// BaseOp and the Directive*Op classes of the pub::AI interface: default and copy constructors and
// validate(), and the SetFlagParams, SetPersonalityParams and SetZoneBehaviorParams records.
//
// The declarations are in common_directiveops.h.
//
// Retail: Common.dll, class pub::AI::BaseOp and its subclasses.

#include "common_directiveops.h"
#include "common_iface.h" // BehaviorTypes::get_behavior_id
#include <windows.h> // OutputDebugStringA
#include <cstdio>    // snprintf
#include <cstring>   // memcpy

namespace pub { namespace AI {

// ============================================================================
// BaseOp
// ============================================================================

BaseOp::BaseOp(OP_TYPE Type)
    : OpType(Type)
    , Priority(0)
{
}

BaseOp::BaseOp(BaseOp const& Other)
    : OpType(Other.OpType)
    , Priority(Other.Priority)
{
}

// ============================================================================
// Directive operations
// ============================================================================

DirectiveGotoOp::DirectiveGotoOp()
    : BaseOp(OpType_DirectiveGotoOp)
    , GotoKind(kGotoKindNone)
    , Destination{0.0f, 0.0f, 0.0f}
    , TargetId(0)
    , SplineP1X(0), SplineP1Y(0), SplineP1Z(0), SplineP2X(0)
    , SplineP2Y(0), SplineP2Z(0), SplineP0X(0), SplineP0Y(0)
    , SplineP0Z(0), SplineP3X(0), SplineP3Y(0), SplineP3Z(0)
    , ArrivalRange(500.0f)
    , MaxSpeed(-1.0f)
    , bFlyThrough(0), Field_59(1), bGotoCruise(0), bGotoNoCruise(0)
    , TetherObjectId(0)
    , TetherNearRange(200.0f)
    , TetherFarRange(500.0f)
    , TetherCruiseRatio(0)
    , bDisableAvoidance(0)
{
}

DirectiveGotoOp::DirectiveGotoOp(DirectiveGotoOp const& Other)
    : BaseOp(Other)
    , GotoKind(Other.GotoKind)
    , Destination(Other.Destination)
    , TargetId(Other.TargetId)
    , SplineP1X(Other.SplineP1X), SplineP1Y(Other.SplineP1Y), SplineP1Z(Other.SplineP1Z), SplineP2X(Other.SplineP2X)
    , SplineP2Y(Other.SplineP2Y), SplineP2Z(Other.SplineP2Z), SplineP0X(Other.SplineP0X), SplineP0Y(Other.SplineP0Y)
    , SplineP0Z(Other.SplineP0Z), SplineP3X(Other.SplineP3X), SplineP3Y(Other.SplineP3Y), SplineP3Z(Other.SplineP3Z)
    , ArrivalRange(Other.ArrivalRange)
    , MaxSpeed(Other.MaxSpeed)
    , bFlyThrough(Other.bFlyThrough), Field_59(Other.Field_59), bGotoCruise(Other.bGotoCruise), bGotoNoCruise(Other.bGotoNoCruise)
    , TetherObjectId(Other.TetherObjectId)
    , TetherNearRange(Other.TetherNearRange)
    , TetherFarRange(Other.TetherFarRange)
    , TetherCruiseRatio(Other.TetherCruiseRatio)
    , bDisableAvoidance(Other.bDisableAvoidance)
{
}

bool DirectiveGotoOp::validate()
{
    // Common.dll.c 0x7aea0 — the NaN-safe-squared-magnitude checks in retail
    // collapse to plain "!= 0.0f" comparisons under IEEE-754 (NaN compares
    // unequal to everything, including itself).
    if (TargetId != 0 &&
        (Destination.x != 0.0f || Destination.y != 0.0f || Destination.z != 0.0f))
        return false;
    if (ArrivalRange < 0.0f)
        return false;
    if (bGotoCruise != 0 && bGotoNoCruise != 0)
        return false;
    if (TetherFarRange < TetherNearRange)
        return false;
    return true;
}

DirectiveFollowOp::DirectiveFollowOp()
    : BaseOp(OpType_DirectiveFollowOp)
    , TargetId(0)
    , FollowDistance(150.0f)
    , FollowOffsetX(0.0f)
    , FollowOffsetY(0.0f)
    , FollowOffsetZ(0.0f)
    , EngageRange(400.0f)
{
}

DirectiveFollowOp::DirectiveFollowOp(DirectiveFollowOp const& Other)
    : BaseOp(Other)
    , TargetId(Other.TargetId)
    , FollowDistance(Other.FollowDistance)
    , FollowOffsetX(Other.FollowOffsetX)
    , FollowOffsetY(Other.FollowOffsetY)
    , FollowOffsetZ(Other.FollowOffsetZ)
    , EngageRange(Other.EngageRange)
{
}

bool DirectiveFollowOp::validate()
{
    return TargetId != 0;
}

DirectiveFaceOp::DirectiveFaceOp()
    // .text:062dafb0 stores Mode, TargetId, FacePoint (z, y, x) and bKillEngine = 1 only;
    // Orientation stays as it was. The port zeroes it (over-initialisation).
    : BaseOp(OpType_DirectiveFaceOp)
    , Mode(0)
    , TargetId(0)
    , FacePoint{0.0f, 0.0f, 0.0f}
    , Orientation(0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f)
    , bKillEngine(1)
{
}

DirectiveFaceOp::DirectiveFaceOp(DirectiveFaceOp const& Other)
    // .text:062a8b70: BaseOp words, Mode, TargetId, FacePoint (3 dwords), Orientation
    // (REP MOVSD 9), the byte at +0x44.
    : BaseOp(Other)
    , Mode(Other.Mode)
    , TargetId(Other.TargetId)
    , FacePoint(Other.FacePoint)
    , Orientation(Other.Orientation)
    , bKillEngine(Other.bKillEngine)
{
}

bool DirectiveFaceOp::validate()
{
    // Common.dll.c 0x7afe0
    if (Mode == 0)
        return false;
    if (Mode == 1 && TargetId == 0)
        return false;
    return true;
}

DirectiveStrafeOp::DirectiveStrafeOp()
    : BaseOp(OpType_DirectiveStrafeOp)
    , TargetId(0)
{
}

DirectiveStrafeOp::DirectiveStrafeOp(DirectiveStrafeOp const& Other)
    : BaseOp(Other)
    , TargetId(Other.TargetId)
{
}

bool DirectiveStrafeOp::validate()
{
    return TargetId != 0;
}

DirectiveTrailOp::DirectiveTrailOp()
    : BaseOp(OpType_DirectiveTrailOp)
    , TargetId(0)
    , TrailDistance(150.0f)
    , Field_14(0.0f)
    , Field_18(0.0f)
{
}

DirectiveTrailOp::DirectiveTrailOp(DirectiveTrailOp const& Other)
    : BaseOp(Other)
    , TargetId(Other.TargetId)
    , TrailDistance(Other.TrailDistance)
    , Field_14(Other.Field_14)
    , Field_18(Other.Field_18)
{
}

bool DirectiveTrailOp::validate()
{
    return TargetId != 0;
}

DirectiveRamOp::DirectiveRamOp()
    : BaseOp(OpType_DirectiveRamOp)
    , TargetId(0)
{
}

DirectiveRamOp::DirectiveRamOp(DirectiveRamOp const& Other)
    : BaseOp(Other)
    , TargetId(Other.TargetId)
{
}

bool DirectiveRamOp::validate()
{
    return TargetId != 0;
}

DirectiveTractorBeamOp::DirectiveTractorBeamOp()
    : BaseOp(OpType_DirectiveTractorBeamOp)
    , TargetId(0)
    , Field_10(1){
}

DirectiveTractorBeamOp::DirectiveTractorBeamOp(DirectiveTractorBeamOp const& Other)
    : BaseOp(Other)
    , TargetId(Other.TargetId)
    , Field_10(Other.Field_10){
}

bool DirectiveTractorBeamOp::validate()
{
    return TargetId != 0;
}

DirectiveFormationOp::DirectiveFormationOp()
    : BaseOp(OpType_DirectiveFormationOp)
{
}

DirectiveFormationOp::DirectiveFormationOp(DirectiveFormationOp const& Other)
    : BaseOp(Other)
{
}

bool DirectiveFormationOp::validate()
{
    return true; // Common.dll.c 0x1a710 (shared with Cancel/DrasticEvade/Idle)
}

DirectiveEvadeOp::DirectiveEvadeOp()
    : BaseOp(OpType_DirectiveEvadeOp)
    , ThreatId(0)
{
}

DirectiveEvadeOp::DirectiveEvadeOp(DirectiveEvadeOp const& Other)
    : BaseOp(Other)
    , ThreatId(Other.ThreatId)
{
}

bool DirectiveEvadeOp::validate()
{
    return ThreatId != 0;
}

DirectiveDrasticEvadeOp::DirectiveDrasticEvadeOp()
    : BaseOp(OpType_DirectiveDrasticEvadeOp)
    , Mode(0)
    , NudgeX(0)
    , NudgeY(0)
    , NudgeZ(0)
    , Duration(1.0f)
    , Field_20(0)
    , Field_24(0)
    , Field_28(0)
    , Field_2C(0)
{
}

DirectiveDrasticEvadeOp::DirectiveDrasticEvadeOp(DirectiveDrasticEvadeOp const& Other)
    : BaseOp(Other)
    , Mode(Other.Mode)
    , NudgeX(Other.NudgeX)
    , NudgeY(Other.NudgeY)
    , NudgeZ(Other.NudgeZ)
    , Duration(Other.Duration)
    , Field_20(Other.Field_20)
    , Field_24(Other.Field_24)
    , Field_28(Other.Field_28)
    , Field_2C(Other.Field_2C)
{
}

bool DirectiveDrasticEvadeOp::validate()
{
    return true; // Common.dll.c 0x1a710 (shared with Cancel/Formation/Idle)
}

DirectiveDockOp::DirectiveDockOp()
    : BaseOp(OpType_DirectiveDockOp)
    , DockObjectId(0)
    , NextRingId(0)
    , bHasDockPortIndex(0)    , DockPortIndex(-1)
    , TetherObjectId(0)
    , TetherNearRange(200.0f)
    , TetherFarRange(500.0f)
    , TetherCruiseRatio(0)
{
}

DirectiveDockOp::DirectiveDockOp(DirectiveDockOp const& Other)
    : BaseOp(Other)
    , DockObjectId(Other.DockObjectId)
    , NextRingId(Other.NextRingId)
    , bHasDockPortIndex(Other.bHasDockPortIndex)    , DockPortIndex(Other.DockPortIndex)
    , TetherObjectId(Other.TetherObjectId)
    , TetherNearRange(Other.TetherNearRange)
    , TetherFarRange(Other.TetherFarRange)
    , TetherCruiseRatio(Other.TetherCruiseRatio)
{
}

bool DirectiveDockOp::validate()
{
    // Common.dll.c 0x7b100
    if (DockObjectId == 0)
        return false;
    if (bHasDockPortIndex != 0 && DockPortIndex == -1)
        return false;
    if (TetherFarRange < TetherNearRange)
        return false;
    return true;
}

DirectiveLaunchOp::DirectiveLaunchOp()
    : BaseOp(OpType_DirectiveLaunchOp)
    , LaunchObjectId(0)
    , DockPortIndex(-1)
    , TerminalType(0)
{
}

DirectiveLaunchOp::DirectiveLaunchOp(DirectiveLaunchOp const& Other)
    : BaseOp(Other)
    , LaunchObjectId(Other.LaunchObjectId)
    , DockPortIndex(Other.DockPortIndex)
    , TerminalType(Other.TerminalType)
{
}

bool DirectiveLaunchOp::validate()
{
    // Common.dll.c 0x7b160
    if (LaunchObjectId == 0)
        return false;
    if (DockPortIndex == -1)
        return false;
    return TerminalType != 0;
}

DirectiveInstantTradelaneOp::DirectiveInstantTradelaneOp()
    : BaseOp(OpType_DirectiveInstantTradelaneOp)
    , TradeLaneId(0)
    , ExitRingId(0)
    , LaneSpeed(0)
{
}

DirectiveInstantTradelaneOp::DirectiveInstantTradelaneOp(DirectiveInstantTradelaneOp const& Other)
    : BaseOp(Other)
    , TradeLaneId(Other.TradeLaneId)
    , ExitRingId(Other.ExitRingId)
    , LaneSpeed(Other.LaneSpeed)
{
}

bool DirectiveInstantTradelaneOp::validate()
{
    return TradeLaneId != 0;
}

DirectiveDelayOp::DirectiveDelayOp()
    : BaseOp(OpType_DirectiveDelayOp)
    , DelaySeconds(0.0f)
{
}

DirectiveDelayOp::DirectiveDelayOp(DirectiveDelayOp const& Other)
    : BaseOp(Other)
    , DelaySeconds(Other.DelaySeconds)
{
}

bool DirectiveDelayOp::validate()
{
    return DelaySeconds != 0.0f;
}

DirectiveCancelOp::DirectiveCancelOp()
    : BaseOp(OpType_DirectiveCancelOp)
{
}

DirectiveCancelOp::DirectiveCancelOp(DirectiveCancelOp const& Other)
    : BaseOp(Other)
{
}

bool DirectiveCancelOp::validate()
{
    return true; // Common.dll.c 0x1a710 (shared with DrasticEvade/Formation/Idle)
}

DirectiveWaitForShip::DirectiveWaitForShip()
    : BaseOp(OpType_DirectiveWaitForShip)
    , ShipId(0)
    , Field_10(0)
{
}

DirectiveWaitForShip::DirectiveWaitForShip(DirectiveWaitForShip const& Other)
    : BaseOp(Other)
    , ShipId(Other.ShipId)
    , Field_10(Other.Field_10)
{
}

bool DirectiveWaitForShip::validate()
{
    return ShipId != 0;
}

DirectiveWaitForPlayerManeuverOp::DirectiveWaitForPlayerManeuverOp()
    : BaseOp(OpType_DirectiveWaitForPlayerManeuverOp)
    , BehaviorName(nullptr)
{
}

DirectiveWaitForPlayerManeuverOp::DirectiveWaitForPlayerManeuverOp(DirectiveWaitForPlayerManeuverOp const& Other)
    : BaseOp(Other)
    , BehaviorName(Other.BehaviorName)
{
}

bool DirectiveWaitForPlayerManeuverOp::validate()
{
    // Common.dll.c 0x7b230
    int id = BehaviorTypes::get_behavior_id(BehaviorName);
    return id < 0x15 && id != -1;
}

DirectiveIdleOp::DirectiveIdleOp()
    : BaseOp(OpType_DirectiveIdleOp)
{
}

DirectiveIdleOp::DirectiveIdleOp(DirectiveIdleOp const& Other)
    : BaseOp(Other)
{
}

bool DirectiveIdleOp::validate()
{
    return true; // Common.dll.c 0x1a710 (shared with Cancel/DrasticEvade/Formation)
}

// DirectiveGuideOp — Common.dll.c 0x7b2a0. Embeds a default-constructed
// DirectiveGotoOp at +0x0C and a default-constructed DirectiveFollowOp at
// +0x7C (retail writes the latter's fields inline rather than calling
// DirectiveFollowOp's ctor, but the values it writes are byte-for-byte
// DirectiveFollowOp's own defaults).
DirectiveGuideOp::DirectiveGuideOp()
    : BaseOp(OpType_DirectiveGuideOp)
    , GotoParams()
    , FollowParams()
    , bStartFollowing(1)    , SampleInterval(10.0f)
    , CourseAngleThreshold(0.3926991f)
    , Field_AC(3)
    , ProgressHighThreshold(10.0f)
    , ProgressLowThreshold(-10.0f)
    , GuideRange(400.0f)
{
}

DirectiveGuideOp::DirectiveGuideOp(DirectiveGuideOp const& Other)
    : BaseOp(Other)
    , GotoParams(Other.GotoParams)
    , FollowParams(Other.FollowParams)
    , bStartFollowing(Other.bStartFollowing)    , SampleInterval(Other.SampleInterval)
    , CourseAngleThreshold(Other.CourseAngleThreshold)
    , Field_AC(Other.Field_AC)
    , ProgressHighThreshold(Other.ProgressHighThreshold)
    , ProgressLowThreshold(Other.ProgressLowThreshold)
    , GuideRange(Other.GuideRange)
{
}

bool DirectiveGuideOp::validate()
{
    // Common.dll.c 0x7b350 — dispatches through both embedded objects' own
    // (real) vtables; calling their validate() directly is equivalent.
    return GotoParams.validate() && FollowParams.validate();
}

// ============================================================================
// Parameter structs
// ============================================================================
// SetFlagParams and SetZoneBehaviorParams derive from BaseOp too: their copy ctors
// (RVA 0x48DA0 / 0x48D10) patch BaseOp's vftable, then their own. See common_pubai.h.

SetFlagParams::SetFlagParams()
    : BaseOp(OpType_SetFlagParams)
    , FlagId(2)
    , bValue(0){
}

SetFlagParams::SetFlagParams(SetFlagParams const& Other)
    : BaseOp(Other)
    , FlagId(Other.FlagId)
    , bValue(Other.bValue){
}

bool SetFlagParams::validate()
{
    return FlagId != 2;
}

SetPersonalityParams::SetPersonalityParams()
    : BaseOp(OpType_SetPersonalityParams)
    , StateGraphId(-1)
    , ContentCallbackObject((ContentCallback*)-1)
    , DirectiveCallbackObject((DirectiveCallback*)-1)
    , bSetPersonality(0)
    , Value()
{
}

SetPersonalityParams::SetPersonalityParams(SetPersonalityParams const& Other)
    : BaseOp(Other)
    , StateGraphId(Other.StateGraphId)
    , ContentCallbackObject(Other.ContentCallbackObject)
    , DirectiveCallbackObject(Other.DirectiveCallbackObject)
    , bSetPersonality(Other.bSetPersonality)
    , Value(Other.Value)
{
}

bool SetPersonalityParams::validate()
{
    // RVA 0x7ad50
    return StateGraphId != -1;
}

SetZoneBehaviorParams::SetZoneBehaviorParams()
    // .text:062dad60 writes neither Mode nor the box; the port zeroes them (over-initialisation).
    : BaseOp(OpType_SetZoneBehaviorParams)
    , Mode(0)
    , InvertMode(kInvertClearUserZone)
    , TargetPoint{0.0f, 0.0f, 0.0f}
    , TargetId(0)
    , BoxMin{0.0f, 0.0f, 0.0f}
    , BoxMax{0.0f, 0.0f, 0.0f}
    , Radius(0.0f)
{
}

SetZoneBehaviorParams::SetZoneBehaviorParams(SetZoneBehaviorParams const& Other)
    : BaseOp(Other)
    , Mode(Other.Mode)
    , InvertMode(Other.InvertMode)
    , TargetPoint(Other.TargetPoint)
    , TargetId(Other.TargetId)
    , BoxMin(Other.BoxMin)
    , BoxMax(Other.BoxMax)
    , Radius(Other.Radius)
{
}

bool SetZoneBehaviorParams::validate()
{
    // .text:062dad90. A NaN radius passes; a NaN target sum fails.
    if (InvertMode != kInvertClearUserZone)
    {
        if (Radius == 0.0f)
            return false;
        if (TargetId == 0)
        {
            return ((double)TargetPoint.x * TargetPoint.x + (double)TargetPoint.y * TargetPoint.y) +
                   (double)TargetPoint.z * TargetPoint.z > 0.0;
        }
    }
    return true;
}

// ============================================================================
// ContentCallback -- the ten virtuals are header-inline (common_pubai.h), as in
// retail, which compiled and exported them in each module that saw the header.
// ============================================================================

// ============================================================================
// DirectiveCallback
// ============================================================================

// Pure in retail (no DirectiveCallback vftable exists); nothing to define here.

}} // namespace pub::AI
