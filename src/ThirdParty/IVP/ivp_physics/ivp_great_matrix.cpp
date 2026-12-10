// Implementation of the IVP linear-constraint solver (ivp_great_matrix.h): Gauss elimination with
// partial pivoting and the incrementally maintained L/U matrix.
//
// x87 compares keep their NaN side:
// `!(a >= b)` is true for unordered operands, `a > b` false.
//
// Retail: Common.dll (Ipion physics), IVP_Great_Matrix.

#include "ivp_great_matrix.h"

#include <cmath>
#include <cstdint>

// Helpers local to this file.
namespace
{
    // Rounds a float pointer down to a 16-byte boundary.
    float* AlignDown16(float* Ptr)
    {
        return reinterpret_cast<float*>(reinterpret_cast<uintptr_t>(Ptr) & ~static_cast<uintptr_t>(0xF));
    }

    // (Ptr - AlignDown16(Ptr)) / 4: floats between the aligned block start and Ptr.
    int FloatsAboveBlock(float const* Ptr)
    {
        return static_cast<int>(reinterpret_cast<uintptr_t>(Ptr) & 0xF) >> 2;
    }

    // The four-wide `Dst[k] = Factor * Src[k] + Dst[k]` loop shared by
    // AddMultipleLine, SubtractRowLU, SubtractRowLZero and SubtractRowL:
    // nothing for Count <= 0, else (Count + 3) / 4 blocks. Product and sum
    // stay on the x87 stack; each element is rounded to float on store.
    void AddScaledBlocks(float* Dst, float const* Src, int Count, float Factor)
    {
        if (Count <= 0)
            return;
        unsigned int Blocks = static_cast<unsigned int>(Count + 3) >> 2;
        do
        {
            for (int K = 0; K < 4; ++K)
                Dst[K] = (float)((double)(Factor) * (double)(Src[K]) + (double)(Dst[K]));
            Dst += 4;
            Src += 4;
            --Blocks;
        } while (Blocks != 0);
    }

    // The four-wide `P[k] = Factor * P[k]` loop of NormalizeRowL / NormalizeRowU.
    void ScaleBlocks(float* P, int Count, float Factor)
    {
        if (Count <= 0)
            return;
        unsigned int Blocks = static_cast<unsigned int>(Count + 3) >> 2;
        do
        {
            for (int K = 0; K < 4; ++K)
                P[K] = (float)((double)(Factor) * (double)(P[K]));
            P += 4;
            --Blocks;
        } while (Blocks != 0);
    }

    // The four-wide swap loop of ExchangeRows / ExchangeRowsLU.
    void SwapBlocks(float* A, float* B, int Count)
    {
        if (Count <= 0)
            return;
        unsigned int Blocks = static_cast<unsigned int>(Count + 3) >> 2;
        do
        {
            for (int K = 0; K < 4; ++K)
            {
                float Tmp = A[K];
                A[K] = B[K];
                B[K] = Tmp;
            }
            A += 4;
            B += 4;
            --Blocks;
        } while (Blocks != 0);
    }

    // Zeroes (Count + 4) & 0x3ffffffc floats; nothing for a negative Count.
    void ZeroBlocks(float* P, int Count)
    {
        if (Count < 0)
            return;
        unsigned int Dwords = static_cast<unsigned int>(Count + 4) & 0x3ffffffcu;
        for (unsigned int I = 0; I < Dwords; ++I)
            P[I] = 0.0f;
    }
} // namespace

// ============================================================================
// IVP_Great_Matrix_Many_Zero
// ============================================================================

// MatrixEps = 1e-9; the three buffers and Columns = 0.
// AlignedRowLen is not written.
// Retail: 0x06366400
IVP_Great_Matrix_Many_Zero::IVP_Great_Matrix_Many_Zero()
{
    MatrixEps = 1e-9f;
    MatrixValues = nullptr;
    DesiredVector = nullptr;
    ResultVector = nullptr;
    Columns = 0;
}

// Retail: 0x06366070
int IVP_Great_Matrix_Many_Zero::TestResultRow(int Row) const
{
    double Sum = 0.0;
    float const* RowPtr = MatrixValues + AlignedRowLen * Row;
    for (int I = 0; I < Columns; ++I)
        Sum = (double)(ResultVector[I]) * (double)(RowPtr[I]) + Sum;

    double Lhs = std::fabs((double)(DesiredVector[Row]) * (double)(1e-5f)) + Sum;
    if (!(Lhs >= (double)(DesiredVector[Row]))) // less or unordered -> 0
        return 0;
    return 1;
}

// Retail: 0x063660d0
void IVP_Great_Matrix_Many_Zero::AddMultipleLine(int First, int Second, float Factor)
{
    float* Src = MatrixValues + (AlignedRowLen + 1) * First;
    float* DstBlock = AlignDown16(MatrixValues + AlignedRowLen * Second + First);
    int Count = FloatsAboveBlock(Src) + Columns - First;
    AddScaledBlocks(DstBlock, AlignDown16(Src), Count, Factor);

    DesiredVector[Second] = (float)((double)(Factor) * (double)(DesiredVector[First]) +
                                               (double)(DesiredVector[Second]));
}

// Retail: 0x06366180
int IVP_Great_Matrix_Many_Zero::SolveGreatMatrixManyZero()
{
    TransformToLowerNullTriangle();
    return SolveLowerNullMatrix();
}

// Retail: 0x063661a0
void IVP_Great_Matrix_Many_Zero::AlignMatrixValues()
{
    MatrixValues = reinterpret_cast<float*>((reinterpret_cast<uintptr_t>(MatrixValues) + 0xc) & ~static_cast<uintptr_t>(0xF));
}

