// The client entry point: WinMain, with the command-line split, the spew log, the developer
// FPU-exception trap, and the main loop that pumps messages and ticks the frame until quit.
//
// The engine start-up is InitializeEngine (Core/EngineInit.cpp); the frame is
// TickClientFrame (FrameTick.cpp).
//
// Retail: freelancer.exe, Client\main.cpp.

#include "Common/CliArch.h"
#include "Port/MsvcrtCompat.h" // MsvcrtAtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates
#include "FrameTick.h"
#include "Interface/ClientIMEFocus.h"
#include "ClientState.h"
#include "Interface/Pages/MenuNavState.h"
#include "DeveloperSwitches.h"
#include "Network/IntroConnect.h"

#include "Common/INIReader.h"
#include "Common/FLIDMaker.h"
#include "Common/Reputation.h"
#include "Common/Async.h"
#include "Common/DataConfig.h"
#include "Common/ErrorHandler.h"
#include "Common/CmnMisc.h"
#include "GameFlow/CharacterInfoDB.h"
#include "NeuroNet/Chat/ChatInit.h"
#include "Space/Objects/Debris.h"
#include "Network/ConnectFlow.h"
#include "Space/Effects/EffectBase.h"
#include "Common/Graphics/VisEffectArch.h"
#include "Common/Fonts/FontImp.h"
#include "GameFlow/GF.h"
#include "Globals.h"
#include "RenderMgr.h"
#include "FrameTimer.h"
#include "Common/Graphics/GraphLibrary.h"
#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "DALib/Net.h"
#include "Common/Fonts/IDsStrings.h"
#include "Interface/LoadingScreen.h"
#include "Interface/KeyMap.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Interface/UISounds.h"
#include "Network/LoginMgr.h"
#include "Interface/MissionBriefing.h"
#include "NeuroNet/Dialogs/NNError.h"
#include "NeuroNet/NNModal.h"
#include "Interface/Controls/ButtonMontage.h"
#include "Interface/Controls/NNRolloverControl.h"
#include "Interface/Controls/NNToolTipControl.h"
#include "Space/SpaceApp.h"
#include "Interface/Win3D.h"
#include "Network/ServerConnect.h"
#include "Common/Graphics/ShapeDB.h"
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

// "+G"/"-G" (ApplyClientCommandLineFlags); read by CLoginMgr::Login, hence outside the
// anonymous namespace (declared in LoginMgr.h).
bool g_CommandLineG = false;

// Types and helpers local to this file.
namespace
{
    // The application name InstallClientCrashFilter hands Dr. Watson (0x80 wchar, the last one
    // forced to zero).
    wchar_t g_CrashAppName[0x80];

    // The '|'-separated list of files Dr. Watson attaches: OpenSpewLog puts the spew log path
    // here, AppendDxDiagReport appends the dxdiag report. 0x410 wchar.
    wchar_t g_CrashReportFiles[0x410];

    // The 0x1c50-byte block ClientCrashFilter maps for Dr. Watson (dw15.exe, handed over as
    // "-x -s <mapping>"): the dw15 SDK's shared-memory block. Member names follow that SDK's
    // where the use agrees (the wait loop is its sample loop: wait on EventAlive, then poll
    // EventDone; signal EventDone under the mutex when dw15 stops pinging). The string sizes
    // are the gaps between the members written; the members never written are Field<offset>.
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

    // Run "dxdiag.exe <temp>\dxdiag.txt", wait up to 60 s
    // and, unless it timed out, append the report path to g_CrashReportFiles.
    // Retail: 0x005a5390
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

