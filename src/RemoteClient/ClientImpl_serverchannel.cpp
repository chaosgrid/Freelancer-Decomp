// CClientImpl's senders for the server packets: each IClient::SendServer* call
// allocates a packet from the packet factory, fills it from the arguments and pushes it to the
// client.
//
// The class is declared in ClientImpl.h; the packet codecs are in RemoteCommon.
//
// Retail: RemoteClient.dll, class CClientImpl.

#include "ClientImpl.h"
#include "../RemoteCommon/remote_packet_codecs.h"
#include "../RemoteCommon/remote_server_channel_codecs.h"
#include "rpc_iclient_args.h"        // PLAYER_LIST_KIND_* (0x52 PLAYERLIST)
#include "common_goods.h"            // BaseHint (SendServerLoadHint), EquipDescVector
#include "server_characterset.h" // CCharacterSet (SendServerCharacterInfo)
#include "server_createinfo.h"   // CShipCreateInfo (SendServerCreateShip)
#include "server_sysdb.h"        // FMineExplosion (SendServerExplodeAsteroidMine)
#include "common_reputation.h"   // Reputation::Vibe (SendServerCreateShip)
#include "common_text.h"         // FmtStr (SendServerCreateShip)
#include "bit_cast.h"
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <list>
#include <new>

void CClientImpl::SendServerLoginResponse(unsigned int clientID, const unsigned char& status) {
    // Retail only sends the answer. The port also notes an accepted login, which opens the
    // connection to every client packet type (CRemoteClientProxy::OnReceive).
    if (status == kLoginAccepted)
        RemoteClientMarkLoginAccepted(clientID);
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_LOGINRESPONSE), &packet) == 0)
    {
        static_cast<CLoginResponsePacket*>(packet)->m_Value = status;
        PushToClient(clientID, packet->AsRaw());
    }
}

void CClientImpl::SendServerSetShipArch(unsigned int clientID, unsigned int shipArchID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETSHIPARCH), &packet) == 0)
    {
        static_cast<CSetShipArchPacket*>(packet)->m_Value = shipArchID;
        PushToClient(clientID, packet->AsRaw());
    }
}

// ===== SERVER 0x01..0x1f =====
// Every sender: m_PacketFactory->Allocate(2, op, &packet) (06b3b480); on success fill the payload
// and PushToClient. An allocation failure sends nothing. The client id is never in the payload.
// "RC xxxx, IClient +0xNN" headers give the RemoteClient.dll body and its IClient vtable slot.

// CHARACTERINFO id block from an inline Costume (RC 06b355f8, used for record +0x274 <- src+0x274
// and +0x278 <- src+0x2a8). The new-expression test only skips the zero stores (a null block is
// written through, reproduced on purpose); part ids in the order [1],[0],[2],[3]; the accessory
// copy is not bounded by the eight slots.
static RPCServerCostumeBlock* RPCServerCostumeBlockFromCostume(const Costume& source) {
    RPCServerCostumeBlock* block = static_cast<RPCServerCostumeBlock*>(
        ::operator new(sizeof(RPCServerCostumeBlock), std::nothrow));
    if (block != nullptr) {
        block->ids = nullptr;
        block->count = 0;
        block->rightHand = 0;
        block->leftHand = 0;
        block->body = 0;
        block->head = 0;
    }
    block->body = source.PartIds[1];
    block->head = source.PartIds[0];
    block->leftHand = source.PartIds[2];
    block->rightHand = source.PartIds[3];
    block->count = static_cast<int>(source.AccessoryCount);
    if (static_cast<unsigned int>(block->count) == 0)
        return block;
    block->ids = static_cast<unsigned int*>(
        ::operator new(static_cast<unsigned int>(block->count) << 2, std::nothrow));
    const unsigned int* sourceIDs = &source.AccessoryIds[0];
    for (unsigned int index = 0; index < static_cast<unsigned int>(block->count); ++index) {
        block->ids[index] = sourceIDs[index];
    }
    return block;
}

// One wire record from one CCharacterSet::CharacterInfo (RC 06b353cf). Retail builds it twice:
// hop 1 here into a stack list, hop 2 (06b42690, = rpclocal 06d955c0) deep-copies every non-null
// value into the packet and derives +0x260 from the equipment list's size. Every hop
// re-allocates, so one hop plus that postscript yields the same record.
static void RPCServerCharacterRecordFromInfo(CRPCServerCharacterRecord* record,
    const CCharacterSet::CharacterInfo* source) {
    record->m_Name = source->Id;
    record->m_IsRestart = source->bIsRestart;                     // raw byte
    record->m_IsAutoSave = source->bIsAutoSave;                    // raw byte
    record->m_CharacterName = source->Name;
    record->m_Description = source->Description;
    record->m_DescripStrID = source->DescripStrId;
    record->m_TimestampLow = source->TimestampLow;
    record->m_TimestampHigh = source->TimestampHigh;
    record->m_ShipArchetype = source->ShipArchetype;
    record->m_Money = static_cast<unsigned int>(source->Money);
    record->m_SystemID = source->SystemId;                       // <- +0x260
    record->m_VoiceID = source->VoiceId;                        // <- +0x26c
    record->m_Rank = source->Rank;                           // <- +0x270
    record->m_BaseID = source->BaseId;                         // <- +0x264
    record->m_LocationID = source->LocationId;                     // <- +0x268
    record->m_HullStatusBits = BitCast<unsigned int>(source->HullStatus);   // integer move
    record->m_NumKills = static_cast<unsigned int>(source->NumKills);             // <- +0x238
    record->m_NumMissionFailures = static_cast<unsigned int>(source->NumMissionFailures);   // <- +0x240
    record->m_NumMissionSuccesses = static_cast<unsigned int>(source->NumMissionSuccesses);  // <- +0x23c
    record->m_ComCostume = RPCServerCostumeBlockFromCostume(source->ComCostume);
    record->m_BaseCostume = RPCServerCostumeBlockFromCostume(source->BaseCostume);
    // One 0x18 record per EquipDesc, no filter.
    for (std::list<EquipDesc>::const_iterator it = source->Equipment.Items.begin();
         it != source->Equipment.Items.end(); ++it) {
        // The new-expression test only skips the zero stores; a null record is written
        // through, reproduced on purpose.
        RPCServerEquipRecord* e = static_cast<RPCServerEquipRecord*>(
            ::operator new(sizeof(RPCServerEquipRecord), std::nothrow));
        if (e != nullptr) {
            e->archID = 0;
            e->count = 0;
            e->health = 0.0f;
            e->id = 0;
            e->hardpointSize = 0;
            e->hardpoint = nullptr;
            e->equipped = 0;
            e->mission = 0;
        }
        e->archID = it->ArchId;
        e->count = it->Count;
        e->health = it->Health;
        e->id = it->Id;
        e->equipped = it->bEquipped;                             // raw byte
        // EquipDesc +0x18 (bMission) copied as a raw byte.
        e->mission = it->bMission;
        // Bare new(strlen + 1); the size is stored truncated to a word.
        const unsigned int length = static_cast<unsigned int>(std::strlen(it->Hardpoint)) + 1u;
        e->hardpoint = static_cast<char*>(::operator new(length, std::nothrow));
        const char* text = it->Hardpoint;
        char* out = e->hardpoint;
        char value;
        do {
            value = *text++;
            *out++ = value;
        } while (value != '\0');
        e->hardpointSize = static_cast<unsigned short>(length);
        record->m_Equipment.PushBack(e);
    }
    // Hop 2's postscript: +0x260 = low byte of the equipment list size, or 0.
    record->m_EquipmentCount = (record->m_Equipment.m_Records != nullptr)
        ? static_cast<unsigned char>(record->m_Equipment.m_Records->size() & 0xffu) : 0u;
    // From src+0x254.
    record->m_CollisionGroups = source->CollisionGroups;
}

