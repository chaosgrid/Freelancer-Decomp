// The base types of the pub::AI contract layer: the global enums (FormationRtype, GotoKind,
// FormationExitMode), the pub::AI op, result, scan and priority enums, and GSplinePath.
//
// Used by Personality.h, DirectiveOps.h and PubAI.h.
//
// Retail: Common.dll, namespace pub::AI.

#pragma once

#include "Exports.h"

// pub::AI namespace types and interfaces: the contract layer used across DLL boundaries
// (Content/Server/RPC).

#include "INIReader.h" // Vector
#include "Csys.h" // Matrix (CDirectiveFaceOp)
#include <cstddef>
#include <cstdint>

typedef unsigned int Uint;

// A global enum, as in the original. Enumerator names are the port's; the values are those
// CShip::AddFormationFollower / RemoveFormationFollower return.
enum FormationRtype  // retail: FORMATION_RTYPE
{
    FORMATION_RTYPE_OK = 0,
    FORMATION_RTYPE_SELF = -1,
    FORMATION_RTYPE_NOT_LEADER = -2,
    FORMATION_RTYPE_NOT_FOUND = -3
};

// CDirectiveGotoOp::GotoKind, mirrored into CGotoBehavior::m_GotoKind:
// CGotoBehavior::OnApplyDirective switches on it; Content's [ObjList] Goto directives write
// object / point / spline. The constructor leaves GOTO_KIND_NONE, which no directive carries.
enum GotoKind
{
    GOTO_KIND_OBJECT = 0,   // watch the object CDirectiveGotoOp::TargetID names
    GOTO_KIND_POINT = 1,    // fly to CDirectiveGotoOp::Destination
    GOTO_KIND_SPLINE = 2,   // follow the spline of CDirectiveGotoOp::SplineP0X..SplineP3Z
    GOTO_KIND_NONE = 3,     // the constructor value; OnApplyDirective rejects it
};

// pub::AI::Personality::FormationUseStruct::FormationExitMode, the [FormationBlock]
// formation_exit_mode keyword Content's pilot-personality loader maps (default 5);
// CBaseFollowerBehavior::UpdateTickPayload switches on it.
enum FormationExitMode
{
    FORMATION_EXIT_BREAK_AWAY_FROM_CENTER = 0,             // BREAK_AWAY_FROM_CENTER
    FORMATION_EXIT_BREAK_AWAY_FROM_CENTER_AFTERBURNER = 1,  // BREAK_AWAY_FROM_CENTER_AFTERBURNER
    FORMATION_EXIT_BRAKE_REVERSE = 2,                    // BRAKE_REVERSE
    FORMATION_EXIT_OUTRUN = 3,                          // OUTRUN
    FORMATION_EXIT_NOTHING = 5,                         // NOTHING
};

namespace pub { namespace AI {

// ============================================================================
// Enums
// ============================================================================

// The value each CBaseOp-derived default constructor stores in OperationType (e.g.
// CDirectiveGotoOp stores OP_TYPE_DIRECTIVE_GOTO_OP); 0-21, no gaps.
enum OpType  // retail: OP_TYPE
{
    OP_TYPE_SET_PERSONALITY_PARAMS          = 0,
    OP_TYPE_SET_ZONE_BEHAVIOR_PARAMS         = 1,
    OP_TYPE_SET_FLAG_PARAMS                 = 2,
    OP_TYPE_DIRECTIVE_GOTO_OP                = 3,
    OP_TYPE_DIRECTIVE_FOLLOW_OP              = 4,
    OP_TYPE_DIRECTIVE_TRAIL_OP               = 5,
    OP_TYPE_DIRECTIVE_STRAFE_OP              = 6,
    OP_TYPE_DIRECTIVE_FACE_OP                = 7,
    OP_TYPE_DIRECTIVE_RAM_OP                 = 8,
    OP_TYPE_DIRECTIVE_TRACTOR_BEAM_OP         = 9,
    OP_TYPE_DIRECTIVE_EVADE_OP               = 10,
    OP_TYPE_DIRECTIVE_DRASTIC_EVADE_OP        = 11,
    OP_TYPE_DIRECTIVE_DELAY_OP               = 12,
    OP_TYPE_DIRECTIVE_DOCK_OP                = 13,
    OP_TYPE_DIRECTIVE_LAUNCH_OP              = 14,
    OP_TYPE_DIRECTIVE_INSTANT_TRADELANE_OP    = 15,
    OP_TYPE_DIRECTIVE_FORMATION_OP           = 16,
    OP_TYPE_DIRECTIVE_GUIDE_OP               = 17,
    OP_TYPE_DIRECTIVE_WAIT_FOR_SHIP           = 18,
    OP_TYPE_DIRECTIVE_WAIT_FOR_PLAYER_MANEUVER_OP = 19,
    OP_TYPE_DIRECTIVE_IDLE_OP                = 20,
    OP_TYPE_DIRECTIVE_CANCEL_OP              = 21,
};

// Enumerator names are the port's, from the return sites (the values are consumed only by
// Content.dll):
//   0  Server SubmitState: personality applied / user zone cleared (mode 2).
//   1  Server SubmitDirective: directive accepted (forwarded to the player's client or set
//      on the AI); Common IBehaviorManager::SetDirectivePriority: priority stored on the
//      current directive. Not a failure.
//   2  Server SubmitDirective: the AI already has a current directive.
//   3  Common SetDirectivePriority: there is no current directive to change.
//   4  bad id in both Server functions, and every SubmitState zone / flag / unknown-op
//      exit -- mixed meaning, so unnamed.
//   5  SubmitDirective: op failed Validate(), no object, not a CSimple, or no behavior
//      for this op.
enum OpRtype  // retail: OP_RTYPE
{
    OP_R_TYPE_SUCCESS = 0,
    OP_R_TYPE_ACCEPTED = 1,
    OP_R_TYPE_DIRECTIVE_BUSY = 2,
    OP_R_TYPE_NO_DIRECTIVE = 3,
    OP_R_TYPE_INVALID = 5,
};

enum ScanResponse
{
    SCAN_RESP_NONE = 0,
    SCAN_RESP_FRIENDLY = 1,
    SCAN_RESP_HOSTILE = 2,
    SCAN_RESP_NEUTRAL = 3,
};

enum DirectivePriority
{
    DIR_PRI_NONE = 0,
    DIR_PRI_LOW = 1,
    DIR_PRI_NORMAL = 2,
    DIR_PRI_HIGH = 3,
    DIR_PRI_CRITICAL = 4,
};

// The eight CContentCallback enums (CSNType, FollowStatusType, ...) are nested in
// pub::AI::CContentCallback, as in the original.

// ============================================================================
// Forward declarations for nested Personality structs
// ============================================================================

class CBaseOp;
struct CContentCallback;
struct CDirectiveCallback;

// ============================================================================
// GSplinePath — spline path for AI navigation
// ============================================================================

// The original exports only two members: a constructor that initialises nothing and a flat
// 12-dword copy assignment. No module uses either, so the fields are not known.
struct COMMON_API GSplinePath
{
    uint32_t Opaque[12];   // meaning not known

    GSplinePath();
    GSplinePath& operator=(GSplinePath const& other);
};

}} // namespace pub::AI
