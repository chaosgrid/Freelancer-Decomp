// Declarations of two small helpers that publish a value through a Thorn control interface: the
// four-word reverb packet and the stored floor height.
//
// Retail: Thorn.dll.

#pragma once

#include "Thorn/Controls.h"
#include "Thorn/Thorn.h"

// Passes the four values of the reverb packet to IReverbControl::SetReverb.
void ThornSetReverbProperties(IReverbControl* control,
                              const ThornReverb4* properties);

// Passes the stored floor height to ICompoundControl::SetFloorHeight.
void ThornSetFloorHeight(ICompoundControl* control, const float* height);
