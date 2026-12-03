// The g_ChannelArchetype component: a channel read from the "Channel" node of a file, its frame
// decompression and duration.
//
// Retail: EngBase.dll, Src\EngBase\Channel\channel_arch.cpp.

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

static_assert(offsetof(CChannelArchetypeObject, m_RefCount) == 0x1C, "ChannelArchetype.RefCount");
static_assert(offsetof(CChannelArchetypeObject, m_FrameCount) == 0x04, "ChannelArchetype.FrameCount");
static_assert(offsetof(CChannelArchetypeObject, m_Duration) == 0x18, "ChannelArchetype.Duration");

static_assert(sizeof(CChannelArchetypeObject) == CHANNEL_ARCHETYPE_OBJECT_SIZE,
              "ChannelArchetype object size");

// DAT_0662b10c: live g_ChannelArchetype count (INC in FUN_0661d730, DEC in FUN_0661d750).
static unsigned long g_ChannelArchetypeLive = 0;

// FUN_0661d730: zero +0x10 / +0x14 / +0x18, vtable PTR_LAB_0662952c. No null check.
void CChannelArchetypeObject::InnerCtor()
{
    m_Frames = nullptr;
    m_Stride = 0;
    m_Duration = 0.0f;
    g_ChannelArchetypeLive += 1;
}

// Shared compressed-frame scratch; freed with the last channel archetype.
static unsigned char* g_ChannelFramePool = nullptr;
static unsigned long g_ChannelFramePoolSize = 0;

// FUN_0661d750. The last live archetype also frees the shared frame pool.
void CChannelArchetypeObject::Teardown()
{
    if (m_Frames != nullptr)
        std::free(m_Frames);
    g_ChannelArchetypeLive -= 1;
    if (g_ChannelArchetypeLive == 0 && g_ChannelFramePool != nullptr)
    {
        std::free(g_ChannelFramePool);
        g_ChannelFramePool = nullptr;
        g_ChannelFramePoolSize = 0;
    }
}

// FUN_0661d7a0: Frames (+0x10), Stride (+0x14); time-stamped frames skip their leading time.
const unsigned char* CChannelArchetypeObject::FramePayload(unsigned long index) const
{
    const unsigned long skip = (double)(m_SampleRate) < 0.0 ? 4 : 0;
    return m_Frames + m_Stride * index + skip;
}

// LAB_0661d7e0, IChannelArchetype slot 5: Flags is +0xC. No checks.
Genresult DACOM_API CChannelArchetypeObject::GetFlags(unsigned long* out)
{
    *out = m_Flags;
    return GR_OK;
}

// LAB_0661d800, IChannelArchetype slot 4: Duration is +0x18. No checks.
Genresult DACOM_API CChannelArchetypeObject::GetDuration(float* out)
{
    *out = m_Duration;
    return GR_OK;
}

// The frame-time idiom every g_ChannelArchetype sampler inlines (e.g. FUN_0661d820). A negative
// SampleRate means each frame carries its own time stamp.
double CChannelArchetypeObject::FrameTime(unsigned long index) const
{
    if (!((double)(m_SampleRate) >= 0.0))
    {
        float time = 0.0f;
        std::memcpy(&time, m_Frames + m_Stride * index, sizeof(time));
        return (double)time;
    }
    return (double)((unsigned long long)index) *
           (double)(m_SampleRate);
}

// FUN_0661d820. No checks.
unsigned long CChannelArchetypeObject::FrameIndexAt(float time) const
{
    if ((double)(m_SampleRate) > 0.0)
    {
        const unsigned long last = m_FrameCount - 1;
        const long long truncated = (long long)((double)time /
                                                           (double)(m_SampleRate));
        const unsigned long index = (unsigned long)truncated + 1;
        return last < index ? last : index;
    }
    unsigned long lo = 0;
    unsigned long hi = m_FrameCount - 1;
    unsigned long mid = hi >> 1;
    if (hi == 0)
        return mid;
    do
    {
        if (!(FrameTime(mid) <= (double)time))
            hi = mid;
        else
            lo = mid + 1;
        mid = (hi + lo) >> 1;
    } while (lo < hi);
    return mid;
}

