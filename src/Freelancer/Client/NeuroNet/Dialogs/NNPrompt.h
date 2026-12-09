// The NeuroNet modal question box: a text-entry prompt, a yes / no prompt or a two-choice prompt
// with caller-supplied button captions, on a framed panel with an exit box.
//
// Raised and pumped by FUN_00473f70 (mode 0), FUN_004740f0 (mode 1) and FUN_00474260 (mode 2).
//
// Retail: freelancer.exe, class NN_Prompt.

#pragma once

// RTTI .?AVNN_Prompt@@ : WinControl, Event::Handler. Three modes, chosen by the Create payload's third dword (+0x33c):
//   0 -- a text-entry prompt: "m_PromptText", the "m_PromptEdit" RichTextEditWin and one "PromptOk";
//   1 -- a yes/no prompt with the ids-captioned "m_PromptYes" (0x4dc) / "m_PromptNo" (0x4dd);
//   2 -- a two-choice prompt whose button captions the caller supplies as RDLs.
// Every mode also gets the "PromptFrame" chrome and the "m_PromptExit" X box.
//
// WINFACTORY<NN_Prompt> DAT_0066db44 "NN_Prompt": static init LAB_004729d0 (FUN_004749c0 +
// atexit LAB_004729f0 -> FUN_00579380), Create FUN_00474a30 (operator_new(0x354)).
//
// vftable 0x005d07bc -- WinControl's with these overrides:
//   0 FUN_00472a00 (scalar deleting dtor around FUN_00472a20), 9 FUN_00472ab0 Create,
//   13 FUN_00488960 Draw, 23 LAB_00473240 ProcessMessage, 42 LAB_00473420 SetProperty.
// Event::Handler face +0x32c vftable 0x005d07a4 (LAB_00473070).
//
// Layout:
//   +0x000 WinControl (0x32c), +0x32c Event::Handler vptr
//   +0x330 byte, never written; +0x331 byte, ctor 0, never read
//   +0x334 int* result slot, +0x338 std::wstring* edit-text destination, +0x33c mode
//   +0x340 "m_PromptText" (RichTextWin), +0x344 "m_PromptEdit" (RichTextEditWin, mode 0 only)
//   +0x348 "m_PromptExit" (ButtonControl), +0x34c "m_PromptNo", +0x350 "PromptOk" / "m_PromptYes"
//   (RichTextWireButtonControl)
//   size 0x354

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
    int YesToolTipIDs; // [0] -- the OK / Yes box's tool tip; 0 keeps the default (see Create)
    int NoToolTipIDs;  // [1] -- the No box's tool tip
    PromptMode Mode;   // [2] -- +0x33c
};

class CNNPrompt : public CWinControl, public CEventHandler
{
public:
    // Inlined into FUN_00474a30: also ++DAT_0067dccc. Unlike NN_Error there is no FUN_0042d6c0.
    CNNPrompt();
    // FUN_00472a20
    ~CNNPrompt() override;

    // slot 9 FUN_00472ab0
    bool Create(CWin3D* newParent, void* data) override;
    // slot 13 FUN_00488960
    void Draw() override;
    // slot 23 LAB_00473240
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    // slot 42 LAB_00473420
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // Event::Handler face, LAB_00473070
    bool OnEvent(unsigned msgID) override;

    // FUN_00473770 (RET 8) -- a list {StyleNode(StyleId)}, then the ids text (FUN_0057da40);
    // only when that loads is m_PromptText cleared and given the list.
    void SetPromptIDs(unsigned ids, unsigned short styleID);
    // FUN_004738e0 (RET 8) -- m_PromptText cleared, StyleNode(StyleId), then every node of Text.
    void SetPromptRdl(RenderDisplayList const* text, unsigned short styleID);
    // FUN_00473970 (RET 8) -- Which 0 is the Yes box, 1 the No box: its caption cleared,
    // StyleNode(0x828b), JustifyNode(1), then every node of Caption.
    void SetButtonRdl(int which, RenderDisplayList const* caption);

    CRichTextEditWin* GetPromptEdit() const { return m_PromptEdit; }
    void SetEditText(std::wstring* value) { m_EditText = value; }
    void SetResult(PromptAnswer* value) { m_Result = value; }

    // FUN_00473f70 (cdecl) -- mode 0. Raise (or reuse) the NN_Prompt, centre it, show Ids in style
    // 0x5c12, seed the edit with *Text, point the dialog at *Text and at a local result, capture the
    // mouse, then pump frames until it is gone. False when the message pump sees WM_QUIT; otherwise
    // result == 1 (OK or event 0x13). Text is not null-tested.
    static bool RunTextEntry(unsigned ids, std::wstring* text, bool updateServer,
                             int okToolTipIDs);

    // FUN_004740f0 (cdecl) -- mode 1, the same loop. True only when the answer was Yes (result 1).
    static bool RunYesNo(unsigned ids, unsigned short styleID, bool updateServer,
                         int yesToolTipIDs, int noToolTipIDs);

    // FUN_00474260 (cdecl) -- mode 2, the same loop with RDL text and captions. False on WM_QUIT
    // or when the dialog was closed without a choice (result 0: the X box or events 0xf / 0x12);
    // Yes (result 2) -> *OutChoice = 0, No (result 3) -> *OutChoice = 1; true. Any other result
    // (1, from ProcessMessage 0xf004) returns true and leaves *OutChoice alone.
    static bool RunChoice(RenderDisplayList const* text, unsigned short styleID,
                          RenderDisplayList const* yesCaption, RenderDisplayList const* noCaption,
                          int* outChoice, bool updateServer);

private:
    // Member offsets in the comments are the original's; the port leaves out the unused members noted below.
    // The original has a byte here (+0x330) that nothing writes or reads.
    // The original has a byte here (+0x331) that the constructor zeroes; nothing reads it.
    PromptAnswer* m_Result;                // +0x334
    std::wstring* m_EditText;               // +0x338
    PromptMode m_Mode;                      // +0x33c
    CRichTextWin* m_PromptText;              // +0x340
    CRichTextEditWin* m_PromptEdit;          // +0x344
    CWinControl* m_PromptExit;               // +0x348
    CRichTextWireButtonControl* m_PromptNo;  // +0x34c
    CRichTextWireButtonControl* m_PromptYes; // +0x350

private:
    // Port-only helper for the edit-text copy retail inlines at every close path.
    void CopyEditText();
    // Port-only helper for the close retail inlines at 0x0047312b / 0x004731f3 / 0x0047330b /
    // 0x004733d0 / 0x004734ff / 0x004736b4: release the mouse, delete the window.
    void Close();
};
