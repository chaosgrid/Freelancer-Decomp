// g_BatchedMaterial: the material wrapper that forwards to a queued inner material and records its
// batch bin. CBatchedFace is the IBatchedMaterial face, CBatchedController the controlling
// unknown and CBatchedMaterial the material itself.
//
// The classes are declared in Material.h; the other material classes are in Material.cpp.
//
// Retail: Shading.dll, Src\Shading\Materials\g_BatchedMaterial.cpp.

#include "Material.h"
#include "Port/BitCast.h"
#include "MaterialAnimation.h"
#include "MaterialLibrary.h"
#include "EngBase/EngBase.h"
#include "Render/Slots.h"

#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <string>

CBatchedFace::CBatchedFace() {}

CBatchedMaterial* CBatchedFace::OwnerFromThis()
{
    return reinterpret_cast<CBatchedMaterial*>(((unsigned char*)this -
                                               offsetof(CBatchedMaterial, m_Batched)));
}

Genresult DACOM_API CBatchedFace::QueryInterface(const char* iid, void** out)
{
    CBatchedMaterial* owner = OwnerFromThis();
    if (owner == nullptr)
        return GR_INTERFACE_UNSUPPORTED;
    return owner->QueryInterface(iid, out);
}

unsigned long DACOM_API CBatchedFace::AddRef()
{
    CBatchedMaterial* owner = OwnerFromThis();
    return owner->AddRef();
}

unsigned long DACOM_API CBatchedFace::Release()
{
    CBatchedMaterial* owner = OwnerFromThis();
    return owner->Release();
}

Genresult DACOM_API CBatchedFace::CreateInnerMaterial(void* name)
{
    // LAB_06eb4380: retained controller and borrowed public material are distinct.
    CBatchedMaterial* owner = OwnerFromThis();
    if (owner->m_InnerController != nullptr)
    {
        owner->m_InnerController->Release();
        owner->m_InnerController = nullptr;
    }
    MaterialAggregateDesc desc = {};
    desc.size = sizeof(desc);
    desc.nameAt4 = (const char*)name;
    desc.outerAt8 = this;
    desc.innerOutAtC = (void**)(&owner->m_InnerController);
    desc.extraAt10 = nullptr;
    void* created = nullptr;
    const Genresult result = DACOM_Acquire()->CreateInstance(reinterpret_cast<Aggdesc*>(&desc), &created);
    if (result >= 0)
    {
        if (owner->m_InnerController->QueryInterface(Iids::g_Material,
                                                   (void**)(&owner->m_Inner)) >= 0)
        {
            // Public QI added a reference to this wrapper; retain only inner controller.
            owner->m_Inner->Release();
        }
        else if (created != nullptr)
        {
            (static_cast<IDAComponent*>(created))->Release();
        }
    }
    else
    {
        char message[8192];
        std::sprintf(message, "Batched material references invalid super type (%s)\n",
                     (const char*)name);
        g_Fdump(FDUMP_NOTICE, "%s(%d) : NOTICE:General:%s",
              "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Shading\\Materials\\BatchedMaterial.cpp", 0x159,
              message);
    }
    return GR_OK;
}

Genresult DACOM_API CBatchedFace::SetBatchBin(void* value)
{
    CBatchedMaterial* owner = OwnerFromThis();
    owner->m_BatchBin = (unsigned long)value;
    return GR_OK;
}

Genresult DACOM_API CBatchedFace::GetBatchBin(void** out)
{
    CBatchedMaterial* owner = OwnerFromThis();
    *out = (void*)(owner->m_BatchBin);
    return GR_OK;
}

Genresult DACOM_API CBatchedFace::Bind(MaterialSubmitContext* context)
{
    IMaterial* inner = OwnerFromThis() != nullptr ? OwnerFromThis()->InnerMaterial() : nullptr;
    if (inner == nullptr)
        return GR_GENERIC;
    return inner->Bind(context);
}

Genresult DACOM_API CBatchedFace::Teardown(MaterialSubmitContext* context)
{
    IMaterial* inner = OwnerFromThis() != nullptr ? OwnerFromThis()->InnerMaterial() : nullptr;
    if (inner == nullptr)
        return GR_GENERIC;
    return inner->Teardown(context);
}

