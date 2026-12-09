// IBehaviorManager, the AI behavior control interface of a ship, with its notification queue
// nodes, event records and score records, and the BehaviorTypes lookups and type ids.
//
// Implemented in AI/IBehaviorManager.cpp and AI/BehaviorTypes.cpp. SystemManager
// (SystemManager.h) is its AI core.
//
// Retail: Common.dll, class IBehaviorManager.

#pragma once

#include "Exports.h"
#include "IObjInspectImpl.h" // IObjRW, ObjRwFromWatchable (OwnerObject)
#include "StrafeDir.h"

#include <cstddef>

class SystemManager;
class PathfindManager; // PathfindManager.h -- IBehaviorManager+0x0C
class CBehavior;
COMMON_API CBehavior* __cdecl CreateBehavior(int typeID);  // retail: CREATE_BEHAVIOR

// ============================================================================
// IBehaviorManager — AI behavior control interface
// ============================================================================

// Layout from the method bodies:
//   +0x00  vtable ptr
//   +0x04  IStateGraph* (get_state_graph returns this+4)
//   +0x08  SystemManager* (get_sys returns this+8)
//   +0x0C  ... various fields up to 0x1C8+
//
//   +0xB8  maneuver bitmask
//   +0xBC  field checked in external_player_evaluate
//   +0xC0  current behavior index (-1 = none)
//   +0xC4  IDirectiveInfo* (get_current_directive returns this+0xc4)
//   +0xC8  DirectivePriority (set_directive_priority writes this+200=0xC8)
//   +0xD8  behavior dirty flag
//   +0xF0  IObjRW* watchable ptr
//   +0x154  camera level status
//   +0x164  turn sensitivity
//   +0x174  behavior dispatch table base
//   +0x1C8  flags byte
//
// FUN_062ed780's receiver is SystemManager+0x142C (TargetManager), not an
// IBehaviorManager: UpdateBehaviorTick does `MOV ECX,[ESI+0x8]; ADD ECX,0x142c; CALL`
// (.text:062d2bff-062d2c08), and SystemManager's ctor builds that sub-object with
// FUN_062ed570 (.text:062e62bf). Its [ESI+4] is the back-pointer to SystemManager.
class IBehaviorManager;
class CBehavior;   // Behavior.h -- what the dispatch table holds

COMMON_API IBehaviorManager* __cdecl GetBehaviorManager(IObjRW* obj);

// ----------------------------------------------------------------------------
// NotificationNode — intrusive doubly-linked node for IBehaviorManager's
// notification / delayed-callback queue.
//
// The queue is a VC6 std::list at IBehaviorManager+0x158 (m_NotificationQueueAllocator/
// m_NotificationQueueHead/m_NotificationCount). Node shape from FUN_062d4d60 (payload copy), FUN_062d46f0
// (watcher teardown) and FUN_062d4450 (per-tick walk/expiry):
//   - operator_new(0x24) at every allocation site (FUN_062d4cf0, and an inline
//     duplicate inside FUN_062d4520) -- sizeof 0x24 (36 bytes).
//   - +0x00/+0x04 Next/Prev: standard circular doubly-linked list, confirmed by
//     the insert-before-anchor sequence in FUN_062d4cf0/FUN_062d4520 (new.Next=
//     anchor; new.Prev=anchor.Prev; anchor.Prev=new; oldPrev.Next=new) and the
//     matching unlink sequence in FUN_062d4c50/FUN_062d4d20 (prev.Next=next;
//     next.Prev=prev).
//   - +0x08 Mode: read by FUN_062d4450's expiry dispatch (CMP/DEC/JNZ against
//     0 and 1) to pick which of the two delayed ops re-fires; written as a
//     literal 0 by FUN_062d4520's own insert (QueueNotification) and literal 1
//     by FUN_062d4750's own insert (InsertNotification) -- i.e. each op tags
//     its own queued node so the SAME op re-enters on expiry.
//   - +0x0C/+0x14 watcherA/watcherB: two BaseWatchers, zeroed then optionally
//     pointed at a target (the port uses the public BaseWatcher::set()).
//   - +0x1C Extra: the "Extra" argument, forwarded verbatim to whichever op
//     Mode selects. It ends up as the notification code FUN_062d4750's
//     immediate path switches on (0..3, jump table 062d49b4; > 3 does nothing).
//   - Only a Duration > 0.0f queues a node at all (both ops: `FCOMP 0.0f;
//     TEST AH,0x41; JNZ <immediate path>`); Duration <= 0 acts immediately.
//     So a node always holds a positive Timer when inserted, and its expiry
//     re-enters the op with Duration 0, i.e. the immediate path.
//   - +0x20 Timer: a float, decremented by Dt every UpdateNotificationQueue
//     tick (FUN_062d4450: `FLD [node+0x20]; FSUB dt; FSTP [node+0x20]`) and
//     compared against 0.0f (DAT_06399408) to detect expiry.
// ----------------------------------------------------------------------------

// Which delayed op a queued NotificationNode re-enters when its timer runs out; each op tags
// the nodes it queues with its own value.
enum NotificationMode : unsigned
{
    NOTIFICATION_MODE_QUEUE = 0,   // QueueNotification: fan the code out to the target's followers
    NOTIFICATION_MODE_INSERT = 1,  // InsertNotification: act on the target's own manager
};

// The formation notification code QueueNotification and InsertNotification carry from a
// formation leader's ship (or its behaviors) to the followers' managers, and what
// InsertNotification's immediate path does with it.
enum FormationNotification : unsigned
{
    FORMATION_NOTIFY_UPDATE_FORMATION = 0,  // a follower in Formation updates it, then as CLEAR_ATTACK
    FORMATION_NOTIFY_CLEAR_ATTACK = 1,      // FormationLeaderState::m_ForceAttackFormation = 0
    FORMATION_NOTIFY_SET_ATTACK = 2,        // FormationLeaderState::m_ForceAttackFormation = 1
    FORMATION_NOTIFY_RELAY_CLEAR = 3,       // CLEAR_ATTACK queued again to the receiver's own followers
};

