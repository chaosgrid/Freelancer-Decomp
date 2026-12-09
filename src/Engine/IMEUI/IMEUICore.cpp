// The IME engine of imeui.dll: it follows the keyboard layout and IME state, handles composition,
// reading-window and candidate-list messages, and draws them.
//
// IMEUI_ProcessMessage is the message entry point; IMEUI_Render draws the composition string,
// candidate list and reading window through the callbacks that IMEFocus registers (g_DrawRect,
// g_DrawFan, g_SendChar, g_SendKey). It tells the Chinese and Korean IME families apart where their
// reading and candidate windows differ. Declared in IMEUICore.h.
//
// Retail: imeui.dll.

#include "IMEUICore.h"
#include "IMEUIFont.h"
#include <imm.h>
#include <immdev.h> // INPUTCONTEXT
#include <stdlib.h>
#include <stdio.h>
#include <wchar.h>
#include <vector>
#include <msctf.h>
#include <ctfutb.h>

#pragma comment(lib, "imm32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "version.lib")

// Language ids of the two Chinese IME families the reading-window and candidate-layout code
// tells apart (the low word of the keyboard layout / IME id).
enum
{
    LANG_ID_CHINESE_TRADITIONAL = MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_TRADITIONAL),
    LANG_ID_CHINESE_SIMPLIFIED = MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED),
};

// File versions of the Chinese IMEs that GetIMEID recognizes: the major version in the top byte,
// the minor version in the next.
enum IMEVersion : DWORD
{
    IME_VERSION_4_1 = 0x04010000,
    IME_VERSION_4_2 = 0x04020000,
    IME_VERSION_4_3 = 0x04030000,
    IME_VERSION_4_4 = 0x04040000,
    IME_VERSION_5_0 = 0x05000000,
    IME_VERSION_5_1 = 0x05010000,
    IME_VERSION_5_2 = 0x05020000,
    IME_VERSION_5_3 = 0x05030000,
    IME_VERSION_6_0 = 0x06000000,
};

// The ids GetIMEID returns: the IME's version in the high word, its language id in the low word.
// CHT is Chinese Traditional, CHS Chinese Simplified.
enum IMEID : DWORD
{
    IME_ID_CHS_4_1 = IME_VERSION_4_1 | LANG_ID_CHINESE_SIMPLIFIED,
    IME_ID_CHS_4_2 = IME_VERSION_4_2 | LANG_ID_CHINESE_SIMPLIFIED,
    IME_ID_CHS_5_3 = IME_VERSION_5_3 | LANG_ID_CHINESE_SIMPLIFIED,
    IME_ID_CHT_4_2 = IME_VERSION_4_2 | LANG_ID_CHINESE_TRADITIONAL,
    IME_ID_CHT_4_3 = IME_VERSION_4_3 | LANG_ID_CHINESE_TRADITIONAL,
    IME_ID_CHT_4_4 = IME_VERSION_4_4 | LANG_ID_CHINESE_TRADITIONAL,
    IME_ID_CHT_5_0 = IME_VERSION_5_0 | LANG_ID_CHINESE_TRADITIONAL,
    IME_ID_CHT_5_1 = IME_VERSION_5_1 | LANG_ID_CHINESE_TRADITIONAL,
    IME_ID_CHT_5_2 = IME_VERSION_5_2 | LANG_ID_CHINESE_TRADITIONAL,
    IME_ID_CHT_6_0 = IME_VERSION_6_0 | LANG_ID_CHINESE_TRADITIONAL,
};

// Global variables
HWND g_Window = NULL;
HWND g_MessageWindow = NULL;
bool g_Initialized = false;
bool g_Enabled = false;
DWORD g_SupportLevel = 0;
DWORD g_RequestedSupportLevel = 0;
bool g_InsertMode = true;
bool g_ShowReading = false;
bool g_CandidateListOpen = false;
bool g_VerticalCandidates = true;
// Variables local to this file.
namespace
{
    bool g_Disabled = false;
    IMEState g_IMEState = IME_STATE_OFF;
    int g_ScreenWidth = 0;
    int g_ScreenHeight = 0;
    CImeUiFont_Base* g_CompositionFont = NULL;
    int g_CandidateColor = 0;
    DWORD g_CompositionColor = 0;
    DWORD g_CompositionBackgrounds[5] = {};
    bool g_Finalizing = false;
    bool g_SyntheticKey = false;
    BYTE g_CompositionAttributes[256] = {};
} // namespace
PfnSendcharFn g_SendChar = NULL;
PfnSendkeyFn g_SendKey = NULL;
// Helpers local to this file.
namespace
{
    void SendComposition();
    bool g_UnicodeWindow = true;
    bool g_UnicodeIME = true;
    bool g_CapturedContextFlag = false;
    OSVERSIONINFOA g_Version = { sizeof(OSVERSIONINFOA) };
    DWORD g_CodePage = 0;
    BYTE g_LeadBytes[256] = {};
    const wchar_t* g_LanguageSymbol = L"A";
    bool g_HorizontalReading = false;
    DWORD g_IMEID[2] = {};
    HKL g_IMEIDLayout = NULL;
    DWORD GetIMEID(unsigned index);
    int ParseUnsigned(const char* text);
    void SetupReadingApi();
    DWORD AllocateCandidates(HIMC context, DWORD index, CANDIDATELIST** output);
    void FormatCandidate(wchar_t* destination, int number, const wchar_t* source);
    LONG GetComposition(HIMC context, DWORD kind, void* output, DWORD capacity);
    void SendKey(unsigned key, unsigned count);
    void RemoveComposition(HWND window, bool all, int newLength);
    void ResetComposition();
    void UpdateReadingOrientation(DWORD id);
    void AssembleReading();
} // namespace
DWORD g_Language = 0;
HKL g_KeyboardLayout = NULL;
HIMC g_CapturedContext = NULL;
UINT g_CaretBlinkInterval = 0;

POINT g_Position = { 0, 0 };
RECT g_Bounding = {};

wchar_t g_Composition[MAX_COMPSTRING_SIZE] = { 0 };
wchar_t g_Candidates[MAX_CANDLIST][MAX_COMPSTRING_SIZE] = { 0 };
wchar_t g_Reading[MAX_COMPSTRING_SIZE] = { 0 };

int g_ClientCaret = 0;
int g_CompositionCursor = 0;
int g_CandidateSelection = 0;
int g_CandidateCount = 0;
int g_CandidatePageSize = 0;
int g_ReadingSelection = 0;

IMEUIAPPEARANCE g_Appearance = { 0, 0x404040, 0xff000000, 24, 160, 0, 0, NULL, 0xffffffff, 0xff000000, 0, 0x00ffff00, 0xff, 0xff00, 0xff0000, 0xff0000, 128, {}, 0 };

// Helpers local to this file.
namespace
{
    void UpdateCompositionColors()
    {
        DWORD alpha = g_SupportLevel == IME_SUPPORT_DRAW_COMPOSITION ? 0xff000000 : DWORD(g_Appearance.CompositionAlpha) << 24;
        g_CompositionBackgrounds[ATTR_INPUT] = g_Appearance.CompositionInputColor | alpha;
        g_CompositionBackgrounds[ATTR_TARGET_CONVERTED] = g_Appearance.CompositionTargetConvertedColor | alpha;
        g_CompositionBackgrounds[ATTR_CONVERTED] = g_Appearance.CompositionConvertedColor | alpha;
        g_CompositionBackgrounds[ATTR_TARGET_NOTCONVERTED] = g_Appearance.CompositionTargetNotConvertedColor | alpha;
        g_CompositionBackgrounds[ATTR_INPUT_ERROR] = g_Appearance.CompositionErrorColor | alpha;
    }
} // namespace
PfnDrawrectFn g_DrawRect = NULL;
PfnDrawfanFn g_DrawFan = NULL;

