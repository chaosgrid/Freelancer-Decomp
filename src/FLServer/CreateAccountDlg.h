// The "Create Account" dialog (dialog 0x8a in ServerResources.dll): creates an account with a
// password through Players.CreateAccount / SetAccountPassword.
//
// Retail compiles it in but never constructs it, and nothing creates it here either.
//
// Retail: FLServer.exe, class CCreateAccountDlg (the name follows the dialog caption).

// No RTTI or string names the class; the name follows the dialog caption.
#pragma once

class CAccount;

// Retail: ctor .text:00406fb0, dtor 00407090, scalar deleting dtor 00407070, vtable
// .rdata:0041c748, empty message map .rdata:0041c740 (entries 0041c728).
// Nothing in the retail image references the ctor or the vtable. No RTTI or string names the
// class.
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
	CRichEditCtrl m_NameEdit;       // +0x60, control 1037
	CRichEditCtrl m_PasswordEdit;   // +0xa0, control 1038
	CAccount* m_CreatedAccount;     // +0xe0, the new account after a successful OnOK

protected:
	virtual void DoDataExchange(CDataExchange* dx);
	virtual void OnOK();

	DECLARE_MESSAGE_MAP()
};
