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
#include "../include/server_gameobject.h" // GameObject's +0x154..+0x160 slots (StarSystem::remove_player/unload)
#include "../include/server_basedb.h"
#include "../include/rpc_iclient.h"
#include "../include/rpc_iclient_args.h" // FServerSetReputationInfo / FPayloadServerActivateObject (add_player MP walk)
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
static const unsigned int GDeliverChatSourceId = 0x00010003u;

// ===========================================================================
// CPlayerGroup class implementation
// ===========================================================================

// .data:06d90400, the protected static CPlayerGroup::s_GroupIDToGroupPtrMap (export ordinal
// 508).
CPlayerGroup::GroupMapType CPlayerGroup::s_GroupIDToGroupPtrMap;

// .data:06d90450: the ctor pre-increments and the dtor gives the id back when it was the
// last one handed out.
unsigned int CPlayerGroup::s_uiGroupID = 0;

// CPlayerGroup::CPlayerGroup -- retail 0x06d5b320, ordinal 7.
CPlayerGroup::CPlayerGroup() {
    m_GroupID = ++s_uiGroupID;
    s_GroupIDToGroupPtrMap[m_GroupID] = this;
}

// Copy ctor (0x06ce1100, ordinal 6) and operator= (0x06ce1280, ordinal 26): exported, never
// called inside Server.dll. The copy is NOT registered in s_GroupIDToGroupPtrMap.
CPlayerGroup::CPlayerGroup(const CPlayerGroup& Other) {
    m_GroupID = Other.m_GroupID;
    m_Members = Other.m_Members;
    m_Invites = Other.m_Invites;
}

CPlayerGroup& CPlayerGroup::operator=(const CPlayerGroup& Other) {
    if (this != &Other) {
        m_GroupID = Other.m_GroupID;
        m_Members = Other.m_Members;
        m_Invites = Other.m_Invites;
    }
    return *this;
}

// CPlayerGroup::~CPlayerGroup -- retail 0x06d5b440, ordinal 20.
CPlayerGroup::~CPlayerGroup() {
    if (m_GroupID == s_uiGroupID) {
        --s_uiGroupID;
    }
    s_GroupIDToGroupPtrMap.erase(m_GroupID);
}

// CPlayerGroup::FromGroupID -- retail 0x06d5b5c0, ordinal 138.
CPlayerGroup* CPlayerGroup::FromGroupID(unsigned int GroupId) {
    GroupMapType::iterator It = s_GroupIDToGroupPtrMap.find(GroupId);
    if (It != s_GroupIDToGroupPtrMap.end()) {
        return It->second;
    }
    return nullptr;
}

