// The list insert shared by the chat send handlers (see ChatRdlNodeHolder.h): links one node into a
// RenderDisplayList; and the style + text message the handlers build with it.
//
// Retail: FLServer.exe, the RenderDisplayList header's list insert.

#include "StdAfx.h"
#include "ChatRdlNodeHolder.h"

// Inserts the cell before the sentinel. A null tail links the cell to itself (as VC6's
// _Buynode does); value's node is not tested for null. Cells are malloc'd because Common's
// ~RenderDisplayList frees them with free().
// Retail: 0x004149a0
void AppendChatRdlNode(RenderDisplayList& rdl, const ChatRdlNodeHolder& value)
{
	RdlListNode* const sentinel = rdl.GetNodeList();
	RdlListNode* const tail = sentinel->Prev;
	RdlListNode* const cell = static_cast<RdlListNode*>(malloc(sizeof(RdlListNode)));
	cell->Next = sentinel;
	cell->Prev = tail != nullptr ? tail : cell;
	sentinel->Prev = cell;
	cell->Prev->Next = cell;
	cell->Node = value.Node->Clone();
	rdl.IncrementCount();
}

void AppendChatStyledText(RenderDisplayList& rdl, unsigned short styleID, const wchar_t* text)
{
	{
		CStyleNode style(styleID);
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
}
