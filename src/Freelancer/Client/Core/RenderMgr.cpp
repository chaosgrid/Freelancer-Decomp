// The render manager: the game window's creation and layout for a windowed or full-screen
// surface, the device buffers and the fallback ladders of render modes, the device shutdown,
// the gamma, dither and mip-filter options, and the render frame bracket (begin scene, end
// scene, present).
//
// Declared in Core/RenderMgr.h. InitializeEngine (Core/EngineInit.cpp) starts the pipeline and
// selects the first mode; the window procedure (Core/Window.cpp) keeps the activation state
// read here through ClientAppIsActive and ClientAppDrawsFrames.
//
// Retail: freelancer.exe, Client\cmn\RenderMgr.cpp.

#include "RenderMgr.h"
#include "Globals.h"
#include "IEnvironment.h"   // the current state's Resize
#include "Widescreen.h"   // port-only (widescreen)
#include "Common/Fonts/FontAtlas.h"
#include "Common/Graphics/OpenGL.h"
#include "Common/Mouse.h"
#include "Interface/Win3DEngineSubmit.h"
#include "Space/Cameras/SpaceCamera.h"

#include "Common/TextRenderContext.h"
#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "Render/IRenderPipeline.h"
#include "Shading/Shading.h"   // IMaterialBatcher2::FlushAll

#include <float.h>
#include <stddef.h>
#include <string.h>
#include <windows.h>

// RenderMgr.cpp .data and .bss (declared in RenderMgr.h).
int g_FpuPrecisionWanted = 0x35; // DAT_00610848
int g_FpuPrecisionFound = 0x18;  // DAT_0061084c
HWND g_RenderMgrWindow = nullptr;          // DAT_006679f4, written by FUN_004246e0
unsigned g_RenderSurfaceWidth = 0x280;     // DAT_00610850 (initialised .data)
unsigned g_RenderSurfaceHeight = 0x1e0;    // DAT_00610854 (initialised .data)
bool g_RenderSurfaceFullscreen = false;   // DAT_006679f0
bool g_RenderMgrShuttingDown = false;     // DAT_006679f9, FUN_004247c0's re-entry latch
bool g_RenderPostCreate = true;           // DAT_00610864 (initialised .data 01h)
bool g_RenderFrameBegun = false;          // DAT_006679f8 (.data, no initialiser)
float g_RenderGamma = 1.3f;  // DAT_00610858
int g_RenderDither = 1;     // DAT_0061085c
int g_RenderMipFilter = 1;   // DAT_00610860

// Helpers local to this file.
namespace
{
    const char g_RenderMgrCppPath[] = "E:\\FL\\Scratch\\Source\\Client\\cmn\\RenderMgr.cpp";

    IRenderPipeline* FramePipeline()
    {
        // Every pipeline call in FUN_00424f30 / FUN_00425080 / FUN_00425140 re-reads the DALib
        // import -- no null test anywhere.
        return DALib::g_Pipeline;
    }

