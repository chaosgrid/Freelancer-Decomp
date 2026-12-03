// The Deformable component: DllMain and factory registration, the IDeformable / IEngineComponent
// entry points, and the skeleton, bone runtime and LOD holder that bind a skeleton to EngBase
// bone instances.
//
// Retail: Deformable2.dll, Src\Deformable2\Deformable.cpp.

#include "Deformable2Internal.h"
#include "EyeMaterial.h"
#include "Render/ICamera.h"
#include "Port/MsvcrtCompat.h"
#include "Port/BitCast.h"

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

static void ReleaseRenderCaches();

namespace
{

    void LogDeformError(int line, const char* message)
    {
        if (g_Fdump != nullptr)
        {
            // .data:06602070: the __FILE__ of the three Initialize sites (lines 0xB5, 0xCC, 0xF4).
            g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
                  "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Deformable2\\Deformable.cpp",
                  line, message);
        }
    }

    void ReleaseInterface(IDAComponent*& pointer)
    {
        if (pointer == nullptr)
            return;
        pointer->Release();
        pointer = nullptr;
    }

    template <typename T>
    void ReleaseInterface(T*& pointer)
    {
        IDAComponent* component = pointer;
        ReleaseInterface(component);
        pointer = nullptr;
    }

}

// FUN_065f1030 (thiscall: InverseRoot).
void CBoneRuntime::ComposeWorldMatrix(const Transform* inverseRoot)
{
    Transform local;
    AcquireMathEngine()->MulTransform(
        local,
        m_LocalTransform,
        m_Source->boneToRoot); // +0x1C
    Transform localCopy = local;
    Transform world;
    AcquireMathEngine()->MulTransform(world,
                                      *inverseRoot,
                                      localCopy); // +0x1C
    m_WorldMatrix = world;
}

// EngBase's IEngine, acquired by QI. Every slot this module calls (+0x20, +0x24,
// +0x30, +0x3C, +0x48, +0x60) is IEngine's.
IEngine* g_Engine = nullptr;

// FUN_065f10c0: IEngine +0x3C on each loaded bone's +0 handle, then on +0x1e80 --
// unconditionally, -1 included (a skeleton whose FUN_065f1100 failed still passes its -1 here).
void Skeleton::DestroyHandles()
{
    int index = 0;
    while (index < m_BoneCount)
    {
        g_Engine->ReleaseHandle(
            m_Bones[index].parent);
        index += 1;
    }
    g_Engine->ReleaseHandle(m_EngineHandle);
}

// DAT_06603150 / DAT_06603154, set by FUN_065f1d90.
static bool (__cdecl* g_BoneLinkFn)(InstanceIndex, int, FLODHolder*) = nullptr;

// FUN_065f1100 (thiscall on the skeleton: Name, Fs).
bool Skeleton::Load(const char* name, IFileSystem* fs)
{
    WIN32_FIND_DATAA findData;
    const int finder = FsFindFirst(fs, "*.3db", &findData);
    if (finder != -1)
    {
        do
        {
            FileSystemDesc childDesc;
            childDesc.Init(findData.cFileName, g_FileSystemName);
            childDesc.m_FindHandle = (unsigned long)finder;
            IFileSystem* child = nullptr;
            if (fs->CreateInstance(reinterpret_cast<Aggdesc*>(&childDesc),
                                   (void**)(&child)) >= 0)
            {
                const int skeletonNode = child->OpenNode("DFMSkeleton");
                BoneSlot* bone = &m_Bones[m_BoneCount];
                // FUN_065f13e0 (an identity 3x4) on the buffer before the read.
                Transform buffer;
                TransformSetIdentity(buffer);
                FileSystemDesc boneDesc;
                boneDesc.Init("Bone to root", g_FileSystemName);
                bool read = false;
                const int handle = child->OpenByDesc(&boneDesc);
                if (handle != -1)
                {
                    unsigned long got = 0;
                    if (child->Read((unsigned long)handle, &buffer, sizeof(buffer), &got, 0) != 0 &&
                        got == sizeof(buffer))
                    {
                        BitCopy(bone->boneToRoot, buffer);   // file data, copied bit for bit
                        read = true;
                    }
                    child->CloseFile((unsigned long)handle);
                }
                const Genresult result = read ? 0 : (Genresult)0x80004005;
                // Retail: the ".." goes to the parent Fs, not to Child (065F12BB, [esp+214h]).
                if (skeletonNode != 0)
                    fs->OpenNode(g_ParentNode);
                if (result >= 0)
                {
                    EngineName boneName;
                    boneName.text = findData.cFileName;
                    boneName.crc = DACOM_CRC::GetCRC32(findData.cFileName);
                    bone->parent = (int)((ptrdiff_t)(
                        g_Engine->CreateArchetypeHandle(&boneName, child)));
                    m_BoneCount += 1;
                }
            }
            if (child != nullptr)
                child->Release();
        } while (FsFindNext(fs, finder, &findData) != 0);
        FsFindClose(fs, finder);
    }

    IDAComponent* saved = nullptr;
    g_Engine->GetSearchPath(&saved);
    g_Engine->SetFilesystem(fs);
    EngineName skelName;
    skelName.text = name;
    skelName.crc = DACOM_CRC::GetCRC32(name);
    m_EngineHandle = g_Engine->CreateArchetypeHandle(&skelName, fs);
    g_Engine->SetFilesystem(saved);
    saved->Release();
    return m_EngineHandle != INVALID_ARCHETYPE_INDEX;
}

// FUN_065f1410 (thiscall).
void Skeleton::AddRef()
{
    m_RefCount += 1;
}

// FUN_065f1420 (thiscall).
int Skeleton::Release()
{
    m_RefCount -= 1;
    const int remaining = m_RefCount;
    if (remaining <= 0)
    {
        DestroyHandles();
        delete this;
    }
    return remaining;
}

// LAB_065f1450 (cdecl): forwards to the thiscall FUN_065f14f0 with the holder as this.
static bool __cdecl BoneLinkCallbackThunk(InstanceIndex boneInst, int parent, FLODHolder* holder)
{
    return holder->LinkBoneByParent(boneInst, parent);
}

