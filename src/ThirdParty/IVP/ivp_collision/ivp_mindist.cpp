// IVP_Ledge_Mindist and IVP_Mindist_Base: the mindist constructors and destructor, the narrow-phase
// solve and its dispatch, RescheduleCollisionEvent and UpdatePerTick, the IVP_Synapse_Real hull
// events and init_mindist.
//
// IVP_Mindist_Manager's members are in ivp_mindist_manager.cpp, IVP_Complex_Mindist in
// ivp_complex_mindist.cpp, the contact frame in ivp_contact_frame.cpp and the friction system's
// pair-record chain in ivp_listmanager_topology.cpp.
//
// Retail: Common.dll (Ipion physics), IVP_Ledge_Mindist, IVP_Mindist_Base (0634dd10..06352cf0).

// FUN_0634dd10 / FUN_0634dd60: the mindist base constructor / destructor.
// FUN_0634f320: IVP_Ledge_Mindist::RescheduleCollisionEvent. FUN_0635a1e0: the contact-frame
// dispatcher.
// FUN_06350310 / FUN_06350350 hand a mindist to each side's phantom (IVP_Controller_Phantom,
// object +0x1c; ivp_phantom.cpp).

#include "ivp_mindist.h"
#include "ivp_mindist_internal.h"
#include "../ivp_physics/ivp_environment.h"
#include "../ivp_physics/ivp_ov_element.h" // IVP_Mindist_Manager (IVP_Environment::mindist_manager, +0x10) -- DetachMindist is defined in this file.
#include "../ivp_physics/ivp_material.h"
#include "ivp_listmanager_topology.h" // declarations of the functions defined here (FUN_06355c10, FUN_063562d0)
#include "../ivp_utility/ivp_core_trap.h" // IVP_CoreTrap (retail's `MOV dword ptr [0],0`)
#include "../ivp_utility/ivp_signed_byte.h" // IVP_SignedLowByte (insert_exact_mindist)
#include "Common/PhySys.h"
#include "ivp_ledge_sweep_solver.h" // the collision-time estimator dispatch layer and its drivers
#include "ivp_mindist_create.h" // IVP_Create_Exact_Mindists (FUN_0634e0b0), called by SpawnOrDeferChild (06362c70)
#include "IVP/ivp_phantom.h" // IVP_Controller_Phantom (06350310 / 06350350)
#include "ivp_mindist_minimize.h" // IVP_Mindist_Minimize_Solver: 06352cf0 / 06352b90 build it on the stack
#include "ivp_compact_ledge_solver.h" // IVP_Compact_Ledge_Solver: the contact-frame leaves 06359850 / 06359ae0 and 0635a1e0
#include "../ivp_physics/ivp_impact.h" // IVP_Mindist_Do_Impact (FUN_06358680), called by 06358cb0
#include "ivp_compact_surface.h" // IVP_Compact_Ledgetree_Node (LedgetreeNodeRadius)
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <cassert>
#include <new>
#include <type_traits>


// ---------------------------------------------------------------------------
// Retail's global mindist tolerance block  (.data:0658aa10 .. 0658ab44)
// ---------------------------------------------------------------------------
// One object, G_IVP_MindistSettings (ivp_mindist_settings.h), built at DLL load
// (static initializer .data:063ea60c -> LAB_0634da40: `MOV ECX,0x0658aa10;
// JMP FUN_0634db40`). Consumers' byte offsets map to:
//        DAT_0658aa10 = block[0x00]            (= param*0.1f = 0.001f)
//        DAT_0658aa18 = &block[0x02]           the 64-entry ramp's base, which
//                       is why every user indexes it as `[idx*4 + 0658aa18]`
//        DAT_0658ab24 = block[0x45]            (0x0658ab24-0x0658aa10 = 0x114)
//        DAT_0658ab34 = block[0x49]            (offset 0x124 = block[1]*0.1f)
//        DAT_0658ab3c = block[0x4b]            (offset 0x12c, the int 1000)
//        DAT_0658ab40 = block[0x4c]            (offset 0x130, == 1.0f)
//        DAT_0658ab44 = block[0x4d]            (offset 0x134, an int32 that
//                       FUN_0634db40 does NOT initialize)
#include "../ivp_physics/ivp_mindist_settings.h"

