// IBehaviorManager, the per-ship object that owns the behaviors, the current directive and the
// notification queue, and ticks the active behavior.
//
// The exported behavior-control API, UpdateBehaviorTick, the notification queue and the one
// virtual OnEvent are here, and ConnectObjectDB. The class is declared in
// IBehaviorManager.h.
//
// Retail: Common.dll, Common\Ai\IBehaviorManager.cpp.

#include "Common/IObjInspectImpl.h"
#include "Port/BitCast.h"
#include "Behavior.h"
#include "AI/Behaviors/DockBehavior.h"

#include "Common/AISteer.h"
#include "Common/IObjDB.h"
#include "Common/Csys.h"
#include "X86Math/X86Math.h"
#include "AITargetList.h"

#include "Common/CmnMisc.h"
#include "Common/NewCharDB.h"
#include "Common/PubStateGraph.h"
#include "Common/PubAI.h"
#include "Common/PathfindManager.h"
#include "Server/IServerTypes.h" // SetManeuverInfo, OnEvent's EVENT_SET_MANEUVER payload
#include "Common/Universe.h"
#include "DACOM/DACOM.h"
#include "AISteerInternal.h"  // the free AI geometry functions

// Types and helpers local to this file.
namespace
{
    // The one local with a destructor in IBehaviorManager::UpdateBehaviorTick: it holds
    // &m_Sys->Timers after the tick has set the table's keep-cache flag, and clears the flag
    // again on every exit.
    struct TimerTableKeepCacheScope
    {
        explicit TimerTableKeepCacheScope(SystemManagerTimerTable* inTable)
            : Table(inTable)
        {
        }

        // Retail: 0x062d3410
        ~TimerTableKeepCacheScope()
        {
            Table->SetKeepCache(0);
        }

        TimerTableKeepCacheScope(TimerTableKeepCacheScope const&) = delete;
        TimerTableKeepCacheScope& operator=(TimerTableKeepCacheScope const&) = delete;

        SystemManagerTimerTable* Table;
    };
} // namespace

#include <intrin.h>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <new>

// CBehavior::OnEvaluateReadiness takes a float: UpdateBehaviorTick passes the m_ElapsedTime
// accumulator.

// ============================================================================
// IBehaviorManager — constructor / destructor (not exported)
// ============================================================================

// Retail: 0x062d2220
IBehaviorManager::IBehaviorManager(IObjRW* owner)
{
    // Port-only: the fields the original's constructor never writes are zeroed first, so the
    // state is deterministic; the original's own stores follow in its order.
    memset(m_BehaviorScores, 0, sizeof(m_BehaviorScores));
    m_ElapsedTime = 0.0f;
    m_ScanState = 0;
    for (int index = 0; index < 21; ++index)
        m_BehaviorDispatchTable[index] = nullptr;
    m_CombatAIFlags = 0;

    // The current-directive storage (two zero dwords and a -1), the attack-override timer pair.
    int const minusOne = -1;
    m_DirectiveStorage.Kind = DIRECTIVE_INFO_CANCEL;
    m_DirectiveStorage.Priority = pub::AI::DIR_PRI_NONE;
    m_DirectiveStorage.BehaviorID = (unsigned int)minusOne;
    m_AttackOverrideTimer = 0.0f;
    m_AttackOverridePeriod = 1.0f;

    // The notification queue. The original copies the low byte of the constructor argument into
    // the allocator byte, which nothing reads; here it starts at zero. Then the self-linked
    // sentinel node and a zero count.
    m_NotificationQueueAllocator = 0;
    InitNotificationQueue();

    m_AllowUserSteering = 1;
    m_DockingPortFlag = 0;
    m_DockingPortStatus = DOCKING_PORT_STATUS_NONE;
    m_TickSuppressedFlag = 0;
    m_StateGraph = nullptr;

    // Bind m_OwnerWatcher to the owner.
    m_OwnerWatcher.Set(owner != nullptr ? static_cast<CWatchable const*>(owner) : nullptr);

    // The original ORs bit 0 into a byte it never initialises; here it was zeroed above, so
    // the result is 1.
    m_ObjectDB = nullptr;
    m_Pathfind = nullptr;
    m_BehaviorDirty = 0;
    m_ScanState = 1;
    m_CombatAIFlags = (unsigned char)(m_CombatAIFlags | COMBAT_AI_FLAG_TARGETING);
    for (int index = 0; index < 5; ++index)
        m_DirectiveCallbacks[index] = nullptr;
    m_ContentCbPtr = nullptr;
    m_PendingDirectiveResult = pub::AI::DIRECTIVE_RESULT_COMPLETED;
    m_PendingCompletedBehavior = BEHAVIOR_NONE;

    // PathfindManager's constructor queries the owner object without a null test.
    m_Pathfind = new PathfindManager(this);

    m_Sys = new SystemManager();
    (void)m_Sys->Init(owner, this);

    // Build all 21 behaviours and bind each one; no null test on the CreateBehavior result.
    for (int index = 0; index < 21; ++index)
    {
        m_BehaviorDispatchTable[index] = CreateBehavior(index);
        (void)m_BehaviorDispatchTable[index]->SetContext(owner, this, m_Sys);
    }

    m_CurrentBehaviorIndex = BEHAVIOR_NULL;

    // Three phase offsets, each `(float)rand() * (1/32768) * period`, rand() called in this
    // order. Periods: 3.0f, 0.2f, 1.0f. m_ElapsedTime and the attack period are rewritten
    // between the draws; the period ends as 1.0f.
    m_ReevaluateTimer = (float)std::rand() * (1.0f / 32768.0f) * 3.0f;
    m_ElapsedTime = 0.0f;
    m_AttackOverridePeriod = 1.0f;
    m_BehaviorDeltaTime = (float)std::rand() * (1.0f / 32768.0f) * 0.2f;
    m_AttackOverrideTimer = (float)std::rand() * (1.0f / 32768.0f) * 1.0f;
    m_AttackOverridePeriod = 1.0f;

    // IsPlayer on the owner.
    if (owner != nullptr && owner->IsPlayer())
        m_DefaultBehaviorIndex = BEHAVIOR_FREE_FLIGHT;
    else
        m_DefaultBehaviorIndex = BEHAVIOR_IDLE;

    m_LevelCameraFlag = 1;
    m_LastCommandedDirection.x = 0.0f;
    m_LastCommandedDirection.y = 0.0f;
    m_LastCommandedDirection.z = 0.0f;
    m_ShipUpDirFlag = 0;
    m_ShipUpDirection.x = 0.0f;
    m_ShipUpDirection.y = 1.0f;
    m_ShipUpDirection.z = 0.0f;
    m_CameraUp.x = 0.0f;
    m_CameraUp.y = 1.0f;
    m_CameraUp.z = 0.0f;
    m_UserTurningInputState = 0;
    m_CameraLevelStatus = CAMERA_MODE_NORMAL;
    m_ManeuverMask = 0;
    m_LockManeuversByte = 0;
    m_InSightsTargetID = 0;
    m_TurnSensitivity = 0.75f;
    m_ContentCbCreationType = pub::AI::CContentCallback::CREATION_NONE;
}

// Retail: 0x062d2530
IBehaviorManager::~IBehaviorManager()
{
    if (m_CurrentBehaviorIndex != BEHAVIOR_NONE)
        m_CurrentBehaviorIndex = BEHAVIOR_NONE;

    // PathfindManager's destructor releases its two BaseWatchers.
    delete m_Pathfind;
    m_Pathfind = nullptr;

    delete m_Sys;
    m_Sys = nullptr;

    // Each behavior through its virtual destructor.
    for (int index = 0; index < 21; ++index)
    {
        if (m_BehaviorDispatchTable[index] != nullptr)
        {
            delete m_BehaviorDispatchTable[index];
            m_BehaviorDispatchTable[index] = nullptr;
        }
    }

    // Each queued node is unlinked and freed, then the sentinel.
    ClearNotificationQueue();

    // m_OwnerWatcher's destructor then unlinks this manager from the owner's chain.
}

// Retail: 0x062d2830
void IBehaviorManager::ConnectObjectDB(IObjDB* objectDB)
{
    m_ObjectDB = objectDB;

    // Stops at the first null entry; the database is re-read from m_ObjectDB on every pass.
    for (int index = 0; index < 21; ++index)
    {
        if (m_BehaviorDispatchTable[index] == nullptr)
            break;
        m_BehaviorDispatchTable[index]->SetObjectDB(m_ObjectDB);
    }

    m_Sys->SetSharedListHead(objectDB);
    m_Pathfind->SetObjectDB(objectDB);
}

// ============================================================================
// IBehaviorManager — exported methods
// ============================================================================

// Retail: 0x062d43e0
bool IBehaviorManager::AllowHeadTracking()
{
    // No null test on the entry; the constructor fills all 21 slots.
    if (m_CurrentBehaviorIndex == BEHAVIOR_NONE)
        return false;
    return m_BehaviorDispatchTable[m_CurrentBehaviorIndex]->AllowHeadTracking();
}

// Retail: 0x062d43c0
bool IBehaviorManager::CancelBehavior(CancelRequestType request)
{
    // No null test on the entry.
    if (m_CurrentBehaviorIndex == BEHAVIOR_NONE)
        return true;
    CBehavior* const current = m_BehaviorDispatchTable[m_CurrentBehaviorIndex];
    return current->CancelBehavior(request);
}

