// PlayerData, the record of one connected client: login and teardown, the character list,
// select and delete, visits, the cheat detectors, equipment, cash and trade requests.
//
// Retail: Server.dll, Server\PlayerDB.cpp (class PlayerData).

#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Common/GoodList.h"
#include "Server/PlayerDB.h"
#include "Common/FLIDMaker.h"
#include "Server/PlayerData.h"
#include "SaveGame.h" // Server_AccountDirName / Server_GetAccountsRoot (FUN_06d49f60)
#include "Common/CmnMisc.h"
#include "Common/Reputation.h"
#include "Space/SrvGameObject.h" // Server_LookupLiveObject, CSrvGameObject::Destroy (FUN_06d498f0)
#include "Server/CharacterSet.h" // CharacterSet (FUN_06d499c0)
#include "GF/BaseDB.h"
#include "RPC/IClient.h"
#include "ServerInternal.h"
#include <windows.h>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <vector>
#include <list>
#include <map>
#include <io.h>
#include <wchar.h>
#include "Server/SpaceObjInfo.h"
#include "Server/Controller.h"
#include <cstddef>

// PlayerData member FUN_06d48d20 (thiscall on the slot): outside single player,
// IClient::PushToClient(m_ClientID, NULL packet), slot 9, with no null test on the interface.
// Callers: BaseExit's two refusals, the inlined LocationExit refusal inside BaseExit and
// LocationExit's own. What the MP transport does with a NULL packet is not recovered, so the
// name only says what the code does.
void PlayerData::SendClientNullPacket() {
    if (SinglePlayer()) return;
    g_ClientInterface->PushToClient(m_ClientID, nullptr);
}

// PlayerData::LoginAccount -- retail FUN_06d48e80 (thiscall), only caller
// PlayerDB::load_user_data. A locked account returns 7, a banned one 0. The name copy is an
// unbounded wcscpy. Result 6 unless the directory is accessible; every saved character
// loaded (FUN_06d48d50) makes it 3. In single player a missing Restart.fl is created and
// loaded; in MP the login is logged and the account's directory path stored with no null
// test. The account is looked up a SECOND time at the end (create_account may have
// inserted it).
unsigned char PlayerData::LoginAccount(const char* accountDir, const LoginInfo& info,
                                        unsigned int sessionID) {
    {
        CaseInsensitiveWString loginName(info.accountName, wcslen(info.accountName));
        m_Account = g_Players.FindAccountFromName(loginName);
    }
    CAccount* account = m_Account;
    if (account != nullptr) {
        if (account->m_Locked)
            return LOGIN_ACCOUNT_LOCKED;
        if (!account->m_NotBanned)
            return LOGIN_BANNED;
    }
    m_ClientID = sessionID;
    if (account != nullptr)
        account->m_ClientID = sessionID;
    wcscpy(m_AccountName, info.accountName);

    unsigned char result = 6;
    if (_access(accountDir, 6) == 0) {
        char searchPattern[260];
        _makepath(searchPattern, nullptr, accountDir, "*", "fl");
        struct _finddata_t findData;
        intptr_t const findHandle = _findfirst(searchPattern, &findData);
        char restartName[260];
        sprintf(restartName, "%s.fl", "Restart");
        bool foundRestart = false;
        if (findHandle != -1) {
            int findResult = 0;
            while (findResult == 0) {
                if (LoadSavedCharacter(accountDir, findData.name)) {
                    result = LOGIN_ACCEPTED;
                    if (!foundRestart && _stricmp(findData.name, restartName) == 0)
                        foundRestart = true;
                }
                findResult = _findnext(findHandle, &findData);
            }
        }
        _findclose(findHandle);                                             // also for -1

        if (SinglePlayer()) {
            if (!foundRestart && g_Players.CreateRestartFile(accountDir) &&
                LoadSavedCharacter(accountDir, restartName)) {
                result = LOGIN_ACCEPTED;
            }
        } else {
            result = LOGIN_ACCEPTED;
            if (!SinglePlayer()) {                                          // re-tested in retail
                g_Fdump(FDUMP_NOTICE, "LOG: Login on account %S (\"%s\")\n",
                      info.accountName, accountDir);
            }
            m_Account->m_DirectoryPath = accountDir;
        }
    }

    m_SystemID = 0;
    m_ShipObjectID = 0;
    m_CreatedShipID = 0;
    m_CurrentBase = 0;
    m_EnteredBaseID = 0;
    m_LastBaseID = 0;
    m_CurrentLocation = 0;
    m_CharacterID = 0;
    {
        CaseInsensitiveWString loginName(info.accountName, wcslen(info.accountName));
        m_Account = g_Players.FindAccountFromName(loginName);
    }
    m_ExitedBaseID = 0;
    return result;
}

// PlayerData::teardown -- retail FUN_06d49230: the prologue that touches other slots and
// subsystems, then the field wipe.
//  (a) the OUTBOUND trade request (+0x3D0): IClient slot 108 to the partner with
//      Players[slot->m_ClientID].m_ShipObjectID (indexed by client id, NOT session id),
//      and our id pulled out of the partner's inbound list;
//  (b) every INBOUND request: a requester whose own +0x3D0 is set gets the same
//      notification and its +0x3D0 cleared; then the list is erased;
//  (c) the reputation vibe freed (-1, not 0, is the empty sentinel);
//  (d) the CAccount marked logged out (m_ClientID = 0);
//  (e) SubObjectID::EquipIdMaker::Reset (+0x3C8).
void PlayerData::Teardown() {
    PlayerDB& db = g_Players;

    // (a) No bounds checks anywhere, and IClient is called with no null test.
    if (m_TradeRequestPartner != 0) {
        unsigned int const partner = m_TradeRequestPartner;
        g_ClientInterface->SendCommonPlayerTradeStopTradeRequest(partner,
                                                                  db[m_ClientID].m_ShipObjectID);
        // FUN_06d571a0 = list::remove(value): EVERY node equal to our client id goes.
        std::vector<unsigned int>& partnerInbound = db[partner].m_InboundTradeRequests;
        for (size_t index = 0; index < partnerInbound.size();) {
            if (partnerInbound[index] == m_ClientID) {
                partnerInbound.erase(partnerInbound.begin()
                                     + (std::ptrdiff_t)index);
            } else {
                ++index;
            }
        }
        m_TradeRequestPartner = 0;
    }

    // (b) Each node's session indexes Players raw.
    for (size_t index = 0; index < m_InboundTradeRequests.size(); ++index) {
        PlayerData& requesterSlot = db[m_InboundTradeRequests[index]];
        if (requesterSlot.m_TradeRequestPartner == 0) continue;
        g_ClientInterface->SendCommonPlayerTradeStopTradeRequest(requesterSlot.m_TradeRequestPartner,
                                                                  db[requesterSlot.m_ClientID].m_ShipObjectID);
        requesterSlot.m_TradeRequestPartner = 0;
    }
    m_InboundTradeRequests.clear();

    // (c)
    if (m_RepVibe != -1) {
        Reputation::Vibe::Free(m_RepVibe);
        m_RepVibe = -1;
    }

    // The field wipe, in retail order. AccountName and both costumes get the 0xcd fill.
    std::memset(m_AccountName, 0xcd, sizeof(m_AccountName));
    m_SavedCharacters.clear();
    m_ShipArchetype = 0;
    m_RelativeHealth = 0.0f;
    m_Equipment.m_Items.clear();
    m_CollisionGroups.clear();
    std::memset(&m_ComCostume, 0xcd, sizeof(m_ComCostume));
    m_VoiceLength = 0;
    m_Voice[0] = '\0';
    std::memset(&m_Costume, 0xcd, sizeof(m_Costume));
    for (int axis = 0; axis < 3; ++axis)
        (&m_InitialPos.x)[axis] = 0.0f;
    for (int cell = 0; cell < 9; ++cell)
        (&m_InitialOrnt.e[0][0])[cell] = (cell % 4 == 0) ? 1.0f : 0.0f;
    // 0x29a (666), the retail fill value.
    m_Cash = 0x29a;
    m_NumKills = 0;
    m_NumMissionSuccesses = 0;
    m_NumMissionFailures = 0;
    m_SkipNextAutosave = 0;
    m_SaveFailureCount = 0;
    m_ClientID = 0;
    m_CheatReported = 0;

    // (d) m_Account itself is NOT cleared.
    CAccount* account = m_Account;
    if (account != nullptr) {
        account->m_ClientID = 0;
    }

    // (e) Reset stores 0x21.
    m_EquipIDMaker.Reset();

    m_SystemID = 0;
    m_ShipObjectID = 0;
    m_CreatedShipID = 0;
    m_CurrentBase = 0;
    m_EnteredBaseID = 0;
    m_LastBaseID = 0;
    m_CurrentLocation = 0;
    m_CharacterID = 0;
    m_ExitedBaseID = 0;
    m_StartingRing = CreateID("NO WHERE");
    m_SelectedCharacter.Invalidate();
    // m_GroupMissionID (+0x408) is left alone.
    m_Group = nullptr;
    m_GroupMissionSetBy = 0;
    m_VisitMap.clear();
    // Not touched by retail: m_RankLevel, +0x288, m_TotalEarned, the equipment
    // snapshot, m_WeaponGroupName, m_MissionLog, m_InterfaceState, the pending
    // visits vector, m_DifficultyScale, m_TradeOffer, m_GroupMissionID.
}

