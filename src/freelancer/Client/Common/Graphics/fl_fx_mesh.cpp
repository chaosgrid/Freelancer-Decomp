// The client's alchemy mesh factory and its mesh objects: creation of the factory and of one
// FLFxMesh per mesh particle, and the global factory pointer.
//
// The classes and their retail layout are described in fl_fx_mesh.h.
//
// Retail: freelancer.exe, FLFxMeshFactory and FLFxMesh.

#include "Common/Graphics/fl_fx_mesh.h"

#include "Common/client_cliobj.h"     // Archetype::ReleaseMaterialEntrySlot (FUN_0041b030)
#include "Common/Graphics/client_mesh_load.h"  // CMeshHolder (retail ObjectHandle) and its FUN_00420xxx helpers

#include "Alchemy/Alchemy.h"           // IFxMesh, IFxMeshFactory
#include "Common/Archetype.h"  // Archetype::Load
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "EngBase/EngBase.h"
#include "Render/IRenderPipeline.h"

#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <new>

IFxMeshFactory* g_FLFXMeshFactory = nullptr;

namespace
{
    // Retail keeps DAT_00674cdc as a DACOM smart pointer: static initializer LAB_004f6f80 zeroes
    // it and registers LAB_004f6fa0 through atexit. This guard's destructor is that atexit entry.
    struct FXMeshFactoryAtExit
    {
        ~FXMeshFactoryAtExit()
        {
            if (g_FLFXMeshFactory != nullptr)
            {
                g_FLFXMeshFactory->Release();
                g_FLFXMeshFactory = nullptr;
            }
        }
    };
    FXMeshFactoryAtExit g_FXMeshFactoryAtExit;

    // FUN_004f6ac0's destination: a length and 32 characters, 0x24 bytes.
    struct FXMeshPath
    {
        unsigned length; // +0x00
        char text[32];   // +0x04
    };
    static_assert(sizeof(FXMeshPath) == 0x24, "FUN_004f6ac0 string is 0x24 bytes");

    // s_fx\misc\%s.3db_005d98d0.
    char const g_FXMeshPathFormat[] = "fx\\misc\\%s.3db";

    // FUN_004f6ac0 (cdecl Out, Format, ...): vsprintf into a 0x20-byte local (unbounded).
    void FXMeshPathFormat(FXMeshPath* out, char const* format, ...)
    {
        char buffer[0x20];
        va_list args;
        va_start(args, format);
        vsprintf(buffer, format, args);
        va_end(args);
        size_t length = strlen(buffer);
        if (length >= 0x20)
            length = 0x1f;
        memcpy(out->text, buffer, length);
        out->text[length] = '\0';
        out->length = (unsigned)length;
    }

    // The two render-state guards FUN_004f6970 keeps on its stack (EH states 0 and 1).
    struct FXMeshRenderState
    {
        IRenderPipeline* pipe;
        int state;
        int saved;

        explicit FXMeshRenderState(int inState)
            : pipe(DALib::g_Pipeline), state(inState), saved(0)
        {
            pipe->GetRenderState((D3DRENDERSTATETYPE)state, &saved);
        }

        ~FXMeshRenderState()
        {
            pipe->SetRenderState((D3DRENDERSTATETYPE)state, saved);
        }
    };

    struct CFLFXMesh : IFxMesh, CMeshHolder  // retail: FLFxMesh
    {
        ~CFLFXMesh() override;

        Genresult DACOM_API SetTransform(const Transform* xform) override;
        const Transform* DACOM_API GetTransform() override;
        Genresult DACOM_API Update(void* arg) override;
        Genresult DACOM_API Render(void* camera) override;
        Genresult DACOM_API Destroy() override;
        Genresult DACOM_API Slot8(void* arg) override;
    };
    static_assert(offsetof(CFLFXMesh, m_EngineInstance) == 0x08, "CFLFXMesh +0x04 ObjectHandle base");
    static_assert(sizeof(CFLFXMesh) == 0x14, "CFLFXMesh base is 0x14");

