// Payload layouts of every packet type (the retail wire format), with the Marshal and Deliver
// entry points of each type's codec.
//
// Retail: rpclocal.dll.

#pragma once

#include "Transport.h"
#include "Server/IServerTypes.h"
#include "RPC/IClientArgs.h"
#include "Common/DamageList.h"     // DamageList, the DAMAGEOBJECT payload member

#include <cstddef>
#include <new>
#include <string>
#include <vector>

// Each payload is written by the sender (the IClient proxy method, which allocates the packet
// through CPacketFactory::Allocate and writes behind the 0x20-byte CDAPacket base) and read by
// the receiver (the matching case of RPCHandleIncomingPacket, which rebuilds the argument
// struct and calls one method of the real IClient or chat client). The registered packet
// size minus the CDAPacket base is the payload size; the static_asserts below encode it.
//
// Marshal functions read the sender's arguments as the original's stack image -- one dword
// per argument, a reference or pointer as its address -- which CLocalClientProxy
// (LocalClientProxy.cpp) builds from the typed parameters.
//
// The original never forwards the first argument (a session/client id): every receive case
// passes the literal 1 in its place.

class IClient;
class IChatClient;

// ===========================================================================
// Codec table entry
// ===========================================================================

// Packs the sender's raw argument dwords into the retail payload. Returns false when the
// arguments cannot be marshalled (e.g. an unknown sender variant).
typedef bool (*RPCMarshalFn)(CDAPacket* packet, const unsigned int* args, unsigned int argCount);

// Rebuilds the retail argument list out of the payload and makes the one call retail's
// HandlePacket case makes. Returns false when the packet cannot be delivered.
typedef bool (*RPCDeliverFn)(const CDAPacket* packet, IClient* client, IChatClient* chatClient);

struct RPCPayloadCodec {
    unsigned short Channel;
    unsigned short Opcode;
    const char* Name;              // the retail FLPACKET_* string
    unsigned short PayloadSize;    // registry size minus the 0x20 base
    RPCMarshalFn Marshal;
    RPCDeliverFn Deliver;
};

// nullptr for a channel/opcode with no codec.
extern "C" __declspec(dllexport) const RPCPayloadCodec* RPCFindPayloadCodec(unsigned int channel, unsigned int opcode);

// ===========================================================================
// Typed payload access. Unchecked, as retail's own field stores are: the packet is the
// concrete class the registry built, whose size is retail's operator new argument.
// ===========================================================================
// The whole of value copied byte for byte into wire (a packet's payload member or one of its
// fields, or a local of the same type), pad bytes included: a struct assignment need not copy
// those, and a float member is not moved through the FPU.
template<typename T>
inline bool RPCPayloadWrite(T& wire, const T& value) {
    unsigned char* dst = reinterpret_cast<unsigned char*>(&wire);
    const unsigned char* src = reinterpret_cast<const unsigned char*>(&value);
    for (unsigned int i = 0; i < (unsigned int)sizeof(T); ++i) {
        dst[i] = src[i];
    }
    return true;
}

// ===========================================================================
// Codec-table adapters. A codec that serves one packet class takes that class (or the one
// base its classes share); the table holds it through these, which supply the generic
// RPCMarshalFn / RPCDeliverFn / RPCServerBoundDeliverFn signature. The packet factory built the
// class registered for the entry's (channel, opcode) (RPCPacketFactory<T>,
// RPC/Packet.h), so the downcast is exact.
// ===========================================================================
template<typename FnType>
struct RPCCodecPacket;

template<typename PacketType, typename... ArgsType>
struct RPCCodecPacket<bool (*)(PacketType&, ArgsType...)> {
    typedef PacketType Type;
};

// MSVC deduces an `auto` template argument naming a function as a function reference.
template<typename PacketType, typename... ArgsType>
struct RPCCodecPacket<bool (&)(PacketType&, ArgsType...)> {
    typedef PacketType Type;
};

template<auto marshal>
bool RPCMarshalAs(CDAPacket* packet, const unsigned int* args, unsigned int argCount) {
    typedef typename RPCCodecPacket<decltype(marshal)>::Type PacketType;
    return marshal(*static_cast<PacketType*>(packet), args, argCount);
}

template<auto deliver>
bool RPCDeliverAs(const CDAPacket* packet, IClient* client, IChatClient* chatClient) {
    typedef typename RPCCodecPacket<decltype(deliver)>::Type PacketType;
    return deliver(*static_cast<PacketType*>(packet), client, chatClient);
}

// Bare operator new(N) -- a size of 0 included -- and a byte copy; the packet owns the
// block. The original's block writers of channels 2 and 3 and the IServerImpl senders do
// this; the writers that test `size == 0 || src == 0` first have that test in their callers.
inline void* RPCCopyBlock(const void* source, unsigned int inSize) {
    unsigned char* block = static_cast<unsigned char*>(::operator new(inSize, std::nothrow));
    const unsigned char* src = static_cast<const unsigned char*>(source);
    for (unsigned int i = 0; i < inSize; ++i) {
        block[i] = src[i];
    }
    return block;
}

// Retail's inline strlen; no null test (retail faults on null).
inline unsigned int RPCStringLength(const char* text) {
    unsigned int length = 0;
    while (text[length] != '\0') {
        ++length;
    }
    return length;
}

// ===========================================================================
// Channel-1 payload structures.
//
// The bytes on the wire, not the argument structs; for several types the two differ
// (UPDATEOBJECT reorders its fields, SETTARGET packs its 16-bit ids behind the 32-bit ids).
// ===========================================================================

// ch1 op 0x01 FLPACKET_COMMON_UPDATEOBJECT. The wire order differs from the argument
// struct's.
struct PayloadCommonUpdateObject {
    // freelancer.exe stores it as the ship's BehaviorIndex; the IServer direction sends
    // SPObjUpdateInfo::State.
    unsigned char State;
    unsigned char Pad_0x01[3];
    unsigned int ObjectID;
    Vector Position;
    Quaternion Orientation;
    // Both floats. freelancer.exe's handler passes the first to PhySys::RCSet as the update
    // time and the second to CShip::SetThrottle; the IServer direction narrows
    // SPObjUpdateInfo's double Timestamp into the first and copies its ThrottleBits into the
    // second.
    float Timestamp;
    float Throttle;
};

// The argument struct (same fields in a different order) is CommonUpdateObjectInfo in
// IClientArgs.h, built by Server.dll's StarSystem::SPObjUpdate.

// ch1 op 0x02 FLPACKET_COMMON_FIREWEAPON.
// The original's FireWeaponInfo layout, with the VC6 vector triple. The port's
// FireWeaponInfo holds a std::vector, so the wire keeps the original's triple; the elements
// are copied into a block the packet owns (freed by the destructor) and copied back out on
// receipt.
struct PayloadCommonFireWeapon {
    unsigned int ObjectID;
    Vector TargetPos;
    RetailVector<unsigned short> Hardpoints; // element stride 2
};

// ch1 op 0x04 FLPACKET_COMMON_SETTARGET.
// Reordered: both 32-bit ids first, the 16-bit sub-object ids behind; SetTargetInfo
// interleaves them.
struct PayloadCommonSetTarget {
    unsigned int ObjectID;
    unsigned int TargetObjectID;
    unsigned short SubObjID;
    unsigned short TargetSubObjID;
};

// ch1 op 0x05 FLPACKET_COMMON_CHATMSG.
// The packet owns a copy of the message body.
struct PayloadCommonChatMsg {
    // The sender's 1st explicit argument. In the IClient direction it is the chat id of the
    // receiving player (the packet goes to its player id); the receiver does not forward it (it
    // passes the literal 1). The IServer direction hands it to SubmitChat as the target.
    unsigned int TargetID;
    // Forwarded as the chat method's 2nd argument. In the IClient direction Server's chat code
    // puts the other end of the message here: the sending player, the target on the copy
    // echoed back to the sender, the universe or system channel's id, or a source id such as
    // the console's or the group messages'.
    unsigned int SenderID;
    unsigned int Size;         // operator new() argument and memcpy length
    void* Buffer;              // owned by the packet
};

// ch1 op 0x08 FLPACKET_COMMON_ACTIVATEEQUIP. Mirrors ActivateEquipInfo with the bool and
// the 16-bit id swapped round.
struct PayloadCommonActivateEquip {
    unsigned int ObjectID;
    unsigned char Activate;
    unsigned char Pad_0x05;
    unsigned short EquipID;
};

// ch1 op 0x0e FLPACKET_COMMON_ACTIVATECRUISE, packet size 0x28 -> payload 0x08.
// Same order as ActivateCruiseInfo.
struct PayloadCommonActivateCruise {
    unsigned int ObjectID;     // +0x00
    unsigned char Activate;   // +0x04
    // +0x05  ActivateCruiseInfo::DisruptCruise: the instant flag of ToggleCruise and
    // CEEngine::EngageCruise (an instant engage completes the charge at once, an instant
    // disengage starts the disruption timer).
    unsigned char DisruptCruise;
    unsigned char Pad_0x06[2]; // +0x06
};
static_assert(sizeof(PayloadCommonActivateCruise) == 0x08, "ACTIVATECRUISE payload 0x08");

// ch1 op 0x0f FLPACKET_COMMON_GOTRADELANE. Same order as GoTradelaneInfo.
struct PayloadCommonGoTradelane {
    unsigned int ObjectID;
    unsigned int TradelaneRing1;
    unsigned int TradelaneRing2;
    unsigned char MidLane;    // both builders pass GoTradelane's fastExit
    unsigned char Pad_0x0d[3];
};

// ch1 op 0x10 FLPACKET_COMMON_STOPTRADELANE.
// IClient's four-argument method serializes only the ship id (the rings stay zero); the
// IServerImpl sender writes all three. Both receivers forward all three.
struct PayloadCommonStopTradelane {
    unsigned int ShipID;   // the sender's 2nd argument
    unsigned int TradelaneRing1;   // entrance ring (IServer); zero (IClient)
    unsigned int TradelaneRing2;   // exit ring (IServer); zero (IClient)
};