// PlayerData::PlayerData -- retail FUN_06d494f0, run by PlayerDB::init's __vec_new helper
// FUN_06d601a8. Retail leaves as operator new returned: AccountName (+0x00),
// m_MoneyNeededToNextRank (+0x288), both costumes' accessory ids, cash (+0x31c), the
// three mission counters (+0x334..+0x33c), m_SkipNextAutosave (+0x340), m_InterfaceState
// (+0x39c), system_id (+0x3e0), m_CurrentBase (+0x3ec), m_LastBaseID (+0x3f0),
// m_CurrentLocation (+0x3f8), Field_0x3FC and m_ExitedBaseID (+0x410). The port zeroes them
// so a fresh slot is deterministic (as SavedCharacter's constructor does).
PlayerData::PlayerData()
    : m_CurrentLocation(0), m_CurrentBase(0), m_Cash(0), m_SystemID(0), m_ShipArchetype(0),
      m_EnteredBaseID(0), m_Equipment(), m_CollisionGroups(), m_EquipSnapshotArch(0),
      m_EquipSnapshot(), m_VoiceLength(0), m_RankLevel(0), m_MoneyNeededToNextRank(0),
      m_DifficultyScale(1.0f), m_NumKills(0), m_NumMissionSuccesses(0),
      m_NumMissionFailures(0), m_RepVibe(-1), m_RelativeHealth(0.0f), m_Group(nullptr),
      m_GroupMissionID(0), m_GroupMissionSetBy(0), m_TotalEarned(0), m_ClientID(0),
      m_CheatReported(0), m_SkipNextAutosave(0), m_SaveFailureCount(0), m_StartingRing(0),
      m_SelectedCharacter(), m_WeaponGroupName(), m_InterfaceState(0), m_MissionLog(),
      m_VisitMap(), m_VisitedStates(), m_EquipIDMaker(), m_TradeOffer(nullptr),
      m_TradeRequestPartner(0), m_InboundTradeRequests(), m_ShipObjectID(0),
      m_LastBaseID(0), m_Account(nullptr), m_SavedCharacters(), m_CreatedShipID(0),
      m_CharacterID(0), m_ExitedBaseID(0) {
    for (int part = 0; part < 4; ++part) {
        m_ComCostume.m_PartIDs[part] = 0;
        m_Costume.m_PartIDs[part] = 0;
    }
    m_ComCostume.m_AccessoryCount = 0;
    m_Costume.m_AccessoryCount = 0;
    m_Voice[0] = '\0';
    // Not written by retail: zeroed for determinism only.
    for (int accessory = 0; accessory < 8; ++accessory) {
        m_ComCostume.m_AccessoryIDs[accessory] = 0;
        m_Costume.m_AccessoryIDs[accessory] = 0;
    }
    for (size_t index = 1; index < sizeof(m_Voice); ++index)
        m_Voice[index] = '\0';
    for (size_t index = 0; index < sizeof(m_AccountName) / sizeof(m_AccountName[0]); ++index)
        m_AccountName[index] = L'\0';
    // Zero Vector, identity 3x3.
    for (int axis = 0; axis < 3; ++axis)
        (&m_InitialPos.x)[axis] = 0.0f;
    for (int cell = 0; cell < 9; ++cell)
        (&m_InitialOrnt.e[0][0])[cell] = (cell % 4 == 0) ? 1.0f : 0.0f;
}

// PlayerData::CheckPositionBound -- retail FUN_06d498f0 (thiscall). Outside single player, a
// live ship whose squared distance from the origin is strictly greater than 750000^2
// (DAT_06d6b450; equal or unordered passes) is destroyed and false returned. Retail sums
// in x87 extended precision, the port in double; they can only disagree within a double
// ulp of 5.625e11. Sole caller: IServerImpl::SPObjUpdate.
bool PlayerData::CheckPositionBound(Vector const* position) {
    if (SinglePlayer())
        return true;
    CSrvGameObject* const shipObj = Server_LookupLiveObject(m_ShipObjectID);
    if (shipObj == nullptr)
        return true;
    double const x = position->x;
    double const y = position->y;
    double const z = position->z;
    double const distSq = x * x + y * y + z * z;
    if (!(distSq > 562500000000.0))
        return true;
    shipObj->Destroy(DESTROY_FUSE, m_ShipObjectID);
    return false;
}

// Helpers local to this file.
namespace
{
    // FUN_06d49960 (cdecl): the character list's sort order. True when New goes BEFORE
    // Existing: Restart.fl first, then AutoSave.fl, then the more recent save.
    bool CharacterInfoGoesBefore(CharacterSet::CharacterInfo const& newObject,
                                  CharacterSet::CharacterInfo const& existing) {
        if (newObject.isRestart != existing.isRestart)
            return newObject.isRestart != 0;
        if (newObject.isAutoSave != existing.isAutoSave)
            return newObject.isAutoSave != 0;
        FILETIME newTime;
        newTime.dwLowDateTime = newObject.timestampLow;
        newTime.dwHighDateTime = newObject.timestampHigh;
        FILETIME existingTime;
        existingTime.dwLowDateTime = existing.timestampLow;
        existingTime.dwHighDateTime = existing.timestampHigh;
        LONG const order = CompareFileTime(&newTime, &existingTime);
        if (order == -1)
            return false;
        return order == 1;
    }
} // namespace

