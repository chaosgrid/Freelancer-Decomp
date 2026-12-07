// Implementation of the status summary form: the "LOADING..." marquee, the server name banner,
// the load bar and the ServerStats list.
//
// The class is declared in FLSummaryForm.h.
//
// Retail: FLServer.exe, class FLSummaryForm.

#include "StdAfx.h"

#include "FLSummaryForm.h"
#include "FLServerApp.h"           // g_App
#include "FLServerDoc.h"        // CFLServerDoc::GetAverageLoad / GetStats
#include "ResourceStrings.h"    // LoadResourceString
#include "RichEditText.h"       // SetRichEditText
#include "ServerControl.h"      // LoadStringChecked

#include <stdio.h>
#include <string.h>

// Helpers local to this file.
namespace
{
	// The banner's text colour.
	const COLORREF BANNER_TEXT_COLOR = 0xe0c387;

	// Inlined twice in retail (ScrollMarquee and Refresh): puts Text into the banner, then invalidates the banner's rectangle in the form and the banner
	// itself and updates both.
	void ShowBannerText(CWnd* form, CRichEditCtrl& banner, const wchar_t* text)
	{
		SetRichEditText(banner.m_hWnd, text);
		RECT rect;
		GetWindowRect(banner.m_hWnd, &rect);
		form->ScreenToClient(&rect);
		InvalidateRect(form->m_hWnd, &rect, TRUE);
		InvalidateRect(banner.m_hWnd, NULL, TRUE);
		UpdateWindow(form->m_hWnd);
		UpdateWindow(banner.m_hWnd);
	}
} // namespace

// IMPLEMENT_DYNCREATE(CFLSummaryForm, CFormView) spelled out, because retail's runtime class
// name is "FLSummaryForm" (no C): CRuntimeClass .rdata:0041d69c, name .data:00425944, schema
// 0xFFFF, CreateObject .text:0040e8b0, _GetBaseClass .text:0040e910.
CObject* PASCAL CFLSummaryForm::CreateObject()
{
	return new CFLSummaryForm;
}

#ifdef _AFXDLL
CRuntimeClass* PASCAL CFLSummaryForm::_GetBaseClass()
{
	return RUNTIME_CLASS(CFormView);
}

AFX_COMDAT const CRuntimeClass CFLSummaryForm::classCFLSummaryForm = {
	"FLSummaryForm", sizeof(class CFLSummaryForm), 0xFFFF, CFLSummaryForm::CreateObject,
	&CFLSummaryForm::_GetBaseClass, NULL, NULL };

CRuntimeClass* CFLSummaryForm::GetRuntimeClass() const
{
	return _RUNTIME_CLASS(CFLSummaryForm);
}
#endif

// .rdata:0041d700 (entries .rdata:0041d6b8).
BEGIN_MESSAGE_MAP(CFLSummaryForm, CFormView)
	ON_WM_TIMER()
	ON_WM_CTLCOLOR()
END_MESSAGE_MAP()

// .text:0040e930. Retail leaves m_ShownStats, m_Initialized and the two resource handles
// unwritten until OnInitialUpdate; the port clears m_Initialized here so the timer and OnUpdate
// paths never read an indeterminate bool.
CFLSummaryForm::CFLSummaryForm()
	: CFormView(IDD)
{
	m_Initialized = false;
}

// .text:0040ec60 — the strings, the font and the brush, then the controls, are released by
// their destructors in reverse declaration order, as retail does explicitly.
CFLSummaryForm::~CFLSummaryForm()
{
}

// .text:0040edc0
void CFLSummaryForm::DoDataExchange(CDataExchange* dx)
{
	DDX_Control(dx, CONTROL_BANNER, m_Banner);
	DDX_Control(dx, CONTROL_TITLE, m_Title);
	DDX_Control(dx, CONTROL_STATS_LIST, m_StatsList);
	DDX_Control(dx, CONTROL_LOAD_TEXT, m_LoadText);
	DDX_Control(dx, CONTROL_LOAD_BAR, m_LoadBar);
}

// .text:0040ee50
void CFLSummaryForm::ScrollMarquee()
{
	if (!m_Initialized || g_App == NULL)
	{
		return;
	}
	if (!g_App->IsStartupPending())
	{
		::KillTimer(m_hWnd, TIMER_MARQUEE);
		::SetTimer(m_hWnd, TIMER_REFRESH, 1000, NULL);
		return;
	}
	// Rotate left by one character.
	wchar_t first = m_Marquee.at(0);
	m_Marquee.erase(0, 1);
	m_Marquee.append(1, first);
	ShowBannerText(this, m_Banner, m_Marquee.c_str());
}

