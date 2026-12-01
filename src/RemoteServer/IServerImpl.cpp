// RemoteServer's IServerImpl, the IServer the game calls to talk to a remote server: each method
// serializes its arguments into a common or client packet and sends it. Also the packet
// dispatch for received data.
//
// Retail: RemoteServer.dll, class IServerImpl.

#define RPCLOCAL_EXPORTS
#include <windows.h>
#include "../include/rpc_iserver.h"
#define GetChatClientInterface NetworkGetChatClientInterface
#define GetChatServerInterface NetworkGetChatServerInterface
#include "../include/network.h"
#undef GetChatClientInterface
#undef GetChatServerInterface
#include "../include/rpc_packet.h"
#include "../RemoteCommon/remote_packet_codecs.h"
#include "../RemoteCommon/remote_server_channel_codecs.h"
#include "../include/common_goods.h"
#include <string.h>
#include <cwchar>
#include <new>

namespace
{
    CPacketFactory* g_RemotePacketFactory = nullptr;
}

// 06be12a0: access alone does not register any packet types or add a reference.
CPacketFactory* RPCGetRemotePacketFactory()
{
    if (g_RemotePacketFactory == nullptr) {
        g_RemotePacketFactory = new (std::nothrow) CPacketFactory;
    }
    return g_RemotePacketFactory;
}

// Retail remoteserver.dll ??0IServerImpl@@QAE@XZ (.text:06bd11b0); m_PacketFactory (+0x8) starts null.
IServerImpl::IServerImpl() : m_PacketFactory(nullptr) {}
IServerImpl::IServerImpl(const IServerImpl& other) { m_PacketFactory = other.m_PacketFactory; }
IServerImpl& IServerImpl::operator=(const IServerImpl& other) { m_PacketFactory = other.m_PacketFactory; return *this; }
void IServerImpl::GetServerStats(ServerStats& stats) {}
void IServerImpl::HandlePacket(CDAPacket* packet) {
    extern void RPCHandleIncomingPacket(unsigned int, CDAPacket*);
    CDAPacket* wire = reinterpret_cast<CDAPacket*>(packet);
    RPCHandleIncomingPacket(1, wire);
    wire->Release();
}

CRPCRefObject::~CRPCRefObject() {}
unsigned int CRPCRefObject::Release() {
    if (m_UsageCount != 0 && --m_UsageCount == 0) {
        delete this;
        return 0;
    }
    return m_UsageCount;
}
CPacketFactory::CPacketFactory()
{
    // 06be1357: inside the construction EH region, as in retail.
    RPCServerBuildHardpointDictionary();
}
CPacketFactory::~CPacketFactory() {
    for (std::map<unsigned int, PacketTypeInfo*>::iterator it = m_Types.begin(); it != m_Types.end(); ++it) {
        delete it->second;
    }
}

// 06bd9cd0 (no Ghidra function; LAB_06bd98a0 tail-jumps here). Retail skips only the 2-byte id
// of a packet that fails Allocate or Decode (06bd9d1d, 06bd9d2f JNE 06bd9d47) and leaks a
// packet whose Decode failed, then reads the rest of its body as ids. The wire carries no
// packet length, so the port keeps the skip only for an id it has no type for: a client packet
// id, a failed decode and a decode that reports more bytes than were left end the block, and
// a packet that failed is released.
void RPCDecodeReceivedPackets(IServerImpl* server, const unsigned char* data, unsigned int size) {
    const unsigned char* cursor = data;
    unsigned int remaining = size;

    while (remaining >= 2) {
        unsigned short packetID = *(const unsigned short*)cursor;
        unsigned int channel = packetID >> 8;
        unsigned int opcode = packetID & 0xff;

        cursor += 2;
        remaining -= 2;

        // Only a client sends client packets: RemoteClient allocates none for sending.
        // Retail decodes them here and HandlePacket then ignores them; the port refuses them
        // before Allocate.
        if (channel == PACKET_CHANNEL_CLIENT)
            return;
        CDAPacket* packet = nullptr;
        if (!server->m_PacketFactory || server->m_PacketFactory->Allocate(channel, opcode, &packet) != 0)
            continue;
        unsigned int bytesRead = 0;
        if (packet->Decode(cursor, remaining, &bytesRead) != 0 || bytesRead > remaining) {
            packet->Release();
            return;
        }
        cursor += bytesRead;
        remaining -= bytesRead;
        server->HandlePacket(packet->AsRaw());
    }
}

// Retail remoteserver.dll FUN_06be1750, the same body as rpclocal's FUN_06d96300
// (src/rpclocal/rpc_transport.cpp). The base constructor leaves m_PacketFactory null; the
// concrete network Server's Startup creates it and installs the packet registries.
int CPacketFactory::Allocate(unsigned int channel, unsigned int opcode, CDAPacket** outPacket)
{
    if (outPacket == nullptr) {
        return PACKET_ALLOCATE_NULL_OUT;
    }
    const unsigned int packetID = ((channel & 0xffffu) << 16) | (opcode & 0xffffu);
    std::map<unsigned int, PacketTypeInfo*>::const_iterator it = m_Types.find(packetID);
    if (it == m_Types.end()) {
        return PACKET_ALLOCATE_UNKNOWN_TYPE;
    }
    return it->second->factory(outPacket);
}