// PlayerData::BuildCharacterSet -- retail FUN_06d499c0 (thiscall). Only caller:
// CharacterInfoReq, when its bool is false.
void PlayerData::BuildCharacterSet(CharacterSet& out) {
    // IsMPServer() twice, as retail: an MP server with a selected character leaves the
    // world first.
    if (IsMPServer() && (!IsMPServer() || m_SelectedCharacter.m_Buffer[0] != '\0')) {
        AutoSave();

        // The session id is the slot's own m_ClientID.
        unsigned int const sessionID = m_ClientID;
        PlayerData& owner = g_Players[sessionID];

        PlayerDB_LeaveSystem(owner, sessionID);
        PlayerDB_LeaveBase(owner, sessionID);

        unsigned int const systemField = owner.m_SystemID;
        if ((systemField & 0x3fffffff) != 0) {
            pub::Controller::SystemExitMessage payload = { systemField, 0, sessionID };
            Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_EXIT, &payload);
        }

        if (owner.m_TradeOffer != nullptr)
            GetServerInterface()->TerminateTrade(sessionID, 4);
    }

    char restartName[0x104];
    char autoSaveName[0x104];
    sprintf(restartName, "%s.fl", "Restart");
    sprintf(autoSaveName, "%s.fl", "AutoSave");

    // Every record, in key order.
    for (std::map<CharacterID, PlayerData::SavedCharacter>::const_iterator it =
             m_SavedCharacters.begin();
         it != m_SavedCharacters.end(); ++it) {
        PlayerData::SavedCharacter const& saved = it->second;

        CharacterSet::CharacterInfo* info = new CharacterSet::CharacterInfo();   // new(0x2dc)

        info->id = it->first;
        info->isRestart = (unsigned char)(_stricmp(restartName, saved.fileName) == 0);
        info->isAutoSave = (unsigned char)(_stricmp(autoSaveName, saved.fileName) == 0);
        info->name = saved.name;
        info->description = saved.description;
        info->descripStrID = saved.descripStrID;
        info->timestampLow = saved.timestampLow;
        info->timestampHigh = saved.timestampHigh;

        // The autosave's description becomes L"" (.rdata:06d6b2f8) and its strid 0x65c.
        if (info->isAutoSave != 0) {
            info->description = L"";
            info->descripStrID = 0x65c;
        }

        info->shipArchetype = saved.shipArchetype;
        info->money = saved.money;
        info->numKills = saved.numKills;
        info->numMissionSuccesses = saved.numMissionSuccesses;
        info->numMissionFailures = saved.numMissionFailures;
        info->hullStatus = saved.hullStatus;
        info->equipment = saved.equipment;
        info->collisionGroups = saved.collisionGroups;
        info->systemID = saved.systemID;
        info->baseID = saved.baseID;
        info->locationID = saved.locationID;
        info->voiceID = CreateID(saved.voice.data);
        info->rank = saved.rank;
        info->baseCostume.CopyFrom(&saved.baseCostume);
        info->comCostume.CopyFrom(&saved.comCostume);

        // Sorted insert: linked after the node before the first one it goes before;
        // running off the end appends.
        MetaNode<CharacterSet::CharacterInfo>* node = nullptr;
        MetaNode<CharacterSet::CharacterInfo>* previous = nullptr;
        bool placed = false;
        while (out.characters.Traverse(node, true)) {
            if (CharacterInfoGoesBefore(*info, *node->data)) {
                out.characters.InsertAfter(previous, info);
                placed = true;
                break;
            }
            previous = node;
        }
        if (!placed)
            out.characters.Append(info);
    }

    // The failed-save counter travels with the list and is reset.
    out.saveFailureCount = m_SaveFailureCount;
    m_SaveFailureCount = 0;
}

// PlayerData::DestroyCharacter -- retail FUN_06d49f60 (thiscall); only caller
// IServerImpl::DestroyCharacter.
bool PlayerData::DestroyCharacter(CharacterID const& id, unsigned int sessionID) {
    // Deleting the selected character deselects it first.
    if (m_SelectedCharacter == id)
        DeselectCharacter(sessionID);

    std::map<CharacterID, PlayerData::SavedCharacter>::iterator it =
        m_SavedCharacters.find(id);
    if (it == m_SavedCharacters.end())
        return false;
    PlayerData::SavedCharacter& record = it->second;

    // Restart.fl is never deleted.
    char restartName[0x200];
    sprintf(restartName, "%s.fl", "Restart");
    if (_stricmp(record.fileName, restartName) == 0)
        return false;

    // <accts>\<account dir>\<file name>: the inline FUN_06d46370 hash in MP, wcstombs in SP.
    char accountDirName[0x104];
    if (IsMPServer()) {
        Server_AccountDirName(accountDirName, m_AccountName);
    } else {
        wcstombs(accountDirName, m_AccountName, 0x104);
    }
    // Retail reuses one buffer as both the second _makepath's dir and its output; two
    // buffers here, because the debug CRT may fill the destination first.
    char accountDir[0x104];
    _makepath(accountDir, nullptr, Server_GetAccountsRoot(), accountDirName, nullptr);
    char path[0x104];
    _makepath(path, nullptr, accountDir, record.fileName, nullptr);

    // Lower-cases the RECORD's own file name, in place.
    _strlwr(record.fileName);

    CaseInsensitiveString characterKey(record.fileName);
    g_Players.DeleteCharacterFromID(characterKey);

    _unlink(path);

    m_SavedCharacters.erase(it);

    if (!SinglePlayer()) {
        g_Fdump(FDUMP_NOTICE, "LOG: Delete character on account %S (\"%s\")\n",
              m_AccountName, path);
    }
    return true;
}

// FUN_06d4a1e0 (thiscall on the slot).
bool PlayerData::HasSelectedCharacter() const
{
    if (!IsMPServer())
        return true;
    return m_SelectedCharacter.m_Buffer[0] != '\0';
}

// Constants local to this file.
namespace
{
    // FUN_06d4eda0 (thiscall on the slot): the fallback is .data:06d8d40c; the result aliases
    // the vibe's own name buffer.
    const wchar_t g_ChatBadName[] = L">>>BAD   NAME<<<";
} // namespace

const wchar_t* PlayerData::GetCharacterName() const
{
    const wchar_t* displayName = g_ChatBadName;
    FmtStr name1;
    FmtStr name2;
    if (::Reputation::Vibe::GetName(m_RepVibe, name1, name2, displayName) == -2)
        displayName = g_ChatBadName;
    return displayName;
}

// PlayerData::ReloadShipData -- retail FUN_06d4a200 (thiscall; the name is from the FDUMP
// text). In single player it FDUMPs and execution CONTINUES. Restores the base hull status
// and collision groups from the selected character's record (operator[], so a missing
// record is inserted default), keeps the record's mounted base equipment plus every
// unmounted shield battery / repair kit / munition / mine / countermeasure currently
// carried (no null test on the archetype), and writes that list back to the slot and to
// both of the record's lists.
void PlayerData::ReloadShipData() {
    if (!IsMPServer()) {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              "E:\\FL\\Scratch\\Source\\Server\\PlayerDB.cpp", 0x70e,
              "reload_ship_data() is not valid in singleplayer\n");
    }
    m_CurrentBase = m_LastBaseID;

    PlayerData::SavedCharacter& record =
        m_SavedCharacters[m_SelectedCharacter];

    m_RelativeHealth = record.baseHullStatus;
    m_CollisionGroups = record.baseCollisionGroups;

    std::list<EquipDesc> kept;
    std::list<EquipDesc>::const_iterator base;
    for (base = record.baseEquipment.m_Items.begin(); base != record.baseEquipment.m_Items.end();
         ++base) {
        if (base->m_Equipped)
            kept.push_back(*base);
    }
    std::list<EquipDesc>::const_iterator cur;
    for (cur = m_Equipment.m_Items.begin(); cur != m_Equipment.m_Items.end(); ++cur) {
        if (cur->m_Equipped)
            continue;
        Archetype::AClassType const aClassType =
            Archetype::GetEquipment(cur->m_ArchID)->GetClassType();
        if (aClassType == Archetype::A_CLASS_SHIELD_BATTERY ||                     // 0x1b
            aClassType == Archetype::A_CLASS_REPAIR_KIT ||                         // 0x1a
            aClassType == Archetype::A_CLASS_MUNITION ||                          // 0x1f
            aClassType == Archetype::A_CLASS_MINE ||                              // 0x20
            aClassType == Archetype::A_CLASS_COUNTER_MEASURE) {                    // 0x21
            kept.push_back(*cur);
        }
    }

    m_Equipment.m_Items.clear();
    m_Equipment.m_Items.assign(kept.begin(), kept.end());
    record.baseEquipment.m_Items = m_Equipment.m_Items;
    record.equipment.m_Items = m_Equipment.m_Items;
}

