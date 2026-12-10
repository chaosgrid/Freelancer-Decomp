// IServerImpl, the half of rpclocal.dll that freelancer.exe calls: each of its serializing slots
// builds a packet and hands it to PushToServer, and Update() drains the server-bound queue into
// Server.dll. Startup, Shutdown, ElapseTime, Connect and DisConnect call Server.dll directly.
//
// Retail: rpclocal.dll, RPCLocal\RPCServer.cpp, class IServerImpl.

#include "Server/Pub.h"
#include "Transport.h"
#include "Payloads.h"       // g_RealServer / g_RealChatServer, read by RPCDispatchToServer
#include "PacketClasses.h" // the channel-1 classes the IServer-direction marshallers fill
#include "RPC/IClient.h"
#include "RPC/IServerImpl.h"
#include "Common/CmnMisc.h"
#include "Port/BitCast.h"
#include <windows.h>
#include <cstring>
#include <cstdio>
#include <new>

// Retail rpclocal is a bidirectional RPC proxy: freelancer.exe asks it for IServer,
// Server.dll asks it for IClient, and every call in either direction becomes a CDAPacket on
// one of three channels. The transport is in Transport.{h,cpp}, the 162 packet types in
// PacketRegistry.cpp, the exported 126-slot IClient in LocalClientProxy.cpp and
// HandlePacket below.
//
// All 81 serializing IServerImpl methods (those that allocate a packet) build a packet and
// hand it to PushToServer; the pump in Update() drains the server-bound queue into Server.dll
// through RPCDispatchToServer. Startup, Shutdown, ElapseTime, Connect and DisConnect call
// Server.dll directly, as in retail (ElapseTime forwards straight to the real IServer).

// Helpers local to this file.
namespace
{
    // ============================================================================
    // Global state
    // ============================================================================
    HMODULE g_ServerDll = nullptr;
    IServer* g_ServerInterface = nullptr;
    void* g_ChatServerInterface = nullptr;
    // IServerImpl's own copy of the CDAConnection pointer, written only by
    // Connect and cleared only by Shutdown; read by Update and PushToServer. See
    // Transport.h for the other two copies.
    RPCConnection* g_ServerConnection = nullptr;

    // Our own HMODULE, captured in DllMain(DLL_PROCESS_ATTACH).
    // IServerImpl::Startup needs it for GetModuleFileNameA.
    HMODULE g_SelfModule = nullptr;

    // CDAPacket queueing lives in Transport.cpp: retail's CDAConnection queues packet
    // pointers (std::deque<CDAPacket*>) and never copies packet bytes.

    // ============================================================================
    // The IServer-direction marshallers.
    //
    // Channel 3 is client -> server only, so its codec table (g_ClientPacketCodecs) is used as-is.
    // Channel 1 is bidirectional and its codecs come from the IClient senders; the types whose
    // IServerImpl senders write a different payload get a marshaller here. The rest share the
    // codec (e.g. ACTIVATEEQUIP, GOTRADELANE, SETTARGET).
    // ============================================================================

    // Packet-owned blocks come from RPCCopyBlock (Payloads.h). Where retail tests the source
    // or the length first (CHATMSG), the caller carries that test.

    // The argument arrays carry raw dwords, as retail's stack frame does, so a float argument
    // travels as its bit pattern (BitCast).

    // ---------------------------------------------------------------------------
    // ch1 0x01 FLPACKET_COMMON_UPDATEOBJECT -- sender IServerImpl::SPObjUpdate.
    //
    // The IClient sender reads a struct with two float fields; this one reads SPObjUpdateInfo,
    // whose fields copy across by name: State (a byte), ObjectID, Position, Orientation, the
    // double Timestamp narrowed to float (FLD/FSTP), and ThrottleBits as a raw dword.
    // ---------------------------------------------------------------------------
    bool MarshalServerBoundObjUpdate(CCommonUpdateObjectPacket& packet,
                                       const unsigned int* args, unsigned int argCount) {
        // The argument is dereferenced untested.
        const SPObjUpdateInfo* info = reinterpret_cast<const SPObjUpdateInfo*>(args[1]);
        PayloadCommonUpdateObject wire;
        wire.State = info->State;
        wire.Pad_0x01[0] = 0;
        wire.Pad_0x01[1] = 0;
        wire.Pad_0x01[2] = 0;
        wire.ObjectID = info->ObjectID;
        wire.Position = info->Position;
        wire.Orientation = info->Orientation;
        wire.Timestamp = (float)info->Timestamp;
        wire.Throttle = 0.0f;
        RPCPayloadWrite(packet.Wire, wire);
        // Throttle is a plain dword copy in retail; the wire field is typed float only
        // because the other direction's receiver reads it with FLD.
        const unsigned int throttleBits = info->ThrottleBits;
        std::memcpy(&packet.Wire.Throttle, &throttleBits, sizeof(throttleBits));
        return true;
    }

    // ---------------------------------------------------------------------------
    // ch1 0x05 FLPACKET_COMMON_CHATMSG -- sender IServerImpl::SubmitChat.
    //
    // Called on the IChatServer sub-object, so retail reaches the packet factory and
    // PushToServer through an adjusted this.
    //
    //   argument 2, the length (a byte count)      -> Size
    //   argument 3, the body, copied into a block  -> Buffer
    //     (both zero when either pointer or length is zero)
    //   argument 4, the target id                  -> TargetID
    // Retail never writes SenderID; here it is zero. Arguments 1 (sender id) and 5 are not
    // serialized; the receiver rebuilds them from the session id and -1.
    // args: { sender, length, body, target, system }.
    // ---------------------------------------------------------------------------
    bool MarshalServerBoundChatMsg(CCommonChatMsgPacket& packet, const unsigned int* args,
                                     unsigned int argCount) {
        PayloadCommonChatMsg wire;
        wire.TargetID = args[3];
        wire.SenderID = 0;
        wire.Size = 0;
        wire.Buffer = nullptr;
        if (args[2] != 0 && args[1] != 0) {
            wire.Size = args[1];
            wire.Buffer = RPCCopyBlock(reinterpret_cast<const void*>(args[2]), args[1]);
        }
        return RPCPayloadWrite(packet.Wire, wire);
    }

