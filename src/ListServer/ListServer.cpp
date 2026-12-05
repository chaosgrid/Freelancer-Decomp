// The list server's protocol.
//
// A connection goes through the handshake (Connect / ConnectRes, ConInfo / ConInfoRes) once and is
// then served HostData and Page. Nothing is answered with a failing HR in the handshake: the
// client would reconnect at once, without a pause. A connection the server does not want is not
// answered and is closed at its deadline. Messages of other types, malformed messages and messages
// in the wrong state are counted and not answered.
//
// Port-only: the original game has no list server program.

#include "ListServer.h"

#include "Log.h"
#include "Text.h"

#include "GunDll/Protocol.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

// Helpers local to this file.
namespace
{
    // The element name of Type: its first entry in Protocol.h's name table.
    constexpr const char* ElementName(GunMessageType type)
    {
        for (const GunMessageName& entry : g_GunMessageNames)
        {
            if (entry.type == type)
                return entry.element;
        }
        return "";
    }

    // The messages the server reads and the responses it writes.
    constexpr const char* ELEMENT_CONNECT = ElementName(GUN_TYPE_CONNECT);               // Connect
    constexpr const char* ELEMENT_CON_INFO = ElementName(GUN_TYPE_CON_INFO);             // ConInfo
    constexpr const char* ELEMENT_HOST_DATA = ElementName(GUN_TYPE_HOST_DATA);           // HostData
    constexpr const char* ELEMENT_PAGE = ElementName(GUN_TYPE_PAGE);                     // Page
    constexpr const char* ELEMENT_CONNECT_RES = ElementName(GUN_TYPE_CONNECT_RES);       // ConnectRes
    constexpr const char* ELEMENT_CON_INFO_RES = ElementName(GUN_TYPE_CON_INFO_RES);     // ConInfoRes
    constexpr const char* ELEMENT_HOST_DATA_RES = ElementName(GUN_TYPE_HOST_DATA_RES);   // HostDataRes
    constexpr const char* ELEMENT_PAGE_RES = ElementName(GUN_TYPE_PAGE_RES);             // PageRes

    const HRESULT HOSTDATA_INVALID = (HRESULT)0x80070057;     // E_INVALIDARG
    const HRESULT HOSTDATA_LIMIT = (HRESULT)0x80070005;       // E_ACCESSDENIED
    const size_t PAGE_HEAD_RESERVE = 160;   // bytes kept for the PageRes start and end tags

    std::string Format(const char* format, ...)
    {
        char text[512];
        va_list arguments;
        va_start(arguments, format);
        _vsnprintf_s(text, _TRUNCATE, format, arguments);
        va_end(arguments);
        return text;
    }

    const char* DestroyReason(DWORD reason)
    {
        switch (reason)
        {
        case 1:
            return "the client left";               // DPNDESTROYPLAYERREASON_NORMAL
        case 2:
            return "the link was lost";             // DPNDESTROYPLAYERREASON_CONNECTIONLOST
        case 3:
            return "the session ended";             // DPNDESTROYPLAYERREASON_SESSIONTERMINATED
        default:
            return "removed by the server";         // DPNDESTROYPLAYERREASON_HOSTDESTROYEDPLAYER
        }
    }

    const std::string* FindProperty(const std::vector<HostProperty>& properties, const char* name)
    {
        for (const HostProperty& property : properties)
        {
            if (NameEquals(property.name, name))
                return &property.value;
        }
        return nullptr;
    }

    // The value of the first attribute of a child element (the form of binary values: the
    // library reads the first attribute whatever its name).
    const std::string* FirstAttributeOfChild(const XMLMessage& document, int parent, const char* name)
    {
        const int child = FindChild(document, parent, name);
        if (child < 0 || document.elements[child].attributes.empty())
            return nullptr;
        return &document.elements[child].attributes[0].value;
    }
} // namespace

ListServer::ListServer(const ServerSettings& settings, Transport* transport, const KeyExchange* keys)
    : m_Settings(settings), m_Transport(transport), m_Keys(keys)
{
}

