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

// Helpers local to this file.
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
} // namespace

// .data:0042a6a8 — constructed by the CRT initializer .text:00418090 (ctor with a null parent),
// destroyed by its atexit thunk 004180b0.
CUniverseChatDlg g_UniverseChatDlg;

// Retail: 0x00418120
CUniverseChatDlg::CUniverseChatDlg(CWnd* parent)
	: CDialog(IDD, parent)
{
}

// Retail: 0x004181c0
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

// empty: Enter in the input box must not close the window.
// Retail: 0x00418580
void CUniverseChatDlg::OnOK()
{
}

// DestroyWindow only (the object is a global).
// Retail: 0x00418570
void CUniverseChatDlg::OnCancel()
{
	DestroyWindow();
}

// Retail: 0x00418590
void CUniverseChatDlg::OnCloseButton()
{
	DestroyWindow();
}

// Retail: 0x004185a0
void CUniverseChatDlg::OnClose()
{
	DestroyWindow();
	Default();
}

// Retail: 0x004185b0
void CUniverseChatDlg::OnDestroy()
{
	CWnd::OnDestroy();
	g_UniverseChatHook = nullptr;
}

// As CChatAccountDlg::OnMsgFilterInput, with StyleNode(0xd681), sender 0,
// target the "universe" id, system -1.
// Retail: 0x004182f0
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
			AppendChatStyledText(rdl, CHAT_UNIVERSE_STYLE_ID, text);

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

// Writes to the global window's log with no window test (the hook is only
// installed while the window exists).
// Retail: 0x00418270
void __cdecl CUniverseChatDlg::OnUniverseChat(wchar_t* text, int playerID)
{
	(void)playerID;
	LockServer();
	AppendChatLogLine(g_UniverseChatDlg.m_LogEdit, text);
	UnlockServer();
}
