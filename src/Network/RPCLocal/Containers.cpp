// The container serializer: builds, copies and frees the std::list-shaped containers (equipment
// handles and collision-group lists) that seven packet types carry in their payload. The
// layouts are documented at the top of Containers.h. The FmtStr flatten helpers are at the end.
//
// Retail: rpclocal.dll.

#include "Containers.h"
#include "Payloads.h"
#include "ContainersInternal.h"

// EquipDesc::IsInternal and MakeInternal are the hardpoint gate on both sides of the wire.
#include "Common/CmnMisc.h"
#include "PacketClasses.h"
#include "Port/BitCast.h"

#include <cstddef>
#include <cstring>
#include <map>
#include <new>
#include <string>

// Ownership, as retail has it:
//   * the equipment handle (the payload of the four EQUIPMENT/CARGO types) owns its
//     list header, its dummy node, every node, every record and every hardpoint
//     string that hangs off a record;
//   * the collision-group list header IS the payload, and owns its dummy node and every
//     node;
//   * the EquipDescList and std::vector<EquipDesc> the receivers build are stack
//     temporaries that die with the call.
//
// Retail's per-type packet classes do the allocation and the teardown in their own
// constructor/destructor, and so does this port (PacketRegistry.cpp); what is left
// here are the list and handle primitives those bodies and the codecs share.

// ===========================================================================
// Small helpers. Retail calls MSVCRT's VC6 operator new, which returns NULL on failure, and
// operator delete directly. The port uses std::nothrow and tests the result
// only where the retail site does: a new-expression with an initializer is tested, a bare
// operator new call is not (a failure faults on the next store, in retail and here alike).
// ===========================================================================

// Helpers local to this file.
namespace
{
    // Retail's inline strlen, with no null test in front.
    unsigned int RPCContainerStringLength(const char* text) {
        unsigned int length = 0;
        while (text[length] != '\0') {
            ++length;
        }
        return length;
    }

    // Untested new(sizeWithNul), then retail's byte loop, bounded by the terminator, not by
    // the size it allocated.
    char* RPCContainerCopyString(const char* text, unsigned int sizeWithNul) {
        char* block = static_cast<char*>(::operator new(sizeWithNul, std::nothrow));
        char* out = block;
        char byte;
        do {
            byte = *text;
            ++text;
            *out = byte;
            ++out;
        } while (byte != '\0');
        return block;
    }

    void RPCContainerFreeRecord(RPCEquipWireRecord* record) {
        // One record of RPCEquipWireHandle::Destroy. The HardpointSize field is NOT consulted.
        if (record == nullptr) {
            return;
        }
        if (record->Hardpoint != nullptr) {
            ::operator delete(record->Hardpoint);
        }
        ::operator delete(record);
    }
} // namespace

// ===========================================================================
// ===========================================================================
// Retail: 0x06d913e0
RPCEquipWireListHeader* RPCEquipWireHandle::GetList() const {
    return m_List;
}

// ===========================================================================
// push_back. When the handle is still null it first builds the list (header and self-linked
// dummy node), then links a new node in front of the dummy.
// ===========================================================================
// The "build the list" half. Retail inlines it twice, identically: in push_back and in the
// deep copy. The header allocation is tested and a null header is stored into the
// handle all the same before the caller bails out on it; the dummy's allocation is untested.
RPCEquipWireListHeader* RPCEquipWireHandle::BuildList() {
    RPCEquipWireListHeader* header =
        static_cast<RPCEquipWireListHeader*>(::operator new(sizeof(RPCEquipWireListHeader),
                                                             std::nothrow));
    if (header != nullptr) {
        // Allocator is the list's (empty) allocator object: retail copies one byte of an
        // allocator temporary that holds no value.
        header->Allocator = 0;
        RPCEquipWireNode* dummy =
            static_cast<RPCEquipWireNode*>(::operator new(sizeof(RPCEquipWireNode),
                                                           std::nothrow));
        dummy->Next = dummy;
        dummy->Prev = dummy;
        dummy->Value = nullptr;   // never written by retail; the dummy's value is never read
        header->Head = dummy;
        header->Size = 0;
    }
    m_List = header;
    return header;
}

// Helpers local to this file.
namespace
{
    // The common half of push_back, which the deep copy also inlines. The node's allocation is
    // untested.
    void RPCEquipHandleLinkBack(RPCEquipWireListHeader* header, RPCEquipWireRecord* record) {
        RPCEquipWireNode* dummy = header->Head;
        RPCEquipWireNode* tail = dummy->Prev;
        RPCEquipWireNode* node =
            static_cast<RPCEquipWireNode*>(::operator new(sizeof(RPCEquipWireNode), std::nothrow));
        node->Next = dummy;
        // As in the original: when the dummy's prev is still null the new node becomes its own
        // predecessor. The dummy is always self-linked, so this never fires; reproduced anyway.
        if (tail == nullptr) {
            tail = node;
        }
        node->Prev = tail;
        dummy->Prev = node;
        node->Prev->Next = node;
        node->Value = record;
        ++header->Size;
    }
} // namespace

// Retail: 0x06d91580
void RPCEquipWireHandle::PushBack(RPCEquipWireRecord* record) {
    if (m_List == nullptr && BuildList() == nullptr) {
        return;
    }
    RPCEquipHandleLinkBack(m_List, record);
}

// ===========================================================================
// The handle's destructor
// ===========================================================================
// Retail: 0x06d91340
void RPCEquipWireHandle::Destroy() {
    // The handle itself is not tested.
    if (m_List == nullptr) {
        return;
    }
    // Phase 1: free the records, leaving the chain intact. The loop bound re-reads
    // the handle's dummy every round.
    for (RPCEquipWireNode* node = m_List->Head->Next; node != m_List->Head;
         node = node->Next) {
        RPCContainerFreeRecord(node->Value);
    }
    // Phase 2: the handle is re-read and re-tested, then every node is
    // unlinked and freed with the size decremented as retail does, then the dummy.
    RPCEquipWireListHeader* header = m_List;
    if (header == nullptr) {
        return;
    }
    RPCEquipWireNode* dummy = header->Head;
    RPCEquipWireNode* node = dummy->Next;
    while (node != dummy) {
        RPCEquipWireNode* next = node->Next;
        node->Prev->Next = node->Next;
        node->Next->Prev = node->Prev;
        ::operator delete(node);
        --header->Size;
        node = next;
    }
    ::operator delete(dummy);
    header->Head = nullptr;
    header->Size = 0;
    ::operator delete(header);
    // Retail leaves the caller's handle pointing at the freed header; the port nulls it. The
    // release runs on the receiver statics, whose handle is filled again by the next packet
    // before anything reads it.
    m_List = nullptr;
}

// Retail runs Destroy on every handle object on both the normal and the unwind path.
__declspec(dllexport) RPCEquipWireHandle::~RPCEquipWireHandle() {
    Destroy();
}