void ListServer::HandleEvent(const TransportEvent& event)
{
    if (event.kind == TRANSPORT_EVENT_CONNECTED)
    {
        HandleConnected(event);
        return;
    }
    if (event.kind == TRANSPORT_EVENT_GONE)
    {
        HandleGone(event);
        return;
    }
    const auto found = m_Connections.find(event.player);
    if (found == m_Connections.end())
        return;
    ClientConnection& connection = found->second;
    if (event.kind == TRANSPORT_EVENT_RECEIVED)
        HandleReceived(connection, event.data);
    else if (event.kind == TRANSPORT_EVENT_OVERSIZED)
        Close(connection, Format("limit max_message_bytes (a message of %lu bytes)", event.size).c_str());
    else if (event.kind == TRANSPORT_EVENT_FLOODED)
        Close(connection, "limit max_queued_bytes (the receive queue is full)");
}

void ListServer::HandleConnected(const TransportEvent& event)
{
    ClientConnection connection = {};
    connection.player = event.player;
    connection.number = m_NextNumber++;
    connection.address = event.address;
    connection.state = CONNECTION_NEW;
    connection.created = GetTickCount();
    connection.lastActivity = connection.created;
    connection.windowStart = connection.created;
    m_Connections[event.player] = connection;
    ++m_Accepted;
    LogEvent("connection %lu from %s accepted", connection.number, connection.address.c_str());
}

void ListServer::HandleGone(const TransportEvent& event)
{
    const auto found = m_Connections.find(event.player);
    if (found == m_Connections.end())
        return;
    ClientConnection& connection = found->second;
    const std::string reason = connection.closeReason.empty() ? DestroyReason(event.reason) : connection.closeReason;
    if (connection.entry != 0)
        RemoveEntry(connection, Format("connection %lu closed", connection.number).c_str());
    std::string counts;
    if (connection.unknown != 0)
        counts += Format(", %lu of unknown type", connection.unknown);
    if (connection.malformed != 0)
        counts += Format(", %lu malformed", connection.malformed);
    if (connection.outOfOrder != 0)
        counts += Format(", %lu out of order", connection.outOfOrder);
    LogEvent("connection %lu closed: %s (after %lu s%s)", connection.number, reason.c_str(),
            (GetTickCount() - connection.created) / 1000, counts.empty() ? "" : (counts + " messages ignored").c_str());
    m_Connections.erase(found);
}

void ListServer::HandleReceived(ClientConnection& connection, const std::string& data)
{
    if (connection.state == CONNECTION_CLOSING)
        return;
    const DWORD now = GetTickCount();
    if (now - connection.windowStart >= m_Settings.windowSeconds * 1000)
    {
        connection.windowStart = now;
        connection.windowMessages = 0;
        connection.windowPages = 0;
        connection.noticeLogged = false;
    }
    if (++connection.windowMessages > m_Settings.maxMessagesPerWindow)
    {
        Close(connection, "limit max_messages_per_window");
        return;
    }

    // One text with its NUL at the end and nowhere else, UTF-8, one element.
    const size_t size = data.size();
    XMLMessage document;
    const char* error = nullptr;
    if (size < 2 || data[size - 1] != 0 || memchr(data.data(), 0, size - 1) != nullptr || !IsUTF8(data.data(), size - 1) ||
        !ParseXML(data.data(), size - 1, &document, &error))
    {
        ++connection.malformed;
        ++m_Malformed;
        return;
    }
    const std::string& name = document.elements[0].name;
    void (ListServer::*handler)(ClientConnection&, const XMLMessage&) = nullptr;
    ConnectionState wanted = CONNECTION_READY;
    if (NameEquals(name, ELEMENT_CONNECT))
    {
        handler = &ListServer::HandleConnect;
        wanted = CONNECTION_NEW;
    }
    else if (NameEquals(name, ELEMENT_CON_INFO))
    {
        handler = &ListServer::HandleConInfo;
        wanted = CONNECTION_KEY_EXCHANGE;
    }
    else if (NameEquals(name, ELEMENT_HOST_DATA))
    {
        handler = &ListServer::HandleHostData;
    }
    else if (NameEquals(name, ELEMENT_PAGE))
    {
        handler = &ListServer::HandlePage;
    }
    if (handler == nullptr)
    {
        ++connection.unknown;
        ++m_Unknown;
        return;
    }
    if (connection.state != wanted)
    {
        ++connection.outOfOrder;
        ++m_OutOfOrder;
        return;
    }
    (this->*handler)(connection, document);
}

