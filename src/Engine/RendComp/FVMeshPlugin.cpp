// The VMesh render plugin: an IRenderComponent that hands a VMesh part out as its LOD handle and
// draws it, and the factory that creates the plugin.
//
// The part archetype is declared in FVMeshPart.h and implemented in FVMeshPart.cpp.
//
// Retail: RendComp.dll, the VMesh render plugin.

#include "FVMeshPart.h"
#include "Port/BitCast.h"
#include "RendCompInternal.h"
#include "Render/ICamera.h"
#include "Shading/Shading.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

// Helpers local to this file.
namespace
{
    // VMesh render plugin.
    bool VMeshHandleValid(void* handle)
    {
        return handle != (void*)HANDLE_FAIL && handle != nullptr;
    }
} // namespace

class CFVMeshPlugin : public IRenderComponent
{
public:
    void Init()
    {
        m_Bound = nullptr;
        m_RefCount = 1;
    }

private:
    CFVMeshPart* m_Bound;          // +0x04 set by BindMeshInstance
    unsigned long m_Field08;      // +0x08 TODO: calloc-zeroed, no reader in 06c2d710..06c2dd19
    unsigned long m_RefCount;

public:
    // Table {"1.11_IRenderComponent", 0}; miss -> 0, -3.
    // Retail: 0x06c2dc30
    Genresult DACOM_API QueryInterface(const char* iid, void** out) override
    {
        if (std::strcmp(Iids::g_RenderComponent, iid) != 0)
        {
            *out = nullptr;
            return GR_INTERFACE_UNSUPPORTED;
        }
        AddRef();
        *out = static_cast<IRenderComponent*>(this);
        return GR_OK;
    }

    // Retail: 0x06c2dce0
    unsigned long DACOM_API AddRef() override
    {
        m_RefCount += 1;
        return m_RefCount;
    }

    // Decrement when above 0; at 0 pin the count at 1 and free() the object.
    // Retail: 0x06c2dcf0
    unsigned long DACOM_API Release() override
    {
        if (m_RefCount > 0)
            m_RefCount -= 1;
        if (m_RefCount != 0)
            return m_RefCount;
        m_RefCount = 1;
        std::free(this);
        return 0;
    }

    int DACOM_API Claim(IFileSystem* fileArg) override
    {
        IFileSystem* file = fileArg;
        int handle = -1;
        if (file->OpenNode("VMeshPart") == 0)
            return handle;
        // Retail calls the claim on a null part when operator new(0x90) fails; the throwing
        // new is the C++ form of that (no null test either way).
        CFVMeshPart* part = new CFVMeshPart();
        if (part->Claim(file) < 0)
        {
            delete part;
            file->OpenNode("..");
            return handle;
        }
        handle = (int)((intptr_t)part);
        file->OpenNode("..");
        return handle;
    }

    // LAB_06c2d7e0: FUN_06c31070 (clone, not implemented: NOTICE 0x211, -7) -> -1.
    int DACOM_API CloneHandle(void* /*Handle*/) override
    {
        void* clone = nullptr;
        FdumpAt(FDUMP_NOTICE, g_FileVMPartArch, 0x211,
                "VMPartArch clone: not implemented");
        const int result = (int)0xFFFFFFF9;
        if (result < 0 || clone == nullptr)
            return -1;
        return (int)((intptr_t)clone);
    }

    // A valid handle is destroyed. EAX is not set in retail; 0 here.
    // Retail: 0x06c2d820
    int DACOM_API DestroyHandle(void* handle) override
    {
        if (VMeshHandleValid(handle))
            delete (CFVMeshPart*)handle;
        return 0;
    }

    // Invalid handle -> -1, else the part's QueryInterface.
    // Retail: 0x06c219d0
    int DACOM_API QueryHandle(void* handle, const char* iid, void** out) override
    {
        if (!VMeshHandleValid(handle))
            return -1;
        return static_cast<CFVMeshPart*>(handle)->QueryInterface(iid, out);
    }

    int DACOM_API CreateMeshInstance(InstanceIndex instID, void* handle) override
    {
        if (!VMeshHandleValid(handle))
            return 0;
        CFVMeshPart* part = static_cast<CFVMeshPart*>(handle);
        part->IncrementUseCount();
        part->AddRef();
        // Retail passes the Handle argument's own stack slot as the radius out-parameter
        // (@ 06c2d958), so the start value is the handle's bits.
        float radius;
        BitCopy(radius, handle);
        Vector center;
        g_Engine->GetInstanceExtent(instID, 1, &radius, &center);
        if (!(radius <= 0.0f))
            return 1;

        center = part->GetRef()->Center;
        radius = part->GetRef()->Radius;
        g_Engine->SetInstanceExtent(instID, 1, radius, &center);
        return 1;
    }

    int DACOM_API DestroyMeshInstance(InstanceIndex /*InstId*/, void* handle) override
    {
        if (!VMeshHandleValid(handle))
            return 0;
        CFVMeshPart* part = static_cast<CFVMeshPart*>(handle);
        part->DecrementUseCount();
        if (part->GetUseCount() <= 0 && part->GetData() != nullptr && part->GetData()->Group != nullptr)
        {
            part->GetData()->Group->DestroyVB();
            part->GetData()->Group->DestroyIB();
        }
        return (int)(part->Release());
    }

