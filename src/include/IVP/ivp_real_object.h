// The IVP object hierarchy of Common.dll: IVP_Object, IVP_Real_Object, IVP_Polygon and IVP_Ball
// from the Ipion physics library.
//
// Public header (src/ThirdParty/IVP/ivp_physics/ivp_real_object.h only includes it): Server.dll reads
// IVP_Real_Object fields directly (client_data, controller_phantom, core) and the client's
// collision filter reads client_data, so the layout is a cross-DLL contract.
//
// Retail: Common.dll, the Ipion IVP library.

#pragma once

#include <cstdint>
#include "../../ThirdParty/IVP/ivp_utility/ivp_math.h"
#include "../../ThirdParty/IVP/ivp_physics/ivp_core.h"
// Full include: IVP_Ball's constructor stores the default IVP_SurfaceManager instance's
// address.
#include "../../ThirdParty/IVP/ivp_physics/ivp_surface_manager.h"

// Forward declarations
class IVP_Environment;
class IVP_Core;
class IVP_Material;
class IVP_OV_Element;
class IVP_Synapse_Real;
struct IVP_Synapse_Friction;
class IVP_Controller_Phantom;
class IVP_Template_Phantom;

#pragma pack(push, 4)

// ============================================================================
// IVP_Priority_Pool -- a fixed-slot priority pool of (payload, float key) entries,
// used from many call sites with caller-defined payloads.
//
// Two instances: embedded in IVP_Hull_Manager at +0x20, and the standalone
// IVP_Sim_Unit_Manager::EventPool (ivp_environment.h) with the same layout.
//
// Member names keep the `Pool...` spelling that IVP_Hull_Manager's users
// (src/Game/Common/Physics/FLControllerGolem.cpp among them) read through Hull.Pool.
// ============================================================================
class IVP_Priority_Pool
{
public:
    // One pool entry. Two intrusive doubly-linked lists run through every entry:
    //   * the ascending-key list at +0x4 (next) / +0x6 (prev), headed by
    //     PoolLiveIndex (+0x0e). Insert links a new head through this pair and
    //     Remove unlinks through it.
    //   * an express ("skip") list at +0x0 (next) / +0x2 (prev), headed by
    //     PoolSortedHead (+0x0c), used only to shortcut the ascending walk.
    //     Insert seeds every fresh entry's +0x0 with 0xfffe as the "not a member
    //     of the express list" tag, promotes a node into it when the ascending
    //     walk took more hops than the express walk saved, and Remove skips the
    //     express unlink entirely when +0x0 still reads 0xfffe.
    struct Entry
    {
        uint16_t ExpressNext; // +0x0: express-list next, or 0xfffe "not in the express list".
        uint16_t ExpressPrev; // +0x2: express-list prev; 0xffff == the express head.
        uint16_t Next;        // +0x4: key-list next in use, free-list next while free.
        uint16_t Prev;        // +0x6: key-list prev; 0xffff == this entry is PoolLiveIndex.
        float Key;            // +0x8: the key passed to Insert.
        void* Payload;        // +0xc: the payload passed to Insert -- a listener object with virtual handlers.
    };
    static_assert(sizeof(Entry) == 0x10, "IVP_Priority_Pool::Entry size");

    uint16_t PoolCapacity = 0;      // +0x00
    uint16_t PoolFreeHead = 0xffff; // +0x02: 0xffff == free list empty.
    Entry* PoolEntries = nullptr;   // +0x04
    float PoolMinKey = 0.0f;        // +0x08: the smallest key; 1e10f when empty. Insert takes Key <= it as the new minimum.
    uint16_t PoolSortedHead = 0xffff; // +0x0c: 0xffff == empty.
    uint16_t PoolLiveIndex = 0xffff;  // +0x0e: 0xffff == empty.
    uint16_t PoolCount = 0;           // +0x10: incremented by Insert.
    uint16_t Field_0x12 = 0;          // +0x12: trailing bytes of the 0x14-byte allocation; never read by any pool function.

    // InitialCapacity is 8 from IVP_Hull_Manager's constructor and 0x10 for the
    // sim unit manager's event pool.
    explicit IVP_Priority_Pool(uint16_t InitialCapacity) { Init(InitialCapacity); }
    ~IVP_Priority_Pool() { Destroy(); }

    void Init(uint16_t InitialCapacity);
    // Frees PoolEntries if non-null.
    void Destroy();

