// The window message pump: drains the DirectInput mouse queue and the Windows queue, routing
// each message through the IME hot-key check and the menu accelerator router before dispatch.
//
// Retail: freelancer.exe, Client\main.cpp (FUN_005b0b60).

#include "Core/globals.h"
#include "Common/input_manager.h"
#include "Interface/menu_keymap_config.h" // KeyMapRouteInputMessage (FUN_00577850)

#include "imeui.h"

#include <windows.h>

// FUN_005b0b60, cdecl(int* ExitCode): drain the queue with PeekMessage(PM_NOREMOVE) +
// GetMessage. A hot key IMEFocus claims, or a message the menu accelerator router
// (FUN_00577850) consumes, skips Translate/Dispatch. WM_QUIT stores its wParam through ExitCode
// (no null check) and returns false.
bool PumpMessages(int* exit_code)
{
    // FUN_0041ef20 drains the DirectInput mouse queue first.
    MouseDispatchEvents();
    MSG Msg;
    while (PeekMessageA(&Msg, nullptr, 0, 0, PM_NOREMOVE))
    {
        if (!GetMessageA(&Msg, nullptr, 0, 0))
        {
            *exit_code = static_cast<int>(Msg.wParam);
            return false;
        }

        IMEFocus* const Ime = IMEFocus::GetSingleton();
        if ((Ime == nullptr || !Ime->IgnoreHotKey(&Msg)) &&
            !KeyMapRouteInputMessage(Msg.message, static_cast<unsigned>(Msg.wParam),
                                     static_cast<unsigned>(Msg.lParam)))
        {
            TranslateMessage(&Msg);
            DispatchMessageA(&Msg);
        }
    }
    return true;
}
