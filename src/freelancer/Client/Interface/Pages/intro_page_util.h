// Small idioms shared by the intro pages (PageServerSelect, PageCharacterSelect), factored out
// of code that retail's Intro.cpp spells inline in each page.
//
// Port-only: retail has no function of its own for these except where a FUN_ address is named.

#pragma once

#include "common_text.h" // RenderDisplayList, RDLNode, TextRenderAttributes

#include <vector>

struct CWin3D;

namespace IntroPageUtil
{
    // The idiom every RDL append spells out: the node cloned (slot +0x1c), the clone pushed by
    // FUN_0046c800 / FUN_0046bb00 (whose cell clones it again, FUN_0046ea00), the first clone
    // deleted (FUN_0045eeb0 / the inline slot-0 call).
    void AppendNodeClone(RenderDisplayList& rdl, CRDLNode const& node);

    // The list emptied (FUN_0046c860 over begin..end), then the IDS text loaded (FUN_0057da40).
    void LoadIDs(RenderDisplayList& rdl, unsigned ids);

    // The same, the trailing paragraph cut when the load worked (FUN_0057eb40).
    void LoadIDsCut(RenderDisplayList& rdl, unsigned ids);

    // The same behind a StyleNode.
    void LoadStyledIDs(RenderDisplayList& rdl, unsigned short style, unsigned ids);

    // FUN_00571220 -- TextRenderAttributes' bit fields: +0x00 bit 0 = A, bit 1 = B,
    // bit 2 = C & 1, bits 3..7 = D; the low 24 bits of the dword at +0x01 = Rgb (the struct's
    // fifth byte is kept). The port's attribute bundle is the first dword.
    TextRenderAttributes PackTextAttributes(unsigned char a, unsigned char b, unsigned char c,
                                            unsigned char d, unsigned long rgb);

    // The low two bits of Win3D +0x6c cleared / set, inlined at every use.
    void HideWin3D(CWin3D* object);
    void ShowWin3D(CWin3D* object);

    // &DAT_00679bb4, the HUD chrome colour.
    unsigned long const* ChromeColor();

    // FUN_005ad970 -- a VC6 vector<float>'s size ((last - first) >> 2, 0 for a null first).
    int EdgeCount(std::vector<float> const& edges);
}
