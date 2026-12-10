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
#include "RPC/IClientArgs.h"
#include "Server/CharacterSet.h"
#include "Server/CreateInfo.h"
#include "Common/Reputation.h"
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
// Every sender allocates its packet with m_PacketFactory->AllocateAs, fills the payload on
// success and hands the packet to PushToClient. An allocation failure sends nothing. The client
// id is never in the payload.

// Walks the null-terminated MetaList and converts and appends every record. A null entry
// appends the previous entry's record again, so that record ships twice, as in the original. A
// null entry before the first record is skipped; the original appends an uninitialised record
// there.
// Retail: 0x06b35350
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
        // As in the original, a failed allocation only skips the constructor; the conversion
        // runs on the result either way.
        RPCServerCharacterRecord* record = new (std::nothrow) RPCServerCharacterRecord();
        record->FillFromInfo(info);
        packet->Records.push_back(record);
        previous = info;
    }
    packet->SaveFailureCount = source->SaveFailureCount;
    PushToClient(clientID, packet);
}

// Retail: 0x06b34660
void CClientImpl::SendServerDamageObject(unsigned int clientID, unsigned int objectID, const DamageList& damage) {
    CDAPDamageSpaceObj* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_DAMAGEOBJECT, &packet) != 0)
        return;
    packet->ObjectID = objectID;
    packet->Damage = damage;
    PushToClient(clientID, packet);
}

// The double is copied bit for bit.
// Retail: 0x06b35af0
void CClientImpl::SendServerCharSelectVerified(unsigned int clientID, const ServerCharSelectVerifiedInfo& info) {
    CServerCharSelectVerifiedPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_CHARSELECTVERIFIED, &packet) != 0)
        return;
    packet->RepInstance = (unsigned int)info.VibeHandle;
    std::memcpy(&packet->Time, &info.ServerTime, sizeof(packet->Time));
    PushToClient(clientID, packet);
}

// Retail: 0x06b34120
void CClientImpl::SendServerSetStartRoom(unsigned int clientID, unsigned int baseID, unsigned int roomID) {
    CServerSetStartRoomPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SETSTARTROOM, &packet) != 0)
        return;
    packet->Field_0x00 = baseID;
    packet->Field_0x04 = roomID;
    PushToClient(clientID, packet);
}

// Retail: 0x06b34c00
void CClientImpl::SendServerDestroyObject(unsigned int clientID, const ServerDestroyObjectInfo& info) {
    CServerDestroyObjectPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_DESTROYOBJECT, &packet) != 0)
        return;
    packet->ObjectID = info.ObjectID;
    packet->DestroyType = (unsigned char)info.DestroyType;
    PushToClient(clientID, packet);
}

// Retail: 0x06b35230
void CClientImpl::SendServerActivateObject(unsigned int clientID, const PayloadServerActivateObject& info) {
    CServerActivateObjectPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_ACTIVATEOBJECT, &packet) != 0)
        return;
    packet->ObjectID = info.ObjectID;
    packet->ActivateParam = info.ActivateParam;
    packet->Activate = info.Activate;
    PushToClient(clientID, packet);
}

// Retail: 0x06b36450
void CClientImpl::SendServerLand(unsigned int clientID, const ServerLandInfo& info) {
    CServerLandPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_LAND, &packet) != 0)
        return;
    packet->Field_0x00 = info.ShipID;
    packet->Field_0x08 = info.BaseID;
    packet->Field_0x04 = info.DockID;
    PushToClient(clientID, packet);
}

// Position and orientation are copied bit for bit.
// Retail: 0x06b35b40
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

// Retail: 0x06b34170
void CClientImpl::SendServerGFDestroyCharacter(unsigned int clientID, unsigned int roomID, unsigned int key) {
    CServerGFDestroyCharacterPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_GFDESTROYCHARACTER, &packet) != 0)
        return;
    packet->Field_0x00 = roomID;
    packet->Field_0x04 = key;
    PushToClient(clientID, packet);
}

