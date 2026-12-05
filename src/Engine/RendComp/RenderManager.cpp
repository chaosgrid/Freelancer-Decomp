// g_RenderManager, the renderer component (IEngineComponent and IRenderer2): loads the mesh
// plugins listed in [g_RenderManager], hands each new archetype to the first plugin that claims
// it, and forwards instance, geometry and LOD calls to the owning plugin.
//
// LOD sets (Switch2, MultiLevel, Level<N> nodes in the UTF file) are kept per archetype and
// per instance (FLODSet) and the level is picked from the camera distance.
//
// Retail: RendComp.dll, Src\RendComp\RenderMgr.cpp.

#include "RendCompInternal.h"
#include "LuaProfile/LuaProfile.h"
#include "Port/BitCast.h"
#include "Render/ICamera.h" // ICamera (RenderInstance reads the camera)

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>
#include <utility>

// The archetype map (retail VC6 std::map<int, FLODSet> at +8, head +0xC, helpers FUN_06c34170 /
// 06c34380 / 06c34ab0 / 06c2a270). Every retail lookup is lower_bound plus a key compare,
// i.e. find.
typedef std::map<int, FLODSet> ArchetypeMap;

// Helpers local to this file.
namespace
{
    int ArchetypeKey(ArchetypeIndex handle)
    {
        return (int)handle;
    }

    void* const g_NoArchetype = (void*)((intptr_t)-1);
} // namespace

class CRenderManager : public IEngineComponent, public IRenderer2
{
public:
    CRenderManager();
    ~CRenderManager();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    int DACOM_API Initialize() override;
    int DACOM_API CreateArchetype(ArchetypeIndex arg1, IFileSystem* arg2) override;
    int DACOM_API DuplicateArchetype(ArchetypeIndex arg1, ArchetypeIndex arg2) override;
    int DACOM_API DestroyArchetype(ArchetypeIndex arg1) override;
    int DACOM_API QueryArchetype(ArchetypeIndex arg1, const char* iid, void** out) override;
    int DACOM_API CreateInstance(InstanceIndex arg1, ArchetypeIndex arg2) override;
    int DACOM_API DestroyInstance(InstanceIndex arg1) override;
    int DACOM_API UpdateInstance(InstanceIndex arg1, void* arg2) override;
    int DACOM_API QueryInstance(InstanceIndex arg1, const char* iid, void** out) override;
    int DACOM_API Notify(void* arg1) override;

    int DACOM_API QueryGeometry(ArchetypeIndex a, float lod, void* c, void* d, void* e, int* f, void* g) override;
    int DACOM_API GetBounds(ArchetypeIndex id, float lod, float* out) override;
    int DACOM_API GetCentroid(ArchetypeIndex id, float lod, void* out) override;
    int DACOM_API NoOp(void* a, void* b, void* c, void* d, void* e, void* f, void* g) override;
    int DACOM_API RenderInstance(void* camera, InstanceIndex inst, float threshold, unsigned long flags, const Transform* xform,
                        void* extra) override;
    int DACOM_API GetInstanceLODCount(InstanceIndex inst, int* out) override;
    int DACOM_API GetInstanceCurrentLOD(InstanceIndex inst, int* out) override;
    int DACOM_API SetInstanceLOD(InstanceIndex inst, int index) override;
    int DACOM_API GetArchetypeLODCount(ArchetypeIndex id, int* out) override;
    int DACOM_API GetArchetypeCurrentLOD(ArchetypeIndex id, int* out) override;
    int DACOM_API SetArchetypeLOD(ArchetypeIndex id, int index) override;
    int DACOM_API GetArchetypeLODRange(ArchetypeIndex id, int index, float* outA, float* outB) override;
    int DACOM_API SetArchetypeLODRange(ArchetypeIndex id, int index, float a, float b) override;
    int DACOM_API GetInstanceLODRange(InstanceIndex inst, int index, float* outA, float* outB) override;
    int DACOM_API SetInstanceLODRange(InstanceIndex inst, int index, float a, float b) override;
    int DACOM_API QueryGeometryAtLOD(ArchetypeIndex a, void* b, void* c, void* d, void* e, int* f, void* g) override;
    int DACOM_API SetArchetypeRootLODSelection(ArchetypeIndex id, void* unused, unsigned long flags) override;
    int DACOM_API SetInstanceRootLODSelection(InstanceIndex id, void* a, void* b) override;
    int DACOM_API GetArchetypeRootLODSelection(ArchetypeIndex key, void* unused, unsigned long* out) override;
    int DACOM_API GetInstanceRootLODSelection(InstanceIndex id, void* a, unsigned long* b) override;

    // Non-delegating inner IDAComponent (retail this+0x34, vtable PTR_LAB_06c368b0:
    // LAB_06c34cb0 / LAB_06c306b0 / LAB_06c34d70). The engine keeps this one in its component
    // list; the outer interfaces above forward QI/AddRef/Release to Outer.
    struct CInner : public IDAComponent
    {
    private:
        unsigned long m_RefCount; // +0x38
        CRenderManager* m_Owner;  // +0x3C

    public:
        void Init(CRenderManager* owner)
        {
            m_RefCount = 1;
            m_Owner = owner;
        }

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override;
        unsigned long DACOM_API Release() override;
    };

