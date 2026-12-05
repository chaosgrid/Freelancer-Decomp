// The Idle behavior: holds the ship idle; each tick only runs an IdleIdea.
//
// The class is declared in IdleBehavior.h.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class IdleBehavior.

#include "IdleBehavior.h"

// FUN_062cd530 (vtable .rdata:0639fc5c).
CIdleBehavior::CIdleBehavior(int inTypeID)
    : CBehavior(inTypeID)
    , m_Idle()   // FUN_062d9b10, IdleIdea's ctor
{
}

// Scalar deleting FUN_062c7090 (shared by 7 vtables) only chains to ~Behavior; no
// IdleBehavior-specific cleanup.
CIdleBehavior::~CIdleBehavior()
{
}

// Slot 1, LAB_062cd590. The idea is bound only when BindContext (FUN_062d2090) succeeds.
bool CIdleBehavior::SetContext(IObjRW* param1, IBehaviorManager* param2, SystemManager* param3)
{
    bool const ok = BindContext(param1, param2, param3);
    if (ok)
        m_Idle.SetContext(m_OwnerContext, m_SysMgr, param2);
    return ok;
}

// Slot 3, LAB_062cd5d0: jumps to Behavior's slot 3 (FUN_062d20d0).
void CIdleBehavior::ResetTickState()
{
    CBehavior::OnEngage();
}

// Slot 4, FUN_062cd5e0.
void CIdleBehavior::Disengage()
{
    m_Idle.Commit();     // IdleIdea's Commit is a bare RET
    CBehavior::OnDisengage();
}

// Slot 5, LAB_062ce3c0.
int CIdleBehavior::SetModeFromFlags()
{
    BehaviorReadiness const mode = (m_Disabled != 0) ? BEHAVIOR_READINESS_DISABLED : BEHAVIOR_READINESS_WEIGHTED;
    m_Readiness = mode;
    return mode;
}

// Slot 7, FUN_062cd600.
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

// Slot 10, LAB_062cd630 -- ICF-shared with FormationBehavior::OnApplyDirective; reproduced as
// its own method rather than a cast to that unrelated type.
bool CIdleBehavior::RequestFlag()
{
    m_StateFlags = (unsigned char)(m_StateFlags | BEHAVIOR_FLAG_DIRECTIVE_ACCEPTED);
    return true;
}

