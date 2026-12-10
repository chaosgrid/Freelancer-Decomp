// The equipment wire records: RPCServerEquipHandle, its conversions from and to
// EquipDescVector, and the members of CServerEquipListPacketBase (0x24 SETEQUIPMENT,
// 0x25 SETCARGO and the channel-3 REQEQUIPMENT / REQCARGO). Compiled into both
// RemoteClient.dll and RemoteServer.dll. Declared in EquipmentCodecs.h and
// ServerChannelCodecs.h.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#include "EquipmentCodecs.h"
#include "ServerChannelCodecs.h"
#include "Common/EquipDesc.h"
#include <new>

// --- equipment list (0x24 SETEQUIPMENT, 0x25 SETCARGO) ---

// Frees every record's hardpoint, then the record, then the list (nodes, dummy node, header).
// The handle pointer itself is left as it is.
// Retail: 0x06bdc790 (RemoteServer), 0x06b3a450 (RemoteClient)
RPCServerEquipHandle::~RPCServerEquipHandle() {
    if (Records == nullptr) return;
    for (std::list<RPCEquipWireRecord*>::iterator it = Records->begin();
        it != Records->end(); ++it) {
        RPCEquipWireRecord* record = *it;
        if (record != nullptr) {
            if (record->Hardpoint != nullptr) ::operator delete(record->Hardpoint);
            ::operator delete(record);
        }
    }
    delete Records;
}

// The list is created on the first push_back; when that allocation fails the record is
// dropped.
// Retail: 0x06b3a820
void RPCServerEquipHandle::PushBack(RPCEquipWireRecord* record) {
    if (Records == nullptr) {
        Records = new (std::nothrow) std::list<RPCEquipWireRecord*>();
        if (Records == nullptr) return;
    }
    Records->push_back(record);
}

// A record whose allocation fails is skipped. Fields are integer copies (health included); the
// hardpoint is re-allocated with the record's size and copied up to its terminator, not by size.
// Retail: 0x06bdc850 (RemoteServer), 0x06b3a510 (RemoteClient)
void RPCServerEquipHandle::AppendCopy(const RPCServerEquipHandle& source) {
    if (source.Records == nullptr) return;
    if (Records == nullptr) {
        Records = new (std::nothrow) std::list<RPCEquipWireRecord*>();
        if (Records == nullptr) return;
    }
    for (std::list<RPCEquipWireRecord*>::const_iterator it = source.Records->begin();
        it != source.Records->end(); ++it) {
        const RPCEquipWireRecord* from = *it;
        RPCEquipWireRecord* record = static_cast<RPCEquipWireRecord*>(
            ::operator new(sizeof(RPCEquipWireRecord), std::nothrow));
        if (record == nullptr) continue;
        record->Hardpoint = nullptr;
        record->HardpointSize = from->HardpointSize;
        record->ArchID = from->ArchID;
        std::memcpy(&record->Health, &from->Health, sizeof(record->Health));
        record->Count = from->Count;
        record->ID = from->ID;
        record->Equipped = from->Equipped;
        record->Mission = from->Mission;
        if (record->HardpointSize > 0) {
            record->Hardpoint = static_cast<char*>(
                ::operator new(record->HardpointSize, std::nothrow));
            const char* text = from->Hardpoint;
            char* out = record->Hardpoint;
            char value;
            do {
                value = *text++;
                *out++ = value;
            } while (value != '\0');
        }
        Records->push_back(record);
    }
}

// End is read once; a record allocation is not checked, so a failure writes through null,
// reproduced on purpose. Health moves through x87. The hardpoint size is strlen + 1 truncated
// to 16 bits for both the stored size and the allocation, while the copy runs to the
// terminator.
// Retail: 0x06b38210
void RPCServerEquipHandleFromVector(const EquipDescVector* source,
    RPCServerEquipHandle* handle, bool all) {
    const EquipDesc* end = source->End;
    for (const EquipDesc* desc = source->begin(); desc != end; ++desc) {
        if (!all && desc->Equipped != 0) continue;
        RPCEquipWireRecord* record = static_cast<RPCEquipWireRecord*>(
            ::operator new(sizeof(RPCEquipWireRecord), std::nothrow));
        // The original's record constructor zeroes every field; the copies below overwrite all
        // but Mission and, for internal equipment, HardpointSize and Hardpoint.
        if (record != nullptr) {
            record->ArchID = 0;
            record->Count = 0;
            record->Health = 0.0f;
            record->ID = 0;
            record->Equipped = 0;
            record->Mission = 0;
            record->HardpointSize = 0;
            record->Hardpoint = nullptr;
        }
        record->ArchID = desc->ArchID;
        record->Count = desc->Count;
        record->Health = desc->Health;
        record->ID = desc->ID;
        record->Equipped = desc->Equipped;
        if (!desc->IsInternal()) {
            const unsigned int length = (unsigned int)std::strlen(desc->Hardpoint.Value) + 1;
            record->HardpointSize = (unsigned short)length;
            record->Hardpoint = static_cast<char*>(
                ::operator new((unsigned short)length, std::nothrow));
            const char* text = desc->Hardpoint.Value;
            char* out = record->Hardpoint;
            char value;
            do {
                value = *text++;
                *out++ = value;
            } while (value != '\0');
        }
        handle->PushBack(record);
    }
}