struct NotificationNode
{
    NotificationNode* Next;     // +0x00  intrusive list link
    NotificationNode* Prev;     // +0x04  intrusive list link
    NotificationMode Mode;       // +0x08
    BaseWatcher QueueTarget;         // +0x0C .. +0x13
    BaseWatcher InsertTarget;         // +0x14 .. +0x1B
    FormationNotification Extra; // +0x1C  forwarded verbatim (see notes above)
    float Timer;                  // +0x20  countdown; <= 0.0f fires Mode's op and retires the node
};

// One entry of IBehaviorManager's inline behavior-scoring scratch table (IBehaviorManager+0x10,
// 21 entries), from UpdateBehaviorTick's re-evaluation pass (FUN_062d2b10): retail writes the
// pair with `FST [EBP]` / `MOV [EBP+4],EDI` on a cursor stepping by 8, and reads it back with
// `FLD [EBX+ECX*8]` / `MOV EDX,[EBX+ECX*8+4]` -- a float followed by the int behavior index it
// came from. Weight is the candidate's transition weight for this tick (see the scoring block in
// IBehaviorManager.cpp for how it is derived), BehaviorIndex the index into m_BehaviorDispatchTable
// that produced it.
// Retail size 0x8.
struct BehaviorScore
{
    float Weight;       // +0x00
    int BehaviorIndex;  // +0x04
};

// EXPORTS: member-level. Retail exports exactly the 41 methods marked COMMON_API below and
// nothing else of this class -- no constructor, destructor, operator= or ??_7 -- so the class
// itself carries no export macro; the non-exported members are retail-internal functions.
// The argument of IBehaviorManager::Slot00 (LAB_062d3f90): the dispatcher reads
// `[arg]` as the case selector (.text:062d3fab) and `[arg+4]` as the case's payload pointer
// (.text:062d3fc0 / 062d41a8 / 062d4271 ...), and hands the whole block unchanged to the
// current behavior's Slot22 (.text:062d40e9 / 062d41fa). Retail struct name not recovered.
struct BehaviorManagerEvent
{
    // The values of Type, from IBehaviorManager::OnEvent's cases and the producers' payloads.
    enum Type
    {
        EVENT_DAMAGE_TAKEN = 0,       // BehaviorDamageEvent: Server's apply_*_entry
        EVENT_MUNITION_HIT = 1,       // MunitionImpact, EqObj::MunitionHit; OnEvent ignores it
        EVENT_SET_MANEUVER = 2,       // XSetManeuver: completes a directive whose target is its Flag
        EVENT_OBJECT_LEFT_SYSTEM = 3,  // BehaviorLeftSystemEvent: StarSystem::remove_object
        EVENT_TRADELANE = 4,         // BehaviorTradelaneEvent
        EVENT_DOCK_REQUEST = 5,       // BehaviorDockRequestEvent: pub::SpaceObj::Dock
        EVENT_MISSILE_LAUNCHED = 6,   // BehaviorMissileLaunchedEvent: appended to the system manager's timer list
        EVENT_OBJECT_DYING = 7,       // {ObjectId}, sent when its death fuse is lit: the owner itself resets to its default behavior, a formation leader is suppressed
    };
    int EventType;          // +0x00 -- 0..7
    void* Data;        // +0x04 -- per-case payload
};

// The case-4 payload of IBehaviorManager::Slot00 (Common .text:062d41a5 .. 062d41fb reads
// byte +0, byte +2, dwords +4 / +0xc / +0x10 / +0x14). Built by Server.dll's
// StarSystem::NotifyGoTradelane (FUN_06d0df40, .text:06d0e069 .. 06d0e0a7: +0 = 1,
// +1 = 0, +2 = fastExit, +4 = Speed, +8 = 0, +0xc = ship, +0x10 = entrance, +0x14 = exit)
// and NotifyStopTradelane (FUN_06d0e120, .text:06d0e244 .. 06d0e27d: +0/+1/+2 = 0,
// +4 = 0, +8 = 0, +0xc = ship, +0x10 = entrance, +0x14 = 0). +3 is never written.
// Retail struct name not recovered.
// Retail size 0x18.
struct BehaviorTradelaneEvent
{
    // +0x00 -- 1 entering a lane (NotifyGoTradelane), 0 leaving it (NotifyStopTradelane);
    // BaseFollowerBehavior::Slot22 (062cbecb..062cbf62) treats 0 as "left the lane".
    unsigned char EnteringLane;
    // +0x01 -- 0 at both Server sites; 1 only from CShip::request_exit_tradelane (062b191c),
    // which sends it to the followers: a follower whose leader it names then requests its own
    // exit (062cbecb..062cbf3b).
    unsigned char ExitRequested;
    unsigned char FastExit;    // +0x02
    float Speed;                // +0x04
    unsigned int Field_0x08;    // +0x08 always 0 (Server sites, CShip::request_exit_tradelane, the client's two
                                // builders); no reader
    unsigned int ShipID;        // +0x0c
    unsigned int EntranceID;    // +0x10
    unsigned int ExitID;        // +0x14
};

// The case-0 payload of IBehaviorManager::Slot00 ("this object took damage"). Common's
// case 0 (FUN_062e86d0, SystemManagerTimerTable::AccumulateTimerLevel) reads +0x08 / +0x14 / +0x18.
// Built by Server.dll's EqObj::ApplyRootEntry (.text:06ceb61b .. 06ceb66c),
// ApplyEquipEntry, ApplyGroupEntry and ApplyPowerEntry: nine dwords copied from
// the controller event 0xd record, whose own order starts with the object id. Retail
// struct name not recovered.
// Retail size 0x24.
struct BehaviorDamageEvent
{
    unsigned int SystemID;            // +0x00
    unsigned int InflictorID;         // +0x04 -- DamageList+0x14
    unsigned int ObjID;               // +0x08 -- the damaged object's get_id()
    EquipType DamagedEquipType;             // +0x0c
    Archetype::CollisionGroup::GroupType CollisionGroupType;  // +0x10
    int Cause;                        // +0x14 -- DamageList+0x10
    float Damage;                     // +0x18 -- hit points before - after
    float RelativeDamage;             // +0x1c
    float RelativeHealth;             // +0x20
};

