// IServerImpl, the half of rpclocal.dll that freelancer.exe calls: each of its serializing slots
// builds a packet and hands it to PushToServer, and Update() drains the server-bound queue into
// Server.dll. Startup, Shutdown, ElapseTime, Connect and DisConnect call Server.dll directly.
//
// Retail: rpclocal.dll, RPCLocal\RPCServer.cpp, class IServerImpl.

#include "Server/Pub.h"
#include "Transport.h"      // CDAPacket, the registry and the queues
#include "Payloads.h"       // g_RealServer / g_RealChatServer, read by RPCDispatchToServer
#include "PacketClasses.h" // the channel-1 classes the IServer-direction marshallers fill
#include "RPC/IClient.h"        // the real 126-slot IClient / IChatClient
#include "RPC/IServerImpl.h"        // IServerImpl, g_Server, Get*Interface -- the exported ABI
#include "Common/CmnMisc.h"       // GiveServerRunPermission / WaitForClientRunPermission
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
// All 81 serializing IServerImpl slots (those calling FUN_06d96300) build a packet and hand
// it to PushToServer; the pump in Update() drains the server-bound queue into Server.dll
// through RPCDispatchToServer. Startup, Shutdown, ElapseTime, Connect and DisConnect call
// Server.dll directly, as in retail (ElapseTime 0x06d8f370 is a tail jump into the real
// IServer).

// Helpers local to this file.
namespace
{
    // ============================================================================
    // Global state
    // ============================================================================
    HMODULE g_ServerDll = nullptr;
    IServer* g_ServerInterface = nullptr;
    void* g_ChatServerInterface = nullptr;
    // .data:0x06dbbd58 -- IServerImpl's own copy of the CDAConnection pointer, written only by
    // Connect and cleared only by Shutdown; read by Update and PushToServer. See
    // Transport.h for the other two copies.
    RPCConnection* g_ServerConnection = nullptr;

    // DAT_06dbbccc: our own HMODULE, captured in DllMain(DLL_PROCESS_ATTACH).
    // IServerImpl::Startup (0x06d8f1e0) needs it for GetModuleFileNameA.
    HMODULE g_SelfModule = nullptr;

    // CDAPacket queueing lives in Transport.cpp: retail's CDAConnection queues packet
    // pointers (std::deque<CDAPacket*>) and never copies packet bytes.

    // ============================================================================
    // The IServer-direction marshallers.
    //
    // Channel 3 is client -> server only, so its codec table (g_ClientPacketCodecs) is used as-is.
    // Channel 1 is bidirectional and its codecs come from the IClient senders; the types whose
    // IServerImpl senders write a different payload get a marshaller here. The rest share the
    // codec (e.g. ACTIVATEEQUIP 0x06d8e6c0 vs 0x06d8bbb0, GOTRADELANE 0x06d8e710 vs 0x06d8bcb0,
    // SETTARGET 0x06d8ea30 vs 0x06d8bd50).
    // ============================================================================

    // Packet-owned blocks come from RPCCopyBlock (Payloads.h). Where retail tests the source
    // or the length first (CHATMSG), the caller carries that test.

    // The argument arrays carry raw dwords, as retail's stack frame does, so a float argument
    // travels as its bit pattern (BitCast).

    // ---------------------------------------------------------------------------
    // ch1 0x01 FLPACKET_COMMON_UPDATEOBJECT -- sender IServerImpl::SPObjUpdate 0x06d8dc30.
    //
    // The IClient sender reads a 0x2c-byte struct with two floats at +0x20 / +0x24; this one
    // reads SSPObjUpdateInfo (0x30 bytes) with a double at +0x20 that it narrows to float:
    //   SSPObjUpdateInfo +0x2c (byte)    -> payload+0x00
    //   +0x00                            -> payload+0x04
    //   +0x14..+0x1c (FUN_06d8f510)      -> payload+0x08
    //   +0x04..+0x10 (FUN_06d8f4f0)      -> payload+0x14
    //   +0x20 double, FLD/FSTP to float  -> payload+0x24
    //   +0x28 dword                      -> payload+0x28
    // ---------------------------------------------------------------------------
    bool MarshalServerBoundObjUpdate(CCommonUpdateObjectPacket& packet,
                                       const unsigned int* args, unsigned int argCount) {
        // The argument is dereferenced untested.
        const SPObjUpdateInfo* info = reinterpret_cast<const SPObjUpdateInfo*>(args[1]);
        PayloadCommonUpdateObject wire;
        wire.state = info->state;
        wire.Pad_0x01[0] = 0;
        wire.Pad_0x01[1] = 0;
        wire.Pad_0x01[2] = 0;
        wire.objectID = info->objectID;
        wire.position = info->position;
        wire.orientation = info->orientation;
        wire.timestamp = (float)info->timestamp;
        wire.throttle = 0.0f;
        RPCPayloadWrite(packet.m_Wire, wire);
        // payload+0x28 is a plain dword copy in retail; the wire field is typed float only
        // because the other direction's receiver reads it with FLD.
        const unsigned int throttleBits = info->throttleBits;
        std::memcpy(&packet.m_Wire.throttle, &throttleBits, sizeof(throttleBits));
        return true;
    }

    // ---------------------------------------------------------------------------
    // ch1 0x05 FLPACKET_COMMON_CHATMSG -- sender IServerImpl::SubmitChat 0x06d8ecd0.
    //
    // Called on the IChatServer sub-object (IServerImpl+0x04), so retail reaches the packet factory
    // and PushToServer through an adjusted this.
    //
    //   argument 2, the length (a byte count)      -> payload+0x08
    //   argument 3, the body, copied into a block  -> payload+0x0c
    //     (both zero when either pointer or length is zero)
    //   argument 4, the target id                  -> payload+0x00
    // payload+0x04 is never written. Arguments 1 (sender id) and 5 are not serialized; the
    // receiver rebuilds them from the session id and -1.
    // args: { sender, length, body, target, system }.
    // ---------------------------------------------------------------------------
    bool MarshalServerBoundChatMsg(CCommonChatMsgPacket& packet, const unsigned int* args,
                                     unsigned int argCount) {
        PayloadCommonChatMsg wire;
        wire.targetID = args[3];
        wire.senderID = 0;
        wire.size = 0;
        wire.buffer = nullptr;
        if (args[2] != 0 && args[1] != 0) {
            wire.size = args[1];
            wire.buffer = RPCCopyBlock(reinterpret_cast<const void*>(args[2]), args[1]);
        }
        return RPCPayloadWrite(packet.m_Wire, wire);
    }

