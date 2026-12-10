// The container serializer of rpclocal: the wire layouts of the std::list-shaped containers
// and the equipment records that seven packet types carry in their payload, with the helpers to
// build, copy and free them (implemented in Containers.cpp).
//
// Retail: rpclocal.dll.

#pragma once

#include "Transport.h"
#include "Payloads.h"
// The CREATESHIP / CREATESOLAR source record, shared with Server.dll and freelancer.exe.
#include "Server/CreateInfo.h"
#include "Server/CharacterSet.h"
#include "RPC/EquipWireRecord.h"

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
// 1. The retail std::list layout
// ===========================================================================
//
//   header = { allocator (1 byte, padded to 4), Node* Head, size_t Size }
//   node   = { Node* Next, Node* Prev, T Value }
//
// The allocator byte is a copy of an uninitialised temporary; nothing reads it back.
// SETCOLLISIONGROUPS / REQCOLLISIONGROUPS carry exactly one header as their payload: the
// list header IS the payload.
//
// The collision-group node holds its 8-byte CollisionGroupDesc value; the equipment list's
// value is a POINTER -- a list OF POINTERS to heap records.
//
// ===========================================================================
// 2. The equipment wire record
// ===========================================================================
//
// Built identically by RPCEquipHandleFromVector (channel 2) and inlined in
// IServerImpl::ReqEquipment and ::ReqCargo: a new record, all fields zeroed, then from a
// Common.dll EquipDesc:
//
//   ArchID        <- EquipDesc::ArchID
//   Count         <- EquipDesc::Count
//   Health        <- EquipDesc::Health (a float, x87)
//   ID            <- EquipDesc::ID, 16 bits
//   Equipped      <- EquipDesc::Equipped, 8 bits
//   Mission       <- EquipDesc::Mission -- only the CHARACTERINFO sender fills it;
//                    the three above zero it and RPCEquipWireHandle::Copy copies it
//   HardpointSize <- strlen(Hardpoint)+1 as a 16-bit count, 0 when the item is internal
//   Hardpoint     <- operator new(that count) + strcpy of EquipDesc::Hardpoint
//
// The hardpoint is copied only when EquipDesc::IsInternal() says no: internal equipment
// ships WITHOUT its hardpoint name, and the receivers use that absence as the predicate for
// MakeInternal(). The receivers (RPCEquipListFromHandle into an EquipDescList,
// RPCEquipVectorFromHandle into a std::vector<EquipDesc>) apply the fields back through
// Common.dll's SetArchID, SetCount, SetStatus, SetID, SetEquipped, then
// SetHardpoint(StringAlloc) or MakeInternal(), which is what names the fields.
//
// Retail rpclocal.dll imports COMMON.DLL, DACOM.DLL, KERNEL32.DLL, MSVCP60.DLL and MSVCRT.DLL,
// and takes the EquipDesc accessors by name; the port links Common.lib the same way. The
// module-private structs below are the WIRE layouts (the list nodes, the 4-byte handle), which
// are rpclocal's own and not Common.dll types; the real Common types cross the interface. The
// record is RPCEquipWireRecord (RPC/EquipWireRecord.h), shared with RemoteCommon.

// The equipment-list packet base (PacketClasses.h), the parameter of the shared
// equipment-list codec below.
class CRPCEquipListPacket;

// ===========================================================================
// The retail std::list, laid out by hand
// ===========================================================================

// The 8-byte element on its own: a CollisionGroupDesc, { ushort ID; ushort Pad02; float Health; }.
// The CREATESHIP/CREATESOLAR codec sends only the id's LOW BYTE and the health as a 255-scale
// byte. The fields stay `unsigned int` because every other user moves the pair as raw
// dwords; the codecs bit-cast.
struct RPCCollisionGroupDescMirror {
    unsigned int ID;                // +0x00  low byte == CollisionGroupDesc::ID
    unsigned int HealthBits;        // +0x04  float health fraction, bit pattern
};

static_assert(sizeof(RPCCollisionGroupDescMirror) == 8,
              "CollisionGroupDesc mirror must be 8 like the real one");

// One node of a retail list whose value is a CollisionGroupDesc.
struct RPCCollisionGroupNode {
    RPCCollisionGroupNode* Next;
    RPCCollisionGroupNode* Prev;
    RPCCollisionGroupDescMirror Value;
};

