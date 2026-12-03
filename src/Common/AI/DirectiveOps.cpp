// BaseOp and the Directive*Op classes of the pub::AI interface: default and copy constructors and
// validate(), and the SetFlagParams, SetPersonalityParams and SetZoneBehaviorParams records.
//
// The declarations are in common_directiveops.h.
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
    : m_OpType(type)
    , m_Priority(0)
{
}

CBaseOp::CBaseOp(CBaseOp const& other)
    : m_OpType(other.m_OpType)
    , m_Priority(other.m_Priority)
{
}

// ============================================================================
// Directive operations
// ============================================================================

CDirectiveGotoOp::CDirectiveGotoOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_GOTO_OP)
    , m_GotoKind(GOTO_KIND_NONE)
    , m_Destination{0.0f, 0.0f, 0.0f}
    , m_TargetID(0)
    , m_SplineP1X(0), m_SplineP1Y(0), m_SplineP1Z(0), m_SplineP2X(0)
    , m_SplineP2Y(0), m_SplineP2Z(0), m_SplineP0X(0), m_SplineP0Y(0)
    , m_SplineP0Z(0), m_SplineP3X(0), m_SplineP3Y(0), m_SplineP3Z(0)
    , m_ArrivalRange(500.0f)
    , m_MaxSpeed(-1.0f)
    , m_FlyThrough(0), m_Field59(1), m_GotoCruise(0), m_GotoNoCruise(0)
    , m_TetherObjectID(0)
    , m_TetherNearRange(200.0f)
    , m_TetherFarRange(500.0f)
    , m_TetherCruiseRatio(0)
    , m_DisableAvoidance(0)
{
}

CDirectiveGotoOp::CDirectiveGotoOp(CDirectiveGotoOp const& other)
    : CBaseOp(other)
    , m_GotoKind(other.m_GotoKind)
    , m_Destination(other.m_Destination)
    , m_TargetID(other.m_TargetID)
    , m_SplineP1X(other.m_SplineP1X), m_SplineP1Y(other.m_SplineP1Y), m_SplineP1Z(other.m_SplineP1Z), m_SplineP2X(other.m_SplineP2X)
    , m_SplineP2Y(other.m_SplineP2Y), m_SplineP2Z(other.m_SplineP2Z), m_SplineP0X(other.m_SplineP0X), m_SplineP0Y(other.m_SplineP0Y)
    , m_SplineP0Z(other.m_SplineP0Z), m_SplineP3X(other.m_SplineP3X), m_SplineP3Y(other.m_SplineP3Y), m_SplineP3Z(other.m_SplineP3Z)
    , m_ArrivalRange(other.m_ArrivalRange)
    , m_MaxSpeed(other.m_MaxSpeed)
    , m_FlyThrough(other.m_FlyThrough), m_Field59(other.m_Field59), m_GotoCruise(other.m_GotoCruise), m_GotoNoCruise(other.m_GotoNoCruise)
    , m_TetherObjectID(other.m_TetherObjectID)
    , m_TetherNearRange(other.m_TetherNearRange)
    , m_TetherFarRange(other.m_TetherFarRange)
    , m_TetherCruiseRatio(other.m_TetherCruiseRatio)
    , m_DisableAvoidance(other.m_DisableAvoidance)
{
}

bool CDirectiveGotoOp::Validate()
{
    // Common.dll.c 0x7aea0 — the NaN-safe-squared-magnitude checks in retail
    // collapse to plain "!= 0.0f" comparisons under IEEE-754 (NaN compares
    // unequal to everything, including itself).
    if (m_TargetID != 0 &&
        (m_Destination.x != 0.0f || m_Destination.y != 0.0f || m_Destination.z != 0.0f))
        return false;
    if (m_ArrivalRange < 0.0f)
        return false;
    if (m_GotoCruise != 0 && m_GotoNoCruise != 0)
        return false;
    if (m_TetherFarRange < m_TetherNearRange)
        return false;
    return true;
}

