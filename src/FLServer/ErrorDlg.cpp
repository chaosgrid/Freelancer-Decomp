// Implementation of the "Error" message dialog (declared in ErrorDlg.h).
//
// Retail: FLServer.exe, class CErrorDlg.

#include "StdAfx.h"

#include "ErrorDlg.h"

CErrorDlg::CErrorDlg(CWnd* parent)
	: CDialog(CErrorDlg::IDD, parent)
{
}

void CErrorDlg::DoDataExchange(CDataExchange* dx)
{
	CDialog::DoDataExchange(dx);
}

// .rdata:0041bc68: no entries.
BEGIN_MESSAGE_MAP(CErrorDlg, CDialog)
END_MESSAGE_MAP()
