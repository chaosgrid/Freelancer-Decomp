// The shared part of the idea family: CBaseIdea, the small ideas (CStopIdea, CAfterburnerIdea,
// CIdleIdea), DirectionPicker, which CDodgeIdea and CBreakAwayIdea embed, and the weighted
// direction pick.
//
// Ideas are the low-level steps that behaviors embed (move, face, dodge and so on). The other
// ideas each have their own *Idea.cpp.
//
// Retail: Common.dll, class BaseIdea and its subclasses.

#include "Idea.h"
#include "Common/AISteer.h"
#include "AI/Behavior.h"
#include "Common/Equip.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/PathfindManager.h"
#include "Common/SystemManager.h"
#include "X86Math/X86Math.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include "AI/AISteerInternal.h"

// ----------------------------------------------------------------------------
// CBaseIdea
// ----------------------------------------------------------------------------

CBaseIdea::CBaseIdea()
    : m_Object(nullptr)
    , m_Handle(nullptr)
    , m_Context(nullptr)
    , m_Attached(0)
{
}

// Binds the idea to its object, system manager and behavior manager; fails when the object or
// the system manager is null. CStopIdea, CMoveIdea, CFaceIdea, CMatchThrottle2Idea and
// CSplineMoveIdea override it.
// Retail: 0x062d7920
bool CBaseIdea::SetContext(IObjRW* inObject, SystemManager* inHandle, IBehaviorManager* inContext)
{
    if (inObject == nullptr || inHandle == nullptr)
    {
        return false;
    }

    m_Handle = inHandle;
    m_Context = inContext;
    m_Object = inObject;
    m_Attached = 1;
    return true;
}

// Gives the PathfindManager the id of the object its avoidance leaves out. Nothing is tested
// for null.
// Retail: 0x062d4e50
void CBaseIdea::PublishTargetID(unsigned int id)
{
    m_Context->GetPathfind()->SetAvoidExcludeID((int)id);
}

// ----------------------------------------------------------------------------
// CStopIdea
// ----------------------------------------------------------------------------

CStopIdea::CStopIdea()
    : CBaseIdea()
{
}

// Succeeds without storing anything.
// Retail: 0x062d76a0
bool CStopIdea::SetContext(IObjRW* /*inObject*/, SystemManager* /*inHandle*/, IBehaviorManager* /*inContext*/)
{
    return true;
}

// Does nothing and reports that it is still running.
// Retail: 0x0632b010
int CStopIdea::Update(float /*deltaTime*/)
{
    return IDEA_RESULT_RUNNING;
}

// ----------------------------------------------------------------------------
// CAfterburnerIdea
// ----------------------------------------------------------------------------

// Retail: 0x062da500
CAfterburnerIdea::CAfterburnerIdea()
    : CBaseIdea()
{
}

// Afterburner on and the engine throttle at full while an object is bound. m_Handle is not
// tested.
// Retail: 0x062da520
int CAfterburnerIdea::Update(float /*deltaTime*/)
{
    if (m_Object == nullptr)
    {
        return IDEA_RESULT_NO_TARGET;
    }

    m_Handle->Thrust.SetThrustersActive(true);
    m_Handle->Thrust.SetThrottle(1.0f, THROTTLE_MODE_ENGINE);

    return IDEA_RESULT_RUNNING;
}

// Switches the afterburner off. m_Handle is not tested.
// Retail: 0x062da570
void CAfterburnerIdea::Commit()
{
    m_Handle->Thrust.SetThrustersActive(false);
}

// ----------------------------------------------------------------------------
// CIdleIdea
// ----------------------------------------------------------------------------

// Retail: 0x062d9b10
CIdleIdea::CIdleIdea()
    : CBaseIdea()
{
}

// Brings the ship to rest: both throttles, the axis throttle and the nudge at zero, no strafe,
// afterburner off. m_Handle is not tested. The zero vector is filled again before the second
// call, as in the original.
// Retail: 0x062d9b30
int CIdleIdea::Update(float /*deltaTime*/)
{
    if (m_Object == nullptr)
        return IDEA_RESULT_NO_TARGET;

    ThrustManager* const thrust = &m_Handle->Thrust;
    thrust->SetThrottle(0.0f, THROTTLE_MODE_CRUISE);
    thrust->SetThrottle(0.0f, THROTTLE_MODE_ENGINE);
    Vector zero;
    zero.x = 0.0f;
    zero.y = 0.0f;
    zero.z = 0.0f;
    thrust->SetAxisThrottle(zero);
    zero.x = 0.0f;
    zero.y = 0.0f;
    zero.z = 0.0f;
    thrust->SetNudgeDirection(zero);
    thrust->SetStrafeDir(STRAFE_NONE);
    thrust->SetThrustersActive(false);
    return IDEA_RESULT_RUNNING;
}

// ----------------------------------------------------------------------------
// DirectionPicker
// ----------------------------------------------------------------------------

DirectionPicker::DirectionPicker()
    : LastDirection(0)
    , WeightLeft(1.0f)
    , WeightRight(1.0f)
    , WeightUp(1.0f)
    , WeightDown(1.0f)
    , Watcher()
    , AlongWatchedHeading(0)       // each derived constructor sets its own value
{
}

// Watches the object (or nothing, for null) and sets AlongWatchedHeading in both cases.
// Retail: 0x062d88e0
void DirectionPicker::SetWatchObject(IObjRW const* object)
{
    Watcher.Set(object);
    AlongWatchedHeading = 1;
}

// Retail: 0x062d76b0
void DirectionPicker::SetWeights(float left, float right, float up, float down)
{
    WeightLeft = left;
    WeightRight = right;
    WeightUp = up;
    WeightDown = down;
}

// Draws a direction with the picker's weights as odds. The direction drawn last time counts
// with weight zero, so the same direction never comes twice in a row. Stores and returns it.
// Retail: 0x062d76d0
int GenericWeightedPick(DirectionPicker& picker)
{
    // Local copies of the four weights, the last direction's set to zero.
    int const tag = picker.LastDirection;
    float const w1 = (tag == DODGE_DIR_LEFT) ? 0.0f : picker.WeightLeft;
    float const w2 = (tag == DODGE_DIR_RIGHT) ? 0.0f : picker.WeightRight;
    float const w3 = (tag == DODGE_DIR_UP) ? 0.0f : picker.WeightUp;
    float const w4 = (tag == DODGE_DIR_DOWN) ? 0.0f : picker.WeightDown;

    // rand() / 32768 times the sum of the weights, summed from the last weight to the first.
    // The draw stays in double.
    double const draw = ((double)rand() * ((((double)w4 + w3) + w2) + w1)) * (1.0 / 32768.0);

    // The running sums are formed in double for each test. A NaN draw fails every test and
    // picks DODGE_DIR_DOWN.
    int newTag;
    if (draw < w1)
        newTag = DODGE_DIR_LEFT;
    else if (draw < (double)w2 + w1)
        newTag = DODGE_DIR_RIGHT;
    else if (draw < ((double)w3 + w2) + w1)
        newTag = DODGE_DIR_UP;
    else
        newTag = DODGE_DIR_DOWN;

    picker.LastDirection = newTag;
    return newTag;
}