CDirectiveFollowOp::CDirectiveFollowOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_FOLLOW_OP)
    , m_TargetID(0)
    , m_FollowDistance(150.0f)
    , m_FollowOffsetX(0.0f)
    , m_FollowOffsetY(0.0f)
    , m_FollowOffsetZ(0.0f)
    , m_EngageRange(400.0f)
{
}

CDirectiveFollowOp::CDirectiveFollowOp(CDirectiveFollowOp const& other)
    : CBaseOp(other)
    , m_TargetID(other.m_TargetID)
    , m_FollowDistance(other.m_FollowDistance)
    , m_FollowOffsetX(other.m_FollowOffsetX)
    , m_FollowOffsetY(other.m_FollowOffsetY)
    , m_FollowOffsetZ(other.m_FollowOffsetZ)
    , m_EngageRange(other.m_EngageRange)
{
}

bool CDirectiveFollowOp::Validate()
{
    return m_TargetID != 0;
}

CDirectiveFaceOp::CDirectiveFaceOp()
    // .text:062dafb0 stores Mode, TargetId, m_FacePoint (z, y, x) and m_KillEngine = 1 only;
    // Orientation stays as it was. The port zeroes it (over-initialisation).
    : CBaseOp(OP_TYPE_DIRECTIVE_FACE_OP)
    , m_Mode(0)
    , m_TargetID(0)
    , m_FacePoint{0.0f, 0.0f, 0.0f}
    , m_Orientation(0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f)
    , m_KillEngine(1)
{
}

CDirectiveFaceOp::CDirectiveFaceOp(CDirectiveFaceOp const& other)
    // .text:062a8b70: BaseOp words, Mode, TargetId, m_FacePoint (3 dwords), Orientation
    // (REP MOVSD 9), the byte at +0x44.
    : CBaseOp(other)
    , m_Mode(other.m_Mode)
    , m_TargetID(other.m_TargetID)
    , m_FacePoint(other.m_FacePoint)
    , m_Orientation(other.m_Orientation)
    , m_KillEngine(other.m_KillEngine)
{
}

bool CDirectiveFaceOp::Validate()
{
    // Common.dll.c 0x7afe0
    if (m_Mode == 0)
        return false;
    if (m_Mode == 1 && m_TargetID == 0)
        return false;
    return true;
}

CDirectiveStrafeOp::CDirectiveStrafeOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_STRAFE_OP)
    , m_TargetID(0)
{
}

CDirectiveStrafeOp::CDirectiveStrafeOp(CDirectiveStrafeOp const& other)
    : CBaseOp(other)
    , m_TargetID(other.m_TargetID)
{
}

bool CDirectiveStrafeOp::Validate()
{
    return m_TargetID != 0;
}

CDirectiveTrailOp::CDirectiveTrailOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_TRAIL_OP)
    , m_TargetID(0)
    , m_TrailDistance(150.0f)
    , m_Field14(0.0f)
    , m_Field18(0.0f)
{
}

CDirectiveTrailOp::CDirectiveTrailOp(CDirectiveTrailOp const& other)
    : CBaseOp(other)
    , m_TargetID(other.m_TargetID)
    , m_TrailDistance(other.m_TrailDistance)
    , m_Field14(other.m_Field14)
    , m_Field18(other.m_Field18)
{
}

bool CDirectiveTrailOp::Validate()
{
    return m_TargetID != 0;
}

CDirectiveRamOp::CDirectiveRamOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_RAM_OP)
    , m_TargetID(0)
{
}

CDirectiveRamOp::CDirectiveRamOp(CDirectiveRamOp const& other)
    : CBaseOp(other)
    , m_TargetID(other.m_TargetID)
{
}

bool CDirectiveRamOp::Validate()
{
    return m_TargetID != 0;
}

CDirectiveTractorBeamOp::CDirectiveTractorBeamOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_TRACTOR_BEAM_OP)
    , m_TargetID(0)
    , m_Field10(1){
}

CDirectiveTractorBeamOp::CDirectiveTractorBeamOp(CDirectiveTractorBeamOp const& other)
    : CBaseOp(other)
    , m_TargetID(other.m_TargetID)
    , m_Field10(other.m_Field10){
}

