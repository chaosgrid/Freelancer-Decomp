// The channel-2 (server to client) packet types, marshalled and delivered the way retail does
// it: each type's Marshal fills the payload from the IClient slot's arguments and its Deliver
// calls the real IClient in freelancer.exe.
//
// Retail: rpclocal.dll, the channel-2 cases of IServerImpl::HandlePacket.

#include "Payloads.h"
#include "PacketClasses.h"
#include "Containers.h"
#include "RPC/IClient.h"
#include "Common/Archetype.h"
// The COMMON.DLL reputation calls of ch2 0x04 / 0x42, and SinglePlayer().
#include "Common/CmnMisc.h"
#include "RPC/IClientArgs.h"
#include "Port/BitCast.h"

#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <new>

// Channel 2 is one-way: rpclocal's IClient (called by Server.dll) serializes, and
// IServerImpl::HandlePacket deserializes into the real IClient in freelancer.exe. Each layout
// is read from the sender (the IClient method), the receiver (the channel-2 case of
// IServerImpl::HandlePacket) and the registry size. Where the sender permutes the argument
// struct (LAUNCH, CREATEMINE, SETREMOVEITEM) the receiver's permutation is its strict inverse.
//
// Two retail conventions channel 1 does not use (see the channel-2 section of Payloads.h):
//   * the "1" that replaces the session id is passed by reference where the slot takes
//     uint const&;
//   * four types deliver out of file-static storage instead of a stack temporary.

// ---------------------------------------------------------------------------
// Shared helpers. The block writers (RPCCopyBlock) and strlen (RPCStringLength) are in
// Payloads.h.
// ---------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    // Float fields are moved as bit patterns: the original copies them as integers, not
    // through the x87 stack. Reading a float field: BitCast<unsigned int>. Writing one goes
    // through this memcpy: the assignment `out = BitCast<float>(bits)` goes through the x87
    // stack in some deliver functions, which would quiet a signalling NaN.
    void RPCSetFloatBits(float& out, unsigned int bits) {
        std::memcpy(&out, &bits, sizeof(bits));
    }

    // The payload member, written with no size test. Senders store field by field rather
    // than via RPCPayloadWrite, which would also write the pad bytes retail leaves untouched.

    // ===========================================================================
    // Generic marshallers. The original repeats these shapes across dozens of types; the
    // codec table below shows which types use each one. A shape that serves several packet
    // classes is a template on the class.
    // ===========================================================================

    // Field_0x00 = the 2nd argument, by value.
    template<typename PacketType>
    bool MarshalServerDword(PacketType& packet, const unsigned int* args, unsigned int argCount) {
        PayloadServerDword* wire = &packet.Wire;
        wire->Field_0x00 = args[1];
        return true;
    }

    // Field_0x00 = the dword the 2nd argument points to. Used where the method takes a const
    // reference.
    bool MarshalServerDwordByRef(CServerSetStoryCuePacket& packet,
                                     const unsigned int* args, unsigned int argCount) {
        PayloadServerDword* wire = &packet.Wire;
        wire->Field_0x00 = *reinterpret_cast<const unsigned int*>(args[1]);
        return true;
    }

    // Field_0x00 = the low byte of the 2nd argument; the three bytes after it are not touched.
    bool MarshalServerByte(CServerGFMissionVendorWhyEmptyPacket& packet,
                               const unsigned int* args, unsigned int argCount) {
        PayloadServerByte* wire = &packet.Wire;
        wire->Field_0x00 = (unsigned char)(args[1] & 0xff);
        return true;
    }

    // Field_0x00 = the byte the 2nd argument points to; the three bytes after it are not
    // touched.
    bool MarshalServerByteByRef(CServerLoginResponsePacket& packet,
                                    const unsigned int* args, unsigned int argCount) {
        PayloadServerByte* wire = &packet.Wire;
        wire->Field_0x00 = *reinterpret_cast<const unsigned char*>(args[1]);
        return true;
    }

    // Field_0x00 = 2nd argument, Field_0x04 = 3rd argument.
    template<typename PacketType>
    bool MarshalServerDwordPair(PacketType& packet, const unsigned int* args, unsigned int argCount) {
        // Some senders store the two in the other order; same bytes.
        PayloadServerDwordPair* wire = &packet.Wire;
        wire->Field_0x00 = args[1];
        wire->Field_0x04 = args[2];
        return true;
    }

    // Size = the 3rd argument, Buffer = an owned copy of the buffer at the 2nd
    // argument.
    // Retail: 0x06d97b00
    template<typename PacketType>
    bool MarshalServerBlob(PacketType& packet, const unsigned int* args, unsigned int argCount) {
        PayloadServerBlob* wire = &packet.Wire;
        wire->Buffer = RPCCopyBlock(reinterpret_cast<const void*>(args[1]), args[2]);
        wire->Size = args[2];
        return true;
    }

    // The same, fields the other way round.
    // Retail: 0x06d90a00
    bool MarshalServerBlobReversed(CServerGFUpdateAmbientScriptPacket& packet,
                                       const unsigned int* args, unsigned int argCount) {
        PayloadServerBlobReversed* wire = &packet.Wire;
        wire->Buffer = RPCCopyBlock(reinterpret_cast<const void*>(args[1]), args[2]);
        wire->Size = args[2];
        return true;
    }

    // Empty payload (REVERT_CAMERA, CANCEL_MUSIC): the bare CDAPacket base.
    bool MarshalServerEmpty(CDAPacket*, const unsigned int*, unsigned int) {
        return true;
    }

    // ===========================================================================
    // Generic delivery shapes.
    //
    // Retail passes the literal 1 in place of the session id on every channel-2 case; where the
    // slot takes uint const& it passes the address of a stack local holding 1 (...ByRef).
    // ===========================================================================

    // int / unsigned long parameters get the same 32 bits, converted explicitly.
#define RPC_SERVER_DELIVER_DWORD(FnName, PacketClass, SlotCall, ParamType)                     \
    static bool FnName(const PacketClass& packet, IClient* client, IChatClient*) {          \
        client->SlotCall(1u, static_cast<ParamType>(packet.Wire.Field_0x00));               \
        return true;                                                                        \
    }

#define RPC_SERVER_DELIVER_DWORD_BYREF(FnName, PacketClass, SlotCall, ParamType)               \
    static bool FnName(const PacketClass& packet, IClient* client, IChatClient*) {          \
        unsigned int one = 1u;                                                              \
        client->SlotCall(one, static_cast<ParamType>(packet.Wire.Field_0x00));              \
        return true;                                                                        \
    }

    // (1, payload+0x00, payload+0x04)
#define RPC_SERVER_DELIVER_PAIR(FnName, PacketClass, SlotCall)                                 \
    static bool FnName(const PacketClass& packet, IClient* client, IChatClient*) {          \
        client->SlotCall(1u, packet.Wire.Field_0x00, packet.Wire.Field_0x04);               \
        return true;                                                                        \
    }

    // (1, buffer, size) -- the blob shapes, buffer first then length, in either payload order
    // (PayloadServerBlob or PayloadServerBlobReversed).
