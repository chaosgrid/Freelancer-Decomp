// CClientImpl's senders for the server packets: each IClient::SendServer* call
// allocates a packet from the packet factory, fills it from the arguments and pushes it to the
// client.
//
// The class is declared in ClientImpl.h; the packet codecs are in RemoteCommon.
//
// Retail: RemoteClient.dll, class CClientImpl.

#include "ClientImpl.h"
#include "../RemoteCommon/ServerChannelCodecs.h"
#include "../RemoteCommon/ServerChannelCodecs01To1F.h"
#include "../RemoteCommon/ServerChannelCodecs20To3F.h"
#include "../RemoteCommon/ServerChannelCodecs40To5B.h"
#include "RPC/IClientArgs.h"        // PLAYER_LIST_KIND_* (0x52 PLAYERLIST), MineExplosion (EXPLODEASTEROIDMINE)
#include "Server/CharacterSet.h" // CharacterSet (SendServerCharacterInfo)
#include "Server/CreateInfo.h"   // CShipCreateInfo (SendServerCreateShip)
#include "Common/Reputation.h"   // Reputation::Vibe (SendServerCreateShip)
#include "Port/BitCast.h"
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <list>
#include <new>

void CClientImpl::SendServerLoginResponse(unsigned int clientID, const unsigned char& status) {
    // Retail only sends the answer. The port also notes an accepted login, which opens the
    // connection to every client packet type (CRemoteClientProxy::OnReceive).
    if (status == LOGIN_ACCEPTED)
        RemoteClientMarkLoginAccepted(clientID);
    CLoginResponsePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_LOGINRESPONSE, &packet) == 0)
    {
        packet->Value = status;
        PushToClient(clientID, packet);
    }
}

void CClientImpl::SendServerSetShipArch(unsigned int clientID, unsigned int shipArchID) {
    CSetShipArchPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SETSHIPARCH, &packet) == 0)
    {
        packet->Value = shipArchID;
        PushToClient(clientID, packet);
    }
}

// ===== SERVER 0x01..0x1f =====
// Every sender: m_PacketFactory->AllocateAs(FLPACKET_SERVER_..., &packet) (Allocate 06b3b480); on
// success fill the payload and PushToClient. An allocation failure sends nothing. The client id is
// never in the payload.
// "RC xxxx, IClient +0xNN" headers give the RemoteClient.dll body and its IClient vtable slot.

// RC 06b35350, IClient +0x34: CHARACTERINFO (= rpclocal 06d89890). Walks the NULL-terminated
// MetaList; every record is converted and appended (hops 1 and 2 folded). A null entry appends
// the PREVIOUS entry's copy again, so hop 2 ships that record twice; the port converts the
// previous source again (same bytes). Before the first record that copy is an uninitialised
// stack slot; the port reads it as null, which hop 2 skips: a nondeterministic retail read made
// deterministic. Then +0x20 = SaveFailureCount.
void CClientImpl::SendServerCharacterInfo(unsigned int clientID, const CharacterSet& characters) {
    CDAPCharacterInfo* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_CHARACTERINFO, &packet) != 0) return;
    const CharacterSet* source = &characters;
    const CharacterSet::CharacterInfo* previous = nullptr;
    for (const MetaNode<CharacterSet::CharacterInfo>* node = source->Characters.GetHead();
         node != nullptr; node = node->Next) {
        const CharacterSet::CharacterInfo* info = node->Data;
        if (info == nullptr) {
            info = previous;
            if (info == nullptr) continue;
        }
        // new(0x27c); the null test only skips the ctor, the conversion runs on the result
        // either way: reproduced on purpose.
        RPCServerCharacterRecord* record = new (std::nothrow) RPCServerCharacterRecord();
        record->FillFromInfo(info);
        packet->Records.push_back(record);
        previous = info;
    }
    packet->SaveFailureCount = source->SaveFailureCount;
    PushToClient(clientID, packet);
}

// RC 06b34660, IClient +0xfc: DAMAGEOBJECT (= rpclocal 06d88c10). +0x20 = objectID; the
// DamageList assignment is 06b3e690.
void CClientImpl::SendServerDamageObject(unsigned int clientID, unsigned int objectID, const DamageList& damage) {
    CDAPDamageSpaceObj* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_DAMAGEOBJECT, &packet) != 0)
        return;
    packet->ObjectID = objectID;
    packet->Damage = damage;
    PushToClient(clientID, packet);
}

// RC 06b35af0, IClient +0x38: CHARSELECTVERIFIED. The double is copied as two integer dwords,
// not through the FPU.
void CClientImpl::SendServerCharSelectVerified(unsigned int clientID, const ServerCharSelectVerifiedInfo& info) {
    CServerCharSelectVerifiedPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_CHARSELECTVERIFIED, &packet) != 0)
        return;
    packet->RepInstance = (unsigned int)info.VibeHandle;
    std::memcpy(&packet->Time, &info.ServerTime, sizeof(packet->Time));
    PushToClient(clientID, packet);
}

// RC 06b34120, IClient +0x70: SETSTARTROOM.
void CClientImpl::SendServerSetStartRoom(unsigned int clientID, unsigned int baseID, unsigned int roomID) {
    CServerSetStartRoomPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SETSTARTROOM, &packet) != 0)
        return;
    packet->Field_0x00 = baseID;
    packet->Field_0x04 = roomID;
    PushToClient(clientID, packet);
}

// RC 06b34c00, IClient +0xdc: DESTROYOBJECT from {dword, byte}.
void CClientImpl::SendServerDestroyObject(unsigned int clientID, const ServerDestroyObjectInfo& info) {
    CServerDestroyObjectPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_DESTROYOBJECT, &packet) != 0)
        return;
    packet->ObjectID = info.ObjectID;
    packet->DestroyType = info.DestroyType;
    PushToClient(clientID, packet);
}

// RC 06b35230, IClient +0xe0: ACTIVATEOBJECT; native store order +0x20, +0x28, then the raw
// byte +0x24.
void CClientImpl::SendServerActivateObject(unsigned int clientID, const PayloadServerActivateObject& info) {
    CServerActivateObjectPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_ACTIVATEOBJECT, &packet) != 0)
        return;
    packet->ObjectID = info.ObjectID;
    packet->ActivateParam = info.ActivateParam;
    packet->Activate = info.Activate;
    PushToClient(clientID, packet);
}

// RC 06b36450, IClient +0xec: LAND; native store order [0], [8], [4].
void CClientImpl::SendServerLand(unsigned int clientID, const ServerLandInfo& info) {
    CServerLandPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_LAND, &packet) != 0)
        return;
    packet->Field_0x00 = info.ShipID;
    packet->Field_0x08 = info.BaseID;
    packet->Field_0x04 = info.DockID;
    PushToClient(clientID, packet);
}

// RC 06b35b40, IClient +0xf0: LAUNCH. Argument struct {3 dwords, orientation +0x0c,
// position +0x1c}; both blocks move as integer dwords, position first.
void CClientImpl::SendServerLaunch(unsigned int clientID, const ServerLaunchInfo& info) {
    CServerLaunchPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_LAUNCH, &packet) != 0)
        return;
    packet->ShipID = info.ShipID;
    packet->LaunchObjID = info.LaunchObjID;
    packet->LaunchPosIndex = info.LaunchPosIndex;
    std::memcpy(&packet->Position, &info.Position, sizeof(packet->Position));
    std::memcpy(&packet->Orientation, &info.Orientation, sizeof(packet->Orientation));
    PushToClient(clientID, packet);
}

// GF list senders 0x0e..0x1f.

// RC 06b34170, IClient +0x74: GFDESTROYCHARACTER 0x15; +0x20 = roomID, +0x24 = key.
void CClientImpl::SendServerGFDestroyCharacter(unsigned int clientID, unsigned int roomID, unsigned int key) {
    CServerGFDestroyCharacterPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_GFDESTROYCHARACTER, &packet) != 0)
        return;
    packet->Field_0x00 = roomID;
    packet->Field_0x04 = key;
    PushToClient(clientID, packet);
}

