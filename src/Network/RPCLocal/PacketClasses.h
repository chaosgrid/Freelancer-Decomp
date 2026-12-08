// The 162 retail packet classes (and the two shared bases), one per packet type. Each class is
// its constructor's stores, its destructor and its dump slot; the Encode and Decode slots are
// CDAPacket's. The member functions the classes declare are defined in PayloadChannel*.cpp,
// Containers.cpp and PacketDump.cpp. Registered by PacketRegistry.cpp.
//
// Retail: rpclocal.dll, the CDAPacket classes.

#pragma once

#include "Transport.h"
#include "Containers.h"
#include "Payloads.h"
#include "Common/CmnMisc.h"        // SUBOBJ_ID_NONE, the default of three word fields
#include "Common/PubTypes.h"       // GOTO_KIND_NONE, the default of SETDIRECTIVE's goto kind

#include <cfloat>        // FLT_MAX, FIREWEAPON's target-position seed
#include <cstddef>       // offsetof
#include <cstdlib>
#include <new>
#include <ostream>

// Vtable 06db5e54 { 06da26f0, ... }: the five classes that carry one equipment handle
// POINTER at +0x20. Retail folds its constructor into the derived ones.
class CRPCEquipListPacket : public CDAPacket {
protected:
    explicit CRPCEquipListPacket(unsigned int inPacketID) : CDAPacket(inPacketID) {}
public:
    // FUN_06da21d0
    ~CRPCEquipListPacket() override {
        RPCEquipWireHandle* handle = EquipHandle;
        if (handle != nullptr) {
            handle->Destroy();              // FUN_06d91340
            ::operator delete(handle);
        }
    }
    // FUN_06d8fa90: allocates the handle when there is none (untested operator new(4)),
    // then deep-copies source into it (Containers.cpp).
    void AssignEquipHandle(const RPCEquipWireHandle* source);
    // FUN_06d95d20: the inverse, a deep copy into dest; no handle, no copy.
    void ExtractEquipHandle(RPCEquipWireHandle* dest) const;

    // +0x20. A POINTER to the operator new(4) handle the list hangs off.
    RPCEquipWireHandle* EquipHandle;
};

// Vtable 06db3fb4, slot 0 the purecall stub LAB_06db1dd0: abstract. CREATESHIP and
// CREATESOLAR derive from it. Its constructor and destructor parts are inlined into both
// concrete ones; what they build and tear down is the create-object header at +0x20,
// which the port holds as the first member of each class's payload,
// RPCCreateObjectWire (Containers.h). That type's constructor and destructor ARE
// this class's parts: the head stores, the COMMON.DLL list and DamageList ctors, and --
// after this vptr is stored -- the DamageList, the list, the handle and the id block.
// Held as a real member, the compiler also emits the EH unwind retail has for it
// (FuncInfo_06db70a4, states 1..3). Destruction order: derived body, then the payload
// member (header last), then CDAPacket.
// Retail size 0x20.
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
// 06dacca0, 06dacd70, no-op dump }, so the destructor lives here. The
// derived constructors (FUN_06d9e8b0 / FUN_06da10b0) build the list.
// Retail size 0x2c.
class CRPCCollisionGroupPacket : public CDAPacket {
protected:
    explicit CRPCCollisionGroupPacket(unsigned int inPacketID) : CDAPacket(inPacketID) {}
public:
    // FUN_06d9e930
    ~CRPCCollisionGroupPacket() override {
        // 06d9e935..06d9e978: the list at +0x20 (m_Head +0x24, m_Size +0x28).
        RPCPacketDestroyEmbeddedList(&Wire);
    }
    // FUN_06d8f710 -- the payload list = source (std::list::operator=). Called by the two
    // senders, SendServerSetCollisionGroups (06d88482) and IServerImpl::ReqCollisionGroups
    // (06d8cf72). Defined in Containers.cpp.
    void AssignGroups(const std::list<CollisionGroupDesc>& source);
    // +0x20. The retail std::list header itself; FUN_06d8f7d0 hands out its address.
    RPCCollisionGroupList Wire;
};

// The two CHARACTER_ID classes, SELECTCHARACTER (vtable 06db5c94) and DESTROYCHAR
// (06db5c84): the same four slots { 06d9af50, 06daf830, 06daf970, 06dafab0 }, so the dump
// lives here. 06d9af50 is the shared bare destructor.
// Retail size 0x220.
class CRPCCharacterIDPacket : public CDAPacket {
protected:
    explicit CRPCCharacterIDPacket(unsigned int inPacketID) : CDAPacket(inPacketID) {}
public:
    void Dump(std::ostream& out) const override;            // 06dafab0 (PacketDump.cpp)
    // +0x20. A CHARACTER_ID image (its Buffer); held as raw bytes because CHARACTER_ID's
    // own constructor zeroes all 0x200 bytes, while the packet constructors store only the
    // first.
    char CharacterID[0x200];
};

// ===========================================================================
// Channel 1 -- the classes registered by FUN_06d9ace0, in its registration order.
// ===========================================================================

// FLPACKET_COMMON_FIREWEAPON -- id 0x10002, registered at 06d9aced.
// Factory FUN_06d9af70: operator new(0x40) + ctor FUN_06d9afb0. Vtable .rdata:06db4388 =
// { 06d9b000, 06da4f60, 06da5550, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonFireWeaponPacket : public CDAPacket {
public:
    CCommonFireWeaponPacket() : CDAPacket(FLPACKET_COMMON_FIREWEAPON) {
        Wire.ObjectID = 0;                      // +0x20
        Wire.TargetPos = {FLT_MAX, FLT_MAX, FLT_MAX}; // +0x24
        Wire.Hardpoints.AllocPad = 0; // +0x30; byte copied from an uninitialised stack slot
        Wire.Hardpoints.Begin = nullptr;        // +0x34
        Wire.Hardpoints.End = nullptr;          // +0x38
        Wire.Hardpoints.Cap = nullptr;          // +0x3c
    }
    // FUN_06d9b020
    ~CCommonFireWeaponPacket() override {
        // No test: free, then the three dwords of the hardpoint vector cleared.
        ::operator delete(Wire.Hardpoints.Begin);
        Wire.Hardpoints.Begin = nullptr;
        Wire.Hardpoints.End = nullptr;
        Wire.Hardpoints.Cap = nullptr;
    }
    PayloadCommonFireWeapon Wire;   // +0x20
};

// FLPACKET_COMMON_UPDATEOBJECT -- id 0x10001, registered at 06d9ad03.
// Factory FUN_06d9aed0: operator new(0x4c) + ctor FUN_06d9af10. Vtable .rdata:06db4378 =
// { 06d9af50, 06da49e0, 06da4ca0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonUpdateObjectPacket : public CDAPacket {
public:
    CCommonUpdateObjectPacket() : CDAPacket(FLPACKET_COMMON_UPDATEOBJECT) {
        Wire.Position = {0.0f, 0.0f, 0.0f};     // +0x28
        Wire.Orientation.w = 1.0f;              // +0x34
        Wire.Orientation.x = 0.0f;              // +0x38
        Wire.Orientation.y = 0.0f;              // +0x3c
        Wire.Orientation.z = 0.0f;              // +0x40
    }
    PayloadCommonUpdateObject Wire;   // +0x20
};

// FLPACKET_COMMON_CHATMSG -- id 0x10005, registered at 06d9ad19.
// Factory FUN_06d9b730: operator new(0x30) + ctor FUN_06d9b770. Vtable .rdata:06db4428 =
// { 06d9b7a0, 06da6420, 06da65d0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonChatMsgPacket : public CDAPacket {
public:
    CCommonChatMsgPacket() : CDAPacket(FLPACKET_COMMON_CHATMSG) {
        Wire.Buffer = nullptr;                  // +0x2c
        Wire.Size = 0;                          // +0x28
        Wire.SenderID = 0;                      // +0x24
        Wire.TargetID = 0;                      // +0x20
    }
    // FUN_06d9b7c0
    ~CCommonChatMsgPacket() override {
        if (Wire.Buffer != nullptr) {
            ::operator delete(Wire.Buffer);
        }
    }
    PayloadCommonChatMsg Wire;   // +0x20
};

// FLPACKET_COMMON_ACTIVATEEQUIP -- id 0x10008, registered at 06d9ad2f.
// Factory FUN_06d9b7f0: operator new(0x28) + ctor FUN_06d9b830. Vtable .rdata:06db4438 =
// { 06d9af50, 06da67a0, 06da68f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonActivateEquipPacket : public CDAPacket {
public:
    CCommonActivateEquipPacket() : CDAPacket(FLPACKET_COMMON_ACTIVATEEQUIP) {
        Wire.EquipID = 0;                       // +0x26
    }
    PayloadCommonActivateEquip Wire;   // +0x20
};

// FLPACKET_COMMON_SETTARGET -- id 0x10004, registered at 06d9ad45.
// Factory FUN_06d9ba20: operator new(0x2c) + ctor FUN_06d9ba60. Vtable .rdata:06db4488 =
// { 06d9af50, 06da8b50, 06da8cd0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonSetTargetPacket : public CDAPacket {
public:
    CCommonSetTargetPacket() : CDAPacket(FLPACKET_COMMON_SETTARGET) {
        Wire.SubObjID = 0;                      // +0x28
        Wire.TargetSubObjID = 0;                // +0x2a
    }
    PayloadCommonSetTarget Wire;   // +0x20
};

// FLPACKET_COMMON_ACTIVATECRUISE -- id 0x1000e, registered at 06d9ad5b.
// Factory FUN_06d9b860: operator new(0x28) + ctor FUN_06d9b8a0. Vtable .rdata:06db4448 =
// { 06d9af50, 06db1b60, 06da6a50, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonActivateCruisePacket : public CDAPacket {
public:
    CCommonActivateCruisePacket() : CDAPacket(FLPACKET_COMMON_ACTIVATECRUISE) {
    }
    PayloadCommonActivateCruise Wire;   // +0x20
};

// FLPACKET_COMMON_ACTIVATETHRUSTERS -- id 0x10015, registered at 06d9ad71.
// Factory FUN_06d9b8d0: operator new(0x28) + ctor FUN_06d9b910. Vtable .rdata:06db4458 =
// { 06d9af50, 06dab0e0, 06daf230, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonActivateThrustersPacket : public CDAPacket {
public:
    CCommonActivateThrustersPacket() : CDAPacket(FLPACKET_COMMON_ACTIVATETHRUSTERS) {
    }
    PayloadCommonActivateThrusters Wire;   // +0x20
};

// FLPACKET_COMMON_GOTRADELANE -- id 0x1000f, registered at 06d9ad87.
// Factory FUN_06d9b940: operator new(0x30) + ctor FUN_06d9b980. Vtable .rdata:06db4468 =
// { 06d9af50, 06da6b80, 06da6cf0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonGoTradeLanePacket : public CDAPacket {
public:
    CCommonGoTradeLanePacket() : CDAPacket(FLPACKET_COMMON_GOTRADELANE) {
    }
    PayloadCommonGoTradelane Wire;   // +0x20
};

// FLPACKET_COMMON_STOPTRADELANE -- id 0x10010, registered at 06d9ad9d.
// Factory FUN_06d9b9b0: operator new(0x2c) + ctor FUN_06d9b9f0. Vtable .rdata:06db4478 =
// { 06d9af50, 06db0160, 06da6e40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonStopTradeLanePacket : public CDAPacket {
public:
    CCommonStopTradeLanePacket() : CDAPacket(FLPACKET_COMMON_STOPTRADELANE) {
        Wire.ShipID = 0;                        // +0x20
        Wire.TradelaneRing1 = 0;                // +0x24
        Wire.TradelaneRing2 = 0;                // +0x28
    }
    PayloadCommonStopTradelane Wire;   // +0x20
};

// FLPACKET_COMMON_SET_WEAPON_GROUP -- id 0x10011, registered at 06d9adb3.
// Factory FUN_06d9b050: operator new(0x2c) + ctor FUN_06d9b090. Vtable .rdata:06db4398 =
// { 06d9b0c0, 06da6190, 06da5bc0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonSetWeaponGroupPacket : public CDAPacket {
public:
    CCommonSetWeaponGroupPacket() : CDAPacket(FLPACKET_COMMON_SET_WEAPON_GROUP) {
        Wire.Buffer = nullptr;                  // +0x20
        Wire.OwnsBuffer = 0;                   // +0x28
    }
    // FUN_06d9b0e0
    ~CCommonSetWeaponGroupPacket() override {
        // The byte at +0x28 says whether the packet owns the block at +0x20 -- the
        // IClient-side sender sets it on the CALLER's pointer, the IServerImpl-side one on
        // its own copy (the original's wire decoder also sets it, on its own allocation).
        if (Wire.OwnsBuffer != 0 &&
            Wire.Buffer != nullptr) {   // 06d9b0f0
            ::operator delete(Wire.Buffer);
            Wire.Buffer = nullptr;
        }
    }
    PayloadCommonBuffer Wire;   // +0x20
};

// FLPACKET_COMMON_PLAYER_TRADE -- id 0x10012, registered at 06d9adc9.
// Factory FUN_06d9ba90: operator new(0x44) + ctor FUN_06d9bad0. Vtable .rdata:06db4498 =
// { 06d9af50, 06da7030, 06da7430, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonPlayerTradePacket : public CDAPacket {
public:
    CCommonPlayerTradePacket() : CDAPacket(FLPACKET_COMMON_PLAYER_TRADE) {
        Wire.SubType = 0;                       // +0x20
        Wire.Reason = 0;                        // +0x24
        Wire.ShipID = 0;                        // +0x28
        Wire.EquipArchID = 0xffffffff;         // +0x34
        Wire.EquipCount = 0;                    // +0x38
        Wire.EquipStatus = 0.0f;                // +0x3c
        Wire.Money = 0;                         // +0x2c
        Wire.Accepted = 0;                     // +0x30
    }
    PayloadCommonPlayerTrade Wire;   // +0x20
};

// FLPACKET_COMMON_SET_VISITED_STATE -- id 0x10013, registered at 06d9addf.
// Factory FUN_06d9b110: operator new(0x2c) + ctor FUN_06d9b150. Vtable .rdata:06db43a8 =
// { 06d9b180, 06da6190, 06da62d0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonSetVisitedStatePacket : public CDAPacket {
public:
    CCommonSetVisitedStatePacket() : CDAPacket(FLPACKET_COMMON_SET_VISITED_STATE) {
        Wire.Buffer = nullptr;                  // +0x20
        Wire.OwnsBuffer = 0;                   // +0x28
    }
    // FUN_06d9b1a0
    ~CCommonSetVisitedStatePacket() override {
        // +0x28: owns-the-block flag, as in SET_WEAPON_GROUP.
        if (Wire.OwnsBuffer != 0 &&
            Wire.Buffer != nullptr) {   // 06d9b1b0
            ::operator delete(Wire.Buffer);
            Wire.Buffer = nullptr;
        }
    }
    PayloadCommonBuffer Wire;   // +0x20
};

// FLPACKET_COMMON_JETTISONCARGO -- id 0x10014, registered at 06d9adf5.
// Factory FUN_06d9bb10: operator new(0x2c) + ctor FUN_06d9bb50. Vtable .rdata:06db44a8 =
// { 06d9af50, 06dae620, 06da78d0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonJettisonCargoPacket : public CDAPacket {
public:
    CCommonJettisonCargoPacket() : CDAPacket(FLPACKET_COMMON_JETTISONCARGO) {
        Wire.ObjectID = 0;                      // +0x20
        Wire.ItemID = 0;                        // +0x24
        Wire.Count = 0;                         // +0x28
    }
    PayloadCommonJettisonCargo Wire;   // +0x20
};

// FLPACKET_COMMON_REQUEST_BEST_PATH -- id 0x10016, registered at 06d9ae0b.
// Factory FUN_06d9b1d0: operator new(0x2c) + ctor FUN_06d9b210. Vtable .rdata:06db43b8 =
// { 06d9b240, 06da6190, 06da62d0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonRequestBestPathPacket : public CDAPacket {
public:
    CCommonRequestBestPathPacket() : CDAPacket(FLPACKET_COMMON_REQUEST_BEST_PATH) {
        Wire.Buffer = nullptr;                  // +0x20
        Wire.OwnsBuffer = 0;                   // +0x28
    }
    // FUN_06d9b260
    ~CCommonRequestBestPathPacket() override {
        // +0x28: owns-the-block flag, as in SET_WEAPON_GROUP.
        if (Wire.OwnsBuffer != 0 &&
            Wire.Buffer != nullptr) {   // 06d9b270
            ::operator delete(Wire.Buffer);
            Wire.Buffer = nullptr;
        }
    }
    PayloadCommonBuffer Wire;   // +0x20
};

