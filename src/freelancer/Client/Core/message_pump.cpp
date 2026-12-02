// The window message pump: drains the DirectInput mouse queue and the Windows queue, routing
// each message through the IME hot-key check and the menu accelerator router before dispatch.
//
// Retail: freelancer.exe, Client\main.cpp (FUN_005b0b60).

#include "Core/globals.h"
#include "Common/mouse.h"
#include "Interface/keymap.h" // KeyMapRouteInputMessage (FUN_00577850)

#include "IMEUI/IMEUI.h"

#include <windows.h>

// FUN_005b0b60, cdecl(int* ExitCode): drain the queue with PeekMessage(PM_NOREMOVE) +
// GetMessage. A hot key IMEFocus claims, or a message the menu accelerator router
// (FUN_00577850) consumes, skips Translate/Dispatch. WM_QUIT stores its wParam through ExitCode
// (no null check) and returns false.
bool PumpMessages(int* exitCode)
{
    // FUN_0041ef20 drains the DirectInput mouse queue first.
    MouseDispatchEvents();
    MSG msg;
    while (PeekMessageA(&msg, nullptr, 0, 0, PM_NOREMOVE))
    {
        if (!GetMessageA(&msg, nullptr, 0, 0))
        {
            *exitCode = (int)msg.wParam;
            return false;
        }

        IMEFocus* const ime = IMEFocus::GetSingleton();
        if ((ime == nullptr || !ime->IgnoreHotKey(&msg)) &&
            !KeyMapRouteInputMessage(msg.message, (unsigned)msg.wParam,
                                     (unsigned)msg.lParam))
        {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
    }
    return true;
}
