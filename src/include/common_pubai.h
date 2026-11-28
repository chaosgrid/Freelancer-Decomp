// The pub::AI contract layer of Common.dll: the directive ops, the Personality, the callbacks and
// the enums that cross the DLL boundaries between Content, Server and the RPC layer.
//
// The base types are in common_pubtypes.h, Personality in common_personality.h and BaseOp with the
// directive ops in common_directiveops.h; this header includes them and declares ContentCallback
// and DirectiveCallback. FORMATION_RTYPE and the other global enums are retail's, with the port's
// enumerator names.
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

#include "common_pubtypes.h"
#include "common_personality.h"
#include "common_directiveops.h"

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
struct ContentCallback
{
    // Values the engine sends: 0, 2, 4 (TargetManager::SetAttackState, 062ee280). Content's
    // Gcs handler also accepts 1 as a second "no engage" and 3 as a second "combat over".
    enum CSNType // Combat State Notification type
    {
        CSNEngage = 0,       // a hostile target was acquired (Gcs engage comm)
        CSNNoEngage = 2,     // Gcs no-engage comm
        CSNCombatOver = 4,   // all clear (Gcs combat-over comm)
    };

    // FollowBehavior reports the leader crossing the follow range (UpdateInterceptEngageState).
    enum FollowStatusType
    {
        FollowEnterRange = 1,   // the leader came within FollowDistance (+ FollowRangeBias)
        FollowLeaveRange = 2,   // the leader left it
    };

    // GuideBehavior's guide events; the retail voice-line names (Content NpcShip's
    // lead_object_event) are the bc_* strings noted per value.
    enum LeadProgressType
    {
        LeadGotoPos = 1,           // "bc_goto_pos": leading, caught up and on course
        LeadGotoFlat = 2,          // "bc_goto_flat": leading, steady
        LeadGotoNeg = 3,           // "bc_goto_neg": leading, fell behind
        LeadSelf = 4,              // the "leader is me" shortcut (timer only, no line)
        LeadFollowPos = 5,         // following, caught up and pointing the right way (timer only)
        LeadFollowPosAppOff = 6,   // "bc_follow_pos_app_off": caught up but pointing away
        LeadFollowFlat = 7,        // "bc_follow_flat"
        LeadFollowNeg = 8,         // "bc_follow_neg": fell behind
    };

    // GotoBehavior's tether zone transitions ("bc_enter_near_teth", "bc_enter_far_teth",
    // "bc_exit_far_teth").
    enum TetherStatusType
    {
        TetherEnterNear = 1,
        TetherEnterFar = 2,
        TetherExitFar = 3,
    };

    // FleeBehavior::FleeReason; Content's MakeFleeReasonName picks the voice line
    // gcs_combat_fleereason_tough / _damaged / _noweapons / _other.
    enum FleeReason
    {
        FleeReasonTough = 0,           // the aggression ratio is above the threat threshold
        FleeReasonLeaderFleeing = 1,   // follows a fleeing leader
        FleeReasonDamaged = 2,         // hull below FleeWhenHullDamagedPercent
        FleeReasonNoWeapons = 3,
        FleeReasonOther = 4,           // the ctor value
    };

    // What request_flee_destination answers and FleeBehavior::FleeDestType holds.
    enum FleeDestinationType
    {
        FleeDestNone = 0,     // nothing answered yet
        FleeDestObject = 1,   // fly to the object OutParam names under the Goto behavior (kGotoKindObject)
        FleeDestDock = 2,     // dock with the object OutParam names under the Dock behavior
        FleeDestPoint = 3,    // fly to OutPosition under the Goto behavior (kGotoKindPoint); also the callback-less fallback
    };

    enum InformationType
    {
        InfoType0 = 0,
        InfoType1 = 1,
        InfoType2 = 2,
    };

    // What created the ship (Content's ENpcCreationKind mapped by FContentNpcShip::
    // get_creation_type); 3 is what the base get_creation_type returns. Gun groups skip a
    // Mission ship as a candidate unless the shooter may engage it.
    enum CreationType
    {
        CreationEncounter = 0,
        CreationRandomMission = 1,
        CreationMission = 2,
        CreationNone = 3,
    };

    SHARED_INLINE_API virtual void follow_event(uint ObjectId1, uint ObjectId2, FollowStatusType Status, float Distance) {}                                                           // +0x00
    SHARED_INLINE_API virtual void tether_object_event(uint ObjectId1, uint ObjectId2, TetherStatusType Status, Vector const& Position) {}                                             // +0x04
    SHARED_INLINE_API virtual void lead_object_event(uint ObjectId1, uint ObjectId2, LeadProgressType Progress, float Value, Vector const& Position) {}                                // +0x08
    SHARED_INLINE_API virtual void ship_in_sights_event(uint ObjectId) {}                                                                                                               // +0x0c
    SHARED_INLINE_API virtual bool request_flee_destination(uint ObjectId, FleeReason Reason, FleeDestinationType& OutType, Vector& OutPosition, uint& OutParam, float& OutFloat) { return false; } // +0x10
    SHARED_INLINE_API virtual bool information_request(InformationType Type, int Param, char* Buffer) { return false; }                                                                 // +0x14
    SHARED_INLINE_API virtual void scan_state_change(bool bScanning) {}                                                                                                                 // +0x18
    SHARED_INLINE_API virtual void combat_state_notification(CSNType Type, uint Param1, uint Param2) {}                                                                                 // +0x1c
    SHARED_INLINE_API virtual void combat_drift_event() {}                                                                                                                              // +0x20
    SHARED_INLINE_API virtual CreationType get_creation_type() { return CreationNone; }                                                                                                // +0x24
};

// ============================================================================
// DirectiveCallback — interface for directive-related callbacks
// ============================================================================

// One virtual, no destructor: IBehaviorManager::UpdateBehaviorTick calls slot 0 of each of
// its five DirectiveCallbacks with two arguments (.text:062d2ef7, again at 062d33ca), and
// LaunchAction's vtable (PTR_FUN_0639e57c) has exactly one slot. Arguments are manager
// +0x11c then +0x118, the directive-result payload (meaning unrecovered, hence the offset
// names). Nothing deletes through a DirectiveCallback*; callbacks are registered by pointer
// and never owned by the manager.
// A struct in retail and not exported (RTTI .data:063ebca0); there is no vftable of its own,
// so the slot is pure.
struct DirectiveCallback
{
    // Retail override: LaunchAction::OnDirectiveComplete (0x62b01f0). Dispatched when a
    // queued AI directive this callback was registered for finishes.
    virtual void OnDirectiveComplete(int CompletedBehavior, int DirectiveResult) = 0;
};

}} // namespace pub::AI
