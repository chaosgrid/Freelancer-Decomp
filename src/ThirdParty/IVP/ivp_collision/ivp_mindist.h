// Declarations of the mindist and friction classes: IVP_Ledge_Mindist and IVP_Complex_Mindist
// (closest-feature records of an object pair), IVP_Contact_Point, the impact solvers and the
// IVP_ListManager friction system with its core-pair entries.
//
// IVP_ListManager is Ipion's IVP_Friction_System and IVP_Ledge_Mindist its IVP_Mindist. The
// members are defined in ivp_collision/ivp_mindist.cpp, ivp_mindist_manager.cpp,
// ivp_complex_mindist.cpp, ivp_contact_frame.cpp, ivp_listmanager_topology.cpp,
// ivp_contact_point.cpp, ivp_friction_solver.cpp and ivp_impact_solver.cpp.
//
// Retail: Common.dll (Ipion physics), IVP_Mindist, IVP_Contact_Point, IVP_Friction_System.

#pragma once

#include "../ivp_physics/ivp_core.h"
#include "../ivp_physics/ivp_real_object.h"
#include "../ivp_physics/ivp_controller.h" // IVP_ListManager is an IVP_Controller_Dependent; IVP_Event_Sim
#include "ivp_compact_ledge.h"
#include "ivp_collision.h" // IVP_Collision / IVP_Collision_Delegator (mindist bases)
#include "../ivp_physics/ivp_listener.h" // IVP_Listener_Hull (IVP_Synapse_Real's base)
#include <cstdint>
#include <cstring>

class IVP_Environment;
struct IVP_Friction_Info_For_Core; // declared in full next to IVP_ListManager below
struct IVP_Contact_Point;
struct IVP_Cache_Ledge_Point; // ivp_mindist_minimize.h

// Synapse status (IVP_Synapse_Real::status): which feature of the object the
// synapse currently tracks. Polygon synapses start at IVP_SYNAPSE_POINT and
// ball synapses at IVP_SYNAPSE_BALL (IVP_Ledge_Mindist::init_mindist); the
// closest-feature search moves polygon synapses between IVP_SYNAPSE_POINT,
// IVP_SYNAPSE_EDGE and IVP_SYNAPSE_POLY as it narrows the closest features.
enum EIVP_Synapse_Type : int16_t
{
    IVP_SYNAPSE_POINT = 0,
    IVP_SYNAPSE_EDGE  = 1,
    IVP_SYNAPSE_POLY  = 2,
    IVP_SYNAPSE_BALL  = 3
};

class IVP_Ledge_Mindist;

// ============================================================================
// IVP_Synapse_Real (library name). One side of a mindist: IVP_Mindist_Base
// holds two by value. It is an IVP_Listener_Hull: the mindist files the
// synapse as the payload of its object's hull-manager pool, and the hull
// manager reports through the listener virtuals below, which forward to the
// mindist (hull_manager_is_going_to_be_deleted_event deletes it).
// ============================================================================
class IVP_Synapse_Real : public IVP_Listener_Hull
{
public:
    IVP_Synapse_Real* next;         // next synapse on l_obj's synapse_list_head / invalid_synapse_list_head
    IVP_Synapse_Real* prev;
    IVP_Real_Object*  l_obj;
    IVP_Compact_Edge* edge;         // tagged, masked `& 0xfffffff0` before use
    int16_t           mindist_offset; // (char*)mindist - (char*)this
    int16_t           status;       // EIVP_Synapse_Type

    // The fields are filled by init_synapse_real / set_edge.
    IVP_Synapse_Real() {}
    virtual ~IVP_Synapse_Real() {}

    IVP_Ledge_Mindist* get_mindist() const
    {
        return reinterpret_cast<IVP_Ledge_Mindist*>(
            reinterpret_cast<char*>(const_cast<IVP_Synapse_Real*>(this)) + mindist_offset);
    }

    void init_synapse_real(IVP_Ledge_Mindist* Mindist, IVP_Real_Object* Object)
    {
        mindist_offset = static_cast<int16_t>(reinterpret_cast<char*>(Mindist) - reinterpret_cast<char*>(this));
        l_obj = Object;
    }

    void set_edge(IVP_Compact_Edge* Edge, int16_t Status)
    {
        edge = Edge;
        status = Status;
    }

    // The ledge the (masked) edge's triangle belongs to --
    // tri = edge & ~0xf; tri - ((*(uint32*)tri & 0xfff) + 1) * 16.
    // Defined in ivp_mindist.cpp.
    const IVP_Compact_Ledge* get_ledge() const;

    // ---- IVP_Listener_Hull, defined in ivp_mindist.cpp ----
    int32_t get_type() override { return 0; }
    // get_mindist()->hull_limit_exceeded_event(HullIntrusionValue).
    void hull_limit_exceeded_event(IVP_Hull_Manager* HullManager, float HullIntrusionValue) override;
    // Deletes the mindist when its address is non-null.
    void hull_manager_is_going_to_be_deleted_event(IVP_Hull_Manager* HullManager) override;
    // get_mindist()->hull_manager_is_reset(DeltaTime, CenterDeltaTime).
    void hull_manager_is_reset(float DeltaTime, float CenterDeltaTime) override;
};

// A Vector padded to a 16-byte per-element slot (IVP_Core uses the same
// stride), still converting to `Vector*` for call sites that take &CoordOS[N].
struct IVP_Mindist_PadVec : public Vector
{
    float _Pad; // unused 4th float lane
};

// ============================================================================
// IVP_Impact_Solver_Long_Term (Ipion name; IVP_Contact_Point::Owner): the
// long-term contact data of one contact point, allocated as 0xD8 bytes by
// IVP_Contact_Point::UpdateContactFrame. The friction solver (ivp_friction_solver.cpp) uses the same object as its
// per-contact record and overlays some slots with other types, hence the
// unions at +0x58 and +0x60.
// ============================================================================
class alignas(16) IVP_Impact_Solver_Long_Term
{
public:
    Vector             ContactNormalWS;    // +0x00: Normalized contact normal (World Space)
    float              CollDist;           // +0x0C: Minimum distance between objects
    // +0x10: the library's `speed` (relative speed of the contact). The impact
    // solver writes it through IVP_Impact_Solver::FrictionVectorWS;
    // do_impact saves and restores it around the impact.
    Vector             Speed;              // +0x10
    float              ContactRadius;      // +0x1C: Margin / radius
    // +0x20: the shared world-space contact point both CoordOS are derived
    // from. The point-vs-point contact frame stores it; UpdateContactFrame
    // moves it along the normal.
    Vector             SolverContactPointWS; // +0x20..0x2B
    uint8_t            _pad2c[0x04];       // +0x2C..0x2F: unconfirmed
    IVP_Real_Object*   Objects[2];         // +0x30: copied from the contact point's Synapse1.l_obj/Synapse2.l_obj (PopulateOwner)
    // +0x38..0x47: filled by IVP_Contact_Point::PopulateOwner and
    // ResolveSideMaterials (ivp_contact_frame.cpp).
    // +0x38: tagged IVP_Compact_Edge* copy of the contact point's Synapse1.edge;
    // mask `&0xfffffff0` before use, as for IVP_Synapse_Real::edge.
    IVP_Compact_Edge*  Feature0;
    IVP_Compact_Edge*  Feature1;           // +0x3c: mirror of Feature0, Synapse2.edge.
    // +0x40, +0x44: per side, ResolveSideMaterials' output (the object's
    // material, or the manager's get_material_by_index for a tagged feature).
    IVP_Material*      Materials[2];
    // +0x48 / +0x4C: per-core kinetic energy deltas across the impact system
    // (after - before), written by IVP_Mindist_Do_Impact. Nothing reads them.
    float              EnergyDelta0;       // +0x48
    float              EnergyDelta1;       // +0x4C
    // +0x50: the contact's index in the friction matrix
    // (IVP_Friction_Solver::SetupCoordsMindists), or 0xffff.
    int16_t            IndexInFs;          // +0x50
    // +0x52: impact iteration count, incremented by
    // IVP_Impact_System::test_loop_all_pairs and passed as DoImpactSystem's ImpactCounter.
    int16_t            Status;
    union
    {
        struct
        {
            // +0x54: 0/1 "already processed this pass" gate (test_loop_all_pairs,
            // set by IVP_Contact_Point::CalcImpactPriority).
            uint8_t    StateProcessed;
            // +0x55: bits 0..1 = (dword +0x54 >> 8) & 3. Apart from whole-dword
            // initialisation, every writer stores 1 (degenerate contact frame);
            // every reader tests (bits & 3) == 1 and then removes the contact
            // from its friction system. Bit 1 is never set.
            uint8_t    FrictionIsBroken;
            uint8_t    _pad56[0x02];       // +0x56..0x57: unconfirmed
        };
        // +0x54 as one dword: the constructor body (ivp_core.cpp) clears
        // PACKED_STATE_RESET_MASK, the contact-frame leaves read-modify-write it
        // (FrictionIsBroken = 1) and
        // IVP_ListManager_CorePairEntry::RefreshAttachedCtxAndCountLive tests
        // FrictionIsBroken == 1.
        uint32_t       PackedState;
    };

