// The server's document (a CRichEditDoc) that also carries the server load figures and the
// last ServerStats snapshot; the console view, the summary form and the main frame read them.
//
// Retail: FLServer.exe, class CFLServerDoc.

#pragma once

#include "Server/IServerTypes.h"
#include "Common/INIReader.h"

// Retail: CreateObject .text:0040d800, ctor 0040d900, dtor 0040d990, vtable .rdata:0041d340,
// CRuntimeClass .rdata:0041d2bc, message map .rdata:0041d338.
class CFLServerDoc : public CRichEditDoc
{
protected:
	CFLServerDoc();
	DECLARE_DYNCREATE(CFLServerDoc)

public:
	enum { LOAD_HISTORY_SIZE = 64 };

	// The last value given to SetLoad.
	int GetLoad();
	// Mean of the LOAD_HISTORY_SIZE history slots; recomputed only when a SetLoad happened since
	// the last call.
	int GetAverageLoad();
	// Records a load sample; fails (returns false) without blocking when the mutex is held
	// elsewhere.
	bool SetLoad(int load);
	// Stores a ServerStats snapshot; fails without blocking like SetLoad.
	bool SetStats(const ServerStats* stats);
	// Copies the snapshot out (blocks on the mutex).
	void GetStats(ServerStats* stats);

	virtual CRichEditCntrItem* CreateClientItem(REOBJECT* preo) const;
	virtual BOOL OnNewDocument();
	virtual void Serialize(CArchive& ar);
	virtual void SetTitle(LPCTSTR title);
	virtual BOOL SaveModified();
	virtual COleClientItem* GetPrimarySelectedItem(CView* view);

	virtual ~CFLServerDoc();

protected:
	DECLARE_MESSAGE_MAP()

	HANDLE m_Mutex;                        // +0xf4
	int m_Load;                            // +0xf8
	bool m_AverageDirty;                  // +0xfc
	int m_LoadHistory[LOAD_HISTORY_SIZE];    // +0x100
	int m_LoadHistoryIndex;                // +0x200
	int m_AverageLoad;                     // +0x204
	ServerStats m_Stats;                   // +0x208
};