    // The aggregate wiring: with an outer, the outer receives the inner unknown; without one
    // the inner unknown is the outer.
    void AttachOuter(IDAComponent* outer, IDAComponent** innerOut)
    {
        m_Outer = outer;
        if (m_Outer != nullptr)
            *innerOut = static_cast<IDAComponent*>(&m_Inner);
        else
            m_Outer = &m_Inner;
    }

private:
    ArchetypeMap m_Archetypes; // +0x08
    IDAComponent* m_Parent;     // +0x28, FUN_06c32350 from AGGDESC+0x14
    IDAComponent* m_Outer;      // +0x30, AGGDESC+8, or &Inner when not aggregated
    CInner m_Inner;             // +0x34
    unsigned char m_PluginsLoaded;
    PluginNode m_PluginSentinel;
    unsigned long m_PluginCount;

public:
    FLODSet* FindSet(int id);
    int MultiLevel(int id, IFileSystem* file);
    int WalkPlugins(int id, IFileSystem* file);
    int LoadPlugins();
    int UnloadPlugins();
    int SetParentFromDesc(AggDesc18* desc);
};

// FUN_06c31f30: drop both arrays, then m_CurrentLOD = 0 and LodCount = Count; a non-zero Count
// gets Count entries seeded {-1, 0} (FUN_06c31e40) and Count + 1 switch floats. Retail leaves
// the switch floats uninitialised (operator new); the port's vector zero-fills them.
void FLODSet::Resize(int count)
{
    m_Entries.clear();
    m_Switch.clear();
    m_CurrentLOD = 0;
    m_LODCount = count;
    if (count == 0)
        return;
    FLODEntry empty;
    empty.handle = g_NoArchetype;
    empty.plugin = nullptr;
    m_Entries.assign((size_t)count, empty);
    m_Switch.assign((size_t)count + 1, 0.0f);
}

// FUN_06c31eb0: resize to the source's count, copy every entry and switch value (the last
// switch value too, only when the count is positive), then the flag byte.
void FLODSet::Assign(const FLODSet& src)
{
    Resize(src.m_LODCount);
    if (m_LODCount > 0)
    {
        int index = 0;
        for (; index < m_LODCount; ++index)
        {
            m_Entries[index].handle = src.m_Entries[index].handle;
            m_Entries[index].plugin = src.m_Entries[index].plugin;
            m_Switch[index] = src.m_Switch[index];
        }
        m_Switch[index] = src.m_Switch[index];
    }
    m_Flag = src.m_Flag;
}

// FUN_06c32040: Distance < 0 (ordered) -> none. Otherwise the first LOD whose upper switch value
// Switch[i + 1] is >= Distance (an unordered compare never matches); none -> null.
FLODEntry* FLODSet::Pick(float distance)
{
    if (distance < 0.0f)
        return nullptr;
    for (int index = 0; index < m_LODCount; ++index)
    {
        if (m_Switch[index + 1] >= distance)
            return &m_Entries[index];
    }
    return nullptr;
}

// FUN_06c32090 (+ the inner seed FUN_06c34b90 writes). DAT_06c37d4c
// (g_Engine) is zeroed here; it is a borrowed pointer, see Initialize.
CRenderManager::CRenderManager()
    : m_Parent(nullptr)
    , m_Outer(nullptr)
    , m_PluginsLoaded(0)
    , m_PluginCount(0)
{
    m_Inner.Init(this);
    m_PluginSentinel.next = &m_PluginSentinel;
    m_PluginSentinel.prev = &m_PluginSentinel;
    m_PluginSentinel.plugin = nullptr;
    g_Engine = nullptr;
}

CRenderManager::~CRenderManager()
{
    for (ArchetypeMap::const_iterator it = m_Archetypes.begin(); it != m_Archetypes.end(); ++it)
    {
        char line[256];
        _snprintf(line, sizeof(line), "RenderMgr: dtor: Archetype %d has dangling render data\n",
                  it->first);
        line[sizeof(line) - 1] = '\0';
        FdumpAt(FDUMP_NOTICE, g_FileRenderMgr, 0xBF, line);
    }
    ReleaseIf(m_Parent);
    m_Parent = nullptr;
    ReleaseIf(g_MaterialLibrary);
    g_MaterialLibrary = nullptr;
    ReleaseIf(g_IndexBuffer);
    g_IndexBuffer = nullptr;
    ReleaseIf(g_VertexBuffer);
    g_VertexBuffer = nullptr;
    ReleaseIf(g_Draw);
    g_Draw = nullptr;
    ReleaseIf(g_Pipeline);
    g_Pipeline = nullptr;
    ReleaseIf(g_VBManager);
    g_VBManager = nullptr;
    g_Engine = nullptr;
    UnloadPlugins();
}

// Outer IEngineComponent / IRenderer2 IUnknown: FUN_06c34db0 / 06c34dc0 / 06c34dd0 and the
// IRenderer2 thunks LAB_06c34e30 / 40 / 50 forward to the controlling outer at +0x30.
Genresult DACOM_API CRenderManager::QueryInterface(const char* iid, void** out)
{
    return m_Outer->QueryInterface(iid, out);
}

unsigned long DACOM_API CRenderManager::AddRef()
{
    return m_Outer->AddRef();
}

unsigned long DACOM_API CRenderManager::Release()
{
    return m_Outer->Release();
}

// The renderer and engine facets share the controlling outer.
struct RenderManagerIIDEntry
{
    const char* iid;
    int renderer; // 1 = the +4 base (IRenderer2), 0 = the +0 base (IEngineComponent)
};

