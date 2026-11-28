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
static unsigned int RpcContainerStringLength(const char* Text) {
    unsigned int Length = 0;
    while (Text[Length] != '\0') {
        ++Length;
    }
    return Length;
}

// Untested new(SizeWithNul), then retail's byte loop (06d8d070, 06d91503), bounded by the
// terminator, not by the size it allocated.
static char* RpcContainerCopyString(const char* Text, unsigned int SizeWithNul) {
    char* Block = static_cast<char*>(::operator new(SizeWithNul, std::nothrow));
    char* Out = Block;
    char Byte;
    do {
        Byte = *Text;
        ++Text;
        *Out = Byte;
        ++Out;
    } while (Byte != '\0');
    return Block;
}

static void RpcContainerFreeRecord(FRpcEquipWireRecord* Record) {
    // FUN_06d91340 at 06d9135b. The HardpointSize field is NOT consulted.
    if (Record == nullptr) {
        return;
    }
    if (Record->Hardpoint != nullptr) {
        ::operator delete(Record->Hardpoint);
    }
    ::operator delete(Record);
}

// ===========================================================================
// FUN_06d913e0
// ===========================================================================
FRpcEquipWireListHeader* FRpcEquipWireHandle::GetList() const {
    return List;
}

// ===========================================================================
// FUN_06d91580 -- push_back. When the handle is still null it first builds the list (0xc
// header, self-linked 0xc dummy node), then links a new 0xc node in front of the dummy.
// ===========================================================================
// The "build the list" half. Retail inlines it twice, identically: push_back 06d9159f and the
// deep copy 06d91426. The header allocation is tested and a null header is stored into the
// handle all the same before the caller bails out on it; the dummy's allocation is untested.
static FRpcEquipWireListHeader* RpcEquipHandleBuildList(FRpcEquipWireHandle* Handle) {
    FRpcEquipWireListHeader* Header =
        static_cast<FRpcEquipWireListHeader*>(::operator new(sizeof(FRpcEquipWireListHeader),
                                                             std::nothrow));
    if (Header != nullptr) {
        // +0x00 is the list's (empty) allocator object: retail copies one byte of an
        // allocator temporary that holds no value. +0x01..+0x03 are never written.
        Header->Allocator = 0;
        Header->Pad_0x01[0] = 0;
        Header->Pad_0x01[1] = 0;
        Header->Pad_0x01[2] = 0;
        FRpcEquipWireNode* Dummy =
            static_cast<FRpcEquipWireNode*>(::operator new(sizeof(FRpcEquipWireNode),
                                                           std::nothrow));
        Dummy->Next = Dummy;
        Dummy->Prev = Dummy;
        Dummy->Value = nullptr;   // never written by retail; the dummy's value is never read
        Header->Head = Dummy;
        Header->Size = 0;
    }
    Handle->List = Header;
    return Header;
}

// The common half of push_back (06d915ec), which the deep copy also inlines (06d9150d). The
// node's allocation is untested.
static void RpcEquipHandleLinkBack(FRpcEquipWireListHeader* Header, FRpcEquipWireRecord* Record) {
    FRpcEquipWireNode* Dummy = Header->Head;
    FRpcEquipWireNode* Tail = Dummy->Prev;
    FRpcEquipWireNode* Node =
        static_cast<FRpcEquipWireNode*>(::operator new(sizeof(FRpcEquipWireNode), std::nothrow));
    Node->Next = Dummy;
    // Retail 06d915ff: when the dummy's Prev is still null the new node becomes its own
    // predecessor. The dummy is always self-linked, so this never fires; reproduced anyway.
    if (Tail == nullptr) {
        Tail = Node;
    }
    Node->Prev = Tail;
    Dummy->Prev = Node;
    Node->Prev->Next = Node;
    Node->Value = Record;
    ++Header->Size;
}

void FRpcEquipWireHandle::PushBack(FRpcEquipWireRecord* Record) {
    if (List == nullptr && RpcEquipHandleBuildList(this) == nullptr) {
        return;
    }
    RpcEquipHandleLinkBack(List, Record);
}

// ===========================================================================
// FUN_06d91340 -- the handle's destructor
// ===========================================================================
void FRpcEquipWireHandle::Destroy() {
    // The handle itself is not tested.
    if (List == nullptr) {
        return;
    }
    // Phase 1 (06d91358): free the records, leaving the chain intact. The loop bound re-reads
    // the handle's dummy every round.
    for (FRpcEquipWireNode* Node = List->Head->Next; Node != List->Head;
         Node = Node->Next) {
        RpcContainerFreeRecord(Node->Value);
    }
    // Phase 2 (06d91381): the handle is re-read and re-tested, then every node is
    // unlinked and freed with the size decremented as retail does, then the dummy.
    FRpcEquipWireListHeader* Header = List;
    if (Header == nullptr) {
        return;
    }
    FRpcEquipWireNode* Dummy = Header->Head;
    FRpcEquipWireNode* Node = Dummy->Next;
    while (Node != Dummy) {
        FRpcEquipWireNode* Next = Node->Next;
        Node->Prev->Next = Node->Next;
        Node->Next->Prev = Node->Prev;
        ::operator delete(Node);
        --Header->Size;
        Node = Next;
    }
    ::operator delete(Dummy);
    Header->Head = nullptr;
    Header->Size = 0;
    ::operator delete(Header);
    // Deviation: retail leaves the caller's handle pointing at the freed header. The port
    // nulls it because RpcCreateObjectHeaderRelease runs on the receiver statics, whose handle
    // is filled again by the next packet. Not a guard: nothing is skipped.
    List = nullptr;
}

// Retail runs FUN_06d91340 on every handle object on both the normal and the unwind path.
__declspec(dllexport) FRpcEquipWireHandle::~FRpcEquipWireHandle() {
    Destroy();
}

// ===========================================================================
// FUN_06d913f0 -- deep copy, `this` = the destination handle, argument = the source.
//
// Retail bails out at once when the SOURCE has no list, lazily builds the destination list,
// then per source node allocates a fresh 0x18 record (a null one skips the node), copies the
// scalar fields -- including the byte at +0x0f -- and, when HardpointSize is non-zero, copies
// the name up to its NUL.
// ===========================================================================
void FRpcEquipWireHandle::Copy(const FRpcEquipWireHandle* Source) {
    if (Source->List == nullptr) {
        return;
    }
    if (List == nullptr && RpcEquipHandleBuildList(this) == nullptr) {
        return;
    }
    // The loop bound re-reads the source's dummy every round.
    for (const FRpcEquipWireNode* Node = Source->List->Head->Next; Node != Source->List->Head;
         Node = Node->Next) {
        const FRpcEquipWireRecord* From = Node->Value;
        FRpcEquipWireRecord* To =
            static_cast<FRpcEquipWireRecord*>(::operator new(sizeof(FRpcEquipWireRecord),
                                                             std::nothrow));
        if (To == nullptr) {
            continue;
        }
        RpcContainerInitRecord(To);
        To->HardpointSize = From->HardpointSize;
        To->ArchId = From->ArchId;
        To->Status = From->Status;
        To->Count = From->Count;
        To->Id = From->Id;
        To->bEquipped = From->bEquipped;
        To->bMission = From->bMission;
        if (To->HardpointSize != 0) {
            To->Hardpoint = RpcContainerCopyString(From->Hardpoint, To->HardpointSize);
        }
        RpcEquipHandleLinkBack(List, To);
    }
}

