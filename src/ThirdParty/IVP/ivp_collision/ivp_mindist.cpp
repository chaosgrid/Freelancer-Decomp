// IVP_Ledge_Mindist and IVP_Mindist_Base: the mindist constructors and destructor, the narrow-phase
// solve and its dispatch, RescheduleCollisionEvent and UpdatePerTick, the IVP_Synapse_Real hull
// events and init_mindist.
//
// IVP_Mindist_Manager's members are in ivp_mindist_manager.cpp, IVP_Complex_Mindist in
// ivp_complex_mindist.cpp, the contact frame in ivp_contact_frame.cpp and the friction system's
// pair-record chain in ivp_listmanager_topology.cpp.
//
// Retail: Common.dll (Ipion physics), IVP_Ledge_Mindist, IVP_Mindist_Base.

#include "ivp_mindist.h"
#include "ivp_mindist_internal.h"
#include "../ivp_physics/ivp_environment.h"
#include "../ivp_physics/ivp_ov_element.h"
#include "../ivp_physics/ivp_material.h"
#include "ivp_listmanager_topology.h"
#include "../ivp_utility/ivp_core_trap.h"
#include "../ivp_utility/ivp_signed_byte.h"
#include "Common/PhySys.h"
#include "ivp_ledge_sweep_solver.h" // the collision-time estimator dispatch layer and its drivers
#include "ivp_mindist_create.h"
#include "IVP/ivp_phantom.h"
#include "ivp_mindist_minimize.h"
#include "ivp_compact_ledge_solver.h"
#include "../ivp_physics/ivp_impact.h"
#include "ivp_compact_surface.h"
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <cassert>
#include <new>
#include <type_traits>


// ---------------------------------------------------------------------------
// The global mindist tolerance block
// ---------------------------------------------------------------------------
// One object, G_IVP_MindistSettings (ivp_mindist_settings.h), built at DLL load.
#include "../ivp_physics/ivp_mindist_settings.h"

// Helpers local to this file.
namespace
{
    // The tolerance ramp entry at Index; the index is not clamped, as in the
    // original (<= 0x3f, see IVP_MindistSettingsRamp).
    float IVP_ToleranceRamp(uint32_t Index) { return IVP_MindistSettingsRamp(Index); }
    float IVP_ToleranceBase() { return G_IVP_MindistSettings.real_coll_dist; }
    float IVP_ToleranceMinRate() { return G_IVP_MindistSettings.speed_after_keeper_dist; }
    float IVP_ToleranceBias() { return G_IVP_MindistSettings.mindist_change_force_dist; }
    float IVP_ToleranceEpsScale() { return G_IVP_MindistSettings.EventNudgeEpsScale; }

    // Read and written only by RescheduleCollisionEvent, as a plain int counter.
    int32_t& IVP_ToleranceRecomputeCounter()
    {
        return G_IVP_MindistSettings.ToleranceDecayCounter;
    }
} // namespace

// ---------------------------------------------------------------------------
// IVP_Ledge_Mindist::do_impact (the library's IVP_Mindist::do_impact).
// Revives both objects, brackets the impact (IVP_Mindist_Do_Impact) with the
// short-term arena's State word and its reset, and recalcs the interpolated
// frame of each moving, unpinned core. The movement test reads the low byte
// of MovementState as signed.
// ---------------------------------------------------------------------------
// Retail: 0x06358cb0
void IVP_Ledge_Mindist::do_impact()
{
    IVP_Real_Object* const ObjA = synapse[0].l_obj;
    IVP_Real_Object* const ObjB = synapse[1].l_obj;
    IVP_Environment* const Env = ObjA->environment;

    ObjA->ReviveFrictionCoreIfSleeping();
    ObjB->ReviveFrictionCoreIfSleeping();

    ++Env->sim_unit_mem->State;

    if (int8_t(ObjA->core->MovementState & 0xff) < IVP_MT_NOT_SIM && (ObjA->core->Flags & IVP_CORE_PINNED) == 0)
        ObjA->core->recalc_interpolated_frame();
    if (int8_t(ObjB->core->MovementState & 0xff) < IVP_MT_NOT_SIM && (ObjB->core->Flags & IVP_CORE_PINNED) == 0)
        ObjB->core->recalc_interpolated_frame();

    ++Env->mindist_event_stamp;

    IVP_Mindist_Do_Impact(this, ObjA, ObjB);

    --Env->sim_unit_mem->State;
    Env->sim_unit_mem->reset_chunks();
}

