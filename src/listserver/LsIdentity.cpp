// The list server's server identities and the table that holds each one for one address.
//
// Port-only: the original game has no list server program.

#include "LsIdentity.h"

#include "LsLog.h"
#include "LsText.h"
#include "msvcrt_compat.h"

#include <iterator>

bool ServerIdentityOf(const std::string& gameOpts, ServerIdentity* identity)
{
    // CLoginMgr::Read cuts the text at its first six ':': ports, max players, password, PvP, new
    // players, then the signature up to the sixth ':' and the id after it (atoi, 32-bit wrap).
    size_t fifth = 0;
    size_t sixth = 0;
    int colons = 0;
    for (size_t index = 0; index < gameOpts.size() && colons < 6; ++index)
    {
        if (gameOpts[index] != ':')
            continue;
        ++colons;
        if (colons == 5)
            fifth = index;
        else if (colons == 6)
            sixth = index;
    }
    if (colons < 6)
        return false;
    const unsigned int id = static_cast<unsigned int>(MsvcrtAtoi(gameOpts.c_str() + sixth + 1));
    if (id == 0xffffffffu)
        return false;
    identity->signature = gameOpts.substr(fifth + 1, sixth - fifth - 1);
    identity->id = id;
    return true;
}

CIdentityTable::CIdentityTable(const ServerSettings& settings, std::map<unsigned long long, HostEntry>* entries)
    : m_Settings(settings), m_Entries(entries)
{
}

void CIdentityTable::SetListed(HostEntry& entry, bool listed)
{
    if (entry.listed == listed)
        return;
    entry.listed = listed;
    if (listed)
        --m_Withheld;
    else
        ++m_Withheld;
}

bool CIdentityTable::HoldRanOut(const Record& record, DWORD now) const
{
    return now - record.releasedAt >= m_Settings.identityHoldSeconds * 1000;
}

// The holder's last entry with the identity went: the hold starts. A hold without an entry is kept
// only while its address has fewer than max_entries_per_address of them and the table fewer than
// max_entries; otherwise the identity passes at once. Holds are never pushed out by newer ones.
void CIdentityTable::StartHold(RecordIterator record)
{
    Record& data = record->second;
    const auto found = m_AddressHolds.find(data.holder);
    const unsigned long addressHolds = found != m_AddressHolds.end() ? found->second : 0;
    if (m_Holds >= m_Settings.maxEntries || addressHolds >= m_Settings.maxEntriesPerAddress)
    {
        Pass(record);
        return;
    }
    ++m_AddressHolds[data.holder];
    ++m_Holds;
    data.held = true;
    data.releasedAt = GetTickCount();
}

void CIdentityTable::EndHold(Record& data)
{
    if (!data.held)
        return;
    data.held = false;
    const auto found = m_AddressHolds.find(data.holder);
    if (found != m_AddressHolds.end() && --found->second == 0)
        m_AddressHolds.erase(found);
    --m_Holds;
}

// The identity passes to the address of the oldest entry with it, whose entries are listed; the
// record ends when no entry has the identity.
void CIdentityTable::Pass(RecordIterator record)
{
    Record& data = record->second;
    EndHold(data);
    if (data.entries.empty())
    {
        m_Records.erase(record);
        return;
    }
    const std::string previous = data.holder;
    const HostEntry& oldest = m_Entries->find(*data.entries.begin())->second;
    data.holder = oldest.address;
    data.holderEntries = 0;
    for (unsigned long long serial : data.entries)
    {
        HostEntry& entry = m_Entries->find(serial)->second;
        if (entry.address == data.holder)
        {
            ++data.holderEntries;
            SetListed(entry, true);
        }
    }
    LogEvent("server identity %s:%lu passed from %s to %s; entry %llu listed", QuoteForLog(record->first.signature).c_str(), record->first.id,
             previous.c_str(), data.holder.c_str(), oldest.serial);
}

void CIdentityTable::Attach(HostEntry& entry, unsigned long connectionNumber)
{
    entry.listed = true;
    if (m_Settings.identityHoldSeconds == 0 || !entry.hasIdentity)
        return;
    RecordIterator record = m_Records.find(entry.identity);
    if (record != m_Records.end() && record->second.held && HoldRanOut(record->second, GetTickCount()))
    {
        Pass(record);
        record = m_Records.find(entry.identity);
    }
    if (record == m_Records.end())
    {
        Record fresh;
        fresh.holder = entry.address;
        fresh.holderEntries = 0;
        fresh.held = false;
        fresh.releasedAt = 0;
        record = m_Records.emplace(entry.identity, fresh).first;
    }
    Record& data = record->second;
    data.entries.insert(entry.serial);
    if (data.holder == entry.address)
    {
        ++data.holderEntries;
        EndHold(data);
        return;
    }
    SetListed(entry, false);
    LogEvent("entry %llu of connection %lu not listed: its server identity is held by %s", entry.serial, connectionNumber, data.holder.c_str());
}

void CIdentityTable::Detach(const HostEntry& entry)
{
    if (!entry.listed)
        --m_Withheld;
    if (m_Settings.identityHoldSeconds == 0 || !entry.hasIdentity)
        return;
    const RecordIterator record = m_Records.find(entry.identity);
    if (record == m_Records.end() || record->second.entries.erase(entry.serial) == 0)
        return;
    // The holder's entries are the listed ones.
    if (entry.address == record->second.holder && --record->second.holderEntries == 0)
        StartHold(record);
}

void CIdentityTable::Tick()
{
    if (m_Holds == 0)
        return;
    const DWORD now = GetTickCount();
    for (RecordIterator record = m_Records.begin(); record != m_Records.end();)
    {
        // Pass erases at most this record.
        const RecordIterator next = std::next(record);
        if (record->second.held && HoldRanOut(record->second, now))
            Pass(record);
        record = next;
    }
}
