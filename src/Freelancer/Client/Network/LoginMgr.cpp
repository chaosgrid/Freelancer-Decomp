// The login manager: server list enumeration and pinging, connecting and logging in, character
// lists and selection, the login history in the registry, and the IGUNQueueRead message reader.
//
// The class and its retail layout are described in LoginMgr.h.
//
// Retail: freelancer.exe, Client\LoginMgr.cpp.

#include "LoginMgr.h"
#include "Port/MsvcrtCompat.h" // MsvcrtAtoi/MsvcrtWtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates

#include "Core/Player.h" // ApplyCharacterSelectEquipFields (FUN_005ab250), IsCharacterInfoPlayable
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"   // ParseGUID
#include "Server/Pub.h"
#include "Server/IServer.h" // IServer
#include "DACOM/DACOM.h"         // FDUMP
#include "Core/Globals.h"       // g_Client.packedVersion (DAT_0067ecb8)
#include "Core/PerfOptions.h"  // GetPerfOptionSlot (FUN_005b3510)
#include "Space/PlayerSpawn.h"  // DAT_00673344
#include "Interface/ServerFilter.h" // ServerFilter::Match (GetFilteredServers)
#include "Core/RegKeyStack.h" // RegKeyStack (login history)
#include "Common/Vc6Sort.h"      // Vc6Sort::Sort (GetFilteredServers' inlined VC6 std::sort)

#include <algorithm>
#include <malloc.h>        // _alloca (ReadRegHexString)
#include <mmsystem.h>      // timeGetTime
#include <stdio.h>
#include <time.h>          // time (SaveLogin)
#include <stdlib.h>        // atoi, _wtoi, wcstombs (Read)
#include <string.h>
#include <wchar.h>

// inet_addr / ntohl (Read): declared by the winsock.h that windows.h pulls in
// (WIN32_LEAN_AND_MEAN is not defined in this build).
#pragma comment(lib, "ws2_32.lib")

// .data:0067e7b8 -- static initializer .text:005a81c0, atexit thunk LAB_005a81e0.
CLoginMgr g_LoginMgr;

bool g_ServerDisconnected = false; // DAT_0067ecbe
bool g_ServerConnected = false;    // DAT_0067ecbf

// Both 01 in the PE image; only TypeSelect's multiplayer pick writes them.
unsigned char g_EnumerateLanHosts = 1;   // DAT_00615b18
unsigned char g_InternetServerList = 1;  // DAT_00615b10

// Helpers local to this file.
namespace
{
    char const g_LoginMgrSource[] = "E:\\FL\\Scratch\\Source\\Client\\LoginMgr.cpp";

    // FUN_005b6640 (cdecl) -- a REG_SZ value of the top key, decoded by HexToWide into Out.
    // False when the value is missing, not REG_SZ, its size is -1, or the second read does
    // not return exactly the size the first one reported.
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

    // LAB_005aaee0 (cdecl) -- ForEachFaction's callback; the walk always goes on.
    bool __cdecl PushFactionRecord(unsigned /*NicknameId*/, NewCharFaction const* faction,
                                   void* context)
    {
        static_cast<std::vector<NewCharFaction>*>(context)->push_back(*faction);
        return true;
    }
} // namespace

// Inline in the CLoginMgr constructor for +0x94.
ServerInfo::ServerInfo()
    : ipAddress(-1)
    , port(0)
    , addressValid(0)
    , ping(SERVER_PING_PENDING)
    , lastResponseTime(0)
    , enumAttempts(0)
    , responseCount(0)
    , Field_0x3c(0)
    , enumInFlight(0)
    , lan(0)
    , missedPingCount(0)
    , playerCount(0)
    , maxPlayers(0)
    , version(0)
    , id(0)
    , password(0)
    , allowNewPlayers(1)
    , allowPvp(1)
    , sessionValid(0)
{
}

// FUN_00531050 (on +0x248, the map). +0x00 is not written by the CLoginMgr constructor; the
// retail object is static, so m_CurrentID starts at 0.
FLoginHistory::FLoginHistory()
    : m_CurrentID(0)
{
}

// FUN_005b6be0
bool FLoginHistory::Contains(unsigned int id) const
{
    return m_Records.find(id) != m_Records.end();
}

// FUN_005b6bd0 (operator[] FUN_005ad350).
FLoginRecord& FLoginHistory::GetRecord(unsigned int id)
{
    return m_Records[id];
}

// FUN_005b6c40 -- the key pointer is the history object, i.e. &m_CurrentID.
void FLoginHistory::SetTime(unsigned int timeValue)
{
    m_Records[m_CurrentID].time = timeValue;
}

// FUN_005b6c60 -- the same key as SetTime; the argument is never read.
unsigned int FLoginHistory::GetTime(unsigned int ignoredID)
{
    (void)ignoredID;
    return m_Records[m_CurrentID].time;
}

