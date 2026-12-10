// Declaration of IVP_SurfaceBuilder_Pointsoup: builds the convex hull of a point cloud as one
// IVP_Compact_Ledge.
//
// Path: deduplicated points -> qhull (vendored, src/ThirdParty/qhull) -> one IVP_SurMan_PS_Plane per facet
// -> IVP_Template_Polygon -> IVP_SurfaceBuilder_Polygon_Convex (IVP_Object_Polygon_Tetra +
// IVP_Compact_Ledge_Generator). Exactly three points take the single-triangle path instead.
//
// Retail: Common.dll (Ipion physics), IVP_SurfaceBuilder_Pointsoup.

// The returned ledge is a 16-byte aligned block (ivp_malloc_aligned); the caller releases it with
// ivp_free_aligned.

#pragma once

#include <cstdint>

#include "../ivp_collision/ivp_compact_ledge.h"
#include "../ivp_utility/ivp_u_vector.h"

class IVP_Template_Polygon;

// One qhull facet.
class IVP_SurMan_PS_Plane
{
public:
    IVP_SurMan_PS_Plane()
    {
    }

    float hesse[4];                            // facet normal (x, y, z written; the fourth value never)
    IVP_U_Vector<IVP_U_Float_Point> points;    // the facet's points, qhull vertex order

    // Twice the signed area against the normal, summed as floats.
    float get_area_size() const;
    // Sum of the squared edge lengths (x87, returned unrounded).
    double get_qlen_of_all_edges() const;
};

class IVP_SurfaceBuilder_Pointsoup
{
public:
    static IVP_Compact_Ledge* convert_pointsoup_to_compact_ledge(IVP_U_Vector<IVP_U_Float_Point>* Points);

    // Called from PhySys::Shutdown: frees the single-triangle template ledge
    // GPointsoupTriangleTemplate when set and clears it.
    static void Cleanup();

private:
    static IVP_Compact_Ledge* convert_pointsoup_to_compact_ledge_internal(IVP_U_Vector<IVP_U_Float_Point>* Points);
    static IVP_Compact_Ledge* single_tri_to_compact_ledge(const IVP_U_Float_Point* P0, const IVP_U_Float_Point* P1,
        const IVP_U_Float_Point* P2);
    static IVP_Compact_Ledge* try_to_build_convex_ledge_from_qhull_result(IVP_U_Vector<IVP_U_Float_Point>* Points,
        int32_t* Retry, char* Excluded, char* Used);
    static IVP_Template_Polygon* planes_to_template(IVP_U_Vector<IVP_U_Float_Point>* Points,
        IVP_U_Vector<IVP_SurMan_PS_Plane>* Planes);
    static int32_t point_index(const IVP_U_Float_Point* Array, int32_t Count, const IVP_U_Float_Point* Point);
    static int32_t line_index(const void* Lines, int32_t Count, int32_t A, int32_t B, uint8_t* Revert);
};

// The single-triangle template ledge, built lazily by
// single_tri_to_compact_ledge and released by Cleanup().
extern IVP_Compact_Ledge* GPointsoupTriangleTemplate;

// Convex hull of a set of ledges (the original name is not known): Ledges
// holds the input ledges, Result the hull ledge. Only user:
// IVP_SurfaceBuilder_Ledge_Soup's options[0] step.
class FLedgeConvexHullBuilder
{
public:
    // Ledges starts empty with room for 0x80 entries; Result is left
    // uninitialised, as in the original (BuildHull writes it before use).
    FLedgeConvexHullBuilder();

    // BuildHull(); if (Result) MarkVirtualFeatures(); return Result.
    IVP_Compact_Ledge* Build();

    IVP_U_Vector<IVP_Compact_Ledge> Ledges;
    IVP_Compact_Ledge* Result;

private:
    // Unique points of every input ledge -> convert_pointsoup_to_compact_ledge.
    void BuildHull();

    // Flags hull triangles / edges that do not exist in the input ledges
    // (bit 31 of TriInfo / of the edge data).
    void MarkVirtualFeatures();
};
