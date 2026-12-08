// The method bodies of CComponentFactory (which creates each component by kind), the g_Specs[]
// table, and the module initialization that registers every factory. Declared in
// ComponentFactory.h.
//
// Retail: alchemy.dll.

#include "ComponentFactory.h"

#include "Shared.h"
#include "Alchemy.h"
#include "FXBasicAppearance.h"
#include "FXRectAppearance.h"
#include "FXPerpAppearance.h"
#include "FXOrientedAppearance.h"
#include "FLDustAppearance.h"
#include "FLBeamAppearance.h"
#include "FXMeshAppearance.h"
#include "FXParticleAppearance.h"
#include "FXEffectArchetype.h"
#include "FXEffectLibrary.h"
#include "FXEffectObject.h"
#include "Emitters.h"
#include "Fields.h"
#include "FXRuntime.h"
#include "GenericFXObjectBase.h"
#include "FXNodeLibrary.h"
#include "Ramp.h"

#include <new>

namespace AlchemyImpl
{
    static const void* const g_RegisterPriority = reinterpret_cast<void*>(0x80000000);

    static IDAComponent* CreateGenericFXLeaf(const char* primaryIID, const char* name);

    IDAComponent* CreateComponent(const ComponentSpec& spec)
    {
        switch (spec.Kind)
        {
        case KIND_ALCHEMY:
            return new (std::nothrow) CAlchemy();
        case KIND_FX_RUNTIME:
            return new (std::nothrow) CFXRuntime();
        case KIND_FX_EFFECT_LIBRARY:
            return new (std::nothrow) CFXEffectLibrary();
        case KIND_FX_EFFECT:
            return new (std::nothrow) CFXEffectObject();
        case KIND_FX_EFFECT_ARCHETYPE:
            return new (std::nothrow) CFXEffectArchetype();
        // The five keyed ramps: 06242c90 (0x2C, vtable 0x0624bbf0), 06242630 (0x2C,
        // 0x0624bc40), 062414e0 (0x20, 0x0624bb18), 062416f0 (0x20, 0x0624bb68),
        // 06241900 (0x20, 0x0624bac8). Each runs its Initialize slot right after
        // construction (CComponentFactory::CreateInstance below).
        case KIND_FX_RAMP_SINGLE:
            return static_cast<IRampSingle*>(new (std::nothrow) CRampSingle());
        case KIND_FX_RAMP_COLOR:
            return static_cast<IRampColor*>(new (std::nothrow) CRampColor());
        case KIND_FX_RAMP_SINGLE_RAMP:
            return static_cast<INestedSingleRamp*>(new (std::nothrow) CRampSingleRamp());
        case KIND_FX_RAMP_COLOR_RAMP:
            return static_cast<IRampColorRamp*>(new (std::nothrow) CRampColorRamp());
        case KIND_FX_ANIMATED_SINGLE_RAMP:
            return static_cast<INestedSingleRamp*>(new (std::nothrow) CAnimatedSingleRamp());
        case KIND_FX_ANIMATED_SINGLE:
            // CFXAnimatedSingle backs exactly one interface (IAnimatedSingle).
            return new (std::nothrow) CFXAnimatedSingle();
        case KIND_FX_ANIMATED_TRANSFORM:
            // CFXAnimatedTransform backs exactly one interface (IAnimatedTransform,
            // vtable 0x0624bbb8).
            return new (std::nothrow) CFXAnimatedTransform();
        case KIND_FX_NODE_LIBRARY:
            return new (std::nothrow) CFXNodeLibrary();
        case KIND_FX_NODE_PROPERTY_SET:
            // FUN_06240ad0 0x06240b3a..0x06240b75: operator_new(0x54), FUN_0623f7b0, inner
            // vtable 0x0624f9e0, outer 0x0624f980, count 1.
            return static_cast<IFxNodePropertySet*>(new (std::nothrow) CFXNodeOwnPropertySet());
        case KIND_GENERIC:
            return CreateGenericFXLeaf(spec.PrimaryIID, spec.Name);
        default:
            return nullptr;
        }
    }

