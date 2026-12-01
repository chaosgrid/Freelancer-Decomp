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
#include "remoteclient.h"
#include "dalib_net.h"
#include "server_pub.h"
#include "server_iserverimpl.h"
#include "rpc_packet.h"
#include "common_ini.h"                 // StringCacheSetSource
#include "../RemoteCommon/remote_packet_codecs.h"
#include "../RemoteCommon/remote_server_channel_codecs.h"
#include "msvcrt_compat.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <new>

namespace
{
    IServer* g_LocalServer = static_cast<IServer*>(&Server);
    IChatServer* g_LocalChatServer = static_cast<IChatServer*>(&Server);
    // Byte 0 is the native zero byte preceding the 0x200-byte log buffer.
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

    // Port-only: while one client's message is decoded and handled, the strings it makes Common
    // put into its pool are counted against that client (StringCacheSetSource), for the line
    // Common logs when the pool is first found full; afterwards the source is 0 again.
    struct CStringCacheSourceScope
    {
        explicit CStringCacheSourceScope(unsigned int clientID) { StringCacheSetSource(clientID); }
        ~CStringCacheSourceScope() { StringCacheSetSource(0); }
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
}

double CClientImpl::GetLinkSaturation(unsigned int clientID)
{
    CDPClientProxy* proxy = FindProxy(clientID);
    return proxy != nullptr ? proxy->GetLinkSaturation() : 0.0;
}

unsigned int CClientImpl::GetSendQBytes(unsigned int clientID)
{
    CDPClientProxy* proxy = FindProxy(clientID);
    return proxy != nullptr ? proxy->GetSendQBytes() : 0u;
}

unsigned int CClientImpl::GetSendQSize(unsigned int clientID)
{
    CDPClientProxy* proxy = FindProxy(clientID);
    return proxy != nullptr ? proxy->GetSendQSize() : 0u;
}

// When Server.dll disconnects a client, Disconnect calls DestroyClient; DirectPlay then destroys
// the player and OnDisconnect runs. Retail (06b39a00, 06b393e0) lowers the count and calls
// DisConnect in both passes, and frees the slot in the first (06b39a48), so its second pass acts
// on whichever client holds the id by then. Here each client is counted and reported once, and
// the slot stays taken until the proxy is destroyed (docs/retail_bugs_fixed.md).
void CClientImpl::DisconnectClient(unsigned int clientID)
{
    CRemoteClientProxy* proxy = static_cast<CRemoteClientProxy*>(FindProxy(clientID));
    if (proxy != nullptr)
    {
        if (proxy->m_DisconnectReported)
            return;
        proxy->m_DisconnectReported = true;
    }
    --m_NumClients;
    if (proxy != nullptr && !proxy->m_Refused)
        proxy->Refuse();
    RemoteClientGetServer()->DisConnect(clientID, static_cast<EFLConnection>(0));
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
    m_Host->SetMaxPlayers(static_cast<int>(maxPlayers));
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
    CDAPacket* wirePacket = reinterpret_cast<CDAPacket*>(packet);
    CDPClientProxy* proxy = FindProxy(clientID);
    if (proxy != nullptr)
    {
        if (wirePacket == nullptr)
        {
            proxy->Disconnect();
            return;
        }

        unsigned char stackBuffer[0x2800];
        unsigned char* buffer = stackBuffer;
        unsigned int written = 0;
        if (wirePacket->Encode(&buffer, sizeof(stackBuffer), &written) == 0)
        {
            proxy->Send(stackBuffer, written);
            wirePacket->Release();
            return;
        }

        buffer = static_cast<unsigned char*>(malloc(0x19000));
        if (buffer != nullptr)
        {
            if (wirePacket->Encode(&buffer, 0x19000, &written) == 0)
                proxy->Send(buffer, written);
            free(buffer);
        }
    }
    wirePacket->Release();
}

void SetRemoteClientResponseData(bool allowPvp, bool allowNewPlayers,
    int serverVersion, const wchar_t* description, unsigned int serverID,
    const char* serverSignature)
{
    char buffer[0x400];
    sprintf(buffer, "%d:%d:%d:%d:%s:", static_cast<unsigned int>(allowPvp),
        static_cast<unsigned int>(allowNewPlayers), serverVersion, serverID, serverSignature);
    unsigned int prefixLength = static_cast<unsigned int>(strlen(buffer));
    wcscpy(reinterpret_cast<wchar_t*>(buffer + prefixLength), description);
    unsigned int descriptionLength = static_cast<unsigned int>(wcslen(description));
    g_Client.m_Host->SetEnumResponse(buffer, prefixLength + descriptionLength * 2 + 2);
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
    g_Client.m_Host->GetPort(ports);
}

void SetRemoteClientPassword(const wchar_t* password)
{
    if (g_Client.m_Host != nullptr)
        g_Client.m_Host->SetPassword(password);
}

void SetRemoteClientSessionName(const wchar_t* name)
{
    if (g_Client.m_Host != nullptr)
        g_Client.m_Host->SetSessionName(name);
}

IServer* RemoteClientGetServer()
{
    return g_LocalServer;
}

IChatServer* RemoteClientGetChatServer()
{
    return g_LocalChatServer;
}

CDPClientProxy* CClientImpl::FindProxy(unsigned int clientID) const
{
    // Retail 06b39630.
    return clientID != 0 && clientID <= 128 ? m_ClientProxies[clientID - 1] : nullptr;
}

void RemoteClientMarkLoginAccepted(unsigned int clientID)
{
    CDPClientProxy* const proxy = g_Client.FindProxy(clientID);
    if (proxy != nullptr)
        static_cast<CRemoteClientProxy*>(proxy)->m_LoginAccepted = true;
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
    return g_Client.m_NumClients;
}

CDPServer* CreateRemoteClientHost()
{
    return new (std::nothrow) CRemoteClientHost();
}

CDPClientProxy* CRemoteClientHost::CreateClientProxy()
{
    return new (std::nothrow) CRemoteClientProxy();
}

CRemoteClientProxy::~CRemoteClientProxy()
{
    // Retail (06b39284) clears the slot whatever it holds; the port only while it is this
    // proxy's.
    if (m_ClientID != 0 && m_ClientID <= 128 && g_Client.m_ClientProxies[m_ClientID - 1] == this)
        g_Client.m_ClientProxies[m_ClientID - 1] = nullptr;
}

void CRemoteClientProxy::OnDisconnect()
{
    if (m_DisconnectReported)
        return;
    g_Client.DisconnectClient(m_ClientID);
}

void CRemoteClientProxy::OnConnect(long result)
{
    // With all 128 slots taken the id stays 0: the count still rises, the connect response is
    // dropped (FindProxy(0) is null) and Server.dll is told about client 0, as in retail
    // (06b39350).
    if (m_ClientID == 0)
    {
        for (unsigned int index = 0; index < 128; ++index)
        {
            if (g_Client.m_ClientProxies[index] == nullptr)
            {
                g_Client.m_ClientProxies[index] = this;
                m_ClientID = index + 1;
                break;
            }
        }
    }
    ++g_Client.m_NumClients;
    CDAPacket* packet = nullptr;
    if (g_Client.m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CONNECTRESPONSE), &packet) == 0)
    {
        static_cast<CConnectResponsePacket*>(packet)->m_Value = m_ClientID;
        g_Client.PushToClient(m_ClientID, packet->AsRaw());
    }
    RemoteClientGetServer()->OnConnect(m_ClientID);
}

