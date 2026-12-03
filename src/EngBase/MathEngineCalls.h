// Declarations shared by EngBase.cpp and EngBaseTypedChannel.cpp: the 3DMathEngine call wrappers
// that both the channel code and the module entry file use.

#pragma once

#include "EngBaseInternal.h"

static Genresult MathMulMatrix(CI3DMathEngine* math, Matrix* dst, const Matrix* a, const Matrix* b)
{
    return math->MulMatrix(*dst, *a, *b);
}

static Genresult MathTransformMatrix(CI3DMathEngine* math, Vector* dst, const Matrix* a, const Vector* b)
{
    return math->TransformMatrix(*dst, *a, *b);
}
