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
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>

// Helpers local to this file.
namespace
{
    void EngineComposeAncestors(EngineInstance* instance);


    void EraseChildNodes(EngineChildNode* first, EngineChildNode* last, unsigned long* count);
    void DestroyChildNodeValue(EngineChildNode* node);
    unsigned long JointUTFRecordSize(unsigned long type);
    void ApplyRevJoint(Transform* dest, const EngineJointBlock* rel, const float* jointState);
    void ApplyPrisJoint(Transform* dest, const EngineJointBlock* rel, const float* jointState);
    void ApplyCylJoint(Transform* dest, const EngineJointBlock* rel, const float* jointState);
    void ApplySphereJoint(Transform* dest, const EngineJointBlock* rel, const float* jointState);
    void ApplyLooseJoint(Transform* dest, const EngineJointBlock* rel, const float* jointState);
} // namespace

// CEngineObject holds a real std::map (the instance-root map), so only the facet offset is
// asserted; the retail byte layout is documented on the struct.
struct CEngineObject::LayoutCheck
{
    static_assert(offsetof(CEngineObject, m_SearchPath) == 0x04, "Engine.SearchPath");
};
static_assert(sizeof(ConstraintRecord) == 0x64, "constraint record 0x64");
static_assert(offsetof(ConstraintRecord, ChildPart) == 0x00, "constraint.ChildPart");
static_assert(offsetof(ConstraintRecord, ParentPart) == 0x04, "constraint.ParentPart");
static_assert(offsetof(ConstraintRecord, Payload) == 0x08, "constraint.Payload");

// Built on a block from g_ArchetypeHandlePool.
// Retail: 0x0661ea00
ArchetypeHandle::ArchetypeHandle(const ArchetypeName* source)
    : Name(TextOrEmpty(source->Name))
    , CRC(source->CRC)
    , RefCount(0)
{
}

// Every child's handle goes through IEngine::AddRefHandle. No tests.
// Retail: 0x0661eab0
unsigned long ArchetypeHandle::AddRef(CEngineObject* engine)
{
    RefCount += 1;
    for (std::vector<ArchetypeChild>::iterator child = Children.begin();
         child != Children.end(); ++child)
        engine->AddRefHandle((ArchetypeIndex)child->Handle);
    return RefCount;
}

// No floor on the decrement; children go through IEngine::ReleaseHandle.
// Retail: 0x0661eaf0
unsigned long ArchetypeHandle::Release(CEngineObject* engine)
{
    RefCount -= 1;
    for (std::vector<ArchetypeChild>::iterator child = Children.begin();
         child != Children.end(); ++child)
        engine->ReleaseHandle((ArchetypeIndex)child->Handle);
    return RefCount;
}

// The first child whose CRC matches. No tests.
// Retail: 0x0661eb30
ArchetypeChild* ArchetypeHandle::FindChildByCRC(unsigned long childCRC)
{
    for (std::vector<ArchetypeChild>::iterator child = Children.begin();
         child != Children.end(); ++child)
    {
        if (child->CRC == childCRC)
            return &*child;
    }
    return nullptr;
}

// Helpers local to this file.
namespace
{
    EngBaseFreeList g_InstancePool = {sizeof(EngineInstance), nullptr, 0x40, 0};

    // A pool block, then Init. A null allocation yields null, which the callers dereference
    // with no failure branch, as in the original.
    EngineInstance* AllocEngineInstance(ArchetypeHandle* handle)
    {
        EngineInstance* instance = static_cast<EngineInstance*>(g_InstancePool.Alloc());
        if (instance != nullptr)
            instance->Init(handle);
        return instance;
    }

    // Packed 3x3 orientation followed by translation (12 floats).
    Transform g_IdentityMatrix = {Matrix(1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f),
                                  {0.0f, 0.0f, 0.0f}};

    void InitIdentity3X4(Transform* dest)
    {
        *dest = g_IdentityMatrix;
    }

} // namespace

void EngineInstance::InitInstanceMatrix()
{
    InitIdentity3X4(&LocalTransform);
}

// Retail: 0x0661eb80
EngineInstance* EngineInstance::Init(ArchetypeHandle* handle)
{
    *this = EngineInstance();
    Archetype = handle;
    Extent = -1.0f;
    WorldDirty = 1;
    JointState[3] = 1.0f;
    Relative.Type = 0xFFFFFFFF;
    InitInstanceMatrix();
    return this;
}

// This is the parent.
// Retail: 0x0661ec30
unsigned char EngineInstance::UnlinkChild(EngineInstance* node)
{
    if (node->PrevSibling == nullptr)
        FirstChild = node->NextSibling;
    else
        node->PrevSibling->NextSibling = node->NextSibling;
    if (node->NextSibling == nullptr)
        LastChild = node->PrevSibling;
    else
        node->NextSibling->PrevSibling = node->PrevSibling;
    ChildCount -= 1;
    node->Parent = nullptr;
    node->NextSibling = nullptr;
    node->PrevSibling = nullptr;
    return 1;
}

// Copy the joint payload into the child's Relative, then link it as the last child.
// Retail: 0x0661ec90
unsigned char EngineInstance::ConnectChild(EngineInstance* child, const unsigned long* payload)
{
    child->WorldDirty = 1;
    std::memcpy(&child->Relative, payload, sizeof(child->Relative));
    EngineInstance* last = LastChild;
    LastChild = child;
    if (last == nullptr)
        FirstChild = child;
    else
        last->NextSibling = child;
    child->NextSibling = nullptr;
    child->PrevSibling = last;
    ChildCount += 1;
    child->Parent = this;
    InvalidateExtentChain(1);
    return 1;
}

// Only caller: SetInstanceExtent.
// Retail: 0x0661ece0
void EngineInstance::SetExtentAndInvalidate(float extent, const Vector* vec, unsigned char xform)
{
    if (xform != 0)
    {
        Callbacks->SetCenteredRadius((long)this, extent, *vec);
        InvalidateExtentChain(xform);
        return;
    }
    this->Extent = extent;
    ExtentVec = *vec;
    InvalidateExtentChain(0);
}

// The transform's GetCenteredRadius. No checks.
// Retail: 0x0661ed40
void EngineInstance::TransformExtra(float* outExtent, Vector* outVec)
{
    Callbacks->GetCenteredRadius((long)this, outExtent, outVec);
}

// Walk up the parents, writing -1 to Extent until one already holds -1 (compared bit for
// bit). No test of this.
// Retail: 0x0661ed60
unsigned char EngineInstance::InvalidateExtentChain(unsigned char fromThis)
{
    EngineInstance* cursor = this;
    if (fromThis == 0)
        cursor = cursor->Parent;
    while (cursor != nullptr)
    {
        if (BitCast<unsigned long>(cursor->Extent) == 0xBF800000)
            break;
        cursor->Extent = -1.0f;
        cursor = cursor->Parent;
    }
    return 1;
}

// Helpers local to this file.
namespace
{
    // Distance in double for ComputeInstanceExtent: the three differences stay unrounded and
    // the squares are summed z, y, x.
    double ExtentDistance(const float* a, const float* b)
    {
        const double dx = (double)(a[0]) - (double)(b[0]);
        const double dy = (double)(a[1]) - (double)(b[1]);
        const double dz = (double)(a[2]) - (double)(b[2]);
        return std::sqrt(dz * dz + dy * dy + dx * dx);
    }
} // namespace

