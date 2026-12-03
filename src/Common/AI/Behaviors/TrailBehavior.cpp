// The Trail behavior: the ship tails a target at a set distance, matching its throttle.
//
// The class is declared in TrailBehavior.h. It owns a MatchThrottle2, Face, Move and
// Afterburner idea; OnApplyDirective takes a DirectiveTrailOp.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class TrailBehavior.

#include "TrailBehavior.h"

#include "Port/BitCast.h"  // BitCast
#include "Common/AISteer.h"        // AITarget, GetIfaceVectorMagnitude, GetIfacePositionOrZero,
                                   // ClampedDot3, BearingAngleToIface, IsAlignedAndOutsideHeadingCone,
                                   // GetInterceptClearanceOfIface, GetObjectTypeOrZero
#include "Common/Csys.h"           // Transform, Acquire3DMathEngine
#include "Common/IObjInspectImpl.h"          // IObjInspect, IObjRW, IBehaviorManager, ObjInspectOf, ObjRwFromWatchable
#include "Common/CmnMisc.h"           // PlayerTrailAvailable
#include "Common/PubAI.h"            // pub::AI::ContentCallback, TrailUseStruct
#include "Common/SystemManager.h"  // SystemManager -- what m_SysMgr points at
#include "X86Math/X86Math.h"               // CI3DMathEngine::TransformMatrix (+0x2c)

#include <cmath>
#include <cstring>

#include "Math/X87Trig.h" // X87CosF (retail FCOS in the ctor and OnEngage)
#include "AI/AISteerInternal.h"  // the free AI geometry functions

namespace
{
    // .data:DAT_063fc538, the 3DMathEngine pointer OnUpdate fetches lazily through FUN_06391cf0.
    CI3DMathEngine* g_TrailMathEngine = nullptr;

    // SystemManager+0x14fc, the owner's own AITarget record.
    AITarget* NavOf(SystemManager* sys)
    {
        return &sys->m_SelfTarget;
    }

    pub::AI::Personality::TrailUseStruct const& TrailParamsOf(SystemManager* sys)
    {
        return sys->m_PersonalityData.m_TrailParams;
    }

    // The inlined get_type refresh on the AITarget (latch +0x1579); the flag is raised after
    // the call.
    unsigned RefreshNavFlags(AITarget* nav)
    {
        if (nav->m_FlagsValid == 0)
        {
            nav->m_Iface->GetType(nav->m_CachedFlags);
            nav->m_FlagsValid = 1;
        }
        return nav->m_CachedFlags;
    }

    bool OwnShipIsPlayer(SystemManager* sys)
    {
        return sys->m_SelfTarget.m_Iface->IsPlayer();
    }

    // The [-1, 1] clamp SetDirection applies to both axes (062cb1d7); NaN becomes -1. Retail's
    // third compare re-tests the lower bound where it can no longer hold.
    float ClampUnit(float value)
    {
        if (!(value > -1.0f))
            return -1.0f;
        if (!(value < 1.0f))
            return 1.0f;
        return value;
    }
}

// ----------------------------------------------------------------------------
// FUN_062ca350.
// ----------------------------------------------------------------------------
CTrailBehavior::CTrailBehavior(int inTypeID)
    : CBehavior(inTypeID)
    , m_MatchThrottle()               // FUN_062d5aa0
    , m_Face()                        // FUN_062d6750
    , m_Move()                        // FUN_062d4e60
    , m_Afterburner()                 // FUN_062da500
    , m_DirectiveTarget()             // retail then runs a no-op set_pointer guard
    , m_LeaderID1dc(0)
    , m_HasDirectiveTarget1e0(0)     // not written by retail's ctor; SetContext clears it
    , m_TrailOffset1e4(0.0f)
    , m_TrailDistance1e8(50.0f)
    , m_Lagging1ec(0)                // not written by retail's ctor; OnEngage clears it
    , m_FacingCos1f0(X87CosF(0.5235987901687622))   // FCOS, then stored to float
    , m_LagTimer1f4(0.0f)             // not written by retail's ctor; OnEngage clears it
    , m_AxisTimer1f8(0.0f)            // not written by retail's ctor; OnEngage clears it
    , m_LagTime1fc(2.5f)
    , m_AxisPause200(5.0f)
    , m_AxisTime204(3.0f)
    , m_AxisZ208(0.0f)
    , m_Afterburner20c(0)
    , m_Scale210(1.0f)
    , m_AxisArmed214(0)
    , m_SightTimer218(0.0f)           // not written by retail's ctor; OnEngage clears it
    , m_SightTime21c(4.0f)
    , m_TrailExtent220(0.0f)          // not written by retail's ctor; OnUpdate writes it
    , m_Field224(0.0385f)             // overwritten below with the exact bits
    , m_Field228(400.0f)
    , m_DirectionSet22c(0)
    , m_DirectionX230(0.0f)
    , m_DirectionY234(0.0f)
    , m_DirectionZ238(0.0f)
    , m_MatchThrottle23c(0)
    , m_Field240(20.0f)
    , m_CatchUpRange244(1500.0f)
{
    m_Field224 = BitCast<float>(0x3d1de9e7u);
}

