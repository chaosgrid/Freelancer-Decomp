// CDeformInstance, one deformable character: its parts and LODs, the queue of animation and IK
// events (play, aim, channel callbacks), and drawing of the parts through the camera.
//
// Retail: Deformable2.dll, Src\Deformable2\DeformableObject.cpp.

#include "Deformable2Internal.h"
#include "Port/BitCast.h"
#include "EyeMaterial.h"
#include "Render/ICamera.h"
#include "Port/MsvcrtCompat.h"

#include <cstddef>
#include <cstdarg>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>
#include <vector>

// Helpers local to this file.
namespace
{
    void AxisAngleToQuat(float* quat, const float* axis, float angle);

    // .data:06602570 and .data:066026dc: the __FILE__ and message FUN_065f5400 pushes at line 0x44D.
    const char* const g_FdumpFileDeformableObject =
        "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Deformable2\\DeformableObject.cpp";
} // namespace

// Pair bone instances by hardpoint-name CRC for connection.
struct HardpointInstancePair
{
    InstanceIndex First;  // node +0x10
    InstanceIndex Second; // node +0x14
};

struct HardpointConnectContext
{
    std::map<unsigned long, HardpointInstancePair> Pairs;
    IHardpoint* Hardpoint;
};

// Helpers local to this file.
namespace
{
    // LAB_065f3540 (cdecl: BoneInst, Name, Context).
    void __cdecl HardpointConnectCallback(InstanceIndex boneInst, char const* name, void* context)
    {
        HardpointConnectContext* ctx = static_cast<HardpointConnectContext*>(context);
        HardpointInstancePair unset;
        unset.First = INVALID_INSTANCE_INDEX;
        unset.Second = INVALID_INSTANCE_INDEX;
        std::pair<std::map<unsigned long, HardpointInstancePair>::iterator, bool> inserted =
            ctx->Pairs.insert(std::make_pair(DACOM_CRC::GetCRC32(name), unset));
        HardpointInstancePair* pair = &inserted.first->second;
        if (pair->First == INVALID_INSTANCE_INDEX)
        {
            pair->First = boneInst;
            return;
        }
        pair->Second = boneInst;
        NameKey keyA;
        keyA.Name = name;
        keyA.CRC = DACOM_CRC::GetCRC32(name);
        NameKey keyB;
        keyB.Name = name;
        keyB.CRC = DACOM_CRC::GetCRC32(name);
        if (ctx->Hardpoint->ConnectHardpoints(pair->First, &keyA, pair->Second, &keyB) == 0)
            return;

        char message[0x2000];
        g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s", g_FdumpFileDeformableObject, 0x53,
              FormatFdumpText(message, "Deformable: create: cannot connect parts %s<->%s",
                                  name, name));
    }

    const float RAND_TO_UNIT = 3.051851e-05f;
} // namespace

// FUN_065f3650
void CDeformInstance::ConstructBody()
{
    m_PartCount = 0;
    m_PartArray = nullptr;
    m_ListHead = nullptr;
    m_ListTail = nullptr;
    m_ListCount = 0;
    m_ForwardSink = nullptr;
    m_DefaultScript = nullptr;
    m_BaseHeight = 0.0f;
    m_RootHeightOffset = 0.0f;
    if (g_DeformRate > 0.0f)
        m_RateCookie = (float)(rand()) * g_DeformRate * RAND_TO_UNIT;
    else
        m_RateCookie = g_DeformRate;
}

// Helpers local to this file.
namespace
{
    // Inlined in the skeleton ctor FUN_065f36c0: operator new(0x1e88). The per-bone ctor
    // FUN_065f3e70 is empty, so the matrices stay uninitialised until FUN_065f1100 copies them.
    Skeleton* ConstructSkeleton()
    {
        Skeleton* skel = new Skeleton;
        skel->Scale = 1.0f;
        skel->BoneCount = 0;
        int index = 0;
        while (index < MAX_BONE_COUNT)
        {
            skel->Bones[index].Parent = -1;
            index += 1;
        }
        skel->EngineHandle = INVALID_ARCHETYPE_INDEX;
        skel->RefCount = 1;
        return skel;
    }
} // namespace

