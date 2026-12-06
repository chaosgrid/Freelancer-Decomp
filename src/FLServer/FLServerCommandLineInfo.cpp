// Implementation of the FLServer.exe command-line parser: each switch fills a setting of
// g_App->m_ServerControl, and unknown parameters are logged.
//
// The class is declared in FLServerCommandLineInfo.h.
//
// Retail: FLServer.exe, class CFLServerCommandLineInfo.

#include "StdAfx.h"
#include "FLServerCommandLineInfo.h"
#include "FLServerApp.h"        // g_App, ServerControl
#include "FLServerView.h"    // ServerLogf, ErrorCode
#include "Port/MsvcrtCompat.h"   // MsvcrtAtoi

#include <cstdio>
#include <ctime>

// Helpers local to this file.
namespace
{
	// ServerLogf code of every message ParseParam writes.
	const ErrorCode COMMAND_LINE_LOG_CODE = { 0x100052 };

	// Logs string resource Id formatted with one argument (CString destroyed after the log).
	template <typename ArgType>
	void LogCommandLineError(UINT id, ArgType arg)
	{
		CString format;
		LoadStringChecked(format, id);
		ServerLogf(COMMAND_LINE_LOG_CODE, (LPCTSTR)format, arg);
	}
} // namespace

// .text:00413880 — only flags are parsed, and only once the app pointer exists; everything
// else goes to CCommandLineInfo::ParseParam. Numeric switches use (MSVCRT) atoi; a rejected
// value is logged with resource strings 0xf01f..0xf024. 'C' falls through into the unknown-
// switch path (retail has no break there): it sets m_ServerControl's flag, logs 0xf025 and hands
// the parameter to MFC as well.
void CFLServerCommandLineInfo::ParseParam(const TCHAR* param, BOOL flag, BOOL last)
{
	if (!flag || g_App == NULL)
	{
		CCommandLineInfo::ParseParam(param, flag, last);
		return;
	}

	ServerControl& control = g_App->GetServerControl();
	switch (param[0])
	{
	case 'B':
	case 'b':
		if (param[1] == 0)
		{
			time_t now;
			char path[0x100];
			sprintf(path, "FLServerBWLog-%u.txt", (unsigned int)time(&now));
			control.SetBandwidthLogPath(path);
		}
		else
		{
			control.SetBandwidthLogPath(param + 1);
		}
		return;

	case 'P':
	case 'p':
	{
		const int value = MsvcrtAtoi(param + 1);
		if (!control.SetServerPort((unsigned int)value))
		{
			LogCommandLineError(0xf01f, value);
		}
		return;
	}

	case 'L':
	case 'l':
		if (!control.OpenLog(param + 1))
		{
			LogCommandLineError(0xf020, param + 1);
		}
		return;

	case 'S':
	case 's':
	{
		const int value = MsvcrtAtoi(param + 1);
		if (!control.SetLogLevel(value))
		{
			LogCommandLineError(0xf021, value);
		}
		return;
	}

	case 'M':
	case 'm':
	{
		const int value = MsvcrtAtoi(param + 1);
		if (!control.SetMaxConsoleLines((unsigned int)value))
		{
			LogCommandLineError(0xf022, value);
		}
		return;
	}

	case 'T':
	case 't':
	{
		const int value = MsvcrtAtoi(param + 1);
		if (!control.SetConsoleTrimLines((unsigned int)value))
		{
			LogCommandLineError(0xf023, value);
		}
		return;
	}

	case 'H':
	case 'h':
	{
		// Rate is left unset when sscanf matches nothing, as in retail.
		float rate;
		sscanf(param + 1, "%f", &rate);
		if (!control.SetUpdateRate(rate))
		{
			LogCommandLineError(0xf024, (double)rate);
		}
		return;
	}

	case 'E':
	case 'e':
		control.AddLogCategory((int)(signed char)param[1]);
		return;

	case 'X':
	case 'x':
		if (param[1] == '+' || param[1] == 0)
		{
			control.SetUnmaskFpuExceptions(true);
		}
		else if (param[1] == '-')
		{
			control.SetUnmaskFpuExceptions(false);
		}
		return;

	case 'C':
	case 'c':
		control.SetAutoAcceptConfig(true);
		// fall through: retail continues into the unknown-switch path.
	default:
	{
		CString format;
		LoadStringChecked(format, 0xf025);
		ServerLogf(COMMAND_LINE_LOG_CODE, (LPCTSTR)format, param);
		CCommandLineInfo::ParseParam(param, flag, last);
		return;
	}
	}
}
