// The player database: PlayerDB (accounts, login and logout, character creation and deletion,
// lookups, the message of the day, local user paths), the account CRC and paths, and the two
// PlayerData members that share its statics: the cheat report and the destructor.
//
// The other PlayerData members are in PlayerData.cpp; saving and loading characters is in
// CharacterFile.cpp.
//
// Retail: Server.dll, Server\PlayerDB.cpp (class PlayerDB and two PlayerData members).

#include "Server/Pub.h"
#include "Server/PlayerDB.h"
#include "Common/PhySys.h"
#include "Common/FLIDMaker.h"
#include "Server/PlayerData.h"
#include "SaveGame.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/Universe.h"
#include "Common/Reputation.h"
#include "Server/StarSystem.h"
#include "Space/SrvGameObject.h"
#include "DALib/DALib.h"
#include "ReadFile/ReadFile.h"
#include "Server/CharacterSet.h"
#include "GF/BaseDB.h"
#include "RPC/IClient.h"
#include "ServerInternal.h"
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
#include "Server/IServerImpl.h"
#include "Server/SpaceObjInfo.h"
#include "Server/Controller.h"
#include "Common/RenderDisplayList.h"
#include <cstddef>

// ===========================================================================
// The account-path helpers the save-file writer uses: Server_GetAccountsRoot and
// Server_AccountDirName. The writer is in CharacterFile.cpp.
// ===========================================================================

// Variables local to this file.
namespace
{
    // Server_GetAccountsRoot's result buffer: one static buffer, so a caller can pass the
    // result as _makepath's `dir` and reuse its own locals.
    char g_AccountsRoot[260];

    // g_CheatMessage / LoadCheatMessage -- the last thing PlayerDB::Init does. MP only:
    // <exe dir>\CheatMessage.txt is read as raw UTF-16 (at most 0x50 wchar) over the default
    // L"Possible cheating detected: ". The consumer is PlayerData::ReportCheat below.
    wchar_t g_CheatMessage[0x50] = L"Possible cheating detected: ";
} // namespace

// See SaveGame.h.
char g_ServerLastSavePath[0x104];

// Returns the accounts root in g_AccountsRoot. Declared in SaveGame.h (also used by
// CharacterFile.cpp).
// Retail: 0x06d460f0
char const* Server_GetAccountsRoot() {
    char userDataPath[260];
    GetUserDataPath(userDataPath);
    _makepath(g_AccountsRoot, nullptr, userDataPath,
              IsMPServer() ? "Accts\\MultiPlayer" : "Accts", nullptr);
    return g_AccountsRoot;
}

// Server_AccountDirName builds the MP account-directory name "%02x-%08x" (wcslen(name),
// crc).
//
// The CRC is the Rocksoft-model engine Common.dll's CFLIDMaker uses, but a separate
// instance in Server.dll: register width 32, crc width 31, poly 0x8005,
// XorIn = XorOut = 0, reflect-in and table path both on. The finalize differs from
// CreateID and must not be copied from it: no `>> (32 - width)` fold-back and no
// 0x80000000 top bit, so the account hash is byteswap32(crc & 0x7fffffff). The input is
// the lowercased wide name, 2 * wcslen bytes.

// Helpers local to this file.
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

// Server_AccountCRC -- reset to XorIn, the table-driven block update, then the finalize.
// Only the reflect-in + table branch is live in the original: the two flags are written
// solely by the static initializer (both 1). Declared in SaveGame.h.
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

// Declared in SaveGame.h.
// Retail: 0x06d46370
void Server_AccountDirName(char* out, wchar_t const* accountName) {
    // No null check, as in the original.
    unsigned int const length = (unsigned int)wcslen(accountName);

    // The original uses _wcsdup + _wcslwr; towlower on a local copy is the same transform.
    std::wstring lowered;
    lowered.reserve(length);
    for (unsigned int i = 0; i < length; ++i)
        lowered.push_back((wchar_t)towlower(accountName[i]));

    unsigned int const folded = Server_AccountCRC(
        reinterpret_cast<unsigned char const*>(lowered.c_str()), length * 2);

    sprintf(out, "%02x-%08x", length, folded);
}

// ===========================================================================
// PlayerDB class implementation
// ===========================================================================

// The one PlayerDB, g_Players, is defined near the bottom of this file and declared in
// Pub.h.

