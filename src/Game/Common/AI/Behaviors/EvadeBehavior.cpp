// The Evade behavior: each tick picks a dodge, a break-away or a missile dodge from the
// personality's evade settings and runs it with the matching idea.
//
// The class is declared in EvadeBehavior.h. It owns m_Dodge, m_BreakAway, m_DodgeMissile,
// m_Face and m_Afterburner; m_EvadeMode records which maneuver is active.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class EvadeBehavior.

#include "EvadeBehavior.h"

#include "Common/AISteer.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "AI/AITargetList.h"
#include "Common/SystemManager.h"

#include <cmath>
#include <cstdint>
#include <cstdlib>

#include "Math/X87Trig.h"
#include "AI/AISteerInternal.h"

// Helpers local to this file.
namespace
{
    // 1/32768, the rand() scale every pick below uses.
    float const RAND_SCALE = 3.0517578125e-05f;

    // Whether the watcher holds a live object.
    bool IsWatching(BaseWatcher const& watcher)
    {
        return WatchedObject(watcher) != nullptr;
    }

    // Whether the watched object's position lies outside the owner's heading cone.
    bool WatchedOutsideCone(BaseWatcher const& watcher, IObjRW* owner, float cos)
    {
        IObjRW* const watched = WatchedObject(watcher);
        return IsPointOutsideHeadingCone(watched->GetPosition(),
                                         owner,
                                         cos);
    }
} // namespace

// Retail: 0x062c7790
CEvadeBehavior::CEvadeBehavior(int inTypeID)
    : CBehavior(inTypeID)
    , m_EvadeMode(0)
    , m_Dodge()
    , m_BreakAway()
    , m_DodgeMissile()
    , m_Face()
    , m_Afterburner()
    , m_EvadedWatcher()
    , m_DodgeTime(0.0f)         // the original leaves it unset; SetContext sets it
    , m_BreakTime(3.0f)
    , m_Elapsed(0.0f)           // the original leaves it unset; SetContext sets it
    , m_BreakDamageTriggered(0)
    , m_DodgeMore(0)
    , m_SkipDodge(0)
    , m_SkipBreak(0)
    , m_DodgeConeCos(0.0f)
    , m_EvadeConeCos(0.707f)         // exactly 0.707f, slightly below cos 45 degrees
{
}

// The members' own watcher destructors run in reverse member order, then ~CBehavior.
// Retail: 0x062c7900
CEvadeBehavior::~CEvadeBehavior()
{
}

// ----------------------------------------------------------------------------
// ----------------------------------------------------------------------------
// Retail: 0x062c79d0
bool CEvadeBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    bool const ok = BindContext(owner, manager, sys);
    if (!ok)
        return ok;

    // Every idea gets (owner, m_SysMgr, manager); the results are unread.
    m_Dodge.SetContext(m_OwnerContext, m_SysMgr, manager);
    m_Dodge.SetConeAngle(1.5707964f);
    m_Dodge.SetDodgeDistance(50.0f);
    m_Dodge.SetIntervalTime(6.0f);
    m_BreakAway.SetContext(m_OwnerContext, m_SysMgr, manager);
    m_DodgeMissile.SetContext(m_OwnerContext, m_SysMgr, manager);
    m_Face.SetContext(m_OwnerContext, m_SysMgr, manager);
    m_Afterburner.SetContext(m_OwnerContext, m_SysMgr, manager);

    m_DodgeTime = 10.0f;
    m_Elapsed = 0.0f;
    return ok;
}

