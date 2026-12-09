// The keyed ramps: single-value and colour ramps with their key container, the nested ramps,
// the animated single, and the IAnimatedTransform composer. Each retail vtable has its own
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
    // GetKeyFactoryName on the flat ramps (06209130 single, 062097b0 colour): a flat ramp
    // has no key objects to create.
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

    // The key container every ramp embeds at +8: {vptr, Data (+4), ?, LastIndex (+0xC,
    // count - 1, -1 when empty), Capacity (+0x10)} over 8-byte {float Time; ValueType} keys.
    // Value moves only; children are AddRef'd / Released by the owning ramp.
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

        // Insertion point of AddKey (06208c90, 062098e0, 06209310, 06207650, 06207e00,
        // 06206ea0): the first key whose time is greater than Time. Equal and unordered
        // keep scanning, so a new key lands after keys of the same time.
        int UpperBound(float time) const
        {
            int index = 0;
            while (index <= m_LastIndex && !(time < m_Data[index].Time))
                ++index;
            return index;
        }

        // The append / insert helpers (FUN_0620c300 / FUN_0620c420 and their per-type
        // twins): grow when full, shift up, store, bump LastIndex.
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

        // RemoveKey's memmove of the tail (06208d80 and twins), then LastIndex - 1.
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

        // Reset's container half: resize to 0 (LastIndex = -1), then, when Capacity is
        // non-zero, free Data and zero Data and Capacity (06208c50 and twins).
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

        // SetKeyTime's reorder, one algorithm in all five classes (06208e40, 062094c0,
        // 062078c0, 06208130, 06207110). Returns the key's new index.
        //   Only NewTime > Old (ordered) goes forward; equal and unordered leave the array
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
        // FUN_0620c300's growth: when Count + 1 exceeds Capacity, the new capacity is
        // Count + max(1, ftol(Count * 0.1f)) (DAT_0624bdc0, multiplied on the x87 stack),
        // and the old buffer (Capacity keys) is copied over and freed (FUN_0620c3d0).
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

    // FxRampSingle (vtable 0x0624bbf0). Constructed by FUN_06229eb0 / FUN_062446c0 and
    // inline in FUN_06208bc0: Mode 4, empty keys, RefCount 1; InvSpan, the cached segment
    // and the interpolator are left unset by retail until AddKey / SetMode write them (the
    // port zeroes them). The factory path (06242c90) then calls Initialize.
    class CRampSingle final : public IRampSingle
    {
    public:
        // Returns the x87 ST0 value (53-bit precision control), hence double.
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
        // The tail AddKey / RemoveKey / SetKeyTime share: cached segment 0, InvSpan 0, and
        // with two or more keys InvSpan = 1 / (t1 - t0) unless that span is exactly zero.
        void ResetEvalCache();

        unsigned long m_Mode;          // +0x04
        RampKeyVector<float> m_Keys;  // +0x08
        float m_InvSpan;               // +0x1C
        int m_Cache;                   // +0x20
        InterpolatorFn m_Interpolator;  // +0x24
        unsigned long m_RefCount;      // +0x28
    };

    // FxRampColor (vtable 0x0624bc40): FxRampSingle's layout and search with packed
    // colours (constructed by FUN_06229f00 and inline in FUN_06209240; factory 06242630).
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

        unsigned long m_Mode;                  // +0x04
        RampKeyVector<unsigned long> m_Keys;  // +0x08
        float m_InvSpan;                       // +0x1C
        int m_Cache;                           // +0x20
        InterpolatorFn m_Interpolator;          // +0x24
        unsigned long m_RefCount;              // +0x28
    };

    // FxAnimatedSingle (vtable 0x0624bca0; interface and object layout in AlchemyInternal.h,
    // IFxAnimatedSingle). Every body below is ported from its own slot; the key track's
    // methods (FUN_06246550 .. FUN_062469f0) are Track's, the segment evaluator
    // (FUN_06246950) is a private static.
    class CFXAnimatedSingle final : public IFxAnimatedSingle
    {
    public:
        // Retail's 16-byte key record. The value triple the key slots take and return is
        // {Value, inSlope, outSlope}.
        struct Key
        {
            float Value;     // +0x0
            float Time;      // +0x4
            float InSlope;   // +0x8
            float OutSlope;  // +0xC; the bit pattern 0xFFFFFFFF marks a step (06246987)
        };

        // FUN_06243280's 0x14-byte allocation: +0 LoopType (low nibble: behaviour before
        // the first key, high nibble: after the last), +4 a VC6 std::vector of Key
        // (allocator byte, begin, end, capacity end), held here as a std::vector.
        struct Track
        {
            // The track is the curve's own key store; the curve's slots edit it directly.
            friend class CFXAnimatedSingle;

        private:
            unsigned long m_LoopType;
            std::vector<Key> m_Keys;

        public:
            int InsertKey(const Key& key);                 // 06246780 (thiscall, RET 4)
            int SetKeyTime(int index, float newTime);      // 06246660 (thiscall, RET 8)
            void ComputeSlopes(unsigned long mode);        // 06246550 (thiscall, RET 4)
            double Eval(float time);                       // 062469f0 (thiscall, RET 4)
        };

        // 06209ad0 / 06243390 / 06227cbd (inline): Weight 1.0f, no track, RefCount 1.
        CFXAnimatedSingle();
        // FUN_06242e70 (reached through 06209b10): when a track exists, its key buffer
        // (FUN_06242ea0) and the track itself are freed.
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
        // FUN_06243280: allocate the track on the first AddKey.
        void EnsureTrack();

        static double EvalSegment(const Key* a, const Key* b, float time);    // 06246950

        float m_Weight;              // +0x04
        Track* m_Track;             // +0x08
        unsigned long m_RefCount;    // +0x0C
    };

    // One class template for the two scalar nested ramps (see INestedSingleRamp in
    // AlchemyInternal.h): FxRampSingleRamp (0x0624bb18) and FxAnimatedSingleRamp
    // (0x0624bac8) are the same slot bodies compiled twice over a different child class.
    // Both explicit instantiations live in Ramp.cpp. Object: +4 Mode (every ctor
    // stores 4 -- FUN_06207490, FUN_06210860, FUN_06210900, the factories 062414e0 /
    // 06241900), +8 keys of {float Time; child*}, +0x1C RefCount.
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
        // Release at zero -- FUN_0620cf20 / FUN_0620cde0).
        void ReleaseChildren();

        unsigned long m_Mode;              // +0x04
        RampKeyVector<Child*> m_Keys;    // +0x08
        unsigned long m_RefCount;          // +0x1C
    };

    struct RampSingleRampTraits
    {
        typedef IRampSingleRamp CInterface;
        typedef IRampSingle CChild;
        static const char* IID() { return Iids::g_RampSingleRamp; }
        // 06209b40.
        static const char* KeyFactoryName() { return "FxRampSingle"; }
        // Child slot +0x1c.
        static double EvalChild(IRampSingle* child, float time) { return child->Eval(time); }
        // Child slot +0x10.
        static void CopyChild(IRampSingle* dst, IRampSingle* src) { dst->CopyFrom(src); }
    };

    struct AnimatedSingleRampTraits
    {
        typedef IAnimatedSingleRamp CInterface;
        typedef IFxAnimatedSingle CChild;
        static const char* IID() { return Iids::g_AnimatedSingleRamp; }
        // 06209b60.
        static const char* KeyFactoryName() { return "FxAnimatedSingle"; }
        // Child slot +0x28.
        static double EvalChild(IFxAnimatedSingle* child, float time) { return child->Eval(time); }
        // Child slot +0x10.
        static void CopyChild(IFxAnimatedSingle* dst, IFxAnimatedSingle* src) { dst->CopyFrom(src); }
    };

    typedef CNestedSingleRamp<RampSingleRampTraits> CRampSingleRamp;
    typedef CNestedSingleRamp<AnimatedSingleRampTraits> CAnimatedSingleRamp;
    extern template class CNestedSingleRamp<RampSingleRampTraits>;
    extern template class CNestedSingleRamp<AnimatedSingleRampTraits>;

    // FxRampColorRamp (vtable 0x0624bb68): the FxRampSingleRamp layout over IRampColor*
    // children (ctor FUN_062108b0 / factory 062416f0: Mode 4, RefCount 1).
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

        unsigned long m_Mode;                  // +0x04
        RampKeyVector<IRampColor*> m_Keys;    // +0x08
        unsigned long m_RefCount;              // +0x1C
    };

    // The nested ramps' CreateKeyValue tail (06207be0, 06208450, 06207430): DACOM_Acquire()
    // then ICOManager +0x0C CreateInstance({8, Name}, Out); its result is returned as-is.
    Genresult CreateRampKeyValue(const char* name, IDAComponent** out);

    // The descriptor / property builders' one-key ramp helpers (FUN_06208bc0,
    // FUN_06209240, FUN_06210900). Each hands its construction reference to *Out, as
    // retail does.
    void MakeRampSingle(float value, IRampSingle** out);
    void MakeRampColor(const float* rgb, IRampColor** out);
    void MakeAnimatedSingleRamp(float weight, INestedSingleRamp** out);
    // The one-key nested scalar ramp every descriptor builder repeats inline (e.g. at
    // 062324a3).
    void MakeRampSingleRamp(float value, INestedSingleRamp** out);
    // The colour twin (e.g. at 06232408).
    void MakeRampColorRamp(const float* rgb, IRampColorRamp** out);

    // CFXAnimatedTransform (vtable 0x0624bbb8; interface in AlchemyInternal.h): composes an
    // animated Translate(3)+Rotate(3)+Scale(3) from 9 fixed per-channel
    // FxAnimatedSingleRamp children.
    class CFXAnimatedTransform final : public IAnimatedTransform
    {
    public:
        // FUN_06208620 -> FUN_062434c0, then vtable 0x0624bbb8 and RefCount (+0x30) = 1.
        CFXAnimatedTransform();

        // FUN_0620d310 -> 06246194: children 8..0, Release then clear each slot.
        // The remaining earlier children also unwind through 062461fc/06246214.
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

        // +0xC FUN_062436a0: rebuilds every channel to a single default key and sets
        // ChannelFlags = 0x1FF.
        Genresult DACOM_API Reset() override;

        // +0x10 LAB_06243770.
        Genresult DACOM_API CopyFrom(IAnimatedTransform* other) override;

        // +0x14 LAB_06243830.
        Genresult DACOM_API GetChild(unsigned long index, IDAComponent** out) override;

        // +0x18 FUN_06243850.
        Genresult DACOM_API UpdateChannelFlags() override;

        // +0x1C LAB_062439b0.
        Genresult DACOM_API GetChannelFlags(unsigned long* out) override
        {
            *out = m_ChannelFlags;
            return GR_OK;
        }

        // +0x20 LAB_062439d0.
        unsigned char DACOM_API IsIdentity() override
        {
            return m_ChannelFlags == CHANNEL_ALL_IDENTITY ? 1 : 0;
        }

        // +0x24 LAB_062439f0: packs 3 nibbles, no masking on write (matches
        // retail -- a caller value >0xF bleeds into the adjacent nibble).
        Genresult DACOM_API SetPackedModes(unsigned long a, unsigned long b,
                                           unsigned long c) override
        {
            m_PackedModes = (((a << 4) | b) << 4) | c;
            return GR_OK;
        }

        // +0x28 LAB_06243a20: unpacks the same 3 nibbles (top/mid/low),
        // masked 0xF on read; no null tests.
        Genresult DACOM_API GetPackedModes(unsigned long* a, unsigned long* b,
                                           unsigned long* c) override
        {
            *a = (m_PackedModes >> 8) & 0xF;
            *b = (m_PackedModes >> 4) & 0xF;
            *c = m_PackedModes & 0xF;
            return GR_OK;
        }

        // +0x2C LAB_06243a60.
        void DACOM_API Evaluate(float timeA, float timeB, Transform* out) override;

        // +0x30 LAB_06243690: returns 0, no side effect.
        Genresult DACOM_API Slot0x30(unsigned long /*Arg*/) override { return GR_OK; }

    private:
        static const unsigned long CHANNEL_COUNT = 9;
        // Translate X/Y/Z, Rotate X/Y/Z (degrees), Scale X/Y/Z: DAT_062575e8.
        static const float s_ChannelDefaults[CHANNEL_COUNT];

        // FUN_06243c50 (thiscall on the 3x3 block of Out12): the rotation from three
        // angles in degrees (Evaluate passes child 3, child 5, child 4).
        static void BuildEulerRotation3X3(float* out9, const float& angleA,
                                         const float& angleB, const float& angleC);

        // Retail keeps RefCount at +0x30, after the children; the order here is the
        // port's own (no raw offset reaches this object).
        unsigned long m_RefCount;
        unsigned long m_PackedModes;              // +0x04
        unsigned long m_ChannelFlags;             // +0x08
        CAnimatedSingleRamp* m_Children[CHANNEL_COUNT]; // +0x0C
    };

} // namespace AlchemyImpl