    // ---------------------------------------------------------------------------
    // The buffer family in the IServer direction differs from the IClient direction (which
    // stores the caller's raw pair, docs/re/packet_format_quirks.md): the IServerImpl senders
    // for 0x13, 0x16, 0x18, 0x17, 0x19, 0x1c and 0x1a copy the bytes into a packet-owned block
    // (Buffer), store the length (Size) and set the owns flag (OwnsBuffer = 1); retail
    // allocates only when the slot is still empty. SET_WEAPON_GROUP stores the raw pair
    // without the flag, so the shared MarshalSetWeaponGroup is correct for it.
    // ---------------------------------------------------------------------------
    template<typename PacketType>
    bool MarshalServerBoundBufferCopy(PacketType& packet, const unsigned int* args,
                                        unsigned int argCount) {
        PayloadCommonBuffer wire;
        wire.Buffer = RPCCopyBlock(reinterpret_cast<const void*>(args[1]), args[2]);
        wire.Size = args[2];
        wire.OwnsBuffer = 1;
        wire.Pad_0x09[0] = 0;
        wire.Pad_0x09[1] = 0;
        wire.Pad_0x09[2] = 0;
        return RPCPayloadWrite(packet.Wire, wire);
    }

    // IServerImpl::StopTradelane writes ship, entrance and exit; IClient's mirror only writes
    // the ship id.
    bool MarshalServerBoundStopTradelane(CCommonStopTradeLanePacket& packet,
                                           const unsigned int* args, unsigned int argCount) {
        PayloadCommonStopTradelane wire;
        wire.ShipID = args[1];
        wire.TradelaneRing1 = args[2];
        wire.TradelaneRing2 = args[3];
        return RPCPayloadWrite(packet.Wire, wire);
    }

    // ---------------------------------------------------------------------------
    // ch1 0x1b FLPACKET_COMMON_POP_UP_DIALOG -- sender IServerImpl::PopUpDialog.
    //
    // Unlike its IClient counterpart, it stores only its second argument, in Buttons; the
    // FmtStr blocks belong to the other direction, so they stay zero.
    // ---------------------------------------------------------------------------
    bool MarshalServerBoundPopUpDialog(CCommonPopUpDialogPacket& packet,
                                         const unsigned int* args, unsigned int argCount) {
        packet.Wire.Buttons = args[1];
        return true;
    }

    // ============================================================================
    // IServerImpl -- the retail IServer, IServerImpl's own PushToServer, plus IChatServer.
    //
    // Every serializing method allocates a CDAPacket through m_PacketFactory (untested; a
    // refused allocation is dropped silently), writes the payload and pushes it through the
    // virtual PushToServer, e.g. IServerImpl::BaseEnter.
    //
    // Nothing is sent back: every serializing export returns void; only the non-RPC exports
    // Startup, Update, SwapConnections, GetServerID and GetServerSig return a value.
    //
    // The session id is never on the wire, with one retail exception: StopTradeRequest puts
    // its single argument in the target-id field of its siblings (reproduced by the receiver,
    // PayloadChannel3.cpp, PLAYER_TRADE_STOP_TRADE_REQUEST).
    // ============================================================================
    // -----------------------------------------------------------------------
    // Allocate, marshal, push. marshalOverride is the IServer-direction marshaller where one
    // is needed; nullptr takes the codec table's (all of channel 3, most of channel 1). Every
    // (channel, opcode) an IServerImpl slot allocates has a marshal, so the codec lookups are
    // not null-tested. The marshal-refused branch is the RPCMarshalFn contract (unreachable
    // given the Payloads.h static_asserts).
    // -----------------------------------------------------------------------
    void RPCSendToServer(IServerImpl* self, unsigned int channel, unsigned int opcode,
                         const unsigned int* args, unsigned int argCount, RPCMarshalFn marshalOverride) {
        RPCMarshalFn marshal = marshalOverride;
        if (marshal == nullptr) {
            if (channel == PACKET_CHANNEL_CLIENT) {
                marshal = RPCFindServerBoundCodec(PACKET_CHANNEL_CLIENT, opcode)->Marshal;
            } else {
                marshal = RPCFindPayloadCodec(channel, opcode)->Marshal;
            }
        }

        // this->m_PacketFactory, untested.
        CDAPacket* packet = nullptr;
        if (self->GetPacketFactory()->Allocate(channel, opcode, &packet) != 0) {
            return;
        }

        if (!marshal(packet, args, argCount)) {
            packet->Release();
            return;
        }

        // Always through the virtual call.
        self->PushToServer(packet);
    }

    // The common case: the codec table knows this type.
    void RPCSendToServer(IServerImpl* self, unsigned int channel, unsigned int opcode,
                         const unsigned int* args, unsigned int argCount) {
        RPCSendToServer(self, channel, opcode, args, argCount, nullptr);
    }

    // FLPACKET_COMMON_PLAYER_TRADE: eight messages under one opcode, told apart by the
    // sub-type bitmask that opens the payload. MarshalPlayerTrade takes { subType, a1, a2 }; on this side a1 is often
    // zero, because the IServerImpl senders write fewer fields than their IClient twins.
    void RPCSendTradeToServer(IServerImpl* self, unsigned int subType, unsigned int a1, unsigned int a2) {
        const unsigned int args[3] = { subType, a1, a2 };
        RPCSendToServer(self, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_PLAYER_TRADE), args, 3, nullptr);
    }
} // namespace

