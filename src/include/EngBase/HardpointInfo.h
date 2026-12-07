// HardpointInfo, the 0x48-byte hardpoint record that EngBase fills and Common's hardpoint
// functions export, on its own so that Common/Hardpoint.h does not need all of EngBase.h.
//
// Retail: EngBase.dll and Common.dll, the hardpoint record.

#pragma once

#include "Math/Math3D.h" // Vector, Matrix

#include <cstddef>

// The 0x48-byte record of one hardpoint (IHardpoint::GetHardpoint / AddHardpoint;
// GetHardpoint, FUN_06626350, copies it out whole, 0x12 dwords). EngBase's create_archetype
// (LAB_06625e60) fills it from the archetype's Hardpoints folder: the joint type from the folder
// name, then the files "Position" and "Orientation", and for a non-fixed joint "Axis", "Min" and
// "Max"; ConnectHardpoints (LAB_06626690) builds an EngineJointBlock from two of them. Common's
// hardpoint functions (Common/Hardpoint.h) export it under this name.
// Retail size 0x48.
struct HardpointInfo
{
    unsigned long Type;   // +0x00  EngineJointType (only Fix, Pris, Rev are read)
    Vector Position;      // +0x04
    Matrix Orient;        // +0x10
    Vector Axis;          // +0x34  non-fixed joints only
    float Minimum;        // +0x40
    float Maximum;        // +0x44
};