// FUN_005b62a0 -- called from the CLoginMgr constructor.
bool FLoginHistory::Load()
{
    m_Records.clear();                                                   // FUN_005b6e80

    RegKeyStack keys;
    if (keys.Open(g_FreelancerRegKey, KEY_READ) == nullptr)
    {
        return true;
    }

    // Retail starts Id from an uninitialised stack slot (only the failed-"time" path writes it),
    // so a first record without a readable "id" is keyed by stack garbage. The port starts
    // from 0.
    unsigned int id = 0;
    for (int index = 1; ; ++index)
    {
        char name[0x2000];                                             // FUN_00402180
        _snprintf(name, 0x2000, "MP\\Logins\\Login%d", index);

        if (keys.Open(name, KEY_READ) == nullptr)
        {
            break;
        }

        // REG_DWORD as is, REG_SZ through atoi, anything else (or a failed read) keeps the
        // previous Id.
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

        // Retail inserts {Id, FLoginRecord()} separately before each of the two reads.
        std::map<unsigned int, FLoginRecord>::iterator node =
            m_Records.insert(std::make_pair(id, FLoginRecord())).first;
        ReadRegHexString(keys, node->second.account, "account");

        node = m_Records.insert(std::make_pair(id, FLoginRecord())).first;
        ReadRegHexString(keys, node->second.password, "password");

        // Anything but REG_DWORD / REG_SZ (or a failed read) stores 0.
        size = 0x20;
        BYTE timeData[0x20];
        if (RegQueryValueExA(keys.Top(), "time", nullptr, &type, timeData, &size) == ERROR_SUCCESS &&
            (type == REG_DWORD || type == REG_SZ))
        {
            unsigned int const timeValue =
                type == REG_DWORD ? *reinterpret_cast<unsigned int const*>(timeData)
                                  : (unsigned int)MsvcrtAtoi(reinterpret_cast<char const*>(timeData));
            m_Records[id].time = timeValue;
        }
        else
        {
            m_Records[id].time = 0;
        }

        keys.PopClose();                                               // FUN_00568810
    }
    return true;
}