    // PackedState bits.
    enum : uint32_t
    {
        PACKED_STATE_RESET_MASK = 0x3ffu,   // StateProcessed and FrictionIsBroken
        FRICTION_IS_BROKEN_MASK = 0x300u,
        FRICTION_IS_BROKEN_TRUE = 0x100u,
    };
    union
    {
        struct
        {
            // +0x58: DoImpact's TimeStep argument (test_loop_all_pairs); written
            // by CalcImpactPriority from GetRescueSpeedImpact.
            float      LastImpactTimeStep;
            // +0x5C: candidate-selection key (test_loop_all_pairs);
            // CalcImpactPriority resets it to 1e20f.
            float      WinnerPriority;
        };
        IVP_Friction_Info_For_Core* FrictionInfos[2]; // +0x58/+0x5C: friction use (IVP_Friction_Solver::SetupCoordsMindists)
    };
    union
    {
        // +0x60: the pair's combined elasticity, from
        // material_manager->get_elasticity (PopulateOwner); fed to
        // IVP_Impact_Solver_Long_Term_Get_Cos_Sin_For_Impact.
        float          ContactElasticity;
        int32_t        HasNegativePullSince; // +0x60: friction use, copy of IVP_Contact_Point::HasNegativePullSince
    };
    float              GapDistance;        // +0x64: friction use, copy of IVP_Contact_Point::GapDistance
    // +0x68/+0x6C: the contact's scalar effective-mass pair, built by
    // UpdateContactFrame: Denom = sum over dynamic sides of
    // InvRotInertia . CoordOSCrossNormal^2 + InvMass; Recip = 1.0f / Denom.
    float              EffectiveMassDenomRecip; // +0x68
    float              EffectiveMassDenom;      // +0x6C
    // +0x70/+0x74: each side's Objects[side]->core, or null when that core is
    // kinematic (Flags & 0xc), set by UpdateContactFrame.
    IVP_Core*          ContactCores[2];    // +0x70, +0x74
    // +0x78 / +0x88: the friction basis, orthonormal with ContactNormalWS.
    // TangentAxis0 = normalize(cross(N, R)) with R = (1,0,0) when N.x*N.x < 0.9f,
    // else (0,0,1) (point-vs-point contact frame); TangentAxis1 =
    // cross(N, TangentAxis0) (UpdateContactFrame). +0x84 / +0x94 are slot padding.
    Vector             TangentAxis0;       // +0x78..0x83
    uint8_t            _pad84[0x04];       // +0x84..0x87
    Vector             TangentAxis1;       // +0x88..0x93
    uint8_t            _pad94[0x04];       // +0x94..0x97
    IVP_Mindist_PadVec CoordOS[2];         // +0x98 / +0xA8: contact point in each object's space (16-byte stride)
    // +0xB8 / +0xC8: per side, cross(CoordOS[side], vimult(core, ContactNormalWS))
    // in that side's object space (UpdateContactFrame); zeroed for a kinematic side.
    // Ends exactly at the 0xD8 allocation size.
    IVP_Mindist_PadVec CoordOSCrossNormal[2]; // +0xB8 / +0xC8

    // Ipion's IVP_Impact_Solver_Long_Term::do_impact_long_term.
    void DoImpactLongTerm(IVP_Core* PushedCores[2], float RescueSpeedVal, IVP_Contact_Point* Cp);
};
static_assert(sizeof(IVP_Impact_Solver_Long_Term) >= 0xD8, "IVP_Impact_Solver_Long_Term covers retail's 0xd8-byte allocation");
static_assert(offsetof(IVP_Impact_Solver_Long_Term, SolverContactPointWS) == 0x20, "IVP_Impact_Solver_Long_Term+0x20");
static_assert(offsetof(IVP_Impact_Solver_Long_Term, Feature0) == 0x38, "IVP_Impact_Solver_Long_Term+0x38");
static_assert(offsetof(IVP_Impact_Solver_Long_Term, Feature1) == 0x3C, "IVP_Impact_Solver_Long_Term+0x3C");
static_assert(offsetof(IVP_Impact_Solver_Long_Term, Materials) == 0x40, "IVP_Impact_Solver_Long_Term+0x40");
static_assert(offsetof(IVP_Impact_Solver_Long_Term, LastImpactTimeStep) == 0x58, "IVP_Impact_Solver_Long_Term+0x58");
static_assert(offsetof(IVP_Impact_Solver_Long_Term, TangentAxis0) == 0x78, "IVP_Impact_Solver_Long_Term+0x78");
static_assert(offsetof(IVP_Impact_Solver_Long_Term, TangentAxis1) == 0x88, "IVP_Impact_Solver_Long_Term+0x88");
static_assert(offsetof(IVP_Impact_Solver_Long_Term, CoordOS) == 0x98, "IVP_Impact_Solver_Long_Term+0x98");
static_assert(offsetof(IVP_Impact_Solver_Long_Term, EffectiveMassDenomRecip) == 0x68, "IVP_Impact_Solver_Long_Term+0x68");
static_assert(offsetof(IVP_Impact_Solver_Long_Term, EffectiveMassDenom) == 0x6C, "IVP_Impact_Solver_Long_Term+0x6C");
static_assert(offsetof(IVP_Impact_Solver_Long_Term, ContactCores) == 0x70, "IVP_Impact_Solver_Long_Term+0x70");
static_assert(offsetof(IVP_Impact_Solver_Long_Term, CoordOSCrossNormal) == 0xB8, "IVP_Impact_Solver_Long_Term+0xB8");
// Upper bound: retail allocates exactly 0xD8 bytes (rounded up here to the
// class's 16-byte alignment).
static_assert(sizeof(IVP_Impact_Solver_Long_Term) <= 0xE0, "IVP_Impact_Solver_Long_Term must fit retail's 0xD8-byte allocation (rounded up to this class's own 16-byte alignment)");

