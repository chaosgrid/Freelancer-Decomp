// The keyed ramps: single-value and colour ramps with their key container, the nested ramps,
// the animated single, and the IAnimatedTransform composer. Each original class has its own
// class here.
//
// The five retail classes and their interfaces are described under "Keyed ramps" in
// AlchemyInternal.h.
//
// Retail: alchemy.dll.

#pragma once

#include "AlchemyInternal.h"

#include <vector>

namespace AlchemyImpl
{
    // GetKeyFactoryName on the flat ramps (single and colour): a flat ramp has no key
    // objects to create.
    static const Genresult RAMP_NO_KEY_FACTORY = (Genresult)0xFFFFFFF9;

    // The ramp interpolation mode (SetMode / GetMode, and CFXAnimatedSingle::ComputeSlopes):
    // the weight between two keys is U (linear), U*U (ease-in), 1-(1-U)^2 (ease-out) or
    // U*U*(3-2U) (ease-in-out); modes 5 / 6 pick ease-in when the value falls / rises
    // across the segment and ease-out otherwise. The nested ramps blend any other mode
    // linearly.
    enum RampMode : unsigned long
    {
        RAMP_MODE_STEP = 0,
        RAMP_MODE_LINEAR = 1,
        RAMP_MODE_EASE_IN = 2,
        RAMP_MODE_EASE_OUT = 3,
        RAMP_MODE_EASE_IN_OUT = 4,
        RAMP_MODE_EASE_IN_WHEN_FALLING = 5,
        RAMP_MODE_EASE_IN_WHEN_RISING = 6,
    };

    // The key container every ramp embeds: m_Data, m_LastIndex (count - 1, -1 when empty)
    // and m_Capacity over {float Time; ValueType} keys. Value moves only; children are AddRef'd / Released by the owning ramp.
    template <typename ValueType>
    class RampKeyVector
    {
    public:
        struct Key
        {
            float Time;
            ValueType Value;
        };

        RampKeyVector() : m_Data(nullptr), m_LastIndex(-1), m_Capacity(0)
        {
        }

        ~RampKeyVector()
        {
            delete[] m_Data;
        }

        int Count() const
        {
            return m_LastIndex + 1;
        }

        int LastIndex() const
        {
            return m_LastIndex;
        }

        Key& At(int index)
        {
            return m_Data[index];
        }

        // Insertion point of every AddKey: the first key whose time is greater than time.
        // Equal and unordered keep scanning, so a new key lands after keys of the same time.
        int UpperBound(float time) const
        {
            int index = 0;
            while (index <= m_LastIndex && !(time < m_Data[index].Time))
                ++index;
            return index;
        }

        // Grow when full, shift up, store, bump m_LastIndex.
        void InsertAt(int index, float time, ValueType value)
        {
            Grow();
            int slot = m_LastIndex + 1;
            while (slot > index)
            {
                m_Data[slot] = m_Data[slot - 1];
                --slot;
            }
            m_Data[index].Time = time;
            m_Data[index].Value = value;
            ++m_LastIndex;
        }

        // RemoveKey's move of the tail, then m_LastIndex - 1.
        void EraseAt(int index)
        {
            int slot = index;
            while (slot < m_LastIndex)
            {
                m_Data[slot] = m_Data[slot + 1];
                ++slot;
            }
            --m_LastIndex;
        }

        // Reset's container half: resize to 0 (m_LastIndex = -1), then, when m_Capacity is
        // non-zero, free m_Data and zero m_Data and m_Capacity.
        void Free()
        {
            m_LastIndex = -1;
            if (m_Capacity != 0)
            {
                delete[] m_Data;
                m_Data = nullptr;
                m_Capacity = 0;
            }
        }

        // SetKeyTime's reorder, one algorithm in all five classes. Returns the key's new
        // index.
        //   Only newTime > oldTime (ordered) goes forward; equal and unordered leave the array
        //   untouched. A neighbour test that is unordered moves the key. A moved key lands
        //   after equal times going forward, before them going backward. The insert never
        //   grows.
        int Reposition(int index, float newTime)
        {
            const float oldTime = m_Data[index].Time;
            int newIndex = index;
            if (newTime > oldTime)
            {
                if (index == m_LastIndex || newTime <= m_Data[index + 1].Time)
                {
                    m_Data[index].Time = newTime;
                    return newIndex;
                }
                int scan = index + 1;
                while (scan <= m_LastIndex && !(newTime < m_Data[scan].Time))
                {
                    ++newIndex;
                    ++scan;
                }
            }
            else
            {
                if (!(newTime < oldTime))
                    return newIndex;
                if (index == 0 || newTime >= m_Data[index - 1].Time)
                {
                    m_Data[index].Time = newTime;
                    return newIndex;
                }
                int scan = index - 1;
                while (scan >= 0 && !(newTime > m_Data[scan].Time))
                {
                    --newIndex;
                    --scan;
                }
            }
            const ValueType moved = m_Data[index].Value;
            EraseAt(index);
            InsertAt(newIndex, newTime, moved);
            return newIndex;
        }