// <Connect Cx ProtoVer/>: ConnectRes with the Cx, a Random and the public key.
void ListServer::HandleConnect(ClientConnection& connection, const XMLMessage& document)
{
    const std::string* const cxText = FindAttribute(document, 0, g_GunAttr_Cx);
    unsigned long cx = 0;
    if (cxText == nullptr || !ParseHex(*cxText, &cx))
    {
        ++connection.malformed;
        ++m_Malformed;
        return;
    }
    const std::string text = Format("<%s %s=\"0x%lx\" %s=\"0x0\" %s=\"%ld\" ><%s %s=\"", ELEMENT_CONNECT_RES, g_GunAttr_Cx, cx,
                                    g_GunAttr_HR, g_GunAttr_Random, m_Keys->GetRandom(), g_GunAttr_RSAKey, g_GunAttr_Val) +
                             m_Keys->GetPublicKeyText() + "\"/></" + ELEMENT_CONNECT_RES + ">";
    m_Transport->Send(connection.player, text);
    connection.state = CONNECTION_KEY_EXCHANGE;
    connection.lastActivity = GetTickCount();
}

// <ConInfo Cx Locale AppGuid><CdKey Val/><Random Val/></ConInfo>: the key exchange checked, then
// ConInfoRes. A failed check leaves the connection unanswered until its handshake deadline.
void ListServer::HandleConInfo(ClientConnection& connection, const XMLMessage& document)
{
    const std::string* const cxText = FindAttribute(document, 0, g_GunAttr_Cx);
    const std::string* const cdKeyText = FirstAttributeOfChild(document, 0, g_GunAttr_CDKey);
    const std::string* const wrappedText = FirstAttributeOfChild(document, 0, g_GunAttr_Random);
    unsigned long cx = 0;
    std::vector<unsigned char> cdKey;
    std::vector<unsigned char> wrappedKey;
    if (cxText == nullptr || !ParseHex(*cxText, &cx) || cdKeyText == nullptr || !Decode64(*cdKeyText, MAX_CD_KEY_BYTES, &cdKey) ||
        wrappedText == nullptr || !Decode64(*wrappedText, WRAPPED_KEY_BYTES, &wrappedKey))
    {
        ++connection.malformed;
        ++m_Malformed;
        return;
    }
    const char* why = nullptr;
    if (!m_Keys->CheckKeyName(wrappedKey, cdKey, &why))
    {
        connection.state = CONNECTION_NOT_SERVED;
        LogEvent("connection %lu: key exchange failed (%s); not served", connection.number, why);
        return;
    }
    m_Transport->Send(connection.player, Format("<%s %s=\"0x%lx\" %s=\"0x0\" %s=\"0\" />", ELEMENT_CON_INFO_RES, g_GunAttr_Cx, cx,
                                                g_GunAttr_HR, g_GunAttr_Time));
    connection.state = CONNECTION_READY;
    connection.lastActivity = GetTickCount();
}

// Item 0 of a New or Mod list: its properties, every attribute but itemID. Items with other ids
// (players) are not kept. False with a reason for a malformed list.
bool ListServer::ReadSessionItem(const XMLMessage& document, int list, bool* found, std::vector<HostProperty>* properties,
                                  const char** why) const
{
    *found = false;
    properties->clear();
    if (list < 0)
        return true;
    for (size_t index = 0; index < document.elements.size(); ++index)
    {
        const XMLElement& item = document.elements[index];
        if (item.parent != list || !NameEquals(item.name, g_GunAttr_Item))
            continue;
        const std::string* const idText = FindAttribute(document, (int)index, g_GunAttr_ItemID);
        long id = 0;
        if (idText == nullptr || !ParseInt(*idText, &id))
        {
            *why = "an item without ItemId";
            return false;
        }
        if (id != 0)
            continue;
        if (*found)
        {
            *why = "item 0 twice in one list";
            return false;
        }
        *found = true;
        for (const XMLAttribute& attribute : item.attributes)
        {
            if (NameEquals(attribute.name, g_GunAttr_ItemID))
                continue;
            if (FindProperty(*properties, attribute.name.c_str()) != nullptr)
            {
                *why = "a property twice in one item";
                return false;
            }
            if (UTF16Length(attribute.value) > m_Settings.maxPropertyChars)
            {
                *why = "a value longer than max_property_chars";
                return false;
            }
            properties->push_back({attribute.name, CleanText(attribute.value)});
        }
    }
    return true;
}

