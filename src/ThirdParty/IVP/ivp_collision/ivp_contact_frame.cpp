// The contact frame of an IVP_Contact_Point: the side materials, PopulateOwner, UpdateContactFrame
// with the point / edge / polygon frame builders, ComputeMassFactor and the core-pair refresh
// that drives them.
//
// IVP_Contact_Point and IVP_ListManager_CorePairEntry are declared in ivp_mindist.h.
//
// Retail: Common.dll (Ipion physics), IVP_Contact_Point (06358bb0..0635a900, 063562d0).

#include "ivp_mindist.h"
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

// Helpers local to this file.
namespace
{
    // FUN_06356bc0 is IVP_Ledge_Mindist::try_to_generate_managed_friction (ivp_contact_point.cpp).
    // FUN_06358ee0 is in ivp_physics/ivp_impact.cpp; its callees FUN_06358bb0
    // and FUN_06358c50 follow.

    // FUN_06356730: the 7-bit material tag in bits 24-30 of the triangle
    // header of a tagged IVP_Compact_Edge* (Synapse1.edge/Synapse2.edge).
    inline uint32_t IVP_ReadFeatureTag7(void* TaggedFeature)
    {
        uint32_t* Base = reinterpret_cast<uint32_t*>(reinterpret_cast<uintptr_t>(TaggedFeature) & ~static_cast<uintptr_t>(0xF));
        return (*Base >> 0x18) & 0x7F;
    }

} // namespace

// FUN_06358bb0, thiscall (this = the contact point), RET 4. Per side: tag 0 ->
// the object's material (+0x8c); otherwise the environment material
// manager's get_material_by_index(nullptr, Tag). The `else` branch always
// uses Synapse1.l_obj's environment (EBX is loaded once before the loop).
// Callers: 06353b50, 063562d0, 06358c50, 06359390.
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

// FUN_06358c50, thiscall (this = the contact point), RET 4. The manager pointer
// is read once and used for both dispatches.
void IVP_Contact_Point::PopulateOwner(IVP_Impact_Solver_Long_Term* Owner)
{
    IVP_Real_Object* ObjectA = this->Synapse1.l_obj;
    IVP_Real_Object* ObjectB = this->Synapse2.l_obj;

    ResolveSideMaterials(Owner->Materials);

    Owner->Objects[0] = ObjectA;
    Owner->Objects[1] = ObjectB;
    Owner->Feature0 = this->Synapse1.edge;
    Owner->Feature1 = this->Synapse2.edge;

    // Slot 2 (elasticity) into Owner+0x60, then slot 1 (friction) into
    // this+0x44.
    IVP_Material_Manager* Manager = ObjectA->environment->l_material_manager;
    Owner->ContactElasticity = Manager->get_elasticity(Owner);
    this->FrictionCoefficient = Manager->get_friction_factor(Owner);
}

// Helpers local to this file.
namespace
{

