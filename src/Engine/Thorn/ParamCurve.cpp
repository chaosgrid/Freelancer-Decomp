// The parametric curves of Thorn: IParamCurve objects that map a time in [0,1] to a value, in
// three evaluator kinds (Catmull-Rom, linear and Hermite).
//
// One implementation serves every registered curve name (CatmullRomPCurve, LinearPCurve,
// SmoothPCurve, StepPCurve, ...); ThornCreateParamCurve, called by the factories in Thorn.cpp,
// picks the evaluator. The architecture is described in docs/re/thorn.md.
//
// Retail: Thorn.dll, Src\THORN\ParamCurve.cpp, IParamCurve.

#include "ThornInternal.h"
#include "SplineMath.h"
#include "Port/BitCast.h"

#include <cmath>
#include <cstring>
#include <list>
#include <map>
#include <new>
#include <memory>

// Slot 6 add-key (4 floats, t∈[0,1]) is thiscall RET 0x10 (LAB_06f2f560).

// Types and helpers local to this file.
namespace
{
    enum CurveEval
    {
        EVAL_CATMULL_ROM,
        EVAL_LERP,
        EVAL_HERMITE,
    };

    struct ParamKey
    {
        float t;
        float Value;
        float TangentIn;
        float TangentOut;
        int ID;
    };

    typedef std::map<int, ParamKey*> ParamKeyMap;

    struct ParamKeyStorage
    {
        ParamKeyMap Items;
        bool BaseConstructed = false;

        ~ParamKeyStorage()
        {
            // Base EH destroys nodes only until both endpoint adoptions finish.
            // A completed base owns payloads, including during derived unwind.
            if (BaseConstructed)
            {
                for (ParamKeyMap::iterator key = Items.begin(); key != Items.end(); ++key)
                    delete key->second;
            }
        }
    };

    void StoreParamFloat(ThornExtendedProgress* output, const float* value)
    {
        __asm
        {
            mov ecx, value
            fld dword ptr [ecx]
            mov ecx, output
            fstp tbyte ptr [ecx]
        }
    }

    typedef std::list<ParamKey> ParamEvaluationList;

    bool ParamStrictLess(const float* left, const float* right)
    {
        // Ordered less-than: equal, greater and unordered are false (retail FCOMP; TEST AH,05).
        return *left < *right;
    }

    void MergeEvaluationLists(ParamEvaluationList& destination, ParamEvaluationList& source)
    {
        // 310d0 and both inlined merges in 30d20: only a strictly lesser
        // source moves before the current destination. Never std::list::sort:
        // NaNs make the order dependent on the exact merge schedule.
        if (&destination == &source)
            return;
        ParamEvaluationList::iterator into = destination.begin();
        ParamEvaluationList::iterator from = source.begin();
        while (into != destination.end())
        {
            if (from == source.end())
                return;
            if (ParamStrictLess(&from->t, &into->t))
            {
                ParamEvaluationList::iterator next = from;
                ++next;
                destination.splice(into, source, from);
                from = next;
            }
            else
            {
                ++into;
            }
        }
        destination.splice(destination.end(), source, from, source.end());
    }

    void SortEvaluationList(ParamEvaluationList& values)
    {
        // 30d20: carry is constructed before all sixteen buckets. The
        // saturation branch merges into bucket15 without extending Fill;
        // the final descending loop visits Fill-1..0 exactly as retail.
        if (values.size() < 2)
            return;
        ParamEvaluationList carry;
        ParamEvaluationList buckets[16];
        unsigned int fill = 0;
        while (!values.empty())
        {
            carry.splice(carry.begin(), values, values.begin());
            unsigned int bucket = 0;
            while (bucket < fill && !buckets[bucket].empty())
            {
                MergeEvaluationLists(buckets[bucket], carry);
                buckets[bucket].swap(carry);
                ++bucket;
            }
            if (bucket == 15)
            {
                MergeEvaluationLists(buckets[15], carry);
            }
            else
            {
                buckets[bucket].swap(carry);
                if (bucket == fill)
                    ++fill;
            }
        }
        while (fill != 0)
        {
            --fill;
            MergeEvaluationLists(values, buckets[fill]);
        }
    }

    struct HermiteKnot
    {
        float Value;
        float t;
        float MIn;
        float MOut;
    };

    // How a Hermite curve sets the tangents of its keys (the names of the curve classes in
    // SpecFor); a free-form curve keeps the tangents of its keys.
    enum HermiteType
    {
        HERMITE_NONE = -1, // not a Hermite curve
        HERMITE_STEP = 0,
        HERMITE_LINEAR = 1,
        HERMITE_RAMP_UP = 2,
        HERMITE_RAMP_DOWN = 3,
        HERMITE_SMOOTH = 4,
        HERMITE_BUMP_OUT = 5,
        HERMITE_BUMP_IN = 6,
        HERMITE_FREE_FORM = 7,
    };

