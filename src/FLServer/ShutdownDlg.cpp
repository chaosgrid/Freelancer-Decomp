// Implementation of the "Please wait while the server shuts down..." dialog: polls the app's
// worker thread with a timer and closes when it has finished.
//
// The class is declared in ShutdownDlg.h.
//
// Retail: FLServer.exe, class CShutdownDlg.

#include "StdAfx.h"
#include "ShutdownDlg.h"
#include "FLServerApp.h"

// Constants local to this file.
namespace
{
	// SetTimer id used by OnInitDialog and tested by OnTimer.
	const UINT_PTR SHUTDOWN_POLL_TIMER_ID = 0x3001;
} // namespace

// Retail: 0x00415e40
CShutdownDlg::CShutdownDlg(CWnd* parent)
	: CDialog(IDD, parent)
	, m_WaitThread(WAIT_STARTUP_THREAD)
{
}

// Empty in retail.
// Retail: 0x00415ea0
void CShutdownDlg::DoDataExchange(CDataExchange* dx)
{
	CDialog::DoDataExchange(dx);
}

// Message map .rdata:0041e5d8.
BEGIN_MESSAGE_MAP(CShutdownDlg, CDialog)
	ON_WM_TCARD()
	ON_WM_TIMER()
END_MESSAGE_MAP()

// .text:00415ee0 — starts the one-second poll timer and centres the box over the main window.
BOOL CShutdownDlg::OnInitDialog()
{
	CDialog::OnInitDialog();
	::SetTimer(m_hWnd, SHUTDOWN_POLL_TIMER_ID, 1000, nullptr);

	RECT mainRect;
	RECT dlgRect;
	::GetWindowRect(g_App->m_pMainWnd->m_hWnd, &mainRect);
	::GetWindowRect(m_hWnd, &dlgRect);
	const int y = (mainRect.top + mainRect.bottom - (dlgRect.bottom - dlgRect.top)) / 2;
	const int x = (mainRect.left + mainRect.right - (dlgRect.right - dlgRect.left)) / 2;
	SetWindowPos(nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER);
	return TRUE;
}

// Swallows WM_TCARD.
// Retail: 0x00415f80
void CShutdownDlg::OnTCard(UINT action, DWORD actionData)
{
}

// Retail: 0x00415f90
void CShutdownDlg::OnTimer(UINT_PTR idEvent)
{
	if (idEvent != SHUTDOWN_POLL_TIMER_ID)
	{
		Default(); // CWnd::OnTimer inline
		return;
	}

	bool done;
	if (m_WaitThread == WAIT_STARTUP_THREAD)
	{
		done = g_App->PollStartupThread();
	}
	else if (m_WaitThread == WAIT_SHUTDOWN_THREAD)
	{
		done = g_App->PollShutdownThread();
	}
	else
	{
		return;
	}

	if (done)
	{
		EndDialog(0);
	}
}
