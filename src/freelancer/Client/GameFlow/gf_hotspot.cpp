// Hotspot: the global list of hotspots and their construction, destruction and lookup. The
// class is declared in gf_hotspot.h.
//
// Retail: freelancer.exe, Client\supt\Hotspot.cpp.

#include "GameFlow/gf_hotspot.h"

#include "GameFlow/gameflow.h"     // ClearHoveredHotspotIf (FUN_00558de0)
#include "GameFlow/room_control.h" // FRoomObject slots 10..12

#include "dacom.h"        // FDUMP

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
}

CHotspot::CHotspot()
    : m_Owner(nullptr)
    , m_Cookie(0xffffffff)
    , m_Enabled(0)
    , m_Hovered(0)
{
    // FUN_00555db0. Retail zeroes the rectangle twice.
    Pad0E[0] = 0;
    Pad0E[1] = 0;
    m_ScreenRect.m_Left = 0;
    m_ScreenRect.m_Top = 0;
    m_ScreenRect.m_Width = 0;
    m_ScreenRect.m_Height = 0;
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
    if (m_Owner == nullptr)
        return;
    if (event == HOTSPOT_EVENT_ENTER)
        m_Owner->OnHotspotEnter(m_Cookie, point);
    else if (event == HOTSPOT_EVENT_LEAVE)
        m_Owner->OnHotspotLeave(m_Cookie, point);
    else if (event == HOTSPOT_EVENT_CLICK)
        m_Owner->OnHotspotClick(m_Cookie, point);
}

bool FindHotspotAt(int const* point, CHotspot** outHotspot)
{
    // FUN_00556090.
    CHotspot* best = nullptr;
    float bestScore = 0.0f;

    for (std::list<CHotspot*>::iterator it = g_Hotspots.begin(); it != g_Hotspots.end(); ++it)
    {
        CHotspot* const hotspot = *it;
        if (!hotspot->m_Enabled)
            continue;
        if (!hotspot->m_ScreenRect.PointIsInside(point[0], point[1]))
            continue;

        // Rect::get_center on a copy of the rectangle.
        Rect const copy = hotspot->m_ScreenRect;
        int centerX = 0;
        int centerY = 0;
        copy.GetCenter(&centerX, &centerY);

        // 1.0f is DAT_005c75dc. The division is by the integer width / height on the x87 stack
        // (FIDIV), unrounded.
        double score = 1.0;
        if (copy.m_Width > 0 && copy.m_Height > 0)
        {
            double const dx = (double)(point[0] - centerX) /
                              (double)copy.m_Width;
            double const dy = (double)(point[1] - centerY) /
                              (double)copy.m_Height;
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
              0x161, hotspot, hotspot->m_Cookie);
    }
    return g_Hotspots.size() == 0;
}
