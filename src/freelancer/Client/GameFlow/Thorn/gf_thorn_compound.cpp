// Thorn_Compound: the object a COMPOUND entity is bound to (one engine instance with motions,
// hardpoint connections and a transform relative to the script frame). The class is declared
// in gf_thorn_compound.h.
//
// Retail: freelancer.exe, Client\Gf\ScriptCompound.cpp.

#include "GameFlow/Thorn/gf_thorn_compound.h"

#include "DALib/DALib.h"
#include "GameFlow/Thorn/gf_script.h"
#include "GameFlow/room_control.h"
#include "X86Math/X86Math.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

// The motion arrays sit back to back as in retail: the index -1 accesses of StartMotion /
// StopMotion land on the neighbouring member, as retail's do.
static_assert(offsetof(CThornCompound, m_Object) == 0x6c, "Thorn_Compound +0x6c");
static_assert(offsetof(CThornCompound, m_Local) == 0xb0, "Thorn_Compound +0xb0");
static_assert(offsetof(CThornCompound, m_Playback) == 0xe0, "Thorn_Compound +0xe0");
static_assert(offsetof(CThornCompound, m_EventID) == 0x120, "Thorn_Compound +0x120");
static_assert(offsetof(CThornCompound, m_Playing) == 0x160, "Thorn_Compound +0x160");
static_assert(offsetof(CThornCompound, m_Hardpoints) == 0x170, "Thorn_Compound +0x170");

namespace
{
    char const* const g_ScriptCompoundFile =
        "E:\\FL\\Scratch\\Source\\Client\\Gf\\ScriptCompound.cpp";

    void* const g_CompoundNoAnimScript = reinterpret_cast<void*>((intptr_t)(-1));
    unsigned long const COMPOUND_NO_PLAYBACK = 0xFFFFFFFF;

    // DAT_0066d11c -- this file's 3DMathEngine, acquired (FUN_005b73e0) on first use by each of
    // the eight bodies that read it.
    CI3DMathEngine* g_ThornCompoundMath = nullptr;

    CI3DMathEngine* ThornCompoundMath()
    {
        if (g_ThornCompoundMath == nullptr)
            g_ThornCompoundMath = Acquire3DMathEngine();
        return g_ThornCompoundMath;
    }

    Vector const& AsMathVector(Vector const& value)
    {
        return value;
    }

    Matrix const& AsMathMatrix(Matrix const& value)
    {
        return value;
    }

    Matrix const& AsMatrix(Matrix const& value)
    {
        return value;
    }

    // The transposed copy LAB_004517b0 / LAB_00451930 / LAB_00451a00 build.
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

    // The script-frame view of the instance, shared by LAB_004517b0 / LAB_00451930 /
    // LAB_00451a00: R = to_frame(instance orientation) * Offset.Orient^T, and the position
    // to_frame(instance position) - R * Offset.Pos.
    void LocalFromInstance(CThornCompound const& self, Vector& outPos, Matrix& outOrient)
    {
        const InstanceIndex instance = self.m_Instance;
        Vector const localPos = self.m_Frame.TransToFrame(
            *DALib::g_Engine->GetInstancePosition(instance));
        Matrix const localOrient = self.m_Frame.TransToFrame(
            *DALib::g_Engine->GetInstanceOrientation(instance));
        Matrix const offsetTransposed = Transposed(self.m_Offset.m_Orient);

        Matrix product;
        ThornCompoundMath()->MulMatrix(product, AsMathMatrix(localOrient),
                                       AsMathMatrix(offsetTransposed));
        Vector rotated;
        ThornCompoundMath()->TransformMatrix(rotated, product, AsMathVector(self.m_Offset.m_Pos));

        outPos.x = localPos.x - rotated.x;
        outPos.y = localPos.y - rotated.y;
        outPos.z = localPos.z - rotated.z;
        outOrient = AsMatrix(product);
    }

    // Local.Orient * Offset.Pos + Local.Pos (LAB_004514f0 / LAB_00451660).
    Vector InstancePosFromLocal(CThornCompound const& self)
    {
        Vector rotated;
        ThornCompoundMath()->TransformMatrix(rotated, AsMathMatrix(self.m_Local.m_Orient),
                                             AsMathVector(self.m_Offset.m_Pos));
        Vector world;
        world.x = rotated.x + self.m_Local.m_Pos.x;
        world.y = rotated.y + self.m_Local.m_Pos.y;
        world.z = rotated.z + self.m_Local.m_Pos.z;
        return world;
    }

