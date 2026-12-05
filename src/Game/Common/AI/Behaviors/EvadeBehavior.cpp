// The Evade behavior: each tick picks a dodge, a break-away or a missile dodge from the
// personality's evade settings and runs it with the matching idea.
//
// The class is declared in EvadeBehavior.h. It owns a Dodge, m_BreakAway, m_DodgeMissile,
// Face and Afterburner idea; m_EvadeMode records which one is active.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class EvadeBehavior.

#include "EvadeBehavior.h"

#include "Common/AISteer.h"        // IsPointOutsideHeadingCone, IsWithinInterceptRangeOfIface,
                                   // GetIfaceVectorMagnitude
#include "Common/Csys.h"           // Transform
#include "Common/IObjInspectImpl.h"          // IObjInspect, IObjRW, ObjInspectOf, ObjRwFromWatchable
#include "AI/AITargetList.h"   // SystemManagerTimerTable::FindClosestHostileTarget
#include "Common/SystemManager.h"  // SystemManager -- what m_SysMgr points at

#include <cmath>
#include <cstdint>
#include <cstdlib>

#include "Math/X87Trig.h" // X87CosF (OnEngage's FCOS)
#include "AI/AISteerInternal.h"  // the free AI geometry functions

// EvadeBehavior; see EvadeBehavior.h. FUN_062e74a0 is
// SystemManagerTimerTable::FindVerifiedObject.

// Helpers local to this file.
namespace
{
    // .rdata:063997d0, 1/32768, the rand() scale every pick below uses.
    float const RAND_SCALE = 3.0517578125e-05f;

    // Watched and not the 8 sentinel.
    bool IsWatching(BaseWatcher const& watcher)
    {
        return WatchedObject(watcher) != nullptr;
    }

    // FUN_062e53e0 on the watched object's position against the owner's heading cone.
    bool WatchedOutsideCone(BaseWatcher const& watcher, IObjRW* owner, float cos)
    {
        IObjRW* const watched = WatchedObject(watcher);
        return IsPointOutsideHeadingCone(watched->GetPosition(),
                                         owner,
                                         cos);
    }
} // namespace

// ----------------------------------------------------------------------------
// FUN_062c7790.
// ----------------------------------------------------------------------------
CEvadeBehavior::CEvadeBehavior(int inTypeID)
    : CBehavior(inTypeID)
    , m_EvadeMode(0)
    , m_Dodge()                    // FUN_062d77d0
    , m_BreakAway()                // FUN_062d8970
    , m_DodgeMissile()             // FUN_062d94b0
    , m_Face()                     // FUN_062d6750
    , m_Afterburner()              // FUN_062da500
    , m_EvadedWatcher()
    , m_DodgeTime(0.0f)         // not written by the ctor; SetContext sets it
    , m_BreakTime(3.0f)
    , m_Elapsed(0.0f)           // not written by the ctor; SetContext sets it
    , m_BreakDamageTriggered(0)
    , m_DodgeMore(0)
    , m_SkipDodge(0)
    , m_SkipBreak(0)
    , m_DodgeConeCos(0.0f)
    , m_EvadeConeCos(0.707f)         // 0x3f34fdf4 (0.707f, not cos 45)
{
}

// FUN_062c7900 (FUN_062c78e0 is the scalar-deleting thunk): the five set_pointer(0)
// calls are the members' own BaseWatcher destructors (m_EvadedWatcher, Face, m_DodgeMissile,
// m_BreakAway.Picker, Dodge.Picker -- reverse member order), then FUN_062d2080 (~Behavior).
CEvadeBehavior::~CEvadeBehavior()
{
}

