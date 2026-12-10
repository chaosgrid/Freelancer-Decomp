// DirectPlay8 server used by the game server: hosts a session on a port, accepts players,
// sends to them and reports connection statistics.
//
// Class CDPServer is declared in Net.h. HandleDPServerMsg receives the DirectPlay
// callbacks (player created or destroyed, data received) and queues them; DispatchMsgs hands
// them to the server. The per-client state is a CDPClientProxy (DPClientProxy.cpp).
//
// Retail: DALib.dll, class CDPServer.

#include "DALib/Net.h"

#include <list>

CDPServer* CDPServer::s_Server = nullptr;
// Seeded with timeGetTime() at DLL load.
unsigned long CDPServer::s_LastMsgReceivedTime = timeGetTime();

// Types and helpers local to this file.
namespace
{
    enum MsgType : unsigned long
    {
        MSG_RECEIVE = 0,
        MSG_PLAYER_CREATED = 1,
        MSG_CONNECT_ABORTED = 2,
        MSG_PLAYER_DESTROYED = 3,
    };

    // DPN_APPLICATION_DESC::dwFlags bit SetPassword toggles (DPNSESSION_REQUIREPASSWORD).
    const unsigned long FLAG_REQUIRE_PASSWORD = 0x80;

    // Module-wide registry; critical section is destroyed before the list.
    std::list<CDPClientProxy*> g_ClientProxies;
    CRITICAL_SECTION g_ClientProxiesCs;
    struct ClientProxyRegistryInit
    {
        ClientProxyRegistryInit() { InitializeCriticalSection(&g_ClientProxiesCs); }
        ~ClientProxyRegistryInit() { DeleteCriticalSection(&g_ClientProxiesCs); }
    } g_ClientProxyRegistryInit;
} // namespace

// Retail: 0x065c4bf0
CDPServer::CDPServer()
{
    s_Server = this;

    const HRESULT hr = CoCreateInstance(CLSID_DirectPlay8Server, nullptr, CLSCTX_INPROC_SERVER,
                                         IID_IDirectPlay8Server, (void**)(&m_Server));
    if (FAILED(hr))
    {
        (*g_CriticalWarningFn)(CRITICAL_WARNING_DIRECTPLAY_INIT_FAILED, nullptr);
        return;
    }

    m_Server->Initialize(this, &HandleDPServerMsg, 0);

    m_AppDesc = DPN_APPLICATION_DESC{};
    m_AppDesc.dwSize = sizeof(m_AppDesc);
    m_AppDesc.dwFlags = DPNSESSION_CLIENT_SERVER;
    m_AppDesc.dwMaxPlayers = 0x10;
    m_AppDesc.pwszSessionName = m_SessionName;
    wcscpy(m_SessionName, L"DPServer Generic");
    m_Server->SetApplicationDesc(&m_AppDesc, 0);
    // As in the original, the password and the password flag are cleared, both already clear,
    // and the description is set a second time.
    m_AppDesc.pwszPassword = nullptr;
    m_AppDesc.dwFlags &= ~FLAG_REQUIRE_PASSWORD;
    m_Server->SetApplicationDesc(&m_AppDesc, 0);

    // The default guidApplication.
    m_AppDesc.guidApplication = {0xA690F026, 0x26F0, 0x4E57,
                                {0xAC, 0xA0, 0xEC, 0xF8, 0x68, 0xE4, 0x8D, 0x21}};

    // Connect timeout 1000 ms, five retries, keep-alive after 1000 ms.
    DPN_CAPS caps{};
    caps.dwSize = sizeof(caps);
    caps.dwConnectTimeout = 1000;
    caps.dwConnectRetries = 5;
    caps.dwKeepAliveTimeout = 1000;
    m_Server->SetCaps(&caps, 0);
}