// Retail: 0x063661b0
void IVP_Great_Matrix_Many_Zero::FindPivotInColumn(int Col)
{
    float Best = std::fabs(MatrixValues[(AlignedRowLen + 1) * Col]);
    int Pivot = -1;
    for (int Row = Columns - 1; Row > Col; --Row)
    {
        float Value = std::fabs(MatrixValues[AlignedRowLen * Row + Col]);
        if (Value > Best) // not greater or unordered keeps the old pivot
        {
            Best = Value;
            Pivot = Row;
        }
    }
    if (Pivot >= 0)
        ExchangeRows(Col, Pivot);
}

// Retail: 0x06366220
void IVP_Great_Matrix_Many_Zero::ExchangeRows(int RowA, int RowB)
{
    SwapBlocks(MatrixValues + AlignedRowLen * RowA, MatrixValues + AlignedRowLen * RowB, Columns);
    float Tmp = DesiredVector[RowA];
    DesiredVector[RowA] = DesiredVector[RowB];
    DesiredVector[RowB] = Tmp;
}

// Retail: 0x063662a0
void IVP_Great_Matrix_Many_Zero::TransformToLowerNullTriangle()
{
    for (int Col = 0; Col < Columns; ++Col)
    {
        FindPivotInColumn(Col);
        float Pivot = MatrixValues[(AlignedRowLen + 1) * Col];
        if (!(std::fabs(Pivot) >= MatrixEps)) // below eps or unordered: next column
            continue;
        float Inv = (float)((double)(-1.0f) / (double)(Pivot));
        for (int Row = Col + 1; Row < Columns; ++Row)
        {
            float Value = MatrixValues[AlignedRowLen * Row + Col];
            if (std::fabs(Value) > MatrixEps) // not greater or unordered skips the row
                AddMultipleLine(Col, Row, (float)((double)(Value) * (double)(Inv)));
        }
    }
}

// Retail: 0x06366340
int IVP_Great_Matrix_Many_Zero::SolveLowerNullMatrix()
{
    for (int Row = Columns - 1; Row >= 0; --Row)
    {
        double Sum = DesiredVector[Row];
        float const* RowPtr = MatrixValues + AlignedRowLen * Row;
        for (int K = Columns - 1; K > Row; --K)
            Sum = Sum - (double)(DesiredVector[K]) * (double)(RowPtr[K]);

        float Diag = RowPtr[Row];
        if (std::fabs(Diag) >= MatrixEps)
        {
            DesiredVector[Row] = (float)(Sum / (double)(Diag));
            continue;
        }
        if (!((double)(MatrixEps) * (double)(1000.0f) > std::fabs(Sum))) // not greater or unordered fails
        {
            for (int I = Columns - 1; I >= 0; --I)
                ResultVector[I] = 0.0f;
            return 0;
        }
        DesiredVector[Row] = 0.0f;
    }
    for (int I = 0; I < Columns; ++I)
        ResultVector[I] = DesiredVector[I];
    return 1;
}

// Retail: 0x06366420
void IVP_Great_Matrix_Many_Zero::FillFromBiggerMatrix(IVP_Great_Matrix_Many_Zero const* Big, int const* Indices, int Count)
{
    if (Count == 0)
        return;
    if (Indices[Count - 1] == Count - 1)
    {
        // Identity prefix: whole aligned rows are copied in blocks of four.
        for (int I = 0; I < Count; ++I)
        {
            float const* Src = Big->MatrixValues + Indices[I] * Big->AlignedRowLen;
            float* Dst = MatrixValues + AlignedRowLen * I;
            if (AlignedRowLen - 1 >= 0)
            {
                unsigned int Blocks = static_cast<unsigned int>(AlignedRowLen - 1 + 4) >> 2;
                do
                {
                    for (int K = 0; K < 4; ++K)
                        Dst[K] = Src[K];
                    Dst += 4;
                    Src += 4;
                    --Blocks;
                } while (Blocks != 0);
            }
            DesiredVector[I] = Big->DesiredVector[Indices[I]];
        }
        return;
    }
    for (int I = 0; I < Count; ++I)
    {
        float* Dst = MatrixValues + AlignedRowLen * I;
        float const* Src = Big->MatrixValues + Indices[I] * Big->AlignedRowLen;
        for (int J = 0; J < Count; ++J)
            Dst[J] = Src[Indices[J]];
        DesiredVector[I] = Big->DesiredVector[Indices[I]];
    }
}

// Retail: 0x06366540
void IVP_Great_Matrix_Many_Zero::MultAlignedMatrix()
{
    for (int Row = 0; Row < Columns; ++Row)
    {
        double Sum = 0.0;
        float const* RowPtr = MatrixValues + Row * AlignedRowLen;
        for (int K = 0; K < Columns; ++K)
            Sum = (double)(DesiredVector[K]) * (double)(RowPtr[K]) + Sum;
        ResultVector[Row] = (float)(Sum);
    }
}

// ============================================================================
// IVP_Incr_L_U_Matrix
// ============================================================================

// Retail: 0x063678c0
int IVP_Incr_L_U_Matrix::NormalizeRowL(int Row)
{
    float* RowPtr = LMatrix + AlignedRowLen * Row;
    float Diag = RowPtr[Row];
    if (!(std::fabs(Diag) >= MatrixEps))
        return 0;
    float Inv = (float)((double)(1.0f) / (double)(Diag));
    ScaleBlocks(AlignDown16(RowPtr), FloatsAboveBlock(RowPtr) + NSub, Inv);
    RowPtr[Row] = 1.0f;
    return 1;
}

// Retail: 0x06367960
int IVP_Incr_L_U_Matrix::NormalizeRowU(int Row)
{
    int DiagIndex = AlignedRowLen * Row + Row;
    float Diag = UMatrix[DiagIndex];
    if (!(std::fabs(Diag) >= MatrixEps))
        return 0;
    float Inv = (float)((double)(1.0f) / (double)(Diag));

    float* LRow = LMatrix + AlignedRowLen * Row;
    ScaleBlocks(AlignDown16(LRow), FloatsAboveBlock(LRow) + NSub, Inv);

    float* URight = UMatrix + DiagIndex + 1;
    ScaleBlocks(AlignDown16(URight), FloatsAboveBlock(URight) - Row + NSub - 1, Inv);

    UMatrix[DiagIndex] = 1.0f;
    return 1;
}

