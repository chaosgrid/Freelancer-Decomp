// Win3D / OpenGL layer helpers: the glClear translation and the camera apply. glEnable and
// glDisable are Win3DEnable / Win3DDisable in win3d_immediate.h.
//
// Retail: freelancer.exe, Win3D / OpenGL layer helpers (FUN_004215e0 and neighbours).

#pragma once

// glEnable / glDisable (FUN_00421dd0 / FUN_00421ed0) are Win3DEnable / Win3DDisable in
// win3d_immediate.h.
//
// FUN_004215e0 -- the glClear translation. Retail only looks at bits 0x4000 (colour) and 0x0100
// (depth); every other bit is ignored. They map to D3DCLEAR_TARGET (1) and D3DCLEAR_ZBUFFER (2).
enum Win3DClearBits
{
    WIN3D_CLEAR_COLOUR = 0x4000,
    WIN3D_CLEAR_DEPTH  = 0x0100
};

void ClearWin3DBuffers(unsigned int bits);

// FUN_00564f90 (cdecl, R,G,B,A bytes) -- sets the clear colour (each byte times 1/255), then
// clears both the colour and depth buffers.
void ClearWin3DBuffersToColor(unsigned char const* rgba);

// FUN_00422950 (cdecl) -- the camera's perspective, then its view copied into DAT_006648dc;
// pipeline state 7 is READ: non-zero sends the copy through SetModelview, zero sets an identity
// view and the camera's view as the world.
struct ICamera;
void Win3DApplyCamera(ICamera* camera);