// RC 06b35350, IClient +0x34: CHARACTERINFO (= rpclocal 06d89890). Walks the NULL-terminated
// MetaList; every record is converted and appended (hops 1 and 2 folded). A null entry appends
// the PREVIOUS entry's copy again, so hop 2 ships that record twice; the port converts the
// previous source again (same bytes). Before the first record that copy is an uninitialised
// stack slot; the port reads it as null, which hop 2 skips: a nondeterministic retail read made
// deterministic. Then +0x20 = SaveFailureCount.
void CClientImpl::SendServerCharacterInfo(unsigned int clientID, const CCharacterSet& characters) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CHARACTERINFO), &packet) != 0) return;
    CDAPCharacterInfo* typed = static_cast<CDAPCharacterInfo*>(packet);
    const CCharacterSet* source = &characters;
    const CCharacterSet::CharacterInfo* previous = nullptr;
    for (const MetaNode<CCharacterSet::CharacterInfo>* node = source->Characters.get_head();
         node != nullptr; node = node->Next) {
        const CCharacterSet::CharacterInfo* info = node->Data;
        if (info == nullptr) {
            info = previous;
            if (info == nullptr) continue;
        }
        // new(0x27c); the null test only skips the ctor, the conversion runs on the result
        // either way: reproduced on purpose.
        CRPCServerCharacterRecord* record = new (std::nothrow) CRPCServerCharacterRecord();
        RPCServerCharacterRecordFromInfo(record, info);
        typed->m_Records.push_back(record);
        previous = info;
    }
    typed->m_SaveFailureCount = source->SaveFailureCount;
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b34660, IClient +0xfc: DAMAGEOBJECT (= rpclocal 06d88c10). +0x20 = objectID; the
// DamageList assignment is 06b3e690.
void CClientImpl::SendServerDamageObject(unsigned int clientID, unsigned int objectID, const DamageList& damage) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_DAMAGEOBJECT), &packet) != 0)
        return;
    CDAPDamageSpaceObj* typed = static_cast<CDAPDamageSpaceObj*>(packet);
    typed->m_ObjectID = objectID;
    typed->m_Damage = damage;
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b35af0, IClient +0x38: CHARSELECTVERIFIED. The double is copied as two integer dwords,
// not through the FPU.
void CClientImpl::SendServerCharSelectVerified(unsigned int clientID, const ServerCharSelectVerifiedInfo& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CHARSELECTVERIFIED), &packet) != 0)
        return;
    CServerCharSelectVerifiedPacket* typed =
        static_cast<CServerCharSelectVerifiedPacket*>(packet);
    typed->m_RepInstance = static_cast<unsigned int>(info.vibeHandle);
    std::memcpy(&typed->m_Time, &info.serverTime, sizeof(typed->m_Time));
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b34120, IClient +0x70: SETSTARTROOM.
void CClientImpl::SendServerSetStartRoom(unsigned int clientID, unsigned int baseID, unsigned int roomID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETSTARTROOM), &packet) != 0)
        return;
    CServerSetStartRoomPacket* typed = static_cast<CServerSetStartRoomPacket*>(packet);
    typed->Field_0x00 = baseID;
    typed->Field_0x04 = roomID;
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b34c00, IClient +0xdc: DESTROYOBJECT from {dword, byte}.
void CClientImpl::SendServerDestroyObject(unsigned int clientID, const ServerDestroyObjectInfo& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_DESTROYOBJECT), &packet) != 0)
        return;
    CServerDestroyObjectPacket* typed = static_cast<CServerDestroyObjectPacket*>(packet);
    typed->m_ObjectID = info.objectID;
    typed->m_DestroyType = info.destroyType;
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b35230, IClient +0xe0: ACTIVATEOBJECT; native store order +0x20, +0x28, then the raw
// byte +0x24.
void CClientImpl::SendServerActivateObject(unsigned int clientID, const PayloadServerActivateObject& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_ACTIVATEOBJECT), &packet) != 0)
        return;
    CServerActivateObjectPacket* typed = static_cast<CServerActivateObjectPacket*>(packet);
    typed->m_ObjectID = info.objectID;
    typed->m_ActivateParam = info.activateParam;
    typed->m_Activate = info.activate;
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b36450, IClient +0xec: LAND; native store order [0], [8], [4].
void CClientImpl::SendServerLand(unsigned int clientID, const ServerLandInfo& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_LAND), &packet) != 0)
        return;
    CServerLandPacket* typed = static_cast<CServerLandPacket*>(packet);
    typed->Field_0x00 = info.shipID;
    typed->Field_0x08 = info.baseID;
    typed->Field_0x04 = info.dockID;
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b35b40, IClient +0xf0: LAUNCH. Argument struct {3 dwords, orientation +0x0c,
// position +0x1c}; both blocks move as integer dwords, position first.
void CClientImpl::SendServerLaunch(unsigned int clientID, const ServerLaunchInfo& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_LAUNCH), &packet) != 0)
        return;
    CServerLaunchPacket* typed = static_cast<CServerLaunchPacket*>(packet);
    typed->m_ShipID = info.shipID;
    typed->m_LaunchObjID = info.launchObjID;
    typed->m_LaunchPosIndex = info.launchPosIndex;
    std::memcpy(&typed->m_Position, &info.position, sizeof(typed->m_Position));
    std::memcpy(&typed->m_Orientation, &info.orientation, sizeof(typed->m_Orientation));
    PushToClient(clientID, packet->AsRaw());
}

// GF list senders 0x0e..0x1f.

// RC 06b34170, IClient +0x74: GFDESTROYCHARACTER 0x15; +0x20 = roomID, +0x24 = key.
void CClientImpl::SendServerGFDestroyCharacter(unsigned int clientID, unsigned int roomID, unsigned int key) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFDESTROYCHARACTER), &packet) != 0)
        return;
    CServerGFDestroyCharacterPacket* typed =
        static_cast<CServerGFDestroyCharacterPacket*>(packet);
    typed->Field_0x00 = roomID;
    typed->Field_0x04 = key;
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b34210, IClient +0x7c: GFCOMPLETECHARLIST 0x0f; +0x20 = roomID.
void CClientImpl::SendServerGFCompleteCharList(unsigned int clientID, unsigned int roomID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETECHARLIST), &packet) == 0) {
        static_cast<CServerGFCompleteCharListPacket*>(packet)->m_Value = roomID;
        PushToClient(clientID, packet->AsRaw());
    }
}

// RC 06b34250, IClient +0x80: GFSCRIPTBEHAVIOR 0x1a; set helper 06b3d130 (new(size) + copy).
void CClientImpl::SendServerGFScriptBehavior(unsigned int clientID, const unsigned char* data, unsigned int size) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFSCRIPTBEHAVIOR), &packet) == 0) {
        static_cast<CServerGFScriptBehaviorPacket*>(packet)->SetData(data, size);
        PushToClient(clientID, packet->AsRaw());
    }
}

// RC 06b342a0, IClient +0x84: GFDESTROYSCRIPTBEHAVIOR 0x17; +0x20 = roomID, +0x24 = behaviorID.
void CClientImpl::SendServerGFDestroyScriptBehavior(unsigned int clientID, unsigned int roomID, unsigned int behaviorID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR), &packet) != 0)
        return;
    CServerGFDestroyScriptBehaviorPacket* typed =
        static_cast<CServerGFDestroyScriptBehaviorPacket*>(packet);
    typed->Field_0x00 = roomID;
    typed->Field_0x04 = behaviorID;
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b342f0, IClient +0x88: GFCOMPLETESCRIPTBEHAVIORLIST 0x11; +0x20 = roomID.
void CClientImpl::SendServerGFCompleteScriptBehaviorList(unsigned int clientID, unsigned int roomID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST), &packet) == 0) {
        static_cast<CServerGFCompleteScriptBehaviorListPacket*>(packet)->m_Value = roomID;
        PushToClient(clientID, packet->AsRaw());
    }
}

// RC 06b34330, IClient +0x8c: GFUPDATEAMBIENTSCRIPT 0x1f; set helper 06b3d490 (data +0x20,
// size +0x24).
void CClientImpl::SendServerGFUpdateAmbientScript(unsigned int clientID, const unsigned char* data, unsigned int size) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT), &packet) == 0) {
        static_cast<CServerGFUpdateAmbientScriptPacket*>(packet)->SetData(data, size);
        PushToClient(clientID, packet->AsRaw());
    }
}

// RC 06b34380, IClient +0x90: GFDESTROYAMBIENTSCRIPT 0x19; native store order +0x24 = key,
// then +0x20 = roomID.
void CClientImpl::SendServerGFDestroyAmbientScript(unsigned int clientID, unsigned int roomID, unsigned int key) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT), &packet) != 0)
        return;
    CServerGFDestroyAmbientScriptPacket* typed =
        static_cast<CServerGFDestroyAmbientScriptPacket*>(packet);
    typed->Field_0x04 = key;
    typed->Field_0x00 = roomID;
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b343d0, IClient +0x94: GFCOMPLETEAMBIENTSCRIPTLIST 0x13; +0x20 = roomID.
void CClientImpl::SendServerGFCompleteAmbientScriptList(unsigned int clientID, unsigned int roomID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST), &packet) == 0) {
        static_cast<CServerGFCompleteAmbientScriptListPacket*>(packet)->m_Value = roomID;
        PushToClient(clientID, packet->AsRaw());
    }
}

// RC 06b34410, IClient +0x98: GFDESTROYMISSIONCOMPUTER 0x16; native store order +0x24 = key,
// then +0x20 = baseID.
void CClientImpl::SendServerGFDestroyMissionComputer(unsigned int clientID, unsigned int baseID, unsigned int key) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER), &packet) != 0)
        return;
    CServerGFDestroyMissionComputerPacket* typed =
        static_cast<CServerGFDestroyMissionComputerPacket*>(packet);
    typed->Field_0x04 = key;
    typed->Field_0x00 = baseID;
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b34460, IClient +0x9c: GFUPDATEMISSIONCOMPUTER 0x1d; set helper 06b3d9b0.
void CClientImpl::SendServerGFUpdateMissionComputer(unsigned int clientID, const unsigned char* data, unsigned int size) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER), &packet) == 0) {
        static_cast<CServerGFUpdateMissionComputerPacket*>(packet)->SetData(data, size);
        PushToClient(clientID, packet->AsRaw());
    }
}

// RC 06b344b0, IClient +0xa0: GFCOMPLETEMISSIONCOMPUTERLIST 0x10; +0x20 = baseID.
void CClientImpl::SendServerGFCompleteMissionComputerList(unsigned int clientID, unsigned int baseID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST), &packet) == 0) {
        static_cast<CServerGFCompleteMissionComputerListPacket*>(packet)->m_Value = baseID;
        PushToClient(clientID, packet->AsRaw());
    }
}