// PlayerData::DeselectCharacter -- retail FUN_06d4a4a0 (thiscall). Leaving the world without
// logging out: logout's system / base / trade teardown, the player-list removal and event
// 7, then the selection is dropped. `this` is only read for +0x64; everything else goes
// through Players[SessionId].
void PlayerData::DeselectCharacter(unsigned int sessionID) {
    if (SinglePlayer())
        return;
    PlayerData& owner = g_Players[sessionID];
    if (!m_SelectedCharacter.IsValid())
        return;

    PlayerDB_LeaveSystem(owner, sessionID);
    PlayerDB_LeaveBase(owner, sessionID);

    // Vestigial, as in cleanup / logout.
    unsigned int const systemField = owner.m_SystemID;
    if ((systemField & 0x3fffffff) != 0) {
        pub::Controller::SystemExitMessage payload = { systemField, 0, sessionID };
        Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_EXIT, &payload);
    }

    if (owner.m_TradeOffer != nullptr)
        GetServerInterface()->TerminateTrade(sessionID, 4);

    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_LOGOUT, &sessionID);

    if (owner.m_Group != nullptr)
        owner.m_Group->HandleClientLogout(sessionID);

    // No null test on the interface.
    unsigned int const maxPlayers = g_Players.GetMaxPlayerCount();
    for (unsigned int other = 1; other <= maxPlayers; ++other) {
        if (!g_Players.IsValid(other) || other == sessionID)
            continue;
        g_ClientInterface->SendServerPlayerListRemove(other, sessionID);
    }

    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_LOGIN, &sessionID);

    m_SelectedCharacter.m_Buffer[0] = '\0';
}

// PlayerData::SelectCharacter -- retail FUN_06d4a5d0 (thiscall), only caller
// IServerImpl::CharacterSelect. This is the head and the MP-only front; the shared tail is
// PlayerData::LoadSelectedCharacter (CharacterFile.cpp). Players[sid] is recomputed from
// the argument rather than using `this`.
bool PlayerData::SelectCharacter(CharacterID const& id, unsigned int sessionID) {
    std::map<CharacterID, PlayerData::SavedCharacter>::iterator found =
        m_SavedCharacters.find(id);
    if (found == m_SavedCharacters.end())
        return false;
    PlayerData::SavedCharacter const& record = found->second;

    // SinglePlayer() twice (the first result is discarded); single player skips the whole
    // front.
    SinglePlayer();
    if (!SinglePlayer()) {
        PlayerData& owner = g_Players[sessionID];

        unsigned int ownGroupID = 0;
        if (g_Players.IsValid(sessionID) && owner.m_Group != nullptr)
            ownGroupID = owner.m_Group->GetID();

        // Only when a character is already selected.
        if (m_SelectedCharacter.m_Buffer[0] != '\0') {
            PlayerDB_LeaveSystem(owner, sessionID);
            PlayerDB_LeaveBase(owner, sessionID);

            unsigned int const systemField = owner.m_SystemID;
            if ((systemField & 0x3fffffff) != 0) {
                pub::Controller::SystemExitMessage payload = { systemField, 0, sessionID };
                Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_EXIT, &payload);
            }

            if (owner.m_TradeOffer != nullptr)
                GetServerInterface()->TerminateTrade(sessionID, 4);

            // Re-selecting the same character skips the player-list removal.
            if (id != m_SelectedCharacter) {
                Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_LOGOUT, &sessionID);

                // The cached group id drops to 0.
                if (owner.m_Group != nullptr) {
                    owner.m_Group->HandleClientLogout(sessionID);
                    ownGroupID = 0;
                }

                unsigned int const maxPlayers = g_Players.GetMaxPlayerCount();
                for (unsigned int other = 1; other <= maxPlayers; ++other) {
                    if (!g_Players.IsValid(other) || other == sessionID)
                        continue;
                    g_ClientInterface->SendServerPlayerListRemove(other, sessionID);
                }

                Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_LOGIN, &sessionID);
            }
        }

        m_SelectedCharacter = id;

        g_ClientInterface->SendServerPlayerListClear(sessionID);

        wchar_t const* const recordName = record.name.c_str();

        // The reputation / player-list exchange with every other session.
        unsigned int const maxPlayers = g_Players.GetMaxPlayerCount();
        for (unsigned int other = 1; other <= maxPlayers; ++other) {
            if (!g_Players.IsValid(other))
                continue;
            PlayerData& otherSlot = g_Players[other];
            // On an MP server, only sessions that have picked a character.
            if (IsMPServer() && otherSlot.m_SelectedCharacter.m_Buffer[0] == '\0')
                continue;

            int otherVibe = otherSlot.m_RepVibe;
            unsigned int otherRank = 0;
            ::Reputation::Vibe::GetRank(otherVibe, otherRank);

            unsigned int otherGroupID = 0;
            if (g_Players.IsValid(other) && otherSlot.m_Group != nullptr)
                otherGroupID = otherSlot.m_Group->GetID();

            // Tell the selecting session about everyone else.
            if (other != sessionID) {
                static wchar_t const badName[] = L">>>BAD   NAME<<<";
                wchar_t const* otherName = badName;
                {
                    FmtStr nameA;
                    FmtStr nameB;
                    int const nameResult = ::Reputation::Vibe::GetName(
                        otherSlot.m_RepVibe, nameA, nameB, otherName);
                    if (nameResult == -2)
                        otherName = badName;
                }
                g_ClientInterface->SendServerPlayerListAdd(sessionID, otherName, other, true);
                g_ClientInterface->SendServerMiscObjUpdatePlayerGroup(sessionID, other, otherGroupID);
                g_ClientInterface->SendServerMiscObjUpdateRank(sessionID, other,
                                                                (int)otherRank);
                g_ClientInterface->SendServerMiscObjUpdateSystem(sessionID, other,
                                                                  otherSlot.m_SystemID);
            }

            // Tell session i (the selecting one included) about the new character, from
            // the RECORD.
            g_ClientInterface->SendServerPlayerListAdd(other, recordName, sessionID, false);
            g_ClientInterface->SendServerMiscObjUpdatePlayerGroup(other, sessionID, ownGroupID);
            g_ClientInterface->SendServerMiscObjUpdateRank(other, sessionID,
                                                            (int)record.rank);
            g_ClientInterface->SendServerMiscObjUpdateSystem(other, sessionID, record.systemID);
        }
    }

    return LoadSelectedCharacter(record, sessionID);
}

// PlayerData::ShouldQueueVisit -- retail FUN_06d4b200 (thiscall): false when the flags,
// ORed with the map's entry for Key, have both 0x10 and 0x08. Callers pass
// (solar+0xb0, CSolar::GetVisitValue()).
bool PlayerData::ShouldQueueVisit(unsigned int key, unsigned char flags) const {
    std::map<unsigned int, unsigned char>::const_iterator found = m_VisitMap.find(key);
    if (found != m_VisitMap.end())
        flags = (unsigned char)(flags | found->second);
    if ((flags & 0x10) != 0 && (flags & 0x08) != 0)
        return false;
    return true;
}

// PlayerData::QueueVisit -- retail FUN_06d4b270 (thiscall): push_back onto the pending
// vector.
void PlayerData::QueueVisit(unsigned int key, unsigned char flags) {
    PlayerData::VisitedState state;
    state.systemID = key;
    state.visitFlags = flags;
    m_VisitedStates.push_back(state);
}

// FUN_06d508a0 (thiscall, RET 8): ORs visitFlags into the committed byte for systemID (+0x3a0),
// inserting the key when absent. IServerImpl::SetVisitedState calls it once per record.
void PlayerData::MergeVisitFlags(unsigned int systemID, unsigned char visitFlags) {
    std::map<unsigned int, unsigned char>::iterator existing = m_VisitMap.find(systemID);
    if (existing != m_VisitMap.end()) {
        existing->second = (unsigned char)(existing->second | visitFlags);
    } else {
        m_VisitMap[systemID] = visitFlags;
    }
}

