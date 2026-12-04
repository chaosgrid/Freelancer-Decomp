// Implementation of the "Create Account" dialog (declared in CreateAccountDlg.h; unused in
// retail and here).
//
// Retail: FLServer.exe, class CCreateAccountDlg.

#include "StdAfx.h"

#include <wchar.h>

#include "CreateAccountDlg.h"
#include "ErrorDlg.h"
#include "FLServerApp.h"           // LockServer / UnlockServer
#include "RichEditText.h"
#include "Server/PlayerDB.h"    // Players, CaseInsensitiveWString

// .text:00406fb0
CCreateAccountDlg::CCreateAccountDlg(CWnd* parent)
	: CDialog(IDD, parent)
	, m_CreatedAccount(nullptr)
{
}

// .text:004070f0
void CCreateAccountDlg::DoDataExchange(CDataExchange* dx)
{
	DDX_Control(dx, CONTROL_NAME, m_NameEdit);
	DDX_Control(dx, CONTROL_PASSWORD, m_PasswordEdit);
}

// .rdata:0041c728: no entries.
BEGIN_MESSAGE_MAP(CCreateAccountDlg, CDialog)
END_MESSAGE_MAP()

// .text:00407140 — an empty name just closes the dialog. Otherwise the name is lower-cased and
// the account created under the server lock; on success the password is set and the dialog
// closes (still inside the lock), on failure CErrorDlg is shown and the dialog stays open.
void CCreateAccountDlg::OnOK()
{
	wchar_t nameText[0x40];
	wchar_t passwordText[0x40];
	GetRichEditText(m_NameEdit.m_hWnd, nameText, sizeof(nameText));
	GetRichEditText(m_PasswordEdit.m_hWnd, passwordText, sizeof(passwordText));
	if (wcslen(nameText) == 0)
	{
		CDialog::OnOK();
		return;
	}
	_wcslwr(nameText);

	CaseInsensitiveWString accountName;
	accountName.assign(nameText, wcslen(nameText));
	CaseInsensitiveWString password;
	password.assign(passwordText, wcslen(passwordText));

	LockServer();
	const bool created = g_Players.CreateAccount(accountName);
	if (created)
	{
		m_CreatedAccount = g_Players.FindAccountFromName(accountName);
		g_Players.SetAccountPassword(accountName, password);
		CDialog::OnOK();
	}
	UnlockServer();

	if (!created)
	{
		CErrorDlg error(nullptr);
		error.DoModal();
	}
}
