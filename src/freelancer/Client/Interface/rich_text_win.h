// BaseRichTextWin, RichTextWin and RichTextEditWin: a WinControl that lays a RenderDisplayList
// out into a GDI memory DC through a DeviceTRC, copies the 16-bit DIB into an IBigImage2 and
// draws that image over the control's projected screen rectangle.
// RTTI .?AVBaseRichTextWin@@ : WinControl, .?AVRichTextWin@@ : BaseRichTextWin.
//
// Retail: freelancer.exe, Client\...\RichDisplay.cpp.

#pragma once

// BaseRichTextWin: ctor FUN_005793e0, dtor FUN_00579620 (scalar deleting FUN_00579600),
// vftable 0x005e459c (47 slots) + IDataViewOwner face 0x005e4590. Overrides of WinControl:
//   0 FUN_00579600, 4 LAB_0057aa80 HitTest, 5 FUN_0057b0a0 SetPosition, 9 FUN_0057a810 Create,
//   11 FUN_0057b0e0 Update, 12 LAB_0057b140 UpdateInactive, 13 FUN_0057ab10 Draw,
//   23 FUN_0057afd0 ProcessMessage, 42 LAB_0057ebb0 SetProperty;
// own slots 45 FUN_004b6c50 Relayout (MOV AL,1) and 46 LAB_005798a0 GetToolTipHoverInfo.
// Direct subclasses: RichTextWin, UIFastTable (0x005e511c).
//
// RichTextWin: ctor FUN_0057b1b0, dtor FUN_0057b260 (scalar deleting FUN_0057b240),
// vftable 0x005e476c (48 slots) + face 0x005e4760. Overrides: 0 FUN_0057b240,
// 9 FUN_0057b5a0 Create, 11 FUN_0057b530 Update, 45 LAB_0057b320 Relayout;
// own slot 47 FUN_0057b7b0 CreateWithText.
// Subclasses: RichTextEditWin (0x005e4844), MsgWin (0x005cffc4), UIRichTextWin (0x005e58d4),
// UITextMsgButton (0x005e5af4).
//
// BaseRichTextWin layout (after WinControl's 0x32c):
//   +0x32c DebugWindow* -- only the ctor (0) and the dtor/Create null tests touch it; the
//          DebugWindow vftable 0x005e465c is installed nowhere but in the dtor, so no
//          DebugWindow is ever built and every branch on it is dead
//   +0x330 / +0x334 width / height in the control's local units (Create: 0.4 / 0.3)
//   +0x338..+0x344 the two corners (0,0,0) and (w,-h,0) in world space (FUN_00579e90)
//   +0x348..+0x354 their screen rectangle left, top, right, bottom
//   +0x358 / +0x35c pixel width / height (right - left, bottom - top)
//   +0x360 / +0x364 scroll x / y in pixels
//   +0x368 RenderDisplayList -- constructed and destroyed only; no BaseRichTextWin or
//          RichTextWin code reads it
//   +0x374 RenderDisplayList -- LayoutRichText output, executed by Draw
//   +0x380 laid-out height in pixels
//   +0x384 DeviceTRC (0x50)
//   +0x3d4 GDI surface {HDC, HBITMAP, previous object, width, height} (FUN_00579390 frees it)
//   +0x3e8 DIB pitch, +0x3ec IBigImage2*
//   +0x3f0 vertical UIScroll ("ScrollV_%d"), +0x3f4 horizontal UIScroll (never created here)
//   +0x3f8 scrollbar width 0.02f, +0x3fc scrollbar gap 0.002f
//   +0x400 layout dirty, +0x401 surface dirty, +0x402 draw the debug frame,
//   +0x403 frame RGBA (DAT_00615170: 00 ff 00 ff), +0x407 automatic vertical scrollbar
//   +0x408 vertical alignment 0..3
//   +0x40c ToolTipHoverInfo (0x64), key (+0x40c) = this
//   +0x470 feed the ToolTip on hover, +0x471 never hit, +0x472 skip the image upload
//   +0x474 image alpha (1.0f), +0x478 keep scrolled to the end
//   +0x47c attach offset[3] (added to every SetPosition)
//   size 0x488
// RichTextWin adds +0x488 RenderDisplayList (the source), +0x494 LayoutRichText's last
// argument (ctor 1); size 0x498.

