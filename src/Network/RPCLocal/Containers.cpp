// The container serializer: builds, copies and frees the std::list-shaped containers (equipment
// handles and collision-group lists) that seven packet types carry in their payload. The
// layouts are documented at the top of Containers.h. The wire codecs that use them are in
// WireCharacterInfo.cpp, WireCreateObject.cpp, WireGeneric.cpp and WireVarLen.cpp. The FmtStr
// flatten helpers are at the end.
//
// Retail: rpclocal.dll.

#include "Containers.h"
#include "Payloads.h"
#include "ContainersInternal.h"

// Retail imports COMMON.DLL EquipDesc::is_internal (.rdata:06db30d8) and ::make_internal
// (.rdata:06db3070) and uses them as the hardpoint gate on both sides of the wire.
// The CREATESHIP / CREATESOLAR codec's other COMMON imports (IAT slots from the call bytes):
// [06db3108] Archetype::LargeIDToSmallID, [06db3000] SmallIDToLargeID, [06db3110]
// GetArchMaxHitPts, [06db305c] SinglePlayer, and the data import [06db3100] SUBOBJ_ID_NONE
// (the slot holds the ADDRESS of the ushort).
#include "Common/CmnMisc.h"
#include "PacketClasses.h"
#include "Port/BitCast.h"

#include <cstddef>
#include <cstring>
#include <map>
#include <new>
#include <string>

// Ownership, as retail has it:
//   * the equipment handle (payload+0x00 for the four EQUIPMENT/CARGO types) owns its
//     list header, its dummy node, every node, every 0x18 record and every hardpoint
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
// FUN_06db1dc2 (operator delete) directly. The port uses std::nothrow and tests the result
// only where the retail site does: a new-expression with an initializer is tested, a bare
// operator new call is not (a failure faults on the next store, in retail and here alike).
// ===========================================================================

// Helpers local to this file.
namespace
{
    // Retail's inline strlen (06d8d04f), with no null test in front.
    unsigned int RPCContainerStringLength(const char* text) {
        unsigned int length = 0;
        while (text[length] != '\0') {
            ++length;
        }
        return length;
    }

    // Untested new(sizeWithNul), then retail's byte loop (06d8d070, 06d91503), bounded by the
    // terminator, not by the size it allocated.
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
        // FUN_06d91340 at 06d9135b. The hardpointSize field is NOT consulted.
        if (record == nullptr) {
            return;
        }
        if (record->hardpoint != nullptr) {
            ::operator delete(record->hardpoint);
        }
        ::operator delete(record);
    }
} // namespace

// ===========================================================================
// FUN_06d913e0
// ===========================================================================
RPCEquipWireListHeader* RPCEquipWireHandle::GetList() const {
    return m_List;
}

// ===========================================================================
// FUN_06d91580 -- push_back. When the handle is still null it first builds the list (0xc
// header, self-linked 0xc dummy node), then links a new 0xc node in front of the dummy.
// ===========================================================================
// The "build the list" half. Retail inlines it twice, identically: push_back 06d9159f and the
// deep copy 06d91426. The header allocation is tested and a null header is stored into the
// handle all the same before the caller bails out on it; the dummy's allocation is untested.
RPCEquipWireListHeader* RPCEquipWireHandle::BuildList() {
    RPCEquipWireListHeader* header =
        static_cast<RPCEquipWireListHeader*>(::operator new(sizeof(RPCEquipWireListHeader),
                                                             std::nothrow));
    if (header != nullptr) {
        // +0x00 is the list's (empty) allocator object: retail copies one byte of an
        // allocator temporary that holds no value.
        header->allocator = 0;
        RPCEquipWireNode* dummy =
            static_cast<RPCEquipWireNode*>(::operator new(sizeof(RPCEquipWireNode),
                                                           std::nothrow));
        dummy->next = dummy;
        dummy->prev = dummy;
        dummy->value = nullptr;   // never written by retail; the dummy's value is never read
        header->head = dummy;
        header->size = 0;
    }
    m_List = header;
    return header;
}

// Helpers local to this file.
namespace
{
    // The common half of push_back (06d915ec), which the deep copy also inlines (06d9150d). The
    // node's allocation is untested.
    void RPCEquipHandleLinkBack(RPCEquipWireListHeader* header, RPCEquipWireRecord* record) {
        RPCEquipWireNode* dummy = header->head;
        RPCEquipWireNode* tail = dummy->prev;
        RPCEquipWireNode* node =
            static_cast<RPCEquipWireNode*>(::operator new(sizeof(RPCEquipWireNode), std::nothrow));
        node->next = dummy;
        // Retail 06d915ff: when the dummy's prev is still null the new node becomes its own
        // predecessor. The dummy is always self-linked, so this never fires; reproduced anyway.
        if (tail == nullptr) {
            tail = node;
        }
        node->prev = tail;
        dummy->prev = node;
        node->prev->next = node;
        node->value = record;
        ++header->size;
    }
} // namespace

void RPCEquipWireHandle::PushBack(RPCEquipWireRecord* record) {
    if (m_List == nullptr && BuildList() == nullptr) {
        return;
    }
    RPCEquipHandleLinkBack(m_List, record);
}

// ===========================================================================
// FUN_06d91340 -- the handle's destructor
// ===========================================================================
void RPCEquipWireHandle::Destroy() {
    // The handle itself is not tested.
    if (m_List == nullptr) {
        return;
    }
    // Phase 1 (06d91358): free the records, leaving the chain intact. The loop bound re-reads
    // the handle's dummy every round.
    for (RPCEquipWireNode* node = m_List->head->next; node != m_List->head;
         node = node->next) {
        RPCContainerFreeRecord(node->value);
    }
    // Phase 2 (06d91381): the handle is re-read and re-tested, then every node is
    // unlinked and freed with the size decremented as retail does, then the dummy.
    RPCEquipWireListHeader* header = m_List;
    if (header == nullptr) {
        return;
    }
    RPCEquipWireNode* dummy = header->head;
    RPCEquipWireNode* node = dummy->next;
    while (node != dummy) {
        RPCEquipWireNode* next = node->next;
        node->prev->next = node->next;
        node->next->prev = node->prev;
        ::operator delete(node);
        --header->size;
        node = next;
    }
    ::operator delete(dummy);
    header->head = nullptr;
    header->size = 0;
    ::operator delete(header);
    // Retail leaves the caller's handle pointing at the freed header; the port nulls it. The
    // release runs on the receiver statics, whose handle is filled again by the next packet
    // before anything reads it.
    m_List = nullptr;
}

// Retail runs FUN_06d91340 on every handle object on both the normal and the unwind path.
__declspec(dllexport) RPCEquipWireHandle::~RPCEquipWireHandle() {
    Destroy();
}