// Constants local to this file.
namespace
{
    const RenderManagerIIDEntry g_RenderManagerIIDMap[] = {
        {Iids::g_Renderer2, 1},
        {Iids::g_Renderer, 1},
        {Iids::g_EngineComponent, 0},
        {Iids::g_AggregateComponent, 0},
        {nullptr, 0},
    };
} // namespace

Genresult DACOM_API CRenderManager::CInner::QueryInterface(const char* iid, void** out)
{
    for (int index = 0; g_RenderManagerIIDMap[index].iid != nullptr; ++index)
    {
        if (std::strcmp(g_RenderManagerIIDMap[index].iid, iid) != 0)
            continue;
        IDAComponent* found = nullptr;
        if (g_RenderManagerIIDMap[index].renderer != 0)
            found = static_cast<IRenderer2*>(m_Owner);
        else
            found = static_cast<IEngineComponent*>(m_Owner);
        found->AddRef();
        *out = found;
        return GR_OK;
    }
    *out = nullptr;
    return GR_INTERFACE_UNSUPPORTED;
}

// LAB_06c306b0 (shared with the factory vtable 06c367e8).
unsigned long DACOM_API CRenderManager::CInner::AddRef()
{
    m_RefCount += 1;
    return m_RefCount;
}

// LAB_06c34d70: decrement if non-zero; on zero pin the count at 1 for the teardown, destroy
// the owner (FUN_06c32130 + free) and return 0.
unsigned long DACOM_API CRenderManager::CInner::Release()
{
    if (m_RefCount > 0)
        m_RefCount -= 1;
    if (m_RefCount != 0)
        return m_RefCount;
    m_RefCount = 1;
    if (m_Owner != nullptr)
        delete m_Owner;
    return 0;
}

// FUN_06c33bf0: Release every plugin (no null test), then unlink and free every node,
// counting down. Callers: the dtor and a reload in FUN_06c33a10.
int CRenderManager::UnloadPlugins()
{
    PluginNode* walk = m_PluginSentinel.next;
    while (walk != &m_PluginSentinel)
    {
        walk->plugin->Release();
        walk = walk->next;
    }
    walk = m_PluginSentinel.next;
    while (walk != &m_PluginSentinel)
    {
        PluginNode* node = walk;
        walk = walk->next;
        node->prev->next = node->next;
        node->next->prev = node->prev;
        delete node;
        m_PluginCount -= 1;
    }
    m_PluginsLoaded = 0;
    return 0;
}

int CRenderManager::LoadPlugins()
{
    if (m_PluginsLoaded != 0)
        UnloadPlugins();
    IProfileParser* parser = nullptr;
    if (DACOM_Acquire()->QueryInterface(Iids::g_ProfileParser, (void**)(&parser)) < 0)
    {
        // The retail message ends in "\n" (unlike the section-not-found one below).
        FdumpAt(FDUMP_WARNING, g_FileRenderMgr, 0x563,
                "RenderMgr: load_engine_components: unable to acquire IID_IProfileParser\n");
        ReleaseIf(parser);
        return -1;
    }

    void* section = parser->OpenSection(g_NameRenderManager, 3);
    if (section == nullptr)
    {
        FdumpAt(FDUMP_WARNING, g_FileRenderMgr, 0x568,
                "RenderMgr: load_engine_components: [RenderManager] section not found!");
        ReleaseIf(parser);
        return -1;
    }

    char line[0x400];
    int lineIndex = 0;
    while (parser->ReadLine(section, lineIndex, line, sizeof(line)) != 0)
    {
        if (line[0] != ';')
        {
            char* cut = line;
            while (*cut != '\0' && *cut != '\t' && *cut != ' ' && *cut != ';')
                cut += 1;
            *cut = '\0';

            RenderPluginDesc desc;
            desc.size = 0x10;
            desc.name = line;
            desc.parent = m_Parent;
            desc.engine = g_Engine;
            void* child = nullptr;
            if (DACOM_Acquire()->CreateInstance(reinterpret_cast<Aggdesc*>(&desc), &child) >= 0)
            {
                // push_back, the value copied as is (FUN_06c27640).
                PluginNode* node = new PluginNode();
                node->plugin = static_cast<IRenderComponent*>(child);
                node->next = &m_PluginSentinel;
                node->prev = m_PluginSentinel.prev;
                m_PluginSentinel.prev->next = node;
                m_PluginSentinel.prev = node;
                m_PluginCount += 1;
            }
        }
        lineIndex += 1;
    }
    parser->CloseSection(section);
    m_PluginsLoaded = 1;
    ReleaseIf(parser);
    return 0;
}

int DACOM_API CRenderManager::Initialize()
{
    if (m_Parent == nullptr)
        return -1;
    if (m_Parent->QueryInterface(Iids::g_RenderPipeline8B, (void**)(&g_Pipeline)) < 0)
        FdumpAt(FDUMP_WARNING, g_FileRenderMgr, 0xEA, "RenderMgr: Failed to get IID_IRenderPipeline");
    if (g_Pipeline != nullptr)
    {
        if (m_Parent->QueryInterface(Iids::g_VertexBufferManager, (void**)(&g_VBManager)) < 0)
            return -1;
        if (g_Pipeline->QueryInterface(Iids::g_RPVertexBuffer, (void**)(&g_VertexBuffer)) < 0)
            return -1;
        if (g_Pipeline->QueryInterface(Iids::g_RPIndexBuffer, (void**)(&g_IndexBuffer)) < 0)
            return -1;
        if (g_Pipeline->QueryInterface(Iids::g_RPDraw, (void**)(&g_Draw)) < 0)
            return -1;
    }
    if (m_Parent->QueryInterface(Iids::g_MaterialLibrary, (void**)(&g_MaterialLibrary)) < 0)
        FdumpAt(FDUMP_WARNING, g_FileRenderMgr, 0xFE, "RenderMgr: Failed to get IID_IMaterialLibrary");
    if (QueryInterface(Iids::g_Engine, (void**)(&g_Engine)) < 0)
    {
        FdumpAt(FDUMP_WARNING, g_FileRenderMgr, 0x103, "RenderMgr: Initialize: unable to acquire IID_IEngine\n");
        return -1;
    }
    g_Engine->Release();
    return (LoadPlugins() >= 0) ? 0 : -1;
}