// ---------------------------------------------------------------------------
// IVP_Ledge_Mindist::DispatchNarrowPhaseSolve
// ---------------------------------------------------------------------------
// Once per sim step (sim_step_count vs LastDispatchTick), runs
// IVP_Mindist_Minimize_Solver (P_Finish_Counter = 0x14) through the 16-entry
// mms_function_table, indexed by the sorted synapses' statuses.
//   IVP_MRC_OK           -> recalc_result cleared, return (no rescue push).
//   otherwise               recalc_result = RECALC_RESULT_INTRUSION;
//   IVP_MRC_ENDLESS_LOOP -> tail;
//   IVP_MRC_BACKSIDE     -> proove_polypoly, up to two retries;
//   anything else        -> CORE trap, dispatch again (no retry consumed).
// Tail: mindist_rescue_push unless the function is FUNCTION_PHANTOM or the
// status is STATUS_HULL_RECURSIVE.
// Retail: 0x06352cf0
int32_t IVP_Ledge_Mindist::DispatchNarrowPhaseSolve()
{
    const uint32_t Tick = static_cast<uint32_t>(synapse[0].l_obj->environment->sim_step_count);
    if (LastDispatchTick == Tick)
        return IVP_MRC_ALREADY_CALCULATED;
    LastDispatchTick = Tick;

    IVP_Mindist_Minimize_Solver Solver; // trivial destructor
    Solver.mindist = this;
    Solver.loop_hash_size = 0;
    Solver.P_Finish_Counter = 0x14;

    int32_t RetryCount = 0;
    int32_t Result;
    for (;;)
    {
        IVP_Ledge_Mindist* const Mindist = Solver.mindist;
        const int32_t TableIndex = Mindist->get_sorted_synapse(1)->status + Mindist->get_sorted_synapse(0)->status * 4;
        // The flat 16-entry table is indexed directly, without a range check,
        // as in the original.
        Result = (&IVP_Mindist_Minimize_Solver::mms_function_table[0][0])[TableIndex](&Solver);

        if (Result == IVP_MRC_OK)
        {
            StateFlags &= ~RECALC_RESULT_MASK;
            return IVP_MRC_OK;
        }

        StateFlags = (StateFlags & ~RECALC_RESULT_MASK) | RECALC_RESULT_INTRUSION;
        if (Result == IVP_MRC_ENDLESS_LOOP)
            break;
        if (Result == IVP_MRC_BACKSIDE)
        {
            Solver.proove_polypoly();
            if (++RetryCount >= 2)
                break;
            continue;
        }
        // The library's CORE trap; the original then repeats the dispatch.
        IVP_CoreTrap();
    }

    if ((StateFlags & FUNCTION_MASK) != FUNCTION_PHANTOM && (StateFlags & STATUS_MASK) != STATUS_HULL_RECURSIVE)
        mindist_rescue_push();

    return Result;
}

// ---------------------------------------------------------------------------
// IVP_Ledge_Mindist::recalc_mindist
// ---------------------------------------------------------------------------
// The library's IVP_Mindist::recalc_mindist. As DispatchNarrowPhaseSolve, but
// P_Finish_Counter = 0 and IVP_MRC_BACKSIDE runs proove_polypoly once and goes
// to the tail (no retry).
// Retail: 0x06352b90
int32_t IVP_Ledge_Mindist::recalc_mindist()
{
    const uint32_t Tick = static_cast<uint32_t>(synapse[0].l_obj->environment->sim_step_count);
    if (LastDispatchTick == Tick)
        return IVP_MRC_ALREADY_CALCULATED;
    LastDispatchTick = Tick;

    IVP_Mindist_Minimize_Solver Solver;
    Solver.mindist = this;
    Solver.loop_hash_size = 0;
    Solver.P_Finish_Counter = 0;

    int32_t Result;
    for (;;)
    {
        IVP_Ledge_Mindist* const Mindist = Solver.mindist;
        const int32_t TableIndex = Mindist->get_sorted_synapse(1)->status + Mindist->get_sorted_synapse(0)->status * 4;
        Result = (&IVP_Mindist_Minimize_Solver::mms_function_table[0][0])[TableIndex](&Solver);

        if (Result == IVP_MRC_OK)
        {
            StateFlags &= ~RECALC_RESULT_MASK;
            return IVP_MRC_OK;
        }

        StateFlags = (StateFlags & ~RECALC_RESULT_MASK) | RECALC_RESULT_INTRUSION;
        if (Result == IVP_MRC_ENDLESS_LOOP)
            break;
        if (Result == IVP_MRC_BACKSIDE)
        {
            Solver.proove_polypoly();
            break;
        }
        // The library's CORE trap; the original then repeats the dispatch.
        IVP_CoreTrap();
    }

    if ((StateFlags & FUNCTION_MASK) != FUNCTION_PHANTOM && (StateFlags & STATUS_MASK) != STATUS_HULL_RECURSIVE)
        mindist_rescue_push();

    return Result;
}

// IVP_Anomaly_Manager::inter_penetration on object 0's environment.
// Retail: 0x06352b10
void IVP_Ledge_Mindist::mindist_rescue_push()
{
    IVP_Real_Object* const Object0 = synapse[0].l_obj;
    Object0->environment->anomaly_manager->inter_penetration(this, Object0, synapse[1].l_obj);
}

// ---------------------------------------------------------------------------
// IVP_Mindist_Base::GetLedges
// ---------------------------------------------------------------------------
// Each tagged feature masked to its triangle, then GetCompactLedge().
// Retail: 0x0634de90
void IVP_Mindist_Base::GetLedges(const IVP_Compact_Ledge* Out[2]) const
{
    auto RecoverLedge = [](const void* TaggedFeature) -> const IVP_Compact_Ledge*
    {
        const IVP_Compact_Triangle* Triangle = reinterpret_cast<const IVP_Compact_Triangle*>(
            reinterpret_cast<uintptr_t>(TaggedFeature) & ~static_cast<uintptr_t>(0x0F));
        return Triangle->GetCompactLedge();
    };
    Out[0] = RecoverLedge(synapse[0].edge);
    Out[1] = RecoverLedge(synapse[1].edge);
}

// ---------------------------------------------------------------------------
// IVP_Ledge_Mindist::exact_mindist_went_invalid
// ---------------------------------------------------------------------------
// The argument is the mindist manager and is `this` of both calls.
// Retail: 0x0634e9d0
void IVP_Ledge_Mindist::exact_mindist_went_invalid(IVP_Mindist_Manager* Manager)
{
    Manager->DetachMindist(this);
    Manager->insert_invalid_mindist(this);
}

// ===========================================================================
// RescheduleCollisionEvent / IVP_DistributeHullSlack / IVP_RefreshHullKeysAndSpread
// ===========================================================================
// Points that are easy to misread:
//   a. RescheduleCollisionEvent's final horizon test (against 0.0) RETURNS on
//      >= 0: the event is enqueued only when it lands BEFORE the next PSI.
//   b. The coll_dist_selector update is a DECREMENT:
//      (S & 0xffc00000) - 1 borrows up through the zero low bits.
//   c. IVP_DistributeHullSlack takes the first IVP_RefreshHullKeysAndSpread
//      call when object A is not moving (MOVEMENT_MOVING_MASK clear), likewise for B.
// ===========================================================================

