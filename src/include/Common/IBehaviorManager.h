// IBehaviorManager, the AI behavior control interface of a ship, with its notification queue
// nodes, event records and score records, and the BehaviorTypes lookups and type ids.
//
// Implemented in AI/IBehaviorManager.cpp and AI/BehaviorTypes.cpp. SystemManager
// (SystemManager.h) is its AI core.
//
// Retail: Common.dll, class IBehaviorManager.

#pragma once

#include "Exports.h"
#include "IObjInspectImpl.h"
#include "StrafeDir.h"

#include <cstddef>

class SystemManager;
class PathfindManager;
class CBehavior;
COMMON_API CBehavior* __cdecl CreateBehavior(int typeID);  // retail: CREATE_BEHAVIOR

// ============================================================================
// IBehaviorManager — AI behavior control interface
// ============================================================================

class IBehaviorManager;
class CBehavior;

COMMON_API IBehaviorManager* __cdecl GetBehaviorManager(IObjRW* obj);

// ----------------------------------------------------------------------------
// NotificationNode — a node of IBehaviorManager's notification / delayed-callback queue, a
// circular doubly-linked list with a sentinel head.
//
// Only a duration > 0.0f queues a node; a duration <= 0 acts at once. A node therefore starts
// with a positive Timer; UpdateNotificationQueue counts it down by dt every tick, and when it
// runs out the op Mode names is entered again with duration 0, which is the immediate path.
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
    NotificationNode* Next;     // intrusive list link
    NotificationNode* Prev;     // intrusive list link
    NotificationMode Mode;
    BaseWatcher QueueTarget;
    BaseWatcher InsertTarget;
    FormationNotification Extra; // forwarded unchanged to the op Mode names
    float Timer;                  // countdown; <= 0.0f fires Mode's op and retires the node
};

// One entry of IBehaviorManager's behavior-scoring table m_BehaviorScores (21 entries), which
// UpdateBehaviorTick's re-evaluation fills. Weight is the candidate's transition weight for this
// tick (see ScoreCandidateBehaviors), BehaviorIndex the m_BehaviorDispatchTable index that
// produced it.
struct BehaviorScore
{
    float Weight;
    int BehaviorIndex;
};

// The argument of IBehaviorManager::OnEvent: EventType selects the case and Data points to the
// case's payload. OnEvent hands the whole block unchanged to the current behavior's OnEvent.
struct BehaviorManagerEvent
{
    // The values of Type, from IBehaviorManager::OnEvent's cases and the producers' payloads.
    enum Type
    {
        EVENT_DAMAGE_TAKEN = 0,       // BehaviorDamageEvent: the server's Apply*Entry handlers
        EVENT_MUNITION_HIT = 1,       // MunitionImpact, EqObj::MunitionHit; OnEvent ignores it
        EVENT_SET_MANEUVER = 2,       // XSetManeuver: completes a directive whose target is its Flag
        EVENT_OBJECT_LEFT_SYSTEM = 3,  // BehaviorLeftSystemEvent: StarSystem::remove_object
        EVENT_TRADELANE = 4,         // BehaviorTradelaneEvent
        EVENT_DOCK_REQUEST = 5,       // BehaviorDockRequestEvent: pub::SpaceObj::Dock
        EVENT_MISSILE_LAUNCHED = 6,   // BehaviorMissileLaunchedEvent: appended to the system manager's timer list
        EVENT_OBJECT_DYING = 7,       // {object id}, sent when its death fuse is lit: the owner itself resets to its default behavior, a formation leader is suppressed
    };
    int EventType;
    void* Data;        // per-case payload
};

// The EVENT_TRADELANE payload of IBehaviorManager::OnEvent. Server.dll's
// StarSystem::NotifyGoTradelane builds it for a ship entering a lane and NotifyStopTradelane
// for one leaving it (FastExit, Speed and ExitID 0). The byte after FastExit is never written.
struct BehaviorTradelaneEvent
{
    // 1 entering a lane (NotifyGoTradelane), 0 leaving it (NotifyStopTradelane);
    // CBaseFollowerBehavior::OnEvent treats 0 as "left the lane".
    unsigned char EnteringLane;
    // 0 at both Server sites; 1 only from CShip::RequestExitTradelane, which sends it to the
    // followers: a follower whose leader it names then requests its own exit.
    unsigned char ExitRequested;
    unsigned char FastExit;
    float Speed;
    // Always 0 (the Server sites, CShip::RequestExitTradelane, the client's two builders); no
    // reader.
    unsigned int Field_0x08;
    unsigned int ShipID;
    unsigned int EntranceID;
    unsigned int ExitID;
};

