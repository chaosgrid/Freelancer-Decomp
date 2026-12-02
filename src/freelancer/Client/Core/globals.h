// The client's shared state and the structures behind it: the options object (DisplaySettings),
// the command-line block, the client globals, the render manager state and the helpers WinMain
// and the render frame share.
//
// The definitions are in window.cpp, startup_config.cpp and Common/engine_init.cpp.
//
// Retail: freelancer.exe, the BSS and .data recovered from WinMain.

#pragma once

#include <windows.h>

// Recovered from WinMain (FUN_005b2f50).

// FUN_00417c50 -- the exe's bounded string copy: copies min(strlen(Src), Capacity - 1) chars and
// a terminator into Dest and returns the count copied. A null Src returns 0 and leaves Dest
// untouched (callers that can see a null clear the buffer themselves). Shared by the options
// object below and many loaders across the exe.
unsigned CopyBoundedString(char* dest, unsigned capacity, const char* src);

// The {length, text[0x104]} path buffer the options object keeps its strings in. FUN_00417c50
// fills Text and the caller stores the returned length in front of it; the accessor retail calls
// (ICF-folded with MD5Hash::GetStatePtr, 004d9980) returns Text.
struct ClientPathString
{
    unsigned m_Length;  // +0x00
    char m_Text[0x104]; // +0x04

    const char* CStr() const { return m_Text; }
};
static_assert(sizeof(ClientPathString) == 0x108, "FClientPathString stride is 0x108");

struct ClientCommandLine;

// The options object at DAT_00679bc0 (this of FUN_005621a0). Its first 0x28 bytes are the
// ten-dword render mode FUN_004249c0 hands to RP8 create_buffers as the out-blob (RP8 FRp8Mode:
// Field00, Field04, Width, Height, Format, WantedZ, WantedStencil, Interval, BufferCount,
// SwapExtra, Fullscreen); the rest is FUN_005621a0's freelancer.ini state. Field defaults are
// FUN_005621a0's stores.
struct DisplaySettings
{
    int m_ModeField00;   // +0x000  -1
    int m_RefreshRate;   // +0x004  0x3c
    int m_Width;          // +0x008  0x400
    int m_Height;         // +0x00c  0x300
    int m_ColorBpp;      // +0x010  -1   (RP8 Format)
    int m_DepthBpp;      // +0x014  -1   (RP8 WantedZ)
    int m_StencilBpp;    // +0x018  0    (RP8 WantedStencil)
    int m_Interval;       // +0x01c  1
    int m_BufferCount;   // +0x020  2
    char m_Border;        // +0x024  1    (FUN_004242e0 "B")
    char m_Fullscreen;    // +0x025  1    (FUN_004242e0 "F"/"W"; read as DAT_00679be5)
    char m_Pad26[2];
    // +0x028 .. +0x140: the debug option table FUN_005792b0 reads (DAT_00679be8); written only
    // by the scatter loop at 0x005621c0. See game_options.h.
    int m_Options[0x46];
    ClientPathString m_INIPath;       // +0x140  "Freelancer.ini" (text is DAT_00679d04)
    ClientPathString m_DataPath;      // +0x248  "..\\Data" / [Freelancer] data path (DAT_00679e0c)
    ClientPathString m_MovieFiles[3]; // +0x350  [Startup] movie_file, first three only
    ClientPathString m_GateTunnels;   // +0x668  [Data] m_GateTunnels
    ClientPathString m_JumpEffect;    // +0x770  [Data] m_JumpEffect
    char m_PresentWhenInactive;       // +0x878  (DAT_0067a438) cleared by FUN_005621a0 through `this`,
                                      //         never set in retail (the port: [Developer]
                                      //         run_when_inactive); ClientWndProc's WM_ACTIVATEAPP
                                      //         keeps a windowed single-player session
                                      //         presenting with it
    char m_QuickFlag;                  // +0x879  "+Q"/"-Q": set to 1, never read anywhere in the PE
    char m_Pad87a[2];

    // FUN_005621a0 -- thiscall on the options object at DAT_00679bc0, argument WinMain's command line.
    void LoadStartupConfig(const ClientCommandLine* commandLine);