// FLPACKET_COMMON_REQUEST_PLAYER_STATS -- id 0x10018, registered at 06d9ae21.
// Factory FUN_06d9b290: operator new(0x2c) + ctor FUN_06d9b2d0. Vtable .rdata:06db43c8 =
// { 06d9b300, 06da6190, 06da62d0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonRequestPlayerStatsPacket : public CDAPacket {
public:
    CCommonRequestPlayerStatsPacket() : CDAPacket(FLPACKET_COMMON_REQUEST_PLAYER_STATS) {
        Wire.Buffer = nullptr;                  // +0x20
        Wire.OwnsBuffer = 0;                   // +0x28
    }
    // FUN_06d9b320
    ~CCommonRequestPlayerStatsPacket() override {
        // +0x28: owns-the-block flag, as in SET_WEAPON_GROUP.
        if (Wire.OwnsBuffer != 0 &&
            Wire.Buffer != nullptr) {   // 06d9b330
            ::operator delete(Wire.Buffer);
            Wire.Buffer = nullptr;
        }
    }
    PayloadCommonBuffer Wire;   // +0x20
};

// FLPACKET_COMMON_POP_UP_DIALOG -- id 0x1001b, registered at 06d9ae37.
// Factory FUN_06d9b350: operator new(0x34) + ctor FUN_06d9b390. Vtable .rdata:06db43d8 =
// { 06d9b3d0, 06da5de0, 06da5fe0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonPopUpDialogPacket : public CDAPacket {
public:
    CCommonPopUpDialogPacket() : CDAPacket(FLPACKET_COMMON_POP_UP_DIALOG) {
        Wire.TitleSize = 0;                         // +0x20
        Wire.TitleData = nullptr;                 // +0x24
        Wire.TextSize = 0;                         // +0x28
        Wire.TextData = nullptr;                 // +0x2c
        Wire.Buttons = 0;                       // +0x30
    }
    // FUN_06d9b3f0
    ~CCommonPopUpDialogPacket() override {
        // Retail frees +0x2c FIRST and +0x24 second.
        if (Wire.TextData != nullptr) {   // 06d9b3f9..06d9b403
            ::operator delete(Wire.TextData);
        }
        if (Wire.TitleData != nullptr) {   // 06d9b409..06d9b413
            ::operator delete(Wire.TitleData);
        }
    }
    PayloadCommonPopUpDialog Wire;   // +0x20
};

// FLPACKET_COMMON_REQUEST_GROUP_POSITIONS -- id 0x10017, registered at 06d9ae4d.
// Factory FUN_06d9b430: operator new(0x2c) + ctor FUN_06d9b470. Vtable .rdata:06db43e8 =
// { 06d9b4a0, 06da6190, 06da62d0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonRequestGroupPositionsPacket : public CDAPacket {
public:
    CCommonRequestGroupPositionsPacket() : CDAPacket(FLPACKET_COMMON_REQUEST_GROUP_POSITIONS) {
        Wire.Buffer = nullptr;                  // +0x20
        Wire.OwnsBuffer = 0;                   // +0x28
    }
    // FUN_06d9b4c0
    ~CCommonRequestGroupPositionsPacket() override {
        // +0x28: owns-the-block flag, as in SET_WEAPON_GROUP.
        if (Wire.OwnsBuffer != 0 &&
            Wire.Buffer != nullptr) {   // 06d9b4d0
            ::operator delete(Wire.Buffer);
            Wire.Buffer = nullptr;
        }
    }
    PayloadCommonBuffer Wire;   // +0x20
};

// FLPACKET_COMMON_SET_MISSION_LOG -- id 0x10019, registered at 06d9ae63.
// Factory FUN_06d9b4f0: operator new(0x2c) + ctor FUN_06d9b530. Vtable .rdata:06db43f8 =
// { 06d9b560, 06da6190, 06da62d0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonSetMissionLogPacket : public CDAPacket {
public:
    CCommonSetMissionLogPacket() : CDAPacket(FLPACKET_COMMON_SET_MISSION_LOG) {
        Wire.Buffer = nullptr;                  // +0x20
        Wire.OwnsBuffer = 0;                   // +0x28
    }
    // FUN_06d9b580
    ~CCommonSetMissionLogPacket() override {
        // +0x28: owns-the-block flag, as in SET_WEAPON_GROUP.
        if (Wire.OwnsBuffer != 0 &&
            Wire.Buffer != nullptr) {   // 06d9b590
            ::operator delete(Wire.Buffer);
            Wire.Buffer = nullptr;
        }
    }
    PayloadCommonBuffer Wire;   // +0x20
};

// FLPACKET_COMMON_REQUEST_RANK_LEVEL -- id 0x1001a, registered at 06d9ae79.
// Factory FUN_06d9b670: operator new(0x2c) + ctor FUN_06d9b6b0. Vtable .rdata:06db4418 =
// { 06d9b6e0, 06da6190, 06da62d0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonRequestRankLevelPacket : public CDAPacket {
public:
    CCommonRequestRankLevelPacket() : CDAPacket(FLPACKET_COMMON_REQUEST_RANK_LEVEL) {
        Wire.Buffer = nullptr;                  // +0x20
        Wire.OwnsBuffer = 0;                   // +0x28
    }
    // FUN_06d9b700
    ~CCommonRequestRankLevelPacket() override {
        // +0x28: owns-the-block flag, as in SET_WEAPON_GROUP.
        if (Wire.OwnsBuffer != 0 &&
            Wire.Buffer != nullptr) {   // 06d9b710
            ::operator delete(Wire.Buffer);
            Wire.Buffer = nullptr;
        }
    }
    PayloadCommonBuffer Wire;   // +0x20
};

// FLPACKET_COMMON_SET_INTERFACE_STATE -- id 0x1001c, registered at 06d9ae8f.
// Factory FUN_06d9b5b0: operator new(0x2c) + ctor FUN_06d9b5f0. Vtable .rdata:06db4408 =
// { 06d9b620, 06da6190, 06da62d0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonSetInterfaceStatePacket : public CDAPacket {
public:
    CCommonSetInterfaceStatePacket() : CDAPacket(FLPACKET_COMMON_SET_INTERFACE_STATE) {
        Wire.Buffer = nullptr;                  // +0x20
        Wire.OwnsBuffer = 0;                   // +0x28
    }
    // FUN_06d9b640
    ~CCommonSetInterfaceStatePacket() override {
        // +0x28: owns-the-block flag, as in SET_WEAPON_GROUP.
        if (Wire.OwnsBuffer != 0 &&
            Wire.Buffer != nullptr) {   // 06d9b650
            ::operator delete(Wire.Buffer);
            Wire.Buffer = nullptr;
        }
    }
    PayloadCommonBuffer Wire;   // +0x20
};

// FLPACKET_COMMON_TRACTOROBJECTS -- id 0x1001d, registered at 06d9aea5.
// Factory FUN_06d9bb80: operator new(0x38) + ctor FUN_06d9bbc0. Vtable .rdata:06db44b8 =
// { 06d9bc00, 06da7a00, 06da7b90, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CCommonTractorObjectsPacket : public CDAPacket {
public:
    CCommonTractorObjectsPacket() : CDAPacket(FLPACKET_COMMON_TRACTOROBJECTS) {
        Wire.ObjectID = 0;                      // +0x20
        Wire.TractorEquipID = 0;                // +0x24
        Wire.TargetIDs.AllocPad = 0; // +0x28; byte copied from an uninitialised stack slot
        Wire.TargetIDs.Begin = nullptr;         // +0x2c
        Wire.TargetIDs.End = nullptr;           // +0x30
        Wire.TargetIDs.Cap = nullptr;           // +0x34
    }
    // FUN_06d9bc20
    ~CCommonTractorObjectsPacket() override {
        // No test: free, then the three vector dwords cleared.
        ::operator delete(Wire.TargetIDs.Begin);
        Wire.TargetIDs.Begin = nullptr;
        Wire.TargetIDs.End = nullptr;
        Wire.TargetIDs.Cap = nullptr;
    }
    PayloadCommonTractorObjects Wire;   // +0x20
};

// ===========================================================================
// Channel 2 -- the classes registered by FUN_06d9bc80, in its registration order.
// ===========================================================================

// FLPACKET_SERVER_CONNECTRESPONSE -- id 0x20001, registered at 06d9bc8d.
// Factory FUN_06d9c7b0: operator new(0x24) + ctor FUN_06d9c7f0. Vtable .rdata:06db4fec =
// { 06d9af50, 06db0310, 06db03f0, 06da8240 }.
class CServerConnectResponsePacket : public CDAPacket {
public:
    CServerConnectResponsePacket() : CDAPacket(FLPACKET_SERVER_CONNECTRESPONSE) {
        Wire.ClientID = 0;                      // +0x20
    }
    void Dump(std::ostream& out) const override;   // 06da8240
    PayloadServerConnectResponse Wire;   // +0x20
};

// FLPACKET_SERVER_LOGINRESPONSE -- id 0x20002, registered at 06d9bca3.
// Factory FUN_06d9c820: operator new(0x24) + ctor FUN_06d9c860. Vtable .rdata:06db4ffc =
// { 06d9af50, 06da82e0, 06da83c0, 06da84a0 }.
class CServerLoginResponsePacket : public CDAPacket {
public:
    CServerLoginResponsePacket() : CDAPacket(FLPACKET_SERVER_LOGINRESPONSE) {
        Wire.Field_0x00 = 0;                    // +0x20
    }
    void Dump(std::ostream& out) const override;   // 06da84a0
    PayloadServerByte Wire;   // +0x20
};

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
    PayloadServerDamageObject Wire;   // +0x20; objectID is left alone, as retail's ctor does
};

// FLPACKET_SERVER_DESTROYOBJECT -- id 0x20006, registered at 06d9bccf.
// Factory FUN_06d9cac0: operator new(0x28) + ctor FUN_06d9cb00. Vtable .rdata:06db503c =
// { 06d9af50, 06dab0e0, 06daf230, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerDestroyObjectPacket : public CDAPacket {
public:
    CServerDestroyObjectPacket() : CDAPacket(FLPACKET_SERVER_DESTROYOBJECT) {
        Wire.ObjectID = 0;                      // +0x20
        Wire.DestroyType = 0;                   // +0x24
    }
    PayloadServerDestroyObject Wire;   // +0x20
};

// FLPACKET_SERVER_CREATESHIP -- id 0x20004, registered at 06d9bce5.
// Factory FUN_06d9cc20: operator new(0xec) + ctor FUN_06d9cc60. Vtable .rdata:06db3fc4 =
// { 06d98640, 06d97d20, 06d98250, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerCreateShipPacket : public CRPCCreateObjectPacket {
public:
    // FUN_06d9cc60. wire.Header is built first, by RPCCreateObjectWire's constructors
    // (the head, then COMMON.DLL's std::list<CollisionGroupDesc> ctor at +0x74 and
    // DamageList ctor at +0x80); the body is the tail. The offsets here and in the destructor
    // are retail's (header 0x7c). The port's RPCCreateObjectWire is 0x80 bytes (this build's
    // std::list and DamageList, Containers.h), so every tail field sits 4 bytes later.
    CServerCreateShipPacket() : CRPCCreateObjectPacket(FLPACKET_SERVER_CREATESHIP) {
        Wire.UsingTradelane = 0;         // byte +0x9c
        Wire.VelXBits = 0;                // +0xa0
        Wire.VelY = 0.0f;                 // +0xa4 (integer 0 == +0.0f)
        Wire.VelZ = 0.0f;                 // +0xa8
        Wire.AngVelXBits = 0;             // +0xac
        Wire.AngVelY = 0.0f;              // +0xb0
        Wire.AngVelZ = 0.0f;              // +0xb4
        Wire.Throttle = 0.0f;             // +0xb8
        Wire.OwnerPlayer = 0;             // +0xbc
        Wire.GroupNameID = 0;             // word +0xc0
        Wire.ReputationRank = 0;          // byte +0xc2
        Wire.GroupID = 0;                 // word +0xc4
        Wire.NameASize = 0;               // +0xc8
        Wire.NameABuffer = nullptr;       // +0xcc
        Wire.NameBSize = 0;               // +0xd0
        Wire.NameBBuffer = nullptr;       // +0xd4
        Wire.DisplayNameLength = 0;       // +0xd8
        Wire.DisplayName = nullptr;       // +0xdc
        Wire.Affiliation = 0;             // +0xe0
        Wire.Attitude = 0.0f;             // +0xe4
        Wire.MarkedBy = 0;               // byte +0xe8
    }
    // FUN_06d97b90
    ~CServerCreateShipPacket() override {
        if (Wire.DisplayName != nullptr) {                     // 06d97bab..06d97bc3 (+0xdc)
            ::operator delete(Wire.DisplayName);
            Wire.DisplayName = nullptr;
        }
        if (Wire.NameBBuffer != nullptr) {                     // 06d97bd1..06d97bdc (+0xd4)
            ::operator delete(Wire.NameBBuffer);
        }
        if (Wire.NameABuffer != nullptr) {                     // 06d97be4..06d97bef (+0xcc)
            ::operator delete(Wire.NameABuffer);
        }
        // 06d97bf9 stores the abstract base vptr 06db3fb4; wire.Header's destructor and
        // ~CDAPacket follow.
    }
    PayloadServerCreateShip Wire;   // +0x20; retail's class is operator new(0xec)
};
static_assert(sizeof(CServerCreateShipPacket) == 0x20 + sizeof(PayloadServerCreateShip),
              "FLPACKET_SERVER_CREATESHIP: the payload member starts at +0x20");

// FLPACKET_SERVER_REQUEST_RETURNED -- id 0x20044, registered at 06d9bcfb.
// Factory FUN_06d9d3d0: operator new(0x28) + ctor FUN_06d9d410. Vtable .rdata:06db50cc =
// { 06d9af50, 06daa820, 06daa990, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerRequestReturnedPacket : public CDAPacket {
public:
    CServerRequestReturnedPacket() : CDAPacket(FLPACKET_SERVER_REQUEST_RETURNED) {
    }
    PayloadServerRequestReturned Wire;   // +0x20
};

// FLPACKET_SERVER_CHARACTERINFO -- id 0x20003, registered at 06d9bd11.
// Factory FUN_06d9d4b0: operator new(0x30) + ctor FUN_06d9d4f0. Vtable .rdata:06db3dc4 =
// { 06d95b70, 06d949d0, 06d934d0, 06d93310 }.
class CDAPCharacterInfo : public CDAPacket {
public:
    CDAPCharacterInfo() : CDAPacket(FLPACKET_SERVER_CHARACTERINFO) {
        RPCPacketBuildListSentinel(&Wire.Records, 0x0c);   // operator new(0xc), m_Head
    }
    // FUN_06d93350
    ~CDAPCharacterInfo() override {
        // Every record first (two id blocks, the collision list, the equipment handle, the
        // two strings, the record), then the nodes through FUN_06d901f0 and the sentinel.
        Wire.Records.Release();
    }
    void Dump(std::ostream& out) const override;   // 06d93310
    PayloadServerCharacterInfo Wire;   // +0x20
};

// FLPACKET_SERVER_LAUNCH -- id 0x20007, registered at 06d9bd27.
// Factory FUN_06d9d570: operator new(0x48) + ctor FUN_06d9d5b0. Vtable .rdata:06db50ec =
// { 06d9af50, 06daab40, 06daad40, 06daaee0 }.
class CServerLaunchPacket : public CDAPacket {
public:
    CServerLaunchPacket() : CDAPacket(FLPACKET_SERVER_LAUNCH) {
        Wire.Position = {0.0f, 0.0f, 0.0f};     // +0x2c
        Wire.Orientation.w = 1.0f;              // +0x38
        Wire.Orientation.x = 0.0f;              // +0x3c
        Wire.Orientation.y = 0.0f;              // +0x40
        Wire.Orientation.z = 0.0f;              // +0x44
    }
    void Dump(std::ostream& out) const override;   // 06daaee0
    PayloadServerLaunch Wire;   // +0x20
};

// FLPACKET_SERVER_CHARSELECTVERIFIED -- id 0x20008, registered at 06d9bd3d.
// Factory FUN_06d9db50: operator new(0x30) + ctor FUN_06d9db90. Vtable .rdata:06db517c =
// { 06d9af50, 06dabdf0, 06dabf10, 06dac020 }.
class CServerCharSelectVerifiedPacket : public CDAPacket {
public:
    CServerCharSelectVerifiedPacket() : CDAPacket(FLPACKET_SERVER_CHARSELECTVERIFIED) {
    }
    void Dump(std::ostream& out) const override;   // 06dac020
    PayloadServerCharSelectVerified Wire;   // +0x20
};