typedef UINT (WINAPI *PfnGetreadingstringFn)(HIMC, UINT, PVOID, PINT, BOOL*, PUINT);
// Variables local to this file.
namespace
{
    PfnGetreadingstringFn g_GetReadingString = NULL;
} // namespace

typedef BOOL (WINAPI *PfnShowreadingwindowFn)(HIMC, BOOL);
// Variables local to this file.
namespace
{
    PfnShowreadingwindowFn g_ShowReadingWindow = NULL;
} // namespace

typedef BOOL (WINAPI *PfnImmdisabletextframeserviceFn)(DWORD);
// Variables local to this file.
namespace
{
    PfnImmdisabletextframeserviceFn g_ImmDisableTextFrameService = NULL;
} // namespace
typedef void* (WINAPI *PfnLockimcFn)(HIMC);
typedef BOOL (WINAPI *PfnUnlockimcFn)(HIMC);
typedef void* (WINAPI *PfnLockimccFn)(HIMCC);
typedef BOOL (WINAPI *PfnUnlockimccFn)(HIMCC);
// Variables local to this file.
namespace
{
    PfnLockimcFn g_LockImc = NULL;
    PfnUnlockimcFn g_UnlockImc = NULL;
    PfnLockimccFn g_LockImcc = NULL;
    PfnUnlockimccFn g_UnlockImcc = NULL;
} // namespace

bool IMEUI_Initialize(HWND window, bool disabled)
{
    g_MessageWindow = window;
    #pragma warning(suppress: 4996) // Retail platform branch uses GetVersionExA.
    GetVersionExA(&g_Version);
    g_UnicodeIME = g_Version.dwPlatformId == VER_PLATFORM_WIN32_NT || g_Version.dwMajorVersion > 4 || (g_Version.dwMajorVersion == 4 && g_Version.dwMinorVersion > 0);
    HMODULE library = LoadLibraryA("imm32.dll");
    if (!library)
    {
        g_Disabled = true;
        return false;
    }
    g_LockImc = reinterpret_cast<PfnLockimcFn>(GetProcAddress(library, "ImmLockIMC"));
    g_UnlockImc = reinterpret_cast<PfnUnlockimcFn>(GetProcAddress(library, "ImmUnlockIMC"));
    g_LockImcc = reinterpret_cast<PfnLockimccFn>(GetProcAddress(library, "ImmLockIMCC"));
    g_UnlockImcc = reinterpret_cast<PfnUnlockimccFn>(GetProcAddress(library, "ImmUnlockIMCC"));
    g_ImmDisableTextFrameService = reinterpret_cast<PfnImmdisabletextframeserviceFn>(GetProcAddress(library, "ImmDisableTextFrameService"));
    if (g_ImmDisableTextFrameService) g_ImmDisableTextFrameService(0xffffffff);
    g_UnicodeWindow = g_Version.dwPlatformId == VER_PLATFORM_WIN32_NT || IsWindowUnicode(window);
    g_Initialized = true;
    if (!g_CapturedContextFlag)
    {
        g_CapturedContextFlag = true;
        IMEUI_SetMessageWindow(window);
        g_CapturedContext = ImmGetContext(window);
        ImmReleaseContext(window, g_CapturedContext);
    }
    if (!g_CapturedContext || disabled || !g_DrawRect || !g_DrawFan)
    {
        g_Disabled = true;
        IMEUI_SetState(false);
        g_Initialized = !g_CapturedContext || disabled;
        return false;
    }
    g_CaretBlinkInterval = GetCaretBlinkTime();
    g_Position.x = g_Position.y = 0;
    g_CompositionFont = NULL;
    g_CandidateColor = 0;
    g_CompositionColor = 0;
    g_Bounding = { 0, 0, 640, 480 };
    IMEUI_CheckLanguage();
    IMEUI_SetSupportLevel(IME_SUPPORT_SEND_COMPOSITION);
    IMEUI_GetState();
    IMEUI_SetState(false);
    SetupReadingApi();
    return g_CapturedContextFlag && g_Initialized && !g_Disabled;
}

void IMEUI_SetState(bool state)
{
    if (!g_Initialized || !g_Window)
        return;

    if (g_Disabled)
        state = false;
    if (g_Window == g_MessageWindow)
    {
        HIMC imc = state ? g_CapturedContext : NULL;
        ImmAssociateContext(g_Window, imc);
    }
    g_Enabled = state;
    if (state)
    {
        IMEUI_GetState();
    }
}

void IMEUI_SetMessageWindow(HWND window)
{
    g_Window = window;
}

bool IMEUI_IsCompositionEmpty()
{
    return !g_Initialized || g_Composition[0] == 0;
}

IMEState IMEUI_GetState()
{
    if (!g_Initialized)
        return IME_STATE_OFF;
    IMEUI_CheckLanguage();
    HIMC context = ImmGetContext(g_Window);
    if (!context)
        return g_IMEState = IME_STATE_OFF;
    if (ImmIsIME(g_KeyboardLayout))
    {
        if (PRIMARYLANGID(LOWORD(g_Language)) == LANG_CHINESE)
        {
            DWORD conversion;
            DWORD sentence;
            ImmGetConversionStatus(context, &conversion, &sentence);
            g_IMEState = (conversion & IME_CMODE_NATIVE) ? IME_STATE_ON : IME_STATE_ALPHANUMERIC;
        }
        else
            g_IMEState = ImmGetOpenStatus(context) ? IME_STATE_ON : IME_STATE_OFF;
    }
    else
        g_IMEState = IME_STATE_OFF;
    ImmReleaseContext(g_Window, context);
    return g_IMEState;
}

void IMEUI_SetSupportLevel(DWORD level)
{
    if (!g_Initialized)
        return;
    g_RequestedSupportLevel = level;
    if (level < IME_SUPPORT_DRAW_COMPOSITION || level > IME_SUPPORT_SEND_COMPOSITION)
        return;

    if ((g_Language & 0x3FF) == LANG_KOREAN) // Korean
    {
        level = IME_SUPPORT_SEND_COMPOSITION;
    }
    g_SupportLevel = level;
    IMEUI_FinalizeString(true);
    UpdateCompositionColors();
}

void IMEUI_SetAppearance(const IMEUIAPPEARANCE* appearance)
{
    if (!g_Initialized || !appearance)
        return;

    g_Appearance = *appearance;
    g_Appearance.SymbolOnColor &= 0x00ffffff;
    g_Appearance.SymbolOffColor &= 0x00ffffff;
    g_Appearance.SymbolBackgroundColor &= 0x00ffffff;
    g_Appearance.CompositionInputColor &= 0x00ffffff;
    g_Appearance.CompositionTargetConvertedColor &= 0x00ffffff;
    g_Appearance.CompositionConvertedColor &= 0x00ffffff;
    g_Appearance.CompositionTargetNotConvertedColor &= 0x00ffffff;
    g_Appearance.CompositionErrorColor &= 0x00ffffff;
    UpdateCompositionColors();
}

void IMEUI_SetInsertMode(bool insert)
{
    if (g_Initialized)
    {
        g_InsertMode = insert;
    }
}

bool IMEUI_IgnoreHotKey(const MSG* message)
{
    if (!(g_Initialized && message && (message->message == WM_KEYDOWN || message->message == WM_SYSKEYDOWN)))
        return false;

    if (message->wParam != VK_PROCESSKEY)
        return false;

    struct HotKey { bool Control; bool Shift; UINT Key; };
    static const HotKey hotKeys[20] = {
        {false,false,VK_APPS}, {true,false,'8'}, {true,false,'Y'},
        {true,false,VK_DELETE}, {true,false,VK_F7}, {true,false,VK_F9},
        {true,false,VK_F10}, {true,false,VK_F11}, {true,false,VK_F12},
        {false,false,VK_F2}, {false,false,VK_F3}, {false,false,VK_F4},
        {false,false,VK_F5}, {false,false,VK_F10}, {false,true,VK_F6},
        {false,true,VK_F7}, {false,true,VK_F8}, {true,true,VK_F10},
        {true,false,VK_SPACE}, {true,false,VK_BACK}
    };
    UINT key = ImmGetVirtualKey(message->hwnd);
    bool control = GetKeyState(VK_CONTROL) < 0;
    bool shift = GetKeyState(VK_SHIFT) < 0;
    for (int index = 0; index < 20; ++index)
        if (hotKeys[index].Control == control && hotKeys[index].Shift == shift && hotKeys[index].Key == key)
            return true;
    return false;
}