// RC 06b34580, IClient +0xac: GFDESTROYNEWSBROADCAST 0x14; +0x20 = baseID, +0x24 = key.
void CClientImpl::SendServerGFDestroyNewsBroadcast(unsigned int clientID, unsigned int baseID, unsigned int key) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFDESTROYNEWSBROADCAST), &packet) != 0)
        return;
    CServerGFDestroyNewsBroadcastPacket* typed =
        static_cast<CServerGFDestroyNewsBroadcastPacket*>(packet);
    typed->Field_0x00 = baseID;
    typed->Field_0x04 = key;
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b345d0, IClient +0xb0: GFUPDATENEWSBROADCAST 0x1e; set helper 06b3e200.
void CClientImpl::SendServerGFUpdateNewsBroadcast(unsigned int clientID, const unsigned char* data, unsigned int size) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFUPDATENEWSBROADCAST), &packet) == 0) {
        static_cast<CServerGFUpdateNewsBroadcastPacket*>(packet)->SetData(data, size);
        PushToClient(clientID, packet->AsRaw());
    }
}

// RC 06b34620, IClient +0xb4: GFCOMPLETENEWSBROADCASTLIST 0x0e; +0x20 = baseID.
void CClientImpl::SendServerGFCompleteNewsBroadcastList(unsigned int clientID, unsigned int baseID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST), &packet) == 0) {
        static_cast<CServerGFCompleteNewsBroadcastListPacket*>(packet)->m_Value = baseID;
        PushToClient(clientID, packet->AsRaw());
    }
}

// RC 06b3f970 (thiscall on the CREATESHIP packet): +0xd8 = length, +0xdc = new(2 * length + 2),
// untested.
void CServerCreateShipPacket::SetDisplayName(const wchar_t* name) {
    if (name == nullptr) return;
    m_DisplayNameLength = static_cast<int>(std::wcslen(name));
    m_DisplayName = static_cast<wchar_t*>(::operator new(
        static_cast<unsigned int>(m_DisplayNameLength) * 2u + 2u, std::nothrow));
    std::wcscpy(m_DisplayName, name);
}

// RC 06b34ed0, IClient +0xbc: CREATESHIP. Every store is an integer move. In MP the vibe's
// display name ships when it is non-empty, else its two FmtStr names flattened (each sized like
// RC 06b347e0, operator new'd untested, flatten's return ignored); then the vibe's affiliation
// and its attitude towards info's second group.
void CClientImpl::SendServerCreateShip(unsigned int clientID, const CShipCreateInfo& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CREATESHIP), &packet) != 0) return;
    CServerCreateShipPacket* typed = static_cast<CServerCreateShipPacket*>(packet);
    RPCServerCreateObjectFill(&info, &typed->m_Object);
    typed->m_UsingTradelane = info.bUsingTradelane;
    typed->m_OwnerPlayer = info.OwnerPlayer;
    typed->m_GroupNameID = static_cast<unsigned short>(info.GroupNameId & 0xffffu);
    typed->m_ReputationRank = static_cast<unsigned char>(info.ReputationRank & 0xffu);
    std::memcpy(&typed->m_Throttle, &info.Throttle, sizeof(typed->m_Throttle));
    std::memcpy(&typed->m_Velocity, &info.Velocity, sizeof(typed->m_Velocity));
    std::memcpy(&typed->m_AngularVelocity, &info.AngularVelocity, sizeof(typed->m_AngularVelocity));
    typed->m_MarkedBy = info.bMarkedBy;
    typed->m_GroupID = static_cast<unsigned short>(info.GroupId & 0xffffu);
    if (!SinglePlayer()) {
        FmtStr nameA;
        FmtStr nameB;
        const wchar_t* displayName = nullptr;
        Reputation::Vibe::GetName(typed->m_Object.m_VibeGroupID, nameA, nameB, displayName);
        if (displayName != nullptr && std::wcslen(displayName) != 0) {
            typed->SetDisplayName(displayName);
        } else {
            typed->m_NameASize = RPCGetFlattenedFmtStrSize(nameA);
            typed->m_NameA = static_cast<unsigned char*>(
                ::operator new(typed->m_NameASize, std::nothrow));
            nameA.flatten(typed->m_NameA, typed->m_NameASize);
            typed->m_NameBSize = RPCGetFlattenedFmtStrSize(nameB);
            typed->m_NameB = static_cast<unsigned char*>(
                ::operator new(typed->m_NameBSize, std::nothrow));
            nameB.flatten(typed->m_NameB, typed->m_NameBSize);
        }
        Reputation::Vibe::GetAffiliation(typed->m_Object.m_VibeGroupID, typed->m_Affiliation,
            false);
        Reputation::Vibe::AttitudeTowards(typed->m_Object.m_VibeGroupID, info.VibeOtherGroupId,
            typed->m_Attitude);
    }
    PushToClient(clientID, packet->AsRaw());
}

// ===== end SERVER 0x01..0x1f =====

// ===== SERVER 0x20..0x3f =====
// Same sender shape as above (packet factory at this+0x08). Where retail dereferences the first
// argument (the client id passed BY REFERENCE) the body says so.

// RC 06b33ef0, IClient +0x60: SETEQUIPMENT. The stack handle is constructed only after a
// successful allocation and destroyed by 06b3a450 on every exit.
void CClientImpl::SendServerSetEquipment(unsigned int clientID, const EquipDescVector& equipment) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETEQUIPMENT), &packet) != 0)
        return;
    CRPCServerEquipHandle handle;
    RPCServerEquipHandleFromVector(&equipment, &handle, true);
    static_cast<CServerSetEquipmentPacket*>(packet)->AssignEquipment(handle);
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b33f80, IClient +0x64: SETCARGO. Same body as SendServerSetEquipment, also with
// all = 1; only the packet setter differs (06b3c770).
void CClientImpl::SendServerSetCargo(unsigned int clientID, const EquipDescVector& cargo) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETCARGO), &packet) != 0)
        return;
    CRPCServerEquipHandle handle;
    RPCServerEquipHandleFromVector(&cargo, &handle, true);
    static_cast<CServerSetCargoPacket*>(packet)->AssignEquipment(handle);
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b34010, IClient +0x68: SETADDITEM 0x2e. Offsets: +0x20 m_ArchID, +0x30 m_ID (zero-extended),
// +0x34 m_Health (x87), +0x24 m_Count, raw bytes +0x38 / +0x39, +0x2c addResult; hardpoint setter
// 06b3cd50.
void CClientImpl::SendServerSetAddItem(unsigned int clientID, int addResult, const EquipDesc& item) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETADDITEM), &packet) != 0)
        return;
    CServerSetAddItemPacket* typed = static_cast<CServerSetAddItemPacket*>(packet);
    typed->m_ArchID = item.ArchId;
    typed->m_ID = item.Id;
    typed->m_Health = item.Health;
    typed->m_Count = item.Count;
    typed->m_Equipped = item.bEquipped;
    typed->m_Mission = item.bMission; // raw byte, not a bool test
    typed->m_AddResult = static_cast<unsigned int>(addResult);
    if (!item.is_internal()) {
        typed->SetHardpoint(item.Hardpoint,
            static_cast<unsigned int>(std::strlen(item.Hardpoint)));
    }
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b36700, IClient +0x124: SETMISSIONOBJECTIVESTATE 0x33. +0x20 = [info], +0x24 = byte
// [info+4] zero-extended, word +0x28 = word [info+8]. Client id by reference.
void CClientImpl::SendServerSetMissionObjectiveState(const unsigned int& clientID,
                                                     const ServerMissionObjectiveStateInfo& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE), &packet) != 0)
        return;
    CServerSetMissionObjectiveStatePacket* typed =
        static_cast<CServerSetMissionObjectiveStatePacket*>(packet);
    typed->m_MissionID = info.missionID;
    typed->m_ObjectiveIndex = info.objectiveIndex;
    typed->m_State = static_cast<unsigned short>(info.state);
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b36500, IClient +0xf8: REQUESTSPACESCRIPT 0x32. +0x20 = [info], +0x28..+0x30 =
// [info+0x108..+0x110]; any cameraMode other than 1/2 keeps the ctor's m_Mode 1. Name setter
// 06b44240.
void CClientImpl::SendServerRequestSpaceScript(unsigned int clientID, const ServerRequestSpaceScriptInfo& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_REQUESTSPACESCRIPT), &packet) != 0)
        return;
    CServerRequestSpaceScriptPacket* typed =
        static_cast<CServerRequestSpaceScriptPacket*>(packet);
    typed->m_ObjectID = info.objectID;
    typed->m_Position[0] = info.posXBits;
    typed->m_Position[1] = info.posYBits;
    typed->m_Position[2] = info.posZBits;
    if (info.cameraMode == REQUEST_SPACE_SCRIPT_CAMERA_KEEP_TRANSFORM) {
        typed->m_Mode = 1;
    } else if (info.cameraMode == REQUEST_SPACE_SCRIPT_CAMERA_IDENTITY) {
        typed->m_Mode = 0;
    }
    typed->SetName(info.name, static_cast<unsigned int>(std::strlen(info.name)));
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b36850, IClient +0x11c: REPLACEMISSIONOBJECTIVE 0x34. +0x20 = [info], +0x24 = byte
// [info+0x20] zero-extended; text is the FmtStr at info+4, allocated with no null test. Client
// id by reference.
void CClientImpl::SendServerReplaceMissionObjective(const unsigned int& clientID,
                                                    const ServerReplaceMissionObjectiveInfo& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE), &packet) != 0)
        return;
    CServerReplaceMissionObjectivePacket* typed =
        static_cast<CServerReplaceMissionObjectivePacket*>(packet);
    typed->m_MissionID = info.missionID;
    typed->m_ObjectiveIndex = info.objectiveIndex;
    typed->m_TextSize = RPCGetFlattenedFmtStrSize(info.text);
    typed->m_TextData = static_cast<unsigned char*>(::operator new(typed->m_TextSize, std::nothrow));
    info.text.flatten(typed->m_TextData, typed->m_TextSize);
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b36ae0, IClient +0x120: SETMISSIONOBJECTIVES 0x35. +0x20 = [info], +0x24 = byte
// [info+0x3c] zero-extended; m_TextA / m_TextB from info+0x0c / info+0x24; one 0xc record per entry
// (count [info+8], state = entry byte +0x18), the null test only skips the zeroing; 06b44e20
// appends. Client id by reference.
void CClientImpl::SendServerSetMissionObjectives(const unsigned int& clientID,
                                                 const ServerSetMissionObjectivesInfo& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETMISSIONOBJECTIVES), &packet) != 0)
        return;
    CServerSetMissionObjectivesPacket* typed =
        static_cast<CServerSetMissionObjectivesPacket*>(packet);
    typed->m_MissionID = info.missionID;
    typed->m_MissionType = info.missionType;
    typed->m_TextA.m_Size = RPCGetFlattenedFmtStrSize(info.textA);
    typed->m_TextA.m_Data = static_cast<unsigned char*>(::operator new(typed->m_TextA.m_Size, std::nothrow));
    info.textA.flatten(typed->m_TextA.m_Data, typed->m_TextA.m_Size);
    typed->m_TextB.m_Size = RPCGetFlattenedFmtStrSize(info.textB);
    typed->m_TextB.m_Data = static_cast<unsigned char*>(::operator new(typed->m_TextB.m_Size, std::nothrow));
    info.textB.flatten(typed->m_TextB.m_Data, typed->m_TextB.m_Size);
    for (unsigned int index = 0; index < info.count; ++index) {
        RPCServerMissionObjectiveRecord* record = static_cast<RPCServerMissionObjectiveRecord*>(
            ::operator new(sizeof(RPCServerMissionObjectiveRecord), std::nothrow));
        if (record != nullptr) {
            record->size = 0;
            record->data = nullptr;
        }
        const ServerMissionObjectiveEntry& entry = info.entries[index];
        record->state = static_cast<unsigned char>(entry.state);
        record->size = RPCGetFlattenedFmtStrSize(entry.text);
        record->data = static_cast<unsigned char*>(::operator new(record->size, std::nothrow));
        entry.text.flatten(record->data, record->size);
        typed->PushObjective(record);
    }
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b340c0, IClient +0x6c: SETREMOVEITEM. +0x28 = removeResult, +0x20 =
// itemID (the low word zero-extended), +0x24 = count.
void CClientImpl::SendServerSetRemoveItem(unsigned int clientID, int removeResult, unsigned short itemID, int count) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETREMOVEITEM), &packet) != 0)
        return;
    CServerSetRemoveItemPacket* typed = static_cast<CServerSetRemoveItemPacket*>(packet);
    typed->Field_0x08 = static_cast<unsigned int>(removeResult);
    typed->Field_0x00 = itemID;
    typed->Field_0x04 = static_cast<unsigned int>(count);
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b341c0, IClient +0x78: GFUPDATECHAR 0x26; set helper 06b3cdd0. Same body as
// SendServerGFScriptBehavior except the opcode.
void CClientImpl::SendServerGFUpdateChar(unsigned int clientID, const unsigned char* data, unsigned int size) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFUPDATECHAR), &packet) == 0) {
        static_cast<CServerGFUpdateCharPacket*>(packet)->SetData(data, size);
        PushToClient(clientID, packet->AsRaw());
    }
}

