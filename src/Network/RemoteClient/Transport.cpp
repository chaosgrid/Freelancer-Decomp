// RemoteClient's network side: hosts the DirectPlay session for remote players, gives each
// connecting client an id (up to 128), splits received data into packets and passes them to
// HandleClientPacket, and encodes and sends outgoing packets. A client that sends a type only a
// server sends, a client type no client sends, or anything but the login packet before its login
// is accepted, is disconnected. While a client's message is handled, the strings it makes Common
// put into its pool are counted against that client.
//
// Also the exports (GetClientInterface, GetChatClientInterface) and the hooks for the log
// function, session name, password, port, client count and per-client statistics.
//
// Retail: RemoteClient.dll.

#include "ClientImpl.h"
#include "RemoteClient/RemoteClient.h"
#include "DALib/Net.h"
#include "Server/Pub.h"
#include "Server/IServerImpl.h"
#include "RPC/Packet.h"
#include "Common/INIReader.h"
#include "../RemoteCommon/PacketRegistry.h"
#include "../RemoteCommon/ServerChannelCodecs01To1F.h"
#include "Port/MsvcrtCompat.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <new>

// Types and helpers local to this file.
namespace
{
    IServer* g_LocalServer = static_cast<IServer*>(&g_Server);
    IChatServer* g_LocalChatServer = static_cast<IChatServer*>(&g_Server);
    // The 0x200-byte log buffer starts at byte 1; byte 0 stays zero, so the test for a trailing
    // newline reads a zero byte for an empty message.
    char g_ServerLogStorage[0x201] = {};

    int __cdecl DefaultServerLog(ErrorCode code, const char* format, ...)
    {
        va_list arguments;
        va_start(arguments, format);
        char* buffer = g_ServerLogStorage + 1;
        _vsnprintf(buffer, 0x200, format, arguments);
        va_end(arguments);
        size_t length = strlen(buffer);
        if (g_ServerLogStorage[length] != '\n' && length < 0x1ff)
        {
            buffer[length] = '\n';
            buffer[length + 1] = 0;
        }
        OutputDebugStringA(buffer);
        return 0;
    }

    RemoteClientLogFunction g_ServerLog = &DefaultServerLog;

    // Not in the original: while one client's message is decoded and handled, the strings it
    // makes Common put into its pool are counted against that client (StringCacheSetSource), for
    // the line Common logs when the pool is first found full; afterwards the source is 0 again.
    struct StringCacheSourceScope
    {
        explicit StringCacheSourceScope(unsigned int clientID) { StringCacheSetSource(clientID); }
        ~StringCacheSourceScope() { StringCacheSetSource(0); }
    };

    class CRemoteClientProxy : public CDPClientProxy
    {
    public:
        ~CRemoteClientProxy() override;
        void OnReceive(unsigned char* data, unsigned long size) override;
        void OnConnect(long result) override;
        void OnDisconnect() override;

        // Disconnects the client and drops what it still sends: retail answers bad input with
        // Disconnect() alone and goes on decoding and dispatching the messages DirectPlay has
        // already queued for the client.
        void Refuse()
        {
            m_Refused = true;
            Disconnect();
        }

        void MarkLoginAccepted() { m_LoginAccepted = true; }
        bool IsRefused() const { return m_Refused; }
        bool IsDisconnectReported() const { return m_DisconnectReported; }
        void MarkDisconnectReported() { m_DisconnectReported = true; }

    private:
        unsigned int m_ClientID = 0;
        // Set by RemoteClientMarkLoginAccepted once Server.dll accepts this connection's login.
        bool m_LoginAccepted = false;
        // Set when this module disconnects the client.
        bool m_Refused = false;
        // Set once the client count has been lowered and Server.dll has been told that this
        // client is gone.
        bool m_DisconnectReported = false;
    };

