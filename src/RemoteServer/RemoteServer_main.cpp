// RemoteServer's connection object and exports: connects to the server through DALib's DirectPlay
// client, sends the queued packets (PushToServer), receives incoming data, and calls
// RPCHandleIncomingPacket, which rebuilds the arguments of each common packet and calls the game's
// IClient.
//
// Exports GetServerInterface and GetChatServerInterface.
//
// Retail: RemoteServer.dll.

#include <windows.h>
#define RPCLOCAL_EXPORTS
#define REMOTESERVER_INSTANCE_DEFINITION
#include "../include/rpc_iserver.h"
#undef REMOTESERVER_INSTANCE_DEFINITION
#include "../include/server_pub.h"
#include "../include/rpc_iclient.h"
#include "../include/freelancer_client.h"
#include "../include/common_misc.h" // SinglePlayer
// CollisionGroupDesc's complete definition (server packet 0x48, IClient::SendServerSetCollisionGroups).
#include "../include/common_archetype.h"
#include "../include/dalib_net.h"
#include "../include/rpc_packet.h"
#include "../RemoteCommon/remote_packet_codecs.h"
#include "../RemoteCommon/remote_server_channel_codecs.h" // Canonical hardpoint dictionary builder.
#include "../include/msvcrt_compat.h"
#include "RemoteServer_serverchannel_private.h"

#include <list>
#include <cstdio>
#include <cstdlib>
#include <cwchar>

#include "../include/rpc_iclient_args.h"

namespace
{
    IClient* g_GameClient = static_cast<IClient*>(&g_Client);
    IChatClient* g_GameChatClient = static_cast<IChatClient*>(&g_Client);

    HMODULE g_ClientModule = nullptr;
    IClient* g_LoadedClient = nullptr;
    IChatClient* g_LoadedChatClient = nullptr;
    IClient* g_StartupClient = nullptr;

    typedef IClient* (__cdecl* GetClientInterfaceFn)();
    typedef IChatClient* (__cdecl* GetChatClientInterfaceFn)();

    // FUN_06bd1000: the caller's SStartupInfo owns the client-module path.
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

    // FUN_06bd1050: release the matching module reference and clear both facades.
    void UnloadClientModule()
    {
        if (g_ClientModule == nullptr)
            return;
        FreeLibrary(g_ClientModule);
        g_ClientModule = nullptr;
        g_LoadedClient = nullptr;
        g_LoadedChatClient = nullptr;
    }
}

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

    CRemoteServerConnection* m_Connection = nullptr;
    CRITICAL_SECTION m_CriticalSection;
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

// LAB_06bd9930. This derived class is the real network object; the exported base keeps its
// no-op bodies.
bool CRemoteServerImpl::Startup(const StartupInfo& info)
{
    bool result = false;
    g_StartupClient = LoadClientModule(info.modulePath);
    if (g_StartupClient != nullptr) {
        result = g_StartupClient->Startup(info.maxPlayers, info.port);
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
    // Retail sets the lock up on every path (06bd99fd), also when the client module is missing.
    InitializeCriticalSection(&m_CriticalSection);
    return result;
}

// FUN_06bd9a70: the client facade shuts down before its DirectPlay transport.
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
    DeleteCriticalSection(&m_CriticalSection);
    UnloadClientModule();
}

// FUN_06bd9c90.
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
    CDAPacket* typedPacket = reinterpret_cast<CDAPacket*>(packet);
    if (typedPacket->Encode(&bufferStart, sizeof(buffer), &length) == 0) {
        m_Connection->Send(buffer, length);
    }
    typedPacket->Release();
}

// 06bd9cd0 (no Ghidra function; LAB_06bd98a0 tail-jumps here). Retail skips only the 2-byte id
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
        HandlePacket(packet->AsRaw());
    }
}

// LAB_06bd98a0 only accepts a nonnull DirectPlay buffer.
void CRemoteServerConnection::OnReceive(unsigned char* data, unsigned long size)
{
    if (data != nullptr) {
        g_Server.DecodeReceivedPackets(data, size);
    }
}

