// Declarations of the object volume tree: IVP_OV_Element, IVP_OV_Node, IVP_OV_Tree_Manager and
// IVP_Mindist_Manager.
//
// Each collidable IVP_Real_Object has an element in the tree; the manager turns overlapping
// volumes into mindists. The IVP_OV_* names are the port's; details are in the block below.
//
// Retail: Common.dll (Ipion physics), IVP_Mindist_Manager.

#pragma once

#include <cstddef>
#include <cstdint>

#include "../ivp_utility/ivp_u_vector.h"
#include "../ivp_utility/ivp_vhash.h"
#include "../ivp_collision/ivp_collision.h"
#include "ivp_listener.h"

// ============================================================================
// IVP_OV_Element / IVP_OV_Node / IVP_OV_Tree_Manager / IVP_Mindist_Manager
// ----------------------------------------------------------------------------
// The "object volume tree": each collidable IVP_Real_Object has an element
// with a centre and radius filed in one node of a level-indexed spatial
// subdivision, plus a vector of its pairwise collision records. Retail names
// are not recovered; the IVP_OV_* names are the port's.
// ============================================================================

class IVP_Real_Object;
class IVP_Environment;
class IVP_Hull_Manager;
class IVP_OV_Element;
class IVP_Ledge_Mindist; // src/ThirdParty/IVP/ivp_physics/ivp_mindist.h

#pragma pack(push, 4)

// IVP_Collision (ivp_collision/ivp_collision.h) is the record type of
// IVP_OV_Element::collision_fvector. get_objects fills a 2-pointer array with
// the pair's objects, and IndexInElement0 / IndexInElement1 are its index in
// each of the two elements' vectors.

// ----------------------------------------------------------------------------
// IVP_OV_Node: one cell of the subdivision (IVP_OV_Tree_Manager's embedded
// QueryCell is one too).
//
//   * CellX/Y/Z are integer grid coordinates at the node's own level, and a
//     node covers two cells per axis: the box [C * S, (C + 2) * S] with
//     S == CellSizeTable[Level + 40] == 2^Level (node_cell_bounds,
//     cell_overlaps, and link_node_under splitting into children 2C, 2C+1,
//     2C+2).
//   * A bigger Level is a bigger cell (grow_root adds 1 and halves the
//     coordinates).
//   * LevelPlus1 is always Level + 1; it lets node_cell_bounds index the
//     table twice without an add.
// ----------------------------------------------------------------------------
class IVP_OV_Node
{
public:
    // The five key dwords. They are copied from the manager's QueryCell,
    // hashed by IVP_OV_HashNodeKey and compared by IVP_OV_Tree_Hash::Compare
    // (which skips the redundant LevelPlus1).
    int32_t CellX;
    int32_t CellY;
    int32_t CellZ;
    int32_t Level;
    int32_t LevelPlus1;
    IVP_OV_Node* Parent; // returned by collapse_empty_node after deleting an empty node.
    // The child vector. Soft-capped at 27: grow_root and
    // link_node_under only print a warning, they never refuse the append.
    IVP_U_Vector<IVP_OV_Node> Children;
    IVP_U_Vector<IVP_OV_Element> Elements;

    // Zeroes Parent and both vector headers only; the cell
    // fields stay as allocated until the caller fills them.
    IVP_OV_Node();

    ~IVP_OV_Node();
};

// ----------------------------------------------------------------------------
// IVP_OV_Element: one per IVP_Real_Object with collision geometry enabled
// (IVP_Real_Object::ov_element). An IVP_Listener_Hull: a payload of its
// object's hull-manager pool. +0x04 (IVP_Listener_Hull::HullPoolSlot) is the
// full-dword slot index IVP_Hull_Manager::PoolInsert returned.
// ----------------------------------------------------------------------------
class IVP_OV_Element : public IVP_Listener_Hull
{
public:
    IVP_OV_Node* node;        // +0x08: the cell this element sits in; cleared by remove_ov_element, set by insert_ov_element.
    IVP_Hull_Manager* hull_manager; // +0x0c: the owner's own embedded hull manager; null until the first insert and after the dtor unlinks.
    // +0x10..+0x18: refreshed from the core's world translation
    // (IVP_Core::MWorldFCore.vv) by RecheckOvElement.
    float    CenterX;
    float    CenterY;
    float    CenterZ;
    float    Pad1C;           // +0x1c: never written.
    float    radius;          // +0x20: -1.0f from the ctor, overwritten by every insert.
    IVP_Real_Object* real_object; // +0x24: the owner.
    IVP_U_Vector<IVP_Collision> collision_fvector; // +0x28: every live pairwise collision of this object. The ctor gives it a 16-slot heap buffer (no inline buffer), but the dtor still runs the standard inline-buffer guard.

