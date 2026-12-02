// Thorn_Deformable: the object a DEFORMABLE entity is bound to (a character whose animations
// and IK aims a script drives). The class is declared in gf_thorn_deformable.h.
//
// Retail: freelancer.exe, Client\Gf\ScriptDeformable.cpp.

#include "GameFlow/Thorn/gf_thorn_deformable.h"

#include "DALib/DALib.h"
#include "GameFlow/character_info.h"      // GetCharacterInfoDB
#include "Common/Goods.h"        // HardpointSummary, HardpointInfo
#include "Common/FLIDMaker.h"           // CreateID
#include "Common/CmnMisc.h"         // malloc_strfree
#include "GameFlow/gf_character_object.h"
#include "GameFlow/Thorn/gf_script.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

// Retail's layout: the index -1 slot accesses below land on the same members as retail's.
static_assert(sizeof(CThornDeformable::MotionSlot) == 0x10, "Thorn_Deformable motion stride 0x10");
static_assert(sizeof(CThornDeformable::AimSlot) == 0x3c, "Thorn_Deformable aim stride 0x3c");
static_assert(offsetof(CThornDeformable, m_Reference) == 0x68, "Thorn_Component +0x68");
static_assert(offsetof(CThornDeformable, m_Character) == 0x6c, "Thorn_Deformable +0x6c");
static_assert(offsetof(CThornDeformable, m_FloorHeight) == 0x74, "Thorn_Deformable +0x74");
static_assert(offsetof(CThornDeformable, m_Motions) == 0x78, "Thorn_Deformable +0x78");
static_assert(offsetof(CThornDeformable, m_Aims) == 0x278, "Thorn_Deformable +0x278");

namespace
{
    char const* const g_ScriptDeformableFile =
        "E:\\FL\\Scratch\\Source\\Client\\Gf\\ScriptDeformable.cpp";

    void* const g_DeformNoScript = reinterpret_cast<void*>((intptr_t)(-1));

    Vector InstancePosition(InstanceIndex instance)
    {
        return *DALib::g_Engine->GetInstancePosition(instance);
    }

    Matrix InstanceOrientation(InstanceIndex instance)
    {
        return *DALib::g_Engine->GetInstanceOrientation(instance);
    }
}

// LAB_00451f50.
CThornDeformable::MotionSlot::MotionSlot() : handle(-1), scriptID(0), eventID(-1), active(0)
{
}

// LAB_00451f70.
CThornDeformable::AimSlot::AimSlot() : handle(nullptr), key(nullptr), active(0), started(0)
{
    target.m_Pos = {0.0f, 0.0f, 0.0f};
    MatrixSetIdentity(target.m_Orient);
}

// FUN_00451fd0. The two slot arrays are built by FUN_005b7fba (array ctor).
CThornDeformable::CThornDeformable(Csys const& scriptFrame, GFScript* inOwner,
                                   ThornEntitySnap const* desc)
    : CThornComponent(scriptFrame, inOwner, desc),
      m_Character(nullptr),
      m_ActorName(nullptr),
      m_FloorHeight(0.0f)
{
}

// FUN_004520c0: the two arrays' element destructors are the empty IDPMsgHandler::OnDisconnect
// fold, then FUN_0044fd80.
CThornDeformable::~CThornDeformable()
{
}

