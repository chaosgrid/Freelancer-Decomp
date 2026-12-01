// The container serializer of rpclocal: the wire layouts of the std::list-shaped containers
// and the equipment records that seven packet types carry in their payload, with the helpers to
// build, copy and free them (implemented in rpc_containers.cpp).
//
// Retail: rpclocal.dll.

#pragma once

#include "rpc_transport.h"
#include "rpc_payloads.h"
// EquipDesc / EquipDescList. Retail imports EquipDesc::EquipDesc (.rdata:06db3004), the
// accessors and std::list<EquipDesc>::_Buynode (06db30ac) by name.
#include "common_goods.h"
// The CREATESHIP / CREATESOLAR source record, shared with Server.dll and freelancer.exe.
#include "server_createinfo.h"
#include "server_characterset.h"   // CCharacterSet::CharacterInfo (ch2 0x03)

#include <list>
#include <new>
#include <string>
#include <vector>

// Seven packet types (channel 2: 0x24 SETEQUIPMENT, 0x25 SETCARGO, 0x3d
// REMOTEOBJECTCARGOUPDATE, 0x48 SETCOLLISIONGROUPS; channel 3: 0x16 REQEQUIPMENT,
// 0x17 REQCARGO, 0x36 REQCOLLISIONGROUPS) carry a CONTAINER in their payload rather
// than a flat record. All seven go through the same two mechanisms below.
//
// ===========================================================================
// 1. The retail std::list layout (from FUN_06d8f710, the list assignment into the packet)
// ===========================================================================
//
//   header = { allocator (1 byte, padded to 4) @+0x00, Node* Head @+0x04,
//              size_t Size @+0x08 }  -- 0x0c bytes
//   node   = { Node* Next @+0x00, Node* Prev @+0x04, T Value @+0x08 }
//
// The allocator byte is a copy of an uninitialised temporary (FUN_06d913f0 at 0x06d9143e);
// nothing reads it back. SETCOLLISIONGROUPS / REQCOLLISIONGROUPS allocate 0x2c bytes (0x20
// base + exactly the 0x0c header), and their accessor FUN_06d8f7d0 returns packet+0x20: the
// list header IS the payload.
//
// Node sizes from the operator new() argument: 0x10 for CollisionGroupDesc (8 bytes of
// value); 0x0c for the equipment list, whose value is a POINTER -- a list OF POINTERS to
// heap records.
//
// ===========================================================================
// 2. The 0x18-byte equipment wire record
// ===========================================================================
//
// Built identically by FUN_06d8c750 (channel 2) and inlined in IServerImpl::ReqEquipment
// (0x06d8cf90) and ::ReqCargo (0x06d8d0e0): new(0x18), all fields zeroed, then from a
// Common.dll EquipDesc:
//
//   rec+0x00 <- EquipDesc+0x04      ArchId
//   rec+0x04 <- EquipDesc+0x14      Count
//   rec+0x08 <- EquipDesc+0x10      Health (a float, x87)
//   rec+0x0c <- EquipDesc+0x02      Id, 16 bits
//   rec+0x0e <- EquipDesc+0x0c      bEquipped, 8 bits
//   rec+0x0f <- EquipDesc+0x18      bMission -- only the CHARACTERINFO sender fills it;
//                                   the three above zero it and FUN_06d913f0 copies it
//   rec+0x10 <- strlen(Hardpoint)+1 as a 16-bit count, 0 when the item is internal
//   rec+0x14 <- operator new(that count) + strcpy of EquipDesc+0x08
//
// The hardpoint is copied only when EquipDesc::is_internal() says no: internal equipment
// ships WITHOUT its hardpoint name, and the receivers use that absence as the predicate for
// make_internal(). The receivers (FUN_06d87ec0/FUN_06d880a0 into an EquipDescList,
// FUN_06d84d60 into a std::vector<EquipDesc>) apply the fields back through Common.dll's
// set_arch_id, set_count, set_status, set_id, set_equipped, then set_hardpoint(StringAlloc)
// or make_internal(), which is what names the fields.
//
// Retail rpclocal.dll imports COMMON.DLL, DACOM.DLL, KERNEL32.DLL, MSVCP60.DLL and MSVCRT.DLL,
// and takes the EquipDesc accessors by name (.rdata:06db3070..06db308c, is_internal at
// 06db30d8); the port links Common.lib the same way. The module-private structs below are
// the WIRE layouts (the 0x18 record, the 0x0c/0x10/0x14 nodes, the 4-byte handle), which are
// rpclocal's own and not Common.dll types; the real Common types cross the interface.

// The equipment-list packet base (rpc_packet_classes.h), the parameter of the shared
// equipment-list codec below.
class CRPCEquipListPacket;

// ===========================================================================
// VC6 std::vector<T>::insert(_Last, 1, Value) on a retail-layout vector
//
// Inlined at 06da5945 (ch1 FIREWEAPON decode, T = unsigned short) and 06da7ced (ch1
// TRACTOROBJECTS decode, T = unsigned int), and called out of line through COMMON.DLL's copy
// (IAT .rdata:06db3114). Without room the new capacity is `Size + max(Size, 1)` (a null
// _First counts as size 0), clamped at zero, with an untested allocation.
// ===========================================================================
template <typename T>
void RPCRetailVectorAppend(FRetailVector<T>& vector, T value) {
    if ((unsigned int)(vector.Cap - vector.End) >= 1u) {
        *vector.End = value;
        ++vector.End;
        return;
    }
    const unsigned int size =
        (vector.Begin != nullptr) ? (unsigned int)(vector.End - vector.Begin) : 0u;
    unsigned int growth = 1u;
    if (vector.Begin != nullptr && size > 1u) {
        growth = size;
    }
    int newCapacity = (int)(size + growth);
    if (newCapacity < 0) {
        newCapacity = 0;
    }
    T* block = static_cast<T*>(
        ::operator new((unsigned int)newCapacity * (unsigned int)sizeof(T), std::nothrow));
    for (unsigned int i = 0; i < size; ++i) {
        block[i] = vector.Begin[i];
    }
    block[size] = value;
    ::operator delete(vector.Begin);
    vector.Cap = block + newCapacity;
    vector.End = block + size + 1u;
    vector.Begin = block;
}

// ===========================================================================
// The retail std::list, laid out by hand
// ===========================================================================

// One node of a retail list whose value is a CollisionGroupDesc. operator new(0x10).
struct RPCCollisionGroupNode {
    RPCCollisionGroupNode* next;   // +0x00
    RPCCollisionGroupNode* prev;   // +0x04
    // CollisionGroupDesc, 8 bytes: { ushort Id; ushort Pad; float Health; }. The
    // CREATESHIP/CREATESOLAR codec sends only the id's LOW BYTE and the health as a 255-scale
    // byte. The fields stay `unsigned int` because every other user moves the pair as raw
    // dwords; the codecs bit-cast. TODO: retype +0x04 to float.
    unsigned int id;        // +0x08  low byte == CollisionGroupDesc::Id
    unsigned int healthBits;        // +0x0c  float health fraction, bit pattern
};

static_assert(sizeof(RPCCollisionGroupNode) == 0x10,
              "retail CollisionGroupDesc list node is operator new(0x10)");

// The 0x0c-byte list header. For the two COLLISIONGROUPS types this struct IS the
// payload, at packet+0x20, exactly as retail keeps it.
struct CRPCCollisionGroupList {
    unsigned char m_Allocator;        // +0x00  VC6 allocator<T>: one byte, never read back
    unsigned char Pad_0x01[3];      // +0x01
    RPCCollisionGroupNode* m_Head;   // +0x04  dummy node; next == prev == itself when empty
    unsigned int m_Size;              // +0x08

