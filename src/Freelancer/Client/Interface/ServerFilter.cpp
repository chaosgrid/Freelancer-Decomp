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
    , FilterAllowNewPlayers(0)
    , FilterPassword(0)
    , FilterLan(0)
    , PingMin(0)
    , PingMax(1000)
    , KnownLogin(1)
    , VersionMin(g_Client.PackedVersion)
    , VersionMax(g_Client.PackedVersion)
    , AllowNewPlayers(1)
    , Password(0)
    , Lan(1)
{
}

// FUN_00562930.
CServerFilter& CServerFilter::operator=(CServerFilter const& other)
{
    FilterPing = other.FilterPing;
    FilterKnown = other.FilterKnown;
    FilterVersion = other.FilterVersion;
    FilterAllowNewPlayers = other.FilterAllowNewPlayers;
    FilterPassword = other.FilterPassword;
    FilterLan = other.FilterLan;
    PingMin = other.PingMin;
    PingMax = other.PingMax;
    KnownLogin = other.KnownLogin;
    VersionMin = other.VersionMin;
    VersionMax = other.VersionMax;
    AllowNewPlayers = other.AllowNewPlayers;
    Password = other.Password;
    Lan = other.Lan;
    return *this;
}

// FUN_00562990.
bool CServerFilter::Match(ServerInfo const& server) const
{
    if (FilterPing)
    {
        unsigned const ping = (unsigned)server.Ping;
        if (ping > PingMax || ping < PingMin)
            return false;
    }
    if (FilterKnown)
    {
        unsigned char const known = g_LoginMgr.IsKnownLogin(server) ? 1 : 0;
        if (known != KnownLogin)
            return false;
    }
    if (FilterVersion)
    {
        if (server.Version > VersionMax || server.Version < VersionMin)
            return false;
    }
    if (FilterAllowNewPlayers && server.AllowNewPlayers != AllowNewPlayers)
        return false;
    if (FilterPassword && server.Password != Password)
        return false;
    if (FilterLan && server.Lan != Lan)
        return false;
    return true;
}