// Helpers local to this file.
namespace
{
    // DAT_0658aa18[Index] -- retail's unclamped ramp index (<= 0x3f, see
    // IVP_MindistSettingsRamp).
    float IVP_ToleranceRamp(uint32_t Index) { return IVP_MindistSettingsRamp(Index); }
    float IVP_ToleranceBase() { return G_IVP_MindistSettings.real_coll_dist; } // DAT_0658aa10
    float IVP_ToleranceMinRate() { return G_IVP_MindistSettings.speed_after_keeper_dist; } // DAT_0658ab24
    float IVP_ToleranceBias() { return G_IVP_MindistSettings.mindist_change_force_dist; } // DAT_0658ab34
    float IVP_ToleranceEpsScale() { return G_IVP_MindistSettings.EventNudgeEpsScale; } // DAT_0658ab40

    // DAT_0658ab44 (+0x134), only read/written by FUN_0634f320 (:0634f57b /
    // :0634f586 / :0634f5a6) as a plain int counter.
    int32_t& IVP_ToleranceRecomputeCounter()
    {
        return G_IVP_MindistSettings.ToleranceDecayCounter;
    }
} // namespace

// FUN_0634f320, defined below next to IVP_Ledge_Mindist::UpdatePerTick.

// ---------------------------------------------------------------------------
// IVP_Ledge_Mindist::do_impact -- FUN_06358cb0, vtable 063a55e0 slot 8 (the
// library's IVP_Mindist::do_impact). Revives both objects (FUN_063450e0),
// brackets the impact (FUN_06358680) with the short-term arena's State word
// (env+0xa4) and its reset (FUN_06344070), and recalcs the interpolated frame
// (FUN_06347240) of each moving, non-0x300 core. The movement test is retail's
// `SHL 24 / CMP 0x8000000` on the signed low byte.
// ---------------------------------------------------------------------------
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
    Env->sim_unit_mem->reset_chunks(); // FUN_06344070
}

// ---------------------------------------------------------------------------
// IVP_Ledge_Mindist::DispatchNarrowPhaseSolve -- FUN_06352cf0
// ---------------------------------------------------------------------------
// Thiscall, no arguments. Once per sim step (env+0x110 vs this+0x70), runs the
// 0x81c-byte IVP_Mindist_Minimize_Solver (P_Finish_Counter = 0x14) through
// the 16-entry table DAT_0658ab4c, indexed by the sorted synapses' shape
// statuses.
//   result OK          -> StateFlags &= 0xffff3fff, return (no rescue push).
//   otherwise           StateFlags = (StateFlags & 0xffff7fff) | 0x4000;
//   ENDLESS_LOOP        -> tail;
//   BACKSIDE            -> proove_polypoly (06352b30), up to two retries;
//   anything else       -> CORE trap, dispatch again (no retry consumed).
// Tail: slot 5 (mindist_rescue_push) unless (StateFlags & 0x3000) == 0x1000
// or (StateFlags & 0x3c0000) == 0x100000.
int32_t IVP_Ledge_Mindist::DispatchNarrowPhaseSolve()
{
    const uint32_t Tick = static_cast<uint32_t>(synapse[0].l_obj->environment->sim_step_count);
    if (LastDispatchTick == Tick)
        return IVP_MRC_ALREADY_CALCULATED;
    LastDispatchTick = Tick;

    IVP_Mindist_Minimize_Solver Solver; // trivial destructor (unwind -> empty RET 062a8920)
    Solver.mindist = this;
    Solver.loop_hash_size = 0;
    Solver.P_Finish_Counter = 0x14;

    int32_t RetryCount = 0;
    int32_t Result;
    for (;;)
    {
        IVP_Ledge_Mindist* const Mindist = Solver.mindist;
        const int32_t TableIndex = Mindist->get_sorted_synapse(1)->status + Mindist->get_sorted_synapse(0)->status * 4;
        // Retail indexes the flat 16-entry table directly (no range check).
        Result = (&IVP_Mindist_Minimize_Solver::mms_function_table[0][0])[TableIndex](&Solver);

        if (Result == IVP_MRC_OK)
        {
            StateFlags &= 0xffff3fffu;
            return IVP_MRC_OK;
        }

        StateFlags = (StateFlags & 0xffff7fffu) | 0x4000u;
        if (Result == IVP_MRC_ENDLESS_LOOP)
            break;
        if (Result == IVP_MRC_BACKSIDE)
        {
            Solver.proove_polypoly(); // FUN_06352b30
            if (++RetryCount >= 2)
                break;
            continue;
        }
        // The library's CORE trap (:06352da9); retail then repeats the dispatch.
        IVP_CoreTrap();
    }

    if ((StateFlags & 0x3000u) != 0x1000u && (StateFlags & 0x3c0000u) != 0x100000u)
        mindist_rescue_push(); // slot 5

    return Result;
}

