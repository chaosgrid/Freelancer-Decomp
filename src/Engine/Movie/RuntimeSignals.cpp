// The runtime's per-thread data, raise and the signal table, terminate, and the unhandled
// exception filter with its .CRT$XID initialiser.
//
// Retail: movie.dll, the statically linked C runtime.

#include "RuntimeInternal.h"

#include <stddef.h>
#include <float.h>
#include <signal.h>

LPTOP_LEVEL_EXCEPTION_FILTER g_MovieSavedFilter = nullptr;

// Variables local to this file.
namespace
{
    DWORD g_MovieTlsIndex = 0xFFFFFFFF;
} // namespace

// Retail size 0xc.
struct MovieXcptAct
{
    uint32_t code;
    uint32_t signal;
    uint32_t handler;
};

// Variables local to this file.
namespace
{
    // DAT_06adfc80. Ten records, then the separate counts at 06adfcf8 / 06adfcfc / 06adfd04.
    MovieXcptAct g_MovieXcptAct[0x0A] = {
        {0xC0000005, 0x0Bu, 0},
        {0xC000001D, 0x04u, 0},
        {0xC0000096, 0x04u, 0},
        {0xC000008D, 0x08u, 0},
        {0xC000008E, 0x08u, 0},
        {0xC000008F, 0x08u, 0},
        {0xC0000090, 0x08u, 0},
        {0xC0000091, 0x08u, 0},
        {0xC0000092, 0x08u, 0},
        {0xC0000093, 0x08u, 0},
    };
    int g_MovieFpeFirst = 3;
    int g_MovieFpeSpan = 7;
    int g_MovieXcptCount = 0x0A;
    void (__cdecl* g_MovieSigInt)(int) = nullptr;
    void (__cdecl* g_MovieSigBreak)(int) = nullptr;
    void (__cdecl* g_MovieSigAbrt)(int) = nullptr;
    void (__cdecl* g_MovieSigTerm)(int) = nullptr;
} // namespace

// The 0x74-byte per-thread block FUN_06ad1381 allocates: the VC6 CRT _tiddata. Only the
// members this module touches are named.
struct MovieThreadData
{
    uint32_t threadID;              // +0x00 _tid: GetCurrentThreadId
    uint32_t threadHandle;          // +0x04 _thandle: ORed with 0xFFFFFFFF on creation
    int errnoValue;                      // +0x08 _terrno (FUN_06ad24de)
    uint8_t Pad_0x0C[0x8];
    uint32_t holdRand;              // +0x14 _holdrand: 1 on creation (FUN_06ad136e)
    uint8_t Pad_0x18[0x38];
    MovieXcptAct* xcptActTab;      // +0x50 _pxcptacttab: g_MovieXcptAct (FUN_06ad136e), searched by _raise
    int xcptInfoPtrs;               // +0x54 _tpxcptinfoptrs: cleared and restored around a SIGILL/SIGFPE/SIGSEGV handler
    int fpeCode;                    // +0x58 _tfpecode: _raise(SIGFPE) sets 0x8C and passes it to the handler
    uint8_t Pad_0x5C[0x4];
    void (__cdecl* terminate)();    // +0x60 _terminate: called by FUN_06ad089c when set
    uint8_t Pad_0x64[0x10];
};

// Helpers local to this file.
namespace
{
    // FUN_06ad136e. The new per-thread block points at the exception-action table.
    void MovieInitPtd(MovieThreadData* ptd)
    {
        ptd->xcptActTab = g_MovieXcptAct;
        ptd->holdRand = 1;
    }

    // FUN_06ad1381. TlsGetValue of DAT_06add570. A miss allocates 0x74 bytes and stores the thread id.
    MovieThreadData* MovieGetPtd()
    {
        DWORD saved = GetLastError();
        MovieThreadData* ptd = (MovieThreadData*)TlsGetValue(g_MovieTlsIndex);
        if (ptd == nullptr)
        {
            ptd = (MovieThreadData*)MovieCrtCalloc(1, sizeof(MovieThreadData));
            if (ptd == nullptr || TlsSetValue(g_MovieTlsIndex, ptd) == 0)
            {
                MovieAmsgExit(0x10);
            }
            else
            {
                MovieInitPtd(ptd);
                ptd->threadHandle = ptd->threadHandle | 0xFFFFFFFF;
                ptd->threadID = GetCurrentThreadId();
            }
        }
        SetLastError(saved);
        return ptd;
    }
} // namespace

