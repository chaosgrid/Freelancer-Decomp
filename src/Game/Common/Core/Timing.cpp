// Timing: a performance-counter clock, the global game time, the Delta frame timer and the
// measured CPU speed.
//
// Delta takes QueryPerformanceCounter readings and falls back to GetTickCount when the two
// disagree by more than 50 ms. The declarations are in Timing.h.
//
// Retail: Common.dll, Common\CTiming.cpp (06307f20..063089d0).

#include "Common/Timing.h"
#include "DACOM/DACOM.h" // FDUMP

#include <cmath>
#include <cstddef>
#include <intrin.h>
#include <windows.h>

// Helpers local to this file.
namespace
{
    const char g_TimingSource[] = "E:\\FL\\Scratch\\Source\\Common\\CTiming.cpp";
    double g_TimingFrequency = 0.0;
    double g_TimingPeriod = 0.0;
    double g_TimingGlobal = 0.0;

    // DAT_063ed210: the cached GetMachineSpeed() result in whole MHz; negative = not measured.
    int g_MachineSpeedMhz = -1;

    long long ReadPerformanceCounterOrZero()
    {
        LARGE_INTEGER counter;
        if (!QueryPerformanceCounter(&counter))
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_TimingSource, 0x56,
                  "QueryPerformanceCounter returned false");
            return 0;
        }
        return counter.QuadPart;
    }

    void CaptureStart(Timing::Delta* self)
    {
        Timing::Init();
        self->m_StartTicks = ReadPerformanceCounterOrZero();
        self->m_StartTickCount = GetTickCount();
        self->m_Started = true;
        self->m_Stopped = false;
    }

    void CaptureStop(Timing::Delta* self)
    {
        Timing::Init();
        self->m_StopTicks = ReadPerformanceCounterOrZero();
        self->m_StopTickCount = GetTickCount();
        self->m_Stopped = true;
    }

    double CalculateDeltaSeconds(Timing::Delta* self)
    {
        if (!self->m_Started || !self->m_Stopped)
        {
            self->m_Dt = 0.0;
            return self->m_Dt;
        }

        const long long qpcDelta = self->m_StopTicks - self->m_StartTicks;
        self->m_Dt = (double)qpcDelta * g_TimingPeriod;

        // _ftol keeps the low 32 bits; the difference and its abs wrap in 32 bits and the test
        // is signed. More than 50 ms of disagreement between QPC and GetTickCount falls back
        // to the tick count (unsigned) * 0.001.
        const unsigned long ftolNegMs = (unsigned long)(long long)(self->m_Dt * -1000.0);
        const unsigned long tickDelta = self->m_StopTickCount - self->m_StartTickCount;
        int absDiff = (int)(0UL - ftolNegMs - tickDelta);
        if (absDiff < 0)
            absDiff = (int)(0UL - (unsigned long)absDiff);
        if (absDiff > 50)
            self->m_Dt = (double)tickDelta * 0.001;

        return self->m_Dt;
    }

    // FUN_06307ff0. Each round takes six RDTSC deltas across a 20 ms Sleep (a sample that goes
    // backward is retaken), drops the smallest and largest, and converges when the rest
    // deviate from their mean by under 0.1%: Hz = mean * 50. After 25 failed rounds it warns
    // and returns 750 MHz. The RDTSC readings are compared signed.
    double TestClockSpeed()
    {
        for (int round = 0; round <= 0x18; ++round)
        {
            double samples[6];
            for (int i = 0; i < 6; ++i)
            {
                long long start, end;
                do
                {
                    start = (long long)__rdtsc();
                    Sleep(0x14);
                    end = (long long)__rdtsc();
                } while (end < start);
                samples[i] = (double)(end - start);
            }

            int count = 6;
            {
                int minIdx = 0;
                for (int i = 1; i < count; ++i)
                    if (samples[i] < samples[minIdx])
                        minIdx = i;
                for (int i = minIdx; i < count - 1; ++i)
                    samples[i] = samples[i + 1];
                --count;
            }
            {
                int maxIdx = 0;
                for (int i = 1; i < count; ++i)
                    if (samples[i] > samples[maxIdx])
                        maxIdx = i;
                for (int i = maxIdx; i < count - 1; ++i)
                    samples[i] = samples[i + 1];
                --count;
            }

            double mean = 0.0;
            for (int i = 0; i < count; ++i)
                mean += samples[i];
            mean /= count;

            double maxDev = 0.0;
            for (int i = 0; i < count; ++i)
            {
                const double dev = std::fabs(samples[i] - mean);
                if (dev > maxDev)
                    maxDev = dev;
            }

            if (maxDev / mean < 0.001)
                return mean * 50.0;
        }

        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_TimingSource, 0x11e,
              "TestClockSpeed - failed!");
        return 1000000.0 * 750.0;
    }
} // namespace

