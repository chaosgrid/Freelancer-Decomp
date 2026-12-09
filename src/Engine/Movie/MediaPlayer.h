// The module state the movie.dll exports share: the DirectShow interface pointers, the playing
// flag, the parent window and its original window procedure. The exports themselves (the
// MediaPlayer namespace) are declared in include/Movie/Movie.h; docs/re/movie.md describes the
// playback paths.
//
// Retail: movie.dll, namespace MediaPlayer.

#pragma once

#include "Movie/Movie.h"

struct CApproach2Player;
struct IGraphBuilder;
struct IMediaEventEx;
struct IMediaControl;
struct IBasicVideo;
struct IVideoWindow;
struct IUnknown;

// Global state variables (BSS)
extern MediaPlayer::Approach g_StateFlag; // DAT_06ae0930: the player PlayMovie uses; SetApproach stores APPROACH_STANDARD whatever it is given
extern CApproach2Player* g_PlayerObject;
extern IGraphBuilder* g_GraphBuilder;
extern IMediaEventEx* g_MediaEventEx;
extern IMediaControl* g_MediaControl;
extern IBasicVideo* g_BasicVideo;
extern IVideoWindow* g_VideoWindow;
extern int g_InitSuccess;         // DAT_06ae0954: initialization success flag
extern unsigned char g_Playing;   // DAT_06ae0955: playback active flag
extern HWND g_HwndParent;         // DAT_06ae094c: parent window handle
extern WNDPROC g_OriginalWndProc; // DAT_06ae0950: original WindowProc for subclassing
extern IUnknown* g_ServiceProvider;
extern HMODULE g_MovieModule;
