// The exported CPlayerGroup class: membership, invites, group chat and group mission state.
//
// Retail: Server.dll, class CPlayerGroup.

#include "Server/Pub.h"
#include "Server/Controller.h"
#include "Server/PlayerDB.h"
#include "Common/PhySys.h"
#include "Server/PlayerData.h"
#include "SaveGame.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Server/StarSystem.h"
#include "Space/SrvGameObject.h"
#include "GF/BaseDB.h"
#include "RPC/IClient.h"
#include "RPC/IClientArgs.h"
#include "DALib/MD5Hash.h"      // MD5HASH_API: Server exports its implicit members, as the original does
#include "ServerInternal.h"
#include <windows.h>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <string>
#include <vector>
#include <list>
#include <set>
#include <io.h>
#include <wchar.h>
#include <stdarg.h>

// Forward declaration for IClient (defined in IClient.h)
class IClient;

// Controller events go out through Server_ControllerDispatch (Dlls.cpp, Controller.h), the
// broadcast to every controller.

// Constants local to this file.
namespace
{
    // The channel CPlayerGroup::DeliverChat stamps on every copy, the group chat channel.
    const unsigned int DELIVER_CHAT_SOURCE_ID = 0x00010003;
} // namespace

// ===========================================================================
// CPlayerGroup class implementation
// ===========================================================================

// Every constructed group registers itself here under its ID.
CPlayerGroup::GroupMapType CPlayerGroup::s_GroupIDToGroupPtrMap;

// The constructor pre-increments and the destructor gives the ID back when it was the
// last one handed out.
unsigned int CPlayerGroup::s_UIGroupID = 0;

// Retail: 0x06d5b320
CPlayerGroup::CPlayerGroup() {
    m_GroupID = ++s_UIGroupID;
    s_GroupIDToGroupPtrMap[m_GroupID] = this;
}

// The copy constructor and operator= are exported and never called inside Server.dll.
// The copy is not registered in s_GroupIDToGroupPtrMap.
// Retail: 0x06ce1100
CPlayerGroup::CPlayerGroup(const CPlayerGroup& other) {
    m_GroupID = other.m_GroupID;
    m_Members = other.m_Members;
    m_Invites = other.m_Invites;
}

// Retail: 0x06ce1280
CPlayerGroup& CPlayerGroup::operator=(const CPlayerGroup& other) {
    if (this != &other) {
        m_GroupID = other.m_GroupID;
        m_Members = other.m_Members;
        m_Invites = other.m_Invites;
    }
    return *this;
}

// Retail: 0x06d5b440
CPlayerGroup::~CPlayerGroup() {
    if (m_GroupID == s_UIGroupID) {
        --s_UIGroupID;
    }
    s_GroupIDToGroupPtrMap.erase(m_GroupID);
}

// Retail: 0x06d5b5c0
CPlayerGroup* CPlayerGroup::FromGroupID(unsigned int groupID) {
    GroupMapType::iterator it = s_GroupIDToGroupPtrMap.find(groupID);
    if (it != s_GroupIDToGroupPtrMap.end()) {
        return it->second;
    }
    return nullptr;
}

