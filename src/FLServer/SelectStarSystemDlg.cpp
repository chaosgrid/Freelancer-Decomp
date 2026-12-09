// Implementation of the "Select A Star System" dialog: lists the systems with players and
// opens the chat window of the selected one.
//
// The class is declared in SelectStarSystemDlg.h.
//
// Retail: FLServer.exe, class CSelectStarSystemDlg.

#include "StdAfx.h"

#include "SelectStarSystemDlg.h"
#include "ChatSystemDlg.h"
#include "StarSystemList.h"

// Constants local to this file.
namespace
{
	// Control id of the list box (ServerResources.dll dialog 150).
	const int SYSTEM_LIST_ID = 1040;
} // namespace

// .text:004061e0 (static initializer: ctor with a null parent, then atexit(00406200)).
CSelectStarSystemDlg g_SelectStarSystemDlg;

// Retail: 0x00406260
CSelectStarSystemDlg::CSelectStarSystemDlg(CWnd* parent)
	: CDialog(IDD, parent)
{
}

// Retail: 0x004062e0
void CSelectStarSystemDlg::DoDataExchange(CDataExchange* dx)
{
	DDX_Control(dx, SYSTEM_LIST_ID, m_SystemList);
}

// Message map .rdata:0041c4e8.
BEGIN_MESSAGE_MAP(CSelectStarSystemDlg, CDialog)
	ON_LBN_DBLCLK(SYSTEM_LIST_ID, &CSelectStarSystemDlg::OnDblClkSystemList)
	ON_WM_MEASUREITEM()
END_MESSAGE_MAP()

// .text:00406450 — a double click is the virtual OnOK.
void CSelectStarSystemDlg::OnDblClkSystemList()
{
	OnOK();
}

// Fills the list with every system that has at least one player.
// Retail: 0x00406340
BOOL CSelectStarSystemDlg::OnInitDialog()
{
	CDialog::OnInitDialog();
	FillStarSystemList(1, &m_SystemList);
	return TRUE;
}

// The dialog is modeless: Cancel destroys the window.
// Retail: 0x00406360
void CSelectStarSystemDlg::OnCancel()
{
	DestroyWindow();
}

// Opens (or brings to front) the chat window of the selected system (the
// row's item data), then destroys this window; with no selection only the window is destroyed.
// Retail takes no server lock here.
// Retail: 0x00406370
void CSelectStarSystemDlg::OnOK()
{
	const int selection = (int)::SendMessage(m_SystemList.m_hWnd, LB_GETCURSEL, 0, 0);
	if (selection > -1)
	{
		const unsigned int systemID =
			(unsigned int)::SendMessage(m_SystemList.m_hWnd, LB_GETITEMDATA, selection, 0);
		CChatSystemDlg* chat = CChatSystemDlg::FindBySystem(systemID);
		if (chat == nullptr)
		{
			chat = new CChatSystemDlg(nullptr);
			chat->SetSystemID(systemID);
			chat->Create(CChatSystemDlg::IDD, nullptr);
			chat->ShowWindow(SW_SHOW);
		}
		else
		{
			chat->ShowWindow(SW_SHOW);
			::BringWindowToTop(chat->m_hWnd);
		}
	}
	DestroyWindow();
}

// List rows are as tall as the list's regular font.
// Retail: 0x00406460
void CSelectStarSystemDlg::OnMeasureItem(int idCtl, LPMEASUREITEMSTRUCT measureInfo)
{
	if (idCtl != SYSTEM_LIST_ID)
	{
		CDialog::OnMeasureItem(idCtl, measureInfo);
		return;
	}
	CDC measureDC;
	measureDC.Attach(CreateCompatibleDC(nullptr));
	CFont* oldFont = measureDC.SelectObject(&m_SystemList.GetRegularFont());
	TEXTMETRICA metrics;
	measureDC.GetTextMetrics(&metrics);
	measureDC.SelectObject(oldFont);
	measureInfo->itemHeight = metrics.tmHeight;
}