Genresult DACOM_API CBatchedFace::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start,
                                        unsigned long count, unsigned long ibStart, unsigned long indexSpan,
                                        unsigned long flags)
{
    IMaterial* inner = OwnerFromThis()->InnerMaterial();
    if (inner == nullptr)
        return GR_GENERIC;
    return inner->Submit(context, primType, start, count, ibStart, indexSpan, flags);
}

CBatchedMaterial::CBatchedMaterial()
    : m_BatchBin(0xFFFFFFFF), m_InnerController(nullptr), m_Inner(nullptr), m_Batcher(nullptr), m_RefCount(1), m_Outer(nullptr)
{
}

CBatchedMaterial::~CBatchedMaterial() noexcept(false)
{
    // FUN_06eb3e50: release the factory controller, then clear the borrowed face.
    if (m_InnerController != nullptr)
    {
        m_InnerController->Release();
        m_InnerController = nullptr;
    }
    m_Inner = nullptr;
}

IMaterial* CBatchedMaterial::InnerMaterial() const
{
    return m_Inner;
}

static_assert(offsetof(CBatchedMaterial, m_Batched) == 0x04, "IBatchedMaterial +4");
static_assert(offsetof(CBatchedMaterial, m_BatchBin) == 0x08, "BatchBin +8");
static_assert(offsetof(CBatchedMaterial, m_InnerController) == 0x0C, "retained controller +C");
static_assert(offsetof(CBatchedMaterial, m_Inner) == 0x10, "inner IMaterial +10");
static_assert(offsetof(CBatchedMaterial, m_Batcher) == 0x14, "batcher +14");

CBatchedMaterial* CBatchedController::OwnerFromThis()
{
    return reinterpret_cast<CBatchedMaterial*>(((unsigned char*)this -
                                               offsetof(CBatchedMaterial, m_Controller)));
}

Genresult DACOM_API CBatchedController::QueryInterface(const char* iid, void** out)
{
    // LAB_06eb4640: interface table DAT_06ed1320 (IMaterial +0, IBatchedMaterial +4).
    CBatchedMaterial* owner = OwnerFromThis();
    IDAComponent* face;
    if (std::strcmp(iid, Iids::g_Material) == 0)
        face = static_cast<IMaterial*>(owner);
    else if (std::strcmp(iid, Iids::g_BatchedMaterial) == 0)
        face = static_cast<IBatchedMaterial*>(&owner->m_Batched);
    else
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    face->AddRef();
    *out = face;
    return GR_OK;
}

unsigned long DACOM_API CBatchedController::AddRef()
{
    return ++OwnerFromThis()->m_RefCount;
}

unsigned long DACOM_API CBatchedController::Release()
{
    CBatchedMaterial* owner = OwnerFromThis();
    if (owner->m_RefCount != 0)
        --owner->m_RefCount;
    const unsigned long remaining = owner->m_RefCount;
    if (remaining != 0)
        return remaining;

    owner->m_RefCount = 1;
    void* storage = owner;
    owner->~CBatchedMaterial();
    // The destructor has already run; release only its storage.
    ::operator delete(storage);
    return remaining;
}

Genresult CBatchedMaterial::InitializeFromDescriptor(MaterialAggregateDesc* desc)
{
    // FUN_06eb3e80; the factory (06eb4530) calls it after publishing the controller.
    m_InnerController = nullptr;
    m_Inner = nullptr;
    m_BatchBin = 0xFFFFFFFF;
    return GR_OK;
}

void CBatchedMaterial::ConfigureAggregation(MaterialAggregateDesc* desc)
{
    m_Outer = desc->outerAt8;
    if (m_Outer != nullptr)
        *desc->innerOutAtC = static_cast<IDAComponent*>(&m_Controller);
}

Genresult DACOM_API CBatchedMaterial::QueryInterface(const char* iid, void** out)
{
    return m_Outer != nullptr ? m_Outer->QueryInterface(iid, out) : m_Controller.QueryInterface(iid, out);
}

unsigned long DACOM_API CBatchedMaterial::AddRef()
{
    return m_Outer != nullptr ? m_Outer->AddRef() : m_Controller.AddRef();
}

unsigned long DACOM_API CBatchedMaterial::Release()
{
    return m_Outer != nullptr ? m_Outer->Release() : m_Controller.Release();
}

