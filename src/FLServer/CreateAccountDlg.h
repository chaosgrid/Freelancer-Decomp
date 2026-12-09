// The "Create Account" dialog (dialog 0x8a in ServerResources.dll): creates an account with a
// password through Players.CreateAccount / SetAccountPassword.
//
// Retail compiles it in but never constructs it, and nothing creates it here either.
//
// Retail: FLServer.exe, class CCreateAccountDlg (the name follows the dialog caption).

#pragma once

class CAccount;

class CCreateAccountDlg : public CDialog
{
public:
	enum { IDD = 0x8a };
	// Control ids of the dialog template.
	enum Control
	{
		CONTROL_NAME = 1037,
		CONTROL_PASSWORD = 1038,
	};

	explicit CCreateAccountDlg(CWnd* parent = nullptr);

private:
	CRichEditCtrl m_NameEdit;       // CONTROL_NAME
	CRichEditCtrl m_PasswordEdit;   // CONTROL_PASSWORD
	CAccount* m_CreatedAccount;     // the new account after a successful OnOK

protected:
	virtual void DoDataExchange(CDataExchange* dx);
	virtual void OnOK();

	DECLARE_MESSAGE_MAP()
};
