// The exported CPlayerGroup class: membership, invites, group chat and group mission state.
//
// Retail: Server.dll, class CPlayerGroup.

#include "../include/server_pub.h"
#include "../include/common_net.h"
#include "../include/common_physys.h"
#include "../include/server_playerdata.h"
#include "../include/server_savefile.h" // Server_AccountDirName / Server_GetAccountsRoot (FUN_06d49f60)
#include "../include/common_ini.h"
#include "../include/common_misc.h"
#include "../include/server_sysdb.h"
#include "../include/server_gameobject.h" // GameObject's +0x154..+0x160 slots (StarSystem::RemovePlayer/unload)
#include "../include/server_basedb.h"
#include "../include/rpc_iclient.h"
#include "../include/rpc_iclient_args.h" // ServerSetReputationInfo / PayloadServerActivateObject (AddPlayer MP walk)
#include "../include/md5hash.h"      // MD5HASH_API: Server exports its implicit members like retail
#include "server_internal.h"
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

// Forward declaration for IClient (defined in rpc_iclient.h)
class IClient;

// Retail FUN_06d43650(msgId, payload) is a controller BROADCAST (retail 0x06d44080);
// Server_ControllerDispatch (server_dlls.cpp, server_controller.h) is that walk.

// Retail reaches IServerImpl members through the exported `Server` object; this file takes
// the same object from GetServerInterface() / GetChatServerInterface() (Server + 4).

// .data:DAT_06d9042c -- the channel CPlayerGroup::DeliverChat stamps on every copy,
// 0x00010003 (CRT initializer 0x06d5b190), the group chat channel.
static const unsigned int DELIVER_CHAT_SOURCE_ID = 0x00010003;

// ===========================================================================
// CPlayerGroup class implementation
// ===========================================================================

// .data:06d90400, the protected static CPlayerGroup::s_GroupIDToGroupPtrMap (export ordinal
// 508).
CPlayerGroup::GroupMapType CPlayerGroup::s_GroupIDToGroupPtrMap;

// .data:06d90450: the ctor pre-increments and the dtor gives the id back when it was the
// last one handed out.
unsigned int CPlayerGroup::s_UIGroupID = 0;

// CPlayerGroup::CPlayerGroup -- retail 0x06d5b320, ordinal 7.
CPlayerGroup::CPlayerGroup() {
    m_GroupID = ++s_UIGroupID;
    s_GroupIDToGroupPtrMap[m_GroupID] = this;
}

// Copy ctor (0x06ce1100, ordinal 6) and operator= (0x06ce1280, ordinal 26): exported, never
// called inside Server.dll. The copy is NOT registered in s_GroupIDToGroupPtrMap.
CPlayerGroup::CPlayerGroup(const CPlayerGroup& other) {
    m_GroupID = other.m_GroupID;
    m_Members = other.m_Members;
    m_Invites = other.m_Invites;
}

CPlayerGroup& CPlayerGroup::operator=(const CPlayerGroup& other) {
    if (this != &other) {
        m_GroupID = other.m_GroupID;
        m_Members = other.m_Members;
        m_Invites = other.m_Invites;
    }
    return *this;
}

// CPlayerGroup::~CPlayerGroup -- retail 0x06d5b440, ordinal 20.
CPlayerGroup::~CPlayerGroup() {
    if (m_GroupID == s_UIGroupID) {
        --s_UIGroupID;
    }
    s_GroupIDToGroupPtrMap.erase(m_GroupID);
}

// CPlayerGroup::FromGroupID -- retail 0x06d5b5c0, ordinal 138.
CPlayerGroup* CPlayerGroup::FromGroupID(unsigned int groupID) {
    GroupMapType::iterator it = s_GroupIDToGroupPtrMap.find(groupID);
    if (it != s_GroupIDToGroupPtrMap.end()) {
        return it->second;
    }
    return nullptr;
}

