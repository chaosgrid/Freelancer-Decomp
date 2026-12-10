// The contact frame of an IVP_Contact_Point: the side materials, PopulateOwner, UpdateContactFrame
// with the point / edge / polygon frame builders, ComputeMassFactor and the core-pair refresh
// that drives them.
//
// IVP_Contact_Point and IVP_ListManager_CorePairEntry are declared in ivp_mindist.h.
//
// Retail: Common.dll (Ipion physics), IVP_Contact_Point.

#include "ivp_mindist.h"
#include "../ivp_physics/ivp_environment.h"
#include "../ivp_physics/ivp_ov_element.h" // IVP_Mindist_Manager
#include "../ivp_physics/ivp_material.h"
#include "../ivp_utility/ivp_core_trap.h"
#include "Common/PhySys.h"
#include "ivp_mindist_minimize.h" // IVP_Cache_Ledge_Point
#include "ivp_compact_ledge_solver.h"
#include "ivp_compact_surface.h"
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <cassert>
#include <new>
#include <type_traits>

// Helpers local to this file.
namespace
{
    // The 7-bit material tag in bits 24-30 of the triangle
    // header of a tagged IVP_Compact_Edge* (Synapse1.edge/Synapse2.edge).
    // Retail: 0x06356730
    inline uint32_t IVP_ReadFeatureTag7(void* TaggedFeature)
    {
        uint32_t* Base = reinterpret_cast<uint32_t*>(reinterpret_cast<uintptr_t>(TaggedFeature) & ~static_cast<uintptr_t>(0xF));
        return (*Base >> 0x18) & 0x7F;
    }

} // namespace

// Per side: tag 0 -> the object's material; otherwise the environment material
// manager's get_material_by_index(nullptr, Tag). As in the original, the `else`
// branch always uses Synapse1.l_obj's environment.
// Retail: 0x06358bb0
void IVP_Contact_Point::ResolveSideMaterials(IVP_Material** OutArray)
{
    for (int Side = 0; Side < 2; ++Side)
    {
        IVP_Real_Object* SideObject = (Side == 0) ? Synapse1.l_obj : Synapse2.l_obj;
        void* SideFeature = (Side == 0) ? Synapse1.edge : Synapse2.edge;

        const uint32_t Tag = IVP_ReadFeatureTag7(SideFeature);
        if (Tag == 0)
        {
            OutArray[Side] = SideObject->material;
        }
        else
        {
            OutArray[Side] = Synapse1.l_obj->environment->l_material_manager
                ->get_material_by_index(nullptr, static_cast<int>(Tag));
        }
    }
}

// The manager pointer is read once and used for both calls.
// Retail: 0x06358c50
void IVP_Contact_Point::PopulateOwner(IVP_Impact_Solver_Long_Term* Owner)
{
    IVP_Real_Object* ObjectA = this->Synapse1.l_obj;
    IVP_Real_Object* ObjectB = this->Synapse2.l_obj;

    ResolveSideMaterials(Owner->Materials);

    Owner->Objects[0] = ObjectA;
    Owner->Objects[1] = ObjectB;
    Owner->Feature0 = this->Synapse1.edge;
    Owner->Feature1 = this->Synapse2.edge;

    // Elasticity first, then the friction factor.
    IVP_Material_Manager* Manager = ObjectA->environment->l_material_manager;
    Owner->ContactElasticity = Manager->get_elasticity(Owner);
    this->FrictionCoefficient = Manager->get_friction_factor(Owner);
}

// Helpers local to this file.
namespace
{

    // UpdateContactFrame's allocation: the temporary contact frame comes from
    // the environment's sim_unit_mem arena, which the callers reset after the
    // impact pass. The reused block is not cleared: only Status = 0 and
    // PACKED_STATE_RESET_MASK cleared; then Owner is published and
    // long_term_solver_count incremented.
    inline IVP_Impact_Solver_Long_Term* IVP_AllocatePairRecordOwner(IVP_Contact_Point* Candidate)
    {
        static_assert(std::is_trivially_default_constructible<IVP_Impact_Solver_Long_Term>::value &&
                      std::is_trivially_destructible<IVP_Impact_Solver_Long_Term>::value,
                      "Contact frames must not construct or retain owned resources in the scratch arena");
        // The alignas(16) object has tail padding; both sizeof(T) and the
        // original's 0xd8-byte request take the same 0xe0-byte arena slot.
        static_assert(((sizeof(IVP_Impact_Solver_Long_Term) + 0x1fu) & ~size_t(0x1f)) == 0xe0u,
                      "Contact frame must retain the listing's rounded arena stride");
        IVP_Environment* const Environment = Candidate->Synapse1.l_obj->environment;
        void* const Storage = Environment->sim_unit_mem->GetMem(
            static_cast<int>(sizeof(IVP_Impact_Solver_Long_Term)));
        IVP_Impact_Solver_Long_Term* const Owner = ::new (Storage) IVP_Impact_Solver_Long_Term;
        uint32_t PackedState = Owner->PackedState;
        Owner->Status = 0;
        PackedState &= ~IVP_Impact_Solver_Long_Term::PACKED_STATE_RESET_MASK;
        Owner->PackedState = PackedState;
        Candidate->Owner = Owner;
        ++Environment->long_term_solver_count;
        return Owner;
    }

