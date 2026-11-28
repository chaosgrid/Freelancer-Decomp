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

#pragma comment(lib, "winmm.lib")

// Forward declaration for IClient (defined in rpc_iclient.h)
class IClient;

// The three lookup helpers the rest of Server.dll calls. Retail has no equivalents -- its
// call sites inline the `[.data:Players]` walk -- so they keep port-native names.
// PlayerDB_GetPlayer is null for an out-of-range session AND for a slot that is not logged
// in (PlayerDB::is_valid, 0x06ce1a00: client_id != 0).
PlayerSlot* __cdecl PlayerDB_GetPlayer(unsigned int session_id) {
    if (!Players.is_valid(session_id)) {
        return nullptr;
    }
    return &Players[session_id];
}

unsigned int __cdecl PlayerDB_GetMaxPlayers() {
    return Players.GetMaxPlayerCount();
}

bool __cdecl PlayerDB_AllowsNewPlayers() {
    return Players.m_bAllowNewPlayers;   // friend of PlayerDB; [Players + 0x0c]
}

// PlayerDB::PlayerDB(const PlayerDB&) -- retail RVA 0x1AE0, ordinal 14; exported but never
// called inside Server.dll. A SHALLOW copy of the slot array; the CPlayerAccount's hash
// pointers are shared (its own copy ctor does that); MOTD and both containers deep-copied.
PlayerDB::PlayerDB(const PlayerDB& Other)
    : m_ServerAccount(Other.m_ServerAccount) {
    m_PlayerArray = Other.m_PlayerArray;
    m_MaxPlayers = Other.m_MaxPlayers;
    m_ServerID = Other.m_ServerID;
    m_bAllowNewPlayers = Other.m_bAllowNewPlayers;
    m_PlayerArrayEnd = Other.m_PlayerArrayEnd;
    m_MOTD = Other.m_MOTD;
    m_CharacterIDMap = Other.m_CharacterIDMap;
    m_AccountNameMap = Other.m_AccountNameMap;
}

// PlayerDB::operator= -- retail RVA 0x1C50, ordinal 31; exported but never called
// internally. Retail does NOT free the existing slot array; it overwrites the pointers,
// then assigns the rest under a self-assignment check.
PlayerDB& PlayerDB::operator=(const PlayerDB& Other) {
    m_PlayerArray = Other.m_PlayerArray;
    m_MaxPlayers = Other.m_MaxPlayers;
    m_ServerID = Other.m_ServerID;
    m_bAllowNewPlayers = Other.m_bAllowNewPlayers;
    m_PlayerArrayEnd = Other.m_PlayerArrayEnd;
    if (this != &Other) {
        // Copies the two hash pointers, never the vptr.
        m_ServerAccount = Other.m_ServerAccount;
        m_MOTD = Other.m_MOTD;
        m_CharacterIDMap = Other.m_CharacterIDMap;
        m_AccountNameMap = Other.m_AccountNameMap;
    }
    return *this;
}

