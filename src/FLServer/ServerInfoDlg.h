// The "Server Information..." dialog (dialog 0x83 in ServerResources.dll): a resizable window
// holding one tree view (control 1005) that hides itself on close.
//
// Retail compiles it in but never constructs it, and nothing creates it here either.
//
// Retail: FLServer.exe, class CServerInfoDlg (the name follows the dialog caption).

#pragma once

// The original also has a recursive tree-refresh routine that walks an object through three of
// its virtual functions and prunes stale items through a local std::set. Nothing but itself
// calls it, so its argument type is not known; it is not ported.
class CServerInfoDlg : public CDialog
{
public:
	enum { IDD = 0x83 };
	// Control ids of the dialog template.
	enum Control
	{
		CONTROL_INFO_TREE = 1005,
	};

	explicit CServerInfoDlg(CWnd* parent = nullptr);

private:
	CTreeCtrl m_InfoTree;   // CONTROL_INFO_TREE

protected:
	virtual void DoDataExchange(CDataExchange* dx);

	afx_msg void OnClose();
	afx_msg void OnTimer(UINT_PTR idEvent);
	afx_msg int OnCreate(LPCREATESTRUCT createInfo);
	afx_msg void OnSize(UINT type, int width, int height);

	DECLARE_MESSAGE_MAP()
};
