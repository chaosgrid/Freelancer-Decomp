// The multiplayer group and trade request window: it lists the incoming group and trade requests
// with their accept and decline buttons.
//
// One instance: ChatInit builds it through the "NN_GroupControl" window factory and keeps it in
// g_ChatGroupControl.
//
// Retail: freelancer.exe, Client\nn\NN_Chat.cpp, class NN_GroupControl.

#pragma once

#include "NeuroNet/Chat/ChatInit.h"
#include "Interface/WinControl.h"

#include <list>
#include <set>

class CRichTextWin;
class CRichTextWireButtonControl;

// One pending request.
struct NNGroupRequest
{
    int TimestampMs;    // clock()/1000*1000 when it arrived
    ChatID From;
    unsigned ShipID;    // 0 = group invitation, else the trading ship's object id
};

// The 25 texts of CNNGroupControl::m_Texts, in the original's order. Create loads each with its
// style and IDS.
enum NNGroupText
{
    NN_GROUP_TEXT_LEAVE_GROUP = 0,
    NN_GROUP_TEXT_INVITE_FROM,
    NN_GROUP_TEXT_TRADE_FROM,
    NN_GROUP_TEXT_ACCEPT,
    NN_GROUP_TEXT_DECLINE,
    NN_GROUP_TEXT_ACCEPT_TRADE,
    NN_GROUP_TEXT_DECLINE_TRADE,
    NN_GROUP_TEXT_NO_INVITATIONS,
    NN_GROUP_TEXT_INVITE_SENT,
    NN_GROUP_TEXT_JOINED_GROUP,
    NN_GROUP_TEXT_NEW_MEMBER,
    NN_GROUP_TEXT_LEFT_GROUP,
    NN_GROUP_TEXT_MEMBER_LEFT,
    NN_GROUP_TEXT_ABORT_MISSION,
    NN_GROUP_TEXT_JOIN_FAILED_MISSION,
    NN_GROUP_TEXT_CANNOT_INVITE_SELF,
    NN_GROUP_TEXT_GROUP_FULL,
    NN_GROUP_TEXT_ALREADY_IN_YOUR_GROUP,
    NN_GROUP_TEXT_CANNOT_JOIN_OWN_GROUP,
    NN_GROUP_TEXT_NOT_INVITED,
    NN_GROUP_TEXT_ALREADY_MEMBER,
    NN_GROUP_TEXT_GROUP_NOW_FULL,
    NN_GROUP_TEXT_NOT_IN_GROUP,
    NN_GROUP_TEXT_PLAYER_DIED,
    NN_GROUP_TEXT_ATTENTION_REQUIRED,
    NN_GROUP_TEXT_COUNT
};

class CNNGroupControl : public CWinControl
{
public:
    CNNGroupControl();
    ~CNNGroupControl() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void UpdateInactive() override;
    bool ProcessMessage(unsigned msg, unsigned a, unsigned b) override;
    // WIN_NOTIFY_CLICK: a child button clicked
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // Stores the table, then RefreshRequestDisplay.
    void SetChannelTable(ChatChannelTable* table);
    // Shows and activates control. Create calls it on m_BtnDecline.
    static void ShowControl(CWin3D* control);
    // Show the oldest request (or "no invitations") and the buttons that go
    // with it.
    void RefreshRequestDisplay();
    // A trade request from the ship shipID (ChatGroupTradeRequestReceived).
    void AddTradeRequest(unsigned shipID);
    // The group wire message (ChatDispatchIncoming, channel {4, 1}).
    void HandleInviteMessage(void const* buffer, unsigned sizeBytes);

    std::set<unsigned> const& GetGroupMembers() const { return m_GroupMembers; }
    // Both the member set and the request list emptied.
    void ClearMembersAndRequests();
    // The first request of ShipID (a non-zero one) erased and the request display refreshed;
    // nothing when there is none.
    void RemoveTradeRequest(unsigned shipID);

private:
    // The chat's channel table.
    ChatChannelTable* m_ChannelTable;
    // The table generation last shown.
    int m_ChannelTableGeneration;
    // The ChatID of the request on show (CHAT_ID_NONE when none).
    ChatID m_ShownFrom;
    // Its ship id (0: a group invitation, else a trade request).
    unsigned m_ShownShipID;
    // The original has an int here that the constructor zeroes; nothing reads it.
    // The local player's group, keyed by ChatID::ID.
    std::set<unsigned> m_GroupMembers;
    // Pending requests, oldest first.
    std::list<NNGroupRequest> m_Requests;
    RenderDisplayList m_Texts[NN_GROUP_TEXT_COUNT];
    CWinControl* m_BtnClose;
    CWinControl* m_BtnLeave;
    CRichTextWireButtonControl* m_BtnAccept;
    CRichTextWireButtonControl* m_BtnDecline;
    CRichTextWin* m_RequestDisplay;
    CRichTextWin* m_AttentionTitle;

private:
    CNNGroupControl(CNNGroupControl const&) = delete;
    CNNGroupControl& operator=(CNNGroupControl const&) = delete;
};

// Sends one group-channel record {opcode, player's low word} from this player (SubmitChat to
// CHAT_ID_GROUP_INVITE, system id -1); nothing without a chat server. Caller: the target HUD's
// invite command (BaseGroupMessage::INVITE with the target's owner). CNNGroupControl::SetProperty
// builds the same record for BaseGroupMessage::LEAVE and BaseGroupMessage::JOIN.
void NNGroupSendWireMessage(unsigned opcode, ChatID player);