    struct CurveSpec
    {
        const char* FactoryName;
        const char* DisplayName;
        CurveEval Eval;
        HermiteType HermiteMode;
        bool ClampNonNegative;
    };

    const float MIN_DELTA_T = 1.0e-4f;

    // Tangent bits of a step key (all ones), tested by Hermite1D.
    const unsigned int STEP_TANGENT_BITS = 0xFFFFFFFF;

    const float SCALAR_ONE = 1.0f;
    const float SCALAR_HALF_FLOAT = 0.5f;
    const float SCALAR_THREE = 3.0f;
    const float SCALAR_FOUR = 4.0f;
    const float SCALAR_FIVE = 5.0f;
    const double SCALAR_HALF = 0.5;

    // 2f2f0: preserve the complete extended x87 value in typed output, including
    // the caller-supplied nullable outside values. A C++ float polynomial
    // would round U²/U³ and the intermediate sums before the retail stores.
    __declspec(naked) void __cdecl CatmullRom1D(const float* p0, const float* p1,
                                               const float* p2, const float* p3, float u, ThornExtendedProgress* output)
    {
        __asm
        {
            fld dword ptr [esp + 14h]
            mov eax, dword ptr [esp + 4]
            test eax, eax
            fmul dword ptr [esp + 14h]
            fld dword ptr [esp + 14h]
            push esi
            mov esi, dword ptr [esp + 0ch]
            fmul st(0), st(1)
            jnz ScalarLeftPresent
            mov eax, esi
        ScalarLeftPresent:
            mov edx, dword ptr [esp + 14h]
            test edx, edx
            mov ecx, dword ptr [esp + 10h]
            jnz ScalarRightPresent
            mov edx, ecx
        ScalarRightPresent:
            fld dword ptr [eax]
            fadd st(0), st(0)
            fld dword ptr [esi]
            fmul SCALAR_FIVE
            fsubp st(1), st(0)
            fld dword ptr [ecx]
            fmul SCALAR_FOUR
            faddp st(1), st(0)
            fsub dword ptr [edx]
            fmulp st(2), st(0)
            fld dword ptr [esi]
            fmul SCALAR_THREE
            fsub dword ptr [eax]
            fld dword ptr [ecx]
            fmul SCALAR_THREE
            fsubp st(1), st(0)
            fadd dword ptr [edx]
            fmul st(0), st(1)
            faddp st(2), st(0)
            fld dword ptr [ecx]
            fsub dword ptr [eax]
            fmul dword ptr [esp + 18h]
            faddp st(2), st(0)
            fld dword ptr [esi]
            pop esi
            fadd st(0), st(0)
            faddp st(2), st(0)
            fxch st(1)
            fmul SCALAR_HALF
            fstp st(1)
            mov eax, dword ptr [esp + 18h]
            fstp tbyte ptr [eax]
            ret
        }
    }

    __declspec(naked) void __cdecl ParamLerp(const ParamKey* left, const ParamKey* right, const float* t, ThornExtendedProgress* output)
    {
        // 2f948..2f961: extended subtraction/divide/product/add to 80-bit output.
        __asm
        {
            // Copy input bits into private argument scratch, without an FP load.
            mov eax, dword ptr [esp + 0ch]
            mov eax, dword ptr [eax]
            mov dword ptr [esp + 0ch], eax
            mov eax, dword ptr [esp + 4]
            mov ecx, dword ptr [esp + 8]
            fld dword ptr [eax]ParamKey.Value
            fld dword ptr [esp + 0ch]
            fsub dword ptr [eax]ParamKey.t
            fld dword ptr [ecx]ParamKey.t
            fsub dword ptr [eax]ParamKey.t
            fdivp st(1), st(0)
            fld dword ptr [ecx]ParamKey.Value
            fsub st(0), st(2)
            fmulp st(1), st(0)
            faddp st(1), st(0)
            mov eax, dword ptr [esp + 10h]
            fstp tbyte ptr [eax]
            ret
        }
    }

    // FUN_06f21000: shared exact x87 arithmetic including helper float stores.
    Genresult ThornEvalCatmullRom3D(const float* p0, const float* p1, const float* p2,
                                    const float* p3, float u, float* out)
    {
        ThornSplineMath::CatmullRom3D(p0, p1, p2, p3, u, out);
        return GR_OK;
    }

    struct ParamHermiteDeleter
    {
        void operator()(HermiteKnot* buffer) const
        {
            ::operator delete(buffer);
        }
    };

