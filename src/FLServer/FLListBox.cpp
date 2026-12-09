// Implementation of FLServer's owner-draw list box: creates the fonts, measures and draws
// rows, and decodes the hex-encoded item text.
//
// The class is declared in FLListBox.h.
//
// Retail: FLServer.exe, class CFLListBox.

#include "StdAfx.h"
#include "FLListBox.h"
#include "Common/CmnMisc.h"

// Four 12-point "Arial Unicode MS" fonts (regular, bold, bold italic, italic,
// created in that order).
// Retail: 0x0040fad0
CFLListBox::CFLListBox()
{
	HDC screenDC = ::GetDC(nullptr);
	LOGFONTA font;
	font.lfHeight = -MulDiv(12, GetDeviceCaps(screenDC, LOGPIXELSY), 72);
	font.lfWidth = 0;
	font.lfEscapement = 0;
	font.lfOrientation = 0;
	font.lfWeight = FW_NORMAL;
	font.lfItalic = FALSE;
	font.lfUnderline = FALSE;
	font.lfStrikeOut = FALSE;
	font.lfCharSet = DEFAULT_CHARSET;
	font.lfOutPrecision = OUT_DEFAULT_PRECIS;
	font.lfClipPrecision = CLIP_DEFAULT_PRECIS;
	font.lfQuality = DEFAULT_QUALITY;
	font.lfPitchAndFamily = DEFAULT_PITCH | FF_DONTCARE;
	strcpy_s(font.lfFaceName, "Arial Unicode MS");

	m_RegularFont.Attach(CreateFontIndirectA(&font));
	font.lfWeight = FW_BOLD;
	m_BoldFont.Attach(CreateFontIndirectA(&font));
	font.lfItalic = TRUE;
	m_BoldItalicFont.Attach(CreateFontIndirectA(&font));
	font.lfWeight = FW_NORMAL;
	m_ItalicFont.Attach(CreateFontIndirectA(&font));
	::ReleaseDC(nullptr, screenDC);
}

// Retail: 0x0040fe50
CFLListBox::~CFLListBox()
{
	m_RegularFont.DeleteObject();
	m_BoldFont.DeleteObject();
	m_ItalicFont.DeleteObject();
	m_BoldItalicFont.DeleteObject();
}

// Message map .rdata:0041dac4: WM_DRAWITEM reflection -> DrawItem through a vcall thunk
// (CListBox vtable +0xc0). Written out by hand because ON_WM_DRAWITEM_REFLECT would
// take &CFLListBox::DrawItem, whose member-pointer representation (CWnd is not the first base)
// does not convert to a CWnd member pointer; &CListBox::DrawItem is what retail's entry holds.
BEGIN_MESSAGE_MAP(CFLListBox, CListBox)
	{ WM_DRAWITEM + WM_REFLECT_BASE, 0, 0, 0, AfxSig_vs,
		(AFX_PMSG)(AFX_PMSGW)(static_cast<void (AFX_MSG_CALL CWnd::*)(LPDRAWITEMSTRUCT)>(&CListBox::DrawItem)) },
END_MESSAGE_MAP()

// .text:00410040
void CFLListBox::AddItem(const wchar_t* text, DWORD_PTR data)
{
	char hex[0x400];
	WideToHex(text, hex);
	const LRESULT index = ::SendMessageA(m_hWnd, LB_ADDSTRING, 0, (LPARAM)hex);
	::SendMessageA(m_hWnd, LB_SETITEMDATA, (WPARAM)index, (LPARAM)data);
}

// Retail: 0x00410520
void CFLListBox::GetItemText(int index, CaseInsensitiveWString& outText)
{
	CString hexText;
	GetText(index, hexText);
	wchar_t text[0x400];
	HexToWide(hexText, text);
	outText.assign(text, wcslen(text));
}