// 06bd8140. The packet owns its copy of all hardpoint IDs.
void IServerImpl::FireWeapon(unsigned int playerID, const XFireWeaponInfo& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_FIREWEAPON), &packet) != 0)
        return;
    CFireWeaponPacket* typedPacket = static_cast<CFireWeaponPacket*>(packet);
    typedPacket->m_ObjectID = info.ObjectId;
    typedPacket->m_TargetPos = info.TargetPos;
    typedPacket->m_Hardpoints = info.Hardpoints;
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::ActivateEquip(unsigned int playerID, const XActivateEquip& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_ACTIVATEEQUIP), &packet) != 0)
        return;
    CActivateEquipPacket* typedPacket = static_cast<CActivateEquipPacket*>(packet);
    typedPacket->m_ObjectID = info.ObjectId;
    typedPacket->m_EquipID = info.EquipId;
    typedPacket->m_Active = info.bActivate;
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::ActivateCruise(unsigned int playerID, const XActivateCruise& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_ACTIVATECRUISE), &packet) != 0)
        return;
    CActivateCruisePacket* typedPacket = static_cast<CActivateCruisePacket*>(packet);
    typedPacket->m_ObjectID = info.ObjectId;
    typedPacket->m_Active = info.bActivate;
    typedPacket->m_DisruptCruise = info.bDisruptCruise;
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::ActivateThrusters(unsigned int playerID, const XActivateThrusters& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_ACTIVATETHRUSTERS), &packet) != 0)
        return;
    CActivateThrustersPacket* typedPacket = static_cast<CActivateThrustersPacket*>(packet);
    typedPacket->m_ObjectID = info.ObjectId;
    typedPacket->m_Active = info.bActivate;
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::SetTarget(unsigned int playerID, const XSetTarget& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SETTARGET), &packet) != 0)
        return;
    CSetTargetPacket* typedPacket = static_cast<CSetTargetPacket*>(packet);
    typedPacket->m_ObjectID = info.ObjectId;
    typedPacket->m_TargetID = info.TargetObjectId;
    typedPacket->m_SubObjID = info.SubObjId;
    typedPacket->m_TargetSubObjID = info.TargetSubObjId;
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::TractorObjects(unsigned int playerID, const XTractorObjects& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_TRACTOROBJECTS), &packet) != 0)
        return;
    CTractorObjectsPacket* typedPacket = static_cast<CTractorObjectsPacket*>(packet);
    typedPacket->m_ObjectID = info.ObjectId;
    typedPacket->m_TractorEquipID = info.TractorEquipId;
    typedPacket->m_TargetIDs = info.TargetIds;
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::GoTradelane(unsigned int playerID, const XGoTradelane& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_GOTRADELANE), &packet) != 0)
        return;
    CGoTradeLanePacket* typedPacket = static_cast<CGoTradeLanePacket*>(packet);
    typedPacket->m_ObjectID = info.ObjectId;
    typedPacket->m_TradelaneRing1 = info.TradelaneRing1;
    typedPacket->m_TradelaneRing2 = info.TradelaneRing2;
    typedPacket->m_MidLane = info.bMidLane;
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::StopTradelane(unsigned int sessionID, unsigned int shipID, unsigned int tradelaneRing1, unsigned int tradelaneRing2) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_STOPTRADELANE), &packet) != 0)
        return;
    CStopTradeLanePacket* typedPacket = static_cast<CStopTradeLanePacket*>(packet);
    typedPacket->m_ShipID = shipID;
    typedPacket->m_TradeLaneRing1 = tradelaneRing1;
    typedPacket->m_TradeLaneRing2 = tradelaneRing2;
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::JettisonCargo(unsigned int playerID, const XJettisonCargo& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_JETTISONCARGO), &packet) != 0)
        return;
    CJettisonCargoPacket* typedPacket = static_cast<CJettisonCargoPacket*>(packet);
    typedPacket->m_ObjectID = info.ObjectId;
    typedPacket->m_ItemID = info.ItemId;
    typedPacket->m_Count = info.Count;
    this->PushToServer(packet->AsRaw());
}

bool IServerImpl::Startup(const SStartupInfo& info) {
    return false;
}

void IServerImpl::Shutdown() {
}

int IServerImpl::Update() {
    return 1;
}

void IServerImpl::ElapseTime(float dt) {
}

void IServerImpl::SetActiveConnection(EFLConnection conn) {
}

// 06bd9df0: the exported base answers true without reading either connection.
bool IServerImpl::SwapConnections(EFLConnection connA, EFLConnection connB) {
    return true;
}

void IServerImpl::Connect(const char* serverName, unsigned short* password) {
}

void IServerImpl::DisConnect(unsigned int sessionID, EFLConnection type) {
}

void IServerImpl::OnConnect(unsigned int sessionID) {
}

void IServerImpl::Login(const SLoginInfo& info, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_LOGIN), &packet) != 0)
        return;
    CClientLoginPacket* typedPacket = static_cast<CClientLoginPacket*>(packet);
    std::wcscpy(typedPacket->m_AccountName, info.AccountName);
    std::wcscpy(typedPacket->m_Password, info.Password);
    typedPacket->m_CreateFlag = static_cast<unsigned char>(info.CreateFlag);
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::CharacterInfoReq(unsigned int sessionID, bool sendEmpty) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQUESTCHARINFO), &packet) == 0) {
        this->PushToServer(packet->AsRaw());
    }
}

void IServerImpl::CharacterSelect(const CHARACTER_ID& charID, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_SELECTCHARACTER), &packet) == 0) {
        CSelectCharacterPacket* typedPacket = static_cast<CSelectCharacterPacket*>(packet);
        typedPacket->m_CharacterID = charID;
        this->PushToServer(packet->AsRaw());
    }
}

void IServerImpl::NewCharacterInfoReq(unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQUESTNEWCHARINFO), &packet) == 0) {
        this->PushToServer(packet->AsRaw());
    }
}