// ===========================================================================
// Deep copy, `this` = the destination handle, argument = the source.
//
// Retail bails out at once when the SOURCE has no list, lazily builds the destination list,
// then per source node allocates a fresh record (a null one skips the node), copies the
// scalar fields -- including Mission -- and, when HardpointSize is non-zero, copies
// the name up to its NUL.
// ===========================================================================
// Retail: 0x06d913f0
void RPCEquipWireHandle::Copy(const RPCEquipWireHandle* source) {
    if (source->m_List == nullptr) {
        return;
    }
    if (m_List == nullptr && BuildList() == nullptr) {
        return;
    }
    // The loop bound re-reads the source's dummy every round.
    for (const RPCEquipWireNode* node = source->m_List->Head->Next; node != source->m_List->Head;
         node = node->Next) {
        const RPCEquipWireRecord* from = node->Value;
        RPCEquipWireRecord* to =
            static_cast<RPCEquipWireRecord*>(::operator new(sizeof(RPCEquipWireRecord),
                                                             std::nothrow));
        if (to == nullptr) {
            continue;
        }
        RPCContainerInitRecord(to);
        to->HardpointSize = from->HardpointSize;
        to->ArchID = from->ArchID;
        to->Health = from->Health;
        to->Count = from->Count;
        to->ID = from->ID;
        to->Equipped = from->Equipped;
        to->Mission = from->Mission;
        if (to->HardpointSize != 0) {
            to->Hardpoint = RPCContainerCopyString(from->Hardpoint, to->HardpointSize);
        }
        RPCEquipHandleLinkBack(m_List, to);
    }
}

// The payload's four bytes hold a POINTER to the handle, not the handle itself: retail
// allocates the handle with operator new(4), stores its address in the payload and hands THAT
// address to RPCEquipWireHandle::Copy as the destination. The receiver reads the same dword
// back and passes it as the SOURCE (ExtractEquipHandle). Both indirections are reproduced.
// Retail: 0x06d8fa90
void CRPCEquipListPacket::AssignEquipHandle(const RPCEquipWireHandle* source) {
    if (EquipHandle == nullptr) {
        RPCEquipWireHandle* handle =
            static_cast<RPCEquipWireHandle*>(::operator new(sizeof(RPCEquipWireHandle),
                                                             std::nothrow));
        if (handle != nullptr) {
            handle->ClearList();
        }
        EquipHandle = handle;
    }
    if (EquipHandle != nullptr) {
        EquipHandle->Copy(source);
    }
}

// ===========================================================================
// The inverse.
// ===========================================================================
// Retail: 0x06d95d20
void CRPCEquipListPacket::ExtractEquipHandle(RPCEquipWireHandle* dest) const {
    if (EquipHandle != nullptr) {
        dest->Copy(EquipHandle);
    }
}

// ===========================================================================
// std::vector<EquipDesc> -> handle. With all clear only the UNequipped items
// travel (the cargo half).
// ===========================================================================
// Retail: 0x06d8c750
void RPCEquipHandleFromVector(RPCEquipWireHandle* handle,
                              const EquipDescVector* source,
                              bool all) {
    const EquipDesc* item = source->begin();
    const EquipDesc* end = source->End;

    for (; item != end; ++item) {
        if (!all && item->Equipped) {
            continue;
        }
        // The null test skips only the zeroing; the stores below then go through the null
        // pointer exactly as retail's do.
        RPCEquipWireRecord* record =
            static_cast<RPCEquipWireRecord*>(::operator new(sizeof(RPCEquipWireRecord),
                                                             std::nothrow));
        if (record != nullptr) {
            RPCContainerInitRecord(record);
        }
        record->ArchID = item->ArchID;
        record->Count = item->Count;
        record->Health = item->Health;
        record->ID = item->ID;
        record->Equipped = item->Equipped;

        // EquipDesc::IsInternal() is the ONLY gate: a non-internal hardpoint
        // travels even when it is the empty string, as size 1 and a lone NUL. The size is
        // stored before the allocation it sizes.
        if (!item->IsInternal()) {
            record->HardpointSize =
                (unsigned short)(RPCContainerStringLength(item->Hardpoint.Value) + 1);
            record->Hardpoint = RPCContainerCopyString(item->Hardpoint.Value, record->HardpointSize);
        }
        handle->PushBack(record);
    }
}

// ===========================================================================
// Handle -> std::vector<EquipDesc>
// ===========================================================================
void RPCEquipDescVectorRelease(EquipDescVector* vector) {
    // As retail inlines it: _Destroy(first, last) then operator delete(first). EquipDesc owns no
    // heap (its hardpoint is an interned StringAlloc string).
    for (EquipDesc* it = vector->begin(); it != vector->End; ++it) {
        it->~EquipDesc();
    }
    ::operator delete(vector->begin());
    vector->Begin = nullptr;
    vector->End = nullptr;
    vector->Cap = nullptr;
}

// Retail: 0x06d84d60
__declspec(dllexport) void RPCEquipVectorFromHandle(EquipDescVector* dest,
                              const RPCEquipWireHandle* source) {
    const RPCEquipWireListHeader* header = source->GetList();
    if (header == nullptr) {
        return;
    }

    // Retail reserves size elements (moving any existing ones in). Every caller hands in a
    // fresh, empty vector, so the port just replaces the block; on an empty vector the two
    // are the same. The allocation is untested.
    const unsigned int wanted = header->Size;
    if (wanted != 0) {
        RPCEquipDescVectorRelease(dest);
        EquipDesc* block = static_cast<EquipDesc*>(
            ::operator new(sizeof(EquipDesc) * wanted, std::nothrow));
        dest->Begin = block;
        dest->End = block;
        dest->Cap = block + wanted;
    }

    const RPCEquipWireNode* dummy = header->Head;
    for (const RPCEquipWireNode* node = dummy->Next; node != dummy; node = node->Next) {
        const RPCEquipWireRecord* record = node->Value;
        if (record == nullptr) {
            continue;
        }
        // Retail inserts a default EquipDesc at end and runs the setters on it in this order;
        // the reserved block never reallocates, so constructing in place is the same object.
        EquipDesc* slot = new (dest->End) EquipDesc();
        ++dest->End;
        slot->SetArchID(record->ArchID);
        slot->SetCount(record->Count);
        slot->SetStatus(record->Health);
        slot->SetID(record->ID);
        slot->SetEquipped(record->Equipped);
        // Interning is not cosmetic: SetHardpoint just stores the pointer, and the RECORD's
        // copy is freed with the packet.
        if (record->HardpointSize != 0) {
            CacheString hp;
            hp.Value = StringAlloc(record->Hardpoint, false);
            slot->SetHardpoint(hp);
        } else {
            slot->MakeInternal();
        }
    }
}