// Helpers local to this file.
namespace
{
    // RescheduleCollisionEvent builds an IVP_Sweep_Estimator_Context
    // (ivp_ledge_sweep_solver.h) and passes it to IVP_InvokeSweepEstimator.

    // The split-time renormalization, inlined six times in the original's
    // RescheduleCollisionEvent: carry whole units from Offset into Base while
    // Offset > 1.0 (unordered skips). Both stay on the x87 stack, hence double;
    // the caller rounds where the original does.
    inline void IVP_RenormalizeSplitTime(double& Base, double& Offset)
    {
        while (Offset > 1.0)
        {
            Base += 1.0;
            Offset -= 1.0;
        }
    }


    // Re-keys both sides' hull managers for the slack this pair may still consume
    // before its cached mindist stops being valid, and caches the resulting total
    // spread on the mindist.
    // Retail: 0x06350050
    void IVP_RefreshHullKeysAndSpread(IVP_Ledge_Mindist* M, float SlackA, float SlackB)
    {
        M->StateFlags = (M->StateFlags & ~IVP_Mindist_Base::STATUS_MASK) | IVP_Mindist_Base::STATUS_HULL;

        // Per side, with the time read through the side object's environment:
        //   Elapsed = ((now.base - hull.LastEditTimeHi) + now.offset) - hull.LastEditTimeLo
        //             (rounded to float, which the spread below uses)
        //   Key     = (Elapsed * OuterGradient + OuterValueAtLastEdit) + Slack (rounded to float)
        //   synapse.HullPoolSlot = hull pool Insert(&synapse, Key)
        //   Spread  = (OuterGradient - InnerGradient) * Elapsed
        //           + (OuterValueAtLastEdit - InnerValueAtLastEdit)
        // Side 0's spread is stored as a float; side 1's stays on the x87 stack,
        // gets side 0's added and lands in CombinedHullSpread.
        float SpreadA = 0.0f;
        for (int32_t Side = 0; Side < 2; ++Side)
        {
            IVP_Synapse_Real* const Syn = &M->synapse[Side];
            IVP_Real_Object* const Obj = Syn->l_obj;
            IVP_Hull_Manager& Hull = Obj->hull_manager;
            const IVP_Environment* const Env = Obj->environment;

            const float Elapsed = (float)(
                (((double)(Env->current_time.time_base) - Hull.LastEditTimeHi)
                 + Env->current_time.time_offset) - Hull.LastEditTimeLo);
            const float Key = (float)(
                ((double)(Elapsed) * Hull.OuterGradient + Hull.OuterValueAtLastEdit)
                + ((Side == 0) ? SlackA : SlackB));

            Syn->HullPoolSlot = Hull.PoolInsert(static_cast<IVP_Listener_Hull*>(Syn), Key);

            const double Spread = ((double)(Hull.OuterGradient) - Hull.InnerGradient) * Elapsed
                                  + ((double)(Hull.OuterValueAtLastEdit) - Hull.InnerValueAtLastEdit);
            if (Side == 0)
                SpreadA = (float)(Spread);
            else
                M->CombinedHullSpread = (float)(Spread + SpreadA);
        }
    }

    // Splits one separation slack between the two sides' hull managers.
    // Retail: 0x06350140
    void IVP_DistributeHullSlack(IVP_Ledge_Mindist* M, float Slack)
    {
        IVP_Real_Object* const ObjA = M->synapse[0].l_obj;
        IVP_Real_Object* const ObjB = M->synapse[1].l_obj;

        // Taken when the masked flags are ZERO (see (c) above).
        if ((ObjA->flags & IVP_Real_Object::MOVEMENT_MOVING_MASK) == 0)
        {
            IVP_RefreshHullKeysAndSpread(M, 0.0f, Slack);
            return;
        }
        if ((ObjB->flags & IVP_Real_Object::MOVEMENT_MOVING_MASK) == 0)
        {
            IVP_RefreshHullKeysAndSpread(M, Slack, 0.0f);
            return;
        }

        const IVP_Core* const CoreA = ObjA->core;
        const IVP_Core* const CoreB = ObjB->core;

        // Both extents stay on the x87 stack.
        const double ExtentA = ((double)(CoreA->MaxSurfaceRotSpeed) + CoreA->CurrentSpeed) + 1.0e-10f;
        const double ExtentB = ((double)(CoreB->MaxSurfaceRotSpeed) + CoreB->CurrentSpeed) + 1.0e-10f;

        // WeightA is rounded to float, WeightB stays extended.
        const float WeightA = (float)(ExtentB * 0.1f + ExtentA);
        const double WeightB = ExtentA * 0.1f + ExtentB;

        // The extended quotient is kept; a float copy is also made.
        const double ScaleExt = (double)(Slack) / (WeightB + WeightA);
        const float Scale = (float)(ScaleExt);

        // B's slack uses the extended values, A's the float ones.
        const float SlackB = (float)(ScaleExt * WeightB);
        const float SlackA = (float)((double)(Scale) * WeightA);
        IVP_RefreshHullKeysAndSpread(M, SlackA, SlackB);
    }
} // namespace

