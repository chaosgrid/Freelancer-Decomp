// The list server's transport over DirectPlay 8.
//
// The session: client/server, no password, no DPNSVR registration, no answers to enumeration
// queries, DirectPlay's fast signing unless signed_session is 0, no NAT traversal (the operator
// forwards the port), Freelancer's application GUID. Connects are accepted without reply data,
// which the client would read as messages.
//
// Port-only: the original game has no list server program.

// This file holds the storage of the DirectPlay GUIDs that dplay8_min.h declares.
#define INITGUID

#include "LsTransport.h"

#include "LsLog.h"
#include "LsText.h"

#include <stdio.h>
#include <string.h>

#include <new>

const GUID FREELANCER_APP_GUID = {0xa690f026, 0x26f0, 0x4e57, {0xac, 0xa0, 0xec, 0xf8, 0x68, 0xe4, 0x8d, 0x21}};

namespace
{
    const DWORD SESSION_NO_DPNSVR = 0x0040;     // DPNSESSION_NODPNSVR
    const DWORD SESSION_NO_ENUMS = 0x0100;      // DPNSESSION_NOENUMS (DirectPlay 9)
    const DWORD SESSION_FAST_SIGNED = 0x0200;   // DPNSESSION_FAST_SIGNED (DirectPlay 9)
    const HRESULT INVALID_DEVICE_ADDRESS = static_cast<HRESULT>(0x80158320);   // DPNERR_INVALIDDEVICEADDRESS
    const DWORD UNSIGNED_CONNECT_RETRIES = 2;
    const DWORD CLOSE_IMMEDIATE = 0x0001;       // DPNCLOSE_IMMEDIATE (DirectPlay 9)
    const DWORD SEND_GUARANTEED = 0x0008;       // DPNSEND_GUARANTEED
    const DWORD TRAVERSAL_NONE = 0;             // DPNA_TRAVERSALMODE_NONE
    const size_t EVENT_OVERHEAD = 64;           // bytes counted per queued event

    // DPN_CAPS_EX of DirectPlay 9: with maxRecvMsgSize DirectPlay discards a larger message as it
    // arrives, without assembling it, and never hands it to the handler; the connection stays.
    struct CapsEx
    {
        DWORD size;
        DWORD flags;
        DWORD connectTimeout;
        DWORD connectRetries;
        DWORD timeoutUntilKeepAlive;
        DWORD maxRecvMsgSize;
        DWORD numSendRetries;
        DWORD maxSendRetryInterval;
        DWORD dropThresholdRate;
        DWORD throttleRate;
        DWORD numHardDisconnectSends;
        DWORD maxHardDisconnectPeriod;
    };

    // The IPv4 adapter GUIDs of DirectPlay's TCP/IP provider carry the adapter's address in bytes
    // 4 to 7, each XORed with these bytes; the other bytes are the same for every IPv4 adapter.
    // The GUID of an address that is not listed (the loopback address) is made the same way.
    const unsigned char ADDRESS_MASK[4] = {0x00, 0x7b, 0x97, 0x43};
    // The common bytes as DirectPlay 9's provider has them, for a machine that lists no IPv4
    // adapter.
    const GUID IPV4_ADAPTER_BASE = {0x4ce725f6, 0x0000, 0x0000, {0xba, 0x6f, 0x11, 0xf9, 0x65, 0xbc, 0x42, 0x99}};

    GUID AdapterGUID(const GUID& base, const unsigned char address[4])
    {
        GUID guid = base;
        unsigned char* const bytes = reinterpret_cast<unsigned char*>(&guid);
        for (int index = 0; index < 4; ++index)
            bytes[4 + index] = address[index] ^ ADDRESS_MASK[index];
        return guid;
    }

    std::string AdapterAddress(const GUID& guid)
    {
        const unsigned char* const bytes = reinterpret_cast<const unsigned char*>(&guid);
        char text[32];
        _snprintf_s(text, _TRUNCATE, "%u.%u.%u.%u", bytes[4] ^ ADDRESS_MASK[0], bytes[5] ^ ADDRESS_MASK[1], bytes[6] ^ ADDRESS_MASK[2],
                    bytes[7] ^ ADDRESS_MASK[3]);
        return text;
    }

    bool ParseAddress(const char* text, unsigned char address[4])
    {
        unsigned int parts[4] = {};
        if (!IsIPv4(text) || sscanf_s(text, "%u.%u.%u.%u", &parts[0], &parts[1], &parts[2], &parts[3]) != 4)
            return false;
        for (int index = 0; index < 4; ++index)
            address[index] = static_cast<unsigned char>(parts[index]);
        return true;
    }