    // The header-level primitive for the retail-image
    // collision lists that still exist (SETCOLLISIONGROUPS / REQCOLLISIONGROUPS payloads and
    // the CHARACTERINFO record).
    void Init();
};

static_assert(sizeof(CRPCCollisionGroupList) == 0x0c,
              "retail std::list header is 0x0c: allocator, head, size");

// The 8-byte element on its own, for callers that only want the value.
struct RPCCollisionGroupDescMirror {
    unsigned int id;
    unsigned int healthBits;
};

static_assert(sizeof(RPCCollisionGroupDescMirror) == 8,
              "CollisionGroupDesc mirror must be 8 like the real one");

// ===========================================================================
// The equipment wire record and its list
// ===========================================================================

// operator new(0x18); see the field derivation at the top of this file.
struct RPCEquipWireRecord {
    unsigned int archID;            // +0x00 -> EquipDesc::set_arch_id
    int count;                      // +0x04 -> EquipDesc::set_count
    float status;                   // +0x08 -> EquipDesc::set_status (EquipDesc::Health)
    unsigned short id;              // +0x0c -> EquipDesc::set_id
    unsigned char equipped;        // +0x0e -> EquipDesc::set_equipped
    // +0x0f: EquipDesc+0x18 (bMission), set and read back raw only by ch2 0x03 CHARACTERINFO
    // (sender 06d89d72, receiver 06d848fa); every other user zeroes or copies it.
    unsigned char mission;       // +0x0f  EquipDesc::bMission
    unsigned short hardpointSize;   // +0x10  strlen + 1, or 0 for internal equipment
    unsigned char Pad_0x12[2];      // +0x12
    char* hardpoint;                // +0x14  owned by the record
};

static_assert(sizeof(RPCEquipWireRecord) == 0x18,
              "retail equipment wire record is operator new(0x18)");

// One node of the equipment list. operator new(0x0c) -- the value is a POINTER.
struct RPCEquipWireNode {
    RPCEquipWireNode* next;        // +0x00
    RPCEquipWireNode* prev;        // +0x04
    RPCEquipWireRecord* value;     // +0x08
};

static_assert(sizeof(RPCEquipWireNode) == 0x0c,
              "retail equipment list node is operator new(0x0c)");

// The header of the equipment list. Same 0x0c shape as the collision-group one.
struct RPCEquipWireListHeader {
    unsigned char allocator;        // +0x00
    unsigned char Pad_0x01[3];      // +0x01
    RPCEquipWireNode* head;        // +0x04
    unsigned int size;              // +0x08
};

static_assert(sizeof(RPCEquipWireListHeader) == 0x0c,
              "retail std::list header is 0x0c: allocator, head, size");

// The 4-byte handle behind the equipment payload. FUN_06d8fa90 allocates it with
// operator new(4) and stores its ADDRESS at packet+0x20 -- so the payload's four bytes
// are a pointer to this struct, not the struct itself. The five senders keep an
// identical handle on their own stack while they build the list, then deep-copy it in.
// SETEQUIPMENT, SETCARGO, REQEQUIPMENT and REQCARGO all allocate 0x24 bytes, i.e. exactly
// four bytes of payload.
//
// A class with a destructor in retail: FUN_06d91340 (CRPCEquipWireHandle::Destroy) is what every
// EH unwind funclet runs on a live handle (receiver stack handles, sender handles, the
// handle inside a record at +0x264 or a create-object header at +0x70); the constructor is
// an inline null store. The explicit CRPCEquipWireHandle::Destroy calls in destructor bodies leave
// it null, so the member destructor is a no-op after them. The handles the payload slot
// points at are raw operator new(4) blocks, torn down by hand (CRPCEquipWireHandle::Destroy +
// operator delete, 06da2205).
struct CRPCEquipWireHandle {
    RPCEquipWireListHeader* m_List;  // +0x00, null until the first push_back

    CRPCEquipWireHandle() : m_List(nullptr) {}
    __declspec(dllexport) ~CRPCEquipWireHandle();         // FUN_06d91340
    CRPCEquipWireHandle(const CRPCEquipWireHandle&) = delete;
    CRPCEquipWireHandle& operator=(const CRPCEquipWireHandle&) = delete;

    // FUN_06d913e0 -- the handle's only accessor.
    RPCEquipWireListHeader* GetList() const;

    // FUN_06d91580 -- push_back(record). Creates the header and its dummy node on the
    // first call (operator new(0xc) twice), then links one operator new(0xc) node at the
    // tail and bumps size. The list takes ownership of record.
    void PushBack(RPCEquipWireRecord* record);

    // FUN_06d91340 -- the handle's destructor. For every node: free record->hardpoint,
    // then the record; then unlink and free every node, the dummy node and the header.
    // Retail leaves the handle's own pointer dangling afterwards; the port nulls it.
    void Destroy();

    // FUN_06d913f0 -- deep copy of one handle into another. Allocates a fresh 0x18 record
    // per element, including a fresh copy of the hardpoint string.
    void Copy(const CRPCEquipWireHandle* source);
};

static_assert(sizeof(CRPCEquipWireHandle) == 4,
              "retail equipment payload handle is operator new(4)");

// ===========================================================================
// The two Common.dll containers the senders and receivers speak
// ===========================================================================

// retail std::vector<EquipDesc> is Common's EquipDescVector (common_goods.h): VC6 keeps
// the allocator as a REAL member, so the three pointers start at +0x04, and the element
// stride is 0x20 (sizeof EquipDesc).

// retail EquipDescList == std::list<EquipDesc>, with the same 0x0c header and
// { Next, Prev, EquipDesc } nodes, grown through the imported
// `COMMON.DLL::std::list<struct EquipDesc,...>::_Buynode` (.rdata:0x06db30ac). The port
// uses the real EquipDescList and its own std::list rather than rebuilding the node chain
// by hand; what stays retail-exact is the WIRE format -- the handle, the 0x0c nodes and
// the 0x18 records above.

// ===========================================================================
// The ported helpers. Every one names the retail function it reproduces.
// ===========================================================================

// FUN_06d8fa90 / FUN_06d95d20, the handle's packet side, are CRPCEquipListPacket::
// AssignEquipHandle / ExtractEquipHandle (rpc_packet_classes.h).

// FUN_06d8c750 -- fills handle from a retail std::vector<EquipDesc>. all false keeps
// only the items whose EquipDesc::bEquipped is 0 (the cargo filter at 06d8c770).
void RPCEquipHandleFromVector(CRPCEquipWireHandle* handle,
                              const EquipDescVector* source,
                              bool all);

// FUN_06d84d60 -- the inverse: rebuilds a std::vector<EquipDesc> out of a handle. The
// storage behind Begin comes from one operator new; release it with
// RPCEquipDescVectorRelease.
__declspec(dllexport) void RPCEquipVectorFromHandle(EquipDescVector* dest,
                              const CRPCEquipWireHandle* source);

// retail 06d88(0)0d / 06d84dca: `std::vector<EquipDesc>::_Destroy(first, last)` then
// operator delete(first).
void RPCEquipDescVectorRelease(EquipDescVector* vector);

// FUN_06d87ec0 / FUN_06d880a0 -- rebuilds the equipment list out of a handle. Both
// retail functions are the same 153 instructions; the only difference is the IServer
// slot they finish on (+0x70 ReqEquipment vs +0x74 ReqCargo), so the rebuild is
// factored out here and the slot choice stays in the channel-3 codec.
__declspec(dllexport) void RPCEquipListFromHandle(EquipDescList& dest, const CRPCEquipWireHandle* source);

// The marshal direction of the same pair: one 0x18 wire record per element
// (IServerImpl::ReqEquipment's own loop at 0x06d8cff0).
void RPCEquipHandleFromList(CRPCEquipWireHandle* handle, const EquipDescList& source);

// ===========================================================================
// Collision groups
// ===========================================================================

