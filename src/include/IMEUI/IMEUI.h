// The public surface of imeui.dll, the input-method editor box: CInputBox, IMEInputBox and
// IMEFocus, which crosses into freelancer.exe.
//
// Declared once here. The retail layout of IMEFocus is
// below: base sizeof 0x18, client wrapper sizeof 0x1c.
//
// Retail: imeui.dll, class IMEFocus.

#pragma once

// Retail layout (imeui.dll ctor 067112c0 + client FUN_00564060):
//   +0x00 vtable
//   +0x04 byte copied from constructor HWND; padding through +0x07
//   +0x08 list dummy node* (intrusive, node+0x08 = IMEInputBox*)
//   +0x0c box count
//   +0x10 active IMEInputBox*
//   +0x14..+0x17 flags (available @ +0x17)
//   +0x18 ConfirmPlayerText FontString* -- CLIENT ONLY (alloc 0x1c)
// Base sizeof = 0x18; client wrapper sizeof = 0x1c.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#if defined(IMEUI_EXPORTS)
#define IMEUI_API __declspec(dllexport)
#else
#define IMEUI_API __declspec(dllimport)
#endif

struct IMEInputBox;
class CImeUiFont_Base;
class CImeUiFont;

// ---------------------------------------------------------------------------------------------
// CCaret / CInputBox / IMEInputBox -- the input-box half of imeui.dll. freelancer.exe derives
// its own box from IMEInputBox (FLImeInputBox, vftable 0x005e2250), so the classes are public.
// The access specifiers are part of the retail exported names (`U` public virtual, `M`
// protected virtual, `I` protected). Full classes are exported by IMEUI_API.
//
// Retail vtables (EXE\Disasm\imeui.dll.txt 0x06717188 / 0x067171b4):
//   CInputBox    0 dtor, 1 OnSetFocus, 2 OnKillFocus, 3 Resize, 4 HandleKey, 5 CharFilter,
//                6 UpdatedText (folded with ImeShowToolbar's RET 4 body), 7 ToggleInsertMode,
//                8 MoveCaret, 9 CalcCaretPos (_purecall in CInputBox), 10 RecalcCaretPos
//   IMEInputBox  the same eleven, then 11 and 12 _purecall and 13 ImeShowToolbar.
// Slot 11 is called by IMEFocus::Draw (0x067113fb) on every registered box with the draw
// context; slot 12 by the IME font's draw (FUN_06712410, 0x0671242e) on its owner box with
// (x, y, colour, text). freelancer.exe's box overrides both (0x0053e4a0, 0x005643f0).

class IMEUI_API Caret  // retail: CCaret
{
public:
    Caret(HWND wnd = NULL);
    ~Caret();

    Caret& operator=(const Caret& other);

    void Show(bool show);
    bool SetPos(int x, int y);
    bool UpdateCaret();
    void SetBlink(bool blink);

public:
    bool m_Show;               // +0x00
    DWORD m_BlinkTimestamp;       // +0x04
    bool m_CaretState;         // +0x08
    int m_NX;                   // +0x0C
    int m_NY;                   // +0x10
    bool m_Blink;              // +0x14
};

class IMEUI_API CInputBox
{
public:
    CInputBox();
    CInputBox(const CInputBox& other);
    virtual ~CInputBox();

    CInputBox& operator=(const CInputBox& other);

    virtual void OnSetFocus();                                              // Slot 1
    virtual void OnKillFocus();                                             // Slot 2
    virtual void Resize(const RECT* rect);                                 // Slot 3
    virtual bool HandleKey(UINT uKey);                                      // Slot 4
    virtual bool CharFilter(unsigned short ch) const;                       // Slot 5
    virtual void UpdatedText(const unsigned short* text);                  // Slot 6

    Caret* GetCaret();
    const RECT* GetRect();
    DWORD GetMarginX() const;
    DWORD GetMarginY() const;
    unsigned short* GetTitle();
    void SetTitle(unsigned short* title);
    void SetMargins(DWORD marginX, DWORD marginY);
    void SetInputBufferSize(DWORD size);
    bool HandleWideChar(unsigned short ch);
    bool HandleMultiByteChar(char ch);
    unsigned short* GetBuffer() const { return m_Buffer; }
    DWORD GetCaretPos() const { return m_CaretPos; }
    bool HasFocus() const { return m_HasFocus; }
    bool IsInsertMode() const { return m_InsertMode; }

protected:
    virtual void ToggleInsertMode();                                        // Slot 7
    virtual bool MoveCaret(bool right, bool headTail);                    // Slot 8
    virtual bool CalcCaretPos(POINT* point) = 0;                               // Slot 9
    virtual void RecalcCaretPos();                                          // Slot 10

