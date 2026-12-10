// The ToolTip hover record: the 0x64-byte structure controls fill in to ask for a tool tip.
// CWinControl, the button control and CWireButtonControl pack it on the stack, every
// CBaseRichTextWin embeds one, and CNNToolTipControl consumes it.
//
// Retail: freelancer.exe, the ToolTip hover record.

#pragma once

#include "Common/Fonts/FontString.h"

#include <stddef.h>

struct ToolTipHoverInfo;

// Every site that builds one constructs the caption buffer and the FontString, and tears the
// record down through Destroy() (or its inlined body) on the normal and the unwind path. The
// rest of the record is written by each site; the original leaves it as stack garbage until
// then, here it starts at zero.
struct ToolTipHoverInfo
{
    ToolTipHoverInfo()
        : IDs(0), IDsAlt(0), CaptionW(nullptr), CaptionCapacity(0), AuxField(0),
          WorldPos{0.0f, 0.0f, 0.0f}, HalfExtents{0.0f, 0.0f, 0.0f}, Live(0)
    {
    }
    // The FontString member destructor that follows finds it already empty.
    ~ToolTipHoverInfo() { Destroy(); }
    ToolTipHoverInfo(ToolTipHoverInfo const&) = delete;
    ToolTipHoverInfo& operator=(ToolTipHoverInfo const&) = delete;

    int IDs;                     // +0x00  label IDS; also the record's key
    int IDsAlt;                  // +0x04  alternate IDS the tool tip resolves
    wchar_t* CaptionW;           // +0x08  null -> resolve via IDsAlt
    unsigned CaptionCapacity;    // +0x0c  wchar count of CaptionW
    FontString Text;            // +0x10 .. +0x43
    int AuxField;                // +0x44  key command nickname id
    float WorldPos[3];           // +0x48
    float HalfExtents[3];        // +0x54
    unsigned char Live;         // +0x60

    // IDs -1, IDsAlt 0, AuxField 0, the caption emptied when it has a non-empty buffer, Live 0.
    // WorldPos / HalfExtents / Text are untouched.
    // Callers: CNNNavMap::Update, CUIFastTable and one more site.
    void Reset();

    // The record's destructor: Text, then the caption buffer. Defined in CargoBarControl.cpp.
    void Destroy();
};

static_assert(offsetof(ToolTipHoverInfo, AuxField) == 0x44, "hover +0x44");
static_assert(offsetof(ToolTipHoverInfo, WorldPos) == 0x48, "hover +0x48");
static_assert(offsetof(ToolTipHoverInfo, Live) == 0x60, "hover +0x60");
static_assert(offsetof(ToolTipHoverInfo, Text) == 0x10, "hover +0x10 Font::String");
static_assert(sizeof(ToolTipHoverInfo) == 0x64, "CBaseRichTextWin +0x40c..+0x470");

// Guarded forward to the ToolTip singleton's UpdateFromHover.
void NNToolTipFeedHover(ToolTipHoverInfo const* info);

