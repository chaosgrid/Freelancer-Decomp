// The C runtime that movie.dll links statically: the entry points the rest of the module calls
// instead of the system CRT (declared in Runtime.h) and DllMain. The runtime itself is in
// RuntimeLocks.cpp, RuntimeLocale.cpp, Sbh.cpp, OldSbh.cpp, Heap.cpp, RuntimeExit.cpp and
// RuntimeSignals.cpp, with the shared declarations in RuntimeInternal.h.
//
// Retail: movie.dll, the statically linked C runtime.

#include "Runtime.h"
#include "RuntimeInternal.h"

#include <stdexcept>

// FUN_06acf3d0. operator delete -> free (FUN_06ad07b3).
void __cdecl MovieOperatorDelete(void* block)
{
    MovieHeapFree(block);
}

// 0x06acf3db. operator new -> __nh_malloc(size, 1).
void* __cdecl MovieOperatorNew(unsigned int size)
{
    return MovieNhMalloc(size, 1);
}

// FUN_06ad970e. Throw of length_error("string too long"). No in-DLL typed catch.
void __cdecl MovieThrowStringTooLong()
{
    throw std::length_error("string too long");
}

// FUN_06acf876. Registers through FUN_06acf7f8; 0 on success, -1 on failure.
int __cdecl MovieRegisterAtexit(void (__cdecl* callback)())
{
    void (__cdecl* stored)() = MovieOnexitRegister(callback);
    return (stored != nullptr) - 1;
}

// LAB_06acf7ef. __amsg_exit(0x19); does not return.
void __cdecl MovieAbortRuntime()
{
    MovieAmsgExit(0x19);
}

// FUN_06acfda2. PROCESS_ATTACH calls FUN_06ad12fc. A zero result calls FUN_06ad2d0a and returns 0.
BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID Reserved)
{
    (void)module;
    (void)Reserved;
    if (reason == DLL_PROCESS_ATTACH)
    {
        if (MovieInitThreadData() == 0)
        {
            MovieHeapShutdown();
            return FALSE;
        }
    }
    return TRUE;
}