    private:
        // When count + 1 exceeds m_Capacity, the new capacity is
        // count + max(1, ftol(count * 0.1f)) (multiplied on the x87 stack), and the old
        // buffer (m_Capacity keys) is copied over and freed.
        void Grow()
        {
            const int currentCount = m_LastIndex + 1;
            if (currentCount + 1 <= m_Capacity)
                return;
            const double scaled = (double)currentCount * (double)0.1f;
            int step = (int)(long long)scaled;
            if (step <= 1)
                step = 1;
            const int newCapacity = currentCount + step;
            if (newCapacity == m_Capacity)
                return;
            Key* newData = new Key[newCapacity];
            if (m_Data != nullptr)
            {
                int slot = 0;
                while (slot < m_Capacity)
                {
                    newData[slot] = m_Data[slot];
                    ++slot;
                }
                delete[] m_Data;
            }
            m_Data = newData;
            m_Capacity = newCapacity;
        }

        Key* m_Data;
        int m_LastIndex;
        int m_Capacity;
    };

    // A keyed single-value ramp. It starts with mode RAMP_MODE_EASE_IN_OUT, no keys and one
    // reference; the original leaves m_InvSpan, the cached segment and the interpolator
    // unset until AddKey / SetMode write them, here they start at zero. The factory then
    // calls Initialize.
    // Retail: alchemy.dll, class FxRampSingle.
    class CRampSingle final : public IRampSingle
    {
    public:
        // Returns the unrounded x87 value (53-bit precision control), hence double.
        typedef double (*InterpolatorFn)(float a, float b, float t);

        CRampSingle();

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override;
        unsigned long DACOM_API Release() override;

        Genresult DACOM_API Reset() override;
        Genresult DACOM_API CopyFrom(IRampSingle* other) override;
        int DACOM_API AddKey(float time, const float* value) override;
        Genresult DACOM_API RemoveKey(int index) override;
        double DACOM_API Eval(float time) override;
        Genresult DACOM_API GetKeyTime(int index, float* out) override;
        Genresult DACOM_API GetKeyValue(int index, float* out) override;
        Genresult DACOM_API SetKeyTime(int index, float time, int* outNewIndex) override;
        Genresult DACOM_API SetKeyValue(int index, const float* value) override;
        unsigned long DACOM_API GetMode() override;
        Genresult DACOM_API SetMode(unsigned long mode) override;
        int DACOM_API GetKeyCount() override;
        Genresult DACOM_API GetKeyFactoryName(const char** out) override;
        Genresult DACOM_API Initialize(ComponentDesc* desc) override;

    private:
        // The tail AddKey / RemoveKey / SetKeyTime share: m_Cache 0, m_InvSpan 0, and with
        // two or more keys m_InvSpan = 1 / (t1 - t0) unless that span is exactly zero.
        void ResetEvalCache();

        unsigned long m_Mode;
        RampKeyVector<float> m_Keys;
        float m_InvSpan;
        int m_Cache;
        InterpolatorFn m_Interpolator;
        unsigned long m_RefCount;
    };

    // CRampSingle's layout and search over packed colours.
    // Retail: alchemy.dll, class FxRampColor.
    class CRampColor final : public IRampColor
    {
    public:
        typedef unsigned long (*InterpolatorFn)(unsigned long a, unsigned long b, float t);

        CRampColor();

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override;
        unsigned long DACOM_API Release() override;

