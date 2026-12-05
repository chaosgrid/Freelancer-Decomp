// The main window procedure with the activation and quit-dialog state it keeps, and the
// definitions of the display and client global objects.
//
// The globals are declared in Core/Globals.h, the window procedure and the activation tests in
// Core/RenderMgr.h; the window itself is created and laid out by Core/RenderMgr.cpp.
//
// Retail: freelancer.exe, Client\main.cpp (the window procedure LAB_005b2570), with the
// activation latch of Client\cmn\RenderMgr.cpp (FUN_00424c60).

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

// Helpers local to this file.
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
    // Port-only: DAT_00610865, or the run_when_inactive drawing (g_DrawWhenInactive).
    return g_AppActive || g_DrawWhenInactive;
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
