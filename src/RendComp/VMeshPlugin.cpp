// The VMesh render plugin: an IRenderComponent that hands a VMesh part out as its LOD handle and
// draws it, and the factory that creates the plugin.
//
// The part archetype is declared in VMeshPart.h and implemented in VMeshPart.cpp.
//
// Retail: RendComp.dll, the VMesh render plugin.

#include "VMeshPart.h"
#include "RendComp.h"
#include "common_misc.h"
#include "render/shading.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>

// VMesh render plugin.
static bool VMeshHandleValid(void* Handle)
{
    return Handle != (void*)G_HandleFail && Handle != nullptr;
}

class FVMeshPlugin : public IRenderComponent
{
public:
    FVMeshPart* Bound;          // +0x04 set by BindMeshInstance
    unsigned long Field08;      // +0x08 TODO: calloc-zeroed, no reader in 06c2d710..06c2dd19
    unsigned long RefCount;     // +0x0C

    // LAB_06c2dc30: table {"1.11_IRenderComponent", 0}; miss -> 0, -3.
    GENRESULT DACOM_API QueryInterface(const char* Iid, void** Out) override
    {
        if (std::strcmp(Iids::RenderComponent, Iid) != 0)
        {
            *Out = nullptr;
            return GR_INTERFACE_UNSUPPORTED;
        }
        AddRef();
        *Out = static_cast<IRenderComponent*>(this);
        return GR_OK;
    }

    // LAB_06c2dce0.
    unsigned long DACOM_API AddRef() override
    {
        RefCount += 1;
        return RefCount;
    }

    // LAB_06c2dcf0: decrement when above 0; at 0 pin the count at 1 and free() the object.
    unsigned long DACOM_API Release() override
    {
        if (RefCount > 0)
            RefCount -= 1;
        if (RefCount != 0)
            return RefCount;
        RefCount = 1;
        std::free(this);
        return 0;
    }

    int DACOM_API Claim(IFileSystem* FileArg) override
    {
        IFileSystem* File = FileArg;
        int Handle = -1;
        if (File->OpenNode("VMeshPart") == 0)
            return Handle;
        // Retail calls the claim on a null part when operator new(0x90) fails; the throwing
        // new is the C++ form of that (no null test either way).
        FVMeshPart* Part = new FVMeshPart();
        if (Part->Claim(File) < 0)
        {
            delete Part;
            File->OpenNode(".."); // DAT_06c37250
            return Handle;
        }
        Handle = (int)((intptr_t)Part);
        File->OpenNode("..");
        return Handle;
    }

    // LAB_06c2d7e0: FUN_06c31070 (clone, not implemented: NOTICE 0x211, -7) -> -1.
    int DACOM_API CloneHandle(void* /*Handle*/) override
    {
        void* Clone = nullptr;
        RendCompFdumpAt(kFdumpNotice, G_FileVMPartArch, 0x211,
                        "VMPartArch clone: not implemented");
        const int Result = (int)0xFFFFFFF9;
        if (Result < 0 || Clone == nullptr)
            return -1;
        return (int)((intptr_t)Clone);
    }

    // FUN_06c2d820: a valid handle is destroyed. EAX is not set in retail; 0 here.
    int DACOM_API DestroyHandle(void* Handle) override
    {
        if (VMeshHandleValid(Handle))
            delete (FVMeshPart*)Handle;
        return 0;
    }

    // LAB_06c219d0: invalid handle -> -1, else the part's QueryInterface.
    int DACOM_API QueryHandle(void* Handle, const char* Iid, void** Out) override
    {
        if (!VMeshHandleValid(Handle))
            return -1;
        return static_cast<FVMeshPart*>(Handle)->QueryInterface(Iid, Out);
    }

    int DACOM_API CreateMeshInstance(InstanceIndex InstId, void* Handle) override
    {
        if (!VMeshHandleValid(Handle))
            return 0;
        FVMeshPart* Part = static_cast<FVMeshPart*>(Handle);
        Part->UseCount += 1;
        Part->AddRef();
        // Retail passes the Handle argument's own stack slot as the radius out-parameter
        // (@ 06c2d958), so the start value is the handle's bits.
        float Radius;
        const uint32_t HandleBits = (uint32_t)((uintptr_t)Handle);
        std::memcpy(&Radius, &HandleBits, sizeof(Radius));
        Vector Center;
        G_Engine->GetInstanceExtent(InstId, 1, &Radius, &Center);
        if (Radius <= 0.0f)
        {
            Center.x = Part->Ref->Center.x;
            Center.y = Part->Ref->Center.y;
            Center.z = Part->Ref->Center.z;
            Radius = Part->Ref->Radius;
            G_Engine->SetInstanceExtent(InstId, 1, Radius, &Center);
        }
        return 1;
    }

    int DACOM_API DestroyMeshInstance(InstanceIndex /*InstId*/, void* Handle) override
    {
        if (!VMeshHandleValid(Handle))
            return 0;
        FVMeshPart* Part = static_cast<FVMeshPart*>(Handle);
        Part->UseCount -= 1;
        if (Part->UseCount <= 0 && Part->Data != nullptr && Part->Data->Group != nullptr)
        {
            Part->Data->Group->DestroyVb();
            Part->Data->Group->DestroyIb();
        }
        return (int)(Part->Release());
    }

