// CLoginMgr, the client's connect and login context: the server list and the current server,
// the login and character state, and the network message reader.
//
// It derives from Gun2::IGUNQueueRead and CDPClient, and one static instance, g_LoginMgr, serves
// the whole client. ServerInfo is one server entry; FLoginHistory keeps the per-server login
// times in the registry. The implementation is in LoginMgr.cpp.
//
// Retail: freelancer.exe, Client\LoginMgr.cpp (class CLoginMgr).

#pragma once

// RTTI ".?AVCLoginMgr@@" (TypeDescriptor .data:00615b98). One static instance, .data:0067e7b8
// (g_LoginMgr), built by the static initializer .text:005a81c0 (constructor .text:005a8be0,
// destructor .text:005a9040 registered with atexit on the CDPClient sub-object 0067e7bc).
//
// Bases, in retail order (the complete-object locators name both):
//   +0x00  Gun2::IGUNQueueRead  -- vftable .rdata:005e6508, one slot: Read (.text:005ab590)
//   +0x04  CDPClient            -- vftable .rdata:005e64f0: OnReceive / OnConnect /
//          OnDisconnect unchanged, slot 3 OnAddHost overridden (.text:005accd0), slot 4 the
//          deleting destructor (.text:005a8f20, `this-4`).
// The first base's RTTI string is ".?AUIGUNQueueRead@Gun2@@" (.data:00610748).
//
// MODERN TYPES. Retail's strings and vectors are MSVCP60 containers; the port uses std::
// containers, so no member below sits at its retail byte offset. The +0xNN in each comment is
// the retail offset every listing reads, kept so each access can be matched to its address.

#include "Common/NewCharDB.h"      // NewCharFaction (Factions, +0x1d8)
#include "DALib/Net.h"
#include "Server/CharacterSet.h" // CharacterSet::CharacterInfo, OwnerList<T>

#include <map>
#include <string>
#include <vector>

struct IServer;
class IChatServer;
class CServerFilter;
struct ServerInfo;
struct ServerCharSelectVerifiedInfo;

// The comparator GetFilteredServers sorts with (cdecl, "A before B"): one of the
// PageServerSelect column tables at .data:00614aa0 (ascending) / 00614ac0 (descending).
typedef bool (*ServerCompareFn)(ServerInfo const* a, ServerInfo const* b);

// The values ServerInfo::ping holds before a round trip is known.
enum ServerPing : int
{
    SERVER_PING_NO_ANSWER = -1,   // the enum request timed out: "-"
    SERVER_PING_PENDING = -2,     // not measured yet: "????"
};

// ServerInfo -- one server entry, 0x9c bytes in retail. Built inline by the CLoginMgr
// constructor for +0x94 (.text:005a8c14-005a8ce2); copy constructor .text:005af3b0,
// operator= .text:005a9ea0 and destructor .text:005686b0 are memberwise, which is what the
// implicit special members of this struct do.
struct ServerInfo
{
    ServerInfo();

    std::wstring address;           // +0x00 host/IP; L"localpass" in single player (005aa226)
    int ipAddress;                  // +0x10 IPv4 in host order, ntohl(inet_addr(host)) (005acf78,
                                    //       005ac8f3); -1 (INADDR_NONE) by default (005a8c3c,
                                    //       005aa282); PageServerSelect's address column key
    unsigned int port;              // +0x14 0 = use Ports (005a9b3c)
    std::vector<unsigned int> ports; // +0x18 ports joined with ',' by Connect (005a9b49..)
    int addressValid;              // +0x28 0; 1 when host/port populated (checked by FUN_005accb0)
    int ping;                       // +0x2c a ServerPing at first; 0 in single player; DirectPlay round-trip ms,
                                    //       kept as the unsigned minimum (OnAddHost 005ad301);
                                    //       ServerFilter range key
    int lastResponseTime;           // +0x30 timeGetTime of the last enum reply (005ace46)
    int enumAttempts;                 // +0x34
    int responseCount;              // +0x38 raised by every enum reply for a known server (005ad2f7)
    unsigned char Field_0x3c;       // +0x3c 0 from the ctor (005a8c6b); copied by the copy ctor / operator=, never read
    unsigned char enumInFlight;       // +0x3d cleared on every copy into +0x160 (005abd81)
    unsigned char lan;       // +0x3e ServerFilter key (562990)
    int missedPingCount;                 // +0x40
    std::wstring name;              // +0x44 "MP Connect: Server %S" (005a9adc)
    std::wstring description;        // +0x54 L"" in single player (005aa30b)
    std::string serverSig;         // +0x64
    std::string Field_0x74;         // +0x74 "" from the ctor (005a8ca8) and in single player (005aa35b); copied,
                                    // destroyed, never read
    int playerCount;                // +0x84 0 in single player; dwCurrentPlayers - 1 (005ace1f)
    int maxPlayers;                 // +0x88 1 in single player; dwMaxPlayers - 1 (005ace33)
    unsigned int version;           // +0x8c DAT_0067ecb8 in single player (005aa2ae)
    unsigned int id;                // +0x90 key of FindServer (005abdc4) / the login history
    unsigned char password;        // +0x94 PageServerSelect asks for a password (00572184)
    unsigned char allowNewPlayers;       // +0x95 1
    unsigned char allowPvp;       // +0x96 1
    int sessionValid;              // +0x98 0; 2 when session description populated (checked by FUN_005accb0)
};