// The payload's own list header, i.e. retail FUN_06d8f7d0 (packet+0x20): the m_Wire member
// of CRPCCollisionGroupPacket (rpc_packet_classes.h). Exported in this free form; packet
// must be SETCOLLISIONGROUPS or REQCOLLISIONGROUPS.
__declspec(dllexport) const CRPCCollisionGroupList* RPCPacketCollisionGroups(const CDAPacket* packet);

// The payload's list header is built by the concrete packet constructor
// (CServerSetCollisionGroupsPacket / _CLIENT_REQCOLLISIONGROUPS in
// rpc_packet_classes.h, retail 0x06d9e8b0 / 0x06da10b0).

// FUN_06d8f710 -- list assignment into the payload: RPCCollisionGroupListAssignRange
// (below, with the create-object primitives) on the packet's m_Wire.

// Walks a retail-layout node chain front to back, for RPCCollisionGroupListAssignRange
// when the SOURCE is itself a retail-layout list (the create-object record copy in
// rpc_containers.cpp).
struct CRPCCollisionGroupNodeIterator {
    const RPCCollisionGroupNode* m_Node;

    explicit CRPCCollisionGroupNodeIterator(const RPCCollisionGroupNode* inNode)
        : m_Node(inNode) {}
    const RPCCollisionGroupDescMirror& operator*() const {
        return *reinterpret_cast<const RPCCollisionGroupDescMirror*>(&m_Node->id);
    }
    CRPCCollisionGroupNodeIterator& operator++() {
        m_Node = m_Node->next;
        return *this;
    }
    bool operator!=(const CRPCCollisionGroupNodeIterator& other) const {
        return m_Node != other.m_Node;
    }
};

// ===========================================================================
// The CREATELOOT list (ch2 0x28)
//
// Header at payload+0x08 (retail accessor FUN_06d931b0), nodes
// of operator new(0x50) built by FUN_06d93160, values copied field by field by
// FUN_06d93280. Only the sender ever grows it and only the receiver ever walks it, so
// push_back plus a walk is the whole API -- retail has no assign for this one.
// ===========================================================================

// The header is CServerCreateLootPacket::m_Wire.items; the list operations are
// members of that class (rpc_packet_classes.h). Exported in this free form; packet must be
// a CREATELOOT packet.
__declspec(dllexport) const RPCLootWireList* RPCPacketLootList(const CDAPacket* packet);

// ===========================================================================
// The reputation relation list (ch2 0x29 SETREPUTATION, 0x2b SETGROUPFEELINGS)
//
// std::list<Relation*>: the node is operator new(0xc) and its value is a POINTER to a
// separately operator new(8)'d pair. Retail builds it twice per packet -- the sender
// fills a stack-local list (FUN_06d8cb20 makes the dummy, FUN_06d8cad0 push_backs) and
// then transfers it node by node into the packet (FUN_06d92760 for 0x29, FUN_06d91ca0
// for 0x2b), each transfer allocating a FRESH 8-byte value. The reverse pair
// (FUN_06d927e0 / FUN_06d91d20) does the same on the way out. Because every hop
// re-allocates the value, this port collapses the two hops into one push_back per
// element, which produces byte-identical packet contents.
//
// The list header sits INSIDE the payload (payload+0x28 for 0x29, payload+0x08 for
// 0x2b), so these take the header, not the packet.
// ===========================================================================

// Every list these reach was built by its packet's constructor (FUN_06d9d290 for 0x29,
// FUN_06d9c540 for 0x2b), so none of them builds or tests the dummy; the packet
// destructors free the lists.

// FUN_06d8cad0 / the tail of FUN_06d92760: operator new(8) for the value, operator
// new(0xc) for the node, link at the tail, ++m_Size.
void RPCRelationListPushBack(CRPCRelationList* list, const RPCRelation& value);

// ===========================================================================
// The mission-objective record list (ch2 0x35 SETMISSIONOBJECTIVES)
//
// Header at payload+0x1c. Again std::list<T*>: the node is operator new(0xc) and holds a
// pointer to an operator new(0xc) record. Retail's push_back is FUN_06d8fc10, which also
// increments payload+0x18 -- the caller here does that separately, because payload+0x18
// belongs to the payload struct and not to the list header.
//
// The accessor is FUN_06d8fc60: a LINEAR walk from the head, returning the index'th
// node's value or null when the walk reaches the dummy first. Retail really does re-walk
// the list from the start for every element; the receiver's loop is O(n^2) and this port
// keeps the same accessor so the null-on-overrun behaviour is identical.
// ===========================================================================

// The list is the one the packet constructor built (FUN_06d9da40, 06d9daad).

// FUN_06d8fc60.
__declspec(dllexport) const RPCMissionObjectiveRecord* RPCMissionObjectiveListAt(
    const CRPCMissionObjectiveList* list, unsigned int index);

// ===========================================================================
// The create-object header (ch2 0x04 CREATESHIP, 0x42 CREATESOLAR)
//
// These two types are the only users of retail's FUN_06d8c830 (marshal) and
// FUN_06d84ed0 (deliver), a 0x7c-byte prefix that both payloads start with. It is the
// largest structure on channel 2 and the only one carrying three containers at once.
//
// FUN_06d8c830(this, Source, Packet) copies, in this order (packet offsets; payload ==
// packet - 0x20):
//
//   pkt+0x20..0x2c <- src+0x04..0x10    pkt+0x40 <- src+0x44 (count N)
//   pkt+0x48 <- src+0x48                pkt+0x44 <- operator new(N << 2)
//   pkt+0x68 <- src+0x68                block[i] <- src+0x24 + 4*i
//   pkt+0x6c <- src+0x6c                pkt+0x4c..0x64 <- src+0x4c..0x64
//   pkt+0x30..0x3c <- src+0x14..0x20
//
// then the three containers:
//
//   * src+0x70 is a std::vector<EquipDesc> (allocator byte, then _First/_Last at +0x74/+0x78,
//     stride 0x20). Each element becomes one operator new(0x18) wire record (the same
//     record as the SETEQUIPMENT family above, hardpoint gated on EquipDesc::is_internal)
//     pushed onto the handle at pkt+0x70 by FUN_06d91580.
//   * src+0x80 is a std::list<CollisionGroupDesc> assigned into the one at pkt+0x74
//     (two dwords per node).
//   * src+0x8c is a std::list<DamageEntry> assigned into the one at pkt+0x80 (three
//     dwords per node). The decorated imports name both element types
//     (.rdata:06db309c / 06db3060, list<...>::erase).
//
// and finally the four-field tail:
//   pkt+0x8c (BYTE) <- src+0x98,  pkt+0x90 <- src+0x9c,
//   pkt+0x94 <- src+0xa0,         pkt+0x98 <- src+0xa4.
//
// FUN_06d84ed0(Packet, Dest) is the strict inverse, applying the equipment through the
// Common.dll setters (set_arch_id, set_count, set_id, set_equipped, set_status, then
// set_hardpoint(StringAlloc(...)) or make_internal).
//
// Not reproduced: 06d84f5e writes 1.0f to Dest+0x58 and zeroes Dest+0x5c..+0x64
// immediately before overwriting all four from the packet (an inlined constructor
// default with no observable effect).
// ===========================================================================

// The source/destination record is NOT declared here. It is Server.dll's own
// CEqObjCreateInfo / CShipCreateInfo / CSolarCreateInfo, published once in
// src/include/server_createinfo.h: the sender (Server.dll) builds one and hands its
// address to IClient::SendServerCreateSolar / SendServerCreateShip, the marshallers below read it field by field, and
// the receivers deliver their own static copy of the same type. Retail compiled that
// struct into rpclocal from the same header -- rpclocal carries its own copies of the
// constructor (06d83df0), destructor (06d843b0) and both clear()s (06d83ed0 /
// 06d83fa0), reproduced in src/include with inline members. The byte at +0xa8 belongs to
// the BASE (base ctor 06d83eb5, base clears 06d83ee5 / Server 06cf0275).

