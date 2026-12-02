// The PAGE_*.txt layout descriptor: the list of widget entries a page file parses into, kept by
// every PAGE screen and loaded on demand.
//
// Retail: freelancer.exe, the PAGE_*.txt loader (FUN_00592230).

#pragma once

// Retail layout: +0x00 the entry list in file order, +0x0c UIPageData (what MasterWin keeps at
// +0x84), +0x14 the set of every operator-new block the loader made (deleted on reload and on
// destruction). The port keeps the same three members with std containers.

#include <list>
#include <set>

// One widget line -- retail operator new(0x20).
struct UIWidgetEntry
{
    char* typeName;          // +0x00  "UIStaticText", ... (WINFACTORY class key)
    void* payload;           // +0x04  type-specific blob (FUiPayload*)
    char* instanceName;      // +0x08  nickname; key of the UIPage::Page name map
    float left;              // +0x0C  1st float -- translation X in Page::Instantiate
    float top;               // +0x10  2nd float -- translation Y
    float right;             // +0x14  3rd float -- also payload +0x00
    float bottom;            // +0x18  4th float -- also payload +0x04
    // +0x1C -- child entry array (null-terminated) walked by Instantiate's recursion. The
    // loader always writes 0 here.
    UIWidgetEntry** nestedChildren;
};

static_assert(sizeof(void*) != 4 || sizeof(UIWidgetEntry) == 0x20, "UIWidgetEntry is 0x20");

// UIStaticText / UITextEdit payload — operator_new(0x0C)
struct UIPayloadText
{
    float right;             // +0x00 3rd float
    float bottom;            // +0x04 4th float
    wchar_t* captionUTF16;   // +0x08 optional "%[^"]" caption, each byte MOVSX-widened
};

// UITextMsgButton payload — operator_new(0x18)
struct UIPayloadTextMsgButton
{
    float right;             // +0x00
    float bottom;            // +0x04
    wchar_t* captionUTF16;   // +0x08 MOVSX-widened caption
    int extraInt;            // +0x0C ftol of the float after the caption
    int extraID;             // +0x10 trailing %d (0 when absent)
    char* styleName;         // +0x14 "<none>" → nullptr; "" / "<default>" → g_UIPageDefaultStyle;
                             //       anything else → a copy
};

// UIListBox / UIWinDeform / UIRichTextWin / UIShipViewControl — operator_new(0x08)
struct UIPayloadBounds
{
    float right;             // +0x00
    float bottom;            // +0x04
};

// UIWinObject payload — operator_new(0x10)
struct UIPayloadWinObject
{
    float right;             // +0x00
    float bottom;            // +0x04
    char* extraName;         // +0x08 trailing %s (mesh path)
    float extraFloat;        // +0x0C 5th float
};

// UITable / UIFastTable payload — operator_new(0x10)
struct UIPayloadTable
{
    float right;             // +0x00
    float bottom;            // +0x04
    int int5;                // +0x08 ftol(5th float) -- the row count
    int int6;                // +0x0C ftol(6th float) -- the column count
};

// UIScroll / UICycle payload — operator_new(0x1C)
struct UIPayloadScrollCycle
{
    float right;             // +0x00
    float bottom;            // +0x04
    float extra0;            // +0x08 5th float
    float extra1;            // +0x0C 6th float
    float extra2;            // +0x10 7th float
    float extra3;            // +0x14 8th float
    unsigned char flag;      // +0x18 trailing %d != 0 (0 when absent)
    unsigned char pad[3];
};

// What GetPageData returns (&desc+0x0c) and UIPage::MasterWin keeps at +0x84.
struct UIPageData
{
    // +0x00 1.3333f after a successful load, else 0; CreatePage copies it into UIPage::Page+0x18.
    float aspect;
    UIWidgetEntry** entries;       // +0x04 null-terminated copy of the list, or null
};

// Retail .data s_<default>_006155f0 — the shared styleName for "" and "<default>".
extern char g_UIPageDefaultStyle[];

class UIPageDesc
{
public:
    UIPageDesc();
    // FUN_00592080 -- every tracked block is deleted, then the containers go.
    ~UIPageDesc();

    // FUN_00592230 -- returns the retail success byte.
    bool LoadFromFile(char const* fullPath);

    // FUN_00594580.
    UIPageData* GetPageData() { return &m_Data; }

    unsigned GetEntryCount() const { return (unsigned)m_EntryList.size(); }

private:
    // FUN_00594540 -- delete every tracked block and erase it from the set.
    void ClearAllocations();
    // operator new, recorded in Allocations.
    void* TrackedNew(unsigned size);
    char* TrackedDup(char const* src);
    wchar_t* TrackedWiden(char const* src);
    UIWidgetEntry* NewEntry(char const* type, char const* name, float left, float top,
                             float right, float bottom);
    // The repeated per-type branches of FUN_00592230 (same code in retail for each listed
    // type); null on a field-count miss.
    UIWidgetEntry* ParseBoundsLine(char const* line, char* type, char* name);
    UIWidgetEntry* ParseTableLine(char const* line, char* type, char* name);
    UIWidgetEntry* ParseScrollCycleLine(char const* line, char* type, char* name);

    std::list<UIWidgetEntry*> m_EntryList;  // retail +0x00
    UIPageData m_Data;                      // retail +0x0c
    std::set<void*> m_Allocations;           // retail +0x14

    UIPageDesc(UIPageDesc const&) = delete;
    UIPageDesc& operator=(UIPageDesc const&) = delete;
};
