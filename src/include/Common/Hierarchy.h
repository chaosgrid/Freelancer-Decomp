// The engine-instance hierarchy helpers: GetRoot, IsDescendant, Hierarchy::GetDepth, the
// hardpoint position queries, the CompoundInstance walkers, FindChild and ToggleIceCap.
//
// Implemented in Objects/Hierarchy.cpp. Engine instance handles are long (-1 = none).
//
// Retail: Common.dll.

#pragma once

#include "Exports.h"
#include "Csys.h"

struct CObject;

// 0x0630e660, ?GetRoot@@YAPAUCObject@@PBU1@@Z. Walks the engine parent chain
// from the object's own instance up to the top, then hands back the CObject registered
// against that root instance. An object with no instance (-1) is its own root.
COMMON_API CObject* __cdecl GetRoot(CObject const* obj);
// ?GetRoot@@YAJJ@Z (FUN_0630e6a0): the same walk on an engine instance; returns the topmost
// parent instance.
COMMON_API long __cdecl GetRoot(long inst);

COMMON_API bool __cdecl IsDescendant(long parentInst, long childInst);

namespace Hierarchy
{
    // 0x0630e6d0. Walks ChildInst up the Engine parent chain (vtable+0xd4) counting
    // hops until it reaches ParentInst (returns the hop count, 0 if already equal) or falls off
    // the chain at -1 (returns -1). Same parent-walk as IsDescendant, but counting instead of
    // just testing membership.
    COMMON_API int __cdecl GetDepth(long parentInst, long childInst);
}
COMMON_API bool __cdecl HardpointPosition(long instance, char const* hpName, Vector* outPos, Matrix* outOrient);
// retail: HardpointPositionA
COMMON_API bool __cdecl HardpointPositionLocal(long instance, char const* hpName, Vector* outPos, Matrix* outOrient);
COMMON_API void __cdecl CompoundInstanceAnalyze(long instance, void (__cdecl* callback)(long, void*), void* context);
COMMON_API int __cdecl CompoundInstanceCount(long instance);

// 0x063035c0, ?CompoundInstanceList@@YAXJPAHPAPAJ@Z. Writes the instance and
// every descendant into a freshly allocated array (raw operator new, Count * sizeof(long)),
// with the count in OutCount. The caller owns the array.
COMMON_API void __cdecl CompoundInstanceList(long instance, int* outCount, long** outArray);

// 0x06303720, ?CompoundInstanceFindFirstName@@YAJJPBD@Z. First instance in the
// compound (the root included) whose engine name matches Name case-insensitively, or -1.
COMMON_API long __cdecl CompoundInstanceFindFirstName(long instance, char const* name);

// 0x0630e750, ?FindChild@@YAJJPBD@Z. Depth-first search of Instance's engine
// children for the first one whose name matches Name (_stricmp, a null name reads as "");
// -1 if none. Called by CArchGroup::CArchGroup for its m_RootIndex.
COMMON_API long __cdecl FindChild(long instance, char const* name);

// 0x062a8920, ?ToggleIceCap@@YAX_N@Z (ordinal 2058). The retail body is a bare
// RET: the export survives, the feature it once toggled does not. Nothing in Common.dll,
// Server.dll or freelancer.exe imports or calls it.
COMMON_API void __cdecl ToggleIceCap(bool on);
