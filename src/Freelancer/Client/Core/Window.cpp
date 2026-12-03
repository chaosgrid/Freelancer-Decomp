// The game window and the render manager's window state: window creation and layout for a
// windowed or full-screen surface, the main window procedure, and the definitions of the
// display and client global objects.
//
// The globals are declared in Core/Globals.h, the render manager state in Core/RenderMgr.h.
//
// Retail: freelancer.exe, Client\cmn\RenderMgr.cpp (the window code).

#include "Globals.h"
#include "RenderMgr.h"
#include "IMEUI/IMEUI.h"
#include "Common/Mouse.h"
#include "NeuroNet/Dialogs/NNError.h"
#include "NeuroNet/Dialogs/NNExit.h"
#include "NeuroNet/Dialogs/NNNetworkOperation.h"

#include "DALib/DALib.h"
#include "Common/CmnMisc.h" // SinglePlayer
#include "Render/IRenderPipeline.h"

#include <windows.h>

DisplaySettings g_Display = {};
ClientGlobals g_Client = {};

// RenderMgr.cpp state (retail .data/.bss next to the functions below).
HWND g_RenderMgrWindow = nullptr;          // DAT_006679f4, written by FUN_004246e0
unsigned g_RenderSurfaceWidth = 0x280;     // DAT_00610850 (initialised .data)
unsigned g_RenderSurfaceHeight = 0x1e0;    // DAT_00610854 (initialised .data)
bool g_RenderSurfaceFullscreen = false;   // DAT_006679f0
bool g_RenderMgrShuttingDown = false;     // DAT_006679f9, FUN_004247c0's re-entry latch
bool g_RenderPostCreate = true;           // DAT_00610864 (initialised .data 01h)
bool g_RenderFrameBegun = false;          // DAT_006679f8 (.data, no initialiser)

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

namespace
{
    void ReleaseRenderDeviceForDeactivate()
    {
        // DALib::g_Pipeline slot 14 (+0x38) — what LAB_005b26b0 calls before handing the
        // deactivation on to DefWindowProc.
        if (DALib::g_Pipeline == nullptr)
            return;
        DALib::g_Pipeline->DestroyGPUResources();
    }

    // LAB_005b2570 state.
    //
    // DAT_00615ba8 — the WinMain loop's present gate: `if (DAT_00615ba8) FUN_005b2890(dt);`.
    // WM_ACTIVATEAPP is its only writer.
    bool g_PresentAllowed = true;
    // DAT_00610865 — "application is active", latched by FUN_00424c60.
    bool g_AppActive = true;
    // Port-only, for [Developer] run_when_inactive: frames are drawn while the application is
    // inactive. Set by OnActivateApp for a windowed single-player game with the switch on;
    // false otherwise, and always false without the switch.
    bool g_DrawWhenInactive = false;
    // DAT_0067ecc8 / DAT_0067ecc9 — WinMain sets the first once InitializeEngine returns, and
    // SC_CLOSE sets the second when it arrives before that.
    bool g_QuitDialogReady = false;
    bool g_QuitDialogPending = false;

    bool IsSinglePlayerSession()
    {
        // COMMON.DLL::SinglePlayer — retail default is true.
        return SinglePlayer();
    }

    void OnActivateApp(bool active)
    {
        // LAB_005b264c. DAT_00615ba9 is the local "active" copy; the derived gate is
        // DAT_00615ba8, which stays 1 whenever the app is not a fullscreen single-player
        // session (there is nothing to release then). m_PresentWhenInactive (DAT_0067a438) is
        // only ever cleared in retail (0x00562225), so its branch never runs there; the port
        // sets it from freelancer.ini [Developer] run_when_inactive (LoadDeveloperSwitches).
        // In retail that branch keeps the frame loop running, but FUN_00424f30 still draws no
        // frame while DAT_00610865 is clear.
        const bool fullscreen = g_Display.m_Fullscreen != 0;
        if (!IsSinglePlayerSession() || (g_Display.m_PresentWhenInactive != 0 && !fullscreen))
            g_PresentAllowed = true;
        else
            g_PresentAllowed = active;
        // Port-only: under the same single-player condition the frames are drawn as well
        // (ClientAppDrawsFrames).
        g_DrawWhenInactive = g_Display.m_PresentWhenInactive != 0 && !fullscreen &&
                              IsSinglePlayerSession();

        // FUN_00424c60: a fullscreen surface (DAT_006679f0) re-activated after it
        // was inactive clears the post-create flag DAT_00610864; then DAT_00610865 latches the
        // new state and FUN_00420350(bActive, w, h, fullscreen) takes or releases the mouse.
        if (g_RenderSurfaceFullscreen && !g_AppActive && active)
            g_RenderPostCreate = false;
        g_AppActive = active;
        MouseSetEnabled(active, (int)g_RenderSurfaceWidth,
                        (int)g_RenderSurfaceHeight, g_RenderSurfaceFullscreen);
    }