// Retail: 0x062d4a90
bool IBehaviorManager::EnableAllManeuvers()
{
    m_ManeuverMask = 0;
    return true;
}

// Retail: 0x062d4a40
bool IBehaviorManager::EnableManeuver(int maneuver, bool enable)
{
    // Only maneuver == -1 is rejected; the bit is `2 << (maneuver & 0x1f)`, i.e. bit
    // (maneuver+1) mod 32, not bit maneuver -- the same scheme ExternalPlayerEvaluate reads.
    if (maneuver == -1)
        return false;
    unsigned bit = 2u << ((unsigned)maneuver & 0x1f);
    if (enable) {
        m_ManeuverMask &= ~bit;
    } else {
        m_ManeuverMask |= bit;
    }
    return true;
}

// Retail: 0x062d3f40
EvaluateResult IBehaviorManager::ExternalPlayerEvaluate(int playerIndex)
{
    // When the player may use the maneuver, calls m_BehaviorDispatchTable[playerIndex]'s
    // Evaluate with the raw bits of m_ElapsedTime in place of the argument; no null test on the
    // entry.
    if (!((m_LockManeuversByte == 0 || playerIndex == m_CurrentBehaviorIndex) &&
        ((m_ManeuverMask & (2u << ((unsigned int)playerIndex & 0x1f))) == 0)))
        return EVAL_SKIP;

    CBehavior* const current = m_BehaviorDispatchTable[playerIndex];
    unsigned int const contextParam = BitCast<unsigned int>(m_ElapsedTime);
    return current->Evaluate(contextParam);
}

// Retail: 0x062d4310
bool IBehaviorManager::GetCameraLevelStatus()
{
    if (m_CameraLevelStatus == CAMERA_MODE_LEVEL)
        return m_LevelCameraFlag != 0;
    return false;
}

// Retail: 0x062d4a30
float IBehaviorManager::GetClosestTrailingShip() const
{
    // No null test; the constructor always builds m_Sys.
    return GetAITargetList(m_Sys)->GetClosestTrailingShipDistance();
}

// Retail: 0x062d3e70
IDirectiveInfo const* IBehaviorManager::GetCurrentDirective()
{
    return &m_DirectiveStorage;
}

// Retail: 0x062d49d0
IObjRW const* IBehaviorManager::GetDebuggerTarget() const
{
    // The current behavior's GetTarget, no null test on the entry; the fallback is the
    // targeting's GetTarget.
    if (m_CurrentBehaviorIndex == BEHAVIOR_NONE)
        return nullptr;
    IObjRW const* const target = m_BehaviorDispatchTable[m_CurrentBehaviorIndex]->GetTarget();
    if (target != nullptr)
        return target;
    return m_Sys->Targeting.GetTarget();
}

// Retail: 0x062d4b30
bool IBehaviorManager::GetDockingPort(IObjRW const*& outPort, int& outIndex)
{
    // Every failure path leaves outPort / outIndex untouched.
    if (m_CurrentBehaviorIndex != BEHAVIOR_DOCK || m_DockingPortFlag == 0 || m_DockingPortStatus != DOCKING_PORT_STATUS_DOCK)
        return false;

    // The CDockBehavior entry is null-tested, as in the original.
    CDockBehavior const* const dock = static_cast<CDockBehavior const*>(m_BehaviorDispatchTable[BEHAVIOR_DOCK]);
    if (dock == nullptr)
        return false;

    // The dock behavior's watched target, as an IObjRW.
    CWatchable const* const watched = dock->GetTargetWatcher().Target();
    outPort = watched != nullptr ? static_cast<IObjRW const*>(watched) : nullptr;
    outIndex = dock->GetDockPortIndex();
    return true;
}

// Retail: 0x062d4a10
unsigned IBehaviorManager::GetParentID()
{
    // Through the own target record's iface; no null test.
    return m_Sys->SelfTarget.Iface->GetID();
}

// Retail: 0x062d4430
void IBehaviorManager::GetPersonality(pub::AI::Personality& outPersonality)
{
    // No m_Sys test; the constructor always builds it.
    outPersonality = m_Sys->PersonalityData;
}

// Retail: 0x062d2b00
pub::AI::ScanResponse IBehaviorManager::GetScanResponse(Uint type)
{
    return m_Sys->Targeting.GetScanResponse(type);
}

// Retail: 0x062d4370
const Vector IBehaviorManager::GetShipUpDirection()
{
    return m_ShipUpDirection;
}

IStateGraph const* IBehaviorManager::GetStateGraph()
{
    return m_StateGraph;
}

SystemManager* IBehaviorManager::GetSys()
{
    return m_Sys;
}

// Retail: 0x062d43b0
bool IBehaviorManager::GetUserTurningInputState()
{
    return m_UserTurningInputState != 0;
}

// Retail: 0x062d4b90
bool IBehaviorManager::LockManeuvers(bool lock)
{
    // Writes m_LockManeuversByte only; m_ManeuverMask is untouched.
    m_LockManeuversByte = lock;
    return true;
}

// Retail: 0x062d2890
void IBehaviorManager::RefreshStateGraph()
{
    // Re-applies the graph by its id, forced.
    if (m_StateGraph != nullptr)
    {
        int graphID = m_StateGraph->ID;
        SetStateGraph(graphID, true);
    }
}

// Retail: 0x062d3b10
void IBehaviorManager::ResetCurrentBehaviorDirection()
{
    m_BehaviorDirty = 1;
    // No BEHAVIOR_NONE test here, unlike every sibling: with no current behavior the original
    // reads m_TickSuppressedFlag and its padding as the entry. Only the loaded pointer is
    // null-tested.
    CBehavior* const behaviorObj = m_BehaviorDispatchTable[m_CurrentBehaviorIndex];
    if (behaviorObj != nullptr)
    {
        Vector zeroDir = {0.0f, 0.0f, 0.0f};
        behaviorObj->SetDirection(zeroDir);
    }
    m_LastCommandedDirection.x = 0.0f;
    m_LastCommandedDirection.y = 0.0f;
    m_LastCommandedDirection.z = 0.0f;
}

// Retail: 0x062da4d0
void IBehaviorManager::SetCameraMode(IBehaviorManager::IBehaviorCameraMode mode)
{
    m_CameraLevelStatus = mode;
}

// Retail: 0x062d3ef0
void IBehaviorManager::SetContentCallback(pub::AI::CContentCallback* callback)
{
    m_ContentCbPtr = callback;
    if (callback != nullptr)
    {
        m_ContentCbCreationType = (unsigned)callback->GetCreationType();
    }
}

// Retail: 0x062d3d70
bool IBehaviorManager::SetCurrentDirective(IDirectiveInfo const& dir,
                                              pub::AI::CBaseOp const* op)
{
    // The directive is stored first; every branch reads it back.
    m_DirectiveStorage = dir;

    if (dir.Kind == DIRECTIVE_INFO_CANCEL)
    {
        // No directive: cancel the current behavior (no null test on the table entry), fall
        // back to m_DefaultBehaviorIndex, then drop the follow leader.
        m_DirectiveStorage.BehaviorID = 0;
        if (m_CurrentBehaviorIndex != BEHAVIOR_NONE)
            m_BehaviorDispatchTable[m_CurrentBehaviorIndex]->CancelNotify();
        SetCurrentBehavior((int)m_DefaultBehaviorIndex, false, nullptr);
        m_Sys->FormationLeaders.SetFollowLeader(nullptr);
        return true;
    }

    // Switch straight to the behavior index the directive carries; the result is discarded.
    if (m_DirectiveStorage.Priority == pub::AI::DIR_PRI_LOW && dir.Kind == DIRECTIVE_INFO_BEHAVIOR)
    {
        SetCurrentBehavior((int)dir.BehaviorID, false, op);
        return true;
    }

    // No null test.
    for (int index = 0; index < 21; ++index)
        m_BehaviorDispatchTable[index]->CancelNotify();

    // A behavior directive forces the stored behavior and returns SetCurrentBehavior's own
    // result.
    if (m_DirectiveStorage.Kind == DIRECTIVE_INFO_BEHAVIOR)
        return SetCurrentBehavior((int)m_DirectiveStorage.BehaviorID, true, op);

    SetCurrentBehavior((int)m_DefaultBehaviorIndex, false, nullptr);
    return true;
}

// Retail: 0x062d3eb0
void IBehaviorManager::SetDirectiveCallback(pub::AI::CDirectiveCallback* callback)
{
    // With all 5 slots full and none matching, the callback is dropped.
    for (int i = 0; i < 5; ++i)
    {
        if (m_DirectiveCallbacks[i] == nullptr || m_DirectiveCallbacks[i] == callback)
        {
            m_DirectiveCallbacks[i] = callback;
            return;
        }
    }
}

// Retail: 0x062d3f10
void IBehaviorManager::ClearDirectiveCallback(pub::AI::CDirectiveCallback* callback)
{
    // Unlike SetDirectiveCallback this does not stop at the first match; all 5 slots are
    // scanned.
    for (int i = 0; i < 5; ++i)
    {
        if (m_DirectiveCallbacks[i] == callback)
        {
            m_DirectiveCallbacks[i] = nullptr;
        }
    }
}