// Retail: 0x06b34210
void CClientImpl::SendServerGFCompleteCharList(unsigned int clientID, unsigned int roomID) {
    CServerGFCompleteCharListPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_GFCOMPLETECHARLIST, &packet) == 0) {
        packet->Value = roomID;
        PushToClient(clientID, packet);
    }
}

// SetData copies the data into a new block.
// Retail: 0x06b34250
void CClientImpl::SendServerGFScriptBehavior(unsigned int clientID, const unsigned char* data, unsigned int size) {
    CServerGFScriptBehaviorPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_GFSCRIPTBEHAVIOR, &packet) == 0) {
        packet->SetData(data, size);
        PushToClient(clientID, packet);
    }
}

// Retail: 0x06b342a0
void CClientImpl::SendServerGFDestroyScriptBehavior(unsigned int clientID, unsigned int roomID, unsigned int behaviorID) {
    CServerGFDestroyScriptBehaviorPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR, &packet) != 0)
        return;
    packet->Field_0x00 = roomID;
    packet->Field_0x04 = behaviorID;
    PushToClient(clientID, packet);
}

// Retail: 0x06b342f0
void CClientImpl::SendServerGFCompleteScriptBehaviorList(unsigned int clientID, unsigned int roomID) {
    CServerGFCompleteScriptBehaviorListPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST, &packet) == 0) {
        packet->Value = roomID;
        PushToClient(clientID, packet);
    }
}

// Retail: 0x06b34330
void CClientImpl::SendServerGFUpdateAmbientScript(unsigned int clientID, const unsigned char* data, unsigned int size) {
    CServerGFUpdateAmbientScriptPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT, &packet) == 0) {
        packet->SetData(data, size);
        PushToClient(clientID, packet);
    }
}

// Retail: 0x06b34380
void CClientImpl::SendServerGFDestroyAmbientScript(unsigned int clientID, unsigned int roomID, unsigned int key) {
    CServerGFDestroyAmbientScriptPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT, &packet) != 0)
        return;
    packet->Field_0x04 = key;
    packet->Field_0x00 = roomID;
    PushToClient(clientID, packet);
}

// Retail: 0x06b343d0
void CClientImpl::SendServerGFCompleteAmbientScriptList(unsigned int clientID, unsigned int roomID) {
    CServerGFCompleteAmbientScriptListPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST, &packet) == 0) {
        packet->Value = roomID;
        PushToClient(clientID, packet);
    }
}

// Retail: 0x06b34410
void CClientImpl::SendServerGFDestroyMissionComputer(unsigned int clientID, unsigned int baseID, unsigned int key) {
    CServerGFDestroyMissionComputerPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER, &packet) != 0)
        return;
    packet->Field_0x04 = key;
    packet->Field_0x00 = baseID;
    PushToClient(clientID, packet);
}

// Retail: 0x06b34460
void CClientImpl::SendServerGFUpdateMissionComputer(unsigned int clientID, const unsigned char* data, unsigned int size) {
    CServerGFUpdateMissionComputerPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER, &packet) == 0) {
        packet->SetData(data, size);
        PushToClient(clientID, packet);
    }
}

// Retail: 0x06b344b0
void CClientImpl::SendServerGFCompleteMissionComputerList(unsigned int clientID, unsigned int baseID) {
    CServerGFCompleteMissionComputerListPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST, &packet) == 0) {
        packet->Value = baseID;
        PushToClient(clientID, packet);
    }
}

// Retail: 0x06b34580
void CClientImpl::SendServerGFDestroyNewsBroadcast(unsigned int clientID, unsigned int baseID, unsigned int key) {
    CServerGFDestroyNewsBroadcastPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_GFDESTROYNEWSBROADCAST, &packet) != 0)
        return;
    packet->Field_0x00 = baseID;
    packet->Field_0x04 = key;
    PushToClient(clientID, packet);
}

