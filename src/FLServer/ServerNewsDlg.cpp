// Implementation of the "Edit Server News" dialog: edits the message of the day, saves it and
// passes it to Players.SetMOTD.
//
// The class is declared in ServerNewsDlg.h.
//
// Retail: FLServer.exe, class CServerNewsDlg.

#include "StdAfx.h"
#include "ServerNewsDlg.h"
#include "RichEditText.h"
#include "Motd.h"
#include "FLServerApp.h"
#include "Server/PlayerDB.h"

// Constants local to this file.
namespace
{
	// EM_EXLIMITTEXT limit and EM_GETTEXTEX byte count used by the dialog (0x1400).
	const int NEWS_TEXT_BYTES = 0x1400;
} // namespace

// Retail: 0x00413560
CServerNewsDlg::CServerNewsDlg(CWnd* parent)
	: CDialog(IDD, parent)
{
}

// Retail: 0x004135e0
void CServerNewsDlg::DoDataExchange(CDataExchange* dx)
{
	DDX_Control(dx, CONTROL_NEWS, m_NewsEdit);
}

// No entries.
// Retail: 0x0041e078
BEGIN_MESSAGE_MAP(CServerNewsDlg, CDialog)
END_MESSAGE_MAP()

// .text:00413730
BOOL CServerNewsDlg::OnInitDialog()
{
	CDialog::OnInitDialog();
	LockServer();
	::SendMessageA(m_NewsEdit.m_hWnd, EM_EXLIMITTEXT, 0, NEWS_TEXT_BYTES);
	SetRichEditText(m_NewsEdit.m_hWnd, g_Motd.c_str());
	UnlockServer();
	return TRUE;
}

// Retail: 0x00413620
void CServerNewsDlg::OnOK()
{
	wchar_t text[NEWS_TEXT_BYTES];
	GetRichEditText(m_NewsEdit.m_hWnd, text, NEWS_TEXT_BYTES);
	LockServer();
	g_Motd = text;
	SaveMotd();
	g_Players.SetMOTD(g_Motd);
	UnlockServer();
	CDialog::OnOK();
}

// Retail: 0x00413780
void ApplyServerNews()
{
	LockServer();
	g_Players.SetMOTD(g_Motd);
	UnlockServer();
}
