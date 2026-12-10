// Widescreen support: helpers that widen the camera frustums when the surface is wider than 4:3.
//
// Retail ships 4:3 only; every camera keeps its horizontal half-angle fixed while the viewport
// aspect changes, so a wider surface loses picture at the top and bottom ("Vert-"). The port's
// cameras go "Hor+": the stored horizontal half-angle (HalfFovXDeg on the space camera,
// m_HalfFovXDeg on the room camera) keeps meaning the angle on a 4:3 surface of the same height, and a
// camera spanning the full surface width widens its frustum by the factor below. The vertical
// angle and the Win3D interface stay as on 4:3 and the HUD corner windows are drawn out to the
// edges (WidescreenHUDShiftScope.h). See docs/deviations.md (WIDESCREEN).
//
// Port-only: widescreen resolutions and Hor+ cameras; retail is 4:3 only.

#pragma once

// The options page lists only 4:3 modes in the original (FindVideoMode tests width * 3 ==
// height * 4).

#include "RenderMgr.h"

#include <windows.h>
#include <string.h>

// The Hor+ factor for a viewport viewportWidth pixels wide: the surface aspect over 4:3 when the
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

struct PrefVideoMode;

// Port-only replacement for the five fixed resolutions Create writes (800x600, 1024x768,
// 1152x864, 1280x960 and 1600x1200 at 16 bpp, copied to entries 5..9 at 32 bpp). The port
// lists, in this order:
//   1. every device resolution of at least 800x600 whose aspect ratio is within
//      PREF_DESKTOP_ASPECT_TOLERANCE of the desktop's, ascending, including those above the
//      desktop size; none when the desktop size is unknown or the desktop is narrower than 4:3;
//   2. those of the original's five that are not in group 1;
//   3. the resolution the game runs in, when it is in neither group, so that the page can show
//      it and switch back to it.
// At most PREF_VIDEO_RESOLUTION_COUNT resolutions; group 1 loses its smallest ones first, and
// groups 2 and 3 are formed against what group 1 keeps, so a resolution cut from group 1 that
// belongs to group 2 or 3 is listed there; the running mode is always listed.
// Entries 0..PREF_VIDEO_RESOLUTION_COUNT-1 hold the list at 16 bpp, the next
// PREF_VIDEO_RESOLUTION_COUNT entries the same list at 32 bpp, as in the original's table. The
// original keeps both halves when 32-bit modes are possible; the port then removes the 16-bit
// entries except the running mode's own. ProbeModes drops what the device does not report.
// Unused entries get width -1, which FindVideoMode never matches.
void BuildWidescreenModeTable(PrefVideoMode* modes);
