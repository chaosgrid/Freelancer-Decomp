// CThornCompound: the object a COMPOUND entity is bound to (one engine instance with motions,
// hardpoint connections and a transform relative to the script frame). The class is declared
// in ThornCompound.h.
//
// Retail: freelancer.exe, Client\Gf\ScriptCompound.cpp.

#include "ThornCompound.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Script.h"
#include "GameFlow/RoomControl.h"
#include "X86Math/X86Math.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

// Helpers local to this file.
namespace
{
    char const* const g_ScriptCompoundFile =
        "E:\\FL\\Scratch\\Source\\Client\\Gf\\ScriptCompound.cpp";

    void* const g_CompoundNoAnimScript = reinterpret_cast<void*>((intptr_t)(-1));
    unsigned long const COMPOUND_NO_PLAYBACK = 0xFFFFFFFF;

    // This file's 3DMathEngine, acquired on first use.
    CI3DMathEngine* g_ThornCompoundMath = nullptr;

    CI3DMathEngine* ThornCompoundMath()
    {
        if (g_ThornCompoundMath == nullptr)
            g_ThornCompoundMath = Acquire3DMathEngine();
        return g_ThornCompoundMath;
    }

    // The transposed copy GetPosition, GetOrientation and GetTransform build.
    Matrix Transposed(Matrix const& source)
    {
        Matrix out;
        int row = 0;
        for (; row < 3; ++row)
        {
            int col = 0;
            for (; col < 3; ++col)
                out.e[row][col] = source.e[col][row];
        }
        return out;
    }

} // namespace

// The script-frame view of the instance, shared by GetPosition and GetTransform:
// R = to_frame(instance orientation) * m_Offset.Orient^T, and the position
// to_frame(instance position) - R * m_Offset.Pos.
void CThornCompound::LocalFromInstance(Vector& outPos, Matrix& outOrient) const
{
    const InstanceIndex instance = m_Instance;
    Vector const localPos = GetFrame().TransToFrame(
        *DALib::g_Engine->GetInstancePosition(instance));
    Matrix const localOrient = GetFrame().TransToFrame(
        *DALib::g_Engine->GetInstanceOrientation(instance));
    Matrix const offsetTransposed = Transposed(m_Offset.Orient);

    Matrix product;
    ThornCompoundMath()->MulMatrix(product, localOrient,
                                   offsetTransposed);
    Vector rotated;
    ThornCompoundMath()->TransformMatrix(rotated, product, m_Offset.Pos);

    outPos.x = localPos.x - rotated.x;
    outPos.y = localPos.y - rotated.y;
    outPos.z = localPos.z - rotated.z;
    outOrient = product;
}

// m_Local.Orient * m_Offset.Pos + m_Local.Pos (SetPosition, SetTransform).
Vector CThornCompound::InstancePosFromLocal() const
{
    Vector rotated;
    ThornCompoundMath()->TransformMatrix(rotated, m_Local.Orient,
                                         m_Offset.Pos);
    Vector world;
    world.x = rotated.x + m_Local.Pos.x;
    world.y = rotated.y + m_Local.Pos.y;
    world.z = rotated.z + m_Local.Pos.z;
    return world;
}

// m_Local.Orient * m_Offset.Orient (SetOrientation, SetTransform).
Matrix CThornCompound::InstanceOrientFromLocal() const
{
    Matrix product;
    ThornCompoundMath()->MulMatrix(product, m_Local.Orient,
                                   m_Offset.Orient);
    return product;
}

// m_UseScene is not written.
// Retail: 0x004510f0
CThornCompound::CThornCompound(Csys const& scriptFrame, Csys const& inOffset, GFScript* inOwner,
                               ThornEntitySnap const* desc)
    : CThornComponent(scriptFrame, inOwner, desc),
      m_Object(nullptr),
      m_Instance(-1),
      m_AnimScript(g_CompoundNoAnimScript),
      m_Category(-1),
      m_Offset(inOffset)
{
    m_Local.Pos = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(m_Local.Orient);
    int slot = 0;
    for (; slot < MOTION_SLOTS; ++slot)
    {
        m_Playback[slot] = COMPOUND_NO_PLAYBACK;
        m_EventID[slot] = -1;
        m_Playing[slot] = 0;
    }
    m_Hardpoints.Clear();
}

