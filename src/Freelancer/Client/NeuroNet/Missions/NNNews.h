// The news vendor of a base: five rows of the base's news, the selected item's headline and
// story, its icon, a video window showing the item's logo and a ticker of flagged headlines and
// the base's commodity prices.
//
// RTTI NN_News : WinControl, Event::Handler.
//
// Retail: freelancer.exe, Client\nn\NN_NewsVendor.cpp, class NN_News (004a3f90..004a60b6).

#pragma once

// RTTI .?AVNN_News@@ : WinControl, Event::Handler. operator_new(0x674) (0x004a6038).
// WINFACTORY<NN_News> DAT_006720cc "NN_News": static init LAB_004a3fc0 (ctor FUN_004a5fb0, the
// WINFACTORY ctor inlined, vftable 0x005d4414; atexit LAB_004a3fe0 -> FUN_00579380); Create
// FUN_004a6020.
//
// vftable 0x005d3fdc -- WinControl's with these overrides:
//   0 FUN_004a40f0 scalar deleting dtor (FUN_004a4110), 9 LAB_004a4250 Create, 11 LAB_004a5e50
//   Update, 13 FUN_004a5d80 Draw, 42 LAB_004a4d60 SetProperty.
// IDataViewOwner face +0x7c: vftable 0x005d3fd0 (WinControl's).
// Event::Handler face +0x32c: vftable 0x005d3fc8, slot 0 LAB_004a5f40.
//
// Five rows of the base's news (the LocationController's NewsBroadcastProperties bucket, copied
// and sorted once by LoadNews), a scroll bar, the selected item's headline and story, its icon, a
// video window whose material "MV_vidmaterial" gets the item's logo texture swapped in, and a
// ticker scrolling the flagged headlines and the base's commodity prices.
//
// Layout: retail's -- no member is a std container, so every offset is retail's.

#include "Interface/EventHandler.h"
#include "Common/Graphics/SwappedMaterial.h"
#include "Interface/WinControl.h"

#include "Common/FLIDMaker.h" // ID_String

#include <stddef.h>
#include <stdint.h>

class NewsBroadcastProperties;
class CNNButtonControl;
class CNNStaticControl;
class CNNTextControl;
class CRichTextWin;
class CUIScroll;

class CNNNews : public CWinControl, public CEventHandler
{
public:
    // cdecl (Context): called when the window is closed by its button or USER_CANCEL. No writer
    // of +0x33c / +0x340 exists in freelancer.exe besides the ctor's zero.
    typedef void (*ResultCallback)(void* context);

    // FUN_004a3ff0.
    CNNNews();
    // FUN_004a4110 (FUN_004a40f0 the scalar deleting wrapper).
    ~CNNNews() override;

