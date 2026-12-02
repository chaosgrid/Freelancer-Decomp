// The two control-interface calls declared in ThornControlCalls.h: SetReverb with the packet's
// four values, and SetFloorHeight with the stored height.
//
// Retail: Thorn.dll.

#include "ThornControlCalls.h"

void ThornSetReverbProperties(IReverbControl* control,
                              const ThornReverb4* properties)
{
    control->SetReverb(properties->environment, properties->volume,
                       properties->decay, properties->damping);
}

void ThornSetFloorHeight(ICompoundControl* control, const float* height)
{
    control->SetFloorHeight(*height);
}
