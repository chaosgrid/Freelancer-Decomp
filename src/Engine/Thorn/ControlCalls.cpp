// The two control-interface calls declared in ControlCalls.h: SetReverb with the packet's
// four values, and SetFloorHeight with the stored height.
//
// Retail: Thorn.dll.

#include "ControlCalls.h"

// Retail: 0x06f493a1
void ThornSetReverbProperties(IReverbControl* control,
                              const ThornReverb4* properties)
{
    control->SetReverb(properties->Environment, properties->Volume,
                       properties->Decay, properties->Damping);
}

// Retail: 0x06f49b45
void ThornSetFloorHeight(ICompoundControl* control, const float* height)
{
    control->SetFloorHeight(*height);
}