void IMEUI_SetCaretPosition(int x, int y)
{
    if (g_Initialized)
    {
        g_Position.x = x;
        g_Position.y = y;
    }
}

void IMEUI_SetFontAppearance(CImeUiFont_Base* font, unsigned color, const RECT* rect)
{
    if (!g_Initialized)
        return;

    g_CompositionFont = font;
    g_Bounding = *rect;
    g_CandidateColor = g_Appearance.CandidateColor ? g_Appearance.CandidateColor : color;
    g_CompositionColor = g_Appearance.CompositionColor ? g_Appearance.CompositionColor : color;
}

void IMEUI_SetScreenSize(int width, int height)
{
    if (g_Initialized)
    {
        g_ScreenWidth = width;
        g_ScreenHeight = height;
    }
}

void IMEUI_FinalizeString(bool sendMsg)
{
    if (!g_Initialized || !g_Window)
        return;

    HIMC imc = ImmGetContext(g_Window);
    if (!imc)
        return;

    if (g_Finalizing)
    {
        ImmReleaseContext(g_Window, imc);
        return;
    }
    g_Finalizing = true;
    if (g_SupportLevel == IME_SUPPORT_DRAW_COMPOSITION && sendMsg)
    {
        SendComposition();
    }
    memset(g_Composition, 0, sizeof(g_Composition));
    memset(g_CompositionAttributes, 0, sizeof(g_CompositionAttributes));
    g_ClientCaret = 0;
    g_CompositionCursor = 0;
    ImmNotifyIME(imc, NI_CLOSECANDIDATE, 4, 0);
    ImmNotifyIME(imc, NI_COMPOSITIONSTR, CPS_CANCEL, 0);
    ImmReleaseContext(g_Window, imc);
    g_Finalizing = false;
}

// Helpers local to this file.
namespace
{
    void SendComposition()
    {
        if (g_SendChar)
        {
            for (int index = 0; g_Composition[index]; ++index)
                g_SendChar(g_Composition[index]);
        }
        else if (g_UnicodeWindow)
        {
            for (int index = 0; g_Composition[index]; ++index)
                SendMessageW(g_Window, WM_CHAR, g_Composition[index], 0);
        }
        else
        {
            char bytes[512];
            int count = WideCharToMultiByte(IMEUI_GetCodePage(), 0, g_Composition, -1, bytes, sizeof(bytes), NULL, NULL);
            for (int index = 0; index < count; ++index)
                SendMessageA(g_Window, WM_CHAR, (unsigned char)bytes[index], 0);
        }
    }
} // namespace

void IMEUI_CheckLanguage()
{
    static HKL previousLayout = NULL;
    g_KeyboardLayout = GetKeyboardLayout(0);
    g_Language = (DWORD)reinterpret_cast<UINT_PTR>(g_KeyboardLayout);
    if (previousLayout == g_KeyboardLayout) return;
    previousLayout = g_KeyboardLayout;
    DWORD language = PRIMARYLANGID(LOWORD(g_Language));
    if (language == LANG_CHINESE)
    {
        DWORD subLanguage = SUBLANGID(LOWORD(g_Language));
        g_VerticalCandidates = true;
        g_LanguageSymbol = L"\x4e2d";
        if (subLanguage != SUBLANG_CHINESE_TRADITIONAL)
        {
            g_LanguageSymbol = L"A";
            if (subLanguage == SUBLANG_CHINESE_SIMPLIFIED)
            {
                g_LanguageSymbol = L"\x4e2d";
                g_VerticalCandidates = GetIMEID(0) == 0;
            }
        }
    }
    else if (language == LANG_JAPANESE)
    {
        g_VerticalCandidates = true;
        g_LanguageSymbol = L"\x3042";
    }
    else if (language == LANG_KOREAN)
    {
        g_VerticalCandidates = false;
        g_LanguageSymbol = L"\xac00";
    }
    else
        g_LanguageSymbol = L"A";
    char codePage[8];
    GetLocaleInfoA(LOWORD(g_Language), LOCALE_IDEFAULTANSICODEPAGE, codePage, sizeof(codePage));
    g_CodePage = ParseUnsigned(codePage);
    for (int index = 0; index < 256; ++index)
        g_LeadBytes[index] = (BYTE)IsDBCSLeadByteEx(g_CodePage, (BYTE)index);
}

void IMEUI_UpdateCandidateList(HWND window)
{
    HIMC context = ImmGetContext(window);
    if (!context) return;
    CANDIDATELIST* list;
    g_ShowReading = false;
    if (!AllocateCandidates(context, 0, &list)) return;
    g_CandidateSelection = (int)list->dwSelection;
    g_CandidateCount = (int)list->dwCount;
    DWORD start = 0;
    if (LOWORD(g_Language) == LANG_ID_CHINESE_SIMPLIFIED && GetIMEID(0))
    {
        DWORD accumulated = 0;
        DWORD index = 0;
        for (; index < list->dwCount; ++index)
        {
            const wchar_t* text = reinterpret_cast<const wchar_t*>(reinterpret_cast<BYTE*>(list) + list->dwOffset[index]);
            DWORD length = (DWORD)wcslen(text) + 1;
            if (accumulated + length > 18)
            {
                if (index > list->dwSelection) break;
                start = index;
                accumulated = length;
            }
            else accumulated += length;
        }
        g_CandidatePageSize = (int)(index - start);
    }
    else
    {
        g_CandidatePageSize = list->dwPageSize < 10 ? list->dwPageSize : 10;
        start = (list->dwSelection / g_CandidatePageSize) * g_CandidatePageSize;
    }
    if (LOWORD(g_Language) == LANG_ID_CHINESE_SIMPLIFIED && !GetIMEID(0))
        g_CandidateSelection = -1;
    else
        g_CandidateSelection -= start;
    memset(g_Candidates, 0, sizeof(g_Candidates));
    DWORD displayIndex = 0;
    for (DWORD index = start; index < list->dwCount && displayIndex < (DWORD)g_CandidatePageSize; ++index)
    {
        const wchar_t* text = reinterpret_cast<const wchar_t*>(reinterpret_cast<BYTE*>(list) + list->dwOffset[index]);
        FormatCandidate(g_Candidates[displayIndex], (int)displayIndex + 1, text);
        ++displayIndex;
    }
    free(list);
    ImmReleaseContext(window, context);
    if (PRIMARYLANGID(LOWORD(g_Language)) == LANG_KOREAN || (LOWORD(g_Language) == LANG_ID_CHINESE_TRADITIONAL && !GetIMEID(0)))
        g_CandidateSelection = -1;
}

// The reading-string records inside the private context data (INPUTCONTEXT::hPrivate) of the
// legacy Chinese IMEs that have no GetReadingString export. Undocumented: each IME's own data,
// with no SDK or DDK declaration; these are the layouts IMEUI_GetReadingString reads (the same
// ones the DirectX SDK's IME sample reads). Only the fields read are named.
//
// New Phonetic / ChanJie (CHT 4.2-4.4) and MSPY (CHS 4.1).
struct IMEReadingRecord4
{
    unsigned char Unknown00[0x38];
    unsigned char Reading[0x64];   // +0x38 the reading string, WCHARs
    DWORD Length;                  // +0x9C characters in Reading
    DWORD Error;                   // +0xA0 the first character in error
};
static_assert(offsetof(IMEReadingRecord4, Length) == 0x9C, "reading record Length");
static_assert(offsetof(IMEReadingRecord4, Error) == 0xA0, "reading record Error");