    // Local.Orient * Offset.Orient (LAB_004515b0 / LAB_00451660).
    Matrix InstanceOrientFromLocal(CThornCompound const& self)
    {
        Matrix product;
        ThornCompoundMath()->MulMatrix(product, AsMathMatrix(self.m_Local.m_Orient),
                                       AsMathMatrix(self.m_Offset.m_Orient));
        return AsMatrix(product);
    }
}

// FUN_004510f0. +0x7c (m_UseScene) is not written.
CThornCompound::CThornCompound(Csys const& scriptFrame, Csys const& inOffset, GFScript* inOwner,
                               ThornEntitySnap const* desc)
    : CThornComponent(scriptFrame, inOwner, desc),
      m_Object(nullptr),
      m_Instance(-1),
      m_AnimScript(g_CompoundNoAnimScript),
      m_Category(-1),
      m_Offset(inOffset)
{
    m_Local.m_Pos = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(m_Local.m_Orient);
    int slot = 0;
    for (; slot < MOTION_SLOTS; ++slot)
    {
        m_Playback[slot] = COMPOUND_NO_PLAYBACK;
        m_EventID[slot] = -1;
        m_Playing[slot] = 0;
    }
    m_Hardpoints.Clear();
}

// FUN_00451240: ~HardpointSummary, then FUN_0044fd80.
CThornCompound::~CThornCompound()
{
}

// FUN_004513b0. Always 0.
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

    // Retail goes on with the index at -1 when all sixteen slots are busy: EventId[-1] is
    // Playback[15] (+0x11c), m_Playing[-1] the top byte of EventId[15] (+0x15f), Playback[-1]
    // Local.Orient's last element (+0xdc), and the motion plays but cannot be stopped. The port
    // starts no motion then, as for a compound without an animation script.
    if (slot == -1)
        return GR_OK;

    m_EventID[slot] = desc->common.uniqueID;
    m_Playing[slot] = 1;
    unsigned long const playbackID = DALib::g_Anim->PlayScript(
        m_AnimScript, m_Instance, desc->animation, nullptr, nullptr);
    m_Playback[slot] = playbackID;
    if (playbackID == COMPOUND_NO_PLAYBACK)
        return GR_OK;

    DALib::g_Anim->EvalPlayback(playbackID, (unsigned long)desc->common.eventFlags,
                              desc->startTime, desc->timeScale,
                              AsOpaqueDword(desc->transTime), AsOpaqueDword(desc->weight),
                              AsOpaqueDword(desc->transScale), nullptr);
    return GR_OK;
}