    // LAB_06c2da60: empty, EAX undefined in retail; 0 here.
    int DACOM_API UpdateMeshInstance(InstanceIndex /*InstId*/, void* /*Arg*/) override
    {
        return 0;
    }

    // LAB_06c2daa0.
    int DACOM_API QueryMeshInstance(InstanceIndex /*InstId*/, void* Handle, const char* Iid, void** Out) override
    {
        return QueryHandle(Handle, Iid, Out);
    }

    // FUN_06c2fb50: empty, EAX undefined in retail; 0 here.
    int DACOM_API UpdateMeshInstances(void* /*InstId*/) override
    {
        return 0;
    }

    int DACOM_API QueryGeometry(void* Handle, int /*Lod*/, void* A, void* B, void* /*C*/, int* D,
                         void* /*E*/) override
    {
        if (!VMeshHandleValid(Handle))
            return 0;
        FVMeshPart* Part = static_cast<FVMeshPart*>(Handle);
        if (Part->Data == nullptr)
            return 0;
        const int Mode = (int)((intptr_t)A);
        const unsigned long Flags = (unsigned long)((uintptr_t)B);
        int* Out = D;
        if (Mode != 0 && Mode != 2 && Mode != 3)
            return 0;
        if ((Flags & 0xFFF) != 3 || (Flags & 0x4000) == 0 || Out == nullptr)
            return 0;
        if (Mode == 3)
            *Out = Part->Ref->VertexCount;
        else
            *Out = Part->TriangleCount();
        return 1;
    }

    // LAB_06c2d8f0 -> AL: FUN_06c310a0 copies VMeshRef +0x14 (6 dwords).
    int DACOM_API GetBounds(void* Handle, float /*Lod*/, float* Out) override
    {
        if (!VMeshHandleValid(Handle))
            return 0;
        std::memcpy(Out, static_cast<FVMeshPart*>(Handle)->Ref->Bounds, 6 * sizeof(unsigned long));
        return 1;
    }

    // LAB_06c2da70 -> AL: FUN_06c310f0 copies VMeshRef +0x2C (3 floats).
    int DACOM_API GetCentroid(void* Handle, float /*Lod*/, void* Out) override
    {
        if (!VMeshHandleValid(Handle))
            return 0;
        std::memcpy(Out, &static_cast<FVMeshPart*>(Handle)->Ref->Center, 3 * sizeof(float));
        return 1;
    }

    // LAB_06c2d850: returns false.
    int DACOM_API SplitByPlane(void* /*Handle*/, float* /*A*/, void* /*B*/, void** /*C*/, void** /*D*/,
                         void* /*E*/, void* /*F*/) override
    {
        return 0;
    }

    // LAB_06c2da10 -> AL: draw the part bound by BindMeshInstance (the Handle argument is
    // not read) with the flag word translated: 0x4000 clear -> 0x40, 0x1000 -> 2, 0x8000 -> 0x80.
    int DACOM_API RenderInstance(ICamera* Camera, void* /*Handle*/, InstanceIndex Inst, unsigned long Flags,
                         const Transform* Xform, void* Extra) override
    {
        unsigned long PartFlags = 0;
        if ((Flags & 0x4000) == 0)
            PartFlags = 0x40;
        if ((Flags & 0x1000) != 0)
            PartFlags |= 2;
        if ((Flags & 0x8000) != 0)
            PartFlags |= 0x80;
        return Bound->Draw(Camera, Inst, PartFlags, Xform, static_cast<IMaterial*>(Extra)) ? 1 : 0;
    }

    // LAB_06c2dac0: invalid handle -> -1, else bind it.
    int DACOM_API BindMeshInstance(InstanceIndex /*Inst*/, void* Handle) override
    {
        if (!VMeshHandleValid(Handle))
            return -1;
        Bound = static_cast<FVMeshPart*>(Handle);
        return 0;
    }
};

// LAB_06c2db50 (factory vtable PTR_LAB_06c36414 slot 3). Only a 0x10 AGGDESC whose
// name matches the factory's (else *Out = 0, -3); calloc failure -> *Out = 0, -4. FUN_06c2d720
// then requires AGGDESC +8 and +0xC to be set, otherwise the object is freed, *Out = 0, -2.
GENRESULT DACOM_API VMeshPluginFactoryCreate(FDacomFactory* This, AGGDESC* Desc, void** Out)
{
    FRenderPluginDesc* Extended = reinterpret_cast<FRenderPluginDesc*>(Desc);
    if (Extended->Size != 0x10 || std::strcmp(Extended->Name, This->Name) != 0)
    {
        *Out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    void* Memory = std::calloc(1, sizeof(FVMeshPlugin));
    if (Memory == nullptr)
    {
        *Out = nullptr;
        return GR_OUT_OF_MEMORY;
    }
    FVMeshPlugin* Plugin = new (Memory) FVMeshPlugin();
    Plugin->Bound = nullptr;
    Plugin->RefCount = 1;
    GENRESULT Result = GR_OK;
    if (Extended->Parent == nullptr || Extended->Engine == nullptr)
        Result = GR_INVALID_PARMS;
    if (Result != GR_OK)
    {
        std::free(Plugin);
        *Out = nullptr;
        return Result;
    }
    *Out = Plugin;
    return Result;
}
