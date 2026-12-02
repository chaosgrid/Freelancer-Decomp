// The AI hostile-candidate target list of Common.dll: the list of AITarget records the AI picks
// its next enemy from, with its vector mechanics.
//
// The owner is always SystemManager+0x34 (SystemManagerTimerTable). The address ranges are
// below the includes.
//
// Retail: Common.dll (062e7580..062e8400, 062ed0d0..062ed460).

#pragma once

#include "../../include/common_exports.h"
#include "../../include/common_aisteer.h"        // AITarget (the 0x88-byte AI-target cache record)
#include "../../include/common_iface.h"          // IObjInspect
#include "../../include/common_systemmanager.h"  // SystemManagerTimerTable / AITargetVector -- this
                                   // cluster's container IS that struct (see below).
                                   // common_systemmanager.h stays independent of THIS
                                   // header, so the dependency runs one way only.

#include <cstddef>

// ============================================================================
// The AI "hostile candidate" target list -- address range 0x062e7580-0x062e8400
// plus its vector mechanics at 0x062ed0d0-0x062ed460.
//
// The owner is always SystemManager+0x34 (SystemManagerTimerTable): all 8 call sites of
// FUN_062e7580 reach it as `<SystemManager> + 0x34`, e.g. LargeShipBehavior
// `MOV ECX,[EBX+0x24]; ADD ECX,0x34` (.text:062d01be), and the export
// IBehaviorManager::get_closest_trailing_ship (0x062d4a30) is
// `MOV ECX,[ECX+8]; ADD ECX,0x34; JMP FUN_062e7820`.
//
// The list is an MSVC-7 `std::vector<AITarget>` at the table's +0x0C (built empty by the
// table ctor FUN_062e6af0). FUN_062e7580 returns a pointer to that vector (`LEA EAX,[ESI+0xc]`
// at 0x062e77cb); callers read `[EAX+4]` / `[EAX+8]` as begin / end.
//
// Ghidra's local_9c in FUN_062e7580 is get_scanlist's out-parameter (`LEA EAX,[ESP+0x18];
// PUSH EAX; CALL [EDX+0x104]` at 0x062e766e), so `[ECX+0x800]` is ScanList::Count.
// ============================================================================

// sizeof(AITarget) == 0x88. Kept as a named constant because retail's own
// pointer arithmetic is written in raw bytes throughout this cluster.
inline constexpr std::size_t g_ElemStride = 0x88;

// ----------------------------------------------------------------------------
// The object at SystemManager+0x34; its fields (Owner, m_ScannerEquipID, Targets, m_Built,
// m_KeepCache) are declared on SystemManagerTimerTable in common_systemmanager.h.
// ----------------------------------------------------------------------------
using AITargetList = SystemManagerTimerTable;

// The SystemManager+0x34 accessor every call site spells out by hand.
AITargetList* GetAITargetList(SystemManager* sys);

// ----------------------------------------------------------------------------
// Vector mechanics
// ----------------------------------------------------------------------------

// FUN_062ed0d0, thiscall(this=the vector).
// `(End - Begin) / 0x88`, i.e. size(), with retail's null-Begin early-out.
// The IMUL-by-0x78787879/SAR-6/sign-correct sequence is the standard MSVC
// signed-divide-by-0x88 reciprocal idiom.
unsigned ElemVectorSize(void const* vectorHeader);

// FUN_062ed100, __stdcall, 3 stack args
// (RET 0xc). Element-wise `rep movsd` copy of [SrcBegin, SrcEnd) into
// DestBegin at the 0x88 stride.
void CopyElemRange(void const* srcBegin, void const* srcEnd, void* destBegin);

// The destroy-a-range helper at 0x0628f050 (ICF-labelled `JustifyNode::Execute`).
// thiscall(this=the vector) plus (First, Last); an empty loop for AITarget. Kept so both
// call sites (the inlined erase(begin(),end()) and the post-reallocation cleanup) stay
// visible.
void DestroyAITargetRange(AITargetVector* self, AITarget* first, AITarget* last);

// The inlined `erase(begin(), end())` at the head of FUN_062e7580
// (0x062e7597-0x062e75d0): a `rep movsd` shift loop whose source is seeded
// from End instead of Begin and therefore never runs, then
// DestroyAITargetRange, then `End = Begin`.
void ClearAITargetVector(AITargetVector* self);

// ----------------------------------------------------------------------------
// The three real methods on AITargetList
// ----------------------------------------------------------------------------

