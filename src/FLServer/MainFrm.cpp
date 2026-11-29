// Implementation of the server's main frame: creates the status bar, updates its uptime pane
// and, with the [Developer] switch server_traffic_panes, its traffic panes from RemoteClient's
// counters, and writes the optional bandwidth log.
//
// The class is declared in MainFrm.h.
//
// Retail: FLServer.exe, class CMainFrame. The switch and its reader are port-only.

#include "StdAfx.h"

#include "MainFrm.h"
#include "FLServer.h"           // GApp
#include "ServerControl.h"      // LoadStringChecked

#include "remoteclient.h"       // GetNumClients, GetClientStats, FClientStats
#include "common_ini.h"         // INI_Reader
#include "dacom.h"              // FDUMP

#include <mmsystem.h>
#include <sys/timeb.h>
#include <stdlib.h>
#include <string.h>

namespace
{
	// .data:00425978 — the status bar panes: the stretching message pane and the uptime pane
	// (0xe707, string 59143 "Time: 00:00:00" in ServerResources.dll).
	const UINT kIndicatorUptime = 0xe707;
	const UINT GStatusIndicators[] = { ID_SEPARATOR, kIndicatorUptime };

	// Port-only: the panes of the five update handlers retail compiles but never connects
	// (OnUpdateTraffic 004121a0 .. OnUpdatePacketsIn 00412430). Their indicator ids are the ids
	// of ServerResources.dll's strings beside the uptime pane's, each the placeholder of one
	// handler's text (MFC sizes a pane by its id's string): 0xe706 "0000000.00 kbi, 0000000.00
	// kbo", 0xe708 "Connects: 00", 0xe709 "0000  bp/s", 0xe70a "PktOut: 00000", 0xe70b "PktIn:
	// 00000". Retail's code names none of these ids; the panes follow the order of the ids.
	const UINT kIndicatorTraffic = 0xe706;
	const UINT kIndicatorConnects = 0xe708;
	const UINT kIndicatorThroughput = 0xe709;
	const UINT kIndicatorPacketsOut = 0xe70a;
	const UINT kIndicatorPacketsIn = 0xe70b;
	const UINT GTrafficStatusIndicators[] = { ID_SEPARATOR, kIndicatorTraffic, kIndicatorUptime,
		kIndicatorConnects, kIndicatorThroughput, kIndicatorPacketsOut, kIndicatorPacketsIn };

	// Port-only: [Developer] server_traffic_panes of freelancer.ini, read by OnCreate.
	bool GbTrafficPanes = false;

	// The freelancer.ini beside the program, the file InitInstance later reads through
	// FServerControl::SetIniPath; the frame is created before that. Read into memory and
	// parsed with INI_Reader::open_memory, as Content.dll reads its [Developer] key.
	bool ReadServerTrafficPanesSwitch()
	{
		char ModulePath[MAX_PATH];
		if (GetModuleFileNameA(NULL, ModulePath, MAX_PATH) == 0)
		{
			return false;
		}
		char Drive[_MAX_DRIVE];
		char Dir[_MAX_DIR];
		_splitpath(ModulePath, Drive, Dir, NULL, NULL);
		char IniPath[MAX_PATH];
		_makepath(IniPath, Drive, Dir, "freelancer.ini", NULL);

		HANDLE File = CreateFileA(IniPath, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
			FILE_ATTRIBUTE_NORMAL, NULL);
		if (File == INVALID_HANDLE_VALUE)
		{
			return false;
		}
		DWORD Bytes = GetFileSize(File, NULL);
		char* Buffer = (Bytes != INVALID_FILE_SIZE && Bytes != 0) ? (char*)malloc(Bytes) : NULL;
		DWORD BytesRead = 0;
		bool bRead = Buffer != NULL && ReadFile(File, Buffer, Bytes, &BytesRead, NULL) != FALSE &&
			BytesRead == Bytes;
		CloseHandle(File);

		// open_memory keeps its own copy of the text.
		INI_Reader Reader;
		bool bOpen = bRead && Reader.open_memory(Buffer, Bytes);
		free(Buffer);
		if (!bOpen || !Reader.read_header())
		{
			return false;
		}
		bool bOn = false;
		do
		{
			if (!Reader.is_header("Developer"))
			{
				continue;
			}
			while (Reader.read_value())
			{
				if (Reader.is_value("server_traffic_panes"))
				{
					bOn = Reader.get_value_bool(0);
				}
			}
		} while (Reader.read_header());
		return bOn;
	}

