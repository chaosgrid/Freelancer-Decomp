// The "Star System Chat" dialog (dialog 0x95): one modeless window per star system, registered
// in a global map keyed by system id while it exists. Text typed into the input box goes out as
// system chat; the system's chat arrives through Server.dll's g_SystemChatHook.
//
// Created by CSelectStarSystemDlg::OnOK, which calls SetSystemID before Create.
//
// Retail: FLServer.exe, class CChatSystemDlg.

#pragma once

class CChatSystemDlg : public CDialog
{
public:
	enum { IDD = 0x95 };
	// Control ids of the dialog template.
	enum Control
	{
		CONTROL_INPUT = 1047,
		CONTROL_LOG = 1048,
		CONTROL_TITLE = 1049,
		CONTROL_CLOSE = 1053,
	};

	explicit CChatSystemDlg(CWnd* parent = nullptr);
	virtual ~CChatSystemDlg();

	// The open chat window of a system, or null.
	static CChatSystemDlg* FindBySystem(unsigned int systemID);

	void SetSystemID(unsigned int value) { m_SystemID = value; }

private:
	unsigned int m_SystemID;       // 0xffffffff until the creator sets it

protected:
	virtual void DoDataExchange(CDataExchange* dx);
	virtual BOOL OnInitDialog();
	virtual void OnOK();
	virtual void OnCancel();

	afx_msg void OnMsgFilterInput(NMHDR* header, LRESULT* result);
	afx_msg void OnCloseButton();

	// Server.dll's g_SystemChatHook, installed by OnInitDialog:
	// appends a system's chat to the log of that system's chat window, if open.
	static void __cdecl OnSystemChat(wchar_t* text, int systemID);

	DECLARE_MESSAGE_MAP()

private:
	CRichEditCtrl m_InputEdit;     // CONTROL_INPUT
	CRichEditCtrl m_LogEdit;       // CONTROL_LOG
	CRichEditCtrl m_TitleEdit;     // CONTROL_TITLE
};
