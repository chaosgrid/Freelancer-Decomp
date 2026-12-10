// CBaseRichTextWin, CRichTextWin and CRichTextEditWin: a CWinControl that lays a
// RenderDisplayList out into a GDI memory DC through a CDeviceTRC, copies the 16-bit DIB into an
// IBigImage2 and draws that image over the control's projected screen rectangle.
//
// Retail: freelancer.exe, Client\Interface\RichDisplay.cpp.

#pragma once

// CBaseRichTextWin's direct subclasses are CRichTextWin and CUIFastTable. CRichTextWin's are
// CRichTextEditWin, CMsgWin, CUIRichTextWin and CUITextMsgButton.

#include "Interface/EventHandler.h"
#include "ToolTipHoverInfo.h"
#include "Interface/WinControl.h"

#include "Common/RenderDisplayList.h"
#include "XImage/XImage.h"

#include <set>
#include <stddef.h>
#include <stdint.h>
#include <vector>
#include <windows.h>

class CUIScroll;
struct CFLIMEInputBox;

// Never constructed (see CBaseRichTextWin::m_DebugWin).
struct DebugWindow;

// CBaseRichTextWin::m_Surface -- the memory DC, its bitmap and the object it replaced.
struct RichTextSurface
{
    HDC Dc;
    HBITMAP Bitmap;
    HGDIOBJ PreviousObject;
    int Width;
    int Height;

    // The replaced object selected back, the bitmap and the DC
    // deleted, all five fields reset (sizes -1).
    void Release();
};

// CBaseRichTextWin::m_AlignMode (SetAlignMode): where the text sits vertically in the window.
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
    CBaseRichTextWin();
    ~CBaseRichTextWin() override;

    bool HitTest(Vector const* ray) override;
    void SetPosition(Vector const* newPosition) override;
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void UpdateInactive() override;
    void Draw() override;
    // WIN_MSG_SCROLL from the scrollbars
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    // WIN_PROP_OFFSET sets the attach offset
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // Returns true.
    virtual bool Relayout();
    virtual ToolTipHoverInfo* GetToolTipHoverInfo();

    void SetDrawFrame(bool draw);
    void SetFrameColor(unsigned long const* rgba);
    void SetNeverHit(bool never);
    void SetToolTipEnabled(bool enabled);
    void SetScrollOrigin(int scrollX, int scrollY);
    void GetScrollOrigin(int* outScrollX, int* outScrollY);
    void SetAutoScrollbar(bool autoFlag);
    void ScrollToEnd();
    void ScrollToTop();
    void SetKeepScrolledToEnd(bool keep);
    void SetAlignMode(int mode);
    void SetSkipUpload(bool skip);
    // Build the "ScrollV_%d" CUIScroll beside the text.
    CUIScroll* CreateScrollBarV();
    void ShowScrollBarV(bool show);
    float GetScrollBarGap();
    void SetAttachOffset(Vector const* newOffset);
    void SetNormSize(float width, float height);
    // Project the control, then (re)build the DC, bitmap and image.
    void EnsureSurface();
    CDeviceTRC* GetDeviceTRC();
    void MarkDirty(bool surface, bool layout);
    void RebuildLayoutIfDirty();

protected:
    // Only the constructor (null) and the null tests of the destructor and Create touch it; no
    // DebugWindow is ever built, so every branch on it is dead.
    DebugWindow* m_DebugWin;
    float m_NormWidth;
    float m_NormHeight;
    float m_WorldRect[4];
    int m_ScreenRect[4];
    int m_PixelWidth;
    int m_PixelHeight;
    int m_ScrollX;
    int m_ScrollY;
    // Constructed and destroyed only; nothing reads it.
    RenderDisplayList m_List368;
    RenderDisplayList m_LayoutList;
    int m_LayoutHeight;
    CDeviceTRC m_Trc;
    RichTextSurface m_Surface;
    int m_Pitch;
    IBigImage2* m_Image;
    CUIScroll* m_ScrollBarV;
    CUIScroll* m_ScrollBarH;
    float m_ScrollBarWidth;
    float m_ScrollBarGap;
    unsigned char m_LayoutDirty;
    unsigned char m_SurfaceDirty;
    unsigned char m_DrawFrame;
    unsigned char m_FrameColor[4];
    unsigned char m_AutoScrollbar;
    int m_AlignMode;
    ToolTipHoverInfo m_HoverInfo;
    unsigned char m_ToolTipEnabled;
    unsigned char m_NeverHit;
    unsigned char m_SkipUpload;
    float m_Alpha;
    unsigned char m_KeepScrolledToEnd;
    Vector m_AttachOffset;

    // The ToolTip half of Update / UpdateInactive.
    void FeedToolTipIfHovered();

