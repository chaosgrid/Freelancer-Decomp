// The typed channels: CTypedChannel and its scalar, vector, quaternion and
// position-quaternion forms.
//
// Not standalone: it relies on the factories, inners and constants of EngBaseInternal.h having
// been seen, and is included from there and from AnimationObject.h.
//
// Retail: EngBase.dll, class TypedChannel.

#pragma once

#include "AnimationObject.h"

// Constructors leave unspecified members uninitialized; release the archetype before freeing.
struct CTypedChannel
{
    explicit CTypedChannel(IChannelOwner* newOwner); // FUN_0661ad50
    explicit CTypedChannel(struct CChannelArchetypeObject* newArchetype);    // FUN_0661acf0

    // Base table 066294ac.
    virtual unsigned long Interpolate(float* out, const float* left, const float* right, double alpha); // LAB_0661b820 (+0x00)
    virtual unsigned long BindHeader(const PlayHeader* header);                                       // FUN_0661af30 (+0x04)
    virtual unsigned long Apply(const float* left, const float* right, double alpha);                  // LAB_0661b810 (+0x08)
    virtual unsigned long InterpolatePose(float* out, const float* left, const float* right, double alpha); // LAB_0661b820 (+0x0C)
    virtual unsigned long SetTime(float time);
    virtual unsigned long GetType();
    virtual unsigned long CopySampled(float* out);
    virtual unsigned long BindMap(unsigned long* map, void* bind);                                     // FUN_0661adc0 (+0x1C)
    virtual unsigned long SetOverlayPos(const Vector* pos);
    virtual unsigned long SetOverlayExtra(const Matrix* extra);
    virtual unsigned long AddOverlayPos(const Vector* delta);
    virtual float* GetSampled();
    virtual unsigned long TouchMapped(Vector* outPos, Vector* outSampledPos);
    virtual unsigned long UpdateDeltaRate(float dt);
    virtual unsigned long Step(Vector* out, float dt);

    IChannelOwner* m_Owner;                            // +0x04
    unsigned long m_Kind;                              // +0x08
    unsigned long m_Sink;                              // +0x0C IChannelSink* / callback sink
    unsigned long m_SinkContext;                       // +0x10 sink user context
    unsigned long m_Instance;                          // +0x14 EngineInstance* / 0xFFFFFFFF unbound
    void* m_Bind;                                      // +0x18
    float m_Time;                                      // +0x1C
    // Retail +0x20: header[1] as FUN_0661af30 stores it; bit 1 loop, bit 2 ping-pong.
    unsigned long m_LoopFlags;                         // +0x20
    struct CChannelArchetypeObject* m_Archetype;       // +0x24
    // Signed playback rate: Time advances by Dt * Rate, < 0 plays backwards, ping-pong negates it.
    float m_Rate;                                      // +0x28 (header[2])
    float m_Scale;                                     // +0x2C (header[4])
    // Multiplies every sampled translation (with Scale for the position kinds). TODO: what the
    // callers' header[5] stands for.
    float m_TranslationScale;                          // +0x30 (header[5])
    unsigned long m_PlayFlags;                         // +0x34
    // Retail +0x38, a byte: bit 0 is set from FUN_0661ad90's result by IChannel::Play, tested by
    // IChannel::StopGraph and the standalone pass of LAB_066157f0, cleared by FUN_06611f90.
    unsigned char m_PlayState;                         // +0x38

    // Typed-channel members the mixer drives (TypedChannel.cpp).
    void ApplyFromArchetype();
    unsigned long Tick(float dt);

    // FUN_0661af70. Defined in TypedChannel.cpp.
    unsigned long DACOM_API TimePlayable(const float* time);

    // FUN_0661ad90. Defined in TypedChannel.cpp.
    unsigned long DACOM_API TryBindIfTimeValid(const PlayHeader* header);

    // FUN_0661b120. Defined in TypedChannel.cpp.
    unsigned long Collect(float t0, float t1, unsigned long mode, float* buf, unsigned long cap,
                          unsigned long* count);

    // &typed+0x08: Kind / Sink / SinkContext / Instance read as the 16-byte bind descriptor
    // (layout checked below the class).
    AnimBindOut* BindDesc()
    {
        return reinterpret_cast<AnimBindOut*>(&m_Kind);
    }

    // The mixer-map key: Bind (+0x18) read as a signed int, the key CAnimationObject::MixerFindKey
    // (FUN_06614f70) looks up.
    long MixerKey() const
    {
        return (long)(ptrdiff_t)(m_Bind);
    }

private:
    // FUN_0661acd0 (thiscall), called by both constructors. Defined in TypedChannel.cpp.
    void ResetPlayState();
};

// Type 1, operator new 0x44, table 066291a4: one float sampled at +0x3C.
struct CScalarTypedChannel : CTypedChannel
{
    explicit CScalarTypedChannel(IChannelOwner* newOwner);
    explicit CScalarTypedChannel(struct CChannelArchetypeObject* newArchetype);

    unsigned long Apply(const float* left, const float* right, double alpha) override;          // LAB_0661b880
    unsigned long InterpolatePose(float* out, const float* left, const float* right, double alpha) override; // LAB_0661b8a0
    unsigned long GetType() override;                                                         // LAB_0661b870
    unsigned long CopySampled(float* out) override;                                           // LAB_06612190
    unsigned long BindMap(unsigned long* map, void* bind) override;                           // FUN_0661b830
    float* GetSampled() override;                                                             // LAB_066121a0

