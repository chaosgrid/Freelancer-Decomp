// The Cruise behavior: engages the ship's cruise engine on engage and shuts it down on disengage.
//
// The class is declared in CruiseBehavior.h; it has no state of its own and calls
// ThrustManager::engage_cruise.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class CruiseBehavior.

#include "CruiseBehavior.h"
#include "Common/SystemManager.h"  // SystemManager::Thrust -- ThrustManager::engage_cruise

// CruiseBehavior; layout notes are in CruiseBehavior.h.

// ----------------------------------------------------------------------------
// FUN_062ce360. Only FUN_062d2020 (Behavior's ctor) and the vptr; no own field is written.
CCruiseBehavior::CCruiseBehavior(int inTypeID)
    : CBehavior(inTypeID)
{
}

// Slot 0 is FUN_062c7090, the scalar-deleting-dtor thunk shared by 7 vtables; no own cleanup.
CCruiseBehavior::~CCruiseBehavior()
{
}

// Slot 1, LAB_062cf3e0: a bare `JMP FUN_062d2090` (Behavior::BindContext).
bool CCruiseBehavior::SetContext(IObjRW* owner, IBehaviorManager* manager, SystemManager* sys)
{
    return BindContext(owner, manager, sys);
}

// Retail: 0x062ce380
void CCruiseBehavior::Engage()
{
    CBehavior::OnEngage();
    m_SysMgr->Thrust.EngageCruise(true);
}

// Retail: 0x062ce3a0
void CCruiseBehavior::Disengage()
{
    m_SysMgr->Thrust.EngageCruise(false);
    CBehavior::OnDisengage();
}

// ICF-shared with IdleBehavior::SetModeFromFlags.
// Retail: 0x062ce3c0
int CCruiseBehavior::SetModeFromFlags()
{
    BehaviorReadiness const mode = (m_Disabled != 0) ? BEHAVIOR_READINESS_DISABLED : BEHAVIOR_READINESS_WEIGHTED;
    m_Readiness = mode;
    return mode;
}

// Retail: 0x062ce3e0
int CCruiseBehavior::Update()
{
    m_UpdateResult = (m_OwnerContext != nullptr) ? BEHAVIOR_UPDATE_RUNNING : BEHAVIOR_UPDATE_ABORTED;
    return m_UpdateResult;
}

