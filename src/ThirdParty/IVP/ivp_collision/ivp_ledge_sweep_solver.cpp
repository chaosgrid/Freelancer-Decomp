// The generic time-of-contact solvers behind the Csys sweep-test driver family (declared in
// ivp_ledge_sweep_solver.h): conservative advancement plus regula-falsi refinement.
//
// Retail: Common.dll (Ipion physics), IVP_Ledge_Sweep_Evaluator.

// The three solvers: RefineContactTime, SearchContactTime and
// SearchContactTimeFromContact.
//
// Conservative advancement: a distance functor called through its one virtual
// method, a step of (distance / relative speed), two lazily-filled 21-entry
// transform caches on a 1/200 s grid, and a regula-falsi bracket refinement.
// They have nothing to do with the LCP solver.
//
// TIME REPRESENTATION. Every "time" is a split IVP_Time {time_base, time_offset}
// passed as two floats, as in the original. time_offset is normalized into
// (-inf, 1.0] with an explicit `while (offset > 1.0f)` loop, kept as a loop
// rather than fmod because its float rounding is observable.
//
// BRANCH POLARITY. SearchContactTime and SearchContactTimeFromContact test the
// SAME comparison on entry with OPPOSITE outcomes -- see
// SearchContactTimeFromContact.
//
// x87 PRECISION. Values the original keeps on the x87 stack are `double` here
// and are rounded to float only where the original stores them; compares on an
// unrounded value compare the double. Every test sends the unordered (NaN)
// case to the same side as the original.
// ============================================================================

#include "ivp_ledge_sweep_solver.h"

#include "../ivp_physics/ivp_real_object.h"
#include "ivp_mindist.h"
#include "ivp_compact_ledge.h"
#include "ivp_compact_ledge_solver.h"
#include "../ivp_utility/ivp_signed_byte.h"

#include <cmath>

// ============================================================================
// IVP_Ledge_Sweep_Evaluator::RefineContactTime
// Sole caller: SearchContactTime.
//
// Regula falsi on the bracket [Lo -> LoDistance, Hi -> HiDistance], solving
// Evaluate(...) == Threshold, with a pull toward the bracket midpoint on every
// 4th iteration against false-position stagnation. The receiver is used only
// for the Evaluate call.
// ============================================================================
// Retail: 0x06369280
void IVP_Ledge_Sweep_Evaluator::RefineContactTime(IVP_Time *OutTime,
                                                  float LoTimeBase, float LoTimeOffset,
                                                  float HiTimeBase, float HiTimeOffset,
                                                  float Threshold,
                                                  float LoDistance, float HiDistance,
                                                  IVP_Real_Object *ObjectA,
                                                  IVP_Real_Object *ObjectB)
{
    // Counts only the iterations that did NOT converge.
    int Iteration = 0;

    // Always equal to (LoTimeBase, LoTimeOffset); the give-up exit reports it.
    float ResultBase = LoTimeBase;
    float ResultOffset = LoTimeOffset;

    for (;;)
    {
        float MidBase = ResultBase;

        // The whole expression stays on the x87 stack; the stored copy is
        // rounded, the > 1.0 test below compares the unrounded value.
        double MidOffsetExt =
            ((((double)(HiTimeBase) - LoTimeBase) + HiTimeOffset) - LoTimeOffset)
                * ((double)(Threshold) - LoDistance)
                / ((double)(HiDistance) - LoDistance)
            + LoTimeOffset;
        float MidOffset = (float)(MidOffsetExt);

        // Unordered skips the normalization; each pass compares the
        // unrounded difference.
        while (MidOffsetExt > 1.0)
        {
            MidBase += 1.0f;
            MidOffsetExt = (double)(MidOffset) - 1.0;
            MidOffset = (float)(MidOffsetExt);
        }

        // Fires on iterations 3, 7, 11, ...
        if ((Iteration & 3) == 3)
        {
            // The give-up exit reports the LOW end of the bracket, not the
            // current midpoint.
            if (Iteration > 0x40)
            {
                OutTime->time_base = ResultBase;
                OutTime->time_offset = ResultOffset;
                return;
            }

            // Pull toward the bracket midpoint: ((Hi - Mid) + (Lo - Mid)) *
            // 0.375f + Mid, on the x87 stack.
            MidOffsetExt =
                ((((((double)(HiTimeBase) - MidBase) + HiTimeOffset) - MidOffset)
                  + ((((double)(LoTimeBase) - MidBase) + LoTimeOffset) - MidOffset))
                 * (double)(0.375f))
                + MidOffset;
            MidOffset = (float)(MidOffsetExt);

            while (MidOffsetExt > 1.0)
            {
                MidBase += 1.0f;
                MidOffsetExt = (double)(MidOffset) - 1.0;
                MidOffset = (float)(MidOffsetExt);
            }
        }

        IVP_Time MidTime;
        MidTime.time_base = MidBase;
        MidTime.time_offset = MidOffset;

        IVP_U_Matrix FrameA;
        IVP_U_Matrix FrameB;
        ObjectA->get_m_world_f_object_at_transform(MidTime, &FrameA);
        ObjectB->get_m_world_f_object_at_transform(MidTime, &FrameB);

        // The evaluator's result stays on the x87 stack for both tests and is
        // rounded only when stored into the moved bracket end.
        const double MidDistanceExt = Evaluate(&FrameA, &FrameB);
        const float MidDistance = (float)(MidDistanceExt);

        // Converged when strictly less OR unordered, hence the negated >=.
        if (!(std::fabs(MidDistanceExt - Threshold) >= (double)(0.003f)))
        {
            OutTime->time_base = MidBase;
            OutTime->time_offset = MidOffset;
            return;
        }

        Iteration = Iteration + 1;

        // Below Threshold (or unordered) moves the HIGH end of the bracket.
        if (!(MidDistanceExt >= Threshold))
        {
            HiDistance = MidDistance;
            HiTimeBase = MidBase;
            HiTimeOffset = MidOffset;
        }
        else
        {
            ResultBase = MidBase;
            ResultOffset = MidOffset;
            LoDistance = MidDistance;
            LoTimeBase = MidBase;
            LoTimeOffset = MidOffset;
        }
    }
}

// ============================================================================
// IVP_Ledge_Sweep_Evaluator::SearchContactTime
//
// Conservative advancement from (CurTimeBase, CurTimeOffset) toward
// (EndTimeBase, EndTimeOffset): while the evaluator's distance is above
// Threshold, advance by up to twice (distance / relative speed), quantized
// down onto a 1/200 s grid, filling both caches' transform slots on demand;
// as soon as the distance drops to or below Threshold, hand the bracket to
// RefineContactTime.
//
// Returns 1 and writes *OutTime when a contact time at or before the end of
// the interval was found, 0 otherwise.
//
// CACHE-SLOT BOUND. The only guard, as in the original, is an exact `== LAST_SLOT`
// test made AFTER the slot has been indexed. Safe only because a step never
// exceeds the remaining interval; a caller passing an interval longer than
// 21/200 s would walk off FrameAtSlot[] into FrameStorage[]. Kept unclamped.
// ============================================================================
// Retail: 0x063694a0
int IVP_Ledge_Sweep_Evaluator::SearchContactTime(float Threshold,
                                                 float CurTimeBase, float CurTimeOffset,
                                                 float EndTimeBase, float EndTimeOffset,
                                                 int StartSlot,
                                                 IVP_Sweep_Frame_Cache *CacheA,
                                                 IVP_Sweep_Frame_Cache *CacheB,
                                                 const float *KnownDistance,
                                                 IVP_Time *OutTime)
{
    // KnownDistance is an optional already-computed distance at the interval
    // start. Slot 0 of both caches is always non-null (IVP_Sweep_Frame_Cache::Init).
    float Distance;
    if (KnownDistance != nullptr)
    {
        Distance = *KnownDistance;
    }
    else
    {
        Distance = (float)(Evaluate(CacheA->FrameAtSlot[0], CacheB->FrameAtSlot[0]));
    }

    // Distance <= Threshold (or unordered) is an immediate hit at the start.
    if (!(Distance > Threshold))
    {
        OutTime->time_base = CurTimeBase;
        OutTime->time_offset = CurTimeOffset;
        return 1;
    }

    int Slot = StartSlot;
    float PrevTimeBase = CurTimeBase;
    float PrevTimeOffset = CurTimeOffset;

    for (;;)
    {
        // Multiplies by IMaxRelativeSpeed rather than dividing by
        // MaxRelativeSpeed.
        const double Step = ((double)(Distance) - Threshold) * IMaxRelativeSpeed;

        // Negative while before the end of the interval. The first test uses
        // the unrounded value, the second the rounded copy.
        const double RemainingExt =
            (((double)(PrevTimeBase) - EndTimeBase) + PrevTimeOffset) - EndTimeOffset;
        const float Remaining = (float)(RemainingExt);

        // One conservative step already overshoots the end: no contact inside.
        if (RemainingExt + Step > 0.0)
        {
            return 0;
        }

        const double DoubledStep = Step + Step;

        double Advance;

        // Two steps would overshoot: jump to the end of the interval plus 0.003.
        if ((double)(Remaining) + DoubledStep > 0.0)
        {
            Advance = ((((double)(EndTimeBase) - PrevTimeBase) + EndTimeOffset) - PrevTimeOffset) +
                      (double)(0.003f);
        }
        else
        {
            Advance = DoubledStep;

            // Negative or unordered clamps to 0.
            if (!(Advance >= 0.0))
            {
                Advance = 0.0;
            }
        }

        // Quantize onto the 1/200 s grid, truncating, at least one grid step.
        int StepCount = static_cast<int>(Advance * (double)(200.0f));
        if (StepCount < 1)
        {
            StepCount = 1;
        }

        Slot = Slot + StepCount;

        // The offset sum is rounded when stored but compared unrounded.
        float NewTimeBase = PrevTimeBase;
        double NewTimeOffsetExt =
            (double)(StepCount) * (double)(0.005f) + PrevTimeOffset;
        float NewTimeOffset = (float)(NewTimeOffsetExt);
        while (NewTimeOffsetExt > 1.0)
        {
            NewTimeBase += 1.0f;
            NewTimeOffsetExt = (double)(NewTimeOffset) - 1.0;
            NewTimeOffset = (float)(NewTimeOffsetExt);
        }

        IVP_Time SlotTime;
        SlotTime.time_base = NewTimeBase;
        SlotTime.time_offset = NewTimeOffset;

        // CacheA is filled first; the stored pointer is always the cache's own
        // inline storage for that slot.
        if (CacheA->FrameAtSlot[Slot] == nullptr)
        {
            CacheA->FrameAtSlot[Slot] = &CacheA->FrameStorage[Slot];
            CacheA->Object->get_m_world_f_object_at_transform(SlotTime,
                                                             &CacheA->FrameStorage[Slot]);
        }

        // CacheA's pointer is read BEFORE CacheB's slot is filled.
        IVP_U_Matrix *FrameA = CacheA->FrameAtSlot[Slot];

        if (CacheB->FrameAtSlot[Slot] == nullptr)
        {
            CacheB->FrameAtSlot[Slot] = &CacheB->FrameStorage[Slot];
            CacheB->Object->get_m_world_f_object_at_transform(SlotTime,
                                                             &CacheB->FrameStorage[Slot]);
        }

        const double NewDistanceExt = Evaluate(FrameA, CacheB->FrameAtSlot[Slot]);
        const float NewDistance = (float)(NewDistanceExt);

        // NewDistance <= Threshold (or unordered): [Prev, New] straddles the contact.
        if (!(NewDistanceExt > Threshold))
        {
            // The refined time overwrites (CurTimeBase, CurTimeOffset).
            IVP_Time Refined;
            RefineContactTime(&Refined, PrevTimeBase, PrevTimeOffset,
                              NewTimeBase, NewTimeOffset, Threshold,
                              Distance, NewDistance,
                              CacheA->Object, CacheB->Object);
            CurTimeBase = Refined.time_base;
            CurTimeOffset = Refined.time_offset;

            // The refined time landed strictly past the end.
            if ((((double)(CurTimeBase) - EndTimeBase) + CurTimeOffset) - EndTimeOffset > 0.0)
            {
                return 0;
            }

            OutTime->time_base = CurTimeBase;
            OutTime->time_offset = CurTimeOffset;
            return 1;
        }

        // Exact equality with the last slot -- see CACHE-SLOT BOUND above.
        if (Slot == IVP_Sweep_Frame_Cache::LAST_SLOT)
        {
            return 0;
        }

        PrevTimeBase = NewTimeBase;
        PrevTimeOffset = NewTimeOffset;
        Distance = NewDistance;
    }
}