// FUN_005b67e0 -- called by CLoginMgr::SaveLogin.
bool FLoginHistory::Save()
{
    RegKeyStack keys;
    if (keys.Create(g_FreelancerRegKey, 0x2001f) == nullptr ||
        keys.Create("MP\\Logins", 0x2001f) == nullptr)
    {
        return true;
    }

    char name[0x2000];                                                 // FUN_00402180
    int index = 1;
    for (std::map<unsigned int, FLoginRecord>::iterator it = m_Records.begin(); it != m_Records.end();
         ++it, ++index)
    {
        _snprintf(name, 0x2000, "Login%d", index);
        // A record whose key cannot be created is skipped (its index is still used up).
        if (keys.Create(name, 0x2001f) == nullptr)
        {
            continue;
        }

        DWORD idValue = it->first;
        RegSetValueExA(keys.Top(), "id", 0, REG_DWORD, reinterpret_cast<BYTE const*>(&idValue), 4);

        char accountHex[0x400];
        WideToHex(it->second.account.c_str(), accountHex);
        keys.SetString("account", accountHex);                         // FUN_005b6b90

        // Retail spells this REG_SZ write inline.
        char passwordHex[0x400];
        WideToHex(it->second.password.c_str(), passwordHex);
        keys.SetString("password", passwordHex);

        DWORD timeValue = it->second.time;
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

// .text:005a8be0
CLoginMgr::CLoginMgr()
    : m_ConnectTimeout(90.0f)            // DAT_005e64c0
    , m_ConnectedFlag(0)
    , m_LoginName(L"SinglePlayer")    // .rdata:005e3094
    , m_CreateAccount(0)
    , m_LoginTimeout(50000.0f)         // DAT_005e64c4
    , m_LoginResponse(0)
    , m_LoginStatus(5)
    , Field_0x1c8(0)
    , m_SaveFailureCount(0)
    , m_CharacterInfoTimeout(3000.0f)          // DAT_005e64c8
    , m_CharacterInfoArrived(0)
    , m_CharacterSelectTimeout(3000.0f)          // DAT_005e64cc
    , m_CharacterSelectResponse(0)
    , m_ListServerHost("FLListServer2") // .rdata:005e650c
    , m_ListServerPort(0x708a)
    , m_Gun(nullptr)
    , m_ServerListChanged(0)
    , m_ServerListPage(0)
    , m_ServerListRequestPending(0)
    , m_InFlightDirectEnums(0)
{
    m_SelectCharacterName[0] = L'\0';
    m_Logins.Load();                  // FUN_005b62a0
    // Field_0x1c8 / SaveFailureCount: the constructor does not write them; the retail object
    // is static and therefore zero-initialised.
}

// .text:005a9440
bool CLoginMgr::SaveLogin()
{
    // Retail copies the Address and password into locals that are never read.
    std::wstring const unusedAddress = GetCurrentServer().address;
    std::wstring const account = GetLoginName();                       // FUN_005a96b0
    std::wstring const unusedPassword = GetLoginPassword();            // FUN_005a9800
    (void)unusedAddress;
    (void)unusedPassword;

    m_Logins.GetRecord(GetCurrentServer().id);                           // result unused
    m_Logins.m_CurrentID = GetCurrentServer().id;
    m_Logins.m_Records[m_Logins.m_CurrentID].account = account;
    m_Logins.SetTime((unsigned int)time(nullptr));
    return m_Logins.Save();
}

// .text:005a96b0
std::wstring CLoginMgr::GetLoginName() const
{
    return m_LoginName;
}

// .text:005a9800
std::wstring CLoginMgr::GetLoginPassword() const
{
    return m_LoginPassword;
}

// .text:005684a0 (RET 4) -- ServerInfo's copy constructor inlined on +0x94.
ServerInfo CLoginMgr::GetCurrentServer() const
{
    return m_CurrentServer;
}

// .text:005a9040 (the atexit thunk) / .text:005a8f20 (deleting destructor). Member
// destructors and ~CDPClient follow implicitly in the retail order.
CLoginMgr::~CLoginMgr()
{
    ResetServerLists();          // FUN_005abc80
    m_LoginResponse = 0;
    m_CharacterInfoArrived = 0;
    m_CharacterSelectResponse = 0;
}

// .text:005ab590 (Gun2::IGUNQueueRead slot 0) -- the list server's server-list reply 0x7204.
// A non-empty page asks the browser for the next one; each entry is appended to Servers when no
// entry with the same Id and +0x64 key is there yet, and copied into +0x160 when its key is
// non-empty and the matching Servers entry has +0x3e clear. Every path returns 0.
long __stdcall CLoginMgr::Read(Gun2::GUNQueueMessage* message)
{
    Gun2::GUNPageRes* body = static_cast<Gun2::GUNPageRes*>(message->body);
    unsigned long const type = body->type;
    if ((type & 0xf00) != 0x200 || (type & 0xff000) != 0x7000 || type != 0x7204)
    {
        return 0;
    }

    Gun2::GUNServerRow** entries = nullptr;
    unsigned long entryCount = 0;
    if (body->ready != 0)
    {
        entryCount = body->rowCount;
        entries = body->rows;
    }
    if (body->ready != 0 && entryCount > 0)
    {
        unsigned int const page = m_ServerListPage;
        m_ServerListPage = page + 1;
        m_Gun->GetBrowser()->RequestPage(0x65, page, 0, 0, 0);
    }
    else
    {
        m_ServerListPage = 0;
    }

    for (unsigned long index = 0; index < entryCount; ++index)
    {
        Gun2::GUNServerRow* entry = entries[index];

        // Retail reads columns 1 to 5 of every row without a test (005ab76e..005ab899). The port
        // skips a row that the list server sent with fewer than six columns.
        if (entry == nullptr || entry->columnCount < 6 || entry->name == nullptr ||
            entry->description == nullptr || entry->version == nullptr ||
            entry->gameOpts == nullptr || entry->address == nullptr)
            continue;

        // Retail spells the ServerInfo default inline.
        ServerInfo info;
        info.addressValid = 1;
        info.maxPlayers = 1;
        info.sessionValid = 2;

        info.name = entry->name;
        info.description = entry->description;
        info.version = (unsigned int)MsvcrtWtoi(entry->version);
        info.address = entry->address;

        // Retail formats the address with an unbounded sprintf into 0x84 bytes (005ab877) and
        // converts the record into 0x400 bytes without a terminator when it is full. The port drops
        // an entry whose address or record does not fit, as it drops one that lacks a field.
        char addressText[0x84];
        int const addressLength =
            _snprintf(addressText, sizeof(addressText) - 1, "%S", info.address.c_str());
        if (addressLength < 0)
            continue;
        addressText[addressLength] = '\0';
        info.ipAddress = (int)ntohl(inet_addr(addressText));

        // "p1,p2,...:+0x88:password:+0x96:+0x95:+0x64:Id". Any missing ':' or an Id of -1 drops
        // the entry.
        char record[0x400];
        size_t const recordLength = wcstombs(record, entry->gameOpts, sizeof(record));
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
                info.ports.push_back((unsigned int)MsvcrtAtoi(comma + 1));
                comma = strrchr(record, ',');
            }
            info.ports.push_back((unsigned int)MsvcrtAtoi(record));

            char* field = colon + 1;
            colon = strchr(field, ':');
            if (colon == nullptr)
            {
                break;
            }
            *colon = '\0';
            info.maxPlayers = MsvcrtAtoi(field);

            field = colon + 1;
            colon = strchr(field, ':');
            if (colon == nullptr)
            {
                break;
            }
            *colon = '\0';
            info.password = (unsigned char)(MsvcrtAtoi(field) != 0);

            field = colon + 1;
            colon = strchr(field, ':');
            if (colon == nullptr)
            {
                break;
            }
            *colon = '\0';
            info.allowPvp = (unsigned char)(MsvcrtAtoi(field) != 0);

            field = colon + 1;
            colon = strchr(field, ':');
            if (colon == nullptr)
            {
                break;
            }
            *colon = '\0';
            info.allowNewPlayers = (unsigned char)(MsvcrtAtoi(field) != 0);

            field = colon + 1;
            colon = strchr(field, ':');
            if (colon == nullptr)
            {
                break;
            }
            *colon = '\0';
            info.serverSig = field;

            info.id = (unsigned int)MsvcrtAtoi(colon + 1);
            if (info.id == 0xffffffff)
            {
                break;
            }

            // Always true here, tested all the same.
            if (info.addressValid != 0 && info.sessionValid != 0)
            {
                bool known = false;
                for (size_t serverIndex = 0; serverIndex < m_Servers.size(); ++serverIndex)
                {
                    ServerInfo const& server = m_Servers[serverIndex];
                    if (server.id == info.id && server.serverSig == info.serverSig)
                    {
                        known = true;
                        break;
                    }
                }
                if (!known)
                {
                    m_Servers.push_back(info);                           // FUN_005adfc0
                    m_ServerListChanged = 1;
                }
            }

            if (info.serverSig.empty())
                continue;

            ServerInfo* match = nullptr;
            for (size_t serverIndex = 0; serverIndex < m_Servers.size(); ++serverIndex)
            {
                ServerInfo& server = m_Servers[serverIndex];
                if (server.serverSig == info.serverSig && server.id == info.id)
                {
                    match = &server;
                    break;
                }
            }
            if (match != nullptr && match->lan == 0)
            {
                m_PendingDirectServers.push_back(info);
            }
        } while (false);
    }
    return 0;
}

