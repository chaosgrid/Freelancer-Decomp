// Server.dll's account database: CaseInsensitiveCharTraits and CaseInsensitiveString,
// CAccount, PlayerDB and the g_Players singleton.
//
// Separate from Pub.h (which includes it) because FLServer.exe needs these types in MFC
// translation units, where Freelancer's CObject collides with MFC's; this header's include closure
// must stay free of Object.h. PlayerData is in PlayerData.h.
//
// Retail: Server.dll, classes CAccount and PlayerDB.

// Server.dll's account database: CaseInsensitiveCharTraits / CaseInsensitiveWcharTraits,
// CaseInsensitiveString / CaseInsensitiveWString, CAccount, PlayerDB and the g_Players
// singleton. Separate from Pub.h
// (which includes it) because FLServer.exe needs these types in MFC translation units, where
// Freelancer's `class CObject` (Object.h) collides with MFC's CObject. This
// header's include closure must stay free of Object.h.
#pragma once

#include "Exports.h"
#include "IServerTypes.h"
#include "Common/PlayerAccount.h"
#include "PlayerData.h"
#include <cstring>
#include <cwchar>
#include <list>
#include <map>
#include <string>

// ============================================================================
// CaseInsensitiveCharTraits / CaseInsensitiveWcharTraits -- case-insensitive string traits
// ============================================================================
// Every PlayerDB/CAccount export that takes an account or character name uses one of
// these. They are over the real wchar_t, so they do not match the original's ABI, which
// used VC6's `unsigned short` wchar_t. The only member that matters is compare, used by
// basic_string::compare for the two account maps (_wcsnicmp / _strnicmp over the shorter
// length; equal -> shorter is less).
struct CaseInsensitiveCharTraits : public std::char_traits<char>  // retail: ci_char_traits
{
    static int compare(const char* lhs, const char* rhs, size_t count)
    {
        return _strnicmp(lhs, rhs, count);
    }
};

struct CaseInsensitiveWcharTraits : public std::char_traits<wchar_t>  // retail: ci_wchar_traits
{
    static int compare(const wchar_t* lhs, const wchar_t* rhs, size_t count)
    {
        return _wcsnicmp(lhs, rhs, count);
    }
};

// Account and character names.
typedef std::basic_string<wchar_t, CaseInsensitiveWcharTraits> CaseInsensitiveWString;
// "<hash>.fl" character ids.
typedef std::basic_string<char, CaseInsensitiveCharTraits> CaseInsensitiveString;

// ============================================================================
// CAccount
// ============================================================================
// One account directory: its name, directory, character names and the locked, banned and
// admin flags. Server.dll exports exactly these CAccount members: the four special
// members, the vtable, AppendCharacterNames, DeleteCharacterFromID, ForceLogout and
// InitFromFolder. The data is public and PlayerDB.cpp reads it directly.
class SERVER_API CAccount {
public:
    CAccount();
    CAccount(const CAccount& other);
    virtual ~CAccount();
    CAccount& operator=(const CAccount& other);

    // The body is empty.
    void AppendCharacterNames(std::list<CaseInsensitiveWString>& names);
    void DeleteCharacterFromID(CaseInsensitiveString& charID);
    // Returns void.
    void ForceLogout();
    void InitFromFolder(const char* folderPath);

    void SetDirectoryPath(char const* value) { DirectoryPath = value; }

    // Member order follows the original. The constructor sets Locked and Admin to false,
    // NotBanned to true and ClientID to 0. There is no password member.
    // The account name, the same type as the m_AccountNameMap key.
    CaseInsensitiveWString Name;
    // The account's own directory on disk. Written by the internal-login helper
    // PlayerData::LoginAccount and read back by PlayerDB::Logout for its FDUMP line.
    std::string DirectoryPath;
    // The character list. It holds the character NAMES, wide and case-insensitive, not
    // the ".fl" file names -- the element type of AppendCharacterNames' list -- and
    // CAccount::DeleteCharacterFromID hashes EVERY entry back into a "<hash>.fl" through
    // Server_AccountDirName before comparing it with the id it was given.
    std::list<CaseInsensitiveWString> Characters;
    // Set by PlayerDB::LockAccountAccess, cleared by UnlockAccountAccess;
    // PlayerData::LoginAccount refuses a login with LOGIN_ACCOUNT_LOCKED while it is set.
    bool Locked;
    // True = the account may log in. InitFromFolder clears it when a "banned" file exists;
    // PlayerData::LoginAccount returns LOGIN_BANNED when it is clear; GetAccountBanned
    // returns its negation.
    bool NotBanned;
    // InitFromFolder sets it for an "admin" file; GetAccountAdminRights returns it.
    bool Admin;
    // The logged-in client, 0 when none (set by PlayerData::LoginAccount).
    unsigned int ClientID;
};

// ============================================================================
// PlayerData & PlayerDB
// ============================================================================
// PlayerData is defined in PlayerData.h.