// ===========================================================================
// FUN_06d913f0 -- deep copy, `this` = the destination handle, argument = the source.
//
// Retail bails out at once when the SOURCE has no list, lazily builds the destination list,
// then per source node allocates a fresh 0x18 record (a null one skips the node), copies the
// scalar fields -- including the byte at +0x0f -- and, when hardpointSize is non-zero, copies
// the name up to its NUL.
// ===========================================================================
void RPCEquipWireHandle::Copy(const RPCEquipWireHandle* source) {
    if (source->m_List == nullptr) {
        return;
    }
    if (m_List == nullptr && BuildList() == nullptr) {
        return;
    }
    // The loop bound re-reads the source's dummy every round.
    for (const RPCEquipWireNode* node = source->m_List->head->next; node != source->m_List->head;
         node = node->next) {
        const RPCEquipWireRecord* from = node->value;
        RPCEquipWireRecord* to =
            static_cast<RPCEquipWireRecord*>(::operator new(sizeof(RPCEquipWireRecord),
                                                             std::nothrow));
        if (to == nullptr) {
            continue;
        }
        RPCContainerInitRecord(to);
        to->hardpointSize = from->hardpointSize;
        to->archID = from->archID;
        to->health = from->health;
        to->count = from->count;
        to->id = from->id;
        to->equipped = from->equipped;
        to->mission = from->mission;
        if (to->hardpointSize != 0) {
            to->hardpoint = RPCContainerCopyString(from->hardpoint, to->hardpointSize);
        }
        RPCEquipHandleLinkBack(m_List, to);
    }
}

// ===========================================================================
// FUN_06d8fa90
// ===========================================================================
// The payload's four bytes hold a POINTER to the handle, not the handle itself: retail
// allocates the handle with operator new(4), stores its address at packet+0x20 and hands THAT
// address to FUN_06d913f0 as the destination. The receiver reads the same dword back and
// passes it as the SOURCE (06d95d20). Both indirections are reproduced.
void CRPCEquipListPacket::AssignEquipHandle(const RPCEquipWireHandle* source) {
    if (m_EquipHandle == nullptr) {
        RPCEquipWireHandle* handle =
            static_cast<RPCEquipWireHandle*>(::operator new(sizeof(RPCEquipWireHandle),
                                                             std::nothrow));
        if (handle != nullptr) {
            handle->m_List = nullptr;
        }
        m_EquipHandle = handle;
    }
    if (m_EquipHandle != nullptr) {
        m_EquipHandle->Copy(source);
    }
}

// ===========================================================================
// FUN_06d95d20 -- the inverse.
// ===========================================================================
void CRPCEquipListPacket::ExtractEquipHandle(RPCEquipWireHandle* dest) const {
    if (m_EquipHandle != nullptr) {
        dest->Copy(m_EquipHandle);
    }
}