// ============================================================================
// IVP_Ledge_Sweep_Evaluator::SearchContactTimeFromContact
//
// The entry point most driver passes call. It handles bodies ALREADY within
// Threshold at the interval start, where SearchContactTime would report an
// immediate hit at t0.
//
// The entry test is the mirror of SearchContactTime's: bodies that start
// APART are delegated to SearchContactTime; bodies that start TOUCHING run
// the loop below.
//
// The loop walks forward while the separation keeps growing inside Threshold
// and stops once it stops growing (NewDistance <= the distance at t0),
// reporting the PREVIOUS grid time. If the separation leaves the Threshold
// band, the rest of the interval goes to SearchContactTime from the slot
// reached, re-using the measured distance.
//
// Differences from SearchContactTime's stepping:
//   * the step is measured against InnerThreshold, not Threshold;
//   * the step is NOT doubled, and an overshoot jumps to the end of the
//     interval rather than returning 0;
//   * it divides by MaxRelativeSpeed instead of multiplying by
//     IMaxRelativeSpeed; the drivers set IMaxRelativeSpeed =
//     1.0f / MaxRelativeSpeed, so the two agree.
// ============================================================================
// Retail: 0x06369720
int IVP_Ledge_Sweep_Evaluator::SearchContactTimeFromContact(float Threshold, float InnerThreshold,
                                                            float CurTimeBase, float CurTimeOffset,
                                                            float EndTimeBase, float EndTimeOffset,
                                                            IVP_Sweep_Frame_Cache *CacheA,
                                                            IVP_Sweep_Frame_Cache *CacheB,
                                                            const float *KnownDistance,
                                                            IVP_Time *OutTime)
{
    float Distance;
    if (KnownDistance != nullptr)
    {
        Distance = *KnownDistance;
    }
    else
    {
        Distance = (float)(Evaluate(CacheA->FrameAtSlot[0], CacheB->FrameAtSlot[0]));
    }

    if (Distance > Threshold)
    {
        return SearchContactTime(Threshold, CurTimeBase, CurTimeOffset,
                                 EndTimeBase, EndTimeOffset, 0,
                                 CacheA, CacheB, &Distance, OutTime);
    }

    // The reciprocal is rounded to float before use.
    float InvSpeed = 1.0f / MaxRelativeSpeed;
    int Slot = 0;
    float PrevTimeBase = CurTimeBase;
    float PrevTimeOffset = CurTimeOffset;

    // Strictly negative OR unordered enters the loop.
    if ((((double)(CurTimeBase) - EndTimeBase) + CurTimeOffset) - EndTimeOffset >= 0.0)
    {
        return 0;
    }

    // From the second iteration on this is the evaluator's unrounded result
    // left on the x87 stack, hence double.
    double CurDistance = Distance;

    for (;;)
    {
        // Step, Remaining and their sum all stay on the x87 stack.
        const double Step = (CurDistance - InnerThreshold) * InvSpeed;
        const double Remaining = (((double)(PrevTimeBase) - EndTimeBase) + PrevTimeOffset) - EndTimeOffset;

        double Advance;

        // Overshoot jumps to the end of the interval.
        if (Remaining + Step > 0.0)
        {
            Advance = ((((double)(EndTimeBase) - PrevTimeBase) + EndTimeOffset) - PrevTimeOffset) +
                      (double)(0.003f);
        }
        else
        {
            Advance = Step;

            // Negative or unordered clamps to 0, as in SearchContactTime.
            if (!(Advance >= 0.0))
            {
                Advance = 0.0;
            }
        }

        int StepCount = static_cast<int>(Advance * (double)(200.0f));
        if (StepCount < 1)
        {
            StepCount = 1;
        }

        // Unlike SearchContactTime, base and offset both stay on the x87 stack
        // through the normalization loop and are rounded only after it.
        double WorkTimeBaseExt = PrevTimeBase;
        double WorkTimeOffsetExt =
            (double)(StepCount) * (double)(0.005f) + PrevTimeOffset;
        while (WorkTimeOffsetExt > 1.0)
        {
            WorkTimeBaseExt += 1.0;
            WorkTimeOffsetExt -= 1.0;
        }
        const float WorkTimeBase = (float)(WorkTimeBaseExt);
        const float WorkTimeOffset = (float)(WorkTimeOffsetExt);

        // No `Slot == LAST_SLOT` guard in this function, as in the original;
        // the bound rests on Advance never exceeding the remaining interval.
        Slot = Slot + StepCount;

        IVP_Time SlotTime;
        SlotTime.time_base = WorkTimeBase;
        SlotTime.time_offset = WorkTimeOffset;

        if (CacheA->FrameAtSlot[Slot] == nullptr)
        {
            CacheA->FrameAtSlot[Slot] = &CacheA->FrameStorage[Slot];
            CacheA->Object->get_m_world_f_object_at_transform(SlotTime,
                                                             &CacheA->FrameStorage[Slot]);
        }

        IVP_U_Matrix *FrameA = CacheA->FrameAtSlot[Slot];

        if (CacheB->FrameAtSlot[Slot] == nullptr)
        {
            CacheB->FrameAtSlot[Slot] = &CacheB->FrameStorage[Slot];
            CacheB->Object->get_m_world_f_object_at_transform(SlotTime,
                                                             &CacheB->FrameStorage[Slot]);
        }

        // Kept unrounded for both tests and for the next iteration.
        const double NewDistanceExt = Evaluate(FrameA, CacheB->FrameAtSlot[Slot]);

        // Separated past the band: the rest is an ordinary approach search.
        if (NewDistanceExt > Threshold)
        {
            if ((((double)(WorkTimeBase) - EndTimeBase) + WorkTimeOffset) - EndTimeOffset > 0.0)
            {
                return 0;
            }

            // The handed-over distance is the float.
            float NewDistance = (float)(NewDistanceExt);

            // Continues from the slot already reached, not from 0.
            return SearchContactTime(Threshold, WorkTimeBase, WorkTimeOffset,
                                     EndTimeBase, EndTimeOffset, Slot,
                                     CacheA, CacheB, &NewDistance, OutTime);
        }

        // Separation stopped growing: report the PREVIOUS grid time.
        if (!(NewDistanceExt > Distance)) // <= or unordered
        {
            OutTime->time_base = PrevTimeBase;
            OutTime->time_offset = PrevTimeOffset;
            return 1;
        }

        PrevTimeBase = WorkTimeBase;
        PrevTimeOffset = WorkTimeOffset;

        // Loop while strictly before the end OR unordered.
        if ((((double)(WorkTimeBase) - EndTimeBase) + WorkTimeOffset) - EndTimeOffset >= 0.0)
        {
            return 0;
        }

        CurDistance = NewDistanceExt;
    }
}

// ============================================================================
// IVP_Sweep_Frame_Cache::Init
//
// Every sweep driver seeds one cache per object.
//
//   flags low byte >= 8 (non-moving): all 21 slots point at the SAME prepared
//        frame, Source->WorldTransform, so the lazy-fill path never fires.
//   <  8 (moving): slots 20..1 are nulled and only slot 0 is seeded; the
//        solvers fill the rest on demand into FrameStorage.
//
// Either way slot 0 is valid, which is why the solvers read FrameAtSlot[0]
// with no null check.
// ============================================================================
// Retail: 0x0635de90
void IVP_Sweep_Frame_Cache::Init(IVP_NarrowPhaseCacheSlot *Source)
{
    this->Object = Source->Owner;
    this->Core = this->Object->core;

    // The test is on the signed low byte of flags. IVP_SignedLowByte keeps
    // the compiler from folding it into a whole-dword compare, which would
    // send a moving ship (flags 0x101) down the static branch and the sweep
    // would never find the contact (ivp_signed_byte.h).
    const int32_t MovementByte = IVP_SignedLowByte(this->Object->flags);

    IVP_U_Matrix *const PreparedFrame = &Source->WorldTransform;

    if (MovementByte < IVP_MT_NOT_SIM)
    {
        for (int SlotIndex = LAST_SLOT; SlotIndex >= 1; --SlotIndex)
        {
            this->FrameAtSlot[SlotIndex] = 0;
        }
        this->FrameAtSlot[0] = PreparedFrame;
    }
    else
    {
        for (int SlotIndex = LAST_SLOT; SlotIndex >= 0; --SlotIndex)
        {
            this->FrameAtSlot[SlotIndex] = PreparedFrame;
        }
    }

    this->LastRefreshTick = Source->LastRefreshTick;
}

// ============================================================================
// THE DRIVER LAYER
// ============================================================================
//
// The tolerances come from the global mindist settings block G_IVP_MindistSettings
// (ivp_mindist_settings.h): real_coll_dist is the tolerance base,
// mindist_change_force_dist the bias, and IVP_MindistSettingsRamp reads the ramp.
#include "../ivp_physics/ivp_mindist_settings.h"

// Types and helpers local to this file.
namespace
{
    float SweepToleranceRamp(uint32_t Index) { return IVP_MindistSettingsRamp(Index); }
    float SweepToleranceBase() { return G_IVP_MindistSettings.real_coll_dist; }
    float SweepToleranceBias() { return G_IVP_MindistSettings.mindist_change_force_dist; }

    // ------------------------------------------------------------------------
    // The evaluator EstimateBallVsLedgeFaceContact installs; there is no
    // shared base class beyond IVP_Ledge_Sweep_Evaluator (see the header).
    //   PointA   x, y, z zeroed explicitly.
    //   Normal   face normal, normalized in place.
    //   Anchor   the feature edge's own start vertex.
    // ------------------------------------------------------------------------
    class IVP_Sweep_PointPlane_Evaluator : public IVP_Ledge_Sweep_Evaluator
    {
    public:
        IVP_U_Point PointA;
        IVP_U_Point Normal;
        IVP_U_Point Anchor;

        // Signed distance of a point on A from a plane carried by B:
        //   Position = FrameA->vmult4(PointA)
        //   Anchor   = FrameB->vmult4(Anchor)           // inlined
        //   Normal   = FrameB->vmult (Normal)           // inlined
        //   return dot(Position - Anchor, Normal)
        // The inlined transforms do NOT round like vmult4: Anchor x/y are
        // rounded to float after two terms, Anchor.z stays extended to the final
        // subtraction; each Normal component has its own association order.
        // Retail: 0x0635d5b0
        double Evaluate(const IVP_U_Matrix *FrameA, const IVP_U_Matrix *FrameB) const override
        {
            IVP_U_Point Position;
            FrameA->vmult4(&PointA, &Position);

            const IVP_U_Point *P34 = &Anchor;
            const double Px = P34->k[0];
            const double Py = P34->k[1];
            const double Pz = P34->k[2];
            float Tx = (float)(FrameB->rows[0].k[0] * Px);
            float Ty = (float)(FrameB->rows[1].k[0] * Px);
            double Ez = Px * FrameB->rows[2].k[0];
            Tx = (float)(FrameB->rows[0].k[1] * Py + Tx);
            Ty = (float)(FrameB->rows[1].k[1] * Py + Ty);
            Ez = Ez + FrameB->rows[2].k[1] * Py;
            const float AnchorX = (float)((FrameB->rows[0].k[2] * Pz + Tx) + FrameB->vv.k[0]);
            const float AnchorY = (float)((FrameB->rows[1].k[2] * Pz + Ty) + FrameB->vv.k[1]);
            const double AnchorZ = (Ez + FrameB->rows[2].k[2] * Pz) + FrameB->vv.k[2];

            const IVP_U_Point *P24 = &Normal;
            const float NormalX = (float)(((double)(FrameB->rows[0].k[0]) * P24->k[0] +
                                                      (double)(FrameB->rows[0].k[2]) * P24->k[2]) +
                                                     (double)(FrameB->rows[0].k[1]) * P24->k[1]);
            const float NormalY = (float)(((double)(FrameB->rows[1].k[0]) * P24->k[0] +
                                                      (double)(FrameB->rows[1].k[2]) * P24->k[2]) +
                                                     (double)(FrameB->rows[1].k[1]) * P24->k[1]);
            const float NormalZ = (float)(((double)(FrameB->rows[2].k[1]) * P24->k[1] +
                                                      (double)(FrameB->rows[2].k[0]) * P24->k[0]) +
                                                     (double)(FrameB->rows[2].k[2]) * P24->k[2]);

            const float DeltaX = Position.k[0] - AnchorX;
            const float DeltaY = Position.k[1] - AnchorY;
            const double DeltaZ = (double)(Position.k[2]) - AnchorZ;
            return (DeltaZ * NormalZ + (double)(DeltaY) * NormalY) + (double)(DeltaX) * NormalX;
        }
    };

    // ------------------------------------------------------------------------
    // The second evaluator EstimateLedgeVertexVsLedgeFaceContact installs. Two
    // vectors, and the speed bound differs from the first evaluator's.
    //   Direction  the unit edge direction
    //   Normal     a copy of the first evaluator's normal
    // ------------------------------------------------------------------------
    class IVP_Sweep_EdgeNormal_Evaluator : public IVP_Ledge_Sweep_Evaluator
    {
    public:
        IVP_U_Point Direction;
        IVP_U_Point Normal;

        // Normal rotated by FrameB, re-expressed in FrameA's local
        // space (vimult), then dotted with the fixed local Direction.
        // The original's association order, returned unrounded.
        // Retail: 0x0635da20
        double Evaluate(const IVP_U_Matrix *FrameA, const IVP_U_Matrix *FrameB) const override
        {
            const IVP_U_Point *P0 = &Direction;
            const IVP_U_Point *P1 = &Normal;
            IVP_U_Point Local1, Local2;
            FrameB->vmult(P1, &Local1);
            FrameA->vimult(&Local1, &Local2);
            return ((double)(Local2.k[1]) * P0->k[1] + (double)(Local2.k[2]) * P0->k[2]) +
                   (double)(Local2.k[0]) * P0->k[0];
        }
    };

    // ------------------------------------------------------------------------
    // The three evaluators EstimateLedgeEdgeVsLedgeEdgeContact installs.
    // ------------------------------------------------------------------------

    // Evaluator 1: skew-line edge-edge separation.
    //   Scale  +-1.0f, the sign of the side the objects separate towards
    class IVP_Sweep_EdgeEdge_Evaluator : public IVP_Ledge_Sweep_Evaluator
    {
    public:
        IVP_U_Point PositionA;
        IVP_U_Point DirectionA;
        IVP_U_Point PositionB;
        IVP_U_Point DirectionB;
        float Scale;

        // The signed distance between two skew lines along their common
        // perpendicular, times Scale.
        //   Axis = cross(WorldDirectionA, WorldDirectionB)
        //   return (dot(Axis, WorldPositionA) - dot(Axis, WorldPositionB))
        //              * (1.0f / sqrtf(Axis.quad_length())) * Scale;
        // Two dots subtracted, not one dot of the difference (they differ in
        // float). Numerator and QuadLength rounded to float, the result unrounded.
        // Retail: 0x0635e080
        double Evaluate(const IVP_U_Matrix *FrameA, const IVP_U_Matrix *FrameB) const override
        {
            IVP_U_Point WorldPositionA;
            IVP_U_Point WorldDirectionA;
            IVP_U_Point WorldPositionB;
            IVP_U_Point WorldDirectionB;
            FrameA->vmult(&DirectionA, &WorldDirectionA);
            FrameA->vmult4(&PositionA, &WorldPositionA);
            FrameB->vmult(&DirectionB, &WorldDirectionB);
            FrameB->vmult4(&PositionB, &WorldPositionB);

            IVP_U_Point Axis;
            Axis.calc_cross_product(&WorldDirectionA, &WorldDirectionB);

            const double DotA = ((double)(Axis.k[2]) * WorldPositionA.k[2] +
                                 (double)(Axis.k[1]) * WorldPositionA.k[1]) +
                                (double)(WorldPositionA.k[0]) * Axis.k[0];
            const double DotB = ((double)(Axis.k[2]) * WorldPositionB.k[2] +
                                 (double)(Axis.k[1]) * WorldPositionB.k[1]) +
                                (double)(WorldPositionB.k[0]) * Axis.k[0];
            const float Numerator = (float)(DotA - DotB);
            const float QuadLength = (float)(
                ((double)(Axis.k[1]) * Axis.k[1] + (double)(Axis.k[2]) * Axis.k[2]) +
                (double)(Axis.k[0]) * Axis.k[0]);
            return (IVP_InvSqrtFloat(QuadLength) * Numerator) * Scale;
        }
    };

