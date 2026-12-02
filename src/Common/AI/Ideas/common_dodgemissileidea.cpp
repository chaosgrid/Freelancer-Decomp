// DodgeMissileIdea: dodges one incoming missile, steering perpendicular to the line to it.
//
// The class is declared in common_idea.h. EvadeBehavior embeds it and feeds it the missile it is
// watching.
//
// Retail: Common.dll, class DodgeMissileIdea.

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
#include <cstring>
#include "AI/AISteerInternal.h"  // the free AI geometry functions

using namespace CmnIdea;

namespace
{
    // DodgeMissileIdea::Update's two inline cross products (062d975d, 062d98cf):
    // Dir x Axis in double, one float rounding per component.
    Vector DodgeCross(Vector const& dir, Vector const& axis)
    {
        Vector result;
        result.x = (float)((double)dir.y * axis.z - (double)axis.y * dir.z);
        result.y = (float)((double)dir.z * axis.x - (double)axis.z * dir.x);
        result.z = (float)((double)axis.y * dir.x - (double)dir.y * axis.x);
        return result;
    }
}

// ----------------------------------------------------------------------------
// DodgeMissileIdea -- see common_idea.h for the RTTI walk and size proof.
// ----------------------------------------------------------------------------
// DAT_063a0540 is the qword 0x3FE6666660000000: float 0.7f widened to double, not
// double 0.7 (MSVC's `fabs(<float expr>) > 0.7f`). The two gates against it point
// opposite ways: 062d9728 continues only on strictly-greater, 062d9881's JP arm
// (|dot| >= 0.7f or unordered) picks the UP column and the strictly-less
// fall-through picks FORWARD.
// ----------------------------------------------------------------------------

// Ctor FUN_062d94b0. Retail writes only +0x04, +0x08, +0x10 (byte), +0x14, +0x18
// and the vtable; Context (+0x0c) and m_Mode1c (+0x1c) are zeroed here as a
// port-only safety init (see the header).
CDodgeMissileIdea::CDodgeMissileIdea()
    : CBaseIdea()
    , m_MissileWatcher()
    , m_Mode1c(DODGE_MISSILE_AFTERBURN)           // not written by retail's ctor
{
}