// The bounding sphere of the instance and its children, cached in Extent.
// Retail: 0x0661ed90
void EngineInstance::ComputeInstanceExtent(unsigned char recursive, float* outExtent,
                                            Vector* outVec)
{
    if (recursive == 0)
    {
        TransformExtra(outExtent, outVec);
        return;
    }
    if (Extent > 0.0f)
    {
        *outExtent = Extent;
        *outVec = ExtentVec;
        return;
    }

    const Transform* worldXf = &Callbacks->GetTransform((long)this);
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

    EngineInstance* child = FirstChild;
    while (child != nullptr)
    {
        const Transform& childXf = child->Callbacks->GetTransform((long)child);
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
        child = child->NextSibling;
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

    child = FirstChild;
    while (child != nullptr)
    {
        const Transform& childXf = child->Callbacks->GetTransform((long)child);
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
        child = child->NextSibling;
    }

    Vector localCenter;
    Acquire3DMathEngine()->InverseTransform(localCenter,
                                                    *worldXf,
                                                    *reinterpret_cast<const Vector*>(centerW));
    Extent = radius;
    ExtentVec = localCenter;
    *outExtent = radius;
    *outVec = localCenter;
}

// Helpers local to this file.
namespace
{
    // The transform's JointChanged; its result decides whether EngineWalkDirtyChildren recurses.
    unsigned char MarkInstanceWorldDirty(EngineInstance* instance)
    {
        return (unsigned char)instance->Callbacks->JointChanged((long)instance);
    }

    // No tests.
    // Retail: 0x0661f210
    void EngineWalkDirtyChildren(EngineInstance* instance)
    {
        for (EngineInstance* child = instance->FirstChild; child != nullptr; child = child->NextSibling)
        {
            if (MarkInstanceWorldDirty(child) != 0)
                EngineWalkDirtyChildren(child);
        }
    }

    // ComposeWorld's own lazily created 3DMathEngine.
    CI3DMathEngine* g_ComposeMath = nullptr;
} // namespace

// In retail order.
// Retail: 0x0661f250
unsigned char EngineInstance::ComposeWorld()
{
    if (Parent == nullptr)
        return 0;
    const unsigned long applied = ApplyJointToLocal(0);
    const Transform& parentWorld = Parent->Callbacks->GetTransform((long)Parent);
    if (g_ComposeMath == nullptr)
        g_ComposeMath = Create3DMathEngine();
    Transform composed;
    g_ComposeMath->MulTransform(composed,
                                        parentWorld,
                                        LocalTransform);
    Transform copy = composed;
    Callbacks->SetTransform((long)this, copy);
    if ((applied & 0xFF) != 0)
    {
        InvalidateExtentChain(1);
        if (MarkInstanceWorldDirty(this) != 0)
            EngineWalkDirtyChildren(this);
    }
    return 0;
}

// Helpers local to this file.
namespace
{
    EngBaseFreeList g_TransformPool = {sizeof(CInstanceTransform), nullptr, 0x40, 0};

    // A pool block, then the constructor. The rest of the block is left as the allocator hands
    // it out (InitializeInstance fills it).
    CInstanceTransform* AllocInstanceTransform()
    {
        void* block = g_TransformPool.Alloc();
        if (block == nullptr)
            return nullptr;
        return new (block) CInstanceTransform;
    }
} // namespace

// Returns 0.
// Retail: 0x0661f320
bool DACOM_API CInstanceTransform::JointChanged(long inst)
{
    (void)inst;
    return false;
}

// The destructor, then the block goes back to g_TransformPool.
// Retail: 0x0661f330
void CInstanceTransform::Free()
{
    this->~CInstanceTransform();
    g_TransformPool.Free(this);
}

// Engine-owned transform.

// m_InstanceFlags is not touched.
// Retail: 0x0661f340
void DACOM_API CInstanceTransform::InitializeInstance(long inst)
{
    (void)inst;
    InitIdentity3X4(&m_Xform);
    m_Radius = 0.0f;
    m_Center = {0.0f, 0.0f, 0.0f};
}

// No body; DestroyInstance shares it.
// Retail: 0x06612160
void DACOM_API CInstanceTransform::CreateInstance(long inst)
{
    (void)inst;
}

// Retail: 0x06612160
void DACOM_API CInstanceTransform::DestroyInstance(long inst)
{
    (void)inst;
}

// Retail: 0x0661f380
void DACOM_API CInstanceTransform::SetPosition(long inst, Vector const& pos)
{
    (void)inst;
    m_Xform.translation = pos;
}

// Retail: 0x0661f3a0
Vector const& DACOM_API CInstanceTransform::GetPosition(long inst) const
{
    (void)inst;
    return m_Xform.translation;
}

// Retail: 0x0661f3b0
void DACOM_API CInstanceTransform::SetOrientation(long inst, Matrix const& orient)
{
    (void)inst;
    m_Xform.rotation = orient;
}

// Shares its body with GetTransform.
// Retail: 0x0661f3d0
Matrix const& DACOM_API CInstanceTransform::GetOrientation(long inst) const
{
    (void)inst;
    return m_Xform.rotation;
}

// Retail: 0x0661f3d0
Transform const& DACOM_API CInstanceTransform::GetTransform(long inst) const
{
    (void)inst;
    return m_Xform;
}

// Retail: 0x0661f3e0
void DACOM_API CInstanceTransform::SetTransform(long inst, Transform const& newXform)
{
    (void)inst;
    m_Xform = newXform;
}

// Retail: 0x0661f400
void DACOM_API CInstanceTransform::GetCenteredRadius(long inst, float* outRadius,
                                                       Vector* outCenter) const
{
    (void)inst;
    *outRadius = m_Radius;
    *outCenter = m_Center;
}

// Retail: 0x0661f430
void DACOM_API CInstanceTransform::SetCenteredRadius(long inst, float newRadius,
                                                       Vector const& newCenter)
{
    (void)inst;
    m_Radius = newRadius;
    m_Center = newCenter;
}

// Retail: 0x0661f460
void DACOM_API CInstanceTransform::SetInstanceFlags(long inst, unsigned long flags)
{
    (void)inst;
    m_InstanceFlags = flags;
}

// Retail: 0x0661f470
unsigned long DACOM_API CInstanceTransform::GetInstanceFlags(long inst) const
{
    (void)inst;
    return m_InstanceFlags;
}

// Helpers local to this file.
namespace
{
    // The list sentinel Construct builds for both component lists. No null test.
    EngineChildNode* CreateListSentinel()
    {
        EngineChildNode* sentinel =
            new EngineChildNode;
        sentinel->Next = sentinel;
        sentinel->Prev = sentinel;
        return sentinel;
    }
} // namespace

// In retail order.
// Retail: 0x0661f550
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

// Variables local to this file.
namespace
{
    // ---- Fixed-size free lists (see EngBaseFreeList in EngineObject.h) ----
    // Each pool starts empty with a limit of 0x40 cached blocks.
    EngBaseFreeList g_ArchetypeHandlePool = {sizeof(ArchetypeHandle), nullptr, 0x40, 0};
} // namespace

// In retail order (including the repeated erase of the engine-component list).
// Retail: 0x0661f750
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
    EngineChildNode* node = sentinel->Next;
    while (node != sentinel)
    {
        node->Object->Release();
        EngineChildNode* next = node->Next;
        node->Prev->Next = next;
        next->Prev = node->Prev;
        DestroyChildNodeValue(node);
        delete node;
        m_ComponentCount -= 1;
        node = next;
    }

    EraseChildNodes(m_EngineComponentList->Next, m_EngineComponentList,
                    &m_EngineComponentCount);
    m_Initialized = 0;
    EraseChildNodes(m_EngineComponentList->Next, m_EngineComponentList,
                    &m_EngineComponentCount);
    delete m_EngineComponentList;
    m_EngineComponentList = nullptr;
    m_EngineComponentCount = 0;
    EraseChildNodes(m_ComponentList->Next, m_ComponentList, &m_ComponentCount);
    delete m_ComponentList;
    m_ComponentList = nullptr;
    m_ComponentCount = 0;
    this->~CEngineObject();
}

// Find by CRC in m_Archetypes.
// Retail: 0x0661f8b0
ArchetypeHandle* CEngineObject::LookupArchetype(ArchetypeName* name)
{
    if (name->CRC == 0)
        return INVALID_ARCHETYPE;
    ArchetypeMap::iterator it = m_Archetypes.find(name->CRC);
    if (it == m_Archetypes.end())
        return INVALID_ARCHETYPE;
    return it->second;
}

// Helpers local to this file.
namespace
{
    // The source path every FDUMP report of the Engine component names.
    const char* const g_FdumpFileEngine =
        "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\EngBase\\Engine\\engine.cpp";

    // The status word of the load_engine_components aggregation NOTICE.
    const char* const g_StatusOk = "[OK]";
    const char* const g_StatusFailed = "[FAILED]";

    // Node names occupy 0x30 bytes; preserve the existing bounded-copy policy.
    void BuildNodeName(char* buffer, const char* source)
    {
        if (source == nullptr)
        {
            buffer[0] = '\0';
            return;
        }
        const size_t length = std::strlen(source) + 1;
        std::memcpy(buffer, source, length < 0x30 ? length : 0x30);
    }

    // strtok on " \t". The first token is the name; after a token starting with '=' the next
    // one is the value.
    void ParseEngineProfileLine(char* line, char** nameOut, const char** valueOut)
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
} // namespace

// The engine's own refcount is never touched here.
// Retail: 0x0661f930
Genresult DACOM_API CEngineObject::LoadEngineComponents(IDAComponent* systemContainer)
{
    if (m_Initialized != 0)
        return GR_OK;

    if (systemContainer == nullptr)
    {
        FdumpAt(FDUMP_NOTICE, g_FdumpFileEngine, 0x1A3,
                "Engine: load_engine_components: system parameter is NULL, continuing with "
                "complete faith in the client...");
    }

    ICOManager* dacom = DACOM_Acquire();
    IProfileParser* parser = nullptr;
    if (dacom->QueryInterface(Iids::g_ProfileParser, (void**)(&parser)) < 0)
    {
        FdumpAt(FDUMP_ERROR, g_FdumpFileEngine, 0x1AF,
                "Engine: load_engine_components: unable to acquire IID_IProfileParser");
        if (parser != nullptr)
            parser->Release();
        return GR_GENERIC;
    }

    void* section = parser->OpenSection(g_NameEngine, IProfileParser::OPEN_SECTION_FLAGS);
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
        EngineComponentDesc desc;
        desc.Size = AGG_DESC_SIZE_ANIMATION;
        desc.InterfaceName = name;
        desc.Outer = this;
        desc.InnerOut = &componentInner;
        desc.Value = value;
        desc.SystemContainer = systemContainer;

        const char* status = g_StatusFailed;
        if (dacom->CreateInstance(&desc, &created) >= 0)
        {
            status = g_StatusOk;
            BuildNodeName(nodeName, name);
            m_ComponentList->Insert(&m_ComponentCount, nodeName,
                                        componentInner);
        }

        char notice[0x1FF0];
        std::sprintf(notice, "ENGINE::load_engine_components: aggregation of '%s' [%s] returned %s\n",
                     name, TextOrEmpty(value), status);
        FdumpAt(FDUMP_NOTICE, g_FdumpFileEngine, 0x1FC, notice);
    }

    // Pass 2. Aggregate is a smart pointer: released before every QI and once after the walk.
    EngineChildNode* sentinel = m_ComponentList;
    IAggregateComponent* aggregate = nullptr;
    EngineChildNode* node = sentinel->Next;
    while (node != sentinel)
    {
        if (aggregate != nullptr)
        {
            aggregate->Release();
            aggregate = nullptr;
        }
        if (node->Object->QueryInterface(Iids::g_AggregateComponent,
                                         (void**)(&aggregate)) >= 0 &&
            aggregate->Initialize() >= 0)
        {
            node = node->Next;
            continue;
        }

        char warning[0x1FF0];
        std::sprintf(warning,
                     "ENGINE::load_engine_components: initialization of '%s' failed, removing "
                     "from aggregate\n",
                     node->Name);
        FdumpAt(FDUMP_WARNING, g_FdumpFileEngine, 0x224, warning);
        node->Prev->Next = node->Next;
        node->Next->Prev = node->Prev;
        DestroyChildNodeValue(node);
        delete node;
        m_ComponentCount -= 1;
        node = m_ComponentList->Next;
    }
    if (aggregate != nullptr)
    {
        aggregate->Release();
        aggregate = nullptr;
    }

    // Pass 3.
    sentinel = m_ComponentList;
    for (node = sentinel->Next; node != sentinel; node = node->Next)
    {
        IDAComponent* engineComponent = nullptr;
        if (node->Object->QueryInterface(Iids::g_EngineComponent,
                                         (void**)(&engineComponent)) < 0)
            continue;
        engineComponent->Release();
        BuildNodeName(nodeName, node->Name);
        m_EngineComponentList->Insert(&m_EngineComponentCount, nodeName,
                                          engineComponent);
    }

    m_Initialized = 1;
    if (parser != nullptr)
        parser->Release();
    return GR_OK;
}