// ----------------------------------------------------------------------------
// The weight sum is rounded to a float local; r = rand() * sum / 32768 stays
// on the x87 stack. Each test is strict less-than (unordered falls through to
// DODGE_STYLE_CORKSCREW).
// ----------------------------------------------------------------------------
// Retail: 0x062c8690
int CEvadeBehavior::PickDodgeStyle()
{
    pub::AI::Personality::EvadeDodgeUseStruct const& p = m_SysMgr->PersonalityData.EvadeDodgeParams;
    float const sum = (float)((((double)p.EvadeDodgeStyleWeightWaggle +
                                            p.EvadeDodgeStyleWeightWaggleRandom) +
                                           p.EvadeDodgeStyleWeightSlide) +
                                          p.EvadeDodgeStyleWeightCorkscrew);
    double const r = (double)std::rand() * sum * RAND_SCALE;

    double bound = p.EvadeDodgeStyleWeightWaggle;
    if (r < bound)
        return DODGE_STYLE_WAGGLE;
    bound = bound + p.EvadeDodgeStyleWeightWaggleRandom;
    if (r < bound)
        return DODGE_STYLE_WAGGLE_RANDOM;
    bound = bound + p.EvadeDodgeStyleWeightSlide;
    if (r < bound)
        return DODGE_STYLE_SLIDE;
    return DODGE_STYLE_CORKSCREW;
}

// ----------------------------------------------------------------------------
// ----------------------------------------------------------------------------
// Retail: 0x062c8260
void CEvadeBehavior::OnEngage()
{
    CBehavior::OnEngage();
    m_EvadeMode = 0;
    SetAvoidanceAllowed(1, AVOIDANCE_OBSTACLE_NUDGE | AVOIDANCE_POINT);
    m_Elapsed = 0.0f;

    m_Dodge.SetPickerWatchObject(WatchedObject(m_EvadedWatcher));
    m_BreakAway.SetPickerWatchObject(WatchedObject(m_EvadedWatcher));

    if (m_SysMgr->SelfTarget.Iface->IsPlayer())
    {
        // The owner's GetThrottle result is unread; its out-param (preset 1.0f) is used.
        float throttle = 1.0f;
        m_OwnerContext->GetThrottle(throttle);
        m_Dodge.SetThrottle(throttle);
        m_BreakAway.SetThrottle(throttle);
    }

    pub::AI::Personality const& pers = m_SysMgr->PersonalityData;
    pub::AI::Personality::EvadeDodgeUseStruct const& d = pers.EvadeDodgeParams;
    pub::AI::Personality::EvadeBreakUseStruct const& b = pers.EvadeBreakParams;

    // The dodge idea's settings, copied from the personality's EvadeDodge block.
    m_Dodge.SetConeAngle(d.EvadeDodgeConeAngle);
    m_Dodge.SetConeAngleVariancePercent(d.EvadeDodgeConeAngleVariancePercent);
    m_Dodge.SetWaggleAxisConeAngle(d.EvadeDodgeWaggleAxisConeAngle);
    m_Dodge.SetRollAngle(d.EvadeDodgeRollAngle);
    m_Dodge.SetIntervalTime(d.EvadeDodgeIntervalTime);
    m_Dodge.SetIntervalTimeVariancePercent(d.EvadeDodgeIntervalTimeVariancePercent);
    m_Dodge.SetDodgeDistance(d.EvadeDodgeDistance);

    m_DodgeTime = d.EvadeDodgeTime;
    m_BreakTime = b.EvadeBreakTime;

    m_Dodge.SetTurnThrottle(d.EvadeDodgeTurnThrottle);
    m_Dodge.SetSlideThrottle(d.EvadeDodgeSlideThrottle);
    m_Dodge.SetCorkscrewTurnThrottle(d.EvadeDodgeCorkscrewTurnThrottle);
    m_Dodge.SetCorkscrewRollThrottle(d.EvadeDodgeCorkscrewRollThrottle);
    m_Dodge.SetRollFlipDirection(d.EvadeDodgeCorkscrewRollFlipDirection);
    m_Dodge.SetPickerWeights(d.EvadeDodgeDirectionWeightLeft, d.EvadeDodgeDirectionWeightRight,
                            d.EvadeDodgeDirectionWeightUp, d.EvadeDodgeDirectionWeightDown);

    int const style = PickDodgeStyle();
    m_Dodge.SetDodgeStyle(style);
    if (style == DODGE_STYLE_SLIDE)
    {
        // cos(pi/3) in double, negated, rounded to float.
        m_DodgeConeCos = -X87CosF(1.0471975803375244);
    }

    // The break-away fate: same weighted pick, strict less-than: r < Reverse gives
    // BREAK_STYLE_REVERSE, r < Outrun + Reverse BREAK_STYLE_OUTRUN, otherwise
    // BREAK_STYLE_SIDEWAYS.
    int fate;
    {
        float const sum = (float)(((double)b.EvadeBreakStyleWeightOutrun +
                                              b.EvadeBreakStyleWeightSideways) +
                                             b.EvadeBreakStyleWeightReverse);
        double const r = (double)std::rand() * sum * RAND_SCALE;
        if (r < b.EvadeBreakStyleWeightReverse)
            fate = BREAK_STYLE_REVERSE;
        else if (r < (double)b.EvadeBreakStyleWeightOutrun + b.EvadeBreakStyleWeightReverse)
            fate = BREAK_STYLE_OUTRUN;
        else
            fate = BREAK_STYLE_SIDEWAYS;
    }
    m_BreakAway.SetBreakStyle(fate);
    m_BreakAway.SetAttemptReverseTime(b.EvadeBreakAttemptReverseTime);
    m_BreakAway.SetReverseDistance(b.EvadeBreakReverseDistance);
    m_BreakAway.SetTurnThrottle(b.EvadeBreakTurnThrottle);
    m_BreakAway.SetRollThrottle(b.EvadeBreakRollThrottle);
    m_BreakAway.SetIntervalTime(b.EvadeBreakIntervalTime);
    m_BreakAway.SetPickerWeights(b.EvadeBreakDirectionWeightLeft, b.EvadeBreakDirectionWeightRight,
                                b.EvadeBreakDirectionWeightUp, b.EvadeBreakDirectionWeightDown);

    // Delay * variance rounded to a float local; the afterburner delay is
    // Delay - rand() * local / 32768.
    {
        float const spread = (float)((double)b.EvadeBreakAfterburnerDelay *
                                                b.EvadeBreakAfterburnerDelayVariancePercent);
        double const r = (double)std::rand() * spread * RAND_SCALE;
        m_BreakAway.SetAfterburnerDelay((float)((double)b.EvadeBreakAfterburnerDelay - r));
    }

    if (!m_SysMgr->SelfTarget.Iface->IsPlayer())
        return;

    // The negated third rotation column is the dodge's preferred forward direction.
    Transform const& xf = m_SysMgr->SelfTarget.Iface->GetTransform();
    Vector forward;
    forward.x = -xf.rotation.e[0][2];
    forward.y = -xf.rotation.e[1][2];
    forward.z = -xf.rotation.e[2][2];
    m_Dodge.SetPreferredForward(forward);
}