    // slot 9 LAB_004a4250 (RET 8) -- every control, the news, the ticker, the open sound,
    // Win3D's Create last.
    bool Create(CWin3D* newParent, void* data) override;
    // slot 11 LAB_004a5e50 -- the ticker scrolled by the frame time, then Win3D's Update.
    void Update() override;
    // slot 13 FUN_004a5d80 -- row layers and the box column, WinControl's Draw, then the button
    // montage flushed.
    void Draw() override;
    // slot 42 LAB_004a4d60 (RET 0xc) -- clicks (0x26), hover (0x2c / 0x2d), scroll (0x3e, which
    // falls into the hover walk), move (0x42), close (0x4e); returns 0.
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // Event::Handler face LAB_004a5f40 (RET 4) -- USER_STACKABLE_CANCEL (0x10) closes the window.
    bool OnEvent(unsigned msgID) override;

private:
    Vector m_BasePosition;               // +0x330 {0, -0.1, -1.498}, set by Create
    ResultCallback m_ResultCallback;      // +0x33c
    void* m_ResultContext;                 // +0x340
    wchar_t* m_TickerText;                 // +0x344 _wcsdup (CRT free)
    int* m_TickerWidths;                   // +0x348 operator_new(len * 4), a width per character
    int m_TickerLength;                    // +0x34c
    float m_TickerScroll;                  // +0x350 pixels into m_TickerText[m_TickerIndex]
    int m_TickerIndex;                     // +0x354 first character shown
    wchar_t m_TickerView[0x102];           // +0x358 the visible slice (0x100 chars + NUL)
    int m_MaterialGroup;                   // +0x55c MV_videoscreen.3db (FUN_0041c850); the ctor
                                         //        leaves it unwritten
    char* m_VideoTexture;                  // +0x560 malloc_strcpy of the swapped-in texture name
    SwappedMaterial m_VideoMaterial;      // +0x564 "MV_vidmaterial"
    int m_ScrollOffset;                    // +0x578 first item in row 0
    int Field_0x57c;                     // +0x57c zeroed by the ctor, LoadNews, Create and
                                         //        SetProperty 0x26, never read
    int m_Selected;                        // +0x580 item index, -1 none
    NewsBroadcastProperties* m_News;       // +0x584 new[] sorted copy of the bucket
    int m_NewsCount;                       // +0x588
    char const** m_IconPaths;              // +0x58c 7 mesh paths (operator_new(0x1c))
    unsigned m_IconPathCount;              // +0x590 7
    int m_IconIDs[7];                      // +0x594 the icons' tooltip ids
    unsigned Field_0x5b0;                // +0x5b0 not written or read by this class
    CNNButtonControl* m_CloseButton;        // +0x5b4 "NewsCloseButton"
    CNNTextControl* m_Ticker;               // +0x5b8 "NewsTicker"
    CNNStaticControl* m_HeadlineIcons[5];   // +0x5bc "NewsHeadlineIcon%d"
    CWinControl* m_IconFrames[5];           // +0x5d0 "NewsHeadlineIconFrame%d"
    CWinControl* m_HeadlineBoxes[5];        // +0x5e4 "NewsHeadlineBox%d"
    CNNTextControl* m_Headlines[5];         // +0x5f8 "NewsHeadlineHeadline%d"
    Vector m_HeadlinePositions[5];         // +0x60c each headline's position, from Create
    CUIScroll* m_Scroll;                    // +0x648 "NewsHeadlineScroll"
    CNNTextControl* m_StoryHeadline;        // +0x64c "NewsStoryHeadline"
    CRichTextWin* m_StoryText;              // +0x650 "NewsStoryText"
    unsigned Field_0x654;                // +0x654 not written or read by this class
    CNNStaticControl* m_StoryIcon;          // +0x658 "NewsStoryIcon"
    unsigned Field_0x65c;                // +0x65c not written or read by this class
    int m_Hovered;                         // +0x660 item index under the mouse, -1 none
    int m_Clicked;                         // +0x664 row last clicked, -1 none
    IDString m_OpenSound;                 // +0x668 "news_vendor_open"
    unsigned char m_OpenSoundPlaying;     // +0x66c
    CWinControl* m_Background;              // +0x670 "NewsBackground"

private:
    // FUN_004a4fd0 -- copy the current base's news: flag +9 first, then category 1, then flag
    // +8, then the rest; rows from the top, item 0 selected.
    void LoadNews();
    // FUN_004a5270 -- fill the five rows from m_ScrollOffset.
    void RefreshRows();
    // FUN_004a5580 -- the selected item's headline, story, logo texture and icon.
    void ShowSelected();
    // FUN_004a5890 -- the ticker text (flagged headlines, then commodity prices, repeated until
    // at least 0x80 characters), its character widths, then TickerShow(0, 0).
    void BuildTicker();
    // FUN_004a5ca0 (RET 8) -- the slice of the ticker that fits from Start, shifted by Offset.
    void TickerShow(int start, float offset);
    // The two FUN_00459950 calls on the selected item (Create, SetProperty 0x26).
    void RevealSelected();
    // Draw's `[this + Row*4 + 0x5d0]` / `+0x5e4` with Row outside 0..4 (a selection or hover
    // scrolled out of the rows): the dword that far from the array in retail's layout.
    uintptr_t RowDword(size_t arrayOffset, int index) const;

    struct LayoutCheck;

    // The icon mesh path and tooltip ids of a news category (the default ones past the table).
    void NewsIconFor(unsigned category, char const** outPath, int* outIDs) const;

    CNNNews(CNNNews const&) = delete;
    CNNNews& operator=(CNNNews const&) = delete;
};

struct CNNNews::LayoutCheck
{
    static_assert(offsetof(CNNNews, m_BasePosition) == 0x330, "NN_News +0x330");
    static_assert(offsetof(CNNNews, m_ResultCallback) == 0x33c, "NN_News +0x33c");
    static_assert(offsetof(CNNNews, m_TickerText) == 0x344, "NN_News +0x344");
    static_assert(offsetof(CNNNews, m_TickerView) == 0x358, "NN_News +0x358");
    static_assert(offsetof(CNNNews, m_MaterialGroup) == 0x55c, "NN_News +0x55c");
    static_assert(offsetof(CNNNews, m_VideoMaterial) == 0x564, "NN_News +0x564");
    static_assert(offsetof(CNNNews, m_ScrollOffset) == 0x578, "NN_News +0x578");
    static_assert(offsetof(CNNNews, m_News) == 0x584, "NN_News +0x584");
    static_assert(offsetof(CNNNews, m_IconIDs) == 0x594, "NN_News +0x594");
    static_assert(offsetof(CNNNews, m_CloseButton) == 0x5b4, "NN_News +0x5b4");
    static_assert(offsetof(CNNNews, m_HeadlineIcons) == 0x5bc, "NN_News +0x5bc");
    static_assert(offsetof(CNNNews, m_IconFrames) == 0x5d0, "NN_News +0x5d0");
    static_assert(offsetof(CNNNews, m_HeadlineBoxes) == 0x5e4, "NN_News +0x5e4");
    static_assert(offsetof(CNNNews, m_Headlines) == 0x5f8, "NN_News +0x5f8");
    static_assert(offsetof(CNNNews, m_HeadlinePositions) == 0x60c, "NN_News +0x60c");
    static_assert(offsetof(CNNNews, m_Scroll) == 0x648, "NN_News +0x648");
    static_assert(offsetof(CNNNews, m_Hovered) == 0x660, "NN_News +0x660");
    static_assert(offsetof(CNNNews, m_OpenSound) == 0x668, "NN_News +0x668");
    static_assert(offsetof(CNNNews, m_Background) == 0x670, "NN_News +0x670");
};
static_assert(sizeof(CNNNews) == 0x674, "retail NN_News is 0x674 bytes (operator_new 0x004a6038)");
