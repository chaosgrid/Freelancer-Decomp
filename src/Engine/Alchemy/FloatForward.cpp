// Forwarding functions for float arguments, kept in their own translation unit with different
// float code generation: ramp evaluation and sin/cos for appearances, emitter spawn calls,
// effect age and time setters, and the texture wrapper advance. They pass the original
// argument on as retail does, as a raw DWORD.
//
// Retail: alchemy.dll.

#include "FXEffectObject.h"
#include "AlDrawContext.h"
#include "FXBillboardAppearance.h"
#include "FXParticleAppearance.h"
#include "Emitters.h"
#include "Shared.h"

// Per-file SSE2 is used only for argument copies, without arithmetic or /RTC.
// This translation unit has per-file optimization. Retail forwards
// these float arguments as DWORDs; arithmetic and primitive field stores stay in
// their /fp:precise translation units.
#pragma float_control(precise, off, push)
namespace AlchemyImpl
{
    // Forwards the original dt word and reloads the library and handle after
    // AdvanceTime before fetching the current frame.
    // Retail: 0x06244ef0
    void FXTextureWrapper::Advance(const float& dt)
    {
        if (m_Handle == -1)
            return;
        g_TextureLibrary->AdvanceTime(m_Handle, dt);
        g_TextureLibrary->GetFrame(
            m_Handle, TEXTURE_FRAME_CURRENT, reinterpret_cast<unsigned long*>(m_Frame));
    }

    __declspec(noinline) double ForwardAppearanceSingleEval(
        INestedSingleRamp* ramp, const float& outerTime, const float& innerTime)
    {
        return ramp->Eval(outerTime, innerTime);
    }

    __declspec(noinline) unsigned long ForwardAppearanceColorEval(
        IRampColorRamp* ramp, const float& outerTime, const float& innerTime)
    {
        return ramp->EvalPacked(outerTime, innerTime);
    }

    __declspec(noinline) float* ForwardAppearanceRGBEval(
        IRampColorRamp* ramp, float* out, const float& outerTime, const float& innerTime)
    {
        return ramp->EvalRGB(out, outerTime, innerTime);
    }

    __declspec(noinline) void ForwardAppearanceSinCos(const float& angle, float* output)
    {
        g_AlchemySinCos(angle, output);
    }

    __declspec(noinline) Genresult ForwardTestParticleSpawn(
        IGenericFx* appearance, const ParticleSpawn* spawn, const float& ageOffset, const float& lifeSpan)
    {
        return appearance->TestParticleSpawn(spawn, ageOffset, lifeSpan);
    }

    __declspec(noinline) Genresult ForwardSpawnParticle(
        IGenericFx* appearance, const ParticleSpawn* spawn, const float& ageOffset, const float& lifeSpan)
    {
        return appearance->SpawnParticle(spawn, ageOffset, lifeSpan);
    }

    // SetNodeAge on every node, with the original argument.
    // Retail: 0x0621f7f0
    __declspec(noinline) Genresult DACOM_API CFXEffectObject::SetAge(float age)
    {
        return WalkNodes(&IGenericFx::SetNodeAge, age);
    }

    // SetNodeOuterTime on every node, with the original argument.
    // Retail: 0x0621f820
    __declspec(noinline) Genresult DACOM_API CFXEffectObject::SetOuterTime(float outerTime)
    {
        return WalkNodes(&IGenericFx::SetNodeOuterTime, outerTime);
    }

    // SetNodeLODInput on every node, with the original argument.
    // Retail: 0x0621f850
    __declspec(noinline) Genresult DACOM_API CFXEffectObject::SetLODInput(float lodInput)
    {
        return WalkNodes(&IGenericFx::SetNodeLODInput, lodInput);
    }

    __declspec(noinline) Genresult CFXEffectObject::WalkNodes(
        Genresult (DACOM_API IGenericFx::*method)(float), float value)
    {
        const unsigned long count = m_NodeCount;
        FXEffectNodeRec* record = m_Nodes;
        for (unsigned long index = 0; index < count; ++index, ++record)
        {
            (static_cast<IGenericFx*>(record->Node)->*method)(value);
        }
        return GR_OK;
    }

    // The callers compare a field through x87, then forward its raw bits.
    __declspec(noinline) void CFXParticleAppearance::ForwardEffectFloat(
        IFxEffect* effect, Genresult (DACOM_API IFxEffect::*method)(float),
        const float& value)
    {
        (effect->*method)(value);
    }

    // The callers first store through x87 in their own translation unit, then pass the
    // original parameter by reference to this pure forwarding walk.
    __declspec(noinline) void CFXParticleAppearance::ForwardChildFloat(
        Genresult (DACOM_API IFxEffect::*method)(float), const float& value)
    {
        PooledParticle* record = m_InstanceListHead;
        while (record != nullptr)
        {
            ParticleAppRecord* const r = static_cast<ParticleAppRecord*>(record);
            if (r->LifeEffect != nullptr)
                (r->LifeEffect->*method)(value);
            if (r->DeathEffect != nullptr)
                (r->DeathEffect->*method)(value);
            record = record->Next;
        }
    }
}
#pragma float_control(pop)