// RC 06b34210, IClient +0x7c: GFCOMPLETECHARLIST 0x0f; +0x20 = roomID.
void CClientImpl::SendServerGFCompleteCharList(unsigned int clientID, unsigned int roomID) {
    CServerGFCompleteCharListPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_GFCOMPLETECHARLIST, &packet) == 0) {
        packet->Value = roomID;
        PushToClient(clientID, packet);
    }
}

// RC 06b34250, IClient +0x80: GFSCRIPTBEHAVIOR 0x1a; set helper 06b3d130 (new(size) + copy).
void CClientImpl::SendServerGFScriptBehavior(unsigned int clientID, const unsigned char* data, unsigned int size) {
    CServerGFScriptBehaviorPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_GFSCRIPTBEHAVIOR, &packet) == 0) {
        packet->SetData(data, size);
        PushToClient(clientID, packet);
    }
}

// RC 06b342a0, IClient +0x84: GFDESTROYSCRIPTBEHAVIOR 0x17; +0x20 = roomID, +0x24 = behaviorID.
void CClientImpl::SendServerGFDestroyScriptBehavior(unsigned int clientID, unsigned int roomID, unsigned int behaviorID) {
    CServerGFDestroyScriptBehaviorPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR, &packet) != 0)
        return;
    packet->Field_0x00 = roomID;
    packet->Field_0x04 = behaviorID;
    PushToClient(clientID, packet);
}

// RC 06b342f0, IClient +0x88: GFCOMPLETESCRIPTBEHAVIORLIST 0x11; +0x20 = roomID.
void CClientImpl::SendServerGFCompleteScriptBehaviorList(unsigned int clientID, unsigned int roomID) {
    CServerGFCompleteScriptBehaviorListPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST, &packet) == 0) {
        packet->Value = roomID;
        PushToClient(clientID, packet);
    }
}

// RC 06b34330, IClient +0x8c: GFUPDATEAMBIENTSCRIPT 0x1f; set helper 06b3d490 (data +0x20,
// size +0x24).
void CClientImpl::SendServerGFUpdateAmbientScript(unsigned int clientID, const unsigned char* data, unsigned int size) {
    CServerGFUpdateAmbientScriptPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT, &packet) == 0) {
        packet->SetData(data, size);
        PushToClient(clientID, packet);
    }
}

// RC 06b34380, IClient +0x90: GFDESTROYAMBIENTSCRIPT 0x19; native store order +0x24 = key,
// then +0x20 = roomID.
void CClientImpl::SendServerGFDestroyAmbientScript(unsigned int clientID, unsigned int roomID, unsigned int key) {
    CServerGFDestroyAmbientScriptPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT, &packet) != 0)
        return;
    packet->Field_0x04 = key;
    packet->Field_0x00 = roomID;
    PushToClient(clientID, packet);
}

// RC 06b343d0, IClient +0x94: GFCOMPLETEAMBIENTSCRIPTLIST 0x13; +0x20 = roomID.
void CClientImpl::SendServerGFCompleteAmbientScriptList(unsigned int clientID, unsigned int roomID) {
    CServerGFCompleteAmbientScriptListPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST, &packet) == 0) {
        packet->Value = roomID;
        PushToClient(clientID, packet);
    }
}

// RC 06b34410, IClient +0x98: GFDESTROYMISSIONCOMPUTER 0x16; native store order +0x24 = key,
// then +0x20 = baseID.
void CClientImpl::SendServerGFDestroyMissionComputer(unsigned int clientID, unsigned int baseID, unsigned int key) {
    CServerGFDestroyMissionComputerPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER, &packet) != 0)
        return;
    packet->Field_0x04 = key;
    packet->Field_0x00 = baseID;
    PushToClient(clientID, packet);
}

// RC 06b34460, IClient +0x9c: GFUPDATEMISSIONCOMPUTER 0x1d; set helper 06b3d9b0.
void CClientImpl::SendServerGFUpdateMissionComputer(unsigned int clientID, const unsigned char* data, unsigned int size) {
    CServerGFUpdateMissionComputerPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER, &packet) == 0) {
        packet->SetData(data, size);
        PushToClient(clientID, packet);
    }
}

// RC 06b344b0, IClient +0xa0: GFCOMPLETEMISSIONCOMPUTERLIST 0x10; +0x20 = baseID.
void CClientImpl::SendServerGFCompleteMissionComputerList(unsigned int clientID, unsigned int baseID) {
    CServerGFCompleteMissionComputerListPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST, &packet) == 0) {
        packet->Value = baseID;
        PushToClient(clientID, packet);
    }
}

// RC 06b34580, IClient +0xac: GFDESTROYNEWSBROADCAST 0x14; +0x20 = baseID, +0x24 = key.
void CClientImpl::SendServerGFDestroyNewsBroadcast(unsigned int clientID, unsigned int baseID, unsigned int key) {
    CServerGFDestroyNewsBroadcastPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_GFDESTROYNEWSBROADCAST, &packet) != 0)
        return;
    packet->Field_0x00 = baseID;
    packet->Field_0x04 = key;
    PushToClient(clientID, packet);
}

// RC 06b345d0, IClient +0xb0: GFUPDATENEWSBROADCAST 0x1e; set helper 06b3e200.
void CClientImpl::SendServerGFUpdateNewsBroadcast(unsigned int clientID, const unsigned char* data, unsigned int size) {
    CServerGFUpdateNewsBroadcastPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_GFUPDATENEWSBROADCAST, &packet) == 0) {
        packet->SetData(data, size);
        PushToClient(clientID, packet);
    }
}

// RC 06b34620, IClient +0xb4: GFCOMPLETENEWSBROADCASTLIST 0x0e; +0x20 = baseID.
void CClientImpl::SendServerGFCompleteNewsBroadcastList(unsigned int clientID, unsigned int baseID) {
    CServerGFCompleteNewsBroadcastListPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST, &packet) == 0) {
        packet->Value = baseID;
        PushToClient(clientID, packet);
    }
}

// RC 06b3f970 (thiscall on the CREATESHIP packet): +0xd8 = length, +0xdc = new(2 * length + 2),
// untested.
void CServerCreateShipPacket::SetDisplayName(const wchar_t* name) {
    if (name == nullptr) return;
    DisplayNameLength = (int)std::wcslen(name);
    DisplayName = static_cast<wchar_t*>(::operator new(
        (unsigned int)DisplayNameLength * 2 + 2u, std::nothrow));
    std::wcscpy(DisplayName, name);
}

// RC 06b34ed0, IClient +0xbc: CREATESHIP. Every store is an integer move. In MP the vibe's
// display name ships when it is non-empty, else its two FmtStr names flattened (each sized like
// RC 06b347e0, operator new'd untested, flatten's return ignored); then the vibe's affiliation
// and its attitude towards info's second group.
void CClientImpl::SendServerCreateShip(unsigned int clientID, const CShipCreateInfo& info) {
    CServerCreateShipPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_CREATESHIP, &packet) != 0) return;
    RPCServerCreateObjectFill(&info, &packet->Object);
    packet->UsingTradelane = info.UsingTradelane;
    packet->OwnerPlayer = info.OwnerPlayer;
    packet->GroupNameID = (unsigned short)(info.GroupNameID & 0xffff);
    packet->ReputationRank = (unsigned char)(info.ReputationRank & 0xff);
    std::memcpy(&packet->Throttle, &info.Throttle, sizeof(packet->Throttle));
    std::memcpy(&packet->Velocity, &info.Velocity, sizeof(packet->Velocity));
    std::memcpy(&packet->AngularVelocity, &info.AngularVelocity, sizeof(packet->AngularVelocity));
    packet->MarkedBy = info.MarkedBy;
    packet->GroupID = (unsigned short)(info.GroupID & 0xffff);
    if (!SinglePlayer()) {
        FmtStr nameA;
        FmtStr nameB;
        const wchar_t* displayName = nullptr;
        Reputation::Vibe::GetName(packet->Object.VibeGroupID, nameA, nameB, displayName);
        if (displayName != nullptr && std::wcslen(displayName) != 0) {
            packet->SetDisplayName(displayName);
        } else {
            packet->NameASize = RPCGetFlattenedFmtStrSize(nameA);
            packet->NameA = static_cast<unsigned char*>(
                ::operator new(packet->NameASize, std::nothrow));
            nameA.Flatten(packet->NameA, packet->NameASize);
            packet->NameBSize = RPCGetFlattenedFmtStrSize(nameB);
            packet->NameB = static_cast<unsigned char*>(
                ::operator new(packet->NameBSize, std::nothrow));
            nameB.Flatten(packet->NameB, packet->NameBSize);
        }
        Reputation::Vibe::GetAffiliation(packet->Object.VibeGroupID, packet->Affiliation,
            false);
        Reputation::Vibe::AttitudeTowards(packet->Object.VibeGroupID, info.VibeOtherGroupID,
            packet->Attitude);
    }
    PushToClient(clientID, packet);
}

