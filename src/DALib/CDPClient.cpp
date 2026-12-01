// DirectPlay8 client used by the game client: connects to a server, enumerates hosts, sends
// messages and tracks ping and link quality.
//
// Class CDPClient is declared in dalib_net.h. Incoming DirectPlay messages arrive in
// HandleClientMsg and are queued; the game calls DispatchMsgs to pull them out (decompressing
// each) and to send the periodic ping.
//
// Retail: DALib.dll, class CDPClient.

// One TU must provide storage for the well-known DirectPlay8 GUIDs pulled in via dplay8.h's
// DEFINE_GUID macros.
#define INITGUID

#include "dalib_net.h"
#include "CDPNetCodec.h"

// .data:065ca120, seeded with timeGetTime() at DLL load by the static initializer LAB_065c19c0.
unsigned long CDPClient::s_LastMsgReceivedTime = timeGetTime();
unsigned long CDPClient::s_PingSendTime = 0;
unsigned long CDPClient::s_PingReceiveTime = 0;
unsigned long CDPClient::s_PingSendCount = 0;
unsigned long CDPClient::s_PingReceiveCount = 0;
unsigned long CDPClient::s_PingLastTime = 0;
unsigned long CDPClient::s_RoundTripTime = 0;
unsigned long CDPClient::s_SourcePort = 0;
unsigned long CDPClient::s_LinkQuality = 0xFF; // .data:065ca020 initialised to 0xFF
namespace
{
    // Retail message m_Type values used internally by CDPMessage (arbitrary, DALib-internal).
    enum MsgType : unsigned long
    {
        MSG_RECEIVE = 0,
        MSG_CONNECT_COMPLETE = 1,
        MSG_DISCONNECTED = 3,
        MSG_ENUM_HOSTS_RESPONSE = 4,
    };

    // Retail DAT_065ca1c8 -- the live CDPClient (set by the ctor, read by GetSendQueueSize).
    // A module global, not a class member: retail exports no such name.
    CDPClient* g_ActiveClient = nullptr;
}

// Retail DALib.dll.c CDPClient::CDPClient(void) @ 0x2090.
CDPClient::CDPClient()
{
    g_ActiveClient = this;

    CoInitialize(nullptr);
    m_CoInitialized = true;

    const HRESULT hr = CoCreateInstance(CLSID_DirectPlay8Client, nullptr, CLSCTX_INPROC_SERVER,
                                         IID_IDirectPlay8Client, (void**)(&m_Client));
    if (FAILED(hr))
    {
        (*g_CriticalWarningFn)(0xd4, nullptr);
        return;
    }

    m_Client->Initialize(this, &HandleClientMsg, 0);

    // .text:065c2174..065c21a1: connect timeout 3000 ms, one retry, keep-alive after 5000 ms.
    DPN_CAPS caps{};
    caps.dwSize = sizeof(caps);
    caps.dwConnectTimeout = 3000;
    caps.dwConnectRetries = 1;
    caps.dwKeepAliveTimeout = 5000;
    m_Client->SetCaps(&caps, 0);
}

// Retail DALib.dll.c CDPClient::~CDPClient(void) @ 0x21c0.
CDPClient::~CDPClient()
{
    if (g_ActiveClient == this)
        g_ActiveClient = nullptr;

    if (m_Client != nullptr)
    {
        m_Client->CancelAsyncOperation(0, 0x8000);
        m_Client->Close(0);
        m_Client->Release();
        m_Client = nullptr;
    }

    if (m_CoInitialized)
    {
        CoUninitialize();
        m_CoInitialized = false;
    }

    m_PendingConnectAttempts.clear();
}

// Copy ctor @ 0x2ec0 / operator= @ 0x3030 are the compiler's memberwise members (implicit).

// Retail .text:065c22e0.
IDirectPlay8Client* CDPClient::GetClient()
{
    return m_Client;
}

