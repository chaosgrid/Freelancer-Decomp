// Engine start-up: InitializeEngine, which brings up the DACOM subsystems, the render device,
// fonts, input and the UI roots, plus the render manager's device creation, shutdown and gamma,
// dither and mip-filter options.
//
// The render manager globals are declared in Core/globals.h; WinMain (Core/main.cpp) calls
// InitializeEngine once. The widescreen branches are port-only.
//
// Retail: freelancer.exe, Client\main.cpp InitializeEngine and the RenderMgr code.

#include "Core/globals.h"
#include "Core/widescreen.h"   // port-only (widescreen)
#include "Interface/win_factory.h"   // WinFactoryCreate (FUN_0059db20)
#include "GameFlow/character_info.h"
#include "Interface/client_ime_focus.h"
#include "DALib/DALib.h"
#include "Movie/Movie.h"
#include "Alchemy/Alchemy.h"
#include "Common/client_cliobj.h"
#include "Common/Csys.h" // Acquire3DMathEngine (this module's own copy, defined below)
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/Async.h"      // Async::Startup
#include "Common/DataConfig.h" // DataConfig::startup, DataConfig::ProgressCB
#include "Common/Timing.h"     // Timing::init
#include "DACOM/DACOM.h"
#include "Core/dataconfig_progress.h"
#include "Common/Fonts/font_atlas.h"
#include "Common/Fonts/font_string.h"   // HUDWideText, HUDWideText::Reserve / HUDWideText::Free
#include "GameFlow/gameflow.h"
#include "Core/client_state.h"  // GetIntroFocusState (FUN_00575430)
#include "Space/space_app.h"   // GetSpaceState (FUN_0054bd30)
#include "Common/Fonts/ids_strings.h"
#include "IMEUI/IMEUI.h"
#include "Common/mouse.h"
#include "Core/client_frame_tick.h" // BeginClientRenderFrame / EndClientRenderScene / Present...
#include "Interface/Pages/image.h"
#include "Interface/loading_screen.h"
#include "Interface/win3d_immediate.h"   // Win3DSetViewport / Win3DSetPipelineClearColor
#include "Interface/win3d_render.h"      // ClearWin3DBuffers
#include "Interface/keymap.h" // KeyMapRouteInputMessage (FUN_00577850)
#include "Interface/ui_sounds.h"
#include "NeuroNet/Chat/chat_init.h"
#include "Common/Text.h"
#include "Common/Graphics/texture_shapes.h"
#include "GameFlow/location_controller.h"
#include "Interface/mission_briefing.h"
#include "NeuroNet/nn_preferences.h"
#include "Core/perf_options.h"
#include "Space/Cameras/space_camera.h"
#include "Interface/win3d.h"                // Win3DStartupManager (FUN_0059d5a0)
#include "Interface/win3d_engine_submit.h"
#include "Render/IRenderPipeline.h"
#include "Resources/StringIDs.h"

#include <float.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <windows.h>
#include <mmsystem.h>

#pragma comment(lib, "winmm.lib")

// RenderMgr.cpp .data (declared in globals.h).
int g_FpuPrecisionWanted = 0x35; // DAT_00610848
int g_FpuPrecisionFound = 0x18;  // DAT_0061084c

// DAT_0067ecb4 (.bss 0; declared in globals.h).
CWin3D* g_WinDebugRoot = nullptr;

namespace
{
    const char g_MainCppPath[] = "E:\\FL\\Scratch\\Source\\Client\\main.cpp";
    const char g_RenderMgrCppPath[] = "E:\\FL\\Scratch\\Source\\Client\\cmn\\RenderMgr.cpp";

    // The message loop FUN_005b1300 inlines after every stage: the body of FUN_005b0b60 except
    // that WM_QUIT only makes InitializeEngine return 0 -- the exit code is not stored.
    bool PumpInitMessages()
    {
        // FUN_0041ef20 drains the DirectInput mouse queue first.
        MouseDispatchEvents();
        MSG msg;
        while (PeekMessageA(&msg, nullptr, 0, 0, PM_NOREMOVE))
        {
            if (!GetMessageA(&msg, nullptr, 0, 0))
                return false;
            IMEFocus* const ime = IMEFocus::GetSingleton();
            if ((ime == nullptr || !ime->IgnoreHotKey(&msg)) &&
                !KeyMapRouteInputMessage(msg.message, (unsigned)msg.wParam,
                                         (unsigned)msg.lParam))
            {
                TranslateMessage(&msg);
                DispatchMessageA(&msg);
            }
        }
        return true;
    }