// ---------------------------------------------------------------------------
// IVP_Ledge_Mindist::RescheduleCollisionEvent (port name)
// ---------------------------------------------------------------------------
// Callers: UpdatePerTick ((0, 2) / (0, 1)), insert_exact_mindist,
// insert_lazy_mindist, recalc_all_exact_mindists_events and one other.
// Retail: 0x0634f320
void IVP_Ledge_Mindist::RescheduleCollisionEvent(int32_t RearmWhenFar, int32_t EventMode)
{
    // 1. The XOR with SYNAPSE_SORT_FLAG flips bit 8 only, so the indices are
    //    always i and i^1. No null tests.
    const uint32_t FlagsAtEntry = StateFlags;
    const int32_t SideI = static_cast<int32_t>((FlagsAtEntry >> SYNAPSE_SORT_SHIFT) & 3u);
    const int32_t SideJ = static_cast<int32_t>(((FlagsAtEntry ^ SYNAPSE_SORT_FLAG) >> SYNAPSE_SORT_SHIFT) & 3u);

    IVP_Real_Object* const ObjectI = synapse[SideI].l_obj;
    IVP_Real_Object* const ObjectJ = synapse[SideJ].l_obj;

    const IVP_Core* const CoreI = ObjectI->core;
    const IVP_Core* const CoreJ = ObjectJ->core;
    IVP_Environment* const Env = synapse[0].l_obj->environment; // synapse 0's, NOT SideI's

    // 2. Each sum rounded once.
    const float SurfaceRotSpeedSum = (float)((double)(CoreI->MaxSurfaceRotSpeed) + CoreJ->MaxSurfaceRotSpeed);
    const float MaxSpeedSum = (float)(
        (((double)(CoreJ->CurrentSpeed) + CoreI->CurrentSpeed) + SurfaceRotSpeedSum) + 2.0e-10f);

    // 3. De-queue whatever slot this pair holds.
    if (EventQueueHandle != 0xffff)
    {
        Env->sim_unit_manager->CancelEvent(EventQueueHandle);
        EventQueueHandle = 0xffff;
    }

    // 4. COARSE GATE: threshold < gap, or unordered, is the FAR case. The ramp
    //    value is reused below.
    const uint32_t FlagsAfterDequeue = StateFlags; // re-read
    const uint32_t ToleranceIndex = (FlagsAfterDequeue >> COLL_DIST_SELECTOR_SHIFT) & 0xffu;
    const float ToleranceValue = IVP_ToleranceRamp(ToleranceIndex);
    const double CoarseThreshold = (((double)(Env->delta_time) * MaxSpeedSum) * 2.1f) + ToleranceValue;
    const float Gap = SeparationGap;

    if (!(CoarseThreshold >= (double)(Gap)))
    {
        // 5. Too far to schedule this step; if asked, re-arm the hull-distance
        //    watchdog so the pair wakes once the objects close by that much.
        if (RearmWhenFar == 0)
            return;
        Env->mindist_manager->DetachMindist(this);
        IVP_DistributeHullSlack(this, (float)((double)(SeparationGap) - ToleranceValue));
        return;
    }

    // 6. CLOSING-SPEED BOUND, in the original's operand order.
    //    SpinI stays on the x87 stack; SpinJ is rounded to float.
    const Vector& N = SeparatingNormal;
    const double DotSpeedJ = ((double)(N.z) * CoreJ->Speed.z + (double)(N.y) * CoreJ->Speed.y) +
                             (double)(CoreJ->Speed.x) * N.x;
    const double DotSpeedI = ((double)(N.z) * CoreI->Speed.z + (double)(N.y) * CoreI->Speed.y) +
                             (double)(N.x) * CoreI->Speed.x;
    const float RelativeSpeed = (float)(DotSpeedJ - DotSpeedI);

    const double SpinI = ((double)(CoreI->RotAxisWS.z) * N.z + (double)(CoreI->RotAxisWS.y) * N.y) +
                         (double)(CoreI->RotAxisWS.x) * N.x;
    const float SpinJ = (float)(
        ((double)(CoreJ->RotAxisWS.z) * N.z + (double)(CoreJ->RotAxisWS.y) * N.y) +
        (double)(CoreJ->RotAxisWS.x) * N.x);
    const double RotTermI = sqrt(1.001f - SpinI * SpinI) * CoreI->MaxSurfaceRotSpeed;
    const double RotTermJ = sqrt(1.001f - (double)(SpinJ) * SpinJ) * CoreJ->MaxSurfaceRotSpeed;
    const float ClosingBound = (float)((RotTermI + RotTermJ) + RelativeSpeed);

    // 7. HORIZON TEST. The four time words are plain copies.
    const float NowHi = Env->current_time.time_base;
    const float NowLo = Env->current_time.time_offset;
    const float NextHi = Env->next_psi_time_base;
    const float NextLo = Env->next_psi_time_offset;

    // Less than MinRate (or unordered) re-tests against 1e-10f.
    if (!(ClosingBound >= IVP_ToleranceMinRate()) && !(ClosingBound >= 1.0e-10f))
        return; // nothing is approaching fast enough to matter

    // Horizon unrounded; only horizon > gap goes on.
    const double Horizon = (((((double)(NextHi) - NowHi) + NextLo) - NowLo) * ClosingBound) + ToleranceValue;
    if (!(Horizon > (double)(Gap)))
        return;

    // 8.
    if ((FlagsAfterDequeue & FUNCTION_MASK) == FUNCTION_PHANTOM)
        return;

    if ((FlagsAfterDequeue & COLL_DIST_SELECTOR_MASK) != 0)
    {
        int32_t& Counter = IVP_ToleranceRecomputeCounter();
        const int32_t Previous = Counter;
        Counter = Previous + 1;
        if (Previous > 2)
        {
            // In-place DECREMENT of the 8-bit coll_dist_selector
            // (fresh read of StateFlags); wraps at zero, as in the original.
            const uint32_t S = StateFlags;
            uint32_t Updated = (S & 0xffc00000u) - 1u;
            Updated ^= S;
            Updated &= COLL_DIST_SELECTOR_MASK;
            Updated ^= S;
            StateFlags = Updated;
            Counter = 0;
        }
    }

    // 9. THE DISPATCH. StateFlags re-read (step 8 may have changed it);
    //    index = ShapeType[j] + ShapeType[i]*4.
    const uint32_t FlagsAtDispatch = StateFlags;
    const int32_t DispatchJ = static_cast<int32_t>(((FlagsAtDispatch ^ SYNAPSE_SORT_FLAG) >> SYNAPSE_SORT_SHIFT) & 3u);
    const int32_t DispatchI = static_cast<int32_t>((FlagsAtDispatch >> SYNAPSE_SORT_SHIFT) & 3u);
    const int32_t ShapeJ = synapse[DispatchJ].status;
    const int32_t ShapeI = synapse[DispatchI].status;

    IVP_Sweep_Estimator_Context Ctx;
    Ctx.SurfaceRotSpeedSum = SurfaceRotSpeedSum;
    Ctx.RelativeSpeed = RelativeSpeed;
    Ctx.ClosingBound = ClosingBound;
    Ctx.MaxSpeedSum = MaxSpeedSum;
    Ctx.Mindist = this;
    Ctx.Env = Env;
    Ctx.NowBase = NowHi;
    Ctx.NowOffset = NowLo;
    Ctx.NextBase = NextHi;
    Ctx.NextOffset = NextLo;
    // The original leaves OutCode and OutEvent unset (every handler zeroes
    // OutCode itself); here they start at zero.
    Ctx.OutCode = 0;
    Ctx.OutEvent.time_base = 0.0f;
    Ctx.OutEvent.time_offset = 0.0f;

    IVP_InvokeSweepEstimator(ShapeJ + ShapeI * 4, &Ctx);

    if (Ctx.OutCode == 0)
        return;

    // 10. RESULT POST-PROCESSING.
    float EventHi = Ctx.OutEvent.time_base;
    float EventLo = Ctx.OutEvent.time_offset;

    // Not-less enqueues as is; less or unordered goes on.
    const double RawLead = (((double)(Ctx.OutEvent.time_base) - Ctx.NowBase) + Ctx.OutEvent.time_offset) - Ctx.NowOffset;
    if (RawLead >= 1.0e-6f)
    {
        // Far enough ahead to use as-is; goes straight to the enqueue.
    }
    else if (EventMode == 0)
    {
        // Clamp to "now" (the context copies) and enqueue, skipping the
        // epsilon nudge and the final horizon check.
        EventHi = Ctx.NowBase;
        EventLo = Ctx.NowOffset;
    }
    else
    {
        const float Slack = (float)((double)(Gap) - IVP_ToleranceBase());
        const float DeltaTime = Env->delta_time;
        const float EpsScale = IVP_ToleranceEpsScale(); // == 1.0f

        // Two epsilon ladders; the second test is the low nibble of the
        // estimator's out-code.
        const bool CoarseLadder = (EventMode == 2) || ((Ctx.OutCode & COLL_TYPE_SUBTYPE_MASK) != 0);

        const float NudgeEpsilon = CoarseLadder
                                       ? (Slack >= 1.0e-6f ? 1.0e-4f : 1.0e-3f)
                                       : (Slack >= 1.0e-6f ? 1.0e-7f : 1.0e-5f);

        // All four arms re-read the environment's current time rather than the context copies. The base lives on the x87 stack
        // through both carry loops; the first offset is rounded before the
        // epsilon is added, and the final pair at the end.
        double Base = Env->current_time.time_base;
        float Offset;
        if (Slack >= 1.0e-6f) // less or unordered skips the gap term
        {
            // Fine ladder: slack * 0.1f / MaxSpeedSum; coarse: slack / MaxSpeedSum.
            double FirstOffset = (CoarseLadder ? ((double)(Slack) / Ctx.MaxSpeedSum)
                                               : (((double)(Slack) * 0.1f) / Ctx.MaxSpeedSum))
                                 + Env->current_time.time_offset;
            IVP_RenormalizeSplitTime(Base, FirstOffset);
            Offset = (float)(FirstOffset);
        }
        else
        {
            // No gap term, just the epsilon.
            Offset = Env->current_time.time_offset;
        }

        double SecondOffset = (((double)(EpsScale) * NudgeEpsilon) * DeltaTime) + Offset;
        IVP_RenormalizeSplitTime(Base, SecondOffset);
        EventHi = (float)(Base);
        EventLo = (float)(SecondOffset);

        // 11. Next-PSI pair re-read; returns on >= 0
        //     (see (a) above), less or unordered enqueues.
        if (((((double)(EventHi) - Env->next_psi_time_base) + EventLo) - Env->next_psi_time_offset) >= 0.0)
            return;
    }

    // 12. ENQUEUE (the sim unit manager's event pool, key rounded once), then
    //     store the out-code as the coll_type.
    EventQueueHandle = static_cast<int32_t>(
        Env->sim_unit_manager->EnqueueEvent(this, EventHi, EventLo));
    const uint32_t S = StateFlags;
    StateFlags = S ^ ((S ^ static_cast<uint32_t>(Ctx.OutCode)) & COLL_TYPE_MASK);
}

