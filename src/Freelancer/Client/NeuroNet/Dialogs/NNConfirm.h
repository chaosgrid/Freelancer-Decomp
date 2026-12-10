// The yes / no confirmation box of the NeuroNet screens. Its answer goes to the parent's
// ProcessMessage as (WIN_MSG_CONFIRM_ANSWER, 1 = yes / 0 = no, 0).
//
// Retail: freelancer.exe, Client\nn\NN_LoadSave.cpp, class NN_Confirm.

#pragma once

#include "Interface/EventHandler.h"
#include "Interface/WinControl.h"

#include <stddef.h>

class CNNTextControl;

// The Create payload NNConfirmOpen / NNConfirmOpenFormatted build on their stacks: the question
// and the text style (never null by the time Create reads it).
struct NNConfirmPayload
{
    wchar_t const* Text; // handed to the text as TEXT_PROP_SET_TEXT
    char const* Style;   // the text control's style
};

class CNNConfirm : public CWinControl, public CEventHandler
{
public:
    CNNConfirm();
    ~CNNConfirm() override;

    // data is an NNConfirmPayload.
    bool Create(CWin3D* newParent, void* data) override;
    void Draw() override;
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    bool OnEvent(unsigned msgID) override;

private:
    CWinControl* m_Frame;
    CNNTextControl* m_Text;
    CWinControl* m_YesBox;
    CWinControl* m_NoBox;
    CWinControl* m_YesText;
    CWinControl* m_NoText;

private:
    // The answer sequence of every answer path: the parent's ProcessMessage with
    // (WIN_MSG_CONFIRM_ANSWER, yes, 0) when there is a parent, ReleaseMouse, then the window
    // tree deleted.
    void Answer(unsigned yes);
};

// Unless an NN_Confirm is up, build one under parent with text and style (null style ->
// "ConfirmText"), centre it (SetProperty WIN_PROP_PLACE_AT_OFFSET with {0,0,0}) and capture the
// mouse; returns it, or null when none was made. Callers: NN_LoadSave, NN_Pause::DoAction and
// NN_LoadSave::SaveGame (style "ConfirmText").
CWin3D* NNConfirmOpen(CWin3D* parent, wchar_t const* text, char const* style);

// The same box with IDS_CONFIRM_DELETE_FORMAT formatted (swprintf) with name, and style
// defaulting to "ConfirmPlayerText". Returns nothing.
void NNConfirmOpenFormatted(CWin3D* parent, wchar_t const* name, char const* style);