// One account the player logged in with before, loaded from
// HKCU\...\MP\Logins\Login%d by FUN_005b62a0. Node payload of the +0x248 map (the pair's
// destructor is FUN_00487c30: two wide strings, then the time). Default constructor
// FUN_005b6600 (two empty wide strings, time 0); destructor FUN_005ad620.
struct FLoginRecord
{
    std::wstring account;           // +0x00 "account" (hex-encoded in the registry)
    std::wstring password;          // +0x10 "password" (hex-encoded in the registry)
    unsigned int time = 0;          // +0x20 "time"
};

// CLoginMgr+0x244. +0x04 the map (FUN_00531050 constructs it, FUN_005ad4b0 destroys it).
struct FLoginHistory
{
    FLoginHistory();

    // FUN_005b62a0 (true on every path): the map cleared, then
    // HKCU\<Freelancer>\MP\Logins\Login1, Login2, ... read until one fails to open.
    bool Load();
    // FUN_005b67e0 (true on every path): every record written back as Login1..LoginN, then
    // Login(N+1).. deleted until a delete fails.
    bool Save();
    // FUN_005b6be0: lower_bound(Id); true when that node exists and its key is not greater.
    bool Contains(unsigned int id) const;
    // FUN_005b6bd0 (RET 4): operator[](Id) -- inserts a default record when Id is absent.
    FLoginRecord& GetRecord(unsigned int id);
    // FUN_005b6c40 (RET 4): operator[](m_CurrentID).Time = Time.
    void SetTime(unsigned int time);
    // FUN_005b6c60 (RET 4): operator[](m_CurrentID).Time. Retail quirk: the argument is not read;
    // the history object itself is pushed as operator[]'s key pointer, so the key is the dword
    // at +0x00 whatever Id the caller passed.
    unsigned int GetTime(unsigned int ignoredID);

    unsigned int m_CurrentID;         // +0x00 the last login's server Id (FUN_005a9440, 005a95c5)
    std::map<unsigned int, FLoginRecord> m_Records; // +0x04
};


class CLoginMgr : public Gun2::IGUNQueueRead, public CDPClient
{
public:
    CLoginMgr();                                    // .text:005a8be0
    virtual ~CLoginMgr();                           // .text:005a9040 / 005a8f20

    // Gun2::IGUNQueueRead slot 0 (.text:005ab590, RET 8): the list server's reply 0x7204
    // into Servers / +0x160, the next page requested through the browser. Reached through
    // the CGunWrapper at +0x234 (CreateGun .text:005ab4c0).
    virtual long __stdcall Read(Gun2::GUNQueueMessage* message) override;

    // IDPMsgHandler slot 3 on the CDPClient base (.text:005accd0, RET 4): one DirectPlay
    // enum-hosts reply. Builds an ServerInfo from the session desc, the sender's
    // "hostname" / "port" components and the reply data "+0x96:+0x95:Version:Id:+0x64:"
    // followed by a wide +0x54 text; refreshes the Servers entry with the same +0x64 key and
    // Id, or appends a new one.
    void OnAddHost(_DPNMSG_ENUM_HOSTS_RESPONSE* response) override;

