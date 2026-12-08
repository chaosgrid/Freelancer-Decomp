// RenderMode, the display mode the render pipeline's SelectMode / CreateBuffers take and
// CreateBuffers / GetModeBlob hand back (RP8's ten-dword mode record).
//
// Exists only in this project.

#pragma once

// 0x28 bytes.
struct RenderMode
{
    int ModeIndex;    // +0x00 an adapter mode index; < 0 lets CreateBuffers select one
    int RefreshRate;  // +0x04 the client passes 60; the pipeline does not read it
    int Width;        // +0x08
    int Height;       // +0x0C
    int ColorBpp;     // +0x10 colour bits per pixel, -1 = the display's
    int DepthBpp;     // +0x14 depth bits, -1 = any
    int StencilBpp;   // +0x18 stencil bits
    int Interval;     // +0x1C present interval, 0 = immediate
    int BufferCount;  // +0x20 front and back buffers
    // +0x24 nonzero: full screen flips through BufferCount - 1 back buffers, windowed presents
    // with a vsync copy when Interval is set; CreateBuffers writes back 1 for a flip or copy
    // swap effect.
    unsigned char SwapFlip;
    unsigned char Fullscreen; // +0x25
};

static_assert(sizeof(RenderMode) == 0x28, "render mode is ten dwords");