// The case-3 payload of IBehaviorManager::Slot00 ("a ship left the system"). Common's case 3
// reads +0x08 (compared with the own and the leader's id), +0x04 (tested
// against OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE) and +0x00 (SetLeaderExitGateID);
// DockBehavior's Slot22 (LAB_062c54b0) reads +0x08. Built as three dwords by Server.dll's
// StarSystem (dock id, the dock's get_type, ship id), GameObject (0, 0, ship id) and by
// Freelancer.exe for the player's jump (gate id, the gate's get_type, ship id). Retail struct
// name not recovered.
// Retail size 0xc.
struct BehaviorLeftSystemEvent
{
    unsigned int GateID;    // +0x00 -- the dock / gate the ship left through, 0 if none
    unsigned int GateType;  // +0x04 -- its get_type() object-type bits
    unsigned int ShipID;    // +0x08 -- the ship that left
};

// The case-5 payload of IBehaviorManager::Slot00 (a dock request). Common's case 5 reads
// +0x08 (compared with the current leader's id), +0x04 & 0x120, +0x00 and byte +0x0c
// (SetLeaderDockTargetID). Built by Server.dll's pub::SpaceObj::Dock (memset of 0x10 bytes, then
// ShipId, TargetId, the target's get_type and dock_port != -1). Retail struct name not
// recovered.
struct BehaviorDockRequestEvent
{
    unsigned int TargetID;    // +0x00 -- the dock target
    unsigned int TargetType;  // +0x04 -- the target's get_type() object-type bits
    unsigned int ShipID;      // +0x08 -- the docking ship
    unsigned char HasPort;   // +0x0c -- a dock port was named (dock_port != -1)
};

// The case-6 payload of IBehaviorManager::Slot00 (a guided missile was fired at this ship),
// handed to SystemManagerTimerTable::AppendTimerListEntry (FUN_062e8720), which looks the
// missile up by missileID. Built as two dwords by Server.dll's StarSystem::CreateGuided.
// Retail struct name not recovered.
// Retail size 0x8.
struct BehaviorMissileLaunchedEvent
{
    unsigned int OwnerID;    // +0x00 -- the ship that fired it
    unsigned int MissileID;  // +0x04
};

// The bits of IBehaviorManager::m_CombatAIFlags.
enum CombatAIFlags
{
    // Run the NPC targeting and fire-control tick; set by the ctor, cleared for the player and
    // for solars.
    COMBAT_AI_FLAG_TARGETING = 0x1,
};

// What UpdateBehaviorTick found the player's running Dock or Formation behavior heading for;
// GetDockingPort reports a port only for DOCKING_PORT_STATUS_DOCK.
enum DockingPortStatus
{
    DOCKING_PORT_STATUS_NONE = 0,
    DOCKING_PORT_STATUS_DOCK = 1,       // a dock target that is not a tradelane ring
    DOCKING_PORT_STATUS_TRADELANE = 2,  // a tradelane ring
};

class IBehaviorManager
{
public:
    // Not exported by retail; see the class comment. FUN_062d2220 / FUN_062d2530. The ctor
    // takes the owning object (CEqObj::create_behavior_interface passes its IObjRW* param,
    // .text:062ac280-062ac287) -- retail has no default ctor.
    explicit IBehaviorManager(IObjRW* owner);
    ~IBehaviorManager();

    // Exported methods (41 exports)
    COMMON_API bool AllowHeadTracking();  // retail: allow_head_tracking
    COMMON_API bool CancelBehavior(CancelRequestType request);  // retail: cancel_behavior
    COMMON_API bool EnableAllManeuvers();  // retail: enable_all_maneuvers
    COMMON_API bool EnableManeuver(int maneuver, bool enable);  // retail: enable_maneuver
    // retail: external_player_evaluate
    COMMON_API EvaluateResult ExternalPlayerEvaluate(int playerIndex);
    COMMON_API bool GetCameraLevelStatus();  // retail: get_camera_level_status
    COMMON_API float GetClosestTrailingShip() const;  // retail: get_closest_trailing_ship
    COMMON_API IDirectiveInfo const* GetCurrentDirective();  // retail: get_current_directive
    COMMON_API IObjRW const* GetDebuggerTarget() const;  // retail: get_debugger_target
    // retail: get_docking_port
    COMMON_API bool GetDockingPort(IObjRW const*& outPort, int& outIndex);
    COMMON_API unsigned GetParentID();  // retail: get_parent_id
    // retail: get_personality
    COMMON_API void GetPersonality(pub::AI::Personality& outPersonality);
    COMMON_API pub::AI::ScanResponse GetScanResponse(Uint type);  // retail: get_scan_response
    // ?get_ship_up_direction@IBehaviorManager@@QAE?BVVector@@XZ -- a const Vector by value.
    COMMON_API const Vector GetShipUpDirection();  // retail: get_ship_up_direction
    COMMON_API IStateGraph const* GetStateGraph();  // retail: get_state_graph
    COMMON_API SystemManager* GetSys();  // retail: get_sys
    COMMON_API bool GetUserTurningInputState();  // retail: get_user_turning_input_state
    COMMON_API bool LockManeuvers(bool lock);  // retail: lock_maneuvers
    COMMON_API void RefreshStateGraph();  // retail: refresh_state_graph
    COMMON_API void ResetCurrentBehaviorDirection();  // retail: reset_current_behavior_direction
    // ?set_camera_mode@IBehaviorManager@@QAEXW4IBehaviorCameraMode@1@@Z -- nested enum.
    enum IBehaviorCameraMode
    {
        CAMERA_MODE_NORMAL = 0,
        CAMERA_MODE_LEVEL = 1
    };

