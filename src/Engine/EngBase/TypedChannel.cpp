// The typed animation channels: scalar, vector, quaternion and position+quaternion channels with
// their play-header binding, interpolation, ticking, sampling and overlay handling.
//
// The classes are declared in TypedChannel.h; the mixer and the engine create channels through
// NewTypedChannelWithOwner and NewTypedChannelWithArchetype.
//
// Retail: EngBase.dll, the typed channel classes.

#include "X86Math/X86Math.h"
#include "EngBaseInternal.h"
#include "Port/BitCast.h"
#include "ReadFile/ReadFile.h"

#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <new>

// Helpers local to this file.
namespace
{
    // Thin wrappers over the 3DMathEngine calls the channel code makes.
    Genresult MathMatrixToQuat(CI3DMathEngine* math, Quaternion* dst, const Matrix* a)
    {
        return math->MatrixToQuaternion(*dst, *a);
    }

    Genresult MathQuatSlerp(CI3DMathEngine* math, Quaternion* dst, const Quaternion* a, const Quaternion* b, float c)
    {
        return math->QuatSlerp(*dst, *a, *b, c);
    }
} // namespace

bool IsTypedChannelType(unsigned long type)
{
    return type == TYPED_TYPE_SCALAR || type == TYPED_TYPE_VECTOR || type == TYPED_TYPE_QUAT ||
           type == TYPED_TYPE_POS_QUAT || type == TYPED_TYPE_BASE;
}


// Shared by the base, scalar, vector and quaternion channels; the position-quaternion channel
// calls it first.
// Retail: 0x0661af30
unsigned long CTypedChannel::BindHeader(const PlayHeader* header)
{
    LoopFlags = header->LoopFlags;
    Rate = header->Rate;
    Scale = header->Scale;
    TranslationScale = header->TranslationScale;
    SetTime(header->StartTime);
    PlayFlags &= ~(CHANNEL_PLAY_FLAG | CHANNEL_BLEND_FLAG);
    return PlayFlags;
}

// Helpers local to this file.
namespace
{
    void TypedCopyVec3(float* dest, const float* source)
    {
        dest[0] = source[0];
        dest[1] = source[1];
        dest[2] = source[2];
    }
} // namespace

unsigned long CPosQuatTypedChannel::BindHeader(const PlayHeader* header)
{
    CTypedChannel::BindHeader(header);
    if (BindOut.Kind != BIND_KIND_OBJECT)
    {
        MatrixSetIdentity(m_Orientation);
        m_Delta = {0.0f, 0.0f, 0.0f};
        return 0;
    }
    const Transform* block = header->PlayTransform;
    EngineInstance* instance = BindOut.Instance;
    if (header->StartTime == 0.0f || (header->LoopFlags & LOOP_FLAG_BIND_AS_AT_START) != 0)
    {
        if (block != nullptr)
        {
            m_Orientation = block->rotation;
            m_Delta = block->translation;
            return BitCast<unsigned long>(block->translation.x);
        }
        const Matrix* orient = g_AnimEngine->GetInstanceOrientation((InstanceIndex)instance);
        m_Orientation = *orient;
        const Vector* position = g_AnimEngine->GetInstancePosition((InstanceIndex)instance);
        m_Delta = *position;
        return (unsigned long)((size_t)position);
    }
    const unsigned char* keyA = nullptr;
    const unsigned char* keyB = nullptr;
    float alpha = 0.0f;
    Archetype->Sample(Time, &keyA, &keyB, &alpha);
    float pose[7];
    Interpolate(pose, (const float*)keyA,
                                           (const float*)keyB,
                                           (double)alpha);
    const PosQuatSample* const sample = reinterpret_cast<const PosQuatSample*>(pose);
    const double factor = (double)(TranslationScale) * (double)(Scale);
    Vector pos;
    pos.x = (float)((double)(sample->Pos.x) * factor);
    pos.y = (float)((double)(sample->Pos.y) * factor);
    pos.z = (float)((double)(sample->Pos.z) * factor);
    CI3DMathEngine* math = Acquire3DMathEngine();
    Vector xformed;
    if (block != nullptr)
    {
        m_Orientation = block->rotation;
        math->TransformMatrix(xformed, m_Orientation, pos);
        m_Delta.x = block->translation.x - xformed.x;
        m_Delta.y = block->translation.y - xformed.y;
        m_Delta.z = block->translation.z - xformed.z;
    }
    else
    {
        Matrix quatMatrix;
        math->QuaternionToMatrix(quatMatrix, sample->Quat);
        Matrix transposed;
        transposed.e[0][0] = quatMatrix.e[0][0];
        transposed.e[0][1] = quatMatrix.e[1][0];
        transposed.e[0][2] = quatMatrix.e[2][0];
        transposed.e[1][0] = quatMatrix.e[0][1];
        transposed.e[1][1] = quatMatrix.e[1][1];
        transposed.e[1][2] = quatMatrix.e[2][1];
        transposed.e[2][0] = quatMatrix.e[0][2];
        transposed.e[2][1] = quatMatrix.e[1][2];
        transposed.e[2][2] = quatMatrix.e[2][2];
        const Matrix* orient = g_AnimEngine->GetInstanceOrientation((InstanceIndex)instance);
        Matrix composed;
        math->MulMatrix(composed, *orient, transposed);
        m_Orientation = composed;
        math->TransformMatrix(xformed, m_Orientation, pos);
        const Vector* position = g_AnimEngine->GetInstancePosition((InstanceIndex)instance);
        m_Delta.x = position->x - xformed.x;
        m_Delta.y = position->y - xformed.y;
        m_Delta.z = position->z - xformed.z;
    }
    return BitCast<unsigned long>(m_Delta.y);
}

// Helpers local to this file.
namespace
{
    unsigned long ChannelPayloadBytesFromFlags(unsigned long flags)
    {
        unsigned long bytes = 0;
        if ((flags & CHANNEL_FLAG_SCALAR) != 0)
            bytes = 4;
        if ((flags & CHANNEL_FLAG_POSITION) != 0)
            bytes += 0xC;
        if ((flags & CHANNEL_FLAG_QUAT) != 0)
            bytes += 0x10;
        if ((flags & CHANNEL_FLAG_SCALAR_ONLY) != 0)
            bytes = 4;
        if ((flags & CHANNEL_FLAG_COMP_QUAT3) != 0)
            bytes += 6;
        if ((flags & CHANNEL_FLAG_COMP_AXIS) != 0)
            bytes += 6;
        if ((flags & CHANNEL_FLAG_COMP_QUAT4) != 0)
            bytes += 8;
        return bytes;
    }
} // namespace