// m_Hardpoints' destructor, then the base destructor.
// Retail: 0x00451240
CThornCompound::~CThornCompound()
{
}

// Always 0.
// Retail: 0x004513b0
Genresult DACOM_API CThornCompound::StartMotion(void* descArg)
{
    ThornMotionEventDesc const* desc = static_cast<ThornMotionEventDesc const*>(descArg);
    if (m_AnimScript == g_CompoundNoAnimScript)
        return GR_OK;

    int slot = -1;
    int index = 0;
    for (; index < MOTION_SLOTS; ++index)
    {
        if (m_Playing[index] == 0)
        {
            slot = index;
            break;
        }
    }

    // The original goes on with the index at -1 when all sixteen slots are busy: it writes into
    // m_Playback[15], the top byte of m_EventID[15] and the last element of m_Local.Orient, and
    // the motion plays but cannot be stopped. Here no motion starts then, as for a compound
    // without an animation script.
    if (slot == -1)
        return GR_OK;

    m_EventID[slot] = desc->UniqueID;
    m_Playing[slot] = 1;
    unsigned long const playbackID = DALib::g_Anim->PlayScript(
        m_AnimScript, m_Instance, desc->Animation, nullptr, nullptr);
    m_Playback[slot] = playbackID;
    if (playbackID == COMPOUND_NO_PLAYBACK)
        return GR_OK;

    DALib::g_Anim->EvalPlayback(playbackID, (unsigned long)desc->EventFlags,
                              desc->StartTime, desc->TimeScale,
                              AsOpaqueDword(desc->TransTime), AsOpaqueDword(desc->Weight),
                              AsOpaqueDword(desc->TransScale), nullptr);
    return GR_OK;
}

// Always 0.
// Retail: 0x00451450
Genresult DACOM_API CThornCompound::StopMotion(void* descArg)
{
    ThornMotionEventDesc const* desc = static_cast<ThornMotionEventDesc const*>(descArg);
    if (m_AnimScript == g_CompoundNoAnimScript)
        return GR_OK;

    int slot = -1;
    int index = 0;
    for (; index < MOTION_SLOTS; ++index)
    {
        if (m_Playing[index] != 0 && m_EventID[index] == desc->UniqueID)
        {
            slot = index;
            break;
        }
    }
    // The original tests the flag in front of m_Playing when no slot matches (part of the last
    // m_EventID, set while the last slot is free), then stops and destroys a playback whose id
    // is taken from m_Local.Orient's last element and writes -1 into it. Here it returns, as
    // the original does for a slot that is not playing.
    if (slot == -1)
        return GR_OK;
    if (m_Playing[slot] == 0)
        return GR_OK;

    DALib::g_Anim->StopPlayback(m_Playback[slot]);
    DALib::g_Anim->DestroyScript(reinterpret_cast<void*>((uintptr_t)m_Playback[slot]));
    m_Playback[slot] = COMPOUND_NO_PLAYBACK;
    m_EventID[slot] = -1;
    m_Playing[slot] = 0;
    return GR_OK;
}

// Retail: 0x00451e50
Genresult DACOM_API CThornCompound::ConnectHardpoints(void* descArg)
{
    ThornConnectEventDesc const* desc = static_cast<ThornConnectEventDesc const*>(descArg);
    ConnectEntityHardpoints(desc->PrimaryIndex, desc->Hardpoint,
                            desc->SecondaryIndex, desc->ParentHardpoint);
    GetOwner()->SetEntityPropDetached(desc->PrimaryIndex, 1);
    return GR_OK;
}

