// Server.dll's account database: ci_char_traits and CaseInsensitiveString, CAccount, PlayerDB
// and the `Players` singleton.
//
// Separate from Pub.h (which includes it) because FLServer.exe needs these types in MFC
// translation units, where Freelancer's CObject collides with MFC's; this header's include closure
// must stay free of Object.h. PlayerData is in PlayerData.h.
//
// Retail: Server.dll, classes CAccount and PlayerDB.

// Server.dll's account database: ci_char_traits / ci_wchar_traits, CaseInsensitiveString /
// CaseInsensitiveWString, CAccount, PlayerDB and the `Players` singleton. Separate from Pub.h
// (which includes it) because FLServer.exe needs these types in MFC translation units, where
// Freelancer's `class CObject` (Object.h) collides with MFC's CObject. This
// header's include closure must stay free of Object.h.
#pragma once

#include "Exports.h"         // SERVER_API
#include "IServerTypes.h"    // SLoginInfo, SCreateCharacterInfo
#include "Common/PlayerAccount.h"             // CPlayerAccount (by value in PlayerDB at +0x10)
#include "PlayerData.h" // PlayerData (PlayerDB's slot array)
#include <cstring>   // _strnicmp (ci_char_traits)
#include <cwchar>    // _wcsnicmp (ci_wchar_traits)
#include <list>
#include <map>
#include <string>

// ============================================================================
// ci_char_traits / ci_wchar_traits -- retail's case-insensitive string traits
// ============================================================================
// Every PlayerDB/CAccount export that takes an account or character name uses one of
// these (retail mangles `struct ci_wchar_traits` over VC6's `unsigned short` wchar_t, G).
// No retail ABI: the port's are over the real wchar_t, so its decorated names carry _W where
// retail's carry G. The only member retail's code shows is compare, inlined by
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

// basic_string<wchar_t, ci_wchar_traits>: account and character names.
typedef std::basic_string<wchar_t, CaseInsensitiveWcharTraits> CaseInsensitiveWString;
// basic_string<char, ci_char_traits>: "<hash>.fl" character ids.
typedef std::basic_string<char, CaseInsensitiveCharTraits> CaseInsensitiveString;

// ============================================================================
// CAccount
// ============================================================================
// Retail Server.dll exports exactly these CAccount members: the four special members,
// the vftable, AppendCharacterNames, DeleteCharacterFromID, ForceLogout and
// InitFromFolder. The data is public and PlayerDB.cpp reads it directly, as
// retail's PlayerDB code does with raw offsets.
class SERVER_API CAccount {
public:
    CAccount();
    CAccount(const CAccount& other);
    virtual ~CAccount();
    CAccount& operator=(const CAccount& other);

    // Server .text:06ce1050: `RET 4` -- the body is empty (ICF-folded with the
    // empty IServerImpl slots and ContentCallback::scan_state_change).
    void AppendCharacterNames(std::list<CaseInsensitiveWString>& names);
    void DeleteCharacterFromID(CaseInsensitiveString& charID);
    // Server .text:06d56dd0, returns void.
    void ForceLogout();
    void InitFromFolder(const char* folderPath);

