// The client entry point: WinMain, with the command-line split, the spew log, the developer
// FPU-exception trap, and the main loop that pumps messages and ticks the frame until quit.
//
// The engine start-up is InitializeEngine (Core/EngineInit.cpp); the frame is
// TickClientFrame (FrameTick.cpp).
//
// Retail: freelancer.exe, Client\main.cpp.

#include "Common/CliArch.h"     // FlushMaterialCache (FUN_0041b150)
#include "Port/MsvcrtCompat.h" // MsvcrtAtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates
#include "FrameTick.h"
#include "Interface/ClientIMEFocus.h" // ReleaseClientIMEFocus (FUN_005641d0)
#include "ClientState.h"
#include "Interface/Pages/MenuNavState.h"  // GetIntroFocusState (FUN_00575430)
#include "DeveloperSwitches.h" // LoadDeveloperSwitches (port-only)
#include "Network/IntroConnect.h"

#include "Common/INIReader.h"
#include "Common/FLIDMaker.h"
#include "Common/Reputation.h"
#include "Common/Async.h"        // Async::Shutdown
#include "Common/DataConfig.h"   // DataConfig::shutdown
#include "Common/ErrorHandler.h" // ErrorHandler::activate / deactivate / new_log
#include "Common/CmnMisc.h"         // GetUserLocalDataPath
#include "GameFlow/CharacterInfoDB.h"   // CharacterInfoDB::Shutdown (FUN_00435500)
#include "NeuroNet/Chat/ChatInit.h"        // ChatShutdown (FUN_00469b30)
#include "Space/Objects/Debris.h"    // ShutdownDebrisArchDB (FUN_00530fa0)
#include "Network/ConnectFlow.h"
#include "Space/Effects/EffectBase.h"      // EffectSystemShutdown (FUN_004f7140)
#include "Common/Graphics/VisEffectArch.h"  // EffectArchShutdown (FUN_0040ef30)
#include "Common/Fonts/FontImp.h"         // FontShutdown (FUN_004174a0)
#include "GameFlow/GF.h"
#include "Globals.h"
#include "RenderMgr.h"
#include "FrameTimer.h"
#include "Common/Graphics/GraphLibrary.h"
#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "DALib/Net.h"
#include "Common/Fonts/IDsStrings.h"
#include "Interface/LoadingScreen.h"   // CLoadingScreen::Shutdown (FUN_005791c0)
#include "Interface/KeyMap.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Interface/UISounds.h"
#include "Network/LoginMgr.h"
#include "Interface/MissionBriefing.h"  // GetMissionBriefingState (FUN_0043d560)
#include "NeuroNet/Dialogs/NNError.h"
#include "NeuroNet/NNModal.h"         // NNSystemShutdown (FUN_0045a140)
#include "Interface/Controls/ButtonMontage.h"  // ClearButtonMontage (FUN_00559d20)
#include "Interface/Controls/NNRolloverControl.h"      // NNRolloverDestroyGlobal (FUN_004b6580)
#include "Interface/Controls/NNToolTipControl.h"       // GetNNToolTipSingleton (DAT_0067244c)
#include "Space/SpaceApp.h"      // GetSpaceState (FUN_0054bd30)
#include "Interface/Win3D.h"
#include "Network/ServerConnect.h"
#include "Common/Graphics/ShapeDB.h"   // ClearEffectShapesFiles (FUN_004f73b0)
#include "Interface/UIPage/UIScroll.h"
#include "Common/Audio/Voice.h"
#include "Resources/StringIDs.h"

#include <ctype.h>
#include <float.h>
#include <io.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>

// DAT_0067ecc0 -- "+G"/"-G" (FUN_005b2cb0); read by CLoginMgr::Login (FUN_005aa510), hence
// outside the anonymous namespace (declared in LoginMgr.h).
bool g_CommandLineG = false;

// Types and helpers local to this file.
namespace
{
    // DAT_0067e670 -- the application name FUN_005a5910 hands Dr. Watson (0x80 wchar, the last
    // one forced to zero at DAT_0067e76e).
    wchar_t g_CrashAppName[0x80];

    // DAT_0067de50 -- the '|'-separated list of files Dr. Watson attaches: FUN_005b2800 puts the
    // spew log path here, FUN_005a5390 appends the dxdiag report. 0x410 wchar, ending right
    // where g_CrashAppName begins in retail's .data.
    wchar_t g_CrashReportFiles[0x410];

