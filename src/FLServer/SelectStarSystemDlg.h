// The "Select A Star System" dialog (dialog 0x96 in ServerResources.dll): lists the star
// systems that have at least one player in them; OK (or a double click) opens the
// CChatSystemDlg of the selected system.
//
// Modeless: one static instance (g_SelectStarSystemDlg) that CFLServerApp's Chat > Star System
// command creates or brings to front.
//
// Retail: FLServer.exe, class CSelectStarSystemDlg (the name follows the dialog caption).

#pragma once

#include "FLListBox.h"

// Retail: ctor .text:00406260, dtor 00406210, scalar deleting dtor 004062c0, vtable
// .rdata:0041c538, message map .rdata:0041c530 (entries 0041c4e8). The Chat > Star System
// command is .text:0040d250. No RTTI or string names the class.
class CSelectStarSystemDlg : public CDialog
{
public:
	enum { IDD = 0x96 };

	explicit CSelectStarSystemDlg(CWnd* parent = nullptr);

protected:
	virtual void DoDataExchange(CDataExchange* dx);
	virtual BOOL OnInitDialog();
	virtual void OnOK();
	virtual void OnCancel();

	afx_msg void OnDblClkSystemList();
	afx_msg void OnMeasureItem(int idCtl, LPMEASUREITEMSTRUCT measureInfo);

	DECLARE_MESSAGE_MAP()

	CFLListBox m_SystemList;   // +0x60 (CListBox part at +0x64), control 1040; item data = system id
};

// .data:00426140 — constructed by the static initializer .text:004061e0 (CRT XC table
// .data:004250c0), destroyed through the atexit thunk .text:00406200.
extern CSelectStarSystemDlg g_SelectStarSystemDlg;