    // ---------------------------------------------------------------------------
    // The buffer family in the IServer direction differs from the IClient direction (which
    // stores the caller's raw pair, docs/re/packet_format_quirks.md): the IServerImpl senders 0x06d8e000
    // (0x13), 0x06d8e080 (0x16), 0x06d8e100 (0x18), 0x06d8e1c0 (0x17), 0x06d8e240 (0x19),
    // 0x06d8e2c0 (0x1c) and 0x06d8e340 (0x1a) copy the bytes into a packet-owned block
    // (payload+0x00), store the length (+0x04) and set the owns flag (+0x08 = 1); retail
    // allocates only when the slot is still empty. SET_WEAPON_GROUP (0x06d8dfb0) stores the raw
    // pair without the flag, so the shared MarshalSetWeaponGroup is correct for it.
    // ---------------------------------------------------------------------------
    template<typename PacketType>
    bool MarshalServerBoundBufferCopy(PacketType& packet, const unsigned int* args,
                                        unsigned int argCount) {
        PayloadCommonBuffer wire;
        wire.buffer = RPCCopyBlock(reinterpret_cast<const void*>(args[1]), args[2]);
        wire.size = args[2];
        wire.ownsBuffer = 1;
        wire.Pad_0x09[0] = 0;
        wire.Pad_0x09[1] = 0;
        wire.Pad_0x09[2] = 0;
        return RPCPayloadWrite(packet.m_Wire, wire);
    }

    // IServerImpl::StopTradelane 06d8e770 writes ship, entrance and exit; IClient's mirror
    // 06d8bd10 only writes the ship id.
    bool MarshalServerBoundStopTradelane(CCommonStopTradeLanePacket& packet,
                                           const unsigned int* args, unsigned int argCount) {
        PayloadCommonStopTradelane wire;
        wire.shipID = args[1];
        wire.tradelaneRing1 = args[2];
        wire.tradelaneRing2 = args[3];
        return RPCPayloadWrite(packet.m_Wire, wire);
    }

    // ---------------------------------------------------------------------------
    // ch1 0x1b FLPACKET_COMMON_POP_UP_DIALOG -- sender IServerImpl::PopUpDialog 0x06d8e180.
    //
    // Unlike its IClient counterpart, it stores only its second argument at payload+0x10
    // (?PopUpDialog@IServerImpl@@UAEXII@Z); the FmtStr blocks belong to the other direction,
    // so payload+0x00..+0x0f stay zero.
    // ---------------------------------------------------------------------------
    bool MarshalServerBoundPopUpDialog(CCommonPopUpDialogPacket& packet,
                                         const unsigned int* args, unsigned int argCount) {
        packet.m_Wire.buttons = args[1];
        return true;
    }

    // ============================================================================
    // IServerImpl -- the retail 92-slot IServer, IServerImpl's own PushToServer (slot 92),
    // plus IChatServer.
    //
    // Every serializing slot allocates a CDAPacket through the packet factory at IServerImpl+0x08
    // (FUN_06d96300, untested; a refused allocation is dropped silently), writes the payload
    // from packet+0x20 and pushes it through PushToServer (vtable +0x170), e.g.
    // IServerImpl::BaseEnter (0x06d8d480).
    //
    // Nothing is sent back: every serializing export returns void; only the non-RPC exports
    // Startup, Update, SwapConnections, GetServerID and GetServerSig return a value.
    //
    // The session id is never on the wire, with one retail exception: StopTradeRequest
    // (0x06d8e620) puts its single argument at payload+0x08, the target-id slot of its
    // siblings (reproduced by the receiver, PayloadChannel3.cpp sub-type 0x80).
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
                marshal = RPCFindServerBoundCodec(PACKET_CHANNEL_CLIENT, opcode)->marshal;
            } else {
                marshal = RPCFindPayloadCodec(channel, opcode)->marshal;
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

        // Always through the vtable (+0x170).
        self->PushToServer(packet);
    }

    // The common case: the codec table knows this type.
    void RPCSendToServer(IServerImpl* self, unsigned int channel, unsigned int opcode,
                         const unsigned int* args, unsigned int argCount) {
        RPCSendToServer(self, channel, opcode, args, argCount, nullptr);
    }

    // FLPACKET_COMMON_PLAYER_TRADE: eight messages under one opcode, told apart by the bitmask
    // at payload+0x00. MarshalPlayerTrade takes { subType, a1, a2 }; on this side a1 is often
    // zero, because the IServerImpl senders write fewer fields than their IClient twins.
    void RPCSendTradeToServer(IServerImpl* self, unsigned int subType, unsigned int a1, unsigned int a2) {
        const unsigned int args[3] = { subType, a1, a2 };
        RPCSendToServer(self, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_PLAYER_TRADE), args, 3, nullptr);
    }
} // namespace

// === Slots 0-8: combat and ship control (channel 1) ===
void IServerImpl::FireWeapon(unsigned int playerID, const FireWeaponInfo& info) {
    // retail 0x06d8ddd0: ch1 op 0x02 FLPACKET_COMMON_FIREWEAPON
    const unsigned int args[2] = { playerID, reinterpret_cast<unsigned int>(&info) };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_FIREWEAPON), args, 2);
}
void IServerImpl::ActivateEquip(unsigned int playerID, const ActivateEquipInfo& info) {
    // retail 0x06d8e6c0: ch1 op 0x08 FLPACKET_COMMON_ACTIVATEEQUIP
    const unsigned int args[2] = { playerID, reinterpret_cast<unsigned int>(&info) };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_ACTIVATEEQUIP), args, 2);
}
void IServerImpl::ActivateCruise(unsigned int playerID, const ActivateCruiseInfo& info) {
    // retail 0x06d8e7c0: ch1 op 0x0e FLPACKET_COMMON_ACTIVATECRUISE
    const unsigned int args[2] = { playerID, reinterpret_cast<unsigned int>(&info) };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_ACTIVATECRUISE), args, 2);
}
void IServerImpl::ActivateThrusters(unsigned int playerID, const ActivateThrustersInfo& info) {
    // retail 0x06d8e810: ch1 op 0x15 FLPACKET_COMMON_ACTIVATETHRUSTERS
    const unsigned int args[2] = { playerID, reinterpret_cast<unsigned int>(&info) };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_ACTIVATETHRUSTERS), args, 2);
}
void IServerImpl::SetTarget(unsigned int playerID, const SetTargetInfo& info) {
    // retail 0x06d8ea30: ch1 op 0x04 FLPACKET_COMMON_SETTARGET
    const unsigned int args[2] = { playerID, reinterpret_cast<unsigned int>(&info) };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SETTARGET), args, 2);
}
void IServerImpl::TractorObjects(unsigned int playerID, const TractorObjectsInfo& info) {
    // retail 0x06d8e860: ch1 op 0x1d FLPACKET_COMMON_TRACTOROBJECTS
    const unsigned int args[2] = { playerID, reinterpret_cast<unsigned int>(&info) };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_TRACTOROBJECTS), args, 2);
}
void IServerImpl::GoTradelane(unsigned int playerID, const GoTradelaneInfo& info) {
    // retail 0x06d8e710: ch1 op 0x0f FLPACKET_COMMON_GOTRADELANE
    const unsigned int args[2] = { playerID, reinterpret_cast<unsigned int>(&info) };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_GOTRADELANE), args, 2);
}
void IServerImpl::StopTradelane(unsigned int sessionID, unsigned int shipID, unsigned int entranceRingID, unsigned int exitRingID) {
    // retail 0x06d8e770: ch1 op 0x10. Serializes the three arguments after the session id.
    const unsigned int args[4] = { sessionID, shipID, entranceRingID, exitRingID };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_STOPTRADELANE), args, 4, RPCMarshalAs<MarshalServerBoundStopTradelane>);
}
void IServerImpl::JettisonCargo(unsigned int playerID, const JettisonCargoInfo& info) {
    // retail 0x06d8ea90: ch1 op 0x14 FLPACKET_COMMON_JETTISONCARGO
    const unsigned int args[2] = { playerID, reinterpret_cast<unsigned int>(&info) };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_JETTISONCARGO), args, 2);
}