// The buffer family -- ch1 ops 0x11, 0x13, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x1c, packet
// size 0x2c -> payload 0x0c. Every receiver calls the real client with
// (1, payload+0x00, payload+0x04).
//
// payload+0x08 is the ownership flag; its one reader is the class destructor, which frees
// the block only when it is set. The constructors zero buffer and flag. The IClient
// senders:
//   * 0x16 REQUEST_BEST_PATH and 0x18 REQUEST_PLAYER_STATS copy the caller's bytes and set
//     the flag -- the packet owns its copy;
//   * 0x13 / 0x17 / 0x19 / 0x1a / 0x1c store the caller's pointer and set the flag -- the
//     packet takes the caller's block over (every Server.dll caller hands a fresh block);
//   * 0x11 SET_WEAPON_GROUP stores the caller's pointer with the flag clear -- the one
//     borrower, so it must be delivered before the call returns.
// The original's wire decoders set the flag on the block they allocate.
struct PayloadCommonBuffer {
    void* Buffer;              // +0x00  sender's 2nd argument
    unsigned int Size;         // +0x04  sender's 3rd argument
    unsigned char OwnsBuffer; // +0x08  the destructor frees buffer when set
    unsigned char Pad_0x09[3]; // +0x09
};
static_assert(sizeof(PayloadCommonBuffer) == 0x0c, "buffer-family payload 0x0c");

// ch1 op 0x12 FLPACKET_COMMON_PLAYER_TRADE.
// Eight senders, all writing the same packet type with a different bitmask in SubType; the
// receiver switches on it. Each sub-type writes only the fields it needs and leaves the rest
// at the constructor's zeros.
struct PayloadCommonPlayerTrade {
    unsigned int SubType;       // 1, 2, 4, 8, 0x10, 0x20, 0x40 or 0x80
    unsigned int Reason;    // sub-type 2 only (TerminateTrade); its values are not known
    unsigned int ShipID;    // every sub-type except 2; what it names is not known for every sub-type
    unsigned int Money;         // sub-type 4 only (SetTradeMoney)
    unsigned char Accepted;    // sub-type 0x40 only (AcceptTrade)
    unsigned char Pad_0x11[3];
    unsigned int EquipArchID;   // sub-types 8 / 0x10
    unsigned int EquipCount;    // sub-types 8 / 0x10
    float EquipStatus;          // sub-type 8 only
    unsigned short EquipID;     // sub-types 8 / 0x10
    unsigned short Pad_0x22;
};

// ch1 op 0x14 FLPACKET_COMMON_JETTISONCARGO, packet size 0x2c -> payload 0x0c.
// Same order as JettisonCargoInfo.
struct PayloadCommonJettisonCargo {
    unsigned int ObjectID;    // +0x00
    unsigned short ItemID;    // +0x04
    unsigned short Pad_0x06;  // +0x06
    unsigned int Count;       // +0x08
};
static_assert(sizeof(PayloadCommonJettisonCargo) == 0x0c, "JETTISONCARGO payload 0x0c");

// ch1 op 0x15 FLPACKET_COMMON_ACTIVATETHRUSTERS, packet size 0x28 -> payload 0x08.
struct PayloadCommonActivateThrusters {
    unsigned int ObjectID;      // +0x00
    unsigned char Activate;    // +0x04
    unsigned char Pad_0x05[3];  // +0x05
};
static_assert(sizeof(PayloadCommonActivateThrusters) == 0x08, "ACTIVATETHRUSTERS payload 0x08");

// ch1 op 0x1b FLPACKET_COMMON_POP_UP_DIALOG.
// Each FmtStr is sized, allocated and flattened with Common's FmtStr::Flatten; the receiver
// unflattens it.
struct PayloadCommonPopUpDialog {
    unsigned int TitleSize;     // flattened size of the 1st FmtStr
    void* TitleData;          // flattened bytes of the 1st FmtStr
    unsigned int TextSize;     // flattened size of the 2nd FmtStr
    void* TextData;          // flattened bytes of the 2nd FmtStr
    // Button bits (1 yes, 2 no, 4 later, 8 ok/close): server -> client the buttons to show
    // (freelancer.exe's NNMissionMessagePopUp), client -> server the one clicked
    // (IServerImpl::PopUpDialog's only field).
    unsigned int Buttons;
};

// ch1 op 0x1d FLPACKET_COMMON_TRACTOROBJECTS. Same shape as TractorObjectsInfo; the id
// vector's ELEMENTS are copied into the packet.
struct PayloadCommonTractorObjects {
    unsigned int ObjectID;
    unsigned short TractorEquipID;
    unsigned short Pad_0x06;
    RetailVector<unsigned int> TargetIDs;  // element stride 4
};

// ch2 0x3d FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE. The first dword is the equipment handle
// the packet owns (see Containers.h); Flag and ObjectID are written by the sender directly.
struct PayloadServerRemoteObjectCargoUpdate {
    unsigned int EquipHandle;    // owned by the packet
    // IClient::SendServerRemoteObjectCargoUpdate's flag: Server.dll always passes 1 and
    // freelancer.exe's handler never reads it; its meaning is not known.
    unsigned char Flag;
    unsigned int ObjectID;       // the ship whose cargo is synced (Server passes Ship->Id)
};

// The three channel-1 codecs live in src/Network/RPCLocal/PayloadChannel1.cpp.
extern const RPCPayloadCodec g_CommonPacketCodecs[];
extern const unsigned int COMMON_PACKET_CODEC_COUNT;

// ===========================================================================
// Channel-2 payload structures (server -> client).
//
// Sender and receiver as for channel 1. Two conventions differ from channel 1:
//   1. For one family of types the literal 1 that replaces the session id is passed by
//      reference, because the method takes uint const&; those senders also dereference
//      their own first argument. Each codec notes which convention its type uses.
//   2. Four types (0x02, 0x06, 0x0a, 0x21) deliver out of file-static storage instead of a
//      stack struct (not re-entrant in the original either).
// ===========================================================================

// --- shared shapes -------------------------------------------------------

// payload 0x04: one dword written by value. Registry size 0x24.
struct PayloadServerDword {
    unsigned int Field_0x00;
};
static_assert(sizeof(PayloadServerDword) == 0x04, "ch2 dword payload 0x04");

// One float, moved through x87 by the sender.
struct PayloadServerFloat {
    float Field_0x00;
};

// payload 0x04: one byte; the packet constructor zeroes packet+0x20 and nothing writes the
// other three. Registry size 0x24.
struct PayloadServerByte {
    unsigned char Field_0x00;
    unsigned char Pad_0x01[3];
};
static_assert(sizeof(PayloadServerByte) == 0x04, "ch2 byte payload 0x04");

// payload 0x08: two dwords by value. Registry size 0x28.
struct PayloadServerDwordPair {
    unsigned int Field_0x00;
    unsigned int Field_0x04;
};
static_assert(sizeof(PayloadServerDwordPair) == 0x08, "ch2 dword-pair payload 0x08");

// payload 0x08: a sized blob the packet owns, written by the original's blob writer (block
// at packet+0x24, length at packet+0x20); the destructor frees it.
struct PayloadServerBlob {
    unsigned int Size;   // +0x00
    void* Buffer;        // +0x04  owned by the packet
};
static_assert(sizeof(PayloadServerBlob) == 0x08, "ch2 blob payload 0x08");

// payload 0x08: the same blob, fields reversed, written by a second blob writer. Only
// GFUPDATEAMBIENTSCRIPT uses it; its receiver reads the reversed order.
struct PayloadServerBlobReversed {
    void* Buffer;        // +0x00  owned by the packet
    unsigned int Size;   // +0x04
};
static_assert(sizeof(PayloadServerBlobReversed) == 0x08, "ch2 reversed-blob payload 0x08");

// --- per-type shapes -----------------------------------------------------

// ch2 0x49 FLPACKET_SERVER_SETHULLSTATUS: the float shape (PayloadServerFloat, the view of
// the original's shared float codec) under the name of IClient::SendServerSetHullStatus's
// argument.
struct PayloadServerSetHullStatus {
    float HullStatus;
};

// ch2 0x06 FLPACKET_SERVER_DESTROYOBJECT.
// The receiver delivers through file statics, writing the second field as a zero-extended
// dword. ServerDestroyObjectInfo is in IClientArgs.h.
struct PayloadServerDestroyObject {
    unsigned int ObjectID;
    unsigned char DestroyType;   // 0 vanish, 1 destroyed
};

// ch2 0x07 FLPACKET_SERVER_LAUNCH.
// Reordered: three leading dwords, then the argument's Vector, then its Quaternion (the
// argument struct holds them the other way round); the receiver is the strict inverse.
struct PayloadServerLaunch {
    unsigned int ShipID;
    unsigned int LaunchObjID;       // the object launched from
    unsigned int LaunchPosIndex;    // its LaunchPos index (-1: none)
    Vector Position;
    Quaternion Orientation;
};

// ServerLaunchInfo (the argument struct, built by Server.dll's IServerImpl::PlayerLaunch)
// is in IClientArgs.h.

// ch2 0x0a FLPACKET_SERVER_ACTIVATEOBJECT. The receiver delivers through file statics. The
// payload is the argument struct, so PayloadServerActivateObject is declared in
// IClientArgs.h.

// Three dwords, the view of the original's shared three-dword codec.
struct PayloadServerThreeDwords {
    unsigned int Field_0x00;
    unsigned int Field_0x04;
    unsigned int Field_0x08;
};

// ch2 0x0b FLPACKET_SERVER_LAND. Three dwords, order preserved: the payload is
// ServerLandInfo (IClientArgs.h) as it stands.
static_assert(sizeof(ServerLandInfo) == sizeof(PayloadServerThreeDwords),
              "LAND payload is ServerLandInfo");

