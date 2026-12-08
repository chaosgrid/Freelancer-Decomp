// RemoteServer's receive side: IServerImpl::HandlePacket and its two parts, the receivers of the
// common packets (RPCHandleIncomingPacket) and of the server packets (RPCHandleServerPacket).
// Each receiver rebuilds the arguments of the call from the packet and calls the matching IClient
// method in the game.
//
// Retail: RemoteServer.dll (IServerImpl::HandlePacket 06bd1260, one function for both channels).

#define RPCLOCAL_EXPORTS
#include <windows.h>
#include "RPC/IServerImpl.h"
#include "Server/Pub.h"
#include "RPC/IClient.h"
#include "Server/CreateInfo.h"   // CShipCreateInfo / CSolarCreateInfo / loot / guided
#include "Server/CharacterSet.h" // CharacterSet::CharacterInfo (0x03)
#include "Common/CmnMisc.h"
#include "Common/Archetype.h"
#include "RPC/Packet.h"
#include "RPC/IClientArgs.h"
#include "RPC/IClientArgs.h" // MineExplosion (0x31)
#include "Freelancer/IClientImpl.h" // g_Client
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

// ----- 0x03 CHARACTERINFO receiver -----

// Helpers local to this file.
namespace
{
    // RS 06bd4750 (exported; identical to rpclocal 06d84490). The packet is dereferenced
    // untested. The packet's list is deep-copied into a local list; per copy a new(0x2dc) record
    // whose null result skips the conversion but is still appended to the set, and the copy is then
    // freed on the spot while its node keeps the dangling pointer. Retail destroys the set before
    // the local list's nodes; the reverse order here only changes the order of frees. `this` is
    // never read, so case 03 and the exported member share this body.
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

bool IServerImpl::HandleCharacterInfo(CDAPCharacterInfo* packet, IClient* client, unsigned int clientID) {
    return RPCServerHandleCharacterInfo(reinterpret_cast<const CDAPacket*>(packet), client, clientID);
}
// ----- end 0x03 CHARACTERINFO receiver -----

// RS 06bd5030 (exported; identical to rpclocal 06d84c60; no caller inside remoteserver).
// `this` is unused. The DamageList assignment is the packet's 06bdb260.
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
// ----- 0x29 / 0x2b relation array (inline in cases 06bd159c and 06bd1706) -----
// new(list size * 8) with no null test; every non-null relation is copied at a 16-bit index
// and then freed. The list keeps its (now dangling) values; only its nodes are freed later.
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
            case FLPacketOpcode(FLPACKET_SERVER_CONNECTRESPONSE): // RS case 06bd17c8
            {
                // The only SERVER call without a client id.
                client->OnConnect(static_cast<const CConnectResponsePacket*>(packet)->Value);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_LOGINRESPONSE): // RS case 06bd17dc
            {
                // The byte goes through module global 06c138b0.
                static unsigned char gLoginResponseStatic = 0;
                gLoginResponseStatic = static_cast<const CLoginResponsePacket*>(packet)->Value;
                client->SendServerLoginResponse(1, gLoginResponseStatic);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_CHARACTERINFO): // RS case 06bd17fc
            {
                // HandleCharacterInfo(packet, g_GameClient, 1); `this` is unused by the member, so
                // the shared body is called directly.
                RPCServerHandleCharacterInfo(packet, client, 1);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_CREATESHIP): // RS case 06bd20b5
            {
                const CServerCreateShipPacket* typed =
                    static_cast<const CServerCreateShipPacket*>(packet);
                // FmtStr::unflatten (Common 0630e010) ignores the block size; a name block that
                // does not hold the FmtStr it starts is dropped here (retail reads on past it). A
                // block of 0 bytes is read as no name (retail reads the 6-byte header past it).
                if (!SinglePlayer() &&
                    ((typed->NameASize != 0 && !RPCFlatFmtStrFits(typed->NameA, typed->NameASize)) ||
                     (typed->NameBSize != 0 && !RPCFlatFmtStrFits(typed->NameB, typed->NameBSize))))
                    break;
                // .data:06c138f0, built on first use (guard bit 2 of 06c138b8) and destroyed by
                // the atexit 06bd4390.
                static CShipCreateInfo gCreateShipInfo;
                RPCServerCreateObjectRead(&typed->Object, &gCreateShipInfo);
                gCreateShipInfo.UsingTradelane = typed->UsingTradelane;
                gCreateShipInfo.OwnerPlayer = typed->OwnerPlayer;
                gCreateShipInfo.GroupID = (unsigned int)typed->GroupID;
                gCreateShipInfo.GroupNameID = (unsigned int)typed->GroupNameID;
                gCreateShipInfo.ReputationRank = (unsigned int)typed->ReputationRank;
                std::memcpy(&gCreateShipInfo.Throttle, &typed->Throttle, sizeof(gCreateShipInfo.Throttle));
                // Retail moves x by integer move, y and z through the x87 stack (loads z then y,
                // stores y then z).
                std::memcpy(&gCreateShipInfo.AngularVelocity.x, &typed->AngularVelocity.x, sizeof(gCreateShipInfo.AngularVelocity.x));
                gCreateShipInfo.AngularVelocity.y = typed->AngularVelocity.y;
                gCreateShipInfo.AngularVelocity.z = typed->AngularVelocity.z;
                std::memcpy(&gCreateShipInfo.Velocity.x, &typed->Velocity.x, sizeof(gCreateShipInfo.Velocity.x));
                gCreateShipInfo.Velocity.y = typed->Velocity.y;
                gCreateShipInfo.Velocity.z = typed->Velocity.z;
                gCreateShipInfo.MarkedBy = typed->MarkedBy;
                if (!SinglePlayer()) {
                    // The vibe is the PACKET's +0x2c.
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
                // CShipCreateInfo::clear() inlined in retail.
                gCreateShipInfo.Clear();
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_DAMAGEOBJECT): // RS case 06bd1fc4
            {
                // HandleDamageObject's body inlined, client id literal 1.
                const CDAPDamageSpaceObj* typed =
                    static_cast<const CDAPDamageSpaceObj*>(packet);
                DamageList local;
                local = typed->Damage;
                client->SendServerDamageObject(1, typed->ObjectID, local);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_DESTROYOBJECT): // RS case 06bd205a
            {
                // Function-local static (guard bit 1 of 06c138b8). The byte is zero-extended
                // into the dword.
                const CServerDestroyObjectPacket* typed =
                    static_cast<const CServerDestroyObjectPacket*>(packet);
                static ServerDestroyObjectInfo gDestroyObjectStatic;
                gDestroyObjectStatic.ObjectID = typed->ObjectID;
                const unsigned int widened = typed->DestroyType;
                std::memcpy(&gDestroyObjectStatic.DestroyType, &widened, sizeof(widened));
                client->SendServerDestroyObject(1, gDestroyObjectStatic);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_LAUNCH): // RS case 06bd1a41
            {
                // Stack struct, every dword copied by integer moves.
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
            case FLPacketOpcode(FLPACKET_SERVER_CHARSELECTVERIFIED): // RS case 06bd1918
            {
                // Stores +0x00, +0x08, +0x0c only; +0x04 stays unwritten as in retail -- the
                // game reader (005ab380) never reads it.
                // The double moves as two integer dwords.
                const CServerCharSelectVerifiedPacket* typed =
                    static_cast<const CServerCharSelectVerifiedPacket*>(packet);
                ServerCharSelectVerifiedInfo info;
                info.VibeHandle = (int)typed->RepInstance;
                std::memcpy(&info.ServerTime, &typed->Time, sizeof(info.ServerTime));
                client->SendServerCharSelectVerified(1, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_ACTIVATEOBJECT): // RS case 06bd249b
            {
                // Module globals 06c1389c/06c138a0/06c138a4; only the byte of +0x04 is
                // written, its three pad bytes stay zero.
                const CServerActivateObjectPacket* typed =
                    static_cast<const CServerActivateObjectPacket*>(packet);
                static PayloadServerActivateObject gActivateObjectStatic;
                gActivateObjectStatic.ObjectID = typed->ObjectID;
                gActivateObjectStatic.Activate = typed->Activate;
                gActivateObjectStatic.ActivateParam = typed->ActivateParam;
                client->SendServerActivateObject(1, gActivateObjectStatic);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_LAND): // RS case 06bd246c
            {
                const CServerLandPacket* typed = static_cast<const CServerLandPacket*>(packet);
                ServerLandInfo info;
                info.ShipID = typed->Field_0x00;
                info.DockID = typed->Field_0x04;
                info.BaseID = typed->Field_0x08;
                client->SendServerLand(1, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETSTARTROOM): // RS case 06bd1970
            {
                const CServerSetStartRoomPacket* typed =
                    static_cast<const CServerSetStartRoomPacket*>(packet);
                client->SendServerSetStartRoom(1, typed->Field_0x00, typed->Field_0x04);
                break;
            }
            // GF list cases 0x0e..0x1f: every IClient argument is read straight off the
            // packet, client id literal 1; the packet stays owned by the caller (its
            // destructor frees a blob's data).
            case FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST): // RS case 06bd19d6
                client->SendServerGFCompleteNewsBroadcastList(1,
                    static_cast<CServerGFCompleteNewsBroadcastListPacket*>(packet)->Value);
                break;
            case FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETECHARLIST): // RS case 06bd195a
                client->SendServerGFCompleteCharList(1,
                    static_cast<CServerGFCompleteCharListPacket*>(packet)->Value);
                break;
            case FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST): // RS case 06bd19a4
                client->SendServerGFCompleteMissionComputerList(1,
                    static_cast<CServerGFCompleteMissionComputerListPacket*>(packet)->Value);
                break;
            case FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST): // RS case 06bd19ef
                client->SendServerGFCompleteScriptBehaviorList(1,
                    static_cast<CServerGFCompleteScriptBehaviorListPacket*>(packet)->Value);
                break;
            case FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST): // RS case 06bd19bd
                client->SendServerGFCompleteAmbientScriptList(1,
                    static_cast<CServerGFCompleteAmbientScriptListPacket*>(packet)->Value);
                break;
            case FLPacketOpcode(FLPACKET_SERVER_GFDESTROYNEWSBROADCAST): // RS case 06bd29e9
            {
                const CServerGFDestroyNewsBroadcastPacket* typed =
                    static_cast<const CServerGFDestroyNewsBroadcastPacket*>(packet);
                client->SendServerGFDestroyNewsBroadcast(1, typed->Field_0x00, typed->Field_0x04);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFDESTROYCHARACTER): // RS case 06bd198a
            {
                const CServerGFDestroyCharacterPacket* typed =
                    static_cast<const CServerGFDestroyCharacterPacket*>(packet);
                client->SendServerGFDestroyCharacter(1, typed->Field_0x00, typed->Field_0x04);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER): // RS case 06bd2ab0
            {
                const CServerGFDestroyMissionComputerPacket* typed =
                    static_cast<const CServerGFDestroyMissionComputerPacket*>(packet);
                client->SendServerGFDestroyMissionComputer(1, typed->Field_0x00, typed->Field_0x04);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR): // RS case 06bd2a76
            {
                const CServerGFDestroyScriptBehaviorPacket* typed =
                    static_cast<const CServerGFDestroyScriptBehaviorPacket*>(packet);
                client->SendServerGFDestroyScriptBehavior(1, typed->Field_0x00, typed->Field_0x04);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT): // RS case 06bd2a23
            {
                const CServerGFDestroyAmbientScriptPacket* typed =
                    static_cast<const CServerGFDestroyAmbientScriptPacket*>(packet);
                client->SendServerGFDestroyAmbientScript(1, typed->Field_0x00, typed->Field_0x04);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFSCRIPTBEHAVIOR): // RS case 06bd2a59: (1, data +0x24, size +0x20)
            {
                const CServerGFScriptBehaviorPacket* typed =
                    static_cast<const CServerGFScriptBehaviorPacket*>(packet);
                client->SendServerGFScriptBehavior(1, typed->Data, typed->Size);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER): // RS case 06bd2a93: (1, data +0x24, size +0x20)
            {
                const CServerGFUpdateMissionComputerPacket* typed =
                    static_cast<const CServerGFUpdateMissionComputerPacket*>(packet);
                client->SendServerGFUpdateMissionComputer(1, typed->Data, typed->Size);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFUPDATENEWSBROADCAST): // RS case 06bd29cc: (1, data +0x24, size +0x20)
            {
                const CServerGFUpdateNewsBroadcastPacket* typed =
                    static_cast<const CServerGFUpdateNewsBroadcastPacket*>(packet);
                client->SendServerGFUpdateNewsBroadcast(1, typed->Data, typed->Size);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT): // RS case 06bd2a06: (1, data +0x20, size +0x24)
            {
                const CServerGFUpdateAmbientScriptPacket* typed =
                    static_cast<const CServerGFUpdateAmbientScriptPacket*>(packet);
                client->SendServerGFUpdateAmbientScript(1, typed->Data, typed->Size);
                break;
            }
            // ===== SERVER 0x20..0x3f =====
            case FLPacketOpcode(FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE): // RS case 06bd2acd: (1, data +0x24, size +0x20)
            {
                const CServerGFMissionVendorAcceptancePacket* typed =
                    static_cast<const CServerGFMissionVendorAcceptancePacket*>(packet);
                client->SendServerGFMissionVendorAcceptance(1, typed->Data, typed->Size);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SYSTEM_SWITCH_OUT): // RS 06bd2441
            {
                // Retail copies both dwords into a module global (06c137d4 / 06c137d8)
                // and passes its address; a static ServerSystemSwitchOutInfo (two dwords)
                // has the same storage.
                static ServerSystemSwitchOutInfo gSystemSwitchOut;
                const CServerSystemSwitchOutPacket* typed =
                    static_cast<const CServerSystemSwitchOutPacket*>(packet);
                gSystemSwitchOut.ShipID = typed->Field_0x00;
                gSystemSwitchOut.GateID = typed->Field_0x04;
                client->SendServerSystemSwitchOut(1, gSystemSwitchOut);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SYSTEM_SWITCH_IN): // RS 06bd23b6
            {
                // Function-local static 06c138c8 (guard bit 4 of 06c138b8): nine dwords copied
                // by integer moves.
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
            case FLPacketOpcode(FLPACKET_SERVER_SETSHIPARCH): // RS 06bd1944
            {
                client->SendServerSetShipArch(1, static_cast<const CSetShipArchPacket*>(packet)->Value);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETEQUIPMENT): // RS 06bd18ae
            {
                // The vector is built first, the handle second (destroyed first, 06bdc790).
                EquipDescVector vector;
                RPCServerEquipHandle handle;
                static_cast<const CServerSetEquipmentPacket*>(packet)->ExtractEquipment(&handle);
                RPCServerEquipVectorFromHandle(&handle, &vector);
                client->SendServerSetEquipment(1, vector);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETCARGO): // RS 06bd180f
            {
                EquipDescVector vector;
                RPCServerEquipHandle handle;
                static_cast<const CServerSetCargoPacket*>(packet)->ExtractEquipment(&handle);
                RPCServerEquipVectorFromHandle(&handle, &vector);
                client->SendServerSetCargo(1, vector);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFUPDATECHAR): // RS case 06bd29b2: (1, data +0x24, size +0x20)
            {
                const CServerGFUpdateCharPacket* typed =
                    static_cast<const CServerGFUpdateCharPacket*>(packet);
                client->SendServerGFUpdateChar(1, typed->Data, typed->Size);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_REQUESTCREATESHIPRESP): // RS 06bd1aa1
            {
                const CServerRequestCreateShipRespPacket* typed =
                    static_cast<const CServerRequestCreateShipRespPacket*>(packet);
                // The wire byte as the bool: the callee keeps one byte (rpclocal 06d8a158),
                // so only values above 1 would differ.
                client->SendServerRequestCreateShipResp(1, typed->Success != 0, typed->ShipID);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_CREATELOOT): // RS 06bd12b8
            {
                // An empty list sends nothing. count = the low byte of the list size; the
                // new(count * 0x48) array is not null-tested (a failed allocation is written
                // through, reproduced on purpose), its elements get the inlined ctor 06bd4200,
                // and the records are copied by integer moves at a byte index. Deviation:
                // retail leaves the request's pad bytes and each element's +0x47
                // uninitialised; the port zeroes them.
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
            case FLPacketOpcode(FLPACKET_SERVER_SETREPUTATION): // RS 06bd14bf
            {
                // vibeHandle = +0x58, affiliation = +0x5c, attitude = +0x30 (integer moves);
                // the packet's relations are deep-copied into a stack list (06bddef0) and
                // flattened into an array freed after the send. Deviation: retail leaves +0x0c,
                // the pad bytes and the rest of displayName uninitialised; the port zeroes them.
                const CServerSetReputationPacket* typed =
                    static_cast<const CServerSetReputationPacket*>(packet);
                ServerSetReputationInfo info;
                info.Relations = nullptr;
                info.RelationCount = 0;
                info.Rank = 0;
                info.Pad_0x15[0] = 0;
                info.Pad_0x15[1] = 0;
                info.Pad_0x15[2] = 0;
                for (unsigned int index = 0; index < 24; ++index) {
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
            case FLPacketOpcode(FLPACKET_SERVER_ADJUSTATTITUDE): // RS 06bd1407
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
            case FLPacketOpcode(FLPACKET_SERVER_SETGROUPFEELINGS): // RS 06bd16ab
            {
                // strncpy of the name with no bound to the 0x10-byte field in retail; the decoder
                // admits at most 0x10 bytes; relations deep-copied (06bdd430) and flattened as in
                // 0x29 (06bd1706). Retail never frees the array after the call; the port frees it
                // (the game copies the relations, IClientImpl::SendServerSetGroupFeelings).
                // Deviation: retail leaves relations uninitialised for an empty list and the pad
                // bytes always; the port zeroes them.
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
            case FLPacketOpcode(FLPACKET_SERVER_CREATEMINE): // RS 06bd1bb1
            {
                // Integer moves: info +0x00..+0x08 = +0x20..+0x28, word +0x0c = +0x2c,
                // Position = +0x40, Orientation = +0x30, Velocity = +0x4c, +0x38 = +0x58,
                // +0x44 = +0x64. Deviation: retail leaves Pad0e uninitialised; the port zeroes
                // it. The 1 goes BY VALUE.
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
            case FLPacketOpcode(FLPACKET_SERVER_CREATECOUNTER): // RS 06bd1dd9
            {
                // Integer moves. Pad0e (+0x0e..+0x0f) stays unwritten as in retail; the game
                // reader (0053cd70) never reads it. Client id 1 goes BY REFERENCE.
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
            case FLPacketOpcode(FLPACKET_SERVER_SETADDITEM): // RS 06bd1add
            {
                // Setters in native order. The mission byte is a raw move into EquipDesc
                // +0x18, not a bool test.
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
            case FLPacketOpcode(FLPACKET_SERVER_SETREMOVEITEM): // RS 06bd1b90
            {
                const CServerSetRemoveItemPacket* typed =
                    static_cast<const CServerSetRemoveItemPacket*>(packet);
                client->SendServerSetRemoveItem(1, (int)typed->Field_0x08,
                    (unsigned short)typed->Field_0x00, (int)typed->Field_0x04);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETCASH): // RS 06bd1f9a
            {
                // The client id goes BY REFERENCE.
                unsigned int one = 1;
                client->SendServerSetCash(one,
                    (int)static_cast<const CServerSetCashPacket*>(packet)->Value);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_EXPLODEASTEROIDMINE): // RS 06bd1c5d
            {
                // Integer moves.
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
            case FLPacketOpcode(FLPACKET_SERVER_REQUESTSPACESCRIPT): // RS 06bd1d6d
            {
                // +0x000 = [+0x20], +0x108..+0x110 = [+0x28..+0x30], +0x114 = ([+0x34] == 0) + 1.
                // The rest of the name buffer stays unwritten as in retail. On this receiver m_Name
                // is always null (the RS decoder skips a request's name), and retail would hand
                // the uninitialised buffer to the space-script camera (0053d9d0); the port starts
                // the name empty, which the camera loads as a missing script.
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
            case FLPacketOpcode(FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE): // RS 06bd24cf
            {
                // {dword +0x20, byte of +0x24, word +0x28 zero-extended}. Deviation: retail
                // leaves bytes +5..+7 uninitialised; the port zeroes them. Client id 1 BY
                // REFERENCE.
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
            case FLPacketOpcode(FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE): // RS 06bd2584
            {
                // +0x00 = [+0x20], FmtStr at +0x04, byte +0x20 = [+0x24]; client id 1 BY
                // REFERENCE. Deviation: retail leaves +0x1c and the pad bytes uninitialised;
                // the port zeroes them.
                const CServerReplaceMissionObjectivePacket* typed =
                    static_cast<const CServerReplaceMissionObjectivePacket*>(packet);
                // FmtStr::unflatten (Common 0630e010) ignores the block size; a block that does
                // not hold the FmtStr it starts is dropped here (retail reads on past it).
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
            case FLPacketOpcode(FLPACKET_SERVER_SETMISSIONOBJECTIVES): // RS 06bd27b9
            {
                // count = [+0x38], byte +0x3c = [+0x24]. entries are 0x1c bytes; the packet's
                // i-th record (06bdac30) is used with no null test. Deviation: retail leaves
                // entries uninitialised when count is 0; the port uses null.
                const CServerSetMissionObjectivesPacket* typed =
                    static_cast<const CServerSetMissionObjectivesPacket*>(packet);
                // FmtStr::unflatten (Common 0630e010) ignores the block size; a packet whose
                // blocks do not hold the FmtStrs they start is dropped here (retail reads on past
                // them).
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
            case FLPacketOpcode(FLPACKET_SERVER_CREATEGUIDED): // RS 06bd1e96
            {
                // Integer moves. Pad26/Pad36 stay unwritten as in retail; the game reader
                // (0053d080) never reads them. OwnerPlayer comes from packet +0x20, which never
                // crosses the wire (the decoder zeroes it): always 0, reproduced on purpose.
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
            case FLPacketOpcode(FLPACKET_SERVER_ITEMTRACTORED): // RS 06bd1f2d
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
            case FLPacketOpcode(FLPACKET_SERVER_SCANNOTIFY): // RS 06bd1ac0
            {
                const CServerScanNotifyPacket* typed = static_cast<const CServerScanNotifyPacket*>(packet);
                client->SendServerScanNotify(1, typed->Field_0x00, typed->Field_0x04);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_REPAIROBJECT): // RS 06bd2c45
            {
                // {dword +0x20, word of +0x24, dword +0x28}. Deviation: retail leaves the pad
                // word at +0x06 uninitialised; the port zeroes it.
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
            case FLPacketOpcode(FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE): // RS 06bd2b04
            {
                // 06bdaa80 extracts, 06bd5130 converts; client id 1 BY REFERENCE, m_ObjectID
                // +0x28, m_Flag byte +0x24.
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
            case FLPacketOpcode(FLPACKET_SERVER_SETNUMKILLS): // RS 06bd2c76
            {
                unsigned int one = 1; // passed by reference
                client->SendServerSetNumKills(one,
                    (int)static_cast<const CServerSetNumKillsPacket*>(packet)->Value);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETMISSIONSUCCESSES): // RS 06bd2ca0
            {
                unsigned int one = 1; // passed by reference
                client->SendServerSetMissionSuccesses(one,
                    (int)static_cast<const CServerSetMissionSuccessesPacket*>(packet)->Value);
                break;
            }
            // ===== end SERVER 0x20..0x3f =====
            // ===== SERVER 0x40..0x5b =====
            // Cases of IServerImpl::HandlePacket 06bd1260 (switch 06bd12b1). Where retail passes &one, the 1
            // is a stack local written right before the call.
            case FLPacketOpcode(FLPACKET_SERVER_SETMISSIONFAILURES): // caseD_40 06bd2cca
            {
                unsigned int one = 1;
                client->SendServerSetMissionFailures(one,
                    (int)static_cast<CServerSetMissionFailuresPacket*>(packet)->Value);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_BURNFUSE): // caseD_41 06bd2cf4: integer copies into a stack record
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
            case FLPacketOpcode(FLPACKET_SERVER_CREATESOLAR): // caseD_42 06bd2d52
            {
                // A function-local static CSolarCreateInfo (guard bit 8 of 06c138b8, atexit
                // destructor 06bd4370) filled by the block reader 06bd52a0. Outside single
                // player the vibe is created, named, affiliated and given its attitude (the
                // float pushed as is). Then the inlined CEqObjCreateInfo::clear() (06bd3050).
                CServerCreateSolarPacket* typed = static_cast<CServerCreateSolarPacket*>(packet);
                // FmtStr::unflatten (Common 0630e010) ignores the block size; a name block that
                // does not hold the FmtStr it starts is dropped here (retail reads on past it).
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
            case FLPacketOpcode(FLPACKET_SERVER_SET_STORY_CUE): // caseD_43 06bd2631: the cue id by address
            {
                unsigned int cueID = static_cast<CServerSetStoryCuePacket*>(packet)->Value;
                unsigned int one = 1;
                client->SendServerSetStoryCue(one, cueID);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_REQUEST_RETURNED): // caseD_44 06bd1a08: +0x24 zero-, +0x25/+0x26 sign-extended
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
            case FLPacketOpcode(FLPACKET_SERVER_SET_MISSION_MESSAGE): // caseD_45 06bd2713
            {
                CServerSetMissionMessagePacket* typed = static_cast<CServerSetMissionMessagePacket*>(packet);
                // FmtStr::unflatten (Common 0630e010) ignores the block size; a block that does
                // not hold the FmtStr it starts is dropped here (retail reads on past it).
                if (!RPCFlatFmtStrFits(typed->TextData, typed->TextSize))
                    break;
                SetMissionMessageInfo info;
                info.Text.Unflatten(typed->TextData, typed->TextSize);
                info.Type = typed->Type;
                unsigned int one = 1;
                client->SendServerSetMissionMessage(one, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_MARKOBJ): // caseD_46 06bd2510: the mark byte zero-extended
            {
                const CServerMarkObjPacket* typed = static_cast<CServerMarkObjPacket*>(packet);
                unsigned int one = 1;
                client->SendServerMarkObj(one, typed->ObjectID, (int)typed->MarkType);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_CFGINTERFACENOTIFICATION): // caseD_47 06bd253f: the byte normalized to 0/1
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
                // SETCOLLISIONGROUPS, caseD_48 06bd3102: the packet's own list (+0x20), no copy.
                CServerSetCollisionGroupsPacket* typed =
                    static_cast<CServerSetCollisionGroupsPacket*>(packet);
                client->SendServerSetCollisionGroups(1, typed->Groups);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETHULLSTATUS): // the float's dword pushed as is
            {
                // Bit copy, not an x87 load: retail pushes the packet's dword unchanged.
                float hullStatus;
                std::memcpy(&hullStatus, &static_cast<CSetHullStatusPacket*>(packet)->Value, sizeof(hullStatus));
                client->SendServerSetHullStatus(1, hullStatus);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETGUIDEDTARGET): // caseD_4a 06bd313e: the word zero-extended
            {
                const CServerSetGuidedTargetPacket* typed =
                    static_cast<CServerSetGuidedTargetPacket*>(packet);
                client->SendServerSetGuidedTarget(1, typed->GuidedID, typed->TargetID,
                    typed->TargetSubObjID);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SET_CAMERA): // caseD_4b 06bd2663: the quaternion through x87
            {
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
            case FLPacketOpcode(FLPACKET_SERVER_REVERT_CAMERA): // caseD_4c 06bd26f3
            {
                unsigned int one = 1;
                client->SendServerRevertCamera(one);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_LOADHINT): // caseD_4d 06bd1c93
            {
                // Only m_Kind 1 builds a hint: new(0x3c), COMMON's CostumeHint ctor and this
                // module's vftable 06c0b790 (CRPCLocalCostumeHint), then UnSerialize with no
                // null test. Retail passes a null hint for any other m_Kind (06bd1c9b), which the
                // game reads through, and lets UnSerialize copy any m_Size into the 0x34-byte
                // costume (Common 063113d0). The port drops those packets, and a costume that
                // names more than its eight accessory slots.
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
            case FLPacketOpcode(FLPACKET_SERVER_SETDIRECTIVE): // caseD_4e 06bd1d2b
            {
                // Retail seeds the local (06bd4230) and then wholly overwrites it with 0x25
                // dwords from packet +0x20, padding included; the seeding is not observable and
                // is not repeated here.
                CServerSetDirectivePacket* typed = static_cast<CServerSetDirectivePacket*>(packet);
                PayloadServerSetDirective info;
                std::memcpy(&info, &typed->Directive, sizeof(info));
                unsigned int one = 1;
                client->SendServerSetDirective(one, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SENDCOMM): // caseD_4f 06bd315c
            {
                // The costume goes through a stack copy (accessor 06bd4300); the other values
                // come from accessors 06bd42d0..06bd4350 (the count sign-extended); the float
                // goes through x87 (06bd4360); receiverIsOwnShip is the literal 0.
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
            case FLPacketOpcode(FLPACKET_SERVER_USE_ITEM): // caseD_51 06bd1f67: a stack PayloadServerUseItem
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
                // PLAYERLIST, caseD_52 06bd31f2: any other m_Kind does nothing.
                const CServerPlayerListPacket* typed =
                    static_cast<CServerPlayerListPacket*>(packet);
                if (typed->Kind == PLAYER_LIST_KIND_CLEAR) {
                    client->SendServerPlayerListClear(1);
                    break;
                }
                if (typed->Kind == PLAYER_LIST_KIND_ENTRY) {
                    // Retail passes the name even when the wire carried none (count 0, m_Name
                    // null), and the game runs wcslen on it. The port skips such an entry.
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
            case FLPacketOpcode(FLPACKET_SERVER_FORMATION_UPDATE): // caseD_53 06bd142f: m_Offset via x87
            {
                const CServerFormationUpdatePacket* typed =
                    static_cast<CServerFormationUpdatePacket*>(packet);
                Vector local;
                local.x = typed->Offset.x;
                local.y = typed->Offset.y;
                local.z = typed->Offset.z;
                client->SendServerFormationUpdate(1, typed->LeaderID, local);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_MISCOBJUPDATE): // caseD_54 06bd325d
            {
                // m_Flags is re-read from the packet for every test except the 0x01 / 0x04 pair,
                // which tests one snapshot. The text and the vector go by address into the
                // packet; the word +0x2c zero-extended.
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
            case FLPacketOpcode(FLPACKET_SERVER_OBJECTCARGOUPDATE): // caseD_55 06bd2bad: Common EquipDesc setters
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
            case FLPacketOpcode(FLPACKET_SERVER_SET_MUSIC): // caseD_57 06bd1462
            {
                const CServerSetMusicPacket* typed = static_cast<CServerSetMusicPacket*>(packet);
                // Bit copy, not an x87 load: retail pushes the packet's dword unchanged.
                float fade;
                std::memcpy(&fade, &typed->Fade, sizeof(fade));
                // The wire byte as the bool: the callee keeps one byte (rpclocal 06d8c6ad),
                // so only values above 1 would differ.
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
            case FLPacketOpcode(FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY): // caseD_5a 06bd2aea: the byte zero-extended
            {
                client->SendServerGFMissionVendorWhyEmpty(1, (unsigned int)(
                    static_cast<CServerGFMissionVendorWhyEmptyPacket*>(packet)->Value));
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_MISSIONSAVEA): // caseD_5b 06bd2a40
            {
                client->SendServerMissionSaveA(1, static_cast<CServerMissionSaveAPacket*>(packet)->Value);
                break;
            }
            // ===== end SERVER 0x40..0x5b =====
            // Opcodes outside 1..0x5b and the jump-table holes go to caseD_9 06bd3c0f, which only
            // releases the packet; here the release is the caller's (IServerImpl::HandlePacket).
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
                // 06bd3b9a: retail moves both floats through the x87 stack.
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
                        // The wire byte as the bool: the callee keeps one byte (rpclocal
                        // 06d8b963), so only values above 1 would differ.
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
                // FmtStr::unflatten (Common 0630e010) ignores the block size; a block that does
                // not hold the FmtStr it starts is dropped here (retail reads on past it).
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

void IServerImpl::HandlePacket(CDAPacket* packet) {
    RPCHandleIncomingPacket(1, packet);
    packet->Release();
}