// ===========================================================================
// FUN_06d8c750 -- std::vector<EquipDesc> -> handle. With all clear only the UNequipped items
// travel (the cargo half).
// ===========================================================================
void RPCEquipHandleFromVector(RPCEquipWireHandle* handle,
                              const EquipDescVector* source,
                              bool all) {
    const EquipDesc* item = source->m_Begin;
    const EquipDesc* end = source->m_End;

    for (; item != end; ++item) {
        if (!all && item->m_Equipped) {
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
        record->archID = item->m_ArchID;
        record->count = item->m_Count;
        record->health = item->m_Health;
        record->id = item->m_ID;
        record->equipped = item->m_Equipped;

        // EquipDesc::is_internal() (06d8c7cd) is the ONLY gate: a non-internal hardpoint
        // travels even when it is the empty string, as size 1 and a lone NUL. The size is
        // stored before the allocation it sizes.
        if (!item->IsInternal()) {
            record->hardpointSize =
                (unsigned short)(RPCContainerStringLength(item->m_Hardpoint) + 1);
            record->hardpoint = RPCContainerCopyString(item->m_Hardpoint, record->hardpointSize);
        }
        handle->PushBack(record);
    }
}

// ===========================================================================
// FUN_06d84d60 -- handle -> std::vector<EquipDesc>
// ===========================================================================
void RPCEquipDescVectorRelease(EquipDescVector* vector) {
    // Retail 06d84dca: _Destroy(first, last) then operator delete(first). EquipDesc owns no
    // heap (its hardpoint is an interned StringAlloc string).
    for (EquipDesc* it = vector->m_Begin; it != vector->m_End; ++it) {
        it->~EquipDesc();
    }
    ::operator delete(vector->m_Begin);
    vector->m_Begin = nullptr;
    vector->m_End = nullptr;
    vector->m_Cap = nullptr;
}

__declspec(dllexport) void RPCEquipVectorFromHandle(EquipDescVector* dest,
                              const RPCEquipWireHandle* source) {
    const RPCEquipWireListHeader* header = source->GetList();
    if (header == nullptr) {
        return;
    }

    // Retail reserves size elements (moving any existing ones in). Every caller hands in a
    // fresh, empty vector, so the port just replaces the block; on an empty vector the two
    // are the same. The allocation is untested.
    const unsigned int wanted = header->size;
    if (wanted != 0) {
        RPCEquipDescVectorRelease(dest);
        EquipDesc* block = static_cast<EquipDesc*>(
            ::operator new(sizeof(EquipDesc) * wanted, std::nothrow));
        dest->m_Begin = block;
        dest->m_End = block;
        dest->m_Cap = block + wanted;
    }

    const RPCEquipWireNode* dummy = header->head;
    for (const RPCEquipWireNode* node = dummy->next; node != dummy; node = node->next) {
        const RPCEquipWireRecord* record = node->value;
        if (record == nullptr) {
            continue;
        }
        // Retail inserts a default EquipDesc at end and runs the setters on it in this order;
        // the reserved block never reallocates, so constructing in place is the same object.
        EquipDesc* slot = new (dest->m_End) EquipDesc();
        ++dest->m_End;
        slot->SetArchID(record->archID);
        slot->SetCount(record->count);
        slot->SetStatus(record->health);
        slot->SetID(record->id);
        slot->SetEquipped(record->equipped);
        // Interning is not cosmetic: set_hardpoint just stores the pointer, and the RECORD's
        // copy is freed with the packet.
        if (record->hardpointSize != 0) {
            CacheString hp;
            hp.m_Value = StringAlloc(record->hardpoint, false);
            slot->SetHardpoint(hp);
        } else {
            slot->MakeInternal();
        }
    }
}

// ===========================================================================
// FUN_06d87ec0 / FUN_06d880a0 -- handle -> equipment list
//
// Retail builds its EquipDescList with COMMON.DLL std::list<EquipDesc>::_Buynode; the element
// is a default EquipDesc filled through the five setters in this order, then set_hardpoint
// (interned) or make_internal. Appending is a raw tail insert (06d87f56), NOT
// add_equipment_item -- retail does no combinable merging here and never touches m_NextID.
// ===========================================================================
__declspec(dllexport) void RPCEquipListFromHandle(EquipDescList& dest, const RPCEquipWireHandle* source) {
    const RPCEquipWireListHeader* header = source->GetList();
    if (header == nullptr) {
        // A null list means an empty EquipDescList, not a failure.
        return;
    }

    const RPCEquipWireNode* dummy = header->head;
    for (const RPCEquipWireNode* node = dummy->next; node != dummy; node = node->next) {
        // The record is used with no test.
        const RPCEquipWireRecord* record = node->value;
        EquipDesc desc;
        desc.SetArchID(record->archID);
        desc.SetCount(record->count);
        desc.SetStatus(record->health);
        desc.SetID(record->id);
        desc.SetEquipped(record->equipped);
        // A zero length is the internal case. Interning is not cosmetic: set_hardpoint only
        // stores the pointer, and the RECORD's copy dies with the packet.
        if (record->hardpointSize != 0) {
            CacheString hardpoint;
            hardpoint.m_Value = StringAlloc(record->hardpoint, false);
            desc.SetHardpoint(hardpoint);
        } else {
            desc.MakeInternal();
        }
        dest.m_Items.push_back(desc);
    }
}

// ===========================================================================
// IServerImpl::ReqEquipment 0x06d8cff0 -- equipment list -> handle
//
// Field map (EquipDesc -> wire): +0x04 m_ArchID -> +0x00, +0x14 Count -> +0x04, +0x10 Health ->
// +0x08, +0x02 Id -> +0x0c, +0x0c m_Equipped -> +0x0e; internal equipment (is_internal) sends no
// hardpoint, else strlen + 1 into +0x10 and the copy into +0x14.
//
// Retail leaves wire+0x0f (EquipDesc::bMission) at zero: REQEQUIPMENT/REQCARGO do not carry it;
// only ch2 0x03 CHARACTERINFO does. Reproduced as found.
// ===========================================================================
void RPCEquipHandleFromList(RPCEquipWireHandle* handle, const EquipDescList& source) {
    for (std::list<EquipDesc>::const_iterator it = source.m_Items.begin();
         it != source.m_Items.end(); ++it) {
        // The null test skips only the zeroing; the stores below then go through the null
        // pointer exactly as retail's do.
        RPCEquipWireRecord* record =
            static_cast<RPCEquipWireRecord*>(::operator new(sizeof(RPCEquipWireRecord),
                                                             std::nothrow));
        if (record != nullptr) {
            RPCContainerInitRecord(record);
        }
        record->archID = it->m_ArchID;
        record->count = it->m_Count;
        record->health = it->m_Health;
        record->id = it->m_ID;
        record->equipped = it->m_Equipped;

        // Retail 06d8d040: the ONLY gate is is_internal(), so an empty but non-internal
        // hardpoint travels as size 1 and a lone terminator. No null test on the hardpoint
        // (a non-internal one always points at an interned string). The size is written
        // BEFORE the allocation it sizes.
        if (!it->IsInternal()) {
            record->hardpointSize =
                (unsigned short)(RPCContainerStringLength(it->m_Hardpoint) + 1);
            record->hardpoint = RPCContainerCopyString(it->m_Hardpoint, record->hardpointSize);
        }
        handle->PushBack(record);
    }
}

// ===========================================================================
// Collision groups
// ===========================================================================

// FUN_06d8f7d0 (payload+0x00).
__declspec(dllexport) const RPCCollisionGroupList* RPCPacketCollisionGroups(const CDAPacket* packet) {
    return &static_cast<const CRPCCollisionGroupPacket*>(packet)->m_Wire;
}

// Stand-in for the create-object record constructors' std::list ctor, which builds the dummy
// node (the packet classes build theirs in PacketRegistry.cpp, as 0x06d9e8b0 / 0x06da10b0
// do). The dummy's allocation is untested.
void RPCCollisionGroupList::Init() {
    if (m_Head != nullptr) {
        return;   // already constructed
    }
    RPCCollisionGroupNode* dummy =
        static_cast<RPCCollisionGroupNode*>(::operator new(sizeof(RPCCollisionGroupNode),
                                                            std::nothrow));
    dummy->next = dummy;
    dummy->prev = dummy;
    dummy->value.id = 0;   // the dummy's value is never read
    dummy->value.healthBits = 0;
    m_Allocator = 0;
    m_Head = dummy;
    m_Size = 0;
}

// List assignment in retail's three phases from an array of 8-byte values; the phases
// live in AssignRange (Containers.h).
void RPCCollisionGroupList::Assign(const RPCCollisionGroupDescMirror* items,
                                   unsigned int count) {
    Init();
    AssignRange(items, items + count);
}

// FUN_06d8f710 -- the payload list = source. Retail's self-assignment test (`payload ==
// &source`) has no counterpart: both callers pass a packet the factory has just created, so
// the destination is never the caller's list.
void CRPCCollisionGroupPacket::AssignGroups(const std::list<CollisionGroupDesc>& source) {
    m_Wire.AssignRange(source.begin(), source.end());
}

// ===========================================================================
// The CREATELOOT list (ch2 0x28)
// ===========================================================================

// FUN_06d931b0 (payload+0x08).
__declspec(dllexport) const RPCLootWireList* RPCPacketLootList(const CDAPacket* packet) {
    return &static_cast<const CServerCreateLootPacket*>(packet)->m_Wire.items;
}

// Stand-in for the CREATELOOT packet constructor's list constructor; untested allocation.
void CServerCreateLootPacket::InitLootList() {
    RPCLootWireList* list = &m_Wire.items;
    if (list->head != nullptr) {
        return;   // already constructed
    }
    RPCLootWireNode* dummy =
        static_cast<RPCLootWireNode*>(::operator new(sizeof(RPCLootWireNode),
                                                      std::nothrow));
    dummy->next = dummy;
    dummy->prev = dummy;
    unsigned char* value = reinterpret_cast<unsigned char*>(&dummy->value);
    for (unsigned int i = 0; i < (unsigned int)sizeof(RPCLootWireRecord); ++i) {
        value[i] = 0;   // the dummy's value is never read
    }
    list->allocator = 0;
    list->head = dummy;
    list->size = 0;
}

// FUN_06d93160 -- push_back: dummy at packet+0x2c, untested new(0x50), value copied with
// FUN_06d93280, size at packet+0x30.
void CServerCreateLootPacket::PushBackLoot(const RPCLootWireRecord& record) {
    InitLootList();
    RPCLootWireList* list = &m_Wire.items;
    RPCLootWireNode* dummy = list->head;
    RPCLootWireNode* tail = dummy->prev;
    RPCLootWireNode* newNode =
        static_cast<RPCLootWireNode*>(::operator new(sizeof(RPCLootWireNode),
                                                      std::nothrow));
    newNode->next = dummy;
    if (tail == nullptr) {
        // Retail 06d93175 (never fires on a self-linked dummy).
        tail = newNode;
    }
    newNode->prev = tail;
    dummy->prev = newNode;
    newNode->prev->next = newNode;
    newNode->value = record;
    ++list->size;
}

// ===========================================================================
// The reputation relation list (ch2 0x29, 0x2b)
// ===========================================================================

void RPCRelationListPushBack(RPCRelationList* list, const RPCRelation& value) {
    // 06d88e81: the value lives in its own new(8) block, stored through with no test.
    RPCRelation* block =
        static_cast<RPCRelation*>(::operator new(sizeof(RPCRelation), std::nothrow));
    block->groupID = value.groupID;
    block->feelingBits = value.feelingBits;
    list->Link(block);
}

void RPCRelationList::Link(RPCRelation* block) {
    // FUN_06d8cad0. The dummy is read untested: every list this reaches was built by its
    // packet's constructor (06d9d30c for 0x29, 06d9c59f for 0x2b). The node's allocation is
    // untested as well.
    RPCRelationNode* dummy = m_Head;
    RPCRelationNode* tail = dummy->prev;
    RPCRelationNode* newNode =
        static_cast<RPCRelationNode*>(::operator new(sizeof(RPCRelationNode),
                                                      std::nothrow));
    newNode->next = dummy;
    if (tail == nullptr) {
        tail = newNode;
    }
    newNode->prev = tail;
    dummy->prev = newNode;
    newNode->prev->next = newNode;
    newNode->value = block;
    ++m_Size;
}

// ===========================================================================
// The mission-objective record list (ch2 0x35)
// ===========================================================================

void RPCMissionObjectiveList::PushBack(RPCMissionObjectiveRecord* record) {
    // FUN_06d8fc10: a null record is silently dropped and neither counter moves (retail's
    // own test).
    if (record == nullptr) {
        return;
    }
    // The dummy is read untested: the packet constructor built it (06d9daad).
    RPCMissionObjectiveNode* dummy = m_Head;
    RPCMissionObjectiveNode* tail = dummy->prev;
    // Untested allocation.
    RPCMissionObjectiveNode* newNode =
        static_cast<RPCMissionObjectiveNode*>(
            ::operator new(sizeof(RPCMissionObjectiveNode), std::nothrow));
    newNode->next = dummy;
    if (tail == nullptr) {
        tail = newNode;
    }
    newNode->prev = tail;
    dummy->prev = newNode;
    newNode->prev->next = newNode;
    newNode->value = record;
    ++m_Size;
}

__declspec(dllexport) const RPCMissionObjectiveRecord* RPCMissionObjectiveListAt(
    const RPCMissionObjectiveList* list, unsigned int index) {
    // 06d8fc60: the dummy (packet+0x40) is read untested.
    const RPCMissionObjectiveNode* dummy = list->m_Head;
    const RPCMissionObjectiveNode* node = dummy->next;
    unsigned int at = 0;
    while (node != dummy) {
        if (at == index) {
            return node->value;
        }
        node = node->next;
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
        desc.id = (unsigned short)(idWord & 0xffff);
        desc.Pad02 = (unsigned short)(idWord >> 16);
        std::memcpy(&desc.health, &healthBits, sizeof(healthBits));
    }
} // namespace

// 06d8505c: std::list assignment. The receiver's static has been cleared since the previous
// packet, so in practice only the append runs.
__declspec(dllexport) void RPCCollisionGroupListFromWire(std::list<CollisionGroupDesc>& dest,
                                   const RPCCollisionGroupList* source) {
    const RPCCollisionGroupNode* dummy = source->m_Head;
    const RPCCollisionGroupNode* node = dummy->next;
    std::list<CollisionGroupDesc>::iterator it = dest.begin();
    while (it != dest.end() && node != dummy) {
        RPCCollisionGroupDescDecode(*it, node->value.id, node->value.healthBits);
        ++it;
        node = node->next;
    }
    dest.erase(it, dest.end());
    while (node != dummy) {
        CollisionGroupDesc desc;
        RPCCollisionGroupDescDecode(desc, node->value.id, node->value.healthBits);
        dest.push_back(desc);
        node = node->next;
    }
}

// Helpers local to this file.
namespace
{
    // 06d8c8e2, inlined in FUN_06d8c830: one 0x18 wire record per EquipDesc, with NO m_Equipped
    // filter (this is not FUN_06d8c750's cargo path). health goes through x87; the same field map
    // and is_internal() gate as RPCEquipHandleFromList.
    void RPCEquipHandleFromEquipDescVector(RPCEquipWireHandle* handle,
                                           const EquipDescVector& source) {
        for (const EquipDesc* item = source.m_Begin; item != source.m_End; ++item) {
            // The null test skips only the zeroing; the stores go through the result either way.
            RPCEquipWireRecord* record =
                static_cast<RPCEquipWireRecord*>(::operator new(sizeof(RPCEquipWireRecord),
                                                                 std::nothrow));
            if (record != nullptr) {
                RPCContainerInitRecord(record);
            }
            record->archID = item->m_ArchID;
            record->count = item->m_Count;
            record->health = item->m_Health;
            record->id = item->m_ID;
            record->equipped = item->m_Equipped;
            // The size is stored before the allocation it sizes.
            if (!item->IsInternal()) {
                record->hardpointSize =
                    (unsigned short)(RPCContainerStringLength(item->m_Hardpoint) + 1);
                record->hardpoint = RPCContainerCopyString(item->m_Hardpoint, record->hardpointSize);
            }
            handle->PushBack(record);
        }
    }

    // Retail appends through COMMON.DLL::std::vector<EquipDesc>::insert(end, 1, value)
    // (06d84fc8); VC6 grows that by doubling. The block comes from ::operator new because
    // ~EquipDescVector (Common 0x06269110) releases it with ::operator delete.
    void RPCEquipDescVectorPushBack(EquipDescVector& vector, const EquipDesc& item) {
        if (vector.m_End == vector.m_Cap) {
            const unsigned int count = (unsigned int)(vector.m_End - vector.m_Begin);
            const unsigned int newCap = (count == 0) ? 1u : count * 2;
            // VC6 allocator<EquipDesc>::allocate: a bare operator new, no test.
            EquipDesc* block = static_cast<EquipDesc*>(
                ::operator new(sizeof(EquipDesc) * newCap, std::nothrow));
            for (unsigned int index = 0; index < count; ++index) {
                new (&block[index]) EquipDesc(vector.m_Begin[index]);
            }
            ::operator delete(vector.m_Begin);
            vector.m_Begin = block;
            vector.m_End = block + count;
            vector.m_Cap = block + newCap;
        }
        new (vector.m_End) EquipDesc(item);
        ++vector.m_End;
    }

    // 06d84f86, inlined in FUN_06d84ed0. Per node a default EquipDesc is APPENDED to the record's
    // vector and the setters run on it in this order (note set_status last), then set_hardpoint
    // (interned) or make_internal. Unlike FUN_06d84d60 there is no null-record test here.
    void RPCEquipDescVectorAppendFromHandle(EquipDescVector& dest,
                                            const RPCEquipWireHandle* source) {
        const RPCEquipWireListHeader* header = source->GetList();
        if (header == nullptr) {
            return;
        }
        const RPCEquipWireNode* dummy = header->head;
        for (const RPCEquipWireNode* node = dummy->next; node != dummy; node = node->next) {
            const RPCEquipWireRecord* record = node->value;
            EquipDesc blank;
            RPCEquipDescVectorPushBack(dest, blank);
            EquipDesc& slot = *(dest.m_End - 1);
            slot.SetArchID(record->archID);
            slot.SetCount(record->count);
            slot.SetID(record->id);
            slot.SetEquipped(record->equipped);
            slot.SetStatus(record->health);
            if (record->hardpointSize != 0) {
                CacheString hardpoint;
                hardpoint.m_Value = StringAlloc(record->hardpoint, false);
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
// FUN_06d8c830 and FUN_06d84ed0 on the shared CEqObjCreateInfo; the wire side is laid
// out in Containers.h.
// ===========================================================================

// The abstract base's constructor part, inlined into both packet constructors in the same
// order (CREATESHIP 06d9cca2, CREATESOLAR 06d9e66b): packet+0x20..+0x2c, then the six dwords
// at +0x30..+0x44 zeroed LAST first (FUN_06d9cda0), +0x48..+0x54, the identity quaternion
// at +0x58 (FUN_06d931c0), +0x68..+0x70. Nothing is tested. The two Common.dll containers that
// follow are the derived RPCCreateObjectWire's members.
RPCCreateObjectHead::RPCCreateObjectHead() {
    objID = 0;
    archetypeNickname = 0;
    dockingBaseID = 0;
    vibeGroupID = 0;
    ids = nullptr;                                      // +0x44
    idCount = 0;                                        // +0x40
    costumeRightHand = 0;                                     // +0x3c
    costumeLeftHand = 0;                                     // +0x38
    costumeBody = 0;                                     // +0x34
    costumeHead = 0;                                     // +0x30
    voiceID = 0;
    posX = 0.0f;
    posY = 0.0f;
    posZ = 0.0f;
    orientW = 1.0f;
    orientX = 0.0f;
    orientY = 0.0f;
    orientZ = 0.0f;
    hitPts = 0;
    loadoutID = 0;
    equipment.m_List = nullptr;
}

// The tail of the base part of FUN_06d97b90 (== FUN_06d9e740 from 06d9e81c): the handle at
// packet+0x70 through FUN_06d91340, then the id block at +0x44 freed (no nulling). The two
// containers above it in memory were destroyed first by the derived RPCCreateObjectWire's
// member destructors, which is also retail's EH order (FuncInfo_06db70a4).
RPCCreateObjectHead::~RPCCreateObjectHead() {
    // The handle goes first; its own member destructor then finds it null.
    equipment.Destroy();
    if (ids != nullptr) {
        ::operator delete(ids);
    }
}

// FUN_06d8c830.
void RPCCreateObjectHeaderWrite(RPCCreateObjectWire* wire,
                                const CEqObjCreateInfo& source) {
    wire->objID = source.m_ObjID;
    wire->archetypeNickname = source.m_ArchetypeNickname;
    wire->dockingBaseID = source.m_DockingBaseID;
    wire->vibeGroupID = source.m_VibeGroupID;
    wire->costumeHead = source.m_CostumeHead;
    wire->costumeBody = source.m_CostumeBody;
    wire->costumeLeftHand = source.m_CostumeLeftHand;
    wire->costumeRightHand = source.m_CostumeRightHand;

    // An untested new(count << 2), made unconditionally (a count of 0 included), then a
    // signed-guarded copy with no bound. A Costume holds at most eight accessories, so a
    // CEqObjCreateInfo built from one never carries a larger count.
    const int count = source.m_CostumeAccessoryCount;
    wire->idCount = count;
    unsigned int* block = static_cast<unsigned int*>(
        ::operator new((unsigned int)count << 2, std::nothrow));
    wire->ids = block;
    const unsigned int* accessory = &source.m_CostumeAccessory[0];
    for (int i = 0; i < count; ++i) {
        block[i] = accessory[i];
    }

    wire->voiceID = source.m_VoiceID;
    wire->posX = source.m_Position.x;
    wire->posY = source.m_Position.y;
    wire->posZ = source.m_Position.z;
    wire->orientW = source.m_Orientation.w;
    wire->orientX = source.m_Orientation.x;
    wire->orientY = source.m_Orientation.y;
    wire->orientZ = source.m_Orientation.z;
    wire->hitPts = (unsigned int)source.m_HitPts;
    wire->loadoutID = source.m_LoadoutID;

    RPCEquipHandleFromEquipDescVector(&wire->equipment, source.m_Equipment);
    // Into the lists the packet constructor built (06d9cce2 / 06d9ccf3).
    wire->collisionGroups = source.m_CollisionGroups;
    wire->damage = source.m_Damage;
}

// FUN_06d84ed0.
__declspec(dllexport) void RPCCreateObjectHeaderRead(CEqObjCreateInfo& dest,
                               const RPCCreateObjectWire* wire) {
    dest.m_ObjID = wire->objID;
    dest.m_ArchetypeNickname = wire->archetypeNickname;
    dest.m_DockingBaseID = wire->dockingBaseID;
    dest.m_VibeGroupID = wire->vibeGroupID;
    dest.m_CostumeHead = wire->costumeHead;
    dest.m_CostumeBody = wire->costumeBody;
    dest.m_CostumeLeftHand = wire->costumeLeftHand;
    dest.m_CostumeRightHand = wire->costumeRightHand;

    // An unsigned loop after a signed guard, so a negative count copies nothing. No bound on
    // the destination and no test on the id block: the count and the block were produced
    // together by RPCCreateObjectHeaderWrite (at most eight).
    const int count = wire->idCount;
    dest.m_CostumeAccessoryCount = count;
    if (count > 0) {
        unsigned int* accessory = &dest.m_CostumeAccessory[0];
        for (unsigned int i = 0; i < (unsigned int)wire->idCount; ++i) {
            accessory[i] = wire->ids[i];
        }
    }

    dest.m_VoiceID = wire->voiceID;
    dest.m_Position = {wire->posX, wire->posY, wire->posZ};
    dest.m_Orientation.w = wire->orientW;
    dest.m_Orientation.x = wire->orientX;
    dest.m_Orientation.y = wire->orientY;
    dest.m_Orientation.z = wire->orientZ;
    dest.m_HitPts = (int)wire->hitPts;
    dest.m_LoadoutID = wire->loadoutID;

    RPCEquipDescVectorAppendFromHandle(dest.m_Equipment, &wire->equipment);
    // Into the record's own list (emptied by clear() since the last packet).
    dest.m_CollisionGroups = wire->collisionGroups;
    dest.m_Damage = wire->damage;
}

// The receiver statics' constructor (06d83df0), per-packet clear (06d83ed0 / 06d83fa0) and
// destructor (06d843b0) are the shared type's inline members in src/include/Server/CreateInfo.h.

// ===========================================================================
// ch2 0x03 CHARACTERINFO -- the record conversions and the wire list
//
// Sender 0x06d89890 / FUN_06d955c0, receiver IServerImpl::HandleCharacterInfo
// 0x06d84490. The layout derivation is in Containers.h.
// ===========================================================================

// Helpers local to this file.
namespace
{
    // 06d89b30 (comCostume; baseCostume is the same run at 06d89c25); 06d84782 back the other way. The
    // inline block is a Costume (CharacterSet.h).
    void RPCIDBlockToWire(RPCCostumeWire** out, const Costume& source) {
        // new(0x18); the null test only skips the zero stores -- the pointer is stored and
        // written through either way.
        RPCCostumeWire* block = static_cast<RPCCostumeWire*>(
            ::operator new(sizeof(RPCCostumeWire), std::nothrow));
        if (block != nullptr) {
            block->m_IDs = nullptr;
            block->m_Count = 0;
            block->m_RightHand = 0;
            block->m_LeftHand = 0;
            block->m_Body = 0;
            block->m_Head = 0;
        }
        *out = block;
        block->m_Body = source.m_PartIDs[1];            // <- src+0x278
        block->m_Head = source.m_PartIDs[0];            // <- src+0x274
        block->m_LeftHand = source.m_PartIDs[2];
        block->m_RightHand = source.m_PartIDs[3];
        block->m_Count = (int)source.m_AccessoryCount;   // <- src+0x2a4
        // The count is UNSIGNED and the copy is not bounded by the eight-slot array -- it walks
        // on from src+0x284.
        if ((unsigned int)block->m_Count == 0)
            return;
        block->m_IDs = static_cast<unsigned int*>(
            ::operator new((unsigned int)block->m_Count << 2, std::nothrow));
        const unsigned int* sourceIDs = &source.m_AccessoryIDs[0];
        for (unsigned int i = 0; i < (unsigned int)block->m_Count; ++i) {
            block->m_IDs[i] = sourceIDs[i];
        }
    }

    void RPCIDBlockFromWire(Costume& dest, const RPCCostumeWire* block) {
        // FUN_06d84bf0, the record constructor's block init: +0x00..+0x0c and the count at +0x30.
        // Deviation: retail leaves the eight ids as heap garbage; the port zeroes them.
        dest.m_PartIDs[0] = 0;
        dest.m_PartIDs[1] = 0;
        dest.m_PartIDs[2] = 0;
        dest.m_PartIDs[3] = 0;
        dest.m_AccessoryCount = 0;
        for (unsigned int i = 0; i < 8; ++i) {
            dest.m_AccessoryIDs[i] = 0;
        }
        if (block == nullptr) {
            // A null block pointer skips the whole group.
            return;
        }
        dest.m_PartIDs[1] = block->m_Body;
        dest.m_PartIDs[0] = block->m_Head;
        dest.m_PartIDs[3] = block->m_RightHand;
        dest.m_PartIDs[2] = block->m_LeftHand;
        dest.m_AccessoryCount = (unsigned int)block->m_Count;
        // Unsigned count, no bound against the eight slots, and the wire array is not tested --
        // the sender's loop mirrored.
        unsigned int* destIDs = &dest.m_AccessoryIDs[0];
        for (unsigned int i = 0; i < (unsigned int)block->m_Count; ++i) {
            destIDs[i] = block->m_IDs[i];
        }
    }
} // namespace

// FUN_06d95b60 -- the wire id block's destructor. Called by the CHARACTERINFO packet
// destructor FUN_06d93350; retail also reaches it from three EH unwind funclets, which the
// port's non-throwing constructors do not need.
void RPCCostumeWire::Destroy() {
    if (m_IDs != nullptr) {
        ::operator delete(m_IDs);
    }
}

// Helpers local to this file.
namespace
{
    // FUN_06d84c10 -- the scalar deleting destructor: FUN_06d95b60's body, then the block.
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
    // Retail's record constructor (06d89944) puts every owning field in a releasable state
    // before a single value is copied; the packet destructor can run after a half-built record.
    wire->comCostume = nullptr;
    wire->baseCostume = nullptr;
    wire->equipment.m_List = nullptr;
    wire->collisionGroups.m_Allocator = 0;
    wire->collisionGroups.m_Head = nullptr;
    wire->collisionGroups.m_Size = 0;
    // 06d899c1: the record constructor builds the std::list at +0x268 (the dummy node).
    wire->collisionGroups.Init();

    wire->characterID = source->id;
    wire->isRestart = source->isRestart;
    wire->isAutoSave = source->isAutoSave;
    wire->characterName = source->name;
    wire->description = source->description;
    wire->descripStrID = source->descripStrID;
    wire->timestampLow = source->timestampLow;
    wire->timestampHigh = source->timestampHigh;
    wire->shipArchetype = source->shipArchetype;
    wire->money = (unsigned int)source->money;
    // The permuted nine; the sender/receiver pairs are listed on the struct in Containers.h.
    wire->systemID = source->systemID;            // <- src+0x260
    wire->voiceID = source->voiceID;             // <- src+0x26c
    wire->rank = source->rank;                // <- src+0x270
    wire->baseID = source->baseID;              // <- src+0x264
    wire->locationID = source->locationID;          // <- src+0x268
    // 06d89986: the record ctor's zero is the ONLY write retail ever makes to +0x24c. It still
    // travels -- see the note on the struct.
    wire->Field_0x24c = 0;
    // src+0x244 is the float hullStatus; the sender moves its four bytes as a dword.
    wire->hullStatusBits = BitCast<unsigned int>(source->hullStatus);
    wire->numKills = (unsigned int)source->numKills;             // <- src+0x238
    wire->numMissionFailures = (unsigned int)source->numMissionFailures;   // <- src+0x240
    wire->numMissionSuccesses = (unsigned int)source->numMissionSuccesses;  // <- src+0x23c
    // Hop one only zeroes it; the packet-bound hop FUN_06d955c0 writes the real value, folded
    // in below once the equipment list exists.
    wire->equipmentCount = 0;

    RPCIDBlockToWire(&wire->comCostume, source->comCostume);   // <- src+0x274
    RPCIDBlockToWire(&wire->baseCostume, source->baseCostume);  // <- src+0x2a8

    // 06d89d28: one 0x18 wire record per EquipDesc. Unlike FUN_06d8c830 this loop has NO
    // is_internal gate -- it always copies the hardpoint.
    for (std::list<EquipDesc>::const_iterator it = source->equipment.m_Items.begin();
         it != source->equipment.m_Items.end(); ++it) {
        // The null test skips only the zero stores.
        RPCEquipWireRecord* record = static_cast<RPCEquipWireRecord*>(
            ::operator new(sizeof(RPCEquipWireRecord), std::nothrow));
        if (record != nullptr) {
            RPCContainerInitRecord(record);
        }
        record->archID = it->m_ArchID;
        record->count = it->m_Count;
        record->health = it->m_Health;
        record->id = it->m_ID;
        record->equipped = it->m_Equipped;
        // EquipDesc+0x18 (bMission) -> record +0x0f (06d89d72); the receiver puts it straight
        // back (06d848fd). Every other user of the record leaves +0x0f at zero.
        record->mission = (unsigned char)(it->m_Mission ? 1 : 0);
        const unsigned int length = RPCContainerStringLength(it->m_Hardpoint);
        record->hardpoint = RPCContainerCopyString(it->m_Hardpoint, length + 1);
        record->hardpointSize = (unsigned short)(length + 1);
        wire->equipment.PushBack(record);
    }

    // FUN_06d955c0's postscript (06d959c6), the only thing the packet-bound hop adds:
    // +0x260 = the list's size truncated to a byte, or 0. +0x260 is the count the wire codec
    // emits and the decoder loops on, so it must not be left zero.
    {
        const RPCEquipWireListHeader* header = wire->equipment.GetList();
        wire->equipmentCount = (header != nullptr) ? (unsigned char)(header->size & 0xff) : 0;
    }

    // 06d89dd2: list assignment of src+0x254 onto rec+0x268, each value moved as two raw
    // dwords.
    wire->collisionGroups.AssignRange(source->collisionGroups.begin(),
                                      source->collisionGroups.end());
}

void RPCCharacterInfoRecordFromWire(CharacterSet::CharacterInfo* dest,
                                    const RPCCharacterInfoWireRecord* wire) {
    dest->id = wire->characterID;
    // The receiver re-normalises both flags to 0/1 instead of copying the byte back verbatim.
    dest->isRestart = (unsigned char)(wire->isRestart != 0 ? 1 : 0);
    dest->isAutoSave = (unsigned char)(wire->isAutoSave != 0 ? 1 : 0);
    dest->name = wire->characterName;
    dest->description = wire->description;
    dest->descripStrID = wire->descripStrID;
    dest->timestampLow = wire->timestampLow;
    dest->timestampHigh = wire->timestampHigh;
    dest->shipArchetype = wire->shipArchetype;
    dest->money = (int)wire->money;
    dest->voiceID = wire->voiceID;               // -> dst+0x26c
    dest->rank = wire->rank;                  // -> dst+0x270
    dest->baseID = wire->baseID;                // -> dst+0x264
    dest->locationID = wire->locationID;            // -> dst+0x268
    dest->systemID = wire->systemID;              // -> dst+0x260
    std::memcpy(&dest->hullStatus, &wire->hullStatusBits, sizeof(dest->hullStatus));  // -> dst+0x244
    dest->numKills = (int)wire->numKills;              // -> dst+0x238
    dest->numMissionFailures = (int)wire->numMissionFailures;    // -> dst+0x240
    dest->numMissionSuccesses = (int)wire->numMissionSuccesses;   // -> dst+0x23c

    RPCIDBlockFromWire(dest->comCostume, wire->comCostume);   // -> dst+0x274
    RPCIDBlockFromWire(dest->baseCostume, wire->baseCostume);  // -> dst+0x2a8

    // 06d84839: one EquipDesc per wire record. Only the list HEADER is tested; the dummy and
    // each node's record are used as they are.
    dest->equipment.m_Items.clear();
    const RPCEquipWireListHeader* header = wire->equipment.GetList();
    if (header != nullptr) {
        for (const RPCEquipWireNode* node = header->head->next; node != header->head;
             node = node->next) {
            const RPCEquipWireRecord* record = node->value;
            EquipDesc item;
            item.SetArchID(record->archID);
            item.SetCount(record->count);
            item.SetID(record->id);
            item.SetEquipped(record->equipped);
            item.SetStatus(record->health);
            item.m_Mission = (record->mission != 0);        // a direct store at +0x18
            // Unlike the other two equipment receivers this one has NO conditional and no
            // make_internal branch -- it interns and stores whatever the record holds.
            // Interning is required: set_hardpoint only stores the pointer.
            CacheString hardpoint;
            hardpoint.m_Value = StringAlloc(record->hardpoint, false);
            item.SetHardpoint(hardpoint);
            dest->equipment.m_Items.push_back(item);
        }
    }

    // 06d84934: list assignment from rec+0x268 onto the fresh record's empty +0x254 list,
    // which reduces to one append per node.
    dest->collisionGroups.clear();
    for (const RPCCollisionGroupNode* node = wire->collisionGroups.m_Head->next;
         node != wire->collisionGroups.m_Head; node = node->next) {
        // The value moves as two raw dwords, pad included.
        CollisionGroupDesc item;
        std::memcpy(&item, &node->value, sizeof(item));
        dest->collisionGroups.push_back(item);
    }
}

// 06d94305 (decoder) and 06d95ad4 (FUN_06d955c0): untested new(0xc), spliced before the
// dummy. The dummy is the one the packet constructor built (06d9d52f), so it is read without a
// test, as retail reads packet+0x28.
void RPCCharacterInfoWireList::PushBack(RPCCharacterInfoWireRecord* record) {
    RPCCharacterInfoWireNode* dummy = m_Head;
    RPCCharacterInfoWireNode* tail = dummy->prev;
    RPCCharacterInfoWireNode* node = static_cast<RPCCharacterInfoWireNode*>(
        ::operator new(sizeof(RPCCharacterInfoWireNode), std::nothrow));
    node->next = dummy;
    if (tail == nullptr) {
        tail = node;
    }
    node->prev = tail;
    dummy->prev = node;
    node->prev->next = node;
    node->value = record;
    ++m_Size;
}

// FUN_06d93350, the CHARACTERINFO destructor's body, in retail's two passes. Pass 1: for every
// node whose value is non-null, the record's owned members in retail's order, then the record;
// the nodes are left alone. Pass 2: every node unlinked and freed (FUN_06d901f0), then the
// sentinel.
void RPCCharacterInfoWireList::Release() {
    RPCCharacterInfoWireNode* node = m_Head->next;
    while (node != m_Head) {
        RPCCharacterInfoWireRecord* record = node->value;
        if (record != nullptr) {
            // FUN_06d95b60 (the id array at +0x14) and the block, for +0x274 then +0x278.
            if (record->comCostume != nullptr) {
                record->comCostume->Destroy();
                ::operator delete(record->comCostume);
            }
            if (record->baseCostume != nullptr) {
                record->baseCostume->Destroy();
                ::operator delete(record->baseCostume);
            }
            // COMMON.DLL's list<CollisionGroupDesc>::erase(begin, end), then the sentinel. No
            // test: the record's constructor always built the sentinel.
            RPCCollisionGroupList& groups = record->collisionGroups;
            RPCCollisionGroupNode* group = groups.m_Head->next;
            while (group != groups.m_Head) {
                RPCCollisionGroupNode* erased = group;
                group = group->next;
                erased->prev->next = erased->next;
                erased->next->prev = erased->prev;
                ::operator delete(erased);
                --groups.m_Size;
            }
            ::operator delete(groups.m_Head);
            groups.m_Head = nullptr;
            groups.m_Size = 0;
            record->equipment.Destroy();
            // The two basic_string destructors (+0x214 then +0x204) run as the record's
            // member destructors, in the same order.
            delete record;
        }
        node = node->next;
    }
    RPCCharacterInfoWireNode* sentinel = m_Head;
    RPCCharacterInfoWireNode* erase = sentinel->next;
    while (erase != sentinel) {
        RPCCharacterInfoWireNode* erased = erase;
        erase = erase->next;
        erased->prev->next = erased->next;
        erased->next->prev = erased->prev;
        ::operator delete(erased);
        --m_Size;
    }
    ::operator delete(m_Head);
    m_Head = nullptr;
    m_Size = 0;
}

// Helpers local to this file.
namespace
{
    // FUN_06d94460's id-block copy (06d94692 for +0x274, 06d94770 for +0x278). The null test only
    // skips the zero stores; for an UNSIGNED non-zero count an untested new(count * 4) and a copy
    // whose bound re-reads the DESTINATION's count.
    void RPCIDBlockWireCopy(RPCCostumeWire** out, const RPCCostumeWire* source) {
        if (source == nullptr) {
            return;
        }
        RPCCostumeWire* block = static_cast<RPCCostumeWire*>(
            ::operator new(sizeof(RPCCostumeWire), std::nothrow));
        if (block != nullptr) {
            block->m_IDs = nullptr;
            block->m_Count = 0;
            block->m_RightHand = 0;
            block->m_LeftHand = 0;
            block->m_Body = 0;
            block->m_Head = 0;
        }
        *out = block;
        block->m_Body = source->m_Body;
        block->m_Head = source->m_Head;
        block->m_RightHand = source->m_RightHand;
        block->m_LeftHand = source->m_LeftHand;
        block->m_Count = source->m_Count;
        if ((unsigned int)block->m_Count == 0)
            return;
        block->m_IDs = static_cast<unsigned int*>(
            ::operator new((unsigned int)block->m_Count << 2, std::nothrow));
        for (unsigned int i = 0; i < (unsigned int)block->m_Count; ++i) {
            block->m_IDs[i] = source->m_IDs[i];
        }
    }
} // namespace

// IServerImpl::HandleCharacterInfo 06d849fe. Same members, same order as the packet
// destructor's pass 1, but with the id blocks going through FUN_06d84c10 (destroy + free).
void RPCCharacterInfoWireRecordFree(RPCCharacterInfoWireRecord* record) {
    if (record->comCostume != nullptr) {
        RPCIDBlockWireFree(record->comCostume);
    }
    if (record->baseCostume != nullptr) {
        RPCIDBlockWireFree(record->baseCostume);
    }
    // 06d84a30: the std::list<CollisionGroupDesc> destructor on +0x268 (the dummy was built by
    // the record constructor, so never null).
    RPCCollisionGroupList& groups = record->collisionGroups;
    RPCCollisionGroupNode* group = groups.m_Head->next;
    while (group != groups.m_Head) {
        RPCCollisionGroupNode* erased = group;
        group = group->next;
        erased->prev->next = erased->next;
        erased->next->prev = erased->prev;
        ::operator delete(erased);
        --groups.m_Size;
    }
    ::operator delete(groups.m_Head);
    groups.m_Head = nullptr;
    groups.m_Size = 0;
    record->equipment.Destroy();
    // The two basic_string destructors (+0x214 then +0x204) run as the record's member
    // destructors, in the same order.
    delete record;
}

// FUN_06d94460 (`this` = the packet, argument = the destination header).
void RPCCharacterInfoWireList::Copy(const RPCCharacterInfoWireList* source) {
    // The source dummy is read untested; the loop bound re-reads it every round.
    for (const RPCCharacterInfoWireNode* node = source->m_Head->next; node != source->m_Head;
         node = node->next) {
        const RPCCharacterInfoWireRecord* from = node->value;
        if (from == nullptr) {
            continue;
        }
        // new(0x27c); the null test skips only the constructor -- the copy below runs on the
        // result either way, as in the sender. Retail's constructor leaves +0x230..+0x240
        // alone; every field it does not set is overwritten below.
        RPCCharacterInfoWireRecord* to = new (std::nothrow) RPCCharacterInfoWireRecord();
        to->collisionGroups.Init();

        to->characterID = from->characterID;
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

        RPCIDBlockWireCopy(&to->comCostume, from->comCostume);
        RPCIDBlockWireCopy(&to->baseCostume, from->baseCostume);

        to->equipment.Copy(&from->equipment);
        // +0x260 is DERIVED from the copy, not copied (same postscript as FUN_06d955c0).
        {
            const RPCEquipWireListHeader* header = to->equipment.GetList();
            to->equipmentCount = (header != nullptr) ? (unsigned char)(header->size & 0xff) : 0;
        }

        // List assignment inlined (06d94880), each value moved as two raw dwords.
        to->collisionGroups.AssignRange(
            RPCCollisionGroupNodeIterator(from->collisionGroups.m_Head->next),
            RPCCollisionGroupNodeIterator(from->collisionGroups.m_Head));

        PushBack(to);
    }
}

// ===========================================================================
// The flattened FmtStr (ch1 0x1b, ch2 0x29, 0x34, 0x35, 0x45)
// ===========================================================================

unsigned int RPCFlattenedFmtStrSize(const FmtStr& source) {
    unsigned int total = 6;
    for (const FmtStr::Val* node = source.m_Head; node != nullptr; node = node->m_Next) {
        total += node->GetFlattenedSize();
    }
    return total;
}

// Every retail site (e.g. 06d88de7) stores the size and hands an untested new(size) straight
// to FmtStr::flatten.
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

// The two CHARACTERINFO list destructors (FUN_06d852e0 / FUN_06d85340) are
// ~MetaList / ~OwnerList of OwnerList<CharacterSet::CharacterInfo>
// (src/include/Common/MetaList.h + CharacterSet.h).