// Only the callback's low byte is tested.
// Retail: 0x0661fda0
unsigned long DACOM_API CEngineObject::EnumerateEngineComponents(
    int(__cdecl* callback)(const char*, void*))
{
    if (callback == nullptr)
        return m_EngineComponentCount;

    EngineChildNode* sentinel = m_EngineComponentList;
    for (EngineChildNode* node = sentinel->Next; node != sentinel; node = node->Next)
    {
        if ((unsigned char)(callback(node->Name, node->Object)) == 0)
            break;
    }
    return m_EngineComponentCount;
}

// Retail: 0x0661fdf0
Genresult DACOM_API CEngineObject::SetSearchPath(const char* path)
{
    IDAComponent* created = nullptr;
    if (path == nullptr)
    {
        FdumpAt(FDUMP_WARNING, g_FdumpFileEngine, 0x270,
                "Engine: set_search_path: path is NULL");
    }
    else
    {
        ComponentDesc desc;
        desc.Size = AGG_DESC_SIZE_SEARCH_PATH;
        desc.InterfaceName = g_NameSearchPath;
        if (DACOM_Acquire()->CreateInstance(&desc,
                                            (void**)(&created)) >= 0)
        {
            (static_cast<ISearchPath*>((void*)created))->SetPath(path);
            ReplaceSearchPath(created);
            if (created != nullptr)
                return (Genresult)(created->Release());
            return GR_OK;
        }
        FdumpAt(FDUMP_WARNING, g_FdumpFileEngine, 0x275,
                "Engine: set_search_path: unable to create search path");
    }
    if (created != nullptr)
        return (Genresult)(created->Release());
    return GR_OK;
}

// The smart-pointer assignment into m_SearchPath that SetFilesystem, SetSearchPath and
// CreateFileSystem share.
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

// The original returns whatever the last AddRef / Release left (or the old pointer); here the
// result is 0.
// Retail: 0x0661fee0
Genresult DACOM_API CEngineObject::SetFilesystem(IDAComponent* newPath)
{
    ReplaceSearchPath(newPath);
    return GR_OK;
}

