// The 162 retail packet classes (and the two shared bases), one per packet type. Each class is
// its constructor's stores, its destructor and its vtable slots; the codec bodies of the classes
// that have their own are defined in rpc_wire_*.cpp, rpc_payload_*.cpp, rpc_containers.cpp and
// rpc_packet_dump.cpp. Registered by rpc_packet_registry.cpp.
//
// Retail: rpclocal.dll, the CDAPacket classes.

#pragma once

#include "rpc_transport.h"
#include "rpc_containers.h"
#include "rpc_payloads.h"
#include "common_misc.h"        // SUBOBJ_ID_NONE, the default of three word fields

#include <cfloat>        // FLT_MAX, FIREWEAPON's target-position seed
#include <cstddef>       // offsetof
#include <cstdlib>
#include <new>
#include <ostream>

// The factory every class registers; see the header comment.
template<typename T>
int RPCPacketFactory(CDAPacket** outPacket) {
    *outPacket = nullptr;
    T* packet = new (std::nothrow) T;
    if (packet == nullptr) {
        return PACKET_FACTORY_NO_MEMORY;
    }
    *outPacket = packet;
    return PACKET_FACTORY_OK;
}

// Vtable 06db5e54 { 06da26f0, ... }: the five classes that carry one equipment handle
// POINTER at +0x20. Retail folds its constructor into the derived ones.
class CRPCEquipListPacket : public CDAPacket {
protected:
    explicit CRPCEquipListPacket(unsigned int inPacketID) : CDAPacket(inPacketID) {}
public:
    // FUN_06da21d0
    ~CRPCEquipListPacket() override {
        CRPCEquipWireHandle* handle = m_EquipHandle;
        if (handle != nullptr) {
            handle->Destroy();              // FUN_06d91340
            ::operator delete(handle);
        }
    }
    // FUN_06d8fa90: allocates the handle when there is none (untested operator new(4)),
    // then deep-copies source into it (rpc_containers.cpp).
    void AssignEquipHandle(const CRPCEquipWireHandle* source);
    // FUN_06d95d20: the inverse, a deep copy into dest; no handle, no copy.
    void ExtractEquipHandle(CRPCEquipWireHandle* dest) const;

    // +0x20. A POINTER to the operator new(4) handle the list hangs off.
    CRPCEquipWireHandle* m_EquipHandle;

    // 0x06d916a0 + 0x06da2240 / 0x06d95bf0 + 0x06da2480 -- the equipment/cargo list. Four
    // types: ch2 0x24 SETEQUIPMENT, ch2 0x25 SETCARGO, ch3 0x16 REQEQUIPMENT, ch3 0x17
    // REQCARGO. A word count then one { dword, float, dword, word, byte, byte, word, run }
    // record per element; the payload's four bytes are the handle POINTER, not the handle.
    unsigned int EncodeWireEquipList(unsigned char** bufferHolder, unsigned int capacity,
                                     unsigned int* outLength);
    unsigned int DecodeWireEquipList(const unsigned char* buffer, unsigned int size,
                                     unsigned int* outLength);
};

// Vtable 06db3fb4, slot 0 the purecall stub LAB_06db1dd0: abstract. CREATESHIP and
// CREATESOLAR derive from it. Its constructor and destructor parts are inlined into both
// concrete ones; what they build and tear down is the create-object header at +0x20,
// which the port holds as the first member of each class's payload,
// RPCCreateObjectWire (rpc_containers.h). That type's constructor and destructor ARE
// this class's parts: the head stores, the COMMON.DLL list and DamageList ctors, and --
// after this vptr is stored -- the DamageList, the list, the handle and the id block.
// Held as a real member, the compiler also emits the EH unwind retail has for it
// (FuncInfo_06db70a4, states 1..3). Destruction order: derived body, then the payload
// member (header last), then CDAPacket.
class CRPCCreateObjectPacket : public CDAPacket {
protected:
    explicit CRPCCreateObjectPacket(unsigned int inPacketID) : CDAPacket(inPacketID) {}
public:
    ~CRPCCreateObjectPacket() override = 0;
};

// 06d97bf9 / 06d9e78a: the vptr store is all that is left of this part; the members it
// destroys belong to RPCCreateObjectWire and are gone by the time this body runs.
inline CRPCCreateObjectPacket::~CRPCCreateObjectPacket() {
}

// The two collision-group classes, SETCOLLISIONGROUPS (vtable 06db52ac) and
// REQCOLLISIONGROUPS (06db5df4): their vtables hold the same four slots { 06da1130,
// 06dacca0, 06dacd70, no-op dump }, so the destructor and the codec pair live here. The
// derived constructors (FUN_06d9e8b0 / FUN_06da10b0) build the list.
class CRPCCollisionGroupPacket : public CDAPacket {
protected:
    explicit CRPCCollisionGroupPacket(unsigned int inPacketID) : CDAPacket(inPacketID) {}
public:
    // FUN_06d9e930
    ~CRPCCollisionGroupPacket() override {
        // 06d9e935..06d9e978: the list at +0x20 (m_Head +0x24, m_Size +0x28).
        RPCPacketDestroyEmbeddedList(&m_Wire);
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06dacca0 (rpc_wire_varlen.cpp)
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06dacd70
    // +0x20. The retail std::list header itself; FUN_06d8f7d0 hands out its address.
    CRPCCollisionGroupList m_Wire;
};

// The two CHARACTER_ID classes, SELECTCHARACTER (vtable 06db5c94) and DESTROYCHAR
// (06db5c84): the same four slots { 06d9af50, 06daf830, 06daf970, 06dafab0 }, so the codec
// pair and the dump live here. 06d9af50 is the shared bare destructor.
class CRPCCharacterIDPacket : public CDAPacket {
protected:
    explicit CRPCCharacterIDPacket(unsigned int inPacketID) : CDAPacket(inPacketID) {}
public:
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06daf830 (rpc_wire_varlen.cpp)
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06daf970
    void Dump(std::ostream& out) const override;            // 06dafab0 (rpc_packet_dump.cpp)
    // +0x20. A CHARACTER_ID image (its Buffer); held as raw bytes because CHARACTER_ID's
    // own constructor zeroes all 0x200 bytes, while the packet constructors store only the
    // first.
    char m_CharacterID[0x200];
};

static_assert(sizeof(CRPCEquipListPacket) == 0x24u, "equipment-list packets are 0x24 bytes");
static_assert(offsetof(CRPCEquipListPacket, m_EquipHandle) == 0x20u, "the handle pointer is at +0x20");
static_assert(sizeof(CRPCCollisionGroupPacket) == 0x2cu, "collision-group packets are 0x2c bytes");
static_assert(offsetof(CRPCCollisionGroupPacket, m_Wire) == 0x20u, "the list header is at +0x20");
static_assert(sizeof(CRPCCharacterIDPacket) == 0x220u, "CHARACTER_ID packets are 0x220 bytes");
static_assert(offsetof(CRPCCharacterIDPacket, m_CharacterID) == 0x20u, "the CHARACTER_ID is at +0x20");
static_assert(sizeof(CRPCCreateObjectPacket) == 0x20u,
              "the create-object header is the payload's first member, at +0x20");

// ===========================================================================
// Channel 1 -- the classes registered by FUN_06d9ace0, in its registration order.
// ===========================================================================

// FLPACKET_COMMON_FIREWEAPON -- id 0x10002, registered at 06d9aced.
// Factory FUN_06d9af70: operator new(0x40) + ctor FUN_06d9afb0. Vtable .rdata:06db4388 =
// { 06d9b000, 06da4f60, 06da5550, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonFireWeaponPacket : public CDAPacket {
public:
    CCommonFireWeaponPacket() : CDAPacket(FLPACKET_COMMON_FIREWEAPON) {
        m_Wire.objectID = 0;                      // +0x20
        m_Wire.targetPos.x = FLT_MAX;             // +0x24
        m_Wire.targetPos.y = FLT_MAX;             // +0x28
        m_Wire.targetPos.z = FLT_MAX;             // +0x2c
        m_Wire.hardpoints.AllocPad = 0; // +0x30; byte copied from an uninitialised stack slot
        m_Wire.hardpoints.Begin = nullptr;        // +0x34
        m_Wire.hardpoints.End = nullptr;          // +0x38
        m_Wire.hardpoints.Cap = nullptr;          // +0x3c
    }
    // FUN_06d9b020
    ~CCommonFireWeaponPacket() override {
        // No test: free, then the three dwords of the hardpoint vector cleared.
        ::operator delete(m_Wire.hardpoints.Begin);
        m_Wire.hardpoints.Begin = nullptr;
        m_Wire.hardpoints.End = nullptr;
        m_Wire.hardpoints.Cap = nullptr;
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06da4f60
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06da5550
    PayloadCommonFireWeapon m_Wire;   // +0x20
};
static_assert(sizeof(CCommonFireWeaponPacket) == 0x40u, "FLPACKET_COMMON_FIREWEAPON is operator new(0x40)");
static_assert(offsetof(CCommonFireWeaponPacket, m_Wire) == 0x20u, "COMMON_FIREWEAPON: payload at +0x20");
static_assert(offsetof(CCommonFireWeaponPacket, m_Wire.hardpoints.Begin) == 0x34u, "COMMON_FIREWEAPON: +0x34");
static_assert(offsetof(CCommonFireWeaponPacket, m_Wire.hardpoints.End) == 0x38u, "COMMON_FIREWEAPON: +0x38");
static_assert(offsetof(CCommonFireWeaponPacket, m_Wire.hardpoints.Cap) == 0x3cu, "COMMON_FIREWEAPON: +0x3c");

// FLPACKET_COMMON_UPDATEOBJECT -- id 0x10001, registered at 06d9ad03.
// Factory FUN_06d9aed0: operator new(0x4c) + ctor FUN_06d9af10. Vtable .rdata:06db4378 =
// { 06d9af50, 06da49e0, 06da4ca0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonUpdateObjectPacket : public CDAPacket {
public:
    CCommonUpdateObjectPacket() : CDAPacket(FLPACKET_COMMON_UPDATEOBJECT) {
        m_Wire.position.x = 0.0f;                 // +0x28
        m_Wire.position.y = 0.0f;                 // +0x2c
        m_Wire.position.z = 0.0f;                 // +0x30
        m_Wire.orientation.w = 1.0f;              // +0x34
        m_Wire.orientation.x = 0.0f;              // +0x38
        m_Wire.orientation.y = 0.0f;              // +0x3c
        m_Wire.orientation.z = 0.0f;              // +0x40
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06da49e0
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06da4ca0
    PayloadCommonUpdateObject m_Wire;   // +0x20
};
static_assert(sizeof(CCommonUpdateObjectPacket) == 0x4cu, "FLPACKET_COMMON_UPDATEOBJECT is operator new(0x4c)");
static_assert(offsetof(CCommonUpdateObjectPacket, m_Wire) == 0x20u, "COMMON_UPDATEOBJECT: payload at +0x20");

// FLPACKET_COMMON_CHATMSG -- id 0x10005, registered at 06d9ad19.
// Factory FUN_06d9b730: operator new(0x30) + ctor FUN_06d9b770. Vtable .rdata:06db4428 =
// { 06d9b7a0, 06da6420, 06da65d0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonChatMsgPacket : public CDAPacket {
public:
    CCommonChatMsgPacket() : CDAPacket(FLPACKET_COMMON_CHATMSG) {
        m_Wire.buffer = nullptr;                  // +0x2c
        m_Wire.size = 0;                          // +0x28
        m_Wire.senderID = 0;                      // +0x24
        m_Wire.targetID = 0;                      // +0x20
    }
    // FUN_06d9b7c0
    ~CCommonChatMsgPacket() override {
        if (m_Wire.buffer != nullptr) {
            ::operator delete(m_Wire.buffer);
        }
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06da6420
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06da65d0
    PayloadCommonChatMsg m_Wire;   // +0x20
};
static_assert(sizeof(CCommonChatMsgPacket) == 0x30u, "FLPACKET_COMMON_CHATMSG is operator new(0x30)");
static_assert(offsetof(CCommonChatMsgPacket, m_Wire) == 0x20u, "COMMON_CHATMSG: payload at +0x20");
static_assert(offsetof(CCommonChatMsgPacket, m_Wire.buffer) == 0x2cu, "COMMON_CHATMSG: +0x2c");

// FLPACKET_COMMON_ACTIVATEEQUIP -- id 0x10008, registered at 06d9ad2f.
// Factory FUN_06d9b7f0: operator new(0x28) + ctor FUN_06d9b830. Vtable .rdata:06db4438 =
// { 06d9af50, 06da67a0, 06da68f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonActivateEquipPacket : public CDAPacket {
public:
    CCommonActivateEquipPacket() : CDAPacket(FLPACKET_COMMON_ACTIVATEEQUIP) {
        m_Wire.equipID = 0;                       // +0x26
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06da67a0
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06da68f0
    PayloadCommonActivateEquip m_Wire;   // +0x20
};
static_assert(sizeof(CCommonActivateEquipPacket) == 0x28u, "FLPACKET_COMMON_ACTIVATEEQUIP is operator new(0x28)");
static_assert(offsetof(CCommonActivateEquipPacket, m_Wire) == 0x20u, "COMMON_ACTIVATEEQUIP: payload at +0x20");

// FLPACKET_COMMON_SETTARGET -- id 0x10004, registered at 06d9ad45.
// Factory FUN_06d9ba20: operator new(0x2c) + ctor FUN_06d9ba60. Vtable .rdata:06db4488 =
// { 06d9af50, 06da8b50, 06da8cd0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonSetTargetPacket : public CDAPacket {
public:
    CCommonSetTargetPacket() : CDAPacket(FLPACKET_COMMON_SETTARGET) {
        m_Wire.subObjID = 0;                      // +0x28
        m_Wire.targetSubObjID = 0;                // +0x2a
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06da8b50
        return RPCEncodeWireDwordDwordWordWord(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06da8cd0
        return RPCDecodeWireDwordDwordWordWord(*this, buffer, size, outLength);
    }
    PayloadCommonSetTarget m_Wire;   // +0x20
};
static_assert(sizeof(CCommonSetTargetPacket) == 0x2cu, "FLPACKET_COMMON_SETTARGET is operator new(0x2c)");
static_assert(offsetof(CCommonSetTargetPacket, m_Wire) == 0x20u, "COMMON_SETTARGET: payload at +0x20");

// FLPACKET_COMMON_ACTIVATECRUISE -- id 0x1000e, registered at 06d9ad5b.
// Factory FUN_06d9b860: operator new(0x28) + ctor FUN_06d9b8a0. Vtable .rdata:06db4448 =
// { 06d9af50, 06db1b60, 06da6a50, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonActivateCruisePacket : public CDAPacket {
public:
    CCommonActivateCruisePacket() : CDAPacket(FLPACKET_COMMON_ACTIVATECRUISE) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db1b60
        return RPCEncodeWireDwordTwoBytes(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06da6a50
        return RPCDecodeWireDwordTwoBytes(*this, buffer, size, outLength);
    }
    PayloadCommonActivateCruise m_Wire;   // +0x20
};
static_assert(sizeof(CCommonActivateCruisePacket) == 0x28u, "FLPACKET_COMMON_ACTIVATECRUISE is operator new(0x28)");
static_assert(offsetof(CCommonActivateCruisePacket, m_Wire) == 0x20u, "COMMON_ACTIVATECRUISE: payload at +0x20");

// FLPACKET_COMMON_ACTIVATETHRUSTERS -- id 0x10015, registered at 06d9ad71.
// Factory FUN_06d9b8d0: operator new(0x28) + ctor FUN_06d9b910. Vtable .rdata:06db4458 =
// { 06d9af50, 06dab0e0, 06daf230, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonActivateThrustersPacket : public CDAPacket {
public:
    CCommonActivateThrustersPacket() : CDAPacket(FLPACKET_COMMON_ACTIVATETHRUSTERS) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06dab0e0
        return RPCEncodeWireDwordByte(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06daf230
        return RPCDecodeWireDwordByte(*this, buffer, size, outLength);
    }
    PayloadCommonActivateThrusters m_Wire;   // +0x20
};
static_assert(sizeof(CCommonActivateThrustersPacket) == 0x28u, "FLPACKET_COMMON_ACTIVATETHRUSTERS is operator new(0x28)");
static_assert(offsetof(CCommonActivateThrustersPacket, m_Wire) == 0x20u, "COMMON_ACTIVATETHRUSTERS: payload at +0x20");

// FLPACKET_COMMON_GOTRADELANE -- id 0x1000f, registered at 06d9ad87.
// Factory FUN_06d9b940: operator new(0x30) + ctor FUN_06d9b980. Vtable .rdata:06db4468 =
// { 06d9af50, 06da6b80, 06da6cf0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonGoTradeLanePacket : public CDAPacket {
public:
    CCommonGoTradeLanePacket() : CDAPacket(FLPACKET_COMMON_GOTRADELANE) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06da6b80
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06da6cf0
    PayloadCommonGoTradelane m_Wire;   // +0x20
};
static_assert(sizeof(CCommonGoTradeLanePacket) == 0x30u, "FLPACKET_COMMON_GOTRADELANE is operator new(0x30)");
static_assert(offsetof(CCommonGoTradeLanePacket, m_Wire) == 0x20u, "COMMON_GOTRADELANE: payload at +0x20");

// FLPACKET_COMMON_STOPTRADELANE -- id 0x10010, registered at 06d9ad9d.
// Factory FUN_06d9b9b0: operator new(0x2c) + ctor FUN_06d9b9f0. Vtable .rdata:06db4478 =
// { 06d9af50, 06db0160, 06da6e40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonStopTradeLanePacket : public CDAPacket {
public:
    CCommonStopTradeLanePacket() : CDAPacket(FLPACKET_COMMON_STOPTRADELANE) {
        m_Wire.shipID = 0;                        // +0x20
        m_Wire.tradelaneRing1 = 0;                // +0x24
        m_Wire.tradelaneRing2 = 0;                // +0x28
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0160
        return RPCEncodeWireThreeDwords(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06da6e40
        return RPCDecodeWireThreeDwords(*this, buffer, size, outLength);
    }
    PayloadCommonStopTradelane m_Wire;   // +0x20
};
static_assert(sizeof(CCommonStopTradeLanePacket) == 0x2cu, "FLPACKET_COMMON_STOPTRADELANE is operator new(0x2c)");
static_assert(offsetof(CCommonStopTradeLanePacket, m_Wire) == 0x20u, "COMMON_STOPTRADELANE: payload at +0x20");