// ---------------------------------------------------------------------------
// IVP_Ledge_Mindist::recalc_mindist -- FUN_06352b90
// ---------------------------------------------------------------------------
// The library's IVP_Mindist::recalc_mindist. As DispatchNarrowPhaseSolve, but
// P_Finish_Counter = 0 and BACKSIDE runs proove_polypoly once and goes to the
// tail (no retry).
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
            StateFlags &= 0xffff3fffu;
            return IVP_MRC_OK;
        }

        StateFlags = (StateFlags & 0xffff7fffu) | 0x4000u;
        if (Result == IVP_MRC_ENDLESS_LOOP)
            break;
        if (Result == IVP_MRC_BACKSIDE)
        {
            Solver.proove_polypoly(); // FUN_06352b30
            break;
        }
        // The library's CORE trap (:06352c68); retail then repeats the dispatch.
        IVP_CoreTrap();
    }

    if ((StateFlags & 0x3000u) != 0x1000u && (StateFlags & 0x3c0000u) != 0x100000u)
        mindist_rescue_push(); // slot 5

    return Result;
}

// LAB_06352b10, vtable 063a55e0 slot 5: IVP_Anomaly_Manager slot 2
// (inter_penetration) on object 0's environment.
void IVP_Ledge_Mindist::mindist_rescue_push()
{
    IVP_Real_Object* const Object0 = synapse[0].l_obj;
    Object0->environment->anomaly_manager->inter_penetration(this, Object0, synapse[1].l_obj);
}

// ---------------------------------------------------------------------------
// IVP_Mindist_Base::GetLedges
// ---------------------------------------------------------------------------
// LAB_0634de90, vtable slot 2 of IVP_Mindist_Base (063a55ac), inherited by
// 063a55e0 / 063a5878: each tagged feature masked to its triangle, then
// GetCompactLedge() (inlined in retail). Slot 1, LAB_0634de70, is get_objects.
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
// LAB_0634e9d0, vtable slot 7 (063a55fc), RET 4. The stack argument is the
// mindist manager and is `this` of both calls.
void IVP_Ledge_Mindist::exact_mindist_went_invalid(IVP_Mindist_Manager* Manager)
{
    Manager->DetachMindist(this);          // FUN_0634fec0
    Manager->insert_invalid_mindist(this); // FUN_0634e960
}

// ===========================================================================
// FUN_0634f320 / FUN_06350140 / FUN_06350050
// ===========================================================================
// Points that are easy to misread:
//   a. FUN_0634f320's final horizon test (:0634f957, against DAT_063a53d4 =
//      0.0f) RETURNS on >= 0: the event is enqueued only when it lands BEFORE
//      the next PSI.
//   b. The StateFlags bits 22-29 update (:0634f592) is a DECREMENT:
//      `EDX = S & 0xffc00000; EDX--; ...` borrows up through the zero low bits.
//   c. FUN_06350140 enters the first FUN_06350050 call when
//      (ObjectA->flags & 7) == 0 (`TEST ...,0x7; JNZ` skips), likewise for B.
// ===========================================================================

// Helpers local to this file.
namespace
{
    // FUN_0634f320 builds the 0x34-byte IVP_Sweep_Estimator_Context
    // (ivp_ledge_sweep_solver.h) at BASE+0x20 and passes it to
    // IVP_InvokeSweepEstimator (`CALL [EDX*4 + DAT_0658af9c]`, :0634f5ea).

    // Retail's split-time renormalization, inlined six times in FUN_0634f320
    // (:0634f6b8, :0634f702, :0634f78b, :0634f82a, :0634f874, :0634f8fe):
    // carry whole units from Offset into Base while Offset > 1.0 (unordered
    // skips). Both stay on the x87 stack, hence double; the caller rounds
    // where retail does.
    inline void IVP_RenormalizeSplitTime(double& Base, double& Offset)
    {
        while (Offset > 1.0)
        {
            Base += 1.0;
            Offset -= 1.0;
        }
    }


