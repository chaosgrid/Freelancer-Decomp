// CServerFilterDialog: the modal box CPageServerSelect's "m_SetFilter" button opens over the
// server list. It edits the page's CServerFilter in place and keeps a copy to put back on
// cancel.
//
// Retail: freelancer.exe, class ServerFilterDialog.

#pragma once

// Only row 0 ("ping") has an edit box.

#include "ServerFilter.h"
#include "WinControl.h"

#include <stddef.h>

class CRichTextEditWin;
class CRichTextWin;

// One description per row, five rows. The toggle is placed at {x, y, z}, the label at
// {LabelX, y + 0.015, z}, the edit box at {DataX, y + 0.015, z}, each plus the dialog's
// Offset.
struct ServerFilterRowDesc
{
    float y;
    float z;
    float x;
    float LabelX;
    float DataX;
    unsigned char HasData;   // build "FilterData%d"; the label is 0.28 wide, else 0.38
    unsigned LabelIDs;
    int ToolTipIDs;           // the toggle's two tooltip ids and the label's IDsAlt
};

// One row of the dialog: the toggle, its label and the optional edit box.
struct ServerFilterDialogRow
{
    // "FilterCheck%d" / "FilterLabel%d" / "FilterData%d" under dialog, then the row counter
    // raised.
    void Build(CWinControl* dialog, ServerFilterRowDesc const& desc);

    CWinControl* Check = nullptr;      // CNNToggleButtonControl
    CRichTextWin* Label = nullptr;
    CRichTextEditWin* Edit = nullptr;  // null unless the row description has one
};

class CServerFilterDialog : public CWinControl  // retail: ServerFilterDialog
{
public:
    CServerFilterDialog();
    ~CServerFilterDialog() override;

    // data is the CServerFilter* to edit.
    bool Create(CWin3D* newParent, void* data) override;
    bool MouseEvent(Win3DMouseEvent const* event) override;
    bool KeyEvent(unsigned key, unsigned char* modifiers) override;
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

private:
    CWinControl* m_OkButton;                 // "FilterOk" (CRichTextWireButtonControl)
    CWinControl* m_CancelButton;             // "FilterCancel" (CNNButtonControl)
    CRichTextWin* m_Title;                   // "FilterTitle"
    ServerFilterDialogRow m_Rows[5];
    CServerFilter* m_Target;                 // the caller's filter, edited live
    CServerFilter m_Backup;                  // assigned back on every cancel path

private:
    // The five toggles and the ping box into *m_Target.
    void ReadControls();
    // *m_Target into the five toggles and the ping box.
    void WriteControls();
    // The close every exit path takes.
    void Close();

    CServerFilterDialog(CServerFilterDialog const&) = delete;
    CServerFilterDialog& operator=(CServerFilterDialog const&) = delete;
};

// Build a CServerFilterDialog under parent for filter, centre it, capture
// the mouse and pump frames while one is registered. False only when the message pump sees
// WM_QUIT; true otherwise, including when the factory failed. Caller: CPageServerSelect.
bool ServerFilterDialogRun(CWin3D* parent, CServerFilter* filter);