#include "Interface/event_handler.h"
#include "Interface/tooltip_hover.h"
#include "Interface/wincontrol_base.h"

#include "common_text.h"
#include "ximage.h"

#include <set>
#include <stddef.h>
#include <stdint.h>
#include <vector>
#include <windows.h>

class CUIScroll;
struct CFLIMEInputBox;

// RTTI .?AVDebugWindow@@, vftable 0x005e465c -- never constructed (see +0x32c above).
struct DebugWindow;

// BaseRichTextWin +0x3d4 -- the memory DC, its bitmap and the object it replaced.
struct RichTextSurface
{
    HDC m_Dc;                  // +0x00
    HBITMAP m_Bitmap;          // +0x04
    HGDIOBJ m_PreviousObject;  // +0x08
    int m_Width;               // +0x0c
    int m_Height;              // +0x10

    // FUN_00579390 (thiscall) -- the replaced object selected back, the bitmap and the DC
    // deleted, all five fields reset (sizes -1).
    void Release();
};

// BaseRichTextWin::m_AlignMode (SetAlignMode): where the text sits vertically in the window.
enum RichTextAlign
{
    RICH_ALIGN_SCROLL = 0,    // the vertical scroll position decides
    RICH_ALIGN_TOP = 1,       // origin 0
    RICH_ALIGN_MIDDLE = 2,    // the layout centred
    RICH_ALIGN_BOTTOM = 3     // the layout end at the window bottom
};

class CBaseRichTextWin : public CWinControl  // retail: BaseRichTextWin
{
public:
    // FUN_005793e0
    CBaseRichTextWin();
    // FUN_00579620
    ~CBaseRichTextWin() override;

    // slot 4 LAB_0057aa80
    bool HitTest(Vector const* ray) override;
    // slot 5 FUN_0057b0a0
    void SetPosition(Vector const* newPosition) override;
    // slot 9 FUN_0057a810
    bool Create(CWin3D* newParent, void* data) override;
    // slot 11 FUN_0057b0e0
    void Update() override;
    // slot 12 LAB_0057b140
    void UpdateInactive() override;
    // slot 13 FUN_0057ab10
    void Draw() override;
    // slot 23 FUN_0057afd0 -- 0xf005 from the scrollbars
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    // slot 42 LAB_0057ebb0 -- property 6 sets the attach offset
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // slot 45 (+0xb4) FUN_004b6c50 -- MOV AL,1
    virtual bool Relayout();
    // slot 46 (+0xb8) LAB_005798a0 -- &+0x40c
    virtual ToolTipHoverInfo* GetToolTipHoverInfo();

    // FUN_00579860 (RET 4)
    void SetDrawFrame(bool draw);
    // FUN_00579870 (RET 4)
    void SetFrameColor(unsigned long const* rgba);
    // FUN_00579880 (RET 4)
    void SetNeverHit(bool never);
    // FUN_00579890 (RET 4)
    void SetToolTipEnabled(bool enabled);
    // FUN_005798b0 (RET 8)
    void SetScrollOrigin(int scrollX, int scrollY);
    // FUN_00579970 (RET 8)
    void GetScrollOrigin(int* outScrollX, int* outScrollY);
    // FUN_005799f0 (RET 4)
    void SetAutoScrollbar(bool autoFlag);
    // FUN_00579a10
    void ScrollToEnd();
    // FUN_00579a40
    void ScrollToTop();
    // FUN_00579a50 (RET 4)
    void SetKeepScrolledToEnd(bool keep);
    // FUN_00579a60 (RET 4)
    void SetAlignMode(int mode);
    // FUN_00579a90 (RET 4)
    void SetSkipUpload(bool skip);
    // FUN_00579aa0 -- build the "ScrollV_%d" UIScroll beside the text.
    CUIScroll* CreateScrollBarV();
    // FUN_00579bd0 (RET 4)
    void ShowScrollBarV(bool show);
    // FUN_00579c30
    float GetScrollBarGap();
    // FUN_00579c40 (RET 4)
    void SetAttachOffset(Vector const* newOffset);
    // FUN_00579cc0 (RET 8)
    void SetNormSize(float width, float height);
    // FUN_00579e90 -- project the control, then (re)build the DC, bitmap and image.
    void EnsureSurface();
    // FUN_0057a610
    CDeviceTRC* GetDeviceTRC();
    // FUN_0057a620 (RET 8)
    void MarkDirty(bool surface, bool layout);
    // FUN_0057a680
    void RebuildLayoutIfDirty();

