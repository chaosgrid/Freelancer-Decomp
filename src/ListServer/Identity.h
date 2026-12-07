// The list server's host entries and the server identities they carry: the pair (server signature,
// server id) that the client's list keeps once, and the table that lists an identity only for the
// address that registered it first.
//
// The client keeps the first row of each identity and drops the later ones (CLoginMgr::Read). An
// identity is therefore held by the first address that registers an entry with it: entries with
// the same identity from other addresses are kept and answered but not listed. The hold lasts while
// an entry of the holder with that identity exists and identity_hold_seconds after the last one
// went away; then the identity passes to the address of the oldest remaining entry with it.
//
// Port-only: the original game has no list server program.

#pragma once

#include "ServerSettings.h"

#include <map>
#include <set>
#include <string>
#include <vector>

struct HostProperty
{
    std::string Name;
    std::string Value;          // UTF-8, control characters replaced by spaces
};

// What the client's de-duplication compares: the text between the fifth and the sixth ':' of
// gameOpts, and the number after the sixth as atoi reads it.
struct ServerIdentity
{
    std::string Signature;
    unsigned long ID;

    bool operator<(const ServerIdentity& other) const
    {
        return Signature != other.Signature ? Signature < other.Signature : ID < other.ID;
    }
    bool operator==(const ServerIdentity& other) const { return Signature == other.Signature && ID == other.ID; }
};

struct HostEntry
{
    unsigned long long Serial;  // registration order; the first column of its row
    std::string Address;        // the registering connection's IPv4 address as DirectPlay reports it
    std::vector<HostProperty> Properties;   // of item 0, the session
    bool HasIdentity;           // gameOpts carries an identity the client reads
    ServerIdentity Identity;
    bool Listed;                // put into pages; false while another address holds the identity
};

// The identity a row with this gameOpts gives the client; false when the client drops such a row
// (fewer than six ':' or an id of -1), which is no identity.
bool ServerIdentityOf(const std::string& gameOpts, ServerIdentity* identity);

class IdentityTable
{
public:
    IdentityTable(const ServerSettings& settings, std::map<unsigned long long, HostEntry>* entries);

    // Takes up an entry that registers or changes its identity: sets entry.Listed.
    void Attach(HostEntry& entry, unsigned long connectionNumber);
    // Gives up an entry's identity (the entry goes, or its identity changes).
    void Detach(const HostEntry& entry);
    // Once a second: holds that ran out pass to the oldest remaining entry or end.
    void Tick();

    unsigned long GetWithheldCount() const { return m_Withheld; }
    size_t GetRecordCount() const { return m_Records.size(); }
    unsigned long GetHoldCount() const { return m_Holds; }

private:
    struct Record
    {
        std::string Holder;                     // the holding address
        std::set<unsigned long long> Entries;   // every entry with the identity, oldest first
        unsigned long HolderEntries;            // those of the holder
        bool Held;                              // the holder has none; the hold runs since releasedAt
        DWORD ReleasedAt;
    };
    typedef std::map<ServerIdentity, Record>::iterator RecordIterator;

    void SetListed(HostEntry& entry, bool listed);
    void StartHold(RecordIterator record);
    void EndHold(Record& record);
    void Pass(RecordIterator record);
    bool HoldRanOut(const Record& record, DWORD now) const;

    const ServerSettings& m_Settings;
    std::map<unsigned long long, HostEntry>* m_Entries;
    std::map<ServerIdentity, Record> m_Records;
    std::map<std::string, unsigned long> m_AddressHolds;    // running holds per holding address
    unsigned long m_Holds = 0;                              // running holds in total
    unsigned long m_Withheld = 0;                           // entries not listed
};
