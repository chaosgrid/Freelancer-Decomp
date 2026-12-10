// Declarations of the closest-feature walk of an exact mindist (Ipion ivp_mindist_minimize):
// IVP_Mindist_Minimize_Solver and the per-side IVP_Cache_Ledge_Point.
//
// The solver is built on the stack by IVP_Ledge_Mindist::DispatchNarrowPhaseSolve
// (P_Finish_Counter = 0x14) and IVP_Ledge_Mindist::recalc_mindist (P_Finish_Counter = 0), which
// call mms_function_table[status0][status1] with it, status0 / status1 being the sorted
// synapses' EIVP_Synapse_Type.
//
// Return codes (IVP_MRC_TYPE): the callers clear StateFlags 0x4000 / 0x8000 on OK, call
// proove_polypoly on BACKSIDE, and hit the library's CORE trap on anything other than
// OK / ENDLESS_LOOP / BACKSIDE.
//
// Retail: Common.dll (Ipion physics), IVP_Mindist_Minimize_Solver.

#pragma once

#include <cstdint>

#include "../ivp_utility/ivp_math.h"

class IVP_Ledge_Mindist;
class IVP_Real_Object;
class IVP_Compact_Edge;
class IVP_Compact_Ledge;
class IVP_Synapse_Real;
struct IVP_U_Float_Point;
struct IVP_NarrowPhaseCacheSlot; // the library's IVP_Cache_Object, ivp_real_object.h
class IVP_KK_Input;              // ivp_compact_ledge_solver.h
struct IVP_Unscaled_KK_Result;   // ivp_compact_ledge_solver.h

enum IVP_MRC_TYPE : int32_t
{
    IVP_MRC_UNINITIALIZED = 0,
    IVP_MRC_OK = 1,                 // the caller clears StateFlags 0x4000 / 0x8000
    IVP_MRC_ENDLESS_LOOP = 2,       // check_loop_hash hit
    IVP_MRC_BACKSIDE = 3,           // caller runs proove_polypoly
    IVP_MRC_ALREADY_CALCULATED = 4, // same sim step
    IVP_MRC_ILLEGAL = 5             // minimize_illegal
};

// The synapse status a converged backside walk leaves behind; proove_polypoly
// looks for it.
constexpr int16_t IVP_ST_BACKSIDE = 5;

struct IVP_Synapse_Friction; // ivp_mindist.h

// Per-side view of a polygon ledge, built on the handler's stack.
struct IVP_Cache_Ledge_Point
{
    const IVP_U_Float_Point* compact_poly_points; // ledge + ledge->CPointOffset
    const IVP_Compact_Ledge* compact_ledge;
    IVP_NarrowPhaseCacheSlot* cache_object;       // object->ResolveNarrowPhaseCacheSlot()
    IVP_Real_Object* object;                      // synapse->l_obj
    union
    {
        IVP_Synapse_Real* synapse;                // the side's synapse in the mindist
        // IVP_Contact_Point::UpdateContactFrame stores the contact record's
        // friction synapse node here; no leaf reads it.
        IVP_Synapse_Friction* friction_synapse;
    };
};

// The ball side of minimize_B_POLY.
struct IVP_Cache_Ball
{
    IVP_NarrowPhaseCacheSlot* cache_object;
    IVP_Real_Object* object;                // mindist->synapse[0].l_obj
    IVP_Synapse_Real* synapse;              // &mindist->synapse[0]
};

// The closest-feature walk of one exact mindist.
class IVP_Mindist_Minimize_Solver
{
public:
    // One loop_hash record: the two keys check_loop_hash stores, larger first.
    struct FLoopHashEntry
    {
        int32_t Key0;
        int32_t Key1;
    };

    IVP_Ledge_Mindist* mindist;
    int32_t P_Finish_Counter;        // decremented by each walk step; below zero the loop hash is consulted
    // The polygon-space point of the point side, recorded by a walk that
    // converged on the back side of the triangle; proove_polypoly walks the
    // pierce chain toward it. Port name.
    IVP_U_Point BacksidePosition;
    FLoopHashEntry loop_hash[0x100];
    int32_t loop_hash_size;

    // 4 x 4 handlers indexed [status0][status1], filled by
    // init_mms_function_table, which the environment constructor calls.
    static IVP_MRC_TYPE (*mms_function_table[4][4])(IVP_Mindist_Minimize_Solver* Solver);
    static void init_mms_function_table();