    // Insert returns the slot index, which callers store to Remove it later.
    uint16_t Insert(void* Payload, float Key);
    void Remove(uint16_t Slot);
};
static_assert(sizeof(IVP_Priority_Pool) == 0x14, "IVP_Priority_Pool size must be 0x14 (operator new(0x14), FUN_063608a0)");
static_assert(offsetof(IVP_Priority_Pool, PoolCapacity) == 0x00, "IVP_Priority_Pool+0x00");
static_assert(offsetof(IVP_Priority_Pool, PoolFreeHead) == 0x02, "IVP_Priority_Pool+0x02");
static_assert(offsetof(IVP_Priority_Pool, PoolEntries) == 0x04, "IVP_Priority_Pool+0x04");
static_assert(offsetof(IVP_Priority_Pool, PoolMinKey) == 0x08, "IVP_Priority_Pool+0x08");
static_assert(offsetof(IVP_Priority_Pool, PoolSortedHead) == 0x0c, "IVP_Priority_Pool+0x0c");
static_assert(offsetof(IVP_Priority_Pool, PoolLiveIndex) == 0x0e, "IVP_Priority_Pool+0x0e");
static_assert(offsetof(IVP_Priority_Pool, PoolCount) == 0x10, "IVP_Priority_Pool+0x10");

// ============================================================================
// IVP_Hull_Manager: embedded by value in IVP_Real_Object (hull_manager), 0x34 bytes.
// Keeps a linearly extrapolated outer/inner hull value pair and an IVP_Priority_Pool
// (at +0x20) of listeners keyed on that value.
//
// IVP_Complex_Mindist::PriorityPool (ivp_mindist.cpp) is a separate implementation
// of the same allocator with a different entry shape; the two are not unified.
class IVP_Hull_Manager
{
public:
    // Alias for the `IVP_Hull_Manager::Entry` spelling. WalkActiveEntries and
    // DrainAndShift read Entry::Next and Entry::Key and call the handlers of
    // Entry::Payload.
    typedef IVP_Priority_Pool::Entry Entry;

    // +0x00..+0x17: zeroed by the constructor and not read by this class's own
    // functions. IVP_RefreshHullKeysAndSpread (ivp_mindist.cpp) reads all six off
    // the IVP_Real_Object and evaluates, twice per side:
    //     dt          = (Env->current_time.hi - this->LastEditTimeHi)
    //                 + (Env->current_time.lo - this->LastEditTimeLo)
    //     outer(now)  = dt * OuterGradient + OuterValueAtLastEdit
    //     spread(now) = dt * (OuterGradient - InnerGradient)
    //                 + (OuterValueAtLastEdit - InnerValueAtLastEdit)
    // so all six are floats: a linearly extrapolated outer/inner value pair with
    // a shared split-precision timestamp.
    float LastEditTimeHi = 0.0f;  // +0x00: high half of the split-precision "value was last edited at" stamp.
    float LastEditTimeLo = 0.0f;  // +0x04: low half. Differenced against IVP_Environment::current_time's own pair.
    float OuterGradient  = 0.0f;  // +0x08: d(outer value)/dt since LastEditTime.
    float InnerGradient  = 0.0f;  // +0x0c: d(inner value)/dt since LastEditTime.

    // +0x10/+0x14: the outer/inner values sampled at LastEditTime, which the
    // gradients above extrapolate forward:
    //   1. IVP_RefreshHullKeysAndSpread (above) adds +0x10 after
    //      `dt * OuterGradient` and differences +0x10 against +0x14 -- an
    //      absolute base value, not a delta.
    //   2. IVP_Calc_Next_PSI_Solver::set_transformation's per-object hull edit
    //      (ivp_calc_next_psi_solver.cpp) zeroes both gradients, assigns the
    //      running absolute total AccumulatedDeltaA + growth to
    //      OuterValueAtLastEdit and adds the distance moved to
    //      InnerValueAtLastEdit (the inner hull being eaten by motion). With both
    //      gradients zeroed the extrapolation degenerates to exactly these two
    //      values, which is what (1) then reads back.
    //   3. DrainAndShift below negates both, folds -Outer into every live
    //      entry's Key and into PoolMinKey/AccumulatedDeltaA, hands both negated
    //      values (outer first) to each entry's payload handler and then zeroes
    //      both: a rebase of the hull-value coordinate system to zero.
    // Names are the port's.
    float OuterValueAtLastEdit = 0.0f; // +0x10
    float InnerValueAtLastEdit = 0.0f; // +0x14
    // +0x18: running total of every DrainAndShift rebase's OuterValueAtLastEdit
    // (only the outer value; there is no inner counterpart).
    float AccumulatedDeltaA = 0.0f; // +0x18
    // +0x1c: integer time of the next rebase, compared with LastEditTimeHi; when
    // behind, DrainAndShift runs and this becomes LastEditTimeHi + 10.0f,
    // truncated (hull check inlined in set_transformation, commit_all_hull_managers
    // and the golem controller).
    int32_t TimeOfNextReset = 0;    // +0x1c

    // +0x20..+0x33: the embedded pool, initial capacity 8. PoolLiveIndex is the
    // iteration cursor and PoolCount the loop guard of WalkActiveEntries /
    // DrainAndShift; DrainAndShift shifts PoolMinKey.
    IVP_Priority_Pool Pool;

    IVP_Hull_Manager();
    ~IVP_Hull_Manager();

    // While PoolCount > 0, repeatedly re-reads PoolLiveIndex (which this
    // function never advances) and calls the handler of
    // Entries[PoolLiveIndex].Payload with this hull manager -- the listener's
    // own handler is expected to change PoolLiveIndex/PoolCount as a side
    // effect of processing itself (e.g. removing itself from the pool);
    // this function would spin forever on a listener that does not. Name is
    // this port's own.
    void WalkActiveEntries();