// FLPACKET_COMMON_SET_WEAPON_GROUP -- id 0x10011, registered at 06d9adb3.
// Factory FUN_06d9b050: operator new(0x2c) + ctor FUN_06d9b090. Vtable .rdata:06db4398 =
// { 06d9b0c0, 06da6190, 06da5bc0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonSetWeaponGroupPacket : public CDAPacket {
public:
    CCommonSetWeaponGroupPacket() : CDAPacket(FLPACKET_COMMON_SET_WEAPON_GROUP) {
        m_Wire.buffer = nullptr;                  // +0x20
        m_Wire.ownsBuffer = 0;                   // +0x28
    }
    // FUN_06d9b0e0
    ~CCommonSetWeaponGroupPacket() override {
        // The byte at +0x28 says whether the packet owns the block at +0x20 -- the
        // IClient-side sender sets it on the CALLER's pointer, the IServerImpl-side one on
        // its own copy, the wire decoder on its own allocation.
        if (m_Wire.ownsBuffer != 0 &&
            m_Wire.buffer != nullptr) {   // 06d9b0f0
            ::operator delete(m_Wire.buffer);
            m_Wire.buffer = nullptr;
        }
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06da6190
        return RPCEncodeWireBlobBufferFirst(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06da5bc0
    PayloadCommonBuffer m_Wire;   // +0x20
};
static_assert(sizeof(CCommonSetWeaponGroupPacket) == 0x2cu, "FLPACKET_COMMON_SET_WEAPON_GROUP is operator new(0x2c)");
static_assert(offsetof(CCommonSetWeaponGroupPacket, m_Wire) == 0x20u, "COMMON_SET_WEAPON_GROUP: payload at +0x20");
static_assert(offsetof(CCommonSetWeaponGroupPacket, m_Wire.ownsBuffer) == 0x28u, "COMMON_SET_WEAPON_GROUP: +0x28");
static_assert(offsetof(CCommonSetWeaponGroupPacket, m_Wire.buffer) == 0x20u, "COMMON_SET_WEAPON_GROUP: +0x20");

// FLPACKET_COMMON_PLAYER_TRADE -- id 0x10012, registered at 06d9adc9.
// Factory FUN_06d9ba90: operator new(0x44) + ctor FUN_06d9bad0. Vtable .rdata:06db4498 =
// { 06d9af50, 06da7030, 06da7430, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonPlayerTradePacket : public CDAPacket {
public:
    CCommonPlayerTradePacket() : CDAPacket(FLPACKET_COMMON_PLAYER_TRADE) {
        m_Wire.subType = 0;                       // +0x20
        m_Wire.reason = 0;                        // +0x24
        m_Wire.shipID = 0;                        // +0x28
        m_Wire.equipArchID = 0xffffffffu;         // +0x34
        m_Wire.equipCount = 0;                    // +0x38
        m_Wire.equipStatus = 0.0f;                // +0x3c
        m_Wire.money = 0;                         // +0x2c
        m_Wire.accepted = 0;                     // +0x30
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06da7030
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06da7430
    PayloadCommonPlayerTrade m_Wire;   // +0x20
};
static_assert(sizeof(CCommonPlayerTradePacket) == 0x44u, "FLPACKET_COMMON_PLAYER_TRADE is operator new(0x44)");
static_assert(offsetof(CCommonPlayerTradePacket, m_Wire) == 0x20u, "COMMON_PLAYER_TRADE: payload at +0x20");

// FLPACKET_COMMON_SET_VISITED_STATE -- id 0x10013, registered at 06d9addf.
// Factory FUN_06d9b110: operator new(0x2c) + ctor FUN_06d9b150. Vtable .rdata:06db43a8 =
// { 06d9b180, 06da6190, 06da62d0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonSetVisitedStatePacket : public CDAPacket {
public:
    CCommonSetVisitedStatePacket() : CDAPacket(FLPACKET_COMMON_SET_VISITED_STATE) {
        m_Wire.buffer = nullptr;                  // +0x20
        m_Wire.ownsBuffer = 0;                   // +0x28
    }
    // FUN_06d9b1a0
    ~CCommonSetVisitedStatePacket() override {
        // +0x28: owns-the-block flag, as in SET_WEAPON_GROUP.
        if (m_Wire.ownsBuffer != 0 &&
            m_Wire.buffer != nullptr) {   // 06d9b1b0
            ::operator delete(m_Wire.buffer);
            m_Wire.buffer = nullptr;
        }
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06da6190
        return RPCEncodeWireBlobBufferFirst(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06da62d0
        return RPCDecodeWireOwnedBuffer(*this, buffer, size, outLength);
    }
    PayloadCommonBuffer m_Wire;   // +0x20
};
static_assert(sizeof(CCommonSetVisitedStatePacket) == 0x2cu, "FLPACKET_COMMON_SET_VISITED_STATE is operator new(0x2c)");
static_assert(offsetof(CCommonSetVisitedStatePacket, m_Wire) == 0x20u, "COMMON_SET_VISITED_STATE: payload at +0x20");
static_assert(offsetof(CCommonSetVisitedStatePacket, m_Wire.ownsBuffer) == 0x28u, "COMMON_SET_VISITED_STATE: +0x28");
static_assert(offsetof(CCommonSetVisitedStatePacket, m_Wire.buffer) == 0x20u, "COMMON_SET_VISITED_STATE: +0x20");

// FLPACKET_COMMON_JETTISONCARGO -- id 0x10014, registered at 06d9adf5.
// Factory FUN_06d9bb10: operator new(0x2c) + ctor FUN_06d9bb50. Vtable .rdata:06db44a8 =
// { 06d9af50, 06dae620, 06da78d0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonJettisonCargoPacket : public CDAPacket {
public:
    CCommonJettisonCargoPacket() : CDAPacket(FLPACKET_COMMON_JETTISONCARGO) {
        m_Wire.objectID = 0;                      // +0x20
        m_Wire.itemID = 0;                        // +0x24
        m_Wire.count = 0;                         // +0x28
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06dae620
        return RPCEncodeWireDwordWordDword(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06da78d0
        return RPCDecodeWireDwordWordDword(*this, buffer, size, outLength);
    }
    PayloadCommonJettisonCargo m_Wire;   // +0x20
};
static_assert(sizeof(CCommonJettisonCargoPacket) == 0x2cu, "FLPACKET_COMMON_JETTISONCARGO is operator new(0x2c)");
static_assert(offsetof(CCommonJettisonCargoPacket, m_Wire) == 0x20u, "COMMON_JETTISONCARGO: payload at +0x20");

// FLPACKET_COMMON_REQUEST_BEST_PATH -- id 0x10016, registered at 06d9ae0b.
// Factory FUN_06d9b1d0: operator new(0x2c) + ctor FUN_06d9b210. Vtable .rdata:06db43b8 =
// { 06d9b240, 06da6190, 06da62d0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonRequestBestPathPacket : public CDAPacket {
public:
    CCommonRequestBestPathPacket() : CDAPacket(FLPACKET_COMMON_REQUEST_BEST_PATH) {
        m_Wire.buffer = nullptr;                  // +0x20
        m_Wire.ownsBuffer = 0;                   // +0x28
    }
    // FUN_06d9b260
    ~CCommonRequestBestPathPacket() override {
        // +0x28: owns-the-block flag, as in SET_WEAPON_GROUP.
        if (m_Wire.ownsBuffer != 0 &&
            m_Wire.buffer != nullptr) {   // 06d9b270
            ::operator delete(m_Wire.buffer);
            m_Wire.buffer = nullptr;
        }
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06da6190
        return RPCEncodeWireBlobBufferFirst(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06da62d0
        return RPCDecodeWireOwnedBuffer(*this, buffer, size, outLength);
    }
    PayloadCommonBuffer m_Wire;   // +0x20
};
static_assert(sizeof(CCommonRequestBestPathPacket) == 0x2cu, "FLPACKET_COMMON_REQUEST_BEST_PATH is operator new(0x2c)");
static_assert(offsetof(CCommonRequestBestPathPacket, m_Wire) == 0x20u, "COMMON_REQUEST_BEST_PATH: payload at +0x20");
static_assert(offsetof(CCommonRequestBestPathPacket, m_Wire.ownsBuffer) == 0x28u, "COMMON_REQUEST_BEST_PATH: +0x28");
static_assert(offsetof(CCommonRequestBestPathPacket, m_Wire.buffer) == 0x20u, "COMMON_REQUEST_BEST_PATH: +0x20");

// FLPACKET_COMMON_REQUEST_PLAYER_STATS -- id 0x10018, registered at 06d9ae21.
// Factory FUN_06d9b290: operator new(0x2c) + ctor FUN_06d9b2d0. Vtable .rdata:06db43c8 =
// { 06d9b300, 06da6190, 06da62d0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonRequestPlayerStatsPacket : public CDAPacket {
public:
    CCommonRequestPlayerStatsPacket() : CDAPacket(FLPACKET_COMMON_REQUEST_PLAYER_STATS) {
        m_Wire.buffer = nullptr;                  // +0x20
        m_Wire.ownsBuffer = 0;                   // +0x28
    }
    // FUN_06d9b320
    ~CCommonRequestPlayerStatsPacket() override {
        // +0x28: owns-the-block flag, as in SET_WEAPON_GROUP.
        if (m_Wire.ownsBuffer != 0 &&
            m_Wire.buffer != nullptr) {   // 06d9b330
            ::operator delete(m_Wire.buffer);
            m_Wire.buffer = nullptr;
        }
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06da6190
        return RPCEncodeWireBlobBufferFirst(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06da62d0
        return RPCDecodeWireOwnedBuffer(*this, buffer, size, outLength);
    }
    PayloadCommonBuffer m_Wire;   // +0x20
};
static_assert(sizeof(CCommonRequestPlayerStatsPacket) == 0x2cu, "FLPACKET_COMMON_REQUEST_PLAYER_STATS is operator new(0x2c)");
static_assert(offsetof(CCommonRequestPlayerStatsPacket, m_Wire) == 0x20u, "COMMON_REQUEST_PLAYER_STATS: payload at +0x20");
static_assert(offsetof(CCommonRequestPlayerStatsPacket, m_Wire.ownsBuffer) == 0x28u, "COMMON_REQUEST_PLAYER_STATS: +0x28");
static_assert(offsetof(CCommonRequestPlayerStatsPacket, m_Wire.buffer) == 0x20u, "COMMON_REQUEST_PLAYER_STATS: +0x20");

// FLPACKET_COMMON_POP_UP_DIALOG -- id 0x1001b, registered at 06d9ae37.
// Factory FUN_06d9b350: operator new(0x34) + ctor FUN_06d9b390. Vtable .rdata:06db43d8 =
// { 06d9b3d0, 06da5de0, 06da5fe0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonPopUpDialogPacket : public CDAPacket {
public:
    CCommonPopUpDialogPacket() : CDAPacket(FLPACKET_COMMON_POP_UP_DIALOG) {
        m_Wire.sizeA = 0;                         // +0x20
        m_Wire.bufferA = nullptr;                 // +0x24
        m_Wire.sizeB = 0;                         // +0x28
        m_Wire.bufferB = nullptr;                 // +0x2c
        m_Wire.buttons = 0;                       // +0x30
    }
    // FUN_06d9b3f0
    ~CCommonPopUpDialogPacket() override {
        // Retail frees +0x2c FIRST and +0x24 second.
        if (m_Wire.bufferB != nullptr) {   // 06d9b3f9..06d9b403
            ::operator delete(m_Wire.bufferB);
        }
        if (m_Wire.bufferA != nullptr) {   // 06d9b409..06d9b413
            ::operator delete(m_Wire.bufferA);
        }
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06da5de0
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06da5fe0
    PayloadCommonPopUpDialog m_Wire;   // +0x20
};
static_assert(sizeof(CCommonPopUpDialogPacket) == 0x34u, "FLPACKET_COMMON_POP_UP_DIALOG is operator new(0x34)");
static_assert(offsetof(CCommonPopUpDialogPacket, m_Wire) == 0x20u, "COMMON_POP_UP_DIALOG: payload at +0x20");
static_assert(offsetof(CCommonPopUpDialogPacket, m_Wire.bufferB) == 0x2cu, "COMMON_POP_UP_DIALOG: +0x2c");
static_assert(offsetof(CCommonPopUpDialogPacket, m_Wire.bufferA) == 0x24u, "COMMON_POP_UP_DIALOG: +0x24");

// FLPACKET_COMMON_REQUEST_GROUP_POSITIONS -- id 0x10017, registered at 06d9ae4d.
// Factory FUN_06d9b430: operator new(0x2c) + ctor FUN_06d9b470. Vtable .rdata:06db43e8 =
// { 06d9b4a0, 06da6190, 06da62d0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonRequestGroupPositionsPacket : public CDAPacket {
public:
    CCommonRequestGroupPositionsPacket() : CDAPacket(FLPACKET_COMMON_REQUEST_GROUP_POSITIONS) {
        m_Wire.buffer = nullptr;                  // +0x20
        m_Wire.ownsBuffer = 0;                   // +0x28
    }
    // FUN_06d9b4c0
    ~CCommonRequestGroupPositionsPacket() override {
        // +0x28: owns-the-block flag, as in SET_WEAPON_GROUP.
        if (m_Wire.ownsBuffer != 0 &&
            m_Wire.buffer != nullptr) {   // 06d9b4d0
            ::operator delete(m_Wire.buffer);
            m_Wire.buffer = nullptr;
        }
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06da6190
        return RPCEncodeWireBlobBufferFirst(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06da62d0
        return RPCDecodeWireOwnedBuffer(*this, buffer, size, outLength);
    }
    PayloadCommonBuffer m_Wire;   // +0x20
};
static_assert(sizeof(CCommonRequestGroupPositionsPacket) == 0x2cu, "FLPACKET_COMMON_REQUEST_GROUP_POSITIONS is operator new(0x2c)");
static_assert(offsetof(CCommonRequestGroupPositionsPacket, m_Wire) == 0x20u, "COMMON_REQUEST_GROUP_POSITIONS: payload at +0x20");
static_assert(offsetof(CCommonRequestGroupPositionsPacket, m_Wire.ownsBuffer) == 0x28u, "COMMON_REQUEST_GROUP_POSITIONS: +0x28");
static_assert(offsetof(CCommonRequestGroupPositionsPacket, m_Wire.buffer) == 0x20u, "COMMON_REQUEST_GROUP_POSITIONS: +0x20");

// FLPACKET_COMMON_SET_MISSION_LOG -- id 0x10019, registered at 06d9ae63.
// Factory FUN_06d9b4f0: operator new(0x2c) + ctor FUN_06d9b530. Vtable .rdata:06db43f8 =
// { 06d9b560, 06da6190, 06da62d0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonSetMissionLogPacket : public CDAPacket {
public:
    CCommonSetMissionLogPacket() : CDAPacket(FLPACKET_COMMON_SET_MISSION_LOG) {
        m_Wire.buffer = nullptr;                  // +0x20
        m_Wire.ownsBuffer = 0;                   // +0x28
    }
    // FUN_06d9b580
    ~CCommonSetMissionLogPacket() override {
        // +0x28: owns-the-block flag, as in SET_WEAPON_GROUP.
        if (m_Wire.ownsBuffer != 0 &&
            m_Wire.buffer != nullptr) {   // 06d9b590
            ::operator delete(m_Wire.buffer);
            m_Wire.buffer = nullptr;
        }
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06da6190
        return RPCEncodeWireBlobBufferFirst(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06da62d0
        return RPCDecodeWireOwnedBuffer(*this, buffer, size, outLength);
    }
    PayloadCommonBuffer m_Wire;   // +0x20
};
static_assert(sizeof(CCommonSetMissionLogPacket) == 0x2cu, "FLPACKET_COMMON_SET_MISSION_LOG is operator new(0x2c)");
static_assert(offsetof(CCommonSetMissionLogPacket, m_Wire) == 0x20u, "COMMON_SET_MISSION_LOG: payload at +0x20");
static_assert(offsetof(CCommonSetMissionLogPacket, m_Wire.ownsBuffer) == 0x28u, "COMMON_SET_MISSION_LOG: +0x28");
static_assert(offsetof(CCommonSetMissionLogPacket, m_Wire.buffer) == 0x20u, "COMMON_SET_MISSION_LOG: +0x20");

// FLPACKET_COMMON_REQUEST_RANK_LEVEL -- id 0x1001a, registered at 06d9ae79.
// Factory FUN_06d9b670: operator new(0x2c) + ctor FUN_06d9b6b0. Vtable .rdata:06db4418 =
// { 06d9b6e0, 06da6190, 06da62d0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonRequestRankLevelPacket : public CDAPacket {
public:
    CCommonRequestRankLevelPacket() : CDAPacket(FLPACKET_COMMON_REQUEST_RANK_LEVEL) {
        m_Wire.buffer = nullptr;                  // +0x20
        m_Wire.ownsBuffer = 0;                   // +0x28
    }
    // FUN_06d9b700
    ~CCommonRequestRankLevelPacket() override {
        // +0x28: owns-the-block flag, as in SET_WEAPON_GROUP.
        if (m_Wire.ownsBuffer != 0 &&
            m_Wire.buffer != nullptr) {   // 06d9b710
            ::operator delete(m_Wire.buffer);
            m_Wire.buffer = nullptr;
        }
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06da6190
        return RPCEncodeWireBlobBufferFirst(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06da62d0
        return RPCDecodeWireOwnedBuffer(*this, buffer, size, outLength);
    }
    PayloadCommonBuffer m_Wire;   // +0x20
};
static_assert(sizeof(CCommonRequestRankLevelPacket) == 0x2cu, "FLPACKET_COMMON_REQUEST_RANK_LEVEL is operator new(0x2c)");
static_assert(offsetof(CCommonRequestRankLevelPacket, m_Wire) == 0x20u, "COMMON_REQUEST_RANK_LEVEL: payload at +0x20");
static_assert(offsetof(CCommonRequestRankLevelPacket, m_Wire.ownsBuffer) == 0x28u, "COMMON_REQUEST_RANK_LEVEL: +0x28");
static_assert(offsetof(CCommonRequestRankLevelPacket, m_Wire.buffer) == 0x20u, "COMMON_REQUEST_RANK_LEVEL: +0x20");

// FLPACKET_COMMON_SET_INTERFACE_STATE -- id 0x1001c, registered at 06d9ae8f.
// Factory FUN_06d9b5b0: operator new(0x2c) + ctor FUN_06d9b5f0. Vtable .rdata:06db4408 =
// { 06d9b620, 06da6190, 06da62d0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonSetInterfaceStatePacket : public CDAPacket {
public:
    CCommonSetInterfaceStatePacket() : CDAPacket(FLPACKET_COMMON_SET_INTERFACE_STATE) {
        m_Wire.buffer = nullptr;                  // +0x20
        m_Wire.ownsBuffer = 0;                   // +0x28
    }
    // FUN_06d9b640
    ~CCommonSetInterfaceStatePacket() override {
        // +0x28: owns-the-block flag, as in SET_WEAPON_GROUP.
        if (m_Wire.ownsBuffer != 0 &&
            m_Wire.buffer != nullptr) {   // 06d9b650
            ::operator delete(m_Wire.buffer);
            m_Wire.buffer = nullptr;
        }
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06da6190
        return RPCEncodeWireBlobBufferFirst(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06da62d0
        return RPCDecodeWireOwnedBuffer(*this, buffer, size, outLength);
    }
    PayloadCommonBuffer m_Wire;   // +0x20
};
static_assert(sizeof(CCommonSetInterfaceStatePacket) == 0x2cu, "FLPACKET_COMMON_SET_INTERFACE_STATE is operator new(0x2c)");
static_assert(offsetof(CCommonSetInterfaceStatePacket, m_Wire) == 0x20u, "COMMON_SET_INTERFACE_STATE: payload at +0x20");
static_assert(offsetof(CCommonSetInterfaceStatePacket, m_Wire.ownsBuffer) == 0x28u, "COMMON_SET_INTERFACE_STATE: +0x28");
static_assert(offsetof(CCommonSetInterfaceStatePacket, m_Wire.buffer) == 0x20u, "COMMON_SET_INTERFACE_STATE: +0x20");

// FLPACKET_COMMON_TRACTOROBJECTS -- id 0x1001d, registered at 06d9aea5.
// Factory FUN_06d9bb80: operator new(0x38) + ctor FUN_06d9bbc0. Vtable .rdata:06db44b8 =
// { 06d9bc00, 06da7a00, 06da7b90, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonTractorObjectsPacket : public CDAPacket {
public:
    CCommonTractorObjectsPacket() : CDAPacket(FLPACKET_COMMON_TRACTOROBJECTS) {
        m_Wire.objectID = 0;                      // +0x20
        m_Wire.tractorEquipID = 0;                // +0x24
        m_Wire.targetIDs.AllocPad = 0; // +0x28; byte copied from an uninitialised stack slot
        m_Wire.targetIDs.Begin = nullptr;         // +0x2c
        m_Wire.targetIDs.End = nullptr;           // +0x30
        m_Wire.targetIDs.Cap = nullptr;           // +0x34
    }
    // FUN_06d9bc20
    ~CCommonTractorObjectsPacket() override {
        // No test: free, then the three vector dwords cleared.
        ::operator delete(m_Wire.targetIDs.Begin);
        m_Wire.targetIDs.Begin = nullptr;
        m_Wire.targetIDs.End = nullptr;
        m_Wire.targetIDs.Cap = nullptr;
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06da7a00
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06da7b90
    PayloadCommonTractorObjects m_Wire;   // +0x20
};
static_assert(sizeof(CCommonTractorObjectsPacket) == 0x38u, "FLPACKET_COMMON_TRACTOROBJECTS is operator new(0x38)");
static_assert(offsetof(CCommonTractorObjectsPacket, m_Wire) == 0x20u, "COMMON_TRACTOROBJECTS: payload at +0x20");
static_assert(offsetof(CCommonTractorObjectsPacket, m_Wire.targetIDs.Begin) == 0x2cu, "COMMON_TRACTOROBJECTS: +0x2c");
static_assert(offsetof(CCommonTractorObjectsPacket, m_Wire.targetIDs.End) == 0x30u, "COMMON_TRACTOROBJECTS: +0x30");
static_assert(offsetof(CCommonTractorObjectsPacket, m_Wire.targetIDs.Cap) == 0x34u, "COMMON_TRACTOROBJECTS: +0x34");

// ===========================================================================
// Channel 2 -- the classes registered by FUN_06d9bc80, in its registration order.
// ===========================================================================

// FLPACKET_SERVER_CONNECTRESPONSE -- id 0x20001, registered at 06d9bc8d.
// Factory FUN_06d9c7b0: operator new(0x24) + ctor FUN_06d9c7f0. Vtable .rdata:06db4fec =
// { 06d9af50, 06db0310, 06db03f0, 06da8240 }.
class CServerConnectResponsePacket : public CDAPacket {
public:
    CServerConnectResponsePacket() : CDAPacket(FLPACKET_SERVER_CONNECTRESPONSE) {
        m_Wire.clientID = 0;                      // +0x20
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0310
        return RPCEncodeWireDword(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06db03f0
        return RPCDecodeWireDword(*this, buffer, size, outLength);
    }
    void Dump(std::ostream& out) const override;   // 06da8240
    PayloadServerConnectResponse m_Wire;   // +0x20
};
static_assert(sizeof(CServerConnectResponsePacket) == 0x24u, "FLPACKET_SERVER_CONNECTRESPONSE is operator new(0x24)");
static_assert(offsetof(CServerConnectResponsePacket, m_Wire) == 0x20u, "SERVER_CONNECTRESPONSE: payload at +0x20");

// FLPACKET_SERVER_LOGINRESPONSE -- id 0x20002, registered at 06d9bca3.
// Factory FUN_06d9c820: operator new(0x24) + ctor FUN_06d9c860. Vtable .rdata:06db4ffc =
// { 06d9af50, 06da82e0, 06da83c0, 06da84a0 }.
class CServerLoginResponsePacket : public CDAPacket {
public:
    CServerLoginResponsePacket() : CDAPacket(FLPACKET_SERVER_LOGINRESPONSE) {
        m_Wire.Field_0x00 = 0;                    // +0x20
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06da82e0
        return RPCEncodeWireByte(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06da83c0
        return RPCDecodeWireByte(*this, buffer, size, outLength);
    }
    void Dump(std::ostream& out) const override;   // 06da84a0
    PayloadServerByte m_Wire;   // +0x20
};
static_assert(sizeof(CServerLoginResponsePacket) == 0x24u, "FLPACKET_SERVER_LOGINRESPONSE is operator new(0x24)");
static_assert(offsetof(CServerLoginResponsePacket, m_Wire) == 0x20u, "SERVER_LOGINRESPONSE: payload at +0x20");

// FLPACKET_SERVER_DAMAGEOBJECT -- id 0x20005, registered at 06d9bcb9.
// Factory FUN_06d9c890: operator new(0x40) + ctor FUN_06d9c8d0. Vtable .rdata:06db3cb0 =
// { 06d909b0, 06d90480, 06d906c0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CDAPDamageSpaceObj : public CDAPacket {
public:
    CDAPDamageSpaceObj() : CDAPacket(FLPACKET_SERVER_DAMAGEOBJECT) {
    }
    // FUN_06d90230
    ~CDAPDamageSpaceObj() override {
        // Retail inlines the DamageList destructor here; the payload holds Common.dll's
        // DamageList itself, whose destructor runs after this body.
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06d90480
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06d906c0
    PayloadServerDamageObject m_Wire;   // +0x20; objectID is left alone, as retail's ctor does
};
static_assert(sizeof(CDAPDamageSpaceObj) == 0x20u + sizeof(PayloadServerDamageObject),
              "FLPACKET_SERVER_DAMAGEOBJECT: the payload member starts at +0x20");

// FLPACKET_SERVER_DESTROYOBJECT -- id 0x20006, registered at 06d9bccf.
// Factory FUN_06d9cac0: operator new(0x28) + ctor FUN_06d9cb00. Vtable .rdata:06db503c =
// { 06d9af50, 06dab0e0, 06daf230, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerDestroyObjectPacket : public CDAPacket {
public:
    CServerDestroyObjectPacket() : CDAPacket(FLPACKET_SERVER_DESTROYOBJECT) {
        m_Wire.objectID = 0;                      // +0x20
        m_Wire.destroyType = 0;                   // +0x24
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06dab0e0
        return RPCEncodeWireDwordByte(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06daf230
        return RPCDecodeWireDwordByte(*this, buffer, size, outLength);
    }
    PayloadServerDestroyObject m_Wire;   // +0x20
};
static_assert(sizeof(CServerDestroyObjectPacket) == 0x28u, "FLPACKET_SERVER_DESTROYOBJECT is operator new(0x28)");
static_assert(offsetof(CServerDestroyObjectPacket, m_Wire) == 0x20u, "SERVER_DESTROYOBJECT: payload at +0x20");

// FLPACKET_SERVER_CREATESHIP -- id 0x20004, registered at 06d9bce5.
// Factory FUN_06d9cc20: operator new(0xec) + ctor FUN_06d9cc60. Vtable .rdata:06db3fc4 =
// { 06d98640, 06d97d20, 06d98250, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerCreateShipPacket : public CRPCCreateObjectPacket {
public:
    // FUN_06d9cc60. m_Wire.header is built first, by RPCCreateObjectWire's constructors
    // (the head, then COMMON.DLL's std::list<CollisionGroupDesc> ctor at +0x74 and
    // DamageList ctor at +0x80); the body is the tail.
    CServerCreateShipPacket() : CRPCCreateObjectPacket(FLPACKET_SERVER_CREATESHIP) {
        m_Wire.usingTradelane = 0;         // byte +0x9c
        m_Wire.velXBits = 0;                // +0xa0
        m_Wire.velY = 0.0f;                 // +0xa4 (integer 0 == +0.0f)
        m_Wire.velZ = 0.0f;                 // +0xa8
        m_Wire.angVelXBits = 0;             // +0xac
        m_Wire.angVelY = 0.0f;              // +0xb0
        m_Wire.angVelZ = 0.0f;              // +0xb4
        m_Wire.throttle = 0.0f;             // +0xb8
        m_Wire.ownerPlayer = 0;             // +0xbc
        m_Wire.groupNameID = 0;             // word +0xc0
        m_Wire.reputationRank = 0;          // byte +0xc2
        m_Wire.groupID = 0;                 // word +0xc4
        m_Wire.nameASize = 0;               // +0xc8
        m_Wire.nameABuffer = nullptr;       // +0xcc
        m_Wire.nameBSize = 0;               // +0xd0
        m_Wire.nameBBuffer = nullptr;       // +0xd4
        m_Wire.displayNameLength = 0;       // +0xd8
        m_Wire.displayName = nullptr;       // +0xdc
        m_Wire.affiliation = 0;             // +0xe0
        m_Wire.attitude = 0.0f;             // +0xe4
        m_Wire.markedBy = 0;               // byte +0xe8
    }
    // FUN_06d97b90
    ~CServerCreateShipPacket() override {
        if (m_Wire.displayName != nullptr) {                     // 06d97bab..06d97bc3 (+0xdc)
            ::operator delete(m_Wire.displayName);
            m_Wire.displayName = nullptr;
        }
        if (m_Wire.nameBBuffer != nullptr) {                     // 06d97bd1..06d97bdc (+0xd4)
            ::operator delete(m_Wire.nameBBuffer);
        }
        if (m_Wire.nameABuffer != nullptr) {                     // 06d97be4..06d97bef (+0xcc)
            ::operator delete(m_Wire.nameABuffer);
        }
        // 06d97bf9 stores the abstract base vptr 06db3fb4; m_Wire.header's destructor and
        // ~CDAPacket follow.
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06d97d20
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06d98250
    PayloadServerCreateShip m_Wire;   // +0x20; retail's class is operator new(0xec)
};
static_assert(sizeof(CServerCreateShipPacket) == 0x20u + sizeof(PayloadServerCreateShip),
              "FLPACKET_SERVER_CREATESHIP: the payload member starts at +0x20");

// FLPACKET_SERVER_REQUEST_RETURNED -- id 0x20044, registered at 06d9bcfb.
// Factory FUN_06d9d3d0: operator new(0x28) + ctor FUN_06d9d410. Vtable .rdata:06db50cc =
// { 06d9af50, 06daa820, 06daa990, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerRequestReturnedPacket : public CDAPacket {
public:
    CServerRequestReturnedPacket() : CDAPacket(FLPACKET_SERVER_REQUEST_RETURNED) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06daa820
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06daa990
    PayloadServerRequestReturned m_Wire;   // +0x20
};
static_assert(sizeof(CServerRequestReturnedPacket) == 0x28u, "FLPACKET_SERVER_REQUEST_RETURNED is operator new(0x28)");
static_assert(offsetof(CServerRequestReturnedPacket, m_Wire) == 0x20u, "SERVER_REQUEST_RETURNED: payload at +0x20");

// FLPACKET_SERVER_CHARACTERINFO -- id 0x20003, registered at 06d9bd11.
// Factory FUN_06d9d4b0: operator new(0x30) + ctor FUN_06d9d4f0. Vtable .rdata:06db3dc4 =
// { 06d95b70, 06d949d0, 06d934d0, 06d93310 }.
class CDAPCharacterInfo : public CDAPacket {
public:
    CDAPCharacterInfo() : CDAPacket(FLPACKET_SERVER_CHARACTERINFO) {
        RPCPacketBuildListSentinel(&m_Wire.records, 0x0cu);   // operator new(0xc), m_Head
    }
    // FUN_06d93350
    ~CDAPCharacterInfo() override {
        // Every record first (two id blocks, the collision list, the equipment handle, the
        // two strings, the record), then the nodes through FUN_06d901f0 and the sentinel.
        m_Wire.records.Release();
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06d949d0
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06d934d0
    void Dump(std::ostream& out) const override;   // 06d93310
    PayloadServerCharacterInfo m_Wire;   // +0x20
};
static_assert(sizeof(CDAPCharacterInfo) == 0x30u, "FLPACKET_SERVER_CHARACTERINFO is operator new(0x30)");
static_assert(offsetof(CDAPCharacterInfo, m_Wire) == 0x20u, "SERVER_CHARACTERINFO: payload at +0x20");
static_assert(offsetof(CDAPCharacterInfo, m_Wire.records) == 0x24u, "SERVER_CHARACTERINFO: +0x24");

// FLPACKET_SERVER_LAUNCH -- id 0x20007, registered at 06d9bd27.
// Factory FUN_06d9d570: operator new(0x48) + ctor FUN_06d9d5b0. Vtable .rdata:06db50ec =
// { 06d9af50, 06daab40, 06daad40, 06daaee0 }.
class CServerLaunchPacket : public CDAPacket {
public:
    CServerLaunchPacket() : CDAPacket(FLPACKET_SERVER_LAUNCH) {
        m_Wire.position.x = 0.0f;                 // +0x2c
        m_Wire.position.y = 0.0f;                 // +0x30
        m_Wire.position.z = 0.0f;                 // +0x34
        m_Wire.orientation.w = 1.0f;              // +0x38
        m_Wire.orientation.x = 0.0f;              // +0x3c
        m_Wire.orientation.y = 0.0f;              // +0x40
        m_Wire.orientation.z = 0.0f;              // +0x44
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06daab40
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06daad40
    void Dump(std::ostream& out) const override;   // 06daaee0
    PayloadServerLaunch m_Wire;   // +0x20
};
static_assert(sizeof(CServerLaunchPacket) == 0x48u, "FLPACKET_SERVER_LAUNCH is operator new(0x48)");
static_assert(offsetof(CServerLaunchPacket, m_Wire) == 0x20u, "SERVER_LAUNCH: payload at +0x20");

// FLPACKET_SERVER_CHARSELECTVERIFIED -- id 0x20008, registered at 06d9bd3d.
// Factory FUN_06d9db50: operator new(0x30) + ctor FUN_06d9db90. Vtable .rdata:06db517c =
// { 06d9af50, 06dabdf0, 06dabf10, 06dac020 }.
class CServerCharSelectVerifiedPacket : public CDAPacket {
public:
    CServerCharSelectVerifiedPacket() : CDAPacket(FLPACKET_SERVER_CHARSELECTVERIFIED) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06dabdf0
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06dabf10
    void Dump(std::ostream& out) const override;   // 06dac020
    PayloadServerCharSelectVerified m_Wire;   // +0x20
};
static_assert(sizeof(CServerCharSelectVerifiedPacket) == 0x30u, "FLPACKET_SERVER_CHARSELECTVERIFIED is operator new(0x30)");
static_assert(offsetof(CServerCharSelectVerifiedPacket, m_Wire) == 0x20u, "SERVER_CHARSELECTVERIFIED: payload at +0x20");

// FLPACKET_SERVER_ACTIVATEOBJECT -- id 0x2000a, registered at 06d9bd53.
// Factory FUN_06d9ca50: operator new(0x2c) + ctor FUN_06d9ca90. Vtable .rdata:06db502c =
// { 06d9af50, 06da8e30, 06da8f80, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerActivateObjectPacket : public CDAPacket {
public:
    CServerActivateObjectPacket() : CDAPacket(FLPACKET_SERVER_ACTIVATEOBJECT) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06da8e30
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06da8f80
    PayloadServerActivateObject m_Wire;   // +0x20
};
static_assert(sizeof(CServerActivateObjectPacket) == 0x2cu, "FLPACKET_SERVER_ACTIVATEOBJECT is operator new(0x2c)");
static_assert(offsetof(CServerActivateObjectPacket, m_Wire) == 0x20u, "SERVER_ACTIVATEOBJECT: payload at +0x20");

// FLPACKET_SERVER_LAND -- id 0x2000b, registered at 06d9bd69.
// Factory FUN_06d9d440: operator new(0x2c) + ctor FUN_06d9d480. Vtable .rdata:06db50dc =
// { 06d9af50, 06db0160, 06da6e40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerLandPacket : public CDAPacket {
public:
    CServerLandPacket() : CDAPacket(FLPACKET_SERVER_LAND) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0160
        return RPCEncodeWireThreeDwords(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06da6e40
        return RPCDecodeWireThreeDwords(*this, buffer, size, outLength);
    }
    ServerLandInfo m_Wire;   // +0x20
};
static_assert(sizeof(CServerLandPacket) == 0x2cu, "FLPACKET_SERVER_LAND is operator new(0x2c)");
static_assert(offsetof(CServerLandPacket, m_Wire) == 0x20u, "SERVER_LAND: payload at +0x20");

// FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST -- id 0x2000e, registered at 06d9bd7f.
// Factory FUN_06d9dd10: operator new(0x24) + ctor FUN_06d9dd50. Vtable .rdata:06db51ac =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerGFCompleteNewsBroadcastListPacket : public CDAPacket {
public:
    CServerGFCompleteNewsBroadcastListPacket() : CDAPacket(FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0310
        return RPCEncodeWireDword(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06db03f0
        return RPCDecodeWireDword(*this, buffer, size, outLength);
    }
    PayloadServerDword m_Wire;   // +0x20
};
static_assert(sizeof(CServerGFCompleteNewsBroadcastListPacket) == 0x24u, "FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST is operator new(0x24)");
static_assert(offsetof(CServerGFCompleteNewsBroadcastListPacket, m_Wire) == 0x20u, "SERVER_GFCOMPLETENEWSBROADCASTLIST: payload at +0x20");

// FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST -- id 0x20010, registered at 06d9bd95.
// Factory FUN_06d9dca0: operator new(0x24) + ctor FUN_06d9dce0. Vtable .rdata:06db519c =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerGFCompleteMissionComputerListPacket : public CDAPacket {
public:
    CServerGFCompleteMissionComputerListPacket() : CDAPacket(FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0310
        return RPCEncodeWireDword(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06db03f0
        return RPCDecodeWireDword(*this, buffer, size, outLength);
    }
    PayloadServerDword m_Wire;   // +0x20
};
static_assert(sizeof(CServerGFCompleteMissionComputerListPacket) == 0x24u, "FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST is operator new(0x24)");
static_assert(offsetof(CServerGFCompleteMissionComputerListPacket, m_Wire) == 0x20u, "SERVER_GFCOMPLETEMISSIONCOMPUTERLIST: payload at +0x20");

// FLPACKET_SERVER_GFCOMPLETECHARLIST -- id 0x2000f, registered at 06d9bdab.
// Factory FUN_06d9dc30: operator new(0x24) + ctor FUN_06d9dc70. Vtable .rdata:06db518c =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerGFCompleteCharListPacket : public CDAPacket {
public:
    CServerGFCompleteCharListPacket() : CDAPacket(FLPACKET_SERVER_GFCOMPLETECHARLIST) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0310
        return RPCEncodeWireDword(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06db03f0
        return RPCDecodeWireDword(*this, buffer, size, outLength);
    }
    PayloadServerDword m_Wire;   // +0x20
};
static_assert(sizeof(CServerGFCompleteCharListPacket) == 0x24u, "FLPACKET_SERVER_GFCOMPLETECHARLIST is operator new(0x24)");
static_assert(offsetof(CServerGFCompleteCharListPacket, m_Wire) == 0x20u, "SERVER_GFCOMPLETECHARLIST: payload at +0x20");

// FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST -- id 0x20011, registered at 06d9bdc1.
// Factory FUN_06d9dd80: operator new(0x24) + ctor FUN_06d9ddc0. Vtable .rdata:06db51bc =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerGFCompleteScriptBehaviorListPacket : public CDAPacket {
public:
    CServerGFCompleteScriptBehaviorListPacket() : CDAPacket(FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0310
        return RPCEncodeWireDword(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06db03f0
        return RPCDecodeWireDword(*this, buffer, size, outLength);
    }
    PayloadServerDword m_Wire;   // +0x20
};
static_assert(sizeof(CServerGFCompleteScriptBehaviorListPacket) == 0x24u, "FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST is operator new(0x24)");
static_assert(offsetof(CServerGFCompleteScriptBehaviorListPacket, m_Wire) == 0x20u, "SERVER_GFCOMPLETESCRIPTBEHAVIORLIST: payload at +0x20");

// FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST -- id 0x20013, registered at 06d9bdd7.
// Factory FUN_06d9ddf0: operator new(0x24) + ctor FUN_06d9de30. Vtable .rdata:06db51cc =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerGFCompleteAmbientScriptListPacket : public CDAPacket {
public:
    CServerGFCompleteAmbientScriptListPacket() : CDAPacket(FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0310
        return RPCEncodeWireDword(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06db03f0
        return RPCDecodeWireDword(*this, buffer, size, outLength);
    }
    PayloadServerDword m_Wire;   // +0x20
};
static_assert(sizeof(CServerGFCompleteAmbientScriptListPacket) == 0x24u, "FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST is operator new(0x24)");
static_assert(offsetof(CServerGFCompleteAmbientScriptListPacket, m_Wire) == 0x20u, "SERVER_GFCOMPLETEAMBIENTSCRIPTLIST: payload at +0x20");

// FLPACKET_SERVER_SYSTEM_SWITCH_OUT -- id 0x20021, registered at 06d9bded.
// Factory FUN_06d9cb30: operator new(0x28) + ctor FUN_06d9cb70. Vtable .rdata:06db504c =
// { 06d9af50, 06da9110, 06d95d40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSystemSwitchOutPacket : public CDAPacket {
public:
    CServerSystemSwitchOutPacket() : CDAPacket(FLPACKET_SERVER_SYSTEM_SWITCH_OUT) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06da9110
        return RPCEncodeWireDwordPair(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06d95d40
        return RPCDecodeWireDwordPair(*this, buffer, size, outLength);
    }
    ServerSystemSwitchOutInfo m_Wire;   // +0x20
};
static_assert(sizeof(CServerSystemSwitchOutPacket) == 0x28u, "FLPACKET_SERVER_SYSTEM_SWITCH_OUT is operator new(0x28)");
static_assert(offsetof(CServerSystemSwitchOutPacket, m_Wire) == 0x20u, "SERVER_SYSTEM_SWITCH_OUT: payload at +0x20");