    int Connect(bool disconnectFirst);             // .text:005a9990
    void OnConnectResponse(unsigned int clientID);  // .text:005a9c10 (IClient slot 11)
    bool SetupSinglePlayer();                       // .text:005aa210
    bool Logout();                                  // .text:005aa440
    int Login();                                    // .text:005aa510
    // .text:005a9440 -- after a multiplayer login (Login 0x005aa5e2): the current server's Id
    // becomes the history's m_CurrentID, its record gets the login name and time(nullptr), and
    // the history is saved. Returns Save's result (Login ignores it).
    bool SaveLogin();
    std::wstring GetLoginName() const;              // .text:005a96b0 -- a copy of +0x188
    std::wstring GetLoginPassword() const;          // .text:005a9800 -- a copy of +0x198
    ServerInfo GetCurrentServer() const;           // .text:005684a0 -- a copy of +0x94
    void OnLoginResponse(unsigned int unused, unsigned char const* status); // .text:005aa660
    int RequestCharacterInfo();                     // .text:005aa680
    // RequestCharacterInfo's shape around IServer::DestroyCharacter (+0x5c): no server -> 0;
    // otherwise the list is dropped and the answer awaited (1 = it came). Caller: NN_LoadSave's
    // delete confirmation (0x0048723e).
    int DestroyCharacter(CharacterID const& charID); // .text:005aa8f0
    // .text:005aa750 (RET 4) -- DestroyCharacter's shape around IServer::CreateNewCharacter
    // (+0x58): no server -> 0; the list dropped, the request sent, the answer awaited. An answer
    // that came with a roster returns the wait's result; an answer with an empty roster asks for
    // the character info again (+0x4c) and turns that wait's 1 into 4. Caller: PageCharacterCreate
    // (0x005615d8), which reads 1 as created, 4 as refused (NN_Error 0x738).
    int CreateNewCharacter(CreateCharacterInfo const& info);
    // The record at Index in the +0x1b4 list, or null past the end. Caller: NN_LoadSave's
    // refresh (0x0048791a).
    CharacterSet::CharacterInfo* CharacterAt(int index); // .text:005aaca0
    void Reset();                                   // .text:005a9300
    void ResetServerLists();                        // .text:005abc80
    // .text:005ac710 (RET 4) -- WinMain's "-S host:port" (0x005b2d17): false for a null
    // argument or a failed strdup; with a ':' (the last one) a default ServerInfo whose Address
    // is the widened host, ipAddress ntohl(inet_addr(host)) and one port atoi(port) is appended
    // to m_DirectServers (+0x150); true otherwise.
    bool AddDirectServer(char const* hostPort);
    IGunConnection::ConnectStatus GetGunStatus();   // .text:005abc40
    void DestroyGun();                              // .text:005abc60
    ServerInfo* FindServer(unsigned int id);       // .text:005abdb0
    // .text:005a9c30 -- false unless Server +0x28 and +0x98 are both non-zero; otherwise
    // m_CurrentServer = Server (ServerInfo::operator= inline), true. Caller: PageServerSelect's
    // connect (0x00572123).
    bool SetCurrentServer(ServerInfo const& server);
    // .text:005ab4c0 -- with the internet list picked (DAT_00615b10) and no Gun yet: a
    // CGunWrapper on "..\exe\gundll.dll" for m_ListServerHost:m_ListServerPort, request count 0.
    // Always true. Callers: IntroFocus EnterState case 5 (0x00574bbe), PageServerSelect's failed
    // connect (0x0057227e).
    bool CreateGun();
    // .text:005ac240 -- the Gun connected (status 2) with a browser: +0x240 = 0 and, the first
    // time only (+0x23c == 0), browser slot 5 (0x65, 0, 0, 0, 0) and +0x23c + 1 -> true.
    // Otherwise +0x240 = 1 (when there is no connected browser) and false.
    bool RequestServerList();
    // .text:005ac2b0 -- LAN enumeration, list-server entries aging out (+0x3e: ping -1 after 5 s,
    // dropped after 30 s), then the direct-server queue +0x160 / +0x170 pinged five at a time.
    void PingServers();
    // .text:005ac9d0 -- the Gun's queue and Update, DispatchMsgs(-1), PingServers; true once a
    // second at most while +0x238 (list changed) is set, which it then clears.
    bool PumpServerList();
    // .text:005aca40 (RET 0xc) -- Out = every server Filter (may be null) accepts, then sorted
    // with Compare when it is not null.
    void GetFilteredServers(std::vector<ServerInfo*>& out, ServerCompareFn compare,
                            CServerFilter const* filter);
    // .text:005ac010 (RET 4) -- erase the first +0x160 entry with +0x3d set that matches Server
    // (same +0x64 and Id when +0x64 is not empty, else same Address and Port when Port is not
    // zero); +0x25c - 1.
    void RemovePendingDirect(ServerInfo const& server);
    // .text:005abde0 (RET 4) -- the same match over +0x170, any entry, no count change.
    void RemoveRetryDirect(ServerInfo const& server);
    bool IsKnownLogin(ServerInfo const& server) const;  // .text:005a9950
    unsigned int GetLoginTime(ServerInfo const& server); // .text:005a9970
    void SetSelectCharacterName(wchar_t const* name);    // .text:005ab3e0

