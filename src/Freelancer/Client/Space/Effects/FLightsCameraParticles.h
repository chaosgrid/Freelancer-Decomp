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
    // FUN_00557360 (thiscall, RET 4). Without DALib::g_Alchemy: false, nothing touched. Otherwise
    // Vis is kept and AddRef'd (FUN_0042e080), an "FxNode" is created through DALib::g_Dacom
    // (ComponentDesc size 8), DALib::g_FxEffectLibrary slot 6 builds the effect for Vis's effect_crc
    // into Effect, and the node is attached under Alchemy's root (slots 25 / 20). Any failure
    // FDUMPs "ParticleEffect could not create Alchemy effect" and drops Vis again. The node
    // reference is released on both paths. True only on success.
    bool Create(VisEffectArch* inVis);

    // FUN_005574a0 (thiscall). With an effect: its slot 13 with 7, Release, Effect = 0, and
    // Vis released (FUN_0042e160) and cleared. Without one, nothing.
    void Destroy();

    // FUN_005574d0 (thiscall, RET 4). With an effect and both the EFFECTS (0x25) and PARTICLES
    // (0x26) game options on: the effect's slot 4 (0, &scratch), then slot 15 its bounding
    // sphere; when that succeeds and the sphere is in Camera's view (FUN_0041c8d0), slot 9 draws
    // it with Camera.
    void Draw(ICamera* camera);

    IFxEffect* GetEffect() const { return m_Effect; }
    // Both words zeroed; nothing is released.
    void Clear()
    {
        m_Effect = nullptr;
        m_Vis = nullptr;
    }

private:
    IFxEffect* m_Effect;   // +0x00
    VisEffectArch* m_Vis; // +0x04
};