// FUN_062ca4c0 (scalar deleting FUN_062ca4a0): the four set_pointer(0) calls are the members'
// own watcher destructors, then ~Behavior (FUN_062d2080).
CTrailBehavior::~CTrailBehavior()
{
}

// ----------------------------------------------------------------------------
// Slot 1, LAB_062ca570.
// ----------------------------------------------------------------------------
bool CTrailBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    bool const ok = BindContext(owner, manager, sys);              // FUN_062d2090
    if (!ok)
        return ok;

    // Every idea gets (Object = +0x14, Handle = +0x24, Context = Manager). Results unread.
    m_HasDirectiveTarget1e0 = 0;
    m_Face.SetContext(m_OwnerContext, m_SysMgr, manager);
    m_MatchThrottle.SetContext(m_OwnerContext, m_SysMgr, manager);
    m_MatchThrottle.SetMaxBearing(3.14159274f);                       // ICF fold 063275d0
    m_MatchThrottle.SetCatchUpRange(m_CatchUpRange244);                 // FUN_062d6740
    if (!m_OwnerContext->IsPlayer())
        m_MatchThrottle.SetAllowAfterburner(true);                              // FUN_062d6730
    m_Move.SetContext(m_OwnerContext, m_SysMgr, manager);
    m_Move.SetMode(MOVE_MODE_TRADELANE);                                                // FUN_062d5980
    m_Afterburner.SetContext(m_OwnerContext, m_SysMgr, manager);
    return ok;
}

// ----------------------------------------------------------------------------
// Slot 3, LAB_062ca640.
// ----------------------------------------------------------------------------
void CTrailBehavior::OnEngage()
{
    CBehavior::OnEngage();
    SetAvoidanceAllowed(1, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);                                            // FUN_062d21d0

    // The owner's target, else the directive target.
    IObjRW* leader = m_SysMgr->m_Targeting.GetTarget();              // FUN_062ed5a0
    if (leader == nullptr)
        leader = WatchedObject(m_DirectiveTarget);

    m_Lagging1ec = 0;
    m_LagTimer1f4 = 0.0f;
    m_AxisTimer1f8 = 0.0f;

    if (OwnShipIsPlayer(m_SysMgr))
    {
        // The owner's own cruise state into m_MatchThrottle's +0x38.
        bool cruise = false;
        m_OwnerContext->IsCruiseActive(cruise);
        m_MatchThrottle.SetMatchCruise(cruise);                           // FUN_062d6700
    }

    m_DirectionSet22c = 0;
    m_DirectionX230 = 0.0f;
    m_DirectionY234 = 0.0f;
    m_DirectionZ238 = 0.0f;
    m_SightTimer218 = 0.0f;

    if (leader != nullptr)
    {
        m_Move.PublishTargetID(leader->GetID());                     // FUN_062d4e50
        m_Face.PublishTargetID(leader->GetID());
        m_LeaderID1dc = leader->GetID();
    }
    else
    {
        m_Move.PublishTargetID(0);
        m_LeaderID1dc = 0;
    }

    // The personality's TrailUseStruct (Sys+0x16ac).
    pub::AI::Personality::TrailUseStruct const& p = TrailParamsOf(m_SysMgr);
    m_FacingCos1f0 = X87CosF((double)p.trailLockConeAngle);
    m_LagTime1fc = p.trailBreakTime;
    m_AxisTime204 = p.trailMinNoLockTime;
    m_AxisZ208 = p.trailBreakRollThrottle;
    m_Afterburner20c = p.trailBreakAfterburner;
    m_Scale210 = p.trailMaxTurnThrottle;
    m_Face.SetScale94(p.trailMaxTurnThrottle);                        // FUN_062d9490
    m_AxisArmed214 = 0;
    m_MatchThrottle23c = 0;
}