    // The character list (+0x1b4) walks. Each walks from the head and returns the record, or
    // null at the end of the list (retail's FindCharacterByName has no end test and faults).
    CharacterSet::CharacterInfo* FindCharacterByName(wchar_t const* name); // .text:005aad30
    CharacterSet::CharacterInfo* FindCharacterByID(CharacterID const& charID); // .text:005aace0
    CharacterSet::CharacterInfo* FindRestartCharacter();                   // .text:005aad80
    CharacterSet::CharacterInfo* FindAutoSaveCharacter();                  // .text:005aadb0
    // .text:005aade0 -- Factions (+0x1d8) emptied, then refilled with a copy of every NewChar
    // [Faction] record (NewChar::TheDB slot 4 ForEachFaction, callback LAB_005aaee0). Always
    // true. Callers: PageCharacterSelect Create (0x0056829e) / delete failure (0x00569e33),
    // PageCharacterSelectSingle Create (0x0056b510) / delete failure (0x0056c643), the
    // single-player start (0x00573bce).
    bool ReloadFactions();
    // .text:005ab0e0 -- &Factions (+0x1d8). Caller: PageCharacterSelect Update (0x0056aaa2).
    std::vector<NewCharFaction>& GetFactions();
    // The [Login] auto-login pick by m_SelectCharacterName (+0x1e8), then SelectCharacter.
    bool SelectAutoCharacter();                                             // .text:005ab0f0
    // The record whose Id == CharId (CHARACTER_ID operator==), then SelectCharacter; with no
    // match SelectCharacter(0), i.e. false.
    bool SelectCharacterByID(CharacterID const& charID);                  // .text:005ab1f0
    // IServer::CharacterSelect, wait for the answer (+0x21c), then copy the record into the
    // player globals (Player.cpp) and its name into DAT_006732f0.
    bool SelectCharacter(CharacterSet::CharacterInfo* info);               // .text:005ab250
    // IClient slot 14 (LAB_005a8240): the CharacterSelect answer -- +0x21c = 1 and the
    // response fields (Player.cpp NotifyCharacterSelectComplete).
    void OnCharacterSelectResponse(ServerCharSelectVerifiedInfo const& response); // .text:005ab380
    void SetListServerHost(char const* host);       // .text:005ab400
    void SetListServerPort(unsigned int port);      // .text:005ab4b0
    void SetAppGUID(GUID& guid);                    // .text:005ac2a0
    void LoadConfig(char const* iniPath);           // .text:005a82d0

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
    unsigned char GetLoginStatus() const { return m_LoginStatus; }
    COwnerList<CharacterSet::CharacterInfo> const& GetCharacters() const { return m_Characters; }
    COwnerList<CharacterSet::CharacterInfo>& GetCharacters() { return m_Characters; }
    unsigned int GetSaveFailureCount() const { return m_SaveFailureCount; }
    void SetSaveFailureCount(unsigned int value) { m_SaveFailureCount = value; }
    void SetCharacterInfoArrived(unsigned char value) { m_CharacterInfoArrived = value; }
    wchar_t const* GetSelectCharacterName() const { return m_SelectCharacterName; }
    unsigned int GetServerListPage() const { return m_ServerListPage; }

private:
    ServerInfo m_CurrentServer;                      // +0x94
    std::wstring m_ServerPassword;                    // +0x130 handed to IServer::Connect
    std::vector<ServerInfo> m_Servers;               // +0x140 searched by FindServer
    std::vector<ServerInfo> m_DirectServers;         // +0x150 copied into +0x160 on reset
    std::vector<ServerInfo> m_PendingDirectServers;           // +0x160
    std::vector<ServerInfo> m_RetryDirectServers;           // +0x170
    float m_ConnectTimeout;                              // +0x180 90.0f (DAT_005e64c0)
    unsigned char m_ConnectedFlag;                       // +0x184 set by OnConnectResponse
    std::wstring m_LoginName;                         // +0x188 L"SinglePlayer"
    std::wstring m_LoginPassword;                     // +0x198
    unsigned char m_CreateAccount;                   // +0x1a8 SLoginInfo+0xc0
    float m_LoginTimeout;                              // +0x1ac 50000.0f (DAT_005e64c4)
    unsigned char m_LoginResponse;                   // +0x1b0 set by OnLoginResponse
    unsigned char m_LoginStatus;                      // +0x1b1 5 at construction, 3 = accepted
    COwnerList<CharacterSet::CharacterInfo> m_Characters; // +0x1b4 filled by FUN_005aa9c0
    unsigned int Field_0x1c8;                       // +0x1c8 zeroed by the port's ctor only (static object), never read
                                                    // or written in retail
    unsigned int m_SaveFailureCount;                  // +0x1cc FUN_005aa9c0 (.text:005aac82)
    float m_CharacterInfoTimeout;                              // +0x1d0 3000.0f (DAT_005e64c8)
    unsigned char m_CharacterInfoArrived;            // +0x1d4
    // +0x1d8 -- a copy of every NewChar [Faction] record (0x50 bytes each, NewCharFaction,
    // NewCharDB.h), rebuilt by ReloadFactions (FUN_005aade0); element copy FUN_005af120,
    // destructor FUN_005af7f0.
    std::vector<NewCharFaction> m_Factions;          // +0x1d8
    wchar_t m_SelectCharacterName[24];                // +0x1e8 [Login] char (FUN_005ab3e0)
    float m_CharacterSelectTimeout;                              // +0x218 3000.0f (DAT_005e64cc)
    unsigned char m_CharacterSelectResponse;                      // +0x21c CharacterSelect answered (005ab385)
    std::string m_ListServerHost;                     // +0x220 "FLListServer2"
    unsigned int m_ListServerPort;                    // +0x230 0x708a
    CGunWrapper* m_Gun;                               // +0x234
    unsigned char m_ServerListChanged;                      // +0x238
    unsigned int m_ServerListPage;                       // +0x23c
    unsigned char m_ServerListRequestPending;                      // +0x240
    FLoginHistory m_Logins;                           // +0x244
    unsigned int m_InFlightDirectEnums;                       // +0x25c
};

