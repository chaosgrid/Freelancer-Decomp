// The FLServer.exe application: InitInstance parses the command line, loads freelancer.ini and
// the resource DLLs, creates the frame, document and views, and starts the startup thread;
// ExitInstance and BeginShutdown stop the server.
//
// Also here: the server thread (IServerImpl::Update / ElapseTime at 30 Hz), the list-server
// ("gun") thread, the startup and shutdown threads, the server and app locks, and the menu
// command handlers. The class is declared in FLServerApp.h.
//
// Retail: FLServer.exe, class CFLServerApp.

#include "StdAfx.h"

#include "FLServerApp.h"
#include "FLServerDoc.h"
#include "FLServerView.h"       // ServerLogf
#include "FLSummaryForm.h"
#include "MainFrame.h"
#include "AccountsDlg.h"
#include "ChoosePlayerDlg.h"
#include "SelectStarSystemDlg.h"
#include "UniverseChatDlg.h"
#include "ServerNewsDlg.h"
#include "ServerConfigDlg.h"
#include "FLServerCommandLineInfo.h"    // CFLServerCommandLineInfo
#include "Motd.h"               // g_Motd
#include "ResourceStrings.h"    // AddResourceDll, LoadIDsString
#include "CrashReport.h"        // InstallCrashHandler

#include "DALib/Core.h"         // DALib::Startup / OpenData / CloseData / Shutdown, g_CriticalWarningFn
#include "DALib/Net.h"          // CGunWrapper, IGunHost
#include "DACOM/DACOM.h"              // DACOM_GetDllVersion
#include "RemoteClient/RemoteClient.h"       // SetRemoteClient*, GetRemoteClientPort, SetServerLogFunction
#include "Server/IServerImpl.h" // Server
#include "Server/PlayerDB.h"    // Players
#include "Common/INIReader.h"         // INI_Reader, ILoadingScreen, RegisterLoadingScreen
#include "Common/CmnMisc.h"        // ParseGUID, WaitForServerRunPermission, GiveClientRunPermission
#include "Common/Timing.h"      // Timing
#include "Resources/StringIDs.h"

#include <afxpriv.h>             // WM_INITIALUPDATE
#include <float.h>
#include <stdio.h>
#include <wchar.h>
#include <mmsystem.h>
#include <vector>

// FLServer.exe application TU.

CFLServerApp g_TheApp;            // .data:00426c58 (constructed by .text:0040af50)
CFLServerApp* g_App = NULL;      // .data:004278b8

// .data:00427868 — guards m_GunWrapper and the gun thread's work (static init .text:0040af80).
HANDLE g_AppMutex = CreateMutexA(NULL, FALSE, NULL);
// .data:0042788c — the named "FreelancerCoopMutex" (static init .text:0040af10). Nothing reads
// the handle; holding the named mutex for the process lifetime is its only effect.
HANDLE g_CoopMutex = CreateMutexA(NULL, FALSE, "FreelancerCoopMutex");
// .data:0042789c — held by the server thread around IServerImpl::Update (static init
// .text:0040cf70); LockServer / UnlockServer below.
HANDLE g_ServerMutex = CreateMutexA(NULL, FALSE, NULL);

int g_ServerRunning = 0;         // .data:004278b4 — server and gun thread loop while set
HANDLE g_ServerThread = NULL;    // .data:004278ac
DWORD g_ServerThreadID = 0;      // .data:004278b0
HANDLE g_GunThread = NULL;       // .data:004278bc

// Variables local to this file.
namespace
{
    // .data:004278c4 — the CGunWrapper status the gun thread last logged.
    IGunConnection::ConnectStatus g_LastGunStatus = IGunConnection::STATUS_NONE;
    // .data:004278c8 — server frames run since startup (incremented by the server thread, no reader).
    unsigned int g_ServerFrameCount = 0;
    // .data:00425548 — the server thread's frame period in seconds (1/30). Retail keeps it in
    // writable .data but nothing writes it.
    float g_ServerFramePeriod = 0.0333333351f;
} // namespace

// .data:004278a0 (vtable .rdata:0041d030, set by the static initializer .text:0040b340) — the
// loading screen InitInstance registers with Common: both slots are empty, so Common's
// progress refreshes do nothing in the server.
class CServerLoadingScreen : public ILoadingScreen
{
public:
	virtual void Refresh() override {}   // .text:0040b350
	virtual void Start() override {}    // .text:0040b360 — ILoadingScreen +0x04, never called
};
// Variables local to this file.
namespace
{
    CServerLoadingScreen g_ServerLoadingScreen;
} // namespace

// .text:0040afa0
void LockApp()
{
	WaitForSingleObject(g_AppMutex, INFINITE);
}

// .text:0040afb0
void UnlockApp()
{
	ReleaseMutex(g_AppMutex);
}

