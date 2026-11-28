// The "Manage Accounts & Characters" dialog (dialog 0x93): lists every account with its
// characters below it, and edits or deletes accounts and characters.
//
// Account rows carry the CAccount pointer as item data; character rows carry their 1-based
// position below the account row.
//
// Retail: FLServer.exe, class CAccountsDlg.

#pragma once

#include "FLListBox.h"

class CAccount;

// Retail: ctor .text:00412aa0, dtor 0040d150, vtable .rdata:0041df90, message map 0041df88
// (entries 0041dec8).
class CAccountsDlg : public CDialog
{
public:
	enum { IDD = 0x93 };
	// Control ids of the dialog template.
	enum EControl
	{
		kControlDeleteCharacter = 2,
		kControlDeleteAccount = 3,
		kControlEditAccount = 1029,
		kControlAccountList = 1040,
		kControlBannedLabel = 1045,
	};

	explicit CAccountsDlg(CWnd* Parent = nullptr);

	// Refills the list from Players' account map.
	void RefreshAccountList();
	// Colour (banned red / admin green), bold and italic (logged in) of a row.
	void UpdateAccountStyle(CAccount* Account);

protected:
	virtual void DoDataExchange(CDataExchange* DX);
	virtual BOOL OnInitDialog();

	afx_msg void OnMeasureItem(int IDCtl, LPMEASUREITEMSTRUCT MeasureInfo);
	afx_msg void OnSelChangeList();
	afx_msg void OnEditAccount();
	afx_msg void OnDblClkList();
	afx_msg void OnDeleteCharacter();
	afx_msg void OnDeleteAccount();
	afx_msg HBRUSH OnCtlColor(CDC* DC, CWnd* Wnd, UINT CtlColor);

	DECLARE_MESSAGE_MAP()

	CButton DeleteAccountButton;   // +0x60,  control 3
	CButton Field_0xa0;            // +0xa0,  never DDX-bound or read in retail
	CButton DeleteCharacterButton; // +0xe0,  control 2
	CStatic BannedLabel;           // +0x120, control 1045
	CButton EditAccountButton;     // +0x160, control 1029
	CFLListBox AccountList;        // +0x1a0, control 1040
};