// === Slots 9-12: core lifecycle (NOT serialized -- direct Server.dll calls) ===
bool IServerImpl::Startup(const StartupInfo& info) {
    // Retail 0x06d8f1e0. strncpy into the 0x104-byte .data:0x06dbbbc0 with n = the whole
    // buffer, so a path of 260+ characters leaves it unterminated, as in retail. IClient
    // slot 10 LoadLibraryA's this path to reach the real client.
    strncpy(g_CallerModulePath, info.modulePath, 0x104);

    typedef IServer* (*GetServerInterfaceFn)();
    typedef void* (*GetChatServerInterfaceFn)();

    // HMODULE in .data:DAT_06dbbd64.
    g_ServerDll = LoadLibraryA("server.dll");
    if (g_ServerDll != nullptr) {
        // Results to DAT_06dbbd5c / DAT_06dbbd60; neither GetProcAddress result is tested.
        GetServerInterfaceFn getServer =
            (GetServerInterfaceFn)GetProcAddress(g_ServerDll, "GetServerInterface");
        g_ServerInterface = getServer();
        GetChatServerInterfaceFn getChat =
            (GetChatServerInterfaceFn)GetProcAddress(g_ServerDll, "GetChatServerInterface");
        g_ChatServerInterface = getChat();
    } else {
        // DACOM FDUMP (.rdata:06db311c), format .rdata:06db3bb4, file .rdata:06db3bf0.
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Connect - failed to LoadLibrary(%s)\n",
              "E:\\FL\\Scratch\\Source\\RPCLocal\\RPCServer.cpp", 0x3e, "server.dll");
    }

    // Nothing is freed or cleared on this path.
    if (g_ServerInterface == nullptr) {
        return false;
    }

    // A stack copy of the 0x214-byte SStartupInfo whose modulePath is replaced with
    // rpclocal.dll's own path (DAT_06dbbccc): Server.dll is told rpclocal is the loading
    // module; IniPath (+0x104) passes through.
    StartupInfo forwarded = info;
    GetModuleFileNameA(g_SelfModule, forwarded.modulePath, 0x104);

    // A refusal is returned as is: the library stays loaded and both interface pointers
    // stay set.
    const bool started = g_ServerInterface->Startup(forwarded);
    if (!started) {
        return false;
    }

    // DAT_06dbbd24 / DAT_06dbbd20: the copies RPCDispatchToServer (FUN_06d86a70) reads.
    g_RealServer = g_ServerInterface;
    g_RealChatServer = static_cast<IChatServer*>(g_ChatServerInterface);

    // The packet factory singleton (FUN_06d95e50), stored whatever it is. Server.dll's Startup
    // has usually created it already through IClient slot 10, which registers channels 2
    // and 1.
    m_PacketFactory = RPCGetPacketFactory();
    // Channel 3 (FUN_06d9f100), then channel 1 (FUN_06d9ace0). Every path returns true.
    if (m_PacketFactory != nullptr && RPCRegisterClientPackets(m_PacketFactory) == 0) {
        RPCRegisterCommonPackets(m_PacketFactory);
    }
    return true;
}

// Retail 0x06d8f300. The whole body is guarded by the connection: with none, Shutdown does
// nothing (no Server.dll call, no FreeLibrary, no packet factory release). Otherwise: the real
// IServer::Shutdown, FreeLibrary (clearing the HMODULE and chat server), DAT_06dbbd5c = 0,
// destroy and free the connection, release the packet factory, clear the connected byte.
//
// Retail quirk, reproduced: the packet factory's use count is 1 and never raised, so the
// release destroys it while the IClient proxy (Client+0x08) and DAT_06dbbe38 still hold
// it. Retail also leaves g_RealServer / g_RealChatServer set and does not call IClient slot
// 15 here (Server.dll's own Shutdown does).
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
    // pointer, as in retail (see Transport.h). Retail tests the pointer again here
    // (06d8f33d); on this path it is never null.
    if (g_ServerConnection != nullptr) {
        delete g_ServerConnection;
    }
    g_ServerConnection = nullptr;

    m_PacketFactory->Release();                                          // FUN_06d8f4a0

    g_RPCConnected = false;                                         // DAT_06dbbd19
}

// Retail 0x06d8f400: COMMON.DLL GiveServerRunPermission (IAT .rdata:06db30fc), drain the
// client-bound read queue through HandlePacket (which releases each packet), COMMON.DLL
// WaitForClientRunPermission (IAT .rdata:06db30f8), then the IClient pump FUN_06d8efc0;
// returns 1.
//
// DAT_06dbbd58 is read untested, as in retail: Update before Connect faults. freelancer.exe
// connects in the synchronous sequence after Startup (RunConnectFlow ->
// RunPostConnectGate -> InvokeServerBeginLogin) before the frame tick reaches Update. The
// pointer is re-read for every pop.
int IServerImpl::Update() {
    GiveServerRunPermission();

    CDAPacket* packet = g_ServerConnection->PopClientBound();
    while (packet != nullptr) {
        HandlePacket(packet);   // releases the packet
        packet = g_ServerConnection->PopClientBound();
    }

    WaitForClientRunPermission();

    // FUN_06d8efc0(&Client) -- IClient slot 16, the client-side pump
    RPCClientPump();
    return 1;
}

// Retail 0x06d8f370: a tail jump into the real IServer, no test.
void IServerImpl::ElapseTime(float dt) {
    g_ServerInterface->ElapseTime(dt);
}

// === Slots 13-14: connection swap ===
// Retail 0x06d8eae0 is a single RET shared by three exported names:
// ?OnConnect@, ?GetServerStats@ (non-virtual) and ?SetActiveConnection@.
void IServerImpl::SetActiveConnection(FLConnection conn) {
}
// Retail 0x06d8f3f0: always true, never forwarded.
bool IServerImpl::SwapConnections(FLConnection connA, FLConnection connB) {
    return true;
}

