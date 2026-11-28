// The two control-interface calls declared in ThornControlCalls.h: SetReverb with the packet's
// four values, and SetFloorHeight with the stored height.
//
// Retail: Thorn.dll.

#include "ThornControlCalls.h"

void ThornSetReverbProperties(IReverbControl* Control,
                              const FThornReverb4* Properties)
{
    Control->SetReverb(Properties->Environment, Properties->Volume,
                       Properties->Decay, Properties->Damping);
}

void ThornSetFloorHeight(ICompoundControl* Control, const float* Height)
{
    Control->SetFloorHeight(*Height);
}
