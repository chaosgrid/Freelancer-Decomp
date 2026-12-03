// The client frame timer: the per-frame update and tick, the capped and raw frame times, the
// elapsed time, the frame counter and timestamp, the timing pause the single-player server tick
// shares and the frame-rate cap; with the window message pump WinMain runs every frame.
//
// The definitions are in FrameTimer.cpp and MessagePump.cpp.
//
// Retail: freelancer.exe, the frame timer (FUN_0042d650..FUN_0042d770) and Client\main.cpp.

#pragma once

bool PumpMessages(int* exitCode); // FUN_005b0b60
void UpdateClientTiming();         // FUN_005b2360
void TickClientFrameTimer();       // FUN_0042d770 on its own
void SeedClientAccumulatedTime(double seconds); // FUN_005ab380 -> _DAT_0067ecd8
// The retail frame-timer accessors around FUN_0042d770 (0042d650..0042d6e0).
double GetClientFrameTimeCapped();      // FUN_0042d680 — 0.0 while paused
double GetClientFrameTimeRaw();         // FUN_0042d6a0 — 0.0 while paused
double GetClientElapsedTime();          // FUN_0042d660 — not pause-gated
unsigned GetClientFrameCount();         // FUN_0042d6e0
unsigned long GetClientFrameTimestampMs(); // FUN_0042d670
void PushClientTimingPause();           // FUN_0042d6c0
void PopClientTimingPause();            // FUN_0042d6d0
void SetClientServerTickPause(bool pause); // FUN_0042d6f0 — DAT_00667d54
bool ShouldSkipLocalServerTick();       // FUN_0042d740 — SP && DAT_00667d54 > 0
bool IsClientServerTickPaused();        // FUN_0042d730 — DAT_00667d54 > 0 (signed, no SP test)
void SetClientFpsCap(float fps);        // DAT_00610a0c