// ===== end SERVER 0x01..0x1f =====

// ===== SERVER 0x20..0x3f =====
// Same sender shape as above (packet factory at this+0x08). Where retail dereferences the first
// argument (the client id passed BY REFERENCE) the body says so.

// RC 06b33ef0, IClient +0x60: SETEQUIPMENT. The stack handle is constructed only after a
// successful allocation and destroyed by 06b3a450 on every exit.
void CClientImpl::SendServerSetEquipment(unsigned int clientID, const EquipDescVector& equipment) {
    CServerSetEquipmentPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SETEQUIPMENT, &packet) != 0)
        return;
    RPCServerEquipHandle handle;
    RPCServerEquipHandleFromVector(&equipment, &handle, true);
    packet->AssignEquipment(handle);
    PushToClient(clientID, packet);
}

// RC 06b33f80, IClient +0x64: SETCARGO. Same body as SendServerSetEquipment, also with
// all = 1; only the packet setter differs (06b3c770).
void CClientImpl::SendServerSetCargo(unsigned int clientID, const EquipDescVector& cargo) {
    CServerSetCargoPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SETCARGO, &packet) != 0)
        return;
    RPCServerEquipHandle handle;
    RPCServerEquipHandleFromVector(&cargo, &handle, true);
    packet->AssignEquipment(handle);
    PushToClient(clientID, packet);
}

// RC 06b34010, IClient +0x68: SETADDITEM 0x2e. Offsets: +0x20 archID, +0x30 id (zero-extended),
// +0x34 health (x87), +0x24 count, raw bytes +0x38 / +0x39, +0x2c addResult; hardpoint setter
// 06b3cd50.
void CClientImpl::SendServerSetAddItem(unsigned int clientID, int addResult, const EquipDesc& item) {
    CServerSetAddItemPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SETADDITEM, &packet) != 0)
        return;
    packet->ArchID = item.ArchID;
    packet->ID = item.ID;
    packet->Health = item.Health;
    packet->Count = item.Count;
    packet->Equipped = item.Equipped;
    packet->Mission = item.Mission; // raw byte, not a bool test
    packet->AddResult = (unsigned int)addResult;
    if (!item.IsInternal()) {
        packet->SetHardpoint(item.Hardpoint,
            (unsigned int)std::strlen(item.Hardpoint));
    }
    PushToClient(clientID, packet);
}

// RC 06b36700, IClient +0x124: SETMISSIONOBJECTIVESTATE 0x33. +0x20 = [info], +0x24 = byte
// [info+4] zero-extended, word +0x28 = word [info+8]. Client id by reference.
void CClientImpl::SendServerSetMissionObjectiveState(const unsigned int& clientID,
                                                     const ServerMissionObjectiveStateInfo& info) {
    CServerSetMissionObjectiveStatePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE, &packet) != 0)
        return;
    packet->MissionID = info.MissionID;
    packet->ObjectiveIndex = info.ObjectiveIndex;
    packet->State = (unsigned short)info.State;
    PushToClient(clientID, packet);
}

// RC 06b36500, IClient +0xf8: REQUESTSPACESCRIPT 0x32. +0x20 = [info], +0x28..+0x30 =
// [info+0x108..+0x110]; any cameraMode other than 1/2 keeps the ctor's m_Mode 1. Name setter
// 06b44240.
void CClientImpl::SendServerRequestSpaceScript(unsigned int clientID, const ServerRequestSpaceScriptInfo& info) {
    CServerRequestSpaceScriptPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_REQUESTSPACESCRIPT, &packet) != 0)
        return;
    packet->ObjectID = info.ObjectID;
    packet->Position[0] = info.PosXBits;
    packet->Position[1] = info.PosYBits;
    packet->Position[2] = info.PosZBits;
    if (info.CameraMode == REQUEST_SPACE_SCRIPT_CAMERA_KEEP_TRANSFORM) {
        packet->Mode = 1;
    } else if (info.CameraMode == REQUEST_SPACE_SCRIPT_CAMERA_IDENTITY) {
        packet->Mode = 0;
    }
    packet->SetName(info.Name, (unsigned int)std::strlen(info.Name));
    PushToClient(clientID, packet);
}

// RC 06b36850, IClient +0x11c: REPLACEMISSIONOBJECTIVE 0x34. +0x20 = [info], +0x24 = byte
// [info+0x20] zero-extended; text is the FmtStr at info+4, allocated with no null test. Client
// id by reference.
void CClientImpl::SendServerReplaceMissionObjective(const unsigned int& clientID,
                                                    const ServerReplaceMissionObjectiveInfo& info) {
    CServerReplaceMissionObjectivePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE, &packet) != 0)
        return;
    packet->MissionID = info.MissionID;
    packet->ObjectiveIndex = info.ObjectiveIndex;
    packet->TextSize = RPCGetFlattenedFmtStrSize(info.Text);
    packet->TextData = static_cast<unsigned char*>(::operator new(packet->TextSize, std::nothrow));
    info.Text.Flatten(packet->TextData, packet->TextSize);
    PushToClient(clientID, packet);
}

// RC 06b36ae0, IClient +0x120: SETMISSIONOBJECTIVES 0x35. +0x20 = [info], +0x24 = byte
// [info+0x3c] zero-extended; textA / textB from info+0x0c / info+0x24; one 0xc record per entry
// (count [info+8], state = entry byte +0x18), the null test only skips the zeroing; 06b44e20
// appends. Client id by reference.
void CClientImpl::SendServerSetMissionObjectives(const unsigned int& clientID,
                                                 const ServerSetMissionObjectivesInfo& info) {
    CServerSetMissionObjectivesPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SETMISSIONOBJECTIVES, &packet) != 0)
        return;
    packet->MissionID = info.MissionID;
    packet->MissionType = info.MissionType;
    packet->TextA.Size = RPCGetFlattenedFmtStrSize(info.TextA);
    packet->TextA.Data = static_cast<unsigned char*>(::operator new(packet->TextA.Size, std::nothrow));
    info.TextA.Flatten(packet->TextA.Data, packet->TextA.Size);
    packet->TextB.Size = RPCGetFlattenedFmtStrSize(info.TextB);
    packet->TextB.Data = static_cast<unsigned char*>(::operator new(packet->TextB.Size, std::nothrow));
    info.TextB.Flatten(packet->TextB.Data, packet->TextB.Size);
    for (unsigned int index = 0; index < info.Count; ++index) {
        RPCServerMissionObjectiveRecord* record = static_cast<RPCServerMissionObjectiveRecord*>(
            ::operator new(sizeof(RPCServerMissionObjectiveRecord), std::nothrow));
        if (record != nullptr) {
            record->Size = 0;
            record->Data = nullptr;
        }
        const ServerMissionObjectiveEntry& entry = info.Entries[index];
        record->State = (unsigned char)entry.State;
        record->Size = RPCGetFlattenedFmtStrSize(entry.Text);
        record->Data = static_cast<unsigned char*>(::operator new(record->Size, std::nothrow));
        entry.Text.Flatten(record->Data, record->Size);
        packet->PushObjective(record);
    }
    PushToClient(clientID, packet);
}