// FLPACKET_SERVER_SYSTEM_SWITCH_IN -- id 0x20022, registered at 06d9be03.
// Factory FUN_06d9cba0: operator new(0x44) + ctor FUN_06d9cbe0. Vtable .rdata:06db505c =
// { 06d9af50, 06da9260, 06da9430, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSystemSwitchInPacket : public CDAPacket {
public:
    CServerSystemSwitchInPacket() : CDAPacket(FLPACKET_SERVER_SYSTEM_SWITCH_IN) {
        m_Wire.position.x = 0.0f;                 // +0x28
        m_Wire.position.y = 0.0f;                 // +0x2c
        m_Wire.position.z = 0.0f;                 // +0x30
        m_Wire.orientation.w = 1.0f;              // +0x34
        m_Wire.orientation.x = 0.0f;              // +0x38
        m_Wire.orientation.y = 0.0f;              // +0x3c
        m_Wire.orientation.z = 0.0f;              // +0x40
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06da9260
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06da9430
    PayloadServerSystemSwitchIn m_Wire;   // +0x20
};
static_assert(sizeof(CServerSystemSwitchInPacket) == 0x44u, "FLPACKET_SERVER_SYSTEM_SWITCH_IN is operator new(0x44)");
static_assert(offsetof(CServerSystemSwitchInPacket, m_Wire) == 0x20u, "SERVER_SYSTEM_SWITCH_IN: payload at +0x20");

// FLPACKET_SERVER_SETSHIPARCH -- id 0x20023, registered at 06d9be19.
// Factory FUN_06d9c740: operator new(0x24) + ctor FUN_06d9c780. Vtable .rdata:06db4fdc =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetShipArchPacket : public CDAPacket {
public:
    CServerSetShipArchPacket() : CDAPacket(FLPACKET_SERVER_SETSHIPARCH) {
        m_Wire.Field_0x00 = 0;                    // +0x20
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0310
        return RPCEncodeWireDword(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06db03f0
        return RPCDecodeWireDword(*this, buffer, size, outLength);
    }
    PayloadServerDword m_Wire;   // +0x20
};
static_assert(sizeof(CServerSetShipArchPacket) == 0x24u, "FLPACKET_SERVER_SETSHIPARCH is operator new(0x24)");
static_assert(offsetof(CServerSetShipArchPacket, m_Wire) == 0x20u, "SERVER_SETSHIPARCH: payload at +0x20");

// FLPACKET_SERVER_SETEQUIPMENT -- id 0x20024, registered at 06d9be2f.
// Factory FUN_06d9c660: operator new(0x24) + ctor FUN_06d9c6a0. Vtable .rdata:06db3cf0 =
// { 06d91320, 06d916a0, 06d95bf0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetEquipmentPacket : public CRPCEquipListPacket {
public:
    CServerSetEquipmentPacket() : CRPCEquipListPacket(FLPACKET_SERVER_SETEQUIPMENT) {
        m_EquipHandle = nullptr;                  // +0x20
    }
    // FUN_06d91310
    ~CServerSetEquipmentPacket() override {
        // Own vptr store, then JMP FUN_06da21d0 -- ~CRPCEquipListPacket.
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06d916a0
        return EncodeWireEquipList(bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06d95bf0
        return DecodeWireEquipList(buffer, size, outLength);
    }
};
static_assert(sizeof(CServerSetEquipmentPacket) == 0x24u, "FLPACKET_SERVER_SETEQUIPMENT is operator new(0x24)");

// FLPACKET_SERVER_SETCARGO -- id 0x20025, registered at 06d9be45.
// Factory FUN_06d9c6d0: operator new(0x24) + ctor FUN_06d9c710. Vtable .rdata:06db3d10 =
// { 06d91680, 06d916a0, 06d95bf0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetCargoPacket : public CRPCEquipListPacket {
public:
    CServerSetCargoPacket() : CRPCEquipListPacket(FLPACKET_SERVER_SETCARGO) {
        m_EquipHandle = nullptr;                  // +0x20
    }
    // FUN_06d91670
    ~CServerSetCargoPacket() override {
        // Own vptr store, then JMP FUN_06da21d0 -- ~CRPCEquipListPacket.
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06d916a0
        return EncodeWireEquipList(bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06d95bf0
        return DecodeWireEquipList(buffer, size, outLength);
    }
};
static_assert(sizeof(CServerSetCargoPacket) == 0x24u, "FLPACKET_SERVER_SETCARGO is operator new(0x24)");

// FLPACKET_SERVER_REQUESTCREATESHIPRESP -- id 0x20027, registered at 06d9be5b.
// Factory FUN_06d9c5f0: operator new(0x28) + ctor FUN_06d9c630. Vtable .rdata:06db4fcc =
// { 06d9af50, 06da7fe0, 06da8100, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerRequestCreateShipRespPacket : public CDAPacket {
public:
    CServerRequestCreateShipRespPacket() : CDAPacket(FLPACKET_SERVER_REQUESTCREATESHIPRESP) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06da7fe0
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06da8100
    PayloadServerRequestCreateShipResp m_Wire;   // +0x20
};
static_assert(sizeof(CServerRequestCreateShipRespPacket) == 0x28u, "FLPACKET_SERVER_REQUESTCREATESHIPRESP is operator new(0x28)");
static_assert(offsetof(CServerRequestCreateShipRespPacket, m_Wire) == 0x20u, "SERVER_REQUESTCREATESHIPRESP: payload at +0x20");

// FLPACKET_SERVER_SETSTARTROOM -- id 0x2000d, registered at 06d9be71.
// Factory FUN_06d9de60: operator new(0x28) + ctor FUN_06d9dea0. Vtable .rdata:06db51dc =
// { 06d9af50, 06da9110, 06d95d40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetStartRoomPacket : public CDAPacket {
public:
    CServerSetStartRoomPacket() : CDAPacket(FLPACKET_SERVER_SETSTARTROOM) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06da9110
        return RPCEncodeWireDwordPair(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06d95d40
        return RPCDecodeWireDwordPair(*this, buffer, size, outLength);
    }
    PayloadServerDwordPair m_Wire;   // +0x20
};
static_assert(sizeof(CServerSetStartRoomPacket) == 0x28u, "FLPACKET_SERVER_SETSTARTROOM is operator new(0x28)");
static_assert(offsetof(CServerSetStartRoomPacket, m_Wire) == 0x20u, "SERVER_SETSTARTROOM: payload at +0x20");

// FLPACKET_SERVER_GFDESTROYCHARACTER -- id 0x20015, registered at 06d9be87.
// Factory FUN_06d9ded0: operator new(0x28) + ctor FUN_06d9df10. Vtable .rdata:06db51ec =
// { 06d9af50, 06da9110, 06d95d40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerGFDestroyCharacterPacket : public CDAPacket {
public:
    CServerGFDestroyCharacterPacket() : CDAPacket(FLPACKET_SERVER_GFDESTROYCHARACTER) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06da9110
        return RPCEncodeWireDwordPair(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06d95d40
        return RPCDecodeWireDwordPair(*this, buffer, size, outLength);
    }
    PayloadServerDwordPair m_Wire;   // +0x20
};
static_assert(sizeof(CServerGFDestroyCharacterPacket) == 0x28u, "FLPACKET_SERVER_GFDESTROYCHARACTER is operator new(0x28)");
static_assert(offsetof(CServerGFDestroyCharacterPacket, m_Wire) == 0x20u, "SERVER_GFDESTROYCHARACTER: payload at +0x20");

// FLPACKET_SERVER_GFDESTROYNEWSBROADCAST -- id 0x20014, registered at 06d9be9d.
// Factory FUN_06d9dfb0: operator new(0x28) + ctor FUN_06d9dff0. Vtable .rdata:06db520c =
// { 06d9af50, 06da9110, 06d95d40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerGFDestroyNewsBroadcastPacket : public CDAPacket {
public:
    CServerGFDestroyNewsBroadcastPacket() : CDAPacket(FLPACKET_SERVER_GFDESTROYNEWSBROADCAST) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06da9110
        return RPCEncodeWireDwordPair(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06d95d40
        return RPCDecodeWireDwordPair(*this, buffer, size, outLength);
    }
    PayloadServerDwordPair m_Wire;   // +0x20
};
static_assert(sizeof(CServerGFDestroyNewsBroadcastPacket) == 0x28u, "FLPACKET_SERVER_GFDESTROYNEWSBROADCAST is operator new(0x28)");
static_assert(offsetof(CServerGFDestroyNewsBroadcastPacket, m_Wire) == 0x20u, "SERVER_GFDESTROYNEWSBROADCAST: payload at +0x20");

// FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER -- id 0x20016, registered at 06d9beb3.
// Factory FUN_06d9df40: operator new(0x28) + ctor FUN_06d9df80. Vtable .rdata:06db51fc =
// { 06d9af50, 06da9110, 06d95d40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerGFDestroyMissionComputerPacket : public CDAPacket {
public:
    CServerGFDestroyMissionComputerPacket() : CDAPacket(FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06da9110
        return RPCEncodeWireDwordPair(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06d95d40
        return RPCDecodeWireDwordPair(*this, buffer, size, outLength);
    }
    PayloadServerDwordPair m_Wire;   // +0x20
};
static_assert(sizeof(CServerGFDestroyMissionComputerPacket) == 0x28u, "FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER is operator new(0x28)");
static_assert(offsetof(CServerGFDestroyMissionComputerPacket, m_Wire) == 0x20u, "SERVER_GFDESTROYMISSIONCOMPUTER: payload at +0x20");

// FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR -- id 0x20017, registered at 06d9bec9.
// Factory FUN_06d9e020: operator new(0x28) + ctor FUN_06d9e060. Vtable .rdata:06db521c =
// { 06d9af50, 06da9110, 06d95d40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerGFDestroyScriptBehaviorPacket : public CDAPacket {
public:
    CServerGFDestroyScriptBehaviorPacket() : CDAPacket(FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06da9110
        return RPCEncodeWireDwordPair(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06d95d40
        return RPCDecodeWireDwordPair(*this, buffer, size, outLength);
    }
    PayloadServerDwordPair m_Wire;   // +0x20
};
static_assert(sizeof(CServerGFDestroyScriptBehaviorPacket) == 0x28u, "FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR is operator new(0x28)");
static_assert(offsetof(CServerGFDestroyScriptBehaviorPacket, m_Wire) == 0x20u, "SERVER_GFDESTROYSCRIPTBEHAVIOR: payload at +0x20");

// FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT -- id 0x20019, registered at 06d9bedf.
// Factory FUN_06d9e090: operator new(0x28) + ctor FUN_06d9e0d0. Vtable .rdata:06db522c =
// { 06d9af50, 06da9110, 06d95d40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerGFDestroyAmbientScriptPacket : public CDAPacket {
public:
    CServerGFDestroyAmbientScriptPacket() : CDAPacket(FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06da9110
        return RPCEncodeWireDwordPair(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06d95d40
        return RPCDecodeWireDwordPair(*this, buffer, size, outLength);
    }
    PayloadServerDwordPair m_Wire;   // +0x20
};
static_assert(sizeof(CServerGFDestroyAmbientScriptPacket) == 0x28u, "FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT is operator new(0x28)");
static_assert(offsetof(CServerGFDestroyAmbientScriptPacket, m_Wire) == 0x20u, "SERVER_GFDESTROYAMBIENTSCRIPT: payload at +0x20");

// FLPACKET_SERVER_GFSCRIPTBEHAVIOR -- id 0x2001a, registered at 06d9bef5.
// Factory FUN_06d9e100: operator new(0x28) + ctor FUN_06d9e140. Vtable .rdata:06db3f24 =
// { 06d976e0, 06d97570, 06d978f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerGFScriptBehaviorPacket : public CDAPacket {
public:
    CServerGFScriptBehaviorPacket() : CDAPacket(FLPACKET_SERVER_GFSCRIPTBEHAVIOR) {
        m_Wire.size = 0;                          // +0x20
        m_Wire.buffer = nullptr;                  // +0x24
    }
    // FUN_06d97540
    ~CServerGFScriptBehaviorPacket() override {
        if (m_Wire.buffer != nullptr) {   // 06d97543..06d97551
            ::operator delete(m_Wire.buffer);
        }
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06d97570
        return RPCEncodeWireBlobSizeFirst(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06d978f0
        return RPCDecodeWireBlobSizeFirst(*this, buffer, size, outLength);
    }
    PayloadServerBlob m_Wire;   // +0x20
};
static_assert(sizeof(CServerGFScriptBehaviorPacket) == 0x28u, "FLPACKET_SERVER_GFSCRIPTBEHAVIOR is operator new(0x28)");
static_assert(offsetof(CServerGFScriptBehaviorPacket, m_Wire) == 0x20u, "SERVER_GFSCRIPTBEHAVIOR: payload at +0x20");
static_assert(offsetof(CServerGFScriptBehaviorPacket, m_Wire.buffer) == 0x24u, "SERVER_GFSCRIPTBEHAVIOR: +0x24");

// FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT -- id 0x2001f, registered at 06d9bf0b.
// Factory FUN_06d9e250: operator new(0x28) + ctor FUN_06d9e290. Vtable .rdata:06db3f44 =
// { 06d978a0, 06da6190, 06d97730, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerGFUpdateAmbientScriptPacket : public CDAPacket {
public:
    CServerGFUpdateAmbientScriptPacket() : CDAPacket(FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT) {
        m_Wire.buffer = nullptr;                  // +0x20
        m_Wire.size = 0;                          // +0x24
    }
    // FUN_06d97700
    ~CServerGFUpdateAmbientScriptPacket() override {
        if (m_Wire.buffer != nullptr) {   // 06d97703..06d97711
            ::operator delete(m_Wire.buffer);
        }
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06da6190
        return RPCEncodeWireBlobBufferFirst(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06d97730
    PayloadServerBlobReversed m_Wire;   // +0x20
};
static_assert(sizeof(CServerGFUpdateAmbientScriptPacket) == 0x28u, "FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT is operator new(0x28)");
static_assert(offsetof(CServerGFUpdateAmbientScriptPacket, m_Wire) == 0x20u, "SERVER_GFUPDATEAMBIENTSCRIPT: payload at +0x20");
static_assert(offsetof(CServerGFUpdateAmbientScriptPacket, m_Wire.buffer) == 0x20u, "SERVER_GFUPDATEAMBIENTSCRIPT: +0x20");

// FLPACKET_SERVER_MISSIONSAVEA -- id 0x2005b, registered at 06d9bf21.
// Factory FUN_06d9f090: operator new(0x24) + ctor FUN_06d9f0d0. Vtable .rdata:06db536c =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerMissionSaveAPacket : public CDAPacket {
public:
    CServerMissionSaveAPacket() : CDAPacket(FLPACKET_SERVER_MISSIONSAVEA) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0310
        return RPCEncodeWireDword(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06db03f0
        return RPCDecodeWireDword(*this, buffer, size, outLength);
    }
    PayloadServerDword m_Wire;   // +0x20
};
static_assert(sizeof(CServerMissionSaveAPacket) == 0x24u, "FLPACKET_SERVER_MISSIONSAVEA is operator new(0x24)");
static_assert(offsetof(CServerMissionSaveAPacket, m_Wire) == 0x20u, "SERVER_MISSIONSAVEA: payload at +0x20");

// FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER -- id 0x2001d, registered at 06d9bf37.
// Factory FUN_06d9e170: operator new(0x28) + ctor FUN_06d9e1b0. Vtable .rdata:06db3f64 =
// { 06d97a90, 06d97570, 06d978f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerGFUpdateMissionComputerPacket : public CDAPacket {
public:
    CServerGFUpdateMissionComputerPacket() : CDAPacket(FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER) {
        m_Wire.size = 0;                          // +0x20
        m_Wire.buffer = nullptr;                  // +0x24
    }
    // FUN_06d978c0
    ~CServerGFUpdateMissionComputerPacket() override {
        if (m_Wire.buffer != nullptr) {   // 06d978c3..06d978d1
            ::operator delete(m_Wire.buffer);
        }
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06d97570
        return RPCEncodeWireBlobSizeFirst(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06d978f0
        return RPCDecodeWireBlobSizeFirst(*this, buffer, size, outLength);
    }
    PayloadServerBlob m_Wire;   // +0x20
};
static_assert(sizeof(CServerGFUpdateMissionComputerPacket) == 0x28u, "FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER is operator new(0x28)");
static_assert(offsetof(CServerGFUpdateMissionComputerPacket, m_Wire) == 0x20u, "SERVER_GFUPDATEMISSIONCOMPUTER: payload at +0x20");
static_assert(offsetof(CServerGFUpdateMissionComputerPacket, m_Wire.buffer) == 0x24u, "SERVER_GFUPDATEMISSIONCOMPUTER: +0x24");

// FLPACKET_SERVER_GFUPDATENEWSBROADCAST -- id 0x2001e, registered at 06d9bf4d.
// Factory FUN_06d9e1e0: operator new(0x28) + ctor FUN_06d9e220. Vtable .rdata:06db3f94 =
// { 06d97b70, 06d97570, 06d978f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerGFUpdateNewsBroadcastPacket : public CDAPacket {
public:
    CServerGFUpdateNewsBroadcastPacket() : CDAPacket(FLPACKET_SERVER_GFUPDATENEWSBROADCAST) {
        m_Wire.size = 0;                          // +0x20
        m_Wire.buffer = nullptr;                  // +0x24
    }
    // FUN_06d97ad0
    ~CServerGFUpdateNewsBroadcastPacket() override {
        if (m_Wire.buffer != nullptr) {   // 06d97ad3..06d97ae1
            ::operator delete(m_Wire.buffer);
        }
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06d97570
        return RPCEncodeWireBlobSizeFirst(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06d978f0
        return RPCDecodeWireBlobSizeFirst(*this, buffer, size, outLength);
    }
    PayloadServerBlob m_Wire;   // +0x20
};
static_assert(sizeof(CServerGFUpdateNewsBroadcastPacket) == 0x28u, "FLPACKET_SERVER_GFUPDATENEWSBROADCAST is operator new(0x28)");
static_assert(offsetof(CServerGFUpdateNewsBroadcastPacket, m_Wire) == 0x20u, "SERVER_GFUPDATENEWSBROADCAST: payload at +0x20");
static_assert(offsetof(CServerGFUpdateNewsBroadcastPacket, m_Wire.buffer) == 0x24u, "SERVER_GFUPDATENEWSBROADCAST: +0x24");

// FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE -- id 0x20020, registered at 06d9bf63.
// Factory FUN_06d9e2c0: operator new(0x28) + ctor FUN_06d9e300. Vtable .rdata:06db3f74 =
// { 06d97ab0, 06d97570, 06d978f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerGFMissionVendorAcceptancePacket : public CDAPacket {
public:
    CServerGFMissionVendorAcceptancePacket() : CDAPacket(FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE) {
        m_Wire.size = 0;                          // +0x20
        m_Wire.buffer = nullptr;                  // +0x24
    }
    // FUN_06d97a30
    ~CServerGFMissionVendorAcceptancePacket() override {
        if (m_Wire.buffer != nullptr) {   // 06d97a33..06d97a41
            ::operator delete(m_Wire.buffer);
        }
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06d97570
        return RPCEncodeWireBlobSizeFirst(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06d978f0
        return RPCDecodeWireBlobSizeFirst(*this, buffer, size, outLength);
    }
    PayloadServerBlob m_Wire;   // +0x20
};
static_assert(sizeof(CServerGFMissionVendorAcceptancePacket) == 0x28u, "FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE is operator new(0x28)");
static_assert(offsetof(CServerGFMissionVendorAcceptancePacket, m_Wire) == 0x20u, "SERVER_GFMISSIONVENDORACCEPTANCE: payload at +0x20");
static_assert(offsetof(CServerGFMissionVendorAcceptancePacket, m_Wire.buffer) == 0x24u, "SERVER_GFMISSIONVENDORACCEPTANCE: +0x24");

// FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY -- id 0x2005a, registered at 06d9bf79.
// Factory FUN_06d9e330: operator new(0x24) + ctor FUN_06d9e370. Vtable .rdata:06db523c =
// { 06d9af50, 06da82e0, 06da83c0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerGFMissionVendorWhyEmptyPacket : public CDAPacket {
public:
    CServerGFMissionVendorWhyEmptyPacket() : CDAPacket(FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06da82e0
        return RPCEncodeWireByte(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06da83c0
        return RPCDecodeWireByte(*this, buffer, size, outLength);
    }
    PayloadServerByte m_Wire;   // +0x20
};
static_assert(sizeof(CServerGFMissionVendorWhyEmptyPacket) == 0x24u, "FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY is operator new(0x24)");
static_assert(offsetof(CServerGFMissionVendorWhyEmptyPacket, m_Wire) == 0x20u, "SERVER_GFMISSIONVENDORWHYEMPTY: payload at +0x20");

// FLPACKET_SERVER_GFUPDATECHAR -- id 0x20026, registered at 06d9bf8f.
// Factory FUN_06d9dbc0: operator new(0x28) + ctor FUN_06d9dc00. Vtable .rdata:06db3f04 =
// { 06d97520, 06d97570, 06d978f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerGFUpdateCharPacket : public CDAPacket {
public:
    CServerGFUpdateCharPacket() : CDAPacket(FLPACKET_SERVER_GFUPDATECHAR) {
        m_Wire.size = 0;                          // +0x20
        m_Wire.buffer = nullptr;                  // +0x24
    }
    // FUN_06d974c0
    ~CServerGFUpdateCharPacket() override {
        if (m_Wire.buffer != nullptr) {   // 06d974c3..06d974d1
            ::operator delete(m_Wire.buffer);
        }
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06d97570
        return RPCEncodeWireBlobSizeFirst(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06d978f0
        return RPCDecodeWireBlobSizeFirst(*this, buffer, size, outLength);
    }
    PayloadServerBlob m_Wire;   // +0x20
};
static_assert(sizeof(CServerGFUpdateCharPacket) == 0x28u, "FLPACKET_SERVER_GFUPDATECHAR is operator new(0x28)");
static_assert(offsetof(CServerGFUpdateCharPacket, m_Wire) == 0x20u, "SERVER_GFUPDATECHAR: payload at +0x20");
static_assert(offsetof(CServerGFUpdateCharPacket, m_Wire.buffer) == 0x24u, "SERVER_GFUPDATECHAR: +0x24");

// FLPACKET_SERVER_CREATELOOT -- id 0x20028, registered at 06d9bfa5.
// Factory FUN_06d9d100: operator new(0x34) + ctor FUN_06d9d140. Vtable .rdata:06db50ac =
// { 06d9d1d0, 06d928c0, 06d92d20, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerCreateLootPacket : public CDAPacket {
public:
    CServerCreateLootPacket() : CDAPacket(FLPACKET_SERVER_CREATELOOT) {
        m_Wire.ownerID = 0;                       // +0x20
        m_Wire.kind = 0;                          // +0x24
        RPCPacketBuildListSentinel(&m_Wire.items, 0x50u);   // operator new(0x50), head
    }
    // FUN_06d9d1f0
    ~CServerCreateLootPacket() override {
        // 06d9d1f5..06d9d238: the list at +0x28 (head +0x2c, size +0x30).
        RPCPacketDestroyEmbeddedList(&m_Wire.items);
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06d928c0
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06d92d20

    // The list at m_Wire.items (retail accessor FUN_06d931b0); bodies in rpc_containers.cpp.
    // The constructor's share, for a list not built yet: dummy node pointing at itself,
    // size 0.
    void InitLootList();
    // FUN_06d93160 -- one operator new(0x50) node at the tail, value copied by
    // FUN_06d93280, then ++size (packet+0x30).
    void PushBackLoot(const RPCLootWireRecord& record);
    PayloadServerCreateLoot m_Wire;   // +0x20
};
static_assert(sizeof(CServerCreateLootPacket) == 0x34u, "FLPACKET_SERVER_CREATELOOT is operator new(0x34)");
static_assert(offsetof(CServerCreateLootPacket, m_Wire) == 0x20u, "SERVER_CREATELOOT: payload at +0x20");
static_assert(offsetof(CServerCreateLootPacket, m_Wire.items) == 0x28u, "SERVER_CREATELOOT: +0x28");

// FLPACKET_SERVER_SETREPUTATION -- id 0x20029, registered at 06d9bfbb.
// Factory FUN_06d9d250: operator new(0x68) + ctor FUN_06d9d290. Vtable .rdata:06db3d50 =
// { 06d91eb0, 06d91ed0, 06d92350, 06d92860 }.
class CServerSetReputationPacket : public CDAPacket {
public:
    CServerSetReputationPacket() : CDAPacket(FLPACKET_SERVER_SETREPUTATION) {
        m_Wire.nameASize = 0;                     // +0x20
        m_Wire.nameABuffer = nullptr;             // +0x24
        m_Wire.nameBSize = 0;                     // +0x28
        m_Wire.nameBBuffer = nullptr;             // +0x2c
        m_Wire.maskNames = SET_REPUTATION_MASK_NAMES;                    // +0x38
        m_Wire.attitude = 0.0f;                   // +0x30
        m_Wire.maskAffiliation = SET_REPUTATION_MASK_AFFILIATION;              // +0x34
        m_Wire.maskDisplayName = SET_REPUTATION_MASK_DISPLAY_NAME;              // +0x3c
        m_Wire.maskRelationsByte = SET_REPUTATION_MASK_RELATIONS_BYTE;            // +0x40
        m_Wire.maskRelationsWord = SET_REPUTATION_MASK_RELATIONS_WORD;           // +0x44
        RPCPacketBuildListSentinel(&m_Wire.relations, 0x0cu);   // operator new(0xc), m_Head
        m_Wire.flags = 0;                         // +0x54
        m_Wire.vibeHandle = 0;                    // +0x58
        m_Wire.displayNameLength = 0;             // +0x60
        m_Wire.displayName = nullptr;             // +0x64
        m_Wire.affiliation = kNoAffiliation;         // +0x5c
    }
    // FUN_06d91dd0
    ~CServerSetReputationPacket() override {
        // 06d91df6..06d91e1c: free every node's value first, testing each for null.
        RPCRelationNode* sentinel = m_Wire.relations.m_Head;
        for (RPCRelationNode* node = sentinel->next; node != sentinel; node = node->next) {
            if (node->value != nullptr) {
                ::operator delete(node->value);
            }
        }
        if (m_Wire.displayName != nullptr) {   // 06d91e1e..06d91e26
            ::operator delete(m_Wire.displayName);
        }
        RPCPacketDestroyEmbeddedList(&m_Wire.relations);   // FUN_06d901f0
        if (m_Wire.nameBBuffer != nullptr) {   // 06d91e69..06d91e73
            ::operator delete(m_Wire.nameBBuffer);
        }
        if (m_Wire.nameABuffer != nullptr) {   // 06d91e7b..06d91e83
            ::operator delete(m_Wire.nameABuffer);
        }
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06d91ed0
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06d92350
    void Dump(std::ostream& out) const override;   // 06d92860
    PayloadServerSetReputation m_Wire;   // +0x20
};
static_assert(sizeof(CServerSetReputationPacket) == 0x68u, "FLPACKET_SERVER_SETREPUTATION is operator new(0x68)");
static_assert(offsetof(CServerSetReputationPacket, m_Wire) == 0x20u, "SERVER_SETREPUTATION: payload at +0x20");
static_assert(offsetof(CServerSetReputationPacket, m_Wire.relations) == 0x48u, "SERVER_SETREPUTATION: +0x48");
static_assert(offsetof(CServerSetReputationPacket, m_Wire.relations.m_Head) == 0x4cu, "SERVER_SETREPUTATION: +0x4c");
static_assert(offsetof(CServerSetReputationPacket, m_Wire.displayName) == 0x64u, "SERVER_SETREPUTATION: +0x64");
static_assert(offsetof(CServerSetReputationPacket, m_Wire.nameBBuffer) == 0x2cu, "SERVER_SETREPUTATION: +0x2c");
static_assert(offsetof(CServerSetReputationPacket, m_Wire.nameABuffer) == 0x24u, "SERVER_SETREPUTATION: +0x24");

// FLPACKET_SERVER_ADJUSTATTITUDE -- id 0x2002a, registered at 06d9bfd1.
// Factory FUN_06d9d360: operator new(0x28) + ctor FUN_06d9d3a0. Vtable .rdata:06db50bc =
// { 06d9af50, 06daa0c0, 06d95d40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerAdjustAttitudePacket : public CDAPacket {
public:
    CServerAdjustAttitudePacket() : CDAPacket(FLPACKET_SERVER_ADJUSTATTITUDE) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06daa0c0
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06d95d40
        return RPCDecodeWireDwordPair(*this, buffer, size, outLength);
    }
    PayloadServerAdjustAttitude m_Wire;   // +0x20
};
static_assert(sizeof(CServerAdjustAttitudePacket) == 0x28u, "FLPACKET_SERVER_ADJUSTATTITUDE is operator new(0x28)");
static_assert(offsetof(CServerAdjustAttitudePacket, m_Wire) == 0x20u, "SERVER_ADJUSTATTITUDE: payload at +0x20");

// FLPACKET_SERVER_SETGROUPFEELINGS -- id 0x2002b, registered at 06d9bfe7.
// Factory FUN_06d9c500: operator new(0x34) + ctor FUN_06d9c540. Vtable .rdata:06db3d30 =
// { 06d91830, 06d91890, 06d91a40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetGroupFeelingsPacket : public CDAPacket {
public:
    CServerSetGroupFeelingsPacket() : CDAPacket(FLPACKET_SERVER_SETGROUPFEELINGS) {
        m_Wire.name = nullptr;                    // +0x20
        m_Wire.nameSize = 0;                      // +0x24
        RPCPacketBuildListSentinel(&m_Wire.relations, 0x0cu);   // operator new(0xc), m_Head
    }
    // FUN_06d917a0
    ~CServerSetGroupFeelingsPacket() override {
        // 06d917a4..06d917c9: free every node's value first, testing each for null.
        RPCRelationNode* sentinel = m_Wire.relations.m_Head;
        for (RPCRelationNode* node = sentinel->next; node != sentinel; node = node->next) {
            if (node->value != nullptr) {
                ::operator delete(node->value);
            }
        }
        if (m_Wire.name != nullptr) {   // 06d917cb..06d917d3
            ::operator delete(m_Wire.name);
        }
        RPCPacketDestroyEmbeddedList(&m_Wire.relations);
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06d91890
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06d91a40
    PayloadServerSetGroupFeelings m_Wire;   // +0x20
};
static_assert(sizeof(CServerSetGroupFeelingsPacket) == 0x34u, "FLPACKET_SERVER_SETGROUPFEELINGS is operator new(0x34)");
static_assert(offsetof(CServerSetGroupFeelingsPacket, m_Wire) == 0x20u, "SERVER_SETGROUPFEELINGS: payload at +0x20");
static_assert(offsetof(CServerSetGroupFeelingsPacket, m_Wire.relations) == 0x28u, "SERVER_SETGROUPFEELINGS: +0x28");
static_assert(offsetof(CServerSetGroupFeelingsPacket, m_Wire.relations.m_Head) == 0x2cu, "SERVER_SETGROUPFEELINGS: +0x2c");
static_assert(offsetof(CServerSetGroupFeelingsPacket, m_Wire.name) == 0x20u, "SERVER_SETGROUPFEELINGS: +0x20");

// FLPACKET_SERVER_CREATEMINE -- id 0x2002c, registered at 06d9bffd.
// Factory FUN_06d9cdc0: operator new(0x68) + ctor FUN_06d9ce00. Vtable .rdata:06db506c =
// { 06d9af50, 06da95d0, 06da98d0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerCreateMinePacket : public CDAPacket {
public:
    CServerCreateMinePacket() : CDAPacket(FLPACKET_SERVER_CREATEMINE) {
        m_Wire.objID = 0;                         // +0x20
        m_Wire.archetypeNickname = 0;             // +0x24
        m_Wire.ownerID = 0;                       // +0x28
        m_Wire.subObjID = 0;                      // +0x2c
        m_Wire.orientWBits = 0x3f800000u;         // +0x30; 1.0f
        m_Wire.orientXBits = 0;                   // +0x34
        m_Wire.orientYBits = 0;                   // +0x38
        m_Wire.orientZBits = 0;                   // +0x3c
        m_Wire.posXBits = 0;                      // +0x40
        m_Wire.posYBits = 0;                      // +0x44
        m_Wire.posZBits = 0;                      // +0x48
        m_Wire.velXBits = 0;                      // +0x4c
        m_Wire.velYBits = 0;                      // +0x50
        m_Wire.velZBits = 0;                      // +0x54
        m_Wire.angVelXBits = 0;                   // +0x58
        m_Wire.angVelYBits = 0;                   // +0x5c
        m_Wire.angVelZBits = 0;                   // +0x60
        m_Wire.ownerPlayer = 0;                   // +0x64
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06da95d0
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06da98d0
    PayloadServerCreateMine m_Wire;   // +0x20
};
static_assert(sizeof(CServerCreateMinePacket) == 0x68u, "FLPACKET_SERVER_CREATEMINE is operator new(0x68)");
static_assert(offsetof(CServerCreateMinePacket, m_Wire) == 0x20u, "SERVER_CREATEMINE: payload at +0x20");

// FLPACKET_SERVER_CREATECOUNTER -- id 0x2002d, registered at 06d9c013.
// Factory FUN_06d9ce60: operator new(0x68) + ctor FUN_06d9cea0. Vtable .rdata:06db507c =
// { 06d9af50, 06da9b50, 06da9e40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerCreateCounterPacket : public CDAPacket {
public:
    CServerCreateCounterPacket() : CDAPacket(FLPACKET_SERVER_CREATECOUNTER) {
        m_Wire.archetypeNickname = 0;             // +0x20
        m_Wire.objID = 0;                         // +0x24
        m_Wire.ownerPlayer = 0;                   // +0x28
        m_Wire.ownerID = 0;                       // +0x2c
        m_Wire.subObjID = SUBOBJ_ID_NONE;         // +0x30; COMMON.DLL SUBOBJ_ID_NONE
        m_Wire.orientWBits = 0x3f800000u;         // +0x34; 1.0f
        m_Wire.orientXBits = 0;                   // +0x38
        m_Wire.orientYBits = 0;                   // +0x3c
        m_Wire.orientZBits = 0;                   // +0x40
        m_Wire.posXBits = 0;                      // +0x44
        m_Wire.posYBits = 0;                      // +0x48
        m_Wire.posZBits = 0;                      // +0x4c
        m_Wire.velXBits = 0;                      // +0x50
        m_Wire.velYBits = 0;                      // +0x54
        m_Wire.velZBits = 0;                      // +0x58
        m_Wire.angVelXBits = 0;                   // +0x5c
        m_Wire.angVelYBits = 0;                   // +0x60
        m_Wire.angVelZBits = 0;                   // +0x64
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06da9b50
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06da9e40
    PayloadServerCreateCounter m_Wire;   // +0x20
};
static_assert(sizeof(CServerCreateCounterPacket) == 0x68u, "FLPACKET_SERVER_CREATECOUNTER is operator new(0x68)");
static_assert(offsetof(CServerCreateCounterPacket, m_Wire) == 0x20u, "SERVER_CREATECOUNTER: payload at +0x20");

// FLPACKET_SERVER_EXPLODEASTEROIDMINE -- id 0x20031, registered at 06d9c029.
// Factory FUN_06d9cf10: operator new(0x30) + ctor FUN_06d9cf50. Vtable .rdata:06db508c =
// { 06d9af50, 06db14f0, 06dad820, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerExplodeAsteroidMinePacket : public CDAPacket {
public:
    CServerExplodeAsteroidMinePacket() : CDAPacket(FLPACKET_SERVER_EXPLODEASTEROIDMINE) {
        m_Wire.mineID = 0;                        // +0x20
        m_Wire.offsetXBits = 0;                   // +0x24
        m_Wire.offsetYBits = 0;                   // +0x28
        m_Wire.offsetZBits = 0;                   // +0x2c
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db14f0
        return RPCEncodeWireDwordBlock12(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06dad820
        return RPCDecodeWireDwordBlock12(*this, buffer, size, outLength);
    }
    PayloadServerExplodeAsteroidMine m_Wire;   // +0x20
};
static_assert(sizeof(CServerExplodeAsteroidMinePacket) == 0x30u, "FLPACKET_SERVER_EXPLODEASTEROIDMINE is operator new(0x30)");
static_assert(offsetof(CServerExplodeAsteroidMinePacket, m_Wire) == 0x20u, "SERVER_EXPLODEASTEROIDMINE: payload at +0x20");

// FLPACKET_SERVER_LOADHINT -- id 0x2004d, registered at 06d9c03f.
// Factory FUN_06d9cf80: operator new(0x2c) + ctor FUN_06d9cfc0. Vtable .rdata:06db3cd0 =
// { 06d912c0, 06d90a50, 06d90ba0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerLoadHintPacket : public CDAPacket {
public:
    CServerLoadHintPacket() : CDAPacket(FLPACKET_SERVER_LOADHINT) {
        m_Wire.buffer = nullptr;                  // +0x20
        m_Wire.size = 0;                          // +0x24
        m_Wire.kind = 0;                          // +0x28
    }
    // FUN_06d909d0
    ~CServerLoadHintPacket() override {
        if (m_Wire.buffer != nullptr) {   // 06d909d3..06d909e9
            ::operator delete(m_Wire.buffer);
            m_Wire.buffer = nullptr;
        }
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06d90a50
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06d90ba0
    PayloadServerLoadHint m_Wire;   // +0x20
};
static_assert(sizeof(CServerLoadHintPacket) == 0x2cu, "FLPACKET_SERVER_LOADHINT is operator new(0x2c)");
static_assert(offsetof(CServerLoadHintPacket, m_Wire) == 0x20u, "SERVER_LOADHINT: payload at +0x20");
static_assert(offsetof(CServerLoadHintPacket, m_Wire.buffer) == 0x20u, "SERVER_LOADHINT: +0x20");

// FLPACKET_SERVER_SETDIRECTIVE -- id 0x2004e, registered at 06d9c055.
// Factory FUN_06d9cff0: operator new(0xb4) + ctor FUN_06d9d030. Vtable .rdata:06db509c =
// { 06d9af50, 06d90d10, 06d90f70, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetDirectivePacket : public CDAPacket {
public:
    CServerSetDirectivePacket() : CDAPacket(FLPACKET_SERVER_SETDIRECTIVE) {
        m_Wire.Field_0x04 = 0;                    // +0x24
        m_Wire.dockApproachCleared = 0;          // +0x28
        m_Wire.delaySeconds = 0.0f;               // +0x2c
        m_Wire.dockObjectID = 0;                  // +0x30
        m_Wire.dockSecondaryObjectID = 0;         // +0x34
        m_Wire.dockPortIndex = -1;                // +0x38
        m_Wire.proxTargetID = 0;                  // +0x3c
        m_Wire.proxNearDist = 0.0f;               // +0x40
        m_Wire.proxFarDist = 0.0f;                // +0x44
        m_Wire.followTargetID = 0;                // +0x48
        m_Wire.followDistance = 0.0f;             // +0x4c
        m_Wire.followOffset.x = 0.0f;             // +0x50
        m_Wire.followOffset.y = 0.0f;             // +0x54
        m_Wire.followOffset.z = 0.0f;             // +0x58
        m_Wire.followEngageRange = 0.0f;          // +0x5c
        m_Wire.gotoMode = 3;                      // +0x60
        m_Wire.gotoDestination.x = 0.0f;          // +0x64
        m_Wire.gotoDestination.y = 0.0f;          // +0x68
        m_Wire.gotoDestination.z = 0.0f;          // +0x6c
        m_Wire.gotoTargetID = 0;                  // +0x70
        m_Wire.splineP1.xBits = 0;           // +0x74
        m_Wire.splineP1.yBits = 0;           // +0x78
        m_Wire.splineP1.zBits = 0;           // +0x7c
        m_Wire.splineP2.xBits = 0;           // +0x80
        m_Wire.splineP2.yBits = 0;           // +0x84
        m_Wire.splineP2.zBits = 0;           // +0x88
        m_Wire.splineP0.xBits = 0;           // +0x8c
        m_Wire.splineP0.yBits = 0;           // +0x90
        m_Wire.splineP0.zBits = 0;           // +0x94
        m_Wire.splineP3.xBits = 0;           // +0x98
        m_Wire.splineP3.yBits = 0;           // +0x9c
        m_Wire.splineP3.zBits = 0;           // +0xa0
        m_Wire.gotoRange = 0.0f;                  // +0xa4
        m_Wire.gotoSpeed = 0.0f;                  // +0xa8
        m_Wire.gotoFlyThrough = 0;               // +0xac
        m_Wire.Field_0x8d = 0;                    // +0xad
        m_Wire.gotoCruise = 0;                   // +0xae
        m_Wire.gotoNoCruise = 0;                 // +0xaf
        m_Wire.gotoDisableAvoidance = 0;         // +0xb0
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06d90d10
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06d90f70
    PayloadServerSetDirective m_Wire;   // +0x20
};
static_assert(sizeof(CServerSetDirectivePacket) == 0xb4u, "FLPACKET_SERVER_SETDIRECTIVE is operator new(0xb4)");
static_assert(offsetof(CServerSetDirectivePacket, m_Wire) == 0x20u, "SERVER_SETDIRECTIVE: payload at +0x20");

// FLPACKET_SERVER_CREATEGUIDED -- id 0x20037, registered at 06d9c06b.
// Factory FUN_06d9c960: operator new(0x58) + ctor FUN_06d9c9a0. Vtable .rdata:06db500c =
// { 06d9af50, 06da84e0, 06da8810, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerCreateGuidedPacket : public CDAPacket {
public:
    CServerCreateGuidedPacket() : CDAPacket(FLPACKET_SERVER_CREATEGUIDED) {
        m_Wire.posXBits = 0;                      // +0x3c
        m_Wire.posYBits = 0;                      // +0x40
        m_Wire.posZBits = 0;                      // +0x44
        m_Wire.orientWBits = 0x3f800000u;         // +0x48; 1.0f
        m_Wire.orientXBits = 0;                   // +0x4c
        m_Wire.orientYBits = 0;                   // +0x50
        m_Wire.orientZBits = 0;                   // +0x54
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06da84e0
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06da8810
    PayloadServerCreateGuided m_Wire;   // +0x20
};
static_assert(sizeof(CServerCreateGuidedPacket) == 0x58u, "FLPACKET_SERVER_CREATEGUIDED is operator new(0x58)");
static_assert(offsetof(CServerCreateGuidedPacket, m_Wire) == 0x20u, "SERVER_CREATEGUIDED: payload at +0x20");

// FLPACKET_SERVER_ITEMTRACTORED -- id 0x20038, registered at 06d9c081.
// Factory FUN_06d9c9e0: operator new(0x2c) + ctor FUN_06d9ca20. Vtable .rdata:06db501c =
// { 06d9af50, 06da8b50, 06da8cd0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerItemTractoredPacket : public CDAPacket {
public:
    CServerItemTractoredPacket() : CDAPacket(FLPACKET_SERVER_ITEMTRACTORED) {
        m_Wire.lootID = 0;                        // +0x20
        m_Wire.shipID = 0;                        // +0x24
        m_Wire.tractorEquipID = 0;                // +0x28
        m_Wire.unitsTaken = 0;                    // +0x2a
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06da8b50
        return RPCEncodeWireDwordDwordWordWord(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06da8cd0
        return RPCDecodeWireDwordDwordWordWord(*this, buffer, size, outLength);
    }
    PayloadServerItemTractored m_Wire;   // +0x20
};
static_assert(sizeof(CServerItemTractoredPacket) == 0x2cu, "FLPACKET_SERVER_ITEMTRACTORED is operator new(0x2c)");
static_assert(offsetof(CServerItemTractoredPacket, m_Wire) == 0x20u, "SERVER_ITEMTRACTORED: payload at +0x20");

// FLPACKET_SERVER_SETREMOVEITEM -- id 0x2002f, registered at 06d9c097.
// Factory FUN_06d9c470: operator new(0x2c) + ctor FUN_06d9c4b0. Vtable .rdata:06db4fac =
// { 06d9c4e0, 06db0160, 06da6e40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetRemoveItemPacket : public CDAPacket {
public:
    CServerSetRemoveItemPacket() : CDAPacket(FLPACKET_SERVER_SETREMOVEITEM) {
        m_Wire.itemID = 0;                        // +0x20
        m_Wire.count = 0xffffffffu;               // +0x24
        m_Wire.removeResult = 0xffffffffu;        // +0x28
    }
    // FUN_06da7fa0
    ~CServerSetRemoveItemPacket() override {
        // Own vptr store, then straight into CDAPacket's dtor: nothing to free.
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0160
        return RPCEncodeWireThreeDwords(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06da6e40
        return RPCDecodeWireThreeDwords(*this, buffer, size, outLength);
    }
    PayloadServerSetRemoveItem m_Wire;   // +0x20
};
static_assert(sizeof(CServerSetRemoveItemPacket) == 0x2cu, "FLPACKET_SERVER_SETREMOVEITEM is operator new(0x2c)");
static_assert(offsetof(CServerSetRemoveItemPacket, m_Wire) == 0x20u, "SERVER_SETREMOVEITEM: payload at +0x20");

