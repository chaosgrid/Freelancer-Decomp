// Forwarding functions for float arguments, kept in their own translation unit with different
// float code generation: ramp evaluation and sin/cos for appearances, emitter spawn calls,
// effect age and time setters, and the texture wrapper advance. They pass the original
// argument on as retail does, as a raw DWORD.
//
// Retail: alchemy.dll.

#include "alchemy_effectobject.h"
#include "alchemy_appearances.h"
#include "alchemy_emitters.h"
#include "alchemy_common.h"

// Per-file SSE2 is used only for argument copies, without arithmetic or /RTC.
// This translation unit has per-file optimization. Retail forwards
// these float arguments as DWORDs; arithmetic and primitive field stores stay in
// their /fp:precise translation units.
#pragma float_control(precise, off, push)
namespace AlchemyImpl
{
    // FUN_06244ef0 forwards the original Dt word and reloads the library and handle
    // after AdvanceTime before fetching the current frame.
    void FFxTextureWrapper::Advance(const float& Dt)
    {
        if (Handle == -1)
            return;
        G_TextureLibrary->AdvanceTime(Handle, Dt);
        G_TextureLibrary->GetFrame(
            Handle, kTextureFrameCurrent, reinterpret_cast<unsigned long*>(Frame));
    }

    __declspec(noinline) double ForwardAppearanceSingleEval(
        INestedSingleRamp* Ramp, const float& OuterTime, const float& InnerTime)
    {
        return Ramp->Eval(OuterTime, InnerTime);
    }

    __declspec(noinline) unsigned long ForwardAppearanceColorEval(
        IRampColorRamp* Ramp, const float& OuterTime, const float& InnerTime)
    {
        return Ramp->EvalPacked(OuterTime, InnerTime);
    }

    __declspec(noinline) float* ForwardAppearanceRgbEval(
        IRampColorRamp* Ramp, float* Out, const float& OuterTime, const float& InnerTime)
    {
        return Ramp->EvalRgb(Out, OuterTime, InnerTime);
    }

    __declspec(noinline) void ForwardAppearanceSinCos(const float& Angle, float* Output)
    {
        G_AlchemySinCos(Angle, Output);
    }

    __declspec(noinline) GENRESULT ForwardEmitterPad46(
        IGenericFx* Appearance, const float* Six, const float& AgeOffset, const float& LifeSpan)
    {
        return Appearance->TestParticleSpawn(Six, AgeOffset, LifeSpan);
    }

    __declspec(noinline) GENRESULT ForwardEmitterPad47(
        IGenericFx* Appearance, const float* Six, const float& AgeOffset, const float& LifeSpan)
    {
        return Appearance->SpawnParticle(Six, AgeOffset, LifeSpan);
    }

    // LAB_0621f7f0: node+0x64, with the original argument.
    __declspec(noinline) GENRESULT DACOM_API FFxEffectObject::SetAge(float Age)
    {
        return WalkNodes(&IGenericFx::SetNodeAge, Age);
    }

    // LAB_0621f820: node+0x5c, with the original argument.
    __declspec(noinline) GENRESULT DACOM_API FFxEffectObject::SetOuterTime(float OuterTime)
    {
        return WalkNodes(&IGenericFx::SetNodeOuterTime, OuterTime);
    }

    // LAB_0621f850: node+0x88, with the original argument.
    __declspec(noinline) GENRESULT DACOM_API FFxEffectObject::SetLodInput(float LodInput)
    {
        return WalkNodes(&IGenericFx::SetNodeLodInput, LodInput);
    }

    __declspec(noinline) GENRESULT FFxEffectObject::WalkNodes(
        GENRESULT (DACOM_API IGenericFx::*Method)(float), float Value)
    {
        const unsigned long Count = NodeCount_;
        FFxEffectNodeRec* Record = Nodes_;
        for (unsigned long Index = 0; Index < Count; ++Index, ++Record)
        {
            (static_cast<IGenericFx*>(Record->Node)->*Method)(Value);
        }
        return GR_OK;
    }

    // FUN_0622f6a0/FUN_0622fcf0 compare a field through x87, then forward its raw bits.
    __declspec(noinline) void FxParticleAppearance::ForwardEffectFloat(
        IFxEffect* Effect, GENRESULT (DACOM_API IFxEffect::*Method)(float),
        const float& Value)
    {
        (Effect->*Method)(Value);
    }

    // FUN_0622f8b0/FUN_0622f960 first store through x87 in their original TU,
    // then pass the original parameter by reference to this pure forwarding walk.
    __declspec(noinline) void FxParticleAppearance::ForwardChildFloat(
        GENRESULT (DACOM_API IFxEffect::*Method)(float), const float& Value)
    {
        FPooledParticle* Record = InstanceListHead_;
        while (Record != nullptr)
        {
            FParticleAppRecord* const R = reinterpret_cast<FParticleAppRecord*>(Record);
            if (R->LifeEffect != nullptr)
                (R->LifeEffect->*Method)(Value);
            if (R->DeathEffect != nullptr)
                (R->DeathEffect->*Method)(Value);
            Record = Record->Next;
        }
    }
}
#pragma float_control(pop)
