// BatchedMaterial: the material wrapper that forwards to a queued inner material and records its
// batch bin. FBatchedFace is the IBatchedMaterial face, FBatchedController the controlling
// unknown and FBatchedMaterial the material itself.
//
// The classes are declared in Material.h; the other material classes are in Material.cpp.
//
// Retail: Shading.dll, Src\Shading\Materials\BatchedMaterial.cpp.

#include "Material.h"
#include "bit_cast.h"
#include "MaterialAnimation.h"
#include "MaterialLibrary.h"
#include "engine/engbase.h"
#include "render/slots.h"

#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <string>

FBatchedFace::FBatchedFace() {}

FBatchedMaterial* FBatchedFace::OwnerFromThis()
{
    return reinterpret_cast<FBatchedMaterial*>(((unsigned char*)this -
                                               offsetof(FBatchedMaterial, Batched)));
}

GENRESULT DACOM_API FBatchedFace::QueryInterface(const char* Iid, void** Out)
{
    FBatchedMaterial* Owner = OwnerFromThis();
    if (Owner == nullptr)
        return GR_INTERFACE_UNSUPPORTED;
    return Owner->QueryInterface(Iid, Out);
}

unsigned long DACOM_API FBatchedFace::AddRef()
{
    FBatchedMaterial* Owner = OwnerFromThis();
    return Owner->AddRef();
}

unsigned long DACOM_API FBatchedFace::Release()
{
    FBatchedMaterial* Owner = OwnerFromThis();
    return Owner->Release();
}

GENRESULT DACOM_API FBatchedFace::CreateInnerMaterial(void* Name)
{
    // LAB_06eb4380: retained controller and borrowed public material are distinct.
    FBatchedMaterial* Owner = OwnerFromThis();
    if (Owner->InnerController != nullptr)
    {
        Owner->InnerController->Release();
        Owner->InnerController = nullptr;
    }
    FMaterialAggregateDesc Desc = {};
    Desc.Size = sizeof(Desc);
    Desc.NameAt4 = (const char*)Name;
    Desc.OuterAt8 = this;
    Desc.InnerOutAtC = (void**)(&Owner->InnerController);
    Desc.ExtraAt10 = nullptr;
    void* Created = nullptr;
    const GENRESULT Result = DACOM_Acquire()->CreateInstance(reinterpret_cast<AGGDESC*>(&Desc), &Created);
    if (Result >= 0)
    {
        if (Owner->InnerController->QueryInterface(Iids::Material,
                                                   (void**)(&Owner->Inner)) >= 0)
        {
            // Public QI added a reference to this wrapper; retain only inner controller.
            Owner->Inner->Release();
        }
        else if (Created != nullptr)
        {
            (static_cast<IDAComponent*>(Created))->Release();
        }
    }
    else
    {
        char Message[8192];
        std::sprintf(Message, "Batched material references invalid super type (%s)\n",
                     (const char*)Name);
        FDUMP(kFdumpNotice, "%s(%d) : NOTICE:General:%s",
              "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Shading\\Materials\\BatchedMaterial.cpp", 0x159,
              Message);
    }
    return GR_OK;
}

GENRESULT DACOM_API FBatchedFace::SetBatchBin(void* Value)
{
    FBatchedMaterial* Owner = OwnerFromThis();
    Owner->BatchBin = (unsigned long)Value;
    return GR_OK;
}

GENRESULT DACOM_API FBatchedFace::GetBatchBin(void** Out)
{
    FBatchedMaterial* Owner = OwnerFromThis();
    *Out = (void*)(Owner->BatchBin);
    return GR_OK;
}

GENRESULT DACOM_API FBatchedFace::Bind(FMaterialSubmitContext* Context)
{
    IMaterial* Inner = OwnerFromThis() != nullptr ? OwnerFromThis()->InnerMaterial() : nullptr;
    if (Inner == nullptr)
        return GR_GENERIC;
    return Inner->Bind(Context);
}

GENRESULT DACOM_API FBatchedFace::Teardown(FMaterialSubmitContext* Context)
{
    IMaterial* Inner = OwnerFromThis() != nullptr ? OwnerFromThis()->InnerMaterial() : nullptr;
    if (Inner == nullptr)
        return GR_GENERIC;
    return Inner->Teardown(Context);
}