    // FUN_00424f30, cdecl, returns DAT_006679f8.
    bool TryBeginFrame()
    {
        g_RenderFrameBegun = false;
        // Retail draws no frame while the application is inactive (DAT_00610865). The port's
        // ClientAppDrawsFrames also lets an inactive windowed single-player game with
        // [Developer] run_when_inactive draw; without that switch it is DAT_00610865.
        if (!ClientAppDrawsFrames())
            return false;

        // FUN_005b27c0(0) behind DAT_0067ecbc.
        if (g_FpExceptionTrap)
            SetFpuExceptionTrap(false);

        // When the device changed the precision (DAT_0061084c differs from DAT_00610848), the
        // frame runs with the one the device left (DAT_0061084c).
        if (g_FpuPrecisionFound != g_FpuPrecisionWanted)
        {
            if (g_FpuPrecisionFound == 24)
                _control87(_PC_24, _MCW_PC);
            else if (g_FpuPrecisionFound == 53)
                _control87(_PC_53, _MCW_PC);
            else
                _control87(0, 0);
        }

        if (g_RenderPostCreate)
            g_RenderFrameBegun = FramePipeline()->BeginScene() >= 0;

        if (!g_RenderFrameBegun)
        {
            // Device recovery: FUN_004249c0 recreates the buffers; only a non-negative swap is
            // followed by BeginScene.
            Sleep(1000);
            if (RenderMgrCreateBuffers(g_RenderMgrWindow, &g_Display, &g_Display))
            {
                FramePipeline()->ClearBuffers(3, nullptr);
                if (FramePipeline()->SwapBuffers() >= 0)
                    g_RenderFrameBegun = FramePipeline()->BeginScene() >= 0;
            }
            if (!g_RenderFrameBegun)
                return false;
        }

        // m_ColorBpp is DAT_00679bd0, g_RenderDither DAT_0061085c.
        const int ditherEnable = (g_Display.m_ColorBpp == 16 && g_RenderDither != 0) ? 1 : 0;
        FramePipeline()->SetRenderState(D3DRS_DITHERENABLE, ditherEnable);
        FramePipeline()->SetTextureStageState(0, D3DTSS_MIPFILTER, g_RenderMipFilter); // DAT_00610860

        return g_RenderFrameBegun;
    }

    // FUN_00425080 -- flush the material batcher, EndScene, put the render states the next
    // frame starts from back, re-arm the FP trap, restore the FPU precision. Unconditional: its
    // callers only reach it when FUN_00424f30 returned true.
    void EndSceneHalf()
    {
        DALib::g_MaterialBatcher->FlushAll(1); // no null test

        FramePipeline()->EndScene(); // result not read

        // The state the next frame starts from, through the OpenGL.cpp layer.
        Win3DDisable(WIN3D_FOG);            // FUN_00421ed0(0xb60)
        Win3DSetDepthWrite(1);              // FUN_00422190(1)
        Win3DDisable(WIN3D_BLEND);          // FUN_00421ed0(0xbe2)
        Win3DEnable(WIN3D_DEPTH_TEST);       // FUN_00421dd0(0xb71)
        Win3DSetDepthFunc(4);               // FUN_00422120(4)
        Win3DEnable(WIN3D_CULL_FACE);        // FUN_00421dd0(0xb44)

        // FUN_005b27c0(1) behind DAT_0067ecbc.
        if (g_FpExceptionTrap)
            SetFpuExceptionTrap(true);

        // When the precision FUN_004249c0 found (DAT_0061084c) differs from the one the renderer
        // wants (DAT_00610848), put the wanted one back: 24-bit, 53-bit, or the (0, 0) query for
        // anything else.
        if (g_FpuPrecisionFound == g_FpuPrecisionWanted)
            return;

        if (g_FpuPrecisionWanted == 24)
            _control87(_PC_24, _MCW_PC);
        else if (g_FpuPrecisionWanted == 53)
            _control87(_PC_53, _MCW_PC);
        else
            _control87(0, 0);
    }

    // FUN_00425140.
    void PresentHalf()
    {
        Win3DOnPresentFrame(); // FUN_004214a0
        // DAT_00610864 = (result == 0), not (result >= 0).
        g_RenderPostCreate = FramePipeline()->SwapBuffers() == 0;
    }
}

bool RenderMgrApplyGamma()
{
    // FUN_00424510. A null pipeline returns false.
    bool ok = false;
    IRenderPipeline* const pipe = DALib::g_Pipeline;
    if (pipe == nullptr)
        return ok;

    // A failed QueryInterface skips straight to the release test.
    IGammaControl* gamma = nullptr;
    if (pipe->QueryInterface(Iids::g_GammaControl, reinterpret_cast<void**>(&gamma)) == 0)
    {
        // Result unread.
        gamma->SetGammaEnable((unsigned char)g_Display.m_Fullscreen);
        ok = gamma->SetGammaFunction(RP_GAMMA_RED | RP_GAMMA_GREEN | RP_GAMMA_BLUE, g_RenderGamma,
                                      0.0f, 1.0f, 0.0f) >= 0;
    }
    if (gamma != nullptr)
        gamma->Release();
    return ok;
}