// RC 06b344f0, IClient +0xa4: GFMISSIONVENDORACCEPTANCE 0x20; set helper
// 06b3dcc0. Same body as SendServerGFScriptBehavior except the opcode.
void CClientImpl::SendServerGFMissionVendorAcceptance(unsigned int clientID, const unsigned char* data, unsigned int size) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE), &packet) == 0) {
        static_cast<CServerGFMissionVendorAcceptancePacket*>(packet)->SetData(data, size);
        PushToClient(clientID, packet->AsRaw());
    }
}

// RC 06b35e20, IClient +0xd0: EXPLODEASTEROIDMINE 0x31. +0x20..+0x2c = the four FMineExplosion
// dwords, integer moves.
void CClientImpl::SendServerExplodeAsteroidMine(unsigned int clientID, const FMineExplosion& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_EXPLODEASTEROIDMINE), &packet) != 0)
        return;
    CServerExplodeAsteroidMinePacket* typed =
        static_cast<CServerExplodeAsteroidMinePacket*>(packet);
    typed->m_MineID = info.MineId;
    std::memcpy(&typed->m_Position.x, &info.Offset.x, sizeof(typed->m_Position.x));
    std::memcpy(&typed->m_Position.y, &info.Offset.y, sizeof(typed->m_Position.y));
    std::memcpy(&typed->m_Position.z, &info.Offset.z, sizeof(typed->m_Position.z));
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b36370, IClient +0xe8: SYSTEM_SWITCH_IN 0x22. Retail stages position/orientation in
// stack temps first; every move is an integer one, so the direct copies are equivalent.
void CClientImpl::SendServerSystemSwitchIn(unsigned int clientID, const PayloadServerSystemSwitchIn& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SYSTEM_SWITCH_IN), &packet) != 0)
        return;
    CServerSystemSwitchInPacket* typed = static_cast<CServerSystemSwitchInPacket*>(packet);
    typed->m_ShipID = info.shipID;
    typed->m_JumpObjTypeBits = info.jumpObjTypeBits;
    std::memcpy(&typed->m_Position, &info.position, sizeof(typed->m_Position));
    std::memcpy(&typed->m_Orientation, &info.orientation, sizeof(typed->m_Orientation));
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b346b0, IClient +0x100: ITEMTRACTORED 0x38.
void CClientImpl::SendServerItemTractored(unsigned int clientID, const PayloadServerItemTractored& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_ITEMTRACTORED), &packet) != 0)
        return;
    CServerItemTractoredPacket* typed = static_cast<CServerItemTractoredPacket*>(packet);
    typed->m_LootID = info.lootID;
    typed->m_ShipID = info.shipID;
    typed->m_TractorEquipID = info.tractorEquipID;
    typed->m_UnitsTaken = info.unitsTaken;
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b37aa0, IClient +0x150: REPAIROBJECT 0x3c; native store order +0x24 = word [info+4],
// +0x20 = [info], +0x28 = [info+8].
void CClientImpl::SendServerRepairObject(unsigned int clientID, const ServerRepairObjectInfo& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_REPAIROBJECT), &packet) != 0)
        return;
    CServerRepairObjectPacket* typed = static_cast<CServerRepairObjectPacket*>(packet);
    typed->m_EquipID = info.equipID;
    typed->m_ObjectID = info.objectID;
    typed->m_Points = static_cast<int>(info.points);
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b36320, IClient +0xe4: SYSTEM_SWITCH_OUT.
void CClientImpl::SendServerSystemSwitchOut(unsigned int clientID, const ServerSystemSwitchOutInfo& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SYSTEM_SWITCH_OUT), &packet) != 0)
        return;
    CServerSystemSwitchOutPacket* typed = static_cast<CServerSystemSwitchOutPacket*>(packet);
    typed->Field_0x00 = info.shipID;
    typed->Field_0x04 = info.gateID;
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b35bf0, IClient +0xf4: REQUESTCREATESHIPRESP. +0x24 = shipID, then the
// low byte of success into +0x20 (raw).
void CClientImpl::SendServerRequestCreateShipResp(unsigned int clientID, bool success, unsigned int shipID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_REQUESTCREATESHIPRESP), &packet) != 0)
        return;
    CServerRequestCreateShipRespPacket* typed =
        static_cast<CServerRequestCreateShipRespPacket*>(packet);
    typed->m_ShipID = shipID;
    typed->m_Success = static_cast<unsigned char>(success);
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b34a30, IClient +0x10c: ADJUSTATTITUDE; the float moves through the x87 stack.
void CClientImpl::SendServerAdjustAttitude(unsigned int clientID, const PayloadServerAdjustAttitude& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_ADJUSTATTITUDE), &packet) != 0)
        return;
    CServerAdjustAttitudePacket* typed = static_cast<CServerAdjustAttitudePacket*>(packet);
    typed->m_VibeHandle = info.vibeHandle;
    typed->m_Attitude = info.attitude;
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b361f0, IClient +0xc8: CREATEGUIDED 0x37. Integer copies (no x87), in retail order.
// Client id by reference.
void CClientImpl::SendServerCreateGuided(const unsigned int& clientID, const FServerCreateGuidedInfo& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CREATEGUIDED), &packet) != 0)
        return;
    CServerCreateGuidedPacket* typed = static_cast<CServerCreateGuidedPacket*>(packet);
    typed->m_OwnerPlayer = info.OwnerPlayer;
    typed->m_ArchetypeNickname = info.ArchetypeNickname;
    typed->m_OwnerID = info.OwnerId;
    typed->m_SubObjID = info.SubObjId;
    typed->m_TargetID = info.TargetId;
    typed->m_TargetSubObjID = info.TargetSubObjId;
    typed->m_ObjID = info.ObjId;
    std::memcpy(&typed->m_Position.x, &info.Position.x, sizeof(typed->m_Position.x));
    std::memcpy(&typed->m_Position.y, &info.Position.y, sizeof(typed->m_Position.y));
    std::memcpy(&typed->m_Position.z, &info.Position.z, sizeof(typed->m_Position.z));
    std::memcpy(&typed->m_Orientation.w, &info.Orientation.w, sizeof(typed->m_Orientation.w));
    std::memcpy(&typed->m_Orientation.x, &info.Orientation.x, sizeof(typed->m_Orientation.x));
    std::memcpy(&typed->m_Orientation.y, &info.Orientation.y, sizeof(typed->m_Orientation.y));
    std::memcpy(&typed->m_Orientation.z, &info.Orientation.z, sizeof(typed->m_Orientation.z));
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b35d30, IClient +0xcc: CREATECOUNTER 0x2d. Integer copies in retail order. Client id by
// reference.
void CClientImpl::SendServerCreateCounter(const unsigned int& clientID, const FServerCreateProjectileInfo& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CREATECOUNTER), &packet) != 0)
        return;
    CServerCreateCounterPacket* typed = static_cast<CServerCreateCounterPacket*>(packet);
    typed->m_ArchetypeNickname = info.ArchetypeNickname;
    typed->m_ObjID = info.ObjId;
    typed->m_OwnerPlayer = info.OwnerPlayer;
    typed->m_OwnerID = info.OwnerId;
    typed->m_SubObjID = info.SubObjId;
    std::memcpy(&typed->m_Position.x, &info.Position.x, sizeof(typed->m_Position.x));
    std::memcpy(&typed->m_Position.y, &info.Position.y, sizeof(typed->m_Position.y));
    std::memcpy(&typed->m_Position.z, &info.Position.z, sizeof(typed->m_Position.z));
    std::memcpy(&typed->m_Orientation.w, &info.Orientation.w, sizeof(typed->m_Orientation.w));
    std::memcpy(&typed->m_Orientation.x, &info.Orientation.x, sizeof(typed->m_Orientation.x));
    std::memcpy(&typed->m_Orientation.y, &info.Orientation.y, sizeof(typed->m_Orientation.y));
    std::memcpy(&typed->m_Orientation.z, &info.Orientation.z, sizeof(typed->m_Orientation.z));
    std::memcpy(&typed->m_Velocity.x, &info.Velocity.x, sizeof(typed->m_Velocity.x));
    std::memcpy(&typed->m_Velocity.y, &info.Velocity.y, sizeof(typed->m_Velocity.y));
    std::memcpy(&typed->m_Velocity.z, &info.Velocity.z, sizeof(typed->m_Velocity.z));
    std::memcpy(&typed->m_AngularVelocity.x, &info.AngularVelocity.x, sizeof(typed->m_AngularVelocity.x));
    std::memcpy(&typed->m_AngularVelocity.y, &info.AngularVelocity.y, sizeof(typed->m_AngularVelocity.y));
    std::memcpy(&typed->m_AngularVelocity.z, &info.AngularVelocity.z, sizeof(typed->m_AngularVelocity.z));
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b36cd0, IClient +0x134: SETCASH. Client id by reference.
void CClientImpl::SendServerSetCash(const unsigned int& clientID, int cash) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETCASH), &packet) == 0) {
        static_cast<CServerSetCashPacket*>(packet)->m_Value = static_cast<unsigned int>(cash);
        PushToClient(clientID, packet->AsRaw());
    }
}