    // ---- table handlers ----
    static IVP_MRC_TYPE minimize_default_poly_poly(IVP_Mindist_Minimize_Solver* Solver);
    static IVP_MRC_TYPE minimize_B_POLY(IVP_Mindist_Minimize_Solver* Solver);
    static IVP_MRC_TYPE minimize_swapped_B_POLY(IVP_Mindist_Minimize_Solver* Solver);
    static IVP_MRC_TYPE minimize_swapped_poly_poly(IVP_Mindist_Minimize_Solver* Solver);
    static IVP_MRC_TYPE minimize_BB(IVP_Mindist_Minimize_Solver* Solver);
    static IVP_MRC_TYPE minimize_illegal(IVP_Mindist_Minimize_Solver* Solver);

    int32_t check_loop_hash(int32_t Status0, const IVP_Compact_Edge* Edge0, int32_t Status1, const IVP_Compact_Edge* Edge1);

    // After a BACKSIDE result, move the backside synapse to the triangle its
    // pierce chain reaches.
    void proove_polypoly();

    // Edges are passed non-const: the walks store them into the synapses
    // (IVP_Synapse_Real::edge).

    // ---- point / edge / triangle ----
    IVP_MRC_TYPE p_minimize_PF(IVP_Compact_Edge* P, IVP_Compact_Edge* F,
                               IVP_Cache_Ledge_Point* CacheP, IVP_Cache_Ledge_Point* CacheF);
    // P projects inside F; walk P's vertex fan.
    IVP_MRC_TYPE p_minimize_Leave_PF(IVP_Compact_Edge* P, const IVP_U_Point* PosPInFSpace, IVP_Compact_Edge* F,
                                     IVP_Cache_Ledge_Point* CacheP, IVP_Cache_Ledge_Point* CacheF);
    IVP_MRC_TYPE p_minimize_PK(IVP_Compact_Edge* P, IVP_Compact_Edge* K,
                               IVP_Cache_Ledge_Point* CacheP, IVP_Cache_Ledge_Point* CacheK);

    IVP_MRC_TYPE p_minimize_PP(IVP_Compact_Edge* P0, IVP_Compact_Edge* P1,
                               IVP_Cache_Ledge_Point* Cache0, IVP_Cache_Ledge_Point* Cache1);
    // P projects onto the inside of edge K.
    IVP_MRC_TYPE p_minimize_Leave_PK(IVP_Compact_Edge* P, IVP_Compact_Edge* K,
                                     IVP_Cache_Ledge_Point* CacheP, IVP_Cache_Ledge_Point* CacheK);

    IVP_MRC_TYPE p_minimize_KK(IVP_Compact_Edge* K, IVP_Compact_Edge* L,
                               IVP_Cache_Ledge_Point* CacheK, IVP_Cache_Ledge_Point* CacheL);
    // The closest points lie inside both edges.
    IVP_MRC_TYPE p_minimize_Leave_KK(IVP_Compact_Edge* K, IVP_Compact_Edge* L, const IVP_KK_Input* KKInput,
                                     const IVP_Unscaled_KK_Result* Result, IVP_Cache_Ledge_Point* CacheK,
                                     IVP_Cache_Ledge_Point* CacheL);

    // Exhaustive feature search between two triangles.
    IVP_MRC_TYPE p_minimize_FF(IVP_Compact_Edge* F0, IVP_Compact_Edge* F1,
                               IVP_Cache_Ledge_Point* Cache0, IVP_Cache_Ledge_Point* Cache1);

    // ---- ball against point / edge / triangle ----
    IVP_MRC_TYPE p_minimize_BP(IVP_Cache_Ball* Ball, IVP_Compact_Edge* P, IVP_Cache_Ledge_Point* CacheP);
    IVP_MRC_TYPE p_minimize_BK(IVP_Cache_Ball* Ball, IVP_Compact_Edge* K, IVP_Cache_Ledge_Point* CacheK);
    // The ball centre projects onto the inside of edge K.
    IVP_MRC_TYPE p_minimize_Leave_BK(IVP_Cache_Ball* Ball, IVP_Compact_Edge* K, IVP_Cache_Ledge_Point* CacheK);
    IVP_MRC_TYPE p_minimize_BF(IVP_Cache_Ball* Ball, IVP_Compact_Edge* F, IVP_Cache_Ledge_Point* CacheF);
};