// Retail: 0x06367a60
void IVP_Incr_L_U_Matrix::ExchangeRowsLU(int RowA, int RowB)
{
    float* UA = UMatrix + AlignedRowLen * RowA + RowA;
    SwapBlocks(AlignDown16(UA), AlignDown16(UMatrix + RowA + AlignedRowLen * RowB), FloatsAboveBlock(UA) - RowA + NSub);

    float* LA = LMatrix + AlignedRowLen * RowA;
    SwapBlocks(AlignDown16(LA), AlignDown16(LMatrix + AlignedRowLen * RowB), FloatsAboveBlock(LA) + NSub);
}

// Retail: 0x06367b40
void IVP_Incr_L_U_Matrix::PivotInColumnU(int Col)
{
    float Best = std::fabs(UMatrix[(AlignedRowLen + 1) * Col]);
    int Pivot = Col;
    for (int Row = NSub - 1; Row > Col; --Row)
    {
        float Value = std::fabs(UMatrix[AlignedRowLen * Row + Col]);
        if (Value > Best) // not greater or unordered keeps the old pivot
        {
            Best = Value;
            Pivot = Row;
        }
    }
    if (Pivot != Col)
        ExchangeRowsLU(Col, Pivot);
}

// Retail: 0x06367bb0
void IVP_Incr_L_U_Matrix::SubtractRowLU(int Src, int Dst, float Factor)
{
    float NegFactor = -Factor;

    float* USrc = UMatrix + AlignedRowLen * Src + Src + 1;
    AddScaledBlocks(AlignDown16(UMatrix + AlignedRowLen * Dst + Src + 1), AlignDown16(USrc),
                    FloatsAboveBlock(USrc) - Src + NSub - 1, NegFactor);

    float* LSrc = LMatrix + AlignedRowLen * Src;
    AddScaledBlocks(AlignDown16(LMatrix + AlignedRowLen * Dst), AlignDown16(LSrc), FloatsAboveBlock(LSrc) + NSub, NegFactor);

    UMatrix[AlignedRowLen * Dst + Src] = 0.0f;
}

// Retail: 0x06367d00
void IVP_Incr_L_U_Matrix::SubtractRowLZero(int Src, int Dst, float Factor)
{
    float NegFactor = -Factor;
    float* LSrc = LMatrix + AlignedRowLen * Src;
    float* LDst = LMatrix + AlignedRowLen * Dst;
    AddScaledBlocks(AlignDown16(LDst), AlignDown16(LSrc), FloatsAboveBlock(LSrc) + NSub, NegFactor);
    LDst[Src] = 0.0f;
}

// Retail: 0x06367db0
int IVP_Incr_L_U_Matrix::FactorFull()
{
    if (NSub == 0)
        return 1;

    // L = identity on the NSub x NSub block (each row zeroed from its aligned start).
    for (int Row = NSub - 1; Row >= 0; --Row)
    {
        float* LRow = LMatrix + AlignedRowLen * Row;
        ZeroBlocks(AlignDown16(LRow), FloatsAboveBlock(LRow) + NSub - 1);
        LRow[Row] = 1.0f;
    }

    for (int Next = 1; Next < NSub; ++Next)
    {
        int Col = Next - 1;
        PivotInColumnU(Col);
        if (NormalizeRowU(Col) == 0)
            return 0;
        for (int Row = NSub - 1; Row >= Next; --Row)
        {
            float Value = UMatrix[AlignedRowLen * Row + Col];
            if (Value < 0.0f || Value > 0.0f) // equal or unordered skips
                SubtractRowLU(Col, Row, Value);
        }
    }
    return NormalizeRowU(NSub - 1) != 0 ? 1 : 0;
}

// Retail: 0x06367e90
int IVP_Incr_L_U_Matrix::AddNewRowAndColumn()
{
    for (int I = NSub - 1; I >= 0; --I)
        MultVec[I] = InputVec[I];
    MultVecWithL();
    for (int I = NSub - 1; I >= 0; --I)
        UMatrix[AlignedRowLen * I + NSub] = TempVec[I];
    for (int I = NSub - 1; I >= 0; --I)
        LMatrix[AlignedRowLen * I + NSub] = 0.0f;

    float* NewLRow = LMatrix + AlignedRowLen * NSub;
    ZeroBlocks(AlignDown16(NewLRow), FloatsAboveBlock(NewLRow) + NSub - 1);
    LMatrix[(AlignedRowLen + 1) * NSub] = 1.0f;

    int NewRowOffset = AlignedRowLen * NSub;
    NSub = NSub + 1;
    for (int I = 0; I < NSub - 1; ++I)
        SubtractRowLU(I, NSub - 1, UMatrix[NewRowOffset + I]); // read fresh each pass

    return NormalizeRowU(NSub - 1);
}

// Retail: 0x06367f80
int IVP_Incr_L_U_Matrix::RemoveRowAndColumn(int Index)
{
    ExchangeColumnsL(Index, NSub - 1);
    ExchangeColumnsU(Index, NSub - 1);

    for (int Row = NSub - 2; Row > Index; --Row)
    {
        float Value = UMatrix[AlignedRowLen * Row + Index];
        if (Value < 0.0f || Value > 0.0f)
            SubtractRowL(NSub - 1, Row, Value);
        UMatrix[AlignedRowLen * Row + Index] = 0.0f;
    }

    if (NormalizeRowU(Index) != 1)
    {
        SubtractRowL(NSub - 1, Index, -1.0f);
        UMatrix[(AlignedRowLen + 1) * Index] = 1.0f;
    }

    for (int Col = Index; Col < NSub - 1; ++Col)
    {
        float Value = UMatrix[AlignedRowLen * (NSub - 1) + Col];
        if (Value < 0.0f || Value > 0.0f)
            SubtractRowLU(Col, NSub - 1, Value);
    }

    if (NormalizeRowL(NSub - 1) != 1)
    {
        NSub = NSub - 1;
        return 0;
    }

    int Last = NSub - 1;
    for (int Row = Last - 1; Row >= 0; --Row)
    {
        float Value = LMatrix[AlignedRowLen * Row + Last];
        if (Value < 0.0f || Value > 0.0f)
            SubtractRowLZero(Last, Row, Value);
    }
    NSub = NSub - 1;
    return 1;
}