// .text:0040f030
void CFLSummaryForm::Refresh()
{
	if (!m_Initialized || g_App == NULL || g_App->IsShuttingDown())
	{
		return;
	}

	const wchar_t* name = g_App->GetServerControl().GetServerName().c_str();
	if (m_ShownServerName.compare(0, m_ShownServerName.size(), name, wcslen(name)) != 0)
	{
		m_ShownServerName.assign(name, wcslen(name));
		ShowBannerText(this, m_Banner, m_ShownServerName.c_str());
	}

	CFLServerDoc* document = static_cast<CFLServerDoc*>(m_pDocument);
	if (document == NULL)
	{
		return;
	}

	int load = document->GetAverageLoad();
	char text[0x50];
	if ((int)::SendMessageA(m_LoadBar.m_hWnd, PBM_GETPOS, 0, 0) != load)
	{
		::SendMessageA(m_LoadBar.m_hWnd, PBM_SETPOS, load, 0);
		COLORREF color;
		// Unsigned compares: a negative load takes the red arm.
		if ((unsigned int)load <= 33)
		{
			color = RGB(0x3b, 0xbf, 0x1d); // green, 0x1dbf3b
		}
		else if ((unsigned int)load <= 49)
		{
			color = RGB(0xf5, 0xea, 0x52); // yellow, 0x52eaf5
		}
		else
		{
			color = RGB(0xbf, 0x1d, 0x1d); // red, 0x1d1dbf
		}
		::SendMessageA(m_LoadBar.m_hWnd, PBM_SETBARCOLOR, 0, color);
		CString format;
		LoadStringChecked(format, 0xf012);
		sprintf(text, (LPCTSTR)format, load);
		m_LoadText.SetWindowText(text);
	}

	ServerStats stats;
	document->GetStats(&stats);
	// Row order of the list (OnInitialUpdate): players, logins, logouts, failed logins,
	// aborted missions, player deaths.
	if (stats.PlayerCount != m_ShownStats.PlayerCount)
	{
		sprintf(text, "%d", stats.PlayerCount);
		m_StatsList.SetItem(0, 1, LVIF_TEXT, text, 0, 0, 0, 0);
	}
	if (stats.LoginSuccessCount != m_ShownStats.LoginSuccessCount)
	{
		sprintf(text, "%d", stats.LoginSuccessCount);
		m_StatsList.SetItem(1, 1, LVIF_TEXT, text, 0, 0, 0, 0);
	}
	if (stats.LogoutCount != m_ShownStats.LogoutCount)
	{
		sprintf(text, "%d", stats.LogoutCount);
		m_StatsList.SetItem(2, 1, LVIF_TEXT, text, 0, 0, 0, 0);
	}
	if (stats.LoginFailCount != m_ShownStats.LoginFailCount)
	{
		sprintf(text, "%d", stats.LoginFailCount);
		m_StatsList.SetItem(3, 1, LVIF_TEXT, text, 0, 0, 0, 0);
	}
	if (stats.AbortMissionCount != m_ShownStats.AbortMissionCount)
	{
		sprintf(text, "%d", stats.AbortMissionCount);
		m_StatsList.SetItem(4, 1, LVIF_TEXT, text, 0, 0, 0, 0);
	}
	if (stats.PlayerDeathCount != m_ShownStats.PlayerDeathCount)
	{
		sprintf(text, "%d", stats.PlayerDeathCount);
		m_StatsList.SetItem(5, 1, LVIF_TEXT, text, 0, 0, 0, 0);
	}
	m_ShownStats = stats;
}

