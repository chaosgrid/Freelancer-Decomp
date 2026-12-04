// BaseGroupMessage::Type: the first dword of a group-chat control message, shared by the server
// that sends most of them and the client that sends the first three and shows the rest.
//
// Retail: Server.dll (the type name from the export CPlayerGroup::SendGroup), Freelancer.exe.

#pragma once

// The first dword of a group-chat control message: an 8-byte record {type, player} sent with
// FLPACKET_COMMON_CHAT_MSG to or from the group pseudo-id 0x00010004 (GGroupChatSourceId).
// The client sends INVITE / LEAVE / JOIN (NNGroupSendWireMessage, the accept and leave buttons);
// the server answers each with one of the rest (ChatGroup_Invite / _Join / _Leave, FUN_06d19f20
// / FUN_06d1a2e0 / FUN_06d1a6b0), CPlayerGroup sends 6 / 7 / 8 (FUN_06d190d0) and
// Server_BroadcastGroupControl 0x14. The client's handler FUN_00463630 (NNGroupControl.cpp)
// treats 0 / 1 / 2 arriving at a client as an error and prints a chat line for each of the rest.
namespace BaseGroupMessage {
    enum Type {
        INVITE = 0,                     // client -> server: invite the player in the second dword
                                        // (HUD_Target's invite command)
        LEAVE = 1,                      // client -> server: leave the group (own connection id)
        JOIN = 2,                       // client -> server: accept the invitation of that player
        INVITE_SENT = 3,                // to the inviter
        INVITE_RECEIVED = 4,            // to the invitee; the client queues it as a request
        JOINED_GROUP = 5,               // to the joiner
        MEMBER_JOINED = 6,              // CPlayerGroup::AddMember, to every member
        MEMBER_REMOVED_FROM_GROUP = 7,  // CPlayerGroup::DelMember, to the removed player
        MEMBER_LEFT = 8,                // CPlayerGroup::DelMember, to every remaining member
        CANNOT_INVITE_SELF = 9,
        GROUP_FULL = 0xa,
        ALREADY_IN_YOUR_GROUP = 0xb,
        CANNOT_JOIN_OWN_GROUP = 0xc,
        NOT_INVITED = 0xd,
        ALREADY_MEMBER = 0xe,
        JOIN_FAILED_MISSION = 0xf,      // the other player has a group mission; with the
                                        // receiver's own id the client shows "abort mission"
        GROUP_NOW_FULL = 0x10,
        NOT_IN_GROUP = 0x12,
        PLAYER_DIED = 0x14,             // Server_BroadcastGroupControl from EqObj::destroy
    };
}