    // RTTI .?AUDataConfigPump@@ : DataConfig::ProgressCB, vftable 0x005e6ab8 = {LAB_005b1fe0}.
    // No data members; InitializeEngine keeps one on the stack for DataConfig::startup.
    struct CDataConfigPump : public DataConfig::CProgressCB  // retail: DataConfigPump
    {
        // LAB_005b1fe0 (thiscall, RET 4): the value string is not read. The same loop as
        // PumpInitMessages; WM_QUIT returns 1, an empty queue 0.
        int OnProgress(char const* valueString) override
        {
            (void)valueString;
            return PumpInitMessages() ? 0 : 1;
        }
    };

    // Inlined twice in FUN_005b1300: message ids 0xd7 (pipeline startup) or 0xc9 (no display
    // mode), with built-in fallbacks; drop the render device, force the cursor visible, show
    // the box and exit.
    __declspec(noreturn) void ShowEngineFatalError(unsigned int messageIDs)
    {
        wchar_t caption[0x100];
        if (GetIDsStringWWithRawFallback(IDS_FREELANCER_FATAL_ERROR, caption, 0x100) == 0)
            wcscpy(caption, L"Freelancer Fatal Error");
        wchar_t message[0x1000];
        if (GetIDsStringWWithRawFallback(messageIDs, message, 0x1000) == 0)
            wcscpy(message, L"Freelancer has encountered a fatal error and will now terminate.\n");
        ShutdownRenderMgr(true);
        while (ShowCursor(TRUE) < 0)
        {
        }
        MessageBoxW(g_Client.window, message, caption, 0x10030);
        exit(1);
    }

    // FUN_004247a0.
    bool StartupRenderPipeline()
    {
        IRenderPipeline* const pipeline = DALib::g_Pipeline;
        if (pipeline == nullptr)
            return false;
        return pipeline->Startup(nullptr) >= 0;
    }

}

    // FUN_00424ce0 (cdecl): try the mode; a windowed mode
    // with a non-zero options size then retries with Format 32/24/16 (WantedZ any); after that
    // the options object itself; failing all of it, lay the window out at 640x480 windowed.
    bool SetRenderModeWithFallback(HWND hwnd, const DisplaySettings* mode)
    {
        DisplaySettings local;
        memcpy(&local, mode, offsetof(DisplaySettings, m_Options));
        bool ok = RenderMgrCreateBuffers(hwnd, &local, &g_Display);
        if (ok)
            return true;

        if (local.m_Fullscreen == 0)
        {
            if (g_Display.m_Width == 0)
            {
                ApplyGameWindowLayout(hwnd, false, 0x280, 0x1e0);
                return ok;
            }
            if (g_Display.m_Height != 0)
            {
                const int FORMATS[3] = {0x20, 0x18, 0x10};
                for (unsigned index = 0; index < 3; ++index)
                {
                    local.m_ColorBpp = FORMATS[index];
                    local.m_DepthBpp = -1;
                    ok = RenderMgrCreateBuffers(hwnd, &local, &g_Display);
                    if (ok)
                        return true;
                }
            }
        }

        if (g_Display.m_Width != 0 && g_Display.m_Height != 0)
            return RenderMgrCreateBuffers(hwnd, &g_Display, &g_Display);
        ApplyGameWindowLayout(hwnd, false, 0x280, 0x1e0);
        return ok;
    }