// Retail: 0x0661ff20
Genresult DACOM_API CEngineObject::QuerySearchPath(char* dest, unsigned long maxChars)
{
    ISearchPath* searchPathIface = nullptr;
    if (m_SearchPath != nullptr &&
        m_SearchPath->QueryInterface(Iids::g_SearchPath,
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

// No checks.
// Retail: 0x0661ff90
Genresult DACOM_API CEngineObject::GetSearchPath(IDAComponent** out)
{
    *out = m_SearchPath;
    if (*out == nullptr)
        *out = DACOM_Acquire();
    return (Genresult)(static_cast<IDAComponent*>(*out)->AddRef());
}

// Helpers local to this file.
namespace
{
    // Only these two forms count, as in the original.
    bool IsAbsoluteFilePath(const char* path)
    {
        if (path[1] == ':')
            return true;
        if (path[0] == '\\' && path[1] == '\\')
            return true;
        return false;
    }
} // namespace

// Retail: 0x0661ffc0
Genresult DACOM_API CEngineObject::CreateFileSystem(const char* path, IFileSystem** out, IComponentFactory* factory)
{
    if (path == nullptr || out == nullptr)
        return GR_INVALID_PARMS;

    FileSystemDesc desc;
    desc.Init(path, g_NameFileSystem);

    // Every candidate is called through CreateInstance: a component factory, the COManager, or
    // whatever m_SearchPath holds.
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
    return creator->CreateInstance(&desc, (void**)out);
}

// Helpers local to this file.
namespace
{
    const char* const g_AnonymousFormat = "anonymous-%d";
    unsigned long g_AnonymousIndex = 0;
} // namespace

// Retail: 0x066200c0
ArchetypeIndex DACOM_API CEngineObject::CreateCompoundArchetype(NameKey* inName)
{
    ArchetypeName* name = inName;
    DACOM_CRC::GetCRC32(nullptr);
    ArchetypeName local;
    char anonymous[0x100];
    if (name->CRC != 0)
    {
        local.Name = name->Name;
        local.CRC = name->CRC;
    }
    else
    {
        local.Name = anonymous;
        do
        {
            wsprintfA(anonymous, g_AnonymousFormat, g_AnonymousIndex++);
            local.CRC = DACOM_CRC::GetCRC32(anonymous);
        } while (LookupArchetype(&local) != INVALID_ARCHETYPE);
        local.CRC = DACOM_CRC::GetCRC32(anonymous);
    }

    void* block = g_ArchetypeHandlePool.Alloc();
    ArchetypeHandle* handle = nullptr;
    if (block != nullptr)
        handle = new (block) ArchetypeHandle(&local);
    m_Archetypes.insert(ArchetypeMap::value_type(local.CRC, handle));
    AddRefHandle((ArchetypeIndex)handle);
    return (ArchetypeIndex)handle;
}

// Helpers local to this file.
namespace
{
    // Shrink back to the size before a failed LinkCmpndPartHandle.
    void ShrinkArchetypeChildren(ArchetypeHandle* handle, std::size_t count)
    {
        handle->Children.erase(handle->Children.begin() + count, handle->Children.end());
    }

    // The "Object name" / "File name" reads of LinkCmpndPartHandle, capped at 0x3F bytes.
    bool ReadPartNameField(IFileSystem* fs, const char* field, char* buffer)
    {
        FileSystemDesc desc;
        desc.Init(field, g_NameFileSystem);
        const int handle = fs->OpenByDesc(&desc);
        if (handle == -1)
            return false;
        unsigned long size = fs->GetSize((unsigned long)handle, 0);
        if (!(size < 0x3F))
            size = 0x3F;
        bool read = false;
        unsigned long bytesRead = 0;
        if (fs->Read((unsigned long)handle, buffer, size, &bytesRead, 0) != 0 &&
            bytesRead == size)
        {
            read = true;
            buffer[bytesRead] = '\0';
        }
        fs->CloseFile((unsigned long)handle);
        return read;
    }
} // namespace

// Retries CreateFileSystem without the parent FS when the first attempt fails.
// Retail: 0x066201b0
Genresult CEngineObject::LinkCmpndPartHandle(const char* name, IFileSystem* cmpndFs,
                                             unsigned long findHandle, IFileSystem* parentFs,
                                             ArchetypeChild* child)
{
    FileSystemDesc partDesc;
    partDesc.Init(name, g_NameFileSystem);
    partDesc.FindHandle = findHandle;
    IFileSystem* fileFs = nullptr;
    IFileSystem* partFs = nullptr;
    Genresult objectResult = GR_GENERIC;
    Genresult fileResult = GR_GENERIC;
    char fileName[0x40];
    if (cmpndFs->CreateInstance(&partDesc, (void**)&partFs) == 0)
    {
        IFileSystem* fs = partFs;
        objectResult = ReadPartNameField(fs, g_NameObjectName, child->Name) ? GR_OK : GR_E_FAIL;
        fileResult = ReadPartNameField(fs, g_NameFileName, fileName) ? GR_OK : GR_E_FAIL;
    }
    if (partFs != nullptr)
    {
        partFs->Release();
        partFs = nullptr;
    }
    if (objectResult < 0 || fileResult < 0)
        return GR_E_FAIL;

    if (CreateFileSystem(fileName, &fileFs, parentFs) != 0)
    {
        if (fileFs != nullptr)
        {
            fileFs->Release();
            fileFs = nullptr;
        }
        if (CreateFileSystem(fileName, &fileFs, nullptr) != 0)
        {
            if (fileFs != nullptr)
                fileFs->Release();
            return GR_E_FAIL;
        }
    }

    ArchetypeName nested;
    nested.Name = fileName;
    nested.CRC = DACOM_CRC::GetCRC32(fileName);
    ArchetypeIndex partHandle = CreateArchetypeHandle(&nested, fileFs);
    if (partHandle == (ArchetypeIndex)INVALID_ARCHETYPE)
    {
        if (fileFs != nullptr)
            fileFs->Release();
        return GR_E_FAIL;
    }
    child->Handle = reinterpret_cast<ArchetypeHandle*>(partHandle);
    child->CRC = DACOM_CRC::GetCRC32(child->Name);
    if (fileFs != nullptr)
        fileFs->Release();
    return GR_OK;
}

// Helpers local to this file.
namespace
{
    // The child vector's resize(size + 1, element) in ParseCmpndChildren.
    ArchetypeChild* AppendArchetypeChild(ArchetypeHandle* handle)
    {
        const std::size_t count = handle->Children.size();
        handle->Children.resize(count + 1, ArchetypeChild());
        return handle->Children.data() + count;
    }

    const unsigned long JOINT_UTF_NAME_BYTES = 0x40;
    const unsigned long JOINT_UTF_HEADER_BYTES = 0x80;
    const unsigned long JOINT_UTF_MAX_BYTES = 0xD8;

    void CopyPayloadDwords(unsigned long* dest, const unsigned long* source,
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
    void RemapJointPayload(unsigned long type, const unsigned char* utfExtra,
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

    // The record loop of ParseCmpndChildren for one open Cons file.
    void ApplyConsFileRecords(ArchetypeHandle* handle, IFileSystem* fs, int file,
                              unsigned long type, unsigned long recordSize, unsigned long fileSize)
    {
        unsigned long left = fileSize / recordSize;
        while (left != 0)
        {
            unsigned char buffer[JOINT_UTF_MAX_BYTES];
            unsigned long bytesRead = 0;
            if (fs->Read((unsigned long)file, buffer, recordSize, &bytesRead, 0) != 0 &&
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
                    FdumpAt(FDUMP_WARNING, g_FdumpFileEngine, 0x389, message);
                }
                else
                {
                    // A zeroed temporary appended at the end.
                    ConstraintRecord record = {};
                    record.ChildPart = secondPart;
                    record.ParentPart = firstPart;
                    record.Payload[0] = type;
                    RemapJointPayload(type, buffer + JOINT_UTF_HEADER_BYTES, record.Payload);
                    handle->Constraints.push_back(record);
                }
            }
            left -= 1;
        }
    }

    unsigned long JointTypeFromName(const char* name)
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

    // The Cons pass of ParseCmpndChildren.
    void ParseConsConstraints(ArchetypeHandle* handle, IFileSystem* fs)
    {
        if (fs->OpenNode(g_NameCons) == 0)
            return;
        WIN32_FIND_DATAA findData;
        const int findHandle = fs->FindFirst(g_NameStar,
                                          &findData);
        if (findHandle != -1)
        {
            do
            {
                if (findData.cFileName[0] == '.')
                    continue;
                FileSystemDesc desc;
                desc.Init(findData.cFileName, g_NameFileSystem);
                desc.FindHandle = (unsigned long)findHandle;
                const int file = fs->OpenByDesc(&desc);
                if (file == -1)
                    continue;
                const unsigned long fileSize = fs->GetSize((unsigned long)file, 0);
                const unsigned long type = JointTypeFromName(findData.cFileName);
                const unsigned long recordSize = JointUTFRecordSize(type);
                if (type == 0xFFFFFFFF)
                {
                    FdumpAt(FDUMP_WARNING, g_FdumpFileEngine, 0x376,
                            "Engine: unknown joint type, probably random garbage");
                    // The original goes on with RecordSize 0 and divides the file size by it;
                    // here the file is skipped after the warning.
                    fs->CloseFile((unsigned long)file);
                    continue;
                }
                ApplyConsFileRecords(handle, fs, file, type, recordSize, fileSize);
                fs->CloseFile((unsigned long)file);
            } while (fs->FindNext((unsigned long)findHandle,
                                &findData) != 0);
            fs->FindClose((unsigned long)findHandle);
        }
        fs->OpenNode(g_NameParentDot);
    }

    // The text both part failures of ParseCmpndChildren report.
    const char* const g_CmpndPartFailText =
        "Engine: create_compound_archetype: unable to create part archetype, ignoring...";
} // namespace

// Retail: 0x06620500
Genresult CEngineObject::ParseCmpndChildren(ArchetypeHandle* handle, IFileSystem* cmpndFs,
                                            IFileSystem* parentFs)
{
    if (handle == INVALID_ARCHETYPE || handle == nullptr)
        return GR_E_FAIL;

    std::size_t count = handle->Children.size();
    ArchetypeChild* child = AppendArchetypeChild(handle);
    if (LinkCmpndPartHandle(g_NameRoot, cmpndFs, 0xFFFFFFFF, parentFs, child) < 0)
    {
        FdumpAt(FDUMP_WARNING, g_FdumpFileEngine, 0x331, g_CmpndPartFailText);
        ShrinkArchetypeChildren(handle, count);
    }

    WIN32_FIND_DATAA findData;
    const int findHandle = cmpndFs->FindFirst(g_NamePartStar,
                                      &findData);
    if (findHandle != -1)
    {
        do
        {
            count = handle->Children.size();
            child = AppendArchetypeChild(handle);
            if (LinkCmpndPartHandle(findData.cFileName, cmpndFs,
                                    (unsigned long)findHandle, parentFs, child) < 0)
            {
                ShrinkArchetypeChildren(handle, count);
                FdumpAt(FDUMP_WARNING, g_FdumpFileEngine, 0x345,
                        g_CmpndPartFailText);
            }
        } while (cmpndFs->FindNext((unsigned long)findHandle,
                            &findData) != 0);
        cmpndFs->FindClose((unsigned long)findHandle);
    }

    ParseConsConstraints(handle, cmpndFs);
    return GR_OK;
}

// The engine-component walk of CreateArchetypeHandle: CreateArchetype on every engine
// component. No checks.
void CEngineObject::FanoutCreateArchetype(ArchetypeHandle* handle, IFileSystem* fileSystem)
{
    EngineChildNode* sentinel = m_EngineComponentList;
    for (EngineChildNode* node = sentinel->Next; node != sentinel; node = node->Next)
        AsEngineComponent(node->Object)->CreateArchetype((ArchetypeIndex)handle, fileSystem);
}

// Retail: 0x06621150
ArchetypeIndex DACOM_API CEngineObject::CreateArchetypeHandle(NameKey* name, IFileSystem* fileSystem)
{
    FileSystemDesc desc;
    desc.Init(g_NameCmpnd, g_NameFileSystem);
    IFileSystem* cmpndFs = nullptr;
    if (name->CRC == 0)
        return (ArchetypeIndex)INVALID_ARCHETYPE;

    ArchetypeHandle* existing = LookupArchetype(name);
    if (existing != INVALID_ARCHETYPE)
    {
        AddRefHandle((ArchetypeIndex)existing);
        return (ArchetypeIndex)existing;
    }
    if (fileSystem == nullptr)
        return (ArchetypeIndex)INVALID_ARCHETYPE;

    ArchetypeHandle* handle = reinterpret_cast<ArchetypeHandle*>(CreateCompoundArchetype(name));
    if (handle == INVALID_ARCHETYPE)
        return (ArchetypeIndex)INVALID_ARCHETYPE;

    if (fileSystem->CreateInstance(&desc, (void**)&cmpndFs) < 0 ||
        ParseCmpndChildren(handle, cmpndFs, fileSystem) < 0)
        FanoutCreateArchetype(handle, fileSystem);

    if (cmpndFs != nullptr)
        cmpndFs->Release();
    return (ArchetypeIndex)handle;
}

void CEngineObject::FanoutDuplicateArchetype(ArchetypeHandle* newHandle, ArchetypeHandle* oldHandle)
{
    // DuplicateArchetype on every engine component, no tests.
    EngineChildNode* sentinel = m_EngineComponentList;
    for (EngineChildNode* node = sentinel->Next; node != sentinel; node = node->Next)
        AsEngineComponent(node->Object)->DuplicateArchetype((ArchetypeIndex)newHandle, (ArchetypeIndex)oldHandle);
}

// Retail: 0x066212c0
ArchetypeIndex DACOM_API CEngineObject::DuplicateArchetype(ArchetypeIndex inArchIn, NameKey* inName)
{
    ArchetypeHandle* archIn = reinterpret_cast<ArchetypeHandle*>(inArchIn);
    ArchetypeName* name = inName;
    if (archIn == INVALID_ARCHETYPE)
        return (ArchetypeIndex)INVALID_ARCHETYPE;
    if (archIn != nullptr && archIn->Children.size() != 0)
    {
        FdumpAt(FDUMP_WARNING, g_FdumpFileEngine, 0x42A,
                "Engine: duplicate_archetype: arch_index is a compound archetype (not valid).");
        return (ArchetypeIndex)INVALID_ARCHETYPE;
    }
    if (LookupArchetype(name) != INVALID_ARCHETYPE)
    {
        FdumpAt(FDUMP_WARNING, g_FdumpFileEngine, 0x42F,
                "Engine: duplicate_archetype: archetype name already exists in duplicate_archetype().");
        return (ArchetypeIndex)INVALID_ARCHETYPE;
    }

    ArchetypeHandle* newHandle =
        reinterpret_cast<ArchetypeHandle*>(CreateCompoundArchetype(name));
    if (newHandle == INVALID_ARCHETYPE)
        return (ArchetypeIndex)INVALID_ARCHETYPE;
    FanoutDuplicateArchetype(newHandle, archIn);
    return (ArchetypeIndex)newHandle;
}

// The original leaves the result unset for an invalid handle; here it is 0.
// Retail: 0x066213b0
unsigned long DACOM_API CEngineObject::AddRefHandle(ArchetypeIndex inHandle)
{
    ArchetypeHandle* handle = reinterpret_cast<ArchetypeHandle*>(inHandle);
    if (handle == INVALID_ARCHETYPE || handle == nullptr)
        return 0;
    return handle->AddRef(this);
}

// Retail: 0x066213d0
unsigned long DACOM_API CEngineObject::ReleaseHandle(ArchetypeIndex inHandle)
{
    ArchetypeHandle* handle = reinterpret_cast<ArchetypeHandle*>(inHandle);
    if (handle == INVALID_ARCHETYPE || handle == nullptr)
        return 0;
    const unsigned long count = handle->Release(this);
    if (count != 0)
        return count;

    EngineChildNode* sentinel = m_EngineComponentList;
    for (EngineChildNode* node = sentinel->Next; node != sentinel; node = node->Next)
        AsEngineComponent(node->Object)->DestroyArchetype((ArchetypeIndex)handle);

    if (m_Archetypes.erase(handle->CRC) == 0)
    {
        char message[0x2000];
        std::sprintf(message, "Failed to find %s in archetype name map\n", handle->Name.c_str());
        FdumpAt(FDUMP_ERROR, g_FdumpFileEngine, 0x47E, message);
    }

    // Destroy the handle and return its block to the pool.
    handle->~ArchetypeHandle();
    g_ArchetypeHandlePool.Free(handle);
    return 0;
}

// LookupArchetype, then AddRefHandle.
// Retail: 0x06621530
ArchetypeIndex DACOM_API CEngineObject::FindArchetype(NameKey* inName)
{
    ArchetypeName* name = inName;
    ArchetypeHandle* handle = LookupArchetype(name);
    if (handle != INVALID_ARCHETYPE)
        AddRefHandle((ArchetypeIndex)handle);
    return (ArchetypeIndex)handle;
}

// QueryArchetype on every engine component; the first result >= 0 wins. Out is not tested.
// Retail: 0x06621560
Genresult DACOM_API CEngineObject::QueryEngineComponent(ArchetypeIndex archetype,
                                                         const char* iid, void** out)
{
    *out = nullptr;
    if (archetype == INVALID_ARCHETYPE_INDEX || iid == nullptr)
        return GR_INVALID_PARMS;

    EngineChildNode* sentinel = m_EngineComponentList;
    for (EngineChildNode* node = sentinel->Next; node != sentinel; node = node->Next)
    {
        const Genresult result = AsEngineComponent(node->Object)->QueryArchetype(
            archetype, iid, out);
        if (result >= 0)
            return GR_OK;
    }
    return (Genresult)(-1);
}

// CreateArchetypeHandle, CreateInstance, ReleaseHandle.
// Retail: 0x066215d0
InstanceIndex DACOM_API CEngineObject::CreateInstanceFromName(NameKey* inName, IFileSystem* fileSystem,
                                                      IEngineInstance* transform)
{
    ArchetypeName* name = inName;
    ArchetypeIndex handle = CreateArchetypeHandle(name, fileSystem);
    if (handle == (ArchetypeIndex)INVALID_ARCHETYPE)
        return (InstanceIndex)INVALID_INSTANCE;
    InstanceIndex instance = CreateInstance(handle, transform);
    ReleaseHandle(handle);
    return instance;
}


// CreateInstance's leaf path. No failure branch and no instance-map insert.
EngineInstance* CEngineObject::CreateLeafInstance(ArchetypeHandle* handle, IEngineInstance* callbacks)
{
    AddRefHandle((ArchetypeIndex)handle);
    EngineInstance* instance = AllocEngineInstance(handle);
    SetInstanceTransform((InstanceIndex)instance, callbacks);
    EngineChildNode* sentinel = m_EngineComponentList;
    for (EngineChildNode* node = sentinel->Next; node != sentinel; node = node->Next)
        AsEngineComponent(node->Object)->CreateInstance((InstanceIndex)instance, (ArchetypeIndex)handle);
    instance->Callbacks->CreateInstance((long)instance);
    return instance;
}

// Compound archetypes go through CreateInstanceTree, the rest through CreateLeafInstance.
// Retail: 0x06621630
InstanceIndex DACOM_API CEngineObject::CreateInstance(ArchetypeIndex inHandle, IEngineInstance* transform)
{
    ArchetypeHandle* handle = reinterpret_cast<ArchetypeHandle*>(inHandle);
    if (handle == INVALID_ARCHETYPE || handle == nullptr)
        return (InstanceIndex)INVALID_INSTANCE;
    if (handle->Children.size() != 0)
    {
        EngineInstance* root = CreateInstanceTree(handle, transform);
        if (root == INVALID_INSTANCE)
            return (InstanceIndex)root;
        root->Callbacks->CreateInstance((long)root);
        return (InstanceIndex)root;
    }
    return (InstanceIndex)CreateLeafInstance(handle, transform);
}

// In retail order.
// Retail: 0x06621710
void CEngineObject::DestroyInstanceBody(EngineInstance* instance)
{
    while (instance->FirstChild != nullptr)
        DestroyInstanceBody(instance->FirstChild);
    instance->Callbacks->DestroyInstance((long)instance);
    if (instance->Parent != nullptr)
        instance->Parent->UnlinkChild(instance);
    EngineChildNode* sentinel = m_EngineComponentList;
    for (EngineChildNode* node = sentinel->Next; node != sentinel; node = node->Next)
        AsEngineComponent(node->Object)->DestroyInstance((InstanceIndex)instance);
    if ((instance->Flags & INSTANCE_FLAG_OWNED_TRANSFORM) != 0 && instance->Callbacks != nullptr)
        static_cast<CInstanceTransform*>(instance->Callbacks)->Free(); // ours
    instance->Callbacks = nullptr;
    EraseRootInstance(instance);
    ReleaseHandle((ArchetypeIndex)instance->Archetype);
    if (instance->ParentArchetype != nullptr)
        ReleaseHandle((ArchetypeIndex)instance->ParentArchetype);
    g_InstancePool.Free(instance);
}

// An invalid instance is returned as the result, as in the original.
// Retail: 0x06621830
Genresult DACOM_API CEngineObject::DestroyInstance(InstanceIndex inInstance)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (instance == INVALID_INSTANCE || instance == nullptr)
        return (Genresult)((intptr_t)instance);
    // A destroyed instance has no callbacks; one still held in the instance pool is refused.
    if (instance->Callbacks == nullptr)
    {
        char message[0x100];
        std::snprintf(message, sizeof(message),
                      "Engine: destroy_instance: instance 0x%08lx is already destroyed; the call "
                      "is ignored",
                      (unsigned long)(uintptr_t)instance);
        FdumpAt(FDUMP_ERROR, g_FdumpFileEngine, __LINE__, message);
        return GR_GENERIC;
    }
    DestroyInstanceBody(instance);
    return GR_OK;
}

// No null test on Out.
// Retail: 0x06621850
NameKey* DACOM_API CEngineObject::GetArchetypeName(NameKey* out, ArchetypeIndex inHandle)
{
    ArchetypeHandle* handle = reinterpret_cast<ArchetypeHandle*>(inHandle);
    if (handle == INVALID_ARCHETYPE || handle == nullptr)
    {
        out->Name = nullptr;
        out->CRC = DACOM_CRC::GetCRC32(nullptr);
        return out;
    }
    out->Name = handle->Name.c_str();
    out->CRC = handle->CRC;
    return out;
}

// The instance's Archetype, AddRef'd.
// Retail: 0x066218a0
ArchetypeIndex DACOM_API CEngineObject::GetInstanceArchetype(InstanceIndex inInstance)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (instance == INVALID_INSTANCE || instance == nullptr)
        return (ArchetypeIndex)INVALID_ARCHETYPE;
    AddRefHandle((ArchetypeIndex)instance->Archetype);
    return (ArchetypeIndex)instance->Archetype;
}

// Helpers local to this file.
namespace
{
    void CopyTransformState(IEngineInstance* dest, IEngineInstance* source,
                            EngineInstance* instance)
    {
        // Always through the interface on both sides. No tests. The original leaves the two
        // locals of the centered radius pair uninitialised; here they start at zero.
        dest->SetTransform((long)instance, source->GetTransform((long)instance));
        float extra = 0.0f;
        Vector extraVec = {0.0f, 0.0f, 0.0f};
        source->GetCenteredRadius((long)instance, &extra, &extraVec);
        dest->SetCenteredRadius((long)instance, extra, extraVec);
        const unsigned long user = source->GetInstanceFlags((long)instance);
        dest->SetInstanceFlags((long)instance, user);
    }
} // namespace

// In the original's order.
// Retail: 0x066218d0
Genresult DACOM_API CEngineObject::SetInstanceTransform(InstanceIndex inInstance, IEngineInstance* transform)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    IEngineInstance* newTransform = transform;
    if (instance == INVALID_INSTANCE || instance == nullptr)
        return GR_OK;
    const unsigned long oldFlags = instance->Flags;
    IEngineInstance* old = instance->Callbacks;
    IEngineInstance* attached = newTransform;
    if (attached == nullptr)
    {
        instance->Flags = oldFlags | INSTANCE_FLAG_OWNED_TRANSFORM;
        attached = AllocInstanceTransform();
    }
    else
    {
        instance->Flags = oldFlags & ~INSTANCE_FLAG_OWNED_TRANSFORM;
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
        static_cast<CInstanceTransform*>(old)->Free(); // ours
    instance->Callbacks = attached;
    return GR_OK;
}

// Only INVALID_INSTANCE is tested. The original returns Out; here the result is 0.
// Retail: 0x066219b0
Genresult DACOM_API CEngineObject::GetInstanceTransformObject(InstanceIndex inInstance, IEngineInstance** inOut)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    IEngineInstance** out = static_cast<IEngineInstance**>(inOut);
    *out = nullptr;
    if (instance != INVALID_INSTANCE)
        *out = instance->Callbacks;
    return GR_OK;
}

// QueryInstance on every engine component. Out is not tested; only INVALID_INSTANCE is
// rejected.
// Retail: 0x066219d0
Genresult DACOM_API CEngineObject::QueryInstance(InstanceIndex inInstance, const char* iid, void** out)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    *out = nullptr;
    if (instance == INVALID_INSTANCE || iid == nullptr)
        return GR_INVALID_PARMS;
    EngineChildNode* sentinel = m_EngineComponentList;
    for (EngineChildNode* node = sentinel->Next; node != sentinel; node = node->Next)
    {
        const Genresult result = AsEngineComponent(node->Object)->QueryInstance((InstanceIndex)instance, iid, out);
        if (result >= 0)
            return GR_OK;
    }
    return (Genresult)(-1);
}

