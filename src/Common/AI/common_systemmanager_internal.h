// Helpers shared by common_systemmanager.cpp and common_sysmgr_gungroups.cpp, in namespace
// CmnSysMgr: the "watcher holds a live object" test and the watched-object accessor.
//
// Port-only: the helpers are retail inline code shared here to avoid repeating it.

#pragma once

#include "common_systemmanager.h" // BaseWatcher, Watchable, IObjRW, ObjRwFromWatchable

#include <cstdint>
#include <cstring>

namespace CmnSysMgr
{
    inline void WriteFloatAt(unsigned char* Dst, float Value)
    {
        std::memcpy(Dst, &Value, sizeof(float));
    }

    // The module-wide "watcher holds a live object" test: retail reads the watched pointer,
    // tests it for 0, subtracts 8 (the Watchable -> IObjRW downcast) and tests again, so the
    // literal 8 counts as empty as well.
    inline bool IsWatcherLive(BaseWatcher const& Watcher)
    {
        Watchable const* const Target = Watcher.target();
        return Target != nullptr && reinterpret_cast<std::uintptr_t>(Target) != 8;
    }

    // The object behind a watcher (W ? W - 8 : 0), or null. Callers
    // that dereference it without a test do so exactly where retail does.
    inline IObjRW* WatchedObject(BaseWatcher const& Watcher)
    {
        return ObjRwFromWatchable(const_cast<Watchable*>(Watcher.target()));
    }
}
