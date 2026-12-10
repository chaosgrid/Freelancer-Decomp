// Declaration of IVP_Compact_Ledge_Generator: turns the triangles of an IVP_Object_Polygon_Tetra
// (or of a single triangle pair) into one flat IVP_Compact_Ledge.
//
// Used on the stack by IVP_SurfaceBuilder_Polygon_Convex: constructor, then prepare_compact_ledge
// (returns the byte size), the caller allocates that many bytes 16-byte aligned, then
// generate_compact_ledge fills them, then the destructor.
//
// Retail: Common.dll (Ipion physics), IVP_Compact_Ledge_Generator.

#pragma once

#include <cstdint>

#include "../ivp_collision/ivp_compact_ledge.h"
#include "../ivp_utility/ivp_u_vector.h"

class FPolygonPointHash;
class IVP_Hash;
class IVP_Poly_Point;
class IVP_Triangle;

class IVP_Compact_Ledge_Generator
{
public:
    IVP_Compact_Ledge_Generator();
    ~IVP_Compact_Ledge_Generator();

    // Numbers the points, builds the compact
    // triangles and their opposite links; returns the ledge size in bytes.
    int32_t prepare_compact_ledge(IVP_U_Vector<IVP_Triangle>* Triangles);
    // Writes header, triangles and points into
    // Buffer (prepare_compact_ledge's size, 16-byte aligned).
    void generate_compact_ledge(IVP_Compact_Ledge* Buffer);

    FPolygonPointHash* point_hash;
    IVP_U_Vector<IVP_Poly_Point> points;
    IVP_U_Vector<IVP_Compact_Triangle> c_triangles;
    int32_t n_points;
    int32_t n_edges;                                 // counted by prepare_compact_ledge, not read
    int32_t n_triangles;
    IVP_Hash* edge_hash;                             // edge pointer -> compact edge unit
    uint32_t Field_0x24;                             // zeroed by the constructor; nothing else uses it
    IVP_Compact_Ledge* compact_ledge;
    IVP_U_Vector<IVP_Triangle>* triangles;
};
