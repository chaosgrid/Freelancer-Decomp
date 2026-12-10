// The login manager: server list enumeration and pinging, connecting and logging in, character
// lists and selection, the login history in the registry, and the IGUNQueueRead message reader.
//
// The class is described in LoginMgr.h.
//
// Retail: freelancer.exe, Client\LoginMgr.cpp.

#include "LoginMgr.h"
#include "Port/MsvcrtCompat.h" // MsvcrtAtoi/MsvcrtWtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates

#include "Core/Player.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "DACOM/DACOM.h"
#include "Core/Globals.h"
#include "Core/PerfOptions.h"
#include "Space/PlayerSpawn.h"
#include "Interface/ServerFilter.h"
#include "Core/RegKeyStack.h"
#include "Port/Vc6Sort.h"
#include "GunDll/Protocol.h"

#include <algorithm>
#include <malloc.h>
#include <mmsystem.h>
#include <stdio.h>
#include <time.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

// inet_addr / ntohl (Read): declared by the winsock.h that windows.h pulls in
// (WIN32_LEAN_AND_MEAN is not defined in this build).
#pragma comment(lib, "ws2_32.lib")

CLoginMgr g_LoginMgr;

bool g_ServerDisconnected = false;
bool g_ServerConnected = false;

// Both start at 1; only TypeSelect's multiplayer pick writes them.
unsigned char g_EnumerateLanHosts = 1;
unsigned char g_InternetServerList = 1;

// Helpers local to this file.
namespace
{
    char const g_LoginMgrSource[] = "E:\\FL\\Scratch\\Source\\Client\\LoginMgr.cpp";

    // m_LoginStatus until the server answers a login; no LoginStatus value of the server.
    constexpr LoginStatus LOGIN_STATUS_UNANSWERED = (LoginStatus)5;

    // The list server's port (28810) unless [ListServer] port sets another.
    constexpr unsigned int DEFAULT_LIST_SERVER_PORT = 0x708a;

    // The list server's view of Freelancer servers, asked for page by page.
    constexpr unsigned long SERVER_LIST_VIEW_ID = 0x65;

    // The fields of a list-server type code 0xSDKK (Protocol.h): D says request, response or
    // event, S the service. The service test also covers the byte above S.
    constexpr unsigned long GUN_TYPE_DIRECTION_MASK = 0xf00;
    constexpr unsigned long GUN_TYPE_DIRECTION_RESPONSE = 0x200;
    constexpr unsigned long GUN_TYPE_SERVICE_MASK = 0xff000;
    constexpr unsigned long GUN_TYPE_SERVICE_HOST_BROWSE = 0x7000;

    // A REG_SZ value of the top key, decoded by HexToWide into out.
    // False when the value is missing, not REG_SZ, its size is -1, or the second read does
    // not return exactly the size the first one reported.
    // Retail: 0x005b6640
    bool ReadRegHexString(RegKeyStack& keys, std::wstring& out, char const* name)
    {
        DWORD size = 0;
        DWORD type = 0;
        if (RegQueryValueExA(keys.Top(), name, nullptr, &type, nullptr, &size) != ERROR_SUCCESS ||
            type != REG_SZ || size == 0xffffffff)
        {
            return false;
        }

        BYTE* const buffer = static_cast<BYTE*>(_alloca((size + 3) & ~3u));
        DWORD length = size;
        DWORD type2 = 0;
        LONG const result = RegQueryValueExA(keys.Top(), name, nullptr, &type2, buffer, &length);
        DWORD const read = (result == ERROR_SUCCESS && type2 == REG_SZ) ? length : 0xffffffff;
        if (read != size)
        {
            return false;
        }

        wchar_t wide[0x400];
        HexToWide(reinterpret_cast<char const*>(buffer), wide);
        out = wide;
        return true;
    }

    // ForEachFaction's callback; the walk always goes on.
    // Retail: 0x005aaee0
    bool __cdecl PushFactionRecord(unsigned /*nicknameID*/, NewCharFaction const* faction,
                                   void* context)
    {
        static_cast<std::vector<NewCharFaction>*>(context)->push_back(*faction);
        return true;
    }
} // namespace

// Inline in the original CLoginMgr constructor.
ServerInfo::ServerInfo()
    : IpAddress(-1)
    , Port(0)
    , AddressValid(0)
    , Ping(SERVER_PING_PENDING)
    , LastResponseTime(0)
    , EnumAttempts(0)
    , ResponseCount(0)
    , EnumInFlight(0)
    , Lan(0)
    , MissedPingCount(0)
    , PlayerCount(0)
    , MaxPlayers(0)
    , Version(0)
    , ID(0)
    , Password(0)
    , AllowNewPlayers(1)
    , AllowPvp(1)
    , SessionValid(0)
{
}

// The original CLoginMgr constructor does not write CurrentID; its object is static, so
// CurrentID starts at 0.
FLoginHistory::FLoginHistory()
    : CurrentID(0)
{
}

// Retail: 0x005b6be0
bool FLoginHistory::Contains(unsigned int id) const
{
    return Records.find(id) != Records.end();
}

// Retail: 0x005b6bd0
FLoginRecord& FLoginHistory::GetRecord(unsigned int id)
{
    return Records[id];
}

// The key is CurrentID.
// Retail: 0x005b6c40
void FLoginHistory::SetTime(unsigned int timeValue)
{
    Records[CurrentID].Time = timeValue;
}

// The same key as SetTime; the argument is never read.
// Retail: 0x005b6c60
unsigned int FLoginHistory::GetTime(unsigned int ignoredID)
{
    (void)ignoredID;
    return Records[CurrentID].Time;
}

