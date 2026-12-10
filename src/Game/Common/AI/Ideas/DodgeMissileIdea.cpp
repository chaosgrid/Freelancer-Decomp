// CDodgeMissileIdea: dodges one incoming missile, steering perpendicular to the line to it.
//
// The class is declared in DodgeMissileIdea.h. CEvadeBehavior embeds it and feeds it the
// missile it is watching.
//
// Retail: Common.dll, class DodgeMissileIdea.

#include "DodgeMissileIdea.h"
#include "Common/AISteer.h"
#include "AI/Behavior.h"
#include "Common/Equip.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/PathfindManager.h"
#include "Common/SystemManager.h"
#include "X86Math/X86Math.h"

#include <cmath>
#include <cstring>
#include "AI/AISteerInternal.h"

// Helpers local to this file.
namespace
{
    // The two cross products of CDodgeMissileIdea::Update: dir x axis in double, one float
    // rounding per component.
    Vector DodgeCross(Vector const& dir, Vector const& axis)
    {
        Vector result;
        result.x = (float)((double)dir.y * axis.z - (double)axis.y * dir.z);
        result.y = (float)((double)dir.z * axis.x - (double)axis.z * dir.x);
        result.z = (float)((double)axis.y * dir.x - (double)dir.y * axis.x);
        return result;
    }
} // namespace

// ----------------------------------------------------------------------------
// CDodgeMissileIdea
// ----------------------------------------------------------------------------
// The head-on gate compares against float 0.7f widened to double, not double 0.7. Its two
// uses point opposite ways: the slide continues only on strictly greater, and the break takes
// the up column on |dot| >= 0.7f or NaN and the forward column on strictly less.
// ----------------------------------------------------------------------------

// m_Context and m_Mode, which the original's constructor leaves unset, start at zero here.
// Retail: 0x062d94b0
CDodgeMissileIdea::CDodgeMissileIdea()
    : CBaseIdea()
    , m_MissileWatcher()
    , m_Mode(DODGE_MISSILE_AFTERBURN)
{
}

