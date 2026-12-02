// The shared part of the Idea family: BaseIdea, the small ideas (StopIdea, AfterburnerIdea,
// IdleIdea), the DirectionPicker base of DodgeIdea and BreakAwayIdea, and the weighted pick.
//
// Ideas are the low-level execution units that Behaviors embed (move, face, dodge and so on);
// the layouts and the RTTI write-up are in common_idea.h. The other ideas each have their own
// common_*idea.cpp, and the helpers they share are in common_idea_internal.h.
// GenericWeightedPick draws one of four directions from DirectionPicker's weights.
//
// Retail: Common.dll, class BaseIdea and its subclasses.

// Most functions in this cluster have no Ghidra decompile; the raw disassembly is authoritative.
// GenericWeightedPick is FUN_062d76d0: the weighted pick over DirectionPicker's tag + four
// weights.

#include "AI/Ideas/common_idea.h"
#include "AI/Ideas/common_idea_internal.h"
#include "Common/AISteer.h"   // BearingAngleToPoint, GetIfacePositionOrZero
#include "AI/common_behavior.h"
#include "Common/Equip.h"    // ThrustEquipType (IObjInspect::get_speed's 2nd argument)
#include "Common/Csys.h"      // Matrix / Transform
#include "Common/IObjInspectImpl.h"     // IObjInspect / IObjRW / IBehaviorManager / ObjRwFromWatchable
#include "Common/PathfindManager.h"  // PathfindManager (IBehaviorManager::Pathfind)
#include "Common/SystemManager.h" // SystemManager / ThrustManager (BaseIdea::Handle)
#include "X86Math/X86Math.h"          // CI3DMathEngine::TransformMatrix

#include <cmath>
#include <cstdlib>
#include <cstring>
#include "AI/AISteerInternal.h"  // the free AI geometry functions

using namespace CmnIdea;

// ----------------------------------------------------------------------------
// BaseIdea
// ----------------------------------------------------------------------------

CBaseIdea::CBaseIdea()
    : m_Object(nullptr)
    , m_Handle(nullptr)
    , m_Context(nullptr)
    , m_Attached(0)
{
}

// Slot 0 default implementation -- LAB_062d7920. Shared by 5 siblings (see
// common_idea.h); StopIdea/MoveIdea/FaceIdea override it.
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

// FUN_062d4e50; no null tests.
void CBaseIdea::PublishTargetID(unsigned int id)
{
    m_Context->m_Pathfind->m_AvoidExcludeID = (int)id;
}

// ----------------------------------------------------------------------------
// StopIdea
// ----------------------------------------------------------------------------

// Retail's ctor only zeroes BaseIdea's span and installs the vtable.
CStopIdea::CStopIdea()
    : CBaseIdea()
{
}

// Own vtable slot 0 override -- LAB_062d76a0, `MOV AL,1; RET 0xc`.
// Unconditionally succeeds; ignores all 3 incoming pointers.
bool CStopIdea::SetContext(IObjRW* /*InObject*/, SystemManager* /*InHandle*/, IBehaviorManager* /*InContext*/)
{
    return true;
}

// Own vtable slot 1 override -- LAB_0632b010 (`33 C0 C2 04 00`: `XOR EAX,EAX; RET 4`,
// ICF-folded in retail Common.dll).
int CStopIdea::Update(float /*m_DeltaTime*/)
{
    return 0;
}

// ----------------------------------------------------------------------------
// AfterburnerIdea
// ----------------------------------------------------------------------------

// FUN_062da500. No fields beyond BaseIdea; vtable PTR_LAB_063a0584.
CAfterburnerIdea::CAfterburnerIdea()
    : CBaseIdea()
{
}

