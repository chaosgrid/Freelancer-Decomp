// The "Star System Chat" dialog (dialog 0x95): one modeless window per star system, registered
// in a global map keyed by system id while it exists. Text typed into the input box goes out as
// system chat; the system's chat arrives through Server.dll's g_pSystemChatHook.
//
// Created by CSelectStarSystemDlg::OnOK, which sets SystemId before Create.
//
// Retail: FLServer.exe, class CChatSystemDlg.

#pragma once

// Retail: ctor .text:004161d0 (0x124 bytes), dtor 00416290, scalar deleting dtor 00416270,
// vtable .rdata:0041e760, message map 0041e758 (entries 0041e710); the window map is
// .data:00429e34. CSelectStarSystemDlg::OnOK is .text:00406370.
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
	unsigned int m_SystemID;       // +0x60, 0xffffffff until the creator sets it

protected:
	virtual void DoDataExchange(CDataExchange* dx);
	virtual BOOL OnInitDialog();
	virtual void OnOK();
	virtual void OnCancel();

	afx_msg void OnMsgFilterInput(NMHDR* header, LRESULT* result);
	afx_msg void OnCloseButton();

	// Server.dll's g_pSystemChatHook, installed by OnInitDialog:
	// appends a system's chat to the log of that system's chat window, if open.
	static void __cdecl OnSystemChat(wchar_t* text, int systemID);

	DECLARE_MESSAGE_MAP()

private:
	CRichEditCtrl m_InputEdit;     // +0x64, control 1047
	CRichEditCtrl m_LogEdit;       // +0xa4, control 1048
	CRichEditCtrl m_TitleEdit;     // +0xe4, control 1049
};
