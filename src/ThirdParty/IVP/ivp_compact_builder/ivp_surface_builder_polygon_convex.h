// Declaration of IVP_SurfaceBuilder_Polygon_Convex: builds one IVP_Compact_Ledge from an
// IVP_Template_Polygon (through IVP_Object_Polygon_Tetra) or from a single triangle.
//
// Also declares FPolygonPointHash, the point hash shared with IVP_Compact_Ledge_Generator.
//
// Retail: Common.dll (Ipion physics), IVP_SurfaceBuilder_Polygon_Convex.

#pragma once

#include "../ivp_collision/ivp_compact_ledge.h"
#include "ivp_point_hash.h"
#include "../ivp_utility/ivp_u_vector.h"
#include "../ivp_utility/ivp_vhash.h"

class IVP_Object_Polygon_Tetra;
class IVP_Template_Polygon;
class IVP_Triangle;

// Point hash of the polygon builder and of IVP_Compact_Ledge_Generator.
// The original name of the class is not known.
class FPolygonPointHash : public IVP_VHash
{
public:
    explicit FPolygonPointHash(int Size)
        : IVP_VHash(Size)
    {
    }

    int Compare(void* Elem0, void* Elem1) override
    {
        return IVP_PointHashCompare(Elem0, Elem1);
    }

    ~FPolygonPointHash() override
    {
    }
};

// The triangle argument of the second constructor: points holds three
// points; the two values before it are not read there (the single-triangle
// path passes {0, 2, points}).
struct IVP_Template_Triangle_Points
{
    int32_t Field_0x00;            // 0 at the only caller; not read by the constructor
    int32_t Field_0x04;            // 2 at the only caller; not read by the constructor
    IVP_U_Float_Point* points;
};

// Builds one compact ledge; used on the stack by convert_template_to_ledge and
// convert_triangle_to_ledge.
class IVP_SurfaceBuilder_Polygon_Convex
{
public:
    explicit IVP_SurfaceBuilder_Polygon_Convex(IVP_Template_Polygon* Templ);
    explicit IVP_SurfaceBuilder_Polygon_Convex(IVP_Template_Triangle_Points* Triangle);
    ~IVP_SurfaceBuilder_Polygon_Convex();

    // A null template gives null.
    static IVP_Compact_Ledge* convert_template_to_ledge(IVP_Template_Polygon* Templ);
    // A null triangle gives null.
    static IVP_Compact_Ledge* convert_triangle_to_ledge(IVP_Template_Triangle_Points* Triangle);

    IVP_Object_Polygon_Tetra* tetras;
    IVP_Compact_Ledge* c_ledge;         // 16-byte aligned block from ivp_malloc_aligned
    FPolygonPointHash* point_hash;      // the deduplicated triangle points (second constructor)

private:
    void init_surface_manager_polygon();
    // Appends every front triangle (is_back_side == 0).
    void add_triangles_to_vector(IVP_U_Vector<IVP_Triangle>* Triangles);
};