    // The "hostname" component of an address as ASCII text (an IP address).
    bool AddressText(IDirectPlay8Address* address, std::string* text)
    {
        wchar_t buffer[64] = {};
        DWORD size = sizeof(buffer) - sizeof(wchar_t);
        DWORD type = 0;
        if (address == nullptr || address->GetComponentByName(L"hostname", buffer, &size, &type) < 0 || type != DPNA_DATATYPE_STRING)
            return false;
        text->clear();
        for (const wchar_t* cursor = buffer; *cursor != 0; ++cursor)
        {
            const wchar_t character = *cursor;
            const bool allowed = (character >= L'0' && character <= L'9') || (character >= L'a' && character <= L'f') ||
                                 (character >= L'A' && character <= L'F') || character == L'.' || character == L':' || character == L'%';
            if (!allowed)
                return false;
            *text += static_cast<char>(character);
        }
        return !text->empty();
    }
}

CTransport::CTransport()
{
    InitializeCriticalSection(&m_Lock);
}

CTransport::~CTransport()
{
    Stop();
    if (m_Wake != nullptr)
        CloseHandle(m_Wake);
    DeleteCriticalSection(&m_Lock);
}

void CTransport::Push(TransportEvent&& event, size_t bytes)
{
    m_Events.push_back(std::move(event));
    m_QueuedBytes += bytes + EVENT_OVERHEAD;
    SetEvent(m_Wake);
}

void CTransport::Forget(const Peer* peer)
{
    const auto found = m_AddressConnections.find(peer->address);
    if (found != m_AddressConnections.end() && --found->second == 0)
        m_AddressConnections.erase(found);
    --m_Connections;
}

// One line per second at most; the refusals in between are counted and logged by Tick.
void CTransport::NoteRefusal(const std::string& address, const char* limit)
{
    const DWORD now = GetTickCount();
    bool log = false;
    unsigned long notLogged = 0;
    EnterCriticalSection(&m_Lock);
    ++m_Counts.refused;
    if (now - m_LastRefusalLog >= 1000)
    {
        log = true;
        notLogged = m_RefusalsNotLogged;
        m_RefusalsNotLogged = 0;
        m_LastRefusalLog = now;
    }
    else
    {
        ++m_RefusalsNotLogged;
    }
    LeaveCriticalSection(&m_Lock);
    if (log && notLogged != 0)
        LogEvent("connect from %s refused: limit %s (%lu earlier refusals not logged)", address.c_str(), limit, notLogged);
    else if (log)
        LogEvent("connect from %s refused: limit %s", address.c_str(), limit);
}

HRESULT CTransport::HandleIndicateConnect(DPNMSG_INDICATE_CONNECT* indicate)
{
    std::string address;
    if (!AddressText(indicate->pAddressPlayer, &address))
    {
        NoteRefusal("(unreadable address)", "address");
        return E_FAIL;
    }
    Peer* const peer = new (std::nothrow) Peer;
    if (peer == nullptr)
        return E_OUTOFMEMORY;
    peer->address = address;
    const char* limit = nullptr;
    EnterCriticalSection(&m_Lock);
    const auto found = m_AddressConnections.find(address);
    if (!m_Accepting)
        limit = "(shutting down)";
    else if (m_Connections >= m_Settings->maxConnections)
        limit = "max_connections";
    else if (found != m_AddressConnections.end() && found->second >= m_Settings->maxConnectionsPerAddress)
        limit = "max_connections_per_address";
    if (limit == nullptr)
    {
        ++m_Connections;
        ++m_AddressConnections[address];
    }
    LeaveCriticalSection(&m_Lock);
    if (limit != nullptr)
    {
        delete peer;
        NoteRefusal(address, limit);
        return E_FAIL;
    }
    indicate->pvPlayerContext = peer;
    indicate->pvReplyData = nullptr;
    indicate->dwReplyDataSize = 0;
    return S_OK;
}

