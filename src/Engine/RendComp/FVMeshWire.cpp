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

// The per-archetype wrapper, 0xC bytes: {vtable PTR_LAB_06c365a4, VWireData blob, refcount}.
class CVmeshWireInstance : public IVMeshWire
{
public:
    void Init(VwireDataHeader* blob)
    {
        m_RefCount = 1;
        m_Blob = blob;
    }

private:
    VwireDataHeader* m_Blob;     // +0x04 the whole VWireData leaf, owned
    unsigned long m_RefCount;

public:
    // Table {"1.11_IVMeshWire", 0}; hit -> AddRef, *Out = this, 0; miss -> 0, -3.
    // Retail: 0x06c304f0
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

    // Retail: 0x06c305a0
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
        NameKey key;
        key.Name = nullptr;
        key.CRC = m_Blob->CRC;
        VmeshData* data = VMeshDataFind(&key);
        if (data == nullptr)
            return (int)0xFFFFFFF8;
        VmeshGroup* group = data->Group;
        if (group == nullptr)
            return -1;
        if (group->EnsureVB() < 0)
            return -1;
        VBListing listing;
        listing.VertexBuffer = data->VertexBuffer;
        listing.Fvf = data->Fvf;
        listing.BaseVertex = data->BaseVertex;
        unsigned int startIndex = 0;
        void* const scratchIB = (void*)((intptr_t)-1);
        g_IndexBuffer->CopyIndices(scratchIB, &startIndex,
                                   (const unsigned short*)((const unsigned char*)m_Blob + sizeof(VwireDataHeader)),
                                   m_Blob->Count);
        g_IndexBuffer->SelectIB(scratchIB, m_Blob->IBBias + listing.BaseVertex, 0, 0);
        IRPDraw* draw = g_Draw;
        return draw->DrawIndexedPrimitive(D3DPT_LINELIST, 0, m_Blob->NumVertices, startIndex, m_Blob->Count);
    }

    // FUN_06c2f7e0 (thiscall in retail): the VMeshData header for the blob's CRC, or 0.
    void* DACOM_API GetMeshData() override
    {
        NameKey key;
        key.Name = nullptr;
        key.CRC = m_Blob->CRC;
        VmeshData* data = VMeshDataFind(&key);
        if (data == nullptr)
            return nullptr;
        return data->Header;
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
    private:
        unsigned long m_RefCount;
        CFVMeshWire* m_Owner;

    public:
        void Init(CFVMeshWire* owner)
        {
            m_RefCount = 1;
            m_Owner = owner;
        }

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override;
        unsigned long DACOM_API Release() override;
    };

    // The aggregate wiring: without an outer the inner unknown is the outer; with one, the
    // outer receives the inner unknown.
    void InitAggregate(IDAComponent* outer, IDAComponent** innerOut)
    {
        m_Inner.Init(this);
        m_Outer = outer;
        if (m_Outer == nullptr)
            m_Outer = &m_Inner;
        else
            *innerOut = &m_Inner;
    }

private:
    // Stored instances retain their own references.
    std::map<int, CVmeshWireInstance*> m_Archetypes;
    IDAComponent* m_Outer;        // +0x18 creation descriptor+8, or &Inner when not aggregated
    CInner m_Inner;

public:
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

    // Retail: 0x06c2f5e0
    int DACOM_API Initialize() override
    {
        return 0;
    }

    int DACOM_API CreateArchetype(ArchetypeIndex archetype, IFileSystem* fileSystem) override;
    int DACOM_API DuplicateArchetype(ArchetypeIndex newArchetype, ArchetypeIndex oldArchetype) override;
    int DACOM_API DestroyArchetype(ArchetypeIndex archetype) override;
    int DACOM_API QueryArchetype(ArchetypeIndex archetype, const char* name, void** out) override;

    // Retail: 0x06c2fb40
    int DACOM_API CreateInstance(InstanceIndex /*Instance*/, ArchetypeIndex /*Archetype*/) override
    {
        return 0;
    }

    // Empty, EAX undefined in retail; 0 here.
    // Retail: 0x06c2fb50
    int DACOM_API DestroyInstance(InstanceIndex /*Instance*/) override
    {
        return 0;
    }

    // Empty, EAX undefined in retail; 0 here.
    // Retail: 0x06c2da60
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

// Table {"1.11_IEngineComponent", 0}, {"1.11_IAggregateComponent", 0}; a hit
// AddRefs through the main vtable (so the outer) and hands out the component; a miss writes 0
// and returns -3.
// Retail: 0x06c305f0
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

// Retail: 0x06c306b0
unsigned long DACOM_API CFVMeshWire::CInner::AddRef()
{
    m_RefCount += 1;
    return m_RefCount;
}

// Decrement when above 0; at 0 pin the count at 1, clear the archetype map
// (releasing every wrapper), free the owner, return 0.
// Retail: 0x06c306c0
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
    desc.Init("VWireData", "FileSystem");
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
        FdumpAt(FDUMP_ERROR, g_FileVMeshWire, 0x87,
                "couldnt load vmeshwire persistant wire_data; bad version?");
        return 0;
    }

    CVmeshWireInstance* wire = new CVmeshWireInstance();
    wire->Init(static_cast<VwireDataHeader*>(blob));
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
    file->OpenNode("..");
    return result;
}

// Look up the OLD archetype; on a hit the NEW key shares its wrapper
// (the previous value released, the shared one AddRef'd). The blob is not copied. EAX is not
// set on either path in retail; 0 here.
// Retail: 0x06c2fa20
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

// A present key is erased (its wrapper released). EAX is not set in
// retail; 0 here.
// Retail: 0x06c2f900
int DACOM_API CFVMeshWire::DestroyArchetype(ArchetypeIndex archetype)
{
    EraseArchetype((int)((intptr_t)archetype));
    return 0;
}

// Only "1.11_IVMeshWire" (exact 16-byte compare); a
// wrong IID or an unknown archetype returns -1 with Out untouched. A hit AddRefs the wrapper.
// Retail: 0x06c2fac0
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

// The instance's archetype (IEngine +0x64, -1 -> -1), the handle
// released again (+0x3C), then this component's own QueryArchetype through the vtable.
// Retail: 0x06c2fb60
int DACOM_API CFVMeshWire::QueryInstance(InstanceIndex instance, const char* iid, void** out)
{
    ArchetypeIndex archetype = g_Engine->GetInstanceArchetype(instance);
    if (archetype == INVALID_ARCHETYPE_INDEX)
        return -1;
    g_Engine->ReleaseHandle(archetype);
    return QueryArchetype(archetype, iid, out);
}

// LAB_06c2f4e0 (factory table 06c36520 slot 3). Only a 0x18 creation descriptor whose name matches the
// factory's; otherwise *Out = 0, -3. Allocation failure -> *Out = 0, -4. Outer = creation descriptor+8;
// when set the inner goes to *(creation descriptor+0xC), otherwise the object is its own outer.
Genresult DACOM_API CVMeshWireFactory::CreateInstance(ComponentDesc* desc, void** out)
{
    if (desc->Size != 0x18 || std::strcmp(desc->InterfaceName, Name) != 0)
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    EngineComponentDesc* extended = static_cast<EngineComponentDesc*>(desc);
    CFVMeshWire* object = new (std::nothrow) CFVMeshWire();
    if (object == nullptr)
    {
        *out = nullptr;
        return GR_OUT_OF_MEMORY;
    }
    object->InitAggregate(extended->Outer, extended->InnerOut);
    *out = static_cast<IEngineComponent*>(object);
    return GR_OK;
}