// The original returns the instance argument; here the result is 0.
// Retail: 0x06621a40
Genresult DACOM_API CEngineObject::SetInstanceUserData(InstanceIndex inInstance, void* value)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (instance != INVALID_INSTANCE && instance != nullptr)
        instance->UserData = value;
    return GR_OK;
}

// Retail: 0x06621a60
void* DACOM_API CEngineObject::GetInstanceUserData(InstanceIndex inInstance)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (instance == INVALID_INSTANCE || instance == nullptr)
        return nullptr;
    return instance->UserData;
}

// SetExtentAndInvalidate. The original returns what the callee left; here the result is 0.
// Retail: 0x06621a80
Genresult DACOM_API CEngineObject::SetInstanceExtent(InstanceIndex inInstance, unsigned long flags, float extent,
                                                      const Vector* center)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (instance == INVALID_INSTANCE || instance == nullptr)
        return GR_OK;
    instance->SetExtentAndInvalidate(extent, center, (unsigned char)(flags & 1));
    return GR_OK;
}

// Helpers local to this file.
namespace
{
    bool IsValidInstance(EngineInstance* instance)
    {
        return instance != INVALID_INSTANCE && instance != nullptr;
    }
} // namespace

// Retail: 0x06621ab0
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
    instance->Callbacks->SetPosition((long)instance, *position);
}

// The transform's GetPosition; the identity's translation for an invalid instance.
// Retail: 0x06621b40
const Vector* DACOM_API CEngineObject::GetInstancePosition(InstanceIndex inInstance)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (!IsValidInstance(instance))
        return &g_IdentityMatrix.translation;
    return &instance->Callbacks->GetPosition((long)instance);
}

// The transform's SetOrientation.
// Retail: 0x06621b70
void DACOM_API CEngineObject::SetInstanceOrientation(InstanceIndex inInstance, const Matrix* rows)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (!IsValidInstance(instance))
        return;
    instance->Callbacks->SetOrientation((long)instance, *rows);
}

// The transform's GetOrientation; the identity rotation for an invalid instance.
// Retail: 0x06621ba0
const Matrix* DACOM_API CEngineObject::GetInstanceOrientation(InstanceIndex inInstance)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (!IsValidInstance(instance))
        return &g_IdentityMatrix.rotation;
    return &instance->Callbacks->GetOrientation((long)instance);
}