    // Offsets this cluster's three contact-frame builders reach through raw
    // casts or read as a wider type than the header declares. Pinned here
    // rather than in ivp_mindist.h because this file is the only consumer.
    static_assert(offsetof(IVP_Contact_Point, InvFaceNormalLength) == 0x4C, "IVP_Contact_Point+0x4C");
    static_assert(offsetof(IVP_Contact_Point, GapDistance) == 0x58, "IVP_Contact_Point+0x58");
    static_assert(offsetof(IVP_Contact_Point, RecheckFeatureFlags) == 0x60, "IVP_Contact_Point+0x60");
    static_assert(offsetof(IVP_Impact_Solver_Long_Term, ContactNormalWS) == 0x00, "IVP_Impact_Solver_Long_Term+0x00");
    static_assert(offsetof(IVP_Impact_Solver_Long_Term, StateProcessed) == 0x54, "IVP_Impact_Solver_Long_Term+0x54");

    // A FULL DWORD read/modify/write of PackedState, which overlays the byte
    // `StateProcessed` (the impact code in ivp_impact.cpp reads the same packed
    // dword). FrictionIsBroken = 1 when the closest point
    // falls OUTSIDE the matched feature (outside the triangle, or outside the
    // segment's [0,1] range).
    inline void IVP_FlagOwnerContactOutsideFeature(IVP_Impact_Solver_Long_Term* Owner)
    {
        Owner->PackedState = (Owner->PackedState & ~IVP_Impact_Solver_Long_Term::FRICTION_IS_BROKEN_MASK)
                             | IVP_Impact_Solver_Long_Term::FRICTION_IS_BROKEN_TRUE;
    }

    // The owner's ContactNormalWS and TangentAxis0 are 16-byte slots handed to
    // IVP_U_Point methods (normize); the methods touch only k[0..2].
    inline IVP_U_Point* IVP_ContactFrameSlotAsPoint(Vector* Slot)
    {
        return reinterpret_cast<IVP_U_Point*>(Slot);
    }

    uint32_t IVP_ContactFrameFloatBits(float Value)
    {
        uint32_t Bits;
        std::memcpy(&Bits, &Value, sizeof(Bits));
        return Bits;
    }

    // ---------------------------------------------------------------------------
    // The point vs point leaf of UpdateContactFrame (second switch,
    // IVP_SYNAPSE_POINT and IVP_SYNAPSE_BALL); Situation is never read.
    // The tangent reference axis is chosen by x*x >= 0.9f (less or unordered
    // picks the other one).
    // ---------------------------------------------------------------------------
    // Retail: 0x063599f0
    inline void IVP_BuildPointPointContactFrame(IVP_Contact_Point* Candidate, const IVP_U_Point* PointA,
                                                const IVP_U_Point* PointB, IVP_Impact_Solver_Long_Term* Owner, Vector* /*Situation*/)
    {
        IVP_U_Point Delta;
        Delta.x = (float)((double)(PointB->x) - PointA->x);
        Delta.y = (float)((double)(PointB->y) - PointA->y);
        Delta.z = (float)((double)(PointB->z) - PointA->z);
        Candidate->GapDistance = (float)(Delta.real_length_plus_normize());

        Owner->ContactNormalWS.x = Delta.x;
        Owner->ContactNormalWS.y = Delta.y;
        Owner->ContactNormalWS.z = Delta.z;

        double ReferenceR;
        float ReferenceQ;
        if ((double)(Delta.x) * Delta.x >= (double)(0.9f))
        {
            ReferenceR = 0.0;
            ReferenceQ = 1.0f;
        }
        else
        {
            ReferenceR = 1.0;
            ReferenceQ = 0.0f;
        }

        const float YTimesR = (float)((double)(Delta.y) * ReferenceR);
        Owner->TangentAxis0.x = (float)((double)(Delta.y) * ReferenceQ);
        Owner->TangentAxis0.y = (float)((double)(Delta.z) * ReferenceR - (double)(Delta.x) * ReferenceQ);
        Owner->TangentAxis0.z = (float)(0.0 - (double)(YTimesR));
        IVP_ContactFrameSlotAsPoint(&Owner->TangentAxis0)->normize();

        Owner->SolverContactPointWS.x = PointA->x;
        Owner->SolverContactPointWS.y = PointA->y;
        Owner->SolverContactPointWS.z = PointA->z;
    }

