// The mission or bar offer box that a Gf ScriptSequence raises: a text, a title chosen by the
// offer type, and Accept and Decline buttons or a single Close button. The answer goes to the
// owner's callback.
//
// Retail: freelancer.exe, class NN_OfferDialog.

#pragma once

#include "Interface/EventHandler.h"
#include "Interface/WinControl.h"
#include "Common/FmtStr.h"

#include <stddef.h>

struct FmtStr;
class CRichTextWin;

// The answer callback: answer 0 = Accept, 1 = Decline / Close / Escape.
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
    // Sets g_NNScreenUp; the destructor clears it.
    CNNOfferDialog();
    ~CNNOfferDialog() override;

    bool Create(CWin3D* newParent, void* data) override;
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    bool OnEvent(unsigned msgID) override;

    // Show text under the title of offer type with the buttons of that type (Accept / Decline /
    // Close, or Close2 alone); singleButton leaves only Accept, centred. Callers: the Gf
    // ScriptSequence.
    void Open(OfferDialogType type, FmtStr const* text, bool singleButton,
              NNOfferDialogCallback callback, void* context);

private:
    NNOfferDialogCallback m_Callback;
    void* m_Context;
    // 1: only the Accept button is shown and Escape does not answer.
    unsigned char m_SingleButton;
    CWinControl* m_AcceptButton;
    CWinControl* m_AcceptText;
    CWinControl* m_CloseButton;
    CWinControl* m_Title;
    CRichTextWin* m_OfferText;
    // The original has a dword here that nothing writes or reads.
    CWinControl* m_DeclineButton;
    CWinControl* m_DeclineText;
    CWinControl* m_Close2Button;
    CWinControl* m_CloseText;
};