// FUN_065f1470 (thiscall).
void FLODHolder::DestroyBody()
{
    if (m_BoneSlots != nullptr)
    {
        delete[] (unsigned char*)m_BoneSlots;
        m_BoneSlots = nullptr;
    }
    if (m_Skeleton != nullptr)
    {
        m_Skeleton->Release();
        m_Skeleton = nullptr;
    }
}

// FUN_065f14a0 (thiscall on the holder: Index, BoneInst).
CBoneRuntime* FLODHolder::BindOneBoneRuntime(int index, InstanceIndex boneInst)
{
    CBoneRuntime* slot = &m_BoneSlots[index];
    unsigned char flags = slot->m_Flags;
    flags = (unsigned char)(((index == 0) ^ flags) & 1 ^ flags);
    slot->m_Flags = flags;
    slot->m_Source = &m_Skeleton->m_Bones[index];
    g_Engine->SetInstanceTransform(boneInst, slot);
    return slot;
}

// FUN_065f14f0: parent-link walk from m_BindCursor.
bool FLODHolder::LinkBoneByParent(InstanceIndex boneInst, int parent)
{
    Skeleton* skel = m_Skeleton;
    int cursor = m_BindCursor;
    if (cursor >= skel->m_BoneCount)
        return false;

    while (skel->m_Bones[cursor].parent != parent)
    {
        cursor += 1;
        if (cursor >= skel->m_BoneCount)
            return false;
    }

    m_BindCursor = cursor;
    CBoneRuntime* slot = BindOneBoneRuntime(cursor, boneInst);
    m_BindCursor = m_BindCursor + 1;
    return slot != nullptr;
}

// The per-slot body of the FUN_065f1550 construct loop.
CBoneRuntime::CBoneRuntime()
{
    m_Instance = INVALID_INSTANCE_INDEX;
    m_Source = nullptr;
    m_Flags = 0;
    std::memset(m_FlagPadding, 0, sizeof(m_FlagPadding));
    TransformSetIdentity(m_WorldMatrix); // the rotation through FUN_065f1660
}

// The FUN_065f1550 construct loop body for one slot. The memset stands in for the operator
// new garbage in the fields retail leaves unwritten (+0x0C..+0x3B). No test of the slot.
static void InitBoneRuntimeSlot(CBoneRuntime* slot)
{
    std::memset((void*)slot, 0, sizeof(CBoneRuntime));
    new (slot) CBoneRuntime();
}

static FLODHolder* g_BoneLinkHolder = nullptr;

static void RegisterBoneLinkCallback(bool (__cdecl* fn)(InstanceIndex, int, FLODHolder*), FLODHolder* holder)
{
    g_BoneLinkFn = fn;
    g_BoneLinkHolder = holder;
}

// FUN_065f1550 (thiscall on the holder: Skel). Always returns 1.
unsigned char FLODHolder::AttachSkeleton(Skeleton* skel)
{
    if (m_Skeleton != skel)
    {
        if (m_Skeleton != nullptr)
        {
            m_Skeleton->Release();
            m_Skeleton = nullptr;
        }
        m_Skeleton = skel;
        if (skel != nullptr)
            skel->AddRef();
    }

    skel = m_Skeleton;
    const int count = skel->m_BoneCount;
    CBoneRuntime* slots =
        reinterpret_cast<CBoneRuntime*>(new unsigned char[(size_t)count * sizeof(CBoneRuntime)]);
    int index = 0;
    while (index < count)
    {
        InitBoneRuntimeSlot(&slots[index]);
        index += 1;
    }
    m_BoneSlots = slots;
    RegisterBoneLinkCallback(&BoneLinkCallbackThunk, this);
    InstanceIndex rootInst = g_Engine->CreateInstance(skel->m_EngineHandle, nullptr);
    RegisterBoneLinkCallback(nullptr, nullptr);
    if (rootInst == INVALID_INSTANCE_INDEX)
        return 1;

    int boneIndex = 0;
    while (boneIndex < m_Skeleton->m_BoneCount)
    {
        if (m_BoneSlots[boneIndex].m_Instance == INVALID_INSTANCE_INDEX)
        {
            ArchetypeIndex archHandle = m_Skeleton->m_Bones[boneIndex].parent;
            InstanceIndex boneInst = g_Engine->CreateInstance(archHandle, nullptr);
            CBoneRuntime* slot = BindOneBoneRuntime(boneIndex, boneInst);
            slot->m_Flags = (unsigned char)(slot->m_Flags | 1u);
        }
        boneIndex += 1;
    }
    return 1;
}

// LAB_065f1690 (RET 8), slot 0: [this+4] = the instance. Retail leaves `this` in EAX; the
// slot returns nothing.
void DACOM_API CBoneRuntime::InitializeInstance(long inst)
{
    m_Instance = inst;
}

// --- CBoneRuntime : IEngineInstance, vtable PTR_LAB_066010a0 (14 slots) ---
// Every slot is stdcall with the engine instance as its first argument (EngBase pushes it);
// only slot 0 uses it. None of them tests `this` or a pointer argument.

// FUN_065f16a0 (a bare RET 8), slot 1. The same empty body stands in slots 6, 9 and 12 of the
// IEngineComponent table 066010dc (CDeformable::DestroyArchetype, DestroyInstance, Notify).
void DACOM_API CBoneRuntime::CreateInstance(long /*Inst*/)
{
}

// FUN_065f16a0, slot 2.
void DACOM_API CBoneRuntime::DestroyInstance(long /*Inst*/)
{
}

// LAB_065f16b0, slot 3. Retail leaves the flag byte in AL; the slot returns nothing.
void DACOM_API CBoneRuntime::SetPosition(long /*Inst*/, Vector const& pos)
{
    Vector* const dest = &m_LocalTransform.translation;
    *dest = pos;
    if ((m_Flags & 1) != 0)
        m_Flags = (unsigned char)(m_Flags | BONE_FLAG_POSE_CHANGED);
}

// LAB_065f16e0, slot 4.
Vector const& DACOM_API CBoneRuntime::GetPosition(long /*Inst*/) const
{
    return m_LocalTransform.translation;
}

