// The VMesh part archetype (IVMeshPart: claim, hook-up to materials, prepare, draw).
//
// The classes are declared in FVMeshPart.h; the VMesh render plugin that creates and draws the part
// is in FVMeshPlugin.cpp.
//
// Retail: RendComp.dll, Src\RendComp\VMesh\VMPartArch.cpp (06c308c0..06c31e35).

#include "FVMeshPart.h"
#include "RendCompInternal.h"
#include "Render/ICamera.h"
#include "Shading/Shading.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

// FUN_06c30920: vtables, Data 0, UseCount 0, Cursor -1, Ref 0, then the no-op FUN_06c2f5e0.
// The vertex descriptor is left as allocated.
CFVMeshPart::CFVMeshPart()
    : m_Cursor(-1)
    , m_UseCount(0)
    , m_Data(nullptr)
    , m_Ref(nullptr)
{
    m_Mesh.m_Owner = this;
    m_Hook.m_Owner = this;
    m_Renderable.m_Owner = this;
}

CFVMeshPart::~CFVMeshPart()
{
    m_Mesh.CloseFaceGroup();
    if (m_Data != nullptr)
    {
        for (unsigned int index = 0; index < m_Ref->facegroupCount; ++index)
        {
            IMaterial** slot = &m_Data->m_Materials[m_Ref->facegroupStart + index];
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

// LAB_06c31d10: exact compares, no AddRef. "1.11_IVMeshLibrary" -> this; IMesh -> +4;
// IMatHookUp -> +8; IRenderableMesh -> +0xC; IDAComponent -> +4. A miss returns -1 and leaves
// Out alone. (Retail also writes 0 and returns 0 for a null this, which C++ cannot reach.)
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

// FUN_06c2b100: the part is not reference counted.
unsigned long DACOM_API CFVMeshPart::AddRef()
{
    return 1;
}

unsigned long DACOM_API CFVMeshPart::Release()
{
    return 1;
}

// FUN_06c30900.
VmeshRef* DACOM_API CFVMeshPart::GetRef()
{
    return m_Ref;
}

// FUN_06c30910.
VmeshDataHeader* DACOM_API CFVMeshPart::GetHeader()
{
    if (m_Data == nullptr)
        return nullptr;
    return m_Data->m_Header;
}

const VmeshFacegroup* CFVMeshPart::Facegroups() const
{
    return reinterpret_cast<const VmeshFacegroup*>(
        m_Data->m_Header + 1);
}

// FUN_06c31160: the channel test on the VMeshData header FVF.
bool CFVMeshPart::ChannelPresent(unsigned int channelID) const
{
    return VMeshChannelPresent(m_Data->m_Header->fvf, channelID);
}

// FUN_06c31110: sum of IndexCount / 3 (signed division) over the part's facegroups.
int CFVMeshPart::TriangleCount() const
{
    int total = 0;
    const VmeshFacegroup* facegroup = Facegroups() + m_Ref->facegroupStart;
    for (int remaining = m_Ref->facegroupCount; remaining > 0; --remaining)
    {
        total += (int)facegroup->indexCount / 3;
        facegroup += 1;
    }
    return total;
}

int CFVMeshPart::Claim(IFileSystem* file)
{
    FileSystemDesc desc;
    std::memset(&desc, 0, sizeof(desc));
    desc.m_ComponentName = "FileSystem";
    desc.m_Access = GENERIC_READ;
    desc.m_ShareMode = FILE_SHARE_READ;
    desc.m_Creation = OPEN_EXISTING;
    desc.m_Flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN;
    desc.m_Path = "VMeshRef";
    desc.m_Size = offsetof(FileSystemDesc, m_MemBuffer);
    desc.m_FindHandle = 0xFFFFFFFF;
    const int handle = file->OpenByDesc(&desc);
    if (handle != -1)
    {
        const unsigned long size = file->GetSize((unsigned long)handle, 0);
        VmeshRef* buffer = reinterpret_cast<VmeshRef*>(new unsigned char[(size / sizeof(VmeshRef)) * sizeof(VmeshRef)]);
        unsigned long readCount = 0;
        if (file->Read((unsigned long)handle, buffer, size, &readCount, 0) != 0)
            m_Ref = buffer;
        else
            delete[] (const unsigned char*)buffer;
        file->CloseFile((unsigned long)handle);
    }
    m_Hook.HookUpMaterials();
    return 0;
}

int CFVMeshPart::HookUp()
{
    unsigned char failed = 0;
    if (m_Data == nullptr)
    {
        VmeshKey key;
        key.name = nullptr;
        key.crc = m_Ref->crc;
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
        VMeshBuildVertexDesc(m_Data->m_Header, m_Ref->vertexStart, m_Ref->vertexCount, &m_VertexDesc);
    }
    if (g_MaterialLibrary == nullptr)
        return -1;

    IMaterialLibrary* library = g_MaterialLibrary;
    for (unsigned int index = 0; index < m_Ref->facegroupCount; ++index)
    {
        const unsigned int groupIndex = m_Ref->facegroupStart + index;
        const VmeshFacegroup* facegroup = Facegroups() + groupIndex;
        IMaterial** slot = &m_Data->m_Materials[groupIndex];
        IMaterial* previous = *slot;
        const unsigned long crc = facegroup->materialCRC;
        bool found = false;
        if (crc != 0)
        {
            unsigned long query[2];
            query[0] = 0;
            query[1] = crc;
            found = library->FindMaterialByCRC(query, slot) >= 0;
        }
        if (found)
        {
            if (previous != nullptr)
                previous->Release();
        }
        else
        {
            char message[0x2000];
            std::sprintf(message, " VMESH: couldnt find material %u", facegroup->materialCRC);
            RendCompFdumpAt(FDUMP_NOTICE, g_FileVMPartArch, 0x2B9, message);
            *slot = previous;
            failed = 1;
        }
    }
    if (failed != 0)
        return (int)0xFFFFFFF8;
    return 0;
}

// FUN_06c31950 (thiscall, RET 8) -> AL. The group's VB must select (FUN_06c2d4a0); the
// listing gets {VB, FVF, base vertex + VMeshRef.vertexStart}; the IB is made current with
// that base vertex (FUN_06c2d5a0) and the scratch gets {IB, start index + IndexStart}.
bool DACOM_API CFVMeshPart::Prepare(VBListing* listingArg, IBScratch* scratchArg)
{
    VBListing* listing = listingArg;
    IBScratch* scratch = scratchArg;
    int result = -1;
    if (m_Data == nullptr || m_Data->m_Group == nullptr)
        return result >= 0;
    VmeshGroup* group = m_Data->m_Group;
    if (group->EnsureVB() < 0)
        return false;
    listing->vertexBuffer = m_Data->m_VertexBuffer;
    listing->fvf = m_Data->m_Fvf;
    listing->baseVertex = m_Data->m_BaseVertex;
    listing->baseVertex += m_Ref->vertexStart;
    result = group->EnsureIB(listing->baseVertex);
    if (result >= 0)
    {
        scratch->indexBuffer = m_Data->m_IndexBuffer;
        scratch->bias = m_Data->m_StartIndex;
        scratch->bias += m_Ref->indexStart;
    }
    return result >= 0;
}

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

    const VmeshDataHeader* header = m_Data->m_Header;
    VBListing listing;
    IBScratch scratch;
    MaterialSubmitContext context;
    context.inst = inst;
    context.world = world;
    context.view = view;
    context.sourceVertices = &m_VertexDesc;
    context.indices = (unsigned short*)(
        (unsigned char*)((const unsigned char*)header) + 0x10 +
        (unsigned long)header->faceGroups * 0xC +
        (unsigned long)m_Ref->indexStart * 2);
    context.vbListing = &listing;
    context.ibScratch = &scratch;
    context.materialContext = 0;

    unsigned long indexStart = 0;
    const unsigned int facegroupCount = m_Ref->facegroupCount;
    for (unsigned int index = 0; index < facegroupCount; ++index)
    {
        const unsigned int groupIndex = m_Ref->facegroupStart + index;
        const VmeshFacegroup* facegroup = Facegroups() + groupIndex;
        IMaterial* material = m_Data->m_Materials[groupIndex];
        context.replacedMaterial = nullptr;
        if (override != nullptr)
        {
            context.replacedMaterial = material;
            material = override;
        }
        if (material != nullptr)
        {
            if (!Prepare(&listing, &scratch))
                return false;
            material->Bind(&context);
            const unsigned short vertexCount =
                (unsigned short)(facegroup->vertexEnd - facegroup->vertexBegin + 1);
            material->Submit(&context, header->primitiveType, facegroup->vertexBegin, vertexCount,
                             indexStart, facegroup->indexCount, flags);
            material->Teardown(&context);
        }
        indexStart += facegroup->indexCount;
    }
    return true;
}

// ---------------------------------------------------------------------------------------
// IMesh face. Every body reaches the part through Owner (retail: this - 4).
// ---------------------------------------------------------------------------------------

// LAB_06c31e00: this-adjust thunk to LAB_06c31d10.
Genresult DACOM_API CFVMeshPartMesh::QueryInterface(const char* iid, void** out)
{
    return m_Owner->QueryInterface(iid, out);
}

// LAB_06c27670 -> FUN_06c2b100.
unsigned long DACOM_API CFVMeshPartMesh::AddRef()
{
    return m_Owner->AddRef();
}

unsigned long DACOM_API CFVMeshPartMesh::Release()
{
    return m_Owner->Release();
}

// FUN_06c2f5e0 (slots 3 and 4).
int DACOM_API CFVMeshPartMesh::ResetMesh()
{
    return 0;
}

int DACOM_API CFVMeshPartMesh::NoOp()
{
    return 0;
}

// LAB_06c2c2d0.
int DACOM_API CFVMeshPartMesh::RefreshMaterials(unsigned long /*Flags*/)
{
    return 0;
}

// LAB_06c22650.
int DACOM_API CFVMeshPartMesh::RejectOperation(void* /*A*/)
{
    return -1;
}

// LAB_06c22660.
int DACOM_API CFVMeshPartMesh::RejectOperation()
{
    return -1;
}

// LAB_06c30a00: facegroup count of the part.
int DACOM_API CFVMeshPartMesh::GetFaceGroupCount(int* out)
{
    *out = m_Owner->m_Ref->facegroupCount;
    return 0;
}

// LAB_06c30a20: select a facegroup; a selection already open, or an index past the part's
// count (unsigned), -> -1.
int DACOM_API CFVMeshPartMesh::OpenFaceGroup(int index, int /*Mode*/)
{
    if (m_Owner->m_Cursor >= 0)
        return -1;
    if ((unsigned int)index >= m_Owner->m_Ref->facegroupCount)
        return -1;
    m_Owner->m_Cursor = index;
    return 0;
}

// LAB_06c30a50: close the selection through the own vtable's slots 19 and 21.
int DACOM_API CFVMeshPartMesh::CloseFaceGroup()
{
    if (m_Owner->m_Cursor < 0)
        return -1;
    CloseFaceGroupChannels();
    UnlockFaceGroupChannels();
    m_Owner->m_Cursor = -1;
    return 0;
}

// LAB_06c30a80.
int DACOM_API CFVMeshPartMesh::AddFaceGroup(void* /*A*/)
{
    RendCompFdumpAt(FDUMP_NOTICE, g_FileVMPartArch, 0x9E,
                    "VMPartArch add_facegroup: not implemented");
    return (int)0xFFFFFFF9;
}

// LAB_06c30ab0.
int DACOM_API CFVMeshPartMesh::RemoveFaceGroup(int /*Index*/)
{
    RendCompFdumpAt(FDUMP_NOTICE, g_FileVMPartArch, 0xA5,
                    "VMPartArch remove_facegroup: not implemented");
    return (int)0xFFFFFFF9;
}

// LAB_06c30ae0: the dword at VMeshData header +4.
int DACOM_API CFVMeshPartMesh::GetFaceGroupPrimitiveType(unsigned int* out)
{
    if (m_Owner->m_Cursor < 0)
        return -1;
    *out = m_Owner->m_Data->m_Header->primitiveType;
    return 0;
}

// LAB_06c30b10: the selected facegroup's material, AddRef'd when present.
int DACOM_API CFVMeshPartMesh::GetFaceGroupMaterial(IMaterial** out)
{
    if (m_Owner->m_Cursor < 0)
        return -1;
    IMaterial* material =
        m_Owner->m_Data->m_Materials[m_Owner->m_Ref->facegroupStart + (unsigned int)m_Owner->m_Cursor];
    *out = material;
    if (material != nullptr)
    {
        material->AddRef();
        return 0;
    }
    *out = nullptr;
    return 0;
}

// LAB_06c30b60.
int DACOM_API CFVMeshPartMesh::SetFaceGroupMaterial(IMaterial* /*Material*/)
{
    RendCompFdumpAt(FDUMP_NOTICE, g_FileVMPartArch, 0xD2,
                    "VMPartArch set_facegroup_material: not implemented");
    return (int)0xFFFFFFF9;
}

// LAB_06c30b90.
int DACOM_API CFVMeshPartMesh::GetFaceGroupMaterialContext(void** /*Out*/)
{
    if (m_Owner->m_Cursor < 0)
        return -1;
    RendCompFdumpAt(FDUMP_NOTICE, g_FileVMPartArch, 0xE0,
                    "VMPartArch get_facegroup_material_context: not implemented");
    return (int)0xFFFFFFF9;
}

// LAB_06c30bd0.
int DACOM_API CFVMeshPartMesh::SetFaceGroupMaterialContext(void* /*A*/)
{
    if (m_Owner->m_Cursor < 0)
        return -1;
    RendCompFdumpAt(FDUMP_NOTICE, g_FileVMPartArch, 0xEE,
                    "VMPartArch set_facegroup_material_context: not implemented");
    return (int)0xFFFFFFF9;
}

// LAB_06c30c10 (slots 18 and 20): channel present -> 0, absent -> -8.
int DACOM_API CFVMeshPartMesh::OpenFaceGroupChannels(unsigned long flags)
{
    if (m_Owner->m_Cursor < 0)
        return -1;
    return m_Owner->ChannelPresent((unsigned int)flags) ? 0 : -8;
}

// LAB_06c30c40 (slots 19 and 21).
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

// LAB_06c30c60: FUN_06c31500 record over the part's vertex range -> *A pointer, *B stride,
// *C element size, *D vertex count.
int DACOM_API CFVMeshPartMesh::GetFaceGroupData(int channel, void** a, void** b, void** c, void** d)
{
    if (m_Owner->m_Cursor < 0)
        return -1;
    const unsigned int channelID = (unsigned int)channel;
    if (!m_Owner->ChannelPresent(channelID))
        return -1;
    VmeshChannelRecord record;
    VMeshFillChannelRecord(m_Owner->m_Data->m_Header, m_Owner->m_Ref->vertexStart, m_Owner->m_Ref->vertexCount,
                           channelID, &record);
    *a = record.pointer;
    *b = (void*)((intptr_t)record.stride);
    *d = (void*)((intptr_t)record.vertexCount);
    *c = (void*)((intptr_t)record.elemBytes);
    return 0;
}

// LAB_06c30ce0.
int DACOM_API CFVMeshPartMesh::SetFaceGroupData(int /*Channel*/, void* /*A*/, void* /*B*/, void* /*C*/,
                                     void* /*D*/)
{
    RendCompFdumpAt(FDUMP_NOTICE, g_FileVMPartArch, 0x13F,
                    "VMPartArch set_facegroup_data: not implemented");
    return (int)0xFFFFFFF9;
}

// LAB_06c30d90: *B = the selected facegroup's IndexCount; *A = header + 0x10 + 12 * FaceGroups
// + 6 * (facegroupStart + Cursor) -- retail scales the facegroup index by 6 bytes here.
int DACOM_API CFVMeshPartMesh::GetFaceGroupIndices(int /*Channel*/, void** a, void** b)
{
    if (m_Owner->m_Cursor < 0)
        return -1;
    const unsigned int groupIndex =
        m_Owner->m_Ref->facegroupStart + (unsigned int)m_Owner->m_Cursor;
    const VmeshDataHeader* header = m_Owner->m_Data->m_Header;
    *b = (void*)((uintptr_t)(m_Owner->Facegroups()[groupIndex].indexCount));
    const unsigned int scaled =
        m_Owner->m_Ref->facegroupStart + (unsigned int)header->faceGroups * 2 +
        (unsigned int)m_Owner->m_Cursor;
    *a = (unsigned char*)((const unsigned char*)header) + 0x10 +
         scaled * 6;
    return 0;
}

// LAB_06c30df0.
int DACOM_API CFVMeshPartMesh::SetFaceGroupIndices(int /*Channel*/, void* /*Src*/, int /*Count*/)
{
    RendCompFdumpAt(FDUMP_NOTICE, g_FileVMPartArch, 0x188,
                    "VMPartArch set_facegroup_indices: not implemented");
    return (int)0xFFFFFFF9;
}

// LAB_06c30d10: selector 1 only -> the selected facegroup's IndexCount.
int DACOM_API CFVMeshPartMesh::GetFaceGroupIndexCount(int selector, void** out)
{
    if (m_Owner->m_Cursor < 0)
        return -1;
    if (selector != 1)
        return -1;
    const unsigned int groupIndex =
        m_Owner->m_Ref->facegroupStart + (unsigned int)m_Owner->m_Cursor;
    *out = (void*)((uintptr_t)(m_Owner->Facegroups()[groupIndex].indexCount));
    return 0;
}

// LAB_06c30d60.
int DACOM_API CFVMeshPartMesh::SetFaceGroupIndexCount(int /*Selector*/, int /*Count*/)
{
    RendCompFdumpAt(FDUMP_NOTICE, g_FileVMPartArch, 0x165,
                    "VMPartArch set_facegroup_indices_count: not implemented");
    return (int)0xFFFFFFF9;
}

// LAB_06c30e20.
int DACOM_API CFVMeshPartMesh::AddFaceGroupChannels(unsigned long /*Flags*/)
{
    RendCompFdumpAt(FDUMP_NOTICE, g_FileVMPartArch, 0x18F,
                    "VMPartArch add_elements: not implemented");
    return (int)0xFFFFFFF9;
}

// LAB_06c30e50.
int DACOM_API CFVMeshPartMesh::RemoveFaceGroupChannels(unsigned long /*Flags*/)
{
    RendCompFdumpAt(FDUMP_NOTICE, g_FileVMPartArch, 0x196,
                    "VMPartArch remove_elements: not implemented");
    return (int)0xFFFFFFF9;
}

// ---------------------------------------------------------------------------------------
// IMatHookUp face.
// ---------------------------------------------------------------------------------------

// LAB_06c31e10: this-adjust thunk to LAB_06c31d10.
Genresult DACOM_API CFVMeshPartHook::QueryInterface(const char* iid, void** out)
{
    return m_Owner->QueryInterface(iid, out);
}

// LAB_06c27690 -> FUN_06c2b100.
unsigned long DACOM_API CFVMeshPartHook::AddRef()
{
    return m_Owner->AddRef();
}

unsigned long DACOM_API CFVMeshPartHook::Release()
{
    return m_Owner->Release();
}

// LAB_06c317b0.
int DACOM_API CFVMeshPartHook::HookUpMaterials()
{
    return m_Owner->HookUp();
}

// ---------------------------------------------------------------------------------------
// IRenderableMesh face.
// ---------------------------------------------------------------------------------------

// LAB_06c31e20: this-adjust thunk to LAB_06c31d10.
Genresult DACOM_API CFVMeshPartRenderable::QueryInterface(const char* iid, void** out)
{
    return m_Owner->QueryInterface(iid, out);
}

// LAB_06c31e30 -> FUN_06c2b100.
unsigned long DACOM_API CFVMeshPartRenderable::AddRef()
{
    return m_Owner->AddRef();
}

unsigned long DACOM_API CFVMeshPartRenderable::Release()
{
    return m_Owner->Release();
}

// LAB_06c30e80: VMeshRef.VertexCount.
int DACOM_API CFVMeshPartRenderable::GetVertexCount(int* out)
{
    *out = m_Owner->m_Ref->vertexCount;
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

// LAB_06c30f70: VMeshRef +0x0E.
int DACOM_API CFVMeshPartRenderable::GetIndexCount(int* out)
{
    *out = m_Owner->m_Ref->indexCount;
    return 0;
}

// LAB_06c30f10: copies from header + 0x10 + 6 * (facegroupStart + 2 * FaceGroups). Retail
// scales the facegroup index by 6 bytes, as in GetFaceGroupIndices, not IndexStart * 2.
int DACOM_API CFVMeshPartRenderable::CopyIndices(unsigned short** dest, int count)
{
    const unsigned int expected = m_Owner->m_Ref->indexCount;
    if ((unsigned int)count != expected)
        return -1;
    const VmeshDataHeader* header = m_Owner->m_Data->m_Header;
    const unsigned int scaled =
        m_Owner->m_Ref->facegroupStart + (unsigned int)header->faceGroups * 2;
    const unsigned char* source = (const unsigned char*)header + 0x10 + scaled * 6;
    std::memcpy(*dest, source, (size_t)expected * 2);
    return 0;
}
