// The tiled-image interface of ximage.dll: IBigImage2 (a large image drawn as textured tiles),
// IBigImageSource and the creation descriptor.
//
// Retail provider identity and the remaining methods of IBigImageSource are unrecovered.
//
// Retail: ximage.dll.

#pragma once

#include "DACOM/DACOM.h"

#include <windows.h>
#include <cstddef>

// Tiled image interface and creation descriptor.

struct IRenderPipeline;

// Modern contract for the three operations consumed by BigImage.
// Retail provider identity and its remaining methods are unrecovered.
struct IBigImageSource : IDAComponent
{
    virtual Genresult DACOM_API CopyPixels(unsigned long format, void* buffer,
                                           unsigned long pitch, int arg4) = 0; // +0x0c; TODO: Arg4 meaning
    virtual Genresult DACOM_API GetSize(unsigned long* width, unsigned long* height) = 0; // +0x10
    virtual Genresult DACOM_API GetFormat(unsigned long* format) = 0; // +0x14
};

// DestXy has four floats, UvQuad has eight; TextureHandle is an opaque RP8 handle.
typedef void(__cdecl* BigImageDrawTileFn)(void* textureHandle, unsigned long packedColor,
                                         float* destXy, float* uvQuad);

// AGGDESC size 0x2C — not the generic 0x14 DACOM descriptor.
struct BigImageDesc
{
    unsigned long Size;           // +0x00 must be 0x2C
    const char* Name;             // +0x04 "BigImage"
    IRenderPipeline* Pipeline;  // +0x08
    IBigImageSource* ImageSource; // +0x0C optional external image provider
    unsigned long* SrcFormat;     // +0x10 requested texture format
    unsigned long* DstFormat;     // +0x14 input pixel format
    const void* Pixels;           // +0x18
    unsigned long Width;          // +0x1C
    unsigned long Height;         // +0x20
    unsigned long Pitch;          // +0x24
    BigImageDrawTileFn DrawTile;    // +0x28
};

static_assert(offsetof(BigImageDesc, Pipeline) == 0x08, "BigImage pipeline field");
static_assert(offsetof(BigImageDesc, DrawTile) == 0x28, "BigImage callback field");
static_assert(sizeof(BigImageDesc) == 0x2C, "BigImage descriptor extent");

struct IBigImage2 : IDAComponent
{
    // +0x0C (slot 3). TODO: original purpose and return contract.
    virtual Genresult DACOM_API NoOp(void* a, void* b) = 0;

    virtual Genresult DACOM_API Draw(const RECT* src, const RECT* dest) = 0; // +0x10
    virtual Genresult DACOM_API GetSize(unsigned long* width, unsigned long* height) = 0; // +0x14
    virtual Genresult DACOM_API SetAlpha(float alpha) = 0;                   // +0x18
    virtual Genresult DACOM_API SetColor(const float* rgb) = 0;              // +0x1C three floats
    virtual unsigned long DACOM_API GetTileCount() = 0;                      // +0x20
    virtual Genresult DACOM_API GetTile(int index, void** outHandle, RECT* outRect) = 0; // +0x24
    virtual Genresult DACOM_API SetFromBuffer(const void* pixels, unsigned long* format,
                                              unsigned long width, unsigned long height,
                                              unsigned long pitch) = 0; // +0x28 RET 0x18; fail parms −2
    // +0x2C (slot 11). TODO: original operation purpose.
    virtual Genresult DACOM_API ReturnMinusSeven(void* unused) = 0;
};

typedef IBigImage2 CIBigImage;