// FUN_065f36c0 (thiscall on the instance: Parts, Arg3, Arg4). Returns 1.
bool CDeformInstance::ConnectParts(DeformPartTable* parts, void* arg3, void* arg4)
{
    m_ForwardSink = static_cast<IChannelSink*>(arg3);
    m_DefaultScript = arg4;
    m_PartCount = parts->Count;
    int* block = (int*)new unsigned char[(size_t)m_PartCount * sizeof(DeformPart) + 4];
    *block = m_PartCount;
    DeformPart* array = reinterpret_cast<DeformPart*>((block + 1));
    int index = 0;
    while (index < m_PartCount)
    {
        array[index].Construct();
        index += 1;
    }
    m_PartArray = array;

    DeformPartDesc* descs = parts->Entries;
    int partIndex = 0;
    while (partIndex < m_PartCount)
    {
        DeformPartDesc* entry = &descs[partIndex];
        const char* path = entry->Path;
        IComponentFactory* factory = nullptr;
        if (path == nullptr)
        {
            factory = entry->LODs[0].FileSystem;
            path = entry->LODs[0].Name;
        }
        FileSystemDesc rootDesc;
        rootDesc.Init(path, g_FileSystemName);
        IFileSystem* rootFs = nullptr;
        Genresult created = 0;
        if (factory != nullptr)
            created = factory->CreateInstance(reinterpret_cast<Aggdesc*>(&rootDesc),
                                              (void**)(&rootFs));
        else
            created = DACOM_Acquire()->CreateInstance(reinterpret_cast<Aggdesc*>(&rootDesc),
                                                      (void**)(&rootFs));
        if (created < 0)
        {
            if (rootFs != nullptr)
            {
                rootFs->Release();
                rootFs = nullptr;
            }
            partIndex += 1;
            continue;
        }

        char baseName[0x104];
        std::strncpy(baseName, std::strrchr(path, '\\') + 1, 0x104);
        char* dot = std::strchr(baseName, '.');
        dot[0] = '\0';
        dot[1] = '\0';
        char skelName[0x100];
        _snprintf(skelName, 0x100, "skel_%s", baseName);

        Skeleton* skel = ConstructSkeleton();
        if (!skel->Load(skelName, rootFs))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", g_FdumpFileDeformableObject, 0xB0,
                  "couldnt load skeleton");
        }
        else
        {
            FLODHolder* holder = new FLODHolder;
            holder->Init();
            if (!holder->AttachSkeleton(skel))
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", g_FdumpFileDeformableObject, 0xB8,
                      "couldnt create skeleton");
            }
            else
            {
                float fractions[8];
                int lodCap = 0;
                if (rootFs->OpenNode("MultiLevel") != 0)
                {
                    unsigned int wanted = 8;
                    FileSystemDesc fractionDesc;
                    fractionDesc.Init("Fractions", g_FileSystemName);
                    const int handle = rootFs->OpenByDesc(&fractionDesc);
                    if (handle != -1)
                    {
                        const unsigned int available =
                            rootFs->GetSize((unsigned long)handle, 0) >> 2;
                        if (available < wanted)
                            wanted = available;
                        unsigned long got = 0;
                        rootFs->Read((unsigned long)handle, fractions, wanted * 4, &got,
                                     0);
                        lodCap = (int)wanted;
                        rootFs->CloseFile((unsigned long)handle);
                    }
                }
                else
                {
                    lodCap = 1;
                    fractions[0] = 1.0f;
                }
                if (lodCap > entry->LODCount)
                    lodCap = entry->LODCount;

                if (lodCap <= 0)
                {
                    entry->LODCount = 0;
                    g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", g_FdumpFileDeformableObject,
                          0xD7, "no meshes found");
                }
                else
                {
                    CDeformMesh* loaded[8];
                    int loadedCount = 0;
                    WIN32_FIND_DATAA findData;
                    const int finder = FsFindFirst(rootFs, "Mesh*", &findData);
                    if (finder != -1)
                    {
                        unsigned int lodIndex = 0;
                        for (;;)
                        {
                            bool skip = false;
                            if (lodIndex == 0)
                                skip = (entry->Flags & 2) == 2;
                            else if ((entry->Flags & 1) == 1)
                                break;
                            if (!skip)
                            {
                                FileSystemDesc meshDesc;
                                meshDesc.Init(findData.cFileName, g_FileSystemName);
                                meshDesc.FindHandle = (unsigned long)finder;
                                IFileSystem* meshFs = nullptr;
                                bool full = false;
                                if (rootFs->CreateInstance(reinterpret_cast<Aggdesc*>(&meshDesc),
                                                           (void**)(&meshFs)) >= 0)
                                {
                                    dot[0] = (char)('0' + lodIndex);
                                    const unsigned char skinned =
                                        (lodIndex < entry->LODLimit) ? 1 : 0;
                                    CDeformMesh* mesh = LoadDeformMesh(holder, meshFs, baseName, skinned);
                                    if (mesh != nullptr)
                                    {
                                        loaded[loadedCount] = mesh;
                                        entry->LODs[loadedCount].Fraction = fractions[lodIndex];
                                        loadedCount += 1;
                                        full = loadedCount >= lodCap;
                                    }
                                }
                                if (meshFs != nullptr)
                                    meshFs->Release();
                                if (full)
                                    break;
                            }
                            lodIndex += 1;
                            if (lodIndex == 0)
                                break;
                            if (FsFindNext(rootFs, finder, &findData) == 0)
                                break;
                        }
                        FsFindClose(rootFs, finder);
                    }
                    entry->LODCount = loadedCount;
                    if (!m_PartArray[partIndex].BindMeshes(holder, loaded, loadedCount))
                    {
                        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s",
                              g_FdumpFileDeformableObject, 0x11F, "warning: couldnt create part.");
                    }
                }
            }
        }
        // The skeleton reference taken by the ctor, then RootFs.
        skel->Release();
        if (rootFs != nullptr)
        {
            rootFs->Release();
            rootFs = nullptr;
        }
        partIndex += 1;
    }

    HardpointConnectContext context;
    context.Hardpoint = nullptr;
    if (g_Engine->QueryInterface(Iids::g_Hardpoint, (void**)(&context.Hardpoint)) < 0)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", g_FdumpFileDeformableObject, 0x2B,
              "Deform: Unable to acquire IID_IHardpoint, unable to continue");
    }
    WalkHardpoints(&HardpointConnectCallback, &context);

    partIndex = 0;
    while (partIndex < m_PartCount)
    {
        FLODHolder* lod = m_PartArray[partIndex].GetLOD();
        int bone = 1;
        while (bone < lod->GetBindCursor())
        {
            CBoneRuntime* slot = &lod->GetBoneSlots()[bone];
            if (g_Engine->GetInstanceParent(slot->GetInstance()) == INVALID_INSTANCE_INDEX)
            {
                g_Engine->DestroyInstance(slot->GetInstance());
                slot->SetInstance(INVALID_INSTANCE_INDEX);
            }
            bone += 1;
        }
        partIndex += 1;
    }

    if (context.Hardpoint != nullptr)
    {
        context.Hardpoint->Release();
        context.Hardpoint = nullptr;
    }
    return true;
}