// The EVENT_DAMAGE_TAKEN payload of IBehaviorManager::OnEvent ("this object took damage");
// SystemManagerTimerTable::AccumulateTimerLevel reads ObjID, Cause and Damage. Built by
// Server.dll's EqObj::ApplyRootEntry, ApplyEquipEntry, ApplyGroupEntry and ApplyPowerEntry as
// nine dwords copied from the damage controller event record.
struct BehaviorDamageEvent
{
    unsigned int SystemID;
    unsigned int InflictorID;         // from the DamageList
    unsigned int ObjID;               // the damaged object's GetID()
    EquipType DamagedEquipType;
    Archetype::CollisionGroup::GroupType CollisionGroupType;
    int Cause;                        // from the DamageList
    float Damage;                     // hit points before - after
    float RelativeDamage;
    float RelativeHealth;
};

// The EVENT_OBJECT_LEFT_SYSTEM payload of IBehaviorManager::OnEvent ("a ship left the
// system"). OnEvent compares ShipID with the own and the leader's id, tests GateType against
// OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE and passes GateID to SetLeaderExitGateID;
// CDockBehavior's OnEvent reads ShipID. Built by Server.dll's StarSystem (dock id, the dock's
// type, ship id), CSrvGameObject (0, 0, ship id) and by Freelancer.exe for the player's jump
// (gate id, the gate's type, ship id).
struct BehaviorLeftSystemEvent
{
    unsigned int GateID;    // the dock / gate the ship left through, 0 if none
    unsigned int GateType;  // its GetType() object-type bits
    unsigned int ShipID;    // the ship that left
};

// The EVENT_DOCK_REQUEST payload of IBehaviorManager::OnEvent. OnEvent compares ShipID with the
// current leader's id, tests TargetType against OBJ_DOCKING_RING | OBJ_STATION and passes
// TargetID and HasPort to SetLeaderDockTargetID. Built by Server.dll's pub::SpaceObj::Dock.
struct BehaviorDockRequestEvent
{
    unsigned int TargetID;    // the dock target
    unsigned int TargetType;  // the target's GetType() object-type bits
    unsigned int ShipID;      // the docking ship
    unsigned char HasPort;   // a dock port was named (dock_port != -1)
};

// The EVENT_MISSILE_LAUNCHED payload of IBehaviorManager::OnEvent (a guided missile was fired
// at this ship), handed to SystemManagerTimerTable::AppendTimerListEntry, which looks the
// missile up by MissileID. Built by Server.dll's StarSystem::CreateGuided.
struct BehaviorMissileLaunchedEvent
{
    unsigned int OwnerID;    // the ship that fired it
    unsigned int MissileID;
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

// Only the 41 methods marked COMMON_API are exported (no constructor, destructor or
// operator=), so the class itself carries no export macro.
class IBehaviorManager
{
public:
    // Not exported. The constructor takes the owning object (CEqObj::CreateBehaviorInterface
    // passes it); there is no default constructor.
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
    // Returns a const Vector by value, as the original's export does.
    COMMON_API const Vector GetShipUpDirection();  // retail: get_ship_up_direction
    COMMON_API IStateGraph const* GetStateGraph();  // retail: get_state_graph
    COMMON_API SystemManager* GetSys();  // retail: get_sys
    COMMON_API bool GetUserTurningInputState();  // retail: get_user_turning_input_state
    COMMON_API bool LockManeuvers(bool lock);  // retail: lock_maneuvers
    COMMON_API void RefreshStateGraph();  // retail: refresh_state_graph
    COMMON_API void ResetCurrentBehaviorDirection();  // retail: reset_current_behavior_direction
    // Nested in the class, as in the original.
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