    // The client packet types no client sends (no sender in remoteserver.dll or freelancer.exe):
    // GFREQUESTSHIPINFO, the six debug packets, and TRADERESPONSE (freelancer.exe never calls
    // IServer::TradeResponse). Retail decodes them like any other type.
    bool RemoteClientIsUnsentClientType(unsigned int opcode)
    {
        switch (opcode)
        {
        case FLPacketOpcode(FLPACKET_CLIENT_GFREQUESTSHIPINFO):
        case FLPacketOpcode(FLPACKET_CLIENT_DBGCREATESHIP):
        case FLPacketOpcode(FLPACKET_CLIENT_DBGLOADSYSTEM):
        case FLPacketOpcode(FLPACKET_CLIENT_DBGDESTROYOBJECT):
        case FLPacketOpcode(FLPACKET_CLIENT_TRADERESPONSE):
        case FLPacketOpcode(FLPACKET_CLIENT_DBGCONSOLE):
        case FLPacketOpcode(FLPACKET_CLIENT_DBGFREESYSTEM):
        case FLPacketOpcode(FLPACKET_CLIENT_DBGRELOCATE_SHIP):
            return true;
        default:
            return false;
        }
    }

    class CRemoteClientHost : public CDPServer
    {
    public:
        CDPClientProxy* CreateClientProxy() override;
    };
} // namespace

double CClientImpl::GetLinkSaturation(unsigned int clientID)
{
    CDPClientProxy* proxy = FindProxy(clientID);
    return proxy != nullptr ? proxy->GetLinkSaturation() : 0.0;
}

unsigned int CClientImpl::GetSendQBytes(unsigned int clientID)
{
    CDPClientProxy* proxy = FindProxy(clientID);
    return proxy != nullptr ? proxy->GetSendQBytes() : 0;
}

unsigned int CClientImpl::GetSendQSize(unsigned int clientID)
{
    CDPClientProxy* proxy = FindProxy(clientID);
    return proxy != nullptr ? proxy->GetSendQSize() : 0;
}

// When Server.dll disconnects a client, Disconnect calls DestroyClient; DirectPlay then destroys
// the player and OnDisconnect runs. The original lowers the count and calls DisConnect in both
// passes, and frees the slot in the first, so its second pass acts on whichever client holds
// the id by then. Here each client is counted and reported once, and the slot stays taken until
// the proxy is destroyed (docs/retail_bugs_fixed.md).
// Retail: 0x06b39a00
void CClientImpl::DisconnectClient(unsigned int clientID)
{
    CRemoteClientProxy* proxy = static_cast<CRemoteClientProxy*>(FindProxy(clientID));
    if (proxy != nullptr)
    {
        if (proxy->IsDisconnectReported())
            return;
        proxy->MarkDisconnectReported();
    }
    --m_NumClients;
    if (proxy != nullptr && !proxy->IsRefused())
        proxy->Refuse();
    RemoteClientGetServer()->DisConnect(clientID, (FLConnection)0);
}

int CClientImpl::Update()
{
    m_Host->DispatchMsgs();
    return 1;
}

bool CClientImpl::Startup(unsigned int maxPlayers, unsigned int port)
{
    m_NumClients = 0;
    m_Host = CreateRemoteClientHost();
    m_Host->BeginHosting(port);
    m_Host->SetSessionName(L"Freelancer Default Session Name");
    m_Host->SetPassword(L"");
    m_Host->SetMaxPlayers((int)maxPlayers);
    m_PacketFactory = RPCGetRemotePacketFactory();

    const char* failureMessage;
    if (RPCRegisterCommonPackets(m_PacketFactory) != 0)
        failureMessage = "CStartup: failed to register common packets";
    else if (RPCRegisterServerPackets(m_PacketFactory) != 0)
        failureMessage = "CStartup: failed to register server packets";
    else if (RPCRegisterClientPackets(m_PacketFactory) != 0)
        failureMessage = "CStartup: failed to register client packets";
    else
    {
        m_Started = true;
        return true;
    }

    g_ServerLog(ErrorCode{0x100004}, failureMessage);
    g_ServerLog(ErrorCode{0x100004}, "CStartup: Could not initialize server sockets.");
    return false;
}

void CClientImpl::Shutdown()
{
    g_ServerLog(ErrorCode{0x100004}, "CShutdown: shutdown remoteclient transmit layer");
    m_Started = false;
    if (m_PacketFactory != nullptr)
    {
        m_PacketFactory->Release();
        m_PacketFactory = nullptr;
    }
    delete m_Host;
    m_Host = nullptr;
}

