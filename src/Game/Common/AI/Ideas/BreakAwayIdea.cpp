// BreakAwayIdea: the break-away manoeuvre; the ship breaks off its line by outrunning, sliding
// sideways or reversing, in a direction drawn from weighted choices.
//
// The class is declared in BreakAwayIdea.h. m_BreakStyle selects the manoeuvre and the
// DirectionPicker base picks the direction; EvadeBehavior and BuzzBehavior embed it.
//
// Retail: Common.dll, class BreakAwayIdea.

#include "BreakAwayIdea.h"
#include "Port/BitCast.h"       // BitCast: float constants given by their bit pattern
#include "Common/AISteer.h"   // BearingAngleToPoint, GetIfacePositionOrZero
#include "AI/Behavior.h"
#include "Common/Equip.h"    // ThrustEquipType (IObjInspect::get_speed's 2nd argument)
#include "Common/Csys.h"      // Matrix / Transform
#include "Common/IObjInspectImpl.h"     // IObjInspect / IObjRW / IBehaviorManager / ObjRwFromWatchable
#include "Common/PathfindManager.h"  // PathfindManager (IBehaviorManager::Pathfind)
#include "Common/SystemManager.h" // SystemManager / ThrustManager (BaseIdea::Handle)
#include "X86Math/X86Math.h"          // CI3DMathEngine::TransformMatrix
#include "Math/X87Trig.h"         // retail's inline FSIN / FCOS

#include <cmath>
#include <cstring>
#include "AI/AISteerInternal.h"  // the free AI geometry functions

// Helpers local to this file.
namespace
{
    // BreakAwayIdea::Update's four switch arms (062d8c65/062d8caa/062d8ce9/062d8d28):
    // rotate each row of the +0x60 frame in one component pair by +/-2*pi/3
    // (DAT_063a0518 / DAT_063a0510). Both outputs use the original values of both
    // operands, hence the locals. Retail keeps FCOS/FSIN and all products on the x87
    // stack; only the two stores per row round to float, so the arithmetic is double.

    // caseD_1 / caseD_2: x' = x*Cos - Sin*z, z' = Cos*z + x*Sin.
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

