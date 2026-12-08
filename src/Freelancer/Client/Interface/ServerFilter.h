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
    // FUN_005628e0.
    CServerFilter();

    // FUN_00562930 (RET 4) -- every field from +0x04 on; the vftable stays.
    CServerFilter& operator=(CServerFilter const& other);

    // slot 0 FUN_00562990 (RET 4) -- false as soon as one enabled criterion fails. The ping and
    // version ranges compare unsigned.
    virtual bool Match(ServerInfo const& server) const;

    void SetPingMin(unsigned pingMin) { m_PingMin = pingMin; }
    void SetVersionMin(unsigned versionMin) { m_VersionMin = versionMin; }
    void SetVersionMax(unsigned versionMax) { m_VersionMax = versionMax; }

public:
    unsigned char FilterPing;      // +0x04
    unsigned char FilterKnown;     // +0x05
    unsigned char FilterVersion;   // +0x06
private:
    unsigned char m_FilterAllowNewPlayers;   // +0x07
public:
    unsigned char FilterPassword;  // +0x08
    unsigned char FilterLan;   // +0x09
private:
    unsigned m_PingMin;               // +0x0c -- 0
public:
    unsigned PingMax;               // +0x10 -- 1000
private:
    unsigned char m_KnownLogin;       // +0x14 -- 1
    unsigned m_VersionMin;            // +0x18 -- DAT_0067ecb8
    unsigned m_VersionMax;            // +0x1c -- DAT_0067ecb8
    unsigned char m_AllowNewPlayers;          // +0x20 -- 1
    unsigned char m_Password;         // +0x21 -- 0
    unsigned char m_Lan;          // +0x22 -- 1
};