// ---------------------------------------------------------------------------
// IVP_Ledge_Mindist::UpdatePerTick
// ---------------------------------------------------------------------------
//   Narrow phase; any recalc_result -> return; a coll_type that is not a plain
//   collision -> reschedule (0, 1); otherwise ramp[coll_dist_selector] +
//   mindist_change_force_dist (unrounded) > SeparationGap -> virtual
//   do_impact, else (<= or unordered) reschedule (0, 2).
// Retail: 0x0634fe60
void IVP_Ledge_Mindist::UpdatePerTick()
{
    DispatchNarrowPhaseSolve();

    if ((StateFlags & RECALC_RESULT_MASK) != 0)
        return;

    if ((StateFlags & COLL_TYPE_SUBTYPE_MASK) != 0)
    {
        RescheduleCollisionEvent(0, 1);
        return;
    }

    const uint32_t Index = (StateFlags >> COLL_DIST_SELECTOR_SHIFT) & 0xffu;
    const double Threshold = (double)(IVP_ToleranceRamp(Index)) + IVP_ToleranceBias();
    if (Threshold > (double)(SeparationGap))
        do_impact(); // virtual
    else
        RescheduleCollisionEvent(0, 2);
}

// ---------------------------------------------------------------------------
// IVP_Mindist_Base::IVP_Mindist_Base(Delegator)
// IVP_Collision's ctor, the synapse ctors, every StateFlags field zero except
// coll_dist_selector = 0x3f, CombinedHullSpread = 0, EventQueueHandle = 0xffff.
// Port-only, for determinism: the original's StateFlags store keeps bits
// 31/30 of uninitialised heap memory, and it leaves the synapse
// fields, CombinedRadius..SecondaryNormalDot, SeparatingNormal and _pad6c
// unwritten until init_mindist / the solver; here they are zeroed first.
// ---------------------------------------------------------------------------
// Retail: 0x0634db70
IVP_Mindist_Base::IVP_Mindist_Base(IVP_Collision_Delegator* Delegator)
    : IVP_Collision(Delegator)
    , StateFlags(0)
    , CombinedRadius(0.0f)
    , SeparationGap(0.0f)
    , SecondaryNormalDot(0.0f)
    , CombinedHullSpread(0.0f)
    , SeparatingNormal{ 0.0f, 0.0f, 0.0f }
    , _pad6c{}
{
    for (int32_t I = 0; I < 2; ++I) // port-only (the original leaves them unset)
    {
        synapse[I].HullPoolSlot = 0;
        synapse[I].next = synapse[I].prev = nullptr;
        synapse[I].l_obj = nullptr;
        synapse[I].edge = nullptr;
        synapse[I].mindist_offset = 0;
        synapse[I].status = 0;
    }
    StateFlags = (StateFlags & ~(COLL_DIST_SELECTOR_MASK | 0x3fffffu)) | (0x3fu << COLL_DIST_SELECTOR_SHIFT);
    CombinedHullSpread = 0.0f;
    EventQueueHandle = 0xffff;
}

