// RemoteServer's connection object and exports: connects to the server through DALib's DirectPlay
// client, sends the queued packets (PushToServer), receives incoming data and hands each decoded
// packet to IServerImpl::HandlePacket (ServerPacketReceivers.cpp).
//
// Exports GetServerInterface and GetChatServerInterface.
//
// Retail: RemoteServer.dll.

#include <windows.h>
#define RPCLOCAL_EXPORTS
#define REMOTESERVER_INSTANCE_DEFINITION
#include "RPC/IServerImpl.h"
#undef REMOTESERVER_INSTANCE_DEFINITION
#include "Server/Pub.h"
#include "RPC/IClient.h"
#include "Common/CmnMisc.h" // SinglePlayer
// CollisionGroupDesc's complete definition (server packet 0x48, IClient::SendServerSetCollisionGroups).
#include "Common/Archetype.h"
#include "DALib/Net.h"
#include "RPC/Packet.h"
#include "../RemoteCommon/ServerChannelCodecs.h" // Canonical hardpoint dictionary builder.
#include "Port/MsvcrtCompat.h"

#include <list>
#include <cstdio>
#include <cstdlib>
#include <cwchar>

// Types and helpers local to this file.
namespace
{
    HMODULE g_ClientModule = nullptr;
    IClient* g_LoadedClient = nullptr;
    IChatClient* g_LoadedChatClient = nullptr;
    IClient* g_StartupClient = nullptr;

    typedef IClient* (__cdecl* GetClientInterfaceFn)();
    typedef IChatClient* (__cdecl* GetChatClientInterfaceFn)();

    // The caller's SStartupInfo owns the client-module path.
    // Retail: 0x06bd1000
    IClient* LoadClientModule(const char* modulePath)
    {
        g_ClientModule = LoadLibraryA(modulePath);
        if (g_ClientModule == nullptr)
            return g_LoadedClient;
        GetClientInterfaceFn clientGetter = reinterpret_cast<GetClientInterfaceFn>(GetProcAddress(g_ClientModule, "GetClientInterface"));
        g_LoadedClient = clientGetter();
        GetChatClientInterfaceFn chatGetter = reinterpret_cast<GetChatClientInterfaceFn>(GetProcAddress(g_ClientModule, "GetChatClientInterface"));
        g_LoadedChatClient = chatGetter();
        return g_LoadedClient;
    }

    // Release the matching module reference and clear both facades.
    // Retail: 0x06bd1050
    void UnloadClientModule()
    {
        if (g_ClientModule == nullptr)
            return;
        FreeLibrary(g_ClientModule);
        g_ClientModule = nullptr;
        g_LoadedClient = nullptr;
        g_LoadedChatClient = nullptr;
    }
} // namespace

class CRemoteServerConnection;

// Native derived vtables: 06c0b8d8 (IServer) and 06c0b8d0 (IChatServer). The internal member
// layout is the port's own; only the RPC wire is fixed.
struct CRemoteServerImpl final : IServerImpl
{
    bool Startup(const StartupInfo& info) override;
    void Shutdown() override;
    int Update() override;
    void PushToServer(CDAPacket* packet) override;
    void Connect(const char* serverName, unsigned short* password) override;
    void DisConnect(unsigned int sessionID, FLConnection type) override;
    void SetActiveConnection(FLConnection connection) override;
    bool SwapConnections(FLConnection connA, FLConnection connB) override;
    // 06bd9cd0 (thiscall on g_Server; the connection's OnReceive LAB_06bd98a0 tail-jumps
    // here): decode a received block packet by packet and hand each to HandlePacket.
    void DecodeReceivedPackets(const unsigned char* data, unsigned int size);

    void SetConnected(bool connected) { m_Connected = connected; }

private:
    CRemoteServerConnection* m_Connection = nullptr;
    // Retail has a CRITICAL_SECTION here that Startup initialises on every path (06bd99fd) and
    // Shutdown deletes (06bd9aa9). Nothing enters it, in this module or in freelancer.exe, so
    // the port has no such member.
    // Written where retail writes them (+0x28 at 06bd98c6 and 06bd9c70, +0x2c at 06bd9b49);
    // nothing in this module reads either.
    bool m_Connected = false;
    FLConnection m_ActiveConnection = (FLConnection)0;
};

