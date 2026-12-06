// The "Edit Account" dialog (dialog 141): shows one account's name and characters, deletes
// characters and bans or unbans the account.
//
// Opened modally by CAccountsDlg::OnEditAccount, which sets Account before DoModal.
//
// Retail: FLServer.exe, class CEditAccountDlg.

#pragma once

#include "FLListBox.h"

class CAccount;

// Retail: ctor .text:00409200, dtor 00409300, scalar deleting dtor 004092e0, vtable
// .rdata:0041cc08, message map 0041cc00 (entries 0041cb70). CAccountsDlg::OnEditAccount is
// .text:00413030.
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
	CButton m_BannedCheck;          // +0x60,  control 1044 "Banned"
	CFLListBox m_CharacterList;      // +0xa0,  control 1040 (CListBox subobject at +0xa4)
	CButton m_DeleteCharacterButton; // +0x140, control 1041
	CButton Field_0x180;           // +0x180, never DDX-bound or read in retail
	CRichEditCtrl m_AccountNameEdit; // +0x1c0, control 1037

	// Set by the creator before DoModal; the retail ctor leaves it uninitialised.
	CAccount* m_Account; // +0x200

public:
	void SetAccount(CAccount* value) { m_Account = value; }
};