void IServerImpl::CreateNewCharacter(const SCreateCharacterInfo& info, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_CREATENEWCHAR), &packet) != 0)
        return;
    wchar_t name[64];
    std::wcsncpy(name, info.Name, 64);
    const unsigned int factionID = info.FactionId;
    const unsigned int baseID = info.BaseId;
    const unsigned int packageID = info.PackageId;
    const unsigned int pilotID = info.PilotId;
    name[63] = L'\0';
    CCreateNewCharacterPacket* typedPacket = static_cast<CCreateNewCharacterPacket*>(packet);
    memcpy(typedPacket->m_Name, name, sizeof(name));
    typedPacket->m_FactionID = factionID;
    typedPacket->m_BaseID = baseID;
    typedPacket->m_PackageID = packageID;
    typedPacket->m_PilotID = pilotID;
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::DestroyCharacter(const CHARACTER_ID& charID, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_DESTROYCHAR), &packet) == 0) {
        CDestroyCharacterPacket* typedPacket = static_cast<CDestroyCharacterPacket*>(packet);
        typedPacket->m_CharacterID = charID;
        this->PushToServer(packet->AsRaw());
    }
}

void IServerImpl::CharacterSkipAutosave(unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_SKIP_AUTOSAVE), &packet) == 0) {
        this->PushToServer(packet->AsRaw());
    }
}

void IServerImpl::ReqShipArch(unsigned int archID, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQSHIPARCH), &packet) == 0) {
        CRequestShipArchPacket* typedPacket = static_cast<CRequestShipArchPacket*>(packet);
        typedPacket->m_Value = archID;
        this->PushToServer(packet->AsRaw());
    }
}

void IServerImpl::ReqHullStatus(float hullStatus, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQHULLSTATUS), &packet) != 0)
        return;
    CRequestHullStatusPacket* typedPacket = static_cast<CRequestHullStatusPacket*>(packet);
    float* destination = &typedPacket->m_Value;
    __asm {
        fld hullStatus
        mov eax, destination
        fstp dword ptr [eax]
    }
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::ReqCollisionGroups(const std::list<CollisionGroupDesc>& groups, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQCOLLISIONGROUPS), &packet) == 0) {
        CRequestCollisionGroupsPacket* typedPacket = static_cast<CRequestCollisionGroupsPacket*>(packet);
        typedPacket->m_Groups = groups;
        this->PushToServer(packet->AsRaw());
    }
}

void IServerImpl::ReqEquipment(const EquipDescList& equipment, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQEQUIPMENT), &packet) == 0) {
        CRPCServerEquipHandle records;
        const std::list<EquipDesc>::const_iterator end = equipment.Items.end();
        for (std::list<EquipDesc>::const_iterator it = equipment.Items.begin(); it != end; ++it) {
            const EquipDesc& desc = *it;
            // The null test only skips the zero stores; a failed allocation is written through,
            // as in retail (06bd736a).
            RPCServerEquipRecord* record = static_cast<RPCServerEquipRecord*>(
                ::operator new(sizeof(RPCServerEquipRecord), std::nothrow));
            if (record != nullptr) {
                record->archID = 0;
                record->count = 0;
                std::memset(&record->health, 0, 4u);
                record->id = 0;
                record->equipped = 0;
                record->mission = 0;
                record->hardpointSize = 0;
                record->hardpoint = nullptr;
            }
            record->archID = desc.ArchId;
            record->count = desc.Count;
            std::memcpy(&record->health, &desc.Health, 4u);
            record->id = desc.Id;
            record->equipped = desc.bEquipped;
            if (!desc.is_internal()) {
                const unsigned int length = static_cast<unsigned int>(std::strlen(desc.Hardpoint)) + 1u;
                record->hardpointSize = static_cast<unsigned short>(length);
                record->hardpoint = static_cast<char*>(
                    ::operator new(record->hardpointSize, std::nothrow));
                std::strcpy(record->hardpoint, desc.Hardpoint);
            }
            records.PushBack(record);
        }
        CRequestEquipmentPacket* typedPacket = static_cast<CRequestEquipmentPacket*>(packet);
        typedPacket->AssignEquipment(records);
        this->PushToServer(packet->AsRaw());
    }
}

void IServerImpl::ReqCargo(const EquipDescList& cargo, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQCARGO), &packet) == 0) {
        CRPCServerEquipHandle records;
        const std::list<EquipDesc>::const_iterator end = cargo.Items.end();
        for (std::list<EquipDesc>::const_iterator it = cargo.Items.begin(); it != end; ++it) {
            const EquipDesc& desc = *it;
            // The null test only skips the zero stores; a failed allocation is written through,
            // as in retail (06bd74ba).
            RPCServerEquipRecord* record = static_cast<RPCServerEquipRecord*>(
                ::operator new(sizeof(RPCServerEquipRecord), std::nothrow));
            if (record != nullptr) {
                record->archID = 0;
                record->count = 0;
                std::memset(&record->health, 0, 4u);
                record->id = 0;
                record->equipped = 0;
                record->mission = 0;
                record->hardpointSize = 0;
                record->hardpoint = nullptr;
            }
            record->archID = desc.ArchId;
            record->count = desc.Count;
            std::memcpy(&record->health, &desc.Health, 4u);
            record->id = desc.Id;
            record->equipped = desc.bEquipped;
            if (!desc.is_internal()) {
                const unsigned int length = static_cast<unsigned int>(std::strlen(desc.Hardpoint)) + 1u;
                record->hardpointSize = static_cast<unsigned short>(length);
                record->hardpoint = static_cast<char*>(
                    ::operator new(record->hardpointSize, std::nothrow));
                std::strcpy(record->hardpoint, desc.Hardpoint);
            }
            records.PushBack(record);
        }
        CRequestCargoPacket* typedPacket = static_cast<CRequestCargoPacket*>(packet);
        typedPacket->AssignEquipment(records);
        this->PushToServer(packet->AsRaw());
    }
}

