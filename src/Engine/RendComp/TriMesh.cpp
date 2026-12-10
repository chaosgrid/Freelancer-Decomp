// The g_TriMesh render plugin: CTriMeshAnim, the animated instance of a g_TriMesh archetype with its
// material and UV animation, CTriMeshPlugin, the plugin that creates and draws them, and the
// g_TriMesh factory's CreateInstance.
//
// CRenderPlugin, the base class, is declared in RenderPlugin.h and its instance-map methods are
// defined here. The TriMesh archetype data is declared in TriMeshArch.h and loaded in
// TriMeshArch.cpp.
//
// Retail: RendComp.dll, Src\RendComp\TriMesh\TriMesh.cpp.

#include "RendCompInternal.h"
#include "LuaProfile/LuaProfile.h"
#include "Port/BitCast.h"
#include "RenderPlugin.h"
#include "TriMeshArch.h"
#include "Port/MsvcrtCompat.h" // MsvcrtAtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates
#include "Render/ICamera.h"
#include "Shading/Shading.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <list>
#include <map>
#include <new>
#include <string>
#include <vector>

class CTriMeshAnim;

// Helpers local to this file.
namespace
{
    // The archetype's texcoord-0 stream, saved while a g_TriMesh instance with a UV0 track
    // draws.
    RpVertexStream g_TriMeshSavedUV0;

    Genresult TriMeshAnimQueryInterface(CTriMeshAnim* anim, const char* iid, void** out);

    // The buffer TriMeshPluginReadProfile reads the "Tristrips" value into.
    char g_TriMeshProfileValue[0x400];

    Genresult TriMeshPluginReadProfile(int* flag, const RenderPluginDesc* desc)
    {
        if (desc->Parent == nullptr || desc->Engine == nullptr)
            return GR_INVALID_PARMS;
        ICOManager* dacom = DACOM_Acquire();
        IProfileParser* first = nullptr;
        if (dacom->QueryInterface(Iids::g_ProfileParser, (void**)(&first)) < 0)
        {
            if (first != nullptr)
                first->Release();
            return GR_OK;
        }
        IProfileParser* parser = nullptr;
        if (first != nullptr)
        {
            parser = first;
            parser->AddRef();
        }
        if (parser != nullptr ||
            dacom->QueryInterface(Iids::g_ProfileParser, (void**)(&parser)) == 0)
        {
            *flag = 1;
            void* section = parser->OpenSection(g_NameTriMesh, 3);
            if (section != nullptr)
            {
                if (parser->GetString(section, "Tristrips", g_TriMeshProfileValue,
                                      sizeof(g_TriMeshProfileValue)) != 0)
                {
                    const char tokenChars[] = "0123456789truefalsynoxTRUEFALSYNOX+-";
                    const size_t span = std::strspn(g_TriMeshProfileValue, tokenChars);
                    if (span != 0)
                        g_TriMeshProfileValue[span] = '\0';
                    if (_stricmp(g_TriMeshProfileValue, "true") == 0)
                        *flag = 1;
                    else if (_stricmp(g_TriMeshProfileValue, "yes") == 0)
                        *flag = 1;
                    else if (_stricmp(g_TriMeshProfileValue, "false") == 0)
                        *flag = 0;
                    else if (_stricmp(g_TriMeshProfileValue, "no") == 0)
                        *flag = 0;
                    else if (std::strchr(g_TriMeshProfileValue, 'x') != nullptr ||
                             std::strchr(g_TriMeshProfileValue, 'X') != nullptr)
                        *flag = (int)(std::strtoul(g_TriMeshProfileValue, nullptr, 16));
                    else
                        *flag = MsvcrtAtoi(g_TriMeshProfileValue);
                }
                parser->CloseSection(section);
            }
        }
        if (parser != nullptr)
            parser->Release();
        if (first != nullptr)
            first->Release();
        return GR_OK;
    }

    // MSVCRT _ftol: truncation towards zero into a 64-bit integer; the callers keep the low
    // 32 bits.
    unsigned long TriMeshFtol(double value)
    {
        return (unsigned long)((long long)value);
    }
} // namespace