// ===========================================================================
// Handle -> equipment list
//
// Retail builds its EquipDescList with COMMON.DLL std::list<EquipDesc>::_Buynode; the element
// is a default EquipDesc filled through the five setters in this order, then SetHardpoint
// (interned) or MakeInternal. Appending is a raw tail insert, NOT AddEquipmentItem -- retail
// does no combinable merging here. The original has the rebuild inline in its two receivers,
// DeliverReqEquipment and DeliverReqCargo (PayloadChannel3.cpp).
// ===========================================================================
__declspec(dllexport) void RPCEquipListFromHandle(EquipDescList& dest, const RPCEquipWireHandle* source) {
    const RPCEquipWireListHeader* header = source->GetList();
    if (header == nullptr) {
        // A null list means an empty EquipDescList, not a failure.
        return;
    }

    const RPCEquipWireNode* dummy = header->Head;
    for (const RPCEquipWireNode* node = dummy->Next; node != dummy; node = node->Next) {
        // The record is used with no test.
        const RPCEquipWireRecord* record = node->Value;
        EquipDesc desc;
        desc.SetArchID(record->ArchID);
        desc.SetCount(record->Count);
        desc.SetStatus(record->Health);
        desc.SetID(record->ID);
        desc.SetEquipped(record->Equipped);
        // A zero length is the internal case. Interning is not cosmetic: SetHardpoint only
        // stores the pointer, and the RECORD's copy dies with the packet.
        if (record->HardpointSize != 0) {
            CacheString hardpoint;
            hardpoint.Value = StringAlloc(record->Hardpoint, false);
            desc.SetHardpoint(hardpoint);
        } else {
            desc.MakeInternal();
        }
        dest.Add(desc);
    }
}

// ===========================================================================
// Equipment list -> handle, the loop inlined in IServerImpl::ReqEquipment
//
// ArchID, Count, Health, ID and Equipped copy across by name; internal equipment
// (IsInternal) sends no hardpoint, else strlen + 1 into HardpointSize and the copy into
// Hardpoint.
//
// Retail leaves the record's Mission at zero: REQEQUIPMENT/REQCARGO do not carry it; only
// ch2 0x03 CHARACTERINFO does. Kept as in the original.
// ===========================================================================
void RPCEquipHandleFromList(RPCEquipWireHandle* handle, const EquipDescList& source) {
    for (std::list<EquipDesc>::const_iterator it = source.begin();
         it != source.end(); ++it) {
        // The null test skips only the zeroing; the stores below then go through the null
        // pointer exactly as retail's do.
        RPCEquipWireRecord* record =
            static_cast<RPCEquipWireRecord*>(::operator new(sizeof(RPCEquipWireRecord),
                                                             std::nothrow));
        if (record != nullptr) {
            RPCContainerInitRecord(record);
        }
        record->ArchID = it->ArchID;
        record->Count = it->Count;
        record->Health = it->Health;
        record->ID = it->ID;
        record->Equipped = it->Equipped;

        // The ONLY gate is IsInternal(), so an empty but non-internal
        // hardpoint travels as size 1 and a lone terminator. No null test on the hardpoint
        // (a non-internal one always points at an interned string). The size is written
        // BEFORE the allocation it sizes.
        if (!it->IsInternal()) {
            record->HardpointSize =
                (unsigned short)(RPCContainerStringLength(it->Hardpoint.Value) + 1);
            record->Hardpoint = RPCContainerCopyString(it->Hardpoint.Value, record->HardpointSize);
        }
        handle->PushBack(record);
    }
}

// ===========================================================================
// Collision groups
// ===========================================================================

// The payload's own list header.
// Retail: 0x06d8f7d0
__declspec(dllexport) const RPCCollisionGroupList* RPCPacketCollisionGroups(const CDAPacket* packet) {
    return &static_cast<const CRPCCollisionGroupPacket*>(packet)->Wire;
}

// Stand-in for the create-object record constructors' std::list ctor, which builds the dummy
// node (the packet classes build theirs in their constructors in PacketRegistry.cpp). The
// dummy's allocation is untested.
void RPCCollisionGroupList::Init() {
    if (Head != nullptr) {
        return;   // already constructed
    }
    RPCCollisionGroupNode* dummy =
        static_cast<RPCCollisionGroupNode*>(::operator new(sizeof(RPCCollisionGroupNode),
                                                            std::nothrow));
    dummy->Next = dummy;
    dummy->Prev = dummy;
    dummy->Value.ID = 0;   // the dummy's value is never read
    dummy->Value.HealthBits = 0;
    Allocator = 0;
    Head = dummy;
    Size = 0;
}

// List assignment in retail's three phases from an array of 8-byte values; the phases
// live in AssignRange (Containers.h).
void RPCCollisionGroupList::Assign(const RPCCollisionGroupDescMirror* items,
                                   unsigned int count) {
    Init();
    AssignRange(items, items + count);
}

// The payload list = source. Retail's self-assignment test (`payload ==
// &source`) has no counterpart: both callers pass a packet the factory has just created, so
// the destination is never the caller's list.
// Retail: 0x06d8f710
void CRPCCollisionGroupPacket::AssignGroups(const std::list<CollisionGroupDesc>& source) {
    Wire.AssignRange(source.begin(), source.end());
}

// ===========================================================================
// The CREATELOOT list (ch2 0x28)
// ===========================================================================

// The CREATELOOT list header in the payload.
// Retail: 0x06d931b0
__declspec(dllexport) const RPCLootWireList* RPCPacketLootList(const CDAPacket* packet) {
    return &static_cast<const CServerCreateLootPacket*>(packet)->Wire.Items;
}

// Stand-in for the CREATELOOT packet constructor's list constructor; untested allocation.
void CServerCreateLootPacket::InitLootList() {
    RPCLootWireList* list = &Wire.Items;
    if (list->Head != nullptr) {
        return;   // already constructed
    }
    RPCLootWireNode* dummy =
        static_cast<RPCLootWireNode*>(::operator new(sizeof(RPCLootWireNode),
                                                      std::nothrow));
    dummy->Next = dummy;
    dummy->Prev = dummy;
    unsigned char* value = reinterpret_cast<unsigned char*>(&dummy->Value);
    for (unsigned int i = 0; i < (unsigned int)sizeof(RPCLootWireRecord); ++i) {
        value[i] = 0;   // the dummy's value is never read
    }
    list->Allocator = 0;
    list->Head = dummy;
    list->Size = 0;
}

// push_back: an untested node allocation, the value copied field by field.
// Retail: 0x06d93160
void CServerCreateLootPacket::PushBackLoot(const RPCLootWireRecord& record) {
    InitLootList();
    RPCLootWireList* list = &Wire.Items;
    RPCLootWireNode* dummy = list->Head;
    RPCLootWireNode* tail = dummy->Prev;
    RPCLootWireNode* newNode =
        static_cast<RPCLootWireNode*>(::operator new(sizeof(RPCLootWireNode),
                                                      std::nothrow));
    newNode->Next = dummy;
    if (tail == nullptr) {
        // As in the original (never fires on a self-linked dummy).
        tail = newNode;
    }
    newNode->Prev = tail;
    dummy->Prev = newNode;
    newNode->Prev->Next = newNode;
    newNode->Value = record;
    ++list->Size;
}