// Shared by the base, vector, quaternion and position-quaternion channels; the scalar channel
// calls it first.
// Retail: 0x0661adc0
unsigned long CTypedChannel::BindMap(unsigned long* map, void* bind)
{
    BindOut.Kind = map[0];
    BindOut.Sink = reinterpret_cast<void*>(map[1]);
    BindOut.SinkContext = reinterpret_cast<void*>(map[2]);
    BindOut.Instance = reinterpret_cast<EngineInstance*>(map[3]);
    this->Bind = bind;
    if (Owner != nullptr)
        return 1;
    unsigned long flags = 0;
    Archetype->GetFlags(&flags);
    const unsigned long bytes = ChannelPayloadBytesFromFlags(flags);
    if (BindOut.Kind == BIND_KIND_JOINT && g_AnimEngine != nullptr)
    {
        EngineJointBlock* relative = g_AnimEngine->GetInstanceRelative((InstanceIndex)BindOut.Instance);
        unsigned long mixKind = 0;
        if (relative != nullptr)
        {
            const unsigned long jointType = relative->Type;
            if (jointType == JOINT_TYPE_PRIS || jointType == JOINT_TYPE_REV)
                mixKind = MIX_KIND_SCALAR;
            else if (jointType == JOINT_TYPE_CYL)
                mixKind = 2;
            else if (jointType == JOINT_TYPE_TRANS)
                mixKind = MIX_KIND_VEC3;
            else if (jointType == JOINT_TYPE_SPHERE)
                mixKind = MIX_KIND_QUAT;
            else if (jointType == JOINT_TYPE_LOOSE)
                mixKind = MIX_KIND_POS_QUAT;
        }
        if (mixKind * 4 == bytes)
            return 1;
        return 0;
    }
    if (BindOut.Kind == BIND_KIND_ROOT)
        return flags == CHANNEL_FLAG_SCALAR_ONLY ? 1 : 0;
    return bytes == 0x1C ? 1 : 0;
}

// Retail: 0x0661b830
unsigned long CScalarTypedChannel::BindMap(unsigned long* map, void* bind)
{
    const unsigned long bound = CTypedChannel::BindMap(map, bind);
    if (bound != 0)
    {
        EngineJointBlock* relative = g_AnimEngine->GetInstanceRelative(map[3]);
        if (relative != nullptr)
            m_JointType = relative->Type;
    }
    return bound;
}

unsigned long CTypedChannel::GetType()
{
    return 8;
}

// Retail: 0x0661b870
unsigned long CScalarTypedChannel::GetType()
{
    return 1;
}

// Retail: 0x0661d040
unsigned long CVectorTypedChannel::GetType()
{
    return 2;
}

// Retail: 0x0661b940
unsigned long CQuatTypedChannel::GetType()
{
    return 4;
}

// Retail: 0x0661b8a0
unsigned long CScalarTypedChannel::InterpolatePose(float* out, const float* a, const float* b, double alpha)
{

    const double left = a[0];
    const double right = b[0];
    double sum = 0.0;

    if (m_JointType == JOINT_TYPE_REV)
    {
        const double delta = right - left;
        const double negPi = (double)(-3.14159274f);
        const double pi = (double)(3.14159274f);
        const double twoPi = (double)(6.28318548f);
        double target = right;
        if (delta < negPi)
            target = right + twoPi;
        else if (delta > pi)
            target = right - twoPi;
        sum = (target - left) * alpha + left;
    }
    else
        sum = (right - left) * alpha + left;
    out[0] = (float)sum;
    out[0] = Scale * out[0];

    return (unsigned long)((size_t)out);
}

// Retail: 0x0661b950
unsigned long CQuatTypedChannel::InterpolatePose(float* out, const float* left, const float* right, double alpha)
{
    Quaternion rightCopy = {right[0], right[1], right[2], right[3]};
    Quaternion leftCopy = {left[0], left[1], left[2], left[3]};
    CI3DMathEngine* math = Acquire3DMathEngine();
    Quaternion result;
    MathQuatSlerp(math, &result, &leftCopy, &rightCopy, (float)alpha);
    out[0] = result.w;
    out[1] = result.x;
    out[2] = result.y;
    out[3] = result.z;
    const unsigned long scaleBits = GetScaleBits();
    if (scaleBits == 0x3F800000)
        return (unsigned long)((size_t)out);
    result = {1.0f, 0.0f, 0.0f, 0.0f};
    MathQuatSlerp(math, &leftCopy, &result, reinterpret_cast<const Quaternion*>(out), Scale);
    out[0] = leftCopy.w;
    out[1] = leftCopy.x;
    out[2] = leftCopy.y;
    out[3] = leftCopy.z;
    return (unsigned long)((size_t)out);
}

// Retail: 0x0661cfa0
unsigned long CVectorTypedChannel::InterpolatePose(float* out, const float* a, const float* b, double alpha)
{
    const double d0 = (double)(b[0]) - (double)(a[0]);
    const double d1 = (double)(b[1]) - (double)(a[1]);
    const float d2 = (float)((double)(b[2]) - (double)(a[2]));
    const float blend = (float)alpha;
    const float t0 = (float)(d0 * (double)blend);
    const double t1 = d1 * (double)blend;
    const double t2 = (double)d2 * (double)blend;
    const float out0 = (float)((double)t0 + (double)(a[0]));
    const float out1 = (float)(t1 + (double)(a[1]));
    const float out2 = (float)(t2 + (double)(a[2]));
    out[0] = out0;
    out[1] = out1;
    out[2] = out2;
    const double factor = (double)(TranslationScale) * (double)(Scale);
    out[0] = (float)(factor * (double)(out[0]));
    out[1] = (float)(factor * (double)(out[1]));
    out[2] = (float)(factor * (double)(out[2]));
    return (unsigned long)((size_t)out);
}