FLODSet* CRenderManager::FindSet(int id)
{
    ArchetypeMap::iterator found = m_Archetypes.find(id);
    if (found == m_Archetypes.end())
        return nullptr;
    return &found->second;
}

// FUN_06c33c50 (thiscall: Id, File).
int CRenderManager::MultiLevel(int id, IFileSystem* fileArg)
{
    IFileSystem* file = fileArg;
    FileSystemDesc desc;
    desc.Init("MultiLevel", "FileSystem");
    IFileSystem* child = nullptr;
    ArchetypeMap::iterator found = m_Archetypes.find(id);
    if (found == m_Archetypes.end() ||
        file->CreateInstance(reinterpret_cast<Aggdesc*>(&desc), (void**)(&child)) < 0)
    {
        if (child != nullptr)
            child->Release();
        return -1;
    }
    FLODSet& set = found->second;

    FileSystemDesc switchDesc;
    switchDesc.Init("Switch2", "FileSystem");
    unsigned long switchCount = 0;
    float* switchData = nullptr;
    const int switchHandle = child->OpenByDesc(&switchDesc);
    if (switchHandle != -1)
    {
        const unsigned long bytes = child->GetSize((unsigned long)switchHandle, 0);
        switchCount = bytes >> 2;
        // Retail allocates Bytes / 4 * 4 and reads Bytes.
        switchData = (float*)new unsigned char[switchCount * sizeof(float)];
        unsigned long readOut = 0;
        if (child->Read((unsigned long)switchHandle, switchData, bytes, &readOut, 0) == 0)
        {
            delete[] (const unsigned char*)switchData;
            switchCount = 0;
        }
        child->CloseFile((unsigned long)switchHandle);
    }
    if (switchCount > 0)
    {
        set.Resize((int)(switchCount - 1));
        std::memcpy(set.m_Switch.data(), switchData, switchCount * sizeof(float));
        delete[] (const unsigned char*)switchData;
    }
    else
    {
        set.Resize(1);
    }

    char levelName[16] = "Level";
    IFileSystem* level = nullptr;
    const int levelCount = set.m_LODCount;
    int index = 0;
    bool failed = false;
    for (; index < levelCount; ++index)
    {
        _itoa(index, levelName + 5, 10);
        FileSystemDesc levelDesc;
        levelDesc.Init(levelName, "FileSystem");
        bool claimedFlag = false;
        if (level != nullptr)
        {
            level->Release();
            level = nullptr;
        }
        if (child->CreateInstance(reinterpret_cast<Aggdesc*>(&levelDesc), (void**)(&level)) < 0 ||
            m_PluginSentinel.next == &m_PluginSentinel)
        {
            failed = true;
            break;
        }
        // Retail (06C33F00..06C33F30) asks every plugin and keeps the last claim, the earlier
        // handles leak; the port keeps the last claim too and destroys the handle a later claim
        // replaces. WalkPlugins stops at the first.
        for (PluginNode* walk = m_PluginSentinel.next; walk != &m_PluginSentinel; walk = walk->next)
        {
            const int claimed = walk->plugin->Claim(level);
            if (claimed == -1)
                continue;

            if (claimedFlag)
                set.m_Entries[index].plugin->DestroyHandle(set.m_Entries[index].handle);
            set.m_Entries[index].handle = (void*)((intptr_t)claimed);
            set.m_Entries[index].plugin = walk->plugin;
            claimedFlag = true;
        }
        if (!claimedFlag)
        {
            failed = true;
            break;
        }
    }

    if (failed)
    {
        for (int undo = index - 1; undo >= 0; --undo)
            set.m_Entries[undo].plugin->DestroyHandle(set.m_Entries[undo].handle);
        set.Resize(0);
        if (level != nullptr)
            level->Release();
        child->Release();
        return -1;
    }
    if (level != nullptr)
        level->Release();
    child->Release();
    return 0;
}

// FUN_06c33fe0 (thiscall: Id, File). The first plugin in list order whose Claim is not -1
// becomes the only LOD, switch {0, 1e6} (0x49742400).
int CRenderManager::WalkPlugins(int id, IFileSystem* file)
{
    ArchetypeMap::iterator found = m_Archetypes.find(id);
    if (found == m_Archetypes.end())
        return -1;
    for (PluginNode* walk = m_PluginSentinel.next; walk != &m_PluginSentinel; walk = walk->next)
    {
        const int claimed = walk->plugin->Claim(file);
        if (claimed == -1)
            continue;
        FLODSet& set = found->second;
        set.Resize(1);
        set.m_Switch[0] = 0.0f;
        set.m_Switch[1] = DEFAULT_LOD_DISTANCE;
        set.m_Entries[0].handle = (void*)((intptr_t)claimed);
        set.m_Entries[0].plugin = walk->plugin;
        return 0;
    }
    return -1;
}