// ===========================================================================
// The reputation relation list (ch2 0x29, 0x2b)
// ===========================================================================

void RPCRelationListPushBack(RPCRelationList* list, const RPCRelation& value) {
    // The value lives in its own new(8) block, stored through with no test.
    RPCRelation* block =
        static_cast<RPCRelation*>(::operator new(sizeof(RPCRelation), std::nothrow));
    block->GroupID = value.GroupID;
    block->FeelingBits = value.FeelingBits;
    list->Link(block);
}

// Retail: 0x06d8cad0
void RPCRelationList::Link(RPCRelation* block) {
    // The dummy is read untested: every list this reaches was built by its packet's
    // constructor. The node's allocation is untested as well.
    RPCRelationNode* dummy = Head;
    RPCRelationNode* tail = dummy->Prev;
    RPCRelationNode* newNode =
        static_cast<RPCRelationNode*>(::operator new(sizeof(RPCRelationNode),
                                                      std::nothrow));
    newNode->Next = dummy;
    if (tail == nullptr) {
        tail = newNode;
    }
    newNode->Prev = tail;
    dummy->Prev = newNode;
    newNode->Prev->Next = newNode;
    newNode->Value = block;
    ++Size;
}

// ===========================================================================
// The mission-objective record list (ch2 0x35)
// ===========================================================================

// Retail: 0x06d8fc10
void RPCMissionObjectiveList::PushBack(RPCMissionObjectiveRecord* record) {
    // A null record is silently dropped and neither counter moves (retail's own test).
    if (record == nullptr) {
        return;
    }
    // The dummy is read untested: the packet constructor built it.
    RPCMissionObjectiveNode* dummy = Head;
    RPCMissionObjectiveNode* tail = dummy->Prev;
    // Untested allocation.
    RPCMissionObjectiveNode* newNode =
        static_cast<RPCMissionObjectiveNode*>(
            ::operator new(sizeof(RPCMissionObjectiveNode), std::nothrow));
    newNode->Next = dummy;
    if (tail == nullptr) {
        tail = newNode;
    }
    newNode->Prev = tail;
    dummy->Prev = newNode;
    newNode->Prev->Next = newNode;
    newNode->Value = record;
    ++Size;
}

// Retail: 0x06d8fc60
__declspec(dllexport) const RPCMissionObjectiveRecord* RPCMissionObjectiveListAt(
    const RPCMissionObjectiveList* list, unsigned int index) {
    // The dummy is read untested.
    const RPCMissionObjectiveNode* dummy = list->Head;
    const RPCMissionObjectiveNode* node = dummy->Next;
    unsigned int at = 0;
    while (node != dummy) {
        if (at == index) {
            return node->Value;
        }
        node = node->Next;
        ++at;
    }
    return nullptr;
}

// ===========================================================================
// The seam between the retail-shaped containers some payloads still keep (the equipment
// handle, the SETCOLLISIONGROUPS / REQCOLLISIONGROUPS collision image) and the Common.dll
// types the shared CEqObjCreateInfo (src/include/Server/CreateInfo.h) really holds. See
// the declarations in Containers.h.
// ===========================================================================

// Helpers local to this file.
namespace
{
    // One CollisionGroupDesc as retail's node copy moves it: two dwords, the first holding the
    // ushort id and the struct's two padding bytes.
    void RPCCollisionGroupDescDecode(CollisionGroupDesc& desc, unsigned int idWord,
                                     unsigned int healthBits) {
        desc.ID = (unsigned short)(idWord & 0xffff);
        desc.Pad02 = (unsigned short)(idWord >> 16);
        std::memcpy(&desc.Health, &healthBits, sizeof(healthBits));
    }
} // namespace

// std::list assignment. The receiver's static has been cleared since the previous
// packet, so in practice only the append runs.
__declspec(dllexport) void RPCCollisionGroupListFromWire(std::list<CollisionGroupDesc>& dest,
                                   const RPCCollisionGroupList* source) {
    const RPCCollisionGroupNode* dummy = source->Head;
    const RPCCollisionGroupNode* node = dummy->Next;
    std::list<CollisionGroupDesc>::iterator it = dest.begin();
    while (it != dest.end() && node != dummy) {
        RPCCollisionGroupDescDecode(*it, node->Value.ID, node->Value.HealthBits);
        ++it;
        node = node->Next;
    }
    dest.erase(it, dest.end());
    while (node != dummy) {
        CollisionGroupDesc desc;
        RPCCollisionGroupDescDecode(desc, node->Value.ID, node->Value.HealthBits);
        dest.push_back(desc);
        node = node->Next;
    }
}

// Helpers local to this file.
namespace
{
    // Inlined in RPCCreateObjectHeaderWrite: one wire record per EquipDesc, with NO equipped
    // filter (this is not RPCEquipHandleFromVector's cargo path). Health goes through x87; the
    // same field map and IsInternal() gate as RPCEquipHandleFromList.
    void RPCEquipHandleFromEquipDescVector(RPCEquipWireHandle* handle,
                                           const EquipDescVector& source) {
        for (const EquipDesc* item = source.begin(); item != source.End; ++item) {
            // The null test skips only the zeroing; the stores go through the result either way.
            RPCEquipWireRecord* record =
                static_cast<RPCEquipWireRecord*>(::operator new(sizeof(RPCEquipWireRecord),
                                                                 std::nothrow));
            if (record != nullptr) {
                RPCContainerInitRecord(record);
            }
            record->ArchID = item->ArchID;
            record->Count = item->Count;
            record->Health = item->Health;
            record->ID = item->ID;
            record->Equipped = item->Equipped;
            // The size is stored before the allocation it sizes.
            if (!item->IsInternal()) {
                record->HardpointSize =
                    (unsigned short)(RPCContainerStringLength(item->Hardpoint.Value) + 1);
                record->Hardpoint = RPCContainerCopyString(item->Hardpoint.Value, record->HardpointSize);
            }
            handle->PushBack(record);
        }
    }

    // Retail appends through COMMON.DLL::std::vector<EquipDesc>::insert(end, 1, value);
    // VC6 grows that by doubling. The block comes from ::operator new because
    // ~EquipDescVector releases it with ::operator delete.
    void RPCEquipDescVectorPushBack(EquipDescVector& vector, const EquipDesc& item) {
        if (vector.End == vector.Cap) {
            const unsigned int count = (unsigned int)(vector.End - vector.begin());
            const unsigned int newCap = (count == 0) ? 1u : count * 2;
            // VC6 allocator<EquipDesc>::allocate: a bare operator new, no test.
            EquipDesc* block = static_cast<EquipDesc*>(
                ::operator new(sizeof(EquipDesc) * newCap, std::nothrow));
            for (unsigned int index = 0; index < count; ++index) {
                new (&block[index]) EquipDesc(vector.begin()[index]);
            }
            ::operator delete(vector.begin());
            vector.Begin = block;
            vector.End = block + count;
            vector.Cap = block + newCap;
        }
        new (vector.End) EquipDesc(item);
        ++vector.End;
    }