    DebugWindow* m_DebugWin;              // +0x32c
    float m_NormWidth;                    // +0x330
    float m_NormHeight;                   // +0x334
    float m_WorldRect[4];                 // +0x338
    int m_ScreenRect[4];                  // +0x348
    int m_PixelWidth;                     // +0x358
    int m_PixelHeight;                    // +0x35c
    int m_ScrollX;                        // +0x360
    int m_ScrollY;                        // +0x364
    RenderDisplayList m_List368;          // +0x368
    RenderDisplayList m_LayoutList;       // +0x374
    int m_LayoutHeight;                   // +0x380
    CDeviceTRC m_Trc;                      // +0x384
    RichTextSurface m_Surface;           // +0x3d4
    int m_Pitch;                          // +0x3e8
    IBigImage2* m_Image;                  // +0x3ec
    CUIScroll* m_ScrollBarV;               // +0x3f0
    CUIScroll* m_ScrollBarH;               // +0x3f4
    float m_ScrollBarWidth;               // +0x3f8
    float m_ScrollBarGap;                 // +0x3fc
    unsigned char m_LayoutDirty;         // +0x400
    unsigned char m_SurfaceDirty;        // +0x401
    unsigned char m_DrawFrame;           // +0x402
    unsigned char m_FrameColor[4];        // +0x403
    unsigned char m_AutoScrollbar;       // +0x407
    int m_AlignMode;                      // +0x408
    ToolTipHoverInfo m_HoverInfo;        // +0x40c
    unsigned char m_ToolTipEnabled;      // +0x470
    unsigned char m_NeverHit;            // +0x471
    unsigned char m_SkipUpload;          // +0x472
    unsigned char Pad473;               // +0x473
    float m_Alpha;                        // +0x474
    unsigned char m_KeepScrolledToEnd;   // +0x478
    unsigned char Pad479[3];            // +0x479
    Vector m_AttachOffset;              // +0x47c

protected:
    // The ToolTip half of Update / UpdateInactive.
    void FeedToolTipIfHovered();

private:
    CBaseRichTextWin(CBaseRichTextWin const&) = delete;
    CBaseRichTextWin& operator=(CBaseRichTextWin const&) = delete;
};

static_assert(sizeof(CBaseRichTextWin) == 0x488, "retail CBaseRichTextWin is 0x488 bytes");
static_assert(offsetof(CBaseRichTextWin, m_NormWidth) == 0x330, "CBaseRichTextWin +0x330");
static_assert(offsetof(CBaseRichTextWin, m_WorldRect) == 0x338, "CBaseRichTextWin +0x338");
static_assert(offsetof(CBaseRichTextWin, m_ScreenRect) == 0x348, "CBaseRichTextWin +0x348");
static_assert(offsetof(CBaseRichTextWin, m_PixelWidth) == 0x358, "CBaseRichTextWin +0x358");
static_assert(offsetof(CBaseRichTextWin, m_List368) == 0x368, "CBaseRichTextWin +0x368");
static_assert(offsetof(CBaseRichTextWin, m_LayoutList) == 0x374, "CBaseRichTextWin +0x374");
static_assert(offsetof(CBaseRichTextWin, m_Trc) == 0x384, "CBaseRichTextWin +0x384");
static_assert(offsetof(CBaseRichTextWin, m_Surface) == 0x3d4, "CBaseRichTextWin +0x3d4");
static_assert(offsetof(CBaseRichTextWin, m_Image) == 0x3ec, "CBaseRichTextWin +0x3ec");
static_assert(offsetof(CBaseRichTextWin, m_ScrollBarV) == 0x3f0, "CBaseRichTextWin +0x3f0");
static_assert(offsetof(CBaseRichTextWin, m_LayoutDirty) == 0x400, "CBaseRichTextWin +0x400");
static_assert(offsetof(CBaseRichTextWin, m_FrameColor) == 0x403, "CBaseRichTextWin +0x403");
static_assert(offsetof(CBaseRichTextWin, m_AlignMode) == 0x408, "CBaseRichTextWin +0x408");
static_assert(offsetof(CBaseRichTextWin, m_HoverInfo) == 0x40c, "CBaseRichTextWin +0x40c");
static_assert(offsetof(CBaseRichTextWin, m_ToolTipEnabled) == 0x470, "CBaseRichTextWin +0x470");
static_assert(offsetof(CBaseRichTextWin, m_Alpha) == 0x474, "CBaseRichTextWin +0x474");
static_assert(offsetof(CBaseRichTextWin, m_AttachOffset) == 0x47c, "CBaseRichTextWin +0x47c");