void ApplyGammaRampOption(float value)
{
    // LAB_004244e0: a value below 0 (or unordered) does nothing; the add is done in double.
    if (!(value >= 0.0f))
        return;
    g_RenderGamma = (float)((double)value + 1.0);
    RenderMgrApplyGamma();
}

void ApplyDitherControlOption(float value)
{
    // LAB_00424630: below 0.3 (or unordered) stores 0; the compare is in double.
    g_RenderDither = 1;
    if (!((double)value >= 0.3))
        g_RenderDither = 0;
}

void ApplyMipFilterControlOption(float value)
{
    // LAB_004246d0: 1 whatever the value.
    (void)value;
    g_RenderMipFilter = 1;
}

// FUN_004249c0 (cdecl): create the device buffers for
// a mode and bring everything that depends on the surface size up to date.
bool RenderMgrCreateBuffers(HWND hwnd, const DisplaySettings* mode, DisplaySettings* out)
{
    IRenderPipeline* const pipeline = DALib::g_Pipeline;
    if (pipeline == nullptr)
        return false;
    if (mode->m_Width == 0 || mode->m_Height == 0)
        return false;

    DisplaySettings local;
    memcpy(&local, mode, offsetof(DisplaySettings, m_Options));
    g_RenderPostCreate = false; // DAT_00610864

    if (local.m_Fullscreen == 0)
    {
        // Windowed -- adapter format and depth, and never larger than the desktop.
        local.m_ColorBpp = -1;
        local.m_DepthBpp = -1;
        RECT desktop;
        GetWindowRect(GetDesktopWindow(), &desktop);
        const unsigned desktopRight = (unsigned)desktop.right;
        if (desktopRight < (unsigned)local.m_Width ||
            (unsigned)desktop.bottom < (unsigned)local.m_Height)
        {
            local.m_Width = (int)desktopRight;
            local.m_Height = (int)((desktopRight * 3) >> 2);
        }
    }

    local.m_DepthBpp = -1;
    local.m_ModeField00 = -1;
    bool laidOut = false;
    if (local.m_Fullscreen != 0)
    {
        ApplyGameWindowLayout(hwnd, true, (unsigned)local.m_Width,
                              (unsigned)local.m_Height);
        laidOut = true;
    }

    if (pipeline->CreateBuffers(hwnd, reinterpret_cast<int*>(&local), reinterpret_cast<int*>(out)) !=
        0)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: RenderMgr - failed to create_buffers(%d,%d) %d,%d\n",
              g_RenderMgrCppPath, 0x240, local.m_Width, local.m_Height, local.m_ColorBpp,
              local.m_DepthBpp);
        return false;
    }

    RenderMgrApplyGamma(); // result unread

    if (DALib::g_VertexBuffer->VBMgrInit(reinterpret_cast<void*>(1), reinterpret_cast<void*>(0x252),
                                       reinterpret_cast<void*>(0xfc00), nullptr) != 0)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_RenderMgrCppPath, 0x24b,
              "unable to initialize VertexBuffer manager\n");
        return false;
    }

    if (!laidOut)
        ApplyGameWindowLayout(hwnd, out->m_Fullscreen != 0, (unsigned)out->m_Width,
                              (unsigned)out->m_Height);

    // Restore the FPU precision the renderer wants if the device changed it.
    const unsigned int control = _control87(0, 0);
    g_FpuPrecisionFound = ((control & _MCW_PC) == _PC_24) ? 24 : 53;
    if (g_FpuPrecisionFound != g_FpuPrecisionWanted)
    {
        if (g_FpuPrecisionWanted == 24)
            _control87(_PC_24, _MCW_PC);
        else if (g_FpuPrecisionWanted == 53)
            _control87(_PC_53, _MCW_PC);
        else
            _control87(0, 0);
    }

    // FUN_00421620: the full-surface viewport.
    Win3DSetViewportRect(0, 0, (int)g_RenderSurfaceWidth,
                         (int)g_RenderSurfaceHeight,
                         "E:\\FL\\Scratch\\Source\\Client\\cmn\\RenderMgr.cpp", 0x269);
    InitializeRichText((int)g_RenderSurfaceHeight);
    ReinitializeRichTextFonts();
    // FUN_004213d0(w, h), both arguments unread: render-state defaults.
    Win3DResetState();
    // FUN_004180c0(w, h), both arguments unread: font device reset (layout generation bump,
    // number-face glyphs dropped, GDI scratch rebuilt).
    FontDeviceReset();
    // FUN_0059dcc0(w, h): the UI scene camera viewport {0, 0, w - 1, h - 1}.
    {
        int viewRect[4];
        viewRect[0] = 0;
        viewRect[1] = 0;
        viewRect[2] = (int)g_RenderSurfaceWidth - 1;
        viewRect[3] = (int)g_RenderSurfaceHeight - 1;
        GetWin3DSceneCamera()->SetViewportEx(viewRect, 1);
    }
    // The current client state's slot 11 Resize: SpaceApp.cpp, GF.cpp /
    // MenuNavState.cpp (shared LAB_00437400), MissionBriefing.cpp.
    if (g_Client.currentState != nullptr)
    {
        g_Client.currentState->Resize((int)g_RenderSurfaceWidth,
                                       (int)g_RenderSurfaceHeight);
    }
    MouseSetEnabled(ClientAppIsActive(), (int)g_RenderSurfaceWidth,
                    (int)g_RenderSurfaceHeight, g_RenderSurfaceFullscreen);
    g_RenderPostCreate = true;
    return true;
}