#define RPC_SERVER_DELIVER_BLOB(FnName, PacketClass, SlotCall)                                 \
    static bool FnName(const PacketClass& packet, IClient* client, IChatClient*) {          \
        client->SlotCall(1u, static_cast<const unsigned char*>(packet.Wire.Buffer),         \
                         packet.Wire.Size);                                                 \
        return true;                                                                        \
    }

    // ===========================================================================
    // ch2 0x02 FLPACKET_SERVER_LOGINRESPONSE
    // The receiver copies the byte into a file static and passes the address of that static,
    // not of a temporary.
    // ===========================================================================
    unsigned char g_LoginResponseStatic = 0;

    bool DeliverLoginResponse(const CServerLoginResponsePacket& packet,
                              IClient* client, IChatClient*) {
        const PayloadServerByte& wire = packet.Wire;
        g_LoginResponseStatic = wire.Field_0x00;
        client->SendServerLoginResponse(1, g_LoginResponseStatic);
        return true;
    }

    // ===========================================================================
    // ch2 0x06 FLPACKET_SERVER_DESTROYOBJECT
    // The receiver delivers through a file-static pair (lazily initialised, atexit-registered
    // in the original).
    // ===========================================================================
    ServerDestroyObjectInfo g_DestroyObjectStatic = { 0, 0, { 0, 0, 0 } };

    bool MarshalDestroyObject(CServerDestroyObjectPacket& packet,
                              const unsigned int* args, unsigned int argCount) {
        const ServerDestroyObjectInfo* info =
            reinterpret_cast<const ServerDestroyObjectInfo*>(args[1]);
        PayloadServerDestroyObject* wire = &packet.Wire;
        wire->ObjectID = info->ObjectID;
        wire->DestroyType = info->DestroyType;
        return true;
    }

    bool DeliverDestroyObject(const CServerDestroyObjectPacket& packet,
                              IClient* client, IChatClient*) {
        const PayloadServerDestroyObject& wire = packet.Wire;
        g_DestroyObjectStatic.ObjectID = wire.ObjectID;
        // A zero-extended dword: the byte plus three cleared pad bytes.
        g_DestroyObjectStatic.DestroyType = wire.DestroyType;
        g_DestroyObjectStatic.Pad_0x05[0] = 0;
        g_DestroyObjectStatic.Pad_0x05[1] = 0;
        g_DestroyObjectStatic.Pad_0x05[2] = 0;
        client->SendServerDestroyObject(1, g_DestroyObjectStatic);
        return true;
    }

    // ===========================================================================
    // ch2 0x07 FLPACKET_SERVER_LAUNCH
    // ===========================================================================
    bool MarshalLaunch(CServerLaunchPacket& packet, const unsigned int* args,
                       unsigned int argCount) {
        const ServerLaunchInfo* info = reinterpret_cast<const ServerLaunchInfo*>(args[1]);
        PayloadServerLaunch wire;
        wire.ShipID = info->ShipID;
        wire.LaunchObjID = info->LaunchObjID;
        wire.LaunchPosIndex = info->LaunchPosIndex;
        wire.Position = info->Position;
        wire.Orientation = info->Orientation;
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverLaunch(const CServerLaunchPacket& packet, IClient* client,
                       IChatClient*) {
        const PayloadServerLaunch& wire = packet.Wire;
        ServerLaunchInfo info;
        info.ShipID = wire.ShipID;
        info.LaunchObjID = wire.LaunchObjID;
        info.LaunchPosIndex = wire.LaunchPosIndex;
        info.Orientation = wire.Orientation;
        info.Position = wire.Position;
        client->SendServerLaunch(1, info);
        return true;
    }

    // ===========================================================================
    // ch2 0x0a FLPACKET_SERVER_ACTIVATEOBJECT
    // The receiver delivers through file statics.
    // ===========================================================================
    PayloadServerActivateObject g_ActivateObjectStatic = { 0, 0, { 0, 0, 0 }, 0 };

    bool MarshalActivateObject(CServerActivateObjectPacket& packet,
                               const unsigned int* args, unsigned int argCount) {
        const PayloadServerActivateObject* info =
            reinterpret_cast<const PayloadServerActivateObject*>(args[1]);
        PayloadServerActivateObject* wire = &packet.Wire;
        wire->ObjectID = info->ObjectID;
        wire->ActivateParam = info->ActivateParam;
        wire->Activate = info->Activate;
        return true;
    }

    bool DeliverActivateObject(const CServerActivateObjectPacket& packet,
                               IClient* client, IChatClient*) {
        const PayloadServerActivateObject& wire = packet.Wire;
        g_ActivateObjectStatic.ObjectID = wire.ObjectID;
        g_ActivateObjectStatic.Activate = wire.Activate;
        g_ActivateObjectStatic.Pad_0x05[0] = 0;
        g_ActivateObjectStatic.Pad_0x05[1] = 0;
        g_ActivateObjectStatic.Pad_0x05[2] = 0;
        g_ActivateObjectStatic.ActivateParam = wire.ActivateParam;
        client->SendServerActivateObject(1, g_ActivateObjectStatic);
        return true;
    }

    // ===========================================================================
    // ch2 0x0b FLPACKET_SERVER_LAND
    // ===========================================================================
    // The payload is ServerLandInfo as it stands (the generic three-dword shape on the wire).
    bool MarshalThreeDwordsByRef(CServerLandPacket& packet, const unsigned int* args,
                                 unsigned int argCount) {
        const ServerLandInfo* info = reinterpret_cast<const ServerLandInfo*>(args[1]);
        ServerLandInfo* wire = &packet.Wire;
        wire->ShipID = info->ShipID;
        wire->BaseID = info->BaseID;
        wire->DockID = info->DockID;
        return true;
    }

    bool DeliverLand(const CServerLandPacket& packet, IClient* client, IChatClient*) {
        const ServerLandInfo& wire = packet.Wire;
        ServerLandInfo info;
        info.ShipID = wire.ShipID;
        info.DockID = wire.DockID;
        info.BaseID = wire.BaseID;
        client->SendServerLand(1, info);
        return true;
    }

    // ===========================================================================
    // ch2 0x21 FLPACKET_SERVER_SYSTEM_SWITCH_OUT
    // The receiver delivers through a file static. The payload is ServerSystemSwitchOutInfo
    // as it stands (the generic dword-pair shape on the wire).
    // ===========================================================================
    ServerSystemSwitchOutInfo g_SystemSwitchOutStatic = { 0, 0 };

    bool MarshalDwordPairByRef(CServerSystemSwitchOutPacket& packet,
                               const unsigned int* args, unsigned int argCount) {
        const ServerSystemSwitchOutInfo* info =
            reinterpret_cast<const ServerSystemSwitchOutInfo*>(args[1]);
        ServerSystemSwitchOutInfo* wire = &packet.Wire;
        wire->ShipID = info->ShipID;
        wire->GateID = info->GateID;
        return true;
    }

    bool DeliverSystemSwitchOut(const CServerSystemSwitchOutPacket& packet,
                                IClient* client, IChatClient*) {
        const ServerSystemSwitchOutInfo& wire = packet.Wire;
        g_SystemSwitchOutStatic.ShipID = wire.ShipID;
        g_SystemSwitchOutStatic.GateID = wire.GateID;
        client->SendServerSystemSwitchOut(1, g_SystemSwitchOutStatic);
        return true;
    }

    // ===========================================================================
    // ch2 0x27 FLPACKET_SERVER_REQUESTCREATESHIPRESP
    // ===========================================================================
    bool MarshalRequestCreateShipResp(CServerRequestCreateShipRespPacket& packet,
                                      const unsigned int* args, unsigned int argCount) {
        PayloadServerRequestCreateShipResp* wire = &packet.Wire;
        wire->ShipID = args[2];
        wire->Success = (unsigned char)(args[1] & 0xff);
        return true;
    }

    bool DeliverRequestCreateShipResp(const CServerRequestCreateShipRespPacket& packet,
                                      IClient* client, IChatClient*) {
        const PayloadServerRequestCreateShipResp& wire = packet.Wire;
        // The receiver pushes the byte zero-extended; the sender only ever stored a bool's 0/1.
        client->SendServerRequestCreateShipResp(1, wire.Success != 0, wire.ShipID);
        return true;
    }

    // ===========================================================================
    // ch2 0x2c FLPACKET_SERVER_CREATEMINE
    // The two field groups swap places on the wire and swap back on arrival.
    // ===========================================================================
    // The argument is Server.dll's ServerCreateProjectileInfo (the same record CREATECOUNTER
    // sends); all eighteen fields are copied as plain integers.
    bool MarshalCreateMine(CServerCreateMinePacket& packet, const unsigned int* args,
                           unsigned int argCount) {
        const ServerCreateProjectileInfo* info =
            reinterpret_cast<const ServerCreateProjectileInfo*>(args[1]);
        PayloadServerCreateMine wire;
        wire.ObjID = info->ObjID;
        wire.ArchetypeNickname = info->ArchetypeNickname;
        wire.OwnerID = info->OwnerID;
        wire.SubObjID = info->SubObjID;                                 // a word
        wire.Pad_0x0e = 0;
        wire.OrientWBits = BitCast<unsigned int>(info->Orientation.w);
        wire.OrientXBits = BitCast<unsigned int>(info->Orientation.x);
        wire.OrientYBits = BitCast<unsigned int>(info->Orientation.y);
        wire.OrientZBits = BitCast<unsigned int>(info->Orientation.z);
        wire.PosXBits = BitCast<unsigned int>(info->Position.x);
        wire.PosYBits = BitCast<unsigned int>(info->Position.y);
        wire.PosZBits = BitCast<unsigned int>(info->Position.z);
        wire.VelXBits = BitCast<unsigned int>(info->Velocity.x);
        wire.VelYBits = BitCast<unsigned int>(info->Velocity.y);
        wire.VelZBits = BitCast<unsigned int>(info->Velocity.z);
        wire.AngVelXBits = BitCast<unsigned int>(info->AngularVelocity.x);
        wire.AngVelYBits = BitCast<unsigned int>(info->AngularVelocity.y);
        wire.AngVelZBits = BitCast<unsigned int>(info->AngularVelocity.z);
        wire.OwnerPlayer = info->OwnerPlayer;
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverCreateMine(const CServerCreateMinePacket& packet, IClient* client,
                           IChatClient*) {
        const PayloadServerCreateMine& wire = packet.Wire;
        ServerCreateProjectileInfo info;
        info.ObjID = wire.ObjID;
        info.ArchetypeNickname = wire.ArchetypeNickname;
        info.OwnerID = wire.OwnerID;
        info.SubObjID = wire.SubObjID;
        // The original leaves this half of the local unset; here it is zero.
        info.Pad0e = 0;
        RPCSetFloatBits(info.Position.x, wire.PosXBits);
        RPCSetFloatBits(info.Position.y, wire.PosYBits);
        RPCSetFloatBits(info.Position.z, wire.PosZBits);
        RPCSetFloatBits(info.Orientation.w, wire.OrientWBits);
        RPCSetFloatBits(info.Orientation.x, wire.OrientXBits);
        RPCSetFloatBits(info.Orientation.y, wire.OrientYBits);
        RPCSetFloatBits(info.Orientation.z, wire.OrientZBits);
        RPCSetFloatBits(info.Velocity.x, wire.VelXBits);
        RPCSetFloatBits(info.Velocity.y, wire.VelYBits);
        RPCSetFloatBits(info.Velocity.z, wire.VelZBits);
        RPCSetFloatBits(info.AngularVelocity.x, wire.AngVelXBits);
        RPCSetFloatBits(info.AngularVelocity.y, wire.AngVelYBits);
        RPCSetFloatBits(info.AngularVelocity.z, wire.AngVelZBits);
        info.OwnerPlayer = wire.OwnerPlayer;
        client->SendServerCreateMine(1, info);
        return true;
    }

    // ===========================================================================
    // ch2 0x2e FLPACKET_SERVER_SETADDITEM
    // ===========================================================================
    bool MarshalSetAddItem(CServerSetAddItemPacket& packet, const unsigned int* args,
                           unsigned int argCount) {
        const EquipDesc* desc = reinterpret_cast<const EquipDesc*>(args[2]);
        PayloadServerSetAddItem wire;
        wire.ArchID = desc->ArchID;
        wire.Count = desc->Count;
        wire.HardpointSize = 0;
        wire.AddResult = args[1];
        wire.ID = (unsigned int)desc->ID;
        wire.Health = desc->Health;
        wire.Equipped = desc->Equipped;
        wire.Mission = (unsigned char)(desc->Mission ? 1 : 0);
        wire.Pad_0x1a[0] = 0;
        wire.Pad_0x1a[1] = 0;
        wire.Hardpoint = nullptr;

        // The hardpoint travels only when EquipDesc::IsInternal() is false. Not the same as an
        // empty-string test: an internal item carries a non-empty interned cargo-bay name that
        // the original still omits.
        if (!desc->IsInternal()) {
            // Nothing is copied when the length is zero.
            const unsigned int length = RPCStringLength(desc->Hardpoint.Value);
            if (length != 0) {
                wire.Hardpoint = static_cast<char*>(RPCCopyBlock(desc->Hardpoint.Value, length + 1));
                wire.HardpointSize = length + 1;
            }
        }

        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverSetAddItem(const CServerSetAddItemPacket& packet, IClient* client,
                           IChatClient*) {
        const PayloadServerSetAddItem& wire = packet.Wire;
        // The original fills a Common.dll EquipDesc through the exported setters, in this order.
        EquipDesc desc;
        desc.SetArchID(wire.ArchID);
        desc.SetID((unsigned short)(wire.ID & 0xffff));   // as a word
        desc.SetCount(wire.Count);
        desc.SetStatus(wire.Health);
        desc.SetEquipped(wire.Equipped);
        // No setter for Mission; the original stores it straight into the struct.
        desc.Mission = (wire.Mission != 0);
        if (wire.HardpointSize != 0) {
            // StringAlloc interns the name in Common.dll's string cache so the EquipDesc keeps a
            // permanent pointer; the CacheString temporary is one pointer wide.
            CacheString interned;
            interned.Value = StringAlloc(wire.Hardpoint, false);
            desc.SetHardpoint(interned);
        } else {
            desc.MakeInternal();
        }
        client->SendServerSetAddItem(1, (int)wire.AddResult, desc);
        return true;
    }

    // ===========================================================================
    // ch2 0x2f FLPACKET_SERVER_SETREMOVEITEM
    // ===========================================================================
    bool MarshalSetRemoveItem(CServerSetRemoveItemPacket& packet,
                              const unsigned int* args, unsigned int argCount) {
        PayloadServerSetRemoveItem* wire = &packet.Wire;
        wire->RemoveResult = args[1];
        wire->ItemID = args[2] & 0xffff;
        wire->Count = args[3];
        return true;
    }

    bool DeliverSetRemoveItem(const CServerSetRemoveItemPacket& packet,
                              IClient* client, IChatClient*) {
        const PayloadServerSetRemoveItem& wire = packet.Wire;
        client->SendServerSetRemoveItem(1, (int)wire.RemoveResult,
                                        (unsigned short)(wire.ItemID & 0xffff),
                                        (int)wire.Count);
        return true;
    }

    // ===========================================================================
    // ch2 0x31 FLPACKET_SERVER_EXPLODEASTEROIDMINE
    // ===========================================================================
    // The argument is Server.dll's MineExplosion (built by CSrvMedMine::Update); floats as
    // bits.
    bool MarshalFourDwordsByRef(CServerExplodeAsteroidMinePacket& packet,
                                const unsigned int* args, unsigned int argCount) {
        const MineExplosion* info = reinterpret_cast<const MineExplosion*>(args[1]);
        PayloadServerExplodeAsteroidMine* wire = &packet.Wire;
        wire->MineID = info->MineID;
        wire->OffsetXBits = BitCast<unsigned int>(info->Offset.x);
        wire->OffsetYBits = BitCast<unsigned int>(info->Offset.y);
        wire->OffsetZBits = BitCast<unsigned int>(info->Offset.z);
        return true;
    }

    bool DeliverExplodeAsteroidMine(const CServerExplodeAsteroidMinePacket& packet,
                                    IClient* client, IChatClient*) {
        const PayloadServerExplodeAsteroidMine& wire = packet.Wire;
        MineExplosion info;
        info.MineID = wire.MineID;
        RPCSetFloatBits(info.Offset.x, wire.OffsetXBits);
        RPCSetFloatBits(info.Offset.y, wire.OffsetYBits);
        RPCSetFloatBits(info.Offset.z, wire.OffsetZBits);
        client->SendServerExplodeAsteroidMine(1, info);
        return true;
    }

    // ===========================================================================
    // ch2 0x33 FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE
    // The "1" travels by reference here.
    // ===========================================================================
    bool MarshalSetMissionObjectiveState(CServerSetMissionObjectiveStatePacket& packet,
                                         const unsigned int* args, unsigned int argCount) {
        // The byte index widens to a dword.
        const ServerMissionObjectiveStateInfo* info =
            reinterpret_cast<const ServerMissionObjectiveStateInfo*>(args[1]);
        PayloadServerSetMissionObjectiveState* wire =
            &packet.Wire;
        wire->MissionID = info->MissionID;
        wire->ObjectiveIndex = (unsigned int)info->ObjectiveIndex;
        wire->State = (unsigned short)(info->State & 0xffff);
        return true;
    }

    bool DeliverSetMissionObjectiveState(const CServerSetMissionObjectiveStatePacket& packet,
                                         IClient* client, IChatClient*) {
        const PayloadServerSetMissionObjectiveState& wire = packet.Wire;
        ServerMissionObjectiveStateInfo info;
        info.MissionID = wire.MissionID;
        info.ObjectiveIndex = (unsigned char)(wire.ObjectiveIndex & 0xff);
        info.Pad_0x05[0] = 0;
        info.Pad_0x05[1] = 0;
        info.Pad_0x05[2] = 0;
        info.State = (unsigned int)wire.State;
        unsigned int one = 1;
        client->SendServerSetMissionObjectiveState(one, info);
        return true;
    }

    // ===========================================================================
    // ch2 0x38 FLPACKET_SERVER_ITEMTRACTORED
    // ===========================================================================
    bool MarshalItemTractored(CServerItemTractoredPacket& packet,
                              const unsigned int* args, unsigned int argCount) {
        const PayloadServerItemTractored* info =
            reinterpret_cast<const PayloadServerItemTractored*>(args[1]);
        PayloadServerItemTractored* wire = &packet.Wire;
        wire->LootID = info->LootID;
        wire->ShipID = info->ShipID;
        wire->TractorEquipID = info->TractorEquipID;
        wire->UnitsTaken = info->UnitsTaken;
        return true;
    }

    bool DeliverItemTractored(const CServerItemTractoredPacket& packet,
                              IClient* client, IChatClient*) {
        const PayloadServerItemTractored& wire = packet.Wire;
        PayloadServerItemTractored info = wire;
        client->SendServerItemTractored(1, info);
        return true;
    }

    // ===========================================================================
    // ch2 0x3c FLPACKET_SERVER_REPAIROBJECT
    // The literal 1 is passed by value here, unlike most of its neighbouring methods.
    // ===========================================================================
    bool MarshalRepairObject(CServerRepairObjectPacket& packet,
                             const unsigned int* args, unsigned int argCount) {
        const ServerRepairObjectInfo* info =
            reinterpret_cast<const ServerRepairObjectInfo*>(args[1]);
        PayloadServerRepairObject* wire = &packet.Wire;
        wire->EquipID = (unsigned int)info->EquipID;
        wire->ObjectID = info->ObjectID;
        wire->Points = info->Points;
        return true;
    }

    bool DeliverRepairObject(const CServerRepairObjectPacket& packet, IClient* client,
                             IChatClient*) {
        const PayloadServerRepairObject& wire = packet.Wire;
        ServerRepairObjectInfo info;
        info.ObjectID = wire.ObjectID;
        info.EquipID = (unsigned short)(wire.EquipID & 0xffff);
        info.Pad_0x06 = 0;   // the original leaves this half unset; zero here
        info.Points = wire.Points;
        client->SendServerRepairObject(1, info);
        return true;
    }

    // ===========================================================================
    // ch2 0x41 FLPACKET_SERVER_BURNFUSE
    // ===========================================================================
    bool MarshalBurnFuse(CServerBurnFusePacket& packet, const unsigned int* args,
                         unsigned int argCount) {
        // Built by CSrvEqObj::LightFuse / UnlightFuse. Floats travel as bits; pad bytes are not
        // touched.
        const ServerBurnFuseInfo* info = reinterpret_cast<const ServerBurnFuseInfo*>(args[1]);
        PayloadServerBurnFuse* wire = &packet.Wire;
        wire->SourceID = info->SourceID;
        wire->ObjectID = info->ObjectID;
        wire->FuseID = info->FuseID;
        wire->SubObjID = info->SubObjID;
        wire->AtTBits = BitCast<unsigned int>(info->AtT);
        wire->LifetimeBits = BitCast<unsigned int>(info->Lifetime);
        wire->Lit = info->Lit;
        return true;
    }

    bool DeliverBurnFuse(const CServerBurnFusePacket& packet, IClient* client,
                         IChatClient*) {
        const PayloadServerBurnFuse& wire = packet.Wire;
        // Pads are copied as the wire carried them.
        ServerBurnFuseInfo info;
        info.SourceID = wire.SourceID;
        info.ObjectID = wire.ObjectID;
        info.FuseID = wire.FuseID;
        info.SubObjID = wire.SubObjID;
        info.Pad_0x0e = wire.Pad_0x0e;
        RPCSetFloatBits(info.AtT, wire.AtTBits);
        RPCSetFloatBits(info.Lifetime, wire.LifetimeBits);
        info.Lit = wire.Lit;
        info.Pad_0x19[0] = wire.Pad_0x19[0];
        info.Pad_0x19[1] = wire.Pad_0x19[1];
        info.Pad_0x19[2] = wire.Pad_0x19[2];
        unsigned int one = 1;
        client->SendServerBurnFuse(one, info);
        return true;
    }

    // ===========================================================================
    // ch2 0x43 FLPACKET_SERVER_SET_STORY_CUE
    // Both the session id and the payload dword travel by reference.
    // ===========================================================================
    bool DeliverSetStoryCue(const CServerSetStoryCuePacket& packet, IClient* client,
                            IChatClient*) {
        const PayloadServerDword& wire = packet.Wire;
        PayloadServerDword info = wire;
        unsigned int one = 1;
        client->SendServerSetStoryCue(one, info.Field_0x00);
        return true;
    }

    // ===========================================================================
    // ch2 0x44 FLPACKET_SERVER_REQUEST_RETURNED
    // ===========================================================================
    bool MarshalRequestReturned(CServerRequestReturnedPacket& packet,
                                const unsigned int* args, unsigned int argCount) {
        PayloadServerRequestReturned wire;
        wire.ShipID = args[1];
        wire.RequestType = (unsigned char)(args[2] & 0xff);
        wire.Response = (signed char)(args[3] & 0xff);
        wire.Extra = (signed char)(args[4] & 0xff);
        wire.Pad_0x07 = 0;
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverRequestReturned(const CServerRequestReturnedPacket& packet,
                                IClient* client, IChatClient*) {
        const PayloadServerRequestReturned& wire = packet.Wire;
        unsigned int one = 1;
        client->SendServerRequestReturned(one,
                       wire.ShipID,
                       (int)wire.RequestType,       // zero-extended
                       (int)wire.Response,       // sign-extended
                       (int)wire.Extra);      // sign-extended
        return true;
    }

    // ===========================================================================
    // ch2 0x46 FLPACKET_SERVER_MARKOBJ
    // ===========================================================================
    bool MarshalMarkObj(CServerMarkObjPacket& packet, const unsigned int* args,
                        unsigned int argCount) {
        PayloadServerMarkObj* wire = &packet.Wire;
        wire->ObjectID = args[1];
        wire->MarkType = (unsigned char)(args[2] & 0xff);
        return true;
    }

    bool DeliverMarkObj(const CServerMarkObjPacket& packet, IClient* client,
                        IChatClient*) {
        const PayloadServerMarkObj& wire = packet.Wire;
        unsigned int one = 1;
        client->SendServerMarkObj(one, wire.ObjectID, (int)wire.MarkType);
        return true;
    }

    // ===========================================================================
    // ch2 0x47 FLPACKET_SERVER_CFGINTERFACENOTIFICATION
    // ===========================================================================
    bool MarshalCfgInterfaceNotification(CServerCfgInterfaceNotificationPacket& packet,
                                         const unsigned int* args, unsigned int argCount) {
        const PayloadServerCfgInterfaceNotification* info =
            reinterpret_cast<const PayloadServerCfgInterfaceNotification*>(args[1]);
        PayloadServerCfgInterfaceNotification* wire =
            &packet.Wire;
        wire->NotifType = info->NotifType;
        wire->Param = info->Param;
        wire->Enable = info->Enable;
        return true;
    }

    bool DeliverCfgInterfaceNotification(const CServerCfgInterfaceNotificationPacket& packet,
                                         IClient* client, IChatClient*) {
        const PayloadServerCfgInterfaceNotification& wire = packet.Wire;
        PayloadServerCfgInterfaceNotification info;
        info.NotifType = wire.NotifType;
        info.Param = wire.Param;
        info.Enable = (unsigned char)((wire.Enable != 0) ? 1 : 0);
        info.Pad_0x09[0] = 0;
        info.Pad_0x09[1] = 0;
        info.Pad_0x09[2] = 0;
        unsigned int one = 1;
        client->SendServerCfgInterfaceNotification(one, info);
        return true;
    }

    // ===========================================================================
    // ch2 0x49 FLPACKET_SERVER_SETHULLSTATUS
    // The 2nd argument is the float itself, by value. The receiver passes the raw bits
    // straight back out.
    // ===========================================================================
    bool MarshalSetHullStatus(CServerSetHullStatusPacket& packet,
                              const unsigned int* args, unsigned int argCount) {
        // The original moves it through the x87 stack, which would quiet a signalling NaN;
        // here the bits are copied.
        std::memcpy(&packet.Wire.HullStatus, &args[1], sizeof(unsigned int));
        return true;
    }

    // ===========================================================================
    // ch2 0x4a FLPACKET_SERVER_SETGUIDEDTARGET
    // ===========================================================================
    bool MarshalSetGuidedTarget(CServerSetGuidedTargetPacket& packet,
                                const unsigned int* args, unsigned int argCount) {
        PayloadServerSetGuidedTarget* wire = &packet.Wire;
        wire->GuidedID = args[1];
        wire->TargetID = args[2];
        wire->TargetSubObjID = (unsigned short)(args[3] & 0xffff);
        return true;
    }

    bool DeliverSetGuidedTarget(const CServerSetGuidedTargetPacket& packet,
                                IClient* client, IChatClient*) {
        const PayloadServerSetGuidedTarget& wire = packet.Wire;
        client->SendServerSetGuidedTarget(1, wire.GuidedID, wire.TargetID, wire.TargetSubObjID);
        return true;
    }

    // ===========================================================================
    // ch2 0x4b FLPACKET_SERVER_SET_CAMERA
    // ===========================================================================
    bool MarshalSetCamera(CServerSetCameraPacket& packet, const unsigned int* args,
                          unsigned int argCount) {
        const PayloadServerSetCamera* info =
            reinterpret_cast<const PayloadServerSetCamera*>(args[1]);
        PayloadServerSetCamera wire = *info;
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverSetCamera(const CServerSetCameraPacket& packet, IClient* client,
                          IChatClient*) {
        const PayloadServerSetCamera& wire = packet.Wire;
        PayloadServerSetCamera info = wire;
        unsigned int one = 1;
        client->SendServerSetCamera(one, info);
        return true;
    }

    // ===========================================================================
    // ch2 0x4c FLPACKET_SERVER_REVERT_CAMERA / 0x58 FLPACKET_SERVER_CANCEL_MUSIC
    // Empty payloads. 0x4c takes the "1" by reference, 0x58 takes it by value.
    // ===========================================================================
    bool DeliverRevertCamera(const CServerRevertCameraPacket&, IClient* client,
                             IChatClient*) {
        unsigned int one = 1;
        client->SendServerRevertCamera(one);
        return true;
    }

    bool DeliverCancelMusic(const CServerCancelMusicPacket&, IClient* client,
                            IChatClient*) {
        client->SendServerCancelMusic(1);
        return true;
    }

    // ===========================================================================
    // ch2 0x51 FLPACKET_SERVER_USE_ITEM
    // ===========================================================================
    bool MarshalUseItem(CServerUseItemPacket& packet, const unsigned int* args,
                        unsigned int argCount) {
        const PayloadServerUseItem* info = reinterpret_cast<const PayloadServerUseItem*>(args[1]);
        PayloadServerUseItem* wire = &packet.Wire;
        wire->ObjectID = info->ObjectID;
        wire->EquipID = info->EquipID;
        wire->Count = info->Count;
        return true;
    }

    bool DeliverUseItem(const CServerUseItemPacket& packet, IClient* client,
                        IChatClient*) {
        const PayloadServerUseItem& wire = packet.Wire;
        PayloadServerUseItem info = wire;
        client->SendServerUseItem(1, info);
        return true;
    }
} // namespace

// ===========================================================================
// The generic deliverers, one per slot.
// ===========================================================================

RPC_SERVER_DELIVER_DWORD(DeliverSetShipArch, CServerSetShipArchPacket,
                      SendServerSetShipArch, unsigned int)
RPC_SERVER_DELIVER_DWORD(DeliverGFCompleteCharList, CServerGFCompleteCharListPacket,
                      SendServerGFCompleteCharList, unsigned int)
RPC_SERVER_DELIVER_DWORD(DeliverGFCompleteScriptBehaviorList, CServerGFCompleteScriptBehaviorListPacket,
                      SendServerGFCompleteScriptBehaviorList, unsigned int)
RPC_SERVER_DELIVER_DWORD(DeliverGFCompleteAmbientScriptList, CServerGFCompleteAmbientScriptListPacket,
                      SendServerGFCompleteAmbientScriptList, unsigned int)
RPC_SERVER_DELIVER_DWORD(DeliverGFCompleteMissionComputerList, CServerGFCompleteMissionComputerListPacket,
                      SendServerGFCompleteMissionComputerList, unsigned int)
RPC_SERVER_DELIVER_DWORD(DeliverGFCompleteNewsBroadcastList, CServerGFCompleteNewsBroadcastListPacket,
                      SendServerGFCompleteNewsBroadcastList, unsigned int)
RPC_SERVER_DELIVER_DWORD(DeliverSendNNMessage, CServerSendNNMessagePacket,
                      SendServerSendNNMessage, unsigned int)
RPC_SERVER_DELIVER_DWORD(DeliverMissionSaveA, CServerMissionSaveAPacket,
                      SendServerMissionSaveA, unsigned long)
RPC_SERVER_DELIVER_DWORD(DeliverPlaySoundEffect, CServerPlaySoundEffectPacket,
                      SendServerPlaySoundEffect, unsigned int)

RPC_SERVER_DELIVER_DWORD_BYREF(DeliverSetCash, CServerSetCashPacket,
                            SendServerSetCash, int)
RPC_SERVER_DELIVER_DWORD_BYREF(DeliverSetNumKills, CServerSetNumKillsPacket,
                            SendServerSetNumKills, int)
RPC_SERVER_DELIVER_DWORD_BYREF(DeliverSetMissionSuccesses, CServerSetMissionSuccessesPacket,
                            SendServerSetMissionSuccesses, int)
RPC_SERVER_DELIVER_DWORD_BYREF(DeliverSetMissionFailures, CServerSetMissionFailuresPacket,
                            SendServerSetMissionFailures, int)

RPC_SERVER_DELIVER_PAIR(DeliverSetStartRoom, CServerSetStartRoomPacket,
                     SendServerSetStartRoom)
RPC_SERVER_DELIVER_PAIR(DeliverGFDestroyCharacter, CServerGFDestroyCharacterPacket,
                     SendServerGFDestroyCharacter)
RPC_SERVER_DELIVER_PAIR(DeliverGFDestroyScriptBehavior, CServerGFDestroyScriptBehaviorPacket,
                     SendServerGFDestroyScriptBehavior)
RPC_SERVER_DELIVER_PAIR(DeliverGFDestroyAmbientScript, CServerGFDestroyAmbientScriptPacket,
                     SendServerGFDestroyAmbientScript)
RPC_SERVER_DELIVER_PAIR(DeliverGFDestroyMissionComputer, CServerGFDestroyMissionComputerPacket,
                     SendServerGFDestroyMissionComputer)
RPC_SERVER_DELIVER_PAIR(DeliverGFDestroyNewsBroadcast, CServerGFDestroyNewsBroadcastPacket,
                     SendServerGFDestroyNewsBroadcast)
RPC_SERVER_DELIVER_PAIR(DeliverScanNotify, CServerScanNotifyPacket,
                     SendServerScanNotify)

RPC_SERVER_DELIVER_BLOB(DeliverGFUpdateChar, CServerGFUpdateCharPacket,
                     SendServerGFUpdateChar)
RPC_SERVER_DELIVER_BLOB(DeliverGFScriptBehavior, CServerGFScriptBehaviorPacket,
                     SendServerGFScriptBehavior)
RPC_SERVER_DELIVER_BLOB(DeliverGFUpdateMissionComputer, CServerGFUpdateMissionComputerPacket,
                     SendServerGFUpdateMissionComputer)
RPC_SERVER_DELIVER_BLOB(DeliverGFMissionVendorAcceptance, CServerGFMissionVendorAcceptancePacket,
                     SendServerGFMissionVendorAcceptance)
RPC_SERVER_DELIVER_BLOB(DeliverGFUpdateNewsBroadcast, CServerGFUpdateNewsBroadcastPacket,
                     SendServerGFUpdateNewsBroadcast)

RPC_SERVER_DELIVER_BLOB(DeliverGFUpdateAmbientScript, CServerGFUpdateAmbientScriptPacket,
                     SendServerGFUpdateAmbientScript)

// Types and helpers local to this file.
namespace {
// ch2 0x49 FLPACKET_SERVER_SETHULLSTATUS; the bits are moved, not the value.
bool DeliverSetHullStatus(const CServerSetHullStatusPacket& packet,
                          IClient* client, IChatClient*) {
    float hullStatus = 0.0f;
    std::memcpy(&hullStatus, &packet.Wire.HullStatus, sizeof(unsigned int));
    client->SendServerSetHullStatus(1, hullStatus);
    return true;
}

// ch2 0x5a FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY: the payload byte, zero-extended.
bool DeliverGFMissionVendorWhyEmpty(const CServerGFMissionVendorWhyEmptyPacket& packet,
                                    IClient* client, IChatClient*) {
    const PayloadServerByte& wire = packet.Wire;
    client->SendServerGFMissionVendorWhyEmpty(1, (unsigned int)wire.Field_0x00);
    return true;
}

// ===========================================================================
// The four container types of channel 2, closed by the serializer in
// Containers.{h,cpp}: 0x24 SETEQUIPMENT, 0x25 SETCARGO, 0x3d REMOTEOBJECTCARGOUPDATE and
// 0x48 SETCOLLISIONGROUPS.
//
// The first three share one marshaller (one wire record per EquipDesc, pushed onto a handle
// that hangs off the payload) and one demarshaller. The SETEQUIPMENT and SETCARGO payload
// is the handle pointer; REMOTEOBJECTCARGOUPDATE adds a flag byte and the object id; the
// SETCOLLISIONGROUPS payload is the list header itself.
//
// The shared marshaller's third argument is the only difference: SETEQUIPMENT and SETCARGO
// pass 1 and ship the whole vector; REMOTEOBJECTCARGOUPDATE passes 0, which drops every
// element whose equipped byte is set. So "cargo" is a matter of which vector the caller
// hands over, except for 0x3d.
// ===========================================================================

// --- the shared equipment marshaller ---
// The stack handle has a destructor, run on the way out and on a throw.
bool MarshalEquipVectorCommon(CRPCEquipListPacket& packet, unsigned int vectorArg,
                              bool all) {
    const EquipDescVector* source = reinterpret_cast<const EquipDescVector*>(vectorArg);
    RPCEquipWireHandle handle;
    RPCEquipHandleFromVector(&handle, source, all);
    packet.AssignEquipHandle(&handle);
    return true;
}

// --- the shared equipment demarshaller ---
//
// The wire handle and the rebuilt vector live across the IClient call and are torn down
// after it, the handle first, on the normal path and on a throw alike; hence vector declared
// first, handle second. The rebuilt EquipDescs hold interned StringAlloc hardpoints, so
// nothing in the vector points into the handle.

struct EquipVectorScope {
    EquipDescVector Vector;         // the constructor zeroes the four dwords
    RPCEquipWireHandle Handle;

    explicit EquipVectorScope(const CRPCEquipListPacket& packet) {
        packet.ExtractEquipHandle(&Handle);
        RPCEquipVectorFromHandle(&Vector, &Handle);
    }

private:
    EquipVectorScope(const EquipVectorScope&);
    EquipVectorScope& operator=(const EquipVectorScope&);
};


// ch2 0x24 SETEQUIPMENT. args: [0] the by-value session id retail drops, [1] the vector.
bool MarshalSetEquipment(CServerSetEquipmentPacket& packet,
                         const unsigned int* args, unsigned int argCount) {
    return MarshalEquipVectorCommon(packet, args[1], true);
}

bool DeliverSetEquipment(const CServerSetEquipmentPacket& packet, IClient* client,
                         IChatClient*) {
    EquipVectorScope scope(packet);
    client->SendServerSetEquipment(1, scope.Vector);
    return true;
}

// ch2 0x25 SETCARGO -- same sender and receiver as SETEQUIPMENT, one IClient slot apart.
bool MarshalSetCargo(CServerSetCargoPacket& packet, const unsigned int* args,
                     unsigned int argCount) {
    return MarshalEquipVectorCommon(packet, args[1], true);
}

bool DeliverSetCargo(const CServerSetCargoPacket& packet, IClient* client,
                     IChatClient*) {
    EquipVectorScope scope(packet);
    client->SendServerSetCargo(1, scope.Vector);
    return true;
}

// ch2 0x3d REMOTEOBJECTCARGOUPDATE, four arguments:
//   args[0] a pointer to the session id (the by-reference family);
//   args[1] -> ObjectID;
//   args[2] the std::vector<EquipDesc>, filtered to the unequipped items;
//   args[3] -> Flag as a single byte.
bool MarshalRemoteObjectCargoUpdate(CServerRemoteObjectCargoUpdatePacket& packet,
                                    const unsigned int* args, unsigned int argCount) {
    packet.Flag = (unsigned char)(args[3] & 0xff);
    packet.ObjectID = args[1];
    // all is false only here: keeps the items whose equipped byte is clear.
    return MarshalEquipVectorCommon(packet, args[2], false);
}

bool DeliverRemoteObjectCargoUpdate(const CServerRemoteObjectCargoUpdatePacket& packet,
                                    IClient* client, IChatClient*) {
    EquipVectorScope scope(packet);
    unsigned int one = 1;
    client->SendServerRemoteObjectCargoUpdate(one, packet.ObjectID, scope.Vector, packet.Flag);
    return true;
}

// ch2 0x48 SETCOLLISIONGROUPS. The original receiver passes the payload to
// SendServerSetCollisionGroups: there the payload is the list itself.
//
// The caller's list is Server.dll's std::list<CollisionGroupDesc>
// (PlayerData::CollisionGroups). As with ch3 0x36 REQCOLLISIONGROUPS
// (PayloadChannel3.cpp), the caller's iterators fill the packet list and the packet list is
// rebuilt into a real std::list for the IClient call.
bool MarshalSetCollisionGroups(CServerSetCollisionGroupsPacket& packet,
                               const unsigned int* args, unsigned int argCount) {
    const std::list<CollisionGroupDesc>& source =
        *reinterpret_cast<const std::list<CollisionGroupDesc>*>(args[1]);
    // Walks the caller's nodes into the list the packet constructor built.
    packet.AssignGroups(source);
    return true;
}

bool DeliverSetCollisionGroups(const CServerSetCollisionGroupsPacket& packet,
                               IClient* client, IChatClient*) {
    // Rebuilt into a real std::list first (the original copies it inline), as
    // DeliverReqCollisionGroups does.
    std::list<CollisionGroupDesc> groups;
    RPCCollisionGroupListFromWire(groups, &packet.Wire);
    client->SendServerSetCollisionGroups(1, groups);
    return true;
}

// ===========================================================================
// ch2 0x01 FLPACKET_SERVER_CONNECTRESPONSE. The original sender lives inside the message
// pump, not in an IClient method, and the payload is a literal.
// ===========================================================================
bool MarshalConnectResponse(CServerConnectResponsePacket& packet,
                            const unsigned int*, unsigned int) {
    PayloadServerConnectResponse wire;
    wire.ClientID = 1;
    return RPCPayloadWrite(packet.Wire, wire);
}

bool DeliverConnectResponse(const CServerConnectResponsePacket& packet,
                            IClient* client, IChatClient*) {
    const PayloadServerConnectResponse& wire = packet.Wire;
    // The one channel-2 case with no leading 1 -- retail pushes the payload dword alone.
    client->OnConnect(wire.ClientID);
    return true;
}

// ===========================================================================
// ch2 0x08 FLPACKET_SERVER_CHARSELECTVERIFIED.
// ===========================================================================
bool MarshalCharSelectVerified(CServerCharSelectVerifiedPacket& packet,
                               const unsigned int* args, unsigned int argCount) {
    // The unused dword after VibeHandle is left alone, as in the original.
    const ServerCharSelectVerifiedInfo* source =
        reinterpret_cast<const ServerCharSelectVerifiedInfo*>(args[1]);
    PayloadServerCharSelectVerified* wire = &packet.Wire;
    wire->VibeHandle = (unsigned int)source->VibeHandle;
    const unsigned long long timeBits = BitCast<unsigned long long>(source->ServerTime);
    wire->ServerTimeLo = (unsigned int)timeBits;
    wire->ServerTimeHi = (unsigned int)(timeBits >> 32);
    return true;
}

bool DeliverCharSelectVerified(const CServerCharSelectVerifiedPacket& packet,
                               IClient* client, IChatClient*) {
    const PayloadServerCharSelectVerified& wire = packet.Wire;
    // The unused dword is zeroed (see PayloadServerCharSelectVerified).
    ServerCharSelectVerifiedInfo info;
    info.VibeHandle = (int)wire.VibeHandle;
    info.Unused_0x04 = 0;
    const unsigned long long timeBits =
        ((unsigned long long)wire.ServerTimeHi << 32) | wire.ServerTimeLo;
    BitCopy(info.ServerTime, timeBits);
    client->SendServerCharSelectVerified(1, info);
    return true;
}

// ===========================================================================
// ch2 0x22 FLPACKET_SERVER_SYSTEM_SWITCH_IN. Delivered out of a file-static block, not
// re-entrant in the original either.
// ===========================================================================
PayloadServerSystemSwitchIn g_SystemSwitchInStatic;

bool MarshalSystemSwitchIn(CServerSystemSwitchInPacket& packet,
                           const unsigned int* args, unsigned int argCount) {
    const PayloadServerSystemSwitchIn* source =
        reinterpret_cast<const PayloadServerSystemSwitchIn*>(args[1]);
    return RPCPayloadWrite(packet.Wire, *source);
}

bool DeliverSystemSwitchIn(const CServerSystemSwitchInPacket& packet,
                           IClient* client, IChatClient*) {
    RPCPayloadWrite(g_SystemSwitchInStatic, packet.Wire);
    client->SendServerSystemSwitchIn(1, g_SystemSwitchInStatic);
    return true;
}

// ===========================================================================
// ch2 0x2a FLPACKET_SERVER_ADJUSTATTITUDE.
// ===========================================================================
bool MarshalAdjustAttitude(CServerAdjustAttitudePacket& packet,
                           const unsigned int* args, unsigned int argCount) {
    // The original moves the float through the x87 stack.
    const PayloadServerAdjustAttitude* source =
        reinterpret_cast<const PayloadServerAdjustAttitude*>(args[1]);
    PayloadServerAdjustAttitude* wire = &packet.Wire;
    wire->VibeHandle = source->VibeHandle;
    wire->Attitude = source->Attitude;
    return true;
}

bool DeliverAdjustAttitude(const CServerAdjustAttitudePacket& packet,
                           IClient* client, IChatClient*) {
    // A byte copy: the float is not moved through the FPU.
    PayloadServerAdjustAttitude local;
    RPCPayloadWrite(local, packet.Wire);
    client->SendServerAdjustAttitude(1, local);
    return true;
}

// ===========================================================================
// ch2 0x53 FLPACKET_SERVER_FORMATION_UPDATE.
// ===========================================================================
bool MarshalFormationUpdate(CServerFormationUpdatePacket& packet,
                            const unsigned int* args, unsigned int argCount) {
    // The vector is copied with integer moves -- a bit copy.
    PayloadServerFormationUpdate* wire = &packet.Wire;
    wire->LeaderID = args[1];
    ::memcpy(&wire->Offset, reinterpret_cast<const void*>(args[2]), sizeof(Vector));
    return true;
}

bool DeliverFormationUpdate(const CServerFormationUpdatePacket& packet,
                            IClient* client, IChatClient*) {
    const PayloadServerFormationUpdate& wire = packet.Wire;
    Vector local = wire.Offset;
    client->SendServerFormationUpdate(1, wire.LeaderID, local);
    return true;
}

// ===========================================================================
// ch2 0x57 FLPACKET_SERVER_SET_MUSIC.
// ===========================================================================
bool MarshalSetMusic(CServerSetMusicPacket& packet, const unsigned int* args,
                     unsigned int argCount) {
    // Fade arrives as its argument's bits and travels as such (the original's x87 move
    // would quiet a signalling NaN).
    PayloadServerSetMusic* wire = &packet.Wire;
    wire->SpaceMusic = args[1];
    wire->DangerMusic = args[2];
    wire->BattleMusic = args[3];
    wire->OverrideMusic = args[4];
    wire->NoLoop = (unsigned char)(args[5] & 0xff);
    ::memcpy(&wire->Fade, &args[6], sizeof(float));
    return true;
}

bool DeliverSetMusic(const CServerSetMusicPacket& packet, IClient* client,
                     IChatClient*) {
    const PayloadServerSetMusic& wire = packet.Wire;
    // The byte is pushed zero-extended; the sender only ever stores 0/1 there.
    client->SendServerSetMusic(1, wire.SpaceMusic, wire.DangerMusic, wire.BattleMusic, wire.OverrideMusic,
                               wire.NoLoop != 0, wire.Fade);
    return true;
}

// ===========================================================================
// ch2 0x52 FLPACKET_SERVER_PLAYERLIST -- three senders, three methods, one dword of
// discriminator (Kind).
//
// Each sender writes its own kind. All three call one setter, which frees the previous wide
// string, _wcsdup's the new one into Name and stores the value in PlayerID.
// ===========================================================================

// The setter's copy half: null test, then _wcsdup, result stored untested. The packet's
// destructor frees with the matching allocator.
wchar_t* RPCDupWide(const wchar_t* text) {
    if (text == nullptr) {
        return nullptr;
    }
    return _wcsdup(text);
}

// args[0] is the kind literal the sender slot writes; args[1..] are that slot's own
// arguments minus the session id, which retail never serializes.
bool MarshalPlayerList(CServerPlayerListPacket& packet, const unsigned int* args,
                       unsigned int argCount) {
    PayloadServerPlayerList wire;
    wire.Kind = args[0];
    wire.Name = nullptr;
    wire.PlayerID = 0;
    wire.AlreadyPresent = 0;
    wire.Pad_0x0d[0] = 0;
    wire.Pad_0x0d[1] = 0;
    wire.Pad_0x0d[2] = 0;

    if (wire.Kind == PLAYER_LIST_KIND_ENTRY) {
        wire.Name = RPCDupWide(reinterpret_cast<const wchar_t*>(args[1]));
        wire.PlayerID = args[2];
        wire.AlreadyPresent = (unsigned char)(args[3] & 0xff);
    } else if (wire.Kind == PLAYER_LIST_KIND_DROP) {
        // The original passes a leftover zero as the string, so PLAYER_LIST_KIND_DROP never
        // carries a name; its one argument is the value.
        wire.PlayerID = args[1];
    }

    return RPCPayloadWrite(packet.Wire, wire);
}

bool DeliverPlayerList(const CServerPlayerListPacket& packet, IClient* client,
                       IChatClient*) {
    const PayloadServerPlayerList& wire = packet.Wire;
    if (wire.Kind == PLAYER_LIST_KIND_CLEAR) {
        client->SendServerPlayerListClear(1);
        return true;
    }
    if (wire.Kind == PLAYER_LIST_KIND_ENTRY) {
        client->SendServerPlayerListAdd(1, wire.Name, wire.PlayerID, wire.AlreadyPresent != 0);
        return true;
    }
    if (wire.Kind == PLAYER_LIST_KIND_DROP) {
        client->SendServerPlayerListRemove(1, wire.PlayerID);
        return true;
    }
    // Any other kind (the constructor's 3 included) is discarded with no call.
    return false;
}
}  // namespace

// ===========================================================================
// ch2 0x54 FLPACKET_SERVER_MISCOBJUPDATE -- eight senders, eight slots, a two-byte
// bitmask (Flags). See the flag/setter table in Payloads.h.
// ===========================================================================

// basic_string<unsigned short>::assign(source, 0, npos) into Text.
// The string is wide.
// Retail: 0x06d98b20
void PayloadServerMiscObjUpdate::SetText(const std::wstring& source) {
    Flags = (unsigned short)(Flags | MISC_OBJ_UPDATE_FLAG_TEXT);
    Text.assign(source, 0, std::wstring::npos);
}

// Called once per element; an empty vector leaves the flag clear and the
// receiver never calls SendServerMiscObjUpdateFormation.
// Retail: 0x06d98cf0
void PayloadServerMiscObjUpdate::AddID(unsigned int value) {
    Flags = (unsigned short)(Flags | MISC_OBJ_UPDATE_FLAG_IDS);
    IDs.push_back(value);
    // Every push_back stores the low byte of the new size in IDCount, the wire count.
    IDCount = (unsigned char)(IDs.size() & 0xff);
}

// Helpers local to this file.
namespace
{
    // args[0] is the sender variant; args[1..] are that slot's arguments minus the session id.
    bool MarshalMiscObjUpdate(CServerMiscObjUpdatePacket& packet,
                              const unsigned int* args, unsigned int argCount) {
        // No re-initialisation: the factory already ran the constructor.
        PayloadServerMiscObjUpdate* wire = &packet.Wire;

        switch (args[0]) {
        case MISC_OBJ_UPDATE_VARIANT_OBJECT_GROUP:
            wire->Flags = (unsigned short)(wire->Flags | MISC_OBJ_UPDATE_FLAG_OBJECT_ID);
            wire->ObjectID = args[1];
            wire->Flags = (unsigned short)(wire->Flags | MISC_OBJ_UPDATE_FLAG_GROUP_ID);
            wire->GroupID = args[2];
            return true;

        case MISC_OBJ_UPDATE_VARIANT_MISSION:   // the only pair setter
            wire->Flags = (unsigned short)(wire->Flags | MISC_OBJ_UPDATE_FLAG_MISSION);
            wire->MissionID = args[1];
            wire->MissionSetBy = args[2];
            return true;

        case MISC_OBJ_UPDATE_VARIANT_MOTD: {
            // The wide string's address (from Server's PlayerDB::SetMOTD), read untested.
            const std::wstring* source = reinterpret_cast<const std::wstring*>(args[1]);
            wire->SetText(*source);
            return true;
        }

        case MISC_OBJ_UPDATE_VARIANT_AFFILIATION:
            wire->Flags = (unsigned short)(wire->Flags | MISC_OBJ_UPDATE_FLAG_OBJECT_ID);
            wire->ObjectID = args[1];
            wire->Flags = (unsigned short)(wire->Flags | MISC_OBJ_UPDATE_FLAG_AFFILIATION);
            wire->Affiliation = args[2];
            return true;

        case MISC_OBJ_UPDATE_VARIANT_RANK:   // the rank is a word
            wire->Flags = (unsigned short)(wire->Flags | MISC_OBJ_UPDATE_FLAG_PLAYER_ID);
            wire->PlayerID = args[1];
            wire->Flags = (unsigned short)(wire->Flags | MISC_OBJ_UPDATE_FLAG_RANK);
            wire->Rank = (unsigned short)(args[2] & 0xffff);
            return true;

        case MISC_OBJ_UPDATE_VARIANT_PLAYER_GROUP:
            wire->Flags = (unsigned short)(wire->Flags | MISC_OBJ_UPDATE_FLAG_PLAYER_ID);
            wire->PlayerID = args[1];
            wire->Flags = (unsigned short)(wire->Flags | MISC_OBJ_UPDATE_FLAG_GROUP_ID);
            wire->GroupID = args[2];
            return true;

        case MISC_OBJ_UPDATE_VARIANT_SYSTEM:
            wire->Flags = (unsigned short)(wire->Flags | MISC_OBJ_UPDATE_FLAG_PLAYER_ID);
            wire->PlayerID = args[1];
            wire->Flags = (unsigned short)(wire->Flags | MISC_OBJ_UPDATE_FLAG_SYSTEM_ID);
            wire->SystemID = args[2];
            return true;

        case MISC_OBJ_UPDATE_VARIANT_FORMATION: { // AddID per element
            // The vector's address, read untested.
            const std::vector<unsigned int>* source =
                reinterpret_cast<const std::vector<unsigned int>*>(args[1]);
            for (std::vector<unsigned int>::const_iterator it = source->begin();
                 it != source->end(); ++it) {
                wire->AddID(*it);
            }
            return true;
        }

        default:
            return false;
        }
    }

    // The receiver's seven tests, in retail's order; more than one can fire from one packet.
    bool DeliverMiscObjUpdate(const CServerMiscObjUpdatePacket& packet,
                              IClient* client, IChatClient*) {
        const PayloadServerMiscObjUpdate* wire = &packet.Wire;
        bool delivered = false;

        if ((wire->Flags & MISC_OBJ_UPDATE_FLAG_AFFILIATION) != 0) {
            client->SendServerMiscObjUpdateAffiliation(1, wire->ObjectID, wire->Affiliation);
            delivered = true;
        }
        if ((wire->Flags & MISC_OBJ_UPDATE_FLAG_GROUP_ID) != 0) {
            if ((wire->Flags & MISC_OBJ_UPDATE_FLAG_PLAYER_ID) != 0) {
                client->SendServerMiscObjUpdatePlayerGroup(1, wire->PlayerID, wire->GroupID);
            } else {
                client->SendServerMiscObjUpdateObjectGroup(1, wire->ObjectID, wire->GroupID);
            }
            delivered = true;
        }
        if ((wire->Flags & MISC_OBJ_UPDATE_FLAG_MISSION) != 0) {
            client->SendServerMiscObjUpdateMission(1, wire->MissionID, wire->MissionSetBy);
            delivered = true;
        }
        if ((wire->Flags & MISC_OBJ_UPDATE_FLAG_TEXT) != 0) {
            // The string inside the packet is passed by address, not copied out.
            client->SendServerMiscObjUpdateMotd(1, wire->Text);
            delivered = true;
        }
        if ((wire->Flags & MISC_OBJ_UPDATE_FLAG_RANK) != 0) {
            // Zero-extended.
            client->SendServerMiscObjUpdateRank(1, wire->PlayerID, (int)wire->Rank);
            delivered = true;
        }
        if ((wire->Flags & MISC_OBJ_UPDATE_FLAG_SYSTEM_ID) != 0) {
            client->SendServerMiscObjUpdateSystem(1, wire->PlayerID, wire->SystemID);
            delivered = true;
        }
        if ((wire->Flags & MISC_OBJ_UPDATE_FLAG_IDS) != 0) {
            // Passed by address.
            client->SendServerMiscObjUpdateFormation(1, wire->IDs);
            delivered = true;
        }
        return delivered;
    }

    // ===========================================================================
    // The channel-2 payloads that carry a container, a permutation or a verbatim struct. The
    // per-type layout notes are next to the structs in Payloads.h.
    // ===========================================================================

    // ===========================================================================
    // ch2 0x05 FLPACKET_SERVER_DAMAGEOBJECT
    // The 1 travels by value on both sides.
    //
    // IServerImpl::HandleDamageObject is not on the HandlePacket path: the receiver case
    // inlines the same logic.
    // ===========================================================================
    bool MarshalDamageObject(CDAPDamageSpaceObj& packet,
                             const unsigned int* args, unsigned int argCount) {
        // The third argument is Common's DamageList, as both Server.dll senders push it.
        const DamageList* source = reinterpret_cast<const DamageList*>(args[2]);
        PayloadServerDamageObject* wire = &packet.Wire;
        wire->ObjectID = args[1];
        // The list plus the four tail fields, i.e. DamageList::operator=.
        wire->Damage = *source;
        return true;
    }

    bool DeliverDamageObject(const CDAPDamageSpaceObj& packet, IClient* client,
                             IChatClient*) {
        const PayloadServerDamageObject* wire = &packet.Wire;
        // Retail builds the destination DamageList on its own stack and tears it down after
        // the call.
        DamageList local;
        local = wire->Damage;
        client->SendServerDamageObject(1, wire->ObjectID, local);
        return true;
    }
} // namespace

// The body of IServerImpl::HandleDamageObject, the exported member IServerImpl.cpp forwards
// to. Same as the HandlePacket case except the client method's first argument is the third
// parameter instead of the literal 1, and a null packet returns false.
__declspec(dllexport) bool RPCHandleDamageObject(const CDAPacket* packet, IClient* client, unsigned int clientID) {
    if (packet == nullptr) {
        return false;
    }
    const PayloadServerDamageObject* wire =
        &static_cast<const CDAPDamageSpaceObj*>(packet)->Wire;
    DamageList local;
    local = wire->Damage;
    client->SendServerDamageObject(clientID, wire->ObjectID, local);
    return true;
}

// ===========================================================================
// ch2 0x28 FLPACKET_SERVER_CREATELOOT
// The literal 1 travels by value on both sides.
// ===========================================================================
// The argument is Server.dll's ServerCreateLootRequest with its array of ServerLootDesc
// (CreateInfo.h). Floats move as bits in both directions.
static_assert(sizeof(ServerLootDesc) == 0x48, "CREATELOOT record is 0x48 (the array stride)");
static_assert(offsetof(ServerLootDesc, Orientation) == 0x28, "CREATELOOT record +0x28");
static_assert(offsetof(ServerLootDesc, Velocity) == 0x38, "CREATELOOT record +0x38");
static_assert(offsetof(ServerLootDesc, Field_0x44) == 0x44, "CREATELOOT record +0x44");

// Helpers local to this file.
namespace
{
    bool MarshalCreateLoot(CServerCreateLootPacket& packet, const unsigned int* args,
                           unsigned int argCount) {
        const ServerCreateLootRequest* source =
            reinterpret_cast<const ServerCreateLootRequest*>(args[1]);
        PayloadServerCreateLoot* wire = &packet.Wire;
        packet.InitLootList();                                                // the packet constructor's dummy
        wire->OwnerID = source->OwnerID;
        wire->Kind = (unsigned char)(source->Kind & 0xff);

        const unsigned int count = source->Count;                             // a byte
        if (count == 0) {
            return true;
        }
        // The Items array is walked untested.
        for (unsigned int i = 0; i < count; ++i) {
            const ServerLootDesc& in = source->Items[i];
            // The original zeroes the temporary once and seeds one float with 1.0f; every
            // field is overwritten on each iteration, so the seed never ships.
            RPCLootWireRecord out;
            out.LootID = in.LootID;
            out.ContentsNickname = in.ContentsNickname;
            out.ContentsHitPtsBits = BitCast<unsigned int>(in.ContentsHitPts);
            out.Units = (unsigned short)(in.Units & 0xffff);             // a word
            out.ContainerNickname = in.ContainerNickname;
            out.HitPtsBits = BitCast<unsigned int>(in.HitPts);
            out.NameOverride = in.NameOverride;
            out.PosXBits = BitCast<unsigned int>(in.Position.x);
            out.PosYBits = BitCast<unsigned int>(in.Position.y);
            out.PosZBits = BitCast<unsigned int>(in.Position.z);
            out.VelXBits = BitCast<unsigned int>(in.Velocity.x);
            out.VelYBits = BitCast<unsigned int>(in.Velocity.y);
            out.VelZBits = BitCast<unsigned int>(in.Velocity.z);
            out.OrientWBits = BitCast<unsigned int>(in.Orientation.w);
            // The transposed pair, see the header.
            out.OrientYBits = BitCast<unsigned int>(in.Orientation.y);
            out.OrientXBits = BitCast<unsigned int>(in.Orientation.x);
            out.OrientZBits = BitCast<unsigned int>(in.Orientation.z);
            out.MarkedBy = in.MarkedBy;
            out.Temporary = in.Temporary;
            packet.PushBackLoot(out);
        }
        return true;
    }

    bool DeliverCreateLoot(const CServerCreateLootPacket& packet, IClient* client,
                           IChatClient*) {
        const PayloadServerCreateLoot* wire = &packet.Wire;
        // The list header's address, used untested.
        const RPCLootWireList* list = &packet.Wire.Items;
        if (list->Size == 0) {
            // An empty list drops the packet; the slot is never called.
            return true;
        }
        // Retail quirk: only the low byte of the list size is kept, as array length and as the
        // count handed on, yet the whole list is walked into the array with a byte index. A list
        // of 256 or more allocates short and writes past the end; reproduced.
        const unsigned int count = list->Size & 0xff;
        // The array new-expression's null test only skips the element constructors; the loop
        // below writes through the pointer anyway.
        ServerLootDesc* items = static_cast<ServerLootDesc*>(
            ::operator new(sizeof(ServerLootDesc) * count, std::nothrow));
        if (items != nullptr) {
            // Per element: zero, then Field_0x44 = 1, Temporary = MarkedBy = 0.
            for (unsigned int i = 0; i < count; ++i) {
                unsigned char* raw = reinterpret_cast<unsigned char*>(&items[i]);
                for (unsigned int b = 0; b < (unsigned int)sizeof(ServerLootDesc); ++b) {
                    raw[b] = 0;
                }
                items[i].Field_0x44 = 1;
                items[i].Temporary = 0;
                items[i].MarkedBy = 0;
            }
        }
        unsigned char index = 0;
        for (const RPCLootWireNode* node = list->Head->Next; node != list->Head;
             node = node->Next, ++index) {
            const RPCLootWireRecord& in = node->Value;
            ServerLootDesc& out = items[index];
            out.LootID = in.LootID;
            out.ContentsNickname = in.ContentsNickname;
            RPCSetFloatBits(out.ContentsHitPts, in.ContentsHitPtsBits);
            // The original writes the word only; the element's upper half is the constructor's
            // zero.
            out.Units = (unsigned int)in.Units;
            out.ContainerNickname = in.ContainerNickname;
            RPCSetFloatBits(out.HitPts, in.HitPtsBits);
            out.NameOverride = in.NameOverride;
            RPCSetFloatBits(out.Position.x, in.PosXBits);
            RPCSetFloatBits(out.Position.y, in.PosYBits);
            RPCSetFloatBits(out.Position.z, in.PosZBits);
            RPCSetFloatBits(out.Velocity.x, in.VelXBits);
            RPCSetFloatBits(out.Velocity.y, in.VelYBits);
            RPCSetFloatBits(out.Velocity.z, in.VelZBits);
            RPCSetFloatBits(out.Orientation.w, in.OrientWBits);
            RPCSetFloatBits(out.Orientation.x, in.OrientYBits);   // the transposed pair
            RPCSetFloatBits(out.Orientation.y, in.OrientXBits);
            RPCSetFloatBits(out.Orientation.z, in.OrientZBits);
            out.MarkedBy = in.MarkedBy;
            out.Temporary = in.Temporary;
        }

        ServerCreateLootRequest info;
        info.OwnerID = wire->OwnerID;
        info.Kind = wire->Kind;                // zero-extended to a dword
        info.MarkedBy = 0;
        info.Temporary = 0;
        info.Pad0a[0] = 0;
        info.Pad0a[1] = 0;
        info.Items = items;
        info.Count = (unsigned char)count;
        info.Pad11[0] = 0;
        info.Pad11[1] = 0;
        info.Pad11[2] = 0;
        client->SendServerCreateLoot(1, info);
        ::operator delete(items);
        return true;
    }

    // ===========================================================================
    // ch2 0x2d FLPACKET_SERVER_CREATECOUNTER
    // Eighteen fields, permuted; the receiver is the strict inverse. The literal 1 is by
    // reference.
    // ===========================================================================
    bool MarshalCreateCounter(CServerCreateCounterPacket& packet,
                              const unsigned int* args, unsigned int argCount) {
        // Server.dll's ServerCreateProjectileInfo, the record CREATEMINE sends too.
        const ServerCreateProjectileInfo* source =
            reinterpret_cast<const ServerCreateProjectileInfo*>(args[1]);
        PayloadServerCreateCounter wire;
        wire.ArchetypeNickname = source->ArchetypeNickname;
        wire.ObjID = source->ObjID;
        wire.OwnerPlayer = source->OwnerPlayer;
        wire.OwnerID = source->OwnerID;
        wire.SubObjID = source->SubObjID;                               // a word
        wire.Pad_0x12 = 0;
        wire.OrientWBits = BitCast<unsigned int>(source->Orientation.w);
        wire.OrientXBits = BitCast<unsigned int>(source->Orientation.x);
        wire.OrientYBits = BitCast<unsigned int>(source->Orientation.y);
        wire.OrientZBits = BitCast<unsigned int>(source->Orientation.z);
        wire.PosXBits = BitCast<unsigned int>(source->Position.x);
        wire.PosYBits = BitCast<unsigned int>(source->Position.y);
        wire.PosZBits = BitCast<unsigned int>(source->Position.z);
        wire.VelXBits = BitCast<unsigned int>(source->Velocity.x);
        wire.VelYBits = BitCast<unsigned int>(source->Velocity.y);
        wire.VelZBits = BitCast<unsigned int>(source->Velocity.z);
        wire.AngVelXBits = BitCast<unsigned int>(source->AngularVelocity.x);
        wire.AngVelYBits = BitCast<unsigned int>(source->AngularVelocity.y);
        wire.AngVelZBits = BitCast<unsigned int>(source->AngularVelocity.z);
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverCreateCounter(const CServerCreateCounterPacket& packet,
                              IClient* client, IChatClient*) {
        const PayloadServerCreateCounter& wire = packet.Wire;
        ServerCreateProjectileInfo info;
        info.ObjID = wire.ObjID;
        info.ArchetypeNickname = wire.ArchetypeNickname;
        info.OwnerID = wire.OwnerID;
        info.SubObjID = wire.SubObjID;
        info.Pad0e = 0;
        RPCSetFloatBits(info.Position.x, wire.PosXBits);
        RPCSetFloatBits(info.Position.y, wire.PosYBits);
        RPCSetFloatBits(info.Position.z, wire.PosZBits);
        RPCSetFloatBits(info.Orientation.w, wire.OrientWBits);
        RPCSetFloatBits(info.Orientation.x, wire.OrientXBits);
        RPCSetFloatBits(info.Orientation.y, wire.OrientYBits);
        RPCSetFloatBits(info.Orientation.z, wire.OrientZBits);
        RPCSetFloatBits(info.Velocity.x, wire.VelXBits);
        RPCSetFloatBits(info.Velocity.y, wire.VelYBits);
        RPCSetFloatBits(info.Velocity.z, wire.VelZBits);
        RPCSetFloatBits(info.AngularVelocity.x, wire.AngVelXBits);
        RPCSetFloatBits(info.AngularVelocity.y, wire.AngVelYBits);
        RPCSetFloatBits(info.AngularVelocity.z, wire.AngVelZBits);
        info.OwnerPlayer = wire.OwnerPlayer;
        unsigned int one = 1;
        client->SendServerCreateCounter(one, info);
        return true;
    }

    // ===========================================================================
    // ch2 0x37 FLPACKET_SERVER_CREATEGUIDED
    // Fourteen fields, rotated; the receiver is the strict inverse. The literal 1 is by
    // reference.
    // ===========================================================================
    bool MarshalCreateGuided(CServerCreateGuidedPacket& packet,
                             const unsigned int* args, unsigned int argCount) {
        const ServerCreateGuidedInfo* source =
            reinterpret_cast<const ServerCreateGuidedInfo*>(args[1]);
        PayloadServerCreateGuided wire;
        wire.OwnerPlayer = source->OwnerPlayer;
        wire.ArchetypeNickname = source->ArchetypeNickname;
        wire.OwnerID = source->OwnerID;
        wire.SubObjID = source->SubObjID;               // a word
        wire.Pad_0x0e = 0;
        wire.TargetID = source->TargetID;
        wire.TargetSubObjID = source->TargetSubObjID;         // a word
        wire.Pad_0x16 = 0;
        // Position and orientation are copied as plain dwords.
        wire.ObjID = source->ObjID;
        BitCopy(wire.PosXBits, source->Position.x);
        BitCopy(wire.PosYBits, source->Position.y);
        BitCopy(wire.PosZBits, source->Position.z);
        BitCopy(wire.OrientWBits, source->Orientation.w);
        BitCopy(wire.OrientXBits, source->Orientation.x);
        BitCopy(wire.OrientYBits, source->Orientation.y);
        BitCopy(wire.OrientZBits, source->Orientation.z);
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverCreateGuided(const CServerCreateGuidedPacket& packet, IClient* client,
                             IChatClient*) {
        const PayloadServerCreateGuided& wire = packet.Wire;
        // The original never writes Pad26 / Pad36 of its local; here they are zero.
        ServerCreateGuidedInfo info;
        info.ObjID = wire.ObjID;
        BitCopy(info.Position.x, wire.PosXBits);
        BitCopy(info.Position.y, wire.PosYBits);
        BitCopy(info.Position.z, wire.PosZBits);
        BitCopy(info.Orientation.w, wire.OrientWBits);
        BitCopy(info.Orientation.x, wire.OrientXBits);
        BitCopy(info.Orientation.y, wire.OrientYBits);
        BitCopy(info.Orientation.z, wire.OrientZBits);
        info.TargetID = wire.TargetID;
        info.TargetSubObjID = wire.TargetSubObjID;
        info.Pad26 = 0;
        info.ArchetypeNickname = wire.ArchetypeNickname;
        info.OwnerPlayer = wire.OwnerPlayer;
        info.OwnerID = wire.OwnerID;
        info.SubObjID = wire.SubObjID;
        info.Pad36 = 0;
        unsigned int one = 1;
        client->SendServerCreateGuided(one, info);
        return true;
    }

    // ===========================================================================
    // ch2 0x32 FLPACKET_SERVER_REQUESTSPACESCRIPT
    // The literal 1 is by value here.
    // ===========================================================================
    bool MarshalRequestSpaceScript(CServerRequestSpaceScriptPacket& packet,
                                   const unsigned int* args, unsigned int argCount) {
        const ServerRequestSpaceScriptInfo* source =
            reinterpret_cast<const ServerRequestSpaceScriptInfo*>(args[1]);
        PayloadServerRequestSpaceScript wire;
        wire.ObjectID = source->ObjectID;
        wire.PosXBits = source->PosXBits;
        wire.PosYBits = source->PosYBits;
        wire.PosZBits = source->PosZBits;
        // Only REQUEST_SPACE_SCRIPT_CAMERA_KEEP_TRANSFORM and REQUEST_SPACE_SCRIPT_CAMERA_IDENTITY
        // are mapped; any other value keeps the constructor's seed of 1, so it ships 1.
        if (source->CameraMode == REQUEST_SPACE_SCRIPT_CAMERA_KEEP_TRANSFORM) {
            wire.CameraModeWire = 1;
        } else if (source->CameraMode == REQUEST_SPACE_SCRIPT_CAMERA_IDENTITY) {
            wire.CameraModeWire = 0;
        } else {
            wire.CameraModeWire = 1;
        }
        wire.Pad_0x15[0] = 0;
        wire.Pad_0x15[1] = 0;
        wire.Pad_0x15[2] = 0;

        // Name gets the pointer, NameSize the count. A zero-length name ships nothing (the name is an inline array, so the null half of the guard never
        // fires).
        const unsigned int length = RPCStringLength(source->Name);
        if (length == 0) {
            wire.NameSize = 0;
            wire.Name = nullptr;
        } else {
            wire.Name = static_cast<char*>(RPCCopyBlock(source->Name, length + 1));
            wire.NameSize = length + 1;
        }
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverRequestSpaceScript(const CServerRequestSpaceScriptPacket& packet,
                                   IClient* client, IChatClient*) {
        const PayloadServerRequestSpaceScript& wire = packet.Wire;
        ServerRequestSpaceScriptInfo info;
        info.ObjectID = wire.ObjectID;
        info.PosXBits = wire.PosXBits;
        info.PosYBits = wire.PosYBits;
        info.PosZBits = wire.PosZBits;
        info.CameraMode = (wire.CameraModeWire == 0) ? REQUEST_SPACE_SCRIPT_CAMERA_IDENTITY : REQUEST_SPACE_SCRIPT_CAMERA_KEEP_TRANSFORM;
        // The original copies up to and including the NUL with no bound, skipped on null. It
        // leaves the rest of the field unset; here it is zero.
        for (unsigned int i = 0; i < REQUEST_SPACE_SCRIPT_NAME_SIZE; ++i) {
            info.Name[i] = '\0';
        }
        if (wire.Name != nullptr) {
            char* dest = info.Name;
            unsigned int i = 0;
            do {
                dest[i] = wire.Name[i];
            } while (wire.Name[i++] != '\0');
        }
        client->SendServerRequestSpaceScript(1, info);
        return true;
    }

    // ===========================================================================
    // ch2 0x4e FLPACKET_SERVER_SETDIRECTIVE
    // The payload is the argument struct: the receiver copies it whole, the sender writes the
    // same fields one at a time. The literal 1 is by reference.
    // ===========================================================================
    bool MarshalSetDirective(CServerSetDirectivePacket& packet,
                             const unsigned int* args, unsigned int argCount) {
        const PayloadServerSetDirective* source =
            reinterpret_cast<const PayloadServerSetDirective*>(args[1]);
        PayloadServerSetDirective wire = *source;
        // Deviation: retail never writes the pads; the port zeroes them.
        wire.Pad_0x09[0] = 0;
        wire.Pad_0x09[1] = 0;
        wire.Pad_0x09[2] = 0;
        wire.Pad_0x91[0] = 0;
        wire.Pad_0x91[1] = 0;
        wire.Pad_0x91[2] = 0;
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverSetDirective(const CServerSetDirectivePacket& packet, IClient* client,
                             IChatClient*) {
        const PayloadServerSetDirective& wire = packet.Wire;
        PayloadServerSetDirective info = wire;
        unsigned int one = 1;
        client->SendServerSetDirective(one, info);
        return true;
    }

    // ===========================================================================
    // The flattened-FmtStr family: ch2 0x29, 0x2b, 0x34, 0x35, 0x45.
    //
    // The COMMON.DLL entry points the original imports for this (Flatten, Unflatten, ~FmtStr,
    // Val::GetFlattenedSize) are declared in FmtStr.h; see the family section in
    // Payloads.h. RPCFlattenFmtStr / RPCUnflattenFmtStr live in Containers.cpp (ch1
    // POP_UP_DIALOG uses the same pair).
    // ===========================================================================

    // ===========================================================================
    // ch2 0x29 FLPACKET_SERVER_SETREPUTATION
    // The receiver calls the same method on the real IClient, so the argument struct
    // round-trips: VibeHandle, Attitude and Affiliation, the relation array via the packet's
    // list, both FmtStrs and the wide name. The literal 1 is by value.
    //
    // The original drops Rank (filled by Reputation::Vibe::Get, read by no sender field).
    // Reproduced.
    // ===========================================================================
    bool MarshalSetReputation(CServerSetReputationPacket& packet,
                              const unsigned int* args, unsigned int argCount) {
        const ServerSetReputationInfo* source =
            reinterpret_cast<const ServerSetReputationInfo*>(args[1]);
        // The original stores field by field into the freshly built packet; everything else
        // keeps the constructor's seed: five fields set to 1, 2, 4, 8 and 0x10, a zero mask
        // byte, a null display name and the relation list's dummy. A whole-payload write would
        // clobber those and leak the dummy.
        PayloadServerSetReputation* wire = &packet.Wire;
        wire->VibeHandle = (unsigned int)source->VibeHandle;
        wire->Affiliation = source->Affiliation;
        // Size (6 + the Val sizes), bare operator new, FmtStr::Flatten.
        wire->NameABuffer = RPCFlattenFmtStr(source->NameA, wire->NameASize);
        wire->NameBBuffer = RPCFlattenFmtStr(source->NameB, wire->NameBSize);

        // Unbounded wcslen, then the copy: an empty name ships no block. Retail quirk: the
        // block is operator new((len+1)*4) -- four bytes per wchar_t -- but only (len+1)*2 bytes
        // are copied. Reproduced.
        const wchar_t* nameSource = source->DisplayName;
        unsigned int nameChars = 0;
        while (nameSource[nameChars] != L'\0') {
            ++nameChars;
        }
        if (nameChars != 0) {
            const unsigned int total = nameChars + 1;
            wchar_t* nameBlock = static_cast<wchar_t*>(::operator new(total * 4, std::nothrow));
            for (unsigned int i = 0; i < total; ++i) {
                nameBlock[i] = nameSource[i];
            }
            wire->DisplayName = nameBlock;
            wire->DisplayNameLength = total;
        }

        // The original builds a local list (16-bit index against the byte count RelationCount,
        // the Relations array read untested), then copies it into the packet's list and frees
        // the local list. The two hops collapse into one push_back per element; the packet ends
        // up the same (see the relation-list note in Containers.h).
        RPCRelationList* list = &wire->Relations;
        const unsigned int count = source->RelationCount;
        for (unsigned int i = 0; i < count; ++i) {
            // Reputation::Relation -> its wire view RPCRelation (same two dwords).
            RPCRelationListPushBack(list,
                reinterpret_cast<const RPCRelation&>(source->Relations[i]));
        }
        wire->Attitude = source->Attitude;
        return true;
    }

    bool DeliverSetReputation(const CServerSetReputationPacket& packet,
                              IClient* client, IChatClient*) {
        const PayloadServerSetReputation& wire = packet.Wire;

        ServerSetReputationInfo info;
        info.VibeHandle = (int)wire.VibeHandle;
        info.Attitude = wire.Attitude;
        info.Affiliation = wire.Affiliation;
        info.Rank = 0;                                     // the original leaves it unset
        info.Relations = nullptr;
        info.RelationCount = 0;
        info.Pad_0x15[0] = 0;
        info.Pad_0x15[1] = 0;
        info.Pad_0x15[2] = 0;
        for (unsigned int i = 0; i < 24; ++i) {
            info.DisplayName[i] = L'\0';                         // retail writes only [0]
        }

        RPCUnflattenFmtStr(info.NameA, wire.NameABuffer, wire.NameASize);
        RPCUnflattenFmtStr(info.NameB, wire.NameBBuffer, wire.NameBSize);

        // Unbounded wcscpy, as retail's.
        if (wire.DisplayName != nullptr) {
            wcscpy(info.DisplayName, wire.DisplayName);
        }

        const RPCRelationList* list = &packet.Wire.Relations;
        // The original copies the packet's list into a local list, skipping null values, so its
        // size counts only the non-null ones. The port reads the packet's list in place and
        // counts explicitly.
        unsigned int size = 0;
        for (const RPCRelationNode* node = list->Head->Next; node != list->Head;
             node = node->Next) {
            if (node->Value != nullptr) {
                ++size;
            }
        }
        // The size is tested as a dword but ships as a byte count.
        info.RelationCount = (unsigned char)(size & 0xff);
        RPCRelation* items = nullptr;
        if (size != 0) {
            // The walk covers the whole list with a 16-bit index, no bound against size.
            items = static_cast<RPCRelation*>(
                ::operator new(sizeof(RPCRelation) * size, std::nothrow));
            const RPCRelationNode* dummy = list->Head;
            unsigned short at = 0;
            for (const RPCRelationNode* node = dummy->Next; node != dummy; node = node->Next) {
                if (node->Value != nullptr) {
                    items[at] = *node->Value;
                    ++at;
                }
            }
            // The wire view back to Reputation::Relation (same two dwords).
            info.Relations = reinterpret_cast< ::Reputation::Relation*>(items);
        }

        client->SendServerSetReputation(1, info);

        // Retail quirk: freed only when the byte count is non-zero, so a list of exactly 256*k
        // relations leaks the array. Count and pointer are read back from the local.
        if (info.RelationCount > 0) {
            ::operator delete(info.Relations);
        }
        return true;
    }

    // ===========================================================================
    // ch2 0x2b FLPACKET_SERVER_SETGROUPFEELINGS
    // The receiver calls the same method. No FmtStr: the name is a narrow string written with
    // operator new + strncpy (the count in NameSize) and read back by strncpy. The relation list is the same
    // std::list<Relation*> as 0x29.
    // ===========================================================================
    bool MarshalSetGroupFeelings(CServerSetGroupFeelingsPacket& packet,
                                 const unsigned int* args, unsigned int argCount) {
        const ServerSetGroupFeelingsInfo* source =
            reinterpret_cast<const ServerSetGroupFeelingsInfo*>(args[1]);
        // The constructor zeroed the name pair and built the relation list's
        // dummy, so no whole-payload write (it would leak the dummy).
        PayloadServerSetGroupFeelings* wire = &packet.Wire;

        // Unbounded strlen+1 is both block size and count; no zero-length test, so an empty
        // name still ships one byte.
        unsigned int length = 0;
        while (source->Name[length] != '\0') {
            ++length;
        }
        const unsigned int total = length + 1;
        char* block = static_cast<char*>(::operator new(total, std::nothrow));
        for (unsigned int i = 0; i < total; ++i) {
            block[i] = source->Name[i];
        }
        wire->Name = block;
        wire->NameSize = total;

        // As in SETREPUTATION, the original's local list and its copy collapse into one
        // push_back per element (Containers.h, relation list).
        RPCRelationList* list = &wire->Relations;
        const unsigned int count = source->RelationCount;
        for (unsigned int i = 0; i < count; ++i) {
            RPCRelationListPushBack(list,
                reinterpret_cast<const RPCRelation&>(source->Relations[i]));
        }
        return true;
    }

    bool DeliverSetGroupFeelings(const CServerSetGroupFeelingsPacket& packet,
                                 IClient* client, IChatClient*) {
        const PayloadServerSetGroupFeelings& wire = packet.Wire;

        ServerSetGroupFeelingsInfo info;
        for (unsigned int i = 0; i < 0x10; ++i) {
            info.Name[i] = '\0';
        }
        info.Relations = nullptr;
        info.RelationCount = 0;
        info.Pad_0x15[0] = 0;
        info.Pad_0x15[1] = 0;
        info.Pad_0x15[2] = 0;

        // No null test, no bound against the 0x10-byte field: retail trusts the sender's count.
        strncpy(info.Name, wire.Name, wire.NameSize);

        const RPCRelationList* list = &packet.Wire.Relations;
        // The original copies the list skipping null values; the port counts explicitly.
        unsigned int size = 0;
        for (const RPCRelationNode* node = list->Head->Next; node != list->Head;
             node = node->Next) {
            if (node->Value != nullptr) {
                ++size;
            }
        }
        info.RelationCount = (unsigned char)(size & 0xff);
        RPCRelation* items = nullptr;
        if (size != 0) {                                         // tested as a dword
            // Whole list, 16-bit index, null values skipped, no bound against size.
            items = static_cast<RPCRelation*>(
                ::operator new(sizeof(RPCRelation) * size, std::nothrow));
            const RPCRelationNode* dummy = list->Head;
            unsigned short at = 0;
            for (const RPCRelationNode* node = dummy->Next; node != dummy; node = node->Next) {
                if (node->Value != nullptr) {
                    items[at] = *node->Value;
                    ++at;
                }
            }
            info.Relations = reinterpret_cast< ::Reputation::Relation*>(items);
        }

        client->SendServerSetGroupFeelings(1, info);

        // Retail quirk: the relation array is never freed (only the local list is), so every
        // SETGROUPFEELINGS leaks it; reproduced.
        return true;
    }

    // ===========================================================================
    // ch2 0x34 FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE
    // The receiver calls the same method. The index byte is zero-extended to a dword going out and read back as a byte. The
    // literal 1 travels by reference.
    // ===========================================================================
    bool MarshalReplaceMissionObjective(CServerReplaceMissionObjectivePacket& packet,
                                        const unsigned int* args, unsigned int argCount) {
        const ServerReplaceMissionObjectiveInfo* source =
            reinterpret_cast<const ServerReplaceMissionObjectiveInfo*>(args[1]);
        PayloadServerReplaceMissionObjective* wire =
            &packet.Wire;
        wire->MissionID = source->MissionID;
        wire->State = source->ObjectiveIndex;
        wire->TextBuffer = RPCFlattenFmtStr(source->Text, wire->TextSize);
        return true;
    }

    bool DeliverReplaceMissionObjective(const CServerReplaceMissionObjectivePacket& packet,
                                        IClient* client, IChatClient*) {
        const PayloadServerReplaceMissionObjective& wire = packet.Wire;

        ServerReplaceMissionObjectiveInfo info;
        info.MissionID = wire.MissionID;
        info.ObjectiveType = 0;
        info.ObjectiveIndex = (unsigned char)(wire.State & 0xff);
        info.Pad_0x21[0] = 0;
        info.Pad_0x21[1] = 0;
        info.Pad_0x21[2] = 0;
        RPCUnflattenFmtStr(info.Text, wire.TextBuffer, wire.TextSize);

        unsigned int one = 1;
        client->SendServerReplaceMissionObjective(one, info);
        return true;
    }

    // ===========================================================================
    // ch2 0x45 FLPACKET_SERVER_SET_MISSION_MESSAGE
    // The receiver calls the same method. One FmtStr and one dword. The literal 1 is by
    // reference.
    // ===========================================================================
    bool MarshalSetMissionMessage(CServerSetMissionMessagePacket& packet,
                                  const unsigned int* args, unsigned int argCount) {
        const ServerSetMissionMessageInfo* source =
            reinterpret_cast<const ServerSetMissionMessageInfo*>(args[1]);
        PayloadServerSetMissionMessage* wire = &packet.Wire;
        wire->TextBuffer = RPCFlattenFmtStr(source->Text, wire->TextSize);
        wire->Type = source->Type;
        return true;
    }

    bool DeliverSetMissionMessage(const CServerSetMissionMessagePacket& packet,
                                  IClient* client, IChatClient*) {
        const PayloadServerSetMissionMessage& wire = packet.Wire;

        ServerSetMissionMessageInfo info;
        info.Type = wire.Type;
        RPCUnflattenFmtStr(info.Text, wire.TextBuffer, wire.TextSize);

        unsigned int one = 1;
        client->SendServerSetMissionMessage(one, info);
        return true;
    }

    // ===========================================================================
    // ch2 0x35 FLPACKET_SERVER_SETMISSIONOBJECTIVES
    // The receiver calls the same method. Two top-level FmtStrs, a count, and a list of
    // per-objective records.
    //
    // The receiver rebuilds the element array with an array new (count cookie, FmtStr
    // constructor per element) and walks the list with the linear accessor
    // RPCMissionObjectiveListAt (element i costs i steps; null once the walk runs off the
    // end). The literal 1 is by reference.
    // ===========================================================================
    bool MarshalSetMissionObjectives(CServerSetMissionObjectivesPacket& packet,
                                     const unsigned int* args, unsigned int argCount) {
        const ServerSetMissionObjectivesInfo* source =
            reinterpret_cast<const ServerSetMissionObjectivesInfo*>(args[1]);
        // The constructor zeroed the two text pairs and built the record list's dummy, so no
        // whole-payload write (it would leak the dummy).
        PayloadServerSetMissionObjectives* live =
            &packet.Wire;
        live->MissionID = source->MissionID;
        live->MissionType = source->MissionType;                   // zero-extended
        live->TextABuffer = RPCFlattenFmtStr(source->Title, live->TextASize);
        live->TextBBuffer = RPCFlattenFmtStr(source->Description, live->TextBSize);
        // The dword Count is the only bound; the entry array is read untested.
        const unsigned int count = source->Count;
        for (unsigned int i = 0; i < count; ++i) {
            // The new-expression's null test skips only the zeroing; the stores below go
            // through the pointer either way.
            RPCMissionObjectiveRecord* record =
                static_cast<RPCMissionObjectiveRecord*>(
                    ::operator new(sizeof(RPCMissionObjectiveRecord), std::nothrow));
            if (record != nullptr) {
                record->TextSize = 0;
                record->TextBuffer = nullptr;
            }
            record->State = (unsigned char)(source->Entries[i].State & 0xff);
            record->TextBuffer = RPCFlattenFmtStr(source->Entries[i].Text, record->TextSize);
            // The list size and Count go up together, as in the original.
            live->Objectives.PushBack(record);
            ++live->Count;
        }
        return true;
    }

    bool DeliverSetMissionObjectives(const CServerSetMissionObjectivesPacket& packet,
                                     IClient* client, IChatClient*) {
        const PayloadServerSetMissionObjectives* wire =
            &packet.Wire;

        ServerSetMissionObjectivesInfo info;
        info.MissionID = wire->MissionID;
        info.Entries = nullptr;
        info.Count = wire->Count;
        info.MissionType = (unsigned char)(wire->MissionType & 0xff);
        info.Pad_0x3d[0] = 0;
        info.Pad_0x3d[1] = 0;
        info.Pad_0x3d[2] = 0;

        RPCUnflattenFmtStr(info.Title, wire->TextABuffer, wire->TextASize);
        RPCUnflattenFmtStr(info.Description, wire->TextBBuffer, wire->TextBSize);

        ServerMissionObjectiveEntry* entries = nullptr;
        const unsigned int count = wire->Count;
        if (count != 0) {
            // The vector-new's null test skips only the element constructors; the loop writes
            // through the result either way.
            entries = new (std::nothrow) ServerMissionObjectiveEntry[count];
            for (unsigned int i = 0; i < count; ++i) {
                // Used untested: the sender bumps count and list size together, so retail
                // never walks past the end.
                const RPCMissionObjectiveRecord* record =
                    RPCMissionObjectiveListAt(&wire->Objectives, i);
                entries[i].State = record->State;
                RPCUnflattenFmtStr(entries[i].Text, record->TextBuffer, record->TextSize);
            }
            info.Entries = entries;
        }

        unsigned int one = 1;
        client->SendServerSetMissionObjectives(one, info);

        // Count and pointer are re-read from the local the slot was handed.
        if (info.Count != 0 && info.Entries != nullptr) {
            delete[] info.Entries;
        }
        return true;
    }
} // namespace

// ===========================================================================
// ch2 0x4d FLPACKET_SERVER_LOADHINT
// The receiver calls the same method. The object is a CCostumeHint (see Payloads.h).
//
// The sender calls Serialize and CleanUp through the object's own virtuals, so it takes any
// CBaseHint (the three virtuals are pure on CBaseHint), and IServer::LoadHint passes a
// CBaseHint*.
// ===========================================================================

// After COMMON's CCostumeHint constructor, the original receiver installs rpclocal's own
// copy of the virtual table, as VC6 does for a dllimport class: its deleting destructor runs
// COMMON's destructor and then rpclocal's operator delete, and Serialize / UnSerialize /
// CleanUp forward to COMMON's. A modern compiler does not do this for a dllimport class, so
// a module-local derived class gives the same object; it adds no members.
struct CRPCLocalCostumeHint final : public CCostumeHint
{
};

// Types and helpers local to this file.
namespace {
bool MarshalLoadHint(CServerLoadHintPacket& packet, const unsigned int* args,
                     unsigned int argCount) {
    CBaseHint* source = reinterpret_cast<CBaseHint*>(args[1]);
    PayloadServerLoadHint* wire = &packet.Wire;

    // Serialize returns the byte count.
    unsigned char* serialized = nullptr;
    const unsigned int size = source->Serialize(&serialized);
    // The copy, with no test of either value.
    {
        void* block = ::operator new(size, std::nothrow);
        unsigned char* dest = static_cast<unsigned char*>(block);
        for (unsigned int i = 0; i < size; ++i) {
            dest[i] = serialized[i];
        }
        wire->Buffer = block;
        wire->Size = size;
    }
    wire->Kind = source->GetKind();

    source->CleanUp(serialized);
    return true;
}

bool DeliverLoadHint(const CServerLoadHintPacket& packet, IClient* client,
                     IChatClient*) {
    const PayloadServerLoadHint& wire = packet.Wire;

    CCostumeHint* hint = nullptr;
    if (wire.Kind == LOAD_HINT_KIND_COSTUME) {
        // The new-expression's null test skips only the constructor; UnSerialize is then
        // called through the vtable untested.
        hint = new (std::nothrow) CRPCLocalCostumeHint;
        hint->UnSerialize(static_cast<unsigned char*>(wire.Buffer), wire.Size);
    }

    // Retail quirk: the hint pointer goes out even when null, and the exe's handler reads
    // the hint's kind through it untested. The literal 1 travels by reference.
    unsigned int one = 1;
    client->SendServerLoadHint(one, hint);

    if (hint != nullptr) {
        delete hint;
    }
    return true;
}

// ===========================================================================
// ch2 0x55 FLPACKET_SERVER_OBJECTCARGOUPDATE
// The receiver calls the same method and rebuilds a real EquipDesc through seven COMMON.DLL
// entry points.
// ===========================================================================
bool MarshalObjectCargoUpdate(CServerObjectCargoUpdatePacket& packet,
                              const unsigned int* args, unsigned int argCount) {
    const EquipDesc* source = reinterpret_cast<const EquipDesc*>(args[2]);
    PayloadServerObjectCargoUpdate* wire = &packet.Wire;
    wire->ObjectID = args[1];
    wire->EquipID = source->ID;                              // word
    wire->ArchID = source->ArchID;
    wire->Count = (unsigned short)(source->Count & 0xffff);  // truncated to a word
    wire->Status = source->Health;                           // an x87 move in the original
    // The Mission byte as stored, not normalised.
    wire->Mission = *reinterpret_cast<const unsigned char*>(&source->Mission);
    return true;
}

bool DeliverObjectCargoUpdate(const CServerObjectCargoUpdatePacket& packet,
                              IClient* client, IChatClient*) {
    const PayloadServerObjectCargoUpdate& wire = packet.Wire;

    EquipDesc desc;
    desc.SetID(wire.EquipID);
    desc.SetArchID(wire.ArchID);
    desc.SetCount((int)wire.Count);
    desc.SetStatus(wire.Status);
    desc.MakeInternal();
    desc.SetEquipped(false);
    // No setter: the original writes Mission directly, normalised to 0/1.
    desc.Mission = (wire.Mission != 0);

    unsigned int one = 1;
    client->SendServerObjectCargoUpdate(one, wire.ObjectID, desc);
    return true;
}

// ===========================================================================
// ch2 0x4f FLPACKET_SERVER_SENDCOMM
// The sender takes 23 arguments. Layout and the per-field accessor list are on
// PayloadServerSendComm.
// ===========================================================================
// The dword the sender's ids loop reads for index I. The original reads its own stack
// frame, so
//   I 0..8   a scratch copy of arguments 8..16
//   I 9      the return address into the caller
//   I 10..32 the arguments themselves again, 0..22
//   I >= 33  the caller's frame, which cannot be known.
// args carries the 23 arguments plus the return address at [23] (the proxy puts it there
// with _ReturnAddress()). For I >= 33 the port reads past args into its own stack where the
// original reads Server.dll's; both have already written past the end of the packet by then.
unsigned int RPCSendCommFrameDword(const unsigned int* args, int index) {
    if (index <= 8) {
        return args[8 + index];
    }
    if (index == 9) {
        return args[23];
    }
    return args[index - 10];
}

bool MarshalSendComm(CServerSendCommPacket& packet, const unsigned int* args,
                     unsigned int argCount) {
    // Stores go straight into the constructed packet: the ids loop below can run past the
    // array into the fields after it, and the old-buffer test reads whatever that left.
    PayloadServerSendComm* wire =
        &packet.Wire;
    wire->SenderID = args[1];
    wire->ReceiverID = args[2];
    wire->VoiceID = args[3];

    wire->CommCostume.Head = args[4];
    wire->CommCostume.Body = args[5];
    wire->CommCostume.LeftHand = args[6];
    wire->CommCostume.RightHand = args[7];
    wire->CommCostume.Count = (int)args[16];
    // Retail quirk: ids[i] = argument 8+i while i < count, the bound re-read from
    // CommCostume.Count every pass and compared signed, with no clamp to the eight-entry array. ids[8] is count
    // itself, ids[9..14] are the fields stored below, and beyond that the writes leave the
    // payload. Reads past i = 8 come from the rest of the frame (RPCSendCommFrameDword).
    unsigned int* const idSlots = wire->CommCostume.IDs;
    for (int i = 0; i < wire->CommCostume.Count; ++i) {
        idSlots[i] = RPCSendCommFrameDword(args, i);
    }

    wire->CaptionIDs = args[17];
    // The old TextIDs pointer is tested and freed.
    if (wire->TextIDs != nullptr) {
        ::operator delete(wire->TextIDs);
    }
    // operator new(args[19] << 2) whatever its sign, then args[19] dwords copied out of
    // args[18], untested, while args[19] > 0.
    const int bufferCount = (int)args[19];
    wire->TextIDs = static_cast<unsigned int*>(
        ::operator new((unsigned int)bufferCount << 2, std::nothrow));
    // Truncated to a byte here and sign-extended back by the receiver; both reproduced.
    wire->TextCount = (unsigned char)((unsigned int)bufferCount & 0xff);
    const unsigned int* source = reinterpret_cast<const unsigned int*>(args[18]);
    for (int i = 0; i < bufferCount; ++i) {
        wire->TextIDs[i] = source[i];
    }

    wire->PermutationIDs = args[20];
    wire->DurationBits = args[21];                         // an x87 move in the original
    wire->ReceiverIsOwnShip = (unsigned char)(args[22] & 0xff);
    return true;
}

bool DeliverSendComm(const CServerSendCommPacket& packet, IClient* client,
                     IChatClient*) {
    const PayloadServerSendComm& wire = packet.Wire;
    // Signed, so 0x80..0xff arrive negative.
    const int bufferCount = (int)(signed char)wire.TextCount;
    // The thirteen CommCostume dwords are the by-value Costume, in its own order: PartIDs[4],
    // AccessoryIDs[8], AccessoryCount.
    Costume commCostume;
    commCostume.PartIDs[0] = wire.CommCostume.Head;
    commCostume.PartIDs[1] = wire.CommCostume.Body;
    commCostume.PartIDs[2] = wire.CommCostume.LeftHand;
    commCostume.PartIDs[3] = wire.CommCostume.RightHand;
    for (unsigned int i = 0; i < 8; ++i) {
        commCostume.AccessoryIDs[i] = wire.CommCostume.IDs[i];
    }
    commCostume.AccessoryCount = (unsigned int)wire.CommCostume.Count;
    float duration = 0.0f;
    RPCSetFloatBits(duration, wire.DurationBits);
    client->SendServerSendComm(1,
                               wire.SenderID, wire.ReceiverID, wire.VoiceID,
                               commCostume,
                               wire.CaptionIDs,
                               wire.TextIDs,
                               bufferCount,
                               wire.PermutationIDs,
                               duration,
                               // A literal 0, not ReceiverIsOwnShip, which the original
                               // writes and never reads.
                               false);
    return true;
}

// ===========================================================================
// ch2 0x42 FLPACKET_SERVER_CREATESOLAR and 0x04 FLPACKET_SERVER_CREATESHIP
//
// Both start with the create-object header (Containers.h) and both gate their reputation
// tail on SinglePlayer().
// ===========================================================================
// Both records are the types Server.dll builds (CSolarCreateInfo / CShipCreateInfo,
// CreateInfo.h). The original keeps each receiver's destination in a file static, lazily
// constructed behind a guard bit, destroyed via atexit, and cleared (not rebuilt) after
// every client call. A function-local static gives the same lifetime.

bool MarshalCreateSolar(CServerCreateSolarPacket& packet,
                        const unsigned int* args, unsigned int argCount) {
    const CSolarCreateInfo* source = reinterpret_cast<const CSolarCreateInfo*>(args[1]);
    PayloadServerCreateSolar* wire =
        &packet.Wire;
    RPCCreateObjectHeaderWrite(&wire->Header, *source);
    wire->Destructible = source->Destructible;
    wire->MarkedBy = source->MarkedBy;
    // The name block keeps the constructor's zeroes; Affiliation and Attitude are not
    // seeded, so in single player they ship uninitialised, as in the original (the receiver
    // reads them only when !SinglePlayer()).
    if (SinglePlayer()) {
        return true;
    }
    Reputation::Vibe::GetAffiliation(wire->Header.VibeGroupID,
                                     wire->Affiliation, false);
    Reputation::Vibe::AttitudeTowards(wire->Header.VibeGroupID,
                                      source->VibeOtherGroupID,
                                      wire->Attitude);
    FmtStr nameA;
    FmtStr nameB;
    wchar_t const* displayName = nullptr;
    Reputation::Vibe::GetName(wire->Header.VibeGroupID, nameA, nameB, displayName);
    // CREATESOLAR drops the wide name; only CREATESHIP ships it.
    wire->NameABuffer = RPCFlattenFmtStr(nameA, wire->NameASize);
    wire->NameBBuffer = RPCFlattenFmtStr(nameB, wire->NameBSize);
    return true;
}

bool DeliverCreateSolar(const CServerCreateSolarPacket& packet, IClient* client,
                        IChatClient*) {
    const PayloadServerCreateSolar* wire =
        &packet.Wire;
    // The one-time init is CSolarCreateInfo's constructor.
    static CSolarCreateInfo createSolarStatic;
    RPCCreateObjectHeaderRead(createSolarStatic, &wire->Header);
    createSolarStatic.Destructible = wire->Destructible;
    createSolarStatic.MarkedBy = wire->MarkedBy;
    if (!SinglePlayer()) {
        FmtStr nameA;
        FmtStr nameB;
        RPCUnflattenFmtStr(nameA, wire->NameABuffer, wire->NameASize);
        RPCUnflattenFmtStr(nameB, wire->NameBBuffer, wire->NameBSize);
        Reputation::Vibe::EnsureExists(wire->Header.VibeGroupID);
        Reputation::Vibe::SetName(wire->Header.VibeGroupID, nameA, nameB, nullptr);
        Reputation::Vibe::SetAffiliation(wire->Header.VibeGroupID,
                                         wire->Affiliation, false);
        Reputation::Vibe::SetAttitudeTowardsPlayer(wire->Header.VibeGroupID,
                                                   wire->Attitude);
    }
    client->SendServerCreateSolar(1, createSolarStatic);
    // The base Clear() (no override for the solar type).
    createSolarStatic.Clear();
    return true;
}

bool MarshalCreateShip(CServerCreateShipPacket& packet, const unsigned int* args,
                       unsigned int argCount) {
    const CShipCreateInfo* source = reinterpret_cast<const CShipCreateInfo*>(args[1]);
    PayloadServerCreateShip* wire =
        &packet.Wire;
    RPCCreateObjectHeaderWrite(&wire->Header, *source);
    wire->UsingTradelane = source->UsingTradelane;
    // The two Vectors move as integers, not through the x87 stack, so bit copies.
    wire->VelXBits = BitCast<unsigned int>(source->Velocity.x);
    std::memcpy(&wire->VelY, &source->Velocity.y, sizeof(wire->VelY));
    std::memcpy(&wire->VelZ, &source->Velocity.z, sizeof(wire->VelZ));
    wire->AngVelXBits = BitCast<unsigned int>(source->AngularVelocity.x);
    std::memcpy(&wire->AngVelY, &source->AngularVelocity.y, sizeof(wire->AngVelY));
    std::memcpy(&wire->AngVelZ, &source->AngularVelocity.z, sizeof(wire->AngVelZ));
    std::memcpy(&wire->Throttle, &source->Throttle, sizeof(wire->Throttle));
    wire->OwnerPlayer = source->OwnerPlayer;
    wire->GroupNameID = (unsigned short)(source->GroupNameID & 0xffff);
    wire->ReputationRank = (unsigned char)(source->ReputationRank & 0xff);
    wire->GroupID = (unsigned short)(source->GroupID & 0xffff);
    wire->MarkedBy = source->MarkedBy;
    // The name block, display name, Affiliation and Attitude keep the constructor's zeroes.
    if (SinglePlayer()) {
        return true;
    }
    FmtStr nameA;
    FmtStr nameB;
    wchar_t const* displayName = nullptr;
    Reputation::Vibe::GetName(wire->Header.VibeGroupID, nameA, nameB, displayName);
    // A non-empty display name is shipped instead of the two flattened FmtStrs, which then
    // stay null/zero.
    unsigned int displayLength = 0;
    if (displayName != nullptr) {
        while (displayName[displayLength] != L'\0') {
            ++displayLength;
        }
    }
    if (displayLength == 0) {
        wire->NameABuffer = RPCFlattenFmtStr(nameA, wire->NameASize);
        wire->NameBBuffer = RPCFlattenFmtStr(nameB, wire->NameBSize);
    } else {
        // DisplayNameLength = wcslen, DisplayName = operator new((len*2)+2) + wcscpy.
        wchar_t* copy = static_cast<wchar_t*>(
            ::operator new((displayLength * 2) + 2u, std::nothrow));   // bare new in retail
        for (unsigned int i = 0; i <= displayLength; ++i) {
            copy[i] = displayName[i];
        }
        wire->DisplayNameLength = displayLength;
        wire->DisplayName = copy;
    }
    Reputation::Vibe::GetAffiliation(wire->Header.VibeGroupID,
                                     wire->Affiliation, false);
    Reputation::Vibe::AttitudeTowards(wire->Header.VibeGroupID,
                                      source->VibeOtherGroupID,
                                      wire->Attitude);
    return true;
}

bool DeliverCreateShip(const CServerCreateShipPacket& packet, IClient* client,
                       IChatClient*) {
    const PayloadServerCreateShip* wire =
        &packet.Wire;
    // The one-time init is CShipCreateInfo's constructor.
    static CShipCreateInfo createShipStatic;
    RPCCreateObjectHeaderRead(createShipStatic, &wire->Header);
    createShipStatic.UsingTradelane = wire->UsingTradelane;
    createShipStatic.OwnerPlayer = wire->OwnerPlayer;
    createShipStatic.GroupID = (unsigned int)wire->GroupID;      // zero-extended
    createShipStatic.GroupNameID = (unsigned int)wire->GroupNameID;      // zero-extended
    createShipStatic.ReputationRank = (unsigned int)wire->ReputationRank;  // zero-extended
    createShipStatic.Throttle = wire->Throttle;
    std::memcpy(&createShipStatic.AngularVelocity.x, &wire->AngVelXBits,
                sizeof(wire->AngVelXBits));
    createShipStatic.AngularVelocity.y = wire->AngVelY;
    createShipStatic.AngularVelocity.z = wire->AngVelZ;
    std::memcpy(&createShipStatic.Velocity.x, &wire->VelXBits,
                sizeof(wire->VelXBits));
    createShipStatic.Velocity.y = wire->VelY;
    createShipStatic.Velocity.z = wire->VelZ;
    createShipStatic.MarkedBy = wire->MarkedBy;
    if (!SinglePlayer()) {
        FmtStr nameA;
        FmtStr nameB;
        RPCUnflattenFmtStr(nameA, wire->NameABuffer, wire->NameASize);
        RPCUnflattenFmtStr(nameB, wire->NameBBuffer, wire->NameBSize);
        Reputation::Vibe::EnsureExists(wire->Header.VibeGroupID);
        // Unlike CREATESOLAR, the wide name is passed on.
        Reputation::Vibe::SetName(wire->Header.VibeGroupID, nameA, nameB,
                                  wire->DisplayName);
        Reputation::Vibe::SetAffiliation(wire->Header.VibeGroupID,
                                         wire->Affiliation, false);
        Reputation::Vibe::SetAttitudeTowardsPlayer(wire->Header.VibeGroupID,
                                                   wire->Attitude);
    }
    client->SendServerCreateShip(1, createShipStatic);
    // CShipCreateInfo::Clear().
    createShipStatic.Clear();
    return true;
}

// ===========================================================================
// ch2 0x03 FLPACKET_SERVER_CHARACTERINFO
// The receiver is IServerImpl::HandleCharacterInfo, reached from the HandlePacket case.
// ===========================================================================
bool MarshalCharacterInfo(CDAPCharacterInfo& packet,
                          const unsigned int* args, unsigned int argCount) {
    // The caller's CharacterSet (Server.dll's IServerImpl::CharacterInfoReq local).
    const CharacterSet* source = reinterpret_cast<const CharacterSet*>(args[1]);
    // The packet ctor already built the list's dummy.
    PayloadServerCharacterInfo* wire =
        &packet.Wire;
    // The original copies twice (into a local list, then into the packet); one hop here
    // gives the same bytes.
    //
    // Retail quirk: a null source value re-appends the copy made for the previous entry, so
    // a null entry duplicates the record before it on the wire; the port converts the
    // previous source again. Before any record the original's copy pointer is uninitialised;
    // the port treats it as null, which the packet copy skips. (The original then
    // double-frees the shared copy from its local list; the port has no local list.)
    const CharacterSet::CharacterInfo* previous = nullptr;
    for (const MetaNode<CharacterSet::CharacterInfo>* node = source->Characters.GetHead();
         node != nullptr; node = node->Next) {
        const CharacterSet::CharacterInfo* record = node->Data;
        if (record == nullptr) {
            record = previous;
            if (record == nullptr) {
                continue;
            }
        }
        // The null test of the new-expression skips only the constructor; the conversion
        // runs on the result either way.
        RPCCharacterInfoWireRecord* copy = new (std::nothrow) RPCCharacterInfoWireRecord();
        RPCCharacterInfoRecordToWire(copy, record);
        wire->Records.PushBack(copy);
        previous = record;
    }
    wire->SaveFailureCount = source->SaveFailureCount;
    return true;
}


// HandleCharacterInfo's own local std::list<record*>: a bare operator new dummy linked to
// itself; torn down after the client call node by node, then the dummy. Nodes only: each
// record was freed inside the loop right after its conversion. A throw tears the list down
// too.
struct CharacterInfoLocalList {
    RPCCharacterInfoWireList List;

    CharacterInfoLocalList() {
        List.Allocator = 0;          // the original leaves this byte unset
        RPCCharacterInfoWireNode* dummy = static_cast<RPCCharacterInfoWireNode*>(
            ::operator new(sizeof(RPCCharacterInfoWireNode)));
        dummy->Next = dummy;
        dummy->Prev = dummy;
        dummy->Value = nullptr;      // the dummy's value is never read
        List.Head = dummy;
        List.Size = 0;
    }

    ~CharacterInfoLocalList() {
        RPCCharacterInfoWireNode* node = List.Head->Next;
        while (node != List.Head) {
            RPCCharacterInfoWireNode* erased = node;
            node = node->Next;
            erased->Prev->Next = erased->Next;
            erased->Next->Prev = erased->Prev;
            ::operator delete(erased);
            --List.Size;
        }
        ::operator delete(List.Head);
        List.Head = nullptr;
        List.Size = 0;
    }

private:
    CharacterInfoLocalList(const CharacterInfoLocalList&);
    CharacterInfoLocalList& operator=(const CharacterInfoLocalList&);
};

}  // namespace

// The body of IServerImpl::HandleCharacterInfo; IServerImpl.cpp's exported member forwards
// here. clientID is SendServerCharacterInfo's first argument (the HandlePacket case passes
// 1). The packet is dereferenced untested, as in the original, unlike HandleDamageObject.
__declspec(dllexport) bool RPCHandleCharacterInfo(const CDAPacket* packet, IClient* client, unsigned int clientID) {
    const PayloadServerCharacterInfo* wire =
        &static_cast<const CDAPCharacterInfo*>(packet)->Wire;
    // The local CharacterSet: a MetaList (m_UseHeap = false) that behaves as a
    // COwnerList<CharacterSet::CharacterInfo>; its destructor frees every record and node
    // after the client has consumed it.
    CharacterSet set;

    // The packet's records are deep-copied into the local list; everything below reads the
    // copy, not the packet.
    CharacterInfoLocalList local;
    local.List.Copy(&wire->Records);

    for (const RPCCharacterInfoWireNode* node = local.List.Head->Next;
         node != local.List.Head; node = node->Next) {
        // Used untested (the copy never appends a null value).
        const RPCCharacterInfoWireRecord* source = node->Value;
        // A null allocation skips the constructor and the conversion, and the node is still
        // appended with a null value.
        CharacterSet::CharacterInfo* record =
            new (std::nothrow) CharacterSet::CharacterInfo();
        if (record != nullptr) {
            RPCCharacterInfoRecordFromWire(record, source);
        }
        // MetaList::Append.
        set.Characters.Append(record);
        // The copied wire record is torn down on the spot; the node keeps the pointer.
        if (node->Value != nullptr) {
            RPCCharacterInfoWireRecordFree(node->Value);
        }
    }
    set.SaveFailureCount = wire->SaveFailureCount;
    client->SendServerCharacterInfo(clientID, set);
    return true;
}

// Helpers local to this file.
namespace
{
    // The HandlePacket case: HandleCharacterInfo(packet, the real client, 1).
    bool DeliverCharacterInfo(const CDAPCharacterInfo& packet,
                              IClient* client, IChatClient*) {
        return RPCHandleCharacterInfo(&packet, client, 1);
    }
} // namespace

// ===========================================================================
// The table. Order follows the opcode.
//
// No payload here stores a caller-owned pointer, so all these types queue and are drained by
// IServerImpl::Update, as in retail.
// ===========================================================================
const RPCPayloadCodec g_ServerPacketCodecs[] = {
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CONNECTRESPONSE), "FLPACKET_SERVER_CONNECTRESPONSE",              0x04,
      RPCMarshalAs<MarshalConnectResponse>,          RPCDeliverAs<DeliverConnectResponse> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_LOGINRESPONSE), "FLPACKET_SERVER_LOGINRESPONSE",                0x04,
      RPCMarshalAs<MarshalServerByteByRef>,             RPCDeliverAs<DeliverLoginResponse> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CHARACTERINFO), "FLPACKET_SERVER_CHARACTERINFO",               0x10,
      RPCMarshalAs<MarshalCharacterInfo>,            RPCDeliverAs<DeliverCharacterInfo> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CREATESHIP), "FLPACKET_SERVER_CREATESHIP",                  0xcc,
      RPCMarshalAs<MarshalCreateShip>,               RPCDeliverAs<DeliverCreateShip> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_DAMAGEOBJECT), "FLPACKET_SERVER_DAMAGEOBJECT",                 (unsigned short)sizeof(PayloadServerDamageObject),
      RPCMarshalAs<MarshalDamageObject>,             RPCDeliverAs<DeliverDamageObject> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_DESTROYOBJECT), "FLPACKET_SERVER_DESTROYOBJECT",                0x08,
      RPCMarshalAs<MarshalDestroyObject>,            RPCDeliverAs<DeliverDestroyObject> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_LAUNCH), "FLPACKET_SERVER_LAUNCH",                       0x28,
      RPCMarshalAs<MarshalLaunch>,                   RPCDeliverAs<DeliverLaunch> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CHARSELECTVERIFIED), "FLPACKET_SERVER_CHARSELECTVERIFIED",           0x10,
      RPCMarshalAs<MarshalCharSelectVerified>,       RPCDeliverAs<DeliverCharSelectVerified> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_ACTIVATEOBJECT), "FLPACKET_SERVER_ACTIVATEOBJECT",               0x0c,
      RPCMarshalAs<MarshalActivateObject>,           RPCDeliverAs<DeliverActivateObject> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_LAND), "FLPACKET_SERVER_LAND",                         0x0c,
      RPCMarshalAs<MarshalThreeDwordsByRef>,         RPCDeliverAs<DeliverLand> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETSTARTROOM), "FLPACKET_SERVER_SETSTARTROOM",                 0x08,
      RPCMarshalAs<MarshalServerDwordPair<CServerSetStartRoomPacket>>,
      RPCDeliverAs<DeliverSetStartRoom> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST), "FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST",  0x04,
      RPCMarshalAs<MarshalServerDword<CServerGFCompleteNewsBroadcastListPacket>>,
      RPCDeliverAs<DeliverGFCompleteNewsBroadcastList> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETECHARLIST), "FLPACKET_SERVER_GFCOMPLETECHARLIST",           0x04,
      RPCMarshalAs<MarshalServerDword<CServerGFCompleteCharListPacket>>,
      RPCDeliverAs<DeliverGFCompleteCharList> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST), "FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST",0x04,
      RPCMarshalAs<MarshalServerDword<CServerGFCompleteMissionComputerListPacket>>,
      RPCDeliverAs<DeliverGFCompleteMissionComputerList> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST), "FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST", 0x04,
      RPCMarshalAs<MarshalServerDword<CServerGFCompleteScriptBehaviorListPacket>>,
      RPCDeliverAs<DeliverGFCompleteScriptBehaviorList> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST), "FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST",  0x04,
      RPCMarshalAs<MarshalServerDword<CServerGFCompleteAmbientScriptListPacket>>,
      RPCDeliverAs<DeliverGFCompleteAmbientScriptList> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFDESTROYNEWSBROADCAST), "FLPACKET_SERVER_GFDESTROYNEWSBROADCAST",       0x08,
      RPCMarshalAs<MarshalServerDwordPair<CServerGFDestroyNewsBroadcastPacket>>,
      RPCDeliverAs<DeliverGFDestroyNewsBroadcast> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFDESTROYCHARACTER), "FLPACKET_SERVER_GFDESTROYCHARACTER",           0x08,
      RPCMarshalAs<MarshalServerDwordPair<CServerGFDestroyCharacterPacket>>,
      RPCDeliverAs<DeliverGFDestroyCharacter> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER), "FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER",     0x08,
      RPCMarshalAs<MarshalServerDwordPair<CServerGFDestroyMissionComputerPacket>>,
      RPCDeliverAs<DeliverGFDestroyMissionComputer> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR), "FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR",      0x08,
      RPCMarshalAs<MarshalServerDwordPair<CServerGFDestroyScriptBehaviorPacket>>,
      RPCDeliverAs<DeliverGFDestroyScriptBehavior> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT), "FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT",       0x08,
      RPCMarshalAs<MarshalServerDwordPair<CServerGFDestroyAmbientScriptPacket>>,
      RPCDeliverAs<DeliverGFDestroyAmbientScript> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFSCRIPTBEHAVIOR), "FLPACKET_SERVER_GFSCRIPTBEHAVIOR",             0x08,
      RPCMarshalAs<MarshalServerBlob<CServerGFScriptBehaviorPacket>>,
      RPCDeliverAs<DeliverGFScriptBehavior> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER), "FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER",      0x08,
      RPCMarshalAs<MarshalServerBlob<CServerGFUpdateMissionComputerPacket>>,
      RPCDeliverAs<DeliverGFUpdateMissionComputer> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFUPDATENEWSBROADCAST), "FLPACKET_SERVER_GFUPDATENEWSBROADCAST",        0x08,
      RPCMarshalAs<MarshalServerBlob<CServerGFUpdateNewsBroadcastPacket>>,
      RPCDeliverAs<DeliverGFUpdateNewsBroadcast> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT), "FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT",        0x08,
      RPCMarshalAs<MarshalServerBlobReversed>,          RPCDeliverAs<DeliverGFUpdateAmbientScript> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE), "FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE",    0x08,
      RPCMarshalAs<MarshalServerBlob<CServerGFMissionVendorAcceptancePacket>>,
      RPCDeliverAs<DeliverGFMissionVendorAcceptance> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SYSTEM_SWITCH_OUT), "FLPACKET_SERVER_SYSTEM_SWITCH_OUT",            0x08,
      RPCMarshalAs<MarshalDwordPairByRef>,           RPCDeliverAs<DeliverSystemSwitchOut> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SYSTEM_SWITCH_IN), "FLPACKET_SERVER_SYSTEM_SWITCH_IN",             0x24,
      RPCMarshalAs<MarshalSystemSwitchIn>,           RPCDeliverAs<DeliverSystemSwitchIn> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETSHIPARCH), "FLPACKET_SERVER_SETSHIPARCH",                  0x04,
      RPCMarshalAs<MarshalServerDword<CServerSetShipArchPacket>>,
      RPCDeliverAs<DeliverSetShipArch> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETEQUIPMENT), "FLPACKET_SERVER_SETEQUIPMENT",                 0x04,
      RPCMarshalAs<MarshalSetEquipment>,             RPCDeliverAs<DeliverSetEquipment> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETCARGO), "FLPACKET_SERVER_SETCARGO",                     0x04,
      RPCMarshalAs<MarshalSetCargo>,                 RPCDeliverAs<DeliverSetCargo> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFUPDATECHAR), "FLPACKET_SERVER_GFUPDATECHAR",                 0x08,
      RPCMarshalAs<MarshalServerBlob<CServerGFUpdateCharPacket>>,
      RPCDeliverAs<DeliverGFUpdateChar> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_REQUESTCREATESHIPRESP), "FLPACKET_SERVER_REQUESTCREATESHIPRESP",        0x08,
      RPCMarshalAs<MarshalRequestCreateShipResp>,    RPCDeliverAs<DeliverRequestCreateShipResp> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CREATELOOT), "FLPACKET_SERVER_CREATELOOT",                   0x14,
      RPCMarshalAs<MarshalCreateLoot>,               RPCDeliverAs<DeliverCreateLoot> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETREPUTATION), "FLPACKET_SERVER_SETREPUTATION",                0x48,
      RPCMarshalAs<MarshalSetReputation>,            RPCDeliverAs<DeliverSetReputation> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_ADJUSTATTITUDE), "FLPACKET_SERVER_ADJUSTATTITUDE",               0x08,
      RPCMarshalAs<MarshalAdjustAttitude>,           RPCDeliverAs<DeliverAdjustAttitude> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETGROUPFEELINGS), "FLPACKET_SERVER_SETGROUPFEELINGS",             0x14,
      RPCMarshalAs<MarshalSetGroupFeelings>,         RPCDeliverAs<DeliverSetGroupFeelings> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CREATEMINE), "FLPACKET_SERVER_CREATEMINE",                   0x48,
      RPCMarshalAs<MarshalCreateMine>,               RPCDeliverAs<DeliverCreateMine> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CREATECOUNTER), "FLPACKET_SERVER_CREATECOUNTER",                0x48,
      RPCMarshalAs<MarshalCreateCounter>,            RPCDeliverAs<DeliverCreateCounter> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETADDITEM), "FLPACKET_SERVER_SETADDITEM",                   0x20,
      RPCMarshalAs<MarshalSetAddItem>,               RPCDeliverAs<DeliverSetAddItem> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETREMOVEITEM), "FLPACKET_SERVER_SETREMOVEITEM",                0x0c,
      RPCMarshalAs<MarshalSetRemoveItem>,            RPCDeliverAs<DeliverSetRemoveItem> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETCASH), "FLPACKET_SERVER_SETCASH",                      0x04,
      RPCMarshalAs<MarshalServerDword<CServerSetCashPacket>>,
      RPCDeliverAs<DeliverSetCash> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_EXPLODEASTEROIDMINE), "FLPACKET_SERVER_EXPLODEASTEROIDMINE",          0x10,
      RPCMarshalAs<MarshalFourDwordsByRef>,          RPCDeliverAs<DeliverExplodeAsteroidMine> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_REQUESTSPACESCRIPT), "FLPACKET_SERVER_REQUESTSPACESCRIPT",           0x1c,
      RPCMarshalAs<MarshalRequestSpaceScript>,       RPCDeliverAs<DeliverRequestSpaceScript> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE), "FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE",     0x0c,
      RPCMarshalAs<MarshalSetMissionObjectiveState>,
      RPCDeliverAs<DeliverSetMissionObjectiveState> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE), "FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE",      0x10,
      RPCMarshalAs<MarshalReplaceMissionObjective>,  RPCDeliverAs<DeliverReplaceMissionObjective> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETMISSIONOBJECTIVES), "FLPACKET_SERVER_SETMISSIONOBJECTIVES",         0x28,
      RPCMarshalAs<MarshalSetMissionObjectives>,     RPCDeliverAs<DeliverSetMissionObjectives> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CREATEGUIDED), "FLPACKET_SERVER_CREATEGUIDED",                 0x38,
      RPCMarshalAs<MarshalCreateGuided>,             RPCDeliverAs<DeliverCreateGuided> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_ITEMTRACTORED), "FLPACKET_SERVER_ITEMTRACTORED",                0x0c,
      RPCMarshalAs<MarshalItemTractored>,            RPCDeliverAs<DeliverItemTractored> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SCANNOTIFY), "FLPACKET_SERVER_SCANNOTIFY",                   0x08,
      RPCMarshalAs<MarshalServerDwordPair<CServerScanNotifyPacket>>,
      RPCDeliverAs<DeliverScanNotify> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_REPAIROBJECT), "FLPACKET_SERVER_REPAIROBJECT",                 0x0c,
      RPCMarshalAs<MarshalRepairObject>,             RPCDeliverAs<DeliverRepairObject> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE), "FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE",      0x0c,
      RPCMarshalAs<MarshalRemoteObjectCargoUpdate>,  RPCDeliverAs<DeliverRemoteObjectCargoUpdate> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETNUMKILLS), "FLPACKET_SERVER_SETNUMKILLS",                  0x04,
      RPCMarshalAs<MarshalServerDword<CServerSetNumKillsPacket>>,
      RPCDeliverAs<DeliverSetNumKills> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETMISSIONSUCCESSES), "FLPACKET_SERVER_SETMISSIONSUCCESSES",          0x04,
      RPCMarshalAs<MarshalServerDword<CServerSetMissionSuccessesPacket>>,
      RPCDeliverAs<DeliverSetMissionSuccesses> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETMISSIONFAILURES), "FLPACKET_SERVER_SETMISSIONFAILURES",           0x04,
      RPCMarshalAs<MarshalServerDword<CServerSetMissionFailuresPacket>>,
      RPCDeliverAs<DeliverSetMissionFailures> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_BURNFUSE), "FLPACKET_SERVER_BURNFUSE",                     0x1c,
      RPCMarshalAs<MarshalBurnFuse>,                 RPCDeliverAs<DeliverBurnFuse> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CREATESOLAR), "FLPACKET_SERVER_CREATESOLAR",                 0x98,
      RPCMarshalAs<MarshalCreateSolar>,              RPCDeliverAs<DeliverCreateSolar> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SET_STORY_CUE), "FLPACKET_SERVER_SET_STORY_CUE",                0x04,
      RPCMarshalAs<MarshalServerDwordByRef>,            RPCDeliverAs<DeliverSetStoryCue> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_REQUEST_RETURNED), "FLPACKET_SERVER_REQUEST_RETURNED",             0x08,
      RPCMarshalAs<MarshalRequestReturned>,          RPCDeliverAs<DeliverRequestReturned> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SET_MISSION_MESSAGE), "FLPACKET_SERVER_SET_MISSION_MESSAGE",          0x0c,
      RPCMarshalAs<MarshalSetMissionMessage>,        RPCDeliverAs<DeliverSetMissionMessage> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_MARKOBJ), "FLPACKET_SERVER_MARKOBJ",                      0x08,
      RPCMarshalAs<MarshalMarkObj>,                  RPCDeliverAs<DeliverMarkObj> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CFGINTERFACENOTIFICATION), "FLPACKET_SERVER_CFGINTERFACENOTIFICATION",     0x0c,
      RPCMarshalAs<MarshalCfgInterfaceNotification>,
      RPCDeliverAs<DeliverCfgInterfaceNotification> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETCOLLISIONGROUPS), "FLPACKET_SERVER_SETCOLLISIONGROUPS",           0x0c,
      RPCMarshalAs<MarshalSetCollisionGroups>,       RPCDeliverAs<DeliverSetCollisionGroups> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETHULLSTATUS), "FLPACKET_SERVER_SETHULLSTATUS",                0x04,
      RPCMarshalAs<MarshalSetHullStatus>,            RPCDeliverAs<DeliverSetHullStatus> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETGUIDEDTARGET), "FLPACKET_SERVER_SETGUIDEDTARGET",              0x0c,
      RPCMarshalAs<MarshalSetGuidedTarget>,          RPCDeliverAs<DeliverSetGuidedTarget> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SET_CAMERA), "FLPACKET_SERVER_SET_CAMERA",                   0x24,
      RPCMarshalAs<MarshalSetCamera>,                RPCDeliverAs<DeliverSetCamera> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_REVERT_CAMERA), "FLPACKET_SERVER_REVERT_CAMERA",                0x00,
      MarshalServerEmpty,                               RPCDeliverAs<DeliverRevertCamera> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_LOADHINT), "FLPACKET_SERVER_LOADHINT",                     0x0c,
      RPCMarshalAs<MarshalLoadHint>,                 RPCDeliverAs<DeliverLoadHint> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETDIRECTIVE), "FLPACKET_SERVER_SETDIRECTIVE",                 0x94,
      RPCMarshalAs<MarshalSetDirective>,             RPCDeliverAs<DeliverSetDirective> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SENDCOMM), "FLPACKET_SERVER_SENDCOMM",                     0x58,
      RPCMarshalAs<MarshalSendComm>,                 RPCDeliverAs<DeliverSendComm> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_USE_ITEM), "FLPACKET_SERVER_USE_ITEM",                     0x08,
      RPCMarshalAs<MarshalUseItem>,                  RPCDeliverAs<DeliverUseItem> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_PLAYERLIST), "FLPACKET_SERVER_PLAYERLIST",                   0x10,
      RPCMarshalAs<MarshalPlayerList>,               RPCDeliverAs<DeliverPlayerList> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_FORMATION_UPDATE), "FLPACKET_SERVER_FORMATION_UPDATE",             0x10,
      RPCMarshalAs<MarshalFormationUpdate>,          RPCDeliverAs<DeliverFormationUpdate> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_MISCOBJUPDATE), "FLPACKET_SERVER_MISCOBJUPDATE",                (unsigned short)sizeof(PayloadServerMiscObjUpdate),
      RPCMarshalAs<MarshalMiscObjUpdate>,            RPCDeliverAs<DeliverMiscObjUpdate> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_OBJECTCARGOUPDATE), "FLPACKET_SERVER_OBJECTCARGOUPDATE",            0x14,
      RPCMarshalAs<MarshalObjectCargoUpdate>,        RPCDeliverAs<DeliverObjectCargoUpdate> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SENDNNMESSAGE), "FLPACKET_SERVER_SENDNNMESSAGE",                0x04,
      RPCMarshalAs<MarshalServerDword<CServerSendNNMessagePacket>>,
      RPCDeliverAs<DeliverSendNNMessage> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SET_MUSIC), "FLPACKET_SERVER_SET_MUSIC",                    0x18,
      RPCMarshalAs<MarshalSetMusic>,                 RPCDeliverAs<DeliverSetMusic> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CANCEL_MUSIC), "FLPACKET_SERVER_CANCEL_MUSIC",                 0x00,
      MarshalServerEmpty,                               RPCDeliverAs<DeliverCancelMusic> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_PLAY_SOUND_EFFECT), "FLPACKET_SERVER_PLAY_SOUND_EFFECT",            0x04,
      RPCMarshalAs<MarshalServerDword<CServerPlaySoundEffectPacket>>,
      RPCDeliverAs<DeliverPlaySoundEffect> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY), "FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY",      0x04,
      RPCMarshalAs<MarshalServerByte>,                  RPCDeliverAs<DeliverGFMissionVendorWhyEmpty> },
    { PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_MISSIONSAVEA), "FLPACKET_SERVER_MISSIONSAVEA",                 0x04,
      RPCMarshalAs<MarshalServerDword<CServerMissionSaveAPacket>>,
      RPCDeliverAs<DeliverMissionSaveA> },
};

const unsigned int SERVER_PACKET_CODEC_COUNT =
    (unsigned int)(sizeof(g_ServerPacketCodecs) / sizeof(g_ServerPacketCodecs[0]));