    // The KIND_GENERIC names (FxNode, 3 emitters, 7 fields, 8 appearances) each have their
    // own leaf class. Matched by name, not PrimaryIid: the emitters, fields and
    // appearances each share one IID string.
    static IDAComponent* CreateGenericFXLeaf(const char* primaryIID, const char* name)
    {
        if (NameEqual(name, "FxNode"))
            return new (std::nothrow) CFXNode(primaryIID, name);

        if (NameEqual(name, "FxSphereEmitter"))
            return new (std::nothrow) CFXSphereEmitter(primaryIID, name);
        if (NameEqual(name, "FxConeEmitter"))
            return new (std::nothrow) CFXConeEmitter(primaryIID, name);
        if (NameEqual(name, "FxCubeEmitter"))
            return new (std::nothrow) CFXCubeEmitter(primaryIID, name);

        if (NameEqual(name, "FxAirField"))
            return new (std::nothrow) CFXAirField(primaryIID, name);
        if (NameEqual(name, "FxGravityField"))
            return new (std::nothrow) CFXGravityField(primaryIID, name);
        if (NameEqual(name, "FxCollideField"))
            return new (std::nothrow) CFXCollideField(primaryIID, name);
        if (NameEqual(name, "FxRadialField"))
            return new (std::nothrow) CFXRadialField(primaryIID, name);
        if (NameEqual(name, "FxTurbulenceField"))
            return new (std::nothrow) CFXTurbulenceField(primaryIID, name);
        if (NameEqual(name, "FLBeamField"))
            return new (std::nothrow) CFLBeamField(primaryIID, name);
        if (NameEqual(name, "FLDustField"))
            return new (std::nothrow) CFLDustField(primaryIID, name);

        if (NameEqual(name, "FxBasicAppearance"))
            return new (std::nothrow) CFXBasicAppearance(primaryIID, name);
        if (NameEqual(name, "FxParticleAppearance"))
            return new (std::nothrow) CFXParticleAppearance(primaryIID, name);
        if (NameEqual(name, "FxRectAppearance"))
            return new (std::nothrow) CFXRectAppearance(primaryIID, name);
        if (NameEqual(name, "FxPerpAppearance"))
            return new (std::nothrow) CFXPerpAppearance(primaryIID, name);
        if (NameEqual(name, "FxMeshAppearance"))
            return new (std::nothrow) CFXMeshAppearance(primaryIID, name);
        if (NameEqual(name, "FxOrientedAppearance"))
            return new (std::nothrow) CFXOrientedAppearance(primaryIID, name);
        if (NameEqual(name, "FLDustAppearance"))
            return new (std::nothrow) CFLDustAppearance(primaryIID, name);
        if (NameEqual(name, "FLBeamAppearance"))
            return new (std::nothrow) CFLBeamAppearance(primaryIID, name);

        return nullptr;
    }

    // Every per-name factory QI (06243310, 06243d50 and their twins): exact 0x17-byte
    // compare with "1.11_IComponentFactory". No null test on Out.
    Genresult DACOM_API CComponentFactory::QueryInterface(const char* iid, void** out)
    {
        *out = nullptr;
        if (!Iids::EqualNoNullTest(iid, Iids::g_ComponentFactory))
            return GR_INTERFACE_UNSUPPORTED;
        *out = static_cast<IComponentFactory*>(this);
        AddRef();
        return GR_OK;
    }

    unsigned long DACOM_API CComponentFactory::Release()
    {
        // FUN_06203ea0 / FUN_062040f0 / FUN_06222150 (the same body in all 33 factory
        // Release slots): the decrement saturates at 0, and the count is set back to 1
        // before delete.
        if (!DacomReleaseReachesZero(m_RefCount))
            return m_RefCount;
        delete this;
        return 0;
    }