// The typing record of CHT 5.0 (ANSI) and CHT 5.1 / 5.2, CHS 5.3 (Unicode): sixteen
// characters of reading string, then its length and the first character in error.
struct IMETypingInfoA
{
    unsigned char Unknown00[0x40];
    unsigned char Reading[0x10];   // +0x40 chars
    DWORD Length;                  // +0x50
    DWORD Error;                   // +0x54
};
static_assert(offsetof(IMETypingInfoA, Length) == 0x50, "typing record A Length");
static_assert(offsetof(IMETypingInfoA, Error) == 0x54, "typing record A Error");

struct IMETypingInfoW
{
    unsigned char Unknown00[0x40];
    unsigned char Reading[0x20];   // +0x40 WCHARs
    DWORD Length;                  // +0x60
    DWORD Error;                   // +0x64
};
static_assert(offsetof(IMETypingInfoW, Length) == 0x60, "typing record W Length");
static_assert(offsetof(IMETypingInfoW, Error) == 0x64, "typing record W Error");

void IMEUI_GetReadingString(HWND window)
{
    DWORD id = GetIMEID(0);
    if (!id) return;
    HIMC context = ImmGetContext(window);
    if (!context) return;
    unsigned length = 0;
    unsigned error = 0;
    const BYTE* text = NULL;
    bool unicode = false;
    INPUTCONTEXT* lockedContext = NULL;
    BYTE* privateObject = NULL;
    std::vector<wchar_t> reading;
    if (g_GetReadingString)
    {
        BOOL vertical;
        UINT maxLength;
        length = g_GetReadingString(context, 0, NULL, reinterpret_cast<int*>(&error), &vertical, &maxLength);
        if (length)
        {
            reading.resize(length);
            length = g_GetReadingString(context, length, reading.data(), reinterpret_cast<int*>(&error), &vertical, &maxLength);
            text = reinterpret_cast<const BYTE*>(reading.data());
        }
        unicode = true;
        g_HorizontalReading = !vertical;
    }
    else
    {
        lockedContext = static_cast<INPUTCONTEXT*>(g_LockImc(context));
        HIMCC privateHandle = lockedContext->hPrivate;
        BYTE* record = NULL;
        switch (id)
        {
        case IME_ID_CHT_4_2:
        case IME_ID_CHT_4_3:
        case IME_ID_CHT_4_4:
            privateObject = static_cast<BYTE*>(g_LockImcc(privateHandle));
            record = *reinterpret_cast<BYTE**>(privateObject + 0x18);
            if (record) { const IMEReadingRecord4* reading4 = reinterpret_cast<const IMEReadingRecord4*>(record); length = reading4->Length; error = reading4->Error; text = reading4->Reading; unicode = true; }
            break;
        case IME_ID_CHS_4_1:
        {
            unsigned offset = GetIMEID(1) < 2 ? 0x1c : 0x20;
            privateObject = static_cast<BYTE*>(g_LockImcc(privateHandle));
            record = *reinterpret_cast<BYTE**>(privateObject + offset);
            if (!record)
                break;

            const IMEReadingRecord4* reading4 = reinterpret_cast<const IMEReadingRecord4*>(record);
            length = reading4->Length;
            error = reading4->Error;
            if (error >= length) error = length;
            text = reading4->Reading;
            unicode = true;
            break;
        }
        case IME_ID_CHS_4_2:
            privateObject = static_cast<BYTE*>(g_LockImcc(privateHandle));
            record = *reinterpret_cast<BYTE**>(privateObject + 0x20);
            if (record)
            {
                bool nt = g_Version.dwPlatformId == VER_PLATFORM_WIN32_NT;
                length = *reinterpret_cast<unsigned*>(record + (nt ? 0x60 : 0x50));
                error = *reinterpret_cast<unsigned*>(record + (nt ? 0x64 : 0x54));
                text = record + 0x40;
                unicode = nt;
            }
            break;
        case IME_ID_CHT_5_0:
            privateObject = static_cast<BYTE*>(g_LockImcc(privateHandle));
            record = *reinterpret_cast<BYTE**>(privateObject + 0x0c);
            if (record) record = *reinterpret_cast<BYTE**>(record + 0x20);
            if (record) { const IMETypingInfoA* typing = reinterpret_cast<const IMETypingInfoA*>(record); length = typing->Length; error = typing->Error; text = typing->Reading; }
            break;
        case IME_ID_CHT_5_1:
        case IME_ID_CHT_5_2:
        case IME_ID_CHS_5_3:
            privateObject = static_cast<BYTE*>(g_LockImcc(privateHandle));
            record = *reinterpret_cast<BYTE**>(privateObject + 4);
            if (record) record = *reinterpret_cast<BYTE**>(record + 0x18);
            if (record) { const IMETypingInfoW* typing = reinterpret_cast<const IMETypingInfoW*>(record); length = typing->Length; error = typing->Error; text = typing->Reading; unicode = true; }
            break;
        }
        for (int index = 0; index < 4; ++index) g_Candidates[index][0] = 0;
    }
    g_CandidateSelection = -1;
    g_CandidateCount = length;
    unsigned displayIndex = 0;
    if (unicode)
    {
        for (; displayIndex < length; ++displayIndex)
        {
            if (error <= displayIndex && g_CandidateSelection == -1) g_CandidateSelection = displayIndex;
            g_Candidates[displayIndex][0] = reinterpret_cast<const wchar_t*>(text)[displayIndex];
            g_Candidates[displayIndex][1] = 0;
        }
    }
    else
    {
        for (unsigned byteIndex = 0; byteIndex < length; ++byteIndex)
        {
            if (error <= byteIndex && g_CandidateSelection == -1) g_CandidateSelection = displayIndex;
            bool lead = g_LeadBytes[text[byteIndex]] != 0;
            MultiByteToWideChar(g_CodePage, 0, reinterpret_cast<const char*>(text + byteIndex), lead ? 2 : 1, g_Candidates[displayIndex], 1);
            if (lead) ++byteIndex;
            ++displayIndex;
        }
        g_CandidateCount = displayIndex;
    }
    g_Candidates[displayIndex][0] = 0;
    if (!g_GetReadingString)
    {
        g_UnlockImcc(lockedContext->hPrivate);
        g_UnlockImc(context);
        UpdateReadingOrientation(id);
    }
    ImmReleaseContext(window, context);
    g_ShowReading = true;
    if (g_HorizontalReading) AssembleReading();
    g_CandidatePageSize = 10;
}

DWORD IMEUI_GetCodePage()
{
    return g_CodePage;
}

// Types and helpers local to this file.
namespace
{
    DWORD g_LastCaretTick = 0;
    bool g_CaretVisible = false;
    wchar_t g_RenderedComposition[256] = {};

    void DrawCompositionCaret(int x, int y, int height)
    {
        if (g_CaretVisible) g_DrawRect(x, y + 1, x + 2, y + height - 1, g_CompositionColor);
    }

    struct CompositionLayout
    {
        int AnchorX;      // where the candidate list goes (before its fit to the screen)
        int AnchorY;
        int FontHeight;   // the composition font's height
    };

