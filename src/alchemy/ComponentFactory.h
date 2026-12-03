// CComponentFactory, the one IComponentFactory shared by every component name that the effects
// module registers, the g_Specs[] table of those names, and InitializeAlchemyModule, which
// DllMain calls.
//
// Retail: alchemy.dll.

#pragma once

#include "AlchemyInternal.h"

namespace AlchemyImpl
{
    enum ComponentKind
    {
        KIND_ALCHEMY,
        KIND_FX_RUNTIME,
        KIND_FX_EFFECT_LIBRARY,
        KIND_FX_EFFECT,
        KIND_FX_EFFECT_ARCHETYPE,
        // One kind per keyed-ramp class: each retail name has its own factory
        // CreateInstance and its own object vtable (alchemy_ramp.h).
        KIND_FX_RAMP_SINGLE,
        KIND_FX_RAMP_COLOR,
        KIND_FX_RAMP_SINGLE_RAMP,
        KIND_FX_RAMP_COLOR_RAMP,
        KIND_FX_ANIMATED_SINGLE_RAMP,
        KIND_FX_ANIMATED_SINGLE,
        KIND_FX_ANIMATED_TRANSFORM,
        KIND_FX_NODE_LIBRARY,
        // "g_FXNodePropertySet" (RegisterComponent FUN_0623f750, CreateInstance
        // FUN_06240ad0): FxNode's own property set, not a node.
        KIND_FX_NODE_PROPERTY_SET,
        KIND_GENERIC,
    };

    struct ComponentSpec
    {
        const char* name;
        unsigned long requiredSize;
        ComponentKind kind;
        const char* primaryIID;
    };

    IDAComponent* CreateComponent(const ComponentSpec& spec);

    class CComponentFactory final : public IComponentFactory
    {
    public:
        explicit CComponentFactory(const ComponentSpec& spec) : m_RefCount(1), m_Spec(spec) {}

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override { return ++m_RefCount; }
        unsigned long DACOM_API Release() override;

        Genresult DACOM_API CreateInstance(Aggdesc* desc, void** instance) override;

        const char* Name() const { return m_Spec.name; }

    private:
        unsigned long m_RefCount;
        ComponentSpec m_Spec;
    };

    extern const ComponentSpec g_Specs[];

    void InitializeAlchemyModule();

} // namespace AlchemyImpl