namespace
{
    // FUN_00424dd0 (cdecl). With a sized mode
    // the ladder is {mode size and Format, 800x600 at that Format, 800x600x16}; without one the
    // first rung is 800x600x16, or 1024x768x32 on an adapter reporting more than 16 MB of video
    // memory (QueryDeviceAbility 3, >> 20) and ability 4. WantedZ is always "any".
    bool SelectInitialRenderMode(HWND hwnd, const DisplaySettings* mode, char fullscreen)
    {
        DisplaySettings local;
        local.m_ModeField00 = -1;
        local.m_RefreshRate = 0x3c;
        local.m_StencilBpp = 0;
        local.m_Interval = 1;
        local.m_BufferCount = 2;
        local.m_Border = 1;

        unsigned width;
        unsigned height;
        int format;
        if (mode->m_Width != 0 && mode->m_Height != 0)
        {
            memcpy(&local, mode, offsetof(DisplaySettings, m_Options));
            width = (unsigned)local.m_Width;
            height = (unsigned)local.m_Height;
            format = local.m_ColorBpp;
        }
        else
        {
            // Local.width/height/m_ColorBpp stay unset: every rung below writes them.
            local.m_Fullscreen = fullscreen;
            unsigned long videoMemory = 0;
            DALib::g_Pipeline->QueryDeviceAbility(3, &videoMemory);
            width = 0x320;
            height = 0x258;
            format = 0x10;
            videoMemory >>= 20;
            if (videoMemory >= 0x11)
            {
                unsigned long ability4 = 0;
                DALib::g_Pipeline->QueryDeviceAbility(4, &ability4);
                format = 0x20;
                if (ability4 != 0)
                {
                    width = 0x400;
                    height = 0x300;
                }
            }
            // Port-only: full screen with no saved [Display] size on a 32-bit capable adapter,
            // the first rung is the desktop's own size when it is at least 800x600 and at least
            // as wide as 4:3 -- a widescreen monitor starts native instead of stretching 1024x768.
            int desktopWidth = 0;
            int desktopHeight = 0;
            if (fullscreen != 0 && format == 32 && WidescreenGetDesktopSize(&desktopWidth, &desktopHeight) &&
                desktopWidth >= 800 && desktopHeight >= 600 &&
                desktopWidth * 3 >= desktopHeight * 4)
            {
                width = (unsigned)desktopWidth;
                height = (unsigned)desktopHeight;
            }
        }

        const unsigned rungs[3][3] = {
            {width, height, (unsigned)format},
            {0x320, 0x258, (unsigned)format},
            {0x320, 0x258, 0x10},
        };
        local.m_DepthBpp = -1;
        bool ok = false;
        for (unsigned index = 0; index < 3; ++index)
        {
            local.m_Width = (int)rungs[index][0];
            local.m_Height = (int)rungs[index][1];
            local.m_ColorBpp = (int)rungs[index][2];
            ok = RenderMgrCreateBuffers(hwnd, &local, &g_Display);
            if (ok)
                break;
        }
        return ok;
    }

    // FUN_005b1300's three [Startup] movies: movie.dll's MediaPlayer, linked through its import
    // library (retail imports MOVIE.DLL statically).
    bool PlayStartupMovies()
    {
        MediaPlayer::SetApproach(
            (MediaPlayer::Approach)0); // DAT_0067eccc, zero .bss, never written
        MediaPlayer::Startup();

        for (unsigned index = 0; index < 3; ++index)
        {
            const ClientPathString& movie = g_Display.m_MovieFiles[index];
            if (movie.m_Length == 0)
                continue;

            // FUN_00402180: _vsnprintf into a 0x2000-byte buffer, "%s\%s" (data path, movie).
            char path[0x2000];
            _snprintf(path, 0x2000, "%s\\%s", g_Display.m_DataPath.m_Text, movie.m_Text);
            MediaPlayer::PlayMovie(g_Client.window, g_Display.m_Fullscreen != 0, path);
            if (MediaPlayer::UpdateMovie())
            {
                do
                {
                    if (!PumpInitMessages())
                    {
                        // Stop the movie and fail; MediaPlayer is not shut down.
                        MediaPlayer::StopMovie();
                        return false;
                    }
                } while (MediaPlayer::UpdateMovie());
            }
            MediaPlayer::StopMovie();
        }

        MediaPlayer::Shutdown();
        return true;
    }
}

namespace
{
    // The inlined "append a wide string" block FUN_005b0220 repeats after every string it
    // fetches: nothing for an empty Source, else grow the text to old + len + 1 (FUN_004142a0),
    // wcsncpy len chars after the old text, terminate.
    void LowMachineWarningAppend(HUDWideText* text, wchar_t const* source)
    {
        int const length = (int)wcslen(source);
        if (length <= 0)
            return;
        int const old = text->m_Text != nullptr ? (int)wcslen(text->m_Text) : 0;
        int const total = old + length;
        text->Reserve((unsigned)(total + 1));
        wcsncpy(text->m_Text + old, source, (size_t)length);
        text->m_Text[total] = 0;
    }

    // One warning line: the ids string (L"" when the lookup returns 0), then L"\n\n".
    void LowMachineWarningAppendIDs(HUDWideText* text, unsigned ids)
    {
        wchar_t line[0x100];
        if (GetIDsStringWWithRawFallback(ids, line, 0x100) == 0) // FUN_004347e0
            wcscpy(line, L"");
        LowMachineWarningAppend(text, line);
        LowMachineWarningAppend(text, L"\n\n");
    }

