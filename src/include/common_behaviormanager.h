// IBehaviorManager, the AI behavior control interface of a ship, with its notification queue
// nodes, event records and score records, and the BehaviorTypes lookups and type ids.
//
// Implemented in AI/common_behaviormanager.cpp and AI/common_behaviortypes.cpp. SystemManager
// (common_systemmanager.h) is its AI core.
//
// Retail: Common.dll, class IBehaviorManager.

#pragma once

#include "common_exports.h"
#include "common_iface.h"
#include "common_strafedir.h"

#include <cstddef>

class SystemManager;
class PathfindManager; // common_pathfind.h -- IBehaviorManager+0x0C
class Behavior;
COMMON_API Behavior* __cdecl CREATE_BEHAVIOR(int TypeId);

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
class Behavior;   // common_behavior.h -- what the dispatch table holds

COMMON_API IBehaviorManager* __cdecl GetBehaviorManager(IObjRW* Obj);

// ----------------------------------------------------------------------------
// NotificationNode — intrusive doubly-linked node for IBehaviorManager's
// notification / delayed-callback queue.
//
// The queue root is at IBehaviorManager+0x158 (Pad158/NotificationQueueHead/
// NotificationCount). Node shape from FUN_062d4d60 (payload copy), FUN_062d46f0
// (watcher teardown) and FUN_062d4450 (per-tick walk/expiry):
//   - operator_new(0x24) at every allocation site (FUN_062d4cf0, and an inline
//     duplicate inside FUN_062d4520) -- sizeof 0x24 (36 bytes).
//   - +0x00/+0x04 Next/Prev: standard circular doubly-linked list, confirmed by
//     the insert-before-anchor sequence in FUN_062d4cf0/FUN_062d4520 (new.next=
//     anchor; new.prev=anchor.prev; anchor.prev=new; oldPrev.next=new) and the
//     matching unlink sequence in FUN_062d4c50/FUN_062d4d20 (prev.next=next;
//     next.prev=prev).
//   - +0x08 Mode: read by FUN_062d4450's expiry dispatch (CMP/DEC/JNZ against
//     0 and 1) to pick which of the two delayed ops re-fires; written as a
//     literal 0 by FUN_062d4520's own insert (QueueNotification) and literal 1
//     by FUN_062d4750's own insert (InsertNotification) -- i.e. each op tags
//     its own queued node so the SAME op re-enters on expiry.
//   - +0x0C/+0x14 WatcherA/WatcherB: two BaseWatchers, zeroed then optionally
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
struct NotificationNode
{
    NotificationNode* Next;     // +0x00  intrusive list link
    NotificationNode* Prev;     // +0x04  intrusive list link
    unsigned Mode;               // +0x08  0 -> re-fire QueueNotification, 1 -> re-fire InsertNotification
    BaseWatcher WatcherA;         // +0x0C .. +0x13
    BaseWatcher WatcherB;         // +0x14 .. +0x1B
    unsigned Extra;             // +0x1C  Extra (notification code), forwarded verbatim (see notes above)
    float Timer;                  // +0x20  countdown; <= 0.0f fires Mode's op and retires the node
};

static_assert(offsetof(NotificationNode, Prev) == 0x04, "NotificationNode+0x04 Prev");
static_assert(offsetof(NotificationNode, Mode) == 0x08, "NotificationNode+0x08 Mode");
static_assert(offsetof(NotificationNode, WatcherA) == 0x0C, "NotificationNode+0x0C WatcherA");
static_assert(offsetof(NotificationNode, WatcherB) == 0x14, "NotificationNode+0x14 WatcherB");
static_assert(offsetof(NotificationNode, Extra) == 0x1C, "NotificationNode+0x1C Extra");
static_assert(offsetof(NotificationNode, Timer) == 0x20, "NotificationNode+0x20 Timer");
static_assert(sizeof(NotificationNode) == 0x24, "NotificationNode sizeof 0x24");

// One entry of IBehaviorManager's inline behavior-scoring scratch table (IBehaviorManager+0x10,
// 21 entries), from UpdateBehaviorTick's re-evaluation pass (FUN_062d2b10): retail writes the
// pair with `FST [EBP]` / `MOV [EBP+4],EDI` on a cursor stepping by 8, and reads it back with
// `FLD [EBX+ECX*8]` / `MOV EDX,[EBX+ECX*8+4]` -- a float followed by the int behavior index it
// came from. Weight is the candidate's transition weight for this tick (see the scoring block in
// common_behaviormanager.cpp for how it is derived), BehaviorIndex the index into BehaviorDispatchTable
// that produced it.
struct BehaviorScore
{
    float Weight;       // +0x00
    int BehaviorIndex;  // +0x04
};
static_assert(sizeof(BehaviorScore) == 0x08, "BehaviorScore sizeof 0x08");

