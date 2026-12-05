// The channel-2 (server to client) packet types, marshalled and delivered the way retail does
// it: each type's Marshal fills the payload from the IClient slot's arguments and its Deliver
// calls the real IClient in freelancer.exe.
//
// Retail: rpclocal.dll, the channel-2 cases of IServerImpl::HandlePacket.

#include "Payloads.h"
#include "PacketClasses.h"
#include "Containers.h"
#include "RPC/IClient.h"
// ch2 0x4d LOADHINT goes through COMMON.DLL CostumeHint::{Serialize,UnSerialize,CleanUp}.
// CollisionGroupDesc (ch2 0x48 SETCOLLISIONGROUPS).
#include "Common/Archetype.h"
// ch2 0x04/0x42 use the COMMON.DLL reputation imports (.rdata:06db3050..06db30ec, 06db305c);
// SinglePlayer comes from CmnMisc.h.
#include "Common/CmnMisc.h"
// MineExplosion (IClient::SendServerExplodeAsteroidMine).
#include "RPC/IClientArgs.h"
#include "Port/BitCast.h"

#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <new>

// Channel 2 is one-way: rpclocal's IClient (called by Server.dll) serializes, and
// IServerImpl::HandlePacket deserializes into the real IClient in freelancer.exe. Each layout
// is read from the sender (the IClient slot body), the receiver (the channel-2 case of
// IServerImpl::HandlePacket, jump table .text:0x06d83b44) and the registry size
// (payload == operator new() size - 0x20). Where the sender permutes the argument struct
// (LAUNCH, CREATEMINE, SETREMOVEITEM) the receiver's permutation is its strict inverse.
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
    // Float fields are moved as bit patterns: retail copies them with dword MOVs, not FLD/FSTP.
    // Reading a float field: BitCast<unsigned int>. Writing one goes through this memcpy: the
    // assignment `out = BitCast<float>(bits)` compiles to FLD/FSTP in some deliver functions,
    // which would quiet a signalling NaN.
    void RPCSetFloatBits(float& out, unsigned int bits) {
        std::memcpy(&out, &bits, sizeof(bits));
    }

    // The payload member, written with no size test. Senders store field by field rather
    // than via RPCPayloadWrite, which would also write the pad bytes retail leaves untouched.

    // ===========================================================================
    // Generic marshallers. Retail repeats these shapes across dozens of types; the codec
    // table below names the sender address of every type that uses each one. A shape that
    // serves several packet classes is a template on the class.
    // ===========================================================================

    // payload+0x00 = the 2nd argument, by value.
    template<typename PacketType>
    bool MarshalServerDword(PacketType& packet, const unsigned int* args, unsigned int argCount) {
        PayloadServerDword* wire = &packet.m_Wire;
        wire->Field_0x00 = args[1];
        return true;
    }

    // payload+0x00 = *(dword*)the 2nd argument. Used where the slot takes a const reference.
    bool MarshalServerDwordByRef(CServerSetStoryCuePacket& packet,
                                     const unsigned int* args, unsigned int argCount) {
        PayloadServerDword* wire = &packet.m_Wire;
        wire->Field_0x00 = *reinterpret_cast<const unsigned int*>(args[1]);
        return true;
    }

    // payload+0x00 = the low byte of the 2nd argument; the three bytes after it are not touched.
    bool MarshalServerByte(CServerGFMissionVendorWhyEmptyPacket& packet,
                               const unsigned int* args, unsigned int argCount) {
        PayloadServerByte* wire = &packet.m_Wire;
        wire->Field_0x00 = (unsigned char)(args[1] & 0xff);
        return true;
    }

    // payload+0x00 = *(byte*)the 2nd argument; the three bytes after it are not touched.
    bool MarshalServerByteByRef(CServerLoginResponsePacket& packet,
                                    const unsigned int* args, unsigned int argCount) {
        PayloadServerByte* wire = &packet.m_Wire;
        wire->Field_0x00 = *reinterpret_cast<const unsigned char*>(args[1]);
        return true;
    }

    // payload+0x00 = 2nd argument, payload+0x04 = 3rd argument.
    template<typename PacketType>
    bool MarshalServerDwordPair(PacketType& packet, const unsigned int* args, unsigned int argCount) {
        // Some senders (0x06d88930, 0x06d889c0) store the two in the other order; same bytes.
        PayloadServerDwordPair* wire = &packet.m_Wire;
        wire->Field_0x00 = args[1];
        wire->Field_0x04 = args[2];
        return true;
    }

    // FUN_06d97b00: payload+0x00 = size (3rd argument), payload+0x04 = an owned copy of the
    // buffer at the 2nd argument.
    template<typename PacketType>
    bool MarshalServerBlob(PacketType& packet, const unsigned int* args, unsigned int argCount) {
        PayloadServerBlob* wire = &packet.m_Wire;
        wire->buffer = RPCCopyBlock(reinterpret_cast<const void*>(args[1]), args[2]);
        wire->size = args[2];
        return true;
    }

    // FUN_06d90a00: the same, fields the other way round.
    bool MarshalServerBlobReversed(CServerGFUpdateAmbientScriptPacket& packet,
                                       const unsigned int* args, unsigned int argCount) {
        PayloadServerBlobReversed* wire = &packet.m_Wire;
        wire->buffer = RPCCopyBlock(reinterpret_cast<const void*>(args[1]), args[2]);
        wire->size = args[2];
        return true;
    }

    // Empty payload (REVERT_CAMERA 0x06d8af20, CANCEL_MUSIC 0x06d8c6e0): registry size 0x20,
    // the bare CDAPacket base.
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
        client->SlotCall(1u, static_cast<ParamType>(packet.m_Wire.Field_0x00));               \
        return true;                                                                        \
    }

#define RPC_SERVER_DELIVER_DWORD_BYREF(FnName, PacketClass, SlotCall, ParamType)               \
    static bool FnName(const PacketClass& packet, IClient* client, IChatClient*) {          \
        unsigned int one = 1u;                                                              \
        client->SlotCall(one, static_cast<ParamType>(packet.m_Wire.Field_0x00));              \
        return true;                                                                        \
    }

    // (1, payload+0x00, payload+0x04)
#define RPC_SERVER_DELIVER_PAIR(FnName, PacketClass, SlotCall)                                 \
    static bool FnName(const PacketClass& packet, IClient* client, IChatClient*) {          \
        client->SlotCall(1u, packet.m_Wire.Field_0x00, packet.m_Wire.Field_0x04);               \
        return true;                                                                        \
    }

    // (1, buffer, size) -- the blob shapes, buffer first then length, in either payload order
    // (PayloadServerBlob: +0x04, +0x00; PayloadServerBlobReversed: +0x00, +0x04).