// LAB_065f16f0, slot 5. The copy is unconditional; the bit 0 test made before it only decides
// the |= 2 after it.
void DACOM_API CBoneRuntime::SetOrientation(long /*Inst*/, Matrix const& orient)
{
    const unsigned char flags = this->m_Flags;
    m_LocalTransform.rotation = orient;
    if ((flags & 1) != 0)
        this->m_Flags = (unsigned char)(flags | BONE_FLAG_POSE_CHANGED);
}

// LAB_065f1720, slots 6 and 8.
Matrix const& DACOM_API CBoneRuntime::GetOrientation(long /*Inst*/) const
{
    return m_LocalTransform.rotation;
}

// LAB_065f1720, slot 8 (the same body as slot 6).
Transform const& DACOM_API CBoneRuntime::GetTransform(long /*Inst*/) const
{
    return m_LocalTransform;
}

// LAB_065f1730, slot 7: as slot 5, with rotation + position.
void DACOM_API CBoneRuntime::SetTransform(long /*Inst*/, Transform const& xform)
{
    const unsigned char flags = this->m_Flags;
    m_LocalTransform = xform;
    if ((flags & 1) != 0)
        this->m_Flags = (unsigned char)(flags | BONE_FLAG_POSE_CHANGED);
}

// LAB_065f1760, slot 9. The instance is not read. Retail leaves OutCenter in EAX; the slot
// returns nothing.
void DACOM_API CBoneRuntime::GetCenteredRadius(long /*Inst*/, float* outRadius,
                                                 Vector* outCenter) const
{
    *(unsigned long*)outRadius = 0;
    ((unsigned long*)outCenter)[0] = 0;
    ((unsigned long*)outCenter)[1] = 0;
    ((unsigned long*)outCenter)[2] = 0;
}

// LAB_065f1780, slot 10.
void DACOM_API CBoneRuntime::SetCenteredRadius(long /*Inst*/, float /*Radius*/,
                                                 Vector const& /*Center*/)
{
}

// LAB_065f1790 (a bare RET 0Ch), slot 11. The same empty body stands in slots 5 and 10 of the
// IEngineComponent table 066010dc (CDeformable::DuplicateArchetype, UpdateInstance).
void DACOM_API CBoneRuntime::SetInstanceFlags(long /*Inst*/, unsigned long /*InstFlags*/)
{
}

// LAB_065f17a0, slot 12.
unsigned long DACOM_API CBoneRuntime::GetInstanceFlags(long /*Inst*/) const
{
    return 0;
}

// LAB_065f17b0, slot 13.
bool DACOM_API CBoneRuntime::JointChanged(long /*Inst*/)
{
    unsigned char flags = this->m_Flags;
    if ((flags & BONE_FLAG_POSE_CHANGED) != 0)
        return false;
    flags = (unsigned char)(flags | BONE_FLAG_POSE_CHANGED);
    this->m_Flags = flags;
    return ((~flags) & 1) != 0;
}

// FUN_065f17d0 (thiscall).
void FLODHolder::AddRef()
{
    m_RefCount += 1;
}

// FUN_065f17e0 (thiscall).
int FLODHolder::Release()
{
    m_RefCount -= 1;
    const int remaining = m_RefCount;
    if (remaining <= 0)
    {
        DestroyBody();
        delete this;
    }
    return remaining;
}

// DAT_06603128 .. DAT_0660314c — module cache written by FUN_065f1810 / FUN_065f1900 / LAB_065f1bf0.
static IDAComponent* g_System = nullptr;
IMaterialLibrary* g_MaterialLibrary = nullptr;
IRenderPipeline* g_Pipeline = nullptr;
// EngBase's IAnimation2, acquired by QI (Iids::g_Animation2).
IAnimation2* g_Animation = nullptr;
// EngBase's IChannel, the facet at Animation+8. All five slots this module drives
// (3, 5, 6, 7, 15) match EngBase.h's declaration argument for argument.
IChannel* g_Channel = nullptr;
IRenderer2* g_Renderer = nullptr;

// FUN_065f1810: stores 0 without Release.
static void ZeroModuleInterfaceCaches()
{
    g_System = nullptr;
    g_MaterialLibrary = nullptr;
    g_Pipeline = nullptr;
    g_Engine = nullptr;
    g_Animation = nullptr;
    g_Channel = nullptr;
    g_Renderer = nullptr;
}


// FUN_065f1810; vtables 06601110 / 066010dc (066011ac is IEngineComponent's own).
CDeformable::CDeformable()
{
    ZeroModuleInterfaceCaches();
}

unsigned long DACOM_API CDeformableObject::AddRef()
{
    return m_Controlling->AddRef();
}

unsigned long DACOM_API CDeformableObject::Release()
{
    return m_Controlling->Release();
}

// LAB_065f1e50 (IDeformable slot 3).
Genresult DACOM_API CDeformable::Create(void** outInstance, DeformPartTable* parts, void* arg3, void* arg4,
                                        void* /*Arg5*/)
{
    // An empty parts table is rejected before an instance is built (retail).
    if (parts->count <= 0)
        return GR_INVALID_PARMS;

    // `new CDeformInstance` sets the vtable FUN_065f3650 stores first (PTR_FUN_06601308 --
    // EngBase calls it back as the playback's script); CDeformInstance::ConstructBody does the rest.
    CDeformInstance* instance = new CDeformInstance;
    instance->ConstructBody();
    if (instance->ConnectParts(parts, arg3, arg4))
    {
        *outInstance = instance;
        return GR_OK;
    }
    instance->Teardown();
    delete instance;
    *outInstance = nullptr;
    return GR_GENERIC;
}

Genresult DACOM_API CDeformable::CreateAlias(void** outInstance, DeformPartTable* parts, void* arg3,
                                                   void* arg4, void* arg5)
{
    // LAB_065f1860: tail-jumps to vtable+0x0C, slot 3 Create.
    return Create(outInstance, parts, arg3, arg4, arg5);
}

Genresult DACOM_API CDeformable::CreateUnused(void* /*A*/, void* /*B*/, void* /*C*/, void* /*D*/,
                                              void* /*E*/, void* /*F*/, void* /*G*/)
{
    return GR_GENERIC;
}