// === Combat and ship control (channel 1) ===
// Retail: 0x06d8ddd0
void IServerImpl::FireWeapon(unsigned int playerID, const FireWeaponInfo& info) {
    const unsigned int args[2] = { playerID, reinterpret_cast<unsigned int>(&info) };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_FIREWEAPON), args, 2);
}
// Retail: 0x06d8e6c0
void IServerImpl::ActivateEquip(unsigned int playerID, const ActivateEquipInfo& info) {
    const unsigned int args[2] = { playerID, reinterpret_cast<unsigned int>(&info) };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_ACTIVATEEQUIP), args, 2);
}
// Retail: 0x06d8e7c0
void IServerImpl::ActivateCruise(unsigned int playerID, const ActivateCruiseInfo& info) {
    const unsigned int args[2] = { playerID, reinterpret_cast<unsigned int>(&info) };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_ACTIVATECRUISE), args, 2);
}
// Retail: 0x06d8e810
void IServerImpl::ActivateThrusters(unsigned int playerID, const ActivateThrustersInfo& info) {
    const unsigned int args[2] = { playerID, reinterpret_cast<unsigned int>(&info) };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_ACTIVATETHRUSTERS), args, 2);
}
// Retail: 0x06d8ea30
void IServerImpl::SetTarget(unsigned int playerID, const SetTargetInfo& info) {
    const unsigned int args[2] = { playerID, reinterpret_cast<unsigned int>(&info) };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SETTARGET), args, 2);
}
// Retail: 0x06d8e860
void IServerImpl::TractorObjects(unsigned int playerID, const TractorObjectsInfo& info) {
    const unsigned int args[2] = { playerID, reinterpret_cast<unsigned int>(&info) };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_TRACTOROBJECTS), args, 2);
}
// Retail: 0x06d8e710
void IServerImpl::GoTradelane(unsigned int playerID, const GoTradelaneInfo& info) {
    const unsigned int args[2] = { playerID, reinterpret_cast<unsigned int>(&info) };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_GOTRADELANE), args, 2);
}
// Retail: 0x06d8e770
void IServerImpl::StopTradelane(unsigned int sessionID, unsigned int shipID, unsigned int entranceRingID, unsigned int exitRingID) {
    // Serializes the three arguments after the session id.
    const unsigned int args[4] = { sessionID, shipID, entranceRingID, exitRingID };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_STOPTRADELANE), args, 4, RPCMarshalAs<MarshalServerBoundStopTradelane>);
}
// Retail: 0x06d8ea90
void IServerImpl::JettisonCargo(unsigned int playerID, const JettisonCargoInfo& info) {
    const unsigned int args[2] = { playerID, reinterpret_cast<unsigned int>(&info) };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_JETTISONCARGO), args, 2);
}

// === Core lifecycle (NOT serialized -- direct Server.dll calls) ===
// Retail: 0x06d8f1e0
bool IServerImpl::Startup(const StartupInfo& info) {
    // strncpy into the 0x104-byte g_CallerModulePath with n = the whole buffer, so a path of
    // 260+ characters leaves it unterminated, as in retail. The client proxy's startup
    // LoadLibraryA's this path to reach the real client.
    strncpy(g_CallerModulePath, info.ModulePath, 0x104);

    typedef IServer* (*GetServerInterfaceFn)();
    typedef void* (*GetChatServerInterfaceFn)();

    g_ServerDll = LoadLibraryA("server.dll");
    if (g_ServerDll != nullptr) {
        // Neither GetProcAddress result is tested.
        GetServerInterfaceFn getServer =
            (GetServerInterfaceFn)GetProcAddress(g_ServerDll, "GetServerInterface");
        g_ServerInterface = getServer();
        GetChatServerInterfaceFn getChat =
            (GetChatServerInterfaceFn)GetProcAddress(g_ServerDll, "GetChatServerInterface");
        g_ChatServerInterface = getChat();
    } else {
        // Through DACOM's FDUMP.
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Connect - failed to LoadLibrary(%s)\n",
              "E:\\FL\\Scratch\\Source\\RPCLocal\\RPCServer.cpp", 0x3e, "server.dll");
    }

    // Nothing is freed or cleared on this path.
    if (g_ServerInterface == nullptr) {
        return false;
    }

    // A stack copy of the StartupInfo whose ModulePath is replaced with rpclocal.dll's own
    // path: Server.dll is told rpclocal is the loading module; INIPath passes through.
    StartupInfo forwarded = info;
    GetModuleFileNameA(g_SelfModule, forwarded.ModulePath, 0x104);

    // A refusal is returned as is: the library stays loaded and both interface pointers
    // stay set.
    const bool started = g_ServerInterface->Startup(forwarded);
    if (!started) {
        return false;
    }

    // The copies RPCDispatchToServer reads.
    g_RealServer = g_ServerInterface;
    g_RealChatServer = static_cast<IChatServer*>(g_ChatServerInterface);

    // The packet factory singleton, stored whatever it is. Server.dll's Startup has usually
    // created it already through the client proxy's startup, which registers channels 2
    // and 1.
    m_PacketFactory = RPCGetPacketFactory();
    // Channel 3, then channel 1. Every path returns true.
    if (m_PacketFactory != nullptr && RPCRegisterClientPackets(m_PacketFactory) == 0) {
        RPCRegisterCommonPackets(m_PacketFactory);
    }
    return true;
}

// The whole body is guarded by the connection: with none, Shutdown does nothing (no
// Server.dll call, no FreeLibrary, no packet factory release). Otherwise: the real
// IServer::Shutdown, FreeLibrary (clearing the HMODULE and chat server), g_ServerInterface = 0,
// destroy and free the connection, release the packet factory, clear the connected byte.
//
// Retail quirk, reproduced: the packet factory's use count is 1 and never raised, so the
// release destroys it while the IClient proxy and another module-level pointer still hold
// it. Retail also leaves g_RealServer / g_RealChatServer set and does not call the client
// proxy's shutdown here (Server.dll's own Shutdown does).
// Retail: 0x06d8f300
void IServerImpl::Shutdown() {
    if (g_ServerConnection == nullptr) {
        return;
    }

    g_ServerInterface->Shutdown();

    if (g_ServerDll != nullptr) {
        FreeLibrary(g_ServerDll);
        g_ServerDll = nullptr;
        g_ChatServerInterface = nullptr;
    }

    g_ServerInterface = nullptr;

    // Only this copy is cleared; g_RPCConnection and the IClient proxy's copy keep the freed
    // pointer, as in retail (see Transport.h). Retail tests the pointer again here; on this
    // path it is never null.
    if (g_ServerConnection != nullptr) {
        delete g_ServerConnection;
    }
    g_ServerConnection = nullptr;

    m_PacketFactory->Release();

    g_RPCConnected = false;
}

// COMMON.DLL GiveServerRunPermission, drain the client-bound read queue through HandlePacket
// (which releases each packet), COMMON.DLL WaitForClientRunPermission, then the client pump
// RPCClientPump; returns 1.
//
// g_ServerConnection is read untested, as in retail: Update before Connect faults.
// freelancer.exe connects in the synchronous sequence after Startup (RunConnectFlow ->
// RunPostConnectGate -> InvokeServerBeginLogin) before the frame tick reaches Update. The
// pointer is re-read for every pop.
// Retail: 0x06d8f400
int IServerImpl::Update() {
    GiveServerRunPermission();

    CDAPacket* packet = g_ServerConnection->PopClientBound();
    while (packet != nullptr) {
        HandlePacket(packet);   // releases the packet
        packet = g_ServerConnection->PopClientBound();
    }

    WaitForClientRunPermission();

    // The client-side pump.
    RPCClientPump();
    return 1;
}