        Genresult DACOM_API Reset() override;
        Genresult DACOM_API CopyFrom(IRampColor* other) override;
        int DACOM_API AddKey(float time, const float* rgb) override;
        Genresult DACOM_API RemoveKey(int index) override;
        float* DACOM_API EvalRGB(float* out, float time) override;
        unsigned long DACOM_API EvalPacked(float time) override;
        Genresult DACOM_API GetKeyTime(int index, float* out) override;
        Genresult DACOM_API GetKeyRGB(int index, float* out) override;
        Genresult DACOM_API SetKeyTime(int index, float time, int* outNewIndex) override;
        Genresult DACOM_API SetKeyRGB(int index, const float* rgb) override;
        unsigned long DACOM_API GetMode() override;
        Genresult DACOM_API SetMode(unsigned long mode) override;
        int DACOM_API GetKeyCount() override;
        Genresult DACOM_API GetKeyFactoryName(const char** out) override;
        int DACOM_API AddKeyPacked(float time, const unsigned long* packed) override;
        Genresult DACOM_API GetKeyPacked(int index, unsigned long* out) override;
        Genresult DACOM_API SetKeyPacked(int index, const unsigned long* packed) override;
        Genresult DACOM_API Initialize(ComponentDesc* desc) override;

    private:
        void ResetEvalCache();

        unsigned long m_Mode;
        RampKeyVector<unsigned long> m_Keys;
        float m_InvSpan;
        int m_Cache;
        InterpolatorFn m_Interpolator;
        unsigned long m_RefCount;
    };

    // A Hermite-keyed curve with loop behaviour before and after its keys (interface in
    // AlchemyInternal.h, IFxAnimatedSingle). The key track's methods are Track's; the
    // segment evaluator is a private static.
    // Retail: alchemy.dll, class FxAnimatedSingle.
    class CFXAnimatedSingle final : public IFxAnimatedSingle
    {
    public:
        // Retail's 16-byte key record. The value triple the key slots take and return is
        // {Value, InSlope, OutSlope}.
        struct Key
        {
            float Value;
            float Time;
            float InSlope;
            float OutSlope;  // all bits set marks a step
        };

        // The key track, allocated on the first AddKey: m_LoopType (low nibble: behaviour
        // before the first key, high nibble: after the last) and the keys.
        struct Track
        {
            // The track is the curve's own key store; the curve's slots edit it directly.
            friend class CFXAnimatedSingle;

        private:
            unsigned long m_LoopType;
            std::vector<Key> m_Keys;

        public:
            int InsertKey(const Key& key);
            int SetKeyTime(int index, float newTime);
            void ComputeSlopes(unsigned long mode);
            double Eval(float time);
        };

        // Weight 1.0f, no track, one reference.
        CFXAnimatedSingle();
        // When a track exists, its keys and the track itself are freed.
        ~CFXAnimatedSingle();

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override;
        unsigned long DACOM_API Release() override;

        Genresult DACOM_API Reset() override;
        Genresult DACOM_API CopyFrom(IFxAnimatedSingle* other) override;
        int DACOM_API GetKeyCount() override;
        Genresult DACOM_API SetWeight(float weight) override;
        Genresult DACOM_API GetWeight(float* out) override;
        int DACOM_API AddKey(float time, const float* value) override;
        Genresult DACOM_API RemoveKey(int index) override;
        double DACOM_API Eval(float time) override;
        Genresult DACOM_API GetKeyTime(int index, float* out) override;
        Genresult DACOM_API GetKeyValue(int index, float* out) override;
        Genresult DACOM_API SetKeyTime(int index, float time, int* outNewIndex) override;
        Genresult DACOM_API SetKeyValue(int index, const float* value) override;
        Genresult DACOM_API SetLoopType(unsigned long loopType) override;
        Genresult DACOM_API GetLoopType(unsigned long* out) override;
        Genresult DACOM_API ComputeSlopes(unsigned long mode) override;
        Genresult DACOM_API Initialize(ComponentDesc* desc) override;

    private:
        // Allocate the track on the first AddKey.
        void EnsureTrack();

        static double EvalSegment(const Key* a, const Key* b, float time);

        float m_Weight;
        Track* m_Track;
        unsigned long m_RefCount;
    };

    // One class template for the two scalar nested ramps (see INestedSingleRamp in
    // AlchemyInternal.h): FxRampSingleRamp and FxAnimatedSingleRamp are the same bodies
    // compiled twice over a different child class. Both explicit instantiations live in
    // Ramp.cpp. Every constructor sets mode RAMP_MODE_EASE_IN_OUT; the keys are
    // {float Time; child*}.
    template <typename TraitsType>
    class CNestedSingleRamp final : public TraitsType::CInterface
    {
    public:
        typedef typename TraitsType::CChild Child;