    // Evaluator 2, the parallel-edge guard (the squared cross-product
    // length whose reciprocal square root evaluator 1 divides by).
    //   DirectionA  copied from evaluator 1's DirectionA
    //   DirectionB  copied from evaluator 1's DirectionB
    // A separate class from IVP_Sweep_EdgeNormal_Evaluator in the original,
    // though the fields match.
    class IVP_Sweep_EdgeParallel_Evaluator : public IVP_Ledge_Sweep_Evaluator
    {
    public:
        IVP_U_Point DirectionA;
        IVP_U_Point DirectionB;

        // |cross(FrameA->vmult(DirectionA), FrameB->vmult(DirectionB))|^2, the
        // parallel-edge guard for evaluator 1 (the quantity it divides by).
        // Rotation-only transforms; result unrounded.
        // Retail: 0x0635e160
        double Evaluate(const IVP_U_Matrix *FrameA, const IVP_U_Matrix *FrameB) const override
        {
            IVP_U_Point WorldDirectionA;
            IVP_U_Point WorldDirectionB;
            FrameA->vmult(&DirectionA, &WorldDirectionA);
            FrameB->vmult(&DirectionB, &WorldDirectionB);

            IVP_U_Point Axis;
            Axis.calc_cross_product(&WorldDirectionA, &WorldDirectionB);
            return ((double)(Axis.k[2]) * Axis.k[2] + (double)(Axis.k[1]) * Axis.k[1]) +
                   (double)(Axis.k[0]) * Axis.k[0];
        }
    };

    // Evaluator 3, `dot(FrameA->vmult(Direction), FrameB->vmult(Normal))`.
    //   Direction  rewritten every loop iteration
    //   Normal     face normal, normalized
    // Another separate class in the original with the same fields.
    class IVP_Sweep_EdgeFace_Evaluator : public IVP_Ledge_Sweep_Evaluator
    {
    public:
        IVP_U_Point Direction;
        IVP_U_Point Normal;

        // dot(FrameA->vmult(Direction), FrameB->vmult(Normal)); the original's
        // association order, returned unrounded.
        // Retail: 0x0635d6d0
        double Evaluate(const IVP_U_Matrix *FrameA, const IVP_U_Matrix *FrameB) const override
        {
            const IVP_U_Point *P0 = &Direction;
            const IVP_U_Point *P1 = &Normal;
            IVP_U_Point Local1, Local2;
            FrameA->vmult(P0, &Local1);
            FrameB->vmult(P1, &Local2);
            return ((double)(Local1.k[2]) * Local2.k[2] + (double)(Local1.k[1]) * Local2.k[1]) +
                   (double)(Local2.k[0]) * Local1.k[0];
        }
    };

    // ------------------------------------------------------------------------
    // The two further evaluators EstimateLedgeVertexVsLedgeEdgeContact
    // installs; its middle pass reuses IVP_Sweep_PointPlane_Evaluator
    // unchanged.
    //
    // The original builds ONE object and switches its class per pass. C++
    // cannot do that, so the port uses three locals; every field a later pass
    // reads is freshly written before use, so nothing carries over.
    // ------------------------------------------------------------------------

    // Pass 1's evaluator.
    //   Bias       (Ramp + CombinedRadius) * 0.5f
    //   PointA     side A's feature vertex, A-local
    //   PointB     side B's feature vertex, B-local
    //   DirectionB side B's unit edge direction, B-local
    //   MeasureB   the moment direction, B-local
    class IVP_Sweep_VertexEdgeMoment_Evaluator : public IVP_Ledge_Sweep_Evaluator
    {
    public:
        float Bias;
        IVP_U_Point PointA;
        IVP_U_Point PointB;
        IVP_U_Point DirectionB;
        IVP_U_Point MeasureB;

        //   Delta  = FrameB->vmult4(PointB) - FrameA->vmult4(PointA)
        //   Moment = cross(Delta, WorldDirectionB)      // WorldDirectionB = vmult(DirectionB)
        //   Limit  = Moment.real_length()
        //   Value  = dot(Moment, WorldMeasureB) + Bias  // WorldMeasureB = vmult(MeasureB)
        //   return (Value < Limit) ? Value : Limit;
        // Retail: 0x0635d950
        double Evaluate(const IVP_U_Matrix *FrameA, const IVP_U_Matrix *FrameB) const override
        {
            IVP_U_Point PositionA;
            IVP_U_Point PositionB;
            IVP_U_Point WorldDirectionB;
            IVP_U_Point WorldMeasureB;
            FrameA->vmult4(&PointA, &PositionA);
            FrameB->vmult4(&PointB, &PositionB);
            FrameB->vmult(&DirectionB, &WorldDirectionB);
            FrameB->vmult(&MeasureB, &WorldMeasureB);

            IVP_U_Point Delta;
            Delta.subtract(&PositionB, &PositionA);

            // Limit stays unrounded; Value is compared extended but returned as
            // its float copy.
            IVP_U_Point Moment;
            Moment.calc_cross_product(&Delta, &WorldDirectionB);

            const double Limit = Moment.real_length();
            const double Value = (((double)(Moment.k[2]) * WorldMeasureB.k[2] +
                                   (double)(Moment.k[1]) * WorldMeasureB.k[1]) +
                                  (double)(WorldMeasureB.k[0]) * Moment.k[0]) +
                                 Bias;
            if (Value < Limit)
            {
                return (float)(Value);
            }
            return Limit;
        }
    };

    // Pass 3's evaluator.
    //   PositionA  side A's feature vertex, A-local
    //   DirectionA the current fan edge's unit direction, A-local
    //   PositionB  side B's feature vertex, B-local
    //   DirectionB side B's unit edge direction, B-local
    // Not IVP_Sweep_EdgeEdge_Evaluator: a different distance, and no Scale.
    class IVP_Sweep_EdgeFanEdge_Evaluator : public IVP_Ledge_Sweep_Evaluator
    {
    public:
        IVP_U_Point PositionA;
        IVP_U_Point DirectionA;
        IVP_U_Point PositionB;
        IVP_U_Point DirectionB;

        //   Delta = FrameA->vmult4(PositionA) - FrameB->vmult4(PositionB)
        //   Perp  = normize(cross(cross(WorldDirectionB, Delta), WorldDirectionB))
        //   return dot(WorldDirectionA, Perp)      // WorldDirectionA/B = vmult of DirectionA/B
        // Perp is the unit direction from B's edge towards A's. Both crosses are
        // inlined with mixed float/extended intermediates; normize leaves a
        // below-epsilon Perp unchanged.
        // Retail: 0x0635d830
        double Evaluate(const IVP_U_Matrix *FrameA, const IVP_U_Matrix *FrameB) const override
        {
            IVP_U_Point WorldPositionA;
            IVP_U_Point WorldDirectionA;
            IVP_U_Point WorldPositionB;
            IVP_U_Point WorldDirectionB;
            FrameA->vmult4(&PositionA, &WorldPositionA);
            FrameA->vmult(&DirectionA, &WorldDirectionA);
            FrameB->vmult4(&PositionB, &WorldPositionB);
            FrameB->vmult(&DirectionB, &WorldDirectionB);

            const double Dx = (double)(WorldPositionA.k[0]) - WorldPositionB.k[0];
            const double Dy = (double)(WorldPositionA.k[1]) - WorldPositionB.k[1];
            const double Dz = (double)(WorldPositionA.k[2]) - WorldPositionB.k[2];
            const double Bx = WorldDirectionB.k[0];
            const double By = WorldDirectionB.k[1];
            const double Bz = WorldDirectionB.k[2];

            const float Cx = (float)(Dz * By - Bz * Dy);
            const float Cy = (float)(Bz * Dx - Dz * Bx);
            const double Cz = Dy * Bx - By * Dx;

            const float T1 = (float)(By * Cx);
            const float T2 = (float)((double)(Cy) * Bx);

            IVP_U_Point Perpendicular;
            Perpendicular.k[0] = (float)((double)(Cy) * Bz - Cz * By);
            Perpendicular.k[1] = (float)(Cz * Bx - Bz * Cx);
            Perpendicular.k[2] = (float)((double)(T1) - T2);
            Perpendicular.normize();

            return ((double)(WorldDirectionA.k[2]) * Perpendicular.k[2] +
                    (double)(WorldDirectionA.k[1]) * Perpendicular.k[1]) +
                   (double)(Perpendicular.k[0]) * WorldDirectionA.k[0];
        }
    };

    // ------------------------------------------------------------------------
    // Length of Point, returned unrounded. The (x*x + y*y) + z*z
    // association order is the original's.
    // ------------------------------------------------------------------------
    // Retail: 0x06347e60
    double SweepPointLength(const IVP_U_Float_Point *Point)
    {
        return std::sqrt(((double)(Point->X) * Point->X
                          + (double)(Point->Y) * Point->Y)
                         + (double)(Point->Z) * Point->Z);
    }

    // ------------------------------------------------------------------------
    // The single evaluator EstimateBallVsBallContact installs.
    //   PointA   zeroed
    //   PointB   zeroed
    //   Axis     the normalized centre-to-centre direction
    // Not IVP_Sweep_PointPlane_Evaluator: this one reads Axis as an
    // UNTRANSFORMED direction, where the point-plane evaluator pushes its
    // Anchor through FrameB as a point.
    // ------------------------------------------------------------------------
    class IVP_Sweep_CenterDistance_Evaluator : public IVP_Ledge_Sweep_Evaluator
    {
    public:
        IVP_U_Point PointA;
        IVP_U_Point PointB;
        IVP_U_Point Axis;

        //   Delta     = FrameB->vmult4(PointB) - FrameA->vmult4(PointA)
        //   Projected = dot(Delta, Axis) * 1.2f        // Axis read RAW, untransformed
        //   return (fabsf(Projected) * Projected < Delta.quad_length())
        //              ? Projected : sqrtf(Delta.quad_length());
        // i.e. min(Projected, |Delta|) without a branch on the sign: a negative
        // Projected is always returned. Unordered takes the square root.
        // QuadLength is rounded to float, the rest extended.
        // Retail: 0x0635d720
        double Evaluate(const IVP_U_Matrix *FrameA, const IVP_U_Matrix *FrameB) const override
        {
            IVP_U_Point PositionA;
            IVP_U_Point PositionB;
            FrameA->vmult4(&PointA, &PositionA);
            FrameB->vmult4(&PointB, &PositionB);

            const double DeltaX = (double)(PositionB.k[0]) - PositionA.k[0];
            const double DeltaY = (double)(PositionB.k[1]) - PositionA.k[1];
            const double DeltaZ = (double)(PositionB.k[2]) - PositionA.k[2];
            const float QuadLength = (float)((DeltaY * DeltaY + DeltaZ * DeltaZ) + DeltaX * DeltaX);

            const IVP_U_Point *Direction = &Axis;
            const double Projected = ((DeltaY * Direction->k[1] + DeltaZ * Direction->k[2]) + DeltaX * Direction->k[0]) *
                                     (double)(1.2f);
            if (std::fabs(Projected) * Projected < QuadLength)
            {
                return Projected;
            }
            return std::sqrt((double)(QuadLength));
        }
    };

    // ------------------------------------------------------------------------
    // The fan-walk evaluator EstimateLedgeVertexVsLedgeVertexContact and
    // EstimateBallVsLedgeVertexContact install for their second pass. Same
    // fields as PointPlane and CenterDistance, but its third vector goes
    // through FrameB with vmult (a direction) where PointPlane uses vmult4 and
    // CenterDistance none.
    //
    //   PointOther  the OTHER side's feature vertex, in that side's local
    //               frame, transformed by FrameA
    //   PointSelf   this side's own feature vertex, transformed by FrameB
    //   Direction   the current fan edge's unit direction, this side's
    //               local frame, rotated by FrameB
    // Evaluate returns dot(PointSelf_world - PointOther_world, Direction_world).
    // ------------------------------------------------------------------------
    class IVP_Sweep_VertexFanEdge_Evaluator : public IVP_Ledge_Sweep_Evaluator
    {
    public:
        IVP_U_Point PointOther;
        IVP_U_Point PointSelf;
        IVP_U_Point Direction;

        // dot(FrameB->vmult4(PointSelf) - FrameA->vmult4(PointOther),
        // FrameB->vmult(Direction)) -- the point-plane distance with the
        // difference reversed. Delta extended, result unrounded.
        // Retail: 0x0635d7b0
        double Evaluate(const IVP_U_Matrix *FrameA, const IVP_U_Matrix *FrameB) const override
        {
            IVP_U_Point PositionA;
            IVP_U_Point PositionB;
            IVP_U_Point Normal;
            FrameA->vmult4(&PointOther, &PositionA);
            FrameB->vmult4(&PointSelf, &PositionB);
            FrameB->vmult(&Direction, &Normal);

            const double DeltaX = (double)(PositionB.k[0]) - PositionA.k[0];
            const double DeltaY = (double)(PositionB.k[1]) - PositionA.k[1];
            const double DeltaZ = (double)(PositionB.k[2]) - PositionA.k[2];
            return (DeltaZ * Normal.k[2] + DeltaY * Normal.k[1]) + DeltaX * Normal.k[0];
        }
    };
} // namespace

