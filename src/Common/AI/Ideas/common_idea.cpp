// The shared part of the Idea family: BaseIdea, the small ideas (StopIdea, AfterburnerIdea,
// IdleIdea), the FDirectionPicker base of DodgeIdea and BreakAwayIdea, and the weighted pick.
//
// Ideas are the low-level execution units that Behaviors embed (move, face, dodge and so on);
// the layouts and the RTTI write-up are in common_idea.h. The other ideas each have their own
// common_*idea.cpp, and the helpers they share are in common_idea_internal.h.
// GenericWeightedPick draws one of four directions from FDirectionPicker's weights.
//
// Retail: Common.dll, class BaseIdea and its subclasses.

// Most functions in this cluster have no Ghidra decompile; the raw disassembly is authoritative.
// GenericWeightedPick is FUN_062d76d0: the weighted pick over FDirectionPicker's tag + four
// weights.

#include "AI/Ideas/common_idea.h"
#include "AI/Ideas/common_idea_internal.h"
#include "common_aisteer.h"   // BearingAngleToPoint, GetIfacePositionOrZero
#include "AI/common_behavior.h"
#include "common_cequip.h"    // ThrustEquipType (IObjInspect::get_speed's 2nd argument)
#include "common_csys.h"      // Matrix / Transform
#include "common_iface.h"     // IObjInspect / IObjRW / IBehaviorManager / ObjRwFromWatchable
#include "common_pathfind.h"  // PathfindManager (IBehaviorManager::Pathfind)
#include "common_systemmanager.h" // SystemManager / ThrustManager (BaseIdea::Handle)
#include "x86math.h"          // I3DMathEngine::TransformMatrix

#include <cmath>
#include <cstdlib>
#include <cstring>

using namespace CmnIdea;

// ----------------------------------------------------------------------------
// BaseIdea
// ----------------------------------------------------------------------------

BaseIdea::BaseIdea()
    : Object(nullptr)
    , Handle(nullptr)
    , Context(nullptr)
    , Attached(0)
    , Pad11{}
{
}

// Slot 0 default implementation -- LAB_062d7920. Shared by 5 siblings (see
// common_idea.h); StopIdea/MoveIdea/FaceIdea override it.
bool BaseIdea::SetContext(IObjRW* InObject, SystemManager* InHandle, IBehaviorManager* InContext)
{
    if (InObject == nullptr || InHandle == nullptr)
    {
        return false;
    }

    Handle = InHandle;
    Context = InContext;
    Object = InObject;
    Attached = 1;
    return true;
}

// FUN_062d4e50; no null tests.
void BaseIdea::PublishTargetId(unsigned int Id)
{
    Context->Pathfind->AvoidExcludeId = static_cast<int>(Id);
}

// ----------------------------------------------------------------------------
// StopIdea
// ----------------------------------------------------------------------------

// Retail's ctor only zeroes BaseIdea's span and installs the vtable.
StopIdea::StopIdea()
    : BaseIdea()
{
}

// Own vtable slot 0 override -- LAB_062d76a0, `MOV AL,1; RET 0xc`.
// Unconditionally succeeds; ignores all 3 incoming pointers.
bool StopIdea::SetContext(IObjRW* /*InObject*/, SystemManager* /*InHandle*/, IBehaviorManager* /*InContext*/)
{
    return true;
}

// Own vtable slot 1 override -- LAB_0632b010 (`33 C0 C2 04 00`: `XOR EAX,EAX; RET 4`,
// ICF-folded in retail Common.dll).
int StopIdea::Update(float /*DeltaTime*/)
{
    return 0;
}

// ----------------------------------------------------------------------------
// AfterburnerIdea
// ----------------------------------------------------------------------------

// FUN_062da500. No fields beyond BaseIdea; vtable PTR_LAB_063a0584.
AfterburnerIdea::AfterburnerIdea()
    : BaseIdea()
{
}

// Own vtable slot 1 override -- FUN_062da520. DeltaTime is never read.
// Handle+0x18 is recomputed for each call and never tested.
int AfterburnerIdea::Update(float /*DeltaTime*/)
{
    if (Object == nullptr)
    {
        return 3;
    }

    Handle->Thrust.SetThrustersActive(true);
    Handle->Thrust.SetThrottle(1.0f, kThrottleModeEngine);

    return 0;
}