// ---------------------------------------------------------------------------
// IVP_Ledge_Mindist::IVP_Ledge_Mindist(Environment, Delegator)
// Base ctor; LastDispatchTick = LastPretensionEdge = 0;
// ++env->sum_of_mindists; ++env->mindists_generated.
// Port-only, for determinism: the original leaves ManagerNext / ManagerPrev
// unset here; the port zeroes them.
// ---------------------------------------------------------------------------
// Retail: 0x0634dd10
IVP_Ledge_Mindist::IVP_Ledge_Mindist(IVP_Environment* Environment, IVP_Collision_Delegator* Delegator)
    : IVP_Mindist_Base(Delegator)
    , LastDispatchTick(0)
    , ManagerNext(nullptr)
    , ManagerPrev(nullptr)
    , LastPretensionEdge(nullptr)
{
    ++Environment->sum_of_mindists;
    ++Environment->mindists_generated;
}

// ---------------------------------------------------------------------------
// IVP_Ledge_Mindist::~IVP_Ledge_Mindist (also run after IVP_Complex_Mindist's
// dtor).
//   Leaves the phantoms if in them, then by mindist_status (read signed):
//   INVALID -> remove_invalid_mindist, EXACT -> DetachMindist, HULL_RECURSIVE /
//   HULL -> remove_hull_mindist, else nothing. Releases both ledges
//   (remove_reference_to_ledge) and notifies the delegator
//   (collision_is_going_to_be_deleted_event).
// ---------------------------------------------------------------------------
// Retail: 0x0634dd60
IVP_Ledge_Mindist::~IVP_Ledge_Mindist()
{
    IVP_Environment* const Env = synapse[0].l_obj->environment;
    --Env->sum_of_mindists;
    ++Env->mindists_deleted;
    IVP_Mindist_Manager* const Manager = Env->mindist_manager;

    if ((StateFlags & PHANTOM_SET_MASK) != 0)
        IVP_RemoveMindistFromPhantoms(this);

    switch (static_cast<int32_t>(StateFlags << 10) >> 28)
    {
    case STATUS_INVALID >> STATUS_SHIFT:
        Manager->remove_invalid_mindist(this);
        break;
    case STATUS_EXACT >> STATUS_SHIFT:
        Manager->DetachMindist(this);
        break;
    case STATUS_HULL_RECURSIVE >> STATUS_SHIFT:
    case STATUS_HULL >> STATUS_SHIFT:
        Manager->remove_hull_mindist(this);
        break;
    default:
        break;
    }

    for (int32_t I = 0; I < 2; ++I)
    {
        synapse[I].l_obj->surface_manager->remove_reference_to_ledge(
            const_cast<IVP_Compact_Ledge*>(synapse[I].get_ledge()));
    }

    delegator->collision_is_going_to_be_deleted_event(this);
}

// See the declaration.
// Retail: 0x0634ded0
const IVP_Compact_Ledge* IVP_Synapse_Real::get_ledge() const
{
    const IVP_Compact_Triangle* const Triangle = reinterpret_cast<const IVP_Compact_Triangle*>(
        reinterpret_cast<uintptr_t>(edge) & ~static_cast<uintptr_t>(0x0F));
    return Triangle->GetCompactLedge();
}

// ---------------------------------------------------------------------------
// IVP_Synapse_Real's IVP_Listener_Hull virtuals. Each recovers the mindist
// through get_mindist().
// ---------------------------------------------------------------------------
// IVP_Ledge_Mindist::hull_limit_exceeded_event with the intrusion value; the
// hull manager argument is not read.
// Retail: 0x0634f9e0
void IVP_Synapse_Real::hull_limit_exceeded_event(IVP_Hull_Manager* /*HullManager*/, float HullIntrusionValue)
{
    get_mindist()->hull_limit_exceeded_event(HullIntrusionValue);
}

