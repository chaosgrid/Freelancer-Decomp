// The g_VMeshWire component: archetypes that hold the wire (line) data of a mesh and draw it
// as lines through IRPDraw.
//
// Retail: RendComp.dll, Src\RendComp\VMesh\VMeshWire.cpp (06c2f4e0..06c308b0).

#include "RendCompInternal.h"
#include "Render/IMesh.h"

#include <cstdint>
#include <cstring>
#include <map>
#include <new>
#include <utility>

// The 0x18 AGGDESC the factory accepts (LAB_06c2f4e0).
struct WireAggDesc
{
    unsigned long size;
    const char* name;
    IDAComponent* outer;       // +0x08
    IDAComponent** innerOut;   // +0x0C
    const char* value;
    IDAComponent* parent;
};

// The per-archetype wrapper, 0xC bytes: {vtable PTR_LAB_06c365a4, VWireData blob, refcount}.
class CVmeshWireInstance : public IVMeshWire
{
public:
    VwireDataHeader* m_Blob;     // +0x04 the whole VWireData leaf, owned
    unsigned long m_RefCount;     // +0x08

    // LAB_06c304f0: table {"1.11_IVMeshWire", 0}; hit -> AddRef, *Out = this, 0; miss -> 0, -3.
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override
    {
        if (std::strcmp(Iids::g_VMeshWire, iid) != 0)
        {
            *out = nullptr;
            return GR_INTERFACE_UNSUPPORTED;
        }
        AddRef();
        *out = static_cast<IVMeshWire*>(this);
        return GR_OK;
    }

    // FUN_06c305a0.
    unsigned long DACOM_API AddRef() override
    {
        m_RefCount += 1;
        return m_RefCount;
    }

    // FUN_06c305b0: decrement when above 0; at 0 pin the count at 1, free the blob and the
    // object (the base vtable 06c365cc is stored first; there is no destructor body), return 0.
    unsigned long DACOM_API Release() override
    {
        if (m_RefCount > 0)
            m_RefCount -= 1;
        if (m_RefCount != 0)
            return m_RefCount;
        m_RefCount = 1;
        delete[] (const unsigned char*)m_Blob;
        delete this;
        return 0;
    }

    // FUN_06c2f7d0 (thiscall in retail).
    void* DACOM_API GetWireData() override
    {
        return m_Blob;
    }

    int DACOM_API Draw() override
    {
        VmeshKey key;
        key.name = nullptr;
        key.crc = m_Blob->crc;
        VmeshData* data = VMeshDataFind(&key);
        if (data == nullptr)
            return (int)0xFFFFFFF8;
        VmeshGroup* group = data->m_Group;
        if (group == nullptr)
            return -1;
        if (group->EnsureVB() < 0)
            return -1;
        VBListing listing;
        listing.vertexBuffer = data->m_VertexBuffer;
        listing.fvf = data->m_Fvf;
        listing.baseVertex = data->m_BaseVertex;
        unsigned int startIndex = 0;
        void* const scratchIB = (void*)((intptr_t)-1);
        g_IndexBuffer->CopyIndices(scratchIB, &startIndex,
                                   (const unsigned short*)((const unsigned char*)m_Blob + sizeof(VwireDataHeader)),
                                   m_Blob->count);
        g_IndexBuffer->SelectIB(scratchIB, m_Blob->ibBias + listing.baseVertex, 0, 0);
        IRPDraw* draw = g_Draw;
        return draw->DrawIndexedPrimitive(D3DPT_LINELIST, 0, m_Blob->numVertices, startIndex, m_Blob->count);
    }

    // FUN_06c2f7e0 (thiscall in retail): the VMeshData header for the blob's CRC, or 0.
    void* DACOM_API GetMeshData() override
    {
        VmeshKey key;
        key.name = nullptr;
        key.crc = m_Blob->crc;
        VmeshData* data = VMeshDataFind(&key);
        if (data == nullptr)
            return nullptr;
        return data->m_Header;
    }
};

// The g_VMeshWire engine component, 0x28 bytes: {vtable PTR_LAB_06c36530, archetype map at +4
// (VC6 std::map<int, smart ptr>, 0x14), Outer +0x18, non-delegating unknown +0x1C}.
class CFVMeshWire : public IEngineComponent
{
public:
    // +0x1C: vtable PTR_LAB_06c36564.
    struct CInner : public IDAComponent
    {
        unsigned long m_RefCount; // +0x20
        CFVMeshWire* m_Owner;      // +0x24

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override;
        unsigned long DACOM_API Release() override;
    };

    // Stored instances retain their own references.
    std::map<int, CVmeshWireInstance*> m_Archetypes;
    IDAComponent* m_Outer;        // +0x18 AGGDESC+8, or &Inner when not aggregated
    CInner m_Inner;