// CPlayerGroup and pub::Player::SetMsnID always write both, mission first.
void PlayerData::SetGroupMission(unsigned int missionID, unsigned int setBy) {
    m_GroupMissionID = missionID;
    m_GroupMissionSetBy = setBy;
}

// PlayerData::FlushPendingVisits -- retail FUN_06d4b450 (fastcall on the slot): commits the
// pending visit queue (+0x3b8) into the persistent visit map (+0x3a0), adding the
// "committed" bit 0x08 and ORing in the same key's existing flags (FUN_06d15d10 is find).
void PlayerData::FlushPendingVisits() {
    for (size_t index = 0; index < m_VisitedStates.size(); ++index) {
        const PlayerData::VisitedState& pending = m_VisitedStates[index];
        unsigned char flags = (unsigned char)(pending.visitFlags | 0x08);

        std::map<unsigned int, unsigned char>::iterator found =
            m_VisitMap.find(pending.systemID);
        if (found != m_VisitMap.end())
            flags = (unsigned char)(flags | found->second);
        m_VisitMap[pending.systemID] = flags;
    }
    m_VisitedStates.clear();
}

// PlayerData::CheckForCheats -- the gate at the top of retail FUN_06d4ccd0 (the save/land
// record writer; only the gate is ported here). Outside single player and unless the
// +0x34C latch is set, a player in a base is checked by four detectors, in this order:
//   CHEAT_REASON_EXCEEDS_SHIP_SPECS      FUN_06d50120
//   CHEAT_REASON_NOT_SOLD_ON_BASE        FUN_06d4fd20
//   CHEAT_REASON_SHIP_RELATED            FUN_06d4faf0 (price of the whole EquipDescList
//                                        against m_TotalEarned)
//   CHEAT_REASON_SHIP_CAPACITY_EXCEEDED  FUN_06d4faa0
// A hit reports, sets the latch and sends IClient slot +0x24 (m_ClientID, 0). `true` means
// the caller must stop (latch already set, or a cheat just reported).

// Helpers local to this file.
namespace {

    // Retail's cash ceiling, 999999999; every arithmetic path in FUN_06d4faf0 saturates at it.
    int const CASH_CEILING = 0x3b9ac9ff;

    HPAttachmentType const* GunSpecialChain(unsigned int& outCount) {
        // In store order.
        static HPAttachmentType const CHAIN[20] = {
            HP_TYPE_GUN_SPECIAL10, HP_TYPE_TURRET_SPECIAL10,
            HP_TYPE_GUN_SPECIAL9,  HP_TYPE_TURRET_SPECIAL9,
            HP_TYPE_GUN_SPECIAL8,  HP_TYPE_TURRET_SPECIAL8,
            HP_TYPE_GUN_SPECIAL7,  HP_TYPE_TURRET_SPECIAL7,
            HP_TYPE_GUN_SPECIAL6,  HP_TYPE_TURRET_SPECIAL6,
            HP_TYPE_GUN_SPECIAL5,  HP_TYPE_TURRET_SPECIAL5,
            HP_TYPE_GUN_SPECIAL4,  HP_TYPE_TURRET_SPECIAL4,
            HP_TYPE_GUN_SPECIAL3,  HP_TYPE_TURRET_SPECIAL3,
            HP_TYPE_GUN_SPECIAL2,  HP_TYPE_TURRET_SPECIAL2,
            HP_TYPE_GUN_SPECIAL1,  HP_TYPE_TURRET_SPECIAL1};
        outCount = 20;
        return CHAIN;
    }

    // Index of Type in Chain, or Count when Type is not in it -- including Type == 0 ("the
    // hull has no special hardpoint of this family").
    unsigned int HPChainRank(HPAttachmentType const* chain, unsigned int count, HPAttachmentType type) {
        for (unsigned int index = 0; index < count; ++index) {
            if (chain[index] == type)
                return index;
        }
        return count;
    }

    // The first chain entry the hull declares.
    HPAttachmentType BestLegalHP(Archetype::CShipArchetype const& hull, HPAttachmentType const* chain,
                                 unsigned int count) {
        for (unsigned int index = 0; index < count; ++index) {
            if (hull.GetLegalHps(chain[index]) != nullptr)
                return chain[index];
        }
        return HP_TYPE_NONE;
    }

    HPAttachmentType const* ShieldSpecialChain(unsigned int& outCount) {
        // In store order.
        static HPAttachmentType const CHAIN[30] = {
            HP_TYPE_FIGHTER_SHIELD_SPECIAL10, HP_TYPE_ELITE_SHIELD_SPECIAL10, HP_TYPE_FREIGHTER_SHIELD_SPECIAL10,
            HP_TYPE_FIGHTER_SHIELD_SPECIAL9,  HP_TYPE_ELITE_SHIELD_SPECIAL9,  HP_TYPE_FREIGHTER_SHIELD_SPECIAL9,
            HP_TYPE_FIGHTER_SHIELD_SPECIAL8,  HP_TYPE_ELITE_SHIELD_SPECIAL8,  HP_TYPE_FREIGHTER_SHIELD_SPECIAL8,
            HP_TYPE_FIGHTER_SHIELD_SPECIAL7,  HP_TYPE_ELITE_SHIELD_SPECIAL7,  HP_TYPE_FREIGHTER_SHIELD_SPECIAL7,
            HP_TYPE_FIGHTER_SHIELD_SPECIAL6,  HP_TYPE_ELITE_SHIELD_SPECIAL6,  HP_TYPE_FREIGHTER_SHIELD_SPECIAL6,
            HP_TYPE_FIGHTER_SHIELD_SPECIAL5,  HP_TYPE_ELITE_SHIELD_SPECIAL5,  HP_TYPE_FREIGHTER_SHIELD_SPECIAL5,
            HP_TYPE_FIGHTER_SHIELD_SPECIAL4,  HP_TYPE_ELITE_SHIELD_SPECIAL4,  HP_TYPE_FREIGHTER_SHIELD_SPECIAL4,
            HP_TYPE_FIGHTER_SHIELD_SPECIAL3,  HP_TYPE_ELITE_SHIELD_SPECIAL3,  HP_TYPE_FREIGHTER_SHIELD_SPECIAL3,
            HP_TYPE_FIGHTER_SHIELD_SPECIAL2,  HP_TYPE_ELITE_SHIELD_SPECIAL2,  HP_TYPE_FREIGHTER_SHIELD_SPECIAL2,
            HP_TYPE_FIGHTER_SHIELD_SPECIAL1,  HP_TYPE_ELITE_SHIELD_SPECIAL1,  HP_TYPE_FREIGHTER_SHIELD_SPECIAL1};
        outCount = 30;
        return CHAIN;
    }

    // Retail's per-archetype tally, inlined three times in FUN_06d4fd20: a node only
    // contributes when its Count is > 0 and < 1000000.
    int CountArchInList(std::list<EquipDesc> const& items, unsigned int archID) {
        int total = 0;
        for (std::list<EquipDesc>::const_iterator it = items.begin(); it != items.end(); ++it) {
            if (it->m_ArchID != archID)
                continue;
            int const count = it->m_Count;
            if (count > 0 && count < 0xf4240)
                total += count;
        }
        return total;
    }

} // namespace

// FUN_06d4faa0. The x87 compare makes the cheat strictly-greater.
bool PlayerData::HoldOverCapacity() const {
    Archetype::CShipArchetype* hull = Archetype::GetShip(m_ShipArchetype);
    if (hull == nullptr)
        return false;
    return m_Equipment.GetCargoSpaceOccupied() > hull->m_HoldSize;
}