// ch2 0x21 FLPACKET_SERVER_SYSTEM_SWITCH_OUT, size 0x28 -> payload 0x08. The payload is
// ServerSystemSwitchOutInfo (IClientArgs.h) as it stands.
static_assert(sizeof(ServerSystemSwitchOutInfo) == sizeof(PayloadServerDwordPair),
              "SYSTEM_SWITCH_OUT payload is ServerSystemSwitchOutInfo");

// ch2 0x27 FLPACKET_SERVER_REQUESTCREATESHIPRESP. The IClient method takes three arguments.
struct PayloadServerRequestCreateShipResp {
    unsigned char Success;   // 2nd argument, truncated to a byte
    unsigned int ShipID;    // 3rd argument
};

// ch2 0x2c FLPACKET_SERVER_CREATEMINE, size 0x68 -> payload 0x48.
// Eighteen fields; the wire swaps the groups at arg+0x10 and arg+0x1c and carries arg+0x0c
// as a word (the receiver leaves the upper half of its local untouched).
struct PayloadServerCreateMine {
    unsigned int ObjID;    // +0x00  <- arg +0x00
    unsigned int ArchetypeNickname;    // +0x04  <- arg +0x04
    unsigned int OwnerID;    // +0x08  <- arg +0x08
    unsigned short SubObjID;  // +0x0c  <- arg +0x0c (word only)
    unsigned short Pad_0x0e;
    unsigned int OrientWBits;    // +0x10  <- arg +0x1c
    unsigned int OrientXBits;    // +0x14  <- arg +0x20
    unsigned int OrientYBits;    // +0x18  <- arg +0x24
    unsigned int OrientZBits;    // +0x1c  <- arg +0x28
    unsigned int PosXBits;    // +0x20  <- arg +0x10
    unsigned int PosYBits;    // +0x24  <- arg +0x14
    unsigned int PosZBits;    // +0x28  <- arg +0x18
    unsigned int VelXBits;    // +0x2c  <- arg +0x2c
    unsigned int VelYBits;    // +0x30  <- arg +0x30
    unsigned int VelZBits;    // +0x34  <- arg +0x34
    unsigned int AngVelXBits;    // +0x38  <- arg +0x38
    unsigned int AngVelYBits;    // +0x3c  <- arg +0x3c
    unsigned int AngVelZBits;    // +0x40  <- arg +0x40
    unsigned int OwnerPlayer;    // +0x44  <- arg +0x44
};
static_assert(sizeof(PayloadServerCreateMine) == 0x48, "CREATEMINE payload 0x48");

// The argument struct is Server.dll's ServerCreateProjectileInfo (CreateInfo.h). The upper
// half of its sub-object id dword never crosses the wire.

// ch2 0x2e FLPACKET_SERVER_SETADDITEM.
// The sender fans an EquipDesc out into scalars and, unless IsInternal(), copies the
// hardpoint string into a block the packet owns. The receiver rebuilds the EquipDesc with
// the setters and interns the hardpoint with StringAlloc before SetHardpoint.
struct PayloadServerSetAddItem {
    unsigned int ArchID;
    int Count;
    unsigned int HardpointSize;     // strlen(EquipDesc.Hardpoint) + 1, or 0
    // The method's 2nd argument: Server's AddEquipmentItem result, 1 when the item was merged
    // into an existing stack, 0 when it was appended.
    unsigned int AddResult;
    unsigned int ID;                // the EquipDesc's id, zero-extended from a word
    float Health;
    unsigned char Equipped;
    unsigned char Mission;
    unsigned char Pad_0x1a[2];
    char* Hardpoint;                // owned by the packet, nullptr when internal
};

// ch2 0x2f FLPACKET_SERVER_SETREMOVEITEM. The IClient method takes four arguments.
// Wire order is not argument order: the 3rd argument (a word) first, then the 4th, then
// the 2nd.
struct PayloadServerSetRemoveItem {
    unsigned int ItemID;    // 3rd argument, zero-extended from a word
    unsigned int Count;    // 4th argument
    unsigned int RemoveResult;    // 2nd argument
};

// payload 0x10: four dwords, the view of the original's shared four-dword codec. For
// the packets that use it with a vector behind the first dword, XBits..ZBits are that
// vector's bits; the codec moves them as dwords, which is why they are not declared float.
struct PayloadServerFourDwords {
    unsigned int Field_0x00;
    unsigned int XBits;
    unsigned int YBits;
    unsigned int ZBits;
};
static_assert(sizeof(PayloadServerFourDwords) == 0x10, "four-dword payload 0x10");

// ch2 0x31 FLPACKET_SERVER_EXPLODEASTEROIDMINE, size 0x30 -> payload 0x10.
// Server.dll's MineExplosion (IClientArgs.h, built by CSrvMedMine::Update), order preserved
// both ways, the Vector as raw bits.
struct PayloadServerExplodeAsteroidMine {
    unsigned int MineID;            // +0x00
    unsigned int OffsetXBits;       // +0x04
    unsigned int OffsetYBits;       // +0x08
    unsigned int OffsetZBits;       // +0x0c
};
static_assert(sizeof(PayloadServerExplodeAsteroidMine) == sizeof(PayloadServerFourDwords),
              "EXPLODEASTEROIDMINE payload 0x10");

// ch2 0x33 FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE.
// Width asymmetry: the sender widens the objective index (a byte) to a dword and carries the
// state as a word; the receiver writes back a byte and a zero-extended dword.
struct PayloadServerSetMissionObjectiveState {
    unsigned int MissionID;
    unsigned int ObjectiveIndex;    // zero-extended from a byte
    unsigned short State;  // a word
};

// ServerMissionObjectiveStateInfo is in IClientArgs.h (built by Server.dll's
// pub::Player::SetMissionObjectiveState).

// ch2 0x38 FLPACKET_SERVER_ITEMTRACTORED, size 0x2c -> payload 0x0c:
// PayloadServerItemTractored is in IClientArgs.h (built by StarSystem::TractorLoot).

// ch2 0x3c FLPACKET_SERVER_REPAIROBJECT.
// The middle field travels as a zero-extended dword and comes back as a word.
struct PayloadServerRepairObject {
    unsigned int ObjectID;
    unsigned int EquipID;    // zero-extended from a word
    unsigned int Points;
};

// ServerRepairObjectInfo (the argument struct, also read by freelancer.exe /
// RemoteClient.dll) is in IClientArgs.h.

// ch2 0x41 FLPACKET_SERVER_BURNFUSE. Straight copy both ways, mixed widths.
struct PayloadServerBurnFuse {
    unsigned int SourceID;
    unsigned int ObjectID;
    unsigned int FuseID;
    unsigned short SubObjID;
    unsigned short Pad_0x0e;
    unsigned int AtTBits;
    unsigned int LifetimeBits;
    unsigned char Lit;
    unsigned char Pad_0x19[3];
};

// ch2 0x44 FLPACKET_SERVER_REQUEST_RETURNED. The IClient method takes five arguments.
// The receiver zero-extends the first byte and sign-extends the other two.
struct PayloadServerRequestReturned {
    unsigned int ShipID;    // 2nd argument
    unsigned char RequestType;   // 3rd argument, delivered zero-extended
    signed char Response;     // 4th argument, delivered sign-extended
    signed char Extra;     // 5th argument, delivered sign-extended
    unsigned char Pad_0x07;
};

// A dword and a byte, the view of the original's shared dword-and-byte codec.
struct PayloadServerDwordByte {
    unsigned int Field_0x00;
    unsigned char Field_0x04;
};

// ch2 0x46 FLPACKET_SERVER_MARKOBJ. The receiver zero-extends the byte into
// IClient::SendServerMarkObj's markType.
struct PayloadServerMarkObj {
    unsigned int ObjectID;          // 2nd argument
    unsigned char MarkType;         // 3rd argument, truncated to a byte
};

// ch2 0x47 FLPACKET_SERVER_CFGINTERFACENOTIFICATION. The payload is the argument struct;
// PayloadServerCfgInterfaceNotification is in IClientArgs.h.

// ch2 0x4a FLPACKET_SERVER_SETGUIDEDTARGET. The IClient method takes four arguments.
struct PayloadServerSetGuidedTarget {
    unsigned int GuidedID;    // 2nd argument
    unsigned int TargetID;    // 3rd argument
    unsigned short TargetSubObjID;  // 4th argument, truncated to a word
};

// ch2 0x4b FLPACKET_SERVER_SET_CAMERA. The payload is the argument struct built by
// pub::Player::SetCamera; PayloadServerSetCamera is in IClientArgs.h.

// ch2 0x51 FLPACKET_SERVER_USE_ITEM, size 0x28 -> payload 0x08:
// PayloadServerUseItem is in IClientArgs.h (built by StarSystem::UseItem).

// ch2 0x01 FLPACKET_SERVER_CONNECTRESPONSE.
// Not sent by an IClient method: the client pump sends it on its first run with a literal 1
// in the only field. Its receiver is the one channel-2 case without a leading 1: it passes
// ClientID alone.
struct PayloadServerConnectResponse {
    unsigned int ClientID;    // always the literal 1
};

// ch2 0x08 FLPACKET_SERVER_CHARSELECTVERIFIED, size 0x30 -> payload 0x10.
// A straight copy with one hole: neither side touches +0x04, so the original delivers stack
// garbage there; here it is zero (as for CREATEMINE and REPAIROBJECT).
struct PayloadServerCharSelectVerified {
    unsigned int VibeHandle;    // +0x00
    unsigned int Unused_0x04;   // +0x04  never written, never read
    unsigned int ServerTimeLo;    // +0x08
    unsigned int ServerTimeHi;    // +0x0c
};
static_assert(sizeof(PayloadServerCharSelectVerified) == 0x10, "CHARSELECTVERIFIED payload 0x10");

// ch2 0x22 FLPACKET_SERVER_SYSTEM_SWITCH_IN. The receiver delivers through a file static.
// The payload is the argument struct; PayloadServerSystemSwitchIn is in IClientArgs.h.

// ch2 0x2a FLPACKET_SERVER_ADJUSTATTITUDE, size 0x28 -> payload 0x08. The payload is the
// argument struct; PayloadServerAdjustAttitude is in IClientArgs.h.

