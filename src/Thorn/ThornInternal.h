// Declarations shared by the Thorn sources: the component creation descriptors, the aggregation
// helper, the math-engine wrappers and the spline and curve factory entry points.
//
// CThornInnerUnknown is the non-delegating inner unknown that the spline path and the script
// engine embed. The public contracts are in src/include/Thorn/Thorn.h. DACOM_API methods are
// stdcall unless noted (IScriptEngine slot 20 is thiscall). docs/re/thorn.md has the architecture.
//
// Retail: Thorn.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "Thorn/Thorn.h"
#include "X86Math/X86Math.h"

static const char* const g_NameScriptEngine = "IScriptEngine";
static const char* const g_Name3DMathEngine = "3DMathEngine";

static const unsigned long THORN_REGISTER_PRIORITY = 0x40000000;
static const unsigned long FACTORY_IID_COMPARE_BYTES = 0x17; // "1.11_IComponentFactory" + NUL
static const unsigned long AGG_DESC_SIZE_THORN = 0x14;
static const unsigned long AGG_DESC_SIZE_MATH = 0xC;

// Retail FUN_06f57de0 stack desc: size, name and the outer unknown (+8, Faggdesc14's
// outerUnknown), which Thorn leaves null.
struct AggDescC
{
    unsigned long size;
    const char* nameAt4;
    void* outer;
};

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
// CThornInnerUnknown is that embedded triple, a member rather than a base
// class (retail keeps it at +0x10c / +0x74, after the data); the owner
// supplies the two callbacks. The owners' facets (+4/+8) are real bases.
typedef Genresult (*ThornInnerQueryFn)(void* owner, const char* iid, void** out);
typedef void (*ThornInnerDestroyFn)(void* owner);

class CThornInnerUnknown final : public IDAComponent
{
public:
    CThornInnerUnknown(void* owner, ThornInnerQueryFn query, ThornInnerDestroyFn destroy)
        : m_RefCount(1), m_Owner(owner), m_Query(query), m_Destroy(destroy)
    {
    }

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override
    {
        return m_Query(m_Owner, iid, out);
    }

    unsigned long DACOM_API AddRef() override { return ++m_RefCount; }

    unsigned long DACOM_API Release() override
    {
        if (m_RefCount != 0)
            --m_RefCount;
        if (m_RefCount != 0)
            return m_RefCount;
        // Retail parks the count at 1 before destroying the owner so a
        // re-entrant Release during teardown cannot destroy it twice.
        m_RefCount = 1;
        void* owner = m_Owner;
        ThornInnerDestroyFn destroy = m_Destroy;
        if (owner != nullptr && destroy != nullptr)
            destroy(owner);
        return 0;
    }

    unsigned long RefCount() const { return m_RefCount; }

private:
    unsigned long m_RefCount;
    void* m_Owner;
    ThornInnerQueryFn m_Query;
    ThornInnerDestroyFn m_Destroy;
};

// Raw CI3DMathEngine* from x86math CreateInstance — do not QI (docs/re/thorn.md).
// Its ABI is x86math.dll's published one.

void ThornFdump(const char* message);
bool ThornNameEqual(const char* left, const char* right);
CI3DMathEngine* ThornAcquire3DMathEngine();

IDAComponent* ThornCreateParamCurve(const char* factoryName, bool deadSecondLinear);
// LAB_06f37400 object construction + aggregation step: the new object's
// controlling unknown becomes Outer (or its own inner unknown when Outer is
// null); *OutInnerUnknown receives the embedded non-delegating inner unknown.
IDAComponent* ThornCreateSplinePath(const char* factoryName, bool orientation, IDAComponent* outer,
                                    IDAComponent** outInnerUnknown);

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
    virtual Genresult DACOM_API SetTransforms(unsigned int count, const float* transformRecords) = 0;
    // Slot 15: position-only LAB_06f34820 is a constant -7 stub; the orientation variant
    // LAB_06f35410 (vtable head + 0x3c) is the inverse of slot 13 -- it writes the indexed
    // point's [3x3 rotation | position] 12-float record into OutTransform and always
    // returns -1.
    virtual Genresult DACOM_API GetTransform(unsigned int index, float* outTransform) = 0;
};

// FUN_06f27bf0: diagnostic event aliases (separate from THN save names).
const char* ThornEventTypeDebugName(unsigned int type);
