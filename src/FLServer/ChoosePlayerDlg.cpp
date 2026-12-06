// Implementation of the "Choose A Player" dialog: lists the logged-in characters and opens the
// chat window of the selected one's account.
//
// The class is declared in ChoosePlayerDlg.h.
//
// Retail: FLServer.exe, class CChoosePlayerDlg.

#include "StdAfx.h"

#include "ChoosePlayerDlg.h"
#include "ChatAccountDlg.h"
#include "FLServerApp.h"          // LockServer / UnlockServer
#include "Server/PlayerDB.h"   // Players, CAccount, CaseInsensitiveWString

// Constants local to this file.
namespace
{
	// Control id of the list box (ServerResources.dll dialog 151).
	const int PLAYER_LIST_ID = 1057;
} // namespace

// .text:004037d0 (static initializer: ctor with a null parent, then atexit(004037f0)).
CChoosePlayerDlg g_ChoosePlayerDlg;

// .text:00403850
CChoosePlayerDlg::CChoosePlayerDlg(CWnd* parent)
	: CDialog(IDD, parent)
{
}

// .text:004038d0
void CChoosePlayerDlg::DoDataExchange(CDataExchange* dx)
{
	DDX_Control(dx, PLAYER_LIST_ID, m_PlayerList);
}

// Message map .rdata:0041c1a0.
BEGIN_MESSAGE_MAP(CChoosePlayerDlg, CDialog)
	ON_LBN_DBLCLK(PLAYER_LIST_ID, &CChoosePlayerDlg::OnDblClkPlayerList)
	ON_WM_MEASUREITEM()
END_MESSAGE_MAP()

// .text:00403930 — a double click is the virtual OnOK.
void CChoosePlayerDlg::OnDblClkPlayerList()
{
	OnOK();
}

// .text:00403940 — under the server lock, adds the active character name of every player
// session 1..maxPlayers (retail reads Players+0x4 on every iteration) to the list.
BOOL CChoosePlayerDlg::OnInitDialog()
{
	CDialog::OnInitDialog();
	LockServer();
	for (unsigned int sessionID = 1; sessionID <= g_Players.GetMaxPlayerCount(); ++sessionID)
	{
		const wchar_t* name = g_Players.GetActiveCharacterName(sessionID);
		if (name != nullptr)
		{
			m_PlayerList.AddItem(name, 0);
		}
	}
	UnlockServer();
	return TRUE;
}

// .text:00403990 — the dialog is modeless: Cancel destroys the window.
void CChoosePlayerDlg::OnCancel()
{
	DestroyWindow();
}

// .text:004039a0 — opens (or brings to front) the chat window of the selected character's
// account, then destroys this window; with no selection only the window is destroyed.
void CChoosePlayerDlg::OnOK()
{
	const int selection = (int)::SendMessage(m_PlayerList.m_hWnd, LB_GETCURSEL, 0, 0);
	if (selection > -1)
	{
		CaseInsensitiveWString characterName;
		m_PlayerList.GetItemText(selection, characterName);
		LockServer();
		CAccount* account = g_Players.FindAccountFromCharacterName(characterName);
		if (account != nullptr)
		{
			CChatAccountDlg* chat = CChatAccountDlg::FindByName(account->GetMutableName());
			if (chat == nullptr)
			{
				chat = new CChatAccountDlg(nullptr);
				chat->m_AccountName.assign(account->GetName(), 0, CaseInsensitiveWString::npos);
				chat->Create(CChatAccountDlg::IDD, nullptr);
				chat->ShowWindow(SW_SHOW);
			}
			else
			{
				chat->ShowWindow(SW_SHOW);
				::BringWindowToTop(chat->m_hWnd);
			}
		}
		UnlockServer();
	}
	DestroyWindow();
}

// .text:00403b00 — list rows are as tall as the list's regular font.
void CChoosePlayerDlg::OnMeasureItem(int idCtl, LPMEASUREITEMSTRUCT measureInfo)
{
	if (idCtl != PLAYER_LIST_ID)
	{
		CDialog::OnMeasureItem(idCtl, measureInfo);
		return;
	}
	CDC measureDC;
	measureDC.Attach(CreateCompatibleDC(nullptr));
	CFont* oldFont = measureDC.SelectObject(&m_PlayerList.m_RegularFont);
	TEXTMETRICA metrics;
	measureDC.GetTextMetrics(&metrics);
	measureDC.SelectObject(oldFont);
	measureInfo->itemHeight = metrics.tmHeight;
}
