// The "Edit Server News" dialog (dialog 0x98): edits the message of the day (g_Motd), saves
// motd.dat and hands it to Players.SetMOTD.
//
// Retail: FLServer.exe, class CServerNewsDlg.

#pragma once

// Retail: ctor .text:00413560, dtor 0040d390, vtable .rdata:0041e098, message map 0041e090
// (empty).
class CServerNewsDlg : public CDialog
{
public:
	enum { IDD = 0x98 };
	// Control ids of the dialog template.
	enum Control
	{
		CONTROL_NEWS = 1058,
	};

	explicit CServerNewsDlg(CWnd* parent = nullptr);

private:
	CRichEditCtrl m_NewsEdit; // +0x60, control 1058

protected:
	virtual void DoDataExchange(CDataExchange* dx);
	virtual BOOL OnInitDialog();
	virtual void OnOK();

	DECLARE_MESSAGE_MAP()
};

// Pushes g_Motd into Players under the server lock (called by the server thread at start).
void ApplyServerNews();