// The empty slots answer -1. Retail folds each group into one body: LAB_065f1880 (RET 0Ch) for
// slots 21-23, 28 and 30-32, LAB_065f1890 (RET 8) for 13 and 14, LAB_065f18a0 (RET 14h) for
// 17, 25 and 34.
Genresult DACOM_API CDeformable::Unused21(void* /*A*/, void* /*B*/)
{
    return GR_GENERIC;
}

Genresult DACOM_API CDeformable::Unused22(void* /*A*/, void* /*B*/)
{
    return GR_GENERIC;
}

Genresult DACOM_API CDeformable::Unused23(void* /*A*/, void* /*B*/)
{
    return GR_GENERIC;
}

Genresult DACOM_API CDeformable::Unused28(void* /*A*/, void* /*B*/)
{
    return GR_GENERIC;
}

Genresult DACOM_API CDeformable::Unused30(void* /*A*/, void* /*B*/)
{
    return GR_GENERIC;
}

Genresult DACOM_API CDeformable::Unused31(void* /*A*/, void* /*B*/)
{
    return GR_GENERIC;
}

Genresult DACOM_API CDeformable::Unused32(void* /*A*/, void* /*B*/)
{
    return GR_GENERIC;
}

Genresult DACOM_API CDeformable::Unused13(void* /*A*/)
{
    return GR_GENERIC;
}

Genresult DACOM_API CDeformable::Unused14(void* /*A*/)
{
    return GR_GENERIC;
}

Genresult DACOM_API CDeformable::Unused17(void* /*A*/, void* /*B*/, void* /*C*/, void* /*D*/)
{
    return GR_GENERIC;
}

Genresult DACOM_API CDeformable::Unused25(void* /*A*/, void* /*B*/, void* /*C*/, void* /*D*/)
{
    return GR_GENERIC;
}

Genresult DACOM_API CDeformable::Unused34(void* /*A*/, void* /*B*/, void* /*C*/, void* /*D*/)
{
    return GR_GENERIC;
}

Genresult DACOM_API CDeformable::Unused29(void* /*A*/, void* /*B*/, void* /*C*/, void* /*D*/,
                                          void* /*E*/, void* /*F*/, void* /*G*/, void* /*H*/,
                                          void* /*I*/)
{
    return GR_GENERIC;
}

Genresult DACOM_API CDeformable::Unused33(void* /*A*/, void* /*B*/, void* /*C*/)
{
    return GR_GENERIC;
}

// FUN_065f18d0. Anim/Engine/Channel/Renderer are non-owning after QI+Release.
static void ReleaseComponentCaches()
{
    ReleaseRenderCaches();
    ReleaseInterface(g_System);
}

// FUN_065f18d0. Called by FUN_065f22f0's failure path and the inner Release, always right
// before operator delete.
CDeformable::~CDeformable()
{
    ReleaseComponentCaches();
}

static const char* const g_RateCharset = "0123456789truefalsynoxTRUEFALSYNOX+-";

// FUN_065f1900's value parse; g_RateCharset is .data:06602138.
static unsigned long ParseDeformRateValue(char* text)
{
    const size_t span = strspn(text, g_RateCharset);
    if (span != 0)
        text[span] = '\0';

    if (_stricmp(text, "true") == 0) // DACOM's stricmp is _stricmp (DacomStricmp)
        return 1;
    if (_stricmp(text, "yes") == 0)
        return 1;
    if (_stricmp(text, "false") == 0)
        return 0;
    if (_stricmp(text, "no") == 0)
        return 0;

    if (strchr(text, 'x') != nullptr || strchr(text, 'X') != nullptr)
        return strtoul(text, nullptr, 16);

    strspn(text, "0123456789+-");
    return (unsigned long)(MsvcrtAtoi(text));
}

// Reused parser buffer; a failed read leaves its contents unchanged.
static char g_DeformRateValue[0x400];
float g_DeformRate = 0.0f;

// Widen the unsigned rate before dividing, then round the result to float.
static void ApplyParsedRate(unsigned long rate)
{
    if (rate == 0)
        g_DeformRate = 0.0f;
    else
        g_DeformRate = (float)(1.0 / (double)rate);
}

// FUN_065f1900 (thiscall on the component: Desc).
Genresult CDeformableObject::ApplyCreateInstanceInit(AggDesc18* desc)
{
    g_System = desc->systemContainer;
    if (g_System == nullptr)
        return GR_GENERIC;

    g_System->AddRef();
    ICOManager* dacom = DACOM_Acquire();
    IProfileParser* first = nullptr;
    if (dacom->QueryInterface(Iids::g_ProfileParser, (void**)(&first)) >= 0)
    {
        IProfileParser* parser = nullptr; // the holder at entry+4
        if (first != nullptr)
        {
            parser = first;
            parser->AddRef();
        }
        unsigned long rate = 0;
        bool parse = true;
        if (parser == nullptr &&
            dacom->QueryInterface(Iids::g_ProfileParser, (void**)(&parser)) != 0)
        {
            // Retail takes the failed query's out pointer as the rate here (065F1B23
            // mov esi,[esp+54h]); the port keeps the rate 0 (no rate).
            parse = false;
        }
        if (parse)
        {
            void* const section = parser->OpenSection(g_DeformableSection, 3);
            if (section != nullptr)
            {
                if (parser->GetString(section, g_DeformRateKey, g_DeformRateValue, 0x400) != 0)
                    rate = ParseDeformRateValue(g_DeformRateValue);
                parser->CloseSection(section);
            }
        }
        if (parser != nullptr) // FUN_065f9170
        {
            parser->Release();
            parser = nullptr;
        }
        ApplyParsedRate(rate);
    }

    if (QueryInterface(Iids::g_Engine, (void**)(&g_Engine)) < 0)
    {
        LogDeformError(0xB5, "Deform: Initialize: Unable to acquire IID_IEngine, unable to continue.");
        ReleaseInterface(g_System);
        if (first != nullptr)
            first->Release();
        return GR_GENERIC;
    }
    g_Engine->Release();
    if (first != nullptr)
        first->Release();
    return GR_OK;
}

// One QI of LAB_065f1bf0, straight into the module cache (no pre-clear, no test of Source or
// of the out pointer). Failure logs ERROR at Line and runs FUN_065f1df0.
static bool QueryRequired(IDAComponent* source, const char* iid, void** out, int line,
                          const char* error)
{
    if (source->QueryInterface(iid, out) >= 0)
        return true;
    LogDeformError(line, error);
    ReleaseRenderCaches();
    return false;
}