// EXPORTS: member-level. Retail exports exactly the 41 methods marked COMMON_API below and
// nothing else of this class -- no constructor, destructor, operator= or ??_7 -- so the class
// itself carries no export macro; the non-exported members are retail-internal functions.
// The argument of IBehaviorManager::Slot00 (LAB_062d3f90): the dispatcher reads
// `[arg]` as the case selector (.text:062d3fab) and `[arg+4]` as the case's payload pointer
// (.text:062d3fc0 / 062d41a8 / 062d4271 ...), and hands the whole block unchanged to the
// current behavior's Slot22 (.text:062d40e9 / 062d41fa). Retail struct name not recovered.
struct FBehaviorManagerEvent
{
    // The values of Type, from IBehaviorManager::OnEvent's cases and the producers' payloads.
    enum EType
    {
        kEventDamageTaken = 0,       // FBehaviorDamageEvent: Server's apply_*_entry
        kEventMunitionHit = 1,       // FMunitionImpact, EqObj::munition_hit; OnEvent ignores it
        kEventSetManeuver = 2,       // XSetManeuver: completes a directive whose target is its Flag
        kEventObjectLeftSystem = 3,  // FBehaviorLeftSystemEvent: StarSystem::remove_object
        kEventTradelane = 4,         // FBehaviorTradelaneEvent
        kEventDockRequest = 5,       // FBehaviorDockRequestEvent: pub::SpaceObj::Dock
        kEventMissileLaunched = 6,   // FBehaviorMissileLaunchedEvent: appended to the system manager's timer list
        kEventObjectDying = 7,       // {ObjectId}, sent when its death fuse is lit: the owner itself resets to its default behavior, a formation leader is suppressed
    };
    int Type;          // +0x00 -- 0..7
    void* Data;        // +0x04 -- per-case payload
};

// The case-4 payload of IBehaviorManager::Slot00 (Common .text:062d41a5 .. 062d41fb reads
// byte +0, byte +2, dwords +4 / +0xc / +0x10 / +0x14). Built by Server.dll's
// StarSystem::notify_go_tradelane (FUN_06d0df40, .text:06d0e069 .. 06d0e0a7: +0 = 1,
// +1 = 0, +2 = bFastExit, +4 = Speed, +8 = 0, +0xc = ship, +0x10 = entrance, +0x14 = exit)
// and notify_stop_tradelane (FUN_06d0e120, .text:06d0e244 .. 06d0e27d: +0/+1/+2 = 0,
// +4 = 0, +8 = 0, +0xc = ship, +0x10 = entrance, +0x14 = 0). +3 is never written.
// Retail struct name not recovered.
struct FBehaviorTradelaneEvent
{
    // +0x00 -- 1 entering a lane (notify_go_tradelane), 0 leaving it (notify_stop_tradelane);
    // BaseFollowerBehavior::Slot22 (062cbecb..062cbf62) treats 0 as "left the lane".
    unsigned char bEnteringLane;
    // +0x01 -- 0 at both Server sites; 1 only from CShip::request_exit_tradelane (062b191c),
    // which sends it to the followers: a follower whose leader it names then requests its own
    // exit (062cbecb..062cbf3b).
    unsigned char bExitRequested;
    unsigned char bFastExit;    // +0x02
    unsigned char Pad03;        // +0x03 -- never written
    float Speed;                // +0x04
    unsigned int Field_0x08;    // +0x08 always 0 (Server sites, CShip::request_exit_tradelane, the client's two
                                // builders); no reader
    unsigned int ShipId;        // +0x0c
    unsigned int EntranceId;    // +0x10
    unsigned int ExitId;        // +0x14
};
static_assert(sizeof(FBehaviorTradelaneEvent) == 0x18, "FBehaviorTradelaneEvent size");

// The case-0 payload of IBehaviorManager::Slot00 ("this object took damage"). Common's
// case 0 (FUN_062e86d0, SystemManagerTimerTable::AccumulateTimerLevel) reads +0x08 / +0x14 / +0x18.
// Built by Server.dll's EqObj::apply_root_entry (.text:06ceb61b .. 06ceb66c),
// apply_equip_entry, apply_group_entry and apply_power_entry: nine dwords copied from
// the controller event 0xd record, whose own order starts with the object id. Retail
// struct name not recovered.
struct FBehaviorDamageEvent
{
    unsigned int SystemId;            // +0x00
    unsigned int InflictorId;         // +0x04 -- DamageList+0x14
    unsigned int ObjId;               // +0x08 -- the damaged object's get_id()
    EEquipType EquipType;             // +0x0c
    Archetype::CollisionGroup::EGroupType CollisionGroupType;  // +0x10
    int Cause;                        // +0x14 -- DamageList+0x10
    float Damage;                     // +0x18 -- hit points before - after
    float RelativeDamage;             // +0x1c
    float RelativeHealth;             // +0x20
};
static_assert(sizeof(FBehaviorDamageEvent) == 0x24, "FBehaviorDamageEvent size");