// The transform's SetTransform.
// Retail: 0x06621bd0
void DACOM_API CEngineObject::SetInstanceMatrix(InstanceIndex inInstance, const Transform* xform)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (!IsValidInstance(instance))
        return;
    instance->Callbacks->SetTransform((long)instance, *xform);
}

// The transform's GetTransform; the identity itself for an invalid instance.
// Retail: 0x06621c00
const Transform* DACOM_API CEngineObject::GetInstanceTransform(InstanceIndex inInstance)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (!IsValidInstance(instance))
        return &g_IdentityMatrix;
    return &instance->Callbacks->GetTransform((long)instance);
}

// Returns the zero translation of the identity, not the matrix. GetIdentityMatrix2 has the
// same body and shares its address.
// Retail: 0x06621c30
float* DACOM_API CEngineObject::GetIdentityMatrix(void* unused)
{
    (void)unused;
    return &g_IdentityMatrix.translation.x;
}

// Retail: 0x06621c30
float* DACOM_API CEngineObject::GetIdentityMatrix2(void* unused)
{
    (void)unused;
    return &g_IdentityMatrix.translation.x;
}

// The transform's SetInstanceFlags.
// Retail: 0x06621c40
void DACOM_API CEngineObject::SetTransformUser(InstanceIndex inInstance, unsigned long inUser)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    void* user = (void*)inUser;
    if (!IsValidInstance(instance))
        return;
    instance->Callbacks->SetInstanceFlags((long)instance, (unsigned long)user);
}

// The transform's GetInstanceFlags.
// Retail: 0x06621c70
unsigned long DACOM_API CEngineObject::GetTransformUser(InstanceIndex inInstance)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (!IsValidInstance(instance))
        return 0;
    return instance->Callbacks->GetInstanceFlags((long)instance);
}

// IEngine and IEngine2 first, then each aggregated component.
// Retail: 0x06621ca0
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
    for (EngineChildNode* node = sentinel->Next; node != sentinel; node = node->Next)
    {
        if (node->Object->QueryInterface(iid, out) >= 0)
            return GR_OK;
    }
    *out = nullptr;
    return GR_INTERFACE_UNSUPPORTED;
}

// UpdateInstance on every engine component, no tests.
void CEngineObject::FanoutUpdateInstance(EngineInstance* instance, void* arg)
{
    EngineChildNode* sentinel = m_EngineComponentList;
    for (EngineChildNode* node = sentinel->Next; node != sentinel; node = node->Next)
        AsEngineComponent(node->Object)->UpdateInstance((InstanceIndex)instance, arg);
}

// Retail: 0x06621ea0
void CEngineObject::UpdateInstanceTree(EngineInstance* instance, unsigned long flags, void* arg)
{
    if ((flags & 2) == 2)
        FanoutUpdateInstance(instance, arg);
    if ((flags & 1) == 1)
        return;
    EngineInstance* child = instance->FirstChild;
    while (child != nullptr)
    {
        // Every child is composed; flag 8 only gates the ancestor pass in UpdateInstance.
        child->ComposeWorld();
        UpdateInstanceTree(child, flags, arg);
        child = child->NextSibling;
    }
}

// No checks.
// Retail: 0x06621de0
Genresult DACOM_API CEngineObject::NotifyEngineComponents(void* arg)
{
    EngineChildNode* sentinel = m_EngineComponentList;
    for (EngineChildNode* node = sentinel->Next; node != sentinel; node = node->Next)
        AsEngineComponent(node->Object)->Notify(arg);
    for (EngineInstanceMap::iterator it = m_Instances.begin(); it != m_Instances.end();
         ++it)
        UpdateInstanceTree(it->second, 0, nullptr);
    return GR_OK;
}

// Compose the ancestors, then UpdateInstanceTree.
// Retail: 0x06621e60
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

// Helpers local to this file.
namespace
{
    // Retail: 0x06621f20
    void EngineComposeAncestors(EngineInstance* instance)
    {
        if (instance == nullptr || instance->Parent == nullptr)
            return;
        EngineComposeAncestors(instance->Parent);
        instance->ComposeWorld();
    }
} // namespace

// Retail: 0x06621f90
unsigned long DACOM_API CEngineObject::CreateJoint(InstanceIndex inParent, InstanceIndex inChild,
                                                     const unsigned long* payload)
{
    EngineInstance* parent = reinterpret_cast<EngineInstance*>(inParent);
    EngineInstance* child = reinterpret_cast<EngineInstance*>(inChild);
    if (parent == INVALID_INSTANCE || parent == nullptr)
        return 0;
    if (child == INVALID_INSTANCE || child == nullptr)
    {
        char message[0x2000];
        FdumpAt(FDUMP_WARNING, g_FdumpFileEngine, 0x741,
                FormatFdumpText(message,
                                        "Engine: create_joint: Failing to connect %d <- %d, "
                                        "invalid instances.",
                                        parent, child));
        return 0;
    }
    if (child->Parent != nullptr)
    {
        char message[0x2000];
        FdumpAt(FDUMP_WARNING, g_FdumpFileEngine, 0x746,
                FormatFdumpText(message,
                                        "Engine: create_joint: Failing to connect %d <- %d, "
                                        "child already has a parent.\n",
                                        parent, child));
        return 0;
    }
    if ((long)(child->ChildCount) > 0)
        EraseRootInstance(child);
    parent->ConnectChild(child, payload);
    if (parent->ChildCount == 1 && parent->Parent == nullptr)
        InsertRootInstance(parent);
    UpdateInstance((InstanceIndex)child, 0, nullptr);
    return 1;
}

// The instance acted on is Child; Parent only feeds the messages.
// Retail: 0x06622140
unsigned long DACOM_API CEngineObject::DestroyJoint(InstanceIndex inParent, InstanceIndex inChild)
{
    EngineInstance* parent = reinterpret_cast<EngineInstance*>(inParent);
    EngineInstance* child = reinterpret_cast<EngineInstance*>(inChild);
    if (child == INVALID_INSTANCE || child == nullptr)
    {
        char message[0x2000];
        FdumpAt(FDUMP_WARNING, g_FdumpFileEngine, 0x763,
                FormatFdumpText(message,
                                        "Engine: destroy_joint: Failing to disconnect %d <- %d, "
                                        "child not found.",
                                        parent, child));
        return 0;
    }
    if (child->Parent == nullptr)
    {
        char message[0x2000];
        FdumpAt(FDUMP_WARNING, g_FdumpFileEngine, 0x769,
                FormatFdumpText(message,
                                        "Engine: destroy_joint: Failing to disconnect %d <- %d, "
                                        "not connected.",
                                        parent, child));
        return 0;
    }
    EngineInstance* oldParent = child->Parent;
    oldParent->UnlinkChild(child);
    if (oldParent->ChildCount == 0 && oldParent->Parent == nullptr)
        EraseRootInstance(oldParent);
    if ((long)(child->ChildCount) > 0)
        InsertRootInstance(child);
    return 1;
}

// Always -1.
// Retail: 0x06612df0
unsigned long DACOM_API CEngineObject::RejectOperation(void* a, void* b)
{
    (void)a;
    (void)b;
    return 0xFFFFFFFF;
}

// Helpers local to this file.
namespace
{
    // The instance-root map key: the instance pointer as a signed int, compared signed as in the
    // original.
    long EngineInstanceKey(EngineInstance* instance)
    {
        return (long)((intptr_t)instance);
    }
} // namespace

// Iterate the instance-root map. No checks.
// Retail: 0x066222a0
InstanceIndex DACOM_API CEngineObject::FindMappedInstance(InstanceIndex inInstance)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (instance == INVALID_INSTANCE)
    {
        if (m_Instances.empty())
            return (InstanceIndex)INVALID_INSTANCE;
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
        return (InstanceIndex)INVALID_INSTANCE;
    ++it;
    if (it == m_Instances.end())
        return (InstanceIndex)INVALID_INSTANCE;
    return it->first;
}

// The argument is an archetype handle; only INVALID_ARCHETYPE is tested.
// Retail: 0x06622360
Genresult DACOM_API CEngineObject::EnumerateArchetypeConstraints(
    ArchetypeIndex inHandle, int(__cdecl* callback)(ArchetypeIndex, ArchetypeIndex, void*, void*), void* context)
{
    ArchetypeHandle* handle = reinterpret_cast<ArchetypeHandle*>(inHandle);
    if (handle == INVALID_ARCHETYPE)
        return (Genresult)(-1);
    ConstraintRecord* record = handle->Constraints.data();
    ConstraintRecord* const end = record + handle->Constraints.size();
    while (record != end)
    {
        if ((unsigned char)(callback((ArchetypeIndex)record->ParentPart->Handle,
                                     (ArchetypeIndex)record->ChildPart->Handle,
                                     &record->Payload[0], context)) == 0)
            break;
        record += 1;
    }
    return GR_OK;
}

// Only INVALID_ARCHETYPE is tested.
// Retail: 0x066223b0
Genresult DACOM_API CEngineObject::EnumerateArchetypeChildren(
    ArchetypeIndex inHandle, int(__cdecl* callback)(ArchetypeIndex, ArchetypeIndex, int, void*), void* context)
{
    ArchetypeHandle* handle = reinterpret_cast<ArchetypeHandle*>(inHandle);
    if (handle == INVALID_ARCHETYPE)
        return (Genresult)(-1);
    ArchetypeChild* child = handle->Children.data();
    ArchetypeChild* const end = child + handle->Children.size();
    while (child != end)
    {
        if ((unsigned char)(callback((ArchetypeIndex)handle, (ArchetypeIndex)child->Handle, 0,
                                     context)) == 0)
            break;
        child += 1;
    }
    return GR_OK;
}

// Retail: 0x06622400
unsigned long DACOM_API CEngineObject::IsCompoundArchetype(ArchetypeIndex inHandle)
{
    ArchetypeHandle* handle = reinterpret_cast<ArchetypeHandle*>(inHandle);
    if (handle == INVALID_ARCHETYPE || handle == nullptr)
        return 0;
    return handle->Children.size() != 0 ? 1 : 0;
}