static unsigned long ChannelStrideFromHeader(unsigned long flags, float sampleRate)
{
    unsigned long stride = 0;
    if ((flags & CHANNEL_FLAG_SCALAR) != 0)
        stride = 4;
    if ((flags & CHANNEL_FLAG_POSITION) != 0)
        stride += 0xC;
    if ((flags & CHANNEL_FLAG_QUAT) != 0)
        stride += 0x10;
    if ((flags & CHANNEL_FLAG_SCALAR_ONLY) != 0)
        stride = 4;
    if ((flags & CHANNEL_FLAG_ZERO_POS) != 0)
        stride += 0;
    if ((flags & CHANNEL_FLAG_IDENT_QUAT) != 0)
        stride += 0;
    if ((flags & CHANNEL_FLAG_COMP_QUAT3) != 0)
        stride += 6;
    if ((flags & CHANNEL_FLAG_COMP_AXIS) != 0)
        stride += 6;
    if ((flags & CHANNEL_FLAG_COMP_QUAT4) != 0)
        stride += 8;
    if (sampleRate < 0.0f)
        stride += 4;
    return stride;
}

// LAB_0661d8d0, IChannelArchetype slot 3 (Load). This is not tested.
Genresult DACOM_API CChannelArchetypeObject::Load(IFileSystem* fileSystem)
{
    if (fileSystem == nullptr)
        return GR_INVALID_PARMS;

    EngBaseFileSystemDesc desc;
    FillFileSystemDesc(&desc, g_NameHeader, g_NameDos);
    const int headerHandle = fileSystem->OpenByDesc(reinterpret_cast<FileSystemDesc*>(&desc)); // +0x7C
    if (headerHandle == -1)
        return (Genresult)0xFFFFFFFA;
    unsigned long header[3];
    unsigned long bytesRead = 0;
    const int headerOk = fileSystem->Read((unsigned long)headerHandle, header, 0xC,
                                  &bytesRead, 0); // +0x14
    fileSystem->CloseFile((unsigned long)headerHandle); // +0x10
    if (headerOk == 0 || bytesRead != 0xC)
        return (Genresult)0xFFFFFFFA;

    m_FrameCount = header[0];
    BitCopy(m_SampleRate, header[1]); // file dword, stored as is
    m_Flags = header[2];
    m_Stride = ChannelStrideFromHeader(m_Flags, m_SampleRate);

    desc.dataPath = g_NameFrames;
    const int framesHandle = fileSystem->OpenByDesc(reinterpret_cast<FileSystemDesc*>(&desc)); // +0x7C
    if (framesHandle == -1)
        return (Genresult)0xFFFFFFFA;
    const unsigned long fileSize = fileSystem->GetSize((unsigned long)framesHandle, 0); // +0x28
    if (m_Flags != CHANNEL_FLAG_SCALAR_ONLY && fileSize != m_FrameCount * m_Stride)
    {
        fileSystem->CloseFile((unsigned long)framesHandle); // +0x10
        return GR_GENERIC;
    }
    if ((m_Flags & (CHANNEL_FLAG_ZERO_POS | CHANNEL_FLAG_IDENT_QUAT | CHANNEL_FLAG_COMP_QUAT3 | CHANNEL_FLAG_COMP_AXIS)) != 0 || (m_Flags & CHANNEL_FLAG_COMP_QUAT4) != 0)
    {
        if (fileSize > g_ChannelFramePoolSize)
        {
            g_ChannelFramePool = (unsigned char*)(std::realloc(g_ChannelFramePool, fileSize));
            g_ChannelFramePoolSize = fileSize;
        }
        m_Frames = g_ChannelFramePool;
    }
    else
    {
        m_Frames = (unsigned char*)(std::malloc(fileSize));
    }
    if (m_Frames == nullptr)
        return GR_OUT_OF_MEMORY;
    const int framesOk = fileSystem->Read((unsigned long)framesHandle, m_Frames, fileSize,
                                  &bytesRead, 0); // +0x14
    fileSystem->CloseFile((unsigned long)framesHandle); // +0x10
    if (framesOk == 0 || bytesRead != fileSize)
        return (Genresult)0xFFFFFFFA;

    DecompressFrames();
    const unsigned long last = m_FrameCount - 1;
    if ((double)(m_SampleRate) < 0.0)
    {
        float time = 0.0f;
        std::memcpy(&time, m_Frames + m_Stride * last, sizeof(time));
        m_Duration = time;
    }
    else
    {
        m_Duration = (float)((double)((unsigned long long)last) *
                                            (double)(m_SampleRate));
    }
    return GR_OK;
}

