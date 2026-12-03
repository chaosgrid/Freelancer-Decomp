// The server packets' part of the wire codec: the registration of the server packets, the
// helpers shared by the packets of the two remote DLLs, the create-object block shared by
// CREATESHIP and CREATESOLAR, and the blob packet template. The packet classes of the three id
// ranges are declared in ServerChannelCodecs01To1F.h, ServerChannelCodecs20To3F.h and
// ServerChannelCodecs40To5B.h, which this header includes at its end.
//
// Compiled separately into RemoteClient.dll and RemoteServer.dll; legacy packet bodies remain
// module-specific. The create-object block and the quantizers are described below.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#pragma once

#include "PacketCodecs.h"
#include "EquipmentCodecs.h"
#include "Common/Archetype.h"
#include "Common/CmnMisc.h"
#include "Common/Reputation.h"
#include "RPC/IClientArgs.h"
#include <cstring>
#include <iostream>
#include <list>
#include <string>
#include <vector>

// Registers the server packet types; compiled into both remote DLLs.
int RPCRegisterServerPackets(CPacketFactory* packetFactory);

// ===== shared SERVER helpers =====
struct FmtStr;

// The length-prefixed block decoder (RC 06b4eb30 / RS 06bec240) and the FmtStr flattened
// size (RC 06b347e0) are PacketCodecs.h's RPCWireDecodeOwnedBlock and
// RPCGetFlattenedFmtStrSize.

// Attitude component quantizer: FLD float, FMUL double 127.0, MSVCRT _ftol (truncating
// 64-bit conversion), low byte. Expand is MOVSX byte, FILD dword, FMUL double 1/127,
// FSTP float. Used by 0x37 CREATEGUIDED; same constants as COMMON UPDATEOBJECT.
unsigned char RPCServerQuantize127(const float* value);
void RPCServerExpand127(unsigned char encoded, float* value);

// --- create-object block: 0x04 CREATESHIP and 0x42 CREATESOLAR ---
// Both packets carry the same block at packet+0x20..+0x9b, built by the inlined base
// constructor (RS 06be5340 for 0x04: +0x20..+0x2c, the +0x30 costume (06be5480), +0x48..
// +0x54, the +0x58 quaternion (06bde8d0), +0x68/+0x6c/+0x70, then Common's
// list<CollisionGroupDesc> ctor at +0x74 and DamageList() at +0x80) and torn down by the
// base part of the destructor (RS 06bf0c79..06bf0d36): the DamageList, the collision
// list, the equipment handle (06bdc790), then the costume's id array.

struct CEqObjCreateInfo;

// packet+0x30..+0x47, the costume sub-object (EH state 1 of the packet constructor).
// RS 06be5480 zeroes the six dwords; the destructor frees a non-null id array
// (RS 06bf0d27..06bf0d31).
struct RPCServerCreateObjectCostume {
    RPCServerCreateObjectCostume()
        : head(0), body(0), leftHand(0), rightHand(0), count(0), ids(nullptr) {}
    ~RPCServerCreateObjectCostume() {
        if (ids != nullptr) ::operator delete(ids);
    }
    RPCServerCreateObjectCostume(const RPCServerCreateObjectCostume&) = delete;
    RPCServerCreateObjectCostume& operator=(const RPCServerCreateObjectCostume&) = delete;

    unsigned int head;      // +0x30 <- CEqObjCreateInfo::CostumeHead (+0x14)
    unsigned int body;      // +0x34 <- CostumeBody (+0x18)
    unsigned int leftHand;  // +0x38 <- CostumeLeftHand (+0x1c); never on the wire
    unsigned int rightHand; // +0x3c <- CostumeRightHand (+0x20); never on the wire
    int count;              // +0x40 <- CostumeAccessoryCount (+0x44)
    unsigned int* ids;      // +0x44 operator new(m_Count * 4), CostumeAccessory copies
};

// packet+0x20..+0x9b. Member order is retail's; the containers are this toolchain's
// (no retail ABI).
struct RPCServerCreateObjectFields {
    RPCServerCreateObjectFields();
    RPCServerCreateObjectFields(const RPCServerCreateObjectFields&) = delete;
    RPCServerCreateObjectFields& operator=(const RPCServerCreateObjectFields&) = delete;

    unsigned int objID;                 // +0x20 <- CEqObjCreateInfo::ObjId (+0x04)
    unsigned int archetypeID;           // +0x24 <- ArchetypeNickname (+0x08)
    unsigned int dockingBaseID;         // +0x28 <- DockingBaseId (+0x0c)
    int vibeGroupID;                    // +0x2c <- VibeGroupId (+0x10)
    RPCServerCreateObjectCostume costume; // +0x30
    unsigned int voiceID;               // +0x48 <- VoiceId (+0x48)
    Vector position;                    // +0x4c <- Position (+0x4c)
    Quaternion orientation;             // +0x58 <- Orientation (+0x58), w first
    int hitPts;                         // +0x68 <- HitPts (+0x68), FILD on encode
    unsigned int loadoutID;            // +0x6c <- LoadoutId; travels only in SP
    RPCServerEquipHandle equipment;    // +0x70 <- Equipment (+0x70) as wire records
    std::list<CollisionGroupDesc> collisionGroups; // +0x74 <- CollisionGroups (+0x80)
    DamageList damage;                  // +0x80 <- Damage (+0x8c); list travels only in SP
};