// Called from the CLoginMgr constructor.
// Retail: 0x005b62a0
bool FLoginHistory::Load()
{
    Records.clear();

    RegKeyStack keys;
    if (keys.Open(g_FreelancerRegKey, KEY_READ) == nullptr)
    {
        return true;
    }

    // The original leaves id uninitialised, so a first record without a readable "id" gets an
    // undefined key; here it starts at 0.
    unsigned int id = 0;
    for (int index = 1; ; ++index)
    {
        char name[0x2000];
        _snprintf(name, 0x2000, "MP\\Logins\\Login%d", index);

        if (keys.Open(name, KEY_READ) == nullptr)
        {
            break;
        }

        // REG_DWORD as is, REG_SZ through atoi, anything else (or a failed read) keeps the
        // previous id.
        DWORD size = 0x20;
        DWORD type = 0;
        BYTE data[0x20];
        if (RegQueryValueExA(keys.Top(), "id", nullptr, &type, data, &size) == ERROR_SUCCESS)
        {
            if (type == REG_DWORD)
            {
                id = *reinterpret_cast<unsigned int const*>(data);
            }
            else if (type == REG_SZ)
            {
                id = (unsigned int)MsvcrtAtoi(reinterpret_cast<char const*>(data));
            }
        }

        // As in the original, {id, FLoginRecord()} is inserted separately before each of the
        // two reads.
        std::map<unsigned int, FLoginRecord>::iterator node =
            Records.insert(std::make_pair(id, FLoginRecord())).first;
        ReadRegHexString(keys, node->second.Account, "account");

        node = Records.insert(std::make_pair(id, FLoginRecord())).first;
        ReadRegHexString(keys, node->second.Password, "password");

        // Anything but REG_DWORD / REG_SZ (or a failed read) stores 0.
        size = 0x20;
        BYTE timeData[0x20];
        if (RegQueryValueExA(keys.Top(), "time", nullptr, &type, timeData, &size) == ERROR_SUCCESS &&
            (type == REG_DWORD || type == REG_SZ))
        {
            unsigned int const timeValue =
                type == REG_DWORD ? *reinterpret_cast<unsigned int const*>(timeData)
                                  : (unsigned int)MsvcrtAtoi(reinterpret_cast<char const*>(timeData));
            Records[id].Time = timeValue;
        }
        else
        {
            Records[id].Time = 0;
        }

        keys.PopClose();
    }
    return true;
}

// Called by CLoginMgr::SaveLogin.
// Retail: 0x005b67e0
bool FLoginHistory::Save()
{
    RegKeyStack keys;
    if (keys.Create(g_FreelancerRegKey, KEY_READ | KEY_WRITE) == nullptr ||
        keys.Create("MP\\Logins", KEY_READ | KEY_WRITE) == nullptr)
    {
        return true;
    }

    char name[0x2000];
    int index = 1;
    for (std::map<unsigned int, FLoginRecord>::iterator it = Records.begin(); it != Records.end();
         ++it, ++index)
    {
        _snprintf(name, 0x2000, "Login%d", index);
        // A record whose key cannot be created is skipped (its index is still used up).
        if (keys.Create(name, KEY_READ | KEY_WRITE) == nullptr)
        {
            continue;
        }

        DWORD idValue = it->first;
        RegSetValueExA(keys.Top(), "id", 0, REG_DWORD, reinterpret_cast<BYTE const*>(&idValue), 4);

        char accountHex[0x400];
        WideToHex(it->second.Account.c_str(), accountHex);
        keys.SetString("account", accountHex);

        // The original spells this REG_SZ write inline.
        char passwordHex[0x400];
        WideToHex(it->second.Password.c_str(), passwordHex);
        keys.SetString("password", passwordHex);

        DWORD timeValue = it->second.Time;
        RegSetValueExA(keys.Top(), "time", 0, REG_DWORD, reinterpret_cast<BYTE const*>(&timeValue), 4);

        keys.PopClose();
    }

    // Delete the stale LoginN keys past the last record until a delete fails.
    for (;; ++index)
    {
        _snprintf(name, 0x2000, "Login%d", index);
        HKEY const parent = keys.Top();
        if (parent == nullptr)
        {
            break;
        }
        if (RegDeleteKeyA(parent, name) != ERROR_SUCCESS)
        {
            break;
        }
    }
    return true;
}

// Retail: 0x005a8be0
CLoginMgr::CLoginMgr()
    : m_ConnectTimeout(90.0f)
    , m_ConnectedFlag(0)
    , m_LoginName(L"SinglePlayer")
    , m_CreateAccount(0)
    , m_LoginTimeout(50000.0f)
    , m_LoginResponse(0)
    , m_LoginStatus(LOGIN_STATUS_UNANSWERED)
    , SaveFailureCount(0)
    , m_CharacterInfoTimeout(3000.0f)
    , m_CharacterInfoArrived(0)
    , m_CharacterSelectTimeout(3000.0f)
    , m_CharacterSelectResponse(0)
    , m_ListServerHost("FLListServer2")
    , m_ListServerPort(DEFAULT_LIST_SERVER_PORT)
    , m_Gun(nullptr)
    , m_ServerListChanged(0)
    , m_ServerListPage(0)
    , m_ServerListRequestPending(0)
    , m_InFlightDirectEnums(0)
{
    m_SelectCharacterName[0] = L'\0';
    m_Logins.Load();
    // SaveFailureCount: the original constructor does not write it; its object is static and
    // therefore zero-initialised.
}

// Retail: 0x005a9440
bool CLoginMgr::SaveLogin()
{
    // As in the original, the address and password are copied into locals that are never read.
    std::wstring const unusedAddress = GetCurrentServer().Address;
    std::wstring const account = GetLoginName();
    std::wstring const unusedPassword = GetLoginPassword();
    (void)unusedAddress;
    (void)unusedPassword;

    m_Logins.GetRecord(GetCurrentServer().ID);                           // result unused
    m_Logins.CurrentID = GetCurrentServer().ID;
    m_Logins.Records[m_Logins.CurrentID].Account = account;
    m_Logins.SetTime((unsigned int)time(nullptr));
    return m_Logins.Save();
}

// Retail: 0x005a96b0
std::wstring CLoginMgr::GetLoginName() const
{
    return m_LoginName;
}

// Retail: 0x005a9800
std::wstring CLoginMgr::GetLoginPassword() const
{
    return m_LoginPassword;
}

// Retail: 0x005684a0
ServerInfo CLoginMgr::GetCurrentServer() const
{
    return m_CurrentServer;
}

// Member destructors and ~CDPClient follow implicitly in the original order.
// Retail: 0x005a9040
CLoginMgr::~CLoginMgr()
{
    ResetServerLists();
    m_LoginResponse = 0;
    m_CharacterInfoArrived = 0;
    m_CharacterSelectResponse = 0;
}

