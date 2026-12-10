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
    explicit CTypedChannel(IChannelOwner* newOwner);
    explicit CTypedChannel(struct CChannelArchetypeObject* newArchetype);

    virtual unsigned long Interpolate(float* out, const float* left, const float* right, double alpha);
    virtual unsigned long BindHeader(const PlayHeader* header);
    virtual unsigned long Apply(const float* left, const float* right, double alpha);
    virtual unsigned long InterpolatePose(float* out, const float* left, const float* right, double alpha);
    virtual unsigned long SetTime(float time);
    virtual unsigned long GetType();
    virtual unsigned long CopySampled(float* out);
    virtual unsigned long BindMap(unsigned long* map, void* bind);
    virtual unsigned long SetOverlayPos(const Vector* pos);
    virtual unsigned long SetOverlayExtra(const Matrix* extra);
    virtual unsigned long AddOverlayPos(const Vector* delta);
    virtual float* GetSampled();
    virtual unsigned long TouchMapped(Vector* outPos, Vector* outSampledPos);
    virtual unsigned long UpdateDeltaRate(float dt);
    virtual unsigned long Step(Vector* out, float dt);

    IChannelOwner* Owner;                           // +0x04
    AnimBindOut BindOut;                             // +0x08 kind, sink, sink context, instance (-1 unbound)
    void* Bind;                                      // +0x18
    float Time;                                      // +0x1C
    // header[1] as BindHeader stores it; LOOP_FLAG_LOOP, LOOP_FLAG_PING_PONG and the mixer bits.
    unsigned long LoopFlags;                         // +0x20
    struct CChannelArchetypeObject* Archetype;       // +0x24
    // Signed playback rate: Time advances by Dt * Rate, < 0 plays backwards, ping-pong negates it.
    float Rate;                                      // +0x28 (header[2])
    float Scale;                                     // +0x2C (header[4])
    // Multiplies every sampled translation (with Scale for the position kinds). What the callers
    // mean by header[5] is not known.
    float TranslationScale;                          // +0x30 (header[5])
    unsigned long PlayFlags;                         // +0x34
    // PLAY_STATE_PLAYING is set from TryBindIfTimeValid's result by IChannel::Play, tested by
    // IChannel::StopGraph and the standalone pass of MixerWalkAll, cleared by CloneTypedChannels.
    unsigned char PlayState;                         // +0x38

    // Scale holds any dword a caller stores, bit for bit.
    unsigned long GetScaleBits() const { return BitCast<unsigned long>(Scale); }
    void SetScaleBits(unsigned long bits) { BitCopy(Scale, bits); }
    // Bit 0 of PlayState takes bit 0 of Bound; the other bits stay.
    void StorePlayingBit(unsigned long bound)
    {
        PlayState = (unsigned char)(((PlayState ^ (unsigned char)bound) & 1) ^ PlayState);
    }
    void StopPlaying() { PlayState &= ~PLAY_STATE_PLAYING; }
    void ReleaseArchetype()
    {
        if (Archetype != nullptr)
        {
            Archetype->Release();
            Archetype = nullptr;
        }
    }

    // Typed-channel members the mixer drives (TypedChannel.cpp).
    void ApplyFromArchetype();
    unsigned long Tick(float dt);

    // Defined in TypedChannel.cpp.
    unsigned long DACOM_API TimePlayable(const float* time);

    // Defined in TypedChannel.cpp.
    unsigned long DACOM_API TryBindIfTimeValid(const PlayHeader* header);

    // Defined in TypedChannel.cpp.
    unsigned long Collect(float t0, float t1, unsigned long mode, float* buf, unsigned long cap,
                          unsigned long* count);

    // The 16-byte bind descriptor.
    AnimBindOut* BindDesc()
    {
        return &BindOut;
    }

    // The mixer-map key: Bind read as a signed int, the key CAnimationObject::MixerFindKey looks
    // up.
    long MixerKey() const
    {
        return (long)(ptrdiff_t)(Bind);
    }

private:
    // Called by both constructors. Defined in TypedChannel.cpp.
    void ResetPlayState();
};

// The invalid channel handle as a channel pointer.
CTypedChannel* const INVALID_TYPED_CHANNEL = reinterpret_cast<CTypedChannel*>((ptrdiff_t)-1);

// TYPED_TYPE_SCALAR: one sampled float.
struct CScalarTypedChannel : CTypedChannel
{
    explicit CScalarTypedChannel(IChannelOwner* newOwner);
    explicit CScalarTypedChannel(struct CChannelArchetypeObject* newArchetype);

    unsigned long Apply(const float* left, const float* right, double alpha) override;
    unsigned long InterpolatePose(float* out, const float* left, const float* right, double alpha) override;
    unsigned long GetType() override;
    unsigned long CopySampled(float* out) override;
    unsigned long BindMap(unsigned long* map, void* bind) override;
    float* GetSampled() override;

private:
    float m_Sampled[1];
    // 0xFFFFFFFF at construction, the bound instance's joint type (GetInstanceRelative) after
    // BindMap; InterpolatePose wraps the lerp for JOINT_TYPE_REV.
    unsigned long m_JointType;
};

// TYPED_TYPE_VECTOR: a sampled three-float vector.
struct CVectorTypedChannel : CTypedChannel
{
    explicit CVectorTypedChannel(IChannelOwner* newOwner);
    explicit CVectorTypedChannel(struct CChannelArchetypeObject* newArchetype);

    unsigned long Apply(const float* left, const float* right, double alpha) override;
    unsigned long InterpolatePose(float* out, const float* left, const float* right, double alpha) override;
    unsigned long GetType() override;
    unsigned long CopySampled(float* out) override;
    float* GetSampled() override;

private:
    Vector m_Sampled;
};

// TYPED_TYPE_QUAT: a sampled quaternion.
struct CQuatTypedChannel : CTypedChannel
{
    explicit CQuatTypedChannel(IChannelOwner* newOwner);
    explicit CQuatTypedChannel(struct CChannelArchetypeObject* newArchetype);

    unsigned long Apply(const float* left, const float* right, double alpha) override;
    unsigned long InterpolatePose(float* out, const float* left, const float* right, double alpha) override;
    unsigned long GetType() override;
    unsigned long CopySampled(float* out) override;
    float* GetSampled() override;

private:
    Quaternion m_Sampled;
};

// TYPED_TYPE_POS_QUAT: position + orientation.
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

    const Vector& GetAppliedPos() const { return m_AppliedPos; }
    const Quaternion& GetAppliedQuat() const { return m_AppliedQuat; }

private:
    Matrix m_Orientation;
    Vector m_Delta;
    Vector m_StepDelta;
    Vector m_AppliedPos;
    Quaternion m_AppliedQuat;

private:
    // Steps UpdateDeltaRate and Step each take twice (TypedChannel.cpp): one sampling pass of
    // UpdateDeltaRate, and the scaled end frame of Step.
    void SampleXform(float time, const float** keyA, const float** keyB, float* alpha, Vector* xformed);
    void ScaledFrame(unsigned char last, Vector* out);
};

// The original's size, on the 32-bit target.
static_assert(sizeof(void*) != 4 || sizeof(CTypedChannel) == 0x3C, "type-8 channel 0x3C");

// Live typed channels keyed by pointer, also shared by playback records.
using TypedChannelSet = std::set<CTypedChannel*>;