// The list header. For the two COLLISIONGROUPS types this struct IS the payload, exactly
// as retail keeps it.
struct RPCCollisionGroupList {
    unsigned char Allocator;        // VC6 allocator<T>: one byte, never read back
    RPCCollisionGroupNode* Head;   // dummy node; next == prev == itself when empty
    unsigned int Size;

    // The header-level primitive for the retail-image
    // collision lists that still exist (SETCOLLISIONGROUPS / REQCOLLISIONGROUPS payloads and
    // the CHARACTERINFO record).
    void Init();

    // The retail std::list::operator= in its three phases, generic over the SOURCE (below).
    template<typename IteratorType>
    void AssignRange(IteratorType first, IteratorType last);

    // Init, then AssignRange over count 8-byte values; with count 0 every node is erased.
    void Assign(const RPCCollisionGroupDescMirror* items, unsigned int count);
};

// ===========================================================================
// The equipment wire list: nodes of RPCEquipWireRecord pointers, and its handle
// ===========================================================================

// One node of the equipment list. The value is a POINTER.
struct RPCEquipWireNode {
    RPCEquipWireNode* Next;
    RPCEquipWireNode* Prev;
    RPCEquipWireRecord* Value;
};

// The header of the equipment list. Same shape as the collision-group one.
struct RPCEquipWireListHeader {
    unsigned char Allocator;
    RPCEquipWireNode* Head;
    unsigned int Size;
};

// The 4-byte handle behind the equipment payload. CRPCEquipListPacket::AssignEquipHandle
// allocates it with operator new(4) and stores its ADDRESS in the payload -- so the payload's
// four bytes are a pointer to this struct, not the struct itself. The five senders keep an
// identical handle on their own stack while they build the list, then deep-copy it in.
// SETEQUIPMENT, SETCARGO, REQEQUIPMENT and REQCARGO carry exactly these four bytes of
// payload.
//
// A class with a destructor in retail: Destroy is what every unwind path runs on a live
// handle (receiver stack handles, sender handles, the handle inside a CHARACTERINFO wire
// record or a create-object header); the constructor is an inline null store. The explicit
// Destroy calls in destructor bodies leave it null, so the member destructor is a no-op after
// them. The handles the payload slot points at are raw operator new(4) blocks, torn down by
// hand (Destroy + operator delete).
struct RPCEquipWireHandle {
private:
    RPCEquipWireListHeader* m_List;  // null until the first push_back

public:
    RPCEquipWireHandle() : m_List(nullptr) {}
    __declspec(dllexport) ~RPCEquipWireHandle();
    RPCEquipWireHandle(const RPCEquipWireHandle&) = delete;
    RPCEquipWireHandle& operator=(const RPCEquipWireHandle&) = delete;

    // The handle's only accessor.
    RPCEquipWireListHeader* GetList() const;

    // The constructor's null store on raw memory; nothing is freed.
    void ClearList() { m_List = nullptr; }

    // push_back(record). Creates the header and its dummy node on the first call, then links
    // one new node at the tail and bumps size. The list takes ownership of record.
    void PushBack(RPCEquipWireRecord* record);

    // The handle's destructor. For every node: free record->Hardpoint,
    // then the record; then unlink and free every node, the dummy node and the header.
    // Retail leaves the handle's own pointer dangling afterwards; the port nulls it.
    void Destroy();

    // Deep copy of one handle into another. Allocates a fresh record per element, including
    // a fresh copy of the hardpoint string.
    void Copy(const RPCEquipWireHandle* source);

private:
    // Builds the list (header and self-linked dummy) and stores it in m_List; retail inlines
    // it in PushBack and Copy.
    RPCEquipWireListHeader* BuildList();
};

// ===========================================================================
// The two Common.dll containers the senders and receivers speak
// ===========================================================================

// retail std::vector<EquipDesc> is Common's EquipDescVector (EquipDesc.h): VC6 keeps
// the allocator as a REAL member ahead of the three pointers.

// retail EquipDescList == std::list<EquipDesc>, with the same header and
// { Next, Prev, EquipDesc } nodes, grown through the imported
// `COMMON.DLL::std::list<struct EquipDesc,...>::_Buynode`. The port uses the real
// EquipDescList and its own std::list rather than rebuilding the node chain by hand; what
// stays retail-exact is the WIRE format -- the handle, the nodes and the records above.

// ===========================================================================
// The ported helpers
// ===========================================================================

// The handle's packet side is CRPCEquipListPacket::AssignEquipHandle / ExtractEquipHandle
// (PacketClasses.h).