GENRESULT DACOM_API FBatchedFace::Submit(FMaterialSubmitContext* Context, unsigned long PrimType, unsigned long Start,
                                        unsigned long Count, unsigned long IbStart, unsigned long IndexSpan,
                                        unsigned long Flags)
{
    IMaterial* Inner = OwnerFromThis()->InnerMaterial();
    if (Inner == nullptr)
        return GR_GENERIC;
    return Inner->Submit(Context, PrimType, Start, Count, IbStart, IndexSpan, Flags);
}

FBatchedMaterial::FBatchedMaterial()
    : BatchBin(0xFFFFFFFF), InnerController(nullptr), Inner(nullptr), Batcher(nullptr), RefCount(1), Outer(nullptr)
{
}

FBatchedMaterial::~FBatchedMaterial() noexcept(false)
{
    // FUN_06eb3e50: release the factory controller, then clear the borrowed face.
    if (InnerController != nullptr)
    {
        InnerController->Release();
        InnerController = nullptr;
    }
    Inner = nullptr;
}

IMaterial* FBatchedMaterial::InnerMaterial() const
{
    return Inner;
}

static_assert(offsetof(FBatchedMaterial, Batched) == 0x04, "IBatchedMaterial +4");
static_assert(offsetof(FBatchedMaterial, BatchBin) == 0x08, "BatchBin +8");
static_assert(offsetof(FBatchedMaterial, InnerController) == 0x0C, "retained controller +C");
static_assert(offsetof(FBatchedMaterial, Inner) == 0x10, "inner IMaterial +10");
static_assert(offsetof(FBatchedMaterial, Batcher) == 0x14, "batcher +14");

FBatchedMaterial* FBatchedController::OwnerFromThis()
{
    return reinterpret_cast<FBatchedMaterial*>(((unsigned char*)this -
                                               offsetof(FBatchedMaterial, Controller)));
}