// Forwards straight to the real IServer, no test.
// Retail: 0x06d8f370
void IServerImpl::ElapseTime(float dt) {
    g_ServerInterface->ElapseTime(dt);
}

// === Connection swap ===
// Retail has a single empty function shared by three exported names: OnConnect,
// GetServerStats (non-virtual) and SetActiveConnection.
// Retail: 0x06d8eae0
void IServerImpl::SetActiveConnection(FLConnection conn) {
}
// Always true, never forwarded.
// Retail: 0x06d8f3f0
bool IServerImpl::SwapConnections(FLConnection connA, FLConnection connB) {
    return true;
}

// === Connections ===
// Retail: 0x06d8f390
void IServerImpl::Connect(const char* serverName, unsigned short* password) {
    // An existing connection is reused, not restarted, and the connected byte left as it
    // was. Otherwise create (RPCCreateConnection) and Start; only START_OK sets the
    // connected byte. Always forwarded to the real IServer.
    if (g_ServerConnection == nullptr) {
        g_ServerConnection = RPCCreateConnection();
        if (g_ServerConnection != nullptr) {
            if (g_ServerConnection->Start(RPCConnection::MODE_SINGLE_BUFFERED) ==
                RPCConnection::START_OK) {
                g_RPCConnected = true;
            }
        }
    }
    g_ServerInterface->Connect(serverName, password);
}
// Forward, then clear the connected byte. No test.
// Retail: 0x06d8f3d0
void IServerImpl::DisConnect(unsigned int sessionID, FLConnection type) {
    g_ServerInterface->DisConnect(sessionID, type);
    g_RPCConnected = false;
}
// The same shared empty function as SetActiveConnection. A no-op.
// Retail: 0x06d8eae0
void IServerImpl::OnConnect(unsigned int /*sessionID*/) {
}
// The same shared empty function (export ordinal 38, public NON-virtual): the
// out-parameter is never written.
// Retail: 0x06d8eae0
void IServerImpl::GetServerStats(ServerStats& /*stats*/) {
}

// === Authentication and character ===
// Retail: 0x06d8cc70
void IServerImpl::Login(const LoginInfo& info, unsigned int sessionID) {
    const unsigned int args[2] = { reinterpret_cast<unsigned int>(&info), sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_LOGIN), args, 2);
}
// Retail: 0x06d8cd00
void IServerImpl::CharacterInfoReq(unsigned int sessionID, bool sendEmpty) {
    // An empty payload -- the flag is not serialized.
    const unsigned int args[2] = { sessionID, sendEmpty ? 1u : 0u };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQUESTCHARINFO), args, 2);
}
// Retail: 0x06d8cd60
void IServerImpl::CharacterSelect(const CharacterID& charID, unsigned int sessionID) {
    // Serializes the CharacterID string.
    const unsigned int args[2] = { reinterpret_cast<unsigned int>(&charID), sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_SELECTCHARACTER), args, 2);
}
// Retail: 0x06d8cdc0
void IServerImpl::NewCharacterInfoReq(unsigned int sessionID) {
    // An empty payload.
    const unsigned int args[1] = { sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQUESTNEWCHARINFO), args, 1);
}
// Retail: 0x06d8cdf0
void IServerImpl::CreateNewCharacter(const CreateCharacterInfo& info, unsigned int sessionID) {
    // A wcsncpy of info.Name plus the four dwords that follow it.
    const unsigned int args[2] = { reinterpret_cast<unsigned int>(&info), sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_CREATENEWCHAR), args, 2);
}
// Retail: 0x06d8ce90
void IServerImpl::DestroyCharacter(const CharacterID& charID, unsigned int sessionID) {
    const unsigned int args[2] = { reinterpret_cast<unsigned int>(&charID), sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_DESTROYCHAR), args, 2);
}
// Retail: 0x06d8cd30
void IServerImpl::CharacterSkipAutosave(unsigned int sessionID) {
    // An empty payload.
    const unsigned int args[1] = { sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_SKIP_AUTOSAVE), args, 1);
}

// === Ship and equipment requests ===
// Retail: 0x06d8ced0
void IServerImpl::ReqShipArch(unsigned int archID, unsigned int sessionID) {
    // Serializes archID only.
    const unsigned int args[2] = { archID, sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQSHIPARCH), args, 2);
}
// Retail: 0x06d8cf10
void IServerImpl::ReqHullStatus(float hullStatus, unsigned int sessionID) {
    // One dword -- a float, read back with FLD.
    const unsigned int args[2] = { BitCast<unsigned int>(hullStatus), sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQHULLSTATUS), args, 2);
}
// Retail: 0x06d8cf50
void IServerImpl::ReqCollisionGroups(const std::list<CollisionGroupDesc>& groups, unsigned int sessionID) {
    // CRPCCollisionGroupPacket::AssignGroups deep-copies the list node by node.
    const unsigned int args[2] = { reinterpret_cast<unsigned int>(&groups), sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQCOLLISIONGROUPS), args, 2);
}
// Retail: 0x06d8cf90
void IServerImpl::ReqEquipment(const EquipDescList& equipment, unsigned int sessionID) {
    // Walks the list and builds one wire record per element.
    const unsigned int args[2] = { reinterpret_cast<unsigned int>(&equipment), sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQEQUIPMENT), args, 2);
}
// Retail: 0x06d8d0e0
void IServerImpl::ReqCargo(const EquipDescList& cargo, unsigned int sessionID) {
    const unsigned int args[2] = { reinterpret_cast<unsigned int>(&cargo), sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQCARGO), args, 2);
}
// Retail: 0x06d8d230
void IServerImpl::ReqAddItem(unsigned int archID, const char* hardpoint, int count, float health,
                unsigned char mounted, unsigned int sessionID) {
    const unsigned int args[6] = {
        archID, reinterpret_cast<unsigned int>(hardpoint), (unsigned int)count,
        BitCast<unsigned int>(health), (unsigned int)mounted, sessionID
    };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQADDITEM), args, 6);
}
// Retail: 0x06d8d2b0
void IServerImpl::ReqRemoveItem(unsigned short equipID, int count, unsigned int sessionID) {
    const unsigned int args[3] = { (unsigned int)equipID, (unsigned int)count, sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQREMOVEITEM), args, 3);
}
// Retail: 0x06d8d300
void IServerImpl::ReqModifyItem(unsigned short equipID, const char* hardpoint, int count, float health,
                   unsigned char mounted, unsigned int sessionID) {
    const unsigned int args[6] = {
        (unsigned int)equipID, reinterpret_cast<unsigned int>(hardpoint), (unsigned int)count,
        BitCast<unsigned int>(health), (unsigned int)mounted, sessionID
    };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQMODIFYITEM), args, 6);
}