// Fills handle from a retail std::vector<EquipDesc>. all false keeps only the items whose
// EquipDesc::Equipped is 0 (the cargo filter).
void RPCEquipHandleFromVector(RPCEquipWireHandle* handle,
                              const EquipDescVector* source,
                              bool all);

// The inverse: rebuilds a std::vector<EquipDesc> out of a handle. The
// storage behind Begin comes from one operator new; release it with
// RPCEquipDescVectorRelease.
__declspec(dllexport) void RPCEquipVectorFromHandle(EquipDescVector* dest,
                              const RPCEquipWireHandle* source);

// `std::vector<EquipDesc>::_Destroy(first, last)` then operator delete(first), as retail
// inlines it.
void RPCEquipDescVectorRelease(EquipDescVector* vector);

// Rebuilds the equipment list out of a handle. Retail has two identical copies of this
// function; the only difference is the IServer method they finish on (ReqEquipment vs
// ReqCargo), so the rebuild is factored out here and the method choice stays in the
// channel-3 codec.
__declspec(dllexport) void RPCEquipListFromHandle(EquipDescList& dest, const RPCEquipWireHandle* source);

// The marshal direction of the same pair: one wire record per element
// (IServerImpl::ReqEquipment's own loop).
void RPCEquipHandleFromList(RPCEquipWireHandle* handle, const EquipDescList& source);

// ===========================================================================
// Collision groups
// ===========================================================================

// The payload's own list header: the wire member of CRPCCollisionGroupPacket (PacketClasses.h). Exported in this free form; packet
// must be SETCOLLISIONGROUPS or REQCOLLISIONGROUPS.
__declspec(dllexport) const RPCCollisionGroupList* RPCPacketCollisionGroups(const CDAPacket* packet);

// The payload's list header is built by the concrete packet constructor
// (CServerSetCollisionGroupsPacket / _CLIENT_REQCOLLISIONGROUPS in
// PacketClasses.h).

// The list assignment into the payload is CRPCCollisionGroupPacket::AssignGroups
// (RPCCollisionGroupList::AssignRange on the packet's wire).

// Walks a retail-layout node chain front to back, for RPCCollisionGroupList::AssignRange
// when the SOURCE is itself a retail-layout list (the create-object record copy in
// Containers.cpp).
struct RPCCollisionGroupNodeIterator {
    const RPCCollisionGroupNode* Node;

    explicit RPCCollisionGroupNodeIterator(const RPCCollisionGroupNode* inNode)
        : Node(inNode) {}
    const RPCCollisionGroupDescMirror& operator*() const {
        return Node->Value;
    }
    RPCCollisionGroupNodeIterator& operator++() {
        Node = Node->Next;
        return *this;
    }
    bool operator!=(const RPCCollisionGroupNodeIterator& other) const {
        return Node != other.Node;
    }
};

// ===========================================================================
// The CREATELOOT list (ch2 0x28)
//
// The header sits in the payload (accessor RPCPacketLootList); the nodes are built by
// CServerCreateLootPacket::PushBackLoot, which copies the values field by field. Only the sender ever grows it and only the receiver ever walks it, so
// push_back plus a walk is the whole API -- retail has no assign for this one.
// ===========================================================================

// The header is CServerCreateLootPacket::Wire.Items; the list operations are
// members of that class (PacketClasses.h). Exported in this free form; packet must be
// a CREATELOOT packet.
__declspec(dllexport) const RPCLootWireList* RPCPacketLootList(const CDAPacket* packet);

// ===========================================================================
// The reputation relation list (ch2 0x29 SETREPUTATION, 0x2b SETGROUPFEELINGS)
//
// std::list<RPCRelation*>: each node's value is a POINTER to a separately allocated
// pair. Retail builds it twice per packet -- the sender fills a stack-local list and then
// transfers it node by node into the packet, each transfer allocating a FRESH value. The
// reverse transfer does the same on the way out. Because every hop re-allocates the value,
// this port collapses the two hops into one push_back per element, which produces
// byte-identical packet contents.
//
// The list header sits INSIDE the payload, so these take the header, not the packet.
// ===========================================================================

// Every list these reach was built by its packet's constructor, so none of them builds or
// tests the dummy; the packet destructors free the lists.

// One new block for the value, one for the node, link at the tail, ++size.
void RPCRelationListPushBack(RPCRelationList* list, const RPCRelation& value);