// Retail: 0x063680e0
void IVP_Incr_L_U_Matrix::ExchangeColumnsL(int ColA, int ColB)
{
    for (int Row = 0; Row < NSub; ++Row)
    {
        float Tmp = LMatrix[Row * AlignedRowLen + ColA];
        LMatrix[Row * AlignedRowLen + ColA] = LMatrix[Row * AlignedRowLen + ColB];
        LMatrix[Row * AlignedRowLen + ColB] = Tmp;
    }
}

// Retail: 0x06368130
void IVP_Incr_L_U_Matrix::ExchangeColumnsU(int ColA, int ColB)
{
    for (int Row = 0; Row < NSub; ++Row)
    {
        float Tmp = UMatrix[Row * AlignedRowLen + ColA];
        UMatrix[Row * AlignedRowLen + ColA] = UMatrix[Row * AlignedRowLen + ColB];
        UMatrix[Row * AlignedRowLen + ColB] = Tmp;
    }
}

// Retail: 0x06368180
void IVP_Incr_L_U_Matrix::MultVecWithL()
{
    for (int Row = NSub - 1; Row >= 0; --Row)
    {
        double Sum = 0.0;
        float const* LRow = LMatrix + Row * AlignedRowLen;
        for (int K = NSub - 1; K >= 0; --K)
            Sum = (double)(LRow[K]) * (double)(MultVec[K]) + Sum;
        TempVec[Row] = (float)(Sum);
    }
}

// Retail: 0x063681d0
void IVP_Incr_L_U_Matrix::SolveUpperTriangle()
{
    for (int Row = NSub - 1; Row >= 0; --Row)
    {
        double Sum = 0.0;
        float const* URow = UMatrix + AlignedRowLen * Row;
        for (int K = NSub - 1; K > Row; --K)
            Sum = (double)(TempVec[K]) * (double)(URow[K]) + Sum;
        float Value = (float)((double)(TempVec[Row]) - Sum); // rounded once, stored twice
        TempVec[Row] = Value;
        OutVec[Row] = Value;
    }
}

// Retail: 0x06368230
void IVP_Incr_L_U_Matrix::SolveLU()
{
    for (int I = NSub - 1; I >= 0; --I)
        MultVec[I] = InputVec[I];
    MultVecWithL();
    SolveUpperTriangle();
}

// Retail: 0x06368260
void IVP_Incr_L_U_Matrix::SubtractRowL(int Src, int Dst, float Factor)
{
    float NegFactor = -Factor;
    float* LSrc = LMatrix + AlignedRowLen * Src;
    AddScaledBlocks(AlignDown16(LMatrix + AlignedRowLen * Dst), AlignDown16(LSrc), FloatsAboveBlock(LSrc) + NSub, NegFactor);
}

// ============================================================================
// IVP_Linear_Constraint_Solver
// ============================================================================

// Retail: 0x06366590
void IVP_Linear_Constraint_Solver::UpdateDeltaAccelOfInactives()
{
    for (int I = RActives; I < NVariables; ++I)
    {
        int Var = ActivesInactivesIgnored[I];
        float const* Row = FullAMatrix.MatrixValues + AlignedSize * Var;
        double Sum = 0.0;
        for (int K = 0; K < RActives; ++K)
        {
            int Active = ActivesInactivesIgnored[K];
            Sum = (double)(DeltaF[Active]) * (double)(Row[Active]) + Sum;
        }
        DeltaAccel[Var] = (float)(Sum + (double)(Row[ActivesInactivesIgnored[IgnoredPos]]));
    }
}

// Retail: 0x06366610
void IVP_Linear_Constraint_Solver::ComputeResidual()
{
    for (int I = 0; I < NVariables; ++I)
    {
        double Sum = 0.0;
        float const* Row = FullA + AlignedSize * I;
        for (int K = NVariables - 1; K >= 0; --K)
            Sum = (double)(Row[K]) * (double)(FullX[K]) + Sum;
        Residual[I] = (float)(Sum - (double)(FullB[I]));
    }
}

// Retail: 0x06366670
int IVP_Linear_Constraint_Solver::SolutionIsCorrect()
{
    ComputeResidual();
    for (int I = 0; I < RActives; ++I)
    {
        if (std::fabs(Residual[ActivesInactivesIgnored[I]]) > TestEps) // greater (ordered) -> 0
            return 0;
    }
    for (int I = RActives; I < NVariables; ++I)
    {
        int Var = ActivesInactivesIgnored[I];
        if (std::fabs((double)(Residual[Var]) - (double)(Accel[Var])) > (double)(TestEps))
            return 0;
    }
    return 1;
}

