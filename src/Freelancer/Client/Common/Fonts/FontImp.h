// CFontImp, the one IFont implementation: a GDI face on its own memory DC, re-realized at a
// resolution-dependent pixel height whenever the layout generation moves.
//
// Every font lives in one list, filled from the [TrueType] sections of fonts.ini by LoadFonts
// and searched by nickname with FindMenuFontImp.
//
// Retail: freelancer.exe, Client\cmn\Font.cpp.

#pragma once

#include "Common/FixedString.h"
#include "IFont.h"

#include <windows.h>

#include <map>

struct IFileSystem;

// The by-value font description CFontImp::Init reads (its only builder is LoadFonts, which
// clears all three flags).
struct FontDesc
{
    char const* Face;  // GDI face name
    float FixedHeight; // fixed_height (fraction of the screen height)
    bool Bold;        // lfWeight 700 instead of 400
    bool Italic;      // lfItalic
    bool Underline;   // lfUnderline
};

class CFontImp : public IFont  // retail: FontImp
{
public:
    // The three strings empty, the scale cache empty, HFONT / realized height / DC /
    // fixed_height / m_InitLineHeight / generation zero. The LOGFONTA and TEXTMETRICA are left as
    // they are (Init and Realize write them before any read).
    CFontImp();
    // The member-wise copy (the three strings, the scalars, both GDI records, the handles and a
    // deep copy of the cache tree) -- the implicit copy constructor. The list insert in LoadFonts
    // copies its stack temporary into the node.
    CFontImp(CFontImp const& other) = default;
    CFontImp& operator=(CFontImp const& other) = delete;
    // The HFONT and DC are only forgotten, never deleted (the original leaks both), the
    // generation is zeroed and the cache tree is freed. Not virtual: IFont has no virtual
    // destructor, and the list destroys CFontImp by value.
    ~CFontImp();

    // The id takes the nickname only while it is still empty, the name
    // always takes it (both are the FixedString<64> assignment).
    void SetName(char const* nickname);
    // Builds the LOGFONTA from the description, creates the DC, runs the
    // autoscale prelude and snapshots tmHeight into m_InitLineHeight. Always returns true.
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
    // (re)create the face at height into m_Font, select it into the DC and
    // read TEXTMETRICA; false (and an FDUMP) when CreateFontIndirectA fails.
    bool Realize(int height);
    // Realize at height, measure the calibration pangram, return
    // the measured width / width (kept on the FPU stack).
    double MeasurePangramRatio(int height, int width);
    // Step the pixel height from round(fixed * screenH) one pixel at a
    // time until the pangram-width ratio crosses target; returns the accumulated step.
    int SearchScaleDelta(float fixed, int screenW, int screenH, float target);
    // The cached pixel delta for the current surface width, searched and cached on a miss with
    // the target pangramWidth(fixed*600) * 0.00125f. Init, GetHFont, GetLogFont and
    // GetLineHeight run it through RefreshScale.
    int ComputeScaleDelta();
    // The variant GetGlyphAdvance, GetCharWidths and ProbeString run: the same cache, but the
    // target is MeasurePangramRatio(round(fixed*600), 800) and the search is SearchScaleDelta.
    int ComputeScaleDeltaByRatio();
    // The prelude at the head of every face slot: when m_LayoutGeneration differs from
    // g_FontLayoutGeneration, take the new generation, base = GetFixedHeight() * the surface
    // height (float), delta from one of the two searches above, realize at round(delta + base).
    void RefreshScale(bool ratioTarget);

    FixedString<64> m_Name;                 // nickname (GetName)
    FixedString<64> m_ID;                   // "%s,%d" id (GetID)
    FixedString<64> m_Face;                 // GDI face name
    float m_FixedHeight;
    int m_InitLineHeight;               // tmHeight snapshot of Init (GetInitLineHeight)
    HDC m_Dc;                           // CreateCompatibleDC(0)
    LOGFONTA m_LogFont;
    HFONT m_Font;
    int m_RealizedHeight;               // lfHeight of the realized face
    TEXTMETRICA m_Metrics;
    int m_LayoutGeneration;             // vs g_FontLayoutGeneration
    std::map<int, int> m_ScaleDeltaByWidth; // surface width -> pixel delta
};

// Read the [TrueType] sections of path (resolved through filesys) into the font list; returns
// the number of fonts whose Init succeeded.
int LoadFonts(char const* path, IFileSystem* filesys);

// The first font in the list whose GetName() matches nickname (DACOM stricmp),
// else null.
IFont* FindMenuFontImp(char const* nickname);

// The font subsystem teardown from WinMain's shutdown -- the glyph
// scratch, the font list, the atlas page pool, every number face's glyph string and the screen
// quad batch cache.
void FontShutdown();
