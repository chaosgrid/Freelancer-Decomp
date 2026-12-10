// The Delay behavior: waits a set time, then reports that the directive is finished.
//
// The class is declared in DelayBehavior.h.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class DelayBehavior.

#include "DelayBehavior.h"
#include "Common/PathfindManager.h"

// Retail: 0x062d0a10
CDelayBehavior::CDelayBehavior(int inTypeID)
    : CBehavior(inTypeID)
    , m_Idle()
    , m_DelayDuration(0.0f)
    , m_DelayElapsed(0.0f)
{
}

// No cleanup of its own. The original's destructor is shared by seven behavior classes.
// Retail: 0x062c7090
CDelayBehavior::~CDelayBehavior()
{
}

// Retail: 0x062d0a70
bool CDelayBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    bool const ok = BindContext(owner, manager, sys);
    if (ok)
    {
        m_Idle.SetContext(m_OwnerContext, m_SysMgr, manager);
        m_DelayDuration = 0.0f;
        m_DelayElapsed = 0.0f;
    }
    return ok;
}

// Retail: 0x062d0ac0
void CDelayBehavior::ResetTickState()
{
    CBehavior::OnEngage();
    m_DelayElapsed = 0.0f;
}

// The original's body is shared with CIdleBehavior::Disengage().
// Retail: 0x062cd5e0
void CDelayBehavior::Disengage()
{
    m_Idle.Commit();     // does nothing
    CBehavior::OnDisengage();
}

// The original's body is shared with CCruiseBehavior/CIdleBehavior::SetModeFromFlags().
// Retail: 0x062ce3c0
int CDelayBehavior::SetModeFromFlags()
{
    BehaviorReadiness const mode = (m_Disabled != 0) ? BEHAVIOR_READINESS_DISABLED : BEHAVIOR_READINESS_WEIGHTED;
    m_Readiness = mode;
    return mode;
}

// Retail: 0x062d0ae0
int CDelayBehavior::Update()
{
    if (m_OwnerContext == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return m_UpdateResult;
    }

    m_Idle.Update(m_DeltaTime);   // result discarded

    // The unrounded x87 sum is compared; strictly greater.
    double const sum = (double)m_DelayElapsed + m_DeltaTime;
    m_DelayElapsed = (float)sum;
    if (sum > m_DelayDuration)
    {
        // A fixed reset value, -1e8.
        unsigned int sentinelBits = 0xccbebc20;
        m_DelayElapsed = *reinterpret_cast<float*>(&sentinelBits);

        // BEHAVIOR_DELAY is this behavior's own index in the m_BehaviorDispatchTable.
        m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_DELAY, pub::AI::DIRECTIVE_RESULT_COMPLETED);
    }

    m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
    return m_UpdateResult;
}

// Retail: 0x062d0b40
bool CDelayBehavior::ApplyDirective(pub::AI::CDirectiveDelayOp const* op)
{
    float value = op->DelaySeconds;

    m_DelayDuration = value;
    m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    m_DelayElapsed = value; // the same value goes to both fields, as in the original

    return true;
}