// Retail DALib.dll.c CDPClient::Cleanup(void) @ 0x22f0 — same teardown as the dtor minus draining
// m_PendingConnectAttempts / clearing g_ActiveClient (retail leaves those to ~CDPClient).
void CDPClient::Cleanup()
{
    if (m_Client != nullptr)
    {
        m_Client->CancelAsyncOperation(0, 0x8000);
        m_Client->Close(0);
        m_Client->Release();
        m_Client = nullptr;
    }
    if (m_CoInitialized)
    {
        CoUninitialize();
        m_CoInitialized = false;
    }
}

// Retail DALib.dll.c CDPClient::AddConnectAttempt @ 0x2340. host and password are stored
// verbatim (DirectPlay consumes wchar_t URLs); a null password is stored as the empty string
// (0x065c7470).
bool CDPClient::AddConnectAttempt(const wchar_t* host, wchar_t* password)
{
    if (m_Connected)
        return false;
    m_PendingConnectAttempts.emplace_back(host != nullptr ? host : L"",
                                         password != nullptr ? password : L"");
    return true;
}

// Retail DALib.dll.c CDPClient::ProcessConnectAttempt @ 0x2580.
bool CDPClient::ProcessConnectAttempt()
{
    if (m_PendingConnectAttempts.empty())
        return false;
    const std::pair<std::wstring, std::wstring> attempt = m_PendingConnectAttempts.front();
    // The stored password goes on as null when it is empty (0x065c25a5 `test ecx,ecx`). The
    // attempt is removed after the call (065c25c5, then the unlink at 065c25d0..065c25ec), as
    // in the message handler.
    const bool started = ConnectToServer(attempt.first.c_str(),
                                          attempt.second.empty() ? nullptr : attempt.second.c_str());
    m_PendingConnectAttempts.pop_front();
    return started;
}

// Retail DALib.dll.c CDPClient::ConnectToServer @ 0x2610. host is a full DirectPlay URL;
// password is null or the session password (see below).
bool CDPClient::ConnectToServer(const wchar_t* host, const wchar_t* password)
{
    s_PingSendTime = timeGetTime();
    s_PingReceiveTime = 0;
    s_PingSendCount = 0;
    s_PingReceiveCount = 0;
    s_PingLastTime = 0;

    IDirectPlay8Address* hostAddr = nullptr;
    if (FAILED(CoCreateInstance(CLSID_DirectPlay8Address, nullptr, CLSCTX_INPROC_SERVER,
                                 IID_IDirectPlay8Address, (void**)(&hostAddr))))
        return false;

    IDirectPlay8Address* deviceAddr = nullptr;
    if (FAILED(CoCreateInstance(CLSID_DirectPlay8Address, nullptr, CLSCTX_INPROC_SERVER,
                                 IID_IDirectPlay8Address, (void**)(&deviceAddr))))
    {
        hostAddr->Release();
        return false;
    }

    hostAddr->BuildFromURLW((WCHAR*)(host));
    hostAddr->SetSP(&CLSID_DP8SP_TCPIP);
    deviceAddr->SetSP(&CLSID_DP8SP_TCPIP);
    // 065c26c4..065c26e1: the "port" component goes on the second (device) address, i.e. the
    // local port the client binds to (command line -p), not on the host address, where it
    // would replace the server's port.
    if (s_SourcePort != 0)
        deviceAddr->AddComponent(L"port", &s_SourcePort, sizeof(s_SourcePort), 2 /*DPNA_DATATYPE_DWORD*/);

    DPN_APPLICATION_DESC appDesc{};
    appDesc.dwSize = sizeof(appDesc);
    appDesc.guidApplication = m_ApplicationGUID;
    // A given password is sent and marked required (065c2704..065c2727 `or [esp+1Ch],80h;
    // mov [esp+4Ch],eax`).
    if (password != nullptr)
    {
        appDesc.dwFlags |= DPNSESSION_REQUIREPASSWORD;
        appDesc.pwszPassword = const_cast<WCHAR*>(password);
    }

    m_ConnectResult = DPNSUCCESS_PENDING;
    // The operation handle is a stack local, as in retail (065c2748); the member at +0x78 is
    // the handle of the host enumeration.
    DPNHANDLE connectHandle = 0;
    const HRESULT hr = m_Client->Connect(&appDesc, hostAddr, deviceAddr, nullptr, nullptr, nullptr, 0,
                                        nullptr, &connectHandle, 0);
    // Retail returns false on a failed connect call without releasing the two addresses
    // (065c2764); the port releases them on every path.
    hostAddr->Release();
    deviceAddr->Release();
    return hr == S_OK || hr == DPNSUCCESS_PENDING;
}