// === Slots 15-17: connections ===
void IServerImpl::Connect(const char* serverName, unsigned short* password) {
    // Retail 0x06d8f390. An existing connection is reused, not restarted, and the
    // connected byte left as it was. Otherwise create (FUN_06d88280) and Start(1); only a
    // zero return sets the connected byte. Always forwarded to the real IServer.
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
// Retail 0x06d8f3d0: forward, then clear the connected byte. No test.
void IServerImpl::DisConnect(unsigned int sessionID, FLConnection type) {
    g_ServerInterface->DisConnect(sessionID, type);
    g_RPCConnected = false;
}
// Retail 0x06d8eae0 -- the same shared RET as SetActiveConnection. A no-op.
void IServerImpl::OnConnect(unsigned int /*sessionID*/) {
}
// Retail 0x06d8eae0 again (ordinal 38, public NON-virtual): the out-parameter is never
// written.
void IServerImpl::GetServerStats(ServerStats& /*stats*/) {
}

// === Slots 18-24: authentication and character ===
void IServerImpl::Login(const LoginInfo& info, unsigned int sessionID) {
    // retail 0x06d8cc70: ch3 op 0x01 FLPACKET_CLIENT_LOGIN
    const unsigned int args[2] = { reinterpret_cast<unsigned int>(&info), sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_LOGIN), args, 2);
}
void IServerImpl::CharacterInfoReq(unsigned int sessionID, bool sendEmpty) {
    // retail 0x06d8cd00: ch3 op 0x05, payload 0 -- the flag is not serialized
    const unsigned int args[2] = { sessionID, sendEmpty ? 1u : 0u };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQUESTCHARINFO), args, 2);
}
void IServerImpl::CharacterSelect(const CharacterID& charID, unsigned int sessionID) {
    // retail 0x06d8cd60: ch3 op 0x06, serializes the CHARACTER_ID string
    const unsigned int args[2] = { reinterpret_cast<unsigned int>(&charID), sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_SELECTCHARACTER), args, 2);
}
void IServerImpl::NewCharacterInfoReq(unsigned int sessionID) {
    // retail 0x06d8cdc0: ch3 op 0x38, payload 0
    const unsigned int args[1] = { sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQUESTNEWCHARINFO), args, 1);
}
void IServerImpl::CreateNewCharacter(const CreateCharacterInfo& info, unsigned int sessionID) {
    // retail 0x06d8cdf0: ch3 op 0x39, wcsncpy of info.Name plus the four dwords at +0x30
    const unsigned int args[2] = { reinterpret_cast<unsigned int>(&info), sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_CREATENEWCHAR), args, 2);
}
void IServerImpl::DestroyCharacter(const CharacterID& charID, unsigned int sessionID) {
    // retail 0x06d8ce90: ch3 op 0x3a
    const unsigned int args[2] = { reinterpret_cast<unsigned int>(&charID), sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_DESTROYCHAR), args, 2);
}
void IServerImpl::CharacterSkipAutosave(unsigned int sessionID) {
    // retail 0x06d8cd30: ch3 op 0x42, payload 0
    const unsigned int args[1] = { sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_SKIP_AUTOSAVE), args, 1);
}

// === Slots 25-32: ship and equipment requests ===
void IServerImpl::ReqShipArch(unsigned int archID, unsigned int sessionID) {
    // retail 0x06d8ced0: ch3 op 0x15, serializes archID only
    const unsigned int args[2] = { archID, sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQSHIPARCH), args, 2);
}
void IServerImpl::ReqHullStatus(float hullStatus, unsigned int sessionID) {
    // retail 0x06d8cf10: ch3 op 0x3b, one dword -- a float, read back with FLD
    const unsigned int args[2] = { BitCast<unsigned int>(hullStatus), sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQHULLSTATUS), args, 2);
}
void IServerImpl::ReqCollisionGroups(const std::list<CollisionGroupDesc>& groups, unsigned int sessionID) {
    // retail 0x06d8cf50: ch3 op 0x36; FUN_06d8f710 deep-copies the list node by node
    const unsigned int args[2] = { reinterpret_cast<unsigned int>(&groups), sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQCOLLISIONGROUPS), args, 2);
}
void IServerImpl::ReqEquipment(const EquipDescList& equipment, unsigned int sessionID) {
    // retail 0x06d8cf90: ch3 op 0x16; walks the list and copies 0x18 bytes per element
    const unsigned int args[2] = { reinterpret_cast<unsigned int>(&equipment), sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQEQUIPMENT), args, 2);
}
void IServerImpl::ReqCargo(const EquipDescList& cargo, unsigned int sessionID) {
    // retail 0x06d8d0e0: ch3 op 0x17. This is the REAL slot 29 -- the old "Connect2"
    // entry here was a fabricated duplicate of Connect.
    const unsigned int args[2] = { reinterpret_cast<unsigned int>(&cargo), sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQCARGO), args, 2);
}
void IServerImpl::ReqAddItem(unsigned int archID, const char* hardpoint, int count, float health,
                unsigned char mounted, unsigned int sessionID) {
    // retail 0x06d8d230: ch3 op 0x18
    const unsigned int args[6] = {
        archID, reinterpret_cast<unsigned int>(hardpoint), (unsigned int)count,
        BitCast<unsigned int>(health), (unsigned int)mounted, sessionID
    };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQADDITEM), args, 6);
}
void IServerImpl::ReqRemoveItem(unsigned short equipID, int count, unsigned int sessionID) {
    // retail 0x06d8d2b0: ch3 op 0x19
    const unsigned int args[3] = { (unsigned int)equipID, (unsigned int)count, sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQREMOVEITEM), args, 3);
}
void IServerImpl::ReqModifyItem(unsigned short equipID, const char* hardpoint, int count, float health,
                   unsigned char mounted, unsigned int sessionID) {
    // retail 0x06d8d300: ch3 op 0x1a
    const unsigned int args[6] = {
        (unsigned int)equipID, reinterpret_cast<unsigned int>(hardpoint), (unsigned int)count,
        BitCast<unsigned int>(health), (unsigned int)mounted, sessionID
    };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQMODIFYITEM), args, 6);
}

// === Slots 33-34: cash (int, not float) ===
void IServerImpl::ReqSetCash(int cash, unsigned int sessionID) {
    // retail 0x06d8d380: ch3 op 0x1b
    const unsigned int args[2] = { (unsigned int)cash, sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQSETCASH), args, 2);
}
void IServerImpl::ReqChangeCash(int delta, unsigned int sessionID) {
    // retail 0x06d8d3c0: ch3 op 0x1c
    const unsigned int args[2] = { (unsigned int)delta, sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQCHANGECASH), args, 2);
}