    // ---------------------------------------------------------------------------
    // FUN_06350050
    // ---------------------------------------------------------------------------
    // Re-keys both sides' hull managers for the slack this pair may still consume
    // before its cached mindist stops being valid, and caches the resulting total
    // spread on the mindist.
    void IVP_RefreshHullKeysAndSpread(IVP_Ledge_Mindist* M, float SlackA, float SlackB)
    {
        M->StateFlags = (M->StateFlags & 0xffd7ffffu) | 0x140000u;

        // Per side, with the time read through the side object's environment:
        //   Elapsed = ((now.base - hull.LastEditTimeHi) + now.offset) - hull.LastEditTimeLo
        //             (x87, `FST float` -> kept as a float for the spread below)
        //   Key     = (Elapsed * OuterGradient + OuterValueAtLastEdit) + Slack (x87 -> float arg)
        //   synapse.HullPoolSlot = hull pool Insert(&synapse, Key)  (06362f90, object +0x64)
        //   Spread  = (OuterGradient - InnerGradient) * Elapsed
        //           + (OuterValueAtLastEdit - InnerValueAtLastEdit)
        // Side 0's spread is stored as a float (:063500e3, into the param_2 slot);
        // side 1's stays on the x87 stack, gets side 0's added and lands in
        // CombinedHullSpread (+0x5c, :06350129).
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

    // ---------------------------------------------------------------------------
    // FUN_06350140
    // ---------------------------------------------------------------------------
    // Splits one separation slack between the two sides' hull managers. __cdecl.
    void IVP_DistributeHullSlack(IVP_Ledge_Mindist* M, float Slack)
    {
        IVP_Real_Object* const ObjA = M->synapse[0].l_obj;
        IVP_Real_Object* const ObjB = M->synapse[1].l_obj;

        // Taken when the masked flags are ZERO (see (c) above).
        if ((ObjA->flags & 7u) == 0)
        {
            IVP_RefreshHullKeysAndSpread(M, 0.0f, Slack);
            return;
        }
        if ((ObjB->flags & 7u) == 0)
        {
            IVP_RefreshHullKeysAndSpread(M, Slack, 0.0f);
            return;
        }

        const IVP_Core* const CoreA = ObjA->core;
        const IVP_Core* const CoreB = ObjB->core;

        // Both extents stay on the x87 stack. DAT_063a53d8 = 1e-10f, DAT_063a5464
        // = 0.1f.
        const double ExtentA = ((double)(CoreA->MaxSurfaceRotSpeed) + CoreA->CurrentSpeed) + 1.0e-10f;
        const double ExtentB = ((double)(CoreB->MaxSurfaceRotSpeed) + CoreB->CurrentSpeed) + 1.0e-10f;

        // WeightA is spilled as float, WeightB stays extended.
        const float WeightA = (float)(ExtentB * 0.1f + ExtentA);
        const double WeightB = ExtentA * 0.1f + ExtentB;

        // The stack keeps the extended quotient; a float copy is spilled.
        const double ScaleExt = (double)(Slack) / (WeightB + WeightA);
        const float Scale = (float)(ScaleExt);

        // B's slack uses the extended values, A's the float ones.
        const float SlackB = (float)(ScaleExt * WeightB);
        const float SlackA = (float)((double)(Scale) * WeightA);
        IVP_RefreshHullKeysAndSpread(M, SlackA, SlackB);
    }
} // namespace

// ---------------------------------------------------------------------------
// FUN_0634f320 -- IVP_Ledge_Mindist::RescheduleCollisionEvent (port name)
// ---------------------------------------------------------------------------
// Thiscall, RET 0x8. RearmWhenFar is the first stack argument. Call sites:
// UpdatePerTick (:0634fea2 / :0634feb1, (0, 2) / (0, 1)), :06344f98,
// :0634eadb, :0634eb43, :0634f21f.
//
// Retail reuses the first argument's slot as float scratch from :0634f4a3
// (RearmWhenFar is live only at :0634f3ee) and the second's (:0634f69b) to
// cache Env->delta_time; EventMode is read once, at :0634f621.
void IVP_Ledge_Mindist::RescheduleCollisionEvent(int32_t RearmWhenFar, int32_t EventMode)
{
    // 1. `XOR EAX,0x100` flips bit 8 only, so the indices are always i and
    //    i^1 (synapse slots at this + 0x28 + index*0x1c). No null tests.
    const uint32_t FlagsAtEntry = StateFlags;
    const int32_t SideI = static_cast<int32_t>((FlagsAtEntry >> 8) & 3u);
    const int32_t SideJ = static_cast<int32_t>(((FlagsAtEntry ^ 0x100u) >> 8) & 3u);

    IVP_Real_Object* const ObjectI = synapse[SideI].l_obj;
    IVP_Real_Object* const ObjectJ = synapse[SideJ].l_obj;

    const IVP_Core* const CoreI = ObjectI->core; // retail EDI
    const IVP_Core* const CoreJ = ObjectJ->core; // retail EBX
    IVP_Environment* const Env = synapse[0].l_obj->environment; // retail EBP -- slot 0, NOT SideI

    // 2. Each sum rounded once. DAT_063a561c = 2e-10f.
    const float SurfaceRotSpeedSum = (float)((double)(CoreI->MaxSurfaceRotSpeed) + CoreJ->MaxSurfaceRotSpeed);
    const float MaxSpeedSum = (float)(
        (((double)(CoreJ->CurrentSpeed) + CoreI->CurrentSpeed) + SurfaceRotSpeedSum) + 2.0e-10f);

    // 3. De-queue whatever slot this pair holds (env+0x04, FUN_063609f0).
    if (EventQueueHandle != 0xffff)
    {
        Env->sim_unit_manager->CancelEvent(EventQueueHandle); // FUN_063609f0
        EventQueueHandle = 0xffff;
    }

    // 4. COARSE GATE (:0634f3ae): threshold < gap, or unordered, is the FAR
    //    case. DAT_063a5618 = 2.1f. The ramp value is reused at :0634f406.
    const uint32_t FlagsAfterDequeue = StateFlags; // re-read
    const uint32_t ToleranceIndex = (FlagsAfterDequeue >> 22) & 0xffu;
    const float ToleranceValue = IVP_ToleranceRamp(ToleranceIndex);
    const double CoarseThreshold = (((double)(Env->delta_time) * MaxSpeedSum) * 2.1f) + ToleranceValue;
    const float Gap = SeparationGap;

    if (!(CoarseThreshold >= (double)(Gap)))
    {
        // 5. Too far to schedule this step; if asked, re-arm the hull-distance
        //    watchdog so the pair wakes once the objects close by that much.
        if (RearmWhenFar == 0)
            return;
        Env->mindist_manager->DetachMindist(this); // FUN_0634fec0
        IVP_DistributeHullSlack(this, (float)((double)(SeparationGap) - ToleranceValue));
        return;
    }

    // 6. CLOSING-SPEED BOUND, retail's operand order. DAT_063a5614 = 1.001f.
    //    SpinI stays on the stack; SpinJ is spilled as a float.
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

    // 7. HORIZON TEST. The four time words are dword copies. DAT_063a53d8 = 1e-10f.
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
    if ((FlagsAfterDequeue & 0x3000u) == 0x1000u)
        return;

    // `TEST` clears CF, so the `JBE` at :0634f579 is a plain JZ.
    if ((FlagsAfterDequeue & 0x3fc00000u) != 0)
    {
        int32_t& Counter = IVP_ToleranceRecomputeCounter(); // DAT_0658ab44
        const int32_t Previous = Counter;
        Counter = Previous + 1;
        if (Previous > 2)
        {
            // In-place DECREMENT of the 8-bit tolerance index in bits 22-29
            // (fresh read of +0x14); wraps at zero, as retail does.
            const uint32_t S = StateFlags;
            uint32_t Updated = (S & 0xffc00000u) - 1u;
            Updated ^= S;
            Updated &= 0x3fc00000u;
            Updated ^= S;
            StateFlags = Updated;
            Counter = 0;
        }
    }

    // 9. THE DISPATCH. StateFlags re-read (step 8 may have changed it);
    //    index = ShapeType[j] + ShapeType[i]*4.
    const uint32_t FlagsAtDispatch = StateFlags;
    const int32_t DispatchJ = static_cast<int32_t>(((FlagsAtDispatch ^ 0x100u) >> 8) & 3u);
    const int32_t DispatchI = static_cast<int32_t>((FlagsAtDispatch >> 8) & 3u);
    const int32_t ShapeJ = synapse[DispatchJ].status;
    const int32_t ShapeI = synapse[DispatchI].status;

    // The context on retail's frame at ESP+0x20.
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
    // DEVIATION (no behavioural difference): retail leaves +0x28..+0x30
    // uninitialised (every handler zeroes OutCode itself).
    Ctx.OutCode = 0;
    Ctx.OutEvent.time_base = 0.0f;
    Ctx.OutEvent.time_offset = 0.0f;

    IVP_InvokeSweepEstimator(ShapeJ + ShapeI * 4, &Ctx);

    if (Ctx.OutCode == 0)
        return;

    // 10. RESULT POST-PROCESSING. DAT_063a5610 = 1e-6f.
    float EventHi = Ctx.OutEvent.time_base;
    float EventLo = Ctx.OutEvent.time_offset;

    // Not-less enqueues as is; less or unordered goes on.
    const double RawLead = (((double)(Ctx.OutEvent.time_base) - Ctx.NowBase) + Ctx.OutEvent.time_offset) - Ctx.NowOffset;
    if (RawLead >= 1.0e-6f)
    {
        // Far enough ahead to use as-is; retail jumps straight to the enqueue.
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
        // DAT_0658aa10 is the tolerance block's [0x00].
        const float Slack = (float)((double)(Gap) - IVP_ToleranceBase());
        const float DeltaTime = Env->delta_time;
        const float EpsScale = IVP_ToleranceEpsScale(); // DAT_0658ab40, == 1.0f

        // Two epsilon ladders; the second test is the low nibble of the
        // estimator's out-code.
        const bool CoarseLadder = (EventMode == 2) || ((Ctx.OutCode & 0x0f) != 0);

        // DAT_063a547c = 1e-4f, DAT_063a5604 = 1e-3f, DAT_063a5608 = 1e-5f,
        // DAT_063a560c = 1e-7f, DAT_063a5464 = 0.1f.
        const float NudgeEpsilon = CoarseLadder
                                       ? (Slack >= 1.0e-6f ? 1.0e-4f : 1.0e-3f)
                                       : (Slack >= 1.0e-6f ? 1.0e-7f : 1.0e-5f);

        // All four arms re-read the environment's current time (env+0xf8)
        // rather than the context copies. The base lives on the x87 stack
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

        // 11. Next-PSI pair re-read (env+0x100 / +0x104); returns on >= 0
        //     (see (a) above), less or unordered enqueues.
        if (((((double)(EventHi) - Env->next_psi_time_base) + EventLo) - Env->next_psi_time_offset) >= 0.0)
            return;
    }

    // 12. ENQUEUE (FUN_06362f90 on the pool pointer at sim_unit_manager+0x08,
    //     key rounded once), then fold the out-code into StateFlags' low byte.
    EventQueueHandle = static_cast<int32_t>(
        Env->sim_unit_manager->EnqueueEvent(this, EventHi, EventLo));
    const uint32_t S = StateFlags;
    StateFlags = S ^ ((S ^ static_cast<uint32_t>(Ctx.OutCode)) & 0xffu);
}

// ---------------------------------------------------------------------------
// IVP_Ledge_Mindist::UpdatePerTick
// ---------------------------------------------------------------------------
// FUN_0634fe60, vtable slot 0 of both 063a55e0 and 063a5878.
//   Narrow phase; invalid (0xc000) -> return; a pending out-code in the low
//   nibble -> reschedule (0, 1); otherwise ramp[(flags >> 22) & 0xff] +
//   DAT_0658ab34 (unrounded) > SeparationGap -> virtual do_impact (slot 8),
//   else (<= or unordered) reschedule (0, 2).
void IVP_Ledge_Mindist::UpdatePerTick()
{
    DispatchNarrowPhaseSolve(); // FUN_06352cf0

    if ((StateFlags & 0xc000u) != 0)
        return;

    if ((StateFlags & 0x0Fu) != 0)
    {
        RescheduleCollisionEvent(0, 1);
        return;
    }

    const uint32_t Index = (StateFlags >> 22) & 0xffu;
    const double Threshold = (double)(IVP_ToleranceRamp(Index)) + IVP_ToleranceBias();
    if (Threshold > (double)(SeparationGap))
        do_impact(); // virtual slot 8
    else
        RescheduleCollisionEvent(0, 2);
}

// ---------------------------------------------------------------------------
// IVP_Mindist_Base::IVP_Mindist_Base(Delegator)
// FUN_0634db70, thiscall, RET 4: IVP_Collision's inlined ctor, the eh vector
// ctor iterator over synapse[2] (FUN_06391ef0; LAB_0634dd00 only stores vtable
// 063a55cc), StateFlags = (x & 0xcfc00000) | 0x0fc00000, vptr 063a55a4,
// +0x5c = 0, +0x04 = 0xffff.
// DEVIATION (determinism): retail's StateFlags store keeps bits 31/30 and
// 29..22 of uninitialised heap memory, and the synapse fields, +0x50..+0x58
// and +0x60..+0x6f are left unwritten until init_mindist / the solver; the
// port zeroes them first.
// ---------------------------------------------------------------------------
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
    for (int32_t I = 0; I < 2; ++I) // port-only (LAB_0634dd00 stores the vptr only)
    {
        synapse[I].HullPoolSlot = 0;
        synapse[I].next = synapse[I].prev = nullptr;
        synapse[I].l_obj = nullptr;
        synapse[I].edge = nullptr;
        synapse[I].mindist_offset = 0;
        synapse[I].status = 0;
    }
    StateFlags = (StateFlags & 0xcfc00000u) | 0x0fc00000u;
    CombinedHullSpread = 0.0f;
    EventQueueHandle = 0xffff;
}