// Retail: 0x065c4d70
CDPServer::~CDPServer()
{
    m_Hosting = false;
    m_IncomingMsgs.SetEmptyEvent();
    ReleaseHostAddresses();

    if (m_Server != nullptr)
    {
        m_Server->Close(0);
        m_Server->Release();
        m_Server = nullptr;
    }
    s_Server = nullptr;
}

// The copy constructor and operator= are the compiler's memberwise ones (implicit).

// Retail: 0x065c4e30
void CDPServer::UpdateDescription()
{
    if (m_Server != nullptr)
        m_Server->SetApplicationDesc(&m_AppDesc, 0);
}

// Retail: 0x065c4e50
void CDPServer::SetGUID(GUID& guid)
{
    m_AppDesc.guidApplication = guid;
}

// Unbounded wcscpy into m_SessionName.
// Retail: 0x065c4e70
void CDPServer::SetSessionName(const wchar_t* name)
{
    wcscpy(m_SessionName, name);
    UpdateDescription();
}

// Stores maxPlayers + 1, reserving one slot for the server's own local player.
// Retail: 0x065c4ea0
void CDPServer::SetMaxPlayers(int maxPlayers)
{
    m_AppDesc.dwMaxPlayers = maxPlayers + 1;
    UpdateDescription();
}

// No null check on newPassword, unbounded wcscpy into m_Password.
// Retail: 0x065c4ec0
void CDPServer::SetPassword(const wchar_t* newPassword)
{
    if (newPassword[0] == L'\0')
    {
        m_AppDesc.pwszPassword = nullptr;
        m_AppDesc.dwFlags &= ~FLAG_REQUIRE_PASSWORD;
    }
    else
    {
        wcscpy(m_Password, newPassword);
        m_AppDesc.pwszPassword = m_Password;
        m_AppDesc.dwFlags |= FLAG_REQUIRE_PASSWORD;
    }
    UpdateDescription();
}

// Caches the GetLocalHostAddresses results and logs each URL to the debugger.
// Retail: 0x065c4f20
void CDPServer::GetHostAddresses()
{
    if (m_Server == nullptr || m_NumHostAddresses != 0)
        return;

    m_NumHostAddresses = 64;
    if (FAILED(m_Server->GetLocalHostAddresses(m_HostAddresses, &m_NumHostAddresses, 0)))
    {
        m_NumHostAddresses = 0;
        return;
    }

    for (DWORD i = 0; i < m_NumHostAddresses; ++i)
    {
        char url[0x400];
        DWORD urlLen = sizeof(url);
        if (FAILED(m_HostAddresses[i]->GetURLA(url, &urlLen)))
            continue;

        OutputDebugStringA("\n");
        OutputDebugStringA("HOSTING URL: ");
        OutputDebugStringA(url);
        OutputDebugStringA("\n\n");
    }
}

// Retail: 0x065c4fd0
void CDPServer::ReleaseHostAddresses()
{
    for (DWORD i = 0; i < m_NumHostAddresses; ++i)
    {
        if (m_HostAddresses[i] != nullptr)
        {
            m_HostAddresses[i]->Release();
            m_HostAddresses[i] = nullptr;
        }
    }
    m_NumHostAddresses = 0;
}

// A virtual factory hook.
// Retail: 0x065c5020
CDPClientProxy* CDPServer::CreateClientProxy()
{
    return new CDPClientProxy();
}

// Builds a bare TCP/IP device address (with an optional "port" component) and calls
// IDirectPlay8Server::Host once.
// Retail: 0x065c5080
bool CDPServer::BeginHosting(unsigned int port)
{
    if (m_Server == nullptr)
        return false;
    if (m_Hosting)
        return true;

    IDirectPlay8Address* deviceAddr = nullptr;
    CoCreateInstance(CLSID_DirectPlay8Address, nullptr, CLSCTX_INPROC_SERVER, IID_IDirectPlay8Address,
                      (void**)(&deviceAddr));
    if (deviceAddr == nullptr)
        return false;
    deviceAddr->SetSP(&CLSID_DP8SP_TCPIP);
    if (port != 0)
        deviceAddr->AddComponent(L"port", &port, sizeof(port), 2 /*DPNA_DATATYPE_DWORD*/);

    IDirectPlay8Address* devices[1] = {deviceAddr};
    const HRESULT hr = m_Server->Host(&m_AppDesc, devices, 1, nullptr, nullptr, nullptr, 0);
    deviceAddr->Release();
    if (FAILED(hr))
        return false;

    m_Hosting = true;
    GetHostAddresses();
    return true;
}