#define RPC_SERVER_DELIVER_BLOB(FnName, PacketClass, SlotCall)                                 \
    static bool FnName(const PacketClass& packet, IClient* client, IChatClient*) {          \
        client->SlotCall(1u, static_cast<const unsigned char*>(packet.m_Wire.buffer),         \
                         packet.m_Wire.size);                                                 \
        return true;                                                                        \
    }

    // ===========================================================================
    // ch2 0x02 FLPACKET_SERVER_LOGINRESPONSE
    // Sender 0x06d883a0 (IClient+0x030). Receiver caseD_2 at 0x06d816ec copies the byte into
    // .data:0x06dbb904 and passes the address of that static, not of a temporary.
    // ===========================================================================
    unsigned char g_LoginResponseStatic = 0;   // retail .data:0x06dbb904

    bool DeliverLoginResponse(const CServerLoginResponsePacket& packet,
                              IClient* client, IChatClient*) {
        const PayloadServerByte& wire = packet.m_Wire;
        g_LoginResponseStatic = wire.Field_0x00;
        client->SendServerLoginResponse(1, g_LoginResponseStatic);
        return true;
    }

    // ===========================================================================
    // ch2 0x06 FLPACKET_SERVER_DESTROYOBJECT
    // Sender 0x06d89140 (IClient+0x0dc): payload+0x00 = [A1+0x00], payload+0x04 = byte [A1+0x04].
    // Receiver caseD_6 at 0x06d81f6a delivers through the static pair .data:0x06dbb824 /
    // 0x06dbb828 (lazily initialised, atexit-registered).
    // ===========================================================================
    ServerDestroyObjectInfo g_DestroyObjectStatic = { 0, 0, { 0, 0, 0 } };

    bool MarshalDestroyObject(CServerDestroyObjectPacket& packet,
                              const unsigned int* args, unsigned int argCount) {
        const ServerDestroyObjectInfo* info =
            reinterpret_cast<const ServerDestroyObjectInfo*>(args[1]);
        PayloadServerDestroyObject* wire = &packet.m_Wire;
        wire->objectID = info->objectID;
        wire->destroyType = info->destroyType;
        return true;
    }

    bool DeliverDestroyObject(const CServerDestroyObjectPacket& packet,
                              IClient* client, IChatClient*) {
        const PayloadServerDestroyObject& wire = packet.m_Wire;
        g_DestroyObjectStatic.objectID = wire.objectID;
        // Retail stores a zero-extended dword: the byte plus three cleared pad bytes.
        g_DestroyObjectStatic.destroyType = wire.destroyType;
        g_DestroyObjectStatic.Pad_0x05[0] = 0;
        g_DestroyObjectStatic.Pad_0x05[1] = 0;
        g_DestroyObjectStatic.Pad_0x05[2] = 0;
        client->SendServerDestroyObject(1, g_DestroyObjectStatic);
        return true;
    }

    // ===========================================================================
    // ch2 0x07 FLPACKET_SERVER_LAUNCH
    // Sender 0x06d8a080 (IClient+0x0f0), receiver caseD_7 at 0x06d81951.
    // ===========================================================================
    bool MarshalLaunch(CServerLaunchPacket& packet, const unsigned int* args,
                       unsigned int argCount) {
        const ServerLaunchInfo* info = reinterpret_cast<const ServerLaunchInfo*>(args[1]);
        PayloadServerLaunch wire;
        wire.shipID = info->shipID;
        wire.launchObjID = info->launchObjID;
        wire.launchPosIndex = info->launchPosIndex;
        wire.position = info->position;
        wire.orientation = info->orientation;
        return RPCPayloadWrite(packet.m_Wire, wire);
    }

    bool DeliverLaunch(const CServerLaunchPacket& packet, IClient* client,
                       IChatClient*) {
        const PayloadServerLaunch& wire = packet.m_Wire;
        ServerLaunchInfo info;
        info.shipID = wire.shipID;
        info.launchObjID = wire.launchObjID;
        info.launchPosIndex = wire.launchPosIndex;
        info.orientation = wire.orientation;
        info.position = wire.position;
        client->SendServerLaunch(1, info);
        return true;
    }

    // ===========================================================================
    // ch2 0x0a FLPACKET_SERVER_ACTIVATEOBJECT
    // Sender 0x06d89770 (IClient+0x0e0), receiver caseD_a at 0x06d823ab (three statics).
    // ===========================================================================
    PayloadServerActivateObject g_ActivateObjectStatic = { 0, 0, { 0, 0, 0 }, 0 };

    bool MarshalActivateObject(CServerActivateObjectPacket& packet,
                               const unsigned int* args, unsigned int argCount) {
        const PayloadServerActivateObject* info =
            reinterpret_cast<const PayloadServerActivateObject*>(args[1]);
        PayloadServerActivateObject* wire = &packet.m_Wire;
        wire->objectID = info->objectID;
        wire->activateParam = info->activateParam;
        wire->activate = info->activate;
        return true;
    }

    bool DeliverActivateObject(const CServerActivateObjectPacket& packet,
                               IClient* client, IChatClient*) {
        const PayloadServerActivateObject& wire = packet.m_Wire;
        g_ActivateObjectStatic.objectID = wire.objectID;
        g_ActivateObjectStatic.activate = wire.activate;
        g_ActivateObjectStatic.Pad_0x05[0] = 0;
        g_ActivateObjectStatic.Pad_0x05[1] = 0;
        g_ActivateObjectStatic.Pad_0x05[2] = 0;
        g_ActivateObjectStatic.activateParam = wire.activateParam;
        client->SendServerActivateObject(1, g_ActivateObjectStatic);
        return true;
    }

    // ===========================================================================
    // ch2 0x0b FLPACKET_SERVER_LAND
    // Sender 0x06d8a990 (IClient+0x0ec), receiver caseD_b at 0x06d8237c.
    // ===========================================================================
    // The payload is ServerLandInfo as it stands (the generic three-dword shape on the wire).
    bool MarshalThreeDwordsByRef(CServerLandPacket& packet, const unsigned int* args,
                                 unsigned int argCount) {
        const ServerLandInfo* info = reinterpret_cast<const ServerLandInfo*>(args[1]);
        ServerLandInfo* wire = &packet.m_Wire;
        wire->shipID = info->shipID;
        wire->baseID = info->baseID;
        wire->dockID = info->dockID;
        return true;
    }

    bool DeliverLand(const CServerLandPacket& packet, IClient* client, IChatClient*) {
        const ServerLandInfo& wire = packet.m_Wire;
        ServerLandInfo info;
        info.shipID = wire.shipID;
        info.dockID = wire.dockID;
        info.baseID = wire.baseID;
        client->SendServerLand(1, info);
        return true;
    }

    // ===========================================================================
    // ch2 0x21 FLPACKET_SERVER_SYSTEM_SWITCH_OUT
    // Sender 0x06d8a860 (IClient+0x0e4). Receiver caseD_21 at 0x06d82351 delivers through the
    // statics .data:0x06dbb82c / 0x06dbb830. The payload is ServerSystemSwitchOutInfo as it
    // stands (the generic dword-pair shape on the wire).
    // ===========================================================================
    ServerSystemSwitchOutInfo g_SystemSwitchOutStatic = { 0, 0 };

    bool MarshalDwordPairByRef(CServerSystemSwitchOutPacket& packet,
                               const unsigned int* args, unsigned int argCount) {
        const ServerSystemSwitchOutInfo* info =
            reinterpret_cast<const ServerSystemSwitchOutInfo*>(args[1]);
        ServerSystemSwitchOutInfo* wire = &packet.m_Wire;
        wire->shipID = info->shipID;
        wire->gateID = info->gateID;
        return true;
    }

    bool DeliverSystemSwitchOut(const CServerSystemSwitchOutPacket& packet,
                                IClient* client, IChatClient*) {
        const ServerSystemSwitchOutInfo& wire = packet.m_Wire;
        g_SystemSwitchOutStatic.shipID = wire.shipID;
        g_SystemSwitchOutStatic.gateID = wire.gateID;
        client->SendServerSystemSwitchOut(1, g_SystemSwitchOutStatic);
        return true;
    }

    // ===========================================================================
    // ch2 0x27 FLPACKET_SERVER_REQUESTCREATESHIPRESP
    // Sender 0x06d8a130 (IClient+0x0f4), receiver caseD_27 at 0x06d819b1.
    // ===========================================================================
    bool MarshalRequestCreateShipResp(CServerRequestCreateShipRespPacket& packet,
                                      const unsigned int* args, unsigned int argCount) {
        PayloadServerRequestCreateShipResp* wire = &packet.m_Wire;
        wire->shipID = args[2];
        wire->success = (unsigned char)(args[1] & 0xff);
        return true;
    }

    bool DeliverRequestCreateShipResp(const CServerRequestCreateShipRespPacket& packet,
                                      IClient* client, IChatClient*) {
        const PayloadServerRequestCreateShipResp& wire = packet.m_Wire;
        // The receiver pushes the byte zero-extended; the sender only ever stored a bool's 0/1.
        client->SendServerRequestCreateShipResp(1, wire.success != 0, wire.shipID);
        return true;
    }

    // ===========================================================================
    // ch2 0x2c FLPACKET_SERVER_CREATEMINE
    // Sender 0x06d8a180 (IClient+0x0c4), receiver caseD_2c at 0x06d81ac1. The two field
    // groups swap places on the wire and swap back on arrival.
    // ===========================================================================
    // The argument is Server.dll's ServerCreateProjectileInfo (built by FUN_06d07c80, the same
    // record CREATECOUNTER sends); all eighteen fields are copied with plain MOVs.
    bool MarshalCreateMine(CServerCreateMinePacket& packet, const unsigned int* args,
                           unsigned int argCount) {
        const ServerCreateProjectileInfo* info =
            reinterpret_cast<const ServerCreateProjectileInfo*>(args[1]);
        PayloadServerCreateMine wire;
        wire.objID = info->objID;                                    // arg +0x00
        wire.archetypeNickname = info->archetypeNickname;                        // arg +0x04
        wire.ownerID = info->ownerID;                                  // arg +0x08
        wire.subObjID = info->subObjID;                                 // arg +0x0c, a word
        wire.Pad_0x0e = 0;
        wire.orientWBits = BitCast<unsigned int>(info->orientation.w);           // arg +0x1c
        wire.orientXBits = BitCast<unsigned int>(info->orientation.x);           // arg +0x20
        wire.orientYBits = BitCast<unsigned int>(info->orientation.y);           // arg +0x24
        wire.orientZBits = BitCast<unsigned int>(info->orientation.z);           // arg +0x28
        wire.posXBits = BitCast<unsigned int>(info->position.x);              // arg +0x10
        wire.posYBits = BitCast<unsigned int>(info->position.y);              // arg +0x14
        wire.posZBits = BitCast<unsigned int>(info->position.z);              // arg +0x18
        wire.velXBits = BitCast<unsigned int>(info->velocity.x);              // arg +0x2c
        wire.velYBits = BitCast<unsigned int>(info->velocity.y);              // arg +0x30
        wire.velZBits = BitCast<unsigned int>(info->velocity.z);              // arg +0x34
        wire.angVelXBits = BitCast<unsigned int>(info->angularVelocity.x);            // arg +0x38
        wire.angVelYBits = BitCast<unsigned int>(info->angularVelocity.y);            // arg +0x3c
        wire.angVelZBits = BitCast<unsigned int>(info->angularVelocity.z);            // arg +0x40
        wire.ownerPlayer = info->ownerPlayer;                               // arg +0x44
        return RPCPayloadWrite(packet.m_Wire, wire);
    }

    bool DeliverCreateMine(const CServerCreateMinePacket& packet, IClient* client,
                           IChatClient*) {
        const PayloadServerCreateMine& wire = packet.m_Wire;
        ServerCreateProjectileInfo info;
        info.objID = wire.objID;
        info.archetypeNickname = wire.archetypeNickname;
        info.ownerID = wire.ownerID;
        info.subObjID = wire.subObjID;
        // Retail leaves this half of the local as stack garbage; the port zeroes it (safety fix,
        // docs/deviations.md "indeterminate stack bytes are written as zeros").
        info.Pad0e = 0;
        RPCSetFloatBits(info.position.x, wire.posXBits);
        RPCSetFloatBits(info.position.y, wire.posYBits);
        RPCSetFloatBits(info.position.z, wire.posZBits);
        RPCSetFloatBits(info.orientation.w, wire.orientWBits);
        RPCSetFloatBits(info.orientation.x, wire.orientXBits);
        RPCSetFloatBits(info.orientation.y, wire.orientYBits);
        RPCSetFloatBits(info.orientation.z, wire.orientZBits);
        RPCSetFloatBits(info.velocity.x, wire.velXBits);
        RPCSetFloatBits(info.velocity.y, wire.velYBits);
        RPCSetFloatBits(info.velocity.z, wire.velZBits);
        RPCSetFloatBits(info.angularVelocity.x, wire.angVelXBits);
        RPCSetFloatBits(info.angularVelocity.y, wire.angVelYBits);
        RPCSetFloatBits(info.angularVelocity.z, wire.angVelZBits);
        info.ownerPlayer = wire.ownerPlayer;
        client->SendServerCreateMine(1, info);
        return true;
    }

    // ===========================================================================
    // ch2 0x2e FLPACKET_SERVER_SETADDITEM
    // Sender 0x06d885c0 (IClient+0x068), receiver caseD_2e at 0x06d819ed.
    // ===========================================================================
    bool MarshalSetAddItem(CServerSetAddItemPacket& packet, const unsigned int* args,
                           unsigned int argCount) {
        const EquipDesc* desc = reinterpret_cast<const EquipDesc*>(args[2]);
        PayloadServerSetAddItem wire;
        wire.archID = desc->m_ArchID;
        wire.count = desc->m_Count;
        wire.hardpointSize = 0;
        wire.addResult = args[1];
        wire.id = (unsigned int)desc->m_ID;
        wire.health = desc->m_Health;
        wire.equipped = desc->m_Equipped;
        wire.mission = (unsigned char)(desc->m_Mission ? 1 : 0);
        wire.Pad_0x1a[0] = 0;
        wire.Pad_0x1a[1] = 0;
        wire.hardpoint = nullptr;

        // The hardpoint travels only when EquipDesc::is_internal() is false (retail imports it,
        // IAT .rdata:0003826c). Not the same as an empty-string test: an internal item carries a
        // non-empty interned cargo-bay name that retail still omits.
        if (!desc->IsInternal()) {
            // FUN_06d97470(packet, str, len), which no-ops when len == 0.
            const unsigned int length = RPCStringLength(desc->m_Hardpoint);
            if (length != 0) {
                wire.hardpoint = static_cast<char*>(RPCCopyBlock(desc->m_Hardpoint, length + 1));
                wire.hardpointSize = length + 1;
            }
        }

        return RPCPayloadWrite(packet.m_Wire, wire);
    }

    bool DeliverSetAddItem(const CServerSetAddItemPacket& packet, IClient* client,
                           IChatClient*) {
        const PayloadServerSetAddItem& wire = packet.m_Wire;
        // Retail fills a Common.dll EquipDesc through the exported setters, in this order.
        EquipDesc desc;
        desc.SetArchID(wire.archID);                      // payload+0x00
        desc.SetID((unsigned short)(wire.id & 0xffff));   // payload+0x10 as a word
        desc.SetCount(wire.count);                         // payload+0x04
        desc.SetStatus(wire.health);                       // payload+0x14
        desc.SetEquipped(wire.equipped);             // payload+0x18
        // No setter for bMission; retail stores it straight into the struct.
        desc.m_Mission = (wire.mission != 0);
        if (wire.hardpointSize != 0) {
            // StringAlloc interns the name in Common.dll's string cache so the EquipDesc keeps a
            // permanent pointer; retail's CacheString temporary is one pointer wide.
            CacheString interned;
            interned.m_Value = StringAlloc(wire.hardpoint, false);
            desc.SetHardpoint(interned);
        } else {
            desc.MakeInternal();
        }
        client->SendServerSetAddItem(1, (int)wire.addResult, desc);
        return true;
    }

    // ===========================================================================
    // ch2 0x2f FLPACKET_SERVER_SETREMOVEITEM
    // Sender 0x06d88670 (IClient+0x06c), receiver caseD_2f at 0x06d81aa0.
    // ===========================================================================
    bool MarshalSetRemoveItem(CServerSetRemoveItemPacket& packet,
                              const unsigned int* args, unsigned int argCount) {
        PayloadServerSetRemoveItem* wire = &packet.m_Wire;
        wire->removeResult = args[1];
        wire->itemID = args[2] & 0xffff;
        wire->count = args[3];
        return true;
    }

    bool DeliverSetRemoveItem(const CServerSetRemoveItemPacket& packet,
                              IClient* client, IChatClient*) {
        const PayloadServerSetRemoveItem& wire = packet.m_Wire;
        client->SendServerSetRemoveItem(1, (int)wire.removeResult,
                                        (unsigned short)(wire.itemID & 0xffff),
                                        (int)wire.count);
        return true;
    }

    // ===========================================================================
    // ch2 0x31 FLPACKET_SERVER_EXPLODEASTEROIDMINE
    // Sender 0x06d8a360 (IClient+0x0d0), receiver caseD_31 at 0x06d81b6d.
    // ===========================================================================
    // The argument is Server.dll's MineExplosion (built by MedMine::update); floats as bits.
    bool MarshalFourDwordsByRef(CServerExplodeAsteroidMinePacket& packet,
                                const unsigned int* args, unsigned int argCount) {
        const MineExplosion* info = reinterpret_cast<const MineExplosion*>(args[1]);
        PayloadServerExplodeAsteroidMine* wire = &packet.m_Wire;
        wire->mineID = info->mineID;
        wire->offsetXBits = BitCast<unsigned int>(info->offset.x);
        wire->offsetYBits = BitCast<unsigned int>(info->offset.y);
        wire->offsetZBits = BitCast<unsigned int>(info->offset.z);
        return true;
    }

    bool DeliverExplodeAsteroidMine(const CServerExplodeAsteroidMinePacket& packet,
                                    IClient* client, IChatClient*) {
        const PayloadServerExplodeAsteroidMine& wire = packet.m_Wire;
        MineExplosion info;
        info.mineID = wire.mineID;
        RPCSetFloatBits(info.offset.x, wire.offsetXBits);
        RPCSetFloatBits(info.offset.y, wire.offsetYBits);
        RPCSetFloatBits(info.offset.z, wire.offsetZBits);
        client->SendServerExplodeAsteroidMine(1, info);
        return true;
    }

    // ===========================================================================
    // ch2 0x33 FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE
    // Sender 0x06d8ac40 (IClient+0x124), receiver caseD_33 at 0x06d823df. The "1" travels by
    // reference here.
    // ===========================================================================
    bool MarshalSetMissionObjectiveState(CServerSetMissionObjectiveStatePacket& packet,
                                         const unsigned int* args, unsigned int argCount) {
        // The byte index widens to a dword.
        const ServerMissionObjectiveStateInfo* info =
            reinterpret_cast<const ServerMissionObjectiveStateInfo*>(args[1]);
        PayloadServerSetMissionObjectiveState* wire =
            &packet.m_Wire;
        wire->missionID = info->missionID;
        wire->objectiveIndex = (unsigned int)info->objectiveIndex;
        wire->state = (unsigned short)(info->state & 0xffff);
        return true;
    }

    bool DeliverSetMissionObjectiveState(const CServerSetMissionObjectiveStatePacket& packet,
                                         IClient* client, IChatClient*) {
        const PayloadServerSetMissionObjectiveState& wire = packet.m_Wire;
        ServerMissionObjectiveStateInfo info;
        info.missionID = wire.missionID;
        info.objectiveIndex = (unsigned char)(wire.objectiveIndex & 0xff);
        info.Pad_0x05[0] = 0;
        info.Pad_0x05[1] = 0;
        info.Pad_0x05[2] = 0;
        info.state = (unsigned int)wire.state;
        unsigned int one = 1;
        client->SendServerSetMissionObjectiveState(one, info);
        return true;
    }

    // ===========================================================================
    // ch2 0x38 FLPACKET_SERVER_ITEMTRACTORED
    // Sender 0x06d88c60 (IClient+0x100), receiver caseD_38 at 0x06d81e3d.
    // ===========================================================================
    bool MarshalItemTractored(CServerItemTractoredPacket& packet,
                              const unsigned int* args, unsigned int argCount) {
        const PayloadServerItemTractored* info =
            reinterpret_cast<const PayloadServerItemTractored*>(args[1]);
        PayloadServerItemTractored* wire = &packet.m_Wire;
        wire->lootID = info->lootID;
        wire->shipID = info->shipID;
        wire->tractorEquipID = info->tractorEquipID;
        wire->unitsTaken = info->unitsTaken;
        return true;
    }

    bool DeliverItemTractored(const CServerItemTractoredPacket& packet,
                              IClient* client, IChatClient*) {
        const PayloadServerItemTractored& wire = packet.m_Wire;
        PayloadServerItemTractored info = wire;
        client->SendServerItemTractored(1, info);
        return true;
    }

    // ===========================================================================
    // ch2 0x3c FLPACKET_SERVER_REPAIROBJECT
    // Sender 0x06d8bfe0 (IClient+0x150), receiver caseD_3c at 0x06d82b55. The literal 1 is
    // passed by value here, unlike its neighbours in the same slot range.
    // ===========================================================================
    bool MarshalRepairObject(CServerRepairObjectPacket& packet,
                             const unsigned int* args, unsigned int argCount) {
        const ServerRepairObjectInfo* info =
            reinterpret_cast<const ServerRepairObjectInfo*>(args[1]);
        PayloadServerRepairObject* wire = &packet.m_Wire;
        wire->equipID = (unsigned int)info->equipID;
        wire->objectID = info->objectID;
        wire->points = info->points;
        return true;
    }

    bool DeliverRepairObject(const CServerRepairObjectPacket& packet, IClient* client,
                             IChatClient*) {
        const PayloadServerRepairObject& wire = packet.m_Wire;
        ServerRepairObjectInfo info;
        info.objectID = wire.objectID;
        info.equipID = (unsigned short)(wire.equipID & 0xffff);
        info.Pad_0x06 = 0;   // retail leaves this half untouched; zeroed (deviations.md, safety fixes)
        info.points = wire.points;
        client->SendServerRepairObject(1, info);
        return true;
    }

    // ===========================================================================
    // ch2 0x41 FLPACKET_SERVER_BURNFUSE
    // Sender 0x06d8c170 (IClient+0x15c), receiver caseD_41 at 0x06d82c04.
    // ===========================================================================
    bool MarshalBurnFuse(CServerBurnFusePacket& packet, const unsigned int* args,
                         unsigned int argCount) {
        // Built by EqObj::LightFuse / UnlightFuse. Floats travel as bits; pad bytes are not
        // touched.
        const ServerBurnFuseInfo* info = reinterpret_cast<const ServerBurnFuseInfo*>(args[1]);
        PayloadServerBurnFuse* wire = &packet.m_Wire;
        wire->sourceID = info->sourceID;
        wire->objectID = info->objectID;
        wire->fuseID = info->fuseID;
        wire->subObjID = info->subObjID;
        wire->atTBits = BitCast<unsigned int>(info->atT);
        wire->lifetimeBits = BitCast<unsigned int>(info->lifetime);
        wire->lit = info->lit;
        return true;
    }

    bool DeliverBurnFuse(const CServerBurnFusePacket& packet, IClient* client,
                         IChatClient*) {
        const PayloadServerBurnFuse& wire = packet.m_Wire;
        // Pads are copied as the wire carried them.
        ServerBurnFuseInfo info;
        info.sourceID = wire.sourceID;
        info.objectID = wire.objectID;
        info.fuseID = wire.fuseID;
        info.subObjID = wire.subObjID;
        info.Pad_0x0e = wire.Pad_0x0e;
        RPCSetFloatBits(info.atT, wire.atTBits);
        RPCSetFloatBits(info.lifetime, wire.lifetimeBits);
        info.lit = wire.lit;
        info.Pad_0x19[0] = wire.Pad_0x19[0];
        info.Pad_0x19[1] = wire.Pad_0x19[1];
        info.Pad_0x19[2] = wire.Pad_0x19[2];
        unsigned int one = 1;
        client->SendServerBurnFuse(one, info);
        return true;
    }

    // ===========================================================================
    // ch2 0x43 FLPACKET_SERVER_SET_STORY_CUE
    // Sender 0x06d8ae50 (IClient+0x168), receiver caseD_43 at 0x06d82541. Both the session id
    // and the payload dword travel by reference.
    // ===========================================================================
    bool DeliverSetStoryCue(const CServerSetStoryCuePacket& packet, IClient* client,
                            IChatClient*) {
        const PayloadServerDword& wire = packet.m_Wire;
        PayloadServerDword info = wire;
        unsigned int one = 1;
        client->SendServerSetStoryCue(one, info.Field_0x00);
        return true;
    }

    // ===========================================================================
    // ch2 0x44 FLPACKET_SERVER_REQUEST_RETURNED
    // Sender 0x06d8a9e0 (IClient+0x14c), receiver caseD_44 at 0x06d81918.
    // ===========================================================================
    bool MarshalRequestReturned(CServerRequestReturnedPacket& packet,
                                const unsigned int* args, unsigned int argCount) {
        PayloadServerRequestReturned wire;
        wire.shipID = args[1];
        wire.requestType = (unsigned char)(args[2] & 0xff);
        wire.response = (signed char)(args[3] & 0xff);
        wire.extra = (signed char)(args[4] & 0xff);
        wire.Pad_0x07 = 0;
        return RPCPayloadWrite(packet.m_Wire, wire);
    }

    bool DeliverRequestReturned(const CServerRequestReturnedPacket& packet,
                                IClient* client, IChatClient*) {
        const PayloadServerRequestReturned& wire = packet.m_Wire;
        unsigned int one = 1;
        client->SendServerRequestReturned(one,
                       wire.shipID,
                       (int)wire.requestType,       // MOVZX
                       (int)wire.response,       // MOVSX
                       (int)wire.extra);      // MOVSX
        return true;
    }

    // ===========================================================================
    // ch2 0x46 FLPACKET_SERVER_MARKOBJ
    // Sender 0x06d8ace0 (IClient+0x12c), receiver caseD_46 at 0x06d82420.
    // ===========================================================================
    bool MarshalMarkObj(CServerMarkObjPacket& packet, const unsigned int* args,
                        unsigned int argCount) {
        PayloadServerMarkObj* wire = &packet.m_Wire;
        wire->objectID = args[1];
        wire->markType = (unsigned char)(args[2] & 0xff);
        return true;
    }

    bool DeliverMarkObj(const CServerMarkObjPacket& packet, IClient* client,
                        IChatClient*) {
        const PayloadServerMarkObj& wire = packet.m_Wire;
        unsigned int one = 1;
        client->SendServerMarkObj(one, wire.objectID, (int)wire.markType);
        return true;
    }

    // ===========================================================================
    // ch2 0x47 FLPACKET_SERVER_CFGINTERFACENOTIFICATION
    // Sender 0x06d8ad30 (IClient+0x130), receiver caseD_47 at 0x06d8244f.
    // ===========================================================================
    bool MarshalCfgInterfaceNotification(CServerCfgInterfaceNotificationPacket& packet,
                                         const unsigned int* args, unsigned int argCount) {
        const PayloadServerCfgInterfaceNotification* info =
            reinterpret_cast<const PayloadServerCfgInterfaceNotification*>(args[1]);
        PayloadServerCfgInterfaceNotification* wire =
            &packet.m_Wire;
        wire->notifType = info->notifType;
        wire->param = info->param;
        wire->enable = info->enable;
        return true;
    }

    bool DeliverCfgInterfaceNotification(const CServerCfgInterfaceNotificationPacket& packet,
                                         IClient* client, IChatClient*) {
        const PayloadServerCfgInterfaceNotification& wire = packet.m_Wire;
        PayloadServerCfgInterfaceNotification info;
        info.notifType = wire.notifType;
        info.param = wire.param;
        info.enable = (unsigned char)((wire.enable != 0) ? 1 : 0);   // retail TEST/SETNZ
        info.Pad_0x09[0] = 0;
        info.Pad_0x09[1] = 0;
        info.Pad_0x09[2] = 0;
        unsigned int one = 1;
        client->SendServerCfgInterfaceNotification(one, info);
        return true;
    }

    // ===========================================================================
    // ch2 0x49 FLPACKET_SERVER_SETHULLSTATUS
    // Sender 0x06d88420 (IClient+0x058): the 2nd argument is the float itself, by value.
    // Receiver caseD_49 at 0x06d83032 pushes the raw dword straight back out.
    // ===========================================================================
    bool MarshalSetHullStatus(CServerSetHullStatusPacket& packet,
                              const unsigned int* args, unsigned int argCount) {
        // Retail moves it through FLD/FSTP, which would also quiet a signalling NaN; the port
        // copies the bits.
        std::memcpy(&packet.m_Wire.hullStatus, &args[1], sizeof(unsigned int));
        return true;
    }

    // ===========================================================================
    // ch2 0x4a FLPACKET_SERVER_SETGUIDEDTARGET
    // Sender 0x06d8a800 (IClient+0x0d4), receiver caseD_4a at 0x06d83048.
    // ===========================================================================
    bool MarshalSetGuidedTarget(CServerSetGuidedTargetPacket& packet,
                                const unsigned int* args, unsigned int argCount) {
        PayloadServerSetGuidedTarget* wire = &packet.m_Wire;
        wire->guidedID = args[1];
        wire->targetID = args[2];
        wire->targetSubObjID = (unsigned short)(args[3] & 0xffff);
        return true;
    }

    bool DeliverSetGuidedTarget(const CServerSetGuidedTargetPacket& packet,
                                IClient* client, IChatClient*) {
        const PayloadServerSetGuidedTarget& wire = packet.m_Wire;
        client->SendServerSetGuidedTarget(1, wire.guidedID, wire.targetID, wire.targetSubObjID);
        return true;
    }

    // ===========================================================================
    // ch2 0x4b FLPACKET_SERVER_SET_CAMERA
    // Sender 0x06d8ae90 (IClient+0x160), receiver caseD_4b at 0x06d82573.
    // ===========================================================================
    bool MarshalSetCamera(CServerSetCameraPacket& packet, const unsigned int* args,
                          unsigned int argCount) {
        const PayloadServerSetCamera* info =
            reinterpret_cast<const PayloadServerSetCamera*>(args[1]);
        PayloadServerSetCamera wire = *info;
        return RPCPayloadWrite(packet.m_Wire, wire);
    }

    bool DeliverSetCamera(const CServerSetCameraPacket& packet, IClient* client,
                          IChatClient*) {
        const PayloadServerSetCamera& wire = packet.m_Wire;
        PayloadServerSetCamera info = wire;
        unsigned int one = 1;
        client->SendServerSetCamera(one, info);
        return true;
    }

    // ===========================================================================
    // ch2 0x4c FLPACKET_SERVER_REVERT_CAMERA / 0x58 FLPACKET_SERVER_CANCEL_MUSIC
    // Empty payloads. 0x4c takes the "1" by reference (caseD_4c at 0x06d825fd), 0x58 takes it
    // by value (caseD_58 at 0x06d813a1).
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
    // Sender 0x06d88cc0 (IClient+0x104), receiver caseD_51 at 0x06d81e77.
    // ===========================================================================
    bool MarshalUseItem(CServerUseItemPacket& packet, const unsigned int* args,
                        unsigned int argCount) {
        const PayloadServerUseItem* info = reinterpret_cast<const PayloadServerUseItem*>(args[1]);
        PayloadServerUseItem* wire = &packet.m_Wire;
        wire->objectID = info->objectID;
        wire->equipID = info->equipID;
        wire->count = info->count;
        return true;
    }

    bool DeliverUseItem(const CServerUseItemPacket& packet, IClient* client,
                        IChatClient*) {
        const PayloadServerUseItem& wire = packet.m_Wire;
        PayloadServerUseItem info = wire;
        client->SendServerUseItem(1, info);
        return true;
    }
} // namespace

