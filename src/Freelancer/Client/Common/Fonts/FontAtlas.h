// The font string GPU atlas: a shared 256x256 GDI scratch bitmap that a string is drawn into
// (ExtTextOutW, GetDIBits) and uploaded through the render pipeline as A1R5G5B5 texture pages.
//
// FontAtlasPage is one such page; CFontStringChild (FontString.h) keeps the pages it draws from.
//
// Retail: freelancer.exe, Client\cmn\Font.cpp.

#pragma once

#include <windows.h>

class IFont;

// One texture page of a string's glyph grid; the pages of a row link through NextX, the rows
// through NextY.
struct FontAtlasPage
{
    void* Texture;          // Pipeline texture handle
    unsigned PageW;         // power-of-two
    unsigned PageH;         // power-of-two
    unsigned ContentH;      // measured string height (cache key)
    int SrcX;               // offset into string bitmap
    int SrcY;
    unsigned UsedW;         // tile used width
    unsigned UsedH;         // tile used height
    FontAtlasPage* NextX;  // horizontal sibling
    FontAtlasPage* NextY;  // next row
};

// (Re)build the shared HDC / 256×256 DIB scratch.
void FontAtlasEnsureScratch();

// Font device reset from the render-manager init: bump g_FontLayoutGeneration, drop the
// number-face glyphs, delete and rebuild the GDI scratch (FontAtlasEnsureScratch).
void FontDeviceReset();

// The GDI scratch teardown of FontDeviceReset and FontShutdown.
void FontAtlasReleaseScratch();

// Part of FontShutdown: destroy every page of the free-page pool (textures only when
// DALib::g_Pipeline is set).
void FontAtlasReleasePagePool();

// Release glyph-grid pages back to the free-page pool (keep GPU textures).
void FontAtlasFreePages(FontAtlasPage*& head);

// CFontStringChild::Rasterize (FontAtlas.cpp) sizes the string through its GetSize, builds or
// reuses its page grid (m_GlyphHead), draws each tile with ExtTextOutW into the GDI scratch and
// uploads it as A1R5G5B5. skipSizeCheck == 0 runs the power-of-two / scratch-size check (a
// failure returns 0) and builds the grid from the rounded extents; non-zero skips both. The
// NumberString face callers pass 0; EnsurePages passes its own argument.
// Returns 1 when the grid is current or every tile was drawn, 0 otherwise.
class CFontStringChild;

// Material key for ScreenQuadSetMaterialKey during a font string paint.
unsigned FontAtlasMaterialKey();
void FontAtlasSetMaterialKey(unsigned key);

// Packed ARGB tint set before a font string draws.
unsigned FontAtlasDrawColor();
void FontAtlasSetDrawColor(unsigned packedARGB);
