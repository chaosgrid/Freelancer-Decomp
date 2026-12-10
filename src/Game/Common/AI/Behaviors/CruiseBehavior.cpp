// The Cruise behavior: engages the ship's cruise engine on engage and shuts it down on disengage.
//
// The class is declared in CruiseBehavior.h; it has no state of its own and calls
// ThrustManager::EngageCruise.
//
// Retail: Common.dll, Common\Ai\BehaviorClasses.cpp, class CruiseBehavior.

#include "CruiseBehavior.h"
#include "Common/SystemManager.h"

// Retail: 0x062ce360
CCruiseBehavior::CCruiseBehavior(int inTypeID)
    : CBehavior(inTypeID)
{
}

// No cleanup of its own. The original's destructor is shared by seven behavior classes.
// Retail: 0x062c7090
CCruiseBehavior::~CCruiseBehavior()
{
}

// CBehavior::BindContext only; the original's body is shared with CDrasticEvadeBehavior and
// two other behaviors.
// Retail: 0x062cf3e0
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

// The original's body is shared with CIdleBehavior and CDelayBehavior.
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