    // ---------------------------------------------------------------------------
    // The point vs triangle leaf (second switch, IVP_SYNAPSE_POLY); Situation
    // is never read. When RecheckFeatureFlags' low byte is 1 it is cleared and
    // a point outside the triangle (any QR sign bit) flags the owner. The normal
    // is scaled by InvFaceNormalLength and negated for ContactNormalWS; the
    // tangent is F's edge.
    // ---------------------------------------------------------------------------
    // Retail: 0x06359850
    inline void IVP_BuildPointPolyContactFrame(IVP_Contact_Point* Candidate, const IVP_U_Point* Point,
                                               const IVP_Compact_Edge* F, const IVP_Cache_Ledge_Point* CacheF,
                                               IVP_Impact_Solver_Long_Term* Owner, Vector* /*Situation*/)
    {
        Owner->SolverContactPointWS.x = Point->x;
        Owner->SolverContactPointWS.y = Point->y;
        Owner->SolverContactPointWS.z = Point->z;

        IVP_U_Point LocalPoint;
        CacheF->cache_object->transform_world_to_slot_space(Point, &LocalPoint);

        if (static_cast<uint8_t>(Candidate->RecheckFeatureFlags) == 1)
        {
            Candidate->RecheckFeatureFlags &= 0xFFFFFF00u;
            IVP_Unscaled_QR_Result Qr;
            IVP_Compact_Ledge_Solver::calc_unscaled_qr_vals_F_space(CacheF->compact_ledge, F, &LocalPoint, &Qr);
            const uint32_t SignBits = (IVP_ContactFrameFloatBits(Qr.Checks[1]) | IVP_ContactFrameFloatBits(Qr.Checks[2])) |
                                      IVP_ContactFrameFloatBits(Qr.Checks[0]);
            if ((SignBits & 0x80000000u) != 0u)
                IVP_FlagOwnerContactOutsideFeature(Owner);
        }

        IVP_U_Point Normal;
        IVP_Compact_Ledge_Solver::calc_hesse_vec_object_not_normized(F, CacheF->compact_ledge, &Normal);
        const double InvNormalLength = Candidate->InvFaceNormalLength;
        Normal.y = (float)((double)(Normal.y) * InvNormalLength);
        Normal.z = (float)((double)(Normal.z) * InvNormalLength);
        Normal.x = (float)((double)(Normal.x) * InvNormalLength);

        IVP_U_Point WorldNormal;
        CacheF->cache_object->rotate_slot_to_world_space(&Normal, &WorldNormal);

        const IVP_U_Float_Point* const V0 = CacheF->compact_poly_points + F->GetStartPointIndex();
        const IVP_U_Float_Point* const V1 = CacheF->compact_poly_points + F->GetNextEdge()->GetStartPointIndex();
        const double PointDot = ((double)(Normal.z) * LocalPoint.z + (double)(Normal.y) * LocalPoint.y) +
                                (double)(LocalPoint.x) * Normal.x;
        const double VertexDot = ((double)(Normal.z) * V0->Z + (double)(Normal.y) * V0->Y) +
                                 (double)(Normal.x) * V0->X;
        Candidate->GapDistance = (float)(PointDot - VertexDot);

        Owner->ContactNormalWS.x = (float)((double)(WorldNormal.x) * -1.0f);
        Owner->ContactNormalWS.y = (float)((double)(WorldNormal.y) * -1.0f);
        Owner->ContactNormalWS.z = (float)((double)(WorldNormal.z) * -1.0f);

        IVP_U_Point EdgeVec;
        EdgeVec.x = (float)((double)(V1->X) - V0->X);
        EdgeVec.y = (float)((double)(V1->Y) - V0->Y);
        EdgeVec.z = (float)((double)(V1->Z) - V0->Z);
        IVP_U_Point Tangent;
        CacheF->cache_object->rotate_slot_to_world_space(&EdgeVec, &Tangent); // the original writes TangentAxis0 directly
        Owner->TangentAxis0.x = Tangent.x;
        Owner->TangentAxis0.y = Tangent.y;
        Owner->TangentAxis0.z = Tangent.z;
    }

