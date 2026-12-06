// Implementation of the "Edit Account" dialog: shows one account's characters, deletes them and
// bans or unbans the account.
//
// The class is declared in EditAccountDlg.h.
//
// Retail: FLServer.exe, class CEditAccountDlg.

#include "StdAfx.h"
#include "EditAccountDlg.h"
#include "AreYouSureDlg.h"
#include "RichEditText.h"
#include "FLServerApp.h"
#include "Server/PlayerDB.h"

// .text:00409200 — Account is not written.
CEditAccountDlg::CEditAccountDlg(CWnd* parent)
	: CDialog(IDD, parent)
{
}

// .text:00409390
void CEditAccountDlg::DoDataExchange(CDataExchange* dx)
{
	DDX_Control(dx, CONTROL_BANNED, m_BannedCheck);
	DDX_Control(dx, CONTROL_CHARACTER_LIST, m_CharacterList);
	DDX_Control(dx, CONTROL_DELETE_CHARACTER, m_DeleteCharacterButton);
	DDX_Control(dx, CONTROL_ACCOUNT_NAME, m_AccountNameEdit);
}

// Message map .rdata:0041cb70.
BEGIN_MESSAGE_MAP(CEditAccountDlg, CDialog)
	ON_LBN_SELCHANGE(CONTROL_CHARACTER_LIST, &CEditAccountDlg::OnSelChangeCharacterList) // 00409410
	ON_LBN_SELCANCEL(CONTROL_CHARACTER_LIST, &CEditAccountDlg::OnSelCancelCharacterList) // 00409420
	ON_BN_CLICKED(CONTROL_DELETE_CHARACTER, &CEditAccountDlg::OnDeleteCharacter)           // 004094e0
	ON_WM_MEASUREITEM()                                                // 00409610
	ON_BN_CLICKED(CONTROL_KICK_ACCOUNT, &CEditAccountDlg::OnKickAccount)               // 00409770
END_MESSAGE_MAP()

// .text:00409430
BOOL CEditAccountDlg::OnInitDialog()
{
	CDialog::OnInitDialog();
	LockServer();
	SetRichEditText(m_AccountNameEdit.m_hWnd, m_Account->GetName().c_str());
	std::list<CaseInsensitiveWString>::const_iterator character = m_Account->GetCharacters().begin();
	while (character != m_Account->GetCharacters().end())
	{
		m_CharacterList.AddItem(character->c_str(), 0);
		++character;
	}
	::SendMessageA(m_BannedCheck.m_hWnd, BM_SETCHECK, !m_Account->IsNotBanned(), 0);
	UnlockServer();
	return TRUE;
}

// .text:00409410
void CEditAccountDlg::OnSelChangeCharacterList()
{
	m_DeleteCharacterButton.EnableWindow(TRUE);
}

// .text:00409420
void CEditAccountDlg::OnSelCancelCharacterList()
{
	m_DeleteCharacterButton.EnableWindow(FALSE);
}

// .text:004094e0
void CEditAccountDlg::OnDeleteCharacter()
{
	CAreYouSureDlg confirm(nullptr);
	if (confirm.DoModal() != IDOK)
	{
		return;
	}
	const int selection = (int)::SendMessageA(m_CharacterList.m_hWnd, LB_GETCURSEL, 0, 0);
	if (selection <= -1)
	{
		return;
	}

	LockServer();
	CaseInsensitiveWString characterName;
	m_CharacterList.GetItemText(selection, characterName);
	g_Players.DeleteCharacterFromName(characterName);
	UnlockServer();
	::SendMessageA(m_CharacterList.m_hWnd, LB_DELETESTRING, selection, 0);
	m_DeleteCharacterButton.EnableWindow(FALSE);
}

// .text:00409610 — rows are as tall as the list box's regular font.
void CEditAccountDlg::OnMeasureItem(int idCtl, LPMEASUREITEMSTRUCT measureInfo)
{
	if (idCtl != CONTROL_CHARACTER_LIST)
	{
		CWnd::OnMeasureItem(idCtl, measureInfo);
		return;
	}
	CDC measureDC;
	measureDC.Attach(CreateCompatibleDC(nullptr));
	CFont* oldFont = measureDC.SelectObject(&m_CharacterList.GetRegularFont());
	TEXTMETRICA metrics;
	GetTextMetricsA(measureDC.m_hDC, &metrics);
	measureDC.SelectObject(oldFont);
	measureInfo->itemHeight = metrics.tmHeight;
}

// .text:004096e0 — the "Banned" box is applied only when it differs from the account's state
// (m_NotBanned equal to the check state means they disagree).
void CEditAccountDlg::OnOK()
{
	const bool banned = ::SendMessageA(m_BannedCheck.m_hWnd, BM_GETCHECK, 0, 0) != 0;
	LockServer();
	if (m_Account->IsNotBanned() == banned)
	{
		g_Players.LockAccountAccess(m_Account->GetMutableName());
		g_Players.BanAccount(m_Account->GetMutableName(), banned);
		g_Players.UnlockAccountAccess(m_Account->GetMutableName());
	}
	UnlockServer();
	CDialog::OnOK();
}

// .text:00409770 — "Kick Account From Server": applies the "Banned" box like OnOK, but with the
// account access lock taken unconditionally, then closes the dialog with IDCANCEL. Retail does
// nothing else here (no logout call of its own).
void CEditAccountDlg::OnKickAccount()
{
	LockServer();
	g_Players.LockAccountAccess(m_Account->GetMutableName());
	const bool banned = ::SendMessageA(m_BannedCheck.m_hWnd, BM_GETCHECK, 0, 0) != 0;
	if (m_Account->IsNotBanned() == banned)
	{
		g_Players.BanAccount(m_Account->GetMutableName(), banned);
	}
	g_Players.UnlockAccountAccess(m_Account->GetMutableName());
	UnlockServer();
	EndDialog(IDCANCEL);
}
