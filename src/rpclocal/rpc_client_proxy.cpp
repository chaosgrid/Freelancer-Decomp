// The server-to-client sender of rpclocal: its own IClient and IChatClient, the object that
// Server.dll gets from GetClientInterface. Each of the 126 sender slots turns its typed
// arguments into the retail stack image, serializes it into a packet on channel 1 or 2 and hands
// it to PushToClient.
//
// The payload layouts are in rpc_payloads.h and the Marshal / Deliver pairs of
// rpc_payload_ch1.cpp and rpc_payload_ch2.cpp.
//
// Retail: rpclocal.dll, the Client object (.data:Client 0x06dbbcdc).

#include "rpc_transport.h"
#include "rpc_payloads.h"
#include "rpc_iclient.h"
#include "rpc_iclient_args.h"
#include "server_types.h"
#include "common_reputation.h"  // Costume, by value in SendServerSendComm

#include <cstdint>
#include <cstring>
#include <intrin.h>     // _ReturnAddress, the SENDCOMM frame image

// The outgoing half of the server -> client direction. Retail Server.dll does
// LoadLibraryA(SStartupInfo.ModulePath) + GetProcAddress("GetClientInterface") and gets THIS
// object, because IServerImpl::Startup (0x06d8f1e0) overwrote the first 0x104 bytes of the
// SStartupInfo copy it forwards with rpclocal's own module path. The caller's original path
// (freelancer.exe) is kept in g_CallerModulePath, and Startup (slot 10) loads that one to reach
// the REAL client interface.
//
// Every sender slot mirrors the retail shape: FUN_06d96300(m_PacketFactory /* this+0x08 */,
// channel, opcode, &outPacket), fill the payload from outPacket+0x20, then PushToClient
// (vt+0x24, slot 9). Slot addresses, opcodes and arities are listed in docs/re/rpclocal.md.
//
// The per-type payload layout lives in the Marshal/Deliver pairs of rpc_payload_ch1.cpp /
// rpc_payload_ch2.cpp, whose Marshal side reads the sender's arguments as the retail stack
// image -- one dword per argument slot, a by-reference or pointer argument as its address, a
// by-value Costume as its thirteen dwords. Each slot converts its typed arguments into that
// image (RPCArgAddress / RPCArgPointer / RPCArgFloatBits).

// ---------------------------------------------------------------------------
// IClient's special members are declared out of line (retail rpclocal exports
// ??0IClient@@QAE@XZ and ??4IClient@@QAEAAV0@ABV0@@Z next to the vtable symbol), so every
// module that derives from IClient defines its own; this is rpclocal's.
// ---------------------------------------------------------------------------
IClient::IClient() {
}

IClient::IClient(const IClient& other) {
    (void)other;
}

IClient& IClient::operator=(const IClient& other) {
    (void)other;
    return *this;
}

// ---------------------------------------------------------------------------
// The argument-image conversions. Retail's senders read their arguments straight off their
// own stack frame: a by-reference / pointer argument is the address in that slot, a float is
// its bit pattern. The codecs consume exactly that image.
// ---------------------------------------------------------------------------
template<typename T>
static unsigned int RPCArgAddress(const T& value) {
    return static_cast<unsigned int>(reinterpret_cast<uintptr_t>(&value));
}

static unsigned int RPCArgPointer(const void* value) {
    return static_cast<unsigned int>(reinterpret_cast<uintptr_t>(value));
}