    bool OnSysCommandClose()
    {
        // LAB_005b2727: an open NN_Error or NN_NetworkOperation swallows the close; otherwise
        // FUN_00471f30 raises NN_Exit.
        if (!RenderMgrFrameReady())
            return false;
        if (NNErrorFind() != nullptr)      // FUN_00473ca0
            return false;
        if (NNNetworkOperationIsOpen())    // FUN_00473be0
            return false;
        if (!g_QuitDialogReady)
        {
            g_QuitDialogPending = true;
            return true;
        }
        RequestClientQuitDialog();
        return true;
    }
}

bool ClientPresentAllowed()
{
    return g_PresentAllowed;
}

bool ClientAppIsActive()
{
    return g_AppActive;
}

bool ClientAppDrawsFrames()
{
    // Port-only: DAT_00610865, or the run_when_inactive drawing (g_DrawWhenInactive).
    return g_AppActive || g_DrawWhenInactive;
}

// FUN_00424cb0.
bool RenderMgrFrameReady()
{
    return g_AppActive && g_RenderPostCreate && g_RenderFrameBegun;
}

bool RenderMgrFrameReadyToDraw()
{
    // Port-only: FUN_00424cb0 with ClientAppDrawsFrames in place of DAT_00610865.
    return ClientAppDrawsFrames() && g_RenderPostCreate && g_RenderFrameBegun;
}

void ClientNoteEngineReady()
{
    // Inlined in WinMain: DAT_0067ecc8 = 1; if (DAT_0067ecc9) FUN_00471f30(0);
    g_QuitDialogReady = true;
    if (g_QuitDialogPending)
    {
        g_QuitDialogPending = false;
        RequestClientQuitDialog();
    }
}

void RequestClientQuitDialog()
{
    // FUN_00471f30(0) -- raise the NN_Exit confirmation. Its confirm paths
    // call DestroyWindow on the game window themselves.
    NNExitOpen(false);
}

LRESULT CALLBACK ClientWndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    // LAB_005b2570 head. The IME gets first refusal on every message; a true return means it
    // consumed it, and the LRESULT comes back through the out parameter. Retail hands WndProc
    // the GLOBAL window handle (DAT_0067eca0) rather than the hwnd it was called with, and
    // reuses the lparam argument slot as that out parameter.
    IMEFocus* const ime = IMEFocus::GetSingleton();
    if (ime != nullptr)
    {
        int handled = 0;
        if (ime->WndProc(g_Client.window, msg, wparam, lparam, &handled))
            return handled;
    }

    switch (msg)
    {
    case WM_SETFOCUS:
        ClientInputOnFocusGained(); // FUN_0041eac0
        break;
    case WM_KILLFOCUS:
        ClientInputOnFocusLost(); // FUN_0041ecf0
        break;
    case WM_ERASEBKGND:
        // FUN_00425160 returns DAT_00610864; non-zero means "the engine owns the surface, do
        // not let GDI erase it".
        if (g_RenderPostCreate)
            return 1;
        break;
    // Retail has no WM_PAINT case: it goes to DefWindowProcA.
    case WM_ACTIVATEAPP:
        OnActivateApp(wparam == 1);
        if (!g_AppActive && g_Display.m_Fullscreen != 0)
        {
            // DALib::g_Pipeline slot 14 (+0x38) — release the device while minimised.
            ReleaseRenderDeviceForDeactivate();
        }
        break;
    case WM_NCHITTEST:
        // LAB_005b26fb — a fullscreen window claims every pixel as client area.
        if (g_Display.m_Fullscreen != 0)
            return HTCLIENT;
        break;
    case WM_SYSKEYUP:
        // Swallowed so Alt releases never reach DefWindowProc's menu handling.
        return 0;
    case WM_SYSCOMMAND:
        if (wparam == SC_CLOSE)
        {
            OnSysCommandClose();
            return 0;
        }
        if (wparam == SC_SCREENSAVE)
            return 0;
        break;
    case WM_MOUSEMOVE:
        // FUN_0041e890, then DefWindowProcA. Retail's WndProc has no WM_LBUTTONDOWN / WM_LBUTTONUP case: buttons arrive through
        // the DirectInput queue (MouseDispatchEvents, FUN_0041ef20) and the Win3D handler.
        ClientInputOnMouseMove();
        break;
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcA(hwnd, msg, wparam, lparam);
    }
    return DefWindowProcA(hwnd, msg, wparam, lparam);
}