// FLPACKET_SERVER_SETADDITEM -- id 0x2002e, registered at 06d9c0ad.
// Factory FUN_06d9c400: operator new(0x40) + ctor FUN_06d9c440. Vtable .rdata:06db3ee4 =
// { 06d96f70, 06d96f90, 06d97210, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetAddItemPacket : public CDAPacket {
public:
    CServerSetAddItemPacket() : CDAPacket(FLPACKET_SERVER_SETADDITEM) {
        m_Wire.hardpointSize = 0;                 // +0x28
        m_Wire.mission = 0;                      // +0x39
        m_Wire.hardpoint = nullptr;               // +0x3c
    }
    // FUN_06d96f40
    ~CServerSetAddItemPacket() override {
        if (m_Wire.hardpoint != nullptr) {   // 06d96f43..06d96f51
            ::operator delete(m_Wire.hardpoint);
        }
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06d96f90
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06d97210
    PayloadServerSetAddItem m_Wire;   // +0x20
};
static_assert(sizeof(CServerSetAddItemPacket) == 0x40u, "FLPACKET_SERVER_SETADDITEM is operator new(0x40)");
static_assert(offsetof(CServerSetAddItemPacket, m_Wire) == 0x20u, "SERVER_SETADDITEM: payload at +0x20");
static_assert(offsetof(CServerSetAddItemPacket, m_Wire.hardpoint) == 0x3cu, "SERVER_SETADDITEM: +0x3c");

// FLPACKET_SERVER_SETCASH -- id 0x20030, registered at 06d9c0c3.
// Factory FUN_06d9c390: operator new(0x24) + ctor FUN_06d9c3d0. Vtable .rdata:06db4f9c =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetCashPacket : public CDAPacket {
public:
    CServerSetCashPacket() : CDAPacket(FLPACKET_SERVER_SETCASH) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0310
        return RPCEncodeWireDword(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06db03f0
        return RPCDecodeWireDword(*this, buffer, size, outLength);
    }
    PayloadServerDword m_Wire;   // +0x20
};
static_assert(sizeof(CServerSetCashPacket) == 0x24u, "FLPACKET_SERVER_SETCASH is operator new(0x24)");
static_assert(offsetof(CServerSetCashPacket, m_Wire) == 0x20u, "SERVER_SETCASH: payload at +0x20");

// FLPACKET_SERVER_REQUESTSPACESCRIPT -- id 0x20032, registered at 06d9c0d9.
// Factory FUN_06d9dad0: operator new(0x3c) + ctor FUN_06d9db10. Vtable .rdata:06db3ff8 =
// { 06d986c0, 06d986e0, 06d98850, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerRequestSpaceScriptPacket : public CDAPacket {
public:
    CServerRequestSpaceScriptPacket() : CDAPacket(FLPACKET_SERVER_REQUESTSPACESCRIPT) {
        m_Wire.objectID = 0;                      // +0x20
        m_Wire.posXBits = 0;                      // +0x28
        m_Wire.posYBits = 0;                      // +0x2c
        m_Wire.posZBits = 0;                      // +0x30
        m_Wire.cameraModeWire = 1u;               // +0x34
        m_Wire.name = nullptr;                    // +0x38
    }
    // FUN_06d98690
    ~CServerRequestSpaceScriptPacket() override {
        if (m_Wire.name != nullptr) {   // 06d98693..06d986a1
            ::operator delete(m_Wire.name);
        }
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06d986e0
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06d98850
    PayloadServerRequestSpaceScript m_Wire;   // +0x20
};
static_assert(sizeof(CServerRequestSpaceScriptPacket) == 0x3cu, "FLPACKET_SERVER_REQUESTSPACESCRIPT is operator new(0x3c)");
static_assert(offsetof(CServerRequestSpaceScriptPacket, m_Wire) == 0x20u, "SERVER_REQUESTSPACESCRIPT: payload at +0x20");
static_assert(offsetof(CServerRequestSpaceScriptPacket, m_Wire.name) == 0x38u, "SERVER_REQUESTSPACESCRIPT: +0x38");

// FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE -- id 0x20033, registered at 06d9c0ef.
// Factory FUN_06d9d5f0: operator new(0x2c) + ctor FUN_06d9d630. Vtable .rdata:06db50fc =
// { 06d9af50, 06daaf90, 06dacea0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetMissionObjectiveStatePacket : public CDAPacket {
public:
    CServerSetMissionObjectiveStatePacket() : CDAPacket(FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06daaf90
        return RPCEncodeWireDwordDwordWord(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06dacea0
        return RPCDecodeWireDwordDwordWord(*this, buffer, size, outLength);
    }
    PayloadServerSetMissionObjectiveState m_Wire;   // +0x20
};
static_assert(sizeof(CServerSetMissionObjectiveStatePacket) == 0x2cu, "FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE is operator new(0x2c)");
static_assert(offsetof(CServerSetMissionObjectiveStatePacket, m_Wire) == 0x20u, "SERVER_SETMISSIONOBJECTIVESTATE: payload at +0x20");

// FLPACKET_SERVER_CFGINTERFACENOTIFICATION -- id 0x20047, registered at 06d9c105.
// Factory FUN_06d9d6d0: operator new(0x2c) + ctor FUN_06d9d710. Vtable .rdata:06db511c =
// { 06d9af50, 06dab200, 06dab350, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerCfgInterfaceNotificationPacket : public CDAPacket {
public:
    CServerCfgInterfaceNotificationPacket() : CDAPacket(FLPACKET_SERVER_CFGINTERFACENOTIFICATION) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06dab200
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06dab350
    PayloadServerCfgInterfaceNotification m_Wire;   // +0x20
};
static_assert(sizeof(CServerCfgInterfaceNotificationPacket) == 0x2cu, "FLPACKET_SERVER_CFGINTERFACENOTIFICATION is operator new(0x2c)");
static_assert(offsetof(CServerCfgInterfaceNotificationPacket, m_Wire) == 0x20u, "SERVER_CFGINTERFACENOTIFICATION: payload at +0x20");

// FLPACKET_SERVER_MARKOBJ -- id 0x20046, registered at 06d9c11b.
// Factory FUN_06d9d660: operator new(0x28) + ctor FUN_06d9d6a0. Vtable .rdata:06db510c =
// { 06d9af50, 06dab0e0, 06daf230, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerMarkObjPacket : public CDAPacket {
public:
    CServerMarkObjPacket() : CDAPacket(FLPACKET_SERVER_MARKOBJ) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06dab0e0
        return RPCEncodeWireDwordByte(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06daf230
        return RPCDecodeWireDwordByte(*this, buffer, size, outLength);
    }
    PayloadServerMarkObj m_Wire;   // +0x20
};
static_assert(sizeof(CServerMarkObjPacket) == 0x28u, "FLPACKET_SERVER_MARKOBJ is operator new(0x28)");
static_assert(offsetof(CServerMarkObjPacket, m_Wire) == 0x20u, "SERVER_MARKOBJ: payload at +0x20");

// FLPACKET_SERVER_SETMISSIONOBJECTIVES -- id 0x20035, registered at 06d9c131.
// Factory FUN_06d9da00: operator new(0x48) + ctor FUN_06d9da40. Vtable .rdata:06db3c90 =
// { 06d8fbf0, 06d8fc90, 06d8ffd0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetMissionObjectivesPacket : public CDAPacket {
public:
    CServerSetMissionObjectivesPacket() : CDAPacket(FLPACKET_SERVER_SETMISSIONOBJECTIVES) {
        m_Wire.textASize = 0;                     // +0x28
        m_Wire.textABuffer = nullptr;             // +0x2c
        m_Wire.textBSize = 0;                     // +0x30
        m_Wire.textBBuffer = nullptr;             // +0x34
        m_Wire.count = 0;                         // +0x38
        RPCPacketBuildListSentinel(&m_Wire.objectives, 0x0cu);   // operator new(0xc), m_Head
    }
    // FUN_06d8fb00
    ~CServerSetMissionObjectivesPacket() override {
        // 06d8fb28..06d8fb65: every record, then its text block before the record itself.
        RPCMissionObjectiveNode* sentinel = m_Wire.objectives.m_Head;
        for (RPCMissionObjectiveNode* node = sentinel->next; node != sentinel; node = node->next) {
            RPCMissionObjectiveRecord* record = node->value;
            if (record != nullptr) {                                   // 06d8fb43
                if (record->textBuffer != nullptr) {                   // record+0x08
                    ::operator delete(record->textBuffer);
                }
                ::operator delete(record);
            }
        }
        RPCPacketDestroyEmbeddedList(&m_Wire.objectives);   // FUN_06d901f0
        if (m_Wire.textBBuffer != nullptr) {   // 06d8fb9a..06d8fba6
            ::operator delete(m_Wire.textBBuffer);
        }
        if (m_Wire.textABuffer != nullptr) {   // 06d8fbae..06d8fbb6
            ::operator delete(m_Wire.textABuffer);
        }
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06d8fc90
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06d8ffd0
    PayloadServerSetMissionObjectives m_Wire;   // +0x20
};
static_assert(sizeof(CServerSetMissionObjectivesPacket) == 0x48u, "FLPACKET_SERVER_SETMISSIONOBJECTIVES is operator new(0x48)");
static_assert(offsetof(CServerSetMissionObjectivesPacket, m_Wire) == 0x20u, "SERVER_SETMISSIONOBJECTIVES: payload at +0x20");
static_assert(offsetof(CServerSetMissionObjectivesPacket, m_Wire.objectives) == 0x3cu, "SERVER_SETMISSIONOBJECTIVES: +0x3c");
static_assert(offsetof(CServerSetMissionObjectivesPacket, m_Wire.objectives.m_Head) == 0x40u, "SERVER_SETMISSIONOBJECTIVES: +0x40");
static_assert(offsetof(CServerSetMissionObjectivesPacket, m_Wire.textBBuffer) == 0x34u, "SERVER_SETMISSIONOBJECTIVES: +0x34");
static_assert(offsetof(CServerSetMissionObjectivesPacket, m_Wire.textABuffer) == 0x2cu, "SERVER_SETMISSIONOBJECTIVES: +0x2c");

// FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE -- id 0x20034, registered at 06d9c147.
// Factory FUN_06d9d740: operator new(0x30) + ctor FUN_06d9d780. Vtable .rdata:06db512c =
// { 06d9d7b0, 06dab4b0, 06dab630, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerReplaceMissionObjectivePacket : public CDAPacket {
public:
    CServerReplaceMissionObjectivePacket() : CDAPacket(FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE) {
        m_Wire.textSize = 0;                      // +0x28
        m_Wire.textBuffer = nullptr;              // +0x2c
    }
    // FUN_06d9d7d0
    ~CServerReplaceMissionObjectivePacket() override {
        if (m_Wire.textBuffer != nullptr) {   // 06d9d7d3..06d9d7db
            ::operator delete(m_Wire.textBuffer);
        }
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06dab4b0
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06dab630
    PayloadServerReplaceMissionObjective m_Wire;   // +0x20
};
static_assert(sizeof(CServerReplaceMissionObjectivePacket) == 0x30u, "FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE is operator new(0x30)");
static_assert(offsetof(CServerReplaceMissionObjectivePacket, m_Wire) == 0x20u, "SERVER_REPLACEMISSIONOBJECTIVE: payload at +0x20");
static_assert(offsetof(CServerReplaceMissionObjectivePacket, m_Wire.textBuffer) == 0x2cu, "SERVER_REPLACEMISSIONOBJECTIVE: +0x2c");

// FLPACKET_SERVER_SET_STORY_CUE -- id 0x20043, registered at 06d9c15d.
// Factory FUN_06d9d7f0: operator new(0x24) + ctor FUN_06d9d830. Vtable .rdata:06db513c =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetStoryCuePacket : public CDAPacket {
public:
    CServerSetStoryCuePacket() : CDAPacket(FLPACKET_SERVER_SET_STORY_CUE) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0310
        return RPCEncodeWireDword(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06db03f0
        return RPCDecodeWireDword(*this, buffer, size, outLength);
    }
    PayloadServerDword m_Wire;   // +0x20
};
static_assert(sizeof(CServerSetStoryCuePacket) == 0x24u, "FLPACKET_SERVER_SET_STORY_CUE is operator new(0x24)");
static_assert(offsetof(CServerSetStoryCuePacket, m_Wire) == 0x20u, "SERVER_SET_STORY_CUE: payload at +0x20");

// FLPACKET_SERVER_SET_CAMERA -- id 0x2004b, registered at 06d9c173.
// Factory FUN_06d9d860: operator new(0x44) + ctor FUN_06d9d8a0. Vtable .rdata:06db514c =
// { 06d9af50, 06dab780, 06dab960, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetCameraPacket : public CDAPacket {
public:
    CServerSetCameraPacket() : CDAPacket(FLPACKET_SERVER_SET_CAMERA) {
        m_Wire.position.x = 0.0f;                 // +0x20
        m_Wire.position.y = 0.0f;                 // +0x24
        m_Wire.position.z = 0.0f;                 // +0x28
        m_Wire.orient.w = 1.0f;                   // +0x2c
        m_Wire.orient.x = 0.0f;                   // +0x30
        m_Wire.orient.y = 0.0f;                   // +0x34
        m_Wire.orient.z = 0.0f;                   // +0x38
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06dab780
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06dab960
    PayloadServerSetCamera m_Wire;   // +0x20
};
static_assert(sizeof(CServerSetCameraPacket) == 0x44u, "FLPACKET_SERVER_SET_CAMERA is operator new(0x44)");
static_assert(offsetof(CServerSetCameraPacket, m_Wire) == 0x20u, "SERVER_SET_CAMERA: payload at +0x20");

// FLPACKET_SERVER_REVERT_CAMERA -- id 0x2004c, registered at 06d9c189.
// Factory FUN_06d9d8e0: operator new(0x20) + ctor FUN_06d9d920. Vtable .rdata:06db515c =
// { 06d9af50, 06dae0d0, 06dabad0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerRevertCameraPacket : public CDAPacket {
public:
    CServerRevertCameraPacket() : CDAPacket(FLPACKET_SERVER_REVERT_CAMERA) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06dae0d0
        return RPCEncodeWireEmpty(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06dabad0
        return RPCDecodeWireEmpty(*this, buffer, size, outLength);
    }
};
static_assert(sizeof(CServerRevertCameraPacket) == 0x20u, "FLPACKET_SERVER_REVERT_CAMERA is operator new(0x20)");

// FLPACKET_SERVER_SET_MISSION_MESSAGE -- id 0x20045, registered at 06d9c19f.
// Factory FUN_06d9d950: operator new(0x2c) + ctor FUN_06d9d990. Vtable .rdata:06db516c =
// { 06d9d9c0, 06dabbb0, 06dabd00, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetMissionMessagePacket : public CDAPacket {
public:
    CServerSetMissionMessagePacket() : CDAPacket(FLPACKET_SERVER_SET_MISSION_MESSAGE) {
        m_Wire.textSize = 0;                      // +0x20
        m_Wire.textBuffer = nullptr;              // +0x24
    }
    // FUN_06d9d9e0
    ~CServerSetMissionMessagePacket() override {
        if (m_Wire.textBuffer != nullptr) {   // 06d9d9e3..06d9d9eb
            ::operator delete(m_Wire.textBuffer);
        }
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06dabbb0
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06dabd00
    PayloadServerSetMissionMessage m_Wire;   // +0x20
};
static_assert(sizeof(CServerSetMissionMessagePacket) == 0x2cu, "FLPACKET_SERVER_SET_MISSION_MESSAGE is operator new(0x2c)");
static_assert(offsetof(CServerSetMissionMessagePacket, m_Wire) == 0x20u, "SERVER_SET_MISSION_MESSAGE: payload at +0x20");
static_assert(offsetof(CServerSetMissionMessagePacket, m_Wire.textBuffer) == 0x24u, "SERVER_SET_MISSION_MESSAGE: +0x24");

// FLPACKET_SERVER_REPAIROBJECT -- id 0x2003c, registered at 06d9c1b5.
// Factory FUN_06d9e3a0: operator new(0x2c) + ctor FUN_06d9e3e0. Vtable .rdata:06db524c =
// { 06d9af50, 06db0160, 06da6e40, 06dac2b0 }.
class CServerRepairObjectPacket : public CDAPacket {
public:
    CServerRepairObjectPacket() : CDAPacket(FLPACKET_SERVER_REPAIROBJECT) {
        m_Wire.objectID = 0;                      // +0x20
        m_Wire.equipID = 0;                       // +0x24
        m_Wire.points = 0;                        // +0x28
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0160
        return RPCEncodeWireThreeDwords(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06da6e40
        return RPCDecodeWireThreeDwords(*this, buffer, size, outLength);
    }
    void Dump(std::ostream& out) const override;   // 06dac2b0
    PayloadServerRepairObject m_Wire;   // +0x20
};
static_assert(sizeof(CServerRepairObjectPacket) == 0x2cu, "FLPACKET_SERVER_REPAIROBJECT is operator new(0x2c)");
static_assert(offsetof(CServerRepairObjectPacket, m_Wire) == 0x20u, "SERVER_REPAIROBJECT: payload at +0x20");

// FLPACKET_SERVER_SETNUMKILLS -- id 0x2003e, registered at 06d9c1cb.
// Factory FUN_06d9e410: operator new(0x24) + ctor FUN_06d9e450. Vtable .rdata:06db525c =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetNumKillsPacket : public CDAPacket {
public:
    CServerSetNumKillsPacket() : CDAPacket(FLPACKET_SERVER_SETNUMKILLS) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0310
        return RPCEncodeWireDword(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06db03f0
        return RPCDecodeWireDword(*this, buffer, size, outLength);
    }
    PayloadServerDword m_Wire;   // +0x20
};
static_assert(sizeof(CServerSetNumKillsPacket) == 0x24u, "FLPACKET_SERVER_SETNUMKILLS is operator new(0x24)");
static_assert(offsetof(CServerSetNumKillsPacket, m_Wire) == 0x20u, "SERVER_SETNUMKILLS: payload at +0x20");

// FLPACKET_SERVER_SETMISSIONSUCCESSES -- id 0x2003f, registered at 06d9c1e1.
// Factory FUN_06d9e480: operator new(0x24) + ctor FUN_06d9e4c0. Vtable .rdata:06db526c =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetMissionSuccessesPacket : public CDAPacket {
public:
    CServerSetMissionSuccessesPacket() : CDAPacket(FLPACKET_SERVER_SETMISSIONSUCCESSES) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0310
        return RPCEncodeWireDword(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06db03f0
        return RPCDecodeWireDword(*this, buffer, size, outLength);
    }
    PayloadServerDword m_Wire;   // +0x20
};
static_assert(sizeof(CServerSetMissionSuccessesPacket) == 0x24u, "FLPACKET_SERVER_SETMISSIONSUCCESSES is operator new(0x24)");
static_assert(offsetof(CServerSetMissionSuccessesPacket, m_Wire) == 0x20u, "SERVER_SETMISSIONSUCCESSES: payload at +0x20");

// FLPACKET_SERVER_SETMISSIONFAILURES -- id 0x20040, registered at 06d9c1f7.
// Factory FUN_06d9e4f0: operator new(0x24) + ctor FUN_06d9e530. Vtable .rdata:06db527c =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetMissionFailuresPacket : public CDAPacket {
public:
    CServerSetMissionFailuresPacket() : CDAPacket(FLPACKET_SERVER_SETMISSIONFAILURES) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0310
        return RPCEncodeWireDword(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06db03f0
        return RPCDecodeWireDword(*this, buffer, size, outLength);
    }
    PayloadServerDword m_Wire;   // +0x20
};
static_assert(sizeof(CServerSetMissionFailuresPacket) == 0x24u, "FLPACKET_SERVER_SETMISSIONFAILURES is operator new(0x24)");
static_assert(offsetof(CServerSetMissionFailuresPacket, m_Wire) == 0x20u, "SERVER_SETMISSIONFAILURES: payload at +0x20");

// FLPACKET_SERVER_BURNFUSE -- id 0x20041, registered at 06d9c20d.
// Factory FUN_06d9e560: operator new(0x3c) + ctor FUN_06d9e5a0. Vtable .rdata:06db528c =
// { 06d9af50, 06dac3c0, 06dac5c0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerBurnFusePacket : public CDAPacket {
public:
    CServerBurnFusePacket() : CDAPacket(FLPACKET_SERVER_BURNFUSE) {
        m_Wire.sourceID = 0;                      // +0x20
        m_Wire.objectID = 0;                      // +0x24
        m_Wire.fuseID = 0;                        // +0x28
        m_Wire.subObjID = SUBOBJ_ID_NONE;         // +0x2c; COMMON.DLL SUBOBJ_ID_NONE
        m_Wire.atTBits = 0;                       // +0x30
        m_Wire.lifetimeBits = 0xbf800000u;        // +0x34; -1.0f
        m_Wire.lit = 0;                          // +0x38
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06dac3c0
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06dac5c0
    PayloadServerBurnFuse m_Wire;   // +0x20
};
static_assert(sizeof(CServerBurnFusePacket) == 0x3cu, "FLPACKET_SERVER_BURNFUSE is operator new(0x3c)");
static_assert(offsetof(CServerBurnFusePacket, m_Wire) == 0x20u, "SERVER_BURNFUSE: payload at +0x20");

// FLPACKET_SERVER_CREATESOLAR -- id 0x20042, registered at 06d9c223.
// Factory FUN_06d9e5f0: operator new(0xb8) + ctor FUN_06d9e630. Vtable .rdata:06db529c =
// { 06d9e720, 06dac7c0, 06daca80, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerCreateSolarPacket : public CRPCCreateObjectPacket {
public:
    // FUN_06d9e630. m_Wire.header is built first, by RPCCreateObjectWire's constructors
    // (the head, with FUN_06d9cda0 inlined, then COMMON.DLL's list ctor at +0x74 and
    // DamageList ctor at +0x80); the body is the tail. +0x9e/+0x9f and affiliation /
    // attitude (+0xb0 / +0xb4) are not stored by retail's constructor and are not stored here.
    CServerCreateSolarPacket() : CRPCCreateObjectPacket(FLPACKET_SERVER_CREATESOLAR) {
        m_Wire.nameASize = 0;               // +0xa0
        m_Wire.nameABuffer = nullptr;       // +0xa4
        m_Wire.nameBSize = 0;               // +0xa8
        m_Wire.nameBBuffer = nullptr;       // +0xac
        m_Wire.destructible = 0;           // byte +0x9c
        m_Wire.markedBy = 0;               // byte +0x9d
    }
    // FUN_06d9e740
    ~CServerCreateSolarPacket() override {
        if (m_Wire.nameBBuffer != nullptr) {                     // 06d9e75c..06d9e76f (+0xac)
            ::operator delete(m_Wire.nameBBuffer);
        }
        if (m_Wire.nameABuffer != nullptr) {                     // 06d9e777..06d9e782 (+0xa4)
            ::operator delete(m_Wire.nameABuffer);
        }
        // 06d9e78a stores the abstract base vptr 06db3fb4; m_Wire.header's destructor and
        // ~CDAPacket follow.
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06dac7c0
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06daca80
    PayloadServerCreateSolar m_Wire;   // +0x20; retail's class is operator new(0xb8)
};
static_assert(sizeof(CServerCreateSolarPacket) == 0x20u + sizeof(PayloadServerCreateSolar),
              "FLPACKET_SERVER_CREATESOLAR: the payload member starts at +0x20");

// FLPACKET_SERVER_SETCOLLISIONGROUPS -- id 0x20048, registered at 06d9c239.
// Factory FUN_06d9e870: operator new(0x2c) + ctor FUN_06d9e8b0. Vtable .rdata:06db52ac =
// { 06da1130, 06dacca0, 06dacd70, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetCollisionGroupsPacket : public CRPCCollisionGroupPacket {
public:
    CServerSetCollisionGroupsPacket() : CRPCCollisionGroupPacket(FLPACKET_SERVER_SETCOLLISIONGROUPS) {
        RPCPacketBuildListSentinel(&m_Wire, 0x10u);   // operator new(0x10), m_Head
    }
};
static_assert(sizeof(CServerSetCollisionGroupsPacket) == 0x2cu, "FLPACKET_SERVER_SETCOLLISIONGROUPS is operator new(0x2c)");
static_assert(offsetof(CServerSetCollisionGroupsPacket, m_Wire) == 0x20u, "SERVER_SETCOLLISIONGROUPS: payload at +0x20");

// FLPACKET_SERVER_SETHULLSTATUS -- id 0x20049, registered at 06d9c24f.
// Factory FUN_06d9e990: operator new(0x24) + ctor FUN_06d9e9d0. Vtable .rdata:06db52bc =
// { 06d9af50, 06db1cd0, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetHullStatusPacket : public CDAPacket {
public:
    CServerSetHullStatusPacket() : CDAPacket(FLPACKET_SERVER_SETHULLSTATUS) {
        m_Wire.hullStatus = 0.0f;                 // +0x20
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db1cd0
        return RPCEncodeWireFloat(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06db03f0
        return RPCDecodeWireDword(*this, buffer, size, outLength);
    }
    PayloadServerSetHullStatus m_Wire;   // +0x20
};
static_assert(sizeof(CServerSetHullStatusPacket) == 0x24u, "FLPACKET_SERVER_SETHULLSTATUS is operator new(0x24)");
static_assert(offsetof(CServerSetHullStatusPacket, m_Wire) == 0x20u, "SERVER_SETHULLSTATUS: payload at +0x20");

// FLPACKET_SERVER_SETGUIDEDTARGET -- id 0x2004a, registered at 06d9c265.
// Factory FUN_06d9ea00: operator new(0x2c) + ctor FUN_06d9ea40. Vtable .rdata:06db52cc =
// { 06d9af50, 06daaf90, 06dacea0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetGuidedTargetPacket : public CDAPacket {
public:
    CServerSetGuidedTargetPacket() : CDAPacket(FLPACKET_SERVER_SETGUIDEDTARGET) {
        m_Wire.guidedID = 0;                      // +0x20
        m_Wire.targetID = 0;                      // +0x24
        m_Wire.targetSubObjID = 0;                // +0x28
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06daaf90
        return RPCEncodeWireDwordDwordWord(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06dacea0
        return RPCDecodeWireDwordDwordWord(*this, buffer, size, outLength);
    }
    PayloadServerSetGuidedTarget m_Wire;   // +0x20
};
static_assert(sizeof(CServerSetGuidedTargetPacket) == 0x2cu, "FLPACKET_SERVER_SETGUIDEDTARGET is operator new(0x2c)");
static_assert(offsetof(CServerSetGuidedTargetPacket, m_Wire) == 0x20u, "SERVER_SETGUIDEDTARGET: payload at +0x20");