// CPlayerGroup::AddMember -- retail .text:06d5b610, ordinal 53. Every member and the joiner
// learn about each other (group message 6). The group's mission is the first member's
// non-zero +0x408 (and, in a separate scan, +0x40c); a joiner without a mission, or joining
// a group with one, takes the group's, otherwise the joiner's mission goes to every member.
// Then the member is added, the group id sent and stamped on the joiner's CShip, and the
// system told (StarSystem::SendGroupChange, FUN_06d0f1c0). No IsFull test (the callers do
// it) and no interface null tests. FUN_06d006c0 is Server_LookupGameObject here.
bool CPlayerGroup::AddMember(unsigned int playerID) {
    PlayerData& joiner = g_Players[playerID];                                 // raw, no guard

    std::set<unsigned int>::const_iterator it;
    for (it = m_Members.begin(); it != m_Members.end(); ++it) {
        GroupMsgPayload payload;
        payload.msgType = (unsigned int)BaseGroupMessage::MEMBER_JOINED;    // 6
        payload.param = MakeChatID(playerID);
        g_ChatClientInterface->SendCommonChatMsg(ChatID(MakeChatID(*it)), ChatID(GROUP_CHAT_SOURCE_ID),
                                                  sizeof(payload), &payload);
    }
    for (it = m_Members.begin(); it != m_Members.end(); ++it) {
        GroupMsgPayload payload;
        payload.msgType = (unsigned int)BaseGroupMessage::MEMBER_JOINED;    // 6
        payload.param = MakeChatID(*it);
        g_ChatClientInterface->SendCommonChatMsg(ChatID(MakeChatID(playerID)), ChatID(GROUP_CHAT_SOURCE_ID),
                                                  sizeof(payload), &payload);
    }

    unsigned int groupMission = 0;
    for (it = m_Members.begin(); it != m_Members.end(); ++it) {
        if (g_Players[*it].m_GroupMissionID != 0) {
            groupMission = g_Players[*it].m_GroupMissionID;
            break;
        }
    }
    unsigned int groupSetBy = 0;
    for (it = m_Members.begin(); it != m_Members.end(); ++it) {
        if (g_Players[*it].m_GroupMissionSetBy != 0) {
            groupSetBy = g_Players[*it].m_GroupMissionSetBy;
            break;
        }
    }

    unsigned int const joinerMission = joiner.m_GroupMissionID;
    if (joinerMission == 0 || groupMission != 0) {
        joiner.m_GroupMissionID = groupMission;
        joiner.m_GroupMissionSetBy = groupSetBy;
        g_ClientInterface->SendServerMiscObjUpdateMission(playerID, groupMission, groupSetBy);
    } else {
        unsigned int const joinerSetBy = joiner.m_GroupMissionSetBy;
        for (it = m_Members.begin(); it != m_Members.end(); ++it) {
            PlayerData& member = g_Players[*it];
            member.m_GroupMissionID = joinerMission;
            member.m_GroupMissionSetBy = joinerSetBy;
            g_ClientInterface->SendServerMiscObjUpdateMission(*it, joinerMission, joinerSetBy);
        }
    }

    m_Members.insert(playerID);
    g_Players.SendGroupID(playerID, m_GroupID);
    joiner.m_GroupPtr = this;
    unsigned int joinEvent = playerID;
    Server_ControllerDispatch(0, pub::Controller::Message::GROUP_MEMBER_JOINED, &joinEvent);

    // Stamp the group on the joiner's ship.
    CSrvGameObject* const shipObj = Server_LookupGameObject(joiner.m_ShipObjectID);
    if (shipObj == nullptr)
        return true;
    CObject const* const cobj = shipObj->Cobject();
    if (cobj == nullptr)
        return true;
    if (!IsObjectClass(cobj, CObject::CLASS_SHIP))
        return true;
    const_cast<CShip*>(static_cast<CShip const*>(cobj))->m_GroupID = m_GroupID;
    SysDB::SysMapType::iterator system = SysDB::g_SysMap.find(joiner.m_SystemID);
    if (system != SysDB::g_SysMap.end())
        system->second.SendGroupChange(joiner.m_ShipObjectID);
    return true;
}