// The list server's server-list reply GUN_TYPE_PAGE_RES. A non-empty page asks the browser for the next
// one; each entry is appended to m_Servers when no entry with the same ID and ServerSig is there
// yet, and copied into m_PendingDirectServers when its ServerSig is non-empty and the matching
// m_Servers entry has Lan clear. Every path returns 0.
// Retail: 0x005ab590
long __stdcall CLoginMgr::Read(Gun2::GUNQueueMessage* message)
{
    Gun2::GUNPageRes* body = static_cast<Gun2::GUNPageRes*>(message->Body);
    unsigned long const type = body->Type;
    if ((type & GUN_TYPE_DIRECTION_MASK) != GUN_TYPE_DIRECTION_RESPONSE ||
        (type & GUN_TYPE_SERVICE_MASK) != GUN_TYPE_SERVICE_HOST_BROWSE || type != GUN_TYPE_PAGE_RES)
    {
        return 0;
    }

    Gun2::GUNServerRow** entries = nullptr;
    unsigned long entryCount = 0;
    if (body->Ready != 0)
    {
        entryCount = body->RowCount;
        entries = body->Rows;
    }
    if (body->Ready != 0 && entryCount > 0)
    {
        unsigned int const page = m_ServerListPage;
        m_ServerListPage = page + 1;
        m_Gun->GetBrowser()->RequestPage(SERVER_LIST_VIEW_ID, page, 0, 0, 0);
    }
    else
    {
        m_ServerListPage = 0;
    }

    for (unsigned long index = 0; index < entryCount; ++index)
    {
        Gun2::GUNServerRow* entry = entries[index];

        // The original reads columns 1 to 5 of every row without a test; here a row that the
        // list server sent with fewer than six columns is skipped.
        if (entry == nullptr || entry->ColumnCount < 6 || entry->Name == nullptr ||
            entry->Description == nullptr || entry->Version == nullptr ||
            entry->GameOpts == nullptr || entry->Address == nullptr)
            continue;

        // The original spells the ServerInfo default inline.
        ServerInfo info;
        info.AddressValid = 1;
        info.MaxPlayers = 1;
        info.SessionValid = 2;

        info.Name = entry->Name;
        info.Description = entry->Description;
        info.Version = (unsigned int)MsvcrtWtoi(entry->Version);
        info.Address = entry->Address;

        // The original formats the address with an unbounded sprintf into 0x84 bytes and
        // converts the record into 0x400 bytes without a terminator when it is full. Here an
        // entry whose address or record does not fit is dropped, as one that lacks a field is.
        char addressText[0x84];
        int const addressLength =
            _snprintf(addressText, sizeof(addressText) - 1, "%S", info.Address.c_str());
        if (addressLength < 0)
            continue;
        addressText[addressLength] = '\0';
        info.IpAddress = (int)ntohl(inet_addr(addressText));

        // "p1,p2,...:MaxPlayers:Password:AllowPvp:AllowNewPlayers:ServerSig:ID". Any missing ':'
        // or an ID of -1 drops the entry.
        char record[0x400];
        size_t const recordLength = wcstombs(record, entry->GameOpts, sizeof(record));
        if (recordLength == (size_t)(-1) || recordLength >= sizeof(record))
            continue;
        do
        {
            char* colon = strchr(record, ':');
            if (colon == nullptr)
            {
                break;
            }
            *colon = '\0';

            // Split from the right, so Ports holds the list reversed.
            char* comma = strrchr(record, ',');
            while (comma != nullptr)
            {
                *comma = '\0';
                info.Ports.push_back((unsigned int)MsvcrtAtoi(comma + 1));
                comma = strrchr(record, ',');
            }
            info.Ports.push_back((unsigned int)MsvcrtAtoi(record));

            char* field = colon + 1;
            colon = strchr(field, ':');
            if (colon == nullptr)
            {
                break;
            }
            *colon = '\0';
            info.MaxPlayers = MsvcrtAtoi(field);

            field = colon + 1;
            colon = strchr(field, ':');
            if (colon == nullptr)
            {
                break;
            }
            *colon = '\0';
            info.Password = (unsigned char)(MsvcrtAtoi(field) != 0);

            field = colon + 1;
            colon = strchr(field, ':');
            if (colon == nullptr)
            {
                break;
            }
            *colon = '\0';
            info.AllowPvp = (unsigned char)(MsvcrtAtoi(field) != 0);

            field = colon + 1;
            colon = strchr(field, ':');
            if (colon == nullptr)
            {
                break;
            }
            *colon = '\0';
            info.AllowNewPlayers = (unsigned char)(MsvcrtAtoi(field) != 0);

            field = colon + 1;
            colon = strchr(field, ':');
            if (colon == nullptr)
            {
                break;
            }
            *colon = '\0';
            info.ServerSig = field;

            info.ID = (unsigned int)MsvcrtAtoi(colon + 1);
            if (info.ID == 0xffffffff)
            {
                break;
            }

            // Always true here, tested all the same.
            if (info.AddressValid != 0 && info.SessionValid != 0)
            {
                bool known = false;
                for (size_t serverIndex = 0; serverIndex < m_Servers.size(); ++serverIndex)
                {
                    ServerInfo const& server = m_Servers[serverIndex];
                    if (server.ID == info.ID && server.ServerSig == info.ServerSig)
                    {
                        known = true;
                        break;
                    }
                }
                if (!known)
                {
                    m_Servers.push_back(info);
                    m_ServerListChanged = 1;
                }
            }

            if (info.ServerSig.empty())
                continue;

            ServerInfo* match = nullptr;
            for (size_t serverIndex = 0; serverIndex < m_Servers.size(); ++serverIndex)
            {
                ServerInfo& server = m_Servers[serverIndex];
                if (server.ServerSig == info.ServerSig && server.ID == info.ID)
                {
                    match = &server;
                    break;
                }
            }
            if (match != nullptr && match->Lan == 0)
            {
                m_PendingDirectServers.push_back(info);
            }
        } while (false);
    }
    return 0;
}

