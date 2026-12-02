// The player database: PlayerDB (accounts, login and logout, character creation and deletion,
// lookups, the message of the day, local user paths) and PlayerData, the record of one connected
// client (cash, equipment, cargo, trade requests, cheat checks, character select).
//
// Saving and loading characters is in server_characterfile.cpp.
//
// Retail: Server.dll, classes PlayerDB and PlayerData.

#include "../include/server_pub.h"
#include "../include/common_net.h"
#include "../include/common_physys.h"
#include "../include/common_id.h"
#include "../include/server_playerdata.h"
#include "../include/server_savefile.h" // Server_AccountDirName / Server_GetAccountsRoot (FUN_06d49f60)
#include "../include/common_ini.h"
#include "../include/common_misc.h"
#include "../include/common_universe.h"
#include "../include/common_reputation.h"
#include "../include/server_sysdb.h"
#include "../include/server_gameobject.h" // GameObject's +0x154..+0x160 slots (StarSystem::RemovePlayer/unload)
#include "../include/DALib.h"          // DALib::g_Data (SrvAsteroid's GetFileSysPath calls)
#include "../include/readfile.h"       // IFileSystem::GetFileSysPath (+0x84), create_restart_file
#include "../include/server_characterset.h" // CharacterSet (FUN_06d499c0)
#include "../include/server_basedb.h"
#include "../include/rpc_iclient.h"
#include "server_internal.h"
#include <windows.h>
#include <mmsystem.h>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <cmath>
#include <string>
#include <vector>
#include <list>
#include <map>
#include <new>          // placement new: Observer is constructed into a raw
                        // player-list node, as std::list's _Construct does
#include <io.h>
#include <direct.h>
#include <wchar.h>
#include "../include/server_iserverimpl.h"   // IServerImpl, Server
#include "../include/server_cobject.h"
#include "../include/server_controller.h"
#include <cstddef>

namespace GlobalReputation = ::Reputation;

// ===========================================================================
// The save-file writer family: retail FUN_06d460f0, FUN_06d46370, FUN_06d46930
// and FUN_06d4ccd0. Key names, format strings and source fields are taken from
// the listing at the address in each comment.
// ===========================================================================

// Server_GetAccountsRoot -- retail FUN_06d460f0. Returns one static 0x104 buffer
// (DAT_06d90158), so a caller can pass the result as _makepath's `dir` and reuse its
// own locals. Declared in server_savefile.h (also used by server_characterfile.cpp).
static char g_AccountsRoot[260];

// g_CheatMessage / LoadCheatMessage -- retail .data:06d8d160 and FUN_06d46150, the last
// thing PlayerDB::init does. MP only: <exe dir>\CheatMessage.txt is read as raw UTF-16
// (at most 0x50 wchar) over the default L"Possible cheating detected: ". The consumer is
// PlayerData::ReportCheat below.
static wchar_t g_CheatMessage[0x50] = L"Possible cheating detected: ";

// Retail DAT_06d902f8, see server_savefile.h.
char g_ServerLastSavePath[0x104];

char const* Server_GetAccountsRoot() {
    char userDataPath[260];
    GetUserDataPath(userDataPath);
    _makepath(g_AccountsRoot, nullptr, userDataPath,
              IsMPServer() ? "Accts\\MultiPlayer" : "Accts", nullptr);
    return g_AccountsRoot;
}

// Server_AccountDirName -- retail FUN_06d46370, the MP account-directory name
// "%02x-%08x" (wcslen(name), crc).
//
// The CRC is the Rocksoft-model engine Common.dll's CFLIDMaker uses, but a separate
// instance in Server.dll configured by LAB_06d46250 (DAT_06d90138..DAT_06d9014d):
// register width 32, crc width 31, poly 0x8005, XorIn = XorOut = 0, reflect-in and
// table path both on. The finalize (.text:06d4645a) differs from CreateID and must not
// be copied from it: no `>> (32 - width)` fold-back and no 0x80000000 top bit, so the
// account hash is byteswap32(crc & 0x7fffffff). The input is the lowercased wide name,
// 2 * wcslen bytes.

namespace {

    const unsigned int ACCOUNT_CRC_WIDTH = 31;

    unsigned int g_AccountCRCTable[256];

    // The bit-overlay reflect CFLIDMaker uses; Server.dll has its own copy.
    unsigned int AccountCRCReflect(unsigned int value, unsigned int bitCount) {
        unsigned int result = value;
        unsigned int source = value;
        for (unsigned int bitIndex = 0; bitIndex < bitCount; ++bitIndex) {
            unsigned int mask = 1u << ((bitCount - bitIndex) - 1);
            if ((source & 1) == 0)
                result &= ~mask;
            else
                result |= mask;
            source >>= 1;
        }
        return result;
    }

    const unsigned int ACCOUNT_CRC_POLY = 0x8005;

    bool g_AccountCRCTableReady = false;

    void AccountCRCBuildTable() {
        if (g_AccountCRCTableReady)
            return;
        unsigned int const topBit = 1u << (ACCOUNT_CRC_WIDTH - 1);
        unsigned int const mask = ((topBit - 1) * 2u + 1u) | 1u;
        for (unsigned int index = 0; index < 256; ++index) {
            // Reflect-in reflects the table index byte first.
            unsigned int work = AccountCRCReflect(index, 8) & 0xff;
            work <<= (ACCOUNT_CRC_WIDTH - 8);
            for (int bit = 0; bit < 8; ++bit) {
                if ((work & topBit) != 0)
                    work = (work << 1) ^ ACCOUNT_CRC_POLY;
                else
                    work <<= 1;
            }
            // Reflect-out folds the entry back.
            work = AccountCRCReflect(work, ACCOUNT_CRC_WIDTH);
            g_AccountCRCTable[index] = work & mask;
        }
        g_AccountCRCTableReady = true;
    }

    const unsigned int ACCOUNT_CRC_REGISTER_WIDTH = 32;

} // namespace

// Server_AccountCRC -- reset/update/finalize over the DAT_06d8fd38 engine: reset to
// XorIn, FUN_06d46850 (block update; FUN_06d466f0 is the one-byte step), FUN_06d467b0
// (finalize). Only the reflect-in + table branch is live in retail: the two flags are
// written solely by the static initializer (both 1). Declared in server_savefile.h.
unsigned int Server_AccountCRC(unsigned char const* bytes, unsigned int byteCount) {
    AccountCRCBuildTable();

    unsigned int crc = 0; // XorIn
    for (unsigned int i = 0; i < byteCount; ++i)
        crc = g_AccountCRCTable[(crc & 0xff) ^ bytes[i]] ^ (crc >> 8);

    // Finalize, reflect path: mask with XorOut (0), then the byte-gather loop.
    unsigned int const topBit = 1u << (ACCOUNT_CRC_WIDTH - 1);
    unsigned int const mask = ((topBit - 1) * 2u + 1u) | 1u;
    unsigned int remain = crc & mask;
    unsigned int folded = 0;
    for (unsigned int shift = 8; shift <= ACCOUNT_CRC_REGISTER_WIDTH; shift += 8) {
        folded |= (remain & 0xff) << (ACCOUNT_CRC_REGISTER_WIDTH - shift);
        remain >>= 8;
    }
    return folded;
}

// Declared in server_savefile.h.
void Server_AccountDirName(char* out, wchar_t const* accountName) {
    // No null check in retail.
    unsigned int const length = (unsigned int)wcslen(accountName);

    // Retail _wcsdup + _wcslwr; towlower on a local copy is the same transform.
    std::wstring lowered;
    lowered.reserve(length);
    for (unsigned int i = 0; i < length; ++i)
        lowered.push_back((wchar_t)towlower(accountName[i]));

    unsigned int const folded = Server_AccountCRC(
        reinterpret_cast<unsigned char const*>(lowered.c_str()), length * 2);

    sprintf(out, "%02x-%08x", length, folded);
}

// Server_WriteCostume -- retail FUN_06d46930, cdecl (writer, prefix, costume). Writes one
// "<prefix><part>" key per body part via find_bodypart + get_name; a zero part id, a
// missed part or a null name skips the line. Note the body/head slot swap below. The
// prefix is "" for the worn costume and "com_" (.rdata:06d6b12c) for the comm costume;
// Server.dll has no literal "com_body". The writer is SaveGame_Writer (WriteString is
// vtable +0x14).
static void Server_WriteCostume(ISave& save, char const* prefix, Costume const& cost) {
    CostumeDescriptions const* descriptions = GetCostumeDescriptions();
    if (descriptions == nullptr)
        return;

    struct CostumePart {
        int typeID;
        int partSlot;
        char const* format;
    };
    static const CostumePart parts[4] = {
        { 0, 1, "%sbody" },
        { 1, 0, "%shead" },
        { 2, 2, "%slefthand" },
        { 3, 3, "%srighthand" },
    };

    for (int i = 0; i < 4; ++i) {
        unsigned int const partID = cost.m_PartIDs[parts[i].partSlot];
        if (partID == 0)
            continue;
        char const* partName = descriptions->GetPartName(parts[i].typeID, partID);
        if (partName == nullptr)
            continue;
        char key[128];
        sprintf_s(key, parts[i].format, prefix);
        save.WriteString(key, partName);
    }
}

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
        CiWString loginName(info.accountName, wcslen(info.accountName));
        m_AccountPtr = g_Players.FindAccountFromName(loginName);
    }
    CAccount* account = m_AccountPtr;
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
            m_AccountPtr->m_DirectoryPath = accountDir;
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
        CiWString loginName(info.accountName, wcslen(info.accountName));
        m_AccountPtr = g_Players.FindAccountFromName(loginName);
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

    // (d) m_AccountPtr itself is NOT cleared.
    CAccount* account = m_AccountPtr;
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
    m_GroupPtr = nullptr;
    m_GroupMissionSetBy = 0;
    m_VisitMap.clear();
    // Not touched by retail: m_RankLevel, +0x288, m_TotalEarned, the equipment
    // snapshot, m_WeaponGroupName, m_MissionLog, m_InterfaceState, the pending
    // visits vector, m_DifficultyScale, m_TradeOffer, m_GroupMissionID.
}

// ===========================================================================
// PlayerDB class implementation
// ===========================================================================

// The one PlayerDB, `?Players@@3VPlayerDB@@A` (ordinal 352, .data:06d90260, CRT initializer
// 0x06d50b10), defined near the bottom of this file and declared in server_pub.h.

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
      m_NumMissionFailures(0), m_RepVibe(-1), m_RelativeHealth(0.0f), m_GroupPtr(nullptr),
      m_GroupMissionID(0), m_GroupMissionSetBy(0), m_TotalEarned(0), m_ClientID(0),
      m_CheatReported(0), m_SkipNextAutosave(0), m_SaveFailureCount(0), m_StartingRing(0),
      m_SelectedCharacter(), m_WeaponGroupName(), m_InterfaceState(0), m_MissionLog(),
      m_VisitMap(), m_VisitedStates(), m_EquipIDMaker(), m_TradeOffer(nullptr),
      m_TradeRequestPartner(0), m_InboundTradeRequests(), m_ShipObjectID(0),
      m_LastBaseID(0), m_AccountPtr(nullptr), m_SavedCharacters(), m_CreatedShipID(0),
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