    // ---------------------------------------------------------------------------
    // The point vs edge leaf (second switch, IVP_SYNAPSE_EDGE); Situation is
    // never read. p = t x e scaled to a unit vector (or (1, 0, 0) when
    // d*d <= 1e-10f or unordered); the normal is p x e. When
    // RecheckFeatureFlags' low byte is 1 it is cleared and a projection
    // parameter outside [0, 1] (or unordered) flags the owner.
    // ---------------------------------------------------------------------------
    // Retail: 0x06359ae0
    inline void IVP_BuildPointEdgeContactFrame(IVP_Contact_Point* Candidate, const IVP_U_Point* Point,
                                               const IVP_Compact_Edge* K, const IVP_Cache_Ledge_Point* CacheK,
                                               IVP_Impact_Solver_Long_Term* Owner, Vector* /*Situation*/)
    {
        IVP_U_Point V0;
        IVP_U_Point V1;
        IVP_Compact_Ledge_Solver::give_world_coords_AT(K, CacheK, &V0);
        IVP_Compact_Ledge_Solver::give_world_coords_AT(K->GetNextEdge(), CacheK, &V1);

        Vector EdgeDir;
        EdgeDir.x = (float)((double)(V1.x) - V0.x);
        EdgeDir.y = (float)((double)(V1.y) - V0.y);
        EdgeDir.z = (float)((double)(V1.z) - V0.z);
        Vector ToPoint;
        ToPoint.x = (float)((double)(Point->x) - V0.x);
        ToPoint.y = (float)((double)(Point->y) - V0.y);
        ToPoint.z = (float)((double)(Point->z) - V0.z);

        const float EdgeQuadLength = (float)(
            ((double)(EdgeDir.z) * EdgeDir.z + (double)(EdgeDir.y) * EdgeDir.y) +
            (double)(EdgeDir.x) * EdgeDir.x);
        const float InvEdgeLength = (float)(1.0 / std::sqrt((double)(EdgeQuadLength)));

        IVP_U_Point Perp;
        Perp.x = (float)((double)(ToPoint.z) * EdgeDir.y - (double)(EdgeDir.z) * ToPoint.y);
        Perp.y = (float)((double)(EdgeDir.z) * ToPoint.x - (double)(ToPoint.z) * EdgeDir.x);
        Perp.z = (float)((double)(ToPoint.y) * EdgeDir.x - (double)(EdgeDir.y) * ToPoint.x);

        const double Distance = Perp.real_length() * InvEdgeLength; // kept unrounded
        Candidate->GapDistance = (float)(Distance);
        if (Distance * Distance > (double)(1.0e-10f))
        {
            const double Scale = InvEdgeLength / Distance;
            Perp.z = (float)((double)(Perp.z) * Scale);
            Perp.x = (float)((double)(Perp.x) * Scale);
            Perp.y = (float)((double)(Perp.y) * Scale);
        }
        else
        {
            Perp.x = 1.0f;
            Perp.y = 0.0f;
            Perp.z = 0.0f;
        }

        Owner->ContactNormalWS.x = (float)((double)(Perp.z) * EdgeDir.y - (double)(Perp.y) * EdgeDir.z);
        Owner->ContactNormalWS.y = (float)((double)(EdgeDir.z) * Perp.x - (double)(Perp.z) * EdgeDir.x);
        Owner->ContactNormalWS.z = (float)((double)(Perp.y) * EdgeDir.x - (double)(EdgeDir.y) * Perp.x);
        IVP_ContactFrameSlotAsPoint(&Owner->ContactNormalWS)->normize();

        Owner->SolverContactPointWS.x = Point->x;
        Owner->SolverContactPointWS.y = Point->y;
        Owner->SolverContactPointWS.z = Point->z;
        Owner->TangentAxis0.x = Perp.x;
        Owner->TangentAxis0.y = Perp.y;
        Owner->TangentAxis0.z = Perp.z;

        if (static_cast<uint8_t>(Candidate->RecheckFeatureFlags) == 1)
        {
            Candidate->RecheckFeatureFlags &= 0xFFFFFF00u;
            // EdgeDir . ToPoint, summed as (t.z*e.z + t.y*e.y) + t.x*e.x.
            const double Dot = ((double)(ToPoint.z) * EdgeDir.z + (double)(ToPoint.y) * EdgeDir.y) +
                               (double)(ToPoint.x) * EdgeDir.x;
            const double Along = Dot * ((double)(InvEdgeLength) * InvEdgeLength);
            if (!(Along >= 0.0) || Along > 1.0)
                IVP_FlagOwnerContactOutsideFeature(Owner);
        }
    }

    // The edge vs edge leaf (first switch, IVP_SYNAPSE_EDGE) is
    // IVP_Contact_Point::CalcFrictionEdgeEdge in ivp_contact_point.cpp.

} // namespace -- IVP_Contact_Point::UpdateContactFrame has external linkage
  // (ivp_friction_solver.cpp calls it too).

