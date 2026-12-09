// One stream of the streaming sound component (StreamingSound): opening a WAV or MP3 file through
// the file system, ACM decoding, and keeping its DirectSound buffer filled through the states
// idle, ready, priming, playing, draining and ended. Declared in SoundStreamerInternal.h.
//
// Retail: SoundStreamer.dll, Src\SoundStreamer\NewStream.cpp.

#include "SoundStreamerInternal.h"
#include "ReadFile/ReadFile.h"
#include "Port/TextOrEmpty.h"

#include <cstring>
#include <mmsystem.h>

// Helpers local to this file.
namespace
{
    // Retail copies inline or with memcpy, with no pointer tests.
    void CopyBytes(void* dest, const void* src, unsigned long count)
    {
        memcpy(dest, src, count);
    }

    // Only when the count is non-zero; no pointer test.
    void ZeroBytes(void* dest, unsigned long count)
    {
        if (count == 0)
            return;
        memset(dest, 0, count);
    }

    // No zero test on the block size.
    unsigned long AlignDown(unsigned long value, unsigned long align)
    {
        return (value / align) * align;
    }

    unsigned long AlignUp(unsigned long value, unsigned long align)
    {
        if (align == 0)
            return 0;
        return ((value + align - 1) / align) * align;
    }
} // namespace

// No handle test.
// Retail: 0x06ef1d10
void StreamingSound::Start()
{
    if (m_WantPlay == 0)
        m_WantPlay = 1;
    if (m_State == STREAM_READY || m_State == STREAM_ENDED || m_State == STREAM_STOPPED)
        m_State = STREAM_PRIMING;
}

// The value is stored before the buffer test.
// Retail: 0x06ef1d50
void StreamingSound::SetVolume(long value)
{
    m_Volume = value;
    if (m_Buffer != nullptr)
        m_Buffer->SetVolume(value);
}

// As SetVolume, for the pan.
// Retail: 0x06ef1da0
void StreamingSound::SetPan(long value)
{
    m_Pan = value;
    if (m_Buffer != nullptr)
        m_Buffer->SetPan(value);
}

// The buffer's value when it answers, else the cached +0x88.
// Retail: 0x06ef1d70
long StreamingSound::QueryBufferVolume()
{
    if (m_Buffer != nullptr)
    {
        long queried = 0;
        if (m_Buffer->GetVolume(&queried) >= 0)
            return queried;
    }
    return m_Volume;
}

// Retail: 0x06ef1dc0
long StreamingSound::QueryBufferPan()
{
    if (m_Buffer != nullptr)
    {
        long queried = 0;
        if (m_Buffer->GetPan(&queried) >= 0)
            return queried;
    }
    return m_Pan;
}

// The 0x110 stream handle ctor. No null test on Name. Retail leaves
// +0xAC..+0xB4 and +0xEA unwritten (operator new memory); the port's calloc gives 0, and
// none of them is read before LoadWav / the decoder writes it.
// Retail: 0x06ef1200
void StreamingSound::Construct(const char* name, IDAComponent* fs)
{
    const size_t nameLen = strlen(name);
    m_Path = static_cast<char*>(malloc(nameLen + 1));
    memcpy(m_Path, name, nameLen + 1);
    m_PathLen = (unsigned long)nameLen;
    m_PathCap = (unsigned long)(nameLen + 1);
    m_FileSystem = fs;
    if (fs != nullptr)
        fs->AddRef();
    m_FileHandle = 0xFFFFFFFF;
    m_MapHandle = 0xFFFFFFFF;
    m_FactSamples = 0xFFFFFFFF;
    m_EncoderDelayBytes = -1;
}

unsigned long StreamingSound::PcmFrameBytes()
{
    const unsigned long bits = (unsigned long)m_PcmBits;
    const unsigned long channels = (unsigned long)m_PcmChannels;
    const long product = (long)(bits * channels);
    return (unsigned long)((product + (product >> 31 & 7)) >> 3);
}

unsigned char StreamingSound::DecodeHeapExhausted()
{
    if (m_DecodeHeap == nullptr)
        return 1;
    if (m_DecodeRead < m_DecodeFilled)
        return 0;
    return 1;
}

// Retail: 0x06ef28c0
unsigned char* StreamingSound::PeekMapped(unsigned long offset, unsigned long size)
{
    // Unsigned range check; no view test.
    if (m_MapHandle == 0xFFFFFFFF)
        return nullptr;
    if (offset + size > m_MappedSize)
        return nullptr;
    return m_MappedView + offset;
}

