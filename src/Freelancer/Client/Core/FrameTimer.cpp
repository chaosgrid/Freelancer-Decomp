// The client frame timer: per-frame delta with the capped and raw times, accumulated and
// elapsed time, the frame counter and the frame-rate window, the timing pause that the
// single-player server tick shares, and the optional frame-rate cap.
//
// The accessors are declared in Core/FrameTimer.h.
//
// Retail: freelancer.exe, the frame timer.

#include "FrameTimer.h"
#include "Common/CmnMisc.h"
#include "Common/Timing.h"
#include "DALib/Net.h"
#include "Common/Audio/ClientSoundArch.h"

#include <windows.h>

// Helpers local to this file.
namespace
{
    // The frame-timer state. TickFrameTimer is the tick, UpdateClientTiming the main-loop
    // wrapper.
    Timing::Delta g_FrameDelta;

    double g_ElapsedTime = 0.0;   // sum of capped dt, never pause-gated
    double g_FrameDtCapped = 0.0; // dt clamped to 1 / MIN_FPS
    double g_FrameDtRaw = 0.0;    // dt as measured
    double g_AvgFrameTime = 0.0;  // seconds/frame over the last window
    // Seconds accumulated in the window. It starts at 10.0, so the very first tick already
    // closes a window.
    double g_FpsWindow = 10.0;
    unsigned g_FrameCount = 0;
    unsigned g_FpsWindowFrames = 0;
    // timeGetTime() of the current frame; seeded at load.
    unsigned long g_LastTickMs = timeGetTime();
    bool g_NetworkStalled = false;
    int g_PauseDepth = 0;         // frame-time getters (GetClientFrameTimeCapped / Raw)
    int g_ServerTickPauseDepth = 0; // ShouldSkipLocalServerTick skips IServer::Update
    double g_AccumulatedClientTime = 0.0; // UpdateClientTiming's own clock

    // Busy-wait fps cap; starts at 200.0f and both writers take it from COMMON.DLL's RtcSlider.
    float g_FpsCap = 200.0f;
    // The minimum frame rate: dt is clamped to 1 / it. It is 1.0f and nothing writes it, so
    // the capped and raw dt only diverge on frames longer than a whole second.
    const float MIN_FPS = 1.0f;
    // The fps window length.
    const double FPS_WINDOW_SECONDS = 2.0;

    // Retail: 0x0042d770
    void TickFrameTimer()
    {
        const double minFrameSeconds = 1.0 / (double)g_FpsCap;
        double dt = 0.0;
        while (true)
        {
            g_FrameDelta.Stop();
            dt = g_FrameDelta.CalcDt();
            if (dt >= minFrameSeconds)
                break;
            Sleep(1);
        }
        g_FrameDelta.swap();

        g_FrameDtRaw = dt;

        const double maxFrameSeconds = 1.0 / (double)MIN_FPS;
        // x87 compare: keep dt only when dt < max; max otherwise, including a NaN dt.
        g_FrameDtCapped = (dt < maxFrameSeconds) ? dt : maxFrameSeconds;

        g_ElapsedTime += g_FrameDtCapped;
        g_FrameCount += 1;
        g_FpsWindowFrames += 1;
        g_FpsWindow += g_FrameDtCapped;
        if (g_FpsWindow > FPS_WINDOW_SECONDS)
        {
            // Seconds per frame, not frames per second.
            g_AvgFrameTime = g_FpsWindow / (double)g_FpsWindowFrames;
            g_FpsWindowFrames = 0;
            g_FpsWindow = 0.0;
        }

        g_LastTickMs = timeGetTime();
        g_NetworkStalled = false;
        // In multiplayer the flag is set when no DirectPlay message has arrived for more than a
        // second (unsigned compare).
        if (!SinglePlayer())
        {
            if (g_LastTickMs - CDPClient::GetLastMsgTimestamp() > 1000)
                g_NetworkStalled = true;
        }
    }
} // namespace

void TickClientFrameTimer()
{
    // TickFrameTimer on its own — the pre-init call primes the delta without touching the client
    // clock.
    TickFrameTimer();
}

// Retail: 0x005b2360
void UpdateClientTiming()
{
    // Tick, then accumulate the client clock: single player uses the capped dt, multiplayer the
    // raw one. Both getters return 0 while paused, so g_AccumulatedClientTime is a separate clock
    // from g_ElapsedTime. Timing::UpdateGlobalTime is not here: TickClientFrame calls it
    // (FrameTick.cpp).
    TickFrameTimer();
    if (SinglePlayer())
        g_AccumulatedClientTime += GetClientFrameTimeCapped();
    else
        g_AccumulatedClientTime += GetClientFrameTimeRaw();
}

void SeedClientAccumulatedTime(double seconds)
{
    // CLoginMgr::OnCharacterSelectResponse (both paths): the response's time goes into the
    // double UpdateClientTiming advances.
    g_AccumulatedClientTime = seconds;
}

// Retail: 0x0042d680
double GetClientFrameTimeCapped()
{
    // 0.0 while paused.
    if (g_PauseDepth != 0)
        return 0.0;
    return g_FrameDtCapped;
}

// Retail: 0x0042d6a0
double GetClientFrameTimeRaw()
{
    // One call site (UpdateClientTiming); 0.0 while paused.
    if (g_PauseDepth != 0)
        return 0.0;
    return g_FrameDtRaw;
}

// Retail: 0x0042d660
double GetClientElapsedTime()
{
    // Not pause-gated.
    return g_ElapsedTime;
}

// Retail: 0x0042d6e0
unsigned GetClientFrameCount()
{
    return g_FrameCount;
}

// Retail: 0x0042d670
unsigned long GetClientFrameTimestampMs()
{
    return g_LastTickMs;
}

// Retail: 0x0042d6c0
void PushClientTimingPause()
{
    g_PauseDepth += 1;
}

// Retail: 0x0042d6d0
void PopClientTimingPause()
{
    g_PauseDepth -= 1;
}

// Retail: 0x0042d6f0
void SetClientServerTickPause(bool pause)
{
    // Pausing from 0 in single player pauses every playing sound first; reaching 0 again
    // resumes them.
    if (pause)
    {
        if (g_ServerTickPauseDepth == 0 && SinglePlayer())
            PauseAllClientSounds();
        g_ServerTickPauseDepth += 1;
        return;
    }

    g_ServerTickPauseDepth -= 1;
    if (g_ServerTickPauseDepth != 0)
        return;
    if (SinglePlayer())
        ResumePausedClientSounds();
}

// Retail: 0x0042d730
bool IsClientServerTickPaused()
{
    return g_ServerTickPauseDepth > 0;
}

// Retail: 0x0042d740
bool ShouldSkipLocalServerTick()
{
    // The frame loop gates IServer Update + ElapseTime on it.
    if (!SinglePlayer())
        return false;
    return g_ServerTickPauseDepth > 0;
}

void SetClientFpsCap(float fps)
{
    // The callers store RtcSlider::GetFpsCap entering a base and RtcSlider::GetDefaultFpsCap
    // leaving it; no test.
    g_FpsCap = fps;
}