    // Unlike SetDirectiveCallback, which stops at the first match, this clears every matching
    // slot of m_DirectiveCallbacks[5]. CLaunchAction's destructor calls it to unregister itself
    // before it is freed, so no slot can later dispatch into freed memory.
    void ClearDirectiveCallback(pub::AI::CDirectiveCallback* callback);
    // retail: set_directive_priority
    COMMON_API pub::AI::OpRtype SetDirectivePriority(pub::AI::DirectivePriority priority);
    // retail: set_personality
    COMMON_API void SetPersonality(pub::AI::Personality const& personality);
    COMMON_API void SetShipUpDirection(Vector const& dir);  // retail: set_ship_up_direction
    COMMON_API void SetStateGraph(int graphID, bool force);  // retail: set_state_graph
    COMMON_API void SetTurnSensitivity(float sensitivity);  // retail: set_turn_sensitivity
    // Not exported: the value SetTurnSensitivity stores, 1.0 - clamp(sensitivity, 0, 0.9),
    // not the raw sensitivity.
    float GetTurnSensitivityFactor() const;
    // Not exported: the owner object, the object m_OwnerWatcher watches, or null when nothing
    // is watched. The original re-reads it before every call and uses it without a further
    // test, so nothing is cached.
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

    // Notification / delayed-callback queue (not exported). QueueNotification and
    // InsertNotification are the two delayed ops a node's Mode selects.
    void UpdateNotificationQueue(float dt);
    void QueueNotification(IObjRW* target, FormationNotification extra, float duration);
    void InsertNotification(IObjRW* target, FormationNotification extra, float duration);
    void ClearNotificationQueue();

    // Not exported: the per-tick method -- transition dispatch, docking-target probe, 21-entry
    // re-evaluation and weighted pick, and the m_DirectiveCallbacks[] fan-out.
    void UpdateBehaviorTick(float dt);

    // The behavior-transition primitive. Deactivates the outgoing m_BehaviorDispatchTable entry
    // (OnDisengage), activates the incoming one (OnEngage) and, when directiveArg is non-null,
    // first offers it to the incoming behavior through OnApplyDirective, whose result becomes
    // this method's return value. Returns false without transitioning when the owner is the
    // player and the requested behavior is either masked out by m_ManeuverMask or blocked by
    // m_LockManeuversByte; returns true immediately when the requested index is already current
    // and force is clear.
    bool SetCurrentBehavior(int newIndex, bool force, pub::AI::CBaseOp const* directiveArg);

    // The m_DirectiveCallbacks[5] fan-out that reports a finished directive. The original
    // writes the loop out inline at both of UpdateBehaviorTick's sites.
    void NotifyDirectiveCallbacks();

    // Called from 15 sites across the behaviors: the behavior reports which behavior index
    // finished (completedBehavior) and the result (directiveResult) that
    // NotifyDirectiveCallbacks later hands to every CDirectiveCallback.
    void SetDirectiveResult(int completedBehavior, pub::AI::DirectiveResult directiveResult);

    // Not exported. While m_LevelCameraFlag is set and apply is true: when the owner's forward
    // axis (column 2 of GetTransform) has |y| < 0.707f, m_LevelCameraFlag is dropped for the
    // ThrustManager's CheckSteeringGate query and, when that passes, m_ShipUpDirection =
    // (0, 1, 0) and m_ShipUpDirFlag = 0; m_LevelCameraFlag is then set again.
    // Sole caller: CFaceIdea::Update for the player ship.
    void RelevelShipUpDirection(bool apply);

    // Sole caller CFleeBehavior::Perform. With a content callback: forwards to its
    // RequestFleeDestination with all six arguments. Without one: IsPlayer on the own iface
    // for effect, then false.
    bool RequestFleeDestination(Uint objectID, pub::AI::CContentCallback::FleeReason reason,
                                pub::AI::CContentCallback::FleeDestinationType& outType,
                                Vector& outPosition, Uint& outParam, float& outRadius);

    // Only while the attack state is not ATTACK_STATE_ENGAGED and Follow is current: with a
    // content callback, its FollowEvent with all four arguments and true; without one, IsPlayer
    // on the own iface for effect. False otherwise. Caller: CFollowBehavior.
    bool NotifyFollowEvent(Uint objectID1, Uint objectID2,
                           pub::AI::CContentCallback::FollowStatusType status, float distance);