    // FUN_06f33df0: Value and T are copied raw; retail moves the tangents
    // through FLD/FSTP (docs/deviations.md, "Float copies through the x87
    // stack are plain assignments"). Assignment is a different path.
    void ConstructHermiteRecord(HermiteKnot* destination, const HermiteKnot* source)
    {
        if (destination == nullptr)
            return;
        BitCopy(destination->Value, source->Value);
        BitCopy(destination->t, source->t);
        destination->MIn = source->MIn;
        destination->MOut = source->MOut;
    }

    // 33160/331b0 assign four DWORDs, without loading tangent floats.
    void AssignHermiteRecord(HermiteKnot* destination, const HermiteKnot* source)
    {
        *destination = *source;
    }

    // FUN_06f30480: all 60 instructions; only normalized S is stored as float.
    __declspec(naked) void __cdecl Hermite1D(const HermiteKnot& a, const HermiteKnot& b, const float* t, ThornExtendedProgress* output)
    {
        __asm
        {
            // Copy input bits into private argument scratch, without an FP load.
            mov eax, dword ptr [esp + 0ch]
            mov eax, dword ptr [eax]
            mov dword ptr [esp + 0ch], eax
            mov ecx, dword ptr [esp + 4]
            fld dword ptr [ecx]HermiteKnot.t
            fcomp dword ptr [esp + 0ch]
            fnstsw ax
            test ah, 44h
            jp CompareRight
            fld dword ptr [ecx]HermiteKnot.Value
            jmp HermiteStoreOutput
        CompareRight:
            mov edx, dword ptr [esp + 8]
            fld dword ptr [edx]HermiteKnot.t
            fcomp dword ptr [esp + 0ch]
            fnstsw ax
            test ah, 44h
            jp NormalizeTime
            fld dword ptr [edx]HermiteKnot.Value
            jmp HermiteStoreOutput
        NormalizeTime:
            fld dword ptr [edx]HermiteKnot.t
            mov eax, dword ptr [ecx]HermiteKnot.MOut
            cmp eax, -1
            fsub dword ptr [ecx]HermiteKnot.t
            fld dword ptr [esp + 0ch]
            fsub dword ptr [ecx]HermiteKnot.t
            fdiv st(0), st(1)
            fstp dword ptr [esp + 0ch]
            jnz EvaluatePolynomial
            fstp st(0)
            fld dword ptr [ecx]HermiteKnot.Value
            jmp HermiteStoreOutput
        EvaluatePolynomial:
            fld dword ptr [esp + 0ch]
            fmul dword ptr [esp + 0ch]
            fld dword ptr [esp + 0ch]
            fmul st(0), st(1)
            fld st(0)
            fadd st(0), st(1)
            fld st(2)
            fmul SCALAR_THREE
            fld st(3)
            fadd st(0), st(0)
            fsubr st(0), st(3)
            fadd dword ptr [esp + 0ch]
            fmul dword ptr [ecx]HermiteKnot.MOut
            fmul st(0), st(5)
            fxch st(3)
            fsub st(0), st(4)
            fmul dword ptr [edx]HermiteKnot.MIn
            fmul st(0), st(5)
            faddp st(3), st(0)
            fld st(1)
            fsub st(0), st(1)
            fadd SCALAR_ONE
            fmul dword ptr [ecx]HermiteKnot.Value
            faddp st(3), st(0)
            fsub st(0), st(1)
            fmul dword ptr [edx]HermiteKnot.Value
            faddp st(2), st(0)
            fxch st(1)
            fstp st(3)
            fstp st(0)
            fstp st(0)
        HermiteStoreOutput:
            mov eax, dword ptr [esp + 10h]
            fstp tbyte ptr [eax]
            ret
        }
    }

    // FUN_06f30520: endpoints, a seed index from the time's share of the whole range, then a walk
    // to the pair that brackets T.
    void HermiteEvaluate(const HermiteKnot* begin, int count, const float* t, ThornExtendedProgress* output)
    {
        const int knotCount = begin != nullptr ? count : 0;
        if (knotCount == 1)
        {
            StoreParamFloat(output, &begin->Value);
            return;
        }
        const int lastIndex = knotCount - 1;
        const HermiteKnot* last = begin + lastIndex;
        if (*t < begin->t)
        {
            StoreParamFloat(output, &begin->Value);
            return;
        }
        if (*t > last->t)
        {
            StoreParamFloat(output, &last->Value);
            return;
        }
        // Truncated to a 64-bit integer from the unrounded quotient; the low half is the index.
        const long long seed = (long long)((*t - begin->t) / (last->t - begin->t) *
                                                      (double)lastIndex);
        const HermiteKnot* knot = begin + (int)seed;
        const HermiteKnot* left;
        const HermiteKnot* right;
        if (knot->t > *t)
        {
            while (knot > begin && !(knot->t < *t))
                --knot;
            left = knot;
            right = knot + 1;
        }
        else
        {
            while (knot <= last && !(knot->t > *t))
                ++knot;
            left = knot - 1;
            right = knot;
        }
        Hermite1D(*left, *right, t, output);
    }