void CClientImpl::PushToClient(unsigned int clientID, CDAPacket* packet)
{
    CDPClientProxy* proxy = FindProxy(clientID);
    if (proxy != nullptr)
    {
        if (packet == nullptr)
        {
            proxy->Disconnect();
            return;
        }

        unsigned char stackBuffer[0x2800];
        unsigned char* buffer = stackBuffer;
        unsigned int written = 0;
        if (packet->Encode(&buffer, sizeof(stackBuffer), &written) == 0)
        {
            proxy->Send(stackBuffer, written);
            packet->Release();
            return;
        }

        buffer = static_cast<unsigned char*>(malloc(0x19000));
        if (buffer != nullptr)
        {
            if (packet->Encode(&buffer, 0x19000, &written) == 0)
                proxy->Send(buffer, written);
            free(buffer);
        }
    }
    packet->Release();
}

void SetRemoteClientResponseData(bool allowPvp, bool allowNewPlayers,
    int serverVersion, const wchar_t* description, unsigned int serverID,
    const char* serverSignature)
{
    char buffer[0x400];
    sprintf(buffer, "%d:%d:%d:%d:%s:", (unsigned int)allowPvp,
        (unsigned int)allowNewPlayers, serverVersion, serverID, serverSignature);
    unsigned int prefixLength = (unsigned int)strlen(buffer);
    wcscpy(reinterpret_cast<wchar_t*>(buffer + prefixLength), description);
    unsigned int descriptionLength = (unsigned int)wcslen(description);
    g_Client.GetHost()->SetEnumResponse(buffer, prefixLength + descriptionLength * 2 + 2);
}

void SetServerLogFunction(RemoteClientLogFunction function)
{
    if (function != nullptr)
        g_ServerLog = function;
}

void ForceClientLogout(unsigned int clientID)
{
    CDPClientProxy* proxy = g_Client.FindProxy(clientID);
    if (proxy != nullptr)
        proxy->Disconnect();
}

void GetRemoteClientPort(std::vector<unsigned long>& ports)
{
    g_Client.GetHost()->GetPort(ports);
}

void SetRemoteClientPassword(const wchar_t* password)
{
    if (g_Client.GetHost() != nullptr)
        g_Client.GetHost()->SetPassword(password);
}

void SetRemoteClientSessionName(const wchar_t* name)
{
    if (g_Client.GetHost() != nullptr)
        g_Client.GetHost()->SetSessionName(name);
}

IServer* RemoteClientGetServer()
{
    return g_LocalServer;
}

IChatServer* RemoteClientGetChatServer()
{
    return g_LocalChatServer;
}

// Retail: 0x06b39630
CDPClientProxy* CClientImpl::FindProxy(unsigned int clientID) const
{
    return clientID != 0 && clientID <= 128 ? m_ClientProxies[clientID - 1] : nullptr;
}

void RemoteClientMarkLoginAccepted(unsigned int clientID)
{
    CDPClientProxy* const proxy = g_Client.FindProxy(clientID);
    if (proxy != nullptr)
        static_cast<CRemoteClientProxy*>(proxy)->MarkLoginAccepted();
}

extern "C" REMOTECLIENT_API IClient* GetClientInterface()
{
    return &g_Client;
}

extern "C" REMOTECLIENT_API IChatClient* GetChatClientInterface()
{
    return static_cast<IChatClient*>(&g_Client);
}

int GetNumClients()
{
    return g_Client.GetNumClients();
}

CDPServer* CreateRemoteClientHost()
{
    return new (std::nothrow) CRemoteClientHost();
}

CDPClientProxy* CRemoteClientHost::CreateClientProxy()
{
    return new (std::nothrow) CRemoteClientProxy();
}

// Retail: 0x06b39270
CRemoteClientProxy::~CRemoteClientProxy()
{
    // The original clears the slot whatever it holds; here only while it is this proxy's.
    if (m_ClientID != 0 && m_ClientID <= 128 && g_Client.GetClientProxy(m_ClientID - 1) == this)
        g_Client.SetClientProxy(m_ClientID - 1, nullptr);
}