    // Empty, EAX undefined in retail; 0 here.
    // Retail: 0x06c2da60
    int DACOM_API UpdateMeshInstance(InstanceIndex /*InstId*/, void* /*Arg*/) override
    {
        return 0;
    }

    // Retail: 0x06c2daa0
    int DACOM_API QueryMeshInstance(InstanceIndex /*InstId*/, void* handle, const char* iid, void** out) override
    {
        return QueryHandle(handle, iid, out);
    }

    // Empty, EAX undefined in retail; 0 here.
    // Retail: 0x06c2fb50
    int DACOM_API UpdateMeshInstances(void* /*InstId*/) override
    {
        return 0;
    }

    int DACOM_API QueryGeometry(void* handle, int /*Lod*/, void* a, void* b, void* /*C*/, int* d,
                         void* /*E*/) override
    {
        if (!VMeshHandleValid(handle))
            return 0;
        CFVMeshPart* part = static_cast<CFVMeshPart*>(handle);
        if (part->GetData() == nullptr)
            return 0;
        const int mode = (int)((intptr_t)a);
        const unsigned long flags = (unsigned long)((uintptr_t)b);
        int* out = d;
        if (mode != 0 && mode != 2 && mode != 3)
            return 0;
        if ((flags & 0xFFF) != 3 || (flags & 0x4000) == 0 || out == nullptr)
            return 0;
        if (mode == 3)
            *out = part->GetRef()->VertexCount;
        else
            *out = part->TriangleCount();
        return 1;
    }

    // LAB_06c2d8f0 -> AL: FUN_06c310a0 copies VMeshRef +0x14 (6 dwords).
    int DACOM_API GetBounds(void* handle, float /*Lod*/, float* out) override
    {
        if (!VMeshHandleValid(handle))
            return 0;
        std::memcpy(out, static_cast<CFVMeshPart*>(handle)->GetRef()->Bounds, 6 * sizeof(unsigned long));
        return 1;
    }

    // LAB_06c2da70 -> AL: FUN_06c310f0 copies VMeshRef +0x2C (3 floats).
    int DACOM_API GetCentroid(void* handle, float /*Lod*/, void* out) override
    {
        if (!VMeshHandleValid(handle))
            return 0;
        std::memcpy(out, &static_cast<CFVMeshPart*>(handle)->GetRef()->Center, 3 * sizeof(float));
        return 1;
    }

    // Returns false.
    // Retail: 0x06c2d850
    int DACOM_API SplitByPlane(void* /*Handle*/, float* /*A*/, void* /*B*/, void** /*C*/, void** /*D*/,
                         void* /*E*/, void* /*F*/) override
    {
        return 0;
    }

    // LAB_06c2da10 -> AL: draw the part bound by BindMeshInstance (the Handle argument is
    // not read) with the flag word translated: 0x4000 clear -> 0x40, 0x1000 -> 2, 0x8000 -> 0x80.
    int DACOM_API RenderInstance(ICamera* camera, void* /*Handle*/, InstanceIndex inst, unsigned long flags,
                         const Transform* xform, void* extra) override
    {
        unsigned long partFlags = 0;
        if ((flags & 0x4000) == 0)
            partFlags = 0x40;
        if ((flags & 0x1000) != 0)
            partFlags |= 2;
        if ((flags & 0x8000) != 0)
            partFlags |= 0x80;
        return m_Bound->Draw(camera, inst, partFlags, xform, static_cast<IMaterial*>(extra)) ? 1 : 0;
    }

    // Invalid handle -> -1, else bind it.
    // Retail: 0x06c2dac0
    int DACOM_API BindMeshInstance(InstanceIndex /*Inst*/, void* handle) override
    {
        if (!VMeshHandleValid(handle))
            return -1;
        m_Bound = static_cast<CFVMeshPart*>(handle);
        return 0;
    }
};

// LAB_06c2db50 (factory table 06c36414 slot 3). Only a 0x10 creation descriptor whose name matches the
// factory's (else *Out = 0, -3); calloc failure -> *Out = 0, -4. FUN_06c2d720 then requires
// creation descriptor +8 and +0xC to be set, otherwise the object is freed, *Out = 0, -2.
Genresult DACOM_API CVMeshPluginFactory::CreateInstance(ComponentDesc* desc, void** out)
{
    if (desc->Size != 0x10 || std::strcmp(desc->InterfaceName, Name) != 0)
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    RenderPluginDesc* extended = static_cast<RenderPluginDesc*>(desc);
    void* memory = std::calloc(1, sizeof(CFVMeshPlugin));
    if (memory == nullptr)
    {
        *out = nullptr;
        return GR_OUT_OF_MEMORY;
    }
    CFVMeshPlugin* plugin = new (memory) CFVMeshPlugin();
    plugin->Init();
    Genresult result = GR_OK;
    if (extended->Parent == nullptr || extended->Engine == nullptr)
        result = GR_INVALID_PARMS;
    if (result != GR_OK)
    {
        std::free(plugin);
        *out = nullptr;
        return result;
    }
    *out = plugin;
    return result;
}