// The base class's empty methods return nothing in the original; here they return 0.
// Retail: 0x0661b810
unsigned long CTypedChannel::Apply(const float* left, const float* right, double alpha)
{
    (void)left;
    (void)right;
    (void)alpha;
    return 0;
}

// Empty; InterpolatePose has the same body and shares its address.
// Retail: 0x0661b820
unsigned long CTypedChannel::Interpolate(float* out, const float* left, const float* right, double alpha)
{
    (void)out;
    (void)left;
    (void)right;
    (void)alpha;
    return 0;
}

// Retail: 0x0661b820
unsigned long CTypedChannel::InterpolatePose(float* out, const float* left, const float* right, double alpha)
{
    (void)out;
    (void)left;
    (void)right;
    (void)alpha;
    return 0;
}

unsigned long CTypedChannel::CopySampled(float* out)
{
    void* a = out;
    (void)a;
    return 0;
}

unsigned long CTypedChannel::TouchMapped(Vector* a, Vector* b)
{
    (void)a;
    (void)b;
    return 0;
}

// Shared by every class but CPosQuatTypedChannel, whose Step takes Dt as a float; the method
// keeps that one signature.
// Retail: 0x06612170
unsigned long CTypedChannel::Step(Vector* out, float dt)
{
    (void)dt;
    if (out == nullptr)
        return 0;
    *out = {0.0f, 0.0f, 0.0f};
    return 0;
}

// Header[0] is the start time.
// Retail: 0x0661af70
unsigned long DACOM_API CTypedChannel::TimePlayable(const float* time)
{
    const unsigned long bits = BitCast<unsigned long>(*time);
    if (bits == 0xBF800000)
        return 1;
    if (*time == 0.0f)
        return 1;
    if (bits == 0xC0000000)
        return 1;
    float duration = 0.0f;
    Archetype->GetDuration(&duration);
    if (!(*time <= duration))
        return 0;
    if (!(*time >= 0.0f))
        return 0;
    return 1;
}

// Retail: 0x0661ad90
unsigned long DACOM_API CTypedChannel::TryBindIfTimeValid(const PlayHeader* header)
{
    const unsigned long ok = TimePlayable(&header->StartTime);
    if (ok != 0)
        BindHeader(header);
    return ok;
}

// Pose the channel at its current time -- or, once it has stopped (CHANNEL_BLEND_FLAG), at
// the end it ran into -- without advancing it.
// Retail: 0x0661b070
void CTypedChannel::ApplyFromArchetype()
{
    PlayFlags |= CHANNEL_PLAY_FLAG;
    if (Archetype == nullptr)
        return;
    unsigned long flags = 0;
    Archetype->GetFlags(&flags);
    if (flags == CHANNEL_FLAG_SCALAR_ONLY)
        return;
    float time = this->Time;
    if ((PlayFlags & CHANNEL_BLEND_FLAG) != 0)
    {
        // Greater, equal and unordered Rate all take Duration; only Rate < 0 gives 0.
        if (Rate < 0.0f)
            time = 0.0f;
        else
        {
            float duration = 0.0f;
            Archetype->GetDuration(&duration);
            time = duration;
        }
    }
    const unsigned char* left = nullptr;
    const unsigned char* right = nullptr;
    float alpha = 0.0f;
    Archetype->Sample(time, &left, &right, &alpha);
    // Alpha goes in as a double.
    Apply((const float*)left,
                                     (const float*)right, alpha);
}

// Gather the archetype keys between T0 and T1 into Buf, recursing across the
// end of a looping or ping-pong channel.
// Retail: 0x0661b120
unsigned long CTypedChannel::Collect(float t0, float t1, unsigned long mode, float* buf,
                                     unsigned long cap, unsigned long* count)
{
    float duration = 0.0f;
    Archetype->GetDuration(&duration);
    unsigned long found = 0;

    // An unordered Rate counts as forward (>= 0).
    unsigned char wrap = 0;
    if (!(Rate < 0.0f))
    {
        if (!(t1 < duration || t1 != t1))
            wrap = 1;
    }
    else if (t1 <= 0.0f)
        wrap = 1;

    if (wrap == 0)
    {
        found = 0;
        if ((mode & COLLECT_INCLUDE_START) != 0)
        {
            Archetype->CollectAt(t0, buf, cap, &found);
            *count += found;
        }
        if (t0 != t1)
        {
            found = 0;
            Archetype->CollectRange(t0, t1, buf + *count * 2, cap - *count, &found);
            *count += found;
            if ((mode & COLLECT_INCLUDE_END) != 0)
            {
                found = 0;
                Archetype->CollectAt(t1, buf + *count * 2, cap - *count, &found);
                *count += found;
            }
        }
        Time = t1;
        return 0;
    }

    // The span up to the end the channel is running towards.
    float span = 0.0f;
    if (Rate < 0.0f)
        span = -t0;
    else
        span = (float)((double)duration - t0);
    found = 0;
    if ((mode & COLLECT_INCLUDE_START) != 0)
    {
        Archetype->CollectAt(t0, buf, cap, &found);
        *count += found;
    }
    // Found is not cleared before either of the two calls below, as in the original.
    if (span != 0.0f)
    {
        const float endTime = (float)((double)span + t0);
        Archetype->CollectRange(t0, endTime, buf + *count * 2, cap - *count, &found);
        *count += found;
        if ((mode & COLLECT_INCLUDE_END) != 0)
        {
            Archetype->CollectAt(endTime, buf + *count * 2, cap - *count, &found);
            *count += found;
        }
    }

    const unsigned long loop = LoopFlags;
    const bool forward = !(Rate < 0.0f);
    if ((loop & LOOP_FLAG_LOOP) != 0)
    {
        found = 0;
        if (forward)
            Collect(0.0f, (float)((double)t1 - duration), COLLECT_INCLUDE_START | COLLECT_INCLUDE_END,
                    buf + *count * 2, cap - *count, &found);
        else
            Collect(duration, (float)((double)duration + t1), COLLECT_INCLUDE_START | COLLECT_INCLUDE_END,
                    buf + *count * 2, cap - *count, &found);
        *count += found;
        return 0;
    }
    if ((loop & LOOP_FLAG_PING_PONG) != 0)
    {
        const float turn = forward ? duration : 0.0f;
        Rate = -Rate;
        found = 0;
        Collect(turn, (float)((double)turn - t1), COLLECT_INCLUDE_END,
                buf + *count * 2, cap - *count, &found);
        *count += found;
        return 0;
    }
    Time = forward ? duration : 0.0f;
    PlayFlags |= CHANNEL_BLEND_FLAG;
    return 1;
}