bool CDirectiveTractorBeamOp::Validate()
{
    return m_TargetID != 0;
}

CDirectiveFormationOp::CDirectiveFormationOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_FORMATION_OP)
{
}

CDirectiveFormationOp::CDirectiveFormationOp(CDirectiveFormationOp const& other)
    : CBaseOp(other)
{
}

bool CDirectiveFormationOp::Validate()
{
    return true; // Common.dll.c 0x1a710 (shared with Cancel/DrasticEvade/Idle)
}

CDirectiveEvadeOp::CDirectiveEvadeOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_EVADE_OP)
    , m_ThreatID(0)
{
}

CDirectiveEvadeOp::CDirectiveEvadeOp(CDirectiveEvadeOp const& other)
    : CBaseOp(other)
    , m_ThreatID(other.m_ThreatID)
{
}

bool CDirectiveEvadeOp::Validate()
{
    return m_ThreatID != 0;
}

CDirectiveDrasticEvadeOp::CDirectiveDrasticEvadeOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_DRASTIC_EVADE_OP)
    , m_Mode(0)
    , m_Nudge()
    , m_Duration(1.0f)
    , m_Field20(0)
    , m_Field24(0)
    , m_Field28(0)
    , m_Field2C(0)
{
}

CDirectiveDrasticEvadeOp::CDirectiveDrasticEvadeOp(CDirectiveDrasticEvadeOp const& other)
    : CBaseOp(other)
    , m_Mode(other.m_Mode)
    , m_Nudge(other.m_Nudge)
    , m_Duration(other.m_Duration)
    , m_Field20(other.m_Field20)
    , m_Field24(other.m_Field24)
    , m_Field28(other.m_Field28)
    , m_Field2C(other.m_Field2C)
{
}

bool CDirectiveDrasticEvadeOp::Validate()
{
    return true; // Common.dll.c 0x1a710 (shared with Cancel/Formation/Idle)
}

CDirectiveDockOp::CDirectiveDockOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_DOCK_OP)
    , m_DockObjectID(0)
    , m_NextRingID(0)
    , m_HasDockPortIndex(0)    , m_DockPortIndex(-1)
    , m_TetherObjectID(0)
    , m_TetherNearRange(200.0f)
    , m_TetherFarRange(500.0f)
    , m_TetherCruiseRatio(0)
{
}

CDirectiveDockOp::CDirectiveDockOp(CDirectiveDockOp const& other)
    : CBaseOp(other)
    , m_DockObjectID(other.m_DockObjectID)
    , m_NextRingID(other.m_NextRingID)
    , m_HasDockPortIndex(other.m_HasDockPortIndex)    , m_DockPortIndex(other.m_DockPortIndex)
    , m_TetherObjectID(other.m_TetherObjectID)
    , m_TetherNearRange(other.m_TetherNearRange)
    , m_TetherFarRange(other.m_TetherFarRange)
    , m_TetherCruiseRatio(other.m_TetherCruiseRatio)
{
}

bool CDirectiveDockOp::Validate()
{
    // Common.dll.c 0x7b100
    if (m_DockObjectID == 0)
        return false;
    if (m_HasDockPortIndex != 0 && m_DockPortIndex == -1)
        return false;
    if (m_TetherFarRange < m_TetherNearRange)
        return false;
    return true;
}

CDirectiveLaunchOp::CDirectiveLaunchOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_LAUNCH_OP)
    , m_LaunchObjectID(0)
    , m_DockPortIndex(-1)
    , m_TerminalType(0)
{
}

CDirectiveLaunchOp::CDirectiveLaunchOp(CDirectiveLaunchOp const& other)
    : CBaseOp(other)
    , m_LaunchObjectID(other.m_LaunchObjectID)
    , m_DockPortIndex(other.m_DockPortIndex)
    , m_TerminalType(other.m_TerminalType)
{
}