// The size is checked before anything is copied.
void CTransport::HandleReceive(const DPNMSG_RECEIVE* receive)
{
    if (receive->pvPlayerContext == nullptr)
        return;
    const unsigned long size = receive->dwReceiveDataSize;
    if (size > m_Settings->maxMessageBytes)
    {
        TransportEvent event = {TRANSPORT_EVENT_OVERSIZED, receive->dpnidSender, std::string(), std::string(), size, 0};
        EnterCriticalSection(&m_Lock);
        ++m_Counts.oversized;
        if (m_Flooded.insert(receive->dpnidSender).second)
            Push(std::move(event), 0);
        LeaveCriticalSection(&m_Lock);
        return;
    }
    TransportEvent event = {TRANSPORT_EVENT_RECEIVED, receive->dpnidSender, std::string(),
                            std::string(reinterpret_cast<const char*>(receive->pReceiveData), size), size, 0};
    EnterCriticalSection(&m_Lock);
    if (m_Flooded.count(receive->dpnidSender) != 0)
    {
        // Already reported for closing: nothing more from it is read.
    }
    else if (m_QueuedBytes + size + EVENT_OVERHEAD > m_Settings->maxQueuedBytes)
    {
        ++m_Counts.dropped;
        m_Flooded.insert(receive->dpnidSender);
        event.kind = TRANSPORT_EVENT_FLOODED;
        event.data.clear();
        Push(std::move(event), 0);
    }
    else
    {
        Push(std::move(event), size);
    }
    LeaveCriticalSection(&m_Lock);
}

HRESULT WINAPI CTransport::HandleMessage(void* context, DWORD id, void* message)
{
    CTransport* const self = static_cast<CTransport*>(context);
    switch (id)
    {
    case DPN_MSGID_INDICATE_CONNECT:
        return self->HandleIndicateConnect(static_cast<DPNMSG_INDICATE_CONNECT*>(message));
    case DPN_MSGID_INDICATED_CONNECT_ABORTED:
    {
        Peer* const peer = static_cast<Peer*>(static_cast<DPNMSG_INDICATED_CONNECT_ABORTED*>(message)->pvPlayerContext);
        if (peer != nullptr)
        {
            EnterCriticalSection(&self->m_Lock);
            self->Forget(peer);
            LeaveCriticalSection(&self->m_Lock);
            delete peer;
        }
        return S_OK;
    }
    case DPN_MSGID_CREATE_PLAYER:
    {
        // The server's own player has no context.
        const DPNMSG_CREATE_PLAYER* const create = static_cast<const DPNMSG_CREATE_PLAYER*>(message);
        const Peer* const peer = static_cast<const Peer*>(create->pvPlayerContext);
        if (peer == nullptr)
            return S_OK;
        TransportEvent event = {TRANSPORT_EVENT_CONNECTED, create->dpnidPlayer, peer->address, std::string(), 0, 0};
        EnterCriticalSection(&self->m_Lock);
        self->Push(std::move(event), 0);
        LeaveCriticalSection(&self->m_Lock);
        return S_OK;
    }
    case DPN_MSGID_DESTROY_PLAYER:
    {
        const DPNMSG_DESTROY_PLAYER* const destroy = static_cast<const DPNMSG_DESTROY_PLAYER*>(message);
        Peer* const peer = static_cast<Peer*>(destroy->pvPlayerContext);
        if (peer == nullptr)
            return S_OK;
        TransportEvent event = {TRANSPORT_EVENT_GONE, destroy->dpnidPlayer, std::string(), std::string(), 0, destroy->dwReason};
        EnterCriticalSection(&self->m_Lock);
        self->Forget(peer);
        self->m_Flooded.erase(destroy->dpnidPlayer);
        self->Push(std::move(event), 0);
        LeaveCriticalSection(&self->m_Lock);
        delete peer;
        return S_OK;
    }
    case DPN_MSGID_RECEIVE:
        self->HandleReceive(static_cast<const DPNMSG_RECEIVE*>(message));
        return S_OK;
    case DPN_MSGID_ENUM_HOSTS_QUERY:
        // Not raised with DPNSESSION_NOENUMS; a failure keeps DirectPlay from answering.
        return E_FAIL;
    default:
        return S_OK;
    }
}

// The IPv4 adapters DirectPlay lists, and the GUID base for addresses it does not list.
void CTransport::ListIPv4Adapters(std::vector<GUID>* adapters, GUID* base)
{
    *base = IPV4_ADAPTER_BASE;
    DWORD size = 0;
    DWORD count = 0;
    m_Server->EnumServiceProviders(&CLSID_DP8SP_TCPIP, nullptr, nullptr, &size, &count, 0);
    if (size == 0)
        return;
    std::vector<unsigned char> buffer(size);
    if (m_Server->EnumServiceProviders(&CLSID_DP8SP_TCPIP, nullptr, reinterpret_cast<DPN_SERVICE_PROVIDER_INFO*>(buffer.data()), &size,
                                       &count, 0) < 0)
        return;
    const DPN_SERVICE_PROVIDER_INFO* const infos = reinterpret_cast<const DPN_SERVICE_PROVIDER_INFO*>(buffer.data());
    for (DWORD index = 0; index < count; ++index)
    {
        if (infos[index].pwszName == nullptr || wcsstr(infos[index].pwszName, L"IPv4") == nullptr)
            continue;
        if (adapters->empty())
            *base = infos[index].guid;
        adapters->push_back(infos[index].guid);
    }
}