    CaseInsensitiveWString const& GetName() const { return m_Name; }
    // For PlayerDB's account functions, which take the name by non-const reference.
    CaseInsensitiveWString& GetMutableName() { return m_Name; }
    std::string const& GetDirectoryPath() const { return m_DirectoryPath; }
    void SetDirectoryPath(char const* value) { m_DirectoryPath = value; }
    std::list<CaseInsensitiveWString> const& GetCharacters() const { return m_Characters; }
    // Appends a character name to the account's list.
    void AddCharacter(CaseInsensitiveWString const& name) { m_Characters.push_back(name); }
    void AddCharacter(CaseInsensitiveWString&& name) { m_Characters.push_back(std::move(name)); }
    bool IsLocked() const { return m_Locked; }
    void SetLocked(bool value) { m_Locked = value; }
    bool IsNotBanned() const { return m_NotBanned; }
    void SetNotBanned(bool value) { m_NotBanned = value; }
    bool IsAdmin() const { return m_Admin; }
    void SetAdmin(bool value) { m_Admin = value; }
    unsigned int GetClientID() const { return m_ClientID; }
    void SetClientID(unsigned int value) { m_ClientID = value; }

private:
    // Member order is retail's 0x38-byte layout, from the default ctor (.text:06d567d0):
    //   +0x00  vftable
    //   +0x04  basic_string<G, ci_wchar_traits>  the account name (same type as the
    //          +0x44 map key)
    //   +0x14  narrow std::string           the account directory
    //   +0x24  std::list<CaseInsensitiveWString>  character names
    //   +0x30  bool  locked                 (ctor 0)
    //   +0x31  bool  not banned             (ctor 1)
    //   +0x32  bool  admin                  (ctor 0)
    //   +0x34  unsigned int client id       (ctor 0)
    // The containers are the modern std ones (no retail ABI). Retail has no password member.
    CaseInsensitiveWString m_Name;
    // +0x14: the account's own directory on disk. Written by the internal-login helper
    // FUN_06d48e80 and read back by PlayerDB::logout for its FDUMP line.
    std::string m_DirectoryPath;
    // The character list retail keeps at CAccount+0x24 (std::list, head at
    // +0x28, size member at +0x2c). It holds the character NAMES, wide and
    // case-insensitive, not the ".fl" file names -- the element type of
    // AppendCharacterNames' list -- and CAccount::DeleteCharacterFromID
    // (0x06d56bd0) hashes EVERY entry back into a "<hash>.fl" through
    // FUN_06d46370 before comparing it with the id it was given.
    std::list<CaseInsensitiveWString> m_Characters;
    // +0x30: set by PlayerDB::LockAccountAccess (.text:06d52a78), cleared by
    // UnlockAccountAccess (.text:06d52ad1); FUN_06d48e80 refuses a login with 7
    // while it is set (.text:06d48f4e).
    bool m_Locked;
    // +0x31: 1 = the account may log in. InitFromFolder clears it when a
    // "banned" file exists (.text:06d56b73); FUN_06d48e80 returns 0 when it is
    // clear (.text:06d48f5c); GetAccountBanned returns its negation (SETZ at
    // .text:06d52028).
    bool m_NotBanned;
    // +0x32: InitFromFolder sets it for an "admin" file (.text:06d56bad);
    // GetAccountAdminRights returns it (.text:06d52781).
    bool m_Admin;
    // +0x34: the logged-in client, 0 when none (FUN_06d48e80 .text:06d48f7b).
    unsigned int m_ClientID;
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
    // 0x06ce1a40: the first reference is the player id (range-checked against MaxPlayers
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

    // Name/id parameters are non-const references, exactly as retail mangles
    // them (AAV?$basic_string@GUci_wchar_traits@@...; G is VC6's wchar_t).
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
    // Retail marks these three `private:` (?create_account@PlayerDB@@AAE...,
    // ?load_user_data@PlayerDB@@AAE..., ?to_index@PlayerDB@@AAE...).
    int CreateAccount(const LoginInfo& info);  // retail: create_account
    // retail: load_user_data
    unsigned char LoadUserData(const LoginInfo& info, unsigned int sessionID);
    unsigned int ToIndex(unsigned int sessionID);  // retail: to_index

    // Member order follows retail's, from the ctor (0x06d50b10) and init (0x06d510c0):
    //   +0x00  PlayerData*  slot array base
    //   +0x04  unsigned int MaxPlayers
    //   +0x08  unsigned int ServerID          (sscanf(sig, "%x"); IServerImpl::GetServerID
    //                                          reads &Players + 0x8)
    //   +0x0c  bool         bAllowNewPlayers  (SStartupInfo +0x211; gates account creation)
    //   +0x10  CPlayerAccount (0x0C bytes)
    //   +0x1c  PlayerData*  slot array end
    //   +0x20  std::wstring MOTD (VC6 basic_string)
    //   +0x30  character-id container (0x14 bytes)
    //   +0x44  account-name container (0x14 bytes)
    PlayerData* m_PlayerArray;
    unsigned int m_MaxPlayers;
    unsigned int m_ServerID;
    bool m_AllowNewPlayers;
    // +0x10: what GetServerSig (0x06ce1ac0, ADD ECX,0x10) goes through.
    CPlayerAccount m_ServerAccount;
    PlayerData* m_PlayerArrayEnd;
    std::wstring m_Motd;
    // Account lookup maps (retail: char-ID map at this+0x30, name map at this+0x44),
    // ordered by the ci traits' compare exactly like retail's std::less keys.
    // Values are bare CAccount* as in retail (node+0x1c); the name map owns
    // them (PlayerDB::~PlayerDB deletes through it).
    std::map<CaseInsensitiveString, CAccount*> m_CharacterIDMap;
    // FLServer.exe walks this map inline (Players+0x48 head, node value CAccount*, accounts
    // dialog .text:00412de6); PlayerDB exports no accessor for it.
    std::map<CaseInsensitiveWString, CAccount*> m_AccountNameMap;
};

// Retail's one and only PlayerDB: `?Players@@3VPlayerDB@@A`, Server.dll ordinal
// 352, .data:06d90260. Its readers load it as `MOV EDX,[.data:Players]`
// (the slot array base, first member) and its method calls as
// `MOV ECX,.data:Players` (the object's address) -- for example 0x06ce904b/
// 0x06ce9057, which is `Players.operator[](...)`.
extern SERVER_API PlayerDB g_Players;  // retail: Players
