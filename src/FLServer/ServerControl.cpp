// Implementation of the server-host settings object: the setters for the ini and module paths,
// log file and levels, console limits, list-server address and server name, and the log writer.
//
// The class is declared in ServerControl.h.
//
// Retail: FLServer.exe, class ServerControl.

#include "StdAfx.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <mbstring.h>

#include "ServerControl.h"

unsigned int g_ServerVersion = 0;

// Helpers local to this file.
namespace
{
    // .data:00425420 -> .data:00425424 "SrvLocal-"
    const char* g_LocalServerPrefix = "SrvLocal-";

    // .data:00425fd8 -- an empty wide string the ctor assigns to ServerName / ServerDescription.
    const wchar_t g_EmptyWide[1] = { 0 };
} // namespace

// Retail: 0x0040aee0
bool LoadStringChecked(CString& out, UINT id)
{
	const bool loaded = out.LoadString(id) != 0;
	if (!loaded)
	{
		out = "<Invalid resource id>";
	}
	return loaded;
}

// Stores in retail order.
// Retail: 0x00401440
ServerControl::ServerControl()
	: ServerPassword()
	, MaxConsoleLines(100000)
	, ConsoleTrimLines(200)
	, ListServerHost()
	, ServerName()
	, ServerDescription()
	, LogFile(nullptr)
	, LogCategories()
	, LogLevel(4)
	, Field_0x794(true)
	, LogOpen(false)
	, UnmaskFpuExceptions(false)
	, AutoAcceptConfig(false)
{
	memset(INIFileName, 0, sizeof(INIFileName));
	memset(INIPath, 0, sizeof(INIPath));
	memset(Field_0x104, 0, sizeof(Field_0x104));
	memset(&StartupParams, 0, sizeof(StartupParams));
	StartupParams.AllowPvp = 0;
	StartupParams.Port = 0x36d9;
	StartupParams.AllowNewPlayers = 1;
	memset(INIDir, 0, sizeof(INIDir));
	memset(INIDrive, 0, sizeof(INIDrive));

	strcpy(INIFileName, "freelancer.ini");
	strcpy(INIPath, "freelancer.ini");

	UpdatePeriod = 0.05f;
	memset(Title, 0, sizeof(Title));

	ListServerHost.assign("localhost");
	ListServerPort = 0x9988;
	ServerName.assign(g_EmptyWide);
	ServerDescription.assign(g_EmptyWide);

	memset(BandwidthLogPath, 0, sizeof(BandwidthLogPath));
	memset(LocalServerINIPath, 0, sizeof(LocalServerINIPath));

	LogCategories.insert(LogCategories.end(), 1, 0x10000);

	memset(&AppGUID, 0, sizeof(AppGUID));
}

// Retail: 0x00401730
ServerControl::~ServerControl()
{
	if (!LogOpen)
		return;

	if (LogFile != nullptr)
	{
		delete LogFile;
	}
	LogFile = nullptr;
	LogOpen = false;
}

// Retail: 0x004018b0
bool ServerControl::SetAppGUID(const GUID* guid)
{
	AppGUID = *guid;
	return true;
}

// Retail: 0x004018e0
bool ServerControl::SetINIPath(const char* path)
{
	if (*path == '\0')
	{
		strcpy(INIPath, INIFileName);
		strcpy(LocalServerINIPath, g_LocalServerPrefix);
		strcat(LocalServerINIPath, INIFileName);
	}
	else
	{
		_splitpath(path, INIDrive, INIDir, nullptr, nullptr);
		_makepath(INIPath, INIDrive, INIDir, INIFileName, nullptr);

		char localName[0x104];
		strcpy(localName, g_LocalServerPrefix);
		strcat(localName, INIFileName);
		_makepath(LocalServerINIPath, INIDrive, INIDir, localName, nullptr);
	}
	strcpy(StartupParams.INIPath, INIPath);
	return true;
}

// A 0x104-character path passes the length test, so retail's copy writes its
// terminator into StartupParams.IniPath[0]; the copy goes through the struct base to keep that.
// Retail: 0x00401a20
bool ServerControl::SetClientModulePath(const char* modulePath)
{
	if (*modulePath == '\0')
	{
		return false;
	}
	const size_t length = strlen(modulePath);
	if (length > 0x104)
	{
		return false;
	}
	memcpy((char*)&StartupParams, modulePath, length + 1);
	return true;
}

// Retail: 0x00401a70
bool ServerControl::SetMaxPlayers(unsigned int maxPlayers)
{
	if (maxPlayers == 0)
	{
		return false;
	}
	StartupParams.MaxPlayers = maxPlayers;
	return true;
}