// The create-object part of both packets, packet+0x20 onwards. Retail builds it in the
// abstract base's constructor inlined into FUN_06d9cc60 (CREATESHIP) and FUN_06d9e630
// (CREATESOLAR), and tears it down in the base part of FUN_06d97b90 / FUN_06d9e740. Its
// EH map, FuncInfo_06db70a4 (handler 06db288a, pushed by both constructors), names the
// sub-objects that have destructors, in construction order:
//   state 0  CDAPacket base            -> Unwind@06db2860  FUN_06da1370
//   state 1  +0x30 (Wire+0x10..+0x27)  -> Unwind@06db2868  FUN_06d95b60, frees +0x44 (m_IDs)
//   state 2  +0x70 (Wire+0x50)         -> Unwind@06db2873  FUN_06d91340, the handle
//   state 3  +0x74 (Wire+0x54)         -> Unwind@06db287e  std::list<CollisionGroupDesc>::~list
// and the DamageList at +0x80 is the last member built (06d9ccf3 / 06d9e6c8).
//
// The port splits it the same way: CRPCCreateObjectHead is everything up to and including
// the handle, and its destructor is states 1 and 2; RPCCreateObjectWire adds the two
// Common.dll containers as REAL members, so the compiler's own unwind follows the retail
// map in the retail order. The normal destructor matches the base part of FUN_06d97b90:
// DamageList, list, handle, id block.
//
// No retail ABI: the two containers are this toolchain's std::list<CollisionGroupDesc>
// and Common.dll's DamageList (common_misc.h), both imported from Common.dll as retail
// imports them (.rdata:06db30b4, .rdata:06db310c). Their sizes follow the build, so the
// wire header is not 0x7c bytes and each payload's tail follows it at
// sizeof(RPCCreateObjectWire); the retail tail offsets are kept as RELATIVE asserts
// (rpc_wire_createobject.cpp).
struct CRPCCreateObjectHead {
    // 06d9cca2 (CREATESHIP) == 06d9e66b (CREATESOLAR).
    CRPCCreateObjectHead();
    // 06d97c94 == 06d9e81c.
    ~CRPCCreateObjectHead();
    // The id block and the handle are owned; retail never copies a packet.
    CRPCCreateObjectHead(const CRPCCreateObjectHead&) = delete;
    CRPCCreateObjectHead& operator=(const CRPCCreateObjectHead&) = delete;

    unsigned int m_ObjID;                // +0x00 <- src+0x04
    unsigned int m_ArchetypeNickname;                // +0x04 <- src+0x08
    unsigned int m_DockingBaseID;                // +0x08 <- src+0x0c
    int m_VibeGroupID;                        // +0x0c <- src+0x10
    unsigned int m_CostumeHead;                // +0x10 <- src+0x14
    unsigned int m_CostumeBody;                // +0x14 <- src+0x18
    unsigned int m_CostumeLeftHand;                // +0x18 <- src+0x1c
    unsigned int m_CostumeRightHand;                // +0x1c <- src+0x20
    int m_IDCount;                            // +0x20 <- src+0x44
    unsigned int* m_IDs;                      // +0x24    operator new(m_IDCount << 2)
    unsigned int m_VoiceID;                // +0x28 <- src+0x48
    float m_PosX;                       // +0x2c <- src+0x4c
    float m_PosY;                       // +0x30 <- src+0x50
    float m_PosZ;                       // +0x34 <- src+0x54
    // CEqObjCreateInfo::Orientation (src+0x58..+0x64), a unit float quaternion. It
    // ships as four quantized bytes in the order x,y,z,w, scaled by 127.0 and
    // sign-extended back through 1/127.
    float m_OrientW;                       // +0x38 <- src+0x58  quaternion w
    float m_OrientX;                       // +0x3c <- src+0x5c  quaternion x
    float m_OrientY;                       // +0x40 <- src+0x60  quaternion y
    float m_OrientZ;                       // +0x44 <- src+0x64  quaternion z
    // +0x48: an INTEGER hit-point count, not a float (FILD out, ftol back in). It ships
    // as one byte of percentage against Archetype::GetArchMaxHitPts(m_ArchetypeNickname).
    unsigned int m_HitPts;                // +0x48 <- src+0x68  current hit points
    unsigned int m_LoadoutID;                // +0x4c <- src+0x6c
    CRPCEquipWireHandle m_Equipment;          // +0x50    packet+0x70, FUN_06d91580's this
};

static_assert(sizeof(CRPCCreateObjectHead) == 0x54,
              "the create-object head ends at packet+0x74, where the collision list starts");

struct RPCCreateObjectWire : CRPCCreateObjectHead {
    // packet+0x74. Retail constructs and destroys this one through the Common.dll import
    // (.rdata:06db30b4) rather than inline.
    std::list<CollisionGroupDesc> collisionGroups;
    // packet+0x80, ONE Common.dll DamageList (CEqObjCreateInfo::Damage on the source side),
    // constructed through .rdata:06db310c, `??0DamageList@@QAE@XZ`.
    DamageList damage;
};

void RPCCollisionGroupListAssign(CRPCCollisionGroupList* dest,
                                 const RPCCollisionGroupDescMirror* items,
                                 unsigned int count);

// FUN_06d8f710's three phases, generic over the SOURCE: the port's callers hand either a
// std::list<CollisionGroupDesc> or an array of 8-byte mirrors. The value travels as 8 raw
// bytes in two dword moves, whatever type the iterator yields.
//
// Retail's self-assignment guard (`payload == source`) has no counterpart: the port's
// source and destination are never the same object. The destination's dummy node exists
// already (CRPCCollisionGroupList::Init, the stand-in for the packet constructor).
template<typename IteratorType>
void RPCCollisionGroupListAssignRange(CRPCCollisionGroupList* list, IteratorType first,
                                      IteratorType last) {
    static_assert(sizeof(*first) == 8, "a CollisionGroupDesc value is 8 bytes");
    RPCCollisionGroupNode* dummy = list->m_Head;

    // Phase 1: overwrite the values of the nodes already there, stopping at whichever of
    // the two lists runs out first.
    RPCCollisionGroupNode* node = dummy->next;
    while (node != dummy && first != last) {
        const unsigned int* value = reinterpret_cast<const unsigned int*>(&(*first));
        node->id = value[0];
        node->healthBits = value[1];
        node = node->next;
        ++first;
    }

    // Phase 2: erase the surplus, decrementing m_Size per node.
    while (node != dummy) {
        RPCCollisionGroupNode* next = node->next;
        node->prev->next = node->next;
        node->next->prev = node->prev;
        ::operator delete(node);
        --list->m_Size;
        node = next;
    }

    // Phase 3: append the rest. operator new(0x10) is untested.
    while (first != last) {
        RPCCollisionGroupNode* newNode =
            static_cast<RPCCollisionGroupNode*>(::operator new(sizeof(RPCCollisionGroupNode),
                                                                std::nothrow));
        RPCCollisionGroupNode* tail = dummy->prev;
        newNode->next = dummy;
        if (tail == nullptr) {
            tail = newNode;
        }
        newNode->prev = tail;
        dummy->prev = newNode;
        newNode->prev->next = newNode;
        const unsigned int* value = reinterpret_cast<const unsigned int*>(&(*first));
        newNode->id = value[0];
        newNode->healthBits = value[1];
        ++list->m_Size;
        ++first;
    }
}

// FUN_06d8c830 and FUN_06d84ed0, on the shared CEqObjCreateInfo. Both sides' containers
// are already built by their constructors -- the packet's by RPCCreateObjectWire's, the
// record's by its own -- so both directions assign into them.
void RPCCreateObjectHeaderWrite(RPCCreateObjectWire* wire,
                                const CEqObjCreateInfo& source);
