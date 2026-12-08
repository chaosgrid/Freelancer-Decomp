// The server-host settings object (ServerControl, 0x9b0 bytes in retail) that FLServer keeps
// by value in the app.
//
// It owns the server log file, the freelancer.ini and SrvLocal ini paths, the list-server
// host and port, the AppGUID and the SStartupInfo the app hands to IServer::Startup. Field
// offsets are retail's; the std members are modern std types, so offsets past +0x618 hold only
// in retail.
//
// Retail: FLServer.exe, class ServerControl (the name follows the app member m_ServerControl).

#pragma once

#include <string>
#include <vector>
#include <fstream>

#include "Server/IServerTypes.h"   // SStartupInfo

// Retail: at CFLServerApp+0xcc, ctor .text:00401440, dtor .text:00401730. No RTTI or string
// names the class.
// .data:004278c0 -- the exe's packed version, written by CFLServerApp::InitInstance, read by
// SetTitle.
extern unsigned int g_ServerVersion;

// .text:0040aee0 -- CString::LoadString(Id); on failure the string becomes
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
	bool SetServerPort(unsigned int port);              // StartupParams +0x20c
	void SetBandwidthLogPath(const char* path);
	void SetAllowNewPlayers(unsigned char value);       // StartupParams +0x211
	unsigned char GetAllowNewPlayers() const;
	void SetAllowPvp(unsigned char value);              // StartupParams +0x210
	unsigned char GetAllowPvp() const;
	void SetAutoAcceptConfig(bool value);

	char const* GetBandwidthLogPath() const { return m_BandwidthLogPath; }
	char const* GetINIPath() const { return m_INIPath; }
	char const* GetLocalServerINIPath() const { return LocalServerINIPath; }
	void AssignServerPassword(wchar_t const* text, size_t length) { ServerPassword.assign(text, length); }
	unsigned int GetMaxConsoleLines() const { return m_MaxConsoleLines; }
	unsigned int GetConsoleTrimLines() const { return m_ConsoleTrimLines; }
	char const* GetTitle() const { return m_Title; }
	std::string const& GetListServerHost() const { return m_ListServerHost; }
	std::wstring const& GetServerName() const { return m_ServerName; }
	std::wstring const& GetServerDescription() const { return m_ServerDescription; }
	int GetLogLevel() const { return m_LogLevel; }
	StartupInfo const& GetStartupInfo() const { return StartupParams; }
	bool IsLogOpen() const { return m_LogOpen; }

	char INIFileName[0x104];           // +0x000 "freelancer.ini"
	char Field_0x104[0x104];           // +0x104 zeroed by the ctor (00401540, rep stos of 0x104 bytes), never read or
                                    // written otherwise
private:
	char m_BandwidthLogPath[0x104];      // +0x208 "FLServerBWLog-%u.txt" from the command line; passed to CMainFrame
public:
	char INIDir[0x100];                // +0x30c _splitpath dir of SetINIPath's argument
	char INIDrive[3];                  // +0x40c _splitpath drive
private:
	char m_INIPath[0x104];               // +0x40f full freelancer.ini path
public:
	char LocalServerINIPath[0x104];    // +0x513 same directory, "SrvLocal-" + INIFileName
	std::wstring ServerPassword;       // +0x618 empty after the ctor; set by the Server Configuration dialog
	bool ListServerReporting;         // +0x628 NOT touched by the ctor (static object: zero). Set by the
	                                   //        Server Configuration dialog's "Internet Accessible" box; gates
	                                   //        the gun thread and UpdateGunReport
private:
	unsigned int m_MaxConsoleLines;      // +0x62c 100000; SetMaxConsoleLines accepts 1..100000; ServerLogf trims
	                                   //        the console once its line count exceeds it
	unsigned int m_ConsoleTrimLines;     // +0x630 200; SetConsoleTrimLines accepts 1..m_MaxConsoleLines-1; lines
	                                   //        TrimLines deletes
	float m_UpdatePeriod;                // +0x634 0.05f; SetUpdateRate stores 1/Rate (Rate in 1..60)
	char m_Title[0x100];                 // +0x638 "<prefix> <version>" formatted by SetTitle
	std::string m_ListServerHost;        // +0x738 "localhost"; [ListServer] hostname
public:
	int ListServerPort;                // +0x748 0x9988; [ListServer] port
private:
	std::wstring m_ServerName;           // +0x74c Server Configuration dialog, 0x42-byte buffer
	std::wstring m_ServerDescription;    // +0x75c Server Configuration dialog, 0x102-byte buffer
	std::ofstream* m_LogFile;            // +0x76c
public:
	std::vector<int> LogCategories;    // +0x770 starts as { 0x10000 }; command-line pushes; ServerLogf
	                                   //        accepts a non-zero-level line only if Code>>4 is listed
private:
	int m_LogLevel;                      // +0x780 4; SetLogLevel accepts 1..7
public:
	GUID AppGUID;                      // +0x784 [Freelancer] AppGUID
	bool Field_0x794;                  // +0x794 set true by the ctor (00401501), never read
	StartupInfo StartupParams;          // +0x798 handed to IServer::Startup
private:
	bool m_LogOpen;                     // +0x9ac
public:
	bool UnmaskFpuExceptions;         // +0x9ad false; command line /X; InitInstance and the server thread
	                                   //        unmask zero-divide/overflow/invalid when set
	bool AutoAcceptConfig;            // +0x9ae false; set by the /C command-line switch; its only reader,
	                                   //        CServerConfigDlg::OnInitDialog, then accepts a loaded
	                                   //        FLServer.cfg through OnOK without waiting for the user
private:
};