    // Inlined in RPCCreateObjectHeaderRead. Per node a default EquipDesc is APPENDED to the
    // record's vector and the setters run on it in this order (note SetStatus last), then
    // SetHardpoint (interned) or MakeInternal. Unlike RPCEquipVectorFromHandle there is no
    // null-record test here.
    void RPCEquipDescVectorAppendFromHandle(EquipDescVector& dest,
                                            const RPCEquipWireHandle* source) {
        const RPCEquipWireListHeader* header = source->GetList();
        if (header == nullptr) {
            return;
        }
        const RPCEquipWireNode* dummy = header->Head;
        for (const RPCEquipWireNode* node = dummy->Next; node != dummy; node = node->Next) {
            const RPCEquipWireRecord* record = node->Value;
            EquipDesc blank;
            RPCEquipDescVectorPushBack(dest, blank);
            EquipDesc& slot = *(dest.End - 1);
            slot.SetArchID(record->ArchID);
            slot.SetCount(record->Count);
            slot.SetID(record->ID);
            slot.SetEquipped(record->Equipped);
            slot.SetStatus(record->Health);
            if (record->HardpointSize != 0) {
                CacheString hardpoint;
                hardpoint.Value = StringAlloc(record->Hardpoint, false);
                slot.SetHardpoint(hardpoint);
            } else {
                slot.MakeInternal();
            }
        }
    }
} // namespace

// ===========================================================================
// The create-object header (ch2 0x04 CREATESHIP, 0x42 CREATESOLAR)
//
// RPCCreateObjectHeaderWrite and RPCCreateObjectHeaderRead on the shared CEqObjCreateInfo; the
// wire side is laid out in Containers.h.
// ===========================================================================

// The abstract base's constructor part, inlined into both packet constructors in the same
// order: the four ids, then the costume fields and the id block zeroed from the last one
// back, the voice id and position, the identity quaternion, the hit points, the loadout and
// the handle. Nothing is tested. The two Common.dll containers that follow are the derived
// RPCCreateObjectWire's members.
RPCCreateObjectHead::RPCCreateObjectHead() {
    ObjID = 0;
    ArchetypeNickname = 0;
    DockingBaseID = 0;
    VibeGroupID = 0;
    IDs = nullptr;
    IDCount = 0;
    CostumeRightHand = 0;
    CostumeLeftHand = 0;
    CostumeBody = 0;
    CostumeHead = 0;
    VoiceID = 0;
    PosX = 0.0f;
    PosY = 0.0f;
    PosZ = 0.0f;
    OrientW = 1.0f;
    OrientX = 0.0f;
    OrientY = 0.0f;
    OrientZ = 0.0f;
    HitPts = 0;
    LoadoutID = 0;
    Equipment.ClearList();
}

// The tail of the base part of both packet destructors: the handle through
// RPCEquipWireHandle::Destroy, then the id block freed (no nulling). The two containers above
// it in memory were destroyed first by the derived RPCCreateObjectWire's member destructors,
// which is also retail's unwind order.
RPCCreateObjectHead::~RPCCreateObjectHead() {
    // The handle goes first; its own member destructor then finds it null.
    Equipment.Destroy();
    if (IDs != nullptr) {
        ::operator delete(IDs);
    }
}

// Retail: 0x06d8c830
void RPCCreateObjectHeaderWrite(RPCCreateObjectWire* wire,
                                const CEqObjCreateInfo& source) {
    wire->ObjID = source.ObjID;
    wire->ArchetypeNickname = source.ArchetypeNickname;
    wire->DockingBaseID = source.DockingBaseID;
    wire->VibeGroupID = source.VibeGroupID;
    wire->CostumeHead = source.CostumeHead;
    wire->CostumeBody = source.CostumeBody;
    wire->CostumeLeftHand = source.CostumeLeftHand;
    wire->CostumeRightHand = source.CostumeRightHand;

    // An untested new(count << 2), made unconditionally (a count of 0 included), then a
    // signed-guarded copy with no bound. A Costume holds at most eight accessories, so a
    // CEqObjCreateInfo built from one never carries a larger count.
    const int count = source.CostumeAccessoryCount;
    wire->IDCount = count;
    unsigned int* block = static_cast<unsigned int*>(
        ::operator new((unsigned int)count << 2, std::nothrow));
    wire->IDs = block;
    const unsigned int* accessory = &source.CostumeAccessory[0];
    for (int i = 0; i < count; ++i) {
        block[i] = accessory[i];
    }

    wire->VoiceID = source.VoiceID;
    wire->PosX = source.Position.x;
    wire->PosY = source.Position.y;
    wire->PosZ = source.Position.z;
    wire->OrientW = source.Orientation.w;
    wire->OrientX = source.Orientation.x;
    wire->OrientY = source.Orientation.y;
    wire->OrientZ = source.Orientation.z;
    wire->HitPts = (unsigned int)source.HitPts;
    wire->LoadoutID = source.LoadoutID;

    RPCEquipHandleFromEquipDescVector(&wire->Equipment, source.Equipment);
    // Into the lists the packet constructor built.
    wire->CollisionGroups = source.CollisionGroups;
    wire->Damage = source.Damage;
}

// Retail: 0x06d84ed0
__declspec(dllexport) void RPCCreateObjectHeaderRead(CEqObjCreateInfo& dest,
                               const RPCCreateObjectWire* wire) {
    dest.ObjID = wire->ObjID;
    dest.ArchetypeNickname = wire->ArchetypeNickname;
    dest.DockingBaseID = wire->DockingBaseID;
    dest.VibeGroupID = wire->VibeGroupID;
    dest.CostumeHead = wire->CostumeHead;
    dest.CostumeBody = wire->CostumeBody;
    dest.CostumeLeftHand = wire->CostumeLeftHand;
    dest.CostumeRightHand = wire->CostumeRightHand;

    // An unsigned loop after a signed guard, so a negative count copies nothing. No bound on
    // the destination and no test on the id block: the count and the block were produced
    // together by RPCCreateObjectHeaderWrite (at most eight).
    const int count = wire->IDCount;
    dest.CostumeAccessoryCount = count;
    if (count > 0) {
        unsigned int* accessory = &dest.CostumeAccessory[0];
        for (unsigned int i = 0; i < (unsigned int)wire->IDCount; ++i) {
            accessory[i] = wire->IDs[i];
        }
    }

    dest.VoiceID = wire->VoiceID;
    dest.Position = {wire->PosX, wire->PosY, wire->PosZ};
    dest.Orientation.w = wire->OrientW;
    dest.Orientation.x = wire->OrientX;
    dest.Orientation.y = wire->OrientY;
    dest.Orientation.z = wire->OrientZ;
    dest.HitPts = (int)wire->HitPts;
    dest.LoadoutID = wire->LoadoutID;

    RPCEquipDescVectorAppendFromHandle(dest.Equipment, &wire->Equipment);
    // Into the record's own list (emptied by clear() since the last packet).
    dest.CollisionGroups = wire->CollisionGroups;
    dest.Damage = wire->Damage;
}