// Retail: 0x06ef2850
unsigned char StreamingSound::MapFileView()
{
    if (m_FileSystem == nullptr)
        return 0;
    IFileSystem* fs = static_cast<IFileSystem*>(m_FileSystem);
    // +0x3C CreateFileMappingA-like, +0x40 MapViewOfFile-like, +0x28 GetSize
    const unsigned long map =
        (unsigned long)fs->CreateMapping(m_FileHandle, 0, 2, 0, 0, 0);
    m_MapHandle = map;
    if (map == 0xFFFFFFFF)
        return 0;
    const unsigned long view = (unsigned long)fs->MapFileView(map, 4, 0, 0, 0);
    m_MappedView = reinterpret_cast<unsigned char*>(view);
    m_MappedSize = fs->GetSize(m_FileHandle, 0);
    m_ReadCursor = 0;
    return m_MappedView != nullptr ? 1 : 0;
}

void StreamingSound::OpenNestedWavFile()
{
    if (m_Path == nullptr || m_Path[0] == 0)
    {
        m_FileHandle = 0;
        return;
    }
    FileSystemDesc desc;
    desc.Init(m_Path, "FileSystem");
    m_FileHandle = static_cast<IFileSystem*>(m_FileSystem) // +0x7C
                             ->OpenByDesc(&desc);
}

// retail FUN_06ef1040 — play cursor, not the buffer pointer
unsigned long StreamingSound::GetPlayCursor()
{
    if (m_State != STREAM_PRIMING && m_State != STREAM_PLAYING && m_State != STREAM_DRAINING)
        return 0;
    if (m_Buffer == nullptr)
        return 0;
    DWORD play = 0;
    const HRESULT hr = m_Buffer->GetCurrentPosition(&play, nullptr);
    if (hr < 0)
        return 0;
    return play;
}

// Retail: 0x06ef1080
unsigned long StreamingSound::GetBufferedBytes()
{
    const unsigned long play = GetPlayCursor();
    const unsigned long write = m_WriteCursor;
    if (write >= play)
        return write - play;
    return (m_BufferBytes - play) + write;
}

// Retail: 0x06ef10b0
unsigned long StreamingSound::ComputeLockFree(unsigned long* lock1, unsigned long* lock2)
{
    *lock1 = 0;
    *lock2 = 0;
    if (m_State != STREAM_PRIMING && m_State != STREAM_PLAYING)
        return 0;
    const unsigned long play = GetPlayCursor();
    const unsigned long write = m_WriteCursor;
    if (write < play)
    {
        *lock1 = play - write;
        return *lock1;
    }
    if (write < m_BufferBytes)
    {
        *lock1 = m_BufferBytes - write;
        *lock2 = play;
        return *lock1 + *lock2;
    }
    *lock1 = play;
    return *lock1;
}

// Retail: 0x06ef23c0
unsigned char StreamingSound::LockBufferRegion(unsigned long want)
{
    // Want == 0 or a failed Lock (no buffer test) clears only the two pointers; the byte
    // counts are left as they are.
    if (m_WriteCursor >= m_BufferBytes)
        m_WriteCursor = 0;
    if (want != 0)
    {
        const HRESULT hr = m_Buffer->Lock(m_WriteCursor, want, &m_LockPtr1,
                                                &m_LockBytes1, &m_LockPtr2,
                                                &m_LockBytes2, 0);
        if (hr >= 0)
            return 1;
    }
    m_LockPtr1 = nullptr;
    m_LockPtr2 = nullptr;
    return 0;
}

// Retail: 0x06ef22d0
unsigned long StreamingSound::TrimEncoderDelay(unsigned char* dest, unsigned long count)
{
    long delay = m_EncoderDelayBytes;
    if (delay > 0)
    {
        if (delay < (long)count)
        {
            const unsigned long skip = (unsigned long)delay;
            memmove(dest, dest + skip, count - skip);
            m_EncoderDelayBytes = 0;
            count -= skip;
        }
        else
        {
            m_EncoderDelayBytes = delay - (long)count;
            count = 0;
        }
    }
    if (m_FactSamples != 0xFFFFFFFF)
    {
        const unsigned long limit = PcmFrameBytes() * m_FactSamples;
        if ((long)(m_EmittedPcm + count) >= (long)limit)
        {
            count = limit - m_EmittedPcm;
            m_AcmHeader.cbSrcLengthUsed = m_DataSize - m_DataCursor;
            if (m_Loop != 0)
                ReopenAcmStream();
            m_DecodeRead = 0;
            m_DecodeFilled = 0;
            m_EncoderDelayBytes = -1;
        }
    }
    m_EmittedPcm += count;
    return count;
}