// Retail: 0x06b345d0
void CClientImpl::SendServerGFUpdateNewsBroadcast(unsigned int clientID, const unsigned char* data, unsigned int size) {
    CServerGFUpdateNewsBroadcastPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_GFUPDATENEWSBROADCAST, &packet) == 0) {
        packet->SetData(data, size);
        PushToClient(clientID, packet);
    }
}

// Retail: 0x06b34620
void CClientImpl::SendServerGFCompleteNewsBroadcastList(unsigned int clientID, unsigned int baseID) {
    CServerGFCompleteNewsBroadcastListPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST, &packet) == 0) {
        packet->Value = baseID;
        PushToClient(clientID, packet);
    }
}

// Copies name into a new block; as in the original, the allocation is not tested.
// Retail: 0x06b3f970
void CServerCreateShipPacket::SetDisplayName(const wchar_t* name) {
    if (name == nullptr) return;
    DisplayNameLength = (int)std::wcslen(name);
    DisplayName = static_cast<wchar_t*>(::operator new(
        (unsigned int)DisplayNameLength * 2 + 2u, std::nothrow));
    std::wcscpy(DisplayName, name);
}

// Floats are copied bit for bit. Outside single player the vibe's display name ships when it is
// non-empty, else its two FmtStr names flattened (allocations not tested, the result of Flatten
// ignored); then the vibe's affiliation and its attitude towards info.VibeOtherGroupID.
// Retail: 0x06b34ed0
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
// Same sender shape as above.

// Retail: 0x06b33ef0
void CClientImpl::SendServerSetEquipment(unsigned int clientID, const EquipDescVector& equipment) {
    CServerSetEquipmentPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SETEQUIPMENT, &packet) != 0)
        return;
    RPCServerEquipHandle handle;
    RPCServerEquipHandleFromVector(&equipment, &handle, true);
    packet->AssignEquipment(handle);
    PushToClient(clientID, packet);
}

// Same body as SendServerSetEquipment; only the packet type differs.
// Retail: 0x06b33f80
void CClientImpl::SendServerSetCargo(unsigned int clientID, const EquipDescVector& cargo) {
    CServerSetCargoPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SETCARGO, &packet) != 0)
        return;
    RPCServerEquipHandle handle;
    RPCServerEquipHandleFromVector(&cargo, &handle, true);
    packet->AssignEquipment(handle);
    PushToClient(clientID, packet);
}

// Retail: 0x06b34010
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
        packet->SetHardpoint(item.Hardpoint.Value,
            (unsigned int)std::strlen(item.Hardpoint.Value));
    }
    PushToClient(clientID, packet);
}

// Retail: 0x06b36700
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

// Any other CameraMode keeps the Mode the constructor sets, 1.
// Retail: 0x06b36500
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

// The text allocation is not tested, as in the original.
// Retail: 0x06b36850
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

// One record per entry. As in the original, the null test on a record only skips its zeroing,
// and the text allocations are not tested.
// Retail: 0x06b36ae0
void CClientImpl::SendServerSetMissionObjectives(const unsigned int& clientID,
                                                 const ServerSetMissionObjectivesInfo& info) {
    CServerSetMissionObjectivesPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SETMISSIONOBJECTIVES, &packet) != 0)
        return;
    packet->MissionID = info.MissionID;
    packet->MissionType = info.MissionType;
    packet->Title.Size = RPCGetFlattenedFmtStrSize(info.Title);
    packet->Title.Data = static_cast<unsigned char*>(::operator new(packet->Title.Size, std::nothrow));
    info.Title.Flatten(packet->Title.Data, packet->Title.Size);
    packet->Description.Size = RPCGetFlattenedFmtStrSize(info.Description);
    packet->Description.Data = static_cast<unsigned char*>(::operator new(packet->Description.Size, std::nothrow));
    info.Description.Flatten(packet->Description.Data, packet->Description.Size);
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

