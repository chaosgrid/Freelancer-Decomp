// Implementation of the "Server Information..." dialog (declared in ServerInfoDlg.h; unused in
// retail and here).
//
// Retail: FLServer.exe, class CServerInfoDlg.

#include "StdAfx.h"

#include "ServerInfoDlg.h"

// Constants local to this file.
namespace
{
	// SetTimer id and period used by OnCreate.
	const UINT_PTR INFO_TIMER_ID = 0x2000;
	const UINT INFO_TIMER_PERIOD = 2000;
} // namespace

// Retail: 0x004074c0
CServerInfoDlg::CServerInfoDlg(CWnd* parent)
	: CDialog(IDD, parent)
{
}

// Retail: 0x004075b0
void CServerInfoDlg::DoDataExchange(CDataExchange* dx)
{
	DDX_Control(dx, CONTROL_INFO_TREE, m_InfoTree);
}

// Message map .rdata:0041c8f0.
BEGIN_MESSAGE_MAP(CServerInfoDlg, CDialog)
	ON_WM_CLOSE()
	ON_WM_TIMER()
	ON_WM_CREATE()
	ON_WM_SIZE()
END_MESSAGE_MAP()

// .text:004075f0 — closing only hides the window.
void CServerInfoDlg::OnClose()
{
	ShowWindow(SW_HIDE);
}

// The timer does nothing.
// Retail: 0x004079c0
void CServerInfoDlg::OnTimer(UINT_PTR idEvent)
{
	Default();
}

// After the default creation starts a 2-second timer.
// Retail: 0x004079d0
int CServerInfoDlg::OnCreate(LPCREATESTRUCT createInfo)
{
	if ((int)Default() == -1)
	{
		return -1;
	}
	::SetTimer(m_hWnd, INFO_TIMER_ID, INFO_TIMER_PERIOD, nullptr);
	return 0;
}

// Keeps the tree's left/top margin on the right and bottom too.
// Retail: 0x00407a00
void CServerInfoDlg::OnSize(UINT type, int width, int height)
{
	Default();
	if (!IsWindow(GetSafeHwnd()) || !IsWindow(m_InfoTree.GetSafeHwnd()))
	{
		return;
	}
	RECT client;
	::GetClientRect(m_hWnd, &client);
	RECT treeRect;
	::GetWindowRect(m_InfoTree.m_hWnd, &treeRect);
	ScreenToClient(&treeRect);
	const int treeHeight = client.bottom - 2 * treeRect.top - client.top;
	const int treeWidth = client.right - 2 * treeRect.left - client.left;
	m_InfoTree.SetWindowPos(nullptr, 0, 0, treeWidth, treeHeight,
		SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}