namespace Timing
{
    void __cdecl Init()
    {
        // RVA 0xa8270
        if (g_TimingFrequency != 0.0)
            return;

        LARGE_INTEGER freq;
        if (!QueryPerformanceFrequency(&freq))
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: QueryPerformanceFrequence failed. GetLastError returned %u",
                  g_TimingSource, 0x137, GetLastError());
            g_TimingFrequency = 0.0;
            g_TimingPeriod = 1.0 / g_TimingFrequency;
            return;
        }

        // The signed 64-bit count.
        g_TimingFrequency = (double)freq.QuadPart;
        g_TimingPeriod = 1.0 / g_TimingFrequency;
    }

    long long __cdecl ReadTicks()
    {
        // RVA 0xa8300
        Init();
        return ReadPerformanceCounterOrZero();
    }

    double __cdecl Seconds(const long long& ticks)
    {
        // RVA 0xa83e0
        return (double)ticks * g_TimingPeriod;
    }

    double __cdecl Read()
    {
        // RVA 0xa83f0
        Init();
        const long long ticks = ReadPerformanceCounterOrZero();
        return (double)ticks * g_TimingPeriod;
    }

    void __cdecl UpdateGlobalTime(double dt)
    {
        // RVA 0xa7f60
        g_TimingGlobal += dt;
    }

    double __cdecl GetGlobalTime()
    {
        // RVA 0xa7f80
        return g_TimingGlobal;
    }

    int __cdecl GetMachineSpeed()
    {
        // FUN_06307f20: whole MHz via tenths (constants 063a30f0 / 0639c478 / 063a0460); both
        // _ftol calls keep the low 32 bits.
        if (g_MachineSpeedMhz < 0)
        {
            int const tenthsMhz = (int)(long long)(TestClockSpeed() / 1000000.0 * 10.0);
            g_MachineSpeedMhz = (int)(long long)((double)tenthsMhz * 0.1);
        }
        return g_MachineSpeedMhz;
    }

    Delta::Delta()
    {
        // RVA 0xa84f0 (no vptr)
        m_Dt = 0.0;
        m_StartTicks = 0;
        m_StopTicks = 0;
        m_StartTickCount = 0;
        m_StopTickCount = 0;
        m_Started = false;
        m_Stopped = false;
    }

    void Delta::Init()
    {
        // RVA 0xa8520
        if (m_Started)
            return;
        CaptureStart(this);
    }

    void Delta::Start()
    {
        // RVA 0xa8620
        CaptureStart(this);
    }

    void Delta::Stop()
    {
        // RVA 0xa8720
        if (!m_Started)
            CaptureStart(this);
        CaptureStop(this);
    }

    void Delta::swap()
    {
        // RVA 0xa8900
        if (!m_Stopped)
            return;
        m_StartTicks = m_StopTicks;
        m_StartTickCount = m_StopTickCount;
        m_Started = true;
        m_Stopped = false;
    }

    double Delta::CalcDt()
    {
        // RVA 0xa8930
        return CalculateDeltaSeconds(this);
    }

    double Delta::ReadDt()
    {
        // RVA 0xa89d0: start / stop / calc_dt / swap inlined. Its FDUMP masks come from an
        // out-of-line builder (FUN_062b7750) and equal 0x100001.
        if (!m_Started)
            Start();
        Stop();
        const double elapsed = CalcDt();
        swap();
        return elapsed;
    }
}