// ============================================================================
// IVP_Sweep_Estimator_Context::EstimateBallVsLedgeFaceContact
// Sole caller: IVP_SweepEstimate_BallVsLedge's face arm.
//
// Contact-time estimate between object A treated as a POINT (its frame
// origin: the evaluator's local point is literal (0,0,0)) and one triangle
// face of B's compact ledge (anchor = the feature edge's start vertex,
// normal = the face normal, both B-local).
//
// FeatureEdge is the RAW tagged edge pointer (the dispatcher masks a separate
// temporary only to find the ledge). CacheA is seeded from SourceA directly,
// CacheB from SideB->Source -- the asymmetry is the original's.
// ============================================================================
// Retail: 0x0635df00
void IVP_Sweep_Estimator_Context::EstimateBallVsLedgeFaceContact(
    const IVP_Compact_Edge *FeatureEdge, IVP_NarrowPhaseCacheSlot *SourceA, FIVP_Sweep_Ledge_Side *SideB)
{
    IVP_Sweep_Frame_Cache CacheA;
    CacheA.Init(SourceA);

    IVP_Sweep_Frame_Cache CacheB;
    CacheB.Init(SideB->Source);

    // SideB->Points is the ledge's already-resolved point array.
    const IVP_Compact_Edge *const Edge = FeatureEdge;
    const IVP_U_Float_Point *const PointArray =
        SideB->Points;
    const IVP_U_Float_Point *const Vertex = PointArray + Edge->GetStartPointIndex();

    IVP_Sweep_PointPlane_Evaluator Evaluator;

    Evaluator.PointA.set(0.0f, 0.0f, 0.0f);

    Evaluator.Anchor.set(Vertex->X, Vertex->Y, Vertex->Z);

    // normize's return is ignored, so a zero-area triangle leaves the normal
    // unnormalized rather than zeroed.
    IVP_Compact_Ledge_Solver::calc_hesse_vec_object_not_normized(
        Edge, SideB->Ledge, &Evaluator.Normal);
    Evaluator.Normal.normize();

    // A zero ClosingBound yields an unguarded infinity, as in the original.
    Evaluator.MaxRelativeSpeed = this->ClosingBound;
    Evaluator.IMaxRelativeSpeed = 1.0f / Evaluator.MaxRelativeSpeed;

    const IVP_Ledge_Mindist *const LedgeMindist = this->Mindist;

    const float CombinedRadius = LedgeMindist->CombinedRadius;

    // Same ramp index as IVP_Ledge_Mindist::RescheduleCollisionEvent
    // (ivp_mindist.cpp).
    const uint32_t RampIndex = (LedgeMindist->StateFlags >> IVP_Mindist_Base::COLL_DIST_SELECTOR_SHIFT) & 0xff;
    const float Ramp = SweepToleranceRamp(RampIndex);

    const float InnerThreshold = CombinedRadius * 0.5f + SweepToleranceBase();

    // The distance known at the interval start: SeparationGap is |Delta| minus
    // the combined radius, so this restores the raw separation.
    float KnownDistance = CombinedRadius + LedgeMindist->SeparationGap;

    const float Threshold = Ramp + CombinedRadius;

    const int Hit = Evaluator.SearchContactTimeFromContact(
        Threshold, InnerThreshold,
        this->NowBase, this->NowOffset,
        this->NextBase, this->NextOffset,
        &CacheA, &CacheB, &KnownDistance,
        &this->OutEvent);

    // The dispatcher zeroed OutCode before calling.
    if (Hit != 0)
    {
        this->OutCode = IVP_COLL_PF_COLL;
    }
}

// ============================================================================
// IVP_Sweep_Estimator_Context::EstimateLedgeVertexVsLedgeFaceContact
// Called from IVP_SweepEstimate_LedgeVsLedge.
//
// Two sweep tests run back to back:
//   Pass 1: the point-vs-plane test of EstimateBallVsLedgeFaceContact
//   (IVP_Sweep_PointPlane_Evaluator), with a real ledge VERTEX of A instead of
//   the origin.
//   Pass 2: a second evaluator (IVP_Sweep_EdgeNormal_Evaluator) over the fan of edges
//   around that vertex, testing each edge DIRECTION against the face normal
//   -- which edge leaving the vertex closes fast enough before pass 1's time.
//
// THE OUT-TIME IS ALSO THE INTERVAL END: OutEvent* is seeded from Next*, and
// every solver call reads its interval end from OutEvent* and writes its
// result there, so each hit narrows the window and the function returns the
// earliest contact. Passing Next* every time would still find contacts, just
// not the earliest.
//
// THE FAN WALK is `Cursor = Cursor->GetPrevEdge()->GetOppositeEdge()`,
// terminated on `Cursor == FeatureEdgeA` AFTER the body, so the hub edge is
// processed last.
// ============================================================================
// Retail: 0x0635da70
void IVP_Sweep_Estimator_Context::EstimateLedgeVertexVsLedgeFaceContact(
    const IVP_Compact_Edge *FeatureEdgeA, const IVP_Compact_Edge *FeatureEdgeB,
    FIVP_Sweep_Ledge_Side *SideA, FIVP_Sweep_Ledge_Side *SideB)
{
    IVP_Sweep_Frame_Cache CacheA;
    CacheA.Init(SideA->Source);

    IVP_Sweep_Frame_Cache CacheB;
    CacheB.Init(SideB->Source);

    // The summed angular speeds; B is loaded first and A is added.
    const float SpeedBound =
        CacheB.Core->AbsOmega + CacheA.Core->AbsOmega;

    this->OutEvent.time_base = this->NextBase;
    this->OutEvent.time_offset = this->NextOffset;

    const IVP_Compact_Edge *const EdgeA = FeatureEdgeA;
    const IVP_Compact_Edge *const EdgeB = FeatureEdgeB;
    const IVP_U_Float_Point *const PointsA =
        SideA->Points;
    const IVP_U_Float_Point *const PointsB =
        SideB->Points;
    const IVP_U_Float_Point *const VertexA = PointsA + EdgeA->GetStartPointIndex();
    const IVP_U_Float_Point *const VertexB = PointsB + EdgeB->GetStartPointIndex();

    // ---- Pass 1: vertex of A against the face carrying edge B ----------------
    IVP_Sweep_PointPlane_Evaluator VertexFace;

    VertexFace.PointA.set(VertexA->X, VertexA->Y, VertexA->Z);
    VertexFace.Anchor.set(VertexB->X, VertexB->Y, VertexB->Z);

    IVP_Compact_Ledge_Solver::calc_hesse_vec_object_not_normized(
        EdgeB, SideB->Ledge, &VertexFace.Normal);
    VertexFace.Normal.normize();

    VertexFace.MaxRelativeSpeed = this->ClosingBound;
    VertexFace.IMaxRelativeSpeed = 1.0f / VertexFace.MaxRelativeSpeed;

    // The same scalar block as EstimateBallVsLedgeFaceContact.
    const IVP_Ledge_Mindist *const LedgeMindist = this->Mindist;
    const float CombinedRadius = LedgeMindist->CombinedRadius;
    const uint32_t RampIndex = (LedgeMindist->StateFlags >> IVP_Mindist_Base::COLL_DIST_SELECTOR_SHIFT) & 0xff;
    const float Ramp = SweepToleranceRamp(RampIndex);
    const float InnerThreshold = CombinedRadius * 0.5f + SweepToleranceBase();
    float KnownDistance = CombinedRadius + LedgeMindist->SeparationGap;
    const float Threshold = Ramp + CombinedRadius;

    // Interval end from OutEvent* (still equal to Next* here).
    if (VertexFace.SearchContactTimeFromContact(
            Threshold, InnerThreshold,
            this->NowBase, this->NowOffset,
            this->OutEvent.time_base, this->OutEvent.time_offset,
            &CacheA, &CacheB, &KnownDistance,
            &this->OutEvent) != 0)
    {
        this->OutCode = IVP_COLL_PF_COLL;
    }

    // ---- Pass 2: the edge fan around that same vertex of A -------------------
    IVP_Sweep_EdgeNormal_Evaluator EdgeNormal;

    EdgeNormal.Normal.set(&VertexFace.Normal);

    // min(Gap, Ramp), with Gap winning ties and NaN.
    const float SeparationGap = LedgeMindist->SeparationGap;
    const float GapOrRamp = !(SeparationGap > Ramp) ? SeparationGap : Ramp;

    // Rounded once at the end. The negation applies to the bias term alone,
    // before the multiply.
    const IVP_Core *const CoreB = SideB->Object->core;
    const double BiasTerm = -((double)(SweepToleranceBias()) * CoreB->DAngularLimitFactor);
    const float ApproachThreshold = (float)(
        BiasTerm * ((double)(CombinedRadius) * (double)(0.1f) + GapOrRamp) / Ramp);

    // The face normal, B-local -> world -> A-local, rotation only, through the
    // caches' SOURCE frames rather than any frame the solver fills later.
    IVP_U_Point WorldNormal;
    SideB->Source->WorldTransform.vmult(&EdgeNormal.Normal, &WorldNormal);

    IVP_U_Point LocalNormalA;
    SideA->Source->WorldTransform.vimult(&WorldNormal, &LocalNormalA);

    // A different speed bound from pass 1's ClosingBound.
    EdgeNormal.MaxRelativeSpeed = SpeedBound + 1e-10f;
    EdgeNormal.IMaxRelativeSpeed = 1.0f / EdgeNormal.MaxRelativeSpeed;

    // Computed AFTER pass 1, so bounded by any event time pass 1 wrote.
    const float MaxTravel = (float)(
        ((((double)(this->OutEvent.time_base) - this->NowBase) + this->OutEvent.time_offset)
         - this->NowOffset)
        * EdgeNormal.MaxRelativeSpeed);

    const IVP_Compact_Edge *Cursor = EdgeA->GetPrevEdge()->GetOppositeEdge();

    for (;;)
    {
        // The far end of this fan edge is the NEXT edge's start point.
        const IVP_U_Float_Point *const FarPoint =
            PointsA + Cursor->GetNextEdge()->GetStartPointIndex();

        // x and y are rounded to float; z's unrounded difference is what the
        // projection and squared length multiply.
        const float DeltaX = FarPoint->X - VertexA->X;
        const float DeltaY = FarPoint->Y - VertexA->Y;
        const double DeltaZExt = (double)(FarPoint->Z) - VertexA->Z;
        const float DeltaZ = (float)(DeltaZExt);

        // Association order is the original's.
        const float Projection = (float)(
            ((double)(LocalNormalA.k[2]) * DeltaZExt
             + (double)(LocalNormalA.k[1]) * DeltaY)
            + (double)(DeltaX) * LocalNormalA.k[0]);

        const float QuadLength = (float)(
            ((double)(DeltaX) * DeltaX + (double)(DeltaY) * DeltaY)
            + DeltaZExt * DeltaZExt);

        // Result kept unrounded.
        const double InverseLength = IVP_InvSqrtFloat(QuadLength);

        // The rounded copy is the solver's known distance; the compare uses
        // the unrounded product.
        const double AlignmentExt = InverseLength * Projection;
        float Alignment = (float)(AlignmentExt);

        // Strictly less OR unordered runs the sweep.
        if (!(AlignmentExt >= MaxTravel))
        {
            // Rounded deltas times the unrounded InverseLength.
            EdgeNormal.Direction.set((float)(DeltaX * InverseLength),
                                     (float)(DeltaY * InverseLength),
                                     (float)(DeltaZ * InverseLength));

            // SearchContactTime here, not ...FromContact.
            if (EdgeNormal.SearchContactTime(
                    ApproachThreshold,
                    this->NowBase, this->NowOffset,
                    this->OutEvent.time_base, this->OutEvent.time_offset,
                    0,
                    &CacheA, &CacheB, &Alignment,
                    &this->OutEvent) != 0)
            {
                this->OutCode = IVP_COLL_PF_NPF;
            }
        }

        if (Cursor == EdgeA)
        {
            break;
        }

        Cursor = Cursor->GetPrevEdge()->GetOppositeEdge();
    }
}