// Animated g_TriMesh instance with material and UV-animation facets.
class CTriMeshAnim : public IMesh
{
public:
    class CHookFacet : public IMatHookUp
    {
    private:
        CTriMeshAnim* m_Owner;

    public:
        explicit CHookFacet(CTriMeshAnim* inOwner)
            : m_Owner(inOwner)
        {
        }

        // Retail: 0x06c29ac0
        Genresult DACOM_API QueryInterface(const char* iid, void** out) override
        {
            return m_Owner->QueryInterface(iid, out);
        }

        // Returns 1.
        // Retail: 0x06c27670
        unsigned long DACOM_API AddRef() override
        {
            return 1;
        }

        unsigned long DACOM_API Release() override
        {
            return 1;
        }

        // Forwards to the live archetype's HookUpMaterials.
        // Retail: 0x06c29830
        int DACOM_API HookUpMaterials() override
        {
            return m_Owner->m_MeshLive->HookUpMaterials();
        }
    };

    class CAnimFacet : public ITriMeshAnim
    {
    private:
        CTriMeshAnim* m_Owner;

    public:
        explicit CAnimFacet(CTriMeshAnim* inOwner)
            : m_Owner(inOwner)
        {
        }

        // Retail: 0x06c29ad0
        Genresult DACOM_API QueryInterface(const char* iid, void** out) override
        {
            return m_Owner->QueryInterface(iid, out);
        }

        // Returns 1.
        // Retail: 0x06c27690
        unsigned long DACOM_API AddRef() override
        {
            return 1;
        }

        unsigned long DACOM_API Release() override
        {
            return 1;
        }

        void AdvanceUVAnimation(float dt) override
        {
            CTriMeshAnim* anim = m_Owner;
            if (anim->m_UVTrack == nullptr)
                return;
            const TriMeshUVAnim* uv = &anim->m_MeshLive->GetUVAnim();
            float* dest = (float*)((unsigned char*)anim->m_UVTrack->Base);
            if (uv->LookupCount == 0)
                return;
            const double sum = (double)dt + (double)anim->m_Clock;
            anim->m_Clock = (float)sum;
            if (sum >= (double)uv->Period)
                anim->m_Clock = (float)(sum - (double)uv->Period);
            const double position = (double)anim->m_Clock * (double)uv->Fps;
            const unsigned long frame = TriMeshFtol(position) % (uv->FrameCount - 1);
            const float t = (float)(position - (double)((long)frame));
            const unsigned long count = uv->LookupCount;
            if (uv->Interpolate != 0)
            {
                const float* a = uv->Frames + count * frame * 2;
                const float* b = uv->Frames + (count * frame + count) * 2;
                for (unsigned long index = 0; index < count; ++index)
                {
                    const long slot = uv->Lookup[index];
                    if (slot == -1)
                        continue;
                    const float u = (float)(
                        ((double)b[index * 2] - a[index * 2]) * t + a[index * 2]);
                    const float v = (float)(
                        ((double)b[index * 2 + 1] - a[index * 2 + 1]) * t + a[index * 2 + 1]);
                    dest[slot * 2] = u;
                    dest[slot * 2 + 1] = v;
                }
                return;
            }
            const unsigned long previous = TriMeshFtol(
                ((double)anim->m_Clock - (double)dt) * (double)uv->Fps);
            if (frame == previous)
                return;
            const float* a = uv->Frames + count * frame * 2;
            for (unsigned long index = 0; index < count; ++index)
            {
                const long slot = uv->Lookup[index];
                if (slot == -1)
                    continue;
                dest[slot * 2] = a[index * 2];
                dest[slot * 2 + 1] = a[index * 2 + 1];
            }
        }
    };

    CTriMeshArch* GetMesh() const { return m_Mesh; }
    CTriMeshArch* GetMeshLive() const { return m_MeshLive; }
    void BindMesh(CTriMeshArch* mesh)
    {
        m_Mesh = mesh;
        m_MeshLive = mesh;
    }
    void AdvanceUVAnimation(float dt) { m_AnimFacet.AdvanceUVAnimation(dt); }

private:
    CHookFacet m_HookFacet;
    CAnimFacet m_AnimFacet;
    CTriMeshArch* m_Mesh;
    CTriMeshArch* m_MeshLive;
    RpVertexStream* m_UVTrack;     // TriMeshStreamCopy copy of the UV0 stream
    float m_Clock;                  // UV0_anim clock
    InstanceIndex m_InstID;

public:
    // Retail: 0x06c292b0
    CTriMeshAnim()
        : m_HookFacet(this)
        , m_AnimFacet(this)
        , m_Mesh(nullptr)
        , m_MeshLive(nullptr)
        , m_UVTrack(nullptr)
        , m_Clock(0.0f)
        , m_InstID(INVALID_INSTANCE_INDEX)
    {
    }