// Retail: 0x062d3e80
pub::AI::OpRtype IBehaviorManager::SetDirectivePriority(
    pub::AI::DirectivePriority priority)
{
    if (m_DirectiveStorage.Kind != DIRECTIVE_INFO_CANCEL)
    {
        m_DirectiveStorage.Priority = priority;
        return pub::AI::OP_R_TYPE_ACCEPTED;
    }
    return pub::AI::OP_R_TYPE_NO_DIRECTIVE;
}

// Retail: 0x062d4400
void IBehaviorManager::SetPersonality(pub::AI::Personality const& personality)
{
    // No m_Sys test; the constructor always builds it.
    m_Sys->PersonalityData = personality;
    // Rebuilds the weapon fire-control config, the eleven Personality-derived timer thresholds
    // and the RepairManager's helper thresholds.
    m_Sys->NotifyPersonalityChanged();
}

// Retail: 0x062d4350
void IBehaviorManager::SetShipUpDirection(Vector const& dir)
{
    m_ShipUpDirection = dir;
}

// Retail: 0x062d28b0
void IBehaviorManager::SetStateGraph(int graphID, bool force)
{
    if (m_StateGraph != nullptr)
    {
        int currentGraphID = m_StateGraph->ID;
        if (currentGraphID == graphID && !force)
            return;
    }

    // The owner object (called with no null test): for the player the graph id becomes 0 and
    // COMBAT_AI_FLAG_TARGETING is cleared.
    int effectiveGraphID = graphID;
    IObjInspect const* const self = OwnerObject();
    if (self->IsPlayer())
    {
        m_CombatAIFlags &= (unsigned char)~COMBAT_AI_FLAG_TARGETING;
        effectiveGraphID = 0;
    }

    // A type in OBJ_SOLAR_NO_WAYPOINT_MASK clears COMBAT_AI_FLAG_TARGETING too. The original
    // reuses force's storage for the type, so it starts as force.
    unsigned int type = (unsigned int)force;
    OwnerObject()->GetType(type);
    if ((type & OBJ_SOLAR_NO_WAYPOINT_MASK) != 0)
        m_CombatAIFlags &= (unsigned char)~COMBAT_AI_FLAG_TARGETING;

    IStateGraph const* newGraph = pub::StateGraph::GetStateGraphInternal(effectiveGraphID);
    if (newGraph == m_StateGraph)
        return;
    m_StateGraph = const_cast<IStateGraph*>(newGraph);
    if (newGraph == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
              "E:\\FL\\Scratch\\Source\\Common\\Ai\\IBehaviorManager.cpp", 0xce,
              "IBehaviorManager: state graph not found in database!");
        return;
    }

    IDirectiveInfo dir;
    dir.Kind = DIRECTIVE_INFO_CANCEL;
    dir.Priority = pub::AI::DIR_PRI_NONE;
    dir.BehaviorID = (unsigned)(-1);
    SetCurrentDirective(dir, nullptr);
}

// Retail: 0x062d4aa0
void IBehaviorManager::SetTurnSensitivity(float sensitivity)
{
    // Clamp to [0, 0.9] (unordered gives 0), then store 1.0 - clamped: the stored field is an
    // inverted factor, read by GetTurnSensitivityFactor. The original's third (`<= 0` again)
    // test is dead.
    m_TurnSensitivity = sensitivity;
    if (!(m_TurnSensitivity > 0.0f)) {
        m_TurnSensitivity = 0.0f;
    } else if (!(m_TurnSensitivity < 0.9f)) {
        m_TurnSensitivity = 0.9f;
    }
    m_TurnSensitivity = 1.0f - m_TurnSensitivity;
}

// Retail: 0x062d4b20
float IBehaviorManager::GetTurnSensitivityFactor() const
{
    return m_TurnSensitivity;
}

// Retail: 0x062d43a0
void IBehaviorManager::SetUserTurningInputState(bool state)
{
    m_UserTurningInputState = state ? 1 : 0;
}

// Retail: 0x062d4330
void IBehaviorManager::SubmitCameraUp(Vector const& up)
{
    m_CameraUp = up;
}

// Retail: 0x062d3c60
void IBehaviorManager::UpdateCurrentBehaviorAfterburner(bool on)
{
    if (m_CurrentBehaviorIndex == BEHAVIOR_NONE)
        return;
    CBehavior* const current = m_BehaviorDispatchTable[m_CurrentBehaviorIndex];
    if (current == nullptr)
        return;
    m_BehaviorDirty = 1;
    current->SetAfterburner(on);
}

// Retail: 0x062d3d40
void IBehaviorManager::UpdateCurrentBehaviorAutoAvoidance(bool on)
{
    m_Sys->Thrust.SetAutoAvoidance(on);
}

// Retail: 0x062d3cf0
void IBehaviorManager::UpdateCurrentBehaviorAutoLevel(bool on)
{
    m_Sys->Thrust.SetSteeringFallbackFlag(on ? 1 : 0);

    Vector zeroDir = {0.0f, 0.0f, 0.0f};
    UpdateCurrentBehaviorDirection(zeroDir);
}

// Retail: 0x062d3cc0
void IBehaviorManager::UpdateCurrentBehaviorBrakeReverse(bool on)
{
    if (m_CurrentBehaviorIndex == BEHAVIOR_NONE)
        return;
    CBehavior* const current = m_BehaviorDispatchTable[m_CurrentBehaviorIndex];
    if (current == nullptr)
        return;
    m_BehaviorDirty = 1;
    current->BrakeReverse(on);
}

// Retail: 0x062d3be0
void IBehaviorManager::UpdateCurrentBehaviorCruise(bool on)
{
    if (m_CurrentBehaviorIndex == BEHAVIOR_NONE)
        return;
    CBehavior* const current = m_BehaviorDispatchTable[m_CurrentBehaviorIndex];
    if (current == nullptr)
        return;

    if (m_Pathfind != nullptr && m_Pathfind->IsCruiseUnobstructed())
    {
        m_BehaviorDirty = 1;
        current->SetCruise(on);
        return;
    }

    // Otherwise the owner plays ship voice 4; no null test on the owner.
    ObjAffectOf(OwnerObject())->PlayShipVoice(4, 0);
}

// Retail: 0x062d3690
void IBehaviorManager::UpdateCurrentBehaviorDirection(Vector const& dir)
{

    // x and y clamped to [-1, 1] against the doubles -1.0 and 1.0, NaN kept. z is not
    // clamped.
    Vector clamped = dir;
    if (clamped.x < -1.0) clamped.x = -1.0f;
    if (clamped.x > 1.0) clamped.x = 1.0f;
    if (clamped.y < -1.0) clamped.y = -1.0f;
    if (clamped.y > 1.0) clamped.y = 1.0f;

    // Unordered counts as not equal.
    bool const isZero = (((double)clamped.z * clamped.z + (double)clamped.y * clamped.y) +
                          (double)clamped.x * clamped.x) == 0.0;
    m_UserTurningInputState = isZero ? 0 : 1;

    // 0.707f and 0.1f.
    float const levelThreshold = BitCast<float>(0x3f34fdf4u);
    float const blend = BitCast<float>(0x3dcccccdu);

    if (m_CurrentBehaviorIndex != BEHAVIOR_NONE && m_BehaviorDispatchTable[m_CurrentBehaviorIndex] != nullptr)
    {
        CBehavior* const behaviorObj = m_BehaviorDispatchTable[m_CurrentBehaviorIndex];
        m_BehaviorDirty = 1;   // stored before the m_CameraLevelStatus branch

        if (m_CameraLevelStatus != CAMERA_MODE_LEVEL || m_LevelCameraFlag == 0)
        {
            m_ShipUpDirFlag = 0;
            behaviorObj->SetDirection(clamped);
        }
        else
        {
            // The owner ship (unguarded).
            IObjInspect const* const ship = OwnerObject();
            Matrix const shipRotation = ship->GetTransform().rotation;

            Matrix frame;
            frame.e[0][0] = 1.0f;
            frame.e[1][1] = 1.0f;
            frame.e[2][2] = 1.0f;

            if (m_LevelCameraFlag != 0)
            {
                // The original takes a second GetTransform copy.
                Matrix const shipRotation2 = ship->GetTransform().rotation;
                if (isZero)
                {
                    // The dot with world up stays unrounded; skips unless the threshold is
                    // strictly greater.
                    Vector const worldUp{ 0.0f, 1.0f, 0.0f };
                    Vector const column2 = MatrixColumn2(shipRotation2);
                    double const dotUp = ((double)column2.z * worldUp.z +
                                          (double)column2.y * worldUp.y) +
                                         (double)column2.x * worldUp.x;
                    if (levelThreshold > std::fabs(dotUp))
                    {
                        // The same re-level RelevelShipUpDirection does. The original builds
                        // the (0, 1, 0) temporary in frame's first three floats, so they are
                        // clobbered too.
                        m_LevelCameraFlag = 0;
                        if (m_Sys->Thrust.CheckSteeringGate())
                        {
                            frame.e[0][0] = 0.0f;
                            frame.e[0][1] = 1.0f;
                            frame.e[0][2] = 0.0f;
                            m_ShipUpDirection = Vector{ 0.0f, 1.0f, 0.0f };
                            m_ShipUpDirFlag = 0;
                        }
                        m_LevelCameraFlag = 1;
                    }
                }
            }
            // With the stick deflected, the up hint is the camera's up.
            if (!isZero)
                m_ShipUpDirection = m_CameraUp;

            // Threshold = (float)(0.1f + 0.707f).
            Vector const forward{ -shipRotation.e[0][2], -shipRotation.e[1][2], -shipRotation.e[2][2] };
            Vector const upHint = m_ShipUpDirection;
            float const frameThreshold = (float)((double)blend + levelThreshold);
            Vector steer;
            if (BuildPerpendicularFrame(forward, &frame, frameThreshold, &upHint))
            {
                // shipRotation^T applied to frame's columns 0 and 1.
                CI3DMathEngine* const math = Acquire3DMathEngine();
                Vector const column0{ frame.e[0][0], frame.e[1][0], frame.e[2][0] };
                Vector local0;
                math->TransposeTransform(local0, shipRotation, column0);
                Vector const column1{ frame.e[0][1], frame.e[1][1], frame.e[2][1] };
                Vector local1;
                math->TransposeTransform(local1, shipRotation, column1);

                // The original also computes z = local1.z + local0.z and then overwrites it
                // with the clamped z.
                steer.x = (float)((double)local0.x * clamped.x -
                                             (double)local1.x * clamped.y);
                steer.y = (float)((double)local1.y * clamped.y -
                                             (double)local0.y * clamped.x);
                steer.z = clamped.z;
            }
            else
            {
                steer = Vector{ 0.0f, 0.0f, 0.0f };
            }
            behaviorObj->SetDirection(steer);
        }
    }

    // Always stored, even on early-out.
    m_LastCommandedDirection = clamped;
}