// FLPACKET_SERVER_SENDCOMM -- id 0x2004f, registered at 06d9c27b.
// Factory FUN_06d9ea70: operator new(0x78) + ctor FUN_06d9eab0. Vtable .rdata:06db52dc =
// { 06d9eaf0, 06dad000, 06dad320, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSendCommPacket : public CDAPacket {
public:
    CServerSendCommPacket() : CDAPacket(FLPACKET_SERVER_SENDCOMM) {
        m_Wire.commCostume.head = 0;                     // +0x2c
        m_Wire.commCostume.body = 0;                     // +0x30
        m_Wire.commCostume.leftHand = 0;                 // +0x34
        m_Wire.commCostume.rightHand = 0;                // +0x38
        m_Wire.commCostume.count = 0;                    // +0x5c
        m_Wire.textIDs = nullptr;                  // +0x64
        m_Wire.receiverIsOwnShip = 1u;           // +0x74
    }
    // FUN_06d9eb10
    ~CServerSendCommPacket() override {
        if (m_Wire.textIDs != nullptr) {   // 06d9eb13..06d9eb21
            ::operator delete(m_Wire.textIDs);
        }
        m_Wire.textIDs = nullptr;           // unconditional
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06dad000
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06dad320
    PayloadServerSendComm m_Wire;   // +0x20
};
static_assert(sizeof(CServerSendCommPacket) == 0x78u, "FLPACKET_SERVER_SENDCOMM is operator new(0x78)");
static_assert(offsetof(CServerSendCommPacket, m_Wire) == 0x20u, "SERVER_SENDCOMM: payload at +0x20");
static_assert(offsetof(CServerSendCommPacket, m_Wire.textIDs) == 0x64u, "SERVER_SENDCOMM: +0x64");

// FLPACKET_SERVER_USE_ITEM -- id 0x20051, registered at 06d9c291.
// Factory FUN_06d9eb40: operator new(0x28) + ctor FUN_06d9eb80. Vtable .rdata:06db52ec =
// { 06d9af50, 06db19b0, 06dad690, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerUseItemPacket : public CDAPacket {
public:
    CServerUseItemPacket() : CDAPacket(FLPACKET_SERVER_USE_ITEM) {
        m_Wire.objectID = 0;                      // +0x20
        m_Wire.equipID = 0;                       // +0x24
        m_Wire.count = 0;                         // +0x26
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db19b0
        return RPCEncodeWireDwordWordWord(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06dad690
        return RPCDecodeWireDwordWordWord(*this, buffer, size, outLength);
    }
    PayloadServerUseItem m_Wire;   // +0x20
};
static_assert(sizeof(CServerUseItemPacket) == 0x28u, "FLPACKET_SERVER_USE_ITEM is operator new(0x28)");
static_assert(offsetof(CServerUseItemPacket, m_Wire) == 0x20u, "SERVER_USE_ITEM: payload at +0x20");

// FLPACKET_SERVER_SCANNOTIFY -- id 0x20039, registered at 06d9c2a7.
// Factory FUN_06d9ebb0: operator new(0x28) + ctor FUN_06d9ebf0. Vtable .rdata:06db52fc =
// { 06d9af50, 06da9110, 06d95d40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerScanNotifyPacket : public CDAPacket {
public:
    CServerScanNotifyPacket() : CDAPacket(FLPACKET_SERVER_SCANNOTIFY) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06da9110
        return RPCEncodeWireDwordPair(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06d95d40
        return RPCDecodeWireDwordPair(*this, buffer, size, outLength);
    }
    PayloadServerDwordPair m_Wire;   // +0x20
};
static_assert(sizeof(CServerScanNotifyPacket) == 0x28u, "FLPACKET_SERVER_SCANNOTIFY is operator new(0x28)");
static_assert(offsetof(CServerScanNotifyPacket, m_Wire) == 0x20u, "SERVER_SCANNOTIFY: payload at +0x20");

// FLPACKET_SERVER_PLAYERLIST -- id 0x20052, registered at 06d9c2bd.
// Factory FUN_06d9ec20: operator new(0x30) + ctor FUN_06d9ec60. Vtable .rdata:06db4038 =
// { 06d99930, 06d99990, 06d99b60, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerPlayerListPacket : public CDAPacket {
public:
    CServerPlayerListPacket() : CDAPacket(FLPACKET_SERVER_PLAYERLIST) {
        m_Wire.kind = PLAYER_LIST_KIND_NONE;            // +0x20
        m_Wire.name = nullptr;                    // +0x24
        m_Wire.playerID = 0;                      // +0x28
        m_Wire.alreadyPresent = 0;               // +0x2c
    }
    // FUN_06d99900
    ~CServerPlayerListPacket() override {
        // Retail zeroes m_Wire.playerID (06d9990e) and, after the free, m_Wire.name (06d99921).
        m_Wire.playerID = 0;
        if (m_Wire.name != nullptr) {   // 06d99903..06d99915
            ::free(m_Wire.name);          // MSVCRT free, not delete
            m_Wire.name = nullptr;
        }
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06d99990
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06d99b60
    PayloadServerPlayerList m_Wire;   // +0x20
};
static_assert(sizeof(CServerPlayerListPacket) == 0x30u, "FLPACKET_SERVER_PLAYERLIST is operator new(0x30)");
static_assert(offsetof(CServerPlayerListPacket, m_Wire) == 0x20u, "SERVER_PLAYERLIST: payload at +0x20");
static_assert(offsetof(CServerPlayerListPacket, m_Wire.playerID) == 0x28u, "SERVER_PLAYERLIST: +0x28");
static_assert(offsetof(CServerPlayerListPacket, m_Wire.name) == 0x24u, "SERVER_PLAYERLIST: +0x24");

// FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE -- id 0x2003d, registered at 06d9c2d3.
// Factory FUN_06d9eca0: operator new(0x2c) + ctor FUN_06d9ece0. Vtable .rdata:06db3c70 =
// { 06d8f820, 06d8f840, 06d8f970, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerRemoteObjectCargoUpdatePacket : public CRPCEquipListPacket {
public:
    CServerRemoteObjectCargoUpdatePacket() : CRPCEquipListPacket(FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE) {
        m_EquipHandle = nullptr;                  // +0x20
        m_Flag = 0;                               // +0x24
        m_ObjectID = 0;                           // +0x28
    }
    // FUN_06d8f810
    ~CServerRemoteObjectCargoUpdatePacket() override {
        // Own vptr store, then JMP FUN_06da21d0 -- ~CRPCEquipListPacket.
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06d8f840
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06d8f970
    // The rest of PayloadServerRemoteObjectCargoUpdate; its +0x00 is equipHandle.
    unsigned char m_Flag;          // +0x24  always 1 from Server.dll, never read by the receiver
    unsigned char Pad_0x25[3];   // +0x25
    unsigned int m_ObjectID;       // +0x28  the ship whose cargo is synced
};
static_assert(sizeof(CServerRemoteObjectCargoUpdatePacket) == 0x2cu, "FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE is operator new(0x2c)");
static_assert(offsetof(CServerRemoteObjectCargoUpdatePacket, m_Flag) == 0x20u + offsetof(PayloadServerRemoteObjectCargoUpdate, flag),
              "SERVER_REMOTEOBJECTCARGOUPDATE: m_Flag at +0x24");
static_assert(offsetof(CServerRemoteObjectCargoUpdatePacket, m_ObjectID) == 0x20u + offsetof(PayloadServerRemoteObjectCargoUpdate, objectID),
              "SERVER_REMOTEOBJECTCARGOUPDATE: m_ObjectID at +0x28");

// FLPACKET_SERVER_MISCOBJUPDATE -- id 0x20054, registered at 06d9c2e9.
// Factory FUN_06d9ed80: operator new(0x6c) + ctor FUN_06d9edc0. Vtable .rdata:06db4018 =
// { 06d98aa0, 06d98d30, 06d990d0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerMiscObjUpdatePacket : public CDAPacket {
public:
    CServerMiscObjUpdatePacket() : CDAPacket(FLPACKET_SERVER_MISCOBJUPDATE) {
        m_Wire.m_ObjectID = 0;
        m_Wire.m_GroupID = 0;
        m_Wire.m_Flags = 0;
        m_Wire.m_PlayerID = 0;
        m_Wire.m_MissionID = 0;
        m_Wire.m_MissionSetBy = 0;
        m_Wire.Field_0x30 = 0;
        m_Wire.m_Affiliation = kNoAffiliation;
        m_Wire.m_Rank = 0;
        m_Wire.m_SystemID = 0;
        m_Wire.m_IDCount = 0;
    }
    // FUN_06d98a30
    ~CServerMiscObjUpdatePacket() override {
        // Retail frees the vector at +0x5c first, then the string at +0x44. Both are real
        // std members here, destroyed in reverse declaration order: m_IDs, then m_Text -- the
        // same order.
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06d98d30
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06d990d0
    CPayloadServerMiscObjUpdate m_Wire;   // +0x20
};
static_assert(sizeof(CServerMiscObjUpdatePacket) == 0x20u + sizeof(CPayloadServerMiscObjUpdate),
              "FLPACKET_SERVER_MISCOBJUPDATE: the payload member starts at +0x20");

// FLPACKET_SERVER_FORMATION_UPDATE -- id 0x20053, registered at 06d9c2ff.
// Factory FUN_06d9ed10: operator new(0x30) + ctor FUN_06d9ed50. Vtable .rdata:06db530c =
// { 06d9af50, 06db14f0, 06dad820, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerFormationUpdatePacket : public CDAPacket {
public:
    CServerFormationUpdatePacket() : CDAPacket(FLPACKET_SERVER_FORMATION_UPDATE) {
        m_Wire.leaderID = 0;                      // +0x20
        m_Wire.offset.x = 0.0f;                   // +0x24
        m_Wire.offset.y = 0.0f;                   // +0x28
        m_Wire.offset.z = 0.0f;                   // +0x2c
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db14f0
        return RPCEncodeWireDwordBlock12(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06dad820
        return RPCDecodeWireDwordBlock12(*this, buffer, size, outLength);
    }
    PayloadServerFormationUpdate m_Wire;   // +0x20
};
static_assert(sizeof(CServerFormationUpdatePacket) == 0x30u, "FLPACKET_SERVER_FORMATION_UPDATE is operator new(0x30)");
static_assert(offsetof(CServerFormationUpdatePacket, m_Wire) == 0x20u, "SERVER_FORMATION_UPDATE: payload at +0x20");

// FLPACKET_SERVER_OBJECTCARGOUPDATE -- id 0x20055, registered at 06d9c315.
// Factory FUN_06d9ee30: operator new(0x34) + ctor FUN_06d9ee70. Vtable .rdata:06db531c =
// { 06d9eeb0, 06dad9b0, 06dadb80, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerObjectCargoUpdatePacket : public CDAPacket {
public:
    CServerObjectCargoUpdatePacket() : CDAPacket(FLPACKET_SERVER_OBJECTCARGOUPDATE) {
        m_Wire.objectID = 0;                      // +0x20
        m_Wire.archID = 0;                        // +0x24
        m_Wire.equipID = 0;                       // +0x28
        m_Wire.count = 1u;                        // +0x2a
        m_Wire.status = 1.0f;                     // +0x2c
        m_Wire.mission = 0;                      // +0x30
    }
    // FUN_06dad9a0
    ~CServerObjectCargoUpdatePacket() override {
        // Own vptr store, then straight into CDAPacket's dtor: nothing to free.
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06dad9b0
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06dadb80
    PayloadServerObjectCargoUpdate m_Wire;   // +0x20
};
static_assert(sizeof(CServerObjectCargoUpdatePacket) == 0x34u, "FLPACKET_SERVER_OBJECTCARGOUPDATE is operator new(0x34)");
static_assert(offsetof(CServerObjectCargoUpdatePacket, m_Wire) == 0x20u, "SERVER_OBJECTCARGOUPDATE: payload at +0x20");

// FLPACKET_SERVER_SENDNNMESSAGE -- id 0x20056, registered at 06d9c32b.
// Factory FUN_06d9eed0: operator new(0x24) + ctor FUN_06d9ef10. Vtable .rdata:06db532c =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSendNNMessagePacket : public CDAPacket {
public:
    CServerSendNNMessagePacket() : CDAPacket(FLPACKET_SERVER_SENDNNMESSAGE) {
        m_Wire.Field_0x00 = 0;                    // +0x20
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0310
        return RPCEncodeWireDword(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06db03f0
        return RPCDecodeWireDword(*this, buffer, size, outLength);
    }
    PayloadServerDword m_Wire;   // +0x20
};
static_assert(sizeof(CServerSendNNMessagePacket) == 0x24u, "FLPACKET_SERVER_SENDNNMESSAGE is operator new(0x24)");
static_assert(offsetof(CServerSendNNMessagePacket, m_Wire) == 0x20u, "SERVER_SENDNNMESSAGE: payload at +0x20");

// FLPACKET_SERVER_SET_MUSIC -- id 0x20057, registered at 06d9c341.
// Factory FUN_06d9ef40: operator new(0x38) + ctor FUN_06d9ef80. Vtable .rdata:06db533c =
// { 06d9af50, 06dadd60, 06dadf30, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetMusicPacket : public CDAPacket {
public:
    CServerSetMusicPacket() : CDAPacket(FLPACKET_SERVER_SET_MUSIC) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06dadd60
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06dadf30
    PayloadServerSetMusic m_Wire;   // +0x20
};
static_assert(sizeof(CServerSetMusicPacket) == 0x38u, "FLPACKET_SERVER_SET_MUSIC is operator new(0x38)");
static_assert(offsetof(CServerSetMusicPacket, m_Wire) == 0x20u, "SERVER_SET_MUSIC: payload at +0x20");

// FLPACKET_SERVER_CANCEL_MUSIC -- id 0x20058, registered at 06d9c357.
// Factory FUN_06d9efb0: operator new(0x20) + ctor FUN_06d9eff0. Vtable .rdata:06db534c =
// { 06d9af50, 06dae0d0, 06dabad0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerCancelMusicPacket : public CDAPacket {
public:
    CServerCancelMusicPacket() : CDAPacket(FLPACKET_SERVER_CANCEL_MUSIC) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06dae0d0
        return RPCEncodeWireEmpty(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06dabad0
        return RPCDecodeWireEmpty(*this, buffer, size, outLength);
    }
};
static_assert(sizeof(CServerCancelMusicPacket) == 0x20u, "FLPACKET_SERVER_CANCEL_MUSIC is operator new(0x20)");

// FLPACKET_SERVER_PLAY_SOUND_EFFECT -- id 0x20059, registered at 06d9c36d.
// Factory FUN_06d9f020: operator new(0x24) + ctor FUN_06d9f060. Vtable .rdata:06db535c =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerPlaySoundEffectPacket : public CDAPacket {
public:
    CServerPlaySoundEffectPacket() : CDAPacket(FLPACKET_SERVER_PLAY_SOUND_EFFECT) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0310
        return RPCEncodeWireDword(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06db03f0
        return RPCDecodeWireDword(*this, buffer, size, outLength);
    }
    PayloadServerDword m_Wire;   // +0x20
};
static_assert(sizeof(CServerPlaySoundEffectPacket) == 0x24u, "FLPACKET_SERVER_PLAY_SOUND_EFFECT is operator new(0x24)");
static_assert(offsetof(CServerPlaySoundEffectPacket, m_Wire) == 0x20u, "SERVER_PLAY_SOUND_EFFECT: payload at +0x20");

// ===========================================================================
// Channel 3 -- the classes registered by FUN_06d9f100, in its registration order.
// ===========================================================================

// FLPACKET_CLIENT_REQCHANGECASH -- id 0x3001c, registered at 06d9f10d.
// Factory FUN_06d9f640: operator new(0x24) + ctor FUN_06da0570. Vtable .rdata:06db5af4 =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestChangeCashPacket : public CDAPacket {
public:
    CClientRequestChangeCashPacket() : CDAPacket(FLPACKET_CLIENT_REQCHANGECASH) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0310
        return RPCEncodeWireDword(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06db03f0
        return RPCDecodeWireDword(*this, buffer, size, outLength);
    }
    PayloadClientDword m_Wire;   // +0x20
};
static_assert(sizeof(CClientRequestChangeCashPacket) == 0x24u, "FLPACKET_CLIENT_REQCHANGECASH is operator new(0x24)");
static_assert(offsetof(CClientRequestChangeCashPacket, m_Wire) == 0x20u, "CLIENT_REQCHANGECASH: payload at +0x20");

// FLPACKET_CLIENT_REQSETCASH -- id 0x3001b, registered at 06d9f123.
// Factory FUN_06d9f840: operator new(0x24) + ctor FUN_06da05a0. Vtable .rdata:06db5b04 =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestSetCashPacket : public CDAPacket {
public:
    CClientRequestSetCashPacket() : CDAPacket(FLPACKET_CLIENT_REQSETCASH) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0310
        return RPCEncodeWireDword(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06db03f0
        return RPCDecodeWireDword(*this, buffer, size, outLength);
    }
    PayloadClientDword m_Wire;   // +0x20
};
static_assert(sizeof(CClientRequestSetCashPacket) == 0x24u, "FLPACKET_CLIENT_REQSETCASH is operator new(0x24)");
static_assert(offsetof(CClientRequestSetCashPacket, m_Wire) == 0x20u, "CLIENT_REQSETCASH: payload at +0x20");

// FLPACKET_CLIENT_REQREMOVEITEM -- id 0x30019, registered at 06d9f139.
// Factory FUN_06d9f880: operator new(0x28) + ctor FUN_06da05d0. Vtable .rdata:06db5b14 =
// { 06da0600, 06da9110, 06d95d40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestRemoveItemPacket : public CDAPacket {
public:
    CClientRequestRemoveItemPacket() : CDAPacket(FLPACKET_CLIENT_REQREMOVEITEM) {
        m_Wire.equipID = 0;                       // +0x20
        m_Wire.count = 0xffffffffu;               // +0x24
    }
    // FUN_06dae240
    ~CClientRequestRemoveItemPacket() override {
        // Own vptr store, then straight into CDAPacket's dtor: nothing to free.
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06da9110
        return RPCEncodeWireDwordPair(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06d95d40
        return RPCDecodeWireDwordPair(*this, buffer, size, outLength);
    }
    PayloadClientReqRemoveItem m_Wire;   // +0x20
};
static_assert(sizeof(CClientRequestRemoveItemPacket) == 0x28u, "FLPACKET_CLIENT_REQREMOVEITEM is operator new(0x28)");
static_assert(offsetof(CClientRequestRemoveItemPacket, m_Wire) == 0x20u, "CLIENT_REQREMOVEITEM: payload at +0x20");

// FLPACKET_CLIENT_REQMODIFYITEM -- id 0x3001a, registered at 06d9f14f.
// Factory FUN_06d9f900: operator new(0x38) + ctor FUN_06da0660. Vtable .rdata:06db4070 =
// { 06d9a200, 06d9a220, 06d9a410, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestModifyItemPacket : public CDAPacket {
public:
    CClientRequestModifyItemPacket() : CDAPacket(FLPACKET_CLIENT_REQMODIFYITEM) {
        m_Wire.count = 0;                         // +0x20
        m_Wire.hardpointSize = 0;                 // +0x24
        m_Wire.equipID = 0;                       // +0x28
        m_Wire.health = 0.0f;                     // +0x2c
        m_Wire.mounted = 0;                      // +0x30
        m_Wire.hardpoint = nullptr;               // +0x34
    }
    // FUN_06d9a1d0
    ~CClientRequestModifyItemPacket() override {
        if (m_Wire.hardpoint != nullptr) {   // 06d9a1d3..06d9a1e1
            ::operator delete(m_Wire.hardpoint);
        }
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06d9a220
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06d9a410
    PayloadClientReqModifyItem m_Wire;   // +0x20
};
static_assert(sizeof(CClientRequestModifyItemPacket) == 0x38u, "FLPACKET_CLIENT_REQMODIFYITEM is operator new(0x38)");
static_assert(offsetof(CClientRequestModifyItemPacket, m_Wire) == 0x20u, "CLIENT_REQMODIFYITEM: payload at +0x20");
static_assert(offsetof(CClientRequestModifyItemPacket, m_Wire.hardpoint) == 0x34u, "CLIENT_REQMODIFYITEM: +0x34");

// FLPACKET_CLIENT_REQCARGO -- id 0x30017, registered at 06d9f165.
// Factory FUN_06d9f940: operator new(0x24) + ctor FUN_06da06a0. Vtable .rdata:06db3dfc =
// { 06d95d00, 06d916a0, 06d95bf0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestCargoPacket : public CRPCEquipListPacket {
public:
    CClientRequestCargoPacket() : CRPCEquipListPacket(FLPACKET_CLIENT_REQCARGO) {
        m_EquipHandle = nullptr;                  // +0x20
    }
    // FUN_06d95cf0
    ~CClientRequestCargoPacket() override {
        // Own vptr store, then JMP FUN_06da21d0 -- ~CRPCEquipListPacket.
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06d916a0
        return EncodeWireEquipList(bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06d95bf0
        return DecodeWireEquipList(buffer, size, outLength);
    }
};
static_assert(sizeof(CClientRequestCargoPacket) == 0x24u, "FLPACKET_CLIENT_REQCARGO is operator new(0x24)");

// FLPACKET_CLIENT_REQADDITEM -- id 0x30018, registered at 06d9f17b.
// Factory FUN_06d9f8c0: operator new(0x38) + ctor FUN_06da0620. Vtable .rdata:06db4054 =
// { 06d99d70, 06d99d90, 06d99f80, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestAddItemPacket : public CDAPacket {
public:
    CClientRequestAddItemPacket() : CDAPacket(FLPACKET_CLIENT_REQADDITEM) {
        m_Wire.archID = 0;                        // +0x20
        m_Wire.count = 0;                         // +0x24
        m_Wire.hardpointSize = 0;                 // +0x28
        m_Wire.health = 0.0f;                     // +0x2c
        m_Wire.mounted = 0;                      // +0x30
        m_Wire.hardpoint = nullptr;               // +0x34
    }
    // FUN_06d99d40
    ~CClientRequestAddItemPacket() override {
        if (m_Wire.hardpoint != nullptr) {   // 06d99d43..06d99d51
            ::operator delete(m_Wire.hardpoint);
        }
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06d99d90
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06d99f80
    PayloadClientReqAddItem m_Wire;   // +0x20
};
static_assert(sizeof(CClientRequestAddItemPacket) == 0x38u, "FLPACKET_CLIENT_REQADDITEM is operator new(0x38)");
static_assert(offsetof(CClientRequestAddItemPacket, m_Wire) == 0x20u, "CLIENT_REQADDITEM: payload at +0x20");
static_assert(offsetof(CClientRequestAddItemPacket, m_Wire.hardpoint) == 0x34u, "CLIENT_REQADDITEM: +0x34");

// FLPACKET_CLIENT_REQSHIPARCH -- id 0x30015, registered at 06d9f191.
// Factory FUN_06d9f9c0: operator new(0x24) + ctor FUN_06da0730. Vtable .rdata:06db5b34 =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestShipArchPacket : public CDAPacket {
public:
    CClientRequestShipArchPacket() : CDAPacket(FLPACKET_CLIENT_REQSHIPARCH) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0310
        return RPCEncodeWireDword(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06db03f0
        return RPCDecodeWireDword(*this, buffer, size, outLength);
    }
    PayloadClientDword m_Wire;   // +0x20
};
static_assert(sizeof(CClientRequestShipArchPacket) == 0x24u, "FLPACKET_CLIENT_REQSHIPARCH is operator new(0x24)");
static_assert(offsetof(CClientRequestShipArchPacket, m_Wire) == 0x20u, "CLIENT_REQSHIPARCH: payload at +0x20");

// FLPACKET_CLIENT_REQEQUIPMENT -- id 0x30016, registered at 06d9f1a7.
// Factory FUN_06d9f980: operator new(0x24) + ctor FUN_06da0700. Vtable .rdata:06db3de0 =
// { 06d95bd0, 06d916a0, 06d95bf0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestEquipmentPacket : public CRPCEquipListPacket {
public:
    CClientRequestEquipmentPacket() : CRPCEquipListPacket(FLPACKET_CLIENT_REQEQUIPMENT) {
        m_EquipHandle = nullptr;                  // +0x20
    }
    // FUN_06d95bc0
    ~CClientRequestEquipmentPacket() override {
        // Own vptr store, then JMP FUN_06da21d0 -- ~CRPCEquipListPacket.
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06d916a0
        return EncodeWireEquipList(bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06d95bf0
        return DecodeWireEquipList(buffer, size, outLength);
    }
};
static_assert(sizeof(CClientRequestEquipmentPacket) == 0x24u, "FLPACKET_CLIENT_REQEQUIPMENT is operator new(0x24)");

// FLPACKET_CLIENT_MUNCOLLISION -- id 0x30003, registered at 06d9f1bd.
// Factory FUN_06d9fbc0: operator new(0x3c) + ctor FUN_06da0790. Vtable .rdata:06db5b54 =
// { 06d9af50, 06dae280, 06dae430, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientMunitionCollisionPacket : public CDAPacket {
public:
    CClientMunitionCollisionPacket() : CDAPacket(FLPACKET_CLIENT_MUNCOLLISION) {
        m_Wire.projectileArchID = 0;              // +0x20
        m_Wire.attackerID = 0;                    // +0x24
        m_Wire.objectID = 0;                      // +0x28
        m_Wire.subObjID = SUBOBJ_ID_NONE;         // +0x2c; COMMON.DLL SUBOBJ_ID_NONE
        m_Wire.hitPosX = 0;                       // +0x30
        m_Wire.hitPosY = 0;                       // +0x34
        m_Wire.hitPosZ = 0;                       // +0x38
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06dae280
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06dae430
    PayloadClientMunCollision m_Wire;   // +0x20
};
static_assert(sizeof(CClientMunitionCollisionPacket) == 0x3cu, "FLPACKET_CLIENT_MUNCOLLISION is operator new(0x3c)");
static_assert(offsetof(CClientMunitionCollisionPacket, m_Wire) == 0x20u, "CLIENT_MUNCOLLISION: payload at +0x20");

// FLPACKET_CLIENT_BADLANDSOBJCOLLISION -- id 0x3003d, registered at 06d9f1d3.
// Factory FUN_06d9fc00: operator new(0x2c) + ctor FUN_06da07e0. Vtable .rdata:06db5b64 =
// { 06d9af50, 06dae620, 06da78d0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientBadlandsObjectCollisionPacket : public CDAPacket {
public:
    CClientBadlandsObjectCollisionPacket() : CDAPacket(FLPACKET_CLIENT_BADLANDSOBJCOLLISION) {
        m_Wire.objectID = 0;                      // +0x20
        m_Wire.subObjID = 0;                      // +0x24
        m_Wire.badLandsObjID = 0;                 // +0x28
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06dae620
        return RPCEncodeWireDwordWordDword(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06da78d0
        return RPCDecodeWireDwordWordDword(*this, buffer, size, outLength);
    }
    PayloadClientBadLandsObjCollision m_Wire;   // +0x20
};
static_assert(sizeof(CClientBadlandsObjectCollisionPacket) == 0x2cu, "FLPACKET_CLIENT_BADLANDSOBJCOLLISION is operator new(0x2c)");
static_assert(offsetof(CClientBadlandsObjectCollisionPacket, m_Wire) == 0x20u, "CLIENT_BADLANDSOBJCOLLISION: payload at +0x20");

