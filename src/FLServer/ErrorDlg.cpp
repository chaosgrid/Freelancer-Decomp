// Implementation of the "Error" message dialog (declared in ErrorDlg.h).
//
// Retail: FLServer.exe, class CErrorDlg.

#include "StdAfx.h"

#include "ErrorDlg.h"

// Retail: 0x00401290
CErrorDlg::CErrorDlg(CWnd* parent)
	: CDialog(CErrorDlg::IDD, parent)
{
}

// Retail: 0x00401330
void CErrorDlg::DoDataExchange(CDataExchange* dx)
{
	CDialog::DoDataExchange(dx);
}

BEGIN_MESSAGE_MAP(CErrorDlg, CDialog)
END_MESSAGE_MAP()