// The case-3 payload of IBehaviorManager::Slot00 ("a ship left the system"). Common's case 3
// reads +0x08 (compared with the own and the leader's id), +0x04 (tested
// against OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE) and +0x00 (SetLeaderExitGateId);
// DockBehavior's Slot22 (LAB_062c54b0) reads +0x08. Built as three dwords by Server.dll's
// StarSystem (dock id, the dock's get_type, ship id), GameObject (0, 0, ship id) and by
// Freelancer.exe for the player's jump (gate id, the gate's get_type, ship id). Retail struct
// name not recovered.
struct FBehaviorLeftSystemEvent
{
    unsigned int GateId;    // +0x00 -- the dock / gate the ship left through, 0 if none
    unsigned int GateType;  // +0x04 -- its get_type() object-type bits
    unsigned int ShipId;    // +0x08 -- the ship that left
};
static_assert(offsetof(FBehaviorLeftSystemEvent, GateType) == 0x04, "FBehaviorLeftSystemEvent::GateType offset");
static_assert(offsetof(FBehaviorLeftSystemEvent, ShipId) == 0x08, "FBehaviorLeftSystemEvent::ShipId offset");
static_assert(sizeof(FBehaviorLeftSystemEvent) == 0x0c, "FBehaviorLeftSystemEvent size");

// The case-5 payload of IBehaviorManager::Slot00 (a dock request). Common's case 5 reads
// +0x08 (compared with the current leader's id), +0x04 & 0x120, +0x00 and byte +0x0c
// (SetLeaderDockTargetId). Built by Server.dll's pub::SpaceObj::Dock (memset of 0x10 bytes, then
// ShipId, TargetId, the target's get_type and dock_port != -1). Retail struct name not
// recovered.
struct FBehaviorDockRequestEvent
{
    unsigned int TargetId;    // +0x00 -- the dock target
    unsigned int TargetType;  // +0x04 -- the target's get_type() object-type bits
    unsigned int ShipId;      // +0x08 -- the docking ship
    unsigned char bHasPort;   // +0x0c -- a dock port was named (dock_port != -1)
    unsigned char Pad0d[3];
};
static_assert(offsetof(FBehaviorDockRequestEvent, TargetType) == 0x04, "FBehaviorDockRequestEvent::TargetType offset");
static_assert(offsetof(FBehaviorDockRequestEvent, ShipId) == 0x08, "FBehaviorDockRequestEvent::ShipId offset");
static_assert(offsetof(FBehaviorDockRequestEvent, bHasPort) == 0x0c, "FBehaviorDockRequestEvent::bHasPort offset");
static_assert(sizeof(FBehaviorDockRequestEvent) == 0x10, "FBehaviorDockRequestEvent size");

// The case-6 payload of IBehaviorManager::Slot00 (a guided missile was fired at this ship),
// handed to SystemManagerTimerTable::AppendTimerListEntry (FUN_062e8720), which looks the
// missile up by MissileId. Built as two dwords by Server.dll's StarSystem::create_guided.
// Retail struct name not recovered.
struct FBehaviorMissileLaunchedEvent
{
    unsigned int OwnerId;    // +0x00 -- the ship that fired it
    unsigned int MissileId;  // +0x04
};
static_assert(offsetof(FBehaviorMissileLaunchedEvent, MissileId) == 0x04, "FBehaviorMissileLaunchedEvent::MissileId offset");
static_assert(sizeof(FBehaviorMissileLaunchedEvent) == 0x08, "FBehaviorMissileLaunchedEvent size");

class IBehaviorManager
{
public:
    // Not exported by retail; see the class comment. FUN_062d2220 / FUN_062d2530. The ctor
    // takes the owning object (CEqObj::create_behavior_interface passes its IObjRW* param,
    // .text:062ac280-062ac287) -- retail has no default ctor.
    explicit IBehaviorManager(IObjRW* Owner);
    ~IBehaviorManager();

    // Exported methods (41 exports)
    COMMON_API bool allow_head_tracking();
    COMMON_API bool cancel_behavior(CancelRequestType Request);
    COMMON_API bool enable_all_maneuvers();
    COMMON_API bool enable_maneuver(int Maneuver, bool bEnable);
    COMMON_API EvaluateResult external_player_evaluate(int PlayerIndex);
    COMMON_API bool get_camera_level_status();
    COMMON_API float get_closest_trailing_ship() const;
    COMMON_API IDirectiveInfo const* get_current_directive();
    COMMON_API IObjRW const* get_debugger_target() const;
    COMMON_API bool get_docking_port(IObjRW const*& OutPort, int& OutIndex);
    COMMON_API unsigned get_parent_id();
    COMMON_API void get_personality(pub::AI::Personality& OutPersonality);
    COMMON_API pub::AI::ScanResponse get_scan_response(uint Type);
    // ?get_ship_up_direction@IBehaviorManager@@QAE?BVVector@@XZ -- a const Vector by value.
    COMMON_API const Vector get_ship_up_direction();
    COMMON_API IStateGraph const* get_state_graph();
    COMMON_API SystemManager* get_sys();
    COMMON_API bool get_user_turning_input_state();
    COMMON_API bool lock_maneuvers(bool bLock);
    COMMON_API void refresh_state_graph();
    COMMON_API void reset_current_behavior_direction();
    // ?set_camera_mode@IBehaviorManager@@QAEXW4IBehaviorCameraMode@1@@Z -- nested enum.
    enum IBehaviorCameraMode
    {
        CameraModeNormal = 0,
        CameraModeLevel = 1
    };