// LAB_00452240. AcquireScript is CharacterInfo FUN_00434d10, AddMotionHandle FUN_004456e0. With a
// locked bone the IAnimation2 slot 36 answer is returned, otherwise IDeformable slot 7's.
Genresult DACOM_API CThornDeformable::StartMotion(void* descArg)
{
    ThornMotionEventDesc const* desc = static_cast<ThornMotionEventDesc const*>(descArg);
    char const* const lockedBone = desc->lockedBone;
    unsigned const scriptID = CreateID(desc->animation);
    int const eventID = desc->common.uniqueID;

    int slot = -1;
    int index = 0;
    for (; index < MOTION_SLOTS; ++index)
    {
        if (m_Motions[index].active != 0)
            continue;

        slot = index;
        m_Motions[slot].eventID = eventID;
        m_Motions[slot].scriptID = scriptID;
        m_Motions[slot].active = 1;
        break;
    }

    // Retail goes on with the index at -1 when all 32 slots are busy: the script is acquired and
    // slot 7 plays into &Motions[-1].Handle, this + 0x68 (the reference byte and its padding),
    // so the motion can never be stopped. The port starts no motion then and answers as StartIk
    // does for a full table.
    if (slot == -1)
        return GR_GENERIC;

    void* const animScript = GetCharacterInfoDB()->AcquireScript(scriptID);
    if (animScript == g_DeformNoScript)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Animation (%s) does not exist, skipping\n",
              g_ScriptDeformableFile, 0x14b, desc->animation);
        return GR_OK;
    }

    Genresult const playResult = DALib::g_Deform->Play(
        m_Character->m_LOD.m_Instance, &m_Motions[slot].handle, animScript,
        const_cast<char*>(desc->animation), AsOpaqueDword(desc->startTime),
        AsOpaqueDword(desc->transTime), AsOpaqueDword(desc->timeScale),
        AsOpaqueDword(desc->weight), AsOpaqueDword(desc->common.eventFlags),
        AsOpaqueDword(desc->heading), nullptr);
    m_Character->AddMotionHandle(m_Motions[slot].handle);

    if (lockedBone == nullptr)
        return playResult;
    long const part = m_Character->FindPart(lockedBone);
    if (part == -1)
        return playResult;
    unsigned long const blockResult =
        DALib::g_Anim->RegisterHandle((unsigned long)part);
    if (blockResult == 0)
        return (Genresult)blockResult;

    g_Fdump(FDUMP_WARNING,
          "%s(%d) : *** WARNING: Failed to block bone %s for animation %s, bone may already "
          "be locked\n",
          g_ScriptDeformableFile, 0x143, lockedBone, desc->animation);
    return (Genresult)blockResult;
}

// LAB_004523a0. The character forgets the slot's handle (FUN_004456f0) either way. Always 0.
Genresult DACOM_API CThornDeformable::StopMotion(void* descArg)
{
    ThornMotionEventDesc const* desc = static_cast<ThornMotionEventDesc const*>(descArg);
    int slot = -1;
    int index = 0;
    for (; index < MOTION_SLOTS; ++index)
    {
        if (m_Motions[index].active != 0 && m_Motions[index].eventID == desc->common.uniqueID)
        {
            slot = index;
            break;
        }
    }

    if (desc->lockedBone != nullptr)
    {
        long const part = m_Character->FindPart(desc->lockedBone);
        if (part != -1)
            DALib::g_Anim->HasAnyHandle((unsigned long)part);
    }

    // Retail uses Motions[-1] when no slot matches: this + 0x68 (Handle the reference byte,
    // ScriptId Character, EventId m_ActorName, bActive FloorHeight's low byte), and may null
    // Character. The port returns, as for a slot that is not active.
    if (slot == -1)
        return GR_OK;
    MotionSlot& motion = m_Motions[slot];
    m_Character->RemoveMotionHandle(motion.handle);
    if (motion.active == 0)
        return GR_OK;

    DALib::g_Deform->DestroyHandle(m_Character->m_LOD.m_Instance, motion.handle);
    GetCharacterInfoDB()->ReleaseScript(motion.scriptID);
    motion.handle = -1;
    motion.scriptID = 0;
    motion.eventID = -1;
    motion.active = 0;
    return GR_OK;
}

// LAB_00452d00. The character gets the world y of the script-frame point (0, Height, 0).
Genresult DACOM_API CThornDeformable::SetFloorHeight(float height)
{
    m_FloorHeight = height;
    Vector point;
    point = {0.0f, height, 0.0f};
    Vector const world = m_Frame.TransFromFrame(point);
    m_Character->SetFloorHeight(world.y);
    return GR_OK;
}

// LAB_00452210. 0.001 is the double at 0x005c75f8; the product is passed as a double.
Genresult DACOM_API CThornDeformable::AdvanceTime(int deltaMs)
{
    m_Character->Update((double)deltaMs * 0.001);
    return GR_OK;
}

// FUN_00452d70. The entity order is the Compound's swapped.
Genresult DACOM_API CThornDeformable::ConnectHardpoints(void* descArg)
{
    ThornConnectEventDesc const* desc = static_cast<ThornConnectEventDesc const*>(descArg);
    ConnectEntityHardpoints(desc->common.secondaryIndex, desc->parentHardpoint,
                            desc->common.primaryIndex, desc->hardpoint);
    m_Owner->SetEntityPropDetached(desc->common.primaryIndex, 1);
    return GR_OK;
}