    // The 0x1c50-byte block FUN_005a54e0 maps for Dr. Watson (dw15.exe, handed over as
    // "-x -s <mapping>"): the dw15 SDK's shared-memory block. Member names follow that SDK's
    // where the use agrees (the wait loop is its sample loop: wait on EventAlive, then poll
    // EventDone; signal EventDone under the mutex when dw15 stops pinging). The string sizes
    // are the gaps between the members written; the members never written are Field<offset>.
    struct DwSharedMem
    {
        DWORD size;                           // +0x00 0x1c50
        DWORD processID;                      // +0x04
        DWORD threadID;                       // +0x08
        void* exceptionAddress;               // +0x0c
        EXCEPTION_POINTERS* exceptionPointers; // +0x10
        HANDLE eventDone;                     // +0x14 polled after EventAlive; set when giving up
        DWORD field18;                        // +0x18
        HANDLE eventAlive;                    // +0x1c dw15's ping, waited on for 20 s
        HANDLE mutex;                         // +0x20
        HANDLE process;                       // +0x24 DuplicateHandle of this process, inheritable
        DWORD behaviorFlags;                  // +0x28 0x100
        DWORD result;                         // +0x2c read back: 0x10 = continue the search
        DWORD field30;                        // +0x30
        DWORD offerFlags;                     // +0x34 1
        DWORD field38;                        // +0x38
        DWORD letRunFlags;                    // +0x3c 0x10
        DWORD field40;                        // +0x40
        DWORD field44;                        // +0x44
        wchar_t formalAppName[0x38];          // +0x48 g_CrashAppName
        wchar_t moduleFileName[0x104];        // +0xb8 GetModuleFileNameA, widened
        unsigned char field2C0[0x1040 - 0x2c0]; // +0x2c0..+0x103f never written (zero-filled mapping): the SDK's
                                                // message / server / LCID-key strings
        char pidRegKey[0x104];                // +0x1040 the DigitalProductID value's path
        DWORD lcidUI;                         // +0x1144 LangID + 0x400
        char regSubPath[0xc8];                // +0x1148 "Microsoft\PCHealth\ErrorReporting\DW"
        wchar_t dotDataDlls[0x104];           // +0x1210 L"common.dll"
        wchar_t additionalFiles[(0x1c50 - 0x1418) / 2]; // +0x1418 g_CrashReportFiles
    };

    static_assert(sizeof(DwSharedMem) == 0x1c50, "dw15 shared block 0x1c50");
    static_assert(offsetof(DwSharedMem, eventDone) == 0x14, "EventDone +0x14");
    static_assert(offsetof(DwSharedMem, eventAlive) == 0x1c, "EventAlive +0x1c");
    static_assert(offsetof(DwSharedMem, mutex) == 0x20, "Mutex +0x20");
    static_assert(offsetof(DwSharedMem, process) == 0x24, "Process +0x24");
    static_assert(offsetof(DwSharedMem, behaviorFlags) == 0x28, "BehaviorFlags +0x28");
    static_assert(offsetof(DwSharedMem, result) == 0x2c, "Result +0x2c");
    static_assert(offsetof(DwSharedMem, offerFlags) == 0x34, "OfferFlags +0x34");
    static_assert(offsetof(DwSharedMem, letRunFlags) == 0x3c, "LetRunFlags +0x3c");
    static_assert(offsetof(DwSharedMem, formalAppName) == 0x48, "FormalAppName +0x48");
    static_assert(offsetof(DwSharedMem, moduleFileName) == 0xb8, "ModuleFileName +0xb8");
    static_assert(offsetof(DwSharedMem, pidRegKey) == 0x1040, "PidRegKey +0x1040");
    static_assert(offsetof(DwSharedMem, lcidUI) == 0x1144, "LcidUI +0x1144");
    static_assert(offsetof(DwSharedMem, regSubPath) == 0x1148, "RegSubPath +0x1148");
    static_assert(offsetof(DwSharedMem, dotDataDlls) == 0x1210, "DotDataDlls +0x1210");
    static_assert(offsetof(DwSharedMem, additionalFiles) == 0x1418, "AdditionalFiles +0x1418");

    // FUN_005a5390: run "dxdiag.exe <temp>\dxdiag.txt", wait up to 60 s
    // and, unless it timed out, append the report path to g_CrashReportFiles.
    void AppendDxDiagReport()
    {
        STARTUPINFOA startupInfo;
        memset(&startupInfo, 0, sizeof(startupInfo));
        PROCESS_INFORMATION processInfo;
        processInfo.hProcess = nullptr;
        processInfo.hThread = nullptr;
        processInfo.dwProcessId = 0;
        startupInfo.cb = 0x44;
        processInfo.dwThreadId = 0;

        char reportPath[0x104];
        GetTempPathA(0x104, reportPath);
        strcat(reportPath, "dxdiag.txt");

        char commandLine[0x104];
        wsprintfA(commandLine, "dxdiag.exe %s", reportPath);
        if (CreateProcessA(nullptr, commandLine, nullptr, nullptr, FALSE, 0x4000020, nullptr,
                           nullptr, &startupInfo, &processInfo) == 0)
            return;

        if (WaitForSingleObject(processInfo.hProcess, 60000) != WAIT_TIMEOUT)
        {
            if (wcslen(g_CrashReportFiles) != 0)
                wcscat(g_CrashReportFiles, L"|");
            const size_t length = wcslen(g_CrashReportFiles);
            MultiByteToWideChar(CP_UTF8, 0, reportPath, -1, g_CrashReportFiles + length,
                                (int)(0x410 - length));
            // Retail's terminator lands 0x104 wchar past the old end, not after the
            // appended text.
            g_CrashReportFiles[length + 0x104] = L'\0';
        }
        CloseHandle(processInfo.hProcess);
        CloseHandle(processInfo.hThread);
    }

