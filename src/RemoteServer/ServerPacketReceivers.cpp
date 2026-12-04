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

namespace
{
    IClient* g_GameClient = static_cast<IClient*>(&g_Client);
    IChatClient* g_GameChatClient = static_cast<IChatClient*>(&g_Client);
}

struct CRPCLocalCostumeHint final : public CCostumeHint
{
};

// ----- 0x03 CHARACTERINFO receiver -----

// RS 06bdfdae (+0x274; +0x278 likewise): the new-expression test only skips the zero stores
// (a null block is written through, reproduced on purpose); the copy is bounded by the
// DESTINATION's count; the decoder admits at most eight ids.
static void RPCServerCostumeBlockCopy(RPCServerCostumeBlock** out,
    const RPCServerCostumeBlock* source) {
    if (source == nullptr) return;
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
    *out = block;
    block->body = source->body;
    block->head = source->head;
    block->rightHand = source->rightHand;
    block->leftHand = source->leftHand;
    block->count = source->count;
    if ((unsigned int)block->count == 0)
        return;
    block->ids = static_cast<unsigned int*>(
        ::operator new((unsigned int)block->count << 2, std::nothrow));
    for (unsigned int index = 0; index < (unsigned int)block->count; ++index) {
        block->ids[index] = source->ids[index];
    }
}

// RS 06bdfb70 (packet method, = rpclocal 06d94460). The new-expression test only skips the
// ctor; the copy runs on the result either way (reproduced on purpose).
static void RPCServerCharacterRecordListCopy(std::list<RPCServerCharacterRecord*>& dest,
    const std::list<RPCServerCharacterRecord*>& source) {
    for (std::list<RPCServerCharacterRecord*>::const_iterator it = source.begin();
         it != source.end(); ++it) {
        const RPCServerCharacterRecord* from = *it;
        if (from == nullptr) continue;
        RPCServerCharacterRecord* to = new (std::nothrow) RPCServerCharacterRecord();
        to->name = from->name;
        to->isRestart = from->isRestart;
        to->isAutoSave = from->isAutoSave;
        to->characterName = from->characterName;
        to->description = from->description;
        to->descripStrID = from->descripStrID;
        to->timestampLow = from->timestampLow;
        to->timestampHigh = from->timestampHigh;
        to->shipArchetype = from->shipArchetype;
        to->money = from->money;
        to->systemID = from->systemID;
        to->baseID = from->baseID;
        to->locationID = from->locationID;
        to->voiceID = from->voiceID;
        to->rank = from->rank;
        to->Field_0x24c = from->Field_0x24c;
        to->hullStatusBits = from->hullStatusBits;
        to->numKills = from->numKills;
        to->numMissionFailures = from->numMissionFailures;
        to->numMissionSuccesses = from->numMissionSuccesses;
        RPCServerCostumeBlockCopy(&to->comCostume, from->comCostume);
        RPCServerCostumeBlockCopy(&to->baseCostume, from->baseCostume);
        to->equipment.AppendCopy(from->equipment);
        // +0x260 = low byte of the copied list's size, or 0.
        to->equipmentCount = (to->equipment.m_Records != nullptr)
            ? (unsigned char)(to->equipment.m_Records->size() & 0xff) : 0u;
        to->collisionGroups = from->collisionGroups;
        dest.push_back(to);
    }
}

// HandleCharacterInfo 06bd48e7: one CharacterSet::CharacterInfo from one wire record (the
// inverse of the sender's permutation).
static void RPCServerCharacterInfoFromRecord(CharacterSet::CharacterInfo* dest,
    const RPCServerCharacterRecord* source) {
    dest->id = source->name;
    dest->isRestart = (source->isRestart != 0) ? 1u : 0u;
    dest->isAutoSave = (source->isAutoSave != 0) ? 1u : 0u;
    dest->name = source->characterName;
    dest->description = source->description;
    dest->descripStrID = source->descripStrID;
    dest->timestampLow = source->timestampLow;
    dest->timestampHigh = source->timestampHigh;
    dest->shipArchetype = source->shipArchetype;
    dest->money = (int)source->money;
    dest->voiceID = source->voiceID;                                    // -> +0x26c
    dest->rank = source->rank;                                       // -> +0x270
    dest->baseID = source->baseID;                                     // -> +0x264
    dest->locationID = source->locationID;                                 // -> +0x268
    dest->systemID = source->systemID;                                   // -> +0x260
    std::memcpy(&dest->hullStatus, &source->hullStatusBits, sizeof(dest->hullStatus));               // -> +0x244
    dest->numKills = (int)source->numKills;                 // -> +0x238
    dest->numMissionFailures = (int)source->numMissionFailures;       // -> +0x240
    dest->numMissionSuccesses = (int)source->numMissionSuccesses;      // -> +0x23c
    // A null block leaves the Costume as constructed; otherwise [1],[0],[3],[2], the count,
    // and an unsigned copy bounded by the count alone in retail; the decoder admits at most
    // eight; the bound re-read from the block every round.
    const RPCServerCostumeBlock* blocks[2] = { source->comCostume, source->baseCostume };
    Costume* costumes[2] = { &dest->comCostume, &dest->baseCostume };
    for (int which = 0; which < 2; ++which) {
        const RPCServerCostumeBlock* block = blocks[which];
        if (block == nullptr) continue;
        Costume& out = *costumes[which];
        out.m_PartIDs[1] = block->body;
        out.m_PartIDs[0] = block->head;
        out.m_PartIDs[3] = block->rightHand;
        out.m_PartIDs[2] = block->leftHand;
        out.m_AccessoryCount = (unsigned int)block->count;
        unsigned int* outIDs = &out.m_AccessoryIDs[0];
        for (unsigned int index = 0; index < (unsigned int)block->count; ++index) {
            outIDs[index] = block->ids[index];
        }
    }
    // Only the handle's list header is tested. Each element is a default EquipDesc appended to
    // +0x248, then the setters on the appended node.
    if (source->equipment.m_Records != nullptr) {
        for (std::list<RPCEquipWireRecord*>::const_iterator it =
                 source->equipment.m_Records->begin();
             it != source->equipment.m_Records->end(); ++it) {
            const RPCEquipWireRecord* e = *it;
            dest->equipment.m_Items.push_back(EquipDesc());
            EquipDesc& item = dest->equipment.m_Items.back();
            item.SetArchID(e->archID);
            item.SetCount(e->count);
            item.SetID(e->id);
            item.SetEquipped(e->equipped);                                // raw byte
            item.SetStatus(e->health);
            // The wire byte stored raw into EquipDesc +0x18.
            std::memcpy(&item.m_Mission, &e->mission, sizeof(item.m_Mission));
            CacheString hardpoint;
            hardpoint.m_Value = StringAlloc(e->hardpoint, false);
            item.SetHardpoint(hardpoint);
        }
    }
    // Onto +0x254.
    dest->collisionGroups = source->collisionGroups;
}

