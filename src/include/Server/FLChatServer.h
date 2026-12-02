// GroupChatMsg: the first dword of a group-chat control message (FLPACKET_COMMON_CHAT_MSG to or
// from the group pseudo-id 0x00010004).
//
// The client sends the first three (invite, leave, join) to the server; the server answers each
// with one of the rest. The client's handler is nn_group_control.cpp, which names the text each
// one shows.
//
// Retail: Server.dll.

#pragma once

// The first dword of a group-chat control message (FLPACKET_COMMON_CHAT_MSG to or from the
// group pseudo-id 0x00010004, GGroupChatSourceId). The client sends the first three to the
// server, the server answers each with one of the rest (ChatGroup_Invite / _Join / _Leave,
// FUN_06d19f20 / FUN_06d1a2e0 / FUN_06d1a6b0); the client's handler for them is
// nn_group_control.cpp, which names the text each one shows.
enum GroupChatMsg
{
    GROUP_MSG_INVITE = 0,                // client -> server: invite the player in the second dword
    GROUP_MSG_LEAVE = 1,                 // client -> server: leave the group
    GROUP_MSG_JOIN = 2,                  // client -> server: accept the invitation of that player
    GROUP_MSG_INVITE_SENT = 3,            // to the inviter
    GROUP_MSG_INVITE_RECEIVED = 4,        // to the invitee
    GROUP_MSG_JOINED_GROUP = 5,           // to the joiner
    GROUP_MSG_CANNOT_INVITE_SELF = 9,
    GROUP_MSG_GROUP_FULL = 0xa,
    GROUP_MSG_ALREADY_IN_YOUR_GROUP = 0xb,
    GROUP_MSG_CANNOT_JOIN_OWN_GROUP = 0xc,
    GROUP_MSG_NOT_INVITED = 0xd,
    GROUP_MSG_ALREADY_MEMBER = 0xe,
    GROUP_MSG_JOIN_FAILED_MISSION = 0xf,   // the other player has a group mission
    GROUP_MSG_GROUP_NOW_FULL = 0x10,
    GROUP_MSG_NOT_IN_GROUP = 0x12,
    GROUP_MSG_PLAYER_DIED = 0x14,         // Server_BroadcastGroupControl from EqObj::destroy
};