// .text:005accd0 (CDPClient vftable 005e64f0 slot 3, thiscall on the CDPClient sub-object).
// The reply data, when present, is "+0x96:+0x95:Version:Id:+0x64:" followed by a wide string
// that becomes +0x54; a missing ':' or an Id of -1 drops the reply.
void CLoginMgr::OnAddHost(_DPNMSG_ENUM_HOSTS_RESPONSE* response)
{
    DPN_APPLICATION_DESC const* desc = response->pApplicationDescription;

    // Retail spells the ServerInfo default inline.
    ServerInfo info;
    info.port = 0;
    info.addressValid = 1;
    info.ping = (int)response->dwRoundTripLatencyMS;
    if (desc->dwCurrentPlayers != 0)
    {
        info.playerCount = (int)(desc->dwCurrentPlayers - 1);
    }
    else
    {
        info.playerCount = 0;
    }
    info.maxPlayers = (int)(desc->dwMaxPlayers - 1);
    info.sessionValid = 2;
    info.lastResponseTime = (int)timeGetTime();
    info.version = 0;
    if (response->pvUserContext == nullptr)
    {
        info.lan = 1;
    }
    info.name = desc->pwszSessionName;

    // The data type goes in and out through the same dword for both lookups. The HRESULTs are
    // not read.
    wchar_t hostName[0x400];
    DWORD size = sizeof(hostName);
    DWORD dataType = DPNA_DATATYPE_STRING;
    response->pAddressSender->GetComponentByName(L"hostname", hostName, &size, &dataType);
    info.address = hostName;

    char addressText[0x80];
    sprintf(addressText, "%S", info.address.c_str());
    info.ipAddress = (int)ntohl(inet_addr(addressText));

    DWORD portValue = 0;
    size = sizeof(portValue);
    response->pAddressSender->GetComponentByName(L"port", &portValue, &size, &dataType);
    info.port = portValue;

    // DPNSESSION_REQUIREPASSWORD (0x80).
    info.password = (unsigned char)((desc->dwFlags >> 7) & 1);

    char* data = static_cast<char*>(response->pvResponseData);
    if (data != nullptr)
    {
        char* colon = strchr(data, ':');
        if (colon == nullptr)
        {
            return;
        }
        *colon = '\0';
        info.allowPvp = (unsigned char)(MsvcrtAtoi(data) != 0);

        char* field = colon + 1;
        colon = strchr(field, ':');
        if (colon == nullptr)
        {
            return;
        }
        *colon = '\0';
        info.allowNewPlayers = (unsigned char)(MsvcrtAtoi(field) != 0);

        field = colon + 1;
        colon = strchr(field, ':');
        if (colon == nullptr)
        {
            return;
        }
        *colon = '\0';
        info.version = (unsigned int)MsvcrtAtoi(field);

        field = colon + 1;
        colon = strchr(field, ':');
        if (colon == nullptr)
        {
            return;
        }
        *colon = '\0';
        info.id = (unsigned int)MsvcrtAtoi(field);

        field = colon + 1;
        colon = strchr(field, ':');
        if (colon == nullptr)
        {
            return;
        }
        *colon = '\0';
        info.serverSig = field;
        info.description = reinterpret_cast<wchar_t const*>(colon + 1);
    }

    if (info.id == 0xffffffff)
    {
        return;
    }

    RemovePendingDirect(info);                                         // FUN_005ac010
    RemoveRetryDirect(info);                                           // FUN_005abde0

    for (size_t serverIndex = 0; serverIndex < m_Servers.size(); ++serverIndex)
    {
        ServerInfo& server = m_Servers[serverIndex];
        if (server.serverSig != info.serverSig || server.id != info.id)
            continue;

        // Refresh the known entry. Address, Port, +0x10, +0x64 and Id are left as they are.
        server.allowPvp = info.allowPvp;
        server.allowNewPlayers = info.allowNewPlayers;
        server.password = info.password;
        server.description = info.description;
        server.name = info.name;
        server.playerCount = info.playerCount;
        server.maxPlayers = info.maxPlayers;
        server.responseCount = server.responseCount + 1;
        // Unsigned minimum.
        if ((unsigned int)info.ping < (unsigned int)server.ping)
        {
            server.ping = info.ping;
        }
        server.missedPingCount = 0;
        server.lastResponseTime = info.lastResponseTime;
        server.version = info.version;
        server.lan = info.lan;
        m_ServerListChanged = 1;
        server.enumInFlight = 0;
        return;
    }

    // Always true here, tested all the same; the second search, with the terms the other way
    // round, cannot find what the first one missed.
    if (info.addressValid == 0 || info.sessionValid == 0)
        return;

    for (size_t serverIndex = 0; serverIndex < m_Servers.size(); ++serverIndex)
    {
        ServerInfo const& server = m_Servers[serverIndex];
        if (server.id == info.id && server.serverSig == info.serverSig)
        {
            return;
        }
    }
    m_Servers.push_back(info);                                       // FUN_005ad6a0
    m_ServerListChanged = 1;
}

