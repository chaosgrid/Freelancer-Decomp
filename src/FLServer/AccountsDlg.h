// The "Manage Accounts & Characters" dialog (dialog 0x93): lists every account with its
// characters below it, and edits or deletes accounts and characters.
//
// Account rows carry the CAccount pointer as item data; character rows carry their 1-based
// position below the account row.
//
// Retail: FLServer.exe, class CAccountsDlg.

#pragma once

#include "FLListBox.h"

class CAccount;

class CAccountsDlg : public CDialog
{
public:
	enum { IDD = 0x93 };
	// Control ids of the dialog template.
	enum Control
	{
		CONTROL_DELETE_CHARACTER = 2,
		CONTROL_DELETE_ACCOUNT = 3,
		CONTROL_EDIT_ACCOUNT = 1029,
		CONTROL_ACCOUNT_LIST = 1040,
		CONTROL_BANNED_LABEL = 1045,
	};

	explicit CAccountsDlg(CWnd* parent = nullptr);

	// Refills the list from Players' account map.
	void RefreshAccountList();
	// Colour (banned red / admin green), bold and italic (logged in) of a row.
	void UpdateAccountStyle(CAccount* account);

protected:
	virtual void DoDataExchange(CDataExchange* dx);
	virtual BOOL OnInitDialog();

	afx_msg void OnMeasureItem(int idCtl, LPMEASUREITEMSTRUCT measureInfo);
	afx_msg void OnSelChangeList();
	afx_msg void OnEditAccount();
	afx_msg void OnDblClkList();
	afx_msg void OnDeleteCharacter();
	afx_msg void OnDeleteAccount();
	afx_msg HBRUSH OnCtlColor(CDC* dc, CWnd* wnd, UINT ctlColor);

	DECLARE_MESSAGE_MAP()

	CButton m_DeleteAccountButton;   // CONTROL_DELETE_ACCOUNT
	// The original has a CButton here that no control is bound to; nothing reads it.
	CButton m_DeleteCharacterButton; // CONTROL_DELETE_CHARACTER
	CStatic m_BannedLabel;           // CONTROL_BANNED_LABEL
	CButton m_EditAccountButton;     // CONTROL_EDIT_ACCOUNT
	CFLListBox m_AccountList;        // CONTROL_ACCOUNT_LIST
};
