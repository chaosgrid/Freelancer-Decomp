// Container-serializer helpers that rpc_containers.cpp, rpc_wire_characterinfo.cpp and
// rpc_wire_createobject.cpp all use: the zeroing of an equipment wire record and the append to
// a collision-group list. Private to rpclocal; each file gets its own static copy.
//
// Retail: rpclocal.dll.

#pragma once

#include "rpc_containers.h"

#include <new>


static void RPCContainerInitRecord(RPCEquipWireRecord* record) {
    // Retail (06d8c78d, 06d8cffe, 06d9149f) zeroes all fields first, in this order.
    record->archID = 0;
    record->count = 0;
    record->status = 0.0f;
    record->id = 0;
    record->equipped = 0;
    record->mission = 0;
    record->hardpointSize = 0;
    record->Pad_0x12[0] = 0;
    record->Pad_0x12[1] = 0;
    record->hardpoint = nullptr;
}

// 06d94230 -- the decoder's own splice into rec+0x26c (untested new(0x10)). Returns the node:
// both decoders splice it in BEFORE reading the fields they then write into it.
static RPCCollisionGroupNode* RPCCollisionGroupListPushBack(CRPCCollisionGroupList* list,
                                                             unsigned int Field_0x00,
                                                             unsigned int Field_0x04) {
    list->Init();
    RPCCollisionGroupNode* dummy = list->m_Head;
    RPCCollisionGroupNode* tail = dummy->prev;
    RPCCollisionGroupNode* newNode = static_cast<RPCCollisionGroupNode*>(
        ::operator new(sizeof(RPCCollisionGroupNode), std::nothrow));
    newNode->next = dummy;
    if (tail == nullptr) {
        tail = newNode;
    }
    newNode->prev = tail;
    dummy->prev = newNode;
    newNode->prev->next = newNode;
    newNode->id = Field_0x00;
    newNode->healthBits = Field_0x04;
    ++list->m_Size;
    return newNode;
}
