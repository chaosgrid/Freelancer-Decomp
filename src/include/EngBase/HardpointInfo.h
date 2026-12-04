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
struct HardpointInfo
{
    unsigned long type;   // +0x00  EngineJointType (only Fix, Pris, Rev are read)
    Vector position;      // +0x04
    Matrix orient;        // +0x10
    Vector axis;          // +0x34  non-fixed joints only
    float minimum;        // +0x40
    float maximum;        // +0x44
};
static_assert(offsetof(HardpointInfo, position) == 0x04, "hardpoint position at +0x04");
static_assert(offsetof(HardpointInfo, orient) == 0x10, "hardpoint orientation at +0x10");
static_assert(offsetof(HardpointInfo, axis) == 0x34, "hardpoint joint axis at +0x34");
static_assert(offsetof(HardpointInfo, minimum) == 0x40, "hardpoint minimum at +0x40");
static_assert(sizeof(HardpointInfo) == 0x48, "the hardpoint record is 0x48 bytes");
