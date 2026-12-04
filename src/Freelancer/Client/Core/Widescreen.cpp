// Port-only: the options page's resolution list, built from the device's modes and the
// desktop's shape. Declared in Widescreen.h.
//
// Port-only: retail writes five fixed 4:3 resolutions (0x004a982f..0x004a98bc).

#include "Widescreen.h"
#include "Globals.h"                // g_Display
#include "NeuroNet/NNPreferences.h" // PrefVideoMode, PipelineDisplayMode
#include "Render/PixelFormat.h"     // PixelFormatFromD3D (FUN_005b7010)

#include "DALib/DALib.h"
#include "Render/IRenderPipeline.h"

#include <algorithm>
#include <math.h>
#include <stddef.h>
#include <vector>
#include <windows.h>

// Helpers local to this file.
namespace
{
    // Port-only: how far a resolution's aspect ratio may be from the desktop's and still count as
    // the desktop's shape. 1366x768 and 1360x768 are within 0.4 % of 16:9; 1280x800 is 10 % away.
    constexpr double PREF_DESKTOP_ASPECT_TOLERANCE = 0.01;

    // The original's five resolutions, as Create writes them (0x004a982f..0x004a9889).
    int const g_PrefClassicResolutions[5][2] = {
        {0x320, 0x258}, {0x400, 0x300}, {0x480, 0x360}, {0x500, 0x3c0}, {0x640, 0x4b0}};

    bool HasResolution(std::vector<PrefVideoMode> const& list, int width, int height)
    {
        for (size_t index = 0; index < list.size(); ++index)
        {
            if (list[index].width == width && list[index].height == height)
                return true;
        }
        return false;
    }

    void AddResolution(std::vector<PrefVideoMode>& list, int width, int height)
    {
        PrefVideoMode entry;
        entry.width = width;
        entry.height = height;
        entry.bpp = 0;
        list.push_back(entry);
    }

    // In a window the resolution is the client area; true when the window with the frame of
    // the windowed style ApplyGameWindowLayout sets (0x2ca0000) fits the desktop's work area.
    bool FitsWorkArea(int width, int height)
    {
        RECT workArea;
        if (!SystemParametersInfoA(SPI_GETWORKAREA, 0, &workArea, 0))
            return true;
        RECT frame = {0, 0, width, height};
        AdjustWindowRectEx(&frame, 0x2ca0000, FALSE, 0);
        return frame.right - frame.left <= workArea.right - workArea.left &&
               frame.bottom - frame.top <= workArea.bottom - workArea.top;
    }
} // namespace

void BuildWidescreenModeTable(PrefVideoMode* modes)
{
    bool const windowed = g_Display.m_Fullscreen == 0;

    std::vector<PrefVideoMode> desktopShape;
    int desktopWidth = 0;
    int desktopHeight = 0;
    if (WidescreenGetDesktopSize(&desktopWidth, &desktopHeight) &&
        desktopWidth * 3 >= desktopHeight * 4)
    {
        double const desktopAspect =
            (double)desktopWidth / (double)desktopHeight;
        unsigned int count = 0;
        DALib::g_Pipeline->GetDisplayModeCount(&count);
        for (unsigned int index = 0; index < count; ++index)
        {
            PipelineDisplayMode mode;
            mode.field14 = PixelFormatFromD3D(0);
            mode.format = PixelFormatFromD3D(0);
            if (DALib::g_Pipeline->GetDisplayModeEnum(index, &mode) != 0)
                continue;
            if (mode.format == 1)
                continue;
            if (mode.width < 0x320 || mode.height < 0x258)
                continue;
            double const aspect =
                (double)mode.width / (double)mode.height;
            if (fabs(aspect / desktopAspect - 1.0) > PREF_DESKTOP_ASPECT_TOLERANCE)
                continue;
            if (windowed && !FitsWorkArea(mode.width, mode.height))
                continue;
            if (!HasResolution(desktopShape, mode.width, mode.height))
                AddResolution(desktopShape, mode.width, mode.height);
        }
        std::sort(desktopShape.begin(), desktopShape.end(),
                  [](PrefVideoMode const& a, PrefVideoMode const& b)
                  { return a.width != b.width ? a.width < b.width : a.height < b.height; });
    }

    // The candidates of groups 2 and 3: the original's five (those that fit), then the
    // running mode when it is not one of them.
    std::vector<PrefVideoMode> extra;
    for (int index = 0; index < 5; ++index)
    {
        int const width = g_PrefClassicResolutions[index][0];
        int const height = g_PrefClassicResolutions[index][1];
        if (windowed && !FitsWorkArea(width, height))
            continue;
        AddResolution(extra, width, height);
    }
    if (g_Display.m_Width > 0 && g_Display.m_Height > 0 &&
        !HasResolution(extra, g_Display.m_Width, g_Display.m_Height))
        AddResolution(extra, g_Display.m_Width, g_Display.m_Height);

    // Group 1 keeps its Keep largest resolutions; each candidate the kept part lacks follows
    // it. Keep starts at the cap and goes down until the whole list fits; at Keep 0 the list
    // holds at most the six candidates.
    size_t const cap = (size_t)PREF_VIDEO_RESOLUTION_COUNT;
    size_t keep = desktopShape.size() < cap ? desktopShape.size() : cap;
    std::vector<PrefVideoMode> list;
    for (;;)
    {
        list.assign(desktopShape.end() - (ptrdiff_t)keep, desktopShape.end());
        for (size_t index = 0; index < extra.size(); ++index)
        {
            if (!HasResolution(list, extra[index].width, extra[index].height))
                list.push_back(extra[index]);
        }
        if (list.size() <= cap || keep == 0)
            break;
        --keep;
    }

    // The test ProbeModes uses for m_BigVram: 32-bit modes need more than 16 MB.
    unsigned long videoMemory = 0;
    DALib::g_Pipeline->QueryDeviceAbility(3, &videoMemory);
    bool const has32 = (videoMemory >> 20) >= 0x11;

    for (int index = 0; index < PREF_VIDEO_RESOLUTION_COUNT; ++index)
    {
        PrefVideoMode& low = modes[index];
        PrefVideoMode& high = modes[index + PREF_VIDEO_RESOLUTION_COUNT];
        if ((size_t)index < list.size())
        {
            high.width = list[index].width;
            high.height = list[index].height;
        }
        else
        {
            high.width = -1;
            high.height = -1;
        }
        high.bpp = 32;
        low.width = high.width;
        low.height = high.height;
        low.bpp = 16;
        bool const running16 = g_Display.m_ColorBpp == 16 && low.width == g_Display.m_Width &&
                                low.height == g_Display.m_Height;
        if (has32 && !running16)
        {
            low.width = -1;
            low.height = -1;
        }
    }
}
