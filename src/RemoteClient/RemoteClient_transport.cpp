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
    IServer* GLocalServer = static_cast<IServer*>(&Server);
    IChatServer* GLocalChatServer = static_cast<IChatServer*>(&Server);
    // Byte 0 is the native zero byte preceding the 0x200-byte log buffer.
    char GServerLogStorage[0x201] = {};

    int __cdecl DefaultServerLog(ErrorCode Code, const char* Format, ...)
    {
        va_list Arguments;
        va_start(Arguments, Format);
        char* Buffer = GServerLogStorage + 1;
        _vsnprintf(Buffer, 0x200, Format, Arguments);
        va_end(Arguments);
        size_t Length = strlen(Buffer);
        if (GServerLogStorage[Length] != '\n' && Length < 0x1ff)
        {
            Buffer[Length] = '\n';
            Buffer[Length + 1] = 0;
        }
        OutputDebugStringA(Buffer);
        return 0;
    }

    FRemoteClientLogFunction GServerLog = &DefaultServerLog;

    // Port-only: while one client's message is decoded and handled, the strings it makes Common
    // put into its pool are counted against that client (StringCacheSetSource), for the line
    // Common logs when the pool is first found full; afterwards the source is 0 again.
    struct FStringCacheSourceScope
    {
        explicit FStringCacheSourceScope(unsigned int ClientId) { StringCacheSetSource(ClientId); }
        ~FStringCacheSourceScope() { StringCacheSetSource(0); }
    };

    class CRemoteClientProxy : public CDPClientProxy
    {
    public:
        ~CRemoteClientProxy() override;
        void OnReceive(unsigned char* Data, unsigned long Size) override;
        void OnConnect(long Result) override;
        void OnDisconnect() override;

        // Disconnects the client and drops what it still sends: retail answers bad input with
        // Disconnect() alone and goes on decoding and dispatching the messages DirectPlay has
        // already queued for the client.
        void Refuse()
        {
            bRefused = true;
            Disconnect();
        }

        unsigned int ClientId = 0;
        // Set by RemoteClientMarkLoginAccepted once Server.dll accepts this connection's login.
        bool bLoginAccepted = false;
        // Set when this module disconnects the client.
        bool bRefused = false;
    };

    // The channel-3 types no client sends (no sender in remoteserver.dll or freelancer.exe):
    // GFREQUESTSHIPINFO, the six debug packets, and TRADERESPONSE (freelancer.exe never calls
    // IServer::TradeResponse). Retail decodes them like any other type.
    bool RemoteClientIsUnsentClientType(unsigned int Opcode)
    {
        switch (Opcode)
        {
        case FlPacketOpcode(FLPACKET_CLIENT_GFREQUESTSHIPINFO):
        case FlPacketOpcode(FLPACKET_CLIENT_DBGCREATESHIP):
        case FlPacketOpcode(FLPACKET_CLIENT_DBGLOADSYSTEM):
        case FlPacketOpcode(FLPACKET_CLIENT_DBGDESTROYOBJECT):
        case FlPacketOpcode(FLPACKET_CLIENT_TRADERESPONSE):
        case FlPacketOpcode(FLPACKET_CLIENT_DBGCONSOLE):
        case FlPacketOpcode(FLPACKET_CLIENT_DBGFREESYSTEM):
        case FlPacketOpcode(FLPACKET_CLIENT_DBGRELOCATE_SHIP):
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

double CClientImpl::GetLinkSaturation(unsigned int ClientId)
{
    CDPClientProxy* Proxy = FindProxy(ClientId);
    return Proxy != nullptr ? Proxy->GetLinkSaturation() : 0.0;
}

unsigned int CClientImpl::GetSendQBytes(unsigned int ClientId)
{
    CDPClientProxy* Proxy = FindProxy(ClientId);
    return Proxy != nullptr ? Proxy->GetSendQBytes() : 0u;
}

unsigned int CClientImpl::GetSendQSize(unsigned int ClientId)
{
    CDPClientProxy* Proxy = FindProxy(ClientId);
    return Proxy != nullptr ? Proxy->GetSendQSize() : 0u;
}

void CClientImpl::DisconnectClient(unsigned int ClientId)
{
    --NumClients;
    CDPClientProxy* Proxy = FindProxy(ClientId);
    if (Proxy != nullptr)
        static_cast<CRemoteClientProxy*>(Proxy)->Refuse();
    RemoteClientGetServer()->DisConnect(ClientId, static_cast<EFLConnection>(0));
    // Retail (06b39a48) frees the slot here although the proxy lives on until DirectPlay
    // destroys the player, so a client connecting in between gets the same id; the port
    // leaves that to the proxy's destructor.
}

int CClientImpl::Update()
{
    Host->DispatchMsgs();
    return 1;
}

bool CClientImpl::Startup(unsigned int MaxPlayers, unsigned int Port)
{
    NumClients = 0;
    Host = CreateRemoteClientHost();
    Host->BeginHosting(Port);
    Host->SetSessionName(L"Freelancer Default Session Name");
    Host->SetPassword(L"");
    Host->SetMaxPlayers(static_cast<int>(MaxPlayers));
    Serializer = RpcGetRemotePacketSerializer();

    const char* FailureMessage;
    if (RpcRegisterCommonScalarPackets(Serializer) != 0)
        FailureMessage = "CStartup: failed to register common packets";
    else if (RpcRegisterRemoteClientServerPackets(Serializer) != 0)
        FailureMessage = "CStartup: failed to register server packets";
    else if (RpcRegisterClientScalarPackets(Serializer) != 0)
        FailureMessage = "CStartup: failed to register client packets";
    else
    {
        bStarted = true;
        return true;
    }

    GServerLog(ErrorCode{0x100004}, FailureMessage);
    GServerLog(ErrorCode{0x100004}, "CStartup: Could not initialize server sockets.");
    return false;
}

void CClientImpl::Shutdown()
{
    GServerLog(ErrorCode{0x100004}, "CShutdown: shutdown remoteclient transmit layer");
    bStarted = false;
    if (Serializer != nullptr)
    {
        Serializer->Release();
        Serializer = nullptr;
    }
    delete Host;
    Host = nullptr;
}

void CClientImpl::PushToClient(unsigned int ClientId, CDAPacket* Packet)
{
    FPacketBase* WirePacket = reinterpret_cast<FPacketBase*>(Packet);
    CDPClientProxy* Proxy = FindProxy(ClientId);
    if (Proxy != nullptr)
    {
        if (WirePacket == nullptr)
        {
            Proxy->Disconnect();
            return;
        }

        unsigned char StackBuffer[0x2800];
        unsigned char* Buffer = StackBuffer;
        unsigned int Written = 0;
        if (WirePacket->Encode(&Buffer, sizeof(StackBuffer), &Written) == 0)
        {
            Proxy->Send(StackBuffer, Written);
            WirePacket->Release();
            return;
        }

        Buffer = static_cast<unsigned char*>(malloc(0x19000));
        if (Buffer != nullptr)
        {
            if (WirePacket->Encode(&Buffer, 0x19000, &Written) == 0)
                Proxy->Send(Buffer, Written);
            free(Buffer);
        }
    }
    WirePacket->Release();
}

void SetRemoteClientResponseData(bool bAllowPvp, bool bAllowNewPlayers,
    int ServerVersion, const wchar_t* Description, unsigned int ServerId,
    const char* ServerSignature)
{
    char Buffer[0x400];
    sprintf(Buffer, "%d:%d:%d:%d:%s:", static_cast<unsigned int>(bAllowPvp),
        static_cast<unsigned int>(bAllowNewPlayers), ServerVersion, ServerId, ServerSignature);
    unsigned int PrefixLength = static_cast<unsigned int>(strlen(Buffer));
    wcscpy(reinterpret_cast<wchar_t*>(Buffer + PrefixLength), Description);
    unsigned int DescriptionLength = static_cast<unsigned int>(wcslen(Description));
    Client.Host->SetEnumResponse(Buffer, PrefixLength + DescriptionLength * 2 + 2);
}

void SetServerLogFunction(FRemoteClientLogFunction Function)
{
    if (Function != nullptr)
        GServerLog = Function;
}

void ForceClientLogout(unsigned int ClientId)
{
    CDPClientProxy* Proxy = Client.FindProxy(ClientId);
    if (Proxy != nullptr)
        Proxy->Disconnect();
}

void GetRemoteClientPort(std::vector<unsigned long>& Ports)
{
    Client.Host->GetPort(Ports);
}

void SetRemoteClientPassword(const wchar_t* Password)
{
    if (Client.Host != nullptr)
        Client.Host->SetPassword(Password);
}

void SetRemoteClientSessionName(const wchar_t* Name)
{
    if (Client.Host != nullptr)
        Client.Host->SetSessionName(Name);
}

IServer* RemoteClientGetServer()
{
    return GLocalServer;
}

IChatServer* RemoteClientGetChatServer()
{
    return GLocalChatServer;
}

CDPClientProxy* CClientImpl::FindProxy(unsigned int ClientId) const
{
    // Retail 06b39630.
    return ClientId != 0 && ClientId <= 128 ? ClientProxies[ClientId - 1] : nullptr;
}

void RemoteClientMarkLoginAccepted(unsigned int ClientId)
{
    CDPClientProxy* const Proxy = Client.FindProxy(ClientId);
    if (Proxy != nullptr)
        static_cast<CRemoteClientProxy*>(Proxy)->bLoginAccepted = true;
}

extern "C" REMOTECLIENT_API IClient* GetClientInterface()
{
    return &Client;
}

extern "C" REMOTECLIENT_API IChatClient* GetChatClientInterface()
{
    return static_cast<IChatClient*>(&Client);
}

int GetNumClients()
{
    return Client.NumClients;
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
    if (ClientId != 0 && ClientId <= 128 && Client.ClientProxies[ClientId - 1] == this)
        Client.ClientProxies[ClientId - 1] = nullptr;
}

void CRemoteClientProxy::OnDisconnect()
{
    Client.DisconnectClient(ClientId);
}

void CRemoteClientProxy::OnConnect(long Result)
{
    if (ClientId == 0)
    {
        for (unsigned int Index = 0; Index < 128; ++Index)
        {
            if (Client.ClientProxies[Index] == nullptr)
            {
                Client.ClientProxies[Index] = this;
                ClientId = Index + 1;
                break;
            }
        }
    }
    ++Client.NumClients;
    FPacketBase* Packet = nullptr;
    if (Client.Serializer->Allocate(kPacketChannelServer, FlPacketOpcode(FLPACKET_SERVER_CONNECTRESPONSE), &Packet) == 0)
    {
        static_cast<FRpcConnectResponsePacket*>(Packet)->Value = ClientId;
        Client.PushToClient(ClientId, Packet->AsRaw());
    }
    RemoteClientGetServer()->OnConnect(ClientId);
}

void CRemoteClientProxy::OnReceive(unsigned char* Data, unsigned long Size)
{
    int Remaining = static_cast<int>(Size);
    if (Data == nullptr || Remaining <= 0)
        return;
    if (bRefused)
        return;

    FStringCacheSourceScope const StringSource(ClientId);
    unsigned char* Cursor = Data;
    do
    {
        // Retail (06b392c0) reads the next header with whatever is left; a single byte left
        // makes the next decode run with a size of -1. The port disconnects, as for a type
        // the registry does not know.
        if (Remaining < 2)
        {
            Refuse();
            return;
        }
        unsigned short Header;
        memcpy(&Header, Cursor, sizeof(Header));
        unsigned int Channel = Header >> 8;
        unsigned int Opcode = Header & 0xff;
        Cursor += 2;
        Remaining -= 2;

        // Retail (06b392fb) allocates and decodes every registered type. The port disconnects
        // a client that sends a type only a server sends (channel 2), a client type no client
        // sends, or, before its login is accepted, anything but FLPACKET_CLIENT_LOGIN -- before
        // the packet is allocated.
        if (Channel == kPacketChannelServer ||
            (Channel == kPacketChannelClient && RemoteClientIsUnsentClientType(Opcode)) ||
            (!bLoginAccepted && (Channel != kPacketChannelClient ||
                                 Opcode != FlPacketOpcode(FLPACKET_CLIENT_LOGIN))))
        {
            Refuse();
            return;
        }

        FPacketBase* Packet = nullptr;
        unsigned int DecodedSize = 0;
        Client.Serializer->Allocate(Channel, Opcode, &Packet);
        if (Packet == nullptr)
        {
            Refuse();
            return;
        }
        if (Packet->Decode(Cursor, Remaining, &DecodedSize) != 0)
        {
            // Retail (06b39318) leaves the packet and what its decoder allocated; the port
            // releases it.
            Packet->Release();
            Refuse();
            return;
        }

        HandleClientPacket(ClientId, Packet);
        if (bRefused)
            return;
        Remaining -= static_cast<int>(DecodedSize);
        // Retail quirk (06b3932d): unlike remoteserver's decoder loop, Cursor is not advanced
        // past the decoded body.
    } while (Remaining > 0);
}

int GetClientStats(FClientStats* Stats, int* Count)
{
    int Written = 0;
    for (unsigned int Index = 0; Index < 128; ++Index)
    {
        CDPClientProxy* Proxy = Client.ClientProxies[Index];
        if (Proxy == nullptr)
            continue;

        DPN_CONNECTION_INFO Info;
        if (!Proxy->GetConnectionStats(&Info))
            continue;

        Stats[Written].BytesSentGuaranteed = Info.dwBytesSentGuaranteed;
        Stats[Written].BytesReceivedGuaranteed = Info.dwBytesReceivedGuaranteed;
        Stats[Written].PacketsSentGuaranteed = Info.dwPacketsSentGuaranteed;
        Stats[Written].PacketsReceivedGuaranteed = Info.dwPacketsReceivedGuaranteed;
        Stats[Written].ThroughputBps = Info.dwThroughputBPS;
        ++Written;
    }
    *Count = Written;
    return Written;
}