    // FUN_0635a1e0's allocation (:0635a1e9): the temporary contact frame comes
    // from the arena at environment+0xa4 (FUN_06347380, 0xd8 bytes), which the
    // callers reset after the impact pass. The reused block is not cleared:
    // only Status (+0x52) = 0 and the dword at +0x54 &= 0xfffffc00; then Owner
    // is published and environment+0x80 incremented.
    inline IVP_Impact_Solver_Long_Term* IVP_AllocatePairRecordOwner(IVP_Contact_Point* Candidate)
    {
        static_assert(std::is_trivially_default_constructible<IVP_Impact_Solver_Long_Term>::value &&
                      std::is_trivially_destructible<IVP_Impact_Solver_Long_Term>::value,
                      "Contact frames must not construct or retain owned resources in the scratch arena");
        // The modern alignas(16) object has tail padding; both sizeof(T) and
        // retail's 0xd8 request consume the same 0xe0-byte arena slot.
        static_assert(((sizeof(IVP_Impact_Solver_Long_Term) + 0x1fu) & ~size_t(0x1f)) == 0xe0u,
                      "Contact frame must retain the listing's rounded arena stride");
        IVP_Environment* const Environment = Candidate->Synapse1.l_obj->environment;
        void* const Storage = Environment->sim_unit_mem->GetMem(
            static_cast<int>(sizeof(IVP_Impact_Solver_Long_Term)));
        IVP_Impact_Solver_Long_Term* const Owner = ::new (Storage) IVP_Impact_Solver_Long_Term;
        uint32_t PackedState = Owner->PackedState;
        Owner->Status = 0;
        PackedState &= 0xfffffc00u;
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

    // :063598cc and :06359ceb: a FULL DWORD read/modify/write of PackedState,
    // which overlays the byte `StateProcessed` (06358ee0 reads the same packed
    // dword). Bit 0x200 cleared, 0x100 set when the closest point
    // falls OUTSIDE the matched feature (outside the triangle, or outside the
    // segment's [0,1] range).
    inline void IVP_FlagOwnerContactOutsideFeature(IVP_Impact_Solver_Long_Term* Owner)
    {
        Owner->PackedState = (Owner->PackedState & 0xFFFFFDFFu) | 0x00000100u;
    }

    // The owner's ContactNormalWS (+0x00) and TangentAxis0 (+0x78) are 16-byte
    // slots that retail hands to IVP_U_Float_Point methods (FUN_06347ef0 with
    // ECX = owner / owner+0x78); the methods touch only k[0..2].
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
    // FUN_063599f0 (thiscall on the record, RET 0x10): the point vs point
    // leaf of 0635a1e0 (second switch cases 0 and 3); Situation is never read.
    // The tangent reference axis is chosen by x*x >= 0.9f (less or unordered
    // picks the other one).
    // ---------------------------------------------------------------------------
    inline void IVP_BuildPointPointContactFrame(IVP_Contact_Point* Candidate, const IVP_U_Point* PointA,
                                                const IVP_U_Point* PointB, IVP_Impact_Solver_Long_Term* Owner, Vector* /*Situation*/)
    {
        IVP_U_Point Delta;
        Delta.x = (float)((double)(PointB->x) - PointA->x);
        Delta.y = (float)((double)(PointB->y) - PointA->y);
        Delta.z = (float)((double)(PointB->z) - PointA->z);
        Candidate->GapDistance = (float)(Delta.real_length_plus_normize()); // FUN_06347e90

        Owner->ContactNormalWS.x = Delta.x;
        Owner->ContactNormalWS.y = Delta.y;
        Owner->ContactNormalWS.z = Delta.z;

        double ReferenceR;
        float ReferenceQ;
        if ((double)(Delta.x) * Delta.x >= (double)(0.9f)) // DAT_063a53fc
        {
            ReferenceR = 0.0; // DAT_063a53d4
            ReferenceQ = 1.0f;
        }
        else
        {
            ReferenceR = 1.0; // DAT_063a53d0
            ReferenceQ = 0.0f;
        }

        const float YTimesR = (float)((double)(Delta.y) * ReferenceR); // spilled to param_3
        Owner->TangentAxis0.x = (float)((double)(Delta.y) * ReferenceQ);
        Owner->TangentAxis0.y = (float)((double)(Delta.z) * ReferenceR - (double)(Delta.x) * ReferenceQ);
        Owner->TangentAxis0.z = (float)(0.0 - (double)(YTimesR));
        IVP_ContactFrameSlotAsPoint(&Owner->TangentAxis0)->normize(); // FUN_06347ef0

        Owner->SolverContactPointWS.x = PointA->x;
        Owner->SolverContactPointWS.y = PointA->y;
        Owner->SolverContactPointWS.z = PointA->z;
    }

    // ---------------------------------------------------------------------------
    // FUN_06359850 (thiscall on the record, RET 0x14): the point vs triangle
    // leaf (second switch case 2); Situation is never read. When record+0x60's
    // low byte is 1 it is cleared and a point outside the triangle (any QR
    // sign bit) flags the owner. The normal is scaled by record+0x4c and
    // negated (DAT_063a5498) for ContactNormalWS; the tangent is F's edge.
    // ---------------------------------------------------------------------------
    inline void IVP_BuildPointPolyContactFrame(IVP_Contact_Point* Candidate, const IVP_U_Point* Point,
                                               const IVP_Compact_Edge* F, const IVP_Cache_Ledge_Point* CacheF,
                                               IVP_Impact_Solver_Long_Term* Owner, Vector* /*Situation*/)
    {
        Owner->SolverContactPointWS.x = Point->x;
        Owner->SolverContactPointWS.y = Point->y;
        Owner->SolverContactPointWS.z = Point->z;

        IVP_U_Point LocalPoint;
        CacheF->cache_object->transform_world_to_slot_space(Point, &LocalPoint); // FUN_0634d860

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
        CacheF->cache_object->rotate_slot_to_world_space(&Normal, &WorldNormal); // FUN_0634d9d0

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
        CacheF->cache_object->rotate_slot_to_world_space(&EdgeVec, &Tangent); // retail writes Owner+0x78 directly
        Owner->TangentAxis0.x = Tangent.x;
        Owner->TangentAxis0.y = Tangent.y;
        Owner->TangentAxis0.z = Tangent.z;
    }

    // ---------------------------------------------------------------------------
    // FUN_06359ae0 (thiscall on the record, RET 0x14): the point vs edge leaf
    // (second switch case 1); Situation is never read. p = t x e scaled to a
    // unit vector (or (1, 0, 0) when d*d <= 1e-10f or unordered); the normal is
    // p x e. When record+0x60's low byte is 1 it is cleared and a projection
    // parameter outside [0, 1] (or unordered) flags the owner.
    // ---------------------------------------------------------------------------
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
        const float InvEdgeLength = (float)(1.0 / std::sqrt((double)(EdgeQuadLength))); // FUN_06347df0

        IVP_U_Point Perp;
        Perp.x = (float)((double)(ToPoint.z) * EdgeDir.y - (double)(EdgeDir.z) * ToPoint.y);
        Perp.y = (float)((double)(EdgeDir.z) * ToPoint.x - (double)(ToPoint.z) * EdgeDir.x);
        Perp.z = (float)((double)(ToPoint.y) * EdgeDir.x - (double)(EdgeDir.y) * ToPoint.x);

        const double Distance = Perp.real_length() * InvEdgeLength; // FUN_06347e60, kept unrounded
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
        IVP_ContactFrameSlotAsPoint(&Owner->ContactNormalWS)->normize(); // FUN_06347ef0

        Owner->SolverContactPointWS.x = Point->x;
        Owner->SolverContactPointWS.y = Point->y;
        Owner->SolverContactPointWS.z = Point->z;
        Owner->TangentAxis0.x = Perp.x;
        Owner->TangentAxis0.y = Perp.y;
        Owner->TangentAxis0.z = Perp.z;

        if (static_cast<uint8_t>(Candidate->RecheckFeatureFlags) == 1)
        {
            Candidate->RecheckFeatureFlags &= 0xFFFFFF00u;
            // FUN_0628be40 (this = &EdgeDir, arg = &ToPoint): (t.z*e.z + t.y*e.y) + t.x*e.x.
            const double Dot = ((double)(ToPoint.z) * EdgeDir.z + (double)(ToPoint.y) * EdgeDir.y) +
                               (double)(ToPoint.x) * EdgeDir.x;
            const double Along = Dot * ((double)(InvEdgeLength) * InvEdgeLength);
            if (!(Along >= 0.0) || Along > 1.0)
                IVP_FlagOwnerContactOutsideFeature(Owner);
        }
    }

