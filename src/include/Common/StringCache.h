// The string cache and number parser of the INI code, and the loading-screen hook.
//
// Retail: Common.dll.

#pragma once

COMMON_API char const* __cdecl StringIndex(char const* text, unsigned int index);
COMMON_API double __cdecl ParseNumber(char const* text);
// Returns a pointer into Common's static StringCache pool: never null,
// never freed or moved (null / "" -> the shared empty string; temporary == false interns
// case-insensitively, so equal names share one pointer).
COMMON_API char* __cdecl StringAlloc(char const* text, bool temporary);
// Port-only; the original has no such function. Names the client (RemoteClient's connection
// id, 1..128; 0 = none) whose packet the calling thread is handling, so that the one line the
// port adds to StringAlloc's overflow error, the first time the pool is full, says how many
// bytes the game's own data and each client put into the pool.
COMMON_API void __cdecl StringCacheSetSource(unsigned int clientID);

// Field index of a comma-separated value, run through the CRT atof rather than ParseNumber,
// so no 0x / base-N / char-literal handling here.
COMMON_API double __cdecl ValueNum(char const* text, unsigned int index);

// Drops the StringCache intern index; the pool stays.
COMMON_API void __cdecl StringShutdown();

// The loading screen RegisterLoadingScreen stores; RefreshLoadingProgress calls Refresh. Both
// implementers (FLServer.exe, Freelancer.exe) have exactly two virtual functions, so Start
// belongs to the interface. Its original name is not known: nothing calls it through the
// interface (Freelancer.exe runs the same body directly).
class ILoadingScreen
{
public:
    virtual void Refresh() = 0;
    virtual void Start() = 0;
};

COMMON_API void __cdecl RegisterLoadingScreen(ILoadingScreen* screen);
COMMON_API void __cdecl RefreshLoadingProgress();
