// The server packets' part of the wire codec: the helpers shared by the packets of the two
// remote DLLs, the create-object block shared by CREATESHIP and CREATESOLAR, and the blob
// packet template. The packet classes of the three id ranges are declared in
// ServerChannelCodecs01To1F.h, ServerChannelCodecs20To3F.h and ServerChannelCodecs40To5B.h.
//
// Compiled separately into RemoteClient.dll and RemoteServer.dll; legacy packet bodies remain
// module-specific. The create-object block and the quantizers are described below.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#pragma once

#include "RPCWireStream.h"
#include "EquipmentCodecs.h"
#include "Common/Archetype.h"
#include "Common/CmnMisc.h"
#include "Common/Costume.h"
#include "Common/DamageList.h"
#include "Common/Reputation.h"
#include "RPC/IClientArgs.h"
#include "Server/IServerTypes.h"
#include <cstring>
#include <iostream>
#include <list>
#include <string>
#include <vector>

// ===== shared SERVER helpers =====
struct FmtStr;

// The length-prefixed block decoder and the FmtStr flattened size are RPCWireStream.h's
// RPCWireDecodeOwnedBlock and RPCGetFlattenedFmtStrSize.

// Attitude component quantizer: the float times double 127.0, truncated to 64 bits (_ftol),
// low byte. Expand sign-extends the byte, multiplies it by double 1/127 and stores a float.
// Used by CREATEGUIDED; the same constants as COMMON UPDATEOBJECT.
unsigned char RPCServerQuantize127(const float* value);
void RPCServerExpand127(unsigned char encoded, float* value);

// --- create-object block: 0x04 CREATESHIP and 0x42 CREATESOLAR ---
// Both packets carry the same block, built by the base constructor (the costume, an identity
// quaternion, the collision list and the DamageList) and torn down by the base part of the
// destructor: the DamageList, the collision list, the equipment handle, then the costume's id
// array.

struct CEqObjCreateInfo;

// The costume part of the create-object block. The constructor zeroes the six fields; the
// destructor frees a non-null id array.
struct RPCServerCreateObjectCostume {
    RPCServerCreateObjectCostume()
        : Head(0), Body(0), LeftHand(0), RightHand(0), Count(0), IDs(nullptr) {}
    ~RPCServerCreateObjectCostume() {
        if (IDs != nullptr) ::operator delete(IDs);
    }
    RPCServerCreateObjectCostume(const RPCServerCreateObjectCostume&) = delete;
    RPCServerCreateObjectCostume& operator=(const RPCServerCreateObjectCostume&) = delete;

    unsigned int Head;      // <- CEqObjCreateInfo::CostumeHead
    unsigned int Body;      // <- CostumeBody
    unsigned int LeftHand;  // <- CostumeLeftHand; never on the wire
    unsigned int RightHand; // <- CostumeRightHand; never on the wire
    int Count;              // <- CostumeAccessoryCount
    unsigned int* IDs;      // operator new(Count * 4), copies of CostumeAccessory
};

// The create-object block of CREATESHIP and CREATESOLAR. Member order is the original's; the
// containers are this toolchain's.
struct RPCServerCreateObjectFields {
    RPCServerCreateObjectFields();
    RPCServerCreateObjectFields(const RPCServerCreateObjectFields&) = delete;
    RPCServerCreateObjectFields& operator=(const RPCServerCreateObjectFields&) = delete;

    unsigned int ObjID;                 // <- CEqObjCreateInfo::ObjID
    unsigned int ArchetypeID;           // <- ArchetypeNickname
    unsigned int DockingBaseID;         // <- DockingBaseID
    int VibeGroupID;                    // <- VibeGroupID
    RPCServerCreateObjectCostume Costume;
    unsigned int VoiceID;               // <- VoiceID
    Vector Position;                    // <- Position
    Quaternion Orientation;             // <- Orientation, w first
    int HitPts;                         // <- HitPts, converted to float on encode
    unsigned int LoadoutID;            // <- LoadoutID; travels only in single player
    RPCServerEquipHandle Equipment;    // <- Equipment as wire records
    std::list<CollisionGroupDesc> CollisionGroups; // <- CollisionGroups
    DamageList Damage;                  // <- Damage; the list travels only in single player
};