// Own vtable slot 1 override -- FUN_062da520. m_DeltaTime is never read.
// Handle+0x18 is recomputed for each call and never tested.
int CAfterburnerIdea::Update(float /*m_DeltaTime*/)
{
    if (m_Object == nullptr)
    {
        return 3;
    }

    m_Handle->m_Thrust.SetThrustersActive(true);
    m_Handle->m_Thrust.SetThrottle(1.0f, THROTTLE_MODE_ENGINE);

    return 0;
}

// Own vtable slot 4 override -- LAB_062da570 (.rdata:063a0594). No null test on
// Handle.
void CAfterburnerIdea::Commit()
{
    m_Handle->m_Thrust.SetThrustersActive(false);
}

// ----------------------------------------------------------------------------
// IdleIdea
// ----------------------------------------------------------------------------

// FUN_062d9b10; vtable 063a054c.
CIdleIdea::CIdleIdea()
    : CBaseIdea()
{
}

// LAB_062d9b30. No null test on Handle; retail re-zeroes the scratch Vector
// between calls.
int CIdleIdea::Update(float /*m_DeltaTime*/)
{
    if (m_Object == nullptr)
        return 3;

    ThrustManager* const thrust = &m_Handle->m_Thrust;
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
    return 0;
}

// ----------------------------------------------------------------------------
// DirectionPicker -- the shared second base (+0x14..+0x33) of DodgeIdea and
// BreakAwayIdea; retail inlines this init in both ctors. m_AlongWatchedHeading is set by each
// derived ctor.
// ----------------------------------------------------------------------------
DirectionPicker::DirectionPicker()
    : m_LastDirection(0)
    , m_WeightLeft(1.0f)
    , m_WeightRight(1.0f)
    , m_WeightUp(1.0f)
    , m_WeightDown(1.0f)
    , m_Watcher()
    , m_AlongWatchedHeading(0)       // each derived ctor overwrites this with its own constant
{
}

// FUN_062d88e0 (RET 4). The receiver register is the Idea; +0x28 / +0x30 are this
// picker's Watcher / m_AlongWatchedHeading.
void DirectionPicker::SetWatchObject(void const* object)
{
    // IObjRW -> Watchable.
    CWatchable const* const target =
        (object != nullptr)
            ? reinterpret_cast<CWatchable const*>(static_cast<unsigned char const*>(object) + 8)
            : nullptr;
    m_Watcher.Set(target);
    m_AlongWatchedHeading = 1;            // unconditional
}

// FUN_062d76b0.
void DirectionPicker::SetWeights(float left, float right, float up, float down)
{
    m_WeightLeft = left;
    m_WeightRight = right;
    m_WeightUp = up;
    m_WeightDown = down;
}

// FUN_062d76d0. See common_aisteer.h for the declaration comment.
int GenericWeightedPick(int* state)
{
    // Local copies of the four weights, the current tag's zeroed.
    int const tag = state[0];
    float const* const w = reinterpret_cast<float const*>(state + 1);
    float const w1 = (tag == DODGE_DIR_LEFT) ? 0.0f : w[0];
    float const w2 = (tag == DODGE_DIR_RIGHT) ? 0.0f : w[1];
    float const w3 = (tag == DODGE_DIR_UP) ? 0.0f : w[2];
    float const w4 = (tag == DODGE_DIR_DOWN) ? 0.0f : w[3];

    // Sum order W4+W3+W2+W1; DAT_063997d0 == 2^-15. The draw is never rounded.
    double const draw = ((double)rand() * ((((double)w4 + w3) + w2) + w1)) * (1.0 / 32768.0);

    // Each test falls through on not-less or unordered, so a NaN draw ends at 4.
    // The running sums are rebuilt each time, also unrounded.
    int newTag;
    if (draw < w1)
        newTag = DODGE_DIR_LEFT;
    else if (draw < (double)w2 + w1)
        newTag = DODGE_DIR_RIGHT;
    else if (draw < ((double)w3 + w2) + w1)
        newTag = DODGE_DIR_UP;
    else
        newTag = DODGE_DIR_DOWN;

    state[0] = newTag;
    return newTag;
}