// RC 06b36d10, IClient +0x138: SETNUMKILLS. Client id by reference.
void CClientImpl::SendServerSetNumKills(const unsigned int& clientID, int numKills) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETNUMKILLS), &packet) == 0) {
        static_cast<CServerSetNumKillsPacket*>(packet)->m_Value = static_cast<unsigned int>(numKills);
        PushToClient(clientID, packet->AsRaw());
    }
}

// RC 06b36d50, IClient +0x13c: SETMISSIONSUCCESSES. Client id by reference.
void CClientImpl::SendServerSetMissionSuccesses(const unsigned int& clientID, int numSuccesses) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETMISSIONSUCCESSES), &packet) != 0)
        return;
    static_cast<CServerSetMissionSuccessesPacket*>(packet)->m_Value =
        static_cast<unsigned int>(numSuccesses);
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b35ef0, IClient +0x1b4: SCANNOTIFY. +0x20 = scannerID, +0x24 = goodID.
void CClientImpl::SendServerScanNotify(unsigned int clientID, unsigned int scannerID, unsigned int goodID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SCANNOTIFY), &packet) != 0)
        return;
    CServerScanNotifyPacket* typed = static_cast<CServerScanNotifyPacket*>(packet);
    typed->Field_0x00 = scannerID;
    typed->Field_0x04 = goodID;
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b365a0, IClient +0xc0: CREATELOOT 0x28. +0x20 = [info], +0x24 = byte [info+4]; per item
// (byte count [info+0x10], stride 0x48 from [info+0xc]) a stack record filled by integer moves
// and appended (06b44b40). Retail quirk kept: the record's orientation takes the item's w, y, x, z
// (x and y swapped, 06b3669c).
void CClientImpl::SendServerCreateLoot(unsigned int clientID, const FServerCreateLootRequest& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CREATELOOT), &packet) != 0)
        return;
    const FServerCreateLootRequest* request = &info;
    CServerCreateLootPacket* typed = static_cast<CServerCreateLootPacket*>(packet);
    typed->m_OwnerID = request->OwnerId;
    typed->m_Kind = static_cast<unsigned char>(request->Kind);
    const FServerLootDesc* desc = request->Items;
    RPCServerLootRecord record;
    std::memset(&record, 0, sizeof(record));
    record.orientation.w = 1.0f;
    for (unsigned int left = request->Count; left != 0; --left, ++desc) {
        record.lootID = desc->LootId;
        record.contentsNickname = desc->ContentsNickname;
        std::memcpy(&record.contentsHitPts, &desc->ContentsHitPts, sizeof(record.contentsHitPts));
        record.units = static_cast<unsigned short>(desc->Units);
        record.containerNickname = desc->ContainerNickname;
        std::memcpy(&record.hitPts, &desc->HitPts, sizeof(record.hitPts));
        record.nameOverride = desc->NameOverride;
        std::memcpy(&record.position, &desc->Position, sizeof(record.position));
        std::memcpy(&record.velocity, &desc->Velocity, sizeof(record.velocity));
        std::memcpy(&record.orientation.w, &desc->Orientation.w, sizeof(record.orientation.w));
        std::memcpy(&record.orientation.x, &desc->Orientation.y, sizeof(record.orientation.x));
        std::memcpy(&record.orientation.y, &desc->Orientation.x, sizeof(record.orientation.y));
        std::memcpy(&record.orientation.z, &desc->Orientation.z, sizeof(record.orientation.z));
        record.markedBy = desc->bMarkedBy;
        record.temporary = desc->bTemporary;
        typed->AddLoot(record);
    }
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b35c40, IClient +0xc4: CREATEMINE 0x2c. Integer moves: +0x20..+0x28 = info +0x00..+0x08,
// word +0x2c = info +0x0c, m_Position = info +0x10, m_Orientation = info +0x1c, m_Velocity = info
// +0x2c, m_AngularVelocity = info +0x38, +0x64 = info +0x44.
void CClientImpl::SendServerCreateMine(unsigned int clientID, const FServerCreateProjectileInfo& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CREATEMINE), &packet) != 0)
        return;
    CServerCreateMinePacket* typed = static_cast<CServerCreateMinePacket*>(packet);
    typed->m_ObjID = info.ObjId;
    typed->m_ArchetypeNickname = info.ArchetypeNickname;
    typed->m_OwnerID = info.OwnerId;
    typed->m_SubObjID = info.SubObjId;
    std::memcpy(&typed->m_Position, &info.Position, sizeof(typed->m_Position));
    std::memcpy(&typed->m_Orientation, &info.Orientation, sizeof(typed->m_Orientation));
    std::memcpy(&typed->m_Velocity, &info.Velocity, sizeof(typed->m_Velocity));
    std::memcpy(&typed->m_AngularVelocity, &info.AngularVelocity, sizeof(typed->m_AngularVelocity));
    typed->m_OwnerPlayer = info.OwnerPlayer;
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b34830, IClient +0x108: SETREPUTATION 0x29. m_Target = [info], m_Affiliation = [info+8];
// m_NameA / m_NameB from info+0x18 / info+0x30 (allocated with no null test); display-name setter
// 06b3f670; the stack relation list (new(8) per relation, integer moves) is deep-copied into the
// packet (06b3f6c0) and freed after the send; m_Attitude = [info+4] as an integer.
void CClientImpl::SendServerSetReputation(unsigned int clientID, const ServerSetReputationInfo& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETREPUTATION), &packet) != 0)
        return;
    CServerSetReputationPacket* typed = static_cast<CServerSetReputationPacket*>(packet);
    typed->m_Target = static_cast<unsigned int>(info.vibeHandle);
    typed->m_Affiliation = info.affiliation;
    typed->m_NameA.m_Size = RPCGetFlattenedFmtStrSize(info.nameA);
    typed->m_NameA.m_Data = static_cast<unsigned char*>(::operator new(typed->m_NameA.m_Size, std::nothrow));
    info.nameA.flatten(typed->m_NameA.m_Data, typed->m_NameA.m_Size);
    typed->m_NameB.m_Size = RPCGetFlattenedFmtStrSize(info.nameB);
    typed->m_NameB.m_Data = static_cast<unsigned char*>(::operator new(typed->m_NameB.m_Size, std::nothrow));
    info.nameB.flatten(typed->m_NameB.m_Data, typed->m_NameB.m_Size);
    typed->SetDisplayName(info.displayName,
        static_cast<unsigned int>(std::wcslen(info.displayName)));
    std::list< ::Reputation::Relation*> local;
    for (unsigned short index = 0; index < info.relationCount; ++index) {
        ::Reputation::Relation* copy = static_cast< ::Reputation::Relation*>(
            ::operator new(sizeof(::Reputation::Relation), std::nothrow));
        copy->GroupId = info.relations[index].GroupId;
        std::memcpy(&copy->Feeling, &info.relations[index].Feeling, sizeof(copy->Feeling));
        local.push_back(copy);
    }
    RPCServerRelationListAppendCopy(typed->m_Relations, local);
    std::memcpy(&typed->m_Attitude, &info.attitude, sizeof(typed->m_Attitude));
    PushToClient(clientID, packet->AsRaw());
    for (std::list< ::Reputation::Relation*>::iterator it = local.begin(); it != local.end(); ++it) {
        if (*it != nullptr) ::operator delete(*it);
    }
}