    COMMON_API void set_camera_mode(IBehaviorCameraMode Mode);
    COMMON_API void set_content_callback(pub::AI::ContentCallback* Callback);
    COMMON_API bool set_current_directive(IDirectiveInfo const& Dir, pub::AI::BaseOp const* Op);
    COMMON_API void set_directive_callback(pub::AI::DirectiveCallback* Callback);

    // Retail 0x62d3f10 (FUN_062d3f10). Not the mirror-image of
    // set_directive_callback's early-return-on-first-match: this scans and clears
    // *every* matching slot in DirectiveCallbacks[5], no early exit. Called from
    // LaunchAction's real destructor (Common.dll 0x62afec0) to unregister itself
    // before being freed, so a still-registered DirectiveCallbacks[] slot can't
    // later dispatch into freed memory.
    void clear_directive_callback(pub::AI::DirectiveCallback* Callback);
    COMMON_API pub::AI::OP_RTYPE set_directive_priority(pub::AI::DirectivePriority Priority);
    COMMON_API void set_personality(pub::AI::Personality const& Personality);
    COMMON_API void set_ship_up_direction(Vector const& Dir);
    COMMON_API void set_state_graph(int GraphId, bool bForce);
    COMMON_API void set_turn_sensitivity(float Sensitivity);
    // Not an export: internal getter for the value set_turn_sensitivity stores
    // at +0x164 (0x062d4b20, `FLD [ECX+0x164]; RET`).
    // Retail stores 1.0 - clamp(Sensitivity, 0, 0.9), not the raw sensitivity.
    float get_turn_sensitivity_factor() const;
    COMMON_API void set_user_turning_input_state(bool bState);
    COMMON_API void submit_camera_up(Vector const& Up);
    COMMON_API void update_current_behavior_afterburner(bool bOn);
    COMMON_API void update_current_behavior_auto_avoidance(bool bOn);
    COMMON_API void update_current_behavior_auto_level(bool bOn);
    COMMON_API void update_current_behavior_brake_reverse(bool bOn);
    COMMON_API void update_current_behavior_cruise(bool bOn);
    COMMON_API void update_current_behavior_direction(Vector const& Dir);
    COMMON_API void update_current_behavior_engage_engine(bool bOn);
    COMMON_API void update_current_behavior_slide_strafe_burst(StrafeDir Dir);
    COMMON_API void update_current_behavior_throttle(float Throttle);
    COMMON_API void update_level_camera(bool bEnable);

    // Notification / delayed-callback queue (not exported). FUN_062d4450 ->
    // UpdateNotificationQueue; FUN_062d4520 / FUN_062d4750 (the two delayed ops a
    // node's Mode selects) -> QueueNotification / InsertNotification; FUN_062d46f0
    // watcher teardown; FUN_062d4bf0 / FUN_062d4c90 full teardown and FUN_062d4c50 /
    // FUN_062d4d20 single unlink (each pair behaviorally identical).
    void UpdateNotificationQueue(float Dt);
    void QueueNotification(IObjRW* Target, unsigned Extra, float Duration);
    void InsertNotification(IObjRW* Target, unsigned Extra, float Duration);
    void ClearNotificationQueue();

    // FUN_062d2b10 (665 instructions, not exported): the per-tick method -- transition
    // dispatch, docking-target probe, 21-entry re-evaluation and weighted pick, and the
    // DirectiveCallbacks[] fan-out.
    void UpdateBehaviorTick(float Dt);

    // FUN_062d3420, `RET 0xc`. IBehaviorManager's own
    // behavior-transition primitive, called from ten sites (four of them inside
    // UpdateBehaviorTick). Deactivates the outgoing BehaviorDispatchTable entry
    // (Behavior::Slot4, +0x10), activates the incoming one (Behavior::Slot3,
    // +0x0c) and, when DirectiveArg is non-null, first offers it to the incoming
    // behavior through Behavior::Slot10 (+0x28) whose bool result becomes this
    // method's own return value. Returns false without transitioning when the
    // watched object is the player and the requested behavior is either masked out
    // by ManeuverMask or blocked by LockManeuversByte; returns true immediately
    // when the requested index is already current and bForce is clear.
    bool SetCurrentBehavior(int NewIndex, bool bForce, void* DirectiveArg);