// ============================================================================
// IVP_Sweep_Estimator_Context::EstimateLedgeEdgeVsLedgeEdgeContact
// Sole caller: IVP_SweepEstimate_LedgeVsLedge.
//
// The EDGE-versus-EDGE arm: one edge of A against one edge of B, in order
//   1. skew-line edge-edge separation (IVP_Sweep_EdgeEdge_Evaluator), event
//      code 0x40;
//   2. parallel-edge guard (IVP_Sweep_EdgeParallel_Evaluator), measuring
//      |dirA x dirB|^2 -- the quantity test 1 divides by -- event code 0x41;
//   3. four edge-direction-into-face tests (IVP_Sweep_EdgeFace_Evaluator)
//      over {edge, opposite} on each side, event code 0x42.
//
// Unlike the vertex drivers, this one never reads CombinedRadius or
// SeparationGap: the outer threshold is the RAW ramp entry, the inner the RAW
// tolerance base, and every solver call passes a NULL known distance. Its
// only matrix transform is IVP_U_Matrix3::vmult.
//
// The out-time is again the interval end (see
// EstimateLedgeVertexVsLedgeFaceContact): all six solver calls narrow it.
// ============================================================================
// Retail: 0x0635e1d0
void IVP_Sweep_Estimator_Context::EstimateLedgeEdgeVsLedgeEdgeContact(
    const IVP_Compact_Edge *FeatureEdgeA, const IVP_Compact_Edge *FeatureEdgeB,
    FIVP_Sweep_Ledge_Side *SideA, FIVP_Sweep_Ledge_Side *SideB)
{
    IVP_Sweep_Frame_Cache CacheA;
    CacheA.Init(SideA->Source);

    IVP_Sweep_Frame_Cache CacheB;
    CacheB.Init(SideB->Source);

    IVP_Sweep_EdgeEdge_Evaluator EdgeEdge;

    // A's core first, B's added (the reverse of
    // EstimateLedgeVertexVsLedgeFaceContact's sum).
    const float SpeedBound =
        SideA->Object->core->AbsOmega + SideB->Object->core->AbsOmega;

    this->OutEvent.time_base = this->NextBase;
    this->OutEvent.time_offset = this->NextOffset;

    // The far vertex is the NEXT edge's start point.
    const IVP_Compact_Edge *const EdgeA = FeatureEdgeA;
    const IVP_Compact_Edge *const EdgeB = FeatureEdgeB;
    const IVP_U_Float_Point *const PointsA =
        SideA->Points;
    const IVP_U_Float_Point *const PointsB =
        SideB->Points;

    const IVP_U_Float_Point *const VertexA = PointsA + EdgeA->GetStartPointIndex();
    const IVP_U_Float_Point *const FarVertexA =
        PointsA + EdgeA->GetNextEdge()->GetStartPointIndex();
    const IVP_U_Float_Point *const VertexB = PointsB + EdgeB->GetStartPointIndex();
    const IVP_U_Float_Point *const FarVertexB =
        PointsB + EdgeB->GetNextEdge()->GetStartPointIndex();

    // normize's return is ignored: a degenerate edge stays unnormalized.
    EdgeEdge.DirectionA.set(FarVertexA->X - VertexA->X,
                            FarVertexA->Y - VertexA->Y,
                            FarVertexA->Z - VertexA->Z);
    EdgeEdge.DirectionA.normize();

    EdgeEdge.DirectionB.set(FarVertexB->X - VertexB->X,
                            FarVertexB->Y - VertexB->Y,
                            FarVertexB->Z - VertexB->Z);
    EdgeEdge.DirectionB.normize();

    EdgeEdge.PositionA.set(VertexA->X, VertexA->Y, VertexA->Z);
    EdgeEdge.PositionB.set(VertexB->X, VertexB->Y, VertexB->Z);

    // No zero guard, as in the other drivers.
    EdgeEdge.MaxRelativeSpeed = this->ClosingBound;
    EdgeEdge.IMaxRelativeSpeed = 1.0f / EdgeEdge.MaxRelativeSpeed;

    // Rotation only, on the caches' SOURCE frames.
    IVP_U_Point WorldDirectionB;
    SideB->Source->WorldTransform.vmult(&EdgeEdge.DirectionB, &WorldDirectionB);

    IVP_U_Point WorldDirectionA;
    SideA->Source->WorldTransform.vmult(&EdgeEdge.DirectionA, &WorldDirectionA);

    // Axis = WorldDirectionA x WorldDirectionB.
    IVP_U_Point Axis;
    Axis.calc_cross_product(&WorldDirectionA, &WorldDirectionB);

    const IVP_Ledge_Mindist *const LedgeMindist = this->Mindist;

    // The original's association order; negated whole and compared unrounded.
    const double NegatedAlignment =
        -(((double)(Axis.k[1]) * LedgeMindist->SeparatingNormal.y
           + (double)(Axis.k[2]) * LedgeMindist->SeparatingNormal.z)
          + (double)(Axis.k[0]) * LedgeMindist->SeparatingNormal.x);

    // SwapFlag and Scale follow the sign of dot(Axis, SeparatingNormal):
    // negative gives (0, -1.0f), non-negative or unordered (1, +1.0f). Scale
    // makes the skew-line separation positive on the side the mindist believes
    // the objects separate towards; SwapFlag orients the four face tests.
    int SwapFlag;
    if (NegatedAlignment > 0.0)
    {
        SwapFlag = 0;
        EdgeEdge.Scale = -1.0f;
    }
    else
    {
        SwapFlag = 1;
        EdgeEdge.Scale = 1.0f;
    }

    // The same ramp index, used on its own as the outer threshold.
    const uint32_t RampIndex = (LedgeMindist->StateFlags >> IVP_Mindist_Base::COLL_DIST_SELECTOR_SHIFT) & 0xff;
    const float Ramp = SweepToleranceRamp(RampIndex);

    if (EdgeEdge.SearchContactTimeFromContact(
            Ramp, SweepToleranceBase(),
            this->NowBase, this->NowOffset,
            this->OutEvent.time_base, this->OutEvent.time_offset,
            &CacheA, &CacheB, 0,
            &this->OutEvent) != 0)
    {
        this->OutCode = IVP_COLL_KK_COLL;
    }

    // ---- Test 2: the parallel-edge degeneracy guard --------------------------
    IVP_Sweep_EdgeParallel_Evaluator Parallel;

    Parallel.DirectionA.set(&EdgeEdge.DirectionA);
    Parallel.DirectionB.set(&EdgeEdge.DirectionB);

    // The core-deviation sum is doubled before the epsilon is added.
    Parallel.MaxRelativeSpeed = (SpeedBound + SpeedBound) + 1e-10f;
    Parallel.IMaxRelativeSpeed = 1.0f / Parallel.MaxRelativeSpeed;

    if (Parallel.SearchContactTime(
            1e-10f,
            this->NowBase, this->NowOffset,
            this->OutEvent.time_base, this->OutEvent.time_offset,
            0,
            &CacheA, &CacheB, 0,
            &this->OutEvent) != 0)
    {
        this->OutCode = IVP_COLL_KK_PARALLEL;
    }

    // ---- Test 3: the four edge-direction-versus-face tests -------------------
    IVP_Sweep_EdgeFace_Evaluator EdgeFace;

    // The SINGLE core-deviation sum here, not test 2's doubled one.
    EdgeFace.MaxRelativeSpeed = SpeedBound + 1e-10f;
    EdgeFace.IMaxRelativeSpeed = 1.0f / EdgeFace.MaxRelativeSpeed;

    const IVP_Compact_Edge *const OppositeA = EdgeA->GetOppositeEdge();
    const IVP_Compact_Edge *const OppositeB = EdgeB->GetOppositeEdge();

    // Six four-entry tables, in the order the loop consumes them. On each
    // iteration Direction belongs to the FIRST cache's object and Normal to
    // the SECOND's ledge, matching IVP_Sweep_EdgeFace_Evaluator's
    // FrameA / FrameB use.
    const int UseRawDirection[4] = { SwapFlag, 1 - SwapFlag, SwapFlag, 1 - SwapFlag };
    const IVP_U_Point *const FanDirection[4] = {
        &EdgeEdge.DirectionB, &EdgeEdge.DirectionB,
        &EdgeEdge.DirectionA, &EdgeEdge.DirectionA };
    const IVP_Compact_Edge *const FanEdge[4] = { OppositeA, EdgeA, OppositeB, EdgeB };
    FIVP_Sweep_Ledge_Side *const FanSide[4] = { SideA, SideA, SideB, SideB };
    IVP_Sweep_Frame_Cache *const FanFirstCache[4] = { &CacheB, &CacheB, &CacheA, &CacheA };
    IVP_Sweep_Frame_Cache *const FanSecondCache[4] = { &CacheA, &CacheA, &CacheB, &CacheB };

    for (int FanIndex = 0; FanIndex < 4; ++FanIndex)
    {
        const IVP_U_Point *const Direction = FanDirection[FanIndex];

        // The negation is a multiply by -1.0f rather than a sign flip; they
        // differ on negative zero.
        if (UseRawDirection[FanIndex] != 0)
        {
            EdgeFace.Direction.set(Direction->k[0], Direction->k[1], Direction->k[2]);
        }
        else
        {
            EdgeFace.Direction.set(Direction->k[0] * -1.0f,
                                   Direction->k[1] * -1.0f,
                                   Direction->k[2] * -1.0f);
        }

        // On the first two iterations the ledge is A's while the direction is
        // B's -- that asymmetry is the point of the test.
        IVP_Compact_Ledge_Solver::calc_hesse_vec_object_not_normized(
            FanEdge[FanIndex], FanSide[FanIndex]->Ledge,
            &EdgeFace.Normal);
        EdgeFace.Normal.normize();

        // Core is the FIRST cache's. Unlike the similar term in
        // EstimateLedgeVertexVsLedgeFaceContact, nothing further is multiplied
        // or divided in.
        const float Threshold =
            -(SweepToleranceBias() * FanFirstCache[FanIndex]->Core->DAngularLimitFactor);

        if (EdgeFace.SearchContactTime(
                Threshold,
                this->NowBase, this->NowOffset,
                this->OutEvent.time_base, this->OutEvent.time_offset,
                0,
                FanFirstCache[FanIndex], FanSecondCache[FanIndex], 0,
                &this->OutEvent) != 0)
        {
            this->OutCode = IVP_COLL_KK_PF;
        }
    }
}

// ============================================================================
// IVP_Sweep_Estimator_Context::EstimateLedgeVertexVsLedgeEdgeContact
// Sole caller: IVP_SweepEstimate_LedgeVsLedge.
//
// One VERTEX of side A against one EDGE of side B, in three passes:
//   Pass 1, IVP_Sweep_VertexEdgeMoment_Evaluator: the clamped moment test.
//     Event code 0x30.
//   Pass 2, IVP_Sweep_PointPlane_Evaluator, run over B's edge and its
//     opposite: the vertex against the plane standing on that edge,
//     perpendicular to its face. Code 0x31.
//   Pass 3, IVP_Sweep_EdgeFanEdge_Evaluator, once per edge of the fan around
//     vertex A: edge-vs-edge separation against B's edge. Code 0x32.
// Each pass's interval end is narrowed by the previous one's result.
//
// Notes:
//   1. Pass 3's threshold scale is -0.3f.
//   2. Pass 1 passes Next* as the interval end, passes 2 and 3 OutEvent*.
//      Equal when pass 1 runs; kept as written.
//   3. The two cores are measured differently in pass 3: A uses the LIVE
//      length of its feature vertex times AbsOmega, B the cached
//      IVP_Core::MaxSurfaceRotSpeed times AbsOmega again, so B's term carries
//      AbsOmega twice, as in the original. Symmetrizing would change which
//      contact is found first.
//   4. MaxSpeedSum is read here as pass 2's speed bound and as the speed that
//      turns pass 3's elapsed time into a distance.
// ============================================================================
// Retail: 0x0635f180
void IVP_Sweep_Estimator_Context::EstimateLedgeVertexVsLedgeEdgeContact(
    const IVP_Compact_Edge *FeatureEdgeA, const IVP_Compact_Edge *FeatureEdgeB,
    FIVP_Sweep_Ledge_Side *SideA, FIVP_Sweep_Ledge_Side *SideB)
{
    IVP_Sweep_Frame_Cache CacheA;
    CacheA.Init(SideA->Source);

    IVP_Sweep_Frame_Cache CacheB;
    CacheB.Init(SideB->Source);

    // Both cores are read again in pass 3.
    const IVP_Core *const CoreA = SideA->Object->core;
    const IVP_Core *const CoreB = SideB->Object->core;
    const float SpeedBound = CoreA->AbsOmega + CoreB->AbsOmega;

    this->OutEvent.time_base = this->NextBase;
    this->OutEvent.time_offset = this->NextOffset;

    const IVP_Compact_Edge *const EdgeA = FeatureEdgeA;
    const IVP_Compact_Edge *const EdgeB = FeatureEdgeB;
    const IVP_U_Float_Point *const PointsA =
        SideA->Points;
    const IVP_U_Float_Point *const PointsB =
        SideB->Points;

    const IVP_U_Float_Point *const VertexA = PointsA + EdgeA->GetStartPointIndex();
    const IVP_U_Float_Point *const VertexB = PointsB + EdgeB->GetStartPointIndex();
    const IVP_U_Float_Point *const FarVertexB =
        PointsB + EdgeB->GetNextEdge()->GetStartPointIndex();

    // ---- Pass 1: the clamped moment test -------------------------------------
    IVP_Sweep_VertexEdgeMoment_Evaluator Moment;

    Moment.PointA.set(VertexA->X, VertexA->Y, VertexA->Z);
    Moment.PointB.set(VertexB->X, VertexB->Y, VertexB->Z);

    // Unit edge direction of B, B-local.
    Moment.DirectionB.set(FarVertexB->X - VertexB->X,
                          FarVertexB->Y - VertexB->Y,
                          FarVertexB->Z - VertexB->Z);
    Moment.DirectionB.normize();

    Moment.MaxRelativeSpeed = this->ClosingBound;
    Moment.IMaxRelativeSpeed = 1.0f / Moment.MaxRelativeSpeed;

    const IVP_Ledge_Mindist *const LedgeMindist = this->Mindist;
    const float CombinedRadius = LedgeMindist->CombinedRadius;
    const uint32_t RampIndex = (LedgeMindist->StateFlags >> IVP_Mindist_Base::COLL_DIST_SELECTOR_SHIFT) & 0xff;
    const float Ramp = SweepToleranceRamp(RampIndex);

    Moment.Bias = (Ramp + CombinedRadius) * 0.5f;

    // The moment of the world-space separation about B's world edge direction.
    IVP_U_Point WorldVertexA;
    SideA->Source->WorldTransform.vmult4(&Moment.PointA, &WorldVertexA);

    IVP_U_Point WorldVertexB;
    SideB->Source->WorldTransform.vmult4(&Moment.PointB, &WorldVertexB);

    IVP_U_Point WorldDirectionB;
    SideB->Source->WorldTransform.vmult(&Moment.DirectionB, &WorldDirectionB);

    IVP_U_Point Separation;
    Separation.set(WorldVertexB.k[0] - WorldVertexA.k[0],
                   WorldVertexB.k[1] - WorldVertexA.k[1],
                   WorldVertexB.k[2] - WorldVertexA.k[2]);

    IVP_U_Point WorldMoment;
    WorldMoment.calc_cross_product(&Separation, &WorldDirectionB);

    // Back into B's frame (transposed rotation).
    SideB->Source->WorldTransform.vimult(&WorldMoment, &Moment.MeasureB);
    Moment.MeasureB.normize();

    // 0.9f, where most drivers use 0.5f. Next*, not OutEvent* (note 2).
    if (Moment.SearchContactTimeFromContact(
            Ramp + CombinedRadius,
            CombinedRadius * 0.9f + SweepToleranceBase(),
            this->NowBase, this->NowOffset,
            this->NextBase, this->NextOffset,
            &CacheA, &CacheB, 0,
            &this->OutEvent) != 0)
    {
        this->OutCode = IVP_COLL_PK_COLL;
    }

    // ---- Pass 2: the vertex against B's two edge-side planes -----------------
    IVP_Sweep_PointPlane_Evaluator EdgePlane;

    // The speed bound is MaxSpeedSum, not ClosingBound.
    EdgePlane.MaxRelativeSpeed = this->MaxSpeedSum;
    EdgePlane.IMaxRelativeSpeed = 1.0f / EdgePlane.MaxRelativeSpeed;

    EdgePlane.PointA.set(VertexA->X, VertexA->Y, VertexA->Z);

    const IVP_Compact_Edge *const PlaneEdge[2] = { EdgeB, EdgeB->GetOppositeEdge() };

    for (int PlaneIndex = 0; PlaneIndex < 2; ++PlaneIndex)
    {
        const IVP_Compact_Edge *const Edge = PlaneEdge[PlaneIndex];

        // All three points of this edge's own triangle.
        const IVP_U_Float_Point *const Cur = PointsB + Edge->GetStartPointIndex();
        const IVP_U_Float_Point *const Next =
            PointsB + Edge->GetNextEdge()->GetStartPointIndex();
        const IVP_U_Float_Point *const Prev =
            PointsB + Edge->GetPrevEdge()->GetStartPointIndex();

        // UNNORMALIZED, unlike every other direction in this family.
        IVP_U_Point EdgeVector;
        EdgeVector.set(Next->X - Cur->X, Next->Y - Cur->Y, Next->Z - Cur->Z);

        // The unnormalized face normal, computed inline: Next - Cur is
        // recomputed unrounded rather than reusing EdgeVector; Prev - Cur is
        // rounded.
        const float PrevX = Prev->X - Cur->X;
        const float PrevY = Prev->Y - Cur->Y;
        const float PrevZ = Prev->Z - Cur->Z;
        const double EdgeXExt = (double)(Next->X) - Cur->X;
        const double EdgeYExt = (double)(Next->Y) - Cur->Y;
        const double EdgeZExt = (double)(Next->Z) - Cur->Z;

        IVP_U_Point FaceNormal;
        FaceNormal.set((float)(EdgeYExt * PrevZ - EdgeZExt * PrevY),
                       (float)(EdgeZExt * PrevX - EdgeXExt * PrevZ),
                       (float)(EdgeXExt * PrevY - EdgeYExt * PrevX));

        // The in-plane outward normal of this edge.
        EdgePlane.Normal.calc_cross_product(&EdgeVector, &FaceNormal);
        EdgePlane.Normal.normize();

        // Anchored at this edge's own start vertex.
        EdgePlane.Anchor.set(Cur->X, Cur->Y, Cur->Z);

        if (EdgePlane.SearchContactTime(
                -SweepToleranceBias(),
                this->NowBase, this->NowOffset,
                this->OutEvent.time_base, this->OutEvent.time_offset,
                0,
                &CacheA, &CacheB, 0,
                &this->OutEvent) != 0)
        {
            this->OutCode = IVP_COLL_PK_PF;
        }
    }

    // ---- Pass 3: the fan of edges at vertex A against B's edge ----------------
    IVP_Sweep_EdgeFanEdge_Evaluator FanEdge;

    // Separation still unspent at the current interval end, clamped below to
    // 0.003f; the clamp tests the unrounded value and also fires on unordered.
    const float SeparationGap = LedgeMindist->SeparationGap;
    const double SpanExt =
        (double)(SeparationGap)
        - ((((double)(this->OutEvent.time_base) - this->NowBase) + this->OutEvent.time_offset)
           - this->NowOffset)
              * this->MaxSpeedSum;
    float Span = (float)(SpanExt);
    if (!(SpanExt >= (double)(0.003f)))
    {
        Span = 0.003f;
    }

    // The asymmetric speed bound (note 3); rounded once.
    const double TermA = SweepPointLength(VertexA) * CoreA->AbsOmega + CoreA->CurrentSpeed;
    const double TermB =
        (double)(CoreB->MaxSurfaceRotSpeed) * CoreB->AbsOmega + CoreB->CurrentSpeed;
    const float FanSpeedBound = (float)((TermB + TermA) / Span + SpeedBound);

    FanEdge.PositionA.set(VertexA->X, VertexA->Y, VertexA->Z);
    FanEdge.PositionB.set(VertexB->X, VertexB->Y, VertexB->Z);

    // Recomputed rather than copied from pass 1's evaluator.
    FanEdge.DirectionB.set(FarVertexB->X - VertexB->X,
                           FarVertexB->Y - VertexB->Y,
                           FarVertexB->Z - VertexB->Z);
    FanEdge.DirectionB.normize();

    FanEdge.MaxRelativeSpeed = FanSpeedBound;
    FanEdge.IMaxRelativeSpeed = 1.0f / FanSpeedBound;

    // min(Gap, Ramp) with RAMP winning ties -- the opposite tie-break from
    // EstimateLedgeVertexVsLedgeFaceContact's min. Both as in the original.
    const float FanRamp = SweepToleranceRamp((LedgeMindist->StateFlags >> IVP_Mindist_Base::COLL_DIST_SELECTOR_SHIFT) & 0xff);
    const float GapOrRamp = (SeparationGap >= FanRamp) ? FanRamp : SeparationGap;

    // Rounded once; the threshold is NEGATIVE (note 1).
    const float FanThreshold = (float)(
        (((double)(CoreB->DAngularLimitFactor) + CoreB->DAngularLimitFactor)
         * GapOrRamp)
        * (double)(-0.3f));

    // Same post-tested fan walk as EstimateLedgeVertexVsLedgeFaceContact.
    const IVP_Compact_Edge *Cursor = EdgeA->GetPrevEdge()->GetOppositeEdge();

    for (;;)
    {
        const IVP_U_Float_Point *const FarPoint =
            PointsA + Cursor->GetNextEdge()->GetStartPointIndex();

        FanEdge.DirectionA.set(FarPoint->X - VertexA->X,
                               FarPoint->Y - VertexA->Y,
                               FarPoint->Z - VertexA->Z);
        FanEdge.DirectionA.normize();

        if (FanEdge.SearchContactTime(
                FanThreshold,
                this->NowBase, this->NowOffset,
                this->OutEvent.time_base, this->OutEvent.time_offset,
                0,
                &CacheA, &CacheB, 0,
                &this->OutEvent) != 0)
        {
            this->OutCode = IVP_COLL_PK_KK;
        }

        if (Cursor == EdgeA)
        {
            break;
        }

        Cursor = Cursor->GetPrevEdge()->GetOppositeEdge();
    }
}

