// Container-serializer helpers that rpc_containers.cpp, rpc_wire_characterinfo.cpp and
// rpc_wire_createobject.cpp all use: the zeroing of an equipment wire record and the append to
// a collision-group list. Private to rpclocal; each file gets its own static copy.
//
// Retail: rpclocal.dll.

#pragma once

#include "rpc_containers.h"

#include <new>


static void RpcContainerInitRecord(FRpcEquipWireRecord* Record) {
    // Retail (06d8c78d, 06d8cffe, 06d9149f) zeroes all fields first, in this order.
    Record->ArchId = 0;
    Record->Count = 0;
    Record->Status = 0.0f;
    Record->Id = 0;
    Record->bEquipped = 0;
    Record->bMission = 0;
    Record->HardpointSize = 0;
    Record->Pad_0x12[0] = 0;
    Record->Pad_0x12[1] = 0;
    Record->Hardpoint = nullptr;
}

// 06d94230 -- the decoder's own splice into rec+0x26c (untested new(0x10)). Returns the node:
// both decoders splice it in BEFORE reading the fields they then write into it.
static FRpcCollisionGroupNode* RpcCollisionGroupListPushBack(FRpcCollisionGroupList* List,
                                                             unsigned int Field_0x00,
                                                             unsigned int Field_0x04) {
    List->Init();
    FRpcCollisionGroupNode* Dummy = List->Head;
    FRpcCollisionGroupNode* Tail = Dummy->Prev;
    FRpcCollisionGroupNode* New = static_cast<FRpcCollisionGroupNode*>(
        ::operator new(sizeof(FRpcCollisionGroupNode), std::nothrow));
    New->Next = Dummy;
    if (Tail == nullptr) {
        Tail = New;
    }
    New->Prev = Tail;
    Dummy->Prev = New;
    New->Prev->Next = New;
    New->Id = Field_0x00;
    New->HealthBits = Field_0x04;
    ++List->Size;
    return New;
}
