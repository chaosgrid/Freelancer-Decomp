// Rich-text list helpers shared by the three chat dialogs (account, star system, universe): the
// list insert that all three chat send handlers call, and the message they build with it.
//
// Retail: FLServer.exe, the RenderDisplayList header's list insert, expanded in each handler.

#pragma once

#include "Common/RenderDisplayList.h"

// The RenderDisplayList header expands one std::list<holder> insert that all three chat send
// handlers call: it links a new cell whose value is a clone of the holder's node.

// The list's value type: owns one node. The send handlers keep one on the stack for the first
// clone of their stack node. The destructor deletes a non-null node and nulls the pointer; the
// original runs it both on the normal path and during exception unwinding, so the first clone
// is held in this RAII object.
struct ChatRdlNodeHolder
{
	explicit ChatRdlNodeHolder(CRDLNode* inNode)
		: Node(inNode)
	{
	}

	~ChatRdlNodeHolder()
	{
		if (Node != nullptr)
		{
			delete Node;
			Node = nullptr;
		}
	}

	ChatRdlNodeHolder(const ChatRdlNodeHolder&) = delete;
	ChatRdlNodeHolder& operator=(const ChatRdlNodeHolder&) = delete;

	CRDLNode* Node;
};

// Appends a new cell at the tail of rdl's node list whose node is a Clone() of value's node
// (the second clone; the caller deletes its first clone when value goes out of scope).
void AppendChatRdlNode(RenderDisplayList& rdl, const ChatRdlNodeHolder& value);

// The message every chat send handler builds: a CStyleNode with styleID, then a CTextNode with
// the text. Each node is cloned twice, as in the original: the stack node is cloned into a holder, the list insert clones that clone into the new
// cell, then the holder deletes the first clone before the stack node's destructor runs.
void AppendChatStyledText(RenderDisplayList& rdl, unsigned short styleID, const wchar_t* text);
