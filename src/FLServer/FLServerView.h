// The server console view (a CRichEditView) that shows the server log.
//
// While it exists it is the target of ServerLogf, which it installs as DACOM's FDUMP hook.
//
// Retail: FLServer.exe, class CFLServerView.

#pragma once

#include "RemoteClient/RemoteClient.h"   // ErrorCode

class CFLServerDoc;

// Retail: CreateObject .text:0040dde0, ctor 0040ded0, dtor 0040df40, vtable .rdata:0041d550,
// CRuntimeClass .rdata:0041d49c, message map .rdata:0041d548. ServerLogf is .text:0040e330.
class CFLServerView : public CRichEditView
{
protected:
	CFLServerView();
	DECLARE_DYNCREATE(CFLServerView)

public:
	CFLServerDoc* GetDocument() { return (CFLServerDoc*)m_pDocument; }

	virtual BOOL PreCreateWindow(CREATESTRUCT& cs);
	virtual void OnInitialUpdate();
	virtual BOOL OnPreparePrinting(CPrintInfo* info);

	virtual ~CFLServerView();

	// Deletes the oldest m_ServerControl.m_ConsoleTrimLines lines.
	bool TrimLines();

	unsigned int GetLineCount() const { return m_LineCount; }
	void CountLine() { ++m_LineCount; }
	void SubtractLineCount(unsigned int lines) { m_LineCount -= lines; }

private:
	unsigned int m_LineCount;   // +0x184: lines appended by ServerLogf since the last trim

protected:
	afx_msg void OnDestroy();
	afx_msg void OnKeyDown(UINT charValue, UINT repCnt, UINT flags);

	DECLARE_MESSAGE_MAP()
};

// Exported @57 through FLServer.def; also DACOM's FDUMP while the view lives
// and RemoteClient's log function (SetServerLogFunction). Must stay
// ?ServerLogf@@YAHUErrorCode@@PBDZZ.
int __cdecl ServerLogf(ErrorCode code, const char* format, ...);