// === Slots 35-40: base and location ===
void IServerImpl::BaseEnter(unsigned int baseID, unsigned int sessionID) {
    // retail 0x06d8d480: ch3 op 0x07, serializes baseID only
    const unsigned int args[2] = { baseID, sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_ENTERBASE), args, 2);
}
void IServerImpl::BaseExit(unsigned int baseID, unsigned int sessionID) {
    // retail 0x06d8d4c0: ch3 op 0x0d
    const unsigned int args[2] = { baseID, sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_EXITBASE), args, 2);
}
void IServerImpl::LocationEnter(unsigned int locationID, unsigned int sessionID) {
    // retail 0x06d8d400: ch3 op 0x0e
    const unsigned int args[2] = { locationID, sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_ENTERLOCATION), args, 2);
}
void IServerImpl::LocationExit(unsigned int locationID, unsigned int sessionID) {
    // retail 0x06d8d440: ch3 op 0x0f
    const unsigned int args[2] = { locationID, sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_EXITLOCATION), args, 2);
}
void IServerImpl::BaseInfoRequest(unsigned int baseID, unsigned int sessionID, bool full) {
    // retail 0x06d8d500: ch3 op 0x08, serializes baseID and full
    const unsigned int args[3] = { baseID, sessionID, full ? 1u : 0u };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQUESTBASEINFO), args, 3);
}
void IServerImpl::LocationInfoRequest(unsigned int locationID, unsigned int sessionID, bool full) {
    // retail 0x06d8d550: ch3 op 0x09
    const unsigned int args[3] = { locationID, sessionID, full ? 1u : 0u };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQUESTLOCATIONINFO), args, 3);
}

// === Slots 41-46: GF events ===
void IServerImpl::GFObjSelect(unsigned int objectID, unsigned int sessionID) {
    // retail 0x06d8da40: ch3 op 0x13, serializes objectID only
    const unsigned int args[2] = { objectID, sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_GFSELECTOBJECT), args, 2);
}
void IServerImpl::GFGoodVaporized(const GFGoodVaporizedInfo& info, unsigned int sessionID) {
    // retail 0x06d8d650: ch3 op 0x3c, the struct's first three dwords
    const unsigned int args[2] = { reinterpret_cast<unsigned int>(&info), sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_GFGOODVAPORIZED), args, 2);
}
void IServerImpl::MissionResponse(unsigned int offerID, unsigned long offerKind, unsigned char accepted, unsigned int sessionID) {
    // retail 0x06d8da80: ch3 op 0x14
    const unsigned int args[4] = {
        offerID, (unsigned int)offerKind, accepted, sessionID
    };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_MISSIONRESPONSE), args, 4);
}
void IServerImpl::TradeResponse(const unsigned char* data, int size, unsigned int sessionID) {
    // retail 0x06d8dad0: ch3 op 0x27, the blob is copied into the packet
    const unsigned int args[3] = {
        reinterpret_cast<unsigned int>(data), (unsigned int)size, sessionID
    };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_TRADERESPONSE), args, 3);
}
void IServerImpl::GFGoodBuy(const GFGoodBuyInfo& info, unsigned int sessionID) {
    // retail 0x06d8d5a0: ch3 op 0x12, the struct's first four dwords
    const unsigned int args[2] = { reinterpret_cast<unsigned int>(&info), sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_GFGOODBUY), args, 2);
}
void IServerImpl::GFGoodSell(const GFGoodSellInfo& info, unsigned int sessionID) {
    // retail 0x06d8d600: ch3 op 0x11, the struct's first three dwords
    const unsigned int args[2] = { reinterpret_cast<unsigned int>(&info), sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_GFGOODSELL), args, 2);
}

// === Slots 47-51: system and launch ===
void IServerImpl::SystemSwitchOutComplete(unsigned int shipObjectID, unsigned int sessionID) {
    // retail 0x06d8d6a0: ch3 op 0x0b
    const unsigned int args[2] = { shipObjectID, sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_SYSTEM_SWITCH_OUT_COMPLETE), args, 2);
}
void IServerImpl::PlayerLaunch(unsigned int shipID, unsigned int sessionID) {
    // retail 0x06d8da00: ch3 op 0x04
    const unsigned int args[2] = { shipID, sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQUESTLAUNCH), args, 2);
}
void IServerImpl::LaunchComplete(unsigned int baseObjID, unsigned int shipID) {
    // retail 0x06d8d8e0: ch3 op 0x3e, serializes BOTH arguments
    const unsigned int args[2] = { baseObjID, shipID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_LAUNCHCOMPLETE), args, 2);
}
void IServerImpl::JumpInComplete(unsigned int systemID, unsigned int shipID) {
    // retail 0x06d8d930: ch3 op 0x43, serializes BOTH arguments
    const unsigned int args[2] = { systemID, shipID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_JUMPINCOMPLETE), args, 2);
}
void IServerImpl::Hail(unsigned int shipID, unsigned int targetID, unsigned int systemID) {
    // retail 0x06d8d980: ch3 op 0x3f, serializes all three
    const unsigned int args[3] = { shipID, targetID, systemID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_HAIL), args, 3);
}

// === Slots 52-55: SP collisions ===
void IServerImpl::SPObjUpdate(const SPObjUpdateInfo& info, unsigned int sessionID) {
    // retail 0x06d8dc30: ch1 op 0x01 FLPACKET_COMMON_UPDATEOBJECT. The argument struct
    // is NOT the one the IClient sender reads, so this type marshals its own way.
    const unsigned int args[2] = { sessionID, reinterpret_cast<unsigned int>(&info) };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_UPDATEOBJECT), args, 2, RPCMarshalAs<MarshalServerBoundObjUpdate>);
}
void IServerImpl::SPMunitionCollision(const SPMunitionCollisionInfo& info, unsigned int sessionID) {
    // retail 0x06d8d6e0: ch3 op 0x03
    const unsigned int args[2] = { reinterpret_cast<unsigned int>(&info), sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_MUNCOLLISION), args, 2);
}
void IServerImpl::SPBadLandsObjCollision(const SPBadLandsObjCollisionInfo& info, unsigned int sessionID) {
    // retail 0x06d8d760: ch3 op 0x3d
    const unsigned int args[2] = { reinterpret_cast<unsigned int>(&info), sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_BADLANDSOBJCOLLISION), args, 2);
}
void IServerImpl::SPObjCollision(const SPObjCollisionInfo& info, unsigned int sessionID) {
    // retail 0x06d8d7b0: ch3 op 0x0c
    const unsigned int args[2] = { reinterpret_cast<unsigned int>(&info), sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_OBJCOLLISION), args, 2);
}

