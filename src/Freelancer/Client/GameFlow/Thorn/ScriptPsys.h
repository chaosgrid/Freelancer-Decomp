// Thorn_Psys and Thorn_PlayerEnginePsys: the objects PSYS entities of a Thorn script are bound
// to. RTTI .?AUThorn_Psys@@ / .?AUThorn_PlayerEnginePsys@@.
//
// Retail: freelancer.exe, Client\GF\ScriptPsys.cpp.

#pragma once

// A Thorn_Psys (operator new(0xac) in FUN_0044e340, ctor FUN_00453d70, identity vtable
// 0x005cdc2c) plays one [m_VisEffect] through a LightsCamera particle holder (FLightsCameraParticles.h):
// Thorn starts it (IPSysControl slot 3), ticks it with the frame the entity sits at, and ends it;
// the room draw hands it the camera (identity slot 18, through FUN_0044f970).
// A Thorn_PlayerEnginePsys (operator new(0x70) in FUN_0044e3c0, ctor FUN_004540c0, identity
// vtable 0x005cde3c) drives the Gf ObjectShip's engine effects instead ("PlayerShipEngines").

#include "EngBase/IEngineInstance.h" // InstanceIndex / ArchetypeIndex
#include "Common/Csys.h"
#include "ThornComponent.h"
#include "Space/Effects/FLightsCameraParticles.h"

struct VisEffectArch;

struct CThornPsys : CThornComponent
{
    // FUN_00453d70 (thiscall, RET 0xc).
    CThornPsys(Csys const& scriptFrame, GFScript* inOwner, ThornEntitySnap const* desc);

    // FUN_00453e60 (thiscall, RET 4) -- the [m_VisEffect] named EffectName into +0x74, AddRef'd,
    // or an FDUMP. Caller: the spawn FUN_0044e340 with the entity's template.
    void BindVisEffect(char const* effectName);

    // ICompoundControl (0x005cdc58 / 0x005cdc5c)
    Genresult DACOM_API SetTransform(const Transform* transform12) override; // 11 LAB_00453f00
    Genresult DACOM_API GetTransform(Transform* outTransform12) override;    // 12 LAB_00453f60

    // IGeoTransformControl (0x005cdbcc..0x005cdbd8)
    Genresult DACOM_API SetPosition(const Vector* position) override;           // 3  LAB_00453ec0
    Genresult DACOM_API SetOrientation(const Matrix* orient9) override;         // 4  LAB_00453ee0
    Genresult DACOM_API GetPosition(Vector* outPosition) override;        // 5  LAB_00454770
    Genresult DACOM_API GetOrientation(Matrix* outOrient9) override;      // 6  LAB_00453f40

    // IPSysControl (0x005cdb48..0x005cdb58)
    Genresult DACOM_API Start() override;                                // 3  LAB_00453fb0
    Genresult DACOM_API StopEffect() override;                           // 4  LAB_00453fd0
    Genresult DACOM_API Tick(int deltaMs) override;                      // 5  LAB_00453ff0
    Genresult DACOM_API SetSparam(float value) override;                 // 6  LAB_00454070
    Genresult DACOM_API GetSparam(float* outValue) override;             // 7  LAB_004540a0

    // identity tail
    void Stop() override;                                                // 14 FUN_00453e30
    InstanceIndex GetEngineInstance() override;                                  // 17 FUN_00450870
    void DrawEffects(ICamera* camera) override;                          // 18 LAB_00453e50

private:
    FLightsCameraParticles m_Particles; // +0x6c the live effect and its m_VisEffect reference
    VisEffectArch* m_Vis;              // +0x74 the bound [m_VisEffect], own reference
    Csys m_Local;                       // +0x78 the entity frame Thorn set (no script-frame
                                      //       transform: position +0x78, orientation +0x84)
    float m_Sparam;                     // +0xa8
};

struct CThornPlayerEnginePsys : CThornComponent
{
    // FUN_004540c0 (thiscall, RET 0xc) -- base ctor, +0x6c = 0.
    CThornPlayerEnginePsys(Csys const& scriptFrame, GFScript* inOwner,
                           ThornEntitySnap const* desc);

    // IPSysControl (0x005cdd58..0x005cdd68; slot 5 stays LAB_00454190)
    Genresult DACOM_API Start() override;                                // 3  LAB_00454150
    Genresult DACOM_API StopEffect() override;                           // 4  LAB_00454170
    Genresult DACOM_API SetSparam(float value) override;                 // 6  LAB_004541a0
    Genresult DACOM_API GetSparam(float* outValue) override;             // 7  LAB_004541d0

    // identity tail
    void Stop() override;                                                // 14 LAB_00454130
    InstanceIndex GetEngineInstance() override;                                  // 17 LAB_00454140

private:
    float m_Sparam; // +0x6c
};
