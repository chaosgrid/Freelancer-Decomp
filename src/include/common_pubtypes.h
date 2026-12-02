// The base types of the pub::AI contract layer: the global enums (FORMATION_RTYPE, GotoKind,
// FormationExitMode), the pub::AI op, result, scan and priority enums, and GSplinePath.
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

typedef unsigned int Uint;

// FORMATION_RTYPE is a global enum in retail (mangled without scope, e.g.
// ?add_formation_follower@CShip@@QAE?AW4FORMATION_RTYPE@@PAUIObjRW@@@Z). Enumerator names
// are the port's; the values are those CShip::add/remove_formation_follower return.
enum FormationRtype  // retail: FORMATION_RTYPE
{
    FORMATION_RTYPE_OK = 0,
    FORMATION_RTYPE_SELF = -1,
    FORMATION_RTYPE_NOT_LEADER = -2,
    FORMATION_RTYPE_NOT_FOUND = -3
};

// DirectiveGotoOp::m_GotoKind (+0x0C), mirrored into GotoBehavior::m_GotoKind (+0x2f4):
// GotoBehavior::OnApplyDirective (LAB_062fe670) switches on it; Content's [ObjList] Goto
// directives write object / point / spline. The ctor leaves 3, which no directive carries.
enum GotoKind
{
    GOTO_KIND_OBJECT = 0,   // watch the object DirectiveGotoOp::TargetId names
    GOTO_KIND_POINT = 1,    // fly to DirectiveGotoOp::Destination
    GOTO_KIND_SPLINE = 2,   // follow the spline of DirectiveGotoOp::SplineP0..m_P3
    GOTO_KIND_NONE = 3,     // the ctor value; OnApplyDirective rejects it
};

// pub::AI::Personality::FormationUseStruct::formationExitMode (+0x44), the [FormationBlock]
// formation_exit_mode keyword Content's pilot-personality loader maps (default 5);
// BaseFollowerBehavior::UpdateTickPayload switches on it.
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

// OP_TYPE: the literal each BaseOp-derived default ctor stores at +4 (e.g.
// DirectiveGotoOp::DirectiveGotoOp @ 0x7AE20 sets 3); 0-21, no gaps.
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

// The eight ContentCallback enums (CSNType, FollowStatusType, ...) are nested in
// pub::AI::ContentCallback below: retail mangles them `W4CSNType@123@`, i.e.
// CSNType in ContentCallback in AI in pub.

// ============================================================================
// Forward declarations for nested Personality structs
// ============================================================================

class CBaseOp;
struct CContentCallback;
struct CDirectiveCallback;

// ============================================================================
// GSplinePath — spline path for AI navigation
// ============================================================================

// Retail exports only two members, both ICF-folded:
//   ctor      .text:06261260  `MOV EAX,this; RET` -- initialises nothing.
//   operator= .text:06274100  shared with Csys::operator=: a flat 12-dword copy, so size 0x30.
// No retail module imports either, so the field layout is not recovered.
struct COMMON_API GSplinePath
{
    uint32_t opaque[12];   // +0x00 .. +0x2F  meaning not recovered

    GSplinePath();
    GSplinePath& operator=(GSplinePath const& other);
};

static_assert(sizeof(GSplinePath) == 0x30, "GSplinePath size (operator= copies 0xC dwords)");

}} // namespace pub::AI
