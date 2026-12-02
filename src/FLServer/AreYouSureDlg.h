// The "Are you sure?" confirmation dialog (dialog 142 in ServerResources.dll). It has no
// members past CDialog and an empty message map.
//
// Retail: FLServer.exe, class CAreYouSureDlg.

#pragma once

// Retail: ctor .text:00402770, scalar deleting dtor .text:00402790, vtable .rdata:0041c0b8,
// empty message map .rdata:0041c094 (base CDialog).
class CAreYouSureDlg : public CDialog
{
public:
	enum { IDD = 142 };

	CAreYouSureDlg(CWnd* parent = NULL);   // .text:00402770

protected:
	virtual void DoDataExchange(CDataExchange* dx);   // .text:004027c0 (empty in retail)

	DECLARE_MESSAGE_MAP()
};
