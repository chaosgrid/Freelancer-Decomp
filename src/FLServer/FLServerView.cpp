// Implementation of the server console view, and ServerLogf, the server's log function: it
// filters by log level and category, and writes colour-coded lines to the console view and the
// log file.
//
// The class is declared in FLServerView.h.
//
// Retail: FLServer.exe, class CFLServerView.

#include "StdAfx.h"

#include "FLServerView.h"
#include "FLServerDoc.h"
#include "FLServerApp.h"

#include "DACOM/DACOM.h"

#include <algorithm>
#include <cstdarg>
#include <cstdio>

// .data:00427900 — guards the console view pointer, the FDUMP swap and the log buffer.
// Retail creates it from the document TU's static initializer .text:0040ddc0; it is defined
// here next to its only users.
HANDLE g_LogMutex = CreateMutexA(NULL, FALSE, NULL);

// Helpers local to this file.
namespace
{
    // .data:00427d2c — the view ServerLogf writes to (set by the view ctor, cleared by its dtor).
    CFLServerView* g_LogView = NULL;
    // .data:00427d28 — DACOM's FDUMP before the view replaced it.
    void(__cdecl* g_PrevFdump)(int, const char*, ...) = NULL;
    // .data:00427920 — the formatted line. Retail's buffer is 0x400 bytes and the '\n' append can
    // store its terminator one byte past it (into .data:00427d20); the extra byte keeps that
    // store inside this object.
    char g_LogBuffer[0x400 + 1];
    // .data:004258d4 — running line number of c:\fl-server-errors.log (starts at 1).
    int g_ErrorLogLine = 1;

    // Text colours (COLORREF 0x00bbggrr).
    const COLORREF COLOR_ERROR = 0x000000ff;     // .data:004258b8 levels 0 and 1
    const COLORREF COLOR_DEFAULT = 0x0000ff00;   // .data:004258bc
    const COLORREF COLOR_WARNING = 0x0000ffff;   // .data:004258c0 level 2
    const COLORREF COLOR_PROMPT = 0x00ffff00;    // .data:004258cc lines with '>' at [5]
    const COLORREF COLOR_TEXT = 0x00ffffff;      // .data:004258d0 OnInitialUpdate

    // The CHARFORMAT every call site builds on the stack: zeroed, cbSize = sizeof(CHARFORMATA)
    // (0x3c), dwMask = CFM_COLOR, crTextColor = Color.
    void SetViewTextColor(CRichEditView* view, COLORREF color)
    {
    	CHARFORMAT2 format;
    	memset(&format, 0, sizeof(format));
    	format.cbSize = sizeof(CHARFORMATA);
    	format.dwMask = CFM_COLOR;
    	format.crTextColor = color;
    	view->SetCharFormat(format);
    }
} // namespace

// IMPLEMENT_DYNCREATE(CFLServerView, CRichEditView): CRuntimeClass .rdata:0041d49c
// {"CFLServerView", 0x188, 0xffff, CreateObject 0040dde0, _GetBaseClass 0040de90};
// GetRuntimeClass 0040dea0.
IMPLEMENT_DYNCREATE(CFLServerView, CRichEditView)

// .rdata:0041d548 (GetMessageMap 0040dec0, base CRichEditView::messageMap 0040deb0),
// entries .rdata:0041d4b8.
BEGIN_MESSAGE_MAP(CFLServerView, CRichEditView)
	ON_WM_DESTROY()
	ON_WM_KEYDOWN()
	ON_COMMAND(ID_FILE_PRINT, &CRichEditView::OnFilePrint)
	ON_COMMAND(ID_FILE_PRINT_DIRECT, &CRichEditView::OnFilePrint)
	ON_COMMAND(ID_FILE_PRINT_PREVIEW, &CRichEditView::OnFilePrintPreview)
END_MESSAGE_MAP()

// .text:0040ded0
CFLServerView::CFLServerView()
{
	m_LineCount = 0;
	WaitForSingleObject(g_LogMutex, INFINITE);
	g_LogView = this;
	g_PrevFdump = g_Fdump;
	g_Fdump = (void(__cdecl*)(int, const char*, ...))ServerLogf;
	ReleaseMutex(g_LogMutex);
}

// .text:0040df40
CFLServerView::~CFLServerView()
{
	WaitForSingleObject(g_LogMutex, INFINITE);
	g_Fdump = g_PrevFdump;
	g_LogView = NULL;
	ReleaseMutex(g_LogMutex);
}

// .text:0040e040
BOOL CFLServerView::PreCreateWindow(CREATESTRUCT& cs)
{
	return CRichEditView::PreCreateWindow(cs);
}

// .text:0040e050
void CFLServerView::OnInitialUpdate()
{
	CRichEditView::OnInitialUpdate();
	SetViewTextColor(this, COLOR_TEXT);
	::SendMessageA(m_hWnd, EM_SETREADONLY, TRUE, 0);
	::SendMessageA(m_hWnd, EM_SETBKGNDCOLOR, 0, 0);
	m_rectMargin.SetRect(720, 720, 720, 720);
	if (g_App != NULL)
	{
		CString title;
		LoadStringChecked(title, 0xf00d);
		g_App->GetMainWnd()->SetWindowText(title);
	}
}