// Retail: 0x062d94f0
int CDodgeMissileIdea::Update(float /*deltaTime*/)
{
    if (m_Object == nullptr)
    {
        return IDEA_RESULT_NO_TARGET;
    }

    IObjRW* const missile = WatchedObject(m_MissileWatcher);
    if (missile == nullptr)
    {
        return IDEA_RESULT_DONE;
    }

    // m_Context, its PathfindManager, m_Handle and the ship's interface are used without a
    // test.
    IBehaviorManager* const manager = m_Context;
    AITarget* const nav = &m_Handle->SelfTarget;
    AITarget* const navTarget = nav;
    IObjInspect const* const owner = nav->Iface;
    ThrustManager* const thrust = &m_Handle->Thrust;

    // pi/16: the spread angle and the least turn the probe arm steers for.
    float const spreadAngle = 0.19634954f;
    // Float 0.7f widened to double.
    double const headOnCosine = (double)0.7f;

    // Zone probe: a zero return means "avoid, go this way instead" and takes over the whole
    // tick, as in CBreakAwayIdea::Update.
    Vector probeDir;
    if (manager->GetPathfind()->GetUserZoneApproachDirection(&probeDir) == 0)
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
        // Otherwise the axis throttle is zero, not the unbanked throttle.

        // Unlike the mode tail, no SetThrustersActive here.
        thrust->SetAxisThrottle(command);
        thrust->SetThrottle(1.0f, THROTTLE_MODE_ENGINE);
        return IDEA_RESULT_RUNNING;
    }

    // The modes; any other value returns IDEA_RESULT_RUNNING.
    Vector command{ 0.0f, 0.0f, 0.0f };

    if (m_Mode == DODGE_MISSILE_SLIDE)
    {
        // Nudge sideways; never touches the throttle and returns on its own.

        navTarget->RefreshPos();

        Vector const& missilePos = missile->GetPosition();
        Vector delta{ missilePos.x - navTarget->CachedPos.x,
                      missilePos.y - navTarget->CachedPos.y,
                      missilePos.z - navTarget->CachedPos.z };

        Vector dir{ 0.0f, 0.0f, 0.0f };
        VecNormalize3(&delta, &dir);

        // Summed z, y, x in double, in the original's order, since the rounding depends on
        // it.
        Matrix const& rot = owner->GetTransform().rotation;
        Vector const fwd = MatrixColumn2(rot);
        double const headOnDot = (double)dir.z * fwd.z
                               + (double)dir.y * fwd.y
                               + (double)dir.x * fwd.x;
        if (!(std::fabs(headOnDot) > headOnCosine))
        {
            return IDEA_RESULT_RUNNING;
        }

        // Up is column 1 of the transform read again, as in the original.
        Matrix const& rot2 = owner->GetTransform().rotation;
        Vector const up{ rot2.e[0][1], rot2.e[1][1], rot2.e[2][1] };
        Vector const cross = DodgeCross(dir, up);

        Vector sideways;
        VecNormalize3(&cross, &sideways);

        thrust->SetNudgeDirection(sideways);
        return IDEA_RESULT_RUNNING;
    }

    if (m_Mode == DODGE_MISSILE_BREAK)
    {
        // The real dodge: fly a frame along the perpendicular escape direction.
        navTarget->RefreshPos();

        Vector const& missilePos = missile->GetPosition();
        Vector delta{ missilePos.x - navTarget->CachedPos.x,
                      missilePos.y - navTarget->CachedPos.y,
                      missilePos.z - navTarget->CachedPos.z };

        Vector dir{ 0.0f, 0.0f, 0.0f };
        VecNormalize3(&delta, &dir);

        // The same dot as the slide, gated the other way (see the section comment).
        Matrix const& rot = owner->GetTransform().rotation;
        Vector const fwd = MatrixColumn2(rot);
        double const headOnDot = (double)dir.z * fwd.z
                               + (double)dir.y * fwd.y
                               + (double)dir.x * fwd.x;

        // |dot| >= 0.7f or NaN: the up column; strictly less: the forward column. Both read
        // the transform again.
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

        // upHint and the reference matrix read the transform a third and a fourth time.
        Matrix const& rot3 = owner->GetTransform().rotation;
        Vector const upHint{ rot3.e[0][1], rot3.e[1][1], rot3.e[2][1] };
        Matrix basis;
        BuildOrientationBasis(basis, owner->GetTransform().rotation, escape, &upHint);

        // No angle out and no angle gate, unlike the probe arm: banked steering always
        // runs.
        Vector throttle = TurnHelper::GetAngularThrottle(owner->GetTransform().rotation,
                                                           basis, nullptr);

        Vector const up = manager->GetShipUpDirection();
        ComputeBankedSteeringFrame(nav, up, basis, throttle, 1);
        command = throttle;
    }
    else if (m_Mode != DODGE_MISSILE_AFTERBURN)
    {
        return IDEA_RESULT_RUNNING;
    }
    // DODGE_MISSILE_AFTERBURN: a zero command into the shared tail.

    // Shared by DODGE_MISSILE_AFTERBURN and DODGE_MISSILE_BREAK, so both switch the
    // thrusters on.
    thrust->SetAxisThrottle(command);
    thrust->SetThrottle(1.0f, THROTTLE_MODE_ENGINE);
    thrust->SetThrustersActive(true);
    return IDEA_RESULT_RUNNING;
}

// Retail: 0x062d9ae0
void CDodgeMissileIdea::SetWatchObject(IObjRW const* object)
{
    m_MissileWatcher.Set(object);
}

// The zero vector is cleared again before the second call, as in the original. m_Handle is
// not tested.
// Retail: 0x062d9a70
void CDodgeMissileIdea::Commit()
{
    Vector zeroVector{ 0.0f, 0.0f, 0.0f };
    m_Handle->Thrust.SetNudgeDirection(zeroVector);
    zeroVector.x = 0.0f;
    zeroVector.y = 0.0f;
    zeroVector.z = 0.0f;
    m_Handle->Thrust.SetAxisThrottle(zeroVector);
    m_Handle->Thrust.SetThrustersActive(false);
}
