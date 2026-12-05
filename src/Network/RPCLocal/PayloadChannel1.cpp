// The 21 channel-1 (common) packet types, marshalled and delivered the way retail does it: each
// type's Marshal fills the payload from the sender's arguments and its Deliver calls the real
// client or server method.
//
// Channel 1 is the "common" channel: the same 21 types travel in both directions. This file
// implements the server-to-client direction.
//
// Retail: rpclocal.dll, the channel-1 cases of IServerImpl::HandlePacket.

#include "Payloads.h"
#include "PacketClasses.h"
#include "RPC/IClient.h"
#include "Containers.h"

#include <new>

// Retail: rpclocal.dll, the channel-1 cases of IServerImpl::HandlePacket.

// Channel 1 is the "common" channel: the same 21 packet types travel in BOTH directions,
// so every layout has two independent readings -- rpclocal's IClient slot (server ->
// client, the direction this file implements) and its IServerImpl method (client ->
// server). Where a documented struct exists the two agree field for field.
//
// Every Deliver() below reproduces its retail HandlePacket case, including the literal 1
// retail pushes in place of the session id. Case labels are those inside the channel-1
// switch at 0x06d83256.

// ---------------------------------------------------------------------------
// Shared helpers
// ---------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    // Copies inSize bytes into a block the packet then owns. Retail does the same with an
    // untested operator new (e.g. 0x06d8c4aa for CHATMSG) -- a zero size included, which still
    // hands back a non-null zero-byte block. Where retail tests the source or the size first
    // (CHATMSG), the caller carries that test.
    void* RPCCopyIntoPacketBlock(const void* source, unsigned int inSize) {
        unsigned char* block = static_cast<unsigned char*>(::operator new(inSize, std::nothrow));
        const unsigned char* src = static_cast<const unsigned char*>(source);
        for (unsigned int i = 0; i < inSize; ++i) {
            block[i] = src[i];
        }
        return block;
    }

    // ===========================================================================
    // ch1 op 0x01 FLPACKET_COMMON_UPDATEOBJECT
    // Sender 0x06d897c0 (IClient+0x0d8, RET 8), receiver caseD_1 at 0x06d83a4a.
    //   payload+0x00 = byte  arg+0x28        payload+0x04 = dword arg+0x00
    //   payload+0x08 = Vector arg+0x14 (FUN_06d8f510)
    //   payload+0x14 = Quaternion arg+0x04 (FUN_06d8f4f0)
    //   payload+0x24 = dword arg+0x20        payload+0x28 = dword arg+0x24
    // ===========================================================================
    bool MarshalUpdateObject(CCommonUpdateObjectPacket& packet,
                             const unsigned int* args, unsigned int argCount) {
        const CommonUpdateObjectInfo* info =
            reinterpret_cast<const CommonUpdateObjectInfo*>(args[1]);
        PayloadCommonUpdateObject wire;
        wire.state = info->state;
        wire.Pad_0x01[0] = 0;
        wire.Pad_0x01[1] = 0;
        wire.Pad_0x01[2] = 0;
        wire.objectID = info->objectID;
        wire.position = info->position;
        wire.orientation = info->orientation;
        wire.timestamp = info->timestamp;
        wire.throttle = info->throttle;
        return RPCPayloadWrite(packet.m_Wire, wire);
    }

    bool DeliverUpdateObject(const CCommonUpdateObjectPacket& packet, IClient* client,
                             IChatClient*) {
        const PayloadCommonUpdateObject& wire = packet.m_Wire;
        CommonUpdateObjectInfo info;
        info.objectID = wire.objectID;
        info.orientation = wire.orientation;
        info.position = wire.position;
        info.timestamp = wire.timestamp;
        info.throttle = wire.throttle;
        info.state = wire.state;
        info.Pad_0x29[0] = 0;
        info.Pad_0x29[1] = 0;
        info.Pad_0x29[2] = 0;
        client->SendCommonUpdateObject(1, info);
        return true;
    }

    // ===========================================================================
    // ch1 op 0x02 FLPACKET_COMMON_FIREWEAPON
    // Sender 0x06d8b310 (IClient+0x000, RET 8), receiver case 2.
    // Argument struct = XFireWeaponInfo (see IServerTypes.h).
    // ===========================================================================
    bool MarshalFireWeapon(CCommonFireWeaponPacket& packet, const unsigned int* args,
                           unsigned int argCount) {
        const FireWeaponInfo* info = reinterpret_cast<const FireWeaponInfo*>(args[1]);
        PayloadCommonFireWeapon wire;
        wire.objectID = info->objectID;
        wire.targetPos = info->targetPos;
        wire.hardpoints.m_AllocPad = 0;
        wire.hardpoints.Pad_0x01[0] = 0;
        wire.hardpoints.Pad_0x01[1] = 0;
        wire.hardpoints.Pad_0x01[2] = 0;
        wire.hardpoints.m_Begin = nullptr;
        wire.hardpoints.m_End = nullptr;
        wire.hardpoints.m_Cap = nullptr;

        // Retail's `(last - first) >> 1` element count, then a word-by-word copy into a block
        // the packet keeps. std::vector::size() is the same arithmetic, data() its _First.
        const unsigned int count = (unsigned int)info->hardpoints.size();
        if (count != 0) {
            // The inlined vector operator=: an empty destination gets an untested allocation
            // and the elements copied in.
            unsigned short* block = static_cast<unsigned short*>(
                RPCCopyIntoPacketBlock(info->hardpoints.data(), count * 2));
            wire.hardpoints.m_Begin = block;
            wire.hardpoints.m_End = block + count;
            wire.hardpoints.m_Cap = block + count;
        }
        return RPCPayloadWrite(packet.m_Wire, wire);
    }

    // caseD_2 0x06d833c9: a local XFireWeaponInfo; +0x00..+0x0c copied from the payload, then
    // the inlined vector operator= from payload+0x10 (an empty source leaves the local empty,
    // otherwise one block of count*2 bytes holds a COPY). IClient slot 0 gets (1, &local);
    // the local vector's destructor frees the copy.
    bool DeliverFireWeapon(const CCommonFireWeaponPacket& packet, IClient* client,
                           IChatClient*) {
        const PayloadCommonFireWeapon& wire = packet.m_Wire;
        FireWeaponInfo info;
        info.objectID = wire.objectID;
        info.targetPos = wire.targetPos;
        const unsigned int count = wire.hardpoints.Count();
        if (count != 0) {
            info.hardpoints.assign(wire.hardpoints.m_Begin, wire.hardpoints.m_Begin + count);
        }
        client->SendCommonFireWeapon(1, info);
        return true;
    }

    // ===========================================================================
    // ch1 op 0x04 FLPACKET_COMMON_SETTARGET
    // Sender 0x06d8bd50 (IClient+0x010, RET 8), receiver caseD_4 at 0x06d838c9.
    // Argument struct = XSetTarget (§3.5).
    // ===========================================================================
    bool MarshalSetTarget(CCommonSetTargetPacket& packet, const unsigned int* args,
                          unsigned int argCount) {
        const SetTargetInfo* info = reinterpret_cast<const SetTargetInfo*>(args[1]);
        PayloadCommonSetTarget wire;
        wire.objectID = info->objectID;
        wire.targetObjectID = info->targetObjectID;
        wire.subObjID = info->subObjID;
        wire.targetSubObjID = info->targetSubObjID;
        return RPCPayloadWrite(packet.m_Wire, wire);
    }

    bool DeliverSetTarget(const CCommonSetTargetPacket& packet, IClient* client,
                          IChatClient*) {
        const PayloadCommonSetTarget& wire = packet.m_Wire;
        SetTargetInfo info;
        info.objectID = wire.objectID;
        info.subObjID = wire.subObjID;
        info.Pad_0x06 = 0;
        info.targetObjectID = wire.targetObjectID;
        info.targetSubObjID = wire.targetSubObjID;
        info.Pad_0x0e = 0;
        client->SendCommonSetTarget(1, info);
        return true;
    }

    // ===========================================================================
    // ch1 op 0x05 FLPACKET_COMMON_CHATMSG
    // Sender 0x06d8c470 (IChatClient+0x000, RET 0x10), receiver caseD_5 at 0x06d83900.
    // The only channel-1 type that goes to the chat client rather than to IClient.
    // ===========================================================================
    bool MarshalChatMsg(CCommonChatMsgPacket& packet, const unsigned int* args,
                        unsigned int argCount) {
        PayloadCommonChatMsg wire;
        wire.targetID = args[0];
        wire.senderID = args[1];
        // Retail: `if (buffer != 0 && size != 0) { new(size); memcpy } else { size = 0; buffer = 0 }`.
        wire.size = 0;
        wire.buffer = nullptr;
        const unsigned int size = args[2];
        void* source = reinterpret_cast<void*>(args[3]);
        if (source != nullptr && size != 0) {
            wire.size = size;
            wire.buffer = RPCCopyIntoPacketBlock(source, size);
        }
        return RPCPayloadWrite(packet.m_Wire, wire);
    }

    // caseD_5 0x06d83900: DAT_06dbbcd4 is read untested -- no null test here either. The
    // first argument is a 4-byte stack struct, word 1 then two zero bytes, i.e. the dword 1.
    bool DeliverChatMsg(const CCommonChatMsgPacket& packet, IClient*,
                        IChatClient* chatClient) {
        const PayloadCommonChatMsg& wire = packet.m_Wire;
        // Retail pushes the payload's +0x04, +0x08 and +0x0c and a literal 1 -- payload+0x00
        // is written by the sender and then never read.
        chatClient->SendCommonChatMsg(ChatID(1), ChatID(wire.senderID), wire.size, wire.buffer);
        return true;
    }

    // ===========================================================================
    // ch1 op 0x08 FLPACKET_COMMON_ACTIVATEEQUIP -- sender 0x06d8bbb0, receiver case 8.
    // Argument struct = XActivateEquip (§3.2).
    // ===========================================================================
    bool MarshalActivateEquip(CCommonActivateEquipPacket& packet,
                              const unsigned int* args, unsigned int argCount) {
        const ActivateEquipInfo* info = reinterpret_cast<const ActivateEquipInfo*>(args[1]);
        PayloadCommonActivateEquip wire;
        wire.objectID = info->objectID;
        wire.activate = info->activate ? 1u : 0u;
        wire.Pad_0x05 = 0;
        wire.equipID = info->equipID;
        return RPCPayloadWrite(packet.m_Wire, wire);
    }

    bool DeliverActivateEquip(const CCommonActivateEquipPacket& packet,
                              IClient* client, IChatClient*) {
        const PayloadCommonActivateEquip& wire = packet.m_Wire;
        ActivateEquipInfo info;
        info.objectID = wire.objectID;
        info.equipID = wire.equipID;
        info.activate = (wire.activate != 0);   // retail: `param_1[0x24] != 0`
        info.Pad_0x07 = 0;
        client->SendCommonActivateEquip(1, info);
        return true;
    }

    // ===========================================================================
    // ch1 op 0x0e FLPACKET_COMMON_ACTIVATECRUISE -- sender 0x06d8bc10, receiver case 0xe.
    // Argument struct = XActivateCruise (§3.3).
    // ===========================================================================
    bool MarshalActivateCruise(CCommonActivateCruisePacket& packet,
                               const unsigned int* args, unsigned int argCount) {
        const ActivateCruiseInfo* info = reinterpret_cast<const ActivateCruiseInfo*>(args[1]);
        PayloadCommonActivateCruise wire;
        wire.objectID = info->objectID;
        wire.activate = info->activate ? 1u : 0u;
        wire.disruptCruise = info->disruptCruise;
        wire.Pad_0x06[0] = 0;
        wire.Pad_0x06[1] = 0;
        return RPCPayloadWrite(packet.m_Wire, wire);
    }

    bool DeliverActivateCruise(const CCommonActivateCruisePacket& packet,
                               IClient* client, IChatClient*) {
        const PayloadCommonActivateCruise& wire = packet.m_Wire;
        ActivateCruiseInfo info;
        info.objectID = wire.objectID;
        info.activate = (wire.activate != 0);
        info.disruptCruise = (wire.disruptCruise != 0) ? 1u : 0u;   // retail: `param_1[0x25] != 0`
        info.Pad_0x06[0] = 0;
        info.Pad_0x06[1] = 0;
        client->SendCommonActivateCruise(1, info);
        return true;
    }

    // ===========================================================================
    // ch1 op 0x0f FLPACKET_COMMON_GOTRADELANE -- sender 0x06d8bcb0, receiver case 0xf.
    // Argument struct = XGoTradelane (§3.7).
    // ===========================================================================
    bool MarshalGoTradelane(CCommonGoTradeLanePacket& packet,
                            const unsigned int* args, unsigned int argCount) {
        const GoTradelaneInfo* info = reinterpret_cast<const GoTradelaneInfo*>(args[1]);
        PayloadCommonGoTradelane wire;
        wire.objectID = info->objectID;
        wire.tradelaneRing1 = info->tradelaneRing1;
        wire.tradelaneRing2 = info->tradelaneRing2;
        wire.midLane = info->midLane ? 1u : 0u;
        wire.Pad_0x0d[0] = 0;
        wire.Pad_0x0d[1] = 0;
        wire.Pad_0x0d[2] = 0;
        return RPCPayloadWrite(packet.m_Wire, wire);
    }

    bool DeliverGoTradelane(const CCommonGoTradeLanePacket& packet, IClient* client,
                            IChatClient*) {
        const PayloadCommonGoTradelane& wire = packet.m_Wire;
        GoTradelaneInfo info;
        info.objectID = wire.objectID;
        info.tradelaneRing1 = wire.tradelaneRing1;
        info.tradelaneRing2 = wire.tradelaneRing2;
        info.midLane = (wire.midLane != 0);
        info.Pad_0x0d[0] = 0;
        info.Pad_0x0d[1] = 0;
        info.Pad_0x0d[2] = 0;
        client->SendCommonGoTradeLane(1, info);
        return true;
    }

    // ===========================================================================
    // ch1 op 0x10 FLPACKET_COMMON_STOPTRADELANE -- sender 0x06d8bd10, receiver caseD_10.
    // Four arguments in, one dword out: see the note on PayloadCommonStopTradelane.
    // ===========================================================================
    bool MarshalStopTradelane(CCommonStopTradeLanePacket& packet,
                              const unsigned int* args, unsigned int argCount) {
        PayloadCommonStopTradelane wire;
        wire.shipID = args[1];
        wire.tradelaneRing1 = 0;   // retail never writes these two
        wire.tradelaneRing2 = 0;
        return RPCPayloadWrite(packet.m_Wire, wire);
    }

    bool DeliverStopTradelane(const CCommonStopTradeLanePacket& packet,
                              IClient* client, IChatClient*) {
        const PayloadCommonStopTradelane& wire = packet.m_Wire;
        client->SendCommonStopTradeLane(1, wire.shipID, wire.tradelaneRing1, wire.tradelaneRing2);
        return true;
    }

    // ===========================================================================
    // The buffer family. One marshaller pair, parameterised by whether retail copies and
    // whether the packet takes ownership (payload+0x08, see PayloadCommonBuffer).
    // ===========================================================================
    bool MarshalBufferCommon(PayloadCommonBuffer& payload, const unsigned int* args,
                             unsigned int argCount, bool copy, unsigned char owns) {
        PayloadCommonBuffer wire;
        wire.buffer = reinterpret_cast<void*>(args[1]);
        wire.size = args[2];
        wire.ownsBuffer = owns;
        wire.Pad_0x09[0] = 0;
        wire.Pad_0x09[1] = 0;
        wire.Pad_0x09[2] = 0;
        if (copy) {
            wire.buffer = RPCCopyIntoPacketBlock(reinterpret_cast<const void*>(args[1]), args[2]);
        }
        return RPCPayloadWrite(payload, wire);
    }

    // op 0x11 FLPACKET_COMMON_SET_WEAPON_GROUP -- sender 0x06d8b4f0, receiver caseD_11.
    // The one sender in the family that leaves payload+0x08 at zero.
    bool MarshalSetWeaponGroup(CCommonSetWeaponGroupPacket& packet,
                               const unsigned int* args, unsigned int argCount) {
        return MarshalBufferCommon(packet.m_Wire, args, argCount, false, 0);
    }
    bool DeliverSetWeaponGroup(const CCommonSetWeaponGroupPacket& packet,
                               IClient* client, IChatClient*) {
        const PayloadCommonBuffer& wire = packet.m_Wire;
        client->SendCommonSetWeaponGroup(1, static_cast<const unsigned char*>(wire.buffer), wire.size);
        return true;
    }

    // op 0x13 FLPACKET_COMMON_SET_VISITED_STATE -- sender 0x06d8b540, receiver caseD_13.
    // Stores the caller's pointer and sets the flag: the packet takes the caller's
    // operator-new block over. Same for 0x17, 0x19, 0x1c and 0x1a.
    bool MarshalSetVisitedState(CCommonSetVisitedStatePacket& packet,
                                const unsigned int* args, unsigned int argCount) {
        return MarshalBufferCommon(packet.m_Wire, args, argCount, false, 1);
    }
    bool DeliverSetVisitedState(const CCommonSetVisitedStatePacket& packet,
                                IClient* client, IChatClient*) {
        const PayloadCommonBuffer& wire = packet.m_Wire;
        client->SendCommonSetVisitedState(1, static_cast<unsigned char*>(wire.buffer), wire.size);
        return true;
    }

    // op 0x16 FLPACKET_COMMON_REQUEST_BEST_PATH -- sender 0x06d8b590, receiver caseD_16.
    // operator new(size) + copy: the packet owns the bytes.
    bool MarshalRequestBestPath(CCommonRequestBestPathPacket& packet,
                                const unsigned int* args, unsigned int argCount) {
        return MarshalBufferCommon(packet.m_Wire, args, argCount, true, 1);
    }
    bool DeliverRequestBestPath(const CCommonRequestBestPathPacket& packet,
                                IClient* client, IChatClient*) {
        const PayloadCommonBuffer& wire = packet.m_Wire;
        client->SendCommonRequestBestPath(1, static_cast<const unsigned char*>(wire.buffer), wire.size);
        return true;
    }

    // op 0x17 FLPACKET_COMMON_REQUEST_GROUP_POSITIONS -- sender 0x06d8b7a0, receiver caseD_17.
    bool MarshalRequestGroupPositions(CCommonRequestGroupPositionsPacket& packet,
                                      const unsigned int* args, unsigned int argCount) {
        return MarshalBufferCommon(packet.m_Wire, args, argCount, false, 1);
    }
    bool DeliverRequestGroupPositions(const CCommonRequestGroupPositionsPacket& packet,
                                      IClient* client, IChatClient*) {
        const PayloadCommonBuffer& wire = packet.m_Wire;
        client->SendCommonRequestGroupPositions(1, static_cast<unsigned char*>(wire.buffer), wire.size);
        return true;
    }

    // op 0x18 FLPACKET_COMMON_REQUEST_PLAYER_STATS -- sender 0x06d8b610, receiver caseD_18.
    // Same operator_new + copy as 0x16.
    bool MarshalRequestPlayerStats(CCommonRequestPlayerStatsPacket& packet,
                                   const unsigned int* args, unsigned int argCount) {
        return MarshalBufferCommon(packet.m_Wire, args, argCount, true, 1);
    }
    bool DeliverRequestPlayerStats(const CCommonRequestPlayerStatsPacket& packet,
                                   IClient* client, IChatClient*) {
        const PayloadCommonBuffer& wire = packet.m_Wire;
        client->SendCommonRequestPlayerStats(1, static_cast<const unsigned char*>(wire.buffer), wire.size);
        return true;
    }

    // op 0x19 FLPACKET_COMMON_SET_MISSION_LOG -- sender 0x06d8b7f0, receiver caseD_19.
    bool MarshalSetMissionLog(CCommonSetMissionLogPacket& packet, const unsigned int* args,
                              unsigned int argCount) {
        return MarshalBufferCommon(packet.m_Wire, args, argCount, false, 1);
    }
    bool DeliverSetMissionLog(const CCommonSetMissionLogPacket& packet,
                              IClient* client, IChatClient*) {
        const PayloadCommonBuffer& wire = packet.m_Wire;
        client->SendCommonSetMissionLog(1, static_cast<unsigned char*>(wire.buffer), wire.size);
        return true;
    }

    // op 0x1a FLPACKET_COMMON_REQUEST_RANK_LEVEL -- sender 0x06d8b890, receiver caseD_1a.
    bool MarshalRequestRankLevel(CCommonRequestRankLevelPacket& packet,
                                 const unsigned int* args, unsigned int argCount) {
        return MarshalBufferCommon(packet.m_Wire, args, argCount, false, 1);
    }
    bool DeliverRequestRankLevel(const CCommonRequestRankLevelPacket& packet,
                                 IClient* client, IChatClient*) {
        const PayloadCommonBuffer& wire = packet.m_Wire;
        client->SendCommonRequestRankLevel(1, static_cast<unsigned char*>(wire.buffer), wire.size);
        return true;
    }

    // op 0x1c FLPACKET_COMMON_SET_INTERFACE_STATE -- sender 0x06d8b840, receiver caseD_1c.
    bool MarshalSetInterfaceState(CCommonSetInterfaceStatePacket& packet,
                                  const unsigned int* args, unsigned int argCount) {
        return MarshalBufferCommon(packet.m_Wire, args, argCount, false, 1);
    }
    bool DeliverSetInterfaceState(const CCommonSetInterfaceStatePacket& packet,
                                  IClient* client, IChatClient*) {
        const PayloadCommonBuffer& wire = packet.m_Wire;
        client->SendCommonSetInterfaceState(1, static_cast<unsigned char*>(wire.buffer), wire.size);
        return true;
    }

    // ===========================================================================
    // ch1 op 0x12 FLPACKET_COMMON_PLAYER_TRADE -- eight senders, one sub-switch.
    //
    // The proxy hands us args[0] = the sub-type mask it is sending under, then the slot's own
    // arguments -- see CLocalClientProxy::SendTradePacket. That mirrors retail, where each of
    // the eight slots writes its own literal into payload+0x00.
    // ===========================================================================
    bool MarshalPlayerTrade(CCommonPlayerTradePacket& packet,
                            const unsigned int* args, unsigned int argCount) {
        PayloadCommonPlayerTrade wire;
        wire.subType = args[0];
        wire.reason = 0;
        wire.shipID = 0;
        wire.money = 0;
        wire.accepted = 0;
        wire.Pad_0x11[0] = 0;
        wire.Pad_0x11[1] = 0;
        wire.Pad_0x11[2] = 0;
        // The rest is what the packet constructor FUN_06d9bad0 leaves for the fields a sub-type
        // does not write: +0x14 = 0xffffffff, +0x18 / +0x1c = 0. So sub-types
        // 1/2/4/0x20/0x40/0x80 ship equipArchID -1, not 0. The word at +0x20 is not seeded at all
        // (operator new residue in retail); zero here.
        wire.equipArchID = 0xffffffff;
        wire.equipCount = 0;
        wire.equipStatus = 0.0f;
        wire.equipID = 0;
        wire.Pad_0x22 = 0;

        // args[1] is every sender's 2nd explicit argument, args[2] the 3rd where there is one.
        // Both senders always hand over a zero-filled array of at least three
        // (SendTradePacket's marshalled[4], RPCSendTradeToServer's args[3]).
        const unsigned int a1 = args[1];
        const unsigned int a2 = args[2];

        switch (wire.subType) {
        case PLAYER_TRADE_INITIATE_TRADE:   // 0x06d8b8e0 InitiateTrade-shaped
        case PLAYER_TRADE_REQUEST_TRADE:   // 0x06d8bb10
        case PLAYER_TRADE_STOP_TRADE_REQUEST:   // 0x06d8bb60
            wire.shipID = a1;
            break;
        case PLAYER_TRADE_TERMINATE_TRADE:   // 0x06d8b980
            wire.reason = a1;
            break;
        case PLAYER_TRADE_SET_TRADE_MONEY:   // 0x06d8b9d0
            wire.shipID = a1;
            wire.money = a2;
            break;
        case PLAYER_TRADE_ACCEPT_TRADE:   // 0x06d8b930
            wire.shipID = a1;
            wire.accepted = (unsigned char)(a2 & 0xff);
            break;
        case PLAYER_TRADE_ADD_TRADE_EQUIP:   // 0x06d8ba20 -- EquipDesc, status included
        case PLAYER_TRADE_DEL_TRADE_EQUIP: { // 0x06d8baa0 -- EquipDesc, status NOT written
            // Direct loads off the caller's EquipDesc (+0x04, +0x14, float +0x10, word +0x02);
            // 0x10 skips the float.
            wire.shipID = a1;
            const EquipDesc* desc = reinterpret_cast<const EquipDesc*>(a2);
            wire.equipArchID = desc->m_ArchID;
            wire.equipCount = (unsigned int)desc->m_Count;
            wire.equipID = desc->m_ID;
            if (wire.subType == PLAYER_TRADE_ADD_TRADE_EQUIP) {
                wire.equipStatus = desc->m_Health;
            }
            break;
        }
        default:
            return false;
        }
        return RPCPayloadWrite(packet.m_Wire, wire);
    }

    bool DeliverPlayerTrade(const CCommonPlayerTradePacket& packet, IClient* client,
                            IChatClient*) {
        const PayloadCommonPlayerTrade& wire = packet.m_Wire;
        switch (wire.subType) {
        case PLAYER_TRADE_INITIATE_TRADE:
            client->SendCommonPlayerTradeInitiateTrade(1, wire.shipID);
            return true;
        case PLAYER_TRADE_TERMINATE_TRADE:
            client->SendCommonPlayerTradeTerminateTrade(1, (int)wire.reason);
            return true;
        case PLAYER_TRADE_SET_TRADE_MONEY:
            client->SendCommonPlayerTradeSetTradeMoney(1, wire.shipID, wire.money);
            return true;
        case PLAYER_TRADE_ADD_TRADE_EQUIP: {
            // caseD_8 0x06d837df: EquipDesc::EquipDesc(), then set_arch_id(+0x34),
            // set_count(+0x38), set_status(+0x3c), set_id(word +0x40), then IClient+0x1a4.
            EquipDesc desc;
            desc.SetArchID(wire.equipArchID);
            desc.SetCount((int)wire.equipCount);
            desc.SetStatus(wire.equipStatus);
            desc.SetID(wire.equipID);
            client->SendCommonPlayerTradeAddTradeEquip(1, wire.shipID, desc);
            return true;
        }
        case PLAYER_TRADE_DEL_TRADE_EQUIP: {
            // caseD_10 0x06d83842: the same without set_status, so Health keeps the ctor's
            // default; then IClient+0x1a8.
            EquipDesc desc;
            desc.SetArchID(wire.equipArchID);
            desc.SetCount((int)wire.equipCount);
            desc.SetID(wire.equipID);
            client->SendCommonPlayerTradeDelTradeEquip(1, wire.shipID, desc);
            return true;
        }
        case PLAYER_TRADE_REQUEST_TRADE:
            client->SendCommonPlayerTradeRequestTrade(1, wire.shipID);
            return true;
        case PLAYER_TRADE_ACCEPT_TRADE:
            // The byte goes out zero-extended; the sender only ever stored a bool's 0/1.
            client->SendCommonPlayerTradeAcceptTrade(1, wire.shipID, wire.accepted != 0);
            return true;
        case PLAYER_TRADE_STOP_TRADE_REQUEST:
            client->SendCommonPlayerTradeStopTradeRequest(1, wire.shipID);
            return true;
        default:
            // Retail's sub-switch has no default: anything else falls out and the packet dies.
            return false;
        }
    }

    // ===========================================================================
    // ch1 op 0x14 FLPACKET_COMMON_JETTISONCARGO -- sender 0x06d8bdb0, receiver caseD_14.
    // Argument struct = XJettisonCargo (§3.8).
    // ===========================================================================
    bool MarshalJettisonCargo(CCommonJettisonCargoPacket& packet,
                              const unsigned int* args, unsigned int argCount) {
        const JettisonCargoInfo* info = reinterpret_cast<const JettisonCargoInfo*>(args[1]);
        PayloadCommonJettisonCargo wire;
        wire.objectID = info->objectID;
        wire.itemID = info->itemID;
        wire.Pad_0x06 = 0;
        wire.count = info->count;
        return RPCPayloadWrite(packet.m_Wire, wire);
    }

    bool DeliverJettisonCargo(const CCommonJettisonCargoPacket& packet,
                              IClient* client, IChatClient*) {
        const PayloadCommonJettisonCargo& wire = packet.m_Wire;
        JettisonCargoInfo info;
        info.objectID = wire.objectID;
        info.itemID = wire.itemID;
        info.Pad_0x06 = 0;
        info.count = wire.count;
        client->SendCommonJettisonCargo(1, info);
        return true;
    }

    // ===========================================================================
    // ch1 op 0x15 FLPACKET_COMMON_ACTIVATETHRUSTERS -- sender 0x06d8bc60, receiver caseD_15.
    // Argument struct = XActivateThrusters (§3.4).
    // ===========================================================================
    bool MarshalActivateThrusters(CCommonActivateThrustersPacket& packet,
                                  const unsigned int* args, unsigned int argCount) {
        const ActivateThrustersInfo* info = reinterpret_cast<const ActivateThrustersInfo*>(args[1]);
        PayloadCommonActivateThrusters wire;
        wire.objectID = info->objectID;
        wire.activate = info->activate ? 1u : 0u;
        wire.Pad_0x05[0] = 0;
        wire.Pad_0x05[1] = 0;
        wire.Pad_0x05[2] = 0;
        return RPCPayloadWrite(packet.m_Wire, wire);
    }

    bool DeliverActivateThrusters(const CCommonActivateThrustersPacket& packet,
                                  IClient* client, IChatClient*) {
        const PayloadCommonActivateThrusters& wire = packet.m_Wire;
        ActivateThrustersInfo info;
        info.objectID = wire.objectID;
        info.activate = (wire.activate != 0);   // retail: SETNZ on packet+0x24
        info.Pad_0x05[0] = 0;
        info.Pad_0x05[1] = 0;
        info.Pad_0x05[2] = 0;
        client->SendCommonActivateThrusters(1, info);
        return true;
    }

    // ===========================================================================
    // ch1 op 0x1b FLPACKET_COMMON_POP_UP_DIALOG -- sender 0x06d8b690 (IClient+0x17c,
    // RET 0x10), receiver caseD_1b at 0x06d835e3 -> IClient vtable +0x17c.
    //
    // Both FmtStrs are flattened through the COMMON.DLL exports (see the flattened-FmtStr
    // section in Payloads.h). The inlined size loop at 0x06d8b6d0 costs 0x17 for tag 0x4e
    // and 7 for every other tag.
    //
    // Arguments: args[0] session id (never serialized), args[1]/args[2] FmtStr*, args[3] the
    // dword at packet+0x30.
    // ===========================================================================
    bool MarshalPopUpDialog(CCommonPopUpDialogPacket& packet,
                            const unsigned int* args, unsigned int argCount) {
        const FmtStr* sourceA = reinterpret_cast<const FmtStr*>(args[1]);
        const FmtStr* sourceB = reinterpret_cast<const FmtStr*>(args[2]);
        PayloadCommonPopUpDialog wire;
        wire.sizeA = 0;
        wire.sizeB = 0;
        wire.bufferA = RPCFlattenFmtStr(*sourceA, wire.sizeA);
        wire.bufferB = RPCFlattenFmtStr(*sourceB, wire.sizeB);
        wire.buttons = args[3];
        return RPCPayloadWrite(packet.m_Wire, wire);
    }

    bool DeliverPopUpDialog(const CCommonPopUpDialogPacket& packet, IClient* client,
                            IChatClient*) {
        const PayloadCommonPopUpDialog& wire = packet.m_Wire;
        FmtStr textA;
        FmtStr textB;
        RPCUnflattenFmtStr(textA, wire.bufferA, wire.sizeA);
        RPCUnflattenFmtStr(textB, wire.bufferB, wire.sizeB);
        client->SendCommonPopUpDialog(1, textA, textB, wire.buttons);
        return true;
    }

    // ===========================================================================
    // ch1 op 0x1d FLPACKET_COMMON_TRACTOROBJECTS -- sender 0x06d8be10, receiver caseD_1d.
    // Argument struct = XTractorObjects (§3.6).
    // ===========================================================================
    bool MarshalTractorObjects(CCommonTractorObjectsPacket& packet,
                               const unsigned int* args, unsigned int argCount) {
        const TractorObjectsInfo* info = reinterpret_cast<const TractorObjectsInfo*>(args[1]);
        PayloadCommonTractorObjects wire;
        wire.objectID = info->objectID;
        wire.tractorEquipID = info->tractorEquipID;
        wire.Pad_0x06 = 0;
        wire.targetIDs.m_AllocPad = 0;
        wire.targetIDs.Pad_0x01[0] = 0;
        wire.targetIDs.Pad_0x01[1] = 0;
        wire.targetIDs.Pad_0x01[2] = 0;
        wire.targetIDs.m_Begin = nullptr;
        wire.targetIDs.m_End = nullptr;
        wire.targetIDs.m_Cap = nullptr;

        const unsigned int count = (unsigned int)info->targetIDs.size();
        if (count != 0) {
            // The inlined vector operator=: an untested allocation.
            unsigned int* block = static_cast<unsigned int*>(
                RPCCopyIntoPacketBlock(info->targetIDs.data(), count * 4));
            wire.targetIDs.m_Begin = block;
            wire.targetIDs.m_End = block + count;
            wire.targetIDs.m_Cap = block + count;
        }
        return RPCPayloadWrite(packet.m_Wire, wire);
    }

    // caseD_1d 0x06d8326a: a local XTractorObjects; +0x00 and the word +0x04 from the payload,
    // then the inlined vector<uint> operator= from payload+0x08 (an empty source leaves it
    // empty, otherwise one block of count*4 bytes holds a COPY). IClient slot 5 gets
    // (1, &local); FUN_06d851d0, the vector destructor, frees the copy.
    bool DeliverTractorObjects(const CCommonTractorObjectsPacket& packet,
                               IClient* client, IChatClient*) {
        const PayloadCommonTractorObjects& wire = packet.m_Wire;
        TractorObjectsInfo info;
        info.objectID = wire.objectID;
        info.tractorEquipID = wire.tractorEquipID;
        info.Pad_0x06 = 0;
        const unsigned int count = wire.targetIDs.Count();
        if (count != 0) {
            info.targetIDs.assign(wire.targetIDs.m_Begin, wire.targetIDs.m_End);
        }
        client->SendCommonTractorObjects(1, info);
        return true;
    }
} // namespace

