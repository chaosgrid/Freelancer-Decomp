// Timing: Common.dll's clock functions (read_ticks, seconds, read, the global time) and the Delta
// helper.
//
// GetMachineSpeed measures the CPU's clock speed in Hz on first call and caches it. Free functions
// are __cdecl; the Delta methods are __thiscall. Defined in src/Common/Core/common_timing.cpp.
//
// Retail: Common.dll, CTiming.cpp.

#pragma once

#include "common_exports.h"

#include <cstddef>

// Timing -- retail CTiming.cpp, defined in common_timing.cpp.
// Free functions: __cdecl (MSVC mangle YA...). Delta methods: __thiscall (QAE...).

namespace Timing
{
    COMMON_API void __cdecl Init();  // retail: init
    COMMON_API long long __cdecl ReadTicks();  // retail: read_ticks
    COMMON_API double __cdecl Seconds(const long long& ticks);  // retail: seconds
    COMMON_API double __cdecl Read();  // retail: read
    COMMON_API void __cdecl UpdateGlobalTime(double dt);
    COMMON_API double __cdecl GetGlobalTime();

    // Common.dll.c Timing::GetMachineSpeed @ 0xa7f20. Lazily measures the CPU's
    // clock speed in Hz (RDTSC-based) on first call and caches it in a signed
    // global (retail sentinel: negative == not yet measured); every later call
    // just returns the cached value truncated to int.
    COMMON_API int __cdecl GetMachineSpeed();

    // POD-like frame timer. No vtable. sizeof 0x28 (MSVC pack 8).
    // Layout from Timing::Delta::Delta @ Common.dll RVA 0xa84f0.
    struct COMMON_API Delta
    {
    public:
        // User-declared so that no implicit move members are generated and exported:
        // VC6 had none, and retail exports exactly the copy assignment.
        Delta& operator=(Delta const&) = default;

        Delta();

        void Init();  // retail: init
        void Start();  // retail: start
        void Stop();  // retail: stop
        void swap();
        double CalcDt();  // retail: calc_dt
        double ReadDt();  // retail: read_dt

        double m_Dt;                      // +0x00  last calc_dt / read_dt
        long long m_StartTicks;           // +0x08  QPC start
        long long m_StopTicks;            // +0x10  QPC stop
        unsigned long m_StartTickCount;   // +0x18  GetTickCount start
        unsigned long m_StopTickCount;    // +0x1c  GetTickCount stop
        bool m_Started;                  // +0x20
        bool m_Stopped;                  // +0x21
    };
}

static_assert(offsetof(Timing::Delta, m_Dt) == 0x00, "Timing::Delta.Dt");
static_assert(offsetof(Timing::Delta, m_StartTicks) == 0x08, "Timing::Delta.StartTicks");
static_assert(offsetof(Timing::Delta, m_StopTicks) == 0x10, "Timing::Delta.StopTicks");
static_assert(offsetof(Timing::Delta, m_StartTickCount) == 0x18, "Timing::Delta.StartTickCount");
static_assert(offsetof(Timing::Delta, m_StopTickCount) == 0x1c, "Timing::Delta.StopTickCount");
static_assert(offsetof(Timing::Delta, m_Started) == 0x20, "Timing::Delta.bStarted");
static_assert(offsetof(Timing::Delta, m_Stopped) == 0x21, "Timing::Delta.bStopped");
static_assert(sizeof(Timing::Delta) == 0x28, "Timing::Delta size (MSVC pack 8)");
