// Implementation of the "Star System Chat" dialog: sends typed text as system chat and shows
// the system's chat, received through Server.dll's g_SystemChatHook.
//
// The class is declared in ChatSystemDlg.h.
//
// Retail: FLServer.exe, class CChatSystemDlg.

#include "StdAfx.h"
#include "ChatSystemDlg.h"
#include "ChatRdlNodeHolder.h"
#include "RichEditText.h"
#include "StarSystemList.h"
#include "FLServerApp.h"
#include "Server/IServerImpl.h"

#include <map>

// Helpers local to this file.
namespace
{
	// The open system chat windows by system id. The original compares the keys signed, so
	// the key type is int.
	std::map<int, CChatSystemDlg*> g_ChatSystemDialogs;

	// The encoded outgoing message.
	char g_ChatSystemBuffer[0x800];

	// The shared chat-id header's "system" id: the target of every message this dialog
	// submits; the sender is a zero id built on the stack.
	const ChatID CHAT_ID_SYSTEM(0x00010001);

	// Style id of the outgoing message's CStyleNode.
	const unsigned short CHAT_SYSTEM_STYLE_ID = 0xd801;
	const int INPUT_LIMIT_CHARS = 0x200;
	const int INPUT_TEXT_BYTES = 0x800;
	const int TITLE_CHARS = 0x400;
} // namespace

// Retail: 0x004161d0
CChatSystemDlg::CChatSystemDlg(CWnd* parent)
	: CDialog(IDD, parent)
	, m_SystemID(0xffffffff)
{
}

// While m_SystemID is set, erases its map entry.
// Retail: 0x00416290
CChatSystemDlg::~CChatSystemDlg()
{
	if (m_SystemID != 0xffffffff)
	{
		g_ChatSystemDialogs.erase((int)m_SystemID);
	}
}

// Retail: 0x00416420
void CChatSystemDlg::DoDataExchange(CDataExchange* dx)
{
	DDX_Control(dx, CONTROL_INPUT, m_InputEdit);
	DDX_Control(dx, CONTROL_LOG, m_LogEdit);
	DDX_Control(dx, CONTROL_TITLE, m_TitleEdit);
}

BEGIN_MESSAGE_MAP(CChatSystemDlg, CDialog)
	ON_NOTIFY(EN_MSGFILTER, CONTROL_INPUT, &CChatSystemDlg::OnMsgFilterInput)
	ON_BN_CLICKED(CONTROL_CLOSE, &CChatSystemDlg::OnCloseButton)
END_MESSAGE_MAP()

// Retail: 0x00416620
CChatSystemDlg* CChatSystemDlg::FindBySystem(unsigned int systemID)
{
	std::map<int, CChatSystemDlg*>::iterator it = g_ChatSystemDialogs.find((int)systemID);
	if (it == g_ChatSystemDialogs.end())
	{
		return nullptr;
	}
	return it->second;
}

// Retail: 0x00416480
BOOL CChatSystemDlg::OnInitDialog()
{
	CDialog::OnInitDialog();
	::SendMessageA(m_InputEdit.m_hWnd, EM_SETEVENTMASK, 0, ENM_KEYEVENTS);
	::SendMessageA(m_InputEdit.m_hWnd, EM_EXLIMITTEXT, 0, INPUT_LIMIT_CHARS);
	g_ChatSystemDialogs[(int)m_SystemID] = this;
	wchar_t title[TITLE_CHARS];
	GetSystemName(m_SystemID, title, TITLE_CHARS);
	SetRichEditText(m_TitleEdit.m_hWnd, title);
	LockServer();
	g_SystemChatHook = &CChatSystemDlg::OnSystemChat;
	UnlockServer();
	return TRUE;
}

// empty: Enter in the input box must not close the window.
// Retail: 0x00416750
void CChatSystemDlg::OnOK()
{
}

// Modeless and self-owned.
// Retail: 0x00416730
void CChatSystemDlg::OnCancel()
{
	DestroyWindow();
	delete this;
}

// Calls the virtual OnCancel.
// Retail: 0x004169e0
void CChatSystemDlg::OnCloseButton()
{
	OnCancel();
}

// As CChatAccountDlg::OnMsgFilterInput, with CHAT_SYSTEM_STYLE_ID, sender 0,
// target the "system" id and this window's system id.
// Retail: 0x00416760
void CChatSystemDlg::OnMsgFilterInput(NMHDR* header, LRESULT* result)
{
	const MSGFILTER* filter = reinterpret_cast<const MSGFILTER*>(header);
	if (filter->wParam != VK_RETURN)
	{
		*result = 0;
		return;
	}

	if (::SendMessageA(m_InputEdit.m_hWnd, WM_GETTEXTLENGTH, 0, 0) != 0)
	{
		wchar_t text[INPUT_TEXT_BYTES / sizeof(wchar_t)];
		GetRichEditText(m_InputEdit.m_hWnd, text, INPUT_TEXT_BYTES);
		LockServer();
		{
			RenderDisplayList rdl;
			AppendChatStyledText(rdl, CHAT_SYSTEM_STYLE_ID, text);

			CBinaryRDLWriter writer;
			unsigned int size;
			if (writer.WriteBuffer(rdl, g_ChatSystemBuffer, sizeof(g_ChatSystemBuffer), size))
			{
				const ChatID sender(0);
				g_Server.SubmitChat(sender, size, g_ChatSystemBuffer, CHAT_ID_SYSTEM, (int)m_SystemID);
			}
			// Retail releases the server lock before the list is destroyed.
			UnlockServer();
		}
	}

	m_InputEdit.SetSel(0, -1);
	::SendMessageA(m_InputEdit.m_hWnd, WM_CLEAR, 0, 0);
	*result = 1;
}

// The window is looked up before the server lock is taken; with no window
// the hook returns without locking.
// Retail: 0x00416670
void __cdecl CChatSystemDlg::OnSystemChat(wchar_t* text, int systemID)
{
	std::map<int, CChatSystemDlg*>::iterator it = g_ChatSystemDialogs.find(systemID);
	if (it == g_ChatSystemDialogs.end() || it->second == nullptr)
	{
		return;
	}
	CChatSystemDlg* dlg = it->second;
	LockServer();
	AppendChatLogLine(dlg->m_LogEdit, text);
	UnlockServer();
}