    // See the Outer/InnerValueAtLastEdit field comments above. Name is
    // the port's.
    void DrainAndShift();

    // Forwarders to IVP_Priority_Pool on this pool. PoolInsert returns the slot index callers keep for PoolRemove (e.g.
    // IVP_OV_Element::HullPoolSlot).
    uint16_t PoolInsert(void* Payload, float Key) { return Pool.Insert(Payload, Key); }
    void PoolRemove(uint16_t Slot) { Pool.Remove(Slot); }
};
static_assert(sizeof(IVP_Hull_Manager) == 0x34, "IVP_Hull_Manager size must be 0x34 (52 bytes)");
static_assert(offsetof(IVP_Hull_Manager, LastEditTimeHi) == 0x00, "IVP_Hull_Manager+0x00");
static_assert(offsetof(IVP_Hull_Manager, LastEditTimeLo) == 0x04, "IVP_Hull_Manager+0x04");
static_assert(offsetof(IVP_Hull_Manager, OuterGradient) == 0x08, "IVP_Hull_Manager+0x08");
static_assert(offsetof(IVP_Hull_Manager, InnerGradient) == 0x0c, "IVP_Hull_Manager+0x0c");
static_assert(offsetof(IVP_Hull_Manager, OuterValueAtLastEdit) == 0x10, "IVP_Hull_Manager+0x10");
static_assert(offsetof(IVP_Hull_Manager, InnerValueAtLastEdit) == 0x14, "IVP_Hull_Manager+0x14");
static_assert(offsetof(IVP_Hull_Manager, AccumulatedDeltaA) == 0x18, "IVP_Hull_Manager+0x18");
static_assert(offsetof(IVP_Hull_Manager, Pool) == 0x20, "IVP_Hull_Manager+0x20");

// One narrow-phase cache slot: an object's pose interpolated to the current time,
// shared by the collision solvers (public because the ray solver reads
// WorldTransform.vv). IVP_Cache_Object_Manager::get_cache_object claims a slot,
// ResolveNarrowPhaseCacheSlot resolves it and refresh() fills it.
struct IVP_NarrowPhaseCacheSlot
{
    int32_t          LastRefreshTick; // IVP_Environment::sim_step_count, stamped by refresh().
    // 0 == free (get_cache_object's claim scan); bumped by ResolveNarrowPhaseCacheSlot,
    // decremented by IVP_Real_Object::ReleaseNarrowPhaseCacheSlot.
    int32_t          RefCount;
    IVP_Real_Object* Owner;           // back-pointer to the cached object.
    // This slot's cached/interpolated orientation, written by refresh() (either
    // copied verbatim from Core->QWorldFCore when DTime==0, or slerped from
    // Core->QWorldFCore/QWorldFCoreNext otherwise) and then immediately
    // consumed by set_matrix() to build WorldTransform's rotation rows below.
    IVP_U_Quat       Quat;
    // The slot's cached world transform. Built by refresh() from Quat; read
    // through the slot transforms below by the IVP_Compact_Ledge_Solver helpers
    // (e.g. calc_pos_other_space, which reaches it through
    // IVP_Cache_Ledge_Point::cache_object) and by the IVP_Mindist_Minimize_Solver
    // walks; minimize_BB and the ball walks read vv directly as the ball centre.
    IVP_U_Matrix     WorldTransform;
    // A second 3-float vector. Every minimize walk dots (this side's Secondary -
    // the other side's) with the new IVP_Ledge_Mindist::SeparatingNormal and
    // stores the result in IVP_Ledge_Mindist::SecondaryNormalDot. The original
    // name is not known.
    Vector           Secondary;
    char             _pad68[0x70 - 0x68]; // Purpose not known.

    // The slot transforms: the IVP_U_Matrix operations on WorldTransform, kept as
    // the original's own out-of-line copies; each body is the same x87 sequence
    // as the matrix method it forwards to. See ivp_real_object.cpp.
    // vimult4: world position -> slot space.
    void transform_world_to_slot_space(const IVP_U_Point* WorldPos, IVP_U_Point* OutLocalPos);

    // vmult: slot direction -> world.
    void rotate_slot_to_world_space(const IVP_U_Point* LocalDir, IVP_U_Point* OutWorldDir);

    // vimult: world direction -> slot space.
    void rotate_world_to_slot_space(const IVP_U_Point* WorldDir, IVP_U_Point* OutLocalDir);

    // vmult4: slot position -> world (called by give_world_coords_AT).
    void transform_slot_to_world_space(const IVP_U_Point* LocalPos, IVP_U_Point* OutWorldPos);

    // Defined in ivp_real_object.cpp.
    void refresh();
};

