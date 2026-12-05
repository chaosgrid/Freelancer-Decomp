// Thorn_Psys and Thorn_PlayerEnginePsys: the objects PSYS entities are bound to, playing a
// [m_VisEffect] or the player ship's engine effects. The classes are declared in ScriptPsys.h.
//
// Retail: freelancer.exe, Client\GF\ScriptPsys.cpp.

#include "ScriptPsys.h"

#include "Common/Graphics/AlchemyFloatForward.h"
#include "Alchemy/Alchemy.h"
#include "Common/INIReader.h" // StringAlloc
#include "DACOM/DACOM.h"
#include "GameFlow/ObjectShip.h"
#include "Common/Graphics/VisEffectArch.h"
#include "Port/BitCast.h"

#include <cstdint>
#include <cstring>

// Constants local to this file.
namespace
{
    char const* const g_ScriptPsysFile = "E:\\FL\\Scratch\\Source\\Client\\GF\\ScriptPsys.cpp";
} // namespace

// ---------------------------------------------------------------------------------------
// Thorn_Psys
// ---------------------------------------------------------------------------------------

// FUN_00453d70.
CThornPsys::CThornPsys(Csys const& scriptFrame, GFScript* inOwner, ThornEntitySnap const* desc)
    : CThornComponent(scriptFrame, inOwner, desc),
      m_Vis(nullptr),
      m_Sparam(0.0f)
{
    m_Particles.m_Effect = nullptr;
    m_Particles.m_Vis = nullptr;
    m_Local.m_Pos = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(m_Local.m_Orient);
}

// FUN_00453e60. FindVisEffectByNickname is FUN_0042dd20, VisEffectArch::AddRef FUN_0042e080. The
// StringAlloc'd copy is never freed, as retail.
void CThornPsys::BindVisEffect(char const* effectName)
{
    m_Vis = FindVisEffectByNickname(StringAlloc(effectName, false));
    if (m_Vis != nullptr)
    {
        m_Vis->AddRef();
        return;
    }
    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Thorn_Psys: Failed to find [VisEffect] %s.",
          g_ScriptPsysFile, 0x4c, effectName);
}

// LAB_00453f00. No script-frame transform.
Genresult DACOM_API CThornPsys::SetTransform(const Transform* transform12)
{
    m_Local.m_Pos = transform12->translation;
    m_Local.m_Orient = transform12->rotation;
    return GR_OK;
}

// LAB_00453f60.
Genresult DACOM_API CThornPsys::GetTransform(Transform* outTransform12)
{
    outTransform12->rotation = m_Local.m_Orient;
    outTransform12->translation = m_Local.m_Pos;
    return GR_OK;
}

// LAB_00453ec0.
Genresult DACOM_API CThornPsys::SetPosition(const Vector* position)
{
    m_Local.m_Pos = *position;
    return GR_OK;
}

// LAB_00453ee0.
Genresult DACOM_API CThornPsys::SetOrientation(const Matrix* orient9)
{
    m_Local.m_Orient = *orient9;
    return GR_OK;
}

// LAB_00454770.
Genresult DACOM_API CThornPsys::GetPosition(Vector* outPosition)
{
    *outPosition = m_Local.m_Pos;
    return GR_OK;
}

// LAB_00453f40.
Genresult DACOM_API CThornPsys::GetOrientation(Matrix* outOrient9)
{
    *outOrient9 = m_Local.m_Orient;
    return GR_OK;
}

// LAB_00453fb0. Particles.Create is FUN_00557360.
Genresult DACOM_API CThornPsys::Start()
{
    if (m_Vis != nullptr)
        m_Particles.Create(m_Vis);
    return GR_OK;
}

// LAB_00453fd0. Particles.Destroy is FUN_005574a0.
Genresult DACOM_API CThornPsys::StopEffect()
{
    m_Particles.Destroy();
    return GR_OK;
}