// ============================================================================
// IVP_Impact_Solver: the stack object of do_impact_long_term that solves one
// impact. The working velocities sit in 16-byte slots (_padNN) so that
// RotSpeed{i} and Speed{i} can be addressed by index.
// ============================================================================
class alignas(16) IVP_Impact_Solver
{
public:
    // A speed: float((min_vertical_speed_at_collision + RescueSpeedAddon)
    // * 1.2f), written by DoImpactSystem; read by PushContactPoint and
    // FinalizeImpact.
    float             RescueSpeed;
    // Per-core effective masses along the normal (PopulateEffectiveMasses:
    // core 1 first, a kinematic core takes the other's value * 100000.0f).
    // CalcImpulseNeeded2 combines them as the doubled reduced mass.
    float             EffectiveMass0;         // per-core effective mass, Cores[0]/ContactCoordsOS[0]
    float             EffectiveMass1;         // per-core effective mass, Cores[1]/ContactCoordsOS[1]
    // DoImpactSystem's raw second argument, cleared after ten impacts;
    // FinalizeImpact commits both cores immediately when it is zero.
    int32_t           bAllowDeferredCommit;
    // Nothing reads these; DoImpactSystem only zeroes [2].
    int32_t           Unread_0x10[3];
    const IVP_U_Matrix* MWorldFCore[2];       // Core orientation matrices
    Vector            RotSpeed0;              // Core 0 angular velocity
    uint8_t           _pad30[0x04];           // 16-byte slot padding
    Vector            RotSpeed1;              // Core 1 angular velocity
    uint8_t           _pad40[0x04];
    Vector            Speed0;                 // Core 0 linear velocity
    uint8_t           _pad50[0x04];
    Vector            Speed1;                 // Core 1 linear velocity
    uint8_t           _pad60[0x04];
    // The deltas StepImpulse2 last applied, read back by UndoLastStepImpulse.
    Vector            RotSpeedDelta0;         // Cores[0] angular delta
    uint8_t           _pad70[0x04];           // 16-byte slot padding
    Vector            RotSpeedDelta1;         // Cores[1] angular delta
    uint8_t           _pad80[0x04];
    Vector            SpeedDelta0;            // Cores[0] linear delta
    uint8_t           _pad90[0x04];
    Vector            SpeedDelta1;            // Cores[1] linear delta
    uint8_t           _padA0[0x04];
    Vector            RelativePointSpeed;     // contact point speed of core 1 - core 0 (UpdateRelativeSpeed)
    uint8_t           _padB0[0x04];
    Vector            PushDirection;          // Normalized impulse push direction
    uint8_t           _padC0[0x04];
    Vector            FrictionImpulse;        // Accumulated friction impulse
    uint8_t           _padD0[0x04];           // 16-byte slot padding
    // The next three are set by CalcSecondFriction and read by
    // UpdateFrictionPushDirection and ClampPushDirectionToFrictionCone.
    // Nonzero -> UpdateFrictionPushDirection calls ClampPushDirectionToFrictionCone
    // instead of its plain Gram-Schmidt blend.
    int32_t           UseFrictionConeBlend;
    float             ConeBlendScale;         // ClampPushDirectionToFrictionCone's elliptical-cone secondary-axis scale
    Vector            FrictionReferenceAxis;  // dotted against the tangent in ClampPushDirectionToFrictionCone
    uint8_t           _padE8[0x04];           // 16-byte slot padding
    IVP_Core*         Cores[2];               // Participating cores
    Vector*           ContactCoordsOS[2];     // Local contact coordinates
    float             Restitution;            // Coefficient of restitution (0.0 to 1.0)
    // Friction-cone blend coefficients from
    // IVP_Impact_Solver_Long_Term_Get_Cos_Sin_For_Impact
    // (PushDirection = Tangent*TangentCoeff - Normal*NormalCoeff).
    float             NormalCoeff;
    float             TangentCoeff;
    Vector*           NormalVectorWS;         // Pointer to World Space normal
    Vector*           FrictionVectorWS;       // Pointer to World Space friction axis

    void PushContactPoint(const Vector* PushVector, int32_t bNormalDirection);

    // The impact system's entry point, called once per impact from
    // do_impact_long_term, which passes bAllowDeferred = 1.
    void DoImpactSystem(IVP_Core* CoresOut[2], int32_t bAllowDeferred, int32_t ImpactCounter, float RescueSpeedAddon);

    // RelativePointSpeed = relative point velocity from the working
    // velocities.
    void UpdateRelativeSpeed();

    // EffectiveMass0/1 along the given normal.
    void PopulateEffectiveMasses(const Vector* NormalWS);

    // The reduced-mass impulse needed to stop the normal
    // speed. Returns double: the original leaves it unrounded on the x87 stack.
    double CalcImpulseNeeded2();

    // Applies ImpulseMagnitude along PushDirection to each
    // dynamic core (full lever arm and rotation), recording the deltas.
    void StepImpulse2(float ImpulseMagnitude);

    // Undoes the last StepImpulse2.
    void UndoLastStepImpulse();

    // Recomputes the friction-tangent PushDirection.
    void UpdateFrictionPushDirection();

    // Clamps PushDirection to the elliptical friction cone.
    // Dot = NormalVectorWS . normalize(RelativePointSpeed).
    void ClampPushDirectionToFrictionCone(float Dot);

    // Zeroes both cores' RotSpeedChange and SpeedChange.
    void ClearPendingCoreChanges();

    // Writes the working velocities into the core and applies
    // the anomaly manager's freeze check (MovementState bits 8..15).
    void CommitCoreVelocityImmediate(int32_t CoreIndex);

    // Sets SpeedChange/RotSpeedChange to working - current
    // (overwrites, does not accumulate), leaving Speed/RotSpeed alone.
    void CommitCoreVelocityDeferred(int32_t CoreIndex);

    // Commits both cores immediately, or defers the winning
    // (larger effective-mass) core's update to the main simulation step.
    void FinalizeImpact(IVP_Core* CoresOut[2]);

    // The second friction axis of an anisotropic material: sets
    // FrictionReferenceAxis, ConeBlendScale and UseFrictionConeBlend.
    void CalcSecondFriction(IVP_Contact_Point* Cp);
};

// ---------------------------------------------------------------------------
// Mindists
// ---------------------------------------------------------------------------
// IVP_Ledge_Mindist (the library's IVP_Mindist) tracks one candidate
// ledge/feature pair through its two synapses. IVP_Complex_Mindist
// (IVP_Mindist_Recursive) is also an IVP_Collision_Delegator and spawns child
// mindists for non-convex objects built from several ledges; every spawn is
// capped by PhySys::MAX_SPAWNED_MINDIST_COUNT through the delegator chain
// (IVP_Collision::delegator) so one cap covers the whole recursive tree. The
// library's create_exact_mindists is IVP_Create_Exact_Mindists in
// ivp_collision/ivp_mindist_create.h.
//
// IVP_Ledge_Mindist::try_to_generate_managed_friction reads the mindist only
// until it calls IVP_FindOrCreatePairRecord; from there on it works on the
// returned contact point (IVP_Contact_Point below), not on the mindist.

// ---------------------------------------------------------------------------
// IVP_Contact_Point (Ipion name): the per-(Object1, Object2) contact record.
// ---------------------------------------------------------------------------
// A 0x74-byte record, found or created by IVP_FindOrCreatePairRecord (the
// lookup IVP_FindExistingPairRecord walks Synapse1.l_obj's mindist_list). Two embedded list nodes,
// one per side, let it be found from either object's list; each node's
// self-relative contact_point_offset recovers the record base. Fields whose purpose is not
// established keep `_fieldNN` names.
class IVP_ListManager;

#pragma pack(push, 4)

// IVP_Synapse_Friction (Ipion name): one side's node of an IVP_Contact_Point on
// that side's object's mindist_list. The record embeds the two nodes
// (Synapse1 at +0x08, Synapse2 at +0x1c); the list links point at the nodes,
// and contact_point_offset maps a node back to its record.
struct IVP_Synapse_Friction
{
    IVP_Synapse_Friction* next;   // +0x00
    IVP_Synapse_Friction* prev;   // +0x04
    IVP_Real_Object* l_obj;       // +0x08
    int16_t contact_point_offset; // +0x0c: (char*)record - (char*)this, read as a signed word
    uint16_t status;              // +0x0e
    IVP_Compact_Edge* edge;       // +0x10

    IVP_Contact_Point* get_contact_point() const
    {
        return reinterpret_cast<IVP_Contact_Point*>(
            reinterpret_cast<char*>(const_cast<IVP_Synapse_Friction*>(this)) + contact_point_offset);
    }
};
static_assert(offsetof(IVP_Synapse_Friction, contact_point_offset) == 0x0c, "IVP_Synapse_Friction+0x0c");
static_assert(sizeof(IVP_Synapse_Friction) == 0x14, "IVP_Synapse_Friction stride");