// ============================================================================
// IVP_RealObjectConstructionTemplate -- port name for the construction parameters
// passed down IVP_Environment's object creation. The IVP_Real_Object constructor
// reads the names, the core flags, the material and the client data;
// init_core_rest_state_and_damping reads the mass, inertia, damping and
// centre-of-mass inputs. The two _unknown_ blocks are read by neither.
struct IVP_RealObjectConstructionTemplate
{
    // A "long" display-name pointer. Read unconditionally and strdup'd into
    // IVP_Object::object_name by IVP_Object(Father, Template), which takes the
    // template itself; a null string gives null.
    char* LongNamePtr;

    // An embedded 8-byte "short" name/tag buffer, copied (raw bytes, via
    // strncpy) into IVP_Real_Object::name[8].
    char ShortNameTag[8];

    // -> IVP_Core::IVP_Core's FlagsHi; zero/nonzero also picks the initial
    // 0x10-vs-0x8 bit of IVP_Real_Object::flags.
    uint32_t FlagsHi;
    uint32_t FlagsLo; // -> IVP_Core::IVP_Core's FlagsLo.

    uint8_t _unknown_0x14[0x18 - 0x14]; // Read by neither consumer.

    IVP_Material* Material; // -> IVP_Real_Object::material.

    // MassInput .. RotInertiaClampFactor: the RotInertia / Mass inputs of
    // IVP_Real_Object::init_core_rest_state_and_damping (ivp_real_object.cpp),
    // which picks the shape by object_type.
    // Below 0.003f (or NaN) it becomes 1.0f; the result is IVP_Core::Mass.
    float MassInput;

    // The SDK's auto_check_rot_inertia flag (the template constructor stores
    // 1). Zero -> RotInertia is InertiaBoxVector unscaled; nonzero -> object_type
    // (IVP_POLYGON box, IVP_BALL sphere) selects a scaled RotInertia.
    int32_t AutoCheckRotInertia;

    // A per-axis "shape factor" Vector, multiplied componentwise into RotInertia
    // in both the IVP_POLYGON case (surface_manager->get_rotation_inertia) and
    // the IVP_BALL case (0.4f == 2/5, the solid-sphere coefficient), and copied
    // through unscaled when AutoCheckRotInertia is 0.
    Vector InertiaBoxVector;

    uint8_t _unknown_0x30[0x34 - 0x30]; // Not read by init_core_rest_state_and_damping.

    // RotInertia post-clamp factor; 0.0f disables the clamp. Otherwise
    // `Threshold = |Core->RotInertia| * RotInertiaClampFactor`, then each of
    // RotInertia's 3 components is raised to Threshold if it is currently
    // smaller -- a stability floor that keeps any single axis' inertia from
    // getting too small relative to the tensor's overall magnitude.
    float RotInertiaClampFactor;

    // Damping inputs, read by init_core_rest_state_and_damping, not by the
    // object constructor.
    float SpeedDampInput;
    float RotSpeedDampInputX;
    float RotSpeedDampInputY;
    float RotSpeedDampInputZ;

    uint8_t _unknown_0x48[0x4c - 0x48];

    // The library's extra_radius, copied to IVP_Real_Object::extra_radius (an
    // IVP_Ball adds its radius).
    float ExtraRadius;

    // An optional center-of-mass override. init_core_rest_state_and_damping
    // tests it while building the LocalCsys for ApplyLocalCsys: when non-null
    // its vv becomes LocalCsys.vv; when null surface_manager->get_mass_center
    // computes it. Both writers (PhySysBuild.cpp, ivp_environment.cpp) store an
    // IVP_U_Matrix.
    const IVP_U_Matrix* OptionalComOverride;

    void* ClientData; // -> IVP_Real_Object::client_data.

    // The environment constructor builds one for its static object.

    // Zero-fills the template, then MassInput = 1.0f, AutoCheckRotInertia = 1,
    // InertiaBoxVector = (1, 1, 1), RotInertiaClampFactor = 0.03f and the four
    // damping inputs = 0.01f. See ivp_real_object.cpp.
    IVP_RealObjectConstructionTemplate();
    // Frees LongNamePtr.
    ~IVP_RealObjectConstructionTemplate();
    IVP_RealObjectConstructionTemplate(const IVP_RealObjectConstructionTemplate&) = delete;
    IVP_RealObjectConstructionTemplate& operator=(const IVP_RealObjectConstructionTemplate&) = delete;

    // strncpy(ShortNameTag, Name, 8), null Name clears byte 0.
    void set_short_name(const char* Name);
    // free(LongNamePtr), then LongNamePtr = _strdup(Name).
    void set_long_name(const char* Name);
};

// ============================================================================
// The IVP object hierarchy.
//
//   IVP_Object
//   +- IVP_Cluster
//   +- IVP_Real_Object_Fast_Static
//      +- IVP_Real_Object
//         +- IVP_Polygon
//         +- IVP_Ball
//
// Class names are the IVP SDK's.
// ============================================================================
class IVP_Cluster;