// Retail DALib.dll.c CDPClient::Close @ 0x2790.
void CDPClient::Close()
{
    if (m_Client != nullptr)
    {
        m_Client->CancelAsyncOperation(0, 0x8000);
        m_Client->Close(0);
    }
}

// Retail DALib.dll.c CDPClient::CancelEnums @ 0x27c0.
void CDPClient::CancelEnums()
{
    if (m_Client != nullptr)
        m_Client->CancelAsyncOperation(0, 2 /*DPNCANCEL_ENUM*/);
}

// Retail DALib.dll.c CDPClient::Send @ 0x27e0.
bool CDPClient::Send(unsigned char* data, unsigned long size)
{
    if (!m_Connected)
        return false;

    DPN_BUFFER_DESC bufferDesc{size, data};
    DPNHANDLE asyncHandle = 0;
    const HRESULT hr = m_Client->Send(&bufferDesc, 1, 0, nullptr, &asyncHandle, 0x108);
    return hr == S_OK || hr == DPNSUCCESS_PENDING;
}

// Retail DALib.dll.c CDPClient::SetGUID @ 0x2850.
void CDPClient::SetGUID(GUID& guid)
{
    m_ApplicationGUID = guid;
}

// Bare TCP/IP addresses use provider-default broadcast and retry timing.
bool CDPClient::EnumerateHosts()
{
    if (m_Client == nullptr)
        return false;

    // Retail passes CLSCTX 7 = CLSCTX_INPROC_SERVER|CLSCTX_INPROC_HANDLER|CLSCTX_LOCAL_SERVER here
    // (vs. 1 = CLSCTX_INPROC_SERVER alone in ConnectToServer/EnumerateHost).
    constexpr DWORD enumHostsClsCtx = CLSCTX_INPROC_SERVER | CLSCTX_INPROC_HANDLER | CLSCTX_LOCAL_SERVER;

    IDirectPlay8Address* hostAddr = nullptr;
    if (FAILED(CoCreateInstance(CLSID_DirectPlay8Address, nullptr, enumHostsClsCtx,
                                 IID_IDirectPlay8Address, (void**)(&hostAddr))))
        return false;

    IDirectPlay8Address* deviceAddr = nullptr;
    if (FAILED(CoCreateInstance(CLSID_DirectPlay8Address, nullptr, enumHostsClsCtx,
                                 IID_IDirectPlay8Address, (void**)(&deviceAddr))))
    {
        hostAddr->Release();
        return false;
    }

    if (FAILED(hostAddr->SetSP(&CLSID_DP8SP_TCPIP)))
    {
        deviceAddr->Release();
        hostAddr->Release();
        return false;
    }
    if (FAILED(deviceAddr->SetSP(&CLSID_DP8SP_TCPIP)))
    {
        deviceAddr->Release();
        hostAddr->Release();
        return false;
    }

    DPN_APPLICATION_DESC appDesc{};
    appDesc.dwSize = sizeof(appDesc);
    appDesc.guidApplication = m_ApplicationGUID;

    // The user context of the broadcast enumeration is 0 (retail 065c2972); the directed
    // EnumerateHost passes the CDPClient (065c2b50). DALib copies the context into the queued
    // answer (065c1c74) and the client's OnAddHost (Freelancer.exe 005ace50) marks an answer as a
    // LAN server only when it is 0.
    const HRESULT hr = m_Client->EnumHosts(&appDesc, hostAddr, deviceAddr, nullptr, 0, 0xffffffff, 0, 0,
                                          nullptr, &m_EnumHostsHandle, 0);
    deviceAddr->Release();
    hostAddr->Release();
    return hr == S_OK || hr == DPNSUCCESS_PENDING;
}