// FLPACKET_SERVER_ACTIVATEOBJECT -- id 0x2000a, registered at 06d9bd53.
// Factory FUN_06d9ca50: operator new(0x2c) + ctor FUN_06d9ca90. Vtable .rdata:06db502c =
// { 06d9af50, 06da8e30, 06da8f80, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerActivateObjectPacket : public CDAPacket {
public:
    CServerActivateObjectPacket() : CDAPacket(FLPACKET_SERVER_ACTIVATEOBJECT) {
    }
    PayloadServerActivateObject Wire;   // +0x20
};

// FLPACKET_SERVER_LAND -- id 0x2000b, registered at 06d9bd69.
// Factory FUN_06d9d440: operator new(0x2c) + ctor FUN_06d9d480. Vtable .rdata:06db50dc =
// { 06d9af50, 06db0160, 06da6e40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerLandPacket : public CDAPacket {
public:
    CServerLandPacket() : CDAPacket(FLPACKET_SERVER_LAND) {
    }
    ServerLandInfo Wire;   // +0x20
};

// FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST -- id 0x2000e, registered at 06d9bd7f.
// Factory FUN_06d9dd10: operator new(0x24) + ctor FUN_06d9dd50. Vtable .rdata:06db51ac =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerGFCompleteNewsBroadcastListPacket : public CDAPacket {
public:
    CServerGFCompleteNewsBroadcastListPacket() : CDAPacket(FLPACKET_SERVER_GFCOMPLETENEWSBROADCASTLIST) {
    }
    PayloadServerDword Wire;   // +0x20
};

// FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST -- id 0x20010, registered at 06d9bd95.
// Factory FUN_06d9dca0: operator new(0x24) + ctor FUN_06d9dce0. Vtable .rdata:06db519c =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerGFCompleteMissionComputerListPacket : public CDAPacket {
public:
    CServerGFCompleteMissionComputerListPacket() : CDAPacket(FLPACKET_SERVER_GFCOMPLETEMISSIONCOMPUTERLIST) {
    }
    PayloadServerDword Wire;   // +0x20
};

// FLPACKET_SERVER_GFCOMPLETECHARLIST -- id 0x2000f, registered at 06d9bdab.
// Factory FUN_06d9dc30: operator new(0x24) + ctor FUN_06d9dc70. Vtable .rdata:06db518c =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerGFCompleteCharListPacket : public CDAPacket {
public:
    CServerGFCompleteCharListPacket() : CDAPacket(FLPACKET_SERVER_GFCOMPLETECHARLIST) {
    }
    PayloadServerDword Wire;   // +0x20
};

// FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST -- id 0x20011, registered at 06d9bdc1.
// Factory FUN_06d9dd80: operator new(0x24) + ctor FUN_06d9ddc0. Vtable .rdata:06db51bc =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerGFCompleteScriptBehaviorListPacket : public CDAPacket {
public:
    CServerGFCompleteScriptBehaviorListPacket() : CDAPacket(FLPACKET_SERVER_GFCOMPLETESCRIPTBEHAVIORLIST) {
    }
    PayloadServerDword Wire;   // +0x20
};

// FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST -- id 0x20013, registered at 06d9bdd7.
// Factory FUN_06d9ddf0: operator new(0x24) + ctor FUN_06d9de30. Vtable .rdata:06db51cc =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerGFCompleteAmbientScriptListPacket : public CDAPacket {
public:
    CServerGFCompleteAmbientScriptListPacket() : CDAPacket(FLPACKET_SERVER_GFCOMPLETEAMBIENTSCRIPTLIST) {
    }
    PayloadServerDword Wire;   // +0x20
};

// FLPACKET_SERVER_SYSTEM_SWITCH_OUT -- id 0x20021, registered at 06d9bded.
// Factory FUN_06d9cb30: operator new(0x28) + ctor FUN_06d9cb70. Vtable .rdata:06db504c =
// { 06d9af50, 06da9110, 06d95d40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSystemSwitchOutPacket : public CDAPacket {
public:
    CServerSystemSwitchOutPacket() : CDAPacket(FLPACKET_SERVER_SYSTEM_SWITCH_OUT) {
    }
    ServerSystemSwitchOutInfo Wire;   // +0x20
};

// FLPACKET_SERVER_SYSTEM_SWITCH_IN -- id 0x20022, registered at 06d9be03.
// Factory FUN_06d9cba0: operator new(0x44) + ctor FUN_06d9cbe0. Vtable .rdata:06db505c =
// { 06d9af50, 06da9260, 06da9430, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSystemSwitchInPacket : public CDAPacket {
public:
    CServerSystemSwitchInPacket() : CDAPacket(FLPACKET_SERVER_SYSTEM_SWITCH_IN) {
        Wire.Position = {0.0f, 0.0f, 0.0f};     // +0x28
        Wire.Orientation.w = 1.0f;              // +0x34
        Wire.Orientation.x = 0.0f;              // +0x38
        Wire.Orientation.y = 0.0f;              // +0x3c
        Wire.Orientation.z = 0.0f;              // +0x40
    }
    PayloadServerSystemSwitchIn Wire;   // +0x20
};

// FLPACKET_SERVER_SETSHIPARCH -- id 0x20023, registered at 06d9be19.
// Factory FUN_06d9c740: operator new(0x24) + ctor FUN_06d9c780. Vtable .rdata:06db4fdc =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetShipArchPacket : public CDAPacket {
public:
    CServerSetShipArchPacket() : CDAPacket(FLPACKET_SERVER_SETSHIPARCH) {
        Wire.Field_0x00 = 0;                    // +0x20
    }
    PayloadServerDword Wire;   // +0x20
};

// FLPACKET_SERVER_SETEQUIPMENT -- id 0x20024, registered at 06d9be2f.
// Factory FUN_06d9c660: operator new(0x24) + ctor FUN_06d9c6a0. Vtable .rdata:06db3cf0 =
// { 06d91320, 06d916a0, 06d95bf0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetEquipmentPacket : public CRPCEquipListPacket {
public:
    CServerSetEquipmentPacket() : CRPCEquipListPacket(FLPACKET_SERVER_SETEQUIPMENT) {
        EquipHandle = nullptr;                  // +0x20
    }
    // FUN_06d91310
    ~CServerSetEquipmentPacket() override {
        // Own vptr store, then JMP FUN_06da21d0 -- ~CRPCEquipListPacket.
    }
};

// FLPACKET_SERVER_SETCARGO -- id 0x20025, registered at 06d9be45.
// Factory FUN_06d9c6d0: operator new(0x24) + ctor FUN_06d9c710. Vtable .rdata:06db3d10 =
// { 06d91680, 06d916a0, 06d95bf0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetCargoPacket : public CRPCEquipListPacket {
public:
    CServerSetCargoPacket() : CRPCEquipListPacket(FLPACKET_SERVER_SETCARGO) {
        EquipHandle = nullptr;                  // +0x20
    }
    // FUN_06d91670
    ~CServerSetCargoPacket() override {
        // Own vptr store, then JMP FUN_06da21d0 -- ~CRPCEquipListPacket.
    }
};

// FLPACKET_SERVER_REQUESTCREATESHIPRESP -- id 0x20027, registered at 06d9be5b.
// Factory FUN_06d9c5f0: operator new(0x28) + ctor FUN_06d9c630. Vtable .rdata:06db4fcc =
// { 06d9af50, 06da7fe0, 06da8100, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerRequestCreateShipRespPacket : public CDAPacket {
public:
    CServerRequestCreateShipRespPacket() : CDAPacket(FLPACKET_SERVER_REQUESTCREATESHIPRESP) {
    }
    PayloadServerRequestCreateShipResp Wire;   // +0x20
};

// FLPACKET_SERVER_SETSTARTROOM -- id 0x2000d, registered at 06d9be71.
// Factory FUN_06d9de60: operator new(0x28) + ctor FUN_06d9dea0. Vtable .rdata:06db51dc =
// { 06d9af50, 06da9110, 06d95d40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetStartRoomPacket : public CDAPacket {
public:
    CServerSetStartRoomPacket() : CDAPacket(FLPACKET_SERVER_SETSTARTROOM) {
    }
    PayloadServerDwordPair Wire;   // +0x20
};

// FLPACKET_SERVER_GFDESTROYCHARACTER -- id 0x20015, registered at 06d9be87.
// Factory FUN_06d9ded0: operator new(0x28) + ctor FUN_06d9df10. Vtable .rdata:06db51ec =
// { 06d9af50, 06da9110, 06d95d40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerGFDestroyCharacterPacket : public CDAPacket {
public:
    CServerGFDestroyCharacterPacket() : CDAPacket(FLPACKET_SERVER_GFDESTROYCHARACTER) {
    }
    PayloadServerDwordPair Wire;   // +0x20
};

// FLPACKET_SERVER_GFDESTROYNEWSBROADCAST -- id 0x20014, registered at 06d9be9d.
// Factory FUN_06d9dfb0: operator new(0x28) + ctor FUN_06d9dff0. Vtable .rdata:06db520c =
// { 06d9af50, 06da9110, 06d95d40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerGFDestroyNewsBroadcastPacket : public CDAPacket {
public:
    CServerGFDestroyNewsBroadcastPacket() : CDAPacket(FLPACKET_SERVER_GFDESTROYNEWSBROADCAST) {
    }
    PayloadServerDwordPair Wire;   // +0x20
};

// FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER -- id 0x20016, registered at 06d9beb3.
// Factory FUN_06d9df40: operator new(0x28) + ctor FUN_06d9df80. Vtable .rdata:06db51fc =
// { 06d9af50, 06da9110, 06d95d40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerGFDestroyMissionComputerPacket : public CDAPacket {
public:
    CServerGFDestroyMissionComputerPacket() : CDAPacket(FLPACKET_SERVER_GFDESTROYMISSIONCOMPUTER) {
    }
    PayloadServerDwordPair Wire;   // +0x20
};

// FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR -- id 0x20017, registered at 06d9bec9.
// Factory FUN_06d9e020: operator new(0x28) + ctor FUN_06d9e060. Vtable .rdata:06db521c =
// { 06d9af50, 06da9110, 06d95d40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerGFDestroyScriptBehaviorPacket : public CDAPacket {
public:
    CServerGFDestroyScriptBehaviorPacket() : CDAPacket(FLPACKET_SERVER_GFDESTROYSCRIPTBEHAVIOR) {
    }
    PayloadServerDwordPair Wire;   // +0x20
};

// FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT -- id 0x20019, registered at 06d9bedf.
// Factory FUN_06d9e090: operator new(0x28) + ctor FUN_06d9e0d0. Vtable .rdata:06db522c =
// { 06d9af50, 06da9110, 06d95d40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerGFDestroyAmbientScriptPacket : public CDAPacket {
public:
    CServerGFDestroyAmbientScriptPacket() : CDAPacket(FLPACKET_SERVER_GFDESTROYAMBIENTSCRIPT) {
    }
    PayloadServerDwordPair Wire;   // +0x20
};

// FLPACKET_SERVER_GFSCRIPTBEHAVIOR -- id 0x2001a, registered at 06d9bef5.
// Factory FUN_06d9e100: operator new(0x28) + ctor FUN_06d9e140. Vtable .rdata:06db3f24 =
// { 06d976e0, 06d97570, 06d978f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerGFScriptBehaviorPacket : public CDAPacket {
public:
    CServerGFScriptBehaviorPacket() : CDAPacket(FLPACKET_SERVER_GFSCRIPTBEHAVIOR) {
        Wire.Size = 0;                          // +0x20
        Wire.Buffer = nullptr;                  // +0x24
    }
    // FUN_06d97540
    ~CServerGFScriptBehaviorPacket() override {
        if (Wire.Buffer != nullptr) {   // 06d97543..06d97551
            ::operator delete(Wire.Buffer);
        }
    }
    PayloadServerBlob Wire;   // +0x20
};

// FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT -- id 0x2001f, registered at 06d9bf0b.
// Factory FUN_06d9e250: operator new(0x28) + ctor FUN_06d9e290. Vtable .rdata:06db3f44 =
// { 06d978a0, 06da6190, 06d97730, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerGFUpdateAmbientScriptPacket : public CDAPacket {
public:
    CServerGFUpdateAmbientScriptPacket() : CDAPacket(FLPACKET_SERVER_GFUPDATEAMBIENTSCRIPT) {
        Wire.Buffer = nullptr;                  // +0x20
        Wire.Size = 0;                          // +0x24
    }
    // FUN_06d97700
    ~CServerGFUpdateAmbientScriptPacket() override {
        if (Wire.Buffer != nullptr) {   // 06d97703..06d97711
            ::operator delete(Wire.Buffer);
        }
    }
    PayloadServerBlobReversed Wire;   // +0x20
};

// FLPACKET_SERVER_MISSIONSAVEA -- id 0x2005b, registered at 06d9bf21.
// Factory FUN_06d9f090: operator new(0x24) + ctor FUN_06d9f0d0. Vtable .rdata:06db536c =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerMissionSaveAPacket : public CDAPacket {
public:
    CServerMissionSaveAPacket() : CDAPacket(FLPACKET_SERVER_MISSIONSAVEA) {
    }
    PayloadServerDword Wire;   // +0x20
};

// FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER -- id 0x2001d, registered at 06d9bf37.
// Factory FUN_06d9e170: operator new(0x28) + ctor FUN_06d9e1b0. Vtable .rdata:06db3f64 =
// { 06d97a90, 06d97570, 06d978f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerGFUpdateMissionComputerPacket : public CDAPacket {
public:
    CServerGFUpdateMissionComputerPacket() : CDAPacket(FLPACKET_SERVER_GFUPDATEMISSIONCOMPUTER) {
        Wire.Size = 0;                          // +0x20
        Wire.Buffer = nullptr;                  // +0x24
    }
    // FUN_06d978c0
    ~CServerGFUpdateMissionComputerPacket() override {
        if (Wire.Buffer != nullptr) {   // 06d978c3..06d978d1
            ::operator delete(Wire.Buffer);
        }
    }
    PayloadServerBlob Wire;   // +0x20
};

// FLPACKET_SERVER_GFUPDATENEWSBROADCAST -- id 0x2001e, registered at 06d9bf4d.
// Factory FUN_06d9e1e0: operator new(0x28) + ctor FUN_06d9e220. Vtable .rdata:06db3f94 =
// { 06d97b70, 06d97570, 06d978f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerGFUpdateNewsBroadcastPacket : public CDAPacket {
public:
    CServerGFUpdateNewsBroadcastPacket() : CDAPacket(FLPACKET_SERVER_GFUPDATENEWSBROADCAST) {
        Wire.Size = 0;                          // +0x20
        Wire.Buffer = nullptr;                  // +0x24
    }
    // FUN_06d97ad0
    ~CServerGFUpdateNewsBroadcastPacket() override {
        if (Wire.Buffer != nullptr) {   // 06d97ad3..06d97ae1
            ::operator delete(Wire.Buffer);
        }
    }
    PayloadServerBlob Wire;   // +0x20
};

// FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE -- id 0x20020, registered at 06d9bf63.
// Factory FUN_06d9e2c0: operator new(0x28) + ctor FUN_06d9e300. Vtable .rdata:06db3f74 =
// { 06d97ab0, 06d97570, 06d978f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerGFMissionVendorAcceptancePacket : public CDAPacket {
public:
    CServerGFMissionVendorAcceptancePacket() : CDAPacket(FLPACKET_SERVER_GFMISSIONVENDORACCEPTANCE) {
        Wire.Size = 0;                          // +0x20
        Wire.Buffer = nullptr;                  // +0x24
    }
    // FUN_06d97a30
    ~CServerGFMissionVendorAcceptancePacket() override {
        if (Wire.Buffer != nullptr) {   // 06d97a33..06d97a41
            ::operator delete(Wire.Buffer);
        }
    }
    PayloadServerBlob Wire;   // +0x20
};

// FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY -- id 0x2005a, registered at 06d9bf79.
// Factory FUN_06d9e330: operator new(0x24) + ctor FUN_06d9e370. Vtable .rdata:06db523c =
// { 06d9af50, 06da82e0, 06da83c0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerGFMissionVendorWhyEmptyPacket : public CDAPacket {
public:
    CServerGFMissionVendorWhyEmptyPacket() : CDAPacket(FLPACKET_SERVER_GFMISSIONVENDORWHYEMPTY) {
    }
    PayloadServerByte Wire;   // +0x20
};