// ----------------------------------------------------------------------------
// Slot 1, LAB_062c79d0.
// ----------------------------------------------------------------------------
bool CEvadeBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    bool const ok = BindContext(owner, manager, sys);              // FUN_062d2090
    if (!ok)
        return ok;

    // Every Idea gets (owner, m_SysMgr, Manager); results unread.
    m_Dodge.SetContext(m_OwnerContext, m_SysMgr, manager);
    m_Dodge.m_ConeAngle = 1.5707964f;                                   // .text:062a66b0
    m_Dodge.m_DodgeDistance = 50.0f;                                    // .text:062a33d0
    m_Dodge.m_IntervalTime = 6.0f;                                      // .text:063275d0
    m_BreakAway.SetContext(m_OwnerContext, m_SysMgr, manager);
    m_DodgeMissile.SetContext(m_OwnerContext, m_SysMgr, manager);
    m_Face.SetContext(m_OwnerContext, m_SysMgr, manager);
    m_Afterburner.SetContext(m_OwnerContext, m_SysMgr, manager);

    m_DodgeTime = 10.0f;
    m_Elapsed = 0.0f;
    return ok;
}

// ----------------------------------------------------------------------------
// FUN_062c8690. The weight sum is rounded to a float local; r = rand() * Sum / 32768 stays
// on the x87 stack. Each test is strict less-than (unordered falls through to 3).
// ----------------------------------------------------------------------------
int CEvadeBehavior::PickDodgeStyle()
{
    pub::AI::Personality::EvadeDodgeUseStruct const& p = m_SysMgr->m_PersonalityData.m_EvadeDodgeParams;
    float const sum = (float)((((double)p.evadeDodgeStyleWeightWaggle +
                                            p.evadeDodgeStyleWeightWaggleRandom) +
                                           p.evadeDodgeStyleWeightSlide) +
                                          p.evadeDodgeStyleWeightCorkscrew);
    double const r = (double)std::rand() * sum * RAND_SCALE;

    double bound = p.evadeDodgeStyleWeightWaggle;
    if (r < bound)
        return DODGE_STYLE_WAGGLE;
    bound = bound + p.evadeDodgeStyleWeightWaggleRandom;
    if (r < bound)
        return DODGE_STYLE_WAGGLE_RANDOM;
    bound = bound + p.evadeDodgeStyleWeightSlide;
    if (r < bound)
        return DODGE_STYLE_SLIDE;
    return DODGE_STYLE_CORKSCREW;
}