// FUN_06ad12fc. TlsAlloc, then the first per-thread block. 0 if either step fails.
int MovieInitThreadData()
{
    MovieInitStaticLocks();
    DWORD index = TlsAlloc();
    g_MovieTlsIndex = index;
    if (index == 0xFFFFFFFF)
    {
        return 0;
    }
    MovieThreadData* ptd = (MovieThreadData*)MovieCrtCalloc(1, sizeof(MovieThreadData));
    if (ptd == nullptr)
    {
        return 0;
    }
    if (TlsSetValue(g_MovieTlsIndex, ptd) == 0)
    {
        return 0;
    }
    MovieInitPtd(ptd);
    ptd->threadHandle = ptd->threadHandle | 0xFFFFFFFF;
    ptd->threadID = GetCurrentThreadId();
    return 1;
}

// FUN_06ad24de. errno lives at ptd + 8.
int* MovieErrnoSlot()
{
    return &MovieGetPtd()->errnoValue;
}

// Helpers local to this file.
namespace
{
    // FUN_06ad79e5. 12-byte records; the signal number is at +4. A miss is 0.
    MovieXcptAct* MovieFindXcpt(int signal, MovieXcptAct* table)
    {
        int count = g_MovieXcptCount;
        MovieXcptAct* end = table + count;
        MovieXcptAct* at = table;
        if (table->signal != (uint32_t)signal)
        {
            for (;;)
            {
                at = at + 1;
                if (at >= end)
                {
                    break;
                }
                if (at->signal == (uint32_t)signal)
                {
                    break;
                }
            }
        }
        if (at < end && at->signal == (uint32_t)signal)
        {
            return at;
        }
        return nullptr;
    }

    // FUN_06ad7863. _raise. 0x16 reads DAT_06ae1118. 0 is SIG_DFL and calls __exit(3). 1 is SIG_IGN.
    int MovieRaise(int signal)
    {
        void (__cdecl* handler)(int) = nullptr;
        void (__cdecl** slot)(int) = nullptr;
        int locked = 0;
        MovieThreadData* ptd = nullptr;
        int sel = signal - SIGINT;
        if (sel == 0)
        {
            handler = g_MovieSigInt;
            slot = &g_MovieSigInt;
        }
        else
        {
            sel = signal - SIGILL;
            if (sel == 0 || signal == SIGFPE || signal == SIGSEGV)
            {
                ptd = MovieGetPtd();
                MovieXcptAct* found = MovieFindXcpt(signal, ptd->xcptActTab);
                slot = (void (__cdecl**)(int))&found->handler;
                handler = *slot;
            }
            else if (signal == SIGTERM)
            {
                handler = g_MovieSigTerm;
                slot = &g_MovieSigTerm;
            }
            else if (signal == SIGBREAK)
            {
                handler = g_MovieSigBreak;
                slot = &g_MovieSigBreak;
            }
            else if (signal == SIGABRT)
            {
                handler = g_MovieSigAbrt;
                slot = &g_MovieSigAbrt;
            }
            else
            {
                return -1;
            }
        }
        if (signal != SIGILL && signal != SIGFPE && signal != SIGSEGV)
        {
            locked = 1;
            MovieLock(1);
        }
        if (handler == SIG_IGN)
        {
            if (locked != 0)
            {
                MovieUnlock(1);
            }
            return 0;
        }
        if (handler == SIG_DFL)
        {
            if (locked != 0)
            {
                MovieUnlock(1);
            }
            MovieExit(3);
            return 0;
        }
        int savedXcptInfoPtrs = 0;
        int savedFpeCode = 0;
        int clearSlot = 1;
        if (signal == SIGILL || signal == SIGFPE || signal == SIGSEGV)
        {
            savedXcptInfoPtrs = ptd->xcptInfoPtrs;
            ptd->xcptInfoPtrs = 0;
            if (signal == SIGFPE)
            {
                savedFpeCode = ptd->fpeCode;
                ptd->fpeCode = _FPE_EXPLICITGEN;
                int offset = g_MovieFpeFirst * 12;
                int index = g_MovieFpeFirst;
                int limit = g_MovieFpeFirst + g_MovieFpeSpan;
                if (index < limit)
                {
                    uint8_t* table = (uint8_t*)ptd->xcptActTab;
                    do
                    {
                        offset = offset + 0xC;
                        *(uint32_t*)(table + offset - 4) = 0;
                        index = index + 1;
                        limit = g_MovieFpeFirst + g_MovieFpeSpan;
                    } while (index < limit);
                }
                clearSlot = 0;
            }
        }
        if (clearSlot != 0)
        {
            *slot = nullptr;
        }
        if (locked != 0)
        {
            MovieUnlock(1);
        }
        if (signal == SIGFPE)
        {
            typedef void (__cdecl* MovieFpeHandler)(int, int);
            MovieFpeHandler fpe = (MovieFpeHandler)handler;
            fpe(SIGFPE, ptd->fpeCode);
        }
        else
        {
            handler(signal);
        }
        if (signal == SIGFPE || signal == SIGSEGV || signal == SIGILL)
        {
            ptd->xcptInfoPtrs = savedXcptInfoPtrs;
            if (signal == SIGFPE)
            {
                ptd->fpeCode = savedFpeCode;
            }
        }
        return 0;
    }