    // NotifyFollowEvent's twin for Goto and Dock, through TetherObjectEvent. Caller:
    // ProximityWatcher::NotifyZoneChange.
    bool NotifyTetherEvent(Uint objectID1, Uint objectID2,
                           pub::AI::CContentCallback::TetherStatusType status, Vector const& position);

    // The lead-event sibling of NotifyFollowEvent: only while the attack state is not
    // ATTACK_STATE_ENGAGED and Guide is current; with a content callback, its LeadObjectEvent
    // with the five arguments and true; without one, IsPlayer on the own iface for effect and
    // false. All four callers are in CGuideBehavior::Update.
    bool NotifyGuideEvent(unsigned selfID, unsigned watchedID, int eventCode, float clearance,
                          Vector const* point);

    // Stores objectDB in m_ObjectDB and hands it to every m_BehaviorDispatchTable entry
    // (SetObjectDB), then to the SystemManager (SetSharedListHead) and to the PathfindManager
    // (SetObjectDB). Callers: CEqObj::Connect, CEqObj::Disconnect (with 0) and
    // CEqObj::CreateBehaviorInterface.
    void ConnectObjectDB(IObjDB* objectDB);

    // The class's only virtual (no virtual destructor), so the vptr comes first as in the
    // original. Not exported: Server.dll calls it through the vptr.
    // event->EventType selects one of eight cases; event->Data is the per-case payload (the
    // Behavior*Event records above). Types above 7, and any event while m_CurrentBehaviorIndex
    // == BEHAVIOR_NONE, are ignored.
    virtual void OnEvent(BehaviorManagerEvent const* event);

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
    // +0x00 is the compiler's vptr (OnEvent above).
    IStateGraph* m_StateGraph;            // +0x04
    SystemManager* m_Sys;                 // +0x08
    // The owned PathfindManager: the constructor allocates it, the destructor deletes it,
    // UpdateBehaviorTick ticks it, and Server.dll's pub::AI::SubmitState calls its user-zone
    // exports through this member.
    PathfindManager* m_Pathfind;          // +0x0C
    // The behavior-scoring scratch table of the re-evaluation, rewritten each pass;
    // ScoreCandidateBehaviors returns the count.
    BehaviorScore m_BehaviorScores[21];   // +0x10 .. +0xB7
    unsigned m_ManeuverMask;              // +0xB8
    unsigned char m_LockManeuversByte;    // +0xBC
    int m_CurrentBehaviorIndex;           // +0xC0
    IDirectiveInfo m_DirectiveStorage;    // +0xC4 .. +0xCF (IDirectiveInfo copy)
    // Timer trio of UpdateBehaviorTick's dispatch: m_ReevaluateTimer accumulates dt and wraps
    // through fmod once it reaches 3.0f (>=, unlike m_AttackOverrideTimer's strict >), and is
    // reset to 0 whenever Idle is current. m_BehaviorDeltaTime and m_ElapsedTime accumulate dt;
    // the dispatch tail also reads and resets m_BehaviorDeltaTime.
    float m_ReevaluateTimer;               // +0xD0
    float m_BehaviorDeltaTime;               // +0xD4
    unsigned char m_BehaviorDirty;        // +0xD8
    // The original has 3 bytes of alignment here (+0xD9) that nothing writes or reads.
    float m_ElapsedTime;               // +0xDC
    // Timer pair gating UpdateBehaviorTick's periodic UpdateAttackTargetOverride: the timer
    // accumulates dt; once past m_AttackOverridePeriod it is wrapped through fmod and the
    // targeting's UpdateAttackTargetOverride runs. Only the constructor writes
    // m_AttackOverridePeriod (1.0f).
    float m_AttackOverrideTimer;          // +0xE0
    float m_AttackOverridePeriod;         // +0xE4
    // The id of the last target reported through m_ContentCbPtr->ShipInSightsEvent.
    // ReportTargetInSights compares the current target's GetID() against it, stores and
    // reports on change, and zeroes it whenever the in-sights test fails. The constructor
    // zeroes it.
    unsigned int m_InSightsTargetID;      // +0xE8
    // The object database the owner is connected to. The constructor zeroes it; only
    // ConnectObjectDB writes it, which CEqObj's Connect / Disconnect / CreateBehaviorInterface
    // call with the owner's object database (or 0 on disconnect).
    IObjDB* m_ObjectDB;                   // +0xEC
    // Watches the owning object. The constructor binds it; its destructor unlinks this manager
    // from the owner's chain.
    BaseWatcher m_OwnerWatcher;
    // Recomputed every tick by ReportScanState as attack state ATTACK_STATE_COMBAT_OVER, Goto
    // current, and no directive or a DIR_PRI_LOW one; only when that differs from the stored
    // byte is it stored and reported through m_ContentCbPtr->ScanStateChange.
    unsigned char m_ScanState;            // +0xF8
    unsigned char m_LevelCameraFlag;      // +0xF9
    // The original has 2 bytes of alignment here (+0xFA) that nothing writes or reads.
    pub::AI::CDirectiveCallback* m_DirectiveCallbacks[5]; // +0xFC .. +0x10F
    pub::AI::CContentCallback* m_ContentCbPtr;   // +0x110
    unsigned m_ContentCbCreationType;     // +0x114
    // The directive result NotifyDirectiveCallbacks hands to every registered
    // m_DirectiveCallbacks[] entry (m_PendingCompletedBehavior is the callback's first
    // parameter). Written by SetDirectiveResult (15 callers across the behaviors, e.g. Delay,
    // Goto and Guide), by the constructor, by OnEvent and by UpdateBehaviorTick.
    // m_PendingCompletedBehavior holds the finished behavior index, the current directive's
    // BehaviorID, or BEHAVIOR_NONE (the reset the tick leaves).
    pub::AI::DirectiveResult m_PendingDirectiveResult;  // +0x118
    int m_PendingCompletedBehavior;                       // +0x11C
    unsigned m_DefaultBehaviorIndex;                  // +0x120
    // Last direction vector passed to UpdateCurrentBehaviorDirection (or zeroed by
    // ResetCurrentBehaviorDirection).
    Vector m_LastCommandedDirection;      // +0x124 .. +0x12F
    unsigned char m_ShipUpDirFlag;        // +0x130
    Vector m_ShipUpDirection;            // +0x134
    Vector m_CameraUp;                   // +0x140
    // The original has 4 bytes here (+0x14C) that the constructor zeroes; nothing reads them.
    unsigned char m_UserTurningInputState; // +0x150
    IBehaviorCameraMode m_CameraLevelStatus; // +0x154
    // Notification queue (see NotificationNode), laid out as a VC6 std::list: the allocator
    // byte, the head and the size. The allocator byte itself is never read.
    unsigned char m_NotificationQueueAllocator; // +0x158
    NotificationNode* m_NotificationQueueHead; // +0x15C  circular-list sentinel (self-referencing when empty)
    int m_NotificationCount;              // +0x160
    float m_TurnSensitivity;              // +0x164
    unsigned char m_AllowUserSteering;   // +0x168
    unsigned char m_DockingPortFlag;      // +0x169
    // The original has 2 bytes of alignment here (+0x16A) that nothing writes or reads.
    DockingPortStatus m_DockingPortStatus; // +0x16C
    // Nonzero skips UpdateBehaviorTick. The constructor zeroes it; OnEvent's EVENT_OBJECT_DYING
    // sets 1 when the event names the ship itself.
    unsigned char m_TickSuppressedFlag;   // +0x170
    // The original has 3 bytes of alignment here (+0x171) that nothing writes or reads.
    // The behavior dispatch table, indexed by m_CurrentBehaviorIndex: one entry per
    // BehaviorTypeID, matching the state graph's 21x21 transition matrix. The constructor
    // fills all 21.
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

// Free functions in a namespace, as the original's exports are.
namespace BehaviorTypes
{
    COMMON_API int __cdecl GetBehaviorID(char const* name);  // retail: get_behavior_id
    COMMON_API char const* __cdecl GetBehaviorName(int id);  // retail: get_behavior_name
}

// The behavior type ids BehaviorTypes::GetBehaviorID / GetBehaviorName, IObjInspect's
// GetBehaviorID and pub::AI::GetBehaviorID deal in: the order of the behavior registry (the
// TBehaviorTypeDesc statics of BehaviorTypes.cpp).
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
