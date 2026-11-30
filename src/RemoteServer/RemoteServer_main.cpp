// RemoteServer's connection object and exports: connects to the server through DALib's DirectPlay
// client, sends the queued packets (PushToServer), receives incoming data, and calls
// HandlePacket, which rebuilds the arguments of each channel-1 packet and calls the game's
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
// CollisionGroupDesc's complete definition (ch2 0x48, IClient::SendServerSetCollisionGroups).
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
    IClient* GGameClient = static_cast<IClient*>(&Client);
    IChatClient* GGameChatClient = static_cast<IChatClient*>(&Client);

    HMODULE GClientModule = nullptr;
    IClient* GLoadedClient = nullptr;
    IChatClient* GLoadedChatClient = nullptr;
    IClient* GStartupClient = nullptr;

    typedef IClient* (__cdecl* FGetClientInterface)();
    typedef IChatClient* (__cdecl* FGetChatClientInterface)();

    // FUN_06bd1000: the caller's SStartupInfo owns the client-module path.
    IClient* LoadClientModule(const char* ModulePath)
    {
        GClientModule = LoadLibraryA(ModulePath);
        if (GClientModule != nullptr) {
            FGetClientInterface ClientGetter = reinterpret_cast<FGetClientInterface>(GetProcAddress(GClientModule, "GetClientInterface"));
            GLoadedClient = ClientGetter();
            FGetChatClientInterface ChatGetter = reinterpret_cast<FGetChatClientInterface>(GetProcAddress(GClientModule, "GetChatClientInterface"));
            GLoadedChatClient = ChatGetter();
        }
        return GLoadedClient;
    }

    // FUN_06bd1050: release the matching module reference and clear both facades.
    void UnloadClientModule()
    {
        if (GClientModule != nullptr) {
            FreeLibrary(GClientModule);
            GClientModule = nullptr;
            GLoadedClient = nullptr;
            GLoadedChatClient = nullptr;
        }
    }
}

class FRemoteServerClient;

// Native derived vtables: 06c0b8d8 (IServer) and 06c0b8d0 (IChatServer). The internal member
// layout is the port's own; only the RPC wire is fixed.
struct FRemoteServerImpl final : IServerImpl
{
    bool Startup(const SStartupInfo& Info) override;
    void Shutdown() override;
    int Update() override;
    void PushToServer(CDAPacket* Packet) override;
    void Connect(const char* ServerName, unsigned short* Password) override;
    void DisConnect(unsigned int SessionId, EFLConnection Type) override;
    void SetActiveConnection(EFLConnection Connection) override;
    bool SwapConnections(EFLConnection ConnA, EFLConnection ConnB) override;

    FRemoteServerClient* Transport = nullptr;
    CRITICAL_SECTION CriticalSection;
    bool bConnected = false;
    EFLConnection ActiveConnection = static_cast<EFLConnection>(0);
};

extern "C" __declspec(dllexport) FRemoteServerImpl Server;
FRemoteServerImpl Server;

class FRemoteServerClient final : public CDPClient
{
public:
    void OnReceive(unsigned char* Data, unsigned long Size) override;
    void OnConnect(long Result) override;
    void OnDisconnect() override;
};

extern int RegisterChannel1Packets(FPacketSerializer* Serializer);
extern int RegisterChannel2Packets(FPacketSerializer* Serializer);
extern int RegisterChannel3Packets(FPacketSerializer* Serializer);

// LAB_06bd9930. This derived class is the real network object; the exported base keeps its
// no-op bodies.
bool FRemoteServerImpl::Startup(const SStartupInfo& Info)
{
    bool bResult = false;
    GStartupClient = LoadClientModule(Info.ModulePath);
    if (GStartupClient != nullptr) {
        bResult = GStartupClient->Startup(Info.MaxPlayers, Info.Port);
        Transport = new (std::nothrow) FRemoteServerClient;
        if (bResult) {
            // Each registration returns 0 on success, and the first failure skips the rest.
            // Retail stores true again when all three succeed (06bd99f3), where the result is
            // already true, and never clears it: a failed registration does not make Startup
            // fail.
            Serializer = RpcGetRemotePacketSerializer();
            if (Serializer != nullptr &&
                RegisterChannel3Packets(Serializer) == 0 &&
                RegisterChannel1Packets(Serializer) == 0 &&
                RegisterChannel2Packets(Serializer) == 0) {
                bResult = true;
            }
        }
    }
    // Retail sets the lock up on every path (06bd99fd), also when the client module is missing.
    InitializeCriticalSection(&CriticalSection);
    return bResult;
}

