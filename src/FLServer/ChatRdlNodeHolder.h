// Rich-text list helper shared by the three chat dialogs (account, star system, universe): the
// list insert that all three chat send handlers call.
//
// Retail: FLServer.exe, the RenderDisplayList header's list insert, expanded in each handler.

#pragma once

#include "Common/RenderDisplayList.h"

// The RenderDisplayList header expands one std::list<holder> insert that all three chat send
// handlers (.text:00414260, 00416760, 004182f0) call: .text:004149a0 (cell link) with the value
// construction 004155e0 (clone of the holder's node) and the holder destructor 004144f0.

// The list's value type: owns one node. The send handlers keep one on the stack for the first
// clone of their stack node. Destructor .text:004144f0 deletes a non-null node and nulls the
// pointer; retail inlines it on the normal path and calls it from the unwind funclets, so the
// port holds the first clone in this RAII object.
struct ChatRdlNodeHolder
{
	explicit ChatRdlNodeHolder(CRDLNode* inNode)
		: node(inNode)
	{
	}

	~ChatRdlNodeHolder()
	{
		if (node != nullptr)
		{
			delete node;
			node = nullptr;
		}
	}

	ChatRdlNodeHolder(const ChatRdlNodeHolder&) = delete;
	ChatRdlNodeHolder& operator=(const ChatRdlNodeHolder&) = delete;

	CRDLNode* node;
};

// Appends a new cell at the tail of Rdl's node list whose node is a Clone() of Value's node
// (the second clone; the caller deletes its first clone when Value goes out of scope).
void AppendChatRdlNode(RenderDisplayList& rdl, const ChatRdlNodeHolder& value);