void CDeformInstance::UnlinkListNode(IkListNode* node)
{
    if (node->Prev == nullptr)
        m_ListHead = node->Next;
    else
        node->Prev->Next = node->Next;
    if (node->Next == nullptr)
        m_ListTail = node->Prev;
    else
        node->Next->Prev = node->Prev;
    m_ListCount -= 1;
}

// FUN_065f3ed0 (thiscall on the instance).
void CDeformInstance::Teardown()
{
    IkListNode* node = m_ListHead;
    while (node != nullptr)
    {
        if (node->Active != 0)
        {
            if (node->Event != nullptr)
                delete node->Event;                              // FUN_065fbf40 + operator delete
            node->Event = nullptr;
        }
        else
        {
            g_Animation->DestroyScript(node->Event);
            node->Event = reinterpret_cast<CIkEvent*>(((ptrdiff_t)-1));
        }
        node = node->Next;
    }
    while (m_ListCount != 0)
    {
        IkListNode* head = m_ListHead;
        UnlinkListNode(head);
        delete head;
    }

    if (m_PartArray != nullptr)
    {
        InstanceIndex root = m_PartArray[0].GetLOD()->GetBoneSlots()[0].GetInstance();
        if (root != INVALID_INSTANCE_INDEX)
            g_Engine->DestroyInstance(root);
        int* header = (int*)m_PartArray - 1;
        int index = *header;
        while (index > 0)
        {
            index -= 1;
            m_PartArray[index].Reset();
        }
        delete[] (unsigned char*)header;
        m_PartArray = nullptr;
    }
    m_PartCount = 0;
}

// The root-bone read retail inlines at several sites; m_PartArray (+8) is the only test.
InstanceIndex FirstBoneInstance(CDeformInstance* instance)
{
    if (instance->GetPartArray() == nullptr)
        return INVALID_INSTANCE_INDEX;
    return instance->GetPartArray()[0].GetLOD()->GetBoneSlots()[0].GetInstance();
}


// FUN_065f4070 (thiscall on the instance: Unused, Camera, OutLod, RenderArg, Flags).
void CDeformInstance::DrawParts(void* /*Unused*/, ICamera* camera, int* outLOD, void* renderArg,
                                unsigned long flags)
{
    *outLOD = 0;
    if (m_PartCount <= 0)
        return;
    static_assert(sizeof(ICamera*) == sizeof(float), "the radius shares the camera's slot");
    float radius;
    BitCopy(radius, camera);
    Vector center = {0.0f, 0.0f, 0.0f};
    int index = 0;
    do
    {
        DeformPart* const part = &m_PartArray[index];
        part->BoundSphere(&radius, &center);
        const Transform* const view = camera->GetViewTransform();
        Vector viewCenter;
        AcquireMathEngine()->TransformXform(viewCenter,
                                            *view,
                                            center); // +0x28
        Vector probe = viewCenter;
        const int rank = camera->ClassifySphere(&probe, radius);
        if (rank > 2)
            part->DrawLive(camera, renderArg);
        if (index == 0)
            *outLOD = rank;
        else if (*outLOD != rank)
        {
            if (*outLOD < rank)
                *outLOD = rank;
            if (*outLOD >= 3)
                *outLOD = 3;
        }
        index += 1;
    } while (index < m_PartCount);

    if (*outLOD < 3)
        return;
    const InstanceIndex bone = FirstBoneInstance(this);
    // Submit the root instance and merge its renderer rank into the LOD result.
    const int rank = g_Renderer->RenderInstance(
        camera, bone, 1.0f, flags | DRAW_NO_CULL | DRAW_PICK_SWITCH, nullptr, renderArg);
    if (*outLOD == rank)
        return;

    if (*outLOD < rank)
        *outLOD = rank;
    if (*outLOD >= 3)
        *outLOD = 3;
}


void CDeformInstance::LinkListNode(IkListNode* node)
{
    IkListNode* oldTail = m_ListTail;
    m_ListTail = node;
    if (oldTail == nullptr)
        m_ListHead = node;
    else
        oldTail->Next = node;
    node->Prev = oldTail;
    node->Next = nullptr;
    m_ListCount += 1;
}

