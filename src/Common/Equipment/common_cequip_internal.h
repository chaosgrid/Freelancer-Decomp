// Helpers shared by the Equipment translation units (namespace CmnCequip); internal to
// Common.dll, not part of the exported interface.
//
// The functions are defined in common_cequip.cpp. Retail calls the IEngine slots directly at
// every site, with no validity or null wrappers.

#pragma once

#include "common_cequip.h"
#include "common_cobject.h"   // CEqObj
#include "common_goods.h"     // BaseWatcher (WatchedTarget)
#include "DALib.h"            // DALib::g_Engine, FEngineJointBlock
#include "Core/common_dacom_stricmp.h"

namespace CmnCequip
{
    const char kCAttachedEquipSource[] = "E:\\FL\\Scratch\\Source\\Common\\CAttachedEquip.cpp";
    const unsigned kAttachedEquipMask = 0x1fe0u;
    const long kInvalidEngineInstance = -1;

    void* WatchedTarget(BaseWatcher const& Watcher);

    // IEngine+0xc4 for an instance id (retail never tests the result for null where it reads it).
    inline FEngineJointBlock const* InstanceRelative(long Instance)
    {
        return DALib::g_Engine->GetInstanceRelative(Instance);
    }
}