// The allocation order is the original's.
// Retail: 0x063666f0
void IVP_Linear_Constraint_Solver::AllocateMemory(IVP_U_Memory* Mem)
{
    ActivesInactivesIgnored = static_cast<int*>(Mem->GetMem(AlignedSize * 4));
    VariableIsFoundAt = static_cast<int*>(Mem->GetMem(AlignedSize * 4));
    Accel = static_cast<float*>(Mem->GetMem(AlignedSize * 4));
    DeltaAccel = static_cast<float*>(Mem->GetMem(AlignedSize * 4));
    DeltaF = static_cast<float*>(Mem->GetMem(AlignedSize * 4));
    ResetX = static_cast<float*>(Mem->GetMem(AlignedSize * 4));
    ResetAccel = static_cast<float*>(Mem->GetMem(AlignedSize * 4));
    LuMatrix.LMatrix = static_cast<float*>(Mem->GetMem(AlignedSize * NVariables * 4));
    LuMatrix.UMatrix = static_cast<float*>(Mem->GetMem(AlignedSize * NVariables * 4));
    LuMatrix.InputVec = static_cast<float*>(Mem->GetMem(AlignedSize * 4));
    LuMatrix.OutVec = static_cast<float*>(Mem->GetMem(AlignedSize * 4));
    LuMatrix.TempVec = static_cast<float*>(Mem->GetMem(AlignedSize * 4));
    LuMatrix.MultVec = static_cast<float*>(Mem->GetMem(AlignedSize * 4));
    LuSubSolver.MatrixValues = static_cast<float*>(Mem->GetMem(AlignedSize * NVariables * 4));
    LuSubSolver.DesiredVector = static_cast<float*>(Mem->GetMem(AlignedSize * 4));
    LuSubSolver.ResultVector = static_cast<float*>(Mem->GetMem(AlignedSize * 4));
    SubSolverMat.MatrixValues = static_cast<float*>(Mem->GetMem(AlignedSize * NVariables * 4));
    SubSolverMat.DesiredVector = static_cast<float*>(Mem->GetMem(AlignedSize * 4));
    SubSolverMat.ResultVector = static_cast<float*>(Mem->GetMem(AlignedSize * 4));
}

// Returns FullSolveLc's result.
// Retail: 0x063669b0
int IVP_Linear_Constraint_Solver::InitAndSolveLc(float* A, float* B, float* X, int N, int NumActives, IVP_U_Memory* Mem)
{
    NVariables = N;
    AlignedSize = (N + 3) & ~3;
    AllocateMemory(Mem);

    RActives = 0;
    IgnoredPos = 0;
    SolverEps = 1e-7f;
    GaussEps = 1e-7f;
    FullAMatrix.Columns = N;
    FullAMatrix.MatrixValues = A;
    TestEps = SolverEps * 1000.0f;
    SubSolverStatus = SUB_SOLVER_LU_VALID;
    MaxStepLen = 10000.0f;
    LuMatrix.AlignedRowLen = AlignedSize;
    LuMatrix.NSub = 0;
    LuMatrix.MatrixEps = SolverEps * 10.0f;
    Residual = LuMatrix.TempVec;
    LuSubSolver.MatrixEps = GaussEps;
    FullAMatrix.DesiredVector = DeltaF;
    SubSolverMat.MatrixEps = SolverEps;
    FullAMatrix.MatrixEps = SolverEps;
    FullAMatrix.ResultVector = DeltaAccel;
    FullAMatrix.AlignedRowLen = AlignedSize;

    // Runs to AlignedSize, not N: the caller's B / X buffers are AlignedSize
    // long.
    for (int I = 0; I < AlignedSize; ++I)
    {
        ActivesInactivesIgnored[I] = I;
        VariableIsFoundAt[I] = I;
        X[I] = 0.0f;
        Accel[I] = -B[I];
    }

    FullB = B;
    FullA = A;
    FullX = X;
    FirstPermuteIndex = 0;
    SecondPermuteIndex = 0;
    FirstPermuteInactive = 0;
    SecondPermuteInactive = 0;
    SubSolverCalls = 0;
    Field_0x50 = 0;

    StartWithActives(NumActives);
    int Result = FullSolveLc();

    FullAMatrix.ResultVector = nullptr;
    FullAMatrix.DesiredVector = nullptr;
    FullAMatrix.MatrixValues = nullptr;
    LuSubSolver.ResultVector = nullptr;
    LuSubSolver.DesiredVector = nullptr;
    LuSubSolver.MatrixValues = nullptr;
    SubSolverMat.ResultVector = nullptr;
    SubSolverMat.DesiredVector = nullptr;
    SubSolverMat.MatrixValues = nullptr;
    return Result;
}

// Retail: 0x06366b10
void IVP_Linear_Constraint_Solver::RemoveVariableFromLU(int Index)
{
    if (SubSolverStatus == SUB_SOLVER_LU_VALID)
    {
        if (LuMatrix.RemoveRowAndColumn(Index) != 1)
            SubSolverStatus = SUB_SOLVER_LU_FAILED;
        return;
    }
    LuMatrix.NSub = LuMatrix.NSub - 1;
}

// Retail: 0x06366b50
void IVP_Linear_Constraint_Solver::AddVariableToLU()
{
    int NewVar = ActivesInactivesIgnored[RActives - 1];
    if (SubSolverStatus != SUB_SOLVER_LU_VALID)
    {
        LuMatrix.NSub = LuMatrix.NSub + 1;
        return;
    }
    for (int I = 0; I < RActives; ++I)
        LuMatrix.UMatrix[LuMatrix.AlignedRowLen * LuMatrix.NSub + I] = FullA[AlignedSize * NewVar + ActivesInactivesIgnored[I]];
    for (int I = 0; I < RActives - 1; ++I)
        LuMatrix.InputVec[I] = FullA[ActivesInactivesIgnored[I] * AlignedSize + NewVar];
    if (LuMatrix.AddNewRowAndColumn() != 1)
        SubSolverStatus = SUB_SOLVER_LU_FAILED;
}

