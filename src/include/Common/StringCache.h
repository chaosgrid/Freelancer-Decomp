// The string cache and number parser of the INI code, and the loading-screen hook.
//
// Retail: Common.dll.

#pragma once

COMMON_API char const* __cdecl StringIndex(char const* text, unsigned int index);
COMMON_API double __cdecl ParseNumber(char const* text);
// 0x06333ca0. Returns a pointer into Common's static StringCache pool: never null,
// never freed or moved (null / "" -> the shared empty string; bTemporary == false interns
// case-insensitively, so equal names share one pointer).
COMMON_API char* __cdecl StringAlloc(char const* text, bool temporary);
// Port-only; the original has no such function. Names the client (RemoteClient's connection
// id, 1..128; 0 = none) whose packet the calling thread is handling, so that the one line the
// port adds to StringAlloc's overflow error, the first time the pool is full, says how many
// bytes the game's own data and each client put into the pool.
COMMON_API void __cdecl StringCacheSetSource(unsigned int clientID);

// 0x0631bee0, ?ValueNum@@YANPBDI@Z. Field Index of a comma-separated value,
// run through the CRT atof -- NOT through ParseNumber, so no 0x / base-N / char-literal
// handling here.
COMMON_API double __cdecl ValueNum(char const* text, unsigned int index);

// 0x06333c70, ?StringShutdown@@YAXXZ. Retail tears down the StringCache pool.
COMMON_API void __cdecl StringShutdown();

// Retail ILoadingScreen (PAVILoadingScreen). Slot 0 = thiscall, no extra args
// (.text:06311430 JMP [vtable+0]). Both retail implementers have exactly two slots
// (FLServer.exe vtable .rdata:0041d030, Freelancer.exe .rdata:005e448c), so slot 1 belongs to
// the interface. Its name is unrecoverable: no symbol names it and no retail module calls it
// through the vtable (Common's only reader of the registered pointer, DAT_063fd2a4, is the
// slot-0 call; Freelancer.exe runs the same body non-virtually as FUN_00579290).
class ILoadingScreen
{
public:
    virtual void Refresh() = 0;
    virtual void Start() = 0;   // +0x04
};

COMMON_API void __cdecl RegisterLoadingScreen(ILoadingScreen* screen);
COMMON_API void __cdecl RefreshLoadingProgress();
