// CBreakAwayIdea: the break-away manoeuvre; the ship breaks off its line by outrunning, sliding
// sideways or reversing, in a direction drawn from weighted choices.
//
// The class is declared in BreakAwayIdea.h. m_BreakStyle selects the manoeuvre and the
// DirectionPicker picks the direction; EvadeBehavior and BuzzBehavior embed it.
//
// Retail: Common.dll, class BreakAwayIdea.

#include "BreakAwayIdea.h"
#include "Port/BitCast.h"
#include "Common/AISteer.h"
#include "AI/Behavior.h"
#include "Common/Equip.h"
#include "Common/Csys.h"
#include "Common/IObjInspectImpl.h"
#include "Common/PathfindManager.h"
#include "Common/SystemManager.h"
#include "X86Math/X86Math.h"
#include "Math/X87Trig.h"

#include <cmath>
#include <cstring>
#include "AI/AISteerInternal.h"

// Helpers local to this file.
namespace
{
    // The four direction arms of CBreakAwayIdea::Update rotate each row of m_BreakFrame in
    // one component pair by +/-2*pi/3. Both outputs use the old values of both operands,
    // hence the locals. Cosine, sine and the products stay in double, as x87 keeps them;
    // only the two stores per row round to float.

    // DODGE_DIR_LEFT / DODGE_DIR_RIGHT: x' = x*cos - sin*z, z' = cos*z + x*sin.
    void RotateFrameRowsXZ(Matrix& m, double angle)
    {
        double const cos = X87Cos(angle);
        double const sin = X87Sin(angle);
        for (int row = 0; row < 3; ++row)
        {
            double const x = m.e[row][0];
            double const z = m.e[row][2];
            m.e[row][0] = (float)(x * cos - sin * z);
            m.e[row][2] = (float)(cos * z + x * sin);
        }
    }

    // DODGE_DIR_UP / DODGE_DIR_DOWN: y' = y*cos + sin*z, z' = cos*z - y*sin.
    void RotateFrameRowsYZ(Matrix& m, double angle)
    {
        double const cos = X87Cos(angle);
        double const sin = X87Sin(angle);
        for (int row = 0; row < 3; ++row)
        {
            double const y = m.e[row][1];
            double const z = m.e[row][2];
            m.e[row][1] = (float)(y * cos + sin * z);
            m.e[row][2] = (float)(cos * z - y * sin);
        }
    }
} // namespace

// ----------------------------------------------------------------------------
// CBreakAwayIdea
// ----------------------------------------------------------------------------

// Retail: 0x062d8970
CBreakAwayIdea::CBreakAwayIdea()
    : CBaseIdea()
    , m_Picker()
    , m_BreakStyle(BREAK_STYLE_OUTRUN)
    , m_BreakAwayRange(350.0f)
    , m_Flag3c(1)
    , m_Throttle(1.0f)
    , m_Flag44(0)
    , m_AttemptReverseElapsed(0.0f)
    , m_AttemptReverseTime(4.0f)
    , m_ReverseHoldElapsed(0.0f)
    , m_ReverseDistance(100.0f)
    , m_ReverseHoldTime(6.0f)
    , m_Reversing(0)
    , m_BreakFrame(0.0f, 0.0f, 0.0f,          // the original's constructor leaves it unset;
              0.0f, 0.0f, 0.0f,          // Update's first direction draw fills it before
              0.0f, 0.0f, 0.0f)          // any read.
    , m_IntervalElapsed(100000.0f)
    , m_IntervalTime(100000.0f)
    , m_AfterburnerDelay(0.0f)
    , m_AfterburnerElapsed(0.0f)
    , m_TurnThrottle(1.0f)
    , m_RollThrottle(1.0f)
{
    m_Picker.AlongWatchedHeading = 1;   // CDodgeIdea's picker starts with it clear
}

