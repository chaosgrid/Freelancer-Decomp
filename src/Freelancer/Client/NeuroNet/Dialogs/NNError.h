// The modal error box ("Freelancer Encountered an Error", an explanation and an OK button).
//
// Raised by FUN_00473c00 (non-blocking), FUN_00473cb0 (blocking on an ids string: the connect
// and login failures) and FUN_00473e00 (blocking on a narrow message: the fatal-error path of
// WinMain).
//
// Retail: freelancer.exe, class NN_Error.

#pragma once

// WINFACTORY<NN_Error> DAT_0066db70 "NN_Error": static init LAB_004724d0 (FUN_00474880 +
// atexit LAB_004724f0 -> FUN_00579380), Create FUN_004748f0 (operator_new(0x344)).
//
// vftable 0x005d0634 (45 slots), scalar deleting dtor FUN_00472500. Event::Handler face +0x32c vftable 0x005d0620 (LAB_004727f0).
//
// Layout:
//   +0x000 WinControl (0x32c), +0x32c Event::Handler vptr
//   +0x330 software-cursor draw flag saved by FUN_004a7670
//   +0x334 "Text" (TextControl, the explanation), +0x338 "ErrorOkayButton" (WireButtonControl),
//   +0x33c "ErrorOkayText" (TextControl), +0x340 "ErrorDialogTitle" (TextControl)
//   size 0x344

#include "Interface/EventHandler.h"
#include "Interface/WinControl.h"

#include <stddef.h>

class CNNTextControl;

class CNNError : public CWinControl, public CEventHandler
{
public:
    // Inlined into FUN_004748f0: WinControl ctor, FUN_0042d6c0, ++DAT_0067dccc. No field of its
    // own is written before Create.
    CNNError();
    ~CNNError() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Draw() override;
    bool KeyEvent(unsigned key, unsigned char* modifiers) override;
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // Event::Handler face, LAB_004727f0
    bool OnEvent(unsigned msgID) override;

    CNNTextControl* GetText() const { return m_Text; }
    CNNTextControl* GetTitle() const { return m_Title; }

    // Unless one is registered, build an NN_Error under Parent, centre it,
    // hide the title (flags &= 0xfc), set the explanation to Ids and capture the mouse. Returns at
    // once.
    static void Open(unsigned ids, CWin3D* parent);
    // FUN_00473ca0 (cdecl) -- FUN_0059d9c0("NN_Error").
    static CWin3D* Find();
    // FUN_00473cb0 (cdecl) -- Open's body, then pump frames (Sleep 10, FUN_005b0b60, server
    // step, FUN_0059e080, draw) until the dialog is gone or the message queue sees WM_QUIT.
    // bUpdateServer picks IServer::Update over the client/server run-permission handshake.
    static void RunModal(unsigned ids, bool updateServer, CWin3D* parent);
    // FUN_00473e00 (cdecl) -- true at once when an NN_Error is already up; otherwise raise one with
    // the title shown and Message (narrow, converted with mbstowcs) as the explanation, pump frames
    // until it goes away, and return DAT_0066dc04 == 0.
    static bool RunModalMessage(char const* message);

private:
    unsigned char m_CursorDrawFlag;
    CNNTextControl* m_Text;
    CWinControl* m_OkayButton;
    CWinControl* m_OkayText;
    CNNTextControl* m_Title;

private:
    // The dismiss sequence retail inlines three times: DAT_0066dc04 = 0, the
    // parent's slot 23 with (0x3006, 0, 0), FUN_004a7690(+0x330), slot 33 ReleaseMouse,
    // FUN_0043d2a0 on every child, slot 10 Destroy, delete.
    void Dismiss();
};
