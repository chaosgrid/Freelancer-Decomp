// The spline path objects of Thorn: CV_CRSplinePath (position) and CV_CROrientationSplinePath
// (position plus orientation), sampled Catmull-Rom splines with the ICRSpline, IMotionPath and
// IPersistString facets.
//
// One class, CSplinePath, serves both component names; m_Orientation selects the variant (the
// original has one class per name). ThornCreateSplinePath is the entry point the factories in
// Thorn.cpp call; the arithmetic is in SplineMath.h, the quaternion and look-at helpers in
// SplineQuaternion.cpp. See docs/re/thorn.md. The comment below describes the evaluators.
//
// Retail: Thorn.dll, Src\THORN\SplinePath.cpp, CV_CRSplinePath and CV_CROrientationSplinePath.

#include "ThornInternal.h"
#include "Port/BitCast.h"
#include "SplineMath.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <new>
#include <optional>
#include <vector>

// Position: two Catmull-Rom samples, then a lerp.
// Tangent: two Catmull-Rom tangent samples, then a lerp.
// Orientation: two Catmull-Rom quaternion samples, then the math engine's QuatSlerp.
// Look-at: X is the negated tangent, Y comes from the existing Y column of the output; there is
// no identity fill.
// IMotionPath::GetOrientationAt: the position variant turns the tangent into a quaternion, the
// orientation variant evaluates the orientation spline. CSplinePath's IMotionPath overrides
// branch on m_Orientation.

// Helpers local to this file.
namespace
{
    const int CR_SAMPLES = 16;
    const float CR_STEP = 0.0625f;
    const int SAMPLES_PER_SEGMENT = CR_SAMPLES + 1;

    // The lazily cached math engine the wrappers share; it is never released. Quaternion
    // interpolation uses its own cache below.
    CI3DMathEngine* g_SplineMathEngine = nullptr;

    CI3DMathEngine* AcquireSplineMathEngine()
    {
        return MathEngineCached(g_SplineMathEngine);
    }

    // A separate cache for quaternion interpolation.
    CI3DMathEngine* g_SplineCoreMathEngine = nullptr;

} // namespace

CI3DMathEngine* AcquireSplineCoreMathEngine()
{
    return MathEngineCached(g_SplineCoreMathEngine);
}

void CoreQuatSlerpWithMath(CI3DMathEngine* math, Quaternion& dst,
    const Quaternion& a, const Quaternion& b, const float* t)
{
    Quaternion inputA;
    Quaternion inputB;
    Quaternion result;
    inputA = a;
    inputB = b;
    // QuatSlerp with the weight passed as a raw 32-bit word, as the original does.
    I3DMathEngineQuatSlerpRaw(math, result, inputA, inputB, t);
    dst = result;
}

void CoreQuatSlerp(Quaternion& dst, const Quaternion& a, const Quaternion& b, const float* t)
{
    CI3DMathEngine* math = AcquireSplineCoreMathEngine();
    CoreQuatSlerpWithMath(math, dst, a, b, t);
}

// Types and helpers local to this file.
namespace
{
    // The tangent-to-matrix step of GetOrientationAt, in x87 code. Plain C++ rounds differently
    // at 24-bit precision with round-down: for a subnormal tangent the matrix X comes out one ulp
    // below 1.0 in Release, and Debug raises extra denormal-operand flags through reloads.
    void BuildTangentMatrix(const Vector& tangent, Matrix* mat9)
    {
        float scratch[27];
        std::memcpy(scratch + 3, &tangent, sizeof(tangent));
        const float one = 1.0f;
        const float zero = 0.0f;
        __asm
        {
            lea edx, scratch
            fld dword ptr [edx + 14h]
            fmul dword ptr [edx + 14h]
            fld dword ptr [edx + 10h]
            fmul dword ptr [edx + 10h]
            faddp st(1), st(0)
            fld dword ptr [edx + 0ch]
            fmul dword ptr [edx + 0ch]
            faddp st(1), st(0)
            fsqrt
            fdivr one
            fld dword ptr [edx + 0ch]
            fmul st(0), st(1)
            fstp dword ptr [edx + 0ch]
            fld dword ptr [edx + 10h]
            fmul st(0), st(1)
            fstp dword ptr [edx + 10h]
            fld dword ptr [edx + 14h]
            fmul st(0), st(1)
            fstp dword ptr [edx + 14h]
            fstp st(0)
            fld dword ptr [edx + 0ch]
            fchs
            fstp dword ptr [edx + 0ch]
            fld dword ptr [edx + 10h]
            fchs
            fstp dword ptr [edx + 10h]
            fld dword ptr [edx + 14h]
            fchs
            fstp dword ptr [edx + 14h]
            fld dword ptr [edx + 10h]
            fmul zero
            fld dword ptr [edx + 14h]
            fsub st(0), st(1)
            fstp dword ptr [edx + 18h]
            fld dword ptr [edx + 0ch]
            fmul zero
            fld dword ptr [edx + 14h]
            fmul zero
            fsubp st(1), st(0)
            fstp dword ptr [edx + 1ch]
            fsub dword ptr [edx + 0ch]
            fst dword ptr [edx + 20h]
            fmul dword ptr [edx + 20h]
            fld dword ptr [edx + 1ch]
            fmul dword ptr [edx + 1ch]
            faddp st(1), st(0)
            fld dword ptr [edx + 18h]
            fmul dword ptr [edx + 18h]
            faddp st(1), st(0)
            fsqrt
            fdivr one
            fstp dword ptr [edx + 68h]
            fld dword ptr [edx + 18h]
            fmul dword ptr [edx + 68h]
            fld dword ptr [edx + 1ch]
            fmul dword ptr [edx + 68h]
            fld dword ptr [edx + 20h]
            fmul dword ptr [edx + 68h]
            fstp dword ptr [edx + 20h]
            fld dword ptr [edx + 10h]
            fmul dword ptr [edx + 20h]
            fld dword ptr [edx + 14h]
            fmul st(0), st(2)
            fsubp st(1), st(0)
            fld dword ptr [edx + 14h]
            fmul st(0), st(3)
            fld dword ptr [edx + 0ch]
            fmul dword ptr [edx + 20h]
            fsubp st(1), st(0)
            fstp dword ptr [edx + 28h]
            fld dword ptr [edx + 0ch]
            fmul st(0), st(2)
            fld dword ptr [edx + 10h]
            fmul st(0), st(4)
            fsubp st(1), st(0)
            fst dword ptr [edx + 2ch]
            fmul dword ptr [edx + 2ch]
            fld dword ptr [edx + 28h]
            fmul dword ptr [edx + 28h]
            faddp st(1), st(0)
            fld st(1)
            fmul st(0), st(2)
            faddp st(1), st(0)
            fsqrt
            fdivr one
            fstp dword ptr [edx + 68h]
            fmul dword ptr [edx + 68h]
            fld dword ptr [edx + 28h]
            fmul dword ptr [edx + 68h]
            fld dword ptr [edx + 2ch]
            fmul dword ptr [edx + 68h]
            fstp dword ptr [edx + 5ch]
            fxch st(1)
            fstp dword ptr [edx + 44h]
            fstp dword ptr [edx + 50h]
            fxch st(1)
            fstp dword ptr [edx + 40h]
            fstp dword ptr [edx + 4ch]
        }
        // Raw copies, as in the original: the values may be subnormal (see above).
        BitCopy(scratch[18], scratch[3]);
        BitCopy(scratch[21], scratch[4]);
        BitCopy(scratch[24], scratch[5]);
        BitCopy(scratch[22], scratch[8]);
        for (int row = 0; row < 3; ++row)
        {
            for (int column = 0; column < 3; ++column)
                BitCopy(mat9->e[row][column], scratch[16 + row * 3 + column]);
        }
    }