void IServerImpl::ReqAddItem(unsigned int archID, const char* hardpoint, int count, float health, unsigned char mounted, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQADDITEM), &packet) != 0)
        return;
    CRequestAddItemPacket* typedPacket = static_cast<CRequestAddItemPacket*>(packet);
    unsigned int* archDestination = &typedPacket->m_ArchID;
    int* countDestination = &typedPacket->m_Count;
    float* healthDestination = &typedPacket->m_Health;
    unsigned char mountedByte;
    // 06bd75bd: the float load precedes both integer stores; the float store follows them.
    __asm {
        fld health
        mov eax, archID
        mov edx, archDestination
        mov dword ptr [edx], eax
        mov eax, count
        mov edx, countDestination
        mov dword ptr [edx], eax
        mov al, byte ptr mounted
        mov mountedByte, al
        mov edx, healthDestination
        fstp dword ptr [edx]
    }
    typedPacket->m_Mounted = mountedByte;
    typedPacket->CopyHardpoint(hardpoint, static_cast<unsigned int>(strlen(hardpoint) + 1u));
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::ReqRemoveItem(unsigned short equipID, int count, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQREMOVEITEM), &packet) != 0)
        return;
    CRequestRemoveItemPacket* typedPacket = static_cast<CRequestRemoveItemPacket*>(packet);
    typedPacket->m_EquipID = equipID;
    typedPacket->m_Count = count;
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::ReqModifyItem(unsigned short equipID, const char* hardpoint, int count, float health, unsigned char mounted, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQMODIFYITEM), &packet) != 0)
        return;
    CRequestModifyItemPacket* typedPacket = static_cast<CRequestModifyItemPacket*>(packet);
    unsigned int* equipDestination = &typedPacket->m_EquipID;
    int* countDestination = &typedPacket->m_Count;
    float* healthDestination = &typedPacket->m_Health;
    unsigned char mountedByte;
    // 06bd768d: as in ReqAddItem, the integer stores sit between the float load and store.
    __asm {
        fld health
        movzx eax, equipID
        mov edx, equipDestination
        mov dword ptr [edx], eax
        mov eax, count
        mov edx, countDestination
        mov dword ptr [edx], eax
        mov al, byte ptr mounted
        mov mountedByte, al
        mov edx, healthDestination
        fstp dword ptr [edx]
    }
    typedPacket->m_Mounted = mountedByte;
    typedPacket->CopyHardpoint(hardpoint, static_cast<unsigned int>(strlen(hardpoint) + 1u));
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::ReqSetCash(int cash, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQSETCASH), &packet) == 0) {
        CRequestSetCashPacket* typedPacket = static_cast<CRequestSetCashPacket*>(packet);
        typedPacket->m_Value = cash;
        this->PushToServer(packet->AsRaw());
    }
}

void IServerImpl::ReqChangeCash(int delta, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQCHANGECASH), &packet) == 0) {
        CRequestChangeCashPacket* typedPacket = static_cast<CRequestChangeCashPacket*>(packet);
        typedPacket->m_Value = delta;
        this->PushToServer(packet->AsRaw());
    }
}

void IServerImpl::BaseEnter(unsigned int baseID, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_ENTERBASE), &packet) == 0) {
        CEnterBasePacket* typedPacket = static_cast<CEnterBasePacket*>(packet);
        typedPacket->m_Value = baseID;
        this->PushToServer(packet->AsRaw());
    }
}

void IServerImpl::BaseExit(unsigned int baseID, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_EXITBASE), &packet) == 0) {
        CExitBasePacket* typedPacket = static_cast<CExitBasePacket*>(packet);
        typedPacket->m_Value = baseID;
        this->PushToServer(packet->AsRaw());
    }
}

void IServerImpl::LocationEnter(unsigned int locationID, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_ENTERLOCATION), &packet) == 0) {
        CEnterLocationPacket* typedPacket = static_cast<CEnterLocationPacket*>(packet);
        typedPacket->m_Value = locationID;
        this->PushToServer(packet->AsRaw());
    }
}

void IServerImpl::LocationExit(unsigned int locationID, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_EXITLOCATION), &packet) == 0) {
        CExitLocationPacket* typedPacket = static_cast<CExitLocationPacket*>(packet);
        typedPacket->m_Value = locationID;
        this->PushToServer(packet->AsRaw());
    }
}

void IServerImpl::BaseInfoRequest(unsigned int baseID, unsigned int sessionID, bool full) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQUESTBASEINFO), &packet) != 0)
        return;
    CRequestBaseInfoPacket* typedPacket = static_cast<CRequestBaseInfoPacket*>(packet);
    typedPacket->m_ID = baseID;
    memcpy(&typedPacket->m_Full, &full, 1u);
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::LocationInfoRequest(unsigned int locationID, unsigned int sessionID, bool full) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQUESTLOCATIONINFO), &packet) != 0)
        return;
    CRequestLocationInfoPacket* typedPacket = static_cast<CRequestLocationInfoPacket*>(packet);
    typedPacket->m_ID = locationID;
    memcpy(&typedPacket->m_Full, &full, 1u);
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::GFObjSelect(unsigned int objectID, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_GFSELECTOBJECT), &packet) == 0) {
        CGFSelectObjectPacket* typedPacket = static_cast<CGFSelectObjectPacket*>(packet);
        typedPacket->m_Value = objectID;
        this->PushToServer(packet->AsRaw());
    }
}