// LAB_06c32520 (IEngineComponent slot 4: Id, File). MultiLevel, then the single-LOD plugin
// walk; when both fail the entry is erased again.
int DACOM_API CRenderManager::CreateArchetype(ArchetypeIndex arg1, IFileSystem* arg2)
{
    const int id = ArchetypeKey(arg1);
    std::pair<ArchetypeMap::iterator, bool> inserted =
        m_Archetypes.insert(ArchetypeMap::value_type(id, FLODSet()));
    if (!inserted.second)
        return 0;
    if (MultiLevel(id, arg2) >= 0)
        return 1;
    if (WalkPlugins(id, arg2) >= 0)
        return 1;
    m_Archetypes.erase(id);
    return 0;
}

int DACOM_API CRenderManager::DuplicateArchetype(ArchetypeIndex arg1, ArchetypeIndex arg2)
{
    ArchetypeMap::iterator source = m_Archetypes.find(ArchetypeKey(arg2));
    if (source == m_Archetypes.end())
        return 0;
    std::pair<ArchetypeMap::iterator, bool> inserted =
        m_Archetypes.insert(ArchetypeMap::value_type(ArchetypeKey(arg1), FLODSet()));
    if (!inserted.second)
        return 0;
    FLODSet& dest = inserted.first->second;
    dest.Assign(source->second);
    const int count = source->second.m_LODCount;
    for (int index = 0; index < count; ++index)
    {
        FLODEntry& entry = dest.m_Entries[index];
        entry.handle = (void*)((intptr_t)(
            entry.plugin->CloneHandle(source->second.m_Entries[index].handle)));
    }
    return 0;
}

// LAB_06c327a0 (IEngineComponent slot 6). Retail returns EAX as left by the erase helper; the
// port returns 0.
int DACOM_API CRenderManager::DestroyArchetype(ArchetypeIndex arg1)
{
    ArchetypeMap::iterator found = m_Archetypes.find(ArchetypeKey(arg1));
    if (found == m_Archetypes.end())
        return 0;
    FLODSet& set = found->second;
    const int count = set.m_LODCount;
    for (int index = 0; index < count; ++index)
        set.m_Entries[index].plugin->DestroyHandle(set.m_Entries[index].handle);
    m_Archetypes.erase(found);
    return 0;
}

int DACOM_API CRenderManager::QueryArchetype(ArchetypeIndex arg1, const char* iid, void** out)
{
    FLODSet* set = FindSet(ArchetypeKey(arg1));
    if (set == nullptr)
        return -1;
    if (set->m_CurrentLOD == set->m_LODCount)
    {
        *out = nullptr;
        return (int)0xFFFFFFF8;
    }
    FLODEntry& entry = set->m_Entries[set->m_CurrentLOD];
    return entry.plugin->QueryHandle(entry.handle, iid, out);
}

int DACOM_API CRenderManager::CreateInstance(InstanceIndex arg1, ArchetypeIndex arg2)
{
    FLODSet* set = FindSet(ArchetypeKey(arg2));
    if (set == nullptr)
        return 0;
    const int count = set->m_LODCount;
    for (int index = 0; index < count; ++index)
    {
        if (set->m_Entries[index].plugin->CreateMeshInstance(arg1, set->m_Entries[index].handle) != 0)
            continue;
        for (int undo = index - 1; undo >= 0; --undo)
            set->m_Entries[undo].plugin->DestroyMeshInstance(arg1, set->m_Entries[undo].handle);
        return 0;
    }
    return 1;
}

int DACOM_API CRenderManager::DestroyInstance(InstanceIndex arg1)
{
    ArchetypeIndex arch = g_Engine->GetInstanceArchetype(arg1);
    if (arch == INVALID_ARCHETYPE_INDEX)
        return -1;
    g_Engine->ReleaseHandle(arch);
    FLODSet* set = FindSet(ArchetypeKey(arch));
    if (set == nullptr)
        return 0;
    const int count = set->m_LODCount;
    for (int index = 0; index < count; ++index)
        set->m_Entries[index].plugin->DestroyMeshInstance(arg1, set->m_Entries[index].handle);
    return 0;
}

// LAB_06c32a40 (IEngineComponent slot 10).
int DACOM_API CRenderManager::UpdateInstance(InstanceIndex arg1, void* arg2)
{
    for (PluginNode* walk = m_PluginSentinel.next; walk != &m_PluginSentinel; walk = walk->next)
        walk->plugin->UpdateMeshInstance(arg1, arg2);
    return 0;
}

int DACOM_API CRenderManager::QueryInstance(InstanceIndex arg1, const char* iid, void** out)
{
    ArchetypeIndex arch = g_Engine->GetInstanceArchetype(arg1);
    if (arch == INVALID_ARCHETYPE_INDEX)
        return -1;
    g_Engine->ReleaseHandle(arch);
    FLODSet* set = FindSet(ArchetypeKey(arch));
    if (set == nullptr)
        return -1;
    if (set->m_CurrentLOD == set->m_LODCount)
    {
        *out = nullptr;
        return (int)0xFFFFFFF8;
    }
    FLODEntry& entry = set->m_Entries[set->m_CurrentLOD];
    return entry.plugin->QueryMeshInstance(arg1, entry.handle, iid, out);
}

// LAB_06c324f0 (IEngineComponent slot 12).
int DACOM_API CRenderManager::Notify(void* arg1)
{
    for (PluginNode* walk = m_PluginSentinel.next; walk != &m_PluginSentinel; walk = walk->next)
        walk->plugin->UpdateMeshInstances(arg1);
    return 0;
}