// Every member and the joiner learn about each other (BaseGroupMessage::MEMBER_JOINED). The
// group's mission is the first member's non-zero GroupMissionID (and, in a separate scan,
// GroupMissionSetBy); a joiner without a mission, or joining a group with one, takes the
// group's, otherwise the joiner's mission goes to every member. Then the member is added,
// the group id sent and stamped on the joiner's CShip, and the system told
// (CStarSystem::SendGroupChange). No IsFull test (the callers do it) and no interface null
// tests.
// Retail: 0x06d5b610
bool CPlayerGroup::AddMember(unsigned int playerID) {
    PlayerData& joiner = g_Players[playerID];                                 // raw, no guard

    std::set<unsigned int>::const_iterator it;
    for (it = m_Members.begin(); it != m_Members.end(); ++it) {
        GroupMsgPayload payload;
        payload.MsgType = (unsigned int)BaseGroupMessage::MEMBER_JOINED;    // 6
        payload.Param = MakeChatID(playerID);
        g_ChatClientInterface->SendCommonChatMsg(ChatID(MakeChatID(*it)), ChatID(GROUP_CHAT_SOURCE_ID),
                                                  sizeof(payload), &payload);
    }
    for (it = m_Members.begin(); it != m_Members.end(); ++it) {
        GroupMsgPayload payload;
        payload.MsgType = (unsigned int)BaseGroupMessage::MEMBER_JOINED;    // 6
        payload.Param = MakeChatID(*it);
        g_ChatClientInterface->SendCommonChatMsg(ChatID(MakeChatID(playerID)), ChatID(GROUP_CHAT_SOURCE_ID),
                                                  sizeof(payload), &payload);
    }

    unsigned int groupMission = 0;
    for (it = m_Members.begin(); it != m_Members.end(); ++it) {
        if (g_Players[*it].GroupMissionID != 0) {
            groupMission = g_Players[*it].GroupMissionID;
            break;
        }
    }
    unsigned int groupSetBy = 0;
    for (it = m_Members.begin(); it != m_Members.end(); ++it) {
        if (g_Players[*it].GroupMissionSetBy != 0) {
            groupSetBy = g_Players[*it].GroupMissionSetBy;
            break;
        }
    }

    unsigned int const joinerMission = joiner.GroupMissionID;
    if (joinerMission == 0 || groupMission != 0) {
        joiner.SetGroupMission(groupMission, groupSetBy);
        g_ClientInterface->SendServerMiscObjUpdateMission(playerID, groupMission, groupSetBy);
    } else {
        unsigned int const joinerSetBy = joiner.GroupMissionSetBy;
        for (it = m_Members.begin(); it != m_Members.end(); ++it) {
            PlayerData& member = g_Players[*it];
            member.SetGroupMission(joinerMission, joinerSetBy);
            g_ClientInterface->SendServerMiscObjUpdateMission(*it, joinerMission, joinerSetBy);
        }
    }

    m_Members.insert(playerID);
    g_Players.SendGroupID(playerID, m_GroupID);
    joiner.Group = this;
    unsigned int joinEvent = playerID;
    Server_ControllerDispatch(0, pub::Controller::Message::GROUP_MEMBER_JOINED, &joinEvent);

    // Stamp the group on the joiner's ship.
    CSrvGameObject* const shipObj = Server_LookupGameObject(joiner.ShipObjectID);
    if (shipObj == nullptr)
        return true;
    CObject const* const cobj = shipObj->Cobject();
    if (cobj == nullptr)
        return true;
    if (!IsObjectClass(cobj, CObject::CLASS_SHIP))
        return true;
    const_cast<CShip*>(static_cast<CShip const*>(cobj))->GroupID = m_GroupID;
    SysDB::SysMapType::iterator system = SysDB::g_SysMap.find(joiner.SystemID);
    if (system != SysDB::g_SysMap.end())
        system->second.SendGroupChange(joiner.ShipObjectID);
    return true;
}

// The controller event goes out BEFORE the erase; the remaining members get
// BaseGroupMessage::MEMBER_LEFT, the leaver MEMBER_REMOVED_FROM_GROUP; the leaver's mission
// is cleared and an empty objectives record sent; then the group id is cleared and
// unstamped from the leaver's CShip as in AddMember. No interface null tests.
// Retail: 0x06d5b920
bool CPlayerGroup::DelMember(unsigned int playerID) {
    std::set<unsigned int>::iterator found = m_Members.find(playerID);
    if (found == m_Members.end())
        return false;

    unsigned int leaveEvent = playerID;
    Server_ControllerDispatch(0, pub::Controller::Message::GROUP_MEMBER_LEFT, &leaveEvent);
    m_Members.erase(found);

    PlayerData& leaver = g_Players[playerID];                                // raw, no guard

    std::set<unsigned int>::const_iterator it;
    for (it = m_Members.begin(); it != m_Members.end(); ++it) {
        GroupMsgPayload payload;
        payload.MsgType = (unsigned int)BaseGroupMessage::MEMBER_LEFT;      // 8
        payload.Param = MakeChatID(playerID);
        g_ChatClientInterface->SendCommonChatMsg(ChatID(MakeChatID(*it)), ChatID(GROUP_CHAT_SOURCE_ID),
                                                  sizeof(payload), &payload);
    }
    {
        GroupMsgPayload payload;
        payload.MsgType = (unsigned int)BaseGroupMessage::MEMBER_REMOVED_FROM_GROUP; // 7
        payload.Param = MakeChatID(playerID);
        g_ChatClientInterface->SendCommonChatMsg(ChatID(MakeChatID(playerID)), ChatID(GROUP_CHAT_SOURCE_ID),
                                                  sizeof(payload), &payload);
    }

    leaver.SetGroupMission(0, 0);
    g_ClientInterface->SendServerMiscObjUpdateMission(playerID, 0, 0);

    ServerSetMissionObjectivesInfo noObjectives;
    noObjectives.MissionID = 0;
    noObjectives.Entries = nullptr;
    noObjectives.Count = 0;
    noObjectives.MissionType = 0;
    g_ClientInterface->SendServerSetMissionObjectives(playerID, noObjectives);

    g_Players.SendGroupID(playerID, 0);
    leaver.Group = nullptr;

    // Clear the group on the leaver's ship.
    CSrvGameObject* const shipObj = Server_LookupGameObject(leaver.ShipObjectID);
    if (shipObj == nullptr)
        return true;
    CObject const* const cobj = shipObj->Cobject();
    if (cobj == nullptr)
        return true;
    if (!IsObjectClass(cobj, CObject::CLASS_SHIP))
        return true;
    const_cast<CShip*>(static_cast<CShip const*>(cobj))->GroupID = 0;
    SysDB::SysMapType::iterator system = SysDB::g_SysMap.find(leaver.SystemID);
    if (system != SysDB::g_SysMap.end())
        system->second.SendGroupChange(leaver.ShipObjectID);
    return true;
}

