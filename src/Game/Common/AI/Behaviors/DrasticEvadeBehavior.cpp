// The DrasticEvade behavior: a timed emergency manoeuvre, either a nudge along a fixed offset or
// full reverse thrust.
//
// The class is declared in DrasticEvadeBehavior.h; the mode comes from the
// CDirectiveDrasticEvadeOp.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class DrasticEvadeBehavior.

#include "DrasticEvadeBehavior.h"

// The original leaves m_Elapsed to OnEngage; here it starts at zero (OnEngage runs before
// OnUpdate reads it).
// Retail: 0x062c8730
CDrasticEvadeBehavior::CDrasticEvadeBehavior(int inTypeID)
    : CBehavior(inTypeID)
    , m_Elapsed(0.0f)
    , m_Duration(4.0f)
    , m_NudgeOffset{}
    , m_EvadeMode(DRASTIC_EVADE_NUDGE)
{
}

// The original's destructor is shared by seven behavior classes.
// Retail: 0x062c7090
CDrasticEvadeBehavior::~CDrasticEvadeBehavior()
{
}

// CBehavior::BindContext only; the original's body is shared with CCruiseBehavior.
// Retail: 0x062cf3e0
bool CDrasticEvadeBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    return BindContext(owner, manager, sys);
}

// Retail: 0x062c8790
void CDrasticEvadeBehavior::OnEngage()
{
    CBehavior::OnEngage();
    m_Elapsed = 0.0f;
}

// Retail: 0x062c87b0
void CDrasticEvadeBehavior::OnDisengage()
{
    CBehavior::OnDisengage();
    m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
}

// Retail: 0x062c8760
int CDrasticEvadeBehavior::OnEvaluateReadiness(float unused)
{
    (void)unused;
    BehaviorReadiness result = BEHAVIOR_READINESS_NOT_READY;
    if ((m_StateFlags & BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED) != 0)
        result = BEHAVIOR_READINESS_SELECT;
    if (m_Disabled != 0)
        result = BEHAVIOR_READINESS_DISABLED;
    m_Readiness = result;
    return result;
}

// Retail: 0x062c8800
int CDrasticEvadeBehavior::OnUpdate()
{
    if (m_EvadeMode == DRASTIC_EVADE_NUDGE)
    {
        // Strict timer < duration on the unrounded x87 sum.
        double const timer = (double)m_DeltaTime + (double)m_Elapsed;
        m_Elapsed = (float)timer;
        IObjAffect* const affect = m_OwnerContext;
        if (timer < (double)m_Duration)
        {
            Vector const nudge = { m_NudgeOffset.x, m_NudgeOffset.y, 0.0f };
            affect->SetNudgeVec(nudge);
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return BEHAVIOR_UPDATE_RUNNING;
        }
        Vector const zero = { 0.0f, 0.0f, 0.0f };
        affect->SetNudgeVec(zero);
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        return BEHAVIOR_UPDATE_FINISHED;
    }

    if (m_EvadeMode == DRASTIC_EVADE_REVERSE)
    {
        // Same accumulate/compare; full reverse throttle while running, 0 when expired.
        double const timer = (double)m_DeltaTime + (double)m_Elapsed;
        m_Elapsed = (float)timer;
        ThrustManager* const thrust = &m_SysMgr->Thrust;
        if (timer < (double)m_Duration)
        {
            thrust->SetThrottle(-1.0f, THROTTLE_MODE_ENGINE);
            m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
            return BEHAVIOR_UPDATE_RUNNING;
        }
        thrust->SetThrottle(0.0f, THROTTLE_MODE_ENGINE);
        m_UpdateResult = BEHAVIOR_UPDATE_FINISHED;
        return BEHAVIOR_UPDATE_FINISHED;
    }

    m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
    return BEHAVIOR_UPDATE_ABORTED;
}

// Retail: 0x062c87c0
bool CDrasticEvadeBehavior::OnApplyDirective(pub::AI::CBaseOp const* directiveOp)
{
    pub::AI::CDirectiveDrasticEvadeOp const* const op =
        static_cast<pub::AI::CDirectiveDrasticEvadeOp const*>(directiveOp);
    m_EvadeMode = (int)op->Mode;
    if (m_EvadeMode == DRASTIC_EVADE_NUDGE)
        m_NudgeOffset = op->Nudge;
    m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    m_Duration = op->Duration;
    return true;
}