// Advance the channel by Dt * Rate and pose it. Answers 1
// when a non-looping channel has run off its end this tick and nothing has posed it since
// (CHANNEL_PLAY_FLAG clear); an owner-driven channel answers whatever its owner does.
// Retail: 0x0661b420
unsigned long CTypedChannel::Tick(float dt)
{
    unsigned long result = 0;
    PlayFlags |= CHANNEL_HOLD_FLAG;
    if ((PlayFlags & (CHANNEL_PLAY_FLAG | CHANNEL_BLEND_FLAG)) != 0)
        return 0;

    const float oldTime = Time;
    const float newTime = (float)((double)dt * Rate + Time);
    Time = newTime;

    if (this->Owner != nullptr)
    {
        float* sampled = GetSampled();
        IChannelOwner* owner = this->Owner;
        return (unsigned long)(owner->Apply(
            sampled, (unsigned long)((size_t)this),
            BindDesc(), newTime));
    }

    unsigned long flags = 0;
    Archetype->GetFlags(&flags);
    if (flags == CHANNEL_FLAG_SCALAR_ONLY)
    {
        float keys[0x40][2];
        unsigned long keyCount = 0;
        result = Collect(oldTime, Time, COLLECT_INCLUDE_START | COLLECT_INCLUDE_END, &keys[0][0], 0x40, &keyCount);
        if (keyCount == 0)
            return result;
        IChannelSink* sink = static_cast<IChannelSink*>(BindOut.Sink);
        if (sink == nullptr)
            return result;
        ChannelKeyBatch batch;
        batch.Count = keyCount;
        // Copies (count & 0x1FFFFFFF) * 2 floats, as in the original.
        std::memcpy(batch.Keys, keys, (keyCount & 0x1FFFFFFF) * 2 * sizeof(float));
        sink->OnKeys((unsigned long)((size_t)this),
                        BindOut.SinkContext,
                        &batch);
        return result;
    }

    float duration = 0.0f;
    Archetype->GetDuration(&duration);
    // Rate >= 0 and unordered take Duration - Time.
    const double remaining = Rate < 0.0f
                                 ? (double)(Time)
                                 : (double)duration - Time;
    // "Greater" and unordered go straight to sampling.
    if (remaining <= 0.0)
    {
        unsigned long wraps = 0;
        if (duration != 0.0f)
        {
            // Truncated to 64 bits, then the absolute value of the low 32 bits.
            const long low = (long)((long long)(remaining / duration));
            wraps = (unsigned long)((low ^ (low >> 31)) - (low >> 31));
        }
        const float frac = (float)(std::fabs(remaining) -
                                              (double)wraps * duration);
        const unsigned long loop = LoopFlags;
        PlayHeader header;
        if ((loop & LOOP_FLAG_LOOP) != 0)
        {
            // The applied pose (orientation, then position) and the matrix QuaternionToMatrix
            // writes, which is copied over the orientation.
            Transform frame;
            Matrix rebuilt;
            if (BindOut.Kind == BIND_KIND_OBJECT)
            {
                const unsigned char last = Rate < 0.0f ? 0 : 1;
                const unsigned char* frameData = nullptr;
                Archetype->GetFrame(last, &frameData);
                Apply(
                    (const float*)frameData,
                    (const float*)frameData,
                    (double)dt);
                // The applied pose is read as if the channel were a CPosQuatTypedChannel,
                // whatever its class, as in the original.
                CPosQuatTypedChannel* pose = static_cast<CPosQuatTypedChannel*>(this);
                frame.translation = pose->GetAppliedPos();
                CI3DMathEngine* math = Acquire3DMathEngine();
                math->QuaternionToMatrix(rebuilt, pose->GetAppliedQuat());
                frame.rotation = rebuilt;
                IChannelSink* sink = static_cast<IChannelSink*>(BindOut.Sink);
                if (sink != nullptr)
                {
                    sink->OnLoop((unsigned long)((size_t)this),
                                     &frame,
                                     BindOut.SinkContext);
                }
            }
            // Rebind at the start the channel wraps back to.
            float startTime = 0.0f;
            if (Rate < 0.0f)
                startTime = duration;
            header.StartTime = startTime;
            header.LoopFlags = loop;
            header.Rate = Rate;
            header.BlendDuration = 0.0f;
            BitCopy(header.Scale, Scale); // may hold a SetUser dword
            header.TranslationScale = TranslationScale;
            header.PlayTransform = BindOut.Kind == BIND_KIND_OBJECT ? &frame : nullptr;
            BindHeader(&header);
            // Rate >= 0 or unordered takes Frac.
            if (duration != 0.0f)
            {
                if (Rate < 0.0f)
                    Time = (float)((double)duration - frac);
                else
                    Time = frac;
            }
        }
        else if ((loop & LOOP_FLAG_PING_PONG) != 0)
        {
            // Ping-pong: an odd number of wraps keeps the direction, an even one reverses it.
            float newRate = Rate;
            if ((wraps & 1) == 0)
                newRate = -newRate;
            float startTime = frac;
            if (newRate < 0.0f)
                startTime = (float)((double)duration - frac);
            header.StartTime = startTime;
            header.LoopFlags = loop;
            header.Rate = newRate;
            header.BlendDuration = 0.0f;
            BitCopy(header.Scale, Scale); // may hold a SetUser dword
            header.TranslationScale = TranslationScale;
            header.PlayTransform = nullptr;
            BindHeader(&header);
        }
        else
        {
            Time = Rate < 0.0f ? 0.0f : duration;
            PlayFlags |= CHANNEL_BLEND_FLAG;
            if ((PlayFlags & CHANNEL_PLAY_FLAG) == 0)
                result = 1;
        }
    }

    const unsigned char* left = nullptr;
    const unsigned char* right = nullptr;
    float alpha = 0.0f;
    Archetype->Sample(Time, &left, &right, &alpha);
    Apply((const float*)left,
                                     (const float*)right,
                                     (double)alpha);
    return result;
}