// Retail: 0x06d5bb90
bool CPlayerGroup::IsMember(unsigned int playerID) {
    return m_Members.find(playerID) != m_Members.end();
}

// Always true, no invite cap.
// Retail: 0x06d5bbf0
bool CPlayerGroup::AddInvite(unsigned int playerID) {
    m_Invites.insert(playerID);
    return true;
}

// Retail: 0x06d5bc90
bool CPlayerGroup::DelInvite(unsigned int playerID) {
    std::set<unsigned int>::iterator it = m_Invites.find(playerID);
    if (it == m_Invites.end()) {
        return false;
    }
    m_Invites.erase(it);
    return true;
}

// Retail: 0x06d5bd00
bool CPlayerGroup::IsInvited(unsigned int playerID) {
    return m_Invites.find(playerID) != m_Invites.end();
}

// GetMemberCount, GetInviteCount, GetID and IsFull are not const: const would change the
// exported mangled name.
// Retail: 0x06d5bb80
unsigned int CPlayerGroup::GetMemberCount() { return (unsigned int)m_Members.size(); }
// Retail: 0x06d5bcf0
unsigned int CPlayerGroup::GetInviteCount() { return (unsigned int)m_Invites.size(); }
// Retail: 0x06ce10f0
unsigned int CPlayerGroup::GetID() { return m_GroupID; }
// Retail: 0x06ce10e0
bool CPlayerGroup::IsFull() { return m_Members.size() >= 8; }

// An empty group deletes itself.
// Retail: 0x06d5bd60
void CPlayerGroup::HandleClientLogout(unsigned int playerID) {
    std::set<unsigned int>::iterator it = m_Invites.find(playerID);
    if (it != m_Invites.end()) {
        m_Invites.erase(it);
    }
    DelMember(playerID);
    if (m_Members.empty()) {
        delete this;
    }
}

// The 8-byte control block to each member on the group-control channel. No null test on
// the IChatClient.
// Retail: 0x06d5bdc0
void CPlayerGroup::SendGroup(BaseGroupMessage::Type msgType, unsigned int param) {
    std::set<unsigned int>::const_iterator it = m_Members.begin();
    for (; it != m_Members.end(); ++it) {
        GroupMsgPayload payload;
        payload.MsgType = (unsigned int)msgType;
        payload.Param = param;
        g_ChatClientInterface->SendCommonChatMsg(ChatID(MakeChatID(*it)), ChatID(GROUP_CHAT_SOURCE_ID),
                                                  sizeof(payload), &payload);
    }
}

// The vswprintf is unbounded, as in the original. The first int is the CStyleNode style
// Server_SendStyledChat renders with, not a sender id.
// Retail: 0x06d5be60
void CPlayerGroup::SendChat(int style, const wchar_t* msg, ...) {
    wchar_t formattedMsg[0x400];
    va_list args;
    va_start(args, msg);
    _vswprintf(formattedMsg, msg, args);
    va_end(args);

    std::set<unsigned int>::const_iterator it = m_Members.begin();
    for (; it != m_Members.end(); ++it) {
        Server_SendStyledChat((unsigned short)style, MakeChatID(*it),
                              L"%s", formattedMsg);
    }
}

