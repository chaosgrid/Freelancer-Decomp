// The runtime's locks: the static lock table, the four locks created at start-up and the
// ones created on first use.
//
// Retail: movie.dll, the statically linked C runtime.

#include "RuntimeInternal.h"

// Helpers local to this file.
namespace
{
    const int MOVIE_LOCK_COUNT = 0x30;
    CRITICAL_SECTION* g_MovieLockTable[MOVIE_LOCK_COUNT];
    CRITICAL_SECTION g_MovieLockIo;
    CRITICAL_SECTION g_MovieLockHeap;
    CRITICAL_SECTION g_MovieLockOnexit;
    CRITICAL_SECTION g_MovieLockAlloc;
    int g_MovieLocksReady = 0;
} // namespace

// FUN_06ad22e5. InitializeCriticalSection on the four static lock objects.
// Table 06add57c..06add63c. Slots: 1, 9, 0xD, 0x11.
void MovieInitStaticLocks()
{
    if (g_MovieLocksReady != 0)
    {
        return;
    }
    g_MovieLockTable[1] = &g_MovieLockIo;
    g_MovieLockTable[9] = &g_MovieLockHeap;
    g_MovieLockTable[0x0D] = &g_MovieLockOnexit;
    g_MovieLockTable[0x11] = &g_MovieLockAlloc;
    InitializeCriticalSection(g_MovieLockTable[0x11]);
    InitializeCriticalSection(g_MovieLockTable[0x0D]);
    InitializeCriticalSection(g_MovieLockTable[9]);
    InitializeCriticalSection(g_MovieLockTable[1]);
    g_MovieLocksReady = 1;
}

// FUN_06ad23db. LeaveCriticalSection(table[index]).
void MovieUnlock(int index)
{
    LeaveCriticalSection(g_MovieLockTable[index]);
}

// FUN_06ad237a. Create the CRITICAL_SECTION on first use, then enter it.
void MovieLock(int index)
{
    CRITICAL_SECTION** slot = &g_MovieLockTable[index];
    if (*slot == nullptr)
    {
        CRITICAL_SECTION* created = (CRITICAL_SECTION*)MovieNhMalloc(sizeof(CRITICAL_SECTION), 0);
        if (created == nullptr)
        {
            MovieAmsgExit(0x11);
        }
        MovieLock(0x11);
        if (*slot == nullptr)
        {
            InitializeCriticalSection(created);
            *slot = created;
        }
        else
        {
            MovieHeapFree(created);
        }
        MovieUnlock(0x11);
    }
    EnterCriticalSection(*slot);
}

// FUN_06ad157a. _lock(0xD).
void MovieLockOnexit()
{
    MovieLock(0x0D);
}

// FUN_06ad1583. _unlock(0xD).
void MovieUnlockOnexit()
{
    MovieUnlock(0x0D);
}
