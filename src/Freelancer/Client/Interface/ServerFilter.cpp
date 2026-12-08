// ServerFilter::Match: whether a server passes every enabled filter criterion. Declared in
// ServerFilter.h.
//
// Retail: freelancer.exe, class ServerFilter (FUN_00562990).

#include "ServerFilter.h"

#include "Core/Globals.h"   // g_Client.packedVersion (DAT_0067ecb8)
#include "Network/LoginMgr.h" // ServerInfo, g_LoginMgr (DAT_0067e7b8)

// FUN_005628e0.
CServerFilter::CServerFilter()
    : FilterPing(0)
    , FilterKnown(0)
    , FilterVersion(0)
    , m_FilterAllowNewPlayers(0)
    , FilterPassword(0)
    , FilterLan(0)
    , m_PingMin(0)
    , PingMax(1000)
    , m_KnownLogin(1)
    , m_VersionMin(g_Client.PackedVersion)
    , m_VersionMax(g_Client.PackedVersion)
    , m_AllowNewPlayers(1)
    , m_Password(0)
    , m_Lan(1)
{
}

// FUN_00562930.
CServerFilter& CServerFilter::operator=(CServerFilter const& other)
{
    FilterPing = other.FilterPing;
    FilterKnown = other.FilterKnown;
    FilterVersion = other.FilterVersion;
    m_FilterAllowNewPlayers = other.m_FilterAllowNewPlayers;
    FilterPassword = other.FilterPassword;
    FilterLan = other.FilterLan;
    m_PingMin = other.m_PingMin;
    PingMax = other.PingMax;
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
    if (FilterPing)
    {
        unsigned const ping = (unsigned)server.Ping;
        if (ping > PingMax || ping < m_PingMin)
            return false;
    }
    if (FilterKnown)
    {
        unsigned char const known = g_LoginMgr.IsKnownLogin(server) ? 1 : 0;
        if (known != m_KnownLogin)
            return false;
    }
    if (FilterVersion)
    {
        if (server.Version > m_VersionMax || server.Version < m_VersionMin)
            return false;
    }
    if (m_FilterAllowNewPlayers && server.AllowNewPlayers != m_AllowNewPlayers)
        return false;
    if (FilterPassword && server.Password != m_Password)
        return false;
    if (FilterLan && server.Lan != m_Lan)
        return false;
    return true;
}