// === Slots 56-59: SP requests ===
void IServerImpl::SPRequestUseItem(const SPUseItem& info, unsigned int sessionID) {
    // retail 0x06d8ec20: ch3 op 0x40
    const unsigned int args[2] = { reinterpret_cast<unsigned int>(&info), sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQUEST_USE_ITEM), args, 2);
}
void IServerImpl::SPRequestInvincibility(unsigned int shipID, unsigned char invincible,
                            InvincibilityReason reason, unsigned int sessionID) {
    // retail 0x06d8ec80: ch3 op 0x44; the reason and the flag are written as single bytes
    const unsigned int args[4] = {
        shipID, invincible, (unsigned int)reason, sessionID
    };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQINVINCIBILITY), args, 4);
}
void IServerImpl::SaveGame(const CharacterID& charID, const wchar_t* description, unsigned int sessionID) {
    // retail 0x06d8db10: ch3 op 0x1e
    const unsigned int args[3] = {
        reinterpret_cast<unsigned int>(&charID),
        reinterpret_cast<unsigned int>(description), sessionID
    };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_SAVEGAME), args, 3);
}
void IServerImpl::MissionSaveB(unsigned int sessionID, unsigned long missionID) {
    // retail 0x06d8db70: ch3 op 0x45, serializes missionID only
    const unsigned int args[2] = { sessionID, (unsigned int)missionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_MISSIONSAVEB), args, 2);
}

// === Slots 60-63: events and mining ===
void IServerImpl::RequestEvent(int eventType, unsigned int shipID, unsigned int targetID, unsigned int secondID,
                  unsigned long flag, unsigned int sessionID) {
    // retail 0x06d8eaf0: ch3 op 0x31
    const unsigned int args[6] = {
        (unsigned int)eventType, shipID, targetID, secondID, (unsigned int)flag, sessionID
    };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQUEST_EVENT), args, 6);
}
void IServerImpl::RequestCancel(int eventType, unsigned int shipID, unsigned int targetID, unsigned long arg3,
                   unsigned int sessionID) {
    // retail 0x06d8eb60: ch3 op 0x32
    const unsigned int args[5] = {
        (unsigned int)eventType, shipID, targetID, (unsigned int)arg3, sessionID
    };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQUEST_CANCEL), args, 5);
}
void IServerImpl::MineAsteroid(unsigned int systemID, const Vector& position, unsigned int lootID,
                  unsigned int secondaryLoot, unsigned int quantity, unsigned int sessionID) {
    // retail 0x06d8dcf0: ch3 op 0x20
    const unsigned int args[6] = {
        systemID, reinterpret_cast<unsigned int>(&position), lootID,
        secondaryLoot, quantity, sessionID
    };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_MINEASTEROID), args, 6);
}
void IServerImpl::CommComplete(unsigned int senderID, unsigned int receiverID, unsigned int msgID, CommResult result) {
    // retail 0x06d8dd70: ch3 op 0x37
    const unsigned int args[4] = { senderID, receiverID, msgID, (unsigned int)result };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_COMMCOMPLETE), args, 4);
}

// === Slots 64-66 ===
void IServerImpl::RequestCreateShip(unsigned int sessionID) {
    // retail 0x06d8d9d0: ch3 op 0x10, payload 0
    const unsigned int args[1] = { sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQUESTCREATESHIP), args, 1);
}
void IServerImpl::SPScanCargo(const unsigned int& scannerID, const unsigned int& targetID, unsigned int sessionID) {
    // retail 0x06d8ebd0: ch3 op 0x2b, serializes *scannerID and *targetID
    const unsigned int args[3] = {
        reinterpret_cast<unsigned int>(&scannerID),
        reinterpret_cast<unsigned int>(&targetID), sessionID
    };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_CARGOSCAN), args, 3);
}
void IServerImpl::SetManeuver(unsigned int sessionID, const SetManeuverInfo& info) {
    // retail 0x06d8e670: ch3 op 0x2f -- the session comes FIRST in this one
    const unsigned int args[2] = { sessionID, reinterpret_cast<unsigned int>(&info) };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_SETMANEUVER), args, 2);
}

// === Slots 67-70: interface and mission ===
void IServerImpl::InterfaceItemUsed(unsigned int sessionID, unsigned int itemID) {
    // retail 0x06d8d820: ch3 op 0x35, serializes itemID only
    const unsigned int args[2] = { sessionID, itemID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_INTERFACEITEMUSED), args, 2);
}
void IServerImpl::AbortMission(unsigned int sessionID, unsigned int missionID) {
    // retail 0x06d8d8a0: ch3 op 0x41, serializes missionID only
    const unsigned int args[2] = { sessionID, missionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_ABORT_MISSION), args, 2);
}
void IServerImpl::RTCDone(unsigned int sessionID, unsigned int rtcID) {
    // retail 0x06d8d860: ch3 op 0x47, serializes rtcID only
    const unsigned int args[2] = { sessionID, rtcID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_RTCDONE), args, 2);
}
void IServerImpl::SetWeaponGroup(unsigned int sessionID, unsigned char* data, int size) {
    // retail 0x06d8dfb0: ch1 op 0x11. The one buffer-family member that stores the
    // caller's pointer on this side too, so the shared codec is right; the packet is
    // queued with the caller's pointer inside it, as in retail.
    const unsigned int args[3] = {
        sessionID, reinterpret_cast<unsigned int>(data), (unsigned int)size
    };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SET_WEAPON_GROUP), args, 3);
}

