// Implementation of IVP_Template_Polygon and IVP_Template_Surface (ivp_template_polygon.h):
// construction, destruction and the surface index lookup.
//
// Retail: Common.dll (Ipion physics), IVP_Template_Polygon.

#include "ivp_template_polygon.h"

#include <cstdlib>
#include <new>

// Every field zeroed.
// Retail: 0x0636d940
IVP_Template_Polygon::IVP_Template_Polygon()
    : n_points(0)
    , points(nullptr)
    , n_lines(0)
    , lines(nullptr)
    , n_surfaces(0)
    , surfaces(nullptr)
{
}

// Frees lines, points and the surfaces array (delete[]) and clears each pointer.
// Retail: 0x0636d960
IVP_Template_Polygon::~IVP_Template_Polygon()
{
    ::operator delete(lines);
    lines = nullptr;
    ::operator delete(points);
    points = nullptr;
    if (surfaces != nullptr)
    {
        delete[] surfaces;
    }
    surfaces = nullptr;
}

// 8 zero dwords.
// Retail: 0x0636d9c0
IVP_Template_Surface::IVP_Template_Surface()
    : templ(nullptr)
    , n_lines(0)
    , lines(nullptr)
    , revert_line(nullptr)
{
    normal[0] = 0.0f;
    normal[1] = 0.0f;
    normal[2] = 0.0f;
    normal[3] = 0.0f;
}

// Frees lines (with free(), it comes from calloc) and revert_line and clears
// both pointers.
// Retail: 0x0636d9e0
IVP_Template_Surface::~IVP_Template_Surface()
{
    if (lines != nullptr)
    {
        free(lines);
        lines = nullptr;
    }
    ::operator delete(revert_line);
    revert_line = nullptr;
}

// This surface's index in templ->surfaces.
// Retail: 0x0636da10
int32_t IVP_Template_Surface::get_surface_index() const
{
    return static_cast<int32_t>(this - templ->surfaces);
}
