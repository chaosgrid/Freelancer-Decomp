// The container-serializer helper of Containers.cpp: the zeroing of an equipment wire record.
// Private to rpclocal.
//
// Retail: rpclocal.dll.

#pragma once

#include "Containers.h"

#include <new>


static void RPCContainerInitRecord(RPCEquipWireRecord* record) {
    // Retail (06d8c78d, 06d8cffe, 06d9149f) zeroes all fields first, in this order.
    record->ArchID = 0;
    record->Count = 0;
    record->Health = 0.0f;
    record->ID = 0;
    record->Equipped = 0;
    record->Mission = 0;
    record->HardpointSize = 0;
    record->Hardpoint = nullptr;
}