    // An archetype with UV0_anim lookup entries also gets a track copied from its texcoord-0
    // stream with SrcCount entries (TriMeshStreamCopy).
    // Retail: 0x06c29310
    int Init(CTriMeshArch* inMesh, InstanceIndex inInstID)
    {
        m_MeshLive = inMesh;
        m_Mesh = inMesh;
        m_InstID = inInstID;
        if (inMesh->GetUVAnim().LookupCount > 0)
        {
            m_UVTrack = new RpVertexStream;
            TriMeshStreamCopy(&inMesh->Vertices.Tex[0], m_UVTrack, inMesh->Vertices.SrcCount);
        }
        return 0;
    }

    // A track is freed with TriMeshStreamFree.
    // Retail: 0x06c29360
    int Reset()
    {
        m_MeshLive = nullptr;
        m_Mesh = nullptr;
        m_InstID = INVALID_INSTANCE_INDEX;
        if (m_UVTrack != nullptr)
        {
            TriMeshStreamFree(m_UVTrack);
            delete m_UVTrack;
            m_UVTrack = nullptr;
        }
        return 0;
    }

    int Draw(ICamera* camera, unsigned long flags, const void* extraXform, IMaterial* extra)
    {
        if (m_MeshLive == nullptr || m_InstID == INVALID_INSTANCE_INDEX)
            return 0;
        const Transform* cameraView = nullptr;
        const Transform* world = nullptr;
        PipelineApplySubmit(camera, m_InstID, extraXform, &cameraView, &world);

        CTriMeshArch* arch = m_MeshLive;
        RpVertexSrcDesc* desc = &arch->Vertices;
        unsigned long drawFlags = flags | 0xC;
        if (m_UVTrack != nullptr)
        {
            g_TriMeshSavedUV0 = desc->Tex[0];
            desc->Tex[0] = *m_UVTrack;
            drawFlags &= ~0x4ul;
        }

        VertexMemoryLock lock;
        std::memset(&lock, 0, sizeof(lock));
        if (desc->Flags != 0 && (drawFlags & 0x80) == 0 && !arch->GetPrebuiltListing(&lock.Listing.VertexBuffer))
        {
            IVertexBufferManager* manager = g_VBManager;
            if (manager->LockVertexMemory(desc->SrcFvf, desc->SrcCount, &lock) >= 0)
            {
                manager->CopyVertexData(lock.Vertices, lock.Listing.Fvf, desc, 0, desc->SrcCount);
                manager->UnlockVertexMemory(&lock);
            }
        }

        MaterialSubmitContext context;
        std::memset(&context, 0, sizeof(context));
        context.Inst = m_InstID;
        context.World = world;
        context.View = cameraView;
        context.VertexListing = &lock.Listing;
        for (size_t index = 0; index < arch->GetGroups().size(); ++index)
        {
            TriMeshGroup* group = arch->GetGroups()[index];
            if (group->Vertices != group->SharedVertices)
                context.VertexListing = nullptr;
            context.SourceVertices = group->Vertices;
            context.Indices = group->Indices;
            IMaterial* material = group->Material;
            context.MaterialContext = group->MaterialContext;
            context.ReplacedMaterial = nullptr;
            if (extra != nullptr)
            {
                context.ReplacedMaterial = material;
                context.MaterialContext = group->MaterialContext;
                material = extra;
            }
            if (group->IndexCount == 0 || material == nullptr)
                continue;
            material->Bind(&context);
            material->Submit(&context, group->Type, group->MinIndex, group->MaxIndex - group->MinIndex + 1, 0,
                             group->IndexCount, drawFlags);
            material->Teardown(&context);
            if ((long)group->Bucket >= 2)
                context.VertexListing = nullptr;
        }

        if (m_UVTrack != nullptr)
            desc->Tex[0] = g_TriMeshSavedUV0;
        return 1;
    }