// One output dword of FUN_0661db70.
static void ChannelPutDword(unsigned char*& dst, const void* value)
{
    std::memcpy(dst, value, 4);
    dst += 4;
}

// .data:0662a3c0 (from the PE bytes): the __FILE__ every FDUMP of FUN_0661db70
// (CChannelArchetypeObject::DecompressFrames) pushes.
static const char* const g_FdumpFileChannelArch =
    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\EngBase\\Channel\\channel_arch.cpp";

static void ChannelPutFloat(unsigned char*& dst, float value)
{
    ChannelPutDword(dst, &value);
}

// A packed quaternion component times DAT_0662955c (1/32767). A 16-bit integer times a float is
// exact in a double, so this is the value the FPU holds.
static double ChannelUnpackShort(const unsigned char* src)
{
    short packed = 0;
    std::memcpy(&packed, src, sizeof(packed));
    return (double)packed * (double)SHORT_TO_UNIT;
}

// FUN_0661db70 (called only from g_ChannelArchetype::Load).
void CChannelArchetypeObject::DecompressFrames()
{
    const unsigned long flags = this->m_Flags;
    if ((flags & (CHANNEL_FLAG_ZERO_POS | CHANNEL_FLAG_IDENT_QUAT | CHANNEL_FLAG_COMP_QUAT3 | CHANNEL_FLAG_COMP_AXIS)) == 0 && (flags & CHANNEL_FLAG_COMP_QUAT4) == 0)
        return;
    if ((flags & (CHANNEL_FLAG_SCALAR | CHANNEL_FLAG_SCALAR_ONLY)) != 0)
    {
        EngBaseFdump(FDUMP_FATAL, g_FdumpFileChannelArch, 0x13C, "FATAL",
                     "Cannot uncompress data other than vectors and quaternions");
        return;
    }
    const bool stamp = (double)(m_SampleRate) < 0.0;
    const bool pos = (flags & CHANNEL_FLAG_POSITION) != 0;
    const bool zeroPos = (flags & CHANNEL_FLAG_ZERO_POS) != 0;
    const bool hasPos = pos || zeroPos;
    if (pos && zeroPos)
    {
        EngBaseFdump(FDUMP_FATAL, g_FdumpFileChannelArch, 0x15F, "FATAL",
                     "Inconsistent specification for vector data");
        return;
    }
    const bool quat = (flags & CHANNEL_FLAG_QUAT) != 0;
    const bool ident = (flags & CHANNEL_FLAG_IDENT_QUAT) != 0;
    const bool comp3 = (flags & CHANNEL_FLAG_COMP_QUAT3) != 0;
    const bool axis = (flags & CHANNEL_FLAG_COMP_AXIS) != 0;
    const bool comp4 = (flags & CHANNEL_FLAG_COMP_QUAT4) != 0;
    const bool hasQuat = quat || ident || comp3 || axis || comp4;
    const bool anyPacked = comp3 || axis || comp4;
    if ((quat && ident) || ((quat || ident) && anyPacked) || (comp3 && axis) ||
        (comp3 && comp4) || (axis && comp4))
    {
        EngBaseFdump(FDUMP_FATAL, g_FdumpFileChannelArch, 0x199, "FATAL",
                     "Inconsistent specification for quaternion data");
        return;
    }

    unsigned long words = stamp ? 1 : 0;
    if (hasPos)
        words += 3;
    if (hasQuat)
        words += 4;
    unsigned char* const out =
        (unsigned char*)(std::malloc(m_FrameCount * words * 4));
    this->m_Flags = this->m_Flags & ~CHANNEL_COMPRESS_MASK;
    if (hasPos)
        this->m_Flags = this->m_Flags | CHANNEL_FLAG_POSITION;
    if (hasQuat)
        this->m_Flags = this->m_Flags | CHANNEL_FLAG_QUAT;
    m_Stride = ChannelStrideFromHeader(this->m_Flags, m_SampleRate);

    const unsigned char* src = m_Frames;
    unsigned char* dst = out;
    for (unsigned long frame = 0; frame < m_FrameCount; ++frame)
    {
        if (stamp)
        {
            ChannelPutDword(dst, src);
            src += 4;
        }
        if (hasPos)
        {
            if (pos)
            {
                ChannelPutDword(dst, src);
                ChannelPutDword(dst, src + 4);
                ChannelPutDword(dst, src + 8);
                src += 0xC;
            }
            else if (zeroPos)
            {
                ChannelPutFloat(dst, 0.0f);
                ChannelPutFloat(dst, 0.0f);
                ChannelPutFloat(dst, 0.0f);
            }
            else
            {
                EngBaseFdump(FDUMP_FATAL, g_FdumpFileChannelArch, 0x1F0, "FATAL",
                             "Cannot generate vector data");
            }
        }
        if (!hasQuat)
            continue;
        if (quat)
        {
            ChannelPutDword(dst, src);
            ChannelPutDword(dst, src + 4);
            ChannelPutDword(dst, src + 8);
            ChannelPutDword(dst, src + 0xC);
            src += 0x10;
        }
        else if (ident)
        {
            ChannelPutFloat(dst, 1.0f);
            ChannelPutFloat(dst, 0.0f);
            ChannelPutFloat(dst, 0.0f);
            ChannelPutFloat(dst, 0.0f);
        }
        else if (comp3)
        {
            // X and Y stay on the FPU, Z is rounded to float.
            const double x = ChannelUnpackShort(src);
            const double y = ChannelUnpackShort(src + 2);
            const float z = (float)(ChannelUnpackShort(src + 4));
            src += 6;
            const double sum = (double)z * (double)z + y * y + x * x;
            const float sumStored = (float)sum;
            double w = 0.0;
            if (sum < 1.0)
                w = std::sqrt(1.0 - (double)sumStored);
            ChannelPutFloat(dst, (float)w);
            ChannelPutFloat(dst, (float)x);
            ChannelPutFloat(dst, (float)y);
            ChannelPutFloat(dst, z);
        }
        else if (axis)
        {
            // Z is stored as float and the FPU value multiplied by it.
            const double x = ChannelUnpackShort(src);
            const double y = ChannelUnpackShort(src + 2);
            const double zFull = ChannelUnpackShort(src + 4);
            const float z = (float)zFull;
            src += 6;
            const double sum = zFull * (double)z + y * y + x * x;
            if (sum > 0.0)
            {
                const double length = std::sqrt(sum);
                const double sine = std::sin((double)(3.1415927f) * length * 0.5);
                const float sineStored = (float)sine;
                const float scale = (float)(sine / length);
                const double w = std::sqrt(1.0 - (double)sineStored *
                                                     (double)sineStored);
                ChannelPutFloat(dst, (float)w);
                ChannelPutFloat(dst, (float)(x * (double)scale));
                ChannelPutFloat(dst, (float)(y * (double)scale));
                ChannelPutFloat(dst, (float)((double)scale *
                                                        (double)z));
            }
            else
            {
                ChannelPutFloat(dst, 1.0f);
                ChannelPutFloat(dst, (float)x);
                ChannelPutFloat(dst, (float)y);
                ChannelPutFloat(dst, z);
            }
        }
        else if (comp4)
        {
            // X and Y stay on the FPU, Z is rounded to float, W is stored as float and the FPU
            // value multiplied by it. Only the first output uses the unrounded Mid.
            const double x = ChannelUnpackShort(src);
            const double y = ChannelUnpackShort(src + 2);
            const float z = (float)(ChannelUnpackShort(src + 4));
            const double wFull = ChannelUnpackShort(src + 6);
            const float w = (float)wFull;
            src += 8;
            const double sum = wFull * (double)w +
                               (double)z * (double)z + y * y + x * x;
            const double mid = (3.0 - sum) * 0.5;
            const float midStored = (float)mid;
            ChannelPutFloat(dst, (float)(mid * x));
            ChannelPutFloat(dst, (float)((double)midStored * y));
            ChannelPutFloat(dst, (float)((double)midStored *
                                                    (double)z));
            ChannelPutFloat(dst, (float)((double)midStored *
                                                    (double)w));
        }
        else
        {
            EngBaseFdump(FDUMP_FATAL, g_FdumpFileChannelArch, 0x28E, "FATAL",
                         "Cannot generate quaternion data");
        }
    }
    m_Frames = out;
}