// ===========================================================================
// FUN_06d8fa90
// ===========================================================================
// The payload's four bytes hold a POINTER to the handle, not the handle itself: retail
// allocates the handle with operator new(4), stores its address at packet+0x20 and hands THAT
// address to FUN_06d913f0 as the destination. The receiver reads the same dword back and
// passes it as the SOURCE (06d95d20). Both indirections are reproduced.
void FRpcEquipListPacket::AssignEquipHandle(const FRpcEquipWireHandle* Source) {
    if (EquipHandle == nullptr) {
        FRpcEquipWireHandle* Handle =
            static_cast<FRpcEquipWireHandle*>(::operator new(sizeof(FRpcEquipWireHandle),
                                                             std::nothrow));
        if (Handle != nullptr) {
            Handle->List = nullptr;
        }
        EquipHandle = Handle;
    }
    if (EquipHandle != nullptr) {
        EquipHandle->Copy(Source);
    }
}

// ===========================================================================
// FUN_06d95d20 -- the inverse.
// ===========================================================================
void FRpcEquipListPacket::ExtractEquipHandle(FRpcEquipWireHandle* Dest) const {
    if (EquipHandle != nullptr) {
        Dest->Copy(EquipHandle);
    }
}

__declspec(dllexport) void RpcPacketEquipExtract(const FPacketBase* Packet, FRpcEquipWireHandle* Dest) {
    static_cast<const FRpcEquipListPacket*>(Packet)->ExtractEquipHandle(Dest);
}

// ===========================================================================
// FUN_06d8c750 -- std::vector<EquipDesc> -> handle. With bAll clear only the UNequipped items
// travel (the cargo half).
// ===========================================================================
void RpcEquipHandleFromVector(FRpcEquipWireHandle* Handle,
                              const EquipDescVector* Source,
                              bool bAll) {
    const EquipDesc* Item = Source->Begin;
    const EquipDesc* End = Source->End;

    for (; Item != End; ++Item) {
        if (!bAll && Item->bEquipped) {
            continue;
        }
        // The null test skips only the zeroing; the stores below then go through the null
        // pointer exactly as retail's do.
        FRpcEquipWireRecord* Record =
            static_cast<FRpcEquipWireRecord*>(::operator new(sizeof(FRpcEquipWireRecord),
                                                             std::nothrow));
        if (Record != nullptr) {
            RpcContainerInitRecord(Record);
        }
        Record->ArchId = Item->ArchId;
        Record->Count = Item->Count;
        Record->Status = Item->Health;
        Record->Id = Item->Id;
        Record->bEquipped = Item->bEquipped;

        // EquipDesc::is_internal() (06d8c7cd) is the ONLY gate: a non-internal hardpoint
        // travels even when it is the empty string, as size 1 and a lone NUL. The size is
        // stored before the allocation it sizes.
        if (!Item->is_internal()) {
            Record->HardpointSize =
                (unsigned short)(RpcContainerStringLength(Item->Hardpoint) + 1u);
            Record->Hardpoint = RpcContainerCopyString(Item->Hardpoint, Record->HardpointSize);
        }
        Handle->PushBack(Record);
    }
}

// ===========================================================================
// FUN_06d84d60 -- handle -> std::vector<EquipDesc>
// ===========================================================================
void RpcEquipDescVectorRelease(EquipDescVector* Vector) {
    // Retail 06d84dca: _Destroy(first, last) then operator delete(first). EquipDesc owns no
    // heap (its hardpoint is an interned StringAlloc string).
    for (EquipDesc* It = Vector->Begin; It != Vector->End; ++It) {
        It->~EquipDesc();
    }
    ::operator delete(Vector->Begin);
    Vector->Begin = nullptr;
    Vector->End = nullptr;
    Vector->Cap = nullptr;
}

