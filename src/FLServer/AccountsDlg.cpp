// Implementation of the "Manage Accounts & Characters" dialog: fills the list from Players'
// account map, styles the rows (banned, admin, logged in) and handles edit and delete.
//
// The class is declared in AccountsDlg.h.
//
// Retail: FLServer.exe, class CAccountsDlg.

#include "StdAfx.h"
#include "AccountsDlg.h"
#include "AreYouSureDlg.h"
#include "EditAccountDlg.h"
#include "FLServerApp.h"
#include "Server/PlayerDB.h"

// Constants local to this file.
namespace
{
	// Character rows store their distance below the account row (1, 2, ...); account rows
	// store the CAccount pointer. Retail tells them apart with an unsigned `<= 0x80`.
	const DWORD_PTR MAX_CHARACTER_ROW_DATA = 0x80;
} // namespace

// Retail: 0x00412aa0
CAccountsDlg::CAccountsDlg(CWnd* parent)
	: CDialog(IDD, parent)
{
}

// Retail: 0x00412b90
void CAccountsDlg::DoDataExchange(CDataExchange* dx)
{
	DDX_Control(dx, CONTROL_DELETE_ACCOUNT, m_DeleteAccountButton);
	DDX_Control(dx, CONTROL_DELETE_CHARACTER, m_DeleteCharacterButton);
	DDX_Control(dx, CONTROL_BANNED_LABEL, m_BannedLabel);
	DDX_Control(dx, CONTROL_EDIT_ACCOUNT, m_EditAccountButton);
	DDX_Control(dx, CONTROL_ACCOUNT_LIST, m_AccountList);
}

// Message-map entries .rdata:0041dec8 (the AFX_MSGMAP at 0041df88 points here).
BEGIN_MESSAGE_MAP(CAccountsDlg, CDialog)
	ON_WM_MEASUREITEM()                             // 00412c50
	ON_LBN_SELCHANGE(CONTROL_ACCOUNT_LIST, &CAccountsDlg::OnSelChangeList) // 00412f00
	ON_BN_CLICKED(CONTROL_EDIT_ACCOUNT, &CAccountsDlg::OnEditAccount)      // 00413030
	ON_LBN_DBLCLK(CONTROL_ACCOUNT_LIST, &CAccountsDlg::OnDblClkList)       // 00413180
	ON_BN_CLICKED(CONTROL_DELETE_CHARACTER, &CAccountsDlg::OnDeleteCharacter)     // 00413190
	ON_BN_CLICKED(CONTROL_DELETE_ACCOUNT, &CAccountsDlg::OnDeleteAccount)       // 00413380
	ON_WM_CTLCOLOR()                                // 00413440
END_MESSAGE_MAP()

// .text:00412c30
BOOL CAccountsDlg::OnInitDialog()
{
	CDialog::OnInitDialog();
	RefreshAccountList();
	return TRUE;
}

// Rows are as tall as the list box's regular font.
// Retail: 0x00412c50
void CAccountsDlg::OnMeasureItem(int idCtl, LPMEASUREITEMSTRUCT measureInfo)
{
	if (idCtl != CONTROL_ACCOUNT_LIST)
	{
		CDialog::OnMeasureItem(idCtl, measureInfo);
		return;
	}
	CDC measureDC;
	measureDC.Attach(CreateCompatibleDC(nullptr));
	CFont* oldFont = measureDC.SelectObject(&m_AccountList.GetRegularFont());
	TEXTMETRICA metrics;
	measureDC.GetTextMetrics(&metrics);
	measureDC.SelectObject(oldFont);
	measureInfo->itemHeight = metrics.tmHeight;
}

// Retail: 0x00412d20
void CAccountsDlg::UpdateAccountStyle(CAccount* account)
{
	bool bold;
	if (!account->NotBanned)
	{
		m_AccountList.SetItemColor((DWORD_PTR)account, RGB(0xff, 0, 0));
		bold = true;
	}
	else if (account->Admin)
	{
		m_AccountList.SetItemColor((DWORD_PTR)account, RGB(0, 0x80, 0));
		bold = true;
	}
	else
	{
		m_AccountList.RemoveItemColor((DWORD_PTR)account);
		bold = false;
	}
	m_AccountList.SetItemBold((DWORD_PTR)account, bold);
	m_AccountList.SetItemItalic((DWORD_PTR)account, account->ClientID != 0);
	::InvalidateRect(m_hWnd, nullptr, TRUE);
}

// Retail: 0x00412d90
void CAccountsDlg::RefreshAccountList()
{
	const HWND list = m_AccountList.m_hWnd;
	const LRESULT selection = ::SendMessageA(list, LB_GETCURSEL, 0, 0);
	::SendMessageA(list, LB_GETTOPINDEX, 0, 0); // result unused in retail
	::SendMessageA(list, LB_RESETCONTENT, 0, 0);
	LockServer();
	std::map<CaseInsensitiveWString, CAccount*>::const_iterator it = g_Players.GetAccountNameMap().begin();
	while (it != g_Players.GetAccountNameMap().end())
	{
		CAccount* account = it->second;
		m_AccountList.AddItem(account->Name.c_str(), (DWORD_PTR)account);
		DWORD_PTR row = 1;
		std::list<CaseInsensitiveWString>::const_iterator character = account->Characters.begin();
		while (character != account->Characters.end())
		{
			wchar_t line[0x400] = L"    ";
			wcscat_s(line, character->c_str());
			m_AccountList.AddItem(line, row);
			++character;
			++row;
		}
		UpdateAccountStyle(account);
		++it;
	}
	::SendMessageA(list, LB_SETTOPINDEX, (WPARAM)selection, 0);
	::SendMessageA(list, LB_SETCURSEL, (WPARAM)selection, 0);
	UnlockServer();
}

