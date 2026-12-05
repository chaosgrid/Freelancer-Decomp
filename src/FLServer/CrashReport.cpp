// FLServer.exe crash reporting: the unhandled-exception filter. It closes a hosted DirectPlay
// session (CDPServer::CrashCleanup), runs dxdiag, and hands the crash report to Dr. Watson.
//
// Non-MFC translation unit on purpose: no StdAfx.h, so Net.h and ErrorHandler.h
// can be included without the MFC CObject clash. InstallCrashHandler is declared in
// CrashReport.h.
//
// Retail: FLServer.exe. freelancer.exe has the same code.

#include "CrashReport.h"

#include "DALib/Net.h"           // CDPServer::CrashCleanup
#include "Common/ErrorHandler.h" // ErrorHandler::deactivate

#include <windows.h>
#include <string.h>
#include <wchar.h>

// Helpers local to this file.
namespace
{
	// .data:00426300 — the '|'-separated list of files Dr. Watson attaches, 0x410 wchar ending
	// where g_CrashAppName begins. In FLServer.exe only AppendDxDiagReport writes it, so it holds
	// at most the dxdiag report.
	wchar_t g_CrashReportFiles[0x410];

	// .data:00426b20 — the application name handed to Dr. Watson (0x80 wchar, the last one
	// forced to zero).
	wchar_t g_CrashAppName[0x80];

	// .text:00408b70 — run "dxdiag.exe <temp>\dxdiag.txt", wait up to 60 s and, unless
	// it timed out, append the report path to g_CrashReportFiles.
	void AppendDxDiagReport()
	{
		STARTUPINFOA startupInfo;
		memset(&startupInfo, 0, sizeof(startupInfo));
		PROCESS_INFORMATION processInfo;
		processInfo.hProcess = NULL;
		processInfo.hThread = NULL;
		processInfo.dwProcessId = 0;
		startupInfo.cb = 0x44;
		processInfo.dwThreadId = 0;

		char reportPath[0x104];
		GetTempPathA(0x104, reportPath);
		strcat(reportPath, "dxdiag.txt");

		char commandLine[0x104];
		wsprintfA(commandLine, "dxdiag.exe %s", reportPath);
		if (CreateProcessA(NULL, commandLine, NULL, NULL, FALSE, 0x4000020, NULL, NULL,
			&startupInfo, &processInfo) == 0)
		{
			return;
		}

		if (WaitForSingleObject(processInfo.hProcess, 60000) != WAIT_TIMEOUT)
		{
			if (wcslen(g_CrashReportFiles) != 0)
			{
				wcscat(g_CrashReportFiles, L"|");
			}
			size_t length = wcslen(g_CrashReportFiles);
			MultiByteToWideChar(CP_UTF8, 0, reportPath, -1, g_CrashReportFiles + length,
				(int)(0x410 - length));
			// Retail quirk: the terminator lands 0x104 wchar past the old end, not after the
			// appended text.
			g_CrashReportFiles[length + 0x104] = L'\0';
		}
		CloseHandle(processInfo.hProcess);
		CloseHandle(processInfo.hThread);
	}

