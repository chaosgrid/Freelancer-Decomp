// Implementation of the "Chat With Account" dialog: sends typed text to one account's client
// and shows that account's private chat, received through Server.dll's g_pPrivateChatHook.
//
// The class is declared in ChatAccountDlg.h.
//
// Retail: FLServer.exe, class CChatAccountDlg.

#include "StdAfx.h"
#include "ChatAccountDlg.h"
#include "ChatRdlNodeHolder.h"
#include "RichEditText.h"
#include "FLServerApp.h"
#include "Server/PlayerDB.h"
#include "Server/IServerImpl.h" // Server, g_pPrivateChatHook
#include "Common/Text.h"        // StyleNode, TextNode, BinaryRDLWriter

#include <map>

namespace
{
	// .data:0042957c — the open account chat windows by account name. Built by the CRT
	// initializer .text:00413eb0, destroyed by its atexit thunk 00413ee0.
	std::map<CiWString, CChatAccountDlg*> g_ChatAccountDialogs;

	// .data:00428d70 — the encoded outgoing message (0x800 bytes).
	char g_ChatAccountBuffer[0x800];

	// .data:00428d68 — the shared chat-id header's "console" id: word 0 and byte 2 set to 0 by
	// the CRT initializer .text:00413e00, byte 3 left at its .data zero. The sender of every
	// message this dialog submits.
	const ChatID CHAT_ID_CONSOLE(0x00000000);

	// Style id of the outgoing message's StyleNode (.text:004142e1).
	const unsigned short CHAT_ACCOUNT_STYLE_ID = 0x8283;
	// EM_EXLIMITTEXT limit of the input box and EM_GETTEXTEX byte count of the send path.
	const int INPUT_LIMIT_CHARS = 0x200;
	const int INPUT_TEXT_BYTES = 0x800;
}

// .text:00413fd0 — AccountName empty; three CRichEditCtrl members.
CChatAccountDlg::CChatAccountDlg(CWnd* parent)
	: CDialog(IDD, parent)
{
}

// .text:004140a0 — erases this window's entry from the map.
CChatAccountDlg::~CChatAccountDlg()
{
	g_ChatAccountDialogs.erase(m_AccountName);
}

// .text:004141a0
void CChatAccountDlg::DoDataExchange(CDataExchange* dx)
{
	DDX_Control(dx, CONTROL_INPUT, m_InputEdit);
	DDX_Control(dx, CONTROL_LOG, m_LogEdit);
	DDX_Control(dx, CONTROL_TITLE, m_TitleEdit);
}

// Message map .rdata:0041e290.
BEGIN_MESSAGE_MAP(CChatAccountDlg, CDialog)
	ON_NOTIFY(EN_MSGFILTER, CONTROL_INPUT, &CChatAccountDlg::OnMsgFilterInput) // 00414260
	ON_BN_CLICKED(CONTROL_CLOSE, &CChatAccountDlg::OnCloseButton)             // 00414690
END_MESSAGE_MAP()

// .text:004141e0
CChatAccountDlg* CChatAccountDlg::FindByName(CiWString& name)
{
	std::map<CiWString, CChatAccountDlg*>::iterator it = g_ChatAccountDialogs.find(name);
	if (it == g_ChatAccountDialogs.end())
	{
		return nullptr;
	}
	return it->second;
}

// .text:00414510
BOOL CChatAccountDlg::OnInitDialog()
{
	CDialog::OnInitDialog();
	::SendMessageA(m_InputEdit.m_hWnd, EM_SETEVENTMASK, 0, ENM_KEYEVENTS);
	::SendMessageA(m_InputEdit.m_hWnd, EM_EXLIMITTEXT, 0, INPUT_LIMIT_CHARS);
	g_ChatAccountDialogs[m_AccountName] = this;
	SetRichEditText(m_TitleEdit.m_hWnd, m_AccountName.c_str());
	LockServer();
	g_PrivateChatHook = &CChatAccountDlg::OnPrivateChat;
	UnlockServer();
	return TRUE;
}

