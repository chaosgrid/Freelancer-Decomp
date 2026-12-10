// CBehavior: the base class of the AI behavior family of Common.dll, with the state flags and the
// update results the behaviors share and the IObjInspect helpers they call.
//
// One Behavior is the active state of a ship's AI (idle, goto, dock, follow, ...); the
// IBehaviorManager (Common/IBehaviorManager.h) switches between them. Each subclass has its own
// header in Behaviors/.
//
// Retail: Common.dll, class Behavior.

#pragma once

#include "Common/Exports.h"
#include "Common/INIReader.h"
#include "Common/IObjInspectImpl.h"
#include "Common/PubAI.h"

#include <cstddef>

struct IObjDB;
class SystemManager;

// The behavior family: CBaseFollowerBehavior is the base of CFormationBehavior (approach,
// rejoin and break-off maneuvering relative to the leader) and CFollowBehavior.
// CIdleBehavior derives from CBehavior directly; it binds its context the same way
// (BindContext) but has no follower base.

// ============================================================================
// Null-guarded IObjInspect queries, used by CMatchThrottle2Idea::Update and the behaviors.
// Unless noted otherwise, each returns 0.0f for a null obj.
// ============================================================================

// Returns obj->GetProjectedThrottle(value, type), or 0.0f for a null obj.
float Behavior_GetProjectedThrottle(IObjInspect const* obj, float value, ThrustEquipType type);

class CBehavior;

// Same shape as Behavior_GetProjectedThrottle, for IObjInspect::GetSpeed.
float Behavior_GetSpeed(IObjInspect const* obj, float value, ThrustEquipType type);

// Null obj -> 0.0f; maxSpeed < 0 or == 0 -> 0.0f (only greater and NaN go on);
// dt below 0.001 (compared in double) -> dt = 0; then returns
// obj->GetAngularDistanceTravelled(from, to, dt, maxSpeed).
float Behavior_GetAngularDistanceTravelled(IObjInspect const* obj, float from, float to, float dt,
                                           float maxSpeed);

// No null check (all callers check first). Returns the larger of iface->GetPhysicalRadius
// (preset to 1.0f) and GetAtmosphereRange (preset to 0.0f); the radius on a tie or an
// unordered compare.
float Behavior_GetIfaceMaxScalarAttribute(IObjInspect const* iface);

// IObjInspect::GetTimeToAccelerate; the parameters are named after CShip's implementation.
// fromSpeed and toSpeed are clamped to >= 0.0 (NaN is kept); if fromSpeed and throttle are
// both exactly 0.0, returns 0.0f without the call. Otherwise fromSpeed below 0.001 snaps to
// 0.0 before the call.
float Behavior_GetTimeToAccelerate(IObjInspect const* obj, float throttle, float fromSpeed, float toSpeed,
                                   ThrustEquipType type);

// IObjInspect::GetDistanceTravelled (parameters named after CShip's implementation). One gate
// only: time < 0.0 returns 0.0f without the call (no clamp-and-continue; NaN continues).
// Otherwise fromSpeed below 0.001 snaps to 0.0 before the call. CMatchThrottle2Idea chains it
// after Behavior_GetTimeToAccelerate, passing that result as time.
float Behavior_GetDistanceTravelled(IObjInspect const* obj, float throttle, float fromSpeed, float time,
                                    ThrustEquipType type);

// Chains Behavior_GetSpeed with the Behavior_GetTimeToAccelerate /
// Behavior_GetDistanceTravelled pair, all at throttle 1.0.
float Behavior_QueryChainedRadiusEffect(IObjInspect const* obj, float radius, int selector);

// Null-guards obj, returns 0.0f if speed < 0.001f; otherwise
// GetDistanceTravelled(0.0f, speed, 1000.0f, engine): the distance the ship coasts from speed
// (CSplineMoveIdea's m_CoastDistance, PathfindManager's coast distances).
float Behavior_GetCoastDistance(IObjInspect const* obj, float speed);

// Null-guards obj, returns 0.0f if value is exactly 0.0f, else
// obj->GetInitialSpeedToCoastDistance(value, true).
float Behavior_GetInitialSpeedToCoastDistance(IObjInspect const* obj, float value);

// Null obj -> 0.0f, else obj->GetAngularSpeedXY(speed, maxSpeed).
float Behavior_GetAngularSpeedXY(IObjInspect const* obj, float speed, float maxSpeed);

// Null obj -> 0.0f, else obj->GetAngularSpeedZ(speed).
// Sole caller CFaceIdea::SetContext, which discards the result.
float Behavior_GetAngularSpeedZ(IObjInspect const* obj, float speed);

// Null obj -> 0.0f, else obj->GetProjectedAxisThrottleXY(value).
// Callers: CFaceIdea's constructor / SetThrottleScale, ComputeFormationFollowerEnvelope.
float Behavior_GetProjectedAxisThrottleXY(IObjInspect const* obj, float value);

// Returns node->GetTransform(), no null test.
// Sole caller ThrustManager::SetNudgeDirection.
Transform const* Behavior_GetTransform(IObjInspect const* node);