// CPlayerGroup::AddMember -- retail .text:06d5b610, ordinal 53. Every member and the joiner
// learn about each other (group message 6). The group's mission is the first member's
// non-zero +0x408 (and, in a separate scan, +0x40c); a joiner without a mission, or joining
// a group with one, takes the group's, otherwise the joiner's mission goes to every member.
// Then the member is added, the group id sent and stamped on the joiner's CShip, and the
// system told (StarSystem::send_group_change, FUN_06d0f1c0). No IsFull test (the callers do
// it) and no interface null tests. FUN_06d006c0 is Server_LookupGameObject here.
bool CPlayerGroup::AddMember(unsigned int PlayerId) {
    PlayerData& Joiner = Players[PlayerId];                                 // raw, no guard

    std::set<unsigned int>::const_iterator It;
    for (It = m_Members.begin(); It != m_Members.end(); ++It) {
        FGroupMsgPayload Payload;
        Payload.MsgType = (unsigned int)BaseGroupMessage::MemberJoined;    // 6
        Payload.Param = MakeChatId(PlayerId);
        g_pChatClientInterface->SendCommonChatMsg(CHAT_ID(MakeChatId(*It)), CHAT_ID(GGroupChatSourceId),
                                                  sizeof(Payload), &Payload);
    }
    for (It = m_Members.begin(); It != m_Members.end(); ++It) {
        FGroupMsgPayload Payload;
        Payload.MsgType = (unsigned int)BaseGroupMessage::MemberJoined;    // 6
        Payload.Param = MakeChatId(*It);
        g_pChatClientInterface->SendCommonChatMsg(CHAT_ID(MakeChatId(PlayerId)), CHAT_ID(GGroupChatSourceId),
                                                  sizeof(Payload), &Payload);
    }

    unsigned int GroupMission = 0;
    for (It = m_Members.begin(); It != m_Members.end(); ++It) {
        if (Players[*It].group_mission_id != 0) {
            GroupMission = Players[*It].group_mission_id;
            break;
        }
    }
    unsigned int GroupSetBy = 0;
    for (It = m_Members.begin(); It != m_Members.end(); ++It) {
        if (Players[*It].group_mission_set_by != 0) {
            GroupSetBy = Players[*It].group_mission_set_by;
            break;
        }
    }

    unsigned int const JoinerMission = Joiner.group_mission_id;
    if (JoinerMission == 0 || GroupMission != 0) {
        Joiner.group_mission_id = GroupMission;
        Joiner.group_mission_set_by = GroupSetBy;
        g_pClientInterface->SendServerMiscObjUpdateMission(PlayerId, GroupMission, GroupSetBy);
    } else {
        unsigned int const JoinerSetBy = Joiner.group_mission_set_by;
        for (It = m_Members.begin(); It != m_Members.end(); ++It) {
            PlayerData& Member = Players[*It];
            Member.group_mission_id = JoinerMission;
            Member.group_mission_set_by = JoinerSetBy;
            g_pClientInterface->SendServerMiscObjUpdateMission(*It, JoinerMission, JoinerSetBy);
        }
    }

    m_Members.insert(PlayerId);
    Players.SendGroupID(PlayerId, m_GroupID);
    Joiner.group_ptr = this;
    unsigned int JoinEvent = PlayerId;
    Server_ControllerDispatch(0, pub::Controller::EMessage::GroupMemberJoined, &JoinEvent);

    // Stamp the group on the joiner's ship.
    GameObject* const ShipObj = Server_LookupGameObject(Joiner.ship_object_id);
    if (ShipObj == nullptr)
        return true;
    CObject const* const Cobj = ShipObj->cobject();
    if (Cobj == nullptr)
        return true;
    if ((static_cast<unsigned int>(Cobj->ObjectClass) & CObject::ClassShip) != CObject::ClassShip)
        return true;
    const_cast<CShip*>(static_cast<CShip const*>(Cobj))->GroupId = m_GroupID;
    SysDB::SysMapType::iterator System = SysDB::SysMap.find(Joiner.system_id);
    if (System != SysDB::SysMap.end())
        System->second.send_group_change(Joiner.ship_object_id);
    return true;
}

// CPlayerGroup::DelMember -- retail .text:06d5b920, ordinal 96. The controller event goes out
// BEFORE the erase; the remaining members get message 8, the leaver 7; the leaver's mission
// is cleared and an empty objectives record sent (the id BY ADDRESS); then the group id is
// cleared and unstamped from the leaver's CShip as in AddMember. No interface null tests.
bool CPlayerGroup::DelMember(unsigned int PlayerId) {
    std::set<unsigned int>::iterator Found = m_Members.find(PlayerId);
    if (Found == m_Members.end())
        return false;

    unsigned int LeaveEvent = PlayerId;
    Server_ControllerDispatch(0, pub::Controller::EMessage::GroupMemberLeft, &LeaveEvent);
    m_Members.erase(Found);

    PlayerData& Leaver = Players[PlayerId];                                // raw, no guard

    std::set<unsigned int>::const_iterator It;
    for (It = m_Members.begin(); It != m_Members.end(); ++It) {
        FGroupMsgPayload Payload;
        Payload.MsgType = (unsigned int)BaseGroupMessage::MemberLeft;      // 8
        Payload.Param = MakeChatId(PlayerId);
        g_pChatClientInterface->SendCommonChatMsg(CHAT_ID(MakeChatId(*It)), CHAT_ID(GGroupChatSourceId),
                                                  sizeof(Payload), &Payload);
    }
    {
        FGroupMsgPayload Payload;
        Payload.MsgType = (unsigned int)BaseGroupMessage::RemovedFromGroup; // 7
        Payload.Param = MakeChatId(PlayerId);
        g_pChatClientInterface->SendCommonChatMsg(CHAT_ID(MakeChatId(PlayerId)), CHAT_ID(GGroupChatSourceId),
                                                  sizeof(Payload), &Payload);
    }

    Leaver.group_mission_id = 0;
    Leaver.group_mission_set_by = 0;
    g_pClientInterface->SendServerMiscObjUpdateMission(PlayerId, 0, 0);

    FServerSetMissionObjectivesInfo NoObjectives;
    NoObjectives.MissionId = 0;
    NoObjectives.Entries = nullptr;
    NoObjectives.Count = 0;
    NoObjectives.MissionType = 0;
    g_pClientInterface->SendServerSetMissionObjectives(PlayerId, NoObjectives);

    Players.SendGroupID(PlayerId, 0);
    Leaver.group_ptr = nullptr;

    // Clear the group on the leaver's ship.
    GameObject* const ShipObj = Server_LookupGameObject(Leaver.ship_object_id);
    if (ShipObj == nullptr)
        return true;
    CObject const* const Cobj = ShipObj->cobject();
    if (Cobj == nullptr)
        return true;
    if ((static_cast<unsigned int>(Cobj->ObjectClass) & CObject::ClassShip) != CObject::ClassShip)
        return true;
    const_cast<CShip*>(static_cast<CShip const*>(Cobj))->GroupId = 0;
    SysDB::SysMapType::iterator System = SysDB::SysMap.find(Leaver.system_id);
    if (System != SysDB::SysMap.end())
        System->second.send_group_change(Leaver.ship_object_id);
    return true;
}

