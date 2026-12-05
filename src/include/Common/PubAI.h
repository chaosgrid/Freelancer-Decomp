// The pub::AI contract layer of Common.dll: the directive ops, the Personality, the callbacks and
// the enums that cross the DLL boundaries between Content, Server and the RPC layer.
//
// The base types are in PubTypes.h, Personality in Personality.h and BaseOp with the
// directive ops in DirectiveOps.h; this header includes them and declares ContentCallback
// and DirectiveCallback. FORMATION_RTYPE and the other global enums are retail's, with the port's
// enumerator names.
//
// Retail: Common.dll, namespace pub::AI.

#pragma once

#include "Exports.h"

// pub::AI namespace types and interfaces: the contract layer used across DLL boundaries
// (Content/Server/RPC).

#include "INIReader.h" // Vector
#include "Csys.h" // Matrix (DirectiveFaceOp)
#include <cstddef>
#include <cstdint>

#include "PubTypes.h"
#include "Personality.h"
#include "DirectiveOps.h"

namespace pub { namespace AI {

// ============================================================================
// ContentCallback — interface for content-driven AI events
// ============================================================================

// Retail compiled these ten virtuals inline into every module that saw the header, and
// each module exports its own copy (Common.dll, e.g. get_creation_type .text:0626c9a0;
// Server.dll .text:06ce1030..06ce10a0; FreeLancer.exe) -- member-level export only, no
// ctor, dtor, operator= or vftable. Default bodies are empty / return false; Common /
// Server addresses:
//   follow_event 062a88d0 / 06ce1030 (shared with tether_object_event)
//   lead_object_event 062a88e0 / 06ce1040    request_flee_destination 062a88f0 / 06ce1060
//   information_request 062a8900 / 06ce1070  combat_state_notification 062a8910 / 06ce1080
//   combat_drift_event 062a8920 / 06ce1090   get_creation_type 0626c9a0 / 06ce10a0 (returns 3)
//   scan_state_change 062ed730 / 06ce1050 (shared with ship_in_sights_event)
//
// Slot order from Common.dll's calls through IBehaviorManager+0x110 (argument count
// matched to each body's RET n):
//   +0x00 follow_event              .text:062d29f6 (FUN_062d29c0)
//   +0x04 tether_object_event       .text:062d2a4d
//   +0x08 lead_object_event         .text:062d2aab
//   +0x0c ship_in_sights_event      .text:062d2cc8 (an id from the object's [vptr+0x20])
//   +0x10 request_flee_destination  .text:062d2ade
//   +0x14 information_request       the one 3-argument method left; no Common call site
//   +0x18 scan_state_change         .text:062d2dc0
//   +0x1c combat_state_notification .text:062ee2d3 / 062ee2ff / 062ee35a
//   +0x20 combat_drift_event        .text:062ed96e
//   +0x24 get_creation_type         .text:062d3f03 (set_content_callback)
// Ten slots, one per exported virtual: there is no virtual destructor.
struct CContentCallback  // retail: ContentCallback
{
    // Values the engine sends: 0, 2, 4 (TargetManager::SetAttackState, 062ee280). Content's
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
        FOLLOW_ENTER_RANGE = 1,   // the leader came within m_FollowDistance (+ FollowRangeBias)
        FOLLOW_LEAVE_RANGE = 2,   // the leader left it
    };

    // GuideBehavior's guide events; the retail voice-line names (Content NpcShip's
    // lead_object_event) are the bc_* strings noted per value.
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

    // What request_flee_destination answers and FleeBehavior::FleeDestType holds.
    enum FleeDestinationType
    {
        FLEE_DEST_NONE = 0,     // nothing answered yet
        FLEE_DEST_OBJECT = 1,   // fly to the object OutParam names under the Goto behavior (GOTO_KIND_OBJECT)
        FLEE_DEST_DOCK = 2,     // dock with the object OutParam names under the Dock behavior
        FLEE_DEST_POINT = 3,    // fly to OutPosition under the Goto behavior (GOTO_KIND_POINT); also the callback-less fallback
    };

