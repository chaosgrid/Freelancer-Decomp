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

#include "Interface/event_handler.h"
#include "Interface/wincontrol_base.h"

#include <stddef.h>

class CNNTextControl;

class CNNError : public CWinControl, public CEventHandler
{
public:
    // Inlined into FUN_004748f0: WinControl ctor, FUN_0042d6c0, ++DAT_0067dccc. No field of its
    // own is written before Create.
    CNNError();
    // FUN_00472520
    ~CNNError() override;

    // slot 9 FUN_004725b0
    bool Create(CWin3D* newParent, void* data) override;
    // slot 13 FUN_00488960
    void Draw() override;
    // slot 20 LAB_00472940
    bool KeyEvent(unsigned key, unsigned char* modifiers) override;
    // slot 42 LAB_00472880
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // Event::Handler face, LAB_004727f0
    bool OnEvent(unsigned msgID) override;

    unsigned char m_CursorDrawFlag; // +0x330
    unsigned char Pad331[3];       // +0x331
    CNNTextControl* m_Text;           // +0x334
    CWinControl* m_OkayButton;        // +0x338
    CWinControl* m_OkayText;          // +0x33c
    CNNTextControl* m_Title;          // +0x340

private:
    // The dismiss sequence retail inlines three times: DAT_0066dc04 = 0, the
    // parent's slot 23 with (0x3006, 0, 0), FUN_004a7690(+0x330), slot 33 ReleaseMouse,
    // FUN_0043d2a0 on every child, slot 10 Destroy, delete.
    void Dismiss();
};

static_assert(sizeof(CNNError) == 0x344, "retail NN_Error is 0x344 bytes (operator_new 00474908)");
static_assert(offsetof(CNNError, m_CursorDrawFlag) == 0x330, "NN_Error +0x330");
static_assert(offsetof(CNNError, m_Text) == 0x334, "NN_Error +0x334 Text");
static_assert(offsetof(CNNError, m_OkayButton) == 0x338, "NN_Error +0x338 okay button");
static_assert(offsetof(CNNError, m_Title) == 0x340, "NN_Error +0x340 title");

// FUN_00473c00 (cdecl) -- unless one is registered, build an NN_Error under Parent, centre it,
// hide the title (flags &= 0xfc), set the explanation to Ids and capture the mouse. Returns at
// once.
void NNErrorOpen(unsigned ids, CWin3D* parent);
// FUN_00473ca0 (cdecl) -- FUN_0059d9c0("NN_Error").
CWin3D* NNErrorFind();
// FUN_00473cb0 (cdecl) -- NNErrorOpen's body, then pump frames (Sleep 10, FUN_005b0b60, server
// step, FUN_0059e080, draw) until the dialog is gone or the message queue sees WM_QUIT.
// bUpdateServer picks IServer::Update over the client/server run-permission handshake.
void NNErrorRunModal(unsigned ids, bool updateServer, CWin3D* parent);
// FUN_00473e00 (cdecl) -- true at once when an NN_Error is already up; otherwise raise one with
// the title shown and Message (narrow, converted with mbstowcs) as the explanation, pump frames
// until it goes away, and return DAT_0066dc04 == 0.
bool NNErrorRunModalMessage(char const* message);