// LAB_06bd98c0.
void CRemoteServerConnection::OnDisconnect()
{
    g_Server.m_Connected = false;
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

// LAB_06bd9b30: the remote server's own slot always answers false.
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

void RPCHandleIncomingPacket(unsigned int clientID, CDAPacket* packet)
{
    IClient* client = g_GameClient;

    unsigned int channel = packet->GetChannel();
    unsigned int opcode = packet->GetOpcode();

    if (channel == PACKET_CHANNEL_COMMON)
    {
        // COMMON payloads are reconstructed into real owning argument objects.
        switch (opcode)
        {
            case FLPacketOpcode(FLPACKET_COMMON_UPDATEOBJECT):
            {
                const CUpdateObjectPacket* wire = static_cast<const CUpdateObjectPacket*>(packet);
                CommonUpdateObjectInfo info;
                info.objectID = wire->m_ObjectID;
                info.orientation = wire->m_Orientation;
                info.position = wire->m_Position;
                // 06bd3b9a: retail moves both floats through the x87 stack.
                info.timestamp = wire->m_UpdateTime;
                info.throttle = wire->m_Throttle;
                info.state = wire->m_State;
                client->SendCommonUpdateObject(1, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_FIREWEAPON):
            {
                const CFireWeaponPacket* wire = static_cast<const CFireWeaponPacket*>(packet);
                FireWeaponInfo info;
                info.objectID = wire->m_ObjectID;
                info.targetPos = wire->m_TargetPos;
                info.hardpoints = wire->m_Hardpoints;
                client->SendCommonFireWeapon(1, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_SETTARGET):
            {
                const CSetTargetPacket* wire = static_cast<const CSetTargetPacket*>(packet);
                SetTargetInfo info;
                info.objectID = wire->m_ObjectID;
                info.subObjID = wire->m_SubObjID;
                info.targetObjectID = wire->m_TargetID;
                info.targetSubObjID = wire->m_TargetSubObjID;
                client->SendCommonSetTarget(1, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_CHATMSG):
            {
                const CChatMsgPacket* wire = static_cast<const CChatMsgPacket*>(packet);
                g_GameChatClient->SendCommonChatMsg(ChatID(1), ChatID(wire->m_SenderID), wire->m_DataSize,
                    wire->m_Data);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_ACTIVATEEQUIP):
            {
                const CActivateEquipPacket* wire = static_cast<const CActivateEquipPacket*>(packet);
                ActivateEquipInfo info;
                info.objectID = wire->m_ObjectID;
                info.equipID = wire->m_EquipID;
                info.activate = (wire->m_Active != 0);
                client->SendCommonActivateEquip(1, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_ACTIVATECRUISE):
            {
                const CActivateCruisePacket* wire = static_cast<const CActivateCruisePacket*>(packet);
                ActivateCruiseInfo info;
                info.objectID = wire->m_ObjectID;
                info.activate = (wire->m_Active != 0);
                info.disruptCruise = (wire->m_DisruptCruise != 0);
                client->SendCommonActivateCruise(1, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_GOTRADELANE):
            {
                const CGoTradeLanePacket* wire = static_cast<const CGoTradeLanePacket*>(packet);
                GoTradelaneInfo info;
                info.objectID = wire->m_ObjectID;
                info.tradelaneRing1 = wire->m_TradelaneRing1;
                info.tradelaneRing2 = wire->m_TradelaneRing2;
                info.midLane = (wire->m_MidLane != 0);
                client->SendCommonGoTradeLane(1, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_STOPTRADELANE):
            {
                const CStopTradeLanePacket* wire = static_cast<const CStopTradeLanePacket*>(packet);
                client->SendCommonStopTradeLane(1, wire->m_ShipID, wire->m_TradeLaneRing1, wire->m_TradeLaneRing2);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_SET_WEAPON_GROUP):
            {
                const CSetWeaponGroupPacket* wire = static_cast<const CSetWeaponGroupPacket*>(packet);
                client->SendCommonSetWeaponGroup(1, wire->m_Data, wire->m_DataSize);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_PLAYER_TRADE):
            {
                const CPlayerTradePacket* wire = static_cast<const CPlayerTradePacket*>(packet);
                switch (wire->m_Action)
                {
                    case PLAYER_TRADE_INITIATE_TRADE:
                        client->SendCommonPlayerTradeInitiateTrade(1, wire->m_TargetPlayer);
                        break;
                    case PLAYER_TRADE_TERMINATE_TRADE:
                        client->SendCommonPlayerTradeTerminateTrade(1, wire->m_Reason);
                        break;
                    case PLAYER_TRADE_SET_TRADE_MONEY:
                        client->SendCommonPlayerTradeSetTradeMoney(1, wire->m_TargetPlayer,
                            (unsigned long)wire->m_Money);
                        break;
                    case PLAYER_TRADE_ADD_TRADE_EQUIP:
                    {
                        EquipDesc equip;
                        equip.SetArchID(wire->m_EquipArchID);
                        equip.SetCount(wire->m_EquipCount);
                        equip.SetStatus(wire->m_EquipHealth);
                        equip.SetID(wire->m_EquipID);
                        client->SendCommonPlayerTradeAddTradeEquip(1, wire->m_TargetPlayer, equip);
                        break;
                    }
                    case PLAYER_TRADE_DEL_TRADE_EQUIP:
                    {
                        EquipDesc equip;
                        equip.SetArchID(wire->m_EquipArchID);
                        equip.SetCount(wire->m_EquipCount);
                        equip.SetID(wire->m_EquipID);
                        client->SendCommonPlayerTradeDelTradeEquip(1, wire->m_TargetPlayer, equip);
                        break;
                    }
                    case PLAYER_TRADE_REQUEST_TRADE:
                        client->SendCommonPlayerTradeRequestTrade(1, wire->m_TargetPlayer);
                        break;
                    case PLAYER_TRADE_ACCEPT_TRADE:
                        // The wire byte as the bool: the callee keeps one byte (rpclocal
                        // 06d8b963), so only values above 1 would differ.
                        client->SendCommonPlayerTradeAcceptTrade(1, wire->m_TargetPlayer, wire->m_Accepted != 0);
                        break;
                    case PLAYER_TRADE_STOP_TRADE_REQUEST:
                        client->SendCommonPlayerTradeStopTradeRequest(1, wire->m_TargetPlayer);
                        break;
                }
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_SET_VISITED_STATE):
            {
                const CSetVisitedStatePacket* wire = static_cast<const CSetVisitedStatePacket*>(packet);
                client->SendCommonSetVisitedState(1, wire->m_Data, wire->m_DataSize);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_JETTISONCARGO):
            {
                const CJettisonCargoPacket* wire = static_cast<const CJettisonCargoPacket*>(packet);
                JettisonCargoInfo info;
                info.objectID = wire->m_ObjectID;
                info.itemID = wire->m_ItemID;
                info.count = wire->m_Count;
                client->SendCommonJettisonCargo(1, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_ACTIVATETHRUSTERS):
            {
                const CActivateThrustersPacket* wire = static_cast<const CActivateThrustersPacket*>(packet);
                ActivateThrustersInfo info;
                info.objectID = wire->m_ObjectID;
                info.activate = (wire->m_Active != 0);
                client->SendCommonActivateThrusters(1, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_REQUEST_BEST_PATH):
            {
                const CRequestBestPathPacket* wire = static_cast<const CRequestBestPathPacket*>(packet);
                client->SendCommonRequestBestPath(1, wire->m_Data, wire->m_DataSize);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_REQUEST_GROUP_POSITIONS):
            {
                const CRequestGroupPositionsPacket* wire = static_cast<const CRequestGroupPositionsPacket*>(packet);
                client->SendCommonRequestGroupPositions(1, wire->m_Data, wire->m_DataSize);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_REQUEST_PLAYER_STATS):
            {
                const CRequestPlayerStatsPacket* wire = static_cast<const CRequestPlayerStatsPacket*>(packet);
                client->SendCommonRequestPlayerStats(1, wire->m_Data, wire->m_DataSize);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_SET_MISSION_LOG):
            {
                const CSetMissionLogPacket* wire = static_cast<const CSetMissionLogPacket*>(packet);
                client->SendCommonSetMissionLog(1, wire->m_Data, wire->m_DataSize);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_REQUEST_RANK_LEVEL):
            {
                const CRequestRankLevelPacket* wire = static_cast<const CRequestRankLevelPacket*>(packet);
                client->SendCommonRequestRankLevel(1, wire->m_Data, wire->m_DataSize);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_POP_UP_DIALOG):
            {
                const CPopUpDialogPacket* wire = static_cast<const CPopUpDialogPacket*>(packet);
                // FmtStr::unflatten (Common 0630e010) ignores the block size; a block that does
                // not hold the FmtStr it starts is dropped here (retail reads on past it).
                if (!RPCFlatFmtStrFits(wire->m_TitleData, wire->m_TitleSize) ||
                    !RPCFlatFmtStrFits(wire->m_TextData, wire->m_TextSize))
                    break;
                FmtStr textA;
                FmtStr textB;
                textA.Unflatten(wire->m_TitleData, wire->m_TitleSize);
                textB.Unflatten(wire->m_TextData, wire->m_TextSize);
                client->SendCommonPopUpDialog(1, textA, textB, wire->m_Buttons);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_SET_INTERFACE_STATE):
            {
                const CSetInterfaceStatePacket* wire = static_cast<const CSetInterfaceStatePacket*>(packet);
                client->SendCommonSetInterfaceState(1, wire->m_Data, wire->m_DataSize);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_TRACTOROBJECTS):
            {
                const CTractorObjectsPacket* wire = static_cast<const CTractorObjectsPacket*>(packet);
                TractorObjectsInfo info;
                info.objectID = wire->m_ObjectID;
                info.tractorEquipID = wire->m_TractorEquipID;
                info.targetIDs = wire->m_TargetIDs;
                client->SendCommonTractorObjects(1, info);
                break;
            }
        }
    }

    if (channel == PACKET_CHANNEL_SERVER)
    {
        RPCHandleServerPacket(clientID, packet, client);
    }
}

