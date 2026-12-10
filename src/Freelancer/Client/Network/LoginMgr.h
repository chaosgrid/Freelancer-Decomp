// CLoginMgr, the client's connect and login context: the server list and the current server,
// the login and character state, and the network message reader.
//
// It derives from Gun2::IGUNQueueRead and CDPClient, and one static instance, g_LoginMgr, serves
// the whole client. ServerInfo is one server entry; FLoginHistory keeps the per-server login
// times in the registry. The implementation is in LoginMgr.cpp.
//
// Retail: freelancer.exe, Client\LoginMgr.cpp (class CLoginMgr).

#pragma once

#include "Common/NewCharDB.h"
#include "DALib/Net.h"
#include "Server/CharacterSet.h"
#include "Server/IServerTypes.h"

#include <map>
#include <string>
#include <vector>

struct IServer;
class IChatServer;
class CServerFilter;
struct ServerInfo;
struct ServerCharSelectVerifiedInfo;

// The comparator GetFilteredServers sorts with ("A before B"): one of PageServerSelect's column
// comparators, ascending or descending.
typedef bool (*ServerCompareFn)(ServerInfo const* a, ServerInfo const* b);

// The values ServerInfo::Ping holds before a round trip is known.
enum ServerPing : int
{
    SERVER_PING_NO_ANSWER = -1,   // the enum request timed out: "-"
    SERVER_PING_PENDING = -2,     // not measured yet: "????"
};

// One server entry. The original's copy constructor, assignment and destructor are memberwise,
// which is what the implicit special members of this struct do.
struct ServerInfo
{
    ServerInfo();

    std::wstring Address;           // host/IP; L"localpass" in single player
    // IPv4 in host order, ntohl(inet_addr(host)); -1 (INADDR_NONE) by default; PageServerSelect's
    // address column key.
    int IpAddress;
    unsigned int Port;              // 0 = use Ports
    std::vector<unsigned int> Ports; // ports joined with ',' by Connect
    int AddressValid;              // 1 when host and port are filled in
    // A ServerPing at first; 0 in single player; the DirectPlay round trip in ms, kept as the
    // unsigned minimum (OnAddHost); ServerFilter range key.
    int Ping;
    int LastResponseTime;           // timeGetTime of the last enum reply
    int EnumAttempts;
    int ResponseCount;              // raised by every enum reply for a known server
    // The original has a byte here that the constructor zeroes and the copies copy; nothing
    // reads it.
    unsigned char EnumInFlight;       // cleared on every copy into m_PendingDirectServers
    unsigned char Lan;       // ServerFilter key
    int MissedPingCount;
    std::wstring Name;              // "MP Connect: Server %S"
    std::wstring Description;        // L"" in single player
    std::string ServerSig;
    // The original has a std::string here that the constructor and the single-player setup set
    // to ""; nothing reads it.
    int PlayerCount;                // 0 in single player; dwCurrentPlayers - 1
    int MaxPlayers;                 // 1 in single player; dwMaxPlayers - 1
    unsigned int Version;           // g_ClientGlobals.PackedVersion in single player
    unsigned int ID;                // key of FindServer / the login history
    unsigned char Password;        // PageServerSelect asks for a password
    unsigned char AllowNewPlayers;
    unsigned char AllowPvp;
    int SessionValid;              // 2 when the session description is filled in
};

// One account the player logged in with before, loaded from HKCU\...\MP\Logins\Login%d by
// FLoginHistory::Load. The payload of FLoginHistory::Records.
struct FLoginRecord
{
    std::wstring Account;           // "account" (hex-encoded in the registry)
    std::wstring Password;          // "password" (hex-encoded in the registry)
    unsigned int Time = 0;          // "time"
};

// The login history of CLoginMgr: the last login's server id and one record per server.
struct FLoginHistory
{
    FLoginHistory();

    // True on every path: the map cleared, then HKCU\<Freelancer>\MP\Logins\Login1, Login2, ...
    // read until one fails to open.
    bool Load();
    // True on every path: every record written back as Login1..LoginN, then Login(N+1)..
    // deleted until a delete fails.
    bool Save();
    // lower_bound(id); true when that node exists and its key is not greater.
    bool Contains(unsigned int id) const;
    // Records[id]: inserts a default record when id is absent.
    FLoginRecord& GetRecord(unsigned int id);
    // Records[CurrentID].Time = time.
    void SetTime(unsigned int time);
    // Records[CurrentID].Time. As in the original, the argument is not read: the key is
    // CurrentID whatever id the caller passed.
    unsigned int GetTime(unsigned int ignoredID);

