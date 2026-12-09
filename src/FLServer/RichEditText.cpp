// Rich-edit text helpers: get, set and append the text of a rich-edit control as UTF-16
// (declared in RichEditText.h).
//
// Retail: FLServer.exe.

#include "StdAfx.h"

#include <richedit.h>

#include "RichEditText.h"

// Retail: 0x00409800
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

// Retail: 0x00409840
void SetRichEditText(HWND window, const wchar_t* text)
{
	SETTEXTEX request;
	request.flags = ST_DEFAULT;
	request.codepage = 1200;
	SendMessageA(window, EM_SETTEXTEX, (WPARAM)&request, (LPARAM)text);
}

// Retail: 0x00409880
void AppendRichEditText(HWND window, const wchar_t* text)
{
	const LRESULT length = SendMessageA(window, WM_GETTEXTLENGTH, 0, 0);
	SendMessageA(window, EM_SETSEL, (WPARAM)length, (LPARAM)length);
	SETTEXTEX request;
	request.flags = ST_SELECTION;
	request.codepage = 1200;
	SendMessageA(window, EM_SETTEXTEX, (WPARAM)&request, (LPARAM)text);
}

void AppendChatLogLine(CRichEditCtrl& log, const wchar_t* text)
{
	const int linesBefore = (int)::SendMessageA(log.m_hWnd, EM_GETLINECOUNT, 0, 0);
	AppendRichEditText(log.m_hWnd, text);
	AppendRichEditText(log.m_hWnd, L"\n");
	const int linesAfter = (int)::SendMessageA(log.m_hWnd, EM_GETLINECOUNT, 0, 0);
	if (::GetFocus() != log.m_hWnd)
	{
		log.LineScroll(linesAfter - linesBefore, 0);
	}
}