    explicit IVP_OV_Element(IVP_Real_Object* Owner);

    virtual ~IVP_OV_Element();

    int32_t get_type() override { return 3; }

    // real_object->environment->mindist_manager->
    // RecheckOvElement(real_object); the arguments are not read.
    void hull_limit_exceeded_event(IVP_Hull_Manager* HullManager, float HullIntrusionValue) override;

    // Deletes this (the same body as
    // IVP_Collision::delegator_is_going_to_be_deleted_event).
    void hull_manager_is_going_to_be_deleted_event(IVP_Hull_Manager* HullManager) override;

    // Re-key this element in its owner's hull-manager pool (drop
    // the old slot, evaluate the hull value for now, insert a fresh slot).
    // NewHullMgr is only used when the element has no hull manager yet.
    void InsertIntoHullManager(IVP_Hull_Manager* NewHullMgr, float KeyBias);

    // Append Collision and record its slot in whichever of the
    // collision's back-indices is still -1 (IndexInElement0 first, else
    // IndexInElement1).
    void add_oo_collision(IVP_Collision* Collision);

    // Swap-with-last removal using the collision's back-indices,
    // then reset the one that pointed here to -1.
    void remove_oo_collision(IVP_Collision* Collision);
};
static_assert(sizeof(IVP_OV_Element) == 0x30, "IVP_OV_Element size must be 0x30 (operator new(0x30), FUN_0634f180)");
static_assert(offsetof(IVP_OV_Element, HullPoolSlot) == 0x04, "IVP_OV_Element+0x04");
static_assert(offsetof(IVP_OV_Element, node) == 0x08, "IVP_OV_Element+0x08");
static_assert(offsetof(IVP_OV_Element, hull_manager) == 0x0c, "IVP_OV_Element+0x0c");
static_assert(offsetof(IVP_OV_Element, CenterX) == 0x10, "IVP_OV_Element+0x10");
static_assert(offsetof(IVP_OV_Element, radius) == 0x20, "IVP_OV_Element+0x20");
static_assert(offsetof(IVP_OV_Element, real_object) == 0x24, "IVP_OV_Element+0x24");
static_assert(offsetof(IVP_OV_Element, collision_fvector) == 0x28, "IVP_OV_Element+0x28");

// ----------------------------------------------------------------------------
// The node hash of IVP_OV_Tree_Manager: an IVP_VHash of 0x100 entries.
// Compare checks (Level, CellX, CellY, CellZ) with an early out; the dtor only
// runs ~IVP_VHash.
// ----------------------------------------------------------------------------
class IVP_OV_Tree_Hash : public IVP_VHash
{
public:
    explicit IVP_OV_Tree_Hash(int Size) : IVP_VHash(Size) {}
    ~IVP_OV_Tree_Hash() override {}
    int Compare(void* Elem0, void* Elem1) override;
};

// ----------------------------------------------------------------------------
// IVP_OV_Tree_Manager: the environment's spatial subdivision.
// ----------------------------------------------------------------------------
class IVP_OV_Tree_Manager
{
public:
    // QueryCell ctor, +0x174 / +0x178 = 0, NodeHash, then the
    // power-of-two table. +0x16c is left untouched. Built by the environment
    // ctor.
    IVP_OV_Tree_Manager();

    // Deletes NodeHash, then ~QueryCell. The tree's own nodes
    // are not touched.
    ~IVP_OV_Tree_Manager();

    // +0x000..+0x143: CellSizeTable[i] == 2^(i - 40) exactly. Indexed two ways:
    //   * CellSizeTable[Level + 40] == 2^Level, one cell's world size
    //     (node_cell_bounds, grow_root);
    //   * CellSizeTable[0x29 - LevelPlus1] == 2^-Level, its reciprocal, which
    //     compute_query_cell multiplies world coordinates by.
    float CellSizeTable[81];

