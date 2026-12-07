// The two control-interface calls declared in ControlCalls.h: SetReverb with the packet's
// four values, and SetFloorHeight with the stored height.
//
// Retail: Thorn.dll.

#include "ControlCalls.h"

void ThornSetReverbProperties(IReverbControl* control,
                              const ThornReverb4* properties)
{
    control->SetReverb(properties->Environment, properties->Volume,
                       properties->Decay, properties->Damping);
}

void ThornSetFloorHeight(ICompoundControl* control, const float* height)
{
    control->SetFloorHeight(*height);
}