    void CatmullRomVec3(const Vector& p0, const Vector& p1, const Vector& p2, const Vector& p3, float u,
                        Vector& out)
    {
        ThornSplineMath::CatmullRom3D(&p0.x, &p1.x, &p2.x, &p3.x, u, &out.x);
    }

    void CatmullRomTangent(const Vector& p0, const Vector& p1, const Vector& p2, const Vector& p3,
                           float u, Vector& out)
    {
        ThornSplineMath::CatmullRomTangent3D(&p0.x, &p1.x, &p2.x, &p3.x, u, &out.x);
    }

    static const char g_PersistOpen[] = "OPEN";
    static const char g_PersistClosed[] = "CLOSED";
    static const char g_PersistFlagFmt[] = "%s, ";
    static const char g_PersistVec3Fmt[] = "{%f,%f,%f}, ";
    static const char g_PersistQuatFmt[] = "{%f,%f,%f,%f}, ";
    static const char g_PersistDigits[] = "0123456789.";
    static const char g_PersistNumberChars[] = "-0123456789.";
    static const unsigned long PERSIST_PREFIX_BYTES = 10;
    static const unsigned long PERSIST_VEC3_BYTES = 36;       // Per point, position variant.
    static const unsigned long PERSIST_ORIENT_VEC3_BYTES = 40; // Per point, orientation variant.
    static const unsigned long PERSIST_QUAT_BYTES = 51;       // Per quaternion.

    // Parses the next needed floats of a brace group: 3 for a point, 4 for a quaternion.
    bool ParsePersistFloats(const char** cursor, float* out, int needed)
    {
        float local[4];
        int index = 0;
        do
        {
            const char* number = strpbrk(*cursor, g_PersistNumberChars);
            if (number == nullptr)
            {
                if (index == 0)
                    *cursor = nullptr;
                return false;
            }
            strspn(number, g_PersistDigits);
            const unsigned int span =
                (unsigned int)strspn(number, g_PersistNumberChars);
            if (span == 0)
                return false;
            local[index] = (float)atof(number);
            const char* after = number + span;
            *cursor = after;
            if (*after == '}' && index != needed - 1)
            {
                *cursor = nullptr;
                return false;
            }
            after += 1;
            index += 1;
            *cursor = after;
        } while (index < needed);

        if (index != needed)
            return false;
        if (needed == 3)
        {
            // The third float is loaded before the first output word, but
            // its explicit float store follows that first publication.
            volatile float x = local[0];
            volatile float y = local[1];
            const double z = (double)local[2];
            std::memcpy(out, const_cast<const float*>(&x), sizeof(float));
            volatile float storedZ = (float)z;
            std::memcpy(out + 1, const_cast<const float*>(&y), sizeof(float));
            std::memcpy(out + 2, const_cast<const float*>(&storedZ), sizeof(float));
            return true;
        }
        volatile float w = local[0];
        volatile float x = local[1];
        const double y = (double)local[2];
        std::memcpy(out, const_cast<const float*>(&w), sizeof(float));
        volatile float storedY = (float)y;
        const double z = (double)local[3];
        std::memcpy(out + 1, const_cast<const float*>(&x), sizeof(float));
        volatile float storedZ = (float)z;
        std::memcpy(out + 2, const_cast<const float*>(&storedY), sizeof(float));
        std::memcpy(out + 3, const_cast<const float*>(&storedZ), sizeof(float));
        return true;
    }

    // The ordered index-to-point map LoadPersist fills; std::map keeps the original tree's
    // ordering. The containers free themselves, so the original's manual teardowns of the point
    // and quaternion trees have no counterpart.
    struct PersistPointTree
    {
        std::map<unsigned int, Vector> Entries;

        PersistPointTree() = default;
        // Takes the key, the point and the out pointer to the stored point, and returns whether
        // a new entry was inserted.
        bool Insert(unsigned int key, const Vector& point, Vector*& outPoint);
        // Hands out the first point (null when empty) and returns whether there is one.
        bool Begin(Vector*& outPoint);
    };

    // Inserts with unique keys. outPoint receives the existing value for a duplicate key,
    // otherwise the newly inserted value; insertion is ordered by the key.
    // Retail: 0x06f35e40
    bool PersistPointTree::Insert(unsigned int key, const Vector& point, Vector*& outPoint)
    {
        std::map<unsigned int, Vector>::iterator found = Entries.lower_bound(key);
        if (found != Entries.end() && found->first == key)
        {
            outPoint = &found->second;
            return false;
        }
        std::pair<std::map<unsigned int, Vector>::iterator, bool> result =
            Entries.insert(std::make_pair(key, point));
        if (!result.second)
        {
            outPoint = &result.first->second;
            return false;
        }
        outPoint = &result.first->second;
        return true;
    }

    // Returns the first in-order node.
    // Retail: 0x06f35cc0
    bool PersistPointTree::Begin(Vector*& outPoint)
    {
        std::map<unsigned int, Vector>::iterator found = Entries.begin();
        if (found == Entries.end())
        {
            outPoint = nullptr;
            return false;
        }
        outPoint = &found->second;
        return true;
    }

    // The chord differences and their norm stay in x87 registers at extended precision; plain
    // C++ spills them to double and rounds differently between Debug and Release. The sample is
    // stored directly, because reloading a returned subnormal float raises the denormal flag.
    void AccumulateSegmentSample(Vector& prev, const Vector& cur,
                                       const float& globalOffset, float& segmentLength,
                                       float& sampleTime)
    {
        __asm
        {
            mov edx, cur
            mov ecx, prev
            fld dword ptr [edx]Vector.x
            fsub dword ptr [ecx]Vector.x
            mov eax, dword ptr [edx]Vector.x
            fld dword ptr [edx]Vector.y
            mov ebx, dword ptr [edx]Vector.z
            fsub dword ptr [ecx]Vector.y
            mov edi, dword ptr [edx]Vector.y
            fld dword ptr [edx]Vector.z
            mov dword ptr [ecx]Vector.x, eax
            fsub dword ptr [ecx]Vector.z
            fld st(0)
            mov dword ptr [ecx]Vector.z, ebx
            fmul st(0), st(1)
            fld st(2)
            fmul st(0), st(3)
            mov dword ptr [ecx]Vector.y, edi
            faddp st(1), st(0)
            fld st(3)
            fmul st(0), st(4)
            faddp st(1), st(0)
            fsqrt
            fstp st(3)
            fstp st(0)
            fstp st(0)
            mov eax, segmentLength
            fadd dword ptr [eax]
            fst dword ptr [eax]
            mov eax, globalOffset
            fadd dword ptr [eax]
            mov edx, sampleTime
            fstp dword ptr [edx]
        }
    }