// Retail: 0x06366c00
void IVP_Linear_Constraint_Solver::DoALittleRandomPermutation()
{
    if (RActives < 2)
        return;
    FirstPermuteIndex = FirstPermuteIndex + 1;
    SecondPermuteIndex = SecondPermuteIndex + 2;
    while (FirstPermuteIndex >= RActives)
        FirstPermuteIndex = FirstPermuteIndex - RActives;
    while (SecondPermuteIndex >= RActives)
        SecondPermuteIndex = SecondPermuteIndex - RActives;
    ExchangeActivesInactives(FirstPermuteIndex, SecondPermuteIndex);

    int Ignored = IgnoredPos;
    SecondPermuteInactive = SecondPermuteInactive + 2;
    FirstPermuteInactive = FirstPermuteInactive + 1;
    int NumTail = NVariables - Ignored - 1;
    if (NumTail < 2)
        return;
    while (FirstPermuteInactive >= NumTail)
        FirstPermuteInactive = FirstPermuteInactive - NumTail;
    while (SecondPermuteInactive >= NumTail)
        SecondPermuteInactive = SecondPermuteInactive - NumTail;
    ExchangeActivesInactives(FirstPermuteInactive + Ignored + 1, SecondPermuteInactive + Ignored + 1);
}

// Retail: 0x06366cb0
void IVP_Linear_Constraint_Solver::MoveNotNecessaryActivesToInactives()
{
    for (int I = 0; I < RActives; ++I)
    {
        float* X = &FullX[ActivesInactivesIgnored[I]];
        if (*X >= SolverEps)
            continue;
        *X = 0.0f;
        ExchangeActivesInactives(I, RActives - 1);
        RActives = RActives - 1;
        RemoveVariableFromLU(I);
        --I;
    }
}

// Retail: 0x06366d10
void IVP_Linear_Constraint_Solver::IncreaseStepCount(int* StepCount)
{
    *StepCount = *StepCount + 1;
}

// Retail: 0x06366d20
int IVP_Linear_Constraint_Solver::FullSolveLc()
{
    float Eps = SolverEps;
    int StepCount = 0;
    int SmallStepCount = 0;
    int DidRealStep = 0;
    int TestCountdown = 7;
    float StepLen = 0.0f;
    float NegEps = 0.0f;
    int Limit = 0;
    int Var = 0;

LoopTop:
    if (DidRealStep != 0)
        IncreaseStepCount(&StepCount);
    if (StepCount > 0xfa)
        return 0;
    if (TestCountdown == 0)
    {
        if (SolutionIsCorrect() != 0)
            goto ResetCountdown;
        goto RestartSolve;
    }
    TestCountdown = TestCountdown - 1;

NextVariable:
    if (!(IgnoredPos < NVariables))
        return 1;
    Var = ActivesInactivesIgnored[IgnoredPos];

    if (SubSolverStatus > SUB_SOLVER_LU_VALID)
    {
        if (SubSolverStatus == SUB_SOLVER_REFACTOR_PENDING && DidRealStep != 0)
        {
            DoALittleRandomPermutation();
            if (SetupLUFromActives() == 1)
                SubSolverStatus = SUB_SOLVER_LU_VALID;
        }
        else
        {
            SubSolverStatus = SUB_SOLVER_REFACTOR_PENDING;
        }
    }

    if (!(std::fabs(Accel[Var]) >= Eps))
    {
        Limit = IgnoredPos;
        if (!(std::fabs(FullX[Var]) >= Eps))
            goto MoveIgnoredToInactive;
        goto MoveIgnoredToActive;
    }
    if (Accel[Var] >= 0.0f)
        goto MoveIgnoredToInactive;

    if (GetFDelta() == 0)
        goto RestartSolve;
    DeltaF[Var] = 1.0f;
    UpdateDeltaAccelOfInactives();
    for (int I = 0; I < RActives; ++I)
        DeltaAccel[ActivesInactivesIgnored[I]] = 0.0f;

    if (!((double)(MaxStepLen) * (double)(DeltaAccel[Var]) > -(double)(Accel[Var])))
    {
        Limit = -1;
        StepLen = 1e20f;
    }
    else
    {
        Limit = IgnoredPos;
        StepLen = (float)(-((double)(Accel[Var]) / (double)(DeltaAccel[Var])));
    }

    // Actives that would reach zero force.
    {
        int NumActives = RActives;
        if (NumActives > 0)
        {
            NegEps = -Eps;
            for (int I = 0; I < NumActives; ++I)
            {
                int Active = ActivesInactivesIgnored[I];
                float Df = DeltaF[Active];
                if (Df >= NegEps)
                    continue;
                double Step = -((double)(FullX[Active]) / (double)(Df));
                if (!(std::fabs(Step) >= (double)(Eps)) && !(FullX[Active] >= Eps))
                {
                    StepLen = (float)(Step);
                    Limit = I;
                    goto StepChosen;
                }
                if (!(Step >= (double)(StepLen) + (double)(Eps)))
                {
                    StepLen = (float)(Step);
                    Limit = I;
                }
            }
        }

        // Inactives whose acceleration would reach zero.
        int Ignored = IgnoredPos;
        if (NumActives < Ignored)
        {
            double NegSolverEps = -(double)(SolverEps); // kept unrounded
            for (int I = NumActives; I < Ignored; ++I)
            {
                int Inactive = ActivesInactivesIgnored[I];
                float Da = DeltaAccel[Inactive];
                if ((double)(Da) >= NegSolverEps)
                    continue;
                double Step = -((double)(Accel[Inactive]) / (double)(Da));
                if (!(Step >= (double)(StepLen) - (double)(Eps)))
                {
                    StepLen = (float)(Step);
                    Limit = I;
                }
            }
        }
    }

    if (!(StepLen >= 0.0f))
        StepLen = 0.0f;
    if (Limit < 0)
        return 0;

StepChosen:
    if (StepLen > MaxStepLen)
        goto RestartSolve;
    if (StepLen >= SolverEps)
    {
        SmallStepCount = 0;
    }
    else
    {
        SmallStepCount = SmallStepCount + 1;
        if (!(SmallStepCount <= (NVariables >> 1) + 2))
            goto RestartSolve;
    }

    DidRealStep = 1;
    UpdateStepVectors(StepLen);
    if (Limit < RActives)
    {
        FullX[ActivesInactivesIgnored[Limit]] = 0.0f;
        RActives = RActives - 1;
        ExchangeActivesInactives(RActives, Limit);
        RemoveVariableFromLU(Limit);
        goto LoopTop;
    }
    if (Limit < IgnoredPos)
    {
        if (StepLen > SolverEps)
            MoveNotNecessaryActivesToInactives();
        Accel[ActivesInactivesIgnored[Limit]] = 0.0f;
        ExchangeActivesInactives(RActives, Limit);
        RActives = RActives + 1;
        AddVariableToLU();
        goto LoopTop;
    }

MoveIgnoredToActive:
    MoveNotNecessaryActivesToInactives();
    Var = ActivesInactivesIgnored[Limit];
    Accel[Var] = 0.0f;
    if (!(FullX[Var] >= 0.0f))
        FullX[Var] = 0.0f;
    ExchangeActivesInactives(RActives, Limit);
    IgnoredPos = IgnoredPos + 1;
    RActives = RActives + 1;
    if (IgnoredPos >= NVariables)
        goto AllVariablesPlaced;
    AddVariableToLU();
    goto LoopTop;

MoveIgnoredToInactive:
    Var = ActivesInactivesIgnored[IgnoredPos];
    FullX[Var] = 0.0f;
    DidRealStep = 0;
    if (!(Accel[Var] >= 0.0f))
        Accel[Var] = 0.0f;
    IgnoredPos = IgnoredPos + 1;
    if (IgnoredPos < NVariables)
        goto LoopTop;

AllVariablesPlaced:
    TestCountdown = 0;
    goto LoopTop;

RestartSolve:
    IncreaseStepCount(&StepCount);
    if (StepCount > 0xfa)
        return 0;
    SmallStepCount = 0;
    if (Restart() == 0)
        return 0;

ResetCountdown:
    TestCountdown = 7;
    goto NextVariable;
}