bool CDirectiveLaunchOp::Validate()
{
    // Common.dll.c 0x7b160
    if (m_LaunchObjectID == 0)
        return false;
    if (m_DockPortIndex == -1)
        return false;
    return m_TerminalType != 0;
}

CDirectiveInstantTradelaneOp::CDirectiveInstantTradelaneOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_INSTANT_TRADELANE_OP)
    , m_TradeLaneID(0)
    , m_ExitRingID(0)
    , m_LaneSpeed(0)
{
}

CDirectiveInstantTradelaneOp::CDirectiveInstantTradelaneOp(CDirectiveInstantTradelaneOp const& other)
    : CBaseOp(other)
    , m_TradeLaneID(other.m_TradeLaneID)
    , m_ExitRingID(other.m_ExitRingID)
    , m_LaneSpeed(other.m_LaneSpeed)
{
}

bool CDirectiveInstantTradelaneOp::Validate()
{
    return m_TradeLaneID != 0;
}

CDirectiveDelayOp::CDirectiveDelayOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_DELAY_OP)
    , m_DelaySeconds(0.0f)
{
}

CDirectiveDelayOp::CDirectiveDelayOp(CDirectiveDelayOp const& other)
    : CBaseOp(other)
    , m_DelaySeconds(other.m_DelaySeconds)
{
}

bool CDirectiveDelayOp::Validate()
{
    return m_DelaySeconds != 0.0f;
}

CDirectiveCancelOp::CDirectiveCancelOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_CANCEL_OP)
{
}

CDirectiveCancelOp::CDirectiveCancelOp(CDirectiveCancelOp const& other)
    : CBaseOp(other)
{
}

bool CDirectiveCancelOp::Validate()
{
    return true; // Common.dll.c 0x1a710 (shared with DrasticEvade/Formation/Idle)
}

CDirectiveWaitForShip::CDirectiveWaitForShip()
    : CBaseOp(OP_TYPE_DIRECTIVE_WAIT_FOR_SHIP)
    , m_ShipID(0)
    , m_Field10(0)
{
}

CDirectiveWaitForShip::CDirectiveWaitForShip(CDirectiveWaitForShip const& other)
    : CBaseOp(other)
    , m_ShipID(other.m_ShipID)
    , m_Field10(other.m_Field10)
{
}

bool CDirectiveWaitForShip::Validate()
{
    return m_ShipID != 0;
}

CDirectiveWaitForPlayerManeuverOp::CDirectiveWaitForPlayerManeuverOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_WAIT_FOR_PLAYER_MANEUVER_OP)
    , m_BehaviorName(nullptr)
{
}

CDirectiveWaitForPlayerManeuverOp::CDirectiveWaitForPlayerManeuverOp(CDirectiveWaitForPlayerManeuverOp const& other)
    : CBaseOp(other)
    , m_BehaviorName(other.m_BehaviorName)
{
}

bool CDirectiveWaitForPlayerManeuverOp::Validate()
{
    // Common.dll.c 0x7b230
    int id = BehaviorTypes::GetBehaviorID(m_BehaviorName);
    return id < 0x15 && id != -1;
}

CDirectiveIdleOp::CDirectiveIdleOp()
    : CBaseOp(OP_TYPE_DIRECTIVE_IDLE_OP)
{
}

CDirectiveIdleOp::CDirectiveIdleOp(CDirectiveIdleOp const& other)
    : CBaseOp(other)
{
}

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
    , m_GotoParams()
    , m_FollowParams()
    , m_StartFollowing(1)    , m_SampleInterval(10.0f)
    , m_CourseAngleThreshold(0.3926991f)
    , m_FieldAC(3)
    , m_ProgressHighThreshold(10.0f)
    , m_ProgressLowThreshold(-10.0f)
    , m_GuideRange(400.0f)
{
}