// ----------------------------------------------------------------------------
// Slot 3, LAB_062c8260.
// ----------------------------------------------------------------------------
void CEvadeBehavior::OnEngage()
{
    CBehavior::OnEngage();                                              // FUN_062d20d0
    m_EvadeMode = 0;
    SetAvoidanceAllowed(1, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);                                            // FUN_062d21d0
    m_Elapsed = 0.0f;

    m_Dodge.m_Picker.SetWatchObject(WatchedObject(m_EvadedWatcher));         // FUN_062d88e0
    m_BreakAway.m_Picker.SetWatchObject(WatchedObject(m_EvadedWatcher));     // FUN_062d88e0

    if (m_SysMgr->m_SelfTarget.m_Iface->IsPlayer())
    {
        // The owner's get_throttle result is unread; its out-param (preset 1.0f) is used.
        float throttle = 1.0f;
        m_OwnerContext->GetThrottle(throttle);
        m_Dodge.m_Throttle = throttle;
        m_BreakAway.m_Throttle = throttle;
    }

    pub::AI::Personality const& pers = m_SysMgr->m_PersonalityData;
    pub::AI::Personality::EvadeDodgeUseStruct const& d = pers.m_EvadeDodgeParams;
    pub::AI::Personality::EvadeBreakUseStruct const& b = pers.m_EvadeBreakParams;

    // One-store setters on Dodge, each a raw dword copy (setter, offset, Personality source).
    m_Dodge.m_ConeAngle = d.evadeDodgeConeAngle;                        // .text:062a66b0 +0x3c <- Sys+0x1598
    m_Dodge.m_ConeAngleVariancePercent = d.evadeDodgeConeAngleVariancePercent;       // .text:062a33e0 +0x40 <- 0x159c
    m_Dodge.m_WaggleAxisConeAngle = d.evadeDodgeWaggleAxisConeAngle;    // FUN_062d88b0  +0x44 <- 0x15a0
    m_Dodge.m_RollAngle = d.evadeDodgeRollAngle;                        // .text:062a33c0 +0x48 <- 0x15a4
    m_Dodge.m_IntervalTime = d.evadeDodgeIntervalTime;                  // .text:063275d0 +0x34 <- 0x15a8
    m_Dodge.m_IntervalTimeVariancePercent = d.evadeDodgeIntervalTimeVariancePercent; // .text:063275f0 +0x38 <- 0x15ac
    m_Dodge.m_DodgeDistance = d.evadeDodgeDistance;                     // .text:062a33d0 +0x4c <- 0x15b0

    m_DodgeTime = d.evadeDodgeTime;                                // <- 0x15b4
    m_BreakTime = b.evadeBreakTime;                                // <- 0x15dc

    m_Dodge.m_TurnThrottle = d.evadeDodgeTurnThrottle;                  // FUN_062d8910 +0x90 <- 0x15bc
    m_Dodge.m_SlideThrottle = d.evadeDodgeSlideThrottle;                // FUN_062d8930 +0xc8 <- 0x15b8
    m_Dodge.m_VectorCc.x = d.evadeDodgeCorkscrewTurnThrottle;           // FUN_062d8940 +0xcc <- 0x15c0
    m_Dodge.m_VectorCc.z = d.evadeDodgeCorkscrewRollThrottle;           // FUN_062d8950 +0xd4 <- 0x15c4
    m_Dodge.m_RollFlipDirection = d.evadeDodgeCorkscrewRollFlipDirection; // FUN_062d8960 +0xd8 <- byte 0x15c8
    m_Dodge.m_Picker.SetWeights(d.evadeDodgeDirectionWeightLeft, d.evadeDodgeDirectionWeightRight,
                            d.evadeDodgeDirectionWeightUp, d.evadeDodgeDirectionWeightDown);  // FUN_062d76b0 on +0x44

    int const style = PickDodgeStyle();                             // FUN_062c8690
    m_Dodge.m_DodgeStyle = style;                                       // .text:062d8920 +0xb4
    if (style == DODGE_STYLE_SLIDE)
    {
        // Double .rdata:0639f8e0 through FCOS, negated, rounded to float.
        m_DodgeConeCos = -X87CosF(1.0471975803375244);
    }

    // The break-away fate: same weighted pick, strict less-than: r < Reverse -> 2,
    // r < Outrun + Reverse -> 0, otherwise 1.
    int fate;
    {
        float const sum = (float)(((double)b.evadeBreakStyleWeightOutrun +
                                              b.evadeBreakStyleWeightSideways) +
                                             b.evadeBreakStyleWeightReverse);
        double const r = (double)std::rand() * sum * RAND_SCALE;
        if (r < b.evadeBreakStyleWeightReverse)
            fate = BREAK_STYLE_REVERSE;
        else if (r < (double)b.evadeBreakStyleWeightOutrun + b.evadeBreakStyleWeightReverse)
            fate = BREAK_STYLE_OUTRUN;
        else
            fate = BREAK_STYLE_SIDEWAYS;
    }
    m_BreakAway.m_BreakStyle = fate;                                    // .text:063275d0 +0x34
    m_BreakAway.m_AttemptReverseTime = b.evadeBreakAttemptReverseTime;  // .text:062a33d0 +0x4c <- 0x1610
    m_BreakAway.m_ReverseDistance = b.evadeBreakReverseDistance;        // FUN_062d93b0  +0x54 <- 0x1614
    m_BreakAway.m_TurnThrottle = b.evadeBreakTurnThrottle;              // FUN_062d9490  +0x94 <- 0x1600
    m_BreakAway.m_RollThrottle = b.evadeBreakRollThrottle;              // FUN_062d94a0  +0x98 <- 0x15fc
    m_BreakAway.m_IntervalTime = b.evadeBreakIntervalTime;              // FUN_062d9480  +0x88 <- 0x15e0
    m_BreakAway.m_Picker.SetWeights(b.evadeBreakDirectionWeightLeft, b.evadeBreakDirectionWeightRight,
                                b.evadeBreakDirectionWeightUp, b.evadeBreakDirectionWeightDown);  // on +0x124

    // Delay * variance rounded to a float local; Delay - rand() * local / 32768 -> FUN_062d93c0.
    {
        float const spread = (float)((double)b.evadeBreakAfterburnerDelay *
                                                b.evadeBreakAfterburnerDelayVariancePercent);
        double const r = (double)std::rand() * spread * RAND_SCALE;
        m_BreakAway.m_AfterburnerDelay = (float)((double)b.evadeBreakAfterburnerDelay - r);
    }

    if (!m_SysMgr->m_SelfTarget.m_Iface->IsPlayer())
        return;

    // Negated rotation column 2 -> FUN_062d88c0.
    Transform const& xf = m_SysMgr->m_SelfTarget.m_Iface->GetTransform();
    Vector forward;
    forward.x = -xf.rotation.e[0][2];
    forward.y = -xf.rotation.e[1][2];
    forward.z = -xf.rotation.e[2][2];
    m_Dodge.SetPreferredForward(forward);
}

