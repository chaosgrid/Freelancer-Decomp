// The base types of the pub::AI contract layer: the global enums (FORMATION_RTYPE, EGotoKind,
// EFormationExitMode), the pub::AI op, result, scan and priority enums, and GSplinePath.
//
// Used by common_personality.h, common_directiveops.h and common_pubai.h.
//
// Retail: Common.dll, namespace pub::AI.

#pragma once

#include "common_exports.h"

// pub::AI namespace types and interfaces: the contract layer used across DLL boundaries
// (Content/Server/RPC).

#include "common_ini.h" // Vector
#include "common_csys.h" // Matrix (DirectiveFaceOp)
#include <cstddef>
#include <cstdint>

typedef unsigned int uint;

// FORMATION_RTYPE is a global enum in retail (mangled without scope, e.g.
// ?add_formation_follower@CShip@@QAE?AW4FORMATION_RTYPE@@PAUIObjRW@@@Z). Enumerator names
// are the port's; the values are those CShip::add/remove_formation_follower return.
enum FORMATION_RTYPE
{
    FORMATION_RTYPE_OK = 0,
    FORMATION_RTYPE_SELF = -1,
    FORMATION_RTYPE_NOT_LEADER = -2,
    FORMATION_RTYPE_NOT_FOUND = -3
};

// DirectiveGotoOp::GotoKind (+0x0C), mirrored into GotoBehavior::GotoKind (+0x2f4):
// GotoBehavior::OnApplyDirective (LAB_062fe670) switches on it; Content's [ObjList] Goto
// directives write object / point / spline. The ctor leaves 3, which no directive carries.
enum EGotoKind
{
    kGotoKindObject = 0,   // watch the object DirectiveGotoOp::TargetId names
    kGotoKindPoint = 1,    // fly to DirectiveGotoOp::Destination
    kGotoKindSpline = 2,   // follow the spline of DirectiveGotoOp::SplineP0..P3
    kGotoKindNone = 3,     // the ctor value; OnApplyDirective rejects it
};

// pub::AI::Personality::FormationUseStruct::FormationExitMode (+0x44), the [FormationBlock]
// formation_exit_mode keyword Content's pilot-personality loader maps (default 5);
// BaseFollowerBehavior::UpdateTickPayload switches on it.
enum EFormationExitMode
{
    kFormationExitBreakAwayFromCenter = 0,             // BREAK_AWAY_FROM_CENTER
    kFormationExitBreakAwayFromCenterAfterburner = 1,  // BREAK_AWAY_FROM_CENTER_AFTERBURNER
    kFormationExitBrakeReverse = 2,                    // BRAKE_REVERSE
    kFormationExitOutrun = 3,                          // OUTRUN
    kFormationExitNothing = 5,                         // NOTHING
};

namespace pub { namespace AI {

// ============================================================================
// Enums
// ============================================================================

// OP_TYPE: the literal each BaseOp-derived default ctor stores at +4 (e.g.
// DirectiveGotoOp::DirectiveGotoOp @ 0x7AE20 sets 3); 0-21, no gaps.
enum OP_TYPE
{
    OpType_SetPersonalityParams          = 0,
    OpType_SetZoneBehaviorParams         = 1,
    OpType_SetFlagParams                 = 2,
    OpType_DirectiveGotoOp                = 3,
    OpType_DirectiveFollowOp              = 4,
    OpType_DirectiveTrailOp               = 5,
    OpType_DirectiveStrafeOp              = 6,
    OpType_DirectiveFaceOp                = 7,
    OpType_DirectiveRamOp                 = 8,
    OpType_DirectiveTractorBeamOp         = 9,
    OpType_DirectiveEvadeOp               = 10,
    OpType_DirectiveDrasticEvadeOp        = 11,
    OpType_DirectiveDelayOp               = 12,
    OpType_DirectiveDockOp                = 13,
    OpType_DirectiveLaunchOp              = 14,
    OpType_DirectiveInstantTradelaneOp    = 15,
    OpType_DirectiveFormationOp           = 16,
    OpType_DirectiveGuideOp               = 17,
    OpType_DirectiveWaitForShip           = 18,
    OpType_DirectiveWaitForPlayerManeuverOp = 19,
    OpType_DirectiveIdleOp                = 20,
    OpType_DirectiveCancelOp              = 21,
};

// OP_RTYPE: enumerator names are the port's, from the retail return sites (the values are
// consumed only by Content.dll):
//   0  Server SubmitState: personality applied / user zone cleared (mode 2).
//   1  Server SubmitDirective: directive accepted (forwarded to the player's client or set
//      on the AI); Common IBehaviorManager::set_directive_priority (0x062d3e80): priority
//      stored on the current directive. Not a failure.
//   2  Server SubmitDirective: the AI already has a current directive.
//   3  Common set_directive_priority: there is no current directive to change.
//   4  bad id in both Server functions, and every SubmitState zone / flag / unknown-op
//      exit -- mixed meaning, so unnamed.
//   5  SubmitDirective: op failed validate(), no object, not a CSimple, or no behavior
//      for this op.
enum OP_RTYPE
{
    OpRTypeSuccess = 0,
    OpRTypeAccepted = 1,
    OpRTypeDirectiveBusy = 2,
    OpRTypeNoDirective = 3,
    OpRTypeInvalid = 5,
};

enum ScanResponse
{
    ScanRespNone = 0,
    ScanRespFriendly = 1,
    ScanRespHostile = 2,
    ScanRespNeutral = 3,
};

enum DirectivePriority
{
    DirPriNone = 0,
    DirPriLow = 1,
    DirPriNormal = 2,
    DirPriHigh = 3,
    DirPriCritical = 4,
};

// The eight ContentCallback enums (CSNType, FollowStatusType, ...) are nested in
// pub::AI::ContentCallback below: retail mangles them `W4CSNType@123@`, i.e.
// CSNType in ContentCallback in AI in pub.

// ============================================================================
// Forward declarations for nested Personality structs
// ============================================================================

class BaseOp;
struct ContentCallback;
struct DirectiveCallback;

// ============================================================================
// GSplinePath — spline path for AI navigation
// ============================================================================

// Retail exports only two members, both ICF-folded:
//   ctor      .text:06261260  `MOV EAX,this; RET` -- initialises nothing.
//   operator= .text:06274100  shared with Csys::operator=: a flat 12-dword copy, so size 0x30.
// No retail module imports either, so the field layout is not recovered.
struct COMMON_API GSplinePath
{
    uint32_t Opaque[12];   // +0x00 .. +0x2F  meaning not recovered

    GSplinePath();
    GSplinePath& operator=(GSplinePath const& Other);
};

static_assert(sizeof(GSplinePath) == 0x30, "GSplinePath size (operator= copies 0xC dwords)");

}} // namespace pub::AI