    void ApplyHermiteTangents(HermiteKnot* knots, int count, HermiteType tangentMode)
    {
        if (count == 0 || count == 1)
            return;

        for (int index = 0; index < count - 1; ++index)
        {
            HermiteKnot* current = &knots[index];
            HermiteKnot* next = &knots[index + 1];
            // 300e5..30110: both differences are calculated before the clamp, even for a mode
            // that does not use them.
            float deltaT = next->t - current->t;
            const float deltaV = next->Value - current->Value;
            if (deltaT < MIN_DELTA_T)
                deltaT = MIN_DELTA_T;
            switch (tangentMode)
            {
            case HERMITE_STEP:
                BitCopy(current->MOut, STEP_TANGENT_BITS); // a marker, tested as an integer
                break;
            case HERMITE_LINEAR:
            {
                const float slope = deltaV / deltaT;
                next->MIn = slope;
                current->MOut = slope;
                break;
            }
            case HERMITE_SMOOTH:
                current->MOut = 0.0f;
                next->MIn = 0.0f;
                break;
            case HERMITE_BUMP_OUT:
            {
                // Bump out: the outgoing tangent unless the value strictly falls.
                const float tangent = deltaV / (deltaT * SCALAR_HALF_FLOAT);
                if (current->Value > next->Value)
                {
                    current->MOut = 0.0f;
                    next->MIn = tangent;
                }
                else
                {
                    current->MOut = tangent;
                    next->MIn = 0.0f;
                }
                break;
            }
            case HERMITE_RAMP_UP:
            case HERMITE_RAMP_DOWN:
            case HERMITE_BUMP_IN:
            {
                // Bump in uses the incoming tangent only where the value strictly rises.
                const float tangent = deltaV / (deltaT * SCALAR_HALF_FLOAT);
                const bool incoming = tangentMode == HERMITE_RAMP_UP || (tangentMode == HERMITE_BUMP_IN && current->Value < next->Value);
                if (incoming)
                {
                    current->MOut = 0.0f;
                    next->MIn = tangent;
                }
                else
                {
                    current->MOut = tangent;
                    next->MIn = 0.0f;
                }
                break;
            }
            default:
                break;
            }
        }
    }

    const CurveSpec* SpecFor(const char* factoryName, bool deadSecondLinear)
    {
        static const CurveSpec specs[] = {
            {"CatmullRomPCurve", "CatmullRom", EVAL_CATMULL_ROM, HERMITE_NONE, false},
            {"ThornParamCurve", "CatmullRom(non-negative)", EVAL_CATMULL_ROM, HERMITE_NONE, true},
            {"LinearPCurve", "Linear", EVAL_LERP, HERMITE_NONE, false},
            {"ThornLPCurve", "Linear(non-negative)", EVAL_LERP, HERMITE_NONE, true},
            {"SmoothPCurve", "Smooth", EVAL_HERMITE, HERMITE_SMOOTH, false},
            {"StepPCurve", "Step", EVAL_HERMITE, HERMITE_STEP, false},
            {"LinearPCurve", "Linear", EVAL_HERMITE, HERMITE_LINEAR, false},
            {"RampUpPCurve", "Ramp Up", EVAL_HERMITE, HERMITE_RAMP_UP, false},
            {"RampDownPCurve", "Ramp Down", EVAL_HERMITE, HERMITE_RAMP_DOWN, false},
            {"BumpOutPCurve", "Bump Out", EVAL_HERMITE, HERMITE_BUMP_OUT, false},
            {"BumpInPCurve", "Bump In", EVAL_HERMITE, HERMITE_BUMP_IN, false},
            {"FreeFormPCurve", "Free Form", EVAL_HERMITE, HERMITE_FREE_FORM, false},
        };

        if (factoryName == nullptr)
            return nullptr;

        if (ThornNameEqual(factoryName, "LinearPCurve"))
            return deadSecondLinear ? &specs[6] : &specs[2];

        const int count = (int)(sizeof(specs) / sizeof(specs[0]));
        for (int index = 0; index < count; ++index)
        {
            if (ThornNameEqual(factoryName, specs[index].FactoryName))
                return &specs[index];
        }
        return nullptr;
    }

    class CParamCurve final : public IParamCurve
    {
    public:
        CParamCurve(const CurveSpec* spec)
            : m_RefCount(1), m_Spec(spec),
              m_Knots(nullptr), m_KnotCount(0), m_KnotCapacity(0), m_NextID(2)
        {
            const CurveSpec* requestedSpec = m_Spec;
            const bool derivedHermiteConstruction = m_Spec->Eval == EVAL_HERMITE && m_Spec->HermiteMode != HERMITE_SMOOTH;
            // Each derived Hermite ctor first calls Smooth2fa40/mode4/rebuild:
            // Step2fbf0, Linear2fc90, RampUp2fd30, RampDown2fdd0,
            // BumpOut2fe70, BumpIn2ff10 and FreeForm2ffb0. Then its own
            // mode is installed and the same buffers are rebuilt again.
            if (derivedHermiteConstruction)
                m_Spec = SpecFor("SmoothPCurve", false);
            InsertDefaultKeys();
            m_KeysOwner.BaseConstructed = true;
            Rebuild();
            if (derivedHermiteConstruction)
            {
                m_Spec = requestedSpec;
                Rebuild();
            }
        }

