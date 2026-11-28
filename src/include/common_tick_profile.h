// Physics tick profiling counters, disabled unless FREELANCER_ENABLE_TICK_PROFILE is set.
//
// Measures QPC ticks per section (simulate, prepare, contacts, ...) summed across the substeps of
// one client physics block. Shared by the client and Common / IVP.
//
// Port-only: diagnostics; retail has no profiler.

#pragma once

#include "common_exports.h"
#include <stdint.h>

// Shared switch for the client and Common/IVP. Disabled unless explicitly enabled.
#ifndef FREELANCER_ENABLE_TICK_PROFILE
#define FREELANCER_ENABLE_TICK_PROFILE 0
#endif

// Port-only physics diagnostics.
// QPC ticks, inclusive and summed across all substeps of one client physics block.
enum class EPhysicsTickSection
{
    Simulate,
    PsiPrepare,
    SimUnits,
    CommitHulls,
    Contacts,
    SyncObjects,
    Count
};

struct FPhysicsTickProfile
{
    int64_t Ticks[static_cast<int>(EPhysicsTickSection::Count)] = {};
};

namespace PhySys
{
    // Diagnostic extension to the port's export surface, absent in retail.
    // Borrowed on this thread only; caller restores the previous sink before destruction.
    COMMON_API FPhysicsTickProfile* __cdecl SetTickProfile(FPhysicsTickProfile* Profile);
}