int DACOM_API CRenderManager::QueryGeometry(ArchetypeIndex a, float lod, void* c, void* d, void* e, int* f, void* g)
{
    FLODSet* set = FindSet(ArchetypeKey(a));
    if (set == nullptr)
        return 0;
    FLODEntry* entry = set->Pick(lod);
    if (entry == nullptr)
        return 0;
    return entry->plugin->QueryGeometry(entry->handle, BitCast<int>(lod), c, d, e, f, g) & 0xFF;
}

// LAB_06c33350 (IRenderer slot 4). The plugin's answer is cut to its low byte.
int DACOM_API CRenderManager::GetBounds(ArchetypeIndex id, float lod, float* out)
{
    FLODSet* set = FindSet(ArchetypeKey(id));
    if (set == nullptr)
        return 0;
    FLODEntry* entry = set->Pick(lod);
    if (entry == nullptr)
        return 0;
    return entry->plugin->GetBounds(entry->handle, lod, out) & 0xFF;
}

// LAB_06c333d0 (IRenderer slot 5). As slot 4.
int DACOM_API CRenderManager::GetCentroid(ArchetypeIndex id, float lod, void* out)
{
    FLODSet* set = FindSet(ArchetypeKey(id));
    if (set == nullptr)
        return 0;
    FLODEntry* entry = set->Pick(lod);
    if (entry == nullptr)
        return 0;
    return entry->plugin->GetCentroid(entry->handle, lod, out) & 0xFF;
}

// LAB_06c33450.
int DACOM_API CRenderManager::NoOp(void* /*A*/, void* /*B*/, void* /*C*/, void* /*D*/, void* /*E*/, void* /*F*/,
                                    void* /*G*/)
{
    return 0;
}

int DACOM_API CRenderManager::RenderInstance(void* cameraArg, InstanceIndex inst, float threshold, unsigned long flags,
                                    const Transform* mat, void* extra)
{
    if (threshold < 0.0f)
        return 1;

    ICamera* camera = static_cast<ICamera*>(cameraArg);
    const Transform* world = static_cast<const Transform*>(g_Engine->GetInstanceTransform(inst));

    float scale = 1.0f;
    if (mat != nullptr)
    {
        const Transform* m = mat;
        const float len2 = (float)(std::sqrt((double)m->rotation.e[2][2] * m->rotation.e[2][2] +
                                                        (double)m->rotation.e[1][2] * m->rotation.e[1][2] +
                                                        (double)m->rotation.e[0][2] * m->rotation.e[0][2]));
        const float len1 = (float)(std::sqrt((double)m->rotation.e[2][1] * m->rotation.e[2][1] +
                                                        (double)m->rotation.e[1][1] * m->rotation.e[1][1] +
                                                        (double)m->rotation.e[0][1] * m->rotation.e[0][1]));
        const double len0Wide = std::sqrt((double)m->rotation.e[2][0] * m->rotation.e[2][0] +
                                          (double)m->rotation.e[1][0] * m->rotation.e[1][0] +
                                          (double)m->rotation.e[0][0] * m->rotation.e[0][0]);
        const float len0 = (float)len0Wide;
        const float larger = (len0Wide < (double)len1) ? len1 : len0;
        scale = (larger < len2) ? len2 : larger;
    }

    Transform composed;
    const Transform* drawMatrix = mat;
    if (mat != nullptr && (flags & DRAW_MATRIX_READY) == 0)
    {
        const Transform* source = mat;
        Transform rotated;
        if ((flags & DRAW_ROTATE_OFFSET) != 0)
        {
            Vector offset;
            MathEngineCached(g_MathRenderMgr)->Rotate(offset, *mat, mat->translation);
            rotated.rotation = mat->rotation;
            rotated.translation = offset;
            source = &rotated;
            flags &= ~DRAW_ROTATE_OFFSET;
        }
        composed = *source;
        if ((flags & DRAW_CONJUGATE) != 0)
        {
            Vector offset;
            TransformPoint3(&offset, world, &world->translation);
            Transform inverse;
            VectorNegate3(&offset, &inverse.translation);
            TransposeXform3X3(world, &inverse.rotation);
            Transform worldTimesMatrix;
            MathEngineCached(g_MathRenderMgr)->MulTransform(worldTimesMatrix, *world, composed);
            const Transform left = worldTimesMatrix;
            Transform conjugated;
            MathEngineCached(g_MathRenderMgr)->MulTransform(conjugated, left, inverse);
            composed = conjugated;
            flags &= ~DRAW_CONJUGATE;
        }
        flags |= DRAW_MATRIX_READY;
        drawMatrix = &composed;
    }

    float radius = 0.0f;
    Vector center;
    g_Engine->GetInstanceExtent(inst, 1, &radius, &center);
    if (radius < 0.001)
        radius = 1.0f;
    Vector worldCenter;
    MathEngineCached(g_MathRenderMgr)->TransformXform(worldCenter, *world, center);
    const Transform* view = (camera->GetViewTransform());
    Vector viewCenter;
    MathEngineCached(g_MathRenderMgr)->TransformXform(viewCenter, *view, worldCenter);
    const float depth = (viewCenter.z < 0.0f) ? -viewCenter.z : viewCenter.z;

    int rank = SPHERE_INSIDE;
    bool draw = true;
    if ((flags & DRAW_NO_CULL) == 0)
    {
        rank = camera->ClassifySphere(&viewCenter, radius * scale);
        draw = rank >= SPHERE_STRADDLING;
    }

    if (draw)
    {
        ArchetypeIndex arch = g_Engine->GetInstanceArchetype(inst);
        if (arch != INVALID_ARCHETYPE_INDEX)
        {
            g_Engine->ReleaseHandle(arch);
            FLODSet* set = FindSet(ArchetypeKey(arch));
            if (set != nullptr)
            {
                unsigned long submitFlags = flags;
                FLODEntry* entry = nullptr;
                if ((flags & DRAW_KEEP_CURRENT) != 0)
                {
                    if (set->m_CurrentLOD < set->m_LODCount)
                        entry = set->m_Entries.data() + set->m_CurrentLOD;
                }
                else if ((flags & DRAW_PICK_SWITCH) == 0)
                {
                    entry = set->m_Entries.data();
                }
                else
                {
                    if (set->m_Flag != 0)
                        g_Engine->GetInstanceRoot(inst);
                    camera->GetHalfFovXDeg();
                    const int* viewport = camera->GetViewport();
                    const float halfWidth = (float)((viewport[2] - viewport[0] + 1) / 2);
                    const float xScale = (float)(camera->GetXScaleOverNear()); // rounded to float
                    const double zNear = camera->GetZNear();
                    const float distance = (float)(
                        (double)halfWidth / (zNear * xScale) / scale * depth * threshold);
                    submitFlags &= ~DRAW_PICK_SWITCH;
                    entry = set->Pick(distance);
                }

                if (entry != nullptr)
                {
                    set->m_CurrentLOD = (int)(entry - set->m_Entries.data());
                    entry->plugin->BindMeshInstance(inst, entry->handle);
                    entry->plugin->RenderInstance(camera, entry->handle, inst, submitFlags,
                                          drawMatrix, extra);
                }
                else
                {
                    set->m_CurrentLOD = set->m_LODCount;
                    rank = SPHERE_OUTSIDE;
                }
            }
        }
    }

    if ((flags & DRAW_NO_CHILDREN) != 0)
        return rank;

    InstanceIndex child = g_Engine->GetRelatedInstance(inst, 1, INVALID_INSTANCE_INDEX);
    while (child != INVALID_INSTANCE_INDEX)
    {
        const int childRank = RenderInstance(camera, child, threshold, flags,
                                    drawMatrix, extra);
        if (rank != childRank)
        {
            const int larger = (rank < childRank) ? childRank : rank;
            rank = (larger > SPHERE_STRADDLING) ? SPHERE_STRADDLING : larger;
        }
        child = g_Engine->GetRelatedInstance(inst, 1, child);
    }
    return rank;
}