    // FUN_06359d10, the edge vs edge leaf (first switch's case 1), is
    // IVP_Contact_Point::CalcFrictionEdgeEdge in ivp_contact_point.cpp.

} // namespace -- IVP_Contact_Point::UpdateContactFrame has external linkage
  // (ivp_friction_solver.cpp calls it too).

// ---------------------------------------------------------------------------
// FUN_0635a1e0 (thiscall on the pair record, no arguments): builds the
// record's contact frame.
//   * The owner comes from the environment's short-term arena (see
//     IVP_AllocatePairRecordOwner); the caller's FUN_06344070 reset reclaims it.
//   * Shape tags are the sign-extended low bytes of record+0x16 / +0x2a; side
//     2's cache is built before side 1's.
//   * First switch on tag1: 0 vertex, 1 edge-edge (FUN_06359d10, then the
//     tail), 3 ball (A = cache origin, record+0x60 low byte = 1), else CORE
//     trap (:0635a413) and the tail. Second switch on tag2 (unsigned) picks
//     the point-point / point-edge / point-triangle leaf.
//   * Tail: contact point pushed out by object1's radius (+0x94); the gap
//     loses both radii and is clamped at 0 (less or unordered); both cache
//     refcounts dropped; TangentAxis1 = n x t0; per side (kinematic cores
//     zeroed) the object-space lever arm, its cross with the normal, the point
//     speed and the effective-mass term; then the friction displacement
//     (rec+0x38 / +0x3c) is advanced by the tangential relative speed times
//     the time since the record's stamp, and the stamp is renewed.
// ---------------------------------------------------------------------------
void IVP_Contact_Point::UpdateContactFrame()
{
    IVP_Impact_Solver_Long_Term* const NewOwner = IVP_AllocatePairRecordOwner(this);

    const int32_t ShapeTag1 = static_cast<int8_t>(static_cast<uint8_t>(Synapse1.status & 0xFFu));
    const int32_t ShapeTag2 = static_cast<int8_t>(static_cast<uint8_t>(Synapse2.status & 0xFFu));
    Vector Situation = { 0.0f, 0.0f, 0.0f };

    IVP_Compact_Edge* const Edge2 = Synapse2.edge;
    IVP_Cache_Ledge_Point Cache2;
    Cache2.compact_ledge = Edge2->GetCompactLedge();
    Cache2.cache_object = Synapse2.l_obj->ResolveNarrowPhaseCacheSlot(); // FUN_06353510
    Cache2.object = Synapse2.l_obj;
    Cache2.compact_poly_points = Cache2.compact_ledge->GetPointArray();
    // The library's friction synapse (record+0x1c); none of the leaves reads it.
    Cache2.friction_synapse = &Synapse2;

    IVP_Compact_Edge* const Edge1 = Synapse1.edge;
    IVP_Cache_Ledge_Point Cache1;
    Cache1.compact_ledge = Edge1->GetCompactLedge();
    Cache1.cache_object = Synapse1.l_obj->ResolveNarrowPhaseCacheSlot();
    Cache1.object = Synapse1.l_obj;
    Cache1.compact_poly_points = Cache1.compact_ledge->GetPointArray();
    Cache1.friction_synapse = &Synapse1; // record+0x8

    IVP_U_Point PointA; // local_38
    IVP_U_Point PointB; // local_68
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

    // FUN_0628be60(dst = base = &SolverContactPointWS, dir = &ContactNormalWS, r1).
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

    IVP_ContactFrameSlotAsPoint(&NewOwner->TangentAxis0)->normize(); // FUN_06347ef0

    // TangentAxis1 = n x t0.
    const Vector& Normal = NewOwner->ContactNormalWS;
    const Vector& Tangent0 = NewOwner->TangentAxis0;
    NewOwner->TangentAxis1.x = (float)((double)(Normal.y) * Tangent0.z - (double)(Tangent0.y) * Normal.z);
    NewOwner->TangentAxis1.y = (float)((double)(Normal.z) * Tangent0.x - (double)(Normal.x) * Tangent0.z);
    NewOwner->TangentAxis1.z = (float)((double)(Tangent0.y) * Normal.x - (double)(Normal.y) * Tangent0.x);

    Vector RelativeSpeed; // local_58

    // ---- side 1, object1's core ----
    IVP_Core* const Core0 = Synapse1.l_obj->core;
    if ((*reinterpret_cast<const uint8_t*>(Core0) & 0x0Cu) != 0)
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

        // The normal in object space; x stays on the stack.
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
                                   &RelativeSpeed); // FUN_063461a0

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
    if ((*reinterpret_cast<const uint8_t*>(Core1) & 0x0Cu) != 0)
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

        Vector PointSpeed1; // local_38
        Core1->calc_point_speed_ws(&NewOwner->CoordOS[1], &Core1->Speed, &Core1->RotSpeed,
                                   &PointSpeed1); // FUN_063461a0
        // FUN_0628bea0: RelativeSpeed -= PointSpeed1.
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

    NewOwner->EffectiveMassDenomRecip = (float)(1.0 / (double)(NewOwner->EffectiveMassDenom)); // DAT_063a53d0 = 1.0f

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
// FUN_06355c10 and FUN_063562d0 (declared in ivp_listmanager_topology.h) live
// here next to the IVP_Contact_Point::PopulateOwner / material helpers.
// ---------------------------------------------------------------------------