    // FUN_005a54e0, the unhandled-exception filter FUN_005a5910
    // installs. Breakpoint (0x80000003) and single-step (0x80000004) are left to the next handler.
    // Everything else: close a hosted DirectPlay session, then hand the crash to Dr. Watson
    // (dw15.exe, shipped next to freelancer.exe) through a 0x1c50-byte shared block and wait for
    // it. Returns EXCEPTION_EXECUTE_HANDLER unless dw15 says the process may continue.
    LONG WINAPI ClientCrashFilter(EXCEPTION_POINTERS* info)
    {
        LONG result = EXCEPTION_EXECUTE_HANDLER;
        const DWORD code = info->ExceptionRecord->ExceptionCode;
        if (code == EXCEPTION_BREAKPOINT || code == EXCEPTION_SINGLE_STEP)
            return EXCEPTION_CONTINUE_SEARCH;

        // Guarded by its own __try with a filter that returns 1.
        __try
        {
            CDPServer::CrashCleanup();
        }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
        }

        SECURITY_ATTRIBUTES security;
        security.lpSecurityDescriptor = nullptr;
        security.nLength = 0xc;
        security.bInheritHandle = TRUE;
        HANDLE mapping = CreateFileMappingA(INVALID_HANDLE_VALUE, &security, PAGE_READWRITE, 0,
                                            0x1c50, nullptr);
        if (mapping == nullptr)
            return result;