Genresult DACOM_API CBatchedMaterial::InnerQueryInterface(const char* iid, void** out)
{
    return m_Controller.QueryInterface(iid, out);
}
unsigned long DACOM_API CBatchedMaterial::InnerAddRef()
{
    return m_Controller.AddRef();
}
unsigned long DACOM_API CBatchedMaterial::InnerRelease()
{
    return m_Controller.Release();
}

Genresult DACOM_API CBatchedMaterial::Initialize(IDAComponent* component)
{
    // FUN_06eb3ea0: direct out-parameter writes persist even on failed QI.
    if (component->QueryInterface(Iids::g_MaterialBatcher, (void**)&m_Batcher) < 0)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : ERROR:General:%s",
              "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Shading\\Materials\\BatchedMaterial.cpp", 0x77,
              "BatchedMaterial: initialize: unable to acquire IID_IMaterialBatcher");
        return GR_GENERIC;
    }
    m_Batcher->Release();
    if (m_Inner == nullptr)
        return GR_GENERIC;
    return m_Inner->Initialize(component);
}

Genresult DACOM_API CBatchedMaterial::LoadFromFileSystem(IFileSystem* fileSystem)
{
    if (m_Inner == nullptr)
        return GR_GENERIC;
    if (!ReadNamedBytes(fileSystem, "Bin", &m_BatchBin, sizeof(m_BatchBin)))
        m_BatchBin = 0xFFFFFFFF;
    return m_Inner->LoadFromFileSystem(fileSystem);
}

Genresult DACOM_API CBatchedMaterial::SaveProperties(IFileSystem* fileSystem)
{
    if (m_Inner == nullptr)
        return GR_GENERIC;
    if (!WriteNamedBytes(fileSystem, "Bin", &m_BatchBin, sizeof(m_BatchBin)))
        m_BatchBin = 0xFFFFFFFF;
    return m_Inner->SaveProperties(fileSystem);
}

Genresult DACOM_API CBatchedMaterial::ApplyVerify(void* context, void* extra)
{
    if (m_Inner == nullptr)
        return GR_GENERIC;
    const Genresult result = m_Inner->ApplyVerify(context, extra);
    // FUN_06eb40f0 caches bit 1 of the low render-flags byte after the first
    // successful verification; m_BatchBin == -1 means not yet cached.
    if (m_BatchBin == 0xFFFFFFFF && result >= 0)
    {
        unsigned long flags = 0;
        m_Inner->GetRenderFlags(&flags);
        m_BatchBin = ((unsigned char)flags >> 1) & 1;
    }
    return result;
}

Genresult DACOM_API CBatchedMaterial::ResolveTextures(float delta)
{
    if (m_Inner == nullptr)
        return GR_GENERIC;
    return m_Inner->ResolveTextures(delta);
}

Genresult DACOM_API CBatchedMaterial::Bind(MaterialSubmitContext* context)
{
    if (m_Inner == nullptr)
        return GR_GENERIC;
    return m_Inner->Bind(context);
}

Genresult DACOM_API CBatchedMaterial::Teardown(MaterialSubmitContext* context)
{
    if (m_Inner == nullptr)
        return GR_GENERIC;
    return m_Inner->Teardown(context);
}

Genresult DACOM_API CBatchedMaterial::Submit(MaterialSubmitContext* context, unsigned long primType, unsigned long start, unsigned long count, unsigned long ibStart, unsigned long indexSpan, unsigned long flags)
{
    // LAB_06eb4180: only the inner material is optional; the batcher is initialized.
    if (m_Inner == nullptr)
        return GR_GENERIC;

    m_Batcher->SelectBin(m_BatchBin);

    unsigned long depthBits = 0;
    if ((flags & MATERIAL_SUBMIT_COMPUTE_DEPTH) != 0)
    {
        // Retail captures both pointers before the lazy math-engine creation.
        const MaterialSubmitContext* submitContext = context;
        const Transform* view = submitContext->view;
        const Vector* translation = &submitContext->world->translation;
        static CI3DMathEngine* gBatchedMathEngine = nullptr; // retail DAT_06ed56c8
        flags |= MATERIAL_SUBMIT_SORT_DEPTH;
        if (gBatchedMathEngine == nullptr)
            gBatchedMathEngine = AcquireMathEngine();
        Vector transformed;
        gBatchedMathEngine->TransformXform(transformed, *view, *translation);
        const float depth = -transformed.z;
        depthBits = BitCast<unsigned long>(depth);
    }
    // Retail re-reads Batcher and Inner after the math call.
    return m_Batcher->Submit(m_Inner, context, primType, start, count, ibStart, indexSpan,
                                                         (void*)depthBits, flags);
}