// Retail: 0x065c5140
void CDPServer::StopHosting()
{
    if (m_Server != nullptr)
        m_Server->Close(0);
}

// A failed port lookup still appends its seeded zero value.
// Retail: 0x065c5150
void CDPServer::GetPort(std::vector<unsigned long>& ports)
{
    for (DWORD i = 0; i < m_NumHostAddresses; ++i)
    {
        unsigned long port = 0;
        DWORD size = 4;
        DWORD type = 2;
        m_HostAddresses[i]->GetComponentByName(L"port", &port, &size, &type);
        ports.push_back(port);
    }
}

// Retail: 0x065c5360
bool CDPServer::SendTo(CDPClientProxy* proxy, void* data, unsigned long size)
{
    if (m_Server == nullptr || proxy == nullptr)
        return false;
    DPN_BUFFER_DESC bufferDesc{size, (BYTE*)data};
    DPNHANDLE asyncHandle = 0;
    const HRESULT hr = m_Server->SendTo(proxy->m_PlayerID, &bufferDesc, 1, 0, proxy, &asyncHandle, DPNSEND_GUARANTEED | DPNSEND_COALESCE);
    return hr == S_OK || hr == DPNSUCCESS_PENDING;
}

// Retail: 0x065c53d0
void CDPServer::DisconnectClient(unsigned long playerID)
{
    if (m_Server != nullptr)
        m_Server->DestroyClient(playerID, nullptr, 0, 0);
}

// True only for exactly S_OK, not for any SUCCEEDED code.
// Retail: 0x065c53f0
bool CDPServer::GetConnectionStats(CDPClientProxy* proxy, DPN_CONNECTION_INFO* info)
{
    if (m_Server == nullptr || proxy == nullptr || info == nullptr)
        return false;
    info->dwSize = sizeof(DPN_CONNECTION_INFO);
    return m_Server->GetConnectionInfo(proxy->m_PlayerID, info, 0) == S_OK;
}

// Server-local stats via m_OwnPlayerID; same `== S_OK` result.
// Retail: 0x065c5440
bool CDPServer::GetConnectionStats(DPN_CONNECTION_INFO* info)
{
    if (m_Server == nullptr || info == nullptr)
        return false;
    info->dwSize = sizeof(DPN_CONNECTION_INFO);
    return m_Server->GetConnectionInfo(m_OwnPlayerID, info, 0) == S_OK;
}

// Retail: 0x065c5480
unsigned int CDPServer::GetSendQSize(CDPClientProxy* proxy)
{
    if (m_Server == nullptr || proxy == nullptr)
        return 0;
    DWORD numMsgs = 0, numBytes = 0;
    m_Server->GetSendQueueInfo(proxy->m_PlayerID, &numMsgs, &numBytes, 1);
    return numMsgs;
}

// Returns the GetSendQueueInfo byte count (GetSendQSize: the message count).
// Retail: 0x065c54c0
unsigned int CDPServer::GetSendQBytes(CDPClientProxy* proxy)
{
    if (m_Server == nullptr || proxy == nullptr)
        return 0;
    DWORD numMsgs = 0, numBytes = 0;
    m_Server->GetSendQueueInfo(proxy->m_PlayerID, &numMsgs, &numBytes, 1);
    return numBytes;
}