    COMMON_API void SetCameraMode(IBehaviorCameraMode mode);  // retail: set_camera_mode
    // retail: set_content_callback
    COMMON_API void SetContentCallback(pub::AI::CContentCallback* callback);
    // retail: set_current_directive
    COMMON_API bool SetCurrentDirective(IDirectiveInfo const& dir, pub::AI::CBaseOp const* op);
    // retail: set_directive_callback
    COMMON_API void SetDirectiveCallback(pub::AI::CDirectiveCallback* callback);

    // Retail 0x62d3f10 (FUN_062d3f10). Not the mirror-image of
    // set_directive_callback's early-return-on-first-match: this scans and clears
    // *every* matching slot in m_DirectiveCallbacks[5], no early exit. Called from
    // CLaunchAction's real destructor (Common.dll 0x62afec0) to unregister itself
    // before being freed, so a still-registered m_DirectiveCallbacks[] slot can't
    // later dispatch into freed memory.
    void ClearDirectiveCallback(pub::AI::CDirectiveCallback* callback);
    // retail: set_directive_priority
    COMMON_API pub::AI::OpRtype SetDirectivePriority(pub::AI::DirectivePriority priority);
    // retail: set_personality
    COMMON_API void SetPersonality(pub::AI::Personality const& personality);
    COMMON_API void SetShipUpDirection(Vector const& dir);  // retail: set_ship_up_direction
    COMMON_API void SetStateGraph(int graphID, bool force);  // retail: set_state_graph
    COMMON_API void SetTurnSensitivity(float sensitivity);  // retail: set_turn_sensitivity
    // Not an export: internal getter for the value set_turn_sensitivity stores
    // at +0x164 (0x062d4b20, `FLD [ECX+0x164]; RET`).
    // Retail stores 1.0 - clamp(Sensitivity, 0, 0.9), not the raw sensitivity.
    float GetTurnSensitivityFactor() const;
    // Not an export: the owner object, the object m_OwnerWatcher watches (Watchable - 8),
    // or null when nothing is watched. Retail re-reads it before every call and dereferences it
    // without a further test, so nothing is cached.
    IObjRW* OwnerObject() const { return ObjRwFromWatchable(m_OwnerWatcher.Target()); }
    COMMON_API void SetUserTurningInputState(bool state);  // retail: set_user_turning_input_state
    COMMON_API void SubmitCameraUp(Vector const& up);  // retail: submit_camera_up
    // retail: update_current_behavior_afterburner
    COMMON_API void UpdateCurrentBehaviorAfterburner(bool on);
    // retail: update_current_behavior_auto_avoidance
    COMMON_API void UpdateCurrentBehaviorAutoAvoidance(bool on);
    // retail: update_current_behavior_auto_level
    COMMON_API void UpdateCurrentBehaviorAutoLevel(bool on);
    // retail: update_current_behavior_brake_reverse
    COMMON_API void UpdateCurrentBehaviorBrakeReverse(bool on);
    COMMON_API void UpdateCurrentBehaviorCruise(bool on);  // retail: update_current_behavior_cruise
    // retail: update_current_behavior_direction
    COMMON_API void UpdateCurrentBehaviorDirection(Vector const& dir);
    // retail: update_current_behavior_engage_engine
    COMMON_API void UpdateCurrentBehaviorEngageEngine(bool on);
    // retail: update_current_behavior_slide_strafe_burst
    COMMON_API void UpdateCurrentBehaviorSlideStrafeBurst(StrafeDir dir);
    // retail: update_current_behavior_throttle
    COMMON_API void UpdateCurrentBehaviorThrottle(float throttle);
    COMMON_API void UpdateLevelCamera(bool enable);  // retail: update_level_camera

    // Notification / delayed-callback queue (not exported). FUN_062d4450 ->
    // UpdateNotificationQueue; FUN_062d4520 / FUN_062d4750 (the two delayed ops a
    // node's Mode selects) -> QueueNotification / InsertNotification; FUN_062d46f0
    // watcher teardown; FUN_062d4bf0 / FUN_062d4c90 full teardown and FUN_062d4c50 /
    // FUN_062d4d20 single unlink (each pair behaviorally identical).
    void UpdateNotificationQueue(float dt);
    void QueueNotification(IObjRW* target, FormationNotification extra, float duration);
    void InsertNotification(IObjRW* target, FormationNotification extra, float duration);
    void ClearNotificationQueue();

    // FUN_062d2b10 (665 instructions, not exported): the per-tick method -- transition
    // dispatch, docking-target probe, 21-entry re-evaluation and weighted pick, and the
    // m_DirectiveCallbacks[] fan-out.
    void UpdateBehaviorTick(float dt);

    // FUN_062d3420, `RET 0xc`. IBehaviorManager's own
    // behavior-transition primitive, called from ten sites (four of them inside
    // UpdateBehaviorTick). Deactivates the outgoing m_BehaviorDispatchTable entry
    // (Behavior::Slot4, +0x10), activates the incoming one (Behavior::Slot3,
    // +0x0c) and, when directiveArg is non-null, first offers it to the incoming
    // behavior through Behavior::Slot10 (+0x28) whose bool result becomes this
    // method's own return value. Returns false without transitioning when the
    // watched object is the player and the requested behavior is either masked out
    // by m_ManeuverMask or blocked by m_LockManeuversByte; returns true immediately
    // when the requested index is already current and force is clear.
    bool SetCurrentBehavior(int newIndex, bool force, pub::AI::CBaseOp const* directiveArg);