// Retail: 0x00410650
int CFLListBox::SelectItem(const wchar_t* text)
{
	char hex[0x400];
	WideToHex(text, hex);
	return (int)::SendMessageA(m_hWnd, LB_SELECTSTRING, 0, (LPARAM)hex);
}

// Retail: 0x004100a0
void CFLListBox::SetItemColor(DWORD_PTR data, COLORREF color)
{
	m_ItemColors[data] = color;
}

// Retail: 0x00410240
void CFLListBox::RemoveItemColor(DWORD_PTR data)
{
	m_ItemColors.erase(data);
}

// Retail: 0x004101e0
COLORREF CFLListBox::GetItemColor(DWORD_PTR data)
{
	std::map<DWORD_PTR, COLORREF>::iterator it = m_ItemColors.find(data);
	if (it == m_ItemColors.end())
	{
		return GetSysColor(COLOR_WINDOWTEXT);
	}
	return it->second;
}

// Retail: 0x00410340
void CFLListBox::SetItemItalic(DWORD_PTR data, bool italic)
{
	if (!italic)
	{
		m_ItalicItems.erase(data);
		return;
	}
	m_ItalicItems[data] = true;
}

// Presence only; the stored bool is never read.
// Retail: 0x004103d0
bool CFLListBox::IsItemItalic(DWORD_PTR data)
{
	return m_ItalicItems.find(data) != m_ItalicItems.end();
}

// Retail: 0x00410430
void CFLListBox::SetItemBold(DWORD_PTR data, bool bold)
{
	if (!bold)
	{
		m_BoldItems.erase(data);
		return;
	}
	m_BoldItems[data] = true;
}

// Retail: 0x004104c0
bool CFLListBox::IsItemBold(DWORD_PTR data)
{
	return m_BoldItems.find(data) != m_BoldItems.end();
}

// Retail: 0x004106b0
void CFLListBox::DrawItem(LPDRAWITEMSTRUCT drawInfo)
{
	CDC* dc = CDC::FromHandle(drawInfo->hDC);
	RECT itemRect;
	CopyRect(&itemRect, &drawInfo->rcItem);
	const UINT selected = drawInfo->itemState & ODS_SELECTED;
	{
		CBrush background(GetSysColor(selected ? COLOR_HIGHLIGHT : COLOR_WINDOW));
		FillRect(dc->m_hDC, &itemRect, (HBRUSH)background.m_hObject);
	}

	if (drawInfo->itemID == (UINT)-1)
	{
		return;
	}

	CString hexText;
	GetText(drawInfo->itemID, hexText);
	wchar_t text[0x400];
	HexToWide(hexText, text);

	const DWORD_PTR data = drawInfo->itemData;
	const bool bold = IsItemBold(data);
	const bool italic = IsItemItalic(data);
	CFont* font;
	if (bold)
	{
		font = italic ? &m_BoldItalicFont : &m_BoldFont;
	}
	else
	{
		font = italic ? &m_ItalicFont : &m_RegularFont;
	}
	CFont* oldFont = dc->SelectObject(font);
	dc->SetBkMode(TRANSPARENT);

	const COLORREF color = GetItemColor(data);
	itemRect.left += 4;
	if (color == GetSysColor(COLOR_WINDOWTEXT))
	{
		dc->SetTextColor(GetSysColor(selected ? COLOR_HIGHLIGHTTEXT : COLOR_WINDOWTEXT));
	}
	else
	{
		dc->SetTextColor(color);
	}
	dc->SetBkColor(GetSysColor(selected ? COLOR_HIGHLIGHT : COLOR_WINDOW));
	TextOutW(dc->m_hDC, itemRect.left, itemRect.top, text, (int)wcslen(text));
	dc->SelectObject(oldFont);
}

// Retail: 0x004108f0
void CFLListBox::DeleteItem(LPDELETEITEMSTRUCT deleteInfo)
{
	RemoveItemColor(deleteInfo->itemData);
	CListBox::DeleteItem(deleteInfo);
}