// Retail: 0x065c5500
bool CDPServer::SetEnumResponse(void* data, unsigned long size)
{
    if (size > sizeof(m_EnumResponseData))
        return false;
    if (data != nullptr)
    {
        memcpy(m_EnumResponseData, data, size);
        m_EnumResponseSize = size;
    }
    else
    {
        m_EnumResponseSize = 0;
    }
    return true;
}

// Retail: 0x065c5560
unsigned long CDPServer::GetLastMsgTimestamp()
{
    return s_LastMsgReceivedTime;
}

// Static emergency shutdown through the single global server instance.
// Retail: 0x065c5570
void CDPServer::CrashCleanup()
{
    if (s_Server != nullptr && s_Server->m_Server != nullptr)
        s_Server->m_Server->Close(0);
}

// DirectPlay8 IO-thread callback.
// Retail: 0x065c4670
long __stdcall CDPServer::HandleDPServerMsg(void* userContext, unsigned long messageID, void* msgData)
{
    CDPServer* self = static_cast<CDPServer*>(userContext);
    long result = 0;

    switch (messageID)
    {
    case DPN_MSGID_CREATE_PLAYER:
    {
        const DPNMSG_CREATE_PLAYER* const msg = static_cast<DPNMSG_CREATE_PLAYER*>(msgData);
        if (msg->pvPlayerContext == nullptr)
        {
            // Server's own local player being created.
            self->m_OwnPlayerID = msg->dpnidPlayer;
            return 0;
        }
        CDPClientProxy* const proxy = static_cast<CDPClientProxy*>(msg->pvPlayerContext);
        proxy->m_PlayerID = msg->dpnidPlayer;
        CDPMessage* const message = new CDPMessage();
        message->Type = MSG_PLAYER_CREATED;
        message->Owner = proxy;
        self->m_IncomingMsgs.Add(message);
        break;
    }
    case DPN_MSGID_DESTROY_PLAYER:
    {
        const DPNMSG_DESTROY_PLAYER* const msg = static_cast<DPNMSG_DESTROY_PLAYER*>(msgData);
        if (msg->pvPlayerContext == nullptr)
        {
            self->m_OwnPlayerID = 0;
            return 0;
        }
        CDPMessage* const message = new CDPMessage();
        message->Type = MSG_PLAYER_DESTROYED;
        message->Owner = msg->pvPlayerContext;
        self->m_IncomingMsgs.Add(message);
        break;
    }
    case DPN_MSGID_ENUM_HOSTS_QUERY:
    {
        DPNMSG_ENUM_HOSTS_QUERY* const msg = static_cast<DPNMSG_ENUM_HOSTS_QUERY*>(msgData);
        msg->pvResponseData = self->m_EnumResponseSize != 0 ? self->m_EnumResponseData : nullptr;
        msg->dwResponseDataSize = self->m_EnumResponseSize;
        break;
    }
    case DPN_MSGID_INDICATE_CONNECT:
    {
        DPNMSG_INDICATE_CONNECT* const msg = static_cast<DPNMSG_INDICATE_CONNECT*>(msgData);
        CDPClientProxy* proxy = self->CreateClientProxy();
        proxy->m_Owner = self;
        msg->pvPlayerContext = proxy;

        EnterCriticalSection(&g_ClientProxiesCs);
        g_ClientProxies.push_back(proxy);
        LeaveCriticalSection(&g_ClientProxiesCs);
        break;
    }
    case DPN_MSGID_INDICATED_CONNECT_ABORTED:
    {
        const DPNMSG_INDICATED_CONNECT_ABORTED* const msg = static_cast<DPNMSG_INDICATED_CONNECT_ABORTED*>(msgData);
        if (msg->pvPlayerContext == nullptr)
            break;

        CDPMessage* const message = new CDPMessage();
        message->Type = MSG_CONNECT_ABORTED;
        message->Owner = msg->pvPlayerContext;
        self->m_IncomingMsgs.Add(message);
        break;
    }
    case DPN_MSGID_SEND_COMPLETE:
    {
        // The send's user context is the CDPClientProxy SendTo passed.
        const DPNMSG_SEND_COMPLETE* const msg = static_cast<DPNMSG_SEND_COMPLETE*>(msgData);
        CDPClientProxy* const proxy = static_cast<CDPClientProxy*>(msg->pvUserContext);
        if (proxy != nullptr)
            proxy->OnMsgSent(msg->dwSendTime);
        break;
    }
    case DPN_MSGID_RECEIVE:
    {
        const DPNMSG_RECEIVE* const msg = static_cast<DPNMSG_RECEIVE*>(msgData);
        if (msg->pvPlayerContext == nullptr)
            break;

        CDPMessage* const message = new CDPMessage();
        message->SenderID = msg->dpnidSender;
        message->Size = msg->dwReceiveDataSize;
        message->Data = msg->pReceiveData;
        message->ReceiveBufferHandle = msg->hBufferHandle;
        message->Owner = msg->pvPlayerContext;
        self->m_IncomingMsgs.Add(message);
        result = DPNSUCCESS_PENDING;
        self->s_LastMsgReceivedTime = timeGetTime();
        break;
    }
    default:
        break;
    }

    return result;
}