__declspec(dllexport) void RPCCreateObjectHeaderRead(CEqObjCreateInfo& dest,
                               const RPCCreateObjectWire* wire);

// The one conversion left between a retail-image collision list (SETCOLLISIONGROUPS /
// REQCOLLISIONGROUPS keep the VC6 node image in their payload) and the std::list the
// callers hold: 06d8505c-style three-phase assignment, two dwords per node.
__declspec(dllexport) void RPCCollisionGroupListFromWire(std::list<CollisionGroupDesc>& dest,
                                   const CRPCCollisionGroupList* source);

// ---------------------------------------------------------------------------
// ch2 0x42 FLPACKET_SERVER_CREATESOLAR -- registry 0xb8, payload 0x98.
//
// Sender 0x06d89190 (IClient+0x0b8), receiver caseD_42 at 0x06d82c62. After the shared
// header the type carries two bytes, two flattened FmtStrs and the reputation pair. The
// whole tail is inside an "if (!SinglePlayer())" on BOTH sides (06d891fb / 06d82dab),
// so in single player the six fields stay zero and the receiver never looks at them.
//
//   pkt+0x9c (BYTE) <- src+0xad              src+0xad <- pkt+0x9c
//   pkt+0x9d (BYTE) <- src+0xa8              src+0xa8 <- pkt+0x9d
//   GetAffiliation(&pkt+0x2c, pkt+0xb0, false)
//   AttitudeTowards(&pkt+0x2c, &src+0xb0, pkt+0xb4)
//   GetName(&pkt+0x2c, nameA, nameB, &wide)  -- the wide name is DISCARDED here,
//            unlike CREATESHIP which ships it
//   then    pkt+0xa0/0xa4 = flatten(nameA), pkt+0xa8/0xac = flatten(nameB)
//
// and the receiver runs the exact inverse: unflatten into nameA and nameB, then
// EnsureExists, SetName(&pkt+0x2c, nameA, nameB, 0), SetAffiliation(&pkt+0x2c, pkt+0xb0,
// false) and SetAttitudeTowardsPlayer(*(&pkt+0x2c), pkt+0xb4).
// ---------------------------------------------------------------------------
struct PayloadServerCreateSolar {
    RPCCreateObjectWire header;    // retail +0x00 .. +0x7b; the tail follows at sizeof
    unsigned char destructible;       // +0x7c <- src+0xad
    unsigned char markedBy;       // +0x7d <- src+0xa8
    unsigned char Pad_0x7e[2];      // +0x7e
    unsigned int nameASize;         // +0x80
    void* nameABuffer;              // +0x84
    unsigned int nameBSize;         // +0x88
    void* nameBBuffer;              // +0x8c
    unsigned int affiliation;       // +0x90    Reputation::Vibe::GetAffiliation out
    float attitude;                 // +0x94    Reputation::Vibe::AttitudeTowards out
};
// Retail's payload is 0x98 (operator new(0xb8)); the port's is sizeof(RPCCreateObjectWire)
// + 0x1c, the tail offsets being asserted relative to sizeof(RPCCreateObjectWire) in rpc_wire_createobject.cpp.

// The caller-side record is CSolarCreateInfo (src/include/server_createinfo.h). The
// receiver static is .data:0x06dbb838; its one-time init (06d82c83) is that
// type's constructor, and the marshaller reads +0xad, +0xa8 and +0xb0 of it.

// ---------------------------------------------------------------------------
// ch2 0x04 FLPACKET_SERVER_CREATESHIP -- registry 0xec, payload 0xcc.
//
// Sender 0x06d89410 (IClient+0x0bc), receiver caseD_4 at 0x06d81fc5. Same shape as
// CREATESOLAR with a longer tail, and one extra branch: GetName's fourth out-parameter
// is a wide display name, and when it comes back non-empty (wcslen) the sender ships
// THAT (FUN_06d97ce0 -> pkt+0xd8 length, pkt+0xdc operator new + wcscpy) and leaves both
// flattened FmtStr slots zero. The receiver unflattens both regardless and passes the
// wide pointer as SetName's fourth argument, so an empty pair plus a name, or a name pair
// plus a null, are the two legal states.
//
// Three fields are NARROWED on the way out and zero-extended back on the way in; the high
// halves never travel:
//   pkt+0xc0 <- WORD  src+0xb0
//   pkt+0xc2 <- BYTE  src+0xb4
//   pkt+0xc4 <- WORD  src+0xd8
// ---------------------------------------------------------------------------
struct PayloadServerCreateShip {
    RPCCreateObjectWire header;    // retail +0x00 .. +0x7b; the tail follows at sizeof
    unsigned char usingTradelane;       // +0x7c <- src+0xdc
    unsigned char Pad_0x7d[3];      // +0x7d
    unsigned int velXBits;        // +0x80 <- src+0xb8
    float velY;               // +0x84 <- src+0xbc
    float velZ;               // +0x88 <- src+0xc0
    unsigned int angVelXBits;        // +0x8c <- src+0xc4
    float angVelY;               // +0x90 <- src+0xc8
    float angVelZ;               // +0x94 <- src+0xcc
    // A FLOAT: the encoder quantizes it with the 127.0 scale and the decoder sign-extends
    // the byte back through 1/127. Sender and receiver only ever move it as a dword.
    float throttle;               // +0x98 <- src+0xd0, [-1,+1], one quantized byte
    // +0x9c is the wire's own discriminator as well as a value: the encoder sets flag
    // bit 0x04 from `ownerPlayer != 0` and only then ships its LOW BYTE plus groupID --
    // and the display name instead of the two FmtStrs.
    unsigned int ownerPlayer;        // +0x9c <- src+0xac
    unsigned short groupNameID;      // +0xa0 <- LOW WORD of src+0xb0
    unsigned char reputationRank;       // +0xa2 <- LOW BYTE of src+0xb4
    unsigned char Pad_0xa3;         // +0xa3
    unsigned short groupID;      // +0xa4 <- LOW WORD of src+0xd8
    unsigned char Pad_0xa6[2];      // +0xa6
    unsigned int nameASize;         // +0xa8
    void* nameABuffer;              // +0xac
    unsigned int nameBSize;         // +0xb0
    void* nameBBuffer;              // +0xb4
    unsigned int displayNameLength; // +0xb8    wcslen, written but never read back
    wchar_t* displayName;           // +0xbc    operator new((len*2)+2) + wcscpy
    unsigned int affiliation;       // +0xc0
    float attitude;                 // +0xc4
    unsigned char markedBy;       // +0xc8 <- src+0xa8
    unsigned char Pad_0xc9[3];      // +0xc9
};
// Retail's payload is 0xcc (operator new(0xec)); the port's is sizeof(RPCCreateObjectWire)
// + 0x50, the tail offsets being asserted relative to sizeof(RPCCreateObjectWire) in rpc_wire_createobject.cpp.

// The caller-side record is CShipCreateInfo (src/include/server_createinfo.h). The
// receiver static is .data:0x06dbb940; its one-time init (06d81fe3) is that type's
// constructor. The three fields the wire narrows (+0xb0, +0xb4, +0xd8) are DWORDS in the
// record -- the receiver writes all four bytes of each.