// RC 06b340c0, IClient +0x6c: SETREMOVEITEM. +0x28 = removeResult, +0x20 =
// itemID (the low word zero-extended), +0x24 = count.
void CClientImpl::SendServerSetRemoveItem(unsigned int clientID, int removeResult, unsigned short itemID, int count) {
    CServerSetRemoveItemPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SETREMOVEITEM, &packet) != 0)
        return;
    packet->Field_0x08 = (unsigned int)removeResult;
    packet->Field_0x00 = itemID;
    packet->Field_0x04 = (unsigned int)count;
    PushToClient(clientID, packet);
}

// RC 06b341c0, IClient +0x78: GFUPDATECHAR 0x26; set helper 06b3cdd0. Same body as
// SendServerGFScriptBehavior except the opcode.
void CClientImpl::SendServerGFUpdateChar(unsigned int clientID, const unsigned char* data, unsigned int size) {
    CServerGFUpdateCharPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_GFUPDATECHAR, &packet) == 0) {
        packet->SetData(data, size);
        PushToClient(clientID, packet);
    }
}

// RC 06b344f0, IClient +0xa4: GFMISSIONVENDORACCEPTANCE 0x20; set helper
// 06b3dcc0. Same body as SendServerGFScriptBehavior except the opcode.
void CClientImpl::SendServerGFMissionVendorAcceptance(unsigned int clientID, const unsigned char* data, unsigned int size) {
    CServerGFMissionVendorAcceptancePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE, &packet) == 0) {
        packet->SetData(data, size);
        PushToClient(clientID, packet);
    }
}

// RC 06b35e20, IClient +0xd0: EXPLODEASTEROIDMINE 0x31. +0x20..+0x2c = the four MineExplosion
// dwords, integer moves.
void CClientImpl::SendServerExplodeAsteroidMine(unsigned int clientID, const MineExplosion& info) {
    CServerExplodeAsteroidMinePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_EXPLODEASTEROIDMINE, &packet) != 0)
        return;
    packet->MineID = info.MineID;
    std::memcpy(&packet->Position.x, &info.Offset.x, sizeof(packet->Position.x));
    std::memcpy(&packet->Position.y, &info.Offset.y, sizeof(packet->Position.y));
    std::memcpy(&packet->Position.z, &info.Offset.z, sizeof(packet->Position.z));
    PushToClient(clientID, packet);
}

// RC 06b36370, IClient +0xe8: SYSTEM_SWITCH_IN 0x22. Retail stages position/orientation in
// stack temps first; every move is an integer one, so the direct copies are equivalent.
void CClientImpl::SendServerSystemSwitchIn(unsigned int clientID, const PayloadServerSystemSwitchIn& info) {
    CServerSystemSwitchInPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SYSTEM_SWITCH_IN, &packet) != 0)
        return;
    packet->ShipID = info.ShipID;
    packet->JumpObjTypeBits = info.JumpObjTypeBits;
    std::memcpy(&packet->Position, &info.Position, sizeof(packet->Position));
    std::memcpy(&packet->Orientation, &info.Orientation, sizeof(packet->Orientation));
    PushToClient(clientID, packet);
}

// RC 06b346b0, IClient +0x100: ITEMTRACTORED 0x38.
void CClientImpl::SendServerItemTractored(unsigned int clientID, const PayloadServerItemTractored& info) {
    CServerItemTractoredPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_ITEMTRACTORED, &packet) != 0)
        return;
    packet->LootID = info.LootID;
    packet->ShipID = info.ShipID;
    packet->TractorEquipID = info.TractorEquipID;
    packet->UnitsTaken = info.UnitsTaken;
    PushToClient(clientID, packet);
}

// RC 06b37aa0, IClient +0x150: REPAIROBJECT 0x3c; native store order +0x24 = word [info+4],
// +0x20 = [info], +0x28 = [info+8].
void CClientImpl::SendServerRepairObject(unsigned int clientID, const ServerRepairObjectInfo& info) {
    CServerRepairObjectPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_REPAIROBJECT, &packet) != 0)
        return;
    packet->EquipID = info.EquipID;
    packet->ObjectID = info.ObjectID;
    packet->Points = (int)info.Points;
    PushToClient(clientID, packet);
}

// RC 06b36320, IClient +0xe4: SYSTEM_SWITCH_OUT.
void CClientImpl::SendServerSystemSwitchOut(unsigned int clientID, const ServerSystemSwitchOutInfo& info) {
    CServerSystemSwitchOutPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SYSTEM_SWITCH_OUT, &packet) != 0)
        return;
    packet->Field_0x00 = info.ShipID;
    packet->Field_0x04 = info.GateID;
    PushToClient(clientID, packet);
}

// RC 06b35bf0, IClient +0xf4: REQUESTCREATESHIPRESP. +0x24 = shipID, then the
// low byte of success into +0x20 (raw).
void CClientImpl::SendServerRequestCreateShipResp(unsigned int clientID, bool success, unsigned int shipID) {
    CServerRequestCreateShipRespPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_REQUESTCREATESHIPRESP, &packet) != 0)
        return;
    packet->ShipID = shipID;
    packet->Success = (unsigned char)success;
    PushToClient(clientID, packet);
}

// RC 06b34a30, IClient +0x10c: ADJUSTATTITUDE; the float moves through the x87 stack.
void CClientImpl::SendServerAdjustAttitude(unsigned int clientID, const PayloadServerAdjustAttitude& info) {
    CServerAdjustAttitudePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_ADJUSTATTITUDE, &packet) != 0)
        return;
    packet->VibeHandle = info.VibeHandle;
    packet->Attitude = info.Attitude;
    PushToClient(clientID, packet);
}

// RC 06b361f0, IClient +0xc8: CREATEGUIDED 0x37. Integer copies (no x87), in retail order.
// Client id by reference.
void CClientImpl::SendServerCreateGuided(const unsigned int& clientID, const ServerCreateGuidedInfo& info) {
    CServerCreateGuidedPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_CREATEGUIDED, &packet) != 0)
        return;
    packet->OwnerPlayer = info.OwnerPlayer;
    packet->ArchetypeNickname = info.ArchetypeNickname;
    packet->OwnerID = info.OwnerID;
    packet->SubObjID = info.SubObjID;
    packet->TargetID = info.TargetID;
    packet->TargetSubObjID = info.TargetSubObjID;
    packet->ObjID = info.ObjID;
    std::memcpy(&packet->Position.x, &info.Position.x, sizeof(packet->Position.x));
    std::memcpy(&packet->Position.y, &info.Position.y, sizeof(packet->Position.y));
    std::memcpy(&packet->Position.z, &info.Position.z, sizeof(packet->Position.z));
    std::memcpy(&packet->Orientation.w, &info.Orientation.w, sizeof(packet->Orientation.w));
    std::memcpy(&packet->Orientation.x, &info.Orientation.x, sizeof(packet->Orientation.x));
    std::memcpy(&packet->Orientation.y, &info.Orientation.y, sizeof(packet->Orientation.y));
    std::memcpy(&packet->Orientation.z, &info.Orientation.z, sizeof(packet->Orientation.z));
    PushToClient(clientID, packet);
}

// RC 06b35d30, IClient +0xcc: CREATECOUNTER 0x2d. Integer copies in retail order. Client id by
// reference.
void CClientImpl::SendServerCreateCounter(const unsigned int& clientID, const ServerCreateProjectileInfo& info) {
    CServerCreateCounterPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_CREATECOUNTER, &packet) != 0)
        return;
    packet->ArchetypeNickname = info.ArchetypeNickname;
    packet->ObjID = info.ObjID;
    packet->OwnerPlayer = info.OwnerPlayer;
    packet->OwnerID = info.OwnerID;
    packet->SubObjID = info.SubObjID;
    std::memcpy(&packet->Position.x, &info.Position.x, sizeof(packet->Position.x));
    std::memcpy(&packet->Position.y, &info.Position.y, sizeof(packet->Position.y));
    std::memcpy(&packet->Position.z, &info.Position.z, sizeof(packet->Position.z));
    std::memcpy(&packet->Orientation.w, &info.Orientation.w, sizeof(packet->Orientation.w));
    std::memcpy(&packet->Orientation.x, &info.Orientation.x, sizeof(packet->Orientation.x));
    std::memcpy(&packet->Orientation.y, &info.Orientation.y, sizeof(packet->Orientation.y));
    std::memcpy(&packet->Orientation.z, &info.Orientation.z, sizeof(packet->Orientation.z));
    std::memcpy(&packet->Velocity.x, &info.Velocity.x, sizeof(packet->Velocity.x));
    std::memcpy(&packet->Velocity.y, &info.Velocity.y, sizeof(packet->Velocity.y));
    std::memcpy(&packet->Velocity.z, &info.Velocity.z, sizeof(packet->Velocity.z));
    std::memcpy(&packet->AngularVelocity.x, &info.AngularVelocity.x, sizeof(packet->AngularVelocity.x));
    std::memcpy(&packet->AngularVelocity.y, &info.AngularVelocity.y, sizeof(packet->AngularVelocity.y));
    std::memcpy(&packet->AngularVelocity.z, &info.AngularVelocity.z, sizeof(packet->AngularVelocity.z));
    PushToClient(clientID, packet);
}