// === Cash (int, not float) ===
// Retail: 0x06d8d380
void IServerImpl::ReqSetCash(int cash, unsigned int sessionID) {
    const unsigned int args[2] = { (unsigned int)cash, sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQSETCASH), args, 2);
}
// Retail: 0x06d8d3c0
void IServerImpl::ReqChangeCash(int delta, unsigned int sessionID) {
    const unsigned int args[2] = { (unsigned int)delta, sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQCHANGECASH), args, 2);
}

// === Base and location ===
// Retail: 0x06d8d480
void IServerImpl::BaseEnter(unsigned int baseID, unsigned int sessionID) {
    // Serializes baseID only.
    const unsigned int args[2] = { baseID, sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_ENTERBASE), args, 2);
}
// Retail: 0x06d8d4c0
void IServerImpl::BaseExit(unsigned int baseID, unsigned int sessionID) {
    const unsigned int args[2] = { baseID, sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_EXITBASE), args, 2);
}
// Retail: 0x06d8d400
void IServerImpl::LocationEnter(unsigned int locationID, unsigned int sessionID) {
    const unsigned int args[2] = { locationID, sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_ENTERLOCATION), args, 2);
}
// Retail: 0x06d8d440
void IServerImpl::LocationExit(unsigned int locationID, unsigned int sessionID) {
    const unsigned int args[2] = { locationID, sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_EXITLOCATION), args, 2);
}
// Retail: 0x06d8d500
void IServerImpl::BaseInfoRequest(unsigned int baseID, unsigned int sessionID, bool full) {
    // Serializes baseID and full.
    const unsigned int args[3] = { baseID, sessionID, full ? 1u : 0u };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQUESTBASEINFO), args, 3);
}
// Retail: 0x06d8d550
void IServerImpl::LocationInfoRequest(unsigned int locationID, unsigned int sessionID, bool full) {
    const unsigned int args[3] = { locationID, sessionID, full ? 1u : 0u };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQUESTLOCATIONINFO), args, 3);
}

// === GF events ===
// Retail: 0x06d8da40
void IServerImpl::GFObjSelect(unsigned int objectID, unsigned int sessionID) {
    // Serializes objectID only.
    const unsigned int args[2] = { objectID, sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_GFSELECTOBJECT), args, 2);
}
// Retail: 0x06d8d650
void IServerImpl::GFGoodVaporized(const GFGoodVaporizedInfo& info, unsigned int sessionID) {
    // The struct's first three dwords.
    const unsigned int args[2] = { reinterpret_cast<unsigned int>(&info), sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_GFGOODVAPORIZED), args, 2);
}
// Retail: 0x06d8da80
void IServerImpl::MissionResponse(unsigned int offerID, unsigned long offerKind, unsigned char accepted, unsigned int sessionID) {
    const unsigned int args[4] = {
        offerID, (unsigned int)offerKind, accepted, sessionID
    };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_MISSIONRESPONSE), args, 4);
}
// Retail: 0x06d8dad0
void IServerImpl::TradeResponse(const unsigned char* data, int size, unsigned int sessionID) {
    // The blob is copied into the packet.
    const unsigned int args[3] = {
        reinterpret_cast<unsigned int>(data), (unsigned int)size, sessionID
    };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_TRADERESPONSE), args, 3);
}
// Retail: 0x06d8d5a0
void IServerImpl::GFGoodBuy(const GFGoodBuyInfo& info, unsigned int sessionID) {
    // The struct's first four dwords.
    const unsigned int args[2] = { reinterpret_cast<unsigned int>(&info), sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_GFGOODBUY), args, 2);
}
// Retail: 0x06d8d600
void IServerImpl::GFGoodSell(const GFGoodSellInfo& info, unsigned int sessionID) {
    // The struct's first three dwords.
    const unsigned int args[2] = { reinterpret_cast<unsigned int>(&info), sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_GFGOODSELL), args, 2);
}

// === System and launch ===
// Retail: 0x06d8d6a0
void IServerImpl::SystemSwitchOutComplete(unsigned int shipObjectID, unsigned int sessionID) {
    const unsigned int args[2] = { shipObjectID, sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_SYSTEM_SWITCH_OUT_COMPLETE), args, 2);
}
// Retail: 0x06d8da00
void IServerImpl::PlayerLaunch(unsigned int shipID, unsigned int sessionID) {
    const unsigned int args[2] = { shipID, sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQUESTLAUNCH), args, 2);
}
// Retail: 0x06d8d8e0
void IServerImpl::LaunchComplete(unsigned int baseObjID, unsigned int shipID) {
    // Serializes BOTH arguments.
    const unsigned int args[2] = { baseObjID, shipID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_LAUNCHCOMPLETE), args, 2);
}
// Retail: 0x06d8d930
void IServerImpl::JumpInComplete(unsigned int systemID, unsigned int shipID) {
    // Serializes BOTH arguments.
    const unsigned int args[2] = { systemID, shipID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_JUMPINCOMPLETE), args, 2);
}
// Retail: 0x06d8d980
void IServerImpl::Hail(unsigned int shipID, unsigned int targetID, unsigned int systemID) {
    // Serializes all three.
    const unsigned int args[3] = { shipID, targetID, systemID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_HAIL), args, 3);
}

// === SP collisions ===
// Retail: 0x06d8dc30
void IServerImpl::SPObjUpdate(const SPObjUpdateInfo& info, unsigned int sessionID) {
    // The argument struct is NOT the one the IClient sender reads, so this type marshals its
    // own way.
    const unsigned int args[2] = { sessionID, reinterpret_cast<unsigned int>(&info) };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_UPDATEOBJECT), args, 2, RPCMarshalAs<MarshalServerBoundObjUpdate>);
}
// Retail: 0x06d8d6e0
void IServerImpl::SPMunitionCollision(const SPMunitionCollisionInfo& info, unsigned int sessionID) {
    const unsigned int args[2] = { reinterpret_cast<unsigned int>(&info), sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_MUNCOLLISION), args, 2);
}
// Retail: 0x06d8d760
void IServerImpl::SPBadLandsObjCollision(const SPBadLandsObjCollisionInfo& info, unsigned int sessionID) {
    const unsigned int args[2] = { reinterpret_cast<unsigned int>(&info), sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_BADLANDSOBJCOLLISION), args, 2);
}
// Retail: 0x06d8d7b0
void IServerImpl::SPObjCollision(const SPObjCollisionInfo& info, unsigned int sessionID) {
    const unsigned int args[2] = { reinterpret_cast<unsigned int>(&info), sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_OBJCOLLISION), args, 2);
}

