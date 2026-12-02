// Rich-edit text helpers: get, set and append the text of a rich-edit control as UTF-16
// (declared in RichEditText.h).
//
// Retail: FLServer.exe.

#include "StdAfx.h"

#include <richedit.h>

#include "RichEditText.h"

int GetRichEditText(HWND window, wchar_t* buf, int bufBytes)
{
	GETTEXTEX request;
	request.cb = bufBytes;
	request.flags = GT_DEFAULT;
	request.codepage = 1200;
	request.lpDefaultChar = NULL;
	request.lpUsedDefChar = NULL;
	return (int)SendMessageA(window, EM_GETTEXTEX, (WPARAM)&request, (LPARAM)buf);
}

void SetRichEditText(HWND window, const wchar_t* text)
{
	SETTEXTEX request;
	request.flags = ST_DEFAULT;
	request.codepage = 1200;
	SendMessageA(window, EM_SETTEXTEX, (WPARAM)&request, (LPARAM)text);
}

void AppendRichEditText(HWND window, const wchar_t* text)
{
	const LRESULT length = SendMessageA(window, WM_GETTEXTLENGTH, 0, 0);
	SendMessageA(window, EM_SETSEL, (WPARAM)length, (LPARAM)length);
	SETTEXTEX request;
	request.flags = ST_SELECTION;
	request.codepage = 1200;
	SendMessageA(window, EM_SETTEXTEX, (WPARAM)&request, (LPARAM)text);
}
