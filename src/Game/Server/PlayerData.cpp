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
#include "SaveGame.h"
#include "Common/CmnMisc.h"
#include "Common/Reputation.h"
#include "Space/SrvGameObject.h"
#include "Server/CharacterSet.h"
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

// Outside single player, IClient::PushToClient(ClientID, a null packet), with no null test
// on the interface. Callers: BaseExit's two refusals and LocationExit's refusal. RemoteClient's
// PushToClient takes a null packet as the order to disconnect that client.
// Retail: 0x06d48d20
void PlayerData::SendClientNullPacket() {
    if (SinglePlayer()) return;
    g_ClientInterface->PushToClient(ClientID, nullptr);
}

// PlayerData::LoginAccount -- only caller PlayerDB::LoadUserData. A locked account returns
// LOGIN_ACCOUNT_LOCKED, a banned one LOGIN_BANNED. The name copy is an unbounded wcscpy.
// LOGIN_NO_CHARACTER unless the directory is accessible; every saved character loaded
// (LoadSavedCharacter) makes it LOGIN_ACCEPTED. In single player a missing Restart.fl is
// created and loaded; in MP the login is logged and the account's directory path stored
// with no null test. The account is looked up a second time at the end (CreateAccount may
// have inserted it).
// Retail: 0x06d48e80
unsigned char PlayerData::LoginAccount(const char* accountDir, const LoginInfo& info,
                                        unsigned int sessionID) {
    {
        CaseInsensitiveWString loginName(info.AccountName, wcslen(info.AccountName));
        Account = g_Players.FindAccountFromName(loginName);
    }
    CAccount* account = Account;
    if (account != nullptr) {
        if (account->Locked)
            return LOGIN_ACCOUNT_LOCKED;
        if (!account->NotBanned)
            return LOGIN_BANNED;
    }
    ClientID = sessionID;
    if (account != nullptr)
        account->ClientID = sessionID;
    wcscpy(AccountName, info.AccountName);

    unsigned char result = LOGIN_NO_CHARACTER;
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
            if (!SinglePlayer()) {                                          // re-tested as in the original
                g_Fdump(FDUMP_NOTICE, "LOG: Login on account %S (\"%s\")\n",
                      info.AccountName, accountDir);
            }
            Account->SetDirectoryPath(accountDir);
        }
    }

    SystemID = 0;
    ShipObjectID = 0;
    CreatedShipID = 0;
    CurrentBase = 0;
    EnteredBaseID = 0;
    LastBaseID = 0;
    CurrentLocation = 0;
    CharID = 0;
    {
        CaseInsensitiveWString loginName(info.AccountName, wcslen(info.AccountName));
        Account = g_Players.FindAccountFromName(loginName);
    }
    ExitedBaseID = 0;
    return result;
}

// PlayerData::Teardown -- the prologue that touches other slots and subsystems, then the
// field wipe.
//  (a) the OUTBOUND trade request (TradeRequestPartner): a stop-trade-request notice to
//      the partner with g_Players[ClientID].ShipObjectID (indexed by client id, NOT
//      session id), and our id pulled out of the partner's inbound list;
//  (b) every INBOUND request: a requester whose own TradeRequestPartner is set gets the
//      same notification and its TradeRequestPartner cleared; then the list is erased;
//  (c) the reputation vibe freed (-1, not 0, is the empty sentinel);
//  (d) the CAccount marked logged out (ClientID = 0);
//  (e) SubObjectID::EquipIDMaker::Reset on EquipIDGenerator.
// Retail: 0x06d49230
void PlayerData::Teardown() {
    PlayerDB& db = g_Players;

    // (a) No bounds checks anywhere, and IClient is called with no null test.
    if (TradeRequestPartner != 0) {
        unsigned int const partner = TradeRequestPartner;
        g_ClientInterface->SendCommonPlayerTradeStopTradeRequest(partner,
                                                                  db[ClientID].ShipObjectID);
        // A list remove(value): EVERY node equal to our client id goes.
        std::vector<unsigned int>& partnerInbound = db[partner].InboundTradeRequests;
        for (size_t index = 0; index < partnerInbound.size();) {
            if (partnerInbound[index] == ClientID) {
                partnerInbound.erase(partnerInbound.begin()
                                     + (std::ptrdiff_t)index);
            } else {
                ++index;
            }
        }
        TradeRequestPartner = 0;
    }

    // (b) Each node's session indexes Players raw.
    for (size_t index = 0; index < InboundTradeRequests.size(); ++index) {
        PlayerData& requesterSlot = db[InboundTradeRequests[index]];
        if (requesterSlot.TradeRequestPartner == 0) continue;
        g_ClientInterface->SendCommonPlayerTradeStopTradeRequest(requesterSlot.TradeRequestPartner,
                                                                  db[requesterSlot.ClientID].ShipObjectID);
        requesterSlot.TradeRequestPartner = 0;
    }
    InboundTradeRequests.clear();

    // (c)
    if (RepVibe != -1) {
        Reputation::Vibe::Free(RepVibe);
        RepVibe = -1;
    }

    // The field wipe, in the original's order. AccountName and both costumes get the 0xcd
    // fill.
    std::memset(AccountName, 0xcd, sizeof(AccountName));
    SavedCharacters.clear();
    ShipArchetype = 0;
    RelativeHealth = 0.0f;
    Equipment.Clear();
    CollisionGroups.clear();
    std::memset(&ComCostume, 0xcd, sizeof(ComCostume));
    VoiceLength = 0;
    Voice[0] = '\0';
    std::memset(&BaseCostume, 0xcd, sizeof(BaseCostume));
    InitialPos = {0.0f, 0.0f, 0.0f};
    for (int cell = 0; cell < 9; ++cell)
        (&InitialOrnt.e[0][0])[cell] = (cell % 4 == 0) ? 1.0f : 0.0f;
    // 0x29a (666), the original's fill value.
    Cash = 0x29a;
    NumKills = 0;
    NumMissionSuccesses = 0;
    NumMissionFailures = 0;
    AutosaveSkipPending = 0;
    SaveFailureCount = 0;
    ClientID = 0;
    CheatReported = 0;

    // (d) Account itself is NOT cleared.
    CAccount* account = Account;
    if (account != nullptr) {
        account->ClientID = 0;
    }

    // (e) Reset stores 0x21.
    EquipIDGenerator.Reset();

    SystemID = 0;
    ShipObjectID = 0;
    CreatedShipID = 0;
    CurrentBase = 0;
    EnteredBaseID = 0;
    LastBaseID = 0;
    CurrentLocation = 0;
    CharID = 0;
    ExitedBaseID = 0;
    StartingRing.ID = CreateID("NO WHERE");
    SelectedCharacter.Invalidate();
    // GroupMissionID is left alone.
    Group = nullptr;
    GroupMissionSetBy = 0;
    VisitMap.clear();
    // Not touched: RankLevel, MoneyNeededToNextRank, TotalEarned, the equipment
    // snapshot, WeaponGroupName, MissionLog, InterfaceState, the pending
    // visits vector, DifficultyScale, TradeOffer, GroupMissionID.
}