// CPlayerGroup::IsMember -- retail 0x06d5bb90, ordinal 316.
bool CPlayerGroup::IsMember(unsigned int PlayerId) {
    return m_Members.find(PlayerId) != m_Members.end();
}

// CPlayerGroup::AddInvite -- retail 0x06d5bbf0, ordinal 52: always true, no invite cap.
bool CPlayerGroup::AddInvite(unsigned int PlayerId) {
    m_Invites.insert(PlayerId);
    return true;
}

// CPlayerGroup::DelInvite -- retail 0x06d5bc90, ordinal 95.
bool CPlayerGroup::DelInvite(unsigned int PlayerId) {
    std::set<unsigned int>::iterator It = m_Invites.find(PlayerId);
    if (It == m_Invites.end()) {
        return false;
    }
    m_Invites.erase(It);
    return true;
}

// CPlayerGroup::IsInvited -- retail 0x06d5bd00, ordinal 315.
bool CPlayerGroup::IsInvited(unsigned int PlayerId) {
    return m_Invites.find(PlayerId) != m_Invites.end();
}

// GetMemberCount (RVA 0x7bb80), GetInviteCount (0x7bcf0), GetID (0x10f0), IsFull (0x10e0).
// All four are QAE, i.e. NOT const (const would change the exported mangled name).
unsigned int CPlayerGroup::GetMemberCount() { return (unsigned int)m_Members.size(); }
unsigned int CPlayerGroup::GetInviteCount() { return (unsigned int)m_Invites.size(); }
unsigned int CPlayerGroup::GetID() { return m_GroupID; }
bool CPlayerGroup::IsFull() { return m_Members.size() >= 8; }

// CPlayerGroup::HandleClientLogout -- retail 0x06d5bd60, ordinal 299. An empty group deletes
// itself (scalar deleting destructor).
void CPlayerGroup::HandleClientLogout(unsigned int PlayerId) {
    std::set<unsigned int>::iterator It = m_Invites.find(PlayerId);
    if (It != m_Invites.end()) {
        m_Invites.erase(It);
    }
    DelMember(PlayerId);
    if (m_Members.empty()) {
        delete this;
    }
}

// CPlayerGroup::SendGroup -- retail 0x06d5bdc0, ordinal 402: FUN_06d190d0 per member, the
// 8-byte control block on the group-control channel. No null test on the IChatClient.
void CPlayerGroup::SendGroup(BaseGroupMessage::Type MsgType, unsigned int Param) {
    std::set<unsigned int>::const_iterator It = m_Members.begin();
    for (; It != m_Members.end(); ++It) {
        FGroupMsgPayload Payload;
        Payload.MsgType = (unsigned int)MsgType;
        Payload.Param = Param;
        g_pChatClientInterface->SendCommonChatMsg(CHAT_ID(MakeChatId(*It)), CHAT_ID(GGroupChatSourceId),
                                                  sizeof(Payload), &Payload);
    }
}

// CPlayerGroup::SendChat -- retail .text:06d5be60 (cdecl, `this` on the stack,
// ?SendChat@CPlayerGroup@@QAAXHPBGZZ). The vswprintf is unbounded, as in retail. The first
// int is the StyleNode style FUN_06d18ea0 renders with, not a sender id.
void CPlayerGroup::SendChat(int Style, const wchar_t* Msg, ...) {
    wchar_t FormattedMsg[0x400];
    va_list Args;
    va_start(Args, Msg);
    _vswprintf(FormattedMsg, Msg, Args);
    va_end(Args);

    std::set<unsigned int>::const_iterator It = m_Members.begin();
    for (; It != m_Members.end(); ++It) {
        Server_SendStyledChat(static_cast<unsigned short>(Style), MakeChatId(*It),
                              L"%s", FormattedMsg);
    }
}