    struct CFLFXMeshComponent : CFLFXMesh
    {
        unsigned long m_RefCount; // +0x14 DAComponent<FLFxMesh>

        CFLFXMeshComponent() : m_RefCount(1) {}

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override;
        unsigned long DACOM_API Release() override;
    };
    static_assert(offsetof(CFLFXMeshComponent, m_EngineInstance) == 0x08, "CFLFXMeshComponent instance +0x08");
    static_assert(offsetof(CFLFXMeshComponent, m_RefCount) == 0x14, "CFLFXMeshComponent reference count +0x14");
    static_assert(sizeof(CFLFXMeshComponent) == 0x18, "CFLFXMeshComponent is operator new(0x18)");

    CFLFXMesh::~CFLFXMesh()
    {
        // FUN_004f6b50 (entered on the ObjectHandle face): FUN_004f6a70 called directly (not
        // through the vtable), then FUN_00420d10.
        CFLFXMesh::Destroy();
    }

    Genresult DACOM_API CFLFXMeshComponent::QueryInterface(const char* iid, void** out)
    {
        // LAB_004f6c20: the one-entry table at 005d9960 {"1.11_IFxMesh", offset 0}.
        if (strcmp(Iids::g_FXMesh, iid) == 0)
        {
            AddRef();
            *out = static_cast<IFxMesh*>(this);
            return GR_OK;
        }
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    unsigned long DACOM_API CFLFXMeshComponent::AddRef()
    {
        // LAB_004f6cd0.
        m_RefCount += 1;
        return m_RefCount;
    }

    unsigned long DACOM_API CFLFXMeshComponent::Release()
    {
        // LAB_004f6ce0: at zero the count is set back to 1 before the scalar deleting destructor
        // (FUN_004f6bc0) runs.
        if (m_RefCount > 0)
            m_RefCount -= 1;
        if (m_RefCount != 0)
            return m_RefCount;
        m_RefCount = 1;
        delete this;
        return 0;
    }

    Genresult DACOM_API CFLFXMesh::SetTransform(const Transform* xform)
    {
        // LAB_004f6910 (RET 8).
        SetMatrix(xform);
        return GR_OK;
    }

    const Transform* DACOM_API CFLFXMesh::GetTransform()
    {
        // LAB_004f6930 (RET 4).
        return CMeshHolder::GetTransform();
    }

    Genresult DACOM_API CFLFXMesh::Update(void* arg)
    {
        // LAB_004f6940 (RET 8).
        DALib::g_Engine->UpdateInstance(m_EngineInstance, 0, arg);
        return GR_OK;
    }

    Genresult DACOM_API CFLFXMesh::Render(void* camera)
    {
        // FUN_004f6970 (RET 8). D3DRS_ZWRITEENABLE (0xe) off.
        FXMeshRenderState zWrite(0xe);
        zWrite.pipe->SetRenderState((D3DRENDERSTATETYPE)zWrite.state, 0);

        // D3DRS_ZFUNC (0x17) = D3DCMP_LESSEQUAL.
        FXMeshRenderState zFunc(0x17);
        zFunc.pipe->SetRenderState((D3DRENDERSTATETYPE)zFunc.state, 4);

        CMeshHolder::Render(camera, 0x100);

        // The guards restore ZFUNC, then ZWRITEENABLE.
        return GR_OK;
    }

    Genresult DACOM_API CFLFXMesh::Destroy()
    {
        // FUN_004f6a70 (RET 4). The auxiliary material entry is left alone.
        Archetype::ReleaseMaterialEntrySlot(&m_MaterialEntry);
        if (m_EngineInstance != INVALID_INSTANCE_INDEX)
        {
            DALib::g_Engine->DestroyInstance(m_EngineInstance);
            m_EngineInstance = INVALID_INSTANCE_INDEX;
        }
        return GR_OK;
    }

    Genresult DACOM_API CFLFXMesh::Slot8(void* /*Arg*/)
    {
        // LAB_004f6ab0.
        return GR_GENERIC;
    }

    struct CFLFXMeshFactory : IFxMeshFactory  // retail: FLFxMeshFactory
    {
        virtual ~CFLFXMeshFactory() {} // FUN_004f6bf0; private implementation slot 4.

        Genresult DACOM_API CreateMesh(void* argA, void* argB, float const* position,
                                  IFxMesh** out) override;
    };
    static_assert(sizeof(CFLFXMeshFactory) == 0x4, "CFLFXMeshFactory abstract base is 0x4");

    struct CFLFXMeshFactoryComponent : CFLFXMeshFactory
    {
        unsigned long m_RefCount; // +0x04 DAComponent<FLFxMeshFactory>

        CFLFXMeshFactoryComponent() : m_RefCount(1) {}

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override;
        unsigned long DACOM_API Release() override;
    };
    static_assert(offsetof(CFLFXMeshFactoryComponent, m_RefCount) == 0x4, "CFLFXMeshFactoryComponent reference count +0x4");
    static_assert(sizeof(CFLFXMeshFactoryComponent) == 0x8, "CFLFXMeshFactoryComponent is operator new(8)");

    Genresult DACOM_API CFLFXMeshFactoryComponent::QueryInterface(const char* iid, void** out)
    {
        // LAB_004f6d10: the one-entry table at 005d9990 {"1.11_IFxMeshFactory", offset 0}.
        if (strcmp(Iids::g_FXMeshFactory, iid) == 0)
        {
            AddRef();
            *out = static_cast<IFxMeshFactory*>(this);
            return GR_OK;
        }
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    unsigned long DACOM_API CFLFXMeshFactoryComponent::AddRef()
    {
        // LAB_0051e8e0 (shared with other DAComponent<> instantiations whose count is at +4).
        m_RefCount += 1;
        return m_RefCount;
    }

    unsigned long DACOM_API CFLFXMeshFactoryComponent::Release()
    {
        // LAB_004f6dc0: as FLFxMesh::Release, but the destructor is this face's own slot 4
        // (FUN_004f6b30).
        if (m_RefCount > 0)
            m_RefCount -= 1;
        if (m_RefCount != 0)
            return m_RefCount;
        m_RefCount = 1;
        delete this;
        return 0;
    }

    Genresult DACOM_API CFLFXMeshFactory::CreateMesh(void* /*ArgA*/, void* /*ArgB*/,
                                               float const* position, IFxMesh** out)
    {
        // FUN_004f6810 (RET 0x14). ArgA and ArgB (alchemy's appearance +0x60 / +0x74) are never
        // read. A failed allocation leaves a null mesh that the success path below would
        // dereference, as in retail.
        CFLFXMeshComponent* const mesh = new (std::nothrow) CFLFXMeshComponent;

        // Retail bug kept: "fx\misc\%s.3db" is formatted with the empty path object itself
        // copied by value as the variadic argument, so %s reads its first dword, 0: the name is
        // always "(null)".
        FXMeshPath path;
        path.length = 0;
        path.text[0] = '\0';
        FXMeshPathFormat(&path, g_FXMeshPathFormat, path);

        // Failure returns 0 with *Out untouched and the new mesh never released.
        long archHandle = 0;
        if (!Archetype::LoadMesh(path.text, &archHandle, nullptr))
            return GR_OK;

        *out = mesh;
        const ArchetypeIndex loaded = archHandle;
        mesh->SetMaterials(path.text, nullptr);
        mesh->BindInstance(loaded);
        mesh->SetPosition(reinterpret_cast<Vector const*>(position));
        DALib::g_Engine->ReleaseHandle(loaded);
        return GR_OK;
    }
}

bool FLFXMeshFactoryCreate(IFxMeshFactory** out)
{
    // FUN_004f67e0 (vtable 005d98bc). True even when the allocation fails.
    CFLFXMeshFactoryComponent* const factory = new (std::nothrow) CFLFXMeshFactoryComponent;
    *out = factory;
    return true;
}
