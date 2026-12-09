// Implementation of the "Are you sure?" confirmation dialog (declared in AreYouSureDlg.h).
//
// Retail: FLServer.exe, class CAreYouSureDlg.

#include "StdAfx.h"

#include "AreYouSureDlg.h"

// Retail: 0x00402770
CAreYouSureDlg::CAreYouSureDlg(CWnd* parent)
	: CDialog(CAreYouSureDlg::IDD, parent)
{
}

void CAreYouSureDlg::DoDataExchange(CDataExchange* dx)
{
	CDialog::DoDataExchange(dx);
}

// .rdata:0041c094: no entries.
BEGIN_MESSAGE_MAP(CAreYouSureDlg, CDialog)
END_MESSAGE_MAP()