    // The DirectiveCallbacks[5] fan-out UpdateBehaviorTick runs at both of its
    // "transition completed" sites (two identical loops, unrolled by five in retail).
    // Not a retail symbol.
    void NotifyDirectiveCallbacks();

    // FUN_062d29a0, `RET 8`, 15 call sites across the behavior family:
    // `MOV [ECX+0x118],param_2; MOV [ECX+0x11c],param_1`. The behavior reports which
    // behavior index finished (CompletedBehavior) and the result word (DirectiveResult) that
    // NotifyDirectiveCallbacks later hands to every DirectiveCallback.
    void SetDirectiveResult(int CompletedBehavior, int DirectiveResult);

    // FUN_062d35c0, thiscall, `RET 4`, not exported (retail name unknown). While
    // LevelCameraFlag is set and bApply is non-zero: when the watched ship's forward axis
    // (column 2 of get_transform) has |y| < 0.70700073f (DAT_063a033c), LevelCameraFlag is
    // dropped for the CheckSystemManagerSteeringGate query and, when that passes,
    // ShipUpDirection = (0, 1, 0) and ShipUpDirFlag = 0; LevelCameraFlag is then set again.
    // Sole caller: FaceIdea::Update (.text:062d707b) for the player ship.
    void RelevelShipUpDirection(bool bApply);

    // FUN_062d2ad0, `RET 0x18`, sole caller FleeBehavior::Perform
    // (.text:062c7316). With a content callback (+0x110): tail-jump into its slot 4
    // (+0x10, request_flee_destination) with all six arguments. Without one:
    // Sys->ExternalIface->is_player() (+0xbc) for effect, then false.
    bool RequestFleeDestination(uint ObjectId, pub::AI::ContentCallback::FleeReason Reason,
                                pub::AI::ContentCallback::FleeDestinationType& OutType,
                                Vector& OutPosition, uint& OutParam, float& OutRadius);

    // FUN_062d29c0, `RET 0x10`. Only while Sys->Targeting.AttackState (+0x1434)
    // is nonzero and behaviour 0x11 is current: with a content callback, its slot 0
    // follow_event(all four arguments) and true; without one, Sys->ExternalIface->is_player()
    // for effect. False otherwise. Callers: FollowBehavior::Slot27 (062cd043, 062cd164).
    bool NotifyFollowEvent(uint ObjectId1, uint ObjectId2,
                           pub::AI::ContentCallback::FollowStatusType Status, float Distance);

    // FUN_062d2a10, `RET 0x10`. NotifyFollowEvent's twin for behaviours 2 and 7,
    // through slot 1 tether_object_event. Caller: ProxWatcherNotifyZoneChange (062c2e28).
    bool NotifyTetherEvent(uint ObjectId1, uint ObjectId2,
                           pub::AI::ContentCallback::TetherStatusType Status, Vector const& Position);

    // The one virtual of retail IBehaviorManager: vftable 063a037c holds a single entry,
    // LAB_062d3f90 (`RET 4`), installed by both ctors (.text:062d22bf / 062d2552). Retail
    // name not recovered. The only virtual (no virtual dtor), so the vptr sits at +0x00 as in
    // retail. Not exported: Server.dll reaches it through the vptr (`MOV EDX,[ECX]; CALL
    // [EDX]`).
    // Event->Type selects one of eight cases; Event->Data is a per-case payload block whose
    // offsets are listed on the definition in common_behaviormanager.cpp. Types above 7, and any event
    // while CurrentBehaviorIndex == -1, are ignored.
    virtual void OnEvent(FBehaviorManagerEvent const* Event); // vftable 063a037c +0x00

private:
    void InitNotificationQueue();
    NotificationNode* AllocNotificationNode(NotificationNode* NextIfAny, NotificationNode* PrevIfAny);
    NotificationNode* InsertNotificationNodeBefore(NotificationNode* Anchor);
    static void ReleaseNotificationWatchers(NotificationNode* Node);

public:
    // Layout summary:
    // +0x00: vptr (compiler-generated; one-slot vftable, see OnEvent)
    // +0x04: IStateGraph* StateGraph
    // +0x08: SystemManager* Sys
    // +0xB8: ManeuverMask (unsigned)
    // +0xBC: LockManeuversByte (bool written by lock_maneuvers)
    // +0xC0: CurrentBehaviorIndex (int, -1 = none)
    // +0xC4..+0xCF: CurrentDirective storage (IDirectiveInfo copied as 3 dwords)
    // +0xD0: BehaviorTimerA (float)
    // +0xD4: BehaviorTimerB (float)
    // +0xD8: BehaviorDirty (byte)
    // +0xDC: BehaviorTimerC (float)
    // +0xF0: WatchablePtr (void*)
    // +0xF8: bScanState (byte): the attack/scan state UpdateBehaviorTick last reported through
    //        ContentCallback::scan_state_change
    // +0xF9: LevelCameraFlag (byte)
    // +0xFC..+0x10F: DirectiveCallbacks[5] (5 pointers)
    // +0x110: ContentCallback* ptr
    // +0x114: ContentCallback get_creation_type result
    // +0x120: field used in set_current_directive
    // +0x124/0x128/0x12C: direction reset zeros these
    // +0x130: ShipUpDir flag (byte)
    // +0x134: ShipUpDirection (Vector, 12 bytes)
    // +0x140: CameraUp (Vector, 12 bytes)
    // +0x150: UserTurningInputState (byte)
    // +0x154: CameraLevelStatus (int)
    // +0x164: TurnSensitivity (float)
    // +0x169: DockingPortFlag (byte)
    // +0x16C: DockingPortStatus (int)
    // +0x174 .. +0x1C7: BehaviorDispatchTable[21] (array of behavior object pointers)
    // +0x1C8: CombatAiFlags (byte)

