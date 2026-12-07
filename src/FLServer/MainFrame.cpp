// Implementation of the server's main frame: creates the status bar, updates its uptime pane
// and, with the [Developer] switch server_traffic_panes, its traffic panes from RemoteClient's
// counters, and writes the optional bandwidth log.
//
// The class is declared in MainFrame.h.
//
// Retail: FLServer.exe, class CMainFrame. The switch and its reader are port-only.

#include "StdAfx.h"

#include "MainFrame.h"
#include "FLServerApp.h"           // g_App
#include "ServerControl.h"      // LoadStringChecked

#include "RemoteClient/RemoteClient.h"       // GetNumClients, GetClientStats, ClientStats
#include "Common/INIReader.h"         // INI_Reader
#include "DACOM/DACOM.h"              // FDUMP

#include <mmsystem.h>
#include <sys/timeb.h>
#include <stdlib.h>
#include <string.h>

// Helpers local to this file.
namespace
{
	// .data:00425978 — the status bar panes: the stretching message pane and the uptime pane
	// (0xe707, string 59143 "Time: 00:00:00" in ServerResources.dll).
	const UINT INDICATOR_UPTIME = 0xe707;
	const UINT g_StatusIndicators[] = { ID_SEPARATOR, INDICATOR_UPTIME };

	// Port-only: the panes of the five update handlers retail compiles but never connects
	// (OnUpdateTraffic 004121a0 .. OnUpdatePacketsIn 00412430). Their indicator ids are the ids
	// of ServerResources.dll's strings beside the uptime pane's, each the placeholder of one
	// handler's text (MFC sizes a pane by its id's string): 0xe706 "0000000.00 kbi, 0000000.00
	// kbo", 0xe708 "Connects: 00", 0xe709 "0000  bp/s", 0xe70a "PktOut: 00000", 0xe70b "PktIn:
	// 00000". Retail's code names none of these ids; the panes follow the order of the ids.
	const UINT INDICATOR_TRAFFIC = 0xe706;
	const UINT INDICATOR_CONNECTS = 0xe708;
	const UINT INDICATOR_THROUGHPUT = 0xe709;
	const UINT INDICATOR_PACKETS_OUT = 0xe70a;
	const UINT INDICATOR_PACKETS_IN = 0xe70b;
	const UINT g_TrafficStatusIndicators[] = { ID_SEPARATOR, INDICATOR_TRAFFIC, INDICATOR_UPTIME,
		INDICATOR_CONNECTS, INDICATOR_THROUGHPUT, INDICATOR_PACKETS_OUT, INDICATOR_PACKETS_IN };

	// Port-only: [Developer] server_traffic_panes of freelancer.ini, read by OnCreate.
	bool g_TrafficPanes = false;

	// The freelancer.ini beside the program, the file InitInstance later reads through
	// ServerControl::SetINIPath; the frame is created before that. Read into memory and
	// parsed with INI_Reader::open_memory, as Content.dll reads its [Developer] key.
	bool ReadServerTrafficPanesSwitch()
	{
		char modulePath[MAX_PATH];
		if (GetModuleFileNameA(NULL, modulePath, MAX_PATH) == 0)
		{
			return false;
		}
		char drive[_MAX_DRIVE];
		char dir[_MAX_DIR];
		_splitpath(modulePath, drive, dir, NULL, NULL);
		char iniPath[MAX_PATH];
		_makepath(iniPath, drive, dir, "freelancer.ini", NULL);

		HANDLE file = CreateFileA(iniPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
			FILE_ATTRIBUTE_NORMAL, NULL);
		if (file == INVALID_HANDLE_VALUE)
		{
			return false;
		}
		DWORD bytes = GetFileSize(file, NULL);
		char* buffer = (bytes != INVALID_FILE_SIZE && bytes != 0) ? (char*)malloc(bytes) : NULL;
		DWORD bytesRead = 0;
		bool read = buffer != NULL && ReadFile(file, buffer, bytes, &bytesRead, NULL) != FALSE &&
			bytesRead == bytes;
		CloseHandle(file);

		// open_memory keeps its own copy of the text.
		INIReader reader;
		bool open = read && reader.OpenMemory(buffer, bytes);
		free(buffer);
		if (!open || !reader.ReadHeader())
		{
			return false;
		}
		bool on = false;
		do
		{
			if (!reader.IsHeader("Developer"))
			{
				continue;
			}
			while (reader.ReadValue())
			{
				if (reader.IsValue("server_traffic_panes"))
				{
					on = reader.GetValueBool(0);
				}
			}
		} while (reader.ReadHeader());
		return on;
	}