// FUN_065f41d0 (thiscall on the instance, nine stack arguments).
int CDeformInstance::PlayAnim(void* name, void* extra, void* argC, void* argD, void* argE,
                              void* argF, void* argG, void* argH, void* scriptOrNull)
{
    SweepExpiredList();
    int boneHandle = -1;
    if (m_PartArray != nullptr)
        boneHandle = (int)(
            (ptrdiff_t)(m_PartArray[0].GetLOD()->GetBoneSlots()[0].GetInstance()));
    void* script = scriptOrNull;
    if (script == nullptr)
        script = m_DefaultScript;
    const int handle = (int)(g_Animation->PlayScript(
        name, boneHandle, (const char*)extra,
        this, script));
    if (handle == -1)
        return -1;

    CBoneRuntime* bone = m_PartArray[0].GetLOD()->GetBoneSlots();
    const Vector* bonePos =
        &bone->GetLocalTransform().translation;
    Vector vec = {0.0f, 0.0f, 0.0f};
    const float argCFloat = FloatFromOpaqueDword(argC);
    if (argCFloat > 0.0f)
    {
        IRootData* root = nullptr;
        if (g_Animation->QueryInterface(Iids::g_RootData, (void**)&root) == 0)
        {
            // Retail pushes, last first: 1.0f, ArgF, ArgD, ArgE, ArgC, ArgG, &Vec, Handle.
            const unsigned char touched = root->Eval(
                (unsigned long)handle, &vec,
                (unsigned long)((ptrdiff_t)argG), argCFloat,
                FloatFromOpaqueDword(argE), argD, argF, 1.0f);
            if (touched != 0)
            {
                vec.z = 0.0f;
                vec.x = 0.0f;
            }
        }
        if (root != nullptr)
            root->Release();
    }
    float durationOut = 0.0f;
    float y = 0.0f;
    if (g_Animation->GetNamedDurationOut(name, (const char*)extra, &durationOut) != 0)
        y = durationOut + m_BaseHeight;
    else
        y = m_RootHeightOffset + m_BaseHeight;
    Vector pos;
    pos.x = bonePos->x + vec.x;
    pos.y = vec.y + y;
    pos.z = bonePos->z + vec.z;

    float quat[4];
    float upAxis[3];
    const float twist = FloatFromOpaqueDword(argH);
    if (twist < 0.0f)
    {
        float row[3];
        WriteVec3(row, bone->GetLocalTransform().rotation.e[0][2], bone->GetLocalTransform().rotation.e[1][2], bone->GetLocalTransform().rotation.e[2][2]);
        const float angle = (float)(
            std::atan2((double)row[0], (double)row[2]));
        WriteVec3(upAxis, 0.0f, 1.0f, 0.0f);
        AxisAngleToQuat(quat, upAxis, angle);
    }
    else
    {
        const double half = (double)twist * 0.5;
        WriteVec3(upAxis, 0.0f, 1.0f, 0.0f);
        quat[0] = (float)(std::cos(half));
        const float scale = (float)(std::sin(half) / std::sqrt(1.0));
        ScaleVec3(&quat[1], upAxis, scale);
    }

    Transform xform;
    CI3DMathEngine* math = AcquireMathEngine();
    math->QuaternionToMatrix(xform.rotation,
                             *reinterpret_cast<const Quaternion*>(quat)); // +0x54
    xform.translation = pos;
    const long applied = (long)(g_Animation->EvalPlayback(
        (unsigned long)handle,
        (unsigned long)((ptrdiff_t)argG), argCFloat,
        FloatFromOpaqueDword(argE), argD, argF, AsOpaqueDword(1.0f), &xform));
    if (applied < 0)
    {
        g_Animation->DestroyScript((void*)((ptrdiff_t)handle));
        return -1;
    }

    IkListNode* node = new IkListNode;
    node->Active = 0;
    LinkListNode(node);
    node->Event = reinterpret_cast<CIkEvent*>(((ptrdiff_t)handle));
    node->StartHeight = y;
    return handle;
}

// FUN_065f4580 (thiscall).
void WriteVec3(float* dest, float x, float y, float z)
{
    dest[0] = x;
    dest[1] = y;
    dest[2] = z;
}

// FUN_065f45a0.
void ScaleVec3(float* out, const float* in, float scale)
{
    out[0] = in[0] * scale;
    out[1] = in[1] * scale;
    out[2] = in[2] * scale;
}

// Helpers local to this file.
namespace
{
    // FUN_065f45d0 (thiscall on the quaternion {w,x,y,z}: Axis, Angle).
    void AxisAngleToQuat(float* quat, const float* axis, float angle)
    {
        const double half = (double)angle * 0.5;
        const double length = std::sqrt((double)axis[0] * axis[0] +
                                        (double)axis[1] * axis[1] +
                                        (double)axis[2] * axis[2]);
        const float scale = (float)(std::sin(half) / length);
        quat[0] = (float)(std::cos(half));
        quat[1] = scale * axis[0];
        quat[2] = scale * axis[1];
        quat[3] = scale * axis[2];
    }
} // namespace

