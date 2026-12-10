// The Idle behavior: holds the ship idle; each tick only runs a CIdleIdea.
//
// The class is declared in IdleBehavior.h.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class IdleBehavior.

#include "IdleBehavior.h"

// Retail: 0x062cd530
CIdleBehavior::CIdleBehavior(int inTypeID)
    : CBehavior(inTypeID)
    , m_Idle()
{
}

// Only chains to ~CBehavior; there is no own cleanup.
CIdleBehavior::~CIdleBehavior()
{
}

// The idea is bound only when BindContext succeeds.
// Retail: 0x062cd590
bool CIdleBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    bool const ok = BindContext(owner, manager, sys);
    if (ok)
        m_Idle.SetContext(m_OwnerContext, m_SysMgr, manager);
    return ok;
}

// Only runs CBehavior::OnEngage.
// Retail: 0x062cd5d0
void CIdleBehavior::ResetTickState()
{
    CBehavior::OnEngage();
}

// Retail: 0x062cd5e0
void CIdleBehavior::Disengage()
{
    m_Idle.Commit();     // CIdleIdea::Commit does nothing
    CBehavior::OnDisengage();
}

// Retail: 0x062ce3c0
int CIdleBehavior::SetModeFromFlags()
{
    BehaviorReadiness const mode = (m_Disabled != 0) ? BEHAVIOR_READINESS_DISABLED : BEHAVIOR_READINESS_WEIGHTED;
    m_Readiness = mode;
    return mode;
}

// Retail: 0x062cd600
int CIdleBehavior::Update()
{
    if (m_OwnerContext == nullptr)
    {
        m_UpdateResult = BEHAVIOR_UPDATE_ABORTED;
        return m_UpdateResult;
    }

    // Result discarded.
    m_Idle.Update(m_DeltaTime);

    m_UpdateResult = BEHAVIOR_UPDATE_RUNNING;
    return m_UpdateResult;
}

// Accepts every directive; the original shares this body with CFormationBehavior's
// directive handler.
// Retail: 0x062cd630
bool CIdleBehavior::RequestFlag()
{
    m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    return true;
}

