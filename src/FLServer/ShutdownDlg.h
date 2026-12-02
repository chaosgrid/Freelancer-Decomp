// The modeless "Please wait while the server shuts down..." box (dialog 0xa0 in
// ServerResources.dll). It polls a worker thread of the app once a second until it has
// finished, then closes itself.
//
// Retail: FLServer.exe, class CShutdownDlg.

#pragma once

// Retail keeps one by value in CFLServerApp at +0xbac. Ctor .text:00415e40, vtable
// .rdata:0041e628, message map .rdata:0041e620.
class CShutdownDlg : public CDialog
{
public:
	enum { IDD = 0xa0 };

	// Which app worker thread the timer waits for (the dword at +0x60).
	enum WaitThread
	{
		WAIT_STARTUP_THREAD = 0,  // CFLServerApp::PollStartupThread
		WAIT_SHUTDOWN_THREAD = 1, // CFLServerApp::PollShutdownThread
	};

	explicit CShutdownDlg(CWnd* parent = nullptr);

	// .text:00415ed0
	void SetWaitThread(int thread) { m_WaitThread = thread; }

protected:
	virtual void DoDataExchange(CDataExchange* dx);
	virtual BOOL OnInitDialog();

	afx_msg void OnTCard(UINT action, DWORD actionData);
	afx_msg void OnTimer(UINT_PTR idEvent);

	DECLARE_MESSAGE_MAP()

	int m_WaitThread; // +0x60
};
