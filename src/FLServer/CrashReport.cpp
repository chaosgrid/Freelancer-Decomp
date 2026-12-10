// FLServer.exe crash reporting: the unhandled-exception filter. It closes a hosted DirectPlay
// session (CDPServer::CrashCleanup), runs dxdiag, and hands the crash report to Dr. Watson.
//
// Non-MFC translation unit on purpose: no StdAfx.h, so Net.h and ErrorHandler.h
// can be included without the MFC CObject clash. InstallCrashHandler is declared in
// CrashReport.h.
//
// Retail: FLServer.exe. freelancer.exe has the same code.

#include "CrashReport.h"

#include "DALib/Net.h"
#include "Common/ErrorHandler.h"

#include <windows.h>
#include <stddef.h>
#include <string.h>
#include <wchar.h>

// Helpers local to this file.
namespace
{
	// The '|'-separated list of files Dr. Watson attaches. In FLServer.exe only
	// AppendDxDiagReport writes it, so it holds at most the dxdiag report.
	wchar_t g_CrashReportFiles[0x410];

	// The application name handed to Dr. Watson (0x80 wchar, the last one forced to zero).
	wchar_t g_CrashAppName[0x80];

	// The 0x1c50-byte block CrashFilter maps for Dr. Watson (dw15.exe, handed over as
	// "-x -s <mapping>"): the dw15 SDK's shared-memory block, laid out as the client's copy in
	// src/Freelancer/Client/Core/Main.cpp. Member names follow that SDK's where the use agrees
	// (the wait loop is its sample loop: wait on EventAlive, then poll EventDone; signal
	// EventDone under the mutex when dw15 stops pinging). The string sizes are the gaps between
	// the members written; the members never written are Field<offset>.
	struct DwSharedMem
	{
		DWORD Size;                           // +0x00 0x1c50
		DWORD ProcessID;                      // +0x04
		DWORD ThreadID;                       // +0x08
		void* ExceptionAddress;               // +0x0c
		EXCEPTION_POINTERS* ExceptionPointers; // +0x10
		HANDLE EventDone;                     // +0x14 polled after EventAlive; set when giving up
		DWORD Field18;                        // +0x18
		HANDLE EventAlive;                    // +0x1c dw15's ping, waited on for 20 s
		HANDLE Mutex;                         // +0x20
		HANDLE Process;                       // +0x24 DuplicateHandle of this process, inheritable
		DWORD BehaviorFlags;                  // +0x28 0x100
		DWORD Result;                         // +0x2c read back: 0x10 = continue the search
		DWORD Field30;                        // +0x30
		DWORD OfferFlags;                     // +0x34 1
		DWORD Field38;                        // +0x38
		DWORD LetRunFlags;                    // +0x3c 0x10
		DWORD Field40;                        // +0x40
		DWORD Field44;                        // +0x44
		wchar_t FormalAppName[0x38];          // +0x48 g_CrashAppName
		wchar_t ModuleFileName[0x104];        // +0xb8 GetModuleFileNameA, widened
		// +0x2c0..+0x103f never written (zero-filled mapping): the SDK's message / server /
		// LCID-key strings.
		unsigned char Field2C0[0x1040 - 0x2c0];
		char PidRegKey[0x104];                // +0x1040 the DigitalProductID value's path
		DWORD LcidUI;                         // +0x1144 LangID + 0x400
		char RegSubPath[0xc8];                // +0x1148 "Microsoft\PCHealth\ErrorReporting\DW"
		wchar_t DotDataDlls[0x104];           // +0x1210 L"common.dll"
		wchar_t AdditionalFiles[(0x1c50 - 0x1418) / 2]; // +0x1418 g_CrashReportFiles
	};

	static_assert(sizeof(DwSharedMem) == 0x1c50, "dw15 shared block 0x1c50");
	static_assert(offsetof(DwSharedMem, ExceptionAddress) == 0xc, "ExceptionAddress +0xc");
	static_assert(offsetof(DwSharedMem, EventDone) == 0x14, "EventDone +0x14");
	static_assert(offsetof(DwSharedMem, EventAlive) == 0x1c, "EventAlive +0x1c");
	static_assert(offsetof(DwSharedMem, Mutex) == 0x20, "Mutex +0x20");
	static_assert(offsetof(DwSharedMem, Process) == 0x24, "Process +0x24");
	static_assert(offsetof(DwSharedMem, BehaviorFlags) == 0x28, "BehaviorFlags +0x28");
	static_assert(offsetof(DwSharedMem, Result) == 0x2c, "Result +0x2c");
	static_assert(offsetof(DwSharedMem, OfferFlags) == 0x34, "OfferFlags +0x34");
	static_assert(offsetof(DwSharedMem, LetRunFlags) == 0x3c, "LetRunFlags +0x3c");
	static_assert(offsetof(DwSharedMem, FormalAppName) == 0x48, "FormalAppName +0x48");
	static_assert(offsetof(DwSharedMem, ModuleFileName) == 0xb8, "ModuleFileName +0xb8");
	static_assert(offsetof(DwSharedMem, PidRegKey) == 0x1040, "PidRegKey +0x1040");
	static_assert(offsetof(DwSharedMem, LcidUI) == 0x1144, "LcidUI +0x1144");
	static_assert(offsetof(DwSharedMem, RegSubPath) == 0x1148, "RegSubPath +0x1148");
	static_assert(offsetof(DwSharedMem, DotDataDlls) == 0x1210, "DotDataDlls +0x1210");
	static_assert(offsetof(DwSharedMem, AdditionalFiles) == 0x1418, "AdditionalFiles +0x1418");