struct IVP_Contact_Point
{
    // +0x00/+0x04: links on IVP_ListManager::CtxListHead (InsertCtx / RemoveCtx);
    // a separate list from Synapse1's links.
    IVP_Contact_Point* ListManagerListNext; // +0x00
    IVP_Contact_Point* ListManagerListPrev; // +0x04

    // Node #1, on Synapse1.l_obj's mindist_list. The links are NODE pointers (record+0x08
    // or record+0x1C), mapped back to a record via the node's contact_point_offset; see
    // IVP_FindExistingPairRecord / the ctor in ivp_listmanager_topology.cpp.
    //   l_obj (+0x10): one of the mindist's two objects, picked by StateFlags bit 0x100;
    //   contact_point_offset (+0x14): always -0x8;
    //   status (+0x16): low byte = side 1's synapse status (shape type) at construction,
    //     read as a signed byte; the high byte is kept;
    //   edge (+0x18): tagged IVP_Compact_Edge* copy (side 1's synapse edge).
    IVP_Synapse_Friction Synapse1; // +0x08

    // Node #2: mirror of node #1 for the other object; contact_point_offset is always -0x1c.
    IVP_Synapse_Friction Synapse2; // +0x1C

    // +0x30: 1 / reduced effective mass of the two cores (ComputeMassFactor, via
    // IVP_Core::calc_conservative_effective_mass).
    float MassFactor; // +0x30
    // +0x34: a byte. The ctor clears it, ComputeMassFactor sets it to 1; 1
    // selects the single-body reaction kernel, anything else the 2x2 one
    // (ivp_contact_point.cpp).
    uint8_t SolverMode;          // +0x34
    uint8_t _pad35[0x03];        // +0x35..0x37: never read or written as such
    // +0x38/+0x3C: Ipion span_friction_s[2]. Zeroed at construction;
    // UpdateContactFrame integrates the tangential slip into them each pass
    // (-= dot(relative point velocity, TangentAxisN) * dt), and the friction
    // kernels clamp them into the friction cone.
    float SpanFrictionS[2];      // +0x38 / +0x3C
    IVP_Impact_Solver_Long_Term* Owner;           // +0x40: CalcImpactPriority writes its +0x54/+0x58/+0x5c through it
    // +0x44: the contact's friction coefficient, from
    // material_manager->get_friction_factor (PopulateOwner). The ctor leaves it
    // unset, as in the original. Cone radius = MassFactor * NowFrictionPressure
    // * this * dt^2.
    float FrictionCoefficient;   // +0x44
    // +0x48: zeroed at construction; the friction-cone clamp accumulates
    // (len - cone) * pressure * coefficient into it.
    float FrictionCorrection;    // +0x48
    // +0x4C: 1 / |unnormalised face normal| of side 2, set at construction only
    // when side 2 is a face (IVP_SYNAPSE_POLY); otherwise left uninitialized, as
    // in the original. Scales the point-face hesse normal (point-vs-triangle
    // contact frame).
    float InvFaceNormalLength;   // +0x4C
    // +0x50: zeroed at construction; the 2x2 reaction kernel's running
    // tangential work.
    float TangentWork;           // +0x50
    // +0x54: zeroed at construction; the solved friction impulse times
    // i_delta_time (Ipion now_friction_pressure).
    float NowFrictionPressure;   // +0x54
    // +0x58: the surface gap, max(0, centre distance - both objects' radii),
    // rewritten every contact-frame pass (UpdateContactFrame).
    // Seeded from friction_dist at construction.
    float GapDistance;           // +0x58
    int16_t _const5c;             // +0x5C: set to 20 at construction; nothing else writes it
    uint8_t _pad5e[0x02];         // +0x5E..0x5F: unconfirmed
    // +0x60: low byte 1 = test the contact against its feature on the next
    // contact-frame pass (and flag the owner's friction broken when it lies
    // outside); the pass clears the byte. Set to 1 by the ctor, the friction-cone
    // clamp and UpdateContactFrame's IVP_SYNAPSE_BALL case. The upper bytes are never used.
    uint32_t RecheckFeatureFlags;  // +0x60
    // +0x64: zeroed at construction. The friction solver's push counter:
    // IVP_Friction_Solver::DoResultingPushes sets it to -1 / decrements it
    // while the solved impulse is positive, zeroes it on zero, and counts it up
    // (wrapping past 9 to 0) while negative; ReorderMindistsForComplex sorts by
    // it, GetNumSupposedActiveFrDists counts the leading negative entries.
    int32_t HasNegativePullSince;  // +0x64
    // +0x68/+0x6C: when this record last ran a contact-frame pass, a copy of
    // the environment's split current_time. Seeded from ObjectA's environment
    // at construction; UpdateContactFrame takes dt from it and restamps it.
    float LastRecalcTimeBase;     // +0x68
    float LastRecalcTimeOffset;   // +0x6C
    // +0x70: the IVP_ListManager this record is threaded onto (InsertCtx);
    // zeroed at construction.
    IVP_ListManager* ListManagerOwner; // +0x70

    // ---- friction-impulse methods (ivp_contact_point.cpp) ------------------

    // Project ImpulseChange onto Owner's two tangent axes and
    // add the results into SpanFrictionS.
    void AccumulateFrameTangent(const Vector& ImpulseChange);

    // Normal-impulse solve for one PSI. EventSim is read only
    // through its i_delta_time.
    void SolveNormalImpulse(const IVP_Event_Sim* EventSim, float Depth, float Gain);

    // World-space friction direction from SpanFrictionS,
    // normalized; returns its length, or ClampTangentDirection's value when
    // SolverMode == 1.
    float RecomputeTangentDirection(Vector* OutDir);

    float ClampTangentDirection(Vector* InOutDir);

    // Called by IVP_FindOrCreatePairRecord on a fresh 0x74-byte block.
    explicit IVP_Contact_Point(IVP_Ledge_Mindist* Mindist);

    // Subtract a split time delta from the +0x68 / +0x6c
    // timestamp and renormalize the offset into [0, 1]. Caller:
    // IVP_ListManager::reset_time.
    void ShiftTimeStamp(float DeltaBase, float DeltaOffset);

    // IVP_Contact_Point's destructor body: releases both ledges
    // through the surface managers, fires the friction-deleted events and unlinks
    // the record from both objects' mindist_list.
    void UnlinkFromObjects();

    // The contact-frame dispatcher of one dist (ivp_contact_frame.cpp).
    void UpdateContactFrame();

    // MassFactor = reciprocal two-body reduced mass of
    // the two cores (only the other side's effective mass when one core is
    // kinematic); SolverMode = 1 when either material has
    // SecondFrictionXEnabled. Implemented in ivp_contact_frame.cpp.
    void ComputeMassFactor();
    // Per side, the object's material or, for a tagged
    // feature, the material manager's (ivp_contact_frame.cpp).
    void ResolveSideMaterials(IVP_Material** OutArray);

    // read_materials_for_contact_situation -- fills Owner's
    // objects/features/materials/elasticity and this contact point's friction
    // factor (ivp_contact_frame.cpp).
    void PopulateOwner(IVP_Impact_Solver_Long_Term* Owner);

    // Ipion's IVP_Contact_Point::get_rescue_speed_impact. Returned on the x87
    // stack (double here); both callers store it as a float at once.
    double GetRescueSpeedImpact(IVP_Environment* Env);