// The reply data, when present, is "AllowPvp:AllowNewPlayers:Version:ID:ServerSig:" followed
// by a wide string that becomes Description; a missing ':' or an ID of -1 drops the reply.
// Retail: 0x005accd0
void CLoginMgr::OnAddHost(_DPNMSG_ENUM_HOSTS_RESPONSE* response)
{
    DPN_APPLICATION_DESC const* desc = response->pApplicationDescription;

    // The original spells the ServerInfo default inline.
    ServerInfo info;
    info.Port = 0;
    info.AddressValid = 1;
    info.Ping = (int)response->dwRoundTripLatencyMS;
    if (desc->dwCurrentPlayers != 0)
    {
        info.PlayerCount = (int)(desc->dwCurrentPlayers - 1);
    }
    else
    {
        info.PlayerCount = 0;
    }
    info.MaxPlayers = (int)(desc->dwMaxPlayers - 1);
    info.SessionValid = 2;
    info.LastResponseTime = (int)timeGetTime();
    info.Version = 0;
    if (response->pvUserContext == nullptr)
    {
        info.Lan = 1;
    }
    info.Name = desc->pwszSessionName;

    // The data type goes in and out through the same dword for both lookups. The HRESULTs are
    // not read.
    wchar_t hostName[0x400];
    DWORD size = sizeof(hostName);
    DWORD dataType = DPNA_DATATYPE_STRING;
    response->pAddressSender->GetComponentByName(L"hostname", hostName, &size, &dataType);
    info.Address = hostName;

    char addressText[0x80];
    sprintf(addressText, "%S", info.Address.c_str());
    info.IpAddress = (int)ntohl(inet_addr(addressText));

    DWORD portValue = 0;
    size = sizeof(portValue);
    response->pAddressSender->GetComponentByName(L"port", &portValue, &size, &dataType);
    info.Port = portValue;

    // DPNSESSION_REQUIREPASSWORD (0x80).
    info.Password = (unsigned char)((desc->dwFlags >> 7) & 1);

    char* data = static_cast<char*>(response->pvResponseData);
    if (data != nullptr)
    {
        char* colon = strchr(data, ':');
        if (colon == nullptr)
        {
            return;
        }
        *colon = '\0';
        info.AllowPvp = (unsigned char)(MsvcrtAtoi(data) != 0);

        char* field = colon + 1;
        colon = strchr(field, ':');
        if (colon == nullptr)
        {
            return;
        }
        *colon = '\0';
        info.AllowNewPlayers = (unsigned char)(MsvcrtAtoi(field) != 0);

        field = colon + 1;
        colon = strchr(field, ':');
        if (colon == nullptr)
        {
            return;
        }
        *colon = '\0';
        info.Version = (unsigned int)MsvcrtAtoi(field);

        field = colon + 1;
        colon = strchr(field, ':');
        if (colon == nullptr)
        {
            return;
        }
        *colon = '\0';
        info.ID = (unsigned int)MsvcrtAtoi(field);

        field = colon + 1;
        colon = strchr(field, ':');
        if (colon == nullptr)
        {
            return;
        }
        *colon = '\0';
        info.ServerSig = field;
        info.Description = reinterpret_cast<wchar_t const*>(colon + 1);
    }

    if (info.ID == 0xffffffff)
    {
        return;
    }

    RemovePendingDirect(info);
    RemoveRetryDirect(info);

    for (size_t serverIndex = 0; serverIndex < m_Servers.size(); ++serverIndex)
    {
        ServerInfo& server = m_Servers[serverIndex];
        if (server.ServerSig != info.ServerSig || server.ID != info.ID)
            continue;

        // Refresh the known entry. Address, Port, IpAddress, ServerSig and ID are left as they
        // are.
        server.AllowPvp = info.AllowPvp;
        server.AllowNewPlayers = info.AllowNewPlayers;
        server.Password = info.Password;
        server.Description = info.Description;
        server.Name = info.Name;
        server.PlayerCount = info.PlayerCount;
        server.MaxPlayers = info.MaxPlayers;
        server.ResponseCount = server.ResponseCount + 1;
        // Unsigned minimum.
        if ((unsigned int)info.Ping < (unsigned int)server.Ping)
        {
            server.Ping = info.Ping;
        }
        server.MissedPingCount = 0;
        server.LastResponseTime = info.LastResponseTime;
        server.Version = info.Version;
        server.Lan = info.Lan;
        m_ServerListChanged = 1;
        server.EnumInFlight = 0;
        return;
    }

    // Always true here, tested all the same; the second search, with the terms the other way
    // round, cannot find what the first one missed.
    if (info.AddressValid == 0 || info.SessionValid == 0)
        return;

    for (size_t serverIndex = 0; serverIndex < m_Servers.size(); ++serverIndex)
    {
        ServerInfo const& server = m_Servers[serverIndex];
        if (server.ID == info.ID && server.ServerSig == info.ServerSig)
        {
            return;
        }
    }
    m_Servers.push_back(info);
    m_ServerListChanged = 1;
}

// Retail: 0x005a9990
int CLoginMgr::Connect(bool disconnectFirst)
{
    // The original builds and destroys unused copies of Name and Address here.
    if (disconnectFirst && m_ConnectedFlag && GetPlayerConnectionID() != 0)
    {
        g_Server->DisConnect(GetPlayerConnectionID(), FLConnection::NONE);
        g_ServerDisconnected = false;
        g_ServerConnected = false;
        m_ConnectedFlag = 0;
        m_LoginResponse = 0;
        m_CharacterInfoArrived = 0;
        Characters.Free();
        m_CharacterSelectResponse = 0;
    }

    m_ConnectedFlag = 0;

    char address[0x400];
    if (SinglePlayer())
    {
        g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s", g_LoginMgrSource, 0x15f,
              "Starting single player game.\n");
        SetupSinglePlayer();        // its result is not read
        sprintf(address, "%s", "localpass");
    }
    else
    {
        // The original formats the notice, the address and the port list with unbounded sprintf
        // calls; a list server's name, address or port list can be longer than the buffers. Here
        // the notice is cut, and there is no connect when the address does not fit.
        char notice[0x2000];
        _snprintf(notice, sizeof(notice) - 1, "MP Connect: Server %S, IP %S\n",
                  m_CurrentServer.Name.c_str(), m_CurrentServer.Address.c_str());
        notice[sizeof(notice) - 1] = '\0';
        g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s", g_LoginMgrSource, 0x165, notice);

        size_t const room = sizeof(address) - 1;
        int written = _snprintf(address, room, "tcpip, %S:", m_CurrentServer.Address.c_str());
        if (written < 0)
            return 0;
        size_t used = (size_t)written;
        address[used] = '\0';
        if (m_CurrentServer.Port != 0)
        {
            written = _snprintf(address + used, room - used, "%u", m_CurrentServer.Port);
            if (written < 0)
                return 0;
            used += (size_t)written;
            address[used] = '\0';
        }
        else
        {
            std::vector<unsigned int>::const_iterator it = m_CurrentServer.Ports.begin();
            while (it != m_CurrentServer.Ports.end())
            {
                written = _snprintf(address + used, room - used, "%u", *it);
                if (written < 0)
                    return 0;
                used += (size_t)written;
                address[used] = '\0';
                ++it;
                if (it == m_CurrentServer.Ports.end())
                {
                    break;
                }
                if (used + 1 >= room)
                    return 0;
                address[used] = ',';
                ++used;
                address[used] = '\0';
            }
        }
    }

    // A null pointer when the password is empty, not L"".
    unsigned short* password = nullptr;
    if (!m_ServerPassword.empty())
    {
        password = reinterpret_cast<unsigned short*>(const_cast<wchar_t*>(m_ServerPassword.c_str()));
    }
    g_Server->Connect(address, password);

    return WaitForServerResponse(&m_ConnectedFlag, 5.0f, 60.0f);
}