// Retail: 0x06b340c0
void CClientImpl::SendServerSetRemoveItem(unsigned int clientID, int removeResult, unsigned short itemID, int count) {
    CServerSetRemoveItemPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SETREMOVEITEM, &packet) != 0)
        return;
    packet->Field_0x08 = (unsigned int)removeResult;
    packet->Field_0x00 = itemID;
    packet->Field_0x04 = (unsigned int)count;
    PushToClient(clientID, packet);
}

// Same body as SendServerGFScriptBehavior except the opcode.
// Retail: 0x06b341c0
void CClientImpl::SendServerGFUpdateChar(unsigned int clientID, const unsigned char* data, unsigned int size) {
    CServerGFUpdateCharPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_GFUPDATECHAR, &packet) == 0) {
        packet->SetData(data, size);
        PushToClient(clientID, packet);
    }
}

// Same body as SendServerGFScriptBehavior except the opcode.
// Retail: 0x06b344f0
void CClientImpl::SendServerGFMissionVendorAcceptance(unsigned int clientID, const unsigned char* data, unsigned int size) {
    CServerGFMissionVendorAcceptancePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE, &packet) == 0) {
        packet->SetData(data, size);
        PushToClient(clientID, packet);
    }
}

// The position is copied bit for bit.
// Retail: 0x06b35e20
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

// Position and orientation are copied bit for bit.
// Retail: 0x06b36370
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

// Retail: 0x06b346b0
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

// Retail: 0x06b37aa0
void CClientImpl::SendServerRepairObject(unsigned int clientID, const ServerRepairObjectInfo& info) {
    CServerRepairObjectPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_REPAIROBJECT, &packet) != 0)
        return;
    packet->EquipID = info.EquipID;
    packet->ObjectID = info.ObjectID;
    packet->Points = (int)info.Points;
    PushToClient(clientID, packet);
}

// Retail: 0x06b36320
void CClientImpl::SendServerSystemSwitchOut(unsigned int clientID, const ServerSystemSwitchOutInfo& info) {
    CServerSystemSwitchOutPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SYSTEM_SWITCH_OUT, &packet) != 0)
        return;
    packet->Field_0x00 = info.ShipID;
    packet->Field_0x04 = info.GateID;
    PushToClient(clientID, packet);
}

// Retail: 0x06b35bf0
void CClientImpl::SendServerRequestCreateShipResp(unsigned int clientID, bool success, unsigned int shipID) {
    CServerRequestCreateShipRespPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_REQUESTCREATESHIPRESP, &packet) != 0)
        return;
    packet->ShipID = shipID;
    packet->Success = (unsigned char)success;
    PushToClient(clientID, packet);
}

// Retail: 0x06b34a30
void CClientImpl::SendServerAdjustAttitude(unsigned int clientID, const PayloadServerAdjustAttitude& info) {
    CServerAdjustAttitudePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_ADJUSTATTITUDE, &packet) != 0)
        return;
    packet->VibeHandle = info.VibeHandle;
    packet->Attitude = info.Attitude;
    PushToClient(clientID, packet);
}

// Floats are copied bit for bit.
// Retail: 0x06b361f0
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

// Floats are copied bit for bit.
// Retail: 0x06b35d30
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

// Retail: 0x06b36cd0
void CClientImpl::SendServerSetCash(const unsigned int& clientID, int cash) {
    CServerSetCashPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SETCASH, &packet) == 0) {
        packet->Value = (unsigned int)cash;
        PushToClient(clientID, packet);
    }
}

// Retail: 0x06b36d10
void CClientImpl::SendServerSetNumKills(const unsigned int& clientID, int numKills) {
    CServerSetNumKillsPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SETNUMKILLS, &packet) == 0) {
        packet->Value = (unsigned int)numKills;
        PushToClient(clientID, packet);
    }
}