// The receiver statics' constructor, per-packet clears and destructor are the shared type's
// inline members in src/include/Server/CreateInfo.h.

// ===========================================================================
// ch2 0x03 CHARACTERINFO -- the record conversions and the wire list
//
// The receiver is IServerImpl::HandleCharacterInfo. The layout derivation is in Containers.h.
// ===========================================================================

// Helpers local to this file.
namespace
{
    // Inlined twice in the sender, once per costume; RPCIDBlockFromWire goes back the other
    // way. The inline block is a Costume (CharacterSet.h).
    void RPCIDBlockToWire(RPCCostumeWire** out, const Costume& source) {
        // new(0x18); the null test only skips the zero stores -- the pointer is stored and
        // written through either way.
        RPCCostumeWire* block = static_cast<RPCCostumeWire*>(
            ::operator new(sizeof(RPCCostumeWire), std::nothrow));
        if (block != nullptr) {
            block->IDs = nullptr;
            block->Count = 0;
            block->RightHand = 0;
            block->LeftHand = 0;
            block->Body = 0;
            block->Head = 0;
        }
        *out = block;
        block->Body = source.PartIDs[1];
        block->Head = source.PartIDs[0];
        block->LeftHand = source.PartIDs[2];
        block->RightHand = source.PartIDs[3];
        block->Count = (int)source.AccessoryCount;
        // The count is UNSIGNED and the copy is not bounded by the eight-slot array -- it walks
        // on past AccessoryIDs.
        if ((unsigned int)block->Count == 0)
            return;
        block->IDs = static_cast<unsigned int*>(
            ::operator new((unsigned int)block->Count << 2, std::nothrow));
        const unsigned int* sourceIDs = &source.AccessoryIDs[0];
        for (unsigned int i = 0; i < (unsigned int)block->Count; ++i) {
            block->IDs[i] = sourceIDs[i];
        }
    }

    void RPCIDBlockFromWire(Costume& dest, const RPCCostumeWire* block) {
        // The record constructor's block init: the four part ids and the count. Retail leaves
        // the eight accessory ids as heap garbage; here they start at zero.
        dest.PartIDs[0] = 0;
        dest.PartIDs[1] = 0;
        dest.PartIDs[2] = 0;
        dest.PartIDs[3] = 0;
        dest.AccessoryCount = 0;
        for (unsigned int i = 0; i < 8; ++i) {
            dest.AccessoryIDs[i] = 0;
        }
        if (block == nullptr) {
            // A null block pointer skips the whole group.
            return;
        }
        dest.PartIDs[1] = block->Body;
        dest.PartIDs[0] = block->Head;
        dest.PartIDs[3] = block->RightHand;
        dest.PartIDs[2] = block->LeftHand;
        dest.AccessoryCount = (unsigned int)block->Count;
        // Unsigned count, no bound against the eight slots, and the wire array is not tested --
        // the sender's loop mirrored.
        unsigned int* destIDs = &dest.AccessoryIDs[0];
        for (unsigned int i = 0; i < (unsigned int)block->Count; ++i) {
            destIDs[i] = block->IDs[i];
        }
    }
} // namespace

// The wire id block's destructor. Called by the CHARACTERINFO packet destructor
// (RPCCharacterInfoWireList::Release); retail also reaches it from three unwind paths, which
// the port's non-throwing constructors do not need.
// Retail: 0x06d95b60
void RPCCostumeWire::Destroy() {
    if (IDs != nullptr) {
        ::operator delete(IDs);
    }
}

// Helpers local to this file.
namespace
{
    // The scalar deleting destructor: RPCCostumeWire::Destroy, then the block.
    // Retail: 0x06d84c10
    void RPCIDBlockWireFree(RPCCostumeWire* block) {
        if (block == nullptr) {
            return;
        }
        block->Destroy();
        ::operator delete(block);
    }
} // namespace

void RPCCharacterInfoRecordToWire(RPCCharacterInfoWireRecord* wire,
                                  const CharacterSet::CharacterInfo* source) {
    // Retail's record constructor puts every owning field in a releasable state
    // before a single value is copied; the packet destructor can run after a half-built record.
    wire->ComCostume = nullptr;
    wire->BaseCostume = nullptr;
    wire->Equipment.ClearList();
    wire->CollisionGroups.Allocator = 0;
    wire->CollisionGroups.Head = nullptr;
    wire->CollisionGroups.Size = 0;
    // The record constructor builds the CollisionGroups list (the dummy node).
    wire->CollisionGroups.Init();

    wire->CharID = source->ID;
    wire->IsRestart = source->IsRestart;
    wire->IsAutoSave = source->IsAutoSave;
    wire->CharacterName = source->Name;
    wire->Description = source->Description;
    wire->DescripStrID = source->DescripStrID;
    wire->TimestampLow = source->TimestampLow;
    wire->TimestampHigh = source->TimestampHigh;
    wire->ShipArchetype = source->ShipArchetype;
    wire->Money = (unsigned int)source->Money;
    // The permuted nine: the two records order these fields differently.
    wire->SystemID = source->SystemID;
    wire->VoiceID = source->VoiceID;
    wire->Rank = source->Rank;
    wire->BaseID = source->BaseID;
    wire->LocationID = source->LocationID;
    // The record ctor's zero is the ONLY write retail ever makes to Field_0x24c. It still
    // travels -- see the note on the struct.
    wire->Field_0x24c = 0;
    // HullStatus is a float; the sender moves its four bytes as a dword.
    wire->HullStatusBits = BitCast<unsigned int>(source->HullStatus);
    wire->NumKills = (unsigned int)source->NumKills;
    wire->NumMissionFailures = (unsigned int)source->NumMissionFailures;
    wire->NumMissionSuccesses = (unsigned int)source->NumMissionSuccesses;
    // Hop one only zeroes it; the packet-bound hop writes the real value, folded in below once
    // the equipment list exists.
    wire->EquipmentCount = 0;

    RPCIDBlockToWire(&wire->ComCostume, source->ComCostume);
    RPCIDBlockToWire(&wire->BaseCostume, source->BaseCostume);

    // One wire record per EquipDesc. Unlike RPCCreateObjectHeaderWrite this loop has NO
    // IsInternal gate -- it always copies the hardpoint.
    for (std::list<EquipDesc>::const_iterator it = source->Equipment.begin();
         it != source->Equipment.end(); ++it) {
        // The null test skips only the zero stores.
        RPCEquipWireRecord* record = static_cast<RPCEquipWireRecord*>(
            ::operator new(sizeof(RPCEquipWireRecord), std::nothrow));
        if (record != nullptr) {
            RPCContainerInitRecord(record);
        }
        record->ArchID = it->ArchID;
        record->Count = it->Count;
        record->Health = it->Health;
        record->ID = it->ID;
        record->Equipped = it->Equipped;
        // EquipDesc::Mission travels in the record's Mission byte; the receiver puts it straight
        // back. Every other user of the record leaves Mission at zero.
        record->Mission = (unsigned char)(it->Mission ? 1 : 0);
        const unsigned int length = RPCContainerStringLength(it->Hardpoint.Value);
        record->Hardpoint = RPCContainerCopyString(it->Hardpoint.Value, length + 1);
        record->HardpointSize = (unsigned short)(length + 1);
        wire->Equipment.PushBack(record);
    }

    // The packet-bound hop's postscript, the only thing it adds: EquipmentCount = the list's
    // size truncated to a byte, or 0. EquipmentCount is the count the wire codec emits and the
    // decoder loops on, so it must not be left zero.
    {
        const RPCEquipWireListHeader* header = wire->Equipment.GetList();
        wire->EquipmentCount = (header != nullptr) ? (unsigned char)(header->Size & 0xff) : 0;
    }

    // List assignment of the caller's CollisionGroups onto the record's, each value moved as
    // two raw dwords.
    wire->CollisionGroups.AssignRange(source->CollisionGroups.begin(),
                                      source->CollisionGroups.end());
}

