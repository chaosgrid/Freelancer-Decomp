// Declaration of IVP_Friction_Solver, the stack object of the friction pass.
//
// Built only by IVP_ListManager::DoPushesDistanceKeepers; its method names follow the Ipion SDK
// roles (setup_coords_mindists, calc_solver_PSI, ...).
//
// Retail: Common.dll (Ipion physics), IVP_Friction_Solver.

#pragma once

#include "ivp_great_matrix.h"
#include "../ivp_collision/ivp_mindist.h"
#include "../ivp_utility/ivp_u_vector.h"

class IVP_Environment;
class IVP_Event_Sim;

// ============================================================================
// IVP_Friction_Solver: the stack object of the friction pass. Built only by
// IVP_ListManager::DoPushesDistanceKeepers on its stack. Method names follow
// the Ipion SDK roles (setup_coords_mindists, calc_solver_PSI, ...).
// ============================================================================
class IVP_Friction_Solver
{
public:
    IVP_Great_Matrix_Many_Zero DistChangeMat;               // Columns = CtxListCount - ComplexNotNecessaryNumber, buffers from the environment's short_term_mem
    float ImpulseScale;                                     // set by NormizeConstraintEqu, not by the ctor
    IVP_Environment* Environment;
    const IVP_Event_Sim* EventSim;
    // Every contact record (each contact point's Owner) in matrix order;
    // 0x200 inline slots.
    IVP_U_Vector_Fixed<IVP_Impact_Solver_Long_Term, 0x200> DistsOfSystem;

    IVP_Friction_Solver(IVP_ListManager* FrictionSystem, const IVP_Event_Sim* EventSimIn);

    void SetupCoordsMindists(IVP_ListManager* FrictionSystem);

    // Fills the matrix and right-hand side, writes the matrix
    // indices of the "supposed active" dists to ActiveIsAtPos and returns how
    // many there are.
    int CalcSolverPSI(IVP_ListManager* FrictionSystem, int* ActiveIsAtPos);

    void SolveLinearEquationAndPush(IVP_ListManager* FrictionSystem, int* ActiveIsAtPos, int TotalActives,
                                    IVP_U_Memory* Mem);

    // Scales the matrix by 1/max(diagonal) and the right-hand side
    // by 1/max|rhs|, leaving the product of the two back-scales in ImpulseScale.
    void NormizeConstraintEqu();

    // Seeds ResultVector from the Gauss sub-solution and checks it;
    // 1 = accept.
    int TestGaussSolutionSuggestion(const float* Values, const int* Indices, int Count, IVP_U_Memory* Mem);

    // ResultVector[i] *= ImpulseScale.
    void ScaleResultVector();

    // The original returns 0, which its only caller discards.
    void DoResultingPushes(IVP_ListManager* FrictionSystem);
};