// Retail: 0x062d8a50
int CBreakAwayIdea::Update(float deltaTime)
{
    if (m_Object == nullptr)
    {
        return IDEA_RESULT_NO_TARGET;
    }

    // m_Handle and the ship's interface are read again at every use and never tested.
    IBehaviorManager* const manager = m_Context;

    // Zone probe: a zero return means "avoid, go this way instead" and takes over the whole
    // tick. The PathfindManager is not tested.
    Vector probeDir;
    if (manager->GetPathfind()->GetUserZoneApproachDirection(&probeDir) == 0)
    {
        Matrix frame;
        BuildOrientationBasis(frame, m_Handle->SelfTarget.Iface->GetTransform().rotation,
                              probeDir, nullptr);

        // A spread of pi/16.
        Matrix spread;
        BuildRandomSpreadFrame(spread, frame, 0.19634954f, 0.0f);

        float turnAngle = 0.0f;
        Vector axisThrottle = TurnHelper::GetAngularThrottle(
            m_Handle->SelfTarget.Iface->GetTransform().rotation, spread, &turnAngle);

        // Steer only when more than the spread, pi/16, is left to turn.
        Vector command{ 0.0f, 0.0f, 0.0f };
        if (turnAngle > 0.19634954f)
        {
            Vector const up = manager->GetShipUpDirection();
            ComputeBankedSteeringFrame(&m_Handle->SelfTarget, up, spread, axisThrottle, 1);
            command = axisThrottle;
        }
        // Otherwise the axis throttle is zero, not the unbanked throttle.

        m_Handle->Thrust.SetAxisThrottle(command);
        m_Handle->Thrust.SetThrottle(1.0f, THROTTLE_MODE_ENGINE);
        return IDEA_RESULT_RUNNING;
    }

    // Direction draw: the unrounded sum is compared, a new direction is drawn on >= (NaN
    // skips). Both members start at 100000.0f, so the first tick always draws; Commit
    // re-arms that.
    double const rerollClock = (double)deltaTime + m_IntervalElapsed;
    m_IntervalElapsed = (float)rerollClock;
    if (rerollClock >= m_IntervalTime)
    {
        // m_BreakFrame = a basis facing away from the ship's heading, with world up as the
        // hint. The ship's transform is read twice, as in the original.
        Vector const worldUp{ 0.0f, 1.0f, 0.0f };
        Vector backward;
        Vector const col2 = MatrixColumn2(m_Handle->SelfTarget.Iface->GetTransform().rotation);
        Vec3Assign(&backward, -col2.x, -col2.y, -col2.z);
        Matrix basis;
        BuildOrientationBasis(basis, m_Handle->SelfTarget.Iface->GetTransform().rotation,
                              backward, &worldUp);
        m_BreakFrame = basis;

        int const pick = GenericWeightedPick(m_Picker);
        switch (pick)
        {
        case DODGE_DIR_LEFT:
            RotateFrameRowsXZ(m_BreakFrame, 2.0943951023931953); // +2*pi/3
            break;
        case DODGE_DIR_RIGHT:
            RotateFrameRowsXZ(m_BreakFrame, -2.0943951023931953); // -2*pi/3
            break;
        case DODGE_DIR_UP:
            RotateFrameRowsYZ(m_BreakFrame, 2.0943951023931953);
            break;
        case DODGE_DIR_DOWN:
            RotateFrameRowsYZ(m_BreakFrame, -2.0943951023931953);
            break;
        default:
            break;
        }

        m_IntervalElapsed = 0.0f;
    }

    // Three styles; any other returns IDEA_RESULT_RUNNING.
    if (m_BreakStyle == BREAK_STYLE_REVERSE)
    {
        // NaN counts as not less.
        if (!(m_AttemptReverseElapsed < m_AttemptReverseTime))
        {
            m_AttemptReverseElapsed = 0.0f;
            m_ReverseHoldElapsed = 0.0f;
            m_Reversing = 0;
            return IDEA_RESULT_RUNNING;
        }

        int const clearance = EvaluateBreakAwayClearance();

        if (clearance == 0)
        {
            // Unrounded sum compared; not greater (or NaN) keeps waiting.
            double const waited = (double)deltaTime + m_ReverseHoldElapsed;
            m_ReverseHoldElapsed = (float)waited;
            if (!(waited > m_ReverseHoldTime))
            {
                return IDEA_RESULT_RUNNING;
            }
            m_ReverseHoldElapsed = 0.0f;
            return IDEA_RESULT_DONE;
        }
        if (clearance == 1)
        {
            m_AttemptReverseElapsed = 0.0f;
            m_ReverseHoldElapsed = 0.0f;
            return IDEA_RESULT_DONE;
        }
        if (clearance != 2)
        {
            return IDEA_RESULT_RUNNING;
        }

        m_Reversing = 0;
        m_AttemptReverseElapsed += deltaTime;
        return IDEA_RESULT_RUNNING;
    }

    if (m_BreakStyle == BREAK_STYLE_SIDEWAYS)
    {
        m_Handle->Thrust.SetThrottle(m_Throttle, THROTTLE_MODE_ENGINE);

        // The default aim is the reversed heading of m_Object, not of the ship's interface.
        Vector aim{ 0.0f, 0.0f, 0.0f };
        {
            Vector const col2 = MatrixColumn2(ObjInspectOf(m_Object)->GetTransform().rotation);
            aim.x = -col2.x;
            aim.y = -col2.y;
            aim.z = -col2.z;
        }

        // m_Picker.AlongWatchedHeading picks the sign: set (as the constructor leaves it)
        // negates the watched heading, clear (after SetWatchObject) keeps it.
        IObjRW* const watched = WatchedObject(m_Picker.Watcher);
        if (watched != nullptr)
        {
            Vector const col2 = MatrixColumn2(ObjInspectOf(watched)->GetTransform().rotation);
            if (m_Picker.AlongWatchedHeading != 0)
            {
                aim.x = -col2.x;
                aim.y = -col2.y;
                aim.z = -col2.z;
            }
            else
            {
                aim = col2;
            }
        }

        // Dot product summed x, z, y in double; compared against 0, NaN counts as not
        // greater.
        Vector ownerBack;
        {
            Vector const col2 = MatrixColumn2(m_Handle->SelfTarget.Iface->GetTransform().rotation);
            Vec3Assign(&ownerBack, -col2.x, -col2.y, -col2.z);
        }
        double const facing = ((double)ownerBack.x * aim.x + (double)ownerBack.z * aim.z)
                              + (double)ownerBack.y * aim.y;

        if (facing > 0.0)
        {
            // No angle out here, unlike the avoid path.
            Vector command = TurnHelper::GetAngularThrottle(
                m_Handle->SelfTarget.Iface->GetTransform().rotation, m_BreakFrame, nullptr);

            command.x *= m_TurnThrottle;
            command.y *= m_TurnThrottle;
            command.z *= m_TurnThrottle;

            Vector limited{ 0.0f, 0.0f, 0.0f };
            LimitAxisThrottleForTurn(limited, ObjInspectOf(m_Object), command, &m_BreakFrame,
                                     0.0f, 1.0f, true);
            command = limited;

            // Mode 0 here; the avoid path passes 1.
            Vector const up = manager->GetShipUpDirection();
            ComputeBankedSteeringFrame(&m_Handle->SelfTarget, up, m_BreakFrame, command, 0);

            m_Handle->Thrust.SetAxisThrottle(command);
            return IDEA_RESULT_RUNNING;
        }

        // No steering: drive forward at m_RollThrottle along the ship's frame.
        Vector drive = TransformVectorByMatrix(
            m_Handle->SelfTarget.Iface->GetTransform().rotation,
            Vector{ 0.0f, 0.0f, m_RollThrottle });
        m_Handle->Thrust.SetAxisThrottle(drive);

        // Unrounded sum compared; less or NaN skips.
        double const elapsed = (double)deltaTime + m_AfterburnerElapsed;
        m_AfterburnerElapsed = (float)elapsed;
        if (elapsed >= m_AfterburnerDelay)
        {
            m_Handle->Thrust.SetThrustersActive(true);
        }

        // Unlike the BREAK_STYLE_OUTRUN arm, this one does not test the watched object for
        // null before the range test, as in the original.
        IObjRW* const rangeTarget = WatchedObject(m_Picker.Watcher);
        if (IsWithinInterceptRangeOfIface(&m_Handle->SelfTarget, rangeTarget, m_BreakAwayRange))
        {
            return IDEA_RESULT_RUNNING;
        }
        return IDEA_RESULT_DONE;
    }

    if (m_BreakStyle != BREAK_STYLE_OUTRUN)
    {
        return IDEA_RESULT_RUNNING;
    }

    // BREAK_STYLE_OUTRUN: the same forward drive as the end of the sideways arm, plus the
    // null test of the watched object that arm lacks.
    Vector drive = TransformVectorByMatrix(
        m_Handle->SelfTarget.Iface->GetTransform().rotation,
        Vector{ 0.0f, 0.0f, m_RollThrottle });

    // The original reads the transform a second time and drops the result.
    (void)m_Handle->SelfTarget.Iface->GetTransform();

    m_Handle->Thrust.SetAxisThrottle(drive);
    m_Handle->Thrust.SetThrottle(m_Throttle, THROTTLE_MODE_ENGINE);

    // Unrounded sum compared; less or NaN skips.
    double const elapsed = (double)deltaTime + m_AfterburnerElapsed;
    m_AfterburnerElapsed = (float)elapsed;
    if (elapsed >= m_AfterburnerDelay)
    {
        m_Handle->Thrust.SetThrustersActive(true);
    }

    IObjRW* const rangeTarget = WatchedObject(m_Picker.Watcher);
    if (rangeTarget == nullptr)
    {
        return IDEA_RESULT_RUNNING;
    }
    if (IsWithinInterceptRangeOfIface(&m_Handle->SelfTarget, rangeTarget, m_BreakAwayRange))
    {
        return IDEA_RESULT_RUNNING;
    }
    return IDEA_RESULT_DONE;
}