Genresult DACOM_API CBatchedMaterial::SetName(const char* name)
{
    if (m_Inner == nullptr)
        return GR_GENERIC;
    return m_Inner->SetName(name);
}

Genresult DACOM_API CBatchedMaterial::GetName(char* out, unsigned long size)
{
    if (m_Inner == nullptr)
        return GR_GENERIC;
    return m_Inner->GetName(out, size);
}

Genresult DACOM_API CBatchedMaterial::CopyClassName(char* out, unsigned long size)
{
    if (m_Inner == nullptr)
        return GR_GENERIC;
    return m_Inner->CopyClassName(out, size);
}

Genresult DACOM_API CBatchedMaterial::GetPassCount(int* out)
{
    if (m_Inner == nullptr)
        return GR_GENERIC;
    return m_Inner->GetPassCount(out);
}

Genresult DACOM_API CBatchedMaterial::GetRenderFlags(unsigned long* out)
{
    if (m_Inner == nullptr)
        return GR_GENERIC;
    unsigned long value = 0;
    if (m_Inner->GetRenderFlags(&value) < GR_OK)
        return GR_GENERIC;
    *out = value | MATERIAL_RENDER_BATCHED;
    return GR_OK;
}

Genresult DACOM_API CBatchedMaterial::GetParameterCount(unsigned long* outCount)
{
    if (m_Inner == nullptr)
        return GR_GENERIC;
    return m_Inner->GetParameterCount(outCount);
}

Genresult DACOM_API CBatchedMaterial::GetParameterDescriptor(unsigned long index, void* outDesc)
{
    if (m_Inner == nullptr)
        return GR_GENERIC;
    return m_Inner->GetParameterDescriptor(index, outDesc);
}

Genresult DACOM_API CBatchedMaterial::GetParameterValue(unsigned long index, void* inOutDesc)
{
    if (m_Inner == nullptr)
        return GR_GENERIC;
    return m_Inner->GetParameterValue(index, inOutDesc);
}

Genresult DACOM_API CBatchedMaterial::SetParameterValue(unsigned long index, void* value)
{
    if (m_Inner == nullptr)
        return GR_GENERIC;
    return m_Inner->SetParameterValue(index, value);
}

const char* __thiscall CBatchedMaterial::ClassName()
{
    if (m_Inner != nullptr)
        return m_Inner->ClassName();
    return "BatchedMaterial";
}

void* __thiscall CBatchedMaterial::ScalarDeletingDestructor(unsigned char deleteFlag)
{
    if ((deleteFlag & 1) != 0)
    {
        delete this;
        return nullptr;
    }
    return this;
}

Genresult __thiscall CBatchedMaterial::InitializeFromDescriptor(void* arg)
{
    return GR_OK;
}

Genresult __thiscall CBatchedMaterial::ApplyInitialRenderStates(void* arg)
{
    return GR_OK;
}

Genresult __thiscall CBatchedMaterial::Setup()
{
    if (m_Inner == nullptr)
        return GR_GENERIC;
    return m_Inner->Setup();
}

bool __thiscall CBatchedMaterial::ValueWithinDeclaredRange(unsigned long index, void* entry, void* value)
{
    if (m_Inner == nullptr)
        return false;
    return m_Inner->ValueWithinDeclaredRange(index, entry, value);
}

Genresult __thiscall CBatchedMaterial::StoreParameterValue(unsigned long index, void* entry, void* value)
{
    if (m_Inner == nullptr)
        return GR_GENERIC;
    return m_Inner->StoreParameterValue(index, entry, value);
}

unsigned long __thiscall CBatchedMaterial::GetParameterTable(void** outBase)
{
    if (outBase != nullptr)
        *outBase = nullptr;
    return 0;
}

void* __thiscall CBatchedMaterial::GetParameterAddress(unsigned long index)
{
    return nullptr;
}