// FLPACKET_CLIENT_OBJCOLLISION -- id 0x3000c, registered at 06d9f1e9.
// Factory FUN_06d9fc40: operator new(0x34) + ctor FUN_06da0810. Vtable .rdata:06db5b74 =
// { 06d9af50, 06dae770, 06dae910, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientObjectCollisionPacket : public CDAPacket {
public:
    CClientObjectCollisionPacket() : CDAPacket(FLPACKET_CLIENT_OBJCOLLISION) {
        m_Wire.objectID = 0;                      // +0x20
        m_Wire.subObjID = 0;                      // +0x24
        m_Wire.targetObjectID = 0;                // +0x28
        m_Wire.targetSubObjID = 0;                // +0x2c
        m_Wire.damageBits = 0;                    // +0x30
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06dae770
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06dae910
    PayloadClientObjCollision m_Wire;   // +0x20
};
static_assert(sizeof(CClientObjectCollisionPacket) == 0x34u, "FLPACKET_CLIENT_OBJCOLLISION is operator new(0x34)");
static_assert(offsetof(CClientObjectCollisionPacket, m_Wire) == 0x20u, "CLIENT_OBJCOLLISION: payload at +0x20");

// FLPACKET_CLIENT_REQUEST_EVENT -- id 0x30031, registered at 06d9f1ff.
// Factory FUN_06d9fc80: operator new(0x34) + ctor FUN_06da1050. Vtable .rdata:06db5dd4 =
// { 06d9af50, 06daa240, 06daa3e0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestEventPacket : public CDAPacket {
public:
    CClientRequestEventPacket() : CDAPacket(FLPACKET_CLIENT_REQUEST_EVENT) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06daa240
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06daa3e0
    PayloadClientRequestEvent m_Wire;   // +0x20
};
static_assert(sizeof(CClientRequestEventPacket) == 0x34u, "FLPACKET_CLIENT_REQUEST_EVENT is operator new(0x34)");
static_assert(offsetof(CClientRequestEventPacket, m_Wire) == 0x20u, "CLIENT_REQUEST_EVENT: payload at +0x20");

// FLPACKET_CLIENT_REQUEST_CANCEL -- id 0x30032, registered at 06d9f215.
// Factory FUN_06d9fcc0: operator new(0x30) + ctor FUN_06da1080. Vtable .rdata:06db5de4 =
// { 06d9af50, 06daa560, 06daa6d0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestCancelPacket : public CDAPacket {
public:
    CClientRequestCancelPacket() : CDAPacket(FLPACKET_CLIENT_REQUEST_CANCEL) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06daa560
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06daa6d0
    PayloadClientRequestCancel m_Wire;   // +0x20
};
static_assert(sizeof(CClientRequestCancelPacket) == 0x30u, "FLPACKET_CLIENT_REQUEST_CANCEL is operator new(0x30)");
static_assert(offsetof(CClientRequestCancelPacket, m_Wire) == 0x20u, "CLIENT_REQUEST_CANCEL: payload at +0x20");

// FLPACKET_CLIENT_CARGOSCAN -- id 0x3002b, registered at 06d9f22b.
// Factory FUN_06d9fd00: operator new(0x28) + ctor FUN_06da06d0. Vtable .rdata:06db5b24 =
// { 06d9af50, 06da9110, 06d95d40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientCargoScanPacket : public CDAPacket {
public:
    CClientCargoScanPacket() : CDAPacket(FLPACKET_CLIENT_CARGOSCAN) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06da9110
        return RPCEncodeWireDwordPair(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06d95d40
        return RPCDecodeWireDwordPair(*this, buffer, size, outLength);
    }
    PayloadClientScanCargo m_Wire;   // +0x20
};
static_assert(sizeof(CClientCargoScanPacket) == 0x28u, "FLPACKET_CLIENT_CARGOSCAN is operator new(0x28)");
static_assert(offsetof(CClientCargoScanPacket, m_Wire) == 0x20u, "CLIENT_CARGOSCAN: payload at +0x20");

// FLPACKET_CLIENT_REQUESTLAUNCH -- id 0x30004, registered at 06d9f241.
// Factory FUN_06d9ffc0: operator new(0x24) + ctor FUN_06da0a30. Vtable .rdata:06db5c14 =
// { 06d9af50, 06db0310, 06db03f0, 06daf370 }.
class CClientRequestLaunchPacket : public CDAPacket {
public:
    CClientRequestLaunchPacket() : CDAPacket(FLPACKET_CLIENT_REQUESTLAUNCH) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0310
        return RPCEncodeWireDword(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06db03f0
        return RPCDecodeWireDword(*this, buffer, size, outLength);
    }
    void Dump(std::ostream& out) const override;   // 06daf370
    PayloadClientDword m_Wire;   // +0x20
};
static_assert(sizeof(CClientRequestLaunchPacket) == 0x24u, "FLPACKET_CLIENT_REQUESTLAUNCH is operator new(0x24)");
static_assert(offsetof(CClientRequestLaunchPacket, m_Wire) == 0x20u, "CLIENT_REQUESTLAUNCH: payload at +0x20");

// FLPACKET_CLIENT_REQUESTCHARINFO -- id 0x30005, registered at 06d9f257.
// Factory FUN_06da0040: operator new(0x20) + ctor FUN_06da0af0. Vtable .rdata:06db5c44 =
// { 06d9af50, 06da13d0, 06da1470, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestCharInfoPacket : public CDAPacket {
public:
    CClientRequestCharInfoPacket() : CDAPacket(FLPACKET_CLIENT_REQUESTCHARINFO) {
    }
};
static_assert(sizeof(CClientRequestCharInfoPacket) == 0x20u, "FLPACKET_CLIENT_REQUESTCHARINFO is operator new(0x20)");

// FLPACKET_CLIENT_SKIP_AUTOSAVE -- id 0x30042, registered at 06d9f26d.
// Factory FUN_06da0080: operator new(0x20) + ctor FUN_06da0b20. Vtable .rdata:06db5c54 =
// { 06d9af50, 06da13d0, 06da1470, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientSkipAutosavePacket : public CDAPacket {
public:
    CClientSkipAutosavePacket() : CDAPacket(FLPACKET_CLIENT_SKIP_AUTOSAVE) {
    }
};
static_assert(sizeof(CClientSkipAutosavePacket) == 0x20u, "FLPACKET_CLIENT_SKIP_AUTOSAVE is operator new(0x20)");

// FLPACKET_CLIENT_SELECTCHARACTER -- id 0x30006, registered at 06d9f283.
// Factory FUN_06da00c0: operator new(0x220) + ctor FUN_06da0be0. Vtable .rdata:06db5c94 =
// { 06d9af50, 06daf830, 06daf970, 06dafab0 }.
class CClientSelectCharacterPacket : public CRPCCharacterIDPacket {
public:
    CClientSelectCharacterPacket() : CRPCCharacterIDPacket(FLPACKET_CLIENT_SELECTCHARACTER) {
        m_CharacterID[0] = 0;                     // +0x20
    }
};
static_assert(sizeof(CClientSelectCharacterPacket) == 0x220u, "FLPACKET_CLIENT_SELECTCHARACTER is operator new(0x220)");
static_assert(offsetof(CClientSelectCharacterPacket, m_CharacterID) == 0x20u, "CLIENT_SELECTCHARACTER: payload at +0x20");

// FLPACKET_CLIENT_COMMCOMPLETE -- id 0x30037, registered at 06d9f299.
// Factory FUN_06da0100: operator new(0x30) + ctor FUN_06da0a90. Vtable .rdata:06db5c24 =
// { 06d9af50, 06daffc0, 06d9ab00, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientCommCompletePacket : public CDAPacket {
public:
    CClientCommCompletePacket() : CDAPacket(FLPACKET_CLIENT_COMMCOMPLETE) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06daffc0
        return RPCEncodeWireFourDwords(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06d9ab00
        return RPCDecodeWireFourDwords(*this, buffer, size, outLength);
    }
    PayloadClientCommComplete m_Wire;   // +0x20
};
static_assert(sizeof(CClientCommCompletePacket) == 0x30u, "FLPACKET_CLIENT_COMMCOMPLETE is operator new(0x30)");
static_assert(offsetof(CClientCommCompletePacket, m_Wire) == 0x20u, "CLIENT_COMMCOMPLETE: payload at +0x20");

// FLPACKET_CLIENT_REQUESTNEWCHARINFO -- id 0x30038, registered at 06d9f2af.
// Factory FUN_06da0140: operator new(0x20) + ctor FUN_06da0b50. Vtable .rdata:06db5c64 =
// { 06d9af50, 06da13d0, 06da1470, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestNewCharInfoPacket : public CDAPacket {
public:
    CClientRequestNewCharInfoPacket() : CDAPacket(FLPACKET_CLIENT_REQUESTNEWCHARINFO) {
    }
};
static_assert(sizeof(CClientRequestNewCharInfoPacket) == 0x20u, "FLPACKET_CLIENT_REQUESTNEWCHARINFO is operator new(0x20)");

// FLPACKET_CLIENT_CREATENEWCHAR -- id 0x30039, registered at 06d9f2c5.
// Factory FUN_06da0180: operator new(0xb0) + ctor FUN_06da0b80. Vtable .rdata:06db5c74 =
// { 06d9af50, 06daf410, 06daf5b0, 06daf760 }.
class CClientCreateNewCharacterPacket : public CDAPacket {
public:
    CClientCreateNewCharacterPacket() : CDAPacket(FLPACKET_CLIENT_CREATENEWCHAR) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06daf410
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06daf5b0
    void Dump(std::ostream& out) const override;   // 06daf760
    PayloadClientCreateNewChar m_Wire;   // +0x20
};
static_assert(sizeof(CClientCreateNewCharacterPacket) == 0xb0u, "FLPACKET_CLIENT_CREATENEWCHAR is operator new(0xb0)");
static_assert(offsetof(CClientCreateNewCharacterPacket, m_Wire) == 0x20u, "CLIENT_CREATENEWCHAR: payload at +0x20");

// FLPACKET_CLIENT_DESTROYCHAR -- id 0x3003a, registered at 06d9f2db.
// Factory FUN_06da01c0: operator new(0x220) + ctor FUN_06da0bb0. Vtable .rdata:06db5c84 =
// { 06d9af50, 06daf830, 06daf970, 06dafab0 }.
class CClientDestroyCharacterPacket : public CRPCCharacterIDPacket {
public:
    CClientDestroyCharacterPacket() : CRPCCharacterIDPacket(FLPACKET_CLIENT_DESTROYCHAR) {
        m_CharacterID[0] = 0;                     // +0x20
    }
};
static_assert(sizeof(CClientDestroyCharacterPacket) == 0x220u, "FLPACKET_CLIENT_DESTROYCHAR is operator new(0x220)");
static_assert(offsetof(CClientDestroyCharacterPacket, m_CharacterID) == 0x20u, "CLIENT_DESTROYCHAR: payload at +0x20");

// FLPACKET_CLIENT_LOGIN -- id 0x30001, registered at 06d9f2f1.
// Factory FUN_06da0200: operator new(0x424) + ctor FUN_06da0c10. Vtable .rdata:06db5ca4 =
// { 06d9af50, 06dafb10, 06dafd40, 06daff50 }.
class CClientLoginPacket : public CDAPacket {
public:
    CClientLoginPacket() : CDAPacket(FLPACKET_CLIENT_LOGIN) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06dafb10
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06dafd40
    void Dump(std::ostream& out) const override;   // 06daff50
    PayloadClientLogin m_Wire;   // +0x20
};
static_assert(sizeof(CClientLoginPacket) == 0x424u, "FLPACKET_CLIENT_LOGIN is operator new(0x424)");
static_assert(offsetof(CClientLoginPacket, m_Wire) == 0x20u, "CLIENT_LOGIN: payload at +0x20");

// FLPACKET_CLIENT_ENTERBASE -- id 0x30007, registered at 06d9f307.
// Factory FUN_06d9fec0: operator new(0x24) + ctor FUN_06da0970. Vtable .rdata:06db5bd4 =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientEnterBasePacket : public CDAPacket {
public:
    CClientEnterBasePacket() : CDAPacket(FLPACKET_CLIENT_ENTERBASE) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0310
        return RPCEncodeWireDword(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06db03f0
        return RPCDecodeWireDword(*this, buffer, size, outLength);
    }
    PayloadClientDword m_Wire;   // +0x20
};
static_assert(sizeof(CClientEnterBasePacket) == 0x24u, "FLPACKET_CLIENT_ENTERBASE is operator new(0x24)");
static_assert(offsetof(CClientEnterBasePacket, m_Wire) == 0x20u, "CLIENT_ENTERBASE: payload at +0x20");

// FLPACKET_CLIENT_REQUESTBASEINFO -- id 0x30008, registered at 06d9f31d.
// Factory FUN_06d9ff40: operator new(0x28) + ctor FUN_06da09d0. Vtable .rdata:06db5bf4 =
// { 06d9af50, 06dab0e0, 06daf230, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestBaseInfoPacket : public CDAPacket {
public:
    CClientRequestBaseInfoPacket() : CDAPacket(FLPACKET_CLIENT_REQUESTBASEINFO) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06dab0e0
        return RPCEncodeWireDwordByte(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06daf230
        return RPCDecodeWireDwordByte(*this, buffer, size, outLength);
    }
    PayloadClientInfoRequest m_Wire;   // +0x20
};
static_assert(sizeof(CClientRequestBaseInfoPacket) == 0x28u, "FLPACKET_CLIENT_REQUESTBASEINFO is operator new(0x28)");
static_assert(offsetof(CClientRequestBaseInfoPacket, m_Wire) == 0x20u, "CLIENT_REQUESTBASEINFO: payload at +0x20");

// FLPACKET_CLIENT_REQUESTLOCATIONINFO -- id 0x30009, registered at 06d9f333.
// Factory FUN_06d9ff80: operator new(0x28) + ctor FUN_06da0a00. Vtable .rdata:06db5c04 =
// { 06d9af50, 06dab0e0, 06daf230, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestLocationInfoPacket : public CDAPacket {
public:
    CClientRequestLocationInfoPacket() : CDAPacket(FLPACKET_CLIENT_REQUESTLOCATIONINFO) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06dab0e0
        return RPCEncodeWireDwordByte(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06daf230
        return RPCDecodeWireDwordByte(*this, buffer, size, outLength);
    }
    PayloadClientInfoRequest m_Wire;   // +0x20
};
static_assert(sizeof(CClientRequestLocationInfoPacket) == 0x28u, "FLPACKET_CLIENT_REQUESTLOCATIONINFO is operator new(0x28)");
static_assert(offsetof(CClientRequestLocationInfoPacket, m_Wire) == 0x20u, "CLIENT_REQUESTLOCATIONINFO: payload at +0x20");

// FLPACKET_CLIENT_GFREQUESTSHIPINFO -- id 0x3000a, registered at 06d9f349.
// Factory FUN_06da0240: operator new(0x20) + ctor FUN_06da0c40. Vtable .rdata:06db5cb4 =
// { 06d9af50, 06da13d0, 06da1470, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientGFRequestShipInfoPacket : public CDAPacket {
public:
    CClientGFRequestShipInfoPacket() : CDAPacket(FLPACKET_CLIENT_GFREQUESTSHIPINFO) {
    }
};
static_assert(sizeof(CClientGFRequestShipInfoPacket) == 0x20u, "FLPACKET_CLIENT_GFREQUESTSHIPINFO is operator new(0x20)");

// FLPACKET_CLIENT_SYSTEM_SWITCH_OUT_COMPLETE -- id 0x3000b, registered at 06d9f35f.
// Factory FUN_06d9fd80: operator new(0x24) + ctor FUN_06da0880. Vtable .rdata:06db5b94 =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientSystemSwitchOutCompletePacket : public CDAPacket {
public:
    CClientSystemSwitchOutCompletePacket() : CDAPacket(FLPACKET_CLIENT_SYSTEM_SWITCH_OUT_COMPLETE) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0310
        return RPCEncodeWireDword(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06db03f0
        return RPCDecodeWireDword(*this, buffer, size, outLength);
    }
    PayloadClientDword m_Wire;   // +0x20
};
static_assert(sizeof(CClientSystemSwitchOutCompletePacket) == 0x24u, "FLPACKET_CLIENT_SYSTEM_SWITCH_OUT_COMPLETE is operator new(0x24)");
static_assert(offsetof(CClientSystemSwitchOutCompletePacket, m_Wire) == 0x20u, "CLIENT_SYSTEM_SWITCH_OUT_COMPLETE: payload at +0x20");

// FLPACKET_CLIENT_EXITBASE -- id 0x3000d, registered at 06d9f375.
// Factory FUN_06d9ff00: operator new(0x24) + ctor FUN_06da09a0. Vtable .rdata:06db5be4 =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientExitBasePacket : public CDAPacket {
public:
    CClientExitBasePacket() : CDAPacket(FLPACKET_CLIENT_EXITBASE) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0310
        return RPCEncodeWireDword(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06db03f0
        return RPCDecodeWireDword(*this, buffer, size, outLength);
    }
    PayloadClientDword m_Wire;   // +0x20
};
static_assert(sizeof(CClientExitBasePacket) == 0x24u, "FLPACKET_CLIENT_EXITBASE is operator new(0x24)");
static_assert(offsetof(CClientExitBasePacket, m_Wire) == 0x20u, "CLIENT_EXITBASE: payload at +0x20");

// FLPACKET_CLIENT_ENTERLOCATION -- id 0x3000e, registered at 06d9f38b.
// Factory FUN_06d9fe40: operator new(0x24) + ctor FUN_06da0910. Vtable .rdata:06db5bb4 =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientEnterLocationPacket : public CDAPacket {
public:
    CClientEnterLocationPacket() : CDAPacket(FLPACKET_CLIENT_ENTERLOCATION) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0310
        return RPCEncodeWireDword(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06db03f0
        return RPCDecodeWireDword(*this, buffer, size, outLength);
    }
    PayloadClientDword m_Wire;   // +0x20
};
static_assert(sizeof(CClientEnterLocationPacket) == 0x24u, "FLPACKET_CLIENT_ENTERLOCATION is operator new(0x24)");
static_assert(offsetof(CClientEnterLocationPacket, m_Wire) == 0x20u, "CLIENT_ENTERLOCATION: payload at +0x20");

// FLPACKET_CLIENT_EXITLOCATION -- id 0x3000f, registered at 06d9f3a1.
// Factory FUN_06d9fe80: operator new(0x24) + ctor FUN_06da0940. Vtable .rdata:06db5bc4 =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientExitLocationPacket : public CDAPacket {
public:
    CClientExitLocationPacket() : CDAPacket(FLPACKET_CLIENT_EXITLOCATION) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0310
        return RPCEncodeWireDword(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06db03f0
        return RPCDecodeWireDword(*this, buffer, size, outLength);
    }
    PayloadClientDword m_Wire;   // +0x20
};
static_assert(sizeof(CClientExitLocationPacket) == 0x24u, "FLPACKET_CLIENT_EXITLOCATION is operator new(0x24)");
static_assert(offsetof(CClientExitLocationPacket, m_Wire) == 0x20u, "CLIENT_EXITLOCATION: payload at +0x20");

// FLPACKET_CLIENT_REQUESTCREATESHIP -- id 0x30010, registered at 06d9f3b7.
// Factory FUN_06d9fa00: operator new(0x20) + ctor FUN_06da0760. Vtable .rdata:06db5b44 =
// { 06d9af50, 06da13d0, 06da1470, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestCreateShipPacket : public CDAPacket {
public:
    CClientRequestCreateShipPacket() : CDAPacket(FLPACKET_CLIENT_REQUESTCREATESHIP) {
    }
};
static_assert(sizeof(CClientRequestCreateShipPacket) == 0x20u, "FLPACKET_CLIENT_REQUESTCREATESHIP is operator new(0x20)");

// FLPACKET_CLIENT_INTERFACEITEMUSED -- id 0x30035, registered at 06d9f3cd.
// Factory FUN_06d9fa40: operator new(0x24) + ctor FUN_06da0cd0. Vtable .rdata:06db5ce4 =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientInterfaceItemUsedPacket : public CDAPacket {
public:
    CClientInterfaceItemUsedPacket() : CDAPacket(FLPACKET_CLIENT_INTERFACEITEMUSED) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0310
        return RPCEncodeWireDword(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06db03f0
        return RPCDecodeWireDword(*this, buffer, size, outLength);
    }
    PayloadClientDword m_Wire;   // +0x20
};
static_assert(sizeof(CClientInterfaceItemUsedPacket) == 0x24u, "FLPACKET_CLIENT_INTERFACEITEMUSED is operator new(0x24)");
static_assert(offsetof(CClientInterfaceItemUsedPacket, m_Wire) == 0x20u, "CLIENT_INTERFACEITEMUSED: payload at +0x20");

// FLPACKET_CLIENT_RTCDONE -- id 0x30047, registered at 06d9f3e3.
// Factory FUN_06d9fa80: operator new(0x24) + ctor FUN_06da0d00. Vtable .rdata:06db5cf4 =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRTCDonePacket : public CDAPacket {
public:
    CClientRTCDonePacket() : CDAPacket(FLPACKET_CLIENT_RTCDONE) {
        m_Wire.Field_0x00 = 0;                    // +0x20
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0310
        return RPCEncodeWireDword(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06db03f0
        return RPCDecodeWireDword(*this, buffer, size, outLength);
    }
    PayloadClientDword m_Wire;   // +0x20
};
static_assert(sizeof(CClientRTCDonePacket) == 0x24u, "FLPACKET_CLIENT_RTCDONE is operator new(0x24)");
static_assert(offsetof(CClientRTCDonePacket, m_Wire) == 0x20u, "CLIENT_RTCDONE: payload at +0x20");

// FLPACKET_CLIENT_ABORT_MISSION -- id 0x30041, registered at 06d9f3f9.
// Factory FUN_06d9fac0: operator new(0x24) + ctor FUN_06da0d30. Vtable .rdata:06db5d04 =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientAbortMissionPacket : public CDAPacket {
public:
    CClientAbortMissionPacket() : CDAPacket(FLPACKET_CLIENT_ABORT_MISSION) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0310
        return RPCEncodeWireDword(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06db03f0
        return RPCDecodeWireDword(*this, buffer, size, outLength);
    }
    PayloadClientDword m_Wire;   // +0x20
};
static_assert(sizeof(CClientAbortMissionPacket) == 0x24u, "FLPACKET_CLIENT_ABORT_MISSION is operator new(0x24)");
static_assert(offsetof(CClientAbortMissionPacket, m_Wire) == 0x20u, "CLIENT_ABORT_MISSION: payload at +0x20");

// FLPACKET_CLIENT_LAUNCHCOMPLETE -- id 0x3003e, registered at 06d9f40f.
// Factory FUN_06d9fb00: operator new(0x28) + ctor FUN_06da0d60. Vtable .rdata:06db5d14 =
// { 06d9af50, 06da9110, 06d95d40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientLaunchCompletePacket : public CDAPacket {
public:
    CClientLaunchCompletePacket() : CDAPacket(FLPACKET_CLIENT_LAUNCHCOMPLETE) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06da9110
        return RPCEncodeWireDwordPair(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06d95d40
        return RPCDecodeWireDwordPair(*this, buffer, size, outLength);
    }
    PayloadClientLaunchComplete m_Wire;   // +0x20
};
static_assert(sizeof(CClientLaunchCompletePacket) == 0x28u, "FLPACKET_CLIENT_LAUNCHCOMPLETE is operator new(0x28)");
static_assert(offsetof(CClientLaunchCompletePacket, m_Wire) == 0x20u, "CLIENT_LAUNCHCOMPLETE: payload at +0x20");

// FLPACKET_CLIENT_JUMPINCOMPLETE -- id 0x30043, registered at 06d9f425.
// Factory FUN_06d9fb40: operator new(0x28) + ctor FUN_06da0d90. Vtable .rdata:06db5d24 =
// { 06d9af50, 06da9110, 06d95d40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientJumpInCompletePacket : public CDAPacket {
public:
    CClientJumpInCompletePacket() : CDAPacket(FLPACKET_CLIENT_JUMPINCOMPLETE) {
        m_Wire.systemID = 0;                      // +0x20
        m_Wire.shipID = 0;                        // +0x24
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06da9110
        return RPCEncodeWireDwordPair(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06d95d40
        return RPCDecodeWireDwordPair(*this, buffer, size, outLength);
    }
    PayloadClientJumpInComplete m_Wire;   // +0x20
};
static_assert(sizeof(CClientJumpInCompletePacket) == 0x28u, "FLPACKET_CLIENT_JUMPINCOMPLETE is operator new(0x28)");
static_assert(offsetof(CClientJumpInCompletePacket, m_Wire) == 0x20u, "CLIENT_JUMPINCOMPLETE: payload at +0x20");

// FLPACKET_CLIENT_HAIL -- id 0x3003f, registered at 06d9f43b.
// Factory FUN_06d9fb80: operator new(0x2c) + ctor FUN_06da1180. Vtable .rdata:06db5e14 =
// { 06d9af50, 06db0160, 06da6e40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientHailPacket : public CDAPacket {
public:
    CClientHailPacket() : CDAPacket(FLPACKET_CLIENT_HAIL) {
        m_Wire.shipID = 0;                        // +0x20
        m_Wire.targetID = 0;                      // +0x24
        m_Wire.systemID = 0;                      // +0x28
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0160
        return RPCEncodeWireThreeDwords(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06da6e40
        return RPCDecodeWireThreeDwords(*this, buffer, size, outLength);
    }
    PayloadClientHail m_Wire;   // +0x20
};
static_assert(sizeof(CClientHailPacket) == 0x2cu, "FLPACKET_CLIENT_HAIL is operator new(0x2c)");
static_assert(offsetof(CClientHailPacket, m_Wire) == 0x20u, "CLIENT_HAIL: payload at +0x20");