// FUN_004247c0.
void ShutdownRenderMgr(bool restoreWindowedMode)
{
    if (g_RenderMgrShuttingDown)
    {
        // A nested call only clears the latch.
        g_RenderMgrShuttingDown = false;
        return;
    }

    HWND const hwnd = g_RenderMgrWindow;
    g_RenderMgrShuttingDown = true;
    ApplyGameWindowLayout(hwnd, false, 10, 10);
    if (DALib::g_Pipeline != nullptr && restoreWindowedMode)
    {
        if (g_Display.m_Width != 0 && g_Display.m_Height != 0 && g_Display.m_Fullscreen != 0)
        {
            DisplaySettings windowed;
            memcpy(&windowed, &g_Display, offsetof(DisplaySettings, m_Options));
            windowed.m_Fullscreen = 0;
            SetRenderModeWithFallback(hwnd, &windowed);
        }
        DALib::g_VertexBuffer->VBMgrReleaseAll();  // +0x10
        DALib::g_Pipeline->DestroyGPUResources(); // +0x38
    }
    g_RenderMgrShuttingDown = false;
}

// FUN_004246e0, cdecl(ClassName, Display, Title). A zero width or height in the options object
// is replaced by 640/480 locally only -- retail never writes it back. The window handle is also
// stored in RenderMgr's DAT_006679f4.
HWND CreateGameWindow(const char* className, DisplaySettings* display, const char* title)
{
    const HINSTANCE instance = GetModuleHandleA(nullptr);
    int width = display->m_Width;
    if (width == 0)
        width = 0x280;
    int height = display->m_Height;
    if (height == 0)
        height = 0x1e0;

    int x = 0;
    int y = 0;
    if (display->m_Fullscreen == 0)
    {
        RECT rc = {0, 0, width, height};
        x = CW_USEDEFAULT;
        y = CW_USEDEFAULT;
        if (AdjustWindowRect(&rc, 0x2CA0000, FALSE))
            width = rc.right - rc.left;
        // The height is taken from the rect whether or not the call succeeded.
        height = rc.bottom - rc.top;
    }

    g_RenderMgrWindow = CreateWindowExA(0, className, title, 0x2CA0000, x, y, width, height,
                                        nullptr, nullptr, instance, nullptr);
    return g_RenderMgrWindow;
}