    // Observe pending exceptions after Total is stored and before Time is published.
    __declspec(noinline) float ReadPublishedTotal(const float& total)
    {
        return total;
    }

    // The reciprocal of the total is not rounded before the 17 products.
    void NormalizeSegmentSamples(float* table, float total)
    {
        const float one = 1.0f;
        for (int index = 0; index < SAMPLES_PER_SEGMENT; ++index)
            table[index] = one / total * table[index];
    }

    struct SplineCoreStorage
    {
        // Construction/unwind order: Points, Quats, Times, sample rows.
        std::vector<Vector> Points;
        std::vector<Quaternion> Quats;
        std::vector<float> Times;
        std::vector<std::vector<float>> SampleRows;
    };

    // A spline path, position or orientation variant (m_Orientation), with three real bases:
    // ICRSpline, IMotionPath and IPersistString.
    class CSplinePath final : public ICRSpline, public IMotionPath, public IPersistString
    {
    public:
        CSplinePath(bool orientation)
            : m_Outer(nullptr),
              m_Inner(this),
              m_Points(nullptr), m_Times(nullptr),
              m_Quats(nullptr), m_LiveCount(0), m_PointCount(0), m_FirstLive(1), m_LastLive(0),
              m_SampleTableRows(0), m_TotalLength(0.0f), m_Orientation(orientation),
              m_OrientationReady(false), m_Closed(false), m_InnerAllocated(false)
        {
            // The controlling unknown is the inner unknown until Aggregate() installs the
            // caller's outer.
            m_Outer = &m_Inner;
        }

        // FreePath() frees the spline core: the per-segment sample rows, then the times,
        // quaternions and points. The core is part of this object.
        ~CSplinePath() { FreePath(); }

        // Aggregation step: the controlling unknown is the caller's outer when aggregated, else
        // the embedded inner unknown. Returns the inner unknown, which the factory writes to the
        // descriptor's InnerOut.
        IDAComponent* Aggregate(IDAComponent* outer)
        {
            m_Outer = (outer != nullptr) ? outer : static_cast<IDAComponent*>(&m_Inner);
            return &m_Inner;
        }

        // QueryInterface, AddRef and Release of all facets forward to the controlling unknown.
        Genresult DACOM_API QueryInterface(const char* iid, void** out) override
        {
            return m_Outer->QueryInterface(iid, out);
        }

        unsigned long DACOM_API AddRef() override { return m_Outer->AddRef(); }

        unsigned long DACOM_API Release() override { return m_Outer->Release(); }

        // The inner unknown's NON-delegating QueryInterface over the IID table. Case-sensitive
        // (strcmp, not ThornNameEqual). A hit AddRefs through
        // the facet's own delegating AddRef, so an aggregating outer sees it.
        Genresult NonDelegatingQueryInterface(const char* iid, void** out)
        {
            void* selectedInterface;
            if (std::strcmp(iid, Iids::g_CRSpline) == 0)
                selectedInterface = static_cast<ICRSpline*>(this);
            else if (std::strcmp(iid, Iids::g_MotionPath) == 0)
                selectedInterface = static_cast<IMotionPath*>(this);
            else if (std::strcmp(iid, Iids::g_PersistString) == 0)
                selectedInterface = static_cast<IPersistString*>(this);
            else
            {
                *out = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }

            // The selected facet is retained across the delegating AddRef.
            AddRef();
            *out = selectedInterface;
            return GR_OK;
        }

        // Called by the inner unknown's Release when the count reaches zero.
        void DestroyFromInner() { delete this; }

        // Rejects a missing inner spline or an index at or beyond m_LastLive, then forwards to
        // SetPointInternal.
        // Retail: 0x06f34950
        Genresult DACOM_API SetPoint(unsigned int index, float* outPoint) override
        {
            if (!m_InnerAllocated || index >= (unsigned int)m_LastLive)
                return (Genresult)(-1);
            return SetPointInternal((int)index, outPoint);
        }

        Genresult DACOM_API LoadPoints(const float* pts, unsigned long count) override
        {
            return LoadPointsInternal(pts, (int)count);
        }

        // Update one live point, repair the endpoint ghosts, and
        // rebuild the arc-length samples. The public wrapper validates the
        // live-point index before reaching this mutator.
        // Retail: 0x06f22880
        Genresult SetPointInternal(int index, const float* point)
        {
            // m_PointCount is the complete allocated point count (N+3).
            // SetPoint already restricts index < m_LastLive, so index+1 is valid.
            if ((unsigned int)index >= (unsigned int)m_PointCount)
                return (Genresult)(-2);
            int storageIndex = (int)((unsigned int)index + 1);
            // As in the original, the closing duplicate itself is redirected to m_FirstLive;
            // the final real point at m_LastLive-1 remains a separate record.
            if (m_Closed && storageIndex == m_LastLive)
                storageIndex = m_FirstLive;

            m_Points[storageIndex] = {*point, point[1], point[2]};

            if (!m_Closed)
            {
                m_Points[0] = m_Points[1];
                m_Points[m_LastLive + 1] = m_Points[m_LastLive];
            }
            else
            {
                m_Points[m_LastLive] = m_Points[m_FirstLive];
                m_Points[m_LastLive + 1] = m_Points[m_FirstLive + 1];
                m_Points[0] = m_Points[m_LastLive - 1];
            }

            RebuildSampleTables();
            return GR_OK;
        }

        // Returns m_LastLive, which ApplyPersistGhosts sets to N+1 for a closed path and N for
        // an open path.
        // Retail: 0x06f34930
        unsigned long DACOM_API GetPointCount() override
        {
            if (!m_InnerAllocated)
                return 0;
            return (unsigned long)m_LastLive;
        }

        // Wrapper-level failure is -1; the inner accessors use -2 only after a valid wrapper
        // dispatch.
        // Retail: 0x06f34990
        Genresult DACOM_API GetPoint(unsigned int index, float* outPoint) override
        {
            if (!m_InnerAllocated || index > (unsigned int)m_LastLive)
                return (Genresult)(-1);
            return GetKeyPoint(index, outPoint);
        }