// IVP_Object::object_type: the constructors of IVP_Cluster, IVP_Polygon and IVP_Ball
// store IVP_CLUSTER, IVP_POLYGON and IVP_BALL; the switches on it trap on anything else.
enum IVP_OBJECT_TYPE
{
    IVP_CLUSTER = 1,
    IVP_POLYGON = 2,
    IVP_BALL = 3,
};

class IVP_Object
{
public:
    // init_object_core(Father->environment), Father->add_object(this), then
    // object_name = strdup of the template's long name (null for a null
    // string). No null test on Father or Template.
    IVP_Object(IVP_Cluster* Father, const IVP_RealObjectConstructionTemplate* Template);

    // init_object_core(Environment). Only caller: IVP_Cluster's constructor.
    explicit IVP_Object(IVP_Environment* Environment);

    // Unlinks from the father cluster when there is one (remove_object), frees
    // the name and nulls it, nulls environment.
    virtual ~IVP_Object();

    // Zeroes parent, prev_object, next_object, object_name and object_type and
    // stores Environment.
    void init_object_core(IVP_Environment* Environment);

    int32_t          object_type;  // IVP_OBJECT_TYPE
    IVP_Object*      next_object;  // next_in_cluster (toward the oldest child)
    IVP_Object*      prev_object;  // prev_in_cluster (toward IVP_Cluster::first_object)
    IVP_Cluster*     parent;       // father_cluster; null for the root cluster
    char*            object_name;  // strdup'd, freed by the destructor
    IVP_Environment* environment;
};

class IVP_Cluster : public IVP_Object
{
public:
    // The only caller is the cluster manager's constructor (the root cluster).
    explicit IVP_Cluster(IVP_Environment* Environment);

    // While first_object is set, deletes it; every child's ~IVP_Object unlinks
    // itself, which advances first_object.
    ~IVP_Cluster() override;

    // Pushes Object at the head.
    void add_object(IVP_Object* Object);

    // Unlinks Object. Does not clear Object->parent.
    void remove_object(IVP_Object* Object);

    IVP_Object* first_object;
};

// The intermediate layer. Its constructor is inlined into IVP_Real_Object's:
// IVP_Object(Father, Template), then the hull manager member. Its destructor
// runs only when the IVP_Real_Object constructor unwinds; no object of this
// exact type is ever created.
class IVP_Real_Object_Fast_Static : public IVP_Object
{
public:
    IVP_Real_Object_Fast_Static(IVP_Cluster* Father, const IVP_RealObjectConstructionTemplate* Template);

    // The object's IVP_Controller_Phantom, or null (convert_to_phantom; deleted
    // by ~IVP_Real_Object).
    IVP_Controller_Phantom* controller_phantom;

    // Head of this object's intrusive list of attached synapses, threaded
    // through the synapse (one of an IVP_Ledge_Mindist's two synapse slots), so
    // the stored pointer points into the mindist:
    //   * IVP_Mindist_Manager::DetachMindist unlinks a mindist from both of its
    //     slots and, on the "no prev" branch, writes the successor back to the
    //     object's head (ObjectA's for slot A, ObjectB's for slot B).
    //   * recalc_exact_mindists walks it: each node's self-relative int16 delta
    //     leads to the owning mindist, and Next to the following node.
    IVP_Synapse_Real* synapse_list_head;
    // Head of this object's list of synapses whose mindist is filed as
    // "invalid". IVP_Mindist_Manager::insert_invalid_mindist pushes both
    // synapses of a mindist onto ObjectA's and ObjectB's list with the same
    // Next/Prev threading as synapse_list_head.
    IVP_Synapse_Real* invalid_synapse_list_head;
    IVP_Synapse_Friction* mindist_list;
    IVP_U_Quat*         q_core_f_object;
    IVP_U_Point         shift_core_f_object;
    // The lazily claimed narrow-phase cache slot. Written by
    // IVP_Cache_Object_Manager::get_cache_object, read by
    // ResolveNarrowPhaseCacheSlot, cleared by IVP_Real_Object_Free_Cache_Object.
    IVP_NarrowPhaseCacheSlot* cache_object;
    IVP_Hull_Manager    hull_manager;
};

struct IVP_Anchor;

// Port consumer contract for anchor teardown; no native actuator hierarchy is claimed.
class IIVPAnchorEvents
{
public:
    virtual void AnchorWillBeDeleted(IVP_Anchor* Anchor) = 0;

protected:
    ~IIVPAnchorEvents() = default;
};

class IVP_Real_Object;

// One node of IVP_Real_Object::anchors: a point an actuator holds on the
// object. ApplyLocalCsys transforms object_pos into core_pos; the object's
// teardown notifies l_actuator with the node. Name and layout match the IVP
// SDK's IVP_Anchor.
struct IVP_Anchor
{
    IVP_Anchor* anchor_next_in_object;
    // Previous anchor of the object's list; ApplyLocalCsys and the teardown do not read it.
    uint32_t    anchor_prev_in_object;
    // The object the anchor is attached to; ApplyLocalCsys and the teardown do not read it.
    IVP_Real_Object* l_anchor_object;
    IVP_U_Point object_pos;
    IVP_U_Point core_pos;
    IIVPAnchorEvents* l_actuator;
};