    // FUN_06ad089c. SEH frame whose filter always handles; the level-0 handler
    // jumps to FUN_06ad52a5.
    void MovieCppTerminate()
    {
        __try
        {
            MovieThreadData* ptd = MovieGetPtd();
            if (ptd->terminate != nullptr)
            {
                __try
                {
                    ptd = MovieGetPtd();
                    void (__cdecl* hook)() = ptd->terminate;
                    hook();
                }
                __except (1)
                {
                }
            }
        }
        __finally
        {
            MovieRuntimeError(0x0A);
            MovieRaise(0x16);
            MovieExit(3);
        }
    }

    // FUN_06ad5373. 1 when IsBadCodePtr says the pointer is code.
    int MovieFilterIsCode(void* pointer)
    {
        if (IsBadCodePtr((FARPROC)pointer) != 0)
        {
            return 0;
        }
        return 1;
    }

    // FUN_06ad52d7. C++ exception 0xE06D7363 / 0x19930520 jumps to 06ad089c.
    LONG WINAPI MovieUnhandledFilter(EXCEPTION_POINTERS* pointers)
    {
        EXCEPTION_RECORD* record = pointers->ExceptionRecord;
        if (record->ExceptionCode == 0xE06D7363
            && record->NumberParameters == 3
            && record->ExceptionInformation[0] == 0x19930520)
        {
            MovieCppTerminate();
            return 0;
        }
        if (g_MovieSavedFilter != nullptr && MovieFilterIsCode((void*)g_MovieSavedFilter) != 0)
        {
            return g_MovieSavedFilter(pointers);
        }
        return 0;
    }

    // LAB_06ad531d. Install the filter and keep whatever was there before.
    // .CRT$XI initializers are int(*)() and a nonzero return aborts DLL load.
    int __cdecl MovieInstallExceptionFilter()
    {
        g_MovieSavedFilter = SetUnhandledExceptionFilter(MovieUnhandledFilter);
        return 0;
    }
} // namespace

#pragma section(".CRT$XID", long, read)
extern "C" __declspec(allocate(".CRT$XID")) int (__cdecl* g_MovieFilterCrtInit)() = MovieInstallExceptionFilter;
#pragma comment(linker, "/include:_g_MovieFilterCrtInit")
