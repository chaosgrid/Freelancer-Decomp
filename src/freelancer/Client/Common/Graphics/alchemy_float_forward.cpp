// Two small functions compiled with per-file SSE2 settings so that a float argument is passed
// through to an Alchemy effect call as the original DWORD: the generic float forwarder and the
// ship's engine-effect parameter setter.
//
// The forwarder is a port helper that keeps the float bit-exact under the modern compiler.
//
// Retail: freelancer.exe, FUN_00447f50 (the engine setter, a member of ObjectShip).

#include "Common/Graphics/alchemy_float_forward.h"
#include "GameFlow/gf_object_ship.h"

// Per-file SSE2 is used only for argument copies, without arithmetic or /RTC.
// Per-file optimization permits native typed calls to copy the
// original argument DWORD. Setters and ordered comparisons stay /fp:precise.
#pragma float_control(precise, off, push)
__declspec(noinline) void ForwardAlchemyEffectFloat(
    IFxEffect* effect, Genresult (DACOM_API IFxEffect::*method)(float), const float& value)
{
    (effect->*method)(value);
}

// FUN_00447f50: each live engine effect takes the original argument through slot 6.
__declspec(noinline) void CObjectShip::SetEngineSparam(float sparam)
{
    int index = 0;
    for (index = 0; index < m_Visuals.m_Count; ++index)
    {
        IFxEffect* const effect = m_EngineFX[index].m_Particles.m_Effect;
        if (effect != nullptr)
            effect->SetOuterTime(sparam);
    }
}
#pragma float_control(pop)
