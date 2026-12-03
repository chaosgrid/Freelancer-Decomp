// The Engine component (CEngineObject, IEngine): archetypes and instances, the joint tree and
// its transforms, compound archetype loading, engine component loading from [Engine], and the
// search path.
//
// Retail: EngBase.dll, Src\EngBase\Engine\engine.cpp.

#include "X86Math/X86Math.h"
#include "EngBaseInternal.h"
#include "Port/BitCast.h"
#include "ReadFile/ReadFile.h"
#include "Port/TextOrEmpty.h"

#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>

static void EngineComposeAncestors(EngineInstance* instance);


static void EraseChildNodes(EngineChildNode* first, EngineChildNode* last, unsigned long* count);
static void DestroyChildNodeValue(EngineChildNode* node);
static unsigned long JointUTFRecordSize(unsigned long type);
static unsigned long ApplyJointToLocal(EngineInstance* instance, unsigned char force);
static void ApplyRevJoint(Transform* dest, const EngineJointBlock* rel, const float* jointState);
static void ApplyPrisJoint(Transform* dest, const EngineJointBlock* rel, const float* jointState);
static void ApplyCylJoint(Transform* dest, const EngineJointBlock* rel, const float* jointState);
static void ApplySphereJoint(Transform* dest, const EngineJointBlock* rel, const float* jointState);
static void ApplyLooseJoint(Transform* dest, const EngineJointBlock* rel, const float* jointState);

// CEngineObject holds a real std::map (the instance-root map), so only the facet offset is
// asserted; the retail byte layout is documented on the struct.
static_assert(offsetof(CEngineObject, m_SearchPath) == 0x04, "Engine.SearchPath");
static_assert(sizeof(ConstraintRecord) == 0x64, "constraint record 0x64");
static_assert(offsetof(ConstraintRecord, childPart) == 0x00, "constraint.ChildPart");
static_assert(offsetof(ConstraintRecord, parentPart) == 0x04, "constraint.ParentPart");
static_assert(offsetof(ConstraintRecord, payload) == 0x08, "constraint.Payload");
static_assert(sizeof(ArchetypeChild) == 0x48, "archetype child size");
static_assert(offsetof(ArchetypeChild, crc) == 0x40, "child.Crc");
static_assert(offsetof(ArchetypeChild, handle) == 0x44, "child.Handle");
static_assert(offsetof(EngineChildNode, m_Name) == 0x08, "child node Name");
static_assert(offsetof(EngineChildNode, m_Object) == 0x38, "child node Object");
static_assert(sizeof(EngineChildNode) == 0x3C, "child node size");
static_assert(sizeof(EngineInstance) == ENGINE_INSTANCE_SIZE, "instance size");
static_assert(offsetof(EngineInstance, m_Archetype) == 0x08, "instance.Archetype");
static_assert(offsetof(EngineInstance, m_ParentArchetype) == 0x0C, "instance.ParentArchetype");
static_assert(offsetof(EngineInstance, m_Parent) == 0x10, "instance.Parent");
static_assert(offsetof(EngineInstance, m_NextSibling) == 0x14, "instance.NextSibling");
static_assert(offsetof(EngineInstance, m_FirstChild) == 0x1C, "instance.FirstChild");
static_assert(offsetof(EngineInstance, m_LastChild) == 0x20, "instance.LastChild");
static_assert(offsetof(EngineInstance, m_UserData) == 0x28, "instance.UserData");
static_assert(offsetof(EngineInstance, m_Matrix) == 0x2C, "instance.Matrix");
static_assert(offsetof(EngineInstance, m_Relative) == 0x5C, "instance.Relative");
static_assert(offsetof(EngineInstance, m_JointState) == 0xB8, "instance.JointState");
static_assert(offsetof(EngineInstance, m_WorldDirty) == 0xD4, "instance.bWorldDirty");
static_assert(offsetof(EngineInstance, m_PartChild) == 0xE8, "instance.PartChild");
static_assert(sizeof(CInstanceTransform) == TRANSFORM_OBJECT_SIZE, "transform size");
static_assert(offsetof(CInstanceTransform, m_Xform) == 0x04, "transform.Xform");
static_assert(offsetof(CInstanceTransform, m_Radius) == 0x34, "transform.Radius");
static_assert(offsetof(CInstanceTransform, m_InstanceFlags) == 0x44, "transform.InstanceFlags");

// FUN_0661ea00, on a block from FUN_0661e9e0 (free list DAT_0662b168).
ArchetypeHandle::ArchetypeHandle(const ArchetypeName* source)
    : m_Name(TextOrEmpty(source->text))
    , m_CRC(source->crc)
    , m_RefCount(0)
{
}

// FUN_0661eab0: ref at +0x14; every child of the vector at +0x1C (stride 0x48) goes through
// IEngine slot 14 with its +0x44 handle. No tests.
unsigned long ArchetypeHandle::AddRef(CEngineObject* engine)
{
    m_RefCount += 1;
    for (std::vector<ArchetypeChild>::iterator child = m_Children.begin();
         child != m_Children.end(); ++child)
        engine->AddRefHandle((ArchetypeIndex)child->handle);
    return m_RefCount;
}

// FUN_0661eaf0: no floor on the decrement; children go through IEngine slot 15.
unsigned long ArchetypeHandle::Release(CEngineObject* engine)
{
    m_RefCount -= 1;
    for (std::vector<ArchetypeChild>::iterator child = m_Children.begin();
         child != m_Children.end(); ++child)
        engine->ReleaseHandle((ArchetypeIndex)child->handle);
    return m_RefCount;
}

// FUN_0661eb30: the first child whose +0x40 equals the CRC. No tests.
ArchetypeChild* ArchetypeHandle::FindChildByCRC(unsigned long crc)
{
    for (std::vector<ArchetypeChild>::iterator child = m_Children.begin();
         child != m_Children.end(); ++child)
    {
        if (child->crc == crc)
            return &*child;
    }
    return nullptr;
}

static EngBaseFreeList g_InstancePool = {sizeof(EngineInstance), nullptr, 0x40, 0};         // DAT_0662b158

// FUN_0661eb60 (pool DAT_0662b158, 0xEC) + FUN_0661eb80 (ctor). A null allocation yields 0,
// which retail then dereferences -- no failure branch.
static EngineInstance* AllocEngineInstance(ArchetypeHandle* handle)
{
    EngineInstance* instance = static_cast<EngineInstance*>(g_InstancePool.Alloc());
    if (instance != nullptr)
        instance->Init(handle);
    return instance;
}

// Packed 3x3 orientation followed by translation (12 floats).
static Transform g_IdentityMatrix = {Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f),
                                     {0.0f, 0.0f, 0.0f}};

static void InitIdentity3X4(Transform* dest)
{
    *dest = g_IdentityMatrix;
}

static void InitInstanceMatrix(EngineInstance* instance)
{
    InitIdentity3X4(&instance->m_Matrix);
}

// FUN_0661eb80.
EngineInstance* EngineInstance::Init(ArchetypeHandle* handle)
{
    std::memset(this, 0, sizeof(EngineInstance));
    m_Archetype = handle;
    m_Extent = -1.0f;
    m_WorldDirty = 1;
    m_JointState[3] = 1.0f;
    m_Relative.type = 0xFFFFFFFF;
    InitInstanceMatrix(this);
    return this;
}

// FUN_0661ec30 (thiscall, this = PARENT).
unsigned char EngineInstance::UnlinkChild(EngineInstance* node)
{
    if (node->m_PrevSibling == nullptr)
        m_FirstChild = node->m_NextSibling;
    else
        node->m_PrevSibling->m_NextSibling = node->m_NextSibling;
    if (node->m_NextSibling == nullptr)
        m_LastChild = node->m_PrevSibling;
    else
        node->m_NextSibling->m_PrevSibling = node->m_PrevSibling;
    m_ChildCount -= 1;
    node->m_Parent = nullptr;
    node->m_NextSibling = nullptr;
    node->m_PrevSibling = nullptr;
    return 1;
}

// FUN_0661ec90: copy 0x17 dwords from constraint+8 to inst+0x5C, then link as the last child.
unsigned char EngineInstance::ConnectChild(EngineInstance* child, const unsigned long* payload)
{
    child->m_WorldDirty = 1;
    std::memcpy(&child->m_Relative, payload, sizeof(child->m_Relative));
    EngineInstance* last = m_LastChild;
    m_LastChild = child;
    if (last == nullptr)
        m_FirstChild = child;
    else
        last->m_NextSibling = child;
    child->m_NextSibling = nullptr;
    child->m_PrevSibling = last;
    m_ChildCount += 1;
    child->m_Parent = this;
    InvalidateExtentChain(1);
    return 1;
}

// FUN_0661ece0 (only caller IEngine slot 33).
void EngineInstance::SetExtentAndInvalidate(float extent, const Vector* vec, unsigned char xform)
{
    if (xform != 0)
    {
        m_Callbacks->SetCenteredRadius((long)this, extent, *vec);
        InvalidateExtentChain(xform);
        return;
    }
    this->m_Extent = extent;
    m_ExtentVec = *vec;
    InvalidateExtentChain(0);
}

// FUN_0661ed40: the transform at +4, slot 9. No checks.
void EngineInstance::TransformExtra(float* outExtent, Vector* outVec)
{
    m_Callbacks->GetCenteredRadius((long)this, outExtent, outVec);
}

// FUN_0661ed60: walk up the parents (+0x10), writing -1 to the extent (+0xD8) until one already
// holds -1 (a dword compare). No test of this.
unsigned char EngineInstance::InvalidateExtentChain(unsigned char fromThis)
{
    EngineInstance* cursor = this;
    if (fromThis == 0)
        cursor = cursor->m_Parent;
    while (cursor != nullptr)
    {
        if (BitCast<unsigned long>(cursor->m_Extent) == 0xBF800000)
            break;
        cursor->m_Extent = -1.0f;
        cursor = cursor->m_Parent;
    }
    return 1;
}

// Distance on the FPU as FUN_0661ed90 does it: the three differences stay unrounded and the
// squares are summed z, y, x.
static double ExtentDistance(const float* a, const float* b)
{
    const double dx = (double)(a[0]) - (double)(b[0]);
    const double dy = (double)(a[1]) - (double)(b[1]);
    const double dz = (double)(a[2]) - (double)(b[2]);
    return std::sqrt(dz * dz + dy * dy + dx * dx);
}

// FUN_0661ed90: the bounding sphere of the instance and its children, cached in +0xD8.
void EngineInstance::ComputeInstanceExtent(unsigned char recursive, float* outExtent,
                                            Vector* outVec)
{
    if (recursive == 0)
    {
        TransformExtra(outExtent, outVec);
        return;
    }
    if (m_Extent > 0.0f)
    {
        *outExtent = m_Extent;
        *outVec = m_ExtentVec;
        return;
    }

    const Transform* worldXf = &m_Callbacks->GetTransform((long)this);
    float ownR = 0.0f;
    Vector ownLocal;
    TransformExtra(&ownR, &ownLocal);
    float ownWorld[3];
    Acquire3DMathEngine()->TransformXform(*reinterpret_cast<Vector*>(ownWorld),
                                                  *worldXf,
                                                  ownLocal);

    float minV[3];
    float maxV[3];
    for (unsigned long axis = 0; axis < 3; ++axis)
    {
        minV[axis] = ownWorld[axis] - ownR;
        maxV[axis] = ownWorld[axis] + ownR;
    }

    EngineInstance* child = m_FirstChild;
    while (child != nullptr)
    {
        const Transform& childXf = child->m_Callbacks->GetTransform((long)child);
        float childR = 0.0f;
        Vector childLocal;
        child->ComputeInstanceExtent(1, &childR, &childLocal);
        float childWorld[3];
        Acquire3DMathEngine()->TransformXform(*reinterpret_cast<Vector*>(childWorld),
                                                      childXf,
                                                      childLocal);
        for (unsigned long axis = 0; axis < 3; ++axis)
        {
            const float lo = childWorld[axis] - childR;
            if (lo < minV[axis])
                minV[axis] = lo;
            const float hi = childWorld[axis] + childR;
            if (maxV[axis] < hi)
                maxV[axis] = hi;
        }
        child = child->m_NextSibling;
    }

    float centerW[3];
    centerW[0] = (maxV[0] + minV[0]) * 0.5f;
    centerW[1] = (maxV[1] + minV[1]) * 0.5f;
    centerW[2] = (maxV[2] + minV[2]) * 0.5f;
    const float spanZ = maxV[2] - minV[2];
    const float spanY = maxV[1] - minV[1];
    const float spanX = maxV[0] - minV[0];
    float widest = spanX < spanY ? spanY : spanX;
    if (widest < spanZ)
        widest = spanZ;
    float radius = widest * 0.5f;
    const double ownSphere = ExtentDistance(centerW, ownWorld) + (double)ownR;
    if (ownSphere > (double)radius)
        radius = (float)ownSphere;

    child = m_FirstChild;
    while (child != nullptr)
    {
        const Transform& childXf = child->m_Callbacks->GetTransform((long)child);
        float childR = 0.0f;
        Vector childLocal;
        child->ComputeInstanceExtent(1, &childR, &childLocal);
        float childWorld[3];
        Acquire3DMathEngine()->TransformXform(*reinterpret_cast<Vector*>(childWorld),
                                                      childXf,
                                                      childLocal);
        const float childSphere =
            (float)(ExtentDistance(childWorld, centerW) + (double)childR);
        if (childSphere > radius)
            radius = childSphere;
        child = child->m_NextSibling;
    }

    Vector localCenter;
    Acquire3DMathEngine()->InverseTransform(localCenter,
                                                    *worldXf,
                                                    *reinterpret_cast<const Vector*>(centerW));
    m_Extent = radius;
    m_ExtentVec = localCenter;
    *outExtent = radius;
    *outVec = localCenter;
}