void CTransport::LogListening()
{
    DWORD count = 0;
    m_Server->GetLocalHostAddresses(nullptr, &count, 0);
    if (count == 0 || count > 64)
        return;
    std::vector<IDirectPlay8Address*> addresses(count, nullptr);
    if (m_Server->GetLocalHostAddresses(addresses.data(), &count, 0) < 0)
        return;
    for (DWORD index = 0; index < count; ++index)
    {
        std::string host;
        DWORD port = 0;
        DWORD size = sizeof(port);
        DWORD type = 0;
        if (AddressText(addresses[index], &host) && addresses[index]->GetComponentByName(L"port", &port, &size, &type) >= 0)
            LogLine("listening on %s port %lu", host.c_str(), port);
        addresses[index]->Release();
    }
}

bool CTransport::Start(const ServerSettings& settings, std::string* error)
{
    m_Settings = &settings;
    m_Wake = CreateEventA(nullptr, FALSE, FALSE, nullptr);
    char text[160];
    HRESULT result =
        CoCreateInstance(CLSID_DirectPlay8Server, nullptr, CLSCTX_INPROC_SERVER, IID_IDirectPlay8Server, reinterpret_cast<void**>(&m_Server));
    if (result < 0 || m_Wake == nullptr)
    {
        m_Server = nullptr;
        _snprintf_s(text, _TRUNCATE, "DirectPlay 8 is not available (0x%08lx); the Windows feature DirectPlay must be enabled", result);
        *error = text;
        return false;
    }
    result = m_Server->Initialize(this, &CTransport::HandleMessage, 0);
    if (result < 0)
    {
        _snprintf_s(text, _TRUNCATE, "IDirectPlay8Server::Initialize failed (0x%08lx)", result);
        *error = text;
        return false;
    }
    // The receive limit; without signing also fewer repeats of the answer to a connect, which an
    // unsigned session sends to any source address, forged or not.
    CapsEx caps = {};
    caps.size = sizeof(caps);
    bool limited = false;
    if (m_Server->GetCaps(reinterpret_cast<DPN_CAPS*>(&caps), 0) >= 0)
    {
        caps.maxRecvMsgSize = settings.maxMessageBytes;
        if (settings.signedSession == 0)
            caps.connectRetries = UNSIGNED_CONNECT_RETRIES;
        limited = m_Server->SetCaps(reinterpret_cast<DPN_CAPS*>(&caps), 0) >= 0;
    }
    if (!limited)
        LogLine("DirectPlay takes no receive limit; a connection that sends a larger message is closed");

    // The devices: one adapter, or every IPv4 adapter and the loopback address.
    std::vector<GUID> adapters;
    GUID base;
    ListIPv4Adapters(&adapters, &base);
    std::vector<GUID> devices;
    if (settings.bindAddress[0] != 0)
    {
        unsigned char address[4];
        if (!ParseAddress(settings.bindAddress, address))
        {
            *error = std::string("bind address is not a dotted IPv4 address: ") + settings.bindAddress;
            return false;
        }
        devices.push_back(AdapterGUID(base, address));
    }
    else
    {
        const unsigned char loopback[4] = {127, 0, 0, 1};
        devices = adapters;
        devices.push_back(AdapterGUID(base, loopback));
    }
    std::vector<IDirectPlay8Address*> deviceAddresses;
    for (const GUID& device : devices)
    {
        IDirectPlay8Address* deviceAddress = nullptr;
        if (CoCreateInstance(CLSID_DirectPlay8Address, nullptr, CLSCTX_INPROC_SERVER, IID_IDirectPlay8Address,
                             reinterpret_cast<void**>(&deviceAddress)) < 0)
            break;
        const DWORD port = settings.port;
        deviceAddress->SetSP(&CLSID_DP8SP_TCPIP);
        deviceAddress->AddComponent(L"device", &device, sizeof(GUID), DPNA_DATATYPE_GUID);
        deviceAddress->AddComponent(L"port", &port, sizeof(port), DPNA_DATATYPE_DWORD);
        deviceAddress->AddComponent(L"traversalmode", &TRAVERSAL_NONE, sizeof(TRAVERSAL_NONE), DPNA_DATATYPE_DWORD);
        deviceAddresses.push_back(deviceAddress);
    }

    DPN_APPLICATION_DESC desc = {};
    desc.dwSize = sizeof(desc);
    // No enumeration answers (the library never enumerates); signing makes DirectPlay answer a
    // connect once and keep no state until the client proves it got the answer, and signs every
    // frame of a link.
    desc.dwFlags = DPNSESSION_CLIENT_SERVER | SESSION_NO_DPNSVR | SESSION_NO_ENUMS | (settings.signedSession != 0 ? SESSION_FAST_SIGNED : 0);
    desc.guidApplication = FREELANCER_APP_GUID;
    wchar_t sessionName[] = L"Freelancer list server";
    desc.pwszSessionName = sessionName;
    EnterCriticalSection(&m_Lock);
    m_Accepting = true;
    LeaveCriticalSection(&m_Lock);
    result = deviceAddresses.size() == devices.size()
                 ? m_Server->Host(&desc, deviceAddresses.data(), static_cast<DWORD>(deviceAddresses.size()), nullptr, nullptr, nullptr, 0)
                 : E_OUTOFMEMORY;
    for (IDirectPlay8Address* deviceAddress : deviceAddresses)
        deviceAddress->Release();
    if (result < 0)
    {
        std::string wanted;
        for (const GUID& device : devices)
            wanted += (wanted.empty() ? "" : ", ") + AdapterAddress(device);
        _snprintf_s(text, _TRUNCATE, "IDirectPlay8Server::Host failed (0x%08lx) on ", result);
        *error = text + wanted;
        if (result == INVALID_DEVICE_ADDRESS)
            *error += ": the port is in use or the address is not one of this machine's";
        return false;
    }
    LogListening();
    return true;
}