// PlayerData::PlayerData -- run by PlayerDB::Init over every slot. The original leaves as
// operator new returned: AccountName, MoneyNeededToNextRank, both costumes' accessory ids,
// Cash, the three mission counters, AutosaveSkipPending, InterfaceState, SystemID,
// CurrentBase, LastBaseID, CurrentLocation, CharID and ExitedBaseID. Here they are zeroed
// so a fresh slot is deterministic (as SavedCharacter's constructor does).
// Retail: 0x06d494f0
PlayerData::PlayerData()
    : CurrentLocation(0), CurrentBase(0), Cash(0), SystemID(0), ShipArchetype(0),
      EnteredBaseID(0), Equipment(), CollisionGroups(), EquipSnapshotArch(0),
      EquipSnapshot(), VoiceLength(0), RankLevel(0), MoneyNeededToNextRank(0),
      DifficultyScale(1.0f), NumKills(0), NumMissionSuccesses(0),
      NumMissionFailures(0), RepVibe(-1), RelativeHealth(0.0f), Group(nullptr),
      GroupMissionID(0), GroupMissionSetBy(0), TotalEarned(0), ClientID(0),
      CheatReported(0), AutosaveSkipPending(0), SaveFailureCount(0), StartingRing{0},
      SelectedCharacter(), WeaponGroupName(), InterfaceState(0), MissionLog(),
      VisitMap(), VisitedStates(), EquipIDGenerator(), TradeOffer(nullptr),
      TradeRequestPartner(0), InboundTradeRequests(), ShipObjectID(0),
      LastBaseID(0), Account(nullptr), SavedCharacters(), CreatedShipID(0),
      CharID(0), ExitedBaseID(0) {
    for (int part = 0; part < 4; ++part) {
        ComCostume.PartIDs[part] = 0;
        BaseCostume.PartIDs[part] = 0;
    }
    ComCostume.AccessoryCount = 0;
    BaseCostume.AccessoryCount = 0;
    Voice[0] = '\0';
    // Not written by the original: zeroed for determinism only.
    for (int accessory = 0; accessory < 8; ++accessory) {
        ComCostume.AccessoryIDs[accessory] = 0;
        BaseCostume.AccessoryIDs[accessory] = 0;
    }
    for (size_t index = 1; index < sizeof(Voice); ++index)
        Voice[index] = '\0';
    for (size_t index = 0; index < sizeof(AccountName) / sizeof(AccountName[0]); ++index)
        AccountName[index] = L'\0';
    // Zero Vector, identity 3x3.
    InitialPos = {0.0f, 0.0f, 0.0f};
    for (int cell = 0; cell < 9; ++cell)
        (&InitialOrnt.e[0][0])[cell] = (cell % 4 == 0) ? 1.0f : 0.0f;
}

// PlayerData::CheckPositionBound -- outside single player, a live ship whose squared
// distance from the origin is strictly greater than 750000^2 (equal or unordered passes) is
// destroyed and false returned. The original sums in x87 extended precision, this code in
// double; they can only disagree within a double ulp of 5.625e11. Sole caller:
// IServerImpl::SPObjUpdate.
// Retail: 0x06d498f0
bool PlayerData::CheckPositionBound(Vector const* position) {
    if (SinglePlayer())
        return true;
    CSrvGameObject* const shipObj = Server_LookupLiveObject(ShipObjectID);
    if (shipObj == nullptr)
        return true;
    double const x = position->x;
    double const y = position->y;
    double const z = position->z;
    double const distSq = x * x + y * y + z * z;
    // A ship may be up to 750000 units from the system origin.
    double const MAX_DISTANCE_SQUARED = 750000.0 * 750000.0;
    if (!(distSq > MAX_DISTANCE_SQUARED))
        return true;
    shipObj->Destroy(DESTROY_FUSE, ShipObjectID);
    return false;
}

// Helpers local to this file.
namespace
{
    // The character list's sort order. True when newObject goes BEFORE
    // existing: Restart.fl first, then AutoSave.fl, then the more recent save.
    // Retail: 0x06d49960
    bool CharacterInfoGoesBefore(CharacterSet::CharacterInfo const& newObject,
                                  CharacterSet::CharacterInfo const& existing) {
        if (newObject.IsRestart != existing.IsRestart)
            return newObject.IsRestart != 0;
        if (newObject.IsAutoSave != existing.IsAutoSave)
            return newObject.IsAutoSave != 0;
        FILETIME newTime;
        newTime.dwLowDateTime = newObject.TimestampLow;
        newTime.dwHighDateTime = newObject.TimestampHigh;
        FILETIME existingTime;
        existingTime.dwLowDateTime = existing.TimestampLow;
        existingTime.dwHighDateTime = existing.TimestampHigh;
        LONG const order = CompareFileTime(&newTime, &existingTime);
        if (order == -1)
            return false;
        return order == 1;
    }
} // namespace