// FUN_00452db0.
Genresult DACOM_API CThornDeformable::DisconnectHardpoints(void* descArg)
{
    ThornConnectEventDesc const* desc = static_cast<ThornConnectEventDesc const*>(descArg);
    DisconnectEntityHardpoints(desc->common.secondaryIndex, desc->parentHardpoint,
                               desc->common.primaryIndex, desc->hardpoint);
    m_Owner->SetEntityPropDetached(desc->common.primaryIndex, 0);
    return GR_OK;
}

// LAB_00452730. Unlike the Compound's, the answer is converted into the script frame; an unknown
// target type answers the origin / identity.
Genresult DACOM_API CThornDeformable::GetHardpointXform(int targetType, char const* name,
                                                        Transform* out)
{
    Vector pos;
    pos = {0.0f, 0.0f, 0.0f};
    Matrix orient;
    MatrixSetIdentity(orient);

    if (targetType == 0)
    {
        const InstanceIndex instance = m_Character->GetEngineInstance();
        if (instance == INVALID_INSTANCE_INDEX)
            return GR_GENERIC;
        pos = InstancePosition(instance);
        orient = InstanceOrientation(instance);
    }
    else if (targetType == 2)
    {
        long const part = m_Character->FindPart(name);
        if (part == -1)
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: Invalid part name %s in get_sub_part_transform()\n",
                  g_ScriptDeformableFile, 0x255, name);
            return GR_GENERIC;
        }
        pos = InstancePosition(part);
        orient = InstanceOrientation(part);
    }
    else if (targetType == 1)
    {
        CHardpointSummary& hardpoints = m_Character->m_Hardpoints;
        int const index = hardpoints.FindName(name);
        if (index == -1)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Invalid hardpoint name %s in get_sub_part_transform()\n",
                  g_ScriptDeformableFile, 0x265, name);
            return GR_GENERIC;
        }
        long const hpInstance = hardpoints.GetInstance(index);
        Vector const hpPos = hardpoints.GetInfo(index).position;
        Matrix const hpOrient = hardpoints.GetInfo(index).orient;
        Csys instanceFrame;
        instanceFrame.m_Pos = InstancePosition(hpInstance);
        instanceFrame.m_Orient = InstanceOrientation(hpInstance);
        pos = instanceFrame.TransFromFrame(hpPos);
        orient = instanceFrame.TransFromFrame(hpOrient);
    }

    out->translation = m_Frame.TransToFrame(pos);
    out->rotation = m_Frame.TransToFrame(orient);
    return GR_OK;
}

// LAB_00452d50.
Genresult DACOM_API CThornDeformable::GetFloorHeight(float* outHeight)
{
    *outHeight = m_FloorHeight;
    return GR_OK;
}

// LAB_00452b50. Position first.
Genresult DACOM_API CThornDeformable::SetTransform(const Transform* transform12)
{
    Transform const* in = transform12;
    Vector worldPos = m_Frame.TransFromFrame(in->translation);
    DALib::g_Deform->SetPosePos(m_Character->m_LOD.m_Instance, &worldPos);
    Matrix worldOrient = m_Frame.TransFromFrame(in->rotation);
    DALib::g_Deform->SetPoseOri(m_Character->m_LOD.m_Instance, &worldOrient);
    return GR_OK;
}

// LAB_00452c70.
Genresult DACOM_API CThornDeformable::GetTransform(Transform* outTransform12)
{
    const InstanceIndex instance = m_Character->GetEngineInstance();
    Transform* out = outTransform12;
    out->translation = m_Frame.TransToFrame(InstancePosition(instance));
    out->rotation = m_Frame.TransToFrame(InstanceOrientation(instance));
    return GR_OK;
}