// ===========================================================================
// The mission-objective record list (ch2 0x35 SETMISSIONOBJECTIVES)
//
// The header sits in the payload. Again std::list<T*>: the node holds a pointer to a
// separately allocated record. Retail's push_back also increments the payload's record
// count -- the caller here does that separately, because that count belongs to the payload
// struct and not to the list header.
//
// The accessor is a LINEAR walk from the head, returning the index'th
// node's value or null when the walk reaches the dummy first. Retail really does re-walk
// the list from the start for every element; the receiver's loop is O(n^2) and this port
// keeps the same accessor so the null-on-overrun behaviour is identical.
// ===========================================================================

// The list is the one the packet constructor built.

__declspec(dllexport) const RPCMissionObjectiveRecord* RPCMissionObjectiveListAt(
    const RPCMissionObjectiveList* list, unsigned int index);

// ===========================================================================
// The create-object header (ch2 0x04 CREATESHIP, 0x42 CREATESOLAR)
//
// These two types are the only users of RPCCreateObjectHeaderWrite (marshal) and
// RPCCreateObjectHeaderRead (deliver), a prefix that both payloads start with. It is the
// largest structure on channel 2 and the only one carrying three containers at once.
//
// RPCCreateObjectHeaderWrite copies the scalar fields of the CEqObjCreateInfo (the costume
// accessories as a count plus a fresh block of count dwords), then the three containers:
//
//   * Equipment is a std::vector<EquipDesc>. Each element becomes one wire record (the same
//     record as the SETEQUIPMENT family above, hardpoint gated on EquipDesc::IsInternal)
//     pushed onto the handle by RPCEquipWireHandle::PushBack.
//   * CollisionGroups is a std::list<CollisionGroupDesc>, assigned into the packet's
//     (two dwords per node).
//   * Damage is a list of DamageEntry, assigned into the packet's (three dwords per
//     node), followed by a four-field tail. The imports name both element types.
//
// RPCCreateObjectHeaderRead is the strict inverse, applying the equipment through the
// Common.dll setters (SetArchID, SetCount, SetID, SetEquipped, SetStatus, then
// SetHardpoint(StringAlloc(...)) or MakeInternal).
//
// Not reproduced: retail writes the identity quaternion to the destination's orientation
// immediately before overwriting all four values from the packet (an inlined constructor
// default with no observable effect).
// ===========================================================================

// The source/destination record is NOT declared here. It is Server.dll's own
// CEqObjCreateInfo / CShipCreateInfo / CSolarCreateInfo, published once in
// src/include/Server/CreateInfo.h: the sender (Server.dll) builds one and hands its
// address to IClient::SendServerCreateSolar / SendServerCreateShip, the marshallers below read it field by field, and
// the receivers deliver their own static copy of the same type. Retail compiled that
// struct into rpclocal from the same header -- rpclocal carries its own copies of the
// constructor, destructor and both clear()s, reproduced in src/include with inline members.
// MarkedBy belongs to the BASE (the base constructor and the base clears set it).

// The create-object part of both packets, the start of the payload. Retail builds it in the
// abstract base's constructor inlined into the CREATESHIP and CREATESOLAR constructors, and
// tears it down in the base part of their destructors. Its unwind map names the sub-objects
// that have destructors, in construction order: the CDAPacket base, the costume id block,
// the equipment handle and the std::list<CollisionGroupDesc>; the DamageList is the last
// member built.
//
// The port splits it the same way: RPCCreateObjectHead is everything up to and including
// the handle, and its destructor frees the id block and the handle; RPCCreateObjectWire adds
// the two Common.dll containers as REAL members, so the compiler's own unwind follows the
// retail map in the retail order. The normal destructor matches the base part of the retail
// destructor: DamageList, list, handle, id block.
//
// No retail ABI: the two containers are this toolchain's std::list<CollisionGroupDesc>
// and Common.dll's DamageList (DamageList.h), both imported from Common.dll as retail
// imports them. Their sizes follow the build, so the wire header does not have the retail
// size and each payload's tail follows it at sizeof(RPCCreateObjectWire); the retail tail
// offsets are kept as RELATIVE asserts (WireCreateObject.cpp).
struct RPCCreateObjectHead {
    RPCCreateObjectHead();
    ~RPCCreateObjectHead();
    // The id block and the handle are owned; retail never copies a packet.
    RPCCreateObjectHead(const RPCCreateObjectHead&) = delete;
    RPCCreateObjectHead& operator=(const RPCCreateObjectHead&) = delete;

