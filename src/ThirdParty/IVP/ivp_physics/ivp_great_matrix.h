// Declarations of the IVP linear-constraint solver used by the friction solver: a dense matrix
// with Gauss elimination (IVP_Great_Matrix_Many_Zero) and an incremental L/U pair
// (IVP_Incr_L_U_Matrix).
//
// The classes are described in the block below.
//
// Retail: Common.dll (Ipion physics), IVP_Great_Matrix.

#pragma once

#include <cstddef>

#include "../ivp_utility/ivp_u_memory.h"

// ============================================================================
// IVP linear-constraint solver. The three classes are all built by
// IVP_Friction_Solver::SolveLinearEquationAndPush:
//   - IVP_Great_Matrix_Many_Zero: a dense row-aligned matrix with a
//     right-hand side and a result vector; Gauss elimination with partial
//     pivoting.
//   - IVP_Incr_L_U_Matrix: an incrementally maintained L/U pair, embedded in
//     the solver as LuMatrix.
//   - IVP_Linear_Constraint_Solver: the LCP solver. It has no constructor of
//     its own; only its four IVP_Great_Matrix_Many_Zero members are
//     constructed.
//
// x87 stack values are `double` here. All buffers come from an IVP_U_Memory
// arena (32-byte aligned); several loops start at the 16-byte aligned-down
// address of a row and process whole blocks of four floats, so they can touch
// up to three elements outside the logical range, as in the original.
//
// Names follow the Ipion SDK where the role is certain.
// ============================================================================

class IVP_Great_Matrix_Many_Zero
{
public:
    float  MatrixEps;      // 1e-9 from the ctor
    int    Columns;
    int    AlignedRowLen;  // row stride in floats (multiple of 4)
    float* MatrixValues;   // Columns rows of AlignedRowLen floats
    float* DesiredVector;  // right-hand side (overwritten by the solve)
    float* ResultVector;

    IVP_Great_Matrix_Many_Zero();

    // 1 if Desired[Row] <= |Desired[Row] * 1e-5| + Row . Result.
    int TestResultRow(int Row) const;
    // Row Second += Factor * row First (from the aligned block of element
    // [First][First]); Desired[Second] += Factor * Desired[First].
    void AddMultipleLine(int First, int Second, float Factor);
    int SolveGreatMatrixManyZero();
    void AlignMatrixValues();
    void FindPivotInColumn(int Col);
    void ExchangeRows(int RowA, int RowB);
    void TransformToLowerNullTriangle();
    int SolveLowerNullMatrix();
    // Copy the Indices x Indices sub-matrix (and right-hand side) out of Big.
    void FillFromBiggerMatrix(IVP_Great_Matrix_Many_Zero const* Big, int const* Indices, int Count);
    // Result = Matrix * Desired.
    void MultAlignedMatrix();
};

class IVP_Incr_L_U_Matrix
{
public:
    float  MatrixEps;      // SolverEps * 10, set by the solver's init
    float* LMatrix;
    float* UMatrix;
    int    Field_0x0C;     // never read or written
    int    Field_0x10;     // never read or written
    float* InputVec;
    float* OutVec;
    float* TempVec;
    float* MultVec;
    int    AlignedRowLen;
    int    NSub;

    int NormalizeRowL(int Row);
    int NormalizeRowU(int Row);
    void ExchangeRowsLU(int RowA, int RowB);
    void PivotInColumnU(int Col);
    // Row Dst -= Factor * row Src in U (right of Src) and L; U[Dst][Src] = 0.
    void SubtractRowLU(int Src, int Dst, float Factor);
    // Row Dst -= Factor * row Src in L; L[Dst][Src] = 0.
    void SubtractRowLZero(int Src, int Dst, float Factor);
    int FactorFull();
    int AddNewRowAndColumn();
    int RemoveRowAndColumn(int Index);
    void ExchangeColumnsL(int ColA, int ColB);
    void ExchangeColumnsU(int ColA, int ColB);
    // Temp = L * Mult.
    void MultVecWithL();
    // Back substitution through U, Out = Temp.
    void SolveUpperTriangle();
    // Out = U^-1 L Input.
    void SolveLU();
    // Row Dst -= Factor * row Src in L (no zeroing).
    void SubtractRowL(int Src, int Dst, float Factor);
};

class IVP_Linear_Constraint_Solver
{
public:
    float  SolverEps;
    float  GaussEps;
    float  TestEps;               // SolverEps * 1000
    float  MaxStepLen;
    float* FullA;                 // NVariables rows, AlignedSize stride
    float* FullB;
    float* Residual;              // = LuMatrix.TempVec
    float* FullX;
    float* DeltaF;
    float* Accel;
    float* DeltaAccel;
    float* ResetX;
    float* ResetAccel;
    int*   ActivesInactivesIgnored; // permutation: [0,RActives) actives, [RActives,IgnoredPos) inactives
    int*   VariableIsFoundAt;     // inverse permutation
    int    NVariables;
    int    AlignedSize;
    int    RActives;
    int    AlignedSubSize;
    int    IgnoredPos;
    int    Field_0x50;            // zeroed by InitAndSolveLc, never read
    int    SubSolverCalls;        // incremented each time the Gauss sub-solver is used
    int    FirstPermuteIndex;
    int    SecondPermuteIndex;
    int    FirstPermuteInactive;
    int    SecondPermuteInactive;
    // SubSolverStatus values.
    enum : int
    {
        SUB_SOLVER_LU_VALID = 0,
        SUB_SOLVER_REFACTOR_PENDING = 1,
        SUB_SOLVER_LU_FAILED = 2,
    };

    int    SubSolverStatus;       // SUB_SOLVER_*
    IVP_Incr_L_U_Matrix        LuMatrix;
    IVP_Great_Matrix_Many_Zero LuSubSolver;
    IVP_Great_Matrix_Many_Zero FullAMatrix;
    IVP_Great_Matrix_Many_Zero Field_0xC8;   // constructed but unused
    IVP_Great_Matrix_Many_Zero SubSolverMat; // eps/buffers set by InitAndSolveLc, never read

    int InitAndSolveLc(float* A, float* B, float* X, int N, int NumActives, IVP_U_Memory* Mem);

    void UpdateDeltaAccelOfInactives();
    // Residual = A * X - B.
    void ComputeResidual();
    int SolutionIsCorrect();
    void AllocateMemory(IVP_U_Memory* Mem);
    void RemoveVariableFromLU(int Index);
    void AddVariableToLU();
    void DoALittleRandomPermutation();
    void MoveNotNecessaryActivesToInactives();
    // `this` is not used.
    void IncreaseStepCount(int* StepCount);
    int FullSolveLc();
    void ExchangeActivesInactives(int IndexA, int IndexB);
    void UpdateStepVectors(float StepLen);
    int GetFDelta();
    int SetupLUFromActives();
    void SortActivesByX();
    void StartFromResetX();
    void StartWithActives(int NumActives);
    int Restart();
    void MoveVariableToEnd(int Index);
    int RemoveInvalidActives();
};