// Returns 2 when nothing is watched or the ship is not (yet) placed to reverse, 1 when it is
// clear and the break-away ends, 0 while it reverses.
// Retail: 0x062d9220
int CBreakAwayIdea::EvaluateBreakAwayClearance()
{
    IObjRW* const watched = WatchedObject(m_Picker.Watcher);
    if (watched == nullptr)
    {
        return 2;
    }

    // Only tested while m_Reversing is clear. The cosine -0.9999f: the watched object is
    // almost exactly dead astern (a half-angle of about 179.2 degrees).
    bool nearlyAstern = false;
    if (m_Reversing == 0)
    {
        nearlyAstern = IsPointOutsideHeadingCone(ObjInspectOf(watched)->GetPosition(),
                                                  ObjInspectOf(m_Object),
                                                  BitCast<float>(0xbf7ff972));

        Vector const sync{ nearlyAstern ? 1.0f : 0.0f, 0.0f, 0.0f };
        m_Handle->Thrust.SetNudgeDirection(sync);   // m_Handle is not tested
    }

    // Always runs, m_Reversing or not.
    Vector zeroVector{ 0.0f, 0.0f, 0.0f };
    m_Handle->Thrust.SetAxisThrottle(zeroVector);

    // The double result stays unrounded until the compare below.
    double const clearance = GetInterceptClearanceOfIface(&m_Handle->SelfTarget, watched);

    if (m_Reversing == 0)
    {
        // NaN counts as not less.
        if (!(clearance < m_ReverseDistance))
        {
            m_Reversing = 0;
            return 2;
        }

        // The cosine -0.707f, a cone of about 135 degrees; not quite -sqrt(2)/2.
        bool const astern = IsPointOutsideHeadingCone(ObjInspectOf(watched)->GetPosition(),
                                                       ObjInspectOf(m_Object),
                                                       BitCast<float>(0xbf34fdf4));
        if (!astern || nearlyAstern)
        {
            m_Reversing = 0;
            return 2;
        }
    }
    // Once m_Reversing is set, the clearance is computed and not used.

    m_Reversing = 1;
    m_Handle->Thrust.SetThrottle(-1.0f, THROTTLE_MODE_ENGINE);

    // The watched object is read again rather than reused.
    IObjRW* const target = WatchedObject(m_Picker.Watcher);
    if (target == nullptr)
    {
        return 0;
    }

    // A cosine threshold of 0: the ship is past the target's beam.
    if (!IsAlignedAndOutsideHeadingCone(&m_Handle->SelfTarget, target, 0.0f))
    {
        return 0;
    }

    m_Reversing = 0;
    return 1;
}

// BaseWatcher::Set skips the store when the object is already watched.
// Retail: 0x062d9450
void CBreakAwayIdea::SetWatchObject(IObjRW const* object2)
{
    m_Picker.Watcher.Set(object2);
    m_Picker.AlongWatchedHeading = 0;
}

// Retail: 0x062d93e0
void CBreakAwayIdea::Commit()
{
    m_IntervalElapsed = 100000.0f;   // the constructor's value
    m_AfterburnerElapsed = 0.0f;

    Vector zeroVector{ 0.0f, 0.0f, 0.0f };
    m_Handle->Thrust.SetAxisThrottle(zeroVector);

    // Not on the player's own ship. Neither m_Handle nor the ship's interface is tested.
    if (!m_Handle->SelfTarget.Iface->IsPlayer())
    {
        m_Handle->Thrust.SetThrustersActive(false);
    }
}