    unsigned int ObjID;
    unsigned int ArchetypeNickname;
    unsigned int DockingBaseID;
    int VibeGroupID;
    unsigned int CostumeHead;
    unsigned int CostumeBody;
    unsigned int CostumeLeftHand;
    unsigned int CostumeRightHand;
    int IDCount;                            // <- CostumeAccessoryCount
    unsigned int* IDs;                      // operator new(IDCount << 2)
    unsigned int VoiceID;
    float PosX;
    float PosY;
    float PosZ;
    // CEqObjCreateInfo::Orientation, a unit float quaternion. It ships as four quantized
    // bytes in the order x,y,z,w, scaled by 127.0 and sign-extended back through 1/127.
    float OrientW;                       // quaternion w
    float OrientX;                       // quaternion x
    float OrientY;                       // quaternion y
    float OrientZ;                       // quaternion z
    // An INTEGER hit-point count (FILD out, ftol back in). It ships as one byte of
    // percentage against Archetype::GetArchMaxHitPts(ArchetypeNickname).
    unsigned int HitPts;                // current hit points
    unsigned int LoadoutID;
    RPCEquipWireHandle Equipment;
};

struct RPCCreateObjectWire : RPCCreateObjectHead {
    // Retail constructs and destroys this one through the Common.dll import rather than
    // inline.
    std::list<CollisionGroupDesc> CollisionGroups;
    // ONE Common.dll DamageList (CEqObjCreateInfo::Damage on the source side), constructed
    // through the Common.dll import.
    DamageList Damage;
};

// std::list::operator= in retail's three phases: the body of
// CRPCCollisionGroupPacket::AssignGroups, and inlined in the CHARACTERINFO record conversion
// and copy. Generic over the SOURCE: the port's callers hand either a
// std::list<CollisionGroupDesc> or an array of 8-byte mirrors. The value travels as 8 raw
// bytes in two dword moves, whatever type the iterator yields.
//
// Retail's self-assignment guard (`payload == source`) has no counterpart: the port's
// source and destination are never the same object. The destination's dummy node exists
// already (RPCCollisionGroupList::Init, the stand-in for the packet constructor).
template<typename IteratorType>
void RPCCollisionGroupList::AssignRange(IteratorType first, IteratorType last) {
    static_assert(sizeof(*first) == 8, "a CollisionGroupDesc value is 8 bytes");
    RPCCollisionGroupNode* dummy = Head;

    // Phase 1: overwrite the values of the nodes already there, stopping at whichever of
    // the two lists runs out first.
    RPCCollisionGroupNode* node = dummy->Next;
    while (node != dummy && first != last) {
        const unsigned int* value = reinterpret_cast<const unsigned int*>(&(*first));
        node->Value.ID = value[0];
        node->Value.HealthBits = value[1];
        node = node->Next;
        ++first;
    }

    // Phase 2: erase the surplus, decrementing size per node.
    while (node != dummy) {
        RPCCollisionGroupNode* next = node->Next;
        node->Prev->Next = node->Next;
        node->Next->Prev = node->Prev;
        ::operator delete(node);
        --Size;
        node = next;
    }

    // Phase 3: append the rest. The node allocation is untested.
    while (first != last) {
        RPCCollisionGroupNode* newNode =
            static_cast<RPCCollisionGroupNode*>(::operator new(sizeof(RPCCollisionGroupNode),
                                                                std::nothrow));
        RPCCollisionGroupNode* tail = dummy->Prev;
        newNode->Next = dummy;
        if (tail == nullptr) {
            tail = newNode;
        }
        newNode->Prev = tail;
        dummy->Prev = newNode;
        newNode->Prev->Next = newNode;
        const unsigned int* value = reinterpret_cast<const unsigned int*>(&(*first));
        newNode->Value.ID = value[0];
        newNode->Value.HealthBits = value[1];
        ++Size;
        ++first;
    }
}

// Marshal and deliver of the create-object header, on the shared CEqObjCreateInfo. Both sides' containers
// are already built by their constructors -- the packet's by RPCCreateObjectWire's, the
// record's by its own -- so both directions assign into them.
void RPCCreateObjectHeaderWrite(RPCCreateObjectWire* wire,
                                const CEqObjCreateInfo& source);
__declspec(dllexport) void RPCCreateObjectHeaderRead(CEqObjCreateInfo& dest,
                               const RPCCreateObjectWire* wire);