// Failure after address creation retains the addresses; this API does not unwind them.
bool CDPClient::EnumerateHost(const wchar_t* hostAddress, unsigned long port, unsigned long enumCount,
                               unsigned long retryInterval, unsigned long timeOut)
{
    if (m_Client == nullptr)
        return false;

    DPN_APPLICATION_DESC appDesc{}; // 0x12 dwords zeroed, .text:065c29ee
    appDesc.dwSize = sizeof(appDesc);
    appDesc.guidApplication = m_ApplicationGUID; // this+0x68
    DPNHANDLE asyncHandle = 0;
    IDirectPlay8Address* hostAddr = nullptr;
    IDirectPlay8Address* deviceAddr = nullptr;

    if (CoCreateInstance(CLSID_DirectPlay8Address, nullptr, CLSCTX_INPROC_SERVER, IID_IDirectPlay8Address,
                         (void**)(&hostAddr)) != S_OK)
        return false;
    if (CoCreateInstance(CLSID_DirectPlay8Address, nullptr, CLSCTX_INPROC_SERVER, IID_IDirectPlay8Address,
                         (void**)(&deviceAddr)) != S_OK)
        return false;

    wchar_t url[0x400];
    _swprintf(url, L"x-directplay:/hostname=%s", hostAddress);
    if (hostAddr->BuildFromURLW(url) != S_OK)
        return false;
    if (hostAddr->SetSP(&CLSID_DP8SP_TCPIP) != S_OK)
        return false;
    if (deviceAddr->SetSP(&CLSID_DP8SP_TCPIP) != S_OK)
        return false;
    if (port != 0 && hostAddr->AddComponent(L"port", &port, 4, 2 /*DPNA_DATATYPE_DWORD*/) != S_OK)
        return false;

    const HRESULT hr = m_Client->EnumHosts(&appDesc, hostAddr, deviceAddr, nullptr, 0, enumCount, retryInterval,
                                          timeOut, this, &asyncHandle, 2);
    if (hr != S_OK && hr != DPNSUCCESS_PENDING)
        return false;
    hostAddr->Release();
    deviceAddr->Release();
    return true;
}

// Retail .text:065c2bc0.
unsigned long CDPClient::GetLastMsgTimestamp()
{
    return s_LastMsgReceivedTime;
}

// Retail .text:065c2c40.
bool CDPClient::IsPingOutstanding()
{
    return s_PingReceiveCount < s_PingSendCount;
}

// Retail .text:065c2c50.
void CDPClient::SetSourcePort(unsigned long port)
{
    s_SourcePort = port;
}

// Retail .text:065c2c60.
unsigned long CDPClient::GetLinkQuality()
{
    return s_LinkQuality;
}

// Retail DALib.dll.c CDPClient::GetPingDelay @ 0x2bd0.
unsigned long CDPClient::GetPingDelay()
{
    if (s_PingSendCount == 0)
        return 0;
    if (s_PingSendCount == s_PingReceiveCount)
    {
        s_PingLastTime = s_PingReceiveTime - s_PingSendTime;
        return s_PingReceiveTime - s_PingSendTime;
    }
    const DWORD now = timeGetTime();
    unsigned long elapsed = now - s_PingSendTime;
    if (elapsed <= s_PingLastTime)
        elapsed = s_PingLastTime;
    return elapsed;
}

// Retail DALib.dll.c CDPClient::GetSendQueueSize @ 0x2c10. Returns the GetSendQueueInfo message
// count; the decompiled C's client-pointer return value is a decompiler artifact.
unsigned long CDPClient::GetSendQueueSize()
{
    if (g_ActiveClient == nullptr || g_ActiveClient->m_Client == nullptr)
        return 0;
    DWORD numMsgs = 0;
    g_ActiveClient->m_Client->GetSendQueueInfo(&numMsgs, nullptr, 1);
    return numMsgs;
}