// === SP requests ===
// Retail: 0x06d8ec20
void IServerImpl::SPRequestUseItem(const SPUseItem& info, unsigned int sessionID) {
    const unsigned int args[2] = { reinterpret_cast<unsigned int>(&info), sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQUEST_USE_ITEM), args, 2);
}
// Retail: 0x06d8ec80
void IServerImpl::SPRequestInvincibility(unsigned int shipID, unsigned char invincible,
                            InvincibilityReason reason, unsigned int sessionID) {
    // The reason and the flag are written as single bytes.
    const unsigned int args[4] = {
        shipID, invincible, (unsigned int)reason, sessionID
    };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQINVINCIBILITY), args, 4);
}
// Retail: 0x06d8db10
void IServerImpl::SaveGame(const CharacterID& charID, const wchar_t* description, unsigned int sessionID) {
    const unsigned int args[3] = {
        reinterpret_cast<unsigned int>(&charID),
        reinterpret_cast<unsigned int>(description), sessionID
    };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_SAVEGAME), args, 3);
}
// Retail: 0x06d8db70
void IServerImpl::MissionSaveB(unsigned int sessionID, unsigned long missionID) {
    // Serializes missionID only.
    const unsigned int args[2] = { sessionID, (unsigned int)missionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_MISSIONSAVEB), args, 2);
}

// === Events and mining ===
// Retail: 0x06d8eaf0
void IServerImpl::RequestEvent(int eventType, unsigned int shipID, unsigned int targetID, unsigned int secondID,
                  unsigned long flag, unsigned int sessionID) {
    const unsigned int args[6] = {
        (unsigned int)eventType, shipID, targetID, secondID, (unsigned int)flag, sessionID
    };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQUEST_EVENT), args, 6);
}
// Retail: 0x06d8eb60
void IServerImpl::RequestCancel(int eventType, unsigned int shipID, unsigned int targetID, unsigned long arg3,
                   unsigned int sessionID) {
    const unsigned int args[5] = {
        (unsigned int)eventType, shipID, targetID, (unsigned int)arg3, sessionID
    };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQUEST_CANCEL), args, 5);
}
// Retail: 0x06d8dcf0
void IServerImpl::MineAsteroid(unsigned int systemID, const Vector& position, unsigned int lootID,
                  unsigned int secondaryLoot, unsigned int quantity, unsigned int sessionID) {
    const unsigned int args[6] = {
        systemID, reinterpret_cast<unsigned int>(&position), lootID,
        secondaryLoot, quantity, sessionID
    };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_MINEASTEROID), args, 6);
}
// Retail: 0x06d8dd70
void IServerImpl::CommComplete(unsigned int senderID, unsigned int receiverID, unsigned int msgID, CommResult result) {
    const unsigned int args[4] = { senderID, receiverID, msgID, (unsigned int)result };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_COMMCOMPLETE), args, 4);
}

// === Ship creation, cargo scan and maneuvers ===
// Retail: 0x06d8d9d0
void IServerImpl::RequestCreateShip(unsigned int sessionID) {
    // An empty payload.
    const unsigned int args[1] = { sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQUESTCREATESHIP), args, 1);
}
// Retail: 0x06d8ebd0
void IServerImpl::SPScanCargo(const unsigned int& scannerID, const unsigned int& targetID, unsigned int sessionID) {
    // Serializes *scannerID and *targetID.
    const unsigned int args[3] = {
        reinterpret_cast<unsigned int>(&scannerID),
        reinterpret_cast<unsigned int>(&targetID), sessionID
    };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_CARGOSCAN), args, 3);
}
// Retail: 0x06d8e670
void IServerImpl::SetManeuver(unsigned int sessionID, const SetManeuverInfo& info) {
    // The session comes FIRST in this one.
    const unsigned int args[2] = { sessionID, reinterpret_cast<unsigned int>(&info) };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_SETMANEUVER), args, 2);
}

// === Interface and mission ===
// Retail: 0x06d8d820
void IServerImpl::InterfaceItemUsed(unsigned int sessionID, unsigned int itemID) {
    // Serializes itemID only.
    const unsigned int args[2] = { sessionID, itemID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_INTERFACEITEMUSED), args, 2);
}
// Retail: 0x06d8d8a0
void IServerImpl::AbortMission(unsigned int sessionID, unsigned int missionID) {
    // Serializes missionID only.
    const unsigned int args[2] = { sessionID, missionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_ABORT_MISSION), args, 2);
}
// Retail: 0x06d8d860
void IServerImpl::RTCDone(unsigned int sessionID, unsigned int rtcID) {
    // Serializes rtcID only.
    const unsigned int args[2] = { sessionID, rtcID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_RTCDONE), args, 2);
}
// Retail: 0x06d8dfb0
void IServerImpl::SetWeaponGroup(unsigned int sessionID, unsigned char* data, int size) {
    // The one buffer-family member that stores the caller's pointer on this side too, so the
    // shared codec is right; the packet is queued with the caller's pointer inside it, as in
    // retail.
    const unsigned int args[3] = {
        sessionID, reinterpret_cast<unsigned int>(data), (unsigned int)size
    };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SET_WEAPON_GROUP), args, 3);
}