    // The m_DirectiveCallbacks[5] fan-out UpdateBehaviorTick runs at both of its
    // "transition completed" sites (two identical loops, unrolled by five in retail).
    // Not a retail symbol.
    void NotifyDirectiveCallbacks();

    // FUN_062d29a0, `RET 8`, 15 call sites across the behavior family:
    // `MOV [ECX+0x118],param_2; MOV [ECX+0x11c],param_1`. The behavior reports which
    // behavior index finished (CompletedBehavior) and the result word (DirectiveResult) that
    // NotifyDirectiveCallbacks later hands to every DirectiveCallback.
    void SetDirectiveResult(int completedBehavior, pub::AI::DirectiveResult directiveResult);

    // FUN_062d35c0, thiscall, `RET 4`, not exported (retail name unknown). While
    // m_LevelCameraFlag is set and bApply is non-zero: when the watched ship's forward axis
    // (column 2 of get_transform) has |y| < 0.70700073f (DAT_063a033c), m_LevelCameraFlag is
    // dropped for the CheckSystemManagerSteeringGate query and, when that passes,
    // m_ShipUpDirection = (0, 1, 0) and m_ShipUpDirFlag = 0; m_LevelCameraFlag is then set again.
    // Sole caller: FaceIdea::Update (.text:062d707b) for the player ship.
    void RelevelShipUpDirection(bool apply);

    // FUN_062d2ad0, `RET 0x18`, sole caller FleeBehavior::Perform
    // (.text:062c7316). With a content callback (+0x110): tail-jump into its slot 4
    // (+0x10, request_flee_destination) with all six arguments. Without one:
    // Sys->ExternalIface->is_player() (+0xbc) for effect, then false.
    bool RequestFleeDestination(Uint objectID, pub::AI::CContentCallback::FleeReason reason,
                                pub::AI::CContentCallback::FleeDestinationType& outType,
                                Vector& outPosition, Uint& outParam, float& outRadius);

    // FUN_062d29c0, `RET 0x10`. Only while Sys->Targeting.m_AttackState (+0x1434)
    // is nonzero and behaviour 0x11 is current: with a content callback, its slot 0
    // follow_event(all four arguments) and true; without one, Sys->ExternalIface->is_player()
    // for effect. False otherwise. Callers: FollowBehavior::Slot27 (062cd043, 062cd164).
    bool NotifyFollowEvent(Uint objectID1, Uint objectID2,
                           pub::AI::CContentCallback::FollowStatusType status, float distance);

    // FUN_062d2a10, `RET 0x10`. NotifyFollowEvent's twin for behaviours 2 and 7,
    // through slot 1 tether_object_event. Caller: ProximityWatcher::NotifyZoneChange (062c2e28).
    bool NotifyTetherEvent(Uint objectID1, Uint objectID2,
                           pub::AI::CContentCallback::TetherStatusType status, Vector const& position);

    // FUN_062d2a70, `RET 0x14`. The lead-event sibling of NotifyFollowEvent: only while
    // Sys->Targeting.m_AttackState (+0x1434) is nonzero and behaviour 0xe (Guide) is current;
    // with a content callback, its slot 2 lead_object_event(the five arguments) and true;
    // without one, Sys->ExternalIface->is_player() for effect and false. All four callers are
    // in CGuideBehavior::Update (062cf9b3, 062cfa09, 062cfb1f, 062cfba2).
    bool NotifyGuideEvent(unsigned selfID, unsigned watchedID, int eventCode, float clearance,
                          Vector const* point);

    // FUN_062d2830, `RET 4`. Stores objectDB at +0xEC, hands it to every
    // m_BehaviorDispatchTable entry through Behavior slot 2 (+0x08), then to the SystemManager
    // (FUN_062e68e0, SystemManager::SetSharedListHead) and to the PathfindManager
    // (FUN_062db7c0, PathfindManager::SetObjectDB). Callers: CEqObj::connect (.text:062aa1b2,
    // a tail JMP), CEqObj::disconnect (.text:062aa1e3, with 0) and
    // CEqObj::create_behavior_interface (.text:062ac2ab).
    void ConnectObjectDB(IObjDB* objectDB);

    // The one virtual of retail IBehaviorManager: vftable 063a037c holds a single entry,
    // LAB_062d3f90 (`RET 4`), installed by both ctors (.text:062d22bf / 062d2552). Retail
    // name not recovered. The only virtual (no virtual dtor), so the vptr sits at +0x00 as in
    // retail. Not exported: Server.dll reaches it through the vptr (`MOV EDX,[ECX]; CALL
    // [EDX]`).
    // Event->Type selects one of eight cases; Event->Data is a per-case payload block whose
    // offsets are listed on the definition in IBehaviorManager.cpp. Types above 7, and any event
    // while m_CurrentBehaviorIndex == -1, are ignored.
    virtual void OnEvent(BehaviorManagerEvent const* event); // vftable 063a037c +0x00

private:
    void InitNotificationQueue();
    NotificationNode* AllocNotificationNode(NotificationNode* nextIfAny, NotificationNode* prevIfAny);
    NotificationNode* InsertNotificationNodeBefore(NotificationNode* anchor);
    static void ReleaseNotificationWatchers(NotificationNode* node);

