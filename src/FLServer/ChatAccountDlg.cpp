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

#include <map>

// Helpers local to this file.
namespace
{
	// .data:0042957c — the open account chat windows by account name. Built by the CRT
	// initializer .text:00413eb0, destroyed by its atexit thunk 00413ee0.
	std::map<CaseInsensitiveWString, CChatAccountDlg*> g_ChatAccountDialogs;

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
} // namespace

// AccountName empty; three CRichEditCtrl members.
// Retail: 0x00413fd0
CChatAccountDlg::CChatAccountDlg(CWnd* parent)
	: CDialog(IDD, parent)
{
}

// Erases this window's entry from the map.
// Retail: 0x004140a0
CChatAccountDlg::~CChatAccountDlg()
{
	g_ChatAccountDialogs.erase(m_AccountName);
}

// Retail: 0x004141a0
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
CChatAccountDlg* CChatAccountDlg::FindByName(CaseInsensitiveWString& name)
{
	std::map<CaseInsensitiveWString, CChatAccountDlg*>::iterator it =
		g_ChatAccountDialogs.find(name);
	if (it == g_ChatAccountDialogs.end())
	{
		return nullptr;
	}
	return it->second;
}

// Retail: 0x00414510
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

// empty: Enter in the input box must not close the window.
// Retail: 0x00414680
void CChatAccountDlg::OnOK()
{
}

// Modeless and self-owned.
// Retail: 0x00414660
void CChatAccountDlg::OnCancel()
{
	DestroyWindow();
	delete this;
}

// Calls OnCancel through the vtable.
// Retail: 0x00414690
void CChatAccountDlg::OnCloseButton()
{
	OnCancel();
}

// EN_MSGFILTER of the input box. On VK_RETURN (MSGFILTER::wParam; the message
// itself is not tested) with a non-empty input, the text goes out as StyleNode(0x8283) +
// TextNode in the binary rich-text format, from the console id to the account's client id
// (0 when the account is not found), system -1. Either way the input is cleared and the
// key is eaten (*Result = 1); any other key passes (*Result = 0).
// Retail: 0x00414260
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
			AppendChatStyledText(rdl, CHAT_ACCOUNT_STYLE_ID, text);

			CBinaryRDLWriter writer;
			unsigned int size;
			if (writer.WriteBuffer(rdl, g_ChatAccountBuffer, sizeof(g_ChatAccountBuffer), size))
			{
				CAccount* account = g_Players.FindAccountFromName(m_AccountName);
				// Retail builds the target id from the low word of ClientID (+0x34) and
				// zeroes bytes 2 and 3.
				const ChatID target(account != nullptr ? (unsigned short)account->ClientID : 0u);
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

// Runs on the server thread inside IServerImpl::SubmitChat. Scrolls the log
// to the new lines only when the log does not have the focus.
// Retail: 0x004145a0
void __cdecl CChatAccountDlg::OnPrivateChat(wchar_t* text, int clientID)
{
	LockServer();
	CAccount* account = g_Players.FindAccountFromClientID((unsigned int)clientID);
	if (account != nullptr)
	{
		std::map<CaseInsensitiveWString, CChatAccountDlg*>::iterator it =
			g_ChatAccountDialogs.find(account->Name);
		if (it != g_ChatAccountDialogs.end() && it->second != nullptr)
		{
			AppendChatLogLine(it->second->m_LogEdit, text);
		}
	}
	UnlockServer();
}