// An object with a physical core, a surface and collision state.
class IVP_Real_Object : public IVP_Real_Object_Fast_Static
{
public:
    // Father is the cluster the object is created into (IVP_Polygon / IVP_Ball
    // pass it through from IVP_Environment::create_polygon / CreateBall, the
    // root cluster).
    IVP_Real_Object(IVP_Cluster* Father, IVP_SurfaceManager* SurfaceManager,
                    const IVP_RealObjectConstructionTemplate* Parms,
                    const IVP_U_Quat* InitialOrientationOrNull,
                    const IVP_U_Point* InitialPosition);

    ~IVP_Real_Object() override;

    // flags: Ipion's packed bitfields, low bits first.
    enum : uint32_t
    {
        // Bits 0-7: object_movement_state (EIVP_MovementState). Bits under
        // MOVEMENT_MOVING_MASK are set only for IVP_MT_MOVING, SLOW and CALM.
        MOVEMENT_STATE_MASK = 0xffu,
        MOVEMENT_MOVING_MASK = 0x7u,
        // Bits 8-9: collision_detection_enabled (enable_collision_detection).
        COLLISION_DETECTION_MASK = 0x300u,
        COLLISION_DETECTION_TRUE = 0x100u,
        // Bits 10-11: shift_core_f_object_is_zero (ApplyLocalCsys).
        SHIFT_CORE_IS_ZERO_MASK = 0xc00u,
        SHIFT_CORE_IS_ZERO_TRUE = 0x400u,
        // object_listener_exists / collision_listener_exists: when set, the cluster
        // manager is sent the object's events. Nothing in the tree sets them.
        OBJECT_LISTENER_EXISTS = 0x1000u,
        COLLISION_LISTENER_EXISTS = 0x2000u,
    };

    // Flags with the movement state set to State (an EIVP_MovementState). Only
    // the bits State leaves clear are cleared before it is or-ed in, the same
    // result as clearing the whole byte.
    static uint32_t WithMovementState(uint32_t Flags, uint32_t State)
    {
        return (Flags & ~(MOVEMENT_STATE_MASK & ~State)) | State;
    }

    uint32_t            flags;            // the bitfields above
    IVP_Anchor*         anchors;          // this object's anchor list
    IVP_SurfaceManager* surface_manager;
    char                name[8];          // 8-byte fixed string
    IVP_Material*       material;
    // The object's IVP_OV_Element, its record in the environment's
    // spatial-subdivision (OV) tree. IVP_Mindist_Manager::RebuildOvElement
    // deletes the old element and builds a new one that keeps this object as
    // its owner; the element's destructor unlinks it from the owner's hull
    // manager pool and from the OV tree. See
    // src/ThirdParty/IVP/ivp_physics/ivp_ov_element.h for the full class.
    IVP_OV_Element*     ov_element;
    // The library's extra_radius: a shell added around the surface.
    // Template->ExtraRadius, plus the radius for an IVP_Ball.
    // init_core_rest_state_and_damping adds it to the surface radius for
    // IVP_Core::UpperLimitRadius; the mindist sums both objects' values
    // (CombinedRadius) and the contact frame pushes the point out by it; the ray
    // solver reads it as a ball's radius.
    float               extra_radius;
    IVP_Core*           core;             // physical core
    // The library's friction_core and original_core. All three cores are set to
    // the same core by the constructor and the split / merge paths; the
    // contact, friction and wake code reads friction_core, and ~IVP_Real_Object
    // unlinks core, then original_core unless equal, then friction_core unless
    // equal to either (Ipion's physical / original / friction order).
    IVP_Core*           friction_core;
    IVP_Core*           original_core;
    void*               client_data;      // CObject* back-pointer in Freelancer

    void get_m_world_f_object_at_transform(IVP_Time Time, IVP_U_Matrix* OutMatrix);
    // Convenience overload using environment's current simulation time.
    void get_m_world_f_object_AT(IVP_U_Matrix* OutMatrix);

    // Like get_m_world_f_object_at_transform, but returns orientation
    // as a separate quaternion and position as a separate point instead of a packed matrix.
    void calc_at_time(IVP_Time Time, IVP_U_Quat* OutQuat, IVP_U_Point* OutPosition);
    // Convenience overload using environment's current simulation time.
    void calc_at_time_AT(IVP_U_Quat* OutQuat, IVP_U_Point* OutPosition);

    // Forces the core's movement-state byte to 0x21, re-files this object's OV
    // element (IVP_Mindist_Manager::RecheckOvElement), then restores the byte.
    // Port name; unlike recheck_collision_filter it does not test for an OV
    // element. Body in ivp_real_object.cpp.
    void recheck_ov_element_as_moving();

    // ---- Contact points, collision detection and phantoms (IVP_Controller_Phantom is in
    // ivp_phantom.h). ----

    // The SDK's unlink_contact_points: removes every contact-point record on
    // this object's list (mindist_list) from its friction system, waking both
    // cores first unless bSilently.
    void unlink_contact_points(bool bSilently);

