// The "Operation Complete" message dialog (dialog 0x90): "The password has been set!".
//
// Retail: FLServer.exe, class COperationCompleteDlg.

#pragma once

// Retail: ctor .text:00413d50, vtable .rdata:0041e1a8, message map .rdata:0041e1a0 (empty).
class COperationCompleteDlg : public CDialog
{
public:
	enum { IDD = 0x90 };

	explicit COperationCompleteDlg(CWnd* Parent = nullptr);

protected:
	virtual void DoDataExchange(CDataExchange* DX);

	DECLARE_MESSAGE_MAP()
};