// The one conversion left between a retail-image collision list (SETCOLLISIONGROUPS /
// REQCOLLISIONGROUPS keep the VC6 node image in their payload) and the std::list the
// callers hold: a three-phase assignment, two dwords per node.
__declspec(dllexport) void RPCCollisionGroupListFromWire(std::list<CollisionGroupDesc>& dest,
                                   const RPCCollisionGroupList* source);

// ---------------------------------------------------------------------------
// ch2 0x42 FLPACKET_SERVER_CREATESOLAR
//
// After the shared header the type carries two bytes, two flattened FmtStrs and the
// reputation pair. The whole tail is inside an "if (!SinglePlayer())" on BOTH sides,
// so in single player the six fields stay zero and the receiver never looks at them.
//
//   Destructible and MarkedBy copy straight across in both directions.
//   GetAffiliation(VibeGroupID, Affiliation, false)
//   AttitudeTowards(VibeGroupID, the record's attitude target, Attitude)
//   GetName(VibeGroupID, nameA, nameB, &wide)  -- the wide name is DISCARDED here,
//            unlike CREATESHIP which ships it
//   then    the NameA pair = Flatten(nameA), the NameB pair = Flatten(nameB)
//
// and the receiver runs the exact inverse: Unflatten into nameA and nameB, then
// EnsureExists, SetName(VibeGroupID, nameA, nameB, 0), SetAffiliation(VibeGroupID,
// Affiliation, false) and SetAttitudeTowardsPlayer(VibeGroupID, Attitude).
// ---------------------------------------------------------------------------
struct PayloadServerCreateSolar {
    RPCCreateObjectWire Header;    // the tail follows at sizeof
    unsigned char Destructible;
    unsigned char MarkedBy;
    unsigned int NameASize;
    void* NameABuffer;
    unsigned int NameBSize;
    void* NameBBuffer;
    unsigned int Affiliation;       // Reputation::Vibe::GetAffiliation out
    float Attitude;                 // Reputation::Vibe::AttitudeTowards out
};

// The caller-side record is CSolarCreateInfo (src/include/Server/CreateInfo.h). The
// receiver's static copy is set up once by that type's constructor.

// ---------------------------------------------------------------------------
// ch2 0x04 FLPACKET_SERVER_CREATESHIP -- registry 0xec, payload 0xcc.
//
// Same shape as CREATESOLAR with a longer tail, and one extra branch: GetName's fourth
// out-parameter is a wide display name, and when it comes back non-empty (wcslen) the sender
// ships THAT (DisplayNameLength, and DisplayName by operator new + wcscpy) and leaves both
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
    RPCCreateObjectWire Header;    // retail +0x00 .. +0x7b; the tail follows at sizeof
    unsigned char UsingTradelane;       // +0x7c <- src+0xdc
    unsigned int VelXBits;        // +0x80 <- src+0xb8
    float VelY;               // +0x84 <- src+0xbc
    float VelZ;               // +0x88 <- src+0xc0
    unsigned int AngVelXBits;        // +0x8c <- src+0xc4
    float AngVelY;               // +0x90 <- src+0xc8
    float AngVelZ;               // +0x94 <- src+0xcc
    // A FLOAT: the encoder quantizes it with the 127.0 scale and the decoder sign-extends
    // the byte back through 1/127. Sender and receiver only ever move it as a dword.
    float Throttle;               // +0x98 <- src+0xd0, [-1,+1], one quantized byte
    // +0x9c is the wire's own discriminator as well as a value: the encoder sets flag
    // bit 0x04 from `ownerPlayer != 0` and only then ships its LOW BYTE plus groupID --
    // and the display name instead of the two FmtStrs.
    unsigned int OwnerPlayer;        // +0x9c <- src+0xac
    unsigned short GroupNameID;      // +0xa0 <- LOW WORD of src+0xb0
    unsigned char ReputationRank;       // +0xa2 <- LOW BYTE of src+0xb4
    unsigned short GroupID;      // +0xa4 <- LOW WORD of src+0xd8
    unsigned int NameASize;         // +0xa8
    void* NameABuffer;              // +0xac
    unsigned int NameBSize;         // +0xb0
    void* NameBBuffer;              // +0xb4
    unsigned int DisplayNameLength; // +0xb8    wcslen, written but never read back
    wchar_t* DisplayName;           // +0xbc    operator new((len*2)+2) + wcscpy
    unsigned int Affiliation;       // +0xc0
    float Attitude;                 // +0xc4
    unsigned char MarkedBy;       // +0xc8 <- src+0xa8
};
// Retail's payload is 0xcc (operator new(0xec)); the port's is sizeof(RPCCreateObjectWire)
// + 0x50, the tail offsets being asserted relative to sizeof(RPCCreateObjectWire) in WireCreateObject.cpp.