void IServerImpl::GFGoodVaporized(const SGFGoodVaporizedInfo& info, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_GFGOODVAPORIZED), &packet) != 0)
        return;
    CGFGoodVaporizedPacket* typedPacket = static_cast<CGFGoodVaporizedPacket*>(packet);
    typedPacket->Field_0x00 = info.Field_0x00;
    typedPacket->Field_0x04 = info.Field_0x04;
    typedPacket->Field_0x08 = info.Field_0x08;
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::MissionResponse(unsigned int offerID, unsigned long offerKind, unsigned char accepted, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_MISSIONRESPONSE), &packet) != 0)
        return;
    CMissionResponsePacket* typedPacket = static_cast<CMissionResponsePacket*>(packet);
    typedPacket->m_OfferID = offerID;
    typedPacket->m_OfferKind = offerKind;
    typedPacket->m_Accepted = accepted;
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::TradeResponse(const unsigned char* data, int size, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_TRADERESPONSE), &packet) == 0) {
        CTradeResponsePacket* typedPacket = static_cast<CTradeResponsePacket*>(packet);
        typedPacket->CopyData(data, static_cast<unsigned int>(size));
        this->PushToServer(packet->AsRaw());
    }
}

void IServerImpl::GFGoodBuy(const SGFGoodBuyInfo& info, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_GFGOODBUY), &packet) != 0)
        return;
    CGFGoodBuyPacket* typedPacket = static_cast<CGFGoodBuyPacket*>(packet);
    typedPacket->Field_0x00 = info.BaseId;
    typedPacket->Field_0x04 = info.Null04;
    typedPacket->Field_0x08 = info.GoodId;
    typedPacket->Field_0x0c = info.Count;
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::GFGoodSell(const SGFGoodSellInfo& info, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_GFGOODSELL), &packet) != 0)
        return;
    CGFGoodSellPacket* typedPacket = static_cast<CGFGoodSellPacket*>(packet);
    typedPacket->Field_0x00 = info.BaseId;
    typedPacket->Field_0x04 = info.GoodId;
    typedPacket->Field_0x08 = info.Count;
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::SystemSwitchOutComplete(unsigned int shipObjectID, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_SYSTEM_SWITCH_OUT_COMPLETE), &packet) == 0) {
        CSystemSwitchOutCompletePacket* typedPacket = static_cast<CSystemSwitchOutCompletePacket*>(packet);
        typedPacket->m_Value = shipObjectID;
        this->PushToServer(packet->AsRaw());
    }
}

void IServerImpl::PlayerLaunch(unsigned int shipID, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQUESTLAUNCH), &packet) == 0) {
        CRequestLaunchPacket* typedPacket = static_cast<CRequestLaunchPacket*>(packet);
        typedPacket->m_Value = shipID;
        this->PushToServer(packet->AsRaw());
    }
}

void IServerImpl::LaunchComplete(unsigned int baseObjID, unsigned int objectID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_LAUNCHCOMPLETE), &packet) != 0)
        return;
    CLaunchCompletePacket* typedPacket = static_cast<CLaunchCompletePacket*>(packet);
    typedPacket->Field_0x00 = baseObjID;
    typedPacket->Field_0x04 = objectID;
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::JumpInComplete(unsigned int systemID, unsigned int objectID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_JUMPINCOMPLETE), &packet) != 0)
        return;
    CJumpInCompletePacket* typedPacket = static_cast<CJumpInCompletePacket*>(packet);
    typedPacket->Field_0x00 = systemID;
    typedPacket->Field_0x04 = objectID;
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::Hail(unsigned int objectID, unsigned int targetID, unsigned int systemID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_HAIL), &packet) != 0)
        return;
    CHailPacket* typedPacket = static_cast<CHailPacket*>(packet);
    typedPacket->Field_0x00 = objectID;
    typedPacket->Field_0x04 = targetID;
    typedPacket->Field_0x08 = systemID;
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::SPObjUpdate(const SSPObjUpdateInfo& info, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_UPDATEOBJECT), &packet) == 0) {
        const double* timeSource = &info.Timestamp;
        float narrowedTime;
        // 06bd7fc6: the timestamp is narrowed before any packet payload store.
        __asm {
            mov eax, timeSource
            fld qword ptr [eax]
            fstp dword ptr narrowedTime
        }
        CUpdateObjectPacket* typedPacket = static_cast<CUpdateObjectPacket*>(packet);
        typedPacket->m_State = info.State;
        typedPacket->m_ObjectID = info.ObjectId;
        typedPacket->m_Position = info.Position;
        typedPacket->m_Orientation = info.Orientation;
        std::memcpy(&typedPacket->m_UpdateTime, &narrowedTime, sizeof(narrowedTime));
        std::memcpy(&typedPacket->m_Throttle, &info.ThrottleBits, sizeof(info.ThrottleBits));
        this->PushToServer(packet->AsRaw());
    }
}

