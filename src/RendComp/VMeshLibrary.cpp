// The g_VMeshLibrary component (IVMeshLibrary): loads VMeshData for the caller and packs them
// into shared vertex/index buffer groups (VmeshGroup) that are created on demand.
//
// Retail: RendComp.dll, Src\RendComp\VMesh\g_VMeshLibrary.cpp.

#include "RendComp.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <list>
#include <map>
#include <new>

// ---------------------------------------------------------------------------------------
// Shared vertex/index buffer group (0x28).
// ---------------------------------------------------------------------------------------

// FUN_06c2d480: DestroyVB(&group->VertexBuffer).
void VmeshGroup::DestroyVB()
{
    g_VertexBuffer->DestroyVB(&m_VertexBuffer);
}

// FUN_06c2d490: DestroyIB(&group->IndexBuffer).
void VmeshGroup::DestroyIB()
{
    g_IndexBuffer->DestroyIB(&m_IndexBuffer);
}

// FUN_06c2d460: Fvf = 0, then both buffers.
void VmeshGroup::ReleaseBuffers()
{
    m_Fvf = 0;
    DestroyVB();
    DestroyIB();
}

// FUN_06c2d330 (thiscall on the group). Already a member -> true. The first member
// fixes the FVF; a different FVF -> false. Totals grow before the old group lets go.
bool VmeshGroup::Add(VmeshData* data)
{
    if (data->m_Group == this)
        return true;
    const VmeshDataHeader* header = data->m_Header;
    if (m_Fvf == 0)
        m_Fvf = header->fvf;
    const bool sameFvf = m_Fvf == header->fvf;
    if (!sameFvf)
        return sameFvf;
    m_VertexTotal += header->vertices;
    m_IndexTotal += header->indices;
    if (data->m_Group != nullptr)
        VMeshGroupRemove(data->m_Group, data);
    data->m_Group = this;
    VmeshData* last = this->m_Last;
    this->m_Last = data;
    if (last == nullptr)
        m_First = data;
    else
        last->m_Next = data;
    data->m_Prev = last;
    data->m_Next = nullptr;
    m_Count += 1;
    return sameFvf;
}

int VMeshGroupRemove(VmeshGroup* group, VmeshData* data)
{
    int result = -1;
    if (data->m_Group != group)
        return result;
    const VmeshDataHeader* header = data->m_Header;
    group->m_VertexTotal -= header->vertices;
    group->m_IndexTotal -= header->indices;
    VmeshData* node = nullptr;
    while (true)
    {
        if (node == nullptr)
            node = group->m_First;
        else
            node = node->m_Next;
        if (node == nullptr)
            break;
        if (node != data)
            continue;
        node->m_Group = nullptr;
        if (node->m_Prev == nullptr)
            group->m_First = node->m_Next;
        else
            node->m_Prev->m_Next = node->m_Next;
        if (node->m_Next == nullptr)
            group->m_Last = node->m_Prev;
        else
            node->m_Next->m_Prev = node->m_Prev;
        group->m_Count -= 1;
        const int count = group->m_Count;
        if (count == 0)
        {
            group->ReleaseBuffers();
            delete group;
        }
        result = count;
    }
    return result;
}

// FUN_06c2d4a0 (ECX = group). A VB that still selects is kept. Otherwise it is rebuilt for
// m_VertexTotal vertices and every member copies its vertices in at a running base; a failed
// copy stops the walk. Returns the final select_vb result (or the create failure).
int VmeshGroup::EnsureVB()
{
    int result = g_VertexBuffer->SelectVB(m_VertexBuffer);
    if (result >= 0)
        return result;
    g_VertexBuffer->DestroyVB(&m_VertexBuffer);
    result = g_VertexBuffer->CreateVB(m_Fvf, m_VertexTotal,
                                      (unsigned int**)(&m_VertexBuffer), 0);
    if (result < 0)
        return result;
    unsigned int lockOffset = 0;
    void* lockBits = nullptr;
    if (g_VertexBuffer->LockVB(m_VertexBuffer, &lockOffset, &lockBits, m_VertexTotal) >= 0)
    {
        unsigned long base = 0;
        VmeshData* data = nullptr;
        while (true)
        {
            if (data == nullptr)
                data = m_First;
            else
                data = data->m_Next;
            if (data == nullptr)
                break;
            RpVertexSrcDesc desc;
            VMeshBuildVertexDesc(data->m_Header, 0, data->m_Header->vertices, &desc);
            unsigned int outBase = base;
            if (g_VertexBuffer->CopyVertices(m_VertexBuffer, &outBase, &desc, 0,
                                             desc.srcCount) < 0)
                break;
            data->m_VertexBuffer = m_VertexBuffer;
            data->m_Fvf = m_Fvf;
            data->m_BaseVertex = outBase;
            base += data->m_Header->vertices;
        }
        g_VertexBuffer->UnlockVB(m_VertexBuffer);
    }
    return g_VertexBuffer->SelectVB(m_VertexBuffer);
}