// The senders' copy of the create info into the block (SendServerCreateSolar,
// SendServerCreateShip). Called by RemoteClient only.
void RPCServerCreateObjectFill(const CEqObjCreateInfo* info,
    RPCServerCreateObjectFields* fields);
// The receivers' copy of the block into the static create info of the CREATESHIP and
// CREATESOLAR cases. Called by RemoteServer only.
void RPCServerCreateObjectRead(const RPCServerCreateObjectFields* fields,
    CEqObjCreateInfo* info);
// Fills the hardpoint dictionary the create-object codec uses (names -> codes 1..42). The
// packet factory's constructor calls it once, at its end.
void RPCServerBuildHardpointDictionary();

struct EquipDescVector;

// The senders' builder: one record per EquipDesc of source; all false keeps only the items
// whose equipped byte is 0.
void RPCServerEquipHandleFromVector(const EquipDescVector* source,
    RPCServerEquipHandle* handle, bool all);
// The receivers' converter: records -> EquipDesc elements.
void RPCServerEquipVectorFromHandle(const RPCServerEquipHandle* handle,
    EquipDescVector* dest);

// The accessory slots of a Costume; every receiver copies a costume into one of these.
constexpr unsigned int RPC_COSTUME_ACCESSORY_SLOTS =
    sizeof(Costume::AccessoryIDs) / sizeof(Costume::AccessoryIDs[0]);

// Owned byte block {size, data}: GFSCRIPTBEHAVIOR, GFUPDATEMISSIONCOMPUTER and
// GFUPDATENEWSBROADCAST hold the size first, GFUPDATEAMBIENTSCRIPT holds the data first. The
// constructor zeroes both; the destructor frees a non-null data. Wire: dword size, size bytes.
// Each class has its own Encode and Decode; the decoders differ between the DLLs (see
// CServerBlobPacket::Decode).

// Member order of the block, right after CDAPacket.
template<bool dataFirst>
struct RPCServerBlobFields {
    unsigned int Size;
    unsigned char* Data;
};
template<>
struct RPCServerBlobFields<true> {
    unsigned char* Data;
    unsigned int Size;
};

template<unsigned int packetTypeID, bool dataFirst = false>
class CServerBlobPacket : public CDAPacket, public RPCServerBlobFields<dataFirst> {
public:
    CServerBlobPacket() : CDAPacket(packetTypeID) {
        this->Size = 0;
        this->Data = nullptr;
    }
    ~CServerBlobPacket() override {
        if (this->Data != nullptr) ::operator delete(this->Data);
    }
    // The senders' helper: data = operator new(inSize) without a null test, copy, then
    // size = inSize. A previous block is not released.
    void SetData(const void* inData, unsigned int inSize) {
        this->Data = static_cast<unsigned char*>(::operator new(inSize, std::nothrow));
        std::memcpy(this->Data, inData, inSize);
        this->Size = inSize;
    }
    // A size of 0 still runs every check.
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
        unsigned int* outLength) override {
        RPCWireStream stream(*this, bufferHolder, capacity);
        stream.PutHeader();
        if (!stream.Put(&this->Size, 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutBlock(this->Data, this->Size)) return PACKET_ENCODE_OVERFLOW;
        return stream.FinishEncodeSuccess(outLength);
    }
    // Reads the size, checks the body against the limit without moving the cursor
    // (PACKET_DECODE_OVERRUN), allocates (PACKET_NO_MEMORY on failure), then reads and copies
    // the body. RemoteServer's original allocates with no prior check and no null test; here
    // both DLLs follow RemoteClient. As in the original, a block already held is overwritten,
    // not freed.
    unsigned int Decode(const unsigned char* buffer, unsigned int inSize,
        unsigned int* outLength) override {
        RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), inSize);
        if (!stream.Get(&this->Size, 4)) return MarshalError;
        if (!RPCWireFits(*this, this->Size)) MarshalError = PACKET_DECODE_OVERRUN;
        if (MarshalError != 0) return MarshalError;
        this->Data = static_cast<unsigned char*>(::operator new(this->Size, std::nothrow));
        if (this->Data == nullptr) return PACKET_NO_MEMORY;
        if (!stream.Get(this->Data, this->Size)) return MarshalError;
        return stream.Finish(outLength, false);
    }
    static int Factory(CDAPacket** outPacket) {
        return RPCPacketFactory<CServerBlobPacket>(outPacket);
    }
};

// ===== end shared SERVER helpers =====