// === Buffer-parameter methods (channel 1) ===
//
// Seven of the eight copy on this side (see MarshalServerBoundBufferCopy). 0x16 and 0x18 copy on
// the IClient side as well and keep the shared codec; the other five use the copying
// marshal. The packet class's destructor frees the block when OwnsBuffer is set.
// Retail: 0x06d8e000
void IServerImpl::SetVisitedState(unsigned int sessionID, unsigned char* data, int size) {
    // Copies the bytes into a new block.
    const unsigned int args[3] = {
        sessionID, reinterpret_cast<unsigned int>(data), (unsigned int)size
    };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SET_VISITED_STATE), args, 3,
                    RPCMarshalAs<MarshalServerBoundBufferCopy<CCommonSetVisitedStatePacket>>);
}
// Retail: 0x06d8e080
void IServerImpl::RequestBestPath(unsigned int sessionID, unsigned char* data, int size) {
    // Copies in both directions.
    const unsigned int args[3] = {
        sessionID, reinterpret_cast<unsigned int>(data), (unsigned int)size
    };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_REQUEST_BEST_PATH), args, 3);
}
// Retail: 0x06d8e100
void IServerImpl::RequestPlayerStats(unsigned int sessionID, unsigned char* data, int size) {
    // Copies in both directions.
    const unsigned int args[3] = {
        sessionID, reinterpret_cast<unsigned int>(data), (unsigned int)size
    };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_REQUEST_PLAYER_STATS), args, 3);
}
// Retail: 0x06d8e180
void IServerImpl::PopUpDialog(unsigned int sessionID, unsigned int button) {
    // One dword in Buttons and nothing else.
    const unsigned int args[2] = { sessionID, button };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_POP_UP_DIALOG), args, 2, RPCMarshalAs<MarshalServerBoundPopUpDialog>);
}
// Retail: 0x06d8e1c0
void IServerImpl::RequestGroupPositions(unsigned int sessionID, unsigned char* data, int size) {
    // Copies the bytes into a new block.
    const unsigned int args[3] = {
        sessionID, reinterpret_cast<unsigned int>(data), (unsigned int)size
    };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_REQUEST_GROUP_POSITIONS), args, 3,
                    RPCMarshalAs<MarshalServerBoundBufferCopy<CCommonRequestGroupPositionsPacket>>);
}
// Retail: 0x06d8e240
void IServerImpl::SetMissionLog(unsigned int sessionID, unsigned char* data, int size) {
    // Copies the bytes into a new block.
    const unsigned int args[3] = {
        sessionID, reinterpret_cast<unsigned int>(data), (unsigned int)size
    };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SET_MISSION_LOG), args, 3,
                    RPCMarshalAs<MarshalServerBoundBufferCopy<CCommonSetMissionLogPacket>>);
}
// Retail: 0x06d8e2c0
void IServerImpl::SetInterfaceState(unsigned int sessionID, unsigned char* data, int size) {
    // Copies the bytes into a new block.
    const unsigned int args[3] = {
        sessionID, reinterpret_cast<unsigned int>(data), (unsigned int)size
    };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SET_INTERFACE_STATE), args, 3,
                    RPCMarshalAs<MarshalServerBoundBufferCopy<CCommonSetInterfaceStatePacket>>);
}
// Retail: 0x06d8e340
void IServerImpl::RequestRankLevel(unsigned int sessionID, unsigned char* data, int size) {
    // Copies the bytes into a new block.
    const unsigned int args[3] = {
        sessionID, reinterpret_cast<unsigned int>(data), (unsigned int)size
    };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_REQUEST_RANK_LEVEL), args, 3,
                    RPCMarshalAs<MarshalServerBoundBufferCopy<CCommonRequestRankLevelPacket>>);
}

// === Trade (all FLPACKET_COMMON_PLAYER_TRADE, told apart by the sub-type bitmask) ===
// Retail: 0x06d8e3c0
void IServerImpl::InitiateTrade(unsigned int sessionID, unsigned int targetSessionID) {
    // The target id goes into the target-id field.
    (void)sessionID;
    RPCSendTradeToServer(this, PLAYER_TRADE_INITIATE_TRADE, targetSessionID, 0);
}
// Retail: 0x06d8e410
void IServerImpl::TerminateTrade(unsigned int sessionID, int reason) {
    // The reason goes in as MarshalPlayerTrade's a1.
    (void)sessionID;
    RPCSendTradeToServer(this, PLAYER_TRADE_TERMINATE_TRADE, (unsigned int)reason, 0);
}
// Retail: 0x06d8e460
void IServerImpl::AcceptTrade(unsigned int sessionID, bool accepted) {
    // The flag BYTE and no target id -- the IClient sender writes one, this one does not.
    (void)sessionID;
    RPCSendTradeToServer(this, PLAYER_TRADE_ACCEPT_TRADE, 0, accepted ? 1u : 0u);
}
// Retail: 0x06d8e4b0
void IServerImpl::SetTradeMoney(unsigned int sessionID, unsigned long money) {
    // The money and no target id.
    (void)sessionID;
    RPCSendTradeToServer(this, PLAYER_TRADE_SET_TRADE_MONEY, 0, (unsigned int)money);
}
// Retail: 0x06d8e500
void IServerImpl::AddTradeEquip(unsigned int sessionID, const EquipDesc& equip) {
    // Reads EquipDesc ArchID, Count, Health (FLD/FSTP) and the word ID.
    (void)sessionID;
    RPCSendTradeToServer(this, PLAYER_TRADE_ADD_TRADE_EQUIP, 0, reinterpret_cast<unsigned int>(&equip));
}
// Retail: 0x06d8e570
void IServerImpl::DelTradeEquip(unsigned int sessionID, const EquipDesc& equip) {
    // The same fields minus the Health float.
    (void)sessionID;
    RPCSendTradeToServer(this, PLAYER_TRADE_DEL_TRADE_EQUIP, 0, reinterpret_cast<unsigned int>(&equip));
}
// Retail: 0x06d8e5d0
void IServerImpl::RequestTrade(unsigned int sessionID, unsigned int targetSessionID) {
    // The target id goes into the target-id field.
    (void)sessionID;
    RPCSendTradeToServer(this, PLAYER_TRADE_REQUEST_TRADE, targetSessionID, 0);
}
// Retail: 0x06d8e620
void IServerImpl::StopTradeRequest(unsigned int sessionID) {
    // Its one argument goes into the target-id field -- the only place in the module where a
    // session id reaches the wire. The receiver passes it on
    // instead of its own session id.
    RPCSendTradeToServer(this, PLAYER_TRADE_STOP_TRADE_REQUEST, sessionID, 0);
}

