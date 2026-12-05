// Declarations of the IME engine of imeui.dll: the ImeUi_* functions that drive IMM32 and the
// Text Services Framework, and the callbacks the focus manager registers for drawing and key
// output.
//
// The functions are implemented in IMEUICore.cpp (state, composition, candidates, messages and
// rendering) and IMEUIToolbar.cpp (the IME symbol). The shared appearance structure is in
// src/include/IMEUI/IMEUI.h.
//
// Retail: imeui.dll.

#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <imm.h>

#include "IMEUI/IMEUI.h" // _IMEUI_APPEARANCE (single declaration)

#define MAX_CANDLIST 10
#define MAX_COMPSTRING_SIZE 256

// What IMEUI_GetState reports. A Chinese IME is on in alphanumeric mode when its conversion mode
// lacks IME_CMODE_NATIVE; the toolbar shows the language symbol only for IME_STATE_ON.
enum IMEState : DWORD
{
    IME_STATE_OFF = 0,
    IME_STATE_ON = 1,
    IME_STATE_ALPHANUMERIC = 2,
};

// The support levels IMEUI_SetSupportLevel accepts; it ignores other values, and a Korean layout
// always gets IME_SUPPORT_SEND_COMPOSITION.
enum IMESupportLevel : DWORD
{
    IME_SUPPORT_DRAW_COMPOSITION = 2, // IMEUI draws the composition string and its caret; the string is sent when finalized
    IME_SUPPORT_SEND_COMPOSITION = 3, // the string is sent to the window as it changes; IMEUI draws only its backgrounds
};

typedef void (*PfnDrawrectFn)(int x1, int y1, int x2, int y2, DWORD color);
typedef void (*PfnDrawfanFn)(IMEToolbarVertex* layout, unsigned count);
typedef void (*PfnSendcharFn)(unsigned character);
typedef void (*PfnSendkeyFn)(unsigned key);

// Global IME UI engine functions
bool IMEUI_Initialize(HWND window, bool disabled = false);
void IMEUI_SetState(bool state);
IMEState IMEUI_GetState();
void IMEUI_SetSupportLevel(DWORD level);
void IMEUI_SetAppearance(const IMEUIAPPEARANCE* appearance);
void IMEUI_SetInsertMode(bool insert);
bool IMEUI_IgnoreHotKey(const MSG* message);
void IMEUI_SetCaretPosition(int x, int y);
void IMEUI_SetFontAppearance(CImeUiFont_Base* font, unsigned color, const RECT* rect);
bool IMEUI_IsCompositionEmpty();
void IMEUI_SetMessageWindow(HWND window);
void IMEUI_SetActive(bool inactive);
void IMEUI_SetScreenSize(int width, int height);
void IMEUI_FinalizeString(bool sendMsg);
void IMEUI_Render(bool drawComposition, bool showToolbar);
int IMEUI_ProcessMessage(HWND window, UINT messageID, WPARAM messageParam, LPARAM messageData, BOOL* handled);
void IMEUI_CheckLanguage();
void IMEUI_UpdateCandidateList(HWND window);
void IMEUI_GetReadingString(HWND window);
DWORD IMEUI_GetCodePage();

// Global callbacks registered by IMEFocus
extern PfnDrawrectFn g_DrawRect;
extern PfnDrawfanFn g_DrawFan;
extern PfnSendcharFn g_SendChar;
extern PfnSendkeyFn g_SendKey;
void IMEUI_RenderToolbar(const IMEUIAPPEARANCE& appearance, const RECT& bounding, int screenWidth, int screenHeight, const IMEState& state, const DWORD& language, const wchar_t* const& symbol);
