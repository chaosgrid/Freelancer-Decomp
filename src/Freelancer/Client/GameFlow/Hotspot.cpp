// Hotspot: the global list of hotspots and their construction, destruction and lookup. The
// class is declared in Hotspot.h.
//
// Retail: freelancer.exe, Client\supt\Hotspot.cpp.

#include "Hotspot.h"

#include "GF.h"
#include "RoomControl.h"

#include "DACOM/DACOM.h"

// Helpers local to this file.
namespace
{
    char const g_HotspotCpp[] = "E:\\FL\\Scratch\\Source\\Client\\supt\\Hotspot.cpp";

    // Set to 0.6 at start-up; nothing reads it.
    float g_Hotspot6799A4 = 0.6f;

    // The global hotspot list. Its destruction frees the nodes, not the hotspots.
    std::list<CHotspot*> g_Hotspots;
} // namespace

// Retail: 0x00555db0
CHotspot::CHotspot()
    : Owner(nullptr)
    , Cookie(0xffffffff)
    , Enabled(0)
    , Hovered(0)
{
    ScreenRect.Left = 0;
    ScreenRect.Top = 0;
    ScreenRect.RectWidth = 0;
    ScreenRect.RectHeight = 0;
    g_Hotspots.push_back(this);
}

// Retail: 0x00555ea0
CHotspot::~CHotspot()
{
    // The tracker lets go of this hotspot first.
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

// Retail: 0x00555f00
void CHotspot::SendEvent(int event, int const* point)
{
    if (Owner == nullptr)
        return;
    if (event == HOTSPOT_EVENT_ENTER)
        Owner->OnHotspotEnter(Cookie, point);
    else if (event == HOTSPOT_EVENT_LEAVE)
        Owner->OnHotspotLeave(Cookie, point);
    else if (event == HOTSPOT_EVENT_CLICK)
        Owner->OnHotspotClick(Cookie, point);
}

// Retail: 0x00556090
bool FindHotspotAt(int const* point, CHotspot** outHotspot)
{
    CHotspot* best = nullptr;
    float bestScore = 0.0f;

    for (std::list<CHotspot*>::iterator it = g_Hotspots.begin(); it != g_Hotspots.end(); ++it)
    {
        CHotspot* const hotspot = *it;
        if (!hotspot->Enabled)
            continue;
        if (!hotspot->ScreenRect.PointIsInside(point[0], point[1]))
            continue;

        // The centre of a copy of the rectangle.
        Rect const copy = hotspot->ScreenRect;
        int centerX = 0;
        int centerY = 0;
        copy.GetCenter(&centerX, &centerY);

        // The division by the integer width and height stays in double, unrounded.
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

// Retail: 0x00556200
bool ReportLeakedHotspots()
{
    for (std::list<CHotspot*>::iterator it = g_Hotspots.begin(); it != g_Hotspots.end(); ++it)
    {
        CHotspot* const hotspot = *it;
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: hotspot = %p id = %d not freed\n", g_HotspotCpp,
              0x161, hotspot, hotspot->Cookie);
    }
    return g_Hotspots.size() == 0;
}
