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

struct MovieXcptAct
{
    uint32_t Code;
    uint32_t Signal;
    uint32_t Handler;
};

// Variables local to this file.
namespace
{
    // The exception-action table: ten records, then the first FPE record, the FPE record count
    // and the record count.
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

// The per-thread block MovieGetPtd allocates: the VC6 CRT _tiddata. Only the members this
// module touches are named.
struct MovieThreadData
{
    uint32_t ThreadID;              // _tid: GetCurrentThreadId
    uint32_t ThreadHandle;          // _thandle: ORed with 0xFFFFFFFF on creation
    int ErrnoValue;                      // _terrno (MovieErrnoSlot)
    uint8_t Pad_0x0C[0x8];
    uint32_t HoldRand;              // _holdrand: 1 on creation (MovieInitPtd)
    uint8_t Pad_0x18[0x38];
    MovieXcptAct* XcptActTab;      // _pxcptacttab: g_MovieXcptAct (MovieInitPtd), searched by MovieRaise
    int XcptInfoPtrs;               // _tpxcptinfoptrs: cleared and restored around a SIGILL/SIGFPE/SIGSEGV handler
    int FpeCode;                    // _tfpecode: MovieRaise(SIGFPE) sets 0x8C and passes it to the handler
    uint8_t Pad_0x5C[0x4];
    void (__cdecl* Terminate)();    // _terminate: called by MovieCppTerminate when set
    uint8_t Pad_0x64[0x10];
};

// Helpers local to this file.
namespace
{
    // The new per-thread block points at the exception-action table.
    // Retail: 0x06ad136e
    void MovieInitPtd(MovieThreadData* ptd)
    {
        ptd->XcptActTab = g_MovieXcptAct;
        ptd->HoldRand = 1;
    }

    // TlsGetValue of g_MovieTlsIndex. A miss allocates a new block and stores the thread id.
    // Retail: 0x06ad1381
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
                ptd->ThreadHandle = ptd->ThreadHandle | 0xFFFFFFFF;
                ptd->ThreadID = GetCurrentThreadId();
            }
        }
        SetLastError(saved);
        return ptd;
    }
} // namespace

// TlsAlloc, then the first per-thread block. 0 if either step fails.
// Retail: 0x06ad12fc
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
    ptd->ThreadHandle = ptd->ThreadHandle | 0xFFFFFFFF;
    ptd->ThreadID = GetCurrentThreadId();
    return 1;
}

// The errno of the calling thread's block.
// Retail: 0x06ad24de
int* MovieErrnoSlot()
{
    return &MovieGetPtd()->ErrnoValue;
}

// Helpers local to this file.
namespace
{
    // The first record of the signal; a miss is null.
    // Retail: 0x06ad79e5
    MovieXcptAct* MovieFindXcpt(int signal, MovieXcptAct* table)
    {
        int count = g_MovieXcptCount;
        MovieXcptAct* end = table + count;
        MovieXcptAct* at = table;
        if (table->Signal != (uint32_t)signal)
        {
            for (;;)
            {
                at = at + 1;
                if (at >= end)
                {
                    break;
                }
                if (at->Signal == (uint32_t)signal)
                {
                    break;
                }
            }
        }
        if (at < end && at->Signal == (uint32_t)signal)
        {
            return at;
        }
        return nullptr;
    }

    // _raise. SIGABRT reads g_MovieSigAbrt. SIG_DFL calls MovieExit(3); SIG_IGN returns 0.
    // Retail: 0x06ad7863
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
                MovieXcptAct* found = MovieFindXcpt(signal, ptd->XcptActTab);
                slot = (void (__cdecl**)(int))&found->Handler;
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
            savedXcptInfoPtrs = ptd->XcptInfoPtrs;
            ptd->XcptInfoPtrs = 0;
            if (signal == SIGFPE)
            {
                savedFpeCode = ptd->FpeCode;
                ptd->FpeCode = _FPE_EXPLICITGEN;
                int offset = g_MovieFpeFirst * 12;
                int index = g_MovieFpeFirst;
                int limit = g_MovieFpeFirst + g_MovieFpeSpan;
                if (index < limit)
                {
                    uint8_t* table = (uint8_t*)ptd->XcptActTab;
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
            fpe(SIGFPE, ptd->FpeCode);
        }
        else
        {
            handler(signal);
        }
        if (signal == SIGFPE || signal == SIGSEGV || signal == SIGILL)
        {
            ptd->XcptInfoPtrs = savedXcptInfoPtrs;
            if (signal == SIGFPE)
            {
                ptd->FpeCode = savedFpeCode;
            }
        }
        return 0;
    }

    // Calls the thread's terminate hook under a filter that always handles, then reports
    // abnormal termination, raises SIGABRT and exits.
    // Retail: 0x06ad089c
    void MovieCppTerminate()
    {
        __try
        {
            MovieThreadData* ptd = MovieGetPtd();
            if (ptd->Terminate != nullptr)
            {
                __try
                {
                    ptd = MovieGetPtd();
                    void (__cdecl* hook)() = ptd->Terminate;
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

    // 1 when IsBadCodePtr says the pointer is code.
    // Retail: 0x06ad5373
    int MovieFilterIsCode(void* pointer)
    {
        if (IsBadCodePtr((FARPROC)pointer) != 0)
        {
            return 0;
        }
        return 1;
    }

    // A C++ exception (0xE06D7363, magic 0x19930520) goes to MovieCppTerminate; anything else
    // goes to the saved filter when it is code.
    // Retail: 0x06ad52d7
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

    // Install the filter and keep whatever was there before.
    // .CRT$XI initializers are int(*)() and a nonzero return aborts DLL load.
    // Retail: 0x06ad531d
    int __cdecl MovieInstallExceptionFilter()
    {
        g_MovieSavedFilter = SetUnhandledExceptionFilter(MovieUnhandledFilter);
        return 0;
    }
} // namespace

#pragma section(".CRT$XID", long, read)
extern "C" __declspec(allocate(".CRT$XID")) int (__cdecl* g_MovieFilterCrtInit)() = MovieInstallExceptionFilter;
#pragma comment(linker, "/include:_g_MovieFilterCrtInit")