	// .data:00427d98 / .data:00428528 — RemoteClient's per-client counters at the last and the
	// previous 1 s sample (16 records of 0x78 bytes each); OnTimer zeroes both once, guarded by
	// .data:00428cb0.
	ClientStats g_ClientStats[0x10];
	ClientStats g_PrevClientStats[0x10];
	bool g_ClientStatsCleared = false;

	// .rdata:0041dea8 (1/1024: bytes to KB) and .rdata:0041deb0 (0.001: bits to kbit).
	const double BYTES_TO_KB = 0.0009765625;
	const double BITS_TO_KBIT = 0.001;

	// OnCreate's two timers. 0x111 drives the bandwidth sample in OnTimer; 0x112 is set and
	// killed but OnTimer does not test for it.
	const UINT_PTR BANDWIDTH_SAMPLE_TIMER_ID = 0x111;
	const UINT BANDWIDTH_SAMPLE_MS = 1000;
	const UINT_PTR TIMER112_ID = 0x112;
	const UINT TIMER112_MS = 11000;
} // namespace

IMPLEMENT_DYNCREATE(CMainFrame, CFrameWnd)

// .rdata:0041dda0 (entries .rdata:0041dd28).
BEGIN_MESSAGE_MAP(CMainFrame, CFrameWnd)
	ON_WM_CREATE()
	ON_WM_TIMER()
	ON_WM_CLOSE()
	ON_UPDATE_COMMAND_UI(INDICATOR_UPTIME, &CMainFrame::OnUpdateUptime)
	// Port-only: the five traffic panes. Only those panes ask for these ids, and they exist
	// only with server_traffic_panes on, so without it the entries are never reached.
	ON_UPDATE_COMMAND_UI(INDICATOR_TRAFFIC, &CMainFrame::OnUpdateTraffic)
	ON_UPDATE_COMMAND_UI(INDICATOR_CONNECTS, &CMainFrame::OnUpdateConnects)
	ON_UPDATE_COMMAND_UI(INDICATOR_THROUGHPUT, &CMainFrame::OnUpdateThroughput)
	ON_UPDATE_COMMAND_UI(INDICATOR_PACKETS_OUT, &CMainFrame::OnUpdatePacketsOut)
	ON_UPDATE_COMMAND_UI(INDICATOR_PACKETS_IN, &CMainFrame::OnUpdatePacketsIn)
END_MESSAGE_MAP()

// .text:00411f40
CMainFrame::CMainFrame()
{
	m_TotalBytes = 0;
	m_BytesReceived = 0;
	m_BytesSent = 0;
	m_PrevTotalBytes = 0;
	m_ThroughputBits = 0;
	m_PacketsSent = 0;
	m_PacketsReceived = 0;
	m_PrevSampleTime = 0;
	m_SampleTime = 0;
	m_ClientCount = 0;
	// winbase.h #defines GetCurrentTime() as GetTickCount(), so VC6 compiled CTime::GetCurrentTime
	// into CTime::GetTickCount (the MFC42 import retail calls); ATL's CTime names it the same.
	m_StartTime = CTime::GetTickCount();
	m_BandwidthLog = NULL;
}

// .text:00412020
CMainFrame::~CMainFrame()
{
	if (m_BandwidthLog != NULL)
	{
		fclose(m_BandwidthLog);
		m_BandwidthLog = NULL;
	}
}

// .text:004120b0
BOOL CMainFrame::LoadFrame(UINT idResource, DWORD defaultStyle, CWnd* parentWnd, CCreateContext* context)
{
	defaultStyle &= ~WS_THICKFRAME;
	return CFrameWnd::LoadFrame(idResource, defaultStyle, parentWnd, context);
}

// .text:004120d0
int CMainFrame::OnCreate(LPCREATESTRUCT createStruct)
{
	if (CFrameWnd::OnCreate(createStruct) == -1)
	{
		return -1;
	}
	if (!m_StatusBar.Create(this, WS_CHILD | WS_VISIBLE | CBRS_BOTTOM, AFX_IDW_STATUS_BAR)) // 0x50008200, 0xe801
	{
		return -1;
	}
	// Port-only: with [Developer] server_traffic_panes the five traffic panes as well.
	g_TrafficPanes = ReadServerTrafficPanesSwitch();
	const UINT* indicators = g_TrafficPanes ? g_TrafficStatusIndicators : g_StatusIndicators;
	int indicatorCount = g_TrafficPanes ? (int)(sizeof(g_TrafficStatusIndicators) / sizeof(UINT)) : 2;
	if (!m_StatusBar.SetIndicators(indicators, indicatorCount))
	{
		return -1;
	}
	::SetTimer(m_hWnd, BANDWIDTH_SAMPLE_TIMER_ID, BANDWIDTH_SAMPLE_MS, NULL);
	::SetTimer(m_hWnd, TIMER112_ID, TIMER112_MS, NULL);
	CMenu* menu = CMenu::FromHandle(::GetMenu(m_hWnd));
	if (menu != NULL)
	{
		DeleteMenu(menu->m_hMenu, 5, MF_BYPOSITION);
	}
	return 0;
}