    // Retail: 0x06c292f0
    virtual ~CTriMeshAnim()
    {
        Reset();
    }

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override
    {
        if (Iids::Equal(iid, Iids::g_Mesh))
        {
            *out = static_cast<IMesh*>(this);
            return GR_OK;
        }
        if (Iids::Equal(iid, Iids::g_MatHookUp))
        {
            *out = static_cast<IMatHookUp*>(&m_HookFacet);
            return GR_OK;
        }
        if (Iids::Equal(iid, Iids::g_DAComponent))
        {
            *out = static_cast<IMesh*>(this);
            return GR_OK;
        }
        if (Iids::Equal(iid, Iids::g_TriMeshAnim))
        {
            *out = static_cast<ITriMeshAnim*>(&m_AnimFacet);
            return GR_OK;
        }
        return (Genresult)-1;
    }

    // Returns 1.
    // Retail: 0x06c2b100
    unsigned long DACOM_API AddRef() override
    {
        return 1;
    }

    unsigned long DACOM_API Release() override
    {
        return 1;
    }

    // Each forwards to the same IMesh method of the live archetype.
    int DACOM_API ResetMesh() override
    {
        return m_MeshLive->ResetMesh();
    }
    int DACOM_API NoOp() override
    {
        return m_MeshLive->NoOp();
    }
    int DACOM_API RefreshMaterials(unsigned long flags) override
    {
        return m_MeshLive->RefreshMaterials(flags);
    }
    // Retail: 0x06c29880
    int DACOM_API RejectOperation(void*) override
    {
        return -7;
    }
    // Retail: 0x06c29890
    int DACOM_API RejectOperation() override
    {
        return -7;
    }
    int DACOM_API GetFaceGroupCount(int* out) override
    {
        return m_MeshLive->GetFaceGroupCount(out);
    }
    int DACOM_API OpenFaceGroup(int index, int mode) override
    {
        return m_MeshLive->OpenFaceGroup(index, mode);
    }
    int DACOM_API CloseFaceGroup() override
    {
        return m_MeshLive->CloseFaceGroup();
    }
    int DACOM_API AddFaceGroup(void* a) override
    {
        return m_MeshLive->AddFaceGroup(a);
    }
    int DACOM_API RemoveFaceGroup(int index) override
    {
        return m_MeshLive->RemoveFaceGroup(index);
    }
    int DACOM_API GetFaceGroupPrimitiveType(unsigned int* out) override
    {
        return m_MeshLive->GetFaceGroupPrimitiveType(out);
    }
    int DACOM_API GetFaceGroupMaterial(IMaterial** out) override
    {
        return m_MeshLive->GetFaceGroupMaterial(out);
    }
    int DACOM_API SetFaceGroupMaterial(IMaterial* material) override
    {
        return m_MeshLive->SetFaceGroupMaterial(material);
    }
    int DACOM_API GetFaceGroupMaterialContext(void** out) override
    {
        return m_MeshLive->GetFaceGroupMaterialContext(out);
    }
    int DACOM_API SetFaceGroupMaterialContext(void* a) override
    {
        return m_MeshLive->SetFaceGroupMaterialContext(a);
    }
    int DACOM_API OpenFaceGroupChannels(unsigned long flags) override
    {
        return m_MeshLive->OpenFaceGroupChannels(flags);
    }
    int DACOM_API CloseFaceGroupChannels() override
    {
        return m_MeshLive->CloseFaceGroupChannels();
    }
    int DACOM_API LockFaceGroupChannels(unsigned long mask) override
    {
        return m_MeshLive->LockFaceGroupChannels(mask);
    }
    int DACOM_API UnlockFaceGroupChannels() override
    {
        return m_MeshLive->UnlockFaceGroupChannels();
    }
    int DACOM_API GetFaceGroupData(int channel, void** a, void** b, void** c, void** d) override
    {
        return m_MeshLive->GetFaceGroupData(channel, a, b, c, d);
    }
    int DACOM_API SetFaceGroupData(int channel, void* a, void* b, void* c, void* d) override
    {
        return m_MeshLive->SetFaceGroupData(channel, a, b, c, d);
    }
    int DACOM_API GetFaceGroupIndices(int channel, void** a, void** b) override
    {
        return m_MeshLive->GetFaceGroupIndices(channel, a, b);
    }
    int DACOM_API SetFaceGroupIndices(int channel, void* src, int count) override
    {
        return m_MeshLive->SetFaceGroupIndices(channel, src, count);
    }
    int DACOM_API GetFaceGroupIndexCount(int selector, void** out) override
    {
        return m_MeshLive->GetFaceGroupIndexCount(selector, out);
    }
    int DACOM_API SetFaceGroupIndexCount(int selector, int count) override
    {
        return m_MeshLive->SetFaceGroupIndexCount(selector, count);
    }
    int DACOM_API AddFaceGroupChannels(unsigned long flags) override
    {
        return m_MeshLive->AddFaceGroupChannels(flags);
    }
    int DACOM_API RemoveFaceGroupChannels(unsigned long flags) override
    {
        return m_MeshLive->RemoveFaceGroupChannels(flags);
    }
};

