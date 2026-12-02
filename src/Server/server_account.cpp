// The exported CAccount class (account folder, forced logout, character names) and the
// PlayerDB lookup helpers.
//
// Retail: Server.dll, classes CAccount and PlayerDB.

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

#pragma comment(lib, "winmm.lib")

// Forward declaration for IClient (defined in rpc_iclient.h)
class IClient;

// The three lookup helpers the rest of Server.dll calls. Retail has no equivalents -- its
// call sites inline the `[.data:Players]` walk -- so they keep port-native names.
// PlayerDB_GetPlayer is null for an out-of-range session AND for a slot that is not logged
// in (PlayerDB::is_valid, 0x06ce1a00: m_ClientID != 0).
PlayerSlot* __cdecl PlayerDB_GetPlayer(unsigned int sessionID) {
    if (!g_Players.IsValid(sessionID)) {
        return nullptr;
    }
    return &g_Players[sessionID];
}

unsigned int __cdecl PlayerDB_GetMaxPlayers() {
    return g_Players.GetMaxPlayerCount();
}

// PlayerDB::PlayerDB(const PlayerDB&) -- retail RVA 0x1AE0, ordinal 14; exported but never
// called inside Server.dll. A SHALLOW copy of the slot array; the CPlayerAccount's hash
// pointers are shared (its own copy ctor does that); MOTD and both containers deep-copied.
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

// PlayerDB::operator= -- retail RVA 0x1C50, ordinal 31; exported but never called
// internally. Retail does NOT free the existing slot array; it overwrites the pointers,
// then assigns the rest under a self-assignment check.
PlayerDB& PlayerDB::operator=(const PlayerDB& other) {
    m_PlayerArray = other.m_PlayerArray;
    m_MaxPlayers = other.m_MaxPlayers;
    m_ServerID = other.m_ServerID;
    m_AllowNewPlayers = other.m_AllowNewPlayers;
    m_PlayerArrayEnd = other.m_PlayerArrayEnd;
    if (this != &other) {
        // Copies the two hash pointers, never the vptr.
        m_ServerAccount = other.m_ServerAccount;
        m_Motd = other.m_Motd;
        m_CharacterIDMap = other.m_CharacterIDMap;
        m_AccountNameMap = other.m_AccountNameMap;
    }
    return *this;
}

// FUN_06d18880 -- the UNDOCK: BaseDB::ExitLocation / UnloadBase, then m_CurrentBase and
// m_CurrentLocation zeroed on both paths.
void PlayerDB_LeaveBase(PlayerData& slot, unsigned int sessionID) {
    if ((slot.GetCurrentBase() & 0x3fffffff) != 0) {
        if ((slot.GetCurrentLocation() & 0x3fffffff) != 0) {
            GetBaseDB()->ExitLocation(sessionID, slot.GetCurrentLocation());
        }
        GetBaseDB()->UnloadBase(sessionID, slot.GetCurrentBase());
    }
    slot.SetCurrentBase(0);
    slot.SetCurrentLocation(0);
    // Retail does NOT touch +0x3F4 (m_EnteredBaseID) here.
}

unsigned int PlayerDB::GetMaxPlayerCount() {
    return m_MaxPlayers;
}

unsigned int PlayerDB::GetServerID() {
    return m_ServerID;
}

// PlayerDB::GetServerSig -- retail RVA 0x1AC0, ordinal 264: the signature-hash string of the
// CPlayerAccount at this+0x10.
const char* PlayerDB::GetServerSig() {
    return m_ServerAccount.GetAccountNameSigChar();
}

bool PlayerDB::IsValid(const unsigned int& id) {
    // Retail (0x06ce1a00) has no test on the array pointer itself.
    if (id == 0 || id - 1 >= m_MaxPlayers) return false;
    // The client-id field doubles as the slot-occupied flag.
    return m_PlayerArray[id - 1].GetClientID() != 0;
}