// RC 06b382f0 (__cdecl, info then packet): the senders' copy of the create info into
// the block (SendServerCreateSolar 06b34c93, SendServerCreateShip 06b34f13). Called by
// RemoteClient only.
void RPCServerCreateObjectFill(const CEqObjCreateInfo* info,
    RPCServerCreateObjectFields* fields);
// RS 06bd52a0 (__cdecl, packet then info): the receivers' copy of the block into the
// case's static create info (case 04 06bd211f, case 42 06bd2e7b). Called by RemoteServer
// only.
void RPCServerCreateObjectRead(const RPCServerCreateObjectFields* fields,
    CEqObjCreateInfo* info);
// RC 06b4fee0 / RS 06bed590: fills the hardpoint dictionary the create-object codec
// uses (names -> codes 1..42). Retail calls it once, at the end of the packet
// packet factory's construction (RC 06b3b087, RS 06be1357).
void RPCServerBuildHardpointDictionary();

struct EquipDescVector;

// RC 06b38210 (__cdecl, the senders' builder): one record per EquipDesc of source;
// all false keeps only the items whose m_Equipped byte is 0.
void RPCServerEquipHandleFromVector(const EquipDescVector* source,
    RPCServerEquipHandle* handle, bool all);
// RS 06bd5130 (__cdecl, the receivers' converter): records -> EquipDesc elements.
void RPCServerEquipVectorFromHandle(const RPCServerEquipHandle* handle,
    EquipDescVector* dest);

// The accessory slots of a Costume; every receiver copies a costume into one of these.
constexpr unsigned int RPC_COSTUME_ACCESSORY_SLOTS =
    sizeof(Costume::m_AccessoryIDs) / sizeof(Costume::m_AccessoryIDs[0]);

// Owned byte block {size, data} (1a/1d/1e: size +0x20, data +0x24; 1f: data +0x20,
// size +0x24, as its native ctor 06b4c350, set helper 06b3d490 and codecs 06b3d4d0 /
// 06b3d610 address them). The ctor zeroes both; the destructor frees a non-null data
// (RC 06b3d100). Wire: dword size, size bytes. Each class has its own Encode / Decode
// slot; the decoders differ between the DLLs (see CServerBlobPacket::Decode).

// Member order of the block; laid out at +0x20 right after CDAPacket.
template<bool dataFirst>
struct RPCServerBlobFields {
    unsigned int size;
    unsigned char* data;
};
template<>
struct RPCServerBlobFields<true> {
    unsigned char* data;
    unsigned int size;
};

template<unsigned int packetTypeID, bool dataFirst = false>
class CServerBlobPacket : public CDAPacket, public RPCServerBlobFields<dataFirst> {
public:
    CServerBlobPacket() : CDAPacket(packetTypeID) {
        this->size = 0;
        this->data = nullptr;
    }
    ~CServerBlobPacket() override {
        if (this->data != nullptr) ::operator delete(this->data);
    }
    // RC 06b3d130 / 06b3d490 / 06b3d9b0 / 06b3e200 (sender helpers): data =
    // operator new(inSize) without a null test, copy, then size = inSize. A previous
    // block is not released.
    void SetData(const void* inData, unsigned int inSize) {
        this->data = static_cast<unsigned char*>(::operator new(inSize, std::nothrow));
        std::memcpy(this->data, inData, inSize);
        this->size = inSize;
    }
    // 1a/1d/1e/1f encode, RC 06b3d170/06b3d9f0/06b3e240/06b3d4d0 and RS
    // 06bf68a0/06bf6bc0/06bf7390/06bf76b0. size 0 still runs every check.
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override {
        RPCWireStream stream(*this, bufferHolder, capacity);
        stream.PutHeader();
        if (!stream.Put(&this->size, 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutBlock(this->data, this->size)) return PACKET_ENCODE_OVERFLOW;
        return stream.FinishEncodeSuccess(outLength);
    }
    // Decode, RC 06b3d2b0/06b3db30/06b3e380/06b3d610: read size; check cursor+size against
    // the limit WITHOUT committing it (0x17); operator new(size), null -> return 5; then
    // commit/check the body again and copy it. The RS copies (06bf69e0/06bf6d00/06bf74d0/
    // 06bf77f0) allocate with no prior check and no null test; the port follows RC. A block
    // already held is overwritten, not freed (native).
    unsigned int Decode(const unsigned char* buffer, unsigned int inSize,
        unsigned int* outLength) override {
        RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), inSize);
        if (!stream.Get(&this->size, 4)) return m_MarshalError;
        if (!RPCWireFits(*this, this->size)) m_MarshalError = PACKET_DECODE_OVERRUN;
        if (m_MarshalError != 0) return m_MarshalError;
        this->data = static_cast<unsigned char*>(::operator new(this->size, std::nothrow));
        if (this->data == nullptr) return PACKET_NO_MEMORY;
        if (!stream.Get(this->data, this->size)) return m_MarshalError;
        return stream.Finish(outLength, false);
    }
    static int Factory(CDAPacket** outPacket) {
        return RPCWirePacketFactory<CServerBlobPacket>(outPacket);
    }
};

// ===== end shared SERVER helpers =====

// Parts of a split header, included in place.
#include "ServerChannelCodecs01To1F.h"
#include "ServerChannelCodecs40To5B.h"
#include "ServerChannelCodecs20To3F.h"