    // The unhandled-exception filter InstallClientCrashFilter installs. Breakpoint and
    // single-step are left to the next handler. Everything else: close a hosted DirectPlay
    // session, then hand the crash to Dr. Watson (dw15.exe, shipped next to freelancer.exe)
    // through a 0x1c50-byte shared block and wait for it. Returns EXCEPTION_EXECUTE_HANDLER
    // unless dw15 says the process may continue.
    // Retail: 0x005a54e0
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
                                            &block->Process, 0x1f0fff,
                                            TRUE, 0) != 0)
                        {
                            block->ProcessID = GetCurrentProcessId();
                            block->ThreadID = GetCurrentThreadId();
                            block->EventAlive = eventAlive;
                            block->EventDone = eventDone;
                            block->Mutex = mutex;
                            block->Size = 0x1c50;
                            block->ExceptionPointers = info;
                            block->ExceptionAddress =
                                info->ExceptionRecord->ExceptionAddress;
                            block->OfferFlags = 1;
                            block->LetRunFlags = 0x10;
                            wcscpy(block->FormalAppName, g_CrashAppName);
                            strcpy(block->RegSubPath,
                                   "Microsoft\\PCHealth\\ErrorReporting\\DW");
                            strcpy(block->PidRegKey,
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
                                    block->LcidUI = langID + 0x400;
                                RegCloseKey(key);
                            }

                            block->BehaviorFlags = 0x100;
                            memcpy(block->DotDataDlls, L"common.dll", sizeof(L"common.dll"));

                            char modulePath[0x104];
                            GetModuleFileNameA(nullptr, modulePath, 0x104);
                            MultiByteToWideChar(CP_UTF8, 0, modulePath, -1,
                                                block->ModuleFileName, 0x104);

                            AppendDxDiagReport();
                            memcpy(block->AdditionalFiles, g_CrashReportFiles,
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
                                            if (block->Result == 0x10)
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

    // Retail: 0x005a5910
    void InstallClientCrashFilter(const wchar_t* appName)
    {
        wcsncpy(g_CrashAppName, appName, 0x80);
        g_CrashAppName[0x7f] = L'\0';
        SetUnhandledExceptionFilter(ClientCrashFilter);
    }

    // Installed into DALib::g_FatalErrorFn by WinMain. Loads caption IDS_FREELANCER_FATAL_ERROR
    // and the message id from the resources, appends text, drops the render device
    // (ShutdownRenderMgr(true)), forces the cursor visible, shows the message box and exits.
    // Retail: 0x005b08a0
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
        MessageBoxW(g_ClientGlobals.Window, message, caption, 0x10030);
        exit(1);
    }

    // Installed into DALib::g_CriticalWarningFn. Same text assembly
    // with caption IDS_FREELANCER_CRITICAL_WARNING; a Yes/No box. "No" drops the render device and exits; "Yes" puts the
    // cursor count back and returns true.
    // Retail: 0x005b09b0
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

        const bool continueFlag = MessageBoxW(g_ClientGlobals.Window, message, caption, 0x10024) == IDYES;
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

    // Writable char arrays (only RunEulaGate reads them), handed to EBUEula as-is.
    char g_EulaFile[] = "..\\EULA.rtf";
    char g_WarrantyFile[] = "..\\Warranty.rtf";

    // EBUEula.dll's "EBUEula" export as RunEulaGate calls it: four arguments, an int result
    // tested for non-zero. EBUEula.dll is the third-party binary shipped in bin\ (not Digital
    // Anvil code, not ported).
    typedef int(__cdecl* FEBUEulaFn)(const char* regKey, char* eulaFile, char* warrantyFile,
                                     int arg4);

    // The failure tail RunEulaGate carries twice (after both LoadLibraryA calls fail, and after
    // GetProcAddress fails): caption IDS_FREELANCER_FATAL_ERROR and message IDS_ERR_EULA_MISSING
    // with the built-in fallbacks, the render device dropped, the cursor forced visible, the
    // message box, exit(1). No text is appended.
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
        MessageBoxW(g_ClientGlobals.Window, message, caption, 0x10030);
        exit(1);
    }

    // The EULA gate WinMain runs after the ..\DATA probe. False (EBUEula returned
    // 0) makes WinMain return 1.
    // Retail: 0x005b2d60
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

        // The registry key is the string g_FreelancerRegKey points to.
        int const result =
            eulaFn("Software\\Microsoft\\Microsoft Games\\Freelancer\\1.0", g_EulaFile, warranty, 1);

        FreeLibrary(eula);
        return result != 0;
    }

    // The assert callback WinMain hands ErrorHandler::Activate. In a fullscreen session with a
    // registered Win3D the message goes to the NN_Error modal (CNNError::RunModalMessage) and the
    // result is 4 + (its bool); otherwise MessageBoxA.
    // Retail: 0x005b0b00
    int __cdecl ClientAssertHandler(const char* message, const char* caption, bool okCancel)
    {
        if (g_Display.Fullscreen != 0 && Win3DGetFirstRegistered() != nullptr)
            return CNNError::RunModalMessage(message) ? 5 : 4;
        const UINT flags = (okCancel ? 2u : 0x12u) | 2u;
        return MessageBoxA(nullptr, message, caption, flags);
    }

    // "+G"/"-G", "+P<port>" and "+S<host:port>" in either case, the sign ignored. A token
    // without a sign matches nothing.
    // Retail: 0x005b2cb0
    void ApplyClientCommandLineFlags(const ClientCommandLine* commandLine)
    {
        for (unsigned index = 0; index < commandLine->Count; ++index)
        {
            const char* token = commandLine->Argv[index];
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
                // Its answer is not read.
                g_LoginMgr.AddDirectServer(token);
            }
        }
    }

    // WinMain's exception filter: ShutdownRenderMgr(true), ShowCursor(TRUE),
    // EXCEPTION_CONTINUE_SEARCH.
    int ClientWinMainFilter()
    {
        ShutdownRenderMgr(true);
        ShowCursor(TRUE);
        return EXCEPTION_CONTINUE_SEARCH;
    }

    // Registered with atexit right after CoInitialize, so it runs after WinMain
    // has returned. Calls are in retail's order.
    // Retail: 0x005b2190
    void __cdecl ClientAtExitTeardown()
    {
        CGunWrapper::Shutdown();
        // Delete the loading screen's Image and its progress bar tree, set its shut-down flag.
        CLoadingScreen::Shutdown();
        Async::Shutdown();
        if (g_ClientGlobals.CurrentState != nullptr)
        {
            g_ClientGlobals.CurrentState->Destroy();
            g_ClientGlobals.CurrentState = nullptr;
        }
        ShutdownServerConnection();
        g_LoginMgr.Reset();
        g_LoginMgr.DestroyGun();
        // Shutdown of each singleton; CIntroFocus's is empty.
        GetIntroFocusState()->Shutdown();
        GetGameflowState()->Shutdown();
        GetSpaceState()->Shutdown();
        GetMissionBriefingState()->Shutdown();
        CharacterInfoDB::Shutdown();
        // The ToolTip singleton -- Destroy, then, re-read and still set, the deleting destructor
        // (which clears the singleton when it is this tooltip).
        if (GetNNToolTipSingleton() != nullptr)
        {
            GetNNToolTipSingleton()->Destroy();
            CNNToolTipControl* const tip = GetNNToolTipSingleton();
            if (tip != nullptr)
                delete tip;
        }
        NNRolloverDestroyGlobal();
        ChatShutdown();
        NNSystemShutdown();
        ClearButtonMontage();
        // The g_WinDebugRoot tree. The root is always null (Globals.h).
        CWin3D::DeleteTree(g_WinDebugRoot);
        CWin3D::ShutdownManager();
        ShutdownUISoundTable();
        StopAllClientSounds();
        DataConfig::Shutdown();
        GraphLibraryShutdown();
        EffectSystemShutdown();
        ClearEffectShapesFiles();
        UIScrollClearShapes();
        FontShutdown();
        ShutdownRichText();
        ShutdownDebrisArchDB();
        EffectArchShutdown();
        ClearClientVoices();
        ShutdownClientSoundArch();
        ShutdownRenderMgr(false);
        // The original frees the PerfOptions std::list here. The port's
        // registry is the static g_Options table (PerfOptions.cpp), so there is nothing to free.
        if (Reputation::Vibe::Count() != 0)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %d REP_INSTANCE(s) orphaned\n",
                  "E:\\FL\\Scratch\\Source\\Client\\main.cpp", 0x4be, Reputation::Vibe::Count());
        }
        Archetype::FlushMaterialCache(); // result discarded
        ALELibShutdown();
        DALib::CloseData();
        DALib::Shutdown(g_ClientGlobals.Window);
        g_LoginMgr.Cleanup(); // CDPClient::Cleanup on the login manager's client
        FreeLibrary(g_ClientGlobals.Resources);
        g_ClientGlobals.Resources = nullptr;
        ErrorHandler::Deactivate();
        FLIDMaker::Shutdown();
        StringShutdown();
        ReleaseClientIMEFocus();
        CoUninitialize();
    }
} // namespace