    // caseD_3 / caseD_4: y' = y*Cos + Sin*z, z' = Cos*z - y*Sin.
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
// BreakAwayIdea -- BuzzBehavior::m_BreakAway.
// ----------------------------------------------------------------------------

// FUN_062d8970.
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
    , m_BreakFrame(0.0f, 0.0f, 0.0f,          // +0x60: not touched by retail's ctor (Update's
              0.0f, 0.0f, 0.0f,          // first reroll fills it before any read); zeroed
              0.0f, 0.0f, 0.0f)          // here as a port-only safety init.
    , m_IntervalElapsed(100000.0f)
    , m_IntervalTime(100000.0f)
    , m_AfterburnerDelay(0.0f)
    , m_AfterburnerElapsed(0.0f)
    , m_TurnThrottle(1.0f)
    , m_RollThrottle(1.0f)
{
    m_Picker.m_AlongWatchedHeading = 1;   // the one constant that differs from DodgeIdea
}

// Own vtable slot 1 -- LAB_062d8a50.
// Receiver settled by RTTI: slot 1 of BreakAwayIdea's vtable
// (.rdata:063a04fc) is its only xref. Context is the IBehaviorManager (used both as
// the Pathfind owner and as get_ship_up_direction's receiver).
//
// get_ship_up_direction is __thiscall void -> Vector, so the pushes that appear to
// precede it at 062d8b1c-062d8b2f are ComputeBankedSteeringFrame's args 5/4/3; this
// is why the call sites clean 0x14, not 0x18.
int CBreakAwayIdea::Update(float deltaTime)
{
    if (m_Object == nullptr)
    {
        return IDEA_RESULT_NO_TARGET;
    }

    // Handle, its Nav block, the +0x84 owner and Handle + 0x18 are re-derived at
    // every use by retail and never tested.
    IBehaviorManager* const manager = m_Context;

    // Volume probe: a zero return means "avoid, go this way instead" and takes over
    // the whole tick. Pathfind is unguarded.
    Vector probeDir;
    if (manager->GetPathfind()->GetUserZoneApproachDirection(&probeDir) == 0)
    {
        Matrix frame;
        BuildOrientationBasis(frame, m_Handle->m_SelfTarget.m_Iface->GetTransform().rotation,
                              probeDir, nullptr);

        // 0x3e490fdb == pi/16.
        Matrix spread;
        BuildRandomSpreadFrame(spread, frame, 0.19634954f, 0.0f);

        float turnAngle = 0.0f;
        Vector axisThrottle = TurnHelper::GetAngularThrottle(
            m_Handle->m_SelfTarget.m_Iface->GetTransform().rotation, spread, &turnAngle);

        // DAT_0639f534 == pi/16, the spread constant again.
        Vector command{ 0.0f, 0.0f, 0.0f };
        if (turnAngle > 0.19634954f)
        {
            Vector const up = manager->GetShipUpDirection();
            ComputeBankedSteeringFrame(&m_Handle->m_SelfTarget, up, spread, axisThrottle, 1);
            command = axisThrottle;
        }
        // else: retail passes a separate zero-filled slot, so the small-turn arm
        // commands a zero vector, not the unsteered throttle.

        m_Handle->m_Thrust.SetAxisThrottle(command);
        m_Handle->m_Thrust.SetThrottle(1.0f, THROTTLE_MODE_ENGINE);
        return IDEA_RESULT_RUNNING;
    }

    // Reroll timer: the unrounded sum is compared, reroll runs on >= (unordered
    // skips). Both fields start at 100000.0f so the first tick always rerolls;
    // Commit() re-arms that.
    double const rerollClock = (double)deltaTime + m_IntervalElapsed;
    m_IntervalElapsed = (float)rerollClock;
    if (rerollClock >= m_IntervalTime)
    {
        // m_BreakFrame = look-at basis opposite the owner's heading, world up as hint.
        // Retail fetches get_transform() twice.
        Vector const worldUp{ 0.0f, 1.0f, 0.0f };
        Vector backward;
        Vector const col2 = MatrixColumn2(m_Handle->m_SelfTarget.m_Iface->GetTransform().rotation);
        Vec3Assign(&backward, -col2.x, -col2.y, -col2.z);
        Matrix basis;
        BuildOrientationBasis(basis, m_Handle->m_SelfTarget.m_Iface->GetTransform().rotation,
                              backward, &worldUp);
        m_BreakFrame = basis;

        // FUN_062d76d0 on the picker.
        int const pick = GenericWeightedPick(m_Picker);
        switch (pick)
        {
        case DODGE_DIR_LEFT:
            RotateFrameRowsXZ(m_BreakFrame, 2.0943951023931953); // DAT_063a0518, +2*pi/3
            break;
        case DODGE_DIR_RIGHT:
            RotateFrameRowsXZ(m_BreakFrame, -2.0943951023931953); // DAT_063a0510, -2*pi/3
            break;
        case DODGE_DIR_UP:
            RotateFrameRowsYZ(m_BreakFrame, 2.0943951023931953); // DAT_063a0518
            break;
        case DODGE_DIR_DOWN:
            RotateFrameRowsYZ(m_BreakFrame, -2.0943951023931953); // DAT_063a0510
            break;
        default:
            break;
        }

        m_IntervalElapsed = 0.0f;
    }

    // Three modes; anything else returns 0.
    if (m_BreakStyle == BREAK_STYLE_REVERSE)
    {
        // Unordered counts as not-less.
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
            // Unrounded sum compared; not-greater (or unordered) keeps waiting.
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
        m_Handle->m_Thrust.SetThrottle(m_Throttle, THROTTLE_MODE_ENGINE);

        // Default aim is the reversed heading of this->Object, not of the nav
        // block's owner.
        Vector aim{ 0.0f, 0.0f, 0.0f };
        {
            Vector const col2 = MatrixColumn2(ObjInspectOf(m_Object)->GetTransform().rotation);
            aim.x = -col2.x;
            aim.y = -col2.y;
            aim.z = -col2.z;
        }

        // Retail's second watcher test (`- 8 == 0`) can only fire on raw value 8
        // and is folded into the null check. Picker.m_AlongWatchedHeading picks the sign:
        // BreakAwayIdea's ctor sets it to 1 (negate), DodgeIdea's to 0.
        IObjRW* const watched = WatchedObject(m_Picker.m_Watcher);
        if (watched != nullptr)
        {
            Vector const col2 = MatrixColumn2(ObjInspectOf(watched)->GetTransform().rotation);
            if (m_Picker.m_AlongWatchedHeading != 0)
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

        // Dot product accumulated x, z, y in double; compared against
        // DAT_06399408 (0.0f), unordered counts as not-greater.
        Vector ownerBack;
        {
            Vector const col2 = MatrixColumn2(m_Handle->m_SelfTarget.m_Iface->GetTransform().rotation);
            Vec3Assign(&ownerBack, -col2.x, -col2.y, -col2.z);
        }
        double const facing = ((double)ownerBack.x * aim.x + (double)ownerBack.z * aim.z)
                              + (double)ownerBack.y * aim.y;

        if (facing > 0.0)
        {
            // Null OutAngle here, unlike the avoid path.
            Vector command = TurnHelper::GetAngularThrottle(
                m_Handle->m_SelfTarget.m_Iface->GetTransform().rotation, m_BreakFrame, nullptr);

            command.x *= m_TurnThrottle;
            command.y *= m_TurnThrottle;
            command.z *= m_TurnThrottle;

            Vector limited{ 0.0f, 0.0f, 0.0f };
            LimitAxisThrottleForTurn(limited, ObjInspectOf(m_Object), command, &m_BreakFrame,
                                     0.0f, 1.0f, true);
            command = limited;

            // Mode 0 here; the avoid path passes 1.
            Vector const up = manager->GetShipUpDirection();
            ComputeBankedSteeringFrame(&m_Handle->m_SelfTarget, up, m_BreakFrame, command, 0);

            m_Handle->m_Thrust.SetAxisThrottle(command);
            return IDEA_RESULT_RUNNING;
        }

        // No steering: drive forward at m_RollThrottle along the owner's frame.
        Vector drive = TransformVectorByMatrix(
            m_Handle->m_SelfTarget.m_Iface->GetTransform().rotation,
            Vector{ 0.0f, 0.0f, m_RollThrottle });
        m_Handle->m_Thrust.SetAxisThrottle(drive);

        // Unrounded sum compared; strictly-less or unordered skips.
        double const elapsed = (double)deltaTime + m_AfterburnerElapsed;
        m_AfterburnerElapsed = (float)elapsed;
        if (elapsed >= m_AfterburnerDelay)
        {
            m_Handle->m_Thrust.SetThrustersActive(true);
        }

        // Retail quirk: this arm does not null-check the watcher before the range
        // test, unlike the m_BreakStyle == 0 arm.
        IObjRW* const rangeTarget = WatchedObject(m_Picker.m_Watcher);
        if (IsWithinInterceptRangeOfIface(&m_Handle->m_SelfTarget, rangeTarget, m_BreakAwayRange))
        {
            return IDEA_RESULT_RUNNING;
        }
        return IDEA_RESULT_DONE;
    }

    if (m_BreakStyle != BREAK_STYLE_OUTRUN)
    {
        return IDEA_RESULT_RUNNING;
    }

    // m_BreakStyle == 0: same "drive forward" shape as the tail above, plus a
    // watcher null check the other arm lacks.
    Vector drive = TransformVectorByMatrix(
        m_Handle->m_SelfTarget.m_Iface->GetTransform().rotation,
        Vector{ 0.0f, 0.0f, m_RollThrottle });

    // Retail fetches get_transform() a second time and discards the result; kept.
    (void)m_Handle->m_SelfTarget.m_Iface->GetTransform();

    m_Handle->m_Thrust.SetAxisThrottle(drive);
    m_Handle->m_Thrust.SetThrottle(m_Throttle, THROTTLE_MODE_ENGINE);

    // Unrounded sum compared; strictly-less or unordered skips.
    double const elapsed = (double)deltaTime + m_AfterburnerElapsed;
    m_AfterburnerElapsed = (float)elapsed;
    if (elapsed >= m_AfterburnerDelay)
    {
        m_Handle->m_Thrust.SetThrustersActive(true);
    }

    // Retail re-tests the watcher a third time with a second, unreachable call
    // setup (062d91f2); only the first is reachable.
    IObjRW* const rangeTarget = WatchedObject(m_Picker.m_Watcher);
    if (rangeTarget == nullptr)
    {
        return IDEA_RESULT_RUNNING;
    }
    if (IsWithinInterceptRangeOfIface(&m_Handle->m_SelfTarget, rangeTarget, m_BreakAwayRange))
    {
        return IDEA_RESULT_RUNNING;
    }
    return IDEA_RESULT_DONE;
}

// FUN_062d9220. Only caller is BreakAwayIdea::Update (.text:062d8d9d, ECX = this);
// see the declaration in BreakAwayIdea.h.
// Returns 2 = nothing usable to break away from (or geometry does not qualify yet),
// 1 = clear, stop breaking away, 0 = still running.
int CBreakAwayIdea::EvaluateBreakAwayClearance()
{
    // Retail's second downcast test can only fire on the raw value 8.
    IObjRW* const watched = WatchedObject(m_Picker.m_Watcher);
    if (watched == nullptr)
    {
        return 2;
    }

    // Only evaluated while m_Reversing is clear. 0xbf7ff972 == -0.9999f: the watched
    // object is almost exactly dead astern (~179.2 degree half-angle).
    bool nearlyAstern = false;
    if (m_Reversing == 0)
    {
        nearlyAstern = IsPointOutsideHeadingCone(ObjInspectOf(watched)->GetPosition(),
                                                  ObjInspectOf(m_Object),
                                                  BitCast<float>(0xbf7ff972));

        Vector const sync{ nearlyAstern ? 1.0f : 0.0f, 0.0f, 0.0f };
        m_Handle->m_Thrust.SetNudgeDirection(sync);   // Handle+0x18 untested
    }

    // Always runs, m_Reversing or not.
    Vector zeroVector{ 0.0f, 0.0f, 0.0f };
    m_Handle->m_Thrust.SetAxisThrottle(zeroVector);

    // The ST0 return stays unrounded until the compare below.
    double const clearance = GetInterceptClearanceOfIface(&m_Handle->m_SelfTarget, watched);

    if (m_Reversing == 0)
    {
        // Unordered counts as not-less.
        if (!(clearance < m_ReverseDistance))
        {
            m_Reversing = 0;
            return 2;
        }

        // 0xbf34fdf4 == -0.707f, a ~135-degree cone; not quite -sqrt(2)/2
        // (0xbf3504f3).
        bool const astern = IsPointOutsideHeadingCone(ObjInspectOf(watched)->GetPosition(),
                                                       ObjInspectOf(m_Object),
                                                       BitCast<float>(0xbf34fdf4));
        if (!astern || nearlyAstern)
        {
            m_Reversing = 0;
            return 2;
        }
    }
    // else: once m_Reversing is latched, retail computes the clearance and discards it.

    m_Reversing = 1;
    m_Handle->m_Thrust.SetThrottle(-1.0f, THROTTLE_MODE_ENGINE);

    // Retail re-reads the watcher rather than reusing the value.
    IObjRW* const target = WatchedObject(m_Picker.m_Watcher);
    if (target == nullptr)
    {
        return 0;
    }

    // FUN_062e5190; a 0.0f cosine threshold: "we are past the target's beam".
    if (!IsAlignedAndOutsideHeadingCone(&m_Handle->m_SelfTarget, target, 0.0f))
    {
        return 0;
    }

    m_Reversing = 0;
    return 1;
}

// FUN_062d9450, __thiscall RET 4. Receiver is BreakAwayIdea (.text:062c6c8e
// `LEA EDI,[ESI+0x258]`); see the declaration in BreakAwayIdea.h.
// BaseWatcher::set() is the `if (Target != Watched)` dedup retail open-codes at
// 062d9465, so it stands in for the protected set_pointer().
void CBreakAwayIdea::SetWatchObject(IObjRW const* object2)
{
    m_Picker.m_Watcher.Set(object2);
    m_Picker.m_AlongWatchedHeading = 0;           // unconditional
}

// Own vtable slot 4 -- LAB_062d93e0.
void CBreakAwayIdea::Commit()
{
    m_IntervalElapsed = 100000.0f;   // restores the ctor default
    m_AfterburnerElapsed = 0.0f;

    Vector zeroVector{ 0.0f, 0.0f, 0.0f };
    m_Handle->m_Thrust.SetAxisThrottle(zeroVector);

    // Suppressed on the player's own ship. Neither Handle nor the +0x84 pointer is
    // tested.
    if (!m_Handle->m_SelfTarget.m_Iface->IsPlayer())
    {
        m_Handle->m_Thrust.SetThrustersActive(false);
    }
}