// Retail: 0x06b36d50
void CClientImpl::SendServerSetMissionSuccesses(const unsigned int& clientID, int numSuccesses) {
    CServerSetMissionSuccessesPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SETMISSIONSUCCESSES, &packet) != 0)
        return;
    packet->Value =
        (unsigned int)numSuccesses;
    PushToClient(clientID, packet);
}

// Retail: 0x06b35ef0
void CClientImpl::SendServerScanNotify(unsigned int clientID, unsigned int scannerID, unsigned int goodID) {
    CServerScanNotifyPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SCANNOTIFY, &packet) != 0)
        return;
    packet->Field_0x00 = scannerID;
    packet->Field_0x04 = goodID;
    PushToClient(clientID, packet);
}

// One record per item, its floats copied bit for bit. As in the original, the record's
// orientation takes the item's w, y, x, z (x and y swapped).
// Retail: 0x06b365a0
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

// Floats are copied bit for bit.
// Retail: 0x06b35c40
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

// The name and relation allocations are not tested, as in the original. The relations are
// gathered in a local list, deep-copied into the packet and freed after the send.
// Retail: 0x06b34830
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

// The name is set with its terminating zero; the relation list is built as in
// SendServerSetReputation.
// Retail: 0x06b36080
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

// The equipment handle takes only the unequipped items.
// Retail: 0x06b37b00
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
// Same sender shape as above.

// Retail: 0x06b33e70
void CClientImpl::SendServerSetHullStatus(unsigned int clientID, float hullStatus) {
    CSetHullStatusPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SETHULLSTATUS, &packet) == 0) {
        packet->Value = hullStatus;
        PushToClient(clientID, packet);
    }
}

// Retail: 0x06b34540
void CClientImpl::SendServerGFMissionVendorWhyEmpty(unsigned int clientID, unsigned int reason) {
    CServerGFMissionVendorWhyEmptyPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY, &packet) != 0)
        return;
    packet->Value =
        (unsigned char)reason;
    PushToClient(clientID, packet);
}

// Retail: 0x06b362c0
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

// Retail: 0x06b34710
void CClientImpl::SendServerUseItem(unsigned int clientID, const PayloadServerUseItem& info) {
    CServerUseItemPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_USE_ITEM, &packet) != 0)
        return;
    packet->ObjectID = info.ObjectID;
    packet->EquipID = info.EquipID;
    packet->Count = info.Count;
    PushToClient(clientID, packet);
}

// Retail: 0x06b34bc0
void CClientImpl::SendServerSendNNMessage(unsigned int clientID, unsigned int messageID) {
    CServerSendNNMessagePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SENDNNMESSAGE, &packet) == 0) {
        packet->Value = messageID;
        PushToClient(clientID, packet);
    }
}

// The text allocation is not tested, as in the original.
// Retail: 0x06b36a20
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

// Retail: 0x06b36760
void CClientImpl::SendServerMissionSaveA(unsigned int clientID, unsigned long missionID) {
    CServerMissionSaveAPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_MISSIONSAVEA, &packet) == 0) {
        packet->Value = missionID;
        PushToClient(clientID, packet);
    }
}

// Retail: 0x06b367a0
void CClientImpl::SendServerMarkObj(const unsigned int& clientID, unsigned int objectID, int markType) {
    CServerMarkObjPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_MARKOBJ, &packet) != 0)
        return;
    packet->ObjectID = objectID;
    packet->MarkType = (unsigned char)markType;
    PushToClient(clientID, packet);
}

// Retail: 0x06b367f0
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

// Retail: 0x06b36d90
void CClientImpl::SendServerSetMissionFailures(const unsigned int& clientID, int numFailures) {
    CServerSetMissionFailuresPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SETMISSIONFAILURES, &packet) != 0)
        return;
    packet->Value =
        (unsigned int)numFailures;
    PushToClient(clientID, packet);
}

// Retail: 0x06b364a0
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

// Retail: 0x06b37bb0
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

// The two floats are copied bit for bit.
// Retail: 0x06b37c30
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

