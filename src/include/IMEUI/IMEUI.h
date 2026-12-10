// The public surface of imeui.dll, the input-method editor box: CInputBox, IMEInputBox and
// IMEFocus, which crosses into freelancer.exe.
//
// Declared once here.
//
// Retail: imeui.dll, class IMEFocus.

#pragma once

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
// Caret / CInputBox / IMEInputBox -- the input-box half of imeui.dll. freelancer.exe derives
// its own box from IMEInputBox (CFLIMEInputBox), so the classes are public. The access
// specifiers match the original's exported names. Full classes are exported by IMEUI_API.
//
// IMEInputBox adds Draw and DrawString, both pure, and IMEShowToolbar. IMEFocus::Draw calls
// Draw on every registered box with the draw context; the IME font's draw calls DrawString on
// its owner box with (x, y, colour, text). freelancer.exe's box overrides both.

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
    bool Visible;
    DWORD BlinkTimestamp;
    bool CaretState;
    int NX;
    int NY;
    bool Blink;
};

class IMEUI_API CInputBox
{
public:
    CInputBox();
    CInputBox(const CInputBox& other);
    virtual ~CInputBox();

    CInputBox& operator=(const CInputBox& other);

    virtual void OnSetFocus();
    virtual void OnKillFocus();
    virtual void Resize(const RECT* rect);
    virtual bool HandleKey(UINT uKey);
    virtual bool CharFilter(unsigned short ch) const;
    virtual void UpdatedText(const unsigned short* text);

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
    virtual void ToggleInsertMode();
    virtual bool MoveCaret(bool right, bool headTail);
    virtual bool CalcCaretPos(POINT* point) = 0;
    virtual void RecalcCaretPos();

    void AddChar(unsigned short ch);
    bool DeleteChar();
    void ResetCaret();
    bool MoveCaretLeft(bool headTail);
    bool MoveCaretRight(bool headTail);
    bool MoveCaretHead();
    bool MoveCaretTail();
    int GetFreeInputBufferSize() const;

private:
    Caret m_Caret;
    RECT m_RcBounding;
    int m_NCaretPosX;
    int m_NCaretPosY;
    unsigned short m_Title[32];
    DWORD m_MarginX;
    DWORD m_MarginY;
    bool m_HasFocus;
    DWORD m_BufferSize;
    unsigned short* m_Buffer;
    DWORD m_CaretPos;
    bool m_InsertMode;
};

struct IMEUI_API IMEInputBox : public CInputBox
{
public:
    IMEInputBox(const LOGFONTA* logFont = NULL);
    IMEInputBox(const IMEInputBox& other);
    virtual ~IMEInputBox();

    IMEInputBox& operator=(const IMEInputBox& other);

    virtual void OnSetFocus() override;
    virtual void OnKillFocus() override;
    virtual void Resize(const RECT* rect) override;

    // Pure here; IMEFocus::Draw hands every box its draw context.
    virtual void Draw(void* context) = 0;
    // Pure here; the IME font draws its text through its owner box.
    // (Not called DrawText: windows.h makes that a macro.)
    virtual void DrawString(int x, int y, unsigned color, const wchar_t* text) = 0;

    HFONT GetHFont();
    const LOGFONTA* GetFont();
    bool IsIMEOn() const;  // retail: IsImeOn
    void SetFont(LOGFONTA* logFont);

protected:
    // retail: ImeShowToolbar
    virtual void IMEShowToolbar(bool show);
    virtual void ToggleInsertMode() override;
    virtual bool CalcCaretPos(POINT* point) override;
    void UpdateAppearance();

private:
    CImeUiFont* m_Font;
};

// The font contract: five methods, no virtual destructor.
class CImeUiFont_Base
{
public:
    virtual void SetHeight(int height) = 0;
    virtual void SetColor(unsigned color) = 0;
    virtual void SetPosition(int x, int y) = 0;
    virtual void GetTextExtent(const wchar_t* text, int* width, int* height) = 0;
    virtual void Draw(const wchar_t* text) = 0;
};

// IMEUIAPPEARANCE::SymbolPosition: where the IME on/off symbol is drawn (the toolbar's layout switch).
enum IMESymbolPosition
{
    IME_SYMBOL_BESIDE_INPUT = 0, // right of the input box, or left of it when the screen edge is too close
    IME_SYMBOL_TOP_LEFT = 1,
    IME_SYMBOL_TOP_RIGHT = 2,
    IME_SYMBOL_BOTTOM_RIGHT = 3,
    IME_SYMBOL_BOTTOM_LEFT = 4,
};

struct IMEUIAPPEARANCE  // retail: _IMEUI_APPEARANCE
{
    unsigned SymbolOnColor;                 // resource 1
    unsigned SymbolOffColor;                // resource 2
    unsigned SymbolBackgroundColor;         // resource 3
    BYTE SymbolHeight;                     // resource 4
    BYTE SymbolAlpha;                      // resource 6
    BYTE SymbolPosition;                   // resource 5
    BYTE Reserved0F;
    CImeUiFont_Base* SymbolFont;
    unsigned CandidateTextColor;            // resource 7
    unsigned CandidateSelectedTextColor;    // resource 8
    unsigned CandidateColor;               // resource 9 (candidate font color)
    unsigned CompositionInputColor;         // resource 10
    unsigned CompositionTargetConvertedColor; // resource 11
    unsigned CompositionConvertedColor;     // resource 12
    unsigned CompositionTargetNotConvertedColor; // resource 13
    unsigned CompositionErrorColor;         // resource 14
    BYTE CompositionAlpha;                 // resource 15
    BYTE Reserved35[3];
    unsigned CompositionColor;              // resource 16 (composition font color)
};
typedef struct IMEUIAPPEARANCE ImeuiAppearance;

// A node of IMEFocus's intrusive box list, allocated by the IMEFocus constructor.
struct IMEBoxNode
{
    IMEBoxNode* Next;
    IMEBoxNode* Prev;
    IMEInputBox* Box;
};

// One of the sixteen XYZRHW/color vertices of the IME on/off symbol, handed to
// IMEFocus::DrawTextW as its layout.
struct IMEToolbarVertex
{
    float x;
    float y;
    float z;
    float Rhw;
    unsigned Color;
    unsigned Reserved[3];
};
static_assert(sizeof(IMEToolbarVertex) == 0x20, "IME draw-fan vertex stride");

#pragma pack(push, 4)
// The IME focus: the registered input boxes, the active one, and the drawing of the IME on/off
// symbol. freelancer.exe derives its own focus, which adds a font string for its text.
struct IMEUI_API IMEFocus
{
public:
    IMEFocus(HWND wnd = NULL);
    IMEFocus(const IMEFocus& other);
    virtual ~IMEFocus() noexcept(false);

    IMEFocus& operator=(const IMEFocus& other);

    // freelancer.exe's derived focus supplies the destructor, DrawRect and DrawTextW.
    virtual void DrawRect(int x1, int y1, int x2, int y2, DWORD color) = 0;
    // The layout's x, y and Color are read; count > 1 draws underlines.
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

    // Allocator byte of the box list (VC6 std::list); the constructor stores a stack byte, the
    // copy constructor copies it.
    BYTE m_ListAllocator;
    IMEBoxNode* m_ListHead;
    int m_NumBoxes;
    IMEInputBox* m_ActiveInputBox;
    bool m_Flag14;
    bool m_RevertLevel3Drawing;
    bool m_UIInitOk;
    bool m_IMEAvailable;
};
#pragma pack(pop)

static_assert(sizeof(void*) == 4, "IMEFocus is 32-bit");