// .text:00412180 — the base's answer normalised to 0/1.
BOOL CMainFrame::PreCreateWindow(CREATESTRUCT& cs)
{
	return CFrameWnd::PreCreateWindow(cs) != 0 ? TRUE : FALSE;
}

// .text:004121a0 — "%.2f kbi, %.2f kbo" (0xf028).
void CMainFrame::OnUpdateTraffic(CCmdUI* cmdUI)
{
	CString format;
	LoadStringChecked(format, 0xf028);
	char text[0x40];
	sprintf(text, (LPCTSTR)format, (double)m_BytesReceived * BYTES_TO_KB, (double)m_BytesSent * BYTES_TO_KB);
	cmdUI->SetText(text);
}

// .text:00412270 — "Connects: %02d" (0xf029).
void CMainFrame::OnUpdateConnects(CCmdUI* cmdUI)
{
	CString format;
	LoadStringChecked(format, 0xf029);
	char text[0x40];
	sprintf(text, (LPCTSTR)format, m_ClientCount);
	cmdUI->SetText(text);
}

// .text:00412300 — "%03.2f kbp/s" (0xf02a).
void CMainFrame::OnUpdateThroughput(CCmdUI* cmdUI)
{
	CString format;
	LoadStringChecked(format, 0xf02a);
	char text[0x40];
	sprintf(text, (LPCTSTR)format, (double)m_ThroughputBits * BITS_TO_KBIT);
	cmdUI->SetText(text);
}

// .text:004123a0 — "PktOut: %05d" (0xf02b).
void CMainFrame::OnUpdatePacketsOut(CCmdUI* cmdUI)
{
	CString format;
	LoadStringChecked(format, 0xf02b);
	char text[0x40];
	sprintf(text, (LPCTSTR)format, m_PacketsSent);
	cmdUI->SetText(text);
}

// .text:00412430 — "PktIn: %05d" (0xf02c).
void CMainFrame::OnUpdatePacketsIn(CCmdUI* cmdUI)
{
	CString format;
	LoadStringChecked(format, 0xf02c);
	char text[0x40];
	sprintf(text, (LPCTSTR)format, m_PacketsReceived);
	cmdUI->SetText(text);
}

// .text:004124c0 — the uptime pane: "%D:%H:%M:%S" since the frame was built. Retail measures
// the text in the status bar's font and widens pane 0 (not the uptime pane) to that width
// with SBPS_STRETCH added.
void CMainFrame::OnUpdateUptime(CCmdUI* cmdUI)
{
	CString uptime("00:00:00:00");
	CString text("");
	CTimeSpan span = CTime::GetTickCount() - m_StartTime;   // GetCurrentTime macro, see the ctor
	uptime = span.Format("%D:%H:%M:%S");
	text = text + uptime;

	HFONT font = (HFONT)::SendMessageA(m_StatusBar.m_hWnd, WM_GETFONT, 0, 0);
	SIZE extent;
	{
		CClientDC dc(NULL);
		HGDIOBJ oldFont = NULL;
		if (font != NULL)
		{
			oldFont = SelectObject(dc.m_hDC, font);
		}
		GetTextExtentPoint32A(dc.m_hDC, (LPCTSTR)text, text.GetLength(), &extent);
		if (oldFont != NULL)
		{
			SelectObject(dc.m_hDC, oldFont);
		}
	}

	UINT id;
	UINT style;
	int width;
	m_StatusBar.GetPaneInfo(0, id, style, width);
	style |= SBPS_STRETCH;
	m_StatusBar.SetPaneInfo(0, id, style, extent.cx);
	cmdUI->SetText(text);
	cmdUI->Enable(TRUE);
}