// FUN_065f4660 (thiscall: Name, Extra, Time, ArgD, ArgE, ArgF, ArgG, ArgH, Joint).
int CDeformInstance::PlayAnimChain(void* name, void* extra, void* argC, void* argD, void* argE,
                                   void* argF, void* argG, void* argH, InstanceIndex joint)
{
    const Vector* jointPos = g_Engine->GetInstancePosition(joint);
    float startPos[3];
    startPos[0] = jointPos->x;
    startPos[1] = jointPos->y;
    startPos[2] = jointPos->z;

    const int playHandle =
        PlayAnim(name, extra, argC, argD, argE, argF, argG, argH, nullptr);
    const unsigned long play = (unsigned long)playHandle;
    const float time = FloatFromOpaqueDword(argC);

    const InstanceIndex stop = FirstBoneInstance(this);

    // EngBase FAnimBindOut {Kind, Sink, SinkContext, Instance}; +0x10 of the frame is outside it.
    unsigned long query[4];
    query[0] = 0;
    query[1] = 0;
    query[2] = 0;
    query[3] = 0xFFFFFFFF;

    std::vector<const EngineJointBlock*> relatives;
    std::vector<Quaternion> chainQuats;
    InstanceIndex cursor = joint;
    while (cursor != stop)
    {
        const InstanceIndex parent = g_Engine->GetInstanceParent(cursor);
        relatives.push_back(g_Engine->GetInstanceRelative(cursor));
        query[3] = (unsigned long)((ptrdiff_t)cursor);
        const unsigned long channel = g_Animation->FindObject(play, query);
        IChannelArchetype* archetype = nullptr;
        g_Channel->GetObject(channel, (void**)(&archetype));
        unsigned long flags = 0;
        archetype->GetFlags(&flags);
        const unsigned char* keyA = nullptr;
        const unsigned char* keyB = nullptr;
        float alpha = 0.0f;
        archetype->Sample(time, &keyA, &keyB, &alpha);
        archetype->Release();
        Quaternion quat;
        AcquireMathEngine()->QuatSlerp(quat, *reinterpret_cast<const Quaternion*>(keyA),
                                       *reinterpret_cast<const Quaternion*>(keyB), alpha);
        chainQuats.push_back(quat);
        cursor = parent;
    }
    const int chainCount = (int)(chainQuats.size());

    query[3] = (unsigned long)((ptrdiff_t)stop);
    query[0] = 1;
    const unsigned long rootChannel = g_Animation->FindObject(play, query);
    IChannelArchetype* rootArchetype = nullptr;
    g_Channel->GetObject(rootChannel, (void**)(&rootArchetype));
    unsigned long rootFlags = 0;
    rootArchetype->GetFlags(&rootFlags);
    const unsigned char* rootA = nullptr;
    const unsigned char* rootB = nullptr;
    float rootAlpha = 0.0f;
    rootArchetype->Sample(time, &rootA, &rootB, &rootAlpha);
    const float* const posA = (const float*)rootA;
    const float* const posB = (const float*)rootB;

    float diff[3];
    SubVec3(diff, posB, posA);
    float tail[3];
    ScaleVec3(tail, diff, rootAlpha);
    float accum[3];
    WriteVec3(accum, tail[0] + posA[0], tail[1] + posA[1], tail[2] + posA[2]);

    Quaternion rootQuat;
    AcquireMathEngine()->QuatSlerp(rootQuat, reinterpret_cast<const PosQuatSample*>(rootA)->Quat,
                                   reinterpret_cast<const PosQuatSample*>(rootB)->Quat, rootAlpha);
    rootArchetype->Release();

    Matrix rot;
    AcquireMathEngine()->QuaternionToMatrix(rot, rootQuat);
    Matrix running = rot;
    int index = chainCount - 1;
    while (index >= 0)
    {
        Matrix step;
        AcquireMathEngine()->QuaternionToMatrix(step, chainQuats[index]);
        const EngineJointBlock* const relative = relatives[index];
        Matrix mul;
        AcquireMathEngine()->MulMatrix(mul, running, step);
        AcquireMathEngine()->MulMatrix(rot, mul,
                                       relative->Orient);
        Vector xfA;
        AcquireMathEngine()->TransformMatrix(xfA, rot,
                                             relative->ChildPos);
        Vector xfB;
        AcquireMathEngine()->TransformMatrix(xfB, running,
                                             relative->ParentPos);
        const float sumZ =
            (float)((double)xfB.z + (double)accum[2]);
        const float x = (float)(
            (double)xfB.x + (double)accum[0] - (double)xfA.x);
        const float y = (float)(
            (double)xfB.y + (double)accum[1] - (double)xfA.y);
        const float z = (float)((double)sumZ - (double)xfA.z);
        accum[0] = x;
        accum[1] = y;
        accum[2] = z;
        tail[0] = x;
        tail[1] = y;
        tail[2] = z;
        running = rot;
        index -= 1;
    }

    const float* const bonePos = &m_PartArray[0].GetLOD()->GetBoneSlots()[0].GetLocalTransform().translation.x;
    const float diffZ = (float)((double)startPos[2] - bonePos[2]);
    Vector delta;
    delta.x = (float)((double)startPos[0] - bonePos[0] -
                                  (double)tail[0]);
    delta.y = (float)((double)startPos[1] - bonePos[1] -
                                  (double)tail[1]);
    delta.z = (float)((double)diffZ - (double)tail[2]);
    g_Animation->AddOverlayPos(play, &delta);
    return playHandle;
}

// FUN_065f4c50.
void SubVec3(float* out, const float* a, const float* b)
{
    out[0] = a[0] - b[0];
    out[1] = a[1] - b[1];
    out[2] = a[2] - b[2];
}

// Helpers local to this file.
namespace
{
    // The payload teardown every list walker inlines. An inactive node holds a script handle, which
    // goes to IAnimation2 +0x28 (DestroyScript) with no test.
    void DestroyNodePayload(IkListNode* node)
    {
        if (node->Active != 0)
        {
            CIkEvent* event = node->Event;
            if (event != nullptr)
                delete event;                                        // FUN_065fbf40 + operator delete
            node->Event = nullptr;
            return;
        }
        g_Animation->DestroyScript(node->Event);
        node->Event = reinterpret_cast<CIkEvent*>(((ptrdiff_t)-1));
    }
} // namespace

// The payload teardown, then the inlined unlink and operator delete.
void CDeformInstance::DeleteListNode(IkListNode* node)
{
    DestroyNodePayload(node);
    UnlinkListNode(node);
    delete node;
}

