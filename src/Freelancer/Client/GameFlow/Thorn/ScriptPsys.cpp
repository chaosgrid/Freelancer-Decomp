// CThornPsys and CThornPlayerEnginePsys: the objects PSYS entities are bound to, playing a
// [VisEffect] or the player ship's engine effects. The classes are declared in ScriptPsys.h.
//
// Retail: freelancer.exe, Client\GF\ScriptPsys.cpp.

#include "ScriptPsys.h"

#include "Common/Graphics/AlchemyFloatForward.h"
#include "Alchemy/Alchemy.h"
#include "Common/INIReader.h"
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
// CThornPsys
// ---------------------------------------------------------------------------------------

// Retail: 0x00453d70
CThornPsys::CThornPsys(Csys const& scriptFrame, GFScript* inOwner, ThornEntitySnap const* desc)
    : CThornComponent(scriptFrame, inOwner, desc),
      m_Vis(nullptr),
      m_Sparam(0.0f)
{
    m_Particles.Clear();
    m_Local.Pos = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(m_Local.Orient);
}

// The StringAlloc'd copy is never freed, as in the original.
// Retail: 0x00453e60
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

// No script-frame transform.
// Retail: 0x00453f00
Genresult DACOM_API CThornPsys::SetTransform(const Transform* transform12)
{
    m_Local.Pos = transform12->translation;
    m_Local.Orient = transform12->rotation;
    return GR_OK;
}

// Retail: 0x00453f60
Genresult DACOM_API CThornPsys::GetTransform(Transform* outTransform12)
{
    outTransform12->rotation = m_Local.Orient;
    outTransform12->translation = m_Local.Pos;
    return GR_OK;
}

// Retail: 0x00453ec0
Genresult DACOM_API CThornPsys::SetPosition(const Vector* position)
{
    m_Local.Pos = *position;
    return GR_OK;
}

// Retail: 0x00453ee0
Genresult DACOM_API CThornPsys::SetOrientation(const Matrix* orient9)
{
    m_Local.Orient = *orient9;
    return GR_OK;
}

// Retail: 0x00454770
Genresult DACOM_API CThornPsys::GetPosition(Vector* outPosition)
{
    *outPosition = m_Local.Pos;
    return GR_OK;
}

// Retail: 0x00453f40
Genresult DACOM_API CThornPsys::GetOrientation(Matrix* outOrient9)
{
    *outOrient9 = m_Local.Orient;
    return GR_OK;
}

// Retail: 0x00453fb0
Genresult DACOM_API CThornPsys::Start()
{
    if (m_Vis != nullptr)
        m_Particles.Create(m_Vis);
    return GR_OK;
}

// Retail: 0x00453fd0
Genresult DACOM_API CThornPsys::StopEffect()
{
    m_Particles.Destroy();
    return GR_OK;
}

// The step is computed in double and stored as a float.
// Retail: 0x00453ff0
Genresult DACOM_API CThornPsys::Tick(int deltaMs)
{
    float const dt = (float)((double)deltaMs * 0.001);
    if (m_Particles.GetEffect() == nullptr)
        return GR_OK;

    Transform xform;
    xform.rotation = m_Local.Orient;
    xform.translation = m_Local.Pos;
    m_Particles.GetEffect()->SetTransform(1, &xform);
    // ComposeTransforms and Update take the float dt through a pointer-sized argument.
    m_Particles.GetEffect()->ComposeTransforms(BitCast<void*>(dt));
    m_Particles.GetEffect()->Update(BitCast<void*>(dt));
    return GR_OK;
}

// Retail: 0x00454070
Genresult DACOM_API CThornPsys::SetSparam(float value)
{
    m_Sparam = value;
    if (m_Particles.GetEffect() != nullptr)
        ForwardAlchemyEffectFloat(m_Particles.GetEffect(), &IFxEffect::SetOuterTime, value);
    return GR_OK;
}

// Retail: 0x004540a0
Genresult DACOM_API CThornPsys::GetSparam(float* outValue)
{
    *outValue = m_Sparam;
    return GR_OK;
}

// StopEffect is called virtually; m_Vis keeps its value after the release.
// Retail: 0x00453e30
void CThornPsys::Stop()
{
    static_cast<IPSysControl*>(this)->StopEffect();
    if (m_Vis != nullptr)
        m_Vis->Release();
}

// Retail: 0x00450870
InstanceIndex CThornPsys::GetEngineInstance()
{
    return (intptr_t)(-1);
}

// Retail: 0x00453e50
void CThornPsys::DrawEffects(ICamera* camera)
{
    m_Particles.Draw(camera);
}

// ---------------------------------------------------------------------------------------
// CThornPlayerEnginePsys
// ---------------------------------------------------------------------------------------

// Retail: 0x004540c0
CThornPlayerEnginePsys::CThornPlayerEnginePsys(Csys const& scriptFrame, GFScript* inOwner,
                                               ThornEntitySnap const* desc)
    : CThornComponent(scriptFrame, inOwner, desc),
      m_Sparam(0.0f)
{
}

// Retail: 0x00454150
Genresult DACOM_API CThornPlayerEnginePsys::Start()
{
    CObjectShip* const ship = GFObjectShip();
    if (ship != nullptr)
        ship->StartEngineEffects();
    return GR_OK;
}

// Retail: 0x00454170
Genresult DACOM_API CThornPlayerEnginePsys::StopEffect()
{
    CObjectShip* const ship = GFObjectShip();
    if (ship != nullptr)
        ship->StopEngineEffects();
    return GR_OK;
}

// Retail: 0x004541a0
Genresult DACOM_API CThornPlayerEnginePsys::SetSparam(float value)
{
    m_Sparam = value;
    CObjectShip* const ship = GFObjectShip();
    if (ship != nullptr)
        ship->SetEngineSparam(value);
    return GR_OK;
}

// Retail: 0x004541d0
Genresult DACOM_API CThornPlayerEnginePsys::GetSparam(float* outValue)
{
    *outValue = m_Sparam;
    return GR_OK;
}

// StopEffect, called virtually.
// Retail: 0x00454130
void CThornPlayerEnginePsys::Stop()
{
    static_cast<IPSysControl*>(this)->StopEffect();
}

// Answers THORN_SLOT_NOT_IMPLEMENTED, not -1.
// Retail: 0x00454140
InstanceIndex CThornPlayerEnginePsys::GetEngineInstance()
{
    return (intptr_t)THORN_SLOT_NOT_IMPLEMENTED;
}