// Retail: 0x062d3bb0
void IBehaviorManager::UpdateCurrentBehaviorEngageEngine(bool on)
{
    // Unlike every sibling UpdateCurrentBehavior* function, this does not set m_BehaviorDirty,
    // as in the original.
    if (m_CurrentBehaviorIndex == BEHAVIOR_NONE)
        return;
    CBehavior* const current = m_BehaviorDispatchTable[m_CurrentBehaviorIndex];
    if (current == nullptr)
        return;
    current->EngageEngine(on);
}

// Retail: 0x062d3c90
void IBehaviorManager::UpdateCurrentBehaviorSlideStrafeBurst(StrafeDir dir)
{
    if (m_CurrentBehaviorIndex == BEHAVIOR_NONE)
        return;
    CBehavior* const current = m_BehaviorDispatchTable[m_CurrentBehaviorIndex];
    if (current == nullptr)
        return;
    m_BehaviorDirty = 1;
    current->SlideStrafeBurst(dir);
}

// Retail: 0x062d3b80
void IBehaviorManager::UpdateCurrentBehaviorThrottle(float throttle)
{
    if (m_CurrentBehaviorIndex == BEHAVIOR_NONE)
        return;
    CBehavior* const current = m_BehaviorDispatchTable[m_CurrentBehaviorIndex];
    if (current == nullptr)
        return;
    m_BehaviorDirty = 1;
    current->SetThrottle(throttle);
}

// Retail: 0x062d3d60
void IBehaviorManager::UpdateLevelCamera(bool enable)
{
    m_LevelCameraFlag = enable ? 1 : 0;
}

// ============================================================================
// IBehaviorManager — notification / delayed-callback queue
// ============================================================================
//
// See NotificationNode (IBehaviorManager.h). The queue's alloc/link/unlink primitives, the
// per-tick expiry walk, and the two delayed-op kinds (QueueNotification/InsertNotification) a
// node's Mode selects.

void IBehaviorManager::InitNotificationQueue()
{
    // A self-referencing sentinel node. The teardown frees it at the end, so it is a separate
    // heap node, not data inside the manager. The head is always dereferenceable and
    // self-pointing when empty.
    m_NotificationQueueHead = AllocNotificationNode(nullptr, nullptr);
    m_NotificationCount = 0;
}

// Retail: 0x062d4cf0
NotificationNode* IBehaviorManager::AllocNotificationNode(
    NotificationNode* nextIfAny, NotificationNode* prevIfAny)
{
    // The original leaves the payload uninitialised for the caller to fill; placement-new
    // keeps BaseWatcher's null invariant, which behaves the same. malloc so the teardown can
    // use free().
    void* mem = malloc(sizeof(NotificationNode));
    NotificationNode* node = new (mem) NotificationNode();
    node->Next = (nextIfAny != nullptr) ? nextIfAny : node;
    node->Prev = (prevIfAny != nullptr) ? prevIfAny : node;
    return node;
}

NotificationNode* IBehaviorManager::InsertNotificationNodeBefore(NotificationNode* anchor)
{
    // AllocNotificationNode plus the caller-side linking the original writes out at both
    // insert sites: insert immediately before anchor.
    NotificationNode* oldPrev = anchor->Prev;
    NotificationNode* node = AllocNotificationNode(anchor, oldPrev);
    anchor->Prev = node;
    oldPrev->Next = node;
    ++m_NotificationCount;
    return node;
}

// Retail: 0x062d46f0
void IBehaviorManager::ReleaseNotificationWatchers(NotificationNode* node)
{
    // Clears each watcher, in reverse member order as the original's inlined payload
    // destructor: InsertTarget first, then QueueTarget.
    node->InsertTarget.Set(nullptr);
    node->QueueTarget.Set(nullptr);
}

// Retail: 0x062d4bf0
void IBehaviorManager::ClearNotificationQueue()
{
    // The original has two copies of this full-queue teardown that differ only in how each
    // releases a node's watchers (both clear them), so they are one body here.
    NotificationNode* sentinel = m_NotificationQueueHead;
    NotificationNode* cur = sentinel->Next;
    while (cur != sentinel)
    {
        NotificationNode* next = cur->Next;
        cur->Prev->Next = cur->Next;
        cur->Next->Prev = cur->Prev;
        ReleaseNotificationWatchers(cur);
        free(cur);
        --m_NotificationCount;
        cur = next;
    }
    free(sentinel);
    m_NotificationQueueHead = nullptr;
    m_NotificationCount = 0;
}

// The list's erase has no body of its own here: its only caller is the destructor's teardown
// loop, and the loop body above is that erase.

// Retail: 0x062d4450
void IBehaviorManager::UpdateNotificationQueue(float dt)
{
    // Walks every real node once, decrementing its Timer by dt; an expired node fires the op
    // its Mode selected, then is unlinked and freed. The sentinel is dereferenced
    // unconditionally.
    NotificationNode* cur = m_NotificationQueueHead->Next;
    while (cur != m_NotificationQueueHead)
    {
        // Positive or unordered timers stay queued; < 0 and == 0 fire.
        cur->Timer -= dt;
        if (cur->Timer > 0.0f || cur->Timer != cur->Timer)
        {
            cur = cur->Next;
            continue;
        }

        // Expired: pass the watched object and Extra with duration 0, which in both callees is
        // the immediate path, never another queue insert.
        if (cur->Mode == NOTIFICATION_MODE_QUEUE)
        {
            QueueNotification(WatchedObject(cur->QueueTarget), cur->Extra, 0.0f);
        }
        else if (cur->Mode == NOTIFICATION_MODE_INSERT)
        {
            InsertNotification(WatchedObject(cur->InsertTarget), cur->Extra, 0.0f);
        }
        // Mode >= 2: the node is simply retired.

        // The successor is read after the dispatch, not before.
        NotificationNode* next = cur->Next;
        cur->Prev->Next = cur->Next;
        cur->Next->Prev = cur->Prev;
        ReleaseNotificationWatchers(cur);
        free(cur);
        --m_NotificationCount;
        cur = next;
    }
}

// Retail: 0x062d4520
void IBehaviorManager::QueueNotification(IObjRW* target, FormationNotification extra, float duration)
{
    // Notify target's formation followers, now or after duration seconds. A duration <= 0 or
    // unordered is the immediate fan-out; only duration > 0 inserts a node, which re-enters
    // here with duration 0 once its timer runs out (NOTIFICATION_MODE_QUEUE). Inverting this
    // gate makes a zero-timer node re-insert itself forever.
    if (duration > 0.0f)
    {
        NotificationNode* node = InsertNotificationNodeBefore(m_NotificationQueueHead);
        node->Mode = NOTIFICATION_MODE_QUEUE;
        node->QueueTarget.Set(target);
        node->InsertTarget.Set(nullptr);
        node->Extra = extra;
        node->Timer = duration;
        return;
    }

    if (target == nullptr)
        return;
    IObjRW* followerBuf[16];
    int const count = target->GetFormationFollowers(followerBuf, 16);
    // Duration 0: each follower's own manager runs the extra switch immediately.
    for (int i = 0; i < count; ++i)
    {
        if (followerBuf[i] != nullptr)
            InsertNotification(followerBuf[i], extra, 0.0f);
    }
}