// ============================================================================
// IVP_Sweep_Estimator_Context::EstimateBallVsBallContact
// The family's base case: no feature geometry, just the two objects' frame
// origins (the evaluator's two zeroed local points go through vmult4). Axis
// is read untransformed and holds the unit direction between the two origins
// at the interval start; the evaluator's clamp (`min(Projected, |Delta|)`)
// keeps the answer honest once the objects rotate away from it.
//
// The shared scalar block (Threshold = Ramp + CombinedRadius, InnerThreshold
// = CombinedRadius * 0.5f + ToleranceBase), but a NULL known distance; only
// EstimateLedgeVertexVsLedgeFaceContact and EstimateBallVsLedgeFaceContact
// pass a real one.
// ============================================================================
// Retail: 0x0635f020
void IVP_Sweep_Estimator_Context::EstimateBallVsBallContact(
    IVP_NarrowPhaseCacheSlot *SourceA, IVP_NarrowPhaseCacheSlot *SourceB)
{
    IVP_Sweep_Frame_Cache CacheA;
    CacheA.Init(SourceA);

    IVP_Sweep_Frame_Cache CacheB;
    CacheB.Init(SourceB);

    // The single solver call below gets Next*, so the seeding only leaves a
    // usable time behind on a miss.
    this->OutEvent.time_base = this->NextBase;
    this->OutEvent.time_offset = this->NextOffset;

    IVP_Sweep_CenterDistance_Evaluator CenterDistance;

    CenterDistance.PointA.set(0.0f, 0.0f, 0.0f);
    CenterDistance.PointB.set(0.0f, 0.0f, 0.0f);

    // B minus A of the world-space origins; coincident origins
    // leave it unnormalized rather than zeroed.
    CenterDistance.Axis.set(SourceB->WorldTransform.vv.k[0] - SourceA->WorldTransform.vv.k[0],
                            SourceB->WorldTransform.vv.k[1] - SourceA->WorldTransform.vv.k[1],
                            SourceB->WorldTransform.vv.k[2] - SourceA->WorldTransform.vv.k[2]);
    CenterDistance.Axis.normize();

    CenterDistance.MaxRelativeSpeed = this->ClosingBound;
    CenterDistance.IMaxRelativeSpeed = 1.0f / CenterDistance.MaxRelativeSpeed;

    const IVP_Ledge_Mindist *const LedgeMindist = this->Mindist;
    const float CombinedRadius = LedgeMindist->CombinedRadius;
    const float Ramp = SweepToleranceRamp((LedgeMindist->StateFlags >> IVP_Mindist_Base::COLL_DIST_SELECTOR_SHIFT) & 0xff);

    if (CenterDistance.SearchContactTimeFromContact(
            Ramp + CombinedRadius,
            CombinedRadius * 0.5f + SweepToleranceBase(),
            this->NowBase, this->NowOffset,
            this->NextBase, this->NextOffset,
            &CacheA, &CacheB, 0,
            &this->OutEvent) != 0)
    {
        // Ball against ball is a point-point pair.
        this->OutCode = IVP_COLL_PP_COLL;
    }
}

// ============================================================================
// IVP_Sweep_Estimator_Context::EstimateLedgeVertexVsLedgeVertexContact
// Sole caller: IVP_SweepEstimate_LedgeVsLedge's (vertex, vertex) arm.
//
//   Pass 1: vertex-to-vertex distance along the NEGATED SeparatingNormal,
//   using EstimateBallVsBallContact's evaluator class
//   (IVP_Sweep_CenterDistance_Evaluator) with the real vertices in place of
//   the zeroes. Event code 0x10.
//   Pass 2: for each edge of the fan around ONE side's vertex, when that edge
//   direction stops separating it from the OTHER side's vertex
//   (IVP_Sweep_VertexFanEdge_Evaluator). Event code 0x11. Run twice, once per
//   side.
//
// Iteration 0 of pass 2 takes B as "self", iteration 1 takes A, as in the
// original.
//
// Pass 2 uses OutEvent* as the interval end; pass 1 reads Next* (equal at
// that point), as in the original.
// ============================================================================
// Retail: 0x0635e790
void IVP_Sweep_Estimator_Context::EstimateLedgeVertexVsLedgeVertexContact(
    const IVP_Compact_Edge *FeatureEdgeA, const IVP_Compact_Edge *FeatureEdgeB,
    FIVP_Sweep_Ledge_Side *SideA, FIVP_Sweep_Ledge_Side *SideB)
{
    IVP_Sweep_Frame_Cache CacheA;
    CacheA.Init(SideA->Source);

    IVP_Sweep_Frame_Cache CacheB;
    CacheB.Init(SideB->Source);

    // Through each side's Object, not the cache's Core field.
    const IVP_Core *const CoreA = SideA->Object->core;
    const IVP_Core *const CoreB = SideB->Object->core;

    this->OutEvent.time_base = this->NextBase;
    this->OutEvent.time_offset = this->NextOffset;

    const IVP_Compact_Edge *const EdgeA = FeatureEdgeA;
    const IVP_Compact_Edge *const EdgeB = FeatureEdgeB;
    const IVP_U_Float_Point *const PointsA =
        SideA->Points;
    const IVP_U_Float_Point *const PointsB =
        SideB->Points;
    const IVP_U_Float_Point *const VertexA = PointsA + EdgeA->GetStartPointIndex();
    const IVP_U_Float_Point *const VertexB = PointsB + EdgeB->GetStartPointIndex();

    const IVP_Ledge_Mindist *const LedgeMindist = this->Mindist;

    // ---- Pass 1: the two vertices along the separating normal ---------------
    IVP_Sweep_CenterDistance_Evaluator VertexVertex;

    VertexVertex.PointA.set(VertexA->X, VertexA->Y, VertexA->Z);
    VertexVertex.PointB.set(VertexB->X, VertexB->Y, VertexB->Z);

    // Multiplied by -1.0f; no normalize, SeparatingNormal is
    // already unit. Evaluate reads it untransformed, so the sign decides which
    // way "closing" points.
    VertexVertex.Axis.set(LedgeMindist->SeparatingNormal.x * -1.0f,
                          LedgeMindist->SeparatingNormal.y * -1.0f,
                          LedgeMindist->SeparatingNormal.z * -1.0f);

    VertexVertex.MaxRelativeSpeed = this->ClosingBound;
    VertexVertex.IMaxRelativeSpeed = 1.0f / VertexVertex.MaxRelativeSpeed;

    // The shared scalar block, with a NULL known distance.
    const float CombinedRadius = LedgeMindist->CombinedRadius;
    const uint32_t RampIndex = (LedgeMindist->StateFlags >> IVP_Mindist_Base::COLL_DIST_SELECTOR_SHIFT) & 0xff;
    const float Ramp = SweepToleranceRamp(RampIndex);

    if (VertexVertex.SearchContactTimeFromContact(
            Ramp + CombinedRadius,
            CombinedRadius * 0.5f + SweepToleranceBase(),
            this->NowBase, this->NowOffset,
            this->NextBase, this->NextOffset,
            &CacheA, &CacheB, 0,
            &this->OutEvent) != 0)
    {
        this->OutCode = IVP_COLL_PP_COLL;
    }

    // ---- The two pass-2 speed bounds ---------------------------------------
    // MaxSpeedSum is read here too. The original's association order; one
    // rounding.
    const float Span = (float)(
        (((((double)(this->OutEvent.time_base) - this->NowBase) + this->OutEvent.time_offset)
          - this->NowOffset)
         * this->MaxSpeedSum)
        + LedgeMindist->SeparationGap);

    // Each vertex's distance from its own frame origin. TermA is
    // rounded, TermB stays unrounded for both sums below.
    const float TermA = (float)(
        SweepPointLength(VertexA) * CoreA->AbsOmega + CoreA->CurrentSpeed);
    const double TermB =
        SweepPointLength(VertexB) * CoreB->AbsOmega + CoreB->CurrentSpeed;

    // Two bounds, differing only in whose AbsOmega scales the span;
    // the CoreB-weighted one goes with the B-side pass.
    const float SpeedForSideB = (float)(
        ((double)(Span) * CoreB->AbsOmega + TermB) + TermA);
    const float SpeedForSideA = (float)(
        ((double)(Span) * CoreA->AbsOmega + TermB) + TermA);

    // max(A, B), B winning ties; unordered gives A's.
    const float LargerRadius = (CoreB->UpperLimitRadius >= CoreA->UpperLimitRadius)
                                   ? CoreB->UpperLimitRadius
                                   : CoreA->UpperLimitRadius;

    // The ramp index is recomputed, as in the original; the square stays
    // unrounded.
    const float RampAgain = SweepToleranceRamp((LedgeMindist->StateFlags >> IVP_Mindist_Base::COLL_DIST_SELECTOR_SHIFT) & 0xff);
    const double RampSquared = (double)(RampAgain) * RampAgain;

    // min(Span^2, Ramp^2), Ramp^2 winning ties; the compare uses the unrounded
    // square, the result the rounded one.
    const double SpanSquaredExt = (double)(Span) * Span;
    const float SpanSquared = (float)(SpanSquaredExt);
    const double BoundedSquare = (SpanSquaredExt >= RampSquared) ? RampSquared
                                                                 : (double)(SpanSquared);

    // NEGATIVE on purpose: SearchContactTime marches while distance > Threshold,
    // so this keeps marching until the fan edge actually crosses.
    // -0.5f / LargerRadius is -DAngularLimitFactor of the larger core;
    // EstimateBallVsLedgeVertexContact reads DAngularLimitFactor directly for
    // the same value.
    const float ThresholdScale =
        (float)((BoundedSquare * (double)(-0.5f)) / LargerRadius);

    // ---- Pass 2, twice: the edge fan around each side's feature vertex ------
    for (int SideIndex = 0; SideIndex < 2; ++SideIndex)
    {
        // Iteration 0 is the B side, iteration 1 the A side.
        const IVP_Compact_Edge *const EdgeSelf = (SideIndex == 0) ? EdgeB : EdgeA;
        const IVP_U_Float_Point *const VertexSelf = (SideIndex == 0) ? VertexB : VertexA;
        const IVP_U_Float_Point *const VertexOther = (SideIndex == 0) ? VertexA : VertexB;
        const IVP_U_Float_Point *const PointsSelf = (SideIndex == 0) ? PointsB : PointsA;
        IVP_Sweep_Frame_Cache *const CacheSelf = (SideIndex == 0) ? &CacheB : &CacheA;
        IVP_Sweep_Frame_Cache *const CacheOther = (SideIndex == 0) ? &CacheA : &CacheB;
        const float SpeedBound = (SideIndex == 0) ? SpeedForSideB : SpeedForSideA;

        // The original reuses pass 1's evaluator object; a separate local
        // here, every field written before use.
        IVP_Sweep_VertexFanEdge_Evaluator FanEdge;

        FanEdge.PointOther.set(VertexOther->X, VertexOther->Y, VertexOther->Z);
        FanEdge.PointSelf.set(VertexSelf->X, VertexSelf->Y, VertexSelf->Z);

        FanEdge.MaxRelativeSpeed = SpeedBound;
        FanEdge.IMaxRelativeSpeed = 1.0f / FanEdge.MaxRelativeSpeed;

        const IVP_Compact_Edge *Cursor = EdgeSelf->GetPrevEdge()->GetOppositeEdge();

        for (;;)
        {
            const IVP_U_Float_Point *const FarPoint =
                PointsSelf + Cursor->GetNextEdge()->GetStartPointIndex();

            // x is rounded; y and z are stored rounded but squared unrounded.
            const float DeltaX = FarPoint->X - VertexSelf->X;
            const double DeltaYExt = (double)(FarPoint->Y) - VertexSelf->Y;
            const double DeltaZExt = (double)(FarPoint->Z) - VertexSelf->Z;
            const float DeltaY = (float)(DeltaYExt);
            const float DeltaZ = (float)(DeltaZExt);

            // The original's (x + z) + y association order.
            const float QuadLength = (float)(
                ((double)(DeltaX) * DeltaX + DeltaZExt * DeltaZExt)
                + DeltaYExt * DeltaYExt);

            // Returned unrounded.
            const double InverseLength = IVP_InvSqrtFloat(QuadLength);

            // Rounded deltas times the unrounded InverseLength.
            FanEdge.Direction.set((float)(DeltaX * InverseLength),
                                  (float)(DeltaY * InverseLength),
                                  (float)(DeltaZ * InverseLength));

            // `InverseLength * QuadLength` stands for sqrt(QuadLength), as in
            // the original; the two are not bit-equal.
            const float Threshold = (float)((InverseLength * QuadLength) * ThresholdScale);

            // The OTHER side's cache goes first (FrameA for PointOther), this
            // side's second (FrameB for PointSelf and Direction).
            if (FanEdge.SearchContactTime(
                    Threshold,
                    this->NowBase, this->NowOffset,
                    this->OutEvent.time_base, this->OutEvent.time_offset,
                    0,
                    CacheOther, CacheSelf, 0,
                    &this->OutEvent) != 0)
            {
                this->OutCode = IVP_COLL_PP_PK;
            }

            if (Cursor == EdgeSelf)
            {
                break;
            }

            Cursor = Cursor->GetPrevEdge()->GetOppositeEdge();
        }
    }
}