    // Marks the long-term data processed and recomputes its impact priority
    // (Owner->WinnerPriority).
    void CalcImpactPriority();
    // The edge / edge contact frame: case 1 of UpdateContactFrame's first
    // switch. K and L are the two sides' edges (raw edge pointers, the low
    // nibble is the edge's slot in its triangle), CacheK / CacheL the two sides'
    // IVP_Cache_Ledge_Point. Writes the long-term normal (+0x00), contact point
    // (+0x20) and first tangent axis (+0x78), the contact's gap (+0x58); the
    // parallel-edge branch also zeroes *OutScratch.
    void CalcFrictionEdgeEdge(const IVP_Compact_Edge* K, const IVP_Compact_Edge* L,
                              const IVP_Cache_Ledge_Point* CacheK,
                              const IVP_Cache_Ledge_Point* CacheL,
                              IVP_Impact_Solver_Long_Term* LongTerm, Vector* OutScratch);
};
#pragma pack(pop)
static_assert(sizeof(IVP_Contact_Point) == 0x74, "IVP_Contact_Point is retail's 0x74-byte allocation");
static_assert(offsetof(IVP_Contact_Point, Synapse1) == 0x08, "IVP_Contact_Point+0x08");
static_assert(offsetof(IVP_Contact_Point, MassFactor) == 0x30, "IVP_Contact_Point+0x30");
static_assert(offsetof(IVP_Contact_Point, Synapse2) == 0x1C, "IVP_Contact_Point+0x1C");
static_assert(offsetof(IVP_Contact_Point, Owner) == 0x40, "IVP_Contact_Point+0x40 -- the resolved Owner field");
static_assert(offsetof(IVP_Contact_Point, ListManagerListNext) == 0x00, "IVP_Contact_Point+0x00");
static_assert(offsetof(IVP_Contact_Point, SolverMode) == 0x34, "IVP_Contact_Point+0x34");
static_assert(offsetof(IVP_Contact_Point, SpanFrictionS) == 0x38, "IVP_Contact_Point+0x38");
static_assert(offsetof(IVP_Contact_Point, FrictionCoefficient) == 0x44, "IVP_Contact_Point+0x44");
static_assert(offsetof(IVP_Contact_Point, FrictionCorrection) == 0x48, "IVP_Contact_Point+0x48");
static_assert(offsetof(IVP_Contact_Point, TangentWork) == 0x50, "IVP_Contact_Point+0x50");
static_assert(offsetof(IVP_Contact_Point, NowFrictionPressure) == 0x54, "IVP_Contact_Point+0x54");
static_assert(offsetof(IVP_Contact_Point, InvFaceNormalLength) == 0x4C, "IVP_Contact_Point+0x4C");
static_assert(offsetof(IVP_Contact_Point, GapDistance) == 0x58, "IVP_Contact_Point+0x58");
static_assert(offsetof(IVP_Contact_Point, _const5c) == 0x5C, "IVP_Contact_Point+0x5C");
static_assert(offsetof(IVP_Contact_Point, RecheckFeatureFlags) == 0x60, "IVP_Contact_Point+0x60");
static_assert(offsetof(IVP_Contact_Point, HasNegativePullSince) == 0x64, "IVP_Contact_Point+0x64");
static_assert(offsetof(IVP_Impact_Solver_Long_Term, IndexInFs) == 0x50, "IVP_Impact_Solver_Long_Term+0x50");
static_assert(offsetof(IVP_Impact_Solver_Long_Term, FrictionIsBroken) == 0x55, "IVP_Impact_Solver_Long_Term+0x55");
static_assert(offsetof(IVP_Impact_Solver_Long_Term, PackedState) == 0x54, "IVP_Impact_Solver_Long_Term+0x54");
static_assert(offsetof(IVP_Impact_Solver_Long_Term, FrictionInfos) == 0x58, "IVP_Impact_Solver_Long_Term+0x58");
static_assert(offsetof(IVP_Impact_Solver_Long_Term, HasNegativePullSince) == 0x60, "IVP_Impact_Solver_Long_Term+0x60");
static_assert(offsetof(IVP_Impact_Solver_Long_Term, GapDistance) == 0x64, "IVP_Impact_Solver_Long_Term+0x64");
static_assert(offsetof(IVP_Contact_Point, LastRecalcTimeBase) == 0x68, "IVP_Contact_Point+0x68");
static_assert(offsetof(IVP_Contact_Point, LastRecalcTimeOffset) == 0x6C, "IVP_Contact_Point+0x6C");
static_assert(offsetof(IVP_Contact_Point, ListManagerOwner) == 0x70, "IVP_Contact_Point+0x70");

// ---------------------------------------------------------------------------
// IVP_ListManager (Ipion's IVP_Friction_System): the friction system, created
// by IVP_Ledge_Mindist::try_to_generate_managed_friction.
// ---------------------------------------------------------------------------
// Two different pair records live here:
//   - IVP_Contact_Point (above, keyed by the two IVP_Real_Object*), threaded
//     onto CtxListHead.
//   - IVP_ListManager_CorePairEntry (below, keyed by the two IVP_Core*),
//     found or created by FindOrAttachCorePairEntry for every attached contact
//     point; each holds the contact points attached under its core pair.
//
// The system is an IVP_Controller_Dependent and embeds two
// IVP_Controller_Independent handles, each holding a back pointer to it.
// RegisterCore registers all three on every dynamic core, UnregisterCore
// removes them.

// A core's per-friction-system record, returned by
// IVP_Core::find_object_hash_entry(Key = system), which compares +0x8 against
// the key. Allocated by try_to_generate_managed_friction and
// IVP_ListManager::SplitOffCoreGroup; released by
// IVP_Core::release_object_hash_entry with `delete`.
struct IVP_Friction_Info_For_Core
{
    IVP_U_Vector<IVP_Contact_Point> FrDists; // +0x00
    IVP_ListManager* FrictionSystem;              // +0x08
};
static_assert(sizeof(IVP_Friction_Info_For_Core) == 0xc, "IVP_Friction_Info_For_Core is 0xc bytes");

#pragma pack(push, 4)
struct IVP_ListManager_CorePairEntry
{
    // The contact points attached under this core pair, filled by
    // IVP_ListManager::FindOrAttachCorePairEntry.
    IVP_U_Vector<IVP_Contact_Point> AttachedCtx;

    uint8_t _pad08[0x10]; // the ctor leaves these unset; their purpose is not known

    // The redundant-dist merge countdown: IVP_ListManager::AgeAndRemergeContactSets
    // decrements it once per pass and at zero re-merges this pair's redundant
    // dists and resets it to 5.
    int32_t MergeCacheCountdown = 1;
    // The library's last_impact_time; IVP_Mindist_Do_Impact reads and
    // restamps it.
    IVP_Time LastImpactTime = { -1000.0f, 0.0f };
    // The per-pair energy budget (a float): scaled by
    // Environment->integrated_energy_damp per tick (IVP_ListManager_CorePairEntry::TickBudget),
    // grown by RecalcAllContactPoints.
    float IntegratedAntiEnergy = 0.0f;

    // Written by FindOrAttachCorePairEntry right after
    // construction, not by the ctor.
    IVP_Core* CoreA;
    IVP_Core* CoreB;

    // The initialisers above and nothing else.
    IVP_ListManager_CorePairEntry() {}

    // For each attached record: UpdateContactFrame, then
    // IVP_Contact_Point::PopulateOwner; a record whose Owner's packed state is
    // 0x100 under mask 0x300 is removed (IVP_ListManager::RemoveDistFromSystem)
    // and not counted. Returns the live count. Implemented in ivp_contact_frame.cpp.
    int RefreshAttachedCtxAndCountLive(IVP_ListManager* Manager);

    // Scales IntegratedAntiEnergy by Environment->integrated_energy_damp; while the
    // result is non-negative and neither core has an AxisLock, spends
    // some through IVP_ListManager_CorePairEntry::ComputeAndApplyContactAxisImpulse, adds the amount spent
    // to IVP_Environment::contact_axis_energy_sum and subtracts it from the budget.
    void TickBudget();

    // Reads CoreA/CoreB. Builds the scratch, clamps Budget to EnergySum * 0.1f
    // and, unless EnergySum < 1e-10f, applies Budget/EnergySum.
    // Returns the amount spent.
    float ComputeAndApplyContactAxisImpulse(float Budget);
};
#pragma pack(pop)