// Every float is copied bit for bit.
// Retail: 0x06b36950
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

// The packet has no payload.
// Retail: 0x06b369e0
void CClientImpl::SendServerRevertCamera(const unsigned int& clientID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_REVERT_CAMERA, &packet) == 0) {
        PushToClient(clientID, packet);
    }
}

// Retail: 0x06b36910
void CClientImpl::SendServerSetStoryCue(const unsigned int& clientID, const unsigned int& cueID) {
    CServerSetStoryCuePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SET_STORY_CUE, &packet) == 0) {
        packet->Value = cueID;
        PushToClient(clientID, packet);
    }
}

// The offset is copied bit for bit.
// Retail: 0x06b380c0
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

// Retail: 0x06b38120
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

// The packet has no payload.
// Retail: 0x06b381a0
void CClientImpl::SendServerCancelMusic(unsigned int clientID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_CANCEL_MUSIC, &packet) == 0) {
        PushToClient(clientID, packet);
    }
}

// Retail: 0x06b381d0
void CClientImpl::SendServerPlaySoundEffect(unsigned int clientID, unsigned int soundID) {
    CServerPlaySoundEffectPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_PLAY_SOUND_EFFECT, &packet) == 0) {
        packet->Value = soundID;
        PushToClient(clientID, packet);
    }
}

// As in the original, hint is used with no null test. Its serialized data goes to the packet
// with its kind, and back to CBaseHint::CleanUp before the send.
// Retail: 0x06b35e80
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

// Copied field by field; padding bytes are not copied.
// Retail: 0x06b35f40
void CClientImpl::SendServerSetDirective(const unsigned int& clientID, const PayloadServerSetDirective& info) {
    CServerSetDirectivePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SETDIRECTIVE, &packet) == 0) {
        packet->SetDirective(info);
        PushToClient(clientID, packet);
    }
}

// Retail: 0x06b37fc0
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

// Retail: 0x06b38020
void CClientImpl::SendServerPlayerListRemove(unsigned int clientID, unsigned int playerID) {
    CServerPlayerListPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_PLAYERLIST, &packet) != 0)
        return;
    packet->Kind = PLAYER_LIST_KIND_DROP;
    packet->SetEntry(nullptr, playerID);
    PushToClient(clientID, packet);
}

// Retail: 0x06b38070
void CClientImpl::SendServerPlayerListClear(unsigned int clientID) {
    CServerPlayerListPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_PLAYERLIST, &packet) != 0)
        return;
    packet->Kind = PLAYER_LIST_KIND_CLEAR;
    packet->SetEntry(nullptr, 0);
    PushToClient(clientID, packet);
}

// Retail: 0x06b33eb0
void CClientImpl::SendServerSetCollisionGroups(unsigned int clientID, const std::list<CollisionGroupDesc>& groups) {
    CServerSetCollisionGroupsPacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_SETCOLLISIONGROUPS, &packet) == 0) {
        packet->SetGroups(groups);
        PushToClient(clientID, packet);
    }
}

// The accessory ids are copied from the costume, at most as many as the costume holds, and the
// packet carries that bounded count. The original copies as many as the costume's count says,
// unbounded, so a count above RPC_COSTUME_ACCESSORY_SLOTS reads past the costume and writes past
// the accessory array of the packet. As in the original, the TextIDs allocation is not tested.
// Retail: 0x06b34a80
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
    packet->Body.PartIDs[0] = commCostume.PartIDs[0];
    packet->Body.PartIDs[1] = commCostume.PartIDs[1];
    packet->Body.PartIDs[2] = commCostume.PartIDs[2];
    packet->Body.PartIDs[3] = commCostume.PartIDs[3];
    // The costume and the packet have the same number of accessory slots.
    unsigned int const accessoryCount = (commCostume.AccessoryCount < RPC_COSTUME_ACCESSORY_SLOTS)
        ? commCostume.AccessoryCount : RPC_COSTUME_ACCESSORY_SLOTS;
    packet->Body.AccessoryCount = accessoryCount;
    for (unsigned int index = 0; index < accessoryCount; ++index) {
        packet->Body.AccessoryIDs[index] = commCostume.AccessoryIDs[index];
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

// The eight FLPACKET_SERVER_MISCOBJUPDATE senders; each fills its fields through the packet's
// setters.

// Retail: 0x06b37cb0
void CClientImpl::SendServerMiscObjUpdateObjectGroup(unsigned int clientID, unsigned int objectID, unsigned int groupID) {
    CServerMiscObjUpdatePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_MISCOBJUPDATE, &packet) != 0)
        return;
    packet->SetObjectID(objectID);
    packet->SetGroupID(groupID);
    PushToClient(clientID, packet);
}