// Retail DALib.dll.c CDPClient::HandleClientMsg @ 0x19d0 — DirectPlay8 IO-thread callback. Only
// queues into m_IncomingMsgs / updates ping globals; all higher-level dispatch happens on the game
// thread in DispatchMsgs.
long __stdcall CDPClient::HandleClientMsg(void* userContext, unsigned long messageID, void* msgData)
{
    CDPClient* self = static_cast<CDPClient*>(userContext);
    long result = 0;

    switch (messageID)
    {
    case DPN_MSGID_ASYNC_OP_COMPLETE:
    {
        // .text:065c1b33
        if (self == nullptr)
            break;
        const DPNMSG_ASYNC_OP_COMPLETE* const msg = static_cast<DPNMSG_ASYNC_OP_COMPLETE*>(msgData);
        if (msg->hAsyncOp == self->m_EnumHostsHandle)
            self->m_EnumHostsHandle = 0;
        break;
    }
    case DPN_MSGID_CONNECT_COMPLETE:
    {
        // .text:065c1acd
        if (self == nullptr)
            break;
        s_LastMsgReceivedTime = timeGetTime();
        const DPNMSG_CONNECT_COMPLETE* const msg = static_cast<DPNMSG_CONNECT_COMPLETE*>(msgData);
        CDPMessage* const message = new CDPMessage();
        message->m_Owner = self;
        message->m_Type = MSG_CONNECT_COMPLETE;
        message->m_ConnectResult = msg->hResultCode;
        self->m_IncomingMsgs.Add(message);
        break;
    }
    case DPN_MSGID_ENUM_HOSTS_RESPONSE:
    {
        // Queue owns the response/descriptor copies and references released by DispatchMsgs.
        if (self == nullptr)
            break;

        // DEVIATION (deviations.md "DALib: IPv6 host enumeration answers dropped"): the 2003
        // DirectPlay 8.1 TCP/IP provider was IPv4-only. The current dpnet.dll also answers over
        // IPv6, and a link-local fe80:: sender (no scope id) in the server list can be neither
        // parsed (inet_addr) nor connected to. Such answers are not queued; the IPv4 answer of
        // the same host arrives on the next enumeration retry.
        {
            const DPNMSG_ENUM_HOSTS_RESPONSE* const peek = static_cast<DPNMSG_ENUM_HOSTS_RESPONSE*>(msgData);
            wchar_t senderHost[0x400];
            DWORD senderHostSize = sizeof(senderHost);
            DWORD senderHostType = 1; // DPNA_DATATYPE_STRING
            if (peek->pAddressSender != nullptr &&
                SUCCEEDED(peek->pAddressSender->GetComponentByName(L"hostname", senderHost,
                                                                   &senderHostSize, &senderHostType)) &&
                wcschr(senderHost, L':') != nullptr)
                break;
        }

        // Retail (065c1cd9) runs wcslen on the answer's session name with no null test. Like the
        // IPv6 answers above, an answer without a descriptor or session name is not queued.
        {
            const DPNMSG_ENUM_HOSTS_RESPONSE* const answer =
                static_cast<DPNMSG_ENUM_HOSTS_RESPONSE*>(msgData);
            if (answer->pApplicationDescription == nullptr ||
                answer->pApplicationDescription->pwszSessionName == nullptr)
                break;
        }

        CDPMessage* const message = new CDPMessage();
        message->m_Owner = self;
        message->m_Type = MSG_ENUM_HOSTS_RESPONSE;

        const DPNMSG_ENUM_HOSTS_RESPONSE* const msg = static_cast<DPNMSG_ENUM_HOSTS_RESPONSE*>(msgData);
        msg->pAddressSender->AddRef();

        DPNMSG_ENUM_HOSTS_RESPONSE* const copy =
            static_cast<DPNMSG_ENUM_HOSTS_RESPONSE*>(malloc(sizeof(DPNMSG_ENUM_HOSTS_RESPONSE)));
        copy->dwSize = sizeof(DPNMSG_ENUM_HOSTS_RESPONSE);
        copy->pAddressSender = msg->pAddressSender;
        copy->pAddressDevice = nullptr;
        if (msg->pvResponseData != nullptr)
        {
            // Retail (065c1c41) copies exactly dwResponseDataSize bytes, which CLoginMgr::OnAddHost
            // parses with strchr and as a wide string. The port adds three zero bytes after the
            // copy, enough to end both parses inside it at any alignment; the size stays the same.
            copy->pvResponseData = malloc(msg->dwResponseDataSize + 3);
            copy->dwResponseDataSize = msg->dwResponseDataSize;
            memcpy(copy->pvResponseData, msg->pvResponseData, copy->dwResponseDataSize);
            memset(static_cast<char*>(copy->pvResponseData) + copy->dwResponseDataSize, 0, 3);
        }
        else
        {
            copy->pvResponseData = nullptr;
            copy->dwResponseDataSize = 0;
        }
        copy->pvUserContext = msg->pvUserContext;
        copy->dwRoundTripLatencyMS = msg->dwRoundTripLatencyMS;

        const DPN_APPLICATION_DESC* const source = msg->pApplicationDescription;
        DPN_APPLICATION_DESC* const desc = static_cast<DPN_APPLICATION_DESC*>(malloc(sizeof(DPN_APPLICATION_DESC)));
        desc->dwSize = sizeof(DPN_APPLICATION_DESC);
        desc->dwFlags = source->dwFlags;
        desc->guidInstance = source->guidInstance;
        desc->guidApplication = source->guidApplication;
        desc->dwMaxPlayers = source->dwMaxPlayers;
        desc->dwCurrentPlayers = source->dwCurrentPlayers;
        const size_t nameBytes = wcslen(source->pwszSessionName) * sizeof(WCHAR) + sizeof(WCHAR);
        desc->pwszSessionName = static_cast<WCHAR*>(malloc(nameBytes));
        memcpy(desc->pwszSessionName, source->pwszSessionName, nameBytes);
        desc->pwszPassword = nullptr;
        desc->pvReservedData = nullptr;
        desc->dwReservedDataSize = 0;
        desc->pvApplicationReservedData = nullptr;
        desc->dwApplicationReservedDataSize = 0;
        copy->pApplicationDescription = desc;

        message->m_Data = (unsigned char*)copy;
        message->m_Size = sizeof(DPNMSG_ENUM_HOSTS_RESPONSE);
        self->m_IncomingMsgs.Add(message);
        break;
    }
    case DPN_MSGID_RECEIVE:
    {
        // .text:065c1a11: retail reads self->m_Client without a null check.
        DPN_CONNECTION_INFO connInfo;
        connInfo.dwSize = sizeof(DPN_CONNECTION_INFO);
        self->m_Client->GetConnectionInfo(&connInfo, 0);
        const DWORD now = timeGetTime();
        s_LastMsgReceivedTime = now;

        const DPNMSG_RECEIVE* const msg = static_cast<DPNMSG_RECEIVE*>(msgData);
        if (msg->dwReceiveDataSize > 1)
        {
            CDPMessage* const message = new CDPMessage();
            message->m_SenderID = msg->dpnidSender;
            message->m_Size = msg->dwReceiveDataSize;
            message->m_Data = msg->pReceiveData;
            message->m_ReceiveBufferHandle = msg->hBufferHandle;
            message->m_Owner = self;
            self->m_IncomingMsgs.Add(message);
            result = DPNSUCCESS_PENDING;
            s_RoundTripTime = connInfo.dwRoundTripLatencyMS;
        }
        else
        {
            s_PingReceiveTime = now;
            // Retail (065c1ab4) reads the first byte for an empty message too; the port keeps
            // the previous link quality then.
            if (msg->dwReceiveDataSize != 0)
                s_LinkQuality = msg->pReceiveData[0];
            s_PingReceiveCount++;
            s_RoundTripTime = connInfo.dwRoundTripLatencyMS;
        }
        break;
    }
    case DPN_MSGID_TERMINATE_SESSION:
    {
        // .text:065c1b5a
        if (self == nullptr)
            break;
        s_LastMsgReceivedTime = timeGetTime();
        CDPMessage* const message = new CDPMessage();
        message->m_Owner = self;
        message->m_Type = MSG_DISCONNECTED;
        self->m_IncomingMsgs.Add(message);
        break;
    }    default:
        break;
    }

    return result;
}

