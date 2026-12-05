// Declarations shared by the Thorn sources: the component creation descriptors, the aggregation
// helper, the math-engine wrappers and the spline and curve factory entry points.
//
// CDacomInnerUnknown (DACOM/DacomInnerUnknown.h) is the non-delegating inner unknown that the
// spline path and the script engine embed. The public contracts are in src/include/Thorn/Thorn.h.
// DACOM_API methods are stdcall unless noted (IScriptEngine slot 20 is thiscall).
// docs/re/thorn.md has the architecture.
//
// Retail: Thorn.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "DACOM/DacomInnerUnknown.h"
#include "Thorn/Thorn.h"
#include "X86Math/X86Math.h"

static const char* const g_NameScriptEngine = "IScriptEngine";

static const unsigned long THORN_REGISTER_PRIORITY = 0x40000000;
static const unsigned long FACTORY_IID_COMPARE_BYTES = 0x17; // "1.11_IComponentFactory" + NUL
static const unsigned long AGG_DESC_SIZE_THORN = 0x14;

// Retail COM aggregation shape shared by the CV_CRSplinePath object
// (controlling unknown at +0x70, embedded inner unknown at +0x74) and the
// IScriptEngine object (+0x108 / +0x10c), built by the factories
// LAB_06f37400 / LAB_06f3f4c0:
//   * every public facet's QueryInterface/AddRef/Release is a pure forward to
//     the controlling unknown (FUN_06f378d0/e0/f0, FUN_06f3f7a0/c0/e0);
//   * the controlling unknown is Desc->Outer when the caller aggregates,
//     otherwise the object's own embedded {vtbl, RefCount=1, Owner} triple;
//   * that triple's vtable (PTR_LAB_06f5abc8 / PTR_LAB_06f5b004) is the
//     NON-delegating implementation: QI (LAB_06f377c0 / LAB_06f3f690) walks
//     the IID table and AddRefs the facet through the facet's own
//     (delegating) AddRef; AddRef is LAB_06f37880 / LAB_06f3f750; Release
//     (LAB_06f37890 / LAB_06f3f760) is a saturating decrement that, on
//     reaching zero, parks RefCount at 1 and destroys the owner.
// CDacomInnerUnknown<Owner> is that embedded triple, a member rather than a base class (retail
// keeps it at +0x10c / +0x74, after the data); the owner supplies NonDelegatingQueryInterface and
// DestroyFromInner. The owners' facets (+4/+8) are real bases.

// Raw CI3DMathEngine* from x86math CreateInstance — do not QI (docs/re/thorn.md).
// Its ABI is x86math.dll's published one.

void ThornFdump(const char* message);
bool ThornNameEqual(const char* left, const char* right);

IDAComponent* ThornCreateParamCurve(const char* factoryName, bool deadSecondLinear);
// LAB_06f3f4c0 object construction (the constructor is FUN_06f37b50) + aggregation step
// (ScriptEngine.cpp); null when allocation fails.
// *outInnerUnknown receives the embedded inner unknown, as for ThornCreateSplinePath.
IDAComponent* ThornCreateScriptEngine(IDAComponent* outer, IDAComponent** outInnerUnknown);
// LAB_06f37400 object construction + aggregation step: the new object's
// controlling unknown becomes outer (or its own inner unknown when outer is
// null); *outInnerUnknown receives the embedded non-delegating inner unknown.
IDAComponent* ThornCreateSplinePath(const char* factoryName, bool orientation, IDAComponent* outer,
                                    IDAComponent** outInnerUnknown);

// The quaternion core of the spline paths (SplinePath.cpp): the lazily cached math engine of
// quaternion interpolation (DAT_06f61dd0) and its slerp. The look-at and orientation
// evaluators built on it are in SplineQuaternion.cpp.
CI3DMathEngine* AcquireSplineCoreMathEngine();
void CoreQuatSlerpWithMath(CI3DMathEngine* math, Quaternion& dst,
    const Quaternion& a, const Quaternion& b, const float* t);
void CoreQuatSlerp(Quaternion& dst, const Quaternion& a, const Quaternion& b, const float* t);
void BuildLookAtFromTangent(const Vector& tangent, float* outXform);
// FUN_06f21770: Catmull-Rom quaternion on Q0..Q3 at U. No inner math result is tested and
// the function always succeeds.
bool EvalCrOrientation(const Quaternion& q0, const Quaternion& q1, const Quaternion& q2,
                       const Quaternion& q3, float u, Quaternion& out);

// Lua 3.2 (DllMain FUN_06f24c80 / slot 4 FUN_06f250e0). See ThornLuaLoadParser.cpp.
class ThornScene;

bool ThornLuaOpen();
void ThornLuaClose();
IThornLoadParser* ThornCreateLuaLoadParser(ThornScene* scene);

// 16-slot ICRSpline (PTR_LAB_06f5ab88). Slot 4 = load points FUN_06f346a0.
struct ICRSpline : IDAComponent
{
    // Retail outer wrappers validate an index against the inner spline and
    // forward these two-argument operations (this, index, output).
    virtual Genresult DACOM_API SetPoint(unsigned int index, float* point) = 0;
    virtual Genresult DACOM_API LoadPoints(const float* pts, unsigned long count) = 0;
    virtual unsigned long DACOM_API GetPointCount() = 0;
    virtual Genresult DACOM_API GetPoint(unsigned int index, float* outPoint) = 0;
    virtual Genresult DACOM_API GetPointTime(unsigned int index, float* outValue) = 0;
    virtual Genresult DACOM_API SetClosed(unsigned char closed) = 0;
    virtual Genresult DACOM_API IsClosed() = 0;
    // Orientation-spline extension slots (present on the orientation vtable).
    // Slots 10/11 are per-index / bulk orientation SETTERS: FUN_06f22a20's [this+0x5d]
    // orientation gate, -8 return and 16-byte record stride only fit a Quats_ writer.
    virtual Genresult DACOM_API SetOrientation(unsigned int index, float* orientation) = 0;
    virtual Genresult DACOM_API SetOrientations(unsigned int count, float* orientations) = 0;
    virtual Genresult DACOM_API GetOrientation(unsigned int index, float* outOrientation) = 0;
    // Slots 13/14: the orientation variant's LAB_06f35270 / LAB_06f352f0; the position-only
    // variant stubs them.
    virtual Genresult DACOM_API SetTransform(unsigned int index, const float* matrixRecords) = 0;
    virtual Genresult DACOM_API SetTransforms(unsigned int count, const Transform* transformRecords) = 0;
    // Slot 15: position-only LAB_06f34820 is a constant -7 stub; the orientation variant
    // LAB_06f35410 (vtable head + 0x3c) is the inverse of slot 13 -- it writes the indexed
    // point's [3x3 rotation | position] 12-float record into OutTransform and always
    // returns -1.
    virtual Genresult DACOM_API GetTransform(unsigned int index, float* outTransform) = 0;
};

// FUN_06f27bf0: diagnostic event aliases (separate from THN save names).
const char* ThornEventTypeDebugName(unsigned int type);
