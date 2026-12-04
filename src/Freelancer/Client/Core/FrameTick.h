// Declarations of the per-frame tick (TickClientFrame) and of the material-animation tick.
// The render frame bracket (begin, end and present) is declared in Core/RenderMgr.h.
//
// Retail: freelancer.exe, Client\main.cpp (the frame function).

#pragma once

void TickClientFrame(double deltaSeconds); // FUN_005b2890

// FUN_0041b2e0 (cdecl, dt) -- DALib::g_TextureLib slot 0x20 (0, dt), then DALib::g_MatAnimLibrary
// slot 0x18 (-1, dt): the streaming-texture and material-animation tick.
void TickMaterialAnimationPlayback(float deltaSeconds);