IRPVertexBuffer* g_VertexBuffer = nullptr;
IRPIndexBuffer* g_IndexBuffer = nullptr;

// --- IEngineComponent (table 066010dc; the compiler builds the this-adjusting thunks) ---

// LAB_065f1bf0 (IEngineComponent slot 3).
int DACOM_API CDeformable::Initialize()
{
    ReleaseRenderCaches();

    if (!QueryRequired(g_System, Iids::g_RenderPipeline8B, (void**)(&g_Pipeline), 0xCC,
                       "Deform: Initialize: Unable to acquire IID_IRenderPipeline, unable to continue."))
        return GR_GENERIC;
    if (!QueryRequired(g_System, Iids::g_MaterialLibrary, (void**)(&g_MaterialLibrary),
                       0xD2,
                       "Deform: Initialize: Unable to acquire IID_IMaterialLibrary, unable to continue."))
        return GR_GENERIC;
    if (!QueryRequired(g_System, Iids::g_RPVertexBuffer, (void**)(&g_VertexBuffer),
                       0xD8,
                       "Deform: Initialize: Unable to acquire IID_IVertexBufferManager, unable to continue."))
        return GR_GENERIC;
    if (!QueryRequired(g_System, Iids::g_RPIndexBuffer, (void**)(&g_IndexBuffer), 0xDE,
                       "Deform: Initialize: Unable to acquire IID_IIndexBufferManager, unable to continue."))
        return GR_GENERIC;

    if (!QueryRequired(g_Engine, Iids::g_Animation2, (void**)(&g_Animation), 0xE6,
                       "Deform: Initialize: Unable to acquire IID_IAnimation2, unable to continue"))
        return GR_GENERIC;
    g_Animation->Release();
    if (!QueryRequired(g_Engine, Iids::g_Channel, (void**)(&g_Channel), 0xED,
                       "Deform: Initialize: Unable to acquire IID_IChannel, unable to continue"))
        return GR_GENERIC;
    g_Channel->Release();
    if (!QueryRequired(g_Engine, Iids::g_Renderer, (void**)(&g_Renderer), 0xF4,
                       "Deform: Initialize: Unable to acquire IID_IRenderer, unable to continue"))
        return GR_GENERIC;
    g_Renderer->Release();

    BindEyeMaterials(g_MaterialLibrary);
    return GR_OK;
}

// LAB_065f1dc0 (IEngineComponent slot 8): calls DAT_06603150 (cdecl) with DAT_06603154 as the
// third argument.
int DACOM_API CDeformable::CreateInstance(InstanceIndex arg1, ArchetypeIndex arg2)
{
    if (g_BoneLinkFn == nullptr)
        return GR_OK;
    return g_BoneLinkFn(arg1, arg2, g_BoneLinkHolder);
}

// FUN_065f1df0: only these four, in retail order.
static void ReleaseRenderCaches()
{
    ReleaseInterface(g_Pipeline);
    ReleaseInterface(g_MaterialLibrary);
    ReleaseInterface(g_IndexBuffer);
    ReleaseInterface(g_VertexBuffer);
}

Genresult DACOM_API CDeformable::Destroy(void* inInstance)
{
    CDeformInstance* instance = static_cast<CDeformInstance*>(inInstance);
    // FUN_065f1ed0. FUN_065f3ed0, then the dtor FUN_065f3640 runs it again (a no-op on the
    // emptied instance).
    if (instance == nullptr)
        return GR_GENERIC;
    instance->Teardown();
    instance->Teardown();
    delete instance;
    return GR_OK;
}

Genresult DACOM_API CDeformable::Play(void* instance, int* out, void* name, void* extra,
                                               void* argC, void* argD, void* argE, void* argF,
                                               void* argG, void* argH, void* script)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    // LAB_065f1f00 -> FUN_065f41d0.
    if (deformInstance == nullptr)
        return GR_GENERIC;
    const int handle =
        deformInstance->PlayAnim(name, extra, argC, argD, argE, argF, argG, argH, script);
    *out = handle;
    if (handle == -1)
        return GR_GENERIC;
    return GR_OK;
}

Genresult DACOM_API CDeformable::PlayAlt(void* instance, int* out, void* name, void* extra,
                                                void* argC, void* argD, void* argE, void* argF,
                                                void* argG, void* argH, InstanceIndex joint)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    // LAB_065f1f50 -> FUN_065f4660.
    if (deformInstance == nullptr)
        return GR_GENERIC;
    const int handle =
        deformInstance->PlayAnimChain(name, extra, argC, argD, argE, argF, argG, argH, joint);
    *out = handle;
    if (handle == -1)
        return GR_GENERIC;
    return GR_OK;
}

Genresult DACOM_API CDeformable::DestroyAll(void* instance)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    // LAB_065f1fa0 → FUN_065f4c80.
    if (deformInstance == nullptr)
        return GR_GENERIC;
    deformInstance->DestroyAllList();
    return GR_OK;
}

Genresult DACOM_API CDeformable::DestroyHandle(void* instance, int handle)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    // LAB_065f1fc0 → FUN_065f4d30.
    if (deformInstance == nullptr)
        return GR_GENERIC;
    deformInstance->DestroyListByHandle(handle);
    return GR_OK;
}

Genresult DACOM_API CDeformable::StartAim(void* instance, void** out, unsigned char* aimDesc,
                                                 void* arg3)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    // LAB_065f1fe0 -> FUN_065f5400 start_aim. Only DeformInstance is tested.
    if (deformInstance == nullptr)
        return GR_GENERIC;

    IkListNode* node = deformInstance->AllocAimEvent(aimDesc, arg3);
    *out = node;
    if (node == reinterpret_cast<IkListNode*>(((ptrdiff_t)-1)))
        return GR_GENERIC;
    return GR_OK;
}

Genresult DACOM_API CDeformable::StopAim(void* instance, void* node)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    IkListNode* aimNode = static_cast<IkListNode*>(node);
    // LAB_065f2010 → FUN_065f5950 stop_aim (node, not Event). Both null tests are retail.
    if (deformInstance == nullptr || aimNode == nullptr)
        return GR_GENERIC;
    deformInstance->StopAimNode(aimNode);
    return GR_OK;
}

