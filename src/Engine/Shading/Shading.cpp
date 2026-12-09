// DllMain and component registration of the Shading module: the texture library, material
// library, material batcher, material animation and batched material services, and the sixteen
// material classes under their registered names, in retail registration order.
//
// Retail: Shading.dll.

#include "Material.h"
#include "MaterialAnimation.h"
#include "MaterialBatcher.h"
#include "MaterialLibrary.h"
#include "ShadingInternal.h"
#include "TextureLibrary.h"
#include "DACOM/DacomComponentFactory.h"

// Types and helpers local to this file.
namespace
{
    // The part every Shading component factory shares: retail's 0xC-byte object {vtable,
    // reference count, registered name}. QueryInterface (LAB_06eb1050), AddRef (06ecb930) and
    // Release (FUN_06eb1090) are one body for all 21 factory classes; each class adds only its
    // CreateInstance.
    using CComponentFactory = CDacomComponentFactory;

    // The sixteen material factory classes, one per material class. Each retail CreateInstance is
    // this body with the class's constructor inlined: Atmosphere 06eb10c0, BtDetailMap 06eb4840,
    // BtDetailMapTwo 06eb5430, g_DcDtEt 06eb5c70, DetailMap2Pass 06eb6670, DetailMap 06eb7b90,
    // g_EcEt 06eb8630, g_EcEtTwo 06eb8c40, IllumDetailMap 06eb9260, g_LightMap 06eba400,
    // Masked2DetailMap 06ebaca0, Nebula 06ebc2b0, g_NebulaTwo 06ebc800, Null 06ebce10,
    // SinglePass (the four g_DcDt names) 06ebd2d0, SinglePassTwo (the four g_DcDt*Two names) 06ebde50.
    template <class MaterialType>
    class CMaterialFactory final : public CComponentFactory
    {
    public:
        using CComponentFactory::CComponentFactory;

        Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override
        {
            if (desc->Size != sizeof(AggregatedComponentDesc) ||
                std::strcmp(desc->InterfaceName, Name) != 0)
            {
                *instance = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }
            AggregatedComponentDesc* materialDesc = static_cast<AggregatedComponentDesc*>(desc);
            CMaterialObject<MaterialType>* material = new (std::nothrow) CMaterialObject<MaterialType>();
            if (material == nullptr)
            {
                *instance = nullptr;
                return GR_OUT_OF_MEMORY;
            }
            material->ConfigureAggregation(materialDesc);
            const Genresult result = material->InitializeFromDescriptor(materialDesc);
            if (result != GR_OK)
            {
                if (materialDesc->InnerOut != nullptr)
                    *materialDesc->InnerOut = nullptr;
                delete material;
                *instance = nullptr;
                return result;
            }
            *instance = static_cast<IMaterial*>(material);
            return result;
        }
    };

    // "g_BatchedMaterial" (factory vtable 06ed1310).
    class CBatchedMaterialFactory final : public CComponentFactory
    {
    public:
        using CComponentFactory::CComponentFactory;

        Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override
        {
            // 06eb4530: FUN_06eb3e80 runs after the controller is published.
            if (desc->Size != sizeof(AggregatedComponentDesc) ||
                std::strcmp(desc->InterfaceName, Name) != 0)
            {
                *instance = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }
            AggregatedComponentDesc* batchedDesc = static_cast<AggregatedComponentDesc*>(desc);
            CBatchedMaterial* batched = new (std::nothrow) CBatchedMaterial();
            if (batched == nullptr)
            {
                *instance = nullptr;
                return GR_OUT_OF_MEMORY;
            }
            batched->ConfigureAggregation(batchedDesc);
            const Genresult result = batched->InitializeFromDescriptor(batchedDesc);
            if (result != GR_OK)
            {
                if (batchedDesc->InnerOut != nullptr)
                    *batchedDesc->InnerOut = nullptr;
                delete batched;
                *instance = nullptr;
                return result;
            }
            *instance = static_cast<IMaterial*>(batched);
            return result;
        }
    };