// FUN_06d18880 -- the UNDOCK: BaseDB::exit_location / unload_base, then current_base and
// current_location zeroed on both paths.
void PlayerDB_LeaveBase(PlayerData& Slot, unsigned int SessionId) {
    if ((Slot.current_base & 0x3fffffff) != 0) {
        if ((Slot.current_location & 0x3fffffff) != 0) {
            GetBaseDB()->exit_location(SessionId, Slot.current_location);
        }
        GetBaseDB()->unload_base(SessionId, Slot.current_base);
    }
    Slot.current_base = 0;
    Slot.current_location = 0;
    // Retail does NOT touch +0x3F4 (entered_base_id) here.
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

bool PlayerDB::is_valid(const unsigned int& Id) {
    // Retail (0x06ce1a00) has no test on the array pointer itself.
    if (Id == 0 || Id - 1 >= m_MaxPlayers) return false;
    // The client-id field doubles as the slot-occupied flag.
    return m_PlayerArray[Id - 1].client_id != 0;
}

// PlayerDB::is_valid_ship_owner -- retail RVA 0x1A40, ordinal 496: the FIRST argument is
// the player id, the SECOND the ship flid.
bool PlayerDB::is_valid_ship_owner(const unsigned int& PlayerId, const unsigned int& ShipFlid) {
    if (!is_valid(PlayerId)) return false;
    return m_PlayerArray[PlayerId - 1].ship_object_id == ShipFlid;
}

PlayerData& PlayerDB::operator[](const unsigned int& Id) {
    return m_PlayerArray[Id - 1];
}

unsigned int PlayerDB::to_index(unsigned int SessionId) {
    return (SessionId > 0) ? SessionId - 1 : 0;
}

std::wstring& PlayerDB::GetMOTD() {
    return m_MOTD;
}

// ===========================================================================
// CAccount class implementation
// ===========================================================================

// CAccount::CAccount -- retail .text:06d567d0, ordinal 4.
CAccount::CAccount()
    : m_Name()
    , m_DirectoryPath()
    , m_Characters()
    , m_bLocked(false)
    , m_bNotBanned(true)
    , m_bAdmin(false)
    , m_ClientID(0) {
}

// Retail .text:06ce1620: member-wise copy in declaration order.
CAccount::CAccount(const CAccount& Other)
    : m_Name(Other.m_Name)
    , m_DirectoryPath(Other.m_DirectoryPath)
    , m_Characters(Other.m_Characters)
    , m_bLocked(Other.m_bLocked)
    , m_bNotBanned(Other.m_bNotBanned)
    , m_bAdmin(Other.m_bAdmin)
    , m_ClientID(Other.m_ClientID) {
}

CAccount::~CAccount() {
}

// Retail .text:06ce1740. No whole-object `this != &Other` test: each member's own
// assignment handles aliasing, then the scalars are copied unconditionally.
CAccount& CAccount::operator=(const CAccount& Other) {
    m_Name = Other.m_Name;
    m_DirectoryPath = Other.m_DirectoryPath;
    m_Characters = Other.m_Characters;
    m_bLocked = Other.m_bLocked;
    m_bNotBanned = Other.m_bNotBanned;
    m_bAdmin = Other.m_bAdmin;
    m_ClientID = Other.m_ClientID;
    return *this;
}

// CAccount::InitFromFolder -- retail .text:06d56940 (thiscall): the name from the XOR-coded
// "name" file (constant key), then the "banned" / "admin" marker files; an absent marker
// leaves the ctor value. Retail does not store the folder: +0x14 is written only at login
// (FUN_06d48e80).
void CAccount::InitFromFolder(const char* FolderPath) {
    char Path[260];
    _makepath(Path, nullptr, FolderPath, "name", nullptr);
    FILE* File = fopen(Path, "rb");
    if (File != nullptr) {
        unsigned short Raw[0x400];
        wchar_t Decoded[0x400 + 1];
        size_t const Count = fread(Raw, 2, 0x400, File);
        // Deviation: retail's decoded buffer sits directly below the raw one, so a full
        // 0x400-char read puts this terminator on raw[0]; the spare slot here avoids that
        // overrun.
        Decoded[Count] = L'\0';
        fclose(File);
        unsigned short const XorKey = AccountNameFileXorKey();
        for (size_t I = 0; I < Count; ++I)
            Decoded[I] = static_cast<wchar_t>(Raw[I] ^ XorKey);
        m_Name.assign(Decoded, wcslen(Decoded));
    }

    _makepath(Path, nullptr, FolderPath, "banned", nullptr);
    File = fopen(Path, "rb");
    if (File != nullptr) {
        m_bNotBanned = false;
        fclose(File);
    }

    _makepath(Path, nullptr, FolderPath, "admin", nullptr);
    File = fopen(Path, "rb");
    if (File != nullptr) {
        m_bAdmin = true;
        fclose(File);
    }
}

// CAccount::ForceLogout -- retail .text:06d56dd0, ordinal 134: IClient slot 17 with no null
// test on the interface; the stored id is not cleared.
void CAccount::ForceLogout() {
    if (m_ClientID == 0) {
        return;
    }
    extern IClient* g_pClientInterface;
    g_pClientInterface->DisconnectClient(m_ClientID);
}

// CAccount::AppendCharacterNames -- retail .text:06ce1050, ordinal 60: empty (ICF-folded).
void CAccount::AppendCharacterNames(std::list<CiWString>& Names) {
    (void)Names;
}

// CAccount::DeleteCharacterFromID -- retail .text:06d56bd0 (thiscall). The first list entry
// whose "<hash>.fl" matches CharId (ci_char_traits compare) has its save file unlinked
// and is erased.
void CAccount::DeleteCharacterFromID(CiString& CharId) {
    std::list<CiWString>::iterator It = m_Characters.begin();
    for (; It != m_Characters.end(); ++It) {
        char Hash[260];
        char FileName[260];
        // Retail's dir argument is FileName itself with its first byte zeroed, i.e. empty.
        Server_AccountDirName(Hash, It->c_str());
        _makepath(FileName, nullptr, "", Hash, "fl");
        _strlwr(Hash);
        if (CharId.compare(0, CharId.size(), FileName, strlen(FileName)) != 0)
            continue;

        char DirName[260];
        if (IsMPServer())
            Server_AccountDirName(DirName, m_Name.c_str());
        else
            wcstombs(DirName, m_Name.c_str(), 0x104);
        char AccountPath[260];
        _makepath(AccountPath, nullptr, Server_GetAccountsRoot(), DirName, nullptr);
        Server_AccountDirName(Hash, It->c_str());
        // Retail writes this into the same buffer it passes as dir; a second buffer gives
        // the same string without relying on _makepath's overlap behaviour.
        char FilePath[260];
        _makepath(FilePath, nullptr, AccountPath, Hash, "fl");
        _strlwr(Hash);
        _unlink(FilePath);
        m_Characters.erase(It);
        return;
    }
}
