// The font string GPU atlas: a shared 256x256 GDI scratch bitmap that a string is drawn into
// (ExtTextOutW, GetDIBits) and uploaded through the render pipeline as A1R5G5B5 texture pages.
//
// FontAtlasPage is one such page; FontString (font_string.h) keeps the pages it draws from.
//
// Retail: freelancer.exe, Client\cmn\Font.cpp.

#pragma once

// Retail Font.cpp FUN_00412670 / FUN_00412cc0 / FUN_004127d0.

#include <windows.h>

class IFont;

// Atlas page — retail operator_new(0x28) from FUN_00412cc0.
struct FontAtlasPage
{
    void* texture;          // +0x00 Pipeline texture handle
    unsigned pageW;         // +0x04 power-of-two
    unsigned pageH;         // +0x08 power-of-two
    unsigned contentH;      // +0x0c measured string height (cache key)
    int srcX;               // +0x10 offset into string bitmap
    int srcY;               // +0x14
    unsigned usedW;         // +0x18 tile used width
    unsigned usedH;         // +0x1c tile used height
    FontAtlasPage* nextX;  // +0x20 horizontal sibling
    FontAtlasPage* nextY;  // +0x24 next row
};

static_assert(sizeof(FontAtlasPage) == 0x28, "atlas page 0x28");

// FUN_00412670 — (re)build the shared HDC / 256×256 DIB scratch (DAT_00616654..6c).
void FontAtlasEnsureScratch();

// FUN_004180c0 — font device reset from the render-manager init: bump g_FontLayoutGeneration,
// drop the number-face glyphs, delete and rebuild the GDI scratch (FUN_00412670).
void FontDeviceReset();

// The GDI scratch teardown inlined into FUN_004180c0 and FUN_004174a0.
void FontAtlasReleaseScratch();

// Part of FUN_004174a0: destroy every page of the free-page pool DAT_00616644..48 (textures
// only when DALib::g_Pipeline is set).
void FontAtlasReleasePagePool();

// Release glyph-grid pages back to DAT_00616648 free-list (keep GPU textures).
void FontAtlasFreePages(FontAtlasPage*& head);

// FUN_004127d0 (thiscall on a m_FontString, RET 4) — size through the string's GetSize (vt+0x18),
// build or reuse its page grid (+0x14), ExtTextOutW each tile into the GDI scratch and upload
// it as A1R5G5B5. bSkipSizeCheck == 0 runs the power-of-two / scratch-size check (a failure
// returns 0) and builds the grid from the rounded extents; non-zero skips both. The NumberString
// face callers pass 0; FUN_004152e0 passes its own argument.
// Returns 1 when the grid is current or every tile was drawn, 0 otherwise.
class CFontStringChild;

// Material key for ScreenQuadSetMaterialKey during m_FontString paint (DAT_00616670).
unsigned FontAtlasMaterialKey();
void FontAtlasSetMaterialKey(unsigned key);

// DAT_00616674 — packed ARGB tint written by FUN_00417780 before m_FontString draw.
unsigned FontAtlasDrawColor();
void FontAtlasSetDrawColor(unsigned packedARGB);