// The mindist's scalar deleting destructor, null-tested.
// Retail: 0x0634fa00
void IVP_Synapse_Real::hull_manager_is_going_to_be_deleted_event(IVP_Hull_Manager* /*HullManager*/)
{
    IVP_Ledge_Mindist* const Mindist = get_mindist();
    if (Mindist != nullptr)
        delete Mindist;
}

// IVP_Ledge_Mindist::hull_manager_is_reset.
// Retail: 0x0634f9c0
void IVP_Synapse_Real::hull_manager_is_reset(float DeltaTime, float CenterDeltaTime)
{
    get_mindist()->hull_manager_is_reset(DeltaTime, CenterDeltaTime);
}

// Helpers local to this file.
namespace
{
    // Out = A + B * Scale, one float
    // rounding per component.
    // Retail: 0x0628be60
    void IVP_PointAddMultiple(Vector& Out, const Vector& A, const Vector& B, float Scale)
    {
        Out.x = (float)((double)(Scale) * B.x + A.x);
        Out.y = (float)((double)(Scale) * B.y + A.y);
        Out.z = (float)((double)(Scale) * B.z + A.z);
    }
} // namespace

// ---------------------------------------------------------------------------
// IVP_Ledge_Mindist::hull_limit_exceeded_event, the library's
// mindist_hull_limit_exceeded_event.
//   A mindist with status STATUS_HULL_RECURSIVE goes to
//   IVP_Complex_Mindist::RecalcAndMaybeDeactivate.
//   Otherwise both cores' positions are extrapolated to now (time of Syn0's
//   environment), and unless HALFSPACE_DISABLED_MASK is set the gap is advanced by the
//   hull spread and the change in normal projection:
//     NewGap = (Gap - (S - CombinedHullSpread)) - (SecondaryNormalDot - dot)
//              + HullIntrusionValue.
//   If NewGap > delta_time * SumR * 6.0f, the cached values
//   are updated and both hull pool entries re-keyed by NewGap / SumR * r_i;
//   otherwise (<= or unordered) the mindist is re-filed: remove_hull_mindist,
//   then insert_lazy_mindist when the function is FUNCTION_PHANTOM, else
//   insert_exact_mindist.
//   r_i = (MaxSurfaceRotSpeed + CurrentSpeed) + 1e-10f; r0 rounded, r1 rounded but
//   summed extended.
// ---------------------------------------------------------------------------
// Retail: 0x0634fa40
void IVP_Ledge_Mindist::hull_limit_exceeded_event(float HullIntrusionValue)
{
    if ((StateFlags & STATUS_MASK) == STATUS_HULL_RECURSIVE)
    {
        static_cast<IVP_Complex_Mindist*>(this)->RecalcAndMaybeDeactivate();
        return;
    }

    IVP_Synapse_Real* const Syn0 = get_sorted_synapse(0);
    IVP_Synapse_Real* const Syn1 = get_sorted_synapse(1);
    IVP_Real_Object* const Obj0 = Syn0->l_obj;
    IVP_Real_Object* const Obj1 = Syn1->l_obj;
    const IVP_Core* const Core0 = Obj0->core;
    const IVP_Core* const Core1 = Obj1->core;
    IVP_Environment* const Env = Obj0->environment;
    const float NowBase = Env->current_time.time_base;
    const float NowOffset = Env->current_time.time_offset;

    const float Dt0 = (float)((((double)(NowBase) - Core0->TimeOfLastPsi.time_base)
                                          + NowOffset) - Core0->TimeOfLastPsi.time_offset);
    Vector Pos0;
    IVP_PointAddMultiple(Pos0, Core0->PosWorldFCore, Core0->DeltaWorldFCore, Dt0);
    const float Dt1 = (float)((((double)(NowBase) - Core1->TimeOfLastPsi.time_base)
                                          + NowOffset) - Core1->TimeOfLastPsi.time_offset);
    Vector Pos1;
    IVP_PointAddMultiple(Pos1, Core1->PosWorldFCore, Core1->DeltaWorldFCore, Dt1);

    const double Dx = (double)(Pos0.x) - Pos1.x;
    const double Dy = (double)(Pos0.y) - Pos1.y;
    const double Dz = (double)(Pos0.z) - Pos1.z;

    const float R0 = (float)(((double)(Core0->MaxSurfaceRotSpeed) + Core0->CurrentSpeed) + 1.0e-10f);
    const double R1Ext = ((double)(Core1->MaxSurfaceRotSpeed) + Core1->CurrentSpeed) + 1.0e-10f;
    const float R1 = (float)(R1Ext);
    const float SumR = (float)(R1Ext + R0);

    if ((StateFlags & HALFSPACE_DISABLED_MASK) == 0)
    {
        const double Dot = (Dy * SeparatingNormal.y + Dz * SeparatingNormal.z) + Dx * SeparatingNormal.x;

        const IVP_Hull_Manager& Hull1 = Obj1->hull_manager;
        const IVP_Hull_Manager& Hull0 = Obj0->hull_manager;
        const double Spread1 = (((((double)(NowBase) - Hull1.LastEditTimeHi) + NowOffset) - Hull1.LastEditTimeLo)
                                * ((double)(Hull1.OuterGradient) - Hull1.InnerGradient))
                               + ((double)(Hull1.OuterValueAtLastEdit) - Hull1.InnerValueAtLastEdit);
        const double Spread0 = (((((double)(NowBase) - Hull0.LastEditTimeHi) + NowOffset) - Hull0.LastEditTimeLo)
                                * ((double)(Hull0.OuterGradient) - Hull0.InnerGradient))
                               + ((double)(Hull0.OuterValueAtLastEdit) - Hull0.InnerValueAtLastEdit);
        const double S = Spread1 + Spread0;

        const double A = (double)(SeparationGap) - (S - CombinedHullSpread);
        const double NewGapExt = (A - ((double)(SecondaryNormalDot) - Dot)) + HullIntrusionValue;
        const float NewGap = (float)(NewGapExt);

        const double Threshold = (double)(Env->delta_time) * SumR * 6.0f;
        if (NewGapExt > Threshold)
        {
            CombinedHullSpread = (float)(S);
            SecondaryNormalDot = (float)(Dot);
            SeparationGap = (float)((double)(NewGap) - HullIntrusionValue);
            const float Ratio = (float)((double)(NewGap) / SumR);

            for (int32_t I = 0; I < 2; ++I)
            {
                IVP_Synapse_Real* const Syn = (I == 0) ? Syn0 : Syn1;
                IVP_Hull_Manager& Hull = Syn->l_obj->hull_manager;
                Hull.PoolRemove(static_cast<uint16_t>(Syn->HullPoolSlot));
                const double Base = ((((double)(NowBase) - Hull.LastEditTimeHi) + NowOffset) - Hull.LastEditTimeLo)
                                    * Hull.OuterGradient + Hull.OuterValueAtLastEdit;
                const float Key = (float)((double)(Ratio) * ((I == 0) ? R0 : R1) + Base);
                Syn->HullPoolSlot = Hull.PoolInsert(static_cast<IVP_Listener_Hull*>(Syn), Key);
            }
            return;
        }
    }

    IVP_Mindist_Manager* const Manager = Obj0->environment->mindist_manager;
    Manager->remove_hull_mindist(this);
    if ((StateFlags & FUNCTION_MASK) == FUNCTION_PHANTOM)
        Manager->insert_lazy_mindist(this);
    else
        Manager->insert_exact_mindist(this);
}

