// The yes / no confirmation box of the NeuroNet screens. Its answer goes to the parent's slot 23
// as (0x3006, 1 = yes / 0 = no, 0).
//
// RTTI NN_Confirm : WinControl, Event::Handler. The class lives in retail's NN_LoadSave.cpp (its
// FDUMP names that file).
//
// Retail: freelancer.exe, Client\nn\NN_LoadSave.cpp, class NN_Confirm.

#pragma once

// WINFACTORY<NN_Confirm> DAT_00671ee8 "NN_Confirm": static init LAB_004882d0 (FUN_00488db0,
// atexit LAB_004882f0 -> FUN_00579380), Create FUN_00488e20 (operator_new(0x348), WinControl
// ctor FUN_0059f860, the three vptrs, slot 9 with the payload; on failure the scalar deleting
// dtor).
//
// vftable 0x005d22e4 (45 slots), scalar deleting dtor FUN_00488300. Slot 11 LAB_00488950 only
// jumps to FUN_005a17b0 (WinControl's own Update body), so the port does not override it.
// IDataViewOwner face +0x7c vftable 0x005d22d8; Event::Handler face +0x32c vftable 0x005d22d0
// (LAB_00488700).
//
// Layout:
//   +0x000 WinControl (0x32c), +0x32c Event::Handler vptr
//   +0x330 "Confirm_deleteBox" (StaticControl), +0x334 "Confirm_delTxt" (TextControl),
//   +0x338 "Confirm_delBtnYes" / +0x33c "Confirm_delBtnNo" (WireButtonControl),
//   +0x340 / +0x344 their captions (TextControl)
//   size 0x348

#include "Interface/event_handler.h"
#include "Interface/wincontrol_base.h"

#include <stddef.h>

class CNNTextControl;

// The slot 9 payload FUN_004889e0 / FUN_00488a80 build on their stacks: the question and the
// text style (never null by the time Create reads it).
struct NNConfirmPayload
{
    wchar_t const* text; // +0x00, handed to the text as property 0x1d
    char const* style;   // +0x04, the text control's style
};

class CNNConfirm : public CWinControl, public CEventHandler
{
public:
    // Inlined into FUN_00488e20: WinControl ctor and the vptrs, nothing else.
    CNNConfirm();
    // FUN_00488320
    ~CNNConfirm() override;

    // slot 9 FUN_004883b0 (RET 8); Data is an NNConfirmPayload.
    bool Create(CWin3D* newParent, void* data) override;
    // slot 13 FUN_00488960
    void Draw() override;
    // slot 23 LAB_004887d0 (RET 0xc)
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    // slot 42 LAB_00488800 (RET 0xc)
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // Event::Handler face, LAB_00488700 (RET 4)
    bool OnEvent(unsigned msgID) override;

    CWinControl* m_Frame;   // +0x330
    CNNTextControl* m_Text; // +0x334
    CWinControl* m_YesBox;  // +0x338
    CWinControl* m_NoBox;   // +0x33c
    CWinControl* m_YesText; // +0x340
    CWinControl* m_NoText;  // +0x344

private:
    // The answer sequence retail inlines four times: the
    // parent's slot 23 with (0x3006, bYes, 0) when there is a parent, slot 33 ReleaseMouse,
    // FUN_0043d2a0 on every child, slot 10 Destroy, the scalar deleting dtor.
    void Answer(unsigned yes);
};

static_assert(sizeof(void*) != 4 || sizeof(CNNConfirm) == 0x348,
              "retail NN_Confirm is 0x348 bytes (operator_new 00488e3f)");
static_assert(sizeof(void*) != 4 || offsetof(CNNConfirm, m_Frame) == 0x330, "NN_Confirm +0x330");
static_assert(sizeof(void*) != 4 || offsetof(CNNConfirm, m_YesBox) == 0x338, "NN_Confirm +0x338");
static_assert(sizeof(void*) != 4 || offsetof(CNNConfirm, m_NoText) == 0x344, "NN_Confirm +0x344");

// FUN_004889e0 (cdecl) -- unless an NN_Confirm is up (FUN_0059d9c0), build one under Parent with
// Text and Style (null Style -> "ConfirmText"), centre it (slot 42 (0x42, &{0,0,0}, 0)) and
// capture the mouse; returns it, or null when none was made. Callers: NN_LoadSave,
// NN_Pause::DoAction; NN_LoadSave::SaveGame inlines the same body (style "ConfirmText"), ported
// as a call.
CWin3D* NNConfirmOpen(CWin3D* parent, wchar_t const* text, char const* style);

// FUN_00488a80 (cdecl) -- the same box with ids 0x75c formatted (swprintf) with Name, and Style
// defaulting to "ConfirmPlayerText". Returns nothing.
void NNConfirmOpenFormatted(CWin3D* parent, wchar_t const* name, char const* style);