        CNestedSingleRamp();
        ~CNestedSingleRamp();

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override;
        unsigned long DACOM_API Release() override;

        Genresult DACOM_API Reset() override;
        Genresult DACOM_API CopyFrom(INestedSingleRamp* other) override;
        int DACOM_API AddKey(float time, IDAComponent* child) override;
        Genresult DACOM_API RemoveKey(int index) override;
        double DACOM_API Eval(float outerTime, float innerTime) override;
        Genresult DACOM_API GetKeyTime(int index, float* out) override;
        Genresult DACOM_API GetKeyValue(int index, IDAComponent** out) override;
        Genresult DACOM_API SetKeyTime(int index, float time, int* outNewIndex) override;
        Genresult DACOM_API SetKeyValue(int index, IDAComponent* child) override;
        unsigned long DACOM_API GetMode() override;
        Genresult DACOM_API SetMode(unsigned long mode) override;
        int DACOM_API GetKeyCount() override;
        Genresult DACOM_API GetKeyFactoryName(const char** out) override;
        Genresult DACOM_API Initialize(ComponentDesc* desc) override;
        Genresult DACOM_API CreateKeyValue(IDAComponent** out) override;

    private:
        // Release every stored child (the resize-to-0 half of Reset, and the teardown of
        // Release at zero).
        void ReleaseChildren();

        unsigned long m_Mode;
        RampKeyVector<Child*> m_Keys;
        unsigned long m_RefCount;
    };

    struct RampSingleRampTraits
    {
        typedef IRampSingleRamp CInterface;
        typedef IRampSingle CChild;
        static const char* IID() { return Iids::g_RampSingleRamp; }
        static const char* KeyFactoryName() { return "FxRampSingle"; }
        static double EvalChild(IRampSingle* child, float time) { return child->Eval(time); }
        static void CopyChild(IRampSingle* dst, IRampSingle* src) { dst->CopyFrom(src); }
    };

    struct AnimatedSingleRampTraits
    {
        typedef IAnimatedSingleRamp CInterface;
        typedef IFxAnimatedSingle CChild;
        static const char* IID() { return Iids::g_AnimatedSingleRamp; }
        static const char* KeyFactoryName() { return "FxAnimatedSingle"; }
        static double EvalChild(IFxAnimatedSingle* child, float time) { return child->Eval(time); }
        static void CopyChild(IFxAnimatedSingle* dst, IFxAnimatedSingle* src) { dst->CopyFrom(src); }
    };

    typedef CNestedSingleRamp<RampSingleRampTraits> CRampSingleRamp;
    typedef CNestedSingleRamp<AnimatedSingleRampTraits> CAnimatedSingleRamp;
    extern template class CNestedSingleRamp<RampSingleRampTraits>;
    extern template class CNestedSingleRamp<AnimatedSingleRampTraits>;

    // The CRampSingleRamp layout over IRampColor children.
    // Retail: alchemy.dll, class FxRampColorRamp.
    class CRampColorRamp final : public IRampColorRamp
    {
    public:
        CRampColorRamp();
        ~CRampColorRamp();

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override;
        unsigned long DACOM_API Release() override;

        Genresult DACOM_API Reset() override;
        Genresult DACOM_API CopyFrom(IRampColorRamp* other) override;
        int DACOM_API AddKey(float time, IRampColor* child) override;
        Genresult DACOM_API RemoveKey(int index) override;
        float* DACOM_API EvalRGB(float* out, float outerTime, float innerTime) override;
        unsigned long DACOM_API EvalPacked(float outerTime, float innerTime) override;
        Genresult DACOM_API GetKeyTime(int index, float* out) override;
        Genresult DACOM_API GetKeyValue(int index, IRampColor** out) override;
        Genresult DACOM_API SetKeyTime(int index, float time, int* outNewIndex) override;
        Genresult DACOM_API SetKeyValue(int index, IRampColor* child) override;
        unsigned long DACOM_API GetMode() override;
        Genresult DACOM_API SetMode(unsigned long mode) override;
        int DACOM_API GetKeyCount() override;
        Genresult DACOM_API GetKeyFactoryName(const char** out) override;
        Genresult DACOM_API Initialize(ComponentDesc* desc) override;
        Genresult DACOM_API CreateKeyValue(IDAComponent** out) override;

    private:
        void ReleaseChildren();

        unsigned long m_Mode;
        RampKeyVector<IRampColor*> m_Keys;
        unsigned long m_RefCount;
    };