// Retail: 0x06367130
void IVP_Linear_Constraint_Solver::ExchangeActivesInactives(int IndexA, int IndexB)
{
    int VarB = ActivesInactivesIgnored[IndexB];
    int VarA = ActivesInactivesIgnored[IndexA];
    ActivesInactivesIgnored[IndexA] = VarB;
    ActivesInactivesIgnored[IndexB] = VarA;
    VariableIsFoundAt[VarB] = IndexA;
    VariableIsFoundAt[VarA] = IndexB;
}

// Retail: 0x06367160
void IVP_Linear_Constraint_Solver::UpdateStepVectors(float StepLen)
{
    for (int I = 0; I < NVariables; ++I)
    {
        Accel[I] = (float)((double)(StepLen) * (double)(DeltaAccel[I]) + (double)(Accel[I]));
        FullX[I] = (float)((double)(StepLen) * (double)(DeltaF[I]) + (double)(FullX[I]));
    }
    for (int I = RActives; I < IgnoredPos; ++I)
    {
        float* A = &Accel[ActivesInactivesIgnored[I]];
        if (!(*A >= 0.0f))
            *A = 0.0f;
    }
    for (int I = 0; I < RActives; ++I)
    {
        float* X = &FullX[ActivesInactivesIgnored[I]];
        if (!(*X >= 0.0f))
            *X = 0.0f;
    }
}

// Retail: 0x06367210
int IVP_Linear_Constraint_Solver::GetFDelta()
{
    for (int I = 0; I < AlignedSize; ++I)
        DeltaF[I] = 0.0f;
    if (RActives == 0)
        return 1;

    int Result;
    if (SubSolverStatus == SUB_SOLVER_LU_VALID)
    {
        int Col = ActivesInactivesIgnored[IgnoredPos];
        for (int I = 0; I < RActives; ++I)
            LuMatrix.InputVec[I] = -FullA[ActivesInactivesIgnored[I] * AlignedSize + Col];
        LuMatrix.SolveLU();
        Result = 1;
    }
    else
    {
        LuSubSolver.Columns = RActives;
        SubSolverCalls = SubSolverCalls + 1;
        LuSubSolver.AlignedRowLen = (RActives + 3) & ~3;
        int Col = ActivesInactivesIgnored[IgnoredPos];
        for (int I = 0; I < RActives; ++I)
        {
            int RowVar = ActivesInactivesIgnored[I];
            LuSubSolver.DesiredVector[I] = -FullA[RowVar * AlignedSize + Col];
            for (int J = 0; J < RActives; ++J)
                LuSubSolver.MatrixValues[LuSubSolver.AlignedRowLen * I + J] = FullA[ActivesInactivesIgnored[J] + RowVar * AlignedSize];
        }
        Result = LuSubSolver.SolveGreatMatrixManyZero();
        for (int I = 0; I < RActives; ++I)
            LuMatrix.OutVec[I] = LuSubSolver.ResultVector[I];
    }

    for (int I = 0; I < RActives; ++I)
        DeltaF[ActivesInactivesIgnored[I]] = LuMatrix.OutVec[I];
    DeltaF[ActivesInactivesIgnored[IgnoredPos]] = 1.0f;
    return Result;
}

// Retail: 0x063673a0
int IVP_Linear_Constraint_Solver::SetupLUFromActives()
{
    for (int I = 0; I < RActives; ++I)
    {
        int Var = ActivesInactivesIgnored[I];
        LuMatrix.InputVec[I] = FullB[Var];
        float const* Row = FullA + AlignedSize * Var;
        float* URow = LuMatrix.UMatrix + I * LuMatrix.AlignedRowLen;
        for (int J = 0; J < RActives; ++J)
            URow[J] = Row[ActivesInactivesIgnored[J]];
    }
    return LuMatrix.FactorFull();
}

// Insertion sort of the actives, largest X first.
// Retail: 0x06367410
void IVP_Linear_Constraint_Solver::SortActivesByX()
{
    for (int I = 0; I + 1 < RActives; ++I)
    {
        if (FullX[ActivesInactivesIgnored[I]] >= FullX[ActivesInactivesIgnored[I + 1]])
            continue;
        ExchangeActivesInactives(I, I + 1);
        for (int K = I; K > 0; --K)
        {
            if (FullX[ActivesInactivesIgnored[K - 1]] >= FullX[ActivesInactivesIgnored[K]])
                break;
            ExchangeActivesInactives(K, K - 1);
        }
    }
}

