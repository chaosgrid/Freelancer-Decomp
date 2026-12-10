// RemoteServer's receive side: IServerImpl::HandlePacket and its two parts, the receivers of the
// common packets (RPCHandleIncomingPacket) and of the server packets (RPCHandleServerPacket).
// Each receiver rebuilds the arguments of the call from the packet and calls the matching IClient
// method in the game. In the original, HandlePacket is one function for both channels.
//
// Retail: RemoteServer.dll.

#define RPCLOCAL_EXPORTS
#include <windows.h>
#include "RPC/IServerImpl.h"
#include "Server/Pub.h"
#include "RPC/IClient.h"
#include "Server/CreateInfo.h"
#include "Server/CharacterSet.h"
#include "Common/CmnMisc.h"
#include "Common/Archetype.h"
#include "RPC/Packet.h"
#include "RPC/IClientArgs.h"
#include "Freelancer/IClientImpl.h"
#include "Common/EquipDesc.h"
#include "../RemoteCommon/CommonPacketCodecs.h"
#include "../RemoteCommon/ServerChannelCodecs.h"
#include "../RemoteCommon/ServerChannelCodecs01To1F.h"
#include "../RemoteCommon/ServerChannelCodecs20To3F.h"
#include "../RemoteCommon/ServerChannelCodecs40To5B.h"

#include <list>
#include <new>
#include <cstring>
#include <cwchar>

// Variables local to this file.
namespace
{
    IClient* g_GameClient = static_cast<IClient*>(&g_Client);
    IChatClient* g_GameChatClient = static_cast<IChatClient*>(&g_Client);
} // namespace

struct CRPCLocalCostumeHint final : public CCostumeHint
{
};

// ----- FLPACKET_SERVER_CHARACTERINFO receiver -----

// Helpers local to this file.
namespace
{
    // The body of IServerImpl::HandleCharacterInfo; `this` is never read, so the
    // FLPACKET_SERVER_CHARACTERINFO case and the exported member share it. The packet is used
    // without a null test. The packet's list is deep-copied into a local list; for each copy a
    // new CharacterSet::CharacterInfo is filled (a failed allocation skips the fill but is still
    // appended to the set), and the copy is then freed on the spot while its node keeps the
    // dangling pointer. The original destroys the set before the local list's nodes; the
    // reverse order here only changes the order of frees.
    bool RPCServerHandleCharacterInfo(const CDAPacket* packet, IClient* client,
        unsigned int clientID) {
        const CDAPCharacterInfo* typed =
            static_cast<const CDAPCharacterInfo*>(packet);
        CharacterSet set;
        std::list<RPCServerCharacterRecord*> local;
        typed->CopyRecordsTo(local);
        for (std::list<RPCServerCharacterRecord*>::iterator it = local.begin(); it != local.end();
             ++it) {
            const RPCServerCharacterRecord* source = *it;                      // untested
            CharacterSet::CharacterInfo* info = new (std::nothrow) CharacterSet::CharacterInfo();
            if (info != nullptr) {
                source->FillInfo(info);
            }
            set.Characters.Append(info);
            if (*it != nullptr) {
                delete *it;
            }
        }
        set.SaveFailureCount = typed->SaveFailureCount;
        client->SendServerCharacterInfo(clientID, set);
        return true;
    }
} // namespace

// Retail: 0x06bd4750
bool IServerImpl::HandleCharacterInfo(CDAPCharacterInfo* packet, IClient* client, unsigned int clientID) {
    return RPCServerHandleCharacterInfo(reinterpret_cast<const CDAPacket*>(packet), client, clientID);
}
// ----- end FLPACKET_SERVER_CHARACTERINFO receiver -----

// Nothing in RemoteServer calls it; the FLPACKET_SERVER_DAMAGEOBJECT case repeats its body.
// `this` is unused.
// Retail: 0x06bd5030
bool IServerImpl::HandleDamageObject(CDAPDamageSpaceObj* packet, IClient* client, unsigned int clientID) {
    if (packet == nullptr) {
        return false;
    }
    const CDAPDamageSpaceObj* typed =
        reinterpret_cast<const CDAPDamageSpaceObj*>(packet);
    DamageList local;
    local = typed->Damage;
    client->SendServerDamageObject(clientID, typed->ObjectID, local);
    return true;
}