// <HostData Cx><HostData><New/><Mod/><Del/></HostData></HostData>: the connection's entry made,
// changed or removed, all or nothing; then HostDataRes. A refused HostData changes nothing; the
// client does not read the HR of HostDataRes.
void ListServer::HandleHostData(ClientConnection& connection, const XMLMessage& document)
{
    const std::string* const cxText = FindAttribute(document, 0, g_GunAttr_Cx);
    const int data = FindChild(document, 0, g_GunAttr_HostData);
    unsigned long cx = 0;
    if (cxText == nullptr || !ParseHex(*cxText, &cx) || data < 0)
    {
        ++connection.malformed;
        ++m_Malformed;
        return;
    }
    connection.lastActivity = GetTickCount();

    const char* why = nullptr;
    HRESULT hr = HOSTDATA_INVALID;
    bool newFound = false;
    bool modFound = false;
    bool deleted = false;
    std::vector<HostProperty> newProperties;
    std::vector<HostProperty> modProperties;
    if (ReadSessionItem(document, FindChild(document, data, g_GunAttr_New), &newFound, &newProperties, &why) &&
        ReadSessionItem(document, FindChild(document, data, g_GunAttr_Mod), &modFound, &modProperties, &why))
    {
        const int del = FindChild(document, data, g_GunAttr_Del);
        for (size_t index = 0; del >= 0 && index < document.elements.size() && why == nullptr; ++index)
        {
            const XMLElement& item = document.elements[index];
            if (item.parent != del || !NameEquals(item.name, g_GunAttr_Item))
                continue;
            const std::string* const numText = FindAttribute(document, (int)index, g_GunAttr_Num);
            long id = 0;
            if (numText == nullptr || !ParseInt(*numText, &id))
                why = "a deleted item without Num";
            else if (id == 0)
                deleted = true;
        }
    }

    // The entry as this message leaves it: New replaces item 0, Mod changes it (an empty value
    // removes a property), Del of item 0 removes it.
    const auto current = connection.entry != 0 ? m_Entries.find(connection.entry) : m_Entries.end();
    bool exists = current != m_Entries.end();
    std::vector<HostProperty> result = exists ? current->second.properties : std::vector<HostProperty>();
    if (why == nullptr)
    {
        if (newFound)
        {
            result = newProperties;
            exists = true;
        }
        if (modFound && exists)
        {
            for (const HostProperty& property : modProperties)
            {
                auto at = result.begin();
                while (at != result.end() && !NameEquals(at->name, property.name.c_str()))
                    ++at;
                if (property.value.empty() && at != result.end())
                    result.erase(at);
                else if (!property.value.empty() && at != result.end())
                    at->value = property.value;
                else if (!property.value.empty())
                    result.push_back(property);
            }
        }
        if (deleted)
            exists = false;
        const std::string* const gameOpts = FindProperty(result, "GameOpts");
        if (exists && result.size() > m_Settings.maxProperties)
            why = "more properties than max_properties";
        else if (exists && gameOpts != nullptr && !IsPrintableASCII(*gameOpts))
            why = "GameOpts is not printable ASCII";
    }

    if (why != nullptr)
    {
        ++m_HostDataRefused;
        Notice(connection, "connection %lu: HostData refused: %s", connection.number, why);
    }
    else if (!exists && current != m_Entries.end())
    {
        RemoveEntry(connection, "removed by its host");
        hr = S_OK;
    }
    else if (exists && current != m_Entries.end())
    {
        // The number of properties that changed, for the log.
        unsigned long changed = 0;
        const std::vector<HostProperty>& before = current->second.properties;
        for (const HostProperty& property : result)
        {
            const std::string* const old = FindProperty(before, property.name.c_str());
            changed += old == nullptr || *old != property.value;
        }
        for (const HostProperty& property : before)
            changed += FindProperty(result, property.name.c_str()) == nullptr;
        HostEntry& entry = current->second;
        entry.properties = result;
        if (changed != 0)
            LogEvent("entry %llu changed by connection %lu (%lu properties)", connection.entry, connection.number, changed);
        // A changed identity is given up and taken up again, as by a new registration.
        const std::string* const gameOpts = FindProperty(result, "GameOpts");
        ServerIdentity identity;
        const bool hasIdentity = gameOpts != nullptr && ServerIdentityOf(*gameOpts, &identity);
        if (hasIdentity != entry.hasIdentity || (hasIdentity && !(identity == entry.identity)))
        {
            m_Identities.Detach(entry);
            entry.hasIdentity = hasIdentity;
            entry.identity = identity;
            m_Identities.Attach(entry, connection.number);
        }
        hr = S_OK;
    }
    else if (exists)
    {
        unsigned long& addressEntries = m_AddressEntries[connection.address];
        if (!IsIPv4(connection.address.c_str()))
        {
            Notice(connection, "connection %lu: HostData refused: the address %s is not IPv4", connection.number, connection.address.c_str());
        }
        else if (addressEntries >= m_Settings.maxEntriesPerAddress)
        {
            Notice(connection, "connection %lu: HostData refused: limit max_entries_per_address", connection.number);
            hr = HOSTDATA_LIMIT;
        }
        else if (m_Entries.size() >= m_Settings.maxEntries)
        {
            Notice(connection, "connection %lu: HostData refused: limit max_entries", connection.number);
            hr = HOSTDATA_LIMIT;
        }
        else
        {
            const std::string* const name = FindProperty(result, g_GunProp_GName);
            const std::string* const gameOpts = FindProperty(result, "GameOpts");
            HostEntry& entry = m_Entries[m_NextSerial];
            entry.serial = m_NextSerial++;
            entry.address = connection.address;
            entry.properties = result;
            entry.hasIdentity = gameOpts != nullptr && ServerIdentityOf(*gameOpts, &entry.identity);
            connection.entry = entry.serial;
            ++addressEntries;
            ++m_Registered;
            LogEvent("entry %llu registered by connection %lu (%s): name %s, GameOpts %s", entry.serial, connection.number,
                     connection.address.c_str(), QuoteForLog(name != nullptr ? *name : std::string()).c_str(),
                     QuoteForLog(gameOpts != nullptr ? *gameOpts : std::string()).c_str());
            m_Identities.Attach(entry, connection.number);
            hr = S_OK;
        }
        if (addressEntries == 0)
            m_AddressEntries.erase(connection.address);
        if (hr != S_OK)
            ++m_HostDataRefused;
    }
    else
    {
        hr = S_OK;
    }
    m_Transport->Send(connection.player, Format("<%s %s=\"0x%lx\" %s=\"0x%lx\" />", ELEMENT_HOST_DATA_RES, g_GunAttr_Cx, cx,
                                                g_GunAttr_HR, (unsigned long)hr));
}