// ----------------------------------------------------------------------------
// Slot 4, FUN_062ca7b0.
// ----------------------------------------------------------------------------
void CTrailBehavior::OnDisengage()
{
    m_HasDirectiveTarget1e0 = 0;
    m_DirectiveTarget.Set(nullptr);
    m_Face.Commit();
    m_MatchThrottle.SetKeepThrottleOnCommit(true);                                  // FUN_062d6710
    m_MatchThrottle.Commit();
    m_Move.Commit();
    m_Afterburner.Commit();
    CBehavior::OnDisengage();
}

// ----------------------------------------------------------------------------
// Slot 5, LAB_062ca820.
// ----------------------------------------------------------------------------
int CTrailBehavior::OnEvaluateReadiness(float unused)
{
    (void)unused;
    SystemManager* const sys = m_SysMgr;
    int result = 2;

    if (!sys->m_FormationLeaders.FollowerDirectiveGateA())     // FUN_062ecb20
    {
        IObjRW* const leader = sys->m_Targeting.GetTarget();
        if (leader != nullptr)
        {
            // FUN_062e61a0 on a fresh GetTarget(); less or unordered leaves.
            if (GetIfaceVectorMagnitude(sys->m_Targeting.GetTarget()) >= 20.0f)
            {
                // A 0x380000 leader type gives up at once.
                unsigned leaderType = 0;                            // not pre-set in retail
                leader->GetType(leaderType);
                if ((leaderType & (OBJ_CRUISER | OBJ_TRANSPORT | OBJ_CAPITAL)) != 0)
                {
                    m_Readiness = m_Disabled ? 3 : result;
                    return m_Readiness;
                }
                if ((RefreshNavFlags(NavOf(sys)) & OBJ_SHIP_MASK) != 0)
                    result = 1;
                // FUN_062e1aa0 against pi/2 (.rdata:0639f5d4); >= or unordered falls through.
                if (BearingAngleToIface(leader, m_OwnerContext) < 1.5707964f)
                {
                    m_Readiness = m_Disabled ? 3 : 2;
                    return m_Readiness;
                }
            }
        }
        if (m_HasDirectiveTarget1e0 != 0)
            result = 1;
    }

    m_Readiness = m_Disabled ? 3 : result;
    return m_Readiness;
}

// ----------------------------------------------------------------------------
// Slot 6, LAB_062ca940.
// ----------------------------------------------------------------------------
EvaluateResult CTrailBehavior::Evaluate(unsigned int context)
{
    (void)context;
    if (!g_PlayerTrailAvailable)
        return EVAL_SKIP;

    IObjRW* const owner = m_OwnerContext;
    IObjRW* target = nullptr;
    owner->GetTarget(target);
    if (target == nullptr)
        return EVAL_SKIP;

    bool inLane = false;
    owner->IsUsingTradelane(&inLane);
    if (inLane)
        return EVAL_SKIP;

    // get_type must succeed and name a ship-class type outside 0x200000.
    unsigned targetType = 0;                                        // not pre-set in retail
    if (target->GetType(targetType) != 0)
        return EVAL_SKIP;
    if ((targetType & OBJ_SHIP_MASK) == 0 || (targetType & OBJ_CAPITAL) != 0)
        return EVAL_SKIP;

    // Behaviors 0xe, 0x11 and 8 cannot be trailed.
    int const targetBehavior = target->GetBehaviorID();
    if (targetBehavior == BEHAVIOR_GUIDE || targetBehavior == BEHAVIOR_FOLLOW || targetBehavior == BEHAVIOR_LAUNCH)
        return EVAL_SKIP;

    // FUN_062e6200 re-reads the type the null-safe way.
    unsigned const typeAgain = GetObjectTypeOrZero(target);
    if ((typeAgain & OBJ_SHIP_MASK) == 0 || (typeAgain & (OBJ_DOCKING_RING | OBJ_JUMP_GATE | OBJ_TRADELANE_RING | OBJ_STATION | OBJ_AIRLOCK_GATE | OBJ_JUMP_HOLE | OBJ_CAPITAL | OBJ_MINING)) != 0)
        return EVAL_SKIP;

    m_SysMgr->m_Targeting.RetargetOwner(target, SUBOBJ_ID_NONE);     // FUN_062ee940
    return EVAL_BLOCKED;
}