// Find the archetype child record by nested handle.
// Retail: 0x06622450
void* DACOM_API CEngineObject::FindArchetypeChild(ArchetypeIndex inHandle, ArchetypeIndex inChildHandle)
{
    ArchetypeHandle* handle = reinterpret_cast<ArchetypeHandle*>(inHandle);
    ArchetypeHandle* childHandle = reinterpret_cast<ArchetypeHandle*>(inChildHandle);
    if (handle == INVALID_ARCHETYPE || handle == nullptr)
        return nullptr;
    ArchetypeChild* child = handle->Children.data();          // end read once
    ArchetypeChild* const end = child + handle->Children.size();
    while (child != end)
    {
        if (child->Handle == childHandle)
            return child;
        child += 1;
    }
    return nullptr;
}

// Walk the parents up to the root.
// Retail: 0x06622480
InstanceIndex DACOM_API CEngineObject::GetInstanceRoot(InstanceIndex inInstance)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (!IsValidInstance(instance))
        return (InstanceIndex)INVALID_INSTANCE;
    while (instance->Parent != nullptr)
        instance = instance->Parent;
    return (InstanceIndex)instance;
}

// Retail: 0x066224b0
InstanceIndex DACOM_API CEngineObject::GetInstanceParent(InstanceIndex inInstance)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (!IsValidInstance(instance) || instance->Parent == nullptr)
        return (InstanceIndex)INVALID_INSTANCE;
    return (InstanceIndex)instance->Parent;
}

// First child / next sibling / parent walk.
// Retail: 0x066224d0
InstanceIndex DACOM_API CEngineObject::GetRelatedInstance(InstanceIndex inFrom, unsigned long flags, InstanceIndex inCursor)
{
    EngineInstance* from = reinterpret_cast<EngineInstance*>(inFrom);
    EngineInstance* cursor = reinterpret_cast<EngineInstance*>(inCursor);
    EngineInstance* root = IsValidInstance(from) ? from : nullptr;
    EngineInstance* node = IsValidInstance(cursor) ? cursor : nullptr;
    if (root == nullptr)
        return (InstanceIndex)INVALID_INSTANCE;
    if (node == nullptr)
        return (InstanceIndex)(root->FirstChild != nullptr ? root->FirstChild : INVALID_INSTANCE);
    if ((flags & 1) != 0)
        return (InstanceIndex)(node->NextSibling != nullptr ? node->NextSibling : INVALID_INSTANCE);
    if (node->FirstChild != nullptr)
        return (InstanceIndex)node->FirstChild;
    while (node != nullptr)
    {
        if (node->NextSibling != nullptr)
            return (InstanceIndex)node->NextSibling;
        node = node->Parent;
        if (node == root)
            break;
    }
    return (InstanceIndex)INVALID_INSTANCE;
}

// Name is the part child (PartChild, whose name leads the record), CRC its CRC. A root
// instance (no ParentArchetype) gets the empty name.
// Retail: 0x06622530
NameKey* DACOM_API CEngineObject::GetInstanceName(NameKey* out, InstanceIndex inInstance)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (out == nullptr)
        return nullptr;
    if (!IsValidInstance(instance) || instance->ParentArchetype == nullptr)
    {
        out->Name = nullptr;
        out->CRC = DACOM_CRC::GetCRC32(nullptr);
        return out;
    }
    out->Name = (char*)(instance->PartChild);
    if (instance->PartChild != nullptr)
        out->CRC = instance->PartChild->CRC;
    else
        out->CRC = DACOM_CRC::GetCRC32(nullptr);
    return out;
}

// Relative, or null for a root.
// Retail: 0x06622580
EngineJointBlock* DACOM_API CEngineObject::GetInstanceRelative(InstanceIndex inInstance)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (!IsValidInstance(instance) || instance->Parent == nullptr)
        return nullptr;
    return &instance->Relative;
}

// Helpers local to this file.
namespace
{
    void CopyJointFloats(float* dest, const float* source, unsigned long count)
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
} // namespace

void EngineInstance::StoreJointState(unsigned long first, const float* values, unsigned long count)
{
    CopyJointFloats(JointState + first, values, count);
}

// The stored joint state. No solver.
// Retail: 0x066225b0
unsigned long DACOM_API CEngineObject::GetJointParams(InstanceIndex inInstance, unsigned long index, float* out)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (!IsValidInstance(instance) || instance->Parent == nullptr || out == nullptr)
        return 0;
    if (index != 0)
    {
        CopyJointFloats(out, instance->JointState, 7);
        return 1;
    }

    const unsigned long type = instance->Relative.Type;
    if (type == JOINT_TYPE_PRIS || type == JOINT_TYPE_REV)
    {
        CopyJointFloats(out, instance->JointState, 1);
        return 1;
    }
    if (type == JOINT_TYPE_CYL)
    {
        CopyJointFloats(out, instance->JointState, 2);
        return 1;
    }
    if (type == JOINT_TYPE_SPHERE)
    {
        CopyJointFloats(out, instance->JointState + 3, 4);
        return 1;
    }
    if (type == JOINT_TYPE_TRANS)
    {
        CopyJointFloats(out, instance->JointState, 3);
        return 1;
    }
    if (type == JOINT_TYPE_LOOSE)
    {
        CopyJointFloats(out, instance->JointState, 7);
        return 1;
    }
    return 1;
}

// Set the stored joint state. No solver.
// Retail: 0x066226e0
unsigned long DACOM_API CEngineObject::SetJointParams(InstanceIndex inInstance, unsigned long index,
                                                      const float* values)
{
    EngineInstance* instance = reinterpret_cast<EngineInstance*>(inInstance);
    if (!IsValidInstance(instance) || instance->Parent == nullptr || values == nullptr)
        return 0;
    if (index != 0)
    {
        // All 7 floats (the Loose case); only the Index == 0 path sets WorldDirty.
        instance->StoreJointState(0, values, 7);
        return 1;
    }

    instance->WorldDirty = 1;
    const unsigned long type = instance->Relative.Type;
    if (type == JOINT_TYPE_PRIS || type == JOINT_TYPE_REV)
    {
        const float input = values[0];
        const float minLimit = instance->Relative.Minimum;
        const float maxLimit = instance->Relative.Maximum;
        if (minLimit > input)
            instance->SetFirstJointState(minLimit);
        else if (maxLimit < input)
            instance->SetFirstJointState(maxLimit);
        else
            instance->SetFirstJointState(input);
        return 1;
    }
    if (type == JOINT_TYPE_CYL)
    {
        instance->StoreJointState(0, values, 2);
        return 1;
    }
    if (type == JOINT_TYPE_SPHERE)
    {
        instance->StoreJointState(3, values, 4);
        return 1;
    }
    if (type == JOINT_TYPE_TRANS)
    {
        instance->StoreJointState(0, values, 3);
        return 1;
    }
    if (type == JOINT_TYPE_LOOSE)
    {
        instance->StoreJointState(0, values, 7);
        return 1;
    }
    return 1;
}

// Called only from CreateInstance for compound archetypes.
// Retail: 0x06622860
EngineInstance* CEngineObject::CreateInstanceTree(ArchetypeHandle* handle,
                                                   IEngineInstance* callbacks)
{
    if (handle == INVALID_ARCHETYPE || handle == nullptr)
        return INVALID_INSTANCE;

    std::map<unsigned long, EngineInstance*> parts;

    // The caller's transform goes to every child until the first one is created
    // successfully; every later part then gets its own engine-owned transform.
    IEngineInstance* childTransform = callbacks;
    ArchetypeChild* child = handle->Children.data();
    while (child != handle->Children.data() + handle->Children.size())
    {
        // No filtering: CreateInstance itself answers INVALID_INSTANCE for an invalid or null
        // handle.
        EngineInstance* childInst =
            reinterpret_cast<EngineInstance*>(CreateInstance((ArchetypeIndex)child->Handle, childTransform));
        if (childInst != INVALID_INSTANCE)
        {
            childInst->ParentArchetype = handle;
            childInst->PartChild = child;
            // Overwrites an existing entry with the same CRC, as operator[] does.
            parts[child->CRC] = childInst;
            AddRefHandle((ArchetypeIndex)handle);
            childTransform = nullptr;
        }
        child += 1;
    }

    EngineInstance* root = nullptr;
    ConstraintRecord* constraint = handle->Constraints.data();
    while (constraint != handle->Constraints.data() + handle->Constraints.size())
    {
        // A record with a null child or parent part is skipped silently.
        if (constraint->ChildPart != nullptr && constraint->ParentPart != nullptr)
        {
            std::map<unsigned long, EngineInstance*>::iterator childIt =
                parts.find(constraint->ChildPart->CRC);
            if (childIt == parts.end())
            {
                NameKey archName;
                const char* archText = GetArchetypeName(&archName, (ArchetypeIndex)handle)->Name;
                if (archText == nullptr)
                    archText = "";
                char message[0x2000];
                _snprintf(message, sizeof(message),
                          "Unable to find child part '%s' in archetype '%s'",
                          constraint->ChildPart->Name, archText);
                FdumpAt(FDUMP_WARNING, g_FdumpFileEngine, 0x8D7, message);
            }
            else
            {
                EngineInstance* childInst = childIt->second;
                std::map<unsigned long, EngineInstance*>::iterator parentIt =
                    parts.find(constraint->ParentPart->CRC);
                if (parentIt == parts.end())
                {
                    NameKey archName;
                    const char* archText = GetArchetypeName(&archName, (ArchetypeIndex)handle)->Name;
                    if (archText == nullptr)
                        archText = "";
                    char message[0x2000];
                    _snprintf(message, sizeof(message),
                              "Unable to find parent part '%s' in archetype '%s'",
                              constraint->ParentPart->Name, archText);
                    FdumpAt(FDUMP_WARNING, g_FdumpFileEngine, 0x8E0, message);
                }
                else
                {
                    // The parent is kept as Root even when the connect fails.
                    root = parentIt->second;
                    if (root->ConnectChild(childInst, constraint->Payload) == 0)
                        FdumpAt(FDUMP_WARNING, g_FdumpFileEngine, 0x8EB,
                                "Unable to connect child to parent");
                }
            }
        }
        constraint += 1;
    }

    if (root != nullptr)
    {
        // Climb to the top of the last connected parent's tree.
        while (root->Parent != nullptr)
            root = root->Parent;
    }
    else
    {
        // No constraint connected anything: the part with the lowest CRC.
        if (parts.empty())
            return INVALID_INSTANCE;
        root = parts.begin()->second;
    }

    // Into the instance-root map and its cache.
    InsertRootInstance(root);
    return root;
}

