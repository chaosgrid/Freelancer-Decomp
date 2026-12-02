// The m_HostData difference: what a host reports to the list server after a change of its tables.
//
// Retail: gundll.dll, m_HostData difference (0x1001b800..0x1001c17f).

#pragma once

#include <windows.h>

class GunItemList;
struct GunHostData;

// 0x1001b800: empty New and Mod lists and room for DelCapacity + 1 ids in Data (m_DelCount is not
// set). E_OUTOFMEMORY, with nothing kept, when one of them cannot be allocated.
HRESULT __stdcall GunHostDataAllocate(GunHostData* data, unsigned long delCapacity);

// 0x1001ba60: the difference between the item lists Old (last sent; null: none) and New (now;
// null: none) into Data, which must be clear. New: items of New not in Old, with every property;
// Mod: per item in both, a table of the properties added or changed (with the new value) and
// removed (with an empty value), only when not empty; Del: the ids of items of Old not in New.
// Empty lists and an empty Del are null. S_OK, or the allocation's E_OUTOFMEMORY.
HRESULT __stdcall GunHostDataCompute(GunHostData* data, GunItemList* old, GunItemList* newObject);
