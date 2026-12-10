// FLightsCameraParticles, the holder of an Alchemy particle effect: the two words (visual
// effect archetype and effect) that the Thorn_Psys script object and the engine effects of a
// Gf ship keep. Its three functions are the whole interface.
//
// Retail: freelancer.exe, Client\supt\LightsCamera.cpp.

#pragma once

struct VisEffectArch;
struct ICamera;
struct IFxEffect;

struct FLightsCameraParticles
{
    // Without DALib::g_Alchemy: false, nothing touched. Otherwise inVis is kept and AddRef'd,
    // an "FxNode" is created through DALib::g_Dacom, DALib::g_FxEffectLibrary's CreateEffect
    // builds the effect for the arch's EffectCRC into m_Effect, and the node is attached under
    // Alchemy's root node. Any failure FDUMPs "ParticleEffect could not create Alchemy effect"
    // and drops the arch again. The node reference is released on both paths. True only on
    // success.
    bool Create(VisEffectArch* inVis);

    // With an effect: DestroyNodes(7), Release, m_Effect = null, and m_Vis released and
    // cleared. Without one, nothing.
    void Destroy();

    // With an effect and both the GAME_OPT_EFFECTS_GROUP and GAME_OPT_PARTICLES game options
    // on: the effect's GetTransform, then its GetBoundingSphere; when that succeeds and the
    // sphere is in camera's view (MiscUtilSphereInView), the effect draws with camera.
    void Draw(ICamera* camera);

    IFxEffect* GetEffect() const { return m_Effect; }
    // Both words zeroed; nothing is released.
    void Clear()
    {
        m_Effect = nullptr;
        m_Vis = nullptr;
    }

private:
    IFxEffect* m_Effect;
    VisEffectArch* m_Vis;
};