        // Owner members also unwind if construction/rebuild throws:
        // derived knots, ID payload storage, then evaluation list.
        ~CParamCurve()
        {
            if (m_Spec->Eval != EVAL_HERMITE)
                return;

            m_Spec = SpecFor("SmoothPCurve", false);
            m_KnotsOwner.reset();
            m_Knots = nullptr;
            m_KnotCount = 0;
            m_KnotCapacity = 0;
        }

        // Retail has one identical QueryInterface clone per curve vtable (LAB_06f33650,
        // LAB_06f33a10, LAB_06f33b00, LAB_06f33bf0, LAB_06f33ce0, ...), each walking a 1-entry
        // IID table; this one method stands for all of them.
        Genresult DACOM_API QueryInterface(const char* iid, void** out) override
        {
            // The retail table compares bytes exactly, including case.
            if (std::strcmp(iid, Iids::g_ParamCurve) != 0)
            {
                *out = nullptr;
                return GR_INTERFACE_UNSUPPORTED;
            }
            AddRef();
            *out = static_cast<IParamCurve*>(this);
            return GR_OK;
        }

        unsigned long DACOM_API AddRef() override { return ++m_RefCount; }

        // Release is cloned the same way (LAB_06f33710, LAB_06f33800, LAB_06f338f0,
        // LAB_06f339e0, LAB_06f33ad0, ...): count at +0x3c, teardown through vtable+0x38.
        unsigned long DACOM_API Release() override
        {
            // Only a positive count is decremented; zero still tears down.
            if (m_RefCount != 0)
                --m_RefCount;
            if (m_RefCount == 0)
            {
                m_RefCount = 1;
                Slot14Dtor(1);
                return 0;
            }
            return m_RefCount;
        }

#pragma warning(push)
#pragma warning(disable: 4716) // Return value is explicitly left in ST(0).
        float DACOM_API Evaluate(float t) override
        {
            ThornExtendedProgress result;
            // The typed worker preserves its result in 80-bit output storage.
            // Pass the original argument address: no FP load before worker comparisons.
            EvaluateExtended(&t, &result);
            __asm { fld tbyte ptr result }
        }
#pragma warning(pop)

        // Modern typed transport for callers that retain the original ST(0).
        // The only concrete IParamCurve producer is this final class.
        void DACOM_API EvaluateToExtended(const float* t, ThornExtendedProgress* output) override
        {
            EvaluateExtended(t, output);
        }

        void DACOM_API WrapEvaluateToExtended(int a, int b, ThornExtendedProgress* output) override
        {
            // 2f810: signed remainder, then one float store of remainder / B.
            const int remainder = a % b;
            const float normalized = (float)(remainder / (double)b);
            EvaluateToExtended(&normalized, output);
        }

        unsigned char DACOM_API ReplaceKey(int id, float f0, float f1, float f2,
                                           float f3) override
        {
            // 2f3e7..2f41d: the tree is keyed by signed ID, not by time.
            ParamKey* key = FindKeyByID(id);
            if (key == nullptr)
                return 0;
            const float zero = 0.0f;
            const float one = 1.0f;
            float targetT;
            if (id == 0)
                targetT = zero;
            else if (id == 1)
                targetT = one;
            else
            {
                // A NaN time is accepted; a time at or beyond either end is refused.
                if (f0 <= zero || f0 >= one)
                    return 0;
                targetT = f0;
            }
            key->t = targetT;
            key->Value = f1;
            key->TangentOut = f3;
            key->TangentIn = f2;
            Rebuild();
            return 1;
        }

        unsigned char DACOM_API ReadKey(int id, float* out0, float* out1, float* out2,
                                        float* out3) override
        {
            ParamKey* key = FindKeyByID(id);
            if (key == nullptr)
                return 0;
            // Sequential raw reads, one field at a time, so an output that aliases a later
            // field reads as in retail.
            BitCopy(*out0, key->t);
            BitCopy(*out1, key->Value);
            BitCopy(*out2, key->TangentIn);
            BitCopy(*out3, key->TangentOut);
            return 1;
        }