// FLPACKET_SERVER_GFUPDATECHAR -- id 0x20026, registered at 06d9bf8f.
// Factory FUN_06d9dbc0: operator new(0x28) + ctor FUN_06d9dc00. Vtable .rdata:06db3f04 =
// { 06d97520, 06d97570, 06d978f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerGFUpdateCharPacket : public CDAPacket {
public:
    CServerGFUpdateCharPacket() : CDAPacket(FLPACKET_SERVER_GFUPDATECHAR) {
        Wire.Size = 0;                          // +0x20
        Wire.Buffer = nullptr;                  // +0x24
    }
    // FUN_06d974c0
    ~CServerGFUpdateCharPacket() override {
        if (Wire.Buffer != nullptr) {   // 06d974c3..06d974d1
            ::operator delete(Wire.Buffer);
        }
    }
    PayloadServerBlob Wire;   // +0x20
};

// FLPACKET_SERVER_CREATELOOT -- id 0x20028, registered at 06d9bfa5.
// Factory FUN_06d9d100: operator new(0x34) + ctor FUN_06d9d140. Vtable .rdata:06db50ac =
// { 06d9d1d0, 06d928c0, 06d92d20, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerCreateLootPacket : public CDAPacket {
public:
    CServerCreateLootPacket() : CDAPacket(FLPACKET_SERVER_CREATELOOT) {
        Wire.OwnerID = 0;                       // +0x20
        Wire.Kind = 0;                          // +0x24
        RPCPacketBuildListSentinel(&Wire.Items, 0x50);   // operator new(0x50), head
    }
    // FUN_06d9d1f0
    ~CServerCreateLootPacket() override {
        // 06d9d1f5..06d9d238: the list at +0x28 (head +0x2c, size +0x30).
        RPCPacketDestroyEmbeddedList(&Wire.Items);
    }

    // The list at wire.items (retail accessor FUN_06d931b0); bodies in Containers.cpp.
    // The constructor's share, for a list not built yet: dummy node pointing at itself,
    // size 0.
    void InitLootList();
    // FUN_06d93160 -- one operator new(0x50) node at the tail, value copied by
    // FUN_06d93280, then ++size (packet+0x30).
    void PushBackLoot(const RPCLootWireRecord& record);
    PayloadServerCreateLoot Wire;   // +0x20
};

// FLPACKET_SERVER_SETREPUTATION -- id 0x20029, registered at 06d9bfbb.
// Factory FUN_06d9d250: operator new(0x68) + ctor FUN_06d9d290. Vtable .rdata:06db3d50 =
// { 06d91eb0, 06d91ed0, 06d92350, 06d92860 }.
class CServerSetReputationPacket : public CDAPacket {
public:
    CServerSetReputationPacket() : CDAPacket(FLPACKET_SERVER_SETREPUTATION) {
        Wire.NameASize = 0;                     // +0x20
        Wire.NameABuffer = nullptr;             // +0x24
        Wire.NameBSize = 0;                     // +0x28
        Wire.NameBBuffer = nullptr;             // +0x2c
        Wire.MaskNames = SET_REPUTATION_MASK_NAMES;                    // +0x38
        Wire.Attitude = 0.0f;                   // +0x30
        Wire.MaskAffiliation = SET_REPUTATION_MASK_AFFILIATION;              // +0x34
        Wire.MaskDisplayName = SET_REPUTATION_MASK_DISPLAY_NAME;              // +0x3c
        Wire.MaskRelationsByte = SET_REPUTATION_MASK_RELATIONS_BYTE;            // +0x40
        Wire.MaskRelationsWord = SET_REPUTATION_MASK_RELATIONS_WORD;           // +0x44
        RPCPacketBuildListSentinel(&Wire.Relations, 0x0c);   // operator new(0xc), m_Head
        Wire.Flags = 0;                         // +0x54
        Wire.VibeHandle = 0;                    // +0x58
        Wire.DisplayNameLength = 0;             // +0x60
        Wire.DisplayName = nullptr;             // +0x64
        Wire.Affiliation = NO_AFFILIATION;         // +0x5c
    }
    // FUN_06d91dd0
    ~CServerSetReputationPacket() override {
        // 06d91df6..06d91e1c: free every node's value first, testing each for null.
        RPCRelationNode* sentinel = Wire.Relations.Head;
        for (RPCRelationNode* node = sentinel->Next; node != sentinel; node = node->Next) {
            if (node->Value != nullptr) {
                ::operator delete(node->Value);
            }
        }
        if (Wire.DisplayName != nullptr) {   // 06d91e1e..06d91e26
            ::operator delete(Wire.DisplayName);
        }
        RPCPacketDestroyEmbeddedList(&Wire.Relations);   // FUN_06d901f0
        if (Wire.NameBBuffer != nullptr) {   // 06d91e69..06d91e73
            ::operator delete(Wire.NameBBuffer);
        }
        if (Wire.NameABuffer != nullptr) {   // 06d91e7b..06d91e83
            ::operator delete(Wire.NameABuffer);
        }
    }
    void Dump(std::ostream& out) const override;   // 06d92860
    PayloadServerSetReputation Wire;   // +0x20
};

// FLPACKET_SERVER_ADJUSTATTITUDE -- id 0x2002a, registered at 06d9bfd1.
// Factory FUN_06d9d360: operator new(0x28) + ctor FUN_06d9d3a0. Vtable .rdata:06db50bc =
// { 06d9af50, 06daa0c0, 06d95d40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerAdjustAttitudePacket : public CDAPacket {
public:
    CServerAdjustAttitudePacket() : CDAPacket(FLPACKET_SERVER_ADJUSTATTITUDE) {
    }
    PayloadServerAdjustAttitude Wire;   // +0x20
};
static_assert(sizeof(CServerAdjustAttitudePacket) == 0x28, "FLPACKET_SERVER_ADJUSTATTITUDE is operator new(0x28)");
static_assert(offsetof(CServerAdjustAttitudePacket, Wire) == 0x20, "SERVER_ADJUSTATTITUDE: payload at +0x20");

// FLPACKET_SERVER_SETGROUPFEELINGS -- id 0x2002b, registered at 06d9bfe7.
// Factory FUN_06d9c500: operator new(0x34) + ctor FUN_06d9c540. Vtable .rdata:06db3d30 =
// { 06d91830, 06d91890, 06d91a40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetGroupFeelingsPacket : public CDAPacket {
public:
    CServerSetGroupFeelingsPacket() : CDAPacket(FLPACKET_SERVER_SETGROUPFEELINGS) {
        Wire.Name = nullptr;                    // +0x20
        Wire.NameSize = 0;                      // +0x24
        RPCPacketBuildListSentinel(&Wire.Relations, 0x0c);   // operator new(0xc), m_Head
    }
    // FUN_06d917a0
    ~CServerSetGroupFeelingsPacket() override {
        // 06d917a4..06d917c9: free every node's value first, testing each for null.
        RPCRelationNode* sentinel = Wire.Relations.Head;
        for (RPCRelationNode* node = sentinel->Next; node != sentinel; node = node->Next) {
            if (node->Value != nullptr) {
                ::operator delete(node->Value);
            }
        }
        if (Wire.Name != nullptr) {   // 06d917cb..06d917d3
            ::operator delete(Wire.Name);
        }
        RPCPacketDestroyEmbeddedList(&Wire.Relations);
    }
    PayloadServerSetGroupFeelings Wire;   // +0x20
};

// FLPACKET_SERVER_CREATEMINE -- id 0x2002c, registered at 06d9bffd.
// Factory FUN_06d9cdc0: operator new(0x68) + ctor FUN_06d9ce00. Vtable .rdata:06db506c =
// { 06d9af50, 06da95d0, 06da98d0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerCreateMinePacket : public CDAPacket {
public:
    CServerCreateMinePacket() : CDAPacket(FLPACKET_SERVER_CREATEMINE) {
        Wire.ObjID = 0;                         // +0x20
        Wire.ArchetypeNickname = 0;             // +0x24
        Wire.OwnerID = 0;                       // +0x28
        Wire.SubObjID = 0;                      // +0x2c
        Wire.OrientWBits = 0x3f800000;         // +0x30; 1.0f
        Wire.OrientXBits = 0;                   // +0x34
        Wire.OrientYBits = 0;                   // +0x38
        Wire.OrientZBits = 0;                   // +0x3c
        Wire.PosXBits = 0;                      // +0x40
        Wire.PosYBits = 0;                      // +0x44
        Wire.PosZBits = 0;                      // +0x48
        Wire.VelXBits = 0;                      // +0x4c
        Wire.VelYBits = 0;                      // +0x50
        Wire.VelZBits = 0;                      // +0x54
        Wire.AngVelXBits = 0;                   // +0x58
        Wire.AngVelYBits = 0;                   // +0x5c
        Wire.AngVelZBits = 0;                   // +0x60
        Wire.OwnerPlayer = 0;                   // +0x64
    }
    PayloadServerCreateMine Wire;   // +0x20
};

// FLPACKET_SERVER_CREATECOUNTER -- id 0x2002d, registered at 06d9c013.
// Factory FUN_06d9ce60: operator new(0x68) + ctor FUN_06d9cea0. Vtable .rdata:06db507c =
// { 06d9af50, 06da9b50, 06da9e40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerCreateCounterPacket : public CDAPacket {
public:
    CServerCreateCounterPacket() : CDAPacket(FLPACKET_SERVER_CREATECOUNTER) {
        Wire.ArchetypeNickname = 0;             // +0x20
        Wire.ObjID = 0;                         // +0x24
        Wire.OwnerPlayer = 0;                   // +0x28
        Wire.OwnerID = 0;                       // +0x2c
        Wire.SubObjID = SUBOBJ_ID_NONE;         // +0x30; COMMON.DLL SUBOBJ_ID_NONE
        Wire.OrientWBits = 0x3f800000;         // +0x34; 1.0f
        Wire.OrientXBits = 0;                   // +0x38
        Wire.OrientYBits = 0;                   // +0x3c
        Wire.OrientZBits = 0;                   // +0x40
        Wire.PosXBits = 0;                      // +0x44
        Wire.PosYBits = 0;                      // +0x48
        Wire.PosZBits = 0;                      // +0x4c
        Wire.VelXBits = 0;                      // +0x50
        Wire.VelYBits = 0;                      // +0x54
        Wire.VelZBits = 0;                      // +0x58
        Wire.AngVelXBits = 0;                   // +0x5c
        Wire.AngVelYBits = 0;                   // +0x60
        Wire.AngVelZBits = 0;                   // +0x64
    }
    PayloadServerCreateCounter Wire;   // +0x20
};

// FLPACKET_SERVER_EXPLODEASTEROIDMINE -- id 0x20031, registered at 06d9c029.
// Factory FUN_06d9cf10: operator new(0x30) + ctor FUN_06d9cf50. Vtable .rdata:06db508c =
// { 06d9af50, 06db14f0, 06dad820, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerExplodeAsteroidMinePacket : public CDAPacket {
public:
    CServerExplodeAsteroidMinePacket() : CDAPacket(FLPACKET_SERVER_EXPLODEASTEROIDMINE) {
        Wire.MineID = 0;                        // +0x20
        Wire.OffsetXBits = 0;                   // +0x24
        Wire.OffsetYBits = 0;                   // +0x28
        Wire.OffsetZBits = 0;                   // +0x2c
    }
    PayloadServerExplodeAsteroidMine Wire;   // +0x20
};

// FLPACKET_SERVER_LOADHINT -- id 0x2004d, registered at 06d9c03f.
// Factory FUN_06d9cf80: operator new(0x2c) + ctor FUN_06d9cfc0. Vtable .rdata:06db3cd0 =
// { 06d912c0, 06d90a50, 06d90ba0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerLoadHintPacket : public CDAPacket {
public:
    CServerLoadHintPacket() : CDAPacket(FLPACKET_SERVER_LOADHINT) {
        Wire.Buffer = nullptr;                  // +0x20
        Wire.Size = 0;                          // +0x24
        Wire.Kind = 0;                          // +0x28
    }
    // FUN_06d909d0
    ~CServerLoadHintPacket() override {
        if (Wire.Buffer != nullptr) {   // 06d909d3..06d909e9
            ::operator delete(Wire.Buffer);
            Wire.Buffer = nullptr;
        }
    }
    PayloadServerLoadHint Wire;   // +0x20
};

// FLPACKET_SERVER_SETDIRECTIVE -- id 0x2004e, registered at 06d9c055.
// Factory FUN_06d9cff0: operator new(0xb4) + ctor FUN_06d9d030. Vtable .rdata:06db509c =
// { 06d9af50, 06d90d10, 06d90f70, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetDirectivePacket : public CDAPacket {
public:
    CServerSetDirectivePacket() : CDAPacket(FLPACKET_SERVER_SETDIRECTIVE) {
        Wire.Field_0x04 = 0;                    // +0x24
        Wire.DockApproachCleared = 0;          // +0x28
        Wire.DelaySeconds = 0.0f;               // +0x2c
        Wire.DockObjectID = 0;                  // +0x30
        Wire.DockSecondaryObjectID = 0;         // +0x34
        Wire.DockPortIndex = -1;                // +0x38
        Wire.ProxTargetID = 0;                  // +0x3c
        Wire.ProxNearDist = 0.0f;               // +0x40
        Wire.ProxFarDist = 0.0f;                // +0x44
        Wire.FollowTargetID = 0;                // +0x48
        Wire.FollowDistance = 0.0f;             // +0x4c
        Wire.FollowOffset = {0.0f, 0.0f, 0.0f}; // +0x50
        Wire.FollowEngageRange = 0.0f;          // +0x5c
        Wire.GotoMode = GOTO_KIND_NONE;         // +0x60
        Wire.GotoDestination = {0.0f, 0.0f, 0.0f}; // +0x64
        Wire.GotoTargetID = 0;                  // +0x70
        Wire.SplineP1.XBits = 0;           // +0x74
        Wire.SplineP1.YBits = 0;           // +0x78
        Wire.SplineP1.ZBits = 0;           // +0x7c
        Wire.SplineP2.XBits = 0;           // +0x80
        Wire.SplineP2.YBits = 0;           // +0x84
        Wire.SplineP2.ZBits = 0;           // +0x88
        Wire.SplineP0.XBits = 0;           // +0x8c
        Wire.SplineP0.YBits = 0;           // +0x90
        Wire.SplineP0.ZBits = 0;           // +0x94
        Wire.SplineP3.XBits = 0;           // +0x98
        Wire.SplineP3.YBits = 0;           // +0x9c
        Wire.SplineP3.ZBits = 0;           // +0xa0
        Wire.GotoRange = 0.0f;                  // +0xa4
        Wire.GotoSpeed = 0.0f;                  // +0xa8
        Wire.GotoFlyThrough = 0;               // +0xac
        Wire.Field_0x8d = 0;                    // +0xad
        Wire.GotoCruise = 0;                   // +0xae
        Wire.GotoNoCruise = 0;                 // +0xaf
        Wire.GotoDisableAvoidance = 0;         // +0xb0
    }
    PayloadServerSetDirective Wire;   // +0x20
};

// FLPACKET_SERVER_CREATEGUIDED -- id 0x20037, registered at 06d9c06b.
// Factory FUN_06d9c960: operator new(0x58) + ctor FUN_06d9c9a0. Vtable .rdata:06db500c =
// { 06d9af50, 06da84e0, 06da8810, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerCreateGuidedPacket : public CDAPacket {
public:
    CServerCreateGuidedPacket() : CDAPacket(FLPACKET_SERVER_CREATEGUIDED) {
        Wire.PosXBits = 0;                      // +0x3c
        Wire.PosYBits = 0;                      // +0x40
        Wire.PosZBits = 0;                      // +0x44
        Wire.OrientWBits = 0x3f800000;         // +0x48; 1.0f
        Wire.OrientXBits = 0;                   // +0x4c
        Wire.OrientYBits = 0;                   // +0x50
        Wire.OrientZBits = 0;                   // +0x54
    }
    PayloadServerCreateGuided Wire;   // +0x20
};