// .text:0040e160
BOOL CFLServerView::OnPreparePrinting(CPrintInfo* info)
{
	return DoPreparePrinting(info);
}

// .text:0040e170 — deactivate an in-place item that belongs to this view.
// Deviation: retail runs the base OnDestroy first, which Release()s m_lpRichEditOle without
// clearing it, then GetInPlaceActiveItem calls IRichEditOle::GetObject through that pointer.
// The 2003 riched20 still held the object; the MFC 14 / msftedit control frees it on that
// Release. One extra reference across the retail-order query keeps it alive (deviations.md:
// "FLServer: IRichEditOle reference across OnDestroy").
void CFLServerView::OnDestroy()
{
	IRichEditOle* const richEditOle = m_lpRichEditOle;
	if (richEditOle != NULL)
	{
		richEditOle->AddRef();
	}
	CRichEditView::OnDestroy();
	COleClientItem* activeItem = GetDocument()->GetInPlaceActiveItem(this);
	if (activeItem != NULL && activeItem->GetActiveView() == this)
	{
		activeItem->Deactivate();
	}
	if (richEditOle != NULL)
	{
		richEditOle->Release();
	}
}

// .text:0040e680
void CFLServerView::OnKeyDown(UINT charValue, UINT repCnt, UINT flags)
{
	CRichEditView::OnKeyDown(charValue, repCnt, flags);
}

// .text:0040e280
bool CFLServerView::TrimLines()
{
	CRichEditCtrl& ctrl = GetRichEditCtrl();
	int chars = 0;
	for (unsigned int line = 0; line < g_App->GetServerControl().GetConsoleTrimLines(); ++line)
	{
		chars += ctrl.LineLength(chars + 1) + 1;
	}
	if (chars <= 0)
		return true;

	ctrl.SetSel(0, chars);
	::SendMessageA(m_hWnd, EM_SETREADONLY, FALSE, 0);
	::SendMessageA(m_hWnd, WM_CLEAR, 0, 0);
	::SendMessageA(m_hWnd, EM_SETREADONLY, TRUE, 0);
	ctrl.SetSel(-1, -1);
	int lines = (int)::SendMessageA(m_hWnd, EM_GETLINECOUNT, 0, 0);
	ctrl.LineScroll(lines, 0);
	return true;
}

// .text:0040e330
int __cdecl ServerLogf(ErrorCode code, const char* format, ...)
{
	WaitForSingleObject(g_LogMutex, INFINITE);

	ServerControl& control = g_App->GetServerControl();
	int level = ((int)(code.value << 28)) >> 28;
	if (level > control.GetLogLevel())
	{
		ReleaseMutex(g_LogMutex);
		return 0;
	}
	if (level != 0)
	{
		int category = (int)code.value >> 4;
		if (std::find(control.GetLogCategories().begin(), control.GetLogCategories().end(), category) == control.GetLogCategories().end())
		{
			ReleaseMutex(g_LogMutex);
			return 0;
		}
	}

	va_list args;
	va_start(args, format);
	_vsnprintf(g_LogBuffer, 0x400, format, args);
	va_end(args);
	size_t length = strlen(g_LogBuffer);
	// Retail reads g_LogBuffer[-1] (a zero padding byte) for an empty line.
	if ((length == 0 || g_LogBuffer[length - 1] != '\n') && length < 0x400)
	{
		g_LogBuffer[length] = '\n';
		++length;
		g_LogBuffer[length] = '\0';
	}
	OutputDebugStringA(g_LogBuffer);

	if (g_LogView == NULL)
	{
		ReleaseMutex(g_LogMutex);
		return 0;
	}
	SetViewTextColor(g_LogView, COLOR_DEFAULT);
	if (level == 2)
	{
		SetViewTextColor(g_LogView, COLOR_WARNING);
	}
	if (level == 1 || level == 0)
	{
		SetViewTextColor(g_LogView, COLOR_ERROR);
	}
	if (g_LogBuffer[5] == '>')
	{
		SetViewTextColor(g_LogView, COLOR_PROMPT);
	}
	g_LogView->GetRichEditCtrl().SetSel(-1, -1);
	SendMessageA(g_LogView->m_hWnd, EM_REPLACESEL, 0, (LPARAM)g_LogBuffer);

	g_LogView->CountLine();
	if (g_LogView->GetLineCount() > control.GetMaxConsoleLines() && g_LogView->TrimLines())
	{
		g_LogView->SubtractLineCount(control.GetConsoleTrimLines());
	}
	if (control.IsLogOpen())
	{
		control.WriteLog(g_LogBuffer, (int)length);
	}
	ReleaseMutex(g_LogMutex);

	if (level != 0 && level != 1)
		return 0;

	FILE* file = fopen("c:\\fl-server-errors.log", "a+");
	if (file == NULL)
		return 0;

	if (g_ErrorLogLine == 1)
	{
		unsigned int versionHigh = g_ServerVersion >> 16;
		fprintf(file, "****** New Log (Version %d.%d Build %d) ******\n",
			(versionHigh >> 8) & 0xff, versionHigh & 0xff, g_ServerVersion & 0xffff);
	}
	fprintf(file, "%6x: %s\n", g_ErrorLogLine++, g_LogBuffer);
	fclose(file);
	return 0;
}