// Retail: 0x06ef2440
unsigned long StreamingSound::UnlockAdvance(unsigned long used1, unsigned long used2)
{
    if (m_LockPtr1 == nullptr)
        return 0;
    unsigned long trimmed1 = 0;
    unsigned long trimmed2 = 0;
    if (used1 != 0)
        trimmed1 = TrimEncoderDelay(static_cast<unsigned char*>(m_LockPtr1), used1);
    if (used2 != 0)
    {
        if (m_EncoderDelayBytes != -1)
            trimmed2 = TrimEncoderDelay(static_cast<unsigned char*>(m_LockPtr2), used2);
    }
    // No buffer test.
    m_Buffer->Unlock(m_LockPtr1, trimmed1, m_LockPtr2, trimmed2);
    m_LockPtr1 = nullptr;
    m_LockPtr2 = nullptr;
    if (trimmed2 == 0)
    {
        m_WriteCursor += trimmed1;
        return trimmed1;
    }
    m_WriteCursor = trimmed2;
    return trimmed1 + trimmed2;
}

// Retail: 0x06ef1fb0
void StreamingSound::PrepareAcmSource(unsigned long want)
{
    if (want < m_DecodeOutSize)
        want = m_DecodeOutSize;
    if (m_DataCursor >= m_DataSize)
    {
        m_DataCursor = 0;
        m_EmittedPcm = 0;
        m_DecodeRead = 0;
        m_DecodeFilled = 0;
    }
    unsigned long remain = m_DataSize - m_DataCursor;
    if (remain < want)
        want = remain;
    if (want == 0)
        return;
    m_AcmHeader.pbSrc = m_DataPtr + m_DataCursor;
    m_AcmHeader.cbSrcLength = want;
    m_AcmHeader.cbSrcLengthUsed = 0;
}

// Retail: 0x06ef2190
unsigned char StreamingSound::AcmConvertBlock(void* dest, unsigned long destBytes)
{
    m_AcmHeader.cbSrcLengthUsed = 0;
    m_AcmHeader.cbDstLengthUsed = 0;
    if (m_AcmStream == nullptr)
        return 0;
    // -1 passes through; both divisions are unguarded.
    unsigned long srcWant = 0;
    if (destBytes == 0xFFFFFFFF)
        srcWant = 0xFFFFFFFF;
    else
    {
        srcWant = m_AlignedSize * destBytes / m_BytesPerSec;
        srcWant = AlignDown(srcWant, m_DecodeOutSize);
    }
    PrepareAcmSource(srcWant);
    if (m_AcmHeader.pbSrc == nullptr || m_AcmHeader.cbSrcLength == 0)
        return 0;
    WAVEFORMATEX* fmt = m_FmtBlob;
    if (fmt->wFormatTag == WAVE_FORMAT_MPEGLAYER3 &&
        m_AcmHeader.pbSrc == m_DataPtr && m_EncoderDelayBytes == -1)
        m_EncoderDelayBytes = (long)(PcmFrameBytes() * m_TrimSamples);
    m_AcmHeader.cbDstLength = destBytes;
    m_AcmHeader.pbDst = static_cast<LPBYTE>(dest);
    unsigned long flags = 0x24;
    if (m_AcmHeader.pbSrc == m_DataPtr)
        flags = 0x14;
    const unsigned long srcEnd = m_DataCursor + m_AcmHeader.cbSrcLength;
    if (srcEnd >= m_DataSize && m_AcmHeader.cbSrcLength > m_DecodeOutSize)
    {
        unsigned long reduced = m_AcmHeader.cbSrcLength - m_DecodeOutSize;
        if (reduced < m_DecodeOutSize)
            reduced = m_DecodeOutSize;
        m_AcmHeader.cbSrcLength = reduced;
    }
    acmStreamPrepareHeader(m_AcmStream, &m_AcmHeader, 0);
    const MMRESULT convertHr =
        acmStreamConvert(m_AcmStream, &m_AcmHeader, flags);
    const MMRESULT unprepHr =
        acmStreamUnprepareHeader(m_AcmStream, &m_AcmHeader, 0);
    if (convertHr == 0 && unprepHr == 0)
        return 1;
    return 0;
}