// Retail: 0x062d4750
void IBehaviorManager::InsertNotification(IObjRW* target, FormationNotification extra, float duration)
{
    // Same dual-mode gate as QueueNotification. The immediate path resolves target's CObject to
    // a CEqObj, fetches its IBehaviorManager and switches on extra; duration > 0 inserts a
    // NOTIFICATION_MODE_INSERT node that re-enters here with duration 0.
    if (duration > 0.0f)
    {
        NotificationNode* node = InsertNotificationNodeBefore(m_NotificationQueueHead);
        node->Mode = NOTIFICATION_MODE_INSERT;
        // QueueTarget watches this manager's own owner when m_OwnerWatcher holds one.
        CWatchable const* selfWatched = m_OwnerWatcher.Target();
        bool const selfValid = (selfWatched != nullptr);
        node->QueueTarget.Set(selfValid ? selfWatched : nullptr);
        node->InsertTarget.Set(target);
        node->Extra = extra;
        node->Timer = duration;
        return;
    }

    if (target == nullptr)
        return;
    CObject const* owner = target->Cobject();
    if (owner == nullptr)
        return;
    // CEqObj-derived objects only.
    CObject* ownerObj = const_cast<CObject*>(owner);
    if (!IsObjectClass(ownerObj, CObject::CLASS_EQ_OBJ))
        return;
    IBehaviorManager* mgr = static_cast<CEqObj*>(ownerObj)->GetBehaviorInterface();
    if (mgr == nullptr)
        return;

    switch (extra)
    {
    case FORMATION_NOTIFY_UPDATE_FORMATION:
        // Only when the target manager's current behavior is Formation.
        // Falls through into FORMATION_NOTIFY_CLEAR_ATTACK, as in the original.
        if (mgr->m_CurrentBehaviorIndex == BEHAVIOR_FORMATION && mgr->m_BehaviorDispatchTable[BEHAVIOR_FORMATION] != nullptr)
        {
            mgr->m_BehaviorDispatchTable[BEHAVIOR_FORMATION]->OnUpdate();
        }
        [[fallthrough]];
    case FORMATION_NOTIFY_CLEAR_ATTACK:
        mgr->m_Sys->FormationLeaders.SetForceAttackFormation(0);
        break;
    case FORMATION_NOTIFY_SET_ATTACK:
        mgr->m_Sys->FormationLeaders.SetForceAttackFormation(1);
        break;
    case FORMATION_NOTIFY_RELAY_CLEAR:
        {
            // Re-enter QueueNotification on mgr with its own object.
            mgr->QueueNotification(mgr->OwnerObject(), FORMATION_NOTIFY_CLEAR_ATTACK, 0.0f);
        }
        break;
    default:
        break;
    }
}

// Retail: 0x062d2b10
void IBehaviorManager::UpdateBehaviorTick(float dt)
{
    if (m_TickSuppressedFlag != 0)
        return;
    if (m_OwnerWatcher.Target() == nullptr)
        return;
    // m_Sys is dereferenced unconditionally past this point, as in the original: the
    // constructor always builds it and only the destructor clears it.

    // The timer table's keep-cache flag makes the AI target list return its cached list. It is
    // held set for the tick body, so the list is built at most once per tick.
    m_Sys->Timers.SetKeepCache(1);
    TimerTableKeepCacheScope const keepCacheScope(&m_Sys->Timers);

    UpdateNotificationQueue(dt);

    if (m_StateGraph == nullptr)
    {
        return;
    }

    m_Sys->Update(dt);
    m_Sys->FormationLeaders.SyncFormationLeader();

    // No null test, as in the original: SystemManager::Update has just re-resolved the iface
    // from the live watched object.
    bool const externalIfaceFlag = m_Sys->SelfTarget.Iface->IsPlayer();

    // COMBAT_AI_FLAG_TARGETING gates both the attack-override timer and the target branch after it.
    if ((m_CombatAIFlags & COMBAT_AI_FLAG_TARGETING) != 0)
        UpdateTargeting(dt);

    // Non-player ships run the auto-turret scan and fire.
    if (!externalIfaceFlag)
    {
        m_Sys->GunGroups.ScanAutoTurretTargets(dt);
        m_Sys->GunGroups.FireAutoTurrets();
    }

    m_Pathfind->Update(dt);

    // The owner object is re-read with no null test, as in the original.
    if (OwnerObject()->IsPlayer())
        ReapplyCommandedDirection();

    if (m_ContentCbPtr != nullptr)
        ReportScanState();

    // ========================================================================
    // The behavior dispatch tail.
    // ========================================================================

    bool reevaluateTimerWrapped = AdvanceBehaviorTimers(dt);
    bool reevaluate = reevaluateTimerWrapped;

    bool const directiveArmed = (m_DirectiveStorage.Kind != DIRECTIVE_INFO_CANCEL) && (m_DirectiveStorage.Priority == pub::AI::DIR_PRI_NONE);

    // Idle always resets m_ReevaluateTimer and counts as a wrap.
    bool currentIsIndex6 = false;
    if (m_CurrentBehaviorIndex == BEHAVIOR_IDLE)
    {
        reevaluateTimerWrapped = true;
        m_ReevaluateTimer = 0.0f;
        reevaluate = true;
        currentIsIndex6 = true;
    }

    // Both guards exit through keepCacheScope.
    if (m_CurrentBehaviorIndex == BEHAVIOR_NONE)
    {
        return;
    }
    CBehavior* currentBehavior = m_BehaviorDispatchTable[m_CurrentBehaviorIndex];
    if (currentBehavior == nullptr)
    {
        return;
    }

    // On a timer wrap, poll the active behavior. BEHAVIOR_READINESS_DONE ends the behavior:
    // back to m_DefaultBehaviorIndex plus a m_DirectiveCallbacks[] fan-out.
    if (reevaluateTimerWrapped)
    {
        // m_ElapsedTime holds this tick's new elapsed time.
        int const polled = currentBehavior->OnEvaluateReadiness(m_ElapsedTime);

        // An armed directive suppresses the wrap-driven re-evaluation.
        if (!currentIsIndex6 && directiveArmed)
            reevaluate = false;

        if (polled == BEHAVIOR_READINESS_DONE)
        {
            // Re-read (and re-tested against -1) because OnEvaluateReadiness may have changed it.
            int const finishedIndex = m_CurrentBehaviorIndex;
            m_PendingDirectiveResult = pub::AI::DIRECTIVE_RESULT_FAILED;
            m_PendingCompletedBehavior = finishedIndex;
            if (finishedIndex != BEHAVIOR_NONE)
                CompleteDirective();
            m_PendingCompletedBehavior = BEHAVIOR_NONE;
            return;
        }
    }

    // The active behavior's status: 2 and 3 force a re-evaluation, 0 forbids one, anything
    // else leaves the wrap's verdict alone.
    int const behaviorStatus = currentBehavior->GetStatus();
    if (behaviorStatus == BEHAVIOR_UPDATE_FINISHED || behaviorStatus == BEHAVIOR_UPDATE_ABORTED)
        reevaluate = true;
    if (behaviorStatus == BEHAVIOR_UPDATE_BUSY)
        reevaluate = false;

    // Two AI-target-list probes on m_Sys->Timers, each forcing a re-evaluation unless the
    // behavior they would switch to is already current. Skipped while a directive is armed.
    if (!directiveArmed)
    {
        if (m_Sys->Timers.IsTimer3Active() && m_CurrentBehaviorIndex != BEHAVIOR_FACE)
            reevaluate = true;
        if (m_Sys->Timers.HasMissileReactionTarget() && m_CurrentBehaviorIndex != BEHAVIOR_EVADE)
            reevaluate = true;
    }

    // The rest is gated on the owner being the player. The owner object is re-read and called
    // with no null test.
    if (OwnerObject()->IsPlayer())
    {
        UpdatePlayerControlState(behaviorStatus);
        reevaluate = false;
    }

    // A locked-maneuvers manager never re-evaluates.
    if (m_LockManeuversByte != 0)
        reevaluate = false;

    if (reevaluate)
        ReevaluateBehavior();

    TickCurrentBehavior(reevaluate);

    // A pending directive result whose behavior is still running, or is Launch, completes now.
    if (m_PendingCompletedBehavior != BEHAVIOR_NONE && (m_PendingCompletedBehavior == m_CurrentBehaviorIndex || m_PendingCompletedBehavior == BEHAVIOR_LAUNCH))
        CompleteDirective();
    m_PendingCompletedBehavior = BEHAVIOR_NONE;

    // keepCacheScope's destructor releases the keep-cache flag on the way out.
}

// The attack-override timer and the current target: fire control, and the in-sights report to
// the content callback.
void IBehaviorManager::UpdateTargeting(float dt)
{
    // The sum is stored rounded but compared unrounded; fmod runs on the rounded value.
    // Only a strictly greater sum wraps and runs UpdateAttackTargetOverride.
    double const sumD = (double)dt + (double)m_AttackOverrideTimer;
    m_AttackOverrideTimer = (float)sumD;
    if (sumD > (double)m_AttackOverridePeriod)
    {
        m_AttackOverrideTimer = (float)std::fmod((double)m_AttackOverrideTimer,
                                                           (double)m_AttackOverridePeriod);
        m_Sys->Targeting.UpdateAttackTargetOverride();
    }

    // Null skips the rest without clearing m_InSightsTargetID.
    IObjRW* const target = m_Sys->Targeting.GetTarget();
    if (target == nullptr)
        return;

    // The original passes the subtarget and dt to the fire-control tick, which reads only the
    // target.
    (void)m_Sys->Targeting.GetSubTarget();
    m_Sys->GunGroups.RunFireControlTick(target);

    ReportTargetInSights(target);
}

