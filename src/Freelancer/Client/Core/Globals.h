// The client's shared state and the structures behind it: the options object (DisplaySettings),
// the command-line block, the client globals, the bounded string copy and the start-up calls
// of WinMain.
//
// The render manager state is in RenderMgr.h, the frame timer in FrameTimer.h. The definitions
// are in Window.cpp, RenderMgr.cpp, Config.cpp, EngineInit.cpp and Main.cpp.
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
    // +0x028 .. +0x140: the debug option table FUN_005792b0 reads (DAT_00679be8); written only
    // by the scatter loop at 0x005621c0. See GameOptions.h.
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
    IEnvironment* currentState; // DAT_0067ecac — the current client state (IEnvironment.h)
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

bool InitializeEngine(const ClientCommandLine* commandLine); // FUN_005b1300
void OpenSpewLog();               // FUN_005b2800
// FUN_005b27c0 — developer FPU-exception-trap toggle, "+X"/"-X"-gated (g_FpExceptionTrap).
// Retail calls this every frame (off in FUN_00424f30, on again in FUN_00425080), not just once at
// WinMain startup.
void SetFpuExceptionTrap(bool enable);
