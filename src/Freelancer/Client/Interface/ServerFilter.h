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

    unsigned char GetFilterPing() const { return m_FilterPing; }
    void SetFilterPing(unsigned char filterPing) { m_FilterPing = filterPing; }
    unsigned char GetFilterKnown() const { return m_FilterKnown; }
    void SetFilterKnown(unsigned char filterKnown) { m_FilterKnown = filterKnown; }
    unsigned char GetFilterVersion() const { return m_FilterVersion; }
    void SetFilterVersion(unsigned char filterVersion) { m_FilterVersion = filterVersion; }
    unsigned char GetFilterPassword() const { return m_FilterPassword; }
    void SetFilterPassword(unsigned char filterPassword) { m_FilterPassword = filterPassword; }
    unsigned char GetFilterLan() const { return m_FilterLan; }
    void SetFilterLan(unsigned char filterLan) { m_FilterLan = filterLan; }
    void SetPingMin(unsigned pingMin) { m_PingMin = pingMin; }
    unsigned GetPingMax() const { return m_PingMax; }
    void SetPingMax(unsigned pingMax) { m_PingMax = pingMax; }
    void SetVersionMin(unsigned versionMin) { m_VersionMin = versionMin; }
    void SetVersionMax(unsigned versionMax) { m_VersionMax = versionMax; }

private:
    unsigned char m_FilterPing;      // +0x04
    unsigned char m_FilterKnown;     // +0x05
    unsigned char m_FilterVersion;   // +0x06
    unsigned char m_FilterAllowNewPlayers;   // +0x07
    unsigned char m_FilterPassword;  // +0x08
    unsigned char m_FilterLan;   // +0x09
    unsigned m_PingMin;               // +0x0c -- 0
    unsigned m_PingMax;               // +0x10 -- 1000
    unsigned char m_KnownLogin;       // +0x14 -- 1
    unsigned m_VersionMin;            // +0x18 -- DAT_0067ecb8
    unsigned m_VersionMax;            // +0x1c -- DAT_0067ecb8
    unsigned char m_AllowNewPlayers;          // +0x20 -- 1
    unsigned char m_Password;         // +0x21 -- 0
    unsigned char m_Lan;          // +0x22 -- 1
};