// Called by IClientImpl::OnConnect after it sets g_ServerConnected.
// Retail: 0x005a9c10
void CLoginMgr::OnConnectResponse(unsigned int clientID)
{
    SetPlayerConnectionID(clientID);
    m_ConnectedFlag = 1;
}

// Retail: 0x005aa210
bool CLoginMgr::SetupSinglePlayer()
{
    if (m_ConnectedFlag)
    {
        return false;
    }

    m_CurrentServer.Address = L"localpass";
    m_CurrentServer.IpAddress = -1;
    m_CurrentServer.AddressValid = 1;
    m_CurrentServer.Ping = 0;
    m_CurrentServer.PlayerCount = 0;
    m_CurrentServer.MaxPlayers = 1;
    m_CurrentServer.SessionValid = 2;
    m_CurrentServer.Version = g_ClientGlobals.PackedVersion;
    m_CurrentServer.Name = L"";
    m_CurrentServer.Description = L"";

    ResetServerLists();
    return true;
}

// Retail: 0x005aa440
bool CLoginMgr::Logout()
{
    if (GetPlayerConnectionID() == 0)
        return true;

    g_Server->DisConnect(GetPlayerConnectionID(), FLConnection::NONE);
    g_ServerDisconnected = false;
    g_ServerConnected = false;
    m_ConnectedFlag = 0;
    m_LoginResponse = 0;
    m_CharacterInfoArrived = 0;
    Characters.Free();
    m_CharacterSelectResponse = 0;
    return true;
}

// Retail: 0x005aa510
int CLoginMgr::Login()
{
    if (!m_ConnectedFlag)
    {
        return 0;
    }

    m_LoginResponse = 0;

    LoginInfo info = {};
    info.CreateFlag = m_CreateAccount;
    wcsncpy(info.AccountName, m_LoginName.c_str(), 0x28);
    wcsncpy(info.Password, m_LoginPassword.c_str(), 0x10);
    info.AccountName[0x27] = L'\0';
    info.Password[0x0f] = L'\0';
    g_Server->Login(info, GetPlayerConnectionID());

    int const result = WaitForServerResponse(&m_LoginResponse, 5.0f, 60.0f);
    if (result != SERVER_WAIT_ANSWERED || m_LoginStatus != LOGIN_ACCEPTED)
    {
        return 0;
    }

    if (!SinglePlayer())
    {
        SaveLogin();                // result ignored
        return result;
    }

    if (g_Server == nullptr)
    {
        return result;
    }

    // ReqDifficultyScale: 0 under "+G", else PERF_SLOT_DIFFICULTY_SCALE.
    float const scale = g_CommandLineG ? 0.0f : GetPerfOptionSlot(PERF_SLOT_DIFFICULTY_SCALE);
    g_Server->ReqDifficultyScale(scale, GetPlayerConnectionID());
    return result;
}

// IClientImpl::SendServerLoginResponse passes both of its arguments on.
// Retail: 0x005aa660
void CLoginMgr::OnLoginResponse(unsigned int unused, unsigned char const* status)
{
    (void)unused;
    m_LoginStatus = (LoginStatus)*status;
    m_LoginResponse = 1;
}

// Retail: 0x005aa680
int CLoginMgr::RequestCharacterInfo()
{
    if (g_Server == nullptr)
    {
        return 0;
    }

    m_CharacterInfoArrived = 0;
    Characters.Free();
    g_Server->CharacterInfoReq(GetPlayerConnectionID(), false);
    return WaitForServerResponse(&m_CharacterInfoArrived, 5.0f, 60.0f);
}

// Retail: 0x005aa8f0
int CLoginMgr::DestroyCharacter(CharacterID const& charID)
{
    if (g_Server == nullptr)
    {
        return 0;
    }

    m_CharacterInfoArrived = 0;
    Characters.Free();
    g_Server->DestroyCharacter(charID, GetPlayerConnectionID());
    return WaitForServerResponse(&m_CharacterInfoArrived, 5.0f, 60.0f);
}

// Retail: 0x005aa750
int CLoginMgr::CreateNewCharacter(CreateCharacterInfo const& info)
{
    if (g_Server == nullptr)
    {
        return 0;
    }

    m_CharacterInfoArrived = 0;
    Characters.Free();
    g_Server->CreateNewCharacter(info, GetPlayerConnectionID());
    int result = WaitForServerResponse(&m_CharacterInfoArrived, 5.0f, 60.0f);

    // No answer, or an answer that brought characters -> the wait's result.
    if (m_CharacterInfoArrived == 0 || Characters.GetHead() != nullptr)
    {
        return result;
    }

    if (g_Server == nullptr)
    {
        return 0;
    }

    // RequestCharacterInfo's body again; its success becomes a refusal.
    m_CharacterInfoArrived = 0;
    Characters.Free();
    g_Server->CharacterInfoReq(GetPlayerConnectionID(), false);
    result = WaitForServerResponse(&m_CharacterInfoArrived, 5.0f, 60.0f);
    if (result == SERVER_WAIT_ANSWERED)
    {
        result = SERVER_WAIT_NAME_REFUSED;
    }
    return result;
}

// Retail: 0x005aaca0
CharacterSet::CharacterInfo* CLoginMgr::CharacterAt(int index)
{
    MetaNode<CharacterSet::CharacterInfo>* node = nullptr;
    int count = 0;
    while (Characters.Traverse(node, true))
    {
        if (count == index)
        {
            return node->Data;
        }
        count = count + 1;
    }
    return nullptr;
}

