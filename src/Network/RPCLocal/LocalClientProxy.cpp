// The server-to-client sender of rpclocal: its own IClient and IChatClient, the object that
// Server.dll gets from GetClientInterface. Each of the 126 sender slots turns its typed
// arguments into the retail stack image, serializes it into a packet on channel 1 or 2 and hands
// it to PushToClient.
//
// The payload layouts are in Payloads.h and the Marshal / Deliver pairs of
// PayloadChannel1.cpp and PayloadChannel2.cpp.
//
// Retail: rpclocal.dll, the Client object.

#include "Transport.h"
#include "Payloads.h"
#include "Common/Costume.h"
#include "RPC/IClient.h"
#include "RPC/IClientArgs.h"
#include "Server/IServerTypes.h"
#include "Common/Reputation.h"
#include "Port/BitCast.h"

#include <cstdint>
#include <cstring>
#include <intrin.h>

// The outgoing half of the server -> client direction. Server.dll loads the module named by
// SStartupInfo's module path, calls its GetClientInterface and gets this object, because
// IServerImpl::Startup overwrites the first 0x104 bytes of the SStartupInfo copy it forwards
// with rpclocal's own module path. The caller's original path (freelancer.exe) is kept in
// g_CallerModulePath, and Startup loads that one to reach the real client interface.
//
// Every sender allocates a packet from m_PacketFactory for its channel and opcode, fills the
// payload, then hands the packet to PushToClient. Opcodes and arities are listed in
// docs/re/rpclocal.md.
//
// The per-type payload layout lives in the Marshal/Deliver pairs of PayloadChannel1.cpp /
// PayloadChannel2.cpp, whose Marshal side reads the sender's arguments as the retail stack
// image -- one dword per argument slot, a by-reference or pointer argument as its address, a
// by-value Costume as its thirteen dwords. Each slot converts its typed arguments into that
// image (RPCArgAddress / RPCArgPointer, BitCast for a float).

// ---------------------------------------------------------------------------
// IClient's special members are declared out of line (the original rpclocal exports its
// constructor and assignment operator), so every module that derives from IClient defines
// its own; this is rpclocal's.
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

// Helpers local to this file.
namespace
{
    // ---------------------------------------------------------------------------
    // The argument-image conversions. Retail's senders read their arguments straight off their
    // own stack frame: a by-reference / pointer argument is the address in that slot, a float is
    // its bit pattern. The codecs consume exactly that image.
    // ---------------------------------------------------------------------------
    template<typename T>
    unsigned int RPCArgAddress(const T& value) {
        return (unsigned int)reinterpret_cast<uintptr_t>(&value);
    }

    unsigned int RPCArgPointer(const void* value) {
        return (unsigned int)reinterpret_cast<uintptr_t>(value);
    }
} // namespace

// A Costume by value occupies thirteen argument dwords.
static_assert(sizeof(Costume) == 13 * sizeof(unsigned int), "Costume is 13 dwords by value");

// Variables local to this file.
namespace
{
    // Set by Update the first time it runs while connected, cleared by DisconnectClient.
    // Nothing else touches it.
    bool g_ClientPumpStarted = false;
} // namespace
// The connected flag, shared with IServerImpl; see Transport.h.
bool g_RPCConnected = false;

// Variables local to this file.
namespace
{
    // The interfaces Startup gets from the real client module; Startup copies them into
    // g_RealClient / g_RealChatClient, and Shutdown clears only these two.
    IClient* g_CachedRealClient = nullptr;
    IChatClient* g_CachedRealChatClient = nullptr;
    // The module handle from Startup's LoadLibraryA; the original keeps it outside the object
    // too.
    HMODULE g_RealClientModule = nullptr;
    // The IClient proxy's copy of the connection pointer: written only by Update (the
    // RPCCreateConnection result once connected), read by Update and PushToClient. Never
    // cleared: after IServerImpl::Shutdown frees the object it dangles, as in the original (see
    // g_RPCConnection in Transport.h).
    RPCConnection* g_ClientConnection = nullptr;
} // namespace

// ===========================================================================
// CLocalClientProxy -- the client-interface object of rpclocal: one object that is both an
// IClient and an IChatClient, like IServerImpl = IServer + IChatServer.
// ===========================================================================
class CLocalClientProxy : public IClient, public IChatClient {
public:
    // Retail: 0x06d8ee90
    CLocalClientProxy() : m_PacketFactory(nullptr) {
    }

    // -----------------------------------------------------------------------
    // Sender helpers -- the shape every retail sender slot repeats.
    // -----------------------------------------------------------------------
    void SendPacket(unsigned int channel, unsigned int opcode,
                    const unsigned int* args, unsigned int argCount) {
        // Retail pushes the slot's own first argument to PushToClient.
        SendPacketEx(channel, opcode, argCount > 0 ? args[0] : 0, args, argCount);
    }

    // As SendPacket, for the senders whose client id is a `const unsigned int&` (args[0] = its
    // address): the original reads the dword through it and hands that to PushToClient (e.g.
    // SendServerSetCash). PushToClient never reads the value, so the read is the whole of the
    // difference.
    void SendPacketClientRef(unsigned int channel, unsigned int opcode,
                             const unsigned int* args, unsigned int argCount) {
        const unsigned int clientID = *reinterpret_cast<const unsigned int*>(args[0]);
        SendPacketEx(channel, opcode, clientID, args, argCount);
    }