// FUN_00424870, cdecl(hwnd, fullscreen, width, height): records the
// surface size and mode, then restyles and resizes the window for it.
void ApplyGameWindowLayout(HWND hwnd, bool fullscreen, unsigned width, unsigned height)
{
    g_RenderSurfaceWidth = width;
    g_RenderSurfaceHeight = height;
    g_RenderSurfaceFullscreen = fullscreen;

    if (fullscreen)
    {
        // Never smaller than the desktop (unsigned compares).
        RECT desktop;
        GetWindowRect(GetDesktopWindow(), &desktop);
        if (width < (unsigned)desktop.right)
            width = (unsigned)desktop.right;
        if (height < (unsigned)desktop.bottom)
            height = (unsigned)desktop.bottom;

        SetWindowLongA(hwnd, GWL_STYLE, (LONG)0x80000000); // WS_POPUP
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, 0x27);
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, (int)width, (int)height,
                     0x100);
        ShowWindow(hwnd, SW_SHOWNORMAL);
        return;
    }

    SetWindowLongA(hwnd, GWL_STYLE, 0x2ca0000);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, 0x27);
    RECT frame;
    frame.left = 0;
    frame.top = 0;
    frame.right = (LONG)width;
    frame.bottom = (LONG)height;
    // Argument evaluation order as retail: ex-style, menu, style.
    const DWORD exStyle = (DWORD)GetWindowLongA(hwnd, GWL_EXSTYLE);
    const BOOL menu = GetMenu(hwnd) != nullptr ? TRUE : FALSE;
    const DWORD style = (DWORD)GetWindowLongA(hwnd, GWL_STYLE);
    AdjustWindowRectEx(&frame, style, menu, exStyle);
    SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, frame.right - frame.left, frame.bottom - frame.top,
                 0x102);
    ShowWindow(hwnd, g_RenderMgrShuttingDown ? SW_HIDE : SW_SHOWNORMAL);
    InvalidateRect(nullptr, nullptr, TRUE);
}

// FUN_004247a0.
bool StartupRenderPipeline()
{
    IRenderPipeline* const pipeline = DALib::g_Pipeline;
    if (pipeline == nullptr)
        return false;
    return pipeline->Startup(nullptr) >= 0;
}

// FUN_00424cb0.
bool RenderMgrFrameReady()
{
    return ClientAppIsActive() && g_RenderPostCreate && g_RenderFrameBegun;
}

bool RenderMgrFrameReadyToDraw()
{
    // Port-only: FUN_00424cb0 with ClientAppDrawsFrames in place of DAT_00610865.
    return ClientAppDrawsFrames() && g_RenderPostCreate && g_RenderFrameBegun;
}

// FUN_00424ce0 (cdecl): try the mode; a windowed mode
// with a non-zero options size then retries with Format 32/24/16 (WantedZ any); after that
// the options object itself; failing all of it, lay the window out at 640x480 windowed.
bool SetRenderModeWithFallback(HWND hwnd, const DisplaySettings* mode)
{
    DisplaySettings local;
    memcpy(&local, mode, offsetof(DisplaySettings, m_Options));
    bool ok = RenderMgrCreateBuffers(hwnd, &local, &g_Display);
    if (ok)
        return true;

    if (local.m_Fullscreen == 0)
    {
        if (g_Display.m_Width == 0)
        {
            ApplyGameWindowLayout(hwnd, false, 0x280, 0x1e0);
            return ok;
        }
        if (g_Display.m_Height != 0)
        {
            const int FORMATS[3] = {0x20, 0x18, 0x10};
            for (unsigned index = 0; index < 3; ++index)
            {
                local.m_ColorBpp = FORMATS[index];
                local.m_DepthBpp = -1;
                ok = RenderMgrCreateBuffers(hwnd, &local, &g_Display);
                if (ok)
                    return true;
            }
        }
    }

    if (g_Display.m_Width != 0 && g_Display.m_Height != 0)
        return RenderMgrCreateBuffers(hwnd, &g_Display, &g_Display);
    ApplyGameWindowLayout(hwnd, false, 0x280, 0x1e0);
    return ok;
}