// LAB_0661e1a0, IChannelArchetype slot 6.
Genresult DACOM_API CChannelArchetypeObject::Sample(float time, const unsigned char** outA,
                                                     const unsigned char** outB, float* alpha)
{
    float duration = 0.0f;
    GetDuration(&duration);
    if (!((double)time >= 0.0))
        return GR_INVALID_PARMS;
    if (!(time <= duration))
        return GR_INVALID_PARMS;
    const unsigned long hi = FrameIndexAt(time);
    const double timeHi = FrameTime(hi);
    if (!(timeHi > (double)time))
    {
        const unsigned char* payload = FramePayload(hi);
        *outB = payload;
        *outA = payload;
        *alpha = 0.0f;
        return GR_OK;
    }
    const unsigned long lo = hi - 1;
    const double timeLo = FrameTime(lo);
    *alpha = (float)(((double)time - timeLo) / (timeHi - timeLo));
    *outA = FramePayload(lo);
    *outB = FramePayload(hi);
    return GR_OK;
}

// LAB_0661e2e0, IChannelArchetype slot 8: the first or the last frame.
Genresult DACOM_API CChannelArchetypeObject::GetFrame(unsigned char last, const unsigned char** out)
{
    long index = 0;
    if (last != 0)
    {
        index = (long)(m_FrameCount - 1);
        if (index < 0)
            return GR_GENERIC;
    }
    *out = FramePayload((unsigned long)index);
    return GR_OK;
}

