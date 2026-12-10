// Declarations shared by the Thorn sources: the component creation descriptors, the aggregation
// helper, the math-engine wrappers and the spline and curve factory entry points.
//
// CDacomInnerUnknown (DACOM/DacomInnerUnknown.h) is the non-delegating inner unknown that the
// spline path and the script engine embed. The public contracts are in src/include/Thorn/Thorn.h.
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
static const unsigned long AGG_DESC_SIZE_THORN = 0x14;

// The COM aggregation shared by the spline path object and the script engine object, set up by
// their factories:
//   * every public facet's QueryInterface/AddRef/Release is a pure forward to
//     the controlling unknown;
//   * the controlling unknown is the descriptor's Outer when the caller aggregates,
//     otherwise the object's own embedded inner unknown (reference count 1, owner);
//   * the inner unknown is the NON-delegating implementation: its QueryInterface walks
//     the IID table and AddRefs the facet through the facet's own (delegating) AddRef;
//     its Release is a saturating decrement that, on reaching zero, parks the count at 1
//     and destroys the owner.
// CDacomInnerUnknown<Owner> is that embedded inner unknown, a member rather than a base class,
// after the data; the owner supplies NonDelegatingQueryInterface and DestroyFromInner. The
// owners' facets are real bases.

// Raw CI3DMathEngine* from x86math CreateInstance — do not QI (docs/re/thorn.md).
// Its ABI is x86math.dll's published one.

void ThornFdump(const char* message);
bool ThornNameEqual(const char* left, const char* right);

IDAComponent* ThornCreateParamCurve(const char* factoryName, bool deadSecondLinear);
// Constructs the script engine object and runs the aggregation step (ScriptEngine.cpp); null
// when allocation fails.
// *outInnerUnknown receives the embedded inner unknown, as for ThornCreateSplinePath.
IDAComponent* ThornCreateScriptEngine(IDAComponent* outer, IDAComponent** outInnerUnknown);
// Constructs a spline path object and runs the aggregation step: the new object's
// controlling unknown becomes outer (or its own inner unknown when outer is
// null); *outInnerUnknown receives the embedded non-delegating inner unknown.
IDAComponent* ThornCreateSplinePath(const char* factoryName, bool orientation, IDAComponent* outer,
                                    IDAComponent** outInnerUnknown);

// The quaternion core of the spline paths (SplinePath.cpp): the lazily cached math engine of
// quaternion interpolation and its slerp. The look-at and orientation
// evaluators built on it are in SplineQuaternion.cpp.
CI3DMathEngine* AcquireSplineCoreMathEngine();
void CoreQuatSlerpWithMath(CI3DMathEngine* math, Quaternion& dst,
    const Quaternion& a, const Quaternion& b, const float* t);
void CoreQuatSlerp(Quaternion& dst, const Quaternion& a, const Quaternion& b, const float* t);
void BuildLookAtFromTangent(const Vector& tangent, float* outXform);
// Catmull-Rom quaternion on Q0..Q3 at U. No inner math result is tested and
// the function always succeeds.
bool EvalCrOrientation(const Quaternion& q0, const Quaternion& q1, const Quaternion& q2,
                       const Quaternion& q3, float u, Quaternion& out);

// The Lua 3.2 state, opened when the DLL loads and closed when it unloads. See
// ThornLuaLoadParser.cpp.
class ThornScene;

bool ThornLuaOpen();
void ThornLuaClose();
IThornLoadParser* ThornCreateLuaLoadParser(ThornScene* scene);

// The Catmull-Rom spline interface of the spline paths.
struct ICRSpline : IDAComponent
{
    // The index operations validate the index against the inner spline and forward to it.
    virtual Genresult DACOM_API SetPoint(unsigned int index, float* point) = 0;
    virtual Genresult DACOM_API LoadPoints(const float* pts, unsigned long count) = 0;
    virtual unsigned long DACOM_API GetPointCount() = 0;
    virtual Genresult DACOM_API GetPoint(unsigned int index, float* outPoint) = 0;
    virtual Genresult DACOM_API GetPointTime(unsigned int index, float* outValue) = 0;
    virtual Genresult DACOM_API SetClosed(unsigned char closed) = 0;
    virtual Genresult DACOM_API IsClosed() = 0;
    // Orientation-spline extension, implemented by the orientation variant; the position
    // variant returns -7. SetOrientation and SetOrientations write one or all orientation
    // records of four floats.
    virtual Genresult DACOM_API SetOrientation(unsigned int index, float* orientation) = 0;
    virtual Genresult DACOM_API SetOrientations(unsigned int count, float* orientations) = 0;
    virtual Genresult DACOM_API GetOrientation(unsigned int index, float* outOrientation) = 0;
    // Set the point and orientation from a matrix record; the position variant stubs them.
    virtual Genresult DACOM_API SetTransform(unsigned int index, const float* matrixRecords) = 0;
    virtual Genresult DACOM_API SetTransforms(unsigned int count, const Transform* transformRecords) = 0;
    // The position variant is a constant -7 stub; the orientation variant is the inverse of
    // SetTransform -- it writes the indexed point's [3x3 rotation | position] 12-float record
    // into outTransform and always returns -1.
    virtual Genresult DACOM_API GetTransform(unsigned int index, float* outTransform) = 0;
};

// Diagnostic name of an event type (separate from the THN save names).
const char* ThornEventTypeDebugName(unsigned int type);
