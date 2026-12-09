// The status summary page (a CFormView on dialog 156 of ServerResources.dll), swapped with the
// console view by CFLServerApp::SwitchView.
//
// A rich-edit banner scrolls the "LOADING..." marquee while the server starts, then shows the
// server name; a progress bar and a static show the document's average frame load; a list
// shows six ServerStats counters. Timers: 0x2002 (100 ms marquee) and 0x2001 (1 s refresh).
//
// Retail: FLServer.exe, class FLSummaryForm.

#pragma once

#include <string>

#include "Server/IServerTypes.h"

class CFLSummaryForm : public CFormView
{
protected:
	DECLARE_DYNCREATE(CFLSummaryForm)

public:
	enum { IDD = 156 };

	// Control ids of the dialog template.
	enum Control
	{
		CONTROL_STATS_LIST = 0x410,
		CONTROL_LOAD_BAR = 0x425,
		CONTROL_LOAD_TEXT = 0x427,
		CONTROL_TITLE = 0x428,
		CONTROL_BANNER = 0x42b,
	};

	// SetTimer ids: the 1 s refresh and the 100 ms marquee.
	enum TimerID
	{
		TIMER_REFRESH = 0x2001,
		TIMER_MARQUEE = 0x2002,
	};

	CFLSummaryForm();
	virtual ~CFLSummaryForm();

protected:
	virtual void DoDataExchange(CDataExchange* dx) override;
	virtual void OnInitialUpdate() override;
	virtual void OnUpdate(CView* sender, LPARAM hint, CObject* hintObject) override;

	// Timer 0x2001 / OnUpdate: server name, load bar, statistics list.
	void Refresh();
	// Timer 0x2002: scrolls the marquee while the startup is pending, else swaps to the 1 s
	// refresh timer.
	void ScrollMarquee();

	afx_msg void OnTimer(UINT_PTR idEvent);
	afx_msg HBRUSH OnCtlColor(CDC* dc, CWnd* wnd, UINT ctlColor);

	DECLARE_MESSAGE_MAP()

private:
	CRichEditCtrl m_Banner;            // CONTROL_BANNER
	CStatic m_Title;                   // CONTROL_TITLE ("Agency FB" 48 pt)
	CListCtrl m_StatsList;             // CONTROL_STATS_LIST
	CStatic m_LoadText;                // CONTROL_LOAD_TEXT ("%d msec")
	CProgressCtrl m_LoadBar;           // CONTROL_LOAD_BAR
	ServerStats m_ShownStats;          // the snapshot the list shows (0xffffffff = none)
	bool m_Initialized;               // set at the end of OnInitialUpdate
	CBrush m_BackgroundBrush;          // DIB pattern brush of bitmap 0x9f
	CFont m_TitleFont;
	HGLOBAL m_BackgroundResource;      // LoadResource of bitmap 0x9f
	BITMAPINFO* m_BackgroundBits;      // LockResource of it: a packed DIB
	std::wstring m_ShownServerName;    // the server name the banner shows
	std::wstring m_Marquee;            // string 0xf01e, rotated by ScrollMarquee
};
