// Implementation of the server's document: the load figures (current and averaged) and the
// ServerStats snapshot that the views read.
//
// The class is declared in FLServerDoc.h.
//
// Retail: FLServer.exe, class CFLServerDoc.

#include "StdAfx.h"

#include "FLServerDoc.h"
#include "FLServerCntrItem.h"
#include "FLServerApp.h"

// IMPLEMENT_DYNCREATE(CFLServerDoc, CRichEditDoc): retail CRuntimeClass .rdata:0041d2bc
// {"CFLServerDoc", 0x234, 0xffff, CreateObject 0040d800, _GetBaseClass 0040d8c0};
// GetRuntimeClass 0040d8d0.
IMPLEMENT_DYNCREATE(CFLServerDoc, CRichEditDoc)

// .rdata:0041d338 (GetMessageMap 0040d8f0); the base map is COleServerDoc's because
// CRichEditDoc declares none of its own.
BEGIN_MESSAGE_MAP(CFLServerDoc, CRichEditDoc)
	ON_UPDATE_COMMAND_UI(ID_OLE_EDIT_LINKS, &CRichEditDoc::OnUpdateEditLinksMenu)
	ON_COMMAND(ID_OLE_EDIT_LINKS, &CRichEditDoc::OnEditLinks)
	ON_UPDATE_COMMAND_UI_RANGE(ID_OLE_VERB_FIRST, ID_OLE_VERB_LAST, &CRichEditDoc::OnUpdateObjectVerbMenu)
END_MESSAGE_MAP()

// .text:0040d900 (inlined into CreateObject 0040d800).
CFLServerDoc::CFLServerDoc()
{
	m_Load = 33;
	m_Mutex = CreateMutexA(NULL, FALSE, NULL);
	for (int index = 0; index < LOAD_HISTORY_SIZE; ++index)
	{
		m_LoadHistory[index] = 33;
	}
	m_AverageLoad = 33;
	m_LoadHistoryIndex = 0;
	m_AverageDirty = true;
	memset(&m_Stats, 0, sizeof(m_Stats));
}

// Retail: 0x0040d990
CFLServerDoc::~CFLServerDoc()
{
	if (m_Mutex != NULL)
	{
		CloseHandle(m_Mutex);
		m_Mutex = NULL;
	}
}

// Retail: 0x0040d9c0
BOOL CFLServerDoc::OnNewDocument()
{
	return CRichEditDoc::OnNewDocument() ? TRUE : FALSE;
}

// Retail: 0x0040d9d0
CRichEditCntrItem* CFLServerDoc::CreateClientItem(REOBJECT* preo) const
{
	return new CFLServerCntrItem(preo, (CFLServerDoc*)this);
}

// Plain text, not RTF.
// Retail: 0x0040da40
void CFLServerDoc::Serialize(CArchive& ar)
{
	m_bRTF = FALSE;
	CRichEditDoc::Serialize(ar);
}

// Retail: 0x0040da70
BOOL CFLServerDoc::SaveModified()
{
	return TRUE;
}

// The document title is always the server's title string.
// Retail: 0x0040da80
void CFLServerDoc::SetTitle(LPCTSTR title)
{
	if (g_App != NULL)
	{
		title = g_App->GetServerTitle();
	}
	CRichEditDoc::SetTitle(title);
}

// Retail: 0x0040daa0
int CFLServerDoc::GetLoad()
{
	if (m_Mutex == NULL)
		return m_Load;

	WaitForSingleObject(m_Mutex, INFINITE);
	int result = m_Load;
	ReleaseMutex(m_Mutex);
	return result;
}

// Retail: 0x0040dae0
int CFLServerDoc::GetAverageLoad()
{
	if (m_Mutex == NULL)
		return m_AverageLoad;

	WaitForSingleObject(m_Mutex, INFINITE);
	if (m_AverageDirty)
	{
		int sum = 0;
		for (int index = 0; index < LOAD_HISTORY_SIZE; ++index)
		{
			sum += m_LoadHistory[index];
		}
		m_AverageLoad = sum / LOAD_HISTORY_SIZE;
		m_AverageDirty = false;
	}
	int result = m_AverageLoad;
	ReleaseMutex(m_Mutex);
	return result;
}

// Retail: 0x0040db50
bool CFLServerDoc::SetLoad(int newLoad)
{
	if (m_Mutex != NULL)
	{
		DWORD wait = WaitForSingleObject(m_Mutex, 0);
		if (wait != WAIT_OBJECT_0 && wait != WAIT_ABANDONED)
		{
			return false;
		}
		m_Load = newLoad;
		m_LoadHistory[m_LoadHistoryIndex] = newLoad;
		++m_LoadHistoryIndex;
		if (m_LoadHistoryIndex >= LOAD_HISTORY_SIZE)
		{
			m_LoadHistoryIndex = 0;
		}
		m_AverageDirty = true;
		ReleaseMutex(m_Mutex);
		return true;
	}
	m_Load = newLoad;
	return true;
}

// Retail: 0x0040dbe0
bool CFLServerDoc::SetStats(const ServerStats* newStats)
{
	if (m_Mutex != NULL)
	{
		DWORD wait = WaitForSingleObject(m_Mutex, 0);
		if (wait != WAIT_OBJECT_0 && wait != WAIT_ABANDONED)
		{
			return false;
		}
		m_Stats = *newStats;
		ReleaseMutex(m_Mutex);
		return true;
	}
	m_Stats = *newStats;
	return true;
}

// Retail: 0x0040dc50
void CFLServerDoc::GetStats(ServerStats* outStats)
{
	if (m_Mutex != NULL)
	{
		WaitForSingleObject(m_Mutex, INFINITE);
		*outStats = m_Stats;
		ReleaseMutex(m_Mutex);
		return;
	}
	*outStats = m_Stats;
}

// The rich-edit selection always comes from the app's main view.
// Retail: 0x0040dcb0
COleClientItem* CFLServerDoc::GetPrimarySelectedItem(CView* view)
{
	if (view != g_App->GetMainView())
	{
		view = g_App->GetMainView();
	}
	return CRichEditDoc::GetPrimarySelectedItem(view);
}