// FUN_06355c10, thiscall on Entry (AttachedCtx is its first member), RET 4;
// the caller (FUN_06359152, :0635914c) passes its [EDI+0x20] friction system.
// The live count starts at n_elems and each element is re-read per iteration;
// Record->Owner is read AFTER FUN_0635a1e0 (which replaces it). A record whose
// owner's packed +0x54 dword is 0x100 under mask 0x300 is removed
// (FUN_06355490, RemoveDistFromSystem) and not counted.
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
        if ((PackedState & 0x300) == 0x100)
        {
            --LiveCount;
            Manager->RemoveDistFromSystem(Record);
        }
    }

    return LiveCount;
}

// ---------------------------------------------------------------------------
// LAB_063568a0 (static friction handle vtable 063a5500 slot 0) is
// IVP_Friction_Sys_Static::core_is_going_to_be_deleted_event
// (ivp_friction_solver.cpp).

// FUN_063562d0. MassFactor (+0x30) = reciprocal two-body reduced mass of the
// two cores at the owner's CoordOS[0/1] lever arms (FUN_063463f0,
// calc_conservative_effective_mass); a kinematic core (Flags & 0xc or 0x300)
// contributes nothing and the other side's effective mass is used alone
// (rounded once). SolverMode (low byte of +0x34) = 1 when either material has
// SecondFrictionXEnabled (+0x08). In the two-sided case both masses are
// rounded to float before the combination.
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