// ch2 0x53 FLPACKET_SERVER_FORMATION_UPDATE.
// The receiver reads the three dwords back as floats -- a Vector rebuilt on its stack and
// passed by address.
struct PayloadServerFormationUpdate {
    unsigned int LeaderID;    // 2nd argument, delivered by value
    Vector Offset;              // the 3rd argument's first three floats
};

// ch2 0x57 FLPACKET_SERVER_SET_MUSIC.
// The sender serializes six of its seven arguments (not the session id). The receiver
// zero-extends the byte and passes the float by value.
struct PayloadServerSetMusic {
    unsigned int SpaceMusic;
    unsigned int DangerMusic;
    unsigned int BattleMusic;
    unsigned int OverrideMusic;
    unsigned char NoLoop;   // delivered zero-extended
    float Fade;           // moved through x87 by the sender
};

// ===========================================================================
// The two multi-method channel-2 opcodes: like ch1 PLAYER_TRADE, the IClient method is
// picked by a field of the payload, not by the routing header.
// ===========================================================================

// ch2 0x52 FLPACKET_SERVER_PLAYERLIST.
//
// Discriminator: Kind, compared against 0, 1 and 2 by the receiver. The constructor seeds
// 3, which falls to the default branch and delivers nothing -- "no message", not a fourth
// kind.
//
//   kind 0: SendServerPlayerListClear, no payload at all.
//   kind 1: SendServerPlayerListAdd, (1, name, playerID, bool).
//   kind 2: SendServerPlayerListRemove, (1, playerID).
//
// Name is a wide string the packet owns, set by a setter that frees the old string,
// _wcsdup's the new one and stores PlayerID. kind 2 passes a null string, kind 0 two nulls,
// so only kind 1 carries one.
struct PayloadServerPlayerList {
    unsigned int Kind;          // 0, 1 or 2; the constructor's 3 means "nothing to send"
    wchar_t* Name;              // malloc'd copy, freed by the packet
    unsigned int PlayerID;
    unsigned char AlreadyPresent;   // delivered as bool: nonzero is true
    unsigned char Pad_0x0d[3];
};

// The kind values (PLAYER_LIST_KIND_*) are public, in IClientArgs.h, because
// RemoteClient / RemoteServer encode and decode the same discriminator.

// MISCOBJUPDATE's two containers are the standard ones:
//   * Text is the original's VC6 basic_string<unsigned short> -- wide: the encoder doubles
//     the character count, and the decoder allocates len*2+2 and measures with wcslen. The
//     port holds std::wstring.
//   * IDs is the original's VC6 std::vector<unsigned int>; AddID is its push_back.
// Both are members of CServerMiscObjUpdatePacket (PacketRegistry.cpp), built by its
// constructor.

// ch2 0x54 FLPACKET_SERVER_MISCOBJUPDATE.
//
// Discriminator: the Flags bitmask. The receiver tests it seven times in a fixed order and
// may fire more than one method from one packet; each sender sets the bits its fields need
// through nine one-line setters (OR the bit, one store):
//
//   0x0001 GroupID                    0x0010 Text
//   0x0002 MissionID, MissionSetBy    0x0020 Affiliation
//   0x0004 PlayerID                   0x0040 Rank
//   0x0008 ObjectID                   0x0080 SystemID
//   0x0100 an IDs push_back
//
// Bit 0x0008 is never tested by the receiver. The method for bit 0x0001 depends on bit
// 0x0004:
//
//   0x0009 -> the object-group method (1, objectID, groupID)
//   0x0005 -> the player-group method (1, playerID, groupID)
//
// Sender variant -> mask:
//   MISC_OBJ_UPDATE_VARIANT_OBJECT_GROUP  0x0009
//   MISC_OBJ_UPDATE_VARIANT_MISSION       0x0002
//   MISC_OBJ_UPDATE_VARIANT_MOTD          0x0010 (a wide string)
//   MISC_OBJ_UPDATE_VARIANT_AFFILIATION   0x0028
//   MISC_OBJ_UPDATE_VARIANT_RANK          0x0044 (the word is zero-extended)
//   MISC_OBJ_UPDATE_VARIANT_PLAYER_GROUP  0x0005
//   MISC_OBJ_UPDATE_VARIANT_SYSTEM        0x0084
//   MISC_OBJ_UPDATE_VARIANT_FORMATION     0x0100 (const std::vector<uint>&)
struct PayloadServerMiscObjUpdate {
    unsigned short Flags;             // the constructor zeroes this word and nothing more
    unsigned int PlayerID;          // flag 0x0004
    unsigned int ObjectID;          // flag 0x0008
    unsigned short Rank;        // flag 0x0040
    unsigned int SystemID;          // flag 0x0080
    unsigned int GroupID;          // flag 0x0001
    unsigned int MissionID;          // flag 0x0002
    unsigned int MissionSetBy;          // flag 0x0002
    std::wstring Text;                // flag 0x0010

    unsigned int Field_0x30;          // zeroed by the constructor, no sender ever writes it
    unsigned int Affiliation;          // flag 0x0020; the constructor seeds it with -1
    std::vector<unsigned int> IDs;    // flag 0x0100
    // Low byte of the IDs element count, stored by every push_back (0 when Begin is null).
    // The encoder writes it before the elements and the decoder uses it as the loop bound,
    // so a zero here drops the whole array on the wire.
    unsigned char IDCount;

    // Defined in PayloadChannel2.cpp.
    void SetText(const std::wstring& source);

    // Defined in PayloadChannel2.cpp.
    void AddID(unsigned int value);
};
// The port's struct is larger than the original's (std::wstring / std::vector are not
// VC6's 0x10 bytes each); CServerMiscObjUpdatePacket holds it as a typed member, so the
// class is 0x20 + sizeof(this struct).

// The sender variant, prepended to the argument dwords the way SendTradePacket prepends
// PLAYER_TRADE's sub-type. One value per IClient::SendServerMiscObjUpdate* method, in
// declaration order, named after the method's suffix.
const unsigned int MISC_OBJ_UPDATE_VARIANT_OBJECT_GROUP = 0;
const unsigned int MISC_OBJ_UPDATE_VARIANT_MISSION     = 1;
const unsigned int MISC_OBJ_UPDATE_VARIANT_MOTD        = 2;
const unsigned int MISC_OBJ_UPDATE_VARIANT_AFFILIATION = 3;
const unsigned int MISC_OBJ_UPDATE_VARIANT_RANK        = 4;
const unsigned int MISC_OBJ_UPDATE_VARIANT_PLAYER_GROUP = 5;
const unsigned int MISC_OBJ_UPDATE_VARIANT_SYSTEM      = 6;
const unsigned int MISC_OBJ_UPDATE_VARIANT_FORMATION   = 7;

// ===========================================================================
// ch2 0x05 FLPACKET_SERVER_DAMAGEOBJECT -- retail registry 0x40, payload 0x20 (the port
// sizes it from PayloadServerDamageObject, see there).
//
// The payload is { dword, a std::list, a four-field tail }: payload+0x00 = A1, then the
// sender assigns A2 into payload+0x04 -- the three-phase std::list assignment, then a tail
// of one byte and three dwords. The receiver is the mirror.
//
// The tail is copied shallow both ways (never deep-copied or freed): four plain fields, not
// a std::vector, whatever its { byte, ptr, ptr, ptr } shape suggests.

// The original's DamageList: a std::list of DamageEntry, then the Destroyed byte (hence the
// byte copy) and three dwords (Cause, InflictorID, InflictorOwner). The original's
// create-object header codec builds the default entry: SubObjID = SUBOBJ_ID_NONE stored as
// a word, HitPts = -1.0f (untouched), Fate = 0; its encoder ships SubObjID as a word, then
// Fate, then HitPts.

// ch2 0x05 DAMAGEOBJECT holds the real Common.dll DamageList (DamageList.h). The original's
// packet constructor builds it in place behind ObjectID; the sender assigns into it and the
// receiver assigns it into a stack DamageList. The port's DamageList follows the build's
// std::list size (0x1c Release, 0x20 Debug / DebugASan) rather than the original's, so the
// class is sized as the 0x20 header plus this struct (PacketRegistry.cpp) and holds it as a
// typed member.
struct PayloadServerDamageObject {
    unsigned int ObjectID;        // +0x00  the 2nd argument, by value
    DamageList Damage;              // +0x04
};
// The offset contract, not retail's byte count: the payload starts right after the
// 0x20-byte packet header, and the list object follows the one argument dword.
static_assert(sizeof(CDAPacket) == 0x20, "payload starts at packet+0x20");
static_assert(offsetof(PayloadServerDamageObject, Damage) == sizeof(unsigned int),
              "DAMAGEOBJECT: the DamageList follows the by-value argument dword");

// ===========================================================================
// ch2 0x28 FLPACKET_SERVER_CREATELOOT.
//
// The payload is { dword, byte, a std::list of loot records }. Both sides hold an array of
// records on the caller's side and a std::list on the wire.
//
// As in the original (docs/re/packet_format_quirks.md): the sender writes the record's
// orientation X into OrientXBits and its Y into OrientYBits, and the receiver copies
// OrientYBits back into X and OrientXBits into Y, so X and Y trade places across the wire.
// The other sixteen moves are strict inverses.

// The caller's record is Server.dll's ServerLootDesc (CreateInfo.h), default-constructed on
// the receiving side. Its Units moves as a word; its Field_0x44 never travels.

// The record as it travels.
struct RPCLootWireRecord {
    unsigned int LootID;
    unsigned int ContentsNickname;
    unsigned int ContentsHitPtsBits;
    unsigned short Units;
    unsigned int ContainerNickname;
    unsigned int HitPtsBits;
    unsigned int NameOverride;
    unsigned int PosXBits;
    unsigned int PosYBits;
    unsigned int PosZBits;
    unsigned int VelXBits;
    unsigned int VelYBits;
    unsigned int VelZBits;
    unsigned int OrientWBits;        // the sender seeds it with 1.0f
    unsigned int OrientYBits;        // the record's Y; the receiver puts it back into X
    unsigned int OrientXBits;        // the record's X; the receiver puts it back into Y
    unsigned int OrientZBits;
    unsigned char MarkedBy;
    unsigned char Temporary;
};