// FLPACKET_CLIENT_GFGOODBUY -- id 0x30012, registered at 06d9f451.
// Factory FUN_06da0280: operator new(0x30) + ctor FUN_06da0c70. Vtable .rdata:06db5cc4 =
// { 06d9af50, 06daffc0, 06d9ab00, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientGFGoodBuyPacket : public CDAPacket {
public:
    CClientGFGoodBuyPacket() : CDAPacket(FLPACKET_CLIENT_GFGOODBUY) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06daffc0
        return RPCEncodeWireFourDwords(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06d9ab00
        return RPCDecodeWireFourDwords(*this, buffer, size, outLength);
    }
    PayloadClientGFGoodBuy m_Wire;   // +0x20
};
static_assert(sizeof(CClientGFGoodBuyPacket) == 0x30u, "FLPACKET_CLIENT_GFGOODBUY is operator new(0x30)");
static_assert(offsetof(CClientGFGoodBuyPacket, m_Wire) == 0x20u, "CLIENT_GFGOODBUY: payload at +0x20");

// FLPACKET_CLIENT_GFGOODSELL -- id 0x30011, registered at 06d9f467.
// Factory FUN_06da02c0: operator new(0x2c) + ctor FUN_06da0ca0. Vtable .rdata:06db5cd4 =
// { 06d9af50, 06db0160, 06da6e40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientGFGoodSellPacket : public CDAPacket {
public:
    CClientGFGoodSellPacket() : CDAPacket(FLPACKET_CLIENT_GFGOODSELL) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0160
        return RPCEncodeWireThreeDwords(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06da6e40
        return RPCDecodeWireThreeDwords(*this, buffer, size, outLength);
    }
    PayloadClientDwordTriple m_Wire;   // +0x20
};
static_assert(sizeof(CClientGFGoodSellPacket) == 0x2cu, "FLPACKET_CLIENT_GFGOODSELL is operator new(0x2c)");
static_assert(offsetof(CClientGFGoodSellPacket, m_Wire) == 0x20u, "CLIENT_GFGOODSELL: payload at +0x20");

// FLPACKET_CLIENT_GFGOODVAPORIZED -- id 0x3003c, registered at 06d9f47d.
// Factory FUN_06da0300: operator new(0x2c) + ctor FUN_06da0dc0. Vtable .rdata:06db5d34 =
// { 06d9af50, 06db0160, 06da6e40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientGFGoodVaporizedPacket : public CDAPacket {
public:
    CClientGFGoodVaporizedPacket() : CDAPacket(FLPACKET_CLIENT_GFGOODVAPORIZED) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0160
        return RPCEncodeWireThreeDwords(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06da6e40
        return RPCDecodeWireThreeDwords(*this, buffer, size, outLength);
    }
    PayloadClientDwordTriple m_Wire;   // +0x20
};
static_assert(sizeof(CClientGFGoodVaporizedPacket) == 0x2cu, "FLPACKET_CLIENT_GFGOODVAPORIZED is operator new(0x2c)");
static_assert(offsetof(CClientGFGoodVaporizedPacket, m_Wire) == 0x20u, "CLIENT_GFGOODVAPORIZED: payload at +0x20");

// FLPACKET_CLIENT_GFSELECTOBJECT -- id 0x30013, registered at 06d9f493.
// Factory FUN_06da0340: operator new(0x24) + ctor FUN_06da0df0. Vtable .rdata:06db5d44 =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientGFSelectObjectPacket : public CDAPacket {
public:
    CClientGFSelectObjectPacket() : CDAPacket(FLPACKET_CLIENT_GFSELECTOBJECT) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0310
        return RPCEncodeWireDword(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06db03f0
        return RPCDecodeWireDword(*this, buffer, size, outLength);
    }
    PayloadClientDword m_Wire;   // +0x20
};
static_assert(sizeof(CClientGFSelectObjectPacket) == 0x24u, "FLPACKET_CLIENT_GFSELECTOBJECT is operator new(0x24)");
static_assert(offsetof(CClientGFSelectObjectPacket, m_Wire) == 0x20u, "CLIENT_GFSELECTOBJECT: payload at +0x20");

// FLPACKET_CLIENT_SAVEGAME -- id 0x3001e, registered at 06d9f4a9.
// Factory FUN_06da0000: operator new(0x228) + ctor FUN_06da0a60. Vtable .rdata:06db40a8 =
// { 06d9ac90, 06d9a800, 06d9a950, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientSaveGamePacket : public CDAPacket {
public:
    CClientSaveGamePacket() : CDAPacket(FLPACKET_CLIENT_SAVEGAME) {
        m_Wire.charID[0] = 0;                     // +0x20
    }
    // FUN_06d9a7d0
    ~CClientSaveGamePacket() override {
        if (m_Wire.description != nullptr) {   // 06d9a7d3..06d9a7e4
            ::operator delete(m_Wire.description);
        }
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06d9a800
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06d9a950
    PayloadClientSaveGame m_Wire;   // +0x20
};
static_assert(sizeof(CClientSaveGamePacket) == 0x228u, "FLPACKET_CLIENT_SAVEGAME is operator new(0x228)");
static_assert(offsetof(CClientSaveGamePacket, m_Wire) == 0x20u, "CLIENT_SAVEGAME: payload at +0x20");
static_assert(offsetof(CClientSaveGamePacket, m_Wire.description) == 0x220u, "CLIENT_SAVEGAME: +0x220");

// FLPACKET_CLIENT_MINEASTEROID -- id 0x30020, registered at 06d9f4bf.
// Factory FUN_06d9fd40: operator new(0x3c) + ctor FUN_06da0850. Vtable .rdata:06db5b84 =
// { 06d9af50, 06daeac0, 06daeca0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientMineAsteroidPacket : public CDAPacket {
public:
    CClientMineAsteroidPacket() : CDAPacket(FLPACKET_CLIENT_MINEASTEROID) {
        m_Wire.positionX = 0.0f;                  // +0x24
        m_Wire.positionY = 0.0f;                  // +0x28
        m_Wire.positionZ = 0.0f;                  // +0x2c
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06daeac0
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06daeca0
    PayloadClientMineAsteroid m_Wire;   // +0x20
};
static_assert(sizeof(CClientMineAsteroidPacket) == 0x3cu, "FLPACKET_CLIENT_MINEASTEROID is operator new(0x3c)");
static_assert(offsetof(CClientMineAsteroidPacket, m_Wire) == 0x20u, "CLIENT_MINEASTEROID: payload at +0x20");

// FLPACKET_CLIENT_MISSIONRESPONSE -- id 0x30014, registered at 06d9f4d5.
// Factory FUN_06d9fdc0: operator new(0x2c) + ctor FUN_06da08b0. Vtable .rdata:06db5ba4 =
// { 06d9af50, 06daeec0, 06daf010, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientMissionResponsePacket : public CDAPacket {
public:
    CClientMissionResponsePacket() : CDAPacket(FLPACKET_CLIENT_MISSIONRESPONSE) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06daeec0
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06daf010
    PayloadClientMissionResponse m_Wire;   // +0x20
};
static_assert(sizeof(CClientMissionResponsePacket) == 0x2cu, "FLPACKET_CLIENT_MISSIONRESPONSE is operator new(0x2c)");
static_assert(offsetof(CClientMissionResponsePacket, m_Wire) == 0x20u, "CLIENT_MISSIONRESPONSE: payload at +0x20");

// FLPACKET_CLIENT_TRADERESPONSE -- id 0x30027, registered at 06d9f4eb.
// Factory FUN_06d9fe00: operator new(0x28) + ctor FUN_06da08e0. Vtable .rdata:06db408c =
// { 06d9a7b0, 06da9110, 06d9a660, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientTradeResponsePacket : public CDAPacket {
public:
    CClientTradeResponsePacket() : CDAPacket(FLPACKET_CLIENT_TRADERESPONSE) {
        m_Wire.size = 0;                          // +0x20
        m_Wire.buffer = nullptr;                  // +0x24
    }
    // FUN_06d9a630
    ~CClientTradeResponsePacket() override {
        ::operator delete(m_Wire.buffer);   // no test
        m_Wire.buffer = nullptr;
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06da9110
        return RPCEncodeWireDwordPair(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06d9a660
    PayloadClientBlob m_Wire;   // +0x20
};
static_assert(sizeof(CClientTradeResponsePacket) == 0x28u, "FLPACKET_CLIENT_TRADERESPONSE is operator new(0x28)");
static_assert(offsetof(CClientTradeResponsePacket, m_Wire) == 0x20u, "CLIENT_TRADERESPONSE: payload at +0x20");
static_assert(offsetof(CClientTradeResponsePacket, m_Wire.buffer) == 0x24u, "CLIENT_TRADERESPONSE: +0x24");

// FLPACKET_CLIENT_DBGCREATESHIP -- id 0x30022, registered at 06d9f501.
// Factory FUN_06d9f680: operator new(0x90) + ctor FUN_06da0e20. Vtable .rdata:06db5d54 =
// { 06da0ea0, 06db0560, 06db0b30, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientDebugCreateShipPacket : public CDAPacket {
public:
    CClientDebugCreateShipPacket() : CDAPacket(FLPACKET_CLIENT_DBGCREATESHIP) {
        m_Wire.Field_0x14.x = 0.0f;               // +0x34
        m_Wire.Field_0x14.y = 0.0f;               // +0x38
        m_Wire.Field_0x14.z = 0.0f;               // +0x3c
        m_Wire.Field_0x20.x = 0.0f;               // +0x40
        m_Wire.Field_0x20.y = 0.0f;               // +0x44
        m_Wire.Field_0x20.z = 0.0f;               // +0x48
        m_Wire.orientation.w = 1.0f;              // +0x4c
        m_Wire.orientation.x = 0.0f;              // +0x50
        m_Wire.orientation.y = 0.0f;              // +0x54
        m_Wire.orientation.z = 0.0f;              // +0x58
        m_Wire.Field_0x3c = 0;                    // +0x5c
        m_Wire.nameChars = nullptr;               // +0x60
        m_Wire.nameCharCount = 0;                 // +0x64
        m_Wire.blockASize = 0;                    // +0x68
        m_Wire.blockBSize = 0;                    // +0x6c
        m_Wire.dwordArray = nullptr;              // +0x84
        m_Wire.dwordArrayCount = 0;               // +0x80
        m_Wire.Field_0x5c = 0;                    // +0x7c
        m_Wire.Field_0x58 = 0;                    // +0x78
        m_Wire.Field_0x54 = 0;                    // +0x74
        m_Wire.Field_0x50 = 0;                    // +0x70
        m_Wire.blockA = nullptr;                  // +0x88
        m_Wire.blockB = nullptr;                  // +0x8c
    }
    // FUN_06db0500
    ~CClientDebugCreateShipPacket() override {
        if (m_Wire.nameChars != nullptr) {   // 06db0503..06db0511
            ::operator delete(m_Wire.nameChars);
        }
        if (m_Wire.blockA != nullptr) {   // 06db0519..06db0524
            ::operator delete(m_Wire.blockA);
        }
        if (m_Wire.blockB != nullptr) {   // 06db052c..06db0537
            ::operator delete(m_Wire.blockB);
        }
        if (m_Wire.dwordArray != nullptr) {   // 06db053f..06db054a
            ::operator delete(m_Wire.dwordArray);
        }
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06db0560
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06db0b30
    PayloadClientDbgCreateShip m_Wire;   // +0x20
};
static_assert(sizeof(CClientDebugCreateShipPacket) == 0x90u, "FLPACKET_CLIENT_DBGCREATESHIP is operator new(0x90)");
static_assert(offsetof(CClientDebugCreateShipPacket, m_Wire) == 0x20u, "CLIENT_DBGCREATESHIP: payload at +0x20");
static_assert(offsetof(CClientDebugCreateShipPacket, m_Wire.nameChars) == 0x60u, "CLIENT_DBGCREATESHIP: +0x60");
static_assert(offsetof(CClientDebugCreateShipPacket, m_Wire.blockA) == 0x88u, "CLIENT_DBGCREATESHIP: +0x88");
static_assert(offsetof(CClientDebugCreateShipPacket, m_Wire.blockB) == 0x8cu, "CLIENT_DBGCREATESHIP: +0x8c");
static_assert(offsetof(CClientDebugCreateShipPacket, m_Wire.dwordArray) == 0x84u, "CLIENT_DBGCREATESHIP: +0x84");

// FLPACKET_CLIENT_DBGLOADSYSTEM -- id 0x30023, registered at 06d9f517.
// Factory FUN_06d9f6c0: operator new(0x28) + ctor FUN_06da0ec0. Vtable .rdata:06db5d64 =
// { 06da0ef0, 06da6190, 06db10e0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientDebugLoadSystemPacket : public CDAPacket {
public:
    CClientDebugLoadSystemPacket() : CDAPacket(FLPACKET_CLIENT_DBGLOADSYSTEM) {
        m_Wire.buffer = nullptr;                  // +0x20
        m_Wire.size = 0;                          // +0x24
    }
    // FUN_06db10b0
    ~CClientDebugLoadSystemPacket() override {
        if (m_Wire.buffer != nullptr) {   // 06db10b3..06db10c1
            ::operator delete(m_Wire.buffer);
        }
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06da6190
        return RPCEncodeWireBlobBufferFirst(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06db10e0
    PayloadServerBlobReversed m_Wire;   // +0x20
};
static_assert(sizeof(CClientDebugLoadSystemPacket) == 0x28u, "FLPACKET_CLIENT_DBGLOADSYSTEM is operator new(0x28)");
static_assert(offsetof(CClientDebugLoadSystemPacket, m_Wire) == 0x20u, "CLIENT_DBGLOADSYSTEM: payload at +0x20");
static_assert(offsetof(CClientDebugLoadSystemPacket, m_Wire.buffer) == 0x20u, "CLIENT_DBGLOADSYSTEM: +0x20");

// FLPACKET_CLIENT_DBGFREESYSTEM -- id 0x3002e, registered at 06d9f52d.
// Factory FUN_06d9f700: operator new(0x20) + ctor FUN_06da0f10. Vtable .rdata:06db5d74 =
// { 06da0f40, 06dae0d0, 06dabad0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientDebugFreeSystemPacket : public CDAPacket {
public:
    CClientDebugFreeSystemPacket() : CDAPacket(FLPACKET_CLIENT_DBGFREESYSTEM) {
    }
    // FUN_06db1250
    ~CClientDebugFreeSystemPacket() override {
        // Own vptr store, then straight into CDAPacket's dtor: nothing to free.
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06dae0d0
        return RPCEncodeWireEmpty(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06dabad0
        return RPCDecodeWireEmpty(*this, buffer, size, outLength);
    }
};
static_assert(sizeof(CClientDebugFreeSystemPacket) == 0x20u, "FLPACKET_CLIENT_DBGFREESYSTEM is operator new(0x20)");

// FLPACKET_CLIENT_DOCK -- id 0x30024, registered at 06d9f543.
// Factory FUN_06d9f740: operator new(0x24) + ctor FUN_06da0f60. Vtable .rdata:06db5d84 =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientDockPacket : public CDAPacket {
public:
    CClientDockPacket() : CDAPacket(FLPACKET_CLIENT_DOCK) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0310
        return RPCEncodeWireDword(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06db03f0
        return RPCDecodeWireDword(*this, buffer, size, outLength);
    }
    PayloadClientDword m_Wire;   // +0x20
};
static_assert(sizeof(CClientDockPacket) == 0x24u, "FLPACKET_CLIENT_DOCK is operator new(0x24)");
static_assert(offsetof(CClientDockPacket, m_Wire) == 0x20u, "CLIENT_DOCK: payload at +0x20");

// FLPACKET_CLIENT_DBGCONSOLE -- id 0x3002d, registered at 06d9f559.
// Factory FUN_06d9f780: operator new(0xa4) + ctor FUN_06da0ff0. Vtable .rdata:06db5db4 =
// { 06d9af50, 06db1670, 06db17a0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientDebugConsolePacket : public CDAPacket {
public:
    CClientDebugConsolePacket() : CDAPacket(FLPACKET_CLIENT_DBGCONSOLE) {
        m_Wire.Field_0x00 = 0;                    // +0x20
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06db1670
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06db17a0
    PayloadClientDbgConsole m_Wire;   // +0x20
};
static_assert(sizeof(CClientDebugConsolePacket) == 0xa4u, "FLPACKET_CLIENT_DBGCONSOLE is operator new(0xa4)");
static_assert(offsetof(CClientDebugConsolePacket, m_Wire) == 0x20u, "CLIENT_DBGCONSOLE: payload at +0x20");

// FLPACKET_CLIENT_DBGDESTROYOBJECT -- id 0x30025, registered at 06d9f56f.
// Factory FUN_06d9f7c0: operator new(0x28) + ctor FUN_06da0f90. Vtable .rdata:06db5d94 =
// { 06d9af50, 06db12c0, 06db13e0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientDebugDestroyObjectPacket : public CDAPacket {
public:
    CClientDebugDestroyObjectPacket() : CDAPacket(FLPACKET_CLIENT_DBGDESTROYOBJECT) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override;   // 06db12c0
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override;   // 06db13e0
    PayloadClientDbgDestroyObject m_Wire;   // +0x20
};
static_assert(sizeof(CClientDebugDestroyObjectPacket) == 0x28u, "FLPACKET_CLIENT_DBGDESTROYOBJECT is operator new(0x28)");
static_assert(offsetof(CClientDebugDestroyObjectPacket, m_Wire) == 0x20u, "CLIENT_DBGDESTROYOBJECT: payload at +0x20");

// FLPACKET_CLIENT_DBGRELOCATE_SHIP -- id 0x30030, registered at 06d9f585.
// Factory FUN_06d9f800: operator new(0x30) + ctor FUN_06da0fc0. Vtable .rdata:06db5da4 =
// { 06d9af50, 06db14f0, 06dad820, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientDebugRelocateShipPacket : public CDAPacket {
public:
    CClientDebugRelocateShipPacket() : CDAPacket(FLPACKET_CLIENT_DBGRELOCATE_SHIP) {
        m_Wire.xBits = 0;                    // +0x24
        m_Wire.yBits = 0;                    // +0x28
        m_Wire.zBits = 0;                    // +0x2c
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db14f0
        return RPCEncodeWireDwordBlock12(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06dad820
        return RPCDecodeWireDwordBlock12(*this, buffer, size, outLength);
    }
    PayloadServerFourDwords m_Wire;   // +0x20
};
static_assert(sizeof(CClientDebugRelocateShipPacket) == 0x30u, "FLPACKET_CLIENT_DBGRELOCATE_SHIP is operator new(0x30)");
static_assert(offsetof(CClientDebugRelocateShipPacket, m_Wire) == 0x20u, "CLIENT_DBGRELOCATE_SHIP: payload at +0x20");

// FLPACKET_CLIENT_SETMANEUVER -- id 0x3002f, registered at 06d9f59b.
// Factory FUN_06da0380: operator new(0x2c) + ctor FUN_06da1020. Vtable .rdata:06db5dc4 =
// { 06d9af50, 06db0160, 06da6e40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientSetManeuverPacket : public CDAPacket {
public:
    CClientSetManeuverPacket() : CDAPacket(FLPACKET_CLIENT_SETMANEUVER) {
        m_Wire.Field_0x00 = 0;                    // +0x20
        m_Wire.Field_0x04 = 0;                    // +0x24
        m_Wire.Field_0x08 = 0;                    // +0x28
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0160
        return RPCEncodeWireThreeDwords(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06da6e40
        return RPCDecodeWireThreeDwords(*this, buffer, size, outLength);
    }
    PayloadClientDwordTriple m_Wire;   // +0x20
};
static_assert(sizeof(CClientSetManeuverPacket) == 0x2cu, "FLPACKET_CLIENT_SETMANEUVER is operator new(0x2c)");
static_assert(offsetof(CClientSetManeuverPacket, m_Wire) == 0x20u, "CLIENT_SETMANEUVER: payload at +0x20");

// FLPACKET_CLIENT_REQCOLLISIONGROUPS -- id 0x30036, registered at 06d9f5b1.
// Factory FUN_06da03c0: operator new(0x2c) + ctor FUN_06da10b0. Vtable .rdata:06db5df4 =
// { 06da1130, 06dacca0, 06dacd70, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestCollisionGroupsPacket : public CRPCCollisionGroupPacket {
public:
    CClientRequestCollisionGroupsPacket() : CRPCCollisionGroupPacket(FLPACKET_CLIENT_REQCOLLISIONGROUPS) {
        RPCPacketBuildListSentinel(&m_Wire, 0x10u);   // operator new(0x10), m_Head
    }
};
static_assert(sizeof(CClientRequestCollisionGroupsPacket) == 0x2cu, "FLPACKET_CLIENT_REQCOLLISIONGROUPS is operator new(0x2c)");
static_assert(offsetof(CClientRequestCollisionGroupsPacket, m_Wire) == 0x20u, "CLIENT_REQCOLLISIONGROUPS: payload at +0x20");

// FLPACKET_CLIENT_REQHULLSTATUS -- id 0x3003b, registered at 06d9f5c7.
// Factory FUN_06da0400: operator new(0x24) + ctor FUN_06da1150. Vtable .rdata:06db5e04 =
// { 06d9af50, 06db1cd0, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestHullStatusPacket : public CDAPacket {
public:
    CClientRequestHullStatusPacket() : CDAPacket(FLPACKET_CLIENT_REQHULLSTATUS) {
        m_Wire.Field_0x00 = 0.0f;                 // +0x20
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db1cd0
        return RPCEncodeWireFloat(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06db03f0
        return RPCDecodeWireDword(*this, buffer, size, outLength);
    }
    PayloadClientFloat m_Wire;   // +0x20
};
static_assert(sizeof(CClientRequestHullStatusPacket) == 0x24u, "FLPACKET_CLIENT_REQHULLSTATUS is operator new(0x24)");
static_assert(offsetof(CClientRequestHullStatusPacket, m_Wire) == 0x20u, "CLIENT_REQHULLSTATUS: payload at +0x20");

// FLPACKET_CLIENT_REQUEST_USE_ITEM -- id 0x30040, registered at 06d9f5dd.
// Factory FUN_06da0440: operator new(0x28) + ctor FUN_06da11b0. Vtable .rdata:06db5e24 =
// { 06d9af50, 06db19b0, 06dad690, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestUseItemPacket : public CDAPacket {
public:
    CClientRequestUseItemPacket() : CDAPacket(FLPACKET_CLIENT_REQUEST_USE_ITEM) {
        m_Wire.objectID = 0;                      // +0x20
        m_Wire.itemID = 0;                        // +0x24
        m_Wire.count = 0;                         // +0x26
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db19b0
        return RPCEncodeWireDwordWordWord(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06dad690
        return RPCDecodeWireDwordWordWord(*this, buffer, size, outLength);
    }
    PayloadClientUseItem m_Wire;   // +0x20
};
static_assert(sizeof(CClientRequestUseItemPacket) == 0x28u, "FLPACKET_CLIENT_REQUEST_USE_ITEM is operator new(0x28)");
static_assert(offsetof(CClientRequestUseItemPacket, m_Wire) == 0x20u, "CLIENT_REQUEST_USE_ITEM: payload at +0x20");

// FLPACKET_CLIENT_REQINVINCIBILITY -- id 0x30044, registered at 06d9f5f3.
// Factory FUN_06da0480: operator new(0x28) + ctor FUN_06da11f0. Vtable .rdata:06db5e34 =
// { 06d9af50, 06db1b60, 06da6a50, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestInvincibilityPacket : public CDAPacket {
public:
    CClientRequestInvincibilityPacket() : CDAPacket(FLPACKET_CLIENT_REQINVINCIBILITY) {
        m_Wire.shipID = 0;                        // +0x20
        m_Wire.reason = 0;                        // +0x24
        m_Wire.invincible = 0;                   // +0x25
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db1b60
        return RPCEncodeWireDwordTwoBytes(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06da6a50
        return RPCDecodeWireDwordTwoBytes(*this, buffer, size, outLength);
    }
    PayloadClientInvincibility m_Wire;   // +0x20
};
static_assert(sizeof(CClientRequestInvincibilityPacket) == 0x28u, "FLPACKET_CLIENT_REQINVINCIBILITY is operator new(0x28)");
static_assert(offsetof(CClientRequestInvincibilityPacket, m_Wire) == 0x20u, "CLIENT_REQINVINCIBILITY: payload at +0x20");

// FLPACKET_CLIENT_MISSIONSAVEB -- id 0x30045, registered at 06d9f609.
// Factory FUN_06da04c0: operator new(0x24) + ctor FUN_06da0ac0. Vtable .rdata:06db5c34 =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientMissionSaveBPacket : public CDAPacket {
public:
    CClientMissionSaveBPacket() : CDAPacket(FLPACKET_CLIENT_MISSIONSAVEB) {
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db0310
        return RPCEncodeWireDword(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06db03f0
        return RPCDecodeWireDword(*this, buffer, size, outLength);
    }
    PayloadClientDword m_Wire;   // +0x20
};
static_assert(sizeof(CClientMissionSaveBPacket) == 0x24u, "FLPACKET_CLIENT_MISSIONSAVEB is operator new(0x24)");
static_assert(offsetof(CClientMissionSaveBPacket, m_Wire) == 0x20u, "CLIENT_MISSIONSAVEB: payload at +0x20");

// FLPACKET_CLIENT_REQDIFFICULTYSCALE -- id 0x30046, registered at 06d9f61f.
// Factory FUN_06da0500: operator new(0x24) + ctor FUN_06da1220. Vtable .rdata:06db5e44 =
// { 06d9af50, 06db1cd0, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestDifficultyScalePacket : public CDAPacket {
public:
    CClientRequestDifficultyScalePacket() : CDAPacket(FLPACKET_CLIENT_REQDIFFICULTYSCALE) {
        m_Wire.Field_0x00 = 1.0f;                 // +0x20
    }
    unsigned int Encode(unsigned char** bufferHolder, unsigned int capacity,
                        unsigned int* outLength) override {   // 06db1cd0
        return RPCEncodeWireFloat(*this, bufferHolder, capacity, outLength);
    }
    unsigned int Decode(const unsigned char* buffer, unsigned int size,
                        unsigned int* outLength) override {   // 06db03f0
        return RPCDecodeWireDword(*this, buffer, size, outLength);
    }
    PayloadClientFloat m_Wire;   // +0x20
};
static_assert(sizeof(CClientRequestDifficultyScalePacket) == 0x24u, "FLPACKET_CLIENT_REQDIFFICULTYSCALE is operator new(0x24)");
static_assert(offsetof(CClientRequestDifficultyScalePacket, m_Wire) == 0x20u, "CLIENT_REQDIFFICULTYSCALE: payload at +0x20");