// LAB_00452460. The root ancestor (FUN_0044fa60) is computed before either part is tested.
// AddAimHandle is FUN_00445700. bActive stays set even when the start fails.
Genresult DACOM_API CThornDeformable::StartIk(void* descArg, Vector* position, Matrix* orientation)
{
    ThornStartIkDesc const* desc = static_cast<ThornStartIkDesc const*>(descArg);
    long const endPart = m_Character->FindPart(desc->endEffector);
    const InstanceIndex root = GFEngineInstanceAncestor(endPart, desc->countToRoot);
    if (endPart == -1 || root == INVALID_INSTANCE_INDEX)
        return GR_GENERIC;

    Vector const targetPos = m_Frame.TransFromFrame(*position);
    Matrix const targetOrient = m_Frame.TransFromFrame(*orientation);

    int slot = -1;
    int index = 0;
    for (; index < AIM_SLOTS; ++index)
    {
        if (m_Aims[index].active == 0)
        {
            slot = index;
            break;
        }
    }
    if (slot == -1)
        return GR_GENERIC;

    AimSlot& aim = m_Aims[slot];
    aim.key = desc->key;
    aim.target.m_Pos = targetPos;
    aim.active = 1;
    aim.target.m_Orient = targetOrient;

    unsigned long const eventFlags = (unsigned long)desc->common.eventFlags;
    DeformAimDesc aimDesc;
    aimDesc.name = "";
    aimDesc.rootPart = root;
    aimDesc.endPart = endPart;
    aimDesc.flags = eventFlags;
    aimDesc.targetPos = &aim.target.m_Pos;
    aimDesc.targetOrient = &aim.target.m_Orient;
    aimDesc.damping = desc->damping;
    aimDesc.lockCount = 0;
    if (desc->pointAt != 0)
    {
        aimDesc.flags = eventFlags | IK_AIM_ORIENTATION_TARGET;
        if (desc->countToRoot == 1)
            aimDesc.flags = eventFlags | IK_AIM_ORIENTATION_TARGET | IK_AIM_NO_CLAMP;
    }
    if (desc->moveTo != 0)
        aimDesc.flags |= IK_AIM_POSITION_TARGET;
    if ((signed char)(eventFlags & 0xff) < 0)
        aimDesc.flags |= 0x100;

    Genresult const result = DALib::g_Deform->StartAim(
        m_Character->m_LOD.m_Instance, &aim.handle, reinterpret_cast<unsigned char*>(&aimDesc),
        AsOpaqueDword(desc->transitionDuration));
    m_Character->AddAimHandle(aim.handle);
    if (result == 0)
    {
        aim.started = 1;
        return GR_OK;
    }
    g_Fdump(FDUMP_TRACE1, "%s(%d) : TRACE_1:General:%s", g_ScriptDeformableFile, 0x213,
          "Invalid Deform::start_aim() command");
    aim.started = 0;
    return GR_GENERIC;
}

// FUN_00452a30. RemoveAimHandle is FUN_00445710.
Genresult DACOM_API CThornDeformable::StopIk(void* descArg)
{
    ThornStartIkDesc const* desc = static_cast<ThornStartIkDesc const*>(descArg);
    int slot = -1;
    int index = 0;
    for (; index < AIM_SLOTS; ++index)
    {
        if (m_Aims[index].active != 0 && m_Aims[index].key == desc->key)
        {
            slot = index;
            break;
        }
    }

    // Retail uses Aims[-1] (this + 0x23c: Handle Motions[28].ScriptId, bActive
    // Motions[31].bActive) when no aim matches. The port returns GR_GENERIC, retail's answer
    // for an aim that is not active.
    if (slot == -1)
        return GR_GENERIC;
    AimSlot& aim = m_Aims[slot];
    m_Character->RemoveAimHandle(aim.handle);
    Genresult result = GR_GENERIC;
    if (aim.active != 0)
    {
        if (aim.started != 0)
            result = DALib::g_Deform->StopAim(m_Character->m_LOD.m_Instance, aim.handle);
        aim.active = 0;
    }
    return result;
}

// LAB_00452680.
Genresult DACOM_API CThornDeformable::UpdateIk(void* descArg, Vector* position, Matrix* orientation)
{
    ThornStartIkDesc const* desc = static_cast<ThornStartIkDesc const*>(descArg);
    int slot = -1;
    int index = 0;
    for (; index < AIM_SLOTS; ++index)
    {
        if (m_Aims[index].active != 0 && m_Aims[index].key == desc->key)
        {
            slot = index;
            break;
        }
    }

    // Retail reads and writes Aims[-1] (this + 0x23c, see StopIk) when no aim matches. The port
    // returns GR_GENERIC, retail's answer for an aim that was not started.
    if (slot == -1)
        return GR_GENERIC;
    AimSlot& aim = m_Aims[slot];
    if (aim.started == 0)
        return GR_GENERIC;
    aim.target.m_Pos = m_Frame.TransFromFrame(*position);
    aim.target.m_Orient = m_Frame.TransFromFrame(*orientation);
    return GR_OK;
}