// ---------------------------------------------------------------------------
// The friction system's two embedded controller handles (IVP SDK names).
// Both destruct through IVP_Controller's destructor only.
// ---------------------------------------------------------------------------
class IVP_ListManager;

// The static-friction handle, IVP_ListManager::StaticFsHandle.
class IVP_Friction_Sys_Static : public IVP_Controller_Independent
{
public:
    IVP_ListManager* FrictionSystem; // back pointer to the owning system

    explicit IVP_Friction_Sys_Static(IVP_ListManager* FrictionSystemIn)
        : FrictionSystem(FrictionSystemIn)
    {
    }
    virtual ~IVP_Friction_Sys_Static() {}

    virtual void core_is_going_to_be_deleted_event(IVP_Core* Core) override;
    virtual float get_minimum_simulation_frequency() override { return 1.0f; }
    virtual void do_simulation_controller(IVP_Event_Sim* EventSim, IVP_U_Vector<IVP_Core>* CoreList) override;
    virtual IVP_CONTROLLER_PRIORITY get_controller_priority() override { return IVP_CP_STATIC_FRICTION; }

    // The one-dist case of the static pass -- normal impulse on the
    // system's only dist, then drop it when it is out of range.
    void DoSimulationSingleFriction(IVP_Event_Sim* EventSim);
};

// The energy-friction handle, IVP_ListManager::EnergyFsHandle.
class IVP_Friction_Sys_Energy : public IVP_Controller_Independent
{
public:
    IVP_ListManager* FrictionSystem; // back pointer to the owning system

    explicit IVP_Friction_Sys_Energy(IVP_ListManager* FrictionSystemIn)
        : FrictionSystem(FrictionSystemIn)
    {
    }
    virtual ~IVP_Friction_Sys_Energy() {}

    virtual void do_simulation_controller(IVP_Event_Sim* EventSim, IVP_U_Vector<IVP_Core>* CoreList) override;
    virtual IVP_CONTROLLER_PRIORITY get_controller_priority() override { return IVP_CP_ENERGY_FRICTION; }
};

// IVP_ListManager itself (Ipion's IVP_Friction_System).
#pragma pack(push, 4)
class IVP_ListManager : public IVP_Controller_Dependent
{
public:
    // The ctor's argument. The friction solver reads its arena and
    // gravity_length through it.
    IVP_Environment* Environment;
    IVP_Friction_Sys_Static StaticFsHandle;
    IVP_Friction_Sys_Energy EnergyFsHandle;
    uint8_t _pad18[0x08];             // the ctor leaves these unset; their purpose is not known

    IVP_Contact_Point* CtxListHead; // head of the intrusive list through ListManagerListNext/Prev
    IVP_U_Vector<IVP_Core> RegisteredCores;        // every core RegisterCore() has seen
    IVP_U_Vector<IVP_Core> RegisteredDynamicCores; // those that were not kinematic at registration
    IVP_U_Vector<IVP_ListManager_CorePairEntry> CorePairEntries; // per-(CoreA,CoreB) entries
    uint16_t RegisterCoreCallCount;   // incremented by every RegisterCore() call, both branches
    uint16_t CtxListCount;            // live count of the CtxListHead list
    // Not touched by the ctor. The friction pass reads it sign-extended as the
    // count of leading CtxListHead entries left out of the friction matrix;
    // RecheckFrDistsBeforeSolve writes it (always 0). Ipion's
    // complex_not_necessary_number.
    int16_t ComplexNotNecessaryNumber;
    uint8_t _pad42[0x02];             // alignment padding
    // Ipion's union_find_necessary, an 8-bit bit-field in a dword. The ctor
    // clears it, RemoveDistFromSystem and the core teardown set it to 1, and
    // the friction pass tests and clears it before the union-find split. The
    // upper 24 bits are never written, as in the original.
    uint32_t union_find_necessary : 8;
    uint32_t _Unused44 : 24;           // never touched.
    uint8_t _pad48[0x04];             // the ctor leaves these unset; their purpose is not known

    explicit IVP_ListManager(IVP_Environment* EnvironmentIn);

    // Tears down the three vectors in reverse order (the member destruction
    // order of this class). Does not touch the dist list or the core-pair
    // entries.
    virtual ~IVP_ListManager() {}

    // ---- IVP_Controller overrides ------------------------------------------
    virtual float get_minimum_simulation_frequency() override { return 1.0f; }
    virtual IVP_U_Vector<IVP_Core>* get_associated_controlled_cores() override { return &RegisteredDynamicCores; }
    // Rebases every dist's IVP_Time stamp by Delta.
    virtual void reset_time(IVP_Time Delta) override;
    // The friction-impulse pass (ivp_contact_point.cpp).
    virtual void do_simulation_controller(IVP_Event_Sim* EventSim, IVP_U_Vector<IVP_Core>* CoreList) override;
    virtual IVP_CONTROLLER_PRIORITY get_controller_priority() override { return IVP_CP_DYNAMIC_FRICTION; }

    // Re-runs the contact frame of every dist (UpdateContactFrame) and
    // adds the pressure-weighted gap closure of each core pair, when positive,
    // into that pair's IntegratedAntiEnergy.
    void RecalcAllContactPoints();

    // Insert at the head of CtxListHead; stamps
    // Node->ListManagerOwner = this.
    void InsertCtx(IVP_Contact_Point* Node);

    void RemoveCtx(IVP_Contact_Point* Node);

    // Linear scan for the entry matching {CoreA,CoreB} in either
    // order.
    IVP_ListManager_CorePairEntry* FindCorePairEntry(IVP_Core* CoreA, IVP_Core* CoreB);

    // As above, scanning from the last element down; 0 when
    // none. Called by IVP_Mindist_Do_Impact.
    IVP_ListManager_CorePairEntry* FindCorePairEntryExact(IVP_Core* KeyA, IVP_Core* KeyB);

    // Finds or creates the entry for Ctx's two cores and attaches Ctx to it.
    void FindOrAttachCorePairEntry(IVP_Contact_Point* Ctx);

    // Adds Core to RegisteredCores; a dynamic core
    // ((Flags & 0xc) == 0) also goes into RegisteredDynamicCores and gets the
    // three controllers registered (IVP_Core::register_controller) in the order
    // static handle, system, energy handle. Always bumps RegisterCoreCallCount.
    void RegisterCore(IVP_Core* Core);

    // Mirror of RegisterCore; the controllers are removed
    // (IVP_Core::detach_controller) in reverse order.
    void UnregisterCore(IVP_Core* Core);

    // Moves Other's contact points and registered cores into
    // `this` (merging the cores' per-system hash entries,
    // IVP_MergeRegisteredCores), then deletes Other.
    void MergeFrom(IVP_ListManager* Other);

    // ------------------------------------------------------------------
    // Friction pass. Defined in ivp_friction_solver.cpp, except
    // RetirePairRecordBookkeeping (ivp_listmanager_topology.cpp).
    // ------------------------------------------------------------------

    // Detaches Dist from its (CoreA,CoreB) entry and destroys the
    // entry when it becomes empty. Returns 1 if the entry was destroyed.
    int RetirePairRecordBookkeeping(IVP_Contact_Point* Dist);

    // Removes Dist from the system and deletes it.
    void RemoveDistFromSystem(IVP_Contact_Point* Dist);

    // Number of leading CtxListHead entries whose
    // HasNegativePullSince is negative.
    int GetNumSupposedActiveFrDists() const;

    // Moves Second in front of First (neighbours, First first).
    void ExchangeFrDists(IVP_Contact_Point* First, IVP_Contact_Point* Second);

    // One insertion-sort pass of CtxListHead by
    // HasNegativePullSince.
    void ReorderMindistsForComplex();

    // Drops dists that are out of friction range, moves
    // far-but-shared ones to the list head, then zeroes
    // ComplexNotNecessaryNumber.
    void RecheckFrDistsBeforeSolve();