class CRichTextWin : public CBaseRichTextWin  // retail: RichTextWin
{
public:
    // FUN_0057b1b0
    CRichTextWin();
    // FUN_0057b260
    ~CRichTextWin() override;

    // slot 9 FUN_0057b5a0
    bool Create(CWin3D* newParent, void* data) override;
    // slot 11 FUN_0057b530
    void Update() override;
    // slot 45 LAB_0057b320 -- LayoutRichText(+0x384, +0x488, width - 4, +0x374, 2, 0, 0,
    // &+0x380, +0x494)
    bool Relayout() override;
    // slot 47 (+0xbc) FUN_0057b7b0 (RET 0x10) -- Create, the size, then one TextNode.
    virtual void CreateWithText(CWin3D* newParent, wchar_t const* text, float width,
                                float height);

    // FUN_0057b370
    void ClearContent();
    // FUN_0057b3e0 (RET 4) -- append a clone of every node of Source.
    void AppendContent(RenderDisplayList const& source);
    // FUN_0057b470 (RET 4) -- append a clone of Node.
    void AppendNode(CRDLNode const& node);
    // FUN_0057b520 (RET 4)
    void SetLayoutFlag(bool flag);

    RenderDisplayList m_Content;          // +0x488
    unsigned char m_LayoutFlag;           // +0x494
    unsigned char Pad495[3];            // +0x495

private:
    CRichTextWin(CRichTextWin const&) = delete;
    CRichTextWin& operator=(CRichTextWin const&) = delete;
};

static_assert(sizeof(CRichTextWin) == 0x498, "UIRichTextWin allocates 0x498 (FUN_0059cbd0)");
static_assert(offsetof(CRichTextWin, m_Content) == 0x488, "CRichTextWin +0x488");
static_assert(offsetof(CRichTextWin, m_LayoutFlag) == 0x494, "CRichTextWin +0x494");

// Retail RichTextEditWin (RTTI .?AVRichTextEditWin@@ : RichTextWin, Event::Handler), the
// editable rich text box. ctor FUN_0057b8d0, scalar deleting dtor FUN_0057bb10, vftable
// 0x005e4844 (53 slots) + IDataViewOwner face 0x005e4838 + Event::Handler face 0x005e4830 at
// +0x498 (one slot, LAB_0057c930). Overrides of RichTextWin: 0 FUN_0057bb10,
// 11 FUN_0057c360 Update, 13 FUN_0057c440 Draw, 19 FUN_0057d1d0 MouseEvent; own slots
// 48 FUN_0057c330, 49 FUN_0057c9b0, 50 FUN_0057ceb0, 51 / 52 FUN_00401e90 (RET).
// Subclasses: UITextEdit (0x005e5bd4), ChatTextInputDisplay (0x005cfec4).
// The factory is WINFACTORY<RichTextEditWin> "RichTextEditWin" (DAT_0067c414).
//
// How it edits: the text is a vector of 0xc-byte cells (+0x4c4) -- a character and the text
// attributes it was typed with. Every change rebuilds the source list (+0x488) as two
// references, one to the prefix list (+0x4dc) and one to the generated text list (+0x4e8), which
// FUN_0057d330 refills: a TRANode at every attribute change (or one reference to +0x4fc when the
// fixed-style flag +0x4f8 is set) and a TextNode per run ('*' each in password mode). Keys and
// characters arrive through the Event::Handler face (+0x498) as events 1 and 2 while the box is
// the input focus (Activate FUN_0057c750); an IME box (FLImeInputBox, +0x52c) exists only while
// an IMEFocus singleton does.
//
// The retail layout is kept in the comments; the port holds the containers as STL members, so
// the object is larger than retail's 0x530.
//   +0x498 Event::Handler, +0x49c caret, +0x4a0 / +0x4a4 (see below), +0x4a8 4,
//   +0x4ac caret shown, +0x4b0 caret timer, +0x4b4 caret period (0.5f), +0x4b8 caret RGBA,
//   +0x4bc caret height scale (1.0f), +0x4c0 editable, +0x4c4 cells, +0x4d4 current attributes
//   (TRA DAT_0067c40c, static init LAB_0057b8b0: 00 ff ff ff), +0x4dc prefix list, +0x4e8 text
//   list, +0x4f4 allowed formatting, +0x4f8 fixed style, +0x4fc fixed-style list, +0x508
//   password mode, +0x50c case mode, +0x510 max length, +0x514 set<wchar_t> filter,
//   +0x528 replacement character ('_'), +0x52a filter is an allow list, +0x52b IME enabled,
//   +0x52c FLImeInputBox*.

