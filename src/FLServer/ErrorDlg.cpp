// Implementation of the "Error" message dialog (declared in ErrorDlg.h).
//
// Retail: FLServer.exe, class CErrorDlg.

#include "StdAfx.h"

#include "ErrorDlg.h"

CErrorDlg::CErrorDlg(CWnd* Parent)
	: CDialog(CErrorDlg::IDD, Parent)
{
}

void CErrorDlg::DoDataExchange(CDataExchange* DX)
{
	CDialog::DoDataExchange(DX);
}

// .rdata:0041bc68: no entries.
BEGIN_MESSAGE_MAP(CErrorDlg, CDialog)
END_MESSAGE_MAP()