Genresult DACOM_API CDeformable::SetLOD(void* instance, float dt, int* lodIDs)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    // LAB_065f2040 -> FUN_065f3fd0(LodIds, Dt).
    if (deformInstance == nullptr)
        return GR_GENERIC;
    unsigned char changed = 0;
    int index = 0;
    while (index < deformInstance->m_PartCount)
    {
        changed = (unsigned char)(
            changed | deformInstance->m_PartArray[index].SelectLOD(lodIDs[index]));
        index += 1;
    }
    if (changed != 0)
        deformInstance->m_RateCookie = -1.0f;
    const double remaining = (double)deformInstance->m_RateCookie - (double)dt;
    deformInstance->m_RateCookie = (float)remaining;
    if (!(remaining < 0.0) && remaining != 0.0)
        return GR_OK;
    deformInstance->m_RateCookie = g_DeformRate;
    int part = 0;
    while (part < deformInstance->m_PartCount)
    {
        deformInstance->m_PartArray[part].MarkSkinDirty();
        part += 1;
    }
    return GR_OK;
}

Genresult DACOM_API CDeformable::Draw(void* instance, void* camera, void* unusedB,
                                              void* renderArg, int* outLOD, unsigned int flags)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    // LAB_065f2070 -> FUN_065f4070(inst, B, A, D, C, E). A null DeformInstance still stores 0
    // to *OutLod (no test).
    if (deformInstance == nullptr)
    {
        *outLOD = 0;
        return GR_GENERIC;
    }
    deformInstance->DrawParts(unusedB, static_cast<ICamera*>(camera), outLOD, renderArg, flags);
    return GR_OK;
}

Genresult DACOM_API CDeformable::GetFirstBone(void* instance, int* out)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    // LAB_065f20b0. Out is never tested.
    if (deformInstance == nullptr)
    {
        *out = -1;
        return GR_GENERIC;
    }
    if (deformInstance->m_PartArray == nullptr)
    {
        *out = -1;
        return GR_OK;
    }
    *out = (int)(
        (ptrdiff_t)(deformInstance->m_PartArray[0].m_LOD->m_BoneSlots[0].m_Instance));
    return GR_OK;
}

Genresult DACOM_API CDeformable::SetPosePos(void* instance, const Vector* pos)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    // LAB_065f20f0 -> FUN_065f4f00(Pos).
    if (deformInstance == nullptr)
        return GR_GENERIC;
    deformInstance->SweepExpiredList();
    Vector vec = *pos;
    unsigned char hit = 0;
    IkListNode* node = deformInstance->m_ListHead;
    while (node != nullptr)
    {
        if (node->active == 0)
        {
            const unsigned long handle =
                (unsigned long)((ptrdiff_t)node->event);
            float duration;
            Vector mappedA;
            Vector mappedB;
            mappedA = {0.0f, 0.0f, 0.0f};
            mappedB = {0.0f, 0.0f, 0.0f};
            double sum = 0.0;
            if (g_Animation->GetDurationIfNamed(handle, &duration) != 0)
            {
                g_Animation->TouchMapped(handle, &mappedB, &mappedA);
                sum = (double)duration + (double)mappedA.y;
            }
            else
                sum = (double)deformInstance->m_RootHeightOffset + 0.0;
            const float y = (float)(sum + (double)deformInstance->m_BaseHeight);
            vec.y = y;
            Vector overlayPos;
            overlayPos.x = pos->x;
            overlayPos.y = y;
            overlayPos.z = pos->z;
            g_Animation->SetOverlayPos(handle, &overlayPos);
            hit = 1;
        }
        node = node->next;
    }
    if (hit == 0)
        vec.y = deformInstance->m_RootHeightOffset + deformInstance->m_BaseHeight;
    g_Engine->SetInstancePosition(FirstBoneInstance(deformInstance),
                                  &vec);
    return GR_OK;
}

Genresult DACOM_API CDeformable::SetPoseOri(void* instance, const Matrix* ori)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    // LAB_065f2110 -> FUN_065f5050(Ori).
    if (deformInstance == nullptr)
        return GR_GENERIC;
    IkListNode* node = deformInstance->m_ListHead;
    while (node != nullptr)
    {
        if (node->active == 0)
            g_Animation->SetOverlayExtra(
                (unsigned long)((ptrdiff_t)node->event),
                ori);
        node = node->next;
    }
    g_Engine->SetInstanceOrientation(FirstBoneInstance(deformInstance), ori);
    return GR_OK;
}

Genresult DACOM_API CDeformable::GetOffset(void* instance, float* out)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    // LAB_065f2130. Out is not tested.
    if (deformInstance == nullptr)
        return GR_GENERIC;
    *out = deformInstance->m_BaseHeight;
    return GR_OK;
}

Genresult DACOM_API CDeformable::SetHeight(void* instance, float height)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    // LAB_065f2150 -> FUN_065f50b0(Height).
    if (deformInstance == nullptr)
        return GR_GENERIC;
    deformInstance->m_BaseHeight = height;
    deformInstance->SweepExpiredList();
    IkListNode* node = deformInstance->m_ListHead;
    while (node != nullptr)
    {
        if (node->active == 0)
        {
            const unsigned long handle =
                (unsigned long)((ptrdiff_t)node->event);
            float duration = 0.0f;
            float base = 0.0f;
            float add = 0.0f;
            float ref = 0.0f;
            if (g_Animation->GetDurationIfNamed(handle, &duration) != 0)
            {
                Vector mappedA;
                Vector mappedB;
                mappedA = {0.0f, 0.0f, 0.0f};
                mappedB = {0.0f, 0.0f, 0.0f};
                g_Animation->TouchMapped(handle, &mappedA, &mappedB);
                base = duration;
                add = mappedB.y;
                ref = mappedA.y;
            }
            else
            {
                base = deformInstance->m_RootHeightOffset;
                add = 0.0f;
                ref = deformInstance->m_PartArray[0].m_LOD->m_BoneSlots[0].m_LocalTransform.translation.y;
            }
            const double delta = (((double)base + (double)add) +
                                  (double)deformInstance->m_BaseHeight) -
                                 (double)ref;
            if (std::fabs(delta) > 1.1920928955078125e-07)
            {
                Vector vec = {0.0f, (float)delta, 0.0f};
                g_Animation->AddOverlayPos(handle, &vec);
            }
        }
        node = node->next;
    }
    return GR_OK;
}