    // "g_TextureLibrary" (factory vtable 06ed29ec).
    class CTextureLibraryFactory final : public CComponentFactory
    {
    public:
        using CComponentFactory::CComponentFactory;

        Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override
        {
            // FUN_06ec6760: descriptor initialization is distinct from aggregate Initialize.
            if (desc->Size != sizeof(AggregatedComponentDesc) ||
                std::strcmp(desc->InterfaceName, Name) != 0)
            {
                *instance = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }
            AggregatedComponentDesc* textureDesc = static_cast<AggregatedComponentDesc*>(desc);
            CTextureLibrary* texture = new (std::nothrow) CTextureLibrary();
            if (texture == nullptr)
            {
                *instance = nullptr;
                return GR_OUT_OF_MEMORY;
            }
            texture->AttachOuter(textureDesc->Outer, textureDesc->InnerOut);
            const Genresult result = texture->InitializeFromDescriptor(textureDesc);
            if (result != GR_OK)
            {
                if (textureDesc->InnerOut != nullptr)
                    *textureDesc->InnerOut = nullptr;
                delete texture;
                *instance = nullptr;
                return result;
            }
            *instance = static_cast<ITextureLibrary2*>(texture);
            return result;
        }
    };

    // "g_MaterialAnimation" (factory vtable 06ed2b2c).
    class CMaterialAnimationFactory final : public CComponentFactory
    {
    public:
        using CComponentFactory::CComponentFactory;

        // Retail: 0x06ec6d40
        Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override
        {
            if (desc->Size != sizeof(AggregatedComponentDesc) ||
                std::strcmp(desc->InterfaceName, Name) != 0)
            {
                *instance = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }
            AggregatedComponentDesc* animationDesc = static_cast<AggregatedComponentDesc*>(desc);
            CMaterialAnimation* animation = new (std::nothrow) CMaterialAnimation();
            if (animation == nullptr)
            {
                *instance = nullptr;
                return GR_OUT_OF_MEMORY;
            }
            animation->AttachOuter(animationDesc->Outer, animationDesc->InnerOut);
            *instance = static_cast<IMatAnimLibrary*>(animation);
            return GR_OK;
        }
    };

    // "g_MaterialBatcher" (factory vtable 06ed2c1c).
    class CMaterialBatcherFactory final : public CComponentFactory
    {
    public:
        using CComponentFactory::CComponentFactory;

        Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override
        {
            // FUN_06ecb940: controller publication precedes descriptor init.
            if (desc->Size != sizeof(AggregatedComponentDesc) ||
                std::strcmp(desc->InterfaceName, Name) != 0)
            {
                *instance = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }
            AggregatedComponentDesc* batcherDesc = static_cast<AggregatedComponentDesc*>(desc);
            CMaterialBatcher* batcher = new (std::nothrow) CMaterialBatcher();
            if (batcher == nullptr)
            {
                *instance = nullptr;
                return GR_OUT_OF_MEMORY;
            }
            batcher->AttachOuter(batcherDesc->Outer, batcherDesc->InnerOut);
            const Genresult result = batcher->InitializeFromDescriptor(batcherDesc);
            if (result != GR_OK)
            {
                if (batcherDesc->InnerOut != nullptr)
                    *batcherDesc->InnerOut = nullptr;
                delete batcher;
                *instance = nullptr;
                return result;
            }
            *instance = static_cast<IMaterialBatcher2*>(batcher);
            return result;
        }
    };

    // "MaterialLibrary" (factory vtable 06ed2e60).
    class CMaterialLibraryFactory final : public CComponentFactory
    {
    public:
        using CComponentFactory::CComponentFactory;

        Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override
        {
            // 06eceff0: the nondelegating face is published only when aggregated;
            // descriptor initialization runs either way.
            if (desc->Size != sizeof(AggregatedComponentDesc) ||
                std::strcmp(desc->InterfaceName, Name) != 0)
            {
                *instance = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }
            AggregatedComponentDesc* libraryDesc = static_cast<AggregatedComponentDesc*>(desc);
            CMaterialLibrary* library = new (std::nothrow) CMaterialLibrary();
            if (library == nullptr)
            {
                *instance = nullptr;
                return GR_OUT_OF_MEMORY;
            }
            library->AttachOuter(libraryDesc->Outer, libraryDesc->InnerOut);
            const Genresult result = library->InitializeFromDescriptor(libraryDesc);
            if (result != GR_OK)
            {
                if (libraryDesc->InnerOut != nullptr)
                    *libraryDesc->InnerOut = nullptr;
                delete library;
                *instance = nullptr;
                return result;
            }
            *instance = static_cast<IMaterialLibrary*>(library);
            return result;
        }
    };