// .text:00414680 — empty: Enter in the input box must not close the window.
void CChatAccountDlg::OnOK()
{
}

// .text:00414660 — modeless and self-owned.
void CChatAccountDlg::OnCancel()
{
	DestroyWindow();
	delete this;
}

// .text:00414690 — calls OnCancel through the vtable.
void CChatAccountDlg::OnCloseButton()
{
	OnCancel();
}

// .text:00414260 — EN_MSGFILTER of the input box. On VK_RETURN (MSGFILTER::wParam; the message
// itself is not tested) with a non-empty input, the text goes out as StyleNode(0x8283) +
// TextNode in the binary rich-text format, from the console id to the account's client id
// (0 when the account is not found), system -1. Either way the input is cleared and the
// key is eaten (*Result = 1); any other key passes (*Result = 0).
void CChatAccountDlg::OnMsgFilterInput(NMHDR* header, LRESULT* result)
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
			// Each node is cloned twice, as retail does: the stack node is cloned into a holder,
			// the list insert 004149a0 clones that clone into the new cell, then the holder
			// deletes the first clone before the stack node's destructor runs.
			{
				CStyleNode style(CHAT_ACCOUNT_STYLE_ID);
				{
					const ChatRdlNodeHolder firstClone(style.Clone());
					AppendChatRdlNode(rdl, firstClone);
				}
			}
			// The same for the text.
			{
				CTextNode line(text, -1);
				{
					const ChatRdlNodeHolder firstClone(line.Clone());
					AppendChatRdlNode(rdl, firstClone);
				}
			}

			CBinaryRDLWriter writer;
			unsigned int size;
			if (writer.WriteBuffer(rdl, g_ChatAccountBuffer, sizeof(g_ChatAccountBuffer), size))
			{
				CAccount* account = g_Players.FindAccountFromName(m_AccountName);
				// Retail builds the target id from the low word of m_ClientID (+0x34) and
				// zeroes bytes 2 and 3.
				const ChatID target(account != nullptr ? (unsigned short)account->m_ClientID : 0u);
				g_Server.SubmitChat(CHAT_ID_CONSOLE, size, g_ChatAccountBuffer, target, -1);
			}
			// Retail releases the server lock before the list is destroyed.
			UnlockServer();
		}
	}

	m_InputEdit.SetSel(0, -1);
	::SendMessageA(m_InputEdit.m_hWnd, WM_CLEAR, 0, 0);
	*result = 1;
}

// .text:004145a0 — runs on the server thread inside IServerImpl::SubmitChat. Scrolls the log
// to the new lines only when the log does not have the focus.
void __cdecl CChatAccountDlg::OnPrivateChat(wchar_t* text, int clientID)
{
	LockServer();
	CAccount* account = g_Players.FindAccountFromClientID((unsigned int)clientID);
	if (account != nullptr)
	{
		std::map<CiWString, CChatAccountDlg*>::iterator it = g_ChatAccountDialogs.find(account->m_Name);
		if (it != g_ChatAccountDialogs.end() && it->second != nullptr)
		{
			CChatAccountDlg* dlg = it->second;
			const int linesBefore = (int)::SendMessageA(dlg->m_LogEdit.m_hWnd, EM_GETLINECOUNT, 0, 0);
			AppendRichEditText(dlg->m_LogEdit.m_hWnd, text);
			AppendRichEditText(dlg->m_LogEdit.m_hWnd, L"\n");
			const int linesAfter = (int)::SendMessageA(dlg->m_LogEdit.m_hWnd, EM_GETLINECOUNT, 0, 0);
			if (::GetFocus() != dlg->m_LogEdit.m_hWnd)
			{
				dlg->m_LogEdit.LineScroll(linesAfter - linesBefore, 0);
			}
		}
	}
	UnlockServer();
}
