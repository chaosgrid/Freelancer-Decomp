// The NeuroNet modal question box: a text-entry prompt, a yes / no prompt or a two-choice prompt
// with caller-supplied button captions, on a framed panel with an exit box.
//
// Raised and pumped by RunTextEntry, RunYesNo and RunChoice.
//
// Retail: freelancer.exe, class NN_Prompt.

#pragma once

// Three modes, chosen by the Create payload's Mode:
//   PROMPT_MODE_TEXT_ENTRY -- m_PromptText, the m_PromptEdit CRichTextEditWin and one "PromptOk";
//   PROMPT_MODE_YES_NO -- a yes/no prompt with the ids-captioned m_PromptYes (0x4dc) /
//   m_PromptNo (0x4dd);
//   PROMPT_MODE_CHOICE -- a two-choice prompt whose button captions the caller supplies as RDLs.
// Every mode also gets the "PromptFrame" chrome and the m_PromptExit X box.

#include "Interface/EventHandler.h"
#include "Interface/WinControl.h"
#include "Common/RenderDisplayList.h"

#include <stddef.h>
#include <string>

class RenderDisplayList;
class CRichTextEditWin;
class CRichTextWin;
class CRichTextWireButtonControl;

// The kind of NN_Prompt and its buttons.
enum PromptMode : int
{
    PROMPT_MODE_TEXT_ENTRY = 0, // a password edit and OK
    PROMPT_MODE_YES_NO = 1,     // "YES" / "NO"
    PROMPT_MODE_CHOICE = 2,     // two buttons with the caller's captions
};

// The answer NN_Prompt writes to its result slot.
enum PromptAnswer : int
{
    PROMPT_ANSWER_CANCEL = 0,        // No, Escape or the X box
    PROMPT_ANSWER_YES = 1,           // OK / Yes, or Enter
    PROMPT_ANSWER_FIRST_CHOICE = 2,  // a choice prompt's first button
    PROMPT_ANSWER_SECOND_CHOICE = 3, // a choice prompt's second button
};

// The Create payload (three dwords on the caller's stack).
struct NNPromptPayload
{
    int YesToolTipIDs; // the OK / Yes box's tool tip; 0 keeps the default (see Create)
    int NoToolTipIDs;  // the No box's tool tip
    PromptMode Mode;
};

class CNNPrompt : public CWinControl, public CEventHandler
{
public:
    // Unlike CNNError there is no client timing pause.
    CNNPrompt();
    ~CNNPrompt() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Draw() override;
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    bool OnEvent(unsigned msgID) override;

    // A list {CStyleNode(styleID)}, then the ids text; only when that loads is m_PromptText
    // cleared and given the list.
    void SetPromptIDs(unsigned ids, unsigned short styleID);
    // m_PromptText cleared, CStyleNode(styleID), then every node of text.
    void SetPromptRdl(RenderDisplayList const* text, unsigned short styleID);
    // which 0 is the Yes box, 1 the No box: its caption cleared, CStyleNode(TEXT_STYLE_BUTTON),
    // CJustifyNode(TEXT_JUSTIFY_CENTER), then every node of caption.
    void SetButtonRdl(int which, RenderDisplayList const* caption);

    CRichTextEditWin* GetPromptEdit() const { return m_PromptEdit; }
    void SetEditText(std::wstring* value) { m_EditText = value; }
    void SetResult(PromptAnswer* value) { m_Result = value; }

    // PROMPT_MODE_TEXT_ENTRY. Raise (or reuse) the NN_Prompt, centre it, show ids in style
    // TEXT_STYLE_PROMPT_ENTRY, seed the edit with *text, point the dialog at *text and at a local result, capture
    // the mouse, then pump frames until it is gone. False when the message pump sees WM_QUIT;
    // otherwise result == PROMPT_ANSWER_YES (OK or Enter). text is not null-tested.
    static bool RunTextEntry(unsigned ids, std::wstring* text, bool updateServer,
                             int okToolTipIDs);

    // PROMPT_MODE_YES_NO, the same loop. True only when the answer was PROMPT_ANSWER_YES.
    static bool RunYesNo(unsigned ids, unsigned short styleID, bool updateServer,
                         int yesToolTipIDs, int noToolTipIDs);

    // PROMPT_MODE_CHOICE, the same loop with RDL text and captions. False on WM_QUIT or when the
    // dialog was closed without a choice (PROMPT_ANSWER_CANCEL: the X box, USER_CANCEL or
    // USER_NO); PROMPT_ANSWER_FIRST_CHOICE -> *outChoice = 0, PROMPT_ANSWER_SECOND_CHOICE ->
    // *outChoice = 1; true. Any other result (PROMPT_ANSWER_YES, from WIN_MSG_ENTER) returns
    // true and leaves *outChoice alone.
    static bool RunChoice(RenderDisplayList const* text, unsigned short styleID,
                          RenderDisplayList const* yesCaption, RenderDisplayList const* noCaption,
                          int* outChoice, bool updateServer);

private:
    // The original has a byte here that nothing writes or reads.
    // The original has a byte here that the constructor zeroes; nothing reads it.
    PromptAnswer* m_Result;
    std::wstring* m_EditText;
    PromptMode m_Mode;
    CRichTextWin* m_PromptText;
    CRichTextEditWin* m_PromptEdit;
    CWinControl* m_PromptExit;
    CRichTextWireButtonControl* m_PromptNo;
    CRichTextWireButtonControl* m_PromptYes;

private:
    // The edit-text copy of every close path.
    void CopyEditText();
    // The close of every answer path: release the mouse, delete the window.
    void Close();
};