        // Retail: 0x06f349d0
        Genresult DACOM_API GetPointTime(unsigned int index, float* outValue) override
        {
            if (!m_InnerAllocated || index > (unsigned int)m_LastLive)
                return (Genresult)(-1);
            return GetKeyTime(index, outValue);
        }
        // Forward the requested open/closed byte to the inner
        // path, repair its ghost points and rebuild normalized arc lengths.
        // Retail: 0x06f347a0
        Genresult DACOM_API SetClosed(unsigned char closed) override
        {
            m_Closed = closed;
            ApplyPersistGhosts();
            RebuildSampleTables();
            return GR_OK;
        }
        // Returns the closed-state byte, not a Genresult success code.
        // Retail: 0x06f347c0
        Genresult DACOM_API IsClosed() override
        {
            return (Genresult)m_Closed;
        }
        // A missing inner spline or an index at or beyond m_LastLive gives -1; otherwise the
        // result of the orientation setter is returned. The position variant returns -7 without
        // reading its inputs.
        // Retail: 0x06f351e0
        Genresult DACOM_API SetOrientation(unsigned int index, float* orientation) override
        {
            if (!m_Orientation)
                return (Genresult)(-7);
            if (!m_InnerAllocated || index >= (unsigned int)m_LastLive)
                return (Genresult)(-1);
            return SetOrientationInternal(index, orientation);
        }
        // Requires an inner spline and count equal to m_LastLive. Each four-word source record
        // is forwarded; the setter results are ignored. The position variant returns -7 without
        // reading its inputs.
        // Retail: 0x06f35220
        Genresult DACOM_API SetOrientations(unsigned int count, float* records) override
        {
            if (!m_Orientation)
                return (Genresult)(-7);
            if (!m_InnerAllocated || count != (unsigned int)m_LastLive)
                return (Genresult)(-1);
            for (unsigned int index = 0; index < count; ++index)
                SetOrientationInternal(index, records + index * 4);
            return GR_OK;
        }
        // A missing inner spline or an index beyond m_LastLive fails; otherwise the raw getter's
        // result is returned. The position variant returns -7.
        // Retail: 0x06f353d0
        Genresult DACOM_API GetOrientation(unsigned int index, float* outOrientation) override
        {
            if (!m_Orientation)
                return (Genresult)(-7);
            if (!m_InnerAllocated || index > (unsigned int)m_LastLive)
                return (Genresult)(-1);
            return GetKeyOrientation(index, outOrientation);
        }
        // The position variant returns -7. The orientation variant converts the 3x3 matrix in
        // matrixRecords[0..8] to a quaternion (MatrixToQuaternion of the shared spline math
        // engine), takes the position from the next three floats, sets the point through
        // SetPoint (failure -> -1) and then the orientation through SetOrientation, returning
        // that result.
        // Retail: 0x06f35270
        Genresult DACOM_API SetTransform(unsigned int index, const float* matrixRecords) override
        {
            if (!m_Orientation)
                return (Genresult)(-7);
            CI3DMathEngine* math = AcquireSplineMathEngine();
            Matrix matrixInput;
            Quaternion quaternionResult;
            std::memcpy(&matrixInput, matrixRecords, sizeof(matrixInput));
            math->MatrixToQuaternion(quaternionResult, matrixInput);
            Quaternion quat;
            quat = quaternionResult;

            const float* nextRecord = matrixRecords + 9;
            float position[3];
            std::memcpy(position, nextRecord, sizeof(position));
            Genresult positionResult = SetPoint(index, position);
            if (positionResult != GR_OK)
                return (Genresult)(-1);

            return SetOrientation(index, &quat.w);
        }
        // The raw position copy precedes math acquisition; the results of both bulk setters are
        // ignored. The position variant returns -7.
        // Retail: 0x06f352f0
        Genresult DACOM_API SetTransforms(unsigned int count, const Transform* transformRecords) override
        {
            if (!m_Orientation)
                return (Genresult)(-7);
            if (!m_InnerAllocated)
                return (Genresult)(-1);

            float* positionBuffer = new float[count * 3];
            float* quatBuffer = new float[count * 4];
            for (unsigned int index = 0; index < count; ++index)
            {
                const Transform& record = transformRecords[index];
                std::memcpy(positionBuffer + index * 3, &record.translation, sizeof(record.translation));

                CI3DMathEngine* math = AcquireSplineMathEngine();
                Matrix matrixInput;
                Quaternion quaternionResult;
                matrixInput = record.rotation;
                math->MatrixToQuaternion(quaternionResult, matrixInput);
                std::memcpy(quatBuffer + index * 4, &quaternionResult, sizeof(quaternionResult));
            }

            LoadPoints(positionBuffer, count);
            SetOrientations(count, quatBuffer);

            delete[] positionBuffer;
            delete[] quatBuffer;
            return GR_OK;
        }
        // The position variant returns -7. The orientation variant accepts index == m_LastLive
        // (as GetOrientation does); the getter results are discarded; the position goes to
        // floats 9..11 and the matrix (QuaternionToMatrix) to 0..8. As in the original, the
        // result is -1 even after the record is written.
        // Retail: 0x06f35410
        Genresult DACOM_API GetTransform(unsigned int index, float* outTransform) override
        {
            if (!m_Orientation)
                return (Genresult)(-7);
            if (!m_InnerAllocated || (unsigned int)m_LastLive < index)
                return (Genresult)(-1);
            Quaternion quat;
            Vector position;
            // Both getter results are discarded and their outputs consumed.
            GetKeyOrientation(index, &quat.w);
            GetKeyPoint(index, &position.x);
            std::memcpy(outTransform + 9, &position, sizeof(position));

            CI3DMathEngine* math = AcquireSplineMathEngine();
            Quaternion quaternionInput;
            Matrix matrixResult;
            quaternionInput = quat;
            math->QuaternionToMatrix(matrixResult, quaternionInput);
            std::memcpy(outTransform, &matrixResult, sizeof(matrixResult));
            return (Genresult)(-1);
        }

        // The un-normalised total arc length, which RebuildSampleTables accumulates and divides
        // the time table by.
        Genresult PathLength(float* outLength) const
        {
            if (!m_InnerAllocated)
                return (Genresult)(-1);
            *outLength = GetCoreLength();
            return GR_OK;
        }

        float GetCoreLength() const
        {
            return m_TotalLength;
        }

        // The raw spline accessors. They keep the original's bounds and error values even though
        // the public interface uses higher-level evaluation methods.
        Genresult GetKeyPoint(unsigned int index, float* out) const
        {
            if (index >= (unsigned int)m_PointCount)
                return (Genresult)(-2);
            const Vector& point = m_Points[index + 1];
            // One component at a time, preserving overlap.
            *out = point.x;
            out[1] = point.y;
            out[2] = point.z;
            return GR_OK;
        }

        Genresult GetKeyTime(unsigned int index, float* out) const
        {
            if (index >= (unsigned int)m_PointCount)
                return (Genresult)(-2);
            *out = m_Times[index + 1];
            return GR_OK;
        }

        Genresult GetKeyOrientation(unsigned int index, float* out) const
        {
            if (!m_OrientationReady)
                return (Genresult)(-8);
            if (index >= (unsigned int)m_PointCount)
                return (Genresult)(-2);
            const Quaternion& orientation = m_Quats[index + 1];
            *out = orientation.w;
            out[1] = orientation.x;
            out[2] = orientation.y;
            out[3] = orientation.z;
            return GR_OK;
        }