// ============================================================================
// IVP_Sweep_Estimator_Context::EstimateBallVsLedgeVertexContact
// Sole caller: IVP_SweepEstimate_BallVsLedge's vertex arm.
//
// EstimateLedgeVertexVsLedgeVertexContact with side A collapsed to a point
// (its frame origin): pass 1 is the same with a zeroed PointA (code 0x10);
// pass 2 runs ONCE, on B only (code 0x11); the speed bound drops A's
// vertex-length term (|VertexA| = 0), so the two agree exactly.
//
// ObjectA is read only to reach ->core; SourceA is a cache source passed
// directly (as in EstimateBallVsBallContact).
//
// The threshold scale is NOT the vertex-vertex one: here it is
// -(min(Span^2, Ramp^2) * CoreB->DAngularLimitFactor), with no max and no
// division. Equal whenever B is the larger side, but a different expression.
// ============================================================================
// Retail: 0x0635ec90
void IVP_Sweep_Estimator_Context::EstimateBallVsLedgeVertexContact(
    IVP_Real_Object *ObjectA, const IVP_Compact_Edge *FeatureEdgeB,
    IVP_NarrowPhaseCacheSlot *SourceA, FIVP_Sweep_Ledge_Side *SideB)
{
    IVP_Sweep_Frame_Cache CacheA;
    CacheA.Init(SourceA);

    IVP_Sweep_Frame_Cache CacheB;
    CacheB.Init(SideB->Source);

    const IVP_Core *const CoreA = ObjectA->core;
    const IVP_Core *const CoreB = SideB->Object->core;

    this->OutEvent.time_base = this->NextBase;
    this->OutEvent.time_offset = this->NextOffset;

    const IVP_Compact_Edge *const EdgeB = FeatureEdgeB;
    const IVP_U_Float_Point *const PointsB =
        SideB->Points;
    const IVP_U_Float_Point *const VertexB = PointsB + EdgeB->GetStartPointIndex();

    const IVP_Ledge_Mindist *const LedgeMindist = this->Mindist;

    // ---- Pass 1: A's origin against B's feature vertex ----------------------
    IVP_Sweep_CenterDistance_Evaluator OriginVertex;

    OriginVertex.PointA.set(0.0f, 0.0f, 0.0f);
    OriginVertex.PointB.set(VertexB->X, VertexB->Y, VertexB->Z);

    OriginVertex.Axis.set(LedgeMindist->SeparatingNormal.x * -1.0f,
                          LedgeMindist->SeparatingNormal.y * -1.0f,
                          LedgeMindist->SeparatingNormal.z * -1.0f);

    OriginVertex.MaxRelativeSpeed = this->ClosingBound;
    OriginVertex.IMaxRelativeSpeed = 1.0f / OriginVertex.MaxRelativeSpeed;

    // The shared scalar block, NULL known distance.
    const float CombinedRadius = LedgeMindist->CombinedRadius;
    const float Ramp = SweepToleranceRamp((LedgeMindist->StateFlags >> IVP_Mindist_Base::COLL_DIST_SELECTOR_SHIFT) & 0xff);

    if (OriginVertex.SearchContactTimeFromContact(
            Ramp + CombinedRadius,
            CombinedRadius * 0.5f + SweepToleranceBase(),
            this->NowBase, this->NowOffset,
            this->NextBase, this->NextOffset,
            &CacheA, &CacheB, 0,
            &this->OutEvent) != 0)
    {
        this->OutCode = IVP_COLL_PP_COLL;
    }

    // ---- The pass-2 speed bound --------------------------------------------
    const float Span = (float)(
        (((((double)(this->OutEvent.time_base) - this->NowBase) + this->OutEvent.time_offset)
          - this->NowOffset)
         * this->MaxSpeedSum)
        + LedgeMindist->SeparationGap);

    // CoreA contributes only its CurrentSpeed. The whole bound stays unrounded.
    const double SpeedBoundExt =
        ((SweepPointLength(VertexB) * CoreB->AbsOmega + CoreB->CurrentSpeed)
         + (double)(Span) * CoreB->AbsOmega)
        + CoreA->CurrentSpeed;

    // Same min(Span^2, Ramp^2) as EstimateLedgeVertexVsLedgeVertexContact,
    // then scaled by CoreB's
    // DAngularLimitFactor and negated.
    const float RampAgain = SweepToleranceRamp((LedgeMindist->StateFlags >> IVP_Mindist_Base::COLL_DIST_SELECTOR_SHIFT) & 0xff);
    const double RampSquared = (double)(RampAgain) * RampAgain;
    const double SpanSquaredExt = (double)(Span) * Span;
    const float SpanSquared = (float)(SpanSquaredExt);
    const double BoundedSquare = (SpanSquaredExt >= RampSquared) ? RampSquared
                                                                 : (double)(SpanSquared);
    const float ThresholdScale =
        (float)(-(BoundedSquare * CoreB->DAngularLimitFactor));

    // ---- Pass 2: the edge fan around B's feature vertex ---------------------
    IVP_Sweep_VertexFanEdge_Evaluator FanEdge;

    // PointOther is zeroed again rather than taken from pass 1, as in the
    // original.
    FanEdge.PointOther.set(0.0f, 0.0f, 0.0f);
    FanEdge.PointSelf.set(VertexB->X, VertexB->Y, VertexB->Z);

    // Unlike every other driver, the reciprocal divides the UNROUNDED bound.
    FanEdge.MaxRelativeSpeed = (float)(SpeedBoundExt);
    FanEdge.IMaxRelativeSpeed = (float)(1.0 / SpeedBoundExt);

    const IVP_Compact_Edge *Cursor = EdgeB->GetPrevEdge()->GetOppositeEdge();

    for (;;)
    {
        const IVP_U_Float_Point *const FarPoint =
            PointsB + Cursor->GetNextEdge()->GetStartPointIndex();

        // Same precision shape as EstimateLedgeVertexVsLedgeVertexContact's
        // fan loop.
        const float DeltaX = FarPoint->X - VertexB->X;
        const double DeltaYExt = (double)(FarPoint->Y) - VertexB->Y;
        const double DeltaZExt = (double)(FarPoint->Z) - VertexB->Z;
        const float DeltaY = (float)(DeltaYExt);
        const float DeltaZ = (float)(DeltaZExt);

        const float QuadLength = (float)(
            ((double)(DeltaX) * DeltaX + DeltaZExt * DeltaZExt)
            + DeltaYExt * DeltaYExt);

        const double InverseLength = IVP_InvSqrtFloat(QuadLength);

        FanEdge.Direction.set((float)(DeltaX * InverseLength),
                              (float)(DeltaY * InverseLength),
                              (float)(DeltaZ * InverseLength));

        const float Threshold = (float)((InverseLength * QuadLength) * ThresholdScale);

        if (FanEdge.SearchContactTime(
                Threshold,
                this->NowBase, this->NowOffset,
                this->OutEvent.time_base, this->OutEvent.time_offset,
                0,
                &CacheA, &CacheB, 0,
                &this->OutEvent) != 0)
        {
            this->OutCode = IVP_COLL_PP_PK;
        }

        if (Cursor == EdgeB)
        {
            break;
        }

        Cursor = Cursor->GetPrevEdge()->GetOppositeEdge();
    }
}

// ============================================================================
// IVP_Sweep_Estimator_Context::EstimateBallVsLedgeEdgeContact
// Sole caller: IVP_SweepEstimate_BallVsLedge's edge arm.
//
// Two passes over one ledge edge with a ball on side A:
//   Pass 1, IVP_Sweep_VertexEdgeMoment_Evaluator: the MOMENT test (A's
//     origin, B's edge start, B's unit edge direction, a measure direction
//     built in world space and carried back into B's frame). Event code 0x30.
//   Pass 2, IVP_Sweep_PointPlane_Evaluator, over the edge and its twin: when
//     the ball crosses each triangle's side plane through that edge, normal
//     `(PNext - PCur) x FaceNormal`. Event code 0x31.
//
// Departures from the family pattern:
//   * reads no IVP_Core at all; speed bounds are Ctx->ClosingBound (pass 1)
//     and Ctx->MaxSpeedSum (pass 2);
//   * inner threshold is CombinedRadius * 0.9f, as in
//     EstimateLedgeVertexVsLedgeEdgeContact, not * 0.5f;
//   * pass 2's threshold is the bare -SweepToleranceBias().
//
// ObjectA is unused; kept because the dispatcher passes the same four
// arguments as to EstimateBallVsLedgeVertexContact.
// ============================================================================
// Retail: 0x0635f8c0
void IVP_Sweep_Estimator_Context::EstimateBallVsLedgeEdgeContact(
    IVP_Real_Object * /*ObjectA*/, const IVP_Compact_Edge *FeatureEdgeB,
    IVP_NarrowPhaseCacheSlot *SourceA, FIVP_Sweep_Ledge_Side *SideB)
{
    IVP_Sweep_Frame_Cache CacheA;
    CacheA.Init(SourceA);

    IVP_Sweep_Frame_Cache CacheB;
    CacheB.Init(SideB->Source);

    this->OutEvent.time_base = this->NextBase;
    this->OutEvent.time_offset = this->NextOffset;

    const IVP_Compact_Edge *const EdgeB = FeatureEdgeB;
    const IVP_U_Float_Point *const PointsB =
        SideB->Points;
    const IVP_U_Float_Point *const VertexB = PointsB + EdgeB->GetStartPointIndex();
    const IVP_U_Float_Point *const VertexBNext =
        PointsB + EdgeB->GetNextEdge()->GetStartPointIndex();

    const IVP_Ledge_Mindist *const LedgeMindist = this->Mindist;

    // ---- Pass 1: the moment test -------------------------------------------
    IVP_Sweep_VertexEdgeMoment_Evaluator EdgeMoment;

    // A's own frame origin.
    EdgeMoment.PointA.set(0.0f, 0.0f, 0.0f);

    EdgeMoment.PointB.set(VertexB->X, VertexB->Y, VertexB->Z);

    EdgeMoment.DirectionB.set(VertexBNext->X - VertexB->X,
                              VertexBNext->Y - VertexB->Y,
                              VertexBNext->Z - VertexB->Z);
    EdgeMoment.DirectionB.normize();

    EdgeMoment.MaxRelativeSpeed = this->ClosingBound;
    EdgeMoment.IMaxRelativeSpeed = 1.0f / EdgeMoment.MaxRelativeSpeed;

    // The moment evaluator adds the bias to its moment dot product before the min
    // against the moment's own length.
    const float CombinedRadius = LedgeMindist->CombinedRadius;
    const float Ramp = SweepToleranceRamp((LedgeMindist->StateFlags >> IVP_Mindist_Base::COLL_DIST_SELECTOR_SHIFT) & 0xff);
    EdgeMoment.Bias = (Ramp + CombinedRadius) * 0.5f;

    IVP_U_Point WorldVertexB;
    SideB->Source->WorldTransform.vmult4(&EdgeMoment.PointB, &WorldVertexB);

    IVP_U_Point WorldDirectionB;
    SideB->Source->WorldTransform.vmult(&EdgeMoment.DirectionB, &WorldDirectionB);

    // Vertex minus the ball's world origin.
    IVP_U_Point WorldDelta;
    WorldDelta.set(WorldVertexB.k[0] - SourceA->WorldTransform.vv.k[0],
                   WorldVertexB.k[1] - SourceA->WorldTransform.vv.k[1],
                   WorldVertexB.k[2] - SourceA->WorldTransform.vv.k[2]);

    // cross(WorldDelta, WorldDirectionB), in that order.
    IVP_U_Point WorldMoment;
    WorldMoment.calc_cross_product(&WorldDelta, &WorldDirectionB);

    SideB->Source->WorldTransform.vimult(&WorldMoment, &EdgeMoment.MeasureB);
    EdgeMoment.MeasureB.normize();

    // The ramp index is recomputed here, as in the original.
    const float RampAgain = SweepToleranceRamp((LedgeMindist->StateFlags >> IVP_Mindist_Base::COLL_DIST_SELECTOR_SHIFT) & 0xff);

    if (EdgeMoment.SearchContactTimeFromContact(
            RampAgain + CombinedRadius,
            CombinedRadius * 0.9f + SweepToleranceBase(),
            this->NowBase, this->NowOffset,
            this->NextBase, this->NextOffset,
            &CacheA, &CacheB, 0,
            &this->OutEvent) != 0)
    {
        this->OutCode = IVP_COLL_PK_COLL;
    }

    // ---- Pass 2: the two side planes through this edge ----------------------
    const IVP_Compact_Edge *const EdgePair[2] = { EdgeB, EdgeB->GetOppositeEdge() };

    for (int PairIndex = 0; PairIndex < 2; ++PairIndex)
    {
        const IVP_Compact_Edge *const Edge = EdgePair[PairIndex];

        IVP_Sweep_PointPlane_Evaluator SidePlane;

        SidePlane.PointA.set(0.0f, 0.0f, 0.0f);

        // The original sets these once before the loop on its single
        // evaluator; written per local here.
        SidePlane.MaxRelativeSpeed = this->MaxSpeedSum;
        SidePlane.IMaxRelativeSpeed = 1.0f / SidePlane.MaxRelativeSpeed;

        const IVP_U_Float_Point *const PointCur = PointsB + Edge->GetStartPointIndex();
        const IVP_U_Float_Point *const PointNext =
            PointsB + Edge->GetNextEdge()->GetStartPointIndex();
        const IVP_U_Float_Point *const PointPrev =
            PointsB + Edge->GetPrevEdge()->GetStartPointIndex();

        const float EdgeX = PointNext->X - PointCur->X;
        const float EdgeY = PointNext->Y - PointCur->Y;
        const float EdgeZ = PointNext->Z - PointCur->Z;

        // The unnormalized face normal, computed inline on SideB->Points:
        // Prev - Cur rounded, Next - Cur recomputed unrounded (not EdgeX/Y/Z).
        const float PrevX = PointPrev->X - PointCur->X;
        const float PrevY = PointPrev->Y - PointCur->Y;
        const float PrevZ = PointPrev->Z - PointCur->Z;
        const double EdgeXExt = (double)(PointNext->X) - PointCur->X;
        const double EdgeYExt = (double)(PointNext->Y) - PointCur->Y;
        const double EdgeZExt = (double)(PointNext->Z) - PointCur->Z;

        IVP_U_Point FaceNormal;
        FaceNormal.set((float)(EdgeYExt * PrevZ - EdgeZExt * PrevY),
                       (float)(EdgeZExt * PrevX - EdgeXExt * PrevZ),
                       (float)(EdgeXExt * PrevY - EdgeYExt * PrevX));

        IVP_U_Point EdgeDirection;
        EdgeDirection.set(EdgeX, EdgeY, EdgeZ);

        // The in-plane normal of the edge's side plane.
        SidePlane.Normal.calc_cross_product(&EdgeDirection, &FaceNormal);
        SidePlane.Normal.normize();

        SidePlane.Anchor.set(PointCur->X, PointCur->Y, PointCur->Z);

        if (SidePlane.SearchContactTime(
                -SweepToleranceBias(),
                this->NowBase, this->NowOffset,
                this->OutEvent.time_base, this->OutEvent.time_offset,
                0,
                &CacheA, &CacheB, 0,
                &this->OutEvent) != 0)
        {
            this->OutCode = IVP_COLL_PK_PF;
        }
    }
}

