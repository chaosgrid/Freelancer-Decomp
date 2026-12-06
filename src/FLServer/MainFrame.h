// The server's main frame window: status bar with the uptime pane (and the traffic panes with
// the [Developer] switch server_traffic_panes), a 1 s timer that samples RemoteClient's
// per-client traffic counters, and the optional bandwidth CSV log.
//
// Retail: FLServer.exe, class CMainFrame. The switch is port-only.

#pragma once

#include <stdio.h>

// Retail: CreateObject .text:00411ea0, ctor 00411f40, vtable .rdata:0041dda8, CRuntimeClass
// .rdata:0041dd0c, message map .rdata:0041dda0. The bandwidth log is at +0x20c.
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
	// The port connects them to its traffic panes when [Developer] server_traffic_panes is on.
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
	CTime m_StartTime;                 // +0xc0: CTime::GetCurrentTime() in the ctor
	CStatusBar m_StatusBar;            // +0xc4
	CToolBar m_ToolBar;                // +0x144 (never created)
	// Traffic summed over every client at the last 1 s sample (OnTimer).
	unsigned int m_TotalBytes;         // +0x1e4 sent + received
	unsigned int m_BytesReceived;      // +0x1e8
	unsigned int m_BytesSent;          // +0x1ec
	unsigned int m_PrevTotalBytes;     // +0x1f0 m_TotalBytes of the previous sample
	unsigned int m_ThroughputBits;     // +0x1f4 bits per second between the last two samples
	unsigned int m_PacketsSent;        // +0x1f8
	unsigned int m_PacketsReceived;    // +0x1fc
	unsigned int m_PrevSampleTime;     // +0x200 timeGetTime of the previous sample
	unsigned int m_SampleTime;         // +0x204 timeGetTime of the last sample
	int m_ClientCount;                 // +0x208 GetNumClients at the last sample
	FILE* m_BandwidthLog;              // +0x20c
};

// Port-only: writes the notice of [Developer] server_traffic_panes to the server's log when the
// frame found the switch on; called by CFLServerApp::InitInstance.
void WriteServerTrafficPanesNotice();