// Retail: 0x06b37d50
void CClientImpl::SendServerMiscObjUpdateMission(unsigned int clientID, unsigned int missionID, unsigned int missionSetBy) {
    CServerMiscObjUpdatePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_MISCOBJUPDATE, &packet) == 0) {
        packet->SetMission(missionID, missionSetBy);
        PushToClient(clientID, packet);
    }
}

// Retail: 0x06b37ef0
void CClientImpl::SendServerMiscObjUpdateMotd(unsigned int clientID, const std::wstring& motd) {
    CServerMiscObjUpdatePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_MISCOBJUPDATE, &packet) == 0) {
        packet->SetText(motd);
        PushToClient(clientID, packet);
    }
}

// Retail: 0x06b37d00
void CClientImpl::SendServerMiscObjUpdateAffiliation(unsigned int clientID, unsigned int objectID,
                                                     unsigned int affiliation) {
    CServerMiscObjUpdatePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_MISCOBJUPDATE, &packet) != 0)
        return;
    packet->SetObjectID(objectID);
    packet->SetAffiliation(affiliation);
    PushToClient(clientID, packet);
}

// Retail: 0x06b37da0
void CClientImpl::SendServerMiscObjUpdateRank(unsigned int clientID, unsigned int playerID, int rank) {
    CServerMiscObjUpdatePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_MISCOBJUPDATE, &packet) != 0)
        return;
    packet->SetPlayerID(playerID);
    packet->SetRank((unsigned short)rank);
    PushToClient(clientID, packet);
}

// Retail: 0x06b37e50
void CClientImpl::SendServerMiscObjUpdatePlayerGroup(unsigned int clientID, unsigned int playerID, unsigned int groupID) {
    CServerMiscObjUpdatePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_MISCOBJUPDATE, &packet) != 0)
        return;
    packet->SetPlayerID(playerID);
    packet->SetGroupID(groupID);
    PushToClient(clientID, packet);
}

// Retail: 0x06b37ea0
void CClientImpl::SendServerMiscObjUpdateSystem(unsigned int clientID, unsigned int playerID, unsigned int systemID) {
    CServerMiscObjUpdatePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_MISCOBJUPDATE, &packet) != 0)
        return;
    packet->SetPlayerID(playerID);
    packet->SetSystemID(systemID);
    PushToClient(clientID, packet);
}

// Retail: 0x06b37df0
void CClientImpl::SendServerMiscObjUpdateFormation(unsigned int clientID, const std::vector<unsigned int>& memberIDs) {
    CServerMiscObjUpdatePacket* packet = nullptr;
    if (m_PacketFactory->AllocateAs(FLPACKET_SERVER_MISCOBJUPDATE, &packet) != 0)
        return;
    for (std::vector<unsigned int>::const_iterator it = memberIDs.begin(); it != memberIDs.end(); ++it) {
        packet->AddID(*it);
    }
    PushToClient(clientID, packet);
}

// Outside single player the vibe's affiliation, its attitude and its two flattened names are
// added; as in the original, the name allocations are not tested.
// Retail: 0x06b34c50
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
