// The exported CAccount class: the account folder, forced logout and character names.
//
// Retail: Server.dll, class CAccount.

#include "Server/Pub.h"
#include "Server/PlayerDB.h"
#include "Common/PhySys.h"
#include "Server/PlayerData.h"
#include "SaveGame.h" // Server_AccountDirName / Server_GetAccountsRoot (FUN_06d49f60)
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Server/StarSystem.h"
#include "Space/SrvGameObject.h" // GameObject's +0x154..+0x160 slots (StarSystem::RemovePlayer/unload)
#include "GF/BaseDB.h"
#include "RPC/IClient.h"
#include "RPC/IClientArgs.h" // ServerSetReputationInfo / PayloadServerActivateObject (AddPlayer MP walk)
#include "DALib/MD5Hash.h"      // MD5HASH_API: Server exports its implicit members like retail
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

#pragma comment(lib, "winmm.lib")

// Forward declaration for IClient (defined in IClient.h)
class IClient;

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
void CAccount::AppendCharacterNames(std::list<CaseInsensitiveWString>& names) {
    (void)names;
}

// CAccount::DeleteCharacterFromID -- retail .text:06d56bd0 (thiscall). The first list entry
// whose "<hash>.fl" matches CharId (ci_char_traits compare) has its save file unlinked
// and is erased.
void CAccount::DeleteCharacterFromID(CaseInsensitiveString& charID) {
    std::list<CaseInsensitiveWString>::iterator it = m_Characters.begin();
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
