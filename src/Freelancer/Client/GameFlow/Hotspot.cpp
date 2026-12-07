// Hotspot: the global list of hotspots and their construction, destruction and lookup. The
// class is declared in Hotspot.h.
//
// Retail: freelancer.exe, Client\supt\Hotspot.cpp.

#include "Hotspot.h"

#include "GF.h"     // ClearHoveredHotspotIf (FUN_00558de0)
#include "RoomControl.h" // FRoomObject slots 10..12

#include "DACOM/DACOM.h"        // FDUMP

// Helpers local to this file.
namespace
{
    char const g_HotspotCpp[] = "E:\\FL\\Scratch\\Source\\Client\\supt\\Hotspot.cpp";

    // DAT_006799a4 -- LAB_00555d00 (static initializer) stores .rdata DAT_005e1210 (0.6f) here;
    // nothing in the PE reads it.
    float g_Hotspot6799A4 = 0.6f;

    // DAT_00679998 / DAT_0067999c / DAT_006799a0 -- LAB_00555d10 builds the empty list and
    // registers LAB_00555d50 with atexit, which frees every node (not the hotspots) and the
    // head. The std::list's own construction and destruction are that pair.
    std::list<CHotspot*> g_Hotspots;
} // namespace

CHotspot::CHotspot()
    : Owner(nullptr)
    , Cookie(0xffffffff)
    , Enabled(0)
    , Hovered(0)
{
    // FUN_00555db0. Retail zeroes the rectangle twice.
    ScreenRect.Left = 0;
    ScreenRect.Top = 0;
    ScreenRect.RectWidth = 0;
    ScreenRect.RectHeight = 0;
    g_Hotspots.push_back(this);
}

CHotspot::~CHotspot()
{
    // FUN_00555ea0: the tracker lets go of this hotspot first (FUN_00558de0).
    ClearHoveredHotspotIf(this);

    // The first node holding this leaves the list.
    for (std::list<CHotspot*>::iterator it = g_Hotspots.begin(); it != g_Hotspots.end(); ++it)
    {
        if (*it == this)
        {
            g_Hotspots.erase(it);
            break;
        }
    }
}

void CHotspot::SendEvent(int event, int const* point)
{
    // FUN_00555f00.
    if (Owner == nullptr)
        return;
    if (event == HOTSPOT_EVENT_ENTER)
        Owner->OnHotspotEnter(Cookie, point);
    else if (event == HOTSPOT_EVENT_LEAVE)
        Owner->OnHotspotLeave(Cookie, point);
    else if (event == HOTSPOT_EVENT_CLICK)
        Owner->OnHotspotClick(Cookie, point);
}

bool FindHotspotAt(int const* point, CHotspot** outHotspot)
{
    // FUN_00556090.
    CHotspot* best = nullptr;
    float bestScore = 0.0f;

    for (std::list<CHotspot*>::iterator it = g_Hotspots.begin(); it != g_Hotspots.end(); ++it)
    {
        CHotspot* const hotspot = *it;
        if (!hotspot->Enabled)
            continue;
        if (!hotspot->ScreenRect.PointIsInside(point[0], point[1]))
            continue;

        // Rect::get_center on a copy of the rectangle.
        Rect const copy = hotspot->ScreenRect;
        int centerX = 0;
        int centerY = 0;
        copy.GetCenter(&centerX, &centerY);

        // 1.0f is DAT_005c75dc. The division is by the integer width / height on the x87 stack
        // (FIDIV), unrounded.
        double score = 1.0;
        if (copy.RectWidth > 0 && copy.RectHeight > 0)
        {
            double const dx = (double)(point[0] - centerX) /
                              (double)copy.RectWidth;
            double const dy = (double)(point[1] - centerY) /
                              (double)copy.RectHeight;
            score = dy * dy + dx * dx;
        }

        // The unrounded score against the stored float: taken only when strictly less (not on
        // equal, not on a NaN).
        if (best == nullptr || score < (double)bestScore)
        {
            bestScore = (float)score;
            best = hotspot;
        }
    }

    if (best != nullptr)
    {
        *outHotspot = best;
        return true;
    }
    *outHotspot = nullptr;
    return false;
}

bool ReportLeakedHotspots()
{
    // FUN_00556200.
    for (std::list<CHotspot*>::iterator it = g_Hotspots.begin(); it != g_Hotspots.end(); ++it)
    {
        CHotspot* const hotspot = *it;
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: hotspot = %p id = %d not freed\n", g_HotspotCpp,
              0x161, hotspot, hotspot->Cookie);
    }
    return g_Hotspots.size() == 0;
}
