// MPCritSec, a Win32 critical section created on first lock; lock and unlock do nothing in
// single player.
//
// The class is declared in MarshalBuffer.h.
//
// Retail: Common.dll, class MPCritSec.

#include "Common/MarshalBuffer.h"
#include "Common/CmnMisc.h" // g_SinglePlayer

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstring>

// ===========================================================================
// MPCritSec
// ===========================================================================

MPCritSec::MPCritSec()
    : m_Initialized(false)
{
    // FUN_06304750. Deviation: retail stores only the flag and leaves the section bytes
    // indeterminate until lock(); the port zeroes them.
    memset(&m_CriticalSection, 0, sizeof(m_CriticalSection));
}

MPCritSec::~MPCritSec()
{
    // FUN_06304760
    if (m_Initialized)
    {
        m_Initialized = false;
        DeleteCriticalSection(&m_CriticalSection);
    }
}

MPCritSec& MPCritSec::operator=(MPCritSec const& other)
{
    // FUN_06261d70: a copy of both members, no self-assignment test. See the header comment
    // for the aliasing caveat this reproduces.
    m_CriticalSection = other.m_CriticalSection;
    m_Initialized = other.m_Initialized;
    return *this;
}

void MPCritSec::Lock()
{
    // FUN_06304780: a no-op in single-player.
    if (g_SinglePlayer)
        return;
    if (!m_Initialized)
    {
        InitializeCriticalSection(&m_CriticalSection);
        m_Initialized = true;
    }
    EnterCriticalSection(&m_CriticalSection);
}

void MPCritSec::Unlock()
{
    // FUN_063047b0: no m_Initialized check.
    if (g_SinglePlayer)
        return;
    LeaveCriticalSection(&m_CriticalSection);
}