private:
    CBaseRichTextWin(CBaseRichTextWin const&) = delete;
    CBaseRichTextWin& operator=(CBaseRichTextWin const&) = delete;
};

class CRichTextWin : public CBaseRichTextWin  // retail: RichTextWin
{
public:
    CRichTextWin();
    ~CRichTextWin() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    // LayoutRichText(m_Trc, m_Content, width - 4, m_LayoutList, 2, 0, 0,
    // &m_LayoutHeight, m_LayoutFlag)
    bool Relayout() override;
    // Create, the size, then one CTextNode.
    virtual void CreateWithText(CWin3D* newParent, wchar_t const* text, float width,
                                float height);

    void ClearContent();
    // Append a clone of every node of source.
    void AppendContent(RenderDisplayList const& source);
    // Append a clone of node.
    void AppendNode(CRDLNode const& node);
    void SetLayoutFlag(bool flag);

protected:
    RenderDisplayList m_Content;

private:
    unsigned char m_LayoutFlag;

private:
    CRichTextWin(CRichTextWin const&) = delete;
    CRichTextWin& operator=(CRichTextWin const&) = delete;
};

// CRichTextEditWin: the editable rich text box, built by the "RichTextEditWin" window factory.
// Subclasses: CUITextEdit, CChatTextInputDisplay.
//
// How it edits: the text is a vector of cells (m_Cells) -- a character and the text attributes
// it was typed with. Every change rebuilds the source list (m_Content) as two references, one to
// m_Prefix and one to the generated m_TextDisplay, which RebuildDisplay refills: a CTRANode at
// every attribute change (or one reference to m_FixedStyle when m_FixedStyleFlag is set) and a
// CTextNode per run ('*' each in password mode). Keys and characters arrive through the
// CEventHandler base as events 1 and 2 while the box is the input focus (Activate); an IME box
// (m_IMEBox) exists only while an IMEFocus singleton does.

// CRichTextEditWin::m_CaseMode (SetCaseMode): the case typed and set characters are folded to.
enum RichTextCase
{
    RICH_CASE_KEEP = 0,
    RICH_CASE_UPPER = 1,
    RICH_CASE_LOWER = 2
};

// One element of CRichTextEditWin::m_Cells: the character and the attributes it was typed
// with. Every copy in the original moves only the first dword of the attributes.
struct RichEditCell
{
    wchar_t Ch;
    TextRenderAttributes Attr;
};

class CRichTextEditWin : public CRichTextWin, public CEventHandler  // retail: RichTextEditWin
{
public:
    CRichTextEditWin();
    ~CRichTextEditWin() override;

    // The source list animated, the tool tip feed, CWin3D's child walk,
    // then the caret blink.
    void Update() override;
    // CBaseRichTextWin's draw, the IME box resized, then the caret line.
    void Draw() override;
    // A parent takes the event, else CWinControl's MouseEvent.
    bool MouseEvent(Win3DMouseEvent const* event) override;
    // Create with no data, then the size.
    virtual void CreateSized(CWin3D* newParent, float width, float height);
    // Event 1, a key.
    virtual bool OnKeyDown(HUDCmdRecord const* record);
    // Event 2, a character.
    virtual bool OnChar(HUDCmdRecord const* record);
    // Empty; Activate's tail call.
    virtual void OnActivated();
    // Empty; Deactivate's first call.
    virtual void OnDeactivating();