    // The SDK's enable_collision_detection: builds the OV element
    // (IVP_Mindist_Manager::RebuildOvElement) and sets COLLISION_DETECTION_TRUE,
    // or deletes it, clears COLLISION_DETECTION_MASK and unlinks the contact
    // points silently.
    void enable_collision_detection(bool bEnable);

    // The SDK's convert_to_phantom: replaces any phantom in controller_phantom
    // by a new IVP_Controller_Phantom(this, Template) and returns it.
    IVP_Controller_Phantom* convert_to_phantom(const IVP_Template_Phantom* Template);

    // Turns a phantom back into an ordinary object and returns 1 -- collision
    // detection off, the phantom deleted, movement state IVP_MT_STATIC_PHANTOM ->
    // IVP_MT_STATIC, collision detection back on when it was enabled
    // (COLLISION_DETECTION_TRUE) before. Port
    // name; the SDK name is not known.
    int32_t convert_phantom_to_object();

    // IVP_Mindist_Manager::recalc_exact_mindist of the environment's mindist
    // manager on the mindist of every synapse in synapse_list_head; the next
    // link is read before each call.
    void recalc_exact_mindists();

    // For every synapse in invalid_synapse_list_head, the mindist is re-solved
    // (recalc_mindist) and, unless its recalc_result is INTRUSION, moved from the
    // invalid to the exact list (remove_invalid_mindist, then
    // insert_exact_mindist_no_recalc).
    void recalc_invalid_mindists();

    // If the core's movement byte is exactly 8, calls ReviveFrictionCoreIfSleeping.
    void ensure_in_simulation();

    // Puts the object's core to sleep now. Port name (the SDK name is not
    // known). Called by PhySys's event_pre_collision.
    void disable_simulation();

    // For every synapse in synapse_list_head whose two objects' cores carry
    // different MindistEventStamp values, re-runs the mindist's
    // DispatchNarrowPhaseSolve and, unless it has a recalc_result, reschedules it
    // (RescheduleCollisionEvent(0, 2)). Port name. Callers include
    // IVP_Split_Object_From_Core.
    void recheck_mindists_of_other_cores();

    // The SDK's beam_object_to_new_position: moves the core so that this object
    // ends up at RotationWs / PositionWs, via
    // IVP_Calc_Next_PSI_Solver::set_transformation. Called from PhySys among
    // others.
    void beam_object_to_new_position(const IVP_U_Quat* RotationWs, const IVP_U_Point* PositionWs, int32_t bOptimizeForRepeatedCalls);

    // Movement byte (low byte of flags) == 8 ->
    // environment->add_revive_core(friction_core), else
    // core->update_time_of_last_motion().
    void EnsureInSimulation();

    // ---- PhySys-facing helpers (IVP SDK names where the SDK has the method). ----

    // core->set_mass. Caller PhySys::SetMass.
    void change_mass(float NewMass);

    // With an OV element, core->Environment->mindist_manager->RecheckOvElement(this).
    // Caller PhySys::SetCollisionGroup.
    void recheck_collision_filter();

    // *Out = core->MWorldFCore.vv (x, y, z; Out->hesse untouched). Port name.
    // Caller PhySys::GetClosestPhantomIntruderPos.
    void get_core_position_ws(IVP_U_Point* Out) const;

    // core->UpperLimitRadius. Callers in PhySys (the radius query and the
    // closest point on a synapse).
    float get_upper_limit_radius() const;

    // EnsureInSimulation, then core->SpeedChange += *SpeedWs. Callers include
    // PhySys::AddToVelocity.
    void async_add_speed_object_ws(const IVP_U_Point* SpeedWs);

    // EnsureInSimulation, then core->RotSpeedChange += *RotSpeedCs. Callers
    // include PhySys::AddToAngularVelocityOS.
    void async_add_rot_speed_object_cs(const IVP_U_Point* RotSpeedCs);

    // EnsureInSimulation; the core's interpolated matrix at
    // environment->current_time takes PositionWs (vimult4) and ImpulseWs
    // (vimult) into core space; core->apply_impulse_at_point(PosCs, ImpulseCs,
    // ImpulseWs). Callers include PhySys::AddImpulseAtPoint.
    void async_push_object_ws(const IVP_U_Point* PositionWs, const IVP_U_Point* ImpulseWs);

    // If (flags & 0xFF) == 8, forwards into friction_core's sim-unit wake pass.
    void ReviveFrictionCoreIfSleeping();

    // Lazily resolves this object's narrow-phase cache slot (cache_object),
    // bumps its refcount and conditionally refreshes it.
    struct IVP_NarrowPhaseCacheSlot* ResolveNarrowPhaseCacheSlot();

    // The library's get_cache_object_no_lock: the same lazy resolve +
    // conditional refresh as ResolveNarrowPhaseCacheSlot without the refcount
    // bump. The original has no function for it: it is inlined twice in
    // IVP_Create_Exact_Mindists.
    struct IVP_NarrowPhaseCacheSlot* get_cache_object_no_lock();

