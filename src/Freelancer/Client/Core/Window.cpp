// The main window procedure with the activation and quit-dialog state it keeps, and the
// definitions of the display and client global objects.
//
// The globals are declared in Core/Globals.h, the window procedure and the activation tests in
// Core/RenderMgr.h; the window itself is created and laid out by Core/RenderMgr.cpp.
//
// Retail: freelancer.exe, Client\main.cpp (the window procedure), with the activation latch of
// Client\cmn\RenderMgr.cpp.

#include "Globals.h"
#include "RenderMgr.h"
#include "IMEUI/IMEUI.h"
#include "Common/Mouse.h"
#include "NeuroNet/Dialogs/NNError.h"
#include "NeuroNet/Dialogs/NNExit.h"
#include "NeuroNet/Dialogs/NNNetworkOperation.h"

#include "DALib/DALib.h"
#include "Common/CmnMisc.h"
#include "Render/IRenderPipeline.h"

#include <windows.h>

DisplaySettings g_Display = {};
ClientGlobals g_ClientGlobals = {};

// Helpers local to this file.
namespace
{
    void ReleaseRenderDeviceForDeactivate()
    {
        // What the window procedure calls before handing the deactivation on to DefWindowProc.
        if (DALib::g_Pipeline == nullptr)
            return;
        DALib::g_Pipeline->DestroyGPUResources();
    }

    // Window procedure state.
    //
    // The WinMain loop's present gate: `if (g_PresentAllowed) TickClientFrame(dt);`.
    // WM_ACTIVATEAPP is its only writer.
    bool g_PresentAllowed = true;
    // "Application is active", latched by OnActivateApp.
    bool g_AppActive = true;
    // Port-only, for [Developer] run_when_inactive: frames are drawn while the application is
    // inactive. Set by OnActivateApp for a windowed single-player game with the switch on;
    // false otherwise, and always false without the switch.
    bool g_DrawWhenInactive = false;
    // WinMain sets the first once InitializeEngine returns, and SC_CLOSE sets the second when it
    // arrives before that.
    bool g_QuitDialogReady = false;
    bool g_QuitDialogPending = false;

    bool IsSinglePlayerSession()
    {
        // COMMON.DLL's SinglePlayer — true by default.
        return SinglePlayer();
    }

    void OnActivateApp(bool active)
    {
        // The gate g_PresentAllowed stays true whenever the app is not a fullscreen
        // single-player session (there is nothing to release then). PresentWhenInactive is only
        // ever cleared in the original, so its branch never runs there; the port sets it from
        // freelancer.ini [Developer] run_when_inactive (LoadDeveloperSwitches). In the original
        // that branch keeps the frame loop running, but TryBeginFrame still draws no frame while
        // g_AppActive is clear.
        const bool fullscreen = g_Display.Fullscreen != 0;
        if (!IsSinglePlayerSession() || (g_Display.PresentWhenInactive != 0 && !fullscreen))
            g_PresentAllowed = true;
        else
            g_PresentAllowed = active;
        // Port-only: under the same single-player condition the frames are drawn as well
        // (ClientAppDrawsFrames).
        g_DrawWhenInactive = g_Display.PresentWhenInactive != 0 && !fullscreen &&
                              IsSinglePlayerSession();

        // A fullscreen surface re-activated after it was inactive clears g_RenderPostCreate;
        // then g_AppActive latches the new state and MouseSetEnabled(active, w, h, fullscreen)
        // takes or releases the mouse.
        if (g_RenderSurfaceFullscreen && !g_AppActive && active)
            g_RenderPostCreate = false;
        g_AppActive = active;
        MouseSetEnabled(active, (int)g_RenderSurfaceWidth,
                        (int)g_RenderSurfaceHeight, g_RenderSurfaceFullscreen);
    }

    bool OnSysCommandClose()
    {
        // An open NN_Error or NN_NetworkOperation swallows the close; otherwise
        // RequestClientQuitDialog raises NN_Exit.
        if (!RenderMgrFrameReady())
            return false;
        if (CNNError::Find() != nullptr)
            return false;
        if (NNNetworkOperationIsOpen())
            return false;
        if (!g_QuitDialogReady)
        {
            g_QuitDialogPending = true;
            return true;
        }
        RequestClientQuitDialog();
        return true;
    }
} // namespace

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
    // Port-only: g_AppActive, or the run_when_inactive drawing (g_DrawWhenInactive).
    return g_AppActive || g_DrawWhenInactive;
}

void ClientNoteEngineReady()
{
    // Inlined in WinMain: the ready flag set, then a pending quit dialog raised.
    g_QuitDialogReady = true;
    if (g_QuitDialogPending)
    {
        g_QuitDialogPending = false;
        RequestClientQuitDialog();
    }
}

void RequestClientQuitDialog()
{
    // Raise the NN_Exit confirmation. Its confirm paths call DestroyWindow on the game window
    // themselves.
    NNExitOpen(false);
}

// Retail: 0x005b2570
LRESULT CALLBACK ClientWndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    // The IME gets first refusal on every message; a true return means it consumed it, and the
    // LRESULT comes back through the out parameter. The IME's WndProc gets the global window
    // handle (g_ClientGlobals.Window) rather than the hwnd this was called with, as in the original.
    IMEFocus* const ime = IMEFocus::GetSingleton();
    if (ime != nullptr)
    {
        int handled = 0;
        if (ime->WndProc(g_ClientGlobals.Window, msg, wparam, lparam, &handled))
            return handled;
    }

    switch (msg)
    {
    case WM_SETFOCUS:
        ClientInputOnFocusGained();
        break;
    case WM_KILLFOCUS:
        ClientInputOnFocusLost();
        break;
    case WM_ERASEBKGND:
        // g_RenderPostCreate set means "the engine owns the surface, do not let GDI erase it".
        if (g_RenderPostCreate)
            return 1;
        break;
    // Retail has no WM_PAINT case: it goes to DefWindowProcA.
    case WM_ACTIVATEAPP:
        OnActivateApp(wparam == 1);
        if (!g_AppActive && g_Display.Fullscreen != 0)
        {
            // Release the device while minimised.
            ReleaseRenderDeviceForDeactivate();
        }
        break;
    case WM_NCHITTEST:
        // A fullscreen window claims every pixel as client area.
        if (g_Display.Fullscreen != 0)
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
        // ClientInputOnMouseMove, then DefWindowProcA. The original has no WM_LBUTTONDOWN /
        // WM_LBUTTONUP case: buttons arrive through the DirectInput queue (MouseDispatchEvents)
        // and the Win3D handler.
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