struct SystemManagerTimerTable;

// ============================================================================
// CBehavior::m_StateFlags bits.
enum BehaviorStateFlags
{
    // Set by CBehavior::ReleaseDirectiveTarget and by the behaviors' own disengage paths
    // (set this flag, OnDisengage(), clear BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED); cleared by
    // OnEngage. A behavior that sees it on its next OnUpdate finishes with
    // BEHAVIOR_UPDATE_FINISHED.
    BEHAVIOR_FLAG_DISENGAGE_REQUESTED = 0x1,
    // Set by the OnApplyDirective overrides that accept a directive; cleared by CancelNotify
    // and when a behavior finishes.
    BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED = 0x2,
};

// CBehavior::m_UpdateResult, the value OnUpdate stores and returns and GetStatus reports.
// IBehaviorManager::UpdateBehaviorTick reads it as the active behavior's status:
// BEHAVIOR_UPDATE_BUSY forbids a re-evaluation of the current behavior,
// BEHAVIOR_UPDATE_FINISHED and BEHAVIOR_UPDATE_ABORTED force one (and on the player's own
// ship drop back to m_DefaultBehaviorIndex), anything else leaves its verdict alone.
enum BehaviorUpdateResult
{
    BEHAVIOR_UPDATE_BUSY = 0,      // mid-maneuver: no re-evaluation
    BEHAVIOR_UPDATE_RUNNING = 1,   // the ctor / OnEngage value; the normal running result
    BEHAVIOR_UPDATE_FINISHED = 2,  // directive completed (arrived, disengaged, ...)
    BEHAVIOR_UPDATE_ABORTED = 3,   // cannot run: no owner, target gone, timeout
};

// CBehavior::m_Readiness, the answer of OnEvaluateReadiness that
// IBehaviorManager::UpdateBehaviorTick turns into the behavior's weight when it re-evaluates.
enum BehaviorReadiness
{
    BEHAVIOR_READINESS_SELECT = 0,     // weight 1.0: chosen over every weighted candidate
    BEHAVIOR_READINESS_WEIGHTED = 1,   // keeps its state-graph transition weight; the OnEngage value
    BEHAVIOR_READINESS_NOT_READY = 2,  // weight 0; the ctor value
    BEHAVIOR_READINESS_DISABLED = 3,   // weight 0; every OnEvaluateReadiness answers it while m_Disabled is set
    BEHAVIOR_READINESS_DONE = 4,       // weight 0; from the current behavior it ends the behavior
};

// The mask argument of CBehavior::SetAvoidanceAllowed / PathfindManager::SetAvoidanceAllowed:
// which of the pathfinder's two latches the value is stored in.
// Every caller passes both.
enum AvoidanceMask
{
    AVOIDANCE_OBSTACLE_NUDGE = 0x1,   // PathfindManager::m_ObstacleNudgeAllowed
    AVOIDANCE_POINT = 0x2,           // PathfindManager::m_AvoidPointAllowed
};