// === Slots 71-78: buffer-parameter methods (channel 1) ===
//
// Seven of the eight copy on this side (see MarshalServerBoundBufferCopy). 0x16 and 0x18 copy on
// the IClient side as well and keep the shared codec; the other five use the copying
// marshal. The packet class's destructor frees the block when ownsBuffer is set
// (FUN_06d9b1a0 and siblings).
void IServerImpl::SetVisitedState(unsigned int sessionID, unsigned char* data, int size) {
    // retail 0x06d8e000: ch1 op 0x13, operator_new + REP MOVS
    const unsigned int args[3] = {
        sessionID, reinterpret_cast<unsigned int>(data), (unsigned int)size
    };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SET_VISITED_STATE), args, 3,
                    RPCMarshalAs<MarshalServerBoundBufferCopy<CCommonSetVisitedStatePacket>>);
}
void IServerImpl::RequestBestPath(unsigned int sessionID, unsigned char* data, int size) {
    // retail 0x06d8e080: ch1 op 0x16, copies in both directions
    const unsigned int args[3] = {
        sessionID, reinterpret_cast<unsigned int>(data), (unsigned int)size
    };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_REQUEST_BEST_PATH), args, 3);
}
void IServerImpl::RequestPlayerStats(unsigned int sessionID, unsigned char* data, int size) {
    // retail 0x06d8e100: ch1 op 0x18, copies in both directions
    const unsigned int args[3] = {
        sessionID, reinterpret_cast<unsigned int>(data), (unsigned int)size
    };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_REQUEST_PLAYER_STATS), args, 3);
}
void IServerImpl::PopUpDialog(unsigned int sessionID, unsigned int button) {
    // retail 0x06d8e180: ch1 op 0x1b -- one dword at payload+0x10 and nothing else
    const unsigned int args[2] = { sessionID, button };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_POP_UP_DIALOG), args, 2, RPCMarshalAs<MarshalServerBoundPopUpDialog>);
}
void IServerImpl::RequestGroupPositions(unsigned int sessionID, unsigned char* data, int size) {
    // retail 0x06d8e1c0: ch1 op 0x17, operator_new + REP MOVS
    const unsigned int args[3] = {
        sessionID, reinterpret_cast<unsigned int>(data), (unsigned int)size
    };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_REQUEST_GROUP_POSITIONS), args, 3,
                    RPCMarshalAs<MarshalServerBoundBufferCopy<CCommonRequestGroupPositionsPacket>>);
}
void IServerImpl::SetMissionLog(unsigned int sessionID, unsigned char* data, int size) {
    // retail 0x06d8e240: ch1 op 0x19, operator_new + REP MOVS
    const unsigned int args[3] = {
        sessionID, reinterpret_cast<unsigned int>(data), (unsigned int)size
    };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SET_MISSION_LOG), args, 3,
                    RPCMarshalAs<MarshalServerBoundBufferCopy<CCommonSetMissionLogPacket>>);
}
void IServerImpl::SetInterfaceState(unsigned int sessionID, unsigned char* data, int size) {
    // retail 0x06d8e2c0: ch1 op 0x1c, operator_new + REP MOVS
    const unsigned int args[3] = {
        sessionID, reinterpret_cast<unsigned int>(data), (unsigned int)size
    };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SET_INTERFACE_STATE), args, 3,
                    RPCMarshalAs<MarshalServerBoundBufferCopy<CCommonSetInterfaceStatePacket>>);
}
void IServerImpl::RequestRankLevel(unsigned int sessionID, unsigned char* data, int size) {
    // retail 0x06d8e340: ch1 op 0x1a, operator_new + REP MOVS
    const unsigned int args[3] = {
        sessionID, reinterpret_cast<unsigned int>(data), (unsigned int)size
    };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_REQUEST_RANK_LEVEL), args, 3,
                    RPCMarshalAs<MarshalServerBoundBufferCopy<CCommonRequestRankLevelPacket>>);
}

// === Slots 79-86: trade (all ch1 op 0x12, distinguished by the bitmask at packet+0x20) ===
void IServerImpl::InitiateTrade(unsigned int sessionID, unsigned int targetSessionID) {
    // retail 0x06d8e3c0: subtype 0x01 at packet+0x20, target id at packet+0x28
    (void)sessionID;
    RPCSendTradeToServer(this, PLAYER_TRADE_INITIATE_TRADE, targetSessionID, 0);
}
void IServerImpl::TerminateTrade(unsigned int sessionID, int reason) {
    // retail 0x06d8e410: subtype 0x02, reason at packet+0x24 (MarshalPlayerTrade's a1).
    (void)sessionID;
    RPCSendTradeToServer(this, PLAYER_TRADE_TERMINATE_TRADE, (unsigned int)reason, 0);
}
void IServerImpl::AcceptTrade(unsigned int sessionID, bool accepted) {
    // retail 0x06d8e460: subtype 0x40, the flag BYTE at packet+0x30 and nothing at
    // +0x28 -- the IClient sender writes a target id there, this one does not.
    (void)sessionID;
    RPCSendTradeToServer(this, PLAYER_TRADE_ACCEPT_TRADE, 0, accepted ? 1u : 0u);
}
void IServerImpl::SetTradeMoney(unsigned int sessionID, unsigned long money) {
    // retail 0x06d8e4b0: subtype 0x04, money at packet+0x2c, nothing at +0x28.
    (void)sessionID;
    RPCSendTradeToServer(this, PLAYER_TRADE_SET_TRADE_MONEY, 0, (unsigned int)money);
}
void IServerImpl::AddTradeEquip(unsigned int sessionID, const EquipDesc& equip) {
    // retail 0x06d8e500: subtype 0x08. Reads EquipDesc m_ArchID (+0x04), Count (+0x14),
    // Health (+0x10, FLD/FSTP) and the word Id (+0x02).
    (void)sessionID;
    RPCSendTradeToServer(this, PLAYER_TRADE_ADD_TRADE_EQUIP, 0, reinterpret_cast<unsigned int>(&equip));
}
void IServerImpl::DelTradeEquip(unsigned int sessionID, const EquipDesc& equip) {
    // retail 0x06d8e570: subtype 0x10, the same three minus the float at +0x3c.
    (void)sessionID;
    RPCSendTradeToServer(this, PLAYER_TRADE_DEL_TRADE_EQUIP, 0, reinterpret_cast<unsigned int>(&equip));
}
void IServerImpl::RequestTrade(unsigned int sessionID, unsigned int targetSessionID) {
    // retail 0x06d8e5d0: subtype 0x20, target id at packet+0x28
    (void)sessionID;
    RPCSendTradeToServer(this, PLAYER_TRADE_REQUEST_TRADE, targetSessionID, 0);
}
void IServerImpl::StopTradeRequest(unsigned int sessionID) {
    // retail 0x06d8e620: subtype 0x80; its one argument goes to packet+0x28 -- the only
    // place in the module where a session id reaches the wire. The receiver passes it on
    // instead of its own session id.
    RPCSendTradeToServer(this, PLAYER_TRADE_STOP_TRADE_REQUEST, sessionID, 0);
}

// === Slots 87-92: tail ===
void IServerImpl::ReqDifficultyScale(float scale, unsigned int sessionID) {
    // retail 0x06d8dbf0: ch3 op 0x46, one dword -- a float, read back with FLD
    const unsigned int args[2] = { BitCast<unsigned int>(scale), sessionID };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQDIFFICULTYSCALE), args, 2);
}
// Retail 0x06d8cda0: always zero, never forwarded to Server.dll.
unsigned int IServerImpl::GetServerID() {
    return 0;
}
// Retail 0x06d8cdb0 returns .data:DAT_06dbbbb0, an 8-byte buffer nothing writes, so the
// local server's signature is the empty string.
const char* IServerImpl::GetServerSig() {
    static const char emptySig[8] = {0};
    return emptySig;
}
void IServerImpl::DumpPacketStats(const char* name) {
    // Retail 0x06d8f480: FUN_06d961b0 on the singleton (FUN_06d95e50), not
    // this->m_PacketFactory -- asked afresh (a dump before Startup builds an empty registry) and
    // untested; never forwarded to Server.dll.
    RPCGetPacketFactory()->DumpStats(name);
}
void IServerImpl::Dock(const unsigned int& baseID, const unsigned int& sessionID) {
    // retail 0x06d8dbb0: ch3 op 0x24, serializes *baseID only
    const unsigned int args[2] = {
        reinterpret_cast<unsigned int>(&baseID),
        reinterpret_cast<unsigned int>(&sessionID)
    };
    RPCSendToServer(this, PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_DOCK), args, 2);
}
// Retail 0x06d8f460: tail jump to FUN_06d86150, queuing the packet pointer server-bound.
// Retail quirk: with no connection (before Connect, after Shutdown) the packet is dropped
// silently and never released (leaked); FUN_06d86150's answer is ignored too.
void IServerImpl::PushToServer(CDAPacket* packet) {
    if (g_ServerConnection != nullptr) {
        g_ServerConnection->PushServerBound(packet);
    }
}

