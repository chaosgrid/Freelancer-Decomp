// Declarations of two small helpers that publish a value through a Thorn control interface: the
// four-word reverb packet and the stored floor height.
//
// Retail: Thorn.dll.

#pragma once

#include "thorn_controls.h"
#include "thorn_iface.h"

// Retail 06f493a1: publish the captured four-word packet through slot 3.
void ThornSetReverbProperties(IReverbControl* Control,
                              const FThornReverb4* Properties);

// Retail 06f49b45: raw stored-height publication through slot 5.
void ThornSetFloorHeight(ICompoundControl* Control, const float* Height);