    // The steps of UpdateBehaviorTick, in the order the tick runs them.
    // The attack-override timer, fire control on the current target and the in-sights report.
    void UpdateTargeting(float dt);
    // Reports the target to the content callback once it is in sights.
    void ReportTargetInSights(IObjRW* target);
    // Re-dispatches a nonzero m_LastCommandedDirection to the current behavior.
    void ReapplyCommandedDirection();
    // Stores and reports a change of the scan state to the content callback.
    void ReportScanState();
    // Advances m_ReevaluateTimer, m_BehaviorDeltaTime and m_ElapsedTime by dt; returns whether
    // the reevaluation timer wrapped.
    bool AdvanceBehaviorTimers(float dt);
    // Cancels the directive, switches to the default behavior and reports the pending result to
    // the directive callbacks.
    void CompleteDirective();
    // The player's ship: abandons a finished behavior and sets the user-steering and docking
    // port state from the running behavior.
    void UpdatePlayerControlState(int behaviorStatus);
    // The docking target of the formation leader, or null.
    IObjRW* FindLeaderDockTarget();
    // True when the target is within 1000 units of the owner.
    bool IsWithinDockProbeRange(IObjRW* target);
    // Scores the candidates and switches to the chosen behavior.
    void ReevaluateBehavior();
    // Fills m_BehaviorScores and returns the number of eligible candidates.
    int ScoreCandidateBehaviors(bool& foundUnityWeight);
    // The weighted random pick over the first scoreCount scores.
    int DrawWeightedBehavior(int scoreCount);
    // Hands the accumulated delta time to the current behavior when due, then its end-of-tick
    // call.
    void TickCurrentBehavior(bool reevaluate);

public:
    // Layout summary:
    // +0x00: vptr (compiler-generated; one-slot vftable, see OnEvent)
    // +0x04: IStateGraph* m_StateGraph
    // +0x08: SystemManager* Sys
    // +0xB8: m_ManeuverMask (unsigned)
    // +0xBC: m_LockManeuversByte (bool written by lock_maneuvers)
    // +0xC0: m_CurrentBehaviorIndex (int, -1 = none)
    // +0xC4..+0xCF: CurrentDirective storage (IDirectiveInfo copied as 3 dwords)
    // +0xD0: m_ReevaluateTimer (float)
    // +0xD4: m_BehaviorDeltaTime (float)
    // +0xD8: m_BehaviorDirty (byte)
    // +0xDC: m_ElapsedTime (float)
    // +0xF0: m_OwnerWatcher (BaseWatcher)
    // +0xF8: m_ScanState (byte): the attack/scan state UpdateBehaviorTick last reported through
    //        ContentCallback::scan_state_change
    // +0xF9: m_LevelCameraFlag (byte)
    // +0xFC..+0x10F: m_DirectiveCallbacks[5] (5 pointers)
    // +0x110: ContentCallback* ptr
    // +0x114: ContentCallback get_creation_type result
    // +0x120: field used in set_current_directive
    // +0x124/0x128/0x12C: direction reset zeros these
    // +0x130: ShipUpDir flag (byte)
    // +0x134: m_ShipUpDirection (Vector, 12 bytes)
    // +0x140: m_CameraUp (Vector, 12 bytes)
    // +0x150: m_UserTurningInputState (byte)
    // +0x154: m_CameraLevelStatus (int)
    // +0x164: m_TurnSensitivity (float)
    // +0x169: m_DockingPortFlag (byte)
    // +0x16C: m_DockingPortStatus (int)
    // +0x174 .. +0x1C7: m_BehaviorDispatchTable[21] (array of behavior object pointers)
    // +0x1C8: m_CombatAIFlags (byte)

public:
    PathfindManager* GetPathfind() const { return m_Pathfind; }
    int GetCurrentBehaviorIndex() const { return m_CurrentBehaviorIndex; }
    IObjDB* GetObjectDB() const { return m_ObjectDB; }
    BaseWatcher const& GetOwnerWatcher() const { return m_OwnerWatcher; }
    pub::AI::CContentCallback* GetContentCbPtr() const { return m_ContentCbPtr; }
    unsigned GetContentCbCreationType() const { return m_ContentCbCreationType; }
    unsigned char GetAllowUserSteering() const { return m_AllowUserSteering; }
    DockingPortStatus GetDockingPortStatus() const { return m_DockingPortStatus; }
    CBehavior* const* GetBehaviorDispatchTable() const { return m_BehaviorDispatchTable; }

private:
    // Member offsets in the comments are the original's; the port leaves out the unused members noted below.
    // +0x00 is the compiler's vptr (virtual Slot00 above), matching retail's vftable 063a037c.
    IStateGraph* m_StateGraph;            // +0x04
    SystemManager* m_Sys;                 // +0x08
    // +0x0C: the owned PathfindManager (PathfindManager.h). The ctor allocates it
    // (.text:062d2327-062d2369: operator_new(0x580) + FUN_062db3b0(this)), the dtor deletes it
    // (.text:062d2573-062d25c4); UpdateBehaviorTick ticks it through FUN_062dd760, and
    // Server.dll's pub::AI::SubmitState calls its user-zone exports through this word.
    PathfindManager* m_Pathfind;          // +0x0C
    // +0x10 .. +0xB7: the behavior-scoring scratch table UpdateBehaviorTick's re-evaluation
    // fills (`EBX = this+0x10`, 8-byte stride, 21 entries; 0x10 + 21*8 == m_ManeuverMask's
    // +0xB8). Rewritten each pass; the cursor's final position gives the count.
    BehaviorScore m_BehaviorScores[21];   // +0x10 .. +0xB7
    unsigned m_ManeuverMask;              // +0xB8
    unsigned char m_LockManeuversByte;    // +0xBC
    int m_CurrentBehaviorIndex;           // +0xC0
    IDirectiveInfo m_DirectiveStorage;    // +0xC4 .. +0xCF (IDirectiveInfo copy)
    // Timer trio of UpdateBehaviorTick's dispatch: m_ReevaluateTimer accumulates Dt and wraps
    // via fmodf(Timer, 3.0f) (DAT_063a0340) once it reaches 3.0f (`TEST AH,0x1`, i.e. >=,
    // unlike m_AttackOverrideTimer's strict >), and is reset to 0 whenever
    // m_CurrentBehaviorIndex == 6. m_BehaviorDeltaTime and m_ElapsedTime accumulate Dt; the
    // dispatch tail also reads and resets m_BehaviorDeltaTime.
    float m_ReevaluateTimer;               // +0xD0
    float m_BehaviorDeltaTime;               // +0xD4
    unsigned char m_BehaviorDirty;        // +0xD8
    // The original has 3 bytes of alignment here (+0xD9) that nothing writes or reads.
    float m_ElapsedTime;               // +0xDC
    // Timer pair gating UpdateBehaviorTick's periodic UpdateAttackTargetOverride: the
    // timer accumulates Dt (FADD [this+0xe0]); once past m_AttackOverridePeriod (FCOMP
    // [this+0xe4]) it is wrapped via fmodf and Sys->Targeting.UpdateAttackTargetOverride()
    // fires. m_AttackOverridePeriod is written only by the ctor FUN_062d2220 (1.0f at
    // .text:062d2261 / 062d242c / 062d2466); UpdateBehaviorTick (062d2bdd / 062d2bee) reads it.
    float m_AttackOverrideTimer;          // +0xE0
    float m_AttackOverridePeriod;         // +0xE4
    // +0xE8: the id of the last target reported through m_ContentCbPtr->ship_in_sights_event
    // (slot +0x0C). UpdateBehaviorTick (.text:062d2ca3-062d2ccd) compares the current
    // target's get_id() against it, stores and reports on change, and zeroes it whenever the
    // in-sights test fails. Zeroed by the ctor (.text:062d24f6).
    unsigned int m_InSightsTargetID;      // +0xE8
    // +0xEC: the object database the owner is connected to. Zeroed by the ctor
    // (.text:062d22e9); written only by ConnectObjectDB (FUN_062d2830,
    // .text:062d2840), which CEqObj::connect / disconnect / create_behavior_interface call
    // with the owner's CSimple+0xAC ObjectDb (or 0 on disconnect).
    IObjDB* m_ObjectDB;                   // +0xEC
    // +0xF0: watches the owning object (its Watchable sub-object, Owner + 8). The ctor binds it;
    // its destructor unlinks this manager from the owner's chain.
    BaseWatcher m_OwnerWatcher;
    // Reconciled "content-callback active" style flag: recomputed every tick as
    // (Sys+0x1434 [SystemManager::Targeting.m_AttackState, TargetManager+0x08,
    // ctor 0x062ed570] == 2) && (m_CurrentBehaviorIndex == 2) &&
    // (m_DirectiveStorage's first dword == 0 || m_DirectiveStorage's second
    // dword == 1); only when the recomputed value differs from the stored
    // byte here does UpdateBehaviorTick store it and fire a notify through
    // m_ContentCbPtr's own vtable slot 0x18. Real semantic name not recovered.
    unsigned char m_ScanState;            // +0xF8
    unsigned char m_LevelCameraFlag;      // +0xF9
    // The original has 2 bytes of alignment here (+0xFA) that nothing writes or reads.
    pub::AI::CDirectiveCallback* m_DirectiveCallbacks[5]; // +0xFC .. +0x10F
    pub::AI::CContentCallback* m_ContentCbPtr;   // +0x110
    unsigned m_ContentCbCreationType;     // +0x114
    // +0x118/+0x11C: the two-word "directive result" payload UpdateBehaviorTick's dispatch
    // tail hands to every registered m_DirectiveCallbacks[] entry (`PUSH [this+0x118]; PUSH
    // [this+0x11C]; CALL [*Cb]`: m_PendingCompletedBehavior is the callback's first parameter).
    // Written as literals at .text:062d2ea9 / 062d3244 and by SetDirectiveResult
    // (FUN_062d29a0, 15 callers), e.g. (0x14, 0) DelayBehavior .text:062d0b14, (2, 0)
    // GotoBehavior 062fddf2, (0xe, 1) GuideBehavior 062cf56a. m_PendingCompletedBehavior holds
    // the finished behavior index, the current directive's third dword, or -1 (the reset the
    // tail leaves). Further +0x118 stores: the ctor FUN_062d2220 (.text:062d2332, ESI = this)
    // and OnEvent (.text:062d4193, on the same ESI as its +0x170 store at 062d42cb).
    pub::AI::DirectiveResult m_PendingDirectiveResult;  // +0x118
    int m_PendingCompletedBehavior;                       // +0x11C
    unsigned m_DefaultBehaviorIndex;                  // +0x120
    // Last direction vector passed to update_current_behavior_direction (or zeroed by
    // reset_current_behavior_direction) -- 0x062d3690 / 0x062d3b10.
    Vector m_LastCommandedDirection;      // +0x124 .. +0x12F
    unsigned char m_ShipUpDirFlag;        // +0x130
    Vector m_ShipUpDirection;            // +0x134
    Vector m_CameraUp;                   // +0x140
    // The original has 4 bytes here (+0x14C) that the constructor zeroes; nothing reads them.
    unsigned char m_UserTurningInputState; // +0x150
    IBehaviorCameraMode m_CameraLevelStatus; // +0x154
    // Notification queue (see NotificationNode), a VC6 std::list: the allocator byte at +0x158
    // (stored by the ctor, 062d2282), the head at +0x15C and the size at +0x160. The queue
    // functions pass +0x158 as the list (erase 062d4c50 from 062d2692, _Buynode 062d4cf0 from
    // 062d4846); the byte itself is never read.
    unsigned char m_NotificationQueueAllocator; // +0x158
    NotificationNode* m_NotificationQueueHead; // +0x15C  circular-list sentinel (self-referencing when empty)
    int m_NotificationCount;              // +0x160
    float m_TurnSensitivity;              // +0x164
    unsigned char m_AllowUserSteering;   // +0x168
    unsigned char m_DockingPortFlag;      // +0x169
    // The original has 2 bytes of alignment here (+0x16A) that nothing writes or reads.
    DockingPortStatus m_DockingPortStatus; // +0x16C
    // Nonzero skips UpdateBehaviorTick (`TEST AL,AL; JNZ <early-return>`, read at 062d2b2d).
    // The ctor zeroes it (062d22c5); OnEvent case 7 sets 1 (.text:062d42cb) when the event
    // names the ship itself.
    unsigned char m_TickSuppressedFlag;   // +0x170
    // The original has 3 bytes of alignment here (+0x171) that nothing writes or reads.
    // +0x174 .. +0x1C7: the behavior dispatch table, indexed by m_CurrentBehaviorIndex.
    // 21 entries: UpdateBehaviorTick's loop walks 0x15 entries from +0x174 and indexes the
    // state graph's 21x21 transition matrix; the ctor FUN_062d2220 fills i = 0..0x14; and
    // +0x174 + 21*4 == m_CombatAIFlags. Reads of +0x190 / +0x19C are entries 7 / 10 with the index
    // constant-folded (guarded by m_CurrentBehaviorIndex == 7 / 0xa).
    CBehavior* m_BehaviorDispatchTable[21]; // +0x174 .. +0x1C7
    unsigned char m_CombatAIFlags;        // +0x1C8 CombatAIFlags bits
    struct LayoutCheck;
};