// .text:0040f3d0
void CFLSummaryForm::OnInitialUpdate()
{
	m_Initialized = false;
	CFormView::OnInitialUpdate();

	// Background: a DIB pattern brush of bitmap 0x9f; a solid brush only when attaching the
	// pattern brush fails.
	HRSRC resource = FindResourceA(AfxGetResourceHandle(), MAKEINTRESOURCEA(0x9f), RT_BITMAP);
	if (resource != NULL)
	{
		m_BackgroundResource = LoadResource(AfxGetResourceHandle(), resource);
		if (m_BackgroundResource != NULL)
		{
			m_BackgroundBits = static_cast<BITMAPINFO*>(LockResource(m_BackgroundResource));
			if (m_BackgroundBits != NULL)
			{
				HBRUSH brush = CreateDIBPatternBrushPt(m_BackgroundBits, DIB_RGB_COLORS);
				if (brush != NULL)
				{
					if (!m_BackgroundBrush.Attach(brush))
					{
						m_BackgroundBrush.Attach(CreateSolidBrush(0x640a00));
					}
				}
			}
		}
	}

	{
		CClientDC dc(this);
		if (m_TitleFont.CreatePointFont(0x1e0, "Agency FB", &dc))
		{
			::SendMessageA(m_Title.m_hWnd, WM_SETFONT, (WPARAM)(HFONT)m_TitleFont, TRUE);
		}
		m_Title.ShowWindow(SW_SHOW);
	}

	::SendMessageA(m_LoadBar.m_hWnd, PBM_SETRANGE, 0, MAKELPARAM(0, 0x42));
	::SendMessageA(m_LoadBar.m_hWnd, PBM_SETPOS, 0, 0);

	RECT listRect;
	::GetWindowRect(m_StatsList.m_hWnd, &listRect);
	{
		CString heading;
		LoadStringChecked(heading, 0xf013);
		m_StatsList.InsertColumn(0, heading, LVCFMT_LEFT, (listRect.right - listRect.left) / 2 - 4, 0);
	}
	{
		CString heading;
		LoadStringChecked(heading, 0xf014);
		m_StatsList.InsertColumn(1, heading, LVCFMT_LEFT, (listRect.right - listRect.left) / 2 - 4, 1);
	}
	// Rows 0..5: strings 0xf015..0xf01a.
	for (int row = 0; row < 6; ++row)
	{
		CString label;
		LoadStringChecked(label, 0xf015 + row);
		m_StatsList.InsertItem(LVIF_TEXT, row, label, 0, 0, 0, 0);
	}
	::SendMessageA(m_StatsList.m_hWnd, LVM_SETCOLUMNWIDTH, 0, 0xffff);
	::SendMessageA(m_StatsList.m_hWnd, LVM_SETCOLUMNWIDTH, 1, 0xfffe);
	m_LoadText.SetWindowText("");

	memset(&m_ShownStats, 0xff, sizeof(m_ShownStats));

	// The default format is a CHARFORMAT2 (cbSize 0x54) carrying only the text colour.
	CHARFORMAT2A format;
	memset(&format, 0, sizeof(format));
	format.cbSize = 0x54;
	format.dwMask = CFM_COLOR;
	format.crTextColor = BANNER_TEXT_COLOR;
	m_Banner.SetDefaultCharFormat(format);
	::SendMessageA(m_Banner.m_hWnd, EM_SETBKGNDCOLOR, 0, 0xff);

	wchar_t text[0x100];
	LoadResourceString(AfxGetResourceHandle(), 0xf01e, text, 0x100);
	m_Marquee.assign(text, wcslen(text));

	::SetTimer(m_hWnd, TIMER_MARQUEE, 100, NULL);
	m_Initialized = true;
	Refresh();
}

// .text:0040f950
void CFLSummaryForm::OnTimer(UINT_PTR idEvent)
{
	if (idEvent == TIMER_REFRESH)
	{
		Refresh();
		return;
	}
	if (idEvent == TIMER_MARQUEE)
	{
		ScrollMarquee();
		return;
	}
	Default();
}

// .text:0040f980
void CFLSummaryForm::OnUpdate(CView* sender, LPARAM hint, CObject* hintObject)
{
	Refresh();
}

// .text:0040f990 — statics get the banner colour on a transparent background; statics, the
// dialog, edits and message boxes paint with the background brush; everything else keeps the
// base brush.
HBRUSH CFLSummaryForm::OnCtlColor(CDC* dc, CWnd* wnd, UINT ctlColor)
{
	HBRUSH result = CWnd::OnCtlColor(dc, wnd, ctlColor);
	if (ctlColor == CTLCOLOR_STATIC)
	{
		dc->SetTextColor(BANNER_TEXT_COLOR);
		dc->SetBkMode(TRANSPARENT);
		return (HBRUSH)m_BackgroundBrush.m_hObject;
	}
	if (ctlColor == CTLCOLOR_DLG || ctlColor == CTLCOLOR_EDIT || ctlColor == CTLCOLOR_MSGBOX)
	{
		return (HBRUSH)m_BackgroundBrush.m_hObject;
	}
	return result;
}
