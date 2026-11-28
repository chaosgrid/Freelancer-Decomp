// Declarations shared by EngBase.cpp and EngBaseTypedChannel.cpp: the 3DMathEngine call wrappers
// that both the channel code and the module entry file use.

#pragma once

#include "EngBase.h"

static GENRESULT MathMulMatrix(I3DMathEngine* Math, Matrix* Dst, const Matrix* A, const Matrix* B)
{
    return Math->MulMatrix(*Dst, *A, *B);
}

static GENRESULT MathTransformMatrix(I3DMathEngine* Math, Vector* Dst, const Matrix* A, const Vector* B)
{
    return Math->TransformMatrix(*Dst, *A, *B);
}
