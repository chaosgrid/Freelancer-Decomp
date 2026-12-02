// The ToolTip hover record: the 0x64-byte structure controls fill in to ask for a tool tip.
// WinControl, ButtonControl and WireButton pack it on the stack, every BaseRichTextWin embeds
// one, and the ToolTip consumes it.
//
// Retail: freelancer.exe, the ToolTip hover record.

#pragma once

#include "Common/Fonts/font_string.h"

#include <stddef.h>

struct ToolTipHoverInfo;

// Packed on the stack by WinControl slot 34 (FUN_005a0530), ButtonControl FUN_0055bde0 and
// WireButton FUN_005a46c0, embedded in every BaseRichTextWin at +0x40c, and consumed by the
// ToolTip through FUN_004be370 -> FUN_004bdea0.
//
// Every retail site that builds one constructs the caption buffer and the Font::String, and
// tears the record down through FUN_00444ee0 (or its inlined body) on the normal and the unwind
// path (FuncInfo_005fed48 for FUN_005a0530). The rest of the record is written by each site;
// retail leaves it as stack garbage until then, the port starts it at zero.
struct ToolTipHoverInfo
{
    ToolTipHoverInfo()
        : m_IDs(0), m_IDsAlt(0), m_CaptionW(nullptr), m_CaptionCapacity(0), m_AuxField(0),
          m_WorldPos{0.0f, 0.0f, 0.0f}, m_HalfExtents{0.0f, 0.0f, 0.0f}, m_Live(0)
    {
    }
    // FUN_00444ee0. The Font::String member dtor that follows finds it already empty.
    ~ToolTipHoverInfo() { Destroy(); }
    ToolTipHoverInfo(ToolTipHoverInfo const&) = delete;
    ToolTipHoverInfo& operator=(ToolTipHoverInfo const&) = delete;

    int m_IDs;                     // +0x00  LabelIds; also the record's key
    int m_IDsAlt;                  // +0x04  IDS used by FUN_004bd880 (via +0xf8)
    wchar_t* m_CaptionW;           // +0x08  null -> resolve via m_IDsAlt
    unsigned m_CaptionCapacity;    // +0x0c  wchar count of +0x08
    FontString m_Text;            // +0x10 .. +0x43
    int m_AuxField;                // +0x44  KeyCmd NicknameId (FUN_00577dd0)
    float m_WorldPos[3];           // +0x48
    float m_HalfExtents[3];        // +0x54
    unsigned char m_Live;         // +0x60

    // FUN_004963a0 (thiscall on the record) -- Ids -1, m_IDsAlt 0, m_AuxField 0, the caption emptied
    // when it has a non-empty buffer, m_Live 0. WorldPos / m_HalfExtents / Text are untouched.
    // Callers: NeuroNetNavMap::Update, CUIFastTable and one more site.
    void Reset();

    // FUN_00444ee0, the record's destructor: the Font::String at +0x10, then the caption buffer at
    // +0x08. Defined in cargo_bar_control.cpp.
    void Destroy();
};

static_assert(offsetof(ToolTipHoverInfo, m_AuxField) == 0x44, "hover +0x44");
static_assert(offsetof(ToolTipHoverInfo, m_WorldPos) == 0x48, "hover +0x48");
static_assert(offsetof(ToolTipHoverInfo, m_Live) == 0x60, "hover +0x60");
static_assert(offsetof(ToolTipHoverInfo, m_Text) == 0x10, "hover +0x10 Font::String");
static_assert(sizeof(ToolTipHoverInfo) == 0x64, "CBaseRichTextWin +0x40c..+0x470");

// FUN_004be370 -- guarded forward to the ToolTip singleton's UpdateFromHover.
void NNToolTipFeedHover(ToolTipHoverInfo const* info);