// The caller-side record is CShipCreateInfo (src/include/Server/CreateInfo.h). The
// receiver's static copy is set up once by that type's constructor. The three fields the
// wire narrows are DWORDS in the record -- the receiver writes all four bytes of each.

// ===========================================================================
// ch2 0x03 FLPACKET_SERVER_CHARACTERINFO
//
// The receiver is IServerImpl::HandleCharacterInfo, whose exported signature names the
// packet class CDAPCharacterInfo, the only channel-2 packet class rpclocal names anywhere.
// This is the character-select list:
//
//   SaveFailureCount  a dword from the sender's argument struct
//   Records           std::list<Record*> -- the sender's packet-bound hop pushes into it
//                     and RPCCharacterInfoWireList::Copy reads it back
//
// Two DIFFERENT record layouts exist:
//   * the CALLER's record (CharacterSet::CharacterInfo) holds its two costumes INLINE, a
//     real EquipDescList and a std::list<CollisionGroupDesc>;
//   * the WIRE record holds POINTERS to two separately allocated costume blocks, the 4-byte
//     equipment handle and the collision list in the retail node layout.
// Fifteen scalar fields are also PERMUTED between the two; the receiver's permutation is
// the strict inverse of the sender's.
//
// The costume block on the wire is the same compaction RPCCreateObjectHeaderWrite uses for
// the create-object array: four dwords, a count, and one heap block of count dwords.
//
// NOT BYTE-EXACT: the two strings are MSVCP60 basic_string in retail; the port uses
// std::wstring, so neither record has its retail size. Both records are heap objects reached
// only through a pointer, and the only size that has to match retail is the payload's.
// ===========================================================================

// The costume block as it travels: one allocation, the five fields and the array.
struct RPCCostumeWire {
    unsigned int Head;
    unsigned int Body;
    unsigned int LeftHand;
    unsigned int RightHand;
    int Count;
    unsigned int* IDs;              // operator new(Count << 2)

    // Frees the id array. Defined in Containers.cpp.
    void Destroy();
};

// The wire record. Field order below is retail's field order, which permutes the caller's;
// the receiver re-inverts every pair.
struct RPCCharacterInfoWireRecord {
    CharacterID CharID;              // copied with CharacterID::operator=
    // The receiver re-normalises it to 0/1.
    unsigned char IsRestart;
    unsigned char IsAutoSave;      // same re-normalisation
    // Retail MSVCP60 basic_string<unsigned short>, VC6's wide string. The codec writes the
    // length as a CHARACTER count then length*2 bytes; the decoder pads with a 16-bit fill
    // and a 16-bit terminator.
    std::wstring CharacterName;
    std::wstring Description;
    unsigned int DescripStrID;
    unsigned int TimestampLow;
    unsigned int TimestampHigh;
    unsigned int ShipArchetype;
    unsigned int Money;
    unsigned int SystemID;
    unsigned int BaseID;
    unsigned int LocationID;
    unsigned int VoiceID;
    unsigned int Rank;
    // A DEAD field that nevertheless TRAVELS. Both record constructors zero it,
    // the sender never fills it, the receiver never reads it, but the codec pair and the
    // packet-bound copy carry it like any other dword. Same class as
    // PayloadServerSendComm::ReceiverIsOwnShip.
    unsigned int Field_0x24c;
    // The encoder reads it as a float (x87) but the decoder and sender move it as a raw
    // dword, so the port keeps the bit pattern.
    unsigned int HullStatusBits;
    unsigned int NumKills;
    unsigned int NumMissionFailures;
    unsigned int NumMissionSuccesses;
    // The EQUIPMENT ELEMENT COUNT, and it does travel. The first copy hop only zeroes it;
    // the packet-bound hop fills it with the low byte of the equipment list's size (0 when
    // the handle is still null). The decoder uses it as the loop bound.
    unsigned char EquipmentCount;
    RPCEquipWireHandle Equipment;  // built from the caller's EquipDescList
    RPCCollisionGroupList CollisionGroups; // <- the caller's CollisionGroups
    RPCCostumeWire* ComCostume;   // <- the caller's inline ComCostume
    RPCCostumeWire* BaseCostume;   // <- the caller's inline BaseCostume
};