extern "C" __declspec(dllexport) CRemoteServerImpl g_Server;
CRemoteServerImpl g_Server;

class CRemoteServerConnection final : public CDPClient
{
public:
    void OnReceive(unsigned char* data, unsigned long size) override;
    void OnConnect(long result) override;
    void OnDisconnect() override;
};

extern int RegisterCommonPackets(CPacketFactory* packetFactory);
extern int RegisterServerPackets(CPacketFactory* packetFactory);
extern int RegisterClientPackets(CPacketFactory* packetFactory);

// This derived class is the real network object; the exported base keeps its
// no-op bodies.
// Retail: 0x06bd9930
bool CRemoteServerImpl::Startup(const StartupInfo& info)
{
    bool result = false;
    g_StartupClient = LoadClientModule(info.ModulePath);
    if (g_StartupClient != nullptr) {
        result = g_StartupClient->Startup(info.MaxPlayers, info.Port);
        m_Connection = new (std::nothrow) CRemoteServerConnection;
        if (result) {
            // Each registration returns 0 on success, and the first failure skips the rest.
            // Retail stores true again when all three succeed (06bd99f3), where the result is
            // already true, and never clears it: a failed registration does not make Startup
            // fail.
            m_PacketFactory = RPCGetRemotePacketFactory();
            if (m_PacketFactory != nullptr &&
                RegisterClientPackets(m_PacketFactory) == 0 &&
                RegisterCommonPackets(m_PacketFactory) == 0 &&
                RegisterServerPackets(m_PacketFactory) == 0) {
                result = true;
            }
        }
    }
    return result;
}

// The client facade shuts down before its DirectPlay transport.
// Retail: 0x06bd9a70
void CRemoteServerImpl::Shutdown()
{
    if (g_StartupClient != nullptr) {
        g_StartupClient->Shutdown();
    }
    if (m_Connection != nullptr) {
        delete m_Connection;
        m_Connection = nullptr;
    }
    if (m_PacketFactory != nullptr) {
        m_PacketFactory->Release();
    }
    UnloadClientModule();
}

// Retail: 0x06bd9c90
int CRemoteServerImpl::Update()
{
    GiveServerRunPermission();
    m_Connection->DispatchMsgs(100);
    WaitForClientRunPermission();
    return 1;
}

// LAB_06bd9ac0 consumes the packet regardless of encode/send outcome.
void CRemoteServerImpl::PushToServer(CDAPacket* packet)
{
    unsigned char buffer[0x2800];
    unsigned char* bufferStart = buffer;
    unsigned int length;
    if (packet->Encode(&bufferStart, sizeof(buffer), &length) == 0) {
        m_Connection->Send(buffer, length);
    }
    packet->Release();
}

// 06bd9cd0 (LAB_06bd98a0 tail-jumps here). Retail skips only the 2-byte id
// of a packet that fails Allocate or Decode (06bd9d1d, 06bd9d2f JNE 06bd9d47) and leaks a
// packet whose Decode failed, then reads the rest of its body as ids. The wire carries no
// packet length, so the port keeps the skip only for an id it has no type for: a client packet
// id, a failed decode and a decode that reports more bytes than were left end the block, and
// a packet that failed is released.
void CRemoteServerImpl::DecodeReceivedPackets(const unsigned char* data, unsigned int size)
{
    const unsigned char* cursor = data;
    unsigned int remaining = size;

    while (remaining >= 2) {
        unsigned short packetID = *(const unsigned short*)cursor;
        unsigned int channel = packetID >> 8;
        unsigned int opcode = packetID & 0xff;

        cursor += 2;
        remaining -= 2;

        // Only a client sends client packets: RemoteClient allocates none for sending.
        // Retail decodes them here and HandlePacket then ignores them; the port refuses them
        // before Allocate.
        if (channel == PACKET_CHANNEL_CLIENT)
            return;
        CDAPacket* packet = nullptr;
        if (!m_PacketFactory || m_PacketFactory->Allocate(channel, opcode, &packet) != 0)
            continue;
        unsigned int bytesRead = 0;
        if (packet->Decode(cursor, remaining, &bytesRead) != 0 || bytesRead > remaining) {
            packet->Release();
            return;
        }
        cursor += bytesRead;
        remaining -= bytesRead;
        HandlePacket(packet);
    }
}