// FLPACKET_SERVER_ITEMTRACTORED -- id 0x20038, registered at 06d9c081.
// Factory FUN_06d9c9e0: operator new(0x2c) + ctor FUN_06d9ca20. Vtable .rdata:06db501c =
// { 06d9af50, 06da8b50, 06da8cd0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerItemTractoredPacket : public CDAPacket {
public:
    CServerItemTractoredPacket() : CDAPacket(FLPACKET_SERVER_ITEMTRACTORED) {
        Wire.LootID = 0;                        // +0x20
        Wire.ShipID = 0;                        // +0x24
        Wire.TractorEquipID = 0;                // +0x28
        Wire.UnitsTaken = 0;                    // +0x2a
    }
    PayloadServerItemTractored Wire;   // +0x20
};

// FLPACKET_SERVER_SETREMOVEITEM -- id 0x2002f, registered at 06d9c097.
// Factory FUN_06d9c470: operator new(0x2c) + ctor FUN_06d9c4b0. Vtable .rdata:06db4fac =
// { 06d9c4e0, 06db0160, 06da6e40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetRemoveItemPacket : public CDAPacket {
public:
    CServerSetRemoveItemPacket() : CDAPacket(FLPACKET_SERVER_SETREMOVEITEM) {
        Wire.ItemID = 0;                        // +0x20
        Wire.Count = 0xffffffff;               // +0x24
        Wire.RemoveResult = 0xffffffff;        // +0x28
    }
    // FUN_06da7fa0
    ~CServerSetRemoveItemPacket() override {
        // Own vptr store, then straight into CDAPacket's dtor: nothing to free.
    }
    PayloadServerSetRemoveItem Wire;   // +0x20
};

// FLPACKET_SERVER_SETADDITEM -- id 0x2002e, registered at 06d9c0ad.
// Factory FUN_06d9c400: operator new(0x40) + ctor FUN_06d9c440. Vtable .rdata:06db3ee4 =
// { 06d96f70, 06d96f90, 06d97210, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetAddItemPacket : public CDAPacket {
public:
    CServerSetAddItemPacket() : CDAPacket(FLPACKET_SERVER_SETADDITEM) {
        Wire.HardpointSize = 0;                 // +0x28
        Wire.Mission = 0;                      // +0x39
        Wire.Hardpoint = nullptr;               // +0x3c
    }
    // FUN_06d96f40
    ~CServerSetAddItemPacket() override {
        if (Wire.Hardpoint != nullptr) {   // 06d96f43..06d96f51
            ::operator delete(Wire.Hardpoint);
        }
    }
    PayloadServerSetAddItem Wire;   // +0x20
};

// FLPACKET_SERVER_SETCASH -- id 0x20030, registered at 06d9c0c3.
// Factory FUN_06d9c390: operator new(0x24) + ctor FUN_06d9c3d0. Vtable .rdata:06db4f9c =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetCashPacket : public CDAPacket {
public:
    CServerSetCashPacket() : CDAPacket(FLPACKET_SERVER_SETCASH) {
    }
    PayloadServerDword Wire;   // +0x20
};

// FLPACKET_SERVER_REQUESTSPACESCRIPT -- id 0x20032, registered at 06d9c0d9.
// Factory FUN_06d9dad0: operator new(0x3c) + ctor FUN_06d9db10. Vtable .rdata:06db3ff8 =
// { 06d986c0, 06d986e0, 06d98850, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerRequestSpaceScriptPacket : public CDAPacket {
public:
    CServerRequestSpaceScriptPacket() : CDAPacket(FLPACKET_SERVER_REQUESTSPACESCRIPT) {
        Wire.ObjectID = 0;                      // +0x20
        Wire.PosXBits = 0;                      // +0x28
        Wire.PosYBits = 0;                      // +0x2c
        Wire.PosZBits = 0;                      // +0x30
        Wire.CameraModeWire = 1;               // +0x34
        Wire.Name = nullptr;                    // +0x38
    }
    // FUN_06d98690
    ~CServerRequestSpaceScriptPacket() override {
        if (Wire.Name != nullptr) {   // 06d98693..06d986a1
            ::operator delete(Wire.Name);
        }
    }
    PayloadServerRequestSpaceScript Wire;   // +0x20
};

// FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE -- id 0x20033, registered at 06d9c0ef.
// Factory FUN_06d9d5f0: operator new(0x2c) + ctor FUN_06d9d630. Vtable .rdata:06db50fc =
// { 06d9af50, 06daaf90, 06dacea0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetMissionObjectiveStatePacket : public CDAPacket {
public:
    CServerSetMissionObjectiveStatePacket() : CDAPacket(FLPACKET_SERVER_SETMISSIONOBJECTIVESTATE) {
    }
    PayloadServerSetMissionObjectiveState Wire;   // +0x20
};

// FLPACKET_SERVER_CFGINTERFACENOTIFICATION -- id 0x20047, registered at 06d9c105.
// Factory FUN_06d9d6d0: operator new(0x2c) + ctor FUN_06d9d710. Vtable .rdata:06db511c =
// { 06d9af50, 06dab200, 06dab350, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerCfgInterfaceNotificationPacket : public CDAPacket {
public:
    CServerCfgInterfaceNotificationPacket() : CDAPacket(FLPACKET_SERVER_CFGINTERFACENOTIFICATION) {
    }
    PayloadServerCfgInterfaceNotification Wire;   // +0x20
};

// FLPACKET_SERVER_MARKOBJ -- id 0x20046, registered at 06d9c11b.
// Factory FUN_06d9d660: operator new(0x28) + ctor FUN_06d9d6a0. Vtable .rdata:06db510c =
// { 06d9af50, 06dab0e0, 06daf230, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerMarkObjPacket : public CDAPacket {
public:
    CServerMarkObjPacket() : CDAPacket(FLPACKET_SERVER_MARKOBJ) {
    }
    PayloadServerMarkObj Wire;   // +0x20
};

// FLPACKET_SERVER_SETMISSIONOBJECTIVES -- id 0x20035, registered at 06d9c131.
// Factory FUN_06d9da00: operator new(0x48) + ctor FUN_06d9da40. Vtable .rdata:06db3c90 =
// { 06d8fbf0, 06d8fc90, 06d8ffd0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetMissionObjectivesPacket : public CDAPacket {
public:
    CServerSetMissionObjectivesPacket() : CDAPacket(FLPACKET_SERVER_SETMISSIONOBJECTIVES) {
        Wire.TextASize = 0;                     // +0x28
        Wire.TextABuffer = nullptr;             // +0x2c
        Wire.TextBSize = 0;                     // +0x30
        Wire.TextBBuffer = nullptr;             // +0x34
        Wire.Count = 0;                         // +0x38
        RPCPacketBuildListSentinel(&Wire.Objectives, 0x0c);   // operator new(0xc), m_Head
    }
    // FUN_06d8fb00
    ~CServerSetMissionObjectivesPacket() override {
        // 06d8fb28..06d8fb65: every record, then its text block before the record itself.
        RPCMissionObjectiveNode* sentinel = Wire.Objectives.Head;
        for (RPCMissionObjectiveNode* node = sentinel->Next; node != sentinel; node = node->Next) {
            RPCMissionObjectiveRecord* record = node->Value;
            if (record != nullptr) {                                   // 06d8fb43
                if (record->TextBuffer != nullptr) {                   // record+0x08
                    ::operator delete(record->TextBuffer);
                }
                ::operator delete(record);
            }
        }
        RPCPacketDestroyEmbeddedList(&Wire.Objectives);   // FUN_06d901f0
        if (Wire.TextBBuffer != nullptr) {   // 06d8fb9a..06d8fba6
            ::operator delete(Wire.TextBBuffer);
        }
        if (Wire.TextABuffer != nullptr) {   // 06d8fbae..06d8fbb6
            ::operator delete(Wire.TextABuffer);
        }
    }
    PayloadServerSetMissionObjectives Wire;   // +0x20
};

// FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE -- id 0x20034, registered at 06d9c147.
// Factory FUN_06d9d740: operator new(0x30) + ctor FUN_06d9d780. Vtable .rdata:06db512c =
// { 06d9d7b0, 06dab4b0, 06dab630, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerReplaceMissionObjectivePacket : public CDAPacket {
public:
    CServerReplaceMissionObjectivePacket() : CDAPacket(FLPACKET_SERVER_REPLACEMISSIONOBJECTIVE) {
        Wire.TextSize = 0;                      // +0x28
        Wire.TextBuffer = nullptr;              // +0x2c
    }
    // FUN_06d9d7d0
    ~CServerReplaceMissionObjectivePacket() override {
        if (Wire.TextBuffer != nullptr) {   // 06d9d7d3..06d9d7db
            ::operator delete(Wire.TextBuffer);
        }
    }
    PayloadServerReplaceMissionObjective Wire;   // +0x20
};

// FLPACKET_SERVER_SET_STORY_CUE -- id 0x20043, registered at 06d9c15d.
// Factory FUN_06d9d7f0: operator new(0x24) + ctor FUN_06d9d830. Vtable .rdata:06db513c =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetStoryCuePacket : public CDAPacket {
public:
    CServerSetStoryCuePacket() : CDAPacket(FLPACKET_SERVER_SET_STORY_CUE) {
    }
    PayloadServerDword Wire;   // +0x20
};

// FLPACKET_SERVER_SET_CAMERA -- id 0x2004b, registered at 06d9c173.
// Factory FUN_06d9d860: operator new(0x44) + ctor FUN_06d9d8a0. Vtable .rdata:06db514c =
// { 06d9af50, 06dab780, 06dab960, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetCameraPacket : public CDAPacket {
public:
    CServerSetCameraPacket() : CDAPacket(FLPACKET_SERVER_SET_CAMERA) {
        Wire.Position = {0.0f, 0.0f, 0.0f};     // +0x20
        Wire.Orient.w = 1.0f;                   // +0x2c
        Wire.Orient.x = 0.0f;                   // +0x30
        Wire.Orient.y = 0.0f;                   // +0x34
        Wire.Orient.z = 0.0f;                   // +0x38
    }
    PayloadServerSetCamera Wire;   // +0x20
};

// FLPACKET_SERVER_REVERT_CAMERA -- id 0x2004c, registered at 06d9c189.
// Factory FUN_06d9d8e0: operator new(0x20) + ctor FUN_06d9d920. Vtable .rdata:06db515c =
// { 06d9af50, 06dae0d0, 06dabad0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerRevertCameraPacket : public CDAPacket {
public:
    CServerRevertCameraPacket() : CDAPacket(FLPACKET_SERVER_REVERT_CAMERA) {
    }
};

// FLPACKET_SERVER_SET_MISSION_MESSAGE -- id 0x20045, registered at 06d9c19f.
// Factory FUN_06d9d950: operator new(0x2c) + ctor FUN_06d9d990. Vtable .rdata:06db516c =
// { 06d9d9c0, 06dabbb0, 06dabd00, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetMissionMessagePacket : public CDAPacket {
public:
    CServerSetMissionMessagePacket() : CDAPacket(FLPACKET_SERVER_SET_MISSION_MESSAGE) {
        Wire.TextSize = 0;                      // +0x20
        Wire.TextBuffer = nullptr;              // +0x24
    }
    // FUN_06d9d9e0
    ~CServerSetMissionMessagePacket() override {
        if (Wire.TextBuffer != nullptr) {   // 06d9d9e3..06d9d9eb
            ::operator delete(Wire.TextBuffer);
        }
    }
    PayloadServerSetMissionMessage Wire;   // +0x20
};

// FLPACKET_SERVER_REPAIROBJECT -- id 0x2003c, registered at 06d9c1b5.
// Factory FUN_06d9e3a0: operator new(0x2c) + ctor FUN_06d9e3e0. Vtable .rdata:06db524c =
// { 06d9af50, 06db0160, 06da6e40, 06dac2b0 }.
class CServerRepairObjectPacket : public CDAPacket {
public:
    CServerRepairObjectPacket() : CDAPacket(FLPACKET_SERVER_REPAIROBJECT) {
        Wire.ObjectID = 0;                      // +0x20
        Wire.EquipID = 0;                       // +0x24
        Wire.Points = 0;                        // +0x28
    }
    void Dump(std::ostream& out) const override;   // 06dac2b0
    PayloadServerRepairObject Wire;   // +0x20
};

// FLPACKET_SERVER_SETNUMKILLS -- id 0x2003e, registered at 06d9c1cb.
// Factory FUN_06d9e410: operator new(0x24) + ctor FUN_06d9e450. Vtable .rdata:06db525c =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetNumKillsPacket : public CDAPacket {
public:
    CServerSetNumKillsPacket() : CDAPacket(FLPACKET_SERVER_SETNUMKILLS) {
    }
    PayloadServerDword Wire;   // +0x20
};

// FLPACKET_SERVER_SETMISSIONSUCCESSES -- id 0x2003f, registered at 06d9c1e1.
// Factory FUN_06d9e480: operator new(0x24) + ctor FUN_06d9e4c0. Vtable .rdata:06db526c =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetMissionSuccessesPacket : public CDAPacket {
public:
    CServerSetMissionSuccessesPacket() : CDAPacket(FLPACKET_SERVER_SETMISSIONSUCCESSES) {
    }
    PayloadServerDword Wire;   // +0x20
};

// FLPACKET_SERVER_SETMISSIONFAILURES -- id 0x20040, registered at 06d9c1f7.
// Factory FUN_06d9e4f0: operator new(0x24) + ctor FUN_06d9e530. Vtable .rdata:06db527c =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetMissionFailuresPacket : public CDAPacket {
public:
    CServerSetMissionFailuresPacket() : CDAPacket(FLPACKET_SERVER_SETMISSIONFAILURES) {
    }
    PayloadServerDword Wire;   // +0x20
};

// FLPACKET_SERVER_BURNFUSE -- id 0x20041, registered at 06d9c20d.
// Factory FUN_06d9e560: operator new(0x3c) + ctor FUN_06d9e5a0. Vtable .rdata:06db528c =
// { 06d9af50, 06dac3c0, 06dac5c0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerBurnFusePacket : public CDAPacket {
public:
    CServerBurnFusePacket() : CDAPacket(FLPACKET_SERVER_BURNFUSE) {
        Wire.SourceID = 0;                      // +0x20
        Wire.ObjectID = 0;                      // +0x24
        Wire.FuseID = 0;                        // +0x28
        Wire.SubObjID = SUBOBJ_ID_NONE;         // +0x2c; COMMON.DLL SUBOBJ_ID_NONE
        Wire.AtTBits = 0;                       // +0x30
        Wire.LifetimeBits = 0xbf800000;        // +0x34; -1.0f
        Wire.Lit = 0;                          // +0x38
    }
    PayloadServerBurnFuse Wire;   // +0x20
};

// FLPACKET_SERVER_CREATESOLAR -- id 0x20042, registered at 06d9c223.
// Factory FUN_06d9e5f0: operator new(0xb8) + ctor FUN_06d9e630. Vtable .rdata:06db529c =
// { 06d9e720, 06dac7c0, 06daca80, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerCreateSolarPacket : public CRPCCreateObjectPacket {
public:
    // FUN_06d9e630. wire.Header is built first, by RPCCreateObjectWire's constructors
    // (the head, with FUN_06d9cda0 inlined, then COMMON.DLL's list ctor at +0x74 and
    // DamageList ctor at +0x80); the body is the tail. +0x9e/+0x9f and affiliation /
    // attitude (+0xb0 / +0xb4) are not stored by retail's constructor and are not stored here.
    // The offsets are retail's (header 0x7c); in the port every tail field sits 4 bytes later,
    // as in CREATESHIP.
    CServerCreateSolarPacket() : CRPCCreateObjectPacket(FLPACKET_SERVER_CREATESOLAR) {
        Wire.NameASize = 0;               // +0xa0
        Wire.NameABuffer = nullptr;       // +0xa4
        Wire.NameBSize = 0;               // +0xa8
        Wire.NameBBuffer = nullptr;       // +0xac
        Wire.Destructible = 0;           // byte +0x9c
        Wire.MarkedBy = 0;               // byte +0x9d
    }
    // FUN_06d9e740
    ~CServerCreateSolarPacket() override {
        if (Wire.NameBBuffer != nullptr) {                     // 06d9e75c..06d9e76f (+0xac)
            ::operator delete(Wire.NameBBuffer);
        }
        if (Wire.NameABuffer != nullptr) {                     // 06d9e777..06d9e782 (+0xa4)
            ::operator delete(Wire.NameABuffer);
        }
        // 06d9e78a stores the abstract base vptr 06db3fb4; wire.Header's destructor and
        // ~CDAPacket follow.
    }
    PayloadServerCreateSolar Wire;   // +0x20; retail's class is operator new(0xb8)
};

