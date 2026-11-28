// The universe chat dialog (dialog 0x92): a single modeless instance (GUniverseChatDlg). Text
// typed into the input box goes out as universe chat; universe chat arrives through
// Server.dll's g_pUniverseChatHook while the window exists.
//
// Opened by the app's universe chat command (FLServer.cpp).
//
// Retail: FLServer.exe, class CUniverseChatDlg.

#pragma once

// Retail: global .data:0042a6a8 (CRT initializer .text:00418090, atexit dtor 004180b0 ->
// 004180c0), ctor 00418120, scalar deleting dtor 004181a0, vtable .rdata:0041e8d8, message map
// .rdata:0041e8d0 (entries 0041e858).
class CUniverseChatDlg : public CDialog
{
public:
	enum { IDD = 0x92 };
	// Control ids of the dialog template.
	enum EControl
	{
		kControlInput = 1047,
		kControlLog = 1048,
		kControlClose = 1053,
	};

	explicit CUniverseChatDlg(CWnd* Parent = nullptr);

protected:
	virtual void DoDataExchange(CDataExchange* DX);
	virtual BOOL OnInitDialog();
	virtual void OnOK();
	virtual void OnCancel();

	afx_msg void OnMsgFilterInput(NMHDR* Header, LRESULT* Result);
	afx_msg void OnCloseButton();
	afx_msg void OnClose();
	afx_msg void OnDestroy();

	// Server.dll's g_pUniverseChatHook, installed by OnInitDialog and
	// cleared by OnDestroy: appends universe chat to GUniverseChatDlg's log.
	static void __cdecl OnUniverseChat(wchar_t* Text, int PlayerId);

	DECLARE_MESSAGE_MAP()

	CRichEditCtrl InputEdit;     // +0x60, control 1047
	CRichEditCtrl LogEdit;       // +0xa0, control 1048
};

// .data:0042a6a8
extern CUniverseChatDlg GUniverseChatDlg;