// PlayerData::BuildCharacterSet -- only caller: CharacterInfoReq, when its bool is false.
// Retail: 0x06d499c0
void PlayerData::BuildCharacterSet(CharacterSet& out) {
    // IsMPServer() twice, as in the original: an MP server with a selected character
    // leaves the world first.
    if (IsMPServer() && (!IsMPServer() || SelectedCharacter.Buffer[0] != '\0')) {
        AutoSave();

        // The session id is the slot's own ClientID.
        unsigned int const sessionID = ClientID;
        PlayerData& owner = g_Players[sessionID];

        PlayerDB_LeaveSystem(owner, sessionID);
        PlayerDB_LeaveBase(owner, sessionID);

        unsigned int const systemField = owner.SystemID;
        if ((systemField & FLIDMaker::ID_VALUE_MASK) != 0) {
            pub::Controller::SystemExitMessage payload = { systemField, 0, sessionID };
            Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_EXIT, &payload);
        }

        if (owner.TradeOffer != nullptr)
            GetServerInterface()->TerminateTrade(sessionID, 4);
    }

    char restartName[0x104];
    char autoSaveName[0x104];
    sprintf(restartName, "%s.fl", "Restart");
    sprintf(autoSaveName, "%s.fl", "AutoSave");

    // Every record, in key order.
    for (std::map<CharacterID, PlayerData::SavedCharacter>::const_iterator it =
             SavedCharacters.begin();
         it != SavedCharacters.end(); ++it) {
        PlayerData::SavedCharacter const& saved = it->second;

        CharacterSet::CharacterInfo* info = new CharacterSet::CharacterInfo();

        info->ID = it->first;
        info->IsRestart = (unsigned char)(_stricmp(restartName, saved.FileName) == 0);
        info->IsAutoSave = (unsigned char)(_stricmp(autoSaveName, saved.FileName) == 0);
        info->Name = saved.Name;
        info->Description = saved.Description;
        info->DescripStrID = saved.DescripStrID;
        info->TimestampLow = saved.TimestampLow;
        info->TimestampHigh = saved.TimestampHigh;

        // The autosave's description becomes L"" and its strid AUTOSAVE_DESCRIP_STRID.
        if (info->IsAutoSave != 0) {
            info->Description = L"";
            info->DescripStrID = CharacterSet::CharacterInfo::AUTOSAVE_DESCRIP_STRID;
        }

        info->ShipArchetype = saved.ShipArchetype;
        info->Money = saved.Money;
        info->NumKills = saved.NumKills;
        info->NumMissionSuccesses = saved.NumMissionSuccesses;
        info->NumMissionFailures = saved.NumMissionFailures;
        info->HullStatus = saved.HullStatus;
        info->Equipment = saved.Equipment;
        info->CollisionGroups = saved.CollisionGroups;
        info->SystemID = saved.SystemID;
        info->BaseID = saved.BaseID;
        info->LocationID = saved.LocationID;
        info->VoiceID = CreateID(saved.Voice.Data);
        info->Rank = saved.Rank;
        info->BaseCostume.CopyFrom(&saved.BaseCostume);
        info->ComCostume.CopyFrom(&saved.ComCostume);

        // Sorted insert: linked after the node before the first one it goes before;
        // running off the end appends.
        MetaNode<CharacterSet::CharacterInfo>* node = nullptr;
        MetaNode<CharacterSet::CharacterInfo>* previous = nullptr;
        bool placed = false;
        while (out.Characters.Traverse(node, true)) {
            if (CharacterInfoGoesBefore(*info, *node->Data)) {
                out.Characters.InsertAfter(previous, info);
                placed = true;
                break;
            }
            previous = node;
        }
        if (!placed)
            out.Characters.Append(info);
    }

    // The failed-save counter travels with the list and is reset.
    out.SaveFailureCount = SaveFailureCount;
    SaveFailureCount = 0;
}

// PlayerData::DestroyCharacter -- only caller IServerImpl::DestroyCharacter.
// Retail: 0x06d49f60
bool PlayerData::DestroyCharacter(CharacterID const& id, unsigned int sessionID) {
    // Deleting the selected character deselects it first.
    if (SelectedCharacter == id)
        DeselectCharacter(sessionID);

    std::map<CharacterID, PlayerData::SavedCharacter>::iterator it =
        SavedCharacters.find(id);
    if (it == SavedCharacters.end())
        return false;
    PlayerData::SavedCharacter& record = it->second;

    // Restart.fl is never deleted.
    char restartName[0x200];
    sprintf(restartName, "%s.fl", "Restart");
    if (_stricmp(record.FileName, restartName) == 0)
        return false;

    // <accts>\<account dir>\<file name>: the account hash in MP, wcstombs in SP.
    char accountDirName[0x104];
    if (IsMPServer()) {
        Server_AccountDirName(accountDirName, AccountName);
    } else {
        wcstombs(accountDirName, AccountName, 0x104);
    }
    // The original reuses one buffer as both the second _makepath's dir and its output;
    // two buffers here, because the debug CRT may fill the destination first.
    char accountDir[0x104];
    _makepath(accountDir, nullptr, Server_GetAccountsRoot(), accountDirName, nullptr);
    char path[0x104];
    _makepath(path, nullptr, accountDir, record.FileName, nullptr);

    // Lower-cases the RECORD's own file name, in place.
    _strlwr(record.FileName);

    CaseInsensitiveString characterKey(record.FileName);
    g_Players.DeleteCharacterFromID(characterKey);

    _unlink(path);

    SavedCharacters.erase(it);

    if (!SinglePlayer()) {
        g_Fdump(FDUMP_NOTICE, "LOG: Delete character on account %S (\"%s\")\n",
              AccountName, path);
    }
    return true;
}

// Retail: 0x06d4a1e0
bool PlayerData::HasSelectedCharacter() const
{
    if (!IsMPServer())
        return true;
    return SelectedCharacter.Buffer[0] != '\0';
}

// Constants local to this file.
namespace
{
    // GetCharacterName's fallback; otherwise the result aliases the vibe's own name buffer.
    const wchar_t g_ChatBadName[] = L">>>BAD   NAME<<<";
} // namespace

// Retail: 0x06d4eda0
const wchar_t* PlayerData::GetCharacterName() const
{
    const wchar_t* displayName = g_ChatBadName;
    FmtStr name1;
    FmtStr name2;
    if (::Reputation::Vibe::GetName(RepVibe, name1, name2, displayName) == -2)
        displayName = g_ChatBadName;
    return displayName;
}