// ===========================================================================
// The table. Order follows the opcode, not the retail registrator's order.
// ===========================================================================
const RPCPayloadCodec g_CommonPacketCodecs[] = {
    { PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_UPDATEOBJECT), "FLPACKET_COMMON_UPDATEOBJECT",             0x2c,
      RPCMarshalAs<MarshalUpdateObject>,          RPCDeliverAs<DeliverUpdateObject> },
    { PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_FIREWEAPON), "FLPACKET_COMMON_FIREWEAPON",               0x20,
      RPCMarshalAs<MarshalFireWeapon>,            RPCDeliverAs<DeliverFireWeapon> },
    { PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SETTARGET), "FLPACKET_COMMON_SETTARGET",                0x0c,
      RPCMarshalAs<MarshalSetTarget>,             RPCDeliverAs<DeliverSetTarget> },
    { PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_CHATMSG), "FLPACKET_COMMON_CHATMSG",                  0x10,
      RPCMarshalAs<MarshalChatMsg>,               RPCDeliverAs<DeliverChatMsg> },
    { PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_ACTIVATEEQUIP), "FLPACKET_COMMON_ACTIVATEEQUIP",            0x08,
      RPCMarshalAs<MarshalActivateEquip>,         RPCDeliverAs<DeliverActivateEquip> },
    { PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_ACTIVATECRUISE), "FLPACKET_COMMON_ACTIVATECRUISE",           0x08,
      RPCMarshalAs<MarshalActivateCruise>,        RPCDeliverAs<DeliverActivateCruise> },
    { PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_GOTRADELANE), "FLPACKET_COMMON_GOTRADELANE",              0x10,
      RPCMarshalAs<MarshalGoTradelane>,           RPCDeliverAs<DeliverGoTradelane> },
    { PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_STOPTRADELANE), "FLPACKET_COMMON_STOPTRADELANE",            0x0c,
      RPCMarshalAs<MarshalStopTradelane>,         RPCDeliverAs<DeliverStopTradelane> },
    { PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SET_WEAPON_GROUP), "FLPACKET_COMMON_SET_WEAPON_GROUP",         0x0c,
      RPCMarshalAs<MarshalSetWeaponGroup>,        RPCDeliverAs<DeliverSetWeaponGroup> },
    { PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_PLAYER_TRADE), "FLPACKET_COMMON_PLAYER_TRADE",             0x24,
      RPCMarshalAs<MarshalPlayerTrade>,           RPCDeliverAs<DeliverPlayerTrade> },
    { PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SET_VISITED_STATE), "FLPACKET_COMMON_SET_VISITED_STATE",        0x0c,
      RPCMarshalAs<MarshalSetVisitedState>,       RPCDeliverAs<DeliverSetVisitedState> },
    { PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_JETTISONCARGO), "FLPACKET_COMMON_JETTISONCARGO",            0x0c,
      RPCMarshalAs<MarshalJettisonCargo>,         RPCDeliverAs<DeliverJettisonCargo> },
    { PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_ACTIVATETHRUSTERS), "FLPACKET_COMMON_ACTIVATETHRUSTERS",        0x08,
      RPCMarshalAs<MarshalActivateThrusters>,     RPCDeliverAs<DeliverActivateThrusters> },
    { PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_REQUEST_BEST_PATH), "FLPACKET_COMMON_REQUEST_BEST_PATH",        0x0c,
      RPCMarshalAs<MarshalRequestBestPath>,       RPCDeliverAs<DeliverRequestBestPath> },
    { PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_REQUEST_GROUP_POSITIONS), "FLPACKET_COMMON_REQUEST_GROUP_POSITIONS",  0x0c,
      RPCMarshalAs<MarshalRequestGroupPositions>, RPCDeliverAs<DeliverRequestGroupPositions> },
    { PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_REQUEST_PLAYER_STATS), "FLPACKET_COMMON_REQUEST_PLAYER_STATS",     0x0c,
      RPCMarshalAs<MarshalRequestPlayerStats>,    RPCDeliverAs<DeliverRequestPlayerStats> },
    { PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SET_MISSION_LOG), "FLPACKET_COMMON_SET_MISSION_LOG",          0x0c,
      RPCMarshalAs<MarshalSetMissionLog>,         RPCDeliverAs<DeliverSetMissionLog> },
    { PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_REQUEST_RANK_LEVEL), "FLPACKET_COMMON_REQUEST_RANK_LEVEL",       0x0c,
      RPCMarshalAs<MarshalRequestRankLevel>,      RPCDeliverAs<DeliverRequestRankLevel> },
    { PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_POP_UP_DIALOG), "FLPACKET_COMMON_POP_UP_DIALOG",            0x14,
      RPCMarshalAs<MarshalPopUpDialog>,           RPCDeliverAs<DeliverPopUpDialog> },
    { PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SET_INTERFACE_STATE), "FLPACKET_COMMON_SET_INTERFACE_STATE",      0x0c,
      RPCMarshalAs<MarshalSetInterfaceState>,     RPCDeliverAs<DeliverSetInterfaceState> },
    { PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_TRACTOROBJECTS), "FLPACKET_COMMON_TRACTOROBJECTS",           0x18,
      RPCMarshalAs<MarshalTractorObjects>,        RPCDeliverAs<DeliverTractorObjects> },
};