// Own vtable slot 4 override -- LAB_062da570 (.rdata:063a0594). No null test on
// Handle.
void AfterburnerIdea::Commit()
{
    Handle->Thrust.SetThrustersActive(false);
}

// ----------------------------------------------------------------------------
// IdleIdea
// ----------------------------------------------------------------------------

// FUN_062d9b10; vtable 063a054c.
IdleIdea::IdleIdea()
    : BaseIdea()
{
}

// LAB_062d9b30. No null test on Handle; retail re-zeroes the scratch Vector
// between calls.
int IdleIdea::Update(float /*DeltaTime*/)
{
    if (Object == nullptr)
        return 3;

    ThrustManager* const Thrust = &Handle->Thrust;
    Thrust->SetThrottle(0.0f, kThrottleModeCruise);
    Thrust->SetThrottle(0.0f, kThrottleModeEngine);
    Vector Zero;
    Zero.x = 0.0f;
    Zero.y = 0.0f;
    Zero.z = 0.0f;
    Thrust->SetAxisThrottle(Zero);
    Zero.x = 0.0f;
    Zero.y = 0.0f;
    Zero.z = 0.0f;
    Thrust->SetNudgeDirection(Zero);
    Thrust->SetStrafeDir(StrafeNone);
    Thrust->SetThrustersActive(false);
    return 0;
}

// ----------------------------------------------------------------------------
// FDirectionPicker -- the shared second base (+0x14..+0x33) of DodgeIdea and
// BreakAwayIdea; retail inlines this init in both ctors. bAlongWatchedHeading is set by each
// derived ctor.
// ----------------------------------------------------------------------------
FDirectionPicker::FDirectionPicker()
    : LastDirection(0)
    , WeightLeft(1.0f)
    , WeightRight(1.0f)
    , WeightUp(1.0f)
    , WeightDown(1.0f)
    , Watcher()
    , bAlongWatchedHeading(0)       // each derived ctor overwrites this with its own constant
    , Pad1d{}
{
}

// FUN_062d88e0 (RET 4). The receiver register is the Idea; +0x28 / +0x30 are this
// picker's Watcher / bAlongWatchedHeading.
void FDirectionPicker::SetWatchObject(void const* Object)
{
    // IObjRW -> Watchable.
    Watchable const* const Target =
        (Object != nullptr)
            ? reinterpret_cast<Watchable const*>(static_cast<unsigned char const*>(Object) + 8)
            : nullptr;
    Watcher.set(Target);
    bAlongWatchedHeading = 1;            // unconditional
}

// FUN_062d76b0.
void FDirectionPicker::SetWeights(float Left, float Right, float Up, float Down)
{
    WeightLeft = Left;
    WeightRight = Right;
    WeightUp = Up;
    WeightDown = Down;
}

// FUN_062d76d0. See common_aisteer.h for the declaration comment.
int GenericWeightedPick(int* State)
{
    // Local copies of the four weights, the current tag's zeroed.
    int const Tag = State[0];
    float const* const W = reinterpret_cast<float const*>(State + 1);
    float const W1 = (Tag == kDodgeDirLeft) ? 0.0f : W[0];
    float const W2 = (Tag == kDodgeDirRight) ? 0.0f : W[1];
    float const W3 = (Tag == kDodgeDirUp) ? 0.0f : W[2];
    float const W4 = (Tag == kDodgeDirDown) ? 0.0f : W[3];

    // Sum order W4+W3+W2+W1; DAT_063997d0 == 2^-15. The draw is never rounded.
    double const Draw = ((double)rand() * ((((double)W4 + W3) + W2) + W1)) * (1.0 / 32768.0);

    // Each test falls through on not-less or unordered, so a NaN draw ends at 4.
    // The running sums are rebuilt each time, also unrounded.
    int NewTag;
    if (Draw < W1)
        NewTag = kDodgeDirLeft;
    else if (Draw < (double)W2 + W1)
        NewTag = kDodgeDirRight;
    else if (Draw < ((double)W3 + W2) + W1)
        NewTag = kDodgeDirUp;
    else
        NewTag = kDodgeDirDown;

    State[0] = NewTag;
    return NewTag;
}
