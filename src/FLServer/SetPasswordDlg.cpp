// Implementation of the "Set Password" dialog (declared in SetPasswordDlg.h).
//
// Retail: FLServer.exe, class CSetPasswordDlg.

#include "StdAfx.h"
#include "SetPasswordDlg.h"
#include "OperationCompleteDlg.h"
#include "RichEditText.h"
#include "FLServerApp.h"
#include "Server/PlayerDB.h"

// Retail: 0x00415af0
CSetPasswordDlg::CSetPasswordDlg(CWnd* parent)
	: CDialog(IDD, parent)
	, m_Account(nullptr)
{
}

// Retail: 0x00415bd0
void CSetPasswordDlg::DoDataExchange(CDataExchange* dx)
{
	DDX_Control(dx, CONTROL_PASSWORD, m_PasswordEdit);
}

// No entries.
// Retail: 0x0041e4d0
BEGIN_MESSAGE_MAP(CSetPasswordDlg, CDialog)
END_MESSAGE_MAP()

// .text:00415c10
void CSetPasswordDlg::OnOK()
{
	wchar_t text[0x400];
	GetRichEditText(m_PasswordEdit.m_hWnd, text, sizeof(text));
	LockServer();
	{
		CaseInsensitiveWString password(text);
		g_Players.SetAccountPassword(m_Account->Name, password);
	}
	UnlockServer();

	COperationCompleteDlg done(nullptr);
	done.DoModal();
	CDialog::OnOK();
}
