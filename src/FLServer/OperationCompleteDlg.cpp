// Implementation of the "Operation Complete" message dialog (declared in
// OperationCompleteDlg.h).
//
// Retail: FLServer.exe, class COperationCompleteDlg.

#include "StdAfx.h"
#include "OperationCompleteDlg.h"

// Retail: 0x00413d50
COperationCompleteDlg::COperationCompleteDlg(CWnd* parent)
	: CDialog(IDD, parent)
{
}

// Empty in retail.
// Retail: 0x00413da0
void COperationCompleteDlg::DoDataExchange(CDataExchange* dx)
{
	CDialog::DoDataExchange(dx);
}

// .rdata:0041e188: no entries.
BEGIN_MESSAGE_MAP(COperationCompleteDlg, CDialog)
END_MESSAGE_MAP()