// LAB_06c33460 (IRenderer slot 8).
int DACOM_API CRenderManager::GetInstanceLODCount(InstanceIndex inst, int* out)
{
    ArchetypeIndex arch = g_Engine->GetInstanceArchetype(inst);
    if (arch == INVALID_ARCHETYPE_INDEX)
        return -1;
    g_Engine->ReleaseHandle(arch);
    return GetArchetypeLODCount(arch, out);
}

// LAB_06c334b0 (IRenderer slot 9).
int DACOM_API CRenderManager::GetInstanceCurrentLOD(InstanceIndex inst, int* out)
{
    ArchetypeIndex arch = g_Engine->GetInstanceArchetype(inst);
    if (arch == INVALID_ARCHETYPE_INDEX)
        return -1;
    g_Engine->ReleaseHandle(arch);
    return GetArchetypeCurrentLOD(arch, out);
}

int DACOM_API CRenderManager::SetInstanceLOD(InstanceIndex inst, int index)
{
    ArchetypeIndex arch = g_Engine->GetInstanceArchetype(inst);
    if (arch == INVALID_ARCHETYPE_INDEX)
        return -1;
    g_Engine->ReleaseHandle(arch);
    FLODSet* set = FindSet(ArchetypeKey(arch));
    if (set == nullptr)
        return -1;
    int result = -1;
    if (index < set->m_LODCount)
    {
        result = set->m_Entries[index].plugin->BindMeshInstance(inst, set->m_Entries[index].handle);
        if (result == 0)
            set->m_CurrentLOD = index;
    }
    else if (index == set->m_LODCount)
    {
        set->m_CurrentLOD = index;
    }
    return result;
}

// LAB_06c335b0 (IRenderer slot 11).
int DACOM_API CRenderManager::GetArchetypeLODCount(ArchetypeIndex id, int* out)
{
    FLODSet* set = FindSet(ArchetypeKey(id));
    if (set == nullptr)
        return -1;
    *out = set->m_LODCount;
    return 0;
}

// LAB_06c33610 (IRenderer slot 12).
int DACOM_API CRenderManager::GetArchetypeCurrentLOD(ArchetypeIndex id, int* out)
{
    FLODSet* set = FindSet(ArchetypeKey(id));
    if (set == nullptr)
        return -1;
    *out = set->m_CurrentLOD;
    return 0;
}

// LAB_06c33670 (IRenderer slot 13). The Index test is signed.
int DACOM_API CRenderManager::SetArchetypeLOD(ArchetypeIndex id, int index)
{
    FLODSet* set = FindSet(ArchetypeKey(id));
    if (set == nullptr || index > set->m_LODCount)
        return -1;
    set->m_CurrentLOD = index;
    return 0;
}

