// IBehaviorManager, the per-ship object that owns the behaviors, the current directive and the
// notification queue, and ticks the active behavior.
//
// The exported behavior-control API, UpdateBehaviorTick, the notification queue and the one
// virtual OnEvent are here, and ConnectObjectDB. The class is declared in
// common_iface.h.
//
// Retail: Common.dll, Common\Ai\IBehaviorManager.cpp.

#include "common_iface.h"
#include "bit_cast.h"  // BitCast
#include "AI/common_behavior.h" // class Behavior -- what m_BehaviorDispatchTable holds
#include "AI/Behaviors/common_dockbehavior.h" // DockBehavior -- m_BehaviorDispatchTable[7] (get_docking_port)

#include "common_aisteer.h" // IsWithinInterceptRangeOfIface -- UpdateBehaviorTick real-body pass
#include "common_cobjdb.h"
#include "common_csys.h"   // Acquire3DMathEngine, MatrixColumn2 (update_current_behavior_direction)
#include "x86math.h"       // CI3DMathEngine::TransposeTransform, Vector, Matrix
#include "common_goods.h"
#include "AI/common_aitargetlist.h" // GetAITargetList / SystemManagerTimerTable::GetClosestTrailingShipDistance --
                                  // the SystemManager+0x34 AI target list that
                                  // get_closest_trailing_ship tail-calls into

#include "common_misc.h" // SinglePlayer() -- UpdateBehaviorTick's docking-target probe
#include "common_newchar.h"
#include "common_pubai.h"
#include "common_pathfind.h" // PathfindManager -- IBehaviorManager+0x0C
#include "server_types.h" // XSetManeuver -- OnEvent case 2's payload
#include "common_universe.h"
#include "dacom.h"

namespace
{
    // The one local with a destructor in IBehaviorManager::UpdateBehaviorTick (FuncInfo
    // 063aeb40): it holds &Sys->Timers after the tick has set Timers.m_KeepCache = 1. Its
    // destructor is FUN_062d3410 (clears byte +0x1d), reached out of line only from
    // Unwind@06395120; both normal exits inline it. Retail gives it no name.
    struct TimerTableKeepCacheScope
    {
        explicit TimerTableKeepCacheScope(SystemManagerTimerTable* inTable)
            : table(inTable)
        {
        }

        ~TimerTableKeepCacheScope()
        {
            table->m_KeepCache = 0;
        }

        TimerTableKeepCacheScope(TimerTableKeepCacheScope const&) = delete;
        TimerTableKeepCacheScope& operator=(TimerTableKeepCacheScope const&) = delete;

        SystemManagerTimerTable* table;
    };
}

#include <intrin.h> // __debugbreak -- UpdateBehaviorTick's retail INT3 (.text:062d32fd)
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <new>

// Behavior::OnEvaluateReadiness takes a float: the value UpdateBehaviorTick pushes is the
// float accumulator at +0xdc (FADD/FSTP float ptr [ESI+0xdc] earlier in the same function).

// ============================================================================
// IBehaviorManager — constructor / destructor (not exported). FUN_062d2220 and
// FUN_062d2530.
// ============================================================================

IBehaviorManager::IBehaviorManager(IObjRW* owner)
{
    // PORT: fields retail's ctor never writes (operator_new garbage in retail) are zeroed first
    // so the port is deterministic; every store retail does make follows, in retail order.
    // Retail vptr 063a037c; the compiler installs the port's one-slot vftable (OnEvent).
    memset(m_BehaviorScores, 0, sizeof(m_BehaviorScores));
    memset(m_PadBd, 0, sizeof(m_PadBd));
    memset(m_OpaqueD9, 0, sizeof(m_OpaqueD9));
    m_BehaviorTimerC = 0.0f;
    m_ScanState = 0;
    memset(m_OpaqueFa, 0, sizeof(m_OpaqueFa));
    memset(Pad131, 0, sizeof(Pad131));
    memset(Pad151, 0, sizeof(Pad151));
    memset(m_Opaque16a, 0, sizeof(m_Opaque16a));
    memset(m_Opaque171, 0, sizeof(m_Opaque171));
    for (int index = 0; index < 21; ++index)
        m_BehaviorDispatchTable[index] = nullptr;
    m_CombatAIFlags = 0;
    memset(Pad1c9, 0, sizeof(Pad1c9));

    // The current-directive storage (two zero dwords and a -1), the attack-override timer pair.
    int const minusOne = -1;
    memset(&m_DirectiveStorage, 0, 8);
    m_DirectiveStorage.m_BehaviorID = (unsigned int)minusOne;
    m_AttackOverrideTimer = 0.0f;
    m_AttackOverridePeriod = 1.0f;

    // The +0xF0 BaseWatcher is zeroed (Watched, Next).
    static_assert(offsetof(IBehaviorManager, m_WatchablePtr) == 0xF0, "IBehaviorManager+0xF0 watcher");
    static_assert(offsetof(IBehaviorManager, m_OpaqueF4) == 0xF4, "IBehaviorManager+0xF4 watcher link");
    static_assert(sizeof(BaseWatcher) == 8, "BaseWatcher is Watched + Next");
    m_WatchablePtr = nullptr;
    memset(m_OpaqueF4, 0, sizeof(m_OpaqueF4));

    // The notification queue (a VC6 std::list). +0x158 is the list's empty allocator object --
    // retail copies the low byte of the ctor argument into it, a byte nothing ever reads; the
    // port zeroes it. Then the sentinel node operator_new(0x24), self-linked, and a zero count.
    memset(Pad158, 0, sizeof(Pad158));
    InitNotificationQueue();

    m_AllowUserSteering = 1;
    m_DockingPortFlag = 0;
    m_DockingPortStatus = 0;
    m_TickSuppressedFlag = 0;
    m_StateGraph = nullptr;

    // Bind the +0xF0 watcher to the owner's Watchable sub-object (Owner+8).
    reinterpret_cast<BaseWatcher*>(&m_WatchablePtr)->Set(
        owner != nullptr ? static_cast<CWatchable const*>(owner) : nullptr);

    // Retail ORs bit 0 into a byte it never initialised; the port zeroed it above, so the
    // result is 1.
    m_ObjectDB = nullptr;
    m_Pathfind = nullptr;
    m_BehaviorDirty = 0;
    m_ScanState = 1;
    m_CombatAIFlags = (unsigned char)(m_CombatAIFlags | 1);
    for (int index = 0; index < 5; ++index)
        m_DirectiveCallbacks[index] = nullptr;
    m_ContentCbPtr = nullptr;
    m_PendingDirectiveResult = 0;
    m_PendingCompletedBehavior = -1;

    // operator_new(0x580) + FUN_062db3b0(this). PathfindManager's ctor queries the watched
    // object without a null test.
    m_Pathfind = new PathfindManager(this);

    // operator_new(0x195c) + FUN_062e6260, then FUN_062e6490(Owner, this).
    m_Sys = new SystemManager();
    (void)m_Sys->Init(owner, this);

    // Build all 21 behaviours and bind each one (vtbl[1]); no null test on the
    // CREATE_BEHAVIOR result.
    for (int index = 0; index < 21; ++index)
    {
        m_BehaviorDispatchTable[index] = CreateBehavior(index);
        (void)m_BehaviorDispatchTable[index]->SetContext(owner, this, m_Sys);
    }

    m_CurrentBehaviorIndex = 0;

    // Three phase offsets, each `(float)rand() * (1/32768) (DAT_063997d0) * Period`, rand()
    // called in this order. Periods: 3.0f (DAT_063a0340), 0.2f (DAT_063a0344), 1.0f.
    // m_BehaviorTimerC and the attack period are rewritten between the draws; the period ends
    // as DAT_063a0348 == 1.0f.
    m_BehaviorTimerA = (float)std::rand() * (1.0f / 32768.0f) * 3.0f;
    m_BehaviorTimerC = 0.0f;
    m_AttackOverridePeriod = 1.0f;
    m_BehaviorTimerB = (float)std::rand() * (1.0f / 32768.0f) * 0.2f;
    m_AttackOverrideTimer = (float)std::rand() * (1.0f / 32768.0f) * 1.0f;
    m_AttackOverridePeriod = 1.0f;

    // IObjInspect::is_player (+0xBC) on the owner.
    if (owner != nullptr && owner->IsPlayer())
        m_DefaultBehaviorIndex = 0x13;
    else
        m_DefaultBehaviorIndex = 6;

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
    memset(m_Opaque14c, 0, sizeof(m_Opaque14c));
    m_CameraLevelStatus = 0;
    m_ManeuverMask = 0;
    m_LockManeuversByte = 0;
    m_InSightsTargetID = 0;
    m_TurnSensitivity = 0.75f;                                 // 0x3f400000
    m_ContentCbCreationType = pub::AI::CContentCallback::CREATION_NONE;
}

IBehaviorManager::~IBehaviorManager()
{
    if (m_CurrentBehaviorIndex != -1)
        m_CurrentBehaviorIndex = -1;

    // PathfindManager's destructor is inlined (its two BaseWatchers, +0x218 then +0x1C8).
    delete m_Pathfind;
    m_Pathfind = nullptr;

    // SystemManager's destructor is inlined.
    delete m_Sys;
    m_Sys = nullptr;

    // Scalar deleting destructor (vtbl[0](1)).
    for (int index = 0; index < 21; ++index)
    {
        if (m_BehaviorDispatchTable[index] != nullptr)
        {
            delete m_BehaviorDispatchTable[index];
            m_BehaviorDispatchTable[index] = nullptr;
        }
    }

    // Each queued node goes through FUN_062d4c50, then the sentinel is freed.
    ClearNotificationQueue();

    // The +0xF0 BaseWatcher's destructor, unlinking this manager from the owner's chain.
    reinterpret_cast<BaseWatcher*>(&m_WatchablePtr)->Set(nullptr);
}