// ----------------------------------------------------------------------------
// Slot 4, FUN_062c85e0.
// ----------------------------------------------------------------------------
void CEvadeBehavior::OnDisengage()
{
    m_DodgeMore = 0;
    m_Dodge.Commit();
    m_BreakAway.Commit();
    m_DodgeMissile.Commit();
    m_Afterburner.Commit();
    CBehavior::OnDisengage();                                              // FUN_062d20f0
}

// ----------------------------------------------------------------------------
// Slot 5, LAB_062c7ab0.
// ----------------------------------------------------------------------------
int CEvadeBehavior::OnEvaluateReadiness(float unused)
{
    (void)unused;
    SystemManager* const sys = m_SysMgr;
    BehaviorReadiness result = BEHAVIOR_READINESS_NOT_READY;

    // m_JobParams.bForceAttackFormation is Sys+0x1958.
    if (sys->m_PersonalityData.m_JobParams.forceAttackFormation != 0 && m_SysMgr->m_Timers.IsTimer0Active())
    {
        m_BreakDamageTriggered = 1;
        m_Elapsed = m_DodgeTime;
        result = BEHAVIOR_READINESS_SELECT;
    }

    if (sys->m_Timers.HasMissileReactionTarget())   // FUN_062e8870
    {
        m_Readiness = m_Disabled ? BEHAVIOR_READINESS_DISABLED : BEHAVIOR_READINESS_SELECT;
        return m_Readiness;
    }
    if (sys->m_FormationLeaders.FollowerDirectiveGateA())       // FUN_062ecb20
    {
        m_Readiness = m_Disabled ? BEHAVIOR_READINESS_DISABLED : BEHAVIOR_READINESS_NOT_READY;
        return m_Readiness;
    }

    IObjInspect* const closest = sys->m_Timers.FindClosestHostileTarget(sys->m_PersonalityData.m_EvadeDodgeParams.evadeActivateRange);
    m_EvadedWatcher.Set(static_cast<IObjRW*>(closest));

    if (IsWatching(m_EvadedWatcher))
    {
        IObjRW* victim = nullptr;
        WatchedObject(m_EvadedWatcher)->GetTarget(victim);
        if (victim != nullptr)
        {
            // FUN_062e61a0, strictly greater.
            if (GetIfaceVectorMagnitude(WatchedObject(m_EvadedWatcher)) > 1.0f &&
                WatchedOutsideCone(m_EvadedWatcher, m_OwnerContext, m_EvadeConeCos))
            {
                // Is the watched object's target this very ship?
                unsigned int const selfID = sys->m_SelfTarget.m_Iface->GetID();
                if (victim->GetID() == selfID)
                {
                    m_Readiness = m_Disabled ? BEHAVIOR_READINESS_DISABLED : BEHAVIOR_READINESS_WEIGHTED;
                    return m_Readiness;
                }
            }

            // ... or one of this ship's formation followers.
            IObjRW* followers[0x10];
            int const count = m_OwnerContext->GetFormationFollowers(followers, 0x10);
            for (int index = 0; index < count; ++index)
            {
                IObjRW* const follower = followers[index];
                if (follower == nullptr)
                    continue;
                // The cone test is against the follower's heading.
                if (!IsPointOutsideHeadingCone(WatchedObject(m_EvadedWatcher)->GetPosition(), follower, m_EvadeConeCos))
                    continue;
                if (victim->GetID() == follower->GetID())
                {
                    m_Readiness = m_Disabled ? BEHAVIOR_READINESS_DISABLED : BEHAVIOR_READINESS_WEIGHTED;
                    return m_Readiness;
                }
            }
        }
    }

    m_Readiness = m_Disabled ? BEHAVIOR_READINESS_DISABLED : result;
    return m_Readiness;
}

