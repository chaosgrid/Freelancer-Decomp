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

// Retail: 0x004027c0
void CAreYouSureDlg::DoDataExchange(CDataExchange* dx)
{
	CDialog::DoDataExchange(dx);
}

BEGIN_MESSAGE_MAP(CAreYouSureDlg, CDialog)
END_MESSAGE_MAP()