    // The composition string (and, at support level 2, its caret and line text); returns where
    // the candidate list goes and the composition font's height.
    CompositionLayout RenderComposition(bool drawComposition)
    {
        DWORD tick = GetTickCount();
        if (tick - g_LastCaretTick > g_CaretBlinkInterval)
        {
            g_CaretVisible = !g_CaretVisible;
            g_LastCaretTick = tick;
        }
        g_CompositionFont->SetColor(g_CompositionColor);
        int length = (int)wcslen(g_Composition);
        int x = g_Position.x;
        int y = g_Position.y;
        int spaceWidth = 0;
        int fontHeight = 0;
        g_CompositionFont->GetTextExtent(L" ", &spaceWidth, &fontHeight);
        if (g_SupportLevel == IME_SUPPORT_SEND_COMPOSITION && g_ClientCaret && g_Composition[0])
        {
            wchar_t saved = g_Composition[g_ClientCaret];
            g_Composition[g_ClientCaret] = 0;
            int width;
            int height;
            g_CompositionFont->GetTextExtent(g_Composition, &width, &height);
            x -= width;
            g_Composition[g_ClientCaret] = saved;
        }
        int startX = x;
        int anchorX = 0;
        int anchorY = 0;
        int renderedLength = 0;
        int index = 0;
        if (PRIMARYLANGID(LOWORD(g_Language)) != LANG_KOREAN || g_CaretVisible)
        {
            for (; index < length; ++index)
            {
                int previousX = x;
                wchar_t saved = g_Composition[index + 1];
                g_Composition[index + 1] = 0;
                int width;
                g_CompositionFont->GetTextExtent(g_Composition, &width, &fontHeight);
                x = width + startX;
                g_Composition[index + 1] = saved;
                DWORD background = 0;
                bool target = false;
                BYTE attribute = g_CompositionAttributes[index];
                if (attribute <= ATTR_INPUT_ERROR)
                {
                    background = g_CompositionBackgrounds[attribute];
                    if (attribute == ATTR_TARGET_CONVERTED && LOWORD(GetIMEID(0)) != LANG_ID_CHINESE_SIMPLIFIED) target = true;
                }
                if (g_SupportLevel == IME_SUPPORT_SEND_COMPOSITION)
                {
                    if (drawComposition && previousX >= g_Bounding.left && previousX <= g_Bounding.right)
                        g_DrawRect(previousX, y, x, y + fontHeight, background);
                }
                else if (g_SupportLevel == IME_SUPPORT_DRAW_COMPOSITION)
                {
                    g_DrawRect(previousX, y, x, y + fontHeight, background);
                    if (renderedLength < 251) g_RenderedComposition[renderedLength++] = g_Composition[index];
                    if (index == g_ClientCaret) DrawCompositionCaret(previousX, y, fontHeight);
                }
                if ((target && !anchorX) || (LOWORD(GetIMEID(0)) == LANG_ID_CHINESE_SIMPLIFIED && index == g_CompositionCursor))
                {
                    anchorX = previousX;
                    anchorY = y;
                }
            }
        }
        if (g_SupportLevel == IME_SUPPORT_DRAW_COMPOSITION)
        {
            if (length && index == g_ClientCaret) DrawCompositionCaret(x, y, fontHeight);
            g_RenderedComposition[renderedLength] = 0;
            g_RenderedComposition[renderedLength + 1] = 0;
            int lineX = g_Position.x;
            int lineY = g_Position.y;
            wchar_t* line = g_RenderedComposition;
            while (*line && line - g_RenderedComposition < 256)
            {
                g_CompositionFont->SetPosition(lineX, lineY);
                g_CompositionFont->Draw(line);
                line += wcslen(line) + 1;
                lineY += fontHeight;
                lineX = g_Bounding.left;
            }
        }
        CompositionLayout layout;
        layout.AnchorX = anchorX;
        layout.AnchorY = anchorY;
        layout.FontHeight = fontHeight;
        return layout;
    }

    // The candidate list, or the reading window when the reading is shown horizontally, at Layout's
    // anchor.
    void RenderCandidates(const CompositionLayout& layout)
    {
        int anchorX = layout.AnchorX;
        int anchorY = layout.AnchorY;
        const int fontHeight = layout.FontHeight;
        int spaceWidth = 0;
        if (!anchorX) { anchorX = g_Position.x; anchorY = g_Position.y; }
        int digitWidth = 0;
        int maxWidth = 0;
        int maxHeight = 0;
        g_CompositionFont->GetTextExtent(L"0", &digitWidth, &maxHeight);
        g_CompositionFont->GetTextExtent(L" ", &spaceWidth, &maxHeight);
        int padding = (unsigned)(spaceWidth + 1) >> 1;
        int widths[10];
        int totalWidth = 0;
        if (g_ShowReading && g_HorizontalReading)
            g_CompositionFont->GetTextExtent(g_Reading, &maxWidth, &maxHeight);
        else
        {
            for (int candidateIndex = 0; g_Candidates[candidateIndex][0] && candidateIndex < g_CandidatePageSize; ++candidateIndex)
            {
                int width;
                int height;
                g_CompositionFont->GetTextExtent(g_Candidates[candidateIndex], &width, &height);
                if (width > maxWidth) maxWidth = width;
                if (height > maxHeight) maxHeight = height;
                widths[candidateIndex] = width;
                totalWidth += width;
            }
        }
        int count = g_ShowReading && g_CandidateCount < g_CandidatePageSize ? g_CandidateCount : g_CandidatePageSize;
        int outerHeight = (g_VerticalCandidates && (!g_ShowReading || !g_HorizontalReading) ? count * maxHeight : maxHeight) + 2;
        if ((unsigned)(anchorY + fontHeight + outerHeight) > (unsigned)g_ScreenHeight) anchorY -= outerHeight;
        else anchorY += fontHeight;
        if (anchorY < 0) anchorY = 0;
        int outerWidth;
        if (!g_ShowReading && LOWORD(GetIMEID(0)) == LANG_ID_CHINESE_SIMPLIFIED) outerWidth = totalWidth + count * padding;
        else if (g_ShowReading && g_HorizontalReading) outerWidth = maxWidth + padding * 2 + 2;
        else if (!g_VerticalCandidates && !g_ShowReading) outerWidth = (maxWidth + 1) * count + 1;
        else outerWidth = maxWidth + padding * 2 + 2;
        if (anchorX < 0) anchorX = 0;
        int right = anchorX + outerWidth;
        int bottom = anchorY + outerHeight;
        g_DrawRect(anchorX, anchorY, right, bottom, g_Appearance.CandidateSelectedTextColor);
        int innerX = anchorX + 1;
        int innerY = anchorY + 1;
        --right;
        --bottom;
        if (!g_ShowReading && LOWORD(GetIMEID(0)) != LANG_ID_CHINESE_SIMPLIFIED)
        {
            if (!g_VerticalCandidates)
            {
                int cellX = innerX;
                for (int candidateIndex = 0; candidateIndex < count; ++candidateIndex)
                {
                    g_DrawRect(cellX, innerY, cellX + maxWidth, bottom, g_Appearance.CandidateTextColor);
                    cellX += maxWidth + 1;
                }
            }
            else
            {
                int divider = innerX + ((unsigned)spaceWidth >> 1) + padding + digitWidth - 1;
                g_DrawRect(innerX, innerY, divider, bottom, g_Appearance.CandidateTextColor);
                g_DrawRect(divider + 1, innerY, right, bottom, g_Appearance.CandidateTextColor);
            }
        }
        else g_DrawRect(innerX, innerY, right, bottom, g_Appearance.CandidateTextColor);
        DWORD inverseColor = ~(g_CandidateColor & 0xffffff) - 0x01000000;
        if (g_ShowReading && g_HorizontalReading)
        {
            int textX = innerX + padding;
            int leftWidth = -1;
            if (g_ReadingSelection >= 0)
            {
                wchar_t prefix[256];
                wcscpy(prefix, g_Reading);
                prefix[g_ReadingSelection + 1] = 0;
                int rightWidth;
                int height;
                g_CompositionFont->GetTextExtent(prefix, &rightWidth, &height);
                wchar_t saved = prefix[g_ReadingSelection];
                prefix[g_ReadingSelection] = 0;
                g_CompositionFont->GetTextExtent(prefix, &leftWidth, &height);
                prefix[g_ReadingSelection] = saved;
                g_DrawRect(textX + leftWidth, innerY, textX + rightWidth, innerY + maxHeight, g_Appearance.CandidateSelectedTextColor);
            }
            g_CompositionFont->SetPosition(textX, innerY);
            g_CompositionFont->SetColor(g_CandidateColor);
            g_CompositionFont->Draw(g_Reading);
            if (leftWidth < 0)
                return;

            g_CompositionFont->SetPosition(textX + leftWidth, innerY);
            g_CompositionFont->SetColor(inverseColor);
            wchar_t selected[256];
            wcscpy(selected, g_Reading);
            selected[g_ReadingSelection + 1] = 0;
            g_CompositionFont->Draw(selected + g_ReadingSelection);
            return;
        }
        for (int candidateIndex = 0; candidateIndex < g_CandidatePageSize; ++candidateIndex)
        {
            if (candidateIndex >= g_CandidateCount) return;
            if (candidateIndex == g_CandidateSelection)
            {
                g_CompositionFont->SetColor(inverseColor);
                if (!g_ShowReading && !g_VerticalCandidates)
                    g_DrawRect(innerX, innerY, innerX + widths[candidateIndex], innerY + maxHeight, g_Appearance.CandidateSelectedTextColor);
                else
                    g_DrawRect(innerX, innerY + maxHeight * candidateIndex, innerX + outerWidth - 1, innerY + maxHeight * (candidateIndex + 1), g_Appearance.CandidateSelectedTextColor);
            }
            else g_CompositionFont->SetColor(g_CandidateColor);
            if (g_Candidates[candidateIndex][0])
            {
                if (!g_ShowReading && !g_VerticalCandidates)
                    g_CompositionFont->SetPosition(innerX + ((unsigned)spaceWidth >> 1), innerY);
                else g_CompositionFont->SetPosition(innerX + padding, innerY + maxHeight * candidateIndex);
                g_CompositionFont->Draw(g_Candidates[candidateIndex]);
            }
            if (!g_ShowReading && !g_VerticalCandidates)
                innerX += LOWORD(GetIMEID(0)) == LANG_ID_CHINESE_SIMPLIFIED ? widths[candidateIndex] + padding : maxWidth + 1;
        }
    }
} // namespace

