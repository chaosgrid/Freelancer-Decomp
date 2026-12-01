// The container serializer: builds, copies and frees the std::list-shaped containers (equipment
// handles and collision-group lists) that seven packet types carry in their payload. The
// layouts are documented at the top of rpc_containers.h. The wire codecs that use them are in
// rpc_wire_characterinfo.cpp, rpc_wire_createobject.cpp and rpc_wire_ch1/2/3.cpp. The FmtStr
// flatten helpers are at the end.
//
// Retail: rpclocal.dll.

#include "rpc_containers.h"
#include "rpc_payloads.h"
#include "rpc_containers_internal.h"

// Retail imports COMMON.DLL EquipDesc::is_internal (.rdata:06db30d8) and ::make_internal
// (.rdata:06db3070) and uses them as the hardpoint gate on both sides of the wire.
#include "common_goods.h"
// The CREATESHIP / CREATESOLAR codec's other COMMON imports (IAT slots from the call bytes):
// [06db3108] Archetype::LargeIDToSmallID, [06db3000] SmallIDToLargeID, [06db3110]
// GetArchMaxHitPts, [06db305c] SinglePlayer, and the data import [06db3100] SUBOBJ_ID_NONE
// (the slot holds the ADDRESS of the ushort).
#include "common_misc.h"
#include "rpc_packet_classes.h"
#include "bit_cast.h"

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
// constructor/destructor, and so does this port (rpc_packet_registry.cpp); what is left
// here are the list and handle primitives those bodies and the codecs share.

// ===========================================================================
// Small helpers. Retail calls MSVCRT's VC6 operator new, which returns NULL on failure, and
// FUN_06db1dc2 (operator delete) directly. The port uses std::nothrow and tests the result
// only where the retail site does: a new-expression with an initializer is tested, a bare
// operator new call is not (a failure faults on the next store, in retail and here alike).
// ===========================================================================

// Retail's inline strlen (06d8d04f), with no null test in front.
static unsigned int RPCContainerStringLength(const char* text) {
    unsigned int length = 0;
    while (text[length] != '\0') {
        ++length;
    }
    return length;
}