// The transform's vtable +0x34 with the instance; its AL decides the FUN_0661f210 recursion.
static unsigned char MarkInstanceWorldDirty(EngineInstance* instance)
{
    return (unsigned char)instance->m_Callbacks->JointChanged((long)instance);
}

// FUN_0661f210. No tests.
static void EngineWalkDirtyChildren(EngineInstance* instance)
{
    for (EngineInstance* child = instance->m_FirstChild; child != nullptr; child = child->m_NextSibling)
    {
        if (MarkInstanceWorldDirty(child) != 0)
            EngineWalkDirtyChildren(child);
    }
}

// DAT_0662b178: FUN_0661f250's own lazily created 3DMathEngine.
static CI3DMathEngine* g_ComposeMath = nullptr;

// FUN_0661f250, in retail order.
unsigned char EngineInstance::ComposeWorld()
{
    if (m_Parent == nullptr)
        return 0;
    const unsigned long applied = ApplyJointToLocal(this, 0);
    const Transform& parentWorld = m_Parent->m_Callbacks->GetTransform((long)m_Parent);
    if (g_ComposeMath == nullptr)
        g_ComposeMath = Create3DMathEngine();
    Transform composed;
    g_ComposeMath->MulTransform(composed, // +0x1C
                                        parentWorld,
                                        m_Matrix);
    Transform copy = composed;
    m_Callbacks->SetTransform((long)this, copy);
    if ((applied & 0xFF) != 0)
    {
        InvalidateExtentChain(1);
        if (MarkInstanceWorldDirty(this) != 0)
            EngineWalkDirtyChildren(this);
    }
    return 0;
}

static EngBaseFreeList g_TransformPool = {sizeof(CInstanceTransform), nullptr, 0x40, 0};     // DAT_0662b114

// FUN_0661f2f0 (free list DAT_0662b114) + FUN_0661f310 (ctor: +0x44 = 0, vtable 066295d0).
// The rest of the block is left as the allocator hands it out (slot 0 Init fills it).
static CInstanceTransform* AllocInstanceTransform()
{
    void* block = g_TransformPool.Alloc();
    if (block == nullptr)
        return nullptr;
    return new (block) CInstanceTransform;
}

// LAB_0661f320 (slot 13): returns 0.
bool DACOM_API CInstanceTransform::JointChanged(long inst)
{
    (void)inst;
    return false;
}

// FUN_0661f330 (dtor: vtable back to 066295d0) + FUN_0661f300 (block back to DAT_0662b114).
void CInstanceTransform::Free()
{
    this->~CInstanceTransform();
    g_TransformPool.Free(this);
}

// Engine-owned transform.

// LAB_0661f340 (slot 0). +0x44 (the instance flags) is NOT touched.
void DACOM_API CInstanceTransform::InitializeInstance(long inst)
{
    (void)inst;
    InitIdentity3X4(&m_Xform);
    m_Radius = 0.0f;
    m_Center = {0.0f, 0.0f, 0.0f};
}

// LAB_06612160 (slots 1 and 2): no body.
void DACOM_API CInstanceTransform::CreateInstance(long inst)
{
    (void)inst;
}

void DACOM_API CInstanceTransform::DestroyInstance(long inst)
{
    (void)inst;
}

// LAB_0661f380 (slot 3): +0x28.
void DACOM_API CInstanceTransform::SetPosition(long inst, Vector const& pos)
{
    (void)inst;
    m_Xform.translation = pos;
}

// LAB_0661f3a0 (slot 4): +0x28.
Vector const& DACOM_API CInstanceTransform::GetPosition(long inst) const
{
    (void)inst;
    return m_Xform.translation;
}

// LAB_0661f3b0 (slot 5): nine dwords to +4.
void DACOM_API CInstanceTransform::SetOrientation(long inst, Matrix const& orient)
{
    (void)inst;
    m_Xform.rotation = orient;
}

// LAB_0661f3d0 (slots 6 and 8): +4.
Matrix const& DACOM_API CInstanceTransform::GetOrientation(long inst) const
{
    (void)inst;
    return m_Xform.rotation;
}

Transform const& DACOM_API CInstanceTransform::GetTransform(long inst) const
{
    (void)inst;
    return m_Xform;
}

// LAB_0661f3e0 (slot 7): twelve dwords to +4.
void DACOM_API CInstanceTransform::SetTransform(long inst, Transform const& newXform)
{
    (void)inst;
    m_Xform = newXform;
}

// LAB_0661f400 (slot 9): +0x34, +0x38..+0x40.
void DACOM_API CInstanceTransform::GetCenteredRadius(long inst, float* outRadius,
                                                       Vector* outCenter) const
{
    (void)inst;
    *outRadius = m_Radius;
    *outCenter = m_Center;
}

// LAB_0661f430 (slot 10).
void DACOM_API CInstanceTransform::SetCenteredRadius(long inst, float newRadius,
                                                       Vector const& newCenter)
{
    (void)inst;
    m_Radius = newRadius;
    m_Center = newCenter;
}

// LAB_0661f460 (slot 11).
void DACOM_API CInstanceTransform::SetInstanceFlags(long inst, unsigned long flags)
{
    (void)inst;
    m_InstanceFlags = flags;
}

// LAB_0661f470 (slot 12).
unsigned long DACOM_API CInstanceTransform::GetInstanceFlags(long inst) const
{
    (void)inst;
    return m_InstanceFlags;
}

// The list sentinel the ctor FUN_0661f550 builds for +0x48 and +0x54 (operator new(0x3c)).
// No null test.
static EngineChildNode* CreateListSentinel()
{
    EngineChildNode* sentinel =
        new EngineChildNode;
    sentinel->m_Next = sentinel;
    sentinel->m_Prev = sentinel;
    return sentinel;
}

// FUN_0661f550, in retail order.
void CEngineObject::Construct()
{
    new (this) CEngineObject();
    m_SearchPath = nullptr;
    m_InstanceLookupCount = 0;
    m_InstanceCacheHits = 0;
    m_InstanceCacheValid = 0;
    m_ComponentList = CreateListSentinel();
    m_ComponentCount = 0;
    m_EngineComponentList = CreateListSentinel();
    m_EngineComponentCount = 0;
    m_Initialized = 0;
}

// ---- Fixed-size free lists (see EngBaseFreeList in EngineObject.h) ----
// Element sizes 0x38 / 0xEC / 0x48 (static_asserts above), limit 0x40 and the empty list are
// the values LAB_0661f6a0 / LAB_0661f6e0 / LAB_0661f720 store.
static EngBaseFreeList g_ArchetypeHandlePool = {sizeof(ArchetypeHandle), nullptr, 0x40, 0}; // DAT_0662b168

// FUN_0661f750, in retail order (including the repeated erase of the engine-component list).
void CEngineObject::Destruct()
{
    g_ArchetypeHandlePool.Drain();
    g_InstancePool.Drain();
    g_TransformPool.Drain();
    if (m_SearchPath != nullptr)
    {
        m_SearchPath->Release();
        m_SearchPath = nullptr;
    }
    m_InstanceCacheValid = 0;
    m_Instances.clear();
    m_Archetypes.clear();

    EngineChildNode* sentinel = m_ComponentList;
    EngineChildNode* node = sentinel->m_Next;
    while (node != sentinel)
    {
        node->m_Object->Release();
        EngineChildNode* next = node->m_Next;
        node->m_Prev->m_Next = next;
        next->m_Prev = node->m_Prev;
        DestroyChildNodeValue(node);
        delete node;
        m_ComponentCount -= 1;
        node = next;
    }

    EraseChildNodes(m_EngineComponentList->m_Next, m_EngineComponentList,
                    &m_EngineComponentCount);
    m_Initialized = 0;
    EraseChildNodes(m_EngineComponentList->m_Next, m_EngineComponentList,
                    &m_EngineComponentCount);
    delete m_EngineComponentList;
    m_EngineComponentList = nullptr;
    m_EngineComponentCount = 0;
    EraseChildNodes(m_ComponentList->m_Next, m_ComponentList, &m_ComponentCount);
    delete m_ComponentList;
    m_ComponentList = nullptr;
    m_ComponentCount = 0;
    this->~CEngineObject();
}

ArchetypeHandle* const g_InvalidArchetype =
    reinterpret_cast<ArchetypeHandle*>(INVALID_ARCHETYPE_INDEX);

// FUN_0661f8b0: find(Crc) in the map at +0x30 (lower_bound FUN_0661a260).
ArchetypeHandle* CEngineObject::LookupArchetype(ArchetypeName* name)
{
    if (name->crc == 0)
        return g_InvalidArchetype;
    ArchetypeMap::iterator it = m_Archetypes.find(name->crc);
    if (it == m_Archetypes.end())
        return g_InvalidArchetype;
    return it->second;
}

// .data:0662a5c8 (from the PE bytes): the __FILE__ of every FDUMP site in engine.cpp
// (0661f96a..06622a5d).
static const char* const g_FdumpFileEngine =
    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\EngBase\\Engine\\engine.cpp";

// .data:0662a51c / .data:0662a510 (PE bytes): the status word of the load_engine_components
// aggregation NOTICE (0661fb18 / 0661fb6c).
static const char* const g_StatusOk = "[OK]";
static const char* const g_StatusFailed = "[FAILED]";

// Node names occupy 0x30 bytes; preserve the existing bounded-copy policy.
static void BuildNodeName(char* buffer, const char* source)
{
    if (source == nullptr)
    {
        buffer[0] = '\0';
        return;
    }
    const size_t length = std::strlen(source) + 1;
    std::memcpy(buffer, source, length < 0x30 ? length : 0x30);
}

// Retail strtok on DAT_0662a524 = " \t". First token = name; token starting with '=' then next = value.
static void ParseEngineProfileLine(char* line, char** nameOut, const char** valueOut)
{
    *nameOut = nullptr;
    *valueOut = nullptr;
    char* name = nullptr;
    const char* value = nullptr;
    unsigned char sawEquals = 0;
    char* token = std::strtok(line, " \t");
    while (token != nullptr)
    {
        if (token[0] == ';')
            break;
        if (name == nullptr)
            name = token;
        else if (sawEquals != 0)
            value = token;
        else if (token[0] == '=')
            sawEquals = 1;
        token = std::strtok(nullptr, " \t");
    }
    if (name != nullptr)
    {
        char* space = std::strchr(name, ' ');
        if (space != nullptr)
            *space = '\0';
        char* tab = std::strchr(name, '\t');
        if (tab != nullptr)
            *tab = '\0';
    }
    *nameOut = name;
    *valueOut = value;
}