// ----------------------------------------------------------------------------
// Slot 8, LAB_062caa40.
// ----------------------------------------------------------------------------
void CTrailBehavior::PostUpdate()
{
    if (m_MatchThrottle23c != 0)
        m_MatchThrottle.SyncCruise(m_DeltaTime);                        // idea slot 2
}

// ----------------------------------------------------------------------------
// Slot 7, LAB_062caa60.
// ----------------------------------------------------------------------------
int CTrailBehavior::OnUpdate()
{
    if (m_OwnerContext == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return BEHAVIOR_UPDATE_ABORTED;
    }

    SystemManager* const sys = m_SysMgr;
    if (sys->m_Timers.IsTimer0Active())                              // FUN_062e8810
    {
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        return BEHAVIOR_UPDATE_FINISHED;
    }

    // Set when the leader comes from the TargetManager rather than the directive.
    bool trailTarget = false;
    IObjRW* leader = nullptr;
    if (m_HasDirectiveTarget1e0 != 0 && WatchedObject(m_DirectiveTarget) != nullptr)
    {
        leader = WatchedObject(m_DirectiveTarget);
    }
    else
    {
        if (sys->m_Targeting.GetTarget() == nullptr)
        {
            m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
            return BEHAVIOR_UPDATE_FINISHED;
        }
        leader = sys->m_Targeting.GetTarget();
        // An AI owner gives up on a target slower than 20 (FUN_062e61a0; unordered stays).
        if (!OwnShipIsPlayer(sys) && leader != nullptr &&
            GetIfaceVectorMagnitude(sys->m_Targeting.GetTarget()) < 20.0f)
        {
            m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
            return BEHAVIOR_UPDATE_ABORTED;
        }
        trailTarget = true;
    }
    if (leader == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        return BEHAVIOR_UPDATE_FINISHED;
    }

    // Every idea watches the leader's id; a new leader re-engages (virtual slot 3).
    m_MatchThrottle.PublishTargetID(leader->GetID());                // FUN_062d4e50
    m_Face.PublishTargetID(leader->GetID());
    m_Move.PublishTargetID(leader->GetID());
    if (leader->GetID() != m_LeaderID1dc)
        OnEngage();
    m_LeaderID1dc = leader->GetID();

    if (trailTarget && !OwnShipIsPlayer(sys))
    {
        AITarget* const nav = NavOf(sys);
        nav->RefreshPos();

        // Unit vector from the own centre to the leader's centre.
        Vector leaderCenter;
        GetIfacePositionOrZero(&leaderCenter, leader);
        Vector toLeader;
        toLeader.x = leaderCenter.x - nav->m_CachedPos.x;
        toLeader.y = leaderCenter.y - nav->m_CachedPos.y;
        toLeader.z = leaderCenter.z - nav->m_CachedPos.z;
        Vector toLeaderDir;
        VecNormalize3(&toLeader, &toLeaderDir);                     // FUN_062e1680

        // The own forward (column 2 negated) and the facing cosine.
        Transform const& ownXf = sys->m_SelfTarget.m_Iface->GetTransform();
        Vector ownFwd;
        ownFwd.x = -ownXf.rotation.e[0][2];
        ownFwd.y = -ownXf.rotation.e[1][2];
        ownFwd.z = -ownXf.rotation.e[2][2];
        float const facingCos = static_cast<float>(ClampedDot3(toLeaderDir, ownFwd));   // FUN_062e1630

        // The "face the axis" pause.
        if (m_AxisArmed214 != 0 && m_Lagging1ec == 0 &&
            static_cast<double>(m_AxisPause200) + m_AxisTime204 > m_AxisTimer1f8)
        {
            if (m_AxisTimer1f8 > m_AxisTime204)
            {
                m_AxisTimer1f8 = static_cast<float>(static_cast<double>(m_AxisTimer1f8) + m_DeltaTime);
                m_AxisArmed214 = 0;
                Vector axis;
                axis.x = 0.0f;
                axis.y = 0.0f;
                axis.z = m_AxisZ208;
                m_Face.SetAxis(axis);                                 // FUN_062d75e0
                m_Face.Update(m_DeltaTime);
                m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
                return BEHAVIOR_UPDATE_RUNNING;
            }
            m_AxisTimer1f8 = static_cast<float>(static_cast<double>(m_DeltaTime) + m_AxisTimer1f8);
        }
        else
        {
            m_AxisTimer1f8 = 0.0f;
        }

        // Lagging behind (facing away): turn to the axis for m_LagTime1fc.
        if (m_Lagging1ec != 0 && facingCos < m_FacingCos1f0 && m_LagTimer1f4 < m_LagTime1fc)
        {
            m_LagTimer1f4 = static_cast<float>(static_cast<double>(m_DeltaTime) + m_LagTimer1f4);
            Vector axis;
            axis.x = 0.0f;
            axis.y = 0.0f;
            axis.z = m_AxisZ208;
            m_Face.SetAxis(axis);
            if (m_Afterburner20c != 0)
                m_Afterburner.Update(m_DeltaTime);
            m_Face.Update(m_DeltaTime);
            m_Move.SetMode(MOVE_MODE_ENGINE);                                        // FUN_062d5980
            m_Move.SetScale40(1.0f);                                  // ICF fold 062a33e0
            m_Move.SetDirectionFrom(&sys->m_SelfTarget.m_Iface->GetTransform().rotation);   // FUN_062d58f0
            m_Move.SetAngle38(3.14159274f);                           // ICF fold 063275f0
            m_Move.Update(m_DeltaTime);
            m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
            return BEHAVIOR_UPDATE_BUSY;
        }

        m_Afterburner.Commit();
        m_LagTimer1f4 = 0.0f;
        if (facingCos > m_FacingCos1f0)
        {
            m_Lagging1ec = 1;
            m_AxisArmed214 = 1;
        }
        else
        {
            m_Lagging1ec = 0;
        }

        // Once the leader has stayed in sight m_SightTime21c seconds, tell the content callback
        // (IBehaviorManager+0x110, ContentCallback slot 3).
        if (m_Lagging1ec != 0)
        {
            bool const wasBelow = m_SightTimer218 < m_SightTime21c;
            m_SightTimer218 = static_cast<float>(static_cast<double>(m_DeltaTime) + m_SightTimer218);
            if (m_SightTimer218 > m_SightTime21c && wasBelow)
            {
                pub::AI::CContentCallback* const callback = sys->m_Owner->m_ContentCbPtr;
                if (callback != nullptr)
                    callback->ShipInSightsEvent(leader->GetID());
            }
        }
        else
        {
            m_SightTimer218 = 0.0f;
        }
    }

    // The trail point, m_TrailOffset1e4 behind the leader along its own axis.
    if (!OwnShipIsPlayer(sys))
        m_TrailDistance1e8 = TrailParamsOf(sys).trailDistance;        // Sys+0x16c4
    m_TrailOffset1e4 = static_cast<float>(
        static_cast<double>(Behavior_GetIfaceMaxScalarAttribute(leader)) + m_TrailDistance1e8);   // FUN_062e6010
    m_TrailExtent220 = static_cast<float>(
        static_cast<double>(Behavior_GetIfaceMaxScalarAttribute(leader)) + m_TrailOffset1e4);

    bool ownCruise = false;                                        // never read again
    m_OwnerContext->IsCruiseActive(ownCruise);

    Matrix const leaderRotation = leader->GetTransform().rotation; // FUN_062e61f0, the 3x3 only
    Vector leaderCenter;
    GetIfacePositionOrZero(&leaderCenter, leader);

    Vector local;
    local.x = 0.0f;
    local.y = 0.0f;
    local.z = m_TrailOffset1e4;
    if (g_TrailMathEngine == nullptr)
        g_TrailMathEngine = Acquire3DMathEngine();
    Vector offset;
    g_TrailMathEngine->TransformMatrix(offset, leaderRotation, local);
    Vector trailPoint;
    trailPoint.x = offset.x + leaderCenter.x;
    trailPoint.y = offset.y + leaderCenter.y;
    trailPoint.z = offset.z + leaderCenter.z;

    // The MatchThrottle2Idea drives when the leader flies the same way and the own ship lies
    // outside its forward cone (FUN_062e5190 with cos 0).
    m_MatchThrottle23c = IsAlignedAndOutsideHeadingCone(NavOf(sys), leader, 0.0f) ? 1 : 0;
    CBaseIdea* driver;
    if (m_MatchThrottle23c != 0)
    {
        m_MatchThrottle.SetWatchAndPosition(leader, trailPoint);      // FUN_062d65f0
        driver = &m_MatchThrottle;
    }
    else
    {
        m_Move.SetMode(MOVE_MODE_ENGINE);
        m_Move.SetScale40(1.0f);
        m_Move.SetWatchObject(leader);                                // FUN_062d5760
        m_Move.SetAngle38(3.14159274f);
        m_Move.SetRange3c(m_TrailDistance1e8);                          // ICF fold 062a66b0
        driver = &m_Move;
    }
    driver->Update(m_DeltaTime);

    // FUN_062e4bb0 for effect, unless a player owner has the camera-level status cleared.
    if (!OwnShipIsPlayer(sys) || m_BehaviorMgr->GetCameraLevelStatus())
        (void)GetInterceptClearanceOfIface(NavOf(sys), leader);

    // Face the leader, upright when the timer table asks for it.
    m_Face.SetWatchObject(leader);                                    // FUN_062d7510
    if (sys->m_Timers.IsTimer5Active())                              // FUN_062e8840
    {
        Vector up;
        up.x = 0.0f;
        up.y = 0.0f;
        up.z = 1.0f;
        m_Face.SetUpVector(up);                                       // FUN_062d7640
    }
    m_Face.Update(m_DeltaTime);
    m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
    return BEHAVIOR_UPDATE_RUNNING;
}

