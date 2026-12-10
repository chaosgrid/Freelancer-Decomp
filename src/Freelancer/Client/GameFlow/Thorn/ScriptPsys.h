// CThornPsys and CThornPlayerEnginePsys: the objects PSYS entities of a Thorn script are bound
// to.
//
// Retail: freelancer.exe, Client\GF\ScriptPsys.cpp.

#pragma once

// A CThornPsys plays one [VisEffect] through a LightsCamera particle holder
// (FLightsCameraParticles.h): Thorn starts it (Start), ticks it with the frame the entity sits
// at, and ends it; the room draw hands it the camera (DrawEffects, through
// GFScript::DrawEffects). A CThornPlayerEnginePsys drives the Gf CObjectShip's engine effects
// instead ("PlayerShipEngines").

#include "EngBase/IEngineInstance.h"
#include "Common/Csys.h"
#include "ThornComponent.h"
#include "Space/Effects/FLightsCameraParticles.h"

struct VisEffectArch;

struct CThornPsys : CThornComponent
{
    CThornPsys(Csys const& scriptFrame, GFScript* inOwner, ThornEntitySnap const* desc);

    // The [VisEffect] named effectName into m_Vis, AddRef'd, or an FDUMP. Caller:
    // GFScript::SpawnPsys with the entity's template.
    void BindVisEffect(char const* effectName);

    // ICompoundControl
    Genresult DACOM_API SetTransform(const Transform* transform12) override;
    Genresult DACOM_API GetTransform(Transform* outTransform12) override;

    // IGeoTransformControl
    Genresult DACOM_API SetPosition(const Vector* position) override;
    Genresult DACOM_API SetOrientation(const Matrix* orient9) override;
    Genresult DACOM_API GetPosition(Vector* outPosition) override;
    Genresult DACOM_API GetOrientation(Matrix* outOrient9) override;

    // IPSysControl
    Genresult DACOM_API Start() override;
    Genresult DACOM_API StopEffect() override;
    Genresult DACOM_API Tick(int deltaMs) override;
    Genresult DACOM_API SetSparam(float value) override;
    Genresult DACOM_API GetSparam(float* outValue) override;

    // CThornComponent
    void Stop() override;
    InstanceIndex GetEngineInstance() override;
    void DrawEffects(ICamera* camera) override;

private:
    FLightsCameraParticles m_Particles; // the live effect and its VisEffect reference
    VisEffectArch* m_Vis;              // the bound [VisEffect], own reference
    Csys m_Local;                       // the entity frame Thorn set (no script-frame transform)
    float m_Sparam;
};

struct CThornPlayerEnginePsys : CThornComponent
{
    // Base ctor, m_Sparam = 0.
    CThornPlayerEnginePsys(Csys const& scriptFrame, GFScript* inOwner,
                           ThornEntitySnap const* desc);

    // IPSysControl (Tick keeps the default)
    Genresult DACOM_API Start() override;
    Genresult DACOM_API StopEffect() override;
    Genresult DACOM_API SetSparam(float value) override;
    Genresult DACOM_API GetSparam(float* outValue) override;

    // CThornComponent
    void Stop() override;
    InstanceIndex GetEngineInstance() override;

private:
    float m_Sparam;
};