struct RPCLootWireNode {
    RPCLootWireNode* Next;
    RPCLootWireNode* Prev;
    RPCLootWireRecord Value;
};

struct RPCLootWireList {
    unsigned char Allocator;
    RPCLootWireNode* Head;
    unsigned int Size;
};

struct PayloadServerCreateLoot {
    unsigned int OwnerID;
    unsigned char Kind;       // the low byte of the argument's Kind
    RPCLootWireList Items;
};

// The argument struct is Server.dll's ServerCreateLootRequest (CreateInfo.h). The
// receiver stores the payload byte back as a dword into Kind (four bytes wide, only its low
// byte ships), zeroes the two bytes after it, and both sides read the record count as a
// byte.

// ===========================================================================
// ch2 0x2d FLPACKET_SERVER_CREATECOUNTER -- registry 0x68, payload 0x48.
//
// Eighteen field moves each way, strict inverses; the argument struct is 0x48 too, only the order differs. The
// literal 1 travels by reference on both sides.
struct PayloadServerCreateCounter {
    unsigned int ArchetypeNickname;        // +0x00 <- argument+0x04
    unsigned int ObjID;        // +0x04 <- argument+0x00
    unsigned int OwnerPlayer;        // +0x08 <- argument+0x44
    unsigned int OwnerID;        // +0x0c <- argument+0x08
    unsigned short SubObjID;      // +0x10 <- argument+0x0c, a word on both sides
    unsigned short Pad_0x12;        // +0x12
    unsigned int OrientWBits;        // +0x14 <- argument+0x1c
    unsigned int OrientXBits;        // +0x18 <- argument+0x20
    unsigned int OrientYBits;        // +0x1c <- argument+0x24
    unsigned int OrientZBits;        // +0x20 <- argument+0x28
    unsigned int PosXBits;        // +0x24 <- argument+0x10
    unsigned int PosYBits;        // +0x28 <- argument+0x14
    unsigned int PosZBits;        // +0x2c <- argument+0x18
    unsigned int VelXBits;        // +0x30 <- argument+0x2c
    unsigned int VelYBits;        // +0x34 <- argument+0x30
    unsigned int VelZBits;        // +0x38 <- argument+0x34
    unsigned int AngVelXBits;        // +0x3c <- argument+0x38
    unsigned int AngVelYBits;        // +0x40 <- argument+0x3c
    unsigned int AngVelZBits;        // +0x44 <- argument+0x40
};
static_assert(sizeof(PayloadServerCreateCounter) == 0x48, "CREATECOUNTER payload 0x48");

// The argument struct is Server.dll's ServerCreateProjectileInfo (CreateInfo.h),
// the record CREATEMINE sends too.

// ===========================================================================
// ch2 0x37 FLPACKET_SERVER_CREATEGUIDED -- registry 0x58, payload 0x38.
//
// Fourteen moves each way, strict inverses, a rotation: the argument's first eight dwords go to payload+0x18..,
// its tail +0x20..+0x34 to payload+0x00..+0x14. The literal 1 travels by reference.
struct PayloadServerCreateGuided {
    unsigned int OwnerPlayer;        // +0x00 <- argument+0x2c
    unsigned int ArchetypeNickname;        // +0x04 <- argument+0x28
    unsigned int OwnerID;        // +0x08 <- argument+0x30
    unsigned short SubObjID;      // +0x0c <- argument+0x34, a word on both sides
    unsigned short Pad_0x0e;        // +0x0e
    unsigned int TargetID;        // +0x10 <- argument+0x20
    unsigned short TargetSubObjID;      // +0x14 <- argument+0x24, a word on both sides
    unsigned short Pad_0x16;        // +0x16
    unsigned int ObjID;        // +0x18 <- argument+0x00
    unsigned int PosXBits;        // +0x1c <- argument+0x04
    unsigned int PosYBits;        // +0x20 <- argument+0x08
    unsigned int PosZBits;        // +0x24 <- argument+0x0c
    unsigned int OrientWBits;        // +0x28 <- argument+0x10
    unsigned int OrientXBits;        // +0x2c <- argument+0x14
    unsigned int OrientYBits;        // +0x30 <- argument+0x18
    unsigned int OrientZBits;        // +0x34 <- argument+0x1c
};
static_assert(sizeof(PayloadServerCreateGuided) == 0x38, "CREATEGUIDED payload 0x38");

// The argument struct is ServerCreateGuidedInfo (CreateInfo.h), built by Server.dll.

// ===========================================================================
// ch2 0x32 FLPACKET_SERVER_REQUESTSPACESCRIPT.
//
// The literal 1 travels by value here, unlike its neighbours.
//
// The argument's name goes through a block writer (operator new(len+1) into Name, len+1
// into NameSize); the receiver copies it back into the argument's fixed name field,
// stopping on NUL.
//
// CameraModeWire is a two-value enum remap of the argument's camera mode:
//   sender   1 -> 1, 2 -> 0 (anything else keeps the constructor's seed, 1)
//   receiver 0 -> 2, else 1
struct PayloadServerRequestSpaceScript {
    unsigned int ObjectID;
    unsigned int NameSize;          // strlen(name) + 1
    unsigned int PosXBits;
    unsigned int PosYBits;
    unsigned int PosZBits;
    unsigned char CameraModeWire;       // the enum remap above
    unsigned char Pad_0x15[3];
    char* Name;                     // owned by the packet
};

// The argument record (ServerRequestSpaceScriptInfo) and REQUEST_SPACE_SCRIPT_NAME_SIZE are
// in IClientArgs.h; Server.dll builds the record and freelancer.exe reads it.

// ===========================================================================
// ch2 0x4e FLPACKET_SERVER_SETDIRECTIVE -- registry 0xb4, payload 0x94.
//
// The payload is the IClient method's argument struct verbatim (the receiver copies 0x94
// bytes). Built by pub::AI::SubmitDirective; PayloadServerSetDirective is in IClientArgs.h.

// ===========================================================================
// The flattened-FmtStr family: ch2 0x29, 0x2b (no FmtStr, but the same relation list),
// 0x34, 0x35 and 0x45.
//
// The original uses four FmtStr functions of Common.dll, all declared in FmtStr.h:
// FmtStr::Flatten, FmtStr::Unflatten, the destructor and FmtStr::Val::GetFlattenedSize.
//
// Senders that do not call GetFlattenedSize inline it (0x34, 0x45, 0x35 and ch1 0x1b):
// tag 0x4e -> 0x17, tag 0x21 -> the recursive walk plus 3, anything else -> 7 -- the same
// as FmtStr::Val::GetFlattenedSize in FmtStr.cpp. Per-FmtStr base is 6: the mad-lib id
// dword plus the ushort node count.

// The 8-byte element the reputation types carry: the wire view of Common.dll's
// Reputation::Relation {GroupID, Feeling}, both dwords moved as raw bits. Server.dll
// allocates the array as operator new(Reputation::GroupCount() * 8) and fills it through
// Reputation::Vibe::Get.
struct RPCRelation {
    unsigned int GroupID;        // +0x00  Reputation::Relation::GroupID
    unsigned int FeelingBits;        // +0x04  Reputation::Relation::Feeling, as float bits
};
static_assert(sizeof(RPCRelation) == 0x08, "reputation relation element is 8 bytes");
static_assert(sizeof(RPCRelation) == sizeof(::Reputation::Relation),
              "RPCRelation is the wire view of Reputation::Relation");

// Retail's list node is operator new(0xc) and its value is a pointer to a separately
// allocated 8-byte element -- std::list<Relation*>, not std::list<Relation>. The receiver
// copies the pair out and frees the value straight away.
struct RPCRelationNode {
    RPCRelationNode* Next;
    RPCRelationNode* Prev;
    RPCRelation* Value;
};

struct RPCRelationList {
    unsigned char Allocator;        // VC6 allocator<T>: one byte, never read back
    RPCRelationNode* Head;         // dummy node; next == prev == itself when empty
    unsigned int Size;

    // The node half alone: the insert of a value the caller already allocated -- the
    // original's decoders new(8) the element before reading into it, so a failed read leaks
    // it.
    void Link(RPCRelation* block);
};

// ===========================================================================
// ch2 0x29 FLPACKET_SERVER_SETREPUTATION.
//
// The receiver calls the same IClient method: a straight relay, the argument struct
// identical on both sides.
// ===========================================================================
struct PayloadServerSetReputation {
    unsigned int NameASize;         // flattened size of the argument's NameA
    void* NameABuffer;
    unsigned int NameBSize;         // flattened size of the argument's NameB
    void* NameBBuffer;
    float Attitude;                 // the constructor seeds 0
    // The next five are the codec's presence-flag constants, not payload fields: the
    // constructor seeds 1, 2, 4, 8, 0x10, and the original's encoder and decoder read these
    // values to test against Flags.
    unsigned int MaskAffiliation;        // the constructor seeds 1
    unsigned int MaskNames;        // the constructor seeds 2
    unsigned int MaskDisplayName;        // the constructor seeds 4
    unsigned int MaskRelationsByte;        // the constructor seeds 8
    unsigned int MaskRelationsWord;        // the constructor seeds 0x10
    RPCRelationList Relations;
    // The presence mask; the constructor clears it, the encoder rebuilds it.
    unsigned char Flags;
    unsigned int VibeHandle;
    unsigned int Affiliation;        // the constructor seeds 0xffffffff
    unsigned int DisplayNameLength; // wcslen(the argument's DisplayName) + 1, in wchar_t
    wchar_t* DisplayName;           // operator new((len+1)*4)
};