// Reports the target to the content callback once it is in sights: aligned outside the -0.7f
// heading cone and within an intercept range of 600. Any failed test zeroes
// m_InSightsTargetID.
void IBehaviorManager::ReportTargetInSights(IObjRW* target)
{
    AITarget* const selfRecord = &m_Sys->SelfTarget;
    bool inSights = false;
    if (m_ContentCbPtr != nullptr
        && !m_Sys->SelfTarget.Iface->IsPlayer()
        && IsAlignedAndOutsideHeadingCone(selfRecord, target, -0.7f)
        && IsWithinInterceptRangeOfIface(selfRecord, target, 600.0f))
    {
        inSights = true;
    }

    if (inSights)
    {
        // GetID is called twice, as in the original.
        if (m_InSightsTargetID != target->GetID())
        {
            unsigned int const targetID = target->GetID();
            m_InSightsTargetID = targetID;
            m_ContentCbPtr->ShipInSightsEvent(targetID);
        }
    }
    else
    {
        m_InSightsTargetID = 0;
    }
}

// For the player a nonzero m_LastCommandedDirection is re-dispatched; NaN still dispatches.
void IBehaviorManager::ReapplyCommandedDirection()
{
    // Unrounded for the compare.
    double const magSq = (double)m_LastCommandedDirection.x * m_LastCommandedDirection.x
                       + (double)m_LastCommandedDirection.y * m_LastCommandedDirection.y
                       + (double)m_LastCommandedDirection.z * m_LastCommandedDirection.z;
    if (magSq != 0.0)
        UpdateCurrentBehaviorDirection(m_LastCommandedDirection);
}

// Scan-state reconciliation: on a change the flag is stored in m_ScanState and reported
// through ScanStateChange.
void IBehaviorManager::ReportScanState()
{
    bool newContentFlag = (m_Sys->Targeting.GetAttackState() == CTargetManager::ATTACK_STATE_COMBAT_OVER) && (m_CurrentBehaviorIndex == BEHAVIOR_GOTO)
                         && (m_DirectiveStorage.Kind == DIRECTIVE_INFO_CANCEL || m_DirectiveStorage.Priority == pub::AI::DIR_PRI_LOW);
    if (newContentFlag != (m_ScanState != 0))
    {
        m_ScanState = newContentFlag ? 1 : 0;
        m_ContentCbPtr->ScanStateChange(newContentFlag);
    }
}

// The three accumulators m_ReevaluateTimer, m_BehaviorDeltaTime and m_ElapsedTime (see
// IBehaviorManager.h). The reevaluation timer's sum is stored first, then wrapped with fmod
// once it reaches 3.0f; returns whether it wrapped. Unordered does not wrap;
// fmod runs on the rounded value.
bool IBehaviorManager::AdvanceBehaviorTimers(float dt)
{
    float const newElapsedTime = dt + m_ElapsedTime;
    double const newReevaluateTimerExt = (double)dt + m_ReevaluateTimer;
    float const newReevaluateTimer = (float)newReevaluateTimerExt;
    m_ReevaluateTimer = newReevaluateTimer;
    m_BehaviorDeltaTime = dt + m_BehaviorDeltaTime;
    m_ElapsedTime = newElapsedTime;
    if (!(newReevaluateTimerExt >= 3.0))
        return false;
    m_ReevaluateTimer = (float)std::fmod((double)newReevaluateTimer, 3.0);
    return true;
}

// Ends the directive: cancels the stored directive, switches to m_DefaultBehaviorIndex (forced)
// and reports m_PendingCompletedBehavior and m_PendingDirectiveResult to the directive
// callbacks.
void IBehaviorManager::CompleteDirective()
{
    m_DirectiveStorage.Kind = DIRECTIVE_INFO_CANCEL;
    SetCurrentBehavior((int)m_DefaultBehaviorIndex, true, nullptr);
    NotifyDirectiveCallbacks();
}

// The player's ship: a finished or aborted behavior is abandoned, then m_AllowUserSteering,
// m_DockingPortFlag and m_DockingPortStatus are set from the running behavior.
void IBehaviorManager::UpdatePlayerControlState(int behaviorStatus)
{
    // On the player's own ship a status 2 or 3 behavior is abandoned right away.
    if (behaviorStatus == BEHAVIOR_UPDATE_FINISHED || behaviorStatus == BEHAVIOR_UPDATE_ABORTED)
        SetCurrentBehavior((int)m_DefaultBehaviorIndex, true, nullptr);

    // Defaults, overwritten below.
    m_AllowUserSteering = 1;
    m_DockingPortFlag = 0;
    m_DockingPortStatus = DOCKING_PORT_STATUS_NONE;

    // Free flight has no docking-probe handling.
    if (m_CurrentBehaviorIndex == BEHAVIOR_NONE || m_CurrentBehaviorIndex == BEHAVIOR_FREE_FLIGHT)
        return;

    // The entry is called with no null test.
    CBehavior* const active = m_BehaviorDispatchTable[m_CurrentBehaviorIndex];
    m_AllowUserSteering = active->AllowUserSteering() ? 1 : 0;
    if (behaviorStatus == BEHAVIOR_UPDATE_BUSY || m_LockManeuversByte != 0)
        m_DockingPortFlag = 1;

    // Resolve the docking target; the source depends on the running behavior.
    IObjRW* target = nullptr;
    bool proximityGated = false;
    if (m_CurrentBehaviorIndex == BEHAVIOR_DOCK)
    {
        target = active->GetDockTarget();
    }
    else if (m_CurrentBehaviorIndex == BEHAVIOR_FORMATION)
    {
        proximityGated = true;
        target = FindLeaderDockTarget();
    }

    if (target == nullptr)
        return;

    unsigned targetType = 0;
    target->GetType(targetType);

    // The leader path also requires the target within range.
    if (proximityGated && !IsWithinDockProbeRange(target))
        return;

    m_DockingPortStatus = ((targetType & OBJ_TRADELANE_RING) != 0)
                              ? DOCKING_PORT_STATUS_TRADELANE
                              : DOCKING_PORT_STATUS_DOCK;
}

// The docking target of the formation leader, or null when it has none.
IObjRW* IBehaviorManager::FindLeaderDockTarget()
{
    // The formation leader as an IObjRW.
    IObjRW* const partner = m_Sys->FormationLeaders.GetCurrentLeader();
    if (partner == nullptr)
        return nullptr;

    if (!SinglePlayer())
    {
        // Multiplayer asks the partner for its own current target.
        IObjRW* target = nullptr;
        if (partner->GetBehaviorID() == BEHAVIOR_DOCK)
            partner->GetTarget(target);
        return target;
    }

    // Single player reaches through the partner ship's own behavior manager and asks its dock
    // behavior.
    CObject const* const partnerObj = partner->Cobject();
    if (partnerObj == nullptr || !IsObjectClass(partnerObj, CObject::CLASS_SHIP))
        return nullptr;
    IBehaviorManager* const partnerMgr =
        static_cast<CEqObj*>(const_cast<CObject*>(partnerObj))->GetBehaviorInterface();
    // The manager is null-tested, its Dock entry is not.
    if (partnerMgr == nullptr || partnerMgr->m_CurrentBehaviorIndex != BEHAVIOR_DOCK)
        return nullptr;
    return partnerMgr->m_BehaviorDispatchTable[BEHAVIOR_DOCK]->GetDockTarget();
}

// True when the target is within 1000 units of the owner (squared 1.0e6f); strict `<`,
// unordered fails.
bool IBehaviorManager::IsWithinDockProbeRange(IObjRW* target)
{
    // Both GetPosition calls in this order; the sum stays in double.
    Vector const& selfPos = OwnerObject()->GetPosition();
    Vector const& tgtPos = target->GetPosition();
    double const dx = (double)tgtPos.x - selfPos.x;
    double const dy = (double)tgtPos.y - selfPos.y;
    double const dz = (double)tgtPos.z - selfPos.z;
    return ((dz * dz + dy * dy) + dx * dx) < 1000000.0f;
}

// Re-evaluation: score all 21 candidates, then pick one -- deterministically if any scored
// exactly 1.0, otherwise by a weighted random draw over the prefix sums. With none eligible,
// any armed directive is retired and m_DefaultBehaviorIndex is set unless it is already current.
void IBehaviorManager::ReevaluateBehavior()
{
    bool foundUnityWeight = false;
    int const scoreCount = ScoreCandidateBehaviors(foundUnityWeight);

    if (scoreCount == 0)
    {
        if (m_DirectiveStorage.Kind == DIRECTIVE_INFO_BEHAVIOR)
        {
            m_PendingDirectiveResult = pub::AI::DIRECTIVE_RESULT_FAILED;
            m_PendingCompletedBehavior = (int)m_DirectiveStorage.BehaviorID;
            m_DirectiveStorage.Kind = DIRECTIVE_INFO_CANCEL;
        }
        if (m_CurrentBehaviorIndex != (int)m_DefaultBehaviorIndex)
            SetCurrentBehavior((int)m_DefaultBehaviorIndex, false, nullptr);
        return;
    }

    if (foundUnityWeight)
    {
        // The draw is skipped and the last entry scoring exactly 1.0 wins.
        int chosen = BEHAVIOR_NONE;
        for (int index = 0; index < scoreCount; ++index)
        {
            if (m_BehaviorScores[index].Weight == 1.0)
                chosen = m_BehaviorScores[index].BehaviorIndex;
        }
        SetCurrentBehavior(chosen, false, nullptr);
        return;
    }

    SetCurrentBehavior(DrawWeightedBehavior(scoreCount), false, nullptr);
}