// Retail: 0x00412f00
void CAccountsDlg::OnSelChangeList()
{
	const HWND list = m_AccountList.m_hWnd;
	int selection = (int)::SendMessageA(list, LB_GETCURSEL, 0, 0);
	if (selection <= -1)
	{
		m_DeleteCharacterButton.EnableWindow(FALSE);
		m_EditAccountButton.EnableWindow(FALSE);
		m_DeleteAccountButton.EnableWindow(FALSE);
		return;
	}

	m_AccountList.SetFocus();
	const DWORD_PTR data = (DWORD_PTR)::SendMessageA(list, LB_GETITEMDATA, selection, 0);
	DWORD_PTR accountData;
	if (data <= MAX_CHARACTER_ROW_DATA)
	{
		accountData = (DWORD_PTR)::SendMessageA(list, LB_GETITEMDATA, selection - data, 0);
	}
	else
	{
		accountData = data;
	}

	const int last = (int)::SendMessageA(list, LB_GETCOUNT, 0, 0) - 1;
	if (selection > last)
	{
		selection = last;
	}
	const DWORD_PTR selectedData = (DWORD_PTR)::SendMessageA(list, LB_GETITEMDATA, selection, 0);
	if (selection > 0 && selectedData > MAX_CHARACTER_ROW_DATA && selectedData != accountData)
	{
		--selection;
	}
	::SendMessageA(list, LB_SETCURSEL, selection, 0);

	if (data <= MAX_CHARACTER_ROW_DATA)
	{
		m_DeleteCharacterButton.EnableWindow(TRUE);
		m_EditAccountButton.EnableWindow(TRUE);
		m_DeleteAccountButton.EnableWindow(FALSE);
	}
	else
	{
		m_DeleteCharacterButton.EnableWindow(FALSE);
		m_EditAccountButton.EnableWindow(TRUE);
		m_DeleteAccountButton.EnableWindow(TRUE);
	}
}

// Retail: 0x00413030
void CAccountsDlg::OnEditAccount()
{
	const HWND list = m_AccountList.m_hWnd;
	const int selection = (int)::SendMessageA(list, LB_GETCURSEL, 0, 0);
	if (selection <= -1)
	{
		return;
	}
	const DWORD_PTR data = (DWORD_PTR)::SendMessageA(list, LB_GETITEMDATA, selection, 0);
	DWORD_PTR accountData;
	if (data <= MAX_CHARACTER_ROW_DATA)
	{
		accountData = (DWORD_PTR)::SendMessageA(list, LB_GETITEMDATA, selection - data, 0);
	}
	else
	{
		accountData = (DWORD_PTR)::SendMessageA(list, LB_GETITEMDATA, selection, 0);
	}

	CEditAccountDlg dlg(nullptr);
	dlg.SetAccount(reinterpret_cast<CAccount*>(accountData));
	dlg.DoModal();
	RefreshAccountList();
	OnSelChangeList();
}

// Retail: 0x00413180
void CAccountsDlg::OnDblClkList()
{
	OnEditAccount();
}

// Retail: 0x00413190
void CAccountsDlg::OnDeleteCharacter()
{
	CAreYouSureDlg confirm(nullptr);
	if (confirm.DoModal() != IDOK)
	{
		return;
	}
	const int selection = (int)::SendMessageA(m_AccountList.m_hWnd, LB_GETCURSEL, 0, 0);
	if (selection <= -1)
	{
		return;
	}

	CaseInsensitiveWString characterName;
	m_AccountList.GetItemText(selection, characterName);
	// The row reads "    <name>": drop the indent.
	wchar_t row[0x400];
	wcscpy_s(row, characterName.c_str());
	const wchar_t* name = row + wcslen(L"    ");
	characterName.assign(name, wcslen(name));

	LockServer();
	CAccount* account = g_Players.FindAccountFromCharacterName(characterName);
	g_Players.LockAccountAccess(account->Name);
	g_Players.DeleteCharacterFromName(characterName);
	g_Players.UnlockAccountAccess(account->Name);
	UnlockServer();

	::SendMessageA(m_AccountList.m_hWnd, LB_DELETESTRING, selection, 0);
	m_DeleteCharacterButton.EnableWindow(FALSE);
	RefreshAccountList();
	OnSelChangeList();
}

// Retail: 0x00413380
void CAccountsDlg::OnDeleteAccount()
{
	CAreYouSureDlg confirm(nullptr);
	if (confirm.DoModal() != IDOK)
	{
		return;
	}
	const int selection = (int)::SendMessageA(m_AccountList.m_hWnd, LB_GETCURSEL, 0, 0);
	if (selection <= -1)
	{
		return;
	}
	LockServer();
	CAccount* account = reinterpret_cast<CAccount*>(::SendMessageA(m_AccountList.m_hWnd, LB_GETITEMDATA, selection, 0));
	g_Players.DeleteAccount(account->Name);
	UnlockServer();
	RefreshAccountList();
	OnSelChangeList();
}

// The "* Red accounts are banned" label is drawn red.
// Retail: 0x00413440
HBRUSH CAccountsDlg::OnCtlColor(CDC* dc, CWnd* wnd, UINT ctlColor)
{
	HBRUSH brush = CDialog::OnCtlColor(dc, wnd, ctlColor);
	if (wnd == &m_BannedLabel)
	{
		dc->SetTextColor(RGB(0xff, 0, 0));
	}
	return brush;
}