// FUN_06d49960 (cdecl): the character list's sort order. True when New goes BEFORE
// Existing: Restart.fl first, then AutoSave.fl, then the more recent save.
static bool CharacterInfoGoesBefore(CharacterSet::CharacterInfo const& newObject,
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
            unsigned int payload[3];
            payload[0] = systemField;
            payload[1] = 0;
            payload[2] = sessionID;
            Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_EXIT, payload);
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
        CharacterInfoCopyCostume(info->baseCostume, saved.baseCostume);
        CharacterInfoCopyCostume(info->comCostume, saved.comCostume);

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

    CiString characterKey(record.fileName);
    g_Players.DeleteCharacterFromID(characterKey);

    _unlink(path);

    m_SavedCharacters.erase(it);

    if (!SinglePlayer()) {
        g_Fdump(FDUMP_NOTICE, "LOG: Delete character on account %S (\"%s\")\n",
              m_AccountName, path);
    }
    return true;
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
        unsigned int payload[3];
        payload[0] = systemField;
        payload[1] = 0;
        payload[2] = sessionID;
        Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_EXIT, payload);
    }

    if (owner.m_TradeOffer != nullptr)
        GetServerInterface()->TerminateTrade(sessionID, 4);

    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_LOGOUT, &sessionID);

    if (owner.m_GroupPtr != nullptr)
        owner.m_GroupPtr->HandleClientLogout(sessionID);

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
// PlayerData::LoadSelectedCharacter (server_characterfile.cpp). Players[sid] is recomputed from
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
        if (g_Players.IsValid(sessionID) && owner.m_GroupPtr != nullptr)
            ownGroupID = owner.m_GroupPtr->GetID();

        // Only when a character is already selected.
        if (m_SelectedCharacter.m_Buffer[0] != '\0') {
            PlayerDB_LeaveSystem(owner, sessionID);
            PlayerDB_LeaveBase(owner, sessionID);

            unsigned int const systemField = owner.m_SystemID;
            if ((systemField & 0x3fffffff) != 0) {
                unsigned int payload[3];
                payload[0] = systemField;
                payload[1] = 0;
                payload[2] = sessionID;
                Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_EXIT, payload);
            }

            if (owner.m_TradeOffer != nullptr)
                GetServerInterface()->TerminateTrade(sessionID, 4);

            // Re-selecting the same character skips the player-list removal.
            if (id != m_SelectedCharacter) {
                Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_LOGOUT, &sessionID);

                // The cached group id drops to 0.
                if (owner.m_GroupPtr != nullptr) {
                    owner.m_GroupPtr->HandleClientLogout(sessionID);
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
            if (g_Players.IsValid(other) && otherSlot.m_GroupPtr != nullptr)
                otherGroupID = otherSlot.m_GroupPtr->GetID();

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

// PlayerData::ReportCheat -- retail FUN_06d4f570; its only caller is the gate
// PlayerData::CheckForCheats (FUN_06d4ccd0, latch +0x34C, gated on the current base).
//  (1) FDUMP "LOG: Possible cheating detected (%s) by %s (%s)!" with the reason, the
//      character name (from the vibe, fallback L">>>BAD   NAME<<<", three spaces) and the
//      slot's AccountName, both as NARROW copies built with a truncating (char) cast.
//  (2) StyleNode(0xd681) + TextNode(g_CheatMessage) + TextNode(characterName).
//  (3) On a successful encode, IServerImpl::SubmitChat(CHAT_ID(0), Size, buffer,
//      DAT_06d902c8 = 0x00010000, -1); the `unsigned long` is the BYTE COUNT.
//  (4) A line appended to <UserDataPath>\Accts[\MultiPlayer]\cheaters.log.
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

namespace {

    // FUN_06d4faa0. The x87 compare makes the cheat strictly-greater.
    bool PlayerData_HoldOverCapacity(PlayerData const& slot) {
        Archetype::CShipArchetype* hull = Archetype::GetShip(slot.m_ShipArchetype);
        if (hull == nullptr)
            return false;
        return slot.m_Equipment.GetCargoSpaceOccupied() > hull->m_HoldSize;
    }

    // Retail's cash ceiling, 999999999; every arithmetic path in FUN_06d4faf0 saturates at it.
    int const CASH_CEILING = 0x3b9ac9ff;

    // FUN_06d4faf0 -- the player's whole NET WORTH: cash plus every equipment item priced at
    // the current base (combinable: Count * (int)price; otherwise (int)(0.3f*price +
    // 0.4999989867f) * Count), plus 0.8 of the hull's price, every add saturating at
    // CASH_CEILING. Worth more than m_TotalEarned is the cheat.
    // Retail inlines FUN_06d12cd0(BaseDB::FindBase(base), good), which is exactly retail's
    // pub::Market::GetPrice (.text:06d18610), so calling GetPrice reproduces its data path:
    // the base's stored price ((float)(int)(Price * price_mult), computed at load) on a hit,
    // the nominal GoodInfo price on a miss.
    int PlayerData_TotalEquipmentValue(PlayerData const& slot) {
        if (slot.m_CurrentBase == 0)
            return 0;

        int total = slot.m_Cash;

        for (std::list<EquipDesc>::const_iterator itemIt = slot.m_Equipment.m_Items.begin();
             itemIt != slot.m_Equipment.m_Items.end(); ++itemIt) {
            EquipDesc const& item = *itemIt;
            unsigned int const goodID = Arch2Good(item.m_ArchID);
            if (goodID == 0)
                continue;

            float price = 0.0f;
            pub::Market::GetPrice(slot.m_CurrentBase, goodID, price);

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
        if ((slot.m_ShipArchetype & 0x3fffffff) != 0) {
            GoodInfoList* goods = GoodListGet();
            CGoodInfo const* shipGood = (goods != nullptr)
                ? goods->FindByShipArch(slot.m_ShipArchetype)
                : nullptr;
            if (shipGood != nullptr) {
                float hullPrice = 0.0f;
                // GoodInfo+0x48 is the good's OWN Id (the market map key,
                // BaseDataList::load_market_data); find_by_ship_arch returns the
                // `shiphull` good, which carries the price.
                pub::Market::GetPrice(slot.m_CurrentBase, shipGood->m_ID, hullPrice);
                hullValue = (int)(0.8f * hullPrice);
                if (hullValue > CASH_CEILING)
                    return CASH_CEILING;
            }
        }

        if (total > CASH_CEILING)
            return CASH_CEILING;
        return total + hullValue;
    }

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

    // FUN_06d50120 -- reason 3, "Equipment exceeds ship specs". Two 0-terminated chains of
    // HpAttachmentType written onto the stack: (fighter, elite, freighter) shield-special 10
    // down to 1, and (gun, turret) special 10 down to 1. An item's INDEX in the chain is its
    // rank; a SMALLER index is a better hardpoint. The hull's budget is the first chain entry
    // get_legal_hps accepts (none: the terminator's index, worse than anything). Cargo-bay
    // items and unknown archetypes are skipped; a shield generator ranks its hp type, a gun
    // the MAXIMUM of its hp types; beating the hull's rank is cheating.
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

    bool PlayerData_EquipmentExceedsShipSpecs(PlayerData const& slot) {
        Archetype::CShipArchetype* hull = Archetype::GetShip(slot.m_ShipArchetype);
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

        for (std::list<EquipDesc>::const_iterator itemIt = slot.m_Equipment.m_Items.begin();
             itemIt != slot.m_Equipment.m_Items.end(); ++itemIt) {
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
    bool PlayerData_EquipmentNotSoldOnBase(PlayerData const& slot) {
        if (slot.m_CurrentBase == 0)
            return false;
        // Only FindBase's result is tested (a miss FDUMPs inside it); the BaseData* at
        // entry+0x04 is read untested.
        BaseEntry* base = GetBaseDB()->FindBase(slot.m_CurrentBase);
        if (base == nullptr)
            return false;
        BaseData const& data = *base->m_Data;

        bool const shipUnchanged = (slot.m_EquipSnapshotArch == slot.m_ShipArchetype);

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
                if (hull->m_ShipArchID == slot.m_ShipArchetype) {
                    shipGood = good;
                    break;
                }
            }
            if (shipGood == nullptr)
                return true;
            shipAddons.assign(shipGood->m_AddonLow.begin(), shipGood->m_AddonLow.end());
        }

        EquipDescList work(slot.m_Equipment);

        if (shipUnchanged) {
            for (std::list<EquipDesc>::const_iterator it = slot.m_Equipment.m_Items.begin();
                 it != slot.m_Equipment.m_Items.end(); ++it) {
                unsigned short const id = it->m_ID;
                if (slot.m_EquipSnapshot.FindEquipmentItem(id) != nullptr)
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

            int const accounted = CountArchInList(slot.m_EquipSnapshot.m_Items, archID);
            int const onBoard = CountArchInList(slot.m_Equipment.m_Items, archID);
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

} // namespace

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
    if (PlayerData_EquipmentExceedsShipSpecs(*this)) {
        reason = CHEAT_REASON_EXCEEDS_SHIP_SPECS;
    } else if (PlayerData_EquipmentNotSoldOnBase(*this)) {
        reason = CHEAT_REASON_NOT_SOLD_ON_BASE;
    } else if (PlayerData_TotalEquipmentValue(*this) > m_TotalEarned) {
        reason = CHEAT_REASON_SHIP_RELATED;
    } else if (PlayerData_HoldOverCapacity(*this)) {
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

// Server_FormatMissionLogEntry -- retail FUN_06d4cc20, the recursive formatter for one
// FmtStr `log =` line: "id, count" then ", data, tag, flags" per Val. Retail also passes
// an ECX that is only handed to the recursive call, never read; the port drops it.
// The output was checked against saved character files: a nested FmtStr (tag 0x21)
// follows a bare ',' with no space (`..., 33, 0,327682, 2, ...`).
// The destination is FUN_06d4ccd0's 0x1000-byte stack buffer. Retail checks neither
// its size, nor a null subtree on a 0x21 node, nor the chain against the count taken
// first; the port does the same.
static void Server_FormatMissionLogEntry(char* out, FmtStr const& entry) {
    int count = 0;
    for (FmtStr::Val const* node = entry.m_Head; node != nullptr; node = node->m_Next)
        ++count;

    sprintf(out, "%u, %u", entry.m_MadLibID, count);

    // Runs Count times, following Val::Next unchecked.
    FmtStr::Val const* node = entry.m_Head;
    for (int remaining = count; remaining > 0; --remaining) {
        sprintf(out + strlen(out), ", %u, %u, %u",
                node->value,   // the raw payload dword, whatever the tag
                (unsigned int)node->m_TypeTag,
                (unsigned int)node->m_Flags);

        // TAG_FMT_STR = nested FmtStr (common_text.h): bare ',' then recurse after it.
        if (node->m_TypeTag == FmtStr::TAG_FMT_STR) {
            char* const tail = out + strlen(out);
            *tail = ',';
            Server_FormatMissionLogEntry(tail + 1, *node->subtree);
        }
        node = node->m_Next;
    }
}

// Server_CopyCostumeCounted -- the Costume copy the MP record refresh in FUN_06d4ccd0
// inlines twice (.text:06d4e63c, .text:06d4e6f6): only `count` accessory ids, under a
// signed loop. Slots past the count keep what the destination held.
static void Server_CopyCostumeCounted(Costume& dst, Costume const& src) {
    dst.m_PartIDs[0] = src.m_PartIDs[0];
    dst.m_PartIDs[1] = src.m_PartIDs[1];
    dst.m_PartIDs[2] = src.m_PartIDs[2];
    dst.m_PartIDs[3] = src.m_PartIDs[3];
    dst.m_AccessoryCount = src.m_AccessoryCount;
    int const count = (int)src.m_AccessoryCount;
    for (int i = 0; i < count; ++i)
        dst.m_AccessoryIDs[i] = src.m_AccessoryIDs[i];
}

// PlayerData::SerializeToFile -- retail FUN_06d4ccd0 (.text:06d4ccd0 .. .text:06d4ea4f).
//
// Signature: thiscall with three dword stack arguments (every exit is `RET 0xc`),
// returning AL; Ghidra's 15-parameter prototype is wrong. FileName is a base file name
// (_makepath's `fname`), Description a wchar_t* (WideToHex'd into `description`),
// DescripStrId is printed as `descrip_strid`. The autosave call site agrees.
//
// The cheat gate and the writer are one function: the save is refused when the cheat
// check fires.
//
// The "FLS1" container is written on every path, single player included: fopen "wb",
// the four bytes "FLS1", then the text ciphered with
// out[i] ^= (("Gene"[i & 3] + (unsigned char)i) | 0x80) (key at .rdata:06d6b318).
// Multiplayer-only is the destination: outside single player the text goes to
// `<accts>\temp.fl`, then the real path is unlinked and the temp renamed onto it.
//
// The MP base-record copy (.text:06d4d4dd) and the base_* keys read SavedCharacter's
// baseHullStatus (+0x25c), baseEquipment (+0x260), baseCollisionGroups (+0x26c); the
// listing's +0x468/+0x46c/+0x478 are node offsets (record at node + 0x20c). The map key
// is +0x64 alone (FUN_06d57da0 pairs it with a default record from FUN_06d46ab0).
bool PlayerData::SerializeToFile(char const* fileName, wchar_t const* description,
                                   unsigned int descripStrID) {
    // No null test on FileName, as retail.

    // The cheat gate (.text:06d4cd01), returning 0 (save refused) from inside it.
    // PlayerData::CheckForCheats (server_playerdb.cpp) includes the already-reported
    // latch at +0x34C.
    if (CheckForCheats())
        return false;

    // A dead MP ship is put back to the last-base loadout before it is written. Retail
    // compares the hull (+0x268) with 0.0 (DAT_06d65538) so the call runs for hull <= 0
    // only; an unordered (NaN) hull skips it.
    if (!SinglePlayer() && m_RelativeHealth <= 0.0f)
        ReloadShipData();

    // The pending-visit flush (queue at +0x3B8 into FUN_06d508a0 with flags | 8). The
    // `visit` key reads the committed map at +0x3A0, so the flush must come first or
    // the newest systems are lost.
    FlushPendingVisits();

    // The destination, built by retail itself (.text:06d4ce2b): account dir from the wide
    // account name at PlayerData+0x00, then FileName with extension "fl" (.rdata:06d6aea4)
    // in SP only -- in MP FileName carries its own extension.
    char accountDirName[260];                                               // Stack[0x1f4], no pre-init
    if (IsMPServer()) {
        Server_AccountDirName(accountDirName, m_AccountName);
    } else {
        // No return-value test and no explicit terminator. Retail UB kept: a 260+
        // character name, or one that does not convert, leaves the buffer unterminated.
        wcstombs(accountDirName, m_AccountName, 0x104);
    }

    char accountDir[260];
    _makepath(accountDir, nullptr, Server_GetAccountsRoot(), accountDirName, nullptr);

    char savePath[260];
    _makepath(savePath, nullptr, accountDir, fileName, IsMPServer() ? nullptr : "fl");

    char tempPath[260];
    sprintf_s(tempPath, "%s\\temp.fl", Server_GetAccountsRoot());

    char const* const writePath = SinglePlayer() ? savePath : tempPath;

    // The writer object lives on retail's stack (base vtable 06d6b5c0, concrete 06d6b5a0).
    // Open mode is "w+t" (.rdata:DAT_06d6b598 = 77 2b 74 00; the listing shows only "w"):
    // "+" lets Close() read the file back for encoding, "t" makes saves LF-only.
    CSaveGameWriter writer;
    if (!writer.Open(writePath)) {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Failed to open %s for writing",
              "E:\\FL\\Scratch\\Source\\Server\\PlayerDB.cpp", 0xad4, writePath);
        return false;
    }

    // Retail keeps the path being written in DAT_06d902f8; PlayerData::MissionSave
    // (FUN_06d4c600) copies that file to AutoSave.fl afterwards.
    SafeStrcpy(g_ServerLastSavePath, 0x104, writePath);

    // Retail writes most keys straight to the FILE* (writer+0x04); only the costume
    // blocks and the single-player hook go through the writer's vtable.
    FILE* const out = writer.m_File;

    fprintf(out, "\n[%s]\n", "Player");

    if (description != nullptr) {
        char hexBuf[2048];
        WideToHex(description, hexBuf);
        fprintf(out, "%s = %s\n", "description", hexBuf);
    }

    if (descripStrID != 0)
        fprintf(out, "%s = %u\n", "descrip_strid", descripStrID);

    fprintf(out, "\n");

    // `tstamp`: the high FILETIME half is printed first, no space after the comma.
    {
        SYSTEMTIME sysTime;
        FILETIME fileTime;
        GetLocalTime(&sysTime);
        SystemTimeToFileTime(&sysTime, &fileTime);
        char tstampBuf[64];
        sprintf_s(tstampBuf, "%u,%u", fileTime.dwHighDateTime, fileTime.dwLowDateTime);
        fprintf(out, "%s = %s\n", "tstamp", tstampBuf);
    }

    // The reputation block: one Reputation::Vibe::Get on PlayerData::m_RepVibe (+0x318) and
    // four keys off its out-parameters. `name` is the vibe's display name (not the
    // character name); `rank` is overridden in SP from m_RankLevel (+0x284); `house` is the
    // per-group line; `rep_group` is written once, only for a valid affiliation.
    // The Relation array (group_count() * 8) and the rank/count live at function scope:
    // the MP record refresh at the end reads them again before retail frees the array.
    // Vibe::Get is called unconditionally, as retail.
    unsigned int const groupCount = GlobalReputation::GroupCount();
    GlobalReputation::Relation* const relations = static_cast<GlobalReputation::Relation*>(
        operator new(groupCount * sizeof(GlobalReputation::Relation)));
    unsigned int affiliation = NO_AFFILIATION;
    unsigned int rank = 0;
    unsigned char relationCount = 0;
    FmtStr name1;
    FmtStr name2;
    {
        wchar_t const* displayName = nullptr;

        GlobalReputation::Vibe::Get(m_RepVibe, affiliation, rank, relationCount,
                                    relations, name1, name2, displayName);

        // `name`, unconditionally. Retail UB kept as a path: Vibe::Get writes its
        // out-parameters only on a hit, so on a miss retail hands an uninitialised stack
        // word to WideToHex; the port passes nullptr, which faults the same way. Retail
        // also leaves Affiliation, Rank and the count uninitialised on a miss; the port
        // starts them at 0xffffffff, 0, 0.
        {
            char hexBuf[2048];
            WideToHex(displayName, hexBuf);
            fprintf(out, "%s = %s\n", "name", hexBuf);
        }

        if (SinglePlayer())
            rank = m_RankLevel;
        fprintf(out, "%s = %u\n", "rank", rank);

        // The bound is the byte counter Vibe::Get filled.
        for (unsigned int i = 0; i < (unsigned int)relationCount; ++i) {
            FixedString<16> groupNick;
            groupNick.length = 0;
            groupNick.data[0] = '\0';
            GlobalReputation::GetNickname(groupNick, relations[i].groupID);
            char houseBuf[256];
            sprintf_s(houseBuf, "%g, %s", (double)relations[i].feeling,
                      groupNick.data);
            fprintf(out, "%s = %s\n", "house", houseBuf);
        }

        if (affiliation != NO_AFFILIATION) {
            FixedString<16> affilNick;
            affilNick.length = 0;
            affilNick.data[0] = '\0';
            GlobalReputation::GetNickname(affilNick, affiliation);
            fprintf(out, "%s = %s\n", "rep_group", affilNick.data);
        }
    }

    // Retail order: money first. Offsets +0x31c, +0x334, +0x338, +0x33c.
    fprintf(out, "%s = %d\n", "money", m_Cash);
    fprintf(out, "%s = %d\n", "num_kills", m_NumKills);
    fprintf(out, "%s = %d\n", "num_misn_successes", m_NumMissionSuccesses);
    fprintf(out, "%s = %d\n", "num_misn_failures", m_NumMissionFailures);

    fprintf(out, "\n");

    // The inline buffer at +0x2C4.
    fprintf(out, "%s = %s\n", "voice", m_Voice);

    Server_WriteCostume(writer, "com_", m_ComCostume);
    Server_WriteCostume(writer, "", m_Costume);

    fprintf(out, "\n");

    // `system` of PlayerData+0x3E0. Retail does not null-check get_system; the nickname
    // is ISystem+0x50 (SYSTEM vtable slot 2).
    {
        Universe::ISystem const* sys = Universe::GetSystem(m_SystemID);
        fprintf(out, "%s = %s\n", "system", sys->m_Nickname);
    }

    // The base / position branch (.text:06d4d46a). With no live ship and no object bits in
    // m_CurrentBase (+0x3ec), m_CurrentBase is refilled from m_LastBaseID (+0x3f0) first.
    //
    // SavedPos/SavedOrient are written only by the `pos`/`rotate` arm, but the MP record
    // refresh at the end reads them whether or not it ran. Retail zeroes the position
    // unconditionally before `system`, so {0,0,0} is retail. Retail UB not reproduced:
    // nothing initialises the orientation outside the `rotate` arm, so retail copies nine
    // uninitialised stack dwords into the record; the port copies zeros.
    Vector savedPos = { 0.0f, 0.0f, 0.0f };
    Matrix savedOrient(0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
    {
        if (m_ShipObjectID == 0 && (m_CurrentBase & 0x3fffffff) == 0)
            m_CurrentBase = m_LastBaseID;

        Universe::IBase* base = Universe::GetBase(m_CurrentBase);
        if (base != nullptr) {
            // IBase+0x8 nickname (BASE vtable slot 1); retail does not null-test it.
            fprintf(out, "%s = %s\n", "base", base->m_Nickname);
            fprintf(out, "\n");
            // Outside SP the docked state goes into the selected character's record
            // (+0x50): unique insert keyed on +0x64 (an existing record is kept), then
            // m_RelativeHealth, collision groups and equipment are copied into it.
            if (!SinglePlayer()) {
                // insert(pair(key, default)).first == operator[] (find or
                // default-insert, never overwrite).
                PlayerData::SavedCharacter& baseRecord =
                    m_SavedCharacters[m_SelectedCharacter];
                baseRecord.baseHullStatus = m_RelativeHealth;
                baseRecord.baseCollisionGroups = m_CollisionGroups;
                baseRecord.baseEquipment.m_Items = m_Equipment.m_Items;
            }
        } else {
            // No base: `pos` and `rotate`, skipped (with the newline) when
            // Server_LookupLiveObject (FUN_06d00670, lookup + is_destroyed reject) fails.
            // Angles: FUN_06d4ea60/ea80/eaa0 extract the matrix columns; H =
            // sqrt(E00*E00 + E10*E10) is stored to float and compared with DAT_06d6b6a0
            // (1.9073486e-06f):
            //   H > eps : A = atan2(E21, E22), B = atan2(-E20, H), C = atan2(E10, E00)
            //   else    : A = atan2(-E12, E11), B = atan2(-E20, H), C = 0
            // each times DAT_06d6b69c (57.2957763671875f), printed as degrees in order
            // A, B, C; the loader feeds them to EulerMatrix, which takes degrees.
            CSrvGameObject* const liveObj = Server_LookupLiveObject(m_ShipObjectID);
            if (liveObj != nullptr) {
                // Position source: SP -> get_position. MP -> the CShip's
                // CRemotePhysicsController (__RTDynamicCast of the controller at ship+0x60):
                // latest sample (+0xe0) when the sample count (+0x388) is non-zero, else
                // get_position; a cast miss leaves the zeros.
                // Retail UB reproduced as a path: a null or non-CShip cobject() makes
                // retail read address 0x60 and fault; so does the port.
                if (SinglePlayer()) {
                    Vector const& livePos = liveObj->GetPosition();
                    savedPos = livePos;
                } else {
                    CObject const* const cobj = liveObj->Cobject();
                    CObject const* const ship =
                        (cobj != nullptr && IsObjectClass(cobj, CObject::CLASS_SHIP))
                            ? cobj
                            : nullptr;
                    IVP_Controller* const rc =
                        static_cast<IVP_Controller*>(ship->m_GolemController);
                    CRemotePhysicsController* const remote =
                        dynamic_cast<CRemotePhysicsController*>(rc);
                    if (remote != nullptr) {
                        if (remote->GetSampleCount() != 0) {
                            Vector const latest = remote->GetLatestUpdate();
                            savedPos = latest;
                        } else {
                            Vector const& livePos = liveObj->GetPosition();
                            savedPos = livePos;
                        }
                    }
                }
                char posBuf[128];
                sprintf(posBuf, "%g,%g,%g", (double)savedPos.x,
                        (double)savedPos.y,
                        (double)savedPos.z);
                fprintf(out, "%s = %s\n", "pos", posBuf);

                Matrix const& liveOrient = liveObj->GetTransform().rotation;
                for (int i = 0; i < 9; ++i)
                    savedOrient.e[i / 3][i % 3] = liveOrient.e[i / 3][i % 3];

                Matrix const& m = savedOrient;
                double const degPerRad = (double)57.2957763671875f;
                double const hypotExact = sqrt((double)m.e[0][0] * m.e[0][0] +
                                               (double)m.e[1][0] * m.e[1][0]);
                float const hypot = (float)hypotExact;      // FST: compare uses the double
                double angleA = 0.0;
                double angleB = 0.0;
                float angleC = 0.0f;
                if (hypotExact > (double)(1.9073486328125e-06f)) {
                    angleA = atan2((double)m.e[2][1], (double)m.e[2][2]);
                    angleB = atan2(-(double)m.e[2][0], (double)hypot);
                    angleC = (float)atan2((double)m.e[1][0],
                                                      (double)m.e[0][0]);
                } else {
                    angleA = atan2(-(double)m.e[1][2], (double)m.e[1][1]);
                    angleB = atan2(-(double)m.e[2][0], (double)hypot);
                    angleC = 0.0f;
                }
                float const degA = (float)(angleA * degPerRad); // retail stores A as float
                double const degB = angleB * degPerRad;
                double const degC = (double)angleC * degPerRad;

                char rotBuf[128];
                sprintf(rotBuf, "%g,%g,%g", (double)degA, degB, degC);
                fprintf(out, "%s = %s\n", "rotate", rotBuf);
                fprintf(out, "\n");
            }
        }
    }

    // +0x3F8, only when non-zero.
    if (m_CurrentLocation != 0)
        fprintf(out, "%s = %u\n", "location", m_CurrentLocation);

    // m_ShipArchetype / hull_status / collision_group, all gated on the archetype resolving.
    if (m_ShipArchetype != 0) {
        Archetype::CShipArchetype* shipArch = Archetype::GetShip(m_ShipArchetype);
        if (shipArch != nullptr) {
            // The resolved archetype's Root::Nickname id (+0x8).
            char archBuf[32];
            sprintf_s(archBuf, "%u", shipArch->GetID());
            fprintf(out, "%s = %s\n", "ship_archetype", archBuf);

            if (m_RelativeHealth < 1.0f) {
                fprintf(out, "%s = %g\n", "hull_status",
                        (double)m_RelativeHealth);
            }

            // The player's own list at +0x26C.
            for (std::list<CollisionGroupDesc>::const_iterator it =
                     m_CollisionGroups.begin();
                 it != m_CollisionGroups.end(); ++it) {
                if (!(it->health < 1.0f))
                    continue;
                Archetype::CollisionGroup const* group = shipArch->GetGroupByID(it->id);
                if (group == nullptr)
                    continue;
                char groupBuf[256];
                sprintf_s(groupBuf, "%s, %g", group->objName, (double)it->health);
                fprintf(out, "%s = %s\n", "collision_group", groupBuf);
            }
        }
    }

    // Written on the join point of both archetype skips.
    fprintf(out, "\n");

    // The equipment list: `cargo` and `equip`.
    for (std::list<EquipDesc>::const_iterator ci = m_Equipment.m_Items.begin();
         ci != m_Equipment.m_Items.end(); ++ci) {
        EquipDesc const& item = *ci;

        if (!::SinglePlayer() && item.m_Mission)
            continue;

        Archetype::CEquipmentArchetype* equip = Archetype::GetEquipment(item.m_ArchID);
        if (equip == nullptr) continue;
        unsigned int const nicknameID = equip->m_Nickname.m_ID;

        char line[512];
        if (!item.m_Equipped) {
            if (item.m_Health == 1.0f) {
                sprintf(line, "%u, %d, , , %d", nicknameID, item.m_Count, item.m_Mission ? 1 : 0);
            } else {
                sprintf(line, "%u, %d, , %g, %d", nicknameID, item.m_Count,
                        (double)item.m_Health, item.m_Mission ? 1 : 0);
            }
            fprintf(out, "%s = %s\n", "cargo", line);
        } else {
            if (item.IsInternal()) {
                sprintf(line, "%u, , %g", nicknameID, (double)item.m_Health);
            } else {
                sprintf(line, "%u, %s, %g", nicknameID, item.m_Hardpoint,
                        (double)item.m_Health);
            }
            fprintf(out, "%s = %s\n", "equip", line);
        }
    }

    fprintf(out, "\n");

    // `last_base` and the base_* keys, MP only and only when a second base resolves from
    // m_LastBaseID (+0x3F0) -- not the base written above. The base_* keys read the
    // selected character's record (+0x50), looked up before `last_base` is written.
    if (!SinglePlayer()) {
        Universe::IBase* lastBase = Universe::GetBase(m_LastBaseID);
        if (lastBase != nullptr) {
            PlayerData::SavedCharacter const& baseRecord =
                m_SavedCharacters[m_SelectedCharacter];

            fprintf(out, "%s = %s\n", "last_base", lastBase->m_Nickname);
            fprintf(out, "\n");

            // Unconditional (no `< 1` test, unlike hull_status).
            fprintf(out, "%s = %g\n", "base_hull_status",
                    (double)baseRecord.baseHullStatus);

            // GetShip(+0x264) without a null test; every group, no health filter.
            Archetype::CShipArchetype* baseShip = Archetype::GetShip(m_ShipArchetype);
            for (std::list<CollisionGroupDesc>::const_iterator it =
                     baseRecord.baseCollisionGroups.begin();
                 it != baseRecord.baseCollisionGroups.end(); ++it) {
                Archetype::CollisionGroup const* group = baseShip->GetGroupByID(it->id);
                if (group == nullptr)
                    continue;
                char groupBuf[256];
                sprintf(groupBuf, "%s, %g", group->objName, (double)it->health);
                fprintf(out, "%s = %s\n", "base_collision_group", groupBuf);
            }
            fprintf(out, "\n");

            // Mission items are skipped in every mode here.
            for (std::list<EquipDesc>::const_iterator it =
                     baseRecord.baseEquipment.m_Items.begin();
                 it != baseRecord.baseEquipment.m_Items.end(); ++it) {
                EquipDesc const& item = *it;
                if (item.m_Mission)
                    continue;
                Archetype::CEquipmentArchetype* equip = Archetype::GetEquipment(item.m_ArchID);
                if (equip == nullptr)
                    continue;
                unsigned int const nicknameID = equip->m_Nickname.m_ID;

                char line[512];
                if (!item.m_Equipped) {
                    if (item.m_Health == 1.0f) {
                        sprintf(line, "%u, %d, , , %d", nicknameID, item.m_Count,
                                item.m_Mission ? 1 : 0);
                    } else {
                        sprintf(line, "%u, %d, , %g, %d", nicknameID, item.m_Count,
                                (double)item.m_Health, item.m_Mission ? 1 : 0);
                    }
                    fprintf(out, "%s = %s\n", "base_cargo", line);
                } else {
                    if (item.IsInternal()) {
                        sprintf(line, "%u, , %g", nicknameID, (double)item.m_Health);
                    } else {
                        sprintf(line, "%u, %s, %g", nicknameID, item.m_Hardpoint,
                                (double)item.m_Health);
                    }
                    fprintf(out, "%s = %s\n", "base_equip", line);
                }
            }
            fprintf(out, "\n");
        }
    }

    // The weapon-group block: a pre-rendered block of ini lines (std::string data at
    // +0x384). Retail (06d4ddbb) passes it as fprintf's format string; the port writes it
    // with "%s" (the same bytes for text without '%').
    fprintf(out, "%s", m_WeaponGroupName.c_str());

    fprintf(out, "\n");

    // `visit`: one line per entry of the committed map at +0x3A0.
    for (std::map<unsigned int, unsigned char>::const_iterator vi = m_VisitMap.begin();
         vi != m_VisitMap.end(); ++vi) {
        char visitBuf[64];
        sprintf_s(visitBuf, "%u, %u", vi->first, (unsigned int)vi->second);
        fprintf(out, "%s = %s\n", "visit", visitBuf);
    }

    fprintf(out, "\n");

    // `log`: one line per m_MissionLog FmtStr (list at +0x390).
    for (std::list<FmtStr>::const_iterator li = m_MissionLog.begin();
         li != m_MissionLog.end(); ++li) {
        // FUN_06d4ccd0's 0x1000-byte stack scratch.
        char logText[0x1000];
        Server_FormatMissionLogEntry(logText, *li);
        fprintf(out, "%s = %s\n", "log", logText);
    }

    fprintf(out, "\n");

    // +0x39C.
    fprintf(out, "%s = %u\n", "interface", m_InterfaceState);

    fprintf(out, "\n");

    // Controller event 4 (FUN_06d43650) with {m_ClientID (+0x348), the open save file}.
    struct SaveWrittenEvent {
        unsigned int clientID;                  // PlayerData+0x348
        FILE* file;                             // the writer's +0x04
    };
    SaveWrittenEvent saveEvent;
    saveEvent.clientID = m_ClientID;
    saveEvent.file = out;
    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_SAVE, &saveEvent);

    // Single player: the [Time] section, the feelings and event 0x41, still in the same
    // file before the error latch and the encode.
    if (SinglePlayer())
        Server_SaveSinglePlayerState(&writer);

    // The write-error latch (an inlined ferror). On error retail still runs the whole
    // encode below and then unlinks what it just wrote, so a broken file is never
    // loaded back.
    bool const writeFailed = writer.HadWriteError();
    if (writeFailed) {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Error writing %s\n",
              "E:\\FL\\Scratch\\Source\\Server\\PlayerDB.cpp", 0xc6d, writePath);
    }

    // The "FLS1" container (.text:06d4e0cf), in every mode; Close() is FUN_06d4eb00.
    writer.Close();

    if (writeFailed) {
        _unlink(writePath);
        // Retail leaks the relation array on this path (only the success path reaches
        // its free at .text:06d4e92a); so does the port.
        return false;
    }

    // The MP swap: the finished temp.fl replaces the real file, so a crash mid-write
    // leaves the previous character file intact.
    if (!SinglePlayer()) {
        _unlink(savePath);
        rename(tempPath, savePath);
    }

    // The MP record refresh (.text:06d4e18c): the selected character's record (+0x50) is
    // brought up to what was just written, so it reflects the last save, not the last
    // load. Record lookup is insert(pair(+0x64, default)).first, i.e. operator[]; node
    // offsets below are record + 0x20c.
    //   node+0x44c  hullStatus      = +0x268
    //   node+0x450  Equipment       = +0x278 (list operator=)
    //   node+0x56c  EquipIdMaker    = +0x3c8 (a WORD)
    //   node+0x45c  CollisionGroups = +0x26c (list operator=)
    //   node+0x43c..0x448  Money / numKills / numMissionSuccesses /
    //               numMissionFailures = +0x31c/+0x334/+0x338/+0x33c
    //   node+0x4c8  Rank            = Vibe::Get's rank
    //   node+0x590  Visits          = +0x3a0 (map operator=, FUN_06d57540 / FUN_06d59e10)
    //   node+0x570  weaponGroups    = +0x380 (string assign)
    //   node+0x484 / 0x488  BaseId / lastBaseID = +0x3ec / +0x3f0
    //   node+0x494  Position        = the `pos` locals
    //   node+0x4a0  Orientation     = the nine matrix dwords
    //   node+0x438 / 0x48c / 0x490  ShipArchetype / LocationId / SystemId =
    //               +0x264 / +0x3f8 / +0x3e0
    //   node+0x580  missionLog      = +0x390 (FUN_06d58e10 erase, FUN_06d57420 insert)
    //   node+0x4c4  startingRing    = +0x414
    //   node+0x4e0  comCostume      = +0x28c (counted copy)
    //   node+0x514  Voice           = +0x2c4 (capped at 0x1f)
    //   node+0x538  BaseCostume     = +0x2e4 (counted copy)
    //   node+0x58c  Interface       = +0x39c
    //   node+0x4cc  Relations: cleared, then one push_back per Vibe::Get relation
    // The relation array is then freed on both the SP and the MP path.
    if (!SinglePlayer()) {
        PlayerData::SavedCharacter& record =
            m_SavedCharacters[m_SelectedCharacter];
        record.hullStatus = m_RelativeHealth;
        record.equipment.m_Items = m_Equipment.m_Items;
        record.equipIDMaker = m_EquipIDMaker;
        record.collisionGroups = m_CollisionGroups;
        record.money = m_Cash;
        record.numKills = m_NumKills;
        record.numMissionSuccesses = m_NumMissionSuccesses;
        record.numMissionFailures = m_NumMissionFailures;
        record.rank = rank;
        record.visits = m_VisitMap;
        record.weaponGroups = m_WeaponGroupName;
        record.baseID = m_CurrentBase;
        record.lastBaseID = m_LastBaseID;
        record.position.x = savedPos.x;
        record.position.y = savedPos.y;
        record.position.z = savedPos.z;
        for (int i = 0; i < 9; ++i)
            record.orientation.e[i / 3][i % 3] = savedOrient.e[i / 3][i % 3];
        record.shipArchetype = m_ShipArchetype;
        record.locationID = m_CurrentLocation;
        record.systemID = m_SystemID;
        record.missionLog = m_MissionLog;
        record.startingRing = m_StartingRing;

        Server_CopyCostumeCounted(record.comCostume, m_ComCostume);
        {
            // TString<32>::operator=(char const*) inlined; its null arm cannot fire
            // (the source is an inline buffer).
            size_t voiceLen = strlen(m_Voice);
            if (voiceLen >= 0x20)
                voiceLen = 0x1f;
            memcpy(record.voice.data, m_Voice, voiceLen);
            record.voice.data[voiceLen] = '\0';
            record.voice.length = (unsigned)voiceLen;
        }
        Server_CopyCostumeCounted(record.baseCostume, m_Costume);
        record.interfaceValue = m_InterfaceState;

        record.relations.clear();
        for (unsigned int i = 0; i < (unsigned int)relationCount; ++i)
            record.relations.push_back(relations[i]);
    }

    operator delete(relations);                                            // .text:06d4e92a
    return true;
}

// ===========================================================================
// PlayerData's equipment-list family -- retail FUN_06d4ec10 / FUN_06d4eeb0 / FUN_06d4efc0 /
// FUN_06d4f100 / FUN_06d4f170 / FUN_06d4fc30, thiscall members of PlayerData spelled as free
// functions (declared in server_playerdata.h). Four of the six open with the MP gate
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
    m_TotalEarned = PlayerData_TotalEquipmentValue(*this);
}

static void LoadCheatMessage() {
    if (SinglePlayer()) {
        return;
    }

    char modulePath[260];
    GetModuleFileNameA(nullptr, modulePath, sizeof(modulePath));

    char drive[4], dir[260];
    _splitpath(modulePath, drive, dir, nullptr, nullptr);

    char messagePath[260];
    _makepath(messagePath, drive, dir, "CheatMessage", "txt");

    FILE* file = fopen(messagePath, "rb");
    if (file == nullptr) {
        return;
    }

    wchar_t buffer[0x50];
    size_t count = fread(buffer, 2, 0x50, file);
    if (count != 0) {
        memcpy(g_CheatMessage, buffer, count * sizeof(wchar_t));
        if (count < 0x4f) {
            g_CheatMessage[count] = 0;
            fclose(file);
            return;
        }
        g_CheatMessage[0x4f] = 0;
    }
    fclose(file);
}

namespace {

    // .data:06d8d430, five entries, indexed by CheatReason.
    const char* const g_CheatReason[5] = {
        "None",
        "Ship Related",
        "Ship or Equipment not sold on base",
        "Equipment exceeds ship specs",
        "Ship capacity exceeded"
    };

    // .data:06d8fb38, the 0x200-byte scratch the writer fills and SubmitChat sends.
    unsigned char g_CheatChatBuffer[0x200];

    // .data:06d902c8, set once by FUN_06d46020.
    const unsigned int CHEAT_CHAT_TARGET_ID = 0x00010000;

    // Retail's narrow-copy loop: `append(1, (char)wideChar)` per character, no null test.
    std::string NarrowCopy(const wchar_t* text) {
        std::string out;
        while (*text != L'\0') {
            out.append(1, (char)(*text));
            ++text;
        }
        return out;
    }

    const wchar_t g_CheatBadName[] = L">>>BAD   NAME<<<";

} // namespace

void PlayerData::ReportCheat(CheatReason reason) {
    // (1) resolve the character name off the reputation vibe.
    const wchar_t* characterNameWide = g_CheatBadName;
    {
        FmtStr nameA;
        FmtStr nameB;
        const wchar_t* resolved = g_CheatBadName;
        int result = ::Reputation::Vibe::GetName(m_RepVibe, nameA, nameB, resolved);
        // Retail only re-forces the fallback on -2; any other failure code
        // leaves whatever GetName wrote into the out-parameter in place.
        characterNameWide = (result == -2) ? g_CheatBadName : resolved;
    }

    const std::string characterName = NarrowCopy(characterNameWide);
    const std::string accountName = NarrowCopy(this->m_AccountName);

    // Retail indexes the reason table with no range clamp.
    const char* reasonText = g_CheatReason[reason];

    g_Fdump(FDUMP_ERROR, "LOG: Possible cheating detected (%s) by %s (%s)!",
          reasonText,
          characterName.empty() ? "" : characterName.c_str(),
          accountName.empty() ? "" : accountName.c_str());

    // (2) build the rich-text message.
    RenderDisplayList rdl;
    {
        CStyleNode style(0xd681);
        Server_RdlAppend(rdl, style);
    }
    {
        CTextNode prefix(g_CheatMessage, -1);
        Server_RdlAppend(rdl, prefix);
    }
    {
        // Retail does NOT reuse the name from (1): it calls GetName again.
        wchar_t const* nodeName = g_CheatBadName;
        {
            FmtStr nameC;
            FmtStr nameD;
            int const result = ::Reputation::Vibe::GetName(m_RepVibe, nameC, nameD, nodeName);
            if (result == -2)
                nodeName = g_CheatBadName;
        }
        CTextNode name(nodeName, -1);
        Server_RdlAppend(rdl, name);
    }

    // (3) serialize and submit.
    {
        CBinaryRDLWriter writer;
        unsigned int size = 0;
        if (writer.WriteBuffer(rdl, reinterpret_cast<char*>(g_CheatChatBuffer),
                                sizeof(g_CheatChatBuffer), size)) {
            // Server + 4, a static object: no null test.
            IChatServer* chat = static_cast<IChatServer*>(GetChatServerInterface());
            chat->SubmitChat(ChatID(0), size, g_CheatChatBuffer,
                             ChatID(CHEAT_CHAT_TARGET_ID), -1);
        }
    }

    // (4) append to cheaters.log.
    char userDataPath[260] = {0};
    GetUserDataPath(userDataPath);

    char acctDir[260] = {0};
    _makepath(acctDir, nullptr, userDataPath,
              IsMPServer() ? "Accts\\MultiPlayer" : "Accts", nullptr);

    char logPath[260] = {0};
    _makepath(logPath, nullptr, acctDir, "cheaters.log", nullptr);

    FILE* log = fopen(logPath, "a+");
    if (log == nullptr)
        return;
    SYSTEMTIME now;
    GetLocalTime(&now);
    fprintf(log, "%d/%d/%d %.2d:%.2d:%.2d Possible cheating detected (",
            (unsigned int)now.wMonth, (unsigned int)now.wDay, (unsigned int)now.wYear,
            (unsigned int)now.wHour, (unsigned int)now.wMinute, (unsigned int)now.wSecond);
    fprintf(log, "%s) by %s(%s)\n", reasonText,
            characterName.empty() ? "" : characterName.c_str(),
            accountName.empty() ? "" : accountName.c_str());
    fclose(log);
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

// PlayerData::CancelTradeRequest -- retail FUN_06d50a40 (thiscall, ONE stack argument;
// Ghidra's `char unaff_BL` is an artifact). Tells the OUTBOUND partner (+0x3d0) the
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

// CiWString and std::wstring differ only in their traits type, so the few helpers that
// take a std::wstring get a copy.
static std::wstring CiToWide(const CiWString& str) {
    return std::wstring(str.c_str(), str.size());
}

// PlayerDB::PlayerDB -- retail RVA 0x70B10, ordinal 15. ServerID starts at ZERO.
PlayerDB::PlayerDB() {
    m_PlayerArray = nullptr;
    m_MaxPlayers = 0;
    m_ServerID = 0;
    m_AllowNewPlayers = false;
    m_PlayerArrayEnd = nullptr;
}

// PlayerDB::~PlayerDB -- retail RVA 0x70C30, ordinal 21.
PlayerDB::~PlayerDB() {
    Free();

    // The name map owns its CAccount objects.
    std::map<CiWString, CAccount*>::iterator it = m_AccountNameMap.begin();
    for (; it != m_AccountNameMap.end(); ++it) {
        delete it->second;
        it->second = nullptr;
    }
    m_AccountNameMap.clear();
    // The character-id map at this+0x30 only borrows the same pointers.
    m_CharacterIDMap.clear();
}

void PlayerDB::Free() {
    if (m_PlayerArray) {
        // Retail's vector destructor iterator (FUN_06d6001e with FUN_06d50e90), last slot to
        // first, then operator delete on array-4: delete[].
        delete[] m_PlayerArray;
        m_PlayerArray = nullptr;
    }
    m_PlayerArrayEnd = nullptr;
    m_MaxPlayers = 0;
}

// PlayerData::~PlayerData -- retail FUN_06d50e90: the slot teardown FUN_06d49230, then the
// member destruction.
PlayerData::~PlayerData() {
    Teardown();
}

// Retail keeps the accounts root in the global char buffer at DAT_06d90158.
static char g_AccountRootDir[260] = { 0 };

// Server-account bootstrap, part of retail PlayerDB::init (0x06d510c0). Builds
// <UserData>\Accts[\MultiPlayer], then for an MP server opens <root>\accounts.cfg,
// creating it when missing: two random dwords, then the 0x24-byte account-name and
// account-signature hashes of a fresh "SERVER" account. On read-back the server id is
// re-derived by sscanf("%x") from the *signature* string (retail discards the dword it
// wrote); a failing verify unlinks the file and retries.
static void InitServerAccount(CPlayerAccount& serverAccount, unsigned int& outServerID) {
    char userDataPath[260];
    GetUserDataPath(userDataPath);
    const char* subDir = IsMPServer() ? "Accts\\MultiPlayer" : "Accts";
    _makepath_s(g_AccountRootDir, sizeof(g_AccountRootDir), nullptr, userDataPath, subDir, nullptr);

    if (!IsMPServer()) {
        return;
    }

    BuildDirectory(g_AccountRootDir);

    char cfgPath[260];
    _makepath_s(cfgPath, sizeof(cfgPath), nullptr, g_AccountRootDir, "accounts", "cfg");

    // Deviation: retail loops forever here; the port bounds the retry count.
    for (int attempt = 0; attempt < 4; ++attempt) {
        FILE* file = nullptr;
        if (fopen_s(&file, cfgPath, "rb") != 0 || file == nullptr) {
            if (fopen_s(&file, cfgPath, "wb") != 0 || file == nullptr) {
                return;
            }
            srand(timeGetTime());
            unsigned int salt = ((unsigned int)rand() << 16) | ((unsigned int)rand() & 0xffff);
            unsigned int idA = ((unsigned int)rand() << 16) | ((unsigned int)rand() & 0xffff);
            unsigned int idB = ((unsigned int)rand() << 16) | ((unsigned int)rand() & 0xffff);
            outServerID = idB ^ idA;
            fwrite(&salt, 4, 1, file);
            fwrite(&outServerID, 4, 1, file);
            serverAccount.GenerateAccount("SERVER");
            const char* nameHash = serverAccount.GetAccountNameChar();
            const char* sigHash = serverAccount.GetAccountNameSigChar();
            fwrite(nameHash, 0x24, 1, file);
            fwrite(sigHash, 0x24, 1, file);
            fclose(file);
            continue;
        }

        unsigned int saltIn = 0;
        unsigned int idIn = 0;
        char nameHash[0x25];
        char sigHash[0x25];
        memset(nameHash, 0, sizeof(nameHash));
        memset(sigHash, 0, sizeof(sigHash));
        fread(&saltIn, 4, 1, file);
        fread(&idIn, 4, 1, file);
        fread(nameHash, 0x24, 1, file);
        fread(sigHash, 0x24, 1, file);
        fclose(file);

        // The server id is the leading hex run of the signature hash, not the dword
        // stored above.
        sscanf_s(sigHash, "%x", &outServerID);
        serverAccount.LoadAccountFromStrings(nameHash, sigHash);
        if (serverAccount.VerifyAccount()) {
            return;
        }
        _unlink(cfgPath);
    }
}

// PlayerDB::init -- retail 0x06d510c0. The account/character directory scan is inline,
// as in retail, MP only: every "<root>\*" subdirectory (not starting with '.') becomes a
// CAccount (operator new(0x38), InitFromFolder) in the name map; every "<dir>\*.fl" save
// is registered lower-cased in the character-id map and its character NAME pushed onto the
// account's list. Map values are bare CAccount* (flags at CAccount+0x30..+0x32, see
// server_pub.h).
void PlayerDB::Init(unsigned int maxPlayers, bool allowNewPlayers) {
    Free();
    m_AllowNewPlayers = allowNewPlayers;
    m_MaxPlayers = maxPlayers;
    if (maxPlayers > 0) {
        // Retail's count-prefixed operator new plus __vec_new (FUN_06d601a8) running
        // PlayerData::PlayerData (FUN_06d494f0); no per-slot wipe follows.
        m_PlayerArray = new PlayerData[maxPlayers];
    }
    m_PlayerArrayEnd = m_PlayerArray ? (m_PlayerArray + maxPlayers) : nullptr;
    InitServerAccount(m_ServerAccount, m_ServerID);
    if (IsMPServer() && g_AccountRootDir[0] != 0) {
        char SearchPath[260];
        _makepath_s(SearchPath, sizeof(SearchPath), nullptr, g_AccountRootDir, "*", nullptr);

        std::list<std::string> accountDirs;
        struct _finddata_t dirFind;
        intptr_t dirHandle = _findfirst(SearchPath, &dirFind);
        if (dirHandle != -1) {
            do {
                // The '.' test is on the FIRST CHARACTER only.
                if (dirFind.name[0] == '.') continue;
                if ((dirFind.attrib & _A_SUBDIR) == 0) continue;
                accountDirs.push_back(std::string(dirFind.name));
            } while (_findnext(dirHandle, &dirFind) == 0);
            _findclose(dirHandle);
        }

        std::list<std::string>::const_iterator dirIt = accountDirs.begin();
        for (; dirIt != accountDirs.end(); ++dirIt) {
            char accountDir[260];
            _makepath_s(accountDir, sizeof(accountDir), nullptr, g_AccountRootDir,
                        dirIt->c_str(), nullptr);

            CAccount* account = new CAccount();
            account->InitFromFolder(accountDir);

            // PlayerDB owns these CAccount objects. Retail uses operator[] without testing
            // the insert, so a second directory with the same account name REPLACES the
            // first entry (the first CAccount is orphaned) and its *.fl files are still
            // registered below.
            m_AccountNameMap[account->m_Name] = account;

            // Every "<dir>\*.fl" save file.
            char fileSearch[260];
            _makepath_s(fileSearch, sizeof(fileSearch), nullptr, accountDir, "*", "fl");

            struct _finddata_t fileFind;
            intptr_t fileHandle = _findfirst(fileSearch, &fileFind);
            if (fileHandle == -1) {
                continue;
            }
            do {
                char lowerName[260];
                strcpy_s(lowerName, sizeof(lowerName), fileFind.name);
                _strlwr(lowerName);

                m_CharacterIDMap[CiString(lowerName)] = account;

                char savePath[260];
                _makepath_s(savePath, sizeof(savePath), nullptr, accountDir,
                            fileFind.name, nullptr);
                CiWString characterName;
                ReadCharacterName(savePath, characterName);
                if (!characterName.empty()) {
                    // The NAME, not the file name (CAccount::DeleteCharacterFromID,
                    // 0x06d56bd0, hashes each entry back into "<hash>.fl").
                    account->m_Characters.push_back(characterName);
                }
            } while (_findnext(fileHandle, &fileFind) == 0);
            _findclose(fileHandle);
        }
    }

    // The last call in PlayerDB::init; outside the IsMPServer() gate because it does its
    // own SinglePlayer() check.
    LoadCheatMessage();
}

// PlayerDB::BuildLocalUserDir -- retail .text:06d518f0: single player builds nothing; the
// accounts root (FUN_06d460f0 inlined, global DAT_06d90158) is built with
// COMMON.DLL::BuildDirectory.
void PlayerDB::BuildLocalUserDir() {
    if (!IsMPServer())
        return;
    BuildDirectory(Server_GetAccountsRoot());
}

// PlayerDB::MakeLocalUserPath -- retail .text:06d51960: "<accounts root>\<file>"; no null
// tests, no failure path.
bool PlayerDB::MakeLocalUserPath(char* outPath, const char* fileName) {
    char const* const accountsRoot = Server_GetAccountsRoot();
    sprintf(outPath, "%s\\%s", accountsRoot, fileName);
    return true;
}

// ===========================================================================
// Account management helpers (static, file-local)
// ===========================================================================

// <UserData>\Accts[\MultiPlayer]\<DirName>: in MP the "%02x-%08x" account-CRC hash of the
// LOWER-CASED name (retail always runs _wcsdup + _wcslwr first), in SP wcstombs(name).
static void BuildAccountDir(char* outPath, const wchar_t* accountName) {
    char baseDir[260];
    GetUserDataPath(baseDir);
    char acctsDir[260];
    if (!SinglePlayer()) {
        std::wstring lowered(accountName);
        for (unsigned int i = 0; i < lowered.size(); ++i) {
            lowered[i] = (wchar_t)towlower(lowered[i]);
        }
        accountName = lowered.c_str();
        size_t nameLen = wcslen(accountName);
        unsigned int hash = Server_AccountCRC(
            reinterpret_cast<const unsigned char*>(accountName),
            (unsigned int)(nameLen * sizeof(wchar_t)));
        char hashedName[64];
        sprintf_s(hashedName, sizeof(hashedName), "%02x-%08x", (unsigned int)nameLen, hash);
        _makepath(acctsDir, nullptr, baseDir, "Accts\\MultiPlayer", nullptr);
        _makepath(outPath, nullptr, acctsDir, hashedName, nullptr);
    } else {
        char narrowName[260];
        wcstombs(narrowName, accountName, 260);
        _makepath(acctsDir, nullptr, baseDir, "Accts", nullptr);
        _makepath(outPath, nullptr, acctsDir, narrowName, nullptr);
    }
}

static void XorEncodeWString(unsigned short* out, const wchar_t* in, unsigned short key) {
    while (*in != L'\0') {
        *out = (unsigned short)(*in ^ key);
        ++in;
        ++out;
    }
}

// PlayerDB::GetCharactersForAccount -- retail 0x719E0 (ordinal 171) returns true and reads
// neither argument (ICF-folded with IServerImpl::SwapConnections).
bool PlayerDB::GetCharactersForAccount(CiWString& accountName, std::list<CiWString>& outCharacters) {
    (void)accountName;
    (void)outCharacters;
    return true;
}

// PlayerDB::SetAccountPassword -- retail 0x719F0 (ordinal 407).
bool PlayerDB::SetAccountPassword(CiWString& accountName, CiWString& password) {
    const wchar_t* namePtr = accountName.c_str();

    char accountDir[260];
    BuildAccountDir(accountDir, namePtr);

    // Read AND write permission, not mere existence.
    if (_access(accountDir, 6) != 0) {
        return false;
    }

    char passwordPath[260];
    _makepath(passwordPath, nullptr, accountDir, "password", nullptr);

    FILE* file = fopen(passwordPath, "wb");
    if (file == nullptr)
        return true;
    const wchar_t* passPtr = password.c_str();
    size_t passLen = wcslen(passPtr);

    // The XOR key is the low 16 bits of the account CRC of the password itself, so the
    // file is a verification token, not reversible storage.
    unsigned short xorKey = (unsigned short)Server_AccountCRC(
        reinterpret_cast<const unsigned char*>(passPtr),
        (unsigned int)(passLen * sizeof(wchar_t)));

    unsigned short encoded[1024];
    XorEncodeWString(encoded, passPtr, xorKey);
    fwrite(encoded, 2, passLen, file);
    fclose(file);
    return true;
}

// ===========================================================================
// PlayerDB::BanAccount — retail 0x71D20 (ordinal 62)
// Looks up account in map; if found, creates or deletes "banned" marker file
// and sets the account's banned flag.
// ===========================================================================
bool PlayerDB::BanAccount(CiWString& accountName, bool ban) {
    // Look up account in our map
    std::map<CiWString, CAccount*>::iterator it = m_AccountNameMap.find(accountName);
    if (it == m_AccountNameMap.end() || it->second == nullptr) {
        return false;
    }
    CAccount* account = it->second;

    // Build account directory and "banned" file path
    const wchar_t* namePtr = accountName.c_str();
    char accountDir[260];
    BuildAccountDir(accountDir, namePtr);

    char bannedPath[260];
    _makepath(bannedPath, nullptr, accountDir, "banned", nullptr);

    if (ban) {
        FILE* file = fopen(bannedPath, "wb");
        if (file != nullptr) {
            fclose(file);
        }
    } else {
        _unlink(bannedPath);
    }

    // CAccount+0x31 is the "not banned" byte.
    account->m_NotBanned = !ban;
    return true;
}

// PlayerDB::GetAccountBanned -- retail 0x71FD0 (ordinal 145).
bool PlayerDB::GetAccountBanned(CiWString& accountName) {
    std::map<CiWString, CAccount*>::iterator it = m_AccountNameMap.find(accountName);
    if (it == m_AccountNameMap.end() || it->second == nullptr) {
        return false;
    }
    CAccount* account = it->second;
    return account->m_NotBanned == false;
}

// PlayerDB::DeleteAccount -- retail 0x72040 (ordinal 98).
void PlayerDB::DeleteAccount(CiWString& accountName) {
    const wchar_t* namePtr = accountName.c_str();

    std::map<CiWString, CAccount*>::iterator it = m_AccountNameMap.find(accountName);
    CAccount* account = nullptr;
    if (it != m_AccountNameMap.end()) {
        account = it->second;
    }

    // Retail drops the account's live client (IClient slot 17) before touching the disk.
    if (account != nullptr && account->m_ClientID != 0) {
        extern IClient* g_ClientInterface;
        g_ClientInterface->DisconnectClient(account->m_ClientID);
    }

    char accountDir[260];
    BuildAccountDir(accountDir, namePtr);

    char SearchPath[260];
    _makepath(SearchPath, nullptr, accountDir, "*.*", nullptr);

    struct _finddata_t findData;
    intptr_t findHandle = _findfirst(SearchPath, &findData);
    if (findHandle != -1) {
        do {
            if (findData.name[0] == '.' || (findData.attrib & _A_SUBDIR) != 0)
                continue;
            char filePath[260];
            _makepath(filePath, nullptr, accountDir, findData.name, nullptr);
            _unlink(filePath);
        } while (_findnext(findHandle, &findData) == 0);
        _findclose(findHandle);
    }

    _rmdir(accountDir);

    if (!SinglePlayer()) {
        g_Fdump(FDUMP_NOTICE, "LOG: Delete account %S \"%s\"\n", namePtr, accountDir);
    }

    if (account == nullptr)
        return;
    account->ForceLogout();

    // Retail rebuilds each "<hash>.fl" key from the account's character list and
    // erases it from the character-id map; erasing by stored pointer is equivalent.
    std::map<CiString, CAccount*>::iterator charIt =
        m_CharacterIDMap.begin();
    while (charIt != m_CharacterIDMap.end()) {
        if (charIt->second == account) {
            m_CharacterIDMap.erase(charIt++);
        } else {
            ++charIt;
        }
    }

    m_AccountNameMap.erase(it);

    delete account;
}

// Account/character hashes use Server_AccountCRC (server_playerdb.cpp, server_savefile.h):
// retail's CRC engine DAT_06d8fd38 -- width 31, poly 0x8005, reflected, XorIn/XorOut 0 --
// NOT the standard CRC-32, formatted "%02x-%08x" (length, hash).

// The account "name" file is obfuscated with a CONSTANT key: the low 16 bits of the CRC of
// the wide marker at .rdata:06d6ae80 (PlayerDB::CreateAccount, load_user_data,
// CAccount::InitFromFolder). Unlike the password file, it is reversible.
static const wchar_t* const g_AccountNameFileKeySource = L"AKL!8167fGBA0712";

unsigned short AccountNameFileXorKey() {
    return (unsigned short)Server_AccountCRC(
        reinterpret_cast<const unsigned char*>(g_AccountNameFileKeySource),
        (unsigned int)(wcslen(g_AccountNameFileKeySource) * sizeof(wchar_t)));
}

// PlayerDB::CreateAccount -- retail 0x723E0 (ordinal 89). False when the directory already
// exists (read AND write access, tested before and after BuildDirectory).
bool PlayerDB::CreateAccount(CiWString& accountName) {
    const wchar_t* namePtr = accountName.c_str();

    char accountDir[260];
    BuildAccountDir(accountDir, namePtr);

    if (_access(accountDir, 6) == 0) {
        return false;
    }

    BuildDirectory(accountDir);

    if (_access(accountDir, 6) != 0) {
        return false;
    }

    char namePath[260];
    _makepath(namePath, nullptr, accountDir, "name", nullptr);

    FILE* nameFile = fopen(namePath, "wb");
    if (nameFile == nullptr) {
        DeleteAccount(accountName);
        return false;
    }

    // The constant marker-string key.
    size_t nameLen = wcslen(namePtr);
    unsigned short xorKey = AccountNameFileXorKey();
    unsigned short encoded[1024];
    XorEncodeWString(encoded, namePtr, xorKey);
    fwrite(encoded, 2, nameLen, nameFile);
    fclose(nameFile);

    if (!SinglePlayer()) {
        g_Fdump(FDUMP_NOTICE, "LOG: Create account %S \"%s\"\n", namePtr, accountDir);
    }

    // operator new(0x38); InitFromFolder fills the name from the "name" file just written.
    CAccount* newAccount = new CAccount();
    newAccount->InitFromFolder(accountDir);

    // Keyed by the ACCOUNT's own name.
    m_AccountNameMap[newAccount->m_Name] = newAccount;

    return true;
}

// GetAccountAdminRights -- RVA 0x72730, export 144: CAccount+0x32.
bool PlayerDB::GetAccountAdminRights(CiWString& name) {
    std::map<CiWString, CAccount*>::iterator it =
        m_AccountNameMap.find(name);
    if (it != m_AccountNameMap.end() && it->second != nullptr) {
        return it->second->m_Admin;
    }
    return false;
}

// <UserDataPath>\Accts or \Accts\MultiPlayer.
static void BuildAccountFolderPath(char* outPath, unsigned int outPathSize) {
    char userDataPath[260];
    GetUserDataPath(userDataPath);
    const char* subDir = SinglePlayer() ? "Accts" : "Accts\\MultiPlayer";
    _makepath_s(outPath, outPathSize, nullptr, userDataPath, subDir, nullptr);
}

// The account's directory: the hashed lower-case name in MP, the plain name in SP.
static void BuildAccountFilePath(char* outPath, unsigned int outPathSize,
                                 const std::wstring& accountName) {
    char dirPath[260];
    BuildAccountFolderPath(dirPath, sizeof(dirPath));
    if (!SinglePlayer()) {
        std::wstring lower = accountName;
        for (std::wstring::size_type i = 0; i < lower.size(); ++i) {
            lower[i] = (wchar_t)towlower(lower[i]);
        }
        unsigned int charLen = (unsigned int)lower.size();
        unsigned int hash = Server_AccountCRC(
            reinterpret_cast<const unsigned char*>(lower.c_str()),
            charLen * (unsigned int)sizeof(wchar_t));
        char hashBuf[32];
        sprintf_s(hashBuf, sizeof(hashBuf), "%02x-%08x", charLen, hash);
        _makepath_s(outPath, outPathSize, nullptr, dirPath, hashBuf, nullptr);
    } else {
        char nameBuf[260];
        wcstombs(nameBuf, accountName.c_str(), sizeof(nameBuf));
        _makepath_s(outPath, outPathSize, nullptr, dirPath, nameBuf, nullptr);
    }
}

// SetAccountAdminRights -- RVA 0x72790, export 406: creates or unlinks the account's
// "admin" marker file and sets CAccount+0x32.
bool PlayerDB::SetAccountAdminRights(CiWString& name, bool admin) {
    std::map<CiWString, CAccount*>::iterator it =
        m_AccountNameMap.find(name);
    if (it == m_AccountNameMap.end() || it->second == nullptr) {
        return false;
    }

    CAccount* account = it->second;

    // Build the account file path
    char accountPath[260];
    BuildAccountFilePath(accountPath, sizeof(accountPath), CiToWide(name));

    // Build the "admin" file path
    char adminFilePath[260];
    _makepath_s(adminFilePath, sizeof(adminFilePath), nullptr, accountPath, "admin", nullptr);

    if (admin) {
        // Create the admin marker file
        FILE* file = fopen(adminFilePath, "wb");
        if (file != nullptr) {
            fclose(file);
            account->m_Admin = admin;                                     // account+0x32
            return true;
        }
    } else {
        _unlink(adminFilePath);
    }
    account->m_Admin = admin;
    return true;
}

// LockAccountAccess -- RVA 0x72A40, export 331: a logged-in account is kicked through
// IClient slot 17 (no null test on the interface), then CAccount+0x30 is set.
void PlayerDB::LockAccountAccess(CiWString& name) {
    std::map<CiWString, CAccount*>::iterator it =
        m_AccountNameMap.find(name);
    if (it == m_AccountNameMap.end() || it->second == nullptr) {
        return;
    }

    CAccount* account = it->second;

    if (account->m_ClientID != 0) {
        extern IClient* g_ClientInterface;
        g_ClientInterface->DisconnectClient(account->m_ClientID);
    }

    account->m_Locked = true;
}

// PlayerDB::UnlockAccountAccess -- retail RVA 0x72A80, ordinal 469: CAccount+0x30 = 0.
void PlayerDB::UnlockAccountAccess(CiWString& charName) {
    std::map<CiWString, CAccount*>::iterator it =
        m_AccountNameMap.find(charName);

    if (it == m_AccountNameMap.end()) {
        return;
    }

    CAccount* account = it->second;
    if (account != nullptr) {
        account->m_Locked = false;
    }
}

// The lower-cased wide name's raw bytes, account-CRC'd, as "%02x-%08x" (length, hash).
static std::string ComputeHashedCharacterID(const std::wstring& charName) {
    std::wstring lower = charName;
    for (std::wstring::size_type i = 0; i < lower.size(); ++i) {
        lower[i] = (wchar_t)towlower(lower[i]);
    }
    unsigned int charLen = (unsigned int)lower.size();
    unsigned int hash = Server_AccountCRC(
        reinterpret_cast<const unsigned char*>(lower.c_str()),
        charLen * (unsigned int)sizeof(wchar_t));
    char buf[32];
    sprintf_s(buf, sizeof(buf), "%02x-%08x", charLen, hash);
    return std::string(buf);
}

static std::string ComputeHashedCharacterID(const CiWString& charName) {
    return ComputeHashedCharacterID(CiToWide(charName));
}

// FindAccountFromCharacterID -- RVA 0x72AE0, export 125.
CAccount* PlayerDB::FindAccountFromCharacterID(CiString& charID) {
    std::map<CiString, CAccount*>::iterator it =
        m_CharacterIDMap.find(charID);
    if (it != m_CharacterIDMap.end()) {
        return it->second;
    }
    return nullptr;
}

CAccount* PlayerDB::FindAccountFromClientID(unsigned int clientID) {
    // Retail (0x06d52b40) returns slot[ClientId-1].m_AccountPtr with NO bounds check; the
    // port's range test is an addition.
    if (clientID == 0) return nullptr;
    if (clientID > m_MaxPlayers || !m_PlayerArray) return nullptr;
    return m_PlayerArray[clientID - 1].m_AccountPtr;
}

// FindAccountFromCharacterName -- RVA 0x72B60, export 126: the hashed character id
// "XX-XXXXXXXX.fl" looked up in the character-id map.
CAccount* PlayerDB::FindAccountFromCharacterName(CiWString& charName) {
    std::string charID = ComputeHashedCharacterID(charName);
    char fileName[260];
    _makepath_s(fileName, sizeof(fileName), nullptr, nullptr, charID.c_str(), "fl");
    _strlwr(fileName);
    std::map<CiString, CAccount*>::iterator it =
        m_CharacterIDMap.find(CiString(fileName));
    if (it != m_CharacterIDMap.end()) {
        return it->second;
    }
    return nullptr;
}

// FindAccountFromName -- RVA 0x72CD0, export 128.
CAccount* PlayerDB::FindAccountFromName(CiWString& name) {
    std::map<CiWString, CAccount*>::iterator it =
        m_AccountNameMap.find(name);
    if (it != m_AccountNameMap.end()) {
        return it->second;
    }
    return nullptr;
}

// PlayerDB::DeleteCharacterFromID -- retail RVA 0x72D30, ordinal 100: the account (when
// non-null) deletes the .fl file and its list entry, then the map entry is erased.
void PlayerDB::DeleteCharacterFromID(CiString& charID) {
    std::map<CiString, CAccount*>::iterator it =
        m_CharacterIDMap.find(charID);

    if (it == m_CharacterIDMap.end()) {
        return;
    }

    CAccount* account = it->second;
    if (account != nullptr) {
        account->DeleteCharacterFromID(charID);
    }

    m_CharacterIDMap.erase(it);
}

// Retail RVA 0x72D90: the name hashed to its character id, then DeleteCharacterFromID.
bool PlayerDB::DeleteCharacterFromName(CiWString& charName) {
    if (charName.empty()) return true;

    std::string charID = ComputeHashedCharacterID(charName);

    char fileName[260];
    _makepath_s(fileName, sizeof(fileName), nullptr, nullptr, charID.c_str(), "fl");
    _strlwr(fileName);

    CiString charKey(fileName);
    DeleteCharacterFromID(charKey);

    return true;
}

// PlayerDB::ReadCharacterName -- retail .text:06d52fe0 (thiscall). The save is read as FLS1
// (decoded), plain, or rejected (FLSG). Only "Player" headers are walked; "/*" and "*/"
// values nest a comment counter, and "name" counts only while it is <= 0; the value is
// hex-decoded. The out-string is written only on the hit and the fail exits (L""); retail
// never clears it on entry and has no null test on the path.
void PlayerDB::ReadCharacterName(const char* filePath, CiWString& outName) {
    CSaveFileBuffer buffer;
    INIReader reader;

    bool loaded = false;
    buffer.m_File = fopen(filePath, "rt");
    if (buffer.m_File != nullptr) {
        char magic[4] = { 0, 0, 0, 0 };
        fread(magic, 1, 4, buffer.m_File);
        if (memcmp(magic, g_Server_FLS1Magic, 4) == 0) {
            fclose(buffer.m_File);
            buffer.m_File = nullptr;
            buffer.m_File = fopen(filePath, "rb");
            if (buffer.m_File != nullptr) {
                buffer.ReadTail(4);
                buffer.Encode();
                loaded = true;
            }
        } else if (memcmp(magic, "FLSG", 4) != 0) {
            buffer.ReadTail(0);
            loaded = true;
        }
    }

    if (loaded) {
        reader.OpenMemory(buffer.m_Contents.c_str(),
                           (unsigned int)buffer.m_Contents.size());
        if (reader.ReadHeader()) {
            do {
                int commentDepth = 0;
                if (!reader.IsHeader("Player") || !reader.ReadValue())
                    continue;
                do {
                    if (reader.IsValue("/*"))
                        ++commentDepth;
                    else if (reader.IsValue("*/"))
                        --commentDepth;
                    if (commentDepth > 0 || !reader.IsValue("name"))
                        continue;
                    wchar_t wideBuf[0x400];
                    HexToWide(reader.GetValueString(), wideBuf);
                    outName.assign(wideBuf, wcslen(wideBuf));
                    return;
                } while (reader.ReadValue());
            } while (reader.ReadHeader());
        }
    }

    outName.assign(L"", wcslen(L""));
}

// PlayerDB::login -- retail RVA 0x732F0, ordinal 501: 1 when the account is already logged
// in (wcsicmp on AccountName at slot+0x00), else load_user_data.
unsigned char PlayerDB::Login(const LoginInfo& info, unsigned int sessionID) {
    const wchar_t* loginName = info.accountName;
    if (!m_PlayerArray) return 2;

    PlayerData* current = TraverseActive(nullptr);
    while (current != nullptr) {
        if (_wcsicmp(current->m_AccountName, loginName) == 0) {
            return LOGIN_ALREADY_LOGGED_IN;
        }
        current = TraverseActive(current);
    }

    // Not already logged in — proceed with load_user_data
    return LoadUserData(info, sessionID);
}

PlayerData* PlayerDB::TraverseActive(PlayerData* current) const {
    if (!m_PlayerArray) return nullptr;
    // Retail walks to [this+0x1c], the end pointer init stores, not to a bound
    // recomputed from MaxPlayers.
    PlayerData* start = (current == nullptr) ? m_PlayerArray : current + 1;
    for (PlayerData* slot = start; slot < m_PlayerArrayEnd; ++slot) {
        if (slot->m_ClientID != 0) return slot;
    }
    return nullptr;
}

// PlayerDB::load_user_data -- retail .text:06d533a0, ordinal 499. The account directory is
// the hashed name in MP (FUN_06d46370 inlined, Server_AccountDirName), the plain name in
// SP. A missing directory is created when the login asks for it. Outside single player the
// "name" file is XOR-decoded with the constant key and must match the login name. The slot
// is indexed raw.
unsigned char PlayerDB::LoadUserData(const LoginInfo& info, unsigned int sessionID) {
    char dirName[260];
    char accountDir[260];
    if (IsMPServer()) {
        Server_AccountDirName(dirName, info.accountName);
        _makepath(accountDir, nullptr, Server_GetAccountsRoot(), dirName, nullptr);
    } else {
        wcstombs(dirName, info.accountName, 0x104);
        _makepath(accountDir, nullptr, Server_GetAccountsRoot(), dirName, nullptr);
    }

    if (_access(accountDir, 6) != 0) {
        // Retail tests the low BYTE only.
        if ((unsigned char)info.createFlag == 0)
            return 2;
        if (CreateAccount(info) != 0)
            return 2;
    }

    if (!SinglePlayer()) {
        char namePath[260];
        _makepath(namePath, nullptr, accountDir, "name", nullptr);
        FILE* nameFile = fopen(namePath, "rb");
        if (nameFile == nullptr)
            return 2;
        unsigned short encoded[0x400];
        size_t const charsRead = fread(encoded, 2, 0x400, nameFile);
        fclose(nameFile);
        unsigned short const xorKey = AccountNameFileXorKey();
        unsigned short decoded[0x400];
        for (size_t i = 0; i < charsRead; ++i)
            decoded[i] = (unsigned short)(encoded[i] ^ xorKey);
        if (charsRead != wcslen(info.accountName))
            return 2;
        if (memcmp(info.accountName, decoded, charsRead * sizeof(decoded[0])) != 0)
            return 2;
    }

    return m_PlayerArray[sessionID - 1].LoginAccount(accountDir, info,
                                                      sessionID);
}

// PlayerDB::create_restart_file -- retail .text:06d536d0, ordinal 479. Builds
// <AccountDir>\Restart.fl through the ini writer (SaveGame_Writer) from <exe
// dir>\NewPlayer.fl (FLS1-encoded or plain; FLSG fails) followed by the initial_world
// file, copied in 0x200-byte blocks; then the FLS1 rewrite. The template text is passed
// to fprintf AS THE FORMAT, as in retail. A missing world file still rewrites, then
// removes Restart.fl and fails.

// Retail FUN_06d53b60: the FDUMP flags word ((Category << 4) with the level in the low
// nibble).
static int PlayerDB_MakeDumpFlags(int category, unsigned int level) {
    unsigned int const high = (unsigned int)category << 4;
    return (int)(((high ^ level) & 0xf) ^ high);
}

bool PlayerDB::CreateRestartFile(const char* accountDir) {
    static char const* const sourceFile = "E:\\FL\\Scratch\\Source\\Server\\PlayerDB.cpp";
    bool result = false;
    char restartPath[0x104];
    _makepath(restartPath, nullptr, accountDir, "Restart", "fl");

    CSaveGameWriter save;
    if (!save.Open(restartPath)) {
        g_Fdump(PlayerDB_MakeDumpFlags(0x10000, 2),
              "%s(%d) : *** WARNING: Failed to open '%s' for writing.\n",
              sourceFile, 0x156c, restartPath);
        return result;
    }

    char templatePath[0x104];
    GetModuleFileNameA(nullptr, templatePath, 0x104);
    char drive[4];
    char dir[0x100];
    _splitpath(templatePath, drive, dir, nullptr, nullptr);
    _makepath(templatePath, drive, dir, "NewPlayer.fl", nullptr);

    CSaveFileBuffer templateObject;
    templateObject.m_File = fopen(templatePath, "rt");
    if (templateObject.m_File != nullptr) {
        // Retail reads into an uninitialised dword; zero here only so that a file shorter
        // than four bytes compares as neither magic.
        unsigned int magic = 0;
        fread(&magic, 1, 4, templateObject.m_File);
        if (magic == 0x31534c46) {                                         // "FLS1"
            templateObject.CloseFile();
            templateObject.m_File = fopen(templatePath, "rb");
            if (templateObject.m_File != nullptr) {
                templateObject.ReadTail(4);                                       // FUN_06d48960
                templateObject.Encode();                                          // FUN_06d48b60
            }
        } else if (magic == 0x47534c46) {                                  // "FLSG"
            goto TemplateFailed;
        } else {
            templateObject.ReadTail(0);
        }
    }
    if (templateObject.m_File == nullptr)
        goto TemplateFailed;

    {
        fprintf(save.m_File, templateObject.m_Contents.c_str());
        if (templateObject.m_File != nullptr) {
            fclose(templateObject.m_File);
            templateObject.m_File = nullptr;
        }

        // Retail builds the world path in place; the data directory gets its own buffer
        // here so the result does not depend on _makepath's handling of overlapping output.
        char dataPath[0x104];
        DALib::g_Data->GetFileSysPath(dataPath, 0x104);
        extern char g_InitialWorldPath[260];                                // .data:DAT_06d8f9c8
        char worldPath[0x104];
        _makepath(worldPath, nullptr, dataPath, g_InitialWorldPath, nullptr);

        FILE* world = fopen(worldPath, "rt");
        if (world != nullptr) {
            char block[0x200];
            size_t got;
            do {
                got = fread(block, 1, 0x200, world);
                if (got != 0)
                    fwrite(block, 1, got, save.m_File);
            } while (got >= 0x200);
            fclose(world);
            result = true;
            if (save.m_File != nullptr) {
                save.ReadBackAndEncode();
                save.CloseFile();
                save.RewriteEncoded();
            }
            return result;
        }

        // This severity is a literal in retail; the other two use FUN_06d53b60.
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: Failed to open '%s' for reading.\n",
              sourceFile, 0x155e, worldPath);
        if (save.m_File != nullptr) {
            save.ReadBackAndEncode();
            save.CloseFile();
            save.RewriteEncoded();
        }
        remove(restartPath);
        return result;
    }

TemplateFailed:
    g_Fdump(PlayerDB_MakeDumpFlags(0x10000, 2),
          "%s(%d) : *** WARNING: Failed to open '%s' for reading.\n",
          sourceFile, 0x1565, templatePath);
    save.Close();                                                           // FUN_06d4eb00
    remove(restartPath);
    return result;
}

// PlayerDB::create_account -- retail .text:06d53d50, ordinal 477. SP: build the directory
// and Restart.fl. MP: refused unless new players are allowed (+0x0c), else CreateAccount.
int PlayerDB::CreateAccount(const LoginInfo& info) {
    int result = -1;
    char dirName[260];
    char accountDir[260];
    if (IsMPServer()) {
        Server_AccountDirName(dirName, info.accountName);
        _makepath(accountDir, nullptr, Server_GetAccountsRoot(), dirName, nullptr);
    } else {
        wcstombs(dirName, info.accountName, 0x104);
        _makepath(accountDir, nullptr, Server_GetAccountsRoot(), dirName, nullptr);
    }

    if (SinglePlayer()) {
        if (_access(accountDir, 6) != 0)
            BuildDirectory(accountDir);
        if (!CreateRestartFile(accountDir))
            return result;
        return 0;
    }

    // FLServer's "Allow New Players" (+0x0c) gates account creation.
    if (!m_AllowNewPlayers)
        return result;
    CiWString name(info.accountName, wcslen(info.accountName));
    if (CreateAccount(name))
        result = 0;
    return result;
}

// PlayerDB::create_new_character -- retail RVA 0x73FD0, ordinal 478. The character id is
// the HASH of the lower-cased name plus ".fl", the spelling every lookup path expects. An
// id already taken fails. A full account (5 characters) returns TRUE without creating
// anything, as retail does. The save file is written FIRST (FUN_06d4b790); its result
// gates the registration and is returned.
bool PlayerDB::CreateNewCharacter(const CreateCharacterInfo& info, unsigned int sessionID) {
    std::string hashedID = ComputeHashedCharacterID(std::wstring(info.name));
    char fileName[260];
    _makepath(fileName, nullptr, nullptr, hashedID.c_str(), "fl");

    char lowerFileName[260];
    strcpy_s(lowerFileName, sizeof(lowerFileName), fileName);
    _strlwr(lowerFileName);

    CiString charKey(lowerFileName);
    std::map<CiString, CAccount*>::iterator existingIt =
        m_CharacterIDMap.find(charKey);

    if (existingIt != m_CharacterIDMap.end()) {
        return false;
    }

    // The slot is indexed directly; no null test on the account.
    PlayerData* player = &m_PlayerArray[sessionID - 1];
    CAccount* account = player->m_AccountPtr;

    if (account->m_Characters.size() >= 5) {
        return true;
    }

    if (!player->CreateNewCharacter(info)) {
        return false;
    }

    // The NAME, onto the account's list.
    account->m_Characters.push_back(CiWString(info.name));

    m_CharacterIDMap[charKey] = account;

    return true;
}

// PlayerDB::cleanup -- retail RVA 0x74340, ordinal 473. Retail ignores `this` and indexes
// the global `Players` (the same object). Leave the system, leave the base, event 0x3a,
// cancel any trade with reason 4. Not a wrapper around logout(), which starts with the
// same steps and then does much more.
void PlayerDB::Cleanup(unsigned int sessionID) {
    if (sessionID == 0 || sessionID > m_MaxPlayers || !m_PlayerArray) return;

    PlayerData& slot = m_PlayerArray[sessionID - 1];

    PlayerDB_LeaveSystem(slot, sessionID);
    PlayerDB_LeaveBase(slot, sessionID);

    // Vestigial in retail: leaving the system has already zeroed system_id, so this guard
    // cannot pass in a normal teardown. Kept for shape.
    unsigned int systemField = slot.m_SystemID;
    if ((systemField & 0x3fffffff) != 0) {
        unsigned int payload[3];
        payload[0] = systemField;
        payload[1] = 0;
        payload[2] = sessionID;
        Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_EXIT, payload);
    }

    if (slot.m_TradeOffer != nullptr) {
        GetServerInterface()->TerminateTrade(sessionID, 4);
    }
}

void PlayerDB::Logout(unsigned int sessionID) {
    if (sessionID == 0 || sessionID > m_MaxPlayers || !m_PlayerArray) return;
    PlayerData& slot = m_PlayerArray[sessionID - 1];

    // (1) MP only: FUN_06d4c430, the save-game writer (PlayerData::AutoSave,
    //     server_characterfile.cpp) -- flush this session's character to disk before tearing
    //     the slot down. Its own gates decide whether anything is written.
    if (!SinglePlayer()) {
        slot.AutoSave();
    }

    // (2) The same two teardown steps cleanup() runs, in the same order.
    PlayerDB_LeaveSystem(slot, sessionID);
    PlayerDB_LeaveBase(slot, sessionID);

    // (3) Event 0x3a, vestigial as in cleanup.
    unsigned int systemField = slot.m_SystemID;
    if ((systemField & 0x3fffffff) != 0) {
        unsigned int payload[3];
        payload[0] = systemField;
        payload[1] = 0;
        payload[2] = sessionID;
        Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_EXIT, payload);
    }

    // (4)
    if (slot.m_TradeOffer != nullptr) {
        GetServerInterface()->TerminateTrade(sessionID, 4);
    }

    // (5) The logout event, a ONE-dword payload.
    unsigned int logoutPayload = sessionID;
    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_LOGOUT, &logoutPayload);

    // (6) .data:DAT_06d8f9a0.
    ++g_ServerStats.logoutCount;

    // (7) Tell the player's group, if any (+0x404).
    if (slot.m_GroupPtr != nullptr) {
        slot.m_GroupPtr->HandleClientLogout(sessionID);
    }

    // (8) Every OTHER occupied session drops this player from its player list
    //     (FLPACKET_SERVER_PLAYERLIST), when this session actually picked a character.
    if ((!IsMPServer() || slot.m_SelectedCharacter.IsValid())
        && m_MaxPlayers != 0) {
        for (unsigned int other = 1; other <= m_MaxPlayers; ++other) {
            if (other == sessionID) continue;
            if (m_PlayerArray[other - 1].m_ClientID == 0) continue;
            g_ClientInterface->SendServerPlayerListRemove(other, sessionID);
        }
    }

    // (9) On an MP server, log the logout. The second field is the account DIRECTORY PATH
    //     (CAccount+0x14, filled at login by FUN_06d48e80).
    CiWString logoutName(slot.m_AccountName);
    CAccount* account = FindAccountFromName(logoutName);
    if (account != nullptr && !SinglePlayer()) {
        g_Fdump(FDUMP_NOTICE, "LOG: Logout on account %S (\"%s\")\n",
              slot.m_AccountName, account->m_DirectoryPath.c_str());
    }

    // (10) The slot teardown; clearing m_ClientID is what frees the slot for reuse.
    slot.Teardown();
}