// Retail: 0x0661caf0
unsigned long CPosQuatTypedChannel::SetOverlayPos(const Vector* target)
{
    if (BindOut.Kind != BIND_KIND_OBJECT)
        return 0;
    const float* keyA = nullptr;
    const float* keyB = nullptr;
    float alpha = 0.0f;
    Archetype->Sample(Time, (const unsigned char**)(&keyA),
                            (const unsigned char**)(&keyB), &alpha);
    const double d0 = (double)(keyB[0]) - (double)(keyA[0]);
    const double d1 = (double)(keyB[1]) - (double)(keyA[1]);
    const float d2 = keyB[2] - keyA[2];
    const float v0 = (float)(d0 * (double)alpha);
    const float p0 = v0 + keyA[0];
    const float p1 = (float)(d1 * (double)alpha + (double)(keyA[1]));
    const double p2 = (double)d2 * (double)alpha + (double)(keyA[2]);
    const float p0Scaled = p0 * Scale;
    const float p1Scaled = p1 * Scale;
    const double p2Scaled = p2 * (double)(Scale);
    Vector pos = {p0Scaled * TranslationScale, p1Scaled * TranslationScale, (float)(p2Scaled * (double)(TranslationScale))};
    Vector xformed;
    Acquire3DMathEngine()->TransformMatrix(xformed, m_Orientation, pos);
    m_Delta.x = target->x - xformed.x;
    m_Delta.y = target->y - xformed.y;
    m_Delta.z = target->z - xformed.z;
    m_AppliedPos = *target;
    return BitCast<unsigned long>(target->z);
}

// Lerp position, slerp quaternion. Not IK.
// Retail: 0x0661bc80
unsigned long CPosQuatTypedChannel::InterpolatePose(float* out, const float* left, const float* right, double alpha)
{
    PosQuatSample* const outPose = reinterpret_cast<PosQuatSample*>(out);
    const PosQuatSample* const leftPose = reinterpret_cast<const PosQuatSample*>(left);
    const PosQuatSample* const rightPose = reinterpret_cast<const PosQuatSample*>(right);
    outPose->Pos.x = (float)(((double)(rightPose->Pos.x) - leftPose->Pos.x) * alpha + leftPose->Pos.x);
    outPose->Pos.y = (float)(((double)(rightPose->Pos.y) - leftPose->Pos.y) * alpha + leftPose->Pos.y);
    outPose->Pos.z = (float)(((double)(rightPose->Pos.z) - leftPose->Pos.z) * alpha + leftPose->Pos.z);
    const float blend = (float)alpha;
    CI3DMathEngine* math = Acquire3DMathEngine();
    Quaternion quat;
    MathQuatSlerp(math, &quat, &leftPose->Quat, &rightPose->Quat, blend);
    outPose->Quat = quat;
    return BitCast<unsigned long>(quat.x);
}

// Retail: 0x0661ba60
unsigned long CPosQuatTypedChannel::Interpolate(float* out, const float* left, const float* right, double alpha)
{
    InterpolatePose(out, left, right, alpha);
    const unsigned long scaleBits = GetScaleBits();
    if (scaleBits == 0x3F800000)
        return scaleBits;
    PosQuatSample* const outPose = reinterpret_cast<PosQuatSample*>(out);
    CI3DMathEngine* math = Acquire3DMathEngine();
    const Quaternion identity = { 1.0f, 0.0f, 0.0f, 0.0f };
    Quaternion slerped;
    MathQuatSlerp(math, &slerped, &identity, &outPose->Quat, Scale);
    outPose->Quat = slerped;
    return BitCast<unsigned long>(slerped.z);
}

// Retail: 0x0661bb10
unsigned long CPosQuatTypedChannel::Apply(const float* left, const float* right, double alpha)
{
    float local[7];
    Interpolate(local, left, right, alpha);
    const PosQuatSample* const sample = reinterpret_cast<const PosQuatSample*>(local);
    const unsigned long kind = this->BindOut.Kind;
    if (kind == BIND_KIND_OBJECT)
    {
        const double factor = (double)(TranslationScale) * (double)(Scale);
        Vector pos;
        pos.x = (float)((double)(sample->Pos.x) * factor);
        pos.y = (float)((double)(sample->Pos.y) * factor);
        pos.z = (float)((double)(sample->Pos.z) * factor);
        CI3DMathEngine* math = Acquire3DMathEngine();
        Vector xformed;
        math->TransformMatrix(xformed, m_Orientation, pos);
        m_AppliedPos.x = xformed.x + m_Delta.x;
        m_AppliedPos.y = xformed.y + m_Delta.y;
        m_AppliedPos.z = xformed.z + m_Delta.z;
        Quaternion matrixQuat;
        MathMatrixToQuat(math, &matrixQuat, &m_Orientation);
        Quaternion composed;
        math->MulQuat(composed,
                              matrixQuat,
                              sample->Quat);
        m_AppliedQuat = composed;
        return BitCast<unsigned long>(composed.z);
    }
    if (kind != BIND_KIND_JOINT)
        return kind;

    m_AppliedPos = sample->Pos;
    m_AppliedQuat = sample->Quat;
    return BitCast<unsigned long>(sample->Quat.z);
}

// Retail: 0x0661afe0
unsigned long CTypedChannel::SetTime(float time)
{
    if (time == -1.0f)
    {
        float duration = time;
        Archetype->GetDuration(&duration);
        this->Time = duration;
        return 1;
    }
    if (time == 0.0f)
    {
        this->Time = 0.0f;
        return 1;
    }
    if (time == -2.0f)
        return 1;
    if (time < 0.0f)
        return 0;
    this->Time = time;
    return 1;
}

// Retail: 0x0661cf90
unsigned long CPosQuatTypedChannel::GetType()
{
    return 6;
}

// Copies the sampled float and returns its bits. No null checks.
// Retail: 0x06612190
unsigned long CScalarTypedChannel::CopySampled(float* out)
{
    out[0] = m_Sampled[0];
    return BitCast<unsigned long>(m_Sampled[0]);
}