// ============================================================================
// CBehavior -- root of the family.
// ============================================================================
// The interface IBehaviorManager fans its per-tick ship commands out over: each manager method
// forwards to the current behavior with its own arguments. The class is abstract (SetContext,
// OnEvaluateReadiness and OnUpdate are pure); every derived constructor calls CBehavior(int)
// first.
//
// PostUpdate, GetStatus, AllowUserSteering, OnObjectLeftSystem, OnEvent and Slot25 have names
// chosen here; the original names are not known.
class CBehavior  // retail: Behavior
{
public:
    virtual ~CBehavior() {}
    // The one caller is IBehaviorManager's constructor, which runs it on each of the 21
    // CreateBehavior results with the owner, the manager and its SystemManager. Every override
    // starts with BindContext and returns its result, except CNullBehavior's, which returns
    // true.
    virtual bool SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys) = 0;
    // Sets m_ObjectDB. Sole caller IBehaviorManager::ConnectObjectDB hands every
    // dispatch-table entry the manager's IObjDB. No subclass overrides it.
    virtual void SetObjectDB(IObjDB* objectDB);
    // Sets m_Readiness to BEHAVIOR_READINESS_WEIGHTED and m_UpdateResult to
    // BEHAVIOR_UPDATE_RUNNING, clears BEHAVIOR_FLAG_DISENGAGE_REQUESTED and zeroes m_DeltaTime.
    // Derived overrides call it first.
    virtual void OnEngage();
    // Clears the m_AvoidExcludeID of the manager's PathfindManager, if there is one, and
    // m_Disabled. Derived overrides call it last.
    virtual void OnDisengage();
    // The argument is a float accumulator of the manager, which both callers in
    // IBehaviorManager::UpdateBehaviorTick pass.
    virtual int OnEvaluateReadiness(float value) = 0;
    // IBehaviorManager::ExternalPlayerEvaluate forwards here. The base returns EVAL_SKIP.
    virtual EvaluateResult Evaluate(unsigned int context) { (void)context; return EVAL_SKIP; }
    // Every concrete subclass overrides it.
    virtual int OnUpdate() = 0;
    // Empty in the base.
    virtual void PostUpdate() {}
    // Returns m_UpdateResult.
    virtual int GetStatus();
    // The base ignores the op and returns true. IBehaviorManager::SetCurrentBehavior skips the
    // call for a null op and uses the result; CBaseFollowerBehavior::OnUpdate passes a
    // pub::AI::CDirectiveGotoOp or CDirectiveDockOp, and CFollowBehavior's override reads a
    // CDirectiveFollowOp. Each subclass reads the op as its own type derived from CBaseOp.
    virtual bool OnApplyDirective(pub::AI::CBaseOp const* directiveOp) { (void)directiveOp; return true; }
    virtual bool AllowUserSteering() { return false; }
    virtual void SetDirection(Vector const& dir) { (void)dir; }
    virtual void SetThrottle(float throttle) { (void)throttle; }
    virtual void SetCruise(bool on) { (void)on; }
    virtual void EngageEngine(bool on) { (void)on; }
    // Driven by IBehaviorManager::UpdateCurrentBehaviorAfterburner. See Behavior.cpp.
    virtual void SetAfterburner(bool on);
    // Forwards to the ThrustManager of m_SysMgr. The player's strafe burst reaches it through
    // IBehaviorManager::UpdateCurrentBehaviorSlideStrafeBurst.
    virtual void SlideStrafeBurst(StrafeDir dir);
    virtual void BrakeReverse(bool on) { (void)on; }
    // The base returns true. The manager returns false on its own when it has no current
    // behavior.
    virtual bool AllowHeadTracking() { return true; }
    // The manager forwards its CancelRequestType here. The base returns true.
    virtual bool CancelBehavior(CancelRequestType request) { (void)request; return true; }
    // Empty in the base: the id of the object leaving the system (IBehaviorManager::OnEvent's
    // loop over every entry) and the manager's event, handed on unchanged.
    virtual void OnObjectLeftSystem(unsigned int leftID) { (void)leftID; }
    virtual void OnEvent(BehaviorManagerEvent const* event) { (void)event; }
    // Clears BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED, which the OnApplyDirective overrides set. No
    // subclass overrides it.
    virtual void CancelNotify();
    virtual IObjRW const* GetTarget() { return nullptr; }
    // Returns false in the base. Its purpose is not known.
    virtual bool Slot25(void* arg) { (void)arg; return false; }
    // Returns null in the base, like GetTarget.
    virtual IObjRW* GetDockTarget() { return nullptr; }

    // Every derived constructor calls it first.
    explicit CBehavior(int inTypeID);

    CBehavior(CBehavior const&) = delete;
    CBehavior& operator=(CBehavior const&) = delete;

    // Called by the SetContext overrides: owner and sys are required, else false; then
    // m_OwnerContext = owner, m_OwnerID = owner->GetID(), m_SysMgr = sys,
    // m_BehaviorMgr = manager, true.
    bool BindContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys);

    // Forwards both arguments to the manager's PathfindManager::SetAvoidanceAllowed: value
    // (low byte) goes to the pathfinder's two obstacle-avoidance latches selected by mask
    // (AVOIDANCE_OBSTACLE_NUDGE m_ObstacleNudgeAllowed, AVOIDANCE_POINT m_AvoidPointAllowed).
    // CFreeFlightBehavior passes the thrust manager's AutoAvoidance, CGotoBehavior
    // `DisableAvoidance == 0`.
    void SetAvoidanceAllowed(int value, int mask);

    void SetDeltaTime(float value) { m_DeltaTime = value; }

private:
    // The behavior type id: each factory passes its CBehaviorTypeDesc's m_TypeID to the
    // constructor, which forwards it here. Nothing reads it back.
    int m_TypeID;
    unsigned m_OwnerID;               // BindContext's owner->GetID()
protected:
    // OnEvaluateReadiness's result, stored and returned by every override.
    BehaviorReadiness m_Readiness;
    int m_UpdateResult;               // OnUpdate's result; GetStatus returns it
    IObjRW* m_OwnerContext;           // the owner (BindContext's first argument)
    IObjDB* m_ObjectDB;               // set by SetObjectDB
    // The per-tick delta. IBehaviorManager::UpdateBehaviorTick stores a float accumulator of
    // its own here right before OnUpdate; OnEngage zeroes it.
    float m_DeltaTime;
    IBehaviorManager* m_BehaviorMgr;  // the owning manager (BindContext)
    SystemManager* m_SysMgr;          // the owner's SystemManager (BindContext)
    // BehaviorStateFlags bits: BEHAVIOR_FLAG_DISENGAGE_REQUESTED is cleared by OnEngage and set
    // by ReleaseDirectiveTarget; BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED is set by the OnApplyDirective
    // overrides that accept a directive and cleared by CancelNotify.
    unsigned char m_StateFlags;
    // Only ever zeroed (constructor, OnDisengage); every OnEvaluateReadiness answers
    // BEHAVIOR_READINESS_DISABLED while it is set.
    unsigned char m_Disabled;

public:
    void ReleaseDirectiveTarget();
};