CDirectiveGuideOp::CDirectiveGuideOp(CDirectiveGuideOp const& other)
    : CBaseOp(other)
    , m_GotoParams(other.m_GotoParams)
    , m_FollowParams(other.m_FollowParams)
    , m_StartFollowing(other.m_StartFollowing)    , m_SampleInterval(other.m_SampleInterval)
    , m_CourseAngleThreshold(other.m_CourseAngleThreshold)
    , m_FieldAC(other.m_FieldAC)
    , m_ProgressHighThreshold(other.m_ProgressHighThreshold)
    , m_ProgressLowThreshold(other.m_ProgressLowThreshold)
    , m_GuideRange(other.m_GuideRange)
{
}

bool CDirectiveGuideOp::Validate()
{
    // Common.dll.c 0x7b350 — dispatches through both embedded objects' own
    // (real) vtables; calling their validate() directly is equivalent.
    return m_GotoParams.Validate() && m_FollowParams.Validate();
}

// ============================================================================
// Parameter structs
// ============================================================================
// SetFlagParams and SetZoneBehaviorParams derive from BaseOp too: their copy ctors
// (RVA 0x48DA0 / 0x48D10) patch BaseOp's vftable, then their own. See common_pubai.h.

CSetFlagParams::CSetFlagParams()
    : CBaseOp(OP_TYPE_SET_FLAG_PARAMS)
    , m_FlagID(2)
    , m_Value(0){
}

CSetFlagParams::CSetFlagParams(CSetFlagParams const& other)
    : CBaseOp(other)
    , m_FlagID(other.m_FlagID)
    , m_Value(other.m_Value){
}

bool CSetFlagParams::Validate()
{
    return m_FlagID != 2;
}

CSetPersonalityParams::CSetPersonalityParams()
    : CBaseOp(OP_TYPE_SET_PERSONALITY_PARAMS)
    , m_StateGraphID(-1)
    , m_ContentCallbackObject((CContentCallback*)-1)
    , m_DirectiveCallbackObject((CDirectiveCallback*)-1)
    , m_SetPersonality(0)
    , m_Value()
{
}

CSetPersonalityParams::CSetPersonalityParams(CSetPersonalityParams const& other)
    : CBaseOp(other)
    , m_StateGraphID(other.m_StateGraphID)
    , m_ContentCallbackObject(other.m_ContentCallbackObject)
    , m_DirectiveCallbackObject(other.m_DirectiveCallbackObject)
    , m_SetPersonality(other.m_SetPersonality)
    , m_Value(other.m_Value)
{
}

bool CSetPersonalityParams::Validate()
{
    // RVA 0x7ad50
    return m_StateGraphID != -1;
}

CSetZoneBehaviorParams::CSetZoneBehaviorParams()
    // .text:062dad60 writes neither Mode nor the box; the port zeroes them (over-initialisation).
    : CBaseOp(OP_TYPE_SET_ZONE_BEHAVIOR_PARAMS)
    , m_Mode(0)
    , m_InvertMode(INVERT_CLEAR_USER_ZONE)
    , m_TargetPoint{0.0f, 0.0f, 0.0f}
    , m_TargetID(0)
    , m_BoxMin{0.0f, 0.0f, 0.0f}
    , m_BoxMax{0.0f, 0.0f, 0.0f}
    , m_Radius(0.0f)
{
}

CSetZoneBehaviorParams::CSetZoneBehaviorParams(CSetZoneBehaviorParams const& other)
    : CBaseOp(other)
    , m_Mode(other.m_Mode)
    , m_InvertMode(other.m_InvertMode)
    , m_TargetPoint(other.m_TargetPoint)
    , m_TargetID(other.m_TargetID)
    , m_BoxMin(other.m_BoxMin)
    , m_BoxMax(other.m_BoxMax)
    , m_Radius(other.m_Radius)
{
}

bool CSetZoneBehaviorParams::Validate()
{
    // .text:062dad90. A NaN radius passes; a NaN target sum fails.
    if (m_InvertMode == INVERT_CLEAR_USER_ZONE)
        return true;

    if (m_Radius == 0.0f)
        return false;
    if (m_TargetID == 0)
    {
        return ((double)m_TargetPoint.x * m_TargetPoint.x + (double)m_TargetPoint.y * m_TargetPoint.y) +
               (double)m_TargetPoint.z * m_TargetPoint.z > 0.0;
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