// LAB_0661f930 / IEngine +0x0C (RET 8). The engine's own refcount is never touched here.
Genresult DACOM_API CEngineObject::LoadEngineComponents(IDAComponent* systemContainer)
{
    if (m_Initialized != 0)
        return GR_OK;

    if (systemContainer == nullptr)
    {
        EngBaseFdump(FDUMP_NOTICE, g_FdumpFileEngine, 0x1A3, "NOTICE",
                     "Engine: load_engine_components: system parameter is NULL, continuing with "
                     "complete faith in the client...");
    }

    ICOManager* dacom = DACOM_Acquire();
    IProfileParser* parser = nullptr;
    if (dacom->QueryInterface(Iids::g_ProfileParser, (void**)(&parser)) < 0)
    {
        EngBaseFdump(FDUMP_ERROR, g_FdumpFileEngine, 0x1AF, "ERROR",
                     "Engine: load_engine_components: unable to acquire IID_IProfileParser");
        if (parser != nullptr)
            parser->Release();
        return GR_GENERIC;
    }

    void* section = parser->OpenSection(g_NameEngine, 3);
    if (section == nullptr)
    {
        m_Initialized = 1;
        if (parser != nullptr)
            parser->Release();
        return GR_OK;
    }

    char line[0x100];
    char nodeName[0x30];
    int lineIndex = 0;
    while (parser->ReadLine(section, lineIndex++, line, sizeof(line)) != 0)
    {
        char* name = nullptr;
        const char* value = nullptr;
        ParseEngineProfileLine(line, &name, &value);
        if (name == nullptr)
            continue;

        IDAComponent* componentInner = nullptr;
        void* created = nullptr;
        AggDesc18 desc;
        desc.size = AGG_DESC_SIZE_ANIMATION;
        desc.name = name;
        desc.outer = this;
        desc.innerOut = &componentInner;
        desc.value = value;
        desc.systemContainer = systemContainer;

        const char* status = g_StatusFailed;
        if (dacom->CreateInstance(reinterpret_cast<Aggdesc*>(&desc), &created) >= 0)
        {
            status = g_StatusOk;
            BuildNodeName(nodeName, name);
            m_ComponentList->Insert(&m_ComponentCount, nodeName,
                                        componentInner);
        }

        char notice[0x1FF0];
        std::sprintf(notice, "ENGINE::load_engine_components: aggregation of '%s' [%s] returned %s\n",
                     name, TextOrEmpty(value), status);
        EngBaseFdump(FDUMP_NOTICE, g_FdumpFileEngine, 0x1FC, "NOTICE", notice);
    }

    // Pass 2. Aggregate is a smart pointer: released before every QI and once after the walk.
    EngineChildNode* sentinel = m_ComponentList;
    IAggregateComponent* aggregate = nullptr;
    EngineChildNode* node = sentinel->m_Next;
    while (node != sentinel)
    {
        if (aggregate != nullptr)
        {
            aggregate->Release();
            aggregate = nullptr;
        }
        if (node->m_Object->QueryInterface(Iids::g_AggregateComponent,
                                         (void**)(&aggregate)) >= 0 &&
            aggregate->Initialize() >= 0)
        {
            node = node->m_Next;
            continue;
        }

        char warning[0x1FF0];
        std::sprintf(warning,
                     "ENGINE::load_engine_components: initialization of '%s' failed, removing "
                     "from aggregate\n",
                     node->m_Name);
        EngBaseFdump(FDUMP_WARNING, g_FdumpFileEngine, 0x224, "WARNING", warning);
        node->m_Prev->m_Next = node->m_Next;
        node->m_Next->m_Prev = node->m_Prev;
        DestroyChildNodeValue(node);
        delete node;
        m_ComponentCount -= 1;
        node = m_ComponentList->m_Next;
    }
    if (aggregate != nullptr)
    {
        aggregate->Release();
        aggregate = nullptr;
    }

    // Pass 3.
    sentinel = m_ComponentList;
    for (node = sentinel->m_Next; node != sentinel; node = node->m_Next)
    {
        IDAComponent* engineComponent = nullptr;
        if (node->m_Object->QueryInterface(Iids::g_EngineComponent,
                                         (void**)(&engineComponent)) < 0)
            continue;
        engineComponent->Release();
        BuildNodeName(nodeName, node->m_Name);
        m_EngineComponentList->Insert(&m_EngineComponentCount, nodeName,
                                          engineComponent);
    }

    m_Initialized = 1;
    if (parser != nullptr)
        parser->Release();
    return GR_OK;
}

// LAB_0661fda0 (IEngine +0x10): only the callback's low byte is tested.
unsigned long DACOM_API CEngineObject::EnumerateEngineComponents(
    int(__cdecl* callback)(const char*, void*))
{
    if (callback == nullptr)
        return m_EngineComponentCount;

    EngineChildNode* sentinel = m_EngineComponentList;
    for (EngineChildNode* node = sentinel->m_Next; node != sentinel; node = node->m_Next)
    {
        if ((unsigned char)(callback(node->m_Name, node->m_Object)) == 0)
            break;
    }
    return m_EngineComponentCount;
}

// LAB_0661fdf0 (IEngine +0x18).
Genresult DACOM_API CEngineObject::SetSearchPath(const char* path)
{
    IDAComponent* created = nullptr;
    if (path == nullptr)
    {
        EngBaseFdump(FDUMP_WARNING, g_FdumpFileEngine, 0x270, "WARNING",
                     "Engine: set_search_path: path is NULL");
    }
    else
    {
        AggDesc8 desc;
        desc.size = AGG_DESC_SIZE_SEARCH_PATH;
        desc.name = g_NameSearchPath;
        if (DACOM_Acquire()->CreateInstance(reinterpret_cast<Aggdesc*>(&desc),
                                            (void**)(&created)) >= 0)
        {
            (static_cast<ISearchPath*>((void*)created))->SetPath(path);
            ReplaceSearchPath(created);
            if (created != nullptr)
                return (Genresult)(created->Release());
            return GR_OK;
        }
        EngBaseFdump(FDUMP_WARNING, g_FdumpFileEngine, 0x275, "WARNING",
                     "Engine: set_search_path: unable to create search path");
    }
    if (created != nullptr)
        return (Genresult)(created->Release());
    return GR_OK;
}

// The smart-pointer assignment into +4 that FUN_0661fee0, LAB_0661fdf0 and LAB_0661ffc0 inline.
void CEngineObject::ReplaceSearchPath(IDAComponent* newPath)
{
    if (m_SearchPath == newPath)
        return;
    if (m_SearchPath != nullptr)
    {
        m_SearchPath->Release();
        m_SearchPath = nullptr;
    }
    m_SearchPath = newPath;
    if (newPath != nullptr)
        newPath->AddRef();
}

// FUN_0661fee0 (IEngine +0x20). Retail returns whatever EAX the last AddRef / Release left (or
// the old pointer); the port returns 0.
Genresult DACOM_API CEngineObject::SetFilesystem(IDAComponent* newPath)
{
    ReplaceSearchPath(newPath);
    return GR_OK;
}

// FUN_0661ff20 (IEngine +0x1C).
Genresult DACOM_API CEngineObject::QuerySearchPath(char* dest, unsigned long maxChars)
{
    ISearchPath* searchPathIface = nullptr;
    if (m_SearchPath != nullptr &&
        m_SearchPath->QueryInterface(Iids::SearchPath,
                                         (void**)(&searchPathIface)) >= 0)
    {
        const Genresult result = searchPathIface->GetPath(dest, maxChars);
        if (searchPathIface != nullptr)
            searchPathIface->Release();
        return result;
    }
    *dest = 0;
    if (searchPathIface != nullptr)
        searchPathIface->Release();
    return GR_OK;
}

// LAB_0661ff90 (IEngine+0x24). No checks.
Genresult DACOM_API CEngineObject::GetSearchPath(IDAComponent** out)
{
    *out = m_SearchPath;
    if (*out == nullptr)
        *out = DACOM_Acquire();
    return (Genresult)(static_cast<IDAComponent*>(*out)->AddRef());
}

// The 0x34 FileSystem descriptor every caller builds inline (LAB_0661ffc0, FUN_066201b0,
// FUN_06611840, ...).
void FillFileSystemDesc(EngBaseFileSystemDesc* desc, const char* path, const char* backend)
{
    std::memset(desc, 0, sizeof(*desc));
    desc->size = offsetof(FileSystemDesc, m_MemBuffer);
    desc->componentName = g_NameFileSystem;
    desc->backendName = backend;
    desc->dataPath = path;
    desc->access = GENERIC_READ;
    desc->shareMode = FILE_SHARE_READ;
    desc->creation = OPEN_EXISTING;
    desc->flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN;
    desc->findHandle = 0xFFFFFFFF;
}

// Retail tests only these two forms.
static bool IsAbsoluteFilePath(const char* path)
{
    if (path[1] == ':')
        return true;
    if (path[0] == '\\' && path[1] == '\\')
        return true;
    return false;
}

// LAB_0661ffc0 (IEngine +0x28).
Genresult DACOM_API CEngineObject::CreateFileSystem(const char* path, IFileSystem** out, IComponentFactory* factory)
{
    if (path == nullptr || out == nullptr)
        return GR_INVALID_PARMS;

    EngBaseFileSystemDesc desc;
    FillFileSystemDesc(&desc, path, nullptr);

    // Every candidate is called through vtable +0xC (CreateInstance): a component factory,
    // the COManager, or whatever +4 holds.
    IComponentFactory* creator = factory;
    if (creator == nullptr)
    {
        if (IsAbsoluteFilePath(path))
        {
            creator = static_cast<IComponentFactory*>((void*)(DACOM_Acquire()));
        }
        else
        {
            if (m_SearchPath == nullptr)
                ReplaceSearchPath(DACOM_Acquire());
            creator = static_cast<IComponentFactory*>((void*)(m_SearchPath));
        }
    }
    return creator->CreateInstance(reinterpret_cast<Aggdesc*>(&desc), (void**)out);
}

static const char* const g_AnonymousFormat = "anonymous-%d";
static unsigned long g_AnonymousIndex = 0;

// LAB_066200c0 (IEngine +0x2C).
ArchetypeIndex DACOM_API CEngineObject::CreateCompoundArchetype(EngineName* inName)
{
    ArchetypeName* name = inName;
    DACOM_CRC::GetCRC32(nullptr);
    ArchetypeName local;
    char anonymous[0x100];
    if (name->crc != 0)
    {
        local.text = name->text;
        local.crc = name->crc;
    }
    else
    {
        local.text = anonymous;
        do
        {
            wsprintfA(anonymous, g_AnonymousFormat, g_AnonymousIndex++);
            local.crc = DACOM_CRC::GetCRC32(anonymous);
        } while (LookupArchetype(&local) != g_InvalidArchetype);
        local.crc = DACOM_CRC::GetCRC32(anonymous);
    }

    void* block = g_ArchetypeHandlePool.Alloc();
    ArchetypeHandle* handle = nullptr;
    if (block != nullptr)
        handle = new (block) ArchetypeHandle(&local);
    m_Archetypes.insert(ArchetypeMap::value_type(local.crc, handle));
    AddRefHandle((ArchetypeIndex)handle);
    return (ArchetypeIndex)handle;
}

// The resize(n) back to the size before a failed FUN_066201b0 (erase, FUN_066230f0).
static void ShrinkArchetypeChildren(ArchetypeHandle* handle, std::size_t count)
{
    handle->m_Children.erase(handle->m_Children.begin() + count, handle->m_Children.end());
}

// The "Object name" / "File name" reads of FUN_066201b0, capped at 0x3F bytes.
static bool ReadPartNameField(IFileSystem* fs, const char* field, char* buffer)
{
    EngBaseFileSystemDesc desc;
    FillFileSystemDesc(&desc, field, nullptr);
    const int handle = fs->OpenByDesc(reinterpret_cast<FileSystemDesc*>(&desc)); // +0x7C
    if (handle == -1)
        return false;
    unsigned long size = fs->GetSize((unsigned long)handle, 0); // +0x28
    if (!(size < 0x3F))
        size = 0x3F;
    bool read = false;
    unsigned long bytesRead = 0;
    if (fs->Read((unsigned long)handle, buffer, size, &bytesRead, 0) != 0 && // +0x14
        bytesRead == size)
    {
        read = true;
        buffer[bytesRead] = '\0';
    }
    fs->CloseFile((unsigned long)handle); // +0x10
    return read;
}

// FUN_066201b0. Retries CreateFileSystem without the parent FS when the first attempt fails.
Genresult CEngineObject::LinkCmpndPartHandle(const char* name, IFileSystem* cmpndFs,
                                             unsigned long findHandle, IFileSystem* parentFs,
                                             ArchetypeChild* child)
{
    EngBaseFileSystemDesc partDesc;
    FillFileSystemDesc(&partDesc, name, nullptr);
    partDesc.findHandle = findHandle;
    IFileSystem* fileFs = nullptr;
    IFileSystem* partFs = nullptr;
    Genresult objectResult = GR_GENERIC;
    Genresult fileResult = GR_GENERIC;
    char fileName[0x40];
    if (cmpndFs->CreateInstance(reinterpret_cast<Aggdesc*>(&partDesc), (void**)&partFs) == 0)
    {
        IFileSystem* fs = partFs;
        objectResult = ReadPartNameField(fs, g_NameObjectName, child->name) ? GR_OK : GR_E_FAIL;
        fileResult = ReadPartNameField(fs, g_NameFileName, fileName) ? GR_OK : GR_E_FAIL;
    }
    if (partFs != nullptr)
    {
        partFs->Release();
        partFs = nullptr;
    }
    if (objectResult < 0 || fileResult < 0)
        return GR_E_FAIL;

    if (CreateFileSystem(fileName, &fileFs, parentFs) != 0) // +0x28
    {
        if (fileFs != nullptr)
        {
            fileFs->Release();
            fileFs = nullptr;
        }
        if (CreateFileSystem(fileName, &fileFs, nullptr) != 0) // +0x28
        {
            if (fileFs != nullptr)
                fileFs->Release();
            return GR_E_FAIL;
        }
    }

    ArchetypeName nested;
    nested.text = fileName;
    nested.crc = DACOM_CRC::GetCRC32(fileName);
    ArchetypeIndex partHandle = CreateArchetypeHandle(&nested, fileFs); // +0x30
    if (partHandle == (ArchetypeIndex)g_InvalidArchetype)
    {
        if (fileFs != nullptr)
            fileFs->Release();
        return GR_E_FAIL;
    }
    child->handle = reinterpret_cast<ArchetypeHandle*>(partHandle);
    child->crc = DACOM_CRC::GetCRC32(child->name);
    if (fileFs != nullptr)
        fileFs->Release();
    return GR_OK;
}