// The sampled quaternion. No null checks.
// Retail: 0x066121b0
unsigned long CQuatTypedChannel::CopySampled(float* out)
{
    out[0] = m_Sampled.w;
    out[1] = m_Sampled.x;
    out[2] = m_Sampled.y;
    out[3] = m_Sampled.z;
    return (unsigned long)((size_t)out);
}

// The sampled vector. No null checks.
// Retail: 0x066121d0
unsigned long CVectorTypedChannel::CopySampled(float* out)
{
    TypedCopyVec3(out, &m_Sampled.x);
    return (unsigned long)((size_t)out);
}

// m_AppliedPos, then m_AppliedQuat; returns the address of the quaternion in Out. No null
// checks.
// Retail: 0x066121f0
unsigned long CPosQuatTypedChannel::CopySampled(float* out)
{
    TypedCopyVec3(out, &m_AppliedPos.x);
    out[3] = m_AppliedQuat.w;
    out[4] = m_AppliedQuat.x;
    out[5] = m_AppliedQuat.y;
    out[6] = m_AppliedQuat.z;
    return (unsigned long)((size_t)(out + 3));
}

// Retail: 0x0661c6d0
unsigned long CPosQuatTypedChannel::AddOverlayPos(const Vector* add)
{
    m_Delta.x += add->x;
    m_Delta.y += add->y;
    m_Delta.z += add->z;
    if ((PlayFlags & CHANNEL_PLAY_FLAG) != 0)
        ApplyFromArchetype();
    return (unsigned long)((size_t)add);
}

// m_AppliedPos. No null check.
// Retail: 0x06612240
float* CPosQuatTypedChannel::GetSampled()
{
    return &m_AppliedPos.x;
}

// Retail: 0x0661c5c0
unsigned long CPosQuatTypedChannel::TouchMapped(Vector* outPos, Vector* outSampledPos)
{
    const unsigned char* keyA = nullptr;
    const unsigned char* keyB = nullptr;
    float alpha = 0.0f;
    if ((PlayFlags & CHANNEL_BLEND_FLAG) != 0)
    {
        const unsigned char last = (double)(Rate) < 0.0 ? 0 : 1;
        Archetype->GetFrame(last, &keyA);
        alpha = 0.0f;
        keyB = keyA;
    }
    else
        Archetype->Sample(Time, &keyA, &keyB, &alpha);
    float pose[7];
    Interpolate(pose, (const float*)keyA,
                                           (const float*)keyB,
                                           (double)alpha);
    *outSampledPos = {pose[0], pose[1], pose[2]};
    Vector xformed;
    Acquire3DMathEngine()->TransformMatrix(xformed, m_Orientation, *outSampledPos);
    outPos->x = xformed.x + m_Delta.x;
    outPos->y = xformed.y + m_Delta.y;
    outPos->z = xformed.z + m_Delta.z;
    return (unsigned long)((size_t)outPos);
}

// One sampling pass of UpdateDeltaRate, which makes two.
void CPosQuatTypedChannel::SampleXform(float time, const float** keyA, const float** keyB, float* alpha,
                                       Vector* xformed)
{
    Archetype->Sample(time, (const unsigned char**)keyA, (const unsigned char**)keyB, alpha);
    const float* a = *keyA;
    const float* b = *keyB;
    Vector v = {(b[0] - a[0]) * *alpha, (b[1] - a[1]) * *alpha, (b[2] - a[2]) * *alpha};
    v.x = v.x + a[0];
    v.y = v.y + a[1];
    v.z = v.z + a[2];
    const double factor = (double)(Scale) * (double)(TranslationScale);
    v.x = (float)((double)(v.x) * factor);
    v.y = (float)((double)(v.y) * factor);
    v.z = (float)((double)(v.z) * factor);
    Acquire3DMathEngine()->TransformMatrix(*xformed, m_Orientation, v);
}

// Retail: 0x0661c320
unsigned long CPosQuatTypedChannel::UpdateDeltaRate(float dt)
{
    const float shifted = (double)(Rate) < 0.0
                              ? (float)((double)(Time) - (double)dt)
                              : (float)((double)(Time) + (double)dt);
    const float* keyA = nullptr;
    const float* keyB = nullptr;
    float alpha = 0.0f;
    Vector xformed;
    SampleXform(Time, &keyA, &keyB, &alpha, &xformed);
    Vector now;
    now.x = xformed.x + m_Delta.x;
    now.y = xformed.y + m_Delta.y;
    now.z = xformed.z + m_Delta.z;
    SampleXform(shifted, &keyA, &keyB, &alpha, &xformed);
    const double s0 = (double)(xformed.x) + (double)(m_Delta.x);
    const double s1 = (double)(xformed.y) + (double)(m_Delta.y);
    const float s2 = (float)((double)(xformed.z) + (double)(m_Delta.z));
    const float dx = (float)(s0 - (double)(now.x));
    const double dy = s1 - (double)(now.y);
    const double dz = (double)s2 - (double)(now.z);
    const double inv = 1.0 / (double)dt;
    m_StepDelta = {(float)((double)dx * inv), (float)(dy * inv), (float)(dz * inv)};
    return BitCast<unsigned long>(m_StepDelta.y);
}

// The scaled end frame Step takes twice; each scaling step is rounded to float.
void CPosQuatTypedChannel::ScaledFrame(unsigned char last, Vector* out)
{
    const float* frame = nullptr;
    Archetype->GetFrame(last, (const unsigned char**)(&frame));
    Vector scaled = {Scale * frame[0], Scale * frame[1], Scale * frame[2]};
    out->x = scaled.x * TranslationScale;
    out->y = scaled.y * TranslationScale;
    out->z = scaled.z * TranslationScale;
}

