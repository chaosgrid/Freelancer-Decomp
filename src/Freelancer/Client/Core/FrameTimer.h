// The client frame timer: the per-frame update and tick, the capped and raw frame times, the
// elapsed time, the frame counter and timestamp, the timing pause the single-player server tick
// shares and the frame-rate cap; with the window message pump WinMain runs every frame.
//
// The definitions are in FrameTimer.cpp and MessagePump.cpp.
//
// Retail: freelancer.exe, the frame timer and Client\main.cpp.

#pragma once

bool PumpMessages(int* exitCode);
void UpdateClientTiming();
void TickClientFrameTimer();       // the frame tick on its own
void SeedClientAccumulatedTime(double seconds); // from the character-select response
// The frame-timer accessors.
double GetClientFrameTimeCapped();      // 0.0 while paused
double GetClientFrameTimeRaw();         // 0.0 while paused
double GetClientElapsedTime();          // Not pause-gated
unsigned GetClientFrameCount();
unsigned long GetClientFrameTimestampMs();
void PushClientTimingPause();
void PopClientTimingPause();
void SetClientServerTickPause(bool pause);
bool ShouldSkipLocalServerTick();       // single player and the server tick paused
bool IsClientServerTickPaused();        // the server tick paused (signed, no single-player test)
void SetClientFpsCap(float fps);