// ===========================================================================
// ch2 0x03 FLPACKET_SERVER_CHARACTERINFO -- registry 0x30, payload 0x10
//
// Sender 0x06d89890 (IClient+0x034), receiver IServerImpl::HandleCharacterInfo 0x06d84490
// (tail-called by caseD_3), decorated
// "?HandleCharacterInfo@IServerImpl@@QAE_NPAVCDAPCharacterInfo@@PAVIClient@@I@Z" -- so the
// packet class's retail name is CDAPCharacterInfo, the only channel-2 packet class rpclocal
// names anywhere. This is the character-select list:
//
//   payload+0x00  a dword, argument struct +0x14
//   payload+0x04  std::list<Record*>, header at packet+0x24 -- FUN_06d955c0 pushes into
//                 it and FUN_06d94460 reads it back
//
// Two DIFFERENT record layouts exist:
//   * the CALLER's record is 0x2dc and holds its two id blocks INLINE at +0x274 and
//     +0x2a8, a real EquipDescList at +0x248 and a std::list<CollisionGroupDesc> at +0x254;
//   * the WIRE record is 0x27c and holds POINTERS to two operator new(0x18) id blocks at
//     +0x274/+0x278, the 4-byte equipment handle at +0x264 and the collision list at +0x268.
// Fifteen scalar fields are also PERMUTED between the two; the receiver's permutation is
// the strict inverse of the sender's. The pairs are listed on RPCCharacterInfoWireRecord.
//
// The 0x18 id-block-on-the-wire is the same compaction FUN_06d8c830 uses for the
// create-object array: four dwords, a count, and one heap block of count dwords.
//
// NOT BYTE-EXACT: the two strings at record+0x204 and +0x214 are MSVCP60 basic_string,
// 0x10 bytes each in retail; the port uses std::wstring, so neither record is 0x2dc or
// 0x27c. Both records are heap objects reached only through a pointer, and the only size
// that has to match retail is the payload's 0x10, which is asserted.
// ===========================================================================

// The id block as it travels: operator new(0x18), the five fields and the array.
struct CRPCCostumeWire {
    unsigned int m_Head;        // +0x00
    unsigned int m_Body;        // +0x04
    unsigned int m_LeftHand;        // +0x08
    unsigned int m_RightHand;        // +0x0c
    int m_Count;                      // +0x10
    unsigned int* m_IDs;              // +0x14  operator new(m_Count << 2)

    // FUN_06d95b60. Defined in rpc_containers.cpp.
    void Destroy();
};
static_assert(sizeof(CRPCCostumeWire) == 0x18,
              "the wire id block is operator new(0x18)");

// The wire record, 0x27c in retail. Field order below is retail's field order; the arrow
// names the CALLER-side offset each one comes from; the receiver (06d84630) re-inverts
// every pair.
struct RPCCharacterInfoWireRecord {
    CHARACTER_ID characterID;              // +0x000 CHARACTER_ID::operator=
    unsigned char isRestart;      // +0x200 <- src+0x200; the receiver re-normalises it
                                    //          to 0/1
    unsigned char isAutoSave;      // +0x201 <- src+0x201, same re-normalisation
    // +0x204 / +0x214: retail MSVCP60 basic_string<unsigned short> (decorated
    // `?$basic_string@GU?$char_traits@G@std@@...`), 0x10 bytes each -- VC6's wide string.
    // The codec writes the length as a CHARACTER count then length*2 bytes; the decoder
    // pads with a 16-bit fill (FUN_06d94420) and a 16-bit terminator.
    std::wstring characterName;             // +0x204
    std::wstring description;             // +0x214
    unsigned int descripStrID;       // +0x224 <- src+0x224
    unsigned int timestampLow;       // +0x228 <- src+0x228
    unsigned int timestampHigh;       // +0x22c <- src+0x22c
    unsigned int shipArchetype;       // +0x230 <- src+0x230
    unsigned int money;       // +0x234 <- src+0x234
    unsigned int systemID;       // +0x238 <- src+0x260
    unsigned int baseID;       // +0x23c <- src+0x264
    unsigned int locationID;       // +0x240 <- src+0x268
    unsigned int voiceID;       // +0x244 <- src+0x26c
    unsigned int rank;       // +0x248 <- src+0x270
    // +0x24c: a DEAD field that nevertheless TRAVELS. Both record constructors zero it,
    // the sender never fills it, the receiver never reads it, but the codec pair and the
    // packet-bound copy carry it like any other dword. Same class as
    // PayloadServerSendComm::receiverIsOwnShip.
    unsigned int Field_0x24c;       // +0x24c
    // +0x250: the encoder reads it as a float (x87) but the decoder and sender move it as
    // a raw dword, so the port keeps the bit pattern.
    unsigned int hullStatusBits;       // +0x250 <- src+0x244
    unsigned int numKills;       // +0x254 <- src+0x238
    unsigned int numMissionFailures;       // +0x258 <- src+0x240
    unsigned int numMissionSuccesses;       // +0x25c <- src+0x23c
    // +0x260: the EQUIPMENT ELEMENT COUNT, and it does travel. The first copy hop only
    // zeroes it; the packet-bound hop FUN_06d955c0 fills it with the low byte of the
    // equipment list's size (0 when the handle is still null). The decoder uses it as the
    // loop bound.
    unsigned char equipmentCount;      // +0x260
    CRPCEquipWireHandle equipment;  // +0x264 built from the caller's EquipDescList
    CRPCCollisionGroupList collisionGroups; // +0x268 <- the caller's list at src+0x254
    CRPCCostumeWire* comCostume;   // +0x274 <- the inline block at src+0x274
    CRPCCostumeWire* baseCostume;   // +0x278 <- the inline block at src+0x2a8
};

// The caller's record, 0x2dc in retail, and the 0x18 argument IClient slot 13 takes:
// CCharacterSet::CharacterInfo and CCharacterSet, declared ONCE for Server.dll, this
// module and freelancer.exe in src/include/server_characterset.h (retail's own names,
// from the OwnerList<CCharacterSet::CharacterInfo> / MetaList<> RTTI in all three).
// This module's FUN_06d852c0 / FUN_06d852e0 / FUN_06d85340 (vtables .rdata:06db3758 /
// 06db3754) are that list's MetaList(bool) / ~MetaList / ~OwnerList; the record's
// destructor pass in ~OwnerList (06d85380 .. 06d853d3) is OwnerListDeleteData's
// specialisation there. The chain is NULL-terminated (MetaList), not circular: the
// sender walks it as "p = p ? p->Next : Head" and stops on null.

// The wire list header, at packet+0x24. Same retail 0x0c shape as everywhere else, with
// a pointer value.
struct RPCCharacterInfoWireNode {
    RPCCharacterInfoWireNode* next;        // +0x00
    RPCCharacterInfoWireNode* prev;        // +0x04
    RPCCharacterInfoWireRecord* value;     // +0x08
};
struct CRPCCharacterInfoWireList {
    unsigned char m_Allocator;                // +0x00
    unsigned char Pad_0x01[3];              // +0x01
    RPCCharacterInfoWireNode* m_Head;        // +0x04
    unsigned int m_Size;                      // +0x08

    // FUN_06d955c0 -- the sender's transfer of its temporary list into the packet. Retail
    // builds the deep copy twice (once into a stack list, then again into the packet, each
    // hop allocating fresh records); every hop re-allocates, so one copy here produces
    // identical packet contents. The dummy node already stands: the packet constructor built
    // it (CDAPCharacterInfo's constructor, rpc_packet_registry.cpp).
    void PushBack(RPCCharacterInfoWireRecord* record);

    // Frees every record (its equipment handle, its collision list, its two id blocks and
    // their arrays), every node and the dummy. Retail's packet destructor does this.
    void Release();

    // FUN_06d94460 -- the RECEIVER's deep copy of the packet's list (header at packet+0x24)
    // into a list of its own: one fresh 0x27c record
    // per non-null source record, every owned member re-allocated, pushed at Dest's tail.
    // Dest's dummy must already stand.
    void Copy(const CRPCCharacterInfoWireList* source);
};
static_assert(sizeof(CRPCCharacterInfoWireList) == 0x0c, "retail std::list header is 0x0c");

