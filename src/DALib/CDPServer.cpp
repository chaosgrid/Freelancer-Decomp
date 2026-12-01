// DirectPlay8 server used by the game server: hosts a session on a port, accepts players,
// sends to them and reports connection statistics.
//
// Class CDPServer is declared in dalib_net.h. HandleDPServerMsg receives the DirectPlay
// callbacks (player created or destroyed, data received) and queues them; DispatchMsgs hands
// them to the server. The per-client state is a CDPClientProxy (CDPClientProxy.cpp).
//
// Retail: DALib.dll, class CDPServer.

#include "dalib_net.h"

#include <list>

CDPServer* CDPServer::s_Server = nullptr;
// .data:065ca254, seeded with timeGetTime() at DLL load by the static initializer LAB_065c4630.
unsigned long CDPServer::s_LastMsgReceivedTime = timeGetTime();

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
    struct CClientProxyRegistryInit
    {
        CClientProxyRegistryInit() { InitializeCriticalSection(&g_ClientProxiesCs); }
        ~CClientProxyRegistryInit() { DeleteCriticalSection(&g_ClientProxiesCs); }
    } g_ClientProxyRegistryInit;
}

// Retail DALib.dll.c CDPServer::CDPServer(void) @ 0x4bf0.
CDPServer::CDPServer()
{
    s_Server = this;

    const HRESULT hr = CoCreateInstance(CLSID_DirectPlay8Server, nullptr, CLSCTX_INPROC_SERVER,
                                         IID_IDirectPlay8Server, (void**)(&m_Server));
    if (FAILED(hr))
    {
        (*g_CriticalWarningFn)(0xd4, nullptr);
        return;
    }

    m_Server->Initialize(this, &HandleDPServerMsg, 0);

    m_AppDesc = DPN_APPLICATION_DESC{};
    m_AppDesc.dwSize = sizeof(m_AppDesc);
    m_AppDesc.dwFlags = 1;
    m_AppDesc.dwMaxPlayers = 0x10;
    m_AppDesc.pwszSessionName = m_SessionName;
    wcscpy(m_SessionName, L"DPServer Generic");
    m_Server->SetApplicationDesc(&m_AppDesc, 0);
    // Retail clears the password and the password flag, both already clear, and sets the
    // description a second time (065c4ce3).
    m_AppDesc.pwszPassword = nullptr;
    m_AppDesc.dwFlags &= ~FLAG_REQUIRE_PASSWORD;
    m_Server->SetApplicationDesc(&m_AppDesc, 0);

    // Retail default guidApplication, hardcoded in the ctor.
    m_AppDesc.guidApplication = {0xA690F026, 0x26F0, 0x4E57,
                                {0xAC, 0xA0, 0xEC, 0xF8, 0x68, 0xE4, 0x8D, 0x21}};

    // .text:065c4d24..065c4d53: connect timeout 1000 ms, five retries, keep-alive after 1000 ms.
    DPN_CAPS caps{};
    caps.dwSize = sizeof(caps);
    caps.dwConnectTimeout = 1000;
    caps.dwConnectRetries = 5;
    caps.dwKeepAliveTimeout = 1000;
    m_Server->SetCaps(&caps, 0);
}

// Retail DALib.dll.c CDPServer::~CDPServer(void) @ 0x4d70.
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

// Copy ctor @ 0x3bc0 / operator= @ 0x3d20 are the compiler's memberwise members (implicit).

// Retail DALib.dll.c CDPServer::UpdateDescription @ 0x4e30.
void CDPServer::UpdateDescription()
{
    if (m_Server != nullptr)
        m_Server->SetApplicationDesc(&m_AppDesc, 0);
}

// Retail DALib.dll.c CDPServer::SetGUID @ 0x4e50.
void CDPServer::SetGUID(GUID& guid)
{
    m_AppDesc.guidApplication = guid;
}

// Retail .text:065c4e70: unbounded wcscpy into +0x50; UpdateDescription is inlined in retail.
void CDPServer::SetSessionName(const wchar_t* name)
{
    wcscpy(m_SessionName, name);
    UpdateDescription();
}