	// .data:00427d98 / .data:00428528 — RemoteClient's per-client counters at the last and the
	// previous 1 s sample (16 records of 0x78 bytes each); OnTimer zeroes both once, guarded by
	// .data:00428cb0.
	FClientStats GClientStats[0x10];
	FClientStats GPrevClientStats[0x10];
	bool GbClientStatsCleared = false;

	// .rdata:0041dea8 (1/1024: bytes to KB) and .rdata:0041deb0 (0.001: bits to kbit).
	const double GBytesToKb = 0.0009765625;
	const double GBitsToKbit = 0.001;

	// OnCreate's two timers. 0x111 drives the bandwidth sample in OnTimer; 0x112 is set and
	// killed but OnTimer does not test for it.
	const UINT_PTR BandwidthSampleTimerId = 0x111;
	const UINT BandwidthSampleMs = 1000;
	const UINT_PTR Timer112Id = 0x112;
	const UINT Timer112Ms = 11000;
}

IMPLEMENT_DYNCREATE(CMainFrame, CFrameWnd)

// .rdata:0041dda0 (entries .rdata:0041dd28).
BEGIN_MESSAGE_MAP(CMainFrame, CFrameWnd)
	ON_WM_CREATE()
	ON_WM_TIMER()
	ON_WM_CLOSE()
	ON_UPDATE_COMMAND_UI(kIndicatorUptime, &CMainFrame::OnUpdateUptime)
	// Port-only: the five traffic panes. Only those panes ask for these ids, and they exist
	// only with server_traffic_panes on, so without it the entries are never reached.
	ON_UPDATE_COMMAND_UI(kIndicatorTraffic, &CMainFrame::OnUpdateTraffic)
	ON_UPDATE_COMMAND_UI(kIndicatorConnects, &CMainFrame::OnUpdateConnects)
	ON_UPDATE_COMMAND_UI(kIndicatorThroughput, &CMainFrame::OnUpdateThroughput)
	ON_UPDATE_COMMAND_UI(kIndicatorPacketsOut, &CMainFrame::OnUpdatePacketsOut)
	ON_UPDATE_COMMAND_UI(kIndicatorPacketsIn, &CMainFrame::OnUpdatePacketsIn)
END_MESSAGE_MAP()

// .text:00411f40
CMainFrame::CMainFrame()
{
	TotalBytes = 0;
	BytesReceived = 0;
	BytesSent = 0;
	PrevTotalBytes = 0;
	ThroughputBits = 0;
	PacketsSent = 0;
	PacketsReceived = 0;
	PrevSampleTime = 0;
	SampleTime = 0;
	ClientCount = 0;
	// winbase.h #defines GetCurrentTime() as GetTickCount(), so VC6 compiled CTime::GetCurrentTime
	// into CTime::GetTickCount (the MFC42 import retail calls); ATL's CTime names it the same.
	StartTime = CTime::GetTickCount();
	BandwidthLog = NULL;
}

// .text:00412020
CMainFrame::~CMainFrame()
{
	if (BandwidthLog != NULL)
	{
		fclose(BandwidthLog);
		BandwidthLog = NULL;
	}
}

// .text:004120b0
BOOL CMainFrame::LoadFrame(UINT IdResource, DWORD DefaultStyle, CWnd* ParentWnd, CCreateContext* Context)
{
	DefaultStyle &= ~WS_THICKFRAME;
	return CFrameWnd::LoadFrame(IdResource, DefaultStyle, ParentWnd, Context);
}

// .text:004120d0
int CMainFrame::OnCreate(LPCREATESTRUCT CreateStruct)
{
	if (CFrameWnd::OnCreate(CreateStruct) == -1)
	{
		return -1;
	}
	if (!StatusBar.Create(this, WS_CHILD | WS_VISIBLE | CBRS_BOTTOM, AFX_IDW_STATUS_BAR)) // 0x50008200, 0xe801
	{
		return -1;
	}
	// Port-only: with [Developer] server_traffic_panes the five traffic panes as well.
	GbTrafficPanes = ReadServerTrafficPanesSwitch();
	const UINT* Indicators = GbTrafficPanes ? GTrafficStatusIndicators : GStatusIndicators;
	int IndicatorCount = GbTrafficPanes ? (int)(sizeof(GTrafficStatusIndicators) / sizeof(UINT)) : 2;
	if (!StatusBar.SetIndicators(Indicators, IndicatorCount))
	{
		return -1;
	}
	::SetTimer(m_hWnd, BandwidthSampleTimerId, BandwidthSampleMs, NULL);
	::SetTimer(m_hWnd, Timer112Id, Timer112Ms, NULL);
	CMenu* Menu = CMenu::FromHandle(::GetMenu(m_hWnd));
	if (Menu != NULL)
	{
		::DeleteMenu(Menu->m_hMenu, 5, MF_BYPOSITION);
	}
	return 0;
}