// FUN_00424dd0 (cdecl). With a sized mode
// the ladder is {mode size and Format, 800x600 at that Format, 800x600x16}; without one the
// first rung is 800x600x16, or 1024x768x32 on an adapter reporting more than 16 MB of video
// memory (QueryDeviceAbility 3, >> 20) and ability 4. WantedZ is always "any".
bool SelectInitialRenderMode(HWND hwnd, const DisplaySettings* mode, char fullscreen)
{
    DisplaySettings local;
    local.m_ModeField00 = -1;
    local.m_RefreshRate = 0x3c;
    local.m_StencilBpp = 0;
    local.m_Interval = 1;
    local.m_BufferCount = 2;
    local.m_Border = 1;

    unsigned width;
    unsigned height;
    int format;
    if (mode->m_Width != 0 && mode->m_Height != 0)
    {
        memcpy(&local, mode, offsetof(DisplaySettings, m_Options));
        width = (unsigned)local.m_Width;
        height = (unsigned)local.m_Height;
        format = local.m_ColorBpp;
    }
    else
    {
        // Local.width/height/m_ColorBpp stay unset: every rung below writes them.
        local.m_Fullscreen = fullscreen;
        unsigned long videoMemory = 0;
        DALib::g_Pipeline->QueryDeviceAbility(3, &videoMemory);
        width = 0x320;
        height = 0x258;
        format = 0x10;
        videoMemory >>= 20;
        if (videoMemory >= 0x11)
        {
            unsigned long ability4 = 0;
            DALib::g_Pipeline->QueryDeviceAbility(4, &ability4);
            format = 0x20;
            if (ability4 != 0)
            {
                width = 0x400;
                height = 0x300;
            }
        }
        // Port-only: full screen with no saved [Display] size on a 32-bit capable adapter,
        // the first rung is the desktop's own size when it is at least 800x600 and at least
        // as wide as 4:3 -- a widescreen monitor starts native instead of stretching 1024x768.
        int desktopWidth = 0;
        int desktopHeight = 0;
        if (fullscreen != 0 && format == 32 && WidescreenGetDesktopSize(&desktopWidth, &desktopHeight) &&
            desktopWidth >= 800 && desktopHeight >= 600 &&
            desktopWidth * 3 >= desktopHeight * 4)
        {
            width = (unsigned)desktopWidth;
            height = (unsigned)desktopHeight;
        }
    }

    const unsigned rungs[3][3] = {
        {width, height, (unsigned)format},
        {0x320, 0x258, (unsigned)format},
        {0x320, 0x258, 0x10},
    };
    local.m_DepthBpp = -1;
    bool ok = false;
    for (unsigned index = 0; index < 3; ++index)
    {
        local.m_Width = (int)rungs[index][0];
        local.m_Height = (int)rungs[index][1];
        local.m_ColorBpp = (int)rungs[index][2];
        ok = RenderMgrCreateBuffers(hwnd, &local, &g_Display);
        if (ok)
            break;
    }
    return ok;
}

void EndClientRenderScene()
{
    EndSceneHalf();
}

void PresentClientRenderFrame()
{
    // FUN_00425140 -- every retail caller sits inside its FUN_00424f30 success branch.
    PresentHalf();
}

bool BeginClientRenderFrame()
{
    // FUN_00424f30; the result is DAT_006679f8 (g_RenderFrameBegun).
    return TryBeginFrame();
}

void EndClientRenderFrame()
{
    // FUN_00425080 + FUN_00425140 back to back.
    EndSceneHalf();
    PresentHalf();
}