void IServerImpl::SPMunitionCollision(const SSPMunitionCollisionInfo& info, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_MUNCOLLISION), &packet) != 0)
        return;
    CMunitionCollisionPacket* typedPacket = static_cast<CMunitionCollisionPacket*>(packet);
    typedPacket->m_ProjectileArchID = info.ProjectileArchId;
    typedPacket->m_AttackerID = info.AttackerId;
    typedPacket->m_ObjectID = info.ObjectId;
    typedPacket->m_SubObjID = info.SubObjId;
    std::memcpy(&typedPacket->m_HitPosition.x, &info.HitPosX, 4u);
    std::memcpy(&typedPacket->m_HitPosition.y, &info.HitPosY, 4u);
    std::memcpy(&typedPacket->m_HitPosition.z, &info.HitPosZ, 4u);
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::SPBadLandsObjCollision(const SSPBadLandsObjCollisionInfo& info, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_BADLANDSOBJCOLLISION), &packet) != 0)
        return;
    CBadlandsObjectCollisionPacket* typedPacket = static_cast<CBadlandsObjectCollisionPacket*>(packet);
    typedPacket->m_BadLandsObjID = info.BadLandsObjId;
    typedPacket->m_ObjectID = info.ObjectId;
    typedPacket->m_SubObjID = info.SubObjId;
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::SPObjCollision(const SSPObjCollisionInfo& info, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_OBJCOLLISION), &packet) != 0)
        return;
    CObjectCollisionPacket* typedPacket = static_cast<CObjectCollisionPacket*>(packet);
    typedPacket->m_TargetObjectID = info.TargetObjectId;
    typedPacket->m_TargetSubObjID = info.TargetSubObjId;
    typedPacket->m_ObjectID = info.ObjectId;
    typedPacket->m_SubObjID = info.SubObjId;
    std::memcpy(&typedPacket->m_Damage, &info.DamageBits, 4u);
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::SPRequestUseItem(const SSPUseItem& info, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQUEST_USE_ITEM), &packet) != 0)
        return;
    CRequestUseItemPacket* typedPacket = static_cast<CRequestUseItemPacket*>(packet);
    typedPacket->m_ObjectID = info.ObjectId;
    typedPacket->m_ItemID = info.ItemId;
    typedPacket->m_Count = info.Count;
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::SPRequestInvincibility(unsigned int shipID, unsigned char invincible, InvincibilityReason reason, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQINVINCIBILITY), &packet) != 0)
        return;
    CRequestInvincibilityPacket* typedPacket = static_cast<CRequestInvincibilityPacket*>(packet);
    typedPacket->m_ShipID = shipID;
    typedPacket->m_Reason = static_cast<unsigned char>(reason);
    typedPacket->m_Invincible = invincible;
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::SaveGame(const CHARACTER_ID& charID, const wchar_t* description, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_SAVEGAME), &packet) != 0)
        return;
    CSaveGamePacket* typedPacket = static_cast<CSaveGamePacket*>(packet);
    typedPacket->m_CharacterID = charID;
    const unsigned int descriptionCount = static_cast<unsigned int>(std::wcslen(description)) + 1u;
    typedPacket->CopyDescription(description, descriptionCount);
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::MissionSaveB(unsigned int sessionID, unsigned long missionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_MISSIONSAVEB), &packet) == 0) {
        CMissionSaveBPacket* typedPacket = static_cast<CMissionSaveBPacket*>(packet);
        typedPacket->m_Value = missionID;
        this->PushToServer(packet->AsRaw());
    }
}

void IServerImpl::RequestEvent(int eventType, unsigned int objectID, unsigned int targetID, unsigned int secondID, unsigned long flag, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQUEST_EVENT), &packet) != 0)
        return;
    CRequestEventPacket* typedPacket = static_cast<CRequestEventPacket*>(packet);
    typedPacket->m_EventType = static_cast<unsigned char>(eventType);
    typedPacket->m_ShipID = objectID;
    typedPacket->m_TargetID = targetID;
    typedPacket->m_SecondID = secondID;
    typedPacket->m_Flag = static_cast<unsigned char>(flag);
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::RequestCancel(int eventType, unsigned int objectID, unsigned int targetID, unsigned long arg3, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQUEST_CANCEL), &packet) != 0)
        return;
    CRequestCancelPacket* typedPacket = static_cast<CRequestCancelPacket*>(packet);
    typedPacket->m_EventType = static_cast<unsigned char>(eventType);
    typedPacket->m_ShipID = objectID;
    typedPacket->m_TargetID = targetID;
    typedPacket->Field_0x0c = static_cast<unsigned char>(arg3);
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::MineAsteroid(unsigned int systemID, const Vector& position, unsigned int lootID, unsigned int secondaryLoot, unsigned int quantity, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_MINEASTEROID), &packet) != 0)
        return;
    CMineAsteroidPacket* typedPacket = static_cast<CMineAsteroidPacket*>(packet);
    typedPacket->m_SystemID = systemID;
    std::memcpy(&typedPacket->m_Position.x, &position.x, 4u);
    std::memcpy(&typedPacket->m_Position.y, &position.y, 4u);
    std::memcpy(&typedPacket->m_Position.z, &position.z, 4u);
    typedPacket->m_LootID = lootID;
    typedPacket->m_SecondaryLoot = secondaryLoot;
    typedPacket->m_Quantity = quantity;
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::CommComplete(unsigned int senderID, unsigned int receiverID, unsigned int msgID, CommResult result) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_COMMCOMPLETE), &packet) != 0)
        return;
    CCommCompletePacket* typedPacket = static_cast<CCommCompletePacket*>(packet);
    typedPacket->Field_0x00 = senderID;
    typedPacket->Field_0x04 = receiverID;
    typedPacket->Field_0x08 = msgID;
    typedPacket->Field_0x0c = static_cast<unsigned int>(result);
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::RequestCreateShip(unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQUESTCREATESHIP), &packet) == 0) {
        this->PushToServer(packet->AsRaw());
    }
}