// ResetServerLists, then three flags.
// Retail: 0x005a9300
void CLoginMgr::Reset()
{
    ResetServerLists();
    m_LoginResponse = 0;
    m_CharacterInfoArrived = 0;
    m_CharacterSelectResponse = 0;
}

// Retail: 0x005abc80
void CLoginMgr::ResetServerLists()
{
    CancelEnums();
    m_Servers.clear();
    m_PendingDirectServers.clear();
    m_RetryDirectServers.clear();
    m_InFlightDirectEnums = 0;

    // EnumInFlight is cleared on the source entry before it is copied.
    for (size_t index = 0; index < m_DirectServers.size(); ++index)
    {
        m_DirectServers[index].EnumInFlight = 0;
        m_PendingDirectServers.push_back(m_DirectServers[index]);
    }
}

// Retail: 0x005ac710
bool CLoginMgr::AddDirectServer(char const* hostPort)
{
    if (hostPort == nullptr)
        return false;
    char* const copy = _strdup(hostPort);
    if (copy == nullptr)
        return false;

    // No ':' still returns true.
    char* const colon = strrchr(copy, ':');
    if (colon != nullptr)
    {
        *colon = '\0';
        char const* const portText = colon + 1;
        wchar_t host[0x400];
        mbstowcs(host, copy, 0x400);

        ServerInfo entry;
        entry.Address.assign(host, wcslen(host));
        entry.IpAddress = (int)ntohl(inet_addr(copy));
        unsigned const port = (unsigned)MsvcrtAtoi(portText);
        entry.Ports.push_back(port);
        m_DirectServers.push_back(entry);
    }

    free(copy);
    return true;
}

// Retail: 0x005abc40
IGunConnection::ConnectStatus CLoginMgr::GetGunStatus()
{
    if (m_Gun == nullptr)
    {
        return IGunConnection::STATUS_DISCONNECTED;
    }
    return m_Gun->GetStatus();
}

// Retail: 0x005abc60
void CLoginMgr::DestroyGun()
{
    if (m_Gun != nullptr)
    {
        delete m_Gun;
        m_Gun = nullptr;
    }
}

// Retail: 0x005abdb0
ServerInfo* CLoginMgr::FindServer(unsigned int id)
{
    for (size_t index = 0; index < m_Servers.size(); ++index)
    {
        if (m_Servers[index].ID == id)
        {
            return &m_Servers[index];
        }
    }
    return nullptr;
}

// Retail: 0x005a9c30
bool CLoginMgr::SetCurrentServer(ServerInfo const& server)
{
    if (server.AddressValid == 0 || server.SessionValid == 0)
        return false;
    m_CurrentServer = server;
    return true;
}

// Retail: 0x005ab4c0
bool CLoginMgr::CreateGun()
{
    if (g_InternetServerList == 0 || m_Gun != nullptr)
        return true;

    // The same application GUID CDPServer hosts with.
    GUID guid = {0xa690f026, 0x26f0, 0x4e57, {0xac, 0xa0, 0xec, 0xf8, 0x68, 0xe4, 0x8d, 0x21}};
    // No cd-key.
    m_Gun = new CGunWrapper("..\\exe\\gundll.dll", guid, m_ListServerHost.c_str(),
                          m_ListServerPort, nullptr);
    m_ServerListPage = 0;
    return true;
}

// Retail: 0x005ac240
bool CLoginMgr::RequestServerList()
{
    if (m_Gun != nullptr && m_Gun->GetBrowser() != nullptr &&
        m_Gun->GetStatus() == IGunConnection::STATUS_CONNECTED)
    {
        m_ServerListRequestPending = 0;
        if (m_ServerListPage != 0)
            return false;
        m_Gun->GetBrowser()->RequestPage(SERVER_LIST_VIEW_ID, 0, 0, 0, 0);
        ++m_ServerListPage;
        return true;
    }
    m_ServerListRequestPending = 1;
    return false;
}

// Helpers local to this file.
namespace
{
    // The two lookups PingServers spells inline: the list-server entry with entry's ServerSig
    // and ID, or null. Only asked when that ServerSig is not empty.
    ServerInfo* FindServerByKey(std::vector<ServerInfo>& servers, ServerInfo const& entry)
    {
        for (size_t index = 0; index < servers.size(); ++index)
        {
            if (servers[index].ServerSig == entry.ServerSig && servers[index].ID == entry.ID)
                return &servers[index];
        }
        return nullptr;
    }

    // The match RemovePendingDirect / RemoveRetryDirect share.
    bool IsSameDirectServer(ServerInfo const& entry, ServerInfo const& server)
    {
        if (!entry.ServerSig.empty() && entry.ServerSig == server.ServerSig &&
            entry.ID == server.ID)
            return true;
        if (entry.Port != 0 && entry.Address == server.Address && entry.Port == server.Port)
            return true;
        return false;
    }
} // namespace

