// Widescreen support: helpers that widen the camera frustums when the surface is wider than 4:3.
//
// Retail ships 4:3 only; every camera keeps its horizontal half-angle fixed while the viewport
// aspect changes, so a wider surface loses picture at the top and bottom ("Vert-"). The port's
// cameras go "Hor+": the stored horizontal half-angle (+0x98 on the space camera,
// +0x14 on the room camera) keeps meaning the angle on a 4:3 surface of the same height, and a
// camera spanning the full surface width widens its frustum by the factor below. The vertical
// angle and the Win3D interface stay as on 4:3 and the HUD corner windows are drawn out to the
// edges (WidescreenHUDShiftScope.h). See docs/deviations.md (WIDESCREEN).
//
// Port-only: widescreen resolutions and Hor+ cameras; retail is 4:3 only.

#pragma once

// The options page lists only 4:3 modes in retail (FUN_004af120 tests Width * 3 == Height * 4).

#include "RenderMgr.h"

#include <windows.h>
#include <string.h>

// The Hor+ factor for a viewport ViewportWidth pixels wide: the surface aspect over 4:3 when the
// viewport spans the full surface width and the surface is wider than 4:3, otherwise 1. A
// letterboxed viewport keeps the full width, so the bars crop height and never change the
// horizontal angle; a sub-viewport (HUD target view, comm window, nav map) keeps retail's maths.
inline double WidescreenHorPlusScale(long long viewportWidth)
{
    long long const surfaceWidth = (long long)g_RenderSurfaceWidth;
    long long const surfaceHeight = (long long)g_RenderSurfaceHeight;
    if (surfaceHeight <= 0 || viewportWidth != surfaceWidth)
        return 1.0;
    if (surfaceWidth * 3 <= surfaceHeight * 4)
        return 1.0;
    return ((double)surfaceWidth * 3.0) / ((double)surfaceHeight * 4.0);
}

// The surface width a 4:3 screen of the same height would have: the full surface width divided
// by its Hor+ factor. For code that relates a 4:3 angle to a pixel width.
inline double WidescreenEquivalentSurfaceWidth()
{
    double const surfaceWidth = static_cast<double>(g_RenderSurfaceWidth);
    return surfaceWidth / WidescreenHorPlusScale((long long)g_RenderSurfaceWidth);
}

// The desktop mode as the registry holds it (not the mode the game may have switched to).
inline bool WidescreenGetDesktopSize(int* outWidth, int* outHeight)
{
    DEVMODEA desktop;
    memset(&desktop, 0, sizeof(desktop));
    desktop.dmSize = sizeof(desktop);
    if (!EnumDisplaySettingsA(nullptr, ENUM_REGISTRY_SETTINGS, &desktop))
        return false;
    if (desktop.dmPelsWidth == 0 || desktop.dmPelsHeight == 0)
        return false;
    *outWidth = (int)desktop.dmPelsWidth;
    *outHeight = (int)desktop.dmPelsHeight;
    return true;
}