        // Frees the spline core, then builds a fresh one from (pts, count) and, for the
        // orientation variant, fills identity orientations.
        // Deviation: with count 0 the original leaves the vectors empty and the live range
        // unwritten, and its sample-table rebuild then stores through the null time vector and
        // faults; here the core stays empty. With count 1 the original grows the point vector
        // with an uninitialised stack fill that the start ghost reads as P2; here the storage is
        // zeroed.
        // Retail: 0x06f350d0
        Genresult LoadPointsInternal(const float* pts, int count)
        {
            FreePath();
            m_CoreStorage = std::make_unique<SplineCoreStorage>();
            struct ConstructionCleanup
            {
                CSplinePath* Owner;
                bool Complete;
                ~ConstructionCleanup()
                {
                    if (!Complete)
                        Owner->FreePath();
                }
            } cleanup = {this, false};
            m_Closed = false;
            const unsigned int unsignedCount = (unsigned int)count;
            if (unsignedCount != 0)
            {
                m_LiveCount = count;
                m_FirstLive = 1;
                m_LastLive = count;
                m_PointCount = (int)(unsignedCount + 3);
                AllocStorage();
                for (unsigned int index = 0; index < unsignedCount; ++index)
                    std::memcpy(m_Points + m_FirstLive + index, pts + index * 3, sizeof(Vector));
                ApplyCtorGhosts();
                RebuildSampleTables();
            }
            // The core counts as present only after construction.
            m_InnerAllocated = true;
            cleanup.Complete = true;
            if (m_Orientation)
                FillIdentityQuats();
            return GR_OK;
        }

        bool HasInnerSpline() const { return m_InnerAllocated; }

        Genresult EvaluatePosition(const float* t, float* outVec3) const
        {
            EvalPosition(t, outVec3);
            return GR_OK;
        }

        // Evaluates the tangent, not the full transform.
        Genresult EvaluateLookAt(const float* t, float* outVec3) const
        {
            if (!m_InnerAllocated)
                return (Genresult)(-1);
            EvalTangent(t, outVec3);
            return GR_OK;
        }

        Genresult EvaluateTransform(const float* t, float* outXform)
        {
            if (!m_InnerAllocated)
                return (Genresult)(-1);
            Vector position;
            if (m_Orientation)
            {
                EvalPosition(t, &position.x);
                std::memcpy(outXform + 9, &position, sizeof(position));
                Quaternion orientation;
                EvalOrientation(t, &orientation.w);
                CI3DMathEngine* math = AcquireSplineMathEngine();
                Quaternion quaternionInput;
                quaternionInput = orientation;
                Matrix matrixResult;
                math->QuaternionToMatrix(matrixResult, quaternionInput);
                std::memcpy(outXform, &matrixResult, sizeof(matrixResult));
                return GR_OK;
            }

            // Allocated valid rows cannot fail these evaluations; the guards
            // cover only the original's missing-row and no-output cases.
            if (!EvalPosition(t, &position.x))
                return GR_GENERIC;
            std::memcpy(outXform + 9, &position, sizeof(position));
            Vector tangent;
            if (!EvalTangent(t, &tangent.x))
                return GR_GENERIC;
            BuildLookAtFromTangent(tangent, outXform);
            return GR_OK;
        }

        // Writes the quaternion as W, X, Y, Z.
        Genresult EvaluateOrientation(const float* t, float* out)
        {
            // Both variants test for the inner spline first.
            if (!m_InnerAllocated)
                return (Genresult)(-1);
            if (m_Orientation)
            {
                // Writes straight into the caller's output and discards the result.
                EvalOrientation(t, out);
                return GR_OK;
            }

            Vector tangent;
            // A failed inner path has no defined tangent in the original: empty or open
            // one-point cores, or segment zero, read outside the row or neighbor array. Only the
            // defined output path below is kept.
            if (!EvalTangent(t, &tangent.x))
                return (Genresult)(-1);
            Matrix mat9;
            BuildTangentMatrix(tangent, &mat9);
            CI3DMathEngine* math = AcquireSplineMathEngine();
            Matrix matrixInput;
            matrixInput = mat9;
            Quaternion quaternionResult;
            math->MatrixToQuaternion(quaternionResult, matrixInput);
            std::memcpy(out, &quaternionResult, sizeof(quaternionResult));
            return GR_OK;
        }

        unsigned long PersistEstimateSize() const
        {
            const unsigned long positionCount = m_InnerAllocated
                ? (unsigned long)m_LastLive : 0ul;
            if (!m_Orientation)
                return positionCount * PERSIST_VEC3_BYTES + PERSIST_PREFIX_BYTES;

            const unsigned long orientationCount = m_InnerAllocated
                ? (unsigned long)m_LastLive : 0ul;
            return positionCount * PERSIST_ORIENT_VEC3_BYTES
                + orientationCount * PERSIST_QUAT_BYTES + PERSIST_PREFIX_BYTES;
        }

        Genresult LoadPersist(const char* text)
        {
            if (text == nullptr)
                return GR_GENERIC;

            PersistPointTree tree;
            std::optional<std::vector<Quaternion>> parsedQuats;
            if (m_Orientation)
                parsedQuats.emplace();

            // Both containers exist before the CLOSED comparison, as in the original.
            const bool closed =
                (strncmp(text, g_PersistClosed, sizeof(g_PersistClosed) - 1) == 0);
            unsigned int pointIndex = 0;
            bool readQuaternions = m_Orientation;
            bool missingQuaternion = false;
            const char* cursor = text;
            while (cursor != nullptr)
            {
                Vector point;
                if (!ParsePersistFloats(&cursor, &point.x, 3))
                {
                    // The parser's cursor controls retry, including a failed
                    // later number which leaves that cursor nonnull.
                    continue;
                }
                Vector* storedPoint = nullptr;
                tree.Insert(pointIndex, point, storedPoint);
                std::memcpy(storedPoint, &point, sizeof(point));
                if (readQuaternions)
                {
                    const char* savedCursor = cursor;
                    Quaternion quat;
                    if (ParsePersistFloats(&cursor, &quat.w, 4))
                        parsedQuats->push_back(quat);
                    else
                    {
                        cursor = savedCursor;
                        readQuaternions = false;
                        missingQuaternion = true;
                    }
                }
                pointIndex += 1;
            }

            // With one point or none, nothing is loaded and the result is -1.
            if (pointIndex <= 1)
                return GR_GENERIC;

            const unsigned int count = pointIndex;
            float* packed = new float[count * 3];
            float* packedQuats = nullptr;
            if (m_Orientation)
                packedQuats = new float[count * 4];

            // Enumerates the ordered tree by keys 0..count-1, as the original fills its packed
            // array.
            Vector* firstPoint = nullptr;
            tree.Begin(firstPoint);
            unsigned int written = 0;
            for (std::map<unsigned int, Vector>::const_iterator it = tree.Entries.begin();
                 it != tree.Entries.end(); ++it)
            {
                std::memcpy(packed + written * 3, &it->second, sizeof(Vector));
                if (m_Orientation)
                {
                    if (missingQuaternion)
                    {
                        const unsigned int identityWords[4] = {0x3f800000u, 0u, 0u, 0u};
                        std::memcpy(packedQuats + written * 4, identityWords, sizeof(identityWords));
                    }
                    else
                        std::memcpy(packedQuats + written * 4, &(*parsedQuats)[written], sizeof(Quaternion));
                }
                written++;
            }

            LoadPointsInternal(packed, (int)written);
            if (m_Orientation)
                SetOrientations(written, packedQuats);
            m_Closed = closed;
            ApplyPersistGhosts();
            RebuildSampleTables();
            if (m_Orientation)
            {
                delete[] packed;
                delete[] packedQuats;
            }
            // Position variant: as in the original, the packed XYZ copy is never freed; the leak
            // is kept.
            return GR_OK;
        }