// LAB_00453ff0. 0.001 is the double DAT_005c75f8; Dt is stored as a float.
Genresult DACOM_API CThornPsys::Tick(int deltaMs)
{
    float const dt = (float)((double)deltaMs * 0.001);
    if (m_Particles.m_Effect == nullptr)
        return GR_OK;

    Transform xform;
    xform.rotation = m_Local.m_Orient;
    xform.translation = m_Local.m_Pos;
    m_Particles.m_Effect->SetTransform(1, &xform);
    // IFxEffect slots 7 / 8 take the float Dt through a pointer-sized argument.
    m_Particles.m_Effect->ComposeTransforms(BitCast<void*>(dt));
    m_Particles.m_Effect->Update(BitCast<void*>(dt));
    return GR_OK;
}

// LAB_00454070.
Genresult DACOM_API CThornPsys::SetSparam(float value)
{
    m_Sparam = value;
    if (m_Particles.m_Effect != nullptr)
        ForwardAlchemyEffectFloat(m_Particles.m_Effect, &IFxEffect::SetOuterTime, value);
    return GR_OK;
}

// LAB_004540a0.
Genresult DACOM_API CThornPsys::GetSparam(float* outValue)
{
    *outValue = m_Sparam;
    return GR_OK;
}

// FUN_00453e30. StopEffect is called through the vtable; Vis keeps its value after the release
// (FUN_0042e160).
void CThornPsys::Stop()
{
    static_cast<IPSysControl*>(this)->StopEffect();
    if (m_Vis != nullptr)
        m_Vis->Release();
}

// FUN_00450870.
InstanceIndex CThornPsys::GetEngineInstance()
{
    return (intptr_t)(-1);
}

// LAB_00453e50 -- FUN_005574d0 on +0x6c.
void CThornPsys::DrawEffects(ICamera* camera)
{
    m_Particles.Draw(camera);
}

// ---------------------------------------------------------------------------------------
// Thorn_PlayerEnginePsys
// ---------------------------------------------------------------------------------------

// FUN_004540c0.
CThornPlayerEnginePsys::CThornPlayerEnginePsys(Csys const& scriptFrame, GFScript* inOwner,
                                               ThornEntitySnap const* desc)
    : CThornComponent(scriptFrame, inOwner, desc),
      m_Sparam(0.0f)
{
}

// LAB_00454150. GFObjectShip is FUN_00446be0, StartEngineEffects FUN_00447d70.
Genresult DACOM_API CThornPlayerEnginePsys::Start()
{
    CObjectShip* const ship = GFObjectShip();
    if (ship != nullptr)
        ship->StartEngineEffects();
    return GR_OK;
}

// LAB_00454170. StopEngineEffects is FUN_00447f00.
Genresult DACOM_API CThornPlayerEnginePsys::StopEffect()
{
    CObjectShip* const ship = GFObjectShip();
    if (ship != nullptr)
        ship->StopEngineEffects();
    return GR_OK;
}

// LAB_004541a0. SetEngineSparam is FUN_00447f50.
Genresult DACOM_API CThornPlayerEnginePsys::SetSparam(float value)
{
    m_Sparam = value;
    CObjectShip* const ship = GFObjectShip();
    if (ship != nullptr)
        ship->SetEngineSparam(value);
    return GR_OK;
}

// LAB_004541d0.
Genresult DACOM_API CThornPlayerEnginePsys::GetSparam(float* outValue)
{
    *outValue = m_Sparam;
    return GR_OK;
}

// LAB_00454130 -- the psys facet's slot 4 through its vtable.
void CThornPlayerEnginePsys::Stop()
{
    static_cast<IPSysControl*>(this)->StopEffect();
}

// LAB_00454140 -- answers 0xfffffff9, the "not implemented" code, not -1.
InstanceIndex CThornPlayerEnginePsys::GetEngineInstance()
{
    return (intptr_t)THORN_SLOT_NOT_IMPLEMENTED;
}
