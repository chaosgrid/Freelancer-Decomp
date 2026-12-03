// Helpers shared by the Equipment translation units (namespace CmnCequip); internal to
// Common.dll, not part of the exported interface.
//
// The functions are defined in Equip.cpp. Retail calls the IEngine slots directly at
// every site, with no validity or null wrappers.

#pragma once

#include "Common/Equip.h"
#include "Common/Object.h"
#include "DALib/DALib.h"            // DALib::g_Engine
#include "EngBase/EngBase.h"        // EngineJointBlock
#include "DACOM/CallDacomStricmp.h"

namespace CmnCequip
{
    const char g_CAttachedEquipSource[] = "E:\\FL\\Scratch\\Source\\Common\\CAttachedEquip.cpp";
    const unsigned ATTACHED_EQUIP_MASK = 0x1fe0;
    const long INVALID_ENGINE_INSTANCE = -1;

    // IEngine+0xc4 for an instance id (retail never tests the result for null where it reads it).
    inline EngineJointBlock const* InstanceRelative(long instance)
    {
        return DALib::g_Engine->GetInstanceRelative(instance);
    }
}