// FUN_065f4c80. No test of the instance.
void CDeformInstance::DestroyAllList()
{
    IkListNode* node = m_ListHead;
    while (node != nullptr)
    {
        IkListNode* next = node->Next;
        DeleteListNode(node);
        node = next;
    }
}

// FUN_065f4d30: only the first node whose handle matches goes.
void CDeformInstance::DestroyListByHandle(int handle)
{
    IkListNode* node = m_ListHead;
    while (node != nullptr)
    {
        IkListNode* next = node->Next;
        const int stored = (int)((ptrdiff_t)node->Event);
        if (stored == handle)
        {
            DeleteListNode(node);
            return;
        }
        node = next;
    }
}

// FUN_065f4de0.
void CDeformInstance::SweepExpiredList()
{
    IkListNode* node = m_ListHead;
    while (node != nullptr)
    {
        IkListNode* next = node->Next;
        bool drop = false;
        if (node->Active != 0)
        {
            CIkEvent* event = node->Event;
            if ((event->m_StateFlags & IK_STATE_STOPPED) != 0 &&
                (unsigned char)(g_Channel->InMixer((unsigned long)(
                    (ptrdiff_t)event->m_Channels[0]))) == 0)
                drop = true;
        }
        else if (g_Animation->FilterObjects(node->Event) != 0)
            drop = true;
        if (drop)
            DeleteListNode(node);
        node = next;
    }
    if (m_ListCount == 0)
    {
        m_RootHeightOffset = m_PartArray[0].GetLOD()->GetBoneSlots()[0].GetLocalTransform().translation.y - m_BaseHeight;
    }
}

// IChannelSink slot 0 (called by EngBase FUN_0661b420), FUN_065f5210.
void DACOM_API CDeformInstance::OnKeys(unsigned long channelKey, void* context,
                                       ChannelKeyBatch* batch)
{
    if (m_ForwardSink == nullptr)
        return;
    unsigned long cookie = 0;
    IkListNode* node = m_ListHead;
    while (node != nullptr)
    {
        if (node->Active == 0)
        {
            const unsigned long handle =
                (unsigned long)((ptrdiff_t)node->Event);
            if (g_Animation->HasObject(handle, AsOpaqueDword(channelKey)) != 0)
            {
                g_Animation->GetFirstInstanceField(handle, &cookie);
                break;
            }
        }
        node = node->Next;
    }
    m_ForwardSink->OnKeys(cookie, context, batch);
}

// IChannelSink slot 1, LAB_065f5290: tail-jumps to m_ForwardSink's slot 1.
void DACOM_API CDeformInstance::OnOpaqueNotification(void* a, void* b)
{
    if (m_ForwardSink == nullptr)
        return;
    m_ForwardSink->OnOpaqueNotification(a, b);
}

// IChannelSink slot 2 (called by EngBase FUN_0661b420), LAB_065f52b0.
void DACOM_API CDeformInstance::OnLoop(unsigned long channelKey, Transform* xform, void* context)
{
    int handle = -1;
    IkListNode* node = m_ListHead;
    while (node != nullptr)
    {
        if (node->Active == 0)
        {
            const unsigned long stored =
                (unsigned long)((ptrdiff_t)node->Event);
            if (g_Animation->HasObject(stored, AsOpaqueDword(channelKey)) != 0)
            {
                handle = (int)stored;
                break;
            }
        }
        node = node->Next;
    }
    if (node == nullptr)
        return;

    float duration = 0.0f;
    float height = 0.0f;
    if (g_Animation->GetDurationIfNamed((unsigned long)handle, &duration) != 0)
        height = duration + m_BaseHeight;
    else
        height = m_RootHeightOffset + m_BaseHeight;
    xform->translation.y = height;
    const double half =
        std::atan2((double)xform->rotation.e[0][2], (double)xform->rotation.e[2][2]) *
        0.5;
    const float sinScaled = (float)(std::sin(half) / std::sqrt(1.0));
    Quaternion quat;
    quat.w = (float)(std::cos(half));
    const float side = sinScaled * 0.0f;
    WriteVec3(&quat.x, side, sinScaled, side);
    Matrix mat;
    CI3DMathEngine* math = AcquireMathEngine();
    math->QuaternionToMatrix(mat,
                             quat); // +0x54
    xform->rotation = mat;
    if (m_ForwardSink == nullptr)
        return;
    m_ForwardSink->OnLoop(channelKey, xform, context);
}

// The Euler rebuild FUN_065f5400 and FUN_065fb900 inline.
void IkEulerRebuild(Matrix* out, float yaw, float pitch, float roll)
{
    const double sinY = std::sin((double)yaw);
    const double cosY = std::cos((double)yaw);
    const double sinP = std::sin((double)pitch);
    const double cosP = std::cos((double)pitch);
    const double sinR = std::sin((double)roll);
    const double cosR = std::cos((double)roll);
    const double sinPSinY = sinP * sinY;
    const float sinRCosY = (float)(sinR * cosY);
    const float cosRCosY = (float)(cosR * cosY);
    out->e[0][0] = (float)(cosR * cosP);
    out->e[0][1] = (float)(sinPSinY * cosR - (double)sinRCosY);
    out->e[0][2] = (float)((double)cosRCosY * sinP + sinR * sinY);
    out->e[1][0] = (float)(sinR * cosP);
    out->e[1][1] = (float)(sinPSinY * sinR + (double)cosRCosY);
    out->e[1][2] = (float)((double)sinRCosY * sinP - cosR * sinY);
    out->e[2][0] = (float)-sinP;
    out->e[2][1] = (float)(cosP * sinY);
    out->e[2][2] = (float)(cosP * cosY);
}