// Retail: 0x0661bd30
unsigned long CPosQuatTypedChannel::Step(Vector* out, float dt)
{
    const float ratedDt = dt * Rate;
    float duration = 0.0f;
    Archetype->GetDuration(&duration);
    Vector step = {0.0f, 0.0f, 0.0f};
    const unsigned char reverse = (double)(Rate) < 0.0 ? 1 : 0;
    const double sampleTimeWide = reverse != 0
                                      ? (double)(Time) - (double)ratedDt
                                      : (double)(Time) + (double)ratedDt;
    const float sampleTime = (float)sampleTimeWide;
    unsigned char crossed = 0;
    if (reverse != 0)
        crossed = sampleTimeWide < 0.0 ? 1 : 0;
    else
        crossed = sampleTimeWide > (double)duration ? 1 : 0;

    const float* keyA = nullptr;
    const float* keyB = nullptr;
    float alpha = 0.0f;
    Archetype->Sample(Time, (const unsigned char**)(&keyA),
                            (const unsigned char**)(&keyB), &alpha);
    Vector lerp = {keyB[0] - keyA[0], keyB[1] - keyA[1], keyB[2] - keyA[2]};
    lerp.x = lerp.x * alpha;
    lerp.y = lerp.y * alpha;
    lerp.z = lerp.z * alpha;
    lerp.x = keyA[0] + lerp.x;
    lerp.y = keyA[1] + lerp.y;
    lerp.z = keyA[2] + lerp.z;
    const double factor = (double)(Scale) * (double)(TranslationScale);
    Vector now;
    now.x = (float)((double)(lerp.x) * factor);
    now.y = (float)((double)(lerp.y) * factor);
    now.z = (float)((double)(lerp.z) * factor);

    if (crossed != 0 && (LoopFlags & LOOP_FLAG_LOOP) != 0)
    {
        Vector endA;
        ScaledFrame(reverse != 0 ? 0 : 1, &endA);
        step.x = endA.x - now.x;
        step.y = endA.y - now.y;
        step.z = endA.z - now.z;
        Vector endB;
        ScaledFrame(reverse, &endB);
        const float leftover = reverse != 0 ? duration - sampleTime : sampleTime - duration;
        Archetype->Sample(leftover, (const unsigned char**)(&keyA),
                                (const unsigned char**)(&keyB), &alpha);
        lerp = {keyB[0] - keyA[0], keyB[1] - keyA[1], keyB[2] - keyA[2]};
        lerp.x = lerp.x * alpha;
        lerp.y = lerp.y * alpha;
        lerp.z = lerp.z * alpha;
        lerp.x = lerp.x + keyA[0];
        lerp.y = lerp.y + keyA[1];
        lerp.z = lerp.z + keyA[2];
        Vector wrapped;
        wrapped.x = (float)((double)(lerp.x) * factor - (double)(endB.x));
        wrapped.y = (float)((double)(lerp.y) * factor - (double)(endB.y));
        wrapped.z = (float)((double)(lerp.z) * factor - (double)(endB.z));
        step.x = wrapped.x + step.x;
        step.y = step.y + wrapped.y;
        step.z = step.z + wrapped.z;
    }
    else if (Archetype->Sample(sampleTime, (const unsigned char**)(&keyA),
                                     (const unsigned char**)(&keyB), &alpha) == 0)
    {
        Vector diff = {keyB[0] - keyA[0], keyB[1] - keyA[1], keyB[2] - keyA[2]};
        const float shifted0 = (float)((double)(diff.x) * (double)alpha +
                                                  (double)(keyA[0]));
        const float shifted1 = (float)((double)(diff.y) * (double)alpha +
                                                  (double)(keyA[1]));
        const float diff2Alpha = diff.z * alpha;
        const float shifted2 = diff2Alpha + keyA[2];
        const float scaled1 = (float)((double)shifted1 * factor);
        const float scaled2 = (float)((double)shifted2 * factor);
        step.x = (float)((double)shifted0 * factor - (double)(now.x));
        step.y = scaled1 - now.y;
        step.z = scaled2 - now.z;
    }
    // A failed Sample leaves Step zero.

    Vector xformed;
    Acquire3DMathEngine()->TransformMatrix(xformed, m_Orientation, step);
    *out = xformed;
    return (unsigned long)((size_t)out);
}

// Retail: 0x0661cc40
unsigned long CPosQuatTypedChannel::SetOverlayExtra(const Matrix* orient)
{
    if (BindOut.Kind != BIND_KIND_OBJECT)
        return 0;
    const unsigned char* keyA = nullptr;
    const unsigned char* keyB = nullptr;
    float alpha = 0.0f;
    Archetype->Sample(Time, &keyA, &keyB, &alpha);
    float pose[7];
    Interpolate(pose, (const float*)keyA,
                                           (const float*)keyB,
                                           (double)alpha);
    Vector pos = {pose[0], pose[1], pose[2]};
    Quaternion quat = {pose[3], pose[4], pose[5], pose[6]};
    EngineInstance* instance = BindOut.Instance;
    const Matrix* instanceOrient = g_AnimEngine->GetInstanceOrientation((InstanceIndex)instance);
    Matrix transposed;
    transposed.e[0][0] = instanceOrient->e[0][0];
    transposed.e[0][1] = instanceOrient->e[1][0];
    transposed.e[0][2] = instanceOrient->e[2][0];
    transposed.e[1][0] = instanceOrient->e[0][1];
    transposed.e[1][1] = instanceOrient->e[1][1];
    transposed.e[1][2] = instanceOrient->e[2][1];
    transposed.e[2][0] = instanceOrient->e[0][2];
    transposed.e[2][1] = instanceOrient->e[1][2];
    transposed.e[2][2] = instanceOrient->e[2][2];
    Matrix r1;
    Acquire3DMathEngine()->MulMatrix(r1, *orient, transposed);
    Matrix r2;
    Acquire3DMathEngine()->MulMatrix(r2, r1, m_Orientation);
    Vector xformed;
    Acquire3DMathEngine()->TransformMatrix(xformed, m_Orientation, pos);
    Vector world;
    world.x = xformed.x + m_Delta.x;
    world.y = xformed.y + m_Delta.y;
    world.z = xformed.z + m_Delta.z;
    Acquire3DMathEngine()->TransformMatrix(xformed, r2, pos);
    m_Delta.x = world.x - xformed.x;
    m_Delta.y = world.y - xformed.y;
    m_Delta.z = world.z - xformed.z;
    m_Orientation = r2;
    Acquire3DMathEngine()->TransformMatrix(xformed, m_Orientation, pos);
    m_AppliedPos.x = xformed.x + m_Delta.x;
    m_AppliedPos.y = xformed.y + m_Delta.y;
    m_AppliedPos.z = xformed.z + m_Delta.z;
    Matrix quatMatrix;
    Acquire3DMathEngine()->QuaternionToMatrix(quatMatrix, quat);
    Matrix r3;
    Acquire3DMathEngine()->MulMatrix(r3, r2, quatMatrix);
    MathMatrixToQuat(Acquire3DMathEngine(), &m_AppliedQuat, &r3);
    return BitCast<unsigned long>(m_AppliedQuat.z);
}