struct IBehaviorManager::LayoutCheck
{
    static_assert(offsetof(IBehaviorManager, m_InSightsTargetID) == 0xE8, "IBehaviorManager+0xE8 InSightsTargetId");
    // m_BehaviorScores extent: the array is pinned at both ends.
    static_assert(offsetof(IBehaviorManager, m_BehaviorScores) == 0x10,
                  "IBehaviorManager+0x10 BehaviorScores");
    static_assert(offsetof(IBehaviorManager, m_ManeuverMask) == 0xB8,
                  "IBehaviorManager+0xB8 ManeuverMask -- pins BehaviorScores[21]'s end");
    static_assert(offsetof(IBehaviorManager, m_PendingDirectiveResult) == 0x118,
                  "IBehaviorManager+0x118 PendingDirectiveResult");
    static_assert(offsetof(IBehaviorManager, m_PendingCompletedBehavior) == 0x11C,
                  "IBehaviorManager+0x11C PendingCompletedBehavior");
    static_assert(offsetof(IBehaviorManager, m_ObjectDB) == 0xEC,
                  "IBehaviorManager+0xEC ObjectDb");
    static_assert(offsetof(IBehaviorManager, m_OwnerWatcher) == 0xF0,
                  "IBehaviorManager+0xF0 OwnerWatcher");
    static_assert(offsetof(IBehaviorManager, m_ScanState) == 0xF8,
                  "IBehaviorManager+0xF8 ScanState -- pins OwnerWatcher's end");