// List insert before this node: a new node with a copy of the name and the object.
// Retail: 0x066235d0
void EngineChildNode::Insert(unsigned long* count, const char* childName, IDAComponent* childObject)
{
    EngineChildNode* node = new EngineChildNode;
    node->Next = this;
    node->Prev = Prev != nullptr ? Prev : node;
    Prev = node;
    node->Prev->Next = node;
    std::memcpy(node->Name, childName, sizeof(node->Name));
    node->Object = childObject;
    *count += 1;
}

// Helpers local to this file.
namespace
{
    // List erase of [First, Last).
    // Retail: 0x06623620
    void EraseChildNodes(EngineChildNode* first, EngineChildNode* last, unsigned long* count)
    {
        EngineChildNode* node = first;
        while (node != last)
        {
            EngineChildNode* next = node->Next;
            node->Prev->Next = node->Next;
            node->Next->Prev = node->Prev;
            DestroyChildNodeValue(node);
            delete node;
            *count -= 1;
            node = next;
        }
    }
} // namespace

// The map insert with the pair {Instance, Instance} and the cache update every caller does
// after it.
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

// The erase with the cache reset that every caller makes.
void CEngineObject::EraseRootInstance(EngineInstance* instance)
{
    const long key = EngineInstanceKey(instance);
    if (m_InstanceCacheValid != 0 && m_CachedInstance->first == key)
        m_InstanceCacheValid = 0;
    m_Instances.erase(key);
}

// Retail: 0x06625380
Genresult DACOM_API CEngineFactory::CreateInstance(ComponentDesc* desc, void** out)
{
    if (desc->Size != AGG_DESC_SIZE_ENGINE || std::strcmp(desc->InterfaceName, Name) != 0)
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
    object->SetRefCount(1);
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

// Retail: 0x06625460
unsigned long DACOM_API CEngineObject::AddRef()
{
    m_RefCount += 1;
    return m_RefCount;
}

// At zero the count is pinned to 1 before the dtor runs.
// Retail: 0x06625470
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

// Helpers local to this file.
namespace
{
    // The node value's destructor: zeroes Name[0] and Object.
    void DestroyChildNodeValue(EngineChildNode* node)
    {
        node->Name[0] = '\0';
        node->Object = nullptr;
    }

    // Joint type to UTF record size.
    unsigned long JointUTFRecordSize(unsigned long type)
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

    void CopyRelative3X3(Transform* dest, const EngineJointBlock* rel)
    {
        dest->rotation = rel->Orient;
    }

    void CopyRelativeTranslation(Transform* dest, const EngineJointBlock* rel)
    {
        dest->translation = rel->ChildPos;
    }

    void ApplyFixJoint(Transform* dest, const EngineJointBlock* rel)
    {
        CopyRelative3X3(dest, rel);
        CopyRelativeTranslation(dest, rel);
    }

    void AddVec3(Vector* dest, const float* a, const Vector* b)
    {
        dest->x = a[0] + b->x;
        dest->y = a[1] + b->y;
        dest->z = a[2] + b->z;
    }

    void ApplyTransJoint(Transform* dest, const EngineJointBlock* rel, const float* jointState)
    {
        CopyRelative3X3(dest, rel);
        AddVec3(&dest->translation, jointState, &rel->ChildPos);
    }



    // The half-angle factor of the joint helpers below. They use only the 3DMathEngine's matrix
    // and quaternion helpers; there is no IK.
    const float JOINT_HALF_ANGLE = 0.5f;

    // Quaternion order is W, X, Y, Z; the float roundings are kept.
    void AxisAngleToQuat(Quaternion* outQuat, const Vector* axis, float angle)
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

    void SubVec3(Vector* dest, const Vector* a, const Vector* b)
    {
        dest->x = a->x - b->x;
        dest->y = a->y - b->y;
        dest->z = a->z - b->z;
    }

    // The 3DMathEngine every joint helper re-checks before each call.
    CI3DMathEngine* g_JointMath = nullptr;

    CI3DMathEngine* JointMath()
    {
        if (g_JointMath == nullptr)
            g_JointMath = Create3DMathEngine();
        return g_JointMath;
    }

    // Rev / Sphere tail: T = parentPos - Dest 3x3 * childPos, float subtractions.
    void ApplyRestTranslation(Transform* dest, const EngineJointBlock* rel)
    {
        Vector rotated;
        JointMath()->TransformMatrix(rotated, dest->rotation, rel->ChildPos);
        SubVec3(&dest->translation, &rel->ParentPos, &rotated);
    }

    // Rev: the joint rotation multiplies on the LEFT of the rest 3x3.
    void ApplyRevJoint(Transform* dest, const EngineJointBlock* rel, const float* jointState)
    {
        Quaternion quat;
        Matrix rot;
        AxisAngleToQuat(&quat, &rel->Axis, jointState[0]);
        JointMath()->QuaternionToMatrix(rot, quat);
        Matrix product;
        JointMath()->MulMatrix(product, rot, rel->Orient);
        dest->rotation = product;
        ApplyRestTranslation(dest, rel);
    }

    // Preserve separate float rounding for Y/Z translation intermediates.
    void SlideTranslation(Vector* outT, const EngineJointBlock* rel, float slide, const Vector* v)
    {
        const double s = slide;
        const double ax = (double)(rel->Axis.x) * s;
        const float ty = (float)(s * (double)(rel->Axis.y));
        const float tz = (float)(s * (double)(rel->Axis.z));
        const float pz = (float)((double)tz + (double)(rel->ParentPos.z));
        outT->x = (float)((ax + (double)(rel->ParentPos.x)) - (double)(v->x));
        outT->y = (float)(((double)ty + (double)(rel->ParentPos.y)) -
                                     (double)(v->y));
        outT->z = (float)((double)pz - (double)(v->z));
    }

    // Pris.
    void ApplyPrisJoint(Transform* dest, const EngineJointBlock* rel, const float* jointState)
    {
        CopyRelative3X3(dest, rel);
        Vector rotated;
        JointMath()->TransformMatrix(rotated, dest->rotation, rel->ChildPos);
        SlideTranslation(&dest->translation, rel, jointState[0], &rotated);
    }

    // Cyl: rotation from State[1] multiplies on the RIGHT; slide from State[0].
    void ApplyCylJoint(Transform* dest, const EngineJointBlock* rel, const float* jointState)
    {
        Quaternion quat;
        Matrix rot;
        AxisAngleToQuat(&quat, &rel->Axis, jointState[1]);
        JointMath()->QuaternionToMatrix(rot, quat);
        Matrix product;
        JointMath()->MulMatrix(product, rel->Orient, rot);
        dest->rotation = product;
        Vector rotated;
        JointMath()->TransformMatrix(rotated, dest->rotation, rel->ChildPos);
        SlideTranslation(&dest->translation, rel, jointState[0], &rotated);
    }

    // Sphere: quaternion State[3..6].
    void ApplySphereJoint(Transform* dest, const EngineJointBlock* rel, const float* jointState)
    {
        Quaternion quat;
        std::memcpy(&quat, jointState + 3, sizeof(quat));
        Matrix rot;
        JointMath()->QuaternionToMatrix(rot, quat);
        Matrix product;
        JointMath()->MulMatrix(product, rot, rel->Orient);
        dest->rotation = product;
        ApplyRestTranslation(dest, rel);
    }

    // Loose: quaternion State[3..6], translation State[0..2] + childPos.
    void ApplyLooseJoint(Transform* dest, const EngineJointBlock* rel, const float* jointState)
    {
        Quaternion quat;
        std::memcpy(&quat, jointState + 3, sizeof(quat));
        Matrix rot;
        JointMath()->QuaternionToMatrix(rot, quat);
        Matrix product;
        JointMath()->MulMatrix(product, rot, rel->Orient);
        dest->rotation = product;
        AddVec3(&dest->translation, jointState, &rel->ChildPos);
    }
} // namespace

// Only caller: ComposeWorld.
// Retail: 0x06625560
unsigned long EngineInstance::ApplyJointToLocal(unsigned char force)
{
    if (WorldDirty == 0 && force == 0)
        return 0;
    WorldDirty = 0;
    const unsigned long type = Relative.Type;
    if (type == 0xFFFFFFFF)
        return 0;

    Transform* dest = &LocalTransform;
    const EngineJointBlock* rel = &Relative;
    const float* state = JointState;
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

// An element's first word is the next link. The memory is not cleared.
// Retail: 0x06625bd0
void* EngBaseFreeList::Alloc()
{
    void* element = FreeHead;
    if (element != nullptr)
    {
        FreeHead = *(void**)element;
        FreeCount -= 1;
        return element;
    }
    return std::malloc(ElementSize);
}

// A negative limit means unbounded.
// Retail: 0x06625c00
void EngBaseFreeList::Free(void* element)
{
    if (FreeLimit > FreeCount || FreeLimit < 0)
    {
        FreeCount += 1;
        *(void**)element = FreeHead;
        FreeHead = element;
        return;
    }
    std::free(element);
}

// Live elements are not tracked and are not touched.
// Retail: 0x06625c40
void EngBaseFreeList::Drain()
{
    void* element = FreeHead;
    while (element != nullptr)
    {
        void* next = *(void**)element;
        std::free(element);
        element = next;
    }
    FreeCount = 0;
    FreeHead = nullptr;
}

// Empty. The original leaves the result unset; here it is GR_GENERIC. NoOp43 and the
// hardpoint's UpdateInstance share the address.
// Retail: 0x06626ce0
Genresult DACOM_API CEngineObject::NoOp41(void* a, void* b)
{
    (void)a;
    (void)b;
    return GR_GENERIC;
}

// Retail: 0x06626ce0
Genresult DACOM_API CEngineObject::NoOp43(void* a, void* b)
{
    (void)a;
    (void)b;
    return GR_GENERIC;
}
