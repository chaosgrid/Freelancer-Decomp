// The render manager's state and calls: the game window and its layout, the surface size and
// mode, the device buffers and their shutdown, the gamma, dither and mip-filter options, the window
// procedure, and the activation and frame-ready tests WinMain and the render frame share.
//
// The definitions are in window.cpp and EngineInit.cpp.
//
// Retail: freelancer.exe, Client\cmn\RenderMgr.cpp and the WinMain window flags beside it.

#pragma once

#include <windows.h>

struct DisplaySettings; // Core/globals.h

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
// (EngineInit.cpp) and NN_Preferences::TryApplyVideoMode.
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
// FUN_00471f30(0) — raise NN_Exit (NNExit.h NNExitOpen).
void RequestClientQuitDialog();
