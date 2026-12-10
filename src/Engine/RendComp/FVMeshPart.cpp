// The VMesh part archetype (IVMeshPart: claim, hook-up to materials, prepare, draw).
//
// The classes are declared in FVMeshPart.h; the VMesh render plugin that creates and draws the part
// is in FVMeshPlugin.cpp.
//
// Retail: RendComp.dll, Src\RendComp\VMesh\VMPartArch.cpp.

#include "FVMeshPart.h"
#include "RendCompInternal.h"
#include "Render/ICamera.h"
#include "Shading/Shading.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <set>

// Helpers local to this file.
namespace
{
    // The longest file path the claim log prints.
    constexpr unsigned long PATH_CHARS = 0x104;

    // A part whose VMeshRef names mesh data that is not loaded has no vertices, faces or
    // materials. Its face-group, triangle and index queries are refused, and the mesh data
    // id is reported once.
    void ReportMissingMeshData(const VmeshRef* ref)
    {
        static std::set<unsigned long> s_Reported;
        if (!s_Reported.insert(ref->CRC).second)
            return;
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: A VMesh part names mesh data 0x%08lx, which is not loaded; "
                "the part has no geometry\n",
                g_FileVMPartArch, __LINE__, ref->CRC);
    }
} // namespace

// The vertex descriptor is left as allocated.
// Retail: 0x06c30920
CFVMeshPart::CFVMeshPart()
    : m_Cursor(-1)
    , m_UseCount(0)
    , m_Data(nullptr)
    , m_Ref(nullptr)
{
    m_Mesh.SetOwner(this);
    m_Hook.SetOwner(this);
    m_Renderable.SetOwner(this);
}

CFVMeshPart::~CFVMeshPart()
{
    m_Mesh.CloseFaceGroup();
    if (m_Data != nullptr)
    {
        for (unsigned int index = 0; index < m_Ref->FacegroupCount; ++index)
        {
            IMaterial** slot = &m_Data->Materials[m_Ref->FacegroupStart + index];
            if (*slot != nullptr)
            {
                (*slot)->Release();
                *slot = nullptr;
            }
        }
        if (m_Data != nullptr)
        {
            m_Data->Release();
            m_Data = nullptr;
        }
    }
    delete[] (const unsigned char*)m_Ref;
    m_Ref = nullptr;
    if (m_Data != nullptr)
    {
        m_Data->Release();
        m_Data = nullptr;
    }
}

// Exact compares, no AddRef. "1.11_IVMeshLibrary" -> this; IMesh and IDAComponent -> m_Mesh;
// IMatHookUp -> m_Hook; IRenderableMesh -> m_Renderable. A miss returns -1 and leaves out
// alone. (The original also writes 0 and returns 0 for a null this, which C++ cannot reach.)
// Retail: 0x06c31d10
Genresult DACOM_API CFVMeshPart::QueryInterface(const char* iid, void** out)
{
    if (std::strcmp(iid, Iids::g_VMeshLibrary) == 0)
    {
        *out = static_cast<IVMeshPart*>(this);
        return 0;
    }
    if (std::strcmp(iid, Iids::g_Mesh) == 0)
    {
        *out = static_cast<IMesh*>(&m_Mesh);
        return 0;
    }
    if (std::strcmp(iid, Iids::g_MatHookUp) == 0)
    {
        *out = static_cast<IMatHookUp*>(&m_Hook);
        return 0;
    }
    if (std::strcmp(iid, Iids::g_RenderableMesh) == 0)
    {
        *out = static_cast<IRenderableMesh*>(&m_Renderable);
        return 0;
    }
    if (std::strcmp(iid, Iids::g_DAComponent) == 0)
    {
        *out = static_cast<IMesh*>(&m_Mesh);
        return 0;
    }
    return -1;
}

// The part is not reference counted.
// Retail: 0x06c2b100
unsigned long DACOM_API CFVMeshPart::AddRef()
{
    return 1;
}