__declspec(dllexport) void RpcEquipVectorFromHandle(EquipDescVector* Dest,
                              const FRpcEquipWireHandle* Source) {
    const FRpcEquipWireListHeader* Header = Source->GetList();
    if (Header == nullptr) {
        return;
    }

    // Retail reserves Size elements (moving any existing ones in). Every caller hands in a
    // fresh, empty vector, so the port just replaces the block; on an empty vector the two
    // are the same. The allocation is untested.
    const unsigned int Wanted = Header->Size;
    if (Wanted != 0) {
        RpcEquipDescVectorRelease(Dest);
        EquipDesc* Block = static_cast<EquipDesc*>(
            ::operator new(sizeof(EquipDesc) * Wanted, std::nothrow));
        Dest->Begin = Block;
        Dest->End = Block;
        Dest->Cap = Block + Wanted;
    }

    const FRpcEquipWireNode* Dummy = Header->Head;
    for (const FRpcEquipWireNode* Node = Dummy->Next; Node != Dummy; Node = Node->Next) {
        const FRpcEquipWireRecord* Record = Node->Value;
        if (Record == nullptr) {
            continue;
        }
        // Retail inserts a default EquipDesc at end and runs the setters on it in this order;
        // the reserved block never reallocates, so constructing in place is the same object.
        EquipDesc* Slot = new (Dest->End) EquipDesc();
        ++Dest->End;
        Slot->set_arch_id(Record->ArchId);
        Slot->set_count(Record->Count);
        Slot->set_status(Record->Status);
        Slot->set_id(Record->Id);
        Slot->set_equipped(Record->bEquipped);
        // Interning is not cosmetic: set_hardpoint just stores the pointer, and the RECORD's
        // copy is freed with the packet.
        if (Record->HardpointSize != 0) {
            CacheString Hp;
            Hp.Value = StringAlloc(Record->Hardpoint, false);
            Slot->set_hardpoint(Hp);
        } else {
            Slot->make_internal();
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
__declspec(dllexport) void RpcEquipListFromHandle(EquipDescList& Dest, const FRpcEquipWireHandle* Source) {
    const FRpcEquipWireListHeader* Header = Source->GetList();
    if (Header == nullptr) {
        // A null list means an empty EquipDescList, not a failure.
        return;
    }

    const FRpcEquipWireNode* Dummy = Header->Head;
    for (const FRpcEquipWireNode* Node = Dummy->Next; Node != Dummy; Node = Node->Next) {
        // The record is used with no test.
        const FRpcEquipWireRecord* Record = Node->Value;
        EquipDesc Desc;
        Desc.set_arch_id(Record->ArchId);
        Desc.set_count(Record->Count);
        Desc.set_status(Record->Status);
        Desc.set_id(Record->Id);
        Desc.set_equipped(Record->bEquipped);
        // A zero length is the internal case. Interning is not cosmetic: set_hardpoint only
        // stores the pointer, and the RECORD's copy dies with the packet.
        if (Record->HardpointSize != 0) {
            CacheString Hardpoint;
            Hardpoint.Value = StringAlloc(Record->Hardpoint, false);
            Desc.set_hardpoint(Hardpoint);
        } else {
            Desc.make_internal();
        }
        Dest.Items.push_back(Desc);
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
void RpcEquipHandleFromList(FRpcEquipWireHandle* Handle, const EquipDescList& Source) {
    for (std::list<EquipDesc>::const_iterator It = Source.Items.begin();
         It != Source.Items.end(); ++It) {
        // The null test skips only the zeroing; the stores below then go through the null
        // pointer exactly as retail's do.
        FRpcEquipWireRecord* Record =
            static_cast<FRpcEquipWireRecord*>(::operator new(sizeof(FRpcEquipWireRecord),
                                                             std::nothrow));
        if (Record != nullptr) {
            RpcContainerInitRecord(Record);
        }
        Record->ArchId = It->ArchId;
        Record->Count = It->Count;
        Record->Status = It->Health;
        Record->Id = It->Id;
        Record->bEquipped = It->bEquipped;

        // Retail 06d8d040: the ONLY gate is is_internal(), so an empty but non-internal
        // hardpoint travels as size 1 and a lone terminator. No null test on the hardpoint
        // (a non-internal one always points at an interned string). The size is written
        // BEFORE the allocation it sizes.
        if (!It->is_internal()) {
            Record->HardpointSize =
                (unsigned short)(RpcContainerStringLength(It->Hardpoint) + 1u);
            Record->Hardpoint = RpcContainerCopyString(It->Hardpoint, Record->HardpointSize);
        }
        Handle->PushBack(Record);
    }
}

// ===========================================================================
// Collision groups
// ===========================================================================

// FUN_06d8f7d0 (payload+0x00).
__declspec(dllexport) const FRpcCollisionGroupList* RpcPacketCollisionGroups(const FPacketBase* Packet) {
    return &static_cast<const FRpcCollisionGroupPacket*>(Packet)->Wire;
}

// Stand-in for the create-object record constructors' std::list ctor, which builds the dummy
// node (the packet classes build theirs in rpc_packet_registry.cpp, as 0x06d9e8b0 / 0x06da10b0
// do). The dummy's allocation is untested.
void FRpcCollisionGroupList::Init() {
    if (Head != nullptr) {
        return;   // already constructed
    }
    FRpcCollisionGroupNode* Dummy =
        static_cast<FRpcCollisionGroupNode*>(::operator new(sizeof(FRpcCollisionGroupNode),
                                                            std::nothrow));
    Dummy->Next = Dummy;
    Dummy->Prev = Dummy;
    Dummy->Id = 0;   // the dummy's value is never read
    Dummy->HealthBits = 0;
    Allocator = 0;
    Pad_0x01[0] = 0;
    Pad_0x01[1] = 0;
    Pad_0x01[2] = 0;
    Head = Dummy;
    Size = 0;
}

// FUN_06d8f710 -- list assignment, in retail's three phases, from an array of 8-byte
// values. The phases live in RpcCollisionGroupListAssignRange (rpc_containers.h).
void RpcCollisionGroupListAssign(FRpcCollisionGroupList* List,
                                 const FRpcCollisionGroupDescMirror* Items,
                                 unsigned int Count) {
    List->Init();
    RpcCollisionGroupListAssignRange(List, Items, Items + Count);
}

// ===========================================================================
// The CREATELOOT list (ch2 0x28)
// ===========================================================================

// FUN_06d931b0 (payload+0x08).
__declspec(dllexport) const FRpcLootWireList* RpcPacketLootList(const FPacketBase* Packet) {
    return &static_cast<const FPacket_FLPACKET_SERVER_CREATELOOT*>(Packet)->Wire.Items;
}

// Stand-in for the CREATELOOT packet constructor's list constructor; untested allocation.
void FPacket_FLPACKET_SERVER_CREATELOOT::InitLootList() {
    FRpcLootWireList* List = &Wire.Items;
    if (List->Head != nullptr) {
        return;   // already constructed
    }
    FRpcLootWireNode* Dummy =
        static_cast<FRpcLootWireNode*>(::operator new(sizeof(FRpcLootWireNode),
                                                      std::nothrow));
    Dummy->Next = Dummy;
    Dummy->Prev = Dummy;
    unsigned char* Value = reinterpret_cast<unsigned char*>(&Dummy->Value);
    for (unsigned int i = 0; i < (unsigned int)sizeof(FRpcLootWireRecord); ++i) {
        Value[i] = 0;   // the dummy's value is never read
    }
    List->Allocator = 0;
    List->Pad_0x01[0] = 0;
    List->Pad_0x01[1] = 0;
    List->Pad_0x01[2] = 0;
    List->Head = Dummy;
    List->Size = 0;
}

// FUN_06d93160 -- push_back: dummy at packet+0x2c, untested new(0x50), value copied with
// FUN_06d93280, size at packet+0x30.
void FPacket_FLPACKET_SERVER_CREATELOOT::PushBackLoot(const FRpcLootWireRecord& Record) {
    InitLootList();
    FRpcLootWireList* List = &Wire.Items;
    FRpcLootWireNode* Dummy = List->Head;
    FRpcLootWireNode* Tail = Dummy->Prev;
    FRpcLootWireNode* New =
        static_cast<FRpcLootWireNode*>(::operator new(sizeof(FRpcLootWireNode),
                                                      std::nothrow));
    New->Next = Dummy;
    if (Tail == nullptr) {
        // Retail 06d93175 (never fires on a self-linked dummy).
        Tail = New;
    }
    New->Prev = Tail;
    Dummy->Prev = New;
    New->Prev->Next = New;
    New->Value = Record;
    ++List->Size;
}

void FPacket_FLPACKET_SERVER_CREATELOOT::ReleaseLootList() {
    FRpcLootWireList* List = &Wire.Items;
    if (List->Head == nullptr) {
        return;   // never constructed
    }
    FRpcLootWireNode* Dummy = List->Head;
    FRpcLootWireNode* Node = Dummy->Next;
    while (Node != Dummy) {
        FRpcLootWireNode* Next = Node->Next;
        ::operator delete(Node);
        Node = Next;
    }
    ::operator delete(Dummy);
    List->Head = nullptr;
    List->Size = 0;
}

// ===========================================================================
// The reputation relation list (ch2 0x29, 0x2b)
// ===========================================================================

void RpcRelationListPushBack(FRpcRelationList* List, const FRpcRelation& Value) {
    // 06d88e81: the value lives in its own new(8) block, stored through with no test.
    FRpcRelation* Block =
        static_cast<FRpcRelation*>(::operator new(sizeof(FRpcRelation), std::nothrow));
    Block->GroupId = Value.GroupId;
    Block->FeelingBits = Value.FeelingBits;
    List->Link(Block);
}

void FRpcRelationList::Link(FRpcRelation* Block) {
    // FUN_06d8cad0. The dummy is read untested: every list this reaches was built by its
    // packet's constructor (06d9d30c for 0x29, 06d9c59f for 0x2b). The node's allocation is
    // untested as well.
    FRpcRelationNode* Dummy = Head;
    FRpcRelationNode* Tail = Dummy->Prev;
    FRpcRelationNode* New =
        static_cast<FRpcRelationNode*>(::operator new(sizeof(FRpcRelationNode),
                                                      std::nothrow));
    New->Next = Dummy;
    if (Tail == nullptr) {
        Tail = New;
    }
    New->Prev = Tail;
    Dummy->Prev = New;
    New->Prev->Next = New;
    New->Value = Block;
    ++Size;
}

// ===========================================================================
// The mission-objective record list (ch2 0x35)
// ===========================================================================

void FRpcMissionObjectiveList::PushBack(FRpcMissionObjectiveRecord* Record) {
    // FUN_06d8fc10: a null record is silently dropped and neither counter moves (retail's
    // own test).
    if (Record == nullptr) {
        return;
    }
    // The dummy is read untested: the packet constructor built it (06d9daad).
    FRpcMissionObjectiveNode* Dummy = Head;
    FRpcMissionObjectiveNode* Tail = Dummy->Prev;
    // Untested allocation.
    FRpcMissionObjectiveNode* New =
        static_cast<FRpcMissionObjectiveNode*>(
            ::operator new(sizeof(FRpcMissionObjectiveNode), std::nothrow));
    New->Next = Dummy;
    if (Tail == nullptr) {
        Tail = New;
    }
    New->Prev = Tail;
    Dummy->Prev = New;
    New->Prev->Next = New;
    New->Value = Record;
    ++Size;
}

__declspec(dllexport) const FRpcMissionObjectiveRecord* RpcMissionObjectiveListAt(
    const FRpcMissionObjectiveList* List, unsigned int Index) {
    // 06d8fc60: the dummy (packet+0x40) is read untested.
    const FRpcMissionObjectiveNode* Dummy = List->Head;
    const FRpcMissionObjectiveNode* Node = Dummy->Next;
    unsigned int At = 0;
    while (Node != Dummy) {
        if (At == Index) {
            return Node->Value;
        }
        Node = Node->Next;
        ++At;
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
static void RpcCollisionGroupDescDecode(CollisionGroupDesc& Desc, unsigned int Word0,
                                        unsigned int Word1) {
    Desc.Id = static_cast<unsigned short>(Word0 & 0xffffu);
    Desc.Pad02 = static_cast<unsigned short>(Word0 >> 16);
    std::memcpy(&Desc.Health, &Word1, sizeof(Word1));
}

// 06d8505c: std::list assignment. The receiver's static has been cleared since the previous
// packet, so in practice only the append runs.
__declspec(dllexport) void RpcCollisionGroupListFromWire(std::list<CollisionGroupDesc>& Dest,
                                   const FRpcCollisionGroupList* Source) {
    const FRpcCollisionGroupNode* Dummy = Source->Head;
    const FRpcCollisionGroupNode* Node = Dummy->Next;
    std::list<CollisionGroupDesc>::iterator It = Dest.begin();
    while (It != Dest.end() && Node != Dummy) {
        RpcCollisionGroupDescDecode(*It, Node->Id, Node->HealthBits);
        ++It;
        Node = Node->Next;
    }
    Dest.erase(It, Dest.end());
    while (Node != Dummy) {
        CollisionGroupDesc Desc;
        RpcCollisionGroupDescDecode(Desc, Node->Id, Node->HealthBits);
        Dest.push_back(Desc);
        Node = Node->Next;
    }
}

// 06d8c8e2, inlined in FUN_06d8c830: one 0x18 wire record per EquipDesc, with NO bEquipped
// filter (this is not FUN_06d8c750's cargo path). Status goes through x87; the same field map
// and is_internal() gate as RpcEquipHandleFromList.
static void RpcEquipHandleFromEquipDescVector(FRpcEquipWireHandle* Handle,
                                              const EquipDescVector& Source) {
    for (const EquipDesc* Item = Source.Begin; Item != Source.End; ++Item) {
        // The null test skips only the zeroing; the stores go through the result either way.
        FRpcEquipWireRecord* Record =
            static_cast<FRpcEquipWireRecord*>(::operator new(sizeof(FRpcEquipWireRecord),
                                                             std::nothrow));
        if (Record != nullptr) {
            RpcContainerInitRecord(Record);
        }
        Record->ArchId = Item->ArchId;
        Record->Count = Item->Count;
        Record->Status = Item->Health;
        Record->Id = Item->Id;
        Record->bEquipped = Item->bEquipped;
        // The size is stored before the allocation it sizes.
        if (!Item->is_internal()) {
            Record->HardpointSize =
                static_cast<unsigned short>(RpcContainerStringLength(Item->Hardpoint) + 1u);
            Record->Hardpoint = RpcContainerCopyString(Item->Hardpoint, Record->HardpointSize);
        }
        Handle->PushBack(Record);
    }
}

// Retail appends through COMMON.DLL::std::vector<EquipDesc>::insert(end, 1, value)
// (06d84fc8); VC6 grows that by doubling. The block comes from ::operator new because
// ~EquipDescVector (Common 0x06269110) releases it with ::operator delete.
static void RpcEquipDescVectorPushBack(EquipDescVector& Vector, const EquipDesc& Item) {
    if (Vector.End == Vector.Cap) {
        const unsigned int Count = static_cast<unsigned int>(Vector.End - Vector.Begin);
        const unsigned int NewCap = (Count == 0u) ? 1u : Count * 2u;
        // VC6 allocator<EquipDesc>::allocate: a bare operator new, no test.
        EquipDesc* Block = static_cast<EquipDesc*>(
            ::operator new(sizeof(EquipDesc) * NewCap, std::nothrow));
        for (unsigned int Index = 0; Index < Count; ++Index) {
            new (&Block[Index]) EquipDesc(Vector.Begin[Index]);
        }
        ::operator delete(Vector.Begin);
        Vector.Begin = Block;
        Vector.End = Block + Count;
        Vector.Cap = Block + NewCap;
    }
    new (Vector.End) EquipDesc(Item);
    ++Vector.End;
}

// 06d84f86, inlined in FUN_06d84ed0. Per node a default EquipDesc is APPENDED to the record's
// vector and the setters run on it in this order (note set_status last), then set_hardpoint
// (interned) or make_internal. Unlike FUN_06d84d60 there is no null-record test here.
static void RpcEquipDescVectorAppendFromHandle(EquipDescVector& Dest,
                                               const FRpcEquipWireHandle* Source) {
    const FRpcEquipWireListHeader* Header = Source->GetList();
    if (Header == nullptr) {
        return;
    }
    const FRpcEquipWireNode* Dummy = Header->Head;
    for (const FRpcEquipWireNode* Node = Dummy->Next; Node != Dummy; Node = Node->Next) {
        const FRpcEquipWireRecord* Record = Node->Value;
        EquipDesc Blank;
        RpcEquipDescVectorPushBack(Dest, Blank);
        EquipDesc& Slot = *(Dest.End - 1);
        Slot.set_arch_id(Record->ArchId);
        Slot.set_count(Record->Count);
        Slot.set_id(Record->Id);
        Slot.set_equipped(Record->bEquipped);
        Slot.set_status(Record->Status);
        if (Record->HardpointSize != 0) {
            CacheString Hardpoint;
            Hardpoint.Value = StringAlloc(Record->Hardpoint, false);
            Slot.set_hardpoint(Hardpoint);
        } else {
            Slot.make_internal();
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
// follow are the derived FRpcCreateObjectWire's members.
FRpcCreateObjectHead::FRpcCreateObjectHead() {
    ObjId = 0;
    ArchetypeNickname = 0;
    DockingBaseId = 0;
    VibeGroupId = 0;
    Ids = nullptr;                                      // +0x44
    IdCount = 0;                                        // +0x40
    CostumeRightHand = 0;                                     // +0x3c
    CostumeLeftHand = 0;                                     // +0x38
    CostumeBody = 0;                                     // +0x34
    CostumeHead = 0;                                     // +0x30
    VoiceId = 0;
    PosX = 0.0f;
    PosY = 0.0f;
    PosZ = 0.0f;
    OrientW = 1.0f;
    OrientX = 0.0f;
    OrientY = 0.0f;
    OrientZ = 0.0f;
    HitPts = 0;
    LoadoutId = 0;
    Equipment.List = nullptr;
}

// The tail of the base part of FUN_06d97b90 (== FUN_06d9e740 from 06d9e81c): the handle at
// packet+0x70 through FUN_06d91340, then the id block at +0x44 freed (no nulling). The two
// containers above it in memory were destroyed first by the derived FRpcCreateObjectWire's
// member destructors, which is also retail's EH order (FuncInfo_06db70a4).
FRpcCreateObjectHead::~FRpcCreateObjectHead() {
    // The handle goes first; its own member destructor then finds it null.
    Equipment.Destroy();
    if (Ids != nullptr) {
        ::operator delete(Ids);
    }
}

// FUN_06d8c830.
void RpcCreateObjectHeaderWrite(FRpcCreateObjectWire* Wire,
                                const CEqObjCreateInfo& Source) {
    Wire->ObjId = Source.ObjId;
    Wire->ArchetypeNickname = Source.ArchetypeNickname;
    Wire->DockingBaseId = Source.DockingBaseId;
    Wire->VibeGroupId = Source.VibeGroupId;
    Wire->CostumeHead = Source.CostumeHead;
    Wire->CostumeBody = Source.CostumeBody;
    Wire->CostumeLeftHand = Source.CostumeLeftHand;
    Wire->CostumeRightHand = Source.CostumeRightHand;

    // An untested new(count << 2), made unconditionally (a count of 0 included), then a
    // signed-guarded copy with no bound. A Costume holds at most eight accessories, so a
    // CEqObjCreateInfo built from one never carries a larger count.
    const int Count = Source.CostumeAccessoryCount;
    Wire->IdCount = Count;
    unsigned int* Block = static_cast<unsigned int*>(
        ::operator new(static_cast<unsigned int>(Count) << 2, std::nothrow));
    Wire->Ids = Block;
    const unsigned int* Accessory = &Source.CostumeAccessory[0];
    for (int i = 0; i < Count; ++i) {
        Block[i] = Accessory[i];
    }

    Wire->VoiceId = Source.VoiceId;
    Wire->PosX = Source.Position.x;
    Wire->PosY = Source.Position.y;
    Wire->PosZ = Source.Position.z;
    Wire->OrientW = Source.Orientation.w;
    Wire->OrientX = Source.Orientation.x;
    Wire->OrientY = Source.Orientation.y;
    Wire->OrientZ = Source.Orientation.z;
    Wire->HitPts = static_cast<unsigned int>(Source.HitPts);
    Wire->LoadoutId = Source.LoadoutId;

    RpcEquipHandleFromEquipDescVector(&Wire->Equipment, Source.Equipment);
    // Into the lists the packet constructor built (06d9cce2 / 06d9ccf3).
    Wire->CollisionGroups = Source.CollisionGroups;
    Wire->Damage = Source.Damage;
}

// FUN_06d84ed0.
__declspec(dllexport) void RpcCreateObjectHeaderRead(CEqObjCreateInfo& Dest,
                               const FRpcCreateObjectWire* Wire) {
    Dest.ObjId = Wire->ObjId;
    Dest.ArchetypeNickname = Wire->ArchetypeNickname;
    Dest.DockingBaseId = Wire->DockingBaseId;
    Dest.VibeGroupId = Wire->VibeGroupId;
    Dest.CostumeHead = Wire->CostumeHead;
    Dest.CostumeBody = Wire->CostumeBody;
    Dest.CostumeLeftHand = Wire->CostumeLeftHand;
    Dest.CostumeRightHand = Wire->CostumeRightHand;

    // An unsigned loop after a signed guard, so a negative count copies nothing. No bound on
    // the destination and no test on the id block: the count and the block were produced
    // together by RpcCreateObjectHeaderWrite (at most eight).
    const int Count = Wire->IdCount;
    Dest.CostumeAccessoryCount = Count;
    if (Count > 0) {
        unsigned int* Accessory = &Dest.CostumeAccessory[0];
        for (unsigned int i = 0; i < static_cast<unsigned int>(Wire->IdCount); ++i) {
            Accessory[i] = Wire->Ids[i];
        }
    }

    Dest.VoiceId = Wire->VoiceId;
    Dest.Position.x = Wire->PosX;
    Dest.Position.y = Wire->PosY;
    Dest.Position.z = Wire->PosZ;
    Dest.Orientation.w = Wire->OrientW;
    Dest.Orientation.x = Wire->OrientX;
    Dest.Orientation.y = Wire->OrientY;
    Dest.Orientation.z = Wire->OrientZ;
    Dest.HitPts = static_cast<int>(Wire->HitPts);
    Dest.LoadoutId = Wire->LoadoutId;

    RpcEquipDescVectorAppendFromHandle(Dest.Equipment, &Wire->Equipment);
    // Into the record's own list (emptied by clear() since the last packet).
    Dest.CollisionGroups = Wire->CollisionGroups;
    Dest.Damage = Wire->Damage;
}

// The receiver statics' constructor (06d83df0), per-packet clear (06d83ed0 / 06d83fa0) and
// destructor (06d843b0) are the shared type's inline members in src/include/server_createinfo.h.

// ===========================================================================
// ch2 0x03 CHARACTERINFO -- the record conversions and the wire list
//
// Sender 0x06d89890 / FUN_06d955c0, receiver IServerImpl::HandleCharacterInfo
// 0x06d84490. The layout derivation is in rpc_containers.h.
// ===========================================================================

// 06d89b30 (BlockA; BlockB is the same run at 06d89c25); 06d84782 back the other way. The
// inline block is a Costume (server_characterset.h).
static void RpcIdBlockToWire(FRpcIdArrayBlockWire** Out, const Costume& Source) {
    // new(0x18); the null test only skips the zero stores -- the pointer is stored and
    // written through either way.
    FRpcIdArrayBlockWire* Block = static_cast<FRpcIdArrayBlockWire*>(
        ::operator new(sizeof(FRpcIdArrayBlockWire), std::nothrow));
    if (Block != nullptr) {
        Block->Ids = nullptr;
        Block->Count = 0;
        Block->RightHand = 0;
        Block->LeftHand = 0;
        Block->Body = 0;
        Block->Head = 0;
    }
    *Out = Block;
    Block->Body = Source.PartIds[1];            // <- src+0x278
    Block->Head = Source.PartIds[0];            // <- src+0x274
    Block->LeftHand = Source.PartIds[2];
    Block->RightHand = Source.PartIds[3];
    Block->Count = static_cast<int>(Source.AccessoryCount);   // <- src+0x2a4
    // The count is UNSIGNED and the copy is not bounded by the eight-slot array -- it walks
    // on from src+0x284.
    if ((unsigned int)Block->Count == 0)
        return;
    Block->Ids = static_cast<unsigned int*>(
        ::operator new((unsigned int)Block->Count << 2, std::nothrow));
    const unsigned int* SourceIds = &Source.AccessoryIds[0];
    for (unsigned int i = 0; i < (unsigned int)Block->Count; ++i) {
        Block->Ids[i] = SourceIds[i];
    }
}

static void RpcIdBlockFromWire(Costume& Dest, const FRpcIdArrayBlockWire* Block) {
    // FUN_06d84bf0, the record constructor's block init: +0x00..+0x0c and the count at +0x30.
    // Deviation: retail leaves the eight ids as heap garbage; the port zeroes them.
    Dest.PartIds[0] = 0;
    Dest.PartIds[1] = 0;
    Dest.PartIds[2] = 0;
    Dest.PartIds[3] = 0;
    Dest.AccessoryCount = 0;
    for (unsigned int i = 0; i < 8u; ++i) {
        Dest.AccessoryIds[i] = 0;
    }
    if (Block == nullptr) {
        // A null block pointer skips the whole group.
        return;
    }
    Dest.PartIds[1] = Block->Body;
    Dest.PartIds[0] = Block->Head;
    Dest.PartIds[3] = Block->RightHand;
    Dest.PartIds[2] = Block->LeftHand;
    Dest.AccessoryCount = static_cast<unsigned int>(Block->Count);
    // Unsigned count, no bound against the eight slots, and the wire array is not tested --
    // the sender's loop mirrored.
    unsigned int* DestIds = &Dest.AccessoryIds[0];
    for (unsigned int i = 0; i < (unsigned int)Block->Count; ++i) {
        DestIds[i] = Block->Ids[i];
    }
}

// FUN_06d95b60 -- the wire id block's destructor. Called by the CHARACTERINFO packet
// destructor FUN_06d93350; retail also reaches it from three EH unwind funclets, which the
// port's non-throwing constructors do not need.
void FRpcIdArrayBlockWire::Destroy() {
    if (Ids != nullptr) {
        ::operator delete(Ids);
    }
}

// FUN_06d84c10 -- the scalar deleting destructor: FUN_06d95b60's body, then the block.
static void RpcIdBlockWireFree(FRpcIdArrayBlockWire* Block) {
    if (Block == nullptr) {
        return;
    }
    Block->Destroy();
    ::operator delete(Block);
}

void RpcCharacterInfoRecordToWire(FRpcCharacterInfoWireRecord* Wire,
                                  const CCharacterSet::CharacterInfo* Source) {
    // Retail's record constructor (06d89944) puts every owning field in a releasable state
    // before a single value is copied; the packet destructor can run after a half-built record.
    Wire->BlockA = nullptr;
    Wire->BlockB = nullptr;
    Wire->Equipment.List = nullptr;
    Wire->CollisionGroups.Allocator = 0;
    Wire->CollisionGroups.Pad_0x01[0] = 0;
    Wire->CollisionGroups.Pad_0x01[1] = 0;
    Wire->CollisionGroups.Pad_0x01[2] = 0;
    Wire->CollisionGroups.Head = nullptr;
    Wire->CollisionGroups.Size = 0;
    // 06d899c1: the record constructor builds the std::list at +0x268 (the dummy node).
    Wire->CollisionGroups.Init();

    Wire->Name = Source->Id;
    Wire->bIsRestart = Source->bIsRestart;
    Wire->bIsAutoSave = Source->bIsAutoSave;
    Wire->TextA = Source->Name;
    Wire->TextB = Source->Description;
    Wire->DescripStrId = Source->DescripStrId;
    Wire->TimestampLow = Source->TimestampLow;
    Wire->TimestampHigh = Source->TimestampHigh;
    Wire->ShipArchetype = Source->ShipArchetype;
    Wire->Money = static_cast<unsigned int>(Source->Money);
    // The permuted nine; the sender/receiver pairs are listed on the struct in rpc_containers.h.
    Wire->SystemId = Source->SystemId;            // <- src+0x260
    Wire->VoiceId = Source->VoiceId;             // <- src+0x26c
    Wire->Rank = Source->Rank;                // <- src+0x270
    Wire->BaseId = Source->BaseId;              // <- src+0x264
    Wire->LocationId = Source->LocationId;          // <- src+0x268
    // 06d89986: the record ctor's zero is the ONLY write retail ever makes to +0x24c. It still
    // travels -- see the note on the struct.
    Wire->Field_0x24c = 0;
    // src+0x244 is the float HullStatus; the sender moves its four bytes as a dword.
    std::memcpy(&Wire->HullStatusBits, &Source->HullStatus, sizeof(Wire->HullStatusBits));
    Wire->NumKills = static_cast<unsigned int>(Source->NumKills);             // <- src+0x238
    Wire->NumMissionFailures = static_cast<unsigned int>(Source->NumMissionFailures);   // <- src+0x240
    Wire->NumMissionSuccesses = static_cast<unsigned int>(Source->NumMissionSuccesses);  // <- src+0x23c
    // Hop one only zeroes it; the packet-bound hop FUN_06d955c0 writes the real value, folded
    // in below once the equipment list exists.
    Wire->EquipmentCount = 0;

    RpcIdBlockToWire(&Wire->BlockA, Source->ComCostume);   // <- src+0x274
    RpcIdBlockToWire(&Wire->BlockB, Source->BaseCostume);  // <- src+0x2a8

    // 06d89d28: one 0x18 wire record per EquipDesc. Unlike FUN_06d8c830 this loop has NO
    // is_internal gate -- it always copies the hardpoint.
    for (std::list<EquipDesc>::const_iterator It = Source->Equipment.Items.begin();
         It != Source->Equipment.Items.end(); ++It) {
        // The null test skips only the zero stores.
        FRpcEquipWireRecord* Record = static_cast<FRpcEquipWireRecord*>(
            ::operator new(sizeof(FRpcEquipWireRecord), std::nothrow));
        if (Record != nullptr) {
            RpcContainerInitRecord(Record);
        }
        Record->ArchId = It->ArchId;
        Record->Count = It->Count;
        Record->Status = It->Health;
        Record->Id = It->Id;
        Record->bEquipped = It->bEquipped;
        // EquipDesc+0x18 (bMission) -> record +0x0f (06d89d72); the receiver puts it straight
        // back (06d848fd). Every other user of the record leaves +0x0f at zero.
        Record->bMission = (unsigned char)(It->bMission ? 1 : 0);
        const unsigned int Length = RpcContainerStringLength(It->Hardpoint);
        Record->Hardpoint = RpcContainerCopyString(It->Hardpoint, Length + 1u);
        Record->HardpointSize = (unsigned short)(Length + 1u);
        Wire->Equipment.PushBack(Record);
    }

    // FUN_06d955c0's postscript (06d959c6), the only thing the packet-bound hop adds:
    // +0x260 = the list's size truncated to a byte, or 0. +0x260 is the count the wire codec
    // emits and the decoder loops on, so it must not be left zero.
    {
        const FRpcEquipWireListHeader* Header = Wire->Equipment.GetList();
        Wire->EquipmentCount = (Header != nullptr) ? (unsigned char)(Header->Size & 0xffu) : 0;
    }

    // 06d89dd2: list assignment of src+0x254 onto rec+0x268, each value moved as two raw
    // dwords.
    RpcCollisionGroupListAssignRange(&Wire->CollisionGroups,
                                     Source->CollisionGroups.begin(),
                                     Source->CollisionGroups.end());
}

void RpcCharacterInfoRecordFromWire(CCharacterSet::CharacterInfo* Dest,
                                    const FRpcCharacterInfoWireRecord* Wire) {
    Dest->Id = Wire->Name;
    // The receiver re-normalises both flags to 0/1 instead of copying the byte back verbatim.
    Dest->bIsRestart = (unsigned char)(Wire->bIsRestart != 0 ? 1 : 0);
    Dest->bIsAutoSave = (unsigned char)(Wire->bIsAutoSave != 0 ? 1 : 0);
    Dest->Name = Wire->TextA;
    Dest->Description = Wire->TextB;
    Dest->DescripStrId = Wire->DescripStrId;
    Dest->TimestampLow = Wire->TimestampLow;
    Dest->TimestampHigh = Wire->TimestampHigh;
    Dest->ShipArchetype = Wire->ShipArchetype;
    Dest->Money = static_cast<int>(Wire->Money);
    Dest->VoiceId = Wire->VoiceId;               // -> dst+0x26c
    Dest->Rank = Wire->Rank;                  // -> dst+0x270
    Dest->BaseId = Wire->BaseId;                // -> dst+0x264
    Dest->LocationId = Wire->LocationId;            // -> dst+0x268
    Dest->SystemId = Wire->SystemId;              // -> dst+0x260
    std::memcpy(&Dest->HullStatus, &Wire->HullStatusBits, sizeof(Dest->HullStatus));  // -> dst+0x244
    Dest->NumKills = static_cast<int>(Wire->NumKills);              // -> dst+0x238
    Dest->NumMissionFailures = static_cast<int>(Wire->NumMissionFailures);    // -> dst+0x240
    Dest->NumMissionSuccesses = static_cast<int>(Wire->NumMissionSuccesses);   // -> dst+0x23c

    RpcIdBlockFromWire(Dest->ComCostume, Wire->BlockA);   // -> dst+0x274
    RpcIdBlockFromWire(Dest->BaseCostume, Wire->BlockB);  // -> dst+0x2a8

    // 06d84839: one EquipDesc per wire record. Only the list HEADER is tested; the dummy and
    // each node's record are used as they are.
    Dest->Equipment.Items.clear();
    const FRpcEquipWireListHeader* Header = Wire->Equipment.GetList();
    if (Header != nullptr) {
        for (const FRpcEquipWireNode* Node = Header->Head->Next; Node != Header->Head;
             Node = Node->Next) {
            const FRpcEquipWireRecord* Record = Node->Value;
            EquipDesc Item;
            Item.set_arch_id(Record->ArchId);
            Item.set_count(Record->Count);
            Item.set_id(Record->Id);
            Item.set_equipped(Record->bEquipped);
            Item.set_status(Record->Status);
            Item.bMission = (Record->bMission != 0);        // a direct store at +0x18
            // Unlike the other two equipment receivers this one has NO conditional and no
            // make_internal branch -- it interns and stores whatever the record holds.
            // Interning is required: set_hardpoint only stores the pointer.
            CacheString Hardpoint;
            Hardpoint.Value = StringAlloc(Record->Hardpoint, false);
            Item.set_hardpoint(Hardpoint);
            Dest->Equipment.Items.push_back(Item);
        }
    }

    // 06d84934: list assignment from rec+0x268 onto the fresh record's empty +0x254 list,
    // which reduces to one append per node.
    Dest->CollisionGroups.clear();
    for (const FRpcCollisionGroupNode* Node = Wire->CollisionGroups.Head->Next;
         Node != Wire->CollisionGroups.Head; Node = Node->Next) {
        // The value moves as two raw dwords, pad included.
        CollisionGroupDesc Item;
        std::memcpy(&Item, &Node->Id, sizeof(Item));
        Dest->CollisionGroups.push_back(Item);
    }
}

// 06d94305 (decoder) and 06d95ad4 (FUN_06d955c0): untested new(0xc), spliced before the
// dummy. The dummy is the one the packet constructor built (06d9d52f), so it is read without a
// test, as retail reads packet+0x28.
void FRpcCharacterInfoWireList::PushBack(FRpcCharacterInfoWireRecord* Record) {
    FRpcCharacterInfoWireNode* Dummy = Head;
    FRpcCharacterInfoWireNode* Tail = Dummy->Prev;
    FRpcCharacterInfoWireNode* Node = static_cast<FRpcCharacterInfoWireNode*>(
        ::operator new(sizeof(FRpcCharacterInfoWireNode), std::nothrow));
    Node->Next = Dummy;
    if (Tail == nullptr) {
        Tail = Node;
    }
    Node->Prev = Tail;
    Dummy->Prev = Node;
    Node->Prev->Next = Node;
    Node->Value = Record;
    ++Size;
}

// FUN_06d93350, the CHARACTERINFO destructor's body, in retail's two passes. Pass 1: for every
// node whose value is non-null, the record's owned members in retail's order, then the record;
// the nodes are left alone. Pass 2: every node unlinked and freed (FUN_06d901f0), then the
// sentinel.
void FRpcCharacterInfoWireList::Release() {
    FRpcCharacterInfoWireNode* Node = Head->Next;
    while (Node != Head) {
        FRpcCharacterInfoWireRecord* Record = Node->Value;
        if (Record != nullptr) {
            // FUN_06d95b60 (the id array at +0x14) and the block, for +0x274 then +0x278.
            if (Record->BlockA != nullptr) {
                Record->BlockA->Destroy();
                ::operator delete(Record->BlockA);
            }
            if (Record->BlockB != nullptr) {
                Record->BlockB->Destroy();
                ::operator delete(Record->BlockB);
            }
            // COMMON.DLL's list<CollisionGroupDesc>::erase(begin, end), then the sentinel. No
            // test: the record's constructor always built the sentinel.
            FRpcCollisionGroupList& Groups = Record->CollisionGroups;
            FRpcCollisionGroupNode* Group = Groups.Head->Next;
            while (Group != Groups.Head) {
                FRpcCollisionGroupNode* Erased = Group;
                Group = Group->Next;
                Erased->Prev->Next = Erased->Next;
                Erased->Next->Prev = Erased->Prev;
                ::operator delete(Erased);
                --Groups.Size;
            }
            ::operator delete(Groups.Head);
            Groups.Head = nullptr;
            Groups.Size = 0;
            Record->Equipment.Destroy();
            // The two basic_string destructors (+0x214 then +0x204) run as the record's
            // member destructors, in the same order.
            delete Record;
        }
        Node = Node->Next;
    }
    FRpcCharacterInfoWireNode* Sentinel = Head;
    FRpcCharacterInfoWireNode* Erase = Sentinel->Next;
    while (Erase != Sentinel) {
        FRpcCharacterInfoWireNode* Erased = Erase;
        Erase = Erase->Next;
        Erased->Prev->Next = Erased->Next;
        Erased->Next->Prev = Erased->Prev;
        ::operator delete(Erased);
        --Size;
    }
    ::operator delete(Head);
    Head = nullptr;
    Size = 0;
}

// FUN_06d94460's id-block copy (06d94692 for +0x274, 06d94770 for +0x278). The null test only
// skips the zero stores; for an UNSIGNED non-zero count an untested new(count * 4) and a copy
// whose bound re-reads the DESTINATION's count.
static void RpcIdBlockWireCopy(FRpcIdArrayBlockWire** Out, const FRpcIdArrayBlockWire* Source) {
    if (Source == nullptr) {
        return;
    }
    FRpcIdArrayBlockWire* Block = static_cast<FRpcIdArrayBlockWire*>(
        ::operator new(sizeof(FRpcIdArrayBlockWire), std::nothrow));
    if (Block != nullptr) {
        Block->Ids = nullptr;
        Block->Count = 0;
        Block->RightHand = 0;
        Block->LeftHand = 0;
        Block->Body = 0;
        Block->Head = 0;
    }
    *Out = Block;
    Block->Body = Source->Body;
    Block->Head = Source->Head;
    Block->RightHand = Source->RightHand;
    Block->LeftHand = Source->LeftHand;
    Block->Count = Source->Count;
    if ((unsigned int)Block->Count == 0)
        return;
    Block->Ids = static_cast<unsigned int*>(
        ::operator new((unsigned int)Block->Count << 2, std::nothrow));
    for (unsigned int i = 0; i < (unsigned int)Block->Count; ++i) {
        Block->Ids[i] = Source->Ids[i];
    }
}

// IServerImpl::HandleCharacterInfo 06d849fe. Same members, same order as the packet
// destructor's pass 1, but with the id blocks going through FUN_06d84c10 (destroy + free).
void RpcCharacterInfoWireRecordFree(FRpcCharacterInfoWireRecord* Record) {
    if (Record->BlockA != nullptr) {
        RpcIdBlockWireFree(Record->BlockA);
    }
    if (Record->BlockB != nullptr) {
        RpcIdBlockWireFree(Record->BlockB);
    }
    // 06d84a30: the std::list<CollisionGroupDesc> destructor on +0x268 (the dummy was built by
    // the record constructor, so never null).
    FRpcCollisionGroupList& Groups = Record->CollisionGroups;
    FRpcCollisionGroupNode* Group = Groups.Head->Next;
    while (Group != Groups.Head) {
        FRpcCollisionGroupNode* Erased = Group;
        Group = Group->Next;
        Erased->Prev->Next = Erased->Next;
        Erased->Next->Prev = Erased->Prev;
        ::operator delete(Erased);
        --Groups.Size;
    }
    ::operator delete(Groups.Head);
    Groups.Head = nullptr;
    Groups.Size = 0;
    Record->Equipment.Destroy();
    // The two basic_string destructors (+0x214 then +0x204) run as the record's member
    // destructors, in the same order.
    delete Record;
}

// FUN_06d94460 (`this` = the packet, argument = the destination header).
void FRpcCharacterInfoWireList::Copy(const FRpcCharacterInfoWireList* Source) {
    // The source dummy is read untested; the loop bound re-reads it every round.
    for (const FRpcCharacterInfoWireNode* Node = Source->Head->Next; Node != Source->Head;
         Node = Node->Next) {
        const FRpcCharacterInfoWireRecord* From = Node->Value;
        if (From == nullptr) {
            continue;
        }
        // new(0x27c); the null test skips only the constructor -- the copy below runs on the
        // result either way, as in the sender. Retail's constructor leaves +0x230..+0x240
        // alone; every field it does not set is overwritten below.
        FRpcCharacterInfoWireRecord* To = new (std::nothrow) FRpcCharacterInfoWireRecord();
        To->CollisionGroups.Init();

        To->Name = From->Name;
        To->bIsRestart = From->bIsRestart;
        To->bIsAutoSave = From->bIsAutoSave;
        To->TextA = From->TextA;
        To->TextB = From->TextB;
        To->DescripStrId = From->DescripStrId;
        To->TimestampLow = From->TimestampLow;
        To->TimestampHigh = From->TimestampHigh;
        To->ShipArchetype = From->ShipArchetype;
        To->Money = From->Money;
        To->SystemId = From->SystemId;
        To->BaseId = From->BaseId;
        To->LocationId = From->LocationId;
        To->VoiceId = From->VoiceId;
        To->Rank = From->Rank;
        To->Field_0x24c = From->Field_0x24c;
        To->HullStatusBits = From->HullStatusBits;
        To->NumKills = From->NumKills;
        To->NumMissionFailures = From->NumMissionFailures;
        To->NumMissionSuccesses = From->NumMissionSuccesses;

        RpcIdBlockWireCopy(&To->BlockA, From->BlockA);
        RpcIdBlockWireCopy(&To->BlockB, From->BlockB);

        To->Equipment.Copy(&From->Equipment);
        // +0x260 is DERIVED from the copy, not copied (same postscript as FUN_06d955c0).
        {
            const FRpcEquipWireListHeader* Header = To->Equipment.GetList();
            To->EquipmentCount = (Header != nullptr) ? (unsigned char)(Header->Size & 0xffu) : 0;
        }

        // List assignment inlined (06d94880), each value moved as two raw dwords.
        RpcCollisionGroupListAssignRange(&To->CollisionGroups,
                                         FRpcCollisionGroupNodeIterator(From->CollisionGroups.Head->Next),
                                         FRpcCollisionGroupNodeIterator(From->CollisionGroups.Head));

        PushBack(To);
    }
}

// ===========================================================================
// The flattened FmtStr (ch1 0x1b, ch2 0x29, 0x34, 0x35, 0x45)
// ===========================================================================

unsigned int RpcFlattenedFmtStrSize(const FmtStr& Source) {
    unsigned int Total = 6;
    for (const FmtStr::Val* Node = Source.Head; Node != nullptr; Node = Node->Next) {
        Total += Node->get_flattened_size();
    }
    return Total;
}

// Every retail site (e.g. 06d88de7) stores the size and hands an untested new(size) straight
// to FmtStr::flatten.
void* RpcFlattenFmtStr(const FmtStr& Source, unsigned int& OutSize) {
    const unsigned int Size = RpcFlattenedFmtStrSize(Source);
    OutSize = Size;
    void* Block = ::operator new(Size, std::nothrow);
    Source.flatten(Block, Size);
    return Block;
}

__declspec(dllexport) void RpcUnflattenFmtStr(FmtStr& Dest, void* Buffer, unsigned int Size) {
    Dest.unflatten(Buffer, Size);
}

// The two CHARACTERINFO list destructors (FUN_06d852e0 / FUN_06d85340) are
// ~MetaList / ~OwnerList of OwnerList<CCharacterSet::CharacterInfo>
// (src/include/common_metalist.h + server_characterset.h).