// ===========================================================================
// The generic deliverers, one per slot.
// ===========================================================================

RPC_SERVER_DELIVER_DWORD(DeliverSetShipArch, CServerSetShipArchPacket,
                      SendServerSetShipArch, unsigned int)    // 0x23 -> +0x054
RPC_SERVER_DELIVER_DWORD(DeliverGFCompleteCharList, CServerGFCompleteCharListPacket,
                      SendServerGFCompleteCharList, unsigned int)  // 0x0f -> +0x07c
RPC_SERVER_DELIVER_DWORD(DeliverGFCompleteScriptBehaviorList, CServerGFCompleteScriptBehaviorListPacket,
                      SendServerGFCompleteScriptBehaviorList, unsigned int)  // 0x11 -> +0x088
RPC_SERVER_DELIVER_DWORD(DeliverGFCompleteAmbientScriptList, CServerGFCompleteAmbientScriptListPacket,
                      SendServerGFCompleteAmbientScriptList, unsigned int)  // 0x13 -> +0x094
RPC_SERVER_DELIVER_DWORD(DeliverGFCompleteMissionComputerList, CServerGFCompleteMissionComputerListPacket,
                      SendServerGFCompleteMissionComputerList, unsigned int)  // 0x10 -> +0x0a0
RPC_SERVER_DELIVER_DWORD(DeliverGFCompleteNewsBroadcastList, CServerGFCompleteNewsBroadcastListPacket,
                      SendServerGFCompleteNewsBroadcastList, unsigned int)  // 0x0e -> +0x0b4
RPC_SERVER_DELIVER_DWORD(DeliverSendNNMessage, CServerSendNNMessagePacket,
                      SendServerSendNNMessage, unsigned int)  // 0x56 -> +0x114
RPC_SERVER_DELIVER_DWORD(DeliverMissionSaveA, CServerMissionSaveAPacket,
                      SendServerMissionSaveA, unsigned long)  // 0x5b -> +0x128
RPC_SERVER_DELIVER_DWORD(DeliverPlaySoundEffect, CServerPlaySoundEffectPacket,
                      SendServerPlaySoundEffect, unsigned int)  // 0x59 -> +0x1f0

RPC_SERVER_DELIVER_DWORD_BYREF(DeliverSetCash, CServerSetCashPacket,
                            SendServerSetCash, int)           // 0x30 -> +0x134
RPC_SERVER_DELIVER_DWORD_BYREF(DeliverSetNumKills, CServerSetNumKillsPacket,
                            SendServerSetNumKills, int)       // 0x3e -> +0x138
RPC_SERVER_DELIVER_DWORD_BYREF(DeliverSetMissionSuccesses, CServerSetMissionSuccessesPacket,
                            SendServerSetMissionSuccesses, int)  // 0x3f -> +0x13c
RPC_SERVER_DELIVER_DWORD_BYREF(DeliverSetMissionFailures, CServerSetMissionFailuresPacket,
                            SendServerSetMissionFailures, int)  // 0x40 -> +0x140

RPC_SERVER_DELIVER_PAIR(DeliverSetStartRoom, CServerSetStartRoomPacket,
                     SendServerSetStartRoom)                  // 0x0d -> +0x070
RPC_SERVER_DELIVER_PAIR(DeliverGFDestroyCharacter, CServerGFDestroyCharacterPacket,
                     SendServerGFDestroyCharacter)            // 0x15 -> +0x074
RPC_SERVER_DELIVER_PAIR(DeliverGFDestroyScriptBehavior, CServerGFDestroyScriptBehaviorPacket,
                     SendServerGFDestroyScriptBehavior)       // 0x17 -> +0x084
RPC_SERVER_DELIVER_PAIR(DeliverGFDestroyAmbientScript, CServerGFDestroyAmbientScriptPacket,
                     SendServerGFDestroyAmbientScript)        // 0x19 -> +0x090
RPC_SERVER_DELIVER_PAIR(DeliverGFDestroyMissionComputer, CServerGFDestroyMissionComputerPacket,
                     SendServerGFDestroyMissionComputer)      // 0x16 -> +0x098
RPC_SERVER_DELIVER_PAIR(DeliverGFDestroyNewsBroadcast, CServerGFDestroyNewsBroadcastPacket,
                     SendServerGFDestroyNewsBroadcast)        // 0x14 -> +0x0ac
RPC_SERVER_DELIVER_PAIR(DeliverScanNotify, CServerScanNotifyPacket,
                     SendServerScanNotify)                    // 0x39 -> +0x1b4

RPC_SERVER_DELIVER_BLOB(DeliverGFUpdateChar, CServerGFUpdateCharPacket,
                     SendServerGFUpdateChar)                  // 0x26 -> +0x078
RPC_SERVER_DELIVER_BLOB(DeliverGFScriptBehavior, CServerGFScriptBehaviorPacket,
                     SendServerGFScriptBehavior)              // 0x1a -> +0x080
RPC_SERVER_DELIVER_BLOB(DeliverGFUpdateMissionComputer, CServerGFUpdateMissionComputerPacket,
                     SendServerGFUpdateMissionComputer)       // 0x1d -> +0x09c
RPC_SERVER_DELIVER_BLOB(DeliverGFMissionVendorAcceptance, CServerGFMissionVendorAcceptancePacket,
                     SendServerGFMissionVendorAcceptance)     // 0x20 -> +0x0a4
RPC_SERVER_DELIVER_BLOB(DeliverGFUpdateNewsBroadcast, CServerGFUpdateNewsBroadcastPacket,
                     SendServerGFUpdateNewsBroadcast)         // 0x1e -> +0x0b0

RPC_SERVER_DELIVER_BLOB(DeliverGFUpdateAmbientScript, CServerGFUpdateAmbientScriptPacket,
                     SendServerGFUpdateAmbientScript)         // 0x1f -> +0x08c

// Types and helpers local to this file.
namespace {
// ch2 0x49 FLPACKET_SERVER_SETHULLSTATUS -> +0x058; the bits are moved, not the value.
bool DeliverSetHullStatus(const CServerSetHullStatusPacket& packet,
                          IClient* client, IChatClient*) {
    float hullStatus = 0.0f;
    std::memcpy(&hullStatus, &packet.m_Wire.hullStatus, sizeof(unsigned int));
    client->SendServerSetHullStatus(1, hullStatus);
    return true;
}

// ch2 0x5a FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY, sender 0x06d88af0, receiver caseD_5a
// at 0x06d829fa: the payload byte, zero-extended.
bool DeliverGFMissionVendorWhyEmpty(const CServerGFMissionVendorWhyEmptyPacket& packet,
                                    IClient* client, IChatClient*) {
    const PayloadServerByte& wire = packet.m_Wire;
    client->SendServerGFMissionVendorWhyEmpty(1, (unsigned int)wire.Field_0x00);
    return true;
}

// ===========================================================================
// The four container types of channel 2, closed by the serializer in
// Containers.{h,cpp}.
//
// 0x24 SETEQUIPMENT   sender 0x06d884a0  receiver caseD_24 @0x06d817be  SendServerSetEquipment (+0x060)
// 0x25 SETCARGO       sender 0x06d88530  receiver caseD_25 @0x06d8171f  SendServerSetCargo (+0x064)
// 0x3d REMOTEOBJECTCARGOUPDATE
//                     sender 0x06d8c040  receiver caseD_3d @0x06d82a14  SendServerRemoteObjectCargoUpdate (+0x154)
// 0x48 SETCOLLISIONGROUPS
//                     sender 0x06d88460  receiver caseD_48 @0x06d83012  SendServerSetCollisionGroups (+0x05c)
//
// The first three share one marshaller, FUN_06d8c750 (one 0x18 wire record per EquipDesc,
// pushed onto a handle that FUN_06d8fa90 hangs off the payload), and one demarshaller,
// FUN_06d95d20 + FUN_06d84d60. Registry sizes: SETEQUIPMENT and SETCARGO 0x24 (payload =
// the handle pointer), REMOTEOBJECTCARGOUPDATE 0x2c (handle + byte +0x04 + dword +0x08),
// SETCOLLISIONGROUPS 0x2c (payload 0x0c = the list header itself).
//
// FUN_06d8c750's third argument is the only difference: SETEQUIPMENT and SETCARGO pass 1
// and ship the whole vector; REMOTEOBJECTCARGOUPDATE passes 0, which drops every element
// whose m_Equipped byte is set. So "cargo" is a matter of which vector the caller hands over,
// except for 0x3d.
// ===========================================================================

// --- the shared equipment marshaller (retail FUN_06d8c750 + FUN_06d8fa90) ---
// The stack handle has a destructor in retail (FUN_06d91340), run on the way out and from
// the unwind funclets on a throw.
bool MarshalEquipVectorCommon(CRPCEquipListPacket& packet, unsigned int vectorArg,
                              bool all) {
    const EquipDescVector* source = reinterpret_cast<const EquipDescVector*>(vectorArg);
    RPCEquipWireHandle handle;
    RPCEquipHandleFromVector(&handle, source, all);
    packet.AssignEquipHandle(&handle);
    return true;
}

// --- the shared equipment demarshaller (retail FUN_06d95d20 + FUN_06d84d60) ---
//
// The wire handle and the rebuilt vector live across the IClient call and are torn down
// after it, the handle first, on the normal path and on a throw alike; hence vector declared
// first, handle second. The rebuilt EquipDescs hold interned StringAlloc hardpoints, so
// nothing in the vector points into the handle.

struct EquipVectorScope {
    EquipDescVector vector;         // ctor zeroes the four dwords (Common 0x06266310)
    RPCEquipWireHandle handle;     // ~RPCEquipWireHandle = FUN_06d91340