// Helpers local to this file.
namespace
{
    Genresult TriMeshAnimQueryInterface(CTriMeshAnim* anim, const char* iid, void** out)
    {
        return anim->QueryInterface(iid, out);
    }
} // namespace

// A failed init returns -1 without freeing the instance.
// Retail: 0x06c25730
int CTriMeshArch::CreateInstance(InstanceIndex instID, CTriMeshAnim** out)
{
    *out = nullptr;
    CTriMeshAnim* anim = new CTriMeshAnim();
    if (anim->Init(this, instID) < 0)
        return -1;
    *out = anim;
    return 0;
}

CTriMeshAnim* CRenderPlugin::FindInstance(void* instID)
{
    if (m_LastHit != 0 && m_LastHitKey == instID)
    {
        m_HitCount += 1;
        return m_LastHitAnim;
    }
    std::map<long, CTriMeshAnim*>::iterator found = m_InstanceMap.find(reinterpret_cast<long>(instID));
    if (found == m_InstanceMap.end())
        return nullptr;
    m_LastHitKey = instID;
    m_LastHitAnim = found->second;
    m_LastHit = 1;
    return m_LastHitAnim;
}

void CRenderPlugin::ClearLastHit(void* instID)
{
    if (m_LastHit != 0 && m_LastHitKey == instID)
    {
        m_LastHit = 0;
        m_LastHitKey = nullptr;
        m_LastHitAnim = nullptr;
    }
}

void CRenderPlugin::DropInstance(void* instID)
{
    m_LookupCount += 1;
    CTriMeshAnim* anim = FindInstance(instID);
    if (anim == nullptr)
        return;
    anim->Reset();
    delete anim;
    ClearLastHit(instID);
    m_InstanceMap.erase(reinterpret_cast<long>(instID));
}

// The IRenderComponent tick argument arg carries the bits of a float.
void CRenderPlugin::TickInstance(void* instID, void* arg)
{
    m_LookupCount += 1;
    CTriMeshAnim* anim = FindInstance(instID);
    if (anim == nullptr)
        return;
    // Through the instance's ITriMeshAnim facet.
    anim->AdvanceUVAnimation(BitCast<float>((unsigned long)(uintptr_t)arg));
}

// arg as in TickInstance.
void CRenderPlugin::TickAllInstances(void* arg)
{
    std::map<long, CTriMeshAnim*>::iterator walk = m_InstanceMap.begin();
    for (; walk != m_InstanceMap.end(); ++walk)
    {
        CTriMeshAnim* anim = walk->second;
        if (anim != nullptr)
            anim->AdvanceUVAnimation(BitCast<float>((unsigned long)(uintptr_t)arg));
    }
}

void CRenderPlugin::DestroyInstanceMap()
{
    m_InstanceMap.clear();
}

CRenderPlugin::~CRenderPlugin()
{
    DestroyInstanceMap();
}