// The child vector's resize(size + 1, element) in FUN_06620500.
static ArchetypeChild* AppendArchetypeChild(ArchetypeHandle* handle)
{
    const std::size_t count = handle->m_Children.size();
    handle->m_Children.resize(count + 1, ArchetypeChild());
    return handle->m_Children.data() + count;
}

static const unsigned long JOINT_UTF_NAME_BYTES = 0x40;
static const unsigned long JOINT_UTF_HEADER_BYTES = 0x80;
static const unsigned long JOINT_UTF_MAX_BYTES = 0xD8;

static void CopyPayloadDwords(unsigned long* dest, const unsigned long* source,
                              unsigned long count)
{
    unsigned long index = 0;
    while (index < count)
    {
        dest[index] = source[index];
        index += 1;
    }
}

// Decode the type-specific joint payload from the UTF record.
static void RemapJointPayload(unsigned long type, const unsigned char* utfExtra,
                              unsigned long* payload)
{
    const unsigned long* source = (const unsigned long*)utfExtra;
    switch (type)
    {
    case JOINT_TYPE_FIX:
    case JOINT_TYPE_TRANS:
    case JOINT_TYPE_LOOSE:
        CopyPayloadDwords(payload + 4, source, 12);
        break;
    case JOINT_TYPE_PRIS:
    case JOINT_TYPE_REV:
        CopyPayloadDwords(payload + 1, source, 20);
        break;
    case JOINT_TYPE_CYL:
        CopyPayloadDwords(payload + 1, source, 22);
        break;
    case JOINT_TYPE_SPHERE:
        CopyPayloadDwords(payload + 1, source, 15);
        payload[16] = source[19];
        payload[17] = source[20];
        CopyPayloadDwords(payload + 19, source + 15, 4);
        break;
    default:
        break;
    }
}

// The record loop of FUN_06620500 for one open Cons file.
static void ApplyConsFileRecords(ArchetypeHandle* handle, IFileSystem* fs, int file,
                                 unsigned long type, unsigned long recordSize, unsigned long fileSize)
{
    unsigned long left = fileSize / recordSize;
    while (left != 0)
    {
        unsigned char buffer[JOINT_UTF_MAX_BYTES];
        unsigned long bytesRead = 0;
        if (fs->Read((unsigned long)file, buffer, recordSize, &bytesRead, 0) != 0 && // +0x14
            bytesRead == recordSize)
        {
            const char* firstName = (const char*)buffer;
            const char* secondName = (const char*)(buffer + JOINT_UTF_NAME_BYTES);
            ArchetypeChild* firstPart =
                handle->FindChildByCRC(DACOM_CRC::GetCRC32(firstName));
            ArchetypeChild* secondPart =
                handle->FindChildByCRC(DACOM_CRC::GetCRC32(secondName));
            if (firstPart == nullptr || secondPart == nullptr)
            {
                char message[0x2000];
                _snprintf(message, sizeof(message), "Joint %s<->%s not found!", firstName,
                          secondName);
                EngBaseFdump(FDUMP_WARNING, g_FdumpFileEngine, 0x389, "WARNING", message);
            }
            else
            {
                // A zeroed temporary appended with insert(end, 1, record) (FUN_066237a0).
                ConstraintRecord record = {};
                record.childPart = secondPart;
                record.parentPart = firstPart;
                record.payload[0] = type;
                RemapJointPayload(type, buffer + JOINT_UTF_HEADER_BYTES, record.payload);
                handle->m_Constraints.push_back(record);
            }
        }
        left -= 1;
    }
}

static unsigned long JointTypeFromName(const char* name)
{
    if (name == nullptr)
        return 0xFFFFFFFF;
    if (DACOM_CRC::CompareStringsI(name, g_NameFix) == 0)
        return JOINT_TYPE_FIX;
    if (DACOM_CRC::CompareStringsI(name, g_NamePris) == 0)
        return JOINT_TYPE_PRIS;
    if (DACOM_CRC::CompareStringsI(name, g_NameRev) == 0)
        return JOINT_TYPE_REV;
    if (DACOM_CRC::CompareStringsI(name, g_NameCyl) == 0)
        return JOINT_TYPE_CYL;
    if (DACOM_CRC::CompareStringsI(name, g_NameSphere) == 0)
        return JOINT_TYPE_SPHERE;
    if (DACOM_CRC::CompareStringsI(name, g_NameTrans) == 0)
        return JOINT_TYPE_TRANS;
    if (DACOM_CRC::CompareStringsI(name, g_NameLoose) == 0)
        return JOINT_TYPE_LOOSE;
    return 0xFFFFFFFF;
}

// The Cons pass of FUN_06620500 ("Cons" is DAT_0662a788).
static void ParseConsConstraints(ArchetypeHandle* handle, IFileSystem* fs)
{
    if (fs->OpenNode(g_NameCons) == 0) // +0x60
        return;
    WIN32_FIND_DATAA findData;
    const int findHandle = fs->FindFirst(g_NameStar, // +0x48
                                      &findData);
    if (findHandle != -1)
    {
        do
        {
            if (findData.cFileName[0] == '.')
                continue;
            EngBaseFileSystemDesc desc;
            FillFileSystemDesc(&desc, findData.cFileName, nullptr);
            desc.findHandle = (unsigned long)findHandle;
            const int file = fs->OpenByDesc(reinterpret_cast<FileSystemDesc*>(&desc)); // +0x7C
            if (file == -1)
                continue;
            const unsigned long fileSize = fs->GetSize((unsigned long)file, 0); // +0x28
            const unsigned long type = JointTypeFromName(findData.cFileName);
            const unsigned long recordSize = JointUTFRecordSize(type);
            if (type == 0xFFFFFFFF)
            {
                EngBaseFdump(FDUMP_WARNING, g_FdumpFileEngine, 0x376, "WARNING",
                             "Engine: unknown joint type, probably random garbage");
                // Retail goes on with RecordSize 0 and divides the file size by it (06620a79
                // DIV EBP); the port skips the file after the warning.
                fs->CloseFile((unsigned long)file); // +0x10
                continue;
            }
            ApplyConsFileRecords(handle, fs, file, type, recordSize, fileSize);
            fs->CloseFile((unsigned long)file); // +0x10
        } while (fs->FindNext((unsigned long)findHandle, // +0x4C
                            &findData) != 0);
        fs->FindClose((unsigned long)findHandle); // +0x50
    }
    fs->OpenNode(g_NameParentDot); // +0x60
}

// .data:0662a798: the text both FUN_06620500 part failures push.
static const char* const g_CmpndPartFailText =
    "Engine: create_compound_archetype: unable to create part archetype, ignoring...";

// FUN_06620500.
Genresult CEngineObject::ParseCmpndChildren(ArchetypeHandle* handle, IFileSystem* cmpndFs,
                                            IFileSystem* parentFs)
{
    if (handle == g_InvalidArchetype || handle == nullptr)
        return GR_E_FAIL;

    std::size_t count = handle->m_Children.size();
    ArchetypeChild* child = AppendArchetypeChild(handle);
    if (LinkCmpndPartHandle(g_NameRoot, cmpndFs, 0xFFFFFFFF, parentFs, child) < 0)
    {
        EngBaseFdump(FDUMP_WARNING, g_FdumpFileEngine, 0x331, "WARNING", g_CmpndPartFailText);
        ShrinkArchetypeChildren(handle, count);
    }

    WIN32_FIND_DATAA findData;
    const int findHandle = cmpndFs->FindFirst(g_NamePartStar, // +0x48
                                      &findData);
    if (findHandle != -1)
    {
        do
        {
            count = handle->m_Children.size();
            child = AppendArchetypeChild(handle);
            if (LinkCmpndPartHandle(findData.cFileName, cmpndFs,
                                    (unsigned long)findHandle, parentFs, child) < 0)
            {
                ShrinkArchetypeChildren(handle, count);
                EngBaseFdump(FDUMP_WARNING, g_FdumpFileEngine, 0x345, "WARNING",
                             g_CmpndPartFailText);
            }
        } while (cmpndFs->FindNext((unsigned long)findHandle, // +0x4C
                            &findData) != 0);
        cmpndFs->FindClose((unsigned long)findHandle); // +0x50
    }

    ParseConsConstraints(handle, cmpndFs);
    return GR_OK;
}

// The Engine +0x58 walk of LAB_06621150: CreateArchetype on every engine component. No checks.
void CEngineObject::FanoutCreateArchetype(ArchetypeHandle* handle, IFileSystem* fileSystem)
{
    EngineChildNode* sentinel = m_EngineComponentList;
    for (EngineChildNode* node = sentinel->m_Next; node != sentinel; node = node->m_Next)
        AsEngineComponent(node->m_Object)->CreateArchetype((ArchetypeIndex)handle, fileSystem);
}

// LAB_06621150 (IEngine +0x30).
ArchetypeIndex DACOM_API CEngineObject::CreateArchetypeHandle(EngineName* name, IFileSystem* fileSystem)
{
    EngBaseFileSystemDesc desc;
    FillFileSystemDesc(&desc, g_NameCmpnd, nullptr);
    IFileSystem* cmpndFs = nullptr;
    if (name->crc == 0)
        return (ArchetypeIndex)g_InvalidArchetype;

    ArchetypeHandle* existing = LookupArchetype(name);
    if (existing != g_InvalidArchetype)
    {
        AddRefHandle((ArchetypeIndex)existing); // +0x38
        return (ArchetypeIndex)existing;
    }
    if (fileSystem == nullptr)
        return (ArchetypeIndex)g_InvalidArchetype;

    ArchetypeHandle* handle = reinterpret_cast<ArchetypeHandle*>(CreateCompoundArchetype(name)); // +0x2C
    if (handle == g_InvalidArchetype)
        return (ArchetypeIndex)g_InvalidArchetype;

    if (fileSystem->CreateInstance(reinterpret_cast<Aggdesc*>(&desc), (void**)&cmpndFs) < 0 ||
        ParseCmpndChildren(handle, cmpndFs, fileSystem) < 0)
        FanoutCreateArchetype(handle, fileSystem);

    if (cmpndFs != nullptr)
        cmpndFs->Release();
    return (ArchetypeIndex)handle;
}

void CEngineObject::FanoutDuplicateArchetype(ArchetypeHandle* newHandle, ArchetypeHandle* oldHandle)
{
    // IEC +0x14 on every node of +0x54, no tests.
    EngineChildNode* sentinel = m_EngineComponentList;
    for (EngineChildNode* node = sentinel->m_Next; node != sentinel; node = node->m_Next)
        AsEngineComponent(node->m_Object)->DuplicateArchetype((ArchetypeIndex)newHandle, (ArchetypeIndex)oldHandle);
}

// LAB_066212c0 (IEngine+0x34).
ArchetypeIndex DACOM_API CEngineObject::DuplicateArchetype(ArchetypeIndex inArchIn, EngineName* inName)
{
    ArchetypeHandle* archIn = reinterpret_cast<ArchetypeHandle*>(inArchIn);
    ArchetypeName* name = inName;
    if (archIn == g_InvalidArchetype)
        return (ArchetypeIndex)g_InvalidArchetype;
    if (archIn != nullptr && archIn->m_Children.size() != 0)
    {
        EngBaseFdump(FDUMP_WARNING, g_FdumpFileEngine, 0x42A, "WARNING",
                     "Engine: duplicate_archetype: arch_index is a compound archetype (not valid).");
        return (ArchetypeIndex)g_InvalidArchetype;
    }
    if (LookupArchetype(name) != g_InvalidArchetype)
    {
        EngBaseFdump(FDUMP_WARNING, g_FdumpFileEngine, 0x42F, "WARNING",
                     "Engine: duplicate_archetype: archetype name already exists in duplicate_archetype().");
        return (ArchetypeIndex)g_InvalidArchetype;
    }

    ArchetypeHandle* newHandle =
        reinterpret_cast<ArchetypeHandle*>(CreateCompoundArchetype(name)); // vtable +0x2C
    if (newHandle == g_InvalidArchetype)
        return (ArchetypeIndex)g_InvalidArchetype;
    FanoutDuplicateArchetype(newHandle, archIn);
    return (ArchetypeIndex)newHandle;
}