// LAB_0661e310, IChannelArchetype slot 10.
Genresult DACOM_API CChannelArchetypeObject::CollectAt(float time, float* outKeys,
                                                        unsigned long capacity, unsigned long* count)
{
    *count = 0;
    if (m_Flags != CHANNEL_FLAG_SCALAR_ONLY)
        return GR_GENERIC;
    Genresult result = GR_OK;
    for (unsigned long index = 0; index < m_FrameCount; ++index)
    {
        if (FrameTime(index) != (double)time)
            continue;

        if (*count < capacity)
        {
            outKeys[*count * 2] = time;
            const unsigned long key = RelocatedKey(index);
            std::memcpy(outKeys + *count * 2 + 1, &key, sizeof(key));
        }
        else
            result = GR_GENERIC;
        *count += 1;
    }
    return result;
}

// FUN_0661e3d0: the payload dword is an offset past the end of the frame block (FrameCount
// at +4). No checks.
unsigned long CChannelArchetypeObject::RelocatedKey(unsigned long index) const
{
    const unsigned char* payload = FramePayload(index);
    unsigned long reloc = 0;
    std::memcpy(&reloc, payload, sizeof(reloc));
    return m_Stride * m_FrameCount + (unsigned long)(m_Frames) +
           reloc;
}

// .rdata:06629560 / 06629564 (PE bytes 95 BF D6 B3 / 95 BF D6 33): -1e-7f and +1e-7f.
static const float CHANNEL_TIME_EPS_NEG = -1.0000000116860974e-07f;
static const float CHANNEL_TIME_EPS_POS = 1.0000000116860974e-07f;

