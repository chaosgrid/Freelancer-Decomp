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

	CFLListBox m_SystemList;   // control 1040; item data = system id
};

// The one instance, constructed at startup.
extern CSelectStarSystemDlg g_SelectStarSystemDlg;
