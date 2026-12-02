// The multiplayer group and trade request window: it lists the incoming group and trade requests
// with their accept and decline buttons.
//
// One instance: ChatInit (FUN_004690c0) builds it through WINFACTORY<NN_GroupControl> DAT_0066d8f4
// ("NN_GroupControl", create FUN_0046c000, operator_new(0x4a4)) and keeps it in DAT_0066da84
// (g_ChatGroupControl).
//
// Retail: freelancer.exe, Client\nn\NN_Chat.cpp, class NN_GroupControl.

#pragma once

// vftable 0x005cf124 (45 slots), scalar deleting dtor FUN_00460090; slot 10 LAB_00460540 only
// jumps to WinControl::Destroy. The IDataViewOwner face at +0x7c keeps WinControl's two entries.
//
// Layout (ctor FUN_0045fd70):
//   +0x000 WinControl (0x32c)
//   +0x32c ChatChannelTable* (FUN_00460520; the chat's DAT_0066da7c)
//   +0x330 the table generation last shown
//   +0x334 CHAT_ID of the request on show (CHAT_ID_NONE when none)
//   +0x338 its ship id (0: a group invitation, else a trade request)
//   +0x33c dword, ctor 0, no other access in the listing
//   +0x340 set<CHAT_ID> -- the local player's group (0x14 VC6 tree; ctor FUN_0046d100)
//   +0x354 list<NNGroupRequest> -- pending requests, oldest first (FUN_00489f40 sentinel)
//   +0x360 .. +0x480  25 RenderDisplayList texts (NNGroupText)
//   +0x48c m_BtnClose, +0x490 m_BtnLeave, +0x494 m_BtnAccept, +0x498 m_BtnDecline,
//   +0x49c RichTextWin "m_RequestDisplay", +0x4a0 RichTextWin "m_AttentionTitle"
//   size 0x4a4

#include "NeuroNet/Chat/chat_init.h"
#include "Interface/wincontrol_base.h"

#include <list>
#include <set>

class CRichTextWin;
class CRichTextWireButtonControl;

// One pending request -- the VC6 list node's value (+0x08 .. +0x10).
struct NNGroupRequest
{
    int timestampMs;    // +0x08 clock()/1000*1000 when it arrived
    ChatID from;       // +0x0c
    unsigned shipID;    // +0x10 0 = group invitation, else the trading ship's object id
};

// The 25 texts at +0x360 + 0xc * index, in address order. FUN_00460550 loads them.
enum NNGroupText
{
    NN_GROUP_TEXT_LEAVE_GROUP = 0,         // +0x360 style 0x828b, IDS 0x60020
    NN_GROUP_TEXT_INVITE_FROM,             // +0x36c IDS 0x60064
    NN_GROUP_TEXT_TRADE_FROM,              // +0x378 IDS 0x6006f
    NN_GROUP_TEXT_ACCEPT,                 // +0x384 style 0x828b, IDS 0x60013
    NN_GROUP_TEXT_DECLINE,                // +0x390 style 0x828b, IDS 0x6001a
    NN_GROUP_TEXT_ACCEPT_TRADE,            // +0x39c style 0x828b, IDS 0x60014
    NN_GROUP_TEXT_DECLINE_TRADE,           // +0x3a8 style 0x828b, IDS 0x6001b
    NN_GROUP_TEXT_NO_INVITATIONS,          // +0x3b4 style 0x9ca4, IDS 0x6006d
    NN_GROUP_TEXT_INVITE_SENT,             // +0x3c0 style 0x3ea8, IDS 0x60065
    NN_GROUP_TEXT_JOINED_GROUP,            // +0x3cc style 0x3ea8, IDS 0x60067
    NN_GROUP_TEXT_NEW_MEMBER,              // +0x3d8 style 0x3ea8, IDS 0x60066
    NN_GROUP_TEXT_LEFT_GROUP,              // +0x3e4 style 0x3ea8, IDS 0x60069
    NN_GROUP_TEXT_MEMBER_LEFT,             // +0x3f0 style 0x3ea8, IDS 0x60068
    NN_GROUP_TEXT_ABORT_MISSION,           // +0x3fc style 0x3ea8, IDS 0x60060
    NN_GROUP_TEXT_JOIN_FAILED_MISSION,      // +0x408 style 0x3ea8, IDS 0x60061
    NN_GROUP_TEXT_CANNOT_INVITE_SELF,       // +0x414 style 0x3ea8, IDS 0x6005b
    NN_GROUP_TEXT_GROUP_FULL,              // +0x420 style 0x3ea8, IDS 0x60059
    NN_GROUP_TEXT_ALREADY_IN_YOUR_GROUP,     // +0x42c style 0x3ea8, IDS 0x6005a
    NN_GROUP_TEXT_CANNOT_JOIN_OWN_GROUP,     // +0x438 style 0x3ea8, IDS 0x6005e
    NN_GROUP_TEXT_NOT_INVITED,             // +0x444 style 0x3ea8, IDS 0x60062
    NN_GROUP_TEXT_ALREADY_MEMBER,          // +0x450 style 0x3ea8, IDS 0x6005d
    NN_GROUP_TEXT_GROUP_NOW_FULL,           // +0x45c style 0x3ea8, IDS 0x6005c
    NN_GROUP_TEXT_NOT_IN_GROUP,             // +0x468 style 0x3ea8, IDS 0x6005f
    NN_GROUP_TEXT_PLAYER_DIED,             // +0x474 style 0x3ea8, IDS 0x60051
    NN_GROUP_TEXT_ATTENTION_REQUIRED,      // +0x480 IDS 0x60012
    NN_GROUP_TEXT_COUNT
};