    explicit EquipVectorScope(const CRPCEquipListPacket& packet) {
        packet.ExtractEquipHandle(&handle);
        RPCEquipVectorFromHandle(&vector, &handle);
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
    client->SendServerSetEquipment(1, scope.vector);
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
    client->SendServerSetCargo(1, scope.vector);
    return true;
}

// ch2 0x3d REMOTEOBJECTCARGOUPDATE. Sender 0x06d8c040, four arguments:
//   args[0] a pointer to the session id (the by-reference family);
//   args[1] -> payload+0x08;
//   args[2] the std::vector<EquipDesc>, filtered to the unequipped items;
//   args[3] -> payload+0x04 as a single byte.
bool MarshalRemoteObjectCargoUpdate(CServerRemoteObjectCargoUpdatePacket& packet,
                                    const unsigned int* args, unsigned int argCount) {
    packet.m_Flag = (unsigned char)(args[3] & 0xff);
    packet.m_ObjectID = args[1];
    // all is false only here: keeps the items whose m_Equipped byte is clear.
    return MarshalEquipVectorCommon(packet, args[2], false);
}

bool DeliverRemoteObjectCargoUpdate(const CServerRemoteObjectCargoUpdatePacket& packet,
                                    IClient* client, IChatClient*) {
    EquipVectorScope scope(packet);
    unsigned int one = 1;
    client->SendServerRemoteObjectCargoUpdate(one, packet.m_ObjectID, scope.vector, packet.m_Flag);
    return true;
}

// ch2 0x48 SETCOLLISIONGROUPS. Sender 0x06d88460; receiver caseD_48 passes packet+0x20
// (FUN_06d8f7d0) to SendServerSetCollisionGroups: in retail the payload is the list itself.
//
// The caller's list is Server.dll's std::list<CollisionGroupDesc>
// (&PlayerData::m_CollisionGroups, 06d4f400). As with ch3 0x36 REQCOLLISIONGROUPS
// (PayloadChannel3.cpp), the caller's iterators fill the packet list and the packet list is
// rebuilt into a real std::list for the IClient call.
bool MarshalSetCollisionGroups(CServerSetCollisionGroupsPacket& packet,
                               const unsigned int* args, unsigned int argCount) {
    const std::list<CollisionGroupDesc>& source =
        *reinterpret_cast<const std::list<CollisionGroupDesc>*>(args[1]);
    // Walks the caller's nodes into the list the packet constructor built.
    packet.AssignGroups(source);                                       // FUN_06d8f710
    return true;
}

bool DeliverSetCollisionGroups(const CServerSetCollisionGroupsPacket& packet,
                               IClient* client, IChatClient*) {
    // Rebuilt into a real std::list first (retail's inline copy at 06d8505c), as
    // DeliverReqCollisionGroups does.
    std::list<CollisionGroupDesc> groups;
    RPCCollisionGroupListFromWire(groups, &packet.m_Wire);
    client->SendServerSetCollisionGroups(1, groups);
    return true;
}

// ===========================================================================
// ch2 0x01 FLPACKET_SERVER_CONNECTRESPONSE. Retail's sender lives inside the pump
// FUN_06d8efc0, not in an IClient slot, and the payload is a literal.
// ===========================================================================
bool MarshalConnectResponse(CServerConnectResponsePacket& packet,
                            const unsigned int*, unsigned int) {
    PayloadServerConnectResponse wire;
    wire.clientID = 1;
    return RPCPayloadWrite(packet.m_Wire, wire);
}

bool DeliverConnectResponse(const CServerConnectResponsePacket& packet,
                            IClient* client, IChatClient*) {
    const PayloadServerConnectResponse& wire = packet.m_Wire;
    // The one channel-2 case with no leading 1 -- retail pushes the payload dword alone.
    client->OnConnect(wire.clientID);
    return true;
}

// ===========================================================================
// ch2 0x08 FLPACKET_SERVER_CHARSELECTVERIFIED.
// ===========================================================================
bool MarshalCharSelectVerified(CServerCharSelectVerifiedPacket& packet,
                               const unsigned int* args, unsigned int argCount) {
    // payload+0x04 is left alone, as retail leaves it.
    const unsigned int* source = reinterpret_cast<const unsigned int*>(args[1]);
    PayloadServerCharSelectVerified* wire = &packet.m_Wire;
    wire->vibeHandle = source[0];
    wire->serverTimeLo = source[2];
    wire->serverTimeHi = source[3];
    return true;
}

bool DeliverCharSelectVerified(const CServerCharSelectVerifiedPacket& packet,
                               IClient* client, IChatClient*) {
    const PayloadServerCharSelectVerified& wire = packet.m_Wire;
    // The hole at +0x04 is zeroed (see PayloadServerCharSelectVerified).
    ServerCharSelectVerifiedInfo info;
    info.vibeHandle = (int)wire.vibeHandle;
    info.Unused_0x04 = 0;
    unsigned char* const timeBytes = reinterpret_cast<unsigned char*>(&info.serverTime);
    std::memcpy(timeBytes, &wire.serverTimeLo, sizeof(unsigned int));
    std::memcpy(timeBytes + sizeof(unsigned int), &wire.serverTimeHi, sizeof(unsigned int));
    client->SendServerCharSelectVerified(1, info);
    return true;
}

// ===========================================================================
// ch2 0x22 FLPACKET_SERVER_SYSTEM_SWITCH_IN. Delivered out of a file-static block,
// .data:0x06dbb91c, not re-entrant in retail either.
// ===========================================================================
PayloadServerSystemSwitchIn g_SystemSwitchInStatic;

bool MarshalSystemSwitchIn(CServerSystemSwitchInPacket& packet,
                           const unsigned int* args, unsigned int argCount) {
    const PayloadServerSystemSwitchIn* source =
        reinterpret_cast<const PayloadServerSystemSwitchIn*>(args[1]);
    return RPCPayloadWrite(packet.m_Wire, *source);
}

bool DeliverSystemSwitchIn(const CServerSystemSwitchInPacket& packet,
                           IClient* client, IChatClient*) {
    RPCPayloadWrite(g_SystemSwitchInStatic, packet.m_Wire);
    client->SendServerSystemSwitchIn(1, g_SystemSwitchInStatic);
    return true;
}

// ===========================================================================
// ch2 0x2a FLPACKET_SERVER_ADJUSTATTITUDE.
// ===========================================================================
bool MarshalAdjustAttitude(CServerAdjustAttitudePacket& packet,
                           const unsigned int* args, unsigned int argCount) {
    // Retail (06d88f70) moves the float through FLD/FSTP (06d88f96, 06d88fa1).
    const PayloadServerAdjustAttitude* source =
        reinterpret_cast<const PayloadServerAdjustAttitude*>(args[1]);
    PayloadServerAdjustAttitude* wire = &packet.m_Wire;
    wire->vibeHandle = source->vibeHandle;
    wire->attitude = source->attitude;
    return true;
}

bool DeliverAdjustAttitude(const CServerAdjustAttitudePacket& packet,
                           IClient* client, IChatClient*) {
    // A byte copy: the float is not moved through the FPU.
    PayloadServerAdjustAttitude local;
    RPCPayloadWrite(local, packet.m_Wire);
    client->SendServerAdjustAttitude(1, local);
    return true;
}

// ===========================================================================
// ch2 0x53 FLPACKET_SERVER_FORMATION_UPDATE.
// ===========================================================================
bool MarshalFormationUpdate(CServerFormationUpdatePacket& packet,
                            const unsigned int* args, unsigned int argCount) {
    // The vector is copied with integer moves -- a bit copy.
    PayloadServerFormationUpdate* wire = &packet.m_Wire;
    wire->leaderID = args[1];
    ::memcpy(&wire->offset, reinterpret_cast<const void*>(args[2]), sizeof(Vector));
    return true;
}

bool DeliverFormationUpdate(const CServerFormationUpdatePacket& packet,
                            IClient* client, IChatClient*) {
    const PayloadServerFormationUpdate& wire = packet.m_Wire;
    Vector local = wire.offset;
    client->SendServerFormationUpdate(1, wire.leaderID, local);
    return true;
}

// ===========================================================================
// ch2 0x57 FLPACKET_SERVER_SET_MUSIC.
// ===========================================================================
bool MarshalSetMusic(CServerSetMusicPacket& packet, const unsigned int* args,
                     unsigned int argCount) {
    // fade arrives as its argument slot's bits and travels as such (retail FLD/FSTP would
    // quiet an sNaN).
    PayloadServerSetMusic* wire = &packet.m_Wire;
    wire->spaceMusic = args[1];
    wire->dangerMusic = args[2];
    wire->battleMusic = args[3];
    wire->overrideMusic = args[4];
    wire->noLoop = (unsigned char)(args[5] & 0xff);
    ::memcpy(&wire->fade, &args[6], sizeof(float));
    return true;
}

bool DeliverSetMusic(const CServerSetMusicPacket& packet, IClient* client,
                     IChatClient*) {
    const PayloadServerSetMusic& wire = packet.m_Wire;
    // The byte is pushed zero-extended; the sender only ever stores 0/1 there.
    client->SendServerSetMusic(1, wire.spaceMusic, wire.dangerMusic, wire.battleMusic, wire.overrideMusic,
                               wire.noLoop != 0, wire.fade);
    return true;
}

// ===========================================================================
// ch2 0x52 FLPACKET_SERVER_PLAYERLIST -- three senders, three slots, one dword of
// discriminator at payload+0x00.
//
// Senders and their kind: 0x06d8c5b0 (IClient+0x1c0) kind 0, 0x06d8c500 (+0x1b8) kind 1,
// 0x06d8c560 (+0x1bc) kind 2. All three call the setter FUN_06d99950(packet, Name, Value),
// which frees the previous wide string, _wcsdup's the new one into payload+0x04 and stores
// Value at payload+0x08. Receiver at .text:0x06d83102.
// ===========================================================================

// FUN_06d99950's copy half: null test, then _wcsdup, result stored untested. The packet's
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
    wire.kind = args[0];
    wire.name = nullptr;
    wire.playerID = 0;
    wire.alreadyPresent = 0;
    wire.Pad_0x0d[0] = 0;
    wire.Pad_0x0d[1] = 0;
    wire.Pad_0x0d[2] = 0;

    if (wire.kind == PLAYER_LIST_KIND_ENTRY) {
        wire.name = RPCDupWide(reinterpret_cast<const wchar_t*>(args[1]));
        wire.playerID = args[2];
        wire.alreadyPresent = (unsigned char)(args[3] & 0xff);
    } else if (wire.kind == PLAYER_LIST_KIND_DROP) {
        // Retail pushes the zero left in EAX by the allocation's success test as the
        // string, so kind 2 never carries a name; its one argument is the value.
        wire.playerID = args[1];
    }

    return RPCPayloadWrite(packet.m_Wire, wire);
}

bool DeliverPlayerList(const CServerPlayerListPacket& packet, IClient* client,
                       IChatClient*) {
    const PayloadServerPlayerList& wire = packet.m_Wire;
    if (wire.kind == PLAYER_LIST_KIND_CLEAR) {
        client->SendServerPlayerListClear(1);
        return true;
    }
    if (wire.kind == PLAYER_LIST_KIND_ENTRY) {
        client->SendServerPlayerListAdd(1, wire.name, wire.playerID, wire.alreadyPresent != 0);
        return true;
    }
    if (wire.kind == PLAYER_LIST_KIND_DROP) {
        client->SendServerPlayerListRemove(1, wire.playerID);
        return true;
    }
    // Any other kind (the constructor's 3 included) falls to caseD_9: discarded, no call.
    return false;
}
}  // namespace

// ===========================================================================
// ch2 0x54 FLPACKET_SERVER_MISCOBJUPDATE -- eight senders, eight slots, a two-byte
// bitmask at payload+0x00. See the flag/setter table in Payloads.h.
// ===========================================================================

// FUN_06d98b20: basic_string<unsigned short>::assign(source, 0, npos) into packet+0x40.
// The string is wide: the MSVCP60 imports are the basic_string<G> instantiation.
void PayloadServerMiscObjUpdate::SetText(const std::wstring& source) {
    m_Flags = (unsigned short)(m_Flags | MISC_OBJ_UPDATE_FLAG_TEXT);
    m_Text.assign(source, 0, std::wstring::npos);
}

// FUN_06d98cf0, called once per element; an empty vector leaves the flag clear and the
// receiver never calls slot 120.
void PayloadServerMiscObjUpdate::AddID(unsigned int value) {
    m_Flags = (unsigned short)(m_Flags | MISC_OBJ_UPDATE_FLAG_IDS);
    m_IDs.push_back(value);
    // Every push_back stores the low byte of the new size at packet+0x68, the wire count.
    m_IDCount = (unsigned char)(m_IDs.size() & 0xff);
}