// RichTextEditWin::m_CaseMode (SetCaseMode): the case typed and set characters are folded to.
enum RichTextCase
{
    RICH_CASE_KEEP = 0,
    RICH_CASE_UPPER = 1,
    RICH_CASE_LOWER = 2
};

// +0x4c4 element (0xc bytes in retail: the character, two bytes of padding and an 8-byte
// TextRenderAttributes of which every copy moves only the first dword).
struct RichEditCell
{
    wchar_t ch;                     // +0x00
    TextRenderAttributes attr;      // +0x04
};

class CRichTextEditWin : public CRichTextWin, public CEventHandler  // retail: RichTextEditWin
{
public:
    // FUN_0057b8d0
    CRichTextEditWin();
    // FUN_0057bbf0 (scalar deleting FUN_0057bb10)
    ~CRichTextEditWin() override;

    // slot 11 FUN_0057c360 -- the source list animated, the ToolTip feed, Win3D's child walk,
    // then the caret blink.
    void Update() override;
    // slot 13 FUN_0057c440 -- BaseRichTextWin's draw, the IME box resized, then the caret line.
    void Draw() override;
    // slot 19 LAB_0057d1d0 -- a parent takes the event, else WinControl's FUN_005a0650
    bool MouseEvent(Win3DMouseEvent const* event) override;
    // slot 48 (+0xc0) FUN_0057c330 (RET 0xc) -- Create (slot 9) with no data, then the size.
    virtual void CreateSized(CWin3D* newParent, float width, float height);
    // slot 49 (+0xc4) FUN_0057c9b0 (RET 4) -- event 1, a key.
    virtual bool OnKeyDown(HUDCmdRecord const* record);
    // slot 50 (+0xc8) LAB_0057ceb0 (RET 4) -- event 2, a character.
    virtual bool OnChar(HUDCmdRecord const* record);
    // slot 51 (+0xcc) FUN_00401e90 -- RET; Activate's tail call.
    virtual void OnActivated();
    // slot 52 (+0xd0) FUN_00401e90 -- RET; Deactivate's first call.
    virtual void OnDeactivating();

    // Event::Handler slot 0 FUN_0057c930 (RET 4, this = the +0x498 face).
    bool OnEvent(unsigned msgID) override;

