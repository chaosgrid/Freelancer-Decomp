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

// .data:004278c0
unsigned int g_ServerVersion = 0;

// Helpers local to this file.
namespace
{
    // .data:00425420 -> .data:00425424 "SrvLocal-"
    const char* g_LocalServerPrefix = "SrvLocal-";

    // .data:00425fd8 -- an empty wide string the ctor assigns to ServerName / m_ServerDescription.
    const wchar_t g_EmptyWide[1] = { 0 };
} // namespace

bool LoadStringChecked(CString& out, UINT id)
{
	const bool loaded = out.LoadString(id) != 0;
	if (!loaded)
	{
		out = "<Invalid resource id>";
	}
	return loaded;
}

// .text:00401440 — stores in retail order.
ServerControl::ServerControl()
	: m_ServerPassword()
	, m_MaxConsoleLines(100000)
	, m_ConsoleTrimLines(200)
	, m_ListServerHost()
	, m_ServerName()
	, m_ServerDescription()
	, m_LogFile(nullptr)
	, m_LogCategories()
	, m_LogLevel(4)
	, Field_0x794(true)
	, m_LogOpen(false)
	, m_UnmaskFpuExceptions(false)
	, m_AutoAcceptConfig(false)
{
	memset(m_INIFileName, 0, sizeof(m_INIFileName));
	memset(m_INIPath, 0, sizeof(m_INIPath));
	memset(Field_0x104, 0, sizeof(Field_0x104));
	memset(&m_StartupInfo, 0, sizeof(m_StartupInfo));
	m_StartupInfo.AllowPvp = 0;
	m_StartupInfo.Port = 0x36d9;
	m_StartupInfo.AllowNewPlayers = 1;
	memset(m_INIDir, 0, sizeof(m_INIDir));
	memset(m_INIDrive, 0, sizeof(m_INIDrive));

	strcpy(m_INIFileName, "freelancer.ini");
	strcpy(m_INIPath, "freelancer.ini");

	m_UpdatePeriod = 0.05f;
	memset(m_Title, 0, sizeof(m_Title));

	m_ListServerHost.assign("localhost");
	m_ListServerPort = 0x9988;
	m_ServerName.assign(g_EmptyWide);
	m_ServerDescription.assign(g_EmptyWide);

	memset(m_BandwidthLogPath, 0, sizeof(m_BandwidthLogPath));
	memset(m_LocalServerINIPath, 0, sizeof(m_LocalServerINIPath));

	m_LogCategories.insert(m_LogCategories.end(), 1, 0x10000);

	memset(&m_AppGUID, 0, sizeof(m_AppGUID));
}

// .text:00401730
ServerControl::~ServerControl()
{
	if (!m_LogOpen)
		return;

	if (m_LogFile != nullptr)
	{
		delete m_LogFile;
	}
	m_LogFile = nullptr;
	m_LogOpen = false;
}

// .text:004018b0
bool ServerControl::SetAppGUID(const GUID* guid)
{
	m_AppGUID = *guid;
	return true;
}

// .text:004018e0
bool ServerControl::SetINIPath(const char* path)
{
	if (*path == '\0')
	{
		strcpy(m_INIPath, m_INIFileName);
		strcpy(m_LocalServerINIPath, g_LocalServerPrefix);
		strcat(m_LocalServerINIPath, m_INIFileName);
	}
	else
	{
		_splitpath(path, m_INIDrive, m_INIDir, nullptr, nullptr);
		_makepath(m_INIPath, m_INIDrive, m_INIDir, m_INIFileName, nullptr);

		char localName[0x104];
		strcpy(localName, g_LocalServerPrefix);
		strcat(localName, m_INIFileName);
		_makepath(m_LocalServerINIPath, m_INIDrive, m_INIDir, localName, nullptr);
	}
	strcpy(m_StartupInfo.INIPath, m_INIPath);
	return true;
}

// .text:00401a20 — a 0x104-character path passes the length test, so retail's copy writes its
// terminator into m_StartupInfo.IniPath[0]; the copy goes through the struct base to keep that.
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
	memcpy((char*)&m_StartupInfo, modulePath, length + 1);
	return true;
}