// Helpers local to this file.
namespace
{
    // args[0] is the sender variant; args[1..] are that slot's arguments minus the session id.
    bool MarshalMiscObjUpdate(CServerMiscObjUpdatePacket& packet,
                              const unsigned int* args, unsigned int argCount) {
        // No re-initialisation: the factory already ran the ctor (0x06d9edc0).
        PayloadServerMiscObjUpdate* wire = &packet.m_Wire;

        switch (args[0]) {
        case MISC_OBJ_UPDATE_VARIANT_OBJECT_GROUP:   // 0x06d8c1f0: FUN_06d98ac0 + FUN_06d98af0
            wire->m_Flags = (unsigned short)(wire->m_Flags | MISC_OBJ_UPDATE_FLAG_OBJECT_ID);
            wire->m_ObjectID = args[1];
            wire->m_Flags = (unsigned short)(wire->m_Flags | MISC_OBJ_UPDATE_FLAG_GROUP_ID);
            wire->m_GroupID = args[2];
            return true;

        case MISC_OBJ_UPDATE_VARIANT_MISSION:   // 0x06d8c290: FUN_06d98b00, the only pair setter
            wire->m_Flags = (unsigned short)(wire->m_Flags | MISC_OBJ_UPDATE_FLAG_MISSION);
            wire->m_MissionID = args[1];
            wire->m_MissionSetBy = args[2];
            return true;

        case MISC_OBJ_UPDATE_VARIANT_MOTD: { // 0x06d8c430: FUN_06d98b20
            // The wide string's address (Server's PlayerDB::SetMOTD, 0x746e0), read untested.
            const std::wstring* source = reinterpret_cast<const std::wstring*>(args[1]);
            wire->SetText(*source);
            return true;
        }

        case MISC_OBJ_UPDATE_VARIANT_AFFILIATION:   // 0x06d8c240: FUN_06d98ac0 + FUN_06d98ae0
            wire->m_Flags = (unsigned short)(wire->m_Flags | MISC_OBJ_UPDATE_FLAG_OBJECT_ID);
            wire->m_ObjectID = args[1];
            wire->m_Flags = (unsigned short)(wire->m_Flags | MISC_OBJ_UPDATE_FLAG_AFFILIATION);
            wire->m_Affiliation = args[2];
            return true;

        case MISC_OBJ_UPDATE_VARIANT_RANK:   // 0x06d8c2e0: FUN_06d98ad0 + FUN_06d98ce0 (word)
            wire->m_Flags = (unsigned short)(wire->m_Flags | MISC_OBJ_UPDATE_FLAG_PLAYER_ID);
            wire->m_PlayerID = args[1];
            wire->m_Flags = (unsigned short)(wire->m_Flags | MISC_OBJ_UPDATE_FLAG_RANK);
            wire->m_Rank = (unsigned short)(args[2] & 0xffff);
            return true;

        case MISC_OBJ_UPDATE_VARIANT_PLAYER_GROUP:   // 0x06d8c390: FUN_06d98ad0 + FUN_06d98af0
            wire->m_Flags = (unsigned short)(wire->m_Flags | MISC_OBJ_UPDATE_FLAG_PLAYER_ID);
            wire->m_PlayerID = args[1];
            wire->m_Flags = (unsigned short)(wire->m_Flags | MISC_OBJ_UPDATE_FLAG_GROUP_ID);
            wire->m_GroupID = args[2];
            return true;

        case MISC_OBJ_UPDATE_VARIANT_SYSTEM:   // 0x06d8c3e0: FUN_06d98ad0 + FUN_06d98cd0
            wire->m_Flags = (unsigned short)(wire->m_Flags | MISC_OBJ_UPDATE_FLAG_PLAYER_ID);
            wire->m_PlayerID = args[1];
            wire->m_Flags = (unsigned short)(wire->m_Flags | MISC_OBJ_UPDATE_FLAG_SYSTEM_ID);
            wire->m_SystemID = args[2];
            return true;

        case MISC_OBJ_UPDATE_VARIANT_FORMATION: { // 0x06d8c330: FUN_06d98cf0 per element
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
        const PayloadServerMiscObjUpdate* wire = &packet.m_Wire;
        bool delivered = false;

        if ((wire->m_Flags & MISC_OBJ_UPDATE_FLAG_AFFILIATION) != 0) {
            client->SendServerMiscObjUpdateAffiliation(1, wire->m_ObjectID, wire->m_Affiliation);
            delivered = true;
        }
        if ((wire->m_Flags & MISC_OBJ_UPDATE_FLAG_GROUP_ID) != 0) {
            if ((wire->m_Flags & MISC_OBJ_UPDATE_FLAG_PLAYER_ID) != 0) {
                client->SendServerMiscObjUpdatePlayerGroup(1, wire->m_PlayerID, wire->m_GroupID);
            } else {
                client->SendServerMiscObjUpdateObjectGroup(1, wire->m_ObjectID, wire->m_GroupID);
            }
            delivered = true;
        }
        if ((wire->m_Flags & MISC_OBJ_UPDATE_FLAG_MISSION) != 0) {
            client->SendServerMiscObjUpdateMission(1, wire->m_MissionID, wire->m_MissionSetBy);
            delivered = true;
        }
        if ((wire->m_Flags & MISC_OBJ_UPDATE_FLAG_TEXT) != 0) {
            // The string inside the packet is passed by address, not copied out.
            client->SendServerMiscObjUpdateMotd(1, wire->m_Text);
            delivered = true;
        }
        if ((wire->m_Flags & MISC_OBJ_UPDATE_FLAG_RANK) != 0) {
            // Zero-extended.
            client->SendServerMiscObjUpdateRank(1, wire->m_PlayerID, (int)wire->m_Rank);
            delivered = true;
        }
        if ((wire->m_Flags & MISC_OBJ_UPDATE_FLAG_SYSTEM_ID) != 0) {
            client->SendServerMiscObjUpdateSystem(1, wire->m_PlayerID, wire->m_SystemID);
            delivered = true;
        }
        if ((wire->m_Flags & MISC_OBJ_UPDATE_FLAG_IDS) != 0) {
            // Passed by address (packet+0x58).
            client->SendServerMiscObjUpdateFormation(1, wire->m_IDs);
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
    // Sender 0x06d88c10 (IClient+0x0fc), receiver caseD_5 at 0x06d81ed4. The 1 travels by value
    // on both sides.
    //
    // IServerImpl::HandleDamageObject (0x06d84c60, the other caller of FUN_06d90290) is not on
    // the HandlePacket path: caseD_5 inlines the same logic.
    // ===========================================================================
    bool MarshalDamageObject(CDAPDamageSpaceObj& packet,
                             const unsigned int* args, unsigned int argCount) {
        // The third argument is Common's DamageList, as both Server.dll senders push it.
        const DamageList* source = reinterpret_cast<const DamageList*>(args[2]);
        PayloadServerDamageObject* wire = &packet.m_Wire;
        wire->objectID = args[1];
        // FUN_06d90290: list plus the four tail fields, i.e. DamageList::operator=.
        wire->damage = *source;
        return true;
    }

    bool DeliverDamageObject(const CDAPDamageSpaceObj& packet, IClient* client,
                             IChatClient*) {
        const PayloadServerDamageObject* wire = &packet.m_Wire;
        // Retail builds the destination DamageList on its own stack and tears it down after
        // the call.
        DamageList local;
        local = wire->damage;                             // FUN_06d90290(packet, &local)
        client->SendServerDamageObject(1, wire->objectID, local);
        return true;
    }
} // namespace

// IServerImpl::HandleDamageObject (0x06d84c60), the exported member IServerImpl.cpp forwards
// to. Same body as caseD_5 except the slot's first argument is the third parameter instead
// of the literal 1, and a null packet returns false.
__declspec(dllexport) bool RPCHandleDamageObject(const CDAPacket* packet, IClient* client, unsigned int clientID) {
    if (packet == nullptr) {
        return false;
    }
    const PayloadServerDamageObject* wire =
        &static_cast<const CDAPDamageSpaceObj*>(packet)->m_Wire;
    DamageList local;
    local = wire->damage;
    client->SendServerDamageObject(clientID, wire->objectID, local);
    return true;
}

// ===========================================================================
// ch2 0x28 FLPACKET_SERVER_CREATELOOT
// Sender 0x06d8aae0 (IClient+0x0c0), receiver caseD_28 at 0x06d811c8. The literal 1
// travels by value on both sides.
// ===========================================================================
// The argument is Server.dll's ServerCreateLootRequest with its array of ServerLootDesc
// (CreateInfo.h). Floats move as bits: both directions use plain dword MOVs.
static_assert(sizeof(ServerLootDesc) == 0x48, "CREATELOOT record is 0x48 (the array stride)");
static_assert(offsetof(ServerLootDesc, m_Orientation) == 0x28, "CREATELOOT record +0x28");
static_assert(offsetof(ServerLootDesc, m_Velocity) == 0x38, "CREATELOOT record +0x38");
static_assert(offsetof(ServerLootDesc, Field_0x44) == 0x44, "CREATELOOT record +0x44");

// Helpers local to this file.
namespace
{
    bool MarshalCreateLoot(CServerCreateLootPacket& packet, const unsigned int* args,
                           unsigned int argCount) {
        const ServerCreateLootRequest* source =
            reinterpret_cast<const ServerCreateLootRequest*>(args[1]);
        PayloadServerCreateLoot* wire = &packet.m_Wire;
        packet.InitLootList();                                                // the packet ctor's dummy
        wire->ownerID = source->ownerID;
        wire->kind = (unsigned char)(source->kind & 0xff);

        const unsigned int count = source->count;                             // a byte, +0x10
        if (count == 0) {
            return true;
        }
        // The array at src+0x0c is walked untested.
        for (unsigned int i = 0; i < count; ++i) {
            const ServerLootDesc& in = source->items[i];
            // Retail zeroes the temporary once and seeds wire+0x34 with 1.0f; every field is
            // overwritten on each iteration, so the seed never ships.
            RPCLootWireRecord out;
            out.lootID = in.m_LootID;                                        // record +0x00
            out.contentsNickname = in.m_ContentsNickname;                              // record +0x04
            out.contentsHitPtsBits = BitCast<unsigned int>(in.m_ContentsHitPts);               // record +0x08
            out.units = (unsigned short)(in.m_Units & 0xffff);             // record +0x0c, a word
            out.containerNickname = in.m_ContainerNickname;                             // record +0x10
            out.hitPtsBits = BitCast<unsigned int>(in.m_HitPts);                       // record +0x14
            out.nameOverride = in.m_NameOverride;                                  // record +0x18
            out.posXBits = BitCast<unsigned int>(in.m_Position.x);                   // record +0x1c
            out.posYBits = BitCast<unsigned int>(in.m_Position.y);                   // record +0x20
            out.posZBits = BitCast<unsigned int>(in.m_Position.z);                   // record +0x24
            out.velXBits = BitCast<unsigned int>(in.m_Velocity.x);                   // record +0x38
            out.velYBits = BitCast<unsigned int>(in.m_Velocity.y);                   // record +0x3c
            out.velZBits = BitCast<unsigned int>(in.m_Velocity.z);                   // record +0x40
            out.orientWBits = BitCast<unsigned int>(in.m_Orientation.w);                // record +0x28
            out.orientYBits = BitCast<unsigned int>(in.m_Orientation.y);   // record +0x30 -- the transposed pair, see the header
            out.orientXBits = BitCast<unsigned int>(in.m_Orientation.x);   // record +0x2c
            out.orientZBits = BitCast<unsigned int>(in.m_Orientation.z);                // record +0x34
            out.markedBy = in.m_MarkedBy;                                     // record +0x46
            out.temporary = in.m_Temporary;                                    // record +0x45
            packet.PushBackLoot(out);                                         // FUN_06d93160
        }
        return true;
    }

    bool DeliverCreateLoot(const CServerCreateLootPacket& packet, IClient* client,
                           IChatClient*) {
        const PayloadServerCreateLoot* wire = &packet.m_Wire;
        // FUN_06d931b0: the list header's address, used untested.
        const RPCLootWireList* list = &packet.m_Wire.items;
        if (list->size == 0) {
            // An empty list drops the packet; the slot is never called.
            return true;
        }
        // Retail quirk: only the low byte of the list size is kept, as array length and as the
        // count handed on, yet the whole list is walked into the array with a byte index. A list
        // of 256 or more allocates short and writes past the end; reproduced.
        const unsigned int count = list->size & 0xff;
        // The array new-expression's null test only skips the element constructors; the loop
        // below writes through the pointer anyway.
        ServerLootDesc* items = static_cast<ServerLootDesc*>(
            ::operator new(sizeof(ServerLootDesc) * count, std::nothrow));
        if (items != nullptr) {
            // FUN_06d840d0 per element: zero, then +0x44 = 1, +0x45 = +0x46 = 0.
            for (unsigned int i = 0; i < count; ++i) {
                unsigned char* raw = reinterpret_cast<unsigned char*>(&items[i]);
                for (unsigned int b = 0; b < (unsigned int)sizeof(ServerLootDesc); ++b) {
                    raw[b] = 0;
                }
                items[i].Field_0x44 = 1;
                items[i].m_Temporary = 0;
                items[i].m_MarkedBy = 0;
            }
        }
        unsigned char index = 0;
        for (const RPCLootWireNode* node = list->head->next; node != list->head;
             node = node->next, ++index) {
            const RPCLootWireRecord& in = node->value;
            ServerLootDesc& out = items[index];
            out.m_LootID = in.lootID;                                        // record +0x00
            out.m_ContentsNickname = in.contentsNickname;                              // record +0x04
            RPCSetFloatBits(out.m_ContentsHitPts, in.contentsHitPtsBits);             // record +0x08
            // Retail writes the word only; the element's upper half is the ctor's zero.
            out.m_Units = (unsigned int)in.units;                           // record +0x0c
            out.m_ContainerNickname = in.containerNickname;                             // record +0x10
            RPCSetFloatBits(out.m_HitPts, in.hitPtsBits);                     // record +0x14
            out.m_NameOverride = in.nameOverride;                                  // record +0x18
            RPCSetFloatBits(out.m_Position.x, in.posXBits);                 // record +0x1c
            RPCSetFloatBits(out.m_Position.y, in.posYBits);                 // record +0x20
            RPCSetFloatBits(out.m_Position.z, in.posZBits);                 // record +0x24
            RPCSetFloatBits(out.m_Velocity.x, in.velXBits);                 // record +0x38
            RPCSetFloatBits(out.m_Velocity.y, in.velYBits);                 // record +0x3c
            RPCSetFloatBits(out.m_Velocity.z, in.velZBits);                 // record +0x40
            RPCSetFloatBits(out.m_Orientation.w, in.orientWBits);              // record +0x28
            RPCSetFloatBits(out.m_Orientation.x, in.orientYBits);   // record +0x2c -- the transposed pair
            RPCSetFloatBits(out.m_Orientation.y, in.orientXBits);   // record +0x30
            RPCSetFloatBits(out.m_Orientation.z, in.orientZBits);              // record +0x34
            out.m_MarkedBy = in.markedBy;                                     // record +0x46
            out.m_Temporary = in.temporary;                                    // record +0x45
        }

        ServerCreateLootRequest info;
        info.ownerID = wire->ownerID;
        info.kind = wire->kind;                // zero-extended to a dword
        info.markedBy = 0;
        info.temporary = 0;
        info.Pad0a[0] = 0;
        info.Pad0a[1] = 0;
        info.items = items;
        info.count = (unsigned char)count;
        info.Pad11[0] = 0;
        info.Pad11[1] = 0;
        info.Pad11[2] = 0;
        client->SendServerCreateLoot(1, info);
        ::operator delete(items);
        return true;
    }

    // ===========================================================================
    // ch2 0x2d FLPACKET_SERVER_CREATECOUNTER
    // Sender 0x06d8a270 (IClient+0x0cc), receiver caseD_2d at 0x06d81ce9. Eighteen fields,
    // permuted; the receiver is the strict inverse. The literal 1 is by reference.
    // ===========================================================================
    bool MarshalCreateCounter(CServerCreateCounterPacket& packet,
                              const unsigned int* args, unsigned int argCount) {
        // Server.dll's ServerCreateProjectileInfo, the record CREATEMINE sends too.
        const ServerCreateProjectileInfo* source =
            reinterpret_cast<const ServerCreateProjectileInfo*>(args[1]);
        PayloadServerCreateCounter wire;
        wire.archetypeNickname = source->archetypeNickname;                      // arg +0x04
        wire.objID = source->objID;                                  // arg +0x00
        wire.ownerPlayer = source->ownerPlayer;                             // arg +0x44
        wire.ownerID = source->ownerID;                                // arg +0x08
        wire.subObjID = source->subObjID;                               // arg +0x0c, a word
        wire.Pad_0x12 = 0;
        wire.orientWBits = BitCast<unsigned int>(source->orientation.w);         // arg +0x1c
        wire.orientXBits = BitCast<unsigned int>(source->orientation.x);         // arg +0x20
        wire.orientYBits = BitCast<unsigned int>(source->orientation.y);         // arg +0x24
        wire.orientZBits = BitCast<unsigned int>(source->orientation.z);         // arg +0x28
        wire.posXBits = BitCast<unsigned int>(source->position.x);            // arg +0x10
        wire.posYBits = BitCast<unsigned int>(source->position.y);            // arg +0x14
        wire.posZBits = BitCast<unsigned int>(source->position.z);            // arg +0x18
        wire.velXBits = BitCast<unsigned int>(source->velocity.x);            // arg +0x2c
        wire.velYBits = BitCast<unsigned int>(source->velocity.y);            // arg +0x30
        wire.velZBits = BitCast<unsigned int>(source->velocity.z);            // arg +0x34
        wire.angVelXBits = BitCast<unsigned int>(source->angularVelocity.x);          // arg +0x38
        wire.angVelYBits = BitCast<unsigned int>(source->angularVelocity.y);          // arg +0x3c
        wire.angVelZBits = BitCast<unsigned int>(source->angularVelocity.z);          // arg +0x40
        return RPCPayloadWrite(packet.m_Wire, wire);
    }

    bool DeliverCreateCounter(const CServerCreateCounterPacket& packet,
                              IClient* client, IChatClient*) {
        const PayloadServerCreateCounter& wire = packet.m_Wire;
        ServerCreateProjectileInfo info;
        info.objID = wire.objID;
        info.archetypeNickname = wire.archetypeNickname;
        info.ownerID = wire.ownerID;
        info.subObjID = wire.subObjID;
        info.Pad0e = 0;
        RPCSetFloatBits(info.position.x, wire.posXBits);
        RPCSetFloatBits(info.position.y, wire.posYBits);
        RPCSetFloatBits(info.position.z, wire.posZBits);
        RPCSetFloatBits(info.orientation.w, wire.orientWBits);
        RPCSetFloatBits(info.orientation.x, wire.orientXBits);
        RPCSetFloatBits(info.orientation.y, wire.orientYBits);
        RPCSetFloatBits(info.orientation.z, wire.orientZBits);
        RPCSetFloatBits(info.velocity.x, wire.velXBits);
        RPCSetFloatBits(info.velocity.y, wire.velYBits);
        RPCSetFloatBits(info.velocity.z, wire.velZBits);
        RPCSetFloatBits(info.angularVelocity.x, wire.angVelXBits);
        RPCSetFloatBits(info.angularVelocity.y, wire.angVelYBits);
        RPCSetFloatBits(info.angularVelocity.z, wire.angVelZBits);
        info.ownerPlayer = wire.ownerPlayer;
        unsigned int one = 1;
        client->SendServerCreateCounter(one, info);
        return true;
    }

    // ===========================================================================
    // ch2 0x37 FLPACKET_SERVER_CREATEGUIDED
    // Sender 0x06d8a730 (IClient+0x0c8), receiver caseD_37 at 0x06d81da6. Fourteen fields,
    // rotated; the receiver is the strict inverse. The literal 1 is by reference.
    // ===========================================================================
    bool MarshalCreateGuided(CServerCreateGuidedPacket& packet,
                             const unsigned int* args, unsigned int argCount) {
        const ServerCreateGuidedInfo* source =
            reinterpret_cast<const ServerCreateGuidedInfo*>(args[1]);
        // The first eight dwords (ObjId, Position, Orientation) are copied as plain dwords.
        const unsigned int* head = reinterpret_cast<const unsigned int*>(source);
        PayloadServerCreateGuided wire;
        wire.ownerPlayer = source->ownerPlayer;
        wire.archetypeNickname = source->archetypeNickname;
        wire.ownerID = source->ownerID;
        wire.subObjID = source->subObjID;               // a word
        wire.Pad_0x0e = 0;
        wire.targetID = source->targetID;
        wire.targetSubObjID = source->targetSubObjID;         // a word
        wire.Pad_0x16 = 0;
        wire.objID = head[0];                        // ObjId
        wire.posXBits = head[1];                        // Position
        wire.posYBits = head[2];
        wire.posZBits = head[3];
        wire.orientWBits = head[4];                        // Orientation
        wire.orientXBits = head[5];
        wire.orientYBits = head[6];
        wire.orientZBits = head[7];
        return RPCPayloadWrite(packet.m_Wire, wire);
    }

    bool DeliverCreateGuided(const CServerCreateGuidedPacket& packet, IClient* client,
                             IChatClient*) {
        const PayloadServerCreateGuided& wire = packet.m_Wire;
        // Deviation: retail never writes +0x26 / +0x36 of its stack local; the port zeroes them.
        ServerCreateGuidedInfo info;
        unsigned int* head = reinterpret_cast<unsigned int*>(&info);
        head[0] = wire.objID;                        // ObjId
        head[1] = wire.posXBits;                        // Position
        head[2] = wire.posYBits;
        head[3] = wire.posZBits;
        head[4] = wire.orientWBits;                        // Orientation
        head[5] = wire.orientXBits;
        head[6] = wire.orientYBits;
        head[7] = wire.orientZBits;
        info.targetID = wire.targetID;
        info.targetSubObjID = wire.targetSubObjID;
        info.Pad26 = 0;
        info.archetypeNickname = wire.archetypeNickname;
        info.ownerPlayer = wire.ownerPlayer;
        info.ownerID = wire.ownerID;
        info.subObjID = wire.subObjID;
        info.Pad36 = 0;
        unsigned int one = 1;
        client->SendServerCreateGuided(one, info);
        return true;
    }

    // ===========================================================================
    // ch2 0x32 FLPACKET_SERVER_REQUESTSPACESCRIPT
    // Sender 0x06d8aa40 (IClient+0x0f8), receiver caseD_32 at 0x06d81c7d. The literal 1 is
    // by value here.
    // ===========================================================================
    bool MarshalRequestSpaceScript(CServerRequestSpaceScriptPacket& packet,
                                   const unsigned int* args, unsigned int argCount) {
        const ServerRequestSpaceScriptInfo* source =
            reinterpret_cast<const ServerRequestSpaceScriptInfo*>(args[1]);
        PayloadServerRequestSpaceScript wire;
        wire.objectID = source->objectID;
        wire.posXBits = source->posXBits;
        wire.posYBits = source->posYBits;
        wire.posZBits = source->posZBits;
        // Only 1 and 2 are mapped; any other value keeps the constructor's seed (FUN_06d9db10
        // stores byte 1 at packet+0x34), so it ships 1.
        if (source->cameraMode == REQUEST_SPACE_SCRIPT_CAMERA_KEEP_TRANSFORM) {
            wire.cameraModeWire = 1;
        } else if (source->cameraMode == REQUEST_SPACE_SCRIPT_CAMERA_IDENTITY) {
            wire.cameraModeWire = 0;
        } else {
            wire.cameraModeWire = 1;
        }
        wire.Pad_0x15[0] = 0;
        wire.Pad_0x15[1] = 0;
        wire.Pad_0x15[2] = 0;

        // FUN_06d989b0: pointer at payload+0x18, count at payload+0x04. A zero-length name
        // ships nothing (the name is an inline array, so the null half of the guard never
        // fires).
        const unsigned int length = RPCStringLength(source->name);
        if (length == 0) {
            wire.nameSize = 0;
            wire.name = nullptr;
        } else {
            wire.name = static_cast<char*>(RPCCopyBlock(source->name, length + 1));
            wire.nameSize = length + 1;
        }
        return RPCPayloadWrite(packet.m_Wire, wire);
    }

    bool DeliverRequestSpaceScript(const CServerRequestSpaceScriptPacket& packet,
                                   IClient* client, IChatClient*) {
        const PayloadServerRequestSpaceScript& wire = packet.m_Wire;
        ServerRequestSpaceScriptInfo info;
        info.objectID = wire.objectID;
        info.posXBits = wire.posXBits;
        info.posYBits = wire.posYBits;
        info.posZBits = wire.posZBits;
        info.cameraMode = (wire.cameraModeWire == 0) ? REQUEST_SPACE_SCRIPT_CAMERA_IDENTITY : REQUEST_SPACE_SCRIPT_CAMERA_KEEP_TRANSFORM;
        // Retail copies up to and including the NUL with no bound, skipped on null. The rest of
        // the 0x104-byte field is stack garbage in retail; the port zeroes it.
        for (unsigned int i = 0; i < REQUEST_SPACE_SCRIPT_NAME_SIZE; ++i) {
            info.name[i] = '\0';
        }
        if (wire.name != nullptr) {
            char* dest = info.name;
            unsigned int i = 0;
            do {
                dest[i] = wire.name[i];
            } while (wire.name[i++] != '\0');
        }
        client->SendServerRequestSpaceScript(1, info);
        return true;
    }

    // ===========================================================================
    // ch2 0x4e FLPACKET_SERVER_SETDIRECTIVE
    // Sender 0x06d8a480 (IClient+0x190), receiver caseD_4e at 0x06d81c3b. The payload is the
    // argument struct: the receiver copies 0x94 bytes, the sender writes the same offsets one
    // at a time. The literal 1 is by reference.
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
        return RPCPayloadWrite(packet.m_Wire, wire);
    }

    bool DeliverSetDirective(const CServerSetDirectivePacket& packet, IClient* client,
                             IChatClient*) {
        const PayloadServerSetDirective& wire = packet.m_Wire;
        PayloadServerSetDirective info = wire;
        unsigned int one = 1;
        client->SendServerSetDirective(one, info);
        return true;
    }

    // ===========================================================================
    // The flattened-FmtStr family: ch2 0x29, 0x2b, 0x34, 0x35, 0x45.
    //
    // The COMMON.DLL entry points retail imports for this (flatten, unflatten, ~FmtStr,
    // Val::get_flattened_size) are declared in FmtStr.h; see the family section in
    // Payloads.h. RPCFlattenFmtStr / RPCUnflattenFmtStr live in Containers.cpp (ch1
    // POP_UP_DIALOG uses the same pair).
    // ===========================================================================

    // ===========================================================================
    // ch2 0x29 FLPACKET_SERVER_SETREPUTATION
    // Sender 0x06d88d70 (IClient+0x108), receiver caseD_29 at 0x06d813cf, which calls the same
    // slot on the real IClient, so the argument struct round-trips: +0x00 <-> payload+0x38,
    // +0x04 <-> payload+0x10, +0x08 <-> payload+0x3c, the relation array via the packet's list,
    // both FmtStrs and the wide name. The literal 1 is by value.
    //
    // Retail drops arg+0x0c (filled by Reputation::Vibe::Get, read by no sender field).
    // Reproduced.
    // ===========================================================================
    bool MarshalSetReputation(CServerSetReputationPacket& packet,
                              const unsigned int* args, unsigned int argCount) {
        const ServerSetReputationInfo* source =
            reinterpret_cast<const ServerSetReputationInfo*>(args[1]);
        // Retail stores field by field into the freshly built packet; everything else keeps the
        // constructor's seed (FUN_06d9d290): +0x14..+0x24 = 1, 2, 4, 8, 0x10, mask byte +0x34 =
        // 0, display name null, relation list dummy built. A whole-payload write would clobber
        // those and leak the dummy.
        PayloadServerSetReputation* wire = &packet.m_Wire;
        wire->vibeHandle = (unsigned int)source->vibeHandle;     // arg+0x00
        wire->affiliation = source->affiliation;                   // arg+0x08
        // Size (6 + the Val sizes), bare operator new, FmtStr::flatten.
        wire->nameABuffer = RPCFlattenFmtStr(source->nameA, wire->nameASize);
        wire->nameBBuffer = RPCFlattenFmtStr(source->nameB, wire->nameBSize);

        // Unbounded wcslen, then FUN_06d92710: an empty name ships no block. Retail quirk: the
        // block is operator new((len+1)*4) -- four bytes per wchar_t -- but only (len+1)*2 bytes
        // are copied. Reproduced.
        const wchar_t* nameSource = source->displayName;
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
            wire->displayName = nameBlock;
            wire->displayNameLength = total;
        }

        // Retail builds a stack list (16-bit index against the byte count at arg+0x14, array at
        // arg+0x10 read untested), then FUN_06d92760 copies it into the packet's list and frees
        // the stack list. The two hops collapse into one push_back per element; the packet ends
        // up the same (see the relation-list note in Containers.h).
        RPCRelationList* list = &wire->relations;
        const unsigned int count = source->relationCount;
        for (unsigned int i = 0; i < count; ++i) {
            // Reputation::Relation -> its wire view RPCRelation (same two dwords).
            RPCRelationListPushBack(list,
                reinterpret_cast<const RPCRelation&>(source->relations[i]));
        }
        wire->attitude = source->attitude;                       // arg+0x04
        return true;
    }

    bool DeliverSetReputation(const CServerSetReputationPacket& packet,
                              IClient* client, IChatClient*) {
        const PayloadServerSetReputation& wire = packet.m_Wire;

        ServerSetReputationInfo info;
        info.vibeHandle = (int)wire.vibeHandle;
        info.attitude = wire.attitude;
        info.affiliation = wire.affiliation;
        info.rank = 0;                                     // retail leaves it as garbage
        info.relations = nullptr;
        info.relationCount = 0;
        info.Pad_0x15[0] = 0;
        info.Pad_0x15[1] = 0;
        info.Pad_0x15[2] = 0;
        for (unsigned int i = 0; i < 24; ++i) {
            info.displayName[i] = L'\0';                         // retail writes only [0]
        }

        RPCUnflattenFmtStr(info.nameA, wire.nameABuffer, wire.nameASize);
        RPCUnflattenFmtStr(info.nameB, wire.nameBBuffer, wire.nameBSize);

        // Unbounded wcscpy, as retail's.
        if (wire.displayName != nullptr) {
            wcscpy(info.displayName, wire.displayName);
        }

        const RPCRelationList* list = &packet.m_Wire.relations;   // payload+0x28
        // FUN_06d927e0 copies the packet's list into a stack list, skipping null values, so its
        // size counts only the non-null ones. The port reads the packet's list in place and
        // counts explicitly.
        unsigned int size = 0;
        for (const RPCRelationNode* node = list->m_Head->next; node != list->m_Head;
             node = node->next) {
            if (node->value != nullptr) {
                ++size;
            }
        }
        // The size is tested as a dword but ships as a byte count.
        info.relationCount = (unsigned char)(size & 0xff);
        RPCRelation* items = nullptr;
        if (size != 0) {
            // The walk covers the whole list with a 16-bit index, no bound against size.
            items = static_cast<RPCRelation*>(
                ::operator new(sizeof(RPCRelation) * size, std::nothrow));
            const RPCRelationNode* dummy = list->m_Head;
            unsigned short at = 0;
            for (const RPCRelationNode* node = dummy->next; node != dummy; node = node->next) {
                if (node->value != nullptr) {
                    items[at] = *node->value;
                    ++at;
                }
            }
            // The wire view back to Reputation::Relation (same two dwords).
            info.relations = reinterpret_cast< ::Reputation::Relation*>(items);
        }

        client->SendServerSetReputation(1, info);

        // Retail quirk: freed only when the byte count is non-zero, so a list of exactly 256*k
        // relations leaks the array. Count and pointer are read back from the local.
        if (info.relationCount > 0) {
            ::operator delete(info.relations);
        }
        return true;
    }

    // ===========================================================================
    // ch2 0x2b FLPACKET_SERVER_SETGROUPFEELINGS
    // Sender 0x06d8a5c0 (IClient+0x148), receiver caseD_2b at 0x06d815bb -> the same slot. No
    // FmtStr: the name is a narrow string written by FUN_06d91850 (operator new + strncpy,
    // count at packet+0x24) and read back by strncpy. The relation list is the same
    // std::list<Relation*> as 0x29.
    // ===========================================================================
    bool MarshalSetGroupFeelings(CServerSetGroupFeelingsPacket& packet,
                                 const unsigned int* args, unsigned int argCount) {
        const ServerSetGroupFeelingsInfo* source =
            reinterpret_cast<const ServerSetGroupFeelingsInfo*>(args[1]);
        // The constructor (FUN_06d9c540) zeroed the name pair and built the relation list's
        // dummy, so no whole-payload write (it would leak the dummy).
        PayloadServerSetGroupFeelings* wire = &packet.m_Wire;

        // Unbounded strlen+1 is both block size and count; no zero-length test, so an empty
        // name still ships one byte.
        unsigned int length = 0;
        while (source->name[length] != '\0') {
            ++length;
        }
        const unsigned int total = length + 1;
        char* block = static_cast<char*>(::operator new(total, std::nothrow));
        for (unsigned int i = 0; i < total; ++i) {
            block[i] = source->name[i];
        }
        wire->name = block;
        wire->nameSize = total;

        // As in SETREPUTATION, retail's stack list plus FUN_06d91ca0 copy collapse into one
        // push_back per element (Containers.h, relation list).
        RPCRelationList* list = &wire->relations;
        const unsigned int count = source->relationCount;
        for (unsigned int i = 0; i < count; ++i) {
            RPCRelationListPushBack(list,
                reinterpret_cast<const RPCRelation&>(source->relations[i]));
        }
        return true;
    }

    bool DeliverSetGroupFeelings(const CServerSetGroupFeelingsPacket& packet,
                                 IClient* client, IChatClient*) {
        const PayloadServerSetGroupFeelings& wire = packet.m_Wire;

        ServerSetGroupFeelingsInfo info;
        for (unsigned int i = 0; i < 0x10; ++i) {
            info.name[i] = '\0';
        }
        info.relations = nullptr;
        info.relationCount = 0;
        info.Pad_0x15[0] = 0;
        info.Pad_0x15[1] = 0;
        info.Pad_0x15[2] = 0;

        // No null test, no bound against the 0x10-byte field: retail trusts the sender's count.
        strncpy(info.name, wire.name, wire.nameSize);

        const RPCRelationList* list = &packet.m_Wire.relations;   // payload+0x08
        // FUN_06d91d20 copies the list skipping null values; the port counts explicitly.
        unsigned int size = 0;
        for (const RPCRelationNode* node = list->m_Head->next; node != list->m_Head;
             node = node->next) {
            if (node->value != nullptr) {
                ++size;
            }
        }
        info.relationCount = (unsigned char)(size & 0xff);
        RPCRelation* items = nullptr;
        if (size != 0) {                                         // tested as a dword
            // Whole list, 16-bit index, null values skipped, no bound against size.
            items = static_cast<RPCRelation*>(
                ::operator new(sizeof(RPCRelation) * size, std::nothrow));
            const RPCRelationNode* dummy = list->m_Head;
            unsigned short at = 0;
            for (const RPCRelationNode* node = dummy->next; node != dummy; node = node->next) {
                if (node->value != nullptr) {
                    items[at] = *node->value;
                    ++at;
                }
            }
            info.relations = reinterpret_cast< ::Reputation::Relation*>(items);
        }

        client->SendServerSetGroupFeelings(1, info);

        // Retail quirk: the relation array is never freed (only the local list is), so every
        // SETGROUPFEELINGS leaks it; reproduced.
        return true;
    }

    // ===========================================================================
    // ch2 0x34 FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE
    // Sender 0x06d8ad90 (IClient+0x11c), receiver caseD_34 at 0x06d82494 -> the same slot.
    // The index byte is zero-extended to a dword going out and read back as a byte. The
    // literal 1 travels by reference.
    // ===========================================================================
    bool MarshalReplaceMissionObjective(CServerReplaceMissionObjectivePacket& packet,
                                        const unsigned int* args, unsigned int argCount) {
        const ServerReplaceMissionObjectiveInfo* source =
            reinterpret_cast<const ServerReplaceMissionObjectiveInfo*>(args[1]);
        PayloadServerReplaceMissionObjective* wire =
            &packet.m_Wire;
        wire->missionID = source->missionID;
        wire->state = source->objectiveIndex;
        // FmtStr at arg+0x04: size into +0x08, block into +0x0c.
        wire->textBuffer = RPCFlattenFmtStr(source->text, wire->textSize);
        return true;
    }

    bool DeliverReplaceMissionObjective(const CServerReplaceMissionObjectivePacket& packet,
                                        IClient* client, IChatClient*) {
        const PayloadServerReplaceMissionObjective& wire = packet.m_Wire;

        ServerReplaceMissionObjectiveInfo info;
        info.missionID = wire.missionID;
        info.objectiveType = 0;
        info.objectiveIndex = (unsigned char)(wire.state & 0xff);
        info.Pad_0x21[0] = 0;
        info.Pad_0x21[1] = 0;
        info.Pad_0x21[2] = 0;
        RPCUnflattenFmtStr(info.text, wire.textBuffer, wire.textSize);

        unsigned int one = 1;
        client->SendServerReplaceMissionObjective(one, info);
        return true;
    }

    // ===========================================================================
    // ch2 0x45 FLPACKET_SERVER_SET_MISSION_MESSAGE
    // Sender 0x06d8af60 (IClient+0x118), receiver caseD_45 at 0x06d82623 -> the same slot. One
    // FmtStr and one dword. The literal 1 is by reference.
    // ===========================================================================
    bool MarshalSetMissionMessage(CServerSetMissionMessagePacket& packet,
                                  const unsigned int* args, unsigned int argCount) {
        const ServerSetMissionMessageInfo* source =
            reinterpret_cast<const ServerSetMissionMessageInfo*>(args[1]);
        PayloadServerSetMissionMessage* wire = &packet.m_Wire;
        // FmtStr at arg+0x00: size into +0x00, block into +0x04.
        wire->textBuffer = RPCFlattenFmtStr(source->text, wire->textSize);
        wire->type = source->type;
        return true;
    }

    bool DeliverSetMissionMessage(const CServerSetMissionMessagePacket& packet,
                                  IClient* client, IChatClient*) {
        const PayloadServerSetMissionMessage& wire = packet.m_Wire;

        ServerSetMissionMessageInfo info;
        info.type = wire.type;
        RPCUnflattenFmtStr(info.text, wire.textBuffer, wire.textSize);

        unsigned int one = 1;
        client->SendServerSetMissionMessage(one, info);
        return true;
    }

    // ===========================================================================
    // ch2 0x35 FLPACKET_SERVER_SETMISSIONOBJECTIVES
    // Sender 0x06d8b020 (IClient+0x120), receiver caseD_35 at 0x06d826c9 -> the same slot. Two
    // top-level FmtStrs, a count, and a list of per-objective records.
    //
    // The receiver rebuilds the element array with a VC6 vector-new (count cookie, FmtStr ctor
    // per element) and walks the list with the linear accessor FUN_06d8fc60 (element i costs i
    // steps; null once the walk runs off the end). The literal 1 is by reference.
    // ===========================================================================
    bool MarshalSetMissionObjectives(CServerSetMissionObjectivesPacket& packet,
                                     const unsigned int* args, unsigned int argCount) {
        const ServerSetMissionObjectivesInfo* source =
            reinterpret_cast<const ServerSetMissionObjectivesInfo*>(args[1]);
        // The constructor (FUN_06d9da40) zeroed +0x08..+0x18 and built the record list's dummy,
        // so no whole-payload write (it would leak the dummy).
        PayloadServerSetMissionObjectives* live =
            &packet.m_Wire;
        live->missionID = source->missionID;
        live->missionType = source->missionType;                   // zero-extended
        // Size at +0x08/+0x10, block at +0x0c/+0x14.
        live->textABuffer = RPCFlattenFmtStr(source->textA, live->textASize);
        live->textBBuffer = RPCFlattenFmtStr(source->textB, live->textBSize);
        // The dword count at arg+0x08 is the only bound; the entry array is read untested.
        const unsigned int count = source->count;
        for (unsigned int i = 0; i < count; ++i) {
            // The new-expression's null test skips only the zeroing; the stores below go
            // through the pointer either way.
            RPCMissionObjectiveRecord* record =
                static_cast<RPCMissionObjectiveRecord*>(
                    ::operator new(sizeof(RPCMissionObjectiveRecord), std::nothrow));
            if (record != nullptr) {
                record->textSize = 0;
                record->textBuffer = nullptr;
            }
            record->state = (unsigned char)(source->entries[i].state & 0xff);
            record->textBuffer = RPCFlattenFmtStr(source->entries[i].text, record->textSize);
            // FUN_06d8fc10 pushes and bumps packet+0x38 and packet+0x44 together.
            live->objectives.PushBack(record);
            ++live->count;
        }
        return true;
    }

    bool DeliverSetMissionObjectives(const CServerSetMissionObjectivesPacket& packet,
                                     IClient* client, IChatClient*) {
        const PayloadServerSetMissionObjectives* wire =
            &packet.m_Wire;

        ServerSetMissionObjectivesInfo info;
        info.missionID = wire->missionID;
        info.entries = nullptr;
        info.count = wire->count;
        info.missionType = (unsigned char)(wire->missionType & 0xff);
        info.Pad_0x3d[0] = 0;
        info.Pad_0x3d[1] = 0;
        info.Pad_0x3d[2] = 0;

        RPCUnflattenFmtStr(info.textA, wire->textABuffer, wire->textASize);
        RPCUnflattenFmtStr(info.textB, wire->textBBuffer, wire->textBSize);

        ServerMissionObjectiveEntry* entries = nullptr;
        const unsigned int count = wire->count;
        if (count != 0) {
            // The vector-new's null test skips only the element constructors; the loop writes
            // through the result either way.
            entries = new (std::nothrow) ServerMissionObjectiveEntry[count];
            for (unsigned int i = 0; i < count; ++i) {
                // Used untested: the sender bumps count and list size together, so retail
                // never walks past the end.
                const RPCMissionObjectiveRecord* record =
                    RPCMissionObjectiveListAt(&wire->objectives, i);
                entries[i].state = record->state;
                RPCUnflattenFmtStr(entries[i].text, record->textBuffer, record->textSize);
            }
            info.entries = entries;
        }

        unsigned int one = 1;
        client->SendServerSetMissionObjectives(one, info);

        // Count and pointer are re-read from the local the slot was handed.
        if (info.count != 0 && info.entries != nullptr) {
            delete[] info.entries;
        }
        return true;
    }
} // namespace

// ===========================================================================
// ch2 0x4d FLPACKET_SERVER_LOADHINT
// Sender 0x06d8a3c0 (IClient+0x144), receiver caseD_4d at 0x06d81ba3 -> the same slot. The
// object is a CostumeHint (see Payloads.h).
//
// The sender dispatches Serialize (vtable +0x4) and CleanUp (+0xc) through the object's own
// vtable, so it takes any BaseHint (the three virtuals are pure on BaseHint,
// .rdata:063a3700), and IServer::LoadHint passes a BaseHint*.
// ===========================================================================

// After COMMON's CostumeHint ctor, the receiver stores rpclocal's own vftable
// (.rdata:06db3740), the VC6 local copy for a dllimport class: slot 0 is rpclocal's scalar
// deleting dtor FUN_06d83dd0 (COMMON's dtor, then rpclocal's operator delete), slots 1..3
// thunk to COMMON's Serialize / UnSerialize / CleanUp. A modern compiler does not re-stamp
// a dllimport vptr, so a module-local derived class gives the same object shape; no members
// are added, so it stays 0x3c bytes.
struct CRPCLocalCostumeHint final : public CCostumeHint
{
};

// Types and helpers local to this file.
namespace {
bool MarshalLoadHint(CServerLoadHintPacket& packet, const unsigned int* args,
                     unsigned int argCount) {
    CBaseHint* source = reinterpret_cast<CBaseHint*>(args[1]);
    PayloadServerLoadHint* wire = &packet.m_Wire;

    // Serialize(&OutBuf) returns the byte count.
    unsigned char* serialized = nullptr;
    const unsigned int size = source->Serialize(&serialized);
    // FUN_06d90a00, with no test of either value.
    {
        void* block = ::operator new(size, std::nothrow);
        unsigned char* dest = static_cast<unsigned char*>(block);
        for (unsigned int i = 0; i < size; ++i) {
            dest[i] = serialized[i];
        }
        wire->buffer = block;
        wire->size = size;
    }
    wire->kind = source->m_Kind;

    source->CleanUp(serialized);
    return true;
}

bool DeliverLoadHint(const CServerLoadHintPacket& packet, IClient* client,
                     IChatClient*) {
    const PayloadServerLoadHint& wire = packet.m_Wire;

    CCostumeHint* hint = nullptr;
    if (wire.kind == LOAD_HINT_KIND_COSTUME) {
        // The new-expression's null test skips only the constructor; UnSerialize is then
        // called through the vtable untested.
        hint = new (std::nothrow) CRPCLocalCostumeHint;
        hint->UnSerialize(static_cast<unsigned char*>(wire.buffer), wire.size);
    }

    // Retail quirk: the hint pointer goes out even when null, and the exe's LAB_0053de70
    // reads Kind (+4) through it untested. The literal 1 travels by reference.
    unsigned int one = 1;
    client->SendServerLoadHint(one, hint);

    if (hint != nullptr) {
        delete hint;                                         // scalar deleting dtor, arg 1
    }
    return true;
}

// ===========================================================================
// ch2 0x55 FLPACKET_SERVER_OBJECTCARGOUPDATE
// Sender 0x06d8c0f0 (IClient+0x158), receiver caseD_55 at 0x06d82abd -> the same slot. The
// receiver rebuilds a real EquipDesc through seven COMMON.DLL entry points.
// ===========================================================================
bool MarshalObjectCargoUpdate(CServerObjectCargoUpdatePacket& packet,
                              const unsigned int* args, unsigned int argCount) {
    const EquipDesc* source = reinterpret_cast<const EquipDesc*>(args[2]);
    PayloadServerObjectCargoUpdate* wire = &packet.m_Wire;
    wire->objectID = args[1];
    wire->equipID = source->m_ID;                              // word
    wire->archID = source->m_ArchID;
    wire->count = (unsigned short)(source->m_Count & 0xffff);  // truncated to a word
    wire->status = source->m_Health;                           // FLD/FSTP in retail
    // The byte at EquipDesc+0x18, not normalised.
    wire->mission = *reinterpret_cast<const unsigned char*>(&source->m_Mission);
    return true;
}

bool DeliverObjectCargoUpdate(const CServerObjectCargoUpdatePacket& packet,
                              IClient* client, IChatClient*) {
    const PayloadServerObjectCargoUpdate& wire = packet.m_Wire;

    EquipDesc desc;
    desc.SetID(wire.equipID);
    desc.SetArchID(wire.archID);
    desc.SetCount((int)wire.count);
    desc.SetStatus(wire.status);
    desc.MakeInternal();
    desc.SetEquipped(false);
    // No setter: retail writes EquipDesc+0x18 directly, normalised to 0/1.
    desc.m_Mission = (wire.mission != 0);

    unsigned int one = 1;
    client->SendServerObjectCargoUpdate(one, wire.objectID, desc);
    return true;
}

// ===========================================================================
// ch2 0x4f FLPACKET_SERVER_SENDCOMM
// Sender 0x06d88fc0 (IClient+0x110, 23 args), receiver caseD_4f at 0x06d8306c. Layout and
// the per-field accessor list are on PayloadServerSendComm.
// ===========================================================================
// The dword the sender's ids loop reads for index I. Retail reads its own frame at
// ESP0-0x24+4*I (ESP0 = the return-address slot on entry), so
//   I 0..8   the scratch copy of A8..A16
//   I 9      the return address into the caller
//   I 10..32 the arguments themselves again, A0..A22
//   I >= 33  the caller's frame -- not determinable.
// args carries the 23 arguments plus the return address at [23] (the proxy puts it there
// with _ReturnAddress()). For I >= 33 the port reads past args into its own stack where
// retail reads Server.dll's; both have already written past the 0x78-byte packet by then.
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
        &packet.m_Wire;
    wire->senderID = args[1];
    wire->receiverID = args[2];
    wire->voiceID = args[3];

    wire->commCostume.head = args[4];
    wire->commCostume.body = args[5];
    wire->commCostume.leftHand = args[6];
    wire->commCostume.rightHand = args[7];
    wire->commCostume.count = (int)args[16];
    // Retail quirk: ids[i] = A8+i while i < count, the bound re-read from payload+0x3c every
    // pass and compared signed, with no clamp to the eight-entry array. ids[8] is count
    // itself, ids[9..14] are the fields stored below, and beyond that the writes leave the
    // payload. Reads past i = 8 come from the rest of the frame (RPCSendCommFrameDword).
    unsigned int* const idSlots = wire->commCostume.ids;
    for (int i = 0; i < wire->commCostume.count; ++i) {
        idSlots[i] = RPCSendCommFrameDword(args, i);
    }

    wire->captionIDs = args[17];
    // The old pointer at payload+0x44 is tested and freed.
    if (wire->textIDs != nullptr) {
        ::operator delete(wire->textIDs);
    }
    // operator new(A19 << 2) whatever A19's sign, then A19 dwords copied out of A18,
    // untested, while A19 > 0.
    const int bufferCount = (int)args[19];
    wire->textIDs = static_cast<unsigned int*>(
        ::operator new((unsigned int)bufferCount << 2, std::nothrow));
    // Truncated to a byte here and sign-extended back by the receiver; both reproduced.
    wire->textCount = (unsigned char)((unsigned int)bufferCount & 0xff);
    const unsigned int* source = reinterpret_cast<const unsigned int*>(args[18]);
    for (int i = 0; i < bufferCount; ++i) {
        wire->textIDs[i] = source[i];
    }

    wire->permutationIDs = args[20];
    wire->durationBits = args[21];                         // FLD/FSTP in retail
    wire->receiverIsOwnShip = (unsigned char)(args[22] & 0xff);
    return true;
}

bool DeliverSendComm(const CServerSendCommPacket& packet, IClient* client,
                     IChatClient*) {
    const PayloadServerSendComm& wire = packet.m_Wire;
    // Signed (MOVSX at 06d84200), so 0x80..0xff arrive negative.
    const int bufferCount = (int)(signed char)wire.textCount;
    // The thirteen commCostume dwords are the by-value Costume, in its own order: m_PartIDs[4],
    // m_AccessoryIDs[8], AccessoryCount.
    Costume commCostume;
    commCostume.m_PartIDs[0] = wire.commCostume.head;
    commCostume.m_PartIDs[1] = wire.commCostume.body;
    commCostume.m_PartIDs[2] = wire.commCostume.leftHand;
    commCostume.m_PartIDs[3] = wire.commCostume.rightHand;
    for (unsigned int i = 0; i < 8; ++i) {
        commCostume.m_AccessoryIDs[i] = wire.commCostume.ids[i];
    }
    commCostume.m_AccessoryCount = (unsigned int)wire.commCostume.count;
    float duration = 0.0f;
    RPCSetFloatBits(duration, wire.durationBits);
    client->SendServerSendComm(1,
                               wire.senderID, wire.receiverID, wire.voiceID,
                               commCostume,
                               wire.captionIDs,
                               wire.textIDs,
                               bufferCount,
                               wire.permutationIDs,
                               duration,
                               // A literal 0, not payload+0x54, which retail writes and
                               // never reads.
                               false);
    return true;
}

// ===========================================================================
// ch2 0x42 FLPACKET_SERVER_CREATESOLAR and 0x04 FLPACKET_SERVER_CREATESHIP
//
// Both start with the 0x7c-byte create-object header (Containers.h) and both gate
// their reputation tail on SinglePlayer().
// ===========================================================================
// Both records are the types Server.dll builds (CSolarCreateInfo / CShipCreateInfo,
// CreateInfo.h). Retail keeps each receiver's destination in a file static,
// .data:0x06dbb838 (CREATESOLAR) and .data:0x06dbb940 (CREATESHIP), lazily constructed
// behind bits of .data:0x06dbb914, destroyed via atexit, and cleared (not rebuilt) after
// every slot call. A function-local static gives the same lifetime.

bool MarshalCreateSolar(CServerCreateSolarPacket& packet,
                        const unsigned int* args, unsigned int argCount) {
    const CSolarCreateInfo* source = reinterpret_cast<const CSolarCreateInfo*>(args[1]);
    PayloadServerCreateSolar* wire =
        &packet.m_Wire;
    RPCCreateObjectHeaderWrite(&wire->header, *source);
    wire->destructible = source->m_Destructible;
    wire->markedBy = source->m_MarkedBy;                    // src+0xa8
    // The name block +0x80..+0x8c keeps the constructor's zeroes (FUN_06d9e630);
    // affiliation / attitude (+0x90 / +0x94) are not seeded, so in single player they ship
    // uninitialised, in retail and here (the receiver reads them only when !SinglePlayer()).
    if (SinglePlayer()) {
        return true;
    }
    Reputation::Vibe::GetAffiliation(wire->header.vibeGroupID,
                                     wire->affiliation, false);
    Reputation::Vibe::AttitudeTowards(wire->header.vibeGroupID,
                                      source->m_VibeOtherGroupID,
                                      wire->attitude);                   // src+0xb0
    FmtStr nameA;
    FmtStr nameB;
    wchar_t const* displayName = nullptr;
    Reputation::Vibe::GetName(wire->header.vibeGroupID, nameA, nameB, displayName);
    // CREATESOLAR drops the wide name; only CREATESHIP ships it.
    wire->nameABuffer = RPCFlattenFmtStr(nameA, wire->nameASize);
    wire->nameBBuffer = RPCFlattenFmtStr(nameB, wire->nameBSize);
    return true;
}

bool DeliverCreateSolar(const CServerCreateSolarPacket& packet, IClient* client,
                        IChatClient*) {
    const PayloadServerCreateSolar* wire =
        &packet.m_Wire;
    // caseD_42's one-time init is CSolarCreateInfo's constructor (+0xac/+0xad = 0,
    // +0xb0 = -1, vftable .rdata:06db3738).
    static CSolarCreateInfo createSolarStatic;
    RPCCreateObjectHeaderRead(createSolarStatic, &wire->header);
    createSolarStatic.m_Destructible = wire->destructible;
    createSolarStatic.m_MarkedBy = wire->markedBy;                     // +0xa8
    if (!SinglePlayer()) {
        FmtStr nameA;
        FmtStr nameB;
        RPCUnflattenFmtStr(nameA, wire->nameABuffer, wire->nameASize);
        RPCUnflattenFmtStr(nameB, wire->nameBBuffer, wire->nameBSize);
        Reputation::Vibe::EnsureExists(wire->header.vibeGroupID);
        Reputation::Vibe::SetName(wire->header.vibeGroupID, nameA, nameB, nullptr);
        Reputation::Vibe::SetAffiliation(wire->header.vibeGroupID,
                                         wire->affiliation, false);
        Reputation::Vibe::SetAttitudeTowardsPlayer(wire->header.vibeGroupID,
                                                   wire->attitude);
    }
    client->SendServerCreateSolar(1, createSolarStatic);
    // The base clear(), inlined in retail (no override for the solar type).
    createSolarStatic.Clear();
    return true;
}

bool MarshalCreateShip(CServerCreateShipPacket& packet, const unsigned int* args,
                       unsigned int argCount) {
    const CShipCreateInfo* source = reinterpret_cast<const CShipCreateInfo*>(args[1]);
    PayloadServerCreateShip* wire =
        &packet.m_Wire;
    RPCCreateObjectHeaderWrite(&wire->header, *source);
    wire->usingTradelane = source->m_UsingTradelane;              // src+0xdc
    // src+0xb8..+0xcc, the two Vectors: plain MOV pairs, no FLD/FSTP, so bit copies.
    wire->velXBits = BitCast<unsigned int>(source->m_Velocity.x);
    std::memcpy(&wire->velY, &source->m_Velocity.y, sizeof(wire->velY));
    std::memcpy(&wire->velZ, &source->m_Velocity.z, sizeof(wire->velZ));
    wire->angVelXBits = BitCast<unsigned int>(source->m_AngularVelocity.x);
    std::memcpy(&wire->angVelY, &source->m_AngularVelocity.y, sizeof(wire->angVelY));
    std::memcpy(&wire->angVelZ, &source->m_AngularVelocity.z, sizeof(wire->angVelZ));
    std::memcpy(&wire->throttle, &source->m_Throttle, sizeof(wire->throttle));   // src+0xd0
    wire->ownerPlayer = source->m_OwnerPlayer;                  // src+0xac
    wire->groupNameID = (unsigned short)(source->m_GroupNameID & 0xffff);
    wire->reputationRank = (unsigned char)(source->m_ReputationRank & 0xff);
    wire->groupID = (unsigned short)(source->m_GroupID & 0xffff);
    wire->markedBy = source->m_MarkedBy;                    // src+0xa8
    // The name block, display name and affiliation / attitude (+0xa8..+0xc4) keep the
    // constructor's zeroes (FUN_06d9cc60).
    if (SinglePlayer()) {
        return true;
    }
    FmtStr nameA;
    FmtStr nameB;
    wchar_t const* displayName = nullptr;
    Reputation::Vibe::GetName(wire->header.vibeGroupID, nameA, nameB, displayName);
    // A non-empty display name is shipped instead of the two flattened FmtStrs, which then
    // stay null/zero.
    unsigned int displayLength = 0;
    if (displayName != nullptr) {
        while (displayName[displayLength] != L'\0') {
            ++displayLength;
        }
    }
    if (displayLength == 0) {
        wire->nameABuffer = RPCFlattenFmtStr(nameA, wire->nameASize);
        wire->nameBBuffer = RPCFlattenFmtStr(nameB, wire->nameBSize);
    } else {
        // FUN_06d97ce0: pkt+0xd8 = wcslen, pkt+0xdc = operator new((len*2)+2) + wcscpy.
        wchar_t* copy = static_cast<wchar_t*>(
            ::operator new((displayLength * 2) + 2u, std::nothrow));   // bare new in retail
        for (unsigned int i = 0; i <= displayLength; ++i) {
            copy[i] = displayName[i];
        }
        wire->displayNameLength = displayLength;
        wire->displayName = copy;
    }
    Reputation::Vibe::GetAffiliation(wire->header.vibeGroupID,
                                     wire->affiliation, false);
    Reputation::Vibe::AttitudeTowards(wire->header.vibeGroupID,
                                      source->m_VibeOtherGroupID,
                                      wire->attitude);                   // src+0xd4
    return true;
}

bool DeliverCreateShip(const CServerCreateShipPacket& packet, IClient* client,
                       IChatClient*) {
    const PayloadServerCreateShip* wire =
        &packet.m_Wire;
    // caseD_4's one-time init is CShipCreateInfo's constructor (vftable .rdata:06db373c).
    static CShipCreateInfo createShipStatic;
    RPCCreateObjectHeaderRead(createShipStatic, &wire->header);
    createShipStatic.m_UsingTradelane = wire->usingTradelane;               // +0xdc
    createShipStatic.m_OwnerPlayer = wire->ownerPlayer;                   // +0xac
    createShipStatic.m_GroupID = (unsigned int)wire->groupID;      // zero-extended, +0xd8
    createShipStatic.m_GroupNameID = (unsigned int)wire->groupNameID;      // zero-extended, +0xb0
    createShipStatic.m_ReputationRank = (unsigned int)wire->reputationRank;  // zero-extended, +0xb4
    createShipStatic.m_Throttle = wire->throttle;                      // +0xd0
    std::memcpy(&createShipStatic.m_AngularVelocity.x, &wire->angVelXBits,
                sizeof(wire->angVelXBits));                   // +0xc4
    createShipStatic.m_AngularVelocity.y = wire->angVelY;             // +0xc8
    createShipStatic.m_AngularVelocity.z = wire->angVelZ;             // +0xcc
    std::memcpy(&createShipStatic.m_Velocity.x, &wire->velXBits,
                sizeof(wire->velXBits));                   // +0xb8
    createShipStatic.m_Velocity.y = wire->velY;                    // +0xbc
    createShipStatic.m_Velocity.z = wire->velZ;                    // +0xc0
    createShipStatic.m_MarkedBy = wire->markedBy;                     // +0xa8
    if (!SinglePlayer()) {
        FmtStr nameA;
        FmtStr nameB;
        RPCUnflattenFmtStr(nameA, wire->nameABuffer, wire->nameASize);
        RPCUnflattenFmtStr(nameB, wire->nameBBuffer, wire->nameBSize);
        Reputation::Vibe::EnsureExists(wire->header.vibeGroupID);
        // Unlike CREATESOLAR, the wide name is passed on.
        Reputation::Vibe::SetName(wire->header.vibeGroupID, nameA, nameB,
                                  wire->displayName);
        Reputation::Vibe::SetAffiliation(wire->header.vibeGroupID,
                                         wire->affiliation, false);
        Reputation::Vibe::SetAttitudeTowardsPlayer(wire->header.vibeGroupID,
                                                   wire->attitude);
    }
    client->SendServerCreateShip(1, createShipStatic);
    // CShipCreateInfo::clear() (06d83fa0), inlined in retail.
    createShipStatic.Clear();
    return true;
}

// ===========================================================================
// ch2 0x03 FLPACKET_SERVER_CHARACTERINFO
// Sender 0x06d89890 (IClient+0x034) plus FUN_06d955c0, receiver
// IServerImpl::HandleCharacterInfo 0x06d84490 reached from caseD_3 at 06d81715.
// ===========================================================================
bool MarshalCharacterInfo(CDAPCharacterInfo& packet,
                          const unsigned int* args, unsigned int argCount) {
    // The caller's CharacterSet (Server.dll's IServerImpl::CharacterInfoReq local).
    const CharacterSet* source = reinterpret_cast<const CharacterSet*>(args[1]);
    // The packet ctor already built the list's dummy.
    PayloadServerCharacterInfo* wire =
        &packet.m_Wire;
    // Retail copies twice (into a stack list, then into the packet via FUN_06d955c0); one
    // hop here gives the same bytes.
    //
    // Retail quirk: a null source value re-appends the copy made for the previous entry, so
    // a null entry duplicates the record before it on the wire; the port converts the
    // previous source again. Before any record retail's copy pointer is uninitialised; the
    // port treats it as null, which FUN_06d955c0 skips. (Retail then double-frees the shared
    // copy from its stack list; the port has no stack list.)
    const CharacterSet::CharacterInfo* previous = nullptr;
    for (const MetaNode<CharacterSet::CharacterInfo>* node = source->characters.GetHead();
         node != nullptr; node = node->next) {
        const CharacterSet::CharacterInfo* record = node->data;
        if (record == nullptr) {
            record = previous;
            if (record == nullptr) {
                continue;
            }
        }
        // operator new(0x27c); the null test skips only the constructor, the conversion
        // runs on the result either way.
        RPCCharacterInfoWireRecord* copy = new (std::nothrow) RPCCharacterInfoWireRecord();
        RPCCharacterInfoRecordToWire(copy, record);
        wire->records.PushBack(copy);
        previous = record;
    }
    wire->saveFailureCount = source->saveFailureCount;
    return true;
}


// HandleCharacterInfo's own stack std::list<record*>: a bare operator new(0xc) dummy linked
// to itself; torn down after the slot call node by node (FUN_06d901f0), then the dummy.
// Nodes only: each record was freed inside the loop right after its conversion. Retail's
// unwind covers the list too.
struct CharacterInfoLocalList {
    RPCCharacterInfoWireList list;

    CharacterInfoLocalList() {
        list.m_Allocator = 0;          // retail stores an uninitialised stack byte here
        RPCCharacterInfoWireNode* dummy = static_cast<RPCCharacterInfoWireNode*>(
            ::operator new(sizeof(RPCCharacterInfoWireNode)));
        dummy->next = dummy;
        dummy->prev = dummy;
        dummy->value = nullptr;      // the dummy's value is never read
        list.m_Head = dummy;
        list.m_Size = 0;
    }

    ~CharacterInfoLocalList() {
        RPCCharacterInfoWireNode* node = list.m_Head->next;
        while (node != list.m_Head) {
            RPCCharacterInfoWireNode* erased = node;
            node = node->next;
            erased->prev->next = erased->next;                       // FUN_06d901f0
            erased->next->prev = erased->prev;
            ::operator delete(erased);
            --list.m_Size;
        }
        ::operator delete(list.m_Head);
        list.m_Head = nullptr;
        list.m_Size = 0;
    }

private:
    CharacterInfoLocalList(const CharacterInfoLocalList&);
    CharacterInfoLocalList& operator=(const CharacterInfoLocalList&);
};

}  // namespace

// IServerImpl::HandleCharacterInfo (0x06d84490); IServerImpl.cpp's exported member forwards
// here. clientID is slot 13's first argument (caseD_3 passes 1). Retail dereferences the packet
// untested, unlike HandleDamageObject.
__declspec(dllexport) bool RPCHandleCharacterInfo(const CDAPacket* packet, IClient* client, unsigned int clientID) {
    const PayloadServerCharacterInfo* wire =
        &static_cast<const CDAPCharacterInfo*>(packet)->m_Wire;
    // The local CharacterSet: MetaList(m_UseHeap = false) with the
    // OwnerList<CharacterSet::CharacterInfo> vtable; its destructor frees every record and
    // node after the client has consumed it.
    CharacterSet set;

    // FUN_06d94460 deep-copies the packet's records into the stack list; everything below
    // reads the copy, not the packet.
    CharacterInfoLocalList local;
    local.list.Copy(&wire->records);

    for (const RPCCharacterInfoWireNode* node = local.list.m_Head->next;
         node != local.list.m_Head; node = node->next) {
        // Used untested (FUN_06d94460 never appends a null value).
        const RPCCharacterInfoWireRecord* source = node->value;
        // operator new(0x2dc): null skips the constructor and the conversion, and the node
        // is still appended with a null value.
        CharacterSet::CharacterInfo* record =
            new (std::nothrow) CharacterSet::CharacterInfo();
        if (record != nullptr) {
            RPCCharacterInfoRecordFromWire(record, source);
        }
        // MetaList::append, inlined in retail.
        set.characters.Append(record);
        // The copied wire record is torn down on the spot; the node keeps the pointer.
        if (node->value != nullptr) {
            RPCCharacterInfoWireRecordFree(node->value);
        }
    }
    set.saveFailureCount = wire->saveFailureCount;
    client->SendServerCharacterInfo(clientID, set);
    return true;
}

// Helpers local to this file.
namespace
{
    // HandlePacket caseD_3: HandleCharacterInfo(packet, DAT_06dbbcd8, 1).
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
