// Declaration of IVP_Template_Polygon: the IVP SDK's polygonal description of a convex object
// (points, lines, surfaces), the input of IVP_SurfaceBuilder_Polygon_Convex.
//
// Built only by the pointsoup builder in Common.dll.
//
// Retail: Common.dll (Ipion physics), IVP_Template_Polygon.

#pragma once

#include <cstdint>

#include "../ivp_collision/ivp_compact_ledge.h"

class IVP_Template_Polygon;

// One line (edge) of the template: two point indices.
struct IVP_Template_Line
{
    uint16_t p[2];
};

// One face of the template: its plane normal and the lines that bound it.
class IVP_Template_Surface
{
public:
    float normal[4];                 // plane normal (x, y, z; the fourth value is not written by the builder)
    IVP_Template_Polygon* templ;     // owning template
    int32_t n_lines;
    uint16_t* lines;                 // line indices, allocated with calloc
    char* revert_line;               // per line: 1 = walk the line forwards

    // Zeroes every field.
    IVP_Template_Surface();
    ~IVP_Template_Surface();

    // This surface's index in templ->surfaces.
    int32_t get_surface_index() const;
};

// A convex object as points, lines and surfaces.
class IVP_Template_Polygon
{
public:
    int32_t n_points;
    IVP_U_Float_Point* points;        // n_points points
    int32_t n_lines;
    IVP_Template_Line* lines;         // n_lines lines
    int32_t n_surfaces;
    IVP_Template_Surface* surfaces;   // new IVP_Template_Surface[n_surfaces]

    IVP_Template_Polygon();
    ~IVP_Template_Polygon();
};