// Retail: 0x005ac2b0
void CLoginMgr::PingServers()
{
    // CDPClient::m_EnumHostsHandle read directly.
    if (g_EnumerateLanHosts != 0 && m_EnumHostsHandle == 0)
        EnumerateHosts();

    DWORD const now = timeGetTime();
    // A LAN entry silent for more than 5 s shows no ping; past 30 s it is dropped.
    size_t index = 0;
    while (index < m_Servers.size())
    {
        ServerInfo& entry = m_Servers[index];
        unsigned long const age = now - (unsigned long)entry.LastResponseTime;
        if (entry.Lan != 0 && age > 5000)
        {
            bool const drop = age > 30000;
            entry.Ping = SERVER_PING_NO_ANSWER;
            m_ServerListChanged = 1;
            if (drop)
            {
                m_Servers.erase(m_Servers.begin() + index);
                m_ServerListChanged = 1;
                continue;
            }
        }
        ++index;
    }

    if (m_ServerListPage != 0)
        return;

    // Direct servers whose enumeration has run for a second. Under five tries they go to
    // m_RetryDirectServers; after that their list-server twin (if any) shows no ping. Either way
    // they leave m_PendingDirectServers and the in-flight count drops.
    index = 0;
    while (index < m_PendingDirectServers.size())
    {
        ServerInfo& entry = m_PendingDirectServers[index];
        if (entry.EnumInFlight == 0 ||
            now - (unsigned long)entry.LastResponseTime < 1000)
        {
            ++index;
            continue;
        }
        if ((unsigned)entry.EnumAttempts < 5)
        {
            entry.EnumInFlight = 0;
            m_RetryDirectServers.push_back(entry);
        }
        else
        {
            ServerInfo* const twin =
                entry.ServerSig.empty() ? nullptr : FindServerByKey(m_Servers, entry);
            if (twin != nullptr)
            {
                twin->Ping = SERVER_PING_NO_ANSWER;
                m_ServerListChanged = 1;
            }
        }
        m_PendingDirectServers.erase(m_PendingDirectServers.begin() + index);
        --m_InFlightDirectEnums;
    }

    if (m_InFlightDirectEnums >= 5)
        return;

    // m_PendingDirectServers drained -> every retry goes back into it, its list-server twin
    // showing "????".
    if (m_PendingDirectServers.empty() && !m_RetryDirectServers.empty())
    {
        for (size_t retry = 0; retry < m_RetryDirectServers.size(); ++retry)
        {
            ServerInfo& entry = m_RetryDirectServers[retry];
            entry.EnumInFlight = 0;
            m_PendingDirectServers.push_back(entry);
            ServerInfo* const twin =
                entry.ServerSig.empty() ? nullptr : FindServerByKey(m_Servers, entry);
            if (twin != nullptr)
            {
                twin->Ping = SERVER_PING_PENDING;
                m_ServerListChanged = 1;
            }
        }
        m_RetryDirectServers.clear();
    }

    // Start an enumeration on every port of each idle entry until five are in flight.
    size_t const end = m_PendingDirectServers.size();
    for (index = 0; index < end; ++index)
    {
        ServerInfo& entry = m_PendingDirectServers[index];
        if (entry.EnumInFlight != 0)
            continue;
        bool started = false;
        for (size_t portIndex = 0; portIndex < entry.Ports.size(); ++portIndex)
        {
            if (EnumerateHost(entry.Address.c_str(), entry.Ports[portIndex], 2, 0, 0))
                started = true;
        }
        if (started)
        {
            ++m_InFlightDirectEnums;
            entry.EnumInFlight = 1;
        }
        entry.LastResponseTime = (int)timeGetTime();
        ++entry.EnumAttempts;
        if (m_InFlightDirectEnums >= 5)
            return;
    }
}

// Retail: 0x005ac9d0
bool CLoginMgr::PumpServerList()
{
    if (m_Gun != nullptr && m_Gun->GetConnection() != nullptr)
    {
        m_Gun->GetConnection()->DispatchQueue(static_cast<Gun2::IGUNQueueRead*>(this));
        m_Gun->Update();
    }
    DispatchMsgs(0xffffffff);
    PingServers();

    // The last time the page was told to refresh.
    static DWORD lastRefreshTime = 0;
    bool refresh = false;
    if (m_ServerListChanged != 0 && timeGetTime() - lastRefreshTime >= 1000)
    {
        refresh = true;
        m_ServerListChanged = 0;
        lastRefreshTime = timeGetTime();
    }
    return refresh;
}

// Retail: 0x005aca40
void CLoginMgr::GetFilteredServers(std::vector<ServerInfo*>& out, ServerCompareFn compare,
                                   CServerFilter const* filter)
{
    out.clear();
    size_t const count = m_Servers.size();
    out.reserve(count);
    for (size_t index = 0; index < count; ++index)
    {
        ServerInfo* const server = &m_Servers[index];
        if (filter == nullptr || filter->Match(*server))
            out.push_back(server);
    }
    // VC6's std::sort as Vc6Sort.h reimplements it, so that servers with equal keys keep the
    // original's order.
    if (compare != nullptr)
        Vc6Sort::Sort(out.data(), out.data() + out.size(), compare);
}

// Retail: 0x005ac010
void CLoginMgr::RemovePendingDirect(ServerInfo const& server)
{
    for (size_t index = 0; index < m_PendingDirectServers.size(); ++index)
    {
        ServerInfo const& entry = m_PendingDirectServers[index];
        if (entry.EnumInFlight != 0 && IsSameDirectServer(entry, server))
        {
            m_PendingDirectServers.erase(m_PendingDirectServers.begin() + index);
            --m_InFlightDirectEnums;
            return;
        }
    }
}

// Retail: 0x005abde0
void CLoginMgr::RemoveRetryDirect(ServerInfo const& server)
{
    for (size_t index = 0; index < m_RetryDirectServers.size(); ++index)
    {
        if (IsSameDirectServer(m_RetryDirectServers[index], server))
        {
            m_RetryDirectServers.erase(m_RetryDirectServers.begin() + index);
            return;
        }
    }
}

// Retail: 0x005a9950
bool CLoginMgr::IsKnownLogin(ServerInfo const& server) const
{
    return m_Logins.Contains(server.ID);
}

// Retail: 0x005a9970
unsigned int CLoginMgr::GetLoginTime(ServerInfo const& server)
{
    return m_Logins.GetTime(server.ID);
}

// An unbounded wcscpy into the 24-character buffer, as in the original.
// Retail: 0x005ab3e0
void CLoginMgr::SetSelectCharacterName(wchar_t const* name)
{
    wcscpy(m_SelectCharacterName, name);
}

// The original has no end-of-list test: after the tail (or on an empty list) it reads the null
// node's data and faults. Here the end of the list returns null, as in FindCharacterByID.
// Retail: 0x005aad30
CharacterSet::CharacterInfo* CLoginMgr::FindCharacterByName(wchar_t const* name)
{
    MetaNode<CharacterSet::CharacterInfo>* node = nullptr;
    while (Characters.Traverse(node, true))
    {
        if (wcscmp(node->Data->Name.c_str(), name) == 0)
        {
            return node->Data;
        }
    }
    return nullptr;
}

// Retail: 0x005aace0
CharacterSet::CharacterInfo* CLoginMgr::FindCharacterByID(CharacterID const& charID)
{
    MetaNode<CharacterSet::CharacterInfo>* node = nullptr;
    while (Characters.Traverse(node, true))
    {
        if (node->Data->ID == charID)
        {
            return node->Data;
        }
    }
    return nullptr;
}

// The first record with IsRestart set.
// Retail: 0x005aad80
CharacterSet::CharacterInfo* CLoginMgr::FindRestartCharacter()
{
    MetaNode<CharacterSet::CharacterInfo>* node = nullptr;
    while (Characters.Traverse(node, true))
    {
        if (node->Data->IsRestart != 0)
        {
            return node->Data;
        }
    }
    return nullptr;
}