// RS 06bd4750 (exported; identical to rpclocal 06d84490). The packet is dereferenced
// untested. The packet's list is deep-copied into a local list; per copy a new(0x2dc) record
// whose null result skips the conversion but is still appended to the set, and the copy is then
// freed on the spot while its node keeps the dangling pointer. Retail destroys the set before
// the local list's nodes; the reverse order here only changes the order of frees. `this` is
// never read, so case 03 and the exported member share this body.
static bool RPCServerHandleCharacterInfo(const CDAPacket* packet, IClient* client,
    unsigned int clientID) {
    const CDAPCharacterInfo* typed =
        static_cast<const CDAPCharacterInfo*>(packet);
    CharacterSet set;
    std::list<RPCServerCharacterRecord*> local;
    RPCServerCharacterRecordListCopy(local, typed->m_Records);
    for (std::list<RPCServerCharacterRecord*>::iterator it = local.begin(); it != local.end();
         ++it) {
        const RPCServerCharacterRecord* source = *it;                      // untested
        CharacterSet::CharacterInfo* info = new (std::nothrow) CharacterSet::CharacterInfo();
        if (info != nullptr) {
            RPCServerCharacterInfoFromRecord(info, source);
        }
        set.characters.Append(info);
        if (*it != nullptr) {
            delete *it;
        }
    }
    set.saveFailureCount = typed->m_SaveFailureCount;
    client->SendServerCharacterInfo(clientID, set);
    return true;
}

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
    local = typed->m_Damage;
    client->SendServerDamageObject(clientID, typed->m_ObjectID, local);
    return true;
}

// ----- 0x29 / 0x2b relation array (inline in cases 06bd159c and 06bd1706) -----
// new(list size * 8) with no null test; every non-null relation is copied at a 16-bit index
// and then freed. The list keeps its (now dangling) values; only its nodes are freed later.
static ::Reputation::Relation* RPCServerRelationArrayFromList(
    std::list< ::Reputation::Relation*>& local) {
    ::Reputation::Relation* array = static_cast< ::Reputation::Relation*>(::operator new(
        (unsigned int)local.size() * sizeof(::Reputation::Relation), std::nothrow));
    unsigned short at = 0;
    for (std::list< ::Reputation::Relation*>::iterator it = local.begin(); it != local.end(); ++it) {
        ::Reputation::Relation* relation = *it;
        if (relation == nullptr) continue;
        array[at].groupID = relation->groupID;
        std::memcpy(&array[at].feeling, &relation->feeling, sizeof(array[at].feeling));
        ++at;
        ::operator delete(relation);
    }
    return array;
}
// ----- end relation array -----