    unsigned int CurrentID;         // the last login's server id (set by CLoginMgr::SaveLogin)
    std::map<unsigned int, FLoginRecord> Records;
};


class CLoginMgr : public Gun2::IGUNQueueRead, public CDPClient
{
public:
    CLoginMgr();
    virtual ~CLoginMgr();

    // The list server's reply GUN_TYPE_PAGE_RES into m_Servers / m_PendingDirectServers, the next page
    // requested through the browser. Reached through the CGunWrapper m_Gun (CreateGun).
    virtual long __stdcall Read(Gun2::GUNQueueMessage* message) override;

    // One DirectPlay enum-hosts reply. Builds a ServerInfo from the session desc, the sender's
    // "hostname" / "port" components and the reply data "AllowPvp:AllowNewPlayers:Version:ID:
    // ServerSig:" followed by a wide Description; refreshes the m_Servers entry with the same
    // ServerSig and ID, or appends a new one.
    void OnAddHost(_DPNMSG_ENUM_HOSTS_RESPONSE* response) override;

    int Connect(bool disconnectFirst);
    void OnConnectResponse(unsigned int clientID);  // called by IClientImpl::OnConnect
    bool SetupSinglePlayer();
    bool Logout();
    int Login();
    // After a multiplayer login: the current server's id becomes the history's CurrentID, its
    // record gets the login name and time(nullptr), and the history is saved. Returns Save's
    // result (Login ignores it).
    bool SaveLogin();
    std::wstring GetLoginName() const;              // A copy of m_LoginName
    std::wstring GetLoginPassword() const;          // A copy of m_LoginPassword
    ServerInfo GetCurrentServer() const;           // A copy of m_CurrentServer
    void OnLoginResponse(unsigned int unused, unsigned char const* status);
    int RequestCharacterInfo();
    // RequestCharacterInfo's shape around IServer::DestroyCharacter: no server -> 0; otherwise
    // the list is dropped and the answer awaited (SERVER_WAIT_ANSWERED = it came). Caller:
    // NN_LoadSave's delete confirmation.
    int DestroyCharacter(CharacterID const& charID);
    // DestroyCharacter's shape around IServer::CreateNewCharacter: no server -> 0; the list
    // dropped, the request sent, the answer awaited. An answer that came with a roster returns
    // the wait's result; an answer with an empty roster asks for the character info again and
    // turns that wait's SERVER_WAIT_ANSWERED into SERVER_WAIT_NAME_REFUSED. Caller:
    // PageCharacterCreate, which reads SERVER_WAIT_ANSWERED as created and
    // SERVER_WAIT_NAME_REFUSED as refused (an NN_Error dialog).
    int CreateNewCharacter(CreateCharacterInfo const& info);
    // The record at index in Characters, or null past the end. Caller: NN_LoadSave's refresh.
    CharacterSet::CharacterInfo* CharacterAt(int index);
    void Reset();
    void ResetServerLists();
    // WinMain's "-S host:port": false for a null argument or a failed strdup; with a ':' (the
    // last one) a default ServerInfo whose Address is the widened host, IpAddress
    // ntohl(inet_addr(host)) and one port atoi(port) is appended to m_DirectServers; true
    // otherwise.
    bool AddDirectServer(char const* hostPort);
    IGunConnection::ConnectStatus GetGunStatus();
    void DestroyGun();
    ServerInfo* FindServer(unsigned int id);
    // False unless server.AddressValid and server.SessionValid are both non-zero; otherwise
    // m_CurrentServer = server, true. Caller: PageServerSelect's connect.
    bool SetCurrentServer(ServerInfo const& server);
    // With the internet list picked (g_InternetServerList) and no Gun yet: a CGunWrapper on
    // "..\exe\gundll.dll" for m_ListServerHost:m_ListServerPort, request count 0. Always true.
    // Callers: CIntroFocus EnterState, PageServerSelect's failed connect.
    bool CreateGun();
    // Without a connected browser: m_ServerListRequestPending = 1 and false. With one:
    // m_ServerListRequestPending = 0 and, the first time only (m_ServerListPage == 0),
    // RequestPage(SERVER_LIST_VIEW_ID, 0, 0, 0, 0) and m_ServerListPage + 1 -> true.
    bool RequestServerList();
    // LAN enumeration, LAN entries aging out (ping SERVER_PING_NO_ANSWER after 5 s, dropped
    // after 30 s), then the direct-server queue m_PendingDirectServers / m_RetryDirectServers
    // pinged five at a time.
    void PingServers();
    // The Gun's queue and Update, DispatchMsgs(-1), PingServers; true once a second at most
    // while m_ServerListChanged is set, which it then clears.
    bool PumpServerList();
    // Out = every server Filter (may be null) accepts, then sorted
    // with Compare when it is not null.
    void GetFilteredServers(std::vector<ServerInfo*>& out, ServerCompareFn compare,
                            CServerFilter const* filter);
    // Erase the first m_PendingDirectServers entry with EnumInFlight set that matches server
    // (same ServerSig and ID when ServerSig is not empty, else same Address and Port when Port
    // is not zero); m_InFlightDirectEnums - 1.
    void RemovePendingDirect(ServerInfo const& server);
    // The same match over m_RetryDirectServers, any entry, no count change.
    void RemoveRetryDirect(ServerInfo const& server);
    bool IsKnownLogin(ServerInfo const& server) const;
    unsigned int GetLoginTime(ServerInfo const& server);
    void SetSelectCharacterName(wchar_t const* name);