    // The per-name CreateInstance bodies (06243390 and twins): no null test on Desc or
    // Instance; a size or name mismatch stores 0 and returns -3, and every failure path
    // leaves *Instance = 0.
    Genresult DACOM_API CComponentFactory::CreateInstance(Aggdesc* desc, void** instance)
    {
        const bool aggregation = m_Spec.Kind == KIND_ALCHEMY || m_Spec.Kind == KIND_FX_RUNTIME;
        if (!aggregation && m_Spec.Kind != KIND_FX_NODE_LIBRARY)
            *instance = nullptr;

        const char* requestedName = nullptr;
        if (desc->Size == m_Spec.RequiredSize)
        {
            requestedName = reinterpret_cast<Aggdesc*>(desc)->InterfaceName;
        }
        else
        {
            *instance = nullptr;
            return GR_INTERFACE_UNSUPPORTED;
        }

        if (!NameEqual(requestedName, m_Spec.Name))
        {
            *instance = nullptr;
            return GR_INTERFACE_UNSUPPORTED;
        }

        IDAComponent* object = CreateComponent(m_Spec);
        if (object == nullptr)
        {
            *instance = nullptr;
            return GR_OUT_OF_MEMORY;
        }

        if (m_Spec.Kind == KIND_ALCHEMY)
        {
            CAlchemy* alchemy = static_cast<CAlchemy*>(object);
            AggregatedComponentDesc* aggregate = reinterpret_cast<AggregatedComponentDesc*>(desc);
            alchemy->SetController(aggregate->Outer);
            if (aggregate->Outer != nullptr)
                *aggregate->InnerOut = alchemy->InnerUnknown();
            const Genresult initResult = alchemy->Initialize(desc);
            if (initResult != GR_OK)
            {
                if (aggregate->InnerOut != nullptr)
                    *aggregate->InnerOut = nullptr;
                delete alchemy;
                *instance = nullptr;
                return initResult;
            }
        }
        else if (m_Spec.Kind == KIND_FX_RUNTIME)
        {
            CFXRuntime* runtime = static_cast<CFXRuntime*>(object);
            AggregatedComponentDesc* aggregate = reinterpret_cast<AggregatedComponentDesc*>(desc);
            runtime->SetController(aggregate->Outer);
            if (aggregate->Outer != nullptr)
                *aggregate->InnerOut = runtime->InnerUnknown();
            const Genresult initResult = runtime->InitializeFromFactory(desc);
            if (initResult != GR_OK)
            {
                if (aggregate->InnerOut != nullptr)
                    *aggregate->InnerOut = nullptr;
                delete runtime;
                *instance = nullptr;
                return initResult;
            }
        }
        else if (m_Spec.Kind == KIND_FX_EFFECT_ARCHETYPE || m_Spec.Kind == KIND_FX_EFFECT_LIBRARY)
        {
            // 06222180 / 062224e0: the new archetype's +0x50 or library's +0x38 Initialize
            // with the descriptor; a non-zero result destroys the object.
            const Genresult initResult = m_Spec.Kind == KIND_FX_EFFECT_ARCHETYPE
                ? static_cast<IFxEffectArchetype*>(object)->Initialize(desc)
                : static_cast<IFxEffectLibrary*>(object)->Initialize(desc);
            if (initResult != GR_OK)
            {
                object->Release();
                return initResult;
            }
        }
        else if (m_Spec.Kind == KIND_FX_EFFECT)
        {
            CFXEffectObject* effect = static_cast<CFXEffectObject*>(object);
            const Genresult initResult = effect->Initialize(desc);
            if (initResult != GR_OK)
            {
                effect->Release();
                return initResult;
            }
        }
        else if (m_Spec.Kind == KIND_FX_RAMP_SINGLE || m_Spec.Kind == KIND_FX_RAMP_COLOR ||
                 m_Spec.Kind == KIND_FX_RAMP_SINGLE_RAMP || m_Spec.Kind == KIND_FX_RAMP_COLOR_RAMP ||
                 m_Spec.Kind == KIND_FX_ANIMATED_SINGLE_RAMP)
        {
            // The ramp factories (06242c90, 06242630, 062414e0, 062416f0, 06241900) call
            // the new object's Initialize slot (+0x40 / +0x50 / +0x40 / +0x44 / +0x40)
            // with the descriptor; a failure destroys the object, *Instance = 0 and the
            // code is returned (06242d6e -> 06242dfb).
            Genresult initResult = GR_OK;
            if (m_Spec.Kind == KIND_FX_RAMP_SINGLE)
                initResult = static_cast<IRampSingle*>(object)->Initialize(desc);
            else if (m_Spec.Kind == KIND_FX_RAMP_COLOR)
                initResult = static_cast<IRampColor*>(object)->Initialize(desc);
            else if (m_Spec.Kind == KIND_FX_RAMP_COLOR_RAMP)
                initResult = static_cast<IRampColorRamp*>(object)->Initialize(desc);
            else
                initResult = static_cast<INestedSingleRamp*>(object)->Initialize(desc);
            if (initResult != GR_OK)
            {
                object->Release();
                return initResult;
            }
        }
        else if (m_Spec.Kind == KIND_GENERIC)
        {
            // Every node factory (e.g. the sphere emitter's 0x0623cb8d) calls the new node's
            // slot 1, FUN_0623fde0, with the creation descriptor: the class's property set
            // is created there. A non-zero result destroys the node (0x0623cb96..) and is
            // returned with *Instance = 0.
            CGenericFXObjectBase* const node = static_cast<CGenericFXObjectBase*>(object);
            const Genresult initResult =
                node->InitializeFromFactory(reinterpret_cast<const Aggdesc*>(desc));
            if (initResult != GR_OK)
            {
                object->Release();
                return initResult;
            }
        }
        else if (m_Spec.Kind == KIND_FX_NODE_PROPERTY_SET)
        {
            // FUN_06240ad0 0x06240b93..0x06240c37: the set's Initialize (inner +0x00,
            // FUN_0623f8d0) with the descriptor; a non-zero result destroys the set (the
            // inlined FUN_0623f7b0 destructor and operator_delete), *Instance = 0 and the
            // result is returned; otherwise *Instance = the set, 0.
            CFXNodePropertySet* const set =
                static_cast<CFXNodePropertySet*>(object);
            const Genresult initResult = set->Initialize(desc);
            if (initResult != GR_OK)
            {
                object->Release();
                return initResult;
            }
        }
        else if (m_Spec.Kind == KIND_FX_ANIMATED_SINGLE)
        {
            // 06243390 (0x0624341f): the new
            // FxAnimatedSingle's Initialize (+0x4C, 06242f20 -> Reset); a non-zero result
            // runs the scalar deleting destructor (+0x48 with 1), *Instance = 0 and
            // returns that result.
            const Genresult initResult = static_cast<IFxAnimatedSingle*>(object)->Initialize(desc);
            if (initResult != GR_OK)
            {
                object->Release();
                return initResult;
            }
        }

        if (desc->Size == 0x14 && !aggregation)
        {
            // Non-aggregation private descriptors retain their separate
            // initialization contract; Alchemy/Runtime inner outputs are
            // handled before Initialize above.
            AggregatedComponentDesc* extended = reinterpret_cast<AggregatedComponentDesc*>(desc);
            if (extended->InnerOut != nullptr)
                *extended->InnerOut = object;
        }

        *instance = object;
        return GR_OK;
    }