// .text:0040cf90 — takes the server mutex; a thread other than the server thread keeps its
// message queue pumped while it waits.
void LockServer()
{
	if (GetCurrentThreadId() == g_ServerThreadID)
	{
		WaitForSingleObject(g_ServerMutex, INFINITE);
		return;
	}
	if (MsgWaitForMultipleObjects(1, &g_ServerMutex, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0 + 1)
		return;

	MSG msg;
	do
	{
		while (PeekMessageA(&msg, NULL, 0, 0, PM_NOREMOVE))
		{
			AfxGetApp()->PumpMessage();
		}
	} while (MsgWaitForMultipleObjects(1, &g_ServerMutex, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1);
}

// .text:0040d040
void UnlockServer()
{
	ReleaseMutex(g_ServerMutex);
}

// The wizard's About box (ctor inlined at .text:0040ca60, dtor 0040ca80, vtable
// .rdata:0041d1d0, empty DoDataExchange 0040cab0, empty message map .rdata:0041d018).
class CAboutDlg : public CDialog
{
public:
	enum { IDD = 100 };

	CAboutDlg() : CDialog(IDD, NULL) {}

protected:
	virtual void DoDataExchange(CDataExchange* dx) {}

	DECLARE_MESSAGE_MAP()
};

BEGIN_MESSAGE_MAP(CAboutDlg, CDialog)
END_MESSAGE_MAP()

// The menu command ids of ServerResources.dll's menu 128 that have no MFC name.
enum MenuCommand
{
	CMD_DEBUG_DEBUG = 32771,
	CMD_DEBUG_AI_DEBUGGER = 32772,
	CMD_EDIT_ACCOUNTS = 32774,
	CMD_CHAT_UNIVERSE = 32775,
	CMD_CHAT_STAR_SYSTEM = 32776,
	CMD_CHAT_PLAYER = 32777,
	CMD_SERVER_NEWS = 32778,
	CMD_DEBUG_CRASH_ME = 32779,
	CMD_VIEW_STATUS_SUMMARY = 32780,
	CMD_VIEW_CONSOLE = 32781,
};

// .rdata:0041cdb8 — ids from ServerResources.dll's menu 128.
BEGIN_MESSAGE_MAP(CFLServerApp, CWinApp)
	ON_COMMAND(ID_APP_ABOUT, &CFLServerApp::OnAppAbout)
	ON_COMMAND(CMD_DEBUG_DEBUG, &CFLServerApp::OnDebugDebug)
	ON_COMMAND(CMD_DEBUG_AI_DEBUGGER, &CFLServerApp::OnDebugAIDebugger)
	ON_UPDATE_COMMAND_UI(CMD_DEBUG_DEBUG, &CFLServerApp::OnUpdateDisabled)
	ON_UPDATE_COMMAND_UI(CMD_EDIT_ACCOUNTS, &CFLServerApp::OnUpdateNeedsServer)
	ON_COMMAND(CMD_EDIT_ACCOUNTS, &CFLServerApp::OnEditAccounts)
	ON_COMMAND(CMD_CHAT_PLAYER, &CFLServerApp::OnChatPlayer)
	ON_UPDATE_COMMAND_UI(CMD_CHAT_PLAYER, &CFLServerApp::OnUpdateNeedsServer)
	ON_COMMAND(CMD_CHAT_STAR_SYSTEM, &CFLServerApp::OnChatStarSystem)
	ON_UPDATE_COMMAND_UI(CMD_CHAT_STAR_SYSTEM, &CFLServerApp::OnUpdateNeedsServer)
	ON_COMMAND(CMD_CHAT_UNIVERSE, &CFLServerApp::OnChatUniverse)
	ON_UPDATE_COMMAND_UI(CMD_CHAT_UNIVERSE, &CFLServerApp::OnUpdateNeedsServer)
	ON_COMMAND(CMD_SERVER_NEWS, &CFLServerApp::OnServerNews)
	ON_UPDATE_COMMAND_UI(CMD_SERVER_NEWS, &CFLServerApp::OnUpdateNeedsServer)
	ON_COMMAND(CMD_DEBUG_CRASH_ME, &CFLServerApp::OnDebugCrashMe)
	ON_UPDATE_COMMAND_UI(CMD_DEBUG_CRASH_ME, &CFLServerApp::OnUpdateDisabled)
	ON_UPDATE_COMMAND_UI(CMD_VIEW_CONSOLE, &CFLServerApp::OnUpdateViewConsole)
	ON_UPDATE_COMMAND_UI(CMD_VIEW_STATUS_SUMMARY, &CFLServerApp::OnUpdateViewStatusSummary)
	ON_COMMAND(CMD_VIEW_STATUS_SUMMARY, &CFLServerApp::OnSwitchView)
	ON_COMMAND(CMD_VIEW_CONSOLE, &CFLServerApp::OnSwitchView)
	ON_COMMAND(ID_FILE_NEW, &CWinApp::OnFileNew)
	ON_COMMAND(ID_FILE_OPEN, &CWinApp::OnFileOpen)
	ON_COMMAND(ID_FILE_PRINT_SETUP, &CWinApp::OnFilePrintSetup)
END_MESSAGE_MAP()

// .text:0040b370
CFLServerApp::CFLServerApp()
	: CWinApp(NULL)
{
	g_App = this;
}

// .text:0040b420
CFLServerApp::~CFLServerApp()
{
	if (m_RichEditModule != NULL)
	{
		FreeLibrary(m_RichEditModule);
		m_RichEditModule = NULL;
	}
	g_App = NULL;
	for (int index = 0; index < m_OwnedStringCount; ++index)
	{
		if (m_OwnedStrings[index] != NULL)
		{
			delete m_OwnedStrings[index];
		}
	}
}

// Helpers local to this file.
namespace
{
    // .text:0040b740 — installed as DALib's g_CriticalWarningFn by InitInstance. Shows the warning
    // with Yes/No; anything but Yes ends the process.
    bool __cdecl CriticalWarning(unsigned int code, const char* text)
    {
    	wchar_t title[0x100];
    	wchar_t message[0x1000];
    	if (LoadIDsString(NULL, IDS_FREELANCER_CRITICAL_WARNING, title, 0x100) == 0)
    	{
    		wcscpy(title, L"Freelancer Critical Warning");
    	}
    	if (LoadIDsString(NULL, code, message, 0x1000) == 0)
    	{
    		wcscpy(message, L"Freelancer has encountered an unknown issue.\n");
    	}
    	if (text != NULL)
    	{
    		wcscat(message, L"\n\n");
    		int length = (int)wcslen(message);
    		MultiByteToWideChar(CP_ACP, 0, text, -1, message + length, 0x1000 - length);
    	}
    	if (MessageBoxW(NULL, message, title, MB_YESNO | MB_ICONQUESTION | MB_SETFOREGROUND) != IDYES)
    	{
    		exit(1);
    	}
    	return true;
    }

    // .text:0040be90 — runs IServerImpl::Startup; exit code 1 when it succeeded.
    UINT __cdecl StartupThreadProc(LPVOID)
    {
    	HRESULT result = CoInitialize(NULL);
    	UINT started = g_Server.Startup(g_TheApp.GetServerControl().GetStartupInfo()) ? 1 : 0;
    	if (result == S_OK || result == S_FALSE)
    	{
    		CoUninitialize();
    	}
    	return started;
    }

    // .text:0040b710 — runs IServerImpl::Shutdown.
    UINT __cdecl ShutdownThreadProc(LPVOID)
    {
    	HRESULT result = CoInitialize(NULL);
    	g_Server.Shutdown();
    	if (result == S_OK || result == S_FALSE)
    	{
    		CoUninitialize();
    	}
    	return 1;
    }

    // .text:0040afc0 — the list-server (gun) thread: once a second, under g_AppMutex, creates the
    // CGunWrapper when there is none, pumps it and logs its status changes. Retail returns with a
    // plain RET (cdecl) although CreateThread calls it stdcall; the port declares it WINAPI.
    DWORD WINAPI GunThreadProc(LPVOID)
    {
    	HRESULT result = CoInitialize(NULL);
    	unsigned int connectTime = 0;
    	wchar_t versionText[0x400];
    	while (g_ServerRunning != 0)
    	{
    		WaitForSingleObject(g_AppMutex, INFINITE);
    		CGunWrapper* wrapper = g_App->GetGunWrapper();
    		if (wrapper == NULL)
    		{
    			_swprintf(versionText, L"%d", g_ServerVersion);
    			ServerControl& control = g_App->GetServerControl();
    			wrapper = new CGunWrapper("..\\exe\\gundll.dll", control.GetMutableAppGUID(),
    				control.GetListServerHost().c_str(), control.GetListServerPort(), versionText);
    			g_App->SetGunWrapper(wrapper);
    		}
    		if (g_App->GetGunWrapper() != NULL)
    		{
    			g_App->GetGunWrapper()->Update();
    			g_App->GetGunWrapper()->DispatchQueue();
    			IGunConnection::ConnectStatus status = g_App->GetGunWrapper()->GetStatus();
    			if (status != g_LastGunStatus)
    			{
    				g_LastGunStatus = status;
    				CString text;
    				switch (status)
    				{
    				case IGunConnection::STATUS_CONNECTING:
    					LoadStringChecked(text, 0xf008);
    					ServerLogf(ErrorCode{ 0x100004 }, (LPCTSTR)text);
    					break;
    				case IGunConnection::STATUS_FAILED:
    					LoadStringChecked(text, 0xf009);
    					ServerLogf(ErrorCode{ 0x100004 }, (LPCTSTR)text);
    					break;
    				case IGunConnection::STATUS_DISCONNECTED:
    					LoadStringChecked(text, 0xf00a);
    					ServerLogf(ErrorCode{ 0x100004 }, (LPCTSTR)text);
    					if (wrapper != NULL)
    					{
    						delete wrapper;
    					}
    					g_App->SetGunWrapper(NULL);
    					break;
    				case IGunConnection::STATUS_CONNECTED:
    					connectTime = timeGetTime() / 1000;
    					LoadStringChecked(text, 0xf00b);
    					ServerLogf(ErrorCode{ 0x100004 }, (LPCTSTR)text);
    					LoadStringChecked(text, 0xf00c);
    					ServerLogf(ErrorCode{ 0x100004 }, (LPCTSTR)text);
    					if (g_App != NULL)
    					{
    						g_App->UpdateGunReport();
    					}
    					break;
    				}
    			}
    			// A connection is dropped and re-made after 13 hours (46800 s).
    			if (status == IGunConnection::STATUS_CONNECTED && timeGetTime() / 1000 - connectTime > 46800)
    			{
    				if (wrapper != NULL)
    				{
    					delete wrapper;
    				}
    				g_App->SetGunWrapper(NULL);
    			}
    		}
    		ReleaseMutex(g_AppMutex);
    		Sleep(1000);
    	}
    	if (result == S_OK || result == S_FALSE)
    	{
    		CoUninitialize();
    	}
    	return 0;
    }

    // The FPU setup of InitInstance and the server thread (inlined in both in retail):
    // "unmask FPU exceptions" clears the zero-divide / overflow / invalid masks of the current
    // control word, otherwise every exception is masked with 53-bit precision.
    void SetupServerFpu(bool unmaskExceptions)
    {
    	if (unmaskExceptions)
    	{
    		_clearfp();
    		_control87(_controlfp(0, 0) & ~(_EM_ZERODIVIDE | _EM_OVERFLOW | _EM_INVALID), 0x8001f);
    	}
    	else
    	{
    		_control87(0x9001f, 0xfffff);
    	}
    }

    // .text:0040cb40 — the server thread: loads motd.dat, then runs IServerImpl::Update /
    // ElapseTime at 30 Hz under g_ServerMutex, handing the run permission back and forth with the
    // local client, and records the frame time and ServerStats in the document.
    DWORD WINAPI ServerThreadProc(LPVOID)
    {
    	HRESULT result = CoInitialize(NULL);

    	char motdPath[0x400] = "";
    	g_Players.MakeLocalUserPath(motdPath, "motd.dat");
    	FILE* motdFile = fopen(motdPath, "rb");
    	if (motdFile != NULL)
    	{
    		wchar_t motdText[0x1400] = L"";
    		fread(motdText, 0x2800, 1, motdFile);
    		motdText[0x13ff] = L'\0';
    		fclose(motdFile);
    		size_t length = wcslen(motdText);
    		g_Motd.assign(motdText, length);
    		// Retail pushes &g_Motd, which ApplyServerNews ignores.
    		ApplyServerNews();
    	}

    	CFLServerDoc* document = NULL;
    	if (g_App != NULL)
    	{
    		SetupServerFpu(g_App->GetServerControl().IsUnmaskFpuExceptions());
    		int savedLevel = g_App->GetServerControl().GetLogLevel();
    		g_App->GetServerControl().SetLogLevel(4);
    		CString text;
    		LoadStringChecked(text, 0xf011);
    		ServerLogf(ErrorCode{ 0x100004 }, (LPCTSTR)text);
    		g_App->GetServerControl().SetLogLevel(savedLevel);
    		document = static_cast<CFLServerDoc*>(g_App->GetMainDocument());
    	}

    	long long lastTicks = Timing::ReadTicks();
    	srand(timeGetTime());
    	while (g_ServerRunning != 0)
    	{
    		long long ticks = Timing::ReadTicks();
    		long long deltaTicks = ticks - lastTicks;
    		double elapsed = Timing::Seconds(deltaTicks);
    		// x87 compare: equal or unordered skips the sleep.
    		if ((double)g_ServerFramePeriod > elapsed)
    		{
    			SleepEx((DWORD)(long)(((double)g_ServerFramePeriod - elapsed) * 1000.0), FALSE);
    		}
    		DWORD frameStart = timeGetTime();
    		WaitForServerRunPermission();
    		lastTicks = ticks;
    		Timing::Read();
    		LockServer();
    		g_Server.Update();
    		Timing::UpdateGlobalTime(elapsed);
    		g_Server.ElapseTime((float)elapsed);
    		ReleaseMutex(g_ServerMutex);
    		Timing::Read();
    		++g_ServerFrameCount;
    		GiveClientRunPermission();
    		DWORD frameEnd = timeGetTime();
    		if (document == NULL)
    			continue;

    		document->SetLoad((int)(frameEnd - frameStart));
    		ServerStats stats;
    		g_Server.GetServerStats(stats);
    		document->SetStats(&stats);
    	}
    	if (result == S_OK || result == S_FALSE)
    	{
    		CoUninitialize();
    	}
    	return 0;
    }
} // namespace


// .text:0040b840
BOOL CFLServerApp::InitInstance()
{
	HMODULE eulaModule = LoadLibraryA("..\\EBUEula.dll");
	if (eulaModule == NULL)
	{
		eulaModule = LoadLibraryA("EBUEula.dll");
		if (eulaModule == NULL)
		{
			MessageBoxA(NULL, "FreeLancer failed to attach to EBUEula.dll.", "Notice", MB_ICONHAND);
			return FALSE;
		}
	}
	typedef int (__cdecl* EbuEulaFn)(const char* registryKey, const char* eulaPath,
		const char* warrantyPath, int flag);
	EbuEulaFn ebuEula = (EbuEulaFn)GetProcAddress(eulaModule, "EBUEula");
	if (ebuEula == NULL)
	{
		FreeLibrary(eulaModule);
		MessageBoxA(NULL, "FreeLancer failed to find EBUEula entry point.", "Notice", MB_ICONHAND);
		return FALSE;
	}
	const char* warrantyPath = GetFileAttributesA("..\\Warranty.rtf") != INVALID_FILE_ATTRIBUTES
		? "..\\Warranty.rtf" : NULL;
	int accepted = ebuEula("Software\\Microsoft\\Microsoft Games\\Freelancer\\1.0",
		"..\\EULA.rtf", warrantyPath, 1);
	FreeLibrary(eulaModule);
	if (accepted == 0)
	{
		return FALSE;
	}

	g_CriticalWarningFn = CriticalWarning;

	char modulePath[0x104] = {};
	GetModuleFileNameA(GetModuleHandleA(NULL), modulePath, 0x104);
	unsigned int major;
	unsigned int minor;
	unsigned int build;
	if (DACOM_GetDllVersion(modulePath, &major, &minor, &build) != 0)
	{
		major = 1;
		minor = 0;
		build = 0xb;
	}
	g_ServerVersion = (((minor & 0xff) | (major << 8)) << 16) | (build & 0xffff);

	HMODULE resourceModule = LoadLibraryA("ServerResources.dll");
	if (resourceModule != NULL)
	{
		AfxSetResourceHandle(resourceModule);
	}

	SetIsMPServer(true);
	m_StartupPending = true;
	m_ShuttingDown = false;

	if (!AfxOleInit())
	{
		AfxMessageBox(100, 0, (UINT)-1);
		return FALSE;
	}
	// Retail calls CWinApp::Enable3dControls here: obsolete in MFC 14 (3-D controls are always
	// on), so there is nothing to call.

	if (m_RichEditModule == NULL)
	{
		m_RichEditModule = LoadLibraryA("RICHED20.DLL");
		if (m_RichEditModule == NULL)
		{
			AfxMessageBox("Failed to load RichText DLL.", 0, 0);
			return FALSE;
		}
	}

	AddResourceDll(LoadLibraryA("resources.dll"));
	InstallCrashHandler(L"Freelancer-Server");   // u"" .data:004256a0

	m_ServerControl.SetTitle("FLServer -");
	SetRegistryKey("Microsoft");
	LoadStdProfileSettings(4);
	m_ServerControl.SetServerPort(0);
	m_ServerControl.SetMaxPlayers(0x10);

	CSingleDocTemplate* docTemplate = new CSingleDocTemplate(0x80,
		RUNTIME_CLASS(CFLServerDoc), RUNTIME_CLASS(CMainFrame), RUNTIME_CLASS(CFLServerView));
	docTemplate->SetContainerInfo(6);
	AddDocTemplate(docTemplate);

	CFLServerCommandLineInfo commandLine;
	ParseCommandLine(commandLine);

	SetupServerFpu(m_ServerControl.IsUnmaskFpuExceptions());

	if (!ProcessShellCommand(commandLine))
	{
		return FALSE;
	}

	CFrameWnd* frame = static_cast<CFrameWnd*>(m_pMainWnd);
	m_MainView = frame->GetActiveView();
	m_SummaryForm = new CFLSummaryForm;
	m_MainDocument = frame->GetActiveDocument();

	CCreateContext context;
	context.m_pCurrentDoc = m_MainDocument;
	CRect rect(0, 0, 0, 0);
	{
		CString name;
		LoadStringChecked(name, 0xf00d);
		// Retail calls the virtual CWnd::Create; CFormView::Create is protected in MFC 14, so
		// dispatch through the public CWnd declaration.
		static_cast<CWnd*>(m_SummaryForm)->Create(NULL, name, WS_CHILD, rect, m_pMainWnd, AFX_IDW_PANE_FIRST + 1, &context);
		SendMessageA(m_SummaryForm->m_hWnd, WM_INITIALUPDATE, 0, 0);
	}
	SwitchView();
	if (m_SummaryForm != NULL)
	{
		m_SummaryForm->ResizeParentToFit(FALSE);
	}
	m_pMainWnd->ShowWindow(SW_SHOW);

	RegisterLoadingScreen(&g_ServerLoadingScreen);

	m_ServerControl.SetINIPath(modulePath);
	m_ServerControl.SetClientModulePath("RemoteClient.dll");
	{
		int savedLevel = m_ServerControl.GetLogLevel();
		m_ServerControl.SetLogLevel(4);
		CString text;
		LoadStringChecked(text, 0xf00e);
		ServerLogf(ErrorCode{ 0x100004 }, (LPCTSTR)text);
		m_ServerControl.SetLogLevel(savedLevel);
	}
	// Port-only: the notice of [Developer] server_traffic_panes, read by the frame's OnCreate.
	WriteServerTrafficPanesNotice();

	UpdateWindow(m_pMainWnd->m_hWnd);
	RedrawWindow(m_pMainWnd->m_hWnd, NULL, NULL, RDW_UPDATENOW | RDW_ALLCHILDREN);
	RedrawWindow(m_SummaryForm->m_hWnd, NULL, NULL, RDW_UPDATENOW | RDW_ALLCHILDREN);

	if (!DALib::Startup(NULL, "DACOMsrv.ini"))
	{
		return FALSE;
	}
	// Retail passes g_TheApp's own buffers (.data:00427133 / 00427237).
	ReadFreelancerINI(m_ServerControl.GetINIPath());
	ReadFreelancerINI(m_ServerControl.GetLocalServerINIPath());

	CServerConfigDlg configDlg(NULL);
	if (configDlg.DoModal() != IDOK)
	{
		return FALSE;
	}
	UpdateWindow(m_pMainWnd->m_hWnd);
	SetServerLogFunction(ServerLogf);
	DoWaitCursor(1);
	m_StartupThread = AfxBeginThread(StartupThreadProc, NULL, THREAD_PRIORITY_NORMAL, 0, CREATE_SUSPENDED, NULL);
	if (m_StartupThread == NULL)
	{
		return FALSE;
	}
	m_StartupThread->m_bAutoDelete = FALSE;
	::ResumeThread(m_StartupThread->m_hThread);
	return TRUE;
}

// .text:0040b6f0
int CFLServerApp::ExitInstance()
{
	DALib::CloseData();
	DALib::Shutdown(NULL);
	return 0;
}

// .text:0040d670 — PollStartupThread inlined, its result unused.
BOOL CFLServerApp::OnIdle(LONG count)
{
	PollStartupThread();
	return CWinApp::OnIdle(count);
}

// .text:0040b510
bool CFLServerApp::BeginShutdown()
{
	if (m_ShuttingDown)
	{
		return true;
	}
	m_ShuttingDown = true;
	if (g_ServerRunning != 0)
	{
		g_ServerRunning = 0;
		if (g_ServerThread != NULL)
		{
			// Up to 600 waits of 100 ms, pumping the UI between them; a failed pump or the
			// last wait kills the server thread.
			int tries = 600;
			if (WaitForSingleObject(g_ServerThread, 100) == WAIT_TIMEOUT)
			{
				for (;;)
				{
					MSG msg;
					if (PeekMessageA(&msg, NULL, 0, 0, PM_NOREMOVE))
					{
						do
						{
							if (!PumpMessage())
							{
								TerminateThread(g_ServerThread, 0);
								break;
							}
						} while (PeekMessageA(&msg, NULL, 0, 0, PM_NOREMOVE));
					}
					if (--tries == 0)
					{
						TerminateThread(g_ServerThread, 0);
						break;
					}
					if (WaitForSingleObject(g_ServerThread, 100) != WAIT_TIMEOUT)
					{
						break;
					}
				}
			}
			CloseHandle(g_ServerThread);
			g_ServerThread = NULL;
		}
		if (g_GunThread != NULL)
		{
			WaitForSingleObject(g_GunThread, INFINITE);
			CloseHandle(g_GunThread);
			g_GunThread = NULL;
		}
	}

	LockApp();
	if (m_GunWrapper != NULL)
	{
		delete m_GunWrapper;
		m_GunWrapper = NULL;
	}
	UnlockApp();

	m_ShutdownThread = AfxBeginThread(ShutdownThreadProc, NULL, THREAD_PRIORITY_HIGHEST, 0, CREATE_SUSPENDED, NULL);
	if (m_ShutdownThread != NULL)
	{
		m_ShutdownThread->m_bAutoDelete = FALSE;
		::ResumeThread(m_ShutdownThread->m_hThread);
		m_ShutdownDlg.SetWaitThread(CShutdownDlg::WAIT_SHUTDOWN_THREAD);
		m_ShutdownDlg.DoModal();
		return true;
	}
	g_Server.Shutdown();
	return true;
}

// .text:0040b6a0
bool CFLServerApp::PollShutdownThread()
{
	if (m_ShutdownThread == NULL)
		return true;

	if (WaitForSingleObject(m_ShutdownThread->m_hThread, 0) == WAIT_TIMEOUT)
	{
		return false;
	}
	if (m_ShutdownThread != NULL)
	{
		delete m_ShutdownThread;
	}
	m_ShutdownThread = NULL;
	m_ShuttingDown = false;
	return true;
}

// .text:0040c100
bool CFLServerApp::PollStartupThread()
{
	if (m_StartupThread == NULL)
	{
		return true;
	}
	DWORD exitCode;
	bool started = false;
	if (GetExitCodeThread(m_StartupThread->m_hThread, &exitCode))
	{
		if (exitCode == STILL_ACTIVE)
		{
			return false;
		}
		started = exitCode == 1;
		if (m_StartupThread != NULL)
		{
			delete m_StartupThread;
		}
		m_StartupThread = NULL;
		DoWaitCursor(-1);
		m_StartupPending = false;
	}
	return OnServerStartupFinished(started);
}

// .text:0040bf20
void CFLServerApp::WaitForStartupThread()
{
	if (m_StartupPending)
	{
		m_ShutdownDlg.SetWaitThread(CShutdownDlg::WAIT_STARTUP_THREAD);
		m_ShutdownDlg.DoModal();
	}
}

// .text:0040bf50
bool CFLServerApp::OnServerStartupFinished(bool started)
{
	if (started)
	{
		g_ServerRunning = 1;
		int savedLevel = m_ServerControl.GetLogLevel();
		m_ServerControl.SetLogLevel(4);
		{
			CString text;
			LoadStringChecked(text, 0xf00f);
			ServerLogf(ErrorCode{ 0x100004 }, (LPCTSTR)text);
		}
		m_ServerControl.SetLogLevel(savedLevel);
		// KERNEL32 CreateThread; the CWinThread member hides the name here.
		g_ServerThread = ::CreateThread(NULL, 0, ServerThreadProc, NULL, 0, &g_ServerThreadID);
		if (g_ServerThread == NULL)
		{
			g_ServerRunning = 0;
			return false;
		}
		g_GunThread = m_ServerControl.IsListServerReporting()
			? ::CreateThread(NULL, 0, GunThreadProc, NULL, 0, NULL) : NULL;
	}
	SetRemoteClientSessionName(m_ServerControl.GetServerName().c_str());
	SetRemoteClientPassword(m_ServerControl.GetServerPassword().c_str());
	SetRemoteClientResponseData(m_ServerControl.GetAllowPvp() != 0, m_ServerControl.GetAllowNewPlayers() != 0,
		(int)g_ServerVersion, m_ServerControl.GetServerDescription().c_str(), g_Server.GetServerID(),
		g_Server.GetServerSig());
	static_cast<CMainFrame*>(m_pMainWnd)->OpenBandwidthLog(m_ServerControl.GetBandwidthLogPath());
	return true;
}

// .text:0040c190 — returns whether a [Freelancer] "Data path" was found (and opened).
bool CFLServerApp::ReadFreelancerINI(const char* path)
{
	INIReader reader;
	bool dataPath = false;
	if (!reader.Open(path, false))
		return dataPath;

	while (reader.ReadHeader())
	{
		if (reader.IsHeader("Freelancer"))
		{
			while (reader.ReadValue())
			{
				if (reader.IsValue("Data path"))
				{
					DALib::OpenData(reader.GetValueString());
					dataPath = true;
				}
				else if (reader.IsValue("AppGUID"))
				{
					GUID guid;
					m_ServerControl.SetAppGUID(ParseGUID(reader.GetValueString(), &guid));
				}
			}
		}
		else if (reader.IsHeader("ListServer"))
		{
			while (reader.ReadValue())
			{
				if (reader.IsValue("hostname"))
				{
					m_ServerControl.SetListServerHost(reader.GetValueString());
				}
				else if (reader.IsValue("port"))
				{
					m_ServerControl.SetListServerPort((int)reader.GetValueFloat(0));
				}
			}
		}
		else if (reader.IsHeader("Server"))
		{
			// Retail tests "death_penalty" and ignores the answer.
			while (reader.ReadValue())
			{
				reader.IsValue("death_penalty");
			}
		}
		else if (reader.IsHeader("Resources"))
		{
			while (reader.ReadValue())
			{
				if (reader.IsValue("DLL"))
				{
					AddResourceDll(LoadLibraryA(reader.GetValueString()));
				}
			}
		}
	}
	return dataPath;
}

// .text:0040c6f0 — publishes the session description to the list server through the gun
// host: the session name, then "gameOpts" (ports, max players, password flag, PvP, new
// players, signature, server id) and "GameDesc" (the description).
bool CFLServerApp::UpdateGunReport()
{
	if (!m_ServerControl.IsListServerReporting())
	{
		return true;
	}
	bool result = true;
	WaitForSingleObject(g_AppMutex, INFINITE);
	IGunHost* host = m_GunWrapper != NULL ? m_GunWrapper->GetHost() : NULL;
	if (host != NULL && host->CreateSession(m_ServerControl.GetServerName().c_str()) == 0)
	{
		wchar_t text[0x400];
		wchar_t* cursor = text;
		std::vector<unsigned long> ports;
		GetRemoteClientPort(ports);
		std::vector<unsigned long>::iterator it = ports.begin();
		while (it != ports.end())
		{
			cursor += _swprintf(cursor, L"%u", *it);
			++it;
			if (it == ports.end())
			{
				break;
			}
			wcscat(cursor, L",");
			cursor += 1;
		}
		const wchar_t* password = m_ServerControl.GetServerPassword().c_str();
		_swprintf(cursor, L":%d:%d:%d:%d:%S:%d", m_ServerControl.GetStartupInfo().MaxPlayers,
			wcslen(password) > 0 ? 1 : 0, (int)m_ServerControl.GetAllowPvp(),
			(int)m_ServerControl.GetAllowNewPlayers(), g_Server.GetServerSig(), g_Server.GetServerID());
		host->SetProperty(0, "GameOpts", text);
		host->SetProperty(0, "GameDesc", m_ServerControl.GetServerDescription().c_str());
	}
	else
	{
		result = false;
	}
	ReleaseMutex(g_AppMutex);
	return result;
}

LPCTSTR CFLServerApp::GetServerTitle() const
{
	// app +0x704 == m_ServerControl +0x638.
	return m_ServerControl.GetTitle();
}

// .text:0040d420
CView* CFLServerApp::SwitchView()
{
	CFrameWnd* frame = static_cast<CFrameWnd*>(m_pMainWnd);
	CView* oldView = frame->GetActiveView();
	CView* newView = m_MainView;
	if (oldView == m_MainView)
	{
		GetWindowRect(m_pMainWnd->m_hWnd, &m_ConsoleFrameRect);
		newView = m_SummaryForm;
	}

	// The two views swap control ids so the active one is always AFX_IDW_PANE_FIRST.
	LONG oldID = GetWindowLongA(oldView->m_hWnd, GWL_ID);
	LONG newID = GetWindowLongA(newView->m_hWnd, GWL_ID);
	SetWindowLongA(oldView->m_hWnd, GWL_ID, newID);
	SetWindowLongA(newView->m_hWnd, GWL_ID, oldID);
	oldView->ShowWindow(SW_HIDE);
	newView->ShowWindow(SW_SHOW);

	HWND frameWnd = m_pMainWnd->GetSafeHwnd();
	if (newView == m_SummaryForm)
	{
		SetWindowLongA(frameWnd, GWL_STYLE, GetWindowLongA(frameWnd, GWL_STYLE) & ~WS_THICKFRAME);
	}
	else
	{
		SetWindowLongA(frameWnd, GWL_STYLE, GetWindowLongA(frameWnd, GWL_STYLE) | WS_THICKFRAME);
	}

	static_cast<CFrameWnd*>(m_pMainWnd)->SetActiveView(newView, TRUE);
	static_cast<CFrameWnd*>(m_pMainWnd)->RecalcLayout(TRUE);
	InvalidateRect(newView->m_hWnd, NULL, TRUE);

	if (newView == m_SummaryForm)
	{
		m_SummaryForm->ResizeParentToFit(FALSE);
		return oldView;
	}
	m_pMainWnd->SetWindowPos(NULL, 0, 0, m_ConsoleFrameRect.right - m_ConsoleFrameRect.left,
		m_ConsoleFrameRect.bottom - m_ConsoleFrameRect.top, SWP_NOMOVE | SWP_NOZORDER);
	return oldView;
}

// .text:0040cae0
void CFLServerApp::OnAppAbout()
{
	CAboutDlg aboutDlg;
	aboutDlg.DoModal();
}

// .text:0040cf50
void CFLServerApp::OnDebugDebug()
{
}

// .text:0040cf40
void CFLServerApp::OnDebugAIDebugger()
{
}

// .text:0040cf60 / 0040d410
void CFLServerApp::OnUpdateDisabled(CCmdUI* cmdUI)
{
	cmdUI->Enable(FALSE);
}

// .text:0040d050 / 0040d230 / 0040d290 / 0040d2f0 / 0040d3e0 — enabled once the startup
// thread has finished.
void CFLServerApp::OnUpdateNeedsServer(CCmdUI* cmdUI)
{
	cmdUI->Enable(m_StartupThread == NULL);
}

// .text:0040d070 — modal "Manage Accounts & Characters".
void CFLServerApp::OnEditAccounts()
{
	CAccountsDlg accountsDlg(NULL);
	accountsDlg.DoModal();
}

// .text:0040d1f0 — the modeless "Choose A Player" box: brought to the front when it already
// exists, created otherwise.
void CFLServerApp::OnChatPlayer()
{
	if (g_ChoosePlayerDlg.m_hWnd != NULL)
	{
		g_ChoosePlayerDlg.ShowWindow(SW_SHOW);
		BringWindowToTop(g_ChoosePlayerDlg.m_hWnd);
		return;
	}
	g_ChoosePlayerDlg.Create(CChoosePlayerDlg::IDD, NULL);
	g_ChoosePlayerDlg.ShowWindow(SW_SHOW);
}

// .text:0040d250 — the modeless "Select A Star System" box, as OnChatPlayer.
void CFLServerApp::OnChatStarSystem()
{
	if (g_SelectStarSystemDlg.m_hWnd != NULL)
	{
		g_SelectStarSystemDlg.ShowWindow(SW_SHOW);
		BringWindowToTop(g_SelectStarSystemDlg.m_hWnd);
		return;
	}
	g_SelectStarSystemDlg.Create(CSelectStarSystemDlg::IDD, NULL);
	g_SelectStarSystemDlg.ShowWindow(SW_SHOW);
}

// .text:0040d2b0 — the modeless universe chat box (dialog 0x92, .data:0042a6a8), as
// OnChatPlayer.
void CFLServerApp::OnChatUniverse()
{
	if (g_UniverseChatDlg.m_hWnd != NULL)
	{
		g_UniverseChatDlg.ShowWindow(SW_SHOW);
		BringWindowToTop(g_UniverseChatDlg.m_hWnd);
		return;
	}
	g_UniverseChatDlg.Create(CUniverseChatDlg::IDD, NULL);
	g_UniverseChatDlg.ShowWindow(SW_SHOW);
}

// .text:0040d310 — modal "Edit Server News".
void CFLServerApp::OnServerNews()
{
	CServerNewsDlg newsDlg(NULL);
	newsDlg.DoModal();
}

// .text:0040d400 — "Crash Me": a deliberate write through a null pointer.
void CFLServerApp::OnDebugCrashMe()
{
	*(volatile char*)0 = 0;
}

// .text:0040d580
void CFLServerApp::OnUpdateViewConsole(CCmdUI* cmdUI)
{
	if (static_cast<CFrameWnd*>(m_pMainWnd)->GetActiveView() == m_MainView)
	{
		cmdUI->Enable(FALSE);
		cmdUI->SetCheck(1);
		return;
	}
	cmdUI->Enable(TRUE);
	cmdUI->SetCheck(0);
}

// .text:0040d5c0
void CFLServerApp::OnUpdateViewStatusSummary(CCmdUI* cmdUI)
{
	if (static_cast<CFrameWnd*>(m_pMainWnd)->GetActiveView() == m_SummaryForm)
	{
		cmdUI->Enable(FALSE);
		cmdUI->SetCheck(1);
		return;
	}
	cmdUI->Enable(TRUE);
	cmdUI->SetCheck(0);
}

// .text:0040d600
void CFLServerApp::OnSwitchView()
{
	SwitchView();
}
