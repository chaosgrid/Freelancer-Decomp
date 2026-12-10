// The pub::AI contract layer of Common.dll: the directive ops, the Personality, the callbacks and
// the enums that cross the DLL boundaries between Content, Server and the RPC layer.
//
// The base types are in PubTypes.h, Personality in Personality.h and CBaseOp with the
// directive ops in DirectiveOps.h; this header includes them and declares CContentCallback
// and CDirectiveCallback. FormationRtype and the other global enums are the original's, with
// the port's enumerator names.
//
// Retail: Common.dll, namespace pub::AI.

#pragma once

#include "Exports.h"

// pub::AI namespace types and interfaces: the contract layer used across DLL boundaries
// (Content/Server/RPC).

#include "INIReader.h"
#include "Csys.h"
#include <cstddef>
#include <cstdint>

#include "PubTypes.h"
#include "Personality.h"
#include "DirectiveOps.h"

namespace pub { namespace AI {

// ============================================================================
// CContentCallback — interface for content-driven AI events
// ============================================================================

// The original compiles these ten virtuals inline into every module that sees the header,
// and each module (Common.dll, Server.dll, Freelancer.exe) exports its own copy: member-level
// export only, no constructor, destructor, operator= or vftable. The default bodies are
// empty or return false. The declaration order is the original's slot order. Ten slots,
// one per exported virtual: there is no virtual destructor.
struct CContentCallback  // retail: ContentCallback
{
    // Values the engine sends: 0, 2, 4 (TargetManager::SetAttackState). Content's
    // Gcs handler also accepts 1 as a second "no engage" and 3 as a second "combat over".
    enum CSNType // Combat State Notification type
    {
        CSN_ENGAGE = 0,       // a hostile target was acquired (Gcs engage comm)
        CSN_NO_ENGAGE = 2,     // Gcs no-engage comm
        CSN_COMBAT_OVER = 4,   // all clear (Gcs combat-over comm)
    };

    // FollowBehavior reports the leader crossing the follow range (UpdateInterceptEngageState).
    enum FollowStatusType
    {
        FOLLOW_ENTER_RANGE = 1,   // the leader came within m_FollowDistance (+ m_FollowRangeBias)
        FOLLOW_LEAVE_RANGE = 2,   // the leader left it
    };

    // GuideBehavior's guide events; the voice-line names (Content NpcShip's
    // LeadObjectEvent) are the bc_* strings noted per value.
    enum LeadProgressType
    {
        LEAD_GOTO_POS = 1,           // "bc_goto_pos": leading, caught up and on course
        LEAD_GOTO_FLAT = 2,          // "bc_goto_flat": leading, steady
        LEAD_GOTO_NEG = 3,           // "bc_goto_neg": leading, fell behind
        LEAD_SELF = 4,              // the "leader is me" shortcut (timer only, no line)
        LEAD_FOLLOW_POS = 5,         // following, caught up and pointing the right way (timer only)
        LEAD_FOLLOW_POS_APP_OFF = 6,   // "bc_follow_pos_app_off": caught up but pointing away
        LEAD_FOLLOW_FLAT = 7,        // "bc_follow_flat"
        LEAD_FOLLOW_NEG = 8,         // "bc_follow_neg": fell behind
    };

    // GotoBehavior's tether zone transitions ("bc_enter_near_teth", "bc_enter_far_teth",
    // "bc_exit_far_teth").
    enum TetherStatusType
    {
        TETHER_ENTER_NEAR = 1,
        TETHER_ENTER_FAR = 2,
        TETHER_EXIT_FAR = 3,
    };

    // FleeBehavior::FleeReason; Content's MakeFleeReasonName picks the voice line
    // gcs_combat_fleereason_tough / _damaged / _noweapons / _other.
    enum FleeReason
    {
        FLEE_REASON_TOUGH = 0,           // the aggression ratio is above the threat threshold
        FLEE_REASON_LEADER_FLEEING = 1,   // follows a fleeing leader
        FLEE_REASON_DAMAGED = 2,         // hull below fleeWhenHullDamagedPercent
        FLEE_REASON_NO_WEAPONS = 3,
        FLEE_REASON_OTHER = 4,           // the ctor value
    };

