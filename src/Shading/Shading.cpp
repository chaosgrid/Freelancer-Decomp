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
#include "DACOM/DacomComponentFactory.h"   // CDacomComponentFactory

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

        Genresult DACOM_API CreateInstance(Aggdesc* desc, void** instance) override
        {
            MaterialAggregateDesc* materialDesc = reinterpret_cast<MaterialAggregateDesc*>(desc);
            if (materialDesc->size != sizeof(MaterialAggregateDesc) ||
                std::strcmp(materialDesc->nameAt4, m_Name) != 0)
            {
                *instance = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }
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
                if (materialDesc->innerOutAtC != nullptr)
                    *materialDesc->innerOutAtC = nullptr;
                material->ScalarDeletingDestructor(1);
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

        Genresult DACOM_API CreateInstance(Aggdesc* desc, void** instance) override
        {
            // 06eb4530: FUN_06eb3e80 runs after the controller is published.
            MaterialAggregateDesc* batchedDesc = reinterpret_cast<MaterialAggregateDesc*>(desc);
            if (batchedDesc->size != sizeof(MaterialAggregateDesc) ||
                std::strcmp(batchedDesc->nameAt4, m_Name) != 0)
            {
                *instance = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }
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
                if (batchedDesc->innerOutAtC != nullptr)
                    *batchedDesc->innerOutAtC = nullptr;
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

        Genresult DACOM_API CreateInstance(Aggdesc* desc, void** instance) override
        {
            // FUN_06ec6760: descriptor initialization is distinct from aggregate Initialize.
            SystemAggDesc* textureDesc = reinterpret_cast<SystemAggDesc*>(desc);
            if (textureDesc->size != sizeof(SystemAggDesc) ||
                std::strcmp(textureDesc->name, m_Name) != 0)
            {
                *instance = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }
            CTextureLibrary* texture = new (std::nothrow) CTextureLibrary();
            if (texture == nullptr)
            {
                *instance = nullptr;
                return GR_OUT_OF_MEMORY;
            }
            texture->m_Outer = textureDesc->outer;
            if (texture->m_Outer != nullptr)
                *textureDesc->innerOut = static_cast<IDAComponent*>(&texture->m_Controller);
            const Genresult result = texture->InitializeFromDescriptor(textureDesc);
            if (result != GR_OK)
            {
                if (textureDesc->innerOut != nullptr)
                    *textureDesc->innerOut = nullptr;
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

        Genresult DACOM_API CreateInstance(Aggdesc* desc, void** instance) override
        {
            // LAB_06ec6d40.
            MaterialAggregateDesc* animationDesc = reinterpret_cast<MaterialAggregateDesc*>(desc);
            if (animationDesc->size != sizeof(MaterialAggregateDesc) ||
                std::strcmp(animationDesc->nameAt4, m_Name) != 0)
            {
                *instance = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }
            CMaterialAnimation* animation = new (std::nothrow) CMaterialAnimation();
            if (animation == nullptr)
            {
                *instance = nullptr;
                return GR_OUT_OF_MEMORY;
            }
            animation->m_Outer = animationDesc->outerAt8;
            if (animation->m_Outer != nullptr)
                *animationDesc->innerOutAtC = static_cast<IDAComponent*>(&animation->m_Controller);
            *instance = static_cast<IMatAnimLibrary*>(animation);
            return GR_OK;
        }
    };

    // "g_MaterialBatcher" (factory vtable 06ed2c1c).
    class CMaterialBatcherFactory final : public CComponentFactory
    {
    public:
        using CComponentFactory::CComponentFactory;

        Genresult DACOM_API CreateInstance(Aggdesc* desc, void** instance) override
        {
            // FUN_06ecb940: controller publication precedes descriptor init.
            MaterialAggregateDesc* batcherDesc = reinterpret_cast<MaterialAggregateDesc*>(desc);
            if (batcherDesc->size != sizeof(MaterialAggregateDesc) ||
                std::strcmp(batcherDesc->nameAt4, m_Name) != 0)
            {
                *instance = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }
            CMaterialBatcher* batcher = new (std::nothrow) CMaterialBatcher();
            if (batcher == nullptr)
            {
                *instance = nullptr;
                return GR_OUT_OF_MEMORY;
            }
            batcher->m_ControllingUnknown = batcherDesc->outerAt8 != nullptr
                ? batcherDesc->outerAt8 : static_cast<IDAComponent*>(&batcher->m_Controller);
            if (batcherDesc->outerAt8 != nullptr)
                *batcherDesc->innerOutAtC = static_cast<IDAComponent*>(&batcher->m_Controller);
            const Genresult result = batcher->InitializeFromDescriptor(batcherDesc);
            if (result != GR_OK)
            {
                if (batcherDesc->innerOutAtC != nullptr)
                    *batcherDesc->innerOutAtC = nullptr;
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

        Genresult DACOM_API CreateInstance(Aggdesc* desc, void** instance) override
        {
            // 06eceff0: the nondelegating face is published only when aggregated;
            // descriptor initialization runs either way.
            MaterialAggregateDesc* libraryDesc = reinterpret_cast<MaterialAggregateDesc*>(desc);
            if (libraryDesc->size != sizeof(MaterialAggregateDesc) ||
                std::strcmp(libraryDesc->nameAt4, m_Name) != 0)
            {
                *instance = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }
            CMaterialLibrary* library = new (std::nothrow) CMaterialLibrary();
            if (library == nullptr)
            {
                *instance = nullptr;
                return GR_OUT_OF_MEMORY;
            }
            library->m_ControllingUnknown = libraryDesc->outerAt8 != nullptr
                ? libraryDesc->outerAt8 : static_cast<IDAComponent*>(&library->m_Controller);
            if (libraryDesc->outerAt8 != nullptr)
                *libraryDesc->innerOutAtC = static_cast<IDAComponent*>(&library->m_Controller);
            const Genresult result = library->InitializeFromDescriptor(libraryDesc);
            if (result != GR_OK)
            {
                if (libraryDesc->innerOutAtC != nullptr)
                    *libraryDesc->innerOutAtC = nullptr;
                delete library;
                *instance = nullptr;
                return result;
            }
            *instance = static_cast<IMaterialLibrary*>(library);
            return result;
        }
    };

    // 06ec3810: only the texture registration acquires before allocation.
    void RegisterTextureLibraryComponent()
    {
        ICOManager* manager = DACOM_Acquire();
        if (manager == nullptr)
            return;
        CTextureLibraryFactory* factory = new (std::nothrow) CTextureLibraryFactory("TextureLibrary");
        if (factory == nullptr)
            return;
        // Opaque priority token: keep const removal explicit.
        manager->RegisterComponent(factory, factory->m_Name, const_cast<void*>(g_RegisterPriority));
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
        manager->RegisterComponent(factory, factory->m_Name, const_cast<void*>(g_RegisterPriority));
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
        RegisterComponent<CMaterialLibraryFactory>("MaterialLibrary");              // 06ecbd20
        RegisterComponent<CMaterialBatcherFactory>("MaterialBatcher");              // 06ec83f0
        RegisterComponent<CMaterialAnimationFactory>("MaterialAnimation");          // 06ec6cf0
        RegisterComponent<CBatchedMaterialFactory>("BatchedMaterial");              // 06eb3dc0
        RegisterMaterial<CSinglePassMaterial>("DcDtEcOcOt");                        // 06ebd140
        RegisterMaterial<CSinglePassTwoMaterial>("DcDtEcOcOtTwo");                  // 06ebd280
        RegisterMaterial<CSinglePassMaterial>("DcDtEc");                            // 06ebd0a0
        RegisterMaterial<CSinglePassTwoMaterial>("DcDtEcTwo");                      // 06ebd1e0
        RegisterMaterial<CDcDtEtMaterial>("DcDtEt");                                // 06eb5c20
        RegisterMaterial<CSinglePassMaterial>("DcDt");                              // 06ebd050
        RegisterMaterial<CSinglePassTwoMaterial>("DcDtTwo");                        // 06ebd190
        RegisterMaterial<CSinglePassMaterial>("DcDtOcOt");                          // 06ebd0f0
        RegisterMaterial<CSinglePassTwoMaterial>("DcDtOcOtTwo");                    // 06ebd230
        RegisterMaterial<CEcEtMaterial>("EcEt");                                    // 06eb8590
        RegisterMaterial<CEcEtTwoMaterial>("EcEtTwo");                              // 06eb85e0
        ActivateMaterialGlobalRecord(2);
        ActivateMaterialGlobalRecord(1);

        RegisterMaterial<CAtmosphereMaterial>("AtmosphereMaterial");                // 06eb1000
        RegisterMaterial<CNebulaMaterial>("Nebula");                                // 06ebc210
        RegisterMaterial<CNebulaTwoMaterial>("NebulaTwo");                          // 06ebc260
        RegisterMaterial<CNullMaterial>("NullMaterial");                            // 06ebcdc0
        RegisterMaterial<CFLightMapMaterial>("LightMap");                            // 06eba3b0
        ActivateMaterialGlobalRecord(3);

        RegisterMaterial<CDetailMapMaterial>("DetailMapMaterial");                  // 06eb7b40
        RegisterMaterial<CDetailMap2PassMaterial>("DetailMap2Dm1Msk2PassMaterial"); // 06eb6620
        RegisterMaterial<CMasked2DetailMapMaterial>("Masked2DetailMapMaterial");    // 06ebac50
        RegisterMaterial<CIllumDetailMapMaterial>("IllumDetailMapMaterial");        // 06eb9210
        ActivateMaterialGlobalRecord(0);
        RegisterMaterial<CBtDetailMapMaterial>("BtDetailMapMaterial");              // 06eb47a0
        RegisterMaterial<CBtDetailMapTwoMaterial>("BtDetailMapTwoMaterial");        // 06eb47f0
    }
}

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
