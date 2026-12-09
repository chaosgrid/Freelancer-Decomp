// The "Chat With Account" dialog (dialog 0x94): one modeless window per account, registered in
// a global map keyed by account name while it exists. Text typed into the input box is sent to
// the account's client as console chat; the account's private chat to the server arrives
// through Server.dll's g_PrivateChatHook.
//
// Created by CChoosePlayerDlg::OnOK, which sets the account name with AssignAccountName before
// Create.
//
// Retail: FLServer.exe, class CChatAccountDlg.

#pragma once

#include "Server/PlayerDB.h"

class CChatAccountDlg : public CDialog
{
public:
	enum { IDD = 0x94 };
	// Control ids of the dialog template.
	enum Control
	{
		CONTROL_INPUT = 1047,
		CONTROL_LOG = 1048,
		CONTROL_TITLE = 1049,
		CONTROL_CLOSE = 1053,
	};

	explicit CChatAccountDlg(CWnd* parent = nullptr);
	virtual ~CChatAccountDlg();

	// The open chat window of an account, or null.
	static CChatAccountDlg* FindByName(CaseInsensitiveWString& name);

	void AssignAccountName(CaseInsensitiveWString const& name) { m_AccountName.assign(name, 0, CaseInsensitiveWString::npos); }

private:
	CaseInsensitiveWString m_AccountName;

protected:
	virtual void DoDataExchange(CDataExchange* dx);
	virtual BOOL OnInitDialog();
	virtual void OnOK();
	virtual void OnCancel();

	afx_msg void OnMsgFilterInput(NMHDR* header, LRESULT* result);
	afx_msg void OnCloseButton();

	// Server.dll's g_PrivateChatHook, installed by OnInitDialog:
	// appends a player's private chat to the log of that account's chat window, if open.
	static void __cdecl OnPrivateChat(wchar_t* text, int clientID);

	DECLARE_MESSAGE_MAP()

private:
	CRichEditCtrl m_InputEdit;     // CONTROL_INPUT
	CRichEditCtrl m_LogEdit;       // CONTROL_LOG
	CRichEditCtrl m_TitleEdit;     // CONTROL_TITLE
};
