// The public ABI of x86math.dll: CI3DMathEngine, the DACOM 3DMathEngine component that does the
// vector, matrix and quaternion work for everything.
//
// The interface is declared here and nowhere else (docs/cross_dll_protocol.md). The vtable
// order is from x86math.dll. Types are in Math3D.h.
//
// Retail: x86math.dll.

#pragma once


#include "DACOM/DACOM.h"
#include "Math/Math3D.h"

#include "Port/BitCast.h"

// Digital Anvil CI3DMathEngine — vtable order from EXE/Disasm/x86math.dll (PTR_FUN_06f73090).
// Types are 3x3 row-major Matrix, Transform = Matrix + translation, Quaternion = (W,X,Y,Z).

// GR_INVALID_PARMS / GR_INTERFACE_UNSUPPORTED are DACOM-wide result codes (DACOM.h), not part
// of this interface.

// The 3DMathEngine creation descriptor: size 0xC, "3DMathEngine", and an implementation id the
// factory compares with its own, or null for any.
struct MathDesc : Aggdesc
{
    const char* implementation;
};

static_assert(sizeof(MathDesc) == 0xC, "retail AGGDESC / DA3DMATHDESC size 0xC");

// Retail vtable slots 0–25. Overload grouping does not match reconstructed Liberty 3dMath.h.
struct CI3DMathEngine : IDAComponent
{
    virtual Genresult DACOM_API Inverse(Matrix& dst, const Matrix& source) = 0;                 // +0x0C
    virtual Genresult DACOM_API Scale(Matrix& dst, const Matrix& source, float scale) = 0;     // +0x10
    virtual float DACOM_API Det(const Matrix& source) = 0;                                      // +0x14
    virtual Genresult DACOM_API MulQuat(Quaternion& dst, const Quaternion& a,
                                        const Quaternion& b) = 0;                               // +0x18
    virtual Genresult DACOM_API MulTransform(Transform& dst, const Transform& a,
                                             const Transform& b) = 0;                           // +0x1C
    virtual Genresult DACOM_API MulMatrix(Matrix& dst, const Matrix& a, const Matrix& b) = 0; // +0x20
    virtual Genresult DACOM_API TransformQuat(Vector& dst, const Quaternion& quat,
                                              const Vector& source) = 0;                        // +0x24
    virtual Genresult DACOM_API TransformXform(Vector& dst, const Transform& xform,
                                               const Vector& source) = 0;                       // +0x28
    virtual Genresult DACOM_API TransformMatrix(Vector& dst, const Matrix& mat,
                                                const Vector& source) = 0;                      // +0x2C
    virtual Genresult DACOM_API Rotate(Vector& dst, const Transform& xform,
                                       const Vector& source) = 0;                               // +0x30
    virtual Genresult DACOM_API InverseRotate(Vector& dst, const Transform& xform,
                                              const Vector& source) = 0;                        // +0x34
    virtual Genresult DACOM_API TransposeTransform(Vector& dst, const Matrix& mat,
                                                   const Vector& source) = 0;                   // +0x38
    virtual Genresult DACOM_API InverseTransform(Vector& dst, const Transform& xform,
                                                 const Vector& source) = 0;                     // +0x3C
    virtual Genresult DACOM_API TransformListXform(Vector* dst, const Transform& xform,
                                                   const Vector* source, int count) = 0;        // +0x40
    virtual Genresult DACOM_API TransformListMatrix(Vector* dst, const Matrix& mat,
                                                    const Vector* source, int count) = 0;       // +0x44
    virtual Genresult DACOM_API TransposeTransformList(Vector* dst, const Matrix& mat,
                                                       const Vector* source, int count) = 0;    // +0x48
    virtual Genresult DACOM_API InverseTransformList(Vector* dst, const Transform& xform,
                                                     const Vector* source, int count) = 0;      // +0x4C
    virtual Genresult DACOM_API MatrixToQuaternion(Quaternion& dst, const Matrix& source) = 0; // +0x50
    virtual Genresult DACOM_API QuaternionToMatrix(Matrix& dst, const Quaternion& quat) = 0;   // +0x54
    virtual Genresult DACOM_API QuatSlerp(Quaternion& dst, const Quaternion& a,
                                          const Quaternion& b, float t) = 0;                    // +0x58
    virtual Genresult DACOM_API GeneralInverse(Transform& dst, float& w,
                                               const Transform& source) = 0;                    // +0x5C
    virtual Genresult DACOM_API InvSqrt(float& dst, float x) = 0;                                // +0x60
    virtual Genresult DACOM_API Sqrt(float& dst, float x) = 0;                                   // +0x64
};

// Port-only call helper, not part of the interface: QuatSlerp (+0x58) with the weight's 32 bits
// put into the argument slot by an integer move, as retail's callers push it (thorn.dll
// 06f248dd). A float argument can be passed through an x87 load and store, which turns a
// signalling NaN into a quiet one. The slot's stack layout is the same for both types.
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
// result is tested; the out slot starts null. Retail inlines a copy into every module (rendcomp
// FUN_06c34e60, engbase FUN_06628190, shading FUN_06ed0b10, flmaterials FUN_067006d0, rp8
// FUN_06d5cd40, Deformable2 FUN_06600de0, alchemy FUN_0623e830, Common FUN_06391cf0, Server
// FUN_06d5ff70, Content FUN_06fa8fa0, freelancer FUN_005b73e0); the callers keep their own caches.
inline CI3DMathEngine* Create3DMathEngine()
{
    MathDesc desc;
    desc.size = sizeof(MathDesc);
    desc.interfaceName = "3DMathEngine";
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