void IMEUI_Render(bool drawComposition, bool showToolbar)
{
    if (!g_Initialized || !g_Enabled || !g_CompositionFont || (!drawComposition && !showToolbar)) return;
    if (g_SupportLevel == IME_SUPPORT_DRAW_COMPOSITION && !showToolbar) return;
    if (showToolbar) IMEUI_RenderToolbar(g_Appearance, g_Bounding, g_ScreenWidth, g_ScreenHeight, g_IMEState, g_Language, g_LanguageSymbol);
    const CompositionLayout layout = RenderComposition(drawComposition);
    if (!showToolbar || !g_CandidateCount || !g_Candidates[0][0]) return;
    RenderCandidates(layout);
}

// Helpers local to this file.
namespace
{
    // WM_IME_COMPOSITION: the result string is sent, the composition string and its attributes
    // taken (with the Chinese Traditional IME without an id, its four reading characters as
    // candidates), the caret read and, at support level 3, the string sent with the caret moved.
    void OnComposition(HWND window, LPARAM messageData)
    {
        HIMC context = ImmGetContext(window);
        if (!context) return;
        wchar_t text[256];
        if (messageData & GCS_RESULTSTR)
        {
            DWORD size = GetComposition(context, GCS_RESULTSTR, text, 256);
            text[(size & ~1u) / 2] = 0;
            int length = (int)wcslen(text);
            RemoveComposition(g_Window, false, length);
            wcscpy(g_Composition, text);
            SendComposition();
            ResetComposition();
        }
        if (messageData & GCS_COMPSTR)
        {
            DWORD size = GetComposition(context, GCS_COMPSTR, text, 256);
            text[(size & ~1u) / 2] = 0;
            int length = (int)wcslen(text);
            RemoveComposition(g_Window, false, length);
            wcscpy(g_Composition, text);
            LONG attributeSize = GetComposition(context, GCS_COMPATTR, g_CompositionAttributes, 256);
            g_CompositionAttributes[attributeSize] = 0;
            if (LOWORD(g_Language) == LANG_ID_CHINESE_TRADITIONAL && !GetIMEID(0))
            {
                if (!length) g_CandidateCount = 0;
                else
                {
                    g_CandidateCount = 4;
                    g_CandidateSelection = -1;
                    for (int index = 3; index >= 0; --index)
                    {
                        g_Candidates[index][0] = index < length ? g_Composition[index] : 0;
                        if (index < length) g_Candidates[index][1] = 0;
                    }
                    memset(g_Composition, 0, 8);
                    g_CandidatePageSize = 10;
                    g_ShowReading = true;
                    UpdateReadingOrientation(0);
                    if (g_HorizontalReading) AssembleReading();
                }
            }
            g_ClientCaret = GetComposition(context, GCS_CURSORPOS, NULL, 0);
            g_CompositionCursor = g_ClientCaret;
            if (g_SupportLevel == IME_SUPPORT_SEND_COMPOSITION)
            {
                SendComposition();
                SendKey(VK_LEFT, (unsigned)wcslen(g_Composition + g_ClientCaret));
            }
        }
        ImmReleaseContext(window, context);
    }
} // namespace