// ----------------------------------------------------------------------------
// Slot 8, FUN_062c7d00.
// ----------------------------------------------------------------------------
void CEvadeBehavior::PostUpdate()
{
    SystemManager* const sys = m_SysMgr;
    m_BreakDamageTriggered = 0;
    if (sys->m_PersonalityData.m_JobParams.forceAttackFormation != 0)
        m_BreakDamageTriggered = m_SysMgr->m_Timers.IsTimer0Active() ? 1 : 0;    // FUN_062e8810
    if (m_BreakDamageTriggered != 0)
        m_Elapsed = m_DodgeTime;
    if (m_DodgeMore == 0)
        m_DodgeMore = m_SysMgr->m_Timers.IsTimer1Active() ? 1 : 0;    // FUN_062e8820
}

// ----------------------------------------------------------------------------
// Slot 7, LAB_062c7d60. m_EvadeMode 1..4 dispatch through a jump table; anything else returns 2.
// ----------------------------------------------------------------------------
int CEvadeBehavior::OnUpdate()
{
    SystemManager* const sys = m_SysMgr;
    pub::AI::Personality const& pers = sys->m_PersonalityData;

    // A non-player ship evades only something it is watching, and only while that object
    // lies outside its own heading cone.
    if (!m_SysMgr->m_SelfTarget.m_Iface->IsPlayer())
    {
        if (!IsWatching(m_EvadedWatcher) || !WatchedOutsideCone(m_EvadedWatcher, m_OwnerContext, m_EvadeConeCos))
        {
            m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
            return BEHAVIOR_UPDATE_FINISHED;
        }
    }

    int const oldMode = m_EvadeMode;
    if (sys->m_Timers.HasMissileReactionTarget())
    {
        m_EvadeMode = EVADE_MODE_MISSILE;
    }
    else if (m_SysMgr->m_Timers.IsTimer2Active())                 // FUN_062e8860
    {
        m_EvadeMode = EVADE_MODE_BREAK_REVERSE;
    }
    // Strictly less (unordered fails).
    else if (m_SkipDodge == 0 && m_Elapsed < m_DodgeTime)
    {
        m_EvadeMode = EVADE_MODE_DODGE;
    }
    else
    {
        if (m_SkipBreak != 0)
        {
            m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
            return BEHAVIOR_UPDATE_FINISHED;
        }
        // Strictly greater, the sum unrounded.
        if (!((double)m_BreakTime + m_DodgeTime > m_Elapsed))
        {
            m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
            return BEHAVIOR_UPDATE_FINISHED;
        }
        m_EvadeMode = EVADE_MODE_BREAK;
    }

    if (oldMode != m_EvadeMode)
    {
        if (m_EvadeMode == EVADE_MODE_DODGE)
        {
            if (pers.m_FormationParams.breakApartFormationOnEvadeDodge != 0)   // Sys+0x17fd
                m_SysMgr->m_FormationLeaders.NotifyFormationLeader1(pers.m_FormationParams.breakFormationOnEvadeDodgeTime);
            if (pers.m_FormationParams.regroupFormationOnEvadeDodge != 0)      // Sys+0x1804
                m_SysMgr->m_FormationLeaders.NotifyFormationLeader2();
        }
        if (m_EvadeMode == EVADE_MODE_BREAK)
        {
            if (pers.m_FormationParams.breakApartFormationOnEvadeBreak != 0)   // Sys+0x1805
                m_SysMgr->m_FormationLeaders.NotifyFormationLeader1(pers.m_FormationParams.breakFormationOnEvadeBreakTime);
            if (pers.m_FormationParams.regroupFormationOnEvadeBreak != 0)      // Sys+0x180c
                m_SysMgr->m_FormationLeaders.NotifyFormationLeader2();
        }
        OnDisengage();                                                    // virtual, slot 4
    }

    m_Elapsed = m_Elapsed + m_DeltaTime;

    switch (m_EvadeMode)
    {
    case EVADE_MODE_DODGE:
    {
        if (IsWatching(m_EvadedWatcher) && !WatchedOutsideCone(m_EvadedWatcher, m_OwnerContext, m_DodgeConeCos))
        {
            // The threat is back inside the narrower cone: stop steering (FUN_062e8c20,
            // FUN_062e8ce0, FUN_062e89a0 on the ThrustManager).
            Vector zero1;
            zero1.x = 0.0f;
            zero1.y = 0.0f;
            zero1.z = 0.0f;
            sys->m_Thrust.SetAxisThrottle(zero1);
            Vector zero2;
            zero2.x = 0.0f;
            zero2.y = 0.0f;
            zero2.z = 0.0f;
            sys->m_Thrust.SetNudgeDirection(zero2);
            sys->m_Thrust.SetThrottle(1.0f, THROTTLE_MODE_ENGINE);
            m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
            return BEHAVIOR_UPDATE_BUSY;
        }

        if (m_DodgeMore != 0)
        {
            pub::AI::Personality::EvadeDodgeUseStruct const& d = pers.m_EvadeDodgeParams;
            // Angle * 3.0f (DAT_0639dfd4) clamped to pi/2 (DAT_0639f5d4); the compare uses the
            // unrounded product.
            double const angle = (double)d.evadeDodgeConeAngle * 3.0f;
            m_Dodge.m_ConeAngle = (angle > 1.5707964f) ? 1.5707964f : (float)angle;   // .text:062a66b0
            // Same clamp -> FUN_062d88b0 (+0x44).
            double const turn = (double)d.evadeDodgeWaggleAxisConeAngle * 3.0f;
            m_Dodge.m_WaggleAxisConeAngle = (turn > 1.5707964f) ? 1.5707964f : (float)turn;
            // Greater than 1 halves it, otherwise (unordered included) doubles it.
            double interval = d.evadeDodgeIntervalTime;
            if (interval > 1.0)
                interval = interval * 0.5f;
            else
                interval = interval + interval;
            m_Dodge.m_IntervalTime = (float)interval;      // .text:063275d0
            m_Dodge.m_TurnThrottle = 1.0f;                              // FUN_062d8910
            m_Dodge.m_SlideThrottle = 1.0f;                             // FUN_062d8930
        }

        m_Dodge.Update(m_DeltaTime);

        // FUN_062e4500.
        if (IsWithinInterceptRangeOfIface(&sys->m_SelfTarget,WatchedObject(m_EvadedWatcher), 50.0f))
            m_Afterburner.Update(m_DeltaTime);
        else
            m_Afterburner.Commit();
        m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
        return BEHAVIOR_UPDATE_BUSY;
    }

    case EVADE_MODE_BREAK:
    {
        int const r = m_BreakAway.Update(m_DeltaTime);
        if (r != IDEA_RESULT_RUNNING)
        {
            m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
            return BEHAVIOR_UPDATE_FINISHED;
        }
        m_UpdateResult = r;
        return r;
    }

    case EVADE_MODE_BREAK_REVERSE:
    {
        if (IsWatching(m_EvadedWatcher) && !WatchedOutsideCone(m_EvadedWatcher, m_OwnerContext, 0.7f))  // 0x3f333333
        {
            m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
            return BEHAVIOR_UPDATE_FINISHED;
        }
        m_BreakAway.m_BreakStyle = BREAK_STYLE_REVERSE;                                   // .text:063275d0
        int const r = m_BreakAway.Update(m_DeltaTime);
        if (r != IDEA_RESULT_RUNNING)
        {
            m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
            return BEHAVIOR_UPDATE_FINISHED;
        }
        m_UpdateResult = r;
        return r;
    }

    case EVADE_MODE_MISSILE:
    {
        // The missile the timer table tracks (Timers+0xe8, Sys+0x11c); the dodge mode comes from
        // the Personality::MissileReaction range it falls inside.
        void* const missileRaw = *reinterpret_cast<void* const*>(sys->m_Timers.m_BestCandidateWatcherBytes);
        DodgeMissileMode mode;
        if (sys->m_Timers.MissileWithinReaction00())        // FUN_062e8910
            mode = DODGE_MISSILE_BREAK;
        else if (sys->m_Timers.MissileWithinReaction04())   // FUN_062e8940
            mode = DODGE_MISSILE_SLIDE;
        else if (sys->m_Timers.MissileWithinReaction08())   // FUN_062e8970
            mode = DODGE_MISSILE_AFTERBURN;
        else
        {
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return BEHAVIOR_UPDATE_RUNNING;
        }
        m_DodgeMissile.SetWatchObject(ObjRwFromWatchable(missileRaw));    // FUN_062d9ae0
        m_DodgeMissile.m_Mode = mode;                                 // .text:0631d950
        m_DodgeMissile.Update(m_DeltaTime);
        m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
        return BEHAVIOR_UPDATE_RUNNING;
    }

    default:
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        return BEHAVIOR_UPDATE_FINISHED;
    }
}

