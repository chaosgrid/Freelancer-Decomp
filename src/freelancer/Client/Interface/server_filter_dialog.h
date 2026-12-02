// ServerFilterDialog: the modal box PageServerSelect's "m_SetFilter" button opens over the server
// list. It edits the page's ServerFilter in place and keeps a copy to put back on cancel.
// RTTI .?AVServerFilterDialog@@ : WinControl.
//
// Retail: freelancer.exe, class ServerFilterDialog.

#pragma once

// COL 0x005efe30.
//
// WINFACTORY<ServerFilterDialog> DAT_0067a444 "ServerFilterDialog": static init LAB_005626e0,
// Create FUN_00563900 (operator new(0x39c), the ctor inlined).
//
// vftable 0x005e20ec (45 slots) -- WinControl's with the overrides below; slot 0 is
// FUN_00562f40 (scalar deleting dtor). The IDataViewOwner face (+0x7c, 0x005e20e0) keeps
// WinControl's entries.
//
// Only row 0 ("ping") has an edit box.

#include "Interface/server_filter.h"
#include "Interface/wincontrol_base.h"

#include <stddef.h>

class CRichTextEditWin;
class CRichTextWin;

// DAT_00614828 -- one 0x20-byte description per row, five rows (filled mostly by the static
// initializer LAB_00562750). The toggle is placed at {X, Y, Z}, the label at
// {labelX, Y + 0.015, Z}, the edit box at {dataX, Y + 0.015, Z}, each plus the dialog's +0xa8
// offset.
struct ServerFilterRowDesc
{
    float y;                  // +0x00
    float z;                  // +0x04
    float x;                  // +0x08
    float labelX;             // +0x0c
    float dataX;              // +0x10
    unsigned char hasData;   // +0x14 -- build "FilterData%d"; the label is 0.28 wide, else 0.38
    unsigned labelIDs;        // +0x18
    int toolTipIDs;           // +0x1c -- the toggle's two tooltip ids and the label's m_IDsAlt
};

// +0x338 element, 0xc bytes (ctor LAB_00562a40 / dtor LAB_00562a50 zero all three).
struct ServerFilterDialogRow
{
    // FUN_00562a60 (thiscall on the row, RET 8) -- "FilterCheck%d" / "FilterLabel%d" /
    // "FilterData%d" under Dialog, then the row counter DAT_006148c8 raised.
    void Build(CWinControl* dialog, ServerFilterRowDesc const& desc);

    CWinControl* m_Check = nullptr;      // +0x0 -- ToggleButtonControl
    CRichTextWin* m_Label = nullptr;     // +0x4
    CRichTextEditWin* m_Data = nullptr;  // +0x8 -- null unless the row description has one
};

class CServerFilterDialog : public CWinControl  // retail: ServerFilterDialog
{
public:
    // Inlined into FUN_00563900.
    CServerFilterDialog();
    // FUN_00562f60.
    ~CServerFilterDialog() override;

    // slot 9 FUN_005631c0 (RET 8); Data is the ServerFilter* to edit.
    bool Create(CWin3D* newParent, void* data) override;
    // slot 19 FUN_005635a0 (RET 4)
    bool MouseEvent(Win3DMouseEvent const* event) override;
    // slot 20 FUN_00563530 (RET 8)
    bool KeyEvent(unsigned key, unsigned char* modifiers) override;
    // slot 23 FUN_00563630 (RET 0xc)
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    // slot 42 FUN_005636d0 (RET 0xc)
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    CWinControl* m_OkButton;                 // +0x32c "FilterOk" (RichTextWireButtonControl)
    CWinControl* m_CancelButton;             // +0x330 "FilterCancel" (ButtonControl)
    CRichTextWin* m_Title;                   // +0x334 "FilterTitle"
    ServerFilterDialogRow m_Rows[5];       // +0x338
    CServerFilter* m_Target;                 // +0x374 the caller's filter, edited live
    CServerFilter m_Backup;                  // +0x378 assigned back on every cancel path

private:
    // FUN_00562fd0 -- the five toggles and the ping box into *Target.
    void ReadControls();
    // FUN_005630f0 -- *Target into the five toggles and the ping box.
    void WriteControls();
    // The close every exit path inlines in retail (four copies).
    void Close();

    CServerFilterDialog(CServerFilterDialog const&) = delete;
    CServerFilterDialog& operator=(CServerFilterDialog const&) = delete;
};

static_assert(sizeof(void*) != 4 || sizeof(CServerFilterDialog) == 0x39c,
              "retail CServerFilterDialog is 0x39c bytes (operator_new 0x00563919)");
static_assert(sizeof(void*) != 4 || offsetof(CServerFilterDialog, m_Rows) == 0x338,
              "CServerFilterDialog +0x338");
static_assert(sizeof(void*) != 4 || offsetof(CServerFilterDialog, m_Target) == 0x374,
              "CServerFilterDialog +0x374");
static_assert(sizeof(void*) != 4 || offsetof(CServerFilterDialog, m_Backup) == 0x378,
              "CServerFilterDialog +0x378");

// FUN_005637b0 (cdecl) -- build a ServerFilterDialog under Parent for Filter, centre it, capture
// the mouse and pump frames while one is registered. False only when the message pump sees
// WM_QUIT; true otherwise, including when the factory failed. Caller: PageServerSelect.
bool ServerFilterDialogRun(CWin3D* parent, CServerFilter* filter);
