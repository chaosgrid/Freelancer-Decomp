// Declarations of IVP_Object_Polygon_Tetra and its helpers: the triangulated working copy of an
// IVP_Template_Polygon, with IVP_Triangle, IVP_Tri_Edge, IVP_Poly_Point and the 2D P_Sur_2D
// classes.
//
// Built by IVP_SurfaceBuilder_Polygon_Convex and consumed by IVP_Compact_Ledge_Generator. Fields
// that nothing in this chain reads keep a Field_0xNN name.
//
// Retail: Common.dll (Ipion physics), IVP_Object_Polygon_Tetra.

#pragma once

#include <cstddef>
#include <cstdint>

#include "../ivp_utility/ivp_math.h"

class IVP_Hash;
class IVP_Object_Polygon_Tetra;
class IVP_Template_Polygon;
class IVP_Template_Surface;
class IVP_Triangle;
class P_Sur_2D_Line;

// A point plus the owning tetra and the compact point index the ledge
// generator assigns.
class IVP_Poly_Point : public IVP_U_Point
{
public:
    IVP_Object_Polygon_Tetra* l_tetras;
    int32_t compact_index;
};

// One edge of a triangle; three of them are inline in every IVP_Triangle.
class IVP_Tri_Edge
{
public:
    IVP_Poly_Point* start_point;
    IVP_Triangle* triangle;
    IVP_Tri_Edge* next;
    IVP_Tri_Edge* prev;
    IVP_Tri_Edge* behind;        // the matching edge of the triangle behind (other side)
    IVP_Tri_Edge* opposite;      // the edge across this one
    uint32_t Field_0x18;         // zeroed by the triangle constructor; nothing in this chain reads it
    int32_t start_point_index;   // start_point->compact_index, written by make_double_triangle; nothing reads it
    uint32_t Field_0x20;         // zeroed by the triangle constructor; nothing in this chain reads it

    // The edge of triangle->other_side whose next starts at this
    // edge's start point, or null.
    IVP_Tri_Edge* other_side();
};

// The tetra's record of one surface; allocated as an array with calloc by the
// tetra constructor.
class IVP_Poly_Surface
{
public:
    uint32_t Field_0x00;              // +0x00 never written (calloc zero), never read
    IVP_Object_Polygon_Tetra* tetra;  // +0x04
    uint32_t Field_0x08;              // +0x08 never written (calloc zero), never read

    // Writes only tetra; the template surface
    // argument is not read.
    void set(IVP_Template_Surface* TemplSurface, IVP_Object_Polygon_Tetra* Tetra);
};
static_assert(sizeof(IVP_Poly_Surface) == 0xc, "IVP_Poly_Surface is 0xc bytes");

// A triangle of the tetra: its three edges, its plane and its links to the
// back side copy and the pierce partner. Deleted through its virtual destructor.
class IVP_Triangle
{
public:
    IVP_Triangle();
    virtual ~IVP_Triangle();

    IVP_Triangle* next;            // tetra triangle list
    IVP_Triangle* prev;
    IVP_Triangle* other_side;      // the reversed copy (back side)
    IVP_Triangle* pierce_partner;  // most anti-parallel front triangle
    uint8_t Field_0x14;            // set to 1 for every triangle by make_triangles (front and back), never read
    uint8_t is_back_side;          // 1 on the reversed copies
    uint8_t Pad_0x16[2];
    IVP_Poly_Surface* ivp_surface;
    IVP_Tri_Edge three_edges[3];
    IVP_U_Point tmp_hesse;         // plane of the triangle
    int32_t index;                 // position in the generator's triangle vector

    // hesse = plane(e0.start, e0.prev.start, e0.next.start), normized.
    void calc_hesse();
};

// A 2D point of one template surface (x, y in the projection plane, z
// always 0).
class P_Sur_2D_Point : public IVP_U_Point
{
public:
    // Zeroes every field, then point_num = PointNum.
    explicit P_Sur_2D_Point(int32_t PointNum);

    int32_t point_num;     // index into the tetra points
    int32_t chain_mark;    // set to 1 by mark_point_chain, which also stops on it
    P_Sur_2D_Line* line;   // the line that starts here
};

// A directed 2D line of the surface outline.
class P_Sur_2D_Line
{
public:
    P_Sur_2D_Line(P_Sur_2D_Point* StartPoint, P_Sur_2D_Point* EndPoint);

    P_Sur_2D_Line* next;
    P_Sur_2D_Line* prev;
    P_Sur_2D_Point* start_point;
    P_Sur_2D_Point* end_point;
    float delta_x;                // end - start
    float delta_y;