// LAB_0661e400, IChannelArchetype slot 9.
Genresult DACOM_API CChannelArchetypeObject::CollectRange(float time0, float time1, float* outKeys,
                                                          unsigned long capacity, unsigned long* count)
{
    *count = 0;
    if (m_Flags != CHANNEL_FLAG_SCALAR_ONLY)
        return GR_GENERIC;
    float duration = 0.0f;
    GetDuration(&duration);
    const float durEps = duration + CHANNEL_TIME_EPS_POS;
    if (!(time0 >= CHANNEL_TIME_EPS_NEG) || !(time0 <= durEps))
        return GR_INVALID_PARMS;
    if (!(time1 >= CHANNEL_TIME_EPS_NEG) || !(time1 <= durEps))
        return GR_INVALID_PARMS;
    if (time0 == time1)
        return GR_INVALID_PARMS;

    long start = BitCast<long>(time0);
    long stop = BitCast<long>(durEps);
    long step = 1;
    if (time0 < time1)
    {
        for (long index = 0; index < (long)(m_FrameCount); ++index)
        {
            const double frameTime = this->FrameTime((unsigned long)index);
            if (frameTime <= (double)time0)
                start = index;
            if (!(frameTime < (double)time1))
                break;
            stop = index;
        }
        start += 1;
        stop += 1;
    }
    else
    {
        step = -1;
        for (long index = (long)(m_FrameCount) - 1; index >= 0; --index)
        {
            const double frameTime = this->FrameTime((unsigned long)index);
            if (frameTime >= (double)time0)
                start = index;
            if (!(frameTime > (double)time1))
                break;
            stop = index;
        }
        start -= 1;
        stop -= 1;
    }

    while (start != stop)
    {
        if (*count < capacity)
        {
            outKeys[*count * 2] =
                (float)(this->FrameTime((unsigned long)start));
            const unsigned long key = RelocatedKey((unsigned long)start);
            std::memcpy(outKeys + *count * 2 + 1, &key, sizeof(key));
        }
        start += step;
        *count += 1;
    }
    return GR_OK;
}

// LAB_0661e670, IChannelArchetype slot 7.
Genresult DACOM_API CChannelArchetypeObject::SamplePair(float time, const unsigned char** outLo,
                                                         const unsigned char** outHi, float* timeLo,
                                                         float* timeHi, float* alpha)
{
    float duration = 0.0f;
    GetDuration(&duration);
    if (!((double)time >= 0.0))
        return GR_INVALID_PARMS;
    if (!(time <= duration))
        return GR_INVALID_PARMS;
    const unsigned long hi = FrameIndexAt(time);
    const double frameTime = this->FrameTime(hi);
    if (!(frameTime > (double)time))
    {
        const unsigned char* payload = FramePayload(hi);
        *outHi = payload;
        *outLo = payload;
        const double again = this->FrameTime(hi);
        *timeHi = (float)again;
        *timeLo = (float)again;
        *alpha = 0.0f;
        return GR_OK;
    }
    const unsigned long lo = hi - 1;
    *timeLo = (float)(this->FrameTime(lo));
    *timeHi = (float)frameTime;
    *alpha = (float)(((double)time - (double)(*timeLo)) /
                                (frameTime - (double)(*timeLo)));
    *outLo = FramePayload(lo);
    *outHi = FramePayload(hi);
    return GR_OK;
}

// LAB_0661e800. No null checks of Desc / Out.
Genresult DACOM_API CChannelArchetypeFactory::CreateInstance(Aggdesc* desc, void** out)
{
    if (desc->size != AGG_DESC_SIZE_CHANNEL_ARCHETYPE ||
        std::strcmp(desc->interfaceName, m_Name) != 0)
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }

    CChannelArchetypeObject* object =
        static_cast<CChannelArchetypeObject*>(std::calloc(1, sizeof(CChannelArchetypeObject)));
    if (object == nullptr)
    {
        *out = nullptr;
        return GR_OUT_OF_MEMORY;
    }
    new (object) CChannelArchetypeObject();
    object->InnerCtor();
    object->m_RefCount = 1;
    const int hookResult = EngBaseAggregationHook(desc);
    if (hookResult != 0)
    {
        object->Teardown();
        std::free(object);
        *out = nullptr;
        return (Genresult)hookResult;
    }
    *out = object;
    return (Genresult)hookResult;
}

// LAB_0661e8e0: the {iid, offset} table at 066295a4 has the one entry.
Genresult DACOM_API CChannelArchetypeObject::QueryInterface(const char* iid, void** out)
{
    if (std::strcmp(Iids::g_ChannelArchetype, iid) != 0)
    {
        *out = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    AddRef();
    *out = this;
    return GR_OK;
}

// LAB_0661e990: count at +0x1C.
unsigned long DACOM_API CChannelArchetypeObject::AddRef()
{
    m_RefCount += 1;
    return m_RefCount;
}

// FUN_0661e9a0: at zero the count is reset to 1 before teardown. No null check.
unsigned long DACOM_API CChannelArchetypeObject::Release()
{
    if (m_RefCount != 0)
        m_RefCount -= 1;
    if (m_RefCount != 0)
        return m_RefCount;

    m_RefCount = 1;
    Teardown();
    std::free(this);
    return 0;
}