// CPlayerGroup::DelMember -- retail .text:06d5b920, ordinal 96. The controller event goes out
// BEFORE the erase; the remaining members get message 8, the leaver 7; the leaver's mission
// is cleared and an empty objectives record sent (the id BY ADDRESS); then the group id is
// cleared and unstamped from the leaver's CShip as in AddMember. No interface null tests.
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
        payload.msgType = (unsigned int)BaseGroupMessage::MEMBER_LEFT;      // 8
        payload.param = MakeChatID(playerID);
        g_ChatClientInterface->SendCommonChatMsg(ChatID(MakeChatID(*it)), ChatID(GROUP_CHAT_SOURCE_ID),
                                                  sizeof(payload), &payload);
    }
    {
        GroupMsgPayload payload;
        payload.msgType = (unsigned int)BaseGroupMessage::MEMBER_REMOVED_FROM_GROUP; // 7
        payload.param = MakeChatID(playerID);
        g_ChatClientInterface->SendCommonChatMsg(ChatID(MakeChatID(playerID)), ChatID(GROUP_CHAT_SOURCE_ID),
                                                  sizeof(payload), &payload);
    }

    leaver.m_GroupMissionID = 0;
    leaver.m_GroupMissionSetBy = 0;
    g_ClientInterface->SendServerMiscObjUpdateMission(playerID, 0, 0);

    ServerSetMissionObjectivesInfo noObjectives;
    noObjectives.missionID = 0;
    noObjectives.entries = nullptr;
    noObjectives.count = 0;
    noObjectives.missionType = 0;
    g_ClientInterface->SendServerSetMissionObjectives(playerID, noObjectives);

    g_Players.SendGroupID(playerID, 0);
    leaver.m_GroupPtr = nullptr;

    // Clear the group on the leaver's ship.
    CSrvGameObject* const shipObj = Server_LookupGameObject(leaver.m_ShipObjectID);
    if (shipObj == nullptr)
        return true;
    CObject const* const cobj = shipObj->Cobject();
    if (cobj == nullptr)
        return true;
    if (!IsObjectClass(cobj, CObject::CLASS_SHIP))
        return true;
    const_cast<CShip*>(static_cast<CShip const*>(cobj))->m_GroupID = 0;
    SysDB::SysMapType::iterator system = SysDB::g_SysMap.find(leaver.m_SystemID);
    if (system != SysDB::g_SysMap.end())
        system->second.SendGroupChange(leaver.m_ShipObjectID);
    return true;
}

// CPlayerGroup::IsMember -- retail 0x06d5bb90, ordinal 316.
bool CPlayerGroup::IsMember(unsigned int playerID) {
    return m_Members.find(playerID) != m_Members.end();
}

// CPlayerGroup::AddInvite -- retail 0x06d5bbf0, ordinal 52: always true, no invite cap.
bool CPlayerGroup::AddInvite(unsigned int playerID) {
    m_Invites.insert(playerID);
    return true;
}

// CPlayerGroup::DelInvite -- retail 0x06d5bc90, ordinal 95.
bool CPlayerGroup::DelInvite(unsigned int playerID) {
    std::set<unsigned int>::iterator it = m_Invites.find(playerID);
    if (it == m_Invites.end()) {
        return false;
    }
    m_Invites.erase(it);
    return true;
}

// CPlayerGroup::IsInvited -- retail 0x06d5bd00, ordinal 315.
bool CPlayerGroup::IsInvited(unsigned int playerID) {
    return m_Invites.find(playerID) != m_Invites.end();
}

// GetMemberCount (RVA 0x7bb80), GetInviteCount (0x7bcf0), GetID (0x10f0), IsFull (0x10e0).
// All four are QAE, i.e. NOT const (const would change the exported mangled name).
unsigned int CPlayerGroup::GetMemberCount() { return (unsigned int)m_Members.size(); }
unsigned int CPlayerGroup::GetInviteCount() { return (unsigned int)m_Invites.size(); }
unsigned int CPlayerGroup::GetID() { return m_GroupID; }
bool CPlayerGroup::IsFull() { return m_Members.size() >= 8; }

// CPlayerGroup::HandleClientLogout -- retail 0x06d5bd60, ordinal 299. An empty group deletes
// itself (scalar deleting destructor).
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

// CPlayerGroup::SendGroup -- retail 0x06d5bdc0, ordinal 402: FUN_06d190d0 per member, the
// 8-byte control block on the group-control channel. No null test on the IChatClient.
void CPlayerGroup::SendGroup(BaseGroupMessage::Type msgType, unsigned int param) {
    std::set<unsigned int>::const_iterator it = m_Members.begin();
    for (; it != m_Members.end(); ++it) {
        GroupMsgPayload payload;
        payload.msgType = (unsigned int)msgType;
        payload.param = param;
        g_ChatClientInterface->SendCommonChatMsg(ChatID(MakeChatID(*it)), ChatID(GROUP_CHAT_SOURCE_ID),
                                                  sizeof(payload), &payload);
    }
}

// CPlayerGroup::SendChat -- retail .text:06d5be60 (cdecl, `this` on the stack,
// ?SendChat@CPlayerGroup@@QAAXHPBGZZ). The vswprintf is unbounded, as in retail. The first
// int is the StyleNode style FUN_06d18ea0 renders with, not a sender id.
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

