// The render manager's state and calls: the game window and its layout, the surface size and
// mode, the device buffers and their shutdown, the gamma, dither and mip-filter options, the window
// procedure, the activation and frame-ready tests WinMain and the render frame share, and the
// render frame bracket.
//
// The definitions are in RenderMgr.cpp; the window procedure, ClientPresentAllowed,
// ClientAppIsActive, ClientAppDrawsFrames, ClientNoteEngineReady and RequestClientQuitDialog are
// in Window.cpp.
//
// Retail: freelancer.exe, Client\cmn\RenderMgr.cpp and the WinMain window flags beside it.

#pragma once

#include <windows.h>

struct DisplaySettings; // Core/Globals.h
struct RenderMode;      // Render/RenderMode.h

// The game window's style when it runs in a window: a title bar with the system menu and the
// minimize box, children clipped.
enum : DWORD
{
    GAME_WINDOWED_STYLE = WS_CLIPCHILDREN | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
};

HWND CreateGameWindow(const char* className, DisplaySettings* display, const char* title);
// Record the surface size/mode and restyle + resize the window for it.
void ApplyGameWindowLayout(HWND hwnd, bool fullscreen, unsigned width, unsigned height);

// RenderMgr.cpp state.
extern HWND g_RenderMgrWindow;          // the game window (CreateGameWindow)
extern unsigned g_RenderSurfaceWidth;   // surface size last laid out (starts 640x480)
extern unsigned g_RenderSurfaceHeight;
extern bool g_RenderSurfaceFullscreen;
extern bool g_RenderMgrShuttingDown;   // ShutdownRenderMgr's re-entry latch
extern float g_RenderGamma;             // starts 1.3f; "gamma_ramp" option + 1.0
extern int g_RenderDither;             // starts 1; "DitherControl" option >= 0.3
extern int g_RenderMipFilter;           // starts 1; "MipFilterControlCallback"
// Starts true. Cleared by RenderMgrCreateBuffers on entry and by the activation latch when a
// fullscreen surface is re-activated; set at the end of a successful RenderMgrCreateBuffers;
// PresentClientRenderFrame stores (SwapBuffers == 0) into it.
extern bool g_RenderPostCreate;
// This frame's BeginScene succeeded. Written only by BeginClientRenderFrame (which returns it);
// RenderMgrFrameReady reads it.
extern bool g_RenderFrameBegun;
// g_FpuPrecisionWanted starts 0x35 and is never written: the FPU precision the renderer wants
// (0x35 = 53-bit, 0x18 = 24-bit). g_FpuPrecisionFound starts 0x18: the precision
// RenderMgrCreateBuffers found in the control word after CreateBuffers. BeginClientRenderFrame
// puts the found one in place for the frame, EndClientRenderScene puts the wanted one back.
extern int g_FpuPrecisionWanted;
extern int g_FpuPrecisionFound;

// QI the pipeline for IGammaControl; with it, SetGammaEnable(fullscreen) and
// SetGammaFunction(7, g_RenderGamma, 0, 1.0f, 0). True when the function call succeeded.
bool RenderMgrApplyGamma();
// The apply functions of the three RenderMgr.cpp perf options.
void ApplyGammaRampOption(float value);
void ApplyDitherControlOption(float value);
void ApplyMipFilterControlOption(float value);

// Start the DALib pipeline (Startup(nullptr) >= 0); false without one.
bool StartupRenderPipeline();
// Release the render device. With restoreWindowedMode (the fatal-error and
// crash paths) a fullscreen session is first switched back to a windowed surface.
void ShutdownRenderMgr(bool restoreWindowedMode);
// Create the device buffers for the render mode mode;
// the pipeline writes the mode it actually got to out (the options object at every call).
bool RenderMgrCreateBuffers(HWND hwnd, const RenderMode* mode, RenderMode* out);
// Try mode; a windowed mode then retries ColorBpp
// 32/24/16, then the options object itself, then a 640x480 window. Callers: InitializeEngine
// (EngineInit.cpp) and CNNPreferences::TryApplyVideoMode.
bool SetRenderModeWithFallback(HWND hwnd, const RenderMode* mode);
// InitializeEngine's first mode: a ladder of three sizes and formats
// from mode (or, without a size, from the adapter's video memory), each tried until one
// creates the buffers.
bool SelectInitialRenderMode(HWND hwnd, const RenderMode* mode, char fullscreen);
LRESULT CALLBACK ClientWndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);

// WinMain only presents a frame while this is set. WM_ACTIVATEAPP
// clears it when a single-player session loses focus, unless run_when_inactive is on in a
// window.
bool ClientPresentAllowed();
// The application is active; latched on WM_ACTIVATEAPP.
bool ClientAppIsActive();
// Port-only: ClientAppIsActive, or true while an inactive windowed single-player game draws its
// frames for [Developer] run_when_inactive. The test of BeginClientRenderFrame.
bool ClientAppDrawsFrames();
// ClientAppIsActive() && g_RenderPostCreate && g_RenderFrameBegun. Caller: WndProc's SC_CLOSE.
bool RenderMgrFrameReady();
// Port-only: RenderMgrFrameReady with ClientAppDrawsFrames for ClientAppIsActive. Caller: the
// loading screen's Update (the original calls RenderMgrFrameReady there).
bool RenderMgrFrameReadyToDraw();
// WinMain arms the quit screen once InitializeEngine returns and replays a close that arrived
// earlier.
void ClientNoteEngineReady();
// Raise NN_Exit (NNExit.h NNExitOpen).
void RequestClientQuitDialog();

// The render-frame bracket for the modal loops outside TickClientFrame (the NN dialogs' modal
// loops and WaitForServerResponse's multiplayer wait):
// BeginScene (with the device-recovery path); true when the frame began.
bool BeginClientRenderFrame();
// EndScene and present, back to back, as the modal loops and the menu frame issue them (only
// when BeginClientRenderFrame returned true).
void EndClientRenderFrame();

// The two halves on their own, for the space frame, which runs its own drawing and the
// camera-mode checks between them.
void EndClientRenderScene();
void PresentClientRenderFrame();