// The argument struct (ServerSetReputationInfo, IClientArgs.h) is built on the stack by
// Server.dll's two call sites, whose trailing wide name is 0x30 bytes in both frames.
//
// As in the original: the single-player branch never fills Attitude and the other never
// fills Affiliation / Rank (each sets only what Reputation::Vibe::Get or ::AttitudeTowards
// returns), yet the sender serializes VibeHandle, Attitude and Affiliation regardless. Rank
// is never serialized.

// ===========================================================================
// ch2 0x2b FLPACKET_SERVER_SETGROUPFEELINGS.
//
// The receiver calls the same IClient method, a straight relay. The name travels as a
// narrow string; the relation list is the same std::list<Relation*>.
// ===========================================================================
struct PayloadServerSetGroupFeelings {
    char* Name;                     // operator new(strlen+1) + strncpy
    unsigned int NameSize;          // strlen(name) + 1
    RPCRelationList Relations;
};

// ServerSetGroupFeelingsInfo (the IClient method's argument) is in IClientArgs.h.

// ===========================================================================
// ch2 0x34 FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE.
//
// The receiver calls the same IClient method. The packet destructor frees TextBuffer and
// nothing else.
// ===========================================================================
struct PayloadServerReplaceMissionObjective {
    unsigned int MissionID;
    unsigned int State;             // zero-extended from the argument's state byte
    unsigned int TextSize;
    void* TextBuffer;
};

// ServerReplaceMissionObjectiveInfo is in IClientArgs.h (built by
// pub::Player::ReplaceMissionObjective).

// ===========================================================================
// ch2 0x45 FLPACKET_SERVER_SET_MISSION_MESSAGE.
//
// The receiver calls the same IClient method. The packet destructor frees TextBuffer.
// ===========================================================================
struct PayloadServerSetMissionMessage {
    unsigned int TextSize;
    void* TextBuffer;
    unsigned int Type;
};

// ServerSetMissionMessageInfo == SetMissionMessageInfo is in IClientArgs.h (built by
// DisplayMissionMessage).

// ===========================================================================
// ch2 0x35 FLPACKET_SERVER_SETMISSIONOBJECTIVES.
//
// The receiver calls the same IClient method. Two top-level FmtStrs plus a list of
// per-objective records, each its own allocation holding one more flattened FmtStr and a
// state byte.
// ===========================================================================
struct RPCMissionObjectiveRecord {
    unsigned char State;
    unsigned int TextSize;
    void* TextBuffer;
};

struct RPCMissionObjectiveNode {
    RPCMissionObjectiveNode* Next;
    RPCMissionObjectiveNode* Prev;
    RPCMissionObjectiveRecord* Value;  // a pointer, not an inline value
};

struct RPCMissionObjectiveList {
    unsigned char Allocator;
    RPCMissionObjectiveNode* Head;
    unsigned int Size;

    // Takes ownership of record (the sender hands over the block it just filled, and the
    // packet destructor frees it).
    void PushBack(RPCMissionObjectiveRecord* record);
};

struct PayloadServerSetMissionObjectives {
    unsigned int MissionID;
    unsigned int MissionType;        // zero-extended from the argument's type byte
    unsigned int TextASize;         // flattened size of the first FmtStr
    void* TextABuffer;
    unsigned int TextBSize;         // flattened size of the second FmtStr
    void* TextBBuffer;
    // Not written directly: PushBack bumps it on every push_back, in lockstep with the list
    // size.
    unsigned int Count;
    RPCMissionObjectiveList Objectives;
};

// ServerMissionObjectiveEntry / ServerSetMissionObjectivesInfo (the IClient method's
// argument) are in IClientArgs.h (built by CPlayerGroup::DelMember / SetMissionObjectives,
// pub::Player::SetMissionObjectives).

// ===========================================================================
// ch2 0x4d FLPACKET_SERVER_LOADHINT.
//
// The hint is a CCostumeHint (BaseProperties.h, derived from CBaseHint). rpclocal's own
// vtable thunks Serialize / UnSerialize / CleanUp to CCostumeHint's, in the order
// BaseProperties.h declares.
//
// Sender: Serialize into a stack pointer, a block writer copies the bytes into a
// packet-owned block, Kind takes CBaseHint::Kind, CleanUp releases the serializer's buffer.
//
// Receiver: only kind == 1 builds a hint (operator new, constructor, vtable swap,
// UnSerialize); the method is called with the literal 1 by reference, then the deleting
// destructor. kind != 1 still calls the method, with a null hint. The vtable swap is
// CRPCLocalCostumeHint in PayloadChannel2.cpp.
struct PayloadServerLoadHint {
    void* Buffer;                   // operator new(size) + the copy
    unsigned int Size;
    unsigned int Kind;              // CBaseHint::Kind
};

// ===========================================================================
// ch2 0x55 FLPACKET_SERVER_OBJECTCARGOUPDATE.
//
// The receiver builds an EquipDesc with Common's constructor and its SetID, SetArchID,
// SetCount, SetStatus, MakeInternal and SetEquipped.
//
// The sender reads the EquipDesc's id, archetype, count (truncated to a word), health and
// mission flag. The session id is by reference on both sides.
//
// The hardpoint and equipped never travel: the receiver uses MakeInternal() and
// SetEquipped(false).
struct PayloadServerObjectCargoUpdate {
    unsigned int ObjectID;          // the sender's 2nd dword argument
    unsigned int ArchID;
    unsigned short EquipID;
    unsigned short Count;           // word-truncated
    float Status;
    unsigned char Mission;
};

// ===========================================================================
// The "four dwords, eight ids, a count" block
//
// The same 13-dword struct (a Costume) appears in two places:
//   * ch2 0x4f SENDCOMM passes it by value: the sender copies 13 dwords off its argument
//     list into the payload; the receiver copies 13 dwords back out.
//   * ch2 0x03 CHARACTERINFO holds two inline in its record (the record ends exactly on the
//     second).
// The array capacity is 8 in both.
// ===========================================================================
struct RPCCostume {
    unsigned int Head;
    unsigned int Body;
    unsigned int LeftHand;
    unsigned int RightHand;
    unsigned int IDs[8];
    int Count;
};

// ch2 0x4f FLPACKET_SERVER_SENDCOMM.
//
// The sender takes 23 dword arguments A0..A22 (A0 the session id, which never travels);
// the receiver reads every field back:
//
//   A1       SenderID
//   A2       ReceiverID
//   A3       VoiceID
//   A4..A16  CommCostume, the 13-dword block
//   A17      CaptionIDs
//   A18      TextIDs
//   A19      TextCount, a signed byte
//   A20      PermutationIDs
//   A21      DurationBits, a float
//   A22      not read -- the receiver passes 0
//
// As in the original:
//   * TextCount is a byte on the wire though the sender takes a dword, and the reader
//     sign-extends it: a count of 0x80..0xff arrives negative at the method.
//   * ReceiverIsOwnShip is never read by the delivery path, but the original's wire codec
//     pair uses it as the discriminator for the costume block: when it is zero the encoder
//     skips CommCostume and the decoder zeroes it. The constructor defaults it to 1.
struct PayloadServerSendComm {
    unsigned int SenderID;
    unsigned int ReceiverID;
    unsigned int VoiceID;
    RPCCostume CommCostume;
    unsigned int CaptionIDs;
    unsigned int* TextIDs;           // operator new(A19 << 2), copied from A18
    unsigned char TextCount;      // the low byte of A19
    unsigned int PermutationIDs;
    // A float, moved as its raw bits.
    unsigned int DurationBits;
    unsigned char ReceiverIsOwnShip;       // the low byte of A22; never read back
};

// The channel-2 codecs live in PayloadChannel2.cpp. The payloads of 0x03 CHARACTERINFO,
// 0x04 CREATESHIP and 0x42 CREATESOLAR are declared in Containers.h, next to the
// container mirrors they are built from.
extern const RPCPayloadCodec g_ServerPacketCodecs[];
extern const unsigned int SERVER_PACKET_CODEC_COUNT;

// ===========================================================================
// Channel-3 payload structures (client -> server, the IServer direction).
//
// The sender is the IServerImpl method, the receiver the channel-3 case of
// RPCDispatchToServer, which calls one method of the real IServer (g_RealServer); the
// IServer signatures in Pub.h agree with every field order. Where the sender permutes its
// argument struct (OBJCOLLISION, BADLANDSOBJCOLLISION, REQMODIFYITEM, REQINVINCIBILITY,
// CREATENEWCHAR) the receiver is the strict inverse.
//
// Argument order: the session id is usually the last IServer argument, never serialized;
// the receiver supplies the connection id the pump passes in. A few methods take the session
// first (InterfaceItemUsed, RTCDone, AbortMission, MissionSaveB, SetManeuver); for those
// the original serializes the second argument.
//
// Marshal() argument convention for channel 3: args[i] is the i-th dword argument
// after this, in the order src/include/Server/Pub.h declares it.
// ===========================================================================

// --- generic shapes, reused by many opcodes -------------------------------

// payload 0x04. ch3 0x04, 0x07, 0x0b, 0x0d, 0x0e, 0x0f, 0x13, 0x15, 0x1b, 0x1c, 0x24,
// 0x35, 0x3b, 0x41, 0x45, 0x46, 0x47.
struct PayloadClientDword {
    unsigned int Field_0x00;
};
static_assert(sizeof(PayloadClientDword) == 0x04, "ch3 single-dword payload 0x04");

// payload 0x04: one float. ch3 0x3b REQHULLSTATUS, 0x46 REQDIFFICULTYSCALE (encoded through
// x87 by the original's shared float codec, decoded as a dword).
struct PayloadClientFloat {
    float Field_0x00;
};
static_assert(sizeof(PayloadClientFloat) == 0x04, "ch3 float payload 0x04");

// Two dwords. ch3 0x19, 0x2b, 0x3e, 0x43.
struct PayloadClientDwordPair {
    unsigned int Field_0x00;
    unsigned int Field_0x04;
};