    // FUN_005b0220 (cdecl): the low-machine warning text for InitializeEngine. True when the
    // text is non-empty.
    bool BuildLowMachineWarning(HUDWideText* text)
    {
        // Retail quirk: dwLength is never set before GlobalMemoryStatus.
        MEMORYSTATUS status;
        GlobalMemoryStatus(&status);
        int const totalPhysMb = (int)(status.dwTotalPhys >> 20);
        int const availVirtualMb = (int)(status.dwAvailVirtual >> 20);

        if (totalPhysMb < 0x78)
        {
            // Under 120 MB of RAM. The skip flag (DAT_0067a439) ends it here.
            if (GetSkipMachineWarnings())
                goto Done;
            LowMachineWarningAppendIDs(text, IDS_WARN_BELOW_MINIMUM_MEMORY);
        }
        else if (availVirtualMb < 0x190)
        {
            // Under 400 MB of free virtual memory.
            LowMachineWarningAppendIDs(text, IDS_WARN_LOW_VIRTUAL_MEMORY);
        }

        // The pipeline's ability 0xf selects {none, 0xcd, 0xce, 0xcf} (a local table, indexed
        // unchecked, as in retail).
        if (GetSkipMachineWarnings())
            goto Done;
        {
            unsigned long level = 0;
            DALib::g_Pipeline->QueryDeviceAbility(0xf, &level);
            if (level != 0)
            {
                unsigned const levelIDs[4] = {0, 0xcd, 0xce, 0xcf};
                LowMachineWarningAppendIDs(text, levelIDs[level]);
            }
        }

    Done:
        return text->m_Text != nullptr && wcslen(text->m_Text) != 0;
    }

    // FUN_005b05a0 -- the DLGPROC of dialog 0x82.
    INT_PTR CALLBACK LowMachineWarningDialogProc(HWND dialog, UINT message, WPARAM wParam,
                                                 LPARAM lParam)
    {
        if (message == WM_INITDIALOG)
        {
            // The check box is checked and enabled while warnings are not skipped. Each missing
            // string becomes L"".
            wchar_t buffer[0x100];
            if (GetIDsStringWWithRawFallback(IDS_FREELANCER_CRITICAL_WARNING, buffer, 0x100) == 0)
                wcscpy(buffer, L"");
            SetWindowTextW(dialog, buffer);
            SetWindowTextW(GetDlgItem(dialog, 0x83), *reinterpret_cast<wchar_t**>(lParam));

            HWND const checkBox = GetDlgItem(dialog, 0x84);
            if (GetIDsStringWWithRawFallback(IDS_STARTUP_CHECK_EVERY_TIME, buffer, 0x100) == 0)
                wcscpy(buffer, L"");
            SetWindowTextW(checkBox, buffer);
            SendMessageA(checkBox, BM_SETCHECK, GetSkipMachineWarnings() ? 0 : 1, 0);
            EnableWindow(checkBox, GetSkipMachineWarnings() ? FALSE : TRUE);

            HWND const label = GetDlgItem(dialog, 0x85);
            if (GetIDsStringWWithRawFallback(IDS_STARTUP_CONTINUE_QUESTION, buffer, 0x100) == 0)
                wcscpy(buffer, L"");
            SetWindowTextW(label, buffer);

            HWND const yesButton = GetDlgItem(dialog, 6);
            if (GetIDsStringWWithRawFallback(IDS_YES, buffer, 0x100) == 0)
                wcscpy(buffer, L"");
            SetWindowTextW(yesButton, buffer);

            HWND const noButton = GetDlgItem(dialog, 7);
            if (GetIDsStringWWithRawFallback(IDS_NO, buffer, 0x100) == 0)
                wcscpy(buffer, L"");
            SetWindowTextW(noButton, buffer);
            return 1;
        }
        if (message != WM_COMMAND)
            return 0;

        // BM_GETCHECK first, then the whole wParam is switched on.
        LRESULT const checked = SendMessageA(GetDlgItem(dialog, 0x84), BM_GETCHECK, 0, 0);
        switch (wParam)
        {
        case IDOK:
        case IDYES:
            SetSkipMachineWarnings(checked == 0);
            EndDialog(dialog, 1);
            return 1;
        case IDCANCEL:
        case IDNO:
            EndDialog(dialog, 2);
            return 1;
        default:
            return 0;
        }
        return 0;
    }
}

float g_RenderGamma = 1.3f;  // DAT_00610858
int g_RenderDither = 1;     // DAT_0061085c
int g_RenderMipFilter = 1;   // DAT_00610860

bool RenderMgrApplyGamma()
{
    // FUN_00424510. A null pipeline returns false.
    bool ok = false;
    IRenderPipeline* const pipe = DALib::g_Pipeline;
    if (pipe == nullptr)
        return ok;

    // A failed QueryInterface skips straight to the release test.
    IGammaControl* gamma = nullptr;
    if (pipe->QueryInterface(Iids::g_GammaControl, reinterpret_cast<void**>(&gamma)) == 0)
    {
        // Result unread.
        gamma->SetGammaEnable((unsigned char)g_Display.m_Fullscreen);
        ok = gamma->SetGammaFunction(RP_GAMMA_RED | RP_GAMMA_GREEN | RP_GAMMA_BLUE, g_RenderGamma,
                                      0.0f, 1.0f, 0.0f) >= 0;
    }
    if (gamma != nullptr)
        gamma->Release();
    return ok;
}