// Retail: 0x06c21a00
int DACOM_API CRenderPlugin::BindMeshInstance(InstanceIndex instID, void* handle)
{
    if (handle == (void*)((intptr_t)-1) || handle == nullptr)
        return -1;
    m_LookupCount += 1;
    CTriMeshAnim* anim = FindInstance((void*)instID);
    if (anim == nullptr)
        return -1;
    if (anim->GetMeshLive() != anim->GetMesh())
        return -1;
    anim->BindMesh(static_cast<CTriMeshArch*>(handle));
    return 0;
}

int DACOM_API CRenderPlugin::QueryMeshInstance(InstanceIndex instID, void* /*Handle*/, const char* iid, void** out)
{
    m_LookupCount += 1;
    CTriMeshAnim* anim = FindInstance((void*)instID);
    if (anim == nullptr)
        return -1;
    return (TriMeshAnimQueryInterface(anim, iid, out) >= 0) ? 0 : -1;
}

class CTriMeshPlugin : public CRenderPlugin
{
private:
    int m_Tristrips; // Initialize fills it, Claim passes it on

public:
    CTriMeshPlugin()
        : m_Tristrips(1)
    {
    }

    // Retail: 0x06c21080
    ~CTriMeshPlugin()
    {
        std::map<long, CTriMeshAnim*>::iterator walk = m_InstanceMap.begin();
        for (; walk != m_InstanceMap.end(); ++walk)
        {
            char line[0x2000];
            _snprintf(line, sizeof(line), "TriMesh: dtor: instance %d dangling\n",
                      (int)walk->first);
            FdumpAt(FDUMP_NOTICE, g_FileTriMesh, 0x86, line);
        }
    }

    // See TriMeshPluginReadProfile.
    // Retail: 0x06c211a0
    Genresult Initialize(const RenderPluginDesc* desc)
    {
        return TriMeshPluginReadProfile(&m_Tristrips, desc);
    }

    // The clone is CTriMeshArch::Clone.
    // Retail: 0x06c214d0
    int DACOM_API CloneHandle(void* handle) override
    {
        if (handle == (void*)HANDLE_FAIL || handle == nullptr)
            return (int)HANDLE_FAIL;
        CTriMeshArch* clone = nullptr;
        if (static_cast<CTriMeshArch*>(handle)->Clone(&clone) < 0 || clone == nullptr)
            return (int)HANDLE_FAIL;
        return (int)((intptr_t)clone);
    }

    int DACOM_API CreateMeshInstance(InstanceIndex instID, void* handle) override
    {
        if (IrcHandleOk(handle) == 0)
            return 0;
        m_LookupCount += 1;
        if (FindInstance((void*)instID) != nullptr)
            return 1;
        CTriMeshArch* arch = static_cast<CTriMeshArch*>(handle);
        CTriMeshAnim* anim = nullptr;
        if (arch->CreateInstance(instID, &anim) < 0)
            return 0;
        m_InstanceMap[instID] = anim;
        m_LastHitKey = (void*)instID;
        m_LastHitAnim = anim;
        m_LastHit = 1;
        Vector center = {0.0f, 0.0f, 0.0f};
        float radius = 0.0f;
        arch->GetSphere(&center, &radius);
        g_Engine->SetInstanceExtent(instID, 1, radius, &center);
        return 1;
    }

    int DACOM_API UpdateMeshInstance(InstanceIndex instID, void* arg) override
    {
        TickInstance((void*)instID, arg);
        return 0;
    }

    int DACOM_API UpdateMeshInstances(void* instID) override
    {
        TickAllInstances(instID);
        return 0;
    }

    // Retail: 0x06c21450
    int DACOM_API Claim(IFileSystem* file) override
    {
        CTriMeshArch* arch = new CTriMeshArch();
        if (arch->ResetMesh() >= 0 &&
            arch->Load(file, g_Pipeline, g_VBManager,
                       g_MaterialLibrary, m_Tristrips) >= 0)
            return (int)((intptr_t)arch);
        delete arch;
        return (int)HANDLE_FAIL;
    }

    // Deletes the archetype; there is no reference count. The original leaves the result
    // unset; here it is 0.
    // Retail: 0x06c21510
    int DACOM_API DestroyHandle(void* handle) override
    {
        if (handle == (void*)HANDLE_FAIL || handle == nullptr)
            return 0;
        delete (CTriMeshArch*)handle;
        return 0;
    }