int IMEUI_ProcessMessage(HWND window, UINT messageID, WPARAM messageParam, LPARAM messageData, BOOL* handled)
{
    *handled = FALSE;
    if (!g_Initialized || g_Disabled) return 0;
    switch (messageID)
    {
    case WM_INPUTLANGCHANGE:
        {
            DWORD oldLanguage = PRIMARYLANGID(LOWORD(g_Language));
            IMEUI_GetState();
            DWORD newLanguage = PRIMARYLANGID(LOWORD(g_Language));
            if (oldLanguage != newLanguage)
            {
                DWORD requested = g_RequestedSupportLevel;
                IMEUI_SetSupportLevel(newLanguage == LANG_KOREAN ? IME_SUPPORT_SEND_COMPOSITION : requested);
                g_RequestedSupportLevel = requested;
            }
            SetupReadingApi();
            if (!g_ShowReadingWindow)
                return 0;

            HIMC context = ImmGetContext(g_Window);
            if (context)
            {
                g_ShowReadingWindow(context, FALSE);
                ImmReleaseContext(g_Window, context);
            }
            return 0;
        }
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
    case WM_KEYUP:
    case WM_SYSKEYUP:
        {
            static DWORD modifierState[3] = { 0x80000000, 0x80000000, 0x80000000 };
            if (messageID == WM_KEYUP || messageID == WM_SYSKEYUP)
            {
                unsigned modifier = 0;
                for (; modifier < 3; ++modifier)
                {
                    unsigned key = modifier == 0 ? VK_MENU : modifier == 1 ? VK_CONTROL : VK_SHIFT;
                    if (!(modifierState[modifier] & 0x80000000) && messageParam != key && GetAsyncKeyState(key) >= 0)
                    {
                        PostMessageA(GetFocus(), WM_KEYUP, key, (modifierState[modifier] & 0x01ff0000) | 0xc0000001);
                        break;
                    }
                }
            }
            if (messageParam == VK_MENU) modifierState[0] = (DWORD)messageData;
            else if (messageParam == VK_CONTROL) modifierState[1] = (DWORD)messageData;
            else if (messageParam == VK_SHIFT) modifierState[2] = (DWORD)messageData;
            return 0;
        }
    case WM_IME_SETCONTEXT:
        return 0;
    case WM_IME_STARTCOMPOSITION:
        ResetComposition();
        *handled = TRUE;
        return 0;
    case WM_IME_ENDCOMPOSITION:
        RemoveComposition(g_Window, true, 0);
        ResetComposition();
        return 0;
    case WM_IME_COMPOSITION:
        *handled = TRUE;
        OnComposition(window, messageData);
        return 0;
    case WM_IME_NOTIFY:
        switch (messageParam)
        {
        case IMN_SETCONVERSIONMODE:
        case IMN_SETOPENSTATUS:
            IMEUI_GetState();
            return 0;
        case IMN_OPENCANDIDATE:
        case IMN_CHANGECANDIDATE:
            g_CandidateListOpen = true;
            *handled = TRUE;
            IMEUI_UpdateCandidateList(window);
            return 0;
        case IMN_CLOSECANDIDATE:
            g_CandidateListOpen = false;
            if (!g_ShowReading)
            {
                g_CandidateCount = 0;
                memset(g_Candidates, 0, sizeof(g_Candidates));
                *handled = TRUE;
            }
            return 0;
        case IMN_PRIVATE:
            {
                if (!g_CandidateListOpen) IMEUI_GetReadingString(window);
                DWORD id = GetIMEID(0);
                bool handledFlag;
                switch (id)
                {
                case IME_ID_CHS_4_1:
                case IME_ID_CHS_4_2:
                case IME_ID_CHT_4_2:
                case IME_ID_CHT_4_3:
                case IME_ID_CHT_4_4:
                    handledFlag = messageData == 1 || messageData == 2;
                    break;
                case IME_ID_CHT_5_0:
                case IME_ID_CHT_5_1:
                case IME_ID_CHT_5_2:
                case IME_ID_CHS_5_3:
                case IME_ID_CHT_6_0:
                    handledFlag = messageData == 0x10 || messageData == 0x11 || messageData == 0x1a || messageData == 0x1b || messageData == 0x1c;
                    break;
                default:
                    return 0;
                }
                if (handledFlag) *handled = TRUE;
                return 0;
            }
        default:
            *handled = TRUE;
            return 0;
        }
    default:
        return 0;
    }
}
// Helpers local to this file.
namespace
{
    int ParseUnsigned(const char* text)
    {
        if (!text) return 0;
        unsigned result = 0;
        if (text[0] == '0' && (text[1] == 'X' || text[1] == 'X'))
        {
            text += 2;
            while (*text)
            {
                unsigned digit;
                if (*text >= '0' && *text <= '9') digit = *text - '0';
                else if (*text >= 'A' && *text <= 'F') digit = *text - 'A' + 10;
                else if (*text >= 'a' && *text <= 'f') digit = *text - 'a' + 10;
                else break;
                result = result * 16 + digit;
                ++text;
            }
        }
        else
        {
            while (*text >= '0' && *text <= '9')
                result = result * 10 + *text++ - '0';
        }
        return (int)result;
    }