const unsigned int COMMON_PACKET_CODEC_COUNT =
    (unsigned int)(sizeof(g_CommonPacketCodecs) / sizeof(g_CommonPacketCodecs[0]));

extern "C" __declspec(dllexport) const RPCPayloadCodec* RPCFindPayloadCodec(unsigned int channel, unsigned int opcode) {
    if (channel == PACKET_CHANNEL_COMMON) {
        for (unsigned int i = 0; i < COMMON_PACKET_CODEC_COUNT; ++i) {
            if (g_CommonPacketCodecs[i].opcode == (unsigned short)opcode) {
                return &g_CommonPacketCodecs[i];
            }
        }
        return nullptr;
    }
    if (channel == PACKET_CHANNEL_SERVER) {
        // g_ServerPacketCodecs lives in src/Network/RPCLocal/PayloadChannel2.cpp.
        for (unsigned int i = 0; i < SERVER_PACKET_CODEC_COUNT; ++i) {
            if (g_ServerPacketCodecs[i].opcode == (unsigned short)opcode) {
                return &g_ServerPacketCodecs[i];
            }
        }
        return nullptr;
    }
    // Channel 3 (client -> server) delivers to IServer, not IClient: see RPCFindServerBoundCodec
    // in src/Network/RPCLocal/PayloadChannel3.cpp.
    return nullptr;
}