// LAB_066213b0 (IEngine +0x38). Retail leaves EAX unwritten for an invalid handle; the port
// returns 0.
unsigned long DACOM_API CEngineObject::AddRefHandle(ArchetypeIndex inHandle)
{
    ArchetypeHandle* handle = reinterpret_cast<ArchetypeHandle*>(inHandle);
    if (handle == g_InvalidArchetype || handle == nullptr)
        return 0;
    return handle->AddRef(this);
}

// LAB_066213d0 (IEngine +0x3C).
unsigned long DACOM_API CEngineObject::ReleaseHandle(ArchetypeIndex inHandle)
{
    ArchetypeHandle* handle = reinterpret_cast<ArchetypeHandle*>(inHandle);
    if (handle == g_InvalidArchetype || handle == nullptr)
        return 0;
    const unsigned long count = handle->Release(this);
    if (count != 0)
        return count;

    EngineChildNode* sentinel = m_EngineComponentList;
    for (EngineChildNode* node = sentinel->m_Next; node != sentinel; node = node->m_Next)
        AsEngineComponent(node->m_Object)->DestroyArchetype((ArchetypeIndex)handle);

    if (m_Archetypes.erase(handle->m_CRC) == 0)
    {
        char message[0x2000];
        std::sprintf(message, "Failed to find %s in archetype name map\n", handle->m_Name.c_str());
        EngBaseFdump(FDUMP_ERROR, g_FdumpFileEngine, 0x47E, "ERROR", message);
    }

    // Retail inlines ~ArchetypeHandle; FUN_0661e9f0 returns the block.
    handle->~ArchetypeHandle();
    g_ArchetypeHandlePool.Free(handle);
    return 0;
}

// LAB_06621530 (IEngine+0x44): lookup + slot 14.
ArchetypeIndex DACOM_API CEngineObject::FindArchetype(EngineName* inName)
{
    ArchetypeName* name = inName;
    ArchetypeHandle* handle = LookupArchetype(name);
    if (handle != g_InvalidArchetype)
        AddRefHandle((ArchetypeIndex)handle);
    return (ArchetypeIndex)handle;
}

// FUN_06621560 (IEngine+0x48): IEC+0x1C on every engine component; the first hr >= 0 wins.
// Out is not tested.
Genresult DACOM_API CEngineObject::QueryEngineComponent(ArchetypeIndex archetype,
                                                         const char* iid, void** out)
{
    *out = nullptr;
    if (archetype == INVALID_ARCHETYPE_INDEX || iid == nullptr)
        return GR_INVALID_PARMS;

    EngineChildNode* sentinel = m_EngineComponentList;
    for (EngineChildNode* node = sentinel->m_Next; node != sentinel; node = node->m_Next)
    {
        const Genresult result = AsEngineComponent(node->m_Object)->QueryArchetype(
            archetype, iid, out);
        if (result >= 0)
            return GR_OK;
    }
    return (Genresult)(-1);
}

static EngineInstance* const g_InvalidInstance =
    reinterpret_cast<EngineInstance*>(INVALID_INSTANCE_INDEX);

// LAB_066215d0 (IEngine+0x58): slot 12, slot 23, slot 15.
InstanceIndex DACOM_API CEngineObject::CreateInstanceFromName(EngineName* inName, IFileSystem* fileSystem,
                                                      IEngineInstance* transform)
{
    ArchetypeName* name = inName;
    ArchetypeIndex handle = CreateArchetypeHandle(name, fileSystem);
    if (handle == (ArchetypeIndex)g_InvalidArchetype)
        return (InstanceIndex)g_InvalidInstance;
    InstanceIndex instance = CreateInstance(handle, transform);
    ReleaseHandle(handle);
    return instance;
}


// FUN_06621630's leaf path. No failure branch and no instance-map insert.
EngineInstance* CEngineObject::CreateLeafInstance(ArchetypeHandle* handle, IEngineInstance* callbacks)
{
    AddRefHandle((ArchetypeIndex)handle);
    EngineInstance* instance = AllocEngineInstance(handle);
    SetInstanceTransform((InstanceIndex)instance, callbacks);
    EngineChildNode* sentinel = m_EngineComponentList;
    for (EngineChildNode* node = sentinel->m_Next; node != sentinel; node = node->m_Next)
        AsEngineComponent(node->m_Object)->CreateInstance((InstanceIndex)instance, (ArchetypeIndex)handle);
    instance->m_Callbacks->CreateInstance((long)instance);
    return instance;
}

// FUN_06621630 (IEngine+0x5C): compound archetypes go through FUN_06622860; otherwise
// allocate, slot 28 and IEC+0x20.
InstanceIndex DACOM_API CEngineObject::CreateInstance(ArchetypeIndex inHandle, IEngineInstance* transform)
{
    ArchetypeHandle* handle = reinterpret_cast<ArchetypeHandle*>(inHandle);
    if (handle == g_InvalidArchetype || handle == nullptr)
        return (InstanceIndex)g_InvalidInstance;
    if (handle->m_Children.size() != 0)
    {
        EngineInstance* root = CreateInstanceTree(handle, transform);
        if (root == g_InvalidInstance)
            return (InstanceIndex)root;
        root->m_Callbacks->CreateInstance((long)root);
        return (InstanceIndex)root;
    }
    return (InstanceIndex)CreateLeafInstance(handle, transform);
}

// FUN_06621710, in retail order.
void CEngineObject::DestroyInstanceBody(EngineInstance* instance)
{
    while (instance->m_FirstChild != nullptr)
        DestroyInstanceBody(instance->m_FirstChild);
    instance->m_Callbacks->DestroyInstance((long)instance);
    if (instance->m_Parent != nullptr)
        instance->m_Parent->UnlinkChild(instance);
    EngineChildNode* sentinel = m_EngineComponentList;
    for (EngineChildNode* node = sentinel->m_Next; node != sentinel; node = node->m_Next)
        AsEngineComponent(node->m_Object)->DestroyInstance((InstanceIndex)instance);
    if ((instance->m_Flags & INSTANCE_FLAG_OWNED_TRANSFORM) != 0 && instance->m_Callbacks != nullptr)
        static_cast<CInstanceTransform*>(instance->m_Callbacks)->Free(); // flag 2: ours
    instance->m_Callbacks = nullptr;
    EraseRootInstance(instance);
    ReleaseHandle((ArchetypeIndex)instance->m_Archetype);
    if (instance->m_ParentArchetype != nullptr)
        ReleaseHandle((ArchetypeIndex)instance->m_ParentArchetype);
    g_InstancePool.Free(instance);
}

// LAB_06621830 (IEngine+0x60): an invalid instance is returned as the result, as retail leaves
// the argument in EAX on that path.
Genresult DACOM_API CEngineObject::DestroyInstance(InstanceIndex inInstance)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (instance == g_InvalidInstance || instance == nullptr)
        return (Genresult)((intptr_t)instance);
    DestroyInstanceBody(instance);
    return GR_OK;
}

// LAB_06621850 (IEngine+0x40). No null test on Out.
EngineName* DACOM_API CEngineObject::GetArchetypeName(EngineName* out, ArchetypeIndex inHandle)
{
    ArchetypeHandle* handle = reinterpret_cast<ArchetypeHandle*>(inHandle);
    if (handle == g_InvalidArchetype || handle == nullptr)
    {
        out->text = nullptr;
        out->crc = DACOM_CRC::GetCRC32(nullptr);
        return out;
    }
    // Retail returns the string's _Ptr (+4), or MSVCP60's _Nullstr when it has none.
    out->text = handle->m_Name.c_str();
    out->crc = handle->m_CRC;                                  // +0x10
    return out;
}

// FUN_066218a0 (IEngine+0x64): inst+8, slot 14.
ArchetypeIndex DACOM_API CEngineObject::GetInstanceArchetype(InstanceIndex inInstance)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (instance == g_InvalidInstance || instance == nullptr)
        return (ArchetypeIndex)g_InvalidArchetype;
    AddRefHandle((ArchetypeIndex)instance->m_Archetype);
    return (ArchetypeIndex)instance->m_Archetype;
}

static void CopyTransformState(IEngineInstance* dest, IEngineInstance* source,
                               EngineInstance* instance)
{
    // Always through the interface on both sides. No tests. The two locals of the centered
    // radius pair are uninitialised in retail; the port zeroes them.
    dest->SetTransform((long)instance, source->GetTransform((long)instance));
    float extra = 0.0f;
    Vector extraVec = {0.0f, 0.0f, 0.0f};
    source->GetCenteredRadius((long)instance, &extra, &extraVec);
    dest->SetCenteredRadius((long)instance, extra, extraVec);
    const unsigned long user = source->GetInstanceFlags((long)instance);
    dest->SetInstanceFlags((long)instance, user);
}

// LAB_066218d0 (IEngine +0x70), in retail order.
Genresult DACOM_API CEngineObject::SetInstanceTransform(InstanceIndex inInstance, IEngineInstance* transform)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    IEngineInstance* newTransform = transform;
    if (instance == g_InvalidInstance || instance == nullptr)
        return GR_OK;
    const unsigned long oldFlags = instance->m_Flags;
    IEngineInstance* old = instance->m_Callbacks;
    IEngineInstance* attached = newTransform;
    if (attached == nullptr)
    {
        instance->m_Flags = oldFlags | INSTANCE_FLAG_OWNED_TRANSFORM;
        attached = AllocInstanceTransform();
    }
    else
    {
        instance->m_Flags = oldFlags & ~INSTANCE_FLAG_OWNED_TRANSFORM;
    }

    if (attached == old)
        return GR_OK;

    attached->InitializeInstance((long)instance);
    if (old != nullptr)
    {
        CopyTransformState(attached, old, instance);
        old->DestroyInstance((long)instance);
    }
    if ((oldFlags & INSTANCE_FLAG_OWNED_TRANSFORM) != 0 && old != nullptr)
        static_cast<CInstanceTransform*>(old)->Free(); // flag 2: ours
    instance->m_Callbacks = attached;
    return GR_OK;
}

// LAB_066219b0 (IEngine +0x74): only -1 is tested. Retail returns Out in EAX; the port
// returns 0.
Genresult DACOM_API CEngineObject::GetInstanceTransformObject(InstanceIndex inInstance, IEngineInstance** inOut)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    IEngineInstance** out = static_cast<IEngineInstance**>(inOut);
    *out = nullptr;
    if (instance != g_InvalidInstance)
        *out = instance->m_Callbacks;
    return GR_OK;
}

// FUN_066219d0 (IEngine+0x78): IEC+0x2C on every engine component. Out is not tested; only
// instance -1 is rejected.
Genresult DACOM_API CEngineObject::QueryInstance(InstanceIndex inInstance, const char* iid, void** out)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    *out = nullptr;
    if (instance == g_InvalidInstance || iid == nullptr)
        return GR_INVALID_PARMS;
    EngineChildNode* sentinel = m_EngineComponentList;
    for (EngineChildNode* node = sentinel->m_Next; node != sentinel; node = node->m_Next)
    {
        const Genresult result = AsEngineComponent(node->m_Object)->QueryInstance((InstanceIndex)instance, iid, out);
        if (result >= 0)
            return GR_OK;
    }
    return (Genresult)(-1);
}

// LAB_06621a40 (IEngine +0x7C): inst+0x28. Retail returns the instance argument; the port
// returns 0.
Genresult DACOM_API CEngineObject::SetInstanceUserData(InstanceIndex inInstance, void* value)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (instance != g_InvalidInstance && instance != nullptr)
        instance->m_UserData = value;
    return GR_OK;
}

// LAB_06621a60 (IEngine +0x80): inst+0x28.
void* DACOM_API CEngineObject::GetInstanceUserData(InstanceIndex inInstance)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (instance == g_InvalidInstance || instance == nullptr)
        return nullptr;
    return instance->m_UserData;
}