class CNNGroupControl : public CWinControl
{
public:
    // FUN_0045fd70
    CNNGroupControl();
    // FUN_00460170
    ~CNNGroupControl() override;

    // slot 9 FUN_00460550 (RET 8)
    bool Create(CWin3D* newParent, void* data) override;
    // slot 11 FUN_00462ba0
    void Update() override;
    // slot 12 LAB_00462ab0
    void UpdateInactive() override;
    // slot 23 FUN_00462a40 (RET 0xc) -- 0xef01 / 0xef02
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    // slot 42 LAB_00462bd0 (RET 0xc) -- 0x26, a child button clicked
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // FUN_00460520 (RET 4) -- +0x32c = Table, then FUN_00462e30.
    void SetChannelTable(ChatChannelTable* table);
    // FUN_00462a30 (thiscall on a control) -- Flags |= 3. Create calls it on m_BtnDecline.
    static void ShowControl(CWin3D* control);
    // FUN_00462e30 -- show the oldest request (or "no invitations") and the buttons that go
    // with it.
    void RefreshRequestDisplay();
    // FUN_004632f0 (RET 4) -- a trade request from the ship ShipId (ChatGroupTradeRequestReceived).
    void AddTradeRequest(unsigned shipID);
    // FUN_00463630 (RET 8) -- the group wire message (ChatDispatchIncoming, channel {4, 1}).
    void HandleInviteMessage(void const* buffer, unsigned sizeBytes);

    ChatChannelTable* m_ChannelTable;            // +0x32c
    int m_ChannelTableGeneration;                 // +0x330
    ChatID m_ShownFrom;                          // +0x334
    unsigned m_ShownShipID;                       // +0x338
    int Field_0x33c;                            // +0x33c ctor 0 (FUN_0045fd70); no other access
    std::set<unsigned> m_GroupMembers;            // +0x340 keyed by CHAT_ID::Id
    std::list<NNGroupRequest> m_Requests;        // +0x354
    RenderDisplayList m_Texts[NN_GROUP_TEXT_COUNT]; // +0x360
    CWinControl* m_BtnClose;                       // +0x48c
    CWinControl* m_BtnLeave;                       // +0x490
    CRichTextWireButtonControl* m_BtnAccept;       // +0x494
    CRichTextWireButtonControl* m_BtnDecline;      // +0x498
    CRichTextWin* m_RequestDisplay;                // +0x49c
    CRichTextWin* m_AttentionTitle;                // +0x4a0

private:
    CNNGroupControl(CNNGroupControl const&) = delete;
    CNNGroupControl& operator=(CNNGroupControl const&) = delete;
};

// The opcode of a group-channel record. The client sends 0 / 1 / 2 (NNGroupSendWireMessage,
// the accept and leave buttons); FUN_00463630 handles the answers the server sends (0 / 1 / 2
// arriving at a client is an error) and says what each one means in the chat line it prints.
enum GroupWireOpcode
{
    GROUP_OP_INVITE = 0,              // ask a player to join (HUD_Target's invite command)
    GROUP_OP_LEAVE = 1,               // leave the group (own connection id)
    GROUP_OP_ACCEPT = 2,              // accept the invitation
    GROUP_OP_INVITE_SENT = 3,
    GROUP_OP_INVITE_FROM = 4,          // an invitation arrived: queued as a request
    GROUP_OP_JOINED_GROUP = 5,
    GROUP_OP_NEW_MEMBER = 6,
    GROUP_OP_LEFT_GROUP = 7,
    GROUP_OP_MEMBER_LEFT = 8,
    GROUP_OP_CANNOT_INVITE_SELF = 9,
    GROUP_OP_GROUP_FULL = 0xa,
    GROUP_OP_ALREADY_IN_YOUR_GROUP = 0xb,
    GROUP_OP_CANNOT_JOIN_OWN_GROUP = 0xc,
    GROUP_OP_NOT_INVITED = 0xd,
    GROUP_OP_ALREADY_MEMBER = 0xe,
    GROUP_OP_ABORT_MISSION = 0xf,      // the player's own id: "abort mission"; another's: join failed (mission)
    GROUP_OP_GROUP_NOW_FULL = 0x10,
    GROUP_OP_NOT_IN_GROUP = 0x12,
    GROUP_OP_PLAYER_DIED = 0x14
};

// FUN_0045e360 (cdecl) -- one 8-byte group-channel record {Opcode, Player's low word} from this
// player (g_ChatServer SubmitChat to CHAT_ID_GROUP_INVITE, system id -1); nothing without a chat
// server. Caller: HUD_Target's invite command 0xc9 (opcode 0 with the target's owner). LAB_00462bd0 builds the same record inline for opcodes 1 and 2.
void NNGroupSendWireMessage(unsigned opcode, ChatID player);