void PlayerDB::LogoutAll() {
    if (!m_PlayerArray) return;

    PlayerData* current = nullptr;
    while (true) {
        current = TraverseActive(current);
        if (current == nullptr) break;

        // The session id is the slot's m_ClientID.
        unsigned int sessionID = current->m_ClientID;
        if (sessionID != 0) {
            Logout(sessionID);
        }
    }
}

// Retail 0x06d54640. On an MP server a session that has not selected a character has no
// active name. The name is FUN_06d4eda0's: resolved through the reputation vibe, aliasing
// the vibe's own buffer (or the static fallback).
const wchar_t* PlayerDB::GetActiveCharacterName(unsigned int sessionID) const {
    if (sessionID == 0 || sessionID > m_MaxPlayers || !m_PlayerArray) return nullptr;
    const PlayerData& slot = m_PlayerArray[sessionID - 1];
    if (slot.m_ClientID == 0) return nullptr;
    if (IsMPServer() && !slot.m_SelectedCharacter.IsValid()) return nullptr;
    return slot.GetCharacterName();
}

unsigned int PlayerDB::CountPlayersInSystem(int systemID) {
    unsigned int count = 0;
    if (!m_PlayerArray) return 0;
    for (unsigned int index = 0; index < m_MaxPlayers; ++index) {
        const PlayerData& slot = m_PlayerArray[index];
        if (slot.m_ClientID != 0 && (int)slot.m_SystemID == systemID) {
            count++;
        }
    }
    return count;
}

