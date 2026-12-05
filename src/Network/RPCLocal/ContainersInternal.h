// The container-serializer helper of Containers.cpp: the zeroing of an equipment wire record.
// Private to rpclocal.
//
// Retail: rpclocal.dll.

#pragma once

#include "Containers.h"

#include <new>


static void RPCContainerInitRecord(RPCEquipWireRecord* record) {
    // Retail (06d8c78d, 06d8cffe, 06d9149f) zeroes all fields first, in this order.
    record->archID = 0;
    record->count = 0;
    record->health = 0.0f;
    record->id = 0;
    record->equipped = 0;
    record->mission = 0;
    record->hardpointSize = 0;
    record->hardpoint = nullptr;
}
