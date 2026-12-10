// The stateless per-triangle and per-tree geometry helpers of the compact ledge code (Ipion
// IVP_Compact_Ledge_Solver, IVP_CLS).
//
// Every function takes the raw IVP_Compact_Ledge*; there is no {ledge, matrix} wrapper. All of them are defined in
// ivp_compact_ledge_solver.cpp.
//
// Retail: Common.dll (Ipion physics), IVP_Compact_Ledge_Solver.

#pragma once

#include "ivp_compact_ledge.h"
#include "../ivp_utility/ivp_math.h"
#include "../ivp_physics/ivp_surface_manager.h"

class IVP_Compact_Surface;
class IVP_Compact_Ledgetree_Node;
struct IVP_Cache_Ledge_Point; // ivp_mindist_minimize.h
class IVP_KK_Input;           // below
struct IVP_Unscaled_KK_Result; // below

// Output of calc_unscaled_qr_vals_F_space: four floats.
// Checks[i] is the unscaled barycentric weight of the vertex OPPOSITE the i-th edge counted
// from the edge passed in (i = 0: that edge, 1: its next, 2: next of next); a point lies
// over the triangle when all three are > 0. Det = |a|^2 |b|^2 - (a.b)^2, the common scale.
struct IVP_Unscaled_QR_Result
{
    float Checks[3];
    float Det;
};

// Output of calc_unscaled_s_val_K_space: the projection of a point onto an
// edge, unscaled. Checks[0] = (P1-P0).(p-P0), Checks[1] = (P1-P0).(P1-p); the projection
// lies on the edge when both are >= 0.
struct IVP_Unscaled_S_Result
{
    float Checks[2];
};

class IVP_Compact_Ledge_Solver
{
public:
    // Unnormalised triangle normal
    // (P(next) - P(edge)) x (P(prev) - P(edge)) in the ledge's object space; writes x, y, z.
    static void calc_hesse_vec_object_not_normized(const IVP_Compact_Edge* Edge, const IVP_Compact_Ledge* Ledge,
                                                   IVP_U_Point* OutNormal);

    // Unscaled barycentric weights of a point (object space of Ledge)
    // against the triangle that owns Edge.
    static void calc_unscaled_qr_vals_F_space(const IVP_Compact_Ledge* Ledge, const IVP_Compact_Edge* Edge,
                                              const IVP_U_Point* Point, IVP_Unscaled_QR_Result* OutResult);

    static void calc_unscaled_s_val_K_space(const IVP_Compact_Ledge* Ledge, const IVP_Compact_Edge* Edge,
                                            const IVP_U_Point* Point, IVP_Unscaled_S_Result* OutResult);

    // Squared distance of Point from the edge's line; returned on the
    // x87 stack (double here).
    static double quad_dist_edge_to_point_K_space(const IVP_Compact_Ledge* Ledge, const IVP_Compact_Edge* Edge,
                                                  const IVP_U_Point* Point);

    // Squared distance of Point from the triangle (face, edges or
    // vertices); returned on the x87 stack (double here).
    static double calc_qlen_PF_F_space(const IVP_Compact_Ledge* Ledge, const IVP_Compact_Triangle* Triangle,
                                       const IVP_U_Point* Point);

    // Appends every terminal ledge below Node, left subtree first.
    static void get_all_ledges(const IVP_Compact_Ledgetree_Node* Node, IVP_SurfaceManager_OutList* OutLedges);

    // get_all_ledges from the surface's ledge-tree root.
    static void get_all_ledges(const IVP_Compact_Surface* Surface, IVP_SurfaceManager_OutList* OutLedges);

    // ---- helpers of IVP_Mindist_Minimize_Solver ----
    // The start point of P (in CacheP's ledge) carried to world space
    // by CacheP's cache object matrix and back into CacheOther's object space.
    static void calc_pos_other_space(const IVP_Compact_Edge* P, const IVP_Cache_Ledge_Point* CacheP,
                                     const IVP_Cache_Ledge_Point* CacheOther, IVP_U_Point* OutPos);

