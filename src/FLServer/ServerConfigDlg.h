// The "Server Configuration" dialog (dialog 0x84 in ServerResources.dll): server name,
// description, password, player limit and three options.
//
// OnInitDialog loads the last settings from FLServer.cfg in the local user directory; OnOK
// validates them, hands them to the app's ServerControl and writes FLServer.cfg back.
//
// Retail: FLServer.exe, class CServerConfigDlg (the name follows the dialog caption).

#pragma once

// The only instance is a local of CFLServerApp::InitInstance. It has no message map of its own.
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

	// Controls fetched with GetDlgItem by OnInitDialog (MFC temporary wrappers, as in the
	// original).
	CWnd* m_MaxPlayersSpin;         // CONTROL_MAX_PLAYERS_SPIN (msctls_updown32)
	CWnd* m_ServerNameEdit;         // CONTROL_SERVER_NAME (RICHEDIT20W)
	CWnd* m_DescriptionEdit;        // CONTROL_DESCRIPTION (RICHEDIT20W)
	CWnd* m_PasswordEdit;           // CONTROL_PASSWORD (RICHEDIT20W, IME disabled)
	CWnd* m_MaxPlayersEdit;         // CONTROL_MAX_PLAYERS_EDIT
	CWnd* m_InternetCheck;          // "Make Your Server Internet Accessible"
	CWnd* m_AllowNewPlayersCheck;   // "Allow New Players"
	CWnd* m_PvpCheck;               // "Allow Players to Harm Other Players"
	CWnd* m_LegalNotice;            // CONTROL_LEGAL_NOTICE
};