// PlayerData::ReloadShipData -- the name is from the FDUMP text. In single player it
// FDUMPs and execution CONTINUES. Restores the base hull status
// and collision groups from the selected character's record (operator[], so a missing
// record is inserted default), keeps the record's mounted base equipment plus every
// unmounted shield battery / repair kit / munition / mine / countermeasure currently
// carried (no null test on the archetype), and writes that list back to the slot and to
// both of the record's lists.
// Retail: 0x06d4a200
void PlayerData::ReloadShipData() {
    if (!IsMPServer()) {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s",
              "E:\\FL\\Scratch\\Source\\Server\\PlayerDB.cpp", 0x70e,
              "reload_ship_data() is not valid in singleplayer\n");
    }
    CurrentBase = LastBaseID;

    PlayerData::SavedCharacter& record =
        SavedCharacters[SelectedCharacter];

    RelativeHealth = record.BaseHullStatus;
    CollisionGroups = record.BaseCollisionGroups;

    std::list<EquipDesc> kept;
    std::list<EquipDesc>::const_iterator base;
    for (base = record.BaseEquipment.begin(); base != record.BaseEquipment.end();
         ++base) {
        if (base->Equipped)
            kept.push_back(*base);
    }
    std::list<EquipDesc>::const_iterator cur;
    for (cur = Equipment.begin(); cur != Equipment.end(); ++cur) {
        if (cur->Equipped)
            continue;
        Archetype::AClassType const aClassType =
            Archetype::GetEquipment(cur->ArchID)->GetClassType();
        if (aClassType == Archetype::A_CLASS_SHIELD_BATTERY ||
            aClassType == Archetype::A_CLASS_REPAIR_KIT ||
            aClassType == Archetype::A_CLASS_MUNITION ||
            aClassType == Archetype::A_CLASS_MINE ||
            aClassType == Archetype::A_CLASS_COUNTER_MEASURE) {
            kept.push_back(*cur);
        }
    }

    Equipment.Clear();
    Equipment.Assign(kept.begin(), kept.end());
    record.BaseEquipment = Equipment;
    record.Equipment = Equipment;
}

// PlayerData::DeselectCharacter -- leaving the world without logging out: logout's system /
// base / trade teardown, the player-list removal and PLAYER_LOGIN, then the selection is
// dropped. `this` is only read for SelectedCharacter; everything else goes through
// g_Players[sessionID].
// Retail: 0x06d4a4a0
void PlayerData::DeselectCharacter(unsigned int sessionID) {
    if (SinglePlayer())
        return;
    PlayerData& owner = g_Players[sessionID];
    if (!SelectedCharacter.IsValid())
        return;

    PlayerDB_LeaveSystem(owner, sessionID);
    PlayerDB_LeaveBase(owner, sessionID);

    // Vestigial, as in Cleanup / Logout.
    unsigned int const systemField = owner.SystemID;
    if ((systemField & FLIDMaker::ID_VALUE_MASK) != 0) {
        pub::Controller::SystemExitMessage payload = { systemField, 0, sessionID };
        Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_EXIT, &payload);
    }

    if (owner.TradeOffer != nullptr)
        GetServerInterface()->TerminateTrade(sessionID, 4);

    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_LOGOUT, &sessionID);

    if (owner.Group != nullptr)
        owner.Group->HandleClientLogout(sessionID);

    // No null test on the interface.
    unsigned int const maxPlayers = g_Players.GetMaxPlayerCount();
    for (unsigned int other = 1; other <= maxPlayers; ++other) {
        if (!g_Players.IsValid(other) || other == sessionID)
            continue;
        g_ClientInterface->SendServerPlayerListRemove(other, sessionID);
    }

    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_LOGIN, &sessionID);

    SelectedCharacter.Buffer[0] = '\0';
}

