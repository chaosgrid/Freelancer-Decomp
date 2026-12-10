// The client's alchemy mesh factory and its mesh objects: creation of the factory and of one
// CFLFXMesh per mesh particle, and the global factory pointer.
//
// The classes are described in FLFXMesh.h.
//
// Retail: freelancer.exe, FLFxMeshFactory and FLFxMesh.

#include "FLFXMesh.h"

#include "Common/CliArch.h"
#include "MeshHolder.h"

#include "Alchemy/Alchemy.h"
#include "Common/Archetype.h"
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

// Types and helpers local to this file.
namespace
{
    // The factory pointer is released at exit, as the original's smart pointer does; this
    // guard's destructor is that release.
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

    // FXMeshPathFormat's destination: a length and 32 characters.
    struct FXMeshPath
    {
        unsigned Length;
        char Text[32];
    };

    char const g_FXMeshPathFormat[] = "fx\\misc\\%s.3db";

    // vsprintf into a 0x20-byte local (unbounded).
    // Retail: 0x004f6ac0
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
        memcpy(out->Text, buffer, length);
        out->Text[length] = '\0';
        out->Length = (unsigned)length;
    }

    // A render state saved on construction and restored on destruction; CFLFXMesh::Render
    // keeps two.
    struct FXMeshRenderState
    {
        IRenderPipeline* Pipe;
        int State;
        int Saved;

        explicit FXMeshRenderState(int inState)
            : Pipe(DALib::g_Pipeline), State(inState), Saved(0)
        {
            Pipe->GetRenderState((D3DRENDERSTATETYPE)State, &Saved);
        }

        ~FXMeshRenderState()
        {
            Pipe->SetRenderState((D3DRENDERSTATETYPE)State, Saved);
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

    struct CFLFXMeshComponent : CFLFXMesh
    {
    private:
        unsigned long m_RefCount;

    public:
        CFLFXMeshComponent() : m_RefCount(1) {}

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override;
        unsigned long DACOM_API Release() override;
    };

    // Retail: 0x004f6b50
    CFLFXMesh::~CFLFXMesh()
    {
        // Destroy, then the CMeshHolder destructor.
        Destroy();
    }

    // Retail: 0x004f6c20
    Genresult DACOM_API CFLFXMeshComponent::QueryInterface(const char* iid, void** out)
    {
        // One interface: IFxMesh.
        if (strcmp(Iids::g_FXMesh, iid) == 0)
        {
            AddRef();
            *out = static_cast<IFxMesh*>(this);
            return GR_OK;
        }
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    // Retail: 0x004f6cd0
    unsigned long DACOM_API CFLFXMeshComponent::AddRef()
    {
        m_RefCount += 1;
        return m_RefCount;
    }

    // Retail: 0x004f6ce0
    unsigned long DACOM_API CFLFXMeshComponent::Release()
    {
        // At zero the count is set back to 1 before the object is deleted.
        if (m_RefCount > 0)
            m_RefCount -= 1;
        if (m_RefCount != 0)
            return m_RefCount;
        m_RefCount = 1;
        delete this;
        return 0;
    }

    // Retail: 0x004f6910
    Genresult DACOM_API CFLFXMesh::SetTransform(const Transform* xform)
    {
        SetMatrix(xform);
        return GR_OK;
    }

    // Retail: 0x004f6930
    const Transform* DACOM_API CFLFXMesh::GetTransform()
    {
        return CMeshHolder::GetTransform();
    }

    // Retail: 0x004f6940
    Genresult DACOM_API CFLFXMesh::Update(void* arg)
    {
        DALib::g_Engine->UpdateInstance(EngineInstance, 0, arg);
        return GR_OK;
    }

    // Retail: 0x004f6970
    Genresult DACOM_API CFLFXMesh::Render(void* camera)
    {
        // D3DRS_ZWRITEENABLE (0xe) off.
        FXMeshRenderState zWrite(0xe);
        zWrite.Pipe->SetRenderState((D3DRENDERSTATETYPE)zWrite.State, 0);

        // D3DRS_ZFUNC (0x17) = D3DCMP_LESSEQUAL.
        FXMeshRenderState zFunc(0x17);
        zFunc.Pipe->SetRenderState((D3DRENDERSTATETYPE)zFunc.State, 4);

        CMeshHolder::Render(camera, 0x100);

        // The guards restore ZFUNC, then ZWRITEENABLE.
        return GR_OK;
    }

    // Retail: 0x004f6a70
    Genresult DACOM_API CFLFXMesh::Destroy()
    {
        // The auxiliary material entry is left alone.
        Archetype::ReleaseMaterialEntrySlot(&m_MaterialEntry);
        if (EngineInstance != INVALID_INSTANCE_INDEX)
        {
            DALib::g_Engine->DestroyInstance(EngineInstance);
            EngineInstance = INVALID_INSTANCE_INDEX;
        }
        return GR_OK;
    }

    // Retail: 0x004f6ab0
    Genresult DACOM_API CFLFXMesh::Slot8(void* /*Arg*/)
    {
        return GR_GENERIC;
    }

    struct CFLFXMeshFactory : IFxMeshFactory  // retail: FLFxMeshFactory
    {
        // Retail: 0x004f6bf0
        virtual ~CFLFXMeshFactory() {}

        Genresult DACOM_API CreateMesh(void* argA, void* argB, Vector const* position,
                                  IFxMesh** out) override;
    };

    struct CFLFXMeshFactoryComponent : CFLFXMeshFactory
    {
    private:
        unsigned long m_RefCount;

    public:
        CFLFXMeshFactoryComponent() : m_RefCount(1) {}

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override;
        unsigned long DACOM_API Release() override;
    };

    // Retail: 0x004f6d10
    Genresult DACOM_API CFLFXMeshFactoryComponent::QueryInterface(const char* iid, void** out)
    {
        // One interface: IFxMeshFactory.
        if (strcmp(Iids::g_FXMeshFactory, iid) == 0)
        {
            AddRef();
            *out = static_cast<IFxMeshFactory*>(this);
            return GR_OK;
        }
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    // Retail: 0x0051e8e0
    unsigned long DACOM_API CFLFXMeshFactoryComponent::AddRef()
    {
        m_RefCount += 1;
        return m_RefCount;
    }

    // Retail: 0x004f6dc0
    unsigned long DACOM_API CFLFXMeshFactoryComponent::Release()
    {
        // As CFLFXMeshComponent::Release.
        if (m_RefCount > 0)
            m_RefCount -= 1;
        if (m_RefCount != 0)
            return m_RefCount;
        m_RefCount = 1;
        delete this;
        return 0;
    }

    // Retail: 0x004f6810
    Genresult DACOM_API CFLFXMeshFactory::CreateMesh(void* /*ArgA*/, void* /*ArgB*/,
                                               Vector const* position, IFxMesh** out)
    {
        // ArgA and ArgB (two fields of alchemy's appearance) are never read. A failed
        // allocation leaves a null mesh that the success path below would dereference, as in
        // the original.
        CFLFXMeshComponent* const mesh = new (std::nothrow) CFLFXMeshComponent;

        // As in the original, "fx\misc\%s.3db" is formatted with the empty path object itself
        // copied by value as the variadic argument, so %s reads its first dword, 0: the name is
        // always "(null)".
        FXMeshPath path;
        path.Length = 0;
        path.Text[0] = '\0';
        FXMeshPathFormat(&path, g_FXMeshPathFormat, path);

        // Failure returns 0 with *out untouched and the new mesh never released.
        long archHandle = 0;
        if (!Archetype::LoadMesh(path.Text, &archHandle, nullptr))
            return GR_OK;

        *out = mesh;
        const ArchetypeIndex loaded = archHandle;
        mesh->SetMaterials(path.Text, nullptr);
        mesh->BindInstance(loaded);
        mesh->SetPosition(position);
        DALib::g_Engine->ReleaseHandle(loaded);
        return GR_OK;
    }
} // namespace

// Retail: 0x004f67e0
bool FLFXMeshFactoryCreate(IFxMeshFactory** out)
{
    // True even when the allocation fails.
    CFLFXMeshFactoryComponent* const factory = new (std::nothrow) CFLFXMeshFactoryComponent;
    *out = factory;
    return true;
}
