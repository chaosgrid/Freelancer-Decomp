// The public surface of movie.dll, the startup-movie player: the exported MediaPlayer namespace.
//
// Declared once here. freelancer.exe links the import library and calls SetApproach, Startup,
// PlayMovie, UpdateMovie, StopMovie and Shutdown directly; FreeMovie is exported but not called
// by the executable. movie.dll's own state variables are in src/Engine/Movie/MediaPlayer.h.
//
// Retail: movie.dll, namespace MediaPlayer.

#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#if defined(MOVIE_EXPORTS)
#define MOVIE_API __declspec(dllexport)
#else
#define MOVIE_API __declspec(dllimport)
#endif

namespace MediaPlayer
{
    // Inside the namespace so that the decorated name of SetApproach matches retail.
    enum Approach
    {
        APPROACH_STANDARD = 0, // the DirectShow player
        APPROACH_MCI = 2,      // the MCI player (CApproach2Player)
    };

    MOVIE_API void __cdecl Startup();
    MOVIE_API bool __cdecl UpdateMovie();
    MOVIE_API void __cdecl StopMovie();
    MOVIE_API long __cdecl PlayMovie(HWND hwnd, bool fullscreen, const char* path);
    MOVIE_API void __cdecl FreeMovie();
    MOVIE_API void __cdecl Shutdown();
    MOVIE_API void __cdecl SetApproach(Approach approach);
}