// ----------------------------------------------------------------------------
// Slot 10, LAB_062c8630.
// ----------------------------------------------------------------------------
bool CEvadeBehavior::OnApplyDirective(pub::AI::CBaseOp const* directiveOp)
{
    SystemManager* const sys = m_SysMgr;
    IObjRW* target;
    if (directiveOp != nullptr)
    {
        target = sys->m_Timers.FindVerifiedObject(
            &static_cast<pub::AI::CDirectiveEvadeOp const*>(directiveOp)->m_ThreatID);
    }
    else
    {
        target = static_cast<IObjRW*>(
            sys->m_Timers.FindClosestHostileTarget(sys->m_PersonalityData.m_EvadeDodgeParams.evadeActivateRange));
    }
    m_EvadedWatcher.Set(target);
    m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    return true;
}

// ----------------------------------------------------------------------------
// Slot 21, LAB_062c7870.
// ----------------------------------------------------------------------------
void CEvadeBehavior::OnObjectLeftSystem(unsigned int leftID)
{
    if (!IsWatching(m_EvadedWatcher))
        return;
    if (WatchedObject(m_EvadedWatcher)->GetID() != leftID)
        return;
    m_EvadedWatcher.Set(nullptr);
}

// ----------------------------------------------------------------------------
// Slot 24, LAB_062c78c0: `Watched ? Watched - 8 : 0`.
// ----------------------------------------------------------------------------
IObjRW const* CEvadeBehavior::GetTarget()
{
    return WatchedObject(m_EvadedWatcher);
}