    // As SendPacket, but with the value retail hands to PushToClient given separately from
    // the dwords the payload codec marshals. FLPACKET_COMMON_PLAYER_TRADE needs that split:
    // its payload starts with a sub-type literal that is not one of the slot's arguments.
    // The packet factory is used untested, as in every sender of the original.
    void SendPacketEx(unsigned int channel, unsigned int opcode, unsigned int pushClientID,
                      const unsigned int* args, unsigned int argCount) {
        CDAPacket* packet = nullptr;
        if (m_PacketFactory->Allocate(channel, opcode, &packet) != 0) {
            return;
        }
        if (!RPCFindPayloadCodec(channel, opcode)->Marshal(packet, args, argCount)) {
            packet->Release();
            return;
        }
        PushToClient(pushClientID, packet);
    }

    // FLPACKET_COMMON_PLAYER_TRADE carries eight logical messages discriminated by a bitmask
    // in the payload's first dword; the sub-dispatcher inside HandlePacket reads exactly that
    // dword. Each of the eight senders writes its own literal there and then serializes only
    // the fields its sub-type needs -- MarshalPlayerTrade replays that, so what it gets here is
    // { subType, arg 2, arg 3 } with the client id kept back for PushToClient.
    void SendTradePacket(unsigned int subtype, const unsigned int* args, unsigned int argCount) {
        unsigned int marshalled[4];
        marshalled[0] = subtype;
        marshalled[1] = 0;
        marshalled[2] = 0;
        marshalled[3] = 0;
        unsigned int count = (argCount > 0) ? (argCount - 1) : 0;
        if (count > 3) {
            count = 3;
        }
        for (unsigned int i = 0; i < count; ++i) {
            marshalled[i + 1] = args[i + 1];
        }
        SendPacketEx(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_PLAYER_TRADE), (argCount > 0) ? args[0] : 0, marshalled, count + 1);
    }

    // Retail: 0x06d8b310
    void SendCommonFireWeapon(unsigned int clientID, const FireWeaponInfo& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_FIREWEAPON), args, 2);
    }

    // Retail: 0x06d8bbb0
    void SendCommonActivateEquip(unsigned int clientID, const ActivateEquipInfo& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_ACTIVATEEQUIP), args, 2);
    }

    // Retail: 0x06d8bc10
    void SendCommonActivateCruise(unsigned int clientID, const ActivateCruiseInfo& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_ACTIVATECRUISE), args, 2);
    }

    // Retail: 0x06d8bc60
    void SendCommonActivateThrusters(unsigned int clientID, const ActivateThrustersInfo& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_ACTIVATETHRUSTERS), args, 2);
    }

    // Retail: 0x06d8bd50
    void SendCommonSetTarget(unsigned int clientID, const SetTargetInfo& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SETTARGET), args, 2);
    }

    // Retail: 0x06d8be10
    void SendCommonTractorObjects(unsigned int clientID, const TractorObjectsInfo& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_TRACTOROBJECTS), args, 2);
    }

    // Retail: 0x06d8bcb0
    void SendCommonGoTradeLane(unsigned int clientID, const GoTradelaneInfo& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_GOTRADELANE), args, 2);
    }

    // Retail: 0x06d8bd10
    void SendCommonStopTradeLane(unsigned int clientID, unsigned int shipID,
                                 unsigned int tradelaneRing1, unsigned int tradelaneRing2) override {
        const unsigned int args[4] = { clientID, shipID, tradelaneRing1, tradelaneRing2 };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_STOPTRADELANE), args, 4);
    }

    // Retail: 0x06d8bdb0
    void SendCommonJettisonCargo(unsigned int clientID, const JettisonCargoInfo& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_JETTISONCARGO), args, 2);
    }

    // The single outbound enqueue point: pushes the packet onto the connection's client-bound
    // queue. The client id is never used. Before the pump has fetched the connection (Update,
    // once IServerImpl::Connect set the connected flag) the packet is dropped and never
    // released, as in the original; the push result is discarded. Every type is queued,
    // FLPACKET_COMMON_SET_WEAPON_GROUP included.
    // Retail: 0x06d8f080
    void PushToClient(unsigned int clientID, CDAPacket* packet) override {
        (void)clientID;
        if (g_ClientConnection != nullptr) {
            g_ClientConnection->PushClientBound(packet);
        }
    }

    // Loads the module path IServerImpl::Startup saved (g_CallerModulePath, i.e.
    // freelancer.exe) on every call, with untested GetProcAddress results; on a load failure
    // the cached interfaces keep whatever they held. Forwards both arguments to the real
    // client's Startup, then gets the packet factory and registers channel 2, then channel 1.
    // Retail: 0x06d8eed0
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

    // Empty. An incoming FLPACKET_SERVER_CONNECTRESPONSE is delivered here by
    // IServerImpl::HandlePacket, and the original does nothing with it.
    // Retail: 0x06d8eae0
    void OnConnect(unsigned int clientID) override {
        (void)clientID;
    }

    // Retail: 0x06d883a0
    void SendServerLoginResponse(unsigned int clientID, const unsigned char& status) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(status) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_LOGINRESPONSE), args, 2);
    }

    // Retail: 0x06d89890
    void SendServerCharacterInfo(unsigned int clientID, const CharacterSet& characters) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(characters) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CHARACTERINFO), args, 2);
    }

    // Retail: 0x06d8a030
    void SendServerCharSelectVerified(unsigned int clientID,
                                      const ServerCharSelectVerifiedInfo& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CHARSELECTVERIFIED), args, 2);
    }

    // The cached client is used untested. The published copies g_RealClient /
    // g_RealChatClient and the two pump flags are not touched.
    // Retail: 0x06d8ef80
    void Shutdown() override {
        g_CachedRealClient->Shutdown();
        if (g_RealClientModule != nullptr) {
            FreeLibrary(g_RealClientModule);
            g_RealClientModule = nullptr;
            g_CachedRealChatClient = nullptr;
        }
        g_CachedRealClient = nullptr;
    }

    // The client-side pump, called by IServerImpl::Update. Once connected, the first call
    // creates the connection (without starting it) and, when the packet factory exists, sends
    // FLPACKET_SERVER_CONNECTRESPONSE with value 1; every connected call then drains the
    // server-bound queue. The original's dispatcher releases the packet itself;
    // RPCDispatchToServer does not, so the Release sits after the call here.
    // Retail: 0x06d8efc0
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
                SendPacketEx(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CONNECTRESPONSE), 1, noArgs, 0);
            }
        }
        if (!g_RPCConnected) {
            return 1;
        }
        // The connection is used untested; PopServerBound answers null for a missing or
        // empty queue. The pointer is re-read for every pop.
        CDAPacket* packet = g_ClientConnection->PopServerBound();
        while (packet != nullptr) {
            RPCDispatchToServer(packet, 1);
            packet->Release();
            packet = g_ClientConnection->PopServerBound();
        }
        return 1;
    }

    // Retail: 0x06d8f070
    void DisconnectClient(unsigned int clientID) override {
        (void)clientID;
        g_ClientPumpStarted = false;
        g_RPCConnected = false;
    }

    // Always 0.
    // Retail: 0x06d8f0a0
    unsigned int GetSendQSize(unsigned int clientID) override {
        (void)clientID;
        return 0;
    }

    // Always 0; the original shares GetSendQSize's code.
    // Retail: 0x06d8f0a0
    unsigned int GetSendQBytes(unsigned int clientID) override {
        (void)clientID;
        return 0;
    }

    // Always 0.0.
    // Retail: 0x06d8f0b0
    double GetLinkSaturation(unsigned int clientID) override {
        (void)clientID;
        return 0.0;
    }

    // Retail: 0x06d883e0
    void SendServerSetShipArch(unsigned int clientID, unsigned int shipArchID) override {
        const unsigned int args[2] = { clientID, shipArchID };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETSHIPARCH), args, 2);
    }

    // The codec copies the argument slot's bits.
    // Retail: 0x06d88420
    void SendServerSetHullStatus(unsigned int clientID, float hullStatus) override {
        const unsigned int args[2] = { clientID, BitCast<unsigned int>(hullStatus) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETHULLSTATUS), args, 2);
    }

    // Retail: 0x06d88460
    void SendServerSetCollisionGroups(unsigned int clientID,
                                      const std::list<CollisionGroupDesc>& groups) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(groups) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETCOLLISIONGROUPS), args, 2);
    }

    // Retail: 0x06d884a0
    void SendServerSetEquipment(unsigned int clientID, const EquipDescVector& equipment) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(equipment) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETEQUIPMENT), args, 2);
    }

    // Retail: 0x06d88530
    void SendServerSetCargo(unsigned int clientID, const EquipDescVector& cargo) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(cargo) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETCARGO), args, 2);
    }

    // Retail: 0x06d885c0
    void SendServerSetAddItem(unsigned int clientID, int addResult, const EquipDesc& item) override {
        const unsigned int args[3] = { clientID, (unsigned int)addResult,
                                       RPCArgAddress(item) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETADDITEM), args, 3);
    }

    // Retail: 0x06d88670
    void SendServerSetRemoveItem(unsigned int clientID, int removeResult, unsigned short itemID,
                                 int count) override {
        const unsigned int args[4] = { clientID, (unsigned int)removeResult,
                                       (unsigned int)itemID,
                                       (unsigned int)count };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETREMOVEITEM), args, 4);
    }

    // Retail: 0x06d886d0
    void SendServerSetStartRoom(unsigned int clientID, unsigned int baseID, unsigned int roomID) override {
        const unsigned int args[3] = { clientID, baseID, roomID };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETSTARTROOM), args, 3);
    }

    // Retail: 0x06d88720
    void SendServerGFDestroyCharacter(unsigned int clientID, unsigned int roomID, unsigned int key) override {
        const unsigned int args[3] = { clientID, roomID, key };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFDESTROYCHARACTER), args, 3);
    }

    // Retail: 0x06d88770
    void SendServerGFUpdateChar(unsigned int clientID, const unsigned char* data, unsigned int size) override {
        const unsigned int args[3] = { clientID, RPCArgPointer(data), size };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFUPDATECHAR), args, 3);
    }

    // Retail: 0x06d887c0
    void SendServerGFCompleteCharList(unsigned int clientID, unsigned int roomID) override {
        const unsigned int args[2] = { clientID, roomID };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETECHARLIST), args, 2);
    }

    // Retail: 0x06d88800
    void SendServerGFScriptBehavior(unsigned int clientID, const unsigned char* data, unsigned int size) override {
        const unsigned int args[3] = { clientID, RPCArgPointer(data), size };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFSCRIPTBEHAVIOR), args, 3);
    }

    // Retail: 0x06d88850
    void SendServerGFDestroyScriptBehavior(unsigned int clientID, unsigned int roomID,
                                           unsigned int behaviorID) override {
        const unsigned int args[3] = { clientID, roomID, behaviorID };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR), args, 3);
    }

    // Retail: 0x06d888a0
    void SendServerGFCompleteScriptBehaviorList(unsigned int clientID, unsigned int roomID) override {
        const unsigned int args[2] = { clientID, roomID };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST), args, 2);
    }

    // Retail: 0x06d888e0
    void SendServerGFUpdateAmbientScript(unsigned int clientID, const unsigned char* data,
                                         unsigned int size) override {
        const unsigned int args[3] = { clientID, RPCArgPointer(data), size };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT), args, 3);
    }

    // Retail: 0x06d88930
    void SendServerGFDestroyAmbientScript(unsigned int clientID, unsigned int roomID, unsigned int key) override {
        const unsigned int args[3] = { clientID, roomID, key };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT), args, 3);
    }

    // Retail: 0x06d88980
    void SendServerGFCompleteAmbientScriptList(unsigned int clientID, unsigned int roomID) override {
        const unsigned int args[2] = { clientID, roomID };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST), args, 2);
    }

    // Retail: 0x06d889c0
    void SendServerGFDestroyMissionComputer(unsigned int clientID, unsigned int baseID, unsigned int key) override {
        const unsigned int args[3] = { clientID, baseID, key };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER), args, 3);
    }

    // Retail: 0x06d88a10
    void SendServerGFUpdateMissionComputer(unsigned int clientID, const unsigned char* data,
                                           unsigned int size) override {
        const unsigned int args[3] = { clientID, RPCArgPointer(data), size };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER), args, 3);
    }

    // Retail: 0x06d88a60
    void SendServerGFCompleteMissionComputerList(unsigned int clientID, unsigned int baseID) override {
        const unsigned int args[2] = { clientID, baseID };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST), args, 2);
    }

    // Retail: 0x06d88aa0
    void SendServerGFMissionVendorAcceptance(unsigned int clientID, const unsigned char* data,
                                             unsigned int size) override {
        const unsigned int args[3] = { clientID, RPCArgPointer(data), size };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE), args, 3);
    }

    // Retail: 0x06d88af0
    void SendServerGFMissionVendorWhyEmpty(unsigned int clientID, unsigned int reason) override {
        const unsigned int args[2] = { clientID, reason };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY), args, 2);
    }

    // Retail: 0x06d88b30
    void SendServerGFDestroyNewsBroadcast(unsigned int clientID, unsigned int baseID, unsigned int key) override {
        const unsigned int args[3] = { clientID, baseID, key };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFDESTROYNEWSBROADCAST), args, 3);
    }

    // Retail: 0x06d88b80
    void SendServerGFUpdateNewsBroadcast(unsigned int clientID, const unsigned char* data,
                                         unsigned int size) override {
        const unsigned int args[3] = { clientID, RPCArgPointer(data), size };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFUPDATENEWSBROADCAST), args, 3);
    }

    // Retail: 0x06d88bd0
    void SendServerGFCompleteNewsBroadcastList(unsigned int clientID, unsigned int baseID) override {
        const unsigned int args[2] = { clientID, baseID };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST), args, 2);
    }

    // Retail: 0x06d89190
    void SendServerCreateSolar(unsigned int clientID, const CSolarCreateInfo& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CREATESOLAR), args, 2);
    }

    // Retail: 0x06d89410
    void SendServerCreateShip(unsigned int clientID, const CShipCreateInfo& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CREATESHIP), args, 2);
    }

    // Retail: 0x06d8aae0
    void SendServerCreateLoot(unsigned int clientID, const ServerCreateLootRequest& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CREATELOOT), args, 2);
    }

    // Retail: 0x06d8a180
    void SendServerCreateMine(unsigned int clientID, const ServerCreateProjectileInfo& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CREATEMINE), args, 2);
    }

    // Retail: 0x06d8a730
    void SendServerCreateGuided(const unsigned int& clientID, const ServerCreateGuidedInfo& info) override {
        const unsigned int args[2] = { RPCArgAddress(clientID), RPCArgAddress(info) };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CREATEGUIDED), args, 2);
    }

    // clientID by reference.
    // Retail: 0x06d8a270
    void SendServerCreateCounter(const unsigned int& clientID,
                                 const ServerCreateProjectileInfo& info) override {
        const unsigned int args[2] = { RPCArgAddress(clientID), RPCArgAddress(info) };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CREATECOUNTER), args, 2);
    }

    // Retail: 0x06d8a360
    void SendServerExplodeAsteroidMine(unsigned int clientID, const MineExplosion& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_EXPLODEASTEROIDMINE), args, 2);
    }

    // Retail: 0x06d8a800
    void SendServerSetGuidedTarget(unsigned int clientID, unsigned int guidedID, unsigned int targetID,
                                   unsigned short targetSubObjID) override {
        const unsigned int args[4] = { clientID, guidedID, targetID,
                                       (unsigned int)targetSubObjID };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETGUIDEDTARGET), args, 4);
    }

    // Retail: 0x06d897c0
    void SendCommonUpdateObject(unsigned int clientID, const CommonUpdateObjectInfo& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_UPDATEOBJECT), args, 2);
    }

    // Retail: 0x06d89140
    void SendServerDestroyObject(unsigned int clientID, const ServerDestroyObjectInfo& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_DESTROYOBJECT), args, 2);
    }

    // Retail: 0x06d89770
    void SendServerActivateObject(unsigned int clientID, const PayloadServerActivateObject& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_ACTIVATEOBJECT), args, 2);
    }

    // Retail: 0x06d8a860
    void SendServerSystemSwitchOut(unsigned int clientID, const ServerSystemSwitchOutInfo& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SYSTEM_SWITCH_OUT), args, 2);
    }

    // Retail: 0x06d8a8b0
    void SendServerSystemSwitchIn(unsigned int clientID, const PayloadServerSystemSwitchIn& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SYSTEM_SWITCH_IN), args, 2);
    }

    // Retail: 0x06d8a990
    void SendServerLand(unsigned int clientID, const ServerLandInfo& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_LAND), args, 2);
    }

    // Retail: 0x06d8a080
    void SendServerLaunch(unsigned int clientID, const ServerLaunchInfo& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_LAUNCH), args, 2);
    }

    // The codec keeps the argument slot's low byte.
    // Retail: 0x06d8a130
    void SendServerRequestCreateShipResp(unsigned int clientID, bool success, unsigned int shipID) override {
        const unsigned int args[3] = { clientID, success ? 1u : 0u, shipID };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_REQUESTCREATESHIPRESP), args, 3);
    }

    // Retail: 0x06d8aa40
    void SendServerRequestSpaceScript(unsigned int clientID, const ServerRequestSpaceScriptInfo& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_REQUESTSPACESCRIPT), args, 2);
    }

    // Retail: 0x06d88c10
    void SendServerDamageObject(unsigned int clientID, unsigned int objectID, const DamageList& damage) override {
        const unsigned int args[3] = { clientID, objectID, RPCArgAddress(damage) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_DAMAGEOBJECT), args, 3);
    }

    // Retail: 0x06d88c60
    void SendServerItemTractored(unsigned int clientID, const PayloadServerItemTractored& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_ITEMTRACTORED), args, 2);
    }

    // Retail: 0x06d88cc0
    void SendServerUseItem(unsigned int clientID, const PayloadServerUseItem& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_USE_ITEM), args, 2);
    }

    // Retail: 0x06d88d70
    void SendServerSetReputation(unsigned int clientID, const ServerSetReputationInfo& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETREPUTATION), args, 2);
    }

    // Retail: 0x06d88f70
    void SendServerAdjustAttitude(unsigned int clientID, const PayloadServerAdjustAttitude& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_ADJUSTATTITUDE), args, 2);
    }

    // MarshalSendComm reads the original's frame image (RPCSendCommFrameDword): the 23
    // argument dwords exactly as they sit on the original's stack -- clientID,
    // senderID, receiverID, voiceID, the thirteen dwords of the by-value Costume, captionIDs,
    // textIDs, textCount, permutationIDs, duration's bits, the bool's slot -- plus the one other dword
    // the original's Ids loop can reach in this frame: the return address into the caller.
    // Retail: 0x06d88fc0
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
        args[19] = (unsigned int)textCount;
        args[20] = permutationIDs;
        args[21] = BitCast<unsigned int>(duration);
        // The sender keeps one byte of this slot; a bool argument is 0 or 1.
        args[22] = receiverIsOwnShip ? 1u : 0u;
        args[23] = (unsigned int)(uintptr_t)_ReturnAddress();
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SENDCOMM), args, 24);
    }

    // Retail: 0x06d89100
    void SendServerSendNNMessage(unsigned int clientID, unsigned int messageID) override {
        const unsigned int args[2] = { clientID, messageID };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SENDNNMESSAGE), args, 2);
    }

    // Retail: 0x06d8af60
    void SendServerSetMissionMessage(const unsigned int& clientID, const SetMissionMessageInfo& message) override {
        const unsigned int args[2] = { RPCArgAddress(clientID), RPCArgAddress(message) };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SET_MISSION_MESSAGE), args, 2);
    }

    // Retail: 0x06d8ad90
    void SendServerReplaceMissionObjective(const unsigned int& clientID,
                                           const ServerReplaceMissionObjectiveInfo& info) override {
        const unsigned int args[2] = { RPCArgAddress(clientID), RPCArgAddress(info) };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE), args, 2);
    }

    // The client id is read through its reference.
    // Retail: 0x06d8b020
    void SendServerSetMissionObjectives(const unsigned int& clientID,
                                        const ServerSetMissionObjectivesInfo& info) override {
        const unsigned int args[2] = { RPCArgAddress(clientID), RPCArgAddress(info) };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETMISSIONOBJECTIVES), args, 2);
    }

    // Retail: 0x06d8ac40
    void SendServerSetMissionObjectiveState(const unsigned int& clientID,
                                            const ServerMissionObjectiveStateInfo& info) override {
        const unsigned int args[2] = { RPCArgAddress(clientID), RPCArgAddress(info) };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE), args, 2);
    }

    // Retail: 0x06d8aca0
    void SendServerMissionSaveA(unsigned int clientID, unsigned long missionID) override {
        const unsigned int args[2] = { clientID, (unsigned int)missionID };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_MISSIONSAVEA), args, 2);
    }

    // Retail: 0x06d8ace0
    void SendServerMarkObj(const unsigned int& clientID, unsigned int objectID, int markType) override {
        const unsigned int args[3] = { RPCArgAddress(clientID), objectID,
                                       (unsigned int)markType };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_MARKOBJ), args, 3);
    }

    // Retail: 0x06d8ad30
    void SendServerCfgInterfaceNotification(const unsigned int& clientID,
                                            const PayloadServerCfgInterfaceNotification& info) override {
        const unsigned int args[2] = { RPCArgAddress(clientID), RPCArgAddress(info) };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CFGINTERFACENOTIFICATION), args, 2);
    }

    // Retail: 0x06d8b210
    void SendServerSetCash(const unsigned int& clientID, int cash) override {
        const unsigned int args[2] = { RPCArgAddress(clientID), (unsigned int)cash };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETCASH), args, 2);
    }

    // Retail: 0x06d8b250
    void SendServerSetNumKills(const unsigned int& clientID, int numKills) override {
        const unsigned int args[2] = { RPCArgAddress(clientID), (unsigned int)numKills };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETNUMKILLS), args, 2);
    }

    // Retail: 0x06d8b290
    void SendServerSetMissionSuccesses(const unsigned int& clientID, int numSuccesses) override {
        const unsigned int args[2] = { RPCArgAddress(clientID), (unsigned int)numSuccesses };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETMISSIONSUCCESSES), args, 2);
    }

    // Retail: 0x06d8b2d0
    void SendServerSetMissionFailures(const unsigned int& clientID, int numFailures) override {
        const unsigned int args[2] = { RPCArgAddress(clientID), (unsigned int)numFailures };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETMISSIONFAILURES), args, 2);
    }

    // Retail: 0x06d8a3c0
    void SendServerLoadHint(const unsigned int& clientID, CBaseHint* hint) override {
        const unsigned int args[2] = { RPCArgAddress(clientID), RPCArgPointer(hint) };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_LOADHINT), args, 2);
    }

    // Retail: 0x06d8a5c0
    void SendServerSetGroupFeelings(unsigned int clientID, const ServerSetGroupFeelingsInfo& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETGROUPFEELINGS), args, 2);
    }

    // Retail: 0x06d8a9e0
    void SendServerRequestReturned(const unsigned int& clientID, unsigned int shipID, int requestType,
                                   int response, int extra) override {
        const unsigned int args[5] = { RPCArgAddress(clientID), shipID,
                                       (unsigned int)requestType,
                                       (unsigned int)response,
                                       (unsigned int)extra };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_REQUEST_RETURNED), args, 5);
    }

    // Retail: 0x06d8bfe0
    void SendServerRepairObject(unsigned int clientID, const ServerRepairObjectInfo& info) override {
        const unsigned int args[2] = { clientID, RPCArgAddress(info) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_REPAIROBJECT), args, 2);
    }

    // Retail: 0x06d8c040
    void SendServerRemoteObjectCargoUpdate(const unsigned int& clientID, unsigned int objectID,
                                           const EquipDescVector& cargo, unsigned char flag) override {
        const unsigned int args[4] = { RPCArgAddress(clientID), objectID, RPCArgAddress(cargo),
                                       (unsigned int)flag };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE), args, 4);
    }

    // Retail: 0x06d8c0f0
    void SendServerObjectCargoUpdate(const unsigned int& clientID, unsigned int objectID,
                                     const EquipDesc& item) override {
        const unsigned int args[3] = { RPCArgAddress(clientID), objectID, RPCArgAddress(item) };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_OBJECTCARGOUPDATE), args, 3);
    }

    // Retail: 0x06d8c170
    void SendServerBurnFuse(const unsigned int& clientID, const ServerBurnFuseInfo& info) override {
        const unsigned int args[2] = { RPCArgAddress(clientID), RPCArgAddress(info) };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_BURNFUSE), args, 2);
    }

    // Retail: 0x06d8ae90
    void SendServerSetCamera(const unsigned int& clientID, const PayloadServerSetCamera& info) override {
        const unsigned int args[2] = { RPCArgAddress(clientID), RPCArgAddress(info) };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SET_CAMERA), args, 2);
    }

    // Retail: 0x06d8af20
    void SendServerRevertCamera(const unsigned int& clientID) override {
        const unsigned int args[1] = { RPCArgAddress(clientID) };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_REVERT_CAMERA), args, 1);
    }

    // Retail: 0x06d8ae50
    void SendServerSetStoryCue(const unsigned int& clientID, const unsigned int& cueID) override {
        const unsigned int args[2] = { RPCArgAddress(clientID), RPCArgAddress(cueID) };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SET_STORY_CUE), args, 2);
    }

    // Retail: 0x06d8b4f0
    void SendCommonSetWeaponGroup(unsigned int clientID, const unsigned char* data, unsigned int size) override {
        const unsigned int args[3] = { clientID, RPCArgPointer(data), size };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SET_WEAPON_GROUP), args, 3);
    }

    // Retail: 0x06d8b540
    void SendCommonSetVisitedState(unsigned int clientID, unsigned char* data, unsigned int size) override {
        const unsigned int args[3] = { clientID, RPCArgPointer(data), size };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SET_VISITED_STATE), args, 3);
    }

    // Retail: 0x06d8b590
    void SendCommonRequestBestPath(unsigned int clientID, const unsigned char* data, unsigned int size) override {
        const unsigned int args[3] = { clientID, RPCArgPointer(data), size };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_REQUEST_BEST_PATH), args, 3);
    }

    // Retail: 0x06d8b610
    void SendCommonRequestPlayerStats(unsigned int clientID, const unsigned char* data, unsigned int size) override {
        const unsigned int args[3] = { clientID, RPCArgPointer(data), size };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_REQUEST_PLAYER_STATS), args, 3);
    }

    // Retail: 0x06d8b690
    void SendCommonPopUpDialog(unsigned int clientID, const FmtStr& title, const FmtStr& text,
                               unsigned int buttons) override {
        const unsigned int args[4] = { clientID, RPCArgAddress(title), RPCArgAddress(text), buttons };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_POP_UP_DIALOG), args, 4);
    }

    // Retail: 0x06d8b7a0
    void SendCommonRequestGroupPositions(unsigned int clientID, unsigned char* data, unsigned int size) override {
        const unsigned int args[3] = { clientID, RPCArgPointer(data), size };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_REQUEST_GROUP_POSITIONS), args, 3);
    }

    // Retail: 0x06d8b7f0
    void SendCommonSetMissionLog(unsigned int clientID, unsigned char* data, unsigned int size) override {
        const unsigned int args[3] = { clientID, RPCArgPointer(data), size };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SET_MISSION_LOG), args, 3);
    }

    // Retail: 0x06d8b840
    void SendCommonSetInterfaceState(unsigned int clientID, unsigned char* data, unsigned int size) override {
        const unsigned int args[3] = { clientID, RPCArgPointer(data), size };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SET_INTERFACE_STATE), args, 3);
    }

    // Retail: 0x06d8b890
    void SendCommonRequestRankLevel(unsigned int clientID, unsigned char* data, unsigned int size) override {
        const unsigned int args[3] = { clientID, RPCArgPointer(data), size };
        SendPacket(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_REQUEST_RANK_LEVEL), args, 3);
    }

    // clientID by reference.
    // Retail: 0x06d8a480
    void SendServerSetDirective(const unsigned int& clientID, const PayloadServerSetDirective& info) override {
        const unsigned int args[2] = { RPCArgAddress(clientID), RPCArgAddress(info) };
        SendPacketClientRef(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETDIRECTIVE), args, 2);
    }

    // Retail: 0x06d8b8e0
    void SendCommonPlayerTradeInitiateTrade(unsigned int clientID, unsigned int shipID) override {
        const unsigned int args[2] = { clientID, shipID };
        SendTradePacket(PLAYER_TRADE_INITIATE_TRADE, args, 2);
    }

    // Retail: 0x06d8b980
    void SendCommonPlayerTradeTerminateTrade(unsigned int clientID, int reason) override {
        const unsigned int args[2] = { clientID, (unsigned int)reason };
        SendTradePacket(PLAYER_TRADE_TERMINATE_TRADE, args, 2);
    }

    // The codec keeps the slot's low byte.
    // Retail: 0x06d8b930
    void SendCommonPlayerTradeAcceptTrade(unsigned int clientID, unsigned int shipID, bool accepted) override {
        const unsigned int args[3] = { clientID, shipID, accepted ? 1u : 0u };
        SendTradePacket(PLAYER_TRADE_ACCEPT_TRADE, args, 3);
    }

    // Retail: 0x06d8b9d0
    void SendCommonPlayerTradeSetTradeMoney(unsigned int clientID, unsigned int shipID,
                                            unsigned long money) override {
        const unsigned int args[3] = { clientID, shipID, (unsigned int)money };
        SendTradePacket(PLAYER_TRADE_SET_TRADE_MONEY, args, 3);
    }

    // Retail: 0x06d8ba20
    void SendCommonPlayerTradeAddTradeEquip(unsigned int clientID, unsigned int shipID,
                                            const EquipDesc& item) override {
        const unsigned int args[3] = { clientID, shipID, RPCArgAddress(item) };
        SendTradePacket(PLAYER_TRADE_ADD_TRADE_EQUIP, args, 3);
    }

    // Retail: 0x06d8baa0
    void SendCommonPlayerTradeDelTradeEquip(unsigned int clientID, unsigned int shipID,
                                            const EquipDesc& item) override {
        const unsigned int args[3] = { clientID, shipID, RPCArgAddress(item) };
        SendTradePacket(PLAYER_TRADE_DEL_TRADE_EQUIP, args, 3);
    }

    // Retail: 0x06d8bb10
    void SendCommonPlayerTradeRequestTrade(unsigned int clientID, unsigned int shipID) override {
        const unsigned int args[2] = { clientID, shipID };
        SendTradePacket(PLAYER_TRADE_REQUEST_TRADE, args, 2);
    }

    // Retail: 0x06d8bb60
    void SendCommonPlayerTradeStopTradeRequest(unsigned int clientID, unsigned int shipID) override {
        const unsigned int args[2] = { clientID, shipID };
        SendTradePacket(PLAYER_TRADE_STOP_TRADE_REQUEST, args, 2);
    }

    // Retail: 0x06d8a430
    void SendServerScanNotify(unsigned int clientID, unsigned int scannerID, unsigned int goodID) override {
        const unsigned int args[3] = { clientID, scannerID, goodID };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SCANNOTIFY), args, 3);
    }

    // The codec keeps the last argument's low byte.
    // Retail: 0x06d8c500
    void SendServerPlayerListAdd(unsigned int clientID, const wchar_t* name, unsigned int playerID,
                                 bool alreadyPresent) override {
        const unsigned int args[4] = { PLAYER_LIST_KIND_ENTRY, RPCArgPointer(name), playerID,
                                       alreadyPresent ? 1u : 0u };
        SendPacketEx(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_PLAYERLIST), clientID, args, 4);
    }

    // Retail: 0x06d8c560
    void SendServerPlayerListRemove(unsigned int clientID, unsigned int playerID) override {
        const unsigned int args[2] = { PLAYER_LIST_KIND_DROP, playerID };
        SendPacketEx(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_PLAYERLIST), clientID, args, 2);
    }

    // Retail: 0x06d8c5b0
    void SendServerPlayerListClear(unsigned int clientID) override {
        const unsigned int args[1] = { PLAYER_LIST_KIND_CLEAR };
        SendPacketEx(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_PLAYERLIST), clientID, args, 1);
    }

    // Retail: 0x06d8c1f0
    void SendServerMiscObjUpdateObjectGroup(unsigned int clientID, unsigned int objectID,
                                            unsigned int groupID) override {
        const unsigned int args[3] = { MISC_OBJ_UPDATE_VARIANT_OBJECT_GROUP, objectID, groupID };
        SendPacketEx(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_MISCOBJUPDATE), clientID, args, 3);
    }

    // Retail: 0x06d8c290
    void SendServerMiscObjUpdateMission(unsigned int clientID, unsigned int missionID,
                                        unsigned int missionSetBy) override {
        const unsigned int args[3] = { MISC_OBJ_UPDATE_VARIANT_MISSION, missionID, missionSetBy };
        SendPacketEx(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_MISCOBJUPDATE), clientID, args, 3);
    }

    // Retail: 0x06d8c430
    void SendServerMiscObjUpdateMotd(unsigned int clientID, const std::wstring& motd) override {
        const unsigned int args[2] = { MISC_OBJ_UPDATE_VARIANT_MOTD, RPCArgAddress(motd) };
        SendPacketEx(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_MISCOBJUPDATE), clientID, args, 2);
    }

    // Retail: 0x06d8c240
    void SendServerMiscObjUpdateAffiliation(unsigned int clientID, unsigned int objectID,
                                            unsigned int affiliation) override {
        const unsigned int args[3] = { MISC_OBJ_UPDATE_VARIANT_AFFILIATION, objectID, affiliation };
        SendPacketEx(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_MISCOBJUPDATE), clientID, args, 3);
    }

    // Retail: 0x06d8c2e0
    void SendServerMiscObjUpdateRank(unsigned int clientID, unsigned int playerID, int rank) override {
        const unsigned int args[3] = { MISC_OBJ_UPDATE_VARIANT_RANK, playerID,
                                       (unsigned int)rank };
        SendPacketEx(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_MISCOBJUPDATE), clientID, args, 3);
    }

    // Retail: 0x06d8c390
    void SendServerMiscObjUpdatePlayerGroup(unsigned int clientID, unsigned int playerID,
                                            unsigned int groupID) override {
        const unsigned int args[3] = { MISC_OBJ_UPDATE_VARIANT_PLAYER_GROUP, playerID, groupID };
        SendPacketEx(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_MISCOBJUPDATE), clientID, args, 3);
    }

    // Retail: 0x06d8c3e0
    void SendServerMiscObjUpdateSystem(unsigned int clientID, unsigned int playerID,
                                       unsigned int systemID) override {
        const unsigned int args[3] = { MISC_OBJ_UPDATE_VARIANT_SYSTEM, playerID, systemID };
        SendPacketEx(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_MISCOBJUPDATE), clientID, args, 3);
    }

    // Retail: 0x06d8c330
    void SendServerMiscObjUpdateFormation(unsigned int clientID,
                                          const std::vector<unsigned int>& memberIDs) override {
        const unsigned int args[2] = { MISC_OBJ_UPDATE_VARIANT_FORMATION, RPCArgAddress(memberIDs) };
        SendPacketEx(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_MISCOBJUPDATE), clientID, args, 2);
    }

    // Retail: 0x06d8c600
    void SendServerFormationUpdate(unsigned int clientID, unsigned int leaderID, const Vector& offset) override {
        const unsigned int args[3] = { clientID, leaderID, RPCArgAddress(offset) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_FORMATION_UPDATE), args, 3);
    }

    // The codec keeps flag's low byte and fade's bits.
    // Retail: 0x06d8c660
    void SendServerSetMusic(unsigned int clientID, unsigned int spaceMusic, unsigned int dangerMusic,
                            unsigned int battleMusic, unsigned int overrideMusic, bool flag,
                            float fade) override {
        const unsigned int args[7] = { clientID, spaceMusic, dangerMusic, battleMusic, overrideMusic,
                                       flag ? 1u : 0u, BitCast<unsigned int>(fade) };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SET_MUSIC), args, 7);
    }

    // Retail: 0x06d8c6e0
    void SendServerCancelMusic(unsigned int clientID) override {
        const unsigned int args[1] = { clientID };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CANCEL_MUSIC), args, 1);
    }

    // Retail: 0x06d8c710
    void SendServerPlaySoundEffect(unsigned int clientID, unsigned int soundID) override {
        const unsigned int args[2] = { clientID, soundID };
        SendPacket(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_PLAY_SOUND_EFFECT), args, 2);
    }

    // Asks the packet factory singleton afresh rather than m_PacketFactory, as
    // IServerImpl::DumpPacketStats does.
    // Retail: 0x06d8f480
    void DumpPacketStats(const char* name) override {
        RPCGetPacketFactory()->DumpStats(name);
    }

    // -----------------------------------------------------------------------
    // IChatClient -- the second base, one function.
    // -----------------------------------------------------------------------
    // targetID and senderID go to the payload whole; PushToClient gets targetID's low word --
    // the client id inside the ChatID. rpclocal's PushToClient never reads it.
    // Retail: 0x06d8c470
    void SendCommonChatMsg(ChatID targetID, ChatID senderID, unsigned long size,
                           const void* data) override {
        const unsigned int args[4] = { targetID.ID, senderID.ID, (unsigned int)size,
                                       RPCArgPointer(data) };
        SendPacketEx(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_CHATMSG), (unsigned int)targetID.GetPlayerID(), args, 4);
    }

private:
    // The packet-type registry: filled by Startup, read untested by every sender and
    // tested only by the pump. The original never releases it on this side; the one release is
    // IServerImpl::Shutdown's, after which this pointer dangles.
    CPacketFactory* m_PacketFactory;
};

// The singleton the original exports as the undecorated data name `Client`;
// GetClientInterface returns it and GetChatClientInterface its IChatClient sub-object.
// extern "C" because the export name is the bare C name.
extern "C" RPCLOCAL_API CLocalClientProxy g_Client;  // retail: Client
CLocalClientProxy g_Client;

IClient* RPCGetClientProxy() {
    return static_cast<IClient*>(&g_Client);
}

IChatClient* RPCGetChatClientProxy() {
    return static_cast<IChatClient*>(&g_Client);
}

// Runs the proxy's IClient::Update; called from IServerImpl::Update.
void RPCClientPump() {
    g_Client.Update();
}