// FUN_06d4faf0 -- the player's whole NET WORTH: cash plus every equipment item priced at
// the current base (combinable: Count * (int)price; otherwise (int)(0.3f*price +
// 0.4999989867f) * Count), plus 0.8 of the hull's price, every add saturating at
// CASH_CEILING. Worth more than m_TotalEarned is the cheat.
// Retail inlines FUN_06d12cd0(BaseDB::FindBase(base), good), which is exactly retail's
// pub::Market::GetPrice (.text:06d18610), so calling GetPrice reproduces its data path:
// the base's stored price ((float)(int)(Price * price_mult), computed at load) on a hit,
// the nominal GoodInfo price on a miss.
int PlayerData::TotalEquipmentValue() const {
    if (m_CurrentBase == 0)
        return 0;

    int total = m_Cash;

    for (std::list<EquipDesc>::const_iterator itemIt = m_Equipment.m_Items.begin();
         itemIt != m_Equipment.m_Items.end(); ++itemIt) {
        EquipDesc const& item = *itemIt;
        unsigned int const goodID = Arch2Good(item.m_ArchID);
        if (goodID == 0)
            continue;

        float price = 0.0f;
        pub::Market::GetPrice(m_CurrentBase, goodID, price);

        int value = 0;
        if (ArchIsCombinable(item.m_ArchID)) {
            value = item.m_Count * (int)price;
        } else {
            // .rdata:06d6ae7c = 0x3e99999a and .rdata:06d6b87c = 0x3effffde.
            value = (int)(0.3f * price + 0.4999989867f) * item.m_Count;
        }

        // Either side over the ceiling pins the running total AT the ceiling.
        if (value > CASH_CEILING || total > CASH_CEILING) {
            total = CASH_CEILING;
        } else {
            total += value;
        }
    }

    int hullValue = 0;
    if ((m_ShipArchetype & 0x3fffffff) != 0) {
        GoodInfoList* goods = GoodListGet();
        CGoodInfo const* shipGood = (goods != nullptr)
            ? goods->FindByShipArch(m_ShipArchetype)
            : nullptr;
        if (shipGood != nullptr) {
            float hullPrice = 0.0f;
            // GoodInfo+0x48 is the good's OWN Id (the market map key,
            // BaseDataList::load_market_data); find_by_ship_arch returns the
            // `shiphull` good, which carries the price.
            pub::Market::GetPrice(m_CurrentBase, shipGood->m_ID, hullPrice);
            hullValue = (int)(0.8f * hullPrice);
            if (hullValue > CASH_CEILING)
                return CASH_CEILING;
        }
    }

    if (total > CASH_CEILING)
        return CASH_CEILING;
    return total + hullValue;
}

// FUN_06d50120 -- reason 3, "Equipment exceeds ship specs". Two 0-terminated chains of
// HpAttachmentType written onto the stack: (fighter, elite, freighter) shield-special 10
// down to 1, and (gun, turret) special 10 down to 1. An item's INDEX in the chain is its
// rank; a SMALLER index is a better hardpoint. The hull's budget is the first chain entry
// get_legal_hps accepts (none: the terminator's index, worse than anything). Cargo-bay
// items and unknown archetypes are skipped; a shield generator ranks its hp type, a gun
// the MAXIMUM of its hp types; beating the hull's rank is cheating.
bool PlayerData::EquipmentExceedsShipSpecs() const {
    Archetype::CShipArchetype* hull = Archetype::GetShip(m_ShipArchetype);
    if (hull == nullptr)
        return false;

    unsigned int shieldCount = 0;
    HPAttachmentType const* shieldChain = ShieldSpecialChain(shieldCount);
    unsigned int gunCount = 0;
    HPAttachmentType const* gunChain = GunSpecialChain(gunCount);

    unsigned int const hullShieldRank =
        HPChainRank(shieldChain, shieldCount, BestLegalHP(*hull, shieldChain, shieldCount));
    unsigned int const hullGunRank =
        HPChainRank(gunChain, gunCount, BestLegalHP(*hull, gunChain, gunCount));

    CacheString const& cargoBayHP = EquipDesc::CARGO_BAY_HP_NAME;

    for (std::list<EquipDesc>::const_iterator itemIt = m_Equipment.m_Items.begin();
         itemIt != m_Equipment.m_Items.end(); ++itemIt) {
        EquipDesc const& item = *itemIt;

        // Retail compares the interned Hardpoint POINTER.
        if (item.m_Hardpoint == cargoBayHP.m_Value)
            continue;

        Archetype::CEquipmentArchetype* equip = Archetype::GetEquipment(item.m_ArchID);
        if (equip == nullptr)
            continue;

        Archetype::AClassType const aClassType = equip->GetClassType();

        if (aClassType == Archetype::A_CLASS_SHIELD_GENERATOR) {
            unsigned int const rank =
                HPChainRank(shieldChain, shieldCount, equip->GetHPType());
            if (rank < hullShieldRank)
                return true;
        }

        // Retail re-reads the class here rather than using an else-if; same
        // observable behaviour.
        if (aClassType != Archetype::A_CLASS_GUN)
            continue;
        Archetype::CGunArchetype const* gunArch = static_cast<Archetype::CGunArchetype const*>(equip);
        HPAttachmentType best = HP_TYPE_NONE;
        int const types = gunArch->GetNumberOfHPTypes();
        for (int typeIndex = 0; typeIndex < types; ++typeIndex) {
            HPAttachmentType const candidate = gunArch->GetHPTypeByIndex(typeIndex);
            if (candidate > best)
                best = candidate;
        }
        unsigned int const rank = HPChainRank(gunChain, gunCount, best);
        if (rank < hullGunRank)
            return true;
    }

    return false;
}

// FUN_06d4fd20 -- reason 2, "Ship or Equipment not sold on base". The market map hangs
// off BaseEntry+0x04 -> BaseData+0x10.
// Step 1 -- only when the ship archetype differs from the landing snapshot: the base
// must sell a ship good (GOOD_CATEGORY_SHIP) whose hull good is this archetype, else
// cheat. On a hit retail copies that good's +0x94 addon list (the default/"low" slot;
// "mid" goes to +0xa0, "high" to +0xac).
// Step 2 -- copy the live EquipDescList; when the ship DID match the snapshot, drop
// every item the snapshot already knew about.
// Step 3 -- every survivor must have an archetype (else cheat) and either be sold here
// (transaction type 0 or 2, the same test pub::Market::GetCommoditiesForSale applies)
// or not exceed the snapshot's count -- unless the ship changed AND the new ship's addon
// list contains it.
bool PlayerData::EquipmentNotSoldOnBase() const {
    if (m_CurrentBase == 0)
        return false;
    // Only FindBase's result is tested (a miss FDUMPs inside it); the BaseData* at
    // entry+0x04 is read untested.
    BaseEntry* base = GetBaseDB()->FindBase(m_CurrentBase);
    if (base == nullptr)
        return false;
    BaseData const& data = *base->m_Data;

    bool const shipUnchanged = (m_EquipSnapshotArch == m_ShipArchetype);

    // Stays empty when the ship did not change.
    std::list<EquipDesc> shipAddons;

    if (!shipUnchanged) {
        CGoodInfo const* shipGood = nullptr;
        for (std::map<unsigned int, MarketGoodInfo>::const_iterator it = data.m_Market.begin();
             it != data.m_Market.end(); ++it) {
            if (it->second.type != TRANSACTION_BUY_AND_SELL &&
                it->second.type != TRANSACTION_SALE_ONLY)
                continue;
            CGoodInfo const* good = GoodList::FindByID(it->second.goodID);
            if (good == nullptr)
                continue;
            if (good->m_Category != (unsigned)GOOD_CATEGORY_SHIP)
                continue;
            // The hull good is read off find_by_id's result with no null test.
            CGoodInfo const* hull = GoodList::FindByID(good->m_HullGoodID);
            if (hull->m_ShipArchID == m_ShipArchetype) {
                shipGood = good;
                break;
            }
        }
        if (shipGood == nullptr)
            return true;
        shipAddons.assign(shipGood->m_AddonLow.begin(), shipGood->m_AddonLow.end());
    }

    EquipDescList work(m_Equipment);

    if (shipUnchanged) {
        for (std::list<EquipDesc>::const_iterator it = m_Equipment.m_Items.begin();
             it != m_Equipment.m_Items.end(); ++it) {
            unsigned short const id = it->m_ID;
            if (m_EquipSnapshot.FindEquipmentItem(id) != nullptr)
                work.RemoveEquipmentItem(id, -1);
        }
    }

    for (std::list<EquipDesc>::const_iterator workIt = work.m_Items.begin();
         workIt != work.m_Items.end(); ++workIt) {
        unsigned int const archID = workIt->m_ArchID;

        if (Archetype::GetEquipment(archID) == nullptr)
            return true;

        unsigned int const goodID = Arch2Good(archID);
        if (goodID != 0) {
            std::map<unsigned int, MarketGoodInfo>::const_iterator it = data.m_Market.find(goodID);
            if (it != data.m_Market.end() &&
                (it->second.type == TRANSACTION_BUY_AND_SELL ||
                 it->second.type == TRANSACTION_SALE_ONLY)) {
                continue; // sold here
            }
        }

        int const accounted = CountArchInList(m_EquipSnapshot.m_Items, archID);
        int const onBoard = CountArchInList(m_Equipment.m_Items, archID);
        if (onBoard <= accounted)
            continue;

        // Ship unchanged: the surplus has no source at all.
        if (shipUnchanged)
            return true;

        // Otherwise it has to come out of the new ship's addon list.
        if (CountArchInList(shipAddons, archID) <= 0)
            return true;
    }

    return false;
}