// PlayerDB::SetMOTD -- retail RVA 0x746E0, ordinal 421: the MOTD at this+0x20, then
// IClient slot 115 to every connected slot.
void PlayerDB::SetMOTD(std::wstring& message) {
    m_Motd = message;

    extern IClient* g_ClientInterface;

    for (unsigned int index = 1; index <= m_MaxPlayers; ++index) {
        if (m_PlayerArray[index - 1].m_ClientID != 0) {
            g_ClientInterface->SendServerMiscObjUpdateMotd(index, message);
        }
    }
}

unsigned int PlayerDB::GetGroupID(unsigned int playerID) {
    if (!IsValid(playerID)) return 0;
    CPlayerGroup* groupPtr = m_PlayerArray[playerID - 1].m_GroupPtr;
    if (groupPtr != nullptr) {
        CPlayerGroup* group = groupPtr;
        return group->GetID();
    }
    return 0;
}

void PlayerDB::SendGroupID(unsigned int playerID, unsigned int groupID) {
    // Retail RVA 0x74890: IClient slot 118 to every valid player.
    extern IClient* g_ClientInterface;

    unsigned int maxPlayers = PlayerDB_GetMaxPlayers();
    if (maxPlayers == 0) return;

    for (unsigned int i = 1; i <= maxPlayers; i++) {
        if (!IsValid(i)) continue;
        g_ClientInterface->SendServerMiscObjUpdatePlayerGroup(i, playerID, groupID);
    }
}

void PlayerDB::SendSystemID(unsigned int playerID, unsigned int systemID) {
    // Retail RVA 0x74900: IClient slot 119 to every valid player.
    extern IClient* g_ClientInterface;

    unsigned int maxPlayers = PlayerDB_GetMaxPlayers();
    if (maxPlayers == 0) return;

    for (unsigned int i = 1; i <= maxPlayers; i++) {
        if (!IsValid(i)) continue;
        g_ClientInterface->SendServerMiscObjUpdateSystem(i, playerID, systemID);
    }
}

// Players -- `?Players@@3VPlayerDB@@A`, ordinal 352, .data:06d90260. The port's only player
// table. The ctor only nulls pointers and default-constructs containers, and nothing
// touches the table before IServerImpl::Startup calls Players.init().
SERVER_API PlayerDB g_Players;