void RPCCharacterInfoRecordFromWire(CharacterSet::CharacterInfo* dest,
                                    const RPCCharacterInfoWireRecord* wire) {
    dest->ID = wire->CharID;
    // The receiver re-normalises both flags to 0/1 instead of copying the byte back verbatim.
    dest->IsRestart = (unsigned char)(wire->IsRestart != 0 ? 1 : 0);
    dest->IsAutoSave = (unsigned char)(wire->IsAutoSave != 0 ? 1 : 0);
    dest->Name = wire->CharacterName;
    dest->Description = wire->Description;
    dest->DescripStrID = wire->DescripStrID;
    dest->TimestampLow = wire->TimestampLow;
    dest->TimestampHigh = wire->TimestampHigh;
    dest->ShipArchetype = wire->ShipArchetype;
    dest->Money = (int)wire->Money;
    dest->VoiceID = wire->VoiceID;
    dest->Rank = wire->Rank;
    dest->BaseID = wire->BaseID;
    dest->LocationID = wire->LocationID;
    dest->SystemID = wire->SystemID;
    std::memcpy(&dest->HullStatus, &wire->HullStatusBits, sizeof(dest->HullStatus));
    dest->NumKills = (int)wire->NumKills;
    dest->NumMissionFailures = (int)wire->NumMissionFailures;
    dest->NumMissionSuccesses = (int)wire->NumMissionSuccesses;

    RPCIDBlockFromWire(dest->ComCostume, wire->ComCostume);
    RPCIDBlockFromWire(dest->BaseCostume, wire->BaseCostume);

    // One EquipDesc per wire record. Only the list HEADER is tested; the dummy and
    // each node's record are used as they are.
    dest->Equipment.Clear();
    const RPCEquipWireListHeader* header = wire->Equipment.GetList();
    if (header != nullptr) {
        for (const RPCEquipWireNode* node = header->Head->Next; node != header->Head;
             node = node->Next) {
            const RPCEquipWireRecord* record = node->Value;
            EquipDesc item;
            item.SetArchID(record->ArchID);
            item.SetCount(record->Count);
            item.SetID(record->ID);
            item.SetEquipped(record->Equipped);
            item.SetStatus(record->Health);
            item.Mission = (record->Mission != 0);        // a direct store, no setter
            // Unlike the other two equipment receivers this one has NO conditional and no
            // MakeInternal branch -- it interns and stores whatever the record holds.
            // Interning is required: SetHardpoint only stores the pointer.
            CacheString hardpoint;
            hardpoint.Value = StringAlloc(record->Hardpoint, false);
            item.SetHardpoint(hardpoint);
            dest->Equipment.Add(item);
        }
    }

    // List assignment from the wire record's CollisionGroups onto the fresh record's empty
    // list, which reduces to one append per node.
    dest->CollisionGroups.clear();
    for (const RPCCollisionGroupNode* node = wire->CollisionGroups.Head->Next;
         node != wire->CollisionGroups.Head; node = node->Next) {
        // The value moves as two raw dwords, pad included.
        CollisionGroupDesc item;
        std::memcpy(&item, &node->Value, sizeof(item));
        dest->CollisionGroups.push_back(item);
    }
}

// Inlined in the decoder and in the sender's packet-bound hop: an untested node allocation,
// spliced before the dummy. The dummy is the one the packet constructor built, so it is read
// without a test, as retail reads it.
void RPCCharacterInfoWireList::PushBack(RPCCharacterInfoWireRecord* record) {
    RPCCharacterInfoWireNode* dummy = Head;
    RPCCharacterInfoWireNode* tail = dummy->Prev;
    RPCCharacterInfoWireNode* node = static_cast<RPCCharacterInfoWireNode*>(
        ::operator new(sizeof(RPCCharacterInfoWireNode), std::nothrow));
    node->Next = dummy;
    if (tail == nullptr) {
        tail = node;
    }
    node->Prev = tail;
    dummy->Prev = node;
    node->Prev->Next = node;
    node->Value = record;
    ++Size;
}

// The CHARACTERINFO destructor's body, in retail's two passes. Pass 1: for every node whose
// value is non-null, the record's owned members in retail's order, then the record; the nodes
// are left alone. Pass 2: every node unlinked and freed, then the sentinel.
// Retail: 0x06d93350
void RPCCharacterInfoWireList::Release() {
    RPCCharacterInfoWireNode* node = Head->Next;
    while (node != Head) {
        RPCCharacterInfoWireRecord* record = node->Value;
        if (record != nullptr) {
            // RPCCostumeWire::Destroy (the id array) and the block, ComCostume then BaseCostume.
            if (record->ComCostume != nullptr) {
                record->ComCostume->Destroy();
                ::operator delete(record->ComCostume);
            }
            if (record->BaseCostume != nullptr) {
                record->BaseCostume->Destroy();
                ::operator delete(record->BaseCostume);
            }
            // COMMON.DLL's list<CollisionGroupDesc>::erase(begin, end), then the sentinel. No
            // test: the record's constructor always built the sentinel.
            RPCCollisionGroupList& groups = record->CollisionGroups;
            RPCCollisionGroupNode* group = groups.Head->Next;
            while (group != groups.Head) {
                RPCCollisionGroupNode* erased = group;
                group = group->Next;
                erased->Prev->Next = erased->Next;
                erased->Next->Prev = erased->Prev;
                ::operator delete(erased);
                --groups.Size;
            }
            ::operator delete(groups.Head);
            groups.Head = nullptr;
            groups.Size = 0;
            record->Equipment.Destroy();
            // The two basic_string destructors (Description then CharacterName) run as the
            // record's member destructors, in the same order.
            delete record;
        }
        node = node->Next;
    }
    RPCCharacterInfoWireNode* sentinel = Head;
    RPCCharacterInfoWireNode* erase = sentinel->Next;
    while (erase != sentinel) {
        RPCCharacterInfoWireNode* erased = erase;
        erase = erase->Next;
        erased->Prev->Next = erased->Next;
        erased->Next->Prev = erased->Prev;
        ::operator delete(erased);
        --Size;
    }
    ::operator delete(Head);
    Head = nullptr;
    Size = 0;
}