// RC 06b36080, IClient +0x148: SETGROUPFEELINGS 0x2b. Name setter 06b43920 (strlen + 1); the
// relation list is built as in SendServerSetReputation (count byte [info+0x14], array
// [info+0x10]) and deep-copied (06b43da0).
void CClientImpl::SendServerSetGroupFeelings(unsigned int clientID, const ServerSetGroupFeelingsInfo& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETGROUPFEELINGS), &packet) != 0)
        return;
    CServerSetGroupFeelingsPacket* typed = static_cast<CServerSetGroupFeelingsPacket*>(packet);
    typed->SetName(info.name, static_cast<unsigned int>(std::strlen(info.name)) + 1u);
    std::list< ::Reputation::Relation*> local;
    for (unsigned short index = 0; index < info.relationCount; ++index) {
        ::Reputation::Relation* copy = static_cast< ::Reputation::Relation*>(
            ::operator new(sizeof(::Reputation::Relation), std::nothrow));
        copy->GroupId = info.relations[index].GroupId;
        std::memcpy(&copy->Feeling, &info.relations[index].Feeling, sizeof(copy->Feeling));
        local.push_back(copy);
    }
    RPCServerRelationListAppendCopy(typed->m_Relations, local);
    PushToClient(clientID, packet->AsRaw());
    for (std::list< ::Reputation::Relation*>::iterator it = local.begin(); it != local.end(); ++it) {
        if (*it != nullptr) ::operator delete(*it);
    }
}

// RC 06b37b00, IClient +0x154: REMOTEOBJECTCARGOUPDATE 0x3d. The equipment handle is built with
// all = 0 (only unequipped items) and assigned by 06b45710. Client id by reference.
void CClientImpl::SendServerRemoteObjectCargoUpdate(const unsigned int& clientID, unsigned int objectID,
                                                    const EquipDescVector& cargo, unsigned char flag) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE), &packet) != 0)
        return;
    CServerRemoteObjectCargoUpdatePacket* typed =
        static_cast<CServerRemoteObjectCargoUpdatePacket*>(packet);
    typed->m_Flag = flag;
    typed->m_ObjectID = objectID;
    CRPCServerEquipHandle handle;
    RPCServerEquipHandleFromVector(&cargo, &handle, false);
    typed->AssignEquipment(handle);
    PushToClient(clientID, packet->AsRaw());
}

// ===== end SERVER 0x20..0x3f =====

// ===== SERVER 0x40..0x5b =====
// Same sender shape. BY REF: the client id is taken by reference; by value otherwise.

// RC 06b33e70, 0x49 SETHULLSTATUS, by value; the float moves through x87 into +0x20.
void CClientImpl::SendServerSetHullStatus(unsigned int clientID, float hullStatus) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETHULLSTATUS), &packet) == 0) {
        static_cast<CSetHullStatusPacket*>(packet)->m_Value = hullStatus;
        PushToClient(clientID, packet->AsRaw());
    }
}

// RC 06b34540, 0x5a GFMISSIONVENDORWHYEMPTY, by value: the low byte of reason.
void CClientImpl::SendServerGFMissionVendorWhyEmpty(unsigned int clientID, unsigned int reason) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY), &packet) != 0)
        return;
    static_cast<CServerGFMissionVendorWhyEmptyPacket*>(packet)->m_Value =
        static_cast<unsigned char>(reason);
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b362c0, 0x4a SETGUIDEDTARGET, by value: guidedID, targetID, low word of the third.
void CClientImpl::SendServerSetGuidedTarget(unsigned int clientID, unsigned int guidedID, unsigned int targetID,
                                            unsigned short targetSubObjID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETGUIDEDTARGET), &packet) != 0)
        return;
    CServerSetGuidedTargetPacket* typed = static_cast<CServerSetGuidedTargetPacket*>(packet);
    typed->m_GuidedID = guidedID;
    typed->m_TargetID = targetID;
    typed->m_TargetSubObjID = targetSubObjID;
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b34710, 0x51 USE_ITEM, by value.
void CClientImpl::SendServerUseItem(unsigned int clientID, const PayloadServerUseItem& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_USE_ITEM), &packet) != 0)
        return;
    CServerUseItemPacket* typed = static_cast<CServerUseItemPacket*>(packet);
    typed->m_ObjectID = info.objectID;
    typed->m_EquipID = info.equipID;
    typed->m_Count = info.count;
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b34bc0, 0x56 SENDNNMESSAGE, by value.
void CClientImpl::SendServerSendNNMessage(unsigned int clientID, unsigned int messageID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SENDNNMESSAGE), &packet) == 0) {
        static_cast<CServerSendNNMessagePacket*>(packet)->m_Value = messageID;
        PushToClient(clientID, packet->AsRaw());
    }
}

// RC 06b36a20, 0x45 SET_MISSION_MESSAGE, BY REF. Size from the inlined 06b347e0 walk;
// allocation not null-tested.
void CClientImpl::SendServerSetMissionMessage(const unsigned int& clientID, const SetMissionMessageInfo& message) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SET_MISSION_MESSAGE), &packet) != 0)
        return;
    CServerSetMissionMessagePacket* typed = static_cast<CServerSetMissionMessagePacket*>(packet);
    typed->m_TextSize = RPCGetFlattenedFmtStrSize(message.text);
    typed->m_TextData = static_cast<unsigned char*>(::operator new(typed->m_TextSize, std::nothrow));
    message.text.flatten(typed->m_TextData, typed->m_TextSize);
    typed->m_Type = message.type;
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b36760, 0x5b MISSIONSAVEA, by value.
void CClientImpl::SendServerMissionSaveA(unsigned int clientID, unsigned long missionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_MISSIONSAVEA), &packet) == 0) {
        static_cast<CServerMissionSaveAPacket*>(packet)->m_Value = missionID;
        PushToClient(clientID, packet->AsRaw());
    }
}

