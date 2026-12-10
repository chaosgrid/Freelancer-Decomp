// Timing: Common.dll's clock functions (ReadTicks, Seconds, Read, the global time) and the Delta
// helper.
//
// GetMachineSpeed measures the CPU's clock speed in MHz on first call and caches it. Defined in
// src/Game/Common/Core/Timing.cpp.
//
// Retail: Common.dll, Common\CTiming.cpp.

#pragma once

#include "Exports.h"

#include <cstddef>

namespace Timing
{
    COMMON_API void __cdecl Init();  // retail: init
    COMMON_API long long __cdecl ReadTicks();  // retail: read_ticks
    COMMON_API double __cdecl Seconds(const long long& ticks);  // retail: seconds
    COMMON_API double __cdecl Read();  // retail: read
    COMMON_API void __cdecl UpdateGlobalTime(double dt);
    COMMON_API double __cdecl GetGlobalTime();

    // Lazily measures the CPU's clock speed in whole MHz (RDTSC-based) on first call and
    // caches it in a signed global (negative == not yet measured); every later call just
    // returns the cached value.
    COMMON_API int __cdecl GetMachineSpeed();

    // POD-like frame timer. No vtable.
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

    private:
        // Start: reads both clocks and marks the timer started, not stopped.
        void CaptureStart();
        // Stop: reads both clocks and marks the timer stopped.
        void CaptureStop();
        // CalcDt / ReadDt: QPC seconds, or the tick count when the two disagree by over 50 ms.
        double CalculateDeltaSeconds();

        double m_Dt;                     // last CalcDt / ReadDt
        long long m_StartTicks;           // QPC start
        long long m_StopTicks;            // QPC stop
        unsigned long m_StartTickCount;   // GetTickCount start
        unsigned long m_StopTickCount;    // GetTickCount stop
        bool m_Started;
        bool m_Stopped;
    };
}