// Constants local to this file.
namespace
{
    const char* const g_StartAimBlocked = "deform::start_aim(): instance blocked -- exiting";
} // namespace

void IkMathQuatToMatrix(Matrix* out, const Quaternion* quat)
{
    AcquireMathEngine()->QuaternionToMatrix(*out,
                                            *quat); // +0x54
}

// The StartAim descriptor FUN_065f5400 reads is DeformAimDesc (IDeformable.h); +0x00 is not read,
// rootPart is the chain root (the walk stops there), endPart the end joint (the walk starts
// there), TargetPos the point or direction, TargetOrient the orientation target. LockCount
// joint ids follow the struct at +0x20.

// The seven-dword play header IChannel::Play reads (EngBase's FPlayHeader).
struct IkPlayHeader
{
    float StartTime;             // [0]
    unsigned long LoopFlags;     // [1]
    float Rate;                  // [2]
    void* BlendDuration;         // [3] the blend time slot; AllocAimEvent passes its PlayExtra dword
    float Scale;                 // [4]
    float TranslationScale;      // [5]
    const ::Transform* PlayTransform; // [6]
};
static_assert(sizeof(IkPlayHeader) == 7 * 4, "play header is seven dwords");

// FUN_065f5400 (thiscall on the instance: Desc, PlayExtra).
IkListNode* CDeformInstance::AllocAimEvent(const unsigned char* desc, void* playExtra)
{
    const DeformAimDesc* const aim = reinterpret_cast<const DeformAimDesc*>(desc);
    int bindB = -1;
    if (m_PartArray != nullptr)
        bindB = (int)((ptrdiff_t)(m_PartArray[0].GetLOD()->GetBoneSlots()[0].GetInstance()));

    std::vector<int> chain;
    unsigned char sphereAxis = 0;
    int cursor = aim->EndPart;
    if (cursor != aim->RootPart)
    {
        int parent = 0;
        do
        {
            if (g_Animation != nullptr)
            {
                unsigned char blocked = 0;
                g_Animation->HasHandle((unsigned long)cursor, &blocked);
                if (blocked != 0)
                {
                    int walkBack = aim->EndPart;
                    while (walkBack != cursor)
                    {
                        g_Animation->HasAnyHandle((unsigned long)walkBack);
                        walkBack = (int)((ptrdiff_t)(
                            g_Engine->GetInstanceParent(walkBack)));
                    }
                    g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", g_FdumpFileDeformableObject, 0x44D,
                          g_StartAimBlocked);
                    return reinterpret_cast<IkListNode*>(((ptrdiff_t)-1));
                }
                g_Animation->RegisterHandle((unsigned long)cursor);
            }
            chain.push_back(cursor);
            const InstanceIndex cursorInstance = cursor;
            parent = (int)((ptrdiff_t)(g_Engine->GetInstanceParent(cursorInstance)));
            const EngineJointBlock* relative = g_Engine->GetInstanceRelative(cursorInstance);
            if (relative->Type == JOINT_TYPE_SPHERE)
            {
                const Vector* axis = &relative->ChildPos;
                sphereAxis = 1;
                const double x = (double)axis->x;
                const double y = (double)axis->y;
                const double z = (double)axis->z;
                const double length = std::sqrt(x * x + y * y + z * z);
                if (!(length > 1.0e-5))
                    sphereAxis = 0;
            }
            cursor = parent;
        } while (parent != aim->RootPart);
    }
    const int count = (int)(chain.size());
    std::vector<int> jointIDs(chain.size());
    for (int index = 0; index < count; ++index)
        jointIDs[index] = chain[count - 1 - index];

    IkListNode* node = new IkListNode;
    std::memset(node, 0, sizeof(IkListNode));
    node->Active = 0;
    node->Event = reinterpret_cast<CIkEvent*>(((ptrdiff_t)-1));
    LinkListNode(node);
    node->Active = 1;

    // operator new 0x44 (not cleared), then the inlined constructor (vtable 06601340).
    CIkEvent* event = new CIkEvent;
    event->m_TargetB = aim->TargetOrient;
    event->m_StateFlags = (unsigned char)(event->m_StateFlags & (unsigned char)~IK_STATE_STOPPED);
    event->m_TargetA = aim->TargetPos;
    event->m_ApplyTick = 0;
    node->Event = event;
    event->m_Owner = node;

    const size_t count4 = (size_t)count * 4;
    event->m_JointIDs = (int*)new unsigned char[count4];
    if (count > 0)
        std::memcpy(event->m_JointIDs, &jointIDs[0], count4);
    event->m_Channels = (void**)new unsigned char[count4];
    event->m_Quats = new Quaternion[count];
    event->m_AimFlags = aim->Flags;
    event->m_StartJoint = aim->RootPart;
    event->m_EndJoint = aim->EndPart;
    event->m_BindMats = new Matrix[count];
    event->m_LockBytes = new unsigned char[(size_t)count];
    std::memset(event->m_LockBytes, 0, (size_t)count);
    event->m_Damping = aim->Damping;
    event->m_LockCount = aim->LockCount;

    if (!event->SetJointCount((unsigned int)count))
    {
        StopAimNode(node);
        return reinterpret_cast<IkListNode*>(((ptrdiff_t)-1));
    }

    IkPlayHeader playHeader;
    playHeader.StartTime = 0.0f;
    playHeader.LoopFlags = (aim->Flags >> 1) & 0x80;
    playHeader.Rate = 1.0f;
    playHeader.BlendDuration = playExtra;
    playHeader.Scale = 1.0f;
    playHeader.TranslationScale = 1.0f;
    playHeader.PlayTransform = nullptr;
    unsigned long createCookie[4];
    createCookie[0] = 0;
    createCookie[1] = 0;
    createCookie[2] = 0;
    createCookie[3] = (unsigned long)-1;
    for (int index = 0; index < count; ++index)
    {
        const int jointID = jointIDs[index];
        const InstanceIndex jointInstance = jointID;
        createCookie[3] = (unsigned long)jointID;
        const unsigned long key = g_Channel->CreateTyped(
            event, 4, createCookie, (void*)((ptrdiff_t)bindB));
        event->m_Channels[index] = (void*)((ptrdiff_t)key);
        g_Channel->Play(key, reinterpret_cast<float*>(&playHeader));

        const EngineJointBlock* relative = g_Engine->GetInstanceRelative(jointInstance);
        // (hi + lo) * 0.5 (DAT_06601338) in double, rounded to float once.
        const float yaw = (float)(
            ((double)relative->YawMax + (double)relative->YawMin) * 0.5);
        const float pitch = (float)(
            ((double)relative->PitchMax + (double)relative->PitchMin) * 0.5);
        const float roll = (float)(
            ((double)relative->RollMax + (double)relative->RollMin) * 0.5);
        // Written into m_BindMats[i], then overwritten whole below before anything reads it;
        // retail does both.
        IkEulerRebuild(&event->m_BindMats[index], yaw, pitch, roll);

        // Retail's target is [E+0x78] with the matrix at [E+0x88]: a loose joint (seven
        // floats from EngBase's GetJointParams) runs into the matrix slot before
        // QuaternionToMatrix rewrites it, so the buffer here holds seven.
        float jointQuat[7];
        g_Engine->GetJointParams(jointInstance, 0, jointQuat);
        Matrix liveMat;
        IkMathQuatToMatrix(&liveMat, reinterpret_cast<const Quaternion*>(jointQuat));
        event->m_BindMats[index] = liveMat;

        const int lockCount = aim->LockCount;
        const int* lockIDs = reinterpret_cast<const int*>(aim + 1);
        for (int lock = 0; lock < lockCount; ++lock)
        {
            if (lockIDs[lock] == jointID)
            {
                event->m_LockBytes[index] = 1;
                break;
            }
        }
    }
    event->m_StateFlags = (unsigned char)((((sphereAxis << 1) ^ event->m_StateFlags) & 2) ^
                                                event->m_StateFlags);
    return node;
}