    // FUN_004242e0 -- thiscall on a render mode block (the first 0x28 bytes of the DisplaySettings
    // layout): applies "+B/-B", "+F/-F", "+W", "+M<size>". True if any of those letters was seen.
    bool ApplyCmdlineOverrides(const ClientCommandLine* commandLine);
};
static_assert(sizeof(DisplaySettings) == 0x87c, "options object ends after +0x879");

// WinMain's command-line block (local_5e4, 0x244 bytes of WinMain's frame). FUN_005b33f0 zeroes
// Count; FUN_005b3400 copies lpCmdLine into Buffer and splits it in place on " \t", honouring
// double quotes, appending each token to Argv. Retail bounds neither the token count nor the
// copied length, and neither does the port.
struct ClientCommandLine
{
    unsigned m_Count;     // +0x000
    char* m_Argv[16];     // +0x004
    char m_Buffer[0x200]; // +0x044

    ClientCommandLine();                // FUN_005b33f0
    void Parse(const char* commandLine); // FUN_005b3400
};
static_assert(sizeof(ClientCommandLine) == 0x244, "WinMain local_5e4 is 0x244 bytes");

struct IEnvironment;

struct ClientGlobals
{
    HINSTANCE instance;
    HWND window;
    HMODULE resources;
    unsigned int packedVersion;
    IEnvironment* currentState; // DAT_0067ecac — the current client state (client_environment.h)
};

extern DisplaySettings g_Display; // DAT_00679bc0
extern ClientGlobals g_Client;

// DAT_0067ecbc -- "+X"/"-X" (FUN_005621a0's second command-line loop); WinMain and the frame
// bracket (FUN_00424f30 / FUN_00425080) gate FUN_005b27c0 on it.
extern bool g_FpExceptionTrap;

// DAT_0067ecb4 -- the "WinDebug" root window: InitializeEngine stores
// FUN_0059db20("WinDebug", "WinDebug", 0, 0), the atexit teardown deletes its tree (FUN_0043d2a0
// inlined). No WinFactory in the exe registers the class "WinDebug", so the root is always null
// in retail.
struct CWin3D;
extern CWin3D* g_WinDebugRoot;

HWND CreateGameWindow(const char* className, DisplaySettings* display, const char* title);
// FUN_00424870 -- record the surface size/mode and restyle + resize the window for it.
void ApplyGameWindowLayout(HWND hwnd, bool fullscreen, unsigned width, unsigned height);

// RenderMgr.cpp state.
extern HWND g_RenderMgrWindow;          // DAT_006679f4 -- the game window (FUN_004246e0)
extern unsigned g_RenderSurfaceWidth;   // DAT_00610850 -- surface size last laid out (0x280)
extern unsigned g_RenderSurfaceHeight;  // DAT_00610854 -- (0x1e0)
extern bool g_RenderSurfaceFullscreen; // DAT_006679f0
extern bool g_RenderMgrShuttingDown;   // DAT_006679f9 -- FUN_004247c0 re-entry latch
extern float g_RenderGamma;             // DAT_00610858 -- .data 1.3f; "gamma_ramp" option + 1.0
extern int g_RenderDither;             // DAT_0061085c -- .data 1; "DitherControl" option >= 0.3
extern int g_RenderMipFilter;           // DAT_00610860 -- .data 1; "MipFilterControlCallback"
// DAT_00610864 -- .data 1. Cleared by FUN_004249c0 on entry and by FUN_00424c60 when a fullscreen
// surface is re-activated; set at the end of a successful FUN_004249c0; FUN_00425140 stores
// (SwapBuffers == 0) into it.
extern bool g_RenderPostCreate;
// DAT_006679f8 -- this frame's BeginScene succeeded. Written only by FUN_00424f30 (which returns
// it); FUN_00424cb0 reads it.
extern bool g_RenderFrameBegun;
// DAT_00610848 -- .data 0x35, never written: the FPU precision the renderer wants (0x35 = 53-bit,
// 0x18 = 24-bit). DAT_0061084c -- .data 0x18, the precision FUN_004249c0 found in the control word
// after create_buffers. FUN_00424f30 puts the found one in place for the frame,
// FUN_00425080 puts the wanted one back.
extern int g_FpuPrecisionWanted;
extern int g_FpuPrecisionFound;

