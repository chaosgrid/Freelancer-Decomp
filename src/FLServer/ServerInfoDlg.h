// The "Server Information..." dialog (dialog 0x83 in ServerResources.dll): a resizable window
// holding one tree view (control 1005) that hides itself on close.
//
// Retail compiles it in but never constructs it, and nothing creates it here either.
//
// Retail: FLServer.exe, class CServerInfoDlg (the name follows the dialog caption).

#pragma once

// Retail: ctor .text:004074c0, dtor 00407560, scalar deleting dtor 00407540, vtable
// .rdata:0041c970, message map 0041c968 (entries 0041c8f0). Nothing in the image references the
// ctor or the vtable. Its tree-refresh routine .text:00407600 (recursive, walks an object
// through vtable slots +0x0c/+0x14/+0x20 and prunes stale items through a local std::set) has
// no caller other than itself, so its argument type cannot be recovered; it is not ported.
// No RTTI or string names the class.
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
	CTreeCtrl m_InfoTree;   // +0x60, control 1005

protected:
	virtual void DoDataExchange(CDataExchange* dx);

	afx_msg void OnClose();
	afx_msg void OnTimer(UINT_PTR idEvent);
	afx_msg int OnCreate(LPCREATESTRUCT createInfo);
	afx_msg void OnSize(UINT type, int width, int height);

	DECLARE_MESSAGE_MAP()
};