// RC 06b367a0, 0x46 MARKOBJ, BY REF: objectID, low byte of markType.
void CClientImpl::SendServerMarkObj(const unsigned int& clientID, unsigned int objectID, int markType) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_MARKOBJ), &packet) != 0)
        return;
    CServerMarkObjPacket* typed = static_cast<CServerMarkObjPacket*>(packet);
    typed->m_ObjectID = objectID;
    typed->m_MarkType = static_cast<unsigned char>(markType);
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b367f0, 0x47 CFGINTERFACENOTIFICATION, BY REF: two dwords and the raw byte of info.
void CClientImpl::SendServerCfgInterfaceNotification(const unsigned int& clientID,
                                                     const PayloadServerCfgInterfaceNotification& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CFGINTERFACENOTIFICATION), &packet) != 0)
        return;
    CServerCfgInterfaceNotificationPacket* typed =
        static_cast<CServerCfgInterfaceNotificationPacket*>(packet);
    typed->m_NotifType = info.notifType;
    typed->m_Param = info.param;
    typed->m_Enable = info.enable;
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b36d90, 0x40 SETMISSIONFAILURES, BY REF.
void CClientImpl::SendServerSetMissionFailures(const unsigned int& clientID, int numFailures) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETMISSIONFAILURES), &packet) != 0)
        return;
    static_cast<CServerSetMissionFailuresPacket*>(packet)->m_Value =
        static_cast<unsigned int>(numFailures);
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b364a0, 0x44 REQUEST_RETURNED, BY REF: shipID and the low bytes of the last three.
void CClientImpl::SendServerRequestReturned(const unsigned int& clientID, unsigned int shipID, int requestType,
                                            int response, int extra) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_REQUEST_RETURNED), &packet) != 0)
        return;
    CServerRequestReturnedPacket* typed = static_cast<CServerRequestReturnedPacket*>(packet);
    typed->m_ObjectID = shipID;
    typed->m_RequestType = static_cast<unsigned char>(requestType);
    typed->m_Response = static_cast<unsigned char>(response);
    typed->m_DockPort = static_cast<unsigned char>(extra);
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b37bb0, 0x55 OBJECTCARGOUPDATE, BY REF: objectID, then EquipDesc word +0x02, dword +0x04,
// word +0x14, float +0x10 (x87), raw byte +0x18.
void CClientImpl::SendServerObjectCargoUpdate(const unsigned int& clientID, unsigned int objectID,
                                              const EquipDesc& item) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_OBJECTCARGOUPDATE), &packet) != 0)
        return;
    CServerObjectCargoUpdatePacket* typed = static_cast<CServerObjectCargoUpdatePacket*>(packet);
    typed->m_ObjectID = objectID;
    typed->m_EquipID = item.Id;
    typed->m_ArchID = item.ArchId;
    typed->m_Count = static_cast<unsigned short>(item.Count);
    typed->m_Status = item.Health;
    typed->m_Mission = *reinterpret_cast<const unsigned char*>(&item.bMission);
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b37c30, 0x41 BURNFUSE, BY REF: every field an integer move (the two floats included).
void CClientImpl::SendServerBurnFuse(const unsigned int& clientID, const ServerBurnFuseInfo& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_BURNFUSE), &packet) != 0)
        return;
    CServerBurnFusePacket* typed = static_cast<CServerBurnFusePacket*>(packet);
    typed->m_SourceID = info.sourceID;
    typed->m_ObjectID = info.objectID;
    typed->m_FuseID = info.fuseID;
    typed->m_SubObjID = info.subObjID;
    std::memcpy(&typed->m_AtT, &info.atT, sizeof(typed->m_AtT));
    std::memcpy(&typed->m_Lifetime, &info.lifetime, sizeof(typed->m_Lifetime));
    typed->m_Lit = info.lit;
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b36950, 0x4b SET_CAMERA, BY REF: the nine dwords of info by integer moves.
void CClientImpl::SendServerSetCamera(const unsigned int& clientID, const PayloadServerSetCamera& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SET_CAMERA), &packet) != 0)
        return;
    CServerSetCameraPacket* typed = static_cast<CServerSetCameraPacket*>(packet);
    std::memcpy(&typed->m_Position.x, &info.position.x, sizeof(typed->m_Position.x));
    std::memcpy(&typed->m_Position.y, &info.position.y, sizeof(typed->m_Position.y));
    std::memcpy(&typed->m_Position.z, &info.position.z, sizeof(typed->m_Position.z));
    std::memcpy(&typed->m_Orientation.w, &info.orient.w, sizeof(typed->m_Orientation.w));
    std::memcpy(&typed->m_Orientation.x, &info.orient.x, sizeof(typed->m_Orientation.x));
    std::memcpy(&typed->m_Orientation.y, &info.orient.y, sizeof(typed->m_Orientation.y));
    std::memcpy(&typed->m_Orientation.z, &info.orient.z, sizeof(typed->m_Orientation.z));
    std::memcpy(&typed->m_Fov, &info.fov, sizeof(typed->m_Fov));
    std::memcpy(&typed->m_Aspect, &info.aspect, sizeof(typed->m_Aspect));
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b369e0, 0x4c REVERT_CAMERA, BY REF: header only.
void CClientImpl::SendServerRevertCamera(const unsigned int& clientID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_REVERT_CAMERA), &packet) == 0) {
        PushToClient(clientID, packet->AsRaw());
    }
}

// RC 06b36910, 0x43 SET_STORY_CUE, BY REF: the cue id is read through cueID too.
void CClientImpl::SendServerSetStoryCue(const unsigned int& clientID, const unsigned int& cueID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SET_STORY_CUE), &packet) == 0) {
        static_cast<CServerSetStoryCuePacket*>(packet)->m_Value = cueID;
        PushToClient(clientID, packet->AsRaw());
    }
}

// RC 06b380c0, 0x53 FORMATION_UPDATE, by value: leaderID, then offset (Vector) by integer moves.
void CClientImpl::SendServerFormationUpdate(unsigned int clientID, unsigned int leaderID, const Vector& offset) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_FORMATION_UPDATE), &packet) != 0)
        return;
    CServerFormationUpdatePacket* typed = static_cast<CServerFormationUpdatePacket*>(packet);
    typed->m_LeaderID = leaderID;
    std::memcpy(&typed->m_Offset.x, &offset.x, sizeof(typed->m_Offset.x));
    std::memcpy(&typed->m_Offset.y, &offset.y, sizeof(typed->m_Offset.y));
    std::memcpy(&typed->m_Offset.z, &offset.z, sizeof(typed->m_Offset.z));
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b38120, 0x57 SET_MUSIC, by value; fade moves through x87.
void CClientImpl::SendServerSetMusic(unsigned int clientID, unsigned int spaceMusic, unsigned int dangerMusic,
                                     unsigned int battleMusic, unsigned int overrideMusic, bool flag,
                                     float fade) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SET_MUSIC), &packet) != 0)
        return;
    CServerSetMusicPacket* typed = static_cast<CServerSetMusicPacket*>(packet);
    typed->m_SpaceMusic = spaceMusic;
    typed->m_DangerMusic = dangerMusic;
    typed->m_BattleMusic = battleMusic;
    typed->m_OverrideMusic = overrideMusic;
    typed->m_NoLoop = static_cast<unsigned char>(flag);
    typed->m_Fade = fade;
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b381a0, 0x58 CANCEL_MUSIC, by value: header only.
void CClientImpl::SendServerCancelMusic(unsigned int clientID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CANCEL_MUSIC), &packet) == 0) {
        PushToClient(clientID, packet->AsRaw());
    }
}

// RC 06b381d0, 0x59 PLAY_SOUND_EFFECT, by value.
void CClientImpl::SendServerPlaySoundEffect(unsigned int clientID, unsigned int soundID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_PLAY_SOUND_EFFECT), &packet) == 0) {
        static_cast<CServerPlaySoundEffectPacket*>(packet)->m_Value = soundID;
        PushToClient(clientID, packet->AsRaw());
    }
}

// RC 06b35e80, 0x4d LOADHINT: hint is used with no null test. Serialize (vtable +4), data
// setter 06b42f40, +0x28 = BaseHint::Kind, CleanUp (vtable +0xc) before the send.
void CClientImpl::SendServerLoadHint(const unsigned int& clientID, BaseHint* hint) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_LOADHINT), &packet) != 0)
        return;
    CServerLoadHintPacket* typed = static_cast<CServerLoadHintPacket*>(packet);
    unsigned char* serialized = nullptr;
    const unsigned int serializedSize = hint->Serialize(&serialized);
    typed->SetData(serialized, serializedSize);
    typed->m_Kind = hint->Kind;
    hint->CleanUp(serialized);
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b35f40, 0x4e SETDIRECTIVE, BY REF: copied field by field (padding bytes not copied).
void CClientImpl::SendServerSetDirective(const unsigned int& clientID, const PayloadServerSetDirective& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETDIRECTIVE), &packet) == 0) {
        static_cast<CServerSetDirectivePacket*>(packet)->SetDirective(info);
        PushToClient(clientID, packet->AsRaw());
    }
}

// RC 06b37fc0, 0x52 PLAYERLIST m_Kind 1, by value; entry setter 06b466f0.
void CClientImpl::SendServerPlayerListAdd(unsigned int clientID, const wchar_t* name, unsigned int playerID,
                                          bool alreadyPresent) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_PLAYERLIST), &packet) != 0)
        return;
    CServerPlayerListPacket* typed = static_cast<CServerPlayerListPacket*>(packet);
    typed->m_Kind = PLAYER_LIST_KIND_ENTRY;
    typed->m_AlreadyPresent = static_cast<unsigned char>(alreadyPresent);
    typed->SetEntry(name, playerID);
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b38020, 0x52 PLAYERLIST m_Kind 2, by value.
void CClientImpl::SendServerPlayerListRemove(unsigned int clientID, unsigned int playerID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_PLAYERLIST), &packet) != 0)
        return;
    CServerPlayerListPacket* typed = static_cast<CServerPlayerListPacket*>(packet);
    typed->m_Kind = PLAYER_LIST_KIND_DROP;
    typed->SetEntry(nullptr, playerID);
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b38070, 0x52 PLAYERLIST m_Kind 0, by value.
void CClientImpl::SendServerPlayerListClear(unsigned int clientID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_PLAYERLIST), &packet) != 0)
        return;
    CServerPlayerListPacket* typed = static_cast<CServerPlayerListPacket*>(packet);
    typed->m_Kind = PLAYER_LIST_KIND_CLEAR;
    typed->SetEntry(nullptr, 0u);
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b33eb0, 0x48 SETCOLLISIONGROUPS, by value; list assignment 06b3a360.
void CClientImpl::SendServerSetCollisionGroups(unsigned int clientID, const std::list<CollisionGroupDesc>& groups) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SETCOLLISIONGROUPS), &packet) == 0) {
        static_cast<CServerSetCollisionGroupsPacket*>(packet)->SetGroups(groups);
        PushToClient(clientID, packet->AsRaw());
    }
}