// Retail: 0x06367480
void IVP_Linear_Constraint_Solver::StartFromResetX()
{
    FullAMatrix.DesiredVector = ResetX;
    FullAMatrix.ResultVector = ResetAccel;
    FullAMatrix.MultAlignedMatrix();
    FullAMatrix.DesiredVector = DeltaF;
    FullAMatrix.ResultVector = DeltaAccel;

    for (int I = 0; I < NVariables; ++I)
        ResetAccel[I] = ResetAccel[I] - FullB[I];
    for (int I = 0; I < RActives; ++I)
        ResetAccel[ActivesInactivesIgnored[I]] = 0.0f;
    for (int I = NVariables - 1; I >= 0; --I)
    {
        Accel[I] = ResetAccel[I];
        FullX[I] = ResetX[I];
    }
}

// Retail: 0x06367520
void IVP_Linear_Constraint_Solver::StartWithActives(int NumActives)
{
    AlignedSubSize = (NumActives + 3) & ~3;
    RActives = NumActives;
    IgnoredPos = NumActives;
    LuMatrix.NSub = NumActives;
    for (int I = 0; I < AlignedSize; ++I)
        ResetX[I] = 0.0f;

    if (SetupLUFromActives() == 1)
    {
        SubSolverStatus = SUB_SOLVER_LU_VALID;
        for (;;)
        {
            LuMatrix.SolveLU();
            for (int I = 0; I < RActives; ++I)
                ResetX[ActivesInactivesIgnored[I]] = LuMatrix.OutVec[I];
            StartFromResetX();

            int Index = RActives;
            int Var = 0;
            for (;;)
            {
                --Index;
                if (Index < 0)
                    return;
                Var = ActivesInactivesIgnored[Index];
                if (!(FullX[Var] >= 0.0f))
                    break;
            }
            FullX[Var] = 0.0f;
            ResetX[Var] = 0.0f;
            RActives = RActives - 1;
            IgnoredPos = IgnoredPos - 1;
            ExchangeActivesInactives(RActives, Index);
            RemoveVariableFromLU(Index);
            if (SubSolverStatus > SUB_SOLVER_LU_VALID)
            {
                for (int I = 0; I < NVariables; ++I)
                {
                    Accel[I] = 0.0f;
                    FullX[I] = 0.0f;
                }
                break;
            }
            for (int I = 0; I < RActives; ++I)
                LuMatrix.InputVec[I] = FullB[ActivesInactivesIgnored[I]];
        }
    }
    RActives = 0;
    IgnoredPos = 0;
    LuMatrix.NSub = 0;
}

// Retail: 0x06367660
int IVP_Linear_Constraint_Solver::Restart()
{
    for (;;)
    {
        LuMatrix.NSub = RActives;
        for (int I = 0; I < AlignedSize; ++I)
            ResetX[I] = 0.0f;
        DoALittleRandomPermutation();
        if (SetupLUFromActives() == 1)
        {
            SubSolverStatus = SUB_SOLVER_LU_VALID;
            LuMatrix.SolveLU();
            for (int I = 0; I < RActives; ++I)
                ResetX[ActivesInactivesIgnored[I]] = LuMatrix.OutVec[I];
        }
        else
        {
            SubSolverStatus = SUB_SOLVER_LU_FAILED;
            SortActivesByX();
            DoALittleRandomPermutation();
            LuSubSolver.Columns = RActives;
            LuSubSolver.AlignedRowLen = (RActives + 3) & ~3;
            for (int I = 0; I < RActives; ++I)
            {
                int RowVar = ActivesInactivesIgnored[I];
                LuSubSolver.DesiredVector[I] = FullB[RowVar];
                for (int J = 0; J < RActives; ++J)
                    LuSubSolver.MatrixValues[LuSubSolver.AlignedRowLen * I + J] = FullA[AlignedSize * RowVar + ActivesInactivesIgnored[J]];
            }
            int Result = LuSubSolver.SolveGreatMatrixManyZero();
            if (Result != 1)
                return Result;
            for (int I = 0; I < RActives; ++I)
                ResetX[ActivesInactivesIgnored[I]] = LuSubSolver.ResultVector[I];
        }
        StartFromResetX();
        if (!(RemoveInvalidActives() > 0))
            return 1;
    }
}

// Retail: 0x063677d0
void IVP_Linear_Constraint_Solver::MoveVariableToEnd(int Index)
{
    for (int Next = Index + 1, Prev = Index; Next < NVariables; ++Next, ++Prev)
        ExchangeActivesInactives(Prev, Next);
}

// Retail: 0x06367800
int IVP_Linear_Constraint_Solver::RemoveInvalidActives()
{
    int Removed = 0;
    for (int I = 0; I < RActives; ++I)
    {
        float* X = &FullX[ActivesInactivesIgnored[I]];
        if (*X >= SolverEps)
            continue;
        if (-SolverEps >= *X)
        {
            MoveVariableToEnd(I);
            Removed = Removed + 1;
            IgnoredPos = IgnoredPos - 1;
        }
        else
        {
            *X = 0.0f;
            ExchangeActivesInactives(I, RActives - 1);
        }
        RActives = RActives - 1;
        LuMatrix.NSub = LuMatrix.NSub - 1;
        --I;
        SubSolverStatus = SUB_SOLVER_REFACTOR_PENDING;
    }
    for (int I = RActives; I < IgnoredPos; ++I)
    {
        if (!(Accel[ActivesInactivesIgnored[I]] >= 0.0f))
        {
            MoveVariableToEnd(I);
            --I;
            IgnoredPos = IgnoredPos - 1;
        }
    }
    return Removed;
}