Genresult DACOM_API CDeformable::GetListCount(void* instance, int* out)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    // LAB_065f2170 -> FUN_065f51d0. Out is never tested.
    if (deformInstance == nullptr)
    {
        *out = 0;
        return GR_GENERIC;
    }
    deformInstance->SweepExpiredList();
    *out = deformInstance->m_ListCount;
    return GR_OK;
}

Genresult DACOM_API CDeformable::CopyList(void* instance, int* out)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    // LAB_065f21a0 -> FUN_065f51e0. Both null tests are retail.
    if (deformInstance == nullptr || out == nullptr)
        return GR_GENERIC;
    IkListNode* node = deformInstance->m_ListHead;
    int* cursor = out;
    while (node != nullptr)
    {
        *cursor = (int)((ptrdiff_t)node->event);
        cursor += 1;
        node = node->next;
    }
    return GR_OK;
}

Genresult DACOM_API CDeformable::WalkHardpoints(void* instance, void* userFn, void* userData)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    // LAB_065f21d0 -> FUN_065f59d0.
    if (deformInstance == nullptr)
        return GR_GENERIC;
    deformInstance->WalkHardpoints(reinterpret_cast<HardpointUserFn>(userFn), userData);
    return GR_OK;
}

Genresult DACOM_API CDeformable::GetMeshStats(void* instance, unsigned int* out)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    // LAB_065f21f0 tests the instance, FUN_065f5ae0 Out (retail).
    if (deformInstance == nullptr || out == nullptr)
        return GR_GENERIC;
    if (deformInstance->m_PartCount <= 0)
        return GR_GENERIC;
    out[0] = (unsigned int)deformInstance->m_PartCount;
    out[1] = 0xFFFFFFFF;
    out[2] = 0;
    out[3] = 0;
    out[4] = 0;
    out[5] = 0;
    out[6] = 0;
    out[7] = 0;
    out[8] = 0;
    int index = 0;
    while (index < deformInstance->m_PartCount)
    {
        DeformPart* part = &deformInstance->m_PartArray[index];
        const unsigned int lod = (unsigned int)part->m_LODIndex;
        if (lod < out[1])
            out[1] = lod;
        out[6] += (unsigned int)part->m_LOD->m_BindCursor;
        CDeformMesh* mesh = part->m_Current;
        if (mesh != nullptr)
        {
            // The raw reads go past the end of a VMesh wrapper (0x14 bytes), as they do in
            // retail.
            out[2] += (unsigned int)(mesh->GetVertexCapacity());
            out[3] += (unsigned int)(mesh->GetIndexCount());
            const unsigned int* raw = (const unsigned int*)mesh;
            out[4] += raw[0x24 / 4];
            out[5] += raw[0x40 / 4];
            out[7] += raw[0x44 / 4];
            out[8] += raw[0x48 / 4];
        }
        index += 1;
    }
    return GR_OK;
}

Genresult DACOM_API CDeformable::GetBoundSphere(void* instance, float* outRadius,
                                                      Vector* outCenter)
{
    CDeformInstance* deformInstance = static_cast<CDeformInstance*>(instance);
    // LAB_065f2220 -> FUN_065f5bc0.
    if (deformInstance == nullptr || deformInstance->m_PartCount <= 0)
        return GR_GENERIC;

    float bestRadius = 0.0f;
    Vector firstCenter = {0.0f, 0.0f, 0.0f};
    deformInstance->m_PartArray[0].BoundSphere(&bestRadius, &firstCenter);

    int index = 0;
    while (index < deformInstance->m_PartCount)
    {
        float radius = 0.0f;
        Vector center = {0.0f, 0.0f, 0.0f};
        deformInstance->m_PartArray[index].BoundSphere(&radius, &center);
        const double dx = (double)center.x - (double)firstCenter.x;
        const double dy = (double)center.y - (double)firstCenter.y;
        const double dz = (double)center.z - (double)firstCenter.z;
        const double reach = std::sqrt(dz * dz + dy * dy + dx * dx) + (double)radius;
        radius = (float)reach;
        if (reach > (double)bestRadius)
            bestRadius = radius;
        index += 1;
    }
    if (!(bestRadius > 0.0f))
        return GR_GENERIC;
    *outCenter = firstCenter;
    *outRadius = bestRadius;
    return GR_OK;
}

struct CDeformableComponentFactory : CDeformableFactory
{
    Genresult DACOM_API CreateInstance(Aggdesc* desc, void** out) override;
};

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID /*Reserved*/)
{
    if (reason != DLL_PROCESS_ATTACH)
        return TRUE;

    // FUN_065f2250.
    DisableThreadLibraryCalls(instance);
    ICOManager* dacom = DACOM_Acquire();

    CDeformableComponentFactory* factory = new CDeformableComponentFactory();
    factory->m_RefCount = 1;
    factory->m_Name = g_DeformableComponentName;
    dacom->RegisterComponent(factory, g_DeformableComponentName,
                             (void*)0x80000000);
    factory->Release();
    dacom->Release();
    return TRUE;
}

// LAB_065f1db0 (IEngineComponent slot 4).
int DACOM_API CDeformable::CreateArchetype(ArchetypeIndex /*Arg1*/, IFileSystem* /*Arg2*/)
{
    return GR_OK;
}

// The empty slots of table 066010dc. Retail shares their bodies with other slots of the module:
// LAB_065f1790 (a bare RET 0Ch: slots 5 and 10, and CBoneRuntime::set_instance_flags),
// FUN_065f16a0 (a bare RET 8: slots 6, 9 and 12, and CBoneRuntime::create_instance /
// destroy_instance; retail leaves EAX unset, the port answers 0), LAB_065f18c0 (-1, RET 10h:
// slots 7 and 11, and IDeformable slot 33).

