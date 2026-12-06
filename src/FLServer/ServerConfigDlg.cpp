// Implementation of the "Server Configuration" dialog: loads and saves FLServer.cfg and hands
// the settings to the app's ServerControl.
//
// The class is declared in ServerConfigDlg.h.
//
// Retail: FLServer.exe, class CServerConfigDlg.

#include "StdAfx.h"

#include <stdio.h>
#include <wchar.h>
#include <imm.h>

#include "ServerConfigDlg.h"
#include "FLServerApp.h"           // g_App, ServerControl
#include "RichEditText.h"
#include "Port/MsvcrtCompat.h"      // MsvcrtAtoi
#include "Server/PlayerDB.h"    // Players

// Types and helpers local to this file.
namespace
{
	// ServerResources.dll string table.
	const UINT IDS_BAD_MAX_PLAYERS = 0xf006;   // "...That number must be between 1 and 128."
	const UINT IDS_NO_SERVER_NAME = 0xf007;    // "You must provide a name for your server."
	const UINT IDS_LEGAL_NOTICE = 0xf02d;

	// FLServer.cfg — written and read field by field in this order (binary, "wb" / "rb").
	// Version 2 files lack the trailing allowPvp byte. Retail keeps every field as a separate
	// local of OnInitDialog / OnOK.
	enum ConfigVersion
	{
		CONFIG_VERSION_NO_PVP = 2,
		CONFIG_VERSION_PVP = 3,         // the one written
	};

	struct ServerConfigFile
	{
		int version;                   // 3 when written
		wchar_t serverName[0x21];      // 0x42 bytes
		wchar_t description[0x81];     // 0x102 bytes
		wchar_t password[0x11];        // 0x22 bytes
		bool allowNewPlayers;         // 1 byte
		bool internetAccessible;      // 1 byte
		int maxPlayers;                // 4 bytes
		bool allowPvp;                // 1 byte, version 3 only
	};

	const char* const g_ConfigFileName = "FLServer.cfg";
} // namespace

CServerConfigDlg::CServerConfigDlg(CWnd* parent)
	: CDialog(IDD, parent)
{
	// Retail's inline ctor (.text:0040bd6c) leaves the control pointers unset; OnInitDialog
	// assigns them before anything reads them.
}

// .text:00407040 — empty (shared, ICF-folded).
void CServerConfigDlg::DoDataExchange(CDataExchange* dx)
{
	CDialog::DoDataExchange(dx);
}

// .text:004067f0
BOOL CServerConfigDlg::OnInitDialog()
{
	m_MaxPlayersSpin = GetDlgItem(CONTROL_MAX_PLAYERS_SPIN);
	m_MaxPlayersEdit = GetDlgItem(CONTROL_MAX_PLAYERS_EDIT);
	m_AllowNewPlayersCheck = GetDlgItem(CONTROL_ALLOW_NEW_PLAYERS);
	m_PvpCheck = GetDlgItem(CONTROL_ALLOW_PVP);
	m_InternetCheck = GetDlgItem(CONTROL_INTERNET_ACCESSIBLE);
	m_ServerNameEdit = GetDlgItem(CONTROL_SERVER_NAME);
	m_DescriptionEdit = GetDlgItem(CONTROL_DESCRIPTION);
	m_PasswordEdit = GetDlgItem(CONTROL_PASSWORD);
	m_LegalNotice = GetDlgItem(CONTROL_LEGAL_NOTICE);

	::SendMessage(m_MaxPlayersEdit->m_hWnd, EM_LIMITTEXT, 3, 0);
	::SendMessage(m_ServerNameEdit->m_hWnd, EM_EXLIMITTEXT, 0, 0x20);
	::SendMessage(m_DescriptionEdit->m_hWnd, EM_EXLIMITTEXT, 0, 0x80);
	::SendMessage(m_PasswordEdit->m_hWnd, EM_EXLIMITTEXT, 0, 0x10);

	ServerConfigFile config = {};
	config.version = CONFIG_VERSION_PVP;
	config.allowPvp = false;
	config.allowNewPlayers = true;
	config.internetAccessible = true;
	config.maxPlayers = 0x10;

	char path[0x400] = "";
	g_Players.MakeLocalUserPath(path, g_ConfigFileName);
	FILE* file = fopen(path, "rb");
	if (file != nullptr)
	{
		fread(&config.version, 4, 1, file);
		if (config.version == CONFIG_VERSION_NO_PVP || config.version == CONFIG_VERSION_PVP)
		{
			fread(config.serverName, sizeof(config.serverName), 1, file);
			fread(config.description, sizeof(config.description), 1, file);
			fread(config.password, sizeof(config.password), 1, file);
			fread(&config.allowNewPlayers, 1, 1, file);
			fread(&config.internetAccessible, 1, 1, file);
			fread(&config.maxPlayers, 4, 1, file);
			if (config.version == CONFIG_VERSION_PVP)
			{
				fread(&config.allowPvp, 1, 1, file);
			}
		}
		fclose(file);
	}

	::SendMessage(m_MaxPlayersSpin->m_hWnd, UDM_SETRANGE, 0, MAKELONG(0x80, 1));
	::SendMessage(m_MaxPlayersSpin->m_hWnd, UDM_SETPOS, 0, (WORD)config.maxPlayers);
	::SendMessage(m_AllowNewPlayersCheck->m_hWnd, BM_SETCHECK, (BYTE)config.allowNewPlayers, 0);
	::SendMessage(m_InternetCheck->m_hWnd, BM_SETCHECK, (BYTE)config.internetAccessible, 0);
	::SendMessage(m_PvpCheck->m_hWnd, BM_SETCHECK, (BYTE)config.allowPvp, 0);
	SetRichEditText(m_ServerNameEdit->m_hWnd, config.serverName);
	SetRichEditText(m_DescriptionEdit->m_hWnd, config.description);
	SetRichEditText(m_PasswordEdit->m_hWnd, config.password);
	ImmAssociateContext(m_PasswordEdit->m_hWnd, nullptr);

	{
		CString legalText;
		LoadStringChecked(legalText, IDS_LEGAL_NOTICE);
		m_LegalNotice->SetWindowText(legalText);
	}

	// Command-line /C switch: with a saved configuration,
	// accept it without showing the dialog. Retail tests the (already closed) FILE pointer for
	// non-null.
	if (g_App->GetServerControl().IsAutoAcceptConfig() && file != nullptr)
	{
		OnOK();
	}
	return TRUE;
}

