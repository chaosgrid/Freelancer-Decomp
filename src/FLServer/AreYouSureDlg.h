// The "Are you sure?" confirmation dialog (dialog 142 in ServerResources.dll). It has no
// members past CDialog and an empty message map.
//
// Retail: FLServer.exe, class CAreYouSureDlg.

#pragma once

class CAreYouSureDlg : public CDialog
{
public:
	enum { IDD = 142 };

	CAreYouSureDlg(CWnd* parent = NULL);

protected:
	virtual void DoDataExchange(CDataExchange* dx);

	DECLARE_MESSAGE_MAP()
};