// Retail: 0x06ef2020
void StreamingSound::ReopenAcmStream()
{
    if (m_AcmStream == nullptr)
        return;
    acmStreamClose(m_AcmStream, 0);
    m_AcmStream = nullptr;
    WAVEFORMATEX* src = m_FmtBlob;
    WAVEFORMATEX* dst = reinterpret_cast<WAVEFORMATEX*>(&m_PcmTag);
    if (acmStreamOpen(&m_AcmStream, g_FraunhoferDriver, src, dst, nullptr, 0, 0,
                      ACM_STREAMOPENF_NONREALTIME) != 0)
        Fdump(FDUMP_ERROR, 0x3FD, "StreamingSound: unable to re-open stream");
}

// Retail: 0x06ef1ee0
void StreamingSound::SilenceLocked()
{
    if (m_SilenceBytes == 0)
        return;
    const unsigned long buffered = GetBufferedBytes();
    if (m_BufferBytes - buffered < m_SilenceBytes)
        return;
    if (LockBufferRegion(m_SilenceBytes) == 0)
    {
        m_SilenceBytes = 0;
        return;
    }
    ZeroBytes(m_LockPtr1, m_LockBytes1);
    ZeroBytes(m_LockPtr2, m_LockBytes2);
    // No buffer test.
    m_Buffer->Unlock(m_LockPtr1, m_LockBytes1, m_LockPtr2,
                           m_LockBytes2);
    m_LockPtr1 = nullptr;
    m_LockPtr2 = nullptr;
    m_SilenceBytes = 0;
}

// Retail: 0x06ef2090
void StreamingSound::AdvanceSourceOrDrain(unsigned long used)
{
    m_DataCursor += used;
    if (m_DataCursor < m_DataSize)
        return;
    if (m_Loop != 0)
    {
        ReopenAcmStream();
        if (DecodeHeapExhausted() == 0)
            return;
        if (m_EncoderDelayBytes != -1)
            m_EncoderDelayBytes = -1;
        m_DataCursor = 0;
        m_EmittedPcm = 0;
        return;
    }
    if (DecodeHeapExhausted() == 0)
    {
        m_DrainEndCursor = 0xFFFFFFFF;
        return;
    }
    m_State = STREAM_DRAINING;
    m_DrainStartCursor = GetPlayCursor();
    m_DrainEndCursor = m_WriteCursor;
    m_SilenceBytes = m_BytesPerSec >> 2;
    SilenceLocked();
    m_EncoderDelayBytes = -1;
}

unsigned long StreamingSound::CopyHeapIntoLocks(unsigned long lock1, unsigned long lock2)
{
    unsigned long copied1 = 0;
    if (m_DecodeHeap != nullptr)
    {
        unsigned long avail = m_DecodeFilled - m_DecodeRead;
        unsigned long take = lock1;
        if (avail < take)
            take = avail;
        if (take != 0)
        {
            CopyBytes(m_LockPtr1, m_DecodeHeap + m_DecodeRead, take);
            m_DecodeRead += take;
            copied1 = take;
        }
    }
    unsigned long copied2 = 0;
    if (m_DecodeHeap != nullptr)
    {
        unsigned long avail = m_DecodeFilled - m_DecodeRead;
        unsigned long take = lock2;
        if (avail < take)
            take = avail;
        if (take != 0)
        {
            CopyBytes(m_LockPtr2, m_DecodeHeap + m_DecodeRead, take);
            m_DecodeRead += take;
            copied2 = take;
        }
    }
    m_LockBytes1 = copied1;
    m_LockBytes2 = copied2;
    return copied1 + copied2;
}

// Retail: 0x06ef1df0
unsigned long StreamingSound::FillPcmLocked(unsigned long want)
{
    unsigned long copied = 0;
    if (want == 0)
        return 0;
    while (copied < want)
    {
        unsigned long lock1 = 0;
        unsigned long lock2 = 0;
        unsigned long freeValue = ComputeLockFree(&lock1, &lock2);
        unsigned long take = want - copied;
        if (freeValue < take)
            take = freeValue;
        const unsigned long remain = m_DataSize - m_DataCursor;
        if (remain < take)
            take = remain;
        if (take == 0)
            return copied;
        if (LockBufferRegion(take) == 0)
            return copied;
        unsigned char* src = m_DataPtr + m_DataCursor;
        CopyBytes(m_LockPtr1, src, m_LockBytes1);
        if (m_LockBytes2 != 0)
            CopyBytes(m_LockPtr2, src + m_LockBytes1, m_LockBytes2);
        const unsigned long used =
            UnlockAdvance(m_LockBytes1, m_LockBytes2);
        AdvanceSourceOrDrain(used);
        copied += used;
    }
    return copied;
}