// FUN_06bd9a70: the client facade shuts down before its DirectPlay transport.
void FRemoteServerImpl::Shutdown()
{
    if (GStartupClient != nullptr) {
        GStartupClient->Shutdown();
    }
    if (Transport != nullptr) {
        delete Transport;
        Transport = nullptr;
    }
    if (Serializer != nullptr) {
        Serializer->Release();
    }
    DeleteCriticalSection(&CriticalSection);
    UnloadClientModule();
}

// FUN_06bd9c90.
int FRemoteServerImpl::Update()
{
    GiveServerRunPermission();
    Transport->DispatchMsgs(100);
    WaitForClientRunPermission();
    return 1;
}

// LAB_06bd9ac0 consumes the packet regardless of encode/send outcome.
void FRemoteServerImpl::PushToServer(CDAPacket* Packet)
{
    unsigned char Buffer[0x2800];
    unsigned char* BufferStart = Buffer;
    unsigned int Length;
    FPacketBase* TypedPacket = reinterpret_cast<FPacketBase*>(Packet);
    if (TypedPacket->Encode(&BufferStart, sizeof(Buffer), &Length) == 0) {
        Transport->Send(Buffer, Length);
    }
    TypedPacket->Release();
}

// LAB_06bd98a0 only accepts a nonnull DirectPlay buffer.
void FRemoteServerClient::OnReceive(unsigned char* Data, unsigned long Size)
{
    if (Data != nullptr) {
        extern void RpcDispatchMsgs(IServerImpl*, const unsigned char*, unsigned int);
        RpcDispatchMsgs(&Server, Data, Size);
    }
}

// LAB_06bd98c0.
void FRemoteServerClient::OnDisconnect()
{
    Server.bConnected = false;
    GStartupClient->DisconnectClient(0);
}

// LAB_06bd98e0 reports only failed DirectPlay connections to freelancer.exe.
void FRemoteServerClient::OnConnect(long Result)
{
    if (Result != 0) {
        typedef void (__cdecl* FHandleConnectError)(long);
        FHandleConnectError Handler = reinterpret_cast<FHandleConnectError>(GetProcAddress(GetModuleHandleA(nullptr), "HandleConnectError"));
        Handler(Result);
    }
}

// LAB_06bd9b30: the remote server's own slot always answers false.
bool FRemoteServerImpl::SwapConnections(EFLConnection ConnA, EFLConnection ConnB)
{
    return false;
}

// LAB_06bd9b40 uses a signed comparison against connection slot 2.
void FRemoteServerImpl::SetActiveConnection(EFLConnection Connection)
{
    if (static_cast<int>(Connection) < 2) {
        ActiveConnection = Connection;
    }
}

// LAB_06bd9c70 deliberately notifies the facade without closing CDPClient here.
void FRemoteServerImpl::DisConnect(unsigned int SessionId, EFLConnection Type)
{
    bConnected = false;
    GStartupClient->DisconnectClient(0);
}

// LAB_06bd9b50 skips the native seven-byte URL prefix and tries ports right to left.
void FRemoteServerImpl::Connect(const char* ServerName, unsigned short* Password)
{
    GUID ApplicationGuid = {0xa690f026, 0x26f0, 0x4e57, {0xac, 0xa0, 0xec, 0xf8, 0x68, 0xe4, 0x8d, 0x21}};
    Transport->SetGUID(ApplicationGuid);
    char* Copy = _strdup(ServerName);
    char* Host = Copy;
    char* Separator = std::strrchr(Copy, ':');
    if (Separator != nullptr) {
        char* Ports = Separator + 1;
        *Separator = '\0';
        Host += 7;
        char* Comma = std::strrchr(Ports, ',');
        wchar_t Address[1024];
        while (Comma != nullptr) {
            *Comma = '\0';
            unsigned short Port = static_cast<unsigned short>(MsvcrtAtoi(Comma + 1));
            _swprintf(Address, L"x-directplay:/hostname=%S;port=%d", Host, static_cast<unsigned int>(Port));
            Transport->AddConnectAttempt(Address, reinterpret_cast<wchar_t*>(Password));
            Comma = std::strrchr(Ports, ',');
        }
        unsigned short Port = static_cast<unsigned short>(MsvcrtAtoi(Ports));
        _swprintf(Address, L"x-directplay:/hostname=%S;port=%d", Host, static_cast<unsigned int>(Port));
        Transport->AddConnectAttempt(Address, reinterpret_cast<wchar_t*>(Password));
    }
    Transport->ProcessConnectAttempt();
    std::free(Copy);
}