    float m_Sampled[1];                                // +0x3C
    // Retail +0x40: 0xFFFFFFFF at construction, the bound instance's joint type (IEngine+0xC4
    // result [0]) after slot 7 FUN_0661b830, tested `== 2` by the slot 3 wrap-lerp LAB_0661b8a0.
    unsigned long m_JointType;                         // +0x40
};

// Type 2, operator new 0x48, table 06629168: a three-float vector sampled at +0x3C.
struct CVectorTypedChannel : CTypedChannel
{
    explicit CVectorTypedChannel(IChannelOwner* newOwner);
    explicit CVectorTypedChannel(struct CChannelArchetypeObject* newArchetype);

    unsigned long Apply(const float* left, const float* right, double alpha) override;          // LAB_0661b880
    unsigned long InterpolatePose(float* out, const float* left, const float* right, double alpha) override; // LAB_0661cfa0
    unsigned long GetType() override;                                                         // LAB_0661d040
    unsigned long CopySampled(float* out) override;                                           // LAB_066121d0
    float* GetSampled() override;                                                             // LAB_066121a0

    Vector m_Sampled;                                  // +0x3C
};

// Type 4, operator new 0x4C, table 0662912c: a quaternion sampled at +0x3C.
struct CQuatTypedChannel : CTypedChannel
{
    explicit CQuatTypedChannel(IChannelOwner* newOwner);
    explicit CQuatTypedChannel(struct CChannelArchetypeObject* newArchetype);

    unsigned long Apply(const float* left, const float* right, double alpha) override;          // LAB_0661b880
    unsigned long InterpolatePose(float* out, const float* left, const float* right, double alpha) override; // LAB_0661b950
    unsigned long GetType() override;                                                         // LAB_0661b940
    unsigned long CopySampled(float* out) override;                                           // LAB_066121b0
    float* GetSampled() override;                                                             // LAB_066121a0

    Quaternion m_Sampled;                              // +0x3C
};

// Type 6, operator new 0x94, table 066290f0: position + orientation.
struct CPosQuatTypedChannel : CTypedChannel
{
    explicit CPosQuatTypedChannel(IChannelOwner* newOwner);
    explicit CPosQuatTypedChannel(struct CChannelArchetypeObject* newArchetype);

    unsigned long Interpolate(float* out, const float* left, const float* right, double alpha) override;
    unsigned long BindHeader(const PlayHeader* header) override;
    unsigned long Apply(const float* left, const float* right, double alpha) override;
    unsigned long InterpolatePose(float* out, const float* left, const float* right, double alpha) override;
    unsigned long GetType() override;
    unsigned long CopySampled(float* out) override;
    unsigned long SetOverlayPos(const Vector* pos) override;
    unsigned long SetOverlayExtra(const Matrix* extra) override;
    unsigned long AddOverlayPos(const Vector* delta) override;
    float* GetSampled() override;
    unsigned long TouchMapped(Vector* outPos, Vector* outSampledPos) override;
    unsigned long UpdateDeltaRate(float dt) override;
    unsigned long Step(Vector* out, float dt) override;

    Matrix m_Orientation;                              // +0x3C
    Vector m_Delta;                                    // +0x60
    Vector m_StepDelta;                                // +0x6C (LAB_0661c320)
    Vector m_AppliedPos;                               // +0x78
    Quaternion m_AppliedQuat;                          // +0x84

private:
    // Steps the retail functions inline twice (TypedChannel.cpp): one sampling pass of
    // LAB_0661c320, and the scaled end frame of LAB_0661bd30.
    void SampleXform(float time, const float** keyA, const float** keyB, float* alpha, Vector* xformed);
    void ScaledFrame(unsigned char last, Vector* out);
};

// Retail sizes, on the 32-bit target the port builds for.
static_assert(sizeof(void*) != 4 || sizeof(CTypedChannel) == 0x3C, "type-8 channel 0x3C");
static_assert(sizeof(void*) != 4 || sizeof(CScalarTypedChannel) == 0x44, "type-1 channel 0x44");
static_assert(sizeof(void*) != 4 || sizeof(CVectorTypedChannel) == 0x48, "type-2 channel 0x48");
static_assert(sizeof(void*) != 4 || sizeof(CQuatTypedChannel) == 0x4C, "type-4 channel 0x4C");
static_assert(sizeof(void*) != 4 || sizeof(CPosQuatTypedChannel) == 0x94, "type-6 channel 0x94");

// &typed+0x08: the 16-byte bind descriptor. CTypedChannel keeps Kind/Sink/SinkContext/Instance
// as four consecutive dwords, which is AnimBindOut's layout on this 32-bit target.
static_assert(offsetof(CTypedChannel, m_Instance) - offsetof(CTypedChannel, m_Kind) == 0xC,
              "bind descriptor is four consecutive dwords");
static_assert(sizeof(AnimBindOut) == 0x10, "bind descriptor is 16 bytes");

// Live typed channels keyed by pointer, also shared by playback records.
using TypedChannelSet = std::set<CTypedChannel*>;