// FLPACKET_SERVER_SETCOLLISIONGROUPS -- id 0x20048, registered at 06d9c239.
// Factory FUN_06d9e870: operator new(0x2c) + ctor FUN_06d9e8b0. Vtable .rdata:06db52ac =
// { 06da1130, 06dacca0, 06dacd70, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetCollisionGroupsPacket : public CRPCCollisionGroupPacket {
public:
    CServerSetCollisionGroupsPacket() : CRPCCollisionGroupPacket(FLPACKET_SERVER_SETCOLLISIONGROUPS) {
        RPCPacketBuildListSentinel(&Wire, 0x10);   // operator new(0x10), m_Head
    }
};

// FLPACKET_SERVER_SETHULLSTATUS -- id 0x20049, registered at 06d9c24f.
// Factory FUN_06d9e990: operator new(0x24) + ctor FUN_06d9e9d0. Vtable .rdata:06db52bc =
// { 06d9af50, 06db1cd0, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetHullStatusPacket : public CDAPacket {
public:
    CServerSetHullStatusPacket() : CDAPacket(FLPACKET_SERVER_SETHULLSTATUS) {
        Wire.HullStatus = 0.0f;                 // +0x20
    }
    PayloadServerSetHullStatus Wire;   // +0x20
};

// FLPACKET_SERVER_SETGUIDEDTARGET -- id 0x2004a, registered at 06d9c265.
// Factory FUN_06d9ea00: operator new(0x2c) + ctor FUN_06d9ea40. Vtable .rdata:06db52cc =
// { 06d9af50, 06daaf90, 06dacea0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetGuidedTargetPacket : public CDAPacket {
public:
    CServerSetGuidedTargetPacket() : CDAPacket(FLPACKET_SERVER_SETGUIDEDTARGET) {
        Wire.GuidedID = 0;                      // +0x20
        Wire.TargetID = 0;                      // +0x24
        Wire.TargetSubObjID = 0;                // +0x28
    }
    PayloadServerSetGuidedTarget Wire;   // +0x20
};

// FLPACKET_SERVER_SENDCOMM -- id 0x2004f, registered at 06d9c27b.
// Factory FUN_06d9ea70: operator new(0x78) + ctor FUN_06d9eab0. Vtable .rdata:06db52dc =
// { 06d9eaf0, 06dad000, 06dad320, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSendCommPacket : public CDAPacket {
public:
    CServerSendCommPacket() : CDAPacket(FLPACKET_SERVER_SENDCOMM) {
        Wire.CommCostume.Head = 0;                     // +0x2c
        Wire.CommCostume.Body = 0;                     // +0x30
        Wire.CommCostume.LeftHand = 0;                 // +0x34
        Wire.CommCostume.RightHand = 0;                // +0x38
        Wire.CommCostume.Count = 0;                    // +0x5c
        Wire.TextIDs = nullptr;                  // +0x64
        Wire.ReceiverIsOwnShip = 1;           // +0x74
    }
    // FUN_06d9eb10
    ~CServerSendCommPacket() override {
        if (Wire.TextIDs != nullptr) {   // 06d9eb13..06d9eb21
            ::operator delete(Wire.TextIDs);
        }
        Wire.TextIDs = nullptr;           // unconditional
    }
    PayloadServerSendComm Wire;   // +0x20
};

// FLPACKET_SERVER_USE_ITEM -- id 0x20051, registered at 06d9c291.
// Factory FUN_06d9eb40: operator new(0x28) + ctor FUN_06d9eb80. Vtable .rdata:06db52ec =
// { 06d9af50, 06db19b0, 06dad690, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerUseItemPacket : public CDAPacket {
public:
    CServerUseItemPacket() : CDAPacket(FLPACKET_SERVER_USE_ITEM) {
        Wire.ObjectID = 0;                      // +0x20
        Wire.EquipID = 0;                       // +0x24
        Wire.Count = 0;                         // +0x26
    }
    PayloadServerUseItem Wire;   // +0x20
};

// FLPACKET_SERVER_SCANNOTIFY -- id 0x20039, registered at 06d9c2a7.
// Factory FUN_06d9ebb0: operator new(0x28) + ctor FUN_06d9ebf0. Vtable .rdata:06db52fc =
// { 06d9af50, 06da9110, 06d95d40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerScanNotifyPacket : public CDAPacket {
public:
    CServerScanNotifyPacket() : CDAPacket(FLPACKET_SERVER_SCANNOTIFY) {
    }
    PayloadServerDwordPair Wire;   // +0x20
};

// FLPACKET_SERVER_PLAYERLIST -- id 0x20052, registered at 06d9c2bd.
// Factory FUN_06d9ec20: operator new(0x30) + ctor FUN_06d9ec60. Vtable .rdata:06db4038 =
// { 06d99930, 06d99990, 06d99b60, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerPlayerListPacket : public CDAPacket {
public:
    CServerPlayerListPacket() : CDAPacket(FLPACKET_SERVER_PLAYERLIST) {
        Wire.Kind = PLAYER_LIST_KIND_NONE;            // +0x20
        Wire.Name = nullptr;                    // +0x24
        Wire.PlayerID = 0;                      // +0x28
        Wire.AlreadyPresent = 0;               // +0x2c
    }
    // FUN_06d99900
    ~CServerPlayerListPacket() override {
        // Retail zeroes wire.playerID (06d9990e) and, after the free, wire.name (06d99921).
        Wire.PlayerID = 0;
        if (Wire.Name != nullptr) {   // 06d99903..06d99915
            ::free(Wire.Name);          // MSVCRT free, not delete
            Wire.Name = nullptr;
        }
    }
    PayloadServerPlayerList Wire;   // +0x20
};

// FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE -- id 0x2003d, registered at 06d9c2d3.
// Factory FUN_06d9eca0: operator new(0x2c) + ctor FUN_06d9ece0. Vtable .rdata:06db3c70 =
// { 06d8f820, 06d8f840, 06d8f970, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerRemoteObjectCargoUpdatePacket : public CRPCEquipListPacket {
public:
    CServerRemoteObjectCargoUpdatePacket() : CRPCEquipListPacket(FLPACKET_SERVER_REMOTEOBJECTCARGOUPDATE) {
        EquipHandle = nullptr;                  // +0x20
        Flag = 0;                               // +0x24
        ObjectID = 0;                           // +0x28
    }
    // FUN_06d8f810
    ~CServerRemoteObjectCargoUpdatePacket() override {
        // Own vptr store, then JMP FUN_06da21d0 -- ~CRPCEquipListPacket.
    }
    // The rest of PayloadServerRemoteObjectCargoUpdate; its +0x00 is equipHandle.
    unsigned char Flag;          // +0x24  always 1 from Server.dll, never read by the receiver
    unsigned int ObjectID;       // +0x28  the ship whose cargo is synced
};

// FLPACKET_SERVER_MISCOBJUPDATE -- id 0x20054, registered at 06d9c2e9.
// Factory FUN_06d9ed80: operator new(0x6c) + ctor FUN_06d9edc0. Vtable .rdata:06db4018 =
// { 06d98aa0, 06d98d30, 06d990d0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerMiscObjUpdatePacket : public CDAPacket {
public:
    CServerMiscObjUpdatePacket() : CDAPacket(FLPACKET_SERVER_MISCOBJUPDATE) {
        Wire.ObjectID = 0;
        Wire.GroupID = 0;
        Wire.Flags = 0;
        Wire.PlayerID = 0;
        Wire.MissionID = 0;
        Wire.MissionSetBy = 0;
        Wire.Field_0x30 = 0;
        Wire.Affiliation = NO_AFFILIATION;
        Wire.Rank = 0;
        Wire.SystemID = 0;
        Wire.IDCount = 0;
    }
    // FUN_06d98a30
    ~CServerMiscObjUpdatePacket() override {
        // Retail frees the vector at +0x5c first, then the string at +0x44. Both are real
        // std members here, destroyed in reverse declaration order: m_IDs, then m_Text -- the
        // same order.
    }
    PayloadServerMiscObjUpdate Wire;   // +0x20
};

// FLPACKET_SERVER_FORMATION_UPDATE -- id 0x20053, registered at 06d9c2ff.
// Factory FUN_06d9ed10: operator new(0x30) + ctor FUN_06d9ed50. Vtable .rdata:06db530c =
// { 06d9af50, 06db14f0, 06dad820, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerFormationUpdatePacket : public CDAPacket {
public:
    CServerFormationUpdatePacket() : CDAPacket(FLPACKET_SERVER_FORMATION_UPDATE) {
        Wire.LeaderID = 0;                      // +0x20
        Wire.Offset = {0.0f, 0.0f, 0.0f};       // +0x24
    }
    PayloadServerFormationUpdate Wire;   // +0x20
};

// FLPACKET_SERVER_OBJECTCARGOUPDATE -- id 0x20055, registered at 06d9c315.
// Factory FUN_06d9ee30: operator new(0x34) + ctor FUN_06d9ee70. Vtable .rdata:06db531c =
// { 06d9eeb0, 06dad9b0, 06dadb80, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerObjectCargoUpdatePacket : public CDAPacket {
public:
    CServerObjectCargoUpdatePacket() : CDAPacket(FLPACKET_SERVER_OBJECTCARGOUPDATE) {
        Wire.ObjectID = 0;                      // +0x20
        Wire.ArchID = 0;                        // +0x24
        Wire.EquipID = 0;                       // +0x28
        Wire.Count = 1;                        // +0x2a
        Wire.Status = 1.0f;                     // +0x2c
        Wire.Mission = 0;                      // +0x30
    }
    // FUN_06dad9a0
    ~CServerObjectCargoUpdatePacket() override {
        // Own vptr store, then straight into CDAPacket's dtor: nothing to free.
    }
    PayloadServerObjectCargoUpdate Wire;   // +0x20
};

// FLPACKET_SERVER_SENDNNMESSAGE -- id 0x20056, registered at 06d9c32b.
// Factory FUN_06d9eed0: operator new(0x24) + ctor FUN_06d9ef10. Vtable .rdata:06db532c =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSendNNMessagePacket : public CDAPacket {
public:
    CServerSendNNMessagePacket() : CDAPacket(FLPACKET_SERVER_SENDNNMESSAGE) {
        Wire.Field_0x00 = 0;                    // +0x20
    }
    PayloadServerDword Wire;   // +0x20
};

// FLPACKET_SERVER_SET_MUSIC -- id 0x20057, registered at 06d9c341.
// Factory FUN_06d9ef40: operator new(0x38) + ctor FUN_06d9ef80. Vtable .rdata:06db533c =
// { 06d9af50, 06dadd60, 06dadf30, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerSetMusicPacket : public CDAPacket {
public:
    CServerSetMusicPacket() : CDAPacket(FLPACKET_SERVER_SET_MUSIC) {
    }
    PayloadServerSetMusic Wire;   // +0x20
};

// FLPACKET_SERVER_CANCEL_MUSIC -- id 0x20058, registered at 06d9c357.
// Factory FUN_06d9efb0: operator new(0x20) + ctor FUN_06d9eff0. Vtable .rdata:06db534c =
// { 06d9af50, 06dae0d0, 06dabad0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerCancelMusicPacket : public CDAPacket {
public:
    CServerCancelMusicPacket() : CDAPacket(FLPACKET_SERVER_CANCEL_MUSIC) {
    }
};

// FLPACKET_SERVER_PLAY_SOUND_EFFECT -- id 0x20059, registered at 06d9c36d.
// Factory FUN_06d9f020: operator new(0x24) + ctor FUN_06d9f060. Vtable .rdata:06db535c =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CServerPlaySoundEffectPacket : public CDAPacket {
public:
    CServerPlaySoundEffectPacket() : CDAPacket(FLPACKET_SERVER_PLAY_SOUND_EFFECT) {
    }
    PayloadServerDword Wire;   // +0x20
};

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
    PayloadClientDword Wire;   // +0x20
};

// FLPACKET_CLIENT_REQSETCASH -- id 0x3001b, registered at 06d9f123.
// Factory FUN_06d9f840: operator new(0x24) + ctor FUN_06da05a0. Vtable .rdata:06db5b04 =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestSetCashPacket : public CDAPacket {
public:
    CClientRequestSetCashPacket() : CDAPacket(FLPACKET_CLIENT_REQSETCASH) {
    }
    PayloadClientDword Wire;   // +0x20
};

// FLPACKET_CLIENT_REQREMOVEITEM -- id 0x30019, registered at 06d9f139.
// Factory FUN_06d9f880: operator new(0x28) + ctor FUN_06da05d0. Vtable .rdata:06db5b14 =
// { 06da0600, 06da9110, 06d95d40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestRemoveItemPacket : public CDAPacket {
public:
    CClientRequestRemoveItemPacket() : CDAPacket(FLPACKET_CLIENT_REQREMOVEITEM) {
        Wire.EquipID = 0;                       // +0x20
        Wire.Count = 0xffffffff;               // +0x24
    }
    // FUN_06dae240
    ~CClientRequestRemoveItemPacket() override {
        // Own vptr store, then straight into CDAPacket's dtor: nothing to free.
    }
    PayloadClientReqRemoveItem Wire;   // +0x20
};

// FLPACKET_CLIENT_REQMODIFYITEM -- id 0x3001a, registered at 06d9f14f.
// Factory FUN_06d9f900: operator new(0x38) + ctor FUN_06da0660. Vtable .rdata:06db4070 =
// { 06d9a200, 06d9a220, 06d9a410, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestModifyItemPacket : public CDAPacket {
public:
    CClientRequestModifyItemPacket() : CDAPacket(FLPACKET_CLIENT_REQMODIFYITEM) {
        Wire.Count = 0;                         // +0x20
        Wire.HardpointSize = 0;                 // +0x24
        Wire.EquipID = 0;                       // +0x28
        Wire.Health = 0.0f;                     // +0x2c
        Wire.Mounted = 0;                      // +0x30
        Wire.Hardpoint = nullptr;               // +0x34
    }
    // FUN_06d9a1d0
    ~CClientRequestModifyItemPacket() override {
        if (Wire.Hardpoint != nullptr) {   // 06d9a1d3..06d9a1e1
            ::operator delete(Wire.Hardpoint);
        }
    }
    PayloadClientReqModifyItem Wire;   // +0x20
};

// FLPACKET_CLIENT_REQCARGO -- id 0x30017, registered at 06d9f165.
// Factory FUN_06d9f940: operator new(0x24) + ctor FUN_06da06a0. Vtable .rdata:06db3dfc =
// { 06d95d00, 06d916a0, 06d95bf0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestCargoPacket : public CRPCEquipListPacket {
public:
    CClientRequestCargoPacket() : CRPCEquipListPacket(FLPACKET_CLIENT_REQCARGO) {
        EquipHandle = nullptr;                  // +0x20
    }
    // FUN_06d95cf0
    ~CClientRequestCargoPacket() override {
        // Own vptr store, then JMP FUN_06da21d0 -- ~CRPCEquipListPacket.
    }
};

// FLPACKET_CLIENT_REQADDITEM -- id 0x30018, registered at 06d9f17b.
// Factory FUN_06d9f8c0: operator new(0x38) + ctor FUN_06da0620. Vtable .rdata:06db4054 =
// { 06d99d70, 06d99d90, 06d99f80, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestAddItemPacket : public CDAPacket {
public:
    CClientRequestAddItemPacket() : CDAPacket(FLPACKET_CLIENT_REQADDITEM) {
        Wire.ArchID = 0;                        // +0x20
        Wire.Count = 0;                         // +0x24
        Wire.HardpointSize = 0;                 // +0x28
        Wire.Health = 0.0f;                     // +0x2c
        Wire.Mounted = 0;                      // +0x30
        Wire.Hardpoint = nullptr;               // +0x34
    }
    // FUN_06d99d40
    ~CClientRequestAddItemPacket() override {
        if (Wire.Hardpoint != nullptr) {   // 06d99d43..06d99d51
            ::operator delete(Wire.Hardpoint);
        }
    }
    PayloadClientReqAddItem Wire;   // +0x20
};

// FLPACKET_CLIENT_REQSHIPARCH -- id 0x30015, registered at 06d9f191.
// Factory FUN_06d9f9c0: operator new(0x24) + ctor FUN_06da0730. Vtable .rdata:06db5b34 =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestShipArchPacket : public CDAPacket {
public:
    CClientRequestShipArchPacket() : CDAPacket(FLPACKET_CLIENT_REQSHIPARCH) {
    }
    PayloadClientDword Wire;   // +0x20
};