// FUN_062d2830, RET 4.
void IBehaviorManager::ConnectObjectDB(IObjDB* objectDB)
{
    m_ObjectDB = objectDB;

    // Stops at the first null entry; the database is re-read from +0xEC on every pass.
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

bool IBehaviorManager::AllowHeadTracking()
{
    // 0x062d43e0: tail-jumps to the current behavior's slot 0x4c with no null test on the
    // entry; the ctor fills all 21 slots.
    if (m_CurrentBehaviorIndex == -1)
        return false;
    return m_BehaviorDispatchTable[m_CurrentBehaviorIndex]->AllowHeadTracking();
}

bool IBehaviorManager::CancelBehavior(CancelRequestType request)
{
    // 0x062d43c0: tail-jumps into the current behavior's slot 0x50 with the same
    // CancelRequestType; no null test on the entry.
    if (m_CurrentBehaviorIndex == -1)
        return true;
    CBehavior* const current = m_BehaviorDispatchTable[m_CurrentBehaviorIndex];
    return current->CancelBehavior(request);
}

bool IBehaviorManager::EnableAllManeuvers()
{
    // 0x062d4a90.
    m_ManeuverMask = 0;
    return true;
}

bool IBehaviorManager::EnableManeuver(int maneuver, bool enable)
{
    // 0x062d4a40: only Maneuver == -1 is rejected; the bit is `2 << (Maneuver & 0x1f)` (x86
    // SHL masks the count), i.e. bit (Maneuver+1) mod 32, not bit Maneuver -- the same scheme
    // external_player_evaluate reads.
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

EvaluateResult IBehaviorManager::ExternalPlayerEvaluate(int playerIndex)
{
    // 0x062d3f40, RET 4. When the player may use the maneuver, tail-jumps into
    // m_BehaviorDispatchTable[PlayerIndex]'s evaluate (+0x18) with the raw dword at +0xdc
    // (m_BehaviorTimerC) replacing the argument; no null test on the entry.
    if (!((m_LockManeuversByte == 0 || playerIndex == m_CurrentBehaviorIndex) &&
        ((m_ManeuverMask & (2u << ((unsigned int)playerIndex & 0x1f))) == 0)))
        return EVAL_SKIP;

    CBehavior* const current = m_BehaviorDispatchTable[playerIndex];
    unsigned int const contextParam = BitCast<unsigned int>(m_BehaviorTimerC);
    return current->Evaluate(contextParam);
}

bool IBehaviorManager::GetCameraLevelStatus()
{
    // 0x062d4310.
    if (m_CameraLevelStatus == 1)
        return m_LevelCameraFlag != 0;
    return false;
}

float IBehaviorManager::GetClosestTrailingShip() const
{
    // 0x062d4a30: tail-call to FUN_062e7820 (SystemManagerTimerTable::GetClosestTrailingShipDistance) on the AI target
    // list at Sys+0x34. No null test; the ctor always builds Sys.
    return GetAITargetList(m_Sys)->GetClosestTrailingShipDistance();
}

IDirectiveInfo const* IBehaviorManager::GetCurrentDirective()
{
    // 0x062d3e70: returns this+0xc4.
    return &m_DirectiveStorage;
}

IObjRW const* IBehaviorManager::GetDebuggerTarget() const
{
    // 0x062d49d0. Behavior slot 24 (get_target), no null test on the entry; the fallback is
    // FUN_062ed5a0 (TargetManager::GetTarget on Sys+0x142c).
    if (m_CurrentBehaviorIndex == -1)
        return nullptr;
    IObjRW const* const target = m_BehaviorDispatchTable[m_CurrentBehaviorIndex]->GetTarget();
    if (target != nullptr)
        return target;
    return m_Sys->m_Targeting.GetTarget();
}

bool IBehaviorManager::GetDockingPort(IObjRW const*& outPort, int& outIndex)
{
    // 0x062d4b30, RET 8. Every failure path leaves OutPort / OutIndex untouched.
    if (m_CurrentBehaviorIndex != BEHAVIOR_DOCK || m_DockingPortFlag == 0 || m_DockingPortStatus != 1)
        return false;

    // [this+0x190] is m_BehaviorDispatchTable[7], the DockBehavior; retail does null-test it.
    CDockBehavior const* const dock = static_cast<CDockBehavior const*>(m_BehaviorDispatchTable[7]);
    if (dock == nullptr)
        return false;

    // m_Watcher324 (+0x324) minus 8 (the Watchable base inside IObjRW); m_DockPortIndex is +0x43c.
    CWatchable const* const watched = dock->m_Watcher324.Target();
    outPort = watched != nullptr ? static_cast<IObjRW const*>(watched) : nullptr;
    outIndex = dock->m_DockPortIndex;
    return true;
}

unsigned IBehaviorManager::GetParentID()
{
    // 0x062d4a10: tail call through Sys+0x1580 (m_SelfTarget.Iface) to get_id (+0x20). No null
    // test.
    return m_Sys->m_SelfTarget.m_Iface->GetID();
}

void IBehaviorManager::GetPersonality(pub::AI::Personality& outPersonality)
{
    // 0x062d4430: REP MOVSD of 0xf6 dwords (0x3d8 bytes) from Sys+0x1584. No Sys test; the
    // ctor always builds it.
    outPersonality = m_Sys->m_PersonalityData;
}

pub::AI::ScanResponse IBehaviorManager::GetScanResponse(Uint type)
{
    // 0x062d2b00: tail-jump to FUN_062eeb70 on Sys+0x142c.
    return m_Sys->m_Targeting.GetScanResponse(type);
}

const Vector IBehaviorManager::GetShipUpDirection()
{
    // 0x062d4370: this+0x134.
    return m_ShipUpDirection;
}

IStateGraph const* IBehaviorManager::GetStateGraph()
{
    // ICF-folded @ 0x71AD0.
    return m_StateGraph;
}

SystemManager* IBehaviorManager::GetSys()
{
    // ICF-folded @ 0x466A0.
    return m_Sys;
}

bool IBehaviorManager::GetUserTurningInputState()
{
    // 0x062d43b0: byte at this+0x150.
    return m_UserTurningInputState != 0;
}

bool IBehaviorManager::LockManeuvers(bool lock)
{
    // 0x062d4b90: writes m_LockManeuversByte only; m_ManeuverMask (+0xb8) is untouched.
    m_LockManeuversByte = lock;
    return true;
}

void IBehaviorManager::RefreshStateGraph()
{
    // 0x062d2890: re-applies the graph by its id (the graph's first field), forced.
    if (m_StateGraph != nullptr)
    {
        int graphID = *reinterpret_cast<int*>(m_StateGraph);
        SetStateGraph(graphID, true);
    }
}

void IBehaviorManager::ResetCurrentBehaviorDirection()
{
    // 0x062d3b10.
    m_BehaviorDirty = 1;
    // No -1 test here, unlike every sibling: with no current behavior retail reads the dword
    // at +0x170 (m_TickSuppressedFlag and its padding) as the entry. Only the loaded pointer is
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

void IBehaviorManager::SetCameraMode(IBehaviorManager::IBehaviorCameraMode mode)
{
    // 0x062da4d0: this+0x154.
    m_CameraLevelStatus = (int)mode;
}

void IBehaviorManager::SetContentCallback(pub::AI::CContentCallback* callback)
{
    // 0x062d3ef0. get_creation_type is a __thiscall virtual at +0x24 with no stack arguments.
    m_ContentCbPtr = callback;
    if (callback != nullptr)
    {
        m_ContentCbCreationType = (unsigned)callback->GetCreationType();
    }
}

bool IBehaviorManager::SetCurrentDirective(IDirectiveInfo const& dir,
                                              pub::AI::CBaseOp const* op)
{
    // 0x062d3d70, RET 8. FUN_062d3420 is SetCurrentBehavior, FUN_062ec970 SetFollowLeader.
    // The three dwords go to +0xC4 first; every branch reads them back.
    m_DirectiveStorage = dir;
    int* const stored = reinterpret_cast<int*>(&m_DirectiveStorage);
    int const* const incoming = reinterpret_cast<int const*>(&dir);

    if (incoming[0] == 0)
    {
        // No directive: cancel the current behavior (no null test on the table entry), fall
        // back to m_DefaultBehaviorIndex, then drop the follow leader.
        stored[2] = 0;
        if (m_CurrentBehaviorIndex != -1)
            m_BehaviorDispatchTable[m_CurrentBehaviorIndex]->CancelNotify();
        SetCurrentBehavior((int)m_DefaultBehaviorIndex, false, nullptr);
        m_Sys->m_FormationLeaders.SetFollowLeader(nullptr);
        return true;
    }

    // Switch straight to the behavior index the directive carries (Dir+8); the result is
    // discarded.
    if (stored[1] == 1 && incoming[0] == 1)
    {
        SetCurrentBehavior(incoming[2], false, const_cast<pub::AI::CBaseOp*>(op));
        return true;
    }

    // No null test.
    for (int index = 0; index < 21; ++index)
        m_BehaviorDispatchTable[index]->CancelNotify();

    // A type-1 directive forces the behavior at +0xCC and returns SetCurrentBehavior's own
    // result.
    if (stored[0] == 1)
        return SetCurrentBehavior(stored[2], true, const_cast<pub::AI::CBaseOp*>(op));

    SetCurrentBehavior((int)m_DefaultBehaviorIndex, false, nullptr);
    return true;
}

void IBehaviorManager::SetDirectiveCallback(pub::AI::CDirectiveCallback* callback)
{
    // 0x062d3eb0. With all 5 slots full and none matching, the callback is dropped.
    for (int i = 0; i < 5; ++i)
    {
        if (m_DirectiveCallbacks[i] == nullptr || m_DirectiveCallbacks[i] == callback)
        {
            m_DirectiveCallbacks[i] = callback;
            return;
        }
    }
}

void IBehaviorManager::ClearDirectiveCallback(pub::AI::CDirectiveCallback* callback)
{
    // 0x062d3f10. Unlike set_directive_callback this does not stop at the first match; all 5
    // slots are scanned.
    for (int i = 0; i < 5; ++i)
    {
        if (m_DirectiveCallbacks[i] == callback)
        {
            m_DirectiveCallbacks[i] = nullptr;
        }
    }
}

pub::AI::OpRtype IBehaviorManager::SetDirectivePriority(
    pub::AI::DirectivePriority priority)
{
    // 0x062d3e80.
    if (m_DirectiveStorage.m_Kind != 0)
    {
        m_DirectiveStorage.m_Priority = priority;
        return pub::AI::OP_R_TYPE_ACCEPTED;
    }
    return pub::AI::OP_R_TYPE_NO_DIRECTIVE;
}

void IBehaviorManager::SetPersonality(pub::AI::Personality const& personality)
{
    // 0x062d4400: 0x3d8 bytes to Sys+0x1584. No Sys test; the ctor always builds it.
    m_Sys->m_PersonalityData = personality;
    // FUN_062e6950: rebuilds the weapon fire-control config, the eleven Personality-derived
    // timer thresholds and the RepairManager's helper thresholds.
    m_Sys->NotifyPersonalityChanged();
}

void IBehaviorManager::SetShipUpDirection(Vector const& dir)
{
    // 0x062d4350: this+0x134.
    m_ShipUpDirection = dir;
}

void IBehaviorManager::SetStateGraph(int graphID, bool force)
{
    // 0x062d28b0.
    if (m_StateGraph != nullptr)
    {
        int currentGraphID = *reinterpret_cast<int*>(m_StateGraph);
        if (currentGraphID == graphID && !force)
            return;
    }

    // The watched object (called with no null test): for the player the graph id becomes 0
    // and m_CombatAIFlags bit 0 is cleared.
    int effectiveGraphID = graphID;
    IObjInspect const* const self = ObjRwFromWatchable(m_WatchablePtr);
    if (self->IsPlayer())
    {
        m_CombatAIFlags &= 0xFE;
        effectiveGraphID = 0;
    }

    // get_type (+0x88) writes into bForce's own stack slot; any type bit other than 0x200
    // clears m_CombatAIFlags bit 0 too.
    unsigned int type = (unsigned int)force;   // the reused param_2 dword
    ObjRwFromWatchable(m_WatchablePtr)->GetType(type);
    if ((type & OBJ_SOLAR_NO_WAYPOINT_MASK) != 0)
        m_CombatAIFlags &= 0xFE;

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
    dir.m_Kind = 0;
    dir.m_Priority = pub::AI::DIR_PRI_NONE;
    dir.m_BehaviorID = (unsigned)(-1);
    SetCurrentDirective(dir, nullptr);
}

void IBehaviorManager::SetTurnSensitivity(float sensitivity)
{
    // 0x062d4aa0: clamp to [0, 0.9] (unordered gives 0; 0.9f at DAT_0639c470), then store
    // 1.0 - clamped: the stored field is an inverted factor, read by
    // GetTurnSensitivityFactor. Retail's third (`<= 0` again) test is dead.
    m_TurnSensitivity = sensitivity;
    if (!(m_TurnSensitivity > 0.0f)) {
        m_TurnSensitivity = 0.0f;
    } else if (!(m_TurnSensitivity < 0.9f)) {
        m_TurnSensitivity = 0.9f;
    }
    m_TurnSensitivity = 1.0f - m_TurnSensitivity;
}

float IBehaviorManager::GetTurnSensitivityFactor() const
{
    // 0x062d4b20: +0x164.
    return m_TurnSensitivity;
}

void IBehaviorManager::SetUserTurningInputState(bool state)
{
    // 0x062d43a0: byte at this+0x150.
    m_UserTurningInputState = state ? 1 : 0;
}

void IBehaviorManager::SubmitCameraUp(Vector const& up)
{
    // 0x062d4330: this+0x140.
    m_CameraUp = up;
}

void IBehaviorManager::UpdateCurrentBehaviorAfterburner(bool on)
{
    // 0x062d3c60: tail-jump to the current behavior's slot 0x40.
    if (m_CurrentBehaviorIndex == -1)
        return;
    CBehavior* const current = m_BehaviorDispatchTable[m_CurrentBehaviorIndex];
    if (current == nullptr)
        return;
    m_BehaviorDirty = 1;
    current->SetAfterburner(on);
}

void IBehaviorManager::UpdateCurrentBehaviorAutoAvoidance(bool on)
{
    // 0x062d3d40: tail-jump to 06263bd0 on &Sys->Thrust. 06263bd0 is the ICF-folded byte
    // setter Ghidra names CNudgeEngine::Activate; on this receiver it writes
    // ThrustManager::m_AutoAvoidance.
    m_Sys->m_Thrust.SetAutoAvoidance(on);
}

void IBehaviorManager::UpdateCurrentBehaviorAutoLevel(bool on)
{
    // 0x062d3cf0. FUN_062e92d0 on &Sys->Thrust.
    m_Sys->m_Thrust.SetSteeringFallbackFlag(on ? 1 : 0);

    Vector zeroDir = {0.0f, 0.0f, 0.0f};
    UpdateCurrentBehaviorDirection(zeroDir);
}

void IBehaviorManager::UpdateCurrentBehaviorBrakeReverse(bool on)
{
    // 0x062d3cc0: the current behavior's slot 0x48.
    if (m_CurrentBehaviorIndex == -1)
        return;
    CBehavior* const current = m_BehaviorDispatchTable[m_CurrentBehaviorIndex];
    if (current == nullptr)
        return;
    m_BehaviorDirty = 1;
    current->BrakeReverse(on);
}

void IBehaviorManager::UpdateCurrentBehaviorCruise(bool on)
{
    // 0x062d3be0.
    if (m_CurrentBehaviorIndex == -1)
        return;
    CBehavior* const current = m_BehaviorDispatchTable[m_CurrentBehaviorIndex];
    if (current == nullptr)
        return;

    // FUN_062de160; SetCruise is slot 0x38.
    if (m_Pathfind != nullptr && m_Pathfind->IsCruiseUnobstructed())
    {
        m_BehaviorDirty = 1;
        current->SetCruise(on);
        return;
    }

    // Fallback through the watched owner, IObjAffect slot 0x6c(4, 0); no null test.
    ObjAffectOf(ObjRwFromWatchable(m_WatchablePtr))->Slot6C(4, 0);
}

void IBehaviorManager::UpdateCurrentBehaviorDirection(Vector const& dir)
{
    // FUN_062d3690 (exported), RET 4.

    // x and y clamped to [-1, 1] against the doubles DAT_063a03f0 (-1.0) and DAT_06399410
    // (1.0), NaN kept. z is not clamped.
    Vector clamped = dir;
    if (clamped.x < -1.0) clamped.x = -1.0f;
    if (clamped.x > 1.0) clamped.x = 1.0f;
    if (clamped.y < -1.0) clamped.y = -1.0f;
    if (clamped.y > 1.0) clamped.y = 1.0f;

    // Unordered counts as not equal.
    bool const isZero = (((double)clamped.z * clamped.z + (double)clamped.y * clamped.y) +
                          (double)clamped.x * clamped.x) == 0.0;
    m_UserTurningInputState = isZero ? 0 : 1;

    // DAT_063a033c (0x3f34fdf4, 0.707f) and DAT_063a0350 (0x3dcccccd, 0.1f).
    float const levelThreshold = BitCast<float>(0x3f34fdf4u);
    float const blend = BitCast<float>(0x3dcccccdu);

    if (m_CurrentBehaviorIndex != -1 && m_BehaviorDispatchTable[m_CurrentBehaviorIndex] != nullptr)
    {
        CBehavior* const behaviorObj = m_BehaviorDispatchTable[m_CurrentBehaviorIndex];
        m_BehaviorDirty = 1;   // stored before the m_CameraLevelStatus branch

        if (m_CameraLevelStatus != 1 || m_LevelCameraFlag == 0)
        {
            m_ShipUpDirFlag = 0;
            behaviorObj->SetDirection(clamped);   // slot +0x30
        }
        else
        {
            // The watched ship (unguarded).
            IObjInspect const* const ship = ObjRwFromWatchable(m_WatchablePtr);
            Matrix const shipRotation = ship->GetTransform().rotation;

            Matrix frame;
            frame.e[0][0] = 1.0f;
            frame.e[1][1] = 1.0f;
            frame.e[2][2] = 1.0f;

            if (m_LevelCameraFlag != 0)
            {
                // Retail takes a second get_transform copy.
                Matrix const shipRotation2 = ship->GetTransform().rotation;
                if (isZero)
                {
                    // FUN_062d3af0 + FUN_062c47a0, unrounded; skips unless the threshold is
                    // strictly greater.
                    Vector const worldUp{ 0.0f, 1.0f, 0.0f };
                    Vector const column2 = MatrixColumn2(shipRotation2);
                    double const dotUp = ((double)column2.z * worldUp.z +
                                          (double)column2.y * worldUp.y) +
                                         (double)column2.x * worldUp.x;
                    if (levelThreshold > std::fabs(dotUp))
                    {
                        // The same re-level RelevelShipUpDirection does. Retail builds the
                        // (0, 1, 0) temporary in Frame's first three floats, so they are
                        // clobbered too.
                        m_LevelCameraFlag = 0;
                        if (m_Sys->m_Thrust.CheckSteeringGate())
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
            // With the stick deflected, the up hint is the camera's up (+0x140).
            if (!isZero)
                m_ShipUpDirection = m_CameraUp;

            // Threshold = (float)(0.1f + 0.707f).
            Vector const forward{ -shipRotation.e[0][2], -shipRotation.e[1][2], -shipRotation.e[2][2] };
            Vector const upHint = m_ShipUpDirection;
            float const frameThreshold = (float)((double)blend + levelThreshold);
            Vector steer;
            if (BuildPerpendicularFrame(forward, &frame, frameThreshold, &upHint))
            {
                // ShipRotation^T applied to Frame's columns 0 and 1 (engine slot +0x38).
                CI3DMathEngine* const math = Acquire3DMathEngine();
                Vector const column0{ frame.e[0][0], frame.e[1][0], frame.e[2][0] };
                Vector local0;
                math->TransposeTransform(local0, shipRotation, column0);
                Vector const column1{ frame.e[0][1], frame.e[1][1], frame.e[2][1] };
                Vector local1;
                math->TransposeTransform(local1, shipRotation, column1);

                // Retail also computes z = L1.z + L0.z and then overwrites it with the
                // clamped z.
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
            behaviorObj->SetDirection(steer);   // slot +0x30
        }
    }

    // Always stored, even on early-out.
    m_LastCommandedDirection = clamped;
}

void IBehaviorManager::UpdateCurrentBehaviorEngageEngine(bool on)
{
    // 0x062d3bb0: the current behavior's slot 0x3c. Unlike every sibling
    // update_current_behavior_* function, retail does not set m_BehaviorDirty here.
    if (m_CurrentBehaviorIndex == -1)
        return;
    CBehavior* const current = m_BehaviorDispatchTable[m_CurrentBehaviorIndex];
    if (current == nullptr)
        return;
    current->EngageEngine(on);
}

void IBehaviorManager::UpdateCurrentBehaviorSlideStrafeBurst(StrafeDir dir)
{
    // 0x062d3c90: the current behavior's slot 0x44.
    if (m_CurrentBehaviorIndex == -1)
        return;
    CBehavior* const current = m_BehaviorDispatchTable[m_CurrentBehaviorIndex];
    if (current == nullptr)
        return;
    m_BehaviorDirty = 1;
    current->SlideStrafeBurst(dir);
}

void IBehaviorManager::UpdateCurrentBehaviorThrottle(float throttle)
{
    // 0x062d3b80: the current behavior's slot 0x34.
    if (m_CurrentBehaviorIndex == -1)
        return;
    CBehavior* const current = m_BehaviorDispatchTable[m_CurrentBehaviorIndex];
    if (current == nullptr)
        return;
    m_BehaviorDirty = 1;
    current->SetThrottle(throttle);
}

void IBehaviorManager::UpdateLevelCamera(bool enable)
{
    // 0x062d3d60: byte at this+0xF9.
    m_LevelCameraFlag = enable ? 1 : 0;
}

// ============================================================================
// IBehaviorManager — notification / delayed-callback queue
// ============================================================================
//
// See NotificationNode (common_iface.h) for the layout. The queue's alloc/link/unlink
// primitives, the per-tick expiry walk, and the two delayed-op kinds
// (QueueNotification/InsertNotification) a node's Mode selects.

void IBehaviorManager::InitNotificationQueue()
{
    // A self-referencing sentinel node, as FUN_062d4cf0(0, 0) produces. The teardown loops
    // (FUN_062d4bf0/FUN_062d4c90) free() it at the end, so it is a separate heap node, not data
    // inline at +0x158. Head is always dereferenceable and self-pointing when empty.
    m_NotificationQueueHead = AllocNotificationNode(nullptr, nullptr);
    m_NotificationCount = 0;
}

NotificationNode* IBehaviorManager::AllocNotificationNode(
    NotificationNode* nextIfAny, NotificationNode* prevIfAny)
{
    // FUN_062d4cf0: raw operator_new(0x24). Retail leaves the payload uninitialized for the
    // caller to fill; placement-new keeps BaseWatcher's null invariant, which is behaviorally
    // identical. malloc so the teardown can use free() (FUN_06391d5a is a free() wrapper).
    void* mem = malloc(sizeof(NotificationNode));
    NotificationNode* node = new (mem) NotificationNode();
    node->next = (nextIfAny != nullptr) ? nextIfAny : node;
    node->prev = (prevIfAny != nullptr) ? prevIfAny : node;
    return node;
}

NotificationNode* IBehaviorManager::InsertNotificationNodeBefore(NotificationNode* anchor)
{
    // FUN_062d4cf0 plus its caller-side linking, which retail inlines in FUN_062d4520 and
    // spells out after a FUN_062d4cf0 call in FUN_062d4750: insert immediately before Anchor.
    NotificationNode* oldPrev = anchor->prev;
    NotificationNode* node = AllocNotificationNode(anchor, oldPrev);
    anchor->prev = node;
    oldPrev->next = node;
    ++m_NotificationCount;
    return node;
}

void IBehaviorManager::ReleaseNotificationWatchers(NotificationNode* node)
{
    // FUN_062d46f0: set_pointer(nullptr) on each non-null watcher, via the public set().
    // Reverse member order, as retail's inlined payload dtor: watcherB (node+0x14) first, then
    // watcherA (node+0xC).
    node->watcherB.Set(nullptr);
    node->watcherA.Set(nullptr);
}

void IBehaviorManager::ClearNotificationQueue()
{
    // FUN_062d4bf0 and FUN_062d4c90 are the same full-queue teardown, differing only in how
    // each retires a node's watchers (FUN_062d46f0 vs ~BaseWatcher, both set(nullptr)), so they
    // collapse to one body.
    NotificationNode* sentinel = m_NotificationQueueHead;
    NotificationNode* cur = sentinel->next;
    while (cur != sentinel)
    {
        NotificationNode* next = cur->next;
        cur->prev->next = cur->next;
        cur->next->prev = cur->prev;
        ReleaseNotificationWatchers(cur);
        free(cur); // FUN_06391d5a
        --m_NotificationCount;
        cur = next;
    }
    free(sentinel); // FUN_06391d5a
    m_NotificationQueueHead = nullptr;
    m_NotificationCount = 0;
}

// FUN_062d4c50 (std::list::erase) has no body of its own here: its only caller is
// ~IBehaviorManager's teardown loop, and the loop body above is that erase.

void IBehaviorManager::UpdateNotificationQueue(float dt)
{
    // FUN_062d4450. Walks every real node once, decrementing its Timer by Dt; an expired node
    // fires the op its Mode selected, then is unlinked and freed. The sentinel is dereferenced
    // unconditionally.
    NotificationNode* cur = m_NotificationQueueHead->next;
    while (cur != m_NotificationQueueHead)
    {
        // Positive or unordered timers stay queued; < 0 and == 0 fire.
        cur->timer -= dt;
        if (cur->timer > 0.0f || cur->timer != cur->timer)
        {
            cur = cur->next;
            continue;
        }

        // Expired: pass the raw IObjRW (Watched - 8) and Extra as Extra with Duration 0,
        // which in both callees is the immediate path, never another queue insert.
        if (cur->mode == 0)
        {
            CWatchable const* watchedA = cur->watcherA.Target();
            IObjRW* rawA = (watchedA != nullptr)
                ? reinterpret_cast<IObjRW*>(const_cast<char*>(
                      reinterpret_cast<char const*>(watchedA) - 8))
                : nullptr;
            QueueNotification(rawA, cur->extra, 0.0f);
        }
        else if (cur->mode == 1)
        {
            CWatchable const* watchedB = cur->watcherB.Target();
            IObjRW* rawB = (watchedB != nullptr)
                ? reinterpret_cast<IObjRW*>(const_cast<char*>(
                      reinterpret_cast<char const*>(watchedB) - 8))
                : nullptr;
            InsertNotification(rawB, cur->extra, 0.0f);
        }
        // Mode >= 2: the node is simply retired.

        // The successor is read after the dispatch, not before.
        NotificationNode* next = cur->next;
        cur->prev->next = cur->next;
        cur->next->prev = cur->prev;
        ReleaseNotificationWatchers(cur);
        free(cur); // FUN_06391d5a
        --m_NotificationCount;
        cur = next;
    }
}

void IBehaviorManager::QueueNotification(IObjRW* target, unsigned extra, float duration)
{
    // FUN_062d4520: notify Target's formation followers, now or after Duration seconds.
    // Duration <= 0 or unordered is the immediate fan-out; only Duration > 0 inserts a node,
    // which re-enters here with Duration 0 once its timer runs out (Mode 0). Inverting this
    // gate makes a zero-timer node re-insert itself forever.
    if (duration > 0.0f)
    {
        // Retail builds the payload in on-stack watchers, inlines operator_new(0x24) and copies
        // it with FUN_062d4d60.
        NotificationNode* node = InsertNotificationNodeBefore(m_NotificationQueueHead);
        node->mode = 0;
        node->watcherA.Set((target != nullptr)
            ? reinterpret_cast<CWatchable const*>(reinterpret_cast<char const*>(target) + 8)
            : nullptr);
        node->watcherB.Set(nullptr);
        node->extra = extra;
        node->timer = duration;
        return;
    }

    if (target == nullptr)
        return;
    // IObjInspect +0x14c get_formation_followers.
    IObjRW* followerBuf[16];
    int const count = target->GetFormationFollowers(followerBuf, 16);
    // Duration 0: each follower's own manager runs the Extra switch immediately.
    for (int i = 0; i < count; ++i)
    {
        if (followerBuf[i] != nullptr)
            InsertNotification(followerBuf[i], extra, 0.0f);
    }
}

void IBehaviorManager::InsertNotification(IObjRW* target, unsigned extra, float duration)
{
    // FUN_062d4750. Same dual-mode gate as QueueNotification. The immediate path resolves
    // Target's owner (cobject, +0x150) to a CEqObj, fetches its IBehaviorManager and switches
    // on Extra; Duration > 0 inserts a Mode 1 node that re-enters here with Duration 0.
    if (duration > 0.0f)
    {
        NotificationNode* node = InsertNotificationNodeBefore(m_NotificationQueueHead);
        node->mode = 1;
        // watcherA is this manager's own m_WatchablePtr (+0xf0) when it is set (retail also tests
        // m_WatchablePtr - 8, which cannot be null then).
        CWatchable const* selfWatched = m_WatchablePtr;
        bool const selfValid = (selfWatched != nullptr);
        node->watcherA.Set(selfValid ? selfWatched : nullptr);
        node->watcherB.Set((target != nullptr)
            ? reinterpret_cast<CWatchable const*>(reinterpret_cast<char const*>(target) + 8)
            : nullptr);
        node->extra = extra;
        node->timer = duration;
        return;
    }

    if (target == nullptr)
        return;
    CObject const* owner = target->Cobject();
    if (owner == nullptr)
        return;
    // m_ObjectClass & 0x103 == 0x103 -> CEqObj-derived.
    CObject* ownerObj = const_cast<CObject*>(owner);
    if (!IsObjectClass(ownerObj, CObject::CLASS_EQ_OBJ))
        return;
    IBehaviorManager* mgr = static_cast<CEqObj*>(ownerObj)->GetBehaviorInterface();
    if (mgr == nullptr)
        return;

    switch (extra)
    {
    case 0:
        // Only when the target manager's current behavior is 10: [Mgr+0x19c] is
        // m_BehaviorDispatchTable[10] (index constant-folded) and slot +0x1c is OnUpdate. Falls
        // through into case 1 as retail does.
        if (mgr->m_CurrentBehaviorIndex == BEHAVIOR_FORMATION && mgr->m_BehaviorDispatchTable[0xa] != nullptr)
        {
            mgr->m_BehaviorDispatchTable[0xa]->OnUpdate();
        }
        [[fallthrough]];
    case 1:
        // FUN_062ecc50 on Sys+0x1364: the record's +0xc3 byte.
        mgr->m_Sys->m_FormationLeaders.SetFlagC3(0);
        break;
    case 2:
        mgr->m_Sys->m_FormationLeaders.SetFlagC3(1);
        break;
    case 3:
        {
            // Re-enter QueueNotification on Mgr with its own object (no literal-8 sentinel
            // re-check on this path).
            CWatchable const* selfWatched = mgr->m_WatchablePtr;
            IObjRW* raw = (selfWatched != nullptr)
                ? reinterpret_cast<IObjRW*>(const_cast<char*>(
                      reinterpret_cast<char const*>(selfWatched) - 8))
                : nullptr;
            mgr->QueueNotification(raw, 1, 0.0f);
        }
        break;
    default:
        break;
    }
}

void IBehaviorManager::UpdateBehaviorTick(float dt)
{
    // FUN_062d2b10.
    if (m_TickSuppressedFlag != 0)
        return;
    if (m_WatchablePtr == nullptr)
        return;
    // Sys is dereferenced unconditionally past this point, as in retail: the ctor always
    // builds it and only the dtor clears it.

    // Sys->Timers+0x1d is SystemManagerTimerTable::m_KeepCache, the AI target list's "return
    // the cached list" flag. Held set for the tick body (retail clears it at both exits via
    // FUN_062d3410), so the list is built at most once per tick.
    m_Sys->m_Timers.m_KeepCache = 1;
    TimerTableKeepCacheScope const keepCacheScope(&m_Sys->m_Timers);

    UpdateNotificationQueue(dt);

    if (m_StateGraph == nullptr)
    {
        return;
    }

    // FUN_062e66c0, then FUN_062ec6b0 on Sys+0x1364.
    m_Sys->Update(dt);
    m_Sys->m_FormationLeaders.SyncFormationLeader();

    // No null test, as in retail: SystemManager::Update has just re-resolved the iface from the
    // live watched object.
    bool const externalIfaceFlag = m_Sys->m_SelfTarget.m_Iface->IsPlayer();

    // m_CombatAIFlags bit 0 gates both the attack-override timer and the target branch after it.
    if ((m_CombatAIFlags & 1) != 0)
    {
        // The sum is stored rounded but compared unrounded; fmod runs on the rounded value.
        // Only a strictly greater sum wraps and fires FUN_062ed780 (Sys+0x142C).
        double const sumD = (double)dt + (double)m_AttackOverrideTimer;
        m_AttackOverrideTimer = (float)sumD;
        if (sumD > (double)m_AttackOverridePeriod)
        {
            m_AttackOverrideTimer = (float)std::fmod((double)m_AttackOverrideTimer,
                                                               (double)m_AttackOverridePeriod);
            m_Sys->m_Targeting.UpdateAttackTargetOverride();
        }

        // FUN_062ed5a0. Null skips the rest without clearing m_InSightsTargetID.
        IObjRW* const target = m_Sys->m_Targeting.GetTarget();
        if (target != nullptr)
        {
            // FUN_062ed5e0's result and Dt are pushed to FUN_062eb670, which reads only the
            // Target argument.
            (void)m_Sys->m_Targeting.GetSubTarget();
            m_Sys->m_GunGroups.RunFireControlTick(target);

            // Report the target to the content callback once it is in sights: FUN_062e5190
            // (-0.7f) and FUN_062e4500 (600.0f at DAT_063a034c). Any failed test zeroes +0xE8.
            AITarget* const selfRecord = &m_Sys->m_SelfTarget;
            bool inSights = false;
            if (m_ContentCbPtr != nullptr
                && !m_Sys->m_SelfTarget.m_Iface->IsPlayer()
                && IsAlignedAndOutsideHeadingCone(selfRecord, target, -0.7f)
                && IsWithinInterceptRangeOfIface(selfRecord, target, 600.0f))
            {
                inSights = true;
            }

            if (inSights)
            {
                // get_id is called twice, as retail; ship_in_sights_event is ContentCallback
                // slot +0x0C.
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
    }

    // Non-player ships run the auto-turret scan and fire (FUN_062e9c50, FUN_062ea050).
    if (!externalIfaceFlag)
    {
        m_Sys->m_GunGroups.ScanAutoTurretTargets(dt);
        m_Sys->m_GunGroups.FireAutoTurrets();
    }

    // FUN_062dd760.
    m_Pathfind->Update(dt);

    // The watched object is re-read with no null test (the null arm reads address 0, as in
    // retail). For the player a nonzero m_LastCommandedDirection is re-dispatched; NaN still
    // dispatches.
    if (ObjRwFromWatchable(m_WatchablePtr)->IsPlayer())
    {
        // Unrounded for the compare.
        double const magSq = (double)m_LastCommandedDirection.x * m_LastCommandedDirection.x
                           + (double)m_LastCommandedDirection.y * m_LastCommandedDirection.y
                           + (double)m_LastCommandedDirection.z * m_LastCommandedDirection.z;
        if (magSq != 0.0)
            UpdateCurrentBehaviorDirection(m_LastCommandedDirection);
    }

    // Scan-state reconciliation: Sys+0x1434 is Targeting.m_AttackState. On a change the flag is
    // stored in +0xF8 and reported through scan_state_change (ContentCallback slot +0x18).
    if (m_ContentCbPtr != nullptr)
    {
        int const* dirDwords = reinterpret_cast<int const*>(&m_DirectiveStorage);
        bool newContentFlag = (m_Sys->m_Targeting.m_AttackState == CTargetManager::ATTACK_STATE_COMBAT_OVER) && (m_CurrentBehaviorIndex == BEHAVIOR_GOTO)
                             && (dirDwords[0] == 0 || dirDwords[1] == 1);
        if (newContentFlag != (m_ScanState != 0))
        {
            m_ScanState = newContentFlag ? 1 : 0;
            m_ContentCbPtr->ScanStateChange(newContentFlag);
        }
    }

    // ========================================================================
    // The behavior dispatch tail. Behavior slots used: OnEvaluateReadiness +0x14, GetStatus
    // +0x24, AllowUserSteering +0x2c, GetDockTarget +0x68. FUN_062d3420 is
    // SetCurrentBehavior.
    // ========================================================================

    // m_BehaviorTimerA/B/C accumulators (see common_iface.h). A's sum is stored first, then
    // wrapped with fmod once it reaches 3.0f (DAT_063a0340). The new C is kept in a local for
    // OnEvaluateReadiness. Unordered does not wrap; fmod runs on the rounded value.
    bool timerAWrapped = false;
    bool reevaluate = false;
    float const newTimerC = dt + m_BehaviorTimerC;
    {
        double const newTimerAExt = (double)dt + m_BehaviorTimerA;
        float const newTimerA = (float)newTimerAExt;
        m_BehaviorTimerA = newTimerA;
        m_BehaviorTimerB = dt + m_BehaviorTimerB;
        m_BehaviorTimerC = newTimerC;
        if (newTimerAExt >= 3.0)
        {
            m_BehaviorTimerA = (float)std::fmod((double)newTimerA, 3.0);
            timerAWrapped = true;
            reevaluate = true;
        }
    }

    // Retail keeps this in the dead Dt parameter slot.
    int* const dirDwords = reinterpret_cast<int*>(&m_DirectiveStorage);
    bool const directiveArmed = (dirDwords[0] != 0) && (dirDwords[1] == 0);

    // Behavior 6 always resets m_BehaviorTimerA and counts as a wrap.
    bool currentIsIndex6 = false;
    if (m_CurrentBehaviorIndex == BEHAVIOR_IDLE)
    {
        timerAWrapped = true;
        m_BehaviorTimerA = 0.0f;
        reevaluate = true;
        currentIsIndex6 = true;
    }

    // Both guards exit through KeepCacheScope.
    if (m_CurrentBehaviorIndex == -1)
    {
        return;
    }
    CBehavior* currentBehavior = m_BehaviorDispatchTable[m_CurrentBehaviorIndex];
    if (currentBehavior == nullptr)
    {
        return;
    }

    // On a timer wrap, poll the active behavior. A result of 4 means "this behavior is done":
    // back to m_DefaultBehaviorIndex plus a m_DirectiveCallbacks[] fan-out.
    if (timerAWrapped)
    {
        int const polled = currentBehavior->OnEvaluateReadiness(newTimerC);

        // An armed directive suppresses the wrap-driven re-evaluation.
        if (!currentIsIndex6 && directiveArmed)
            reevaluate = false;

        if (polled == 4)
        {
            // Re-read (and re-tested against -1) because OnEvaluateReadiness may have changed it.
            int const finishedIndex = m_CurrentBehaviorIndex;
            m_PendingDirectiveResult = 2;
            m_PendingCompletedBehavior = finishedIndex;
            if (finishedIndex != -1)
            {
                dirDwords[0] = 0;
                SetCurrentBehavior((int)m_DefaultBehaviorIndex, true, nullptr);
                NotifyDirectiveCallbacks();
            }
            m_PendingCompletedBehavior = -1;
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

    // Two AI-target-list probes on Sys->Timers, each forcing a re-evaluation unless the
    // behavior they would switch to is already current. Skipped while a directive is armed.
    if (!directiveArmed)
    {
        if (m_Sys->m_Timers.IsTimer3Active() && m_CurrentBehaviorIndex != BEHAVIOR_FACE)   // FUN_062e8830
            reevaluate = true;
        if (m_Sys->m_Timers.HasMissileReactionTarget() && m_CurrentBehaviorIndex != BEHAVIOR_EVADE)
            reevaluate = true;
    }

    // The rest is gated on the watched object being the player. Retail re-derives
    // m_WatchablePtr - 8 and calls is_player with no null test (the null arm reads address 0).
    IObjRW* const watchedObj = ObjRwFromWatchable(m_WatchablePtr);
    if (watchedObj->IsPlayer())
    {
        // On the player's own ship a status 2 or 3 behavior is abandoned right away.
        if (behaviorStatus == BEHAVIOR_UPDATE_FINISHED || behaviorStatus == BEHAVIOR_UPDATE_ABORTED)
            SetCurrentBehavior((int)m_DefaultBehaviorIndex, true, nullptr);

        // Defaults, overwritten below.
        m_AllowUserSteering = 1;
        m_DockingPortFlag = 0;
        m_DockingPortStatus = 0;
        reevaluate = false;

        // Behavior 19 has no docking-probe handling.
        if (m_CurrentBehaviorIndex != -1 && m_CurrentBehaviorIndex != BEHAVIOR_FREE_FLIGHT)
        {
            // The entry is called (+0x2c) with no null test.
            CBehavior* const active = m_BehaviorDispatchTable[m_CurrentBehaviorIndex];
            {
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
                    // FUN_062ecaf0 on Sys+0x1364 returns the leader, already -8 adjusted.
                    proximityGated = true;
                    IObjRW* const partner =
                        m_Sys->m_FormationLeaders.GetCurrentLeader();
                    if (partner != nullptr)
                    {
                        if (SinglePlayer())
                        {
                            // Single player reaches through the partner ship's own behavior
                            // manager and asks its dock behavior ([+0x190], table[7]).
                            CObject const* const partnerObj = partner->Cobject();
                            if (partnerObj != nullptr
                                && IsObjectClass(partnerObj, CObject::CLASS_SHIP))
                            {
                                IBehaviorManager* const partnerMgr =
                                    static_cast<CEqObj*>(const_cast<CObject*>(partnerObj))->GetBehaviorInterface();
                                // The manager is null-tested, its table[7] is not.
                                if (partnerMgr != nullptr && partnerMgr->m_CurrentBehaviorIndex == BEHAVIOR_DOCK)
                                {
                                    target = partnerMgr->m_BehaviorDispatchTable[7]->GetDockTarget();
                                }
                            }
                        }
                        else
                        {
                            // Multiplayer asks the partner for its own current target.
                            if (partner->GetBehaviorID() == BEHAVIOR_DOCK)
                                partner->GetTarget(target);
                        }
                    }
                }

                if (target != nullptr)
                {
                    unsigned targetType = 0;
                    target->GetType(targetType);

                    // The leader path also requires the target within 1000 units (squared
                    // 1.0e6f at DAT_063a03ec); strict `<`, unordered fails.
                    bool inRange = true;
                    if (proximityGated)
                    {
                        // Both get_position calls in this order; the sum stays on the x87 stack.
                        Vector const& selfPos = ObjRwFromWatchable(m_WatchablePtr)->GetPosition();
                        Vector const& tgtPos = target->GetPosition();
                        double const dx = (double)tgtPos.x - selfPos.x;
                        double const dy = (double)tgtPos.y - selfPos.y;
                        double const dz = (double)tgtPos.z - selfPos.z;
                        inRange = ((dz * dz + dy * dy) + dx * dx) < 1000000.0f;
                    }

                    if (inRange)
                    {
                        // Bit 7 of the target's type word picks status 2 over 1.
                        m_DockingPortStatus = ((targetType & OBJ_TRADELANE_RING) != 0) ? 2 : 1;
                    }
                }
            }
        }
    }

    // A locked-maneuvers manager never re-evaluates.
    if (m_LockManeuversByte != 0)
        reevaluate = false;

    if (reevaluate)
    {
        // --------------------------------------------------------------------
        // Re-evaluation: score all 21 candidates, then pick one -- deterministically if any
        // scored exactly 1.0, otherwise by a weighted random draw over the prefix sums. The
        // state graph's transition matrix at m_StateGraph+0x48 is 21x21.
        // --------------------------------------------------------------------
        int scoreCount = 0;
        bool foundUnityWeight = false;
        for (int index = 0; index < 21; ++index)
        {
            CBehavior* const candidate = m_BehaviorDispatchTable[index];

            // Retail re-reads m_StateGraph and m_CurrentBehaviorIndex every iteration;
            // OnEvaluateReadiness can change either.
            float weight = m_StateGraph->weights[m_CurrentBehaviorIndex][index];

            // An armed directive naming this behavior gets a token weight of 0.001f: enough to
            // stay in the running, not enough to beat a real transition.
            if (dirDwords[0] == 1 && dirDwords[2] == index)
                weight = 0.001f;

            // A zero-weight transition is not allowed; the candidate is not polled.
            if (weight == 0.0)
                continue;

            // Retail polls without a null check. Verdict 0 means "definitely me" (1.0f), 2..4
            // "definitely not me" (0.0f, rejected below); anything else keeps the weight.
            int const verdict = candidate->OnEvaluateReadiness(m_BehaviorTimerC);
            float value;
            if (verdict == 0)
                value = 1.0f;
            else if (verdict >= 2 && verdict <= 4)
                value = 0.0f;
            else
                value = weight;

            // Strictly positive only.
            if (!(value > 0.0))
                continue;

            m_BehaviorScores[scoreCount].weight = value;
            m_BehaviorScores[scoreCount].behaviorIndex = index;
            if (value == 1.0)
                foundUnityWeight = true;
            ++scoreCount;
        }

        if (scoreCount == 0)
        {
            // Nothing is eligible: retire any armed directive and fall back to
            // m_DefaultBehaviorIndex unless it is already current.
            if (dirDwords[0] == 1)
            {
                m_PendingDirectiveResult = 2;
                m_PendingCompletedBehavior = dirDwords[2];
                dirDwords[0] = 0;
            }
            if (m_CurrentBehaviorIndex != (int)m_DefaultBehaviorIndex)
                SetCurrentBehavior((int)m_DefaultBehaviorIndex, false, nullptr);
        }
        else
        {
            int chosen = -1;
            if (foundUnityWeight)
            {
                // The draw is skipped and the last entry scoring exactly 1.0 wins.
                for (int index = 0; index < scoreCount; ++index)
                {
                    if (m_BehaviorScores[index].weight == 1.0)
                        chosen = m_BehaviorScores[index].behaviorIndex;
                }
                SetCurrentBehavior(chosen, false, nullptr);
            }
            else
            {
                // Prefix sums in place, then draw. DAT_063997d0 = 1/32768, DAT_0639b984 =
                // the float 1.0e-5f, DAT_0639c3f0 = that float widened to a double
                // (9.999999747378752e-06; bytes 00 00 00 80 b5 f8 e4 3e), which is added
                // to the product at 062d32d1. The running total stays unrounded while each
                // prefix sum is stored as a float; the total is rounded once.
                double total = 0.0;
                for (int index = 0; index < scoreCount; ++index)
                {
                    float const own = m_BehaviorScores[index].weight;
                    m_BehaviorScores[index].weight = (float)(total + (double)own);
                    total = (double)own + total;
                }
                float const totalF = (float)total;

                // One rounding, at the end.
                double const unit = (double)rand() * (double)(1.0f / 32768.0f);
                float const pick = (float)(
                    ((double)totalF - (double)(1.0e-5f)) * unit +
                    (double)(1.0e-5f));

                // Walk to the first prefix sum strictly greater than the draw. Retail
                // (062d32e0..062d32f2) walks the 21-entry table, not the ScoreCount scores of
                // this tick, so a draw above the last stored prefix sum (only when the eligible
                // weights sum to less than about 1e-5) reads scores of earlier ticks or the
                // dword at +0xBC. The port stops at the last stored score.
                int picked = 0;
                while (picked < scoreCount - 1 && !(m_BehaviorScores[picked].weight > pick))
                    ++picked;
                chosen = m_BehaviorScores[picked].behaviorIndex;

                // .text:062d32f4: a chosen index of -1 hits INT3 (an assertion); execution past
                // it still makes the SetCurrentBehavior call with the -1. The bounded walk above
                // only reaches stored scores, so the port does not get here with -1.
                if (chosen == -1)
                    __debugbreak();
                SetCurrentBehavior(chosen, false, nullptr);
            }
        }
    }

    // Hand the accumulated m_BehaviorTimerB to the active behavior every 0.2s (DAT_063a0344),
    // or at once when m_BehaviorDirty is set or this tick re-evaluated. Retail reads the table
    // entry with no range or null test.
    CBehavior* const tickBehavior = m_BehaviorDispatchTable[m_CurrentBehaviorIndex];
    {
        if (m_BehaviorTimerB >= 0.2f || m_BehaviorDirty != 0 || reevaluate)
        {
            tickBehavior->m_DeltaTime = m_BehaviorTimerB;
            tickBehavior->OnUpdate();
            m_BehaviorTimerB = 0.0f;
            m_BehaviorDirty = 0;
        }

        // Unconditional end-of-tick call (the base body for this slot is a bare RET).
        tickBehavior->PostUpdate();
    }

    // A pending directive result whose behavior is still running, or is 8, completes now.
    if (m_PendingCompletedBehavior != -1 && (m_PendingCompletedBehavior == m_CurrentBehaviorIndex || m_PendingCompletedBehavior == BEHAVIOR_LAUNCH))
    {
        dirDwords[0] = 0;
        SetCurrentBehavior((int)m_DefaultBehaviorIndex, true, nullptr);
        NotifyDirectiveCallbacks();
    }
    m_PendingCompletedBehavior = -1;

    // KeepCacheScope's destructor releases the keep-cache flag on the way out.
}

void IBehaviorManager::NotifyDirectiveCallbacks()
{
    // The m_DirectiveCallbacks[5] fan-out UpdateBehaviorTick runs at both transition-completed
    // sites (two identical unrolled loops in retail). DirectiveCallback slot 0
    // (OnDirectiveComplete) gets m_PendingCompletedBehavior (+0x11c) first and
    // m_PendingDirectiveResult (+0x118) second.
    for (int index = 0; index < 5; ++index)
    {
        pub::AI::CDirectiveCallback* const cb = m_DirectiveCallbacks[index];
        if (cb != nullptr)
            cb->OnDirectiveComplete(m_PendingCompletedBehavior, m_PendingDirectiveResult);
    }
}

// FUN_062d29a0, RET 8.
void IBehaviorManager::SetDirectiveResult(int completedBehavior, int directiveResult)
{
    m_PendingDirectiveResult = directiveResult;
    m_PendingCompletedBehavior = completedBehavior;
}

// FUN_062d35c0.
void IBehaviorManager::RelevelShipUpDirection(bool apply)
{
    if (m_LevelCameraFlag == 0)
        return;

    // The watched ship (unguarded); its rotation is copied before bApply is tested.
    Matrix const rotation = ObjRwFromWatchable(m_WatchablePtr)->GetTransform().rotation;
    if (!apply)
        return;

    // The forward axis's y, compiled as a dot product with (0, 1, 0), unrounded; returns
    // unless the threshold is strictly greater.
    double const forwardY =
        std::fabs((static_cast<double>(rotation.e[2][2]) + rotation.e[0][2]) * 0.0f + rotation.e[1][2]);
    float const levelThreshold = BitCast<float>(0x3f34fdf4u);      // DAT_063a033c, 0.707f
    if (!(levelThreshold > forwardY))
        return;

    // m_LevelCameraFlag is cleared around the gate query (FUN_062e92e0 reads it back through
    // get_camera_level_status).
    m_LevelCameraFlag = 0;
    if (m_Sys->m_Thrust.CheckSteeringGate())
    {
        m_ShipUpDirection = Vector{ 0.0f, 1.0f, 0.0f };
        m_ShipUpDirFlag = 0;
    }
    m_LevelCameraFlag = 1;
}

// FUN_062d2ad0.
bool IBehaviorManager::RequestFleeDestination(Uint objectID,
                                              pub::AI::CContentCallback::FleeReason reason,
                                              pub::AI::CContentCallback::FleeDestinationType& outType,
                                              Vector& outPosition, Uint& outParam, float& outRadius)
{
    // Tail-jumps to the callback's slot 4 with the six stack arguments unchanged.
    if (m_ContentCbPtr != nullptr)
        return m_ContentCbPtr->RequestFleeDestination(objectID, reason, outType, outPosition,
                                                      outParam, outRadius);
    // is_player for effect, result discarded. No null tests in retail.
    (void)m_Sys->m_SelfTarget.m_Iface->IsPlayer();
    return false;
}

// FUN_062d29c0.
bool IBehaviorManager::NotifyFollowEvent(Uint objectID1, Uint objectID2,
                                         pub::AI::CContentCallback::FollowStatusType status,
                                         float distance)
{
    if (m_Sys->m_Targeting.m_AttackState == CTargetManager::ATTACK_STATE_ENGAGED || m_CurrentBehaviorIndex != BEHAVIOR_FOLLOW)
        return false;
    // The callback's slot 0.
    if (m_ContentCbPtr != nullptr)
    {
        m_ContentCbPtr->FollowEvent(objectID1, objectID2, status, distance);
        return true;
    }
    // is_player for effect.
    (void)m_Sys->m_SelfTarget.m_Iface->IsPlayer();
    return false;
}

// FUN_062d2a10.
bool IBehaviorManager::NotifyTetherEvent(Uint objectID1, Uint objectID2,
                                         pub::AI::CContentCallback::TetherStatusType status,
                                         Vector const& position)
{
    if (m_Sys->m_Targeting.m_AttackState == CTargetManager::ATTACK_STATE_ENGAGED)
        return false;
    if (m_CurrentBehaviorIndex != BEHAVIOR_GOTO && m_CurrentBehaviorIndex != BEHAVIOR_DOCK)
        return false;
    // The callback's slot 1 (+0x04).
    if (m_ContentCbPtr != nullptr)
    {
        m_ContentCbPtr->TetherObjectEvent(objectID1, objectID2, status, position);
        return true;
    }
    // is_player for effect.
    (void)m_Sys->m_SelfTarget.m_Iface->IsPlayer();
    return false;
}

// FUN_062d2a70.
bool IBehaviorManager::NotifyGuideEvent(unsigned selfID, unsigned watchedID, int eventCode,
                                        float clearance, Vector const* point)
{
    // Only while attacking (+0x1434) and Guide (0xe) is the current behavior.
    if (m_Sys->m_Targeting.m_AttackState == CTargetManager::ATTACK_STATE_ENGAGED || m_CurrentBehaviorIndex != BEHAVIOR_GUIDE)
        return false;

    // m_ContentCbPtr (+0x110) slot 2.
    if (m_ContentCbPtr != nullptr)
    {
        m_ContentCbPtr->LeadObjectEvent(
            selfID, watchedID, (pub::AI::CContentCallback::LeadProgressType)eventCode, clearance, *point);
        return true;
    }

    // Retail still calls is_player() for effect before returning false.
    (void)m_Sys->m_SelfTarget.m_Iface->IsPlayer();
    return false;
}

bool IBehaviorManager::SetCurrentBehavior(int newIndex, bool force, void* directiveArg)
{
    // FUN_062d3420, RET 0xc. No null test on the iface.
    int effectiveIndex = newIndex;

    if (m_Sys->m_SelfTarget.m_Iface->IsPlayer())
    {
        // m_ManeuverMask bit (NewIndex + 1), then m_LockManeuversByte; either refuses.
        if ((m_ManeuverMask & (2u << ((unsigned)newIndex & 31))) != 0)
            return false;
        if (m_LockManeuversByte != 0)
            return false;

        // Behavior 6 as the player becomes m_DefaultBehaviorIndex instead, and every steering
        // input on the ThrustManager (Sys+0x18) is released on the way.
        if (newIndex == BEHAVIOR_IDLE)
        {
            effectiveIndex = (int)m_DefaultBehaviorIndex;
            ThrustManager* const thrust = &m_Sys->m_Thrust;
            thrust->SetThrottle(0.0f, THROTTLE_MODE_CRUISE);                           // FUN_062e89a0(0, 2)
            thrust->SetThrottle(0.0f, THROTTLE_MODE_ENGINE);                           // FUN_062e89a0(0, 0)
            // Retail re-zeroes the same stack scratch before each of the next two calls.
            Vector zero;
            zero.x = 0.0f;
            zero.y = 0.0f;
            zero.z = 0.0f;
            thrust->SetAxisThrottle(zero);                           // FUN_062e8c20
            zero.x = 0.0f;
            zero.y = 0.0f;
            zero.z = 0.0f;
            thrust->SetNudgeDirection(zero);                         // FUN_062e8ce0
            thrust->SetStrafeDir(STRAFE_NONE);                        // FUN_062e9030(0)
            thrust->SetThrustersActive(false);                       // FUN_062e9120(0)
        }
    }

    if (m_CurrentBehaviorIndex == effectiveIndex && !force)
        return true;

    // An index of -1 leaves its pointer at 0; no other bound is checked.
    CBehavior* const outgoing = (m_CurrentBehaviorIndex != -1)
                                   ? m_BehaviorDispatchTable[m_CurrentBehaviorIndex]
                                   : nullptr;
    CBehavior* const incoming = (effectiveIndex != -1)
                                   ? m_BehaviorDispatchTable[effectiveIndex]
                                   : nullptr;

    bool result = true;

    if (outgoing != nullptr)
        outgoing->OnDisengage();

    // With a directive, the incoming entry's slot 10 (+0x28) answers; OnEngage runs
    // regardless.
    if (incoming != nullptr)
    {
        if (directiveArg != nullptr)
            result = incoming->OnApplyDirective(directiveArg);
        incoming->OnEngage();
    }

    m_CurrentBehaviorIndex = effectiveIndex;

    // No guard on the watched object; a CEqObj owner gets the new index in CEqObj+0x1a0.
    IObjRW* const watchedObj = ObjRwFromWatchable(m_WatchablePtr);
    CObject const* const owned = watchedObj->Cobject();
    if (owned != nullptr && IsObjectClass(owned, CObject::CLASS_EQ_OBJ))
    {
        static_cast<CEqObj*>(const_cast<CObject*>(owned))->m_BehaviorIndex = effectiveIndex;
    }

    return result;
}

// LAB_062d3f90 -- vftable 063a037c slot 0, the only virtual of retail IBehaviorManager.
// thiscall, RET 4; jump table at .text:062d42f0 (8 entries). `Rec` is Sys+0x1364 and `Data`
// is [Event+4]. The Rec helpers are FormationLeaderState members: FUN_062ec590
// SetLeaderDockTargetID, FUN_062ec5d0 SetDirectiveOrder, FUN_062ec650 SetLeaderExitGateID, FUN_062ec6a0
// SuppressCurrentLeader.
void IBehaviorManager::OnEvent(BehaviorManagerEvent const* event)
{
    if (m_CurrentBehaviorIndex == -1)
        return;
    if ((unsigned int)event->type > 7)
        return;

    void* const data = event->data;
    FormationLeaderState* const rec = &m_Sys->m_FormationLeaders;  // Sys + 0x1364
    switch (event->type)
    {
    case BehaviorManagerEvent::EVENT_DAMAGE_TAKEN:
        // FUN_062e86d0(Sys+0x34, Data).
        m_Sys->m_Timers.AccumulateTimerLevel(data);
        return;

    case BehaviorManagerEvent::EVENT_MUNITION_HIT:
        // Retail (062d4259) hands the record's first dword to a member of Sys+0x34 whose body is
        // the ICF-folded `RET 4` at 062ed730 (Ghidra: MetaList<GoodDesc>::operator=); the event
        // does nothing, and the port does not read the record.
        return;

    case BehaviorManagerEvent::EVENT_SET_MANEUVER:
    {
        // A type-2 directive whose target is the maneuver's Flag is completed.
        SetManeuverInfo const* const maneuver = static_cast<SetManeuverInfo const*>(data);
        int* const dir = reinterpret_cast<int*>(&m_DirectiveStorage);
        if (dir[0] != 2)
            return;
        int const oldTarget = dir[2];
        if ((int)maneuver->flag != oldTarget)
            return;
        dir[0] = 0;
        dir[2] = -1;
        m_PendingDirectiveResult = 0;
        m_PendingCompletedBehavior = oldTarget;
        return;
    }

    case BehaviorManagerEvent::EVENT_OBJECT_LEFT_SYSTEM:
    {
        // GateType / ShipId are re-read from memory at every use, as retail does.
        BehaviorLeftSystemEvent* const left = static_cast<BehaviorLeftSystemEvent*>(data);
        unsigned int& leftID = left->shipID;
        unsigned int const& leftFlags = left->gateType;

        m_Sys->m_GunGroups.ClearGunTargets();

        // No null test on the watcher; a CShip (& 0x503) gets leaving_system_update.
        CObject const* const watchedCobj =
            ObjRwFromWatchable(m_WatchablePtr)->Cobject();
        if (watchedCobj != nullptr &&
            IsObjectClass(watchedCobj, CObject::CLASS_SHIP))
            static_cast<CShip*>(const_cast<CObject*>(watchedCobj))->LeavingSystemUpdate(leftID);

        if (leftID == m_Sys->m_SelfTarget.m_Iface->GetID())
            rec->SetLeaderExitGateID(0);

        m_Sys->ClearFormationLeaderWatcherIfTarget((int)leftID);

        // Behavior slot 21 (+0x54) with the ShipId dword.
        for (int index = 0; index < 21; ++index)
        {
            CBehavior* const entry = m_BehaviorDispatchTable[index];
            if (entry != nullptr)
                entry->OnObjectLeftSystem(reinterpret_cast<void*>((uintptr_t)leftID));
        }

        if ((leftFlags & (OBJ_JUMP_GATE | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE)) != 0)
        {
            // get_formation_leader (+0xb0), return value ignored; the watcher is not tested.
            IObjRW* leader = nullptr;
            ObjRwFromWatchable(m_WatchablePtr)->GetFormationLeader(leader);
            if (leader != nullptr &&
                leader->GetID() == leftID)
            {
                // The leader's id is read first.
                IObjRW* const self = ObjRwFromWatchable(m_WatchablePtr);
                unsigned int const leaderID = leader->GetID();
                if (leaderID != self->GetID())
                    rec->SetLeaderExitGateID(left->gateID);
            }
            // Behavior slot 22 (+0x58); the entry is not null-tested.
            m_BehaviorDispatchTable[m_CurrentBehaviorIndex]->OnEvent(
                const_cast<BehaviorManagerEvent*>(event));
        }

        if ((leftFlags & (OBJ_JUMP_GATE | OBJ_JUMP_HOLE)) == 0)
            return;
        if (!m_Sys->m_SelfTarget.m_Iface->IsPlayer())
            return;
        if (m_CurrentBehaviorIndex != BEHAVIOR_FORMATION)
            return;
        if (leftID != m_Sys->m_SelfTarget.m_Iface->GetID())
            return;
        SetCurrentBehavior((int)m_DefaultBehaviorIndex, true, nullptr);
        return;
    }

    case BehaviorManagerEvent::EVENT_TRADELANE:
    {
        // FUN_062ecaf0 returns the leader (already -8 adjusted) or 0. The behavior slot 22 call
        // is unconditional (entry not null-tested).
        BehaviorTradelaneEvent const* const lane = static_cast<BehaviorTradelaneEvent const*>(data);
        IObjRW* const watched = m_Sys->m_FormationLeaders.GetCurrentLeader();
        if (watched != nullptr)
        {
            if (watched->GetID() ==
                lane->shipID)
                rec->SetDirectiveOrder(lane->enteringLane,
                                       lane->entranceID,
                                       lane->exitID,
                                       lane->fastExit,
                                       *reinterpret_cast<unsigned int const*>(&lane->speed));
        }
        m_BehaviorDispatchTable[m_CurrentBehaviorIndex]->OnEvent(
            const_cast<BehaviorManagerEvent*>(event));
        return;
    }

    case BehaviorManagerEvent::EVENT_DOCK_REQUEST:
    {
        BehaviorDockRequestEvent const* const request = static_cast<BehaviorDockRequestEvent const*>(data);
        IObjRW* const watched = m_Sys->m_FormationLeaders.GetCurrentLeader();
        if (watched == nullptr)
            return;
        if (watched->GetID() !=
            request->shipID)
            return;
        if ((request->targetType & 0x120) == 0)
            return;
        rec->SetLeaderDockTargetID(request->targetID,
                        request->hasPort);
        return;
    }

    case BehaviorManagerEvent::EVENT_MISSILE_LAUNCHED:
        // FUN_062e8720(Sys+0x34, Data).
        m_Sys->m_Timers.AppendTimerListEntry(data);
        return;

    case BehaviorManagerEvent::EVENT_OBJECT_DYING:
        // Otherwise FUN_062ec6a0 (sets Rec+0xc5).
        if (*static_cast<unsigned int const*>(data) ==
            m_Sys->m_SelfTarget.m_Iface->GetID())
        {
            SetCurrentBehavior((int)m_DefaultBehaviorIndex, false, nullptr);
            m_TickSuppressedFlag = 1;
            return;
        }
        m_Sys->m_FormationLeaders.SuppressCurrentLeader();
        return;
    }
}
