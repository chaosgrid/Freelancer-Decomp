// Implementation of the "Star System Chat" dialog: sends typed text as system chat and shows
// the system's chat, received through Server.dll's g_pSystemChatHook.
//
// The class is declared in ChatSystemDlg.h.
//
// Retail: FLServer.exe, class CChatSystemDlg.

#include "StdAfx.h"
#include "ChatSystemDlg.h"
#include "ChatRdlNodeHolder.h"
#include "RichEditText.h"
#include "StarSystemList.h"     // GetSystemName
#include "FLServerApp.h"
#include "Server/IServerImpl.h" // Server, g_pSystemChatHook
#include "Common/Text.h"        // StyleNode, TextNode, BinaryRDLWriter

#include <map>

namespace
{
	// .data:00429e34 — the open system chat windows by system id. Retail's tree compares the
	// keys signed (JL), so the key type is int. Built by the CRT initializer .text:004160c0,
	// destroyed by its atexit thunk 004160f0.
	std::map<int, CChatSystemDlg*> g_ChatSystemDialogs;

	// .data:00429620 — the encoded outgoing message (0x800 bytes).
	char g_ChatSystemBuffer[0x800];

	// .data:0042961c — the shared chat-id header's "system" id: word 1 and byte 2 set to 1 by
	// the CRT initializer .text:00416040, byte 3 left at its .data zero. The target of every
	// message this dialog submits; the sender is a zero id built on the stack.
	const ChatID CHAT_ID_SYSTEM(0x00010001);

	// Style id of the outgoing message's StyleNode (.text:004167e4).
	const unsigned short CHAT_SYSTEM_STYLE_ID = 0xd801;
	const int INPUT_LIMIT_CHARS = 0x200;
	const int INPUT_TEXT_BYTES = 0x800;
	const int TITLE_CHARS = 0x400;
}

// .text:004161d0
CChatSystemDlg::CChatSystemDlg(CWnd* parent)
	: CDialog(IDD, parent)
	, m_SystemID(0xffffffff)
{
}

// .text:00416290 — while SystemId is set, erases its map entry.
CChatSystemDlg::~CChatSystemDlg()
{
	if (m_SystemID != 0xffffffff)
	{
		g_ChatSystemDialogs.erase((int)m_SystemID);
	}
}

// .text:00416420
void CChatSystemDlg::DoDataExchange(CDataExchange* dx)
{
	DDX_Control(dx, CONTROL_INPUT, m_InputEdit);
	DDX_Control(dx, CONTROL_LOG, m_LogEdit);
	DDX_Control(dx, CONTROL_TITLE, m_TitleEdit);
}

// Message map .rdata:0041e710.
BEGIN_MESSAGE_MAP(CChatSystemDlg, CDialog)
	ON_NOTIFY(EN_MSGFILTER, CONTROL_INPUT, &CChatSystemDlg::OnMsgFilterInput) // 00416760
	ON_BN_CLICKED(CONTROL_CLOSE, &CChatSystemDlg::OnCloseButton)             // 004169e0
END_MESSAGE_MAP()

// .text:00416620
CChatSystemDlg* CChatSystemDlg::FindBySystem(unsigned int systemID)
{
	std::map<int, CChatSystemDlg*>::iterator it = g_ChatSystemDialogs.find((int)systemID);
	if (it == g_ChatSystemDialogs.end())
	{
		return nullptr;
	}
	return it->second;
}

// .text:00416480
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

// .text:00416750 — empty: Enter in the input box must not close the window.
void CChatSystemDlg::OnOK()
{
}

// .text:00416730 — modeless and self-owned.
void CChatSystemDlg::OnCancel()
{
	DestroyWindow();
	delete this;
}

// .text:004169e0 — calls OnCancel through the vtable.
void CChatSystemDlg::OnCloseButton()
{
	OnCancel();
}

// .text:00416760 — as CChatAccountDlg::OnMsgFilterInput, with StyleNode(0xd801), sender 0,
// target the "system" id and this window's system id.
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
			// Double clone as in CChatAccountDlg::OnMsgFilterInput.
			{
				CStyleNode style(CHAT_SYSTEM_STYLE_ID);
				{
					const ChatRdlNodeHolder firstClone(style.Clone());
					AppendChatRdlNode(rdl, firstClone);
				}
			}
			{
				CTextNode line(text, -1);
				{
					const ChatRdlNodeHolder firstClone(line.Clone());
					AppendChatRdlNode(rdl, firstClone);
				}
			}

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

// .text:00416670 — the window is looked up before the server lock is taken; with no window
// the hook returns without locking.
void __cdecl CChatSystemDlg::OnSystemChat(wchar_t* text, int systemID)
{
	std::map<int, CChatSystemDlg*>::iterator it = g_ChatSystemDialogs.find(systemID);
	if (it == g_ChatSystemDialogs.end() || it->second == nullptr)
	{
		return;
	}
	CChatSystemDlg* dlg = it->second;
	LockServer();
	const int linesBefore = (int)::SendMessageA(dlg->m_LogEdit.m_hWnd, EM_GETLINECOUNT, 0, 0);
	AppendRichEditText(dlg->m_LogEdit.m_hWnd, text);
	AppendRichEditText(dlg->m_LogEdit.m_hWnd, L"\n");
	const int linesAfter = (int)::SendMessageA(dlg->m_LogEdit.m_hWnd, EM_GETLINECOUNT, 0, 0);
	if (::GetFocus() != dlg->m_LogEdit.m_hWnd)
	{
		dlg->m_LogEdit.LineScroll(linesAfter - linesBefore, 0);
	}
	UnlockServer();
}