    // The Characters walks. Each walks from the head and returns the record, or null at the end
    // of the list (the original's FindCharacterByName has no end test and faults).
    CharacterSet::CharacterInfo* FindCharacterByName(wchar_t const* name);
    CharacterSet::CharacterInfo* FindCharacterByID(CharacterID const& charID);
    CharacterSet::CharacterInfo* FindRestartCharacter();
    CharacterSet::CharacterInfo* FindAutoSaveCharacter();
    // m_Factions emptied, then refilled with a copy of every NewChar [Faction] record
    // (NewChar::g_TheDB->ForEachFaction). Always true. Callers: PageCharacterSelect Create /
    // delete failure, PageCharacterSelectSingle Create / delete failure, the single-player start.
    bool ReloadFactions();
    // m_Factions. Caller: PageCharacterSelect Update.
    std::vector<NewCharFaction>& GetFactions();
    // The [Login] auto-login pick by m_SelectCharacterName, then SelectCharacter.
    bool SelectAutoCharacter();
    // The record whose ID == charID (CharacterID operator==), then SelectCharacter; with no
    // match SelectCharacter(nullptr), i.e. false.
    bool SelectCharacterByID(CharacterID const& charID);
    // IServer::CharacterSelect, wait for the answer (m_CharacterSelectResponse), then copy the
    // record, its name included, into the player globals (Player.cpp).
    bool SelectCharacter(CharacterSet::CharacterInfo* info);
    // Called by IClientImpl::SendServerCharSelectVerified with the CharacterSelect answer:
    // m_CharacterSelectResponse = 1 and the response fields (Player.cpp
    // NotifyCharacterSelectComplete).
    void OnCharacterSelectResponse(ServerCharSelectVerifiedInfo const& response);
    void SetListServerHost(char const* host);
    void SetListServerPort(unsigned int port);
    void SetAppGUID(GUID& guid);
    void LoadConfig(char const* iniPath);