// Retail: 0x06ef24f0
void StreamingSound::FillAcmBlock(unsigned long want)
{
    if (m_AcmStream == nullptr || want == 0)
        return;
    if (m_WriteCursor >= m_BufferBytes)
        m_WriteCursor = 0;
    if (m_DecodeHeap != nullptr && m_DecodeRead < m_DecodeFilled)
    {
        if (LockBufferRegion(want) == 0)
            return;
        CopyHeapIntoLocks(m_LockBytes1, m_LockBytes2);
        // The amount written (after the encoder-delay trim) comes off the request, not the
        // bytes copied out of the heap.
        const unsigned long written =
            UnlockAdvance(m_LockBytes1, m_LockBytes2);
        if (m_AcmHeader.cbSrcLengthUsed != 0)
        {
            AdvanceSourceOrDrain(m_AcmHeader.cbSrcLengthUsed);
            m_AcmHeader.cbSrcLengthUsed = 0;
        }
        if (m_DecodeHeap != nullptr && m_DecodeRead < m_DecodeFilled)
            return;
        want -= written;
    }
    if (want == 0)
        return;
    if (LockBufferRegion(want) == 0)
        return;
    // A lock smaller than the decode heap converts into the heap and copies out; otherwise
    // the convert goes straight into the first lock region. A failed convert only clears the
    // success byte.
    unsigned char ok = 1;
    if (m_LockBytes1 < m_DecodeCap)
    {
        if (AcmConvertBlock(m_DecodeHeap, m_DecodeCap) == 0)
            ok = 0;
        const unsigned long produced = m_AcmHeader.cbDstLengthUsed;
        if (produced != 0)
        {
            m_DecodeRead = 0;
            m_DecodeFilled = produced;
            CopyHeapIntoLocks(m_LockBytes1, m_LockBytes2);
            m_AcmHeader.cbDstLengthUsed = m_LockBytes1 + m_LockBytes2;
        }
        else
        {
            m_LockBytes1 = 0;
            m_LockBytes2 = 0;
        }
    }
    else
    {
        if (AcmConvertBlock(m_LockPtr1, m_LockBytes1) == 0)
            ok = 0;
        m_LockBytes1 = m_AcmHeader.cbDstLengthUsed;
        m_LockBytes2 = 0;
    }
    UnlockAdvance(m_LockBytes1, m_LockBytes2);
    if (ok == 0)
        return;

    if (m_AcmHeader.cbSrcLengthUsed != 0)
    {
        AdvanceSourceOrDrain(m_AcmHeader.cbSrcLengthUsed);
        m_AcmHeader.cbSrcLength = 0;
        m_AcmHeader.cbSrcLengthUsed = 0;
    }
    m_AcmHeader.cbDstLength = 0;
    m_AcmHeader.cbDstLengthUsed = 0;
}

// Retail: 0x06ef27a0
void StreamingSound::Fill(unsigned long want)
{
    if (m_State != STREAM_PRIMING && m_State != STREAM_PLAYING)
        return;
    unsigned long lock1 = 0;
    unsigned long lock2 = 0;
    const unsigned long freeValue = ComputeLockFree(&lock1, &lock2);
    if (freeValue < m_DecodeFilled)
        return;
    if (freeValue < want)
        want = freeValue;
    if (want == 0)
        return;
    if (m_AcmStream != nullptr)
        FillAcmBlock(want);
    else
        FillPcmLocked(want);
}

// Retail: 0x06ef1990
void StreamingSound::Stop()
{
    m_WantPlay = 0;
    if (m_State == STREAM_PRIMING || m_State == STREAM_PLAYING || m_State == STREAM_DRAINING)
    {
        if (m_Buffer != nullptr)
            m_Buffer->Stop();
        m_State = STREAM_STOPPED;
    }
}

