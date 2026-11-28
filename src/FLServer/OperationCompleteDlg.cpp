// Implementation of the "Operation Complete" message dialog (declared in
// OperationCompleteDlg.h).
//
// Retail: FLServer.exe, class COperationCompleteDlg.

#include "StdAfx.h"
#include "OperationCompleteDlg.h"

// .text:00413d50
COperationCompleteDlg::COperationCompleteDlg(CWnd* Parent)
	: CDialog(IDD, Parent)
{
}

// .text:00413da0 — empty in retail.
void COperationCompleteDlg::DoDataExchange(CDataExchange* DX)
{
	CDialog::DoDataExchange(DX);
}

// .rdata:0041e188: no entries.
BEGIN_MESSAGE_MAP(COperationCompleteDlg, CDialog)
END_MESSAGE_MAP()