        DwSharedMem* const block =
            static_cast<DwSharedMem*>(MapViewOfFile(mapping, FILE_MAP_READ | FILE_MAP_WRITE, 0,
                                                     0, 0));
        if (block != nullptr)
        {
            memset(block, 0, sizeof(*block));
            HANDLE const eventAlive = CreateEventA(&security, FALSE, FALSE, nullptr);
            if (eventAlive != nullptr)
            {
                HANDLE const eventDone = CreateEventA(&security, FALSE, FALSE, nullptr);
                if (eventDone != nullptr)
                {
                    HANDLE const mutex = CreateMutexA(&security, FALSE, nullptr);
                    if (mutex != nullptr)
                    {
                        if (DuplicateHandle(GetCurrentProcess(), GetCurrentProcess(),
                                            GetCurrentProcess(),
                                            &block->process, 0x1f0fff,
                                            TRUE, 0) != 0)
                        {
                            block->processID = GetCurrentProcessId();
                            block->threadID = GetCurrentThreadId();
                            block->eventAlive = eventAlive;
                            block->eventDone = eventDone;
                            block->mutex = mutex;
                            block->size = 0x1c50;
                            block->exceptionPointers = info;
                            block->exceptionAddress =
                                info->ExceptionRecord->ExceptionAddress;
                            block->offerFlags = 1;
                            block->letRunFlags = 0x10;
                            wcscpy(block->formalAppName, g_CrashAppName);
                            strcpy(block->regSubPath,
                                   "Microsoft\\PCHealth\\ErrorReporting\\DW");
                            strcpy(block->pidRegKey,
                                   "HKLM\\Software\\Microsoft\\Microsoft Games\\Freelancer\\1.0\\"
                                   "DigitalProductID");

                            HKEY key;
                            if (RegOpenKeyExA(HKEY_LOCAL_MACHINE,
                                              "Software\\Microsoft\\Microsoft Games\\Freelancer\\1.0",
                                              0, KEY_QUERY_VALUE, &key) == ERROR_SUCCESS)
                            {
                                DWORD langID;
                                DWORD size = 4;
                                if (RegQueryValueExA(key, "LangID", nullptr, nullptr,
                                                     reinterpret_cast<BYTE*>(&langID),
                                                     &size) == ERROR_SUCCESS)
                                    block->lcidUI = langID + 0x400;
                                RegCloseKey(key);
                            }

                            block->behaviorFlags = 0x100;
                            memcpy(block->dotDataDlls, L"common.dll", sizeof(L"common.dll"));

                            char modulePath[0x104];
                            GetModuleFileNameA(nullptr, modulePath, 0x104);
                            MultiByteToWideChar(CP_UTF8, 0, modulePath, -1,
                                                block->moduleFileName, 0x104);

                            AppendDxDiagReport();
                            memcpy(block->additionalFiles, g_CrashReportFiles,
                                   wcslen(g_CrashReportFiles) * 2 + 2);

                            ErrorHandler::Deactivate();

                            STARTUPINFOA startupInfo;
                            memset(&startupInfo, 0, sizeof(startupInfo));
                            startupInfo.cb = 0x44;
                            PROCESS_INFORMATION processInfo;
                            processInfo.hProcess = nullptr;
                            processInfo.hThread = nullptr;
                            processInfo.dwProcessId = 0;
                            processInfo.dwThreadId = 0;

                            char arguments[0x104];
                            wsprintfA(arguments, " -x -s %u", reinterpret_cast<UINT_PTR>(mapping));
                            if (CreateProcessA("dw15.exe", arguments, nullptr, nullptr, TRUE,
                                               CREATE_DEFAULT_ERROR_MODE | NORMAL_PRIORITY_CLASS,
                                               nullptr, nullptr, &startupInfo,
                                               &processInfo) == 0)
                            {
                                result = EXCEPTION_CONTINUE_SEARCH;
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
                                            if (block->result == 0x10)
                                                result = EXCEPTION_CONTINUE_SEARCH;
                                        }
                                    }
                                    else
                                    {
                                        const DWORD mutexWait = WaitForSingleObject(mutex, 20000);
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
                                            else if (WaitForSingleObject(eventDone, 1) ==
                                                     WAIT_OBJECT_0)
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

    // FUN_005a5910.
    void InstallClientCrashFilter(const wchar_t* appName)
    {
        wcsncpy(g_CrashAppName, appName, 0x80);
        g_CrashAppName[0x7f] = L'\0';
        SetUnhandledExceptionFilter(ClientCrashFilter);
    }

    // DAT_005b08a0 (code, not data) -- installed into DALib::g_FatalErrorFn by WinMain.
    // Loads caption 0xd1 and the message Id from the resources, appends Text, drops the render
    // device (FUN_004247c0(1)), forces the cursor visible, shows the message box and exits.
    void __cdecl ClientFatalError(unsigned int id, const char* text)
    {
        wchar_t caption[0x100];
        if (GetIDsStringWWithRawFallback(IDS_FREELANCER_FATAL_ERROR, caption, 0x100) == 0)
            wcscpy(caption, L"Freelancer Fatal Error");

        wchar_t message[0x1000];
        if (GetIDsStringWWithRawFallback(id, message, 0x1000) == 0)
            wcscpy(message, L"Freelancer has encountered a fatal error and will now terminate.\n");

        if (text != nullptr)
        {
            wcscat(message, L"\n\n");
            const size_t length = wcslen(message);
            MultiByteToWideChar(CP_ACP, 0, text, -1, message + length,
                                (int)(0x1000 - length));
        }

        ShutdownRenderMgr(true);
        while (ShowCursor(TRUE) < 0)
        {
        }
        MessageBoxW(g_Client.window, message, caption, 0x10030);
        exit(1);
    }

    // LAB_005b09b0 -- installed into DALib::g_CriticalWarningFn. Same text assembly
    // with caption 0xd2; a Yes/No box. "No" drops the render device and exits; "Yes" puts the
    // cursor count back and returns true.
    bool __cdecl ClientCriticalWarning(unsigned int id, const char* text)
    {
        wchar_t caption[0x100];
        if (GetIDsStringWWithRawFallback(IDS_FREELANCER_CRITICAL_WARNING, caption, 0x100) == 0)
            wcscpy(caption, L"Freelancer Critical Warning");

        wchar_t message[0x1000];
        if (GetIDsStringWWithRawFallback(id, message, 0x1000) == 0)
            wcscpy(message, L"Freelancer has encountered an unknown issue.\n");

        if (text != nullptr)
        {
            wcscat(message, L"\n\n");
            const size_t length = wcslen(message);
            MultiByteToWideChar(CP_ACP, 0, text, -1, message + length,
                                (int)(0x1000 - length));
        }

        int extraShows = 0;
        if (ShowCursor(TRUE) < 0)
        {
            do
            {
                ++extraShows;
            } while (ShowCursor(TRUE) < 0);
        }

        const bool continueFlag = MessageBoxW(g_Client.window, message, caption, 0x10024) == IDYES;
        if (!continueFlag)
        {
            ShutdownRenderMgr(true);
            exit(1);
        }

        if (extraShows >= 0)
        {
            for (int count = extraShows + 1; count != 0; --count)
                ShowCursor(FALSE);
        }
        return continueFlag;
    }

    // .data:00615bb0 / .data:00615bbc -- writable char arrays in retail (only FUN_005b2d60
    // reads them), handed to EBUEula as-is.
    char g_EulaFile[] = "..\\EULA.rtf";
    char g_WarrantyFile[] = "..\\Warranty.rtf";

    // EBUEula.dll's "EBUEula" export as FUN_005b2d60 calls it: cdecl, four arguments, an int
    // result tested for non-zero. EBUEula.dll is the retail third-party binary shipped in bin\
    // (not Digital Anvil code, not ported).
    typedef int(__cdecl* FEBUEulaFn)(const char* regKey, char* eulaFile, char* warrantyFile,
                                     int arg4);

    // The failure tail FUN_005b2d60 carries twice (after both LoadLibraryA calls fail, and after
    // GetProcAddress fails): caption ids 0xd1 and message ids 0xd9 with the built-in fallbacks,
    // the render device dropped, the cursor forced visible, the message box, exit(1). No text is
    // appended. Retail reaches GetProcAddress / MessageBoxW through lazy import thunks
    // FUN_005b74fe / FUN_005b75b7 -- the same APIs.
    __declspec(noreturn) void EulaLoadFailureExit()
    {
        wchar_t caption[0x100];
        if (GetIDsStringWWithRawFallback(IDS_FREELANCER_FATAL_ERROR, caption, 0x100) == 0)
            wcscpy(caption, L"Freelancer Fatal Error");

        wchar_t message[0x1000];
        if (GetIDsStringWWithRawFallback(IDS_ERR_EULA_MISSING, message, 0x1000) == 0)
            wcscpy(message, L"Freelancer has encountered a fatal error and will now terminate.\n");

        ShutdownRenderMgr(true);
        while (ShowCursor(TRUE) < 0)
        {
        }
        MessageBoxW(g_Client.window, message, caption, 0x10030);
        exit(1);
    }

    // FUN_005b2d60: the EULA gate WinMain runs after the ..\DATA probe. False (EBUEula returned
    // 0) makes WinMain return 1.
    bool RunEulaGate()
    {
        HMODULE eula = LoadLibraryA("..\\EBUEula.dll");
        if (eula == nullptr)
        {
            eula = LoadLibraryA("EBUEula.dll");
            if (eula == nullptr)
                EulaLoadFailureExit();
        }

        FEBUEulaFn const eulaFn = reinterpret_cast<FEBUEulaFn>(GetProcAddress(eula, "EBUEula"));
        if (eulaFn == nullptr)
        {
            FreeLibrary(eula);
            EulaLoadFailureExit();
        }

        char* const warranty =
            (GetFileAttributesA(g_WarrantyFile) != INVALID_FILE_ATTRIBUTES) ? g_WarrantyFile : nullptr;

        // The registry key is .rdata:005e1f64.
        int const result =
            eulaFn("Software\\Microsoft\\Microsoft Games\\Freelancer\\1.0", g_EulaFile, warranty, 1);

        FreeLibrary(eula);
        return result != 0;
    }

    // FUN_005b0b00 -- the assert callback WinMain hands ErrorHandler::activate. In a fullscreen
    // session (DAT_00679be5) with a registered Win3D (FUN_0059da50) the message goes to the
    // NN_Error modal FUN_00473e00 and the result is 4 + (its bool); otherwise MessageBoxA.
    int __cdecl ClientAssertHandler(const char* message, const char* caption, bool okCancel)
    {
        if (g_Display.m_Fullscreen != 0 && Win3DGetFirstRegistered() != nullptr)
            return NNErrorRunModalMessage(message) ? 5 : 4;
        const UINT flags = (okCancel ? 2u : 0x12u) | 2u;
        return MessageBoxA(nullptr, message, caption, flags);
    }

    // FUN_005b2cb0, cdecl(ClientCommandLine*): "+G"/"-G", "+P<port>"
    // and "+S<host:port>" in either case, the sign ignored. A token without a sign matches
    // nothing.
    void ApplyClientCommandLineFlags(const ClientCommandLine* commandLine)
    {
        for (unsigned index = 0; index < commandLine->m_Count; ++index)
        {
            const char* token = commandLine->m_Argv[index];
            char letter = 0;
            if (token[0] == '+' || token[0] == '-')
            {
                letter = (char)toupper(token[1]);
                token += 2;
            }

            if (letter == 'G' || letter == 'g')
            {
                g_CommandLineG = true;
            }
            else if (letter == 'P' || letter == 'p')
            {
                const int port = MsvcrtAtoi(token);
                if (port != 0)
                    CDPClient::SetSourcePort((unsigned long)port);
            }
            else if (letter == 'S' || letter == 's')
            {
                // FUN_005ac710 on the connect context DAT_0067e7b8; its answer is not read.
                g_LoginMgr.AddDirectServer(token);
            }
        }
    }

    // WinMain's exception filter: FUN_004247c0(1), ShowCursor(TRUE), EXCEPTION_CONTINUE_SEARCH.
    int ClientWinMainFilter()
    {
        ShutdownRenderMgr(true);
        ShowCursor(TRUE);
        return EXCEPTION_CONTINUE_SEARCH;
    }

    // LAB_005b2190 -- registered with atexit right after CoInitialize, so it runs after WinMain
    // has returned. Calls are in retail's order.
    void __cdecl ClientAtExitTeardown()
    {
        CGunWrapper::Shutdown();
        // FUN_005791c0 -- delete the loading screen's Image (DAT_0067c3bc) and its progress bar
        // tree (DAT_0067c3c0), set DAT_0067c3db.
        CLoadingScreen::Shutdown();
        Async::Shutdown();
        if (g_Client.currentState != nullptr)
        {
            g_Client.currentState->Destroy();
            g_Client.currentState = nullptr;
        }
        ShutdownServerConnection(); // FUN_005a8260
        g_LoginMgr.Reset();         // FUN_005a9300 on DAT_0067e7b8
        g_LoginMgr.DestroyGun();    // FUN_005abc60 on DAT_0067e7b8
        // Slot 9 of each singleton: IntroFocus's is 0x00401e90 (empty); GF's LAB_00437290 ->
        // FUN_00558870, the space state's FUN_0054ab20, MissionBriefing's LAB_0043d260.
        GetIntroFocusState()->Shutdown();
        GetGameflowState()->Shutdown();
        GetSpaceState()->Shutdown();
        GetMissionBriefingState()->Shutdown();
        CharacterInfoDB::Shutdown(); // FUN_00435500
        // The ToolTip singleton DAT_0067244c -- slot 10 (Destroy), then, re-read and still set,
        // the scalar deleting dtor (FUN_004bd690 clears DAT_0067244c when it is this tooltip).
        if (GetNNToolTipSingleton() != nullptr)
        {
            GetNNToolTipSingleton()->Destroy();
            CNNToolTipControl* const tip = GetNNToolTipSingleton();
            if (tip != nullptr)
                delete tip;
        }
        NNRolloverDestroyGlobal();  // FUN_004b6580
        ChatShutdown();            // FUN_00469b30
        NNSystemShutdown();         // FUN_0045a140
        ClearButtonMontage();       // FUN_00559d20
        // The DAT_0067ecb4 tree (FUN_0043d2a0 inlined). The root is always null in retail
        // (Globals.h).
        CWin3D::DeleteTree(g_WinDebugRoot);
        CWin3D::ShutdownManager(); // FUN_0059d6d0
        ShutdownUISoundTable(); // FUN_00564540
        StopAllClientSounds();  // FUN_004284f0
        DataConfig::Shutdown();
        GraphLibraryShutdown(); // FUN_00419e50
        EffectSystemShutdown();   // FUN_004f7140
        ClearEffectShapesFiles(); // FUN_004f73b0
        UIScrollClearShapes(); // FUN_00595400
        FontShutdown(); // FUN_004174a0
        ShutdownRichText();
        ShutdownDebrisArchDB(); // FUN_00530fa0
        EffectArchShutdown();      // FUN_0040ef30
        ClearClientVoices();       // FUN_00431850
        ShutdownClientSoundArch(); // FUN_0042b4d0
        ShutdownRenderMgr(false);  // FUN_004247c0(0)
        // Retail FUN_005b4050 frees the PerfOptions std::list (DAT_0067ed04) here. The port's
        // registry is the static g_Options table (PerfOptions.cpp), so there is nothing to free.
        if (Reputation::Vibe::Count() != 0)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %d REP_INSTANCE(s) orphaned\n",
                  "E:\\FL\\Scratch\\Source\\Client\\main.cpp", 0x4be, Reputation::Vibe::Count());
        }
        Archetype::FlushMaterialCache(); // FUN_0041b150, result discarded
        ALELibShutdown();                // FUN_00401380 (ALELib::Shutdown)
        DALib::CloseData();
        DALib::Shutdown(g_Client.window);
        g_LoginMgr.Cleanup(); // CDPClient::Cleanup on DAT_0067e7bc
        FreeLibrary(g_Client.resources);
        g_Client.resources = nullptr;
        ErrorHandler::Deactivate();
        FLIDMaker::Shutdown();
        StringShutdown();
        ReleaseClientIMEFocus(); // FUN_005641d0: delete DAT_0067a4a4
        CoUninitialize();
    }
} // namespace

// FUN_005b33f0.
ClientCommandLine::ClientCommandLine()
{
    m_Count = 0;
}

// FUN_005b3400.
void ClientCommandLine::Parse(const char* commandLine)
{
    static const char DELIMITERS[] = " \t"; // .rdata:005e6dec

    m_Count = 0;
    strcpy(m_Buffer, commandLine);

    char* cursor = m_Buffer;
    for (;;)
    {
        cursor += strspn(cursor, DELIMITERS);
        char* const token = cursor;
        unsigned length = 0;
        char ch = *cursor;
        while (ch != '\0')
        {
            ++cursor;
            if (strchr(DELIMITERS, ch) != nullptr)
                break;
            if (ch == '"')
            {
                // Copy up to the closing quote; a missing one ends the token (and the scan).
                char inner = *cursor;
                if (inner == '\0')
                    break;
                bool closed = false;
                do
                {
                    ++cursor;
                    if (inner == '"')
                    {
                        closed = true;
                        break;
                    }
                    token[length] = inner;
                    ++length;
                    inner = *cursor;
                } while (inner != '\0');
                if (!closed)
                    break;
            }
            else
            {
                token[length] = ch;
                ++length;
            }
            ch = *cursor;
        }

        token[length] = '\0';
        if (token[0] == '\0')
            return;
        m_Argv[m_Count] = token;
        ++m_Count;
    }
}

// FUN_005b27c0. Enabling unmasks FP exceptions (crash on NaN/overflow/etc.).
void SetFpuExceptionTrap(bool enable)
{
    if (enable)
    {
        _clearfp();
        const unsigned int prev = _controlfp(0, 0);
        _control87(prev & ~(unsigned)(_EM_INVALID | _EM_ZERODIVIDE | _EM_OVERFLOW), _MCW_EM);
    }
    else
    {
        _control87(0x9001f, _MCW_EM);
    }
}

// Helpers local to this file.
namespace
{
    // Port-only: [Developer] allow_multiple_instances of freelancer.ini, false when the file, the
    // section or the key is absent. Retail has no such key: it tests its single-instance mutex at
    // the very start of WinMain; the port tests right after WinMain's change of directory.
    // The other [Developer] keys of the client are read by LoadDeveloperSwitches.
    bool ClientAllowsMultipleInstances(const char* iniPath)
    {
        bool allowed = false;
        INIReader reader;
        if (!reader.Open(iniPath, false))
            return false;
        if (!reader.ReadHeader())
            return false;
        do
        {
            if (reader.IsHeader("Developer"))
            {
                while (reader.ReadValue())
                {
                    if (reader.IsValue("allow_multiple_instances"))
                        allowed = reader.GetValueBool(0);
                }
            }
        } while (reader.ReadHeader());
        return allowed;
    }
} // namespace

// FUN_005b2800.
void OpenSpewLog()
{
    char path[0x104];
    if (!GetUserLocalDataPath(path))
        return;
    strcat(path, "\\FLSpew.txt");
    if (ErrorHandler::NewLog(path, -1, 7, false, false) != nullptr)
        MultiByteToWideChar(CP_UTF8, 0, path, -1, g_CrashReportFiles, 0x104);
}

// FUN_005b2f50 -- Client/main.cpp WinMain.
int WINAPI WinMain(HINSTANCE instance, HINSTANCE /*prev*/, LPSTR cmd, int /*show*/)
{
    int exitCode = 1;

    // The whole body runs under a frame handler whose filter drops the render device and shows
    // the cursor, then lets the exception go on.
    __try
    {
        // The retail single-instance guard (.text:005b2f87..005b2fac): the mutex is created
        // here, as in retail. Retail leaves WinMain with 1 at once when it already exists
        // (0x005b3385); the port only notes it and decides after the change of directory below,
        // where freelancer.ini can be read (ClientAllowsMultipleInstances, deviations.md
        // "Client: single-instance guard can be switched off in freelancer.ini").
        HANDLE mutex = CreateMutexA(nullptr, FALSE, "FreelancerClient");
        const bool otherClient = mutex == nullptr || GetLastError() == ERROR_ALREADY_EXISTS;

        char modulePath[MAX_PATH];
        GetModuleFileNameA(nullptr, modulePath, MAX_PATH);
        char drive[_MAX_DRIVE];
        char dir[_MAX_DIR];
        _splitpath(modulePath, drive, dir, nullptr, nullptr);
        char folder[MAX_PATH];
        _makepath(folder, drive, dir, nullptr, nullptr);
        SetCurrentDirectoryA(folder);

        // Port-only: the guard's verdict. "Freelancer.ini" in the exe folder is the file
        // LoadStartupConfig names below (m_INIPath, 0x005621a0); nothing in between can change
        // it. Between the mutex and this point retail only builds the folder path and changes
        // the directory, so a refused second client does nothing else, as in retail.
        if (otherClient && !ClientAllowsMultipleInstances("Freelancer.ini"))
        {
            if (mutex != nullptr)
                CloseHandle(mutex);
            return 1;
        }

        // Retail probes ..\DATA after the chdir above (DebugASan runs from binasan\, a sibling of bin\).
        if (_access("..\\DATA\\CHARACTERS\\ANIMATIONS\\FACIALMALE.ANM", 0) != 0)
        {
            STARTUPINFOA startupInfo;
            memset(&startupInfo, 0, sizeof(startupInfo));
            startupInfo.cb = 0x44;
            PROCESS_INFORMATION processInfo;
            memset(&processInfo, 0, sizeof(processInfo));
            if (CreateProcessA("FLServer.exe", nullptr, nullptr, nullptr, FALSE, 0x20, nullptr,
                               nullptr, &startupInfo, &processInfo))
            {
                CloseHandle(processInfo.hProcess);
                CloseHandle(processInfo.hThread);
            }
            return 1;
        }

        if (!RunEulaGate())
            return 1;

        // Global DALib data exports ?g_FatalErrorFn@@3P6AXIPBD@ZA / ?g_CriticalWarningFn@@3P6A_NIPBD@ZA
        // (not in namespace DALib).
        g_FatalErrorFn = ClientFatalError;
        g_CriticalWarningFn = ClientCriticalWarning;
        CoInitialize(nullptr);
        atexit(ClientAtExitTeardown);
        g_Client.instance = instance;
        g_Client.resources = LoadLibraryA("resources.dll");
        RegisterIDsResourceModule(g_Client.resources); // FUN_0057d800

        unsigned int major;
        unsigned int minor;
        unsigned int build;
        if (DACOM_GetDllVersion(modulePath, &major, &minor, &build) == 0)
        {
            InstallClientCrashFilter(L"Freelancer");
        }
        else
        {
            major = 1;
            minor = 0;
            build = 0xb;
        }
        g_Client.packedVersion = (((minor & 0xFF) | (major << 8)) << 16) | (build & 0xFFFF); // FUN_005b34b0

        ClientCommandLine commandLine;
        commandLine.Parse(cmd);
        ApplyClientCommandLineFlags(&commandLine);
        g_Display.LoadStartupConfig(&commandLine);
        ErrorHandler::Activate(g_Display.m_INIPath.CStr(), ClientAssertHandler);
        OpenSpewLog();
        // Port-only: freelancer.ini [Developer] (DeveloperSwitches.h). After the option scatter
        // of LoadStartupConfig and with the spew log open; before the first option reader and
        // before the window (its WM_ACTIVATEAPP reads m_PresentWhenInactive).
        LoadDeveloperSwitches(g_Display.m_INIPath.CStr());
        // FUN_005a82d0(&CommandLine, ini path): [Freelancer] local_server / AppGUID, [ListServer]
        // hostname / port and [Login] name / pwd / char into the connect context. The command
        // line argument is not read.
        g_LoginMgr.LoadConfig(g_Display.m_INIPath.CStr());
        if (g_FpExceptionTrap)
            SetFpuExceptionTrap(true);

        WNDCLASSA windowClass;
        char className[] = "Freelancer";
        windowClass.style = CS_DBLCLKS;
        windowClass.lpfnWndProc = ClientWndProc;
        windowClass.cbClsExtra = 0;
        windowClass.cbWndExtra = 0;
        windowClass.hInstance = instance;
        windowClass.hIcon = LoadIconA(instance, MAKEINTRESOURCEA(0x67));
        windowClass.hCursor = LoadCursorA(nullptr, IDC_ARROW);
        windowClass.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        windowClass.lpszMenuName = nullptr;
        windowClass.lpszClassName = className;
        RegisterClassA(&windowClass);

        g_Client.window = CreateGameWindow(className, &g_Display, "Freelancer");
        ShowCursor(FALSE);

        if (InitializeEngine(&commandLine))
        {
            ClientNoteEngineReady(); // DAT_0067ecc8 = 1; FUN_00471f30(0) if a close came early

            // FUN_005b2a30(FUN_005b20a0(), nullptr).
            g_Client.currentState = EnterClientState(ComputeInitialEnvironment(), nullptr);

            RegisterAcceleratorGroup("IDR_ALWAYS_PRESENT"); // FUN_00577490

            for (;;)
            {
                UpdateClientTiming();                              // FUN_005b2360
                const double deltaSeconds = GetClientFrameTimeCapped(); // FUN_0042d680
                if (!PumpMessages(&exitCode))                      // FUN_005b0b60
                    break;
                if (ClientPresentAllowed())                        // DAT_00615ba8
                    TickClientFrame(deltaSeconds);                 // FUN_005b2890
            }
        }
    }
    __except (ClientWinMainFilter())
    {
        // Unreachable: the filter never accepts.
    }

    // Retail WinMain returns straight away; the mutex is left to process exit and the teardown
    // runs from atexit (ClientAtExitTeardown).
    return exitCode;
}