// LAB_06bd98a0 only accepts a nonnull DirectPlay buffer.
void CRemoteServerConnection::OnReceive(unsigned char* data, unsigned long size)
{
    if (data != nullptr) {
        g_Server.DecodeReceivedPackets(data, size);
    }
}

// Retail: 0x06bd98c0
void CRemoteServerConnection::OnDisconnect()
{
    g_Server.SetConnected(false);
    g_StartupClient->DisconnectClient(0);
}

// LAB_06bd98e0 reports only failed DirectPlay connections to freelancer.exe.
void CRemoteServerConnection::OnConnect(long result)
{
    if (result == 0)
        return;
    typedef void (__cdecl* HandleConnectErrorFn)(long);
    HandleConnectErrorFn handler = reinterpret_cast<HandleConnectErrorFn>(GetProcAddress(GetModuleHandleA(nullptr), "HandleConnectError"));
    handler(result);
}

// The remote server's own slot always answers false.
// Retail: 0x06bd9b30
bool CRemoteServerImpl::SwapConnections(FLConnection connA, FLConnection connB)
{
    return false;
}

// LAB_06bd9b40 uses a signed comparison against connection slot 2.
void CRemoteServerImpl::SetActiveConnection(FLConnection connection)
{
    if ((int)connection < 2) {
        m_ActiveConnection = connection;
    }
}

// LAB_06bd9c70 deliberately notifies the facade without closing CDPClient here.
void CRemoteServerImpl::DisConnect(unsigned int sessionID, FLConnection type)
{
    m_Connected = false;
    g_StartupClient->DisconnectClient(0);
}

// LAB_06bd9b50 skips the native seven-byte URL prefix and tries ports right to left.
void CRemoteServerImpl::Connect(const char* serverName, unsigned short* password)
{
    GUID applicationGUID = {0xa690f026, 0x26f0, 0x4e57, {0xac, 0xa0, 0xec, 0xf8, 0x68, 0xe4, 0x8d, 0x21}};
    m_Connection->SetGUID(applicationGUID);
    char* copy = _strdup(serverName);
    char* host = copy;
    char* separator = std::strrchr(copy, ':');
    if (separator != nullptr) {
        char* ports = separator + 1;
        *separator = '\0';
        host += 7;
        char* comma = std::strrchr(ports, ',');
        wchar_t address[1024];
        while (comma != nullptr) {
            *comma = '\0';
            unsigned short port = (unsigned short)MsvcrtAtoi(comma + 1);
            _swprintf(address, L"x-directplay:/hostname=%S;port=%d", host, (unsigned int)port);
            m_Connection->AddConnectAttempt(address, reinterpret_cast<wchar_t*>(password));
            comma = std::strrchr(ports, ',');
        }
        unsigned short port = (unsigned short)MsvcrtAtoi(ports);
        _swprintf(address, L"x-directplay:/hostname=%S;port=%d", host, (unsigned int)port);
        m_Connection->AddConnectAttempt(address, reinterpret_cast<wchar_t*>(password));
    }
    m_Connection->ProcessConnectAttempt();
    std::free(copy);
}

extern "C" __declspec(dllexport) IServer* __cdecl GetServerInterface()
{
    return &g_Server;
}

extern "C" __declspec(dllexport) void* __cdecl GetChatServerInterface()
{
    return static_cast<IChatServer*>(&g_Server);
}

// Each network DLL emits the trivial abstract IClient special members, as retail.
IClient::IClient() {}
IClient::IClient(const IClient& other) {}
IClient& IClient::operator=(const IClient& other) { return *this; }