void ApplyGammaRampOption(float value)
{
    // LAB_004244e0: a value below 0 (or unordered) does nothing; the add is done in double.
    if (!(value >= 0.0f))
        return;
    g_RenderGamma = (float)((double)value + 1.0);
    RenderMgrApplyGamma();
}

void ApplyDitherControlOption(float value)
{
    // LAB_00424630: below 0.3 (or unordered) stores 0; the compare is in double.
    g_RenderDither = 1;
    if (!((double)value >= 0.3))
        g_RenderDither = 0;
}

void ApplyMipFilterControlOption(float value)
{
    // LAB_004246d0: 1 whatever the value.
    (void)value;
    g_RenderMipFilter = 1;
}

// FUN_004249c0 (cdecl): create the device buffers for
// a mode and bring everything that depends on the surface size up to date.
bool RenderMgrCreateBuffers(HWND hwnd, const DisplaySettings* mode, DisplaySettings* out)
{
    IRenderPipeline* const pipeline = DALib::g_Pipeline;
    if (pipeline == nullptr)
        return false;
    if (mode->m_Width == 0 || mode->m_Height == 0)
        return false;

    DisplaySettings local;
    memcpy(&local, mode, offsetof(DisplaySettings, m_Options));
    g_RenderPostCreate = false; // DAT_00610864

    if (local.m_Fullscreen == 0)
    {
        // Windowed -- adapter format and depth, and never larger than the desktop.
        local.m_ColorBpp = -1;
        local.m_DepthBpp = -1;
        RECT desktop;
        GetWindowRect(GetDesktopWindow(), &desktop);
        const unsigned desktopRight = (unsigned)desktop.right;
        if (desktopRight < (unsigned)local.m_Width ||
            (unsigned)desktop.bottom < (unsigned)local.m_Height)
        {
            local.m_Width = (int)desktopRight;
            local.m_Height = (int)((desktopRight * 3) >> 2);
        }
    }

    local.m_DepthBpp = -1;
    local.m_ModeField00 = -1;
    bool laidOut = false;
    if (local.m_Fullscreen != 0)
    {
        ApplyGameWindowLayout(hwnd, true, (unsigned)local.m_Width,
                              (unsigned)local.m_Height);
        laidOut = true;
    }

    if (pipeline->CreateBuffers(hwnd, reinterpret_cast<int*>(&local), reinterpret_cast<int*>(out)) !=
        0)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: RenderMgr - failed to create_buffers(%d,%d) %d,%d\n",
              g_RenderMgrCppPath, 0x240, local.m_Width, local.m_Height, local.m_ColorBpp,
              local.m_DepthBpp);
        return false;
    }

    RenderMgrApplyGamma(); // result unread

    if (DALib::g_VertexBuffer->VBMgrInit(reinterpret_cast<void*>(1), reinterpret_cast<void*>(0x252),
                                       reinterpret_cast<void*>(0xfc00), nullptr) != 0)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_RenderMgrCppPath, 0x24b,
              "unable to initialize VertexBuffer manager\n");
        return false;
    }

    if (!laidOut)
        ApplyGameWindowLayout(hwnd, out->m_Fullscreen != 0, (unsigned)out->m_Width,
                              (unsigned)out->m_Height);

    // Restore the FPU precision the renderer wants if the device changed it.
    const unsigned int control = _control87(0, 0);
    g_FpuPrecisionFound = ((control & _MCW_PC) == _PC_24) ? 24 : 53;
    if (g_FpuPrecisionFound != g_FpuPrecisionWanted)
    {
        if (g_FpuPrecisionWanted == 24)
            _control87(_PC_24, _MCW_PC);
        else if (g_FpuPrecisionWanted == 53)
            _control87(_PC_53, _MCW_PC);
        else
            _control87(0, 0);
    }

    // FUN_00421620: the full-surface viewport.
    Win3DSetViewportRect(0, 0, (int)g_RenderSurfaceWidth,
                         (int)g_RenderSurfaceHeight,
                         "E:\\FL\\Scratch\\Source\\Client\\cmn\\RenderMgr.cpp", 0x269);
    InitializeRichText((int)g_RenderSurfaceHeight);
    ReinitializeRichTextFonts();
    // FUN_004213d0(w, h), both arguments unread: render-state defaults.
    Win3DResetState();
    // FUN_004180c0(w, h), both arguments unread: font device reset (layout generation bump,
    // number-face glyphs dropped, GDI scratch rebuilt).
    FontDeviceReset();
    // FUN_0059dcc0(w, h): the UI scene camera viewport {0, 0, w - 1, h - 1}.
    {
        int viewRect[4];
        viewRect[0] = 0;
        viewRect[1] = 0;
        viewRect[2] = (int)g_RenderSurfaceWidth - 1;
        viewRect[3] = (int)g_RenderSurfaceHeight - 1;
        GetWin3DSceneCamera()->SetViewportEx(viewRect, 1);
    }
    // The current client state's slot 11 Resize: space_app.cpp, gameflow.cpp /
    // client_state.cpp (shared LAB_00437400), mission_briefing.cpp.
    if (g_Client.currentState != nullptr)
    {
        g_Client.currentState->Resize((int)g_RenderSurfaceWidth,
                                       (int)g_RenderSurfaceHeight);
    }
    MouseSetEnabled(ClientAppIsActive(), (int)g_RenderSurfaceWidth,
                    (int)g_RenderSurfaceHeight, g_RenderSurfaceFullscreen);
    g_RenderPostCreate = true;
    return true;
}

