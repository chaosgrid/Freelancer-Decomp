// Helpers shared by common_systemmanager.cpp and common_sysmgr_gungroups.cpp, in namespace
// CmnSysMgr: the "watcher holds a live object" test and the watched-object accessor.
//
// Port-only: the helpers are retail inline code shared here to avoid repeating it.

#pragma once

#include "Common/SystemManager.h" // BaseWatcher, Watchable, IObjRW, ObjRwFromWatchable

#include <cstdint>

namespace CmnSysMgr
{
    // The module-wide "watcher holds a live object" test: retail reads the watched pointer,
    // tests it for 0, subtracts 8 (the Watchable -> IObjRW downcast) and tests again, so the
    // literal 8 counts as empty as well.
    inline bool IsWatcherLive(BaseWatcher const& watcher)
    {
        CWatchable const* const target = watcher.Target();
        return target != nullptr && reinterpret_cast<std::uintptr_t>(target) != 8;
    }
}