    // Squared distance of Point from the start vertex of Edge;
    // returned on the x87 stack (double here).
    static double quad_dist_edge_start_to_point(const IVP_Compact_Ledge* Ledge, const IVP_Compact_Edge* Edge,
                                                const IVP_U_Point* Point);

    // Squared distance of Point from the edge SEGMENT (line inside
    // the s-range, else the nearer end vertex); double.
    static double calc_qlen_PK_K_space(const IVP_U_Point* Point, const IVP_Compact_Ledge* Ledge,
                                       const IVP_Compact_Edge* Edge);

    // Squared distance between the edge SEGMENTS K (CacheK's ledge) and L (CacheL's ledge),
    // routed by the KK values.
    static double calc_qlen_KK(const IVP_Compact_Edge* K, const IVP_Compact_Edge* L,
                               const IVP_Cache_Ledge_Point* CacheK, const IVP_Cache_Ledge_Point* CacheL);

    // The start point of Edge (Cache's ledge) in world space, through the cache object's
    // matrix.
    static void give_world_coords_AT(const IVP_Compact_Edge* Edge, const IVP_Cache_Ledge_Point* Cache,
                                     IVP_U_Point* OutWorld);

    // A direction of CacheIn's object space rotated into CacheOther's
    // object space (world rotation of CacheIn, then the transposed rotation of CacheOther).
    static void transform_vec_other_space(const IVP_U_Point* Vec, const IVP_Cache_Ledge_Point* CacheIn,
                                          const IVP_Cache_Ledge_Point* CacheOther, IVP_U_Point* OutVec);

    // A point of CacheIn's object space carried into CacheOther's object
    // space; the same arithmetic as calc_pos_other_space, but takes the point itself.
    static void transform_pos_other_space(const IVP_U_Float_Point* Pos, const IVP_Cache_Ledge_Point* CacheIn,
                                          const IVP_Cache_Ledge_Point* CacheOther, IVP_U_Point* OutPos);

    // The normalised Hesse plane (x, y, z, hesse) of Edge's triangle in
    // Ledge's object space, through start(Edge), start(prev Edge), start(next Edge).
    static void calc_hesse_object(const IVP_Compact_Edge* Edge, const IVP_Compact_Ledge* Ledge, IVP_U_Point* OutHesse);

    // The unscaled edge / edge parameters. Returns 1 from
    // the analytic branch, 0 from the sampled one (near-parallel edges).
    static int32_t calc_unscaled_KK_vals(const IVP_KK_Input* In, IVP_Unscaled_KK_Result* OutResult);
};

// Output of calc_unscaled_KK_vals, 4 floats. checks_K: where the closest point
// lies on K (both > 0: inside the segment), checks_L likewise on L. The sampled branch
// stores (t, 1 - t) for the sampled side and calc_unscaled_s_val_K_space for the other.
struct IVP_Unscaled_KK_Result
{
    float checks_K[2];
    float checks_L[2];
};

// IVP_KK_Input: the edge / edge input of calc_unscaled_KK_vals and calc_quad_distance_edge_edge,
// built on the caller's stack. Everything is expressed in L's object space (CacheL). Library
// (Ipion) names.
class IVP_KK_Input
{
public:
    const IVP_U_Float_Point* L_Los[2];     // start points of L and next(L)
    IVP_U_Point K_Los[2];                  // start points of K and next(K), in L space
    IVP_U_Point K_vec_Los;                 // float(K1 - K0) rotated into L space (transform_vec_other_space)
    IVP_U_Point L_vec_Los;                 // float(L1 - L0)
    const IVP_Compact_Edge* K;
    const IVP_Compact_Edge* L;
    const IVP_Cache_Ledge_Point* cache_K;
    const IVP_Cache_Ledge_Point* cache_L;
    IVP_U_Point cross_KL_Los;              // K_vec_Los x L_vec_Los

    IVP_KK_Input(const IVP_Compact_Edge* KIn, const IVP_Compact_Edge* LIn, const IVP_Cache_Ledge_Point* CacheKIn,
                 const IVP_Cache_Ledge_Point* CacheLIn);

    // Squared distance between the two edge LINES; near-parallel lines fall back to K's start
    // point against the segment L.
    double calc_quad_distance_edge_edge() const;
};