// .text:00401a70
bool ServerControl::SetMaxPlayers(unsigned int maxPlayers)
{
	if (maxPlayers == 0)
	{
		return false;
	}
	m_StartupInfo.MaxPlayers = maxPlayers;
	return true;
}

// .text:00401a90 — retail stores the new stream even when the open failed (failbit set);
// m_LogOpen only tracks that the allocation succeeded.
bool ServerControl::OpenLog(const char* fileName)
{
	if (m_LogOpen)
	{
		if (m_LogFile != nullptr)
		{
			delete m_LogFile;
		}
		m_LogFile = nullptr;
		m_LogOpen = false;
	}
	m_LogOpen = false;
	m_LogFile = new std::ofstream(fileName, std::ios::out);
	if (m_LogFile != nullptr)
	{
		m_LogOpen = true;
	}
	return m_LogOpen;
}

// .text:00401c70
bool ServerControl::CloseLog()
{
	if (!m_LogOpen)
	{
		return false;
	}
	if (m_LogFile != nullptr)
	{
		delete m_LogFile;
	}
	m_LogFile = nullptr;
	m_LogOpen = false;
	return true;
}

// .text:00401cb0
bool ServerControl::WriteLog(const char* data, int count)
{
	if (!m_LogOpen || m_LogFile == nullptr)
	{
		return false;
	}
	m_LogFile->write(data, count);
	m_LogFile->flush();
	return true;
}

// .text:00401d40
bool ServerControl::AddLogCategory(int category)
{
	m_LogCategories.insert(m_LogCategories.end(), 1, category);
	return true;
}

// .text:00401f00
bool ServerControl::SetLogLevel(int level)
{
	if (level > 0 && level < 8)
	{
		m_LogLevel = level;
		return true;
	}
	return false;
}

// .text:00401f20
bool ServerControl::SetMaxConsoleLines(unsigned int value)
{
	if (value != 0 && value <= 100000)
	{
		m_MaxConsoleLines = value;
		return true;
	}
	return false;
}

// .text:00401f40
bool ServerControl::SetConsoleTrimLines(unsigned int value)
{
	if (value != 0 && value <= m_MaxConsoleLines - 1)
	{
		m_ConsoleTrimLines = value;
		return true;
	}
	return false;
}

// .text:00401f70 — x87 compares: a NaN Rate passes both range tests.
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
	m_UpdatePeriod = (float)(1.0 / (double)rate);
	return true;
}

// .text:00401fc0 — Title cut to 0xff bytes.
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
		strcpy(m_Title, buffer);
	}
	else
	{
		_mbsnbcpy((unsigned char*)m_Title, (const unsigned char*)buffer, 0xff);
	}
	return true;
}

// .text:004020e0
bool ServerControl::SetListServerHost(const char* hostName)
{
	m_ListServerHost.assign(hostName);
	return true;
}

// .text:004021a0
bool ServerControl::SetListServerPort(int port)
{
	m_ListServerPort = port;
	return true;
}

// .text:004021b0
bool ServerControl::SetServerName(const wchar_t* name)
{
	m_ServerName.assign(name);
	return true;
}

// .text:00402270
bool ServerControl::SetServerDescription(const wchar_t* text)
{
	m_ServerDescription.assign(text);
	return true;
}

// .text:00402330
bool ServerControl::SetServerPort(unsigned int port)
{
	m_StartupInfo.Port = port;
	return true;
}

// .text:00402340
void ServerControl::SetBandwidthLogPath(const char* path)
{
	strncpy(m_BandwidthLogPath, path, 0x104);
	m_BandwidthLogPath[0x103] = '\0';
}

// .text:00402370
void ServerControl::SetAllowNewPlayers(unsigned char value)
{
	m_StartupInfo.AllowNewPlayers = value;
}

// .text:00402380 — returns the raw byte.
unsigned char ServerControl::GetAllowNewPlayers() const
{
	return m_StartupInfo.AllowNewPlayers;
}

// .text:00402390
void ServerControl::SetAllowPvp(unsigned char value)
{
	m_StartupInfo.AllowPvp = value;
}

// .text:004023a0
unsigned char ServerControl::GetAllowPvp() const
{
	return m_StartupInfo.AllowPvp;
}

// .text:004023b0
void ServerControl::SetAutoAcceptConfig(bool value)
{
	m_AutoAcceptConfig = value;
}