// RC 06b36cd0, IClient +0x134: SETCASH. Client id by reference.
void CClientImpl::SendServerSetCash(const unsigned int& clientID, int cash) {
    CServerSetCashPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SETCASH, &packet) == 0) {
        packet->Value = (unsigned int)cash;
        PushToClient(clientID, packet);
    }
}

// RC 06b36d10, IClient +0x138: SETNUMKILLS. Client id by reference.
void CClientImpl::SendServerSetNumKills(const unsigned int& clientID, int numKills) {
    CServerSetNumKillsPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SETNUMKILLS, &packet) == 0) {
        packet->Value = (unsigned int)numKills;
        PushToClient(clientID, packet);
    }
}

// RC 06b36d50, IClient +0x13c: SETMISSIONSUCCESSES. Client id by reference.
void CClientImpl::SendServerSetMissionSuccesses(const unsigned int& clientID, int numSuccesses) {
    CServerSetMissionSuccessesPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SETMISSIONSUCCESSES, &packet) != 0)
        return;
    packet->Value =
        (unsigned int)numSuccesses;
    PushToClient(clientID, packet);
}

// RC 06b35ef0, IClient +0x1b4: SCANNOTIFY. +0x20 = scannerID, +0x24 = goodID.
void CClientImpl::SendServerScanNotify(unsigned int clientID, unsigned int scannerID, unsigned int goodID) {
    CServerScanNotifyPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SCANNOTIFY, &packet) != 0)
        return;
    packet->Field_0x00 = scannerID;
    packet->Field_0x04 = goodID;
    PushToClient(clientID, packet);
}

// RC 06b365a0, IClient +0xc0: CREATELOOT 0x28. +0x20 = [info], +0x24 = byte [info+4]; per item
// (byte count [info+0x10], stride 0x48 from [info+0xc]) a stack record filled by integer moves
// and appended (06b44b40). Retail quirk kept: the record's orientation takes the item's w, y, x, z
// (x and y swapped, 06b3669c).
void CClientImpl::SendServerCreateLoot(unsigned int clientID, const ServerCreateLootRequest& info) {
    CServerCreateLootPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_CREATELOOT, &packet) != 0)
        return;
    const ServerCreateLootRequest* request = &info;
    packet->OwnerID = request->OwnerID;
    packet->Kind = (unsigned char)request->Kind;
    const ServerLootDesc* desc = request->Items;
    RPCServerLootRecord record;
    std::memset(&record, 0, sizeof(record));
    record.Orientation.w = 1.0f;
    for (unsigned int left = request->Count; left != 0; --left, ++desc) {
        record.LootID = desc->LootID;
        record.ContentsNickname = desc->ContentsNickname;
        std::memcpy(&record.ContentsHitPts, &desc->ContentsHitPts, sizeof(record.ContentsHitPts));
        record.Units = (unsigned short)desc->Units;
        record.ContainerNickname = desc->ContainerNickname;
        std::memcpy(&record.HitPts, &desc->HitPts, sizeof(record.HitPts));
        record.NameOverride = desc->NameOverride;
        std::memcpy(&record.Position, &desc->Position, sizeof(record.Position));
        std::memcpy(&record.Velocity, &desc->Velocity, sizeof(record.Velocity));
        std::memcpy(&record.Orientation.w, &desc->Orientation.w, sizeof(record.Orientation.w));
        std::memcpy(&record.Orientation.x, &desc->Orientation.y, sizeof(record.Orientation.x));
        std::memcpy(&record.Orientation.y, &desc->Orientation.x, sizeof(record.Orientation.y));
        std::memcpy(&record.Orientation.z, &desc->Orientation.z, sizeof(record.Orientation.z));
        record.MarkedBy = desc->MarkedBy;
        record.Temporary = desc->Temporary;
        packet->AddLoot(record);
    }
    PushToClient(clientID, packet);
}

// RC 06b35c40, IClient +0xc4: CREATEMINE 0x2c. Integer moves: +0x20..+0x28 = info +0x00..+0x08,
// word +0x2c = info +0x0c, m_Position = info +0x10, m_Orientation = info +0x1c, m_Velocity = info
// +0x2c, angularVelocity = info +0x38, +0x64 = info +0x44.
void CClientImpl::SendServerCreateMine(unsigned int clientID, const ServerCreateProjectileInfo& info) {
    CServerCreateMinePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_CREATEMINE, &packet) != 0)
        return;
    packet->ObjID = info.ObjID;
    packet->ArchetypeNickname = info.ArchetypeNickname;
    packet->OwnerID = info.OwnerID;
    packet->SubObjID = info.SubObjID;
    std::memcpy(&packet->Position, &info.Position, sizeof(packet->Position));
    std::memcpy(&packet->Orientation, &info.Orientation, sizeof(packet->Orientation));
    std::memcpy(&packet->Velocity, &info.Velocity, sizeof(packet->Velocity));
    std::memcpy(&packet->AngularVelocity, &info.AngularVelocity, sizeof(packet->AngularVelocity));
    packet->OwnerPlayer = info.OwnerPlayer;
    PushToClient(clientID, packet);
}

// RC 06b34830, IClient +0x108: SETREPUTATION 0x29. m_Target = [info], affiliation = [info+8];
// nameA / nameB from info+0x18 / info+0x30 (allocated with no null test); display-name setter
// 06b3f670; the stack relation list (new(8) per relation, integer moves) is deep-copied into the
// packet (06b3f6c0) and freed after the send; attitude = [info+4] as an integer.
void CClientImpl::SendServerSetReputation(unsigned int clientID, const ServerSetReputationInfo& info) {
    CServerSetReputationPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SETREPUTATION, &packet) != 0)
        return;
    packet->Target = (unsigned int)info.VibeHandle;
    packet->Affiliation = info.Affiliation;
    packet->NameA.Size = RPCGetFlattenedFmtStrSize(info.NameA);
    packet->NameA.Data = static_cast<unsigned char*>(::operator new(packet->NameA.Size, std::nothrow));
    info.NameA.Flatten(packet->NameA.Data, packet->NameA.Size);
    packet->NameB.Size = RPCGetFlattenedFmtStrSize(info.NameB);
    packet->NameB.Data = static_cast<unsigned char*>(::operator new(packet->NameB.Size, std::nothrow));
    info.NameB.Flatten(packet->NameB.Data, packet->NameB.Size);
    packet->SetDisplayName(info.DisplayName,
        (unsigned int)std::wcslen(info.DisplayName));
    std::list< ::Reputation::Relation*> local;
    for (unsigned short index = 0; index < info.RelationCount; ++index) {
        ::Reputation::Relation* copy = static_cast< ::Reputation::Relation*>(
            ::operator new(sizeof(::Reputation::Relation), std::nothrow));
        copy->GroupID = info.Relations[index].GroupID;
        std::memcpy(&copy->Feeling, &info.Relations[index].Feeling, sizeof(copy->Feeling));
        local.push_back(copy);
    }
    RPCServerRelationListAppendCopy(packet->Relations, local);
    std::memcpy(&packet->Attitude, &info.Attitude, sizeof(packet->Attitude));
    PushToClient(clientID, packet);
    for (std::list< ::Reputation::Relation*>::iterator it = local.begin(); it != local.end(); ++it) {
        if (*it != nullptr) ::operator delete(*it);
    }
}

