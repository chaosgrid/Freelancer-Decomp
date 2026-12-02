// FontImp, the one IFont implementation: a GDI face on its own memory DC, re-realized at a
// resolution-dependent pixel height whenever the layout generation moves.
//
// Every font lives in one list, filled from the [TrueType] sections of fonts.ini and searched
// by nickname. Layout: 0x170 bytes, vtable .rdata:005c8dec, RTTI ".?AUFontImp@@".
//
// Retail: freelancer.exe, Client\cmn\Font.cpp.

#pragma once

// The font list is DAT_0061651c, filled by FUN_00417800 and searched by FUN_004177b0; the layout
// generation is DAT_006105b0.

#include "Common/FixedString.h"
#include "Common/Fonts/font.h"

#include <windows.h>

#include <map>

struct IFileSystem;

// The by-value font description FUN_00415a80 reads (its only builder is FUN_00417800, which
// clears all three flags).
struct FontDesc
{
    char const* face;  // +0x00 GDI face name
    float fixedHeight; // +0x04 fixed_height (fraction of the screen height)
    bool bold;        // +0x08 lfWeight 700 instead of 400
    bool italic;      // +0x09 lfItalic
    bool underline;   // +0x0a lfUnderline
};

class CFontImp : public IFont  // retail: FontImp
{
public:
    // FUN_00417d50: the three strings empty, the scale cache empty, HFONT / realized height /
    // DC / fixed_height / +0xd4 / generation zero. The LOGFONTA and TEXTMETRICA are left as they
    // are (FUN_00415a80 and FUN_00415ea0 write them before any read).
    CFontImp();
    // FUN_00418cd0 is the member-wise copy (three 0x44-byte strings, the scalars, both GDI
    // records, the handles and a deep copy of the cache tree) -- the implicit copy constructor.
    // The list insert FUN_00418bc0 copies the stack temporary of FUN_00417800 into its node.
    CFontImp(CFontImp const& other) = default;
    CFontImp& operator=(CFontImp const& other) = delete;
    // FUN_00416490: the HFONT and DC are only forgotten, never deleted (retail leaks both), the
    // generation is zeroed and the cache tree is freed. Not virtual: retail's vtable has no
    // destructor slot (11 entries), the list destroys FontImp by value.
    ~CFontImp();

    // FUN_00417ca0 (RET 4): the id takes the nickname only while it is still empty, the name
    // always takes it (both are the TString<64> assignment).
    void SetName(char const* nickname);
    // FUN_00415a80 (RET 4): builds the LOGFONTA from the description, creates the DC, runs the
    // autoscale prelude and snapshots tmHeight into +0xd4. Always returns true.
    bool Init(FontDesc const& desc);

    char const* GetID() override;
    char const* GetName() override;
    float GetFixedHeight() override;
    HFONT__* GetHFont() override;
    LOGFONTA const* GetLogFont() override;
    float GetGlyphAdvance(wchar_t ch) override;
    int GetLineHeight() override;
    int GetInitLineHeight() override;
    void MeasureString(int* outWH, wchar_t const* text, int len) override;
    int ProbeString(int maxWidth, wchar_t const* text, int len) override;
    int GetCharWidths(wchar_t const* text, int len, int* outWidths) override;

private:
    // FUN_00415ea0 (RET 4): (re)create the face at Height into +0x118, select it into the DC and
    // read TEXTMETRICA; false (and an FDUMP) when CreateFontIndirectA fails.
    bool Realize(int height);
    // FUN_00415e40 (RET 8): realize at Height, measure the calibration pangram, return
    // width / Width (kept on the FPU stack).
    double MeasurePangramRatio(int height, int width);
    // FUN_00416f50 (RET 0x10): step the pixel height from round(Fixed * ScreenH) one pixel at a
    // time until the pangram-width ratio crosses Target; returns the accumulated step.
    int SearchScaleDelta(float fixed, int screenW, int screenH, float target);
    // FUN_00416110: the cached pixel delta for the current surface width, searched and cached
    // on a miss with the target pangramWidth(fixed*600) * 0.00125f. Retail inlines the same body
    // into FUN_00415a80, LAB_00416570, LAB_00416820 and LAB_00416af0.
    int ComputeScaleDelta();
    // The variant inlined into LAB_00416dc0, LAB_004170e0 and LAB_004172b0: the same cache, but
    // the target is FUN_00415e40(round(fixed*600), 800) and the search is the out-of-line
    // FUN_00416f50.
    int ComputeScaleDeltaByRatio();
    // The prelude at the head of every face slot: when +0x158 differs from DAT_006105b0, take
    // the new generation, base = GetFixedHeight() * DAT_00610854 (float), delta from one of the
    // two searches above, realize at round(delta + base).
    void RefreshScale(bool ratioTarget);

    FixedString<64> m_Name;                 // +0x04 nickname (GetName)
    FixedString<64> m_ID;                   // +0x48 "%s,%d" id (GetId)
    FixedString<64> m_Face;                 // +0x8c GDI face name
    float m_FixedHeight;                // +0xd0
    int m_InitLineHeight;               // +0xd4 tmHeight snapshot of FUN_00415a80 (GetInitLineHeight)
    HDC m_Dc;                           // +0xd8 CreateCompatibleDC(0)
    LOGFONTA m_LogFont;                 // +0xdc
    HFONT m_Font;                       // +0x118
    int m_RealizedHeight;               // +0x11c lfHeight of the realized face
    TEXTMETRICA m_Metrics;              // +0x120
    int m_LayoutGeneration;             // +0x158 vs DAT_006105b0
    std::map<int, int> m_ScaleDeltaByWidth; // +0x15c surface width -> pixel delta
};

// FUN_00417800 (cdecl): read the [TrueType] sections of Path (resolved through Filesys) into
// the font list; returns the number of fonts whose FUN_00415a80 succeeded.
int LoadFonts(char const* path, IFileSystem* filesys);

// FUN_004177b0: the first font in the list whose GetName() matches Nickname (DACOM stricmp),
// else null.
IFont* FindMenuFontImp(char const* nickname);

// FUN_004174a0: the font subsystem teardown from WinMain's shutdown -- the glyph
// scratch, the font list, the atlas page pool, every number face's glyph string and the screen
// quad batch cache.
void FontShutdown();
