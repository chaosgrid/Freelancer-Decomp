// The equipment wire records: RPCServerEquipHandle, its conversions from and to
// EquipDescVector, and the members of CServerEquipListPacketBase (0x24 SETEQUIPMENT,
// 0x25 SETCARGO and the channel-3 REQEQUIPMENT / REQCARGO). Compiled into both
// RemoteClient.dll and RemoteServer.dll. Declared in EquipmentCodecs.h and
// ServerChannelCodecs.h.
//
// Retail: RemoteClient.dll and RemoteServer.dll.

#include "EquipmentCodecs.h"
#include "ServerChannelCodecs.h"
#include "Common/EquipDesc.h" // EquipDesc, EquipDescVector, StringAlloc (0x24/0x25)
#include <new>

// --- equipment list (0x24 SETEQUIPMENT, 0x25 SETCARGO) ---

// RC 06b3a450 / RS 06bdc790: every record's hardpoint, then the record, then the
// list (nodes, dummy node, header). The handle pointer itself is left as it is.
RPCServerEquipHandle::~RPCServerEquipHandle() {
    if (m_Records == nullptr) return;
    for (std::list<RPCServerEquipRecord*>::iterator it = m_Records->begin();
        it != m_Records->end(); ++it) {
        RPCServerEquipRecord* record = *it;
        if (record != nullptr) {
            if (record->hardpoint != nullptr) ::operator delete(record->hardpoint);
            ::operator delete(record);
        }
    }
    delete m_Records;
}

// RC 06b3a820: the list is created on the first push_back; when that allocation fails the
// record is dropped.
void RPCServerEquipHandle::PushBack(RPCServerEquipRecord* record) {
    if (m_Records == nullptr) {
        m_Records = new (std::nothrow) std::list<RPCServerEquipRecord*>();
        if (m_Records == nullptr) return;
    }
    m_Records->push_back(record);
}

// RC 06b3a510 / RS 06bdc850. A record whose allocation fails is skipped. Fields are integer
// copies (health included); the hardpoint is re-allocated with the record's size and copied up
// to its terminator, not by size.
void RPCServerEquipHandle::AppendCopy(const RPCServerEquipHandle& source) {
    if (source.m_Records == nullptr) return;
    if (m_Records == nullptr) {
        m_Records = new (std::nothrow) std::list<RPCServerEquipRecord*>();
        if (m_Records == nullptr) return;
    }
    for (std::list<RPCServerEquipRecord*>::const_iterator it = source.m_Records->begin();
        it != source.m_Records->end(); ++it) {
        const RPCServerEquipRecord* from = *it;
        RPCServerEquipRecord* record = static_cast<RPCServerEquipRecord*>(
            ::operator new(sizeof(RPCServerEquipRecord), std::nothrow));
        if (record == nullptr) continue;
        record->hardpoint = nullptr;
        record->hardpointSize = from->hardpointSize;
        record->archID = from->archID;
        std::memcpy(&record->health, &from->health, sizeof(record->health));
        record->count = from->count;
        record->id = from->id;
        record->equipped = from->equipped;
        record->mission = from->mission;
        if (record->hardpointSize > 0) {
            record->hardpoint = static_cast<char*>(
                ::operator new(record->hardpointSize, std::nothrow));
            const char* text = from->hardpoint;
            char* out = record->hardpoint;
            char value;
            do {
                value = *text++;
                *out++ = value;
            } while (value != '\0');
        }
        m_Records->push_back(record);
    }
}

// RC 06b38210. End is read once; a record allocation is not checked, so a failure writes
// through null, reproduced on purpose. Health moves through x87. The hardpoint size is
// strlen + 1 truncated to 16 bits for both the stored size and the allocation, while the copy
// runs to the terminator.
void RPCServerEquipHandleFromVector(const EquipDescVector* source,
    RPCServerEquipHandle* handle, bool all) {
    const EquipDesc* end = source->m_End;
    for (const EquipDesc* desc = source->m_Begin; desc != end; ++desc) {
        if (!all && desc->m_Equipped != 0) continue;
        RPCServerEquipRecord* record = static_cast<RPCServerEquipRecord*>(
            ::operator new(sizeof(RPCServerEquipRecord), std::nothrow));
        // Retail's inlined record constructor zeroes every field (RC 06b38210); the copies below
        // overwrite all but mission and, for internal equipment, hardpointSize and hardpoint.
        if (record != nullptr) {
            record->archID = 0;
            record->count = 0;
            record->health = 0.0f;
            record->id = 0;
            record->equipped = 0;
            record->mission = 0;
            record->hardpointSize = 0;
            record->hardpoint = nullptr;
        }
        record->archID = desc->m_ArchID;
        record->count = desc->m_Count;
        record->health = desc->m_Health;
        record->id = desc->m_ID;
        record->equipped = desc->m_Equipped;
        if (!desc->IsInternal()) {
            const unsigned int length = (unsigned int)std::strlen(desc->m_Hardpoint) + 1;
            record->hardpointSize = (unsigned short)length;
            record->hardpoint = static_cast<char*>(
                ::operator new((unsigned short)length, std::nothrow));
            const char* text = desc->m_Hardpoint;
            char* out = record->hardpoint;
            char value;
            do {
                value = *text++;
                *out++ = value;
            } while (value != '\0');
        }
        handle->PushBack(record);
    }
}

