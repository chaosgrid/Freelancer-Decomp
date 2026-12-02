// The "Server Configuration" dialog (dialog 0x84 in ServerResources.dll): server name,
// description, password, player limit and three options.
//
// OnInitDialog loads the last settings from FLServer.cfg in the local user directory; OnOK
// validates them, hands them to the app's ServerControl and writes FLServer.cfg back.
//
// Retail: FLServer.exe, class CServerConfigDlg (the name follows the dialog caption).

#pragma once

// Retail: the only instance is a local of CFLServerApp::InitInstance, built inline there
// (.text:0040bd6c, vtable .rdata:0041d0e0); dtor .text:0040be80 (just CDialog's), scalar
// deleting dtor 0040be60. No message map of its own; DoDataExchange is the ICF-folded empty
// function at .text:00407040. No RTTI or string names the class.
class CServerConfigDlg : public CDialog
{
public:
	enum { IDD = 0x84 };
	// Control ids of the dialog template.
	enum Control
	{
		CONTROL_SERVER_NAME = 1006,
		CONTROL_DESCRIPTION = 1007,
		CONTROL_PASSWORD = 1008,
		CONTROL_ALLOW_NEW_PLAYERS = 1010,
		CONTROL_MAX_PLAYERS_SPIN = 1011,
		CONTROL_MAX_PLAYERS_EDIT = 1012,
		CONTROL_INTERNET_ACCESSIBLE = 1014,
		CONTROL_ALLOW_PVP = 1059,
		CONTROL_LEGAL_NOTICE = 1070,
	};

	explicit CServerConfigDlg(CWnd* parent = nullptr);

protected:
	virtual void DoDataExchange(CDataExchange* dx);
	virtual BOOL OnInitDialog();
	virtual void OnOK();

	// Controls fetched with GetDlgItem by OnInitDialog (MFC temporary wrappers, as retail).
	CWnd* m_MaxPlayersSpin;         // +0x60, control 1011 (msctls_updown32)
	CWnd* m_ServerNameEdit;         // +0x64, control 1006 (RICHEDIT20W)
	CWnd* m_DescriptionEdit;        // +0x68, control 1007 (RICHEDIT20W)
	CWnd* m_PasswordEdit;           // +0x6c, control 1008 (RICHEDIT20W, IME disabled)
	CWnd* m_MaxPlayersEdit;         // +0x70, control 1012
	CWnd* m_InternetCheck;          // +0x74, control 1014 "Make Your Server Internet Accessible"
	CWnd* m_AllowNewPlayersCheck;   // +0x78, control 1010 "Allow New Players"
	CWnd* m_PvpCheck;               // +0x7c, control 1059 "Allow Players to Harm Other Players"
	CWnd* m_LegalNotice;            // +0x80, control 1070
};
