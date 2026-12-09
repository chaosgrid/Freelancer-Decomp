// Rich-edit text helpers shared by the FLServer dialogs (all cdecl, UTF-16 through code page
// 1200): read, replace and append the text of a rich-edit control.
//
// Retail: FLServer.exe.

#pragma once

int GetRichEditText(HWND window, wchar_t* buf, int bufBytes);

// Replaces the whole text.
void SetRichEditText(HWND window, const wchar_t* text);

// Appends at the end through the selection.
void AppendRichEditText(HWND window, const wchar_t* text);

// The chat hooks' log line (inline in .text:004145a0, 00416670, 00418270): the text and a line
// break appended to the log, which scrolls to the new lines only when it does not have the focus.
void AppendChatLogLine(CRichEditCtrl& log, const wchar_t* text);