// RC 06b34a80, 0x4f SENDCOMM, by value (23 argument dwords). Retail copies the by-value Costume
// (13 dwords) to a stack local and the accessory loop reads ids[i] = local[4 + i] for i < the
// count (stored to +0x5c first and re-read each pass, signed), unbounded. Past the local lies
// retail's own frame -- the return address, then the 23 argument dwords -- so frame reproduces
// that memory for counts up to 33: i = 8 rewrites the count with itself, i = 9 writes the
// return-address slot into +0x60 (overwritten by captionIDs, so 0 here), i = 10 puts clientID into
// +0x64, which is then handed to operator delete, as retail does. Counts above 33 read past
// frame as retail reads past its caller's arguments (undefined; writes past the 0x78-byte packet
// already start at i = 15 in both). m_TextIDs: new(m_TextCount * 4) with no null test, signed
// bound; duration through x87.
void CClientImpl::SendServerSendComm(unsigned int clientID, unsigned int senderID, unsigned int receiverID,
                                     unsigned int voiceID, Costume commCostume, unsigned int captionIDs,
                                     const unsigned int* textIDs, int textCount, unsigned int permutationIDs,
                                     float duration, bool receiverIsOwnShip) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_SENDCOMM), &packet) != 0)
        return;
    CServerSendCommPacket* typed = static_cast<CServerSendCommPacket*>(packet);
    typed->m_SenderID = senderID;
    typed->m_ReceiverID = receiverID;
    typed->m_VoiceID = voiceID;
    // The retail frame image as raw dwords: the costume local, the return-address slot,
    // then the 23 argument dwords (the costume a second time among them). The pointer,
    // float and bool arguments enter as their stack-slot bits; the bool's slot holds 0/1
    // here where retail's upper three bytes are whatever its caller pushed (frame[36] is
    // read only at a count of 33).
    static_assert(sizeof(Costume) == 13 * sizeof(unsigned int), "Costume is 13 dwords");
    unsigned int frame[37];
    std::memcpy(&frame[0], &commCostume, sizeof(Costume));
    frame[13] = 0u;
    frame[14] = clientID;
    frame[15] = senderID;
    frame[16] = receiverID;
    frame[17] = voiceID;
    std::memcpy(&frame[18], &commCostume, sizeof(Costume));
    frame[31] = captionIDs;
    frame[32] = static_cast<unsigned int>(reinterpret_cast<uintptr_t>(textIDs));
    frame[33] = static_cast<unsigned int>(textCount);
    frame[34] = permutationIDs;
    frame[35] = BitCast<unsigned int>(duration);
    frame[36] = static_cast<unsigned int>(receiverIsOwnShip);
    typed->m_Body.PartIds[0] = commCostume.PartIds[0];
    typed->m_Body.PartIds[1] = commCostume.PartIds[1];
    typed->m_Body.PartIds[2] = commCostume.PartIds[2];
    typed->m_Body.PartIds[3] = commCostume.PartIds[3];
    typed->m_Body.AccessoryCount = commCostume.AccessoryCount;
    unsigned int* ids = &typed->m_Body.AccessoryIds[0];
    for (int index = 0; index < static_cast<int>(typed->m_Body.AccessoryCount); ++index) {
        ids[index] = frame[4 + index];
    }
    typed->m_CaptionIDs = captionIDs;
    if (typed->m_TextIDs != nullptr) ::operator delete(typed->m_TextIDs);
    typed->m_TextIDs = static_cast<unsigned int*>(
        ::operator new(static_cast<unsigned int>(textCount) * 4u, std::nothrow));
    typed->m_TextCount = static_cast<signed char>(textCount);
    for (int index = 0; index < textCount; ++index) {
        typed->m_TextIDs[index] = textIDs[index];
    }
    typed->m_PermutationIDs = permutationIDs;
    typed->m_Duration = duration;
    typed->m_ReceiverIsOwnShip = static_cast<unsigned char>(receiverIsOwnShip);
    PushToClient(clientID, packet->AsRaw());
}

// The eight MISCOBJUPDATE senders (0x54), all by value, through the setters RC 06b45830..06b45a60.
// RC 06b37cb0: +0x28 (0x08) = objectID, +0x34 (0x01) = groupID.
void CClientImpl::SendServerMiscObjUpdateObjectGroup(unsigned int clientID, unsigned int objectID, unsigned int groupID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_MISCOBJUPDATE), &packet) != 0)
        return;
    CServerMiscObjUpdatePacket* typed = static_cast<CServerMiscObjUpdatePacket*>(packet);
    typed->SetObjectID(objectID);
    typed->SetGroupID(groupID);
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b37d50: +0x38 = missionID, +0x3c = missionSetBy (0x02).
void CClientImpl::SendServerMiscObjUpdateMission(unsigned int clientID, unsigned int missionID, unsigned int missionSetBy) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_MISCOBJUPDATE), &packet) == 0) {
        static_cast<CServerMiscObjUpdatePacket*>(packet)->SetMission(missionID, missionSetBy);
        PushToClient(clientID, packet->AsRaw());
    }
}

// RC 06b37ef0: the text (0x10) assigned from motd, no null test.
void CClientImpl::SendServerMiscObjUpdateMotd(unsigned int clientID, const std::wstring& motd) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_MISCOBJUPDATE), &packet) == 0) {
        static_cast<CServerMiscObjUpdatePacket*>(packet)->SetText(motd);
        PushToClient(clientID, packet->AsRaw());
    }
}

// RC 06b37d00: +0x28 (0x08) = objectID, +0x54 (0x20) = affiliation.
void CClientImpl::SendServerMiscObjUpdateAffiliation(unsigned int clientID, unsigned int objectID,
                                                     unsigned int affiliation) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_MISCOBJUPDATE), &packet) != 0)
        return;
    CServerMiscObjUpdatePacket* typed = static_cast<CServerMiscObjUpdatePacket*>(packet);
    typed->SetObjectID(objectID);
    typed->SetAffiliation(affiliation);
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b37da0: +0x24 (0x04) = playerID, the low word of rank into +0x2c (0x40).
void CClientImpl::SendServerMiscObjUpdateRank(unsigned int clientID, unsigned int playerID, int rank) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_MISCOBJUPDATE), &packet) != 0)
        return;
    CServerMiscObjUpdatePacket* typed = static_cast<CServerMiscObjUpdatePacket*>(packet);
    typed->SetPlayerID(playerID);
    typed->SetRank(static_cast<unsigned short>(rank));
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b37e50: +0x24 (0x04) = playerID, +0x34 (0x01) = groupID.
void CClientImpl::SendServerMiscObjUpdatePlayerGroup(unsigned int clientID, unsigned int playerID, unsigned int groupID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_MISCOBJUPDATE), &packet) != 0)
        return;
    CServerMiscObjUpdatePacket* typed = static_cast<CServerMiscObjUpdatePacket*>(packet);
    typed->SetPlayerID(playerID);
    typed->SetGroupID(groupID);
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b37ea0: +0x24 (0x04) = playerID, +0x30 (0x80) = systemID.
void CClientImpl::SendServerMiscObjUpdateSystem(unsigned int clientID, unsigned int playerID, unsigned int systemID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_MISCOBJUPDATE), &packet) != 0)
        return;
    CServerMiscObjUpdatePacket* typed = static_cast<CServerMiscObjUpdatePacket*>(packet);
    typed->SetPlayerID(playerID);
    typed->SetSystemID(systemID);
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b37df0: every element of memberIDs, first to last (the end re-read each pass), through
// the id setter 06b45a60; no null test.
void CClientImpl::SendServerMiscObjUpdateFormation(unsigned int clientID, const std::vector<unsigned int>& memberIDs) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_MISCOBJUPDATE), &packet) != 0)
        return;
    CServerMiscObjUpdatePacket* typed = static_cast<CServerMiscObjUpdatePacket*>(packet);
    for (std::vector<unsigned int>::const_iterator it = memberIDs.begin(); it != memberIDs.end(); ++it) {
        typed->AddID(*it);
    }
    PushToClient(clientID, packet->AsRaw());
}

// RC 06b34c50, 0x42 CREATESOLAR, by value. Block fill 06b382f0, +0x9c = info+0xad, +0x9d =
// info+0xa8 (raw bytes); outside single player, affiliation +0xb0, attitude +0xb4, then m_NameA
// +0xa0/+0xa4 and m_NameB +0xa8/+0xac (allocations not null-tested).
void CClientImpl::SendServerCreateSolar(unsigned int clientID, const CSolarCreateInfo& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_SERVER, FLPacketOpcode(FLPACKET_SERVER_CREATESOLAR), &packet) != 0)
        return;
    CServerCreateSolarPacket* typed = static_cast<CServerCreateSolarPacket*>(packet);
    RPCServerCreateObjectFill(&info, &typed->m_Object);
    typed->m_Destructible = info.bDestructible;
    typed->m_MarkedBy = info.bMarkedBy;
    if (!SinglePlayer()) {
        Reputation::Vibe::GetAffiliation(typed->m_Object.m_VibeGroupID, typed->m_Affiliation, false);
        Reputation::Vibe::AttitudeTowards(typed->m_Object.m_VibeGroupID, info.VibeOtherGroupId,
            typed->m_Attitude);
        FmtStr nameA;
        FmtStr nameB;
        const wchar_t* displayName = nullptr;
        Reputation::Vibe::GetName(typed->m_Object.m_VibeGroupID, nameA, nameB, displayName);
        typed->m_NameASize = RPCGetFlattenedFmtStrSize(nameA);
        typed->m_NameA = static_cast<unsigned char*>(::operator new(typed->m_NameASize, std::nothrow));
        nameA.flatten(typed->m_NameA, typed->m_NameASize);
        typed->m_NameBSize = RPCGetFlattenedFmtStrSize(nameB);
        typed->m_NameB = static_cast<unsigned char*>(::operator new(typed->m_NameBSize, std::nothrow));
        nameB.flatten(typed->m_NameB, typed->m_NameBSize);
    }
    PushToClient(clientID, packet->AsRaw());
}

// ===== end SERVER 0x40..0x5b =====