    void AddChar(unsigned short ch);
    bool DeleteChar();
    void ResetCaret();
    bool MoveCaretLeft(bool headTail);
    bool MoveCaretRight(bool headTail);
    bool MoveCaretHead();
    bool MoveCaretTail();
    int GetFreeInputBufferSize() const;

private:
    Caret m_Caret;             // +0x04 (0x18 bytes: +0x04 .. +0x1C)
    RECT m_RcBounding;          // +0x1C (16 bytes: +0x1C .. +0x2C)
    int m_NCaretPosX;           // +0x2C
    int m_NCaretPosY;           // +0x30
    unsigned short m_Title[32]; // +0x34 .. +0x74
    DWORD m_MarginX;          // +0x74
    DWORD m_MarginY;          // +0x78
    bool m_HasFocus;           // +0x7C
    DWORD m_BufferSize;       // +0x80
    unsigned short* m_Buffer;  // +0x84
    DWORD m_CaretPos;         // +0x88
    bool m_InsertMode;         // +0x8C
};

struct IMEUI_API IMEInputBox : public CInputBox
{
public:
    IMEInputBox(const LOGFONTA* logFont = NULL);
    IMEInputBox(const IMEInputBox& other);
    virtual ~IMEInputBox();

    IMEInputBox& operator=(const IMEInputBox& other);

    virtual void OnSetFocus() override;                                     // Slot 1
    virtual void OnKillFocus() override;                                    // Slot 2
    virtual void Resize(const RECT* rect) override;                        // Slot 3

    // Slot 11 (+0x2c) -- _purecall here; IMEFocus::Draw hands every box its draw context.
    virtual void Draw(void* context) = 0;
    // Slot 12 (+0x30) -- _purecall here; the IME font draws its text through its owner box.
    // (Not called DrawText: windows.h makes that a macro.)
    virtual void DrawString(int x, int y, unsigned color, const wchar_t* text) = 0;

    HFONT GetHFont();
    const LOGFONTA* GetFont();
    bool IsIMEOn() const;  // retail: IsImeOn
    void SetFont(LOGFONTA* logFont);

protected:
    // retail: ImeShowToolbar
    virtual void IMEShowToolbar(bool show);                                // Slot 13
    virtual void ToggleInsertMode() override;                               // Slot 7
    virtual bool CalcCaretPos(POINT* point) override;                      // Slot 9
    void UpdateAppearance();

private:
    CImeUiFont* m_Font;        // +0x90
};

// Retail font contract, tables 06717140 and 067171ec: five methods, no destructor slot.
class CImeUiFont_Base
{
public:
    virtual void SetHeight(int height) = 0;
    virtual void SetColor(unsigned color) = 0;
    virtual void SetPosition(int x, int y) = 0;
    virtual void GetTextExtent(const wchar_t* text, int* width, int* height) = 0;
    virtual void Draw(const wchar_t* text) = 0;
};

// _IMEUI_APPEARANCE::symbolPosition: where the IME on/off symbol is drawn (ImeUiToolbar's layout switch).
enum IMESymbolPosition
{
    IME_SYMBOL_BESIDE_INPUT = 0, // right of the input box, or left of it when the screen edge is too close
    IME_SYMBOL_TOP_LEFT = 1,
    IME_SYMBOL_TOP_RIGHT = 2,
    IME_SYMBOL_BOTTOM_RIGHT = 3,
    IME_SYMBOL_BOTTOM_LEFT = 4,
};

// Retail size 0x3c.
struct IMEUIAPPEARANCE  // retail: _IMEUI_APPEARANCE
{
    unsigned symbolOnColor;                 // +0x00, resource 1
    unsigned symbolOffColor;                // +0x04, resource 2
    unsigned symbolBackgroundColor;         // +0x08, resource 3
    BYTE symbolHeight;                     // +0x0c, resource 4
    BYTE symbolAlpha;                      // +0x0d, resource 6
    BYTE symbolPosition;                   // +0x0e, resource 5
    BYTE Reserved0F;
    CImeUiFont_Base* symbolFont;             // +0x10
    unsigned candidateTextColor;            // +0x14, resource 7
    unsigned candidateSelectedTextColor;    // +0x18, resource 8
    unsigned candidateColor;               // +0x1c, resource 9 (candidate font color)
    unsigned compositionInputColor;         // +0x20, resource 10
    unsigned compositionTargetColor;        // +0x24, resource 11
    unsigned compositionConvertedColor;     // +0x28, resource 12
    unsigned compositionTargetConvertedColor; // +0x2c, resource 13
    unsigned compositionErrorColor;         // +0x30, resource 14
    BYTE compositionAlpha;                 // +0x34, resource 15
    BYTE Reserved35[3];
    unsigned compositionColor;              // +0x38, resource 16 (composition font color)
};
typedef struct IMEUIAPPEARANCE ImeuiAppearance;

