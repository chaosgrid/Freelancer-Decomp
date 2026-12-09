// The server's main frame window: status bar with the uptime pane (and the traffic panes with
// the [Developer] switch server_traffic_panes), a 1 s timer that samples RemoteClient's
// per-client traffic counters, and the optional bandwidth CSV log.
//
// Retail: FLServer.exe, class CMainFrame. The original has no such switch.

#pragma once

#include <stdio.h>

class CMainFrame : public CFrameWnd
{
protected:
	CMainFrame();
	DECLARE_DYNCREATE(CMainFrame)

public:
	virtual ~CMainFrame();

	// Clears WS_THICKFRAME from the default style, then the base.
	virtual BOOL LoadFrame(UINT idResource, DWORD defaultStyle = WS_OVERLAPPEDWINDOW | FWS_ADDTOTITLE,
		CWnd* parentWnd = NULL, CCreateContext* context = NULL) override;
	virtual BOOL PreCreateWindow(CREATESTRUCT& cs) override;

	// (Re)opens the bandwidth CSV log; called by CFLServerApp::OnServerStartupFinished.
	void OpenBandwidthLog(const char* path);
	// Closes the bandwidth log. No caller in retail.
	void CloseBandwidthLog();

	// CCmdUI handlers with no message-map entry and no caller in retail (strings 0xf028..0xf02c).
	// Here they drive the traffic panes when [Developer] server_traffic_panes is on.
	void OnUpdateTraffic(CCmdUI* cmdUI);
	void OnUpdateConnects(CCmdUI* cmdUI);
	void OnUpdateThroughput(CCmdUI* cmdUI);
	void OnUpdatePacketsOut(CCmdUI* cmdUI);
	void OnUpdatePacketsIn(CCmdUI* cmdUI);

protected:
	afx_msg int OnCreate(LPCREATESTRUCT createStruct);
	afx_msg void OnUpdateUptime(CCmdUI* cmdUI);
	afx_msg void OnTimer(UINT_PTR idEvent);
	afx_msg void OnClose();

	DECLARE_MESSAGE_MAP()

private:
	CTime m_StartTime;                 // CTime::GetCurrentTime() in the ctor
	CStatusBar m_StatusBar;
	CToolBar m_ToolBar;                // never created
	// Traffic summed over every client at the last 1 s sample (OnTimer).
	unsigned int m_TotalBytes;         // sent + received
	unsigned int m_BytesReceived;
	unsigned int m_BytesSent;
	unsigned int m_PrevTotalBytes;     // m_TotalBytes of the previous sample
	unsigned int m_ThroughputBits;     // bits per second between the last two samples
	unsigned int m_PacketsSent;
	unsigned int m_PacketsReceived;
	unsigned int m_PrevSampleTime;     // timeGetTime of the previous sample
	unsigned int m_SampleTime;         // timeGetTime of the last sample
	int m_ClientCount;                 // GetNumClients at the last sample
	FILE* m_BandwidthLog;
};

// Writes the notice of [Developer] server_traffic_panes to the server's log when the frame
// found the switch on; called by CFLServerApp::InitInstance. The original has no such notice.
void WriteServerTrafficPanesNotice();