    static_assert(offsetof(IBehaviorManager, m_AttackOverrideTimer) == 0xE0,
                  "IBehaviorManager+0xE0 AttackOverrideTimer");
    static_assert(offsetof(IBehaviorManager, m_AttackOverridePeriod) == 0xE4,
                  "IBehaviorManager+0xE4 AttackOverridePeriod");
    static_assert(offsetof(IBehaviorManager, m_DirectiveStorage) == 0xC4,
                  "IBehaviorManager+0xC4 DirectiveStorage");
    static_assert(offsetof(IBehaviorManager, m_ReevaluateTimer) == 0xD0,
                  "IBehaviorManager+0xD0 BehaviorTimerA");
    static_assert(offsetof(IBehaviorManager, m_BehaviorDeltaTime) == 0xD4,
                  "IBehaviorManager+0xD4 BehaviorTimerB");
    static_assert(offsetof(IBehaviorManager, m_BehaviorDirty) == 0xD8,
                  "IBehaviorManager+0xD8 BehaviorDirty");
    static_assert(offsetof(IBehaviorManager, m_ElapsedTime) == 0xDC,
                  "IBehaviorManager+0xDC BehaviorTimerC");
    static_assert(offsetof(IBehaviorManager, m_ScanState) == 0xF8,
                  "IBehaviorManager+0xF8 bScanState");
};

// ============================================================================
// BehaviorTypes — static lookup table for behavior IDs/names
// ============================================================================

// ?get_behavior_id@BehaviorTypes@@YAHPBD@Z and ?get_behavior_name@BehaviorTypes@@YAPBDH@Z --
// YA, so free functions in a NAMESPACE, not statics on a class.
namespace BehaviorTypes
{
    COMMON_API int __cdecl GetBehaviorID(char const* name);  // retail: get_behavior_id
    COMMON_API char const* __cdecl GetBehaviorName(int id);  // retail: get_behavior_name
}

// The behavior type ids get_behavior_id / get_behavior_name, IBehaviorManager::get_behavior_id
// and pub::AI::get_behavior_id deal in: the order of the behavior registry (the
// TBehaviorTypeDesc statics of BehaviorTypes.cpp, ctors 062d0bb0 .. 062d15b0).
enum BehaviorTypeID
{
    BEHAVIOR_NONE = -1,  // "BEHAVIOR_ID_NONE": no current behavior, or an unknown name
    BEHAVIOR_NULL = 0,
    BEHAVIOR_BUZZ = 1,
    BEHAVIOR_GOTO = 2,
    BEHAVIOR_TRAIL = 3,
    BEHAVIOR_FLEE = 4,
    BEHAVIOR_EVADE = 5,
    BEHAVIOR_IDLE = 6,
    BEHAVIOR_DOCK = 7,
    BEHAVIOR_LAUNCH = 8,
    BEHAVIOR_INSTANT_TRADE_LANE = 9,
    BEHAVIOR_FORMATION = 10,
    BEHAVIOR_LARGE_SHIP = 11,
    BEHAVIOR_CRUISE = 12,
    BEHAVIOR_STRAFE = 13,
    BEHAVIOR_GUIDE = 14,
    BEHAVIOR_FACE = 15,
    BEHAVIOR_LOOT = 16,
    BEHAVIOR_FOLLOW = 17,
    BEHAVIOR_DRASTIC_EVADE = 18,
    BEHAVIOR_FREE_FLIGHT = 19,
    BEHAVIOR_DELAY = 20,
};