// LAB_06c33780 (IRenderer slot 14).
int DACOM_API CRenderManager::GetArchetypeLODRange(ArchetypeIndex id, int index, float* outA, float* outB)
{
    FLODSet* set = FindSet(ArchetypeKey(id));
    if (set == nullptr || index >= set->m_LODCount)
        return -1;
    *outA = set->m_Switch[index];
    *outB = set->m_Switch[index + 1];
    return 0;
}

// LAB_06c33800 (IRenderer slot 15). A > B or unordered -> -1.
int DACOM_API CRenderManager::SetArchetypeLODRange(ArchetypeIndex id, int index, float a, float b)
{
    if (!(a <= b))
        return -1;
    FLODSet* set = FindSet(ArchetypeKey(id));
    if (set == nullptr || index >= set->m_LODCount)
        return -1;
    set->m_Switch[index] = a;
    set->m_Switch[index + 1] = b;
    return 0;
}

// LAB_06c336e0 (IRenderer slot 16).
int DACOM_API CRenderManager::GetInstanceLODRange(InstanceIndex inst, int index, float* outA, float* outB)
{
    ArchetypeIndex arch = g_Engine->GetInstanceArchetype(inst);
    if (arch == INVALID_ARCHETYPE_INDEX)
        return -1;
    g_Engine->ReleaseHandle(arch);
    return GetArchetypeLODRange(arch, index, outA, outB);
}

// LAB_06c33730 (IRenderer slot 17).
int DACOM_API CRenderManager::SetInstanceLODRange(InstanceIndex inst, int index, float a, float b)
{
    ArchetypeIndex arch = g_Engine->GetInstanceArchetype(inst);
    if (arch == INVALID_ARCHETYPE_INDEX)
        return -1;
    g_Engine->ReleaseHandle(arch);
    return SetArchetypeLODRange(arch, index, a, b);
}

// LAB_06c332b0 (IRenderer slot 18): LOD B's plugin gets the bits of 1.0f as its LOD; the answer
// is cut to its low byte.
int DACOM_API CRenderManager::QueryGeometryAtLOD(ArchetypeIndex a, void* b, void* c, void* d, void* e, int* f, void* g)
{
    FLODSet* set = FindSet(ArchetypeKey(a));
    if (set == nullptr)
        return 0;
    const int lodIndex = (int)((intptr_t)b);
    if (lodIndex >= set->m_LODCount)
        return 0;
    FLODEntry& entry = set->m_Entries[lodIndex];
    return entry.plugin->QueryGeometry(entry.handle, 0x3f800000, c, d, e, f, g) & 0xFF;
}

// FUN_06c33890 (IRenderer slot 19).
int DACOM_API CRenderManager::SetArchetypeRootLODSelection(ArchetypeIndex id, void* /*Unused*/, unsigned long flags)
{
    FLODSet* set = FindSet(ArchetypeKey(id));
    if (set == nullptr)
        return -1;
    set->m_Flag = (unsigned char)((flags & 1) != 0 ? 1 : 0);
    return 0;
}

// LAB_06c33900 (IRenderer slot 20).
int DACOM_API CRenderManager::SetInstanceRootLODSelection(InstanceIndex id, void* a, void* b)
{
    ArchetypeIndex arch = g_Engine->GetInstanceArchetype(id);
    if (arch == INVALID_ARCHETYPE_INDEX)
        return -1;
    g_Engine->ReleaseHandle(arch);
    return SetArchetypeRootLODSelection(arch, a, (unsigned long)((uintptr_t)b));
}

// LAB_06c33950 (IRenderer slot 21).
int DACOM_API CRenderManager::GetArchetypeRootLODSelection(ArchetypeIndex key, void* /*Unused*/, unsigned long* out)
{
    *out = 0;
    FLODSet* set = FindSet(ArchetypeKey(key));
    if (set == nullptr)
        return -1;
    if (set->m_Flag != 0)
        *out |= 1;
    return 0;
}

// LAB_06c339c0 (IRenderer slot 22).
int DACOM_API CRenderManager::GetInstanceRootLODSelection(InstanceIndex id, void* a, unsigned long* b)
{
    ArchetypeIndex arch = g_Engine->GetInstanceArchetype(id);
    if (arch == INVALID_ARCHETYPE_INDEX)
        return -1;
    g_Engine->ReleaseHandle(arch);
    return GetArchetypeRootLODSelection(arch, a, b);
}

// FUN_06c32350: the system container from AGGDESC+0x14, AddRef'd; none -> -2.
int CRenderManager::SetParentFromDesc(AggDesc18* desc)
{
    if (desc == nullptr || desc->systemContainer == nullptr)
        return GR_INVALID_PARMS;
    m_Parent = desc->systemContainer;
    m_Parent->AddRef();
    return GR_OK;
}

// FUN_06c34b90 (factory table 06c367e8 slot 3).
Genresult DACOM_API CRenderManagerFactory::CreateInstance(Aggdesc* desc, void** out)
{
    AggDesc18* extended = reinterpret_cast<AggDesc18*>(desc);
    if (extended->size != 0x18 || std::strcmp(extended->interfaceName, m_Name) != 0)
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    CRenderManager* object = new (std::nothrow) CRenderManager();
    if (object == nullptr)
    {
        *out = nullptr;
        return GR_OUT_OF_MEMORY;
    }
    object->AttachOuter(extended->outer, extended->innerOut);

    const int result = object->SetParentFromDesc(extended);
    if (result != GR_OK)
    {
        if (extended->innerOut != nullptr)
            *extended->innerOut = nullptr;
        delete object;
        *out = nullptr;
        return result;
    }
    *out = static_cast<IEngineComponent*>(object);
    return GR_OK;
}