// CPlayerGroup::DeliverChat -- retail 0x06d5bf20. MsgType is the BYTE SIZE and MsgData the
// encoded RDL buffer (the one caller is SubmitChat's group branch). No null check on the
// IChatClient, which retail reloads per member.
void CPlayerGroup::DeliverChat(unsigned long MsgType, const void* MsgData) {
    std::set<unsigned int>::const_iterator It = m_Members.begin();
    for (; It != m_Members.end(); ++It) {
        g_pChatClientInterface->SendCommonChatMsg(CHAT_ID(MakeChatId(*It)), CHAT_ID(GDeliverChatSourceId),
                                                  MsgType, MsgData);
    }
}

// CPlayerGroup::SetMissionObjectives -- retail 0x06d5bfd0: IClient slot 72
// (FLPACKET_SERVER_SETMISSIONOBJECTIVES) per member, the member id passed by reference to
// the set node's own value; no IClient null test. CMissionObjectives IS the 0x40-byte
// FServerSetMissionObjectivesInfo (rpc_iclient_args.h); server_pub.h still declares it
// as a one-pointer placeholder, so the reference is reinterpreted.
void CPlayerGroup::SetMissionObjectives(CMissionObjectives& Objs) {
    std::set<unsigned int>::const_iterator It = m_Members.begin();
    for (; It != m_Members.end(); ++It) {
        g_pClientInterface->SendServerSetMissionObjectives(
            *It, reinterpret_cast<const FServerSetMissionObjectivesInfo&>(Objs));
    }
}

// CPlayerGroup::SetMissionMessage -- retail 0x06d5c050: IClient slot 70
// (FLPACKET_SERVER_SET_MISSION_MESSAGE), same shape as SetMissionObjectives.
void CPlayerGroup::SetMissionMessage(CSetMissionMessage& Msg) {
    std::set<unsigned int>::const_iterator It = m_Members.begin();
    for (; It != m_Members.end(); ++It) {
        g_pClientInterface->SendServerSetMissionMessage(*It, Msg);
    }
}

// CPlayerGroup::StoreMemberList -- retail 0x06d5c0d0, ordinal 455. Does NOT clear the vector
// first.
void CPlayerGroup::StoreMemberList(std::vector<unsigned int>& OutMembers) {
    std::set<unsigned int>::const_iterator It = m_Members.begin();
    for (; It != m_Members.end(); ++It) {
        OutMembers.push_back(*It);
    }
}

// CPlayerGroup::RewardMembers -- retail .text:06d5c2b0, ordinal 389: PlayerData::adjust_cash
// (bCountEarned = true) on every member, indexed raw.
void CPlayerGroup::RewardMembers(int Amount) {
    std::set<unsigned int>::const_iterator It = m_Members.begin();
    for (; It != m_Members.end(); ++It) {
        Players[*It].adjust_cash(Amount, true);
    }
}

// CPlayerGroup::GetMissionID (0x06d5c330, ordinal 216) / GetMissionSetBy (0x06d5c3b0,
// ordinal 217): the mission is not stored on the group; both return the first member's
// non-zero +0x408 / +0x40c, indexing Players raw.
unsigned int CPlayerGroup::GetMissionID() {
    std::set<unsigned int>::const_iterator It = m_Members.begin();
    for (; It != m_Members.end(); ++It) {
        if (Players[*It].group_mission_id != 0) {
            return Players[*It].group_mission_id;
        }
    }
    return 0;
}

unsigned int CPlayerGroup::GetMissionSetBy() {
    std::set<unsigned int>::const_iterator It = m_Members.begin();
    for (; It != m_Members.end(); ++It) {
        if (Players[*It].group_mission_set_by != 0) {
            return Players[*It].group_mission_set_by;
        }
    }
    return 0;
}

// CPlayerGroup::SetMissionID -- retail 0x06d5c430, ordinal 423: every member's mission, then
// IClient slot 114. Raw Players index, no interface null test.
void CPlayerGroup::SetMissionID(unsigned int MissionId, unsigned int SetBy) {
    std::set<unsigned int>::const_iterator It = m_Members.begin();
    for (; It != m_Members.end(); ++It) {
        PlayerData& Player = Players[*It];
        Player.group_mission_id = MissionId;
        Player.group_mission_set_by = SetBy;
        g_pClientInterface->SendServerMiscObjUpdateMission(*It, MissionId, SetBy);
    }
}

// CPlayerGroup::GetMember -- retail 0x06d5c4c0, ordinal 213; the one accessor retail declares
// const (QBE).
unsigned int CPlayerGroup::GetMember(int Index) const {
    if (Index < 0 || (unsigned int)Index >= m_Members.size()) {
        return 0;
    }
    std::set<unsigned int>::const_iterator It = m_Members.begin();
    for (int i = 0; i < Index; ++i) {
        ++It;
    }
    return *It;
}