unsigned long DACOM_API CFVMeshPart::Release()
{
    return 1;
}

// Retail: 0x06c30900
VmeshRef* DACOM_API CFVMeshPart::GetRef()
{
    return m_Ref;
}

// Retail: 0x06c30910
VmeshDataHeader* DACOM_API CFVMeshPart::GetHeader()
{
    if (m_Data == nullptr)
        return nullptr;
    return m_Data->Header;
}

const VmeshFacegroup* CFVMeshPart::Facegroups() const
{
    return reinterpret_cast<const VmeshFacegroup*>(
        m_Data->Header + 1);
}

// The channel test on the VMeshData header FVF.
// Retail: 0x06c31160
bool CFVMeshPart::ChannelPresent(unsigned int channelID) const
{
    return VMeshChannelPresent(m_Data->Header->Fvf, channelID);
}

// Sum of IndexCount / 3 (signed division) over the part's facegroups.
// Retail: 0x06c31110
int CFVMeshPart::TriangleCount() const
{
    if (m_Data == nullptr)
    {
        ReportMissingMeshData(m_Ref);
        return 0;
    }
    int total = 0;
    const VmeshFacegroup* facegroup = Facegroups() + m_Ref->FacegroupStart;
    for (int remaining = m_Ref->FacegroupCount; remaining > 0; --remaining)
    {
        total += (int)facegroup->IndexCount / 3;
        facegroup += 1;
    }
    return total;
}

int CFVMeshPart::Claim(IFileSystem* file)
{
    FileSystemDesc desc;
    desc.Init("VMeshRef", "FileSystem");
    const int handle = file->OpenByDesc(&desc);
    if (handle != -1)
    {
        // A VMeshRef shorter than one record is not read. The buffer is rounded up to whole
        // records, so it holds every byte the read writes.
        const unsigned long size = file->GetSize((unsigned long)handle, 0);
        if (size >= sizeof(VmeshRef))
        {
            const unsigned long recordCount = (size + sizeof(VmeshRef) - 1) / sizeof(VmeshRef);
            VmeshRef* buffer =
                reinterpret_cast<VmeshRef*>(new unsigned char[recordCount * sizeof(VmeshRef)]);
            unsigned long readCount = 0;
            if (file->Read((unsigned long)handle, buffer, size, &readCount, 0) != 0)
                m_Ref = buffer;
            else
                delete[] (const unsigned char*)buffer;
        }
        file->CloseFile((unsigned long)handle);
    }

    // A part with no VMeshRef names no mesh data; the plugin does not create it.
    if (m_Ref == nullptr)
    {
        char path[PATH_CHARS];
        path[0] = '\0';
        file->GetFileSysPath(path, sizeof(path));
        path[sizeof(path) - 1] = '\0';
        g_Fdump(FDUMP_ERROR,
                "%s(%d) : *** ERROR: %s: a VMeshPart has no readable VMeshRef; the part is left "
                "out\n",
                g_FileVMPartArch, __LINE__, path);
        return -1;
    }
    m_Hook.HookUpMaterials();
    return 0;
}