// Helpers local to this file.
namespace {
// ----- Relation array for FLPACKET_SERVER_SETREPUTATION and FLPACKET_SERVER_SETGROUPFEELINGS -----
// One Relation per list entry, allocated with no null test; every non-null relation is copied
// at a 16-bit index and then freed. The list keeps its (now dangling) values; only its nodes are freed later.
::Reputation::Relation* RPCServerRelationArrayFromList(
    std::list< ::Reputation::Relation*>& local) {
    ::Reputation::Relation* array = static_cast< ::Reputation::Relation*>(::operator new(
        (unsigned int)local.size() * sizeof(::Reputation::Relation), std::nothrow));
    unsigned short at = 0;
    for (std::list< ::Reputation::Relation*>::iterator it = local.begin(); it != local.end(); ++it) {
        ::Reputation::Relation* relation = *it;
        if (relation == nullptr) continue;
        array[at].GroupID = relation->GroupID;
        std::memcpy(&array[at].Feeling, &relation->Feeling, sizeof(array[at].Feeling));
        ++at;
        ::operator delete(relation);
    }
    return array;
}
// ----- end relation array -----


void RPCHandleServerPacket(unsigned int clientID, CDAPacket* packet, IClient* client)
{
    unsigned int opcode = packet->GetOpcode();

        switch (opcode)
        {
            case FLPacketOpcode(FLPACKET_SERVER_CONNECTRESPONSE):
            {
                // The only SERVER call without a client id.
                client->OnConnect(static_cast<const CConnectResponsePacket*>(packet)->Value);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_LOGINRESPONSE):
            {
                // The byte goes through a static, as in the original.
                static unsigned char gLoginResponseStatic = 0;
                gLoginResponseStatic = static_cast<const CLoginResponsePacket*>(packet)->Value;
                client->SendServerLoginResponse(1, gLoginResponseStatic);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_CHARACTERINFO):
            {
                // HandleCharacterInfo(packet, g_GameClient, 1); `this` is unused by the member, so
                // the shared body is called directly.
                RPCServerHandleCharacterInfo(packet, client, 1);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_CREATESHIP):
            {
                const CServerCreateShipPacket* typed =
                    static_cast<const CServerCreateShipPacket*>(packet);
                // FmtStr::Unflatten ignores the block size; a packet whose name block does not
                // hold the FmtStr it starts is dropped here (the original reads on past it). A
                // block of 0 bytes is read as no name (the original reads a 6-byte header past
                // it).
                if (!SinglePlayer() &&
                    ((typed->NameASize != 0 && !RPCFlatFmtStrFits(typed->NameA, typed->NameASize)) ||
                     (typed->NameBSize != 0 && !RPCFlatFmtStrFits(typed->NameB, typed->NameBSize))))
                    break;
                // A function-local static, as in the original.
                static CShipCreateInfo gCreateShipInfo;
                RPCServerCreateObjectRead(&typed->Object, &gCreateShipInfo);
                gCreateShipInfo.UsingTradelane = typed->UsingTradelane;
                gCreateShipInfo.OwnerPlayer = typed->OwnerPlayer;
                gCreateShipInfo.GroupID = (unsigned int)typed->GroupID;
                gCreateShipInfo.GroupNameID = (unsigned int)typed->GroupNameID;
                gCreateShipInfo.ReputationRank = (unsigned int)typed->ReputationRank;
                std::memcpy(&gCreateShipInfo.Throttle, &typed->Throttle, sizeof(gCreateShipInfo.Throttle));
                // x is a bit copy; y and z go through x87, as in the original.
                std::memcpy(&gCreateShipInfo.AngularVelocity.x, &typed->AngularVelocity.x, sizeof(gCreateShipInfo.AngularVelocity.x));
                gCreateShipInfo.AngularVelocity.y = typed->AngularVelocity.y;
                gCreateShipInfo.AngularVelocity.z = typed->AngularVelocity.z;
                std::memcpy(&gCreateShipInfo.Velocity.x, &typed->Velocity.x, sizeof(gCreateShipInfo.Velocity.x));
                gCreateShipInfo.Velocity.y = typed->Velocity.y;
                gCreateShipInfo.Velocity.z = typed->Velocity.z;
                gCreateShipInfo.MarkedBy = typed->MarkedBy;
                if (!SinglePlayer()) {
                    // The vibe is the packet's Object.VibeGroupID.
                    FmtStr nameA;
                    FmtStr nameB;
                    nameA.Unflatten(typed->NameASize != 0 ? typed->NameA : nullptr, typed->NameASize);
                    nameB.Unflatten(typed->NameBSize != 0 ? typed->NameB : nullptr, typed->NameBSize);
                    const int& group = typed->Object.VibeGroupID;
                    Reputation::Vibe::EnsureExists(group);
                    Reputation::Vibe::SetName(group, nameA, nameB, typed->DisplayName);
                    Reputation::Vibe::SetAffiliation(group, typed->Affiliation, false);
                    Reputation::Vibe::SetAttitudeTowardsPlayer(group, typed->Attitude);
                }
                client->SendServerCreateShip(1, gCreateShipInfo);
                gCreateShipInfo.Clear();
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_DAMAGEOBJECT):
            {
                // HandleDamageObject's body, with client id 1.
                const CDAPDamageSpaceObj* typed =
                    static_cast<const CDAPDamageSpaceObj*>(packet);
                DamageList local;
                local = typed->Damage;
                client->SendServerDamageObject(1, typed->ObjectID, local);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_DESTROYOBJECT):
            {
                // A function-local static, as in the original. The byte is zero-extended into
                // the dword.
                const CServerDestroyObjectPacket* typed =
                    static_cast<const CServerDestroyObjectPacket*>(packet);
                static ServerDestroyObjectInfo gDestroyObjectStatic;
                gDestroyObjectStatic.ObjectID = typed->ObjectID;
                const unsigned int widened = typed->DestroyType;
                std::memcpy(&gDestroyObjectStatic.DestroyType, &widened, sizeof(widened));
                client->SendServerDestroyObject(1, gDestroyObjectStatic);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_LAUNCH):
            {
                const CServerLaunchPacket* typed = static_cast<const CServerLaunchPacket*>(packet);
                ServerLaunchInfo info;
                info.ShipID = typed->ShipID;
                info.LaunchObjID = typed->LaunchObjID;
                info.LaunchPosIndex = typed->LaunchPosIndex;
                std::memcpy(&info.Orientation, &typed->Orientation, sizeof(info.Orientation));
                std::memcpy(&info.Position, &typed->Position, sizeof(info.Position));
                client->SendServerLaunch(1, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_CHARSELECTVERIFIED):
            {
                // Unused_0x04 stays unwritten as in the original; the game never reads it.
                // The double is a bit copy.
                const CServerCharSelectVerifiedPacket* typed =
                    static_cast<const CServerCharSelectVerifiedPacket*>(packet);
                ServerCharSelectVerifiedInfo info;
                info.VibeHandle = (int)typed->RepInstance;
                std::memcpy(&info.ServerTime, &typed->Time, sizeof(info.ServerTime));
                client->SendServerCharSelectVerified(1, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_ACTIVATEOBJECT):
            {
                // A static, as in the original; only the Activate byte is written, so the pad
                // bytes after it stay zero.
                const CServerActivateObjectPacket* typed =
                    static_cast<const CServerActivateObjectPacket*>(packet);
                static PayloadServerActivateObject gActivateObjectStatic;
                gActivateObjectStatic.ObjectID = typed->ObjectID;
                gActivateObjectStatic.Activate = typed->Activate;
                gActivateObjectStatic.ActivateParam = typed->ActivateParam;
                client->SendServerActivateObject(1, gActivateObjectStatic);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_LAND):
            {
                const CServerLandPacket* typed = static_cast<const CServerLandPacket*>(packet);
                ServerLandInfo info;
                info.ShipID = typed->Field_0x00;
                info.DockID = typed->Field_0x04;
                info.BaseID = typed->Field_0x08;
                client->SendServerLand(1, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETSTARTROOM):
            {
                const CServerSetStartRoomPacket* typed =
                    static_cast<const CServerSetStartRoomPacket*>(packet);
                client->SendServerSetStartRoom(1, typed->Field_0x00, typed->Field_0x04);
                break;
            }
            // GF list cases: every IClient argument is read straight off the packet, client
            // id 1; the packet stays owned by the caller (its destructor frees a blob's data).
            case FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST):
                client->SendServerGFCompleteNewsBroadcastList(1,
                    static_cast<CServerGFCompleteNewsBroadcastListPacket*>(packet)->Value);
                break;
            case FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETECHARLIST):
                client->SendServerGFCompleteCharList(1,
                    static_cast<CServerGFCompleteCharListPacket*>(packet)->Value);
                break;
            case FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST):
                client->SendServerGFCompleteMissionComputerList(1,
                    static_cast<CServerGFCompleteMissionComputerListPacket*>(packet)->Value);
                break;
            case FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST):
                client->SendServerGFCompleteScriptBehaviorList(1,
                    static_cast<CServerGFCompleteScriptBehaviorListPacket*>(packet)->Value);
                break;
            case FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST):
                client->SendServerGFCompleteAmbientScriptList(1,
                    static_cast<CServerGFCompleteAmbientScriptListPacket*>(packet)->Value);
                break;
            case FLPacketOpcode(FLPACKET_SERVER_GFDESTROYNEWSBROADCAST):
            {
                const CServerGFDestroyNewsBroadcastPacket* typed =
                    static_cast<const CServerGFDestroyNewsBroadcastPacket*>(packet);
                client->SendServerGFDestroyNewsBroadcast(1, typed->Field_0x00, typed->Field_0x04);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFDESTROYCHARACTER):
            {
                const CServerGFDestroyCharacterPacket* typed =
                    static_cast<const CServerGFDestroyCharacterPacket*>(packet);
                client->SendServerGFDestroyCharacter(1, typed->Field_0x00, typed->Field_0x04);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER):
            {
                const CServerGFDestroyMissionComputerPacket* typed =
                    static_cast<const CServerGFDestroyMissionComputerPacket*>(packet);
                client->SendServerGFDestroyMissionComputer(1, typed->Field_0x00, typed->Field_0x04);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR):
            {
                const CServerGFDestroyScriptBehaviorPacket* typed =
                    static_cast<const CServerGFDestroyScriptBehaviorPacket*>(packet);
                client->SendServerGFDestroyScriptBehavior(1, typed->Field_0x00, typed->Field_0x04);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT):
            {
                const CServerGFDestroyAmbientScriptPacket* typed =
                    static_cast<const CServerGFDestroyAmbientScriptPacket*>(packet);
                client->SendServerGFDestroyAmbientScript(1, typed->Field_0x00, typed->Field_0x04);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFSCRIPTBEHAVIOR):
            {
                const CServerGFScriptBehaviorPacket* typed =
                    static_cast<const CServerGFScriptBehaviorPacket*>(packet);
                client->SendServerGFScriptBehavior(1, typed->Data, typed->Size);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER):
            {
                const CServerGFUpdateMissionComputerPacket* typed =
                    static_cast<const CServerGFUpdateMissionComputerPacket*>(packet);
                client->SendServerGFUpdateMissionComputer(1, typed->Data, typed->Size);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFUPDATENEWSBROADCAST):
            {
                const CServerGFUpdateNewsBroadcastPacket* typed =
                    static_cast<const CServerGFUpdateNewsBroadcastPacket*>(packet);
                client->SendServerGFUpdateNewsBroadcast(1, typed->Data, typed->Size);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT):
            {
                const CServerGFUpdateAmbientScriptPacket* typed =
                    static_cast<const CServerGFUpdateAmbientScriptPacket*>(packet);
                client->SendServerGFUpdateAmbientScript(1, typed->Data, typed->Size);
                break;
            }
            // ===== SERVER 0x20..0x3f =====
            case FLPacketOpcode(FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE):
            {
                const CServerGFMissionVendorAcceptancePacket* typed =
                    static_cast<const CServerGFMissionVendorAcceptancePacket*>(packet);
                client->SendServerGFMissionVendorAcceptance(1, typed->Data, typed->Size);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SYSTEM_SWITCH_OUT):
            {
                // Both values go through a static, as in the original.
                static ServerSystemSwitchOutInfo gSystemSwitchOut;
                const CServerSystemSwitchOutPacket* typed =
                    static_cast<const CServerSystemSwitchOutPacket*>(packet);
                gSystemSwitchOut.ShipID = typed->Field_0x00;
                gSystemSwitchOut.GateID = typed->Field_0x04;
                client->SendServerSystemSwitchOut(1, gSystemSwitchOut);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SYSTEM_SWITCH_IN):
            {
                // A function-local static, as in the original; every value is a bit copy.
                const CServerSystemSwitchInPacket* typed =
                    static_cast<const CServerSystemSwitchInPacket*>(packet);
                static PayloadServerSystemSwitchIn gSystemSwitchInStatic;
                std::memcpy(&gSystemSwitchInStatic.Position, &typed->Position,
                    sizeof(gSystemSwitchInStatic.Position));
                std::memcpy(&gSystemSwitchInStatic.Orientation, &typed->Orientation,
                    sizeof(gSystemSwitchInStatic.Orientation));
                gSystemSwitchInStatic.ShipID = typed->ShipID;
                gSystemSwitchInStatic.JumpObjTypeBits = typed->JumpObjTypeBits;
                client->SendServerSystemSwitchIn(1, gSystemSwitchInStatic);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETSHIPARCH):
            {
                client->SendServerSetShipArch(1, static_cast<const CSetShipArchPacket*>(packet)->Value);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETEQUIPMENT):
            {
                // The vector is built first and the handle second, so the handle is destroyed
                // first.
                EquipDescVector vector;
                RPCServerEquipHandle handle;
                static_cast<const CServerSetEquipmentPacket*>(packet)->ExtractEquipment(&handle);
                RPCServerEquipVectorFromHandle(&handle, &vector);
                client->SendServerSetEquipment(1, vector);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETCARGO):
            {
                EquipDescVector vector;
                RPCServerEquipHandle handle;
                static_cast<const CServerSetCargoPacket*>(packet)->ExtractEquipment(&handle);
                RPCServerEquipVectorFromHandle(&handle, &vector);
                client->SendServerSetCargo(1, vector);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFUPDATECHAR):
            {
                const CServerGFUpdateCharPacket* typed =
                    static_cast<const CServerGFUpdateCharPacket*>(packet);
                client->SendServerGFUpdateChar(1, typed->Data, typed->Size);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_REQUESTCREATESHIPRESP):
            {
                const CServerRequestCreateShipRespPacket* typed =
                    static_cast<const CServerRequestCreateShipRespPacket*>(packet);
                // The wire byte as the bool: the callee keeps one byte, so only values above 1
                // would differ.
                client->SendServerRequestCreateShipResp(1, typed->Success != 0, typed->ShipID);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_CREATELOOT):
            {
                // An empty list sends nothing. count is the low byte of the list size. The copy
                // loop does not test the array allocation (a failed allocation is written
                // through, as in the original); each element first gets its defaults, and the
                // records are copied at a byte index. The original leaves the request's pad
                // bytes and each element's Pad47 uninitialised; here they start at zero.
                const CServerCreateLootPacket* typed =
                    static_cast<const CServerCreateLootPacket*>(packet);
                const std::list<RPCServerLootRecord>& loot = typed->Loot;
                if (loot.size() == 0) break;
                const unsigned char count = (unsigned char)loot.size();
                ServerCreateLootRequest request;
                request.Count = count;
                request.MarkedBy = 0;
                request.Temporary = 0;
                request.Pad0a[0] = 0;
                request.Pad0a[1] = 0;
                request.Items = nullptr;
                request.OwnerID = typed->OwnerID;
                request.Kind = typed->Kind;
                request.Pad11[0] = 0;
                request.Pad11[1] = 0;
                request.Pad11[2] = 0;
                ServerLootDesc* items = static_cast<ServerLootDesc*>(
                    ::operator new((unsigned int)count * sizeof(ServerLootDesc), std::nothrow));
                if (items != nullptr) {
                    for (unsigned int index = 0; index < count; ++index) {
                        ServerLootDesc& desc = items[index];
                        desc.LootID = 0;
                        desc.ContentsNickname = 0;
                        desc.ContentsHitPts = 0.0f;
                        desc.Units = 0;
                        desc.ContainerNickname = 0;
                        desc.HitPts = 0.0f;
                        desc.NameOverride = 0;
                        desc.Field_0x44 = 1;
                        desc.Temporary = 0;
                        desc.MarkedBy = 0;
                        desc.Pad47 = 0;
                    }
                }
                request.Items = items;
                unsigned char at = 0;
                for (std::list<RPCServerLootRecord>::const_iterator it = loot.begin();
                    it != loot.end(); ++it, ++at) {
                    const RPCServerLootRecord& record = *it;
                    ServerLootDesc& desc = items[at];
                    desc.LootID = record.LootID;
                    desc.ContentsNickname = record.ContentsNickname;
                    std::memcpy(&desc.ContentsHitPts, &record.ContentsHitPts, sizeof(desc.ContentsHitPts));
                    desc.Units = record.Units;
                    desc.ContainerNickname = record.ContainerNickname;
                    std::memcpy(&desc.HitPts, &record.HitPts, sizeof(desc.HitPts));
                    desc.NameOverride = record.NameOverride;
                    std::memcpy(&desc.Position, &record.Position, sizeof(desc.Position));
                    std::memcpy(&desc.Velocity, &record.Velocity, sizeof(desc.Velocity));
                    std::memcpy(&desc.Orientation, &record.Orientation, sizeof(desc.Orientation));
                    desc.MarkedBy = record.MarkedBy;
                    desc.Temporary = record.Temporary;
                }
                client->SendServerCreateLoot(1, request);
                ::operator delete(items);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETREPUTATION):
            {
                // The packet's relations are deep-copied into a local list and flattened into an
                // array that is freed after the send. The original leaves Rank, the pad bytes and
                // the rest of DisplayName uninitialised; here they start at zero.
                const CServerSetReputationPacket* typed =
                    static_cast<const CServerSetReputationPacket*>(packet);
                ServerSetReputationInfo info;
                info.Relations = nullptr;
                info.RelationCount = 0;
                info.Rank = 0;
                info.Pad_0x15[0] = 0;
                info.Pad_0x15[1] = 0;
                info.Pad_0x15[2] = 0;
                for (unsigned int index = 0; index < sizeof(info.DisplayName) / sizeof(info.DisplayName[0]); ++index) {
                    info.DisplayName[index] = L'\0';
                }
                std::list< ::Reputation::Relation*> local;
                info.VibeHandle = (int)typed->Target;
                info.Affiliation = typed->Affiliation;
                std::memcpy(&info.Attitude, &typed->Attitude, sizeof(info.Attitude));
                info.NameA.Unflatten(typed->NameA.Data, typed->NameA.Size);
                info.NameB.Unflatten(typed->NameB.Data, typed->NameB.Size);
                if (typed->DisplayName != nullptr) {
                    std::wcscpy(info.DisplayName, typed->DisplayName);
                } else {
                    info.DisplayName[0] = L'\0';
                }
                RPCServerRelationListAppendCopy(local, typed->Relations);
                info.RelationCount = (unsigned char)local.size();
                if (local.size() > 0) {
                    info.Relations = RPCServerRelationArrayFromList(local);
                } else {
                    info.Relations = nullptr;
                }
                client->SendServerSetReputation(1, info);
                if (info.RelationCount > 0) {
                    ::operator delete(info.Relations);
                }
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_ADJUSTATTITUDE):
            {
                // The float moves through x87.
                const CServerAdjustAttitudePacket* typed =
                    static_cast<const CServerAdjustAttitudePacket*>(packet);
                PayloadServerAdjustAttitude local;
                local.VibeHandle = typed->VibeHandle;
                local.Attitude = typed->Attitude;
                client->SendServerAdjustAttitude(1, local);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETGROUPFEELINGS):
            {
                // The name's strncpy is bounded by the wire size, not by the 16-byte field; the
                // decoder admits at most 16 bytes. The relations are deep-copied and flattened as
                // for FLPACKET_SERVER_SETREPUTATION. The original never frees the array after the
                // call; here it is freed, as the game copies the relations
                // (IClientImpl::SendServerSetGroupFeelings). The original leaves Relations
                // uninitialised for an empty list and the pad bytes always; here they start at
                // null and zero.
                const CServerSetGroupFeelingsPacket* typed =
                    static_cast<const CServerSetGroupFeelingsPacket*>(packet);
                ServerSetGroupFeelingsInfo info;
                std::list< ::Reputation::Relation*> local;
                std::memset(info.Name, 0, sizeof(info.Name)); // bytes past the copy: retail garbage
                std::strncpy(info.Name, typed->Name, typed->NameSize);
                RPCServerRelationListAppendCopy(local, typed->Relations);
                info.RelationCount = (unsigned char)local.size();
                info.Relations = nullptr;
                info.Pad_0x15[0] = 0;
                info.Pad_0x15[1] = 0;
                info.Pad_0x15[2] = 0;
                if (local.size() > 0) {
                    info.Relations = RPCServerRelationArrayFromList(local);
                }
                client->SendServerSetGroupFeelings(1, info);
                ::operator delete(info.Relations);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_CREATEMINE):
            {
                // The original leaves Pad0e uninitialised; here it starts at zero. Client id 1
                // goes by value.
                const CServerCreateMinePacket* typed =
                    static_cast<const CServerCreateMinePacket*>(packet);
                ServerCreateProjectileInfo info;
                info.ObjID = typed->ObjID;
                info.ArchetypeNickname = typed->ArchetypeNickname;
                info.OwnerID = typed->OwnerID;
                info.SubObjID = typed->SubObjID;
                info.Pad0e = 0;
                std::memcpy(&info.Position, &typed->Position, sizeof(info.Position));
                std::memcpy(&info.Orientation, &typed->Orientation, sizeof(info.Orientation));
                std::memcpy(&info.Velocity, &typed->Velocity, sizeof(info.Velocity));
                std::memcpy(&info.AngularVelocity, &typed->AngularVelocity, sizeof(info.AngularVelocity));
                info.OwnerPlayer = typed->OwnerPlayer;
                client->SendServerCreateMine(1, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_CREATECOUNTER):
            {
                // Pad0e stays unwritten as in the original; the game never reads it. Client id
                // 1 goes by reference.
                const CServerCreateCounterPacket* typed =
                    static_cast<const CServerCreateCounterPacket*>(packet);
                ServerCreateProjectileInfo info;
                info.ObjID = typed->ObjID;
                info.ArchetypeNickname = typed->ArchetypeNickname;
                info.OwnerID = typed->OwnerID;
                info.SubObjID = typed->SubObjID;
                std::memcpy(&info.Position, &typed->Position, sizeof(info.Position));
                std::memcpy(&info.Orientation, &typed->Orientation, sizeof(info.Orientation));
                std::memcpy(&info.Velocity, &typed->Velocity, sizeof(info.Velocity));
                std::memcpy(&info.AngularVelocity, &typed->AngularVelocity, sizeof(info.AngularVelocity));
                info.OwnerPlayer = typed->OwnerPlayer;
                unsigned int one = 1;
                client->SendServerCreateCounter(one, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETADDITEM):
            {
                // Setters in the original order. The mission byte is copied into
                // EquipDesc::Mission as is, without a bool test.
                const CServerSetAddItemPacket* typed =
                    static_cast<const CServerSetAddItemPacket*>(packet);
                EquipDesc desc;
                desc.SetArchID(typed->ArchID);
                desc.SetID((unsigned short)typed->ID);
                desc.SetCount(typed->Count);
                desc.SetStatus(typed->Health);
                desc.SetEquipped(typed->Equipped);
                std::memcpy(&desc.Mission, &typed->Mission, sizeof(desc.Mission));
                if (typed->HardpointSize != 0) {
                    CacheString interned;
                    interned.Value = StringAlloc(typed->Hardpoint, false);
                    desc.SetHardpoint(interned);
                } else {
                    desc.MakeInternal();
                }
                client->SendServerSetAddItem(1, (int)typed->AddResult, desc);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETREMOVEITEM):
            {
                const CServerSetRemoveItemPacket* typed =
                    static_cast<const CServerSetRemoveItemPacket*>(packet);
                client->SendServerSetRemoveItem(1, (int)typed->Field_0x08,
                    (unsigned short)typed->Field_0x00, (int)typed->Field_0x04);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETCASH):
            {
                // The client id goes BY REFERENCE.
                unsigned int one = 1;
                client->SendServerSetCash(one,
                    (int)static_cast<const CServerSetCashPacket*>(packet)->Value);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_EXPLODEASTEROIDMINE):
            {
                const CServerExplodeAsteroidMinePacket* typed =
                    static_cast<const CServerExplodeAsteroidMinePacket*>(packet);
                MineExplosion info;
                info.MineID = typed->MineID;
                std::memcpy(&info.Offset.x, &typed->Position.x, sizeof(info.Offset.x));
                std::memcpy(&info.Offset.y, &typed->Position.y, sizeof(info.Offset.y));
                std::memcpy(&info.Offset.z, &typed->Position.z, sizeof(info.Offset.z));
                client->SendServerExplodeAsteroidMine(1, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_REQUESTSPACESCRIPT):
            {
                // The rest of the name buffer stays unwritten as in the original. On this
                // receiver the packet's Name is always null (the decoder skips a request's name),
                // and the original would hand the uninitialised buffer to the space-script
                // camera; here the name starts empty, which the camera loads as a missing script.
                const CServerRequestSpaceScriptPacket* typed =
                    static_cast<const CServerRequestSpaceScriptPacket*>(packet);
                ServerRequestSpaceScriptInfo info;
                info.ObjectID = typed->ObjectID;
                info.PosXBits = typed->Position[0];
                info.PosYBits = typed->Position[1];
                info.PosZBits = typed->Position[2];
                info.CameraMode = (typed->Mode == 0) ? REQUEST_SPACE_SCRIPT_CAMERA_IDENTITY : REQUEST_SPACE_SCRIPT_CAMERA_KEEP_TRANSFORM;
                info.Name[0] = '\0';
                if (typed->Name != nullptr) {
                    unsigned int i = 0;
                    do {
                        info.Name[i] = typed->Name[i];
                    } while (typed->Name[i++] != '\0');
                }
                client->SendServerRequestSpaceScript(1, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE):
            {
                // The original leaves the pad bytes uninitialised; here they start at zero.
                // Client id 1 goes by reference.
                const CServerSetMissionObjectiveStatePacket* typed =
                    static_cast<const CServerSetMissionObjectiveStatePacket*>(packet);
                ServerMissionObjectiveStateInfo info;
                info.MissionID = typed->MissionID;
                info.ObjectiveIndex = (unsigned char)typed->ObjectiveIndex;
                info.Pad_0x05[0] = 0;
                info.Pad_0x05[1] = 0;
                info.Pad_0x05[2] = 0;
                info.State = typed->State;
                unsigned int one = 1;
                client->SendServerSetMissionObjectiveState(one, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE):
            {
                // Client id 1 goes by reference. The original leaves ObjectiveType and the pad
                // bytes uninitialised; here they start at zero.
                const CServerReplaceMissionObjectivePacket* typed =
                    static_cast<const CServerReplaceMissionObjectivePacket*>(packet);
                // FmtStr::Unflatten ignores the block size; a packet whose block does not hold
                // the FmtStr it starts is dropped here (the original reads on past it).
                if (!RPCFlatFmtStrFits(typed->TextData, typed->TextSize))
                    break;
                ServerReplaceMissionObjectiveInfo info;
                info.MissionID = typed->MissionID;
                info.ObjectiveType = 0;
                info.ObjectiveIndex = (unsigned char)typed->ObjectiveIndex;
                info.Pad_0x21[0] = 0;
                info.Pad_0x21[1] = 0;
                info.Pad_0x21[2] = 0;
                info.Text.Unflatten(typed->TextData, typed->TextSize);
                unsigned int one = 1;
                client->SendServerReplaceMissionObjective(one, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETMISSIONOBJECTIVES):
            {
                // The packet's i-th record is used with no null test. The original leaves
                // Entries uninitialised when Count is 0; here it is null.
                const CServerSetMissionObjectivesPacket* typed =
                    static_cast<const CServerSetMissionObjectivesPacket*>(packet);
                // FmtStr::Unflatten ignores the block size; a packet whose blocks do not hold
                // the FmtStrs they start is dropped here (the original reads on past them).
                if (!RPCFlatFmtStrFits(typed->Title.Data, typed->Title.Size) ||
                    !RPCFlatFmtStrFits(typed->Description.Data, typed->Description.Size))
                    break;
                bool textsFit = true;
                for (std::list<RPCServerMissionObjectiveRecord*>::const_iterator it =
                         typed->Objectives.begin(); it != typed->Objectives.end(); ++it) {
                    if (*it != nullptr && !RPCFlatFmtStrFits((*it)->Data, (*it)->Size))
                        textsFit = false;
                }
                if (!textsFit)
                    break;
                ServerSetMissionObjectivesInfo info;
                info.MissionID = typed->MissionID;
                info.Entries = nullptr;
                info.Title.Unflatten(typed->Title.Data, typed->Title.Size);
                info.Description.Unflatten(typed->Description.Data, typed->Description.Size);
                info.MissionType = (unsigned char)typed->MissionType;
                info.Pad_0x3d[0] = 0;
                info.Pad_0x3d[1] = 0;
                info.Pad_0x3d[2] = 0;
                info.Count = typed->Count;
                if (info.Count != 0) {
                    info.Entries = new (std::nothrow) ServerMissionObjectiveEntry[info.Count];
                    for (unsigned int index = 0; index < info.Count; ++index) {
                        const RPCServerMissionObjectiveRecord* record = typed->ObjectiveAt(index);
                        info.Entries[index].State = record->State;
                        info.Entries[index].Text.Unflatten(record->Data, record->Size);
                    }
                }
                unsigned int one = 1;
                client->SendServerSetMissionObjectives(one, info);
                if (info.Count != 0 && info.Entries != nullptr) {
                    delete[] info.Entries;
                }
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_CREATEGUIDED):
            {
                // Pad26 and Pad36 stay unwritten as in the original; the game never reads them.
                // The packet's OwnerPlayer never crosses the wire (the decoder zeroes it), so it
                // is always 0, as in the original.
                const CServerCreateGuidedPacket* typed =
                    static_cast<const CServerCreateGuidedPacket*>(packet);
                ServerCreateGuidedInfo info;
                info.ObjID = typed->ObjID;
                std::memcpy(&info.Position, &typed->Position, sizeof(info.Position));
                std::memcpy(&info.Orientation, &typed->Orientation, sizeof(info.Orientation));
                info.TargetID = typed->TargetID;
                info.TargetSubObjID = typed->TargetSubObjID;
                info.ArchetypeNickname = typed->ArchetypeNickname;
                info.OwnerPlayer = typed->OwnerPlayer;
                info.OwnerID = typed->OwnerID;
                info.SubObjID = typed->SubObjID;
                unsigned int one = 1; // passed by reference
                client->SendServerCreateGuided(one, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_ITEMTRACTORED):
            {
                const CServerItemTractoredPacket* typed =
                    static_cast<const CServerItemTractoredPacket*>(packet);
                PayloadServerItemTractored info;
                info.LootID = typed->LootID;
                info.ShipID = typed->ShipID;
                info.TractorEquipID = typed->TractorEquipID;
                info.UnitsTaken = typed->UnitsTaken;
                client->SendServerItemTractored(1, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SCANNOTIFY):
            {
                const CServerScanNotifyPacket* typed = static_cast<const CServerScanNotifyPacket*>(packet);
                client->SendServerScanNotify(1, typed->Field_0x00, typed->Field_0x04);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_REPAIROBJECT):
            {
                // The original leaves Pad_0x06 uninitialised; here it starts at zero.
                const CServerRepairObjectPacket* typed =
                    static_cast<const CServerRepairObjectPacket*>(packet);
                ServerRepairObjectInfo info;
                info.ObjectID = typed->ObjectID;
                info.EquipID = (unsigned short)typed->EquipID;
                info.Pad_0x06 = 0;
                info.Points = (unsigned int)typed->Points;
                client->SendServerRepairObject(1, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE):
            {
                // Client id 1 goes by reference.
                const CServerRemoteObjectCargoUpdatePacket* typed =
                    static_cast<const CServerRemoteObjectCargoUpdatePacket*>(packet);
                EquipDescVector vector;
                RPCServerEquipHandle handle;
                typed->ExtractEquipment(&handle);
                RPCServerEquipVectorFromHandle(&handle, &vector);
                unsigned int one = 1;
                client->SendServerRemoteObjectCargoUpdate(one, typed->ObjectID, vector, typed->Flag);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETNUMKILLS):
            {
                unsigned int one = 1; // passed by reference
                client->SendServerSetNumKills(one,
                    (int)static_cast<const CServerSetNumKillsPacket*>(packet)->Value);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETMISSIONSUCCESSES):
            {
                unsigned int one = 1; // passed by reference
                client->SendServerSetMissionSuccesses(one,
                    (int)static_cast<const CServerSetMissionSuccessesPacket*>(packet)->Value);
                break;
            }
            // ===== end SERVER 0x20..0x3f =====
            // ===== SERVER 0x40..0x5b =====
            // Where the original passes the client id by reference, `one` is a local written
            // right before the call.
            case FLPacketOpcode(FLPACKET_SERVER_SETMISSIONFAILURES):
            {
                unsigned int one = 1;
                client->SendServerSetMissionFailures(one,
                    (int)static_cast<CServerSetMissionFailuresPacket*>(packet)->Value);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_BURNFUSE):
            {
                const CServerBurnFusePacket* typed = static_cast<CServerBurnFusePacket*>(packet);
                ServerBurnFuseInfo info = {};
                info.SourceID = typed->SourceID;
                info.ObjectID = typed->ObjectID;
                info.FuseID = typed->FuseID;
                info.SubObjID = typed->SubObjID;
                std::memcpy(&info.AtT, &typed->AtT, sizeof(info.AtT));
                std::memcpy(&info.Lifetime, &typed->Lifetime, sizeof(info.Lifetime));
                info.Lit = typed->Lit;
                unsigned int one = 1;
                client->SendServerBurnFuse(one, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_CREATESOLAR):
            {
                // A function-local static CSolarCreateInfo filled by RPCServerCreateObjectRead.
                // Outside single player the vibe is created, named, affiliated and given its
                // attitude. Clear() empties the static after the send.
                CServerCreateSolarPacket* typed = static_cast<CServerCreateSolarPacket*>(packet);
                // FmtStr::Unflatten ignores the block size; a packet whose name block does not
                // hold the FmtStr it starts is dropped here (the original reads on past it).
                if (!SinglePlayer() && (!RPCFlatFmtStrFits(typed->NameA, typed->NameASize) ||
                                        !RPCFlatFmtStrFits(typed->NameB, typed->NameBSize)))
                    break;
                static CSolarCreateInfo createSolarInfo;
                RPCServerCreateObjectRead(&typed->Object, &createSolarInfo);
                createSolarInfo.Destructible = typed->Destructible;
                createSolarInfo.MarkedBy = typed->MarkedBy;
                if (!SinglePlayer()) {
                    FmtStr nameA;
                    FmtStr nameB;
                    nameA.Unflatten(typed->NameA, typed->NameASize);
                    nameB.Unflatten(typed->NameB, typed->NameBSize);
                    Reputation::Vibe::EnsureExists(typed->Object.VibeGroupID);
                    Reputation::Vibe::SetName(typed->Object.VibeGroupID, nameA, nameB, nullptr);
                    Reputation::Vibe::SetAffiliation(typed->Object.VibeGroupID, typed->Affiliation, false);
                    Reputation::Vibe::SetAttitudeTowardsPlayer(typed->Object.VibeGroupID, typed->Attitude);
                }
                client->SendServerCreateSolar(1, createSolarInfo);
                createSolarInfo.Clear();
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SET_STORY_CUE):
            {
                unsigned int cueID = static_cast<CServerSetStoryCuePacket*>(packet)->Value;
                unsigned int one = 1;
                client->SendServerSetStoryCue(one, cueID);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_REQUEST_RETURNED):
            {
                const CServerRequestReturnedPacket* typed =
                    static_cast<CServerRequestReturnedPacket*>(packet);
                unsigned int one = 1;
                client->SendServerRequestReturned(one, typed->ObjectID,
                    (int)typed->RequestType,
                    (int)(signed char)typed->Response,
                    (int)(signed char)typed->DockPort);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SET_MISSION_MESSAGE):
            {
                CServerSetMissionMessagePacket* typed = static_cast<CServerSetMissionMessagePacket*>(packet);
                // FmtStr::Unflatten ignores the block size; a packet whose block does not hold
                // the FmtStr it starts is dropped here (the original reads on past it).
                if (!RPCFlatFmtStrFits(typed->TextData, typed->TextSize))
                    break;
                SetMissionMessageInfo info;
                info.Text.Unflatten(typed->TextData, typed->TextSize);
                info.Type = typed->Type;
                unsigned int one = 1;
                client->SendServerSetMissionMessage(one, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_MARKOBJ):
            {
                const CServerMarkObjPacket* typed = static_cast<CServerMarkObjPacket*>(packet);
                unsigned int one = 1;
                client->SendServerMarkObj(one, typed->ObjectID, (int)typed->MarkType);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_CFGINTERFACENOTIFICATION):
            {
                const CServerCfgInterfaceNotificationPacket* typed =
                    static_cast<CServerCfgInterfaceNotificationPacket*>(packet);
                PayloadServerCfgInterfaceNotification info = {};
                info.NotifType = typed->NotifType;
                info.Param = typed->Param;
                info.Enable = (unsigned char)(typed->Enable != 0 ? 1 : 0);
                unsigned int one = 1;
                client->SendServerCfgInterfaceNotification(one, info);
                break;
            }
                        case FLPacketOpcode(FLPACKET_SERVER_SETCOLLISIONGROUPS):
            {
                // The packet's own list goes to the game, without a copy.
                CServerSetCollisionGroupsPacket* typed =
                    static_cast<CServerSetCollisionGroupsPacket*>(packet);
                client->SendServerSetCollisionGroups(1, typed->Groups);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETHULLSTATUS):
            {
                // Bit copy, not an x87 load: retail pushes the packet's dword unchanged.
                float hullStatus;
                std::memcpy(&hullStatus, &static_cast<CSetHullStatusPacket*>(packet)->Value, sizeof(hullStatus));
                client->SendServerSetHullStatus(1, hullStatus);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETGUIDEDTARGET):
            {
                const CServerSetGuidedTargetPacket* typed =
                    static_cast<CServerSetGuidedTargetPacket*>(packet);
                client->SendServerSetGuidedTarget(1, typed->GuidedID, typed->TargetID,
                    typed->TargetSubObjID);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SET_CAMERA):
            {
                // The quaternion goes through x87; the other floats are bit copies.
                const CServerSetCameraPacket* typed = static_cast<CServerSetCameraPacket*>(packet);
                PayloadServerSetCamera info;
                std::memcpy(&info.Position.x, &typed->Position.x, sizeof(info.Position.x));
                std::memcpy(&info.Position.y, &typed->Position.y, sizeof(info.Position.y));
                std::memcpy(&info.Position.z, &typed->Position.z, sizeof(info.Position.z));
                info.Orient.w = typed->Orientation.w;
                info.Orient.x = typed->Orientation.x;
                info.Orient.y = typed->Orientation.y;
                info.Orient.z = typed->Orientation.z;
                std::memcpy(&info.Fov, &typed->Fov, sizeof(info.Fov));
                std::memcpy(&info.Aspect, &typed->Aspect, sizeof(info.Aspect));
                unsigned int one = 1;
                client->SendServerSetCamera(one, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_REVERT_CAMERA):
            {
                unsigned int one = 1;
                client->SendServerRevertCamera(one);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_LOADHINT):
            {
                // Only LOAD_HINT_KIND_COSTUME builds a hint, a CRPCLocalCostumeHint, then
                // UnSerialize with no null test. The original passes a null hint for any other
                // Kind, which the game reads through, and lets UnSerialize copy any Size into the
                // Costume. Here those packets are dropped, as is a costume that names more than
                // its RPC_COSTUME_ACCESSORY_SLOTS accessory slots.
                CServerLoadHintPacket* typed = static_cast<CServerLoadHintPacket*>(packet);
                if (typed->Kind != LOAD_HINT_KIND_COSTUME || typed->Size > sizeof(Costume))
                    break;
                CCostumeHint* hint = new (std::nothrow) CRPCLocalCostumeHint;
                hint->UnSerialize(typed->Data, typed->Size);
                if (hint->GetCost().AccessoryCount > RPC_COSTUME_ACCESSORY_SLOTS) {
                    delete hint;
                    break;
                }
                unsigned int one = 1;
                client->SendServerLoadHint(one, hint);
                delete hint;
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETDIRECTIVE):
            {
                // The original fills the local with defaults and then overwrites all of it with
                // the packet's Directive, padding included; the defaults are never seen, so they
                // are not set here.
                CServerSetDirectivePacket* typed = static_cast<CServerSetDirectivePacket*>(packet);
                PayloadServerSetDirective info;
                std::memcpy(&info, &typed->Directive, sizeof(info));
                unsigned int one = 1;
                client->SendServerSetDirective(one, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SENDCOMM):
            {
                // The costume goes through a local copy; the count is sign-extended; the float
                // goes through x87; receiverIsOwnShip is false.
                CServerSendCommPacket* typed = static_cast<CServerSendCommPacket*>(packet);
                Costume local;
                std::memcpy(&local, &typed->Body, sizeof(Costume));
                float duration;
                duration = typed->Duration;
                client->SendServerSendComm(1, typed->SenderID, typed->ReceiverID, typed->VoiceID,
                    local, typed->CaptionIDs, typed->TextIDs,
                    (int)typed->TextCount, typed->PermutationIDs, duration, false);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_USE_ITEM):
            {
                const CServerUseItemPacket* typed = static_cast<CServerUseItemPacket*>(packet);
                PayloadServerUseItem info;
                info.ObjectID = typed->ObjectID;
                info.EquipID = typed->EquipID;
                info.Count = typed->Count;
                client->SendServerUseItem(1, info);
                break;
            }
                        case FLPacketOpcode(FLPACKET_SERVER_PLAYERLIST):
            {
                // Any other Kind does nothing.
                const CServerPlayerListPacket* typed =
                    static_cast<CServerPlayerListPacket*>(packet);
                if (typed->Kind == PLAYER_LIST_KIND_CLEAR) {
                    client->SendServerPlayerListClear(1);
                    break;
                }
                if (typed->Kind == PLAYER_LIST_KIND_ENTRY) {
                    // The original passes the name even when the wire carried none (count 0,
                    // Name null), and the game runs wcslen on it. Here such an entry is skipped.
                    if (typed->Name != nullptr) {
                        client->SendServerPlayerListAdd(1, typed->Name, typed->PlayerID,
                            typed->AlreadyPresent != 0);
                    }
                    break;
                }
                if (typed->Kind == PLAYER_LIST_KIND_DROP) {
                    client->SendServerPlayerListRemove(1, typed->PlayerID);
                    break;
                }
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_FORMATION_UPDATE):
            {
                // The offset goes through x87.
                const CServerFormationUpdatePacket* typed =
                    static_cast<CServerFormationUpdatePacket*>(packet);
                Vector local;
                local.x = typed->Offset.x;
                local.y = typed->Offset.y;
                local.z = typed->Offset.z;
                client->SendServerFormationUpdate(1, typed->LeaderID, local);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_MISCOBJUPDATE):
            {
                // Flags is re-read from the packet for every test except the
                // MISC_OBJ_UPDATE_FLAG_GROUP_ID / MISC_OBJ_UPDATE_FLAG_PLAYER_ID pair, which tests
                // one snapshot. The text and the vector go by address into the packet.
                CServerMiscObjUpdatePacket* typed = static_cast<CServerMiscObjUpdatePacket*>(packet);
                if ((typed->Flags & MISC_OBJ_UPDATE_FLAG_AFFILIATION) != 0) {
                    client->SendServerMiscObjUpdateAffiliation(1, typed->ObjectID, typed->Affiliation);
                }
                const unsigned short snapshot = typed->Flags;
                if ((snapshot & MISC_OBJ_UPDATE_FLAG_GROUP_ID) != 0) {
                    if ((snapshot & MISC_OBJ_UPDATE_FLAG_PLAYER_ID) != 0) {
                        client->SendServerMiscObjUpdatePlayerGroup(1, typed->PlayerID, typed->GroupID);
                    } else {
                        client->SendServerMiscObjUpdateObjectGroup(1, typed->ObjectID, typed->GroupID);
                    }
                }
                if ((typed->Flags & MISC_OBJ_UPDATE_FLAG_MISSION) != 0) {
                    client->SendServerMiscObjUpdateMission(1, typed->MissionID, typed->MissionSetBy);
                }
                if ((typed->Flags & MISC_OBJ_UPDATE_FLAG_TEXT) != 0) {
                    client->SendServerMiscObjUpdateMotd(1, typed->Text);
                }
                if ((typed->Flags & MISC_OBJ_UPDATE_FLAG_RANK) != 0) {
                    client->SendServerMiscObjUpdateRank(1, typed->PlayerID, (int)typed->Rank);
                }
                if ((typed->Flags & MISC_OBJ_UPDATE_FLAG_SYSTEM_ID) != 0) {
                    client->SendServerMiscObjUpdateSystem(1, typed->PlayerID, typed->SystemID);
                }
                if ((typed->Flags & MISC_OBJ_UPDATE_FLAG_IDS) != 0) {
                    client->SendServerMiscObjUpdateFormation(1, typed->IDs);
                }
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_OBJECTCARGOUPDATE):
            {
                const CServerObjectCargoUpdatePacket* typed =
                    static_cast<CServerObjectCargoUpdatePacket*>(packet);
                EquipDesc desc;
                desc.SetID(typed->EquipID);
                desc.SetArchID(typed->ArchID);
                desc.SetCount((int)typed->Count);
                desc.SetStatus(typed->Status);
                desc.MakeInternal();
                desc.SetEquipped(0);
                desc.Mission = (typed->Mission != 0);
                unsigned int one = 1;
                client->SendServerObjectCargoUpdate(one, typed->ObjectID, desc);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SENDNNMESSAGE):
            {
                client->SendServerSendNNMessage(1, static_cast<CServerSendNNMessagePacket*>(packet)->Value);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SET_MUSIC):
            {
                const CServerSetMusicPacket* typed = static_cast<CServerSetMusicPacket*>(packet);
                // Bit copy, not an x87 load: retail pushes the packet's dword unchanged.
                float fade;
                std::memcpy(&fade, &typed->Fade, sizeof(fade));
                // The wire byte as the bool: the callee keeps one byte, so only values above 1
                // would differ.
                client->SendServerSetMusic(1, typed->SpaceMusic, typed->DangerMusic, typed->BattleMusic,
                    typed->OverrideMusic, typed->NoLoop != 0, fade);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_CANCEL_MUSIC):
            {
                client->SendServerCancelMusic(1);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_PLAY_SOUND_EFFECT):
            {
                client->SendServerPlaySoundEffect(1, static_cast<CServerPlaySoundEffectPacket*>(packet)->Value);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY):
            {
                client->SendServerGFMissionVendorWhyEmpty(1, (unsigned int)(
                    static_cast<CServerGFMissionVendorWhyEmptyPacket*>(packet)->Value));
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_MISSIONSAVEA):
            {
                client->SendServerMissionSaveA(1, static_cast<CServerMissionSaveAPacket*>(packet)->Value);
                break;
            }
            // ===== end SERVER 0x40..0x5b =====
            // Any other opcode only has its packet released, by the caller
            // (IServerImpl::HandlePacket).
            default:
                break;
        }

}

void RPCHandleIncomingPacket(unsigned int clientID, CDAPacket* packet)
{
    IClient* client = g_GameClient;

    unsigned int channel = packet->GetChannel();
    unsigned int opcode = packet->GetOpcode();

    if (channel == PACKET_CHANNEL_COMMON)
    {
        // COMMON payloads are reconstructed into real owning argument objects.
        switch (opcode)
        {
            case FLPacketOpcode(FLPACKET_COMMON_UPDATEOBJECT):
            {
                const CUpdateObjectPacket* wire = static_cast<const CUpdateObjectPacket*>(packet);
                CommonUpdateObjectInfo info;
                info.ObjectID = wire->ObjectID;
                info.Orientation = wire->Orientation;
                info.Position = wire->Position;
                // Both floats go through x87, as in the original.
                info.Timestamp = wire->UpdateTime;
                info.Throttle = wire->Throttle;
                info.State = wire->State;
                client->SendCommonUpdateObject(1, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_FIREWEAPON):
            {
                const CFireWeaponPacket* wire = static_cast<const CFireWeaponPacket*>(packet);
                FireWeaponInfo info;
                wire->GetInfo(info);
                client->SendCommonFireWeapon(1, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_SETTARGET):
            {
                const CSetTargetPacket* wire = static_cast<const CSetTargetPacket*>(packet);
                SetTargetInfo info;
                wire->GetInfo(info);
                client->SendCommonSetTarget(1, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_CHATMSG):
            {
                const CChatMsgPacket* wire = static_cast<const CChatMsgPacket*>(packet);
                g_GameChatClient->SendCommonChatMsg(ChatID(1), ChatID(wire->SenderID), wire->DataSize,
                    wire->Data);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_ACTIVATEEQUIP):
            {
                const CActivateEquipPacket* wire = static_cast<const CActivateEquipPacket*>(packet);
                ActivateEquipInfo info;
                wire->GetInfo(info);
                client->SendCommonActivateEquip(1, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_ACTIVATECRUISE):
            {
                const CActivateCruisePacket* wire = static_cast<const CActivateCruisePacket*>(packet);
                ActivateCruiseInfo info;
                wire->GetInfo(info);
                client->SendCommonActivateCruise(1, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_GOTRADELANE):
            {
                const CGoTradeLanePacket* wire = static_cast<const CGoTradeLanePacket*>(packet);
                GoTradelaneInfo info;
                wire->GetInfo(info);
                client->SendCommonGoTradeLane(1, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_STOPTRADELANE):
            {
                const CStopTradeLanePacket* wire = static_cast<const CStopTradeLanePacket*>(packet);
                client->SendCommonStopTradeLane(1, wire->ShipID, wire->TradeLaneRing1, wire->TradeLaneRing2);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_SET_WEAPON_GROUP):
            {
                const CSetWeaponGroupPacket* wire = static_cast<const CSetWeaponGroupPacket*>(packet);
                client->SendCommonSetWeaponGroup(1, wire->Data, wire->DataSize);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_PLAYER_TRADE):
            {
                const CPlayerTradePacket* wire = static_cast<const CPlayerTradePacket*>(packet);
                switch (wire->Action)
                {
                    case PLAYER_TRADE_INITIATE_TRADE:
                        client->SendCommonPlayerTradeInitiateTrade(1, wire->TargetPlayer);
                        break;
                    case PLAYER_TRADE_TERMINATE_TRADE:
                        client->SendCommonPlayerTradeTerminateTrade(1, wire->Reason);
                        break;
                    case PLAYER_TRADE_SET_TRADE_MONEY:
                        client->SendCommonPlayerTradeSetTradeMoney(1, wire->TargetPlayer,
                            (unsigned long)wire->Money);
                        break;
                    case PLAYER_TRADE_ADD_TRADE_EQUIP:
                    {
                        EquipDesc equip;
                        equip.SetArchID(wire->EquipArchID);
                        equip.SetCount(wire->EquipCount);
                        equip.SetStatus(wire->EquipHealth);
                        equip.SetID(wire->EquipID);
                        client->SendCommonPlayerTradeAddTradeEquip(1, wire->TargetPlayer, equip);
                        break;
                    }
                    case PLAYER_TRADE_DEL_TRADE_EQUIP:
                    {
                        EquipDesc equip;
                        equip.SetArchID(wire->EquipArchID);
                        equip.SetCount(wire->EquipCount);
                        equip.SetID(wire->EquipID);
                        client->SendCommonPlayerTradeDelTradeEquip(1, wire->TargetPlayer, equip);
                        break;
                    }
                    case PLAYER_TRADE_REQUEST_TRADE:
                        client->SendCommonPlayerTradeRequestTrade(1, wire->TargetPlayer);
                        break;
                    case PLAYER_TRADE_ACCEPT_TRADE:
                        // The wire byte as the bool: the callee keeps one byte, so only values
                        // above 1 would differ.
                        client->SendCommonPlayerTradeAcceptTrade(1, wire->TargetPlayer, wire->Accepted != 0);
                        break;
                    case PLAYER_TRADE_STOP_TRADE_REQUEST:
                        client->SendCommonPlayerTradeStopTradeRequest(1, wire->TargetPlayer);
                        break;
                }
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_SET_VISITED_STATE):
            {
                const CSetVisitedStatePacket* wire = static_cast<const CSetVisitedStatePacket*>(packet);
                client->SendCommonSetVisitedState(1, wire->Data, wire->DataSize);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_JETTISONCARGO):
            {
                const CJettisonCargoPacket* wire = static_cast<const CJettisonCargoPacket*>(packet);
                JettisonCargoInfo info;
                wire->GetInfo(info);
                client->SendCommonJettisonCargo(1, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_ACTIVATETHRUSTERS):
            {
                const CActivateThrustersPacket* wire = static_cast<const CActivateThrustersPacket*>(packet);
                ActivateThrustersInfo info;
                wire->GetInfo(info);
                client->SendCommonActivateThrusters(1, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_REQUEST_BEST_PATH):
            {
                const CRequestBestPathPacket* wire = static_cast<const CRequestBestPathPacket*>(packet);
                client->SendCommonRequestBestPath(1, wire->Data, wire->DataSize);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_REQUEST_GROUP_POSITIONS):
            {
                const CRequestGroupPositionsPacket* wire = static_cast<const CRequestGroupPositionsPacket*>(packet);
                client->SendCommonRequestGroupPositions(1, wire->Data, wire->DataSize);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_REQUEST_PLAYER_STATS):
            {
                const CRequestPlayerStatsPacket* wire = static_cast<const CRequestPlayerStatsPacket*>(packet);
                client->SendCommonRequestPlayerStats(1, wire->Data, wire->DataSize);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_SET_MISSION_LOG):
            {
                const CSetMissionLogPacket* wire = static_cast<const CSetMissionLogPacket*>(packet);
                client->SendCommonSetMissionLog(1, wire->Data, wire->DataSize);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_REQUEST_RANK_LEVEL):
            {
                const CRequestRankLevelPacket* wire = static_cast<const CRequestRankLevelPacket*>(packet);
                client->SendCommonRequestRankLevel(1, wire->Data, wire->DataSize);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_POP_UP_DIALOG):
            {
                const CPopUpDialogPacket* wire = static_cast<const CPopUpDialogPacket*>(packet);
                // FmtStr::Unflatten ignores the block size; a packet whose block does not hold
                // the FmtStr it starts is dropped here (the original reads on past it).
                if (!RPCFlatFmtStrFits(wire->TitleData, wire->TitleSize) ||
                    !RPCFlatFmtStrFits(wire->TextData, wire->TextSize))
                    break;
                FmtStr title;
                FmtStr text;
                title.Unflatten(wire->TitleData, wire->TitleSize);
                text.Unflatten(wire->TextData, wire->TextSize);
                client->SendCommonPopUpDialog(1, title, text, wire->Buttons);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_SET_INTERFACE_STATE):
            {
                const CSetInterfaceStatePacket* wire = static_cast<const CSetInterfaceStatePacket*>(packet);
                client->SendCommonSetInterfaceState(1, wire->Data, wire->DataSize);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_TRACTOROBJECTS):
            {
                const CTractorObjectsPacket* wire = static_cast<const CTractorObjectsPacket*>(packet);
                TractorObjectsInfo info;
                wire->GetInfo(info);
                client->SendCommonTractorObjects(1, info);
                break;
            }
        }
    }

    if (channel == PACKET_CHANNEL_SERVER)
    {
        RPCHandleServerPacket(clientID, packet, client);
    }
}

} // namespace

// Retail: 0x06bd1260
void IServerImpl::HandlePacket(CDAPacket* packet) {
    RPCHandleIncomingPacket(1, packet);
    packet->Release();
}