// FUN_065f5950 (thiscall; the instance in ECX is never read).
void CDeformInstance::StopAimNode(IkListNode* node)
{
    if (node == reinterpret_cast<IkListNode*>(((ptrdiff_t)-1)))
        return;
    node->Event->m_StateFlags = (unsigned char)(node->Event->m_StateFlags | 1);
    if (g_Animation == nullptr)
        return;
    int cursor = node->Event->m_EndJoint;
    while (cursor != node->Event->m_StartJoint)
    {
        g_Animation->HasAnyHandle((unsigned long)cursor);
        cursor = (int)((ptrdiff_t)(
            g_Engine->GetInstanceParent(cursor)));
    }
}

// Context for the LAB_065f59b0 thunk.
struct HardpointWalkCtx
{
    HardpointUserFn UserFn;
    void* UserData;
    InstanceIndex BoneInst;
};

// Helpers local to this file.
namespace
{
    // LAB_065f59b0 (cdecl): calls UserFn(bone instance, name, user data). The first argument is the
    // hardpoint's NAME, not a blob (HardpointEnumProc).
    void __cdecl HardpointWalkThunk(char const* name, void* context)
    {
        HardpointWalkCtx* ctx = static_cast<HardpointWalkCtx*>(context);
        ctx->UserFn(ctx->BoneInst, name, ctx->UserData);
    }
} // namespace

// FUN_065f59d0 (thiscall on the instance: UserFn, UserData).
unsigned char CDeformInstance::WalkHardpoints(HardpointUserFn userFn, void* userData)
{
    IHardpoint* hardpoint = nullptr;
    if (g_Engine->QueryInterface(Iids::g_Hardpoint, (void**)(&hardpoint)) < 0)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", g_FdumpFileDeformableObject, 0x4EF,
              "Deform: Unable to acquire IID_IHardpoint, unable to continue");
        if (hardpoint != nullptr)
            hardpoint->Release();
        return 0;
    }

    int partIndex = 0;
    while (partIndex < m_PartCount)
    {
        FLODHolder* lod = m_PartArray[partIndex].GetLOD();
        int bone = 0;
        while (bone < lod->GetBindCursor())
        {
            HardpointWalkCtx ctx;
            ctx.UserFn = userFn;
            ctx.UserData = userData;
            ctx.BoneInst = lod->GetBoneSlots()[bone].GetInstance();
            hardpoint->EnumerateHardpoints(
                &HardpointWalkThunk,
                (ptrdiff_t)(lod->GetSkeleton()->Bones[bone].Parent),
                &ctx);
            bone += 1;
        }
        partIndex += 1;
    }
    if (hardpoint != nullptr)
        hardpoint->Release();
    return 1;
}
