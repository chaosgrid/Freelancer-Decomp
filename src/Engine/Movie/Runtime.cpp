// The C runtime that movie.dll links statically: the entry points the rest of the module calls
// instead of the system CRT (declared in Runtime.h) and DllMain. The runtime itself is in
// RuntimeLocks.cpp, RuntimeLocale.cpp, Sbh.cpp, OldSbh.cpp, Heap.cpp, RuntimeExit.cpp and
// RuntimeSignals.cpp, with the shared declarations in RuntimeInternal.h.
//
// Retail: movie.dll, the statically linked C runtime.

#include "Runtime.h"
#include "RuntimeInternal.h"

#include <stdexcept>

// operator delete -> free.
// Retail: 0x06acf3d0
void __cdecl MovieOperatorDelete(void* block)
{
    MovieHeapFree(block);
}

// Operator new -> __nh_malloc(size, 1).
// Retail: 0x06acf3db
void* __cdecl MovieOperatorNew(unsigned int size)
{
    return MovieNhMalloc(size, 1);
}

// Throw of length_error("string too long"). No in-DLL typed catch.
// Retail: 0x06ad970e
void __cdecl MovieThrowStringTooLong()
{
    throw std::length_error("string too long");
}

// __amsg_exit(0x19); does not return.
// Retail: 0x06acf7ef
void __cdecl MovieAbortRuntime()
{
    MovieAmsgExit(0x19);
}

// PROCESS_ATTACH calls MovieInitThreadData; a zero result calls MovieHeapShutdown and returns 0.
// Retail: 0x06acfda2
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