// .text:005a9990
int CLoginMgr::Connect(bool disconnectFirst)
{
    // Retail builds and destroys unused copies of Name and Address here.
    if (disconnectFirst && m_ConnectedFlag && GetPlayerConnectionID() != 0)
    {
        g_Server->DisConnect(GetPlayerConnectionID(), FLConnection::NONE); // +0x40
        g_ServerDisconnected = false;
        g_ServerConnected = false;
        m_ConnectedFlag = 0;
        m_LoginResponse = 0;
        m_CharacterInfoArrived = 0;
        m_Characters.Free();          // FUN_005ae7a0
        m_CharacterSelectResponse = 0;
    }

    m_ConnectedFlag = 0;

    char address[0x400];
    if (SinglePlayer())
    {
        g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s", g_LoginMgrSource, 0x15f,
              "Starting single player game.\n");
        SetupSinglePlayer();        // FUN_005aa210; its result is not read
        sprintf(address, "%s", "localpass");
    }
    else
    {
        // Retail formats the notice, the address and the port list with unbounded sprintf calls
        // (005a9990); a list server's name, address or port list can be longer than the buffers.
        // The port cuts the notice and does not connect when the address does not fit.
        char notice[0x2000];
        _snprintf(notice, sizeof(notice) - 1, "MP Connect: Server %S, IP %S\n",
                  m_CurrentServer.name.c_str(), m_CurrentServer.address.c_str());
        notice[sizeof(notice) - 1] = '\0';
        g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s", g_LoginMgrSource, 0x165, notice);

        size_t const room = sizeof(address) - 1;
        int written = _snprintf(address, room, "tcpip, %S:", m_CurrentServer.address.c_str());
        if (written < 0)
            return 0;
        size_t used = (size_t)written;
        address[used] = '\0';
        if (m_CurrentServer.port != 0)
        {
            written = _snprintf(address + used, room - used, "%u", m_CurrentServer.port);
            if (written < 0)
                return 0;
            used += (size_t)written;
            address[used] = '\0';
        }
        else
        {
            std::vector<unsigned int>::const_iterator it = m_CurrentServer.ports.begin();
            while (it != m_CurrentServer.ports.end())
            {
                written = _snprintf(address + used, room - used, "%u", *it);
                if (written < 0)
                    return 0;
                used += (size_t)written;
                address[used] = '\0';
                ++it;
                if (it == m_CurrentServer.ports.end())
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
    g_Server->Connect(address, password); // +0x3c

    return WaitForServerResponse(&m_ConnectedFlag, 5.0f, 60.0f);
}

// .text:005a9c10 -- IClient slot 11 (LAB_005a81f0) after it sets DAT_0067ecbf.
void CLoginMgr::OnConnectResponse(unsigned int clientID)
{
    SetPlayerConnectionID(clientID);
    m_ConnectedFlag = 1;
}

// .text:005aa210
bool CLoginMgr::SetupSinglePlayer()
{
    if (m_ConnectedFlag)
    {
        return false;
    }

    m_CurrentServer.address = L"localpass";          // .rdata:005e65b8
    m_CurrentServer.ipAddress = -1;
    m_CurrentServer.addressValid = 1;
    m_CurrentServer.ping = 0;
    m_CurrentServer.playerCount = 0;
    m_CurrentServer.maxPlayers = 1;
    m_CurrentServer.sessionValid = 2;
    m_CurrentServer.version = g_Client.packedVersion; // DAT_0067ecb8
    m_CurrentServer.name = L"";                       // .rdata:005c8ce0
    m_CurrentServer.description = L"";
    m_CurrentServer.Field_0x74 = "";                  // .rdata:005c865c

    ResetServerLists(); // FUN_005abc80 inlined
    return true;
}

// .text:005aa440
bool CLoginMgr::Logout()
{
    if (GetPlayerConnectionID() == 0)
        return true;

    g_Server->DisConnect(GetPlayerConnectionID(), FLConnection::NONE); // +0x40
    g_ServerDisconnected = false;
    g_ServerConnected = false;
    m_ConnectedFlag = 0;
    m_LoginResponse = 0;
    m_CharacterInfoArrived = 0;
    m_Characters.Free();          // inlined OwnerList::free
    m_CharacterSelectResponse = 0;
    return true;
}

// .text:005aa510
int CLoginMgr::Login()
{
    if (!m_ConnectedFlag)
    {
        return 0;
    }

    m_LoginResponse = 0;

    LoginInfo info = {};
    info.createFlag = m_CreateAccount;                      // byte at +0xc0
    wcsncpy(info.accountName, m_LoginName.c_str(), 0x28);
    wcsncpy(info.password, m_LoginPassword.c_str(), 0x10);
    info.accountName[0x27] = L'\0';                        // word at +0x4e
    info.password[0x0f] = L'\0';                         // word at +0xbe
    g_Server->Login(info, GetPlayerConnectionID());        // +0x48

    int const result = WaitForServerResponse(&m_LoginResponse, 5.0f, 60.0f);
    if (result != SERVER_WAIT_ANSWERED || m_LoginStatus != LOGIN_ACCEPTED)
    {
        return 0;
    }

    if (!SinglePlayer())
    {
        SaveLogin();                // FUN_005a9440, result ignored
        return result;
    }

    if (g_Server == nullptr)
    {
        return result;
    }

    // +0x15c ReqDifficultyScale: 0 under "+G", else perf-option slot 6.
    float const scale = g_CommandLineG ? 0.0f : GetPerfOptionSlot(PERF_SLOT_DIFFICULTY_SCALE);
    g_Server->ReqDifficultyScale(scale, GetPlayerConnectionID());
    return result;
}

// .text:005aa660 -- IClient slot 12 (LAB_005a8210 jumps here with both arguments).
void CLoginMgr::OnLoginResponse(unsigned int unused, unsigned char const* status)
{
    (void)unused;
    m_LoginStatus = *status;
    m_LoginResponse = 1;
}

// .text:005aa680
int CLoginMgr::RequestCharacterInfo()
{
    if (g_Server == nullptr)
    {
        return 0;
    }

    m_CharacterInfoArrived = 0;
    m_Characters.Free();              // inlined OwnerList::free
    g_Server->CharacterInfoReq(GetPlayerConnectionID(), false); // +0x4c
    return WaitForServerResponse(&m_CharacterInfoArrived, 5.0f, 60.0f);
}

// .text:005aa8f0 (RET 4).
int CLoginMgr::DestroyCharacter(CharacterID const& charID)
{
    if (g_Server == nullptr)
    {
        return 0;
    }

    m_CharacterInfoArrived = 0;
    m_Characters.Free();
    g_Server->DestroyCharacter(charID, GetPlayerConnectionID()); // +0x5c
    return WaitForServerResponse(&m_CharacterInfoArrived, 5.0f, 60.0f);
}

// .text:005aa750 (RET 4).
int CLoginMgr::CreateNewCharacter(CreateCharacterInfo const& info)
{
    if (g_Server == nullptr)
    {
        return 0;
    }

    m_CharacterInfoArrived = 0;
    m_Characters.Free();
    g_Server->CreateNewCharacter(info, GetPlayerConnectionID()); // +0x58
    int result = WaitForServerResponse(&m_CharacterInfoArrived, 5.0f, 60.0f);

    // No answer, or an answer that brought characters -> the wait's result.
    if (m_CharacterInfoArrived == 0 || m_Characters.GetHead() != nullptr)
    {
        return result;
    }

    if (g_Server == nullptr)
    {
        return 0;
    }

    // RequestCharacterInfo's body inlined; its success becomes a refusal.
    m_CharacterInfoArrived = 0;
    m_Characters.Free();
    g_Server->CharacterInfoReq(GetPlayerConnectionID(), false);
    result = WaitForServerResponse(&m_CharacterInfoArrived, 5.0f, 60.0f);
    if (result == SERVER_WAIT_ANSWERED)
    {
        result = SERVER_WAIT_NAME_REFUSED;
    }
    return result;
}

// .text:005aaca0 (RET 4).
CharacterSet::CharacterInfo* CLoginMgr::CharacterAt(int index)
{
    MetaNode<CharacterSet::CharacterInfo>* node = nullptr;
    int count = 0;
    while (m_Characters.Traverse(node, true))
    {
        if (count == index)
        {
            return node->data;
        }
        count = count + 1;
    }
    return nullptr;
}

// .text:005a9300 -- FUN_005abc80's body, then three flags.
void CLoginMgr::Reset()
{
    ResetServerLists();
    m_LoginResponse = 0;
    m_CharacterInfoArrived = 0;
    m_CharacterSelectResponse = 0;
}

// .text:005abc80
void CLoginMgr::ResetServerLists()
{
    CancelEnums();
    m_Servers.clear();                // FUN_005ad910
    m_PendingDirectServers.clear();
    m_RetryDirectServers.clear();
    m_InFlightDirectEnums = 0;

    // +0x3d is cleared on the source entry before it is copied.
    for (size_t index = 0; index < m_DirectServers.size(); ++index)
    {
        m_DirectServers[index].enumInFlight = 0;
        m_PendingDirectServers.push_back(m_DirectServers[index]);
    }
}

// .text:005ac710 (thiscall, RET 4).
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
        entry.address.assign(host, wcslen(host));
        entry.ipAddress = (int)ntohl(inet_addr(copy));
        unsigned const port = (unsigned)MsvcrtAtoi(portText);
        entry.ports.push_back(port);
        m_DirectServers.push_back(entry);
    }

    free(copy);
    return true;
}