	// .text:00408cc0 — the unhandled-exception filter. Breakpoint (0x80000003) and
	// single-step (0x80000004) go to the next handler. Everything else: close a hosted
	// DirectPlay session, then hand the crash to Dr. Watson (dw15.exe) through a 0x1c50-byte
	// shared block and wait for it. Returns EXCEPTION_EXECUTE_HANDLER unless dw15 says the
	// process may continue.
	LONG WINAPI CrashFilter(EXCEPTION_POINTERS* info)
	{
		LONG result = 1;
		DWORD code = info->ExceptionRecord->ExceptionCode;
		if (code == EXCEPTION_BREAKPOINT || code == EXCEPTION_SINGLE_STEP)
		{
			return 0;
		}

		__try
		{
			CDPServer::CrashCleanup();
		}
		__except (EXCEPTION_EXECUTE_HANDLER)
		{
		}

		SECURITY_ATTRIBUTES security;
		security.lpSecurityDescriptor = NULL;
		security.nLength = 0xc;
		security.bInheritHandle = TRUE;
		// The shared block the crash reporter reads, in bytes.
		DWORD const CRASH_BLOCK_BYTES = 0x1c50;
		HANDLE mapping = CreateFileMappingA(INVALID_HANDLE_VALUE, &security, PAGE_READWRITE, 0,
			CRASH_BLOCK_BYTES, NULL);
		if (mapping == NULL)
		{
			return result;
		}

		unsigned char* block = (unsigned char*)MapViewOfFile(mapping,
			FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, 0);
		if (block != NULL)
		{
			memset(block, 0, CRASH_BLOCK_BYTES);
			HANDLE eventDone = CreateEventA(&security, FALSE, FALSE, NULL);
			if (eventDone != NULL)
			{
				HANDLE eventAlive = CreateEventA(&security, FALSE, FALSE, NULL);
				if (eventAlive != NULL)
				{
					HANDLE mutex = CreateMutexA(&security, FALSE, NULL);
					if (mutex != NULL)
					{
						if (DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(),
							GetCurrentProcess(), (HANDLE*)(block + 0x24), 0x1f0fff, TRUE, 0) != 0)
						{
							DWORD* words = (DWORD*)block;
							words[1] = GetCurrentProcessId();
							words[2] = GetCurrentThreadId();
							*(HANDLE*)(block + 0x1c) = eventDone;
							*(HANDLE*)(block + 0x14) = eventAlive;
							*(HANDLE*)(block + 0x20) = mutex;
							words[0] = 0x1c50;
							*(EXCEPTION_POINTERS**)(block + 0x10) = info;
							*(void**)(block + 0xc) = info->ExceptionRecord->ExceptionAddress;
							words[0x34 / 4] = 1;
							words[0x3c / 4] = 0x10;
							wcscpy((wchar_t*)(block + 0x48), g_CrashAppName);
							strcpy((char*)(block + 0x1148), "Microsoft\\PCHealth\\ErrorReporting\\DW");
							strcpy((char*)(block + 0x1040),
								"HKLM\\Software\\Microsoft\\Microsoft Games\\Freelancer\\1.0\\"
								"DigitalProductID");

							HKEY key;
							if (RegOpenKeyExA(HKEY_LOCAL_MACHINE,
								"Software\\Microsoft\\Microsoft Games\\Freelancer\\1.0", 0,
								KEY_QUERY_VALUE, &key) == ERROR_SUCCESS)
							{
								DWORD langID;
								DWORD size = 4;
								if (RegQueryValueExA(key, "LangID", NULL, NULL, (BYTE*)&langID,
									&size) == ERROR_SUCCESS)
								{
									words[0x1144 / 4] = langID + 0x400;
								}
								RegCloseKey(key);
							}

							words[0x28 / 4] = 0x100;
							memcpy(block + 0x1210, L"common.dll", sizeof(L"common.dll"));

							char modulePath[0x104];
							GetModuleFileNameA(NULL, modulePath, 0x104);
							MultiByteToWideChar(CP_UTF8, 0, modulePath, -1,
								(wchar_t*)(block + 0xb8), 0x104);

							AppendDxDiagReport();
							memcpy(block + 0x1418, g_CrashReportFiles,
								(wcslen(g_CrashReportFiles) + 1) * sizeof(wchar_t));

							ErrorHandler::Deactivate();

							STARTUPINFOA startupInfo;
							memset(&startupInfo, 0, sizeof(startupInfo));
							startupInfo.cb = 0x44;
							PROCESS_INFORMATION processInfo;
							processInfo.hProcess = NULL;
							processInfo.hThread = NULL;
							processInfo.dwProcessId = 0;
							processInfo.dwThreadId = 0;

							char arguments[0x104];
							wsprintfA(arguments, " -x -s %u", (UINT_PTR)mapping);
							if (CreateProcessA("dw15.exe", arguments, NULL, NULL, TRUE, 0x4000020,
								NULL, NULL, &startupInfo, &processInfo) == 0)
							{
								result = 0;
							}
							else
							{
								bool waiting = true;
								do
								{
									if (WaitForSingleObject(eventDone, 20000) == WAIT_OBJECT_0)
									{
										if (WaitForSingleObject(eventAlive, 1) == WAIT_OBJECT_0)
										{
											waiting = false;
											if (words[0x2c / 4] == 0x10)
											{
												result = 0;
											}
										}
									}
									else
									{
										DWORD mutexWait = WaitForSingleObject(mutex, 20000);
										if (mutexWait == WAIT_TIMEOUT)
										{
											waiting = false;
										}
										else if (mutexWait == WAIT_ABANDONED)
										{
											waiting = false;
											ReleaseMutex(mutex);
										}
										else
										{
											if (WaitForSingleObject(eventDone, 1) != WAIT_OBJECT_0)
											{
												SetEvent(eventAlive);
												waiting = false;
											}
											else if (WaitForSingleObject(eventAlive, 1) == WAIT_OBJECT_0)
											{
												waiting = false;
											}
											ReleaseMutex(mutex);
										}
									}
								} while (waiting);
							}
						}
						CloseHandle(mutex);
					}
					CloseHandle(eventAlive);
				}
				CloseHandle(eventDone);
			}
			UnmapViewOfFile(block);
		}
		CloseHandle(mapping);
		return result;
	}
} // namespace

// .text:004090f0
void InstallCrashHandler(const wchar_t* appName)
{
	wcsncpy(g_CrashAppName, appName, 0x80);
	g_CrashAppName[0x7f] = L'\0';
	SetUnhandledExceptionFilter(CrashFilter);
}