// FLPACKET_CLIENT_REQEQUIPMENT -- id 0x30016, registered at 06d9f1a7.
// Factory FUN_06d9f980: operator new(0x24) + ctor FUN_06da0700. Vtable .rdata:06db3de0 =
// { 06d95bd0, 06d916a0, 06d95bf0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestEquipmentPacket : public CRPCEquipListPacket {
public:
    CClientRequestEquipmentPacket() : CRPCEquipListPacket(FLPACKET_CLIENT_REQEQUIPMENT) {
        EquipHandle = nullptr;                  // +0x20
    }
    // FUN_06d95bc0
    ~CClientRequestEquipmentPacket() override {
        // Own vptr store, then JMP FUN_06da21d0 -- ~CRPCEquipListPacket.
    }
};

// FLPACKET_CLIENT_MUNCOLLISION -- id 0x30003, registered at 06d9f1bd.
// Factory FUN_06d9fbc0: operator new(0x3c) + ctor FUN_06da0790. Vtable .rdata:06db5b54 =
// { 06d9af50, 06dae280, 06dae430, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientMunitionCollisionPacket : public CDAPacket {
public:
    CClientMunitionCollisionPacket() : CDAPacket(FLPACKET_CLIENT_MUNCOLLISION) {
        Wire.ProjectileArchID = 0;              // +0x20
        Wire.AttackerID = 0;                    // +0x24
        Wire.ObjectID = 0;                      // +0x28
        Wire.SubObjID = SUBOBJ_ID_NONE;         // +0x2c; COMMON.DLL SUBOBJ_ID_NONE
        Wire.HitPosX = 0;                       // +0x30
        Wire.HitPosY = 0;                       // +0x34
        Wire.HitPosZ = 0;                       // +0x38
    }
    PayloadClientMunCollision Wire;   // +0x20
};

// FLPACKET_CLIENT_BADLANDSOBJCOLLISION -- id 0x3003d, registered at 06d9f1d3.
// Factory FUN_06d9fc00: operator new(0x2c) + ctor FUN_06da07e0. Vtable .rdata:06db5b64 =
// { 06d9af50, 06dae620, 06da78d0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientBadlandsObjectCollisionPacket : public CDAPacket {
public:
    CClientBadlandsObjectCollisionPacket() : CDAPacket(FLPACKET_CLIENT_BADLANDSOBJCOLLISION) {
        Wire.ObjectID = 0;                      // +0x20
        Wire.SubObjID = 0;                      // +0x24
        Wire.BadLandsObjID = 0;                 // +0x28
    }
    PayloadClientBadLandsObjCollision Wire;   // +0x20
};

// FLPACKET_CLIENT_OBJCOLLISION -- id 0x3000c, registered at 06d9f1e9.
// Factory FUN_06d9fc40: operator new(0x34) + ctor FUN_06da0810. Vtable .rdata:06db5b74 =
// { 06d9af50, 06dae770, 06dae910, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientObjectCollisionPacket : public CDAPacket {
public:
    CClientObjectCollisionPacket() : CDAPacket(FLPACKET_CLIENT_OBJCOLLISION) {
        Wire.ObjectID = 0;                      // +0x20
        Wire.SubObjID = 0;                      // +0x24
        Wire.TargetObjectID = 0;                // +0x28
        Wire.TargetSubObjID = 0;                // +0x2c
        Wire.DamageBits = 0;                    // +0x30
    }
    PayloadClientObjCollision Wire;   // +0x20
};

// FLPACKET_CLIENT_REQUEST_EVENT -- id 0x30031, registered at 06d9f1ff.
// Factory FUN_06d9fc80: operator new(0x34) + ctor FUN_06da1050. Vtable .rdata:06db5dd4 =
// { 06d9af50, 06daa240, 06daa3e0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestEventPacket : public CDAPacket {
public:
    CClientRequestEventPacket() : CDAPacket(FLPACKET_CLIENT_REQUEST_EVENT) {
    }
    PayloadClientRequestEvent Wire;   // +0x20
};

// FLPACKET_CLIENT_REQUEST_CANCEL -- id 0x30032, registered at 06d9f215.
// Factory FUN_06d9fcc0: operator new(0x30) + ctor FUN_06da1080. Vtable .rdata:06db5de4 =
// { 06d9af50, 06daa560, 06daa6d0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestCancelPacket : public CDAPacket {
public:
    CClientRequestCancelPacket() : CDAPacket(FLPACKET_CLIENT_REQUEST_CANCEL) {
    }
    PayloadClientRequestCancel Wire;   // +0x20
};

// FLPACKET_CLIENT_CARGOSCAN -- id 0x3002b, registered at 06d9f22b.
// Factory FUN_06d9fd00: operator new(0x28) + ctor FUN_06da06d0. Vtable .rdata:06db5b24 =
// { 06d9af50, 06da9110, 06d95d40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientCargoScanPacket : public CDAPacket {
public:
    CClientCargoScanPacket() : CDAPacket(FLPACKET_CLIENT_CARGOSCAN) {
    }
    PayloadClientScanCargo Wire;   // +0x20
};

// FLPACKET_CLIENT_REQUESTLAUNCH -- id 0x30004, registered at 06d9f241.
// Factory FUN_06d9ffc0: operator new(0x24) + ctor FUN_06da0a30. Vtable .rdata:06db5c14 =
// { 06d9af50, 06db0310, 06db03f0, 06daf370 }.
class CClientRequestLaunchPacket : public CDAPacket {
public:
    CClientRequestLaunchPacket() : CDAPacket(FLPACKET_CLIENT_REQUESTLAUNCH) {
    }
    void Dump(std::ostream& out) const override;   // 06daf370
    PayloadClientDword Wire;   // +0x20
};

// FLPACKET_CLIENT_REQUESTCHARINFO -- id 0x30005, registered at 06d9f257.
// Factory FUN_06da0040: operator new(0x20) + ctor FUN_06da0af0. Vtable .rdata:06db5c44 =
// { 06d9af50, 06da13d0, 06da1470, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestCharInfoPacket : public CDAPacket {
public:
    CClientRequestCharInfoPacket() : CDAPacket(FLPACKET_CLIENT_REQUESTCHARINFO) {
    }
};

// FLPACKET_CLIENT_SKIP_AUTOSAVE -- id 0x30042, registered at 06d9f26d.
// Factory FUN_06da0080: operator new(0x20) + ctor FUN_06da0b20. Vtable .rdata:06db5c54 =
// { 06d9af50, 06da13d0, 06da1470, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientSkipAutosavePacket : public CDAPacket {
public:
    CClientSkipAutosavePacket() : CDAPacket(FLPACKET_CLIENT_SKIP_AUTOSAVE) {
    }
};

// FLPACKET_CLIENT_SELECTCHARACTER -- id 0x30006, registered at 06d9f283.
// Factory FUN_06da00c0: operator new(0x220) + ctor FUN_06da0be0. Vtable .rdata:06db5c94 =
// { 06d9af50, 06daf830, 06daf970, 06dafab0 }.
class CClientSelectCharacterPacket : public CRPCCharacterIDPacket {
public:
    CClientSelectCharacterPacket() : CRPCCharacterIDPacket(FLPACKET_CLIENT_SELECTCHARACTER) {
        CharacterID[0] = 0;                     // +0x20
    }
};

// FLPACKET_CLIENT_COMMCOMPLETE -- id 0x30037, registered at 06d9f299.
// Factory FUN_06da0100: operator new(0x30) + ctor FUN_06da0a90. Vtable .rdata:06db5c24 =
// { 06d9af50, 06daffc0, 06d9ab00, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientCommCompletePacket : public CDAPacket {
public:
    CClientCommCompletePacket() : CDAPacket(FLPACKET_CLIENT_COMMCOMPLETE) {
    }
    PayloadClientCommComplete Wire;   // +0x20
};

// FLPACKET_CLIENT_REQUESTNEWCHARINFO -- id 0x30038, registered at 06d9f2af.
// Factory FUN_06da0140: operator new(0x20) + ctor FUN_06da0b50. Vtable .rdata:06db5c64 =
// { 06d9af50, 06da13d0, 06da1470, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestNewCharInfoPacket : public CDAPacket {
public:
    CClientRequestNewCharInfoPacket() : CDAPacket(FLPACKET_CLIENT_REQUESTNEWCHARINFO) {
    }
};

// FLPACKET_CLIENT_CREATENEWCHAR -- id 0x30039, registered at 06d9f2c5.
// Factory FUN_06da0180: operator new(0xb0) + ctor FUN_06da0b80. Vtable .rdata:06db5c74 =
// { 06d9af50, 06daf410, 06daf5b0, 06daf760 }.
class CClientCreateNewCharacterPacket : public CDAPacket {
public:
    CClientCreateNewCharacterPacket() : CDAPacket(FLPACKET_CLIENT_CREATENEWCHAR) {
    }
    void Dump(std::ostream& out) const override;   // 06daf760
    PayloadClientCreateNewChar Wire;   // +0x20
};

// FLPACKET_CLIENT_DESTROYCHAR -- id 0x3003a, registered at 06d9f2db.
// Factory FUN_06da01c0: operator new(0x220) + ctor FUN_06da0bb0. Vtable .rdata:06db5c84 =
// { 06d9af50, 06daf830, 06daf970, 06dafab0 }.
class CClientDestroyCharacterPacket : public CRPCCharacterIDPacket {
public:
    CClientDestroyCharacterPacket() : CRPCCharacterIDPacket(FLPACKET_CLIENT_DESTROYCHAR) {
        CharacterID[0] = 0;                     // +0x20
    }
};

// FLPACKET_CLIENT_LOGIN -- id 0x30001, registered at 06d9f2f1.
// Factory FUN_06da0200: operator new(0x424) + ctor FUN_06da0c10. Vtable .rdata:06db5ca4 =
// { 06d9af50, 06dafb10, 06dafd40, 06daff50 }.
class CClientLoginPacket : public CDAPacket {
public:
    CClientLoginPacket() : CDAPacket(FLPACKET_CLIENT_LOGIN) {
    }
    void Dump(std::ostream& out) const override;   // 06daff50
    PayloadClientLogin Wire;   // +0x20
};

// FLPACKET_CLIENT_ENTERBASE -- id 0x30007, registered at 06d9f307.
// Factory FUN_06d9fec0: operator new(0x24) + ctor FUN_06da0970. Vtable .rdata:06db5bd4 =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientEnterBasePacket : public CDAPacket {
public:
    CClientEnterBasePacket() : CDAPacket(FLPACKET_CLIENT_ENTERBASE) {
    }
    PayloadClientDword Wire;   // +0x20
};

// FLPACKET_CLIENT_REQUESTBASEINFO -- id 0x30008, registered at 06d9f31d.
// Factory FUN_06d9ff40: operator new(0x28) + ctor FUN_06da09d0. Vtable .rdata:06db5bf4 =
// { 06d9af50, 06dab0e0, 06daf230, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestBaseInfoPacket : public CDAPacket {
public:
    CClientRequestBaseInfoPacket() : CDAPacket(FLPACKET_CLIENT_REQUESTBASEINFO) {
    }
    PayloadClientInfoRequest Wire;   // +0x20
};

// FLPACKET_CLIENT_REQUESTLOCATIONINFO -- id 0x30009, registered at 06d9f333.
// Factory FUN_06d9ff80: operator new(0x28) + ctor FUN_06da0a00. Vtable .rdata:06db5c04 =
// { 06d9af50, 06dab0e0, 06daf230, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestLocationInfoPacket : public CDAPacket {
public:
    CClientRequestLocationInfoPacket() : CDAPacket(FLPACKET_CLIENT_REQUESTLOCATIONINFO) {
    }
    PayloadClientInfoRequest Wire;   // +0x20
};

// FLPACKET_CLIENT_GFREQUESTSHIPINFO -- id 0x3000a, registered at 06d9f349.
// Factory FUN_06da0240: operator new(0x20) + ctor FUN_06da0c40. Vtable .rdata:06db5cb4 =
// { 06d9af50, 06da13d0, 06da1470, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientGFRequestShipInfoPacket : public CDAPacket {
public:
    CClientGFRequestShipInfoPacket() : CDAPacket(FLPACKET_CLIENT_GFREQUESTSHIPINFO) {
    }
};

// FLPACKET_CLIENT_SYSTEM_SWITCH_OUT_COMPLETE -- id 0x3000b, registered at 06d9f35f.
// Factory FUN_06d9fd80: operator new(0x24) + ctor FUN_06da0880. Vtable .rdata:06db5b94 =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientSystemSwitchOutCompletePacket : public CDAPacket {
public:
    CClientSystemSwitchOutCompletePacket() : CDAPacket(FLPACKET_CLIENT_SYSTEM_SWITCH_OUT_COMPLETE) {
    }
    PayloadClientDword Wire;   // +0x20
};

// FLPACKET_CLIENT_EXITBASE -- id 0x3000d, registered at 06d9f375.
// Factory FUN_06d9ff00: operator new(0x24) + ctor FUN_06da09a0. Vtable .rdata:06db5be4 =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientExitBasePacket : public CDAPacket {
public:
    CClientExitBasePacket() : CDAPacket(FLPACKET_CLIENT_EXITBASE) {
    }
    PayloadClientDword Wire;   // +0x20
};

// FLPACKET_CLIENT_ENTERLOCATION -- id 0x3000e, registered at 06d9f38b.
// Factory FUN_06d9fe40: operator new(0x24) + ctor FUN_06da0910. Vtable .rdata:06db5bb4 =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientEnterLocationPacket : public CDAPacket {
public:
    CClientEnterLocationPacket() : CDAPacket(FLPACKET_CLIENT_ENTERLOCATION) {
    }
    PayloadClientDword Wire;   // +0x20
};

// FLPACKET_CLIENT_EXITLOCATION -- id 0x3000f, registered at 06d9f3a1.
// Factory FUN_06d9fe80: operator new(0x24) + ctor FUN_06da0940. Vtable .rdata:06db5bc4 =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientExitLocationPacket : public CDAPacket {
public:
    CClientExitLocationPacket() : CDAPacket(FLPACKET_CLIENT_EXITLOCATION) {
    }
    PayloadClientDword Wire;   // +0x20
};

// FLPACKET_CLIENT_REQUESTCREATESHIP -- id 0x30010, registered at 06d9f3b7.
// Factory FUN_06d9fa00: operator new(0x20) + ctor FUN_06da0760. Vtable .rdata:06db5b44 =
// { 06d9af50, 06da13d0, 06da1470, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestCreateShipPacket : public CDAPacket {
public:
    CClientRequestCreateShipPacket() : CDAPacket(FLPACKET_CLIENT_REQUESTCREATESHIP) {
    }
};

// FLPACKET_CLIENT_INTERFACEITEMUSED -- id 0x30035, registered at 06d9f3cd.
// Factory FUN_06d9fa40: operator new(0x24) + ctor FUN_06da0cd0. Vtable .rdata:06db5ce4 =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientInterfaceItemUsedPacket : public CDAPacket {
public:
    CClientInterfaceItemUsedPacket() : CDAPacket(FLPACKET_CLIENT_INTERFACEITEMUSED) {
    }
    PayloadClientDword Wire;   // +0x20
};

// FLPACKET_CLIENT_RTCDONE -- id 0x30047, registered at 06d9f3e3.
// Factory FUN_06d9fa80: operator new(0x24) + ctor FUN_06da0d00. Vtable .rdata:06db5cf4 =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRTCDonePacket : public CDAPacket {
public:
    CClientRTCDonePacket() : CDAPacket(FLPACKET_CLIENT_RTCDONE) {
        Wire.Field_0x00 = 0;                    // +0x20
    }
    PayloadClientDword Wire;   // +0x20
};

// FLPACKET_CLIENT_ABORT_MISSION -- id 0x30041, registered at 06d9f3f9.
// Factory FUN_06d9fac0: operator new(0x24) + ctor FUN_06da0d30. Vtable .rdata:06db5d04 =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientAbortMissionPacket : public CDAPacket {
public:
    CClientAbortMissionPacket() : CDAPacket(FLPACKET_CLIENT_ABORT_MISSION) {
    }
    PayloadClientDword Wire;   // +0x20
};

// FLPACKET_CLIENT_LAUNCHCOMPLETE -- id 0x3003e, registered at 06d9f40f.
// Factory FUN_06d9fb00: operator new(0x28) + ctor FUN_06da0d60. Vtable .rdata:06db5d14 =
// { 06d9af50, 06da9110, 06d95d40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientLaunchCompletePacket : public CDAPacket {
public:
    CClientLaunchCompletePacket() : CDAPacket(FLPACKET_CLIENT_LAUNCHCOMPLETE) {
    }
    PayloadClientLaunchComplete Wire;   // +0x20
};

