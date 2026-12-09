// The FLServer.exe application object (CFLServerApp, a CWinApp): starts and stops the server
// threads, owns the server-host settings (ServerControl), the summary form and the shutdown
// dialog, and handles the menu commands.
//
// Code all over the exe reaches the app through the g_App pointer; the single object is g_TheApp.
//
// Retail: FLServer.exe, class CFLServerApp.

#pragma once

#include <string>

#include "ServerControl.h"
#include "Common/INIReader.h"
#include "ShutdownDlg.h"

class CGunWrapper;
class CFLServerDoc;
class CFLSummaryForm;

class CFLServerApp : public CWinApp
{
public:
	CFLServerApp();
	virtual ~CFLServerApp();

	// CWinApp overrides.
	virtual BOOL InitInstance();
	virtual BOOL OnIdle(LONG count);
	virtual int ExitInstance();

	// Stops the server and gun threads, starts the Server.dll shutdown thread and runs the
	// shutdown dialog until it has finished.
	bool BeginShutdown();
	// True once the shutdown thread has finished (or none is running).
	bool PollShutdownThread();
	// True once the startup thread has finished (or none is running); on completion runs
	// OnServerStartupFinished and returns its result.
	bool PollStartupThread();
	bool IsShuttingDown() const { return m_ShuttingDown; }
	// While the startup thread runs, closing the frame waits for it in the shutdown dialog.
	void WaitForStartupThread();
	bool IsStartupPending() const { return m_StartupPending; }

	CView* GetMainView() const { return m_MainView; }
	CFLSummaryForm* GetSummaryForm() const { return m_SummaryForm; }

	// The window/document title kept by m_ServerControl (set from "FLServer -" by InitInstance
	// through ServerControl::SetTitle); CFLServerDoc::SetTitle always uses it.
	LPCTSTR GetServerTitle() const;

	CGunWrapper* GetGunWrapper() const { return m_GunWrapper; }
	void SetGunWrapper(CGunWrapper* value) { m_GunWrapper = value; }
	ServerControl const& GetServerControl() const { return m_ServerControl; }
	ServerControl& GetServerControl() { return m_ServerControl; }
	CDocument* GetMainDocument() const { return m_MainDocument; }

	// Toggles the frame between the console view and the summary form; returns the view that
	// was active before.
	CView* SwitchView();

protected:
	bool OnServerStartupFinished(bool started);
	// Reads [Freelancer] / [ListServer] / [Server] / [Resources] of an ini file; returns true
	// if a "Data path" was found and opened.
	bool ReadFreelancerINI(const char* path);
public:
	// Refreshes the gun (matchmaking) report; called by the gun thread.
	bool UpdateGunReport();

protected:
	// Message handlers.
	afx_msg void OnAppAbout();
	afx_msg void OnDebugDebug();
	afx_msg void OnDebugAIDebugger();
	afx_msg void OnUpdateDisabled(CCmdUI* cmdUI);
	afx_msg void OnUpdateNeedsServer(CCmdUI* cmdUI);
	afx_msg void OnEditAccounts();
	afx_msg void OnChatPlayer();
	afx_msg void OnChatStarSystem();
	afx_msg void OnChatUniverse();
	afx_msg void OnServerNews();
	afx_msg void OnDebugCrashMe();
	afx_msg void OnUpdateViewConsole(CCmdUI* cmdUI);
	afx_msg void OnUpdateViewStatusSummary(CCmdUI* cmdUI);
	afx_msg void OnSwitchView();

	DECLARE_MESSAGE_MAP()

private:
	CGunWrapper* m_GunWrapper = nullptr;      // DALib gun (matchmaking) reporter
	ServerControl m_ServerControl;

	// Strings owned by the app, freed by the destructor. Their only writer in the original
	// (add a name unless already present, at most 64) is never called, so the array stays
	// empty; the writer is not ported.
	std::string* m_OwnedStrings[64] = {};
	int m_OwnedStringCount = 0;

	RECT m_ConsoleFrameRect = {};             // frame rect saved when leaving the console
	CView* m_MainView = nullptr;              // main frame's active view after startup
	CFLSummaryForm* m_SummaryForm = nullptr;
	CDocument* m_MainDocument = nullptr;      // main frame's active document
	HMODULE m_RichEditModule = nullptr;       // RICHED20.DLL
	CWinThread* m_StartupThread = nullptr;    // runs IServerImpl::Startup
	CWinThread* m_ShutdownThread = nullptr;   // runs IServerImpl::Shutdown
	bool m_StartupPending = false;
	bool m_ShuttingDown = false;
	CShutdownDlg m_ShutdownDlg;
};

extern CFLServerApp g_TheApp;
// Set by the constructor, cleared by the destructor.
extern CFLServerApp* g_App;

extern HANDLE g_AppMutex;
extern HANDLE g_ServerMutex;
extern int g_ServerRunning;
extern HANDLE g_ServerThread;
extern DWORD g_ServerThreadID;
extern HANDLE g_GunThread;

void LockApp();
void UnlockApp();
void LockServer();
void UnlockServer();