    DWORD GetIMEID(unsigned index)
    {
        if (index > 1) return 0;
        if (g_IMEIDLayout == g_KeyboardLayout) return g_IMEID[index];
        g_IMEIDLayout = g_KeyboardLayout;
        DWORD layout = (DWORD)reinterpret_cast<UINT_PTR>(g_KeyboardLayout);
        WORD language = LOWORD(layout);
        if (layout == 0xe0080404 || layout == 0xe0090404 || layout == 0xe00e0804)
        {
            char fileName[1024];
            if (ImmGetIMEFileNameA(g_KeyboardLayout, fileName, 1023))
            {
                bool recognized = g_GetReadingString != NULL;
                static const char* names[] = { "TINTLGNT.IME", "CINTLGNT.IME", "MSTCIPHA.IME", "PINTLGNT.IME", "MSSCIPYA.IME" };
                for (int nameIndex = 0; nameIndex < 5 && !recognized; ++nameIndex)
                    if (CompareStringA(MAKELCID(MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), SORT_DEFAULT), NORM_IGNORECASE, fileName, -1, names[nameIndex], -1) == CSTR_EQUAL)
                        recognized = true;
                if (recognized)
                {
                    DWORD handle;
                    DWORD size = GetFileVersionInfoSizeA(fileName, &handle);
                    if (size)
                    {
                        void* data = malloc(size);
                        if (data && GetFileVersionInfoA(fileName, handle, size, data))
                        {
                            VS_FIXEDFILEINFO* version;
                            UINT versionSize;
                            if (VerQueryValueA(data, "\\", reinterpret_cast<void**>(&version), &versionSize))
                            {
                                DWORD id = (((version->dwFileVersionMS & 0xff) << 8) | (version->dwFileVersionMS & 0xffff0000)) * 256;
                                bool versionRecognized = g_GetReadingString != NULL;
                                if (language == LANG_ID_CHINESE_TRADITIONAL)
                                    versionRecognized = versionRecognized || id == IME_VERSION_4_2 || id == IME_VERSION_4_3 || id == IME_VERSION_4_4 || id == IME_VERSION_5_0 || id == IME_VERSION_5_1 || id == IME_VERSION_5_2 || id == IME_VERSION_6_0;
                                else if (language == LANG_ID_CHINESE_SIMPLIFIED)
                                    versionRecognized = versionRecognized || id == IME_VERSION_4_1 || id == IME_VERSION_4_2 || id == IME_VERSION_5_3;
                                if (versionRecognized)
                                {
                                    g_IMEID[0] = id | language;
                                    g_IMEID[1] = version->dwFileVersionLS;
                                    free(data);
                                    // Retail returns first ID on the first lookup, irrespective of Index.
                                    return g_IMEID[0];
                                }
                            }
                        }
                        free(data);
                    }
                }
            }
        }
        g_IMEID[0] = g_IMEID[1] = 0;
        return g_IMEID[index];
    }

    void SetupReadingApi()
    {
        g_GetReadingString = NULL;
        g_ShowReadingWindow = NULL;
        char fileName[264];
        if (!ImmGetIMEFileNameA(g_KeyboardLayout, fileName, 260))
            return;

        HMODULE library = LoadLibraryA(fileName);
        if (library)
        {
            g_GetReadingString = reinterpret_cast<PfnGetreadingstringFn>(GetProcAddress(library, "GetReadingString"));
            g_ShowReadingWindow = reinterpret_cast<PfnShowreadingwindowFn>(GetProcAddress(library, "ShowReadingWindow"));
        }
    }
    // FUN_067142e0: synthesized cursor keys do not feed the client's normal key filtering.
    void SendKey(unsigned key, unsigned count)
    {
        if (!count) return;
        for (unsigned index = 0; index < count; ++index)
        {
            if (g_SendKey) g_SendKey(key);
            else
            {
                g_SyntheticKey = true;
                SendMessageA(g_Window, WM_KEYDOWN, key, 0);
                g_SyntheticKey = false;
            }
        }
        if (!g_SendKey)
        {
            g_SyntheticKey = true;
            SendMessageA(g_Window, WM_KEYUP, key, 0);
            g_SyntheticKey = false;
        }
    }

    void MoveCompositionCaretToEnd()
    {
        SendKey(VK_RIGHT, (unsigned)(wcslen(g_Composition) - g_CompositionCursor));
    }

    // FUN_06714360(HWND, bool, int); the HWND parameter is real.
    void RemoveComposition(HWND window, bool all, int newLength)
    {
        if (g_SupportLevel != 3) return;
        int length = (int)wcslen(g_Composition);
        MoveCompositionCaretToEnd();
        if (all || g_InsertMode) newLength = 0;
        if (newLength < length)
        {
            for (int index = 0; index < length - newLength; ++index)
            {
                if (g_SendKey) g_SendKey(VK_BACK);
                else
                {
                    g_SyntheticKey = true;
                    SendMessageA(window, WM_KEYDOWN, VK_BACK, 0);
                    g_SyntheticKey = false;
                }
                if (!g_SendKey) SendMessageA(window, WM_CHAR, VK_BACK, 0);
            }
            if (!g_SendKey)
            {
                g_SyntheticKey = true;
                SendMessageA(window, WM_KEYUP, VK_BACK, 0);
                g_SyntheticKey = false;
                SendKey(VK_LEFT, newLength);
                return;
            }
        }
        else newLength = length;
        SendKey(VK_LEFT, newLength);
    }

    void ResetComposition()
    {
        memset(g_Composition, 0, sizeof(g_Composition));
        memset(g_CompositionAttributes, 0, sizeof(g_CompositionAttributes));
        g_ClientCaret = 0;
        g_CompositionCursor = 0;
    }

    void FormatCandidate(wchar_t* destination, int number, const wchar_t* source)
    {
        *destination++ = (wchar_t)(number % 10 + L'0');
        if (g_VerticalCandidates) *destination++ = L' ';
        while (*source) *destination++ = *source++;
        if (!g_VerticalCandidates) *destination++ = L' ';
        *destination = 0;
    }
    DWORD AllocateCandidates(HIMC context, DWORD index, CANDIDATELIST** output)
    {
        DWORD size = g_UnicodeIME ? ImmGetCandidateListW(context, index, NULL, 0) : ImmGetCandidateListA(context, index, NULL, 0);
        if (!size) return 0;
        CANDIDATELIST* list = static_cast<CANDIDATELIST*>(malloc(size));
        if (g_UnicodeIME)
        {
            *output = list;
            return ImmGetCandidateListW(context, index, list, size);
        }
        if (!list) return 0;
        DWORD result = ImmGetCandidateListA(context, index, list, size);
        if (!result)
        {
            free(list);
            return 0;
        }
        DWORD unicodeSize = list->dwOffset[0];
        for (DWORD candidateIndex = 0; candidateIndex < list->dwCount; ++candidateIndex)
        {
            const char* text = reinterpret_cast<const char*>(list) + list->dwOffset[candidateIndex];
            unicodeSize += MultiByteToWideChar(g_CodePage, 0, text, -1, NULL, 0) * 2;
        }
        CANDIDATELIST* converted = static_cast<CANDIDATELIST*>(malloc(unicodeSize));
        *output = converted;
        memcpy(converted, list, list->dwOffset[0]);
        wchar_t* next = reinterpret_cast<wchar_t*>(reinterpret_cast<BYTE*>(converted) + list->dwOffset[0]);
        for (DWORD candidateIndex = 0; candidateIndex < list->dwCount; ++candidateIndex)
        {
            converted->dwOffset[candidateIndex] = (DWORD)(reinterpret_cast<BYTE*>(next) - reinterpret_cast<BYTE*>(converted));
            const char* text = reinterpret_cast<const char*>(list) + list->dwOffset[candidateIndex];
            next += MultiByteToWideChar(g_CodePage, 0, text, -1, next, 256);
        }
        free(list);
        return unicodeSize;
    }

    LONG GetComposition(HIMC context, DWORD kind, void* output, DWORD capacity)
    {
        if (g_UnicodeIME) return ImmGetCompositionStringW(context, kind, output, capacity);
        char bytes[512];
        LONG result = ImmGetCompositionStringA(context, kind, bytes, sizeof(bytes));
        if (kind == GCS_CURSORPOS) return (DWORD)result >> 1;
        if (kind == GCS_COMPATTR)
        {
            char text[512];
            LONG textResult = ImmGetCompositionStringA(context, GCS_COMPSTR, text, sizeof(text));
            if (!textResult) textResult = ImmGetCompositionStringA(context, GCS_RESULTSTR, text, sizeof(text));
            if (!textResult) return result;
            BYTE* next = static_cast<BYTE*>(output);
            for (unsigned index = 0; index < (unsigned)result; ++index)
            {
                *next++ = (BYTE)bytes[index];
                if (g_LeadBytes[(BYTE)text[index]]) ++index;
            }
            return (LONG)(next - static_cast<BYTE*>(output));
        }
        if ((kind == GCS_COMPSTR || kind == GCS_RESULTSTR) && result)
        {
            bytes[result] = 0;
            LONG converted = MultiByteToWideChar(g_CodePage, 0, bytes, -1, static_cast<wchar_t*>(output), capacity);
            result = converted ? converted * 2 - 2 : 0;
        }
        return result;
    }
    void UpdateReadingOrientation(DWORD id)
    {
        DWORD layout = (DWORD)reinterpret_cast<UINT_PTR>(g_KeyboardLayout);
        if (layout == 0xe00e0804 || layout == 0xe0090404 || !id)
        {
            g_HorizontalReading = true;
            return;
        }
        g_HorizontalReading = false;
        if (LOWORD(id) != LANG_ID_CHINESE_TRADITIONAL) return;
        DWORD version = id & 0xffff0000;
        char keyName[260];
        lstrcpyA(keyName, "software\\microsoft\\windows\\currentversion\\");
        lstrcatA(keyName, version < 0x05010000 ? "TINTLGNT" : "MSTCIPH");
        HKEY key;
        if (RegOpenKeyExA(HKEY_CURRENT_USER, keyName, 0, KEY_READ, &key) != ERROR_SUCCESS)
            return;

        DWORD mapping;
        DWORD size = 4;
        DWORD type;
        if (RegQueryValueExA(key, "keyboard mapping", NULL, &type, reinterpret_cast<BYTE*>(&mapping), &size) == ERROR_SUCCESS)
        {
            BYTE value = (BYTE)mapping;
            if ((version <= 0x05000000 && (value == 0x22 || value == 0x23)) || ((version == 0x05010000 || version == 0x05020000) && value >= 0x22 && value <= 0x24))
                g_HorizontalReading = true;
        }
        RegCloseKey(key);
    }

    void AssembleReading()
    {
        g_ReadingSelection = -1;
        g_Reading[0] = 0;
        for (int index = 0; index < g_CandidateCount; ++index)
        {
            if (g_CandidateSelection == index) g_ReadingSelection = (int)wcslen(g_Reading);
            wcscat(g_Reading, g_Candidates[index]);
        }
    }
} // namespace
void IMEUI_SetActive(bool inactive)
{
    static bool previousInactive = true;
    static int defaultWindowSupported = -1;
    static DWORD savedFloatingFlags = 0;
    bool transition = previousInactive || inactive;
    previousInactive = inactive;
    if (!transition) return;
    if (defaultWindowSupported == -1)
        defaultWindowSupported = g_Version.dwPlatformId == VER_PLATFORM_WIN32_NT && g_Version.dwMajorVersion >= 5 && (g_Version.dwMinorVersion > 1 || (g_Version.dwMinorVersion == 1 && lstrlenA(g_Version.szCSDVersion) != 0));
    HWND imeWindow = ImmGetDefaultIMEWnd(g_Window);
    if (imeWindow && inactive && defaultWindowSupported) SendMessageA(imeWindow, WM_IME_CONTROL, 0x22, 0);
    if (SUCCEEDED(CoInitialize(NULL)))
    {
        static const CLSID languageBarClass = { 0xebb08c45, 0x6c4a, 0x4fdc, { 0xae, 0x53, 0x4e, 0xb8, 0xc4, 0xc7, 0xdb, 0x8e } };
        ITfLangBarMgr* manager = NULL;
        if (SUCCEEDED(CoCreateInstance(languageBarClass, NULL, CLSCTX_INPROC_SERVER, __uuidof(ITfLangBarMgr), reinterpret_cast<void**>(&manager))) && manager)
        {
            if (!inactive)
            {
                DWORD flags;
                if (SUCCEEDED(manager->GetShowFloatingStatus(&flags))) savedFloatingFlags = flags;
                if (!(savedFloatingFlags & TF_SFT_DESKBAND)) manager->ShowFloating(TF_SFT_HIDDEN);
            }
            else if (savedFloatingFlags) manager->ShowFloating(savedFloatingFlags);
            manager->Release();
        }
        CoUninitialize();
    }
    if (imeWindow && !inactive) SendMessageA(imeWindow, WM_IME_CONTROL, 0x21, 0);
}
