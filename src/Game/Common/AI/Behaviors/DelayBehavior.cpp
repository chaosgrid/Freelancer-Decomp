// The Delay behavior: waits a set time, then reports that the directive is finished.
//
// The class is declared in DelayBehavior.h.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class DelayBehavior.

#include "DelayBehavior.h"
#include "Common/PathfindManager.h" // PathfindManager (IBehaviorManager+0x0C)

// DelayBehavior; layout notes are in DelayBehavior.h.

// FUN_062d0a10. FUN_062d2020 (Behavior's ctor), then the IdleIdea member.
CDelayBehavior::CDelayBehavior(int inTypeID)
    : CBehavior(inTypeID)
    , m_Idle()   // FUN_062d9b10 (IdleIdea's ctor)
    , m_DelayDuration(0.0f)
    , m_DelayElapsed(0.0f)
{
}

// Slot 0 is FUN_062c7090, the scalar-deleting-dtor thunk shared by 7 vtables; no own cleanup.
CDelayBehavior::~CDelayBehavior()
{
}

// Slot 1, LAB_062d0a70.
bool CDelayBehavior::SetContext(IObjRW* param1, IBehaviorManager* param2, SystemManager* param3)
{
    bool const ok = BindContext(param1, param2, param3);   // FUN_062d2090
    if (ok)
    {
        m_Idle.SetContext(m_OwnerContext, m_SysMgr, param2);
        m_DelayDuration = 0.0f;
        m_DelayElapsed = 0.0f;
    }
    return ok;
}

// Slot 3, FUN_062d0ac0.
void CDelayBehavior::ResetTickState()
{
    CBehavior::OnEngage();      // FUN_062d20d0
    m_DelayElapsed = 0.0f;
}

// Slot 4, FUN_062cd5e0; ICF-shared with IdleBehavior::Disengage().
void CDelayBehavior::Disengage()
{
    m_Idle.Commit();     // IdleIdea, bare RET
    CBehavior::OnDisengage();      // FUN_062d20f0
}

// Slot 5; ICF-shared with CruiseBehavior/IdleBehavior::SetModeFromFlags().
int CDelayBehavior::SetModeFromFlags()
{
    BehaviorReadiness const mode = (m_Disabled != 0) ? BEHAVIOR_READINESS_DISABLED : BEHAVIOR_READINESS_WEIGHTED;
    m_Readiness = mode;
    return mode;
}

// Slot 7, FUN_062d0ae0.
int CDelayBehavior::Update()
{
    if (m_OwnerContext == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return m_UpdateResult;
    }

    m_Idle.Update(m_DeltaTime);   // result discarded

    // Retail compares the unrounded x87 sum; strictly greater.
    double const sum = (double)m_DelayElapsed + m_DeltaTime;
    m_DelayElapsed = (float)sum;
    if (sum > m_DelayDuration)
    {
        // Fixed sentinel/reset bit-pattern retail writes verbatim (0xccbebc20).
        unsigned int sentinelBits = 0xccbebc20;
        m_DelayElapsed = *reinterpret_cast<float*>(&sentinelBits);

        // 0x14 is DelayBehavior's own index in the m_BehaviorDispatchTable (GuideBehavior uses 0xe).
        m_BehaviorMgr->SetDirectiveResult(BEHAVIOR_DELAY, pub::AI::DIRECTIVE_RESULT_COMPLETED);   // FUN_062d29a0
    }

    m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
    return m_UpdateResult;
}

// Slot 10, LAB_062d0b40.
bool CDelayBehavior::ApplyDirective(pub::AI::CDirectiveDelayOp const* op)
{
    float value = op->m_DelaySeconds;

    m_DelayDuration = value;
    m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    m_DelayElapsed = value; // retail writes the same value to both fields

    return true;
}