    // What RequestFleeDestination answers and FleeBehavior::m_FleeDestType holds.
    enum FleeDestinationType
    {
        FLEE_DEST_NONE = 0,     // nothing answered yet
        // fly to the object outParam names under the Goto behavior (GOTO_KIND_OBJECT)
        FLEE_DEST_OBJECT = 1,
        FLEE_DEST_DOCK = 2,     // dock with the object outParam names under the Dock behavior
        // fly to outPosition under the Goto behavior (GOTO_KIND_POINT); also the
        // callback-less fallback
        FLEE_DEST_POINT = 3,
    };

    enum InformationType
    {
        INFO_TYPE0 = 0,
        INFO_TYPE1 = 1,
        INFO_TYPE2 = 2,
    };

    // What created the ship (Content's ENpcCreationKind mapped by its NPC ship's
    // GetCreationType); CREATION_NONE is what the base GetCreationType returns. Gun groups
    // skip a Mission ship as a candidate unless the shooter may engage it.
    enum CreationType
    {
        CREATION_ENCOUNTER = 0,
        CREATION_RANDOM_MISSION = 1,
        CREATION_MISSION = 2,
        CREATION_NONE = 3,
    };

    // retail: follow_event
    SHARED_INLINE_API virtual void FollowEvent(Uint objectID1, Uint objectID2, FollowStatusType status, float distance) {}
    // retail: tether_object_event
    SHARED_INLINE_API virtual void TetherObjectEvent(Uint objectID1, Uint objectID2, TetherStatusType status, Vector const& position) {}
    // retail: lead_object_event
    SHARED_INLINE_API virtual void LeadObjectEvent(Uint objectID1, Uint objectID2, LeadProgressType progress, float value, Vector const& position) {}
    // retail: ship_in_sights_event
    SHARED_INLINE_API virtual void ShipInSightsEvent(Uint objectID) {}
    // retail: request_flee_destination
    SHARED_INLINE_API virtual bool RequestFleeDestination(Uint objectID, FleeReason reason, FleeDestinationType& outType, Vector& outPosition, Uint& outParam, float& outFloat) { return false; }
    // retail: information_request
    SHARED_INLINE_API virtual bool InformationRequest(InformationType type, int param, char* buffer) { return false; }
    // retail: scan_state_change
    SHARED_INLINE_API virtual void ScanStateChange(bool scanning) {}
    // retail: combat_state_notification
    SHARED_INLINE_API virtual void CombatStateNotification(CSNType type, Uint param1, Uint param2) {}
    // retail: combat_drift_event
    SHARED_INLINE_API virtual void CombatDriftEvent() {}
    // retail: get_creation_type
    SHARED_INLINE_API virtual CreationType GetCreationType() { return CREATION_NONE; }
};

// ============================================================================
// CDirectiveCallback — interface for directive-related callbacks
// ============================================================================

// How a directive ended: the second word a behavior hands IBehaviorManager::SetDirectiveResult
// and the manager passes to OnDirectiveComplete as directiveResult. No receiver reads it.
enum DirectiveResult
{
    DIRECTIVE_RESULT_COMPLETED = 0,    // arrived, docked, maneuver done
    DIRECTIVE_RESULT_TARGET_LOST = 1,  // Guide: the escorted or destination object is gone
    DIRECTIVE_RESULT_FAILED = 2,       // failed, or retired by the manager
};

// One virtual, no destructor: IBehaviorManager::UpdateBehaviorTick calls it on each of its
// five m_DirectiveCallbacks with the finished behavior and the DirectiveResult. Nothing
// deletes through a CDirectiveCallback*; callbacks are registered by pointer and never
// owned by the manager. Not exported; it has no vftable of its own, so the method is pure.
struct CDirectiveCallback  // retail: DirectiveCallback
{
    // The one override is CLaunchAction::OnDirectiveComplete. Dispatched when a queued AI
    // directive this callback was registered for finishes.
    virtual void OnDirectiveComplete(int completedBehavior, int directiveResult) = 0;
};

}} // namespace pub::AI