        Genresult SavePersist(char* buffer, unsigned long size)
        {
            // The point count, then the size check against EstimateSize.
            const unsigned long savedCount = GetPointCount();
            const unsigned long requiredSize = PersistEstimateSize();
            if (savedCount == 0 || requiredSize > size)
                return GR_GENERIC;

            const bool closedToken = m_Closed;
            const int used =
                sprintf(buffer, g_PersistFlagFmt, closedToken ? g_PersistClosed : g_PersistOpen);

            unsigned long offset = (unsigned long)used;

            // Forces OPEN ghosts, then writes savedCount points.
            m_Closed = false;
            ApplyPersistGhosts();
            RebuildSampleTables();

            unsigned int written = 0;
            while (written < savedCount)
            {
                Vector point;
                GetKeyPoint(written, &point.x);
                volatile double pointZ = (double)point.z;
                volatile double pointY = (double)point.y;
                volatile double pointX = (double)point.x;
                const int vecWrote =
                    sprintf(buffer + offset, g_PersistVec3Fmt, pointX, pointY, pointZ);

                offset += (unsigned long)vecWrote;

                if (m_Orientation)
                {
                    Quaternion quat;
                    GetKeyOrientation(written, &quat.w);
                    volatile double quatZ = (double)quat.z;
                    volatile double quatY = (double)quat.y;
                    volatile double quatX = (double)quat.x;
                    volatile double quatW = (double)quat.w;
                    const int quatWrote =
                        sprintf(buffer + offset, g_PersistQuatFmt, quatW, quatX, quatY, quatZ);

                    offset += (unsigned long)quatWrote;
                }

                if (offset >= size)
                    break;
                written += 1;
            }
            if (written != savedCount)
                return GR_GENERIC;
            return GR_OK;
        }

        // IMotionPath facet. QueryInterface / AddRef / Release are the forwarding overrides
        // above. No facet method tests its `this`; the inner-core tests live in the helpers they
        // call.
        // Retail: 0x06f34180
        Genresult DACOM_API GetTransformAt(float t, Transform* outXform) override
        {
            return EvaluateTransform(&t, &outXform->rotation.e[0][0]);
        }

        // Checks the inner core, not the public facade.
        // Retail: 0x06f343f0
        Genresult DACOM_API GetPositionAt(float t, Vector* outVec3) override
        {
            if (!HasInnerSpline())
                return (Genresult)(-1);
            EvaluatePosition(&t, &outVec3->x);
            return GR_OK;
        }

        // The orientation variant forces success once its inner spline exists.
        // EvaluateOrientation keeps both contracts.
        // Retail: 0x06f34420
        Genresult DACOM_API GetOrientationAt(float t, Quaternion* out) override
        {
            return EvaluateOrientation(&t, &out->w);
        }

        // Retail: 0x06f34640
        Genresult DACOM_API GetTangentAt(float t, Vector* outVec3) override
        {
            return EvaluateLookAt(&t, &outVec3->x);
        }

        // Without an inner spline the result is -1; see PathLength.
        // Retail: 0x06f34670
        Genresult DACOM_API GetPathLength(float* outLength) override
        {
            return PathLength(outLength);
        }

        // IPersistString facet. QueryInterface / AddRef / Release are the forwarding overrides
        // above.
        // Retail: 0x06f34cc0
        Genresult DACOM_API Load(const char* text) override { return LoadPersist(text); }
        // Retail: 0x06f34bc0
        Genresult DACOM_API Save(char* buffer, unsigned long size) override
        {
            return SavePersist(buffer, size);
        }
        // Retail: 0x06f34ca0
        unsigned long DACOM_API EstimateSize() override { return PersistEstimateSize(); }

    private:
        // The real core owns Points, Quats, Times and individual sample rows.
        // Both normal destruction and constructor unwind release rows first,
        // then Times, Quats and Points. No contiguous replacement row block.
        void FreePath()
        {
            if (m_CoreStorage != nullptr)
            {
                SplineCoreStorage& storage = *m_CoreStorage;
                // Each row is destroyed in forward order before its container.
                for (std::size_t index = 0; index < storage.SampleRows.size(); ++index)
                    std::vector<float>().swap(storage.SampleRows[index]);
                std::vector<std::vector<float>>().swap(storage.SampleRows);
                std::vector<float>().swap(storage.Times);
                std::vector<Quaternion>().swap(storage.Quats);
                std::vector<Vector>().swap(storage.Points);
                m_CoreStorage.reset();
            }
            m_Points = nullptr;
            m_Times = nullptr;
            m_Quats = nullptr;
            m_LiveCount = 0;
            m_PointCount = 0;
            m_LastLive = 0;
            m_SampleTableRows = 0;
            m_TotalLength = 0.0f;
            m_InnerAllocated = false;
            m_OrientationReady = false;
        }

        void AllocStorage()
        {
            SplineCoreStorage& storage = *m_CoreStorage;
            const unsigned int size = (unsigned int)m_PointCount;
            storage.Points.resize(size);
            m_Points = storage.Points.data();
            storage.Times.resize(size);
            m_Times = storage.Times.data();
            storage.SampleRows.resize(size);
            m_SampleTableRows = m_LastLive;
            storage.Quats.resize(size);
            m_Quats = storage.Quats.data();
        }

        void FillIdentityQuats()
        {
            // Snapshots m_LastLive once and calls the ordinary setter for each point.
            const unsigned int last = (unsigned int)m_LastLive;
            if (last == 0)
                return;
            m_OrientationReady = true;
            const unsigned int identityWords[4] = {0x3f800000u, 0u, 0u, 0u};
            Quaternion identity;
            std::memcpy(&identity, identityWords, sizeof(identity));
            for (unsigned int index = 0; index < last; ++index)
                SetOrientationInternal(index, &identity.w);
        }

        // Copies each component before reading the next, so a partly overlapping source and
        // destination behave as in the original.
        static void CopyQuaternionWords(Quaternion* destination, const float* source)
        {
            destination->w = *source;
            destination->x = source[1];
            destination->y = source[2];
            destination->z = source[3];
        }

        // Indexed orientation write followed by endpoint ghosts.
        // Retail: 0x06f22a20
        Genresult SetOrientationInternal(unsigned int index, const float* orientation)
        {
            if (!m_OrientationReady)
                return (Genresult)(-8);
            if (index >= (unsigned int)m_PointCount)
                return (Genresult)(-1);

            unsigned int storageIndex = index + 1;
            if (m_Closed)
            {
                if (storageIndex == (unsigned int)m_LastLive)
                    storageIndex = (unsigned int)m_FirstLive;
                CopyQuaternionWords(m_Quats + storageIndex, orientation);
                CopyQuaternionWords(m_Quats + m_LastLive, &m_Quats[m_FirstLive].w);
                CopyQuaternionWords(m_Quats + m_LastLive + 1, &m_Quats[m_FirstLive + 1].w);
                CopyQuaternionWords(m_Quats, &m_Quats[m_LastLive - 1].w);
            }
            else
            {
                CopyQuaternionWords(m_Quats + storageIndex, orientation);
                CopyQuaternionWords(m_Quats, &m_Quats[1].w);
                CopyQuaternionWords(m_Quats + m_LastLive + 1, &m_Quats[m_LastLive].w);
            }
            return GR_OK;
        }

