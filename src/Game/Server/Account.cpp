// The exported CAccount class: the account folder, forced logout and character names.
//
// Retail: Server.dll, class CAccount.

#include "Server/Pub.h"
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
#include "DALib/MD5Hash.h"      // MD5HASH_API: Server.dll exports the class's implicit members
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

// Retail: 0x06d567d0
CAccount::CAccount()
    : Name()
    , DirectoryPath()
    , Characters()
    , Locked(false)
    , NotBanned(true)
    , Admin(false)
    , ClientID(0) {
}

// Member-wise copy in declaration order.
// Retail: 0x06ce1620
CAccount::CAccount(const CAccount& other)
    : Name(other.Name)
    , DirectoryPath(other.DirectoryPath)
    , Characters(other.Characters)
    , Locked(other.Locked)
    , NotBanned(other.NotBanned)
    , Admin(other.Admin)
    , ClientID(other.ClientID) {
}

// Retail: 0x06d56860
CAccount::~CAccount() {
}

// No whole-object `this != &other` test: each member's own
// assignment handles aliasing, then the scalars are copied unconditionally.
// Retail: 0x06ce1740
CAccount& CAccount::operator=(const CAccount& other) {
    Name = other.Name;
    DirectoryPath = other.DirectoryPath;
    Characters = other.Characters;
    Locked = other.Locked;
    NotBanned = other.NotBanned;
    Admin = other.Admin;
    ClientID = other.ClientID;
    return *this;
}

// Reads the name from the XOR-coded "name" file (constant key), then the "banned" and
// "admin" marker files; an absent marker leaves the constructor's value. The folder is not
// stored: DirectoryPath is written only at login (PlayerData::LoginAccount).
// Retail: 0x06d56940
void CAccount::InitFromFolder(const char* folderPath) {
    char path[260];
    _makepath(path, nullptr, folderPath, "name", nullptr);
    FILE* file = fopen(path, "rb");
    if (file != nullptr) {
        unsigned short raw[0x400];
        wchar_t decoded[0x400 + 1];
        size_t const count = fread(raw, 2, 0x400, file);
        // In the original the decoded buffer sits directly below the raw one, so a full
        // 0x400-character read puts this terminator on raw[0]; the spare slot here avoids
        // that overrun.
        decoded[count] = L'\0';
        fclose(file);
        unsigned short const xorKey = AccountNameFileXorKey();
        for (size_t i = 0; i < count; ++i)
            decoded[i] = (wchar_t)(raw[i] ^ xorKey);
        Name.assign(decoded, wcslen(decoded));
    }

    _makepath(path, nullptr, folderPath, "banned", nullptr);
    file = fopen(path, "rb");
    if (file != nullptr) {
        NotBanned = false;
        fclose(file);
    }

    _makepath(path, nullptr, folderPath, "admin", nullptr);
    file = fopen(path, "rb");
    if (file != nullptr) {
        Admin = true;
        fclose(file);
    }
}

// Disconnects the logged-in client, with no null test on the client interface; the stored
// id is not cleared.
// Retail: 0x06d56dd0
void CAccount::ForceLogout() {
    if (ClientID == 0) {
        return;
    }
    extern IClient* g_ClientInterface;
    g_ClientInterface->DisconnectClient(ClientID);
}

// Does nothing.
// Retail: 0x06ce1050
void CAccount::AppendCharacterNames(std::list<CaseInsensitiveWString>& names) {
    (void)names;
}

// The first list entry whose "<hash>.fl" matches charID (case-insensitive compare) has its
// save file unlinked and is erased.
// Retail: 0x06d56bd0
void CAccount::DeleteCharacterFromID(CaseInsensitiveString& charID) {
    std::list<CaseInsensitiveWString>::iterator it = Characters.begin();
    for (; it != Characters.end(); ++it) {
        char hash[260];
        char fileName[260];
        // The original's dir argument is the output buffer with its first byte zeroed, i.e.
        // empty.
        Server_AccountDirName(hash, it->c_str());
        _makepath(fileName, nullptr, "", hash, "fl");
        _strlwr(hash);
        if (charID.compare(0, charID.size(), fileName, strlen(fileName)) != 0)
            continue;

        char dirName[260];
        if (IsMPServer())
            Server_AccountDirName(dirName, Name.c_str());
        else
            wcstombs(dirName, Name.c_str(), 0x104);
        char accountPath[260];
        _makepath(accountPath, nullptr, Server_GetAccountsRoot(), dirName, nullptr);
        Server_AccountDirName(hash, it->c_str());
        // The original writes this into the same buffer it passes as dir; a second buffer
        // gives the same string without relying on _makepath's overlap behaviour.
        char filePath[260];
        _makepath(filePath, nullptr, accountPath, hash, "fl");
        _strlwr(hash);
        _unlink(filePath);
        Characters.erase(it);
        return;
    }
}
