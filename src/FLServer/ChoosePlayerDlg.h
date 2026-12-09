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

	CFLListBox m_PlayerList;   // control 1057
};

// The one instance, constructed at startup.
extern CChoosePlayerDlg g_ChoosePlayerDlg;