        int DACOM_API AddKey(float f0, float f1, float f2, float f3) override
        {
            const float zero = 0.0f;
            const float one = 1.0f;
            // 2f560..2f5f0: reject strictly outside, select only ordered
            // endpoint equality; unordered reaches new-key construction.
            int timeClass = 3;
            if (f0 < zero || f0 > one)
                timeClass = -1;
            else if (f0 == zero)
                timeClass = 0;
            else if (f0 == one)
                timeClass = 1;
            if (timeClass < 0)
                return -1;

            if (timeClass == 0)
            {
                // 2f5c3 overwrites the saved return ID before callbacks.
                ReplaceKey(0, f0, f1, f2, f3);
                Rebuild();
                return 0;
            }
            if (timeClass == 1)
            {
                // 2f60c returns reserved endpoint ID 1, not m_NextID.
                ReplaceKey(1, f0, f1, f2, f3);
                Rebuild();
                return 1;
            }

            const int returnedID = m_NextID;
            ParamKey* record = new ParamKey;
            // Raw DWORD copies, as retail (2edc0).
            BitCopy(record->t, f0);
            BitCopy(record->Value, f1);
            BitCopy(record->TangentIn, f2);
            BitCopy(record->TangentOut, f3);
            record->ID = returnedID;
            // No local payload cleanup in retail if list/map allocation throws.
            m_EvaluationKeys.push_back(*record);
            // A wrapped collision overwrites the pointer without freeing it.
            m_KeysOwner.Items[returnedID] = record;
            // 2f6c2 rereads the counter only after map publication.
            do
            {
                const unsigned int nextBits = (unsigned int)m_NextID + 1;
                m_NextID = (int)nextBits;
            }
            while (m_NextID == -1 || m_NextID == 0 || m_NextID == 1);
            Rebuild();
            return returnedID;
        }

        unsigned char DACOM_API DeleteKey(int id) override
        {
            if (id == 0 || id == 1)
                return 0;
            ParamKeyMap::iterator key = m_KeysOwner.Items.find(id);
            if (key == m_KeysOwner.Items.end())
                return 0;
            ParamKey* payload = key->second;
            m_KeysOwner.Items.erase(key);
            delete payload;
            // 2f76b..2f78d removes the evaluation tail, not the ID node.
            m_EvaluationKeys.pop_back();
            Rebuild();
            return 1;
        }

        // LAB_06f2f7b0 returns the key-map count VALUE, not a field address.
        unsigned int DACOM_API GetKeyCount() override
        {
            return (unsigned int)m_KeysOwner.Items.size();
        }

        int DACOM_API GetKeyID(int index) override
        {
            ParamEvaluationList::const_iterator key = m_EvaluationKeys.begin();
            unsigned int remaining = (unsigned int)index;
            while (remaining != 0 && key != m_EvaluationKeys.end())
            {
                --remaining;
                ++key;
            }
            return key == m_EvaluationKeys.end() ? -1 : key->ID;
        }

        const char* DACOM_API GetClassID() override
        {
            return m_Spec != nullptr ? m_Spec->FactoryName : "";
        }

        const char* DACOM_API GetDisplayName() override
        {
            return m_Spec != nullptr ? m_Spec->DisplayName : "";
        }

#pragma warning(push)
#pragma warning(disable: 4716) // Virtual evaluator returns extended ST(0).
        float DACOM_API WrapEvaluate(int a, int b) override
        {
            // 2f810: signed remainder, then one float store of remainder / B.
            const int remainder = a % b;
            const float normalized = (float)(remainder / (double)b);
            return Evaluate(normalized);
        }
#pragma warning(pop)

        // 2f370/2f840/2f970/2fac0 share ID-map -> persistent list
        // synchronization and the exact 30d20 sort. Hermite derived records
        // are rebuilt separately in signed ID order, with tangents after
        // EACH insertion (2fb56..2fb96), not once after the entire map.
        void DACOM_API Rebuild() override
        {
            ParamEvaluationList::iterator key = m_EvaluationKeys.begin();
            for (ParamKeyMap::const_iterator mapped = m_KeysOwner.Items.begin();
                 mapped != m_KeysOwner.Items.end(); ++mapped)
            {
                *key = *mapped->second;
                ++key;
            }
            SortEvaluationList(m_EvaluationKeys);
            if (m_Spec != nullptr && m_Spec->ClampNonNegative)
                ClampNonNegative();
            if (m_Spec == nullptr || m_Spec->Eval != EVAL_HERMITE)
                return;

            // 2fb0a..2fb42 erases the vector range, retaining its capacity.
            m_KnotCount = 0;
            for (ParamKeyMap::const_iterator mapped = m_KeysOwner.Items.begin();
                 mapped != m_KeysOwner.Items.end(); ++mapped)
            {
                const ParamKey* key = mapped->second;
                HermiteKnot record;
                // Packed as raw DWORDs, as retail (2fb62..2fb87); tangent construction's x87
                // loads belong to 33df0, not this temporary-record assembly.
                BitCopy(record.Value, key->Value);
                BitCopy(record.t, key->t);
                BitCopy(record.MIn, key->TangentIn);
                BitCopy(record.MOut, key->TangentOut);
                InsertDerivedRecord(record);
                ApplyHermiteTangents(m_Knots, m_KnotCount, m_Spec->HermiteMode);
            }
        }

