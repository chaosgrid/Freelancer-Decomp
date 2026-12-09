// The universe chat dialog (dialog 0x92): a single modeless instance (g_UniverseChatDlg). Text
// typed into the input box goes out as universe chat; universe chat arrives through
// Server.dll's g_UniverseChatHook while the window exists.
//
// Opened by the app's universe chat command (FLServerApp.cpp).
//
// Retail: FLServer.exe, class CUniverseChatDlg.

#pragma once

class CUniverseChatDlg : public CDialog
{
public:
	enum { IDD = 0x92 };
	// Control ids of the dialog template.
	enum Control
	{
		CONTROL_INPUT = 1047,
		CONTROL_LOG = 1048,
		CONTROL_CLOSE = 1053,
	};

	explicit CUniverseChatDlg(CWnd* parent = nullptr);

protected:
	virtual void DoDataExchange(CDataExchange* dx);
	virtual BOOL OnInitDialog();
	virtual void OnOK();
	virtual void OnCancel();

	afx_msg void OnMsgFilterInput(NMHDR* header, LRESULT* result);
	afx_msg void OnCloseButton();
	afx_msg void OnClose();
	afx_msg void OnDestroy();

	// Server.dll's g_UniverseChatHook, installed by OnInitDialog and
	// cleared by OnDestroy: appends universe chat to g_UniverseChatDlg's log.
	static void __cdecl OnUniverseChat(wchar_t* text, int playerID);

	DECLARE_MESSAGE_MAP()

	CRichEditCtrl m_InputEdit;     // CONTROL_INPUT
	CRichEditCtrl m_LogEdit;       // CONTROL_LOG
};

extern CUniverseChatDlg g_UniverseChatDlg;