// ----------------------------------------------------------------------------
// Slot 10, LAB_062cb110.
// ----------------------------------------------------------------------------
bool CTrailBehavior::OnApplyDirective(void* directiveOp)
{
    if (directiveOp != nullptr)
    {
        pub::AI::CDirectiveTrailOp const* const op = static_cast<pub::AI::CDirectiveTrailOp const*>(directiveOp);
        m_TrailDistance1e8 = op->m_TrailDistance;
        void* const target = m_SysMgr->m_Timers.FindVerifiedObject(&op->m_TargetID);   // FUN_062e74a0
        if (target != nullptr)
        {
            m_DirectiveTarget.Set(reinterpret_cast<CWatchable const*>(static_cast<char*>(target) + 8));
            m_HasDirectiveTarget1e0 = 1;
            m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
            return true;
        }
    }
    m_StateFlags = (unsigned char)(m_StateFlags & ~BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    return false;
}

// ----------------------------------------------------------------------------
// Slot 12, FUN_062cb170.
// ----------------------------------------------------------------------------
void CTrailBehavior::SetDirection(Vector const& dir)
{
    m_DirectionSet22c = 1;
    m_DirectionX230 = -dir.y;
    m_DirectionZ238 = 0.0f;
    m_DirectionY234 = -dir.x;

    // FUN_062d4b20. Only a strictly positive factor rescales, by 1/factor kept on the x87
    // stack.
    float const factor = m_BehaviorMgr->GetTurnSensitivityFactor();
    if (factor > 0.0f)
    {
        double const rescale = 1.0 / (double)factor;
        m_DirectionX230 = (float)(rescale * m_DirectionX230);
        m_DirectionY234 = (float)(rescale * m_DirectionY234);
    }
    m_DirectionX230 = ClampUnit(m_DirectionX230);
    m_DirectionY234 = ClampUnit(m_DirectionY234);

    // A positive z also sets the trail distance.
    if (dir.z > 0.0f)
        m_TrailDistance1e8 = dir.z;
}

// ----------------------------------------------------------------------------
// Slot 14, LAB_062cb2a0: forwards to MatchThrottle2Idea::SetMatchCruise (FUN_062d6700).
// ----------------------------------------------------------------------------
void CTrailBehavior::SetCruise(bool on)
{
    m_MatchThrottle.SetMatchCruise(on);
}
