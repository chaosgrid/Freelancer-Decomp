// FComponentFactory, the one IComponentFactory shared by every component name that the effects
// module registers, the G_Specs[] table of those names, and InitializeAlchemyModule, which
// DllMain calls.
//
// Retail: alchemy.dll.

#pragma once

#include "alchemy_types.h"

namespace AlchemyImpl
{
    enum EComponentKind
    {
        KindAlchemy,
        KindFxRuntime,
        KindFxEffectLibrary,
        KindFxEffect,
        KindFxEffectArchetype,
        // One kind per keyed-ramp class: each retail name has its own factory
        // CreateInstance and its own object vtable (alchemy_ramp.h).
        KindFxRampSingle,
        KindFxRampColor,
        KindFxRampSingleRamp,
        KindFxRampColorRamp,
        KindFxAnimatedSingleRamp,
        KindFxAnimatedSingle,
        KindFxAnimatedTransform,
        KindFxNodeLibrary,
        // "FxNodePropertySet" (RegisterComponent FUN_0623f750, CreateInstance
        // FUN_06240ad0): FxNode's own property set, not a node.
        KindFxNodePropertySet,
        KindGeneric,
    };

    struct FComponentSpec
    {
        const char* Name;
        unsigned long RequiredSize;
        EComponentKind Kind;
        const char* PrimaryIid;
    };

    IDAComponent* CreateComponent(const FComponentSpec& Spec);

    class FComponentFactory final : public IComponentFactory
    {
    public:
        explicit FComponentFactory(const FComponentSpec& Spec) : RefCount_(1), Spec_(Spec) {}

        GENRESULT DACOM_API QueryInterface(const char* Iid, void** Out) override;
        unsigned long DACOM_API AddRef() override { return ++RefCount_; }
        unsigned long DACOM_API Release() override;

        GENRESULT DACOM_API CreateInstance(AGGDESC* Desc, void** Instance) override;

        const char* Name() const { return Spec_.Name; }

    private:
        unsigned long RefCount_;
        FComponentSpec Spec_;
    };

    extern const FComponentSpec G_Specs[];

    void InitializeAlchemyModule();

} // namespace AlchemyImpl