// msgType is the BYTE SIZE and msgData the encoded RDL buffer (the one caller is
// SubmitChat's group branch). No null check on the IChatClient.
// Retail: 0x06d5bf20
void CPlayerGroup::DeliverChat(unsigned long msgType, const void* msgData) {
    std::set<unsigned int>::const_iterator it = m_Members.begin();
    for (; it != m_Members.end(); ++it) {
        g_ChatClientInterface->SendCommonChatMsg(ChatID(MakeChatID(*it)), ChatID(DELIVER_CHAT_SOURCE_ID),
                                                  msgType, msgData);
    }
}

// FLPACKET_SERVER_SETMISSIONOBJECTIVES per member; no IClient null test. MissionObjectives
// is the ServerSetMissionObjectivesInfo record (IClientArgs.h); Pub.h declares it as a
// one-pointer placeholder, so the reference is reinterpreted.
// Retail: 0x06d5bfd0
void CPlayerGroup::SetMissionObjectives(MissionObjectives& objs) {
    std::set<unsigned int>::const_iterator it = m_Members.begin();
    for (; it != m_Members.end(); ++it) {
        g_ClientInterface->SendServerSetMissionObjectives(
            *it, reinterpret_cast<const ServerSetMissionObjectivesInfo&>(objs));
    }
}

// FLPACKET_SERVER_SET_MISSION_MESSAGE per member, the same shape as SetMissionObjectives.
// Retail: 0x06d5c050
void CPlayerGroup::SetMissionMessage(SetMissionMessageInfo& msg) {
    std::set<unsigned int>::const_iterator it = m_Members.begin();
    for (; it != m_Members.end(); ++it) {
        g_ClientInterface->SendServerSetMissionMessage(*it, msg);
    }
}

// Does NOT clear the vector first.
// Retail: 0x06d5c0d0
void CPlayerGroup::StoreMemberList(std::vector<unsigned int>& outMembers) {
    std::set<unsigned int>::const_iterator it = m_Members.begin();
    for (; it != m_Members.end(); ++it) {
        outMembers.push_back(*it);
    }
}

// PlayerData::AdjustCash(amount, true) on every member, indexed raw.
// Retail: 0x06d5c2b0
void CPlayerGroup::RewardMembers(int amount) {
    std::set<unsigned int>::const_iterator it = m_Members.begin();
    for (; it != m_Members.end(); ++it) {
        g_Players[*it].AdjustCash(amount, true);
    }
}

// GetMissionID / GetMissionSetBy: the mission is not stored on the group; both return the
// first member's non-zero GroupMissionID / GroupMissionSetBy, indexing g_Players raw.
// Retail: 0x06d5c330
unsigned int CPlayerGroup::GetMissionID() {
    std::set<unsigned int>::const_iterator it = m_Members.begin();
    for (; it != m_Members.end(); ++it) {
        if (g_Players[*it].GroupMissionID != 0) {
            return g_Players[*it].GroupMissionID;
        }
    }
    return 0;
}

// Retail: 0x06d5c3b0
unsigned int CPlayerGroup::GetMissionSetBy() {
    std::set<unsigned int>::const_iterator it = m_Members.begin();
    for (; it != m_Members.end(); ++it) {
        if (g_Players[*it].GroupMissionSetBy != 0) {
            return g_Players[*it].GroupMissionSetBy;
        }
    }
    return 0;
}

// Every member's mission, then SendServerMiscObjUpdateMission. Raw g_Players index, no
// interface null test.
// Retail: 0x06d5c430
void CPlayerGroup::SetMissionID(unsigned int missionID, unsigned int setBy) {
    std::set<unsigned int>::const_iterator it = m_Members.begin();
    for (; it != m_Members.end(); ++it) {
        PlayerData& player = g_Players[*it];
        player.SetGroupMission(missionID, setBy);
        g_ClientInterface->SendServerMiscObjUpdateMission(*it, missionID, setBy);
    }
}

// The one accessor the original declares const.
// Retail: 0x06d5c4c0
unsigned int CPlayerGroup::GetMember(int index) const {
    if (index < 0 || (unsigned int)index >= m_Members.size()) {
        return 0;
    }
    std::set<unsigned int>::const_iterator it = m_Members.begin();
    for (int i = 0; i < index; ++i) {
        ++it;
    }
    return *it;
}
