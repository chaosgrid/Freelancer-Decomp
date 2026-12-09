// FLServer's owner-draw list box: Arial Unicode MS, with per-item colour, italic and bold keyed
// by the item data.
//
// Item text is stored hex-encoded (Common's WideToHex) so the ANSI list box can carry wide
// strings; DrawItem decodes it and draws with TextOutW. The accounts, chat and player-pick
// dialogs use it.
//
// Retail: FLServer.exe, class CFLListBox.

#pragma once

#include <map>
#include "Server/PlayerDB.h"
#include "IFLListBox.h"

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

	// CListBox owner-draw overrides.
	virtual void DrawItem(LPDRAWITEMSTRUCT drawInfo);
	virtual void DeleteItem(LPDELETEITEMSTRUCT deleteInfo);

	DECLARE_MESSAGE_MAP()

public:
	CFont const& GetRegularFont() const { return m_RegularFont; }
	CFont& GetRegularFont() { return m_RegularFont; }

private:
	// The dialogs measure their rows with m_RegularFont.
	CFont m_RegularFont;    // weight 400
	CFont m_ItalicFont;     // weight 400, italic
	CFont m_BoldFont;       // weight 700
	CFont m_BoldItalicFont; // weight 700, italic

	std::map<DWORD_PTR, COLORREF> m_ItemColors;
	std::map<DWORD_PTR, bool> m_ItalicItems;
	std::map<DWORD_PTR, bool> m_BoldItems;
};
