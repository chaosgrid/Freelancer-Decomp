// The mission or bar offer box that a Gf ScriptSequence raises: a text, a title chosen by the
// offer type, and Accept and Decline buttons or a single Close button. The answer goes to the
// owner's callback.
//
// RTTI NN_OfferDialog : WinControl, Event::Handler.
//
// Retail: freelancer.exe, class NN_OfferDialog.

#pragma once

// WINFACTORY<NN_OfferDialog> DAT_00672108 "NN_OfferDialog": static init LAB_004a60f0 (ctor
// FUN_004a6960, atexit LAB_004a6110 -> FUN_00579380), Create FUN_004a69d0 (operator_new(0x364),
// the ctor inlined).
//
// vftable 0x005d443c (45 slots) -- WinControl's with these overrides:
//   0 FUN_004a6120 (scalar deleting dtor around FUN_004a6140), 9 FUN_004a61b0 Create,
//   42 LAB_004a6590 SetProperty.
// IDataViewOwner face vftable 0x005d442c; Event::Handler face +0x32c vftable 0x005d4424
// (LAB_004a6600).
//
// Layout:
//   +0x000 WinControl (0x32c)
//   +0x32c Event::Handler vptr
//   +0x330 the answer callback, +0x334 its context (FUN_004a6630)
//   +0x338 1: only the Accept button is shown and Escape does not answer
//   +0x33c OfferDialogAcceptButton (WireButtonControl), +0x340 OfferDialogAcceptText
//   +0x344 OfferDialogCloseButton (ButtonControl), +0x348 OfferDialogTitle
//   +0x34c OfferDialogOfferText (RichTextWin), +0x350 never written
//   +0x354 OfferDialogDeclineButton, +0x358 OfferDialogDeclineText
//   +0x35c OfferDialogClose2Button, +0x360 OfferDialogCloseText
//   size 0x364

#include "Interface/EventHandler.h"
#include "Interface/WinControl.h"
#include "Common/FmtStr.h"

#include <stddef.h>

struct FmtStr;
class CRichTextWin;

// The answer callback (cdecl): Answer 0 = Accept, 1 = Decline / Close / Escape.
typedef void(__cdecl* NNOfferDialogCallback)(void* context, int answer);

// The offer type of CNNOfferDialog::Open: the title ("MISSION", "BRIBE", "RUMOR", "INFO") and
// the buttons.
enum OfferDialogType : int
{
    OFFER_DIALOG_MISSION = 0,      // Accept / Decline
    OFFER_DIALOG_BRIBE = 1,        // Accept / Decline
    OFFER_DIALOG_RUMOR = 2,        // Close
    OFFER_DIALOG_INFO_OFFER = 3,   // "INFO" with Accept / Decline
    OFFER_DIALOG_INFO = 4,         // "INFO" with Close: the info box of an info entry
};

class CNNOfferDialog : public CWinControl, public CEventHandler
{
public:
    // Inlined into FUN_004a69d0: DAT_0067dcc8 = 1.
    CNNOfferDialog();
    // FUN_004a6140: DAT_0067dcc8 = 0.
    ~CNNOfferDialog() override;

    // slot 9 FUN_004a61b0 (RET 8)
    bool Create(CWin3D* newParent, void* data) override;
    // slot 42 LAB_004a6590 (RET 0xc)
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // Event::Handler face, LAB_004a6600 (RET 4)
    bool OnEvent(unsigned msgID) override;

    // FUN_004a6630 (thiscall, RET 0x14) -- show Text under the title of offer Type with the
    // buttons of that type (Accept / Decline / Close, or Close2 alone); bSingleButton leaves
    // only Accept, centred. Callers: the Gf ScriptSequence 0x00455256 / 0x00455980.
    void Open(OfferDialogType type, FmtStr const* text, bool singleButton,
              NNOfferDialogCallback callback, void* context);

private:
    // Member offsets in the comments are the original's; the port leaves out the unused members noted below.
    NNOfferDialogCallback m_Callback; // +0x330
    void* m_Context;                   // +0x334
    unsigned char m_SingleButton;     // +0x338
    CWinControl* m_AcceptButton;        // +0x33c
    CWinControl* m_AcceptText;          // +0x340
    CWinControl* m_CloseButton;         // +0x344
    CWinControl* m_Title;               // +0x348
    CRichTextWin* m_OfferText;          // +0x34c
    // The original has a dword here (+0x350) that nothing writes or reads.
    CWinControl* m_DeclineButton;       // +0x354
    CWinControl* m_DeclineText;         // +0x358
    CWinControl* m_Close2Button;        // +0x35c
    CWinControl* m_CloseText;           // +0x360
};