int CFVMeshPart::HookUp()
{
    unsigned char failed = 0;
    if (m_Data == nullptr)
    {
        NameKey key;
        key.Name = nullptr;
        key.CRC = m_Ref->CRC;
        VmeshData* found = VMeshDataFind(&key);
        if (m_Data != found)
        {
            if (m_Data != nullptr)
            {
                m_Data->Release();
                m_Data = nullptr;
            }
            m_Data = found;
            if (found != nullptr)
                found->AddRef();
        }
        if (m_Data == nullptr)
            return -1;
        VMeshBuildVertexDesc(m_Data->Header, m_Ref->VertexStart, m_Ref->VertexCount, &m_VertexDesc);
    }
    if (g_MaterialLibrary == nullptr)
        return -1;

    IMaterialLibrary* library = g_MaterialLibrary;
    for (unsigned int index = 0; index < m_Ref->FacegroupCount; ++index)
    {
        const unsigned int groupIndex = m_Ref->FacegroupStart + index;
        const VmeshFacegroup* facegroup = Facegroups() + groupIndex;
        IMaterial** slot = &m_Data->Materials[groupIndex];
        IMaterial* previous = *slot;
        const unsigned long crc = facegroup->MaterialCRC;
        bool found = false;
        if (crc != 0)
        {
            NameKey query;
            query.Name = nullptr;
            query.CRC = crc;
            found = library->FindMaterialByCRC(&query, slot) >= 0;
        }
        if (found)
        {
            if (previous != nullptr)
                previous->Release();
        }
        else
        {
            char message[0x2000];
            std::sprintf(message, " VMESH: couldnt find material %u", facegroup->MaterialCRC);
            FdumpAt(FDUMP_NOTICE, g_FileVMPartArch, 0x2B9, message);
            *slot = previous;
            failed = 1;
        }
    }
    if (failed != 0)
        return (int)0xFFFFFFF8;
    return 0;
}

// The group's VB must select (VmeshGroup::EnsureVB); the listing gets {VB, FVF, base vertex +
// VmeshRef::VertexStart}; the IB is made current with that base vertex (VmeshGroup::EnsureIB)
// and the scratch gets {IB, start index + IndexStart}.
// Retail: 0x06c31950
bool DACOM_API CFVMeshPart::Prepare(VBListing* listingArg, IBScratch* scratchArg)
{
    VBListing* listing = listingArg;
    IBScratch* scratch = scratchArg;
    int result = -1;
    if (m_Data == nullptr || m_Data->Group == nullptr)
        return result >= 0;
    VmeshGroup* group = m_Data->Group;
    if (group->EnsureVB() < 0)
        return false;
    listing->VertexBuffer = m_Data->VertexBuffer;
    listing->Fvf = m_Data->Fvf;
    listing->BaseVertex = m_Data->BaseVertex;
    listing->BaseVertex += m_Ref->VertexStart;
    result = group->EnsureIB(listing->BaseVertex);
    if (result >= 0)
    {
        scratch->IndexBuffer = m_Data->IndexBuffer;
        scratch->Bias = m_Data->StartIndex;
        scratch->Bias += m_Ref->IndexStart;
    }
    return result >= 0;
}

// Retail: 0x06c319e0
bool DACOM_API CFVMeshPart::Draw(ICamera* camera, InstanceIndex inst, unsigned long flags,
                                const Transform* xform, IMaterial* override)
{
    if (m_Data == nullptr)
        return false;
    const Transform* view = (camera->GetViewTransform());
    const Transform* world = static_cast<const Transform*>(g_Engine->GetInstanceTransform(inst));
    if ((flags & 0x200) == 0)
    {
        int state = 1;
        g_Pipeline->GetPipelineState(Render::PIPELINE_STATE_VIEWSPACE_LIGHTS, &state);
        if (state != 0)
        {
            Transform product;
            if (xform != nullptr)
            {
                Transform local;
                MathEngineCached(g_MathVMesh)->MulTransform(local, *xform, *world);
                const Transform localCopy = local;
                MathEngineCached(g_MathVMesh)->MulTransform(product, *view, localCopy);
            }
            else
                MathEngineCached(g_MathVMesh)->MulTransform(product, *view, *world);
            const Transform productCopy = product;
            const Transform modelview = productCopy;
            g_Pipeline->SetModelview(&modelview);
        }
        else if (xform != nullptr)
        {
            Transform local;
            MathEngineCached(g_MathVMesh)->MulTransform(local, *xform, *world);
            const Transform unused = local;
            (void)unused;
            g_Pipeline->SetWorld(world);
        }
        else
        {
            g_Pipeline->SetWorld(world);
            g_Pipeline->SetView(view);
        }
    }
    flags |= MATERIAL_SUBMIT_KEEP_VERTICES | MATERIAL_SUBMIT_KEEP_INDICES | MATERIAL_SUBMIT_USE_BUFFERS;

    const VmeshDataHeader* header = m_Data->Header;
    VBListing listing;
    IBScratch scratch;
    MaterialSubmitContext context;
    context.Inst = inst;
    context.World = world;
    context.View = view;
    context.SourceVertices = &m_VertexDesc;
    context.Indices = (unsigned short*)(
        (unsigned char*)((const unsigned char*)header) + 0x10 +
        (unsigned long)header->FaceGroups * 0xC +
        (unsigned long)m_Ref->IndexStart * 2);
    context.VertexListing = &listing;
    context.IndexScratch = &scratch;
    context.MaterialContext = 0;

    unsigned long indexStart = 0;
    const unsigned int facegroupCount = m_Ref->FacegroupCount;
    for (unsigned int index = 0; index < facegroupCount; ++index)
    {
        const unsigned int groupIndex = m_Ref->FacegroupStart + index;
        const VmeshFacegroup* facegroup = Facegroups() + groupIndex;
        IMaterial* material = m_Data->Materials[groupIndex];
        context.ReplacedMaterial = nullptr;
        if (override != nullptr)
        {
            context.ReplacedMaterial = material;
            material = override;
        }
        if (material != nullptr)
        {
            if (!Prepare(&listing, &scratch))
                return false;
            material->Bind(&context);
            const unsigned short vertexCount =
                (unsigned short)(facegroup->VertexEnd - facegroup->VertexBegin + 1);
            material->Submit(&context, header->PrimitiveType, facegroup->VertexBegin, vertexCount,
                             indexStart, facegroup->IndexCount, flags);
            material->Teardown(&context);
        }
        indexStart += facegroup->IndexCount;
    }
    return true;
}

