// The "Edit Account" dialog (dialog 141): shows one account's name and characters, deletes
// characters and bans or unbans the account.
//
// Opened modally by CAccountsDlg::OnEditAccount, which calls SetAccount before DoModal.
//
// Retail: FLServer.exe, class CEditAccountDlg.

#pragma once

#include "FLListBox.h"

class CAccount;

class CEditAccountDlg : public CDialog
{
public:
	enum { IDD = 141 };
	// Control ids of the dialog template.
	enum Control
	{
		CONTROL_ACCOUNT_NAME = 1037,
		CONTROL_CHARACTER_LIST = 1040,
		CONTROL_DELETE_CHARACTER = 1041,
		CONTROL_BANNED = 1044,
		CONTROL_KICK_ACCOUNT = 1045,
	};

	explicit CEditAccountDlg(CWnd* parent = nullptr);

protected:
	virtual void DoDataExchange(CDataExchange* dx);
	virtual BOOL OnInitDialog();
	virtual void OnOK();

	afx_msg void OnSelChangeCharacterList();
	afx_msg void OnSelCancelCharacterList();
	afx_msg void OnDeleteCharacter();
	afx_msg void OnMeasureItem(int idCtl, LPMEASUREITEMSTRUCT measureInfo);
	afx_msg void OnKickAccount();

	DECLARE_MESSAGE_MAP()

private:
	CButton m_BannedCheck;          // CONTROL_BANNED, "Banned"
	CFLListBox m_CharacterList;      // CONTROL_CHARACTER_LIST
	CButton m_DeleteCharacterButton; // CONTROL_DELETE_CHARACTER
	// The original has a CButton here that no control is bound to; nothing reads it.
	CRichEditCtrl m_AccountNameEdit; // CONTROL_ACCOUNT_NAME

	// Set by the creator before DoModal; the constructor leaves it uninitialised, as in the
	// original.
	CAccount* m_Account;

public:
	void SetAccount(CAccount* value) { m_Account = value; }
};
