// Declaration of the forwarder that hands a float to an IFxEffect method without converting it.
//
// Port-only: a private boundary for the modern compiler; the value stays in its original
// object.

#pragma once

#include "Alchemy/Alchemy.h"

// Private client forwarding boundary; the value stays in its original float object.
void ForwardAlchemyEffectFloat(IFxEffect* effect,
                              Genresult (DACOM_API IFxEffect::*method)(float),
                              const float& value);