// Slot 5.
int DACOM_API CDeformable::DuplicateArchetype(ArchetypeIndex /*Arg1*/, ArchetypeIndex /*Arg2*/)
{
    return 0;
}

// Slot 6.
int DACOM_API CDeformable::DestroyArchetype(ArchetypeIndex /*Arg1*/)
{
    return 0;
}

// Slot 7.
int DACOM_API CDeformable::QueryArchetype(ArchetypeIndex /*Arg1*/, const char* /*Iid*/, void** /*Out*/)
{
    return GR_GENERIC;
}

// Slot 9.
int DACOM_API CDeformable::DestroyInstance(InstanceIndex /*Arg1*/)
{
    return 0;
}

// Slot 10.
int DACOM_API CDeformable::UpdateInstance(InstanceIndex /*Arg1*/, void* /*Arg2*/)
{
    return 0;
}

// Slot 11.
int DACOM_API CDeformable::QueryInstance(InstanceIndex /*Arg1*/, const char* /*Iid*/, void** /*Out*/)
{
    return GR_GENERIC;
}

// Slot 12.
int DACOM_API CDeformable::Notify(void* /*Arg1*/)
{
    return 0;
}

// --- factory ---

Genresult DACOM_API CDeformableFactory::QueryInterface(const char* iid, void** out)
{
    if (out != nullptr)
        *out = nullptr;
    if (iid == nullptr || out == nullptr)
        return GR_INTERFACE_UNSUPPORTED;
    if (!Iids::Equal(iid, Iids::g_ComponentFactory))
        return GR_INTERFACE_UNSUPPORTED;
    *out = this;
    AddRef();
    return GR_OK;
}

unsigned long DACOM_API CDeformableFactory::AddRef()
{
    m_RefCount += 1;
    return m_RefCount;
}

unsigned long DACOM_API CDeformableFactory::Release()
{
    if (m_RefCount != 0)
        m_RefCount -= 1;
    const unsigned long remaining = m_RefCount;
    if (remaining == 0)
    {
        m_RefCount = 1;
        // Shared factory base has no virtual destructor; derived tails are trivial.
        operator delete(this);
        return 0;
    }
    return remaining;
}

Genresult DACOM_API CDeformableComponentFactory::CreateInstance(Aggdesc* desc, void** out)
{
    // FUN_065f22f0. operator new(0x18) returns null on failure (VC6 MSVCRT), which retail tests.
    // No test of this, Desc, Out or either name.
    AggDesc18* extended = reinterpret_cast<AggDesc18*>(desc);
    if (extended->size != sizeof(AggDesc18) || std::strcmp(extended->name, m_Name) != 0)
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    CDeformableObject* object =
        new (std::nothrow) CDeformableObject();
    if (object == nullptr)
    {
        *out = nullptr;
        return GR_OUT_OF_MEMORY;
    }

    // FUN_065f1810 is CDeformable's constructor (it zeroes the module caches).
    object->m_Inner.m_RefCount = 1;
    object->m_Inner.m_Owner = object;
    IDAComponent* const innerUnknown = &object->m_Inner;

    if (extended->outer == nullptr)
        object->m_Controlling = innerUnknown;
    else
    {
        // innerOut is not tested here (only the failure path tests it).
        object->m_Controlling = extended->outer;
        *extended->innerOut = innerUnknown;
    }

    const Genresult initResult = object->ApplyCreateInstanceInit(extended);
    if (initResult != GR_OK)
    {
        if (extended->innerOut != nullptr)
            *extended->innerOut = nullptr;
        delete object;
        *out = nullptr;
        return initResult;
    }

    *out = object;
    return GR_OK;
}

// --- inner IDAComponent @ +0x0C (CDeformableInner: LAB_065f2400 / 065fe060 / 065f24c0) ---

// .rdata:066012d0: {IID string, offset from the owner}, null-terminated. An offset
// with bit 31 set would name a pointer member instead of an embedded facet; none here does.
struct InnerIIDEntry
{
    const char* iid;
    int offset;
};

static const InnerIIDEntry g_InnerIIDTable[] = {
    {g_IIDDeformableShort, 0},
    {g_IIDEngineComponentShort, 4},
    {Iids::g_Deformable, 0},
    {Iids::g_EngineComponent, 4},
    {Iids::g_AggregateComponent, 4},
    {nullptr, 0},
};

// LAB_065f2400: walks the table with an inlined strcmp.
Genresult DACOM_API CDeformableInner::QueryInterface(const char* iid, void** out)
{
    int index = 0;
    while (g_InnerIIDTable[index].iid != nullptr)
    {
        if (std::strcmp(g_InnerIIDTable[index].iid, iid) == 0)
        {
            unsigned char* ownerBytes = (unsigned char*)m_Owner;
            const int offset = g_InnerIIDTable[index].offset;
            IDAComponent* facet = nullptr;
            if (offset < 0)
                facet = *reinterpret_cast<IDAComponent**>((ownerBytes + (offset & 0x7fffffff)));
            else
                facet = reinterpret_cast<IDAComponent*>((ownerBytes + offset));
            facet->AddRef();
            *out = facet;
            return GR_OK;
        }
        index += 1;
    }
    *out = nullptr;
    return GR_INTERFACE_UNSUPPORTED;
}

// LAB_065fe060 (ICF-shared).
unsigned long DACOM_API CDeformableInner::AddRef()
{
    m_RefCount += 1;
    return m_RefCount;
}

// LAB_065f24c0; the owner goes through FUN_065f18d0 + operator delete.
unsigned long DACOM_API CDeformableInner::Release()
{
    if (m_RefCount > 0)
        m_RefCount -= 1;
    if (m_RefCount != 0)
        return m_RefCount;
    m_RefCount = 1;
    CDeformableObject* object = m_Owner;
    if (object != nullptr)
    {
        delete object;
    }
    return 0;
}

// --- IDeformable @ +0: QI/AddRef/Release delegate to [this+8] (LAB_065f2500) ---

// LAB_065f2500/2510/2520: tail-jump to Controlling ([this+8]); no tests.
Genresult DACOM_API CDeformableObject::QueryInterface(const char* iid, void** out)
{
    IDAComponent* controlling = this->m_Controlling;
    return controlling->QueryInterface(iid, out);
}