// retail FUN_06ef19d0 (thiscall, no return value). The port is x87 (/arch:IA32): the double
// operands are exact widenings, the division is the same single rounding step as retail, and
// the float locals are retail's FSTP float points (see docs/re/audio.md).
void StreamingSound::PrefillAndPlay()
{
    m_State = STREAM_PRIMING;
    m_WantPlay = 1;
    // Threshold (+0xC4) clamped to 1.0, compared as a double.
    float thresh = m_Threshold;
    if (thresh > 1.0)
        thresh = 1.0f;
    unsigned long buffered = GetBufferedBytes();
    // The rate is rounded to float first. No zero-rate guard: buffered/0 is inf or NaN, and
    // both go on to Play.
    const float byteRate = (float)(unsigned long long)m_BytesPerSec;
    const double seconds =
        (double)(unsigned long long)buffered / (double)byteRate;
    if (seconds < (double)thresh)
    {
        const unsigned long block = m_PcmBlock; // +0xE4
        unsigned long want = 0;
        if (block != 0)
        {
            // The product of two floats is exact in double.
            const unsigned long raw = (unsigned long)(
                (long long)((double)byteRate * (double)thresh));
            want = ((raw + block - 1) / block) * block;
        }
        Fill(want);
        // Clamped to 0.25 and kept on the FPU.
        float waitThresh = m_Threshold;
        if (waitThresh > 0.25)
            waitThresh = 0.25f;
        buffered = GetBufferedBytes();
        // This division is by the signed rate. Equal or unordered plays.
        const double seconds2 = (double)(unsigned long long)buffered /
                                (double)(long)m_BytesPerSec;
        if ((double)waitThresh > seconds2)
            return;
    }
    if (m_Buffer == nullptr)
    {
        m_State = STREAM_IDLE;
        Fdump(FDUMP_ERROR, 0x265, "StreamingSound: invalid sound buffer");
        return;
    }
    const HRESULT hr = m_Buffer->Play(0, 0, DSBPLAY_LOOPING);
    if (hr != 0)
    {
        m_State = STREAM_IDLE;
        Fdump(FDUMP_ERROR, 0x25F, "StreamingSound: failed to play");
        return;
    }
    if (m_State == STREAM_PRIMING)
        m_State = STREAM_PLAYING;
}

// Retail: 0x06ef1b70
unsigned char StreamingSound::Pump()
{
    if (m_State == STREAM_PRIMING)
    {
        if (m_WantPlay != 0)
            PrefillAndPlay();
    }
    else if (m_State == STREAM_ENDED || m_State == STREAM_STOPPED)
        m_WantPlay = 0;
    else if (m_State == STREAM_DRAINING)
    {
        if (m_Buffer == nullptr)
        {
            Fdump(FDUMP_ERROR, 0x282, "StreamingSound: missing buffer?");
            m_State = STREAM_ENDED;
            return 0;
        }
        if (m_DrainEndCursor == 0xFFFFFFFF && DecodeHeapExhausted() != 0)
            m_DrainEndCursor = m_WriteCursor;
        DWORD play = 0;
        const HRESULT hr = m_Buffer->GetCurrentPosition(&play, nullptr);
        unsigned char inside = 0;
        if (hr >= 0)
        {
            const unsigned long startMark = m_DrainStartCursor;
            const unsigned long endMark = m_DrainEndCursor;
            if (startMark > endMark)
            {
                if (play < endMark || play >= startMark)
                    inside = 1;
            }
            else if (play >= startMark && play < endMark)
                inside = 1;
        }
        else
            Fdump(FDUMP_ERROR, 0x2AF, "StreamingSound: failed to get play position");
        if (hr >= 0 && inside != 0)
        {
            if (m_SilenceBytes != 0)
                SilenceLocked();
        }
        else
        {
            Stop();
            m_State = STREAM_ENDED;
        }
    }
    // No buffer test.
    if (m_State == STREAM_PRIMING || m_State == STREAM_PLAYING || m_State == STREAM_DRAINING)
    {
        m_Buffer->SetVolume(m_Volume);
        m_Buffer->SetPan(m_Pan);
        return 1;
    }
    return 0;
}

void StreamingSound::ReleaseResources()
{
    // The teardown + dtor sequence every retail delete site runs (FUN_06ef1120, FUN_06ef3910,
    // FUN_06ef3ea0, FUN_06ef3ec0); the caller frees the 0x110 block. No null test on the handle.
    m_BufferReady = 0;
    if (m_Buffer != nullptr)
    {
        m_Buffer->Stop();
        m_Buffer->Release();
        m_Buffer = nullptr;
    }
    m_DataPtr = nullptr;
    m_FmtBlob = nullptr;
    if (m_FileSystem != nullptr)
    {
        IFileSystem* fs = static_cast<IFileSystem*>(m_FileSystem);
        if (m_MapHandle != 0xFFFFFFFF)
        {
            fs->CloseFile(m_MapHandle); // +0x10
            m_MapHandle = 0xFFFFFFFF;
        }
        if (m_FileHandle != 0xFFFFFFFF)
        {
            fs->CloseFile(m_FileHandle); // +0x10
            m_FileHandle = 0xFFFFFFFF;
        }
        m_FileSystem->Release();
        m_FileSystem = nullptr;
    }
    if (m_AcmStream != nullptr)
    {
        free(m_DecodeHeap);
        m_DecodeHeap = nullptr;
        m_AcmHeader.pbSrc = nullptr;
        m_AcmHeader.pbDst = nullptr;
        acmStreamClose(m_AcmStream, 0);
        m_AcmStream = nullptr;
    }
    m_State = STREAM_IDLE;
    // FUN_06ef3ea0: +0xA8 freed again when still set (no ACM stream but a decode heap).
    if (m_DecodeHeap != nullptr)
    {
        free(m_DecodeHeap);
        m_DecodeHeap = nullptr;
    }
    free(m_Path);
    m_Path = nullptr;
}