// Retail: 0x00451e90
Genresult DACOM_API CThornCompound::DisconnectHardpoints(void* descArg)
{
    ThornConnectEventDesc const* desc = static_cast<ThornConnectEventDesc const*>(descArg);
    DisconnectEntityHardpoints(desc->PrimaryIndex, desc->Hardpoint,
                               desc->SecondaryIndex, desc->ParentHardpoint);
    GetOwner()->SetEntityPropDetached(desc->PrimaryIndex, 0);
    return GR_OK;
}

// A world-space answer (no script-frame conversion). The Petal-bug WARNING branch
// is unreachable: it needs an empty name, which the second stricmp has already taken.
// Retail: 0x00451b90
Genresult DACOM_API CThornCompound::GetHardpointXform(int targetType, char const* name,
                                                      Transform* out)
{
    if (targetType != 0)
    {
        if (targetType == 2)
        {
            if (_stricmp(name, "root") != 0 && _stricmp(name, "") != 0)
            {
                if (name == nullptr || name[0] != '\0')
                {
                    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_ScriptCompoundFile, 0x17d,
                          "Thorn requested a sub_part for which the implementation is not written");
                    return GR_OK;
                }
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s", g_ScriptCompoundFile, 0x179,
                      "Petal bug:  Script wants target_type = PART with target_name = <null>\n");
                return GR_OK;
            }
        }
        else if (targetType == 1)
        {
            int const index = m_Hardpoints.FindName(name);
            if (index == -1)
                return GR_GENERIC;
            long const hpInstance = m_Hardpoints.GetInstance(index);
            HardpointInfo const info = m_Hardpoints.GetInfo(index);
            Vector const instPos = *DALib::g_Engine->GetInstancePosition(hpInstance);
            Matrix const instOrient = *DALib::g_Engine->GetInstanceOrientation(hpInstance);

            Vector rotated;
            ThornCompoundMath()->TransformMatrix(rotated, instOrient,
                                                 info.Position);
            Vector world;
            world.x = rotated.x + instPos.x;
            world.y = rotated.y + instPos.y;
            world.z = rotated.z + instPos.z;
            Matrix product;
            ThornCompoundMath()->MulMatrix(product, instOrient,
                                           info.Orient);
            out->translation = world;
            out->rotation = product;
            return GR_OK;
        }
        else
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_ScriptCompoundFile, 0x17d,
                  "Thorn requested a sub_part for which the implementation is not written");
            return GR_OK;
        }
    }

    if (m_Instance == -1)
        return GR_GENERIC;
    out->translation = *DALib::g_Engine->GetInstancePosition(m_Instance);
    out->rotation = *DALib::g_Engine->GetInstanceOrientation(m_Instance);
    return GR_OK;
}

// Position first, then orientation, then UpdateInstance.
// Retail: 0x00451660
Genresult DACOM_API CThornCompound::SetTransform(const Transform* transform12)
{
    Transform const* in = transform12;
    m_Local.Pos = in->translation;
    m_Local.Orient = in->rotation;
    Vector const world = InstancePosFromLocal();
    Matrix const worldOrient = InstanceOrientFromLocal();

    const InstanceIndex inst = m_Instance;
    Vector enginePos = GetFrame().TransFromFrame(world);
    DALib::g_Engine->SetInstancePosition(inst, &enginePos);
    Matrix engineOrient = GetFrame().TransFromFrame(worldOrient);
    DALib::g_Engine->SetInstanceOrientation(inst, &engineOrient);
    DALib::g_Engine->UpdateInstance(inst, 0, nullptr);
    return GR_OK;
}

// Retail: 0x00451a00
Genresult DACOM_API CThornCompound::GetTransform(Transform* outTransform12)
{
    Transform* out = outTransform12;
    Vector pos;
    Matrix orient;
    LocalFromInstance(pos, orient);
    out->translation = pos;
    out->rotation = orient;
    return GR_OK;
}