// PlayerData::SelectCharacter -- only caller IServerImpl::CharacterSelect. This is the head
// and the MP-only front; the shared tail is PlayerData::LoadSelectedCharacter
// (CharacterFile.cpp). g_Players[sessionID] is recomputed from the argument rather than
// using `this`.
// Retail: 0x06d4a5d0
bool PlayerData::SelectCharacter(CharacterID const& id, unsigned int sessionID) {
    std::map<CharacterID, PlayerData::SavedCharacter>::iterator found =
        SavedCharacters.find(id);
    if (found == SavedCharacters.end())
        return false;
    PlayerData::SavedCharacter const& record = found->second;

    // SinglePlayer() twice (the first result is discarded); single player skips the whole
    // front.
    SinglePlayer();
    if (!SinglePlayer()) {
        PlayerData& owner = g_Players[sessionID];

        unsigned int ownGroupID = 0;
        if (g_Players.IsValid(sessionID) && owner.Group != nullptr)
            ownGroupID = owner.Group->GetID();

        // Only when a character is already selected.
        if (SelectedCharacter.Buffer[0] != '\0') {
            PlayerDB_LeaveSystem(owner, sessionID);
            PlayerDB_LeaveBase(owner, sessionID);

            unsigned int const systemField = owner.SystemID;
            if ((systemField & FLIDMaker::ID_VALUE_MASK) != 0) {
                pub::Controller::SystemExitMessage payload = { systemField, 0, sessionID };
                Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_EXIT, &payload);
            }

            if (owner.TradeOffer != nullptr)
                GetServerInterface()->TerminateTrade(sessionID, 4);

            // Re-selecting the same character skips the player-list removal.
            if (id != SelectedCharacter) {
                Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_LOGOUT, &sessionID);

                // The cached group id drops to 0.
                if (owner.Group != nullptr) {
                    owner.Group->HandleClientLogout(sessionID);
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

        SelectedCharacter = id;

        g_ClientInterface->SendServerPlayerListClear(sessionID);

        wchar_t const* const recordName = record.Name.c_str();

        // The reputation / player-list exchange with every other session.
        unsigned int const maxPlayers = g_Players.GetMaxPlayerCount();
        for (unsigned int other = 1; other <= maxPlayers; ++other) {
            if (!g_Players.IsValid(other))
                continue;
            PlayerData& otherSlot = g_Players[other];
            // On an MP server, only sessions that have picked a character.
            if (IsMPServer() && otherSlot.SelectedCharacter.Buffer[0] == '\0')
                continue;

            int otherVibe = otherSlot.RepVibe;
            unsigned int otherRank = 0;
            ::Reputation::Vibe::GetRank(otherVibe, otherRank);

            unsigned int otherGroupID = 0;
            if (g_Players.IsValid(other) && otherSlot.Group != nullptr)
                otherGroupID = otherSlot.Group->GetID();

            // Tell the selecting session about everyone else.
            if (other != sessionID) {
                static wchar_t const badName[] = L">>>BAD   NAME<<<";
                wchar_t const* otherName = badName;
                {
                    FmtStr nameA;
                    FmtStr nameB;
                    int const nameResult = ::Reputation::Vibe::GetName(
                        otherSlot.RepVibe, nameA, nameB, otherName);
                    if (nameResult == -2)
                        otherName = badName;
                }
                g_ClientInterface->SendServerPlayerListAdd(sessionID, otherName, other, true);
                g_ClientInterface->SendServerMiscObjUpdatePlayerGroup(sessionID, other, otherGroupID);
                g_ClientInterface->SendServerMiscObjUpdateRank(sessionID, other,
                                                                (int)otherRank);
                g_ClientInterface->SendServerMiscObjUpdateSystem(sessionID, other,
                                                                  otherSlot.SystemID);
            }

            // Tell session `other` (the selecting one included) about the new character,
            // from the RECORD.
            g_ClientInterface->SendServerPlayerListAdd(other, recordName, sessionID, false);
            g_ClientInterface->SendServerMiscObjUpdatePlayerGroup(other, sessionID, ownGroupID);
            g_ClientInterface->SendServerMiscObjUpdateRank(other, sessionID,
                                                            (int)record.Rank);
            g_ClientInterface->SendServerMiscObjUpdateSystem(other, sessionID, record.SystemID);
        }
    }

    return LoadSelectedCharacter(record, sessionID);
}

// PlayerData::ShouldQueueVisit -- false when the flags, ORed with the map's entry for key,
// have both VISIT_SHIPS and VISIT_EQUIPMENT. Callers pass the solar's id and
// CSolar::GetVisitValue().
// Retail: 0x06d4b200
bool PlayerData::ShouldQueueVisit(unsigned int key, unsigned char flags) const {
    std::map<unsigned int, unsigned char>::const_iterator found = VisitMap.find(key);
    if (found != VisitMap.end())
        flags = (unsigned char)(flags | found->second);
    if ((flags & VISIT_SHIPS) != 0 && (flags & VISIT_EQUIPMENT) != 0)
        return false;
    return true;
}

// PlayerData::QueueVisit -- push_back onto the pending vector.
// Retail: 0x06d4b270
void PlayerData::QueueVisit(unsigned int key, unsigned char flags) {
    PlayerData::VisitedState state;
    state.SystemID = key;
    state.VisitFlags = flags;
    VisitedStates.push_back(state);
}

// ORs visitFlags into the committed byte for systemID (VisitMap),
// inserting the key when absent. IServerImpl::SetVisitedState calls it once per record.
// Retail: 0x06d508a0
void PlayerData::MergeVisitFlags(unsigned int systemID, unsigned char visitFlags) {
    std::map<unsigned int, unsigned char>::iterator existing = VisitMap.find(systemID);
    if (existing != VisitMap.end()) {
        existing->second = (unsigned char)(existing->second | visitFlags);
    } else {
        VisitMap[systemID] = visitFlags;
    }
}

// CPlayerGroup and pub::Player::SetMsnID always write both, mission first.
void PlayerData::SetGroupMission(unsigned int missionID, unsigned int setBy) {
    GroupMissionID = missionID;
    GroupMissionSetBy = setBy;
}

// PlayerData::FlushPendingVisits -- commits the pending visit queue (VisitedStates) into
// the persistent visit map (VisitMap), adding the "committed" bit 0x08 and ORing in the
// same key's existing flags.
// Retail: 0x06d4b450
void PlayerData::FlushPendingVisits() {
    for (size_t index = 0; index < VisitedStates.size(); ++index) {
        const PlayerData::VisitedState& pending = VisitedStates[index];
        unsigned char flags = (unsigned char)(pending.VisitFlags | 0x08);

        std::map<unsigned int, unsigned char>::iterator found =
            VisitMap.find(pending.SystemID);
        if (found != VisitMap.end())
            flags = (unsigned char)(flags | found->second);
        VisitMap[pending.SystemID] = flags;
    }
    VisitedStates.clear();
}

// PlayerData::CheckForCheats -- the gate at the top of the save/land record writer
// (SerializeToFile). Outside single player and unless the CheatReported latch is set, a
// player in a base is checked by four detectors, in this order:
//   CHEAT_REASON_EXCEEDS_SHIP_SPECS      EquipmentExceedsShipSpecs
//   CHEAT_REASON_NOT_SOLD_ON_BASE        EquipmentNotSoldOnBase
//   CHEAT_REASON_SHIP_RELATED            TotalEquipmentValue (price of the whole
//                                        EquipDescList against TotalEarned)
//   CHEAT_REASON_SHIP_CAPACITY_EXCEEDED  HoldOverCapacity
// A hit reports, sets the latch and sends IClient::PushToClient(ClientID, null). `true`
// means the caller must stop (latch already set, or a cheat just reported).

// Helpers local to this file.
namespace {

    // The cash ceiling: GetCash, SetCash and AdjustCash clamp to it, and every arithmetic
    // path in TotalEquipmentValue saturates at it.
    int const CASH_CEILING = 999999999;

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

    // Index of type in chain, or count when type is not in it -- including type == 0 ("the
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

    // The per-archetype tally, inlined three times in EquipmentNotSoldOnBase: a node only
    // contributes when its Count is > 0 and < 1000000.
    int CountArchInList(std::list<EquipDesc> const& items, unsigned int archID) {
        int total = 0;
        for (std::list<EquipDesc>::const_iterator it = items.begin(); it != items.end(); ++it) {
            if (it->ArchID != archID)
                continue;
            int const count = it->Count;
            if (count > 0 && count < 0xf4240)
                total += count;
        }
        return total;
    }

} // namespace

// The x87 compare makes the cheat strictly-greater.
// Retail: 0x06d4faa0
bool PlayerData::HoldOverCapacity() const {
    Archetype::CShipArchetype* hull = Archetype::GetShip(ShipArchetype);
    if (hull == nullptr)
        return false;
    return Equipment.GetCargoSpaceOccupied() > hull->HoldSize;
}

// The player's whole NET WORTH: cash plus every equipment item priced at the current base
// (combinable: Count * (int)price; otherwise (int)(0.3f*price + 0.4999989867f) * Count),
// plus 0.8 of the hull's price, every add saturating at CASH_CEILING. Worth more than
// TotalEarned is the cheat.
// The original inlines the body of pub::Market::GetPrice, so calling GetPrice gives the
// same data path: the base's stored price ((float)(int)(Price * price_mult), computed at
// load) on a hit, the nominal CGoodInfo price on a miss.
// Retail: 0x06d4faf0
int PlayerData::TotalEquipmentValue() const {
    if (CurrentBase == 0)
        return 0;

    int total = Cash;

    for (std::list<EquipDesc>::const_iterator itemIt = Equipment.begin();
         itemIt != Equipment.end(); ++itemIt) {
        EquipDesc const& item = *itemIt;
        unsigned int const goodID = Arch2Good(item.ArchID);
        if (goodID == 0)
            continue;

        float price = 0.0f;
        pub::Market::GetPrice(CurrentBase, goodID, price);

        int value = 0;
        if (ArchIsCombinable(item.ArchID)) {
            value = item.Count * (int)price;
        } else {
            // 0.3f and 0.4999989867f are the original's float constants.
            value = (int)(0.3f * price + 0.4999989867f) * item.Count;
        }

        // Either side over the ceiling pins the running total AT the ceiling.
        if (value > CASH_CEILING || total > CASH_CEILING) {
            total = CASH_CEILING;
        } else {
            total += value;
        }
    }

    int hullValue = 0;
    if ((ShipArchetype & FLIDMaker::ID_VALUE_MASK) != 0) {
        GoodInfoList* goods = GoodListGet();
        CGoodInfo const* shipGood = (goods != nullptr)
            ? goods->FindByShipArch(ShipArchetype)
            : nullptr;
        if (shipGood != nullptr) {
            float hullPrice = 0.0f;
            // CGoodInfo::ID is the good's OWN id (the market map key,
            // BaseDataList::LoadMarketData); FindByShipArch returns the
            // `shiphull` good, which carries the price.
            pub::Market::GetPrice(CurrentBase, shipGood->ID, hullPrice);
            hullValue = (int)(0.8f * hullPrice);
            if (hullValue > CASH_CEILING)
                return CASH_CEILING;
        }
    }

    if (total > CASH_CEILING)
        return CASH_CEILING;
    return total + hullValue;
}

// Reason 3, "Equipment exceeds ship specs". Two chains of HPAttachmentType: (fighter,
// elite, freighter) shield-special 10 down to 1, and (gun, turret) special 10 down to 1.
// An item's INDEX in the chain is its rank; a SMALLER index is a better hardpoint. The
// hull's budget is the first chain entry GetLegalHps accepts (none: the chain length,
// worse than anything). Cargo-bay
// items and unknown archetypes are skipped; a shield generator ranks its hp type, a gun
// the MAXIMUM of its hp types; beating the hull's rank is cheating.
// Retail: 0x06d50120
bool PlayerData::EquipmentExceedsShipSpecs() const {
    Archetype::CShipArchetype* hull = Archetype::GetShip(ShipArchetype);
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

    for (std::list<EquipDesc>::const_iterator itemIt = Equipment.begin();
         itemIt != Equipment.end(); ++itemIt) {
        EquipDesc const& item = *itemIt;

        // Compares the interned Hardpoint POINTER, as in the original.
        if (item.Hardpoint.Value == cargoBayHP.Value)
            continue;

        Archetype::CEquipmentArchetype* equip = Archetype::GetEquipment(item.ArchID);
        if (equip == nullptr)
            continue;

        Archetype::AClassType const aClassType = equip->GetClassType();

        if (aClassType == Archetype::A_CLASS_SHIELD_GENERATOR) {
            unsigned int const rank =
                HPChainRank(shieldChain, shieldCount, equip->GetHPType());
            if (rank < hullShieldRank)
                return true;
        }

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

// Reason 2, "Ship or Equipment not sold on base". The market map is the base's
// BaseData::Market.
// Step 1 -- only when the ship archetype differs from the landing snapshot: the base
// must sell a ship good (GOOD_CATEGORY_SHIP) whose hull good is this archetype, else
// cheat. On a hit that good's AddonLow list (the default slot; not AddonMid or
// AddonHigh) is copied.
// Step 2 -- copy the live EquipDescList; when the ship DID match the snapshot, drop
// every item the snapshot already knew about.
// Step 3 -- every survivor must have an archetype (else cheat) and either be sold here
// (transaction type 0 or 2, the same test pub::Market::GetCommoditiesForSale applies)
// or not exceed the snapshot's count -- unless the ship changed AND the new ship's addon
// list contains it.
// Retail: 0x06d4fd20
bool PlayerData::EquipmentNotSoldOnBase() const {
    if (CurrentBase == 0)
        return false;
    // Only FindBase's result is tested (a miss FDUMPs inside it); the entry's BaseData* is
    // read untested.
    BaseEntry* base = GetBaseDB()->FindBase(CurrentBase);
    if (base == nullptr)
        return false;
    BaseData const& data = *base->Data;

    bool const shipUnchanged = (EquipSnapshotArch == ShipArchetype);

    // Stays empty when the ship did not change.
    std::list<EquipDesc> shipAddons;

    if (!shipUnchanged) {
        CGoodInfo const* shipGood = nullptr;
        for (std::map<unsigned int, MarketGoodInfo>::const_iterator it = data.Market.begin();
             it != data.Market.end(); ++it) {
            if (it->second.Type != TRANSACTION_BUY_AND_SELL &&
                it->second.Type != TRANSACTION_SALE_ONLY)
                continue;
            CGoodInfo const* good = GoodList::FindByID(it->second.GoodID);
            if (good == nullptr)
                continue;
            if (good->Category != (unsigned)GOOD_CATEGORY_SHIP)
                continue;
            // The hull good is read off FindByID's result with no null test.
            CGoodInfo const* hull = GoodList::FindByID(good->HullGoodID);
            if (hull->ShipArchID == ShipArchetype) {
                shipGood = good;
                break;
            }
        }
        if (shipGood == nullptr)
            return true;
        shipAddons.assign(shipGood->AddonLow.begin(), shipGood->AddonLow.end());
    }

    EquipDescList work(Equipment);

    if (shipUnchanged) {
        for (std::list<EquipDesc>::const_iterator it = Equipment.begin();
             it != Equipment.end(); ++it) {
            unsigned short const id = it->ID;
            if (EquipSnapshot.FindEquipmentItem(id) != nullptr)
                work.RemoveEquipmentItem(id, -1);
        }
    }

    for (std::list<EquipDesc>::const_iterator workIt = work.begin();
         workIt != work.end(); ++workIt) {
        unsigned int const archID = workIt->ArchID;

        if (Archetype::GetEquipment(archID) == nullptr)
            return true;

        unsigned int const goodID = Arch2Good(archID);
        if (goodID != 0) {
            std::map<unsigned int, MarketGoodInfo>::const_iterator it = data.Market.find(goodID);
            if (it != data.Market.end() &&
                (it->second.Type == TRANSACTION_BUY_AND_SELL ||
                 it->second.Type == TRANSACTION_SALE_ONLY)) {
                continue; // sold here
            }
        }

        int const accounted = CountArchInList(EquipSnapshot.GetItems(), archID);
        int const onBoard = CountArchInList(Equipment.GetItems(), archID);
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
    if (CheatReported == 1)
        return true;

    // The whole check needs a base to price against.
    if (CurrentBase == 0)
        return false;

    CheatReason reason = CHEAT_REASON_NONE;
    if (EquipmentExceedsShipSpecs()) {
        reason = CHEAT_REASON_EXCEEDS_SHIP_SPECS;
    } else if (EquipmentNotSoldOnBase()) {
        reason = CHEAT_REASON_NOT_SOLD_ON_BASE;
    } else if (TotalEquipmentValue() > TotalEarned) {
        reason = CHEAT_REASON_SHIP_RELATED;
    } else if (HoldOverCapacity()) {
        reason = CHEAT_REASON_SHIP_CAPACITY_EXCEEDED;
    } else {
        return false;
    }

    ReportCheat(reason);
    CheatReported = 1;

    // PushToClient(ClientID, NULL), with no null test on the interface.
    if (!SinglePlayer())
        ::g_ClientInterface->PushToClient(ClientID, nullptr);
    return true;
}

// ===========================================================================
// PlayerData's equipment-list family -- SetShipArch, LoadEquipment, AddEquipment,
// RemoveEquipment, ModifyEquipment and SnapshotEquipment. Four of the six open with the MP
// gate `!IsMPServer() || SelectedCharacter[0] != 0`.
// ===========================================================================
bool PlayerData::EquipGateOpen() const {
    if (!IsMPServer())
        return true;
    return SelectedCharacter.IsValid();
}

// CollisionGroups is the hull's undamaged collision group list
// (GetUndamagedCollisionGroupList).
// Retail: 0x06d4ec10
void PlayerData::SetShipArch(unsigned int shipArch) {
    // A non-zero archetype that does not resolve aborts the whole call, notifications
    // included.
    if (shipArch != 0 && Archetype::GetShip(shipArch) == nullptr)
        return;

    // Only when the archetype changes: the list is emptied (even when the archetype will
    // not resolve below), then refilled.
    if (ShipArchetype != shipArch) {
        CollisionGroups.clear();

        // The low 30 bits, not the whole dword.
        if ((shipArch & FLIDMaker::ID_VALUE_MASK) != 0) {
            Archetype::CShipArchetype* const arch = Archetype::GetShip(shipArch);
            if (arch != nullptr) {
                arch->GetUndamagedCollisionGroupList(CollisionGroups);
            } else {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Error retrieving ship type %u",
                      "E:\\FL\\Scratch\\Source\\Server\\PlayerDB.cpp", 0xd07, shipArch);
            }
        }
    }

    // The store and both notifications are unconditional.
    ShipArchetype = shipArch;

    // FLPACKET_SERVER_SETSHIPARCH; no null test on the interface.
    g_ClientInterface->SendServerSetShipArch(ClientID, shipArch);
    // PLAYER_SHIP_ARCH_SET here, NOT the PLAYER_WORTH_CHANGED every other member of this
    // family broadcasts.
    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_SHIP_ARCH_SET, &ClientID);
}

// Retail: 0x06d4f170
void PlayerData::ModifyEquipment(unsigned short id, CacheString const& hardpoint, int count,
                                  float health, unsigned char equipped) {
    if (!EquipGateOpen())
        return;

    EquipDesc* item = Equipment.FindEquipmentItem(id);
    if (item == nullptr) {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: PlayerData::modify_item(): CLI(%d) ID(0x%X) NEW_STATUS(%f). "
              "Couldn't find item, expect strange inventory behavior",
              "E:\\FL\\Scratch\\Source\\Server\\PlayerDB.cpp", 0xdd7, ClientID,
              (unsigned int)id, (double)health);
        return;
    }

    // Four setters; no SetArchID here.
    item->SetHardpoint(hardpoint);
    item->SetCount(count);
    item->SetStatus(health);
    item->SetEquipped(equipped);

    // No IClient packet on this path, only the controller broadcast.
    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_WORTH_CHANGED, &ClientID);
}