// LAB_06621a80 (IEngine +0x84): FUN_0661ece0. Retail leaves the callee's EAX; the port
// returns 0.
Genresult DACOM_API CEngineObject::SetInstanceExtent(InstanceIndex inInstance, unsigned long flags, float extent,
                                                      const Vector* center)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (instance == g_InvalidInstance || instance == nullptr)
        return GR_OK;
    instance->SetExtentAndInvalidate(extent, center, (unsigned char)(flags & 1));
    return GR_OK;
}

static bool IsValidInstance(EngineInstance* instance)
{
    return instance != g_InvalidInstance && instance != nullptr;
}

// LAB_06621ab0, IEngine slot 34 (+0x88).
Genresult DACOM_API CEngineObject::GetInstanceExtent(InstanceIndex inInstance, unsigned long flags,
                                                      float* outExtent, Vector* outCenter)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (!IsValidInstance(instance))
    {
        *outExtent = -1.0f;
        outCenter->z = 0.0f;
        outCenter->y = 0.0f;
        outCenter->x = 0.0f;
        return GR_OK;
    }
    if ((flags & 1) != 0)
    {
        instance->ComputeInstanceExtent(0, outExtent, outCenter);
        return GR_OK;
    }
    instance->ComputeInstanceExtent(1, outExtent, outCenter);
    return GR_OK;
}

void DACOM_API CEngineObject::SetInstancePosition(InstanceIndex inInstance, const Vector* position)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (!IsValidInstance(instance))
        return;
    instance->m_Callbacks->SetPosition((long)instance, *position);
}

// LAB_06621b40 (IEngine +0x90) -> transform +0x10; fallback [DAT_0662b124].
const Vector* DACOM_API CEngineObject::GetInstancePosition(InstanceIndex inInstance)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (!IsValidInstance(instance))
        return &g_IdentityMatrix.translation;
    return &instance->m_Callbacks->GetPosition((long)instance);
}

// LAB_06621b70 (IEngine +0x94) -> transform +0x14.
void DACOM_API CEngineObject::SetInstanceOrientation(InstanceIndex inInstance, const Matrix* rows)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (!IsValidInstance(instance))
        return;
    instance->m_Callbacks->SetOrientation((long)instance, *rows);
}

// LAB_06621ba0 (IEngine +0x98) -> transform +0x18; fallback [DAT_0662b110].
const Matrix* DACOM_API CEngineObject::GetInstanceOrientation(InstanceIndex inInstance)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (!IsValidInstance(instance))
        return &g_IdentityMatrix.rotation;
    return &instance->m_Callbacks->GetOrientation((long)instance);
}

// LAB_06621bd0 (IEngine +0x9C) -> transform +0x1C.
void DACOM_API CEngineObject::SetInstanceMatrix(InstanceIndex inInstance, const Transform* xform)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (!IsValidInstance(instance))
        return;
    instance->m_Callbacks->SetTransform((long)instance, *xform);
}

// LAB_06621c00 (IEngine +0xA0) -> transform +0x20; fallback DAT_0662b128 itself.
const Transform* DACOM_API CEngineObject::GetInstanceTransform(InstanceIndex inInstance)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (!IsValidInstance(instance))
        return &g_IdentityMatrix;
    return &instance->m_Callbacks->GetTransform((long)instance);
}

// LAB_06621c30 (IEngine +0xA8 and +0xB0, one function in both slots): return [DAT_0662b124] --
// the zero translation of the identity, not the matrix. GetIdentityMatrix2 has the same body
// and is folded with it by the linker.
float* DACOM_API CEngineObject::GetIdentityMatrix(void* unused)
{
    (void)unused;
    return &g_IdentityMatrix.translation.x;
}

float* DACOM_API CEngineObject::GetIdentityMatrix2(void* unused)
{
    (void)unused;
    return &g_IdentityMatrix.translation.x;
}

// LAB_06621c40 (IEngine +0xB4) -> transform +0x2C.
void DACOM_API CEngineObject::SetTransformUser(InstanceIndex inInstance, unsigned long inUser)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    void* user = (void*)inUser;
    if (!IsValidInstance(instance))
        return;
    instance->m_Callbacks->SetInstanceFlags((long)instance, (unsigned long)user);
}

// LAB_06621c70 (IEngine +0xB8) -> transform +0x30.
unsigned long DACOM_API CEngineObject::GetTransformUser(InstanceIndex inInstance)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (!IsValidInstance(instance))
        return 0;
    return instance->m_Callbacks->GetInstanceFlags((long)instance);
}

// LAB_06621ca0: the {iid, offset} table at 06629608, then each aggregated component.
Genresult DACOM_API CEngineObject::QueryInterface(const char* iid, void** out)
{
    if (std::strcmp(Iids::g_Engine, iid) == 0 || std::strcmp(Iids::g_Engine2, iid) == 0)
    {
        AddRef();
        *out = this;
        return GR_OK;
    }

    *out = nullptr;
    EngineChildNode* sentinel = m_ComponentList;
    for (EngineChildNode* node = sentinel->m_Next; node != sentinel; node = node->m_Next)
    {
        if (node->m_Object->QueryInterface(iid, out) >= 0)
            return GR_OK;
    }
    *out = nullptr;
    return GR_INTERFACE_UNSUPPORTED;
}

// IEC +0x28 UpdateInstance on every node of +0x54, no tests.
void CEngineObject::FanoutUpdateInstance(EngineInstance* instance, void* arg)
{
    EngineChildNode* sentinel = m_EngineComponentList;
    for (EngineChildNode* node = sentinel->m_Next; node != sentinel; node = node->m_Next)
        AsEngineComponent(node->m_Object)->UpdateInstance((InstanceIndex)instance, arg);
}

// FUN_06621ea0.
void CEngineObject::UpdateInstanceTree(EngineInstance* instance, unsigned long flags, void* arg)
{
    if ((flags & 2) == 2)
        FanoutUpdateInstance(instance, arg);
    if ((flags & 1) == 1)
        return;
    EngineInstance* child = instance->m_FirstChild;
    while (child != nullptr)
    {
        // FUN_06621ea0 always composes each child; flag 8 only gates the ancestor pass in
        // FUN_06621e60.
        child->ComposeWorld();
        UpdateInstanceTree(child, flags, arg);
        child = child->m_NextSibling;
    }
}

// FUN_06621de0 (IEngine+0x14). No checks.
Genresult DACOM_API CEngineObject::NotifyEngineComponents(void* arg)
{
    EngineChildNode* sentinel = m_EngineComponentList;
    for (EngineChildNode* node = sentinel->m_Next; node != sentinel; node = node->m_Next)
        AsEngineComponent(node->m_Object)->Notify(arg);
    for (EngineInstanceMap::iterator it = m_Instances.begin(); it != m_Instances.end();
         ++it)
        UpdateInstanceTree(it->second, 0, nullptr);
    return GR_OK;
}

// FUN_06621e60 (IEngine+0x6C): compose ancestors, IEC+0x28, walk children.
Genresult DACOM_API CEngineObject::UpdateInstance(InstanceIndex inInstance, unsigned long flags, void* arg)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (!IsValidInstance(instance))
        return GR_OK;
    if ((flags & 8) == 0)
        EngineComposeAncestors(instance);
    UpdateInstanceTree(instance, flags, arg);
    return GR_OK;
}

// FUN_06621f20.
static void EngineComposeAncestors(EngineInstance* instance)
{
    if (instance == nullptr || instance->m_Parent == nullptr)
        return;
    EngineComposeAncestors(instance->m_Parent);
    instance->ComposeWorld();
}

// LAB_06621f90 (IEngine+0xBC).
unsigned long DACOM_API CEngineObject::CreateJoint(InstanceIndex inParent, InstanceIndex inChild,
                                                     const unsigned long* payload)
{
    EngineInstance* parent = reinterpret_cast<EngineInstance*>(inParent);
    EngineInstance* child = reinterpret_cast<EngineInstance*>(inChild);
    if (parent == g_InvalidInstance || parent == nullptr)
        return 0;
    if (child == g_InvalidInstance || child == nullptr)
    {
        char message[0x2000];
        EngBaseFdump(FDUMP_WARNING, g_FdumpFileEngine, 0x741, "WARNING",
                     FormatFdumpMessage(message,
                                        "Engine: create_joint: Failing to connect %d <- %d, "
                                        "invalid instances.",
                                        parent, child));
        return 0;
    }
    if (child->m_Parent != nullptr)
    {
        char message[0x2000];
        EngBaseFdump(FDUMP_WARNING, g_FdumpFileEngine, 0x746, "WARNING",
                     FormatFdumpMessage(message,
                                        "Engine: create_joint: Failing to connect %d <- %d, "
                                        "child already has a parent.\n",
                                        parent, child));
        return 0;
    }
    if ((long)(child->m_ChildCount) > 0)
        EraseRootInstance(child);
    parent->ConnectChild(child, payload);
    if (parent->m_ChildCount == 1 && parent->m_Parent == nullptr)
        InsertRootInstance(parent);
    UpdateInstance((InstanceIndex)child, 0, nullptr);
    return 1;
}

// LAB_06622140 (IEngine+0xC0). The instance acted on is Child; Parent only feeds the messages.
unsigned long DACOM_API CEngineObject::DestroyJoint(InstanceIndex inParent, InstanceIndex inChild)
{
    EngineInstance* parent = reinterpret_cast<EngineInstance*>(inParent);
    EngineInstance* child = reinterpret_cast<EngineInstance*>(inChild);
    if (child == g_InvalidInstance || child == nullptr)
    {
        char message[0x2000];
        EngBaseFdump(FDUMP_WARNING, g_FdumpFileEngine, 0x763, "WARNING",
                     FormatFdumpMessage(message,
                                        "Engine: destroy_joint: Failing to disconnect %d <- %d, "
                                        "child not found.",
                                        parent, child));
        return 0;
    }
    if (child->m_Parent == nullptr)
    {
        char message[0x2000];
        EngBaseFdump(FDUMP_WARNING, g_FdumpFileEngine, 0x769, "WARNING",
                     FormatFdumpMessage(message,
                                        "Engine: destroy_joint: Failing to disconnect %d <- %d, "
                                        "not connected.",
                                        parent, child));
        return 0;
    }
    EngineInstance* oldParent = child->m_Parent;
    oldParent->UnlinkChild(child);
    if (oldParent->m_ChildCount == 0 && oldParent->m_Parent == nullptr)
        EraseRootInstance(oldParent);
    if ((long)(child->m_ChildCount) > 0)
        InsertRootInstance(child);
    return 1;
}

// LAB_06612df0 (IEngine+0xE4): always -1.
unsigned long DACOM_API CEngineObject::RejectOperation(void* a, void* b)
{
    (void)a;
    (void)b;
    return 0xFFFFFFFF;
}

// The instance-root map key: the instance pointer as a signed int (FUN_06612e70 compares signed).
static long EngineInstanceKey(EngineInstance* instance)
{
    return (long)((intptr_t)instance);
}

// LAB_066222a0 (IEngine+0xD0): iterate the instance-root map. No checks.
InstanceIndex DACOM_API CEngineObject::FindMappedInstance(InstanceIndex inInstance)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (instance == g_InvalidInstance)
    {
        if (m_Instances.empty())
            return (InstanceIndex)g_InvalidInstance;
        return m_Instances.begin()->first;
    }
    const long key = EngineInstanceKey(instance);
    m_InstanceLookupCount += 1;
    EngineInstanceMap::iterator it;
    if (m_InstanceCacheValid != 0 && m_CachedInstance->first == key)
    {
        m_InstanceCacheHits += 1;
        it = m_CachedInstance;
    }
    else
    {
        it = m_Instances.find(key);
        if (it != m_Instances.end())
        {
            m_CachedInstance = it;
            m_InstanceCacheValid = 1;
        }
    }
    if (it == m_Instances.end())
        return (InstanceIndex)g_InvalidInstance;
    ++it;
    if (it == m_Instances.end())
        return (InstanceIndex)g_InvalidInstance;
    return it->first;
}

// LAB_06622360 (IEngine +0x50): the argument is an archetype handle; only -1 is tested.
Genresult DACOM_API CEngineObject::EnumerateArchetypeConstraints(
    ArchetypeIndex inHandle, int(__cdecl* callback)(ArchetypeIndex, ArchetypeIndex, void*, void*), void* context)
{
    ArchetypeHandle* handle = reinterpret_cast<ArchetypeHandle*>(inHandle);
    if (handle == g_InvalidArchetype)
        return (Genresult)(-1);
    ConstraintRecord* record = handle->m_Constraints.data();
    ConstraintRecord* const end = record + handle->m_Constraints.size();
    while (record != end)
    {
        if ((unsigned char)(callback((ArchetypeIndex)record->parentPart->handle,
                                     (ArchetypeIndex)record->childPart->handle,
                                     &record->payload[0], context)) == 0)
            break;
        record += 1;
    }
    return GR_OK;
}