    // FUN_0057bdb0 (RET 4) -- a negative count is ignored.
    void SetMaxLength(int maxChars);
    // FUN_0057bdd0 (RET 4) -- +0x4f8; a change rebuilds the display.
    void SetFixedStyle(bool fixed);
    // FUN_0057be00 (RET 4) -- +0x508; a change rebuilds the display.
    void SetPasswordMode(bool password);
    // FUN_0057be30 (RET 4) -- +0x52b, and the IME box built or destroyed with it.
    void SetIMEEnabled(bool enabled);
    // FUN_0057bfa0 (RET 4)
    void SetEditable(bool newEditable);
    // FUN_0057bff0 -- every cell dropped, caret 0, display rebuilt, the IME box rebuilt.
    void ClearText();
    // FUN_0057c0e0 (RET 8) -- replace the text; Attr null means the current attributes.
    void SetText(wchar_t const* text, TextRenderAttributes const* attr);
    // FUN_0057c2c0 (RET 8) -- copy the first min(count, MaxChars - 1) characters and a
    // terminator. Returns the number written including the terminator, or the cell count when
    // MaxChars <= 0 (then nothing is written).
    int GetText(wchar_t* buffer, int maxChars);
    // FUN_0057c750 -- shown, input focus, events 1 / 2 (and 0xf while read-only), IME focus.
    void Activate();
    // FUN_0057c7d0 (RET 4)
    void Deactivate(bool hide);
    // FUN_0057c840 (RET 4) -- 0 as typed, 1 upper case, 2 lower case.
    void SetCaseMode(int mode);
    // FUN_0057c850 (RET 4)
    void SetFilterIsAllowList(bool allowList);
    // FUN_0057c860 (RET 8) -- insert Count characters into the filter set, last one first.
    void AddFilterChars(wchar_t const* chars, int count);
    // FUN_0057c920 (RET 4)
    void SetReplacementChar(wchar_t ch);
    // FUN_0057d330
    void RebuildDisplay();
    // FUN_0057d6a0 (RET 4) -- clamp to 0..count, then take the attributes of the cell before it.
    void SetCaret(int position);

    int m_Caret;                          // +0x49c
    // +0x4a0 / +0x4a4 -- always written together with the caret (SetText, ClearText); every edit
    // path (FUN_0057c9b0, LAB_0057ceb0) requires them equal. Writers: the ctor, FUN_0057be30,
    // FUN_0057bff0 (0) and FUN_0057c0e0 (the count); none stores two different values.
    int m_SelectionStart;                 // +0x4a0 selection start: collapsed to the caret with +0x4a4; key / char edits
                                        // run only when it is empty
    int m_SelectionEnd;                   // +0x4a4 selection end: see m_SelectionStart
    int Field_0x4a8;                    // +0x4a8 -- ctor 4; nothing in this class reads it
    unsigned char m_CaretVisible;        // +0x4ac
    float m_CaretTimer;                   // +0x4b0
    float m_CaretPeriod;                  // +0x4b4
    unsigned char m_CaretColor[4];        // +0x4b8 -- RGBA for Win3DColor4Ubv
    float m_CaretHeightScale;             // +0x4bc
    unsigned char m_Editable;            // +0x4c0
    std::vector<RichEditCell> m_Cells;   // +0x4c4
    TextRenderAttributes m_CurrentAttr;   // +0x4d4
    RenderDisplayList m_Prefix;           // +0x4dc
    RenderDisplayList m_TextDisplay;      // +0x4e8
    int m_FormatMask;                     // +0x4f4 -- bit 0 bold, 1 italic, 2 underline, 0xf8 size
    unsigned char m_FixedStyleFlag;          // +0x4f8
    RenderDisplayList m_FixedStyle;       // +0x4fc
    unsigned char m_PasswordMode;        // +0x508
    int m_CaseMode;                       // +0x50c
    int m_MaxLength;                      // +0x510 -- 0 = no limit
    std::set<wchar_t> m_FilterChars;      // +0x514
    wchar_t m_ReplacementChar;            // +0x528
    unsigned char m_FilterIsAllowList;   // +0x52a
    unsigned char m_IMEEnabled;          // +0x52b
    CFLIMEInputBox* m_IMEBox;              // +0x52c

protected:
    // FUN_0057d1f0 (RET 8) -- a TextNode of Count cells from Start ('*' each in password mode)
    // appended to the text list.
    void AppendTextRun(int start, int count);
    // The bounded advance every edit spells inline: begin() moved Position cells, stopping at
    // end(); a Position <= 0 stays at begin().
    int ClampedCellIndex(int position) const;

private:
    CRichTextEditWin(CRichTextEditWin const&) = delete;
    CRichTextEditWin& operator=(CRichTextEditWin const&) = delete;
};