    // Mode 0 / 2 = triangle count, 3 = vertex count.
    // Retail: 0x06c215a0
    int DACOM_API QueryGeometry(void* handle, int /*Lod*/, void* a, void* b, void* /*C*/, int* out,
                         void* /*E*/) override
    {
        if (IrcHandleOk(handle) == 0)
            return 0;
        const int queryMode = (int)((intptr_t)a);
        const unsigned long flags = (unsigned long)((uintptr_t)b);
        if (QueryGeometryCanWrite(queryMode, flags, out) == 0)
            return 0;
        CTriMeshArch* mesh = static_cast<CTriMeshArch*>(handle);
        int* countOut = out;
        if (queryMode == 3)
            *countOut = mesh->VertexCount();
        else
            *countOut = mesh->TriangleCount();
        return 1;
    }

    // The GetBox result is not checked.
    // Retail: 0x06c21620
    int DACOM_API GetBounds(void* handle, float /*Lod*/, float* out) override
    {
        if (IrcHandleOk(handle) == 0)
            return 0;
        static_cast<CTriMeshArch*>(handle)->GetBox(out);
        return 1;
    }

    // The GetCenter result is not checked.
    // Retail: 0x06c219a0
    int DACOM_API GetCentroid(void* handle, float /*Lod*/, void* out) override
    {
        if (IrcHandleOk(handle) == 0)
            return 0;
        static_cast<CTriMeshArch*>(handle)->GetCenter(static_cast<Vector*>(out));
        return 1;
    }

    int DACOM_API SplitByPlane(void* handle, float* a, void* b, void** c, void** d, void* e, void* /*F*/) override
    {
        if (IrcHandleOk(handle) == 0)
            return 0;
        CTriMeshArch* mesh = static_cast<CTriMeshArch*>(handle);
        float planeD;
        BitCopy(planeD, b);
        const unsigned char splitFlags = (unsigned char)((uintptr_t)e);
        CTriMeshArch* front = nullptr;
        CTriMeshArch* back = nullptr;
        if (mesh->SplitByPlane((const float*)a, planeD, splitFlags, &front, &back) < 0)
            return 0;
        void* frontValue = front;
        if (frontValue == nullptr)
            frontValue = (void*)((intptr_t)-1);
        *c = frontValue;
        void* backValue = back;
        if (backValue == nullptr)
            backValue = (void*)((intptr_t)-1);
        *d = backValue;
        return 1;
    }

    int DACOM_API RenderInstance(ICamera* camera, void* /*Handle*/, InstanceIndex inst, unsigned long flags,
                         const Transform* xform, void* extra) override
    {
        m_LookupCount += 1;
        CTriMeshAnim* anim = FindInstance((void*)inst);
        if (anim == nullptr)
            return 0;
        unsigned long remapped = 0;
        if ((flags & 0x4000) == 0)
            remapped = MATERIAL_SUBMIT_COMPUTE_DEPTH;
        if ((flags & 0x1000) != 0)
            remapped |= 0x2;
        if ((flags & DRAW_NO_VERTEX_COPY) != 0)
            remapped |= 0x80;
        return anim->Draw(camera, remapped, xform, static_cast<IMaterial*>(extra));
    }
};

// Only a 0x10 creation descriptor whose name matches the factory's (else *out = 0, -3); then
// the plugin is created and Initialize runs; a failure destroys the plugin.
// Retail: 0x06c22210
Genresult DACOM_API CTriMeshFactory::CreateInstance(ComponentDesc* desc, void** out)
{
    if (desc->Size != 0x10 || std::strcmp(desc->InterfaceName, Name) != 0)
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    RenderPluginDesc* extended = static_cast<RenderPluginDesc*>(desc);
    CTriMeshPlugin* plugin = new (std::nothrow) CTriMeshPlugin();
    if (plugin == nullptr)
    {
        *out = nullptr;
        return GR_OUT_OF_MEMORY;
    }
    const Genresult result = plugin->Initialize(extended);
    if (result != GR_OK)
    {
        delete plugin;
        *out = nullptr;
        return result;
    }
    *out = static_cast<IRenderComponent*>(plugin);
    return result;
}