// FUN_00451450. Always 0.
Genresult DACOM_API CThornCompound::StopMotion(void* descArg)
{
    ThornMotionEventDesc const* desc = static_cast<ThornMotionEventDesc const*>(descArg);
    if (m_AnimScript == g_CompoundNoAnimScript)
        return GR_OK;

    int slot = -1;
    int index = 0;
    for (; index < MOTION_SLOTS; ++index)
    {
        if (m_Playing[index] != 0 && m_EventID[index] == desc->common.uniqueID)
        {
            slot = index;
            break;
        }
    }
    // Retail tests m_Playing[-1] when no slot matches (the top byte of EventId[15], 0xff while
    // slot 15 is free), then stops and destroys the playback whose id is the bit pattern of
    // Local.Orient's last element and writes -1 into it. The port returns, as retail does for a
    // slot that is not playing.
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

// FUN_00451e50.
Genresult DACOM_API CThornCompound::ConnectHardpoints(void* descArg)
{
    ThornConnectEventDesc const* desc = static_cast<ThornConnectEventDesc const*>(descArg);
    ConnectEntityHardpoints(desc->common.primaryIndex, desc->hardpoint,
                            desc->common.secondaryIndex, desc->parentHardpoint);
    m_Owner->SetEntityPropDetached(desc->common.primaryIndex, 1);
    return GR_OK;
}

// FUN_00451e90.
Genresult DACOM_API CThornCompound::DisconnectHardpoints(void* descArg)
{
    ThornConnectEventDesc const* desc = static_cast<ThornConnectEventDesc const*>(descArg);
    DisconnectEntityHardpoints(desc->common.primaryIndex, desc->hardpoint,
                               desc->common.secondaryIndex, desc->parentHardpoint);
    m_Owner->SetEntityPropDetached(desc->common.primaryIndex, 0);
    return GR_OK;
}

// LAB_00451b90. A world-space answer (no script-frame conversion). The Petal-bug WARNING branch
// is unreachable: it needs an empty name, which the second stricmp has already taken.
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
            ThornCompoundMath()->TransformMatrix(rotated, AsMathMatrix(instOrient),
                                                 AsMathVector(info.position));
            Vector world;
            world.x = rotated.x + instPos.x;
            world.y = rotated.y + instPos.y;
            world.z = rotated.z + instPos.z;
            Matrix product;
            ThornCompoundMath()->MulMatrix(product, AsMathMatrix(instOrient),
                                           AsMathMatrix(info.orient));
            out->translation = world;
            out->rotation = AsMatrix(product);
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

// LAB_00451660. Position first, then orientation, then Engine slot 27.
Genresult DACOM_API CThornCompound::SetTransform(const Transform* transform12)
{
    Transform const* in = transform12;
    m_Local.m_Pos = in->translation;
    m_Local.m_Orient = in->rotation;
    Vector const world = InstancePosFromLocal(*this);
    Matrix const worldOrient = InstanceOrientFromLocal(*this);

    const InstanceIndex inst = m_Instance;
    Vector enginePos = m_Frame.TransFromFrame(world);
    DALib::g_Engine->SetInstancePosition(inst, &enginePos);
    Matrix engineOrient = m_Frame.TransFromFrame(worldOrient);
    DALib::g_Engine->SetInstanceOrientation(inst, &engineOrient);
    DALib::g_Engine->UpdateInstance(inst, 0, nullptr);
    return GR_OK;
}

// LAB_00451a00.
Genresult DACOM_API CThornCompound::GetTransform(Transform* outTransform12)
{
    Transform* out = outTransform12;
    Vector pos;
    Matrix orient;
    LocalFromInstance(*this, pos, orient);
    out->translation = pos;
    out->rotation = orient;
    return GR_OK;
}

// LAB_004514f0.
Genresult DACOM_API CThornCompound::SetPosition(const Vector* position)
{
    m_Local.m_Pos = *position;
    Vector const world = InstancePosFromLocal(*this);
    const InstanceIndex inst = m_Instance;
    Vector enginePos = m_Frame.TransFromFrame(world);
    DALib::g_Engine->SetInstancePosition(inst, &enginePos);
    DALib::g_Engine->UpdateInstance(inst, 0, nullptr);
    return GR_OK;
}

// LAB_004515b0.
Genresult DACOM_API CThornCompound::SetOrientation(const Matrix* orient9)
{
    m_Local.m_Orient = *orient9;
    Matrix engineOrient = m_Frame.TransFromFrame(InstanceOrientFromLocal(*this));
    const InstanceIndex inst = m_Instance;
    DALib::g_Engine->SetInstanceOrientation(inst, &engineOrient);
    DALib::g_Engine->UpdateInstance(inst, 0, nullptr);
    return GR_OK;
}

// LAB_004517b0.
Genresult DACOM_API CThornCompound::GetPosition(Vector* outPosition)
{
    Vector pos;
    Matrix orient;
    LocalFromInstance(*this, pos, orient);
    *outPosition = pos;
    return GR_OK;
}

// LAB_00451930. Only the orientation half: no position is read.
Genresult DACOM_API CThornCompound::GetOrientation(Matrix* outOrient9)
{
    const InstanceIndex inst = m_Instance;
    Matrix const localOrient = m_Frame.TransToFrame(
        *DALib::g_Engine->GetInstanceOrientation(inst));
    Matrix const offsetTransposed = Transposed(m_Offset.m_Orient);
    Matrix product;
    ThornCompoundMath()->MulMatrix(product, AsMathMatrix(localOrient),
                                   AsMathMatrix(offsetTransposed));
    *outOrient9 = AsMatrix(product);
    return GR_OK;
}

// FUN_00451290 (slot 14).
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

    m_Object->m_LightGroup = 3;
    m_Object->m_Layer = 0;
    m_Object->m_RenderMode = 0;
    m_Object->m_RunningLights = 0;
}

// LAB_00451360 -- +0x70. (ShipObject's slot 6, 0x005cbe08, is the same folded body.)
InstanceIndex CThornCompound::GetEngineInstance()
{
    return m_Instance;
}

// LAB_00451ed0 -- only with a room object and m_UseScene.
void CThornCompound::SetScene(void* scene)
{
    if (m_Object != nullptr && m_UseScene != 0)
        m_Object->m_AmbientSource = scene;
}

// LAB_00451ef0 -- only with a room object.
void CThornCompound::SetFlags(unsigned char visible, unsigned char lit, unsigned char fog,
                              unsigned char runningLights)
{
    if (m_Object == nullptr)
        return;
    m_Object->m_Visible = visible;
    m_Object->m_Lit = lit;
    m_Object->m_Fog = fog;
    m_Object->m_RunningLights = runningLights;
}

// FUN_00451330.
void CThornCompound::SetInstance(long inInstance)
{
    m_Instance = inInstance;
    m_Hardpoints.Destroy();
    m_Hardpoints.AnalyzeInstance(inInstance);
}

// FUN_00451380.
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
