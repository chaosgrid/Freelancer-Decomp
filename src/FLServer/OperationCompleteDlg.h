// The "Operation Complete" message dialog (dialog 0x90): "The password has been set!".
//
// Retail: FLServer.exe, class COperationCompleteDlg.

#pragma once

class COperationCompleteDlg : public CDialog
{
public:
	enum { IDD = 0x90 };

	explicit COperationCompleteDlg(CWnd* parent = nullptr);

protected:
	virtual void DoDataExchange(CDataExchange* dx);

	DECLARE_MESSAGE_MAP()
};
