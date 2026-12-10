// The server-host settings object (ServerControl) that FLServer keeps by value in the app.
//
// It owns the server log file, the freelancer.ini and SrvLocal ini paths, the list-server
// host and port, the AppGUID and the StartupInfo the app hands to IServer::Startup.
//
// Retail: FLServer.exe, class ServerControl (the name follows the app member m_ServerControl).

#pragma once

#include <string>
#include <vector>
#include <fstream>

#include "Server/IServerTypes.h"

// The exe's packed version, written by CFLServerApp::InitInstance, read by SetTitle.
extern unsigned int g_ServerVersion;

// CString::LoadString(id); on failure the string becomes
// "<Invalid resource id>". Returns whether the load succeeded.
bool LoadStringChecked(CString& out, UINT id);

class ServerControl
{
public:
	ServerControl();
	~ServerControl();

	bool SetAppGUID(const GUID* guid);
	bool SetINIPath(const char* path);
	bool SetClientModulePath(const char* modulePath);
	bool SetMaxPlayers(unsigned int maxPlayers);
	bool OpenLog(const char* fileName);
	bool CloseLog();
	bool WriteLog(const char* data, int count);
	bool AddLogCategory(int category);
	bool SetLogLevel(int level);
	bool SetMaxConsoleLines(unsigned int value);
	bool SetConsoleTrimLines(unsigned int value);
	bool SetUpdateRate(float rate);
	bool SetTitle(const char* prefix);
	bool SetListServerHost(const char* hostName);
	bool SetListServerPort(int port);
	bool SetServerName(const wchar_t* name);
	bool SetServerDescription(const wchar_t* text);
	bool SetServerPort(unsigned int port);              // StartupParams.Port
	void SetBandwidthLogPath(const char* path);
	void SetAllowNewPlayers(unsigned char value);       // StartupParams.AllowNewPlayers
	unsigned char GetAllowNewPlayers() const;
	void SetAllowPvp(unsigned char value);              // StartupParams.AllowPvp
	unsigned char GetAllowPvp() const;
	void SetAutoAcceptConfig(bool value);

	StartupInfo const& GetStartupInfo() const { return StartupParams; }

	char INIFileName[0x104];           // "freelancer.ini"
	// The original has a 0x104-byte char buffer here that the ctor zeroes; nothing reads it.
	// "FLServerBWLog-%u.txt" from the command line; passed to CMainFrame.
	char BandwidthLogPath[0x104];
	char INIDir[0x100];                // _splitpath dir of SetINIPath's argument
	char INIDrive[3];                  // _splitpath drive
	char INIPath[0x104];               // full freelancer.ini path
	char LocalServerINIPath[0x104];    // same directory, "SrvLocal-" + INIFileName
	// Empty after the ctor; set by the Server Configuration dialog.
	std::wstring ServerPassword;
	// Not set by the ctor (static object: zero). Set by the Server Configuration dialog's
	// "Internet Accessible" box; gates the gun thread and UpdateGunReport.
	bool ListServerReporting;
	// 100000; SetMaxConsoleLines accepts 1..100000; ServerLogf trims the console once its line
	// count exceeds it.
	unsigned int MaxConsoleLines;
	// 200; SetConsoleTrimLines accepts 1..MaxConsoleLines-1; the lines TrimLines deletes.
	unsigned int ConsoleTrimLines;
	float UpdatePeriod;                // 0.05f; SetUpdateRate stores 1/rate (rate in 1..60)
	char Title[0x100];                 // "<prefix> <version>" formatted by SetTitle
	std::string ListServerHost;        // "localhost"; [ListServer] hostname
	int ListServerPort;                // 0x9988; [ListServer] port
	std::wstring ServerName;           // Server Configuration dialog, 0x42-byte buffer
	std::wstring ServerDescription;    // Server Configuration dialog, 0x102-byte buffer
	std::ofstream* LogFile;
	// Starts as { 0x10000 }; the command line adds more; ServerLogf accepts a non-zero-level
	// line only if code.Value >> 4 is listed.
	std::vector<int> LogCategories;
	int LogLevel;                      // 4; SetLogLevel accepts 1..7
	GUID AppGUID;                      // [Freelancer] AppGUID
	// The original has a bool here that the ctor sets to true; nothing reads it.
	StartupInfo StartupParams;          // handed to IServer::Startup
	bool LogOpen;
	// false; command line /X; InitInstance and the server thread unmask zero-divide, overflow
	// and invalid when set.
	bool UnmaskFpuExceptions;
	// false; set by the /C command-line switch; its only reader, CServerConfigDlg::OnInitDialog,
	// then accepts a loaded FLServer.cfg through OnOK without waiting for the user.
	bool AutoAcceptConfig;
};