// PlayerData::SetRelativeHealth -- the first argument is a FLOAT: the arch-group damage
// walker stores CSimple::GetRelativeHealth's result straight into it.
// Retail: 0x06d4ed10
void PlayerData::SetRelativeHealth(float relativeHealth, bool notify) {
    RelativeHealth = relativeHealth;
    // FLPACKET_SERVER_SETHULLSTATUS; the health crosses as its raw bits.
    if (notify) {
        g_ClientInterface->SendServerSetHullStatus(ClientID, relativeHealth);
    }
}

// Retail: 0x06d4eeb0
void PlayerData::LoadEquipment(EquipDescList const& newList) {
    if (!EquipGateOpen())
        return;

    Equipment = newList;

    // Every element that arrived carrying SUBOBJ_ID_NONE gets a fresh id.
    for (std::list<EquipDesc>::iterator it = Equipment.begin();
         it != Equipment.end(); ++it) {
        if (it->ID == SUBOBJ_ID_NONE) {
            it->SetID(NextEquipID());
        }
    }

    // FLPACKET_SERVER_SETEQUIPMENT.
    EquipDescVector wire(Equipment);
    g_ClientInterface->SendServerSetEquipment(ClientID, wire);
    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_WORTH_CHANGED, &ClientID);
}

// SubObjectID::EquipIDMaker::CreateEquipID PRE-increments, so the first id after a Reset
// (0x21) is 0x22.
unsigned short PlayerData::NextEquipID() {
    return EquipIDGenerator.CreateEquipID();
}

