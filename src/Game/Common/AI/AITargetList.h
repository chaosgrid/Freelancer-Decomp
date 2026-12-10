// The AI hostile-candidate target list of Common.dll: the list of AITarget records the AI picks
// its next enemy from, with its vector mechanics.
//
// The owner is always the SystemManagerTimerTable of a SystemManager.
//
// Retail: Common.dll.

#pragma once

#include "Common/Exports.h"
#include "Common/AISteer.h"
#include "Common/IObjInspectImpl.h"
// SystemManagerTimerTable and AITargetVector. SystemManager.h does not include this header,
// so the dependency runs one way only.
#include "Common/SystemManager.h"

#include <cstddef>

// ============================================================================
// The AI "hostile candidate" target list. The list is the table's std::vector<AITarget>
// (m_Targets), which BuildAITargetList fills and returns.
// ============================================================================

// The byte stride of one AITarget record in the raw copies and allocations of the list.
inline constexpr std::size_t g_ElemStride = 0x88;

// ----------------------------------------------------------------------------
// The owner's timer table; its fields (m_Owner, m_ScannerEquipID, m_Targets, m_Built,
// m_KeepCache) are declared on SystemManagerTimerTable in SystemManager.h.
// ----------------------------------------------------------------------------
using AITargetList = SystemManagerTimerTable;

// Returns the AITargetList of a SystemManager.
AITargetList* GetAITargetList(SystemManager* sys);

// ----------------------------------------------------------------------------
// Vector mechanics
// ----------------------------------------------------------------------------

// Element-wise copy of [srcBegin, srcEnd) into destBegin at the g_ElemStride stride.
void CopyElemRange(void const* srcBegin, void const* srcEnd, void* destBegin);

// The vector's destroy-a-range step; it does nothing for AITarget. Kept so both call sites
// (ClearAITargetVector and the reallocation in BuildAITargetList) stay visible.
void DestroyAITargetRange(AITargetVector* self, AITarget* first, AITarget* last);

// The `erase(begin(), end())` at the start of BuildAITargetList: DestroyAITargetRange, then
// `End = Begin`.
void ClearAITargetVector(AITargetVector* self);

// ----------------------------------------------------------------------------
// The three methods of AITargetList (BuildAITargetList, GetClosestTrailingShipDistance,
// FindClosestHostileTarget) are declared on SystemManagerTimerTable in SystemManager.h.
// ----------------------------------------------------------------------------