// <Row A=serial A=GName A=GameDesc A=GameV A=gameOpts A=address />: the client reads columns 1 to
// 5; every row has all six.
void ListServer::AppendRow(std::string* out, const HostEntry& entry) const
{
    static const char* const COLUMNS[] = {g_GunProp_GName, "GameDesc", g_GunProp_GameV, "GameOpts"};
    *out += Format("<%s %s=\"%llu\" ", g_GunAttr_Row, g_GunAttr_RowColumn, entry.serial);
    for (const char* column : COLUMNS)
    {
        const std::string* const value = FindProperty(entry.properties, column);
        *out += g_GunAttr_RowColumn;
        *out += "=\"";
        if (value != nullptr)
            AppendEscaped(out, *value);
        *out += "\" ";
    }
    *out += g_GunAttr_RowColumn;
    *out += "=\"" + entry.address + "\" />";
}

// <Page Cx Vid PageNo Num Str/>: page 0 starts a pass over the listed entries in registration
// order, the page after the last one answered continues it after the last row sent, any other page
// number is answered with an empty page. An empty page ends the client's pass. Entries not listed
// (their server identity is held by another address) are passed over.
void ListServer::HandlePage(ClientConnection& connection, const XMLMessage& document)
{
    const std::string* const cxText = FindAttribute(document, 0, g_GunAttr_Cx);
    const std::string* const pageText = FindAttribute(document, 0, g_GunAttr_PageNo);
    const std::string* const vidText = FindAttribute(document, 0, g_GunAttr_Vid);
    unsigned long cx = 0;
    long pageNo = 0;
    long vid = 0;
    if (cxText == nullptr || !ParseHex(*cxText, &cx) || (pageText != nullptr && !ParseInt(*pageText, &pageNo)) ||
        (vidText != nullptr && !ParseInt(*vidText, &vid)))
    {
        ++connection.malformed;
        ++m_Malformed;
        return;
    }
    connection.lastActivity = GetTickCount();
    ++m_Pages;
    const bool limited = ++connection.windowPages > m_Settings.maxPagesPerWindow;
    if (limited)
    {
        Notice(connection, "connection %lu: limit max_pages_per_window; empty pages until the window ends", connection.number);
        connection.inPass = false;
    }
    else if (pageNo == 0)
    {
        connection.inPass = true;
        connection.nextPage = 1;
        connection.cursor = 0;
        connection.rowsSent = 0;
    }
    else if (connection.inPass && pageNo == connection.nextPage)
    {
        ++connection.nextPage;
    }
    else
    {
        connection.inPass = false;
    }

    std::string rows;
    unsigned long count = 0;
    const unsigned long index = connection.inPass ? connection.rowsSent : 0;
    if (connection.inPass)
    {
        std::string row;
        for (auto at = m_Entries.upper_bound(connection.cursor); at != m_Entries.end() && count < m_Settings.maxRowsPerPage; ++at)
        {
            if (!at->second.listed)
                continue;
            row.clear();
            AppendRow(&row, at->second);
            if (count != 0 && rows.size() + row.size() + PAGE_HEAD_RESERVE > m_Settings.maxPageBytes)
                break;
            rows += row;
            ++count;
            connection.cursor = at->first;
        }
        connection.rowsSent += count;
        if (count == 0)
            connection.inPass = false;
    }
    if (m_Transport->GetSendQueueBytes(connection.player) > m_Settings.maxSendQueueBytes)
    {
        Close(connection, "limit max_send_queue_bytes");
        return;
    }
    m_Transport->Send(connection.player, Format("<%s %s=\"0x%lx\" %s=\"0x0\" %s=\"%lu\" %s=\"%ld\" %s=\"%lu\" %s=\"%lu\" >",
                                                ELEMENT_PAGE_RES, g_GunAttr_Cx, cx, g_GunAttr_HR, g_GunAttr_Cnt, count,
                                                g_GunAttr_Vid, vid, g_GunAttr_VIdx, index, g_GunAttr_VTotal,
                                                (unsigned long)(m_Entries.size() - m_Identities.GetWithheldCount())) +
                                             rows + "</" + ELEMENT_PAGE_RES + ">");
}