// Retail: 0x004514f0
Genresult DACOM_API CThornCompound::SetPosition(const Vector* position)
{
    m_Local.Pos = *position;
    Vector const world = InstancePosFromLocal();
    const InstanceIndex inst = m_Instance;
    Vector enginePos = GetFrame().TransFromFrame(world);
    DALib::g_Engine->SetInstancePosition(inst, &enginePos);
    DALib::g_Engine->UpdateInstance(inst, 0, nullptr);
    return GR_OK;
}

// Retail: 0x004515b0
Genresult DACOM_API CThornCompound::SetOrientation(const Matrix* orient9)
{
    m_Local.Orient = *orient9;
    Matrix engineOrient = GetFrame().TransFromFrame(InstanceOrientFromLocal());
    const InstanceIndex inst = m_Instance;
    DALib::g_Engine->SetInstanceOrientation(inst, &engineOrient);
    DALib::g_Engine->UpdateInstance(inst, 0, nullptr);
    return GR_OK;
}

// Retail: 0x004517b0
Genresult DACOM_API CThornCompound::GetPosition(Vector* outPosition)
{
    Vector pos;
    Matrix orient;
    LocalFromInstance(pos, orient);
    *outPosition = pos;
    return GR_OK;
}

// Only the orientation half: no position is read.
// Retail: 0x00451930
Genresult DACOM_API CThornCompound::GetOrientation(Matrix* outOrient9)
{
    const InstanceIndex inst = m_Instance;
    Matrix const localOrient = GetFrame().TransToFrame(
        *DALib::g_Engine->GetInstanceOrientation(inst));
    Matrix const offsetTransposed = Transposed(m_Offset.Orient);
    Matrix product;
    ThornCompoundMath()->MulMatrix(product, localOrient,
                                   offsetTransposed);
    *outOrient9 = product;
    return GR_OK;
}

// Retail: 0x00451290
void CThornCompound::Stop()
{
    m_Hardpoints.Destroy();
    int slot = 0;
    for (; slot < MOTION_SLOTS; ++slot)
    {
        if (m_Playing[slot] == 0)
            continue;
        DALib::g_Anim->StopPlayback(m_Playback[slot]);
        DALib::g_Anim->DestroyScript(reinterpret_cast<void*>((uintptr_t)m_Playback[slot]));
        m_Playback[slot] = COMPOUND_NO_PLAYBACK;
        m_EventID[slot] = -1;
        m_Playing[slot] = 0;
    }
    ResetMotionSlots();
    if (m_Object == nullptr)
        return;

    m_Object->LightGroup = 3;
    m_Object->Layer = 0;
    m_Object->RenderMode = 0;
    m_Object->RunningLights = 0;
}

// Retail: 0x00451360
InstanceIndex CThornCompound::GetEngineInstance()
{
    return m_Instance;
}

// Only with a room object and m_UseScene.
// Retail: 0x00451ed0
void CThornCompound::SetScene(CThornScene* scene)
{
    if (m_Object != nullptr && m_UseScene != 0)
        m_Object->AmbientSource = scene;
}

// Only with a room object.
// Retail: 0x00451ef0
void CThornCompound::SetFlags(unsigned char visible, unsigned char lit, unsigned char fog,
                              unsigned char runningLights)
{
    if (m_Object == nullptr)
        return;
    m_Object->Visible = visible;
    m_Object->Lit = lit;
    m_Object->Fog = fog;
    m_Object->RunningLights = runningLights;
}

// Retail: 0x00451330
void CThornCompound::SetInstance(long inInstance)
{
    m_Instance = inInstance;
    m_Hardpoints.Destroy();
    m_Hardpoints.AnalyzeInstance(inInstance);
}

// Retail: 0x00451380
void CThornCompound::ResetMotionSlots()
{
    int slot = 0;
    for (; slot < MOTION_SLOTS; ++slot)
    {
        m_Playback[slot] = COMPOUND_NO_PLAYBACK;
        m_EventID[slot] = -1;
        m_Playing[slot] = 0;
    }
}
