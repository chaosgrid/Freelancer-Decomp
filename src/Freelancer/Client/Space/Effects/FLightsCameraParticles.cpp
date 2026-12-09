// Creation, destruction and camera-relative drawing of the Alchemy particle effect that a
// LightsCamera holder keeps.
//
// The holder is described in FLightsCameraParticles.h.
//
// Retail: freelancer.exe, Client\supt\LightsCamera.cpp.

#include "FLightsCameraParticles.h"

#include "DALib/DALib.h"
#include "Alchemy/Alchemy.h"
#include "DACOM/DACOM.h"
#include "Core/GameOptions.h"
#include "Common/MiscUtil.h"
#include "Common/Graphics/VisEffectArch.h"

// Constants local to this file.
namespace
{
    char const* const g_LightsCameraFile = "E:\\FL\\Scratch\\Source\\Client\\supt\\LightsCamera.cpp";
} // namespace

// Types and helpers local to this file.
namespace
{
    // What the effect's GetBoundingSphere writes: the centre, then the radius.
    struct BoundingSphere
    {
        Vector Center;
        float Radius;
    };
} // namespace

// Retail: 0x00557360
bool FLightsCameraParticles::Create(VisEffectArch* inVis)
{
    if (DALib::g_Alchemy == nullptr)
        return false;

    bool created = false;
    m_Vis = inVis;
    m_Vis->AddRef();

    IDAComponent* node = nullptr;
    ComponentDesc desc = {8, "FxNode"};
    bool failed = true;
    if (DALib::g_Dacom->CreateInstance(&desc, reinterpret_cast<void**>(&node)) == GR_OK)
    {
        if (DALib::g_FxEffectLibrary->CreateEffect(node, reinterpret_cast<void*>(m_Vis->EffectCRC),
                                                 &m_Effect) == GR_OK)
        {
            IDAComponent* root = nullptr;
            DALib::g_Alchemy->GetRootNode(&root);
            DALib::g_Alchemy->AttachNode(root, node);
            root->Release();
            created = true;
            failed = false;
        }
    }
    if (failed)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: ParticleEffect could not create Alchemy effect (%s)\n",
              g_LightsCameraFile, 0x215, m_Vis->Nickname);
        m_Vis->Release();
        m_Vis = nullptr;
    }
    if (node != nullptr)
        static_cast<IDAComponent*>(node)->Release();
    return created;
}

// No null test of Vis.
// Retail: 0x005574a0
void FLightsCameraParticles::Destroy()
{
    if (m_Effect == nullptr)
        return;
    m_Effect->DestroyNodes(reinterpret_cast<void*>(7));
    static_cast<IDAComponent*>(m_Effect)->Release();
    m_Effect = nullptr;
    m_Vis->Release();
    m_Vis = nullptr;
}

// Retail keeps the transform pointer and the sphere in one stack block; the
// transform pointer is not read.
// Retail: 0x005574d0
void FLightsCameraParticles::Draw(ICamera* camera)
{
    if (m_Effect == nullptr)
        return;
    if (GetGameOption(GAME_OPT_EFFECTS_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_PARTICLES) == 0)
        return;

    Transform* xform;
    m_Effect->GetTransform(0, &xform);
    BoundingSphere sphere;
    if (m_Effect->GetBoundingSphere(&sphere) < 0)
        return;
    if (!MiscUtilSphereInView(camera, &sphere.Center, sphere.Radius))
        return;
    m_Effect->Draw(camera);
}