// codec lifetime is lazy and ends at process teardown.
void CDPClient::DispatchMsgs(unsigned long timeoutMs)
{
    static CDPNetCodec codec;

    if (m_Connected && s_PingSendCount == s_PingReceiveCount)
    {
        const DWORD now = timeGetTime();
        if (now - s_PingSendTime > 999)
        {
            // Retail reads the time again for the stored send time (065c1dc9) and tests the
            // connected flag a second time (065c1ddd).
            s_PingSendTime = timeGetTime();
            s_PingSendCount++;
            if (m_Connected)
            {
                // .text:065c1de2: the ping payload is the single byte 1.
                unsigned char pingByte = 1;
                DPN_BUFFER_DESC bufferDesc{1, &pingByte};
                DPNHANDLE asyncHandle = 0;
                m_Client->Send(&bufferDesc, 1, 0, nullptr, &asyncHandle, 0x108);
            }
        }
    }

    m_WorkingMsgs.Lock();
    m_WorkingMsgs.CopyList(m_IncomingMsgs);
    for (CDPMessage* msg = m_WorkingMsgs.GetNextMsg(); msg != nullptr; msg = m_WorkingMsgs.GetNextMsg())
    {
        switch (msg->m_Type)
        {
        case MSG_RECEIVE:
        {
            // .text:065c1e5a: retail decompresses into a 0x8000 stack buffer (the 0x8010 frame).
            unsigned char decompressBuffer[0x8000];
            if (codec.Decompress(msg->m_Data, msg->m_Size, decompressBuffer, 0x7fff))
                OnReceive(decompressBuffer, codec.GetLastDecompressedSize());
            else
                OnReceive(msg->m_Data, msg->m_Size);
            // .text:065c1ebf: IDirectPlay8Client::ReturnBuffer (+0x3c), no null check on m_Client.
            if (msg->m_ReceiveBufferHandle != 0)
                m_Client->ReturnBuffer(msg->m_ReceiveBufferHandle, 0);
            break;
        }
        case MSG_CONNECT_COMPLETE:
        {
            // .text:065c1eda
            if (msg->m_ConnectResult == 0)
            {
                m_Connected = true;
                m_PendingConnectAttempts.clear();
            }
            if (!m_PendingConnectAttempts.empty())
            {
                const std::pair<std::wstring, std::wstring> attempt = m_PendingConnectAttempts.front();
                // The same null-for-empty password as ProcessConnectAttempt (065c1f41..065c1f68).
                const bool started = ConnectToServer(
                    attempt.first.c_str(),
                    attempt.second.empty() ? nullptr : attempt.second.c_str());
                m_PendingConnectAttempts.pop_front();
                if (started)
                    break;
            }
            m_ConnectResult = msg->m_ConnectResult;
            OnConnect(msg->m_ConnectResult);
            break;
        }
        case MSG_DISCONNECTED:
            // .text:065c1fc8
            s_PingSendTime = timeGetTime();
            s_PingReceiveTime = 0;
            s_PingSendCount = 0;
            s_PingReceiveCount = 0;
            s_PingLastTime = 0;
            OnDisconnect();
            m_Connected = false;
            break;
        case MSG_ENUM_HOSTS_RESPONSE:
        {
            // .text:065c1ff8
            DPNMSG_ENUM_HOSTS_RESPONSE* const response = reinterpret_cast<DPNMSG_ENUM_HOSTS_RESPONSE*>(msg->m_Data);
            OnAddHost(response);
            response->pAddressSender->Release();
            // SDK exposes a const descriptor; this queue owns its malloc allocation.
            free(response->pApplicationDescription->pwszSessionName);
            free((DPN_APPLICATION_DESC*)(response->pApplicationDescription));
            if (response->pvResponseData != nullptr)
                free(response->pvResponseData);
            free(response);
            break;
        }        default:
            break;
        }
        delete msg;
    }
    m_WorkingMsgs.Unlock();

    (void)timeoutMs; // unused in retail too
}