static unsigned int RPCArgFloatBits(const float& value) {
    unsigned int bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

// A Costume by value occupies thirteen argument dwords (0x06d88fc0 pops 0x5c bytes).
static_assert(sizeof(Costume) == 13 * sizeof(unsigned int), "Costume is 13 dwords by value");

// retail .data:0x06dbbd18 -- set by Update (slot 16) the first time it runs while connected,
// cleared by DisconnectClient (slot 17, 06d8f072). Nothing else touches it.
static bool g_ClientPumpStarted = false;
// retail .data:0x06dbbd19 -- the connected byte, shared with IServerImpl; see rpc_transport.h.
bool g_RPCConnected = false;

// retail .data:0x06dbbd0c / 0x06dbbd10 -- the interfaces Startup (slot 10, 0x06d8eed0) gets
// from the real client module; Startup copies them into g_RealClient / g_RealChatClient
// (.data:0x06dbbcd8 / 0x06dbbcd4) and Shutdown (slot 15, 0x06d8ef80) clears only these two.
static IClient* g_CachedRealClient = nullptr;
static IChatClient* g_CachedRealChatClient = nullptr;
// retail .data:0x06dbbd14 -- the module handle from Startup's LoadLibraryA. A module global,
// not a member: the Client object is exactly the two vptrs and the packet factory pointer.
static HMODULE g_RealClientModule = nullptr;
// retail .data:0x06dbbd1c -- the IClient proxy's copy of the CDAConnection pointer: written
// only by Update (FUN_06d88280's answer once connected), read by Update and PushToClient.
// Never cleared: after IServerImpl::Shutdown freed the object it dangles, as in retail (see
// g_RPCConnection in rpc_transport.h).
static CRPCConnection* g_ClientConnection = nullptr;

// ===========================================================================
// CLocalClientProxy -- retail .data:Client, one object with two vtables (IClient at +0x00,
// IChatClient at +0x04), like IServerImpl = IServer + IChatServer. Ctor LAB_06d8ee90; the
// packet factory is this+0x08.
// ===========================================================================
class CLocalClientProxy : public IClient, public IChatClient {
public:
    CLocalClientProxy() : m_PacketFactory(nullptr) {
    }

    // -----------------------------------------------------------------------
    // Sender helpers -- the shape every retail sender slot repeats.
    // -----------------------------------------------------------------------
    void SendPacket(unsigned int channel, unsigned int opcode,
                    const unsigned int* args, unsigned int argCount) {
        // Retail pushes the slot's own first argument to PushToClient.
        SendPacketEx(channel, opcode, argCount > 0 ? args[0] : 0u, args, argCount);
    }

    // As SendPacket, for the senders whose client id is a `const unsigned int&` (args[0] = its
    // address): retail reads the dword through it and hands THAT to PushToClient (e.g.
    // SendServerSetCash 06d8b238). The 21 dereferencing senders are slots 50, 51, 70, 71, 72,
    // 73, 75, 76, 77, 78, 79, 80, 81, 83, 85, 86, 87, 88, 89, 90 and 100. PushToClient never
    // reads the value, so the read is the whole of the difference.
    void SendPacketClientRef(unsigned int channel, unsigned int opcode,
                             const unsigned int* args, unsigned int argCount) {
        const unsigned int clientID = *reinterpret_cast<const unsigned int*>(args[0]);
        SendPacketEx(channel, opcode, clientID, args, argCount);
    }

    // As SendPacket, but with the value retail hands to PushToClient given separately from
    // the dwords the payload codec marshals. FLPACKET_COMMON_PLAYER_TRADE needs that split:
    // its payload starts with a sub-type literal that is not one of the slot's arguments.
    // The packet factory is used untested, as in every retail slot (model 0x06d883a0).
    void SendPacketEx(unsigned int channel, unsigned int opcode, unsigned int pushClientID,
                      const unsigned int* args, unsigned int argCount) {
        CDAPacket* packet = nullptr;
        if (m_PacketFactory->Allocate(channel, opcode, &packet) != 0) {
            return;
        }
        if (!RPCFindPayloadCodec(channel, opcode)->marshal(packet, args, argCount)) {
            packet->Release();
            return;
        }
        PushToClient(pushClientID, packet->AsRaw());
    }

    // Channel 1 opcode 0x12 FLPACKET_COMMON_PLAYER_TRADE carries eight logical messages
    // discriminated by a bitmask in the payload's first dword (packet+0x20); retail's
    // sub-dispatcher inside HandlePacket reads exactly that dword. Each of the eight
    // retail senders writes its own literal there and then serializes only the fields its
    // sub-type needs -- MarshalPlayerTrade replays that, so what it gets here is
    // { subType, arg 2, arg 3 } with the client id kept back for PushToClient.
    void SendTradePacket(unsigned int subtype, const unsigned int* args, unsigned int argCount) {
        unsigned int marshalled[4];
        marshalled[0] = subtype;
        marshalled[1] = 0;
        marshalled[2] = 0;
        marshalled[3] = 0;
        unsigned int count = (argCount > 0) ? (argCount - 1) : 0u;
        if (count > 3) {
            count = 3;
        }
        for (unsigned int i = 0; i < count; ++i) {
            marshalled[i + 1] = args[i + 1];
        }
        SendPacketEx(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_PLAYER_TRADE), (argCount > 0) ? args[0] : 0u, marshalled, count + 1);
    }

    // +0x000  0x06d8b310  ch1 op 0x02  FLPACKET_COMMON_FIREWEAPON
    void SendCommonFireWeapon(unsigned int clientID, const XFireWeaponInfo& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_FIREWEAPON), args, 2);
    }

    // +0x004  0x06d8bbb0  ch1 op 0x08  FLPACKET_COMMON_ACTIVATEEQUIP
    void SendCommonActivateEquip(unsigned int clientID, const XActivateEquip& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_ACTIVATEEQUIP), args, 2);
    }

    // +0x008  0x06d8bc10  ch1 op 0x0e  FLPACKET_COMMON_ACTIVATECRUISE
    void SendCommonActivateCruise(unsigned int clientID, const XActivateCruise& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_ACTIVATECRUISE), args, 2);
    }

    // +0x00c  0x06d8bc60  ch1 op 0x15  FLPACKET_COMMON_ACTIVATETHRUSTERS
    void SendCommonActivateThrusters(unsigned int clientID, const XActivateThrusters& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_ACTIVATETHRUSTERS), args, 2);
    }

    // +0x010  0x06d8bd50  ch1 op 0x04  FLPACKET_COMMON_SETTARGET
    void SendCommonSetTarget(unsigned int clientID, const XSetTarget& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SETTARGET), args, 2);
    }

    // +0x014  0x06d8be10  ch1 op 0x1d  FLPACKET_COMMON_TRACTOROBJECTS
    void SendCommonTractorObjects(unsigned int clientID, const XTractorObjects& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_TRACTOROBJECTS), args, 2);
    }

    // +0x018  0x06d8bcb0  ch1 op 0x0f  FLPACKET_COMMON_GOTRADELANE
    void SendCommonGoTradeLane(unsigned int clientID, const XGoTradelane& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_GOTRADELANE), args, 2);
    }

    // +0x01c  0x06d8bd10  ch1 op 0x10  FLPACKET_COMMON_STOPTRADELANE
    void SendCommonStopTradeLane(unsigned int clientID, unsigned int shipID,
                                 unsigned int tradelaneRing1, unsigned int tradelaneRing2) override {
        const unsigned int args[4] = { clientID, shipID, tradelaneRing1, tradelaneRing2 };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_STOPTRADELANE), args, 4);
    }

    // +0x020  0x06d8bdb0  ch1 op 0x14  FLPACKET_COMMON_JETTISONCARGO
    void SendCommonJettisonCargo(unsigned int clientID, const XJettisonCargo& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_JETTISONCARGO), args, 2);
    }

    // +0x024  0x06d8f080 -- the single outbound enqueue point: FUN_06d85e00(DAT_06dbbd1c /* the
    // CDAConnection */, packet). The client id is never used. Before the pump has fetched the
    // connection (Update, once IServerImpl::Connect set the connected byte) the packet is
    // dropped and never released, as in retail; FUN_06d85e00's answer is discarded. Every type
    // is queued, SET_WEAPON_GROUP 0x11 included.
    void PushToClient(unsigned int clientID, CDAPacket* packet) override {
        (void)clientID;
        if (g_ClientConnection != nullptr) {
            g_ClientConnection->PushClientBound(reinterpret_cast<CDAPacket*>(packet));
        }
    }

    // +0x028  0x06d8eed0. Loads the module path IServerImpl::Startup saved (.data:0x06dbbbc0,
    // i.e. freelancer.exe) on EVERY call, with untested GetProcAddress results; on a load
    // failure the cached interfaces keep whatever they held. Forwards both arguments to the
    // real client's Startup, then builds the packet factory (FUN_06d95e50) and registers channel 2
    // (FUN_06d9bc80), then 1 (FUN_06d9ace0).
    bool Startup(unsigned int maxPlayers, unsigned int port) override {
        typedef IClient* (__cdecl *GetClientInterfaceFn)();
        typedef IChatClient* (__cdecl *GetChatClientInterfaceFn)();

        g_RealClientModule = LoadLibraryA(g_CallerModulePath);
        if (g_RealClientModule != nullptr) {
            GetClientInterfaceFn getClient =
                (GetClientInterfaceFn)GetProcAddress(g_RealClientModule, "GetClientInterface");
            g_CachedRealClient = getClient();
            GetChatClientInterfaceFn getChat =
                (GetChatClientInterfaceFn)GetProcAddress(g_RealClientModule, "GetChatClientInterface");
            g_CachedRealChatClient = getChat();
        }
        if (g_CachedRealClient == nullptr) {
            return false;
        }
        g_RealChatClient = g_CachedRealChatClient;
        g_RealClient = g_CachedRealClient;
        if (!g_RealClient->Startup(maxPlayers, port)) {
            return false;
        }
        m_PacketFactory = RPCGetPacketFactory();
        if (m_PacketFactory == nullptr) {
            return false;
        }
        if (RPCRegisterServerPackets(m_PacketFactory) != 0) {
            return false;
        }
        if (RPCRegisterCommonPackets(m_PacketFactory) != 0) {
            return false;
        }
        return true;
    }

    // +0x02c  0x06d8eae0 -- an empty body, shared with IServer's GetServerStats / OnConnect /
    // SetActiveConnection. Incoming ch2 op 0x01 FLPACKET_SERVER_CONNECTRESPONSE is delivered to
    // THIS slot by IServerImpl::HandlePacket, and retail does nothing with it.
    void OnConnect(unsigned int clientID) override {
        (void)clientID;
    }

    // +0x030  0x06d883a0  ch2 op 0x02  FLPACKET_SERVER_LOGINRESPONSE
    void SendServerLoginResponse(unsigned int clientID, const unsigned char& status) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(status) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_LOGINRESPONSE), args, 2);
    }

    // +0x034  0x06d89890  ch2 op 0x03  FLPACKET_SERVER_CHARACTERINFO
    void SendServerCharacterInfo(unsigned int clientID, const CCharacterSet& characters) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(characters) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CHARACTERINFO), args, 2);
    }

    // +0x038  0x06d8a030  ch2 op 0x08  FLPACKET_SERVER_CHARSELECTVERIFIED
    void SendServerCharSelectVerified(unsigned int clientID,
                                      const ServerCharSelectVerifiedInfo& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CHARSELECTVERIFIED), args, 2);
    }

    // +0x03c  0x06d8ef80. The cached client is used untested. The published copies
    // g_RealClient / g_RealChatClient and the two pump flags are NOT touched.
    void Shutdown() override {
        g_CachedRealClient->Shutdown();
        if (g_RealClientModule != nullptr) {
            FreeLibrary(g_RealClientModule);
            g_RealClientModule = nullptr;
            g_CachedRealChatClient = nullptr;
        }
        g_CachedRealClient = nullptr;
    }

    // +0x040  0x06d8efc0 -- the client-side pump, called by IServerImpl::Update (06d8f448).
    // Once connected, the first call creates the connection (FUN_06d88280, no Start) and,
    // when the packet factory exists, sends CONNECTRESPONSE with value 1; every connected call
    // then drains the server-bound queue (FUN_06d86580 pop, FUN_06d86a70 dispatch).
    // FUN_06d86a70 releases the packet itself at its common exit; RPCDispatchToServer does
    // not, so the Release sits after the call here.
    int Update() override {
        if (!g_ClientPumpStarted) {
            if (!g_RPCConnected) {
                return 1;
            }
            g_ClientConnection = RPCCreateConnection();
            g_ClientPumpStarted = true;
            // No packet factory (Startup has not run): no CONNECTRESPONSE; the drain below still
            // runs.
            if (m_PacketFactory != nullptr) {
                const unsigned int noArgs[1] = { 0 };
                SendPacketEx(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CONNECTRESPONSE), 1u, noArgs, 0);
            }
        }
        if (!g_RPCConnected) {
            return 1;
        }
        // The connection is used untested; PopServerBound answers null for a missing or
        // empty queue. The pointer is re-read for every pop.
        CDAPacket* packet = g_ClientConnection->PopServerBound();
        while (packet != nullptr) {
            RPCDispatchToServer(packet, 1u);
            packet->Release();
            packet = g_ClientConnection->PopServerBound();
        }
        return 1;
    }

    // +0x044  0x06d8f070.
    void DisconnectClient(unsigned int clientID) override {
        (void)clientID;
        g_ClientPumpStarted = false;
        g_RPCConnected = false;
    }

    // +0x048  0x06d8f0a0. Always 0.
    unsigned int GetSendQSize(unsigned int clientID) override {
        (void)clientID;
        return 0;
    }

    // +0x04c  0x06d8f0a0 -- literally the same code as GetSendQSize. Always 0.
    unsigned int GetSendQBytes(unsigned int clientID) override {
        (void)clientID;
        return 0;
    }

    // +0x050  0x06d8f0b0. Always 0.0.
    double GetLinkSaturation(unsigned int clientID) override {
        (void)clientID;
        return 0.0;
    }

    // +0x054  0x06d883e0  ch2 op 0x23  FLPACKET_SERVER_SETSHIPARCH
    void SendServerSetShipArch(unsigned int clientID, unsigned int shipArchID) override {
        const unsigned int args[2] = { clientID, shipArchID };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETSHIPARCH), args, 2);
    }

    // +0x058  0x06d88420  ch2 op 0x49  FLPACKET_SERVER_SETHULLSTATUS
    // The codec copies the argument slot's bits.
    void SendServerSetHullStatus(unsigned int clientID, float hullStatus) override {
        const unsigned int args[2] = { clientID, RPCArgFloatBits(hullStatus) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETHULLSTATUS), args, 2);
    }

    // +0x05c  0x06d88460  ch2 op 0x48  FLPACKET_SERVER_SETCOLLISIONGROUPS
    void SendServerSetCollisionGroups(unsigned int clientID,
                                      const std::list<CollisionGroupDesc>& groups) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(groups) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETCOLLISIONGROUPS), args, 2);
    }

    // +0x060  0x06d884a0  ch2 op 0x24  FLPACKET_SERVER_SETEQUIPMENT
    void SendServerSetEquipment(unsigned int clientID, const EquipDescVector& equipment) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(equipment) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETEQUIPMENT), args, 2);
    }

    // +0x064  0x06d88530  ch2 op 0x25  FLPACKET_SERVER_SETCARGO
    void SendServerSetCargo(unsigned int clientID, const EquipDescVector& cargo) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(cargo) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETCARGO), args, 2);
    }

    // +0x068  0x06d885c0  ch2 op 0x2e  FLPACKET_SERVER_SETADDITEM
    void SendServerSetAddItem(unsigned int clientID, int addResult, const EquipDesc& item) override {
        const unsigned int args[3] = { clientID, static_cast<unsigned int>(addResult),
                                       RPCArgAddress(item) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETADDITEM), args, 3);
    }

    // +0x06c  0x06d88670  ch2 op 0x2f  FLPACKET_SERVER_SETREMOVEITEM
    void SendServerSetRemoveItem(unsigned int clientID, int removeResult, unsigned short itemID,
                                 int count) override {
        const unsigned int args[4] = { clientID, static_cast<unsigned int>(removeResult),
                                       static_cast<unsigned int>(itemID),
                                       static_cast<unsigned int>(count) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETREMOVEITEM), args, 4);
    }

    // +0x070  0x06d886d0  ch2 op 0x0d  FLPACKET_SERVER_SETSTARTROOM
    void SendServerSetStartRoom(unsigned int clientID, unsigned int baseID, unsigned int roomID) override {
        const unsigned int args[3] = { clientID, baseID, roomID };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETSTARTROOM), args, 3);
    }

    // +0x074  0x06d88720  ch2 op 0x15  FLPACKET_SERVER_GFDESTROYCHARACTER
    void SendServerGFDestroyCharacter(unsigned int clientID, unsigned int roomID, unsigned int key) override {
        const unsigned int args[3] = { clientID, roomID, key };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFDESTROYCHARACTER), args, 3);
    }

    // +0x078  0x06d88770  ch2 op 0x26  FLPACKET_SERVER_GFUPDATECHAR
    void SendServerGFUpdateChar(unsigned int clientID, const unsigned char* data, unsigned int size) override {
        const unsigned int args[3] = { clientID, RPCArgPointer(data), size };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFUPDATECHAR), args, 3);
    }

    // +0x07c  0x06d887c0  ch2 op 0x0f  FLPACKET_SERVER_GFCOMPLETECHARLIST
    void SendServerGFCompleteCharList(unsigned int clientID, unsigned int roomID) override {
        const unsigned int args[2] = { clientID, roomID };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETECHARLIST), args, 2);
    }

    // +0x080  0x06d88800  ch2 op 0x1a  FLPACKET_SERVER_GFSCRIPTBEHAVIOR
    void SendServerGFScriptBehavior(unsigned int clientID, const unsigned char* data, unsigned int size) override {
        const unsigned int args[3] = { clientID, RPCArgPointer(data), size };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFSCRIPTBEHAVIOR), args, 3);
    }

    // +0x084  0x06d88850  ch2 op 0x17  FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR
    void SendServerGFDestroyScriptBehavior(unsigned int clientID, unsigned int roomID,
                                           unsigned int behaviorID) override {
        const unsigned int args[3] = { clientID, roomID, behaviorID };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR), args, 3);
    }

    // +0x088  0x06d888a0  ch2 op 0x11  FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST
    void SendServerGFCompleteScriptBehaviorList(unsigned int clientID, unsigned int roomID) override {
        const unsigned int args[2] = { clientID, roomID };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST), args, 2);
    }

    // +0x08c  0x06d888e0  ch2 op 0x1f  FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT
    void SendServerGFUpdateAmbientScript(unsigned int clientID, const unsigned char* data,
                                         unsigned int size) override {
        const unsigned int args[3] = { clientID, RPCArgPointer(data), size };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT), args, 3);
    }

    // +0x090  0x06d88930  ch2 op 0x19  FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT
    void SendServerGFDestroyAmbientScript(unsigned int clientID, unsigned int roomID, unsigned int key) override {
        const unsigned int args[3] = { clientID, roomID, key };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT), args, 3);
    }

    // +0x094  0x06d88980  ch2 op 0x13  FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST
    void SendServerGFCompleteAmbientScriptList(unsigned int clientID, unsigned int roomID) override {
        const unsigned int args[2] = { clientID, roomID };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST), args, 2);
    }

    // +0x098  0x06d889c0  ch2 op 0x16  FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER
    void SendServerGFDestroyMissionComputer(unsigned int clientID, unsigned int baseID, unsigned int key) override {
        const unsigned int args[3] = { clientID, baseID, key };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER), args, 3);
    }

    // +0x09c  0x06d88a10  ch2 op 0x1d  FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER
    void SendServerGFUpdateMissionComputer(unsigned int clientID, const unsigned char* data,
                                           unsigned int size) override {
        const unsigned int args[3] = { clientID, RPCArgPointer(data), size };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER), args, 3);
    }

    // +0x0a0  0x06d88a60  ch2 op 0x10  FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST
    void SendServerGFCompleteMissionComputerList(unsigned int clientID, unsigned int baseID) override {
        const unsigned int args[2] = { clientID, baseID };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST), args, 2);
    }

    // +0x0a4  0x06d88aa0  ch2 op 0x20  FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE
    void SendServerGFMissionVendorAcceptance(unsigned int clientID, const unsigned char* data,
                                             unsigned int size) override {
        const unsigned int args[3] = { clientID, RPCArgPointer(data), size };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE), args, 3);
    }

    // +0x0a8  0x06d88af0  ch2 op 0x5a  FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY
    void SendServerGFMissionVendorWhyEmpty(unsigned int clientID, unsigned int reason) override {
        const unsigned int args[2] = { clientID, reason };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY), args, 2);
    }

    // +0x0ac  0x06d88b30  ch2 op 0x14  FLPACKET_SERVER_GFDESTROYNEWSBROADCAST
    void SendServerGFDestroyNewsBroadcast(unsigned int clientID, unsigned int baseID, unsigned int key) override {
        const unsigned int args[3] = { clientID, baseID, key };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFDESTROYNEWSBROADCAST), args, 3);
    }

    // +0x0b0  0x06d88b80  ch2 op 0x1e  FLPACKET_SERVER_GFUPDATENEWSBROADCAST
    void SendServerGFUpdateNewsBroadcast(unsigned int clientID, const unsigned char* data,
                                         unsigned int size) override {
        const unsigned int args[3] = { clientID, RPCArgPointer(data), size };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFUPDATENEWSBROADCAST), args, 3);
    }

    // +0x0b4  0x06d88bd0  ch2 op 0x0e  FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST
    void SendServerGFCompleteNewsBroadcastList(unsigned int clientID, unsigned int baseID) override {
        const unsigned int args[2] = { clientID, baseID };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST), args, 2);
    }

    // +0x0b8  0x06d89190  ch2 op 0x42  FLPACKET_SERVER_CREATESOLAR
    void SendServerCreateSolar(unsigned int clientID, const CSolarCreateInfo& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CREATESOLAR), args, 2);
    }

    // +0x0bc  0x06d89410  ch2 op 0x04  FLPACKET_SERVER_CREATESHIP
    void SendServerCreateShip(unsigned int clientID, const CShipCreateInfo& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CREATESHIP), args, 2);
    }

    // +0x0c0  0x06d8aae0  ch2 op 0x28  FLPACKET_SERVER_CREATELOOT
    void SendServerCreateLoot(unsigned int clientID, const FServerCreateLootRequest& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CREATELOOT), args, 2);
    }

    // +0x0c4  0x06d8a180  ch2 op 0x2c  FLPACKET_SERVER_CREATEMINE
    void SendServerCreateMine(unsigned int clientID, const FServerCreateProjectileInfo& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CREATEMINE), args, 2);
    }

    // +0x0c8  0x06d8a730  ch2 op 0x37  FLPACKET_SERVER_CREATEGUIDED
    void SendServerCreateGuided(const unsigned int& clientID, const FServerCreateGuidedInfo& info) override {
        const unsigned int args[2] = { RPCArgAddress(clientID), RPCArgAddress(info) };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CREATEGUIDED), args, 2);
    }

    // +0x0cc  0x06d8a270  ch2 op 0x2d  FLPACKET_SERVER_CREATECOUNTER
    // clientID by reference (06d8a34a).
    void SendServerCreateCounter(const unsigned int& clientID,
                                 const FServerCreateProjectileInfo& info) override {
        const unsigned int args[2] = { RPCArgAddress(clientID), RPCArgAddress(info) };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CREATECOUNTER), args, 2);
    }

    // +0x0d0  0x06d8a360  ch2 op 0x31  FLPACKET_SERVER_EXPLODEASTEROIDMINE
    void SendServerExplodeAsteroidMine(unsigned int clientID, const FMineExplosion& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_EXPLODEASTEROIDMINE), args, 2);
    }

    // +0x0d4  0x06d8a800  ch2 op 0x4a  FLPACKET_SERVER_SETGUIDEDTARGET
    void SendServerSetGuidedTarget(unsigned int clientID, unsigned int guidedID, unsigned int targetID,
                                   unsigned short targetSubObjID) override {
        const unsigned int args[4] = { clientID, guidedID, targetID,
                                       static_cast<unsigned int>(targetSubObjID) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETGUIDEDTARGET), args, 4);
    }

    // +0x0d8  0x06d897c0  ch1 op 0x01  FLPACKET_COMMON_UPDATEOBJECT
    void SendCommonUpdateObject(unsigned int clientID, const CommonUpdateObjectInfo& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_UPDATEOBJECT), args, 2);
    }

    // +0x0dc  0x06d89140  ch2 op 0x06  FLPACKET_SERVER_DESTROYOBJECT
    void SendServerDestroyObject(unsigned int clientID, const ServerDestroyObjectInfo& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_DESTROYOBJECT), args, 2);
    }

    // +0x0e0  0x06d89770  ch2 op 0x0a  FLPACKET_SERVER_ACTIVATEOBJECT
    void SendServerActivateObject(unsigned int clientID, const PayloadServerActivateObject& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_ACTIVATEOBJECT), args, 2);
    }

    // +0x0e4  0x06d8a860  ch2 op 0x21  FLPACKET_SERVER_SYSTEM_SWITCH_OUT
    void SendServerSystemSwitchOut(unsigned int clientID, const ServerSystemSwitchOutInfo& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SYSTEM_SWITCH_OUT), args, 2);
    }

    // +0x0e8  0x06d8a8b0  ch2 op 0x22  FLPACKET_SERVER_SYSTEM_SWITCH_IN
    void SendServerSystemSwitchIn(unsigned int clientID, const PayloadServerSystemSwitchIn& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SYSTEM_SWITCH_IN), args, 2);
    }

    // +0x0ec  0x06d8a990  ch2 op 0x0b  FLPACKET_SERVER_LAND
    void SendServerLand(unsigned int clientID, const ServerLandInfo& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_LAND), args, 2);
    }

    // +0x0f0  0x06d8a080  ch2 op 0x07  FLPACKET_SERVER_LAUNCH
    void SendServerLaunch(unsigned int clientID, const ServerLaunchInfo& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_LAUNCH), args, 2);
    }

    // +0x0f4  0x06d8a130  ch2 op 0x27  FLPACKET_SERVER_REQUESTCREATESHIPRESP
    // The codec keeps the argument slot's low byte (06d8a158).
    void SendServerRequestCreateShipResp(unsigned int clientID, bool success, unsigned int shipID) override {
        const unsigned int args[3] = { clientID, success ? 1u : 0u, shipID };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_REQUESTCREATESHIPRESP), args, 3);
    }

    // +0x0f8  0x06d8aa40  ch2 op 0x32  FLPACKET_SERVER_REQUESTSPACESCRIPT
    void SendServerRequestSpaceScript(unsigned int clientID, const ServerRequestSpaceScriptInfo& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_REQUESTSPACESCRIPT), args, 2);
    }

    // +0x0fc  0x06d88c10  ch2 op 0x05  FLPACKET_SERVER_DAMAGEOBJECT
    void SendServerDamageObject(unsigned int clientID, unsigned int objectID, const DamageList& damage) override {
        const unsigned int args[3] = { clientID, objectID, RPCArgAddress(damage) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_DAMAGEOBJECT), args, 3);
    }

    // +0x100  0x06d88c60  ch2 op 0x38  FLPACKET_SERVER_ITEMTRACTORED
    void SendServerItemTractored(unsigned int clientID, const PayloadServerItemTractored& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_ITEMTRACTORED), args, 2);
    }

    // +0x104  0x06d88cc0  ch2 op 0x51  FLPACKET_SERVER_USE_ITEM
    void SendServerUseItem(unsigned int clientID, const PayloadServerUseItem& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_USE_ITEM), args, 2);
    }

    // +0x108  0x06d88d70  ch2 op 0x29  FLPACKET_SERVER_SETREPUTATION
    void SendServerSetReputation(unsigned int clientID, const ServerSetReputationInfo& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETREPUTATION), args, 2);
    }

    // +0x10c  0x06d88f70  ch2 op 0x2a  FLPACKET_SERVER_ADJUSTATTITUDE
    void SendServerAdjustAttitude(unsigned int clientID, const PayloadServerAdjustAttitude& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_ADJUSTATTITUDE), args, 2);
    }

    // +0x110  0x06d88fc0  ch2 op 0x4f  FLPACKET_SERVER_SENDCOMM
    // MarshalSendComm reads the retail frame image (RPCSendCommFrameDword): the 23
    // argument dwords exactly as they sit on retail's stack -- clientID,
    // senderID, receiverID, voiceID, the thirteen dwords of the by-value Costume, captionIDs,
    // textIDs, textCount, permutationIDs, duration's bits, the bool's slot -- plus the one other dword
    // retail's Ids loop can reach in this frame: the return address into the caller.
    void SendServerSendComm(unsigned int clientID, unsigned int senderID, unsigned int receiverID,
                            unsigned int voiceID, Costume commCostume, unsigned int captionIDs,
                            const unsigned int* textIDs, int textCount, unsigned int permutationIDs,
                            float duration, bool receiverIsOwnShip) override {
        unsigned int args[24];
        args[0] = clientID;
        args[1] = senderID;
        args[2] = receiverID;
        args[3] = voiceID;
        std::memcpy(&args[4], &commCostume, sizeof(Costume));      // args[4..16]
        args[17] = captionIDs;
        args[18] = RPCArgPointer(textIDs);
        args[19] = static_cast<unsigned int>(textCount);
        args[20] = permutationIDs;
        args[21] = RPCArgFloatBits(duration);
        // The sender keeps one byte of this slot (06d890db); a bool argument is 0 or 1.
        args[22] = receiverIsOwnShip ? 1u : 0u;
        args[23] = (unsigned int)(uintptr_t)_ReturnAddress();
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SENDCOMM), args, 24);
    }

    // +0x114  0x06d89100  ch2 op 0x56  FLPACKET_SERVER_SENDNNMESSAGE
    void SendServerSendNNMessage(unsigned int clientID, unsigned int messageID) override {
        const unsigned int args[2] = { clientID, messageID };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SENDNNMESSAGE), args, 2);
    }

    // +0x118  0x06d8af60  ch2 op 0x45  FLPACKET_SERVER_SET_MISSION_MESSAGE
    void SendServerSetMissionMessage(const unsigned int& clientID, const SetMissionMessageInfo& message) override {
        const unsigned int args[2] = { RPCArgAddress(clientID), RPCArgAddress(message) };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SET_MISSION_MESSAGE), args, 2);
    }

    // +0x11c  0x06d8ad90  ch2 op 0x34  FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE
    void SendServerReplaceMissionObjective(const unsigned int& clientID,
                                           const ServerReplaceMissionObjectiveInfo& info) override {
        const unsigned int args[2] = { RPCArgAddress(clientID), RPCArgAddress(info) };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE), args, 2);
    }

    // +0x120  0x06d8b020  ch2 op 0x35  FLPACKET_SERVER_SETMISSIONOBJECTIVES
    // The client id is read through its reference (.text:06d8b1f3).
    void SendServerSetMissionObjectives(const unsigned int& clientID,
                                        const ServerSetMissionObjectivesInfo& info) override {
        const unsigned int args[2] = { RPCArgAddress(clientID), RPCArgAddress(info) };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETMISSIONOBJECTIVES), args, 2);
    }

    // +0x124  0x06d8ac40  ch2 op 0x33  FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE
    void SendServerSetMissionObjectiveState(const unsigned int& clientID,
                                            const ServerMissionObjectiveStateInfo& info) override {
        const unsigned int args[2] = { RPCArgAddress(clientID), RPCArgAddress(info) };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE), args, 2);
    }

    // +0x128  0x06d8aca0  ch2 op 0x5b  FLPACKET_SERVER_MISSIONSAVEA
    void SendServerMissionSaveA(unsigned int clientID, unsigned long missionID) override {
        const unsigned int args[2] = { clientID, static_cast<unsigned int>(missionID) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_MISSIONSAVEA), args, 2);
    }

    // +0x12c  0x06d8ace0  ch2 op 0x46  FLPACKET_SERVER_MARKOBJ
    void SendServerMarkObj(const unsigned int& clientID, unsigned int objectID, int markType) override {
        const unsigned int args[3] = { RPCArgAddress(clientID), objectID,
                                       static_cast<unsigned int>(markType) };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_MARKOBJ), args, 3);
    }

    // +0x130  0x06d8ad30  ch2 op 0x47  FLPACKET_SERVER_CFGINTERFACENOTIFICATION
    void SendServerCfgInterfaceNotification(const unsigned int& clientID,
                                            const PayloadServerCfgInterfaceNotification& info) override {
        const unsigned int args[2] = { RPCArgAddress(clientID), RPCArgAddress(info) };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CFGINTERFACENOTIFICATION), args, 2);
    }

    // +0x134  0x06d8b210  ch2 op 0x30  FLPACKET_SERVER_SETCASH
    void SendServerSetCash(const unsigned int& clientID, int cash) override {
        const unsigned int args[2] = { RPCArgAddress(clientID), static_cast<unsigned int>(cash) };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETCASH), args, 2);
    }

    // +0x138  0x06d8b250  ch2 op 0x3e  FLPACKET_SERVER_SETNUMKILLS
    void SendServerSetNumKills(const unsigned int& clientID, int numKills) override {
        const unsigned int args[2] = { RPCArgAddress(clientID), static_cast<unsigned int>(numKills) };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETNUMKILLS), args, 2);
    }

    // +0x13c  0x06d8b290  ch2 op 0x3f  FLPACKET_SERVER_SETMISSIONSUCCESSES
    void SendServerSetMissionSuccesses(const unsigned int& clientID, int numSuccesses) override {
        const unsigned int args[2] = { RPCArgAddress(clientID), static_cast<unsigned int>(numSuccesses) };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETMISSIONSUCCESSES), args, 2);
    }

    // +0x140  0x06d8b2d0  ch2 op 0x40  FLPACKET_SERVER_SETMISSIONFAILURES
    void SendServerSetMissionFailures(const unsigned int& clientID, int numFailures) override {
        const unsigned int args[2] = { RPCArgAddress(clientID), static_cast<unsigned int>(numFailures) };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETMISSIONFAILURES), args, 2);
    }

    // +0x144  0x06d8a3c0  ch2 op 0x4d  FLPACKET_SERVER_LOADHINT
    void SendServerLoadHint(const unsigned int& clientID, BaseHint* hint) override {
        const unsigned int args[2] = { RPCArgAddress(clientID), RPCArgPointer(hint) };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_LOADHINT), args, 2);
    }

    // +0x148  0x06d8a5c0  ch2 op 0x2b  FLPACKET_SERVER_SETGROUPFEELINGS
    void SendServerSetGroupFeelings(unsigned int clientID, const ServerSetGroupFeelingsInfo& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETGROUPFEELINGS), args, 2);
    }

    // +0x14c  0x06d8a9e0  ch2 op 0x44  FLPACKET_SERVER_REQUEST_RETURNED
    void SendServerRequestReturned(const unsigned int& clientID, unsigned int shipID, int requestType,
                                   int response, int extra) override {
        const unsigned int args[5] = { RPCArgAddress(clientID), shipID,
                                       static_cast<unsigned int>(requestType),
                                       static_cast<unsigned int>(response),
                                       static_cast<unsigned int>(extra) };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_REQUEST_RETURNED), args, 5);
    }

    // +0x150  0x06d8bfe0  ch2 op 0x3c  FLPACKET_SERVER_REPAIROBJECT
    void SendServerRepairObject(unsigned int clientID, const ServerRepairObjectInfo& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_REPAIROBJECT), args, 2);
    }

    // +0x154  0x06d8c040  ch2 op 0x3d  FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE
    void SendServerRemoteObjectCargoUpdate(const unsigned int& clientID, unsigned int objectID,
                                           const EquipDescVector& cargo, unsigned char flag) override {
        const unsigned int args[4] = { RPCArgAddress(clientID), objectID, RPCArgAddress(cargo),
                                       static_cast<unsigned int>(flag) };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE), args, 4);
    }

    // +0x158  0x06d8c0f0  ch2 op 0x55  FLPACKET_SERVER_OBJECTCARGOUPDATE
    void SendServerObjectCargoUpdate(const unsigned int& clientID, unsigned int objectID,
                                     const EquipDesc& item) override {
        const unsigned int args[3] = { RPCArgAddress(clientID), objectID, RPCArgAddress(item) };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_OBJECTCARGOUPDATE), args, 3);
    }

    // +0x15c  0x06d8c170  ch2 op 0x41  FLPACKET_SERVER_BURNFUSE
    void SendServerBurnFuse(const unsigned int& clientID, const ServerBurnFuseInfo& info) override {
        const unsigned int args[2] = { RPCArgAddress(clientID), RPCArgAddress(info) };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_BURNFUSE), args, 2);
    }

    // +0x160  0x06d8ae90  ch2 op 0x4b  FLPACKET_SERVER_SET_CAMERA
    void SendServerSetCamera(const unsigned int& clientID, const PayloadServerSetCamera& info) override {
        const unsigned int args[2] = { RPCArgAddress(clientID), RPCArgAddress(info) };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SET_CAMERA), args, 2);
    }

    // +0x164  0x06d8af20  ch2 op 0x4c  FLPACKET_SERVER_REVERT_CAMERA
    void SendServerRevertCamera(const unsigned int& clientID) override {
        const unsigned int args[1] = { RPCArgAddress(clientID) };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_REVERT_CAMERA), args, 1);
    }

    // +0x168  0x06d8ae50  ch2 op 0x43  FLPACKET_SERVER_SET_STORY_CUE
    void SendServerSetStoryCue(const unsigned int& clientID, const unsigned int& cueID) override {
        const unsigned int args[2] = { RPCArgAddress(clientID), RPCArgAddress(cueID) };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SET_STORY_CUE), args, 2);
    }

    // +0x16c  0x06d8b4f0  ch1 op 0x11  FLPACKET_COMMON_SET_WEAPON_GROUP
    void SendCommonSetWeaponGroup(unsigned int clientID, const unsigned char* data, unsigned int size) override {
        const unsigned int args[3] = { clientID, RPCArgPointer(data), size };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SET_WEAPON_GROUP), args, 3);
    }

    // +0x170  0x06d8b540  ch1 op 0x13  FLPACKET_COMMON_SET_VISITED_STATE
    void SendCommonSetVisitedState(unsigned int clientID, unsigned char* data, unsigned int size) override {
        const unsigned int args[3] = { clientID, RPCArgPointer(data), size };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SET_VISITED_STATE), args, 3);
    }

    // +0x174  0x06d8b590  ch1 op 0x16  FLPACKET_COMMON_REQUEST_BEST_PATH
    void SendCommonRequestBestPath(unsigned int clientID, const unsigned char* data, unsigned int size) override {
        const unsigned int args[3] = { clientID, RPCArgPointer(data), size };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_REQUEST_BEST_PATH), args, 3);
    }

    // +0x178  0x06d8b610  ch1 op 0x18  FLPACKET_COMMON_REQUEST_PLAYER_STATS
    void SendCommonRequestPlayerStats(unsigned int clientID, const unsigned char* data, unsigned int size) override {
        const unsigned int args[3] = { clientID, RPCArgPointer(data), size };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_REQUEST_PLAYER_STATS), args, 3);
    }

    // +0x17c  0x06d8b690  ch1 op 0x1b  FLPACKET_COMMON_POP_UP_DIALOG
    void SendCommonPopUpDialog(unsigned int clientID, const FmtStr& title, const FmtStr& text,
                               unsigned int buttons) override {
        const unsigned int args[4] = { clientID, RPCArgAddress(title), RPCArgAddress(text), buttons };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_POP_UP_DIALOG), args, 4);
    }

    // +0x180  0x06d8b7a0  ch1 op 0x17  FLPACKET_COMMON_REQUEST_GROUP_POSITIONS
    void SendCommonRequestGroupPositions(unsigned int clientID, unsigned char* data, unsigned int size) override {
        const unsigned int args[3] = { clientID, RPCArgPointer(data), size };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_REQUEST_GROUP_POSITIONS), args, 3);
    }

    // +0x184  0x06d8b7f0  ch1 op 0x19  FLPACKET_COMMON_SET_MISSION_LOG
    void SendCommonSetMissionLog(unsigned int clientID, unsigned char* data, unsigned int size) override {
        const unsigned int args[3] = { clientID, RPCArgPointer(data), size };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SET_MISSION_LOG), args, 3);
    }

    // +0x188  0x06d8b840  ch1 op 0x1c  FLPACKET_COMMON_SET_INTERFACE_STATE
    void SendCommonSetInterfaceState(unsigned int clientID, unsigned char* data, unsigned int size) override {
        const unsigned int args[3] = { clientID, RPCArgPointer(data), size };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SET_INTERFACE_STATE), args, 3);
    }

    // +0x18c  0x06d8b890  ch1 op 0x1a  FLPACKET_COMMON_REQUEST_RANK_LEVEL
    void SendCommonRequestRankLevel(unsigned int clientID, unsigned char* data, unsigned int size) override {
        const unsigned int args[3] = { clientID, RPCArgPointer(data), size };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_REQUEST_RANK_LEVEL), args, 3);
    }

    // +0x190  0x06d8a480  ch2 op 0x4e  FLPACKET_SERVER_SETDIRECTIVE
    // clientID by reference (06d8a5a2).
    void SendServerSetDirective(const unsigned int& clientID, const PayloadServerSetDirective& info) override {
        const unsigned int args[2] = { RPCArgAddress(clientID), RPCArgAddress(info) };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETDIRECTIVE), args, 2);
    }

    // +0x194  0x06d8b8e0  ch1 op 0x12  FLPACKET_COMMON_PLAYER_TRADE, sub-type 0x01
    void SendCommonPlayerTradeInitiateTrade(unsigned int clientID, unsigned int shipID) override {
        const unsigned int args[2] = { clientID, shipID };
        SendTradePacket(PLAYER_TRADE_INITIATE_TRADE, args, 2);
    }

    // +0x198  0x06d8b980  ch1 op 0x12  FLPACKET_COMMON_PLAYER_TRADE, sub-type 0x02
    void SendCommonPlayerTradeTerminateTrade(unsigned int clientID, int reason) override {
        const unsigned int args[2] = { clientID, static_cast<unsigned int>(reason) };
        SendTradePacket(PLAYER_TRADE_TERMINATE_TRADE, args, 2);
    }

    // +0x19c  0x06d8b930  ch1 op 0x12  FLPACKET_COMMON_PLAYER_TRADE, sub-type 0x40
    // The codec keeps the slot's low byte (06d8b963).
    void SendCommonPlayerTradeAcceptTrade(unsigned int clientID, unsigned int shipID, bool accepted) override {
        const unsigned int args[3] = { clientID, shipID, accepted ? 1u : 0u };
        SendTradePacket(PLAYER_TRADE_ACCEPT_TRADE, args, 3);
    }

    // +0x1a0  0x06d8b9d0  ch1 op 0x12  FLPACKET_COMMON_PLAYER_TRADE, sub-type 0x04
    void SendCommonPlayerTradeSetTradeMoney(unsigned int clientID, unsigned int shipID,
                                            unsigned long money) override {
        const unsigned int args[3] = { clientID, shipID, static_cast<unsigned int>(money) };
        SendTradePacket(PLAYER_TRADE_SET_TRADE_MONEY, args, 3);
    }

    // +0x1a4  0x06d8ba20  ch1 op 0x12  FLPACKET_COMMON_PLAYER_TRADE, sub-type 0x08
    void SendCommonPlayerTradeAddTradeEquip(unsigned int clientID, unsigned int shipID,
                                            const EquipDesc& item) override {
        const unsigned int args[3] = { clientID, shipID, RPCArgAddress(item) };
        SendTradePacket(PLAYER_TRADE_ADD_TRADE_EQUIP, args, 3);
    }

    // +0x1a8  0x06d8baa0  ch1 op 0x12  FLPACKET_COMMON_PLAYER_TRADE, sub-type 0x10
    void SendCommonPlayerTradeDelTradeEquip(unsigned int clientID, unsigned int shipID,
                                            const EquipDesc& item) override {
        const unsigned int args[3] = { clientID, shipID, RPCArgAddress(item) };
        SendTradePacket(PLAYER_TRADE_DEL_TRADE_EQUIP, args, 3);
    }

    // +0x1ac  0x06d8bb10  ch1 op 0x12  FLPACKET_COMMON_PLAYER_TRADE, sub-type 0x20
    void SendCommonPlayerTradeRequestTrade(unsigned int clientID, unsigned int shipID) override {
        const unsigned int args[2] = { clientID, shipID };
        SendTradePacket(PLAYER_TRADE_REQUEST_TRADE, args, 2);
    }

    // +0x1b0  0x06d8bb60  ch1 op 0x12  FLPACKET_COMMON_PLAYER_TRADE, sub-type 0x80
    void SendCommonPlayerTradeStopTradeRequest(unsigned int clientID, unsigned int shipID) override {
        const unsigned int args[2] = { clientID, shipID };
        SendTradePacket(PLAYER_TRADE_STOP_TRADE_REQUEST, args, 2);
    }

    // +0x1b4  0x06d8a430  ch2 op 0x39  FLPACKET_SERVER_SCANNOTIFY
    void SendServerScanNotify(unsigned int clientID, unsigned int scannerID, unsigned int goodID) override {
        const unsigned int args[3] = { clientID, scannerID, goodID };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SCANNOTIFY), args, 3);
    }

    // +0x1b8  0x06d8c500  ch2 op 0x52  FLPACKET_SERVER_PLAYERLIST, kind 1
    // The codec keeps the last argument's low byte (06d8c51d).
    void SendServerPlayerListAdd(unsigned int clientID, const wchar_t* name, unsigned int playerID,
                                 bool alreadyPresent) override {
        const unsigned int args[4] = { PLAYER_LIST_KIND_ENTRY, RPCArgPointer(name), playerID,
                                       alreadyPresent ? 1u : 0u };
        SendPacketEx(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_PLAYERLIST), clientID, args, 4);
    }

    // +0x1bc  0x06d8c560  ch2 op 0x52  FLPACKET_SERVER_PLAYERLIST, kind 2
    void SendServerPlayerListRemove(unsigned int clientID, unsigned int playerID) override {
        const unsigned int args[2] = { PLAYER_LIST_KIND_DROP, playerID };
        SendPacketEx(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_PLAYERLIST), clientID, args, 2);
    }

    // +0x1c0  0x06d8c5b0  ch2 op 0x52  FLPACKET_SERVER_PLAYERLIST, kind 0
    void SendServerPlayerListClear(unsigned int clientID) override {
        const unsigned int args[1] = { PLAYER_LIST_KIND_CLEAR };
        SendPacketEx(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_PLAYERLIST), clientID, args, 1);
    }

    // +0x1c4  0x06d8c1f0  ch2 op 0x54  FLPACKET_SERVER_MISCOBJUPDATE, mask 0x0009
    void SendServerMiscObjUpdateObjectGroup(unsigned int clientID, unsigned int objectID,
                                            unsigned int groupID) override {
        const unsigned int args[3] = { MISC_OBJ_UPDATE_VARIANT_OBJECT_GROUP, objectID, groupID };
        SendPacketEx(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_MISCOBJUPDATE), clientID, args, 3);
    }

    // +0x1c8  0x06d8c290  ch2 op 0x54  FLPACKET_SERVER_MISCOBJUPDATE, mask 0x0002
    void SendServerMiscObjUpdateMission(unsigned int clientID, unsigned int missionID,
                                        unsigned int missionSetBy) override {
        const unsigned int args[3] = { MISC_OBJ_UPDATE_VARIANT_MISSION, missionID, missionSetBy };
        SendPacketEx(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_MISCOBJUPDATE), clientID, args, 3);
    }

    // +0x1cc  0x06d8c430  ch2 op 0x54  FLPACKET_SERVER_MISCOBJUPDATE, mask 0x0010
    void SendServerMiscObjUpdateMotd(unsigned int clientID, const std::wstring& motd) override {
        const unsigned int args[2] = { MISC_OBJ_UPDATE_VARIANT_MOTD, RPCArgAddress(motd) };
        SendPacketEx(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_MISCOBJUPDATE), clientID, args, 2);
    }

    // +0x1d0  0x06d8c240  ch2 op 0x54  FLPACKET_SERVER_MISCOBJUPDATE, mask 0x0028
    void SendServerMiscObjUpdateAffiliation(unsigned int clientID, unsigned int objectID,
                                            unsigned int affiliation) override {
        const unsigned int args[3] = { MISC_OBJ_UPDATE_VARIANT_AFFILIATION, objectID, affiliation };
        SendPacketEx(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_MISCOBJUPDATE), clientID, args, 3);
    }

    // +0x1d4  0x06d8c2e0  ch2 op 0x54  FLPACKET_SERVER_MISCOBJUPDATE, mask 0x0044
    void SendServerMiscObjUpdateRank(unsigned int clientID, unsigned int playerID, int rank) override {
        const unsigned int args[3] = { MISC_OBJ_UPDATE_VARIANT_RANK, playerID,
                                       static_cast<unsigned int>(rank) };
        SendPacketEx(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_MISCOBJUPDATE), clientID, args, 3);
    }

    // +0x1d8  0x06d8c390  ch2 op 0x54  FLPACKET_SERVER_MISCOBJUPDATE, mask 0x0005
    void SendServerMiscObjUpdatePlayerGroup(unsigned int clientID, unsigned int playerID,
                                            unsigned int groupID) override {
        const unsigned int args[3] = { MISC_OBJ_UPDATE_VARIANT_PLAYER_GROUP, playerID, groupID };
        SendPacketEx(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_MISCOBJUPDATE), clientID, args, 3);
    }

    // +0x1dc  0x06d8c3e0  ch2 op 0x54  FLPACKET_SERVER_MISCOBJUPDATE, mask 0x0084
    void SendServerMiscObjUpdateSystem(unsigned int clientID, unsigned int playerID,
                                       unsigned int systemID) override {
        const unsigned int args[3] = { MISC_OBJ_UPDATE_VARIANT_SYSTEM, playerID, systemID };
        SendPacketEx(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_MISCOBJUPDATE), clientID, args, 3);
    }

    // +0x1e0  0x06d8c330  ch2 op 0x54  FLPACKET_SERVER_MISCOBJUPDATE, mask 0x0100
    void SendServerMiscObjUpdateFormation(unsigned int clientID,
                                          const std::vector<unsigned int>& memberIDs) override {
        const unsigned int args[2] = { MISC_OBJ_UPDATE_VARIANT_FORMATION, RPCArgAddress(memberIDs) };
        SendPacketEx(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_MISCOBJUPDATE), clientID, args, 2);
    }

    // +0x1e4  0x06d8c600  ch2 op 0x53  FLPACKET_SERVER_FORMATION_UPDATE
    void SendServerFormationUpdate(unsigned int clientID, unsigned int leaderID, const Vector& offset) override {
        const unsigned int args[3] = { clientID, leaderID, RPCArgAddress(offset) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_FORMATION_UPDATE), args, 3);
    }

    // +0x1e8  0x06d8c660  ch2 op 0x57  FLPACKET_SERVER_SET_MUSIC
    // The codec keeps flag's low byte (06d8c6ad) and fade's bits (06d8c67d).
    void SendServerSetMusic(unsigned int clientID, unsigned int spaceMusic, unsigned int dangerMusic,
                            unsigned int battleMusic, unsigned int overrideMusic, bool flag,
                            float fade) override {
        const unsigned int args[7] = { clientID, spaceMusic, dangerMusic, battleMusic, overrideMusic,
                                       flag ? 1u : 0u, RPCArgFloatBits(fade) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SET_MUSIC), args, 7);
    }

    // +0x1ec  0x06d8c6e0  ch2 op 0x58  FLPACKET_SERVER_CANCEL_MUSIC
    void SendServerCancelMusic(unsigned int clientID) override {
        const unsigned int args[1] = { clientID };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CANCEL_MUSIC), args, 1);
    }

    // +0x1f0  0x06d8c710  ch2 op 0x59  FLPACKET_SERVER_PLAY_SOUND_EFFECT
    void SendServerPlaySoundEffect(unsigned int clientID, unsigned int soundID) override {
        const unsigned int args[2] = { clientID, soundID };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_PLAY_SOUND_EFFECT), args, 2);
    }

    // +0x1f4  0x06d8f480 -- the same function as IServerImpl::DumpPacketStats; it asks the
    // packet factory singleton afresh, not this+0x08.
    void DumpPacketStats(const char* name) override {
        RPCGetPacketFactory()->DumpStats(name);
    }

    // -----------------------------------------------------------------------
    // IChatClient -- the second base, one slot. Retail's vtable at .rdata:0x06db3970 holds a
    // single entry, 0x06d8c470 (four arguments), sending ch1 op 0x05 FLPACKET_COMMON_CHATMSG.
    // targetID and senderID go to the payload whole; PushToClient gets targetID's low word --
    // the client id inside the CHAT_ID (06d8c4ed). rpclocal's PushToClient never reads it.
    // -----------------------------------------------------------------------
    void SendCommonChatMsg(CHAT_ID targetID, CHAT_ID senderID, unsigned long size,
                           const void* data) override {
        const unsigned int args[4] = { targetID.Id, senderID.Id, static_cast<unsigned int>(size),
                                       RPCArgPointer(data) };
        SendPacketEx(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_CHATMSG), static_cast<unsigned int>(targetID.GetPlayerId()), args, 4);
    }

private:
    // +0x08 -- the packet-type registry: filled by Startup, read untested by every sender and
    // tested only by the pump. Retail never releases it on this side; the one release is
    // IServerImpl::Shutdown's, after which this pointer dangles.
    CPacketFactory* m_PacketFactory;
};

// The singleton retail keeps at .data:Client (0x06dbbcdc) and exports as the undecorated data
// name `Client` (ordinal 108); GetClientInterface (0x06d8eeb0) returns it and
// GetChatClientInterface returns g_Client + 4, the IChatClient sub-object. extern "C" because
// the export name is the bare C name.
extern "C" RPCLOCAL_API CLocalClientProxy g_Client;  // retail: Client
CLocalClientProxy g_Client;

IClient* RPCGetClientProxy() {
    return static_cast<IClient*>(&g_Client);
}

IChatClient* RPCGetChatClientProxy() {
    return static_cast<IChatClient*>(&g_Client);
}

// retail IClient::Update (slot 16, 0x06d8efc0), called from IServerImpl::Update.
void RPCClientPump() {
    g_Client.Update();
}