class SERVER_API PlayerDB {
public:
    PlayerDB();
    PlayerDB(const PlayerDB& other);
    ~PlayerDB();
    PlayerDB& operator=(const PlayerDB& other);

    void Init(unsigned int maxPlayers, bool allowNewPlayers);  // retail: init
    void Free();  // retail: free
    void Cleanup(unsigned int sessionID);  // retail: cleanup
    unsigned int GetMaxPlayerCount();
    unsigned int GetServerID();
    const char* GetServerSig();
    bool IsValid(const unsigned int& id);  // retail: is_valid
    // The first reference is the player id (range-checked against m_MaxPlayers
    // and the slot's client id), the second the ship flid.
    // retail: is_valid_ship_owner
    bool IsValidShipOwner(const unsigned int& playerID, const unsigned int& shipFlid);
    PlayerData& operator[](const unsigned int& id);
    PlayerData* TraverseActive(PlayerData* current) const;  // retail: traverse_active
    unsigned char Login(const LoginInfo& info, unsigned int sessionID);  // retail: login
    void Logout(unsigned int sessionID);  // retail: logout
    void LogoutAll();  // retail: logout_all
    const wchar_t* GetActiveCharacterName(unsigned int sessionID) const;
    unsigned int CountPlayersInSystem(int systemID);
    unsigned int GetGroupID(unsigned int playerID);
    void SendGroupID(unsigned int playerID, unsigned int groupID);
    void SendSystemID(unsigned int playerID, unsigned int systemID);
    void BuildLocalUserDir();
    bool MakeLocalUserPath(char* outPath, const char* fileName);
    CAccount* FindAccountFromClientID(unsigned int clientID);
    bool CreateRestartFile(const char* fileName);  // retail: create_restart_file
    // retail: create_new_character
    bool CreateNewCharacter(const CreateCharacterInfo& info, unsigned int sessionID);

    // Name/id parameters are non-const references, as in the original's exported
    // signatures.
    void UnlockAccountAccess(CaseInsensitiveWString& charName);
    void ReadCharacterName(const char* filePath, CaseInsensitiveWString& outName);
    void SetMOTD(std::wstring& message);
    std::wstring& GetMOTD();
    void DeleteCharacterFromID(CaseInsensitiveString& charID);
    bool DeleteCharacterFromName(CaseInsensitiveWString& charName);

    bool CreateAccount(CaseInsensitiveWString& accountName);
    void DeleteAccount(CaseInsensitiveWString& accountName);
    bool BanAccount(CaseInsensitiveWString& accountName, bool ban);
    bool GetAccountBanned(CaseInsensitiveWString& accountName);
    bool SetAccountPassword(CaseInsensitiveWString& accountName, CaseInsensitiveWString& password);
    bool GetCharactersForAccount(CaseInsensitiveWString& accountName,
                                 std::list<CaseInsensitiveWString>& outCharacters);

    CAccount* FindAccountFromName(CaseInsensitiveWString& name);
    CAccount* FindAccountFromCharacterName(CaseInsensitiveWString& charName);
    CAccount* FindAccountFromCharacterID(CaseInsensitiveString& charID);
    bool GetAccountAdminRights(CaseInsensitiveWString& name);
    bool SetAccountAdminRights(CaseInsensitiveWString& name, bool admin);
    void LockAccountAccess(CaseInsensitiveWString& name);

    std::map<CaseInsensitiveWString, CAccount*> const& GetAccountNameMap() const { return m_AccountNameMap; }

private:
    // The original marks these three `private:`.
    int CreateAccount(const LoginInfo& info);  // retail: create_account
    // retail: load_user_data
    unsigned char LoadUserData(const LoginInfo& info, unsigned int sessionID);
    unsigned int ToIndex(unsigned int sessionID);  // retail: to_index

    // Member order follows the original's. m_PlayerArray to m_PlayerArrayEnd is the slot
    // array; m_ServerID is read by sscanf(sig, "%x") from the server account's signature;
    // m_AllowNewPlayers (from the startup info) gates account creation.
    PlayerData* m_PlayerArray;
    unsigned int m_MaxPlayers;
    unsigned int m_ServerID;
    bool m_AllowNewPlayers;
    // What GetServerSig goes through.
    CPlayerAccount m_ServerAccount;
    PlayerData* m_PlayerArrayEnd;
    std::wstring m_Motd;
    // Account lookup maps, ordered by the case-insensitive traits' compare like the
    // original's std::less keys. Values are bare CAccount* as in the original; the name map
    // owns them (PlayerDB::~PlayerDB deletes through it).
    std::map<CaseInsensitiveString, CAccount*> m_CharacterIDMap;
    // FLServer.exe's accounts dialog walks this map inline; PlayerDB exports no accessor
    // for it.
    std::map<CaseInsensitiveWString, CAccount*> m_AccountNameMap;
};

// The one and only PlayerDB, exported by Server.dll.
extern SERVER_API PlayerDB g_Players;  // retail: Players