void IServerImpl::SPScanCargo(const unsigned int& scannerID, const unsigned int& targetID, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_CARGOSCAN), &packet) != 0)
        return;
    CCargoScanPacket* typedPacket = static_cast<CCargoScanPacket*>(packet);
    typedPacket->Field_0x00 = scannerID;
    typedPacket->Field_0x04 = targetID;
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::SetManeuver(unsigned int sessionID, const XSetManeuver& info) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_SETMANEUVER), &packet) != 0)
        return;
    CSetManeuverPacket* typedPacket = static_cast<CSetManeuverPacket*>(packet);
    typedPacket->m_ShipFrom = info.ShipFrom;
    typedPacket->m_ObjectID = info.ObjectId;
    typedPacket->m_Flag = info.Flag;
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::InterfaceItemUsed(unsigned int sessionID, unsigned int itemID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_INTERFACEITEMUSED), &packet) == 0) {
        CInterfaceItemUsedPacket* typedPacket = static_cast<CInterfaceItemUsedPacket*>(packet);
        typedPacket->m_Value = itemID;
        this->PushToServer(packet->AsRaw());
    }
}

void IServerImpl::AbortMission(unsigned int sessionID, unsigned int missionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_ABORT_MISSION), &packet) == 0) {
        CAbortMissionPacket* typedPacket = static_cast<CAbortMissionPacket*>(packet);
        typedPacket->m_Value = missionID;
        this->PushToServer(packet->AsRaw());
    }
}

void IServerImpl::RTCDone(unsigned int sessionID, unsigned int rtcID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_RTCDONE), &packet) == 0) {
        CRTCDonePacket* typedPacket = static_cast<CRTCDonePacket*>(packet);
        typedPacket->m_Value = rtcID;
        this->PushToServer(packet->AsRaw());
    }
}

void IServerImpl::SetWeaponGroup(unsigned int sessionID, unsigned char* data, int size) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SET_WEAPON_GROUP), &packet) == 0) {
        CSetWeaponGroupPacket* typedPacket = static_cast<CSetWeaponGroupPacket*>(packet);
        typedPacket->BorrowData(data, static_cast<unsigned int>(size));
        this->PushToServer(packet->AsRaw());
    }
}

void IServerImpl::SetVisitedState(unsigned int sessionID, unsigned char* data, int size) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SET_VISITED_STATE), &packet) == 0) {
        CSetVisitedStatePacket* typedPacket = static_cast<CSetVisitedStatePacket*>(packet);
        typedPacket->CopyDataIfNull(data, static_cast<unsigned int>(size));
        this->PushToServer(packet->AsRaw());
    }
}

void IServerImpl::RequestBestPath(unsigned int sessionID, unsigned char* data, int size) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_REQUEST_BEST_PATH), &packet) == 0) {
        CRequestBestPathPacket* typedPacket = static_cast<CRequestBestPathPacket*>(packet);
        typedPacket->CopyDataIfNull(data, static_cast<unsigned int>(size));
        this->PushToServer(packet->AsRaw());
    }
}

void IServerImpl::RequestPlayerStats(unsigned int sessionID, unsigned char* data, int size) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_REQUEST_PLAYER_STATS), &packet) == 0) {
        CRequestPlayerStatsPacket* typedPacket = static_cast<CRequestPlayerStatsPacket*>(packet);
        typedPacket->CopyDataIfNull(data, static_cast<unsigned int>(size));
        this->PushToServer(packet->AsRaw());
    }
}

void IServerImpl::PopUpDialog(unsigned int sessionID, unsigned int buttons) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_POP_UP_DIALOG), &packet) == 0) {
        CPopUpDialogPacket* typedPacket = static_cast<CPopUpDialogPacket*>(packet);
        typedPacket->m_Buttons = buttons;
        this->PushToServer(packet->AsRaw());
    }
}

void IServerImpl::RequestGroupPositions(unsigned int sessionID, unsigned char* data, int size) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_REQUEST_GROUP_POSITIONS), &packet) == 0) {
        CRequestGroupPositionsPacket* typedPacket = static_cast<CRequestGroupPositionsPacket*>(packet);
        typedPacket->CopyDataIfNull(data, static_cast<unsigned int>(size));
        this->PushToServer(packet->AsRaw());
    }
}

void IServerImpl::SetMissionLog(unsigned int sessionID, unsigned char* data, int size) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SET_MISSION_LOG), &packet) == 0) {
        CSetMissionLogPacket* typedPacket = static_cast<CSetMissionLogPacket*>(packet);
        typedPacket->CopyDataIfNull(data, static_cast<unsigned int>(size));
        this->PushToServer(packet->AsRaw());
    }
}

void IServerImpl::SetInterfaceState(unsigned int sessionID, unsigned char* data, int size) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_SET_INTERFACE_STATE), &packet) == 0) {
        CSetInterfaceStatePacket* typedPacket = static_cast<CSetInterfaceStatePacket*>(packet);
        typedPacket->CopyDataIfNull(data, static_cast<unsigned int>(size));
        this->PushToServer(packet->AsRaw());
    }
}

void IServerImpl::RequestRankLevel(unsigned int sessionID, unsigned char* data, int size) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_REQUEST_RANK_LEVEL), &packet) == 0) {
        CRequestRankLevelPacket* typedPacket = static_cast<CRequestRankLevelPacket*>(packet);
        typedPacket->CopyDataIfNull(data, static_cast<unsigned int>(size));
        this->PushToServer(packet->AsRaw());
    }
}