// === Tail ===
// Retail: 0x06d8dbf0
void IServerImpl::ReqDifficultyScale(float scale, unsigned int sessionID) {
    // One dword -- a float, read back with FLD.
    const unsigned int args[2] = { BitCast<unsigned int>(scale), sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQDIFFICULTYSCALE), args, 2);
}
// Always zero, never forwarded to Server.dll.
// Retail: 0x06d8cda0
unsigned int IServerImpl::GetServerID() {
    return 0;
}
// Retail returns an 8-byte buffer nothing writes, so the local server's signature is the
// empty string.
// Retail: 0x06d8cdb0
const char* IServerImpl::GetServerSig() {
    static const char emptySig[8] = {0};
    return emptySig;
}
// Retail: 0x06d8f480
void IServerImpl::DumpPacketStats(const char* name) {
    // DumpStats on the singleton (RPCGetPacketFactory), not this->m_PacketFactory -- asked
    // afresh (a dump before Startup builds an empty registry) and untested; never forwarded
    // to Server.dll.
    RPCGetPacketFactory()->DumpStats(name);
}
// Retail: 0x06d8dbb0
void IServerImpl::Dock(const unsigned int& baseID, const unsigned int& sessionID) {
    // Serializes *baseID only.
    const unsigned int args[2] = {
        reinterpret_cast<unsigned int>(&baseID),
        reinterpret_cast<unsigned int>(&sessionID)
    };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_DOCK), args, 2);
}
// Queues the packet pointer server-bound.
// Retail quirk: with no connection (before Connect, after Shutdown) the packet is dropped
// silently and never released (leaked); the queue's answer is ignored too.
// Retail: 0x06d8f460
void IServerImpl::PushToServer(CDAPacket* packet) {
    if (g_ServerConnection != nullptr) {
        g_ServerConnection->PushServerBound(packet);
    }
}

// IChatServer::SubmitChat sends FLPACKET_COMMON_CHATMSG through the same packet factory and
// PushToServer, reached from the IChatServer sub-object.
// Retail: 0x06d8ecd0
void IServerImpl::SubmitChat(ChatID senderID, unsigned long size, const void* msgData, ChatID targetID, int systemID) {
    const unsigned int args[5] = {
        senderID.ID, (unsigned int)size, reinterpret_cast<unsigned int>(msgData),
        targetID.ID, (unsigned int)systemID
    };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_CHATMSG), args, 5, RPCMarshalAs<MarshalServerBoundChatMsg>);
}

// === Internal packet handling ===
//
// IServerImpl::HandlePacket is the whole server -> client half: channel = header >> 16,
// opcode = header & 0xfff, then a channel-1 switch (op 1..0x1d) or channel-2 switch
// (op 1..0x5b). Each case deserializes the payload and calls one IClient method
// (g_RealClient), or IChatClient (g_RealChatClient) for channel 1 op 5. The case bodies are
// the Deliver halves in PayloadChannel1.cpp / PayloadChannel2.cpp, selected by
// RPCHandleIncomingPacket. Every path, the default included, releases the packet.
// Retail: 0x06d81170
void IServerImpl::HandlePacket(CDAPacket* packet) {
    RPCHandleIncomingPacket(packet);
    packet->Release();
}

// Anything outside channel 1 opcodes 1..0x1d and channel 2 opcodes 1..0x5b is dropped.

// ---------------------------------------------------------------------------
// The switch of retail IServerImpl::HandlePacket
// ---------------------------------------------------------------------------
bool RPCHandleIncomingPacket(CDAPacket* packet) {
    // No packet test.
    //
    // Every non-default slot of both jump tables has exactly one deliver in g_CommonPacketCodecs /
    // g_ServerPacketCodecs, and none of the default slots has one (ch1 defaults 3,6,7,9,a,b,c,d;
    // ch2 defaults 9,c,12,18,1b,1c,36,3a,3b,50; 21 + 81 = 102 codecs). A missing codec
    // therefore IS the default branch. Each case calls through the real client untested,
    // so no null test here either.
    const RPCPayloadCodec* codec = RPCFindPayloadCodec(packet->GetChannel(), packet->GetOpcode());
    if (codec == nullptr) {
        return false;
    }
    return codec->Deliver(packet, g_RealClient, g_RealChatClient);
}

// Export ordinal 41. HandlePacket's channel-2 case 3 calls it with (packet, the real
// client, 1); the body is beside the CHARACTERINFO codec in PayloadChannel2.cpp.
// Retail: 0x06d84490
bool IServerImpl::HandleCharacterInfo(CDAPCharacterInfo* packet, IClient* client, unsigned int clientID) {
    return RPCHandleCharacterInfo(reinterpret_cast<const CDAPacket*>(packet), client, clientID);
}

// Export ordinal 42. Not called by HandlePacket (its channel-2 case 5 inlines the same
// logic); exported only. Body in PayloadChannel2.cpp.
// Retail: 0x06d84c60
bool IServerImpl::HandleDamageObject(CDAPDamageSpaceObj* packet, IClient* client, unsigned int clientID) {
    return RPCHandleDamageObject(reinterpret_cast<const CDAPacket*>(packet), client, clientID);
}

// ============================================================================
// Special members and the exported singleton.
//
// The copy constructor and copy assignment copy the packet factory pointer without an
// AddRef, as the defaulted members do.
// ============================================================================
// Retail: 0x06d81110
IServerImpl::IServerImpl() : m_PacketFactory(nullptr) {
}
// Retail: 0x06d81130
IServerImpl::IServerImpl(const IServerImpl& other) = default;
// Retail: 0x06d81160
IServerImpl& IServerImpl::operator=(const IServerImpl& other) = default;

// Export ordinal 113, built by a static initializer with the default constructor's stores
// inlined.
IServerImpl g_Server;

// ============================================================================
// Exported functions
// ============================================================================

extern "C" {

// Export ordinal 112.
// Retail: 0x06d8f1c0
IServer* __cdecl GetServerInterface() {
    return &g_Server;
}

// Export ordinal 110: the IChatServer sub-object of g_Server.
// Retail: 0x06d8f1d0
void* __cdecl GetChatServerInterface() {
    return static_cast<IChatServer*>(&g_Server);
}

// Export ordinal 111: the client proxy, the object Server.dll receives (Startup hands it
// rpclocal's own module path). The proxy is in LocalClientProxy.cpp.
// Retail: 0x06d8eeb0
IClient* __cdecl GetClientInterface() {
    return RPCGetClientProxy();
}

// Export ordinal 109: the IChatClient sub-object of the very same instance, one slot wide.
void* __cdecl GetChatClientInterface() {
    return RPCGetChatClientProxy();
}

} // extern "C"

// ============================================================================
// DllMain
// ============================================================================
// Only DLL_PROCESS_ATTACH does anything (store our HMODULE in g_SelfModule,
// DisableThreadLibraryCalls); returns 1. PROCESS_DETACH is a no-op.
// Retail: 0x06d8ed90
BOOL APIENTRY DllMain(HMODULE module, DWORD ulReasonForCall, LPVOID reserved) {
    (void)reserved;
    if (ulReasonForCall == DLL_PROCESS_ATTACH) {
        g_SelfModule = module;
        DisableThreadLibraryCalls(module);
    }
    return TRUE;
}