// FUN_004247c0.
void ShutdownRenderMgr(bool restoreWindowedMode)
{
    if (g_RenderMgrShuttingDown)
    {
        // A nested call only clears the latch.
        g_RenderMgrShuttingDown = false;
        return;
    }

    HWND const hwnd = g_RenderMgrWindow;
    g_RenderMgrShuttingDown = true;
    ApplyGameWindowLayout(hwnd, false, 10, 10);
    if (DALib::g_Pipeline != nullptr && restoreWindowedMode)
    {
        if (g_Display.m_Width != 0 && g_Display.m_Height != 0 && g_Display.m_Fullscreen != 0)
        {
            DisplaySettings windowed;
            memcpy(&windowed, &g_Display, offsetof(DisplaySettings, m_Options));
            windowed.m_Fullscreen = 0;
            SetRenderModeWithFallback(hwnd, &windowed);
        }
        DALib::g_VertexBuffer->VBMgrReleaseAll();  // +0x10
        DALib::g_Pipeline->DestroyGPUResources(); // +0x38
    }
    g_RenderMgrShuttingDown = false;
}

// The ToolTip and Rollover objects the client pre-init creates. Both use the nickname as the class
// name; retail ignores the return values. WINFACTORY<ToolTip> is in nn_tooltip.cpp,
// WINFACTORY<Rollover> in nn_rollover.cpp.
static void MenuUIInitToolTipAndRollover()
{
    WinFactoryCreate("ToolTip", "ToolTip", nullptr, nullptr);
    WinFactoryCreate("Rollover", "Rollover", nullptr, nullptr);
}

