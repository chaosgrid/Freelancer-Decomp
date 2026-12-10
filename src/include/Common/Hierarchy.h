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

// Walks the engine parent chain from the object's own instance up to the top, then hands
// back the CObject registered against that root instance. An object with no instance (-1) is
// its own root.
COMMON_API CObject* __cdecl GetRoot(CObject const* obj);
// The same walk on an engine instance; returns the topmost parent instance.
COMMON_API long __cdecl GetRoot(long inst);

COMMON_API bool __cdecl IsDescendant(long parentInst, long childInst);

namespace Hierarchy
{
    // Walks childInst up the engine parent chain counting
    // hops until it reaches parentInst (returns the hop count, 0 if already equal) or falls off
    // the chain at -1 (returns -1). Same parent-walk as IsDescendant, but counting instead of
    // just testing membership.
    COMMON_API int __cdecl GetDepth(long parentInst, long childInst);
}
COMMON_API bool __cdecl HardpointPosition(long instance, char const* hpName, Vector* outPos, Matrix* outOrient);
// retail: HardpointPositionA
COMMON_API bool __cdecl HardpointPositionLocal(long instance, char const* hpName, Vector* outPos, Matrix* outOrient);
COMMON_API void __cdecl CompoundInstanceAnalyze(long instance, void (__cdecl* callback)(long, void*), void* context);
COMMON_API int __cdecl CompoundInstanceCount(long instance);

// Writes the instance and every descendant into a freshly allocated array (raw operator new,
// count * sizeof(long)), with the count in outCount. The caller owns the array.
COMMON_API void __cdecl CompoundInstanceList(long instance, int* outCount, long** outArray);

// First instance in the compound (the root included) whose engine name matches name
// case-insensitively, or -1.
COMMON_API long __cdecl CompoundInstanceFindFirstName(long instance, char const* name);

// Depth-first search of instance's engine children for the first one whose name matches name
// (_stricmp, a null name reads as ""); -1 if none. Called by the ArchGroup constructor for
// its m_RootIndex.
COMMON_API long __cdecl FindChild(long instance, char const* name);

// Does nothing; the original body is empty. Nothing in Common.dll, Server.dll or
// freelancer.exe imports or calls it.
COMMON_API void __cdecl ToggleIceCap(bool on);