// ---------------------------------------------------------------------------
// IVP_Ledge_Mindist::init_mindist
// ---------------------------------------------------------------------------
// Helpers local to this file.
namespace
{
    // CORE trap of the object-type switch.
    void IVP_InitMindistBadObjectType()
    {
        IVP_CoreTrap();
    }
} // namespace

// Retail: 0x0634def0
void IVP_Ledge_Mindist::init_mindist(IVP_Real_Object* Object0, IVP_Real_Object* Object1,
                                     IVP_Compact_Edge* Edge0, IVP_Compact_Edge* Edge1)
{
    IVP_Synapse_Real* Syn0 = &synapse[0];
    IVP_Synapse_Real* Syn1 = &synapse[1];

    // ---- Object1 -> Syn1 ----
    switch (Object1->object_type)
    {
    case IVP_POLYGON: // polygon: status 0, take a ledge reference
        Syn1->init_synapse_real(this, Object1);
        Syn1->set_edge(Edge1, IVP_SYNAPSE_POINT);
        Object1->surface_manager->add_reference_to_ledge(Edge1->GetCompactLedge());
        break;
    case IVP_BALL: // ball
        // Two balls are ordered by client_data as an unsigned value: Object0
        // keeps synapse A only when it is a ball too and its value is >= Object1's.
        if (!(Object0->object_type == IVP_BALL &&
              reinterpret_cast<uintptr_t>(Object0->client_data) >= reinterpret_cast<uintptr_t>(Object1->client_data)))
        {
            IVP_Synapse_Real* Tmp = Syn0;
            Syn0 = Syn1;
            Syn1 = Tmp;
        }
        Syn1->init_synapse_real(this, Object1);
        Syn1->set_edge(Edge1, IVP_SYNAPSE_BALL);
        break;
    default:
        IVP_InitMindistBadObjectType(); // then continues with Object0
        break;
    }

    // ---- Object0 -> Syn0 ----
    switch (Object0->object_type)
    {
    case IVP_POLYGON:
        Syn0->init_synapse_real(this, Object0);
        Syn0->set_edge(Edge0, IVP_SYNAPSE_POINT);
        Object0->surface_manager->add_reference_to_ledge(Edge0->GetCompactLedge());
        break;
    case IVP_BALL:
        Syn0->init_synapse_real(this, Object0);
        Syn0->set_edge(Edge0, IVP_SYNAPSE_BALL);
        break;
    default:
        IVP_InitMindistBadObjectType();
        break;
    }

    // Both owner offsets rewritten unconditionally.
    Syn0->mindist_offset = static_cast<int16_t>(reinterpret_cast<char*>(this) - reinterpret_cast<char*>(Syn0));
    Syn1->mindist_offset = static_cast<int16_t>(reinterpret_cast<char*>(this) - reinterpret_cast<char*>(Syn1));

    CombinedRadius = Object0->extra_radius + Object1->extra_radius;

    // Without phantoms the mindist goes straight to the exact list.
    IVP_Mindist_Manager* Manager = Object0->environment->mindist_manager;
    if (Object0->controller_phantom == nullptr && Object1->controller_phantom == nullptr)
    {
        Manager->insert_exact_mindist(this);
        return;
    }
    StateFlags = (StateFlags & ~FUNCTION_MASK) | FUNCTION_PHANTOM;
    Manager->insert_lazy_mindist(this);
}

// ---------------------------------------------------------------------------
// IVP_Compact_Triangle_Init (port name): the IVP_Compact_Triangle constructor,
// which zeroes the triangle's 16 bytes. The original first masks dwords 1..3
// (the three edges) down to their top bits and then stores 0 to all four, so
// the masking has no effect and is omitted. Its single caller is the compact
// ledge generator, on a fresh IVP_Compact_Triangle allocation.
extern "C" void* IVP_Compact_Triangle_Init(void* Memory)
{
    float* fields = static_cast<float*>(Memory);
    fields[0] = 0.0f;
    fields[1] = 0.0f;
    fields[2] = 0.0f;
    fields[3] = 0.0f;
    return Memory;
}