// PlayerDB::is_valid_ship_owner -- retail RVA 0x1A40, ordinal 496: the FIRST argument is
// the player id, the SECOND the ship flid.
bool PlayerDB::IsValidShipOwner(const unsigned int& playerID, const unsigned int& shipFlid) {
    if (!IsValid(playerID)) return false;
    return m_PlayerArray[playerID - 1].GetShipObjectID() == shipFlid;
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

// ===========================================================================
// CAccount class implementation
// ===========================================================================

// CAccount::CAccount -- retail .text:06d567d0, ordinal 4.
CAccount::CAccount()
    : m_Name()
    , m_DirectoryPath()
    , m_Characters()
    , m_Locked(false)
    , m_NotBanned(true)
    , m_Admin(false)
    , m_ClientID(0) {
}

// Retail .text:06ce1620: member-wise copy in declaration order.
CAccount::CAccount(const CAccount& other)
    : m_Name(other.m_Name)
    , m_DirectoryPath(other.m_DirectoryPath)
    , m_Characters(other.m_Characters)
    , m_Locked(other.m_Locked)
    , m_NotBanned(other.m_NotBanned)
    , m_Admin(other.m_Admin)
    , m_ClientID(other.m_ClientID) {
}

CAccount::~CAccount() {
}

// Retail .text:06ce1740. No whole-object `this != &Other` test: each member's own
// assignment handles aliasing, then the scalars are copied unconditionally.
CAccount& CAccount::operator=(const CAccount& other) {
    m_Name = other.m_Name;
    m_DirectoryPath = other.m_DirectoryPath;
    m_Characters = other.m_Characters;
    m_Locked = other.m_Locked;
    m_NotBanned = other.m_NotBanned;
    m_Admin = other.m_Admin;
    m_ClientID = other.m_ClientID;
    return *this;
}

// CAccount::InitFromFolder -- retail .text:06d56940 (thiscall): the name from the XOR-coded
// "name" file (constant key), then the "banned" / "admin" marker files; an absent marker
// leaves the ctor value. Retail does not store the folder: +0x14 is written only at login
// (FUN_06d48e80).
void CAccount::InitFromFolder(const char* folderPath) {
    char path[260];
    _makepath(path, nullptr, folderPath, "name", nullptr);
    FILE* file = fopen(path, "rb");
    if (file != nullptr) {
        unsigned short raw[0x400];
        wchar_t decoded[0x400 + 1];
        size_t const count = fread(raw, 2, 0x400, file);
        // Deviation: retail's decoded buffer sits directly below the raw one, so a full
        // 0x400-char read puts this terminator on raw[0]; the spare slot here avoids that
        // overrun.
        decoded[count] = L'\0';
        fclose(file);
        unsigned short const xorKey = AccountNameFileXorKey();
        for (size_t i = 0; i < count; ++i)
            decoded[i] = (wchar_t)(raw[i] ^ xorKey);
        m_Name.assign(decoded, wcslen(decoded));
    }

    _makepath(path, nullptr, folderPath, "banned", nullptr);
    file = fopen(path, "rb");
    if (file != nullptr) {
        m_NotBanned = false;
        fclose(file);
    }

    _makepath(path, nullptr, folderPath, "admin", nullptr);
    file = fopen(path, "rb");
    if (file != nullptr) {
        m_Admin = true;
        fclose(file);
    }
}

// CAccount::ForceLogout -- retail .text:06d56dd0, ordinal 134: IClient slot 17 with no null
// test on the interface; the stored id is not cleared.
void CAccount::ForceLogout() {
    if (m_ClientID == 0) {
        return;
    }
    extern IClient* g_ClientInterface;
    g_ClientInterface->DisconnectClient(m_ClientID);
}

// CAccount::AppendCharacterNames -- retail .text:06ce1050, ordinal 60: empty (ICF-folded).
void CAccount::AppendCharacterNames(std::list<CiWString>& names) {
    (void)names;
}

// CAccount::DeleteCharacterFromID -- retail .text:06d56bd0 (thiscall). The first list entry
// whose "<hash>.fl" matches CharId (ci_char_traits compare) has its save file unlinked
// and is erased.
void CAccount::DeleteCharacterFromID(CiString& charID) {
    std::list<CiWString>::iterator it = m_Characters.begin();
    for (; it != m_Characters.end(); ++it) {
        char hash[260];
        char fileName[260];
        // Retail's dir argument is FileName itself with its first byte zeroed, i.e. empty.
        Server_AccountDirName(hash, it->c_str());
        _makepath(fileName, nullptr, "", hash, "fl");
        _strlwr(hash);
        if (charID.compare(0, charID.size(), fileName, strlen(fileName)) != 0)
            continue;

        char dirName[260];
        if (IsMPServer())
            Server_AccountDirName(dirName, m_Name.c_str());
        else
            wcstombs(dirName, m_Name.c_str(), 0x104);
        char accountPath[260];
        _makepath(accountPath, nullptr, Server_GetAccountsRoot(), dirName, nullptr);
        Server_AccountDirName(hash, it->c_str());
        // Retail writes this into the same buffer it passes as dir; a second buffer gives
        // the same string without relying on _makepath's overlap behaviour.
        char filePath[260];
        _makepath(filePath, nullptr, accountPath, hash, "fl");
        _strlwr(hash);
        _unlink(filePath);
        m_Characters.erase(it);
        return;
    }
}