    // +0x00 is the compiler's vptr (virtual Slot00 above), matching retail's vftable 063a037c.
    IStateGraph* StateGraph;            // +0x04
    SystemManager* Sys;                 // +0x08
    // +0x0C: the owned PathfindManager (common_pathfind.h). The ctor allocates it
    // (.text:062d2327-062d2369: operator_new(0x580) + FUN_062db3b0(this)), the dtor deletes it
    // (.text:062d2573-062d25c4); UpdateBehaviorTick ticks it through FUN_062dd760, and
    // Server.dll's pub::AI::SubmitState calls its user-zone exports through this word.
    PathfindManager* Pathfind;          // +0x0C
    // +0x10 .. +0xB7: the behavior-scoring scratch table UpdateBehaviorTick's re-evaluation
    // fills (`EBX = this+0x10`, 8-byte stride, 21 entries; 0x10 + 21*8 == ManeuverMask's
    // +0xB8). Rewritten each pass; the cursor's final position gives the count.
    BehaviorScore BehaviorScores[21];   // +0x10 .. +0xB7
    unsigned ManeuverMask;              // +0xB8
    unsigned char LockManeuversByte;    // +0xBC
    unsigned char PadBd[3];             // +0xBD .. +0xBF
    int CurrentBehaviorIndex;           // +0xC0
    IDirectiveInfo DirectiveStorage;    // +0xC4 .. +0xCF (IDirectiveInfo copy)
    // Timer trio of UpdateBehaviorTick's dispatch: BehaviorTimerA accumulates Dt and wraps
    // via fmodf(Timer, 3.0f) (DAT_063a0340) once it reaches 3.0f (`TEST AH,0x1`, i.e. >=,
    // unlike AttackOverrideTimer's strict >), and is reset to 0 whenever
    // CurrentBehaviorIndex == 6. BehaviorTimerB and BehaviorTimerC accumulate Dt; the
    // dispatch tail also reads and resets BehaviorTimerB.
    float BehaviorTimerA;               // +0xD0
    float BehaviorTimerB;               // +0xD4
    unsigned char BehaviorDirty;        // +0xD8
    unsigned char OpaqueD9[3];          // +0xD9 .. +0xDB
    float BehaviorTimerC;               // +0xDC
    // Timer pair gating UpdateBehaviorTick's periodic UpdateAttackTargetOverride: the
    // timer accumulates Dt (FADD [this+0xe0]); once past AttackOverridePeriod (FCOMP
    // [this+0xe4]) it is wrapped via fmodf and Sys->Targeting.UpdateAttackTargetOverride()
    // fires. AttackOverridePeriod is written only by the ctor FUN_062d2220 (1.0f at
    // .text:062d2261 / 062d242c / 062d2466); UpdateBehaviorTick (062d2bdd / 062d2bee) reads it.
    float AttackOverrideTimer;          // +0xE0
    float AttackOverridePeriod;         // +0xE4
    // +0xE8: the id of the last target reported through ContentCbPtr->ship_in_sights_event
    // (slot +0x0C). UpdateBehaviorTick (.text:062d2ca3-062d2ccd) compares the current
    // target's get_id() against it, stores and reports on change, and zeroes it whenever the
    // in-sights test fails. Zeroed by the ctor (.text:062d24f6).
    unsigned int InSightsTargetId;      // +0xE8
    // +0xEC: the object database the owner is connected to. Zeroed by the ctor
    // (.text:062d22e9); written only by ConnectBehaviorManagerObjectDb (FUN_062d2830,
    // .text:062d2840), which CEqObj::connect / disconnect / create_behavior_interface call
    // with the owner's CSimple+0xAC ObjectDb (or 0 on disconnect).
    IObjDB* ObjectDb;                   // +0xEC
    Watchable* WatchablePtr;            // +0xF0
    unsigned char OpaqueF4[4];          // +0xF4 .. +0xF7
    // Reconciled "content-callback active" style flag: recomputed every tick as
    // (Sys+0x1434 [SystemManager::Targeting.AttackState, TargetManager+0x08,
    // ctor 0x062ed570] == 2) && (CurrentBehaviorIndex == 2) &&
    // (DirectiveStorage's first dword == 0 || DirectiveStorage's second
    // dword == 1); only when the recomputed value differs from the stored
    // byte here does UpdateBehaviorTick store it and fire a notify through
    // ContentCbPtr's own vtable slot 0x18. Real semantic name not recovered.
    unsigned char bScanState;            // +0xF8
    unsigned char LevelCameraFlag;      // +0xF9
    unsigned char OpaqueFa[2];          // +0xFA .. +0xFB
    pub::AI::DirectiveCallback* DirectiveCallbacks[5]; // +0xFC .. +0x10F
    pub::AI::ContentCallback* ContentCbPtr;   // +0x110
    unsigned ContentCbCreationType;     // +0x114
    // +0x118/+0x11C: the two-word "directive result" payload UpdateBehaviorTick's dispatch
    // tail hands to every registered DirectiveCallbacks[] entry (`PUSH [this+0x118]; PUSH
    // [this+0x11C]; CALL [*Cb]`: PendingCompletedBehavior is the callback's first parameter).
    // Written as literals at .text:062d2ea9 / 062d3244 and by SetDirectiveResult
    // (FUN_062d29a0, 15 callers), e.g. (0x14, 0) DelayBehavior .text:062d0b14, (2, 0)
    // GotoBehavior 062fddf2, (0xe, 1) GuideBehavior 062cf56a. PendingCompletedBehavior holds
    // the finished behavior index, the current directive's third dword, or -1 (the reset the
    // tail leaves). Further +0x118 stores: the ctor FUN_062d2220 (.text:062d2332, ESI = this)
    // and OnEvent (.text:062d4193, on the same ESI as its +0x170 store at 062d42cb).
    int PendingDirectiveResult;                       // +0x118
    int PendingCompletedBehavior;                       // +0x11C
    unsigned DefaultBehaviorIndex;                  // +0x120
    // Last direction vector passed to update_current_behavior_direction (or zeroed by
    // reset_current_behavior_direction) -- 0x062d3690 / 0x062d3b10.
    Vector LastCommandedDirection;      // +0x124 .. +0x12F
    unsigned char ShipUpDirFlag;        // +0x130
    unsigned char Pad131[3];            // +0x131 .. +0x133
    Vector ShipUpDirection;            // +0x134
    Vector CameraUp;                   // +0x140
    unsigned char Opaque14c[4];         // +0x14C .. +0x14F
    unsigned char UserTurningInputState; // +0x150
    unsigned char Pad151[3];            // +0x151 .. +0x153
    int CameraLevelStatus;              // +0x154
    // Notification queue root (see NotificationNode). +0x158 is not touched by the queue
    // functions (FUN_062d4450..062d4d60).
    unsigned char Pad158[4];            // +0x158 .. +0x15B  reserved/unidentified
    NotificationNode* NotificationQueueHead; // +0x15C  circular-list sentinel (self-referencing when empty)
    int NotificationCount;              // +0x160
    float TurnSensitivity;              // +0x164
    unsigned char bAllowUserSteering;   // +0x168
    unsigned char DockingPortFlag;      // +0x169
    unsigned char Opaque16a[2];         // +0x16A .. +0x16B
    int DockingPortStatus;              // +0x16C
    // Nonzero skips UpdateBehaviorTick (`TEST AL,AL; JNZ <early-return>`, read at 062d2b2d).
    // The ctor zeroes it (062d22c5); OnEvent case 7 sets 1 (.text:062d42cb) when the event
    // names the ship itself.
    unsigned char TickSuppressedFlag;   // +0x170
    unsigned char Opaque171[3];         // +0x171 .. +0x173
    // +0x174 .. +0x1C7: the behavior dispatch table, indexed by CurrentBehaviorIndex.
    // 21 entries: UpdateBehaviorTick's loop walks 0x15 entries from +0x174 and indexes the
    // state graph's 21x21 transition matrix; the ctor FUN_062d2220 fills i = 0..0x14; and
    // +0x174 + 21*4 == CombatAiFlags. Reads of +0x190 / +0x19C are entries 7 / 10 with the index
    // constant-folded (guarded by CurrentBehaviorIndex == 7 / 0xa).
    Behavior* BehaviorDispatchTable[21]; // +0x174 .. +0x1C7
    unsigned char CombatAiFlags;        // +0x1C8 bit 0: run the NPC targeting / fire-control tick; cleared for the
                                        // player and for solars
    unsigned char Pad1c9[3];
};

