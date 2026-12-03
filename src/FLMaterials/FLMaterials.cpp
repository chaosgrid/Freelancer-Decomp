// DllMain and component registration of the flmaterials module (the material factories and the
// g_FLAppearance component), the visible geometry counters, and the FDUMP wrapper the materials
// use.
//
// Retail: flmaterials.dll, FLMaterials\FLMaterials.cpp.

#include "FLMaterialsInternal.h"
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
    const char* format = "%s(%d) : ERROR:General:%s";
    if (flags == FDUMP_TRACE1)
        format = "%s(%d) : TRACE_1:General:%s";
    else if (flags == FDUMP_NOTICE)
        format = "%s(%d) : NOTICE:General:%s";
    (void)kind;
    if (g_Fdump != nullptr)
        g_Fdump(flags, format, file != nullptr ? file : "FLMaterials.cpp", line,
              TextOrEmpty(message));
}

namespace
{
    // The part every flmaterials component factory shares: retail's 0xC-byte object {vtable,
    // reference count, registered name}. QueryInterface, AddRef and Release are one body for all
    // 16 factory classes; each class adds only its CreateInstance.
    class CComponentFactory : public IComponentFactory
    {
    public:
        explicit CComponentFactory(const char* name) : m_RefCount(1), m_Name(name) {}

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override
        {
            // 066f44c0: the output pointer is mandatory.
            *out = nullptr;
            if (!Iids::Equal(iid, Iids::g_ComponentFactory))
                return GR_INTERFACE_UNSUPPORTED;
            *out = static_cast<IComponentFactory*>(this);
            AddRef();
            return GR_OK;
        }

        unsigned long DACOM_API AddRef() override
        {
            // 066f63f0.
            m_RefCount += 1;
            return m_RefCount;
        }

        unsigned long DACOM_API Release() override
        {
            // FUN_066f4500: saturates at zero. A factory has no destructor; the block is freed
            // directly.
            if (m_RefCount != 0)
                --m_RefCount;
            const unsigned long remaining = m_RefCount;
            if (remaining == 0)
            {
                m_RefCount = 1;
                ::operator delete(this);
            }
            return remaining;
        }

        const char* Name() const { return m_Name; }

    protected:
        unsigned long m_RefCount; // +4
        const char* m_Name;       // +8  the registered component name
    };
    static_assert(sizeof(CComponentFactory) == 0xC, "a retail factory is 0xC bytes");

    // The fifteen material factory classes, one per material class. Each retail CreateInstance is
    // this body with the class's constructor inlined: Backdrop 066f10c0, Cloak 066f3680,
    // Colorize 066f4530, EngineGlow 066f5220, EnvMap 066f5980, ExclusionZone 066f6590,
    // Glass 066f7040, HUDIcon 066f7ac0, Nomad 066f8340, PlanetWater 066f9740, Shadow 066fa280,
    // VisibleCounter 066fac40, Wire 066faf30, Wire2 066fbbc0, HUDAnim 066ffa10.
    template <class MaterialType>
    class CMaterialFactory final : public CComponentFactory
    {
    public:
        using CComponentFactory::CComponentFactory;

        Genresult DACOM_API CreateInstance(Aggdesc* desc, void** instance) override
        {
            // Validate size and name, construct the object and its controller, then Slot22.
            if (desc->size != sizeof(MaterialAggregateDesc))
            {
                *instance = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }
            MaterialAggregateDesc* agg = reinterpret_cast<MaterialAggregateDesc*>(desc);
            if (std::strcmp(agg->nameAt4, m_Name) != 0)
            {
                *instance = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }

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
                if (agg->innerOutAtC != nullptr)
                    *agg->innerOutAtC = nullptr;
                object->ScalarDeletingDestructor(1);
                *instance = nullptr;
                return result;
            }
            *instance = static_cast<IMaterial*>(object);
            return result;
        }
    };

    // "FLAppearance" (factory vtable 06702b94).
    class CAppearanceFactory final : public CComponentFactory
    {
    public:
        using CComponentFactory::CComponentFactory;

        Genresult DACOM_API CreateInstance(Aggdesc* desc, void** instance) override
        {
            // LAB_066fd830: descriptor and result pointer are mandatory.
            if (desc->size != sizeof(AggDesc18))
            {
                *instance = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }
            AggDesc18* agg = reinterpret_cast<AggDesc18*>(desc);
            if (std::strcmp(agg->name, m_Name) != 0)
            {
                *instance = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }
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
        manager->RegisterComponent(factory, factory->Name(), const_cast<void*>(g_RegisterPriority));
        factory->Release();
        return true;
    }

    void RegisterAll()
    {
        // FUN_066fcf30 captures this manager before the individual material wrappers.
        ICOManager* appearanceManager = DACOM_Acquire();
        RegisterMaterial<CNomadMaterial>(g_NameNomadMaterial);               // 066f8280
        RegisterMaterial<CNomadMaterial>(g_NameNomadNoBendy);                // 066f82e0
        RegisterMaterial<CHUDIconMaterial>(g_NameHUDIconMaterial);           // 066f7a70
        RegisterMaterial<CHUDAnimMaterial>(g_NameHUDAnimMaterial);           // 066ff9c0
        RegisterMaterial<CColorizeMaterial>(g_NameColorizeMaterial);         // 066f4460
        RegisterMaterial<CCloakMaterial>(g_NameCloakMaterial);               // 066f3620
        RegisterMaterial<CWireMaterial>(g_NameWireMaterial);                 // 066faee0
        RegisterMaterial<CWire2Material>(g_NameWireMaterial2);               // 066fbb70
        RegisterMaterial<CExclusionZoneMaterial>(g_NameExclusionZoneMaterial); // 066f6530
        RegisterMaterial<CGlassMaterial>(g_NameGlassMaterial);               // 066f6f50
        RegisterMaterial<CGlassMaterial>(g_NameHighGlassMaterial);           // 066f6fa0
        RegisterMaterial<CGlassMaterial>(g_NameGFGlassMaterial);             // 066f6ff0
        RegisterMaterial<CEnvMapMaterial>(g_NameEnvMapMaterial);             // 066f5930
        RegisterMaterial<CBackdropMaterial>(g_NameBackdropMaterial);         // 066f1020
        RegisterMaterial<CBackdropMaterial>(g_NameStarsphereMaterial);       // 066f1070
        RegisterMaterial<CShadowMaterial>(g_NameShadowMaterial);             // 066fa230
        RegisterMaterial<CEngineGlowMaterial>(g_NameEngineGlowMaterial);     // 066f51d0
        RegisterMaterial<CVisibleCounterMaterial>(g_NameVisibleCounterMaterial); // 066fabf0
        RegisterMaterial<CPlanetWaterMaterial>(g_NamePlanetWaterMaterial);   // 066f96f0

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
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID /*Reserved*/)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(instance);
        RegisterAll();
    }
    return TRUE;
}
