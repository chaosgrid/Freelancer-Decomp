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

// Guards the console view pointer, the FDUMP swap and the log buffer. The original creates it
// from the document's static initializer; it is defined here next to its only users.
HANDLE g_LogMutex = CreateMutexA(NULL, FALSE, NULL);

// Helpers local to this file.
namespace
{
    // The view ServerLogf writes to (set by the view ctor, cleared by its dtor).
    CFLServerView* g_LogView = NULL;
    // DACOM's FDUMP before the view replaced it.
    void(__cdecl* g_PrevFdump)(int, const char*, ...) = NULL;
    // The formatted line. The '\n' append can store its terminator one byte past the 0x400
    // the formatter fills; the extra byte keeps that store inside the array.
    char g_LogBuffer[0x400 + 1];
    // Running line number of c:\fl-server-errors.log (starts at 1).
    int g_ErrorLogLine = 1;

    // Text colours (COLORREF 0x00bbggrr).
    const COLORREF COLOR_ERROR = 0x000000ff;     // levels 0 and 1
    const COLORREF COLOR_DEFAULT = 0x0000ff00;
    const COLORREF COLOR_WARNING = 0x0000ffff;   // level 2
    const COLORREF COLOR_PROMPT = 0x00ffff00;    // lines with '>' at [5]
    const COLORREF COLOR_TEXT = 0x00ffffff;      // OnInitialUpdate

    // The CHARFORMAT every call site builds on the stack: zeroed, cbSize = sizeof(CHARFORMATA)
    // (0x3c), dwMask = CFM_COLOR, crTextColor = color.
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

IMPLEMENT_DYNCREATE(CFLServerView, CRichEditView)

BEGIN_MESSAGE_MAP(CFLServerView, CRichEditView)
	ON_WM_DESTROY()
	ON_WM_KEYDOWN()
	ON_COMMAND(ID_FILE_PRINT, &CRichEditView::OnFilePrint)
	ON_COMMAND(ID_FILE_PRINT_DIRECT, &CRichEditView::OnFilePrint)
	ON_COMMAND(ID_FILE_PRINT_PREVIEW, &CRichEditView::OnFilePrintPreview)
END_MESSAGE_MAP()

// Retail: 0x0040ded0
CFLServerView::CFLServerView()
{
	m_LineCount = 0;
	WaitForSingleObject(g_LogMutex, INFINITE);
	g_LogView = this;
	g_PrevFdump = g_Fdump;
	g_Fdump = (void(__cdecl*)(int, const char*, ...))ServerLogf;
	ReleaseMutex(g_LogMutex);
}

// Retail: 0x0040df40
CFLServerView::~CFLServerView()
{
	WaitForSingleObject(g_LogMutex, INFINITE);
	g_Fdump = g_PrevFdump;
	g_LogView = NULL;
	ReleaseMutex(g_LogMutex);
}

// Retail: 0x0040e040
BOOL CFLServerView::PreCreateWindow(CREATESTRUCT& cs)
{
	return CRichEditView::PreCreateWindow(cs);
}

// Retail: 0x0040e050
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

// Retail: 0x0040e160
BOOL CFLServerView::OnPreparePrinting(CPrintInfo* info)
{
	return DoPreparePrinting(info);
}

// Deactivates an in-place item that belongs to this view. As in the original, the base
// OnDestroy runs first; it Release()s m_lpRichEditOle without clearing it, and
// GetInPlaceActiveItem then calls IRichEditOle::GetObject through that pointer. The 2003
// riched20 still held the object; the MFC 14 / msftedit control frees it on that Release, so
// here one extra reference keeps it alive across the query (deviations.md: "FLServer:
// IRichEditOle reference across OnDestroy").
// Retail: 0x0040e170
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

// Retail: 0x0040e680
void CFLServerView::OnKeyDown(UINT charValue, UINT repCnt, UINT flags)
{
	CRichEditView::OnKeyDown(charValue, repCnt, flags);
}

// Retail: 0x0040e280
bool CFLServerView::TrimLines()
{
	CRichEditCtrl& ctrl = GetRichEditCtrl();
	int chars = 0;
	for (unsigned int line = 0; line < g_App->GetServerControl().ConsoleTrimLines; ++line)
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

// Retail: 0x0040e330
int __cdecl ServerLogf(ErrorCode code, const char* format, ...)
{
	WaitForSingleObject(g_LogMutex, INFINITE);

	ServerControl& control = g_App->GetServerControl();
	int level = ((int)(code.Value << 28)) >> 28;
	if (level > control.LogLevel)
	{
		ReleaseMutex(g_LogMutex);
		return 0;
	}
	if (level != 0)
	{
		int category = (int)code.Value >> 4;
		if (std::find(control.LogCategories.begin(), control.LogCategories.end(), category) == control.LogCategories.end())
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
	// An empty line gets the '\n' too; the original decides that by reading the zero byte
	// before the buffer.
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
	if (g_LogView->GetLineCount() > control.MaxConsoleLines && g_LogView->TrimLines())
	{
		g_LogView->SubtractLineCount(control.ConsoleTrimLines);
	}
	if (control.LogOpen)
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