struct PayloadServerCharacterInfo {
    unsigned int saveFailureCount;                // +0x00 <- argument struct +0x14
    CRPCCharacterInfoWireList records;      // +0x04 .. +0x0f
};
static_assert(sizeof(PayloadServerCharacterInfo) == 0x10, "CHARACTERINFO payload 0x10");

// The receiver's inline teardown of ONE copied record, right after it is converted
// (IServerImpl::HandleCharacterInfo 06d849fe): both id blocks, the collision
// list, the equipment handle, the two strings, the record. The node keeps its (now
// dangling) value pointer, as in retail.
void RPCCharacterInfoWireRecordFree(RPCCharacterInfoWireRecord* record);

// The two record conversions, i.e. the body of the sender's loop (06d8991a) and the
// body of the receiver's (06d84517).
void RPCCharacterInfoRecordToWire(RPCCharacterInfoWireRecord* wire,
                                  const CCharacterSet::CharacterInfo* source);
void RPCCharacterInfoRecordFromWire(CCharacterSet::CharacterInfo* dest,
                                    const RPCCharacterInfoWireRecord* wire);

// ===========================================================================
// The {dword size, that many raw bytes} pair, retail's only variable-length primitive
// outside the strings. The encode side is inlined at every call site; the decode side
// is the real function FUN_06da1620, which allocates the buffer
// with operator new BEFORE its second bounds check -- so the pointer is stored even
// when the byte run then overruns, and the packet's destructor is what frees it.
//
// Shared out of rpc_containers.cpp because ch2 0x29 SETREPUTATION calls FUN_06da1620
// twice (payload+0x00 and payload+0x08) and inlines the encode side the same way the
// create-object pair does.
// ===========================================================================
bool RPCPutSizedBlock(CRPCMarshalStream& stream, unsigned int size, const void* buffer);
bool RPCGetSizedBlock(CRPCMarshalStream& stream, unsigned int& outSize, void*& outBuffer);

// ===========================================================================
// FUN_06da2240 / FUN_06da2480 -- the equipment/cargo list on the wire, { word Count;
// Count * { dword count, float status, dword archID, word id, byte equipped, byte
// mission, word hardpointSize, hardpointSize bytes } }.
//
// Retail calls both out of line from TWO slot families, not one: 06d916f6 / 06d95c3f are
// the SETEQUIPMENT / SETCARGO / REQEQUIPMENT / REQCARGO slots, and 06d8f902 / 06d8fa17
// are the ch2 0x3d REMOTEOBJECTCARGOUPDATE slots. Those four are every call site in the
// module. The bodies live in rpc_wire_generic.cpp, where the field derivation is.
// ===========================================================================
bool RPCPutEquipList(CRPCMarshalStream& stream, CRPCEquipWireHandle* const* slot);
bool RPCGetEquipList(CRPCMarshalStream& stream, CRPCEquipWireHandle** slot);

// ===========================================================================
// The shape-only codec slots transcribed in rpc_wire_generic.cpp.
//
// These are NOT per-type codecs: retail folds the small packet classes onto twenty-four
// shared Encode/Decode bodies, and one body serves up to thirty-three vtables. The
// retail address is on each declaration; the type lists and the four pairs of
// near-identical bodies that are NOT interchangeable are documented in the .cpp.
// Between them they cover 86 of the 162 registered types.
// ===========================================================================

// 0x06da13d0 / 0x06da1470 -- no payload, header inlined, cannot fail.
unsigned int RPCEncodeWireEmptyInline(CDAPacket& packet, unsigned char** bufferHolder,
                                      unsigned int capacity, unsigned int* outLength);
unsigned int RPCDecodeWireEmptyInline(CDAPacket& packet, const unsigned char* buffer,
                                      unsigned int size, unsigned int* outLength);
// 0x06dae0d0 / 0x06dabad0 -- no payload, out-of-line header, CAN return 0x16.
unsigned int RPCEncodeWireEmpty(CDAPacket& packet, unsigned char** bufferHolder,
                                unsigned int capacity, unsigned int* outLength);
unsigned int RPCDecodeWireEmpty(CDAPacket& packet, const unsigned char* buffer,
                                unsigned int size, unsigned int* outLength);
// 0x06db0310 / 0x06db03f0 -- one dword at payload+0x00.
unsigned int RPCEncodeWireDword(CDAPacket& packet, unsigned char** bufferHolder,
                                unsigned int capacity, unsigned int* outLength);
unsigned int RPCDecodeWireDword(CDAPacket& packet, const unsigned char* buffer,
                                unsigned int size, unsigned int* outLength);
// 0x06db1cd0 -- the same four bytes moved through x87; decodes with RPCDecodeWireDword.
unsigned int RPCEncodeWireFloat(CDAPacket& packet, unsigned char** bufferHolder,
                                unsigned int capacity, unsigned int* outLength);
// 0x06da82e0 / 0x06da83c0 -- one byte at payload+0x00.
unsigned int RPCEncodeWireByte(CDAPacket& packet, unsigned char** bufferHolder,
                               unsigned int capacity, unsigned int* outLength);
unsigned int RPCDecodeWireByte(CDAPacket& packet, const unsigned char* buffer,
                               unsigned int size, unsigned int* outLength);
// 0x06da9110 / 0x06d95d40 -- two dwords.
unsigned int RPCEncodeWireDwordPair(CDAPacket& packet, unsigned char** bufferHolder,
                                    unsigned int capacity, unsigned int* outLength);
unsigned int RPCDecodeWireDwordPair(CDAPacket& packet, const unsigned char* buffer,
                                    unsigned int size, unsigned int* outLength);
// 0x06dab0e0 / 0x06daf230 -- a dword then a byte, five bytes on the wire.
unsigned int RPCEncodeWireDwordByte(CDAPacket& packet, unsigned char** bufferHolder,
                                    unsigned int capacity, unsigned int* outLength);
unsigned int RPCDecodeWireDwordByte(CDAPacket& packet, const unsigned char* buffer,
                                    unsigned int size, unsigned int* outLength);
// 0x06db0160 / 0x06da6e40 -- three dwords.
unsigned int RPCEncodeWireThreeDwords(CDAPacket& packet, unsigned char** bufferHolder,
                                      unsigned int capacity, unsigned int* outLength);
unsigned int RPCDecodeWireThreeDwords(CDAPacket& packet, const unsigned char* buffer,
                                      unsigned int size, unsigned int* outLength);
// ===========================================================================
// The plain field-list slots, transcribed in rpc_wire_fields.cpp. Seventeen more retail
// bodies covering twenty-three types; the retail Encode/Decode addresses head each one.
// Attribution is the constructor -> vtable -> slot scan described at the top of that file.
// ===========================================================================
// 0x06dae620 / 0x06da78d0 -- dword, word, dword. ch1 0x14, ch3 0x3d.
unsigned int RPCEncodeWireDwordWordDword(CDAPacket& packet, unsigned char** bufferHolder,
                                         unsigned int capacity, unsigned int* outLength);
unsigned int RPCDecodeWireDwordWordDword(CDAPacket& packet, const unsigned char* buffer,
                                         unsigned int size, unsigned int* outLength);
// 0x06daaf90 / 0x06dacea0 -- dword, dword, word. ch2 0x33, ch2 0x4a.
unsigned int RPCEncodeWireDwordDwordWord(CDAPacket& packet, unsigned char** bufferHolder,
                                         unsigned int capacity, unsigned int* outLength);
unsigned int RPCDecodeWireDwordDwordWord(CDAPacket& packet, const unsigned char* buffer,
                                         unsigned int size, unsigned int* outLength);
// 0x06db19b0 / 0x06dad690 -- dword, word, word. ch2 0x51, ch3 0x40.
unsigned int RPCEncodeWireDwordWordWord(CDAPacket& packet, unsigned char** bufferHolder,
                                        unsigned int capacity, unsigned int* outLength);