// Reserves the list size first (Common's vector<EquipDesc> reserve), then appends one default
// EquipDesc per non-null record, filled through Common's setters in the original order. Every
// caller passes a fresh vector, so the insert never grows it here.
// Retail: 0x06bd5130
void RPCServerEquipVectorFromHandle(const RPCServerEquipHandle* handle,
    EquipDescVector* dest) {
    const std::list<RPCEquipWireRecord*>* list = handle->Records;
    if (list == nullptr) return;
    const unsigned int wanted = (unsigned int)list->size();
    const unsigned int capacity = (dest->begin() == nullptr)
        ? 0 : (unsigned int)(dest->Cap - dest->begin());
    if (capacity < wanted) {
        EquipDesc* block = static_cast<EquipDesc*>(::operator new(sizeof(EquipDesc) * wanted));
        EquipDesc* out = block;
        for (EquipDesc* in = dest->begin(); in != dest->End; ++in, ++out) {
            new (out) EquipDesc(*in);
        }
        const unsigned int oldSize = (unsigned int)(dest->End - dest->begin());
        ::operator delete(dest->begin());
        dest->Cap = block + wanted;
        dest->End = block + oldSize;
        dest->Begin = block;
    }
    for (std::list<RPCEquipWireRecord*>::const_iterator it = list->begin();
        it != list->end(); ++it) {
        const RPCEquipWireRecord* record = *it;
        if (record == nullptr) continue;
        EquipDesc* slot = new (dest->End) EquipDesc();
        ++dest->End;
        slot->SetArchID(record->ArchID);
        slot->SetCount(record->Count);
        slot->SetStatus(record->Health);
        slot->SetID(record->ID);
        slot->SetEquipped(record->Equipped);
        if (record->HardpointSize > 0) {
            CacheString hardpoint;
            hardpoint.Value = StringAlloc(record->Hardpoint, false);
            slot->SetHardpoint(hardpoint);
        } else {
            slot->MakeInternal();
        }
    }
}

// Shared by SETEQUIPMENT and SETCARGO: frees the handle's contents, then the handle itself.
// Retail: 0x06b4f860
CServerEquipListPacketBase::~CServerEquipListPacketBase() {
    delete Equipment;
}

// The original has the same body for SETEQUIPMENT and SETCARGO. A failed handle allocation
// leaves the packet without one.
// Retail: 0x06b3c510
void CServerEquipListPacketBase::AssignEquipment(const RPCServerEquipHandle& source) {
    if (Equipment == nullptr) {
        Equipment = new (std::nothrow) RPCServerEquipHandle();
    }
    if (Equipment != nullptr) {
        Equipment->AppendCopy(source);
    }
}

// The original has the same body for SETEQUIPMENT and SETCARGO.
// Retail: 0x06bdc770
void CServerEquipListPacketBase::ExtractEquipment(RPCServerEquipHandle* dest) const {
    if (Equipment != nullptr) {
        dest->AppendCopy(*Equipment);
    }
}

// Retail: 0x06bdc590 (RemoteServer), 0x06b3c370 (RemoteClient)
unsigned int CServerEquipListPacketBase::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // A nonzero helper result is returned unchanged without touching MarshalError.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    const unsigned int result = EncodeEquipment(stream);
    if (result != 0) return result;
    return stream.FinishEncodeSuccess(outLength);
}

// Retail: 0x06bdc660 (RemoteServer), 0x06b3c440 (RemoteClient)
unsigned int CServerEquipListPacketBase::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    const unsigned int result = DecodeEquipment(stream);
    if (result != 0) return result;
    return stream.Finish(outLength, false);
}