// FUN_005b1300 -- Client/main.cpp InitializeEngine, cdecl(ClientCommandLine*).
bool InitializeEngine(const ClientCommandLine* commandLine)
{
    if (!DALib::Startup(g_Client.window, nullptr))
        return false;
    DALib::OpenData(g_Display.m_DataPath.CStr());
    if (!PumpInitMessages())
        return false;

    if (DALib::g_Data == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: could not find DATA directory (%s)\n", g_MainCppPath,
              0x2f8, g_Display.m_DataPath.m_Text);
        return false;
    }
    if (DALib::g_Hardpoint == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: missing DA component (%s)\n", g_MainCppPath, 0x2fd,
              "IHardpoint");
        return false;
    }
    if (DALib::g_Renderer == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: missing DA component (%s)\n", g_MainCppPath, 0x302,
              "IRenderer");
        return false;
    }
    if (DALib::g_TextureLib == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: missing DA component (%s)\n", g_MainCppPath, 0x307,
              "ITextureLibrary");
        return false;
    }
    if (DALib::g_MaterialLib == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: missing DA component (%s)\n", g_MainCppPath, 0x30c,
              "IMaterialLibrary");
        return false;
    }
    if (DALib::g_VertexBuffer == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: missing DA component (%s)\n", g_MainCppPath, 0x311,
              "IVertexBufferManager");
        return false;
    }
    if (DALib::g_Alchemy == nullptr)
    {
        // Reported, not fatal.
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: missing DA component (%s)\n", g_MainCppPath, 0x316,
              "IAlchemy");
    }
    if (DALib::g_MaterialBatcher == nullptr)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: missing DA component (%s)\n", g_MainCppPath, 0x31b,
              Iids::g_MaterialBatcher2);
        return false;
    }
    if (!PumpInitMessages())
        return false;

    Async::Startup();
    Timing::Init();
    if (!StartupRenderPipeline())
        ShowEngineFatalError(IDS_ERR_DIRECTX_INIT_FAILED);

    // The local render mode PerfOptions.ini's [Display] may overwrite.
    DisplaySettings mode;
    mode.m_ModeField00 = -1;
    mode.m_RefreshRate = 0x3c;
    mode.m_Width = 0;
    mode.m_Height = 0;
    mode.m_ColorBpp = -1;
    mode.m_DepthBpp = -1;
    mode.m_StencilBpp = 0;
    mode.m_Interval = 1;
    mode.m_BufferCount = 2;
    mode.m_Border = 1;
    mode.m_Fullscreen = 1;
    static_assert(offsetof(DisplaySettings, m_Height) == offsetof(DisplaySettings, m_Width) + 4 &&
                      offsetof(DisplaySettings, m_ColorBpp) == offsetof(DisplaySettings, m_Width) + 8 &&
                      offsetof(DisplaySettings, m_DepthBpp) == offsetof(DisplaySettings, m_Width) + 12,
                  "FPerfDisplaySettings mirrors mode +0x08..+0x14");
    const bool perfOptionsCurrent =
        LoadPerfOptions("PerfOptions.ini", reinterpret_cast<PerfDisplaySettings*>(&mode.m_Width));

    // The low-machine warning. With text: show the cursor until visible (counting the extra
    // calls), run dialog 0x82, hide it extra + 1 times, free the text (not zeroed); anything
    // but 1 from the dialog fails InitializeEngine.
    {
        HUDWideText warningText;
        warningText.m_Text = nullptr;
        warningText.m_Capacity = 0;
        if (!BuildLowMachineWarning(&warningText))
        {
            warningText.Free();
        }
        else
        {
            int extraShows = 0;
            if (ShowCursor(TRUE) < 0)
            {
                do
                {
                    ++extraShows;
                } while (ShowCursor(TRUE) < 0);
            }
            INT_PTR const result =
                DialogBoxParamA(g_Client.resources, MAKEINTRESOURCEA(0x82), g_Client.window,
                                LowMachineWarningDialogProc,
                                reinterpret_cast<LPARAM>(&warningText));
            if (extraShows >= 0)
            {
                ++extraShows;
                do
                {
                    ShowCursor(FALSE);
                    --extraShows;
                } while (extraShows != 0);
            }
            bool const accepted = result == 1;
            if (warningText.m_Text != nullptr)
                free(warningText.m_Text);
            if (!accepted)
                return false;
        }
    }

    mode.ApplyCmdlineOverrides(commandLine);
    if (!SelectInitialRenderMode(g_Client.window, &mode, mode.m_Fullscreen))
        ShowEngineFatalError(IDS_ERR_NO_3D_VIDEO_CARD);

    if (!perfOptionsCurrent)
    {
        CNNPreferences::SeedGraphicsDefaults(); // FUN_004a9380 (result not read)
        ApplyChangedPerfOptions(); // FUN_005b40f0
    }
    // FUN_005b3ec0 writes [Display] from the options object.
    SavePerfOptions("PerfOptions.ini");
    DALib::g_Alchemy->CreateVertexBuffer(); // +0x34, no null check (retail)

    if (!PlayStartupMovies())
        return false;

    // The startup picture: width (unsigned compare) and colour bits pick one of four.
    char const* splashPath = nullptr;
    if ((unsigned)g_Display.m_Width >= 1280)
    {
        if (g_Display.m_ColorBpp == 32)
            splashPath = "../Data/Interface/Intro/images/startupscreen_1280.tga";
        else
            splashPath = "../Data/Interface/Intro/images/startupscreen_1280_16.bmp";
    }
    else if (g_Display.m_ColorBpp == 32)
    {
        splashPath = "../Data/Interface/Intro/images/startupscreen.tga";
    }
    else
    {
        splashPath = "../Data/Interface/Intro/images/startupscreen_16.bmp";
    }

    // The loading screen is registered with Common.dll, gets the same picture as its Image,
    // and runs once.
    LoadingScreenRegister();              // FUN_00579180
    LoadingScreenSetImage(splashPath);    // FUN_00579220
    LoadingScreenStart();                 // FUN_00579290

    // A stack Image shows the picture for two frames, then drops its BigImage. The object
    // itself lives to the end of the function.
    CUIImage splash;
    Win3DSetViewport(nullptr, g_MainCppPath, 0x3a4);   // FUN_00422610(0, main.cpp, 0x3a4)
    Win3DSetPipelineClearColor(0.0f, 0.0f, 0.0f, 1.0f); // FUN_004214d0
    if (splash.Load(splashPath))                        // FUN_00565430
    {
        if (BeginClientRenderFrame()) // FUN_00424f30
        {
            ClearWin3DBuffers(0x4100); // FUN_004215e0
            splash.Draw();             // FUN_00565a10
            EndClientRenderScene();    // FUN_00425080
            PresentClientRenderFrame(); // FUN_00425140
        }
        if (BeginClientRenderFrame())
        {
            ClearWin3DBuffers(0x4100);
            splash.Draw();
            EndClientRenderScene();
            PresentClientRenderFrame();
        }
    }
    splash.Release(); // FUN_005650d0

    RefreshLoadingProgress();
    if (!PumpInitMessages())
        return false;
    RefreshLoadingProgress();
    srand(timeGetTime());
    if (CreateID("Freelancer") == 0)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_MainCppPath, 0x3d1,
              "Failed to initialize global ID maker instance.\n");
        return false;
    }

    RefreshLoadingProgress();
    // A stack DataConfigPump pumps messages for every [Data] value DataConfig::startup reads.
    CDataConfigPump pump;
    const int configResult = DataConfig::Startup(g_Display.m_INIPath.CStr(),
                                                 &Archetype::g_CliObjFactory, &pump);
    if (configResult == 1)
        return false;
    if (configResult != 0)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_MainCppPath, 0x3e1,
              "Config::startup() failed.\n");
        return false;
    }

    RefreshLoadingProgress();
    if (!PumpInitMessages())
        return false;

    // FUN_00468c20: the compiled-in chat text styles.
    ChatRegisterTextStyles();
    // FUN_005b0c30 -- freelancer.ini's client [Data] keys, its [Resources] DLLs and
    // audio\SoundCFG.ini; the result is not read.
    LoadClientINIData(g_Display.m_INIPath.CStr());
    if (!PumpInitMessages())
        return false;

    RefreshLoadingProgress();
    Win3DStartupManager(g_Display.m_Width, g_Display.m_Height);
    InitUISoundTable(); // FUN_00564520
    // No factory answers to "WinDebug", so this stores null (see globals.h).
    g_WinDebugRoot = WinFactoryCreate("WinDebug", "WinDebug", nullptr, nullptr);
    if (!PumpInitMessages())
        return false;

    // Slot 8 (+0x20, PreInit) of the four client state singletons, a message pump after the
    // first two. IntroFocus's and SpaceApp's are 0x00401e90, a bare RET.
    GetIntroFocusState()->PreInit();
    if (!PumpInitMessages())
        return false;
    GetSpaceState()->PreInit();
    if (!PumpInitMessages())
        return false;
    // LAB_00437270 -> FUN_00558850: the location maps, the gf\CharacterInfo.cpp script
    // database, the "preload =" scripts.
    GetGameflowState()->PreInit();
    GetMissionBriefingState()->PreInit(); // LAB_0043d170

    EnsureClientIMEFocus();                                   // FUN_00564060
    InitializeRichText((int)g_RenderSurfaceHeight);
    ReinitializeRichTextFonts();
    CDeviceTRC::SetImageRoot(g_Display.m_DataPath.CStr());
    ChatInit();                                               // FUN_004690c0
    MenuUIInitToolTipAndRollover(); // FUN_0059db20("ToolTip") + FUN_0059db20("Rollover")
    RefreshLoadingProgress();
    WarmUpEffectShapes(); // FUN_004f70d0
    RefreshLoadingProgress();

    // Its Delta is a CRT-constructed static that the first stop() starts by itself, and its
    // time base was seeded at CRT init -- nothing to start here.
    TickClientFrameTimer(); // FUN_0042d770
    LoadingScreenReset(); // FUN_00579190

    return true;
}

// freelancer.exe FUN_005b73e0. The exe's own copy of the
// 3DMathEngine acquire -- retail Common.dll has a separate, unexported one (FUN_06391cf0) and
// does not export it, so each module defines the function common_csys.h declares. Builds a
// 0xC-byte descriptor {size 0xC, "3DMathEngine", 0} on the stack and calls
// DACOM_Acquire()->CreateInstance (vtable +0x0C). No cache here: retail's callers keep their
// own DAT_ statics. No null check on the manager, as retail.
CI3DMathEngine* __cdecl Acquire3DMathEngine()
{
    struct MathEngineDesc
    {
        unsigned long size;
        const char* name;
        void* implementation;
    };

    MathEngineDesc desc;
    desc.size = 0xC;
    desc.name = "3DMathEngine";
    desc.implementation = nullptr;

    void* instance = nullptr;
    DACOM_Acquire()->CreateInstance(reinterpret_cast<Aggdesc*>(&desc), &instance);
    return static_cast<CI3DMathEngine*>(instance);
}