    // m_CurrentServer itself (GetCurrentServer hands out a copy).
    ServerInfo const& GetCurrentServerRef() const { return m_CurrentServer; }
    void SetServerPassword(std::wstring const& value) { m_ServerPassword = value; }
    void SetServerPassword(wchar_t const* value) { m_ServerPassword = value; }
    // m_LoginName itself (GetLoginName hands out a copy).
    std::wstring const& GetLoginNameRef() const { return m_LoginName; }
    void SetLoginName(wchar_t const* value) { m_LoginName = value; }
    void SetLoginName(std::wstring&& value) { m_LoginName = std::move(value); }
    void SetLoginPassword(wchar_t const* value) { m_LoginPassword = value; }
    void SetLoginPassword(std::wstring&& value) { m_LoginPassword = std::move(value); }
    void SetCreateAccount(unsigned char value) { m_CreateAccount = value; }
    LoginStatus GetLoginStatus() const { return m_LoginStatus; }
    void SetCharacterInfoArrived(unsigned char value) { m_CharacterInfoArrived = value; }
    wchar_t const* GetSelectCharacterName() const { return m_SelectCharacterName; }
    unsigned int GetServerListPage() const { return m_ServerListPage; }

private:
    ServerInfo m_CurrentServer;
    std::wstring m_ServerPassword;                    // handed to IServer::Connect
    std::vector<ServerInfo> m_Servers;               // searched by FindServer
    std::vector<ServerInfo> m_DirectServers;         // copied into m_PendingDirectServers on reset
    std::vector<ServerInfo> m_PendingDirectServers;
    std::vector<ServerInfo> m_RetryDirectServers;
    float m_ConnectTimeout;
    unsigned char m_ConnectedFlag;                       // set by OnConnectResponse
    std::wstring m_LoginName;                         // L"SinglePlayer" at first
    std::wstring m_LoginPassword;
    unsigned char m_CreateAccount;                   // LoginInfo::CreateFlag
    float m_LoginTimeout;
    unsigned char m_LoginResponse;                   // set by OnLoginResponse
    LoginStatus m_LoginStatus;                        // LOGIN_STATUS_UNANSWERED at construction
public:
    COwnerList<CharacterSet::CharacterInfo> Characters; // filled by CharacterSelectReceiveCharacterInfo
    // The original has a dword here that nothing writes or reads.
public:
    unsigned int SaveFailureCount;
private:
    float m_CharacterInfoTimeout;
    unsigned char m_CharacterInfoArrived;
    // A copy of every NewChar [Faction] record (NewCharDB.h), rebuilt by ReloadFactions.
    std::vector<NewCharFaction> m_Factions;
    wchar_t m_SelectCharacterName[24];                // [Login] char
    float m_CharacterSelectTimeout;
    unsigned char m_CharacterSelectResponse;                      // CharacterSelect answered
    std::string m_ListServerHost;                     // "FLListServer2"
    unsigned int m_ListServerPort;
    CGunWrapper* m_Gun;
    unsigned char m_ServerListChanged;
    unsigned int m_ServerListPage;
    unsigned char m_ServerListRequestPending;
    FLoginHistory m_Logins;
    unsigned int m_InFlightDirectEnums;
};

extern CLoginMgr g_LoginMgr;

// Connect-state globals.
extern bool g_ServerDisconnected;
extern bool g_ServerConnected;
extern bool g_CommandLineG;         // "+G" on the command line (Main.cpp)
extern IServer* g_Server;
extern IChatServer* g_ChatServer;
extern long g_ConnectResult;         // set by HandleConnectError
extern char g_LocalServerDll[32];    // "Server.dll", or [Freelancer] local_server

// The LAN / INTERNET pick of TypeSelect's multiplayer prompt: the first is set to 1, the second
// to (choice == INTERNET). Read by PingServers (LAN enumeration), CreateGun and
// PageServerSelect.
extern unsigned char g_EnumerateLanHosts;  // initially 1
extern unsigned char g_InternetServerList; // initially 1

// The result of WaitForServerResponse, passed on by CLoginMgr's Connect, Login and character
// requests.
enum ServerWaitResult : int
{
    SERVER_WAIT_FAILED = 0,          // timeout, no server, or disconnected
    SERVER_WAIT_ANSWERED = 1,
    SERVER_WAIT_CANCELLED = 2,       // the player closed the multiplayer wait
    SERVER_WAIT_SESSION_FULL = 4,    // the connect error DPNERR_SESSIONFULL
    SERVER_WAIT_CONNECT_ERROR = 5,   // any other connect error
    SERVER_WAIT_WRONG_PASSWORD = 6,  // the connect error DPNERR_INVALIDPASSWORD
    SERVER_WAIT_NAME_REFUSED = 4,    // CreateNewCharacter only: no character came back
};

// Pump the server until *response is set, the connection drops or the
// timeout (spTimeout in single player, mpTimeout otherwise) runs out; a connect error recorded
// by HandleConnectError ends it too.
ServerWaitResult WaitForServerResponse(unsigned char* response, float mpTimeout, float spTimeout);