// FUN_00424510 -- QI the pipeline for IGammaControl; with it, SetGammaEnable(fullscreen) and
// SetGammaFunction(7, g_RenderGamma, 0, 1.0f, 0). True when the function call succeeded.
bool RenderMgrApplyGamma();
// The apply slots (vtable slot 1) of the three RenderMgr.cpp perf options.
void ApplyGammaRampOption(float value);         // LAB_004244e0
void ApplyDitherControlOption(float value);     // LAB_00424630
void ApplyMipFilterControlOption(float value);  // LAB_004246d0

// FUN_004247c0 -- release the render device. With bRestoreWindowedMode (the fatal-error and
// crash paths) a fullscreen session is first switched back to a windowed surface.
void ShutdownRenderMgr(bool restoreWindowedMode);
// FUN_004249c0 -- create the device buffers for the render mode in the first 0x28 bytes of Mode;
// the pipeline writes the mode it actually got to Out (the options object at every retail call).
bool RenderMgrCreateBuffers(HWND hwnd, const DisplaySettings* mode, DisplaySettings* out);
// FUN_00424ce0 (cdecl) -- try Mode (its first 0x28 bytes); a windowed mode then retries Format
// 32/24/16, then the options object itself, then a 640x480 window. Callers: InitializeEngine
// (engine_init.cpp) and NN_Preferences::TryApplyVideoMode.
bool SetRenderModeWithFallback(HWND hwnd, const DisplaySettings* mode);
LRESULT CALLBACK ClientWndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);

// DAT_00615ba8 — WinMain only presents a frame while this is set. WM_ACTIVATEAPP
// clears it when a single-player session loses focus, unless run_when_inactive is on in a
// window.
bool ClientPresentAllowed();
// DAT_00610865 — latched by FUN_00424c60 on WM_ACTIVATEAPP.
bool ClientAppIsActive();
// Port-only: ClientAppIsActive, or true while an inactive windowed single-player game draws its
// frames for [Developer] run_when_inactive. The test of FUN_00424f30 (TryBeginFrame).
bool ClientAppDrawsFrames();
// FUN_00424cb0 -- DAT_00610865 && DAT_00610864 && DAT_006679f8. Caller: WndProc's SC_CLOSE.
bool RenderMgrFrameReady();
// Port-only: RenderMgrFrameReady with ClientAppDrawsFrames for DAT_00610865. Caller: the
// loading screen's Update (retail FUN_00578f70 calls FUN_00424cb0).
bool RenderMgrFrameReadyToDraw();
// DAT_0067ecc8 / DAT_0067ecc9 — WinMain arms the quit screen once InitializeEngine returns and
// replays a close that arrived earlier.
void ClientNoteEngineReady();
// FUN_00471f30(0) — raise NN_Exit (nn_exit.h NNExitOpen).
void RequestClientQuitDialog();

bool PumpMessages(int* exitCode); // FUN_005b0b60
void UpdateClientTiming();         // FUN_005b2360
void TickClientFrameTimer();       // FUN_0042d770 on its own
void SeedClientAccumulatedTime(double seconds); // FUN_005ab380 -> _DAT_0067ecd8
// The retail frame-timer accessors around FUN_0042d770 (0042d650..0042d6e0).
double GetClientFrameTimeCapped();      // FUN_0042d680 — 0.0 while paused
double GetClientFrameTimeRaw();         // FUN_0042d6a0 — 0.0 while paused
double GetClientElapsedTime();          // FUN_0042d660 — not pause-gated
unsigned GetClientFrameCount();         // FUN_0042d6e0
unsigned long GetClientFrameTimestampMs(); // FUN_0042d670
void PushClientTimingPause();           // FUN_0042d6c0
void PopClientTimingPause();            // FUN_0042d6d0
void SetClientServerTickPause(bool pause); // FUN_0042d6f0 — DAT_00667d54
bool ShouldSkipLocalServerTick();       // FUN_0042d740 — SP && DAT_00667d54 > 0
bool IsClientServerTickPaused();        // FUN_0042d730 — DAT_00667d54 > 0 (signed, no SP test)
void SetClientFpsCap(float fps);        // DAT_00610a0c
bool InitializeEngine(const ClientCommandLine* commandLine); // FUN_005b1300
void OpenSpewLog();               // FUN_005b2800
// FUN_005b27c0 — developer FPU-exception-trap toggle, "+X"/"-X"-gated (g_FpExceptionTrap).
// Retail calls this every frame (off in FUN_00424f30, on again in FUN_00425080), not just once at
// WinMain startup.
void SetFpuExceptionTrap(bool enable);