// Retail: 0x06d4efc0
unsigned short PlayerData::AddEquipment(unsigned int archID, CacheString const& hardpoint,
                                         int count, float health, unsigned char equipped,
                                         bool mission, bool notify) {
    if (!EquipGateOpen())
        return SUBOBJ_ID_NONE;

    unsigned short equipID = 0;
    bool combine = false;

    if (ArchIsCombinable(archID) && !mission) {
        // The combinable flag is set BEFORE it is known whether a stack was found, so a
        // miss still adds combinable; it just gets a fresh id.
        combine = true;
        EquipDesc const* existing = Equipment.FindMatchingCargo(archID, 0, 1.0f);
        if (existing != nullptr) {
            equipID = existing->ID;
        } else {
            equipID = NextEquipID();
        }
    } else {
        equipID = NextEquipID();
    }

    // The six setters, in the original's order; Mission is a plain byte store.
    EquipDesc desc;
    desc.SetArchID(archID);
    desc.SetID(equipID);
    desc.SetHardpoint(hardpoint);
    desc.SetCount(count);
    desc.SetStatus(health);
    desc.SetEquipped(equipped);
    desc.Mission = mission;

    int const combined = Equipment.AddEquipmentItem(desc, combine);

    // FLPACKET_SERVER_SETADDITEM. The client id goes BY VALUE here.
    if (notify) {
        g_ClientInterface->SendServerSetAddItem(ClientID, combined, desc);
    }

    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_WORTH_CHANGED, &ClientID);
    return equipID;
}