// The first record with IsAutoSave set.
// Retail: 0x005aadb0
CharacterSet::CharacterInfo* CLoginMgr::FindAutoSaveCharacter()
{
    MetaNode<CharacterSet::CharacterInfo>* node = nullptr;
    while (Characters.Traverse(node, true))
    {
        if (node->Data->IsAutoSave != 0)
        {
            return node->Data;
        }
    }
    return nullptr;
}

// Retail: 0x005aade0
bool CLoginMgr::ReloadFactions()
{
    m_Factions.clear();
    // Its result is not read.
    NewChar::g_TheDB->ForEachFaction(PushFactionRecord, &m_Factions);
    return true;
}

// Retail: 0x005ab0e0
std::vector<NewCharFaction>& CLoginMgr::GetFactions()
{
    return m_Factions;
}

// Reached from ComputeInitialEnvironment (the [Login] auto-login).
// Retail: 0x005ab0f0
bool CLoginMgr::SelectAutoCharacter()
{
    MetaNode<CharacterSet::CharacterInfo>* found = nullptr;
    MetaNode<CharacterSet::CharacterInfo>* node = nullptr;
    while (Characters.Traverse(node, true))
    {
        if (!SinglePlayer())
        {
            if (_wcsicmp(node->Data->Name.c_str(), m_SelectCharacterName) != 0)
            {
                continue;
            }
            found = node;
            break;
        }

        // Single player: [Login] char = "AutoSave" picks the first autosave
        // record.
        if (_wcsicmp(m_SelectCharacterName, L"AutoSave") == 0)
        {
            if (node->Data->IsAutoSave == 0)
            {
                continue;
            }
            found = node;
            break;
        }

        // Otherwise the first record with the name is kept unless it is an autosave and a
        // later non-autosave record matches.
        if (_wcsicmp(node->Data->Name.c_str(), m_SelectCharacterName) != 0)
        {
            continue;
        }
        if (found != nullptr)
        {
            if (found->Data->IsAutoSave == 0)
            {
                continue;
            }
            if (node->Data->IsAutoSave != 0)
            {
                continue;
            }
        }
        found = node;
    }

    if (found == nullptr)
    {
        return false;
    }
    return SelectCharacter(found->Data);
}

// Retail: 0x005ab1f0
bool CLoginMgr::SelectCharacterByID(CharacterID const& charID)
{
    MetaNode<CharacterSet::CharacterInfo>* node = nullptr;
    while (Characters.Traverse(node, true))
    {
        if (node->Data->ID == charID)
        {
            return SelectCharacter(node->Data);
        }
    }
    return SelectCharacter(nullptr);
}

// Retail: 0x005ab250
bool CLoginMgr::SelectCharacter(CharacterSet::CharacterInfo* info)
{
    if (info == nullptr)
    {
        return false;
    }
    // The original asks the server for any record; here a record whose base, system or ship the
    // client does not have is not selected, just as a missing one is not.
    if (!IsCharacterInfoPlayable(info))
    {
        return false;
    }
    m_CharacterSelectResponse = 0;
    g_Server->CharacterSelect(info->ID, GetPlayerConnectionID());
    WaitForServerResponse(&m_CharacterSelectResponse, 5.0f, 60.0f);
    if (m_CharacterSelectResponse == 0)
    {
        return false;
    }
    // The record, its name included, into the player globals.
    ApplyCharacterSelectEquipFields(info);
    return true;
}

// Reached from IClientImpl::SendServerCharSelectVerified.
// Retail: 0x005ab380
void CLoginMgr::OnCharacterSelectResponse(ServerCharSelectVerifiedInfo const& response)
{
    m_CharacterSelectResponse = 1;
    NotifyCharacterSelectComplete(response);
}

// Retail: 0x005ab400
void CLoginMgr::SetListServerHost(char const* host)
{
    m_ListServerHost.assign(host, strlen(host));
}

// Retail: 0x005ab4b0
void CLoginMgr::SetListServerPort(unsigned int port)
{
    m_ListServerPort = port;
}

// Forwards to CDPClient::SetGUID.
// Retail: 0x005ac2a0
void CLoginMgr::SetAppGUID(GUID& guid)
{
    SetGUID(guid);
}

// The original also takes the command line and does not read it. The server module name goes
// to g_LocalServerDll, the rest into the context.
// Retail: 0x005a82d0
void CLoginMgr::LoadConfig(char const* iniPath)
{
    GUID appGUID;
    bool haveGUID = false;

    INIReader reader;
    reader.Open(iniPath, false);   // result not tested
    if (!reader.ReadHeader())
    {
        return;
    }

    do
    {
        if (reader.IsHeader("Freelancer"))
        {
            while (reader.ReadValue())
            {
                if (reader.IsValue("local_server"))
                {
                    char const* value = reader.GetValueString();
                    if (value != nullptr)
                    {
                        size_t length = strlen(value);
                        if (length >= 0x20)
                        {
                            length = 0x1f;
                        }
                        memcpy(g_LocalServerDll, value, length);
                        g_LocalServerDll[length] = '\0';
                    }
                }
                else if (reader.IsValue("AppGUID"))
                {
                    ParseGUID(reader.GetValueString(), &appGUID);
                    haveGUID = true;
                }
            }
        }
        else if (reader.IsHeader("ListServer"))
        {
            while (reader.ReadValue())
            {
                if (reader.IsValue("hostname"))
                {
                    SetListServerHost(reader.GetValueString());
                }
                else if (reader.IsValue("port"))
                {
                    // Read as a float and truncated to an integer.
                    SetListServerPort((unsigned int)(
                        (long long)reader.GetValueFloat(0)));
                }
            }
        }
        else if (reader.IsHeader("Login"))
        {
            while (reader.ReadValue())
            {
                if (reader.IsValue("name"))
                {
                    m_LoginName = std::wstring(reader.GetValueWstring());
                }
                else if (reader.IsValue("pwd"))
                {
                    m_LoginPassword = std::wstring(reader.GetValueWstring());
                }
                else if (reader.IsValue("char"))
                {
                    SetSelectCharacterName(reader.GetValueWstring());
                }
            }
        }
    } while (reader.ReadHeader());

    if (haveGUID)
    {
        SetAppGUID(appGUID);
    }
}