bool StreamingSound::OpenAcmStream()
{
    // FUN_06ef13d0. No handle check.
    if (m_DataPtr == nullptr)
        return false;
    WAVEFORMATEX* src = m_FmtBlob;
    WAVEFORMATEX* dst = reinterpret_cast<WAVEFORMATEX*>(&m_PcmTag);
    dst->wFormatTag = WAVE_FORMAT_PCM;
    if (acmFormatSuggest(g_FraunhoferDriver, src, dst, 0x12, ACM_FORMATSUGGESTF_WFORMATTAG) != 0)
        return false;
    if (acmStreamOpen(&m_AcmStream, g_FraunhoferDriver, src, dst, nullptr, 0, 0,
                      ACM_STREAMOPENF_NONREALTIME) != 0)
        return false;
    memset(&m_AcmHeader, 0, sizeof(m_AcmHeader));
    m_AcmHeader.cbStruct = 0x54;
    const unsigned long avg = m_FmtBlob->nAvgBytesPerSec;
    // Low dword of the int64 truncation.
    const double scaled = (double)(unsigned long long)avg *
                          (double)m_Threshold;
    const unsigned long srcGuess = (unsigned long)(long long)scaled;
    m_AcmHeader.cbSrcLength = srcGuess;
    if (acmStreamSize(m_AcmStream, srcGuess, &m_AcmHeader.cbDstLength,
                      ACM_STREAMSIZEF_SOURCE) != 0)
        return false;
    if (acmStreamSize(m_AcmStream, m_AcmHeader.cbDstLength, &m_AcmHeader.cbSrcLength,
                      ACM_STREAMSIZEF_DESTINATION) != 0)
        return false;
    DWORD block = 0;
    const unsigned short srcAlign = m_FmtBlob->nBlockAlign;
    if (acmStreamSize(m_AcmStream, srcAlign, &block, ACM_STREAMSIZEF_SOURCE) != 0)
        block = 0x1000;
    m_SourceBlock = block;
    m_DecodeCap = block * 3;
    m_DecodeHeap = static_cast<unsigned char*>(malloc(m_DecodeCap));
    m_DecodeRead = 0;
    m_DecodeFilled = 0;
    DWORD destGuess = 0;
    if (acmStreamSize(m_AcmStream, m_SourceBlock, &destGuess, ACM_STREAMSIZEF_DESTINATION) == 0)
        m_DecodeOutSize = destGuess;
    else
        m_DecodeOutSize = srcAlign;
    return true;
}