    const ComponentSpec g_Specs[] = {
        {"Alchemy", 0x14, KIND_ALCHEMY, Iids::g_Alchemy},
        {"FxRuntime", 0x14, KIND_FX_RUNTIME, Iids::g_FXRuntime},
        {"FxNodeLibrary", 8, KIND_FX_NODE_LIBRARY, Iids::g_FXNodeLibrary},
        // The animated transform and the six ramp-family names: each is registered by
        // its own RegisterComponent thunk with its own factory and object vtable
        // (FxAnimatedTransform 0x0624bbb8, FxAnimatedSingle 0x0624bca0 via FUN_06242e20,
        // FxAnimatedSingleRamp 0x0624bac8 via FUN_062412d0, and the four keyed ramps
        // listed in CreateComponent above).
        {"FxAnimatedTransform", 8, KIND_FX_ANIMATED_TRANSFORM, Iids::g_AnimatedTransform},
        {"FxAnimatedSingle", 8, KIND_FX_ANIMATED_SINGLE, Iids::g_AnimatedSingle},
        {"FxRampSingle", 8, KIND_FX_RAMP_SINGLE, Iids::g_RampSingle},
        {"FxRampColor", 8, KIND_FX_RAMP_COLOR, Iids::g_RampColor},
        {"FxAnimatedSingleRamp", 8, KIND_FX_ANIMATED_SINGLE_RAMP, Iids::g_AnimatedSingleRamp},
        {"FxRampSingleRamp", 8, KIND_FX_RAMP_SINGLE_RAMP, Iids::g_RampSingleRamp},
        {"FxRampColorRamp", 8, KIND_FX_RAMP_COLOR_RAMP, Iids::g_RampColorRamp},
        {"FxEffectArchetype", 8, KIND_FX_EFFECT_ARCHETYPE, Iids::g_FXEffectArchetype},
        {"FxEffect", 8, KIND_FX_EFFECT, Iids::g_FXEffect},
        {"FxEffectLibrary", 8, KIND_FX_EFFECT_LIBRARY, Iids::g_FXEffectLibrary},
        {"FxNodePropertySet", 8, KIND_FX_NODE_PROPERTY_SET, Iids::g_FXNodePropertySet},
        {"FxNode", 8, KIND_GENERIC, Iids::g_FXNode},
        {"FxSphereEmitter", 8, KIND_GENERIC, Iids::g_FXEmitter},
        {"FxConeEmitter", 8, KIND_GENERIC, Iids::g_FXEmitter},
        {"FxCubeEmitter", 8, KIND_GENERIC, Iids::g_FXEmitter},
        {"FxAirField", 8, KIND_GENERIC, Iids::g_FXField},
        {"FxGravityField", 8, KIND_GENERIC, Iids::g_FXField},
        {"FxCollideField", 8, KIND_GENERIC, Iids::g_FXField},
        {"FxRadialField", 8, KIND_GENERIC, Iids::g_FXField},
        {"FxTurbulenceField", 8, KIND_GENERIC, Iids::g_FXField},
        {"FLDustField", 8, KIND_GENERIC, Iids::g_FXField},
        {"FLBeamField", 8, KIND_GENERIC, Iids::g_FXField},
        {"FxBasicAppearance", 8, KIND_GENERIC, Iids::g_FXAppearance},
        {"FxParticleAppearance", 8, KIND_GENERIC, Iids::g_FXAppearance},
        {"FxRectAppearance", 8, KIND_GENERIC, Iids::g_FXAppearance},
        {"FxPerpAppearance", 8, KIND_GENERIC, Iids::g_FXAppearance},
        {"FxMeshAppearance", 8, KIND_GENERIC, Iids::g_FXAppearance},
        {"FxOrientedAppearance", 8, KIND_GENERIC, Iids::g_FXAppearance},
        {"FLDustAppearance", 8, KIND_GENERIC, Iids::g_FXAppearance},
        {"FLBeamAppearance", 8, KIND_GENERIC, Iids::g_FXAppearance},
    };