static_assert(offsetof(IBehaviorManager, InSightsTargetId) == 0xE8, "IBehaviorManager+0xE8 InSightsTargetId");
static_assert(offsetof(IBehaviorManager, NotificationQueueHead) == 0x15C,
              "IBehaviorManager+0x15C NotificationQueueHead");
static_assert(offsetof(IBehaviorManager, NotificationCount) == 0x160,
              "IBehaviorManager+0x160 NotificationCount");
static_assert(offsetof(IBehaviorManager, TickSuppressedFlag) == 0x170,
              "IBehaviorManager+0x170 TickSuppressedFlag");
// BehaviorScores / BehaviorDispatchTable extents: each array is pinned at both ends.
static_assert(offsetof(IBehaviorManager, BehaviorScores) == 0x10,
              "IBehaviorManager+0x10 BehaviorScores");
static_assert(offsetof(IBehaviorManager, ManeuverMask) == 0xB8,
              "IBehaviorManager+0xB8 ManeuverMask -- pins BehaviorScores[21]'s end");
static_assert(offsetof(IBehaviorManager, BehaviorDispatchTable) == 0x174,
              "IBehaviorManager+0x174 BehaviorDispatchTable");
static_assert(offsetof(IBehaviorManager, CombatAiFlags) == 0x1C8,
              "IBehaviorManager+0x1C8 Flags1c8 -- pins BehaviorDispatchTable[21]'s end");