// ---------------------------------------------------------------------------------------
// IMesh face. Every body reaches the part through m_Owner.
// ---------------------------------------------------------------------------------------

// Retail: 0x06c31e00
Genresult DACOM_API CFVMeshPartMesh::QueryInterface(const char* iid, void** out)
{
    return m_Owner->QueryInterface(iid, out);
}

// Retail: 0x06c27670
unsigned long DACOM_API CFVMeshPartMesh::AddRef()
{
    return m_Owner->AddRef();
}

unsigned long DACOM_API CFVMeshPartMesh::Release()
{
    return m_Owner->Release();
}

// Retail: 0x06c2f5e0
int DACOM_API CFVMeshPartMesh::ResetMesh()
{
    return 0;
}

int DACOM_API CFVMeshPartMesh::NoOp()
{
    return 0;
}

// Retail: 0x06c2c2d0
int DACOM_API CFVMeshPartMesh::RefreshMaterials(unsigned long /*Flags*/)
{
    return 0;
}

// Retail: 0x06c22650
int DACOM_API CFVMeshPartMesh::RejectOperation(void* /*A*/)
{
    return -1;
}

// Retail: 0x06c22660
int DACOM_API CFVMeshPartMesh::RejectOperation()
{
    return -1;
}

// Facegroup count of the part.
// Retail: 0x06c30a00
int DACOM_API CFVMeshPartMesh::GetFaceGroupCount(int* out)
{
    *out = m_Owner->m_Ref->FacegroupCount;
    return 0;
}

// Select a facegroup; a selection already open, or an index past the part's
// count (unsigned), -> -1.
// Retail: 0x06c30a20
int DACOM_API CFVMeshPartMesh::OpenFaceGroup(int index, int /*Mode*/)
{
    if (m_Owner->m_Cursor >= 0)
        return -1;
    if ((unsigned int)index >= m_Owner->m_Ref->FacegroupCount)
        return -1;
    // Every face-group query of the selection reads the mesh data.
    if (m_Owner->m_Data == nullptr)
    {
        ReportMissingMeshData(m_Owner->m_Ref);
        return -1;
    }
    m_Owner->m_Cursor = index;
    return 0;
}

