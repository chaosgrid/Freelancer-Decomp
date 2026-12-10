// Declarations of the per-frame tick (TickClientFrame) and of the material-animation tick.
// The render frame bracket (begin, end and present) is declared in Core/RenderMgr.h.
//
// Retail: freelancer.exe, Client\main.cpp (the frame function).

#pragma once

void TickClientFrame(double deltaSeconds);

// The streaming-texture and material-animation tick: DALib::g_TextureLib->TickAllPlayback(0, dt),
// then DALib::g_MatAnimLibrary->TickAnimationInstances(-1, dt).
void TickMaterialAnimationPlayback(float deltaSeconds);