        // The original's subtract helper: X, Y, Z in that order.
        static void SubtractGhostVector(Vector& outputVector, const Vector& a, const Vector& b)
        {
            outputVector.x = a.x - b.x;
            outputVector.y = a.y - b.y;
            outputVector.z = a.z - b.z;
        }

        // OPEN construction uses CR at 0.1/0.9, with different endpoint staging.
        void ApplyCtorGhosts()
        {
            m_LastLive = m_LiveCount;
            CatmullRomVec3(m_Points[1], m_Points[1], m_Points[2], m_Points[2], 0.1f, m_Points[0]);
            Vector difference;
            SubtractGhostVector(difference, m_Points[0], m_Points[1]);
            Vector startGhost;
            SubtractGhostVector(startGhost, m_Points[1], difference);
            m_Points[0] = startGhost;

            const int endGhost = m_LiveCount + 1;
            CatmullRomVec3(m_Points[m_LiveCount - 1], m_Points[m_LiveCount - 1], m_Points[m_LiveCount],
                           m_Points[m_LiveCount], 0.9f, m_Points[endGhost]);
            const Vector* lastPoint = &m_Points[m_LiveCount];
            Vector* ghostPoint = &m_Points[endGhost];
            // X and Y add the unrounded differences, Z the difference rounded to float.
            const float differenceZ = lastPoint->z - ghostPoint->z;
            const float x = lastPoint->x - ghostPoint->x + lastPoint->x;
            const float y = lastPoint->y - ghostPoint->y + lastPoint->y;
            const float z = differenceZ + lastPoint->z;
            *ghostPoint = {x, y, z};
        }

        // Ghost points after a persist load or SetClosed: OPEN duplicates the ends; CLOSED wraps
        // around.
        // Retail: 0x06f22500
        void ApplyPersistGhosts()
        {
            // A zero-point constructor produces no point storage. Ghost
            // copies apply to the successfully constructed nonempty core.
            if (m_LiveCount <= 0)
                return;
            if (m_Closed)
            {
                m_LastLive = (int)((unsigned int)m_PointCount - 2);
                m_Points[m_LastLive] = m_Points[m_FirstLive];
                m_Points[m_LastLive + 1] = m_Points[m_FirstLive + 1];
                m_Points[0] = m_Points[m_LastLive - 1];
                return;
            }

            m_LastLive = (int)((unsigned int)m_PointCount - 3);
            m_Points[0] = m_Points[m_FirstLive];
            m_Points[m_LastLive + 1] = m_Points[m_LastLive];
        }

        float* SegmentTable(int seg)
        {
            return m_CoreStorage->SampleRows[seg].data();
        }

        // Rebuilds the arc-length sample rows and the normalised time table.
        // Retail: 0x06f22630
        bool RebuildSampleTables()
        {
            // Per-row owners retain capacity across rebuilds. Each segment
            // below constructs a distinct temporary table, then assigns it.
            m_SampleTableRows = m_LastLive;
            m_TotalLength = 0.0f;

            unsigned int rowIndex = 1;
            for (unsigned int segment = (unsigned int)m_FirstLive;
                 segment < (unsigned int)m_LastLive; ++segment, ++rowIndex)
            {
                Vector p0;
                Vector p1;
                Vector p2;
                Vector p3;
                NeighborPoints((int)segment, p0, p1, p2, p3);

                float segmentLength = 0.0f;
                float incomingTotal;
                incomingTotal = m_TotalLength;
                {
                    std::vector<float> segmentSamples(SAMPLES_PER_SEGMENT, 0.0f);
                    float* table = segmentSamples.data();
                    Vector prev;
                    CatmullRomVec3(p0, p1, p2, p3, 0.0f, prev);
                    table[0] = incomingTotal;
                    for (int sample = 1; sample <= CR_SAMPLES; ++sample)
                    {
                        Vector cur;
                        CatmullRomVec3(p0, p1, p2, p3, (float)sample * CR_STEP, cur);
                        AccumulateSegmentSample(prev, cur, incomingTotal, segmentLength, table[sample]);
                    }
                    m_CoreStorage->SampleRows[rowIndex] = segmentSamples;
                }
                // The total is stored before the time entry, as in the original.
                m_TotalLength += segmentLength;
                m_Times[segment + 1] = ReadPublishedTotal(m_TotalLength);
            }
            for (unsigned int index = 1; index < rowIndex; ++index)
            {
                float* table = SegmentTable((int)index);
                NormalizeSegmentSamples(table, m_TotalLength);
            }
            // These three stores follow all row normalizations.
            m_Times[1] = 0.0f;
            m_Times[0] = 0.0f;
            m_Times[(unsigned int)m_LastLive + 1] = 0.0f;
            // The separate time normalization stage.
            for (unsigned int index = 0; index < (unsigned int)m_PointCount; ++index)
                m_Times[index] /= m_TotalLength;
            return true;
        }

        void NeighborPoints(int seg, Vector& p0, Vector& p1, Vector& p2, Vector& p3) const
        {
            p0 = m_Points[seg - 1];
            p1 = m_Points[seg];
            p2 = m_Points[seg + 1];
            p3 = m_Points[seg + 2];
        }

        void NeighborQuats(int seg, Quaternion& q0, Quaternion& q1, Quaternion& q2, Quaternion& q3) const
        {
            CopyQuaternionWords(&q0, &m_Quats[seg - 1].w);
            CopyQuaternionWords(&q1, &m_Quats[seg].w);
            CopyQuaternionWords(&q2, &m_Quats[seg + 1].w);
            CopyQuaternionWords(&q3, &m_Quats[seg + 2].w);
        }

        bool FindPathSegment(const float* t, int& seg) const;
        bool FindSample(int seg, const float* t, int& sampleIndex, float& fraction) const;

        bool EvalTwoSample(const float* t, float* out, bool tangent) const
        {
            if (m_LiveCount <= 0)
                return false;
            if (!tangent)
            {
                // Endpoints are selected only by T, regardless of point count. An open
                // one-point path reaches the missing-row failure below.
                if (*t <= 0.0f)
                {
                    *out = m_Points[m_FirstLive].x;
                    out[1] = m_Points[m_FirstLive].y;
                    out[2] = m_Points[m_FirstLive].z;
                    return true;
                }
                if (*t >= 1.0f)
                {
                    *out = m_Points[m_LastLive].x;
                    out[1] = m_Points[m_LastLive].y;
                    out[2] = m_Points[m_LastLive].z;
                    return true;
                }
            }
            else if (m_LastLive <= m_FirstLive)
            {
                // An OPEN one-point core has no segment. CLOSED one-point
                // persistence owns [1,2): four initialized duplicate points
                // and a real 17-sample row (zero length normalizes to NaNs).
                return false;
            }

            int seg = 0;
            if (!FindPathSegment(t, seg))
                return false;
            int sampleIndex = 0;
            float fraction = 0.0f;
            if (!FindSample(seg, t, sampleIndex, fraction))
                return false;

            Vector p0;
            Vector p1;
            Vector p2;
            Vector p3;
            NeighborPoints(seg, p0, p1, p2, p3);

            const float u0 = ThornSplineMath::SampleParameter(sampleIndex, CR_STEP);
            const float u1 = ThornSplineMath::SampleParameter(sampleIndex + 1, CR_STEP);
            Vector a;
            Vector b;
            if (tangent)
            {
                CatmullRomTangent(p0, p1, p2, p3, u0, a);
                CatmullRomTangent(p0, p1, p2, p3, u1, b);
            }
            else
            {
                CatmullRomVec3(p0, p1, p2, p3, u0, a);
                CatmullRomVec3(p0, p1, p2, p3, u1, b);
            }
            ThornSplineMath::Lerp3D(&a.x, &b.x, fraction, out);
            return true;
        }