// Untested new(sizeWithNul), then retail's byte loop (06d8d070, 06d91503), bounded by the
// terminator, not by the size it allocated.
static char* RPCContainerCopyString(const char* text, unsigned int sizeWithNul) {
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

static void RPCContainerFreeRecord(RPCEquipWireRecord* record) {
    // FUN_06d91340 at 06d9135b. The hardpointSize field is NOT consulted.
    if (record == nullptr) {
        return;
    }
    if (record->hardpoint != nullptr) {
        ::operator delete(record->hardpoint);
    }
    ::operator delete(record);
}

// ===========================================================================
// FUN_06d913e0
// ===========================================================================
RPCEquipWireListHeader* CRPCEquipWireHandle::GetList() const {
    return m_List;
}

// ===========================================================================
// FUN_06d91580 -- push_back. When the handle is still null it first builds the list (0xc
// header, self-linked 0xc dummy node), then links a new 0xc node in front of the dummy.
// ===========================================================================
// The "build the list" half. Retail inlines it twice, identically: push_back 06d9159f and the
// deep copy 06d91426. The header allocation is tested and a null header is stored into the
// handle all the same before the caller bails out on it; the dummy's allocation is untested.
static RPCEquipWireListHeader* RPCEquipHandleBuildList(CRPCEquipWireHandle* handle) {
    RPCEquipWireListHeader* header =
        static_cast<RPCEquipWireListHeader*>(::operator new(sizeof(RPCEquipWireListHeader),
                                                             std::nothrow));
    if (header != nullptr) {
        // +0x00 is the list's (empty) allocator object: retail copies one byte of an
        // allocator temporary that holds no value. +0x01..+0x03 are never written.
        header->allocator = 0;
        header->Pad_0x01[0] = 0;
        header->Pad_0x01[1] = 0;
        header->Pad_0x01[2] = 0;
        RPCEquipWireNode* dummy =
            static_cast<RPCEquipWireNode*>(::operator new(sizeof(RPCEquipWireNode),
                                                           std::nothrow));
        dummy->next = dummy;
        dummy->prev = dummy;
        dummy->value = nullptr;   // never written by retail; the dummy's value is never read
        header->head = dummy;
        header->size = 0;
    }
    handle->m_List = header;
    return header;
}

// The common half of push_back (06d915ec), which the deep copy also inlines (06d9150d). The
// node's allocation is untested.
static void RPCEquipHandleLinkBack(RPCEquipWireListHeader* header, RPCEquipWireRecord* record) {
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

void CRPCEquipWireHandle::PushBack(RPCEquipWireRecord* record) {
    if (m_List == nullptr && RPCEquipHandleBuildList(this) == nullptr) {
        return;
    }
    RPCEquipHandleLinkBack(m_List, record);
}

// ===========================================================================
// FUN_06d91340 -- the handle's destructor
// ===========================================================================
void CRPCEquipWireHandle::Destroy() {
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
__declspec(dllexport) CRPCEquipWireHandle::~CRPCEquipWireHandle() {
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
void CRPCEquipWireHandle::Copy(const CRPCEquipWireHandle* source) {
    if (source->m_List == nullptr) {
        return;
    }
    if (m_List == nullptr && RPCEquipHandleBuildList(this) == nullptr) {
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
        to->status = from->status;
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
void CRPCEquipListPacket::AssignEquipHandle(const CRPCEquipWireHandle* source) {
    if (m_EquipHandle == nullptr) {
        CRPCEquipWireHandle* handle =
            static_cast<CRPCEquipWireHandle*>(::operator new(sizeof(CRPCEquipWireHandle),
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
void CRPCEquipListPacket::ExtractEquipHandle(CRPCEquipWireHandle* dest) const {
    if (m_EquipHandle != nullptr) {
        dest->Copy(m_EquipHandle);
    }
}

// ===========================================================================
// FUN_06d8c750 -- std::vector<EquipDesc> -> handle. With all clear only the UNequipped items
// travel (the cargo half).
// ===========================================================================
void RPCEquipHandleFromVector(CRPCEquipWireHandle* handle,
                              const EquipDescVector* source,
                              bool all) {
    const EquipDesc* item = source->Begin;
    const EquipDesc* end = source->End;

    for (; item != end; ++item) {
        if (!all && item->bEquipped) {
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
        record->archID = item->ArchId;
        record->count = item->Count;
        record->status = item->Health;
        record->id = item->Id;
        record->equipped = item->bEquipped;

        // EquipDesc::is_internal() (06d8c7cd) is the ONLY gate: a non-internal hardpoint
        // travels even when it is the empty string, as size 1 and a lone NUL. The size is
        // stored before the allocation it sizes.
        if (!item->is_internal()) {
            record->hardpointSize =
                (unsigned short)(RPCContainerStringLength(item->Hardpoint) + 1u);
            record->hardpoint = RPCContainerCopyString(item->Hardpoint, record->hardpointSize);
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
    for (EquipDesc* it = vector->Begin; it != vector->End; ++it) {
        it->~EquipDesc();
    }
    ::operator delete(vector->Begin);
    vector->Begin = nullptr;
    vector->End = nullptr;
    vector->Cap = nullptr;
}

__declspec(dllexport) void RPCEquipVectorFromHandle(EquipDescVector* dest,
                              const CRPCEquipWireHandle* source) {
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
        dest->Begin = block;
        dest->End = block;
        dest->Cap = block + wanted;
    }

    const RPCEquipWireNode* dummy = header->head;
    for (const RPCEquipWireNode* node = dummy->next; node != dummy; node = node->next) {
        const RPCEquipWireRecord* record = node->value;
        if (record == nullptr) {
            continue;
        }
        // Retail inserts a default EquipDesc at end and runs the setters on it in this order;
        // the reserved block never reallocates, so constructing in place is the same object.
        EquipDesc* slot = new (dest->End) EquipDesc();
        ++dest->End;
        slot->set_arch_id(record->archID);
        slot->set_count(record->count);
        slot->set_status(record->status);
        slot->set_id(record->id);
        slot->set_equipped(record->equipped);
        // Interning is not cosmetic: set_hardpoint just stores the pointer, and the RECORD's
        // copy is freed with the packet.
        if (record->hardpointSize != 0) {
            CacheString hp;
            hp.Value = StringAlloc(record->hardpoint, false);
            slot->set_hardpoint(hp);
        } else {
            slot->make_internal();
        }
    }
}

// ===========================================================================
// FUN_06d87ec0 / FUN_06d880a0 -- handle -> equipment list
//
// Retail builds its EquipDescList with COMMON.DLL std::list<EquipDesc>::_Buynode; the element
// is a default EquipDesc filled through the five setters in this order, then set_hardpoint
// (interned) or make_internal. Appending is a raw tail insert (06d87f56), NOT
// add_equipment_item -- retail does no combinable merging here and never touches NextId.
// ===========================================================================
__declspec(dllexport) void RPCEquipListFromHandle(EquipDescList& dest, const CRPCEquipWireHandle* source) {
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
        desc.set_arch_id(record->archID);
        desc.set_count(record->count);
        desc.set_status(record->status);
        desc.set_id(record->id);
        desc.set_equipped(record->equipped);
        // A zero length is the internal case. Interning is not cosmetic: set_hardpoint only
        // stores the pointer, and the RECORD's copy dies with the packet.
        if (record->hardpointSize != 0) {
            CacheString hardpoint;
            hardpoint.Value = StringAlloc(record->hardpoint, false);
            desc.set_hardpoint(hardpoint);
        } else {
            desc.make_internal();
        }
        dest.Items.push_back(desc);
    }
}

// ===========================================================================
// IServerImpl::ReqEquipment 0x06d8cff0 -- equipment list -> handle
//
// Field map (EquipDesc -> wire): +0x04 ArchId -> +0x00, +0x14 Count -> +0x04, +0x10 Health ->
// +0x08, +0x02 Id -> +0x0c, +0x0c bEquipped -> +0x0e; internal equipment (is_internal) sends no
// hardpoint, else strlen + 1 into +0x10 and the copy into +0x14.
//
// Retail leaves wire+0x0f (EquipDesc::bMission) at zero: REQEQUIPMENT/REQCARGO do not carry it;
// only ch2 0x03 CHARACTERINFO does. Reproduced as found.
// ===========================================================================
void RPCEquipHandleFromList(CRPCEquipWireHandle* handle, const EquipDescList& source) {
    for (std::list<EquipDesc>::const_iterator it = source.Items.begin();
         it != source.Items.end(); ++it) {
        // The null test skips only the zeroing; the stores below then go through the null
        // pointer exactly as retail's do.
        RPCEquipWireRecord* record =
            static_cast<RPCEquipWireRecord*>(::operator new(sizeof(RPCEquipWireRecord),
                                                             std::nothrow));
        if (record != nullptr) {
            RPCContainerInitRecord(record);
        }
        record->archID = it->ArchId;
        record->count = it->Count;
        record->status = it->Health;
        record->id = it->Id;
        record->equipped = it->bEquipped;

        // Retail 06d8d040: the ONLY gate is is_internal(), so an empty but non-internal
        // hardpoint travels as size 1 and a lone terminator. No null test on the hardpoint
        // (a non-internal one always points at an interned string). The size is written
        // BEFORE the allocation it sizes.
        if (!it->is_internal()) {
            record->hardpointSize =
                (unsigned short)(RPCContainerStringLength(it->Hardpoint) + 1u);
            record->hardpoint = RPCContainerCopyString(it->Hardpoint, record->hardpointSize);
        }
        handle->PushBack(record);
    }
}

// ===========================================================================
// Collision groups
// ===========================================================================

// FUN_06d8f7d0 (payload+0x00).
__declspec(dllexport) const CRPCCollisionGroupList* RPCPacketCollisionGroups(const CDAPacket* packet) {
    return &static_cast<const CRPCCollisionGroupPacket*>(packet)->m_Wire;
}

// Stand-in for the create-object record constructors' std::list ctor, which builds the dummy
// node (the packet classes build theirs in rpc_packet_registry.cpp, as 0x06d9e8b0 / 0x06da10b0
// do). The dummy's allocation is untested.
void CRPCCollisionGroupList::Init() {
    if (m_Head != nullptr) {
        return;   // already constructed
    }
    RPCCollisionGroupNode* dummy =
        static_cast<RPCCollisionGroupNode*>(::operator new(sizeof(RPCCollisionGroupNode),
                                                            std::nothrow));
    dummy->next = dummy;
    dummy->prev = dummy;
    dummy->id = 0;   // the dummy's value is never read
    dummy->healthBits = 0;
    m_Allocator = 0;
    Pad_0x01[0] = 0;
    Pad_0x01[1] = 0;
    Pad_0x01[2] = 0;
    m_Head = dummy;
    m_Size = 0;
}

// FUN_06d8f710 -- list assignment, in retail's three phases, from an array of 8-byte
// values. The phases live in RPCCollisionGroupListAssignRange (rpc_containers.h).
void RPCCollisionGroupListAssign(CRPCCollisionGroupList* list,
                                 const RPCCollisionGroupDescMirror* items,
                                 unsigned int count) {
    list->Init();
    RPCCollisionGroupListAssignRange(list, items, items + count);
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
    list->Pad_0x01[0] = 0;
    list->Pad_0x01[1] = 0;
    list->Pad_0x01[2] = 0;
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

void RPCRelationListPushBack(CRPCRelationList* list, const RPCRelation& value) {
    // 06d88e81: the value lives in its own new(8) block, stored through with no test.
    RPCRelation* block =
        static_cast<RPCRelation*>(::operator new(sizeof(RPCRelation), std::nothrow));
    block->groupID = value.groupID;
    block->feelingBits = value.feelingBits;
    list->Link(block);
}

void CRPCRelationList::Link(RPCRelation* block) {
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

void CRPCMissionObjectiveList::PushBack(RPCMissionObjectiveRecord* record) {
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
    const CRPCMissionObjectiveList* list, unsigned int index) {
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
// types the shared CEqObjCreateInfo (src/include/server_createinfo.h) really holds. See
// the declarations in rpc_containers.h.
// ===========================================================================

// One CollisionGroupDesc as retail's node copy moves it: two dwords, the first holding the
// ushort id and the struct's two padding bytes.
static void RPCCollisionGroupDescDecode(CollisionGroupDesc& desc, unsigned int idWord,
                                        unsigned int healthBits) {
    desc.Id = static_cast<unsigned short>(idWord & 0xffffu);
    desc.Pad02 = static_cast<unsigned short>(idWord >> 16);
    std::memcpy(&desc.Health, &healthBits, sizeof(healthBits));
}

// 06d8505c: std::list assignment. The receiver's static has been cleared since the previous
// packet, so in practice only the append runs.
__declspec(dllexport) void RPCCollisionGroupListFromWire(std::list<CollisionGroupDesc>& dest,
                                   const CRPCCollisionGroupList* source) {
    const RPCCollisionGroupNode* dummy = source->m_Head;
    const RPCCollisionGroupNode* node = dummy->next;
    std::list<CollisionGroupDesc>::iterator it = dest.begin();
    while (it != dest.end() && node != dummy) {
        RPCCollisionGroupDescDecode(*it, node->id, node->healthBits);
        ++it;
        node = node->next;
    }
    dest.erase(it, dest.end());
    while (node != dummy) {
        CollisionGroupDesc desc;
        RPCCollisionGroupDescDecode(desc, node->id, node->healthBits);
        dest.push_back(desc);
        node = node->next;
    }
}

// 06d8c8e2, inlined in FUN_06d8c830: one 0x18 wire record per EquipDesc, with NO bEquipped
// filter (this is not FUN_06d8c750's cargo path). status goes through x87; the same field map
// and is_internal() gate as RPCEquipHandleFromList.
static void RPCEquipHandleFromEquipDescVector(CRPCEquipWireHandle* handle,
                                              const EquipDescVector& source) {
    for (const EquipDesc* item = source.Begin; item != source.End; ++item) {
        // The null test skips only the zeroing; the stores go through the result either way.
        RPCEquipWireRecord* record =
            static_cast<RPCEquipWireRecord*>(::operator new(sizeof(RPCEquipWireRecord),
                                                             std::nothrow));
        if (record != nullptr) {
            RPCContainerInitRecord(record);
        }
        record->archID = item->ArchId;
        record->count = item->Count;
        record->status = item->Health;
        record->id = item->Id;
        record->equipped = item->bEquipped;
        // The size is stored before the allocation it sizes.
        if (!item->is_internal()) {
            record->hardpointSize =
                static_cast<unsigned short>(RPCContainerStringLength(item->Hardpoint) + 1u);
            record->hardpoint = RPCContainerCopyString(item->Hardpoint, record->hardpointSize);
        }
        handle->PushBack(record);
    }
}

// Retail appends through COMMON.DLL::std::vector<EquipDesc>::insert(end, 1, value)
// (06d84fc8); VC6 grows that by doubling. The block comes from ::operator new because
// ~EquipDescVector (Common 0x06269110) releases it with ::operator delete.
static void RPCEquipDescVectorPushBack(EquipDescVector& vector, const EquipDesc& item) {
    if (vector.End == vector.Cap) {
        const unsigned int count = static_cast<unsigned int>(vector.End - vector.Begin);
        const unsigned int newCap = (count == 0u) ? 1u : count * 2u;
        // VC6 allocator<EquipDesc>::allocate: a bare operator new, no test.
        EquipDesc* block = static_cast<EquipDesc*>(
            ::operator new(sizeof(EquipDesc) * newCap, std::nothrow));
        for (unsigned int index = 0; index < count; ++index) {
            new (&block[index]) EquipDesc(vector.Begin[index]);
        }
        ::operator delete(vector.Begin);
        vector.Begin = block;
        vector.End = block + count;
        vector.Cap = block + newCap;
    }
    new (vector.End) EquipDesc(item);
    ++vector.End;
}

// 06d84f86, inlined in FUN_06d84ed0. Per node a default EquipDesc is APPENDED to the record's
// vector and the setters run on it in this order (note set_status last), then set_hardpoint
// (interned) or make_internal. Unlike FUN_06d84d60 there is no null-record test here.
static void RPCEquipDescVectorAppendFromHandle(EquipDescVector& dest,
                                               const CRPCEquipWireHandle* source) {
    const RPCEquipWireListHeader* header = source->GetList();
    if (header == nullptr) {
        return;
    }
    const RPCEquipWireNode* dummy = header->head;
    for (const RPCEquipWireNode* node = dummy->next; node != dummy; node = node->next) {
        const RPCEquipWireRecord* record = node->value;
        EquipDesc blank;
        RPCEquipDescVectorPushBack(dest, blank);
        EquipDesc& slot = *(dest.End - 1);
        slot.set_arch_id(record->archID);
        slot.set_count(record->count);
        slot.set_id(record->id);
        slot.set_equipped(record->equipped);
        slot.set_status(record->status);
        if (record->hardpointSize != 0) {
            CacheString hardpoint;
            hardpoint.Value = StringAlloc(record->hardpoint, false);
            slot.set_hardpoint(hardpoint);
        } else {
            slot.make_internal();
        }
    }
}

// ===========================================================================
// The create-object header (ch2 0x04 CREATESHIP, 0x42 CREATESOLAR)
//
// FUN_06d8c830 and FUN_06d84ed0 on the shared CEqObjCreateInfo; the wire side is laid
// out in rpc_containers.h.
// ===========================================================================

// The abstract base's constructor part, inlined into both packet constructors in the same
// order (CREATESHIP 06d9cca2, CREATESOLAR 06d9e66b): packet+0x20..+0x2c, then the six dwords
// at +0x30..+0x44 zeroed LAST first (FUN_06d9cda0), +0x48..+0x54, the identity quaternion
// at +0x58 (FUN_06d931c0), +0x68..+0x70. Nothing is tested. The two Common.dll containers that
// follow are the derived RPCCreateObjectWire's members.
CRPCCreateObjectHead::CRPCCreateObjectHead() {
    m_ObjID = 0;
    m_ArchetypeNickname = 0;
    m_DockingBaseID = 0;
    m_VibeGroupID = 0;
    m_IDs = nullptr;                                      // +0x44
    m_IDCount = 0;                                        // +0x40
    m_CostumeRightHand = 0;                                     // +0x3c
    m_CostumeLeftHand = 0;                                     // +0x38
    m_CostumeBody = 0;                                     // +0x34
    m_CostumeHead = 0;                                     // +0x30
    m_VoiceID = 0;
    m_PosX = 0.0f;
    m_PosY = 0.0f;
    m_PosZ = 0.0f;
    m_OrientW = 1.0f;
    m_OrientX = 0.0f;
    m_OrientY = 0.0f;
    m_OrientZ = 0.0f;
    m_HitPts = 0;
    m_LoadoutID = 0;
    m_Equipment.m_List = nullptr;
}

// The tail of the base part of FUN_06d97b90 (== FUN_06d9e740 from 06d9e81c): the handle at
// packet+0x70 through FUN_06d91340, then the id block at +0x44 freed (no nulling). The two
// containers above it in memory were destroyed first by the derived RPCCreateObjectWire's
// member destructors, which is also retail's EH order (FuncInfo_06db70a4).
CRPCCreateObjectHead::~CRPCCreateObjectHead() {
    // The handle goes first; its own member destructor then finds it null.
    m_Equipment.Destroy();
    if (m_IDs != nullptr) {
        ::operator delete(m_IDs);
    }
}

// FUN_06d8c830.
void RPCCreateObjectHeaderWrite(RPCCreateObjectWire* wire,
                                const CEqObjCreateInfo& source) {
    wire->m_ObjID = source.ObjId;
    wire->m_ArchetypeNickname = source.ArchetypeNickname;
    wire->m_DockingBaseID = source.DockingBaseId;
    wire->m_VibeGroupID = source.VibeGroupId;
    wire->m_CostumeHead = source.CostumeHead;
    wire->m_CostumeBody = source.CostumeBody;
    wire->m_CostumeLeftHand = source.CostumeLeftHand;
    wire->m_CostumeRightHand = source.CostumeRightHand;

    // An untested new(count << 2), made unconditionally (a count of 0 included), then a
    // signed-guarded copy with no bound. A Costume holds at most eight accessories, so a
    // CEqObjCreateInfo built from one never carries a larger count.
    const int count = source.CostumeAccessoryCount;
    wire->m_IDCount = count;
    unsigned int* block = static_cast<unsigned int*>(
        ::operator new(static_cast<unsigned int>(count) << 2, std::nothrow));
    wire->m_IDs = block;
    const unsigned int* accessory = &source.CostumeAccessory[0];
    for (int i = 0; i < count; ++i) {
        block[i] = accessory[i];
    }

    wire->m_VoiceID = source.VoiceId;
    wire->m_PosX = source.Position.x;
    wire->m_PosY = source.Position.y;
    wire->m_PosZ = source.Position.z;
    wire->m_OrientW = source.Orientation.w;
    wire->m_OrientX = source.Orientation.x;
    wire->m_OrientY = source.Orientation.y;
    wire->m_OrientZ = source.Orientation.z;
    wire->m_HitPts = static_cast<unsigned int>(source.HitPts);
    wire->m_LoadoutID = source.LoadoutId;

    RPCEquipHandleFromEquipDescVector(&wire->m_Equipment, source.Equipment);
    // Into the lists the packet constructor built (06d9cce2 / 06d9ccf3).
    wire->collisionGroups = source.CollisionGroups;
    wire->damage = source.Damage;
}

// FUN_06d84ed0.
__declspec(dllexport) void RPCCreateObjectHeaderRead(CEqObjCreateInfo& dest,
                               const RPCCreateObjectWire* wire) {
    dest.ObjId = wire->m_ObjID;
    dest.ArchetypeNickname = wire->m_ArchetypeNickname;
    dest.DockingBaseId = wire->m_DockingBaseID;
    dest.VibeGroupId = wire->m_VibeGroupID;
    dest.CostumeHead = wire->m_CostumeHead;
    dest.CostumeBody = wire->m_CostumeBody;
    dest.CostumeLeftHand = wire->m_CostumeLeftHand;
    dest.CostumeRightHand = wire->m_CostumeRightHand;

    // An unsigned loop after a signed guard, so a negative count copies nothing. No bound on
    // the destination and no test on the id block: the count and the block were produced
    // together by RPCCreateObjectHeaderWrite (at most eight).
    const int count = wire->m_IDCount;
    dest.CostumeAccessoryCount = count;
    if (count > 0) {
        unsigned int* accessory = &dest.CostumeAccessory[0];
        for (unsigned int i = 0; i < static_cast<unsigned int>(wire->m_IDCount); ++i) {
            accessory[i] = wire->m_IDs[i];
        }
    }

    dest.VoiceId = wire->m_VoiceID;
    dest.Position.x = wire->m_PosX;
    dest.Position.y = wire->m_PosY;
    dest.Position.z = wire->m_PosZ;
    dest.Orientation.w = wire->m_OrientW;
    dest.Orientation.x = wire->m_OrientX;
    dest.Orientation.y = wire->m_OrientY;
    dest.Orientation.z = wire->m_OrientZ;
    dest.HitPts = static_cast<int>(wire->m_HitPts);
    dest.LoadoutId = wire->m_LoadoutID;

    RPCEquipDescVectorAppendFromHandle(dest.Equipment, &wire->m_Equipment);
    // Into the record's own list (emptied by clear() since the last packet).
    dest.CollisionGroups = wire->collisionGroups;
    dest.Damage = wire->damage;
}

// The receiver statics' constructor (06d83df0), per-packet clear (06d83ed0 / 06d83fa0) and
// destructor (06d843b0) are the shared type's inline members in src/include/server_createinfo.h.

// ===========================================================================
// ch2 0x03 CHARACTERINFO -- the record conversions and the wire list
//
// Sender 0x06d89890 / FUN_06d955c0, receiver IServerImpl::HandleCharacterInfo
// 0x06d84490. The layout derivation is in rpc_containers.h.
// ===========================================================================

// 06d89b30 (comCostume; baseCostume is the same run at 06d89c25); 06d84782 back the other way. The
// inline block is a Costume (server_characterset.h).
static void RPCIDBlockToWire(CRPCCostumeWire** out, const Costume& source) {
    // new(0x18); the null test only skips the zero stores -- the pointer is stored and
    // written through either way.
    CRPCCostumeWire* block = static_cast<CRPCCostumeWire*>(
        ::operator new(sizeof(CRPCCostumeWire), std::nothrow));
    if (block != nullptr) {
        block->m_IDs = nullptr;
        block->m_Count = 0;
        block->m_RightHand = 0;
        block->m_LeftHand = 0;
        block->m_Body = 0;
        block->m_Head = 0;
    }
    *out = block;
    block->m_Body = source.PartIds[1];            // <- src+0x278
    block->m_Head = source.PartIds[0];            // <- src+0x274
    block->m_LeftHand = source.PartIds[2];
    block->m_RightHand = source.PartIds[3];
    block->m_Count = static_cast<int>(source.AccessoryCount);   // <- src+0x2a4
    // The count is UNSIGNED and the copy is not bounded by the eight-slot array -- it walks
    // on from src+0x284.
    if ((unsigned int)block->m_Count == 0)
        return;
    block->m_IDs = static_cast<unsigned int*>(
        ::operator new((unsigned int)block->m_Count << 2, std::nothrow));
    const unsigned int* sourceIDs = &source.AccessoryIds[0];
    for (unsigned int i = 0; i < (unsigned int)block->m_Count; ++i) {
        block->m_IDs[i] = sourceIDs[i];
    }
}

static void RPCIDBlockFromWire(Costume& dest, const CRPCCostumeWire* block) {
    // FUN_06d84bf0, the record constructor's block init: +0x00..+0x0c and the count at +0x30.
    // Deviation: retail leaves the eight ids as heap garbage; the port zeroes them.
    dest.PartIds[0] = 0;
    dest.PartIds[1] = 0;
    dest.PartIds[2] = 0;
    dest.PartIds[3] = 0;
    dest.AccessoryCount = 0;
    for (unsigned int i = 0; i < 8u; ++i) {
        dest.AccessoryIds[i] = 0;
    }
    if (block == nullptr) {
        // A null block pointer skips the whole group.
        return;
    }
    dest.PartIds[1] = block->m_Body;
    dest.PartIds[0] = block->m_Head;
    dest.PartIds[3] = block->m_RightHand;
    dest.PartIds[2] = block->m_LeftHand;
    dest.AccessoryCount = static_cast<unsigned int>(block->m_Count);
    // Unsigned count, no bound against the eight slots, and the wire array is not tested --
    // the sender's loop mirrored.
    unsigned int* destIDs = &dest.AccessoryIds[0];
    for (unsigned int i = 0; i < (unsigned int)block->m_Count; ++i) {
        destIDs[i] = block->m_IDs[i];
    }
}

// FUN_06d95b60 -- the wire id block's destructor. Called by the CHARACTERINFO packet
// destructor FUN_06d93350; retail also reaches it from three EH unwind funclets, which the
// port's non-throwing constructors do not need.
void CRPCCostumeWire::Destroy() {
    if (m_IDs != nullptr) {
        ::operator delete(m_IDs);
    }
}

// FUN_06d84c10 -- the scalar deleting destructor: FUN_06d95b60's body, then the block.
static void RPCIDBlockWireFree(CRPCCostumeWire* block) {
    if (block == nullptr) {
        return;
    }
    block->Destroy();
    ::operator delete(block);
}

void RPCCharacterInfoRecordToWire(RPCCharacterInfoWireRecord* wire,
                                  const CCharacterSet::CharacterInfo* source) {
    // Retail's record constructor (06d89944) puts every owning field in a releasable state
    // before a single value is copied; the packet destructor can run after a half-built record.
    wire->comCostume = nullptr;
    wire->baseCostume = nullptr;
    wire->equipment.m_List = nullptr;
    wire->collisionGroups.m_Allocator = 0;
    wire->collisionGroups.Pad_0x01[0] = 0;
    wire->collisionGroups.Pad_0x01[1] = 0;
    wire->collisionGroups.Pad_0x01[2] = 0;
    wire->collisionGroups.m_Head = nullptr;
    wire->collisionGroups.m_Size = 0;
    // 06d899c1: the record constructor builds the std::list at +0x268 (the dummy node).
    wire->collisionGroups.Init();

    wire->characterID = source->Id;
    wire->isRestart = source->bIsRestart;
    wire->isAutoSave = source->bIsAutoSave;
    wire->characterName = source->Name;
    wire->description = source->Description;
    wire->descripStrID = source->DescripStrId;
    wire->timestampLow = source->TimestampLow;
    wire->timestampHigh = source->TimestampHigh;
    wire->shipArchetype = source->ShipArchetype;
    wire->money = static_cast<unsigned int>(source->Money);
    // The permuted nine; the sender/receiver pairs are listed on the struct in rpc_containers.h.
    wire->systemID = source->SystemId;            // <- src+0x260
    wire->voiceID = source->VoiceId;             // <- src+0x26c
    wire->rank = source->Rank;                // <- src+0x270
    wire->baseID = source->BaseId;              // <- src+0x264
    wire->locationID = source->LocationId;          // <- src+0x268
    // 06d89986: the record ctor's zero is the ONLY write retail ever makes to +0x24c. It still
    // travels -- see the note on the struct.
    wire->Field_0x24c = 0;
    // src+0x244 is the float HullStatus; the sender moves its four bytes as a dword.
    wire->hullStatusBits = BitCast<unsigned int>(source->HullStatus);
    wire->numKills = static_cast<unsigned int>(source->NumKills);             // <- src+0x238
    wire->numMissionFailures = static_cast<unsigned int>(source->NumMissionFailures);   // <- src+0x240
    wire->numMissionSuccesses = static_cast<unsigned int>(source->NumMissionSuccesses);  // <- src+0x23c
    // Hop one only zeroes it; the packet-bound hop FUN_06d955c0 writes the real value, folded
    // in below once the equipment list exists.
    wire->equipmentCount = 0;

    RPCIDBlockToWire(&wire->comCostume, source->ComCostume);   // <- src+0x274
    RPCIDBlockToWire(&wire->baseCostume, source->BaseCostume);  // <- src+0x2a8

    // 06d89d28: one 0x18 wire record per EquipDesc. Unlike FUN_06d8c830 this loop has NO
    // is_internal gate -- it always copies the hardpoint.
    for (std::list<EquipDesc>::const_iterator it = source->Equipment.Items.begin();
         it != source->Equipment.Items.end(); ++it) {
        // The null test skips only the zero stores.
        RPCEquipWireRecord* record = static_cast<RPCEquipWireRecord*>(
            ::operator new(sizeof(RPCEquipWireRecord), std::nothrow));
        if (record != nullptr) {
            RPCContainerInitRecord(record);
        }
        record->archID = it->ArchId;
        record->count = it->Count;
        record->status = it->Health;
        record->id = it->Id;
        record->equipped = it->bEquipped;
        // EquipDesc+0x18 (bMission) -> record +0x0f (06d89d72); the receiver puts it straight
        // back (06d848fd). Every other user of the record leaves +0x0f at zero.
        record->mission = (unsigned char)(it->bMission ? 1 : 0);
        const unsigned int length = RPCContainerStringLength(it->Hardpoint);
        record->hardpoint = RPCContainerCopyString(it->Hardpoint, length + 1u);
        record->hardpointSize = (unsigned short)(length + 1u);
        wire->equipment.PushBack(record);
    }

    // FUN_06d955c0's postscript (06d959c6), the only thing the packet-bound hop adds:
    // +0x260 = the list's size truncated to a byte, or 0. +0x260 is the count the wire codec
    // emits and the decoder loops on, so it must not be left zero.
    {
        const RPCEquipWireListHeader* header = wire->equipment.GetList();
        wire->equipmentCount = (header != nullptr) ? (unsigned char)(header->size & 0xffu) : 0;
    }

    // 06d89dd2: list assignment of src+0x254 onto rec+0x268, each value moved as two raw
    // dwords.
    RPCCollisionGroupListAssignRange(&wire->collisionGroups,
                                     source->CollisionGroups.begin(),
                                     source->CollisionGroups.end());
}

void RPCCharacterInfoRecordFromWire(CCharacterSet::CharacterInfo* dest,
                                    const RPCCharacterInfoWireRecord* wire) {
    dest->Id = wire->characterID;
    // The receiver re-normalises both flags to 0/1 instead of copying the byte back verbatim.
    dest->bIsRestart = (unsigned char)(wire->isRestart != 0 ? 1 : 0);
    dest->bIsAutoSave = (unsigned char)(wire->isAutoSave != 0 ? 1 : 0);
    dest->Name = wire->characterName;
    dest->Description = wire->description;
    dest->DescripStrId = wire->descripStrID;
    dest->TimestampLow = wire->timestampLow;
    dest->TimestampHigh = wire->timestampHigh;
    dest->ShipArchetype = wire->shipArchetype;
    dest->Money = static_cast<int>(wire->money);
    dest->VoiceId = wire->voiceID;               // -> dst+0x26c
    dest->Rank = wire->rank;                  // -> dst+0x270
    dest->BaseId = wire->baseID;                // -> dst+0x264
    dest->LocationId = wire->locationID;            // -> dst+0x268
    dest->SystemId = wire->systemID;              // -> dst+0x260
    std::memcpy(&dest->HullStatus, &wire->hullStatusBits, sizeof(dest->HullStatus));  // -> dst+0x244
    dest->NumKills = static_cast<int>(wire->numKills);              // -> dst+0x238
    dest->NumMissionFailures = static_cast<int>(wire->numMissionFailures);    // -> dst+0x240
    dest->NumMissionSuccesses = static_cast<int>(wire->numMissionSuccesses);   // -> dst+0x23c

    RPCIDBlockFromWire(dest->ComCostume, wire->comCostume);   // -> dst+0x274
    RPCIDBlockFromWire(dest->BaseCostume, wire->baseCostume);  // -> dst+0x2a8

    // 06d84839: one EquipDesc per wire record. Only the list HEADER is tested; the dummy and
    // each node's record are used as they are.
    dest->Equipment.Items.clear();
    const RPCEquipWireListHeader* header = wire->equipment.GetList();
    if (header != nullptr) {
        for (const RPCEquipWireNode* node = header->head->next; node != header->head;
             node = node->next) {
            const RPCEquipWireRecord* record = node->value;
            EquipDesc item;
            item.set_arch_id(record->archID);
            item.set_count(record->count);
            item.set_id(record->id);
            item.set_equipped(record->equipped);
            item.set_status(record->status);
            item.bMission = (record->mission != 0);        // a direct store at +0x18
            // Unlike the other two equipment receivers this one has NO conditional and no
            // make_internal branch -- it interns and stores whatever the record holds.
            // Interning is required: set_hardpoint only stores the pointer.
            CacheString hardpoint;
            hardpoint.Value = StringAlloc(record->hardpoint, false);
            item.set_hardpoint(hardpoint);
            dest->Equipment.Items.push_back(item);
        }
    }

    // 06d84934: list assignment from rec+0x268 onto the fresh record's empty +0x254 list,
    // which reduces to one append per node.
    dest->CollisionGroups.clear();
    for (const RPCCollisionGroupNode* node = wire->collisionGroups.m_Head->next;
         node != wire->collisionGroups.m_Head; node = node->next) {
        // The value moves as two raw dwords, pad included.
        CollisionGroupDesc item;
        std::memcpy(&item, &node->id, sizeof(item));
        dest->CollisionGroups.push_back(item);
    }
}

// 06d94305 (decoder) and 06d95ad4 (FUN_06d955c0): untested new(0xc), spliced before the
// dummy. The dummy is the one the packet constructor built (06d9d52f), so it is read without a
// test, as retail reads packet+0x28.
void CRPCCharacterInfoWireList::PushBack(RPCCharacterInfoWireRecord* record) {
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
void CRPCCharacterInfoWireList::Release() {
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
            CRPCCollisionGroupList& groups = record->collisionGroups;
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

// FUN_06d94460's id-block copy (06d94692 for +0x274, 06d94770 for +0x278). The null test only
// skips the zero stores; for an UNSIGNED non-zero count an untested new(count * 4) and a copy
// whose bound re-reads the DESTINATION's count.
static void RPCIDBlockWireCopy(CRPCCostumeWire** out, const CRPCCostumeWire* source) {
    if (source == nullptr) {
        return;
    }
    CRPCCostumeWire* block = static_cast<CRPCCostumeWire*>(
        ::operator new(sizeof(CRPCCostumeWire), std::nothrow));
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
    CRPCCollisionGroupList& groups = record->collisionGroups;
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
void CRPCCharacterInfoWireList::Copy(const CRPCCharacterInfoWireList* source) {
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
            to->equipmentCount = (header != nullptr) ? (unsigned char)(header->size & 0xffu) : 0;
        }

        // List assignment inlined (06d94880), each value moved as two raw dwords.
        RPCCollisionGroupListAssignRange(&to->collisionGroups,
                                         CRPCCollisionGroupNodeIterator(from->collisionGroups.m_Head->next),
                                         CRPCCollisionGroupNodeIterator(from->collisionGroups.m_Head));

        PushBack(to);
    }
}

// ===========================================================================
// The flattened FmtStr (ch1 0x1b, ch2 0x29, 0x34, 0x35, 0x45)
// ===========================================================================

unsigned int RPCFlattenedFmtStrSize(const FmtStr& source) {
    unsigned int total = 6;
    for (const FmtStr::Val* node = source.Head; node != nullptr; node = node->Next) {
        total += node->get_flattened_size();
    }
    return total;
}

// Every retail site (e.g. 06d88de7) stores the size and hands an untested new(size) straight
// to FmtStr::flatten.
void* RPCFlattenFmtStr(const FmtStr& source, unsigned int& outSize) {
    const unsigned int size = RPCFlattenedFmtStrSize(source);
    outSize = size;
    void* block = ::operator new(size, std::nothrow);
    source.flatten(block, size);
    return block;
}

__declspec(dllexport) void RPCUnflattenFmtStr(FmtStr& dest, void* buffer, unsigned int size) {
    dest.unflatten(buffer, size);
}

// The two CHARACTERINFO list destructors (FUN_06d852e0 / FUN_06d85340) are
// ~MetaList / ~OwnerList of OwnerList<CCharacterSet::CharacterInfo>
// (src/include/common_metalist.h + server_characterset.h).
