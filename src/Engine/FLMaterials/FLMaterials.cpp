// DllMain and component registration of the flmaterials module (the material factories and the
// g_FLAppearance component), the visible geometry counters, and the FDUMP wrapper the materials
// use.
//
// Retail: flmaterials.dll, FLMaterials\FLMaterials.cpp.

#include "FLMaterialsInternal.h"
#include "DACOM/DacomComponentFactory.h"
#include "Port/TextOrEmpty.h"

#include <cstdio>
#include <cstring>
#include <new>

#pragma comment(lib, "dacom.lib")

unsigned long g_VisibleCounterA = 0;
unsigned long g_VisibleCounterB = 0;
unsigned long g_VisibleCounterC = 0;

void FlmVisibleCounterReset()
{
    g_VisibleCounterA = 0;
    g_VisibleCounterB = 0;
    g_VisibleCounterC = 0;
}

void FlmVisibleCounterCopy(unsigned long* out3)
{
    out3[0] = g_VisibleCounterA;
    out3[1] = g_VisibleCounterB;
    out3[2] = g_VisibleCounterC;
}

void FlmFdump(int flags, const char* file, int line, const char* kind, const char* message)
{
    (void)kind;
    if (g_Fdump != nullptr)
        FdumpAt(flags, file != nullptr ? file : "FLMaterials.cpp", line, TextOrEmpty(message));
}

// Types and helpers local to this file.
namespace
{
    // The part every flmaterials component factory shares. QueryInterface, AddRef and Release
    // are one body for all 16 factory classes; each class adds only its CreateInstance.
    using CComponentFactory = CDacomComponentFactory;

    // The fifteen material factory classes, one per material class. Each CreateInstance is this
    // body with its class's material object.
    template <class MaterialType>
    class CMaterialFactory final : public CComponentFactory
    {
    public:
        using CComponentFactory::CComponentFactory;

        Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override
        {
            // Checks size and name, constructs the object, sets up aggregation, then runs
            // InitializeFromDescriptor.
            if (desc->Size != sizeof(AggregatedComponentDesc))
            {
                *instance = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }
            if (std::strcmp(desc->InterfaceName, Name) != 0)
            {
                *instance = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }
            AggregatedComponentDesc* agg = static_cast<AggregatedComponentDesc*>(desc);

            CFlmMaterialObject<MaterialType>* object = new (std::nothrow) CFlmMaterialObject<MaterialType>();
            if (object == nullptr)
            {
                *instance = nullptr;
                return GR_OUT_OF_MEMORY;
            }
            object->ConfigureAggregation(agg);
            const Genresult result = object->InitializeFromDescriptor(agg);
            if (result != GR_OK)
            {
                if (agg->InnerOut != nullptr)
                    *agg->InnerOut = nullptr;
                delete object;
                *instance = nullptr;
                return result;
            }
            *instance = static_cast<IMaterial*>(object);
            return result;
        }
    };

    // The factory of the "FLAppearance" component.
    class CAppearanceFactory final : public CComponentFactory
    {
    public:
        using CComponentFactory::CComponentFactory;

        // desc and instance are used with no null test.
        // Retail: 0x066fd830
        Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override
        {
            if (desc->Size != sizeof(EngineComponentDesc))
            {
                *instance = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }
            if (std::strcmp(desc->InterfaceName, Name) != 0)
            {
                *instance = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }
            EngineComponentDesc* agg = static_cast<EngineComponentDesc*>(desc);
            return FlmCreateAppearanceInstance(agg, instance);
        }
    };

    // Each of retail's nineteen material registration functions is this body with its own
    // factory class and name.
    template <class MaterialType>
    bool RegisterMaterial(const char* name)
    {
        CMaterialFactory<MaterialType>* factory = new (std::nothrow) CMaterialFactory<MaterialType>(name);
        if (factory == nullptr)
            return false;
        ICOManager* manager = DACOM_Acquire();
        // Opaque priority token: keep const removal explicit.
        manager->RegisterComponent(factory, factory->Name, const_cast<void*>(g_RegisterPriority));
        factory->Release();
        return true;
    }

    // Acquires the manager for the appearance factory before the material registrations.
    // Retail: 0x066fcf30
    void RegisterAll()
    {
        ICOManager* appearanceManager = DACOM_Acquire();
        RegisterMaterial<CNomadMaterial>(g_NameNomadMaterial);
        RegisterMaterial<CNomadMaterial>(g_NameNomadNoBendy);
        RegisterMaterial<CHUDIconMaterial>(g_NameHUDIconMaterial);
        RegisterMaterial<CHUDAnimMaterial>(g_NameHUDAnimMaterial);
        RegisterMaterial<CColorizeMaterial>(g_NameColorizeMaterial);
        RegisterMaterial<CCloakMaterial>(g_NameCloakMaterial);
        RegisterMaterial<CWireMaterial>(g_NameWireMaterial);
        RegisterMaterial<CWire2Material>(g_NameWireMaterial2);
        RegisterMaterial<CExclusionZoneMaterial>(g_NameExclusionZoneMaterial);
        RegisterMaterial<CGlassMaterial>(g_NameGlassMaterial);
        RegisterMaterial<CGlassMaterial>(g_NameHighGlassMaterial);
        RegisterMaterial<CGlassMaterial>(g_NameGFGlassMaterial);
        RegisterMaterial<CEnvMapMaterial>(g_NameEnvMapMaterial);
        RegisterMaterial<CBackdropMaterial>(g_NameBackdropMaterial);
        RegisterMaterial<CBackdropMaterial>(g_NameStarsphereMaterial);
        RegisterMaterial<CShadowMaterial>(g_NameShadowMaterial);
        RegisterMaterial<CEngineGlowMaterial>(g_NameEngineGlowMaterial);
        RegisterMaterial<CVisibleCounterMaterial>(g_NameVisibleCounterMaterial);
        RegisterMaterial<CPlanetWaterMaterial>(g_NamePlanetWaterMaterial);

        if (appearanceManager == nullptr)
            return;

        CAppearanceFactory* appearance = new (std::nothrow) CAppearanceFactory(g_NameFLAppearance);
        if (appearance != nullptr)
        {
            // Opaque priority token: keep const removal explicit.
            appearanceManager->RegisterComponent(appearance, g_NameFLAppearance,
                                                 const_cast<void*>(g_RegisterPriority));
            appearance->Release();
        }
    }
} // namespace

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID /*Reserved*/)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(instance);
        RegisterAll();
    }
    return TRUE;
}