    static void RegisterComponent(ICOManager* manager, const ComponentSpec& spec)
    {
        CComponentFactory* factory = new (std::nothrow) CComponentFactory(spec);
        if (factory == nullptr)
            return;
        manager->RegisterComponent(factory, factory->Name(), const_cast<void*>(g_RegisterPriority));
        factory->Release();
    }

    static void RegisterComponent(const ComponentSpec& spec)
    {
        CComponentFactory* factory = new (std::nothrow) CComponentFactory(spec);
        if (factory == nullptr)
            return;
        // The 31 standalone registration functions allocate before acquiring.
        ICOManager* manager = DACOM_Acquire();
        manager->RegisterComponent(factory, factory->Name(), const_cast<void*>(g_RegisterPriority));
        factory->Release();
    }

    void InitializeAlchemyModule()
    {
        ICOManager* manager = DACOM_Acquire();
        if (manager != nullptr)
        {
            RegisterComponent(manager, g_Specs[0]);
            RegisterComponent(manager, g_Specs[1]);
        }

        ApplyAlchemyINIAndPools(manager);

        const int count = (int)(sizeof(g_Specs) / sizeof(g_Specs[0]));
        for (int index = 2; index < count; ++index)
        {
            RegisterComponent(g_Specs[index]);
        }
    }

} // namespace AlchemyImpl