        void* DACOM_API Slot14Dtor(unsigned char deleteFlag) override
        {
            // 330e0 always runs the destructor; only bit0 releases storage.
            void* result = this;
            this->~CParamCurve();
            if ((deleteFlag & 1) != 0)
                ::operator delete(result);
            return result;
        }

        int DACOM_API Slot15PersistStub(void* /*Unused*/) override { return 0; }
        int DACOM_API Slot16PersistStub(void* /*Unused*/) override { return 0; }

    private:
        // FUN_06f302b0: insert one 16-byte derived Hermite record into the
        // sorted contiguous array. Retail inserts before equal T values,
        // grows 0→1, 1→2, then doubles, and shifts the suffix in place.
        int InsertDerivedRecord(const HermiteKnot& record)
        {
            int insertAt = 0;
            while (insertAt < m_KnotCount)
            {
                // Less or equal breaks; greater and unordered advance.
                if (record.t <= m_Knots[insertAt].t)
                    break;
                insertAt = insertAt + 1;
            }

            const unsigned int available = (unsigned int)m_KnotCapacity -
                                           (unsigned int)m_KnotCount;
            if (available < 1)
            {
                const unsigned int countBits = m_Knots == nullptr ? 0 : (unsigned int)m_KnotCount;
                const unsigned int growth = countBits <= 1 ? 1 : countBits;
                const unsigned int newCapacityBits = countBits + growth;
                int newCapacity;
                newCapacity = (int)newCapacityBits;
                // 3033f..3034e: signed-negative -> zero, then wrapping SHL4.
                const unsigned int allocationBytes = (newCapacity < 0 ? 0 : newCapacityBits) << 4;
                std::unique_ptr<HermiteKnot, ParamHermiteDeleter> grown(
                    static_cast<HermiteKnot*>(::operator new(allocationBytes)));
                HermiteKnot* newKnots = grown.get();
                for (int index = 0; index < insertAt; ++index)
                    ConstructHermiteRecord(&newKnots[index], &m_Knots[index]);
                ConstructHermiteRecord(&newKnots[insertAt], &record);
                for (int index = insertAt; index < m_KnotCount; ++index)
                    ConstructHermiteRecord(&newKnots[index + 1], &m_Knots[index]);

                // Old records have no dtor (31600); delete old storage before
                // publishing capacity/begin/end, as in 303be..303e7.
                m_KnotsOwner = std::move(grown);
                m_KnotCapacity = newCapacity;
                m_Knots = newKnots;
            }
            else if (insertAt == m_KnotCount)
            {
                // Empty suffix: 31a60 does nothing; 31aa0 constructs one.
                ConstructHermiteRecord(&m_Knots[m_KnotCount], &record);
            }
            else
            {
                // Nonempty suffix: construct last, raw-assign backward, then
                // raw-assign the insertion slot. Constructors can quiet SNaNs.
                ConstructHermiteRecord(&m_Knots[m_KnotCount], &m_Knots[m_KnotCount - 1]);
                for (int index = m_KnotCount - 1; index > insertAt; --index)
                    AssignHermiteRecord(&m_Knots[index], &m_Knots[index - 1]);
                AssignHermiteRecord(&m_Knots[insertAt], &record);
            }

            const unsigned int countAfterBits = (unsigned int)m_KnotCount + 1;
            m_KnotCount = (int)countAfterBits;
            return insertAt + 1;
        }

        void InsertDefaultKeys()
        {
            ParamKey* first = new ParamKey;
            first->t = 0.0f;
            first->Value = 0.0f;
            first->TangentIn = 0.0f;
            first->TangentOut = 0.0f;
            ParamKey* second = new ParamKey;
            second->t = 1.0f;
            second->Value = 1.0f;
            second->TangentIn = 0.0f;
            second->TangentOut = 0.0f;
            first->ID = 0;
            second->ID = 1;
            m_EvaluationKeys.push_back(*first);
            m_EvaluationKeys.push_back(*second);
            m_KeysOwner.Items[0] = first;
            m_KeysOwner.Items[1] = second;
        }

        ParamKey* FindKeyByID(int id) const
        {
            ParamKeyMap::const_iterator key = m_KeysOwner.Items.find(id);
            return key == m_KeysOwner.Items.end() ? nullptr : key->second;
        }