// Retail stores the new stream even when the open failed (failbit set);
// LogOpen only tracks that the allocation succeeded.
// Retail: 0x00401a90
bool ServerControl::OpenLog(const char* fileName)
{
	if (LogOpen)
	{
		if (LogFile != nullptr)
		{
			delete LogFile;
		}
		LogFile = nullptr;
		LogOpen = false;
	}
	LogOpen = false;
	LogFile = new std::ofstream(fileName, std::ios::out);
	if (LogFile != nullptr)
	{
		LogOpen = true;
	}
	return LogOpen;
}

// Retail: 0x00401c70
bool ServerControl::CloseLog()
{
	if (!LogOpen)
	{
		return false;
	}
	if (LogFile != nullptr)
	{
		delete LogFile;
	}
	LogFile = nullptr;
	LogOpen = false;
	return true;
}

// Retail: 0x00401cb0
bool ServerControl::WriteLog(const char* data, int count)
{
	if (!LogOpen || LogFile == nullptr)
	{
		return false;
	}
	LogFile->write(data, count);
	LogFile->flush();
	return true;
}

// Retail: 0x00401d40
bool ServerControl::AddLogCategory(int category)
{
	LogCategories.insert(LogCategories.end(), 1, category);
	return true;
}

// Retail: 0x00401f00
bool ServerControl::SetLogLevel(int level)
{
	if (level > 0 && level < 8)
	{
		LogLevel = level;
		return true;
	}
	return false;
}

// Retail: 0x00401f20
bool ServerControl::SetMaxConsoleLines(unsigned int value)
{
	if (value != 0 && value <= 100000)
	{
		MaxConsoleLines = value;
		return true;
	}
	return false;
}

// Retail: 0x00401f40
bool ServerControl::SetConsoleTrimLines(unsigned int value)
{
	if (value != 0 && value <= MaxConsoleLines - 1)
	{
		ConsoleTrimLines = value;
		return true;
	}
	return false;
}

// x87 compares: a NaN Rate passes both range tests.
// Retail: 0x00401f70
bool ServerControl::SetUpdateRate(float rate)
{
	if ((double)rate > 60.0)
	{
		return false;
	}
	if ((double)rate < 1.0)
	{
		return false;
	}
	UpdatePeriod = (float)(1.0 / (double)rate);
	return true;
}

// Title cut to 0xff bytes.
// Retail: 0x00401fc0
bool ServerControl::SetTitle(const char* prefix)
{
	if (prefix == nullptr || *prefix == '\0')
	{
		return false;
	}

	CString format;
	LoadStringChecked(format, 0xf027);

	char buffer[0x100];
	const unsigned int high = g_ServerVersion >> 16;
	sprintf(buffer, (const char*)format, prefix, (high >> 8) & 0xff, high & 0xff, g_ServerVersion & 0xffff);
	if (strlen(buffer) < 0x100)
	{
		strcpy(Title, buffer);
	}
	else
	{
		_mbsnbcpy((unsigned char*)Title, (const unsigned char*)buffer, 0xff);
	}
	return true;
}

// Retail: 0x004020e0
bool ServerControl::SetListServerHost(const char* hostName)
{
	ListServerHost.assign(hostName);
	return true;
}

// Retail: 0x004021a0
bool ServerControl::SetListServerPort(int port)
{
	ListServerPort = port;
	return true;
}

// Retail: 0x004021b0
bool ServerControl::SetServerName(const wchar_t* name)
{
	ServerName.assign(name);
	return true;
}

// Retail: 0x00402270
bool ServerControl::SetServerDescription(const wchar_t* text)
{
	ServerDescription.assign(text);
	return true;
}

// Retail: 0x00402330
bool ServerControl::SetServerPort(unsigned int port)
{
	StartupParams.Port = port;
	return true;
}

// Retail: 0x00402340
void ServerControl::SetBandwidthLogPath(const char* path)
{
	strncpy(BandwidthLogPath, path, 0x104);
	BandwidthLogPath[0x103] = '\0';
}

// Retail: 0x00402370
void ServerControl::SetAllowNewPlayers(unsigned char value)
{
	StartupParams.AllowNewPlayers = value;
}

// Returns the raw byte.
// Retail: 0x00402380
unsigned char ServerControl::GetAllowNewPlayers() const
{
	return StartupParams.AllowNewPlayers;
}

// Retail: 0x00402390
void ServerControl::SetAllowPvp(unsigned char value)
{
	StartupParams.AllowPvp = value;
}

// Retail: 0x004023a0
unsigned char ServerControl::GetAllowPvp() const
{
	return StartupParams.AllowPvp;
}

// Retail: 0x004023b0
void ServerControl::SetAutoAcceptConfig(bool value)
{
	AutoAcceptConfig = value;
}