// Retail DALib.dll.c CDPServer::SetMaxPlayers @ 0x4ea0 (retail stores param+1 -- reserving one
// slot for the server's own local player).
void CDPServer::SetMaxPlayers(int maxPlayers)
{
    m_AppDesc.dwMaxPlayers = maxPlayers + 1;
    UpdateDescription();
}

// Retail .text:065c4ec0: no null check on newPassword, unbounded wcscpy into +0x258,
// UpdateDescription inlined.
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

// Retail DALib.dll.c CDPServer::GetHostAddresses @ 0x4f20 (protected) -- caches
// GetLocalHostAddresses() results and logs each URL (retail debug spew).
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

// Retail DALib.dll.c CDPServer::ReleaseHostAddresses @ 0x4fd0 (protected).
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

// Retail DALib.dll.c CDPServer::CreateClientProxy @ 0x5020 (virtual factory hook).
CDPClientProxy* CDPServer::CreateClientProxy()
{
    return new CDPClientProxy();
}

// Retail DALib.dll.c CDPServer::BeginHosting @ 0x5080 -- builds a bare TCPIP-SP device address
// (with an optional "port" component) and calls IDirectPlay8Server::Host once.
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

// Retail DALib.dll.c CDPServer::StopHosting @ 0x5140.
void CDPServer::StopHosting()
{
    if (m_Server != nullptr)
        m_Server->Close(0);
}

// A failed port lookup still appends its seeded zero value.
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

// Retail DALib.dll.c CDPServer::SendTo @ 0x5360.
bool CDPServer::SendTo(CDPClientProxy* proxy, void* data, unsigned long size)
{
    if (m_Server == nullptr || proxy == nullptr)
        return false;
    DPN_BUFFER_DESC bufferDesc{size, (BYTE*)data};
    DPNHANDLE asyncHandle = 0;
    const HRESULT hr = m_Server->SendTo(proxy->m_PlayerID, &bufferDesc, 1, 0, proxy, &asyncHandle, 0x108);
    return hr == S_OK || hr == DPNSUCCESS_PENDING;
}

// Retail DALib.dll.c CDPServer::DisconnectClient @ 0x53d0.
void CDPServer::DisconnectClient(unsigned long playerID)
{
    if (m_Server != nullptr)
        m_Server->DestroyClient(playerID, nullptr, 0, 0);
}

// Retail .text:065c53f0: dwSize = 0x5c, proxy dpnid at +0x8. True only for exactly S_OK, not for
// any SUCCEEDED code.
bool CDPServer::GetConnectionStats(CDPClientProxy* proxy, DPN_CONNECTION_INFO* info)
{
    if (m_Server == nullptr || proxy == nullptr || info == nullptr)
        return false;
    info->dwSize = sizeof(DPN_CONNECTION_INFO);
    return m_Server->GetConnectionInfo(proxy->m_PlayerID, info, 0) == S_OK;
}

// Retail .text:065c5440 -- server-local stats via m_OwnPlayerID (+0x568); same `== S_OK` result.
bool CDPServer::GetConnectionStats(DPN_CONNECTION_INFO* info)
{
    if (m_Server == nullptr || info == nullptr)
        return false;
    info->dwSize = sizeof(DPN_CONNECTION_INFO);
    return m_Server->GetConnectionInfo(m_OwnPlayerID, info, 0) == S_OK;
}

unsigned int CDPServer::GetSendQSize(CDPClientProxy* proxy)
{
    if (m_Server == nullptr || proxy == nullptr)
        return 0;
    DWORD numMsgs = 0, numBytes = 0;
    m_Server->GetSendQueueInfo(proxy->m_PlayerID, &numMsgs, &numBytes, 1);
    return numMsgs;
}

// Retail DALib.dll.c CDPServer::GetSendQBytes @ 0x54c0. Returns the GetSendQueueInfo byte count
// (GetSendQSize: the message count); the decompiled C's return values are decompiler artifacts.
unsigned int CDPServer::GetSendQBytes(CDPClientProxy* proxy)
{
    if (m_Server == nullptr || proxy == nullptr)
        return 0;
    DWORD numMsgs = 0, numBytes = 0;
    m_Server->GetSendQueueInfo(proxy->m_PlayerID, &numMsgs, &numBytes, 1);
    return numBytes;
}