// RS 06bd5130. Reserve(list size) first (Common's vector<EquipDesc> reserve inlined), then one
// default EquipDesc per non-null record, filled through Common's setters in retail order.
// Every caller passes a fresh vector, so the native insert never grows it here.
void RPCServerEquipVectorFromHandle(const RPCServerEquipHandle* handle,
    EquipDescVector* dest) {
    const std::list<RPCServerEquipRecord*>* list = handle->m_Records;
    if (list == nullptr) return;
    const unsigned int wanted = (unsigned int)list->size();
    const unsigned int capacity = (dest->m_Begin == nullptr)
        ? 0 : (unsigned int)(dest->m_Cap - dest->m_Begin);
    if (capacity < wanted) {
        EquipDesc* block = static_cast<EquipDesc*>(::operator new(sizeof(EquipDesc) * wanted));
        EquipDesc* out = block;
        for (EquipDesc* in = dest->m_Begin; in != dest->m_End; ++in, ++out) {
            new (out) EquipDesc(*in);
        }
        const unsigned int oldSize = (unsigned int)(dest->m_End - dest->m_Begin);
        ::operator delete(dest->m_Begin);
        dest->m_Cap = block + wanted;
        dest->m_End = block + oldSize;
        dest->m_Begin = block;
    }
    for (std::list<RPCServerEquipRecord*>::const_iterator it = list->begin();
        it != list->end(); ++it) {
        const RPCServerEquipRecord* record = *it;
        if (record == nullptr) continue;
        EquipDesc* slot = new (dest->m_End) EquipDesc();
        ++dest->m_End;
        slot->SetArchID(record->archID);
        slot->SetCount(record->count);
        slot->SetStatus(record->health);
        slot->SetID(record->id);
        slot->SetEquipped(record->equipped);
        if (record->hardpointSize > 0) {
            CacheString hardpoint;
            hardpoint.m_Value = StringAlloc(record->hardpoint, false);
            slot->SetHardpoint(hardpoint);
        } else {
            slot->MakeInternal();
        }
    }
}

// RC 06b4f860 (shared by 0x24/0x25 through vtable 06b6e0f4): the handle's contents,
// then the 4-byte handle itself.
CServerEquipListPacketBase::~CServerEquipListPacketBase() {
    delete m_Equipment;
}

// RC 06b3c510 / 06b3c770 (identical bodies). A failed handle allocation leaves the
// packet without one.
void CServerEquipListPacketBase::AssignEquipment(const RPCServerEquipHandle& source) {
    if (m_Equipment == nullptr) {
        m_Equipment = new (std::nothrow) RPCServerEquipHandle();
    }
    if (m_Equipment != nullptr) {
        m_Equipment->AppendCopy(source);
    }
}

// RS 06bdc770 / 06bdce60 (identical bodies).
void CServerEquipListPacketBase::ExtractEquipment(RPCServerEquipHandle* dest) const {
    if (m_Equipment != nullptr) {
        dest->AppendCopy(*m_Equipment);
    }
}

// RC 06b3c370 / 06b3c5d0, RS 06bdc590 / 06bdcc80.
unsigned int CServerEquipListPacketBase::Encode(unsigned char** bufferHolder,
    unsigned int capacity, unsigned int* outLength) {
    // A nonzero helper result is returned unchanged without touching m_MarshalError.
    RPCWireStream stream(*this, bufferHolder, capacity);
    stream.PutHeader();
    const unsigned int result = EncodeEquipment(stream);
    if (result != 0) return result;
    return stream.FinishEncodeSuccess(outLength);
}

// RC 06b3c440 / 06b3c6a0, RS 06bdc660 / 06bdcd50.
unsigned int CServerEquipListPacketBase::Decode(const unsigned char* buffer,
    unsigned int size, unsigned int* outLength) {
    RPCWireStream stream(*this, const_cast<unsigned char*>(buffer), size);
    const unsigned int result = DecodeEquipment(stream);
    if (result != 0) return result;
    return stream.Finish(outLength, false);
}

