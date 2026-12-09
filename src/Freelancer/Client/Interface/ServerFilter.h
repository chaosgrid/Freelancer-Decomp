// ServerFilter: the multiplayer server browser's filter. A server passes when every enabled
// criterion matches. PageServerSelect keeps one and hands it to CLoginMgr::GetFilteredServers
// and to the ServerFilterDialog. RTTI .?AVServerFilter@@.
//
// Retail: freelancer.exe, class ServerFilter.

#pragma once

// Every criterion has an enable byte (+0x04..+0x09) and a value; a server passes when every
// enabled criterion matches. Retail has no destructor for it.

struct ServerInfo;

// vftable 0x005e20a8, one slot: Match (FUN_00562990).
class CServerFilter  // retail: ServerFilter
{
public:
    CServerFilter();

    // FUN_00562930 (RET 4) -- every field from +0x04 on; the vftable stays.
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