// payload 0x0c. ch3 0x11 GFGOODSELL, 0x3c GFGOODVAPORIZED, 0x2f SETMANEUVER, 0x3f HAIL.
struct PayloadClientDwordTriple {
    unsigned int Field_0x00;
    unsigned int Field_0x04;
    unsigned int Field_0x08;
};
static_assert(sizeof(PayloadClientDwordTriple) == 0x0c, "ch3 dword-triple payload 0x0c");

// Four dwords. ch3 0x12 GFGOODBUY, 0x37 COMMCOMPLETE.
struct PayloadClientDwordQuad {
    unsigned int Field_0x00;
    unsigned int Field_0x04;
    unsigned int Field_0x08;
    unsigned int Field_0x0c;
};

// --- per-opcode views of the generic shapes --------------------------------
// The wire codecs keep the shapes above; the marshallers and receivers use these. Names
// come from freelancer.exe's callers.

// ch3 0x19 REQREMOVEITEM: IServer::ReqRemoveItem(ushort, int, uint), the equip id
// zero-extended into the first dword.
struct PayloadClientReqRemoveItem {
    unsigned int EquipID;         // read back as a word
    unsigned int Count;
};

// ch3 0x2b CARGOSCAN: IServer::SPScanCargo(uint const&, uint const&, uint).
struct PayloadClientScanCargo {
    unsigned int ScannerID;
    unsigned int TargetID;
};

// ch3 0x3e LAUNCHCOMPLETE: Common's CLaunchAction hands the ship's IObjAffect the base
// object's id; freelancer.exe forwards it with the ship's own id.
struct PayloadClientLaunchComplete {
    unsigned int BaseObjID;
    unsigned int ShipID;
};

// ch3 0x43 JUMPINCOMPLETE: Common's CJumpInAction hands the ship's IObjAffect the arrival
// system's id; freelancer.exe forwards it with the ship's own id.
struct PayloadClientJumpInComplete {
    unsigned int SystemID;
    unsigned int ShipID;
};

// ch3 0x3f HAIL: the target panel's comm button sends (own ship, hailed object, own system).
struct PayloadClientHail {
    unsigned int ShipID;          // +0x00
    unsigned int TargetID;        // +0x04
    unsigned int SystemID;        // +0x08
};
static_assert(sizeof(PayloadClientHail) == sizeof(PayloadClientDwordTriple),
              "HAIL payload 0x0c");

// ch3 0x37 COMMCOMPLETE: the comm HUD reports (sender, receiver, last line's id, result).
struct PayloadClientCommComplete {
    unsigned int SenderID;
    unsigned int ReceiverID;
    unsigned int MsgID;
    unsigned int Result;          // CommResult
};

// ch3 0x12 GFGOODBUY: IServer::GFGoodBuy(GFGoodBuyInfo const&, uint); the sender copies the
// struct's four dwords straight through (MarshalGFGoodBuy), the receiver rebuilds it
// in the same order.
struct PayloadClientGFGoodBuy {
    unsigned int BaseID;          // +0x00  GFGoodBuyInfo+0x00
    unsigned int Null04;          // +0x04  GFGoodBuyInfo+0x04, always 0 from the client
    unsigned int GoodID;          // +0x08  GFGoodBuyInfo+0x08
    unsigned int Count;           // +0x0c  GFGoodBuyInfo+0x0c
};
static_assert(sizeof(PayloadClientGFGoodBuy) == sizeof(PayloadClientDwordQuad),
              "GFGOODBUY payload 0x10");
static_assert(offsetof(PayloadClientGFGoodBuy, Count) == 0x0c, "GFGOODBUY payload +0x0c");

// --- per-opcode shapes ----------------------------------------------------

// ch3 0x01 FLPACKET_CLIENT_LOGIN, packet size 0x424 -> payload 0x404.
// Sender IServerImpl::Login, receiver the LOGIN case of RPCDispatchToServer.
//
// The sender wcscpy's LoginInfo's AccountName and Password into two wchar_t[256] stack
// buffers, puts the CreateFlag byte behind them and copies 0x402 bytes into the packet. The
// receiver wcsncpy's them into a file-static LoginInfo (caps 0x28 and 0x10 wide
// characters), NUL-terminates both and stores the flag byte.
//
// Deviation: the original copies the whole stack window, so bytes past each string's NUL
// are uninitialised; the marshal zeroes the payload first.
struct PayloadClientLogin {
    wchar_t AccountName[0x100];   // +0x000  wcscpy'd, receiver re-caps it at 0x28 wchars
    wchar_t Password[0x100];      // +0x200  wcscpy'd from LoginInfo::Password, re-capped at 0x10
    unsigned char CreateFlag;     // +0x400  <- LoginInfo::CreateFlag
    unsigned char Pad_0x401[3];
};
static_assert(sizeof(PayloadClientLogin) == 0x404, "LOGIN payload 0x404");

// ch3 0x03 FLPACKET_CLIENT_MUNCOLLISION.
// Sender IServerImpl::SPMunitionCollision. Identity mapping of SPMunitionCollisionInfo; the
// receiver rebuilds the struct field by field on its own stack and calls
// IServer::SPMunitionCollision with it.
struct PayloadClientMunCollision {
    unsigned int ProjectileArchID;
    unsigned int AttackerID;
    unsigned int ObjectID;
    unsigned short SubObjID;    // the only 2-byte write on either side
    unsigned short Pad_0x0e;
    unsigned int HitPosX;
    unsigned int HitPosY;
    unsigned int HitPosZ;
};

// ch3 0x06 FLPACKET_CLIENT_SELECTCHARACTER and ch3 0x3a FLPACKET_CLIENT_DESTROYCHAR,
// payload 0x200. The senders do CharacterID::operator= into the payload; the receiver passes
// the payload to IServer::CharacterSelect / DestroyCharacter. The payload is a CharacterID
// (static_assert in IServerTypes.h), so no wire struct is declared.

// ch3 0x08 FLPACKET_CLIENT_REQUESTBASEINFO and 0x09 REQUESTLOCATIONINFO,
// size 0x28 -> payload 0x08.
// The session id (2nd argument) is dropped; the bool 3rd argument travels as a byte.
struct PayloadClientInfoRequest {
    unsigned int ID;              // +0x00  base / location id
    unsigned char Full;          // +0x04
    unsigned char Pad_0x05[3];
};
static_assert(sizeof(PayloadClientInfoRequest) == 0x08, "REQUEST*INFO payload 0x08");

// ch3 0x0c FLPACKET_CLIENT_OBJCOLLISION.
// Sender IServerImpl::SPObjCollision. The sender swaps the two halves of
// SPObjCollisionInfo, so the target's id leads on the wire; the receiver swaps them back.
struct PayloadClientObjCollision {
    unsigned int ObjectID;          // <- SPObjCollisionInfo::TargetID
    unsigned short SubObjID;
    unsigned short Pad_0x06;
    unsigned int TargetObjectID;
    unsigned short TargetSubObjID;
    unsigned short Pad_0x0e;
    unsigned int DamageBits;
};

// ch3 0x14 FLPACKET_CLIENT_MISSIONRESPONSE.
// Sender IServerImpl::MissionResponse.
struct PayloadClientMissionResponse {
    unsigned int OfferID;         // <- 1st argument
    unsigned int OfferKind;       // <- 2nd argument (ulong)
    unsigned char Accepted;      // <- 3rd argument
    unsigned char Pad_0x09[3];
};

// ch3 0x18 FLPACKET_CLIENT_REQADDITEM.
// Sender IServerImpl::ReqAddItem. The hardpoint string goes through a block writer (block
// in Hardpoint, length in HardpointSize); the packet owns the copy. The receiver calls
//   ReqAddItem(ArchID, Hardpoint, Count, Health, Mounted, session).
struct PayloadClientReqAddItem {
    unsigned int ArchID;
    int Count;
    unsigned int HardpointSize;   // written by the block writer
    float Health;
    unsigned char Mounted;
    unsigned char Pad_0x11[3];
    char* Hardpoint;              // packet-owned copy
};

// ch3 0x1a FLPACKET_CLIENT_REQMODIFYITEM.
// Sender IServerImpl::ReqModifyItem, through a block writer of its own. The first three
// fields are in a different order from REQADDITEM: Count leads, the equip id comes third.
struct PayloadClientReqModifyItem {
    int Count;
    unsigned int HardpointSize;   // written by the block writer
    unsigned int EquipID;         // zero-extended from a ushort, read back as a word
    float Health;
    unsigned char Mounted;
    unsigned char Pad_0x11[3];
    char* Hardpoint;              // packet-owned copy
};

// ch3 0x1e FLPACKET_CLIENT_SAVEGAME.
// Sender IServerImpl::SaveGame: CharacterID::operator= into CharID, then a wide-string
// writer copies count*2 bytes into Description and the wide-character count into
// DescriptionCount. The receiver calls IServer::SaveGame and never reads the count.
struct PayloadClientSaveGame {
    unsigned char CharID[0x200];      // a CharacterID
    wchar_t* Description;             // packet-owned wide string copy
    unsigned int DescriptionCount;    // in wide characters, including the NUL
};

// ch3 0x20 FLPACKET_CLIENT_MINEASTEROID.
// Sender IServerImpl::MineAsteroid flattens the Vector inline; the receiver rebuilds it on
// its own stack and calls IServer::MineAsteroid.
struct PayloadClientMineAsteroid {
    unsigned int SystemID;
    float PositionX;              // <- Vector::x
    float PositionY;
    float PositionZ;
    unsigned int LootID;
    unsigned int SecondaryLoot;
    unsigned int Quantity;
};