    // The CEventHandler entry: events 1 and 2, and USER_CANCEL.
    bool OnEvent(unsigned msgID) override;

    // A negative count is ignored.
    void SetMaxLength(int maxChars);
    // m_FixedStyleFlag; a change rebuilds the display.
    void SetFixedStyle(bool fixed);
    // m_PasswordMode; a change rebuilds the display.
    void SetPasswordMode(bool password);
    // m_IMEEnabled, and the IME box built or destroyed with it.
    void SetIMEEnabled(bool enabled);
    void SetEditable(bool newEditable);
    // Every cell dropped, caret 0, display rebuilt, the IME box rebuilt.
    void ClearText();
    // Replace the text; attr null means the current attributes.
    void SetText(wchar_t const* text, TextRenderAttributes const* attr);
    // Copy the first min(count, maxChars - 1) characters and a
    // terminator. Returns the number written including the terminator, or the cell count when
    // maxChars <= 0 (then nothing is written).
    int GetText(wchar_t* buffer, int maxChars);
    // Shown, input focus, events 1 / 2 (and 0xf while read-only), IME focus.
    void Activate();
    void Deactivate(bool hide);
    // 0 as typed, 1 upper case, 2 lower case.
    void SetCaseMode(int mode);
    void SetFilterIsAllowList(bool allowList);
    // Insert count characters into the filter set, last one first.
    void AddFilterChars(wchar_t const* chars, int count);
    void SetReplacementChar(wchar_t ch);
    void RebuildDisplay();
    // Clamp to 0..count, then take the attributes of the cell before it.
    void SetCaret(int position);

    RenderDisplayList const& GetPrefix() const { return m_Prefix; }
    RenderDisplayList& GetPrefix() { return m_Prefix; }
    RenderDisplayList const& GetTextDisplay() const { return m_TextDisplay; }
    RenderDisplayList const& GetFixedStyle() const { return m_FixedStyle; }
    RenderDisplayList& GetFixedStyle() { return m_FixedStyle; }

protected:
    int m_Caret;
    // The selection, collapsed to the caret: always written together with it (the constructor,
    // SetText, ClearText), so no writer stores two different values. Key and character edits
    // run only when it is empty (m_SelectionStart == m_SelectionEnd).
    int m_SelectionStart;
    int m_SelectionEnd;
    // The original has an int here that the constructor sets to 4; nothing reads it.
    unsigned char m_CaretVisible;
    float m_CaretTimer;
    float m_CaretPeriod;
    unsigned char m_CaretColor[4];        // RGBA for Win3DColor4Ubv
    float m_CaretHeightScale;
    unsigned char m_Editable;
    std::vector<RichEditCell> m_Cells;
    TextRenderAttributes m_CurrentAttr;
    RenderDisplayList m_Prefix;
    RenderDisplayList m_TextDisplay;
    int m_FormatMask;                     // bit 0 bold, 1 italic, 2 underline, 0xf8 size
    unsigned char m_FixedStyleFlag;
    RenderDisplayList m_FixedStyle;
    unsigned char m_PasswordMode;
    int m_CaseMode;
    int m_MaxLength;                      // 0 = no limit
    std::set<wchar_t> m_FilterChars;
    wchar_t m_ReplacementChar;
    unsigned char m_FilterIsAllowList;
    unsigned char m_IMEEnabled;
    CFLIMEInputBox* m_IMEBox;

    // A CTextNode of count cells from start ('*' each in password mode)
    // appended to the text list.
    void AppendTextRun(int start, int count);
    // The bounded advance every edit spells inline: begin() moved position cells, stopping at
    // end(); a position <= 0 stays at begin().
    int ClampedCellIndex(int position) const;

private:
    CRichTextEditWin(CRichTextEditWin const&) = delete;
    CRichTextEditWin& operator=(CRichTextEditWin const&) = delete;
};