// A refusal or limit in the log, at most once per connection and rate window.
void ListServer::Notice(ClientConnection& connection, const char* format, ...)
{
    if (connection.noticeLogged)
        return;
    connection.noticeLogged = true;
    char text[512];
    va_list arguments;
    va_start(arguments, format);
    _vsnprintf_s(text, _TRUNCATE, format, arguments);
    va_end(arguments);
    LogEvent("%s", text);
}

void ListServer::Close(ClientConnection& connection, const char* reason)
{
    if (connection.state == CONNECTION_CLOSING)
        return;
    if (connection.entry != 0)
        RemoveEntry(connection, Format("connection %lu is closed", connection.number).c_str());
    connection.state = CONNECTION_CLOSING;
    connection.closeReason = reason;
    m_Transport->RemoveClient(connection.player);
}

void ListServer::RemoveEntry(ClientConnection& connection, const char* why)
{
    const auto found = m_Entries.find(connection.entry);
    if (found != m_Entries.end())
    {
        const auto count = m_AddressEntries.find(found->second.address);
        if (count != m_AddressEntries.end() && --count->second == 0)
            m_AddressEntries.erase(count);
        m_Identities.Detach(found->second);
        m_Entries.erase(found);
        LogEvent("entry %llu removed: %s", connection.entry, why);
    }
    connection.entry = 0;
}

void ListServer::Tick()
{
    m_Identities.Tick();
    const DWORD now = GetTickCount();
    for (auto& pair : m_Connections)
    {
        ClientConnection& connection = pair.second;
        if (connection.state == CONNECTION_CLOSING)
            continue;
        if (connection.state != CONNECTION_READY && now - connection.created >= m_Settings.handshakeSeconds * 1000)
            Close(connection, connection.state == CONNECTION_NOT_SERVED ? "not served (key exchange failed)" : "handshake deadline");
        else if (connection.state == CONNECTION_READY && connection.entry == 0 && now - connection.lastActivity >= m_Settings.idleSeconds * 1000)
            Close(connection, "idle deadline");
    }
}

void ListServer::LogTotals() const
{
    LogLine("totals: %lu connections accepted, %lu entries registered, %lu HostData refused, %lu pages answered, ignored messages: %lu of "
            "unknown type, %lu malformed, %lu out of order; %lu entries (%lu not listed), %lu server identities (%lu held without an entry) "
            "and %lu connections at the end",
            m_Accepted, m_Registered, m_HostDataRefused, m_Pages, m_Unknown, m_Malformed, m_OutOfOrder,
            (unsigned long)m_Entries.size(), m_Identities.GetWithheldCount(), (unsigned long)m_Identities.GetRecordCount(),
            m_Identities.GetHoldCount(), (unsigned long)m_Connections.size());
}