// ---------------------------------------------------------------------------
// Builds the record's contact frame.
//   * The owner comes from the environment's short-term arena (see
//     IVP_AllocatePairRecordOwner); the caller's arena reset reclaims it.
//   * Shape tags are the sign-extended low bytes of Synapse1.status /
//     Synapse2.status; side 2's cache is built before side 1's.
//   * First switch on tag1: IVP_SYNAPSE_POINT vertex, IVP_SYNAPSE_EDGE
//     edge-edge (CalcFrictionEdgeEdge, then the tail), IVP_SYNAPSE_BALL
//     (A = cache origin, RecheckFeatureFlags low byte = 1), else CORE trap
//     and the tail. Second switch on tag2 (unsigned) picks
//     the point-point / point-edge / point-triangle leaf.
//   * Tail: contact point pushed out by object1's extra_radius; the gap
//     loses both radii and is clamped at 0 (less or unordered); both cache
//     refcounts dropped; TangentAxis1 = n x t0; per side (kinematic cores
//     zeroed) the object-space lever arm, its cross with the normal, the point
//     speed and the effective-mass term; then the friction displacement
//     (SpanFrictionS) is advanced by the tangential relative speed times
//     the time since the record's stamp, and the stamp is renewed.
// ---------------------------------------------------------------------------
// Retail: 0x0635a1e0
void IVP_Contact_Point::UpdateContactFrame()
{
    IVP_Impact_Solver_Long_Term* const NewOwner = IVP_AllocatePairRecordOwner(this);

    const int32_t ShapeTag1 = static_cast<int8_t>(static_cast<uint8_t>(Synapse1.status & 0xFFu));
    const int32_t ShapeTag2 = static_cast<int8_t>(static_cast<uint8_t>(Synapse2.status & 0xFFu));
    Vector Situation = { 0.0f, 0.0f, 0.0f };

    IVP_Compact_Edge* const Edge2 = Synapse2.edge;
    IVP_Cache_Ledge_Point Cache2;
    Cache2.compact_ledge = Edge2->GetCompactLedge();
    Cache2.cache_object = Synapse2.l_obj->ResolveNarrowPhaseCacheSlot();
    Cache2.object = Synapse2.l_obj;
    Cache2.compact_poly_points = Cache2.compact_ledge->GetPointArray();
    // The library's friction synapse; none of the leaves reads it.
    Cache2.friction_synapse = &Synapse2;

    IVP_Compact_Edge* const Edge1 = Synapse1.edge;
    IVP_Cache_Ledge_Point Cache1;
    Cache1.compact_ledge = Edge1->GetCompactLedge();
    Cache1.cache_object = Synapse1.l_obj->ResolveNarrowPhaseCacheSlot();
    Cache1.object = Synapse1.l_obj;
    Cache1.compact_poly_points = Cache1.compact_ledge->GetPointArray();
    Cache1.friction_synapse = &Synapse1;

    IVP_U_Point PointA;
    IVP_U_Point PointB;
    bool bSecondSwitch = true;
    switch (ShapeTag1)
    {
    case IVP_SYNAPSE_POINT:
        IVP_Compact_Ledge_Solver::give_world_coords_AT(Edge1, &Cache1, &PointA);
        break;
    case IVP_SYNAPSE_EDGE:
        CalcFrictionEdgeEdge(Edge1, Edge2, &Cache1, &Cache2, NewOwner, &Situation);
        bSecondSwitch = false;
        break;
    case IVP_SYNAPSE_BALL:
        PointA.x = Cache1.cache_object->WorldTransform.vv.x;
        PointA.y = Cache1.cache_object->WorldTransform.vv.y;
        PointA.z = Cache1.cache_object->WorldTransform.vv.z;
        RecheckFeatureFlags = (RecheckFeatureFlags & 0xFFFFFF01u) | 0x1u;
        break;
    default:
        // The library's CORE trap; retail then runs the tail.
        IVP_CoreTrap();
        bSecondSwitch = false;
        break;
    }

    if (bSecondSwitch)
    {
        switch (static_cast<uint32_t>(ShapeTag2))
        {
        case IVP_SYNAPSE_POINT:
            IVP_Compact_Ledge_Solver::give_world_coords_AT(Edge2, &Cache2, &PointB);
            IVP_BuildPointPointContactFrame(this, &PointA, &PointB, NewOwner, &Situation);
            break;
        case IVP_SYNAPSE_EDGE:
            IVP_BuildPointEdgeContactFrame(this, &PointA, Edge2, &Cache2, NewOwner, &Situation);
            break;
        case IVP_SYNAPSE_POLY:
            IVP_BuildPointPolyContactFrame(this, &PointA, Edge2, &Cache2, NewOwner, &Situation);
            break;
        case IVP_SYNAPSE_BALL:
            IVP_BuildPointPointContactFrame(this, &PointA, &Cache2.cache_object->WorldTransform.vv, NewOwner, &Situation);
            break;
        default:
            IVP_CoreTrap();
            break;
        }
    }

    // SolverContactPointWS += r1 * ContactNormalWS, in y, z, x order.
    const float Radius1 = Synapse1.l_obj->extra_radius;
    NewOwner->SolverContactPointWS.y = (float)((double)(Radius1) * NewOwner->ContactNormalWS.y + NewOwner->SolverContactPointWS.y);
    NewOwner->SolverContactPointWS.z = (float)((double)(Radius1) * NewOwner->ContactNormalWS.z + NewOwner->SolverContactPointWS.z);
    NewOwner->SolverContactPointWS.x = (float)((double)(Radius1) * NewOwner->ContactNormalWS.x + NewOwner->SolverContactPointWS.x);

    const double SurfaceGap = (double)(GapDistance) -
                              ((double)(Synapse2.l_obj->extra_radius) + Radius1);
    GapDistance = (float)(SurfaceGap);
    if (!(SurfaceGap >= 0.0))
        GapDistance = 0.0f;

    --Cache1.cache_object->RefCount;
    --Cache2.cache_object->RefCount;

    IVP_ContactFrameSlotAsPoint(&NewOwner->TangentAxis0)->normize();

    // TangentAxis1 = n x t0.
    const Vector& Normal = NewOwner->ContactNormalWS;
    const Vector& Tangent0 = NewOwner->TangentAxis0;
    NewOwner->TangentAxis1.x = (float)((double)(Normal.y) * Tangent0.z - (double)(Tangent0.y) * Normal.z);
    NewOwner->TangentAxis1.y = (float)((double)(Normal.z) * Tangent0.x - (double)(Normal.x) * Tangent0.z);
    NewOwner->TangentAxis1.z = (float)((double)(Tangent0.y) * Normal.x - (double)(Normal.y) * Tangent0.x);

    Vector RelativeSpeed;

    // ---- side 1, object1's core ----
    IVP_Core* const Core0 = Synapse1.l_obj->core;
    if ((Core0->Flags & IVP_CORE_PHYSICAL_UNMOVEABLE) != 0)
    {
        RelativeSpeed.x = 0.0f;
        RelativeSpeed.y = 0.0f;
        RelativeSpeed.z = 0.0f;
        NewOwner->EffectiveMassDenom = 0.0f;
        NewOwner->CoordOS[0].x = 0.0f;
        NewOwner->CoordOS[0].y = 0.0f;
        NewOwner->CoordOS[0].z = 0.0f;
        NewOwner->CoordOSCrossNormal[0].x = 0.0f;
        NewOwner->CoordOSCrossNormal[0].y = 0.0f;
        NewOwner->CoordOSCrossNormal[0].z = 0.0f;
        NewOwner->ContactCores[0] = nullptr;
    }
    else
    {
        const IVP_U_Matrix& M = Core0->MWorldFCore;
        const double Dx = (double)(NewOwner->SolverContactPointWS.x) - M.vv.x;
        const double Dy = (double)(NewOwner->SolverContactPointWS.y) - M.vv.y;
        const double Dz = (double)(NewOwner->SolverContactPointWS.z) - M.vv.z;
        Vector& Coord = NewOwner->CoordOS[0];
        Coord.x = (float)((M.rows[1].x * Dy + M.rows[2].x * Dz) + M.rows[0].x * Dx);
        Coord.y = (float)((M.rows[1].y * Dy + M.rows[2].y * Dz) + M.rows[0].y * Dx);
        Coord.z = (float)((M.rows[1].z * Dy + M.rows[2].z * Dz) + M.rows[0].z * Dx);

        // The normal in object space; x stays double.
        const double NormalOSx = ((double)(M.rows[1].x) * Normal.y + (double)(M.rows[2].x) * Normal.z) +
                                 (double)(M.rows[0].x) * Normal.x;
        const float NormalOSy = (float)(((double)(M.rows[2].y) * Normal.z + (double)(M.rows[0].y) * Normal.x) +
                                                   (double)(M.rows[1].y) * Normal.y);
        const float NormalOSz = (float)(((double)(M.rows[1].z) * Normal.y + (double)(M.rows[2].z) * Normal.z) +
                                                   (double)(M.rows[0].z) * Normal.x);

        const float CrossZa = (float)((double)(NormalOSy) * Coord.x);
        const float CrossZb = (float)(NormalOSx * Coord.y);
        NewOwner->CoordOSCrossNormal[0].x = (float)((double)(NormalOSz) * Coord.y - (double)(NormalOSy) * Coord.z);
        NewOwner->CoordOSCrossNormal[0].y = (float)(NormalOSx * Coord.z - (double)(NormalOSz) * Coord.x);
        NewOwner->CoordOSCrossNormal[0].z = (float)((double)(CrossZa) - CrossZb);

        Core0->calc_point_speed_ws(&NewOwner->CoordOS[0], &Core0->Speed, &Core0->RotSpeed,
                                   &RelativeSpeed);

        const Vector& Cross = NewOwner->CoordOSCrossNormal[0];
        NewOwner->EffectiveMassDenom = (float)(
            (((double)(Cross.z) * Core0->InvRotInertia.z * Cross.z +
              (double)(Cross.y) * Core0->InvRotInertia.y * Cross.y) +
             (double)(Cross.x) * Core0->InvRotInertia.x * Cross.x) +
            Core0->InvMass);
        NewOwner->ContactCores[0] = Core0;
    }

    // ---- side 2, object2's core: the same with its own operand order ----
    IVP_Core* const Core1 = Synapse2.l_obj->core;
    if ((Core1->Flags & IVP_CORE_PHYSICAL_UNMOVEABLE) != 0)
    {
        NewOwner->CoordOS[1].x = 0.0f;
        NewOwner->CoordOS[1].y = 0.0f;
        NewOwner->CoordOS[1].z = 0.0f;
        NewOwner->CoordOSCrossNormal[1].x = 0.0f;
        NewOwner->CoordOSCrossNormal[1].y = 0.0f;
        NewOwner->CoordOSCrossNormal[1].z = 0.0f;
        NewOwner->ContactCores[1] = nullptr;
    }
    else
    {
        const IVP_U_Matrix& M = Core1->MWorldFCore;
        const double Dx = (double)(NewOwner->SolverContactPointWS.x) - M.vv.x;
        const double Dy = (double)(NewOwner->SolverContactPointWS.y) - M.vv.y;
        const double Dz = (double)(NewOwner->SolverContactPointWS.z) - M.vv.z;
        Vector& Coord = NewOwner->CoordOS[1];
        Coord.x = (float)((M.rows[2].x * Dz + M.rows[1].x * Dy) + M.rows[0].x * Dx);
        Coord.y = (float)((M.rows[0].y * Dx + M.rows[1].y * Dy) + M.rows[2].y * Dz);
        Coord.z = (float)((M.rows[2].z * Dz + M.rows[0].z * Dx) + M.rows[1].z * Dy);

        const double NormalOSx = ((double)(M.rows[2].x) * Normal.z + (double)(M.rows[0].x) * Normal.x) +
                                 (double)(M.rows[1].x) * Normal.y;
        const float NormalOSy = (float)(((double)(M.rows[1].y) * Normal.y + (double)(M.rows[2].y) * Normal.z) +
                                                   (double)(M.rows[0].y) * Normal.x);
        const float NormalOSz = (float)(((double)(M.rows[2].z) * Normal.z + (double)(M.rows[0].z) * Normal.x) +
                                                   (double)(M.rows[1].z) * Normal.y);

        const float CrossZa = (float)((double)(NormalOSy) * Coord.x);
        const float CrossZb = (float)(NormalOSx * Coord.y);
        NewOwner->CoordOSCrossNormal[1].x = (float)((double)(NormalOSz) * Coord.y - (double)(NormalOSy) * Coord.z);
        NewOwner->CoordOSCrossNormal[1].y = (float)(NormalOSx * Coord.z - (double)(NormalOSz) * Coord.x);
        NewOwner->CoordOSCrossNormal[1].z = (float)((double)(CrossZa) - CrossZb);

        Vector PointSpeed1;
        Core1->calc_point_speed_ws(&NewOwner->CoordOS[1], &Core1->Speed, &Core1->RotSpeed,
                                   &PointSpeed1);
        // RelativeSpeed -= PointSpeed1.
        RelativeSpeed.y = (float)((double)(RelativeSpeed.y) - PointSpeed1.y);
        RelativeSpeed.z = (float)((double)(RelativeSpeed.z) - PointSpeed1.z);
        RelativeSpeed.x = (float)((double)(RelativeSpeed.x) - PointSpeed1.x);

        const Vector& Cross = NewOwner->CoordOSCrossNormal[1];
        NewOwner->EffectiveMassDenom = (float)(
            ((((double)(Core1->InvRotInertia.z) * Cross.z * Cross.z +
               (double)(Cross.y) * Core1->InvRotInertia.y * Cross.y) +
              (double)(Core1->InvRotInertia.x) * Cross.x * Cross.x) +
             Core1->InvMass) +
            NewOwner->EffectiveMassDenom);
        NewOwner->ContactCores[1] = Core1;
    }

    NewOwner->EffectiveMassDenomRecip = (float)(1.0 / (double)(NewOwner->EffectiveMassDenom));

    IVP_Environment* const Env = Synapse1.l_obj->environment;
    const float NowBase = Env->current_time.time_base;
    const float NowOffset = Env->current_time.time_offset;
    const double DeltaTime = (((double)(NowBase) - LastRecalcTimeBase) + NowOffset) - LastRecalcTimeOffset;
    LastRecalcTimeBase = NowBase;
    LastRecalcTimeOffset = NowOffset;

    const double Slip0 = ((double)(RelativeSpeed.z) * NewOwner->TangentAxis0.z + (double)(RelativeSpeed.y) * NewOwner->TangentAxis0.y) +
                         (double)(RelativeSpeed.x) * NewOwner->TangentAxis0.x;
    SpanFrictionS[0] = (float)((double)(SpanFrictionS[0]) - Slip0 * DeltaTime);
    const double Slip1 = ((double)(RelativeSpeed.z) * NewOwner->TangentAxis1.z + (double)(RelativeSpeed.y) * NewOwner->TangentAxis1.y) +
                         (double)(RelativeSpeed.x) * NewOwner->TangentAxis1.x;
    SpanFrictionS[1] = (float)((double)(SpanFrictionS[1]) - Slip1 * DeltaTime);
}