// Scores the 21 candidates into m_BehaviorScores and returns how many are eligible;
// foundUnityWeight tells whether one scored exactly 1.0. The state graph's transition matrix is
// 21x21.
int IBehaviorManager::ScoreCandidateBehaviors(bool& foundUnityWeight)
{
    int scoreCount = 0;
    for (int index = 0; index < 21; ++index)
    {
        CBehavior* const candidate = m_BehaviorDispatchTable[index];

        // The original re-reads m_StateGraph and m_CurrentBehaviorIndex every iteration;
        // OnEvaluateReadiness can change either.
        float weight = m_StateGraph->Weights[m_CurrentBehaviorIndex][index];

        // An armed directive naming this behavior gets a token weight of 0.001f: enough to
        // stay in the running, not enough to beat a real transition.
        if (m_DirectiveStorage.Kind == DIRECTIVE_INFO_BEHAVIOR && (int)m_DirectiveStorage.BehaviorID == index)
            weight = 0.001f;

        // A zero-weight transition is not allowed; the candidate is not polled.
        if (weight == 0.0)
            continue;

        // Polled without a null check. BEHAVIOR_READINESS_NOT_READY..BEHAVIOR_READINESS_DONE
        // are rejected below; anything else keeps the weight.
        int const verdict = candidate->OnEvaluateReadiness(m_ElapsedTime);
        float value;
        if (verdict == BEHAVIOR_READINESS_SELECT)
            value = 1.0f;
        else if (verdict >= BEHAVIOR_READINESS_NOT_READY && verdict <= BEHAVIOR_READINESS_DONE)
            value = 0.0f;
        else
            value = weight;

        // Strictly positive only.
        if (!(value > 0.0))
            continue;

        m_BehaviorScores[scoreCount].Weight = value;
        m_BehaviorScores[scoreCount].BehaviorIndex = index;
        if (value == 1.0)
            foundUnityWeight = true;
        ++scoreCount;
    }
    return scoreCount;
}

// The weighted random draw over the first scoreCount scores; returns the chosen behavior index.
int IBehaviorManager::DrawWeightedBehavior(int scoreCount)
{
    // Prefix sums in place, then draw. The draw adds the float 1.0e-5f widened to a double to
    // the product. The running total stays unrounded while each prefix sum is stored as a
    // float; the total is rounded once.
    double total = 0.0;
    for (int index = 0; index < scoreCount; ++index)
    {
        float const own = m_BehaviorScores[index].Weight;
        m_BehaviorScores[index].Weight = (float)(total + (double)own);
        total = (double)own + total;
    }
    float const totalF = (float)total;

    // One rounding, at the end.
    double const unit = (double)rand() * (double)(1.0f / 32768.0f);
    float const pick = (float)(
        ((double)totalF - (double)(1.0e-5f)) * unit +
        (double)(1.0e-5f));

    // Walk to the first prefix sum strictly greater than the draw. The original walks the
    // 21-entry table rather than this tick's scoreCount scores, so a draw above the last stored
    // prefix sum (only when the eligible weights sum to less than about 1e-5) reads scores of
    // earlier ticks or the members after the table; here the walk stops at the last stored
    // score.
    int picked = 0;
    while (picked < scoreCount - 1 && !(m_BehaviorScores[picked].Weight > pick))
        ++picked;
    int const chosen = m_BehaviorScores[picked].BehaviorIndex;

    // A chosen index of BEHAVIOR_NONE is an assertion failure (a breakpoint); execution past
    // it still makes the SetCurrentBehavior call with it. The bounded walk above only reaches
    // stored scores, so BEHAVIOR_NONE does not occur here.
    if (chosen == BEHAVIOR_NONE)
        __debugbreak();
    return chosen;
}

// Hands the accumulated m_BehaviorDeltaTime to the active behavior every 0.2s, or at once when
// m_BehaviorDirty is set or this tick re-evaluated, then makes the end-of-tick call. The table
// entry is read with no range or null test.
void IBehaviorManager::TickCurrentBehavior(bool reevaluate)
{
    CBehavior* const tickBehavior = m_BehaviorDispatchTable[m_CurrentBehaviorIndex];
    if (m_BehaviorDeltaTime >= 0.2f || m_BehaviorDirty != 0 || reevaluate)
    {
        tickBehavior->SetDeltaTime(m_BehaviorDeltaTime);
        tickBehavior->OnUpdate();
        m_BehaviorDeltaTime = 0.0f;
        m_BehaviorDirty = 0;
    }

    // Unconditional end-of-tick call (the base PostUpdate does nothing).
    tickBehavior->PostUpdate();
}

void IBehaviorManager::NotifyDirectiveCallbacks()
{
    // OnDirectiveComplete gets m_PendingCompletedBehavior first and m_PendingDirectiveResult
    // second.
    for (int index = 0; index < 5; ++index)
    {
        pub::AI::CDirectiveCallback* const cb = m_DirectiveCallbacks[index];
        if (cb != nullptr)
            cb->OnDirectiveComplete(m_PendingCompletedBehavior, m_PendingDirectiveResult);
    }
}

// Retail: 0x062d29a0
void IBehaviorManager::SetDirectiveResult(int completedBehavior, pub::AI::DirectiveResult directiveResult)
{
    m_PendingDirectiveResult = directiveResult;
    m_PendingCompletedBehavior = completedBehavior;
}

// Retail: 0x062d35c0
void IBehaviorManager::RelevelShipUpDirection(bool apply)
{
    if (m_LevelCameraFlag == 0)
        return;

    // The owner ship (unguarded); its rotation is copied before apply is tested.
    Matrix const rotation = OwnerObject()->GetTransform().rotation;
    if (!apply)
        return;

    // The forward axis's y, compiled as a dot product with (0, 1, 0), unrounded; returns
    // unless the threshold is strictly greater.
    double const forwardY =
        std::fabs((static_cast<double>(rotation.e[2][2]) + rotation.e[0][2]) * 0.0f + rotation.e[1][2]);
    float const levelThreshold = BitCast<float>(0x3f34fdf4u);
    if (!(levelThreshold > forwardY))
        return;

    // m_LevelCameraFlag is cleared around the gate query (CheckSteeringGate reads it back
    // through GetCameraLevelStatus).
    m_LevelCameraFlag = 0;
    if (m_Sys->Thrust.CheckSteeringGate())
    {
        m_ShipUpDirection = Vector{ 0.0f, 1.0f, 0.0f };
        m_ShipUpDirFlag = 0;
    }
    m_LevelCameraFlag = 1;
}

// Retail: 0x062d2ad0
bool IBehaviorManager::RequestFleeDestination(Uint objectID,
                                              pub::AI::CContentCallback::FleeReason reason,
                                              pub::AI::CContentCallback::FleeDestinationType& outType,
                                              Vector& outPosition, Uint& outParam, float& outRadius)
{
    // Forwards the six arguments unchanged.
    if (m_ContentCbPtr != nullptr)
        return m_ContentCbPtr->RequestFleeDestination(objectID, reason, outType, outPosition,
                                                      outParam, outRadius);
    // IsPlayer for effect, result discarded; no null tests.
    (void)m_Sys->SelfTarget.Iface->IsPlayer();
    return false;
}

// Retail: 0x062d29c0
bool IBehaviorManager::NotifyFollowEvent(Uint objectID1, Uint objectID2,
                                         pub::AI::CContentCallback::FollowStatusType status,
                                         float distance)
{
    if (m_Sys->Targeting.GetAttackState() == CTargetManager::ATTACK_STATE_ENGAGED || m_CurrentBehaviorIndex != BEHAVIOR_FOLLOW)
        return false;
    if (m_ContentCbPtr != nullptr)
    {
        m_ContentCbPtr->FollowEvent(objectID1, objectID2, status, distance);
        return true;
    }
    // IsPlayer for effect.
    (void)m_Sys->SelfTarget.Iface->IsPlayer();
    return false;
}

// Retail: 0x062d2a10
bool IBehaviorManager::NotifyTetherEvent(Uint objectID1, Uint objectID2,
                                         pub::AI::CContentCallback::TetherStatusType status,
                                         Vector const& position)
{
    if (m_Sys->Targeting.GetAttackState() == CTargetManager::ATTACK_STATE_ENGAGED)
        return false;
    if (m_CurrentBehaviorIndex != BEHAVIOR_GOTO && m_CurrentBehaviorIndex != BEHAVIOR_DOCK)
        return false;
    if (m_ContentCbPtr != nullptr)
    {
        m_ContentCbPtr->TetherObjectEvent(objectID1, objectID2, status, position);
        return true;
    }
    // IsPlayer for effect.
    (void)m_Sys->SelfTarget.Iface->IsPlayer();
    return false;
}

// Retail: 0x062d2a70
bool IBehaviorManager::NotifyGuideEvent(unsigned selfID, unsigned watchedID, int eventCode,
                                        float clearance, Vector const* point)
{
    // Only while the attack state is not ATTACK_STATE_ENGAGED and Guide is the current
    // behavior.
    if (m_Sys->Targeting.GetAttackState() == CTargetManager::ATTACK_STATE_ENGAGED || m_CurrentBehaviorIndex != BEHAVIOR_GUIDE)
        return false;

    if (m_ContentCbPtr != nullptr)
    {
        m_ContentCbPtr->LeadObjectEvent(
            selfID, watchedID, (pub::AI::CContentCallback::LeadProgressType)eventCode, clearance, *point);
        return true;
    }

    // IsPlayer is still called for effect before returning false.
    (void)m_Sys->SelfTarget.Iface->IsPlayer();
    return false;
}