    // 0 when the point is not strictly left of the line, else 1 (2 is
    // unreachable, see the definition).
    int32_t point_lies_to_the_left(const P_Sur_2D_Point* Point) const;
    // The line joins A and B (either direction); B null tests A only.
    int32_t has_points(const P_Sur_2D_Point* A, const P_Sur_2D_Point* B) const;
    // Signed distance of the point (squared distance to start when the line
    // is degenerate).
    double dist_to_point(const P_Sur_2D_Point* Point) const;
    // Unnormalized signed distance.
    double hesse_dist_to_point(const P_Sur_2D_Point* Point) const;
    // The point lies strictly inside the line's extent (dominant axis).
    int32_t point_lies_in_interval(const P_Sur_2D_Point* Point) const;
    // Two collinear lines overlap.
    int32_t overlaps_with_line(const P_Sur_2D_Line* Other) const;
    // The lines cross (or overlap when parallel and collinear).
    int32_t is_crossing_line(const P_Sur_2D_Line* Other) const;
};

// One triangle of the triangulated surface, as point numbers.
class P_Sur_2D_Triangle
{
public:
    P_Sur_2D_Triangle(int32_t Point0, int32_t Point1, int32_t Point2);

    P_Sur_2D_Triangle* next;
    P_Sur_2D_Triangle* prev;
    int32_t point_nums[3];
};

// The 2D projection of one template surface.
class P_Sur_2D
{
public:
    P_Sur_2D(IVP_Object_Polygon_Tetra* Tetra, IVP_Template_Surface* OrigSurface);
    ~P_Sur_2D();

    // Builds the outline lines and points; returns an error text or null.
    const char* calc_line_representation();
    // Ear clipping of the outline into triangles; returns an error text or null.
    const char* calc_triangle_representation();

    IVP_Object_Polygon_Tetra* tetra;
    IVP_Template_Surface* orig_surface;
    P_Sur_2D_Line* lines;                   // list head
    int32_t n_lines;
    P_Sur_2D_Triangle* triangles;           // list head
    int32_t n_triangles;
    P_Sur_2D_Line** line_array;             // the line of each template line (orig_surface->n_lines entries)
    P_Sur_2D_Point** point_array;           // every point created (orig_surface->n_lines entries)

private:
    // Sets chain_mark along point -> line -> end point
    // until a marked point; returns the number of points marked.
    static int32_t mark_point_chain(P_Sur_2D_Point* Point);
    static double sum_quad_dists(const IVP_U_Point* P0, const IVP_U_Point* P1, const IVP_U_Point* P2);
};

// One node of IVP_Object_Polygon_Tetra::extra_points: an extra point followed by the next node.
struct IVP_Poly_Extra_Point_Node
{
    IVP_Poly_Point point;
    IVP_Poly_Extra_Point_Node* next;
};

// The triangulated working copy of an IVP_Template_Polygon.
class IVP_Object_Polygon_Tetra
{
public:
    explicit IVP_Object_Polygon_Tetra(IVP_Template_Polygon* Templ);
    ~IVP_Object_Polygon_Tetra();

    // One front triangle per 2D triangle of every surface, then the
    // back side copies; returns an error text or null.
    const char* make_triangles();
    void free_triangles();
    // Pairs every front triangle with the most anti-parallel one.
    void pair_pierce_triangles();

    // A triangle and its reversed copy over three points.
    static IVP_Triangle* make_double_triangle(IVP_Poly_Point* P1, IVP_Poly_Point* P2, IVP_Poly_Point* P3);

    IVP_Template_Polygon* template_polygon; // cleared by the constructor's last store, set by the caller
    uint32_t Field_0x04[5];                 // zeroed by the constructor; nothing here reads them
    IVP_Hash* edge_hash;                    // live only around make_triangles
    uint32_t Field_0x1c[5];                 // zeroed by the constructor; nothing here reads them
    IVP_Triangle* triangles;                // list head (IVP_Triangle::next / prev)
    int32_t n_triangles;
    IVP_Poly_Point* points;                 // n_points entries, allocated with calloc
    int32_t n_points;
    IVP_Poly_Surface* surfaces;             // n_surfaces entries, allocated with calloc
    int32_t n_surfaces;
    IVP_Poly_Extra_Point_Node* extra_points; // list of extra points, freed by free_triangles
    uint32_t Field_0x4c;                    // zeroed by the constructor; nothing reads it

private:
    // Links Edge with the edge already stored under the
    // point pair {A, B}, or stores Edge.
    static void link_edge(IVP_Hash* Hash, IVP_Poly_Point* A, IVP_Poly_Point* B, IVP_Tri_Edge* Edge);
    static void init_tri_edges(IVP_Triangle* Triangle);
    // Registers Edge in edge_hash under its point pair.
    void add_edge_to_hash(IVP_Tri_Edge* Edge);
};