	// Run "dxdiag.exe <temp>\dxdiag.txt", wait up to 60 s and, unless
	// it timed out, append the report path to g_CrashReportFiles.
	// Retail: 0x00408b70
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
			// As in the original, the terminator lands 0x104 wchar past the old end, not after
			// the appended text.
			g_CrashReportFiles[length + 0x104] = L'\0';
		}
		CloseHandle(processInfo.hProcess);
		CloseHandle(processInfo.hThread);
	}

	// The unhandled-exception filter. Breakpoint (0x80000003) and
	// single-step (0x80000004) go to the next handler. Everything else: close a hosted
	// DirectPlay session, then hand the crash to Dr. Watson (dw15.exe) through a 0x1c50-byte
	// shared block and wait for it. Returns EXCEPTION_EXECUTE_HANDLER unless dw15 says the
	// process may continue.
	// Retail: 0x00408cc0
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

		DwSharedMem* block = static_cast<DwSharedMem*>(MapViewOfFile(mapping,
			FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, 0));
		if (block != NULL)
		{
			memset(block, 0, sizeof(*block));
			HANDLE eventAlive = CreateEventA(&security, FALSE, FALSE, NULL);
			if (eventAlive != NULL)
			{
				HANDLE eventDone = CreateEventA(&security, FALSE, FALSE, NULL);
				if (eventDone != NULL)
				{
					HANDLE mutex = CreateMutexA(&security, FALSE, NULL);
					if (mutex != NULL)
					{
						if (DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(),
							GetCurrentProcess(), &block->Process, 0x1f0fff, TRUE, 0) != 0)
						{
							block->ProcessID = GetCurrentProcessId();
							block->ThreadID = GetCurrentThreadId();
							block->EventAlive = eventAlive;
							block->EventDone = eventDone;
							block->Mutex = mutex;
							block->Size = CRASH_BLOCK_BYTES;
							block->ExceptionPointers = info;
							block->ExceptionAddress = info->ExceptionRecord->ExceptionAddress;
							block->OfferFlags = 1;
							block->LetRunFlags = 0x10;
							wcscpy(block->FormalAppName, g_CrashAppName);
							strcpy(block->RegSubPath, "Microsoft\\PCHealth\\ErrorReporting\\DW");
							strcpy(block->PidRegKey,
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
									block->LcidUI = langID + 0x400;
								}
								RegCloseKey(key);
							}

							block->BehaviorFlags = 0x100;
							memcpy(block->DotDataDlls, L"common.dll", sizeof(L"common.dll"));

							char modulePath[0x104];
							GetModuleFileNameA(NULL, modulePath, 0x104);
							MultiByteToWideChar(CP_UTF8, 0, modulePath, -1,
								block->ModuleFileName, 0x104);

							AppendDxDiagReport();
							memcpy(block->AdditionalFiles, g_CrashReportFiles,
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
									if (WaitForSingleObject(eventAlive, 20000) == WAIT_OBJECT_0)
									{
										if (WaitForSingleObject(eventDone, 1) == WAIT_OBJECT_0)
										{
											waiting = false;
											if (block->Result == 0x10)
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
											if (WaitForSingleObject(eventAlive, 1) != WAIT_OBJECT_0)
											{
												SetEvent(eventDone);
												waiting = false;
											}
											else if (WaitForSingleObject(eventDone, 1) == WAIT_OBJECT_0)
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
					CloseHandle(eventDone);
				}
				CloseHandle(eventAlive);
			}
			UnmapViewOfFile(block);
		}
		CloseHandle(mapping);
		return result;
	}
} // namespace

// Retail: 0x004090f0
void InstallCrashHandler(const wchar_t* appName)
{
	wcsncpy(g_CrashAppName, appName, 0x80);
	g_CrashAppName[0x7f] = L'\0';
	SetUnhandledExceptionFilter(CrashFilter);
}