// .data:0067e7b8
extern CLoginMgr g_LoginMgr;

// Connect-state globals next to the context in retail .data.
extern bool g_ServerDisconnected;   // DAT_0067ecbe
extern bool g_ServerConnected;      // DAT_0067ecbf
extern bool g_CommandLineG;         // DAT_0067ecc0 ("+G", Main.cpp)
extern IServer* g_Server;            // DAT_0067ecd0
extern IChatServer* g_ChatServer;     // DAT_0067ecd4
extern long g_ConnectResult;         // DAT_0067ea50 (HandleConnectError)
extern bool g_WaitingForServer;     // DAT_0067ea54
extern char g_LocalServerDll[32];    // .data:00615aec "Server.dll", [Freelancer] local_server

// The LAN / INTERNET pick of TypeSelect's multiplayer prompt: the first is set to 1, the second
// to (choice == INTERNET). Read by PingServers (LAN enumeration), CreateGun and
// PageServerSelect.
extern unsigned char g_EnumerateLanHosts;  // DAT_00615b18, initially 1
extern unsigned char g_InternetServerList; // DAT_00615b10, initially 1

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

// FUN_005a89b0 -- pump the server until *bResponse is set, the connection drops or the
// timeout (SpTimeout in single player, MpTimeout otherwise) runs out; a connect error recorded
// by HandleConnectError ends it too.
ServerWaitResult WaitForServerResponse(unsigned char* response, float mpTimeout, float spTimeout);