    // Releases every value, then drops the nodes (the map clear in LAB_06c306c0).
    void ClearArchetypes()
    {
        std::map<int, CVmeshWireInstance*>::iterator it = m_Archetypes.begin();
        while (it != m_Archetypes.end())
        {
            if (it->second != nullptr)
                it->second->Release();
            ++it;
        }
        m_Archetypes.clear();
    }

    // FUN_06c2fe10 range erase: every value in the range is released.
    void EraseArchetype(int key)
    {
        std::map<int, CVmeshWireInstance*>::iterator it = m_Archetypes.find(key);
        if (it == m_Archetypes.end())
            return;
        if (it->second != nullptr)
            it->second->Release();
        m_Archetypes.erase(it);
    }

    // LAB_06c307c0 / 06c307d0 / 06c307e0: forward to the controlling unknown.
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
    int DACOM_API Initialize() override
    {
        return 0;
    }

    int DACOM_API CreateArchetype(ArchetypeIndex archetype, IFileSystem* fileSystem) override;
    int DACOM_API DuplicateArchetype(ArchetypeIndex newArchetype, ArchetypeIndex oldArchetype) override;
    int DACOM_API DestroyArchetype(ArchetypeIndex archetype) override;
    int DACOM_API QueryArchetype(ArchetypeIndex archetype, const char* name, void** out) override;

    // LAB_06c2fb40.
    int DACOM_API CreateInstance(InstanceIndex /*Instance*/, ArchetypeIndex /*Archetype*/) override
    {
        return 0;
    }

    // FUN_06c2fb50: empty, EAX undefined in retail; 0 here.
    int DACOM_API DestroyInstance(InstanceIndex /*Instance*/) override
    {
        return 0;
    }

    // LAB_06c2da60: empty, EAX undefined in retail; 0 here.
    int DACOM_API UpdateInstance(InstanceIndex /*Instance*/, void* /*Arg*/) override
    {
        return 0;
    }

    int DACOM_API QueryInstance(InstanceIndex instance, const char* iid, void** out) override;

    // FUN_06c2fb50 again (slot 12).
    int DACOM_API Notify(void* /*Arg*/) override
    {
        return 0;
    }
};

// LAB_06c305f0: table {"1.11_IEngineComponent", 0}, {"1.11_IAggregateComponent", 0}; a hit
// AddRefs through the main vtable (so the outer) and hands out the component; a miss writes 0
// and returns -3.
Genresult DACOM_API CFVMeshWire::CInner::QueryInterface(const char* iid, void** out)
{
    if (std::strcmp(Iids::g_EngineComponent, iid) != 0 &&
        std::strcmp(Iids::g_AggregateComponent, iid) != 0)
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    IEngineComponent* face = m_Owner;
    face->AddRef();
    *out = face;
    return GR_OK;
}

// LAB_06c306b0.
unsigned long DACOM_API CFVMeshWire::CInner::AddRef()
{
    m_RefCount += 1;
    return m_RefCount;
}

// LAB_06c306c0: decrement when above 0; at 0 pin the count at 1, clear the archetype map
// (releasing every wrapper), free the owner, return 0.
unsigned long DACOM_API CFVMeshWire::CInner::Release()
{
    if (m_RefCount > 0)
        m_RefCount -= 1;
    if (m_RefCount != 0)
        return m_RefCount;
    m_RefCount = 1;
    if (m_Owner != nullptr)
    {
        m_Owner->ClearArchetypes();
        delete m_Owner;
    }
    return 0;
}

