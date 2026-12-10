// The container-serializer helper of Containers.cpp: the zeroing of an equipment wire record.
// Private to rpclocal.
//
// Retail: rpclocal.dll.

#pragma once

#include "Containers.h"

#include <new>


static void RPCContainerInitRecord(RPCEquipWireRecord* record) {
    // The original zeroes all fields first, in this order, at each of its three sites.
    record->ArchID = 0;
    record->Count = 0;
    record->Health = 0.0f;
    record->ID = 0;
    record->Equipped = 0;
    record->Mission = 0;
    record->HardpointSize = 0;
    record->Hardpoint = nullptr;
}
