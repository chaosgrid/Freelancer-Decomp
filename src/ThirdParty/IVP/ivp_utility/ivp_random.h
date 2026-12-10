// Declaration of IVP_FastRandomFloat: the IVP library's multiplicative-congruential random
// number generator.
//
// Retail: Common.dll (Ipion physics), the IVP fast random generator.

#pragma once

// A multiplicative-congruential PRNG. The 32-bit global seed is multiplied by
// 75 each call (natural 32-bit wraparound) and its low 16 bits scaled by 2^-16
// to a float in [0, 1).
//
// Callers: IVP_Simulation_Unit::simulate_single_sim_unit_psi's
// reseed of the environment's next_movement_check countdown
// (15 - ftol(rand * -5.0f)); not gameplay-visible randomness.
float IVP_FastRandomFloat();