// FLPACKET_CLIENT_JUMPINCOMPLETE -- id 0x30043, registered at 06d9f425.
// Factory FUN_06d9fb40: operator new(0x28) + ctor FUN_06da0d90. Vtable .rdata:06db5d24 =
// { 06d9af50, 06da9110, 06d95d40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientJumpInCompletePacket : public CDAPacket {
public:
    CClientJumpInCompletePacket() : CDAPacket(FLPACKET_CLIENT_JUMPINCOMPLETE) {
        Wire.SystemID = 0;                      // +0x20
        Wire.ShipID = 0;                        // +0x24
    }
    PayloadClientJumpInComplete Wire;   // +0x20
};

// FLPACKET_CLIENT_HAIL -- id 0x3003f, registered at 06d9f43b.
// Factory FUN_06d9fb80: operator new(0x2c) + ctor FUN_06da1180. Vtable .rdata:06db5e14 =
// { 06d9af50, 06db0160, 06da6e40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientHailPacket : public CDAPacket {
public:
    CClientHailPacket() : CDAPacket(FLPACKET_CLIENT_HAIL) {
        Wire.ShipID = 0;                        // +0x20
        Wire.TargetID = 0;                      // +0x24
        Wire.SystemID = 0;                      // +0x28
    }
    PayloadClientHail Wire;   // +0x20
};

// FLPACKET_CLIENT_GFGOODBUY -- id 0x30012, registered at 06d9f451.
// Factory FUN_06da0280: operator new(0x30) + ctor FUN_06da0c70. Vtable .rdata:06db5cc4 =
// { 06d9af50, 06daffc0, 06d9ab00, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientGFGoodBuyPacket : public CDAPacket {
public:
    CClientGFGoodBuyPacket() : CDAPacket(FLPACKET_CLIENT_GFGOODBUY) {
    }
    PayloadClientGFGoodBuy Wire;   // +0x20
};

// FLPACKET_CLIENT_GFGOODSELL -- id 0x30011, registered at 06d9f467.
// Factory FUN_06da02c0: operator new(0x2c) + ctor FUN_06da0ca0. Vtable .rdata:06db5cd4 =
// { 06d9af50, 06db0160, 06da6e40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientGFGoodSellPacket : public CDAPacket {
public:
    CClientGFGoodSellPacket() : CDAPacket(FLPACKET_CLIENT_GFGOODSELL) {
    }
    PayloadClientDwordTriple Wire;   // +0x20
};

// FLPACKET_CLIENT_GFGOODVAPORIZED -- id 0x3003c, registered at 06d9f47d.
// Factory FUN_06da0300: operator new(0x2c) + ctor FUN_06da0dc0. Vtable .rdata:06db5d34 =
// { 06d9af50, 06db0160, 06da6e40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientGFGoodVaporizedPacket : public CDAPacket {
public:
    CClientGFGoodVaporizedPacket() : CDAPacket(FLPACKET_CLIENT_GFGOODVAPORIZED) {
    }
    PayloadClientDwordTriple Wire;   // +0x20
};

// FLPACKET_CLIENT_GFSELECTOBJECT -- id 0x30013, registered at 06d9f493.
// Factory FUN_06da0340: operator new(0x24) + ctor FUN_06da0df0. Vtable .rdata:06db5d44 =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientGFSelectObjectPacket : public CDAPacket {
public:
    CClientGFSelectObjectPacket() : CDAPacket(FLPACKET_CLIENT_GFSELECTOBJECT) {
    }
    PayloadClientDword Wire;   // +0x20
};

// FLPACKET_CLIENT_SAVEGAME -- id 0x3001e, registered at 06d9f4a9.
// Factory FUN_06da0000: operator new(0x228) + ctor FUN_06da0a60. Vtable .rdata:06db40a8 =
// { 06d9ac90, 06d9a800, 06d9a950, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientSaveGamePacket : public CDAPacket {
public:
    CClientSaveGamePacket() : CDAPacket(FLPACKET_CLIENT_SAVEGAME) {
        Wire.CharID[0] = 0;                     // +0x20
    }
    // FUN_06d9a7d0
    ~CClientSaveGamePacket() override {
        if (Wire.Description != nullptr) {   // 06d9a7d3..06d9a7e4
            ::operator delete(Wire.Description);
        }
    }
    PayloadClientSaveGame Wire;   // +0x20
};

// FLPACKET_CLIENT_MINEASTEROID -- id 0x30020, registered at 06d9f4bf.
// Factory FUN_06d9fd40: operator new(0x3c) + ctor FUN_06da0850. Vtable .rdata:06db5b84 =
// { 06d9af50, 06daeac0, 06daeca0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientMineAsteroidPacket : public CDAPacket {
public:
    CClientMineAsteroidPacket() : CDAPacket(FLPACKET_CLIENT_MINEASTEROID) {
        Wire.PositionX = 0.0f;                  // +0x24
        Wire.PositionY = 0.0f;                  // +0x28
        Wire.PositionZ = 0.0f;                  // +0x2c
    }
    PayloadClientMineAsteroid Wire;   // +0x20
};

// FLPACKET_CLIENT_MISSIONRESPONSE -- id 0x30014, registered at 06d9f4d5.
// Factory FUN_06d9fdc0: operator new(0x2c) + ctor FUN_06da08b0. Vtable .rdata:06db5ba4 =
// { 06d9af50, 06daeec0, 06daf010, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientMissionResponsePacket : public CDAPacket {
public:
    CClientMissionResponsePacket() : CDAPacket(FLPACKET_CLIENT_MISSIONRESPONSE) {
    }
    PayloadClientMissionResponse Wire;   // +0x20
};

// FLPACKET_CLIENT_TRADERESPONSE -- id 0x30027, registered at 06d9f4eb.
// Factory FUN_06d9fe00: operator new(0x28) + ctor FUN_06da08e0. Vtable .rdata:06db408c =
// { 06d9a7b0, 06da9110, 06d9a660, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientTradeResponsePacket : public CDAPacket {
public:
    CClientTradeResponsePacket() : CDAPacket(FLPACKET_CLIENT_TRADERESPONSE) {
        Wire.Size = 0;                          // +0x20
        Wire.Buffer = nullptr;                  // +0x24
    }
    // FUN_06d9a630
    ~CClientTradeResponsePacket() override {
        ::operator delete(Wire.Buffer);   // no test
        Wire.Buffer = nullptr;
    }
    PayloadClientBlob Wire;   // +0x20
};

// FLPACKET_CLIENT_DBGCREATESHIP -- id 0x30022, registered at 06d9f501.
// Factory FUN_06d9f680: operator new(0x90) + ctor FUN_06da0e20. Vtable .rdata:06db5d54 =
// { 06da0ea0, 06db0560, 06db0b30, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientDebugCreateShipPacket : public CDAPacket {
public:
    CClientDebugCreateShipPacket() : CDAPacket(FLPACKET_CLIENT_DBGCREATESHIP) {
        Wire.Field_0x14 = {0.0f, 0.0f, 0.0f};   // +0x34
        Wire.Field_0x20 = {0.0f, 0.0f, 0.0f};   // +0x40
        Wire.Orientation.w = 1.0f;              // +0x4c
        Wire.Orientation.x = 0.0f;              // +0x50
        Wire.Orientation.y = 0.0f;              // +0x54
        Wire.Orientation.z = 0.0f;              // +0x58
        Wire.Field_0x3c = 0;                    // +0x5c
        Wire.NameChars = nullptr;               // +0x60
        Wire.NameCharCount = 0;                 // +0x64
        Wire.BlockASize = 0;                    // +0x68
        Wire.BlockBSize = 0;                    // +0x6c
        Wire.DwordArray = nullptr;              // +0x84
        Wire.DwordArrayCount = 0;               // +0x80
        Wire.Field_0x5c = 0;                    // +0x7c
        Wire.Field_0x58 = 0;                    // +0x78
        Wire.Field_0x54 = 0;                    // +0x74
        Wire.Field_0x50 = 0;                    // +0x70
        Wire.BlockA = nullptr;                  // +0x88
        Wire.BlockB = nullptr;                  // +0x8c
    }
    // FUN_06db0500
    ~CClientDebugCreateShipPacket() override {
        if (Wire.NameChars != nullptr) {   // 06db0503..06db0511
            ::operator delete(Wire.NameChars);
        }
        if (Wire.BlockA != nullptr) {   // 06db0519..06db0524
            ::operator delete(Wire.BlockA);
        }
        if (Wire.BlockB != nullptr) {   // 06db052c..06db0537
            ::operator delete(Wire.BlockB);
        }
        if (Wire.DwordArray != nullptr) {   // 06db053f..06db054a
            ::operator delete(Wire.DwordArray);
        }
    }
    PayloadClientDbgCreateShip Wire;   // +0x20
};

// FLPACKET_CLIENT_DBGLOADSYSTEM -- id 0x30023, registered at 06d9f517.
// Factory FUN_06d9f6c0: operator new(0x28) + ctor FUN_06da0ec0. Vtable .rdata:06db5d64 =
// { 06da0ef0, 06da6190, 06db10e0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientDebugLoadSystemPacket : public CDAPacket {
public:
    CClientDebugLoadSystemPacket() : CDAPacket(FLPACKET_CLIENT_DBGLOADSYSTEM) {
        Wire.Buffer = nullptr;                  // +0x20
        Wire.Size = 0;                          // +0x24
    }
    // FUN_06db10b0
    ~CClientDebugLoadSystemPacket() override {
        if (Wire.Buffer != nullptr) {   // 06db10b3..06db10c1
            ::operator delete(Wire.Buffer);
        }
    }
    PayloadServerBlobReversed Wire;   // +0x20
};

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
};

// FLPACKET_CLIENT_DOCK -- id 0x30024, registered at 06d9f543.
// Factory FUN_06d9f740: operator new(0x24) + ctor FUN_06da0f60. Vtable .rdata:06db5d84 =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientDockPacket : public CDAPacket {
public:
    CClientDockPacket() : CDAPacket(FLPACKET_CLIENT_DOCK) {
    }
    PayloadClientDword Wire;   // +0x20
};

// FLPACKET_CLIENT_DBGCONSOLE -- id 0x3002d, registered at 06d9f559.
// Factory FUN_06d9f780: operator new(0xa4) + ctor FUN_06da0ff0. Vtable .rdata:06db5db4 =
// { 06d9af50, 06db1670, 06db17a0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientDebugConsolePacket : public CDAPacket {
public:
    CClientDebugConsolePacket() : CDAPacket(FLPACKET_CLIENT_DBGCONSOLE) {
        Wire.Field_0x00 = 0;                    // +0x20
    }
    PayloadClientDbgConsole Wire;   // +0x20
};

// FLPACKET_CLIENT_DBGDESTROYOBJECT -- id 0x30025, registered at 06d9f56f.
// Factory FUN_06d9f7c0: operator new(0x28) + ctor FUN_06da0f90. Vtable .rdata:06db5d94 =
// { 06d9af50, 06db12c0, 06db13e0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientDebugDestroyObjectPacket : public CDAPacket {
public:
    CClientDebugDestroyObjectPacket() : CDAPacket(FLPACKET_CLIENT_DBGDESTROYOBJECT) {
    }
    PayloadClientDbgDestroyObject Wire;   // +0x20
};

// FLPACKET_CLIENT_DBGRELOCATE_SHIP -- id 0x30030, registered at 06d9f585.
// Factory FUN_06d9f800: operator new(0x30) + ctor FUN_06da0fc0. Vtable .rdata:06db5da4 =
// { 06d9af50, 06db14f0, 06dad820, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientDebugRelocateShipPacket : public CDAPacket {
public:
    CClientDebugRelocateShipPacket() : CDAPacket(FLPACKET_CLIENT_DBGRELOCATE_SHIP) {
        Wire.XBits = 0;                    // +0x24
        Wire.YBits = 0;                    // +0x28
        Wire.ZBits = 0;                    // +0x2c
    }
    PayloadServerFourDwords Wire;   // +0x20
};

// FLPACKET_CLIENT_SETMANEUVER -- id 0x3002f, registered at 06d9f59b.
// Factory FUN_06da0380: operator new(0x2c) + ctor FUN_06da1020. Vtable .rdata:06db5dc4 =
// { 06d9af50, 06db0160, 06da6e40, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientSetManeuverPacket : public CDAPacket {
public:
    CClientSetManeuverPacket() : CDAPacket(FLPACKET_CLIENT_SETMANEUVER) {
        Wire.Field_0x00 = 0;                    // +0x20
        Wire.Field_0x04 = 0;                    // +0x24
        Wire.Field_0x08 = 0;                    // +0x28
    }
    PayloadClientDwordTriple Wire;   // +0x20
};

// FLPACKET_CLIENT_REQCOLLISIONGROUPS -- id 0x30036, registered at 06d9f5b1.
// Factory FUN_06da03c0: operator new(0x2c) + ctor FUN_06da10b0. Vtable .rdata:06db5df4 =
// { 06da1130, 06dacca0, 06dacd70, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestCollisionGroupsPacket : public CRPCCollisionGroupPacket {
public:
    CClientRequestCollisionGroupsPacket() : CRPCCollisionGroupPacket(FLPACKET_CLIENT_REQCOLLISIONGROUPS) {
        RPCPacketBuildListSentinel(&Wire, 0x10);   // operator new(0x10), m_Head
    }
};

// FLPACKET_CLIENT_REQHULLSTATUS -- id 0x3003b, registered at 06d9f5c7.
// Factory FUN_06da0400: operator new(0x24) + ctor FUN_06da1150. Vtable .rdata:06db5e04 =
// { 06d9af50, 06db1cd0, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestHullStatusPacket : public CDAPacket {
public:
    CClientRequestHullStatusPacket() : CDAPacket(FLPACKET_CLIENT_REQHULLSTATUS) {
        Wire.Field_0x00 = 0.0f;                 // +0x20
    }
    PayloadClientFloat Wire;   // +0x20
};

// FLPACKET_CLIENT_REQUEST_USE_ITEM -- id 0x30040, registered at 06d9f5dd.
// Factory FUN_06da0440: operator new(0x28) + ctor FUN_06da11b0. Vtable .rdata:06db5e24 =
// { 06d9af50, 06db19b0, 06dad690, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestUseItemPacket : public CDAPacket {
public:
    CClientRequestUseItemPacket() : CDAPacket(FLPACKET_CLIENT_REQUEST_USE_ITEM) {
        Wire.ObjectID = 0;                      // +0x20
        Wire.ItemID = 0;                        // +0x24
        Wire.Count = 0;                         // +0x26
    }
    PayloadClientUseItem Wire;   // +0x20
};

// FLPACKET_CLIENT_REQINVINCIBILITY -- id 0x30044, registered at 06d9f5f3.
// Factory FUN_06da0480: operator new(0x28) + ctor FUN_06da11f0. Vtable .rdata:06db5e34 =
// { 06d9af50, 06db1b60, 06da6a50, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestInvincibilityPacket : public CDAPacket {
public:
    CClientRequestInvincibilityPacket() : CDAPacket(FLPACKET_CLIENT_REQINVINCIBILITY) {
        Wire.ShipID = 0;                        // +0x20
        Wire.Reason = 0;                        // +0x24
        Wire.Invincible = 0;                   // +0x25
    }
    PayloadClientInvincibility Wire;   // +0x20
};

// FLPACKET_CLIENT_MISSIONSAVEB -- id 0x30045, registered at 06d9f609.
// Factory FUN_06da04c0: operator new(0x24) + ctor FUN_06da0ac0. Vtable .rdata:06db5c34 =
// { 06d9af50, 06db0310, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientMissionSaveBPacket : public CDAPacket {
public:
    CClientMissionSaveBPacket() : CDAPacket(FLPACKET_CLIENT_MISSIONSAVEB) {
    }
    PayloadClientDword Wire;   // +0x20
};

// FLPACKET_CLIENT_REQDIFFICULTYSCALE -- id 0x30046, registered at 06d9f61f.
// Factory FUN_06da0500: operator new(0x24) + ctor FUN_06da1220. Vtable .rdata:06db5e44 =
// { 06d9af50, 06db1cd0, 06db03f0, no-op dump (ICF'd onto IServerImpl::GetServerStats) }.
class CClientRequestDifficultyScalePacket : public CDAPacket {
public:
    CClientRequestDifficultyScalePacket() : CDAPacket(FLPACKET_CLIENT_REQDIFFICULTYSCALE) {
        Wire.Field_0x00 = 1.0f;                 // +0x20
    }
    PayloadClientFloat Wire;   // +0x20
};