// Close the selection through CloseFaceGroupChannels and UnlockFaceGroupChannels.
// Retail: 0x06c30a50
int DACOM_API CFVMeshPartMesh::CloseFaceGroup()
{
    if (m_Owner->m_Cursor < 0)
        return -1;
    CloseFaceGroupChannels();
    UnlockFaceGroupChannels();
    m_Owner->m_Cursor = -1;
    return 0;
}

// Retail: 0x06c30a80
int DACOM_API CFVMeshPartMesh::AddFaceGroup(void* /*A*/)
{
    FdumpAt(FDUMP_NOTICE, g_FileVMPartArch, 0x9E,
            "VMPartArch add_facegroup: not implemented");
    return (int)0xFFFFFFF9;
}

// Retail: 0x06c30ab0
int DACOM_API CFVMeshPartMesh::RemoveFaceGroup(int /*Index*/)
{
    FdumpAt(FDUMP_NOTICE, g_FileVMPartArch, 0xA5,
            "VMPartArch remove_facegroup: not implemented");
    return (int)0xFFFFFFF9;
}

// The VMeshData header's PrimitiveType.
// Retail: 0x06c30ae0
int DACOM_API CFVMeshPartMesh::GetFaceGroupPrimitiveType(unsigned int* out)
{
    if (m_Owner->m_Cursor < 0)
        return -1;
    *out = m_Owner->m_Data->Header->PrimitiveType;
    return 0;
}

// The selected facegroup's material, AddRef'd when present.
// Retail: 0x06c30b10
int DACOM_API CFVMeshPartMesh::GetFaceGroupMaterial(IMaterial** out)
{
    if (m_Owner->m_Cursor < 0)
        return -1;
    IMaterial* material =
        m_Owner->m_Data->Materials[m_Owner->m_Ref->FacegroupStart + (unsigned int)m_Owner->m_Cursor];
    *out = material;
    if (material != nullptr)
    {
        material->AddRef();
        return 0;
    }
    *out = nullptr;
    return 0;
}

// Retail: 0x06c30b60
int DACOM_API CFVMeshPartMesh::SetFaceGroupMaterial(IMaterial* /*Material*/)
{
    FdumpAt(FDUMP_NOTICE, g_FileVMPartArch, 0xD2,
            "VMPartArch set_facegroup_material: not implemented");
    return (int)0xFFFFFFF9;
}

// Retail: 0x06c30b90
int DACOM_API CFVMeshPartMesh::GetFaceGroupMaterialContext(void** /*Out*/)
{
    if (m_Owner->m_Cursor < 0)
        return -1;
    FdumpAt(FDUMP_NOTICE, g_FileVMPartArch, 0xE0,
            "VMPartArch get_facegroup_material_context: not implemented");
    return (int)0xFFFFFFF9;
}

// Retail: 0x06c30bd0
int DACOM_API CFVMeshPartMesh::SetFaceGroupMaterialContext(void* /*A*/)
{
    if (m_Owner->m_Cursor < 0)
        return -1;
    FdumpAt(FDUMP_NOTICE, g_FileVMPartArch, 0xEE,
            "VMPartArch set_facegroup_material_context: not implemented");
    return (int)0xFFFFFFF9;
}

// Channel present -> 0, absent -> -8.
// Retail: 0x06c30c10
int DACOM_API CFVMeshPartMesh::OpenFaceGroupChannels(unsigned long flags)
{
    if (m_Owner->m_Cursor < 0)
        return -1;
    return m_Owner->ChannelPresent((unsigned int)flags) ? 0 : -8;
}

// Retail: 0x06c30c40
int DACOM_API CFVMeshPartMesh::CloseFaceGroupChannels()
{
    return m_Owner->m_Cursor >= 0 ? 0 : -1;
}

int DACOM_API CFVMeshPartMesh::LockFaceGroupChannels(unsigned long mask)
{
    if (m_Owner->m_Cursor < 0)
        return -1;
    return m_Owner->ChannelPresent((unsigned int)mask) ? 0 : -8;
}

int DACOM_API CFVMeshPartMesh::UnlockFaceGroupChannels()
{
    return m_Owner->m_Cursor >= 0 ? 0 : -1;
}