unsigned int RPCDecodeWireDwordWordWord(CDAPacket& packet, const unsigned char* buffer,
                                        unsigned int size, unsigned int* outLength);
// 0x06da8b50 / 0x06da8cd0 -- dword, dword, word, word. ch1 0x04, ch2 0x38.
unsigned int RPCEncodeWireDwordDwordWordWord(CDAPacket& packet, unsigned char** bufferHolder,
                                             unsigned int capacity, unsigned int* outLength);
unsigned int RPCDecodeWireDwordDwordWordWord(CDAPacket& packet, const unsigned char* buffer,
                                             unsigned int size, unsigned int* outLength);
// 0x06daffc0 / 0x06d9ab00 -- four flat dwords. ch3 0x12, ch3 0x37.
unsigned int RPCEncodeWireFourDwords(CDAPacket& packet, unsigned char** bufferHolder,
                                     unsigned int capacity, unsigned int* outLength);
unsigned int RPCDecodeWireFourDwords(CDAPacket& packet, const unsigned char* buffer,
                                     unsigned int size, unsigned int* outLength);
// 0x06db1b60 / 0x06da6a50 -- dword, byte, byte. ch1 0x0e, ch3 0x44.
unsigned int RPCEncodeWireDwordTwoBytes(CDAPacket& packet, unsigned char** bufferHolder,
                                        unsigned int capacity, unsigned int* outLength);
unsigned int RPCDecodeWireDwordTwoBytes(CDAPacket& packet, const unsigned char* buffer,
                                        unsigned int size, unsigned int* outLength);

// --- rpc_wire_varlen.cpp: the two codec pairs whose length is read out of the packet ---
// 0x06daf830 / 0x06daf970 -- { word length; char Text[length] }, the strlen of the
// CHARACTER_ID at payload+0x00, shared outright by ch3 0x06 SELECTCHARACTER and ch3 0x3a
// DESTROYCHAR (.rdata:06db5c88/06db5c98 and 06db5c8c/06db5c9c): CRPCCharacterIDPacket's
// Encode / Decode. 0x06dacca0 / 0x06dacd70, bodies FUN_06d8f530 / FUN_06d8f5e0 -- { word
// count; { word id; float health; } * count } over the payload's own
// CRPCCollisionGroupList, shared outright by ch2 0x48 SETCOLLISIONGROUPS and ch3 0x36
// REQCOLLISIONGROUPS (.rdata:06db52b0/06db5df8 and 06db52b4/06db5dfc):
// CRPCCollisionGroupPacket's Encode / Decode (rpc_packet_classes.h).

// 0x06db14f0 / 0x06dad820 -- a dword then one twelve-byte run (FUN_06d8f510).
unsigned int RPCEncodeWireDwordBlock12(CDAPacket& packet, unsigned char** bufferHolder,
                                       unsigned int capacity, unsigned int* outLength);
unsigned int RPCDecodeWireDwordBlock12(CDAPacket& packet, const unsigned char* buffer,
                                       unsigned int size, unsigned int* outLength);
// 0x06d97570 / 0x06d978f0 -- {count, bytes}, payload {Size, Buffer}.
unsigned int RPCEncodeWireBlobSizeFirst(CDAPacket& packet, unsigned char** bufferHolder,
                                        unsigned int capacity, unsigned int* outLength);
unsigned int RPCDecodeWireBlobSizeFirst(CDAPacket& packet, const unsigned char* buffer,
                                        unsigned int size, unsigned int* outLength);
// 0x06da6190 -- {count, bytes}, payload {Buffer, Size}. Four different decoders pair
// with this one encoder; the differences between them are real, see the .cpp.
unsigned int RPCEncodeWireBlobBufferFirst(CDAPacket& packet, unsigned char** bufferHolder,
                                          unsigned int capacity, unsigned int* outLength);
// 0x06da62d0 -- the 0x0c channel-1 buffer family: reuses a buffer already in the payload.
unsigned int RPCDecodeWireOwnedBuffer(CDAPacket& packet, const unsigned char* buffer,
                                      unsigned int size, unsigned int* outLength);

// ===========================================================================
// The hardpoint-name dictionary (FUN_06da2820 / FUN_06da2980 / FUN_06da2a80)
//
// A fixed 42-entry table in rpclocal's own .data (06dbb770..06dbb814), used by the
// CREATESHIP / CREATESOLAR equipment codec to ship a common hardpoint name as one byte.
// Codes run 1..42; 0 means "not in the table", and both directions fall back to the
// literal string for it. The derivation and the whole table are in rpc_wire_createobject.cpp.
// RPCBuildHardpointDictionary (FUN_06da2820, declared in rpc_transport.h) builds it from
// the packet factory's construction (retail 06d95f07); both lookups read what it built.
// ===========================================================================
unsigned int RPCHardpointNameToCode(const char* name);
const char* RPCHardpointCodeToName(unsigned int code);

// ===========================================================================
// ch2 0x04 CREATESHIP / 0x42 CREATESOLAR -- the shared 0x7c-byte header codec
//
// FUN_06da3720 (encode) and FUN_06da4020 (decode). NOT whole-packet codecs: the
// concrete type's Encode/Decode slot sets the marshalling cursor up, deals with the
// routing header, calls one of these for the shared header, and then writes its own
// tail. Both stop at wire+0x6c -- the four-field wire tail belongs to the slot.
//
// Retail passes three stack dwords on top of the `this` in ECX and reads none of them:
// the state is entirely the packet's own four marshalling dwords, which is what the
// CRPCMarshalStream view is. Return value is 0, or the direction's sticky error --
// CRPCMarshalStream::ENCODE_OVERFLOW / ::DECODE_OVERRUN.
// ===========================================================================
unsigned int RPCEncodeCreateObjectHeader(CRPCMarshalStream& stream,
                                         const RPCCreateObjectWire* wire);
unsigned int RPCDecodeCreateObjectHeader(CRPCMarshalStream& stream,
                                         RPCCreateObjectWire* wire);

// The type's constructor FUN_06da0e20 is CClientDebugCreateShipPacket's, with
// its identity quaternion, in rpc_packet_registry.cpp.

// FUN_06d9bad0's one non-zero default, equipArchID = 0xffffffff, is stored by
// CCommonPlayerTradePacket's constructor in rpc_packet_registry.cpp.

// ===========================================================================
// The flattened FmtStr (ch1 0x1b, ch2 0x29, 0x34, 0x35, 0x45)
//
// Retail rpclocal imports COMMON.DLL::FmtStr::flatten, ::unflatten and
// ::Val::get_flattened_size (IAT .rdata:06db30dc / 06db3008 / 06db30e0). The senders
// that inline the size walk compute exactly what get_flattened_size computes (five
// copies, listed in rpc_payloads.h).
// ===========================================================================

// Base 6 (the mad-lib id dword plus the ushort node count) plus one term per top node.
unsigned int RPCFlattenedFmtStrSize(const FmtStr& source);

// Stores the size, allocates it and calls FmtStr::flatten. The packet owns the returned
// block; its class destructor frees it, as the retail per-type packet destructor does.
// Returns null (and outSize 0) on failure.
void* RPCFlattenFmtStr(const FmtStr& source, unsigned int& outSize);

// FmtStr::unflatten(buffer, size). A null buffer is fine: unflatten clears the object and
// returns 0.
__declspec(dllexport) void RPCUnflattenFmtStr(FmtStr& dest, void* buffer, unsigned int size);

// The two CHARACTERINFO list destructors (FUN_06d852e0 / FUN_06d85340) are ~MetaList /
// ~OwnerList of OwnerList<CCharacterSet::CharacterInfo> -- the template in
// src/include/common_metalist.h, instantiated by src/include/server_characterset.h.