// Retail DALib.dll.c CDPServer::SetEnumResponse @ 0x5500.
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

// Retail .text:065c5560.
unsigned long CDPServer::GetLastMsgTimestamp()
{
    return s_LastMsgReceivedTime;
}

// Retail DALib.dll.c CDPServer::CrashCleanup @ 0x5570 -- static emergency shutdown via the single
// global server instance.
void CDPServer::CrashCleanup()
{
    if (s_Server != nullptr && s_Server->m_Server != nullptr)
        s_Server->m_Server->Close(0);
}

// Retail DALib.dll.c CDPServer::HandleDPServerMsg @ 0x4670 -- DirectPlay8 IO-thread callback.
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
        message->m_Type = MSG_PLAYER_CREATED;
        message->m_Owner = proxy;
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
        message->m_Type = MSG_PLAYER_DESTROYED;
        message->m_Owner = msg->pvPlayerContext;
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
        if (msg->pvPlayerContext != nullptr)
        {
            CDPMessage* const message = new CDPMessage();
            message->m_Type = MSG_CONNECT_ABORTED;
            message->m_Owner = msg->pvPlayerContext;
            self->m_IncomingMsgs.Add(message);
        }
        break;
    }
    case DPN_MSGID_SEND_COMPLETE:
    {
        // .text:065c48da: the send's user context is the CDPClientProxy SendTo passed.
        const DPNMSG_SEND_COMPLETE* const msg = static_cast<DPNMSG_SEND_COMPLETE*>(msgData);
        CDPClientProxy* const proxy = static_cast<CDPClientProxy*>(msg->pvUserContext);
        if (proxy != nullptr)
            proxy->OnMsgSent(msg->dwSendTime);
        break;
    }
    case DPN_MSGID_RECEIVE:
    {
        const DPNMSG_RECEIVE* const msg = static_cast<DPNMSG_RECEIVE*>(msgData);
        if (msg->pvPlayerContext != nullptr)
        {
            CDPMessage* const message = new CDPMessage();
            message->m_SenderID = msg->dpnidSender;
            message->m_Size = msg->dwReceiveDataSize;
            message->m_Data = msg->pReceiveData;
            message->m_ReceiveBufferHandle = msg->hBufferHandle;
            message->m_Owner = msg->pvPlayerContext;
            self->m_IncomingMsgs.Add(message);
            result = DPNSUCCESS_PENDING;
            self->s_LastMsgReceivedTime = timeGetTime();
        }
        break;
    }
    default:
        break;
    }

    return result;
}

// Retail DALib.dll.c CDPServer::DispatchMsgs @ 0x4940.
void CDPServer::DispatchMsgs()
{
    if (!m_Hosting)
        return;

    CDPMsgList working;
    working.Lock();
    working.CopyList(m_IncomingMsgs);
    for (CDPMessage* msg = working.GetNextMsg(); msg != nullptr; msg = working.GetNextMsg())
    {
        CDPClientProxy* const proxy = static_cast<CDPClientProxy*>(msg->m_Owner);
        switch (msg->m_Type)
        {
        case MSG_RECEIVE:
        {
            if (msg->m_Size == 1)
            {
                // Ping-quality response: echo back a byte derived from the proxy's link
                // saturation.
                // .text:065c49d0..065c49fc: the saturation clamped to 1.0, scaled to 0..255, and
                // 0xff minus that.
                double saturation = proxy->GetLinkSaturation();
                if (saturation > 1.0)
                    saturation = 1.0;
                const unsigned char quality =
                    (unsigned char)(0xff - (long)(saturation * 255.0));
                DPN_BUFFER_DESC bufferDesc{1, (unsigned char*)(&quality)};
                DPNHANDLE asyncHandle = 0;
                if (m_Server != nullptr && proxy != nullptr)
                    m_Server->SendTo(proxy->m_PlayerID, &bufferDesc, 1, 0, proxy, &asyncHandle, 0x108);
            }
            else if (proxy != nullptr)
            {
                proxy->OnReceive(msg->m_Data, msg->m_Size);
            }
            if (msg->m_ReceiveBufferHandle != 0 && m_Server != nullptr)
                m_Server->ReturnBuffer(msg->m_ReceiveBufferHandle, 0);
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