// .text:00412180 — the base's answer normalised to 0/1.
BOOL CMainFrame::PreCreateWindow(CREATESTRUCT& Cs)
{
	return CFrameWnd::PreCreateWindow(Cs) != 0 ? TRUE : FALSE;
}

// .text:004121a0 — "%.2f kbi, %.2f kbo" (0xf028).
void CMainFrame::OnUpdateTraffic(CCmdUI* CmdUI)
{
	CString Format;
	LoadStringChecked(Format, 0xf028);
	char Text[0x40];
	sprintf(Text, (LPCTSTR)Format, (double)BytesReceived * GBytesToKb, (double)BytesSent * GBytesToKb);
	CmdUI->SetText(Text);
}

// .text:00412270 — "Connects: %02d" (0xf029).
void CMainFrame::OnUpdateConnects(CCmdUI* CmdUI)
{
	CString Format;
	LoadStringChecked(Format, 0xf029);
	char Text[0x40];
	sprintf(Text, (LPCTSTR)Format, ClientCount);
	CmdUI->SetText(Text);
}

// .text:00412300 — "%03.2f kbp/s" (0xf02a).
void CMainFrame::OnUpdateThroughput(CCmdUI* CmdUI)
{
	CString Format;
	LoadStringChecked(Format, 0xf02a);
	char Text[0x40];
	sprintf(Text, (LPCTSTR)Format, (double)ThroughputBits * GBitsToKbit);
	CmdUI->SetText(Text);
}

// .text:004123a0 — "PktOut: %05d" (0xf02b).
void CMainFrame::OnUpdatePacketsOut(CCmdUI* CmdUI)
{
	CString Format;
	LoadStringChecked(Format, 0xf02b);
	char Text[0x40];
	sprintf(Text, (LPCTSTR)Format, PacketsSent);
	CmdUI->SetText(Text);
}

// .text:00412430 — "PktIn: %05d" (0xf02c).
void CMainFrame::OnUpdatePacketsIn(CCmdUI* CmdUI)
{
	CString Format;
	LoadStringChecked(Format, 0xf02c);
	char Text[0x40];
	sprintf(Text, (LPCTSTR)Format, PacketsReceived);
	CmdUI->SetText(Text);
}

// .text:004124c0 — the uptime pane: "%D:%H:%M:%S" since the frame was built. Retail measures
// the text in the status bar's font and widens pane 0 (not the uptime pane) to that width
// with SBPS_STRETCH added.
void CMainFrame::OnUpdateUptime(CCmdUI* CmdUI)
{
	CString Uptime("00:00:00:00");
	CString Text("");
	CTimeSpan Span = CTime::GetTickCount() - StartTime;   // GetCurrentTime macro, see the ctor
	Uptime = Span.Format("%D:%H:%M:%S");
	Text = Text + Uptime;

	HFONT Font = (HFONT)::SendMessageA(StatusBar.m_hWnd, WM_GETFONT, 0, 0);
	SIZE Extent;
	{
		CClientDC Dc(NULL);
		HGDIOBJ OldFont = NULL;
		if (Font != NULL)
		{
			OldFont = ::SelectObject(Dc.m_hDC, Font);
		}
		::GetTextExtentPoint32A(Dc.m_hDC, (LPCTSTR)Text, Text.GetLength(), &Extent);
		if (OldFont != NULL)
		{
			::SelectObject(Dc.m_hDC, OldFont);
		}
	}

	UINT Id;
	UINT Style;
	int Width;
	StatusBar.GetPaneInfo(0, Id, Style, Width);
	Style |= SBPS_STRETCH;
	StatusBar.SetPaneInfo(0, Id, Style, Extent.cx);
	CmdUI->SetText(Text);
	CmdUI->Enable(TRUE);
}