// .text:005abc40
IGunConnection::ConnectStatus CLoginMgr::GetGunStatus()
{
    if (m_Gun == nullptr)
    {
        return IGunConnection::STATUS_DISCONNECTED;
    }
    return m_Gun->GetStatus();
}

// .text:005abc60 -- vtable +4 with 1 is CGunWrapper's deleting destructor.
void CLoginMgr::DestroyGun()
{
    if (m_Gun != nullptr)
    {
        delete m_Gun;
        m_Gun = nullptr;
    }
}

// .text:005abdb0
ServerInfo* CLoginMgr::FindServer(unsigned int id)
{
    for (size_t index = 0; index < m_Servers.size(); ++index)
    {
        if (m_Servers[index].id == id)
        {
            return &m_Servers[index];
        }
    }
    return nullptr;
}

// .text:005a9c30
bool CLoginMgr::SetCurrentServer(ServerInfo const& server)
{
    if (server.addressValid == 0 || server.sessionValid == 0)
        return false;
    m_CurrentServer = server; // ServerInfo::operator= (FUN_005a9ea0) inlined
    return true;
}

// .text:005ab4c0
bool CLoginMgr::CreateGun()
{
    if (g_InternetServerList == 0 || m_Gun != nullptr)
        return true;

    // .rdata:005e64d0 -- the same application GUID CDPServer hosts with.
    GUID guid = {0xa690f026, 0x26f0, 0x4e57, {0xac, 0xa0, 0xec, 0xf8, 0x68, 0xe4, 0x8d, 0x21}};
    // operator_new(0x28); no cd-key.
    m_Gun = new CGunWrapper("..\\exe\\gundll.dll", guid, m_ListServerHost.c_str(),
                          m_ListServerPort, nullptr);
    m_ServerListPage = 0;
    return true;
}

// .text:005ac240
bool CLoginMgr::RequestServerList()
{
    if (m_Gun != nullptr && m_Gun->GetBrowser() != nullptr &&
        m_Gun->GetStatus() == IGunConnection::STATUS_CONNECTED)
    {
        m_ServerListRequestPending = 0;
        if (m_ServerListPage != 0)
            return false;
        m_Gun->GetBrowser()->RequestPage(0x65, 0, 0, 0, 0);
        ++m_ServerListPage;
        return true;
    }
    m_ServerListRequestPending = 1;
    return false;
}

// Helpers local to this file.
namespace
{
    // The two lookups PingServers spells inline: the list-server entry with Entry's +0x64 text
    // and Id, or null. Only asked when that text is not empty.
    ServerInfo* FindServerByKey(std::vector<ServerInfo>& servers, ServerInfo const& entry)
    {
        for (size_t index = 0; index < servers.size(); ++index)
        {
            if (servers[index].serverSig == entry.serverSig && servers[index].id == entry.id)
                return &servers[index];
        }
        return nullptr;
    }