    // 1 unless Core sits in more than one CorePairEntries pair
    // whose two cores are both dynamic.
    int CoreIsInAtMostOneDynamicPair(IVP_Core* Core) const;

    // The oversized-matrix fallback.
    void StaticFrOversizedMatrixPanic();

    // The friction pass entry (called by IVP_Friction_Sys_Static's
    // do_simulation_controller when more than one dist is attached).
    void DoPushesDistanceKeepers(const IVP_Event_Sim* EventSim);

    // Kinetic energy of RegisteredCores with their pending
    // speed changes applied.
    double KineticEnergyOfSystem() const;

    // commit_speed_changes on every RegisteredDynamicCores entry.
    void ConfirmComplexPushes();

    // clear_speed_change on every RegisteredDynamicCores entry.
    void UndoComplexPushes();

    // Sum of Mass * 9.81f * 0.1f over the RegisteredCores whose
    // Flags & 0xc is clear.
    double MaxEnergyGain() const;

    // Union-find connectivity check over Manager->RegisteredCores
    // via Manager->CorePairEntries. Returns a core whose master differs from the
    // reference master, or nullptr if all registered cores are one component.
    IVP_Core* FindDisconnectedCore();

    // Moves every core whose master is TargetMaster (and any
    // further disconnected group left behind) out of Manager into new
    // IVP_ListManagers; an underfull manager is deleted.
    void SplitOffCoreGroup(IVP_Core* TargetMaster);

    // IVP_ListManager_CorePairEntry::TickBudget on every entry.
    void TickAllCorePairBudgets();

    // Clears IntegratedAntiEnergy (the budget) on every entry.
    void ClearAllCorePairBudgets();

    // Per-PSI Coulomb friction-cone clamp over every core pair of
    // the system, then the per-dist reaction kernel.
    void ClampFrictionCone(const IVP_Event_Sim* EventSim);

    // Age each pair's merge countdown by one PSI; at zero, re-merge
    // its redundant dists and reset the countdown to 5.
    void AgeAndRemergeContactSets();

    // The two steps above,
    // run back to back once per PSI.
    void StepFrictionSolver(const IVP_Event_Sim* EventSim);
};
#pragma pack(pop)

class IVP_Complex_Mindist;
class IVP_Mindist_Manager; // src/ThirdParty/IVP/ivp_physics/ivp_ov_element.h

// ============================================================================
// IVP_Mindist_Base (library name, from Common.dll's exported PhySys
// signatures): the layer between IVP_Collision and IVP_Ledge_Mindist that
// holds the two synapses and the cached distance values.
// IVP_Collision owns EventQueueHandle (0xFFFF = not queued), the delegator
// and the two IVP_OV_Element back-indices.
// ============================================================================
#pragma pack(push, 4)
class IVP_Mindist_Base : public IVP_Collision
{
public:
    // StateFlags: Ipion's packed bitfields, low bits first.
    enum : uint32_t
    {
        // Bits 0-7: the IVP_COLL_TYPE of the scheduled collision event; a nonzero low
        // nibble marks an event that is not a plain collision.
        COLL_TYPE_MASK = 0xffu,
        COLL_TYPE_SUBTYPE_MASK = 0x0fu,
        // Bits 8-9: synapse_sort_flag; set, the sorted order swaps the two synapses.
        SYNAPSE_SORT_SHIFT = 8,
        SYNAPSE_SORT_FLAG = 0x100u,
        // Bits 10-11: is_in_phantom_set, the mindist is in its objects' phantoms.
        PHANTOM_SET_MASK = 0xc00u,
        PHANTOM_SET_TRUE = 0x400u,
        // Bits 12-13: mindist_function; PHANTOM tracks a phantom overlap instead of
        // scheduling collisions.
        FUNCTION_MASK = 0x3000u,
        FUNCTION_PHANTOM = 0x1000u,
        // Bits 14-15: recalc_result of the last narrow-phase solve; INTRUSION means the
        // solve failed (the objects interpenetrate).
        RECALC_RESULT_MASK = 0xc000u,
        RECALC_RESULT_INTRUSION = 0x4000u,
        // Bits 16-17: set together with is_in_phantom_set; while set, the hull-limit event
        // skips the half-space gap update.
        HALFSPACE_DISABLED_MASK = 0x30000u,
        HALFSPACE_DISABLED_TRUE = 0x10000u,
        // Bits 18-21: mindist_status, the manager list the mindist is filed in.
        STATUS_SHIFT = 18,
        STATUS_MASK = 0x3c0000u,
        STATUS_INVALID = 0x80000u,          // 2
        STATUS_EXACT = 0xc0000u,            // 3
        STATUS_HULL_RECURSIVE = 0x100000u,  // 4: an IVP_Complex_Mindist with children
        STATUS_HULL = 0x140000u,            // 5
        // Bits 22-29: coll_dist_selector, the index into the collision distance ramp.
        COLL_DIST_SELECTOR_SHIFT = 22,
        COLL_DIST_SELECTOR_MASK = 0x3fc00000u,
    };

    uint32_t StateFlags;                 // the bitfields above
    // The two synapses, indexed by physical slot. SYNAPSE_SORT_FLAG picks the
    // sorted order (get_sorted_synapse).
    IVP_Synapse_Real synapse[2];

    // synapse[((flags >> 8) & 3) ^ Index]. Other callers inline the same
    // arithmetic, the other side with flags ^ SYNAPSE_SORT_FLAG.
    IVP_Synapse_Real* get_sorted_synapse(int32_t Index)
    {
        return &synapse[((StateFlags >> SYNAPSE_SORT_SHIFT) & 3u) ^ static_cast<uint32_t>(Index)];
    }

    float CombinedRadius;                 // sum of both objects' extra radii (init_mindist)
    // The next fields are written by the minimize solver's leaves
    // (ivp_mindist_minimize.cpp; the simplest is minimize_BB). Names describe
    // the math.
    // |Delta| - CombinedRadius; on the near-zero-length path (|Delta| <= 1e-10f)
    // the reciprocal is skipped and |Delta|^2 - CombinedRadius is stored instead.
    float SeparationGap;
    // dot(Cache0->Secondary - Cache1->Secondary, SeparatingNormal) over the two
    // sides' solver caches.
    float SecondaryNormalDot;
    // How far the two objects may still travel before this mindist
    // stops being valid: the sum over both sides of the hull manager's spread
    // (OuterGradient - InnerGradient) * dt + (OuterValueAtLastEdit -
    // InnerValueAtLastEdit) at the current time (IVP_RefreshHullKeysAndSpread).
    // Port name.
    float CombinedHullSpread;
    // The normalized difference of the two sides' closest points, or the raw
    // difference on the degenerate path (see SeparationGap).
    Vector SeparatingNormal;
    uint8_t _pad6c[0x04];                  // the ctor zeroes it; its purpose is not known

    // Defined in ivp_mindist.cpp.
    explicit IVP_Mindist_Base(IVP_Collision_Delegator* Delegator);

    ~IVP_Mindist_Base() override {}

    void get_objects(IVP_Real_Object* Out[2]) override { Out[0] = synapse[0].l_obj; Out[1] = synapse[1].l_obj; }
    // See GetLedges.
    void get_ledges(const IVP_Compact_Ledge* Out[2]) override { GetLedges(Out); }

    // Each synapse's ledge from its tagged edge. Defined in
    // ivp_mindist.cpp.
    void GetLedges(const IVP_Compact_Ledge* Out[2]) const;
};
#pragma pack(pop)

