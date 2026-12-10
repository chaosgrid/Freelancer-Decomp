// IVP_CoreTrap: the deliberate crash that the IVP library compiles into code paths that must
// never run.
//
// Retail: Common.dll (Ipion physics), the library's CORE macro.

#pragma once

#include <cstdint>

// The IVP library's CORE: a store of 0 to address zero that the original
// compiles into paths which must never run. It traps in every build; an
// assert would vanish under NDEBUG. Execution continues after it only in a
// debugger that skips the faulting instruction, as in the original.
inline void IVP_CoreTrap()
{
    volatile int32_t* Trap = nullptr;
    *Trap = 0;
}