        bool EvalPosition(const float* t, float* out) const { return EvalTwoSample(t, out, false); }

        bool EvalTangent(const float* t, float* out) const { return EvalTwoSample(t, out, true); }

        bool EvalOrientation(const float* t, float* out) const
        {
            // Only the ready flag is tested. FreePath and a failed allocation clear it; the
            // identity setup for count 0 leaves it clear, so no count guard precedes the exit.
            if (!m_OrientationReady)
                return false;
            // Endpoints are selected only by T after the ready test. An open one-point path
            // reaches the missing-row failure below.
            if (*t <= 0.0f)
            {
                *out = m_Quats[m_FirstLive].w;
                out[1] = m_Quats[m_FirstLive].x;
                out[2] = m_Quats[m_FirstLive].y;
                out[3] = m_Quats[m_FirstLive].z;
                return true;
            }
            if (*t >= 1.0f)
            {
                *out = m_Quats[m_LastLive].w;
                out[1] = m_Quats[m_LastLive].x;
                out[2] = m_Quats[m_LastLive].y;
                out[3] = m_Quats[m_LastLive].z;
                return true;
            }
            int seg = 0;
            if (!FindPathSegment(t, seg))
                return false;
            int sampleIndex = 0;
            float fraction = 0.0f;
            if (!FindSample(seg, t, sampleIndex, fraction))
                return false;

            Quaternion q0;
            Quaternion q1;
            Quaternion q2;
            Quaternion q3;
            NeighborQuats(seg, q0, q1, q2, q3);

            const float u0 = ThornSplineMath::SampleParameter(sampleIndex, CR_STEP);
            const float u1 = ThornSplineMath::SampleParameter(sampleIndex + 1, CR_STEP);
            Quaternion sampleA;
            Quaternion sampleB;
            // As in the original, neither EvalCrOrientation result nor the slerp's is tested.
            EvalCrOrientation(q0, q1, q2, q3, u0, sampleA);
            EvalCrOrientation(q0, q1, q2, q3, u1, sampleB);
            Quaternion result;
            CoreQuatSlerp(result, sampleA, sampleB, &fraction);
            *out = result.w;
            out[1] = result.x;
            out[2] = result.y;
            out[3] = result.z;
            return true;
        }

        // The controlling unknown and the embedded inner unknown, which holds the reference
        // count.
        IDAComponent* m_Outer;
        CDacomInnerUnknown<CSplinePath> m_Inner;
        Vector* m_Points;
        float* m_Times;
        std::unique_ptr<SplineCoreStorage> m_CoreStorage;
        Quaternion* m_Quats;
        int m_LiveCount;
        int m_PointCount;
        int m_FirstLive;
        int m_LastLive;
        int m_SampleTableRows;
        float m_TotalLength;
        bool m_Orientation;
        bool m_OrientationReady; // Orientation storage is set up; separate from m_Orientation.
        unsigned char m_Closed;
        bool m_InnerAllocated;   // The spline core exists.
    };

#pragma float_control(except, on, push)
    // The ratio is rounded to float on store; the caller discards the returned interval start.
    __declspec(noinline) float CalculateSampleRatio(const float* t,
        const float* interval, float& ratio)
    {
        ratio = (*t - interval[0]) / (interval[1] - interval[0]);
        return interval[0];
    }

    __declspec(noinline) float ReadPublishedRatio(const float& ratio)
    {
        return ratio;
    }

    // Walks the time table to the segment that contains T.
    inline bool CSplinePath::FindPathSegment(const float* t, int& seg) const
    {
        unsigned int tableIndex = (unsigned int)m_FirstLive;
        unsigned int segment = 0;
        const unsigned int last = (unsigned int)m_LastLive;
        while (tableIndex < last)
        {
            // Stops only on ordered Times[Index] > T; equal, less and unordered advance.
            if (m_Times[tableIndex] > *t)
                break;
            ++segment;
            ++tableIndex;
        }
        seg = (int)segment;
        // The original goes on even for an absent row or point -1. Here that undefined storage
        // fails; it is never clamped to another row.
        return segment >= (unsigned int)m_FirstLive && segment < last;
    }

    // Locate sample i and lerp fraction inside the 17-entry table.
    // Retail: 0x06f22f80
    inline bool CSplinePath::FindSample(int seg, const float* t,
        int& sampleIndex, float& fraction) const
    {
        if (m_CoreStorage == nullptr || seg < 0 || seg >= m_SampleTableRows)
            return false;
        std::vector<float> sampleCopy(m_CoreStorage->SampleRows[seg]);
        const float* table = sampleCopy.data();
        // An exact table hit selects the preceding interval.
        int index = (int)sampleCopy.size() / 2;
        int step = index;
        do
        {
            const int previousIndex = index;
            step /= 2;
            if (*t < table[previousIndex])
                step = -step;
            index = previousIndex + step;
            const int difference = previousIndex - index;
            step = (difference < 0) ? -difference : difference;
            if (index == previousIndex)
                break;
        } while (true);

        // Equal, greater and unordered select the preceding interval.
        if (!(*t > table[index]))
            --index;
        // Divides unconditionally and stores the float ratio before the index, as in the
        // original.
        const float* interval = table + index;
        float ratio;
        (void)CalculateSampleRatio(t, interval, ratio);
        sampleIndex = index;
        // The copied row is freed before the rounded ratio is returned, as in the original.
        std::vector<float>().swap(sampleCopy);
        fraction = ReadPublishedRatio(ratio);
        return true;
    }
#pragma float_control(pop)

    // Retail: 0x06f37400
    IDAComponent* CreateSplineObject(bool orientation, IDAComponent* outer,
                                     IDAComponent** outInnerUnknown)
    {
        if (outInnerUnknown != nullptr)
            *outInnerUnknown = nullptr;

        // Both variants are constructed without acquiring the math engine.
        CSplinePath* object = new (std::nothrow) CSplinePath(orientation);
        if (object == nullptr)
            return nullptr;
        IDAComponent* inner = object->Aggregate(outer);
        if (outInnerUnknown != nullptr)
            *outInnerUnknown = inner;
        return static_cast<ICRSpline*>(object);
    }
} // namespace

IDAComponent* ThornCreateSplinePath(const char* factoryName, bool orientation, IDAComponent* outer,
                                    IDAComponent** outInnerUnknown)
{
    (void)factoryName;
    return CreateSplineObject(orientation, outer, outInnerUnknown);
}