// The caller's record and the argument struct the IClient sender takes:
// CharacterSet::CharacterInfo and CharacterSet, declared ONCE for Server.dll, this
// module and freelancer.exe in src/include/Server/CharacterSet.h (retail's own names).
// This module's list constructor and two list destructors are that list's CMetaList(bool) /
// ~CMetaList / ~COwnerList; the record's destructor pass in ~COwnerList is
// OwnerListDeleteData's specialisation there. The chain is NULL-terminated (CMetaList), not
// circular: the sender walks it as "p = p ? p->Next : Head" and stops on null.

// The wire list header. Same retail shape as everywhere else, with a pointer value.
struct RPCCharacterInfoWireNode {
    RPCCharacterInfoWireNode* Next;
    RPCCharacterInfoWireNode* Prev;
    RPCCharacterInfoWireRecord* Value;
};
struct RPCCharacterInfoWireList {
    unsigned char Allocator;
    RPCCharacterInfoWireNode* Head;
    unsigned int Size;

    // The sender's transfer of its temporary list into the packet. Retail
    // builds the deep copy twice (once into a stack list, then again into the packet, each
    // hop allocating fresh records); every hop re-allocates, so one copy here produces
    // identical packet contents. The dummy node already stands: the packet constructor built
    // it (CDAPCharacterInfo's constructor, PacketRegistry.cpp).
    void PushBack(RPCCharacterInfoWireRecord* record);

    // Frees every record (its equipment handle, its collision list, its two id blocks and
    // their arrays), every node and the dummy. Retail's packet destructor does this.
    void Release();

    // The RECEIVER's deep copy of the packet's list into a list of its own: one fresh
    // record per non-null source record, every owned member re-allocated, pushed at this
    // list's tail. This list's dummy must already stand.
    void Copy(const RPCCharacterInfoWireList* source);
};

struct PayloadServerCharacterInfo {
    unsigned int SaveFailureCount;                // <- the sender's argument struct
    RPCCharacterInfoWireList Records;
};

// The receiver's inline teardown of ONE copied record, right after it is converted
// (in IServerImpl::HandleCharacterInfo): both id blocks, the collision
// list, the equipment handle, the two strings, the record. The node keeps its (now
// dangling) value pointer, as in retail.
void RPCCharacterInfoWireRecordFree(RPCCharacterInfoWireRecord* record);

// The two record conversions, i.e. the body of the sender's loop and the body of the
// receiver's.
void RPCCharacterInfoRecordToWire(RPCCharacterInfoWireRecord* wire,
                                  const CharacterSet::CharacterInfo* source);
void RPCCharacterInfoRecordFromWire(CharacterSet::CharacterInfo* dest,
                                    const RPCCharacterInfoWireRecord* wire);

// CClientDebugCreateShipPacket's constructor, with its identity quaternion, is in
// PacketRegistry.cpp.

// The PLAYER_TRADE packet's one non-zero default, an equipment archetype id of 0xffffffff,
// is stored by CCommonPlayerTradePacket's constructor in PacketRegistry.cpp.

// ===========================================================================
// The flattened FmtStr (ch1 0x1b, ch2 0x29, 0x34, 0x35, 0x45)
//
// Retail rpclocal imports COMMON.DLL's FmtStr::Flatten, Unflatten and
// Val::GetFlattenedSize. The senders that inline the size walk compute exactly what
// GetFlattenedSize computes (five copies, listed in Payloads.h).
// ===========================================================================

// Base 6 (the mad-lib id dword plus the ushort node count) plus one term per top node.
unsigned int RPCFlattenedFmtStrSize(const FmtStr& source);

// Stores the size, allocates it and calls FmtStr::Flatten. The packet owns the returned
// block; its class destructor frees it, as the retail per-type packet destructor does.
// Returns null (and outSize 0) on failure.
void* RPCFlattenFmtStr(const FmtStr& source, unsigned int& outSize);

// FmtStr::Unflatten(buffer, size). A null buffer is fine: Unflatten clears the object and
// returns 0.
__declspec(dllexport) void RPCUnflattenFmtStr(FmtStr& dest, void* buffer, unsigned int size);

// The two CHARACTERINFO list destructors are ~CMetaList / ~COwnerList of
// COwnerList<CharacterSet::CharacterInfo> -- the template in
// src/include/Common/MetaList.h, instantiated by src/include/Server/CharacterSet.h.