    enum InformationType
    {
        INFO_TYPE0 = 0,
        INFO_TYPE1 = 1,
        INFO_TYPE2 = 2,
    };

    // What created the ship (Content's ENpcCreationKind mapped by FContentNpcShip::
    // get_creation_type); 3 is what the base get_creation_type returns. Gun groups skip a
    // Mission ship as a candidate unless the shooter may engage it.
    enum CreationType
    {
        CREATION_ENCOUNTER = 0,
        CREATION_RANDOM_MISSION = 1,
        CREATION_MISSION = 2,
        CREATION_NONE = 3,
    };

    // retail: follow_event
    SHARED_INLINE_API virtual void FollowEvent(Uint objectID1, Uint objectID2, FollowStatusType status, float distance) {}                                                           // +0x00
    // retail: tether_object_event
    SHARED_INLINE_API virtual void TetherObjectEvent(Uint objectID1, Uint objectID2, TetherStatusType status, Vector const& position) {}                                             // +0x04
    // retail: lead_object_event
    SHARED_INLINE_API virtual void LeadObjectEvent(Uint objectID1, Uint objectID2, LeadProgressType progress, float value, Vector const& position) {}                                // +0x08
    // retail: ship_in_sights_event
    SHARED_INLINE_API virtual void ShipInSightsEvent(Uint objectID) {}                                                                                                               // +0x0c
    // retail: request_flee_destination
    SHARED_INLINE_API virtual bool RequestFleeDestination(Uint objectID, FleeReason reason, FleeDestinationType& outType, Vector& outPosition, Uint& outParam, float& outFloat) { return false; } // +0x10
    // retail: information_request
    SHARED_INLINE_API virtual bool InformationRequest(InformationType type, int param, char* buffer) { return false; }                                                                 // +0x14
    // retail: scan_state_change
    SHARED_INLINE_API virtual void ScanStateChange(bool scanning) {}                                                                                                                 // +0x18
    // retail: combat_state_notification
    SHARED_INLINE_API virtual void CombatStateNotification(CSNType type, Uint param1, Uint param2) {}                                                                                 // +0x1c
    // retail: combat_drift_event
    SHARED_INLINE_API virtual void CombatDriftEvent() {}                                                                                                                              // +0x20
    // retail: get_creation_type
    SHARED_INLINE_API virtual CreationType GetCreationType() { return CREATION_NONE; }                                                                                                // +0x24
};

// ============================================================================
// DirectiveCallback — interface for directive-related callbacks
// ============================================================================

// How a directive ended: the second word a behavior hands IBehaviorManager::SetDirectiveResult
// and the manager passes to OnDirectiveComplete as directiveResult. No receiver reads it.
enum DirectiveResult
{
    DIRECTIVE_RESULT_COMPLETED = 0,    // arrived, docked, maneuver done
    DIRECTIVE_RESULT_TARGET_LOST = 1,  // Guide: the escorted or destination object is gone
    DIRECTIVE_RESULT_FAILED = 2,       // failed, or retired by the manager
};

// One virtual, no destructor: IBehaviorManager::UpdateBehaviorTick calls slot 0 of each of
// its five m_DirectiveCallbacks with two arguments (.text:062d2ef7, again at 062d33ca), and
// CLaunchAction's vtable (PTR_FUN_0639e57c) has exactly one slot. Arguments are the finished
// behavior and the DirectiveResult. Nothing deletes through a DirectiveCallback*; callbacks
// are registered by pointer and never owned by the manager.
// A struct in retail and not exported (RTTI .data:063ebca0); there is no vftable of its own,
// so the slot is pure.
struct CDirectiveCallback  // retail: DirectiveCallback
{
    // Retail override: CLaunchAction::OnDirectiveComplete (0x62b01f0). Dispatched when a
    // queued AI directive this callback was registered for finishes.
    virtual void OnDirectiveComplete(int completedBehavior, int directiveResult) = 0;
};

}} // namespace pub::AI
