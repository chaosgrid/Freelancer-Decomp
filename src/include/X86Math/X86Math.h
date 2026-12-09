// The public ABI of x86math.dll: CI3DMathEngine, the DACOM 3DMathEngine component that does the
// vector, matrix and quaternion work for everything.
//
// The interface is declared here and nowhere else (docs/cross_dll_protocol.md). The method
// order is the one x86math.dll implements. Types are in Math3D.h.
//
// Retail: x86math.dll.

#pragma once


#include "DACOM/DACOM.h"
#include "Math/Math3D.h"

#include "Port/BitCast.h"

// Types are 3x3 row-major Matrix, Transform = Matrix + translation, Quaternion = (W,X,Y,Z).

// GR_INVALID_PARMS / GR_INTERFACE_UNSUPPORTED are DACOM-wide result codes (DACOM.h), not part
// of this interface.

// The 3DMathEngine creation descriptor: the component descriptor with "3DMathEngine", and an
// implementation id the factory compares with its own, or null for any.
struct MathDesc : ComponentDesc
{
    const char* implementation;
};

// The math engine interface. The method order is fixed by x86math.dll and differs from the
// overload grouping in Liberty's 3dMath.h.
struct CI3DMathEngine : IDAComponent
{
    virtual Genresult DACOM_API Inverse(Matrix& dst, const Matrix& source) = 0;
    virtual Genresult DACOM_API Scale(Matrix& dst, const Matrix& source, float scale) = 0;
    virtual float DACOM_API Det(const Matrix& source) = 0;
    virtual Genresult DACOM_API MulQuat(Quaternion& dst, const Quaternion& a,
                                        const Quaternion& b) = 0;
    virtual Genresult DACOM_API MulTransform(Transform& dst, const Transform& a,
                                             const Transform& b) = 0;
    virtual Genresult DACOM_API MulMatrix(Matrix& dst, const Matrix& a, const Matrix& b) = 0;
    virtual Genresult DACOM_API TransformQuat(Vector& dst, const Quaternion& quat,
                                              const Vector& source) = 0;
    virtual Genresult DACOM_API TransformXform(Vector& dst, const Transform& xform,
                                               const Vector& source) = 0;
    virtual Genresult DACOM_API TransformMatrix(Vector& dst, const Matrix& mat,
                                                const Vector& source) = 0;
    virtual Genresult DACOM_API Rotate(Vector& dst, const Transform& xform,
                                       const Vector& source) = 0;
    virtual Genresult DACOM_API InverseRotate(Vector& dst, const Transform& xform,
                                              const Vector& source) = 0;
    virtual Genresult DACOM_API TransposeTransform(Vector& dst, const Matrix& mat,
                                                   const Vector& source) = 0;
    virtual Genresult DACOM_API InverseTransform(Vector& dst, const Transform& xform,
                                                 const Vector& source) = 0;
    virtual Genresult DACOM_API TransformListXform(Vector* dst, const Transform& xform,
                                                   const Vector* source, int count) = 0;
    virtual Genresult DACOM_API TransformListMatrix(Vector* dst, const Matrix& mat,
                                                    const Vector* source, int count) = 0;
    virtual Genresult DACOM_API TransposeTransformList(Vector* dst, const Matrix& mat,
                                                       const Vector* source, int count) = 0;
    virtual Genresult DACOM_API InverseTransformList(Vector* dst, const Transform& xform,
                                                     const Vector* source, int count) = 0;
    virtual Genresult DACOM_API MatrixToQuaternion(Quaternion& dst, const Matrix& source) = 0;
    virtual Genresult DACOM_API QuaternionToMatrix(Matrix& dst, const Quaternion& quat) = 0;
    virtual Genresult DACOM_API QuatSlerp(Quaternion& dst, const Quaternion& a,
                                          const Quaternion& b, float t) = 0;
    virtual Genresult DACOM_API GeneralInverse(Transform& dst, float& w,
                                               const Transform& source) = 0;
    virtual Genresult DACOM_API InvSqrt(float& dst, float x) = 0;
    virtual Genresult DACOM_API Sqrt(float& dst, float x) = 0;
};

// Call helper, not part of the interface: calls QuatSlerp with the weight's 32 bits put into
// the argument by an integer move, as the original callers push it. A float argument can be
// passed through an x87 load and store, which turns a signalling NaN into a quiet one. The
// argument takes the same stack space for both types.
inline Genresult I3DMathEngineQuatSlerpRaw(CI3DMathEngine* math, Quaternion& dst,
                                           const Quaternion& a, const Quaternion& b,
                                           const float* t)
{
    typedef Genresult(DACOM_API * QuatSlerpSlot)(CI3DMathEngine*, Quaternion&, const Quaternion&,
                                                   const Quaternion&, unsigned long);
    unsigned long const bits = BitCast<unsigned long>(*t);
    QuatSlerpSlot const slot =
        (*reinterpret_cast<QuatSlerpSlot const* const*>(math))[0x58 / sizeof(void*)];
    return slot(math, dst, a, b, bits);
}

// Creates a 3DMathEngine component through the component manager. Neither the manager nor the
// result is tested; the out slot starts null. Every module that uses the engine has its own
// copy; the callers keep their own caches.
inline CI3DMathEngine* Create3DMathEngine()
{
    MathDesc desc;
    desc.Size = sizeof(MathDesc);
    desc.InterfaceName = "3DMathEngine";
    desc.implementation = nullptr;
    void* instance = nullptr;
    DACOM_Acquire()->CreateInstance(&desc, &instance);
    return static_cast<CI3DMathEngine*>(instance);
}

// The lazy cache retail writes out at its call sites: `if (cache == 0) cache = create(); use cache`.
inline CI3DMathEngine* MathEngineCached(CI3DMathEngine*& cache)
{
    if (cache == nullptr)
        cache = Create3DMathEngine();
    return cache;
}
