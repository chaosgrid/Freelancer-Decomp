// Implementation of the universe chat dialog: sends typed text as universe chat and shows the
// universe chat received through Server.dll's g_pUniverseChatHook.
//
// The class is declared in UniverseChatDlg.h.
//
// Retail: FLServer.exe, class CUniverseChatDlg.

#include "StdAfx.h"
#include "UniverseChatDlg.h"
#include "ChatRdlNodeHolder.h"
#include "RichEditText.h"
#include "FLServerApp.h"
#include "Server/IServerImpl.h" // Server, g_pUniverseChatHook
#include "Common/Text.h"        // StyleNode, TextNode, BinaryRDLWriter

namespace
{
	// .data:00429ea8 — the encoded outgoing message (0x800 bytes).
	char g_ChatUniverseBuffer[0x800];

	// .data:00429ea4 — the shared chat-id header's "universe" id: word 0 and byte 2 = 1 set by
	// the CRT initializer .text:00417ff0, byte 3 left at its .data zero. The target of every
	// message this dialog submits; the sender is a zero id built on the stack.
	const ChatID CHAT_ID_UNIVERSE(0x00010000);

	// Style id of the outgoing message's StyleNode (.text:00418374).
	const unsigned short CHAT_UNIVERSE_STYLE_ID = 0xd681;
	const int INPUT_LIMIT_CHARS = 0x200;
	const int INPUT_TEXT_BYTES = 0x800;
}

// .data:0042a6a8 — constructed by the CRT initializer .text:00418090 (ctor with a null parent),
// destroyed by its atexit thunk 004180b0.
CUniverseChatDlg g_UniverseChatDlg;

// .text:00418120
CUniverseChatDlg::CUniverseChatDlg(CWnd* parent)
	: CDialog(IDD, parent)
{
}

// .text:004181c0
void CUniverseChatDlg::DoDataExchange(CDataExchange* dx)
{
	DDX_Control(dx, CONTROL_INPUT, m_InputEdit);
	DDX_Control(dx, CONTROL_LOG, m_LogEdit);
}

// Message map .rdata:0041e858.
BEGIN_MESSAGE_MAP(CUniverseChatDlg, CDialog)
	ON_NOTIFY(EN_MSGFILTER, CONTROL_INPUT, &CUniverseChatDlg::OnMsgFilterInput) // 004182f0
	ON_BN_CLICKED(CONTROL_CLOSE, &CUniverseChatDlg::OnCloseButton)             // 00418590
	ON_WM_CLOSE()                                                     // 004185a0
	ON_WM_DESTROY()                                                   // 004185b0
END_MESSAGE_MAP()

// .text:00418210
BOOL CUniverseChatDlg::OnInitDialog()
{
	CDialog::OnInitDialog();
	::SendMessageA(m_InputEdit.m_hWnd, EM_SETEVENTMASK, 0, ENM_KEYEVENTS);
	::SendMessageA(m_InputEdit.m_hWnd, EM_EXLIMITTEXT, 0, INPUT_LIMIT_CHARS);
	LockServer();
	g_UniverseChatHook = &CUniverseChatDlg::OnUniverseChat;
	UnlockServer();
	return TRUE;
}

// .text:00418580 — empty: Enter in the input box must not close the window.
void CUniverseChatDlg::OnOK()
{
}

// .text:00418570 — DestroyWindow only (the object is a global).
void CUniverseChatDlg::OnCancel()
{
	DestroyWindow();
}

// .text:00418590
void CUniverseChatDlg::OnCloseButton()
{
	DestroyWindow();
}

// .text:004185a0
void CUniverseChatDlg::OnClose()
{
	DestroyWindow();
	Default();
}

// .text:004185b0
void CUniverseChatDlg::OnDestroy()
{
	CWnd::OnDestroy();
	g_UniverseChatHook = nullptr;
}

// .text:004182f0 — as CChatAccountDlg::OnMsgFilterInput, with StyleNode(0xd681), sender 0,
// target the "universe" id, system -1.
void CUniverseChatDlg::OnMsgFilterInput(NMHDR* header, LRESULT* result)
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
				CStyleNode style(CHAT_UNIVERSE_STYLE_ID);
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
			if (writer.WriteBuffer(rdl, g_ChatUniverseBuffer, sizeof(g_ChatUniverseBuffer), size))
			{
				const ChatID sender(0);
				g_Server.SubmitChat(sender, size, g_ChatUniverseBuffer, CHAT_ID_UNIVERSE, -1);
			}
			// Retail releases the server lock before the list is destroyed.
			UnlockServer();
		}
	}

	m_InputEdit.SetSel(0, -1);
	::SendMessageA(m_InputEdit.m_hWnd, WM_CLEAR, 0, 0);
	*result = 1;
}

// .text:00418270 — writes to the global window's log with no window test (the hook is only
// installed while the window exists).
void __cdecl CUniverseChatDlg::OnUniverseChat(wchar_t* text, int playerID)
{
	(void)playerID;
	LockServer();
	const HWND log = g_UniverseChatDlg.m_LogEdit.m_hWnd;
	const int linesBefore = (int)::SendMessageA(log, EM_GETLINECOUNT, 0, 0);
	AppendRichEditText(log, text);
	AppendRichEditText(log, L"\n");
	const int linesAfter = (int)::SendMessageA(g_UniverseChatDlg.m_LogEdit.m_hWnd, EM_GETLINECOUNT, 0, 0);
	if (::GetFocus() != g_UniverseChatDlg.m_LogEdit.m_hWnd)
	{
		g_UniverseChatDlg.m_LogEdit.LineScroll(linesAfter - linesBefore, 0);
	}
	UnlockServer();
}