// ============================================================================
// IVP_Ledge_Mindist: the library's IVP_Mindist, the exact distance tracker of
// one ledge pair.
// ============================================================================
#pragma pack(push, 4)
class IVP_Ledge_Mindist : public IVP_Mindist_Base
{
public:
    // Per-step stamp: DispatchNarrowPhaseSolve and recalc_mindist return
    // IVP_MRC_ALREADY_CALCULATED early when it equals the environment's
    // sim_step_count, else store it. Zeroed by the ctor.
    uint32_t LastDispatchTick;
    // This mindist's links on the mindist manager's ActiveMindistHead or
    // InvalidMindistHead list. A node with a null ManagerPrev is the head.
    IVP_Ledge_Mindist* ManagerNext;
    IVP_Ledge_Mindist* ManagerPrev;
    const IVP_Compact_Edge* LastPretensionEdge; // zeroed by the ctor; guards duplicate pretension in recalc_all_exact_wheel_mindist.

    // IVP_Mindist_Base's ctor first. Defined in ivp_mindist.cpp.
    IVP_Ledge_Mindist(IVP_Environment* Environment, IVP_Collision_Delegator* Delegator);

    // Defined in ivp_mindist.cpp.
    ~IVP_Ledge_Mindist() override;

    // ---- IVP_Collision virtuals ----
    // The argument is never read.
    void simulate_time_event(IVP_Environment* /*Environment*/) override { UpdatePerTick(); }
    // get_objects / get_ledges are IVP_Mindist_Base's, unchanged.

    // Reached through IVP_Synapse_Real::hull_limit_exceeded_event. Defined in
    // ivp_mindist.cpp.
    void hull_limit_exceeded_event(float HullIntrusionValue);
    // Reached through IVP_Synapse_Real::hull_manager_is_reset. The difference
    // stays on the x87 stack, so it is held as double here.
    void hull_manager_is_reset(float DeltaTime, float CenterDeltaTime)
    {
        CombinedHullSpread = (float)(((double)DeltaTime - CenterDeltaTime) + CombinedHullSpread);
    }
    // Files the two objects and their start edges into the
    // synapses, sums the objects' extra radii into CombinedRadius and hands
    // the mindist to the environment's mindist manager. Defined in
    // ivp_mindist.cpp.
    void init_mindist(IVP_Real_Object* Object0, IVP_Real_Object* Object1,
                      IVP_Compact_Edge* Edge0, IVP_Compact_Edge* Edge1);

    // Per-step stamp (LastDispatchTick; returns IVP_MRC_ALREADY_CALCULATED if
    // already done this step), runs IVP_Mindist_Minimize_Solver (P_Finish_Counter 0x14) through
    // mms_function_table, retries after proove_polypoly at most twice, and
    // ends in mindist_rescue_push unless the 0x1000 / 0x100000 kinds are set.
    // Returns the IVP_MRC_TYPE of the last handler. Defined in
    // ivp_mindist.cpp.
    int32_t DispatchNarrowPhaseSolve();

    // The library's IVP_Mindist::recalc_mindist. As
    // DispatchNarrowPhaseSolve with P_Finish_Counter 0 and without the retry:
    // IVP_MRC_BACKSIDE runs proove_polypoly once and stops. Callers include
    // insert_lazy_mindist and IVP_Complex_Mindist.
    int32_t recalc_mindist();

    // The library's mindist_rescue_push:
    // obj0->environment->anomaly_manager->inter_penetration(this, obj0, obj1).
    // Called by recalc_mindist and DispatchNarrowPhaseSolve. Defined in ivp_mindist.cpp.
    virtual void mindist_rescue_push();

    // The library's is_recursive: 0 here, 1 in IVP_Complex_Mindist. Called by
    // recalc_exact_mindist and insert_lazy_mindist.
    virtual int32_t is_recursive() { return 0; }

    // The argument is the mindist manager, `this` of both calls:
    // Manager->DetachMindist(this), then Manager->insert_invalid_mindist(this).
    // Called by IVP_Mindist_Manager::insert_exact_mindist.
    virtual void exact_mindist_went_invalid(IVP_Mindist_Manager* Manager);

    // The library's IVP_Mindist::do_impact, dispatched by UpdatePerTick;
    // IVP_Complex_Mindist's override calls this body directly. Defined in
    // ivp_mindist.cpp.
    virtual void do_impact();

    // Called by simulate_time_event: runs DispatchNarrowPhaseSolve(), then
    // (unless the kind bits 0xc000 are set) either defers via
    // RescheduleCollisionEvent when StateFlags' low nibble is set, or compares
    // SeparationGap against a tolerance threshold (the ramp entry for the
    // StateFlags tolerance index plus mindist_change_force_dist) to choose
    // between do_impact and the same deferral with another event mode. See
    // ivp_mindist.cpp.
    void UpdatePerTick();

    // Ipion's IVP_Mindist::try_to_generate_managed_friction. Finds or creates the dist's
    // contact point; a new one is announced to the listeners, put into a friction
    // system (found on either core, merged, or created) and the two cores' sim
    // units are fused. *OutFrictionSystem gets the system, *OutHavingNew 1 for a
    // new contact point. SimUnitNotDestroy is the sim unit that survives the
    // fusion; bCallRecalcSvals re-runs the contact frame and the materials.
    IVP_Contact_Point* try_to_generate_managed_friction(IVP_ListManager** OutFrictionSystem,
                                                        int32_t* OutHavingNew,
                                                        IVP_Simulation_Unit* SimUnitNotDestroy,
                                                        int32_t bCallRecalcSvals);

    // Defined in ivp_mindist.cpp.
    void RescheduleCollisionEvent(int32_t RearmWhenFar, int32_t EventMode);
};
#pragma pack(pop)

// The library's IVP_Mindist_Recursive: the mindist of a ledge pair where a
// ledge has children. Also an IVP_Collision_Delegator, and the delegator of
// every child mindist it spawns.
#pragma pack(push, 4)
class IVP_Complex_Mindist : public IVP_Ledge_Mindist, public IVP_Collision_Delegator
{
public:
    // 0/1, which of FeatureA/FeatureB "wins" (RecalcWinnerLedgePair, do_impact,
    // exact_mindist_went_invalid); -1 from the ctor.
    int32_t WinnerFlag;
    // The spawned child collisions.
    IVP_U_Vector<IVP_Collision> Children;
    // The library's spawned_mindist_count (change_spawned_mindist_count adds
    // to it, get_spawned_mindist_count returns it).
    int32_t SpawnedMindistCount;

    IVP_Complex_Mindist(IVP_Environment* Environment, IVP_Collision_Delegator* Delegator);
    ~IVP_Complex_Mindist() override;

    // ---- IVP_Collision_Delegator virtuals ----
    // O(1) removal of a child from Children.
    void collision_is_going_to_be_deleted_event(IVP_Collision* Collision) override;
    void change_spawned_mindist_count(int32_t Change) override;
    int32_t get_spawned_mindist_count() override;

    // The tagged-pointer (IVP_Compact_Ledge) winner recalc. The
    // argument (the mindist manager) is never read.
    void RecalcWinnerLedgePair(IVP_Mindist_Manager* Manager);
    // do_impact override, a 2-level switch on the two
    // synapse status words; falls back to IVP_Ledge_Mindist::do_impact.
    // Per-case notes at the definition in ivp_complex_mindist.cpp.
    void do_impact() override;
    // The recursive mindist does not push.
    void mindist_rescue_push() override {}

    int32_t is_recursive() override { return 1; }

    // Defined in ivp_complex_mindist.cpp.
    void exact_mindist_went_invalid(IVP_Mindist_Manager* Manager) override;

    void SpawnOrDeferChild(float Radius); // the capped spawn step; Radius = R0 + R1 of the range manager
    void DeactivateToSimple();         // Drop back out of complex tracking
    void RecalcAndMaybeDeactivate();   // recompute + conditionally call DeactivateToSimple

    void ClearChildren();              // Teardown helper (also used by the real dtor)
};
#pragma pack(pop)

// The object-level mindist factory is
// IVP_Collision_Delegator_Root_Mindist::delegate_collisions_for_object
// (ivp_collision.h / ivp_ov_element.cpp).

class IVP_Compact_Edge;
struct IVP_Cache_Ledge_Point;