// Retail: 0x06b393e0
void CRemoteClientProxy::OnDisconnect()
{
    if (m_DisconnectReported)
        return;
    g_Client.DisconnectClient(m_ClientID);
}

// Retail: 0x06b39350
void CRemoteClientProxy::OnConnect(long result)
{
    // With all 128 slots taken the id stays 0: the count still rises, the connect response is
    // dropped (FindProxy(0) is null) and Server.dll is told about client 0, as in the original.
    if (m_ClientID == 0)
    {
        for (unsigned int index = 0; index < 128; ++index)
        {
            if (g_Client.GetClientProxy(index) == nullptr)
            {
                g_Client.SetClientProxy(index, this);
                m_ClientID = index + 1;
                break;
            }
        }
    }
    g_Client.CountClient();
    CConnectResponsePacket* packet = nullptr;
    if (g_Client.GetPacketFactory()->AllocateAs(FLPACKET_SERVER_CONNECTRESPONSE, &packet) == 0)
    {
        packet->Value = m_ClientID;
        g_Client.PushToClient(m_ClientID, packet);
    }
    RemoteClientGetServer()->OnConnect(m_ClientID);
}

// Retail: 0x06b392a0
void CRemoteClientProxy::OnReceive(unsigned char* data, unsigned long size)
{
    int remaining = (int)size;
    if (data == nullptr || remaining <= 0)
        return;
    if (m_Refused)
        return;

    StringCacheSourceScope const stringSource(m_ClientID);
    unsigned char* cursor = data;
    do
    {
        // The original reads the next header with whatever is left; a single byte left makes
        // the next decode run with a size of -1. Here the client is disconnected, as for a type
        // the registry does not know.
        if (remaining < 2)
        {
            Refuse();
            return;
        }
        unsigned short header;
        memcpy(&header, cursor, sizeof(header));
        unsigned int channel = header >> 8;
        unsigned int opcode = header & 0xff;
        cursor += 2;
        remaining -= 2;

        // The original allocates and decodes every registered type. Here, before the packet is
        // allocated, a client is disconnected that sends a type only a server sends
        // (PACKET_CHANNEL_SERVER), a client type no client sends, or, before its login is
        // accepted, anything but FLPACKET_CLIENT_LOGIN.
        if (channel == PACKET_CHANNEL_SERVER ||
            (channel == PACKET_CHANNEL_CLIENT && RemoteClientIsUnsentClientType(opcode)) ||
            (!m_LoginAccepted && (channel != PACKET_CHANNEL_CLIENT ||
                                 opcode != FLPacketOpcode(FLPACKET_CLIENT_LOGIN))))
        {
            Refuse();
            return;
        }

        CDAPacket* packet = nullptr;
        unsigned int decodedSize = 0;
        g_Client.GetPacketFactory()->Allocate(channel, opcode, &packet);
        if (packet == nullptr)
        {
            Refuse();
            return;
        }
        if (packet->Decode(cursor, remaining, &decodedSize) != 0)
        {
            // The original leaves the packet and what its decoder allocated; here it is
            // released.
            packet->Release();
            Refuse();
            return;
        }

        HandleClientPacket(m_ClientID, packet);
        if (m_Refused)
            return;
        remaining -= (int)decodedSize;
        // As in the original, and unlike the decoder loop of RemoteServer.dll, cursor is not
        // advanced past the decoded body.
    } while (remaining > 0);
}

int GetClientStats(ClientStats* stats, int* count)
{
    int written = 0;
    for (unsigned int index = 0; index < 128; ++index)
    {
        CDPClientProxy* proxy = g_Client.GetClientProxy(index);
        if (proxy == nullptr)
            continue;

        DPN_CONNECTION_INFO info;
        if (!proxy->GetConnectionStats(&info))
            continue;

        stats[written].BytesSentGuaranteed = info.dwBytesSentGuaranteed;
        stats[written].BytesReceivedGuaranteed = info.dwBytesReceivedGuaranteed;
        stats[written].PacketsSentGuaranteed = info.dwPacketsSentGuaranteed;
        stats[written].PacketsReceivedGuaranteed = info.dwPacketsReceivedGuaranteed;
        stats[written].ThroughputBPS = info.dwThroughputBPS;
        ++written;
    }
    *count = written;
    return written;
}