// ============================================================================
// THE DISPATCH LAYER
//
// Four handlers and a table between IVP_Ledge_Mindist::RescheduleCollisionEvent
// and the drivers above; see the header for the table layout.
//
// The dispatchers switch on the synapses' status tags, which is what names the
// drivers:
//     IVP_SweepEstimate_BallVsLedge, on side B's tag alone (side A is a ball):
//         IVP_SYNAPSE_POINT -> EstimateBallVsLedgeVertexContact
//         IVP_SYNAPSE_EDGE  -> EstimateBallVsLedgeEdgeContact
//         IVP_SYNAPSE_POLY  -> EstimateBallVsLedgeFaceContact
//     IVP_SweepEstimate_LedgeVsLedge, on both tags:
//         (POINT, POINT) -> EstimateLedgeVertexVsLedgeVertexContact
//         (POINT, EDGE)  -> EstimateLedgeVertexVsLedgeEdgeContact
//         (POINT, POLY)  -> EstimateLedgeVertexVsLedgeFaceContact
//         (EDGE,  EDGE)  -> EstimateLedgeEdgeVsLedgeEdgeContact
// (EDGE, POINT), (EDGE, POLY) and (POLY, *) are null-store traps: the mindist
// keeps the lower-dimensional feature on side A.
// ============================================================================

// Helpers local to this file.
namespace
{
    // The original's "cannot happen" null store, kept as a real null
    // dereference: an assert, not an error path.
    void SweepEstimatorUnreachable()
    {
        *reinterpret_cast<volatile int32_t *>(0) = 0;
    }

    // The 16-slot table IVP_InitSweepEstimatorTable fills.
    FIVP_Sweep_Estimator_Handler G_SweepEstimatorTable[16] = {};
} // namespace

// ============================================================================
// IVP_SweepEstimate_BallVsLedge
// Side A is a ball, side B a ledge; the arm is chosen by side B's status
// alone.
// ============================================================================
// Retail: 0x0635fd10
void IVP_SweepEstimate_BallVsLedge(IVP_Sweep_Estimator_Context *Ctx)
{
    IVP_Ledge_Mindist *const Mindist = Ctx->Mindist;
    IVP_Real_Object *const ObjectA = Mindist->synapse[0].l_obj;
    IVP_Real_Object *const ObjectB = Mindist->synapse[1].l_obj;
    IVP_Compact_Edge *const FeatureB = Mindist->synapse[1].edge;

    IVP_NarrowPhaseCacheSlot *const SourceA =
        ObjectA->ResolveNarrowPhaseCacheSlot();

    IVP_Compact_Ledge *const LedgeB = FeatureB->GetCompactLedge();

    // Points is resolved to an absolute pointer here, so the drivers index it
    // directly.
    FIVP_Sweep_Ledge_Side SideB;
    SideB.Points = LedgeB->GetPointArray();
    SideB.Ledge = LedgeB;
    SideB.Source =
        ObjectB->ResolveNarrowPhaseCacheSlot();
    SideB.Object = ObjectB;

    // Cleared before dispatch; the drivers only write nonzero codes.
    Ctx->OutCode = IVP_COLL_NONE;

    // All arms receive the UNMASKED feature edge.
    switch (Mindist->synapse[1].status)
    {
    case IVP_SYNAPSE_POINT:
        Ctx->EstimateBallVsLedgeVertexContact(ObjectA, FeatureB, SourceA, &SideB);
        break;
    case IVP_SYNAPSE_EDGE:
        Ctx->EstimateBallVsLedgeEdgeContact(ObjectA, FeatureB, SourceA, &SideB);
        break;
    case IVP_SYNAPSE_POLY:
        Ctx->EstimateBallVsLedgeFaceContact(FeatureB, SourceA, &SideB);
        break;
    default:
        SweepEstimatorUnreachable();
        break;
    }

    // ObjectA's refcount released first.
    ObjectA->ReleaseNarrowPhaseCacheSlot(
        SourceA);
    ObjectB->ReleaseNarrowPhaseCacheSlot(
        SideB.Source);
}

// ============================================================================
// IVP_SweepEstimate_BallVsBall
// No ledge, no feature edge, no shape switch.
// ============================================================================
// Retail: 0x0635fe30
void IVP_SweepEstimate_BallVsBall(IVP_Sweep_Estimator_Context *Ctx)
{
    IVP_Ledge_Mindist *const Mindist = Ctx->Mindist;
    IVP_Real_Object *const ObjectA = Mindist->synapse[0].l_obj;
    IVP_Real_Object *const ObjectB = Mindist->synapse[1].l_obj;

    IVP_NarrowPhaseCacheSlot *const SourceA =
        ObjectA->ResolveNarrowPhaseCacheSlot();
    IVP_NarrowPhaseCacheSlot *const SourceB =
        ObjectB->ResolveNarrowPhaseCacheSlot();

    Ctx->OutCode = IVP_COLL_NONE;

    Ctx->EstimateBallVsBallContact(SourceA, SourceB);

    ObjectA->ReleaseNarrowPhaseCacheSlot(
        SourceA);
    ObjectB->ReleaseNarrowPhaseCacheSlot(
        SourceB);
}

// ============================================================================
// IVP_SweepEstimate_LedgeVsLedge
// Both sides are ledges; which synapse is "A" is chosen at run time by
// SYNAPSE_SORT_FLAG (TagB is TagA with bit 0 toggled). The `& 3` is kept
// rather than `& 1` because it is what the original computes, so a StateFlags
// with bit 9 set indexes the same place as in the original.
// ============================================================================
// Retail: 0x0635fef0
void IVP_SweepEstimate_LedgeVsLedge(IVP_Sweep_Estimator_Context *Ctx)
{
    IVP_Ledge_Mindist *const Mindist = Ctx->Mindist;

    const uint32_t TagA = (Mindist->StateFlags >> IVP_Mindist_Base::SYNAPSE_SORT_SHIFT) & 3;
    const uint32_t TagB = ((Mindist->StateFlags ^ IVP_Mindist_Base::SYNAPSE_SORT_FLAG) >> IVP_Mindist_Base::SYNAPSE_SORT_SHIFT) & 3;

    IVP_Synapse_Real *const SynapseA = &Mindist->synapse[TagA];
    IVP_Synapse_Real *const SynapseB = &Mindist->synapse[TagB];

    IVP_Real_Object *const ObjectA = SynapseA->l_obj;
    IVP_Compact_Edge *const FeatureA = SynapseA->edge;

    IVP_Compact_Ledge *const LedgeA = FeatureA->GetCompactLedge();

    FIVP_Sweep_Ledge_Side SideA;
    SideA.Points = LedgeA->GetPointArray();
    SideA.Ledge = LedgeA;
    SideA.Source =
        ObjectA->ResolveNarrowPhaseCacheSlot();
    SideA.Object = ObjectA;

    IVP_Real_Object *const ObjectB = SynapseB->l_obj;
    IVP_Compact_Edge *const FeatureB = SynapseB->edge;
    IVP_Compact_Ledge *const LedgeB = FeatureB->GetCompactLedge();

    FIVP_Sweep_Ledge_Side SideB;
    SideB.Points = LedgeB->GetPointArray();
    SideB.Ledge = LedgeB;
    SideB.Source =
        ObjectB->ResolveNarrowPhaseCacheSlot();
    SideB.Object = ObjectB;

    Ctx->OutCode = IVP_COLL_NONE;

    // Unhandled combinations are null-store traps: IVP_SYNAPSE_EDGE on side A
    // accepts only IVP_SYNAPSE_EDGE on B; IVP_SYNAPSE_POLY and
    // IVP_SYNAPSE_BALL on side A are rejected.
    switch (SynapseA->status)
    {
    case IVP_SYNAPSE_POINT:
        switch (SynapseB->status)
        {
        case IVP_SYNAPSE_POINT:
            Ctx->EstimateLedgeVertexVsLedgeVertexContact(FeatureA, FeatureB, &SideA, &SideB);
            break;
        case IVP_SYNAPSE_EDGE:
            Ctx->EstimateLedgeVertexVsLedgeEdgeContact(FeatureA, FeatureB, &SideA, &SideB);
            break;
        case IVP_SYNAPSE_POLY:
            Ctx->EstimateLedgeVertexVsLedgeFaceContact(FeatureA, FeatureB, &SideA, &SideB);
            break;
        default:
            SweepEstimatorUnreachable();
            break;
        }
        break;
    case IVP_SYNAPSE_EDGE:
        if (SynapseB->status == IVP_SYNAPSE_EDGE)
        {
            Ctx->EstimateLedgeEdgeVsLedgeEdgeContact(FeatureA, FeatureB, &SideA, &SideB);
        }
        else
        {
            SweepEstimatorUnreachable();
        }
        break;
    default:
        SweepEstimatorUnreachable();
        break;
    }

    ObjectA->ReleaseNarrowPhaseCacheSlot(
        SideA.Source);
    ObjectB->ReleaseNarrowPhaseCacheSlot(
        SideB.Source);
}

// ============================================================================
// IVP_SweepEstimate_Unreachable: a null store.
// ============================================================================
// Retail: 0x06360080
void IVP_SweepEstimate_Unreachable(IVP_Sweep_Estimator_Context * /*Ctx*/)
{
    SweepEstimatorUnreachable();
}

// ============================================================================
// IVP_InitSweepEstimatorTable
// ============================================================================
// Retail: 0x06360090
void IVP_InitSweepEstimatorTable()
{
    // The trap in all sixteen slots first.
    for (int Index = 0; Index < 16; ++Index)
    {
        G_SweepEstimatorTable[Index] = &IVP_SweepEstimate_Unreachable;
    }

    // The original's store order. Eight of these eleven store the trap
    // again; kept to show that the whole table is written explicitly.
    G_SweepEstimatorTable[3]  = &IVP_SweepEstimate_Unreachable;
    G_SweepEstimatorTable[4]  = &IVP_SweepEstimate_Unreachable;
    G_SweepEstimatorTable[6]  = &IVP_SweepEstimate_Unreachable;
    G_SweepEstimatorTable[7]  = &IVP_SweepEstimate_Unreachable;
    G_SweepEstimatorTable[8]  = &IVP_SweepEstimate_Unreachable;
    G_SweepEstimatorTable[9]  = &IVP_SweepEstimate_Unreachable;
    G_SweepEstimatorTable[10] = &IVP_SweepEstimate_Unreachable;
    G_SweepEstimatorTable[11] = &IVP_SweepEstimate_Unreachable;

    G_SweepEstimatorTable[0]  = &IVP_SweepEstimate_LedgeVsLedge;
    G_SweepEstimatorTable[1]  = &IVP_SweepEstimate_LedgeVsLedge;
    G_SweepEstimatorTable[2]  = &IVP_SweepEstimate_LedgeVsLedge;
    G_SweepEstimatorTable[5]  = &IVP_SweepEstimate_LedgeVsLedge;

    G_SweepEstimatorTable[12] = &IVP_SweepEstimate_BallVsLedge;
    G_SweepEstimatorTable[13] = &IVP_SweepEstimate_BallVsLedge;
    G_SweepEstimatorTable[14] = &IVP_SweepEstimate_BallVsLedge;

    G_SweepEstimatorTable[15] = &IVP_SweepEstimate_BallVsBall;
}

// ============================================================================
// Calls the table entry for TableIndex.
//
// Unguarded, as in the original: both tags are in 0..3, and the table is
// filled by IVP_InitSweepEstimatorTable from the environment constructor
// before any mindist exists.
// ============================================================================
void IVP_InvokeSweepEstimator(int TableIndex, IVP_Sweep_Estimator_Context *Ctx)
{
    G_SweepEstimatorTable[TableIndex](Ctx);
}