// Helpers local to this file.
namespace
{
    // RPCCharacterInfoWireList::Copy's id-block copy, run for both costumes. The null test only
    // skips the zero stores; for an UNSIGNED non-zero count an untested new(count * 4) and a copy
    // whose bound re-reads the DESTINATION's count.
    void RPCIDBlockWireCopy(RPCCostumeWire** out, const RPCCostumeWire* source) {
        if (source == nullptr) {
            return;
        }
        RPCCostumeWire* block = static_cast<RPCCostumeWire*>(
            ::operator new(sizeof(RPCCostumeWire), std::nothrow));
        if (block != nullptr) {
            block->IDs = nullptr;
            block->Count = 0;
            block->RightHand = 0;
            block->LeftHand = 0;
            block->Body = 0;
            block->Head = 0;
        }
        *out = block;
        block->Body = source->Body;
        block->Head = source->Head;
        block->RightHand = source->RightHand;
        block->LeftHand = source->LeftHand;
        block->Count = source->Count;
        if ((unsigned int)block->Count == 0)
            return;
        block->IDs = static_cast<unsigned int*>(
            ::operator new((unsigned int)block->Count << 2, std::nothrow));
        for (unsigned int i = 0; i < (unsigned int)block->Count; ++i) {
            block->IDs[i] = source->IDs[i];
        }
    }
} // namespace

// Inlined in IServerImpl::HandleCharacterInfo. Same members, same order as the packet
// destructor's pass 1, but with the id blocks going through RPCIDBlockWireFree (destroy + free).
void RPCCharacterInfoWireRecordFree(RPCCharacterInfoWireRecord* record) {
    if (record->ComCostume != nullptr) {
        RPCIDBlockWireFree(record->ComCostume);
    }
    if (record->BaseCostume != nullptr) {
        RPCIDBlockWireFree(record->BaseCostume);
    }
    // The std::list<CollisionGroupDesc> destructor on CollisionGroups (the dummy was built by
    // the record constructor, so never null).
    RPCCollisionGroupList& groups = record->CollisionGroups;
    RPCCollisionGroupNode* group = groups.Head->Next;
    while (group != groups.Head) {
        RPCCollisionGroupNode* erased = group;
        group = group->Next;
        erased->Prev->Next = erased->Next;
        erased->Next->Prev = erased->Prev;
        ::operator delete(erased);
        --groups.Size;
    }
    ::operator delete(groups.Head);
    groups.Head = nullptr;
    groups.Size = 0;
    record->Equipment.Destroy();
    // The two basic_string destructors (Description then CharacterName) run as the record's
    // member destructors, in the same order.
    delete record;
}

// Deep copy of source onto the tail of this list.
// Retail: 0x06d94460
void RPCCharacterInfoWireList::Copy(const RPCCharacterInfoWireList* source) {
    // The source dummy is read untested; the loop bound re-reads it every round.
    for (const RPCCharacterInfoWireNode* node = source->Head->Next; node != source->Head;
         node = node->Next) {
        const RPCCharacterInfoWireRecord* from = node->Value;
        if (from == nullptr) {
            continue;
        }
        // The null test skips only the constructor -- the copy below runs on the result either
        // way, as in the sender. Retail's constructor leaves ShipArchetype through LocationID
        // alone; every field it does not set is overwritten below.
        RPCCharacterInfoWireRecord* to = new (std::nothrow) RPCCharacterInfoWireRecord();
        to->CollisionGroups.Init();

        to->CharID = from->CharID;
        to->IsRestart = from->IsRestart;
        to->IsAutoSave = from->IsAutoSave;
        to->CharacterName = from->CharacterName;
        to->Description = from->Description;
        to->DescripStrID = from->DescripStrID;
        to->TimestampLow = from->TimestampLow;
        to->TimestampHigh = from->TimestampHigh;
        to->ShipArchetype = from->ShipArchetype;
        to->Money = from->Money;
        to->SystemID = from->SystemID;
        to->BaseID = from->BaseID;
        to->LocationID = from->LocationID;
        to->VoiceID = from->VoiceID;
        to->Rank = from->Rank;
        to->Field_0x24c = from->Field_0x24c;
        to->HullStatusBits = from->HullStatusBits;
        to->NumKills = from->NumKills;
        to->NumMissionFailures = from->NumMissionFailures;
        to->NumMissionSuccesses = from->NumMissionSuccesses;

        RPCIDBlockWireCopy(&to->ComCostume, from->ComCostume);
        RPCIDBlockWireCopy(&to->BaseCostume, from->BaseCostume);

        to->Equipment.Copy(&from->Equipment);
        // EquipmentCount is DERIVED from the copy, not copied (the sender's postscript).
        {
            const RPCEquipWireListHeader* header = to->Equipment.GetList();
            to->EquipmentCount = (header != nullptr) ? (unsigned char)(header->Size & 0xff) : 0;
        }

        // List assignment inlined, each value moved as two raw dwords.
        to->CollisionGroups.AssignRange(
            RPCCollisionGroupNodeIterator(from->CollisionGroups.Head->Next),
            RPCCollisionGroupNodeIterator(from->CollisionGroups.Head));

        PushBack(to);
    }
}

// ===========================================================================
// The flattened FmtStr (ch1 0x1b, ch2 0x29, 0x34, 0x35, 0x45)
// ===========================================================================

unsigned int RPCFlattenedFmtStrSize(const FmtStr& source) {
    unsigned int total = 6;
    for (const FmtStr::Val* node = source.GetHead(); node != nullptr; node = node->Next) {
        total += node->GetFlattenedSize();
    }
    return total;
}

// Every retail site stores the size and hands an untested new(size) straight to
// FmtStr::Flatten.
void* RPCFlattenFmtStr(const FmtStr& source, unsigned int& outSize) {
    const unsigned int size = RPCFlattenedFmtStrSize(source);
    outSize = size;
    void* block = ::operator new(size, std::nothrow);
    source.Flatten(block, size);
    return block;
}

__declspec(dllexport) void RPCUnflattenFmtStr(FmtStr& dest, void* buffer, unsigned int size) {
    dest.Unflatten(buffer, size);
}

// The two CHARACTERINFO list destructors are ~CMetaList / ~COwnerList of
// COwnerList<CharacterSet::CharacterInfo> (src/include/Common/MetaList.h + CharacterSet.h).