// ===========================================================================
// ch3 0x22 FLPACKET_CLIENT_DBGCREATESHIP.
//
// The original's encoder and decoder are strict inverses; its destructor frees exactly the
// four packet-owned blocks.
//
// Constructor defaults: the two Vectors zero, Orientation the identity {1,0,0,0},
// everything after it zero; the first five dwords are left uninitialised by the original.
// CClientDebugCreateShipPacket in PacketRegistry.cpp reproduces it.
//
// Four variable-length blocks, element widths from the codec arithmetic:
//   * NameCharCount   -> NameChars, 2 bytes per element (a wide string, count in characters)
//   * BlockASize      -> BlockA, 1 byte
//   * BlockBSize      -> BlockB, 1 byte
//   * DwordArrayCount -> DwordArray, 4 bytes (a dword array)
// Counts and pointers are not adjacent for three of the four (the original's field order).
//
// The type is registered but never built in release (the ch3 dispatcher answers it with an
// FDUMP), so the remaining dwords have only codec-proven widths and keep Field_0xNN names.
struct PayloadClientDbgCreateShip {
    unsigned int Field_0x00;        // codec-only (no sender in release)
    unsigned int Field_0x04;        // codec-only (no sender in release)
    unsigned int Field_0x08;        // codec-only (no sender in release)
    unsigned int Field_0x0c;        // codec-only (no sender in release)
    unsigned int Field_0x10;        // codec-only (no sender in release)
    Vector Field_0x14;              // codec-only (no sender in release)
    Vector Field_0x20;              // codec-only (no sender in release)
    Quaternion Orientation;         // constructor default {1,0,0,0}
    unsigned int Field_0x3c;        // codec-only (no sender in release)
    wchar_t* NameChars;             // packet-owned
    unsigned int NameCharCount;     // in wide characters
    unsigned int BlockASize;        // in bytes
    unsigned int BlockBSize;        // in bytes
    unsigned int Field_0x50;        // codec-only (no sender in release)
    unsigned int Field_0x54;        // codec-only (no sender in release)
    unsigned int Field_0x58;        // codec-only (no sender in release)
    unsigned int Field_0x5c;        // codec-only (no sender in release)
    unsigned int DwordArrayCount;   // element count, not a byte count
    unsigned int* DwordArray;       // packet-owned
    void* BlockA;                   // packet-owned
    void* BlockB;                   // packet-owned
};

// ch3 0x25 FLPACKET_CLIENT_DBGDESTROYOBJECT.
// No sender in release (only the constructor writes the packet; the dispatcher answers with
// an FDUMP). The original's codec pair moves a dword and a word and nothing else; meanings
// are unknown.
struct PayloadClientDbgDestroyObject {
    unsigned int Field_0x00;      // codec-only (no sender in release, the dispatcher FDUMPs the type)
    unsigned short Field_0x04;    // codec-only (no sender in release, the dispatcher FDUMPs the type)
};

// ch3 0x27 FLPACKET_CLIENT_TRADERESPONSE, size 0x28 -> payload 0x08.
// Sender IServerImpl::TradeResponse uses channel 2's blob writer: length at payload+0x00,
// owned copy at payload+0x04. The receiver calls
// TradeResponse(payload+0x04, payload+0x00, Session).
struct PayloadClientBlob {
    unsigned int Size;            // +0x00
    void* Buffer;                 // +0x04  packet-owned copy
};
static_assert(sizeof(PayloadClientBlob) == 0x08, "TRADERESPONSE payload 0x08");

// ch3 0x2d FLPACKET_CLIENT_DBGCONSOLE.
// The original's encoder and decoder move the leading dword and then a 128-byte run.
//
// The 128-byte run is copied whole, not as a NUL-terminated string (no length prefix either
// way), so bytes past the terminator go out as they sit in the packet.
//
// Debug-only type with no sender in rpclocal, so nothing fixes the dword's meaning.
struct PayloadClientDbgConsole {
    unsigned int Field_0x00;      // codec-only: no sender in release, the dispatcher FDUMPs the type
    char Text[128];          // fixed 128-byte run, sent in full
};

// ch3 0x31 FLPACKET_CLIENT_REQUEST_EVENT.
// Sender IServerImpl::RequestEvent. The original truncates the int first argument and the
// ulong fifth argument to a byte each on the wire (an information loss). The fields are
// IObjAffect::RequestEvent's arguments: freelancer.exe sends the ship's own id, *targetID,
// *secondID and flag; Server.dll passes them on to the ship.
struct PayloadClientRequestEvent {
    unsigned char EventType;      // <- int, truncated
    unsigned char Pad_0x01[3];
    unsigned int ShipID;
    unsigned int TargetID;
    unsigned int SecondID;
    unsigned char Flag;          // <- ulong, truncated
    unsigned char Pad_0x11[3];
};

// ch3 0x32 FLPACKET_CLIENT_REQUEST_CANCEL.
// Sender IServerImpl::RequestCancel, same truncation habit.
struct PayloadClientRequestCancel {
    unsigned char EventType;      // <- int, truncated
    unsigned char Pad_0x01[3];
    unsigned int ShipID;
    unsigned int TargetID;
    // IServer::RequestCancel's 4th argument (a byte); it lands in DOCK_CANCEL msg[2], which
    // Content never reads.
    unsigned char Field_0x0c;
    unsigned char Pad_0x0d[3];
};

// ch3 0x39 FLPACKET_CLIENT_CREATENEWCHAR.
// Sender IServerImpl::CreateNewCharacter: wcsncpy(scratch, info->Name, 0x40), zero the last
// wide character, CreateCharacterInfo's four dwords behind the name, then the whole payload
// into the packet. The receiver wcscpy's the name into a file-static CreateCharacterInfo and
// restores the four dwords.
//
// The wire name window is 0x40 wide characters while CreateCharacterInfo::Name is 0x18 (the
// original's wcsncpy count exceeds the field; it stops at the NUL and pads).
struct PayloadClientCreateNewChar {
    wchar_t Name[0x40];
    unsigned int FactionID;
    unsigned int BaseID;
    unsigned int PackageID;
    unsigned int PilotID;
};

// ch3 0x3d FLPACKET_CLIENT_BADLANDSOBJCOLLISION, size 0x2c -> payload 0x0c.
// Sender IServerImpl::SPBadLandsObjCollision rotates the three fields of
// SPBadLandsObjCollisionInfo; the receiver rotates them back.
struct PayloadClientBadLandsObjCollision {
    unsigned int ObjectID;        // +0x00  <- SPBadLandsObjCollisionInfo+0x04
    unsigned short SubObjID;    // +0x04  <- +0x08
    unsigned short Pad_0x06;
    unsigned int BadLandsObjID;      // +0x08  <- +0x00
};
static_assert(sizeof(PayloadClientBadLandsObjCollision) == 0x0c, "BADLANDSOBJCOLLISION payload 0x0c");

// ch3 0x40 FLPACKET_CLIENT_REQUEST_USE_ITEM.
// Sender IServerImpl::SPRequestUseItem, identity mapping of SPUseItem.
struct PayloadClientUseItem {
    unsigned int ObjectID;
    unsigned short ItemID;
    unsigned short Count;
};

// ch3 0x44 FLPACKET_CLIENT_REQINVINCIBILITY, size 0x28 -> payload 0x08.
// Sender IServerImpl::SPRequestInvincibility writes the reason at +0x04 and the bool at
// +0x05, the reverse of the argument order; the receiver crosses them back.
struct PayloadClientInvincibility {
    unsigned int ShipID;          // +0x00
    unsigned char Reason;         // +0x04  InvincibilityReason, one byte on the wire
    unsigned char Invincible;    // +0x05
    unsigned char Pad_0x06[2];
};
static_assert(sizeof(PayloadClientInvincibility) == 0x08, "REQINVINCIBILITY payload 0x08");

// ===========================================================================
// Channel-3 codec table. The deliver side calls the real IServer inside Server.dll, not
// IClient, so it has its own signature.
// ===========================================================================
struct IServer;
class IChatServer;

// The interfaces Server.dll handed back. IServerImpl::Startup publishes both, Shutdown
// clears them, RPCDispatchToServer is their only reader.
extern IServer* g_RealServer;
extern IChatServer* g_RealChatServer;

// Rebuilds the original's argument list out of the payload and makes the single IServer
// call that the dispatcher's matching case makes. sessionID is the dispatcher's own
// argument, which the original substitutes wherever the session id was dropped.
typedef bool (*RPCServerBoundDeliverFn)(const CDAPacket* packet, IServer* server, unsigned int sessionID);

// The channel-3 counterpart of RPCDeliverAs (Payloads.h, top).
template<auto deliver>
bool RPCDeliverToServerAs(const CDAPacket* packet, IServer* server, unsigned int sessionID) {
    typedef typename RPCCodecPacket<decltype(deliver)>::Type PacketType;
    return deliver(*static_cast<PacketType*>(packet), server, sessionID);
}

struct RPCServerBoundCodec {
    unsigned short Channel;
    unsigned short Opcode;
    const char* Name;              // the retail FLPACKET_* string
    unsigned short PayloadSize;    // registry size minus the 0x20 base
    RPCMarshalFn Marshal;         // nullptr for the debug types retail never sends
    RPCServerBoundDeliverFn Deliver;
};

// The channel-3 codecs live in src/Network/RPCLocal/PayloadChannel3.cpp.
extern const RPCServerBoundCodec g_ClientPacketCodecs[];
extern const unsigned int CLIENT_PACKET_CODEC_COUNT;

// nullptr for a channel/opcode with no channel-3 codec (only 0x0a GFREQUESTSHIPINFO).
const RPCServerBoundCodec* RPCFindServerBoundCodec(unsigned int channel, unsigned int opcode);

// The client-side dispatcher for channels 1 and 3.
// Returns true when the packet was routed into a real IServer method.
bool RPCDispatchToServer(CDAPacket* packet, unsigned int sessionID);

// Bodies of the exported non-virtual members IServerImpl::HandleCharacterInfo
// (ch2 0x03) and IServerImpl::HandleDamageObject (ch2 0x05).
// clientID is the value both pass as the IClient slot's first argument. Defined in
// PayloadChannel2.cpp beside their codecs.
__declspec(dllexport) bool RPCHandleCharacterInfo(const CDAPacket* packet, IClient* client, unsigned int clientID);
__declspec(dllexport) bool RPCHandleDamageObject(const CDAPacket* packet, IClient* client, unsigned int clientID);
