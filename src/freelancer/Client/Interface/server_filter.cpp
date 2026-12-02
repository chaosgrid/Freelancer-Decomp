// ServerFilter::Match: whether a server passes every enabled filter criterion. Declared in
// server_filter.h.
//
// Retail: freelancer.exe, class ServerFilter (FUN_00562990).

#include "Interface/server_filter.h"

#include "Core/globals.h"   // g_Client.packedVersion (DAT_0067ecb8)
#include "Network/login_mgr.h" // ServerInfo, g_LoginMgr (DAT_0067e7b8)

// FUN_005628e0.
CServerFilter::CServerFilter()
    : m_FilterPing(0)
    , m_FilterKnown(0)
    , m_FilterVersion(0)
    , m_FilterAllowNewPlayers(0)
    , m_FilterPassword(0)
    , m_FilterLan(0)
    , m_PingMin(0)
    , m_PingMax(1000)
    , m_KnownLogin(1)
    , m_VersionMin(g_Client.packedVersion)
    , m_VersionMax(g_Client.packedVersion)
    , m_AllowNewPlayers(1)
    , m_Password(0)
    , m_Lan(1)
{
}

// FUN_00562930.
CServerFilter& CServerFilter::operator=(CServerFilter const& other)
{
    m_FilterPing = other.m_FilterPing;
    m_FilterKnown = other.m_FilterKnown;
    m_FilterVersion = other.m_FilterVersion;
    m_FilterAllowNewPlayers = other.m_FilterAllowNewPlayers;
    m_FilterPassword = other.m_FilterPassword;
    m_FilterLan = other.m_FilterLan;
    m_PingMin = other.m_PingMin;
    m_PingMax = other.m_PingMax;
    m_KnownLogin = other.m_KnownLogin;
    m_VersionMin = other.m_VersionMin;
    m_VersionMax = other.m_VersionMax;
    m_AllowNewPlayers = other.m_AllowNewPlayers;
    m_Password = other.m_Password;
    m_Lan = other.m_Lan;
    return *this;
}

// FUN_00562990.
bool CServerFilter::Match(ServerInfo const& server) const
{
    if (m_FilterPing)
    {
        unsigned const ping = (unsigned)server.ping;
        if (ping > m_PingMax || ping < m_PingMin)
            return false;
    }
    if (m_FilterKnown)
    {
        unsigned char const known = g_LoginMgr.IsKnownLogin(server) ? 1 : 0;
        if (known != m_KnownLogin)
            return false;
    }
    if (m_FilterVersion)
    {
        if (server.version > m_VersionMax || server.version < m_VersionMin)
            return false;
    }
    if (m_FilterAllowNewPlayers && server.allowNewPlayers != m_AllowNewPlayers)
        return false;
    if (m_FilterPassword && server.password != m_Password)
        return false;
    if (m_FilterLan && server.lan != m_Lan)
        return false;
    return true;
}
