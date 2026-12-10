// CServerFilter: the multiplayer server browser's filter. A server passes when every enabled
// criterion matches. CPageServerSelect keeps one and hands it to CLoginMgr::GetFilteredServers
// and to the CServerFilterDialog.
//
// Retail: freelancer.exe, class ServerFilter.

#pragma once

// Every criterion has an enable flag and a value. The original has no destructor for it.

struct ServerInfo;

class CServerFilter  // retail: ServerFilter
{
public:
    CServerFilter();

    // Copies every criterion.
    CServerFilter& operator=(CServerFilter const& other);

    // False as soon as one enabled criterion fails. The ping and
    // version ranges compare unsigned.
    virtual bool Match(ServerInfo const& server) const;


    unsigned char FilterPing;
    unsigned char FilterKnown;
    unsigned char FilterVersion;
    unsigned char FilterAllowNewPlayers;
    unsigned char FilterPassword;
    unsigned char FilterLan;
    unsigned PingMin;
    unsigned PingMax;
    unsigned char KnownLogin;
    unsigned VersionMin;
    unsigned VersionMax;
    unsigned char AllowNewPlayers;
    unsigned char Password;
    unsigned char Lan;
};