// RC 06b36080, IClient +0x148: SETGROUPFEELINGS 0x2b. Name setter 06b43920 (strlen + 1); the
// relation list is built as in SendServerSetReputation (count byte [info+0x14], array
// [info+0x10]) and deep-copied (06b43da0).
void CClientImpl::SendServerSetGroupFeelings(unsigned int clientID, const ServerSetGroupFeelingsInfo& info) {
    CServerSetGroupFeelingsPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SETGROUPFEELINGS, &packet) != 0)
        return;
    packet->SetName(info.Name, (unsigned int)std::strlen(info.Name) + 1);
    std::list< ::Reputation::Relation*> local;
    for (unsigned short index = 0; index < info.RelationCount; ++index) {
        ::Reputation::Relation* copy = static_cast< ::Reputation::Relation*>(
            ::operator new(sizeof(::Reputation::Relation), std::nothrow));
        copy->GroupID = info.Relations[index].GroupID;
        std::memcpy(&copy->Feeling, &info.Relations[index].Feeling, sizeof(copy->Feeling));
        local.push_back(copy);
    }
    RPCServerRelationListAppendCopy(packet->Relations, local);
    PushToClient(clientID, packet);
    for (std::list< ::Reputation::Relation*>::iterator it = local.begin(); it != local.end(); ++it) {
        if (*it != nullptr) ::operator delete(*it);
    }
}

// RC 06b37b00, IClient +0x154: REMOTEOBJECTCARGOUPDATE 0x3d. The equipment handle is built with
// all = 0 (only unequipped items) and assigned by 06b45710. Client id by reference.
void CClientImpl::SendServerRemoteObjectCargoUpdate(const unsigned int& clientID, unsigned int objectID,
                                                    const EquipDescVector& cargo, unsigned char flag) {
    CServerRemoteObjectCargoUpdatePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE, &packet) != 0)
        return;
    packet->Flag = flag;
    packet->ObjectID = objectID;
    RPCServerEquipHandle handle;
    RPCServerEquipHandleFromVector(&cargo, &handle, false);
    packet->AssignEquipment(handle);
    PushToClient(clientID, packet);
}

// ===== end SERVER 0x20..0x3f =====

// ===== SERVER 0x40..0x5b =====
// Same sender shape. BY REF: the client id is taken by reference; by value otherwise.

// RC 06b33e70, 0x49 SETHULLSTATUS, by value; the float moves through x87 into +0x20.
void CClientImpl::SendServerSetHullStatus(unsigned int clientID, float hullStatus) {
    CSetHullStatusPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SETHULLSTATUS, &packet) == 0) {
        packet->Value = hullStatus;
        PushToClient(clientID, packet);
    }
}

// RC 06b34540, 0x5a GFMISSIONVENDORWHYEMPTY, by value: the low byte of reason.
void CClientImpl::SendServerGFMissionVendorWhyEmpty(unsigned int clientID, unsigned int reason) {
    CServerGFMissionVendorWhyEmptyPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY, &packet) != 0)
        return;
    packet->Value =
        (unsigned char)reason;
    PushToClient(clientID, packet);
}

// RC 06b362c0, 0x4a SETGUIDEDTARGET, by value: guidedID, targetID, low word of the third.
void CClientImpl::SendServerSetGuidedTarget(unsigned int clientID, unsigned int guidedID, unsigned int targetID,
                                            unsigned short targetSubObjID) {
    CServerSetGuidedTargetPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SETGUIDEDTARGET, &packet) != 0)
        return;
    packet->GuidedID = guidedID;
    packet->TargetID = targetID;
    packet->TargetSubObjID = targetSubObjID;
    PushToClient(clientID, packet);
}

// RC 06b34710, 0x51 USE_ITEM, by value.
void CClientImpl::SendServerUseItem(unsigned int clientID, const PayloadServerUseItem& info) {
    CServerUseItemPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_USE_ITEM, &packet) != 0)
        return;
    packet->ObjectID = info.ObjectID;
    packet->EquipID = info.EquipID;
    packet->Count = info.Count;
    PushToClient(clientID, packet);
}

// RC 06b34bc0, 0x56 SENDNNMESSAGE, by value.
void CClientImpl::SendServerSendNNMessage(unsigned int clientID, unsigned int messageID) {
    CServerSendNNMessagePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SENDNNMESSAGE, &packet) == 0) {
        packet->Value = messageID;
        PushToClient(clientID, packet);
    }
}

// RC 06b36a20, 0x45 SET_MISSION_MESSAGE, BY REF. Size from the inlined 06b347e0 walk;
// allocation not null-tested.
void CClientImpl::SendServerSetMissionMessage(const unsigned int& clientID, const SetMissionMessageInfo& message) {
    CServerSetMissionMessagePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SET_MISSION_MESSAGE, &packet) != 0)
        return;
    packet->TextSize = RPCGetFlattenedFmtStrSize(message.Text);
    packet->TextData = static_cast<unsigned char*>(::operator new(packet->TextSize, std::nothrow));
    message.Text.Flatten(packet->TextData, packet->TextSize);
    packet->Type = message.Type;
    PushToClient(clientID, packet);
}

// RC 06b36760, 0x5b MISSIONSAVEA, by value.
void CClientImpl::SendServerMissionSaveA(unsigned int clientID, unsigned long missionID) {
    CServerMissionSaveAPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_MISSIONSAVEA, &packet) == 0) {
        packet->Value = missionID;
        PushToClient(clientID, packet);
    }
}

// RC 06b367a0, 0x46 MARKOBJ, BY REF: objectID, low byte of markType.
void CClientImpl::SendServerMarkObj(const unsigned int& clientID, unsigned int objectID, int markType) {
    CServerMarkObjPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_MARKOBJ, &packet) != 0)
        return;
    packet->ObjectID = objectID;
    packet->MarkType = (unsigned char)markType;
    PushToClient(clientID, packet);
}

// RC 06b367f0, 0x47 CFGINTERFACENOTIFICATION, BY REF: two dwords and the raw byte of info.
void CClientImpl::SendServerCfgInterfaceNotification(const unsigned int& clientID,
                                                     const PayloadServerCfgInterfaceNotification& info) {
    CServerCfgInterfaceNotificationPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_CFGINTERFACENOTIFICATION, &packet) != 0)
        return;
    packet->NotifType = info.NotifType;
    packet->Param = info.Param;
    packet->Enable = info.Enable;
    PushToClient(clientID, packet);
}

// RC 06b36d90, 0x40 SETMISSIONFAILURES, BY REF.
void CClientImpl::SendServerSetMissionFailures(const unsigned int& clientID, int numFailures) {
    CServerSetMissionFailuresPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SETMISSIONFAILURES, &packet) != 0)
        return;
    packet->Value =
        (unsigned int)numFailures;
    PushToClient(clientID, packet);
}

// RC 06b364a0, 0x44 REQUEST_RETURNED, BY REF: shipID and the low bytes of the last three.
void CClientImpl::SendServerRequestReturned(const unsigned int& clientID, unsigned int shipID, int requestType,
                                            int response, int extra) {
    CServerRequestReturnedPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_REQUEST_RETURNED, &packet) != 0)
        return;
    packet->ObjectID = shipID;
    packet->RequestType = (unsigned char)requestType;
    packet->Response = (unsigned char)response;
    packet->DockPort = (unsigned char)extra;
    PushToClient(clientID, packet);
}

// RC 06b37bb0, 0x55 OBJECTCARGOUPDATE, BY REF: objectID, then EquipDesc word +0x02, dword +0x04,
// word +0x14, float +0x10 (x87), raw byte +0x18.
void CClientImpl::SendServerObjectCargoUpdate(const unsigned int& clientID, unsigned int objectID,
                                              const EquipDesc& item) {
    CServerObjectCargoUpdatePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_OBJECTCARGOUPDATE, &packet) != 0)
        return;
    packet->ObjectID = objectID;
    packet->EquipID = item.ID;
    packet->ArchID = item.ArchID;
    packet->Count = (unsigned short)item.Count;
    packet->Status = item.Health;
    packet->Mission = *reinterpret_cast<const unsigned char*>(&item.Mission);
    PushToClient(clientID, packet);
}