// Own vtable slot 1 -- LAB_062d94f0.
int CDodgeMissileIdea::Update(float /*m_DeltaTime*/)
{
    // m_DeltaTime is unused by retail (RET 4, slot never read).
    if (m_Object == nullptr)
    {
        return 3;
    }

    // Retail's second downcast test can only fire on the raw value 8.
    IObjRW* const missile = WatchedObjectOf(m_MissileWatcher);
    if (missile == nullptr)
    {
        return 1;
    }

    // Context is the IBehaviorManager; Context+0xc, Handle, Handle+0x14fc, its +0x84
    // owner and Handle+0x18 are all used by retail without a test.
    IBehaviorManager* const manager = m_Context;
    AITarget* const nav = &m_Handle->m_SelfTarget;
    AITarget* const navTarget = nav;
    IObjInspect const* const owner = nav->m_Iface;
    ThrustManager* const thrust = &m_Handle->m_Thrust;

    // DAT_0639f534 == 0x3e490fdb == pi/16, also the spread angle.
    float const spreadAngle = 0.19634954f;
    // DAT_063a0540: float 0.7f widened to double.
    double const headOnCosine = (double)0.7f;

    // Volume probe: a zero return means "avoid, go this way instead" and takes
    // over the whole tick; same shape as BreakAwayIdea::Update's probe arm.
    Vector probeDir;
    if (manager->m_Pathfind->GetUserZoneApproachDirection(&probeDir) == 0)
    {
        Matrix frame;
        BuildOrientationBasis(frame, owner->GetTransform().rotation, probeDir, nullptr);

        Matrix spread;
        BuildRandomSpreadFrame(spread, frame, spreadAngle, 0.0f);

        float turnAngle = 0.0f;
        Vector throttle = TurnHelper::GetAngularThrottle(owner->GetTransform().rotation,
                                                           spread, &turnAngle);

        Vector command{ 0.0f, 0.0f, 0.0f };
        if (turnAngle > spreadAngle)
        {
            Vector const up = manager->GetShipUpDirection();
            ComputeBankedSteeringFrame(nav, up, spread, throttle, 1);
            command = throttle;
        }
        // else: retail passes a separate zero-filled slot, so the small-turn arm
        // commands a zero vector, not the unsteered throttle.

        // Unlike the mode ladder's tail, no SetThrustersActive here.
        thrust->SetAxisThrottle(command);
        thrust->SetThrottle(1.0f, THROTTLE_MODE_ENGINE);
        return 0;
    }

    // Mode ladder; values other than 0/1/2 return 0.
    Vector command{ 0.0f, 0.0f, 0.0f };

    if (m_Mode1c == DODGE_MISSILE_SLIDE)
    {
        // Nudge sideways; never touches the throttle and returns on its own.

        // Retail inlines AITarget::RefreshPos (FUN_062c47c0) here; mode 1 calls it
        // out of line.
        navTarget->RefreshPos();

        Vector const& missilePos = missile->GetPosition();
        Vector delta{ missilePos.x - navTarget->m_CachedPos.x,
                      missilePos.y - navTarget->m_CachedPos.y,
                      missilePos.z - navTarget->m_CachedPos.z };

        Vector dir{ 0.0f, 0.0f, 0.0f };
        VecNormalize3(&delta, &dir);

        // Retail accumulates z, y, x; kept in that order (x87 addition is not
        // associative).
        Matrix const& rot = owner->GetTransform().rotation;
        Vector const fwd = MatrixColumn2(rot);
        double const headOnDot = (double)dir.z * fwd.z
                               + (double)dir.y * fwd.y
                               + (double)dir.x * fwd.x;
        if (!(std::fabs(headOnDot) > headOnCosine))
        {
            return 0;
        }

        // Up is column 1 of a re-fetched get_transform (retail does not reuse the
        // matrix it just read).
        Matrix const& rot2 = owner->GetTransform().rotation;
        Vector const up{ rot2.e[0][1], rot2.e[1][1], rot2.e[2][1] };
        Vector const cross = DodgeCross(dir, up);

        Vector sideways;
        VecNormalize3(&cross, &sideways);

        thrust->SetNudgeDirection(sideways);
        return 0;
    }

    if (m_Mode1c == DODGE_MISSILE_BREAK)
    {
        // The real dodge: fly a frame along the perpendicular escape direction.
        navTarget->RefreshPos();

        Vector const& missilePos = missile->GetPosition();
        Vector delta{ missilePos.x - navTarget->m_CachedPos.x,
                      missilePos.y - navTarget->m_CachedPos.y,
                      missilePos.z - navTarget->m_CachedPos.z };

        Vector dir{ 0.0f, 0.0f, 0.0f };
        VecNormalize3(&delta, &dir);

        // Same dot as mode 2, gated the other way (see the section comment).
        Matrix const& rot = owner->GetTransform().rotation;
        Vector const fwd = MatrixColumn2(rot);
        double const headOnDot = (double)dir.z * fwd.z
                               + (double)dir.y * fwd.y
                               + (double)dir.x * fwd.x;

        // |dot| >= 0.7f or unordered: UP column; strictly-less: FORWARD column.
        // Both re-fetch get_transform.
        Matrix const& rot2 = owner->GetTransform().rotation;
        Vector axis{ 0.0f, 0.0f, 0.0f };
        if (!(std::fabs(headOnDot) < headOnCosine))
        {
            axis.x = rot2.e[0][1];
            axis.y = rot2.e[1][1];
            axis.z = rot2.e[2][1];
        }
        else
        {
            axis.x = rot2.e[0][2];
            axis.y = rot2.e[1][2];
            axis.z = rot2.e[2][2];
        }

        Vector const cross = DodgeCross(dir, axis);

        Vector escape;
        VecNormalize3(&cross, &escape);

        // UpHint and the reference matrix are third and fourth get_transform fetches.
        Matrix const& rot3 = owner->GetTransform().rotation;
        Vector const upHint{ rot3.e[0][1], rot3.e[1][1], rot3.e[2][1] };
        Matrix basis;
        BuildOrientationBasis(basis, owner->GetTransform().rotation, escape, &upHint);

        // Null OutAngle and no angle gate, unlike the probe arm: banked steering
        // always runs.
        Vector throttle = TurnHelper::GetAngularThrottle(owner->GetTransform().rotation,
                                                           basis, nullptr);

        Vector const up = manager->GetShipUpDirection();
        ComputeBankedSteeringFrame(nav, up, basis, throttle, 1);
        command = throttle;
    }
    else if (m_Mode1c != DODGE_MISSILE_AFTERBURN)
    {
        return 0;
    }
    // else m_Mode1c == 0: zero command into the shared tail.

    // Shared by modes 0 and 1, so SetThrustersActive(true) fires on both.
    thrust->SetAxisThrottle(command);
    thrust->SetThrottle(1.0f, THROTTLE_MODE_ENGINE);
    thrust->SetThrustersActive(true);
    return 0;
}

// FUN_062d9ae0 (RET 4): IObjRW -> Watchable +8 with a null arm, then
// BaseWatcher::set on m_MissileWatcher (+0x14).
void CDodgeMissileIdea::SetWatchObject(void const* object)
{
    CWatchable const* const target =
        (object != nullptr)
            ? reinterpret_cast<CWatchable const*>(static_cast<unsigned char const*>(object) + 8)
            : nullptr;
    m_MissileWatcher.Set(target);
}

// Own vtable slot 4 -- LAB_062d9a70. Stand down: zero nudge and axis throttle,
// thrusters off. Retail re-zeroes the stack scratch before each call; Handle +
// 0x18 is recomputed per call and never tested.
void CDodgeMissileIdea::Commit()
{
    Vector zeroVector{ 0.0f, 0.0f, 0.0f };
    m_Handle->m_Thrust.SetNudgeDirection(zeroVector);
    zeroVector.x = 0.0f;
    zeroVector.y = 0.0f;
    zeroVector.z = 0.0f;
    m_Handle->m_Thrust.SetAxisThrottle(zeroVector);
    m_Handle->m_Thrust.SetThrustersActive(false);
}
