// The "Set Password" dialog (dialog 0x8f): sets an account's password through
// Players.SetAccountPassword, then shows COperationCompleteDlg.
//
// Retail: FLServer.exe, class CSetPasswordDlg.

#pragma once

class CAccount;

// Retail: ctor .text:00415af0, dtor 00415b80, vtable .rdata:0041e4f0, message map 0041e4e8
// (empty).
class CSetPasswordDlg : public CDialog
{
public:
	enum { IDD = 0x8f };
	// Control ids of the dialog template.
	enum Control
	{
		CONTROL_PASSWORD = 1038,
	};

	explicit CSetPasswordDlg(CWnd* parent = nullptr);

private:
	CRichEditCtrl m_PasswordEdit; // +0x60, control 1038
	CAccount* m_Account;          // +0xa0, set by the creator before DoModal

protected:
	virtual void DoDataExchange(CDataExchange* dx);
	virtual void OnOK();

	DECLARE_MESSAGE_MAP()
};
