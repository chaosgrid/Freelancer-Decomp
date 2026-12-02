// Rich-edit text helpers shared by the FLServer dialogs (all cdecl, UTF-16 through code page
// 1200): read, replace and append the text of a rich-edit control.
//
// Retail: FLServer.exe.

#pragma once

// .text:00409800
int GetRichEditText(HWND window, wchar_t* buf, int bufBytes);

// .text:00409840 — replaces the whole text.
void SetRichEditText(HWND window, const wchar_t* text);

// .text:00409880 — appends at the end through the selection.
void AppendRichEditText(HWND window, const wchar_t* text);