    // The nested ramps' CreateKeyValue tail: DACOM_Acquire() then
    // ICOManager::CreateInstance({8, name}, out); its result is returned as is.
    Genresult CreateRampKeyValue(const char* name, IDAComponent** out);

    // The descriptor / property builders' one-key ramp helpers. Each hands its
    // construction reference to *out, as the original does.
    void MakeRampSingle(float value, IRampSingle** out);
    void MakeRampColor(const float* rgb, IRampColor** out);
    void MakeAnimatedSingleRamp(float weight, INestedSingleRamp** out);
    // The one-key nested scalar ramp every descriptor builder repeats inline.
    void MakeRampSingleRamp(float value, INestedSingleRamp** out);
    // The colour twin.
    void MakeRampColorRamp(const float* rgb, IRampColorRamp** out);

    // Composes an animated Translate(3)+Rotate(3)+Scale(3) from 9 fixed per-channel
    // CAnimatedSingleRamp children (interface in AlchemyInternal.h).
    class CFXAnimatedTransform final : public IAnimatedTransform
    {
    public:
        CFXAnimatedTransform();

        // Children 8..0, Release then clear each slot; if a Release throws, the remaining
        // earlier children are still released.
        ~CFXAnimatedTransform() noexcept(false)
        {
            struct ChildCleanup
            {
                CAnimatedSingleRamp** Children;
                unsigned long Remaining;

                ~ChildCleanup() noexcept(false) { ReleaseRemaining(); }

                void ReleaseRemaining()
                {
                    while (Remaining != 0)
                    {
                        --Remaining;
                        CAnimatedSingleRamp*& child = Children[Remaining];
                        if (child != nullptr)
                        {
                            child->Release();
                            child = nullptr;
                        }
                    }
                }
            };

            ChildCleanup cleanup = {m_Children, CHANNEL_COUNT};
            cleanup.ReleaseRemaining();
        }

        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override { return ++m_RefCount; }
        unsigned long DACOM_API Release() override;

        // Rebuilds every channel to a single default key and sets
        // m_ChannelFlags = CHANNEL_ALL_IDENTITY.
        Genresult DACOM_API Reset() override;

        Genresult DACOM_API CopyFrom(IAnimatedTransform* other) override;

        Genresult DACOM_API GetChild(unsigned long index, IDAComponent** out) override;

        Genresult DACOM_API UpdateChannelFlags() override;

        Genresult DACOM_API GetChannelFlags(unsigned long* out) override
        {
            *out = m_ChannelFlags;
            return GR_OK;
        }

        unsigned char DACOM_API IsIdentity() override
        {
            return m_ChannelFlags == CHANNEL_ALL_IDENTITY ? 1 : 0;
        }

        // Packs 3 nibbles, no masking on write: as in the original, a caller value above
        // 0xF bleeds into the adjacent nibble.
        Genresult DACOM_API SetPackedModes(unsigned long a, unsigned long b,
                                           unsigned long c) override
        {
            m_PackedModes = (((a << 4) | b) << 4) | c;
            return GR_OK;
        }

        // Unpacks the same 3 nibbles (top/mid/low), masked 0xF on read; no null tests.
        Genresult DACOM_API GetPackedModes(unsigned long* a, unsigned long* b,
                                           unsigned long* c) override
        {
            *a = (m_PackedModes >> 8) & 0xF;
            *b = (m_PackedModes >> 4) & 0xF;
            *c = m_PackedModes & 0xF;
            return GR_OK;
        }

        void DACOM_API Evaluate(float timeA, float timeB, Transform* out) override;

        // Returns GR_OK, no side effect.
        Genresult DACOM_API Slot0x30(unsigned long /*Arg*/) override { return GR_OK; }

    private:
        static const unsigned long CHANNEL_COUNT = 9;
        // Translate X/Y/Z, Rotate X/Y/Z (degrees), Scale X/Y/Z.
        static const float s_ChannelDefaults[CHANNEL_COUNT];

        // The rotation into a 3x3 block from three angles in degrees (Evaluate passes
        // child 3, child 5, child 4).
        static void BuildEulerRotation3X3(float* out9, const float& angleA,
                                         const float& angleB, const float& angleC);

        unsigned long m_RefCount;
        unsigned long m_PackedModes;
        unsigned long m_ChannelFlags;
        CAnimatedSingleRamp* m_Children[CHANNEL_COUNT];
    };

} // namespace AlchemyImpl