        void ClampNonNegative()
        {
            // 2f8a0..2f901 / 2f9d0..2fa31: list time order; a strict
            // decrease writes BOTH evaluation value and the ID-map payload.
            float tracker = 0.0f;
            ParamEvaluationList::iterator key = m_EvaluationKeys.begin();
            while (key != m_EvaluationKeys.end())
            {
                if (ParamStrictLess(&key->Value, &tracker))
                {
                    key->Value = tracker;
                    ParamKey* payload = FindKeyByID(key->ID);
                    if (payload != nullptr)
                        payload->Value = tracker;
                }
                tracker = key->Value;
                ++key;
            }
        }

        void __thiscall EvaluateExtended(const float* t, ThornExtendedProgress* output) const
        {
            if (m_Spec != nullptr && m_Spec->Eval == EVAL_HERMITE)
            {
                EvaluateHermite(t, output);
                return;
            }
            if (m_Spec != nullptr && m_Spec->Eval == EVAL_LERP)
            {
                EvaluateLerp(t, output);
                return;
            }

            // 2f220: TEST AH,41/JZ breaks only for keyT > T. If that
            // branch is not taken, TEST AH,44/JNP returns this node's value
            // for ordered equality. Unordered continues the live list walk.
            ParamEvaluationList::const_iterator key = m_EvaluationKeys.begin();
            ParamEvaluationList::const_iterator previous = m_EvaluationKeys.end();
            while (key != m_EvaluationKeys.end())
            {
                if (key->t > *t)
                {
                    if (previous == m_EvaluationKeys.end())
                        break;
                    EvaluateCatmull(previous, key, t, output);
                    return;
                }
                if (key->t == *t)
                {
                    StoreParamFloat(output, &key->Value);
                    return;
                }
                previous = key;
                ++key;
            }
            const float zero = 0.0f;
            StoreParamFloat(output, &zero);
        }

        void EvaluateLerp(const float* t, ThornExtendedProgress* output) const
        {
            // 2f920 TEST AH,41/JZ finds FIRST STRICTGREATER key. Equal and
            // unordered continue; therefore even T==last returns zero.
            ParamEvaluationList::const_iterator key = m_EvaluationKeys.begin();
            ParamEvaluationList::const_iterator previous = m_EvaluationKeys.end();
            while (key != m_EvaluationKeys.end())
            {
                if (key->t > *t)
                {
                    if (previous == m_EvaluationKeys.end())
                        break;
                    const ParamKey* left = &*previous;
                    const ParamKey* right = &*key;
                    ParamLerp(left, right, t, output);
                    return;
                }
                previous = key;
                ++key;
            }
            const float zero = 0.0f;
            StoreParamFloat(output, &zero);
        }

        void EvaluateCatmull(ParamEvaluationList::const_iterator left,
                             ParamEvaluationList::const_iterator right, const float* t,
                             ThornExtendedProgress* output) const
        {
            const float* t0 = &left->t;
            const float* t1 = &right->t;
            // 2f266..2f285: unrounded differences and quotient, one float store.
            const float u = (*t - *t0) / (*t1 - *t0);
            const float* p0 = nullptr;
            const float* p3 = nullptr;
            ParamEvaluationList::const_iterator outside = left;
            if (outside != m_EvaluationKeys.begin())
            {
                --outside;
                p0 = &outside->Value;
            }
            outside = right;
            ++outside;
            if (outside != m_EvaluationKeys.end())
                p3 = &outside->Value;
            const float* p1 = &left->Value;
            const float* p2 = &right->Value;
            CatmullRom1D(p0, p1, p2, p3, u, output);
        }

        void EvaluateHermite(const float* t, ThornExtendedProgress* output) const
        {
            const HermiteKnot* begin = m_Knots;
            const int count = m_KnotCount;
            HermiteEvaluate(begin, count, t, output);
        }

        unsigned long m_RefCount;
        const CurveSpec* m_Spec;
        // Base2f090 destroys ID payloads/map before its evaluation list.
        // Declaration order also constructs the list before ID storage.
        ParamEvaluationList m_EvaluationKeys;
        ParamKeyStorage m_KeysOwner;
        HermiteKnot* m_Knots;
        std::unique_ptr<HermiteKnot, ParamHermiteDeleter> m_KnotsOwner;
        int m_KnotCount;
        int m_KnotCapacity;
        int m_NextID;
    };

    IDAComponent* CreateParamCurveObject(const char* factoryName, bool deadSecondLinear)
    {
        const CurveSpec* spec = SpecFor(factoryName, deadSecondLinear);
        if (spec == nullptr)
            return nullptr;
        CParamCurve* object = new (std::nothrow) CParamCurve(spec);
        if (object == nullptr)
            return nullptr;
        return static_cast<IParamCurve*>(object);
    }
} // namespace

IDAComponent* ThornCreateParamCurve(const char* factoryName, bool deadSecondLinear)
{
    return CreateParamCurveObject(factoryName, deadSecondLinear);
}