extern "C" __declspec(dllexport) IServer* __cdecl GetServerInterface()
{
    return &Server;
}

extern "C" __declspec(dllexport) void* __cdecl GetChatServerInterface()
{
    return static_cast<IChatServer*>(&Server);
}

// Each network DLL emits the trivial abstract IClient special members, as retail.
IClient::IClient() {}
IClient::IClient(const IClient& Other) {}
IClient& IClient::operator=(const IClient& Other) { return *this; }

void HandlePacket(unsigned int ClientId, FPacketBase* Packet)
{
    IClient* Client = GGameClient;

    unsigned int Channel = Packet->GetChannel();
    unsigned int Opcode = Packet->GetOpcode();

    if (Channel == kPacketChannelCommon)
    {
        // COMMON payloads are reconstructed into real owning argument objects.
        switch (Opcode)
        {
            case FlPacketOpcode(FLPACKET_COMMON_UPDATEOBJECT):
            {
                const FRpcUpdateObjectPacket* Wire = static_cast<const FRpcUpdateObjectPacket*>(Packet);
                FCommonUpdateObjectInfo Info;
                Info.ObjectId = Wire->ObjectId;
                Info.Orientation = Wire->Orientation;
                Info.Position = Wire->Position;
                const float* TimeSource = &Wire->UpdateTime;
                const float* FieldSource = &Wire->Throttle;
                float TimeRounded;
                float FieldRounded;
                float* TimeDestination = &Info.Timestamp;
                float* FieldDestination = &Info.Throttle;
                // 06bd3b9a: retail keeps both intermediate float stores.
                __asm {
                    mov eax, TimeSource
                    fld dword ptr [eax]
                    fst dword ptr TimeRounded
                    mov eax, FieldSource
                    fld dword ptr [eax]
                    fst dword ptr FieldRounded
                    fxch st(1)
                    mov eax, TimeDestination
                    fstp dword ptr [eax]
                    mov eax, FieldDestination
                    fstp dword ptr [eax]
                }
                Info.State = Wire->State;
                Client->SendCommonUpdateObject(1, Info);
                break;
            }
            case FlPacketOpcode(FLPACKET_COMMON_FIREWEAPON):
            {
                const FRpcFireWeaponPacket* Wire = static_cast<const FRpcFireWeaponPacket*>(Packet);
                XFireWeaponInfo Info;
                Info.ObjectId = Wire->ObjectId;
                Info.TargetPos = Wire->TargetPos;
                Info.Hardpoints = Wire->Hardpoints;
                Client->SendCommonFireWeapon(1, Info);
                break;
            }
            case FlPacketOpcode(FLPACKET_COMMON_SETTARGET):
            {
                const FRpcSetTargetPacket* Wire = static_cast<const FRpcSetTargetPacket*>(Packet);
                XSetTarget Info;
                Info.ObjectId = Wire->ObjectId;
                Info.SubObjId = Wire->SubObjId;
                Info.TargetObjectId = Wire->TargetId;
                Info.TargetSubObjId = Wire->TargetSubObjId;
                Client->SendCommonSetTarget(1, Info);
                break;
            }
            case FlPacketOpcode(FLPACKET_COMMON_CHATMSG):
            {
                const FRpcChatMsgPacket* Wire = static_cast<const FRpcChatMsgPacket*>(Packet);
                GGameChatClient->SendCommonChatMsg(CHAT_ID(1u), CHAT_ID(Wire->SenderId), Wire->DataSize,
                    Wire->Data);
                break;
            }
            case FlPacketOpcode(FLPACKET_COMMON_ACTIVATEEQUIP):
            {
                const FRpcActivateEquipPacket* Wire = static_cast<const FRpcActivateEquipPacket*>(Packet);
                XActivateEquip Info;
                Info.ObjectId = Wire->ObjectId;
                Info.EquipId = Wire->EquipId;
                Info.bActivate = (Wire->bActive != 0);
                Client->SendCommonActivateEquip(1, Info);
                break;
            }
            case FlPacketOpcode(FLPACKET_COMMON_ACTIVATECRUISE):
            {
                const FRpcActivateCruisePacket* Wire = static_cast<const FRpcActivateCruisePacket*>(Packet);
                XActivateCruise Info;
                Info.ObjectId = Wire->ObjectId;
                Info.bActivate = (Wire->bActive != 0);
                Info.bDisruptCruise = (Wire->bDisruptCruise != 0);
                Client->SendCommonActivateCruise(1, Info);
                break;
            }
            case FlPacketOpcode(FLPACKET_COMMON_GOTRADELANE):
            {
                const FRpcGoTradeLanePacket* Wire = static_cast<const FRpcGoTradeLanePacket*>(Packet);
                XGoTradelane Info;
                Info.ObjectId = Wire->ObjectId;
                Info.TradelaneRing1 = Wire->TradelaneRing1;
                Info.TradelaneRing2 = Wire->TradelaneRing2;
                Info.bMidLane = (Wire->bMidLane != 0);
                Client->SendCommonGoTradeLane(1, Info);
                break;
            }
            case FlPacketOpcode(FLPACKET_COMMON_STOPTRADELANE):
            {
                const FRpcStopTradeLanePacket* Wire = static_cast<const FRpcStopTradeLanePacket*>(Packet);
                Client->SendCommonStopTradeLane(1, Wire->ShipId, Wire->TradeLaneRing1, Wire->TradeLaneRing2);
                break;
            }
            case FlPacketOpcode(FLPACKET_COMMON_SET_WEAPON_GROUP):
            {
                const FRpcSetWeaponGroupPacket* Wire = static_cast<const FRpcSetWeaponGroupPacket*>(Packet);
                Client->SendCommonSetWeaponGroup(1, Wire->Data, Wire->DataSize);
                break;
            }
            case FlPacketOpcode(FLPACKET_COMMON_PLAYER_TRADE):
            {
                const FRpcPlayerTradePacket* Wire = static_cast<const FRpcPlayerTradePacket*>(Packet);
                switch (Wire->Action)
                {
                    case kPlayerTradeInitiateTrade:
                        Client->SendCommonPlayerTradeInitiateTrade(1, Wire->TargetPlayer);
                        break;
                    case kPlayerTradeTerminateTrade:
                        Client->SendCommonPlayerTradeTerminateTrade(1, Wire->Reason);
                        break;
                    case kPlayerTradeSetTradeMoney:
                        Client->SendCommonPlayerTradeSetTradeMoney(1, Wire->TargetPlayer,
                            static_cast<unsigned long>(Wire->Money));
                        break;
                    case kPlayerTradeAddTradeEquip:
                    {
                        EquipDesc Equip;
                        Equip.set_arch_id(Wire->EquipArchId);
                        Equip.set_count(Wire->EquipCount);
                        Equip.set_status(Wire->EquipHealth);
                        Equip.set_id(Wire->EquipId);
                        Client->SendCommonPlayerTradeAddTradeEquip(1, Wire->TargetPlayer, Equip);
                        break;
                    }
                    case kPlayerTradeDelTradeEquip:
                    {
                        EquipDesc Equip;
                        Equip.set_arch_id(Wire->EquipArchId);
                        Equip.set_count(Wire->EquipCount);
                        Equip.set_id(Wire->EquipId);
                        Client->SendCommonPlayerTradeDelTradeEquip(1, Wire->TargetPlayer, Equip);
                        break;
                    }
                    case kPlayerTradeRequestTrade:
                        Client->SendCommonPlayerTradeRequestTrade(1, Wire->TargetPlayer);
                        break;
                    case kPlayerTradeAcceptTrade:
                        // The wire byte as the bool: the callee keeps one byte (rpclocal
                        // 06d8b963), so only values above 1 would differ.
                        Client->SendCommonPlayerTradeAcceptTrade(1, Wire->TargetPlayer, Wire->bAccepted != 0);
                        break;
                    case kPlayerTradeStopTradeRequest:
                        Client->SendCommonPlayerTradeStopTradeRequest(1, Wire->TargetPlayer);
                        break;
                }
                break;
            }
            case FlPacketOpcode(FLPACKET_COMMON_SET_VISITED_STATE):
            {
                const FRpcSetVisitedStatePacket* Wire = static_cast<const FRpcSetVisitedStatePacket*>(Packet);
                Client->SendCommonSetVisitedState(1, Wire->Data, Wire->DataSize);
                break;
            }
            case FlPacketOpcode(FLPACKET_COMMON_JETTISONCARGO):
            {
                const FRpcJettisonCargoPacket* Wire = static_cast<const FRpcJettisonCargoPacket*>(Packet);
                XJettisonCargo Info;
                Info.ObjectId = Wire->ObjectId;
                Info.ItemId = Wire->ItemId;
                Info.Count = Wire->Count;
                Client->SendCommonJettisonCargo(1, Info);
                break;
            }
            case FlPacketOpcode(FLPACKET_COMMON_ACTIVATETHRUSTERS):
            {
                const FRpcActivateThrustersPacket* Wire = static_cast<const FRpcActivateThrustersPacket*>(Packet);
                XActivateThrusters Info;
                Info.ObjectId = Wire->ObjectId;
                Info.bActivate = (Wire->bActive != 0);
                Client->SendCommonActivateThrusters(1, Info);
                break;
            }
            case FlPacketOpcode(FLPACKET_COMMON_REQUEST_BEST_PATH):
            {
                const FRpcRequestBestPathPacket* Wire = static_cast<const FRpcRequestBestPathPacket*>(Packet);
                Client->SendCommonRequestBestPath(1, Wire->Data, Wire->DataSize);
                break;
            }
            case FlPacketOpcode(FLPACKET_COMMON_REQUEST_GROUP_POSITIONS):
            {
                const FRpcRequestGroupPositionsPacket* Wire = static_cast<const FRpcRequestGroupPositionsPacket*>(Packet);
                Client->SendCommonRequestGroupPositions(1, Wire->Data, Wire->DataSize);
                break;
            }
            case FlPacketOpcode(FLPACKET_COMMON_REQUEST_PLAYER_STATS):
            {
                const FRpcRequestPlayerStatsPacket* Wire = static_cast<const FRpcRequestPlayerStatsPacket*>(Packet);
                Client->SendCommonRequestPlayerStats(1, Wire->Data, Wire->DataSize);
                break;
            }
            case FlPacketOpcode(FLPACKET_COMMON_SET_MISSION_LOG):
            {
                const FRpcSetMissionLogPacket* Wire = static_cast<const FRpcSetMissionLogPacket*>(Packet);
                Client->SendCommonSetMissionLog(1, Wire->Data, Wire->DataSize);
                break;
            }
            case FlPacketOpcode(FLPACKET_COMMON_REQUEST_RANK_LEVEL):
            {
                const FRpcRequestRankLevelPacket* Wire = static_cast<const FRpcRequestRankLevelPacket*>(Packet);
                Client->SendCommonRequestRankLevel(1, Wire->Data, Wire->DataSize);
                break;
            }
            case FlPacketOpcode(FLPACKET_COMMON_POP_UP_DIALOG):
            {
                const FRpcPopUpDialogPacket* Wire = static_cast<const FRpcPopUpDialogPacket*>(Packet);
                // FmtStr::unflatten (Common 0630e010) ignores the block size; a block that does
                // not hold the FmtStr it starts is dropped here (retail reads on past it).
                if (!RpcFlatFmtStrFits(Wire->DataA, Wire->SizeA) ||
                    !RpcFlatFmtStrFits(Wire->DataB, Wire->SizeB))
                    break;
                FmtStr TextA;
                FmtStr TextB;
                TextA.unflatten(Wire->DataA, Wire->SizeA);
                TextB.unflatten(Wire->DataB, Wire->SizeB);
                Client->SendCommonPopUpDialog(1, TextA, TextB, Wire->Buttons);
                break;
            }
            case FlPacketOpcode(FLPACKET_COMMON_SET_INTERFACE_STATE):
            {
                const FRpcSetInterfaceStatePacket* Wire = static_cast<const FRpcSetInterfaceStatePacket*>(Packet);
                Client->SendCommonSetInterfaceState(1, Wire->Data, Wire->DataSize);
                break;
            }
            case FlPacketOpcode(FLPACKET_COMMON_TRACTOROBJECTS):
            {
                const FRpcTractorObjectsPacket* Wire = static_cast<const FRpcTractorObjectsPacket*>(Packet);
                XTractorObjects Info;
                Info.ObjectId = Wire->ObjectId;
                Info.TractorEquipId = Wire->TractorEquipId;
                Info.TargetIds = Wire->TargetIds;
                Client->SendCommonTractorObjects(1, Info);
                break;
            }
        }
    }

    if (Channel == kPacketChannelServer)
    {
        RpcReceiveServerChannel(ClientId, Packet, Client);
    }
}