    // The matching refcount decrement. The original has no function for it:
    // the three narrow-phase handlers each decrement both sides' slots inline
    // at their end.
    void ReleaseNarrowPhaseCacheSlot(struct IVP_NarrowPhaseCacheSlot* Slot);

    // ApplyLocalCsys, called unconditionally by
    // IVP_Real_Object::init_core_rest_state_and_damping, applies a new local
    // (object-to-core) coordinate system: recomputes
    // q_core_f_object/shift_core_f_object (this object's fixed offset from its
    // physical IVP_Core, e.g. a turret mounted off-center on a ship's core),
    // rebuilds every anchor's core-space point via the just-inverted matrix,
    // and invalidates the narrow-phase cache slot. NewLocalCsys is an
    // IVP_U_Matrix (not Freelancer's packed Csys); see ivp_real_object.cpp.
    // Declared below SetLocalCsysFromQuatAndPosition so the two virtuals keep
    // the original's order.

    // Builds an IVP_U_Matrix from the quaternion (IVP_U_Quat::set_matrix) and
    // the translation, then calls ApplyLocalCsys.
    virtual void SetLocalCsysFromQuatAndPosition(const IVP_U_Quat* Orientation, const IVP_U_Point* Position);
    virtual void ApplyLocalCsys(const IVP_U_Matrix* NewLocalCsys);

    // Destructor phase 2, called only by ~IVP_Real_Object after the
    // hull_manager WalkActiveEntries broadcast. Drains the anchors list through
    // IVP_Anchor_ObjectDeletedEvent (each listener must unlink itself; a stuck
    // head hits IVP_CoreTrap), calls unlink_contact_points(true), then deletes
    // the mindist of every node of synapse_list_head, again self-unlinking.
    void TeardownMindistListenersAndCandidates();

    // The second phase of IVP_Real_Object construction -- rest state
    // (RotSpeed/Speed), damping, LocalCsys/ApplyLocalCsys, RotInertia/Mass and
    // the DeltaTime/InvDeltaTime world-transform snapshot. Runs after the
    // constructor (environment must be set). Called by IVP_Polygon, IVP_Ball
    // and IVP_Split_Object_From_Core.
    void init_core_rest_state_and_damping(IVP_Environment* Environment,
                                          const IVP_RealObjectConstructionTemplate* Template);

    // -1 when the object has no OV element, else the element's collision count
    // (the n_elems of collision_fvector).
    int32_t get_collision_check_count() const;
};

// ============================================================================
// The two concrete IVP_Real_Object leaves. Each constructor calls the shared
// base constructor with the same five arguments, then sets
// IVP_Object::object_type. Neither adds a member, and neither overrides a
// virtual other than the (empty) destructor.
//
// "IVP_Polygon" and "IVP_Ball" are the upstream IVP/Ipion names for the
// IVP_POLYGON / IVP_BALL pair; no retail symbol confirms them. IVP_Ball alone
// takes a radius and the default surface manager, consistent with sphere vs
// polyhedron.
// ============================================================================

// object_type IVP_POLYGON: an object with a polyhedral surface.
class IVP_Polygon : public IVP_Real_Object
{
public:
    // All five arguments are forwarded unchanged to the IVP_Real_Object constructor.
    IVP_Polygon(IVP_Cluster* Father, IVP_SurfaceManager* SurfaceManager,
                const IVP_RealObjectConstructionTemplate* Parms,
                const IVP_U_Quat* InitialOrientationOrNull,
                const IVP_U_Point* InitialPosition);
};

// object_type IVP_BALL: a sphere.
class IVP_Ball : public IVP_Real_Object
{
public:
    // The second argument differs from IVP_Polygon's: the base constructor gets a
    // null SurfaceManager and this parameter is read as a float,
    // extra_radius = Parms->ExtraRadius + *Radius. The surface manager is then
    // set to the module's default instance.
    IVP_Ball(IVP_Cluster* Father, const float* Radius,
             const IVP_RealObjectConstructionTemplate* Parms,
             const IVP_U_Quat* InitialOrientationOrNull,
             const IVP_U_Point* InitialPosition);
};

// ---- Core merge / split, both free functions in the original. Port names. ----

// Welds Object into Host's core. Distance < 0 (or NaN) means "measure it": the
// distance between the two cores' positions extrapolated to Host's environment
// time. The merged core's UpperLimitRadius and MaxSurfaceDeviation grow to
// Distance + the old core's values when larger; Object keeps its world pose
// through PhySys::BeamBodyToWorldPose. Called from PhySys.
void IVP_Merge_Object_Into_Core(IVP_Real_Object* Host, IVP_Real_Object* Object, float Distance);

// Gives Object a fresh IVP_Core built from Template at its current world pose,
// carrying over the old core's rotation speed and the old core's surface speed
// at Object's position. Called from PhySys.
void IVP_Split_Object_From_Core(IVP_Real_Object* Object, const IVP_RealObjectConstructionTemplate* Template);

#pragma pack(pop)