// .text:00412670 — timer 0x111 (1 s): samples RemoteClient's per-client counters, sums them,
// appends a CSV row to the bandwidth log and computes the throughput. With no client, or more
// than 16, the sample stops early and the message is not passed on.
void CMainFrame::OnTimer(UINT_PTR idEvent)
{
	if (idEvent == BANDWIDTH_SAMPLE_TIMER_ID)
	{
		if (!g_ClientStatsCleared)
		{
			memset(g_ClientStats, 0, sizeof(g_ClientStats));
			memset(g_PrevClientStats, 0, sizeof(g_PrevClientStats));
			g_ClientStatsCleared = true;
		}
		m_PrevTotalBytes = m_TotalBytes;
		m_PrevSampleTime = m_SampleTime;
		m_SampleTime = timeGetTime();
		m_ClientCount = GetNumClients();
		if (m_ClientCount == 0 || m_ClientCount > 0x10)
		{
			return;
		}

		if (m_BandwidthLog != NULL)
		{
			// Retail's _timeb has a 32-bit time field (VC6 MSVCRT ftime).
			struct __timeb32 now;
			_ftime32(&now);
			fprintf(m_BandwidthLog, "%d.%04d, %d", (int)now.time, (int)now.millitm, m_ClientCount);
		}

		m_TotalBytes = 0;
		m_BytesReceived = 0;
		m_BytesSent = 0;
		m_PacketsReceived = 0;
		m_PacketsSent = 0;
		GetClientStats(g_ClientStats, &m_ClientCount);
		for (int index = 0; index < m_ClientCount; ++index)
		{
			const ClientStats& stats = g_ClientStats[index];
			m_BytesSent += stats.BytesSentGuaranteed;
			m_BytesReceived += stats.BytesReceivedGuaranteed;
			m_TotalBytes += stats.BytesSentGuaranteed;
			m_TotalBytes += stats.BytesReceivedGuaranteed;
			m_PacketsReceived += stats.PacketsReceivedGuaranteed;
			m_PacketsSent += stats.PacketsSentGuaranteed;
		}

		if (m_BandwidthLog != NULL)
		{
			// Every one of the 16 slots, as the change since the previous sample.
			for (int index = 0; index < 0x10; ++index)
			{
				const ClientStats& stats = g_ClientStats[index];
				const ClientStats& prev = g_PrevClientStats[index];
				fprintf(m_BandwidthLog, ", %d, %d, %d, %d",
					(int)(stats.BytesSentGuaranteed - prev.BytesSentGuaranteed),
					(int)(stats.BytesReceivedGuaranteed - prev.BytesReceivedGuaranteed),
					(int)(stats.PacketsSentGuaranteed - prev.PacketsSentGuaranteed),
					(int)(stats.PacketsReceivedGuaranteed - prev.PacketsReceivedGuaranteed));
			}
			fprintf(m_BandwidthLog, "\n");
			fflush(m_BandwidthLog);
		}

		unsigned int seconds = (m_SampleTime - m_PrevSampleTime) / 1000;
		if (seconds == 0)
		{
			seconds = 0xffffffff;
		}
		m_ThroughputBits = ((m_TotalBytes - m_PrevTotalBytes) * 8) / seconds;
		memcpy(g_PrevClientStats, g_ClientStats, sizeof(g_ClientStats));
	}
	Default();
}

// .text:004128b0
void CMainFrame::OpenBandwidthLog(const char* path)
{
	if (m_BandwidthLog != NULL)
	{
		fclose(m_BandwidthLog);
		m_BandwidthLog = NULL;
	}
	if (path[0] == '\0')
	{
		return;
	}
	m_BandwidthLog = fopen(path, "wt");
	if (m_BandwidthLog == NULL)
	{
		return;
	}
	fprintf(m_BandwidthLog, "Timestamp,Connection Count");
	for (int client = 1; client <= 0x10; ++client)
	{
		fprintf(m_BandwidthLog, ", Bytes Xmit %d, Bytes Recv %d, Packets Xmit %d, Packets Recv %d",
			client, client, client, client);
	}
	fprintf(m_BandwidthLog, "\n");
}

// .text:00412950
void CMainFrame::CloseBandwidthLog()
{
	if (m_BandwidthLog != NULL)
	{
		fclose(m_BandwidthLog);
		m_BandwidthLog = NULL;
	}
}

// Port-only: the notice of the [Developer] switch server_traffic_panes. OnCreate reads the
// switch before the console view can keep text (the new document empties the view), so
// InitInstance calls this once the frame and its document are set up.
void WriteServerTrafficPanesNotice()
{
	if (g_TrafficPanes)
	{
		g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:Developer: server_traffic_panes is on\n",
			"MainFrame.cpp", __LINE__);
	}
}

// .text:00412980
void CMainFrame::OnClose()
{
	g_App->WaitForStartupThread();
	::KillTimer(m_hWnd, BANDWIDTH_SAMPLE_TIMER_ID);
	::KillTimer(m_hWnd, TIMER112_ID);
	g_App->BeginShutdown();
	CFrameWnd::OnClose();
}