void CTransport::Stop()
{
    if (m_Server == nullptr)
        return;
    EnterCriticalSection(&m_Lock);
    m_Accepting = false;
    const unsigned long notLogged = m_RefusalsNotLogged;
    m_RefusalsNotLogged = 0;
    LeaveCriticalSection(&m_Lock);
    if (notLogged != 0)
        LogLine("%lu more connects refused", notLogged);
    // At once, with DirectPlay's hard disconnect frames to the clients: a graceful close waits for
    // links whose peer no longer answers.
    m_Server->Close(CLOSE_IMMEDIATE);
    m_Server->Release();
    m_Server = nullptr;
}

void CTransport::TakeEvents(std::vector<TransportEvent>* events)
{
    events->clear();
    EnterCriticalSection(&m_Lock);
    events->swap(m_Events);
    m_QueuedBytes = 0;
    LeaveCriticalSection(&m_Lock);
}

void CTransport::Send(DPNID player, const std::string& text)
{
    // The client reads the size of a message as 16 bits.
    if (text.size() + 1 > 0xffff)
    {
        LogLine("internal: a message of %u bytes was not sent", static_cast<unsigned>(text.size() + 1));
        return;
    }
    DPN_BUFFER_DESC buffer = {static_cast<DWORD>(text.size() + 1), reinterpret_cast<BYTE*>(const_cast<char*>(text.c_str()))};
    DPNHANDLE handle = 0;
    m_Server->SendTo(player, &buffer, 1, 0, nullptr, &handle, SEND_GUARANTEED);
}

void CTransport::RemoveClient(DPNID player)
{
    m_Server->DestroyClient(player, nullptr, 0, 0);
}

unsigned long CTransport::GetSendQueueBytes(DPNID player)
{
    DWORD messages = 0;
    DWORD bytes = 0;
    if (m_Server->GetSendQueueInfo(player, &messages, &bytes, 0) < 0)
        return 0;
    return bytes;
}

void CTransport::Tick()
{
    const DWORD now = GetTickCount();
    unsigned long notLogged = 0;
    EnterCriticalSection(&m_Lock);
    if (m_RefusalsNotLogged != 0 && now - m_LastRefusalLog >= 1000)
    {
        notLogged = m_RefusalsNotLogged;
        m_RefusalsNotLogged = 0;
        m_LastRefusalLog = now;
    }
    LeaveCriticalSection(&m_Lock);
    if (notLogged != 0)
        LogLine("%lu more connects refused", notLogged);
}

TransportCounts CTransport::GetCounts()
{
    EnterCriticalSection(&m_Lock);
    const TransportCounts counts = m_Counts;
    LeaveCriticalSection(&m_Lock);
    return counts;
}