// .text:00412670 — timer 0x111 (1 s): samples RemoteClient's per-client counters, sums them,
// appends a CSV row to the bandwidth log and computes the throughput. With no client, or more
// than 16, the sample stops early and the message is not passed on.
void CMainFrame::OnTimer(UINT_PTR IdEvent)
{
	if (IdEvent == BandwidthSampleTimerId)
	{
		if (!GbClientStatsCleared)
		{
			memset(GClientStats, 0, sizeof(GClientStats));
			memset(GPrevClientStats, 0, sizeof(GPrevClientStats));
			GbClientStatsCleared = true;
		}
		PrevTotalBytes = TotalBytes;
		PrevSampleTime = SampleTime;
		SampleTime = timeGetTime();
		ClientCount = GetNumClients();
		if (ClientCount == 0 || ClientCount > 0x10)
		{
			return;
		}

		if (BandwidthLog != NULL)
		{
			// Retail's _timeb has a 32-bit time field (VC6 MSVCRT ftime).
			struct __timeb32 Now;
			_ftime32(&Now);
			fprintf(BandwidthLog, "%d.%04d, %d", (int)Now.time, (int)Now.millitm, ClientCount);
		}

		TotalBytes = 0;
		BytesReceived = 0;
		BytesSent = 0;
		PacketsReceived = 0;
		PacketsSent = 0;
		GetClientStats(GClientStats, &ClientCount);
		for (int Index = 0; Index < ClientCount; ++Index)
		{
			const FClientStats& Stats = GClientStats[Index];
			BytesSent += Stats.BytesSentGuaranteed;
			BytesReceived += Stats.BytesReceivedGuaranteed;
			TotalBytes += Stats.BytesSentGuaranteed;
			TotalBytes += Stats.BytesReceivedGuaranteed;
			PacketsReceived += Stats.PacketsReceivedGuaranteed;
			PacketsSent += Stats.PacketsSentGuaranteed;
		}

		if (BandwidthLog != NULL)
		{
			// Every one of the 16 slots, as the change since the previous sample.
			for (int Index = 0; Index < 0x10; ++Index)
			{
				const FClientStats& Stats = GClientStats[Index];
				const FClientStats& Prev = GPrevClientStats[Index];
				fprintf(BandwidthLog, ", %d, %d, %d, %d",
					(int)(Stats.BytesSentGuaranteed - Prev.BytesSentGuaranteed),
					(int)(Stats.BytesReceivedGuaranteed - Prev.BytesReceivedGuaranteed),
					(int)(Stats.PacketsSentGuaranteed - Prev.PacketsSentGuaranteed),
					(int)(Stats.PacketsReceivedGuaranteed - Prev.PacketsReceivedGuaranteed));
			}
			fprintf(BandwidthLog, "\n");
			fflush(BandwidthLog);
		}

		unsigned int Seconds = (SampleTime - PrevSampleTime) / 1000;
		if (Seconds == 0)
		{
			Seconds = 0xffffffff;
		}
		ThroughputBits = ((TotalBytes - PrevTotalBytes) * 8) / Seconds;
		memcpy(GPrevClientStats, GClientStats, sizeof(GClientStats));
	}
	Default();
}

// .text:004128b0
void CMainFrame::OpenBandwidthLog(const char* Path)
{
	if (BandwidthLog != NULL)
	{
		fclose(BandwidthLog);
		BandwidthLog = NULL;
	}
	if (Path[0] == '\0')
	{
		return;
	}
	BandwidthLog = fopen(Path, "wt");
	if (BandwidthLog == NULL)
	{
		return;
	}
	fprintf(BandwidthLog, "Timestamp,Connection Count");
	for (int Client = 1; Client <= 0x10; ++Client)
	{
		fprintf(BandwidthLog, ", Bytes Xmit %d, Bytes Recv %d, Packets Xmit %d, Packets Recv %d",
			Client, Client, Client, Client);
	}
	fprintf(BandwidthLog, "\n");
}

// .text:00412950
void CMainFrame::CloseBandwidthLog()
{
	if (BandwidthLog != NULL)
	{
		fclose(BandwidthLog);
		BandwidthLog = NULL;
	}
}

// Port-only: the notice of the [Developer] switch server_traffic_panes. OnCreate reads the
// switch before the console view can keep text (the new document empties the view), so
// InitInstance calls this once the frame and its document are set up.
void WriteServerTrafficPanesNotice()
{
	if (GbTrafficPanes)
	{
		FDUMP(kFdumpNotice, "%s(%d) : NOTICE:General:Developer: server_traffic_panes is on\n",
			"MainFrm.cpp", __LINE__);
	}
}

// .text:00412980
void CMainFrame::OnClose()
{
	GApp->WaitForStartupThread();
	::KillTimer(m_hWnd, BandwidthSampleTimerId);
	::KillTimer(m_hWnd, Timer112Id);
	GApp->BeginShutdown();
	CFrameWnd::OnClose();
}