// ----------------------------------------------------------------------------
// ----------------------------------------------------------------------------
// Retail: 0x062c85e0
void CEvadeBehavior::OnDisengage()
{
    m_DodgeMore = 0;
    m_Dodge.Commit();
    m_BreakAway.Commit();
    m_DodgeMissile.Commit();
    m_Afterburner.Commit();
    CBehavior::OnDisengage();
}

// ----------------------------------------------------------------------------
// ----------------------------------------------------------------------------
// Retail: 0x062c7ab0
int CEvadeBehavior::OnEvaluateReadiness(float unused)
{
    (void)unused;
    SystemManager* const sys = m_SysMgr;
    BehaviorReadiness result = BEHAVIOR_READINESS_NOT_READY;

    if (sys->PersonalityData.JobParams.ForceAttackFormation != 0 && m_SysMgr->Timers.IsTimer0Active())
    {
        m_BreakDamageTriggered = 1;
        m_Elapsed = m_DodgeTime;
        result = BEHAVIOR_READINESS_SELECT;
    }

    if (sys->Timers.HasMissileReactionTarget())
    {
        m_Readiness = m_Disabled ? BEHAVIOR_READINESS_DISABLED : BEHAVIOR_READINESS_SELECT;
        return m_Readiness;
    }
    if (sys->FormationLeaders.FollowerDirectiveGateA())
    {
        m_Readiness = m_Disabled ? BEHAVIOR_READINESS_DISABLED : BEHAVIOR_READINESS_NOT_READY;
        return m_Readiness;
    }

    IObjInspect* const closest = sys->Timers.FindClosestHostileTarget(sys->PersonalityData.EvadeDodgeParams.EvadeActivateRange);
    m_EvadedWatcher.Set(static_cast<IObjRW*>(closest));

    if (IsWatching(m_EvadedWatcher))
    {
        IObjRW* victim = nullptr;
        WatchedObject(m_EvadedWatcher)->GetTarget(victim);
        if (victim != nullptr)
        {
            // Strictly greater.
            if (GetIfaceVectorMagnitude(WatchedObject(m_EvadedWatcher)) > 1.0f &&
                WatchedOutsideCone(m_EvadedWatcher, m_OwnerContext, m_EvadeConeCos))
            {
                // Is the watched object's target this very ship?
                unsigned int const selfID = sys->SelfTarget.Iface->GetID();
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
// ----------------------------------------------------------------------------
// Retail: 0x062c7d00
void CEvadeBehavior::PostUpdate()
{
    SystemManager* const sys = m_SysMgr;
    m_BreakDamageTriggered = 0;
    if (sys->PersonalityData.JobParams.ForceAttackFormation != 0)
        m_BreakDamageTriggered = m_SysMgr->Timers.IsTimer0Active() ? 1 : 0;
    if (m_BreakDamageTriggered != 0)
        m_Elapsed = m_DodgeTime;
    if (m_DodgeMore == 0)
        m_DodgeMore = m_SysMgr->Timers.IsTimer1Active() ? 1 : 0;
}

// ----------------------------------------------------------------------------
// m_EvadeMode picks the maneuver; any other value returns BEHAVIOR_UPDATE_FINISHED.
// ----------------------------------------------------------------------------
// Retail: 0x062c7d60
int CEvadeBehavior::OnUpdate()
{
    SystemManager* const sys = m_SysMgr;
    pub::AI::Personality const& pers = sys->PersonalityData;

    // A non-player ship evades only something it is watching, and only while that object
    // lies outside its own heading cone.
    if (!m_SysMgr->SelfTarget.Iface->IsPlayer())
    {
        if (!IsWatching(m_EvadedWatcher) || !WatchedOutsideCone(m_EvadedWatcher, m_OwnerContext, m_EvadeConeCos))
        {
            m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
            return BEHAVIOR_UPDATE_FINISHED;
        }
    }

    int const oldMode = m_EvadeMode;
    if (sys->Timers.HasMissileReactionTarget())
    {
        m_EvadeMode = EVADE_MODE_MISSILE;
    }
    else if (m_SysMgr->Timers.IsTimer2Active())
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
            if (pers.FormationParams.BreakApartFormationOnEvadeDodge != 0)
                m_SysMgr->FormationLeaders.NotifyLeaderBreakApart(pers.FormationParams.BreakFormationOnEvadeDodgeTime);
            if (pers.FormationParams.RegroupFormationOnEvadeDodge != 0)
                m_SysMgr->FormationLeaders.NotifyLeaderRegroup();
        }
        if (m_EvadeMode == EVADE_MODE_BREAK)
        {
            if (pers.FormationParams.BreakApartFormationOnEvadeBreak != 0)
                m_SysMgr->FormationLeaders.NotifyLeaderBreakApart(pers.FormationParams.BreakFormationOnEvadeBreakTime);
            if (pers.FormationParams.RegroupFormationOnEvadeBreak != 0)
                m_SysMgr->FormationLeaders.NotifyLeaderRegroup();
        }
        OnDisengage();
    }

    m_Elapsed = m_Elapsed + m_DeltaTime;

    switch (m_EvadeMode)
    {
    case EVADE_MODE_DODGE:
    {
        if (IsWatching(m_EvadedWatcher) && !WatchedOutsideCone(m_EvadedWatcher, m_OwnerContext, m_DodgeConeCos))
        {
            // The threat is back inside the narrower cone: stop steering.
            Vector zero1;
            zero1.x = 0.0f;
            zero1.y = 0.0f;
            zero1.z = 0.0f;
            sys->Thrust.SetAxisThrottle(zero1);
            Vector zero2;
            zero2.x = 0.0f;
            zero2.y = 0.0f;
            zero2.z = 0.0f;
            sys->Thrust.SetNudgeDirection(zero2);
            sys->Thrust.SetThrottle(1.0f, THROTTLE_MODE_ENGINE);
            m_UpdateResult = BEHAVIOR_UPDATE_BUSY;
            return BEHAVIOR_UPDATE_BUSY;
        }

        if (m_DodgeMore != 0)
        {
            pub::AI::Personality::EvadeDodgeUseStruct const& d = pers.EvadeDodgeParams;
            // Angle * 3.0f clamped to pi/2; the compare uses the unrounded product.
            double const angle = (double)d.EvadeDodgeConeAngle * 3.0f;
            m_Dodge.SetConeAngle((angle > 1.5707964f) ? 1.5707964f : (float)angle);
            // Same clamp for the waggle axis cone angle.
            double const turn = (double)d.EvadeDodgeWaggleAxisConeAngle * 3.0f;
            m_Dodge.SetWaggleAxisConeAngle((turn > 1.5707964f) ? 1.5707964f : (float)turn);
            // Greater than 1 halves it, otherwise (unordered included) doubles it.
            double interval = d.EvadeDodgeIntervalTime;
            if (interval > 1.0)
                interval = interval * 0.5f;
            else
                interval = interval + interval;
            m_Dodge.SetIntervalTime((float)interval);
            m_Dodge.SetTurnThrottle(1.0f);
            m_Dodge.SetSlideThrottle(1.0f);
        }

        m_Dodge.Update(m_DeltaTime);

        if (IsWithinInterceptRangeOfIface(&sys->SelfTarget,WatchedObject(m_EvadedWatcher), 50.0f))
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
        if (IsWatching(m_EvadedWatcher) && !WatchedOutsideCone(m_EvadedWatcher, m_OwnerContext, 0.7f))
        {
            m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
            return BEHAVIOR_UPDATE_FINISHED;
        }
        m_BreakAway.SetBreakStyle(BREAK_STYLE_REVERSE);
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
        // The missile the timer table tracks; the dodge mode comes from
        // the Personality::MissileReaction range it falls inside.
        IObjRW* const missile = sys->Timers.GetBestCandidate();
        DodgeMissileMode mode;
        if (sys->Timers.IsMissileWithinEvadeBreakTime())
            mode = DODGE_MISSILE_BREAK;
        else if (sys->Timers.IsMissileWithinEvadeSlideTime())
            mode = DODGE_MISSILE_SLIDE;
        else if (sys->Timers.IsMissileWithinEvadeAfterburnTime())
            mode = DODGE_MISSILE_AFTERBURN;
        else
        {
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return BEHAVIOR_UPDATE_RUNNING;
        }
        m_DodgeMissile.SetWatchObject(missile);
        m_DodgeMissile.SetMode(mode);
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
// ----------------------------------------------------------------------------
// Retail: 0x062c8630
bool CEvadeBehavior::OnApplyDirective(pub::AI::CBaseOp const* directiveOp)
{
    SystemManager* const sys = m_SysMgr;
    IObjRW* target;
    if (directiveOp != nullptr)
    {
        target = sys->Timers.FindVerifiedObject(
            &static_cast<pub::AI::CDirectiveEvadeOp const*>(directiveOp)->ThreatID);
    }
    else
    {
        target = static_cast<IObjRW*>(
            sys->Timers.FindClosestHostileTarget(sys->PersonalityData.EvadeDodgeParams.EvadeActivateRange));
    }
    m_EvadedWatcher.Set(target);
    m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    return true;
}

// ----------------------------------------------------------------------------
// ----------------------------------------------------------------------------
// Retail: 0x062c7870
void CEvadeBehavior::OnObjectLeftSystem(unsigned int leftID)
{
    if (!IsWatching(m_EvadedWatcher))
        return;
    if (WatchedObject(m_EvadedWatcher)->GetID() != leftID)
        return;
    m_EvadedWatcher.Set(nullptr);
}

// ----------------------------------------------------------------------------
// The watched object, or null.
// ----------------------------------------------------------------------------
// Retail: 0x062c78c0
IObjRW const* CEvadeBehavior::GetTarget()
{
    return WatchedObject(m_EvadedWatcher);
}