// Retail: 0x005b33f0
ClientCommandLine::ClientCommandLine()
{
    Count = 0;
}

// Retail: 0x005b3400
void ClientCommandLine::Parse(const char* commandLine)
{
    static const char DELIMITERS[] = " \t";

    Count = 0;
    strcpy(Buffer, commandLine);

    char* cursor = Buffer;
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
        Argv[Count] = token;
        ++Count;
    }
}

// Enabling unmasks FP exceptions (crash on NaN/overflow/etc.).
// Retail: 0x005b27c0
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

// Retail: 0x005b2800
void OpenSpewLog()
{
    char path[0x104];
    if (!GetUserLocalDataPath(path))
        return;
    strcat(path, "\\FLSpew.txt");
    if (ErrorHandler::NewLog(path, -1, 7, false, false) != nullptr)
        MultiByteToWideChar(CP_UTF8, 0, path, -1, g_CrashReportFiles, 0x104);
}

// Client/main.cpp WinMain.
// Retail: 0x005b2f50
int WINAPI WinMain(HINSTANCE instance, HINSTANCE /*prev*/, LPSTR cmd, int /*show*/)
{
    int exitCode = 1;

    // The whole body runs under a frame handler whose filter drops the render device and shows
    // the cursor, then lets the exception go on.
    __try
    {
        // The single-instance guard: the mutex is created here, as in the original. The original
        // leaves WinMain with 1 at once when it already exists; the port only notes it and
        // decides after the change of directory below,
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
        // LoadStartupConfig names below (INIPath); nothing in between can change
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

        // Global DALib data exports (not in namespace DALib).
        g_FatalErrorFn = ClientFatalError;
        g_CriticalWarningFn = ClientCriticalWarning;
        CoInitialize(nullptr);
        atexit(ClientAtExitTeardown);
        g_ClientGlobals.Instance = instance;
        g_ClientGlobals.Resources = LoadLibraryA("resources.dll");
        RegisterIDsResourceModule(g_ClientGlobals.Resources);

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
        g_ClientGlobals.PackedVersion = (((minor & 0xFF) | (major << 8)) << 16) | (build & 0xFFFF);

        ClientCommandLine commandLine;
        commandLine.Parse(cmd);
        ApplyClientCommandLineFlags(&commandLine);
        g_Display.LoadStartupConfig(&commandLine);
        ErrorHandler::Activate(g_Display.INIPath.CStr(), ClientAssertHandler);
        OpenSpewLog();
        // Port-only: freelancer.ini [Developer] (DeveloperSwitches.h). After the option scatter
        // of LoadStartupConfig and with the spew log open; before the first option reader and
        // before the window (its WM_ACTIVATEAPP reads PresentWhenInactive).
        LoadDeveloperSwitches(g_Display.INIPath.CStr());
        // [Freelancer] local_server / AppGUID, [ListServer]
        // hostname / port and [Login] name / pwd / char into the connect context. The command
        // line argument is not read.
        g_LoginMgr.LoadConfig(g_Display.INIPath.CStr());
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

        g_ClientGlobals.Window = CreateGameWindow(className, &g_Display, "Freelancer");
        ShowCursor(FALSE);

        if (InitializeEngine(&commandLine))
        {
            ClientNoteEngineReady(); // a close that came early raises the quit dialog now

            g_ClientGlobals.CurrentState = EnterClientState(ComputeInitialEnvironment(), nullptr);

            RegisterAcceleratorGroup("IDR_ALWAYS_PRESENT");

            for (;;)
            {
                UpdateClientTiming();
                const double deltaSeconds = GetClientFrameTimeCapped();
                if (!PumpMessages(&exitCode))
                    break;
                if (ClientPresentAllowed())
                    TickClientFrame(deltaSeconds);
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