// Wire: u16 count (list size truncated), then per record in list order: Count, Health (x87),
// ArchID, u16 ID, byte Equipped, byte Mission, u16 HardpointSize, HardpointSize raw bytes. The
// walk covers the whole list, not the truncated count. A failed reservation returns
// PACKET_ENCODE_OVERFLOW without rewriting the sticky MarshalError.
// Retail: 0x06becfb0
unsigned int CServerEquipListPacketBase::EncodeEquipment(RPCWireStream& stream) {
    const std::list<RPCEquipWireRecord*>* countList =
        (Equipment != nullptr) ? Equipment->Records : nullptr;
    const unsigned short count =
        (countList != nullptr) ? (unsigned short)countList->size() : (unsigned short)0;
    if (!stream.Put(&count, 2)) return PACKET_ENCODE_OVERFLOW;
    if (count == 0) return 0;
    // The list is fetched again after the count write; a null holder ends the encode
    // successfully.
    const std::list<RPCEquipWireRecord*>* list =
        (Equipment != nullptr) ? Equipment->Records : nullptr;
    if (list == nullptr) return 0;
    for (std::list<RPCEquipWireRecord*>::const_iterator it = list->begin();
        it != list->end(); ++it) {
        const RPCEquipWireRecord* record = *it;
        if (!stream.Put(&record->Count, 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutFloat(record->Health)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&record->ArchID, 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&record->ID, 2)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&record->Equipped, 1)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&record->Mission, 1)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&record->HardpointSize, 2)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutBlock(record->Hardpoint, record->HardpointSize)) return PACKET_ENCODE_OVERFLOW;
    }
    return 0;
}

// The decoded records are appended to whatever handle the packet already has. A record whose
// allocation fails is skipped; the original links a record only after its last field and leaks
// it when a field fails; here it is linked first, so the packet frees it. Hardpoint body:
// RemoteClient's original bounds-checks it before the cursor moves and returns PACKET_NO_MEMORY
// on a failed allocation; RemoteServer's allocates first, with no prior check and no null test;
// here both follow RemoteClient.
// Retail: 0x06bed1f0 (RemoteServer), 0x06b4fb10 (RemoteClient)
unsigned int CServerEquipListPacketBase::DecodeEquipment(RPCWireStream& stream) {
    unsigned short count;
    if (!stream.Get(&count, 2)) return MarshalError;
    if (count == 0) return 0;
    if (Equipment == nullptr) {
        Equipment = new (std::nothrow) RPCServerEquipHandle();
    }
    for (unsigned short index = 0; index < count; ++index) {
        RPCEquipWireRecord* record = static_cast<RPCEquipWireRecord*>(
            ::operator new(sizeof(RPCEquipWireRecord), std::nothrow));
        if (record == nullptr) continue;
        record->ArchID = 0;
        record->Count = 0;
        record->Health = 0.0f;
        record->ID = 0;
        record->Equipped = 0;
        record->Mission = 0;
        record->HardpointSize = 0;
        record->Hardpoint = nullptr;
        // The original links the record after its last field and leaks it when one fails; here
        // it is linked first, so the packet frees it.
        Equipment->PushBack(record);
        if (!stream.Get(&record->Count, 4)) return MarshalError;
        if (!stream.Get(&record->Health, 4)) return MarshalError;
        if (!stream.Get(&record->ArchID, 4)) return MarshalError;
        if (!stream.Get(&record->ID, 2)) return MarshalError;
        if (!stream.Get(&record->Equipped, 1)) return MarshalError;
        if (!stream.Get(&record->Mission, 1)) return MarshalError;
        if (!stream.Get(&record->HardpointSize, 2)) return MarshalError;
        // The original takes any 16-bit size; the receivers intern the name for the life of the
        // process. Here a hardpoint block above RPC_HARDPOINT_MAX_SIZE fails.
        if (record->HardpointSize > RPC_HARDPOINT_MAX_SIZE) {
            MarshalError = PACKET_DECODE_OVERRUN;
            return MarshalError;
        }
        if (!RPCWireFits(*this, record->HardpointSize)) MarshalError = PACKET_DECODE_OVERRUN;
        if (MarshalError != 0) return MarshalError;
        record->Hardpoint = static_cast<char*>(::operator new(record->HardpointSize, std::nothrow));
        if (record->Hardpoint == nullptr) return PACKET_NO_MEMORY;
        if (!stream.Get(record->Hardpoint, record->HardpointSize)) return MarshalError;
        // The original keeps a hardpoint without a terminator, which
        // RPCServerEquipHandle::AppendCopy then copies to the first zero byte past both blocks
        // and StringAlloc runs strlen on; here it is refused with the decoder's overrun error.
        if (record->HardpointSize != 0 && record->Hardpoint[record->HardpointSize - 1] != '\0') {
            MarshalError = PACKET_DECODE_OVERRUN;
            return MarshalError;
        }
    }
    return 0;
}