// The base class's remaining empty methods.
unsigned long CTypedChannel::SetOverlayPos(const Vector* pos) { (void)pos; return 0; }
unsigned long CTypedChannel::SetOverlayExtra(const Matrix* extra) { (void)extra; return 0; }
unsigned long CTypedChannel::AddOverlayPos(const Vector* delta) { (void)delta; return 0; }
float* CTypedChannel::GetSampled() { return nullptr; }
unsigned long CTypedChannel::UpdateDeltaRate(float dt) { (void)dt; return 0; }
// The three Apply bodies below are the same code and share one address.
// Retail: 0x0661b880
unsigned long CScalarTypedChannel::Apply(const float* left, const float* right, double alpha) { return InterpolatePose(m_Sampled, left, right, alpha); }
// Retail: 0x066121a0
float* CScalarTypedChannel::GetSampled() { return m_Sampled; }

// Retail: 0x0661b880
unsigned long CVectorTypedChannel::Apply(const float* left, const float* right, double alpha) { return InterpolatePose(&m_Sampled.x, left, right, alpha); }
// Retail: 0x066121a0
float* CVectorTypedChannel::GetSampled() { return &m_Sampled.x; }

// Retail: 0x0661b880
unsigned long CQuatTypedChannel::Apply(const float* left, const float* right, double alpha) { return InterpolatePose(&m_Sampled.w, left, right, alpha); }
// Retail: 0x066121a0
float* CQuatTypedChannel::GetSampled() { return &m_Sampled.w; }

// ---- Typed-channel construction ---------------------------------------------------------------
// Retail: 0x0661acd0
void CTypedChannel::ResetPlayState()
{
    Time = 0.0f;
    LoopFlags = 0;
    Rate = 1.0f;
    Scale = 1.0f;
    PlayFlags &= ~(CHANNEL_PLAY_FLAG | CHANNEL_BLEND_FLAG | CHANNEL_HOLD_FLAG);
    TranslationScale = 1.0f;
}

// An unbound root channel driven by Owner, then ResetPlayState. Every other member keeps what
// the allocation held.
// Retail: 0x0661ad50
CTypedChannel::CTypedChannel(IChannelOwner* newOwner)
{
    Owner = newOwner;
    BindOut.Kind = BIND_KIND_ROOT;
    BindOut.Instance = INVALID_INSTANCE;
    BindOut.Sink = nullptr;
    BindOut.SinkContext = nullptr;
    Archetype = nullptr;
    ResetPlayState();
}

// As the owner constructor, with no owner and the archetype AddRef'd when non-null.
// Retail: 0x0661acf0
CTypedChannel::CTypedChannel(CChannelArchetypeObject* newArchetype)
{
    Owner = nullptr;
    BindOut.Kind = BIND_KIND_ROOT;
    BindOut.Instance = INVALID_INSTANCE;
    BindOut.Sink = nullptr;
    BindOut.SinkContext = nullptr;
    Archetype = newArchetype;
    if (newArchetype != nullptr)
        newArchetype->AddRef();
    ResetPlayState();
}

// The derived constructors: the scalar channel starts m_JointType at 0xFFFFFFFF; the others
// add nothing.
CScalarTypedChannel::CScalarTypedChannel(IChannelOwner* newOwner) : CTypedChannel(newOwner) { m_JointType = 0xFFFFFFFF; }
CScalarTypedChannel::CScalarTypedChannel(CChannelArchetypeObject* newArchetype) : CTypedChannel(newArchetype) { m_JointType = 0xFFFFFFFF; }
CVectorTypedChannel::CVectorTypedChannel(IChannelOwner* newOwner) : CTypedChannel(newOwner) {}
CVectorTypedChannel::CVectorTypedChannel(CChannelArchetypeObject* newArchetype) : CTypedChannel(newArchetype) {}
CQuatTypedChannel::CQuatTypedChannel(IChannelOwner* newOwner) : CTypedChannel(newOwner) {}
CQuatTypedChannel::CQuatTypedChannel(CChannelArchetypeObject* newArchetype) : CTypedChannel(newArchetype) {}
CPosQuatTypedChannel::CPosQuatTypedChannel(IChannelOwner* newOwner) : CTypedChannel(newOwner) {}
CPosQuatTypedChannel::CPosQuatTypedChannel(CChannelArchetypeObject* newArchetype) : CTypedChannel(newArchetype) {}

// The switch every creation site runs on the type (TYPED_TYPE_*).
CTypedChannel* NewTypedChannelWithOwner(unsigned long type, IChannelOwner* owner)
{
    if (type == TYPED_TYPE_SCALAR)
        return new CScalarTypedChannel(owner);
    if (type == TYPED_TYPE_VECTOR)
        return new CVectorTypedChannel(owner);
    if (type == TYPED_TYPE_QUAT)
        return new CQuatTypedChannel(owner);
    if (type == TYPED_TYPE_POS_QUAT)
        return new CPosQuatTypedChannel(owner);
    if (type == TYPED_TYPE_BASE)
        return new CTypedChannel(owner);
    return nullptr;
}

CTypedChannel* NewTypedChannelWithArchetype(unsigned long type, CChannelArchetypeObject* archetype)
{
    if (type == TYPED_TYPE_SCALAR)
        return new CScalarTypedChannel(archetype);
    if (type == TYPED_TYPE_VECTOR)
        return new CVectorTypedChannel(archetype);
    if (type == TYPED_TYPE_QUAT)
        return new CQuatTypedChannel(archetype);
    if (type == TYPED_TYPE_POS_QUAT)
        return new CPosQuatTypedChannel(archetype);
    if (type == TYPED_TYPE_BASE)
        return new CTypedChannel(archetype);
    return nullptr;
}