bool StreamingSound::LoadWav(IDirectSound* directSound, float gain)
{
    // FUN_06ef1560. The caller passes the streamer's DirectSound (+8) and Gain (retail +0x18).
    if (m_BufferReady != 0 || m_State != STREAM_IDLE)
        return false;
    if (directSound == nullptr)
        return false;
    // Less or equal fails; greater and NaN go on.
    m_Threshold = gain;
    if (gain < 0.0f || gain == 0.0f)
        return false;
    if (m_FileSystem == nullptr)
        return false;

    OpenNestedWavFile();
    if (MapFileView() == 0)
        return false;

    const RIFFLIST* riff = reinterpret_cast<const RIFFLIST*>(PeekMapped(m_ReadCursor, 0xC));
    if (riff == nullptr)
        return false;
    m_ReadCursor += 0xC;
    if (riff->fcc != 0x46464952)
        return false;
    if (riff->fccListType != 0x45564157)
        return false;

    RIFFCHUNK* fmtHdr = nullptr;
    RIFFCHUNK* dataHdr = nullptr;
    const RiffDwordChunk* factHdr = nullptr;
    const RiffDwordChunk* trimHdr = nullptr;
    for (;;)
    {
        RIFFCHUNK* chunk = reinterpret_cast<RIFFCHUNK*>(PeekMapped(m_ReadCursor, 8));
        if (chunk == nullptr)
            break;
        m_ReadCursor += 8;
        const unsigned long id = chunk->fcc;
        const unsigned long size = chunk->cb;
        if (id == 0x6D697274)
            trimHdr = reinterpret_cast<const RiffDwordChunk*>(chunk);
        else if (id == 0x20746D66)
            fmtHdr = chunk;
        else if (id == 0x61746164)
            dataHdr = chunk;
        else if (id == 0x74636166)
            factHdr = reinterpret_cast<const RiffDwordChunk*>(chunk);
        // Signed clamp to [0, mapped size].
        long next = (long)(m_ReadCursor + size);
        if (next < 0)
            next = 0;
        if (next > (long)m_MappedSize)
            next = (long)m_MappedSize;
        m_ReadCursor = (unsigned long)next;
        if (fmtHdr != nullptr && factHdr != nullptr && dataHdr != nullptr)
            break;
    }
    if (fmtHdr == nullptr || dataHdr == nullptr)
        return false;

    if (factHdr != nullptr && factHdr->Header.cb >= 4)
        m_FactSamples = factHdr->Value;
    else
        m_FactSamples = 0xFFFFFFFF;

    m_FmtBlob = reinterpret_cast<WAVEFORMATEX*>(fmtHdr + 1);
    const unsigned short tag = m_FmtBlob->wFormatTag;
    const unsigned long fmtSize = fmtHdr->cb;
    if (tag == 1)
    {
        if (fmtSize < 0x10)
            return false;
    }
    else if (fmtSize < 0x12)
        return false;

    if (trimHdr != nullptr && trimHdr->Header.cb == 4)
        m_TrimSamples = trimHdr->Value;
    else
        m_TrimSamples = 0;

    m_DataPtr = reinterpret_cast<unsigned char*>(dataHdr + 1);
    m_DataSize = dataHdr->cb;
    const unsigned short blockAlign = m_FmtBlob->nBlockAlign;
    const unsigned long avg = m_FmtBlob->nAvgBytesPerSec;
    m_AlignedSize = AlignUp(avg, blockAlign);

    unsigned long requestBytes = 0;
    char msg[0x2000];
    if (tag == 1)
    {
        // Low dword of the int64 truncation.
        CopyBytes(&m_PcmTag, m_FmtBlob, 0x12);
        m_BytesPerSec = m_PcmAvg;
        const double scaled = (double)(unsigned long long)m_PcmAvg *
                              (double)m_Threshold;
        requestBytes = (unsigned long)(long long)scaled;
    }
    else
    {
        if (!OpenAcmStream())
        {
            // "" is DAT_06efc14c.
            const char* name = TextOrEmpty(m_Path);
            Fdump(FDUMP_ERROR, 0x1E7,
                  FormatFdumpText(msg,
                                        "StreamingSound: Error initializing ACM for WAV file  '%s'\n",
                                        name));
            return false;
        }
        m_BytesPerSec = m_PcmAvg;
        requestBytes = m_AcmHeader.cbDstLength;
    }

    if (m_Buffer != nullptr)
    {
        m_Buffer->Release();
        m_Buffer = nullptr;
    }

    DSBUFFERDESC desc = {};
    desc.dwSize = 0x14;
    desc.dwFlags = 0x100C0;
    desc.dwBufferBytes = requestBytes;
    desc.lpwfxFormat = reinterpret_cast<WAVEFORMATEX*>(&m_PcmTag);
    const HRESULT createHr = directSound->CreateSoundBuffer(&desc, &m_Buffer, nullptr);
    if (createHr < 0)
    {
        const char* name = TextOrEmpty(m_Path);
        Fdump(FDUMP_ERROR, 0x208,
              FormatFdumpText(msg, "StreamingSound: '%s': createsoundbuffer failed, error=#%08X",
                                    name, (unsigned int)createHr));
        return false;
    }
    // No buffer checks.
    m_Buffer->GetFormat(reinterpret_cast<WAVEFORMATEX*>(&m_PcmTag), 0x12, nullptr);
    m_BufferBytes = desc.dwBufferBytes;
    m_WriteCursor = 0;
    m_EmittedPcm = 0;
    m_DecodeRead = 0;
    m_DecodeFilled = 0;
    m_Buffer->SetVolume(m_Volume);
    m_Buffer->SetPan(m_Pan);
    m_State = STREAM_READY;
    m_BufferReady = 1;
    return true;
}