    // +0x144..+0x16b: an embedded IVP_OV_Node (the ctor runs IVP_OV_Node's ctor
    // on it). compute_query_cell fills its five key dwords, insert_ov_element hashes it,
    // looks it up and on a miss copies the key into a new node. Its
    // Parent/Children/Elements are never used.
    IVP_OV_Node QueryCell;

    // +0x16c: where insert_ov_element parks the caller's out-vector for the
    // collectors; retail passes it through the manager, not the recursion.
    IVP_U_Vector<IVP_OV_Element>* CollectVector;

    // +0x170: cell key -> IVP_OV_Node* lookup (IVP_VHash AddElem, RemoveElem,
    // FindElem), tagged by IVP_OV_HashNodeKey.
    IVP_OV_Tree_Hash* NodeHash;

    void* Unmodeled_0x174;    // +0x174: zeroed by the ctor, never read by anything traced.
    IVP_OV_Node* CurrentRoot; // +0x178: the tree's current root cell.

    // Detach Element from its node.
    void remove_ov_element(IVP_OV_Element* Element);

    // Returns the element's new radius (on the x87 stack in
    // retail) and, when TouchingOut is non-null, appends every element whose
    // volume overlaps the inserted one.
    float insert_ov_element(IVP_OV_Element* Element,
                            float MinRadius,
                            float MaxRadius,
                            IVP_U_Vector<IVP_OV_Element>* TouchingOut);

    // Deletes Node if empty and returns its parent; null when
    // nothing was collapsed.
    IVP_OV_Node* collapse_empty_node(IVP_OV_Node* Node);

    // OriginOut3 gets C * 2^Level per axis, *ExtentOut the shared
    // edge length 2^(Level+1).
    void node_cell_bounds(const IVP_OV_Node* Node, float* OriginOut3, float* ExtentOut) const;

    // ---- the tree machinery insert_ov_element drives ----

    // Choose the level for Element and write its cell key into
    // QueryCell. Returns whichever of the two radii it fitted.
    float compute_query_cell(IVP_OV_Element* Element, float MinRadius, float MaxRadius);

    // Replace CurrentRoot with a cell one level coarser that
    // still contains it, biased toward Target.
    void grow_root(const IVP_OV_Node* Target);

    // The deepest existing node under Start that contains Target.
    IVP_OV_Node* find_deepest_container(IVP_OV_Node* Start, const IVP_OV_Node* Target);

    // Create the intermediate cells between Ancestor and Node and
    // link Node in.
    void link_node_under(IVP_OV_Node* Ancestor, IVP_OV_Node* Node);

    // Append every element in Node's subtree whose sphere
    // touches Element's to CollectVector.
    void collect_subtree(const IVP_OV_Element* Element, IVP_OV_Node* Node);

    // The same, descending only into children that can reach
    // Target.
    void collect_touching(const IVP_OV_Element* Element, IVP_OV_Node* Node, const IVP_OV_Node* Target);

    // Does Coarse, scaled down by LevelDelta levels, contain Fine?
    static bool cell_contains(const IVP_OV_Node* Coarse, const IVP_OV_Node* Fine, int32_t LevelDelta);

    // Same scaling, overlap instead of containment.
    static bool cell_overlaps(const IVP_OV_Node* Coarse, const IVP_OV_Node* Fine, int32_t LevelDelta);
};
static_assert(offsetof(IVP_OV_Tree_Manager, QueryCell) == 0x144, "IVP_OV_Tree_Manager+0x144");
static_assert(offsetof(IVP_OV_Tree_Manager, CollectVector) == 0x16c, "IVP_OV_Tree_Manager+0x16c");
static_assert(offsetof(IVP_OV_Tree_Manager, NodeHash) == 0x170, "IVP_OV_Tree_Manager+0x170");
static_assert(offsetof(IVP_OV_Tree_Manager, CurrentRoot) == 0x178, "IVP_OV_Tree_Manager+0x178");
static_assert(sizeof(IVP_OV_Tree_Manager) == 0x17c, "IVP_OV_Tree_Manager size must be 0x17c (IVP_Environment+0x14's documented allocation size)");

// NodeHash's tag, a table CRC32 over the node's first 20 bytes,
// ORed with 0x80000000 so a live tag never equals the hash's "slot empty" zero.
uint32_t IVP_OV_HashNodeKey(const IVP_OV_Node* Node);

