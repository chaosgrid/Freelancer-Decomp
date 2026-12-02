// The "Choose A Player" dialog (dialog 0x97 in ServerResources.dll): lists the characters
// logged in right now; OK (or a double click) opens the CChatAccountDlg of the selected
// character's account.
//
// Modeless: one static instance (g_ChoosePlayerDlg) that CFLServerApp's Chat > Player command
// creates or brings to front.
//
// Retail: FLServer.exe, class CChoosePlayerDlg (the name follows the dialog caption).

#pragma once

#include "FLListBox.h"

// Retail: ctor .text:00403850, dtor 00403800, scalar deleting dtor 004038b0, vtable
// .rdata:0041c3f8, message map .rdata:0041c1e8 (entries 0041c1a0). The Chat > Player command is
// .text:0040d1f0. No RTTI or string names the class.
class CChoosePlayerDlg : public CDialog
{
public:
	enum { IDD = 0x97 };

	explicit CChoosePlayerDlg(CWnd* parent = nullptr);

protected:
	virtual void DoDataExchange(CDataExchange* dx);
	virtual BOOL OnInitDialog();
	virtual void OnOK();
	virtual void OnCancel();

	afx_msg void OnDblClkPlayerList();
	afx_msg void OnMeasureItem(int idCtl, LPMEASUREITEMSTRUCT measureInfo);

	DECLARE_MESSAGE_MAP()

	CFLListBox m_PlayerList;   // +0x60 (CListBox part at +0x64), control 1057
};

// .data:00426028 — constructed by the static initializer .text:004037d0 (CRT XC table
// .data:00425098), destroyed through the atexit thunk .text:004037f0.
extern CChoosePlayerDlg g_ChoosePlayerDlg;