// Helpers local to this file.
namespace {

void RPCHandleServerPacket(unsigned int clientID, CDAPacket* packet, IClient* client)
{
    unsigned int opcode = packet->GetOpcode();

        switch (opcode)
        {
            case FLPacketOpcode(FLPACKET_SERVER_CONNECTRESPONSE): // RS case 06bd17c8
            {
                // The only SERVER call without a client id.
                client->OnConnect(static_cast<const CConnectResponsePacket*>(packet)->m_Value);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_LOGINRESPONSE): // RS case 06bd17dc
            {
                // The byte goes through module global 06c138b0.
                static unsigned char gLoginResponseStatic = 0;
                gLoginResponseStatic = static_cast<const CLoginResponsePacket*>(packet)->m_Value;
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
                    ((typed->m_NameASize != 0 && !RPCFlatFmtStrFits(typed->m_NameA, typed->m_NameASize)) ||
                     (typed->m_NameBSize != 0 && !RPCFlatFmtStrFits(typed->m_NameB, typed->m_NameBSize))))
                    break;
                // .data:06c138f0, built on first use (guard bit 2 of 06c138b8) and destroyed by
                // the atexit 06bd4390.
                static CShipCreateInfo gCreateShipInfo;
                RPCServerCreateObjectRead(&typed->m_Object, &gCreateShipInfo);
                gCreateShipInfo.m_UsingTradelane = typed->m_UsingTradelane;
                gCreateShipInfo.m_OwnerPlayer = typed->m_OwnerPlayer;
                gCreateShipInfo.m_GroupID = (unsigned int)typed->m_GroupID;
                gCreateShipInfo.m_GroupNameID = (unsigned int)typed->m_GroupNameID;
                gCreateShipInfo.m_ReputationRank = (unsigned int)typed->m_ReputationRank;
                std::memcpy(&gCreateShipInfo.m_Throttle, &typed->m_Throttle, sizeof(gCreateShipInfo.m_Throttle));
                // Retail moves x by integer move, y and z through the x87 stack (loads z then y,
                // stores y then z).
                std::memcpy(&gCreateShipInfo.m_AngularVelocity.x, &typed->m_AngularVelocity.x, sizeof(gCreateShipInfo.m_AngularVelocity.x));
                gCreateShipInfo.m_AngularVelocity.y = typed->m_AngularVelocity.y;
                gCreateShipInfo.m_AngularVelocity.z = typed->m_AngularVelocity.z;
                std::memcpy(&gCreateShipInfo.m_Velocity.x, &typed->m_Velocity.x, sizeof(gCreateShipInfo.m_Velocity.x));
                gCreateShipInfo.m_Velocity.y = typed->m_Velocity.y;
                gCreateShipInfo.m_Velocity.z = typed->m_Velocity.z;
                gCreateShipInfo.m_MarkedBy = typed->m_MarkedBy;
                if (!SinglePlayer()) {
                    // The vibe is the PACKET's +0x2c.
                    FmtStr nameA;
                    FmtStr nameB;
                    nameA.Unflatten(typed->m_NameASize != 0 ? typed->m_NameA : nullptr, typed->m_NameASize);
                    nameB.Unflatten(typed->m_NameBSize != 0 ? typed->m_NameB : nullptr, typed->m_NameBSize);
                    const int& group = typed->m_Object.vibeGroupID;
                    Reputation::Vibe::EnsureExists(group);
                    Reputation::Vibe::SetName(group, nameA, nameB, typed->m_DisplayName);
                    Reputation::Vibe::SetAffiliation(group, typed->m_Affiliation, false);
                    Reputation::Vibe::SetAttitudeTowardsPlayer(group, typed->m_Attitude);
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
                local = typed->m_Damage;
                client->SendServerDamageObject(1, typed->m_ObjectID, local);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_DESTROYOBJECT): // RS case 06bd205a
            {
                // Function-local static (guard bit 1 of 06c138b8). The byte is zero-extended
                // into the dword.
                const CServerDestroyObjectPacket* typed =
                    static_cast<const CServerDestroyObjectPacket*>(packet);
                static ServerDestroyObjectInfo gDestroyObjectStatic;
                gDestroyObjectStatic.objectID = typed->m_ObjectID;
                const unsigned int widened = typed->m_DestroyType;
                std::memcpy(&gDestroyObjectStatic.destroyType, &widened, sizeof(widened));
                client->SendServerDestroyObject(1, gDestroyObjectStatic);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_LAUNCH): // RS case 06bd1a41
            {
                // Stack struct, every dword copied by integer moves.
                const CServerLaunchPacket* typed = static_cast<const CServerLaunchPacket*>(packet);
                ServerLaunchInfo info;
                info.shipID = typed->m_ShipID;
                info.launchObjID = typed->m_LaunchObjID;
                info.launchPosIndex = typed->m_LaunchPosIndex;
                std::memcpy(&info.orientation, &typed->m_Orientation, sizeof(info.orientation));
                std::memcpy(&info.position, &typed->m_Position, sizeof(info.position));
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
                info.vibeHandle = (int)typed->m_RepInstance;
                std::memcpy(&info.serverTime, &typed->m_Time, sizeof(info.serverTime));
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
                gActivateObjectStatic.objectID = typed->m_ObjectID;
                gActivateObjectStatic.activate = typed->m_Activate;
                gActivateObjectStatic.activateParam = typed->m_ActivateParam;
                client->SendServerActivateObject(1, gActivateObjectStatic);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_LAND): // RS case 06bd246c
            {
                const CServerLandPacket* typed = static_cast<const CServerLandPacket*>(packet);
                ServerLandInfo info;
                info.shipID = typed->Field_0x00;
                info.dockID = typed->Field_0x04;
                info.baseID = typed->Field_0x08;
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
                    static_cast<CServerGFCompleteNewsBroadcastListPacket*>(packet)->m_Value);
                break;
            case FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETECHARLIST): // RS case 06bd195a
                client->SendServerGFCompleteCharList(1,
                    static_cast<CServerGFCompleteCharListPacket*>(packet)->m_Value);
                break;
            case FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST): // RS case 06bd19a4
                client->SendServerGFCompleteMissionComputerList(1,
                    static_cast<CServerGFCompleteMissionComputerListPacket*>(packet)->m_Value);
                break;
            case FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST): // RS case 06bd19ef
                client->SendServerGFCompleteScriptBehaviorList(1,
                    static_cast<CServerGFCompleteScriptBehaviorListPacket*>(packet)->m_Value);
                break;
            case FLPacketOpcode(FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST): // RS case 06bd19bd
                client->SendServerGFCompleteAmbientScriptList(1,
                    static_cast<CServerGFCompleteAmbientScriptListPacket*>(packet)->m_Value);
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
                client->SendServerGFScriptBehavior(1, typed->data, typed->size);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER): // RS case 06bd2a93: (1, data +0x24, size +0x20)
            {
                const CServerGFUpdateMissionComputerPacket* typed =
                    static_cast<const CServerGFUpdateMissionComputerPacket*>(packet);
                client->SendServerGFUpdateMissionComputer(1, typed->data, typed->size);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFUPDATENEWSBROADCAST): // RS case 06bd29cc: (1, data +0x24, size +0x20)
            {
                const CServerGFUpdateNewsBroadcastPacket* typed =
                    static_cast<const CServerGFUpdateNewsBroadcastPacket*>(packet);
                client->SendServerGFUpdateNewsBroadcast(1, typed->data, typed->size);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT): // RS case 06bd2a06: (1, data +0x20, size +0x24)
            {
                const CServerGFUpdateAmbientScriptPacket* typed =
                    static_cast<const CServerGFUpdateAmbientScriptPacket*>(packet);
                client->SendServerGFUpdateAmbientScript(1, typed->data, typed->size);
                break;
            }
            // ===== SERVER 0x20..0x3f =====
            case FLPacketOpcode(FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE): // RS case 06bd2acd: (1, data +0x24, size +0x20)
            {
                const CServerGFMissionVendorAcceptancePacket* typed =
                    static_cast<const CServerGFMissionVendorAcceptancePacket*>(packet);
                client->SendServerGFMissionVendorAcceptance(1, typed->data, typed->size);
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
                gSystemSwitchOut.shipID = typed->Field_0x00;
                gSystemSwitchOut.gateID = typed->Field_0x04;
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
                std::memcpy(&gSystemSwitchInStatic.position, &typed->m_Position,
                    sizeof(gSystemSwitchInStatic.position));
                std::memcpy(&gSystemSwitchInStatic.orientation, &typed->m_Orientation,
                    sizeof(gSystemSwitchInStatic.orientation));
                gSystemSwitchInStatic.shipID = typed->m_ShipID;
                gSystemSwitchInStatic.jumpObjTypeBits = typed->m_JumpObjTypeBits;
                client->SendServerSystemSwitchIn(1, gSystemSwitchInStatic);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETSHIPARCH): // RS 06bd1944
            {
                client->SendServerSetShipArch(1, static_cast<const CSetShipArchPacket*>(packet)->m_Value);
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
                client->SendServerGFUpdateChar(1, typed->data, typed->size);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_REQUESTCREATESHIPRESP): // RS 06bd1aa1
            {
                const CServerRequestCreateShipRespPacket* typed =
                    static_cast<const CServerRequestCreateShipRespPacket*>(packet);
                // The wire byte as the bool: the callee keeps one byte (rpclocal 06d8a158),
                // so only values above 1 would differ.
                client->SendServerRequestCreateShipResp(1, typed->m_Success != 0, typed->m_ShipID);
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
                const std::list<RPCServerLootRecord>& loot = typed->m_Loot;
                if (loot.size() == 0) break;
                const unsigned char count = (unsigned char)loot.size();
                ServerCreateLootRequest request;
                request.count = count;
                request.markedBy = 0;
                request.temporary = 0;
                request.Pad0a[0] = 0;
                request.Pad0a[1] = 0;
                request.items = nullptr;
                request.ownerID = typed->m_OwnerID;
                request.kind = typed->m_Kind;
                request.Pad11[0] = 0;
                request.Pad11[1] = 0;
                request.Pad11[2] = 0;
                ServerLootDesc* items = static_cast<ServerLootDesc*>(
                    ::operator new((unsigned int)count * 0x48, std::nothrow));
                if (items != nullptr) {
                    for (unsigned int index = 0; index < count; ++index) {
                        ServerLootDesc& desc = items[index];
                        desc.m_LootID = 0;
                        desc.m_ContentsNickname = 0;
                        desc.m_ContentsHitPts = 0.0f;
                        desc.m_Units = 0;
                        desc.m_ContainerNickname = 0;
                        desc.m_HitPts = 0.0f;
                        desc.m_NameOverride = 0;
                        desc.Field_0x44 = 1;
                        desc.m_Temporary = 0;
                        desc.m_MarkedBy = 0;
                        desc.Pad47 = 0;
                    }
                }
                request.items = items;
                unsigned char at = 0;
                for (std::list<RPCServerLootRecord>::const_iterator it = loot.begin();
                    it != loot.end(); ++it, ++at) {
                    const RPCServerLootRecord& record = *it;
                    ServerLootDesc& desc = items[at];
                    desc.m_LootID = record.lootID;
                    desc.m_ContentsNickname = record.contentsNickname;
                    std::memcpy(&desc.m_ContentsHitPts, &record.contentsHitPts, sizeof(desc.m_ContentsHitPts));
                    desc.m_Units = record.units;
                    desc.m_ContainerNickname = record.containerNickname;
                    std::memcpy(&desc.m_HitPts, &record.hitPts, sizeof(desc.m_HitPts));
                    desc.m_NameOverride = record.nameOverride;
                    std::memcpy(&desc.m_Position, &record.position, sizeof(desc.m_Position));
                    std::memcpy(&desc.m_Velocity, &record.velocity, sizeof(desc.m_Velocity));
                    std::memcpy(&desc.m_Orientation, &record.orientation, sizeof(desc.m_Orientation));
                    desc.m_MarkedBy = record.markedBy;
                    desc.m_Temporary = record.temporary;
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
                info.relations = nullptr;
                info.relationCount = 0;
                info.rank = 0;
                info.Pad_0x15[0] = 0;
                info.Pad_0x15[1] = 0;
                info.Pad_0x15[2] = 0;
                for (unsigned int index = 0; index < 24; ++index) {
                    info.displayName[index] = L'\0';
                }
                std::list< ::Reputation::Relation*> local;
                info.vibeHandle = (int)typed->m_Target;
                info.affiliation = typed->m_Affiliation;
                std::memcpy(&info.attitude, &typed->m_Attitude, sizeof(info.attitude));
                info.nameA.Unflatten(typed->m_NameA.data, typed->m_NameA.size);
                info.nameB.Unflatten(typed->m_NameB.data, typed->m_NameB.size);
                if (typed->m_DisplayName != nullptr) {
                    std::wcscpy(info.displayName, typed->m_DisplayName);
                } else {
                    info.displayName[0] = L'\0';
                }
                RPCServerRelationListAppendCopy(local, typed->m_Relations);
                info.relationCount = (unsigned char)local.size();
                if (local.size() > 0) {
                    info.relations = RPCServerRelationArrayFromList(local);
                } else {
                    info.relations = nullptr;
                }
                client->SendServerSetReputation(1, info);
                if (info.relationCount > 0) {
                    ::operator delete(info.relations);
                }
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_ADJUSTATTITUDE): // RS 06bd1407
            {
                // The float moves through x87.
                const CServerAdjustAttitudePacket* typed =
                    static_cast<const CServerAdjustAttitudePacket*>(packet);
                PayloadServerAdjustAttitude local;
                local.vibeHandle = typed->m_VibeHandle;
                local.attitude = typed->m_Attitude;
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
                std::memset(info.name, 0, sizeof(info.name)); // bytes past the copy: retail garbage
                std::strncpy(info.name, typed->m_Name, typed->m_NameSize);
                RPCServerRelationListAppendCopy(local, typed->m_Relations);
                info.relationCount = (unsigned char)local.size();
                info.relations = nullptr;
                info.Pad_0x15[0] = 0;
                info.Pad_0x15[1] = 0;
                info.Pad_0x15[2] = 0;
                if (local.size() > 0) {
                    info.relations = RPCServerRelationArrayFromList(local);
                }
                client->SendServerSetGroupFeelings(1, info);
                ::operator delete(info.relations);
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
                info.objID = typed->m_ObjID;
                info.archetypeNickname = typed->m_ArchetypeNickname;
                info.ownerID = typed->m_OwnerID;
                info.subObjID = typed->m_SubObjID;
                info.Pad0e = 0;
                std::memcpy(&info.position, &typed->m_Position, sizeof(info.position));
                std::memcpy(&info.orientation, &typed->m_Orientation, sizeof(info.orientation));
                std::memcpy(&info.velocity, &typed->m_Velocity, sizeof(info.velocity));
                std::memcpy(&info.angularVelocity, &typed->m_AngularVelocity, sizeof(info.angularVelocity));
                info.ownerPlayer = typed->m_OwnerPlayer;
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
                info.objID = typed->m_ObjID;
                info.archetypeNickname = typed->m_ArchetypeNickname;
                info.ownerID = typed->m_OwnerID;
                info.subObjID = typed->m_SubObjID;
                std::memcpy(&info.position, &typed->m_Position, sizeof(info.position));
                std::memcpy(&info.orientation, &typed->m_Orientation, sizeof(info.orientation));
                std::memcpy(&info.velocity, &typed->m_Velocity, sizeof(info.velocity));
                std::memcpy(&info.angularVelocity, &typed->m_AngularVelocity, sizeof(info.angularVelocity));
                info.ownerPlayer = typed->m_OwnerPlayer;
                unsigned int one = 1;
                client->SendServerCreateCounter(one, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETADDITEM): // RS 06bd1add
            {
                // Setters in native order. The m_Mission byte is a raw move into EquipDesc
                // +0x18, not a bool test.
                const CServerSetAddItemPacket* typed =
                    static_cast<const CServerSetAddItemPacket*>(packet);
                EquipDesc desc;
                desc.SetArchID(typed->m_ArchID);
                desc.SetID((unsigned short)typed->m_ID);
                desc.SetCount(typed->m_Count);
                desc.SetStatus(typed->m_Health);
                desc.SetEquipped(typed->m_Equipped);
                std::memcpy(&desc.m_Mission, &typed->m_Mission, sizeof(desc.m_Mission));
                if (typed->m_HardpointSize != 0) {
                    CacheString interned;
                    interned.m_Value = StringAlloc(typed->m_Hardpoint, false);
                    desc.SetHardpoint(interned);
                } else {
                    desc.MakeInternal();
                }
                client->SendServerSetAddItem(1, (int)typed->m_AddResult, desc);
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
                    (int)static_cast<const CServerSetCashPacket*>(packet)->m_Value);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_EXPLODEASTEROIDMINE): // RS 06bd1c5d
            {
                // Integer moves.
                const CServerExplodeAsteroidMinePacket* typed =
                    static_cast<const CServerExplodeAsteroidMinePacket*>(packet);
                MineExplosion info;
                info.mineID = typed->m_MineID;
                std::memcpy(&info.offset.x, &typed->m_Position.x, sizeof(info.offset.x));
                std::memcpy(&info.offset.y, &typed->m_Position.y, sizeof(info.offset.y));
                std::memcpy(&info.offset.z, &typed->m_Position.z, sizeof(info.offset.z));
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
                info.objectID = typed->m_ObjectID;
                info.posXBits = typed->m_Position[0];
                info.posYBits = typed->m_Position[1];
                info.posZBits = typed->m_Position[2];
                info.cameraMode = (typed->m_Mode == 0) ? REQUEST_SPACE_SCRIPT_CAMERA_IDENTITY : REQUEST_SPACE_SCRIPT_CAMERA_KEEP_TRANSFORM;
                info.name[0] = '\0';
                if (typed->m_Name != nullptr) {
                    unsigned int i = 0;
                    do {
                        info.name[i] = typed->m_Name[i];
                    } while (typed->m_Name[i++] != '\0');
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
                info.missionID = typed->m_MissionID;
                info.objectiveIndex = (unsigned char)typed->m_ObjectiveIndex;
                info.Pad_0x05[0] = 0;
                info.Pad_0x05[1] = 0;
                info.Pad_0x05[2] = 0;
                info.state = typed->m_State;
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
                if (!RPCFlatFmtStrFits(typed->m_TextData, typed->m_TextSize))
                    break;
                ServerReplaceMissionObjectiveInfo info;
                info.missionID = typed->m_MissionID;
                info.objectiveType = 0;
                info.objectiveIndex = (unsigned char)typed->m_ObjectiveIndex;
                info.Pad_0x21[0] = 0;
                info.Pad_0x21[1] = 0;
                info.Pad_0x21[2] = 0;
                info.text.Unflatten(typed->m_TextData, typed->m_TextSize);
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
                if (!RPCFlatFmtStrFits(typed->m_TextA.data, typed->m_TextA.size) ||
                    !RPCFlatFmtStrFits(typed->m_TextB.data, typed->m_TextB.size))
                    break;
                bool textsFit = true;
                for (std::list<RPCServerMissionObjectiveRecord*>::const_iterator it =
                         typed->m_Objectives.begin(); it != typed->m_Objectives.end(); ++it) {
                    if (*it != nullptr && !RPCFlatFmtStrFits((*it)->data, (*it)->size))
                        textsFit = false;
                }
                if (!textsFit)
                    break;
                ServerSetMissionObjectivesInfo info;
                info.missionID = typed->m_MissionID;
                info.entries = nullptr;
                info.textA.Unflatten(typed->m_TextA.data, typed->m_TextA.size);
                info.textB.Unflatten(typed->m_TextB.data, typed->m_TextB.size);
                info.missionType = (unsigned char)typed->m_MissionType;
                info.Pad_0x3d[0] = 0;
                info.Pad_0x3d[1] = 0;
                info.Pad_0x3d[2] = 0;
                info.count = typed->m_Count;
                if (info.count != 0) {
                    info.entries = new (std::nothrow) ServerMissionObjectiveEntry[info.count];
                    for (unsigned int index = 0; index < info.count; ++index) {
                        const RPCServerMissionObjectiveRecord* record = typed->ObjectiveAt(index);
                        info.entries[index].state = record->state;
                        info.entries[index].text.Unflatten(record->data, record->size);
                    }
                }
                unsigned int one = 1;
                client->SendServerSetMissionObjectives(one, info);
                if (info.count != 0 && info.entries != nullptr) {
                    delete[] info.entries;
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
                info.objID = typed->m_ObjID;
                std::memcpy(&info.position, &typed->m_Position, sizeof(info.position));
                std::memcpy(&info.orientation, &typed->m_Orientation, sizeof(info.orientation));
                info.targetID = typed->m_TargetID;
                info.targetSubObjID = typed->m_TargetSubObjID;
                info.archetypeNickname = typed->m_ArchetypeNickname;
                info.ownerPlayer = typed->m_OwnerPlayer;
                info.ownerID = typed->m_OwnerID;
                info.subObjID = typed->m_SubObjID;
                unsigned int one = 1; // passed by reference
                client->SendServerCreateGuided(one, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_ITEMTRACTORED): // RS 06bd1f2d
            {
                const CServerItemTractoredPacket* typed =
                    static_cast<const CServerItemTractoredPacket*>(packet);
                PayloadServerItemTractored info;
                info.lootID = typed->m_LootID;
                info.shipID = typed->m_ShipID;
                info.tractorEquipID = typed->m_TractorEquipID;
                info.unitsTaken = typed->m_UnitsTaken;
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
                info.objectID = typed->m_ObjectID;
                info.equipID = (unsigned short)typed->m_EquipID;
                info.Pad_0x06 = 0;
                info.points = (unsigned int)typed->m_Points;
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
                client->SendServerRemoteObjectCargoUpdate(one, typed->m_ObjectID, vector, typed->m_Flag);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETNUMKILLS): // RS 06bd2c76
            {
                unsigned int one = 1; // passed by reference
                client->SendServerSetNumKills(one,
                    (int)static_cast<const CServerSetNumKillsPacket*>(packet)->m_Value);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETMISSIONSUCCESSES): // RS 06bd2ca0
            {
                unsigned int one = 1; // passed by reference
                client->SendServerSetMissionSuccesses(one,
                    (int)static_cast<const CServerSetMissionSuccessesPacket*>(packet)->m_Value);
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
                    (int)static_cast<CServerSetMissionFailuresPacket*>(packet)->m_Value);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_BURNFUSE): // caseD_41 06bd2cf4: integer copies into a stack record
            {
                const CServerBurnFusePacket* typed = static_cast<CServerBurnFusePacket*>(packet);
                ServerBurnFuseInfo info = {};
                info.sourceID = typed->m_SourceID;
                info.objectID = typed->m_ObjectID;
                info.fuseID = typed->m_FuseID;
                info.subObjID = typed->m_SubObjID;
                std::memcpy(&info.atT, &typed->m_AtT, sizeof(info.atT));
                std::memcpy(&info.lifetime, &typed->m_Lifetime, sizeof(info.lifetime));
                info.lit = typed->m_Lit;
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
                if (!SinglePlayer() && (!RPCFlatFmtStrFits(typed->m_NameA, typed->m_NameASize) ||
                                        !RPCFlatFmtStrFits(typed->m_NameB, typed->m_NameBSize)))
                    break;
                static CSolarCreateInfo createSolarInfo;
                RPCServerCreateObjectRead(&typed->m_Object, &createSolarInfo);
                createSolarInfo.m_Destructible = typed->m_Destructible;
                createSolarInfo.m_MarkedBy = typed->m_MarkedBy;
                if (!SinglePlayer()) {
                    FmtStr nameA;
                    FmtStr nameB;
                    nameA.Unflatten(typed->m_NameA, typed->m_NameASize);
                    nameB.Unflatten(typed->m_NameB, typed->m_NameBSize);
                    Reputation::Vibe::EnsureExists(typed->m_Object.vibeGroupID);
                    Reputation::Vibe::SetName(typed->m_Object.vibeGroupID, nameA, nameB, nullptr);
                    Reputation::Vibe::SetAffiliation(typed->m_Object.vibeGroupID, typed->m_Affiliation, false);
                    Reputation::Vibe::SetAttitudeTowardsPlayer(typed->m_Object.vibeGroupID, typed->m_Attitude);
                }
                client->SendServerCreateSolar(1, createSolarInfo);
                createSolarInfo.CEqObjCreateInfo::Clear();
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SET_STORY_CUE): // caseD_43 06bd2631: the cue id by address
            {
                unsigned int cueID = static_cast<CServerSetStoryCuePacket*>(packet)->m_Value;
                unsigned int one = 1;
                client->SendServerSetStoryCue(one, cueID);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_REQUEST_RETURNED): // caseD_44 06bd1a08: +0x24 zero-, +0x25/+0x26 sign-extended
            {
                const CServerRequestReturnedPacket* typed =
                    static_cast<CServerRequestReturnedPacket*>(packet);
                unsigned int one = 1;
                client->SendServerRequestReturned(one, typed->m_ObjectID,
                    (int)typed->m_RequestType,
                    (int)(signed char)typed->m_Response,
                    (int)(signed char)typed->m_DockPort);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SET_MISSION_MESSAGE): // caseD_45 06bd2713
            {
                CServerSetMissionMessagePacket* typed = static_cast<CServerSetMissionMessagePacket*>(packet);
                // FmtStr::unflatten (Common 0630e010) ignores the block size; a block that does
                // not hold the FmtStr it starts is dropped here (retail reads on past it).
                if (!RPCFlatFmtStrFits(typed->m_TextData, typed->m_TextSize))
                    break;
                SetMissionMessageInfo info;
                info.text.Unflatten(typed->m_TextData, typed->m_TextSize);
                info.type = typed->m_Type;
                unsigned int one = 1;
                client->SendServerSetMissionMessage(one, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_MARKOBJ): // caseD_46 06bd2510: the mark byte zero-extended
            {
                const CServerMarkObjPacket* typed = static_cast<CServerMarkObjPacket*>(packet);
                unsigned int one = 1;
                client->SendServerMarkObj(one, typed->m_ObjectID, (int)typed->m_MarkType);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_CFGINTERFACENOTIFICATION): // caseD_47 06bd253f: the byte normalized to 0/1
            {
                const CServerCfgInterfaceNotificationPacket* typed =
                    static_cast<CServerCfgInterfaceNotificationPacket*>(packet);
                PayloadServerCfgInterfaceNotification info = {};
                info.notifType = typed->m_NotifType;
                info.param = typed->m_Param;
                info.enable = (unsigned char)(typed->m_Enable != 0 ? 1 : 0);
                unsigned int one = 1;
                client->SendServerCfgInterfaceNotification(one, info);
                break;
            }
                        case FLPacketOpcode(FLPACKET_SERVER_SETCOLLISIONGROUPS):
            {
                // SETCOLLISIONGROUPS, caseD_48 06bd3102: the packet's own list (+0x20), no copy.
                CServerSetCollisionGroupsPacket* typed =
                    static_cast<CServerSetCollisionGroupsPacket*>(packet);
                client->SendServerSetCollisionGroups(1, typed->m_Groups);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETHULLSTATUS): // the float's dword pushed as is
            {
                // Bit copy, not an x87 load: retail pushes the packet's dword unchanged.
                float hullStatus;
                std::memcpy(&hullStatus, &static_cast<CSetHullStatusPacket*>(packet)->m_Value, sizeof(hullStatus));
                client->SendServerSetHullStatus(1, hullStatus);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SETGUIDEDTARGET): // caseD_4a 06bd313e: the word zero-extended
            {
                const CServerSetGuidedTargetPacket* typed =
                    static_cast<CServerSetGuidedTargetPacket*>(packet);
                client->SendServerSetGuidedTarget(1, typed->m_GuidedID, typed->m_TargetID,
                    typed->m_TargetSubObjID);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SET_CAMERA): // caseD_4b 06bd2663: the quaternion through x87
            {
                const CServerSetCameraPacket* typed = static_cast<CServerSetCameraPacket*>(packet);
                PayloadServerSetCamera info;
                std::memcpy(&info.position.x, &typed->m_Position.x, sizeof(info.position.x));
                std::memcpy(&info.position.y, &typed->m_Position.y, sizeof(info.position.y));
                std::memcpy(&info.position.z, &typed->m_Position.z, sizeof(info.position.z));
                info.orient.w = typed->m_Orientation.w;
                info.orient.x = typed->m_Orientation.x;
                info.orient.y = typed->m_Orientation.y;
                info.orient.z = typed->m_Orientation.z;
                std::memcpy(&info.fov, &typed->m_Fov, sizeof(info.fov));
                std::memcpy(&info.aspect, &typed->m_Aspect, sizeof(info.aspect));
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
                if (typed->m_Kind != LOAD_HINT_KIND_COSTUME || typed->m_Size > sizeof(Costume))
                    break;
                CCostumeHint* hint = new (std::nothrow) CRPCLocalCostumeHint;
                hint->UnSerialize(typed->m_Data, typed->m_Size);
                if (hint->m_Cost.m_AccessoryCount > RPC_COSTUME_ACCESSORY_SLOTS) {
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
                std::memcpy(&info, &typed->m_Directive, sizeof(info));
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
                std::memcpy(&local, &typed->m_Body, sizeof(Costume));
                float duration;
                duration = typed->m_Duration;
                client->SendServerSendComm(1, typed->m_SenderID, typed->m_ReceiverID, typed->m_VoiceID,
                    local, typed->m_CaptionIDs, typed->m_TextIDs,
                    (int)typed->m_TextCount, typed->m_PermutationIDs, duration, false);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_USE_ITEM): // caseD_51 06bd1f67: a stack PayloadServerUseItem
            {
                const CServerUseItemPacket* typed = static_cast<CServerUseItemPacket*>(packet);
                PayloadServerUseItem info;
                info.objectID = typed->m_ObjectID;
                info.equipID = typed->m_EquipID;
                info.count = typed->m_Count;
                client->SendServerUseItem(1, info);
                break;
            }
                        case FLPacketOpcode(FLPACKET_SERVER_PLAYERLIST):
            {
                // PLAYERLIST, caseD_52 06bd31f2: any other m_Kind does nothing.
                const CServerPlayerListPacket* typed =
                    static_cast<CServerPlayerListPacket*>(packet);
                if (typed->m_Kind == PLAYER_LIST_KIND_CLEAR) {
                    client->SendServerPlayerListClear(1);
                    break;
                }
                if (typed->m_Kind == PLAYER_LIST_KIND_ENTRY) {
                    // Retail passes the name even when the wire carried none (count 0, m_Name
                    // null), and the game runs wcslen on it. The port skips such an entry.
                    if (typed->m_Name != nullptr) {
                        client->SendServerPlayerListAdd(1, typed->m_Name, typed->m_PlayerID,
                            typed->m_AlreadyPresent != 0);
                    }
                    break;
                }
                if (typed->m_Kind == PLAYER_LIST_KIND_DROP) {
                    client->SendServerPlayerListRemove(1, typed->m_PlayerID);
                    break;
                }
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_FORMATION_UPDATE): // caseD_53 06bd142f: m_Offset via x87
            {
                const CServerFormationUpdatePacket* typed =
                    static_cast<CServerFormationUpdatePacket*>(packet);
                Vector local;
                local.x = typed->m_Offset.x;
                local.y = typed->m_Offset.y;
                local.z = typed->m_Offset.z;
                client->SendServerFormationUpdate(1, typed->m_LeaderID, local);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_MISCOBJUPDATE): // caseD_54 06bd325d
            {
                // m_Flags is re-read from the packet for every test except the 0x01 / 0x04 pair,
                // which tests one snapshot. The text and the vector go by address into the
                // packet; the word +0x2c zero-extended.
                CServerMiscObjUpdatePacket* typed = static_cast<CServerMiscObjUpdatePacket*>(packet);
                if ((typed->m_Flags & MISC_OBJ_UPDATE_FLAG_AFFILIATION) != 0) {
                    client->SendServerMiscObjUpdateAffiliation(1, typed->m_ObjectID, typed->m_Affiliation);
                }
                const unsigned short snapshot = typed->m_Flags;
                if ((snapshot & MISC_OBJ_UPDATE_FLAG_GROUP_ID) != 0) {
                    if ((snapshot & MISC_OBJ_UPDATE_FLAG_PLAYER_ID) != 0) {
                        client->SendServerMiscObjUpdatePlayerGroup(1, typed->m_PlayerID, typed->m_GroupID);
                    } else {
                        client->SendServerMiscObjUpdateObjectGroup(1, typed->m_ObjectID, typed->m_GroupID);
                    }
                }
                if ((typed->m_Flags & MISC_OBJ_UPDATE_FLAG_MISSION) != 0) {
                    client->SendServerMiscObjUpdateMission(1, typed->m_MissionID, typed->m_MissionSetBy);
                }
                if ((typed->m_Flags & MISC_OBJ_UPDATE_FLAG_TEXT) != 0) {
                    client->SendServerMiscObjUpdateMotd(1, typed->m_Text);
                }
                if ((typed->m_Flags & MISC_OBJ_UPDATE_FLAG_RANK) != 0) {
                    client->SendServerMiscObjUpdateRank(1, typed->m_PlayerID, (int)typed->m_Rank);
                }
                if ((typed->m_Flags & MISC_OBJ_UPDATE_FLAG_SYSTEM_ID) != 0) {
                    client->SendServerMiscObjUpdateSystem(1, typed->m_PlayerID, typed->m_SystemID);
                }
                if ((typed->m_Flags & MISC_OBJ_UPDATE_FLAG_IDS) != 0) {
                    client->SendServerMiscObjUpdateFormation(1, typed->m_IDs);
                }
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_OBJECTCARGOUPDATE): // caseD_55 06bd2bad: Common EquipDesc setters
            {
                const CServerObjectCargoUpdatePacket* typed =
                    static_cast<CServerObjectCargoUpdatePacket*>(packet);
                EquipDesc desc;
                desc.SetID(typed->m_EquipID);
                desc.SetArchID(typed->m_ArchID);
                desc.SetCount((int)typed->m_Count);
                desc.SetStatus(typed->m_Status);
                desc.MakeInternal();
                desc.SetEquipped(0);
                desc.m_Mission = (typed->m_Mission != 0);
                unsigned int one = 1;
                client->SendServerObjectCargoUpdate(one, typed->m_ObjectID, desc);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SENDNNMESSAGE):
            {
                client->SendServerSendNNMessage(1, static_cast<CServerSendNNMessagePacket*>(packet)->m_Value);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_SET_MUSIC): // caseD_57 06bd1462
            {
                const CServerSetMusicPacket* typed = static_cast<CServerSetMusicPacket*>(packet);
                // Bit copy, not an x87 load: retail pushes the packet's dword unchanged.
                float fade;
                std::memcpy(&fade, &typed->m_Fade, sizeof(fade));
                // The wire byte as the bool: the callee keeps one byte (rpclocal 06d8c6ad),
                // so only values above 1 would differ.
                client->SendServerSetMusic(1, typed->m_SpaceMusic, typed->m_DangerMusic, typed->m_BattleMusic,
                    typed->m_OverrideMusic, typed->m_NoLoop != 0, fade);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_CANCEL_MUSIC):
            {
                client->SendServerCancelMusic(1);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_PLAY_SOUND_EFFECT):
            {
                client->SendServerPlaySoundEffect(1, static_cast<CServerPlaySoundEffectPacket*>(packet)->m_Value);
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY): // caseD_5a 06bd2aea: the byte zero-extended
            {
                client->SendServerGFMissionVendorWhyEmpty(1, (unsigned int)(
                    static_cast<CServerGFMissionVendorWhyEmptyPacket*>(packet)->m_Value));
                break;
            }
            case FLPacketOpcode(FLPACKET_SERVER_MISSIONSAVEA): // caseD_5b 06bd2a40
            {
                client->SendServerMissionSaveA(1, static_cast<CServerMissionSaveAPacket*>(packet)->m_Value);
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
                info.objectID = wire->m_ObjectID;
                info.orientation = wire->m_Orientation;
                info.position = wire->m_Position;
                // 06bd3b9a: retail moves both floats through the x87 stack.
                info.timestamp = wire->m_UpdateTime;
                info.throttle = wire->m_Throttle;
                info.state = wire->m_State;
                client->SendCommonUpdateObject(1, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_FIREWEAPON):
            {
                const CFireWeaponPacket* wire = static_cast<const CFireWeaponPacket*>(packet);
                FireWeaponInfo info;
                info.objectID = wire->m_ObjectID;
                info.targetPos = wire->m_TargetPos;
                info.hardpoints = wire->m_Hardpoints;
                client->SendCommonFireWeapon(1, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_SETTARGET):
            {
                const CSetTargetPacket* wire = static_cast<const CSetTargetPacket*>(packet);
                SetTargetInfo info;
                info.objectID = wire->m_ObjectID;
                info.subObjID = wire->m_SubObjID;
                info.targetObjectID = wire->m_TargetID;
                info.targetSubObjID = wire->m_TargetSubObjID;
                client->SendCommonSetTarget(1, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_CHATMSG):
            {
                const CChatMsgPacket* wire = static_cast<const CChatMsgPacket*>(packet);
                g_GameChatClient->SendCommonChatMsg(ChatID(1), ChatID(wire->m_SenderID), wire->m_DataSize,
                    wire->m_Data);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_ACTIVATEEQUIP):
            {
                const CActivateEquipPacket* wire = static_cast<const CActivateEquipPacket*>(packet);
                ActivateEquipInfo info;
                info.objectID = wire->m_ObjectID;
                info.equipID = wire->m_EquipID;
                info.activate = (wire->m_Active != 0);
                client->SendCommonActivateEquip(1, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_ACTIVATECRUISE):
            {
                const CActivateCruisePacket* wire = static_cast<const CActivateCruisePacket*>(packet);
                ActivateCruiseInfo info;
                info.objectID = wire->m_ObjectID;
                info.activate = (wire->m_Active != 0);
                info.disruptCruise = (wire->m_DisruptCruise != 0);
                client->SendCommonActivateCruise(1, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_GOTRADELANE):
            {
                const CGoTradeLanePacket* wire = static_cast<const CGoTradeLanePacket*>(packet);
                GoTradelaneInfo info;
                info.objectID = wire->m_ObjectID;
                info.tradelaneRing1 = wire->m_TradelaneRing1;
                info.tradelaneRing2 = wire->m_TradelaneRing2;
                info.midLane = (wire->m_MidLane != 0);
                client->SendCommonGoTradeLane(1, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_STOPTRADELANE):
            {
                const CStopTradeLanePacket* wire = static_cast<const CStopTradeLanePacket*>(packet);
                client->SendCommonStopTradeLane(1, wire->m_ShipID, wire->m_TradeLaneRing1, wire->m_TradeLaneRing2);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_SET_WEAPON_GROUP):
            {
                const CSetWeaponGroupPacket* wire = static_cast<const CSetWeaponGroupPacket*>(packet);
                client->SendCommonSetWeaponGroup(1, wire->m_Data, wire->m_DataSize);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_PLAYER_TRADE):
            {
                const CPlayerTradePacket* wire = static_cast<const CPlayerTradePacket*>(packet);
                switch (wire->m_Action)
                {
                    case PLAYER_TRADE_INITIATE_TRADE:
                        client->SendCommonPlayerTradeInitiateTrade(1, wire->m_TargetPlayer);
                        break;
                    case PLAYER_TRADE_TERMINATE_TRADE:
                        client->SendCommonPlayerTradeTerminateTrade(1, wire->m_Reason);
                        break;
                    case PLAYER_TRADE_SET_TRADE_MONEY:
                        client->SendCommonPlayerTradeSetTradeMoney(1, wire->m_TargetPlayer,
                            (unsigned long)wire->m_Money);
                        break;
                    case PLAYER_TRADE_ADD_TRADE_EQUIP:
                    {
                        EquipDesc equip;
                        equip.SetArchID(wire->m_EquipArchID);
                        equip.SetCount(wire->m_EquipCount);
                        equip.SetStatus(wire->m_EquipHealth);
                        equip.SetID(wire->m_EquipID);
                        client->SendCommonPlayerTradeAddTradeEquip(1, wire->m_TargetPlayer, equip);
                        break;
                    }
                    case PLAYER_TRADE_DEL_TRADE_EQUIP:
                    {
                        EquipDesc equip;
                        equip.SetArchID(wire->m_EquipArchID);
                        equip.SetCount(wire->m_EquipCount);
                        equip.SetID(wire->m_EquipID);
                        client->SendCommonPlayerTradeDelTradeEquip(1, wire->m_TargetPlayer, equip);
                        break;
                    }
                    case PLAYER_TRADE_REQUEST_TRADE:
                        client->SendCommonPlayerTradeRequestTrade(1, wire->m_TargetPlayer);
                        break;
                    case PLAYER_TRADE_ACCEPT_TRADE:
                        // The wire byte as the bool: the callee keeps one byte (rpclocal
                        // 06d8b963), so only values above 1 would differ.
                        client->SendCommonPlayerTradeAcceptTrade(1, wire->m_TargetPlayer, wire->m_Accepted != 0);
                        break;
                    case PLAYER_TRADE_STOP_TRADE_REQUEST:
                        client->SendCommonPlayerTradeStopTradeRequest(1, wire->m_TargetPlayer);
                        break;
                }
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_SET_VISITED_STATE):
            {
                const CSetVisitedStatePacket* wire = static_cast<const CSetVisitedStatePacket*>(packet);
                client->SendCommonSetVisitedState(1, wire->m_Data, wire->m_DataSize);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_JETTISONCARGO):
            {
                const CJettisonCargoPacket* wire = static_cast<const CJettisonCargoPacket*>(packet);
                JettisonCargoInfo info;
                info.objectID = wire->m_ObjectID;
                info.itemID = wire->m_ItemID;
                info.count = wire->m_Count;
                client->SendCommonJettisonCargo(1, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_ACTIVATETHRUSTERS):
            {
                const CActivateThrustersPacket* wire = static_cast<const CActivateThrustersPacket*>(packet);
                ActivateThrustersInfo info;
                info.objectID = wire->m_ObjectID;
                info.activate = (wire->m_Active != 0);
                client->SendCommonActivateThrusters(1, info);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_REQUEST_BEST_PATH):
            {
                const CRequestBestPathPacket* wire = static_cast<const CRequestBestPathPacket*>(packet);
                client->SendCommonRequestBestPath(1, wire->m_Data, wire->m_DataSize);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_REQUEST_GROUP_POSITIONS):
            {
                const CRequestGroupPositionsPacket* wire = static_cast<const CRequestGroupPositionsPacket*>(packet);
                client->SendCommonRequestGroupPositions(1, wire->m_Data, wire->m_DataSize);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_REQUEST_PLAYER_STATS):
            {
                const CRequestPlayerStatsPacket* wire = static_cast<const CRequestPlayerStatsPacket*>(packet);
                client->SendCommonRequestPlayerStats(1, wire->m_Data, wire->m_DataSize);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_SET_MISSION_LOG):
            {
                const CSetMissionLogPacket* wire = static_cast<const CSetMissionLogPacket*>(packet);
                client->SendCommonSetMissionLog(1, wire->m_Data, wire->m_DataSize);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_REQUEST_RANK_LEVEL):
            {
                const CRequestRankLevelPacket* wire = static_cast<const CRequestRankLevelPacket*>(packet);
                client->SendCommonRequestRankLevel(1, wire->m_Data, wire->m_DataSize);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_POP_UP_DIALOG):
            {
                const CPopUpDialogPacket* wire = static_cast<const CPopUpDialogPacket*>(packet);
                // FmtStr::unflatten (Common 0630e010) ignores the block size; a block that does
                // not hold the FmtStr it starts is dropped here (retail reads on past it).
                if (!RPCFlatFmtStrFits(wire->m_TitleData, wire->m_TitleSize) ||
                    !RPCFlatFmtStrFits(wire->m_TextData, wire->m_TextSize))
                    break;
                FmtStr textA;
                FmtStr textB;
                textA.Unflatten(wire->m_TitleData, wire->m_TitleSize);
                textB.Unflatten(wire->m_TextData, wire->m_TextSize);
                client->SendCommonPopUpDialog(1, textA, textB, wire->m_Buttons);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_SET_INTERFACE_STATE):
            {
                const CSetInterfaceStatePacket* wire = static_cast<const CSetInterfaceStatePacket*>(packet);
                client->SendCommonSetInterfaceState(1, wire->m_Data, wire->m_DataSize);
                break;
            }
            case FLPacketOpcode(FLPACKET_COMMON_TRACTOROBJECTS):
            {
                const CTractorObjectsPacket* wire = static_cast<const CTractorObjectsPacket*>(packet);
                TractorObjectsInfo info;
                info.objectID = wire->m_ObjectID;
                info.tractorEquipID = wire->m_TractorEquipID;
                info.targetIDs = wire->m_TargetIDs;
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
