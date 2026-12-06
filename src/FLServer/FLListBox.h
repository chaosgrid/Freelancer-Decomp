// FLServer's owner-draw list box: Arial Unicode MS, with per-item colour, italic and bold keyed
// by the item data.
//
// Item text is stored hex-encoded (Common's WideToHex) so the ANSI list box can carry wide
// strings; DrawItem decodes it and draws with TextOutW. The accounts, chat and player-pick
// dialogs use it (as a member at +0x60 or +0x1a0).
//
// Retail: FLServer.exe, class CFLListBox.

#pragma once

#include <map>
#include "Server/PlayerDB.h" // CaseInsensitiveWString
#include "IFLListBox.h"      // the 10-slot base at offset 0 (MFC-free, see that header)

// Retail: ctor .text:0040fad0, dtor 0040fe50, vtables .rdata:0041dbd8 (IFLListBox part, at
// offset 0) and 0041db00 (CListBox part, at +4), message map .rdata:0041daf4.
class CFLListBox : public IFLListBox, public CListBox
{
public:
	CFLListBox();
	virtual ~CFLListBox();

	virtual void AddItem(const wchar_t* text, DWORD_PTR data);
	virtual void GetItemText(int index, CaseInsensitiveWString& outText);
	virtual int SelectItem(const wchar_t* text);
	virtual void SetItemColor(DWORD_PTR data, COLORREF color);
	virtual void RemoveItemColor(DWORD_PTR data);
	virtual COLORREF GetItemColor(DWORD_PTR data);
	virtual void SetItemItalic(DWORD_PTR data, bool italic);
	virtual bool IsItemItalic(DWORD_PTR data);
	virtual void SetItemBold(DWORD_PTR data, bool bold);
	virtual bool IsItemBold(DWORD_PTR data);

	// CListBox owner-draw overrides (CListBox vtable slots +0xc0 / +0xcc).
	virtual void DrawItem(LPDRAWITEMSTRUCT drawInfo);
	virtual void DeleteItem(LPDELETEITEMSTRUCT deleteInfo);

	DECLARE_MESSAGE_MAP()

public:
	CFont const& GetRegularFont() const { return m_RegularFont; }
	CFont& GetRegularFont() { return m_RegularFont; }

private:
	// Retail offsets are from the start of the object (CListBox subobject at +4).
	// The dialogs measure their rows with m_RegularFont.
	CFont m_RegularFont;    // +0x44  weight 400
	CFont m_ItalicFont;     // +0x4c  weight 400, italic
	CFont m_BoldFont;       // +0x54  weight 700
	CFont m_BoldItalicFont; // +0x5c  weight 700, italic

	std::map<DWORD_PTR, COLORREF> m_ItemColors; // +0x64
	std::map<DWORD_PTR, bool> m_ItalicItems;    // +0x78
	std::map<DWORD_PTR, bool> m_BoldItems;      // +0x8c
};