// Intrusive list node -- retail operator_new(0xc) in IMEFocus ctor.
struct IMEBoxNode
{
    IMEBoxNode* next; // +0x00
    IMEBoxNode* prev; // +0x04
    IMEInputBox* box;  // +0x08
};

// One of the sixteen 0x20-byte XYZRHW/color vertices of the IME on/off symbol (FUN_06715600),
// handed to IMEFocus::DrawTextW as its layout.
struct IMEToolbarVertex
{
    float x;
    float y;
    float z;
    float rhw;
    unsigned color;
    unsigned Reserved[3];
};
static_assert(sizeof(IMEToolbarVertex) == 0x20, "IME draw-fan vertex stride");

#pragma pack(push, 4)
struct IMEUI_API IMEFocus
{
public:
    IMEFocus(HWND wnd = NULL);
    IMEFocus(const IMEFocus& other);
    virtual ~IMEFocus() noexcept(false);

    IMEFocus& operator=(const IMEFocus& other);

    // Client overwrites vtable PTR_FUN_005e2210:
    // +0x00 FUN_00564150 dtor, +0x04 LAB_00563e70 DrawRect, +0x08 LAB_00563cf0 DrawTextW.
    virtual void DrawRect(int x1, int y1, int x2, int y2, DWORD color) = 0;
    // LAB_06711150 push order -> (TextW, Color, LayoutBuf, EntryCount).
    // The layout's x, y and color are read; Count>1 draws underlines.
    virtual void DrawTextW(const wchar_t* text, unsigned color, IMEToolbarVertex* layout, unsigned count) = 0;

    virtual void OnSize(HWND wnd, UINT uMsg, LPARAM lParam);
    virtual void OnSetFocus();
    virtual void OnKillFocus();
    virtual bool OnLButtonDown(HWND wnd, UINT uMsg, LPARAM lParam);
    virtual bool OnLButtonUp(HWND wnd, UINT uMsg, LPARAM lParam);
    virtual bool OnMouseMove(HWND wnd, UINT uMsg, LPARAM lParam);
    virtual bool OnChar(UINT uChar);
    virtual bool OnKeyDown(UINT uKey);
    virtual void SetFocus(IMEInputBox* inputBox, bool force = false);

    void Draw(void* context);
    const IMEUIAPPEARANCE* GetDefaultAppearance();
    IMEInputBox* GetFocus() const;
    IMEInputBox* GetInputBox(int index) const;
    CImeUiFont_Base* GetSymbolFont();
    bool HasRevertedLevel3Drawing() const;
    bool IgnoreHotKey(const MSG* msg) const;
    bool IsIMEAvailable() const;  // retail: IsImeAvailable
    int NumInputBoxes() const;
    IMEInputBox* RegisterInputBox(IMEInputBox* inputBox);
    IMEInputBox* RemoveInputBox(int index);
    IMEInputBox* RemoveInputBox(IMEInputBox* inputBox);
    void RevertLevel3Drawing(bool revert);
    void SetSupportLevel(int nLevel);
    bool WndProc(HWND wnd, UINT uMsg, WPARAM wParam, LPARAM lParam, int* handled);

    static IMEFocus* GetSingleton();

private:
    // The constructor's unwind guard tears down the half-built box list.
    friend struct IMEListConstructionGuard;

    BYTE m_ListAllocator;            // +0x04: allocator byte of the box list (VC6 std::list); ctor stores a stack byte,
                                     // copy ctor copies it
    IMEBoxNode* m_ListHead;         // +0x08
    int m_NumBoxes;                  // +0x0c
    IMEInputBox* m_ActiveInputBox;  // +0x10
    bool m_Flag14;                  // +0x14
    bool m_RevertLevel3Drawing;     // +0x15
    bool m_UIInitOk;                // +0x16
    bool m_IMEAvailable;            // +0x17
};
#pragma pack(pop)

static_assert(sizeof(void*) == 4, "IMEFocus is 32-bit");