// RC 06b37c30, 0x41 BURNFUSE, BY REF: every field an integer move (the two floats included).
void CClientImpl::SendServerBurnFuse(const unsigned int& clientID, const ServerBurnFuseInfo& info) {
    CServerBurnFusePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_BURNFUSE, &packet) != 0)
        return;
    packet->SourceID = info.SourceID;
    packet->ObjectID = info.ObjectID;
    packet->FuseID = info.FuseID;
    packet->SubObjID = info.SubObjID;
    std::memcpy(&packet->AtT, &info.AtT, sizeof(packet->AtT));
    std::memcpy(&packet->Lifetime, &info.Lifetime, sizeof(packet->Lifetime));
    packet->Lit = info.Lit;
    PushToClient(clientID, packet);
}

// RC 06b36950, 0x4b SET_CAMERA, BY REF: the nine dwords of info by integer moves.
void CClientImpl::SendServerSetCamera(const unsigned int& clientID, const PayloadServerSetCamera& info) {
    CServerSetCameraPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SET_CAMERA, &packet) != 0)
        return;
    std::memcpy(&packet->Position.x, &info.Position.x, sizeof(packet->Position.x));
    std::memcpy(&packet->Position.y, &info.Position.y, sizeof(packet->Position.y));
    std::memcpy(&packet->Position.z, &info.Position.z, sizeof(packet->Position.z));
    std::memcpy(&packet->Orientation.w, &info.Orient.w, sizeof(packet->Orientation.w));
    std::memcpy(&packet->Orientation.x, &info.Orient.x, sizeof(packet->Orientation.x));
    std::memcpy(&packet->Orientation.y, &info.Orient.y, sizeof(packet->Orientation.y));
    std::memcpy(&packet->Orientation.z, &info.Orient.z, sizeof(packet->Orientation.z));
    std::memcpy(&packet->Fov, &info.Fov, sizeof(packet->Fov));
    std::memcpy(&packet->Aspect, &info.Aspect, sizeof(packet->Aspect));
    PushToClient(clientID, packet);
}

// RC 06b369e0, 0x4c REVERT_CAMERA, BY REF: header only.
void CClientImpl::SendServerRevertCamera(const unsigned int& clientID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_REVERT_CAMERA, &packet) == 0) {
        PushToClient(clientID, packet);
    }
}

// RC 06b36910, 0x43 SET_STORY_CUE, BY REF: the cue id is read through cueID too.
void CClientImpl::SendServerSetStoryCue(const unsigned int& clientID, const unsigned int& cueID) {
    CServerSetStoryCuePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SET_STORY_CUE, &packet) == 0) {
        packet->Value = cueID;
        PushToClient(clientID, packet);
    }
}

// RC 06b380c0, 0x53 FORMATION_UPDATE, by value: leaderID, then offset (Vector) by integer moves.
void CClientImpl::SendServerFormationUpdate(unsigned int clientID, unsigned int leaderID, const Vector& offset) {
    CServerFormationUpdatePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_FORMATION_UPDATE, &packet) != 0)
        return;
    packet->LeaderID = leaderID;
    std::memcpy(&packet->Offset.x, &offset.x, sizeof(packet->Offset.x));
    std::memcpy(&packet->Offset.y, &offset.y, sizeof(packet->Offset.y));
    std::memcpy(&packet->Offset.z, &offset.z, sizeof(packet->Offset.z));
    PushToClient(clientID, packet);
}

// RC 06b38120, 0x57 SET_MUSIC, by value; fade moves through x87.
void CClientImpl::SendServerSetMusic(unsigned int clientID, unsigned int spaceMusic, unsigned int dangerMusic,
                                     unsigned int battleMusic, unsigned int overrideMusic, bool flag,
                                     float fade) {
    CServerSetMusicPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SET_MUSIC, &packet) != 0)
        return;
    packet->SpaceMusic = spaceMusic;
    packet->DangerMusic = dangerMusic;
    packet->BattleMusic = battleMusic;
    packet->OverrideMusic = overrideMusic;
    packet->NoLoop = (unsigned char)flag;
    packet->Fade = fade;
    PushToClient(clientID, packet);
}

// RC 06b381a0, 0x58 CANCEL_MUSIC, by value: header only.
void CClientImpl::SendServerCancelMusic(unsigned int clientID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_CANCEL_MUSIC, &packet) == 0) {
        PushToClient(clientID, packet);
    }
}

// RC 06b381d0, 0x59 PLAY_SOUND_EFFECT, by value.
void CClientImpl::SendServerPlaySoundEffect(unsigned int clientID, unsigned int soundID) {
    CServerPlaySoundEffectPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_PLAY_SOUND_EFFECT, &packet) == 0) {
        packet->Value = soundID;
        PushToClient(clientID, packet);
    }
}

// RC 06b35e80, 0x4d LOADHINT: hint is used with no null test. Serialize (vtable +4), data
// setter 06b42f40, +0x28 = BaseHint::Kind, CleanUp (vtable +0xc) before the send.
void CClientImpl::SendServerLoadHint(const unsigned int& clientID, CBaseHint* hint) {
    CServerLoadHintPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_LOADHINT, &packet) != 0)
        return;
    unsigned char* serialized = nullptr;
    const unsigned int serializedSize = hint->Serialize(&serialized);
    packet->SetData(serialized, serializedSize);
    packet->Kind = hint->GetKind();
    hint->CleanUp(serialized);
    PushToClient(clientID, packet);
}

// RC 06b35f40, 0x4e SETDIRECTIVE, BY REF: copied field by field (padding bytes not copied).
void CClientImpl::SendServerSetDirective(const unsigned int& clientID, const PayloadServerSetDirective& info) {
    CServerSetDirectivePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SETDIRECTIVE, &packet) == 0) {
        packet->SetDirective(info);
        PushToClient(clientID, packet);
    }
}

// RC 06b37fc0, 0x52 PLAYERLIST m_Kind 1, by value; entry setter 06b466f0.
void CClientImpl::SendServerPlayerListAdd(unsigned int clientID, const wchar_t* name, unsigned int playerID,
                                          bool alreadyPresent) {
    CServerPlayerListPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_PLAYERLIST, &packet) != 0)
        return;
    packet->Kind = PLAYER_LIST_KIND_ENTRY;
    packet->AlreadyPresent = (unsigned char)alreadyPresent;
    packet->SetEntry(name, playerID);
    PushToClient(clientID, packet);
}

// RC 06b38020, 0x52 PLAYERLIST m_Kind 2, by value.
void CClientImpl::SendServerPlayerListRemove(unsigned int clientID, unsigned int playerID) {
    CServerPlayerListPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_PLAYERLIST, &packet) != 0)
        return;
    packet->Kind = PLAYER_LIST_KIND_DROP;
    packet->SetEntry(nullptr, playerID);
    PushToClient(clientID, packet);
}

// RC 06b38070, 0x52 PLAYERLIST m_Kind 0, by value.
void CClientImpl::SendServerPlayerListClear(unsigned int clientID) {
    CServerPlayerListPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_PLAYERLIST, &packet) != 0)
        return;
    packet->Kind = PLAYER_LIST_KIND_CLEAR;
    packet->SetEntry(nullptr, 0);
    PushToClient(clientID, packet);
}