void IServerImpl::InitiateTrade(unsigned int sessionID, unsigned int targetSessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_PLAYER_TRADE), &packet) != 0)
        return;
    CPlayerTradePacket* typedPacket = static_cast<CPlayerTradePacket*>(packet);
    typedPacket->m_Action = PLAYER_TRADE_INITIATE_TRADE;
    typedPacket->m_TargetPlayer = targetSessionID;
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::TerminateTrade(unsigned int sessionID, int reason) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_PLAYER_TRADE), &packet) != 0)
        return;
    CPlayerTradePacket* typedPacket = static_cast<CPlayerTradePacket*>(packet);
    typedPacket->m_Action = PLAYER_TRADE_TERMINATE_TRADE;
    typedPacket->m_Reason = reason;
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::AcceptTrade(unsigned int sessionID, bool accepted) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_PLAYER_TRADE), &packet) != 0)
        return;
    CPlayerTradePacket* typedPacket = static_cast<CPlayerTradePacket*>(packet);
    typedPacket->m_Action = PLAYER_TRADE_ACCEPT_TRADE;
    typedPacket->m_Accepted = static_cast<unsigned char>(accepted);
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::SetTradeMoney(unsigned int sessionID, unsigned long money) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_PLAYER_TRADE), &packet) != 0)
        return;
    CPlayerTradePacket* typedPacket = static_cast<CPlayerTradePacket*>(packet);
    typedPacket->m_Action = PLAYER_TRADE_SET_TRADE_MONEY;
    typedPacket->m_Money = static_cast<int>(money);
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::AddTradeEquip(unsigned int sessionID, const EquipDesc& equip) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_PLAYER_TRADE), &packet) != 0)
        return;
    CPlayerTradePacket* typedPacket = static_cast<CPlayerTradePacket*>(packet);
    typedPacket->m_Action = PLAYER_TRADE_ADD_TRADE_EQUIP;
    typedPacket->m_EquipArchID = equip.get_arch_id();
    typedPacket->m_EquipCount = equip.get_count();
    const float* healthSource = &equip.Health;
    float* healthDestination = &typedPacket->m_EquipHealth;
    __asm {
        mov eax, healthSource
        mov edx, healthDestination
        fld dword ptr [eax]
        fstp dword ptr [edx]
    }
    typedPacket->m_EquipID = equip.get_id();
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::DelTradeEquip(unsigned int sessionID, const EquipDesc& equip) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_PLAYER_TRADE), &packet) != 0)
        return;
    CPlayerTradePacket* typedPacket = static_cast<CPlayerTradePacket*>(packet);
    typedPacket->m_Action = PLAYER_TRADE_DEL_TRADE_EQUIP;
    typedPacket->m_EquipArchID = equip.get_arch_id();
    typedPacket->m_EquipCount = equip.get_count();
    typedPacket->m_EquipID = equip.get_id();
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::RequestTrade(unsigned int sessionID, unsigned int targetSessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_PLAYER_TRADE), &packet) != 0)
        return;
    CPlayerTradePacket* typedPacket = static_cast<CPlayerTradePacket*>(packet);
    typedPacket->m_Action = PLAYER_TRADE_REQUEST_TRADE;
    typedPacket->m_TargetPlayer = targetSessionID;
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::StopTradeRequest(unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_PLAYER_TRADE), &packet) != 0)
        return;
    CPlayerTradePacket* typedPacket = static_cast<CPlayerTradePacket*>(packet);
    typedPacket->m_Action = PLAYER_TRADE_STOP_TRADE_REQUEST;
    typedPacket->m_TargetPlayer = sessionID;
    this->PushToServer(packet->AsRaw());
}

void IServerImpl::ReqDifficultyScale(float scale, unsigned int sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_REQDIFFICULTYSCALE), &packet) != 0)
        return;
    CRequestDifficultyScalePacket* typedPacket = static_cast<CRequestDifficultyScalePacket*>(packet);
    float* destination = &typedPacket->m_Value;
    __asm {
        fld scale
        mov eax, destination
        fstp dword ptr [eax]
    }
    this->PushToServer(packet->AsRaw());
}

unsigned int IServerImpl::GetServerID() {
    return 0;
}

const char* IServerImpl::GetServerSig() {
    return "";
}

void IServerImpl::DumpPacketStats(const char* name) {
    RPCGetRemotePacketFactory()->DumpStats(name);
}

void IServerImpl::Dock(const unsigned int& baseID, const unsigned int& sessionID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_CLIENT, FLPacketOpcode(FLPACKET_CLIENT_DOCK), &packet) == 0) {
        CDockPacket* typedPacket = static_cast<CDockPacket*>(packet);
        typedPacket->m_Value = baseID;
        this->PushToServer(packet->AsRaw());
    }
}

void IServerImpl::PushToServer(CDAPacket* packet) {
    return;
}

// 06bd9040. Retail: senderID is never stored, only targetID (+0x20).
void IServerImpl::SubmitChat(CHAT_ID senderID, unsigned long size, const void* msgData, CHAT_ID targetID, int systemID) {
    CDAPacket* packet = nullptr;
    if (m_PacketFactory->Allocate(PACKET_CHANNEL_COMMON, FLPacketOpcode(FLPACKET_COMMON_CHATMSG), &packet) != 0)
        return;
    CChatMsgPacket* typedPacket = static_cast<CChatMsgPacket*>(packet);
    if (msgData == nullptr || size == 0) {
        typedPacket->m_DataSize = 0;
        typedPacket->m_Data = nullptr;
    } else {
        typedPacket->m_DataSize = size;
        typedPacket->m_Data = static_cast<unsigned char*>(::operator new(size, std::nothrow));
        std::memcpy(typedPacket->m_Data, msgData, size);
    }
    typedPacket->m_TargetID = targetID.Id;
    this->PushToServer(packet->AsRaw());
}