    // The match RemovePendingDirect / RemoveRetryDirect share.
    bool IsSameDirectServer(ServerInfo const& entry, ServerInfo const& server)
    {
        if (!entry.serverSig.empty() && entry.serverSig == server.serverSig &&
            entry.id == server.id)
            return true;
        if (entry.port != 0 && entry.address == server.address && entry.port == server.port)
            return true;
        return false;
    }
} // namespace

// .text:005ac2b0
void CLoginMgr::PingServers()
{
    // CDPClient::m_EnumHostsHandle read directly.
    if (g_EnumerateLanHosts != 0 && m_EnumHostsHandle == 0)
        EnumerateHosts();

    DWORD const now = timeGetTime();
    // A LAN entry (+0x3e) silent for more than 5 s shows no ping; past 30 s it is dropped.
    size_t index = 0;
    while (index < m_Servers.size())
    {
        ServerInfo& entry = m_Servers[index];
        unsigned long const age = now - (unsigned long)entry.lastResponseTime;
        if (entry.lan != 0 && age > 5000)
        {
            bool const drop = age > 30000;
            entry.ping = SERVER_PING_NO_ANSWER;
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

    // Direct servers whose enumeration has run for a second. Under five tries they go to the
    // retry list +0x170; after that their list-server twin (if any) shows no ping. Either way
    // they leave +0x160 and the in-flight count drops.
    index = 0;
    while (index < m_PendingDirectServers.size())
    {
        ServerInfo& entry = m_PendingDirectServers[index];
        if (entry.enumInFlight == 0 ||
            now - (unsigned long)entry.lastResponseTime < 1000)
        {
            ++index;
            continue;
        }
        if ((unsigned)entry.enumAttempts < 5)
        {
            entry.enumInFlight = 0;
            m_RetryDirectServers.push_back(entry);
        }
        else
        {
            ServerInfo* const twin =
                entry.serverSig.empty() ? nullptr : FindServerByKey(m_Servers, entry);
            if (twin != nullptr)
            {
                twin->ping = SERVER_PING_NO_ANSWER;
                m_ServerListChanged = 1;
            }
        }
        m_PendingDirectServers.erase(m_PendingDirectServers.begin() + index);
        --m_InFlightDirectEnums;
    }

    if (m_InFlightDirectEnums >= 5)
        return;

    // +0x160 drained -> every retry goes back into it, its list-server twin showing "????".
    if (m_PendingDirectServers.empty() && !m_RetryDirectServers.empty())
    {
        for (size_t retry = 0; retry < m_RetryDirectServers.size(); ++retry)
        {
            ServerInfo& entry = m_RetryDirectServers[retry];
            entry.enumInFlight = 0;
            m_PendingDirectServers.push_back(entry);
            ServerInfo* const twin =
                entry.serverSig.empty() ? nullptr : FindServerByKey(m_Servers, entry);
            if (twin != nullptr)
            {
                twin->ping = SERVER_PING_PENDING;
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
        if (entry.enumInFlight != 0)
            continue;
        bool started = false;
        for (size_t portIndex = 0; portIndex < entry.ports.size(); ++portIndex)
        {
            if (EnumerateHost(entry.address.c_str(), entry.ports[portIndex], 2, 0, 0))
                started = true;
        }
        if (started)
        {
            ++m_InFlightDirectEnums;
            entry.enumInFlight = 1;
        }
        entry.lastResponseTime = (int)timeGetTime();
        ++entry.enumAttempts;
        if (m_InFlightDirectEnums >= 5)
            return;
    }
}

// .text:005ac9d0
bool CLoginMgr::PumpServerList()
{
    if (m_Gun != nullptr && m_Gun->GetConnection() != nullptr)
    {
        m_Gun->GetConnection()->DispatchQueue(static_cast<Gun2::IGUNQueueRead*>(this));
        m_Gun->Update();
    }
    DispatchMsgs(0xffffffff);
    PingServers();

    // DAT_0067ea58 -- the last time the page was told to refresh.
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

// .text:005aca40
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
    // VC6 std::sort inlined (FUN_005affc0 / FUN_005b0060 / FUN_005b00d0 / FUN_005afea0), ported
    // by Vc6Sort.h so that servers with equal keys keep retail's order.
    if (compare != nullptr)
        Vc6Sort::Sort(out.data(), out.data() + out.size(), compare);
}

// .text:005ac010
void CLoginMgr::RemovePendingDirect(ServerInfo const& server)
{
    for (size_t index = 0; index < m_PendingDirectServers.size(); ++index)
    {
        ServerInfo const& entry = m_PendingDirectServers[index];
        if (entry.enumInFlight != 0 && IsSameDirectServer(entry, server))
        {
            m_PendingDirectServers.erase(m_PendingDirectServers.begin() + index);
            --m_InFlightDirectEnums;
            return;
        }
    }
}

// .text:005abde0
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

// .text:005a9950
bool CLoginMgr::IsKnownLogin(ServerInfo const& server) const
{
    return m_Logins.Contains(server.id);
}

// .text:005a9970
unsigned int CLoginMgr::GetLoginTime(ServerInfo const& server)
{
    return m_Logins.GetTime(server.id);
}

// .text:005ab3e0 -- an unbounded wcscpy into the 24-character buffer, as retail.
void CLoginMgr::SetSelectCharacterName(wchar_t const* name)
{
    wcscpy(m_SelectCharacterName, name);
}

// .text:005aad30 (RET 4). Retail has no end-of-list test: after the tail (or on an empty list)
// it reads the null node's data (0x005aad50) and faults. The port returns null at the end of the
// list, as FindCharacterByID does.
CharacterSet::CharacterInfo* CLoginMgr::FindCharacterByName(wchar_t const* name)
{
    MetaNode<CharacterSet::CharacterInfo>* node = nullptr;
    while (m_Characters.Traverse(node, true))
    {
        if (wcscmp(node->data->name.c_str(), name) == 0)
        {
            return node->data;
        }
    }
    return nullptr;
}

// .text:005aace0 (RET 4).
CharacterSet::CharacterInfo* CLoginMgr::FindCharacterByID(CharacterID const& charID)
{
    MetaNode<CharacterSet::CharacterInfo>* node = nullptr;
    while (m_Characters.Traverse(node, true))
    {
        if (node->data->id == charID)
        {
            return node->data;
        }
    }
    return nullptr;
}

// .text:005aad80 -- the first record with +0x200 (isRestart) set.
CharacterSet::CharacterInfo* CLoginMgr::FindRestartCharacter()
{
    MetaNode<CharacterSet::CharacterInfo>* node = nullptr;
    while (m_Characters.Traverse(node, true))
    {
        if (node->data->isRestart != 0)
        {
            return node->data;
        }
    }
    return nullptr;
}

// .text:005aadb0 -- the first record with +0x201 (isAutoSave) set.
CharacterSet::CharacterInfo* CLoginMgr::FindAutoSaveCharacter()
{
    MetaNode<CharacterSet::CharacterInfo>* node = nullptr;
    while (m_Characters.Traverse(node, true))
    {
        if (node->data->isAutoSave != 0)
        {
            return node->data;
        }
    }
    return nullptr;
}

// .text:005aade0.
bool CLoginMgr::ReloadFactions()
{
    m_Factions.clear();
    // NewChar::TheDB slot 4; its result is not read.
    NewChar::g_TheDB->ForEachFaction(PushFactionRecord, &m_Factions);
    return true;
}

// .text:005ab0e0
std::vector<NewCharFaction>& CLoginMgr::GetFactions()
{
    return m_Factions;
}

// .text:005ab0f0. Reached from FUN_005b20a0 (the [Login] auto-login).
bool CLoginMgr::SelectAutoCharacter()
{
    MetaNode<CharacterSet::CharacterInfo>* found = nullptr;
    MetaNode<CharacterSet::CharacterInfo>* node = nullptr;
    while (m_Characters.Traverse(node, true))
    {
        if (!SinglePlayer())
        {
            if (_wcsicmp(node->data->name.c_str(), m_SelectCharacterName) != 0)
            {
                continue;
            }
            found = node;
            break;
        }

        // Single player: [Login] char = "AutoSave" (DAT_005e65cc) picks the first autosave
        // record.
        if (_wcsicmp(m_SelectCharacterName, L"AutoSave") == 0)
        {
            if (node->data->isAutoSave == 0)
            {
                continue;
            }
            found = node;
            break;
        }

        // Otherwise the first record with the name is kept unless it is an autosave and a
        // later non-autosave record matches.
        if (_wcsicmp(node->data->name.c_str(), m_SelectCharacterName) != 0)
        {
            continue;
        }
        if (found != nullptr)
        {
            if (found->data->isAutoSave == 0)
            {
                continue;
            }
            if (node->data->isAutoSave != 0)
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
    return SelectCharacter(found->data);
}

// .text:005ab1f0 (RET 4).
bool CLoginMgr::SelectCharacterByID(CharacterID const& charID)
{
    MetaNode<CharacterSet::CharacterInfo>* node = nullptr;
    while (m_Characters.Traverse(node, true))
    {
        if (node->data->id == charID) // ??8@YA_NABUCHARACTER_ID@@0@Z
        {
            return SelectCharacter(node->data);
        }
    }
    return SelectCharacter(nullptr);
}

// .text:005ab250 (RET 4).
bool CLoginMgr::SelectCharacter(CharacterSet::CharacterInfo* info)
{
    if (info == nullptr)
    {
        return false;
    }
    // Retail asks the server for any record (005ab250); the port does not select one whose base,
    // system or ship the client does not have, as it does not select a missing one.
    if (!IsCharacterInfoPlayable(info))
    {
        return false;
    }
    m_CharacterSelectResponse = 0;
    g_Server->CharacterSelect(info->id, GetPlayerConnectionID()); // +0x50
    WaitForServerResponse(&m_CharacterSelectResponse, 5.0f, 60.0f);              // FUN_005a89b0
    if (m_CharacterSelectResponse == 0)
    {
        return false;
    }
    // The record into the player globals, its name into DAT_006732f0.
    ApplyCharacterSelectEquipFields(info);
    return true;
}

// .text:005ab380 (RET 4), reached from IClient slot 14 (LAB_005a8240).
void CLoginMgr::OnCharacterSelectResponse(ServerCharSelectVerifiedInfo const& response)
{
    m_CharacterSelectResponse = 1;
    NotifyCharacterSelectComplete(response);
}

// .text:005ab400
void CLoginMgr::SetListServerHost(char const* host)
{
    m_ListServerHost.assign(host, strlen(host));
}

// .text:005ab4b0
void CLoginMgr::SetListServerPort(unsigned int port)
{
    m_ListServerPort = port;
}

// .text:005ac2a0 -- tail-jumps to CDPClient::SetGUID.
void CLoginMgr::SetAppGUID(GUID& guid)
{
    SetGUID(guid);
}

// .text:005a82d0 (cdecl; the first argument, the command line, is not read). The server
// module name goes to g_LocalServerDll, the rest into the context.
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
                    // get_value_float(0) then _ftol.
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
        SetAppGUID(appGUID);        // FUN_005ac2a0
    }
}