// FUN_066223b0 (IEngine +0x54): only -1 is tested.
Genresult DACOM_API CEngineObject::EnumerateArchetypeChildren(
    ArchetypeIndex inHandle, int(__cdecl* callback)(ArchetypeIndex, ArchetypeIndex, int, void*), void* context)
{
    ArchetypeHandle* handle = reinterpret_cast<ArchetypeHandle*>(inHandle);
    if (handle == g_InvalidArchetype)
        return (Genresult)(-1);
    ArchetypeChild* child = handle->m_Children.data();
    ArchetypeChild* const end = child + handle->m_Children.size();
    while (child != end)
    {
        if ((unsigned char)(callback((ArchetypeIndex)handle, (ArchetypeIndex)child->handle, 0,
                                     context)) == 0)
            break;
        child += 1;
    }
    return GR_OK;
}

// LAB_06622400 (IEngine+0x4C).
unsigned long DACOM_API CEngineObject::IsCompoundArchetype(ArchetypeIndex inHandle)
{
    ArchetypeHandle* handle = reinterpret_cast<ArchetypeHandle*>(inHandle);
    if (handle == g_InvalidArchetype || handle == nullptr)
        return 0;
    return handle->m_Children.size() != 0 ? 1 : 0;
}

// LAB_06622450 (IEngine+0xE0): find the archetype child record by nested handle.
void* DACOM_API CEngineObject::FindArchetypeChild(ArchetypeIndex inHandle, ArchetypeIndex inChildHandle)
{
    ArchetypeHandle* handle = reinterpret_cast<ArchetypeHandle*>(inHandle);
    ArchetypeHandle* childHandle = reinterpret_cast<ArchetypeHandle*>(inChildHandle);
    if (handle == g_InvalidArchetype || handle == nullptr)
        return nullptr;
    ArchetypeChild* child = handle->m_Children.data();          // end read once
    ArchetypeChild* const end = child + handle->m_Children.size();
    while (child != end)
    {
        if (child->handle == childHandle)
            return child;
        child += 1;
    }
    return nullptr;
}

// LAB_06622480 (IEngine+0xDC): walk +0x10 to root.
InstanceIndex DACOM_API CEngineObject::GetInstanceRoot(InstanceIndex inInstance)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (!IsValidInstance(instance))
        return (InstanceIndex)g_InvalidInstance;
    while (instance->m_Parent != nullptr)
        instance = instance->m_Parent;
    return (InstanceIndex)instance;
}

// LAB_066224b0 (IEngine+0xD4): inst+0x10.
InstanceIndex DACOM_API CEngineObject::GetInstanceParent(InstanceIndex inInstance)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (!IsValidInstance(instance) || instance->m_Parent == nullptr)
        return (InstanceIndex)g_InvalidInstance;
    return (InstanceIndex)instance->m_Parent;
}

// LAB_066224d0 (IEngine+0xD8): first child / next sibling / parent-walk.
InstanceIndex DACOM_API CEngineObject::GetRelatedInstance(InstanceIndex inFrom, unsigned long flags, InstanceIndex inCursor)
{
    EngineInstance* from = reinterpret_cast<EngineInstance*>(inFrom);
    EngineInstance* cursor = reinterpret_cast<EngineInstance*>(inCursor);
    EngineInstance* root = IsValidInstance(from) ? from : nullptr;
    EngineInstance* node = IsValidInstance(cursor) ? cursor : nullptr;
    if (root == nullptr)
        return (InstanceIndex)g_InvalidInstance;
    if (node == nullptr)
        return (InstanceIndex)(root->m_FirstChild != nullptr ? root->m_FirstChild : g_InvalidInstance);
    if ((flags & 1) != 0)
        return (InstanceIndex)(node->m_NextSibling != nullptr ? node->m_NextSibling : g_InvalidInstance);
    if (node->m_FirstChild != nullptr)
        return (InstanceIndex)node->m_FirstChild;
    while (node != nullptr)
    {
        if (node->m_NextSibling != nullptr)
            return (InstanceIndex)node->m_NextSibling;
        node = node->m_Parent;
        if (node == root)
            break;
    }
    return (InstanceIndex)g_InvalidInstance;
}

// LAB_06622530 (IEngine+0x68): Text is the part child (+0xE8, whose name leads the record),
// Crc its +0x40. A root instance (+0xC == 0) gets the empty name.
EngineName* DACOM_API CEngineObject::GetInstanceName(EngineName* out, InstanceIndex inInstance)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (out == nullptr)
        return nullptr;
    if (!IsValidInstance(instance) || instance->m_ParentArchetype == nullptr)
    {
        out->text = nullptr;
        out->crc = DACOM_CRC::GetCRC32(nullptr);
        return out;
    }
    out->text = (char*)(instance->m_PartChild);
    if (instance->m_PartChild != nullptr)
        out->crc = instance->m_PartChild->crc;
    else
        out->crc = DACOM_CRC::GetCRC32(nullptr);
    return out;
}

// LAB_06622580 (IEngine+0xC4): inst+0x5C, or 0 for a root.
EngineJointBlock* DACOM_API CEngineObject::GetInstanceRelative(InstanceIndex inInstance)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (!IsValidInstance(instance) || instance->m_Parent == nullptr)
        return nullptr;
    return &instance->m_Relative;
}

static void CopyJointFloats(float* dest, const float* source, unsigned long count)
{
    if (dest == nullptr || source == nullptr)
        return;
    unsigned long index = 0;
    while (index < count)
    {
        dest[index] = source[index];
        index += 1;
    }
}

// LAB_066225b0 (IEngine+0xCC): get stored joint state. No solver.
unsigned long DACOM_API CEngineObject::GetJointParams(InstanceIndex inInstance, unsigned long index, float* out)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (!IsValidInstance(instance) || instance->m_Parent == nullptr || out == nullptr)
        return 0;
    if (index != 0)
    {
        CopyJointFloats(out, instance->m_JointState, 7);
        return 1;
    }

    const unsigned long type = instance->m_Relative.type;
    if (type == JOINT_TYPE_PRIS || type == JOINT_TYPE_REV)
    {
        CopyJointFloats(out, instance->m_JointState, 1);
        return 1;
    }
    if (type == JOINT_TYPE_CYL)
    {
        CopyJointFloats(out, instance->m_JointState, 2);
        return 1;
    }
    if (type == JOINT_TYPE_SPHERE)
    {
        CopyJointFloats(out, instance->m_JointState + 3, 4);
        return 1;
    }
    if (type == JOINT_TYPE_TRANS)
    {
        CopyJointFloats(out, instance->m_JointState, 3);
        return 1;
    }
    if (type == JOINT_TYPE_LOOSE)
    {
        CopyJointFloats(out, instance->m_JointState, 7);
        return 1;
    }
    return 1;
}

// LAB_066226e0 (IEngine+0xC8): set stored joint state. No solver.
unsigned long DACOM_API CEngineObject::SetJointParams(InstanceIndex inInstance, unsigned long index,
                                                      const float* values)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (!IsValidInstance(instance) || instance->m_Parent == nullptr || values == nullptr)
        return 0;
    if (index != 0)
    {
        // All 7 floats (the Loose case); only the Index == 0 path sets +0xD4.
        CopyJointFloats(instance->m_JointState, values, 7);
        return 1;
    }

    instance->m_WorldDirty = 1;
    const unsigned long type = instance->m_Relative.type;
    if (type == JOINT_TYPE_PRIS || type == JOINT_TYPE_REV)
    {
        const float input = values[0];
        const float minLimit = instance->m_Relative.minimum;
        const float maxLimit = instance->m_Relative.maximum;
        if (minLimit > input)
            instance->m_JointState[0] = minLimit;
        else if (maxLimit < input)
            instance->m_JointState[0] = maxLimit;
        else
            instance->m_JointState[0] = input;
        return 1;
    }
    if (type == JOINT_TYPE_CYL)
    {
        CopyJointFloats(instance->m_JointState, values, 2);
        return 1;
    }
    if (type == JOINT_TYPE_SPHERE)
    {
        CopyJointFloats(instance->m_JointState + 3, values, 4);
        return 1;
    }
    if (type == JOINT_TYPE_TRANS)
    {
        CopyJointFloats(instance->m_JointState, values, 3);
        return 1;
    }
    if (type == JOINT_TYPE_LOOSE)
    {
        CopyJointFloats(instance->m_JointState, values, 7);
        return 1;
    }
    return 1;
}

// FUN_06622860, called only from FUN_06621630 for compound archetypes.
EngineInstance* CEngineObject::CreateInstanceTree(ArchetypeHandle* handle,
                                                   IEngineInstance* callbacks)
{
    if (handle == g_InvalidArchetype || handle == nullptr)
        return g_InvalidInstance;

    std::map<unsigned long, EngineInstance*> parts; // FUN_06623730

    // The caller's transform goes to every child until the first one is created
    // successfully; every later part then gets its own engine-owned transform.
    IEngineInstance* childTransform = callbacks;
    ArchetypeChild* child = handle->m_Children.data();
    while (child != handle->m_Children.data() + handle->m_Children.size())
    {
        // No filtering: slot 23 itself answers -1 for a -1/null handle.
        EngineInstance* childInst =
            reinterpret_cast<EngineInstance*>(CreateInstance((ArchetypeIndex)child->handle, childTransform));
        if (childInst != g_InvalidInstance)
        {
            childInst->m_ParentArchetype = handle; // +0xC
            childInst->m_PartChild = child;        // +0xE8
            // Overwrites an existing entry with the same CRC, as operator[] does.
            parts[child->crc] = childInst;
            AddRefHandle((ArchetypeIndex)handle);
            childTransform = nullptr;
        }
        child += 1;
    }

    EngineInstance* root = nullptr;
    ConstraintRecord* constraint = handle->m_Constraints.data();
    while (constraint != handle->m_Constraints.data() + handle->m_Constraints.size())
    {
        // A record with a null child or parent part is skipped silently.
        if (constraint->childPart != nullptr && constraint->parentPart != nullptr)
        {
            std::map<unsigned long, EngineInstance*>::iterator childIt =
                parts.find(constraint->childPart->crc);
            if (childIt == parts.end())
            {
                EngineName archName;
                const char* archText = GetArchetypeName(&archName, (ArchetypeIndex)handle)->text;
                if (archText == nullptr)
                    archText = "";               // DAT_0662ace4
                char message[0x2000];
                _snprintf(message, sizeof(message),
                          "Unable to find child part '%s' in archetype '%s'",
                          constraint->childPart->name, archText);
                EngBaseFdump(FDUMP_WARNING, g_FdumpFileEngine, 0x8D7, "WARNING", message);
            }
            else
            {
                EngineInstance* childInst = childIt->second;
                std::map<unsigned long, EngineInstance*>::iterator parentIt =
                    parts.find(constraint->parentPart->crc);
                if (parentIt == parts.end())
                {
                    EngineName archName;
                    const char* archText = GetArchetypeName(&archName, (ArchetypeIndex)handle)->text;
                    if (archText == nullptr)
                        archText = "";           // DAT_0662ace4
                    char message[0x2000];
                    _snprintf(message, sizeof(message),
                              "Unable to find parent part '%s' in archetype '%s'",
                              constraint->parentPart->name, archText);
                    EngBaseFdump(FDUMP_WARNING, g_FdumpFileEngine, 0x8E0, "WARNING", message);
                }
                else
                {
                    // The parent is kept as Root even when the connect fails.
                    root = parentIt->second;
                    if (root->ConnectChild(childInst, constraint->payload) == 0)
                        EngBaseFdump(FDUMP_WARNING, g_FdumpFileEngine, 0x8EB, "WARNING",
                                     "Unable to connect child to parent");
                }
            }
        }
        constraint += 1;
    }

    if (root != nullptr)
    {
        // Climb to the top of the last connected parent's tree.
        while (root->m_Parent != nullptr)
            root = root->m_Parent;
    }
    else
    {
        // No constraint connected anything: the part with the lowest CRC.
        if (parts.empty())
            return g_InvalidInstance;
        root = parts.begin()->second;
    }

    // Instance-root map at +0x10, cache at +0x28 / byte +0x2C.
    InsertRootInstance(root);
    return root;
}

// FUN_066235d0 (list insert(where, value)): operator new(0x3c), 0x34-byte value copy.
void EngineChildNode::Insert(unsigned long* count, const char* name, IDAComponent* object)
{
    EngineChildNode* node = new EngineChildNode;
    node->m_Next = this;
    node->m_Prev = m_Prev != nullptr ? m_Prev : node;
    m_Prev = node;
    node->m_Prev->m_Next = node;
    std::memcpy(node->m_Name, name, sizeof(node->m_Name));
    node->m_Object = object;
    *count += 1;
}