int VmeshGroup::EnsureIB(unsigned long baseVertex)
{
    int result = g_IndexBuffer->SelectIB(m_IndexBuffer, baseVertex, 0, 0);
    if (result >= 0)
        return result;
    g_IndexBuffer->DestroyIB(&m_IndexBuffer);
    result = g_IndexBuffer->CreateIB(m_IndexTotal,
                                     (unsigned int**)(&m_IndexBuffer), 0);
    if (result < 0)
        return result;
    unsigned int lockOffset = 0;
    void* lockBits = nullptr;
    if (g_IndexBuffer->LockIB(m_IndexBuffer, &lockOffset, &lockBits, m_IndexTotal) >= 0)
    {
        unsigned short* dest = (unsigned short*)lockBits;
        unsigned long start = 0;
        VmeshData* data = nullptr;
        while (true)
        {
            if (data == nullptr)
                data = m_First;
            else
                data = data->m_Next;
            if (data == nullptr)
                break;
            const VmeshDataHeader* header = data->m_Header;
            const VmeshFacegroup* facegroups = reinterpret_cast<const VmeshFacegroup*>(
                header + 1);
            const unsigned short* source = (const unsigned short*)(
                facegroups + header->faceGroups);
            if ((header->flags & 1) != 0)
            {
                for (int groupIndex = 0; groupIndex < (int)header->faceGroups;
                     ++groupIndex)
                {
                    const VmeshFacegroup* facegroup = &facegroups[groupIndex];
                    for (int index = 0; index < (int)facegroup->indexCount; ++index)
                    {
                        *dest = (unsigned short)(facegroup->vertexBegin + *source);
                        dest += 1;
                        source += 1;
                    }
                }
            }
            else
            {
                std::memcpy(dest, source, (size_t)header->indices * 2);
                dest += header->indices;
            }
            data->m_IndexBuffer = m_IndexBuffer;
            data->m_StartIndex = start;
            start += header->indices;
        }
        g_IndexBuffer->UnlockIB(m_IndexBuffer);
    }
    return g_IndexBuffer->SelectIB(m_IndexBuffer, baseVertex, 0, 0);
}

// ---------------------------------------------------------------------------------------
// g_VMeshLibrary aggregate (0x18).
// ---------------------------------------------------------------------------------------

// The handle Load returns: retail news a 0xC VC6 std::list<smart ptr to VMeshData>
// (FUN_06c2f2b0 head, FUN_06c2f250 push_back with AddRef, FUN_06c2f2e0 / FUN_06c2f230 erase
// with Release, FUN_06c2f330 iterator step).
typedef std::list<VmeshData*> VmeshDataList;

class CFVMeshLibrary : public IAggregateComponent, public IVMeshLibrary
{
public:
    // +0xC: non-delegating unknown (vtable PTR_LAB_06c364f8).
    struct CInner : public IDAComponent
    {
        unsigned long m_RefCount; // +0x10
        CFVMeshLibrary* m_Owner;   // +0x14

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override;
        unsigned long DACOM_API Release() override;
    };

    IDAComponent* m_Outer;        // +0x08 AGGDESC+8, or &Inner when not aggregated
    CInner m_Inner;

    // LAB_06c2f430 / 440 / 450 (and the -4 thunks 06c2f460 / 470 / 480 for the IVMeshLibrary
    // face): everything goes to the controlling unknown.
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override
    {
        return m_Outer->QueryInterface(iid, out);
    }

    unsigned long DACOM_API AddRef() override
    {
        return m_Outer->AddRef();
    }

    unsigned long DACOM_API Release() override
    {
        return m_Outer->Release();
    }

    // FUN_06c2f5e0.
    Genresult DACOM_API Initialize() override
    {
        return 0;
    }

    void* DACOM_API Load(IFileSystem* file, int lodFilter) override;
    void DACOM_API Unload(void* handle) override;
};

// LAB_06c2f340: table {"1.11_IVMeshLibrary", 4}, {"1.11_IAggregateComponent", 0}; a hit hands
// out owner + offset AddRef'd through that face; a miss writes 0 and returns -3.
Genresult DACOM_API CFVMeshLibrary::CInner::QueryInterface(const char* iid, void** out)
{
    IDAComponent* face = nullptr;
    if (std::strcmp(Iids::g_VMeshLibrary, iid) == 0)
        face = static_cast<IVMeshLibrary*>(m_Owner);
    else if (std::strcmp(Iids::g_AggregateComponent, iid) == 0)
        face = static_cast<IAggregateComponent*>(m_Owner);
    if (face == nullptr)
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    face->AddRef();
    *out = face;
    return GR_OK;
}

// LAB_06c306b0.
unsigned long DACOM_API CFVMeshLibrary::CInner::AddRef()
{
    m_RefCount += 1;
    return m_RefCount;
}