// Retail: 0x062d3420
bool IBehaviorManager::SetCurrentBehavior(int newIndex, bool force, pub::AI::CBaseOp const* directiveArg)
{
    // No null test on the iface.
    int effectiveIndex = newIndex;

    if (m_Sys->SelfTarget.Iface->IsPlayer())
    {
        // m_ManeuverMask bit (newIndex + 1), then m_LockManeuversByte; either refuses.
        if ((m_ManeuverMask & (2u << ((unsigned)newIndex & 31))) != 0)
            return false;
        if (m_LockManeuversByte != 0)
            return false;

        // Idle as the player becomes m_DefaultBehaviorIndex instead, and every steering input
        // on the ThrustManager is released on the way.
        if (newIndex == BEHAVIOR_IDLE)
        {
            effectiveIndex = (int)m_DefaultBehaviorIndex;
            ThrustManager* const thrust = &m_Sys->Thrust;
            thrust->SetThrottle(0.0f, THROTTLE_MODE_CRUISE);
            thrust->SetThrottle(0.0f, THROTTLE_MODE_ENGINE);
            // The original re-zeroes the same scratch vector before each of the next two calls.
            Vector zero;
            zero.x = 0.0f;
            zero.y = 0.0f;
            zero.z = 0.0f;
            thrust->SetAxisThrottle(zero);
            zero.x = 0.0f;
            zero.y = 0.0f;
            zero.z = 0.0f;
            thrust->SetNudgeDirection(zero);
            thrust->SetStrafeDir(STRAFE_NONE);
            thrust->SetThrustersActive(false);
        }
    }

    if (m_CurrentBehaviorIndex == effectiveIndex && !force)
        return true;

    // BEHAVIOR_NONE leaves its pointer at 0; no other bound is checked.
    CBehavior* const outgoing = (m_CurrentBehaviorIndex != BEHAVIOR_NONE)
                                   ? m_BehaviorDispatchTable[m_CurrentBehaviorIndex]
                                   : nullptr;
    CBehavior* const incoming = (effectiveIndex != BEHAVIOR_NONE)
                                   ? m_BehaviorDispatchTable[effectiveIndex]
                                   : nullptr;

    bool result = true;

    if (outgoing != nullptr)
        outgoing->OnDisengage();

    // With a directive, the incoming entry's OnApplyDirective answers; OnEngage runs
    // regardless.
    if (incoming != nullptr)
    {
        if (directiveArg != nullptr)
            result = incoming->OnApplyDirective(directiveArg);
        incoming->OnEngage();
    }

    m_CurrentBehaviorIndex = effectiveIndex;

    // No guard on the owner object; a CEqObj owner gets the new index in its BehaviorIndex.
    IObjRW* const watchedObj = OwnerObject();
    CObject const* const owned = watchedObj->Cobject();
    if (owned != nullptr && IsObjectClass(owned, CObject::CLASS_EQ_OBJ))
    {
        static_cast<CEqObj*>(const_cast<CObject*>(owned))->BehaviorIndex = effectiveIndex;
    }

    return result;
}

// rec is the SystemManager's FormationLeaderState.
// Retail: 0x062d3f90
void IBehaviorManager::OnEvent(BehaviorManagerEvent const* event)
{
    if (m_CurrentBehaviorIndex == BEHAVIOR_NONE)
        return;
    if ((unsigned int)event->EventType > 7)
        return;

    void* const data = event->Data;
    FormationLeaderState* const rec = &m_Sys->FormationLeaders;
    switch (event->EventType)
    {
    case BehaviorManagerEvent::EVENT_DAMAGE_TAKEN:
        m_Sys->Timers.AccumulateTimerLevel(data);
        return;

    case BehaviorManagerEvent::EVENT_MUNITION_HIT:
        // The original hands the record's first dword to a timer-table member whose body is
        // empty; the event does nothing, and the record is not read here.
        return;

    case BehaviorManagerEvent::EVENT_SET_MANEUVER:
    {
        // A maneuver directive whose target is the maneuver's ManeuverID is completed.
        SetManeuverInfo const* const maneuver = static_cast<SetManeuverInfo const*>(data);
        if (m_DirectiveStorage.Kind != DIRECTIVE_INFO_MANEUVER)
            return;
        int const oldTarget = (int)m_DirectiveStorage.BehaviorID;
        if ((int)maneuver->ManeuverID != oldTarget)
            return;
        m_DirectiveStorage.Kind = DIRECTIVE_INFO_CANCEL;
        m_DirectiveStorage.BehaviorID = (unsigned)-1;
        m_PendingDirectiveResult = pub::AI::DIRECTIVE_RESULT_COMPLETED;
        m_PendingCompletedBehavior = oldTarget;
        return;
    }

    case BehaviorManagerEvent::EVENT_OBJECT_LEFT_SYSTEM:
    {
        // GateType / ShipID are re-read at every use, as in the original.
        BehaviorLeftSystemEvent* const left = static_cast<BehaviorLeftSystemEvent*>(data);
        unsigned int& leftID = left->ShipID;
        unsigned int const& leftFlags = left->GateType;

        m_Sys->GunGroups.ClearGunTargets();

        // No null test on the owner; a CShip gets LeavingSystemUpdate.
        CObject const* const watchedCobj =
            OwnerObject()->Cobject();
        if (watchedCobj != nullptr &&
            IsObjectClass(watchedCobj, CObject::CLASS_SHIP))
            static_cast<CShip*>(const_cast<CObject*>(watchedCobj))->LeavingSystemUpdate(leftID);

        if (leftID == m_Sys->SelfTarget.Iface->GetID())
            rec->SetLeaderExitGateID(0);

        m_Sys->ClearFormationLeaderWatcherIfTarget((int)leftID);

        // Every behavior's OnObjectLeftSystem with ShipID.
        for (int index = 0; index < 21; ++index)
        {
            CBehavior* const entry = m_BehaviorDispatchTable[index];
            if (entry != nullptr)
                entry->OnObjectLeftSystem(leftID);
        }

        if ((leftFlags & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) != 0)
        {
            // GetFormationLeader's return value is ignored; the owner is not tested.
            IObjRW* leader = nullptr;
            OwnerObject()->GetFormationLeader(leader);
            if (leader != nullptr &&
                leader->GetID() == leftID)
            {
                // The leader's id is read first.
                IObjRW* const self = OwnerObject();
                unsigned int const leaderID = leader->GetID();
                if (leaderID != self->GetID())
                    rec->SetLeaderExitGateID(left->GateID);
            }
            // The current behavior's OnEvent; the entry is not null-tested.
            m_BehaviorDispatchTable[m_CurrentBehaviorIndex]->OnEvent(event);
        }

        if ((leftFlags & (OBJ_JUMP_GATE | OBJ_JUMP_HOLE)) == 0)
            return;
        if (!m_Sys->SelfTarget.Iface->IsPlayer())
            return;
        if (m_CurrentBehaviorIndex != BEHAVIOR_FORMATION)
            return;
        if (leftID != m_Sys->SelfTarget.Iface->GetID())
            return;
        SetCurrentBehavior((int)m_DefaultBehaviorIndex, true, nullptr);
        return;
    }

    case BehaviorManagerEvent::EVENT_TRADELANE:
    {
        // The current behavior's OnEvent runs unconditionally (entry not null-tested).
        BehaviorTradelaneEvent const* const lane = static_cast<BehaviorTradelaneEvent const*>(data);
        IObjRW* const watched = m_Sys->FormationLeaders.GetCurrentLeader();
        if (watched != nullptr)
        {
            if (watched->GetID() ==
                lane->ShipID)
                rec->SetDirectiveOrder(lane->EnteringLane,
                                       lane->EntranceID,
                                       lane->ExitID,
                                       lane->FastExit,
                                       *reinterpret_cast<unsigned int const*>(&lane->Speed));
        }
        m_BehaviorDispatchTable[m_CurrentBehaviorIndex]->OnEvent(event);
        return;
    }

    case BehaviorManagerEvent::EVENT_DOCK_REQUEST:
    {
        BehaviorDockRequestEvent const* const request = static_cast<BehaviorDockRequestEvent const*>(data);
        IObjRW* const watched = m_Sys->FormationLeaders.GetCurrentLeader();
        if (watched == nullptr)
            return;
        if (watched->GetID() !=
            request->ShipID)
            return;
        if ((request->TargetType & (OBJ_DOCKING_RING | OBJ_STATION)) == 0)
            return;
        rec->SetLeaderDockTargetID(request->TargetID,
                        request->HasPort);
        return;
    }

    case BehaviorManagerEvent::EVENT_MISSILE_LAUNCHED:
        m_Sys->Timers.AppendTimerListEntry(data);
        return;

    case BehaviorManagerEvent::EVENT_OBJECT_DYING:
        // The own ship resets to its default behavior and stops ticking; otherwise the formation
        // leader is suppressed.
        if (*static_cast<unsigned int const*>(data) ==
            m_Sys->SelfTarget.Iface->GetID())
        {
            SetCurrentBehavior((int)m_DefaultBehaviorIndex, false, nullptr);
            m_TickSuppressedFlag = 1;
            return;
        }
        m_Sys->FormationLeaders.SuppressCurrentLeader();
        return;
    }
}