// IChatServer::SubmitChat -- retail 0x06d8ecd0 sends ch1 op 0x05 FLPACKET_COMMON_CHATMSG
// through the same packet factory and PushToServer, reached from the IChatServer sub-object.
void IServerImpl::SubmitChat(ChatID senderID, unsigned long size, const void* msgData, ChatID targetID, int systemID) {
    const unsigned int args[5] = {
        senderID.m_ID, (unsigned int)size, reinterpret_cast<unsigned int>(msgData),
        targetID.m_ID, (unsigned int)systemID
    };
    RPCSendToServer(this, PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_CHATMSG), args, 5, RPCMarshalAs<MarshalServerBoundChatMsg>);
}

// === Internal packet handling ===
//
// IServerImpl::HandlePacket (0x06d81170) is the whole server -> client half: channel =
// header >> 16, opcode = header & 0xfff, then a channel-1 switch (op 1..0x1d) or channel-2
// switch (op 1..0x5b). Each case deserializes the payload at packet+0x20 and calls one
// IClient slot (DAT_06dbbcd8), or IChatClient (DAT_06dbbcd4) for channel 1 op 5. The case
// bodies are the Deliver halves in PayloadChannel1.cpp / PayloadChannel2.cpp, selected by
// RPCHandleIncomingPacket. Every path, the default included, releases the packet
// (FUN_06d8f4a0).
void IServerImpl::HandlePacket(CDAPacket* packet) {
    RPCHandleIncomingPacket(packet);
    packet->Release();
}

// Anything outside channel 1 opcodes 1..0x1d and channel 2 opcodes 1..0x5b is dropped.
// The real IClient inside freelancer.exe is at .data:0x06dbbcd8, the chat client at
// .data:0x06dbbcd4.

// ---------------------------------------------------------------------------
// retail IServerImpl::HandlePacket (0x06d81170)
// ---------------------------------------------------------------------------
bool RPCHandleIncomingPacket(CDAPacket* packet) {
    // No packet test. Jump tables: channel 1 at .text:06d83cb0, channel 2 at .text:06d83b44;
    // every slot holding 06d83b1f is the default branch.
    //
    // Every non-default slot of both tables has exactly one deliver in g_CommonPacketCodecs /
    // g_ServerPacketCodecs, and none of the default slots has one (ch1 defaults 3,6,7,9,a,b,c,d;
    // ch2 defaults 9,c,12,18,1b,1c,36,3a,3b,50; 21 + 81 = 102 codecs). A missing codec
    // therefore IS the default branch. Each case calls through the real client untested,
    // so no null test here either.
    const RPCPayloadCodec* codec = RPCFindPayloadCodec(packet->GetChannel(), packet->GetOpcode());
    if (codec == nullptr) {
        return false;
    }
    return codec->deliver(packet, g_RealClient, g_RealChatClient);
}

// ordinal 41, 0x06d84490. HandlePacket's caseD_3 calls it with (packet, the real client,
// 1); the body is beside the CHARACTERINFO codec in PayloadChannel2.cpp.
bool IServerImpl::HandleCharacterInfo(CDAPCharacterInfo* packet, IClient* client, unsigned int clientID) {
    return RPCHandleCharacterInfo(reinterpret_cast<const CDAPacket*>(packet), client, clientID);
}

// ordinal 42, 0x06d84c60. Not called by HandlePacket (caseD_5 inlines the same logic);
// exported only. Body in PayloadChannel2.cpp.
bool IServerImpl::HandleDamageObject(CDAPDamageSpaceObj* packet, IClient* client, unsigned int clientID) {
    return RPCHandleDamageObject(reinterpret_cast<const CDAPacket*>(packet), client, clientID);
}

// ============================================================================
// Special members and the exported singleton.
//
// Retail ??0IServerImpl@@QAE@XZ (0x06d81110) nulls +0x08 and sets the two vptrs;
// ??0IServerImpl@@QAE@ABU0@@Z (0x06d81130) and ??4IServerImpl@@QAEAAU0@ABU0@@Z (0x06d81160)
// copy the packet factory pointer without an AddRef, as the defaulted members do.
// ============================================================================
IServerImpl::IServerImpl() : m_PacketFactory(nullptr) {
}
IServerImpl::IServerImpl(const IServerImpl& other) = default;
IServerImpl& IServerImpl::operator=(const IServerImpl& other) = default;

// .data:Server (0x06dbbd28), export ordinal 113, built by LAB_06d8f1a0 with the default
// constructor's three stores inlined.
IServerImpl g_Server;

// ============================================================================
// Exported functions
// ============================================================================

extern "C" {

// Retail ordinal 112, 0x06d8f1c0.
IServer* __cdecl GetServerInterface() {
    return &g_Server;
}

// Retail ordinal 110, 0x06d8f1d0: .data:0x06dbbd2c (Server + 4).
void* __cdecl GetChatServerInterface() {
    return static_cast<IChatServer*>(&g_Server);
}

// Retail ordinal 111, 0x06d8eeb0: .data:Client, the object Server.dll receives (Startup
// hands it rpclocal's own module path). The proxy is in LocalClientProxy.cpp.
IClient* __cdecl GetClientInterface() {
    return RPCGetClientProxy();
}

// Retail ordinal 109: &DAT_06dbbce0 == Client + 4 -- the IChatClient sub-object of the
// very same instance, one slot wide.
void* __cdecl GetChatClientInterface() {
    return RPCGetChatClientProxy();
}

} // extern "C"

// ============================================================================
// DllMain
// ============================================================================
// Retail 0x06d8ed90: only DLL_PROCESS_ATTACH does anything (store our HMODULE in
// DAT_06dbbccc, DisableThreadLibraryCalls); returns 1. PROCESS_DETACH is a no-op.
BOOL APIENTRY DllMain(HMODULE module, DWORD ulReasonForCall, LPVOID reserved) {
    (void)reserved;
    if (ulReasonForCall == DLL_PROCESS_ATTACH) {
        g_SelfModule = module;              // DAT_06dbbccc
        DisableThreadLibraryCalls(module);
    }
    return TRUE;
}