// ---------------------------------------------------------------------------
// IVP_ListManager_CorePairEntry::RefreshAttachedCtxAndCountLive and
// IVP_Contact_Point::ComputeMassFactor (declared in ivp_mindist.h) live
// here next to the IVP_Contact_Point::PopulateOwner / material helpers.
// ---------------------------------------------------------------------------

// The caller passes its friction system as Manager.
// The live count starts at n_elems and each element is re-read per iteration;
// Record->Owner is read AFTER UpdateContactFrame (which replaces it). A record
// whose owner's FrictionIsBroken is 1 is removed
// (RemoveDistFromSystem) and not counted.
// Retail: 0x06355c10
int IVP_ListManager_CorePairEntry::RefreshAttachedCtxAndCountLive(IVP_ListManager* Manager)
{
    int LiveCount = static_cast<int>(AttachedCtx.n_elems);

    for (int I = LiveCount - 1; I >= 0; --I)
    {
        IVP_Contact_Point* Record = AttachedCtx.elems[I];

        Record->UpdateContactFrame();
        IVP_Impact_Solver_Long_Term* Owner = Record->Owner;
        Record->PopulateOwner(Owner);

        const uint32_t PackedState = Owner->PackedState;
        if ((PackedState & IVP_Impact_Solver_Long_Term::FRICTION_IS_BROKEN_MASK) == IVP_Impact_Solver_Long_Term::FRICTION_IS_BROKEN_TRUE)
        {
            --LiveCount;
            Manager->RemoveDistFromSystem(Record);
        }
    }

    return LiveCount;
}