// RC 06b4f8d0 / RS 06becfb0. Wire: u16 count (list size truncated), then per record in list
// order: count, health (x87), archID, u16 id, byte equipped, byte mission, u16
// hardpointSize, hardpointSize raw bytes. The walk covers the whole list, not the truncated
// count. A failed reservation returns 0x16 without rewriting the sticky m_MarshalError.
unsigned int CServerEquipListPacketBase::EncodeEquipment(RPCWireStream& stream) {
    const std::list<RPCServerEquipRecord*>* countList =
        (m_Equipment != nullptr) ? m_Equipment->m_Records : nullptr;
    const unsigned short count =
        (countList != nullptr) ? (unsigned short)countList->size() : (unsigned short)0;
    if (!stream.Put(&count, 2)) return PACKET_ENCODE_OVERFLOW;
    if (count == 0) return 0;
    // The list is fetched again after the count write; a null holder ends the encode
    // successfully.
    const std::list<RPCServerEquipRecord*>* list =
        (m_Equipment != nullptr) ? m_Equipment->m_Records : nullptr;
    if (list == nullptr) return 0;
    for (std::list<RPCServerEquipRecord*>::const_iterator it = list->begin();
        it != list->end(); ++it) {
        const RPCServerEquipRecord* record = *it;
        if (!stream.Put(&record->count, 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutFloat(record->health)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&record->archID, 4)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&record->id, 2)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&record->equipped, 1)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&record->mission, 1)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.Put(&record->hardpointSize, 2)) return PACKET_ENCODE_OVERFLOW;
        if (!stream.PutBlock(record->hardpoint, record->hardpointSize)) return PACKET_ENCODE_OVERFLOW;
    }
    return 0;
}

// RC 06b4fb10 / RS 06bed1f0. The decoded records are appended to whatever handle the packet
// already has. A record whose allocation fails is skipped; retail links a record only after its
// last field and leaks it when a field fails; the port links it first, so the packet frees it.
// Hardpoint body: RC bounds-checks it before the cursor moves and returns 5 on a failed
// allocation; RS allocates first in retail, with no prior check and no null test; the port
// follows RC.
unsigned int CServerEquipListPacketBase::DecodeEquipment(RPCWireStream& stream) {
    unsigned short count;
    if (!stream.Get(&count, 2)) return m_MarshalError;
    if (count == 0) return 0;
    if (m_Equipment == nullptr) {
        m_Equipment = new (std::nothrow) RPCServerEquipHandle();
    }
    for (unsigned short index = 0; index < count; ++index) {
        RPCServerEquipRecord* record = static_cast<RPCServerEquipRecord*>(
            ::operator new(sizeof(RPCServerEquipRecord), std::nothrow));
        if (record == nullptr) continue;
        record->archID = 0;
        record->count = 0;
        record->health = 0.0f;
        record->id = 0;
        record->equipped = 0;
        record->mission = 0;
        record->hardpointSize = 0;
        record->hardpoint = nullptr;
        // Retail links the record after its last field and leaks it when one fails; the port
        // links it first, so the packet frees it.
        m_Equipment->PushBack(record);
        if (!stream.Get(&record->count, 4)) return m_MarshalError;
        if (!stream.Get(&record->health, 4)) return m_MarshalError;
        if (!stream.Get(&record->archID, 4)) return m_MarshalError;
        if (!stream.Get(&record->id, 2)) return m_MarshalError;
        if (!stream.Get(&record->equipped, 1)) return m_MarshalError;
        if (!stream.Get(&record->mission, 1)) return m_MarshalError;
        if (!stream.Get(&record->hardpointSize, 2)) return m_MarshalError;
        // Retail takes any 16-bit size; the receivers intern the name for the life of the
        // process. The port fails a hardpoint block above RPC_HARDPOINT_MAX_SIZE.
        if (record->hardpointSize > RPC_HARDPOINT_MAX_SIZE) {
            m_MarshalError = PACKET_DECODE_OVERRUN;
            return m_MarshalError;
        }
        if (!RPCWireFits(*this, record->hardpointSize)) m_MarshalError = PACKET_DECODE_OVERRUN;
        if (m_MarshalError != 0) return m_MarshalError;
        record->hardpoint = static_cast<char*>(::operator new(record->hardpointSize, std::nothrow));
        if (record->hardpoint == nullptr) return PACKET_NO_MEMORY;
        if (!stream.Get(record->hardpoint, record->hardpointSize)) return m_MarshalError;
        // Retail (RC 06b4fd4f / RS 06bed1f0) keeps a hardpoint without a terminator, which
        // RPCServerEquipHandle::AppendCopy then copies to the first zero byte past both blocks
        // and StringAlloc runs strlen on; the port refuses it with the decoder's overrun error.
        if (record->hardpointSize != 0 && record->hardpoint[record->hardpointSize - 1] != '\0') {
            m_MarshalError = PACKET_DECODE_OVERRUN;
            return m_MarshalError;
        }
    }
    return 0;
}