// Helpers local to this file.
namespace {
    // Retail: 0x06d46150
    void LoadCheatMessage() {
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


    // Five entries, indexed by CheatReason.
    const char* const g_CheatReason[5] = {
        "None",
        "Ship Related",
        "Ship or Equipment not sold on base",
        "Equipment exceeds ship specs",
        "Ship capacity exceeded"
    };

    // The 0x200-byte scratch the writer fills and SubmitChat sends.
    unsigned char g_CheatChatBuffer[0x200];

    // The chat target of the cheat message; the original sets it once at startup.
    const unsigned int CHEAT_CHAT_TARGET_ID = 0x00010000;

    // The narrow-copy loop: `append(1, (char)wideChar)` per character, no null test.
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

// PlayerData::ReportCheat -- its only caller is the gate PlayerData::CheckForCheats
// (CheatReported latch, gated on the current base).
//  (1) FDUMP "LOG: Possible cheating detected (%s) by %s (%s)!" with the reason, the
//      character name (from the vibe, fallback L">>>BAD   NAME<<<", three spaces) and the
//      slot's AccountName, both as NARROW copies built with a truncating (char) cast.
//  (2) CStyleNode(0xd681) + CTextNode(g_CheatMessage) + CTextNode(characterName).
//  (3) On a successful encode, IServerImpl::SubmitChat(ChatID(0), size, buffer,
//      CHEAT_CHAT_TARGET_ID, -1); the `unsigned long` is the BYTE COUNT.
//  (4) A line appended to <UserDataPath>\Accts[\MultiPlayer]\cheaters.log.
// Retail: 0x06d4f570
void PlayerData::ReportCheat(CheatReason reason) {
    // (1) resolve the character name off the reputation vibe.
    const wchar_t* characterNameWide = g_CheatBadName;
    {
        FmtStr nameA;
        FmtStr nameB;
        const wchar_t* resolved = g_CheatBadName;
        int result = ::Reputation::Vibe::GetName(RepVibe, nameA, nameB, resolved);
        // Only -2 re-forces the fallback; any other failure code leaves whatever GetName
        // wrote into the out-parameter in place.
        characterNameWide = (result == -2) ? g_CheatBadName : resolved;
    }

    const std::string characterName = NarrowCopy(characterNameWide);
    const std::string accountName = NarrowCopy(this->AccountName);

    // The reason table is indexed with no range clamp, as in the original.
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
        // The name from (1) is NOT reused: GetName is called again, as in the original.
        wchar_t const* nodeName = g_CheatBadName;
        {
            FmtStr nameC;
            FmtStr nameD;
            int const result = ::Reputation::Vibe::GetName(RepVibe, nameC, nameD, nodeName);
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
            // g_Server's IChatServer subobject, a static object: no null test.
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

// Helpers local to this file.
namespace
{
    // CaseInsensitiveWString and std::wstring differ only in their traits type, so the few helpers that
    // take a std::wstring get a copy.
    std::wstring CiToWide(const CaseInsensitiveWString& str) {
        return std::wstring(str.c_str(), str.size());
    }
} // namespace

// PlayerDB::PlayerDB -- m_ServerID starts at ZERO.
// Retail: 0x06d50b10
PlayerDB::PlayerDB() {
    m_PlayerArray = nullptr;
    m_MaxPlayers = 0;
    m_ServerID = 0;
    m_AllowNewPlayers = false;
    m_PlayerArrayEnd = nullptr;
}

// Retail: 0x06d50c30
PlayerDB::~PlayerDB() {
    Free();

    // The name map owns its CAccount objects.
    std::map<CaseInsensitiveWString, CAccount*>::iterator it = m_AccountNameMap.begin();
    for (; it != m_AccountNameMap.end(); ++it) {
        delete it->second;
        it->second = nullptr;
    }
    m_AccountNameMap.clear();
    // The character-id map only borrows the same pointers.
    m_CharacterIDMap.clear();
}

// Retail: 0x06d50e40
void PlayerDB::Free() {
    if (m_PlayerArray) {
        // delete[]: ~PlayerData from the last slot to the first, then the array is freed.
        delete[] m_PlayerArray;
        m_PlayerArray = nullptr;
    }
    m_PlayerArrayEnd = nullptr;
    m_MaxPlayers = 0;
}

// The lookup helpers the rest of Server.dll calls. PlayerDB_GetPlayer is null for an
// out-of-range session AND for a slot that is not logged in (PlayerDB::IsValid:
// ClientID != 0).
PlayerSlot* __cdecl PlayerDB_GetPlayer(unsigned int sessionID) {
    if (!g_Players.IsValid(sessionID)) {
        return nullptr;
    }
    return &g_Players[sessionID];
}

unsigned int __cdecl PlayerDB_GetMaxPlayers() {
    return g_Players.GetMaxPlayerCount();
}

// PlayerDB::PlayerDB(const PlayerDB&) -- exported but never called inside Server.dll. A
// SHALLOW copy of the slot array; the CPlayerAccount's hash pointers are shared (its own
// copy ctor does that); MOTD and both containers deep-copied.
// Retail: 0x06ce1ae0
PlayerDB::PlayerDB(const PlayerDB& other)
    : m_ServerAccount(other.m_ServerAccount) {
    m_PlayerArray = other.m_PlayerArray;
    m_MaxPlayers = other.m_MaxPlayers;
    m_ServerID = other.m_ServerID;
    m_AllowNewPlayers = other.m_AllowNewPlayers;
    m_PlayerArrayEnd = other.m_PlayerArrayEnd;
    m_Motd = other.m_Motd;
    m_CharacterIDMap = other.m_CharacterIDMap;
    m_AccountNameMap = other.m_AccountNameMap;
}

// PlayerDB::operator= -- exported but never called internally. It does NOT free the
// existing slot array; it overwrites the pointers, then assigns the rest under a
// self-assignment check.
// Retail: 0x06ce1c50
PlayerDB& PlayerDB::operator=(const PlayerDB& other) {
    m_PlayerArray = other.m_PlayerArray;
    m_MaxPlayers = other.m_MaxPlayers;
    m_ServerID = other.m_ServerID;
    m_AllowNewPlayers = other.m_AllowNewPlayers;
    m_PlayerArrayEnd = other.m_PlayerArrayEnd;
    if (this != &other) {
        // Copies the two hash pointers, never the vtable pointer.
        m_ServerAccount = other.m_ServerAccount;
        m_Motd = other.m_Motd;
        m_CharacterIDMap = other.m_CharacterIDMap;
        m_AccountNameMap = other.m_AccountNameMap;
    }
    return *this;
}

// The UNDOCK: BaseDB::ExitLocation / UnloadBase, then CurrentBase and
// CurrentLocation zeroed on both paths.
// Retail: 0x06d18880
void PlayerDB_LeaveBase(PlayerData& slot, unsigned int sessionID) {
    if ((slot.CurrentBase & FLIDMaker::ID_VALUE_MASK) != 0) {
        if ((slot.CurrentLocation & FLIDMaker::ID_VALUE_MASK) != 0) {
            GetBaseDB()->ExitLocation(sessionID, slot.CurrentLocation);
        }
        GetBaseDB()->UnloadBase(sessionID, slot.CurrentBase);
    }
    slot.CurrentBase = 0;
    slot.CurrentLocation = 0;
    // EnteredBaseID is NOT touched here.
}

unsigned int PlayerDB::GetMaxPlayerCount() {
    return m_MaxPlayers;
}

unsigned int PlayerDB::GetServerID() {
    return m_ServerID;
}

// PlayerDB::GetServerSig -- the signature-hash string of m_ServerAccount.
// Retail: 0x06ce1ac0
const char* PlayerDB::GetServerSig() {
    return m_ServerAccount.GetAccountNameSigChar();
}

// Retail: 0x06ce1a00
bool PlayerDB::IsValid(const unsigned int& id) {
    // No test on the array pointer itself, as in the original.
    if (id == 0 || id - 1 >= m_MaxPlayers) return false;
    // The client-id field doubles as the slot-occupied flag.
    return m_PlayerArray[id - 1].ClientID != 0;
}

// PlayerDB::IsValidShipOwner -- the FIRST argument is the player id, the SECOND the ship
// flid.
// Retail: 0x06ce1a40
bool PlayerDB::IsValidShipOwner(const unsigned int& playerID, const unsigned int& shipFlid) {
    if (!IsValid(playerID)) return false;
    return m_PlayerArray[playerID - 1].ShipObjectID == shipFlid;
}

PlayerData& PlayerDB::operator[](const unsigned int& id) {
    return m_PlayerArray[id - 1];
}

unsigned int PlayerDB::ToIndex(unsigned int sessionID) {
    return (sessionID > 0) ? sessionID - 1 : 0;
}

std::wstring& PlayerDB::GetMOTD() {
    return m_Motd;
}

// PlayerData::~PlayerData -- the slot teardown, then the member destruction.
// Retail: 0x06d50e90
PlayerData::~PlayerData() {
    Teardown();
}

// Helpers local to this file.
namespace
{
    // The accounts root, kept in a global char buffer.
    char g_AccountRootDir[260] = { 0 };

    // Server-account bootstrap, part of PlayerDB::Init. Builds
    // <UserData>\Accts[\MultiPlayer], then for an MP server opens <root>\accounts.cfg,
    // creating it when missing: two random dwords, then the 0x24-byte account-name and
    // account-signature hashes of a fresh "SERVER" account. On read-back the server id is
    // re-derived by sscanf("%x") from the *signature* string (the dword written is
    // discarded); a failing verify unlinks the file and retries.
    void InitServerAccount(CPlayerAccount& serverAccount, unsigned int& outServerID) {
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

        // The original loops forever here; this code bounds the retry count.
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
} // namespace

// PlayerDB::Init -- the account/character directory scan is inline, as in the original,
// MP only: every "<root>\*" subdirectory (not starting with '.') becomes a CAccount
// (InitFromFolder) in the name map; every "<dir>\*.fl" save is registered lower-cased in
// the character-id map and its character NAME pushed onto the account's list. Map values
// are bare CAccount* (flags Locked, NotBanned and Admin, see PlayerDB.h).
// Retail: 0x06d510c0
void PlayerDB::Init(unsigned int maxPlayers, bool allowNewPlayers) {
    Free();
    m_AllowNewPlayers = allowNewPlayers;
    m_MaxPlayers = maxPlayers;
    if (maxPlayers > 0) {
        // PlayerData::PlayerData runs over every slot; no per-slot wipe follows.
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

            // PlayerDB owns these CAccount objects. operator[] is used without testing the
            // insert, as in the original, so a second directory with the same account name
            // REPLACES the first entry (the first CAccount is orphaned) and its *.fl files
            // are still registered below.
            m_AccountNameMap[account->Name] = account;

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

                m_CharacterIDMap[CaseInsensitiveString(lowerName)] = account;

                char savePath[260];
                _makepath_s(savePath, sizeof(savePath), nullptr, accountDir,
                            fileFind.name, nullptr);
                CaseInsensitiveWString characterName;
                ReadCharacterName(savePath, characterName);
                if (!characterName.empty()) {
                    // The NAME, not the file name (CAccount::DeleteCharacterFromID
                    // hashes each entry back into "<hash>.fl").
                    account->Characters.push_back(characterName);
                }
            } while (_findnext(fileHandle, &fileFind) == 0);
            _findclose(fileHandle);
        }
    }

    // The last call in PlayerDB::Init; outside the IsMPServer() gate because it does its
    // own SinglePlayer() check.
    LoadCheatMessage();
}

// PlayerDB::BuildLocalUserDir -- single player builds nothing; the accounts root
// (Server_GetAccountsRoot) is built with Common.dll's BuildDirectory.
// Retail: 0x06d518f0
void PlayerDB::BuildLocalUserDir() {
    if (!IsMPServer())
        return;
    BuildDirectory(Server_GetAccountsRoot());
}

// PlayerDB::MakeLocalUserPath -- "<accounts root>\<file>"; no null tests, no failure path.
// Retail: 0x06d51960
bool PlayerDB::MakeLocalUserPath(char* outPath, const char* fileName) {
    char const* const accountsRoot = Server_GetAccountsRoot();
    sprintf(outPath, "%s\\%s", accountsRoot, fileName);
    return true;
}

// ===========================================================================
// Account management helpers (static, file-local)
// ===========================================================================

// Helpers local to this file.
namespace
{
    // <UserData>\Accts[\MultiPlayer]\<DirName>: in MP the "%02x-%08x" account-CRC hash of the
    // LOWER-CASED name, in SP wcstombs(name).
    void BuildAccountDir(char* outPath, const wchar_t* accountName) {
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

    void XorEncodeWString(unsigned short* out, const wchar_t* in, unsigned short key) {
        while (*in != L'\0') {
            *out = (unsigned short)(*in ^ key);
            ++in;
            ++out;
        }
    }
} // namespace

// PlayerDB::GetCharactersForAccount -- returns true and reads neither argument; the
// original shares the body with IServerImpl::SwapConnections.
// Retail: 0x06d519e0
bool PlayerDB::GetCharactersForAccount(CaseInsensitiveWString& accountName,
                                       std::list<CaseInsensitiveWString>& outCharacters) {
    (void)accountName;
    (void)outCharacters;
    return true;
}

// Retail: 0x06d519f0
bool PlayerDB::SetAccountPassword(CaseInsensitiveWString& accountName,
                                  CaseInsensitiveWString& password) {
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
// PlayerDB::BanAccount
// Looks up account in map; if found, creates or deletes "banned" marker file
// and sets the account's banned flag.
// ===========================================================================
// Retail: 0x06d51d20
bool PlayerDB::BanAccount(CaseInsensitiveWString& accountName, bool ban) {
    // Look up account in our map
    std::map<CaseInsensitiveWString, CAccount*>::iterator it = m_AccountNameMap.find(accountName);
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

    account->NotBanned = !ban;
    return true;
}

// Retail: 0x06d51fd0
bool PlayerDB::GetAccountBanned(CaseInsensitiveWString& accountName) {
    std::map<CaseInsensitiveWString, CAccount*>::iterator it = m_AccountNameMap.find(accountName);
    if (it == m_AccountNameMap.end() || it->second == nullptr) {
        return false;
    }
    CAccount* account = it->second;
    return account->NotBanned == false;
}

// Retail: 0x06d52040
void PlayerDB::DeleteAccount(CaseInsensitiveWString& accountName) {
    const wchar_t* namePtr = accountName.c_str();

    std::map<CaseInsensitiveWString, CAccount*>::iterator it = m_AccountNameMap.find(accountName);
    CAccount* account = nullptr;
    if (it != m_AccountNameMap.end()) {
        account = it->second;
    }

    // The account's live client is disconnected before the disk is touched.
    if (account != nullptr && account->ClientID != 0) {
        extern IClient* g_ClientInterface;
        g_ClientInterface->DisconnectClient(account->ClientID);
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

    // The original rebuilds each "<hash>.fl" key from the account's character list and
    // erases it from the character-id map; erasing by stored pointer is equivalent.
    std::map<CaseInsensitiveString, CAccount*>::iterator charIt =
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

// Account/character hashes use Server_AccountCRC (PlayerDB.cpp, SaveGame.h):
// width 31, poly 0x8005, reflected, XorIn/XorOut 0 -- NOT the standard CRC-32, formatted
// "%02x-%08x" (length, hash).

// Constants local to this file.
namespace
{
    // The account "name" file is obfuscated with a CONSTANT key: the low 16 bits of the CRC of
    // this wide marker (PlayerDB::CreateAccount, LoadUserData, CAccount::InitFromFolder).
    // Unlike the password file, it is reversible.
    const wchar_t* const g_AccountNameFileKeySource = L"AKL!8167fGBA0712";
} // namespace

unsigned short AccountNameFileXorKey() {
    return (unsigned short)Server_AccountCRC(
        reinterpret_cast<const unsigned char*>(g_AccountNameFileKeySource),
        (unsigned int)(wcslen(g_AccountNameFileKeySource) * sizeof(wchar_t)));
}

// PlayerDB::CreateAccount -- false when the directory already exists (read AND write
// access, tested before and after BuildDirectory).
// Retail: 0x06d523e0
bool PlayerDB::CreateAccount(CaseInsensitiveWString& accountName) {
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

    // InitFromFolder fills the name from the "name" file just written.
    CAccount* newAccount = new CAccount();
    newAccount->InitFromFolder(accountDir);

    // Keyed by the ACCOUNT's own name.
    m_AccountNameMap[newAccount->Name] = newAccount;

    return true;
}

// GetAccountAdminRights -- the account's Admin flag.
// Retail: 0x06d52730
bool PlayerDB::GetAccountAdminRights(CaseInsensitiveWString& name) {
    std::map<CaseInsensitiveWString, CAccount*>::iterator it =
        m_AccountNameMap.find(name);
    if (it != m_AccountNameMap.end() && it->second != nullptr) {
        return it->second->Admin;
    }
    return false;
}

// Helpers local to this file.
namespace
{
    // <UserDataPath>\Accts or \Accts\MultiPlayer.
    void BuildAccountFolderPath(char* outPath, unsigned int outPathSize) {
        char userDataPath[260];
        GetUserDataPath(userDataPath);
        const char* subDir = SinglePlayer() ? "Accts" : "Accts\\MultiPlayer";
        _makepath_s(outPath, outPathSize, nullptr, userDataPath, subDir, nullptr);
    }

    // The account's directory: the hashed lower-case name in MP, the plain name in SP.
    void BuildAccountFilePath(char* outPath, unsigned int outPathSize,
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
} // namespace

// SetAccountAdminRights -- creates or unlinks the account's "admin" marker file and sets
// CAccount::Admin.
// Retail: 0x06d52790
bool PlayerDB::SetAccountAdminRights(CaseInsensitiveWString& name, bool admin) {
    std::map<CaseInsensitiveWString, CAccount*>::iterator it =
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
            account->Admin = admin;
            return true;
        }
    } else {
        _unlink(adminFilePath);
    }
    account->Admin = admin;
    return true;
}

// LockAccountAccess -- a logged-in account is disconnected (no null test on the
// interface), then CAccount::Locked is set.
// Retail: 0x06d52a40
void PlayerDB::LockAccountAccess(CaseInsensitiveWString& name) {
    std::map<CaseInsensitiveWString, CAccount*>::iterator it =
        m_AccountNameMap.find(name);
    if (it == m_AccountNameMap.end() || it->second == nullptr) {
        return;
    }

    CAccount* account = it->second;

    if (account->ClientID != 0) {
        extern IClient* g_ClientInterface;
        g_ClientInterface->DisconnectClient(account->ClientID);
    }

    account->Locked = true;
}

// PlayerDB::UnlockAccountAccess -- clears CAccount::Locked.
// Retail: 0x06d52a80
void PlayerDB::UnlockAccountAccess(CaseInsensitiveWString& charName) {
    std::map<CaseInsensitiveWString, CAccount*>::iterator it =
        m_AccountNameMap.find(charName);

    if (it == m_AccountNameMap.end()) {
        return;
    }

    CAccount* account = it->second;
    if (account != nullptr) {
        account->Locked = false;
    }
}

// Helpers local to this file.
namespace
{
    // The lower-cased wide name's raw bytes, account-CRC'd, as "%02x-%08x" (length, hash).
    std::string ComputeHashedCharacterID(const std::wstring& charName) {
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

    std::string ComputeHashedCharacterID(const CaseInsensitiveWString& charName) {
        return ComputeHashedCharacterID(CiToWide(charName));
    }
} // namespace

// Retail: 0x06d52ae0
CAccount* PlayerDB::FindAccountFromCharacterID(CaseInsensitiveString& charID) {
    std::map<CaseInsensitiveString, CAccount*>::iterator it =
        m_CharacterIDMap.find(charID);
    if (it != m_CharacterIDMap.end()) {
        return it->second;
    }
    return nullptr;
}

// Retail: 0x06d52b40
CAccount* PlayerDB::FindAccountFromClientID(unsigned int clientID) {
    // The original returns slot[clientID-1].Account with NO bounds check; the range test
    // here is an addition.
    if (clientID == 0) return nullptr;
    if (clientID > m_MaxPlayers || !m_PlayerArray) return nullptr;
    return m_PlayerArray[clientID - 1].Account;
}

// FindAccountFromCharacterName -- the hashed character id "XX-XXXXXXXX.fl" looked up in
// the character-id map.
// Retail: 0x06d52b60
CAccount* PlayerDB::FindAccountFromCharacterName(CaseInsensitiveWString& charName) {
    std::string charID = ComputeHashedCharacterID(charName);
    char fileName[260];
    _makepath_s(fileName, sizeof(fileName), nullptr, nullptr, charID.c_str(), "fl");
    _strlwr(fileName);
    std::map<CaseInsensitiveString, CAccount*>::iterator it =
        m_CharacterIDMap.find(CaseInsensitiveString(fileName));
    if (it != m_CharacterIDMap.end()) {
        return it->second;
    }
    return nullptr;
}

// Retail: 0x06d52cd0
CAccount* PlayerDB::FindAccountFromName(CaseInsensitiveWString& name) {
    std::map<CaseInsensitiveWString, CAccount*>::iterator it =
        m_AccountNameMap.find(name);
    if (it != m_AccountNameMap.end()) {
        return it->second;
    }
    return nullptr;
}

// PlayerDB::DeleteCharacterFromID -- the account (when non-null) deletes the .fl file and
// its list entry, then the map entry is erased.
// Retail: 0x06d52d30
void PlayerDB::DeleteCharacterFromID(CaseInsensitiveString& charID) {
    std::map<CaseInsensitiveString, CAccount*>::iterator it =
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

// The name hashed to its character id, then DeleteCharacterFromID.
// Retail: 0x06d52d90
bool PlayerDB::DeleteCharacterFromName(CaseInsensitiveWString& charName) {
    if (charName.empty()) return true;

    std::string charID = ComputeHashedCharacterID(charName);

    char fileName[260];
    _makepath_s(fileName, sizeof(fileName), nullptr, nullptr, charID.c_str(), "fl");
    _strlwr(fileName);

    CaseInsensitiveString charKey(fileName);
    DeleteCharacterFromID(charKey);

    return true;
}

// PlayerDB::ReadCharacterName -- the save is read as FLS1 (decoded), plain, or rejected
// (FLSG). Only "Player" headers are walked; "/*" and "*/" values nest a comment counter,
// and "name" counts only while it is <= 0; the value is hex-decoded. The out-string is
// written only on the hit and the fail exits (L""); it is never cleared on entry and the
// path has no null test.
// Retail: 0x06d52fe0
void PlayerDB::ReadCharacterName(const char* filePath, CaseInsensitiveWString& outName) {
    CSaveFileBuffer buffer;
    INIReader reader;

    bool loaded = false;
    buffer.File = fopen(filePath, "rt");
    if (buffer.File != nullptr) {
        char magic[4] = { 0, 0, 0, 0 };
        fread(magic, 1, 4, buffer.File);
        if (memcmp(magic, g_Server_FLS1Magic, 4) == 0) {
            fclose(buffer.File);
            buffer.File = nullptr;
            buffer.File = fopen(filePath, "rb");
            if (buffer.File != nullptr) {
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
        reader.OpenMemory(buffer.Contents.c_str(),
                           (unsigned int)buffer.Contents.size());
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

// PlayerDB::Login -- LOGIN_ALREADY_LOGGED_IN when the account is already logged in
// (wcsicmp on the slots' AccountName), else LoadUserData.
// Retail: 0x06d532f0
unsigned char PlayerDB::Login(const LoginInfo& info, unsigned int sessionID) {
    const wchar_t* loginName = info.AccountName;
    if (!m_PlayerArray) return LOGIN_NO_ACCOUNT;

    PlayerData* current = TraverseActive(nullptr);
    while (current != nullptr) {
        if (_wcsicmp(current->AccountName, loginName) == 0) {
            return LOGIN_ALREADY_LOGGED_IN;
        }
        current = TraverseActive(current);
    }

    // Not already logged in — proceed with LoadUserData
    return LoadUserData(info, sessionID);
}

// Retail: 0x06d53360
PlayerData* PlayerDB::TraverseActive(PlayerData* current) const {
    if (!m_PlayerArray) return nullptr;
    // Walks to m_PlayerArrayEnd, the end pointer Init stores, not to a bound
    // recomputed from m_MaxPlayers.
    PlayerData* start = (current == nullptr) ? m_PlayerArray : current + 1;
    for (PlayerData* slot = start; slot < m_PlayerArrayEnd; ++slot) {
        if (slot->ClientID != 0) return slot;
    }
    return nullptr;
}

// PlayerDB::LoadUserData -- the account directory is the hashed name in MP
// (Server_AccountDirName), the plain name in SP. A missing directory is created when the
// login asks for it. Outside single player the "name" file is XOR-decoded with the constant
// key and must match the login name. The slot is indexed raw.
// Retail: 0x06d533a0
unsigned char PlayerDB::LoadUserData(const LoginInfo& info, unsigned int sessionID) {
    char dirName[260];
    char accountDir[260];
    if (IsMPServer()) {
        Server_AccountDirName(dirName, info.AccountName);
        _makepath(accountDir, nullptr, Server_GetAccountsRoot(), dirName, nullptr);
    } else {
        wcstombs(dirName, info.AccountName, 0x104);
        _makepath(accountDir, nullptr, Server_GetAccountsRoot(), dirName, nullptr);
    }

    if (_access(accountDir, 6) != 0) {
        // Only the low BYTE is tested, as in the original.
        if ((unsigned char)info.CreateFlag == 0)
            return LOGIN_NO_ACCOUNT;
        if (CreateAccount(info) != 0)
            return LOGIN_NO_ACCOUNT;
    }

    if (!SinglePlayer()) {
        char namePath[260];
        _makepath(namePath, nullptr, accountDir, "name", nullptr);
        FILE* nameFile = fopen(namePath, "rb");
        if (nameFile == nullptr)
            return LOGIN_NO_ACCOUNT;
        unsigned short encoded[0x400];
        size_t const charsRead = fread(encoded, 2, 0x400, nameFile);
        fclose(nameFile);
        unsigned short const xorKey = AccountNameFileXorKey();
        unsigned short decoded[0x400];
        for (size_t i = 0; i < charsRead; ++i)
            decoded[i] = (unsigned short)(encoded[i] ^ xorKey);
        if (charsRead != wcslen(info.AccountName))
            return LOGIN_NO_ACCOUNT;
        if (memcmp(info.AccountName, decoded, charsRead * sizeof(decoded[0])) != 0)
            return LOGIN_NO_ACCOUNT;
    }

    return m_PlayerArray[sessionID - 1].LoginAccount(accountDir, info,
                                                      sessionID);
}

// PlayerDB::CreateRestartFile builds <accountDir>\Restart.fl through the ini writer
// (CSaveGameWriter) from <exe dir>\NewPlayer.fl (FLS1-encoded or plain; FLSG fails)
// followed by the initial_world file, copied in 0x200-byte blocks; then the FLS1 rewrite.
// The template text is passed to fprintf AS THE FORMAT, as in the original. A missing
// world file still rewrites, then removes Restart.fl and fails.

// Helpers local to this file.
namespace
{
    // The FDUMP flags word ((Category << 4) with the level in the low
    // nibble).
    // Retail: 0x06d53b60
    int PlayerDB_MakeDumpFlags(int category, unsigned int level) {
        unsigned int const high = (unsigned int)category << 4;
        return (int)(((high ^ level) & 0xf) ^ high);
    }
} // namespace

// Retail: 0x06d536d0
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
    templateObject.File = fopen(templatePath, "rt");
    if (templateObject.File != nullptr) {
        // The original reads into an uninitialised dword; zero here only so that a file
        // shorter than four bytes compares as neither magic.
        unsigned int magic = 0;
        fread(&magic, 1, 4, templateObject.File);
        if (magic == 0x31534c46) {                                         // "FLS1"
            templateObject.CloseFile();
            templateObject.File = fopen(templatePath, "rb");
            if (templateObject.File != nullptr) {
                templateObject.ReadTail(4);
                templateObject.Encode();
            }
        } else if (magic == 0x47534c46) {                                  // "FLSG"
            goto TemplateFailed;
        } else {
            templateObject.ReadTail(0);
        }
    }
    if (templateObject.File == nullptr)
        goto TemplateFailed;

    {
        fprintf(save.File, templateObject.Contents.c_str());
        if (templateObject.File != nullptr) {
            fclose(templateObject.File);
            templateObject.File = nullptr;
        }

        // The original builds the world path in place; the data directory gets its own
        // buffer here so the result does not depend on _makepath's handling of overlapping
        // output.
        char dataPath[0x104];
        DALib::g_DataFileSystem->GetFileSysPath(dataPath, 0x104);
        extern char g_InitialWorldPath[260];
        char worldPath[0x104];
        _makepath(worldPath, nullptr, dataPath, g_InitialWorldPath, nullptr);

        FILE* world = fopen(worldPath, "rt");
        if (world != nullptr) {
            char block[0x200];
            size_t got;
            do {
                got = fread(block, 1, 0x200, world);
                if (got != 0)
                    fwrite(block, 1, got, save.File);
            } while (got >= 0x200);
            fclose(world);
            result = true;
            if (save.File != nullptr) {
                save.ReadBackAndEncode();
                save.CloseFile();
                save.RewriteEncoded();
            }
            return result;
        }

        // This severity is a literal in the original; the other two use
        // PlayerDB_MakeDumpFlags.
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: Failed to open '%s' for reading.\n",
              sourceFile, 0x155e, worldPath);
        if (save.File != nullptr) {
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
    save.Close();
    remove(restartPath);
    return result;
}

// PlayerDB::CreateAccount(LoginInfo) -- SP: build the directory and Restart.fl. MP:
// refused unless new players are allowed (m_AllowNewPlayers), else CreateAccount(name).
// Retail: 0x06d53d50
int PlayerDB::CreateAccount(const LoginInfo& info) {
    int result = -1;
    char dirName[260];
    char accountDir[260];
    if (IsMPServer()) {
        Server_AccountDirName(dirName, info.AccountName);
        _makepath(accountDir, nullptr, Server_GetAccountsRoot(), dirName, nullptr);
    } else {
        wcstombs(dirName, info.AccountName, 0x104);
        _makepath(accountDir, nullptr, Server_GetAccountsRoot(), dirName, nullptr);
    }

    if (SinglePlayer()) {
        if (_access(accountDir, 6) != 0)
            BuildDirectory(accountDir);
        if (!CreateRestartFile(accountDir))
            return result;
        return 0;
    }

    // FLServer's "Allow New Players" gates account creation.
    if (!m_AllowNewPlayers)
        return result;
    CaseInsensitiveWString name(info.AccountName, wcslen(info.AccountName));
    if (CreateAccount(name))
        result = 0;
    return result;
}

// PlayerDB::CreateNewCharacter -- the character id is the HASH of the lower-cased name plus
// ".fl", the spelling every lookup path expects. An id already taken fails. A full account
// (5 characters) returns TRUE without creating anything, as in the original. The save file
// is written FIRST (PlayerData::CreateNewCharacter); its result gates the registration and
// is returned.
// Retail: 0x06d53fd0
bool PlayerDB::CreateNewCharacter(const CreateCharacterInfo& info, unsigned int sessionID) {
    std::string hashedID = ComputeHashedCharacterID(std::wstring(info.Name));
    char fileName[260];
    _makepath(fileName, nullptr, nullptr, hashedID.c_str(), "fl");

    char lowerFileName[260];
    strcpy_s(lowerFileName, sizeof(lowerFileName), fileName);
    _strlwr(lowerFileName);

    CaseInsensitiveString charKey(lowerFileName);
    std::map<CaseInsensitiveString, CAccount*>::iterator existingIt =
        m_CharacterIDMap.find(charKey);

    if (existingIt != m_CharacterIDMap.end()) {
        return false;
    }

    // The slot is indexed directly; no null test on the account.
    PlayerData* player = &m_PlayerArray[sessionID - 1];
    CAccount* account = player->Account;

    if (account->Characters.size() >= 5) {
        return true;
    }

    if (!player->CreateNewCharacter(info)) {
        return false;
    }

    // The NAME, onto the account's list.
    account->Characters.push_back(std::move(CaseInsensitiveWString(info.Name)));

    m_CharacterIDMap[charKey] = account;

    return true;
}

// PlayerDB::Cleanup -- leave the system, leave the base, SYSTEM_EXIT, cancel any trade with
// reason 4. The original ignores `this` and indexes g_Players (the same object). Not a
// wrapper around Logout(), which starts with the same steps and then does much more.
// Retail: 0x06d54340
void PlayerDB::Cleanup(unsigned int sessionID) {
    if (sessionID == 0 || sessionID > m_MaxPlayers || !m_PlayerArray) return;

    PlayerData& slot = m_PlayerArray[sessionID - 1];

    PlayerDB_LeaveSystem(slot, sessionID);
    PlayerDB_LeaveBase(slot, sessionID);

    // Vestigial, as in the original: leaving the system has already zeroed SystemID, so
    // this guard cannot pass in a normal teardown.
    unsigned int systemField = slot.SystemID;
    if ((systemField & FLIDMaker::ID_VALUE_MASK) != 0) {
        pub::Controller::SystemExitMessage payload = { systemField, 0, sessionID };
        Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_EXIT, &payload);
    }

    if (slot.TradeOffer != nullptr) {
        GetServerInterface()->TerminateTrade(sessionID, 4);
    }
}

// Retail: 0x06d543c0
void PlayerDB::Logout(unsigned int sessionID) {
    if (sessionID == 0 || sessionID > m_MaxPlayers || !m_PlayerArray) return;
    PlayerData& slot = m_PlayerArray[sessionID - 1];

    // (1) MP only: the save-game writer (PlayerData::AutoSave, CharacterFile.cpp) --
    //     flush this session's character to disk before tearing the slot down. Its own
    //     gates decide whether anything is written.
    if (!SinglePlayer()) {
        slot.AutoSave();
    }

    // (2) The same two teardown steps Cleanup() runs, in the same order.
    PlayerDB_LeaveSystem(slot, sessionID);
    PlayerDB_LeaveBase(slot, sessionID);

    // (3) SYSTEM_EXIT, vestigial as in Cleanup.
    unsigned int systemField = slot.SystemID;
    if ((systemField & FLIDMaker::ID_VALUE_MASK) != 0) {
        pub::Controller::SystemExitMessage payload = { systemField, 0, sessionID };
        Server_ControllerDispatch(0, pub::Controller::Message::SYSTEM_EXIT, &payload);
    }

    // (4)
    if (slot.TradeOffer != nullptr) {
        GetServerInterface()->TerminateTrade(sessionID, 4);
    }

    // (5) The logout event, a ONE-dword payload.
    unsigned int logoutPayload = sessionID;
    Server_ControllerDispatch(0, pub::Controller::Message::PLAYER_LOGOUT, &logoutPayload);

    // (6)
    ++g_ServerStats.LogoutCount;

    // (7) Tell the player's group, if any.
    if (slot.Group != nullptr) {
        slot.Group->HandleClientLogout(sessionID);
    }

    // (8) Every OTHER occupied session drops this player from its player list
    //     (FLPACKET_SERVER_PLAYERLIST), when this session actually picked a character.
    if ((!IsMPServer() || slot.SelectedCharacter.IsValid())
        && m_MaxPlayers != 0) {
        for (unsigned int other = 1; other <= m_MaxPlayers; ++other) {
            if (other == sessionID) continue;
            if (m_PlayerArray[other - 1].ClientID == 0) continue;
            g_ClientInterface->SendServerPlayerListRemove(other, sessionID);
        }
    }

    // (9) On an MP server, log the logout. The second field is the account DIRECTORY PATH
    //     (CAccount::DirectoryPath, filled at login by PlayerData::LoginAccount).
    CaseInsensitiveWString logoutName(slot.AccountName);
    CAccount* account = FindAccountFromName(logoutName);
    if (account != nullptr && !SinglePlayer()) {
        g_Fdump(FDUMP_NOTICE, "LOG: Logout on account %S (\"%s\")\n",
              slot.AccountName, account->DirectoryPath.c_str());
    }

    // (10) The slot teardown; clearing ClientID is what frees the slot for reuse.
    slot.Teardown();
}

// Retail: 0x06d54600
void PlayerDB::LogoutAll() {
    if (!m_PlayerArray) return;

    PlayerData* current = nullptr;
    while (true) {
        current = TraverseActive(current);
        if (current == nullptr) break;

        // The session id is the slot's ClientID.
        unsigned int sessionID = current->ClientID;
        if (sessionID != 0) {
            Logout(sessionID);
        }
    }
}

// On an MP server a session that has not selected a character has no active name. The
// name is PlayerData::GetCharacterName's: resolved through the reputation vibe, aliasing
// the vibe's own buffer (or the static fallback).
// Retail: 0x06d54640
const wchar_t* PlayerDB::GetActiveCharacterName(unsigned int sessionID) const {
    if (sessionID == 0 || sessionID > m_MaxPlayers || !m_PlayerArray) return nullptr;
    const PlayerData& slot = m_PlayerArray[sessionID - 1];
    if (slot.ClientID == 0) return nullptr;
    if (IsMPServer() && !slot.SelectedCharacter.IsValid()) return nullptr;
    return slot.GetCharacterName();
}

// Retail: 0x06d546b0
unsigned int PlayerDB::CountPlayersInSystem(int systemID) {
    unsigned int count = 0;
    if (!m_PlayerArray) return 0;
    for (unsigned int index = 0; index < m_MaxPlayers; ++index) {
        const PlayerData& slot = m_PlayerArray[index];
        if (slot.ClientID != 0 && (int)slot.SystemID == systemID) {
            count++;
        }
    }
    return count;
}

// PlayerDB::SetMOTD -- stores the MOTD, then sends it to every connected slot.
// Retail: 0x06d546e0
void PlayerDB::SetMOTD(std::wstring& message) {
    m_Motd = message;

    extern IClient* g_ClientInterface;

    for (unsigned int index = 1; index <= m_MaxPlayers; ++index) {
        if (m_PlayerArray[index - 1].ClientID != 0) {
            g_ClientInterface->SendServerMiscObjUpdateMotd(index, message);
        }
    }
}

// Retail: 0x06d54840
unsigned int PlayerDB::GetGroupID(unsigned int playerID) {
    if (!IsValid(playerID)) return 0;
    CPlayerGroup* groupPtr = m_PlayerArray[playerID - 1].Group;
    if (groupPtr != nullptr) {
        CPlayerGroup* group = groupPtr;
        return group->GetID();
    }
    return 0;
}

// Retail: 0x06d54890
void PlayerDB::SendGroupID(unsigned int playerID, unsigned int groupID) {
    // To every valid player.
    extern IClient* g_ClientInterface;

    unsigned int maxPlayers = PlayerDB_GetMaxPlayers();
    if (maxPlayers == 0) return;

    for (unsigned int i = 1; i <= maxPlayers; i++) {
        if (!IsValid(i)) continue;
        g_ClientInterface->SendServerMiscObjUpdatePlayerGroup(i, playerID, groupID);
    }
}

// Retail: 0x06d54900
void PlayerDB::SendSystemID(unsigned int playerID, unsigned int systemID) {
    // To every valid player.
    extern IClient* g_ClientInterface;

    unsigned int maxPlayers = PlayerDB_GetMaxPlayers();
    if (maxPlayers == 0) return;

    for (unsigned int i = 1; i <= maxPlayers; i++) {
        if (!IsValid(i)) continue;
        g_ClientInterface->SendServerMiscObjUpdateSystem(i, playerID, systemID);
    }
}

// g_Players -- the only player table. The ctor only nulls pointers and default-constructs
// containers, and nothing touches the table before IServerImpl::Startup calls
// g_Players.Init().
SERVER_API PlayerDB g_Players;
