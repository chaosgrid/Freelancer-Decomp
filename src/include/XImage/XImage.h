// The tiled-image interface of ximage.dll: IBigImage2 (a large image drawn as textured tiles),
// IBigImageSource and the creation descriptor.
//
// The original provider of IBigImageSource and its other methods are not known.
//
// Retail: ximage.dll.

#pragma once

#include "DACOM/DACOM.h"

#include <windows.h>
#include <cstddef>

// Tiled image interface and creation descriptor.

struct IRenderPipeline;

// The three operations BigImage uses. The original provider and its other methods are not
// known.
struct IBigImageSource : IDAComponent
{
    // The meaning of arg4 is not known; BigImage passes 0.
    virtual Genresult DACOM_API CopyPixels(unsigned long format, void* buffer,
                                           unsigned long pitch, int arg4) = 0;
    virtual Genresult DACOM_API GetSize(unsigned long* width, unsigned long* height) = 0;
    virtual Genresult DACOM_API GetFormat(unsigned long* format) = 0;
};

// destXy has four floats, uvQuad has eight; textureHandle is an opaque RP8 handle.
typedef void(__cdecl* BigImageDrawTileFn)(void* textureHandle, unsigned long packedColor,
                                         float* destXy, float* uvQuad);

// Creation descriptor size 0x2C — not the generic 0x14 DACOM descriptor.
// Size must be 0x2C; InterfaceName is "BigImage".
struct BigImageDesc : ComponentDesc
{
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
    // Its purpose and return contract in the original are not known; never called in the tree.
    virtual Genresult DACOM_API NoOp(void* a, void* b) = 0;

    virtual Genresult DACOM_API Draw(const RECT* src, const RECT* dest) = 0;
    virtual Genresult DACOM_API GetSize(unsigned long* width, unsigned long* height) = 0;
    virtual Genresult DACOM_API SetAlpha(float alpha) = 0;
    virtual Genresult DACOM_API SetColor(const float* rgb) = 0;              // three floats
    virtual unsigned long DACOM_API GetTileCount() = 0;
    virtual Genresult DACOM_API GetTile(int index, void** outHandle, RECT* outRect) = 0;
    virtual Genresult DACOM_API SetFromBuffer(const void* pixels, unsigned long* format,
                                              unsigned long width, unsigned long height,
                                              unsigned long pitch) = 0; // -2 on bad parameters
    // Its purpose in the original is not known; never called in the tree.
    virtual Genresult DACOM_API ReturnMinusSeven(void* unused) = 0;
};

typedef IBigImage2 CIBigImage;
