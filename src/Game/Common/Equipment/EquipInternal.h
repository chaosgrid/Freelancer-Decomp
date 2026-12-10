// Helpers shared by the Equipment translation units (namespace CmnCequip); internal to
// Common.dll, not part of the exported interface.
//
// The original calls the IEngine methods directly at every site, with no validity or null
// wrappers.

#pragma once

#include "Common/Equip.h"
#include "Common/Object.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "DACOM/CallDacomStricmp.h"

namespace CmnCequip
{
    const char g_CAttachedEquipSource[] = "E:\\FL\\Scratch\\Source\\Common\\CAttachedEquip.cpp";
    const unsigned ATTACHED_EQUIP_MASK = 0x1fe0;
    const long INVALID_ENGINE_INSTANCE = -1;

    // IEngine::GetInstanceRelative for an instance id (the result is never tested for null
    // where it is read).
    inline EngineJointBlock const* InstanceRelative(long instance)
    {
        return DALib::g_Engine->GetInstanceRelative(instance);
    }
}