// FUN_06623620 (list erase(first, last)).
static void EraseChildNodes(EngineChildNode* first, EngineChildNode* last, unsigned long* count)
{
    EngineChildNode* node = first;
    while (node != last)
    {
        EngineChildNode* next = node->m_Next;
        node->m_Prev->m_Next = node->m_Next;
        node->m_Next->m_Prev = node->m_Prev;
        DestroyChildNodeValue(node);
        delete node;
        *count -= 1;
        node = next;
    }
}

// The map insert FUN_06623ac0 (thiscall on the map at +0x10) with the pair {Instance, Instance}
// and the cache update every caller does after it.
void CEngineObject::InsertRootInstance(EngineInstance* instance)
{
    EngineInstanceMap::iterator it =
        m_Instances.insert(EngineInstanceMap::value_type(EngineInstanceKey(instance), instance))
            .first;
    if (it != m_Instances.end())
    {
        m_CachedInstance = it;
        m_InstanceCacheValid = 1;
    }
}

// The erase every caller inlines (FUN_06625220 / FUN_06624ca0 / FUN_06625500 / FUN_06623200).
void CEngineObject::EraseRootInstance(EngineInstance* instance)
{
    const long key = EngineInstanceKey(instance);
    if (m_InstanceCacheValid != 0 && m_CachedInstance->first == key)
        m_InstanceCacheValid = 0;
    m_Instances.erase(key);
}

// LAB_06625380.
Genresult DACOM_API CEngineFactory::CreateInstance(Aggdesc* desc, void** out)
{
    if (desc->size != AGG_DESC_SIZE_ENGINE || std::strcmp(desc->interfaceName, m_Name) != 0)
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    CEngineObject* object = static_cast<CEngineObject*>(std::calloc(1, sizeof(CEngineObject)));
    if (object == nullptr)
    {
        *out = nullptr;
        return GR_OUT_OF_MEMORY;
    }
    object->Construct();
    object->m_RefCount = 1;
    const Genresult hook = EngBaseAggregationHook(desc);
    if (hook != 0)
    {
        object->Destruct();
        std::free(object);
        *out = nullptr;
        return hook;
    }
    *out = object;
    return GR_OK;
}

// LAB_06625460: count at +0x60.
unsigned long DACOM_API CEngineObject::AddRef()
{
    m_RefCount += 1;
    return m_RefCount;
}

// FUN_06625470: at zero the count is pinned to 1 before the dtor runs.
unsigned long DACOM_API CEngineObject::Release()
{
    if (m_RefCount > 0)
        m_RefCount -= 1;
    if (m_RefCount != 0)
        return m_RefCount;
    m_RefCount = 1;
    Destruct();
    std::free(this);
    return 0;
}

// FUN_066254d0 with the flag clear: the node value's dtor zeroes name[0] and the +0x38 pointer.
static void DestroyChildNodeValue(EngineChildNode* node)
{
    node->m_Name[0] = '\0';
    node->m_Object = nullptr;
}

// PTR_LAB_06621118: joint type to UTF record size (not the FUN_06625560 apply).
static unsigned long JointUTFRecordSize(unsigned long type)
{
    if (type == JOINT_TYPE_FIX || type == JOINT_TYPE_TRANS || type == JOINT_TYPE_LOOSE)
        return 0xB0;
    if (type == JOINT_TYPE_PRIS || type == JOINT_TYPE_REV)
        return 0xD0;
    if (type == JOINT_TYPE_CYL)
        return 0xD8;
    if (type == JOINT_TYPE_SPHERE)
        return 0xD4;
    return 0;
}

static void CopyRelative3X3(Transform* dest, const EngineJointBlock* rel)
{
    dest->rotation = rel->orient;
}

static void CopyRelativeTranslation(Transform* dest, const EngineJointBlock* rel)
{
    dest->translation = rel->childPos;
}

static void ApplyFixJoint(Transform* dest, const EngineJointBlock* rel)
{
    CopyRelative3X3(dest, rel);
    CopyRelativeTranslation(dest, rel);
}

static void AddVec3(Vector* dest, const float* a, const Vector* b)
{
    dest->x = a[0] + b->x;
    dest->y = a[1] + b->y;
    dest->z = a[2] + b->z;
}

static void ApplyTransJoint(Transform* dest, const EngineJointBlock* rel, const float* jointState)
{
    CopyRelative3X3(dest, rel);
    AddVec3(&dest->translation, jointState, &rel->childPos);
}

// FUN_06625560 (thiscall on inst+0x5C); only caller FUN_0661f250.
static unsigned long ApplyJointToLocal(EngineInstance* instance, unsigned char force)
{
    if (instance->m_WorldDirty == 0 && force == 0)
        return 0;
    instance->m_WorldDirty = 0;
    const unsigned long type = instance->m_Relative.type;
    if (type == 0xFFFFFFFF)
        return 0;

    Transform* dest = &instance->m_Matrix;
    const EngineJointBlock* rel = &instance->m_Relative;
    const float* state = instance->m_JointState;
    if (type == JOINT_TYPE_FIX)
        ApplyFixJoint(dest, rel);
    else if (type == JOINT_TYPE_PRIS)
        ApplyPrisJoint(dest, rel, state);
    else if (type == JOINT_TYPE_REV)
        ApplyRevJoint(dest, rel, state);
    else if (type == JOINT_TYPE_CYL)
        ApplyCylJoint(dest, rel, state);
    else if (type == JOINT_TYPE_SPHERE)
        ApplySphereJoint(dest, rel, state);
    else if (type == JOINT_TYPE_TRANS)
        ApplyTransJoint(dest, rel, state);
    else if (type == JOINT_TYPE_LOOSE)
        ApplyLooseJoint(dest, rel, state);
    else
        return 0;
    return 1;
}


// FUN_06625560: this = inst+0x5C, dest = inst+0x2C. Jump table PTR_LAB_0662aa84.
// DAT_06629510 = 0.5f (half-angle). Only 3DMath +0x20/+0x2C/+0x54 are used; there is no IK.
static const float JOINT_HALF_ANGLE = 0.5f;

// Quaternion order is W, X, Y, Z; preserve the float spill sites.
static void AxisAngleToQuat(Quaternion* outQuat, const Vector* axis, float angle)
{
    const double half = (double)angle * (double)JOINT_HALF_ANGLE;
    const double sinValue = std::sin(half);
    const double x = axis->x;
    const double y = axis->y;
    const double z = axis->z;
    const double len = std::sqrt(x * x + y * y + z * z);
    const float k = (float)(sinValue / len);
    outQuat->w = (float)(std::cos(half));
    outQuat->x = (float)((double)k * x);
    outQuat->y = (float)((double)k * y);
    outQuat->z = (float)((double)k * z);
}

static void SubVec3(Vector* dest, const Vector* a, const Vector* b)
{
    dest->x = a->x - b->x;
    dest->y = a->y - b->y;
    dest->z = a->z - b->z;
}

// DAT_0662b1b0: the 3DMathEngine every joint helper re-checks before each call
// (FUN_06628190 creates it).
static CI3DMathEngine* g_JointMath = nullptr;

static CI3DMathEngine* JointMath()
{
    if (g_JointMath == nullptr)
        g_JointMath = Create3DMathEngine();
    return g_JointMath;
}

// Rev / Sphere tail: T = parentPos - Dest 3x3 * childPos, float subtractions.
static void ApplyRestTranslation(Transform* dest, const EngineJointBlock* rel)
{
    Vector rotated;
    MathTransformVec(JointMath(), &rotated, &dest->rotation, &rel->childPos);
    SubVec3(&dest->translation, &rel->parentPos, &rotated);
}

// LAB_066255e0 (Rev): the joint rotation multiplies on the LEFT of the rest 3x3.
static void ApplyRevJoint(Transform* dest, const EngineJointBlock* rel, const float* jointState)
{
    Quaternion quat;
    Matrix rot;
    AxisAngleToQuat(&quat, &rel->axis, jointState[0]);
    MathQuatToMatrix(JointMath(), &rot, &quat);
    Matrix product;
    MathMulMatrix3(JointMath(), &product, &rot, &rel->orient);
    dest->rotation = product;
    ApplyRestTranslation(dest, rel);
}

// Preserve separate float rounding for Y/Z translation intermediates.
static void SlideTranslation(Vector* outT, const EngineJointBlock* rel, float slide, const Vector* v)
{
    const double s = slide;
    const double ax = (double)(rel->axis.x) * s;
    const float ty = (float)(s * (double)(rel->axis.y));
    const float tz = (float)(s * (double)(rel->axis.z));
    const float pz = (float)((double)tz + (double)(rel->parentPos.z));
    outT->x = (float)((ax + (double)(rel->parentPos.x)) - (double)(v->x));
    outT->y = (float)(((double)ty + (double)(rel->parentPos.y)) -
                                 (double)(v->y));
    outT->z = (float)((double)pz - (double)(v->z));
}

// LAB_06625730 (Pris).
static void ApplyPrisJoint(Transform* dest, const EngineJointBlock* rel, const float* jointState)
{
    CopyRelative3X3(dest, rel);
    Vector rotated;
    MathTransformVec(JointMath(), &rotated, &dest->rotation, &rel->childPos);
    SlideTranslation(&dest->translation, rel, jointState[0], &rotated);
}

// LAB_066257f0 (Cyl): rotation from State[1] multiplies on the RIGHT; slide from State[0].
static void ApplyCylJoint(Transform* dest, const EngineJointBlock* rel, const float* jointState)
{
    Quaternion quat;
    Matrix rot;
    AxisAngleToQuat(&quat, &rel->axis, jointState[1]);
    MathQuatToMatrix(JointMath(), &rot, &quat);
    Matrix product;
    MathMulMatrix3(JointMath(), &product, &rel->orient, &rot);
    dest->rotation = product;
    Vector rotated;
    MathTransformVec(JointMath(), &rotated, &dest->rotation, &rel->childPos);
    SlideTranslation(&dest->translation, rel, jointState[0], &rotated);
}

// LAB_06625980 (Sphere): quaternion State[3..6].
static void ApplySphereJoint(Transform* dest, const EngineJointBlock* rel, const float* jointState)
{
    Quaternion quat;
    std::memcpy(&quat, jointState + 3, sizeof(quat));
    Matrix rot;
    MathQuatToMatrix(JointMath(), &rot, &quat);
    Matrix product;
    MathMulMatrix3(JointMath(), &product, &rot, &rel->orient);
    dest->rotation = product;
    ApplyRestTranslation(dest, rel);
}

// LAB_06625af0 (Loose): quaternion State[3..6], translation State[0..2] + childPos.
static void ApplyLooseJoint(Transform* dest, const EngineJointBlock* rel, const float* jointState)
{
    Quaternion quat;
    std::memcpy(&quat, jointState + 3, sizeof(quat));
    Matrix rot;
    MathQuatToMatrix(JointMath(), &rot, &quat);
    Matrix product;
    MathMulMatrix3(JointMath(), &product, &rot, &rel->orient);
    dest->rotation = product;
    AddVec3(&dest->translation, jointState, &rel->childPos);
}

// FUN_06625bd0: an element's first dword is the next link. The memory is not cleared.
void* EngBaseFreeList::Alloc()
{
    void* element = m_FreeHead;
    if (element != nullptr)
    {
        m_FreeHead = *(void**)element;
        m_FreeCount -= 1;
        return element;
    }
    return std::malloc(m_ElementSize);
}

// FUN_06625c00: a negative limit means unbounded.
void EngBaseFreeList::Free(void* element)
{
    if (m_FreeLimit > m_FreeCount || m_FreeLimit < 0)
    {
        m_FreeCount += 1;
        *(void**)element = m_FreeHead;
        m_FreeHead = element;
        return;
    }
    std::free(element);
}

// FUN_06625c40. Live elements are not tracked and are not touched.
void EngBaseFreeList::Drain()
{
    void* element = m_FreeHead;
    while (element != nullptr)
    {
        void* next = *(void**)element;
        std::free(element);
        element = next;
    }
    m_FreeCount = 0;
    m_FreeHead = nullptr;
}

// 06626ce0 (IEngine +0xA4 and +0xAC, also the hardpoint's IEngineComponent UpdateInstance): a
// bare RET 0Ch that leaves EAX unset; the port returns GR_GENERIC. The linker folds the
// identical empty methods as in retail.
Genresult DACOM_API CEngineObject::NoOp41(void* a, void* b)
{
    (void)a;
    (void)b;
    return GR_GENERIC;
}

Genresult DACOM_API CEngineObject::NoOp43(void* a, void* b)
{
    (void)a;
    (void)b;
    return GR_GENERIC;
}