// The VMeshFillChannelRecord record over the part's vertex range -> *a pointer, *b stride,
// *c element size, *d vertex count.
// Retail: 0x06c30c60
int DACOM_API CFVMeshPartMesh::GetFaceGroupData(int channel, void** a, void** b, void** c, void** d)
{
    if (m_Owner->m_Cursor < 0)
        return -1;
    const unsigned int channelID = (unsigned int)channel;
    if (!m_Owner->ChannelPresent(channelID))
        return -1;
    VmeshChannelRecord record;
    VMeshFillChannelRecord(m_Owner->m_Data->Header, m_Owner->m_Ref->VertexStart, m_Owner->m_Ref->VertexCount,
                           channelID, &record);
    *a = record.Pointer;
    *b = (void*)((intptr_t)record.Stride);
    *d = (void*)((intptr_t)record.VertexCount);
    *c = (void*)((intptr_t)record.ElemBytes);
    return 0;
}

// Retail: 0x06c30ce0
int DACOM_API CFVMeshPartMesh::SetFaceGroupData(int /*Channel*/, void* /*A*/, void* /*B*/, void* /*C*/,
                                     void* /*D*/)
{
    FdumpAt(FDUMP_NOTICE, g_FileVMPartArch, 0x13F,
            "VMPartArch set_facegroup_data: not implemented");
    return (int)0xFFFFFFF9;
}

// *b = the selected facegroup's IndexCount; *a = header + 0x10 + 12 * FaceGroups
// + 6 * (FacegroupStart + m_Cursor). As in the original, the facegroup index is scaled by
// 6 bytes here.
// Retail: 0x06c30d90
int DACOM_API CFVMeshPartMesh::GetFaceGroupIndices(int /*Channel*/, void** a, void** b)
{
    if (m_Owner->m_Cursor < 0)
        return -1;
    const unsigned int groupIndex =
        m_Owner->m_Ref->FacegroupStart + (unsigned int)m_Owner->m_Cursor;
    const VmeshDataHeader* header = m_Owner->m_Data->Header;
    *b = (void*)((uintptr_t)(m_Owner->Facegroups()[groupIndex].IndexCount));
    const unsigned int scaled =
        m_Owner->m_Ref->FacegroupStart + (unsigned int)header->FaceGroups * 2 +
        (unsigned int)m_Owner->m_Cursor;
    *a = (unsigned char*)((const unsigned char*)header) + 0x10 +
         scaled * 6;
    return 0;
}

// Retail: 0x06c30df0
int DACOM_API CFVMeshPartMesh::SetFaceGroupIndices(int /*Channel*/, void* /*Src*/, int /*Count*/)
{
    FdumpAt(FDUMP_NOTICE, g_FileVMPartArch, 0x188,
            "VMPartArch set_facegroup_indices: not implemented");
    return (int)0xFFFFFFF9;
}

// Selector 1 only -> the selected facegroup's IndexCount.
// Retail: 0x06c30d10
int DACOM_API CFVMeshPartMesh::GetFaceGroupIndexCount(int selector, void** out)
{
    if (m_Owner->m_Cursor < 0)
        return -1;
    if (selector != 1)
        return -1;
    const unsigned int groupIndex =
        m_Owner->m_Ref->FacegroupStart + (unsigned int)m_Owner->m_Cursor;
    *out = (void*)((uintptr_t)(m_Owner->Facegroups()[groupIndex].IndexCount));
    return 0;
}

// Retail: 0x06c30d60
int DACOM_API CFVMeshPartMesh::SetFaceGroupIndexCount(int /*Selector*/, int /*Count*/)
{
    FdumpAt(FDUMP_NOTICE, g_FileVMPartArch, 0x165,
            "VMPartArch set_facegroup_indices_count: not implemented");
    return (int)0xFFFFFFF9;
}

