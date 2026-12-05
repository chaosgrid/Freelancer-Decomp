// The client frame timer: per-frame delta with the capped and raw times, accumulated and
// elapsed time, the frame counter and the frame-rate window, the timing pause that the
// single-player server tick shares, and the optional frame-rate cap.
//
// The accessors are declared in Core/FrameTimer.h.
//
// Retail: freelancer.exe, the frame timer.

#include "FrameTimer.h"
#include "Common/CmnMisc.h"   // SinglePlayer
#include "Common/Timing.h" // Timing::Delta
#include "DALib/Net.h"
#include "Common/Audio/ClientSoundArch.h" // PauseAllClientSounds / ResumePausedClientSounds (FUN_00428550 / 80)

#include <windows.h>

// Helpers local to this file.
namespace
{
    // Retail freelancer.exe frame-timer BSS. FUN_0042d770 is the tick, 0042d650..0042d6e0 the
    // accessor family, FUN_005b2360 the main-loop wrapper.
    Timing::Delta g_FrameDelta;   // DAT_00667cf8

    double g_ElapsedTime = 0.0;   // _DAT_00667d38 — sum of capped dt, never pause-gated
    double g_FrameDtCapped = 0.0; // _DAT_00667d40 — dt clamped to 1 / MIN_FPS
    double g_FrameDtRaw = 0.0;    // _DAT_00667d48 — dt as measured
    double g_AvgFrameTime = 0.0;  // _DAT_00667d60 — seconds/frame over the last window
    // _DAT_00610a00 — seconds accumulated in the window. .data ships the double 10.0, so the
    // very first tick already closes a window.
    double g_FpsWindow = 10.0;
    unsigned g_FrameCount = 0;    // DAT_00667d50
    unsigned g_FpsWindowFrames = 0; // DAT_00667d6c
    // DAT_00667d20 — timeGetTime() of the current frame; seeded at load by the XC entry
    // LAB_0042d650.
    unsigned long g_LastTickMs = timeGetTime();
    bool g_NetworkStalled = false; // DAT_00667d58
    int g_PauseDepth = 0;         // DAT_00667d68 — frame-time getters (0042d680/6a0)
    int g_ServerTickPauseDepth = 0; // DAT_00667d54 — FUN_0042d740 skips IServer::Update
    double g_AccumulatedClientTime = 0.0; // _DAT_0067ecd8 — FUN_005b2360's own clock

    // DAT_00610a0c — busy-wait fps cap; .data ships 200.0f and both writers take it from
    // COMMON.DLL::RtcSlider.
    float g_FpsCap = 200.0f;
    // DAT_00610a08 — the minimum frame rate: dt is clamped to 1 / it. .data ships 1.0f and
    // nothing in the PE ever writes it, so the capped and raw dt only diverge on frames longer
    // than a whole second.
    const float MIN_FPS = 1.0f;
    // DAT_005ca228 — the fps window length.
    const double FPS_WINDOW_SECONDS = 2.0;

    void TickFrameTimer()
    {
        // FUN_0042d770.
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
        // x87 compare: keep Dt only when Dt < Max; Max otherwise, including a NaN Dt.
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
        // second (unsigned compare; GetLastMsgTimestamp is the DALib import 065c2bc0).
        if (!SinglePlayer())
        {
            if (g_LastTickMs - CDPClient::GetLastMsgTimestamp() > 1000)
                g_NetworkStalled = true;
        }
    }
} // namespace

void TickClientFrameTimer()
{
    // FUN_0042d770 on its own — the pre-init call primes the delta without touching the client
    // clock.
    TickFrameTimer();
}

void UpdateClientTiming()
{
    // FUN_005b2360 — tick, then accumulate the client clock: single
    // player uses the capped dt (FUN_0042d680), multiplayer the raw one (FUN_0042d6a0). Both
    // getters return 0 while paused, so _DAT_0067ecd8 is a separate clock from g_ElapsedTime.
    // Timing::UpdateGlobalTime is not here: FUN_005b2890 calls it (FrameTick.cpp).
    TickFrameTimer();
    if (SinglePlayer())
        g_AccumulatedClientTime += GetClientFrameTimeCapped();
    else
        g_AccumulatedClientTime += GetClientFrameTimeRaw();
}

void SeedClientAccumulatedTime(double seconds)
{
    // FUN_005ab380 (both paths): the character-select response's +8 / +0xc dwords go into
    // DAT_0067ecd8 / DAT_0067ecdc, the two halves of the double FUN_005b2360 advances.
    g_AccumulatedClientTime = seconds;
}

double GetClientFrameTimeCapped()
{
    // FUN_0042d680 — 0.0 while paused.
    if (g_PauseDepth != 0)
        return 0.0;
    return g_FrameDtCapped;
}

double GetClientFrameTimeRaw()
{
    // FUN_0042d6a0 — one call site (FUN_005b2360); 0.0 while paused.
    if (g_PauseDepth != 0)
        return 0.0;
    return g_FrameDtRaw;
}

double GetClientElapsedTime()
{
    // FUN_0042d660 — not pause-gated.
    return g_ElapsedTime;
}

unsigned GetClientFrameCount()
{
    // FUN_0042d6e0.
    return g_FrameCount;
}

unsigned long GetClientFrameTimestampMs()
{
    // FUN_0042d670.
    return g_LastTickMs;
}

void PushClientTimingPause()
{
    // FUN_0042d6c0.
    g_PauseDepth += 1;
}

void PopClientTimingPause()
{
    // FUN_0042d6d0.
    g_PauseDepth -= 1;
}

void SetClientServerTickPause(bool pause)
{
    // FUN_0042d6f0. Counter is DAT_00667d54. Pausing from 0 in single player pauses every
    // playing sound (FUN_00428550) first; reaching 0 again resumes them (FUN_00428580).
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

bool IsClientServerTickPaused()
{
    // FUN_0042d730.
    return g_ServerTickPauseDepth > 0;
}

bool ShouldSkipLocalServerTick()
{
    // FUN_0042d740 — the frame loop gates IServer Update + ElapseTime on it.
    if (!SinglePlayer())
        return false;
    return g_ServerTickPauseDepth > 0;
}

void SetClientFpsCap(float fps)
{
    // DAT_00610a0c — retail stores RtcSlider::get_fps_cap entering a base and
    // RtcSlider::get_default_fps_cap leaving it; no test.
    g_FpsCap = fps;
}