void CRemoteClientProxy::OnReceive(unsigned char* data, unsigned long size)
{
    int remaining = static_cast<int>(size);
    if (data == nullptr || remaining <= 0)
        return;
    if (m_Refused)
        return;

    CStringCacheSourceScope const stringSource(m_ClientID);
    unsigned char* cursor = data;
    do
    {
        // Retail (06b392c0) reads the next header with whatever is left; a single byte left
        // makes the next decode run with a size of -1. The port disconnects, as for a type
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

        // Retail (06b392fb) allocates and decodes every registered type. The port disconnects
        // a client that sends a type only a server sends (channel 2), a client type no client
        // sends, or, before its login is accepted, anything but FLPACKET_CLIENT_LOGIN -- before
        // the packet is allocated.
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
        g_Client.m_PacketFactory->Allocate(channel, opcode, &packet);
        if (packet == nullptr)
        {
            Refuse();
            return;
        }
        if (packet->Decode(cursor, remaining, &decodedSize) != 0)
        {
            // Retail (06b39318) leaves the packet and what its decoder allocated; the port
            // releases it.
            packet->Release();
            Refuse();
            return;
        }

        HandleClientPacket(m_ClientID, packet);
        if (m_Refused)
            return;
        remaining -= static_cast<int>(decodedSize);
        // Retail quirk (06b3932d): unlike remoteserver's decoder loop, cursor is not advanced
        // past the decoded body.
    } while (remaining > 0);
}

int GetClientStats(ClientStats* stats, int* count)
{
    int written = 0;
    for (unsigned int index = 0; index < 128; ++index)
    {
        CDPClientProxy* proxy = g_Client.m_ClientProxies[index];
        if (proxy == nullptr)
            continue;

        DPN_CONNECTION_INFO info;
        if (!proxy->GetConnectionStats(&info))
            continue;

        stats[written].bytesSentGuaranteed = info.dwBytesSentGuaranteed;
        stats[written].bytesReceivedGuaranteed = info.dwBytesReceivedGuaranteed;
        stats[written].packetsSentGuaranteed = info.dwPacketsSentGuaranteed;
        stats[written].packetsReceivedGuaranteed = info.dwPacketsReceivedGuaranteed;
        stats[written].throughputBPS = info.dwThroughputBPS;
        ++written;
    }
    *count = written;
    return written;
}