// RC 06b33eb0, 0x48 SETCOLLISIONGROUPS, by value; list assignment 06b3a360.
void CClientImpl::SendServerSetCollisionGroups(unsigned int clientID, const std::list<CollisionGroupDesc>& groups) {
    CServerSetCollisionGroupsPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SETCOLLISIONGROUPS, &packet) == 0) {
        packet->SetGroups(groups);
        PushToClient(clientID, packet);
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
// already start at i = 15 in both). m_TextIDs: new(textCount * 4) with no null test, signed
// bound; duration through x87.
void CClientImpl::SendServerSendComm(unsigned int clientID, unsigned int senderID, unsigned int receiverID,
                                     unsigned int voiceID, Costume commCostume, unsigned int captionIDs,
                                     const unsigned int* textIDs, int textCount, unsigned int permutationIDs,
                                     float duration, bool receiverIsOwnShip) {
    CServerSendCommPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SENDCOMM, &packet) != 0)
        return;
    packet->SenderID = senderID;
    packet->ReceiverID = receiverID;
    packet->VoiceID = voiceID;
    // The retail frame image as raw dwords: the costume local, the return-address slot,
    // then the 23 argument dwords (the costume a second time among them). The pointer,
    // float and bool arguments enter as their stack-slot bits; the bool's slot holds 0/1
    // here where retail's upper three bytes are whatever its caller pushed (frame[36] is
    // read only at a count of 33).
    static_assert(sizeof(Costume) == 13 * sizeof(unsigned int), "Costume is 13 dwords");
    unsigned int frame[37];
    std::memcpy(&frame[0], &commCostume, sizeof(Costume));
    frame[13] = 0;
    frame[14] = clientID;
    frame[15] = senderID;
    frame[16] = receiverID;
    frame[17] = voiceID;
    std::memcpy(&frame[18], &commCostume, sizeof(Costume));
    frame[31] = captionIDs;
    frame[32] = (unsigned int)reinterpret_cast<uintptr_t>(textIDs);
    frame[33] = (unsigned int)textCount;
    frame[34] = permutationIDs;
    frame[35] = BitCast<unsigned int>(duration);
    frame[36] = (unsigned int)receiverIsOwnShip;
    packet->Body.PartIDs[0] = commCostume.PartIDs[0];
    packet->Body.PartIDs[1] = commCostume.PartIDs[1];
    packet->Body.PartIDs[2] = commCostume.PartIDs[2];
    packet->Body.PartIDs[3] = commCostume.PartIDs[3];
    packet->Body.AccessoryCount = commCostume.AccessoryCount;
    unsigned int* ids = &packet->Body.AccessoryIDs[0];
    for (int index = 0; index < (int)packet->Body.AccessoryCount; ++index) {
        ids[index] = frame[4 + index];
    }
    packet->CaptionIDs = captionIDs;
    if (packet->TextIDs != nullptr) ::operator delete(packet->TextIDs);
    packet->TextIDs = static_cast<unsigned int*>(
        ::operator new((unsigned int)textCount * 4, std::nothrow));
    packet->TextCount = (signed char)textCount;
    for (int index = 0; index < textCount; ++index) {
        packet->TextIDs[index] = textIDs[index];
    }
    packet->PermutationIDs = permutationIDs;
    packet->Duration = duration;
    packet->ReceiverIsOwnShip = (unsigned char)receiverIsOwnShip;
    PushToClient(clientID, packet);
}

// The eight MISCOBJUPDATE senders (0x54), all by value, through the setters RC 06b45830..06b45a60.
// RC 06b37cb0: +0x28 (0x08) = objectID, +0x34 (0x01) = groupID.
void CClientImpl::SendServerMiscObjUpdateObjectGroup(unsigned int clientID, unsigned int objectID, unsigned int groupID) {
    CServerMiscObjUpdatePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_MISCOBJUPDATE, &packet) != 0)
        return;
    packet->SetObjectID(objectID);
    packet->SetGroupID(groupID);
    PushToClient(clientID, packet);
}

// RC 06b37d50: +0x38 = missionID, +0x3c = missionSetBy (0x02).
void CClientImpl::SendServerMiscObjUpdateMission(unsigned int clientID, unsigned int missionID, unsigned int missionSetBy) {
    CServerMiscObjUpdatePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_MISCOBJUPDATE, &packet) == 0) {
        packet->SetMission(missionID, missionSetBy);
        PushToClient(clientID, packet);
    }
}

// RC 06b37ef0: the text (0x10) assigned from motd, no null test.
void CClientImpl::SendServerMiscObjUpdateMotd(unsigned int clientID, const std::wstring& motd) {
    CServerMiscObjUpdatePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_MISCOBJUPDATE, &packet) == 0) {
        packet->SetText(motd);
        PushToClient(clientID, packet);
    }
}

// RC 06b37d00: +0x28 (0x08) = objectID, +0x54 (0x20) = affiliation.
void CClientImpl::SendServerMiscObjUpdateAffiliation(unsigned int clientID, unsigned int objectID,
                                                     unsigned int affiliation) {
    CServerMiscObjUpdatePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_MISCOBJUPDATE, &packet) != 0)
        return;
    packet->SetObjectID(objectID);
    packet->SetAffiliation(affiliation);
    PushToClient(clientID, packet);
}

// RC 06b37da0: +0x24 (0x04) = playerID, the low word of rank into +0x2c (0x40).
void CClientImpl::SendServerMiscObjUpdateRank(unsigned int clientID, unsigned int playerID, int rank) {
    CServerMiscObjUpdatePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_MISCOBJUPDATE, &packet) != 0)
        return;
    packet->SetPlayerID(playerID);
    packet->SetRank((unsigned short)rank);
    PushToClient(clientID, packet);
}

// RC 06b37e50: +0x24 (0x04) = playerID, +0x34 (0x01) = groupID.
void CClientImpl::SendServerMiscObjUpdatePlayerGroup(unsigned int clientID, unsigned int playerID, unsigned int groupID) {
    CServerMiscObjUpdatePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_MISCOBJUPDATE, &packet) != 0)
        return;
    packet->SetPlayerID(playerID);
    packet->SetGroupID(groupID);
    PushToClient(clientID, packet);
}

// RC 06b37ea0: +0x24 (0x04) = playerID, +0x30 (0x80) = systemID.
void CClientImpl::SendServerMiscObjUpdateSystem(unsigned int clientID, unsigned int playerID, unsigned int systemID) {
    CServerMiscObjUpdatePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_MISCOBJUPDATE, &packet) != 0)
        return;
    packet->SetPlayerID(playerID);
    packet->SetSystemID(systemID);
    PushToClient(clientID, packet);
}

// RC 06b37df0: every element of memberIDs, first to last (the end re-read each pass), through
// the id setter 06b45a60; no null test.
void CClientImpl::SendServerMiscObjUpdateFormation(unsigned int clientID, const std::vector<unsigned int>& memberIDs) {
    CServerMiscObjUpdatePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_MISCOBJUPDATE, &packet) != 0)
        return;
    for (std::vector<unsigned int>::const_iterator it = memberIDs.begin(); it != memberIDs.end(); ++it) {
        packet->AddID(*it);
    }
    PushToClient(clientID, packet);
}

// RC 06b34c50, 0x42 CREATESOLAR, by value. Block fill 06b382f0, +0x9c = info+0xad, +0x9d =
// info+0xa8 (raw bytes); outside single player, affiliation +0xb0, attitude +0xb4, then nameA
// +0xa0/+0xa4 and nameB +0xa8/+0xac (allocations not null-tested).
void CClientImpl::SendServerCreateSolar(unsigned int clientID, const CSolarCreateInfo& info) {
    CServerCreateSolarPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_CREATESOLAR, &packet) != 0)
        return;
    RPCServerCreateObjectFill(&info, &packet->Object);
    packet->Destructible = info.Destructible;
    packet->MarkedBy = info.MarkedBy;
    if (!SinglePlayer()) {
        Reputation::Vibe::GetAffiliation(packet->Object.VibeGroupID, packet->Affiliation, false);
        Reputation::Vibe::AttitudeTowards(packet->Object.VibeGroupID, info.VibeOtherGroupID,
            packet->Attitude);
        FmtStr nameA;
        FmtStr nameB;
        const wchar_t* displayName = nullptr;
        Reputation::Vibe::GetName(packet->Object.VibeGroupID, nameA, nameB, displayName);
        packet->NameASize = RPCGetFlattenedFmtStrSize(nameA);
        packet->NameA = static_cast<unsigned char*>(::operator new(packet->NameASize, std::nothrow));
        nameA.Flatten(packet->NameA, packet->NameASize);
        packet->NameBSize = RPCGetFlattenedFmtStrSize(nameB);
        packet->NameB = static_cast<unsigned char*>(::operator new(packet->NameBSize, std::nothrow));
        nameB.Flatten(packet->NameB, packet->NameBSize);
    }
    PushToClient(clientID, packet);
}

// ===== end SERVER 0x40..0x5b =====