// Retail: 0x06d4f100
void PlayerData::RemoveEquipment(unsigned short id, int count, bool notify) {
    if (!EquipGateOpen())
        return;

    int const result = Equipment.RemoveEquipmentItem(id, count);

    // FLPACKET_SERVER_SETREMOVEITEM.
    if (notify) {
        g_ClientInterface->SendServerSetRemoveItem(ClientID, result, id, count);
    }

    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_WORTH_CHANGED, &ClientID);
}

// PlayerData::RemoveCargo -- find the matching cargo (a miss FDUMPs and returns), then
// RemoveEquipment, which the original inlines.
// Retail: 0x06d4f260
void PlayerData::RemoveCargo(unsigned int archID, int count, float health, bool notify) {
    EquipDesc const* found = Equipment.FindMatchingCargo(archID, count, health);
    if (found == nullptr) {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
              "E:\\FL\\Scratch\\Source\\Server\\PlayerDB.cpp", 0xdea,
              "Tried to remove cargo player doesn't have!");
        return;
    }
    RemoveEquipment(found->ID, count, notify);
}

// PlayerData::SetCollisionGroups -- no gate (its caller has one) and no controller
// broadcast.
// Retail: 0x06d4f320
void PlayerData::SetCollisionGroups(std::list<CollisionGroupDesc> const& groups) {
    if (&CollisionGroups == &groups)
        return;
    CollisionGroups = groups;
    g_ClientInterface->SendServerSetCollisionGroups(ClientID, CollisionGroups);
}

// ===========================================================================
// PlayerData::SetCollisionGroupHealth. health is the group's relative health (the sole
// caller passes ArchGroup::GetRelativeHealth rounded to float).
// ===========================================================================
// Retail: 0x06d4f430
void PlayerData::SetCollisionGroupHealth(unsigned short groupID, float health)
{
    for (std::list<CollisionGroupDesc>::iterator it = CollisionGroups.begin();
         it != CollisionGroups.end(); ++it) {
        if (it->ID == groupID) {
            it->Health = health;
            return;
        }
    }
    // An absent id falls off the end of the walk with no diagnostic at all.
}

// PlayerData::GetCash -- clamped on the way out, never written back.
// Retail: 0x06d4f460
int PlayerData::GetCash() const {
    int cash = Cash;
    if (cash < 0)
        return 0;
    if (cash > CASH_CEILING)
        cash = CASH_CEILING;
    return cash;
}

// PlayerData::SetCash -- the MP selected-character gate, then clamp and store. Caller:
// IServerImpl::ReqSetCash.
// Retail: 0x06d4f480
void PlayerData::SetCash(int cash) {
    if (IsMPServer() && !SelectedCharacter.IsValid())
        return;
    if (cash < 0)
        cash = 0;
    else if (cash > CASH_CEILING)
        cash = CASH_CEILING;
    Cash = cash;
    g_ClientInterface->SendServerSetCash(ClientID, cash);
    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_WORTH_CHANGED, &ClientID);
}

// PlayerData::AdjustCash -- TotalEarned is bumped BEFORE the MP gate.
// pub::Player::AdjustCash inlines it with true.
// Retail: 0x06d4f4e0
void PlayerData::AdjustCash(int amount, bool countEarned) {
    if (countEarned)
        TotalEarned += amount;
    int newCash = Cash + amount;
    if (IsMPServer() && !SelectedCharacter.IsValid())
        return;
    if (newCash < 0)
        newCash = 0;
    else if (newCash > CASH_CEILING)
        newCash = CASH_CEILING;
    Cash = newCash;
    g_ClientInterface->SendServerSetCash(ClientID, newCash);
    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_WORTH_CHANGED, &ClientID);
}

// PlayerData::ResetTotalEarned -- sole caller: IServerImpl::BaseEnter, MP only, right
// before PlayerData::SnapshotEquipment.
// Retail: 0x06d4f560
void PlayerData::ResetTotalEarned() {
    TotalEarned = TotalEquipmentValue();
}

// Retail: 0x06d4fc30
void PlayerData::SnapshotEquipment() {
    EquipSnapshotArch = ShipArchetype;
    EquipSnapshot = Equipment;
}

// PlayerData::SetTradeRequest -- called only from IServerImpl::RequestTrade.
// CancelTradeRequest(true), then -- only when the TARGET slot has a client (no range check
// on the id) -- MY client id appended to its inbound list, TradeRequestPartner = target
// and the request-trade notice to the target.
// Retail: 0x06d50920
void PlayerData::SetTradeRequest(unsigned int targetID) {
    CancelTradeRequest(true);

    PlayerData& target = g_Players[targetID];
    if (target.ClientID == 0)
        return;

    target.InboundTradeRequests.push_back(ClientID);
    TradeRequestPartner = targetID;
    g_ClientInterface->SendCommonPlayerTradeRequestTrade(targetID, ShipObjectID);
}

// PlayerData::CancelTradeRequest -- tells the OUTBOUND partner (TradeRequestPartner) the
// request is gone, optionally removes MY client id from the partner's inbound list, and
// clears TradeRequestPartner.
// Retail: 0x06d50a40
void PlayerData::CancelTradeRequest(bool dropPartnerEntry) {
    if (TradeRequestPartner == 0)
        return;

    // MY ship object id, not the partner's.
    g_ClientInterface->SendCommonPlayerTradeStopTradeRequest(TradeRequestPartner,
                                                                ShipObjectID);

    if (dropPartnerEntry) {
        PlayerSlot* const partner = PlayerDB_GetPlayer(TradeRequestPartner);
        if (partner != nullptr) {
            std::vector<unsigned int>& requests = partner->InboundTradeRequests;
            for (std::vector<unsigned int>::iterator it = requests.begin();
                 it != requests.end(); ) {
                if (*it == ClientID)
                    it = requests.erase(it);
                else
                    ++it;
            }
        }
    }

    TradeRequestPartner = 0;
}

// PlayerData::TerminateTrade -- four call sites, one of them StarSystem::OnObjectDestroyed.
// Retail: 0x06d50af0
void PlayerData::TerminateTrade() {
    if (TradeOffer == nullptr)
        return;
    GetServerInterface()->TerminateTrade(ClientID, 0);
}