// .text:00406b70
void CServerConfigDlg::OnOK()
{
	ServerConfigFile config;
	config.version = CONFIG_VERSION_PVP;

	char maxPlayersText[4];
	m_MaxPlayersEdit->GetWindowText(maxPlayersText, 4);
	config.maxPlayers = MsvcrtAtoi(maxPlayersText);
	GetRichEditText(m_ServerNameEdit->m_hWnd, config.serverName, sizeof(config.serverName));
	GetRichEditText(m_DescriptionEdit->m_hWnd, config.description, sizeof(config.description));
	GetRichEditText(m_PasswordEdit->m_hWnd, config.password, sizeof(config.password));
	config.allowNewPlayers = ::SendMessage(m_AllowNewPlayersCheck->m_hWnd, BM_GETCHECK, 0, 0) != 0;
	config.internetAccessible = ::SendMessage(m_InternetCheck->m_hWnd, BM_GETCHECK, 0, 0) != 0;
	config.allowPvp = ::SendMessage(m_PvpCheck->m_hWnd, BM_GETCHECK, 0, 0) != 0;

	if (config.maxPlayers < 1 || config.maxPlayers > 0x80)
	{
		AfxMessageBox(IDS_BAD_MAX_PLAYERS, 0, (UINT)-1);
		::SendMessage(m_hWnd, WM_NEXTDLGCTL, (WPARAM)m_MaxPlayersEdit->m_hWnd, 1);
		return;
	}
	if (wcslen(config.serverName) == 0)
	{
		AfxMessageBox(IDS_NO_SERVER_NAME, 0, (UINT)-1);
		::SendMessage(m_hWnd, WM_NEXTDLGCTL, (WPARAM)m_ServerNameEdit->m_hWnd, 1);
		return;
	}

	ServerControl& control = g_App->GetServerControl();
	control.SetMaxPlayers(config.maxPlayers);
	control.SetServerDescription(config.description);
	control.SetServerName(config.serverName);
	control.SetAllowNewPlayers(config.allowNewPlayers);    // SStartupInfo byte
	control.SetListServerReporting(config.internetAccessible);
	control.AssignServerPassword(config.password, wcslen(config.password));
	control.SetAllowPvp(config.allowPvp);                  // SStartupInfo byte

	g_Players.BuildLocalUserDir();
	char path[0x400] = "";
	g_Players.MakeLocalUserPath(path, g_ConfigFileName);
	FILE* file = fopen(path, "wb");
	if (file != nullptr)
	{
		fwrite(&config.version, 4, 1, file);
		fwrite(config.serverName, sizeof(config.serverName), 1, file);
		fwrite(config.description, sizeof(config.description), 1, file);
		fwrite(config.password, sizeof(config.password), 1, file);
		fwrite(&config.allowNewPlayers, 1, 1, file);
		fwrite(&config.internetAccessible, 1, 1, file);
		fwrite(&config.maxPlayers, 4, 1, file);
		fwrite(&config.allowPvp, 1, 1, file);
		fclose(file);
	}
	CDialog::OnOK();
}
