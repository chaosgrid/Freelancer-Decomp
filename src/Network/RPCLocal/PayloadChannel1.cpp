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
        wire.State = info->State;
        wire.Pad_0x01[0] = 0;
        wire.Pad_0x01[1] = 0;
        wire.Pad_0x01[2] = 0;
        wire.ObjectID = info->ObjectID;
        wire.Position = info->Position;
        wire.Orientation = info->Orientation;
        wire.Timestamp = info->Timestamp;
        wire.Throttle = info->Throttle;
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverUpdateObject(const CCommonUpdateObjectPacket& packet, IClient* client,
                             IChatClient*) {
        const PayloadCommonUpdateObject& wire = packet.Wire;
        CommonUpdateObjectInfo info;
        info.ObjectID = wire.ObjectID;
        info.Orientation = wire.Orientation;
        info.Position = wire.Position;
        info.Timestamp = wire.Timestamp;
        info.Throttle = wire.Throttle;
        info.State = wire.State;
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
        wire.ObjectID = info->ObjectID;
        wire.TargetPos = info->TargetPos;
        wire.Hardpoints.AllocPad = 0;
        wire.Hardpoints.Pad_0x01[0] = 0;
        wire.Hardpoints.Pad_0x01[1] = 0;
        wire.Hardpoints.Pad_0x01[2] = 0;
        wire.Hardpoints.Begin = nullptr;
        wire.Hardpoints.End = nullptr;
        wire.Hardpoints.Cap = nullptr;

        // Retail's `(last - first) >> 1` element count, then a word-by-word copy into a block
        // the packet keeps. std::vector::size() is the same arithmetic, data() its _First.
        const unsigned int count = (unsigned int)info->Hardpoints.size();
        if (count != 0) {
            // The inlined vector operator=: an empty destination gets an untested allocation
            // and the elements copied in.
            unsigned short* block = static_cast<unsigned short*>(
                RPCCopyIntoPacketBlock(info->Hardpoints.data(), count * 2));
            wire.Hardpoints.Begin = block;
            wire.Hardpoints.End = block + count;
            wire.Hardpoints.Cap = block + count;
        }
        return RPCPayloadWrite(packet.Wire, wire);
    }

    // caseD_2 0x06d833c9: a local XFireWeaponInfo; +0x00..+0x0c copied from the payload, then
    // the inlined vector operator= from payload+0x10 (an empty source leaves the local empty,
    // otherwise one block of count*2 bytes holds a COPY). IClient slot 0 gets (1, &local);
    // the local vector's destructor frees the copy.
    bool DeliverFireWeapon(const CCommonFireWeaponPacket& packet, IClient* client,
                           IChatClient*) {
        const PayloadCommonFireWeapon& wire = packet.Wire;
        FireWeaponInfo info;
        info.ObjectID = wire.ObjectID;
        info.TargetPos = wire.TargetPos;
        const unsigned int count = wire.Hardpoints.Count();
        if (count != 0) {
            info.Hardpoints.assign(wire.Hardpoints.Begin, wire.Hardpoints.Begin + count);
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
        wire.ObjectID = info->ObjectID;
        wire.TargetObjectID = info->TargetObjectID;
        wire.SubObjID = info->SubObjID;
        wire.TargetSubObjID = info->TargetSubObjID;
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverSetTarget(const CCommonSetTargetPacket& packet, IClient* client,
                          IChatClient*) {
        const PayloadCommonSetTarget& wire = packet.Wire;
        SetTargetInfo info;
        info.ObjectID = wire.ObjectID;
        info.SubObjID = wire.SubObjID;
        info.Pad_0x06 = 0;
        info.TargetObjectID = wire.TargetObjectID;
        info.TargetSubObjID = wire.TargetSubObjID;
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
        wire.TargetID = args[0];
        wire.SenderID = args[1];
        // Retail: `if (buffer != 0 && size != 0) { new(size); memcpy } else { size = 0; buffer = 0 }`.
        wire.Size = 0;
        wire.Buffer = nullptr;
        const unsigned int size = args[2];
        void* source = reinterpret_cast<void*>(args[3]);
        if (source != nullptr && size != 0) {
            wire.Size = size;
            wire.Buffer = RPCCopyIntoPacketBlock(source, size);
        }
        return RPCPayloadWrite(packet.Wire, wire);
    }

    // caseD_5 0x06d83900: DAT_06dbbcd4 is read untested -- no null test here either. The
    // first argument is a 4-byte stack struct, word 1 then two zero bytes, i.e. the dword 1.
    bool DeliverChatMsg(const CCommonChatMsgPacket& packet, IClient*,
                        IChatClient* chatClient) {
        const PayloadCommonChatMsg& wire = packet.Wire;
        // Retail pushes the payload's +0x04, +0x08 and +0x0c and a literal 1 -- payload+0x00
        // is written by the sender and then never read.
        chatClient->SendCommonChatMsg(ChatID(1), ChatID(wire.SenderID), wire.Size, wire.Buffer);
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
        wire.ObjectID = info->ObjectID;
        wire.Activate = info->Activate ? 1u : 0u;
        wire.Pad_0x05 = 0;
        wire.EquipID = info->EquipID;
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverActivateEquip(const CCommonActivateEquipPacket& packet,
                              IClient* client, IChatClient*) {
        const PayloadCommonActivateEquip& wire = packet.Wire;
        ActivateEquipInfo info;
        info.ObjectID = wire.ObjectID;
        info.EquipID = wire.EquipID;
        info.Activate = (wire.Activate != 0);   // retail: `param_1[0x24] != 0`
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
        wire.ObjectID = info->ObjectID;
        wire.Activate = info->Activate ? 1u : 0u;
        wire.DisruptCruise = info->DisruptCruise;
        wire.Pad_0x06[0] = 0;
        wire.Pad_0x06[1] = 0;
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverActivateCruise(const CCommonActivateCruisePacket& packet,
                               IClient* client, IChatClient*) {
        const PayloadCommonActivateCruise& wire = packet.Wire;
        ActivateCruiseInfo info;
        info.ObjectID = wire.ObjectID;
        info.Activate = (wire.Activate != 0);
        info.DisruptCruise = (wire.DisruptCruise != 0) ? 1u : 0u;   // retail: `param_1[0x25] != 0`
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
        wire.ObjectID = info->ObjectID;
        wire.TradelaneRing1 = info->TradelaneRing1;
        wire.TradelaneRing2 = info->TradelaneRing2;
        wire.MidLane = info->MidLane ? 1u : 0u;
        wire.Pad_0x0d[0] = 0;
        wire.Pad_0x0d[1] = 0;
        wire.Pad_0x0d[2] = 0;
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverGoTradelane(const CCommonGoTradeLanePacket& packet, IClient* client,
                            IChatClient*) {
        const PayloadCommonGoTradelane& wire = packet.Wire;
        GoTradelaneInfo info;
        info.ObjectID = wire.ObjectID;
        info.TradelaneRing1 = wire.TradelaneRing1;
        info.TradelaneRing2 = wire.TradelaneRing2;
        info.MidLane = (wire.MidLane != 0);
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
        wire.ShipID = args[1];
        wire.TradelaneRing1 = 0;   // retail never writes these two
        wire.TradelaneRing2 = 0;
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverStopTradelane(const CCommonStopTradeLanePacket& packet,
                              IClient* client, IChatClient*) {
        const PayloadCommonStopTradelane& wire = packet.Wire;
        client->SendCommonStopTradeLane(1, wire.ShipID, wire.TradelaneRing1, wire.TradelaneRing2);
        return true;
    }

    // ===========================================================================
    // The buffer family. One marshaller pair, parameterised by whether retail copies and
    // whether the packet takes ownership (payload+0x08, see PayloadCommonBuffer).
    // ===========================================================================
    bool MarshalBufferCommon(PayloadCommonBuffer& payload, const unsigned int* args,
                             unsigned int argCount, bool copy, unsigned char owns) {
        PayloadCommonBuffer wire;
        wire.Buffer = reinterpret_cast<void*>(args[1]);
        wire.Size = args[2];
        wire.OwnsBuffer = owns;
        wire.Pad_0x09[0] = 0;
        wire.Pad_0x09[1] = 0;
        wire.Pad_0x09[2] = 0;
        if (copy) {
            wire.Buffer = RPCCopyIntoPacketBlock(reinterpret_cast<const void*>(args[1]), args[2]);
        }
        return RPCPayloadWrite(payload, wire);
    }

    // op 0x11 FLPACKET_COMMON_SET_WEAPON_GROUP -- sender 0x06d8b4f0, receiver caseD_11.
    // The one sender in the family that leaves payload+0x08 at zero.
    bool MarshalSetWeaponGroup(CCommonSetWeaponGroupPacket& packet,
                               const unsigned int* args, unsigned int argCount) {
        return MarshalBufferCommon(packet.Wire, args, argCount, false, 0);
    }
    bool DeliverSetWeaponGroup(const CCommonSetWeaponGroupPacket& packet,
                               IClient* client, IChatClient*) {
        const PayloadCommonBuffer& wire = packet.Wire;
        client->SendCommonSetWeaponGroup(1, static_cast<const unsigned char*>(wire.Buffer), wire.Size);
        return true;
    }

    // op 0x13 FLPACKET_COMMON_SET_VISITED_STATE -- sender 0x06d8b540, receiver caseD_13.
    // Stores the caller's pointer and sets the flag: the packet takes the caller's
    // operator-new block over. Same for 0x17, 0x19, 0x1c and 0x1a.
    bool MarshalSetVisitedState(CCommonSetVisitedStatePacket& packet,
                                const unsigned int* args, unsigned int argCount) {
        return MarshalBufferCommon(packet.Wire, args, argCount, false, 1);
    }
    bool DeliverSetVisitedState(const CCommonSetVisitedStatePacket& packet,
                                IClient* client, IChatClient*) {
        const PayloadCommonBuffer& wire = packet.Wire;
        client->SendCommonSetVisitedState(1, static_cast<unsigned char*>(wire.Buffer), wire.Size);
        return true;
    }

    // op 0x16 FLPACKET_COMMON_REQUEST_BEST_PATH -- sender 0x06d8b590, receiver caseD_16.
    // operator new(size) + copy: the packet owns the bytes.
    bool MarshalRequestBestPath(CCommonRequestBestPathPacket& packet,
                                const unsigned int* args, unsigned int argCount) {
        return MarshalBufferCommon(packet.Wire, args, argCount, true, 1);
    }
    bool DeliverRequestBestPath(const CCommonRequestBestPathPacket& packet,
                                IClient* client, IChatClient*) {
        const PayloadCommonBuffer& wire = packet.Wire;
        client->SendCommonRequestBestPath(1, static_cast<const unsigned char*>(wire.Buffer), wire.Size);
        return true;
    }

    // op 0x17 FLPACKET_COMMON_REQUEST_GROUP_POSITIONS -- sender 0x06d8b7a0, receiver caseD_17.
    bool MarshalRequestGroupPositions(CCommonRequestGroupPositionsPacket& packet,
                                      const unsigned int* args, unsigned int argCount) {
        return MarshalBufferCommon(packet.Wire, args, argCount, false, 1);
    }
    bool DeliverRequestGroupPositions(const CCommonRequestGroupPositionsPacket& packet,
                                      IClient* client, IChatClient*) {
        const PayloadCommonBuffer& wire = packet.Wire;
        client->SendCommonRequestGroupPositions(1, static_cast<unsigned char*>(wire.Buffer), wire.Size);
        return true;
    }

    // op 0x18 FLPACKET_COMMON_REQUEST_PLAYER_STATS -- sender 0x06d8b610, receiver caseD_18.
    // Same operator_new + copy as 0x16.
    bool MarshalRequestPlayerStats(CCommonRequestPlayerStatsPacket& packet,
                                   const unsigned int* args, unsigned int argCount) {
        return MarshalBufferCommon(packet.Wire, args, argCount, true, 1);
    }
    bool DeliverRequestPlayerStats(const CCommonRequestPlayerStatsPacket& packet,
                                   IClient* client, IChatClient*) {
        const PayloadCommonBuffer& wire = packet.Wire;
        client->SendCommonRequestPlayerStats(1, static_cast<const unsigned char*>(wire.Buffer), wire.Size);
        return true;
    }

    // op 0x19 FLPACKET_COMMON_SET_MISSION_LOG -- sender 0x06d8b7f0, receiver caseD_19.
    bool MarshalSetMissionLog(CCommonSetMissionLogPacket& packet, const unsigned int* args,
                              unsigned int argCount) {
        return MarshalBufferCommon(packet.Wire, args, argCount, false, 1);
    }
    bool DeliverSetMissionLog(const CCommonSetMissionLogPacket& packet,
                              IClient* client, IChatClient*) {
        const PayloadCommonBuffer& wire = packet.Wire;
        client->SendCommonSetMissionLog(1, static_cast<unsigned char*>(wire.Buffer), wire.Size);
        return true;
    }

    // op 0x1a FLPACKET_COMMON_REQUEST_RANK_LEVEL -- sender 0x06d8b890, receiver caseD_1a.
    bool MarshalRequestRankLevel(CCommonRequestRankLevelPacket& packet,
                                 const unsigned int* args, unsigned int argCount) {
        return MarshalBufferCommon(packet.Wire, args, argCount, false, 1);
    }
    bool DeliverRequestRankLevel(const CCommonRequestRankLevelPacket& packet,
                                 IClient* client, IChatClient*) {
        const PayloadCommonBuffer& wire = packet.Wire;
        client->SendCommonRequestRankLevel(1, static_cast<unsigned char*>(wire.Buffer), wire.Size);
        return true;
    }

    // op 0x1c FLPACKET_COMMON_SET_INTERFACE_STATE -- sender 0x06d8b840, receiver caseD_1c.
    bool MarshalSetInterfaceState(CCommonSetInterfaceStatePacket& packet,
                                  const unsigned int* args, unsigned int argCount) {
        return MarshalBufferCommon(packet.Wire, args, argCount, false, 1);
    }
    bool DeliverSetInterfaceState(const CCommonSetInterfaceStatePacket& packet,
                                  IClient* client, IChatClient*) {
        const PayloadCommonBuffer& wire = packet.Wire;
        client->SendCommonSetInterfaceState(1, static_cast<unsigned char*>(wire.Buffer), wire.Size);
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
        wire.SubType = args[0];
        wire.Reason = 0;
        wire.ShipID = 0;
        wire.Money = 0;
        wire.Accepted = 0;
        wire.Pad_0x11[0] = 0;
        wire.Pad_0x11[1] = 0;
        wire.Pad_0x11[2] = 0;
        // The rest is what the packet constructor FUN_06d9bad0 leaves for the fields a sub-type
        // does not write: +0x14 = 0xffffffff, +0x18 / +0x1c = 0. So sub-types
        // 1/2/4/0x20/0x40/0x80 ship equipArchID -1, not 0. The word at +0x20 is not seeded at all
        // (operator new residue in retail); zero here.
        wire.EquipArchID = 0xffffffff;
        wire.EquipCount = 0;
        wire.EquipStatus = 0.0f;
        wire.EquipID = 0;
        wire.Pad_0x22 = 0;

        // args[1] is every sender's 2nd explicit argument, args[2] the 3rd where there is one.
        // Both senders always hand over a zero-filled array of at least three
        // (SendTradePacket's marshalled[4], RPCSendTradeToServer's args[3]).
        const unsigned int a1 = args[1];
        const unsigned int a2 = args[2];

        switch (wire.SubType) {
        case PLAYER_TRADE_INITIATE_TRADE:   // 0x06d8b8e0 InitiateTrade-shaped
        case PLAYER_TRADE_REQUEST_TRADE:   // 0x06d8bb10
        case PLAYER_TRADE_STOP_TRADE_REQUEST:   // 0x06d8bb60
            wire.ShipID = a1;
            break;
        case PLAYER_TRADE_TERMINATE_TRADE:   // 0x06d8b980
            wire.Reason = a1;
            break;
        case PLAYER_TRADE_SET_TRADE_MONEY:   // 0x06d8b9d0
            wire.ShipID = a1;
            wire.Money = a2;
            break;
        case PLAYER_TRADE_ACCEPT_TRADE:   // 0x06d8b930
            wire.ShipID = a1;
            wire.Accepted = (unsigned char)(a2 & 0xff);
            break;
        case PLAYER_TRADE_ADD_TRADE_EQUIP:   // 0x06d8ba20 -- EquipDesc, status included
        case PLAYER_TRADE_DEL_TRADE_EQUIP: { // 0x06d8baa0 -- EquipDesc, status NOT written
            // Direct loads off the caller's EquipDesc (+0x04, +0x14, float +0x10, word +0x02);
            // 0x10 skips the float.
            wire.ShipID = a1;
            const EquipDesc* desc = reinterpret_cast<const EquipDesc*>(a2);
            wire.EquipArchID = desc->ArchID;
            wire.EquipCount = (unsigned int)desc->Count;
            wire.EquipID = desc->ID;
            if (wire.SubType == PLAYER_TRADE_ADD_TRADE_EQUIP) {
                wire.EquipStatus = desc->Health;
            }
            break;
        }
        default:
            return false;
        }
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverPlayerTrade(const CCommonPlayerTradePacket& packet, IClient* client,
                            IChatClient*) {
        const PayloadCommonPlayerTrade& wire = packet.Wire;
        switch (wire.SubType) {
        case PLAYER_TRADE_INITIATE_TRADE:
            client->SendCommonPlayerTradeInitiateTrade(1, wire.ShipID);
            return true;
        case PLAYER_TRADE_TERMINATE_TRADE:
            client->SendCommonPlayerTradeTerminateTrade(1, (int)wire.Reason);
            return true;
        case PLAYER_TRADE_SET_TRADE_MONEY:
            client->SendCommonPlayerTradeSetTradeMoney(1, wire.ShipID, wire.Money);
            return true;
        case PLAYER_TRADE_ADD_TRADE_EQUIP: {
            // caseD_8 0x06d837df: EquipDesc::EquipDesc(), then set_arch_id(+0x34),
            // set_count(+0x38), set_status(+0x3c), set_id(word +0x40), then IClient+0x1a4.
            EquipDesc desc;
            desc.SetArchID(wire.EquipArchID);
            desc.SetCount((int)wire.EquipCount);
            desc.SetStatus(wire.EquipStatus);
            desc.SetID(wire.EquipID);
            client->SendCommonPlayerTradeAddTradeEquip(1, wire.ShipID, desc);
            return true;
        }
        case PLAYER_TRADE_DEL_TRADE_EQUIP: {
            // caseD_10 0x06d83842: the same without set_status, so Health keeps the ctor's
            // default; then IClient+0x1a8.
            EquipDesc desc;
            desc.SetArchID(wire.EquipArchID);
            desc.SetCount((int)wire.EquipCount);
            desc.SetID(wire.EquipID);
            client->SendCommonPlayerTradeDelTradeEquip(1, wire.ShipID, desc);
            return true;
        }
        case PLAYER_TRADE_REQUEST_TRADE:
            client->SendCommonPlayerTradeRequestTrade(1, wire.ShipID);
            return true;
        case PLAYER_TRADE_ACCEPT_TRADE:
            // The byte goes out zero-extended; the sender only ever stored a bool's 0/1.
            client->SendCommonPlayerTradeAcceptTrade(1, wire.ShipID, wire.Accepted != 0);
            return true;
        case PLAYER_TRADE_STOP_TRADE_REQUEST:
            client->SendCommonPlayerTradeStopTradeRequest(1, wire.ShipID);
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
        wire.ObjectID = info->ObjectID;
        wire.ItemID = info->ItemID;
        wire.Pad_0x06 = 0;
        wire.Count = info->Count;
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverJettisonCargo(const CCommonJettisonCargoPacket& packet,
                              IClient* client, IChatClient*) {
        const PayloadCommonJettisonCargo& wire = packet.Wire;
        JettisonCargoInfo info;
        info.ObjectID = wire.ObjectID;
        info.ItemID = wire.ItemID;
        info.Pad_0x06 = 0;
        info.Count = wire.Count;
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
        wire.ObjectID = info->ObjectID;
        wire.Activate = info->Activate ? 1u : 0u;
        wire.Pad_0x05[0] = 0;
        wire.Pad_0x05[1] = 0;
        wire.Pad_0x05[2] = 0;
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverActivateThrusters(const CCommonActivateThrustersPacket& packet,
                                  IClient* client, IChatClient*) {
        const PayloadCommonActivateThrusters& wire = packet.Wire;
        ActivateThrustersInfo info;
        info.ObjectID = wire.ObjectID;
        info.Activate = (wire.Activate != 0);   // retail: SETNZ on packet+0x24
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
        const FmtStr* title = reinterpret_cast<const FmtStr*>(args[1]);
        const FmtStr* text = reinterpret_cast<const FmtStr*>(args[2]);
        PayloadCommonPopUpDialog wire;
        wire.TitleSize = 0;
        wire.TextSize = 0;
        wire.TitleData = RPCFlattenFmtStr(*title, wire.TitleSize);
        wire.TextData = RPCFlattenFmtStr(*text, wire.TextSize);
        wire.Buttons = args[3];
        return RPCPayloadWrite(packet.Wire, wire);
    }

    bool DeliverPopUpDialog(const CCommonPopUpDialogPacket& packet, IClient* client,
                            IChatClient*) {
        const PayloadCommonPopUpDialog& wire = packet.Wire;
        FmtStr title;
        FmtStr text;
        RPCUnflattenFmtStr(title, wire.TitleData, wire.TitleSize);
        RPCUnflattenFmtStr(text, wire.TextData, wire.TextSize);
        client->SendCommonPopUpDialog(1, title, text, wire.Buttons);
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
        wire.ObjectID = info->ObjectID;
        wire.TractorEquipID = info->TractorEquipID;
        wire.Pad_0x06 = 0;
        wire.TargetIDs.AllocPad = 0;
        wire.TargetIDs.Pad_0x01[0] = 0;
        wire.TargetIDs.Pad_0x01[1] = 0;
        wire.TargetIDs.Pad_0x01[2] = 0;
        wire.TargetIDs.Begin = nullptr;
        wire.TargetIDs.End = nullptr;
        wire.TargetIDs.Cap = nullptr;

        const unsigned int count = (unsigned int)info->TargetIDs.size();
        if (count != 0) {
            // The inlined vector operator=: an untested allocation.
            unsigned int* block = static_cast<unsigned int*>(
                RPCCopyIntoPacketBlock(info->TargetIDs.data(), count * 4));
            wire.TargetIDs.Begin = block;
            wire.TargetIDs.End = block + count;
            wire.TargetIDs.Cap = block + count;
        }
        return RPCPayloadWrite(packet.Wire, wire);
    }

    // caseD_1d 0x06d8326a: a local XTractorObjects; +0x00 and the word +0x04 from the payload,
    // then the inlined vector<uint> operator= from payload+0x08 (an empty source leaves it
    // empty, otherwise one block of count*4 bytes holds a COPY). IClient slot 5 gets
    // (1, &local); FUN_06d851d0, the vector destructor, frees the copy.
    bool DeliverTractorObjects(const CCommonTractorObjectsPacket& packet,
                               IClient* client, IChatClient*) {
        const PayloadCommonTractorObjects& wire = packet.Wire;
        TractorObjectsInfo info;
        info.ObjectID = wire.ObjectID;
        info.TractorEquipID = wire.TractorEquipID;
        info.Pad_0x06 = 0;
        const unsigned int count = wire.TargetIDs.Count();
        if (count != 0) {
            info.TargetIDs.assign(wire.TargetIDs.Begin, wire.TargetIDs.End);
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
            if (g_CommonPacketCodecs[i].Opcode == (unsigned short)opcode) {
                return &g_CommonPacketCodecs[i];
            }
        }
        return nullptr;
    }
    if (channel == PACKET_CHANNEL_SERVER) {
        // g_ServerPacketCodecs lives in src/Network/RPCLocal/PayloadChannel2.cpp.
        for (unsigned int i = 0; i < SERVER_PACKET_CODEC_COUNT; ++i) {
            if (g_ServerPacketCodecs[i].Opcode == (unsigned short)opcode) {
                return &g_ServerPacketCodecs[i];
            }
        }
        return nullptr;
    }
    // Channel 3 (client -> server) delivers to IServer, not IClient: see RPCFindServerBoundCodec
    // in src/Network/RPCLocal/PayloadChannel3.cpp.
    return nullptr;
}