    // Only the texture registration acquires before allocation.
    // Retail: 0x06ec3810
    void RegisterTextureLibraryComponent()
    {
        ICOManager* manager = DACOM_Acquire();
        if (manager == nullptr)
            return;
        CTextureLibraryFactory* factory = new (std::nothrow) CTextureLibraryFactory("TextureLibrary");
        if (factory == nullptr)
            return;
        // Opaque priority token: keep const removal explicit.
        manager->RegisterComponent(factory, factory->Name, const_cast<void*>(g_RegisterPriority));
        factory->Release();
    }

    // Each of the 26 registration callees of FUN_06ecf440 is this body with its own factory
    // class and name; they allocate before acquiring the manager.
    template <class FactoryType>
    bool RegisterComponent(const char* name)
    {
        FactoryType* factory = new (std::nothrow) FactoryType(name);
        if (factory == nullptr)
            return false;
        ICOManager* manager = DACOM_Acquire();
        // Opaque priority token: keep const removal explicit.
        manager->RegisterComponent(factory, factory->Name, const_cast<void*>(g_RegisterPriority));
        factory->Release();
        return true;
    }

    template <class MaterialType>
    bool RegisterMaterial(const char* name)
    {
        return RegisterComponent<CMaterialFactory<MaterialType>>(name);
    }

    void RegisterMaterialComponents()
    {
        // FUN_06ecf440, in retail order; each line's address is its registration function.
        RegisterComponent<CMaterialLibraryFactory>("MaterialLibrary");
        RegisterComponent<CMaterialBatcherFactory>("MaterialBatcher");
        RegisterComponent<CMaterialAnimationFactory>("MaterialAnimation");
        RegisterComponent<CBatchedMaterialFactory>("BatchedMaterial");
        RegisterMaterial<CSinglePassMaterial>("DcDtEcOcOt");
        RegisterMaterial<CSinglePassTwoMaterial>("DcDtEcOcOtTwo");
        RegisterMaterial<CSinglePassMaterial>("DcDtEc");
        RegisterMaterial<CSinglePassTwoMaterial>("DcDtEcTwo");
        RegisterMaterial<CDcDtEtMaterial>("DcDtEt");
        RegisterMaterial<CSinglePassMaterial>("DcDt");
        RegisterMaterial<CSinglePassTwoMaterial>("DcDtTwo");
        RegisterMaterial<CSinglePassMaterial>("DcDtOcOt");
        RegisterMaterial<CSinglePassTwoMaterial>("DcDtOcOtTwo");
        RegisterMaterial<CEcEtMaterial>("EcEt");
        RegisterMaterial<CEcEtTwoMaterial>("EcEtTwo");
        ActivateMaterialGlobalRecord(2);
        ActivateMaterialGlobalRecord(1);

        RegisterMaterial<CAtmosphereMaterial>("AtmosphereMaterial");
        RegisterMaterial<CNebulaMaterial>("Nebula");
        RegisterMaterial<CNebulaTwoMaterial>("NebulaTwo");
        RegisterMaterial<CNullMaterial>("NullMaterial");
        RegisterMaterial<CFLightMapMaterial>("LightMap");
        ActivateMaterialGlobalRecord(3);

        RegisterMaterial<CDetailMapMaterial>("DetailMapMaterial");
        RegisterMaterial<CDetailMap2PassMaterial>("DetailMap2Dm1Msk2PassMaterial");
        RegisterMaterial<CMasked2DetailMapMaterial>("Masked2DetailMapMaterial");
        RegisterMaterial<CIllumDetailMapMaterial>("IllumDetailMapMaterial");
        ActivateMaterialGlobalRecord(0);
        RegisterMaterial<CBtDetailMapMaterial>("BtDetailMapMaterial");
        RegisterMaterial<CBtDetailMapTwoMaterial>("BtDetailMapTwoMaterial");
    }
} // namespace

void RegisterShadingComponents()
{
    RegisterTextureLibraryComponent();
    RegisterMaterialComponents();
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID /*Reserved*/)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(instance);
        RegisterShadingComponents();
    }
    return TRUE;
}