GENRESULT DACOM_API FBatchedController::QueryInterface(const char* Iid, void** Out)
{
    // LAB_06eb4640: interface table DAT_06ed1320 (IMaterial +0, IBatchedMaterial +4).
    FBatchedMaterial* Owner = OwnerFromThis();
    IDAComponent* Face;
    if (std::strcmp(Iid, Iids::Material) == 0)
        Face = static_cast<IMaterial*>(Owner);
    else if (std::strcmp(Iid, Iids::BatchedMaterial) == 0)
        Face = static_cast<IBatchedMaterial*>(&Owner->Batched);
    else
    {
        *Out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    Face->AddRef();
    *Out = Face;
    return GR_OK;
}

unsigned long DACOM_API FBatchedController::AddRef()
{
    return ++OwnerFromThis()->RefCount;
}

unsigned long DACOM_API FBatchedController::Release()
{
    FBatchedMaterial* Owner = OwnerFromThis();
    if (Owner->RefCount != 0)
        --Owner->RefCount;
    const unsigned long Remaining = Owner->RefCount;
    if (Remaining != 0)
        return Remaining;

    Owner->RefCount = 1;
    void* Storage = Owner;
    Owner->~FBatchedMaterial();
    // The destructor has already run; release only its storage.
    ::operator delete(Storage);
    return Remaining;
}

GENRESULT FBatchedMaterial::InitializeFromDescriptor(FMaterialAggregateDesc* Desc)
{
    // FUN_06eb3e80; the factory (06eb4530) calls it after publishing the controller.
    InnerController = nullptr;
    Inner = nullptr;
    BatchBin = 0xFFFFFFFFu;
    return GR_OK;
}

void FBatchedMaterial::ConfigureAggregation(FMaterialAggregateDesc* Desc)
{
    Outer = Desc->OuterAt8;
    if (Outer != nullptr)
        *Desc->InnerOutAtC = static_cast<IDAComponent*>(&Controller);
}

GENRESULT DACOM_API FBatchedMaterial::QueryInterface(const char* Iid, void** Out)
{
    return Outer != nullptr ? Outer->QueryInterface(Iid, Out) : Controller.QueryInterface(Iid, Out);
}

unsigned long DACOM_API FBatchedMaterial::AddRef()
{
    return Outer != nullptr ? Outer->AddRef() : Controller.AddRef();
}

unsigned long DACOM_API FBatchedMaterial::Release()
{
    return Outer != nullptr ? Outer->Release() : Controller.Release();
}

GENRESULT DACOM_API FBatchedMaterial::InnerQueryInterface(const char* Iid, void** Out)
{
    return Controller.QueryInterface(Iid, Out);
}
unsigned long DACOM_API FBatchedMaterial::InnerAddRef()
{
    return Controller.AddRef();
}
unsigned long DACOM_API FBatchedMaterial::InnerRelease()
{
    return Controller.Release();
}

GENRESULT DACOM_API FBatchedMaterial::Initialize(IDAComponent* Component)
{
    // FUN_06eb3ea0: direct out-parameter writes persist even on failed QI.
    if (Component->QueryInterface(Iids::MaterialBatcher, (void**)&Batcher) < 0)
    {
        FDUMP(kFdumpError, "%s(%d) : ERROR:General:%s",
              "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\Shading\\Materials\\BatchedMaterial.cpp", 0x77,
              "BatchedMaterial: initialize: unable to acquire IID_IMaterialBatcher");
        return GR_GENERIC;
    }
    Batcher->Release();
    if (Inner == nullptr)
        return GR_GENERIC;
    return Inner->Initialize(Component);
}

GENRESULT DACOM_API FBatchedMaterial::LoadFromFileSystem(IFileSystem* FileSystem)
{
    if (Inner == nullptr)
        return GR_GENERIC;
    if (!ReadNamedBytes(FileSystem, "Bin", &BatchBin, sizeof(BatchBin)))
        BatchBin = 0xFFFFFFFF;
    return Inner->LoadFromFileSystem(FileSystem);
}

GENRESULT DACOM_API FBatchedMaterial::SaveProperties(IFileSystem* FileSystem)
{
    if (Inner == nullptr)
        return GR_GENERIC;
    if (!WriteNamedBytes(FileSystem, "Bin", &BatchBin, sizeof(BatchBin)))
        BatchBin = 0xFFFFFFFF;
    return Inner->SaveProperties(FileSystem);
}

GENRESULT DACOM_API FBatchedMaterial::ApplyVerify(void* Context, void* Extra)
{
    if (Inner == nullptr)
        return GR_GENERIC;
    const GENRESULT Result = Inner->ApplyVerify(Context, Extra);
    // FUN_06eb40f0 caches bit 1 of the low render-flags byte after the first
    // successful verification; BatchBin == -1 means not yet cached.
    if (BatchBin == 0xFFFFFFFF && Result >= 0)
    {
        unsigned long Flags = 0;
        Inner->GetRenderFlags(&Flags);
        BatchBin = ((unsigned char)Flags >> 1) & 1;
    }
    return Result;
}

GENRESULT DACOM_API FBatchedMaterial::ResolveTextures(float Delta)
{
    if (Inner == nullptr)
        return GR_GENERIC;
    return Inner->ResolveTextures(Delta);
}

GENRESULT DACOM_API FBatchedMaterial::Bind(FMaterialSubmitContext* Context)
{
    if (Inner == nullptr)
        return GR_GENERIC;
    return Inner->Bind(Context);
}

GENRESULT DACOM_API FBatchedMaterial::Teardown(FMaterialSubmitContext* Context)
{
    if (Inner == nullptr)
        return GR_GENERIC;
    return Inner->Teardown(Context);
}

GENRESULT DACOM_API FBatchedMaterial::Submit(FMaterialSubmitContext* Context, unsigned long PrimType, unsigned long Start, unsigned long Count, unsigned long IbStart, unsigned long IndexSpan, unsigned long Flags)
{
    // LAB_06eb4180: only the inner material is optional; the batcher is initialized.
    if (Inner == nullptr)
        return GR_GENERIC;

    Batcher->SelectBin(BatchBin);

    unsigned long DepthBits = 0;
    if ((Flags & kMaterialSubmitComputeDepth) != 0)
    {
        // Retail captures both pointers before the lazy math-engine creation.
        const FMaterialSubmitContext* SubmitContext = Context;
        const Transform* View = SubmitContext->View;
        const Vector* Translation = &SubmitContext->World->Translation;
        static I3DMathEngine* GBatchedMathEngine = nullptr; // retail DAT_06ed56c8
        Flags |= kMaterialSubmitSortDepth;
        if (GBatchedMathEngine == nullptr)
            GBatchedMathEngine = AcquireMathEngine();
        Vector Transformed;
        GBatchedMathEngine->TransformXform(Transformed, *View, *Translation);
        const float Depth = -Transformed.z;
        DepthBits = BitCast<unsigned long>(Depth);
    }
    // Retail re-reads Batcher and Inner after the math call.
    return Batcher->Submit(Inner, Context, PrimType, Start, Count, IbStart, IndexSpan,
                                                         (void*)DepthBits, Flags);
}

GENRESULT DACOM_API FBatchedMaterial::SetName(const char* Name)
{
    if (Inner == nullptr)
        return GR_GENERIC;
    return Inner->SetName(Name);
}

GENRESULT DACOM_API FBatchedMaterial::GetName(char* Out, unsigned long Size)
{
    if (Inner == nullptr)
        return GR_GENERIC;
    return Inner->GetName(Out, Size);
}

GENRESULT DACOM_API FBatchedMaterial::CopyClassName(char* Out, unsigned long Size)
{
    if (Inner == nullptr)
        return GR_GENERIC;
    return Inner->CopyClassName(Out, Size);
}

GENRESULT DACOM_API FBatchedMaterial::GetPassCount(int* Out)
{
    if (Inner == nullptr)
        return GR_GENERIC;
    return Inner->GetPassCount(Out);
}

GENRESULT DACOM_API FBatchedMaterial::GetRenderFlags(unsigned long* Out)
{
    if (Inner == nullptr)
        return GR_GENERIC;
    unsigned long Value = 0;
    if (Inner->GetRenderFlags(&Value) < GR_OK)
        return GR_GENERIC;
    *Out = Value | kMaterialRenderBatched;
    return GR_OK;
}

GENRESULT DACOM_API FBatchedMaterial::GetParameterCount(unsigned long* OutCount)
{
    if (Inner == nullptr)
        return GR_GENERIC;
    return Inner->GetParameterCount(OutCount);
}

GENRESULT DACOM_API FBatchedMaterial::GetParameterDescriptor(unsigned long Index, void* OutDesc)
{
    if (Inner == nullptr)
        return GR_GENERIC;
    return Inner->GetParameterDescriptor(Index, OutDesc);
}

GENRESULT DACOM_API FBatchedMaterial::GetParameterValue(unsigned long Index, void* InOutDesc)
{
    if (Inner == nullptr)
        return GR_GENERIC;
    return Inner->GetParameterValue(Index, InOutDesc);
}

GENRESULT DACOM_API FBatchedMaterial::SetParameterValue(unsigned long Index, void* Value)
{
    if (Inner == nullptr)
        return GR_GENERIC;
    return Inner->SetParameterValue(Index, Value);
}

const char* __thiscall FBatchedMaterial::ClassName()
{
    if (Inner != nullptr)
        return Inner->ClassName();
    return "BatchedMaterial";
}

void* __thiscall FBatchedMaterial::ScalarDeletingDestructor(unsigned char bDelete)
{
    if ((bDelete & 1) != 0)
    {
        delete this;
        return nullptr;
    }
    return this;
}

GENRESULT __thiscall FBatchedMaterial::InitializeFromDescriptor(void* Arg)
{
    return GR_OK;
}

GENRESULT __thiscall FBatchedMaterial::ApplyInitialRenderStates(void* Arg)
{
    return GR_OK;
}

GENRESULT __thiscall FBatchedMaterial::Setup()
{
    if (Inner == nullptr)
        return GR_GENERIC;
    return Inner->Setup();
}

bool __thiscall FBatchedMaterial::ValueWithinDeclaredRange(unsigned long Index, void* Entry, void* Value)
{
    if (Inner == nullptr)
        return false;
    return Inner->ValueWithinDeclaredRange(Index, Entry, Value);
}

GENRESULT __thiscall FBatchedMaterial::StoreParameterValue(unsigned long Index, void* Entry, void* Value)
{
    if (Inner == nullptr)
        return GR_GENERIC;
    return Inner->StoreParameterValue(Index, Entry, Value);
}

unsigned long __thiscall FBatchedMaterial::GetParameterTable(void** OutBase)
{
    if (OutBase != nullptr)
        *OutBase = nullptr;
    return 0;
}

void* __thiscall FBatchedMaterial::GetParameterAddress(unsigned long Index)
{
    return nullptr;
}