// ---------------------------------------------------------------------------
// IVP_Ledge_Mindist::IVP_Ledge_Mindist(Environment, Delegator)
// FUN_0634dd10, RET 8: base ctor; +0x70 = +0x7c = 0; vptr 063a55e0;
// ++env->sum_of_mindists (+0x6c); ++env->mindists_generated (+0x70).
// DEVIATION (determinism): ManagerNext / ManagerPrev (+0x74 / +0x78) are not
// written by retail here; the port zeroes them.
// ---------------------------------------------------------------------------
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
// IVP_Ledge_Mindist::~IVP_Ledge_Mindist -- FUN_0634dd60 (deleting dtor
// FUN_0634dd40; also run after IVP_Complex_Mindist's dtor 06362b50).
//   Leaves the phantoms if in them, then by the signed 4-bit field at bits
//   18..21: 2 -> remove_invalid_mindist, 3 -> DetachMindist, 4/5 ->
//   remove_hull_mindist, else nothing. Releases both ledges (surface manager
//   slot 8) and notifies the delegator (slot 0). The vptr stores and the eh
//   vector dtor over the synapses (LAB_0634dc50) are the C++ member/base dtors.
// ---------------------------------------------------------------------------
IVP_Ledge_Mindist::~IVP_Ledge_Mindist()
{
    IVP_Environment* const Env = synapse[0].l_obj->environment;
    --Env->sum_of_mindists;
    ++Env->mindists_deleted;
    IVP_Mindist_Manager* const Manager = Env->mindist_manager;

    if ((StateFlags & 0xc00u) != 0)
        IVP_RemoveMindistFromPhantoms(this);

    switch (static_cast<int32_t>(StateFlags << 10) >> 28)
    {
    case 2:
        Manager->remove_invalid_mindist(this);
        break;
    case 3:
        Manager->DetachMindist(this);
        break;
    case 4:
    case 5:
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

// FUN_0634ded0. See the declaration.
const IVP_Compact_Ledge* IVP_Synapse_Real::get_ledge() const
{
    const IVP_Compact_Triangle* const Triangle = reinterpret_cast<const IVP_Compact_Triangle*>(
        reinterpret_cast<uintptr_t>(edge) & ~static_cast<uintptr_t>(0x0F));
    return Triangle->GetCompactLedge();
}

// ---------------------------------------------------------------------------
// IVP_Synapse_Real's IVP_Listener_Hull slots (vtable 063a55cc). Each recovers
// the mindist as `this + (int16)[this+0x18]`.
// ---------------------------------------------------------------------------
// LAB_0634f9e0, RET 8: FUN_0634fa40 with the intrusion value; the hull
// manager argument is not read.
void IVP_Synapse_Real::hull_limit_exceeded_event(IVP_Hull_Manager* /*HullManager*/, float HullIntrusionValue)
{
    get_mindist()->hull_limit_exceeded_event(HullIntrusionValue);
}

// LAB_0634fa00, RET 4: the mindist's scalar deleting destructor, null-tested.
void IVP_Synapse_Real::hull_manager_is_going_to_be_deleted_event(IVP_Hull_Manager* /*HullManager*/)
{
    IVP_Ledge_Mindist* const Mindist = get_mindist();
    if (Mindist != nullptr)
        delete Mindist;
}

// LAB_0634f9c0, RET 8: FUN_0634fa20.
void IVP_Synapse_Real::hull_manager_is_reset(float DeltaTime, float CenterDeltaTime)
{
    get_mindist()->hull_manager_is_reset(DeltaTime, CenterDeltaTime);
}

// Helpers local to this file.
namespace
{
    // FUN_0628be60 (thiscall, RET 0xc): Out = A + B * Scale, one float
    // rounding per component.
    void IVP_PointAddMultiple(Vector& Out, const Vector& A, const Vector& B, float Scale)
    {
        Out.x = (float)((double)(Scale) * B.x + A.x);
        Out.y = (float)((double)(Scale) * B.y + A.y);
        Out.z = (float)((double)(Scale) * B.z + A.z);
    }
} // namespace

// ---------------------------------------------------------------------------
// IVP_Ledge_Mindist::hull_limit_exceeded_event -- FUN_0634fa40, RET 4, the
// library's mindist_hull_limit_exceeded_event.
//   A recursive mindist in hull state (0x3c0000 == 0x100000) goes to 06362d90.
//   Otherwise both cores' positions are extrapolated to now (time of Syn0's
//   environment), and unless StateFlags & 0x30000 the gap is advanced by the
//   hull spread and the change in normal projection:
//     NewGap = (Gap - (S - CombinedHullSpread)) - (SecondaryNormalDot - dot)
//              + HullIntrusionValue.
//   If NewGap > delta_time * SumR * 6.0f (DAT_063a5620), the cached values
//   are updated and both hull pool entries re-keyed by NewGap / SumR * r_i;
//   otherwise (<= or unordered) the mindist is re-filed: remove_hull_mindist,
//   then insert_lazy_mindist when (StateFlags & 0x3000) == 0x1000, else
//   insert_exact_mindist.
//   r_i = (MaxSurfaceRotSpeed + CurrentSpeed) + 1e-10f; r0 rounded, r1 rounded but
//   summed extended.
// ---------------------------------------------------------------------------
void IVP_Ledge_Mindist::hull_limit_exceeded_event(float HullIntrusionValue)
{
    if ((StateFlags & 0x3c0000u) == 0x100000u)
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

    if ((StateFlags & 0x30000u) == 0)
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
    if ((StateFlags & 0x3000u) == 0x1000u)
        Manager->insert_lazy_mindist(this);
    else
        Manager->insert_exact_mindist(this);
}

// ---------------------------------------------------------------------------
// IVP_Ledge_Mindist::init_mindist -- FUN_0634def0, RET 0x10. FUN_0634e070 /
// FUN_0634e090 are IVP_Synapse_Real::init_synapse_real / set_edge.
// ---------------------------------------------------------------------------
// Helpers local to this file.
namespace
{
    // CORE trap of the object-type switch (:0634df0f / :0634dfa2).
    void IVP_InitMindistBadObjectType()
    {
        IVP_CoreTrap();
    }
} // namespace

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
        Object1->surface_manager->add_reference_to_ledge(Edge1->GetCompactLedge()); // slot 7
        break;
    case IVP_BALL: // ball
        // Two balls are ordered by the unsigned dword at +0xa4: Object0 keeps
        // synapse A only when it is a ball too and its value is >= Object1's.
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
        Manager->insert_exact_mindist(this);                  // FUN_0634e9f0
        return;
    }
    StateFlags = (StateFlags & 0xffffdfffu) | 0x1000u;
    Manager->insert_lazy_mindist(this);                       // FUN_0634eb00
}

// ---------------------------------------------------------------------------
// IVP_Compact_Triangle_Init (port name): zeroes a 4-float structure. Retail
// first calls FUN_0635aa10 (`AND [field],0x80000000`) on +0x4/+0x8/+0xc and
// then stores 0 to all four, so those calls have no effect and are omitted.
// Single caller 0x0637a4f0; the owning type (possibly a 4-float Hesse plane)
// is not identified.
extern "C" void* IVP_Compact_Triangle_Init(void* Memory)
{
    float* fields = static_cast<float*>(Memory);
    fields[0] = 0.0f;
    fields[1] = 0.0f;
    fields[2] = 0.0f;
    fields[3] = 0.0f;
    return Memory;
}
