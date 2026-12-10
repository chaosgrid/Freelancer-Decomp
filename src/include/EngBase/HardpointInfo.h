// HardpointInfo, the hardpoint record that EngBase fills and Common's hardpoint
// functions export, on its own so that Common/Hardpoint.h does not need all of EngBase.h.
//
// Retail: EngBase.dll and Common.dll, the hardpoint record.

#pragma once

#include "Math/Math3D.h"

#include <cstddef>

// The record of one hardpoint (IHardpoint::GetHardpoint / AddHardpoint; GetHardpoint copies it
// out whole). EngBase's CreateArchetype fills it from the archetype's Hardpoints folder: the
// joint type from the folder name, then the files "Position" and "Orientation", and for a
// non-fixed joint "Axis", "Min" and "Max"; ConnectHardpoints builds an EngineJointBlock from two
// of them. Common's hardpoint functions (Common/Hardpoint.h) export it under this name.
struct HardpointInfo
{
    // EngineJointType (only JOINT_TYPE_FIX, JOINT_TYPE_PRIS and JOINT_TYPE_REV are read)
    unsigned long Type;
    Vector Position;
    Matrix Orient;
    Vector Axis;          // non-fixed joints only
    float Minimum;
    float Maximum;
};