// LAB_00452ab0.
Genresult DACOM_API CThornDeformable::SetPosition(const Vector* position)
{
    Vector worldPos = m_Frame.TransFromFrame(*position);
    DALib::g_Deform->SetPosePos(m_Character->m_LOD.m_Instance, &worldPos);
    return GR_OK;
}

// LAB_00452b00.
Genresult DACOM_API CThornDeformable::SetOrientation(const Matrix* orient9)
{
    Matrix worldOrient = m_Frame.TransFromFrame(*orient9);
    DALib::g_Deform->SetPoseOri(m_Character->m_LOD.m_Instance, &worldOrient);
    return GR_OK;
}

// LAB_00452bd0.
Genresult DACOM_API CThornDeformable::GetPosition(Vector* outPosition)
{
    const InstanceIndex instance = m_Character->GetEngineInstance();
    *outPosition = m_Frame.TransToFrame(InstancePosition(instance));
    return GR_OK;
}

// LAB_00452c20.
Genresult DACOM_API CThornDeformable::GetOrientation(Matrix* outOrient9)
{
    const InstanceIndex instance = m_Character->GetEngineInstance();
    *outOrient9 = m_Frame.TransToFrame(InstanceOrientation(instance));
    return GR_OK;
}

// FUN_00452130 (slot 14). bStarted is left as it is. FUN_00445540 (ResetScriptState) is called
// on the character WITHOUT the null check the lines above it make, as retail.
void CThornDeformable::Stop()
{
    MallocStrfree(&m_ActorName);
    int index = 0;
    for (; index < MOTION_SLOTS; ++index)
    {
        MotionSlot& motion = m_Motions[index];
        if (motion.active == 0)
            continue;
        DALib::g_Deform->DestroyHandle(m_Character->m_LOD.m_Instance, motion.handle);
        GetCharacterInfoDB()->ReleaseScript(motion.scriptID);
        motion.handle = -1;
        motion.scriptID = 0;
        motion.eventID = -1;
        motion.active = 0;
    }
    for (index = 0; index < AIM_SLOTS; ++index)
    {
        AimSlot& aim = m_Aims[index];
        if (aim.active == 0)
            continue;
        if (aim.started != 0)
            DALib::g_Deform->StopAim(m_Character->m_LOD.m_Instance, aim.handle);
        aim.active = 0;
    }
    if (m_Character != nullptr)
    {
        m_Character->m_LightGroup = 0;
        m_Character->m_Layer = 0;
        m_Character->m_RenderMode = 0;
    }
    m_Character->ResetScriptState(m_Owner->m_OwnScript);
}

// LAB_00452df0. Hands out the character's +0x1b4 (voice id) and the character itself.
bool CThornDeformable::FindActor(char const* inActorName, void** outActorField, CCharacterObject** outActor)
{
    if (inActorName == nullptr)
        return false;
    if (_stricmp(m_ActorName, inActorName) != 0)
        return false;
    *outActorField = reinterpret_cast<void*>((uintptr_t)m_Character->m_Props.m_VoiceID);
    *outActor = m_Character;
    return true;
}

// LAB_00452200 -- tail jump to the character's RoomObject slot 6.
InstanceIndex CThornDeformable::GetEngineInstance()
{
    return m_Character->GetEngineInstance();
}

// LAB_00452ec0 -- no gate, unlike the Compound's.
void CThornDeformable::SetScene(void* scene)
{
    m_Character->m_AmbientSource = scene;
}

// LAB_00452ed0 -- no null check.
void CThornDeformable::SetFlags(unsigned char visible, unsigned char lit, unsigned char fog,
                                unsigned char runningLights)
{
    m_Character->m_Visible = visible;
    m_Character->m_Lit = lit;
    m_Character->m_Fog = fog;
    m_Character->m_RunningLights = runningLights;
}

// FUN_00452e40.
Csys CThornDeformable::GetCharacterCsys() const
{
    const InstanceIndex instance = m_Character->GetEngineInstance();
    Csys out;
    out.m_Pos = InstancePosition(instance);
    out.m_Orient = InstanceOrientation(instance);
    return out;
}

// FUN_00452eb0.
void* CThornDeformable::GetDeformInstance() const
{
    return m_Character->m_LOD.m_Instance;
}