// Retail: 0x065c4940
void CDPServer::DispatchMsgs()
{
    if (!m_Hosting)
        return;

    CDPMsgList working;
    working.Lock();
    working.MoveList(m_IncomingMsgs);
    for (CDPMessage* msg = working.GetNextMsg(); msg != nullptr; msg = working.GetNextMsg())
    {
        CDPClientProxy* const proxy = static_cast<CDPClientProxy*>(msg->Owner);
        switch (msg->Type)
        {
        case MSG_RECEIVE:
        {
            if (msg->Size == 1)
            {
                // Ping-quality response: echo back a byte derived from the proxy's link
                // saturation.
                // The saturation clamped to 1.0, scaled to 0..255, and
                // 0xff minus that.
                double saturation = proxy->GetLinkSaturation();
                if (saturation > 1.0)
                    saturation = 1.0;
                const unsigned char quality =
                    (unsigned char)(0xff - (long)(saturation * 255.0));
                DPN_BUFFER_DESC bufferDesc{1, (unsigned char*)(&quality)};
                DPNHANDLE asyncHandle = 0;
                if (m_Server != nullptr && proxy != nullptr)
                    m_Server->SendTo(proxy->m_PlayerID, &bufferDesc, 1, 0, proxy, &asyncHandle, DPNSEND_GUARANTEED | DPNSEND_COALESCE);
            }
            else if (proxy != nullptr)
            {
                proxy->OnReceive(msg->Data, msg->Size);
            }
            if (msg->ReceiveBufferHandle != 0 && m_Server != nullptr)
                m_Server->ReturnBuffer(msg->ReceiveBufferHandle, 0);
            break;
        }
        case MSG_PLAYER_CREATED:
            if (proxy != nullptr)
                proxy->OnConnect(0);
            break;
        case MSG_CONNECT_ABORTED:
        {
            EnterCriticalSection(&g_ClientProxiesCs);
            g_ClientProxies.remove(proxy);
            LeaveCriticalSection(&g_ClientProxiesCs);
            delete proxy;
            break;
        }
        case MSG_PLAYER_DESTROYED:
        {
            if (proxy != nullptr)
                proxy->OnDisconnect();
            EnterCriticalSection(&g_ClientProxiesCs);
            g_ClientProxies.remove(proxy);
            LeaveCriticalSection(&g_ClientProxiesCs);
            delete proxy;
            break;
        }
        default:
            break;
        }
        delete msg;
    }
    working.Unlock();

    EnterCriticalSection(&g_ClientProxiesCs);
    for (std::list<CDPClientProxy*>::iterator it = g_ClientProxies.begin(); it != g_ClientProxies.end(); ++it)
        (*it)->UpdateQueueHistory();
    LeaveCriticalSection(&g_ClientProxiesCs);
}
