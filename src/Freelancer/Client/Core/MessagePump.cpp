// The window message pump: drains the DirectInput mouse queue and the Windows queue, routing
// each message through the IME hot-key check and the menu accelerator router before dispatch.
//
// Retail: freelancer.exe, Client\main.cpp.

#include "FrameTimer.h"
#include "Common/Mouse.h"
#include "Interface/KeyMap.h"

#include "IMEUI/IMEUI.h"

#include <windows.h>

// Drains the queue with PeekMessage(PM_NOREMOVE) + GetMessage. A hot key IMEFocus claims, or a
// message the menu accelerator router (KeyMapRouteInputMessage) consumes, skips
// Translate/Dispatch. WM_QUIT stores its wParam through exitCode (no null check) and returns
// false.
// Retail: 0x005b0b60
bool PumpMessages(int* exitCode)
{
    // The DirectInput mouse queue is drained first.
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