// MassFactor = reciprocal two-body reduced mass of the
// two cores at the owner's CoordOS[0/1] lever arms
// (calc_conservative_effective_mass); a kinematic core
// (IVP_CORE_PHYSICAL_UNMOVEABLE or IVP_CORE_PINNED) contributes nothing and the
// other side's effective mass is used alone (rounded once). SolverMode = 1 when
// either material has SecondFrictionXEnabled. In the two-sided case both masses
// are rounded to float before the combination.
// Retail: 0x063562d0
void IVP_Contact_Point::ComputeMassFactor()
{
    IVP_Material* Materials[2];
    ResolveSideMaterials(Materials);

    if (Materials[0]->SecondFrictionXEnabled != 0 || Materials[1]->SecondFrictionXEnabled != 0)
    {
        SolverMode = 1;
    }

    IVP_Core* Core1 = Synapse1.l_obj->core;
    IVP_Core* Core2 = Synapse2.l_obj->core;

    if ((Core1->Flags & IVP_CORE_PHYSICAL_UNMOVEABLE) != 0 || (Core1->Flags & IVP_CORE_PINNED) != 0)
    {
        const double EffMass = Core2->calc_conservative_effective_mass(&Owner->CoordOS[1]);
        MassFactor = (float)(1.0 / EffMass);
        return;
    }
    if ((Core2->Flags & IVP_CORE_PHYSICAL_UNMOVEABLE) != 0 || (Core2->Flags & IVP_CORE_PINNED) != 0)
    {
        const double EffMass = Core1->calc_conservative_effective_mass(&Owner->CoordOS[0]);
        MassFactor = (float)(1.0 / EffMass);
        return;
    }

    const float EffMass0 = (float)(Core1->calc_conservative_effective_mass(&Owner->CoordOS[0]));
    const float EffMass1 = (float)(Core2->calc_conservative_effective_mass(&Owner->CoordOS[1]));
    const double Reduced = ((double)(EffMass1) * EffMass0) / ((double)(EffMass1) + EffMass0);
    MassFactor = (float)(1.0 / Reduced);
}
