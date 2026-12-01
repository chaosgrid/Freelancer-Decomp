// Creation, destruction and camera-relative drawing of the Alchemy particle effect that a
// LightsCamera holder keeps.
//
// The holder is described in lights_camera.h.
//
// Retail: freelancer.exe, Client\supt\LightsCamera.cpp.

#include "Space/Effects/lights_camera.h"

#include "DALib.h"
#include "alchemy.h"
#include "dacom.h"
#include "Core/game_options.h"
#include "Common/misc_util.h"
#include "Common/Graphics/vis_effect_arch.h"

namespace
{
    char const* const GLightsCameraFile = "E:\\FL\\Scratch\\Source\\Client\\supt\\LightsCamera.cpp";
}

// FUN_00557360.
bool FLightsCameraParticles::Create(FVisEffectArch* InVis)
{
    if (DALib::g_Alchemy == nullptr)
        return false;

    bool bCreated = false;
    Vis = InVis;
    Vis->AddRef();

    IDAComponent* Node = nullptr;
    AGGDESC Desc = {8, "FxNode"};
    bool bFailed = true;
    if (DALib::g_Dacom->CreateInstance(&Desc, reinterpret_cast<void**>(&Node)) == GR_OK)
    {
        if (DALib::g_FxEffectLibrary->CreateEffect(Node, reinterpret_cast<void*>(Vis->EffectCrc),
                                                 &Effect) == GR_OK)
        {
            IDAComponent* Root = nullptr;
            DALib::g_Alchemy->GetRootNode(&Root);
            DALib::g_Alchemy->AttachNode(Root, Node);
            Root->Release();
            bCreated = true;
            bFailed = false;
        }
    }
    if (bFailed)
    {
        FDUMP(kFdumpError, "%s(%d) : *** ERROR: ParticleEffect could not create Alchemy effect (%s)\n",
              GLightsCameraFile, 0x215, Vis->Nickname);
        Vis->Release();
        Vis = nullptr;
    }
    if (Node != nullptr)
        static_cast<IDAComponent*>(Node)->Release();
    return bCreated;
}

// FUN_005574a0. No null test of Vis.
void FLightsCameraParticles::Destroy()
{
    if (Effect == nullptr)
        return;
    Effect->DestroyNodes(reinterpret_cast<void*>(7));
    static_cast<IDAComponent*>(Effect)->Release();
    Effect = nullptr;
    Vis->Release();
    Vis = nullptr;
}

// FUN_005574d0. The 0x14-byte stack block is shared by slots 4 and 15 as in retail: the centre
// at Scratch[1..3], the radius at Scratch[4].
void FLightsCameraParticles::Draw(ICamera* Camera)
{
    if (Effect == nullptr)
        return;
    if (GetGameOption(kGameOptEffectsGroup) == 0)
        return;
    if (GetGameOption(kGameOptParticles) == 0)
        return;

    float Scratch[5];
    Effect->GetTransform(0, reinterpret_cast<Transform**>(&Scratch[0]));
    if (Effect->GetBoundingSphere(&Scratch[1]) < 0)
        return;
    if (!MiscUtilSphereInView(Camera, reinterpret_cast<Vector const*>(&Scratch[1]), Scratch[4]))
        return;
    Effect->Draw(Camera);
}