static_assert(offsetof(IBehaviorManager, PendingDirectiveResult) == 0x118,
              "IBehaviorManager+0x118 PendingDirectiveResult");
static_assert(offsetof(IBehaviorManager, PendingCompletedBehavior) == 0x11C,
              "IBehaviorManager+0x11C PendingCompletedBehavior");
static_assert(offsetof(IBehaviorManager, ObjectDb) == 0xEC,
              "IBehaviorManager+0xEC ObjectDb");
static_assert(sizeof(IBehaviorManager) == 0x1CC,
              "IBehaviorManager sizeof 0x1CC (CEqObj::create_behavior_interface, operator_new(0x1cc))");

// FUN_062d2830, thiscall on the manager, `RET 4`.
// Not exported and not a named retail method, so it is a free function here (a member of
// this member-exported class would be one more export than retail has). Stores ObjectDb at
// +0xEC, hands it to every BehaviorDispatchTable entry through Behavior slot 2 (+0x08), then
// to the SystemManager (FUN_062e68e0, SystemManager::SetSharedListHead) and to the
// PathfindManager (FUN_062db7c0, PathfindManager::SetObjectDb). Callers: CEqObj::connect
// (.text:062aa1b2, a tail JMP), CEqObj::disconnect (.text:062aa1e3, with 0) and
// CEqObj::create_behavior_interface (.text:062ac2ab).
void ConnectBehaviorManagerObjectDb(IBehaviorManager* Self, IObjDB* ObjectDb);
static_assert(offsetof(IBehaviorManager, AttackOverrideTimer) == 0xE0,
              "IBehaviorManager+0xE0 AttackOverrideTimer");
static_assert(offsetof(IBehaviorManager, AttackOverridePeriod) == 0xE4,
              "IBehaviorManager+0xE4 AttackOverridePeriod");
static_assert(offsetof(IBehaviorManager, DirectiveStorage) == 0xC4,
              "IBehaviorManager+0xC4 DirectiveStorage");
static_assert(offsetof(IBehaviorManager, BehaviorTimerA) == 0xD0,
              "IBehaviorManager+0xD0 BehaviorTimerA");
static_assert(offsetof(IBehaviorManager, BehaviorTimerB) == 0xD4,
              "IBehaviorManager+0xD4 BehaviorTimerB");
static_assert(offsetof(IBehaviorManager, BehaviorDirty) == 0xD8,
              "IBehaviorManager+0xD8 BehaviorDirty");
static_assert(offsetof(IBehaviorManager, BehaviorTimerC) == 0xDC,
              "IBehaviorManager+0xDC BehaviorTimerC");
static_assert(offsetof(IBehaviorManager, bScanState) == 0xF8,
              "IBehaviorManager+0xF8 bScanState");

// ============================================================================
// BehaviorTypes — static lookup table for behavior IDs/names
// ============================================================================

// ?get_behavior_id@BehaviorTypes@@YAHPBD@Z and ?get_behavior_name@BehaviorTypes@@YAPBDH@Z --
// YA, so free functions in a NAMESPACE, not statics on a class.
namespace BehaviorTypes
{
    COMMON_API int __cdecl get_behavior_id(char const* Name);
    COMMON_API char const* __cdecl get_behavior_name(int Id);
}

// The behavior type ids get_behavior_id / get_behavior_name, IBehaviorManager::get_behavior_id
// and pub::AI::get_behavior_id deal in: the order of the behavior registry (the
// TBehaviorTypeDesc statics of common_behaviortypes.cpp, ctors 062d0bb0 .. 062d15b0).
enum EBehaviorTypeId
{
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
