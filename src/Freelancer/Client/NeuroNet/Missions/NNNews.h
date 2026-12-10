// The news vendor of a base: five rows of the base's news, the selected item's headline and
// story, its icon, a video window showing the item's logo and a ticker of flagged headlines and
// the base's commodity prices.
//
// Retail: freelancer.exe, Client\nn\NN_NewsVendor.cpp, class NN_News.

#pragma once

// Five rows of the base's news (the LocationController's NewsBroadcastProperties bucket, copied
// and sorted once by LoadNews), a scroll bar, the selected item's headline and story, its icon, a
// video window whose material "MV_vidmaterial" gets the item's logo texture swapped in, and a
// ticker scrolling the flagged headlines and the base's commodity prices.
//
// Layout: retail's -- no member is a std container -- except that the port leaves out the unused
// members noted below.

#include "Interface/EventHandler.h"
#include "Common/Graphics/SwappedMaterial.h"
#include "Interface/WinControl.h"

#include "Common/FLIDMaker.h"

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
    // (context): called when the window is closed by its button or USER_STACKABLE_CANCEL.
    // Nothing sets m_ResultCallback or m_ResultContext besides the constructor's zero.
    typedef void (*ResultCallback)(void* context);

    CNNNews();
    ~CNNNews() override;

    // Every control, the news, the ticker, the open sound,
    // Win3D's Create last.
    bool Create(CWin3D* newParent, void* data) override;
    // The ticker scrolled by the frame time, then Win3D's Update.
    void Update() override;
    // Row layers and the box column, WinControl's Draw, then the button
    // montage flushed.
    void Draw() override;
    // Clicks (WIN_NOTIFY_CLICK), hover (WIN_NOTIFY_HIGHLIGHT / WIN_NOTIFY_UNHIGHLIGHT), scroll
    // (WIN_NOTIFY_SCROLL_VALUE, which falls into the hover walk), move
    // (WIN_PROP_PLACE_AT_OFFSET), close (WIN_PROP_CLOSE_FROM_OUTSIDE); returns 0.
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // The CEventHandler face: USER_STACKABLE_CANCEL closes the window.
    bool OnEvent(unsigned msgID) override;

private:
    // Member offsets in the comments are the original's; the port leaves out the unused members noted below.
    Vector m_BasePosition;               // +0x330 {0, -0.1, -1.498}, set by Create
    ResultCallback m_ResultCallback;      // +0x33c
    void* m_ResultContext;                 // +0x340
    wchar_t* m_TickerText;                 // +0x344 _wcsdup (CRT free)
    int* m_TickerWidths;                   // +0x348 operator_new(len * 4), a width per character
    int m_TickerLength;                    // +0x34c
    float m_TickerScroll;                  // +0x350 pixels into m_TickerText[m_TickerIndex]
    int m_TickerIndex;                     // +0x354 first character shown
    wchar_t m_TickerView[0x102];           // +0x358 the visible slice (0x100 chars + NUL)
    // +0x55c MV_videoscreen.3db's material group; the ctor leaves it unwritten
    int m_MaterialGroup;
    char* m_VideoTexture;                  // +0x560 MallocStrcpy of the swapped-in texture name
    SwappedMaterial m_VideoMaterial;      // +0x564 "MV_vidmaterial"
    int m_ScrollOffset;                    // +0x578 first item in row 0
    // The original has an int here (+0x57c) that the constructor, LoadNews(), Create() and
    // SetProperty 0x26 zero; nothing reads it.
    int m_Selected;                        // +0x580 item index, -1 none
    NewsBroadcastProperties* m_News;       // +0x584 new[] sorted copy of the bucket
    int m_NewsCount;                       // +0x588
    char const** m_IconPaths;              // +0x58c 7 mesh paths (operator_new(0x1c))
    unsigned m_IconPathCount;              // +0x590 7
    int m_IconIDs[7];                      // +0x594 the icons' tooltip ids
    // The original has a dword here (+0x5b0) that nothing writes or reads.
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
    // The original has a dword here (+0x654) that nothing writes or reads.
    CNNStaticControl* m_StoryIcon;          // +0x658 "NewsStoryIcon"
    // The original has a dword here (+0x65c) that nothing writes or reads.
    int m_Hovered;                         // +0x660 item index under the mouse, -1 none
    int m_Clicked;                         // +0x664 row last clicked, -1 none
    IDString m_OpenSound;                 // +0x668 "news_vendor_open"
    unsigned char m_OpenSoundPlaying;     // +0x66c
    CWinControl* m_Background;              // +0x670 "NewsBackground"

private:
    // Copy the current base's news: Autoselect items first, then NEWS_ICON_CRITICAL ones, then
    // Breaking ones, then the rest; rows from the top, item 0 selected.
    void LoadNews();
    // Fill the five rows from m_ScrollOffset.
    void RefreshRows();
    // The selected item's headline, story, logo texture and icon.
    void ShowSelected();
    // The ticker text (flagged headlines, then commodity prices, repeated until
    // at least 0x80 characters), its character widths, then TickerShow(0, 0).
    void BuildTicker();
    // The slice of the ticker that fits from start, shifted by offset.
    void TickerShow(int start, float offset);
    // The two KnowledgeMapRevealFmtStr calls on the selected item (Create, a click).
    void RevealSelected();
    // The control of a row in a column of row controls, null for a row outside 0..4.
    static CWinControl* RowControl(CWinControl* const (&column)[5], int row);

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
};
