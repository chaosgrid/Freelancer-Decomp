// The DrasticEvade behavior: a timed emergency manoeuvre, either a nudge along a fixed offset or
// full reverse thrust.
//
// The class is declared in DrasticEvadeBehavior.h; the mode comes from the
// DirectiveDrasticEvadeOp.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class DrasticEvadeBehavior.

#include "DrasticEvadeBehavior.h"

// DrasticEvadeBehavior; see DrasticEvadeBehavior.h.

// FUN_062c8730: FUN_062d2020(TypeId), +0x40 = 0, +0x30 = 4.0f, +0x34..+0x3c = 0. Retail leaves
// +0x2c to OnEngage; the port zeroes it (OnEngage runs before OnUpdate reads it).
CDrasticEvadeBehavior::CDrasticEvadeBehavior(int inTypeID)
    : CBehavior(inTypeID)
    , m_Elapsed(0.0f)
    , m_Duration(4.0f)
    , m_NudgeOffset{}
    , m_EvadeMode(DRASTIC_EVADE_NUDGE)
{
}

// Slot 0 is FUN_062c7090, the scalar-deleting dtor ICF-shared by seven behavior vtables.
CDrasticEvadeBehavior::~CDrasticEvadeBehavior()
{
}

// Slot 1, LAB_062cf3e0: `JMP FUN_062d2090`.
bool CDrasticEvadeBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    return BindContext(owner, manager, sys);
}

// Slot 3, FUN_062c8790.
void CDrasticEvadeBehavior::OnEngage()
{
    CBehavior::OnEngage();
    m_Elapsed = 0.0f;
}

// Slot 4, FUN_062c87b0.
void CDrasticEvadeBehavior::OnDisengage()
{
    CBehavior::OnDisengage();
    m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
}

// Slot 5, LAB_062c8760.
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

// Slot 7, LAB_062c8800.
int CDrasticEvadeBehavior::OnUpdate()
{
    if (m_EvadeMode == DRASTIC_EVADE_NUDGE)
    {
        // Strict timer < duration on the unrounded x87 sum (FST, not FSTP).
        double const timer = (double)m_DeltaTime + (double)m_Elapsed;
        m_Elapsed = (float)timer;
        IObjAffect* const affect = m_OwnerContext;   // [+0x14]+4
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
        // Same accumulate/compare; FUN_062e89a0 with full reverse while running, 0 when expired.
        double const timer = (double)m_DeltaTime + (double)m_Elapsed;
        m_Elapsed = (float)timer;
        ThrustManager* const thrust = &m_SysMgr->m_Thrust;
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

// Slot 10, LAB_062c87c0.
bool CDrasticEvadeBehavior::OnApplyDirective(pub::AI::CBaseOp const* directiveOp)
{
    pub::AI::CDirectiveDrasticEvadeOp const* const op =
        static_cast<pub::AI::CDirectiveDrasticEvadeOp const*>(directiveOp);
    m_EvadeMode = (int)op->m_Mode;
    if (m_EvadeMode == DRASTIC_EVADE_NUDGE)
        m_NudgeOffset = op->m_Nudge;
    m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    m_Duration = op->m_Duration;
    return true;
}