// LAB_06c2f400: decrement when above 0; at 0 pin the count at 1 and free the owner (the
// object has no destructor), return 0.
unsigned long DACOM_API CFVMeshLibrary::CInner::Release()
{
    if (m_RefCount > 0)
        m_RefCount -= 1;
    if (m_RefCount != 0)
        return m_RefCount;
    m_RefCount = 1;
    delete m_Owner;
    return 0;
}

void* DACOM_API CFVMeshLibrary::Load(IFileSystem* fileArg, int lodFilter)
{
    IFileSystem* file = fileArg;
    VmeshDataList* list = nullptr;
    VmeshGroup* group = nullptr;
    if (file->OpenNode("VMeshLibrary") == 0)
        return list;

    WIN32_FIND_DATAA findData;
    const int find = file->FindFirst("*.*", &findData);
    if (find != -1)
    {
        IFileSystem* child = nullptr;
        do
        {
            if ((findData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 || findData.cFileName[0] == '.')
                continue;
            FileSystemDesc desc;
            std::memset(&desc, 0, sizeof(desc));
            desc.m_ComponentName = "FileSystem";
            child = nullptr;
            desc.m_Access = GENERIC_READ;
            desc.m_ShareMode = FILE_SHARE_READ;
            desc.m_Creation = OPEN_EXISTING;
            desc.m_Flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN;
            desc.m_Path = findData.cFileName;
            desc.m_Size = offsetof(FileSystemDesc, m_MemBuffer);
            desc.m_FindHandle = (unsigned long)find;
            if (lodFilter >= 0)
            {
                const char* lod = std::strstr(findData.cFileName, ".lod");
                if (lod != nullptr && !((lod[4] - '0') >= lodFilter))
                    goto NextEntry;
                if (child != nullptr)
                {
                    child->Release();
                    child = nullptr;
                }
            }
            if (file->CreateInstance(reinterpret_cast<Aggdesc*>(&desc),
                                     (void**)(&child)) < 0)
                goto NextEntry;
            {
                VmeshData* data = VMeshDataLoad(child, findData.cFileName);
                if (data == nullptr)
                {
                    char message[0x2000];
                    std::sprintf(message, "couldnt load %s", findData.cFileName);
                    RendCompFdumpAt(FDUMP_WARNING, g_FileVMeshLibrary, 0x8B, message);
                    goto NextEntry;
                }
                if (list == nullptr)
                    list = new VmeshDataList();
                VMeshDataAddRef(data);
                list->push_back(data);
                if (group == nullptr)
                    group = new VmeshGroup();
                if (!group->Add(data))
                {
                    if (group->m_Count == 0)
                    {
                        group->ReleaseBuffers();
                        delete group;
                    }
                    group = new VmeshGroup();
                    if (!group->Add(data))
                    {
                        char message[0x2000];
                        std::sprintf(message, "couldnt add vmesh to vmeshlibrary? %s",
                                     findData.cFileName);
                        RendCompFdumpAt(FDUMP_WARNING, g_FileVMeshLibrary, 0xA5, message);
                    }
                }
                data->Release();
            }
        NextEntry:
            if (child != nullptr)
            {
                child->Release();
                child = nullptr;
            }
        } while (file->FindNext((unsigned long)find, &findData) != 0);
    }

    file->OpenNode(".."); // DAT_06c37250
    if (list != nullptr && list->empty())
    {
        delete list;
        list = nullptr;
    }
    if (group != nullptr && group->m_Count == 0)
    {
        group->ReleaseBuffers();
        delete group;
    }
    return list;
}

// FUN_06c2f1c0 (thiscall).
void DACOM_API CFVMeshLibrary::Unload(void* handle)
{
    VmeshDataList* list = static_cast<VmeshDataList*>(handle);
    if (list == nullptr)
        return;
    while (!list->empty())
    {
        VmeshData* data = list->front();
        list->pop_front();
        if (data != nullptr)
            data->Release();
    }
    delete list;
}

struct FVMeshAggDesc
{
    unsigned long size;
    const char* name;
    IDAComponent* outer;
    IDAComponent** innerOut;
    const char* extra;
};

// LAB_06c2ed50 (factory table 06c364ac slot 3).
Genresult DACOM_API CVMeshLibraryFactory::CreateInstance(Aggdesc* desc, void** out)
{
    FVMeshAggDesc* extended = reinterpret_cast<FVMeshAggDesc*>(desc);
    if (extended->size != 0x14 || std::strcmp(extended->name, m_Name) != 0)
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    CFVMeshLibrary* object = new (std::nothrow) CFVMeshLibrary();
    if (object == nullptr)
    {
        *out = nullptr;
        return GR_OUT_OF_MEMORY;
    }
    object->m_Inner.m_RefCount = 1;
    object->m_Inner.m_Owner = object;
    object->m_Outer = extended->outer;
    if (object->m_Outer == nullptr)
        object->m_Outer = &object->m_Inner;
    else
        *extended->innerOut = &object->m_Inner;
    *out = static_cast<IAggregateComponent*>(object);
    return GR_OK;
}