// CPlayerGroup::DeliverChat -- retail 0x06d5bf20. MsgType is the BYTE SIZE and MsgData the
// encoded RDL buffer (the one caller is SubmitChat's group branch). No null check on the
// IChatClient, which retail reloads per member.
void CPlayerGroup::DeliverChat(unsigned long msgType, const void* msgData) {
    std::set<unsigned int>::const_iterator it = m_Members.begin();
    for (; it != m_Members.end(); ++it) {
        g_ChatClientInterface->SendCommonChatMsg(ChatID(MakeChatID(*it)), ChatID(DELIVER_CHAT_SOURCE_ID),
                                                  msgType, msgData);
    }
}

// CPlayerGroup::SetMissionObjectives -- retail 0x06d5bfd0: IClient slot 72
// (FLPACKET_SERVER_SETMISSIONOBJECTIVES) per member, the member id passed by reference to
// the set node's own value; no IClient null test. CMissionObjectives IS the 0x40-byte
// ServerSetMissionObjectivesInfo (rpc_iclient_args.h); server_pub.h still declares it
// as a one-pointer placeholder, so the reference is reinterpreted.
void CPlayerGroup::SetMissionObjectives(MissionObjectives& objs) {
    std::set<unsigned int>::const_iterator it = m_Members.begin();
    for (; it != m_Members.end(); ++it) {
        g_ClientInterface->SendServerSetMissionObjectives(
            *it, reinterpret_cast<const ServerSetMissionObjectivesInfo&>(objs));
    }
}

// CPlayerGroup::SetMissionMessage -- retail 0x06d5c050: IClient slot 70
// (FLPACKET_SERVER_SET_MISSION_MESSAGE), same shape as SetMissionObjectives.
void CPlayerGroup::SetMissionMessage(SetMissionMessageInfo& msg) {
    std::set<unsigned int>::const_iterator it = m_Members.begin();
    for (; it != m_Members.end(); ++it) {
        g_ClientInterface->SendServerSetMissionMessage(*it, msg);
    }
}

// CPlayerGroup::StoreMemberList -- retail 0x06d5c0d0, ordinal 455. Does NOT clear the vector
// first.
void CPlayerGroup::StoreMemberList(std::vector<unsigned int>& outMembers) {
    std::set<unsigned int>::const_iterator it = m_Members.begin();
    for (; it != m_Members.end(); ++it) {
        outMembers.push_back(*it);
    }
}

// CPlayerGroup::RewardMembers -- retail .text:06d5c2b0, ordinal 389: PlayerData::AdjustCash
// (bCountEarned = true) on every member, indexed raw.
void CPlayerGroup::RewardMembers(int amount) {
    std::set<unsigned int>::const_iterator it = m_Members.begin();
    for (; it != m_Members.end(); ++it) {
        g_Players[*it].AdjustCash(amount, true);
    }
}

// CPlayerGroup::GetMissionID (0x06d5c330, ordinal 216) / GetMissionSetBy (0x06d5c3b0,
// ordinal 217): the mission is not stored on the group; both return the first member's
// non-zero +0x408 / +0x40c, indexing Players raw.
unsigned int CPlayerGroup::GetMissionID() {
    std::set<unsigned int>::const_iterator it = m_Members.begin();
    for (; it != m_Members.end(); ++it) {
        if (g_Players[*it].m_GroupMissionID != 0) {
            return g_Players[*it].m_GroupMissionID;
        }
    }
    return 0;
}

unsigned int CPlayerGroup::GetMissionSetBy() {
    std::set<unsigned int>::const_iterator it = m_Members.begin();
    for (; it != m_Members.end(); ++it) {
        if (g_Players[*it].m_GroupMissionSetBy != 0) {
            return g_Players[*it].m_GroupMissionSetBy;
        }
    }
    return 0;
}

// CPlayerGroup::SetMissionID -- retail 0x06d5c430, ordinal 423: every member's mission, then
// IClient slot 114. Raw Players index, no interface null test.
void CPlayerGroup::SetMissionID(unsigned int missionID, unsigned int setBy) {
    std::set<unsigned int>::const_iterator it = m_Members.begin();
    for (; it != m_Members.end(); ++it) {
        PlayerData& player = g_Players[*it];
        player.m_GroupMissionID = missionID;
        player.m_GroupMissionSetBy = setBy;
        g_ClientInterface->SendServerMiscObjUpdateMission(*it, missionID, setBy);
    }
}

// CPlayerGroup::GetMember -- retail 0x06d5c4c0, ordinal 213; the one accessor retail declares
// const (QBE).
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