bool PlayerData::CheckForCheats() {
    if (SinglePlayer())
        return false;

    // One report per session.
    if (m_CheatReported == 1)
        return true;

    // The whole check needs a base to price against.
    if (m_CurrentBase == 0)
        return false;

    CheatReason reason = CHEAT_REASON_NONE;
    if (EquipmentExceedsShipSpecs()) {
        reason = CHEAT_REASON_EXCEEDS_SHIP_SPECS;
    } else if (EquipmentNotSoldOnBase()) {
        reason = CHEAT_REASON_NOT_SOLD_ON_BASE;
    } else if (TotalEquipmentValue() > m_TotalEarned) {
        reason = CHEAT_REASON_SHIP_RELATED;
    } else if (HoldOverCapacity()) {
        reason = CHEAT_REASON_SHIP_CAPACITY_EXCEEDED;
    } else {
        return false;
    }

    ReportCheat(reason);
    m_CheatReported = 1;

    // IClient slot 9, PushToClient(m_ClientID, NULL), with no null test on the interface.
    if (!SinglePlayer())
        ::g_ClientInterface->PushToClient(m_ClientID, nullptr);
    return true;
}

// ===========================================================================
// PlayerData's equipment-list family -- retail FUN_06d4ec10 / FUN_06d4eeb0 / FUN_06d4efc0 /
// FUN_06d4f100 / FUN_06d4f170 / FUN_06d4fc30, thiscall members of PlayerData spelled as free
// functions (declared in PlayerData.h). Four of the six open with the MP gate
// `!IsMPServer() || m_SelectedCharacter[0] != 0`.
// ===========================================================================
bool PlayerData::EquipGateOpen() const {
    if (!IsMPServer())
        return true;
    return m_SelectedCharacter.IsValid();
}

// FUN_06d4ec10. Slot+0x26c is the hull's undamaged collision group list
// (Archetype::EqObj::get_undamaged_collision_group_list, IAT .rdata:06d644a0).
void PlayerData::SetShipArch(unsigned int shipArch) {
    // A non-zero archetype that does not resolve aborts the whole call, notifications
    // included.
    if (shipArch != 0 && Archetype::GetShip(shipArch) == nullptr)
        return;

    // Only when the archetype changes: the list is emptied (even when the archetype will
    // not resolve below), then refilled.
    if (m_ShipArchetype != shipArch) {
        m_CollisionGroups.clear();

        // The low 30 bits, not the whole dword.
        if ((shipArch & 0x3fffffff) != 0) {
            Archetype::CShipArchetype* const arch = Archetype::GetShip(shipArch);
            if (arch != nullptr) {
                arch->GetUndamagedCollisionGroupList(m_CollisionGroups);
            } else {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Error retrieving ship type %u",
                      "E:\\FL\\Scratch\\Source\\Server\\PlayerDB.cpp", 0xd07, shipArch);
            }
        }
    }

    // The store and both notifications are unconditional.
    m_ShipArchetype = shipArch;

    // FLPACKET_SERVER_SETSHIPARCH; no null test on the interface.
    g_ClientInterface->SendServerSetShipArch(m_ClientID, shipArch);
    // Message 0x35 here, NOT the 0 every other member of this family broadcasts.
    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_SHIP_ARCH_SET, &m_ClientID);
}

void PlayerData::ModifyEquipment(unsigned short id, CacheString const& hardpoint, int count,
                                  float health, unsigned char equipped) {
    if (!EquipGateOpen())
        return;

    EquipDesc* item = m_Equipment.FindEquipmentItem(id);
    if (item == nullptr) {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: PlayerData::modify_item(): CLI(%d) ID(0x%X) NEW_STATUS(%f). "
              "Couldn't find item, expect strange inventory behavior",
              "E:\\FL\\Scratch\\Source\\Server\\PlayerDB.cpp", 0xdd7, m_ClientID,
              (unsigned int)id, (double)health);
        return;
    }

    // Four setters; no set_arch_id here.
    item->SetHardpoint(hardpoint);
    item->SetCount(count);
    item->SetStatus(health);
    item->SetEquipped(equipped);

    // No IClient packet on this path, only the controller broadcast.
    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_WORTH_CHANGED, &m_ClientID);
}

// PlayerData::SetRelativeHealth -- retail FUN_06d4ed10 (thiscall, two stack arguments).
// +0x268 is m_RelativeHealth and the first argument is a FLOAT: the arch-group damage
// walker (.text:06d0ba6a) FSTPs CSimple::get_relative_health straight into its slot.
void PlayerData::SetRelativeHealth(float relativeHealth, bool notify) {
    m_RelativeHealth = relativeHealth;
    // IClient slot 22; the health crosses as its raw bits.
    if (notify) {
        g_ClientInterface->SendServerSetHullStatus(m_ClientID, relativeHealth);
    }
}

// FUN_06d4eeb0.
void PlayerData::LoadEquipment(EquipDescList const& newList) {
    if (!EquipGateOpen())
        return;

    m_Equipment = newList;

    // Every element that arrived carrying SUBOBJ_ID_NONE gets a fresh id.
    for (std::list<EquipDesc>::iterator it = m_Equipment.m_Items.begin();
         it != m_Equipment.m_Items.end(); ++it) {
        if (it->m_ID == SUBOBJ_ID_NONE) {
            it->SetID(NextEquipID());
        }
    }

    // FLPACKET_SERVER_SETEQUIPMENT.
    EquipDescVector wire(m_Equipment);
    g_ClientInterface->SendServerSetEquipment(m_ClientID, wire);
    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_WORTH_CHANGED, &m_ClientID);
}

// SubObjectID::EquipIdMaker::CreateEquipID (Common.dll 0xd4560) PRE-increments, so the
// first id after a Reset (0x21) is 0x22.
unsigned short PlayerData::NextEquipID() {
    return m_EquipIDMaker.CreateEquipID();
}