// Retail: 0x06c30e20
int DACOM_API CFVMeshPartMesh::AddFaceGroupChannels(unsigned long /*Flags*/)
{
    FdumpAt(FDUMP_NOTICE, g_FileVMPartArch, 0x18F,
            "VMPartArch add_elements: not implemented");
    return (int)0xFFFFFFF9;
}

// Retail: 0x06c30e50
int DACOM_API CFVMeshPartMesh::RemoveFaceGroupChannels(unsigned long /*Flags*/)
{
    FdumpAt(FDUMP_NOTICE, g_FileVMPartArch, 0x196,
            "VMPartArch remove_elements: not implemented");
    return (int)0xFFFFFFF9;
}

// ---------------------------------------------------------------------------------------
// IMatHookUp face.
// ---------------------------------------------------------------------------------------

// Retail: 0x06c31e10
Genresult DACOM_API CFVMeshPartHook::QueryInterface(const char* iid, void** out)
{
    return m_Owner->QueryInterface(iid, out);
}

// Retail: 0x06c27690
unsigned long DACOM_API CFVMeshPartHook::AddRef()
{
    return m_Owner->AddRef();
}

unsigned long DACOM_API CFVMeshPartHook::Release()
{
    return m_Owner->Release();
}

// Retail: 0x06c317b0
int DACOM_API CFVMeshPartHook::HookUpMaterials()
{
    return m_Owner->HookUp();
}

// ---------------------------------------------------------------------------------------
// IRenderableMesh face.
// ---------------------------------------------------------------------------------------

// Retail: 0x06c31e20
Genresult DACOM_API CFVMeshPartRenderable::QueryInterface(const char* iid, void** out)
{
    return m_Owner->QueryInterface(iid, out);
}

// Retail: 0x06c31e30
unsigned long DACOM_API CFVMeshPartRenderable::AddRef()
{
    return m_Owner->AddRef();
}

unsigned long DACOM_API CFVMeshPartRenderable::Release()
{
    return m_Owner->Release();
}

// VmeshRef::VertexCount.
// Retail: 0x06c30e80
int DACOM_API CFVMeshPartRenderable::GetVertexCount(int* out)
{
    *out = m_Owner->m_Ref->VertexCount;
    return 0;
}

int DACOM_API CFVMeshPartRenderable::CopyVertexData(void* dest, unsigned int fvf, unsigned int startVertex, unsigned int vertexCount)
{
    IVertexBufferManager* manager = nullptr;
    int result = -1;
    if (g_Pipeline->QueryInterface(Iids::g_VertexBufferManager,
                                   (void**)(&manager)) >= 0)
        result = manager->CopyVertexData(dest, fvf, &m_Owner->m_VertexDesc, startVertex, vertexCount);
    if (manager != nullptr)
        manager->Release();
    return result;
}

// VmeshRef::IndexCount.
// Retail: 0x06c30f70
int DACOM_API CFVMeshPartRenderable::GetIndexCount(int* out)
{
    *out = m_Owner->m_Ref->IndexCount;
    return 0;
}

// Copies from header + 0x10 + 6 * (FacegroupStart + 2 * FaceGroups). As in the original,
// the facegroup index is scaled by 6 bytes, as in GetFaceGroupIndices, instead of using
// IndexStart * 2.
// Retail: 0x06c30f10
int DACOM_API CFVMeshPartRenderable::CopyIndices(unsigned short** dest, int count)
{
    const unsigned int expected = m_Owner->m_Ref->IndexCount;
    if ((unsigned int)count != expected)
        return -1;
    if (m_Owner->m_Data == nullptr)
    {
        ReportMissingMeshData(m_Owner->m_Ref);
        return -1;
    }
    const VmeshDataHeader* header = m_Owner->m_Data->Header;
    const unsigned int scaled =
        m_Owner->m_Ref->FacegroupStart + (unsigned int)header->FaceGroups * 2;
    const unsigned char* source = (const unsigned char*)header + 0x10 + scaled * 6;
    std::memcpy(*dest, source, (size_t)expected * 2);
    return 0;
}
