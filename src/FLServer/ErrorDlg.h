// The "Error" message dialog (dialog 145 in ServerResources.dll). It has no members past
// CDialog and an empty message map.
//
// Retail: FLServer.exe, class CErrorDlg.

#pragma once

// Retail: ctor .text:00401290 (called from .text:0040728d), scalar deleting dtor .text:00401300,
// vtable .rdata:0041bf88, empty message map .rdata:0041bc68 (base CDialog).
class CErrorDlg : public CDialog
{
public:
	enum { IDD = 145 };

	CErrorDlg(CWnd* Parent = NULL);   // .text:00401290

protected:
	virtual void DoDataExchange(CDataExchange* DX);   // .text:00401330 (empty in retail)

	DECLARE_MESSAGE_MAP()
};