unsigned short PlayerData::AddEquipment(unsigned int archID, CacheString const& hardpoint,
                                         int count, float health, unsigned char equipped,
                                         bool mission, bool notify) {
    if (!EquipGateOpen())
        return SUBOBJ_ID_NONE;

    unsigned short equipID = 0;
    bool combine = false;

    if (ArchIsCombinable(archID) && !mission) {
        // Retail sets the combinable flag BEFORE it knows whether a stack was found, so a
        // miss still adds combinable; it just gets a fresh id.
        combine = true;
        EquipDesc const* existing = m_Equipment.FindMatchingCargo(archID, 0, 1.0f);
        if (existing != nullptr) {
            equipID = existing->m_ID;
        } else {
            equipID = NextEquipID();
        }
    } else {
        equipID = NextEquipID();
    }

    // The six setters, in retail's order; bMission is a plain byte store (06d4f0aa).
    EquipDesc desc;
    desc.SetArchID(archID);
    desc.SetID(equipID);
    desc.SetHardpoint(hardpoint);
    desc.SetCount(count);
    desc.SetStatus(health);
    desc.SetEquipped(equipped);
    desc.m_Mission = mission;

    int const combined = m_Equipment.AddEquipmentItem(desc, combine);

    // FLPACKET_SERVER_SETADDITEM. The client id goes BY VALUE here.
    if (notify) {
        g_ClientInterface->SendServerSetAddItem(m_ClientID, combined, desc);
    }

    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_WORTH_CHANGED, &m_ClientID);
    return equipID;
}

void PlayerData::RemoveEquipment(unsigned short id, int count, bool notify) {
    if (!EquipGateOpen())
        return;

    int const result = m_Equipment.RemoveEquipmentItem(id, count);

    // FLPACKET_SERVER_SETREMOVEITEM.
    if (notify) {
        g_ClientInterface->SendServerSetRemoveItem(m_ClientID, result, id, count);
    }

    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_WORTH_CHANGED, &m_ClientID);
}

// PlayerData::RemoveCargo -- retail FUN_06d4f260 (thiscall): find the matching cargo (a
// miss FDUMPs and returns), then FUN_06d4f100's body inlined.
void PlayerData::RemoveCargo(unsigned int archID, int count, float health, bool notify) {
    EquipDesc const* found = m_Equipment.FindMatchingCargo(archID, count, health);
    if (found == nullptr) {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
              "E:\\FL\\Scratch\\Source\\Server\\PlayerDB.cpp", 0xdea,
              "Tried to remove cargo player doesn't have!");
        return;
    }
    RemoveEquipment(found->m_ID, count, notify);
}

// PlayerData::SetCollisionGroups -- retail FUN_06d4f320. The only writer of +0x26C other
// than SetShipArch. No gate (its caller has one) and no controller broadcast.
void PlayerData::SetCollisionGroups(std::list<CollisionGroupDesc> const& groups) {
    if (&m_CollisionGroups == &groups)
        return;
    m_CollisionGroups = groups;
    g_ClientInterface->SendServerSetCollisionGroups(m_ClientID, m_CollisionGroups);
}

// ===========================================================================
// FUN_06d4f430 -- PlayerData::SetCollisionGroupHealth. Health is the
// group's relative health (sole caller .text:06d0ba27 passes
// CArchGroup::GetRelativeHealth rounded to float).
// ===========================================================================
void PlayerData::SetCollisionGroupHealth(unsigned short groupID, float health)
{
    for (std::list<CollisionGroupDesc>::iterator it = m_CollisionGroups.begin();
         it != m_CollisionGroups.end(); ++it) {
        if (it->id == groupID) {
            it->health = health;
            return;
        }
    }
    // Retail falls off the end of the walk with no diagnostic at all.
}

// PlayerData::GetCash -- retail FUN_06d4f460: clamped on the way out, never written back.
int PlayerData::GetCash() const {
    int cash = m_Cash;
    if (cash < 0)
        return 0;
    if (cash > 999999999)
        cash = 999999999;
    return cash;
}

// PlayerData::SetCash -- retail FUN_06d4f480 (thiscall); the MP selected-character gate,
// then clamp and store. Caller: IServerImpl::ReqSetCash.
void PlayerData::SetCash(int cash) {
    if (IsMPServer() && !m_SelectedCharacter.IsValid())
        return;
    if (cash < 0)
        cash = 0;
    else if (cash > 999999999)
        cash = 999999999;
    m_Cash = cash;
    g_ClientInterface->SendServerSetCash(m_ClientID, cash);
    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_WORTH_CHANGED, &m_ClientID);
}

// PlayerData::AdjustCash -- retail FUN_06d4f4e0 (thiscall). m_TotalEarned is bumped BEFORE
// the MP gate. pub::Player::AdjustCash (0x06d553c0) inlines it with true.
void PlayerData::AdjustCash(int amount, bool countEarned) {
    if (countEarned)
        m_TotalEarned += amount;
    int newCash = m_Cash + amount;
    if (IsMPServer() && !m_SelectedCharacter.IsValid())
        return;
    if (newCash < 0)
        newCash = 0;
    else if (newCash > 999999999)
        newCash = 999999999;
    m_Cash = newCash;
    g_ClientInterface->SendServerSetCash(m_ClientID, newCash);
    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_WORTH_CHANGED, &m_ClientID);
}

// PlayerData::ResetTotalEarned -- retail FUN_06d4f560. Sole caller: IServerImpl::BaseEnter,
// MP only, right before PlayerData::SnapshotEquipment.
void PlayerData::ResetTotalEarned() {
    m_TotalEarned = TotalEquipmentValue();
}

// FUN_06d4fc30.
void PlayerData::SnapshotEquipment() {
    m_EquipSnapshotArch = m_ShipArchetype;
    m_EquipSnapshot = m_Equipment;
}

// PlayerData::SetTradeRequest -- retail FUN_06d50920, called only from
// IServerImpl::RequestTrade. FUN_06d50a40(true) inlined, then -- only when the TARGET slot
// has a client (no range check on the id) -- MY client id appended to its inbound list,
// +0x3d0 = target and IClient slot 107.
void PlayerData::SetTradeRequest(unsigned int targetID) {
    CancelTradeRequest(true);

    PlayerData& target = g_Players[targetID];
    if (target.m_ClientID == 0)
        return;

    target.m_InboundTradeRequests.push_back(m_ClientID);
    m_TradeRequestPartner = targetID;
    g_ClientInterface->SendCommonPlayerTradeRequestTrade(targetID, m_ShipObjectID);
}

// PlayerData::CancelTradeRequest -- retail FUN_06d50a40 (thiscall, ONE stack argument).
// Tells the OUTBOUND partner (+0x3d0) the
// request is gone (IClient slot 108), optionally removes MY client id from the partner's
// inbound list, and clears +0x3d0.
void PlayerData::CancelTradeRequest(bool dropPartnerEntry) {
    if (m_TradeRequestPartner == 0)
        return;

    // MY ship object id, not the partner's.
    g_ClientInterface->SendCommonPlayerTradeStopTradeRequest(m_TradeRequestPartner,
                                                                m_ShipObjectID);

    if (dropPartnerEntry) {
        PlayerSlot* const partner = PlayerDB_GetPlayer(m_TradeRequestPartner);
        if (partner != nullptr) {
            std::vector<unsigned int>& requests = partner->m_InboundTradeRequests;
            for (std::vector<unsigned int>::iterator it = requests.begin();
                 it != requests.end(); ) {
                if (*it == m_ClientID)
                    it = requests.erase(it);
                else
                    ++it;
            }
        }
    }

    m_TradeRequestPartner = 0;
}

// PlayerData::TerminateTrade -- retail FUN_06d50af0 (thiscall, no arguments); four call
// sites, one of them StarSystem::OnObjectDestroyed.
void PlayerData::TerminateTrade() {
    if (m_TradeOffer == nullptr)
        return;
    GetServerInterface()->TerminateTrade(m_ClientID, 0);
}