// ----------------------------------------------------------------------------
// IVP_Mindist_Manager: the environment's owner of every mindist.
// ----------------------------------------------------------------------------
class IVP_Mindist_Manager
{
public:
    // Built by the environment ctor.
    explicit IVP_Mindist_Manager(IVP_Environment* Environment);

    // Deletes every mindist on the ActiveMindistHead list, then the
    // InvalidMindistHead list (next link read before each delete), then clears
    // ActiveMindists.
    ~IVP_Mindist_Manager();

    // Re-entrancy guard. RecheckOvElement sets it around the universe
    // manager callback and takes a stripped-down path when it is already set.
    int32_t InListenerCallback;
    IVP_Environment* environment;

    // Head of the exact mindist list, threaded through
    // IVP_Ledge_Mindist::ManagerNext / ManagerPrev.
    IVP_Ledge_Mindist* ActiveMindistHead;

    // The ctor zeroes its three fields individually; DetachMindist removes
    // from it with the remove-and-allow-sort idiom.
    IVP_U_Vector<IVP_Ledge_Mindist> ActiveMindists;

    // Head of the invalid mindist list (same links); insert_invalid_mindist
    // pushes onto it.
    IVP_Ledge_Mindist* InvalidMindistHead;

    void RecheckOvElement(IVP_Real_Object* Object);

    void RebuildOvElement(IVP_Real_Object* Object);

    // Fully detaches a mindist (cancels its queued event,
    // unlinks it from this manager's list and both objects' synapse lists,
    // removes it from ActiveMindists). Defined in ivp_mindist_manager.cpp.
    void DetachMindist(IVP_Ledge_Mindist* Mindist);

    // Called by IVP_Ledge_Mindist::init_mindist when neither
    // object has a phantom (controller_phantom). Links the mindist in, runs the
    // first narrow-phase pass, then queues its event or hands it to
    // exact_mindist_went_invalid. Defined in ivp_mindist_manager.cpp.
    void insert_exact_mindist(IVP_Ledge_Mindist* Mindist);

    // The phantom variant. Defined in ivp_mindist_manager.cpp.
    void insert_lazy_mindist(IVP_Ledge_Mindist* Mindist);

    // Push the mindist onto InvalidMindistHead and both synapses
    // onto their objects' invalid_synapse_list_head.
    void insert_invalid_mindist(IVP_Ledge_Mindist* Mindist);

    // insert_exact_mindist's linking half without the
    // narrow-phase pass or event. Port-local name.
    void insert_exact_mindist_no_recalc(IVP_Ledge_Mindist* Mindist);

    // Unlink from the invalid list (InvalidMindistHead) and both objects'
    // invalid_synapse_list_head.
    void remove_invalid_mindist(IVP_Ledge_Mindist* Mindist);

    // The library's remove_hull_mindist: takes both synapses out of their
    // objects' hull-manager pools. `this` is not read. Callers include the
    // mindist dtor and IVP_Complex_Mindist::DeactivateToSimple.
    void remove_hull_mindist(IVP_Ledge_Mindist* Mindist);

    // The library's recalc_exact_mindist: re-solve one mindist and re-file it
    // (invalid via exact_mindist_went_invalid, or the phantoms' lazy/hull
    // scheme).
    void recalc_exact_mindist(IVP_Ledge_Mindist* Mindist);

    // recalc_exact_mindist over the exact list (next read before
    // each call). Called by Simulate_Psi.
    void recalc_all_exact_mindists();

    // The library's recalc_all_exact_wheel_mindist over
    // ActiveMindists, backwards. Called by Simulate_Psi.
    void recalc_all_exact_wheel_mindist();

    // The library's recalc_all_exact_mindists_events:
    // IVP_Ledge_Mindist::RescheduleCollisionEvent(mindist, 1, 1) over the exact list. Called
    // by IVP_Environment::simulate_psi.
    void recalc_all_exact_mindists_events();
};

// Spread hash of a collision's partner object (the record's two
// objects XORed with Object, then (h >> 8) * 0x3ff + h). Returned unmasked.
uint32_t IVP_HashCollisionPartner(IVP_Collision* Collision, IVP_Real_Object* Object);

#pragma pack(pop)