int DACOM_API CFVMeshWire::CreateArchetype(ArchetypeIndex archetype, IFileSystem* fileSystem)
{
    IFileSystem* file = fileSystem;
    const int result = file->OpenNode("VMeshWire");
    if (result == 0)
        return result;

    FileSystemDesc desc;
    std::memset(&desc, 0, sizeof(desc));
    desc.m_ComponentName = "FileSystem";
    desc.m_Access = GENERIC_READ;
    desc.m_ShareMode = FILE_SHARE_READ;
    desc.m_Creation = OPEN_EXISTING;
    desc.m_Flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN;
    desc.m_Path = "VWireData";
    desc.m_Size = offsetof(FileSystemDesc, m_MemBuffer);
    desc.m_FindHandle = 0xFFFFFFFF;
    void* blob = nullptr;
    int read = 0;
    const int handle = file->OpenByDesc(&desc);
    if (handle != -1)
    {
        const unsigned long size = file->GetSize((unsigned long)handle, 0);
        unsigned char* buffer = new unsigned char[size];
        unsigned long readCount = 0;
        read = file->Read((unsigned long)handle, buffer, size, &readCount, 0);
        if (read != 0)
            blob = buffer;
        else
            delete[] buffer;
        file->CloseFile((unsigned long)handle);
    }
    if (read == 0)
    {
        RendCompFdumpAt(FDUMP_ERROR, g_FileVMeshWire, 0x87,
                        "couldnt load vmeshwire persistant wire_data; bad version?");
        return 0;
    }

    CVmeshWireInstance* wire = new CVmeshWireInstance();
    wire->m_RefCount = 1;
    wire->m_Blob = static_cast<VwireDataHeader*>(blob);
    if (result >= 0)
    {
        const int key = (int)((intptr_t)archetype);
        std::pair<std::map<int, CVmeshWireInstance*>::iterator, bool> inserted =
            m_Archetypes.insert(std::make_pair(key, static_cast<CVmeshWireInstance*>(nullptr)));
        CVmeshWireInstance*& slot = inserted.first->second;
        if (slot != wire)
        {
            if (slot != nullptr)
            {
                slot->Release();
                slot = nullptr;
            }
            slot = wire;
            wire->AddRef();
        }
    }
    wire->Release();
    file->OpenNode(".."); // DAT_06c37250
    return result;
}

// LAB_06c2fa20: look up the OLD archetype; on a hit the NEW key shares its wrapper
// (the previous value released, the shared one AddRef'd). The blob is not copied. EAX is not
// set on either path in retail; 0 here.
int DACOM_API CFVMeshWire::DuplicateArchetype(ArchetypeIndex newArchetype, ArchetypeIndex oldArchetype)
{
    const int oldKey = (int)((intptr_t)oldArchetype);
    std::map<int, CVmeshWireInstance*>::iterator found = m_Archetypes.find(oldKey);
    if (found == m_Archetypes.end())
        return 0;
    CVmeshWireInstance* shared = found->second;
    const int newKey = (int)((intptr_t)newArchetype);
    std::pair<std::map<int, CVmeshWireInstance*>::iterator, bool> inserted =
        m_Archetypes.insert(std::make_pair(newKey, static_cast<CVmeshWireInstance*>(nullptr)));
    CVmeshWireInstance*& slot = inserted.first->second;
    if (slot != nullptr)
    {
        slot->Release();
        slot = nullptr;
    }
    slot = shared;
    if (shared != nullptr)
        shared->AddRef();
    return 0;
}

// LAB_06c2f900: a present key is erased (its wrapper released). EAX is not set in
// retail; 0 here.
int DACOM_API CFVMeshWire::DestroyArchetype(ArchetypeIndex archetype)
{
    EraseArchetype((int)((intptr_t)archetype));
    return 0;
}

// LAB_06c2fac0: only "1.11_IVMeshWire" (exact 16-byte compare); a
// wrong IID or an unknown archetype returns -1 with Out untouched. A hit AddRefs the wrapper.
int DACOM_API CFVMeshWire::QueryArchetype(ArchetypeIndex archetype, const char* name, void** out)
{
    if (std::strcmp(name, Iids::g_VMeshWire) != 0)
        return -1;
    std::map<int, CVmeshWireInstance*>::iterator found =
        m_Archetypes.find((int)((intptr_t)archetype));
    if (found == m_Archetypes.end())
        return -1;
    found->second->AddRef();
    *out = found->second;
    return 0;
}

// LAB_06c2fb60: the instance's archetype (IEngine +0x64, -1 -> -1), the handle
// released again (+0x3C), then this component's own QueryArchetype through the vtable.
int DACOM_API CFVMeshWire::QueryInstance(InstanceIndex instance, const char* iid, void** out)
{
    ArchetypeIndex archetype = g_Engine->GetInstanceArchetype(instance);
    if (archetype == INVALID_ARCHETYPE_INDEX)
        return -1;
    g_Engine->ReleaseHandle(archetype);
    return QueryArchetype(archetype, iid, out);
}

// LAB_06c2f4e0 (factory table 06c36520 slot 3). Only a 0x18 AGGDESC whose name matches the
// factory's; otherwise *Out = 0, -3. Allocation failure -> *Out = 0, -4. Outer = AGGDESC+8;
// when set the inner goes to *(AGGDESC+0xC), otherwise the object is its own outer.
Genresult DACOM_API CVMeshWireFactory::CreateInstance(Aggdesc* desc, void** out)
{
    WireAggDesc* extended = reinterpret_cast<WireAggDesc*>(desc);
    if (extended->size != 0x18 || std::strcmp(extended->name, m_Name) != 0)
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    CFVMeshWire* object = new (std::nothrow) CFVMeshWire();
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
    *out = static_cast<IEngineComponent*>(object);
    return GR_OK;
}
