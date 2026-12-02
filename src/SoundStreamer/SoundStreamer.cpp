// The streaming sound component: plays music and voice-over from WAV and MP3 files through ACM
// decoding into a DirectSound buffer that a worker thread keeps filled.
//
// CSoundStreamer implements IStreamer2; each stream is an StreamingSound that moves through the
// states idle, ready, priming, playing, draining and ended. If no DirectSound object is passed to
// InitializeDevice the streamer creates its own. The classes are in SoundStreamerInternal.h, the
// ABI in src/include/soundstreamer.h.
//
// Retail: SoundStreamer.dll, Src\SoundStreamer\SoundStreamer.cpp and NewStream.cpp.

#include "SoundStreamerInternal.h"
#include "readfile.h"
#include "text_or_empty.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <mmsystem.h>
#include <new>
#include <stddef.h>

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "dsound.lib")
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "msacm32.lib")

namespace
{
    CSoundStreamer* g_Streamer = nullptr;
    HACMDRIVERID g_FraunhoferDriverID = nullptr;
    HACMDRIVER g_FraunhoferDriver = nullptr;

    // FDUMP is DACOM's statically initialised handler (DefaultFdump); retail calls through the
    // import with no null test.
    void Fdump(unsigned int flags, int line, const char* message)
    {
        const char* fmt = g_FdumpWarningFmt;
        if (flags == FDUMP_ERROR)
            fmt = g_FdumpErrorFmt;
        else if (flags == FDUMP_NOTICE)
            fmt = g_FdumpNoticeFmt;
        g_Fdump((int)flags, fmt, g_RetailSource, line, message);
    }

    // FDUMP sites of the streamer object (06ef2e00 / 06ef3060) report SoundStreamer.cpp.
    void FdumpStreamer(unsigned int flags, int line, const char* message)
    {
        const char* fmt = g_FdumpWarningFmt;
        if (flags == FDUMP_ERROR)
            fmt = g_FdumpErrorFmt;
        else if (flags == FDUMP_NOTICE)
            fmt = g_FdumpNoticeFmt;
        g_Fdump((int)flags, fmt, g_StreamerSource, line, message);
    }

    // FUN_06ef2910. No forced terminator.
    char* FormatStreamerMessage(char* buffer, const char* fmt, ...)
    {
        va_list args;
        va_start(args, fmt);
        _vsnprintf(buffer, 0x2000, fmt, args);
        va_end(args);
        return buffer;
    }

    // Retail formats the file and line into the message and then FDUMPs with them again.
    void FdumpDsound(int line, HRESULT hr)
    {
        char inner[0x2000];
        FdumpStreamer(FDUMP_ERROR, line,
                      FormatStreamerMessage(inner, "%s(%d) : DSound error #%08X", g_StreamerSource,
                                            line, (unsigned int)hr));
    }

    static const char g_FraunhoferName[] = "Fraunhofer IIS MPEG Layer-3 Codec (advanced)";

    struct AcmSearch
    {
        const char* name;
        HACMDRIVERID foundID;
    };

    BOOL CALLBACK AcmEnumProc(HACMDRIVERID driverID, DWORD_PTR instance, DWORD /*Support*/)
    {
        AcmSearch* search = reinterpret_cast<AcmSearch*>(instance);
        if (search == nullptr || search->name == nullptr)
            return TRUE;
        ACMDRIVERDETAILS details = {};
        details.cbStruct = 0x398;
        if (acmDriverDetailsA(driverID, &details, 0) != 0)
            return TRUE;
        // SOUND-ACM-DECODE-ONLY (docs/deviations.md): deviation, the decode-only codec is
        // accepted too. Owner-requested; remove only on owner instruction.
        if (strcmp(details.szLongName, search->name) == 0 ||
            strcmp(details.szLongName, "Fraunhofer IIS MPEG Layer-3 Codec (decode only)") == 0)
        {
            search->foundID = driverID;
            return FALSE;
        }
        return TRUE;
    }

    HACMDRIVER OpenFraunhoferDriver()
    {
        AcmSearch search;
        search.name = g_FraunhoferName;
        search.foundID = nullptr;
        if (acmDriverEnum(AcmEnumProc, reinterpret_cast<DWORD_PTR>(&search), 0) != 0)
            return nullptr;
        if (search.foundID == nullptr)
            return nullptr;
        HACMDRIVER driver = nullptr;
        if (acmDriverOpen(&driver, search.foundID, 0) != 0)
            return nullptr;
        g_FraunhoferDriverID = search.foundID;
        return driver;
    }

    DWORD WINAPI WorkerThreadProc(LPVOID param)
    {
        CSoundStreamer* streamer = static_cast<CSoundStreamer*>(param);
        const HRESULT hr = CoInitialize(nullptr);
        if (hr != S_OK && hr != S_FALSE)
            return 0;
        const unsigned long result = streamer->PumpStreams();
        CoUninitialize();
        return result;
    }

    struct FileSystemAggDesc
    {
        unsigned long size;
        const char* componentName;
        const char* backendName;
        const char* dataPath;
        unsigned long access;
        unsigned long shareMode;
        unsigned long security;
        unsigned long creation;
        unsigned long flags;
        unsigned long templateFile;
        unsigned long parent;
        unsigned long extra;
        unsigned long findHandle;
    };

    // Inline in CreateStream. DACOM_Acquire() unchecked; CreateInstance writes straight into the
    // caller's out slot.
    Genresult CreateFileSystem(const char* path, IDAComponent** out)
    {
        FileSystemAggDesc desc = {};
        desc.size = offsetof(FileSystemDesc, m_MemBuffer);
        desc.componentName = "FileSystem";
        desc.dataPath = path;
        desc.access = GENERIC_READ;
        desc.shareMode = FILE_SHARE_READ;
        desc.security = 0;
        desc.creation = OPEN_EXISTING;
        desc.flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN;
        desc.findHandle = 0xFFFFFFFF;
        ICOManager* dacom = DACOM_Acquire();
        return dacom->CreateInstance(reinterpret_cast<Aggdesc*>(&desc),
                                     reinterpret_cast<void**>(out));
    }

    // FileSystem slot 0x70 on the path, no checks.
    unsigned long FileSystemAttributes(IDAComponent* fileSystem, const char* path)
    {
        return (unsigned long)(
            static_cast<IFileSystem*>(fileSystem)->GetPathAttributes(path));
    }

    void PtrListPush(StreamingSound*** begin, StreamingSound*** end, StreamingSound*** cap,
                     StreamingSound* value)
    {
        if (*end == *cap)
        {
            const size_t count = (size_t)(*end - *begin);
            const size_t newCap = count == 0 ? 4 : count * 2;
            StreamingSound** grown =
                static_cast<StreamingSound**>(realloc(*begin, newCap * sizeof(StreamingSound*)));
            // VC6 vector growth (FUN_06ef3960) does not test its allocation either.
            *begin = grown;
            *end = grown + count;
            *cap = grown + newCap;
        }
        **end = value;
        *end += 1;
    }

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
}

// FUN_06ef1d10. No handle test.
void StreamingSound::Start()
{
    if (m_WantPlay == 0)
        m_WantPlay = 1;
    if (m_State == STREAM_READY || m_State == STREAM_ENDED || m_State == STREAM_STOPPED)
        m_State = STREAM_PRIMING;
}

// FUN_06ef1d50: the value is stored before the buffer test.
void StreamingSound::SetVolume(long value)
{
    m_Volume = value;
    if (m_Buffer != nullptr)
        m_Buffer->SetVolume(value);
}

// FUN_06ef1da0: as SetVolume, for the pan.
void StreamingSound::SetPan(long value)
{
    m_Pan = value;
    if (m_Buffer != nullptr)
        m_Buffer->SetPan(value);
}

// FUN_06ef1d70: the buffer's value when it answers, else the cached +0x88.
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

// FUN_06ef1200: the 0x110 stream handle ctor. No null test on Name. Retail leaves
// +0xAC..+0xB4 and +0xEA unwritten (operator new memory); the port's calloc gives 0, and
// none of them is read before LoadWav / the decoder writes it.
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

// retail FUN_06ef28c0
unsigned char* StreamingSound::PeekMapped(unsigned long offset, unsigned long size)
{
    // Unsigned range check; no view test.
    if (m_MapHandle == 0xFFFFFFFF)
        return nullptr;
    if (offset + size > m_MappedSize)
        return nullptr;
    return m_MappedView + offset;
}

// retail FUN_06ef2850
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
    FileSystemAggDesc desc = {};
    desc.size = offsetof(FileSystemDesc, m_MemBuffer);
    desc.componentName = "FileSystem";
    desc.dataPath = m_Path;
    desc.access = GENERIC_READ;
    desc.shareMode = FILE_SHARE_READ;
    desc.creation = OPEN_EXISTING;
    desc.flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN;
    desc.findHandle = 0xFFFFFFFF;
    m_FileHandle = static_cast<IFileSystem*>(m_FileSystem) // +0x7C
                             ->OpenByDesc(reinterpret_cast<FileSystemDesc*>(&desc));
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

// retail FUN_06ef1080
unsigned long StreamingSound::GetBufferedBytes()
{
    const unsigned long play = GetPlayCursor();
    const unsigned long write = m_WriteCursor;
    if (write >= play)
        return write - play;
    return (m_BufferBytes - play) + write;
}

// retail FUN_06ef10b0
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

// retail FUN_06ef23c0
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

// retail FUN_06ef22d0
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

// retail FUN_06ef2440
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

// retail FUN_06ef1fb0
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

// retail FUN_06ef2190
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

// retail FUN_06ef1df0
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

// retail FUN_06ef24f0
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

// retail FUN_06ef27a0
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

// retail FUN_06ef1990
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

// retail FUN_06ef1b70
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

CStreamerInner::CStreamerInner() : m_RefCount(1), m_Self(nullptr) {}

Genresult DACOM_API CStreamerInner::QueryInterface(const char* iid, void** out)
{
    // LAB_06ef3d00: table 06efc24c {IStreamer,+0} {IStreamer2,+0} {IAggregateComponent,+4}, no
    // null checks. The hit is AddRef'd through its own vtable.
    if (Iids::EqualNoNullTest(iid, Iids::g_Streamer) || Iids::EqualNoNullTest(iid, Iids::g_Streamer2))
    {
        IStreamer2* facet = m_Self;
        facet->AddRef();
        *out = facet;
        return GR_OK;
    }
    if (Iids::EqualNoNullTest(iid, Iids::g_AggregateComponent))
    {
        IAggregateComponent* facet = m_Self;
        facet->AddRef();
        *out = facet;
        return GR_OK;
    }
    *out = nullptr;
    return GR_INTERFACE_UNSUPPORTED;
}

unsigned long DACOM_API CStreamerInner::AddRef()
{
    ++m_RefCount;
    return m_RefCount;
}

unsigned long DACOM_API CStreamerInner::Release()
{
    if (m_RefCount > 0)
        --m_RefCount;
    const unsigned long remaining = m_RefCount;
    if (remaining != 0)
        return remaining;

    // LAB_06ef3dd0. The dtor FUN_06ef2b50's ShutdownDevice clears DAT_06f010a4; this does not.
    m_RefCount = 1;
    CSoundStreamer* owner = m_Self;
    if (owner != nullptr)
        delete owner;
    return 0;
}

CSoundStreamerFactory::CSoundStreamerFactory() : m_RefCount(1), m_Name(g_ComponentName) {}

Genresult DACOM_API CSoundStreamerFactory::QueryInterface(const char* iid, void** out)
{
    // LAB_06ef3b80: REPE CMPSB over 0x17 bytes. No null checks.
    *out = nullptr;
    if (memcmp(iid, Iids::g_ComponentFactory, 0x17) != 0)
        return GR_INTERFACE_UNSUPPORTED;
    *out = static_cast<IComponentFactory*>(this);
    AddRef();
    return GR_OK;
}

unsigned long DACOM_API CSoundStreamerFactory::AddRef()
{
    ++m_RefCount;
    return m_RefCount;
}

unsigned long DACOM_API CSoundStreamerFactory::Release()
{
    if (m_RefCount > 0)
        --m_RefCount;
    const unsigned long remaining = m_RefCount;
    if (remaining == 0)
    {
        m_RefCount = 1;
        delete this;
        return 0;
    }
    return remaining;
}

Genresult DACOM_API CSoundStreamerFactory::CreateInstance(Aggdesc* desc, void** instance)
{
    // LAB_06ef3bf0. No null checks on Desc, its name or Instance.
    *instance = nullptr;
    StreamerAggDesc* streamDesc = reinterpret_cast<StreamerAggDesc*>(desc);
    if (streamDesc->size != AGG_DESC_SIZE || strcmp(streamDesc->name, m_Name) != 0)
        return GR_INTERFACE_UNSUPPORTED;

    CSoundStreamer* object = new (std::nothrow) CSoundStreamer();
    if (object == nullptr)
        return GR_OUT_OF_MEMORY;

    object->BindOuter(streamDesc);
    // FUN_06ef2d80: a second streamer is refused with -1.
    if (g_Streamer != nullptr)
    {
        if (streamDesc->innerOut != nullptr)
            *streamDesc->innerOut = nullptr;
        delete object;
        return GR_GENERIC;
    }
    g_Streamer = object;
    object->Initialize();
    *instance = static_cast<IStreamer2*>(object);
    return GR_OK;
}

CSoundStreamer::CSoundStreamer()
    : m_DirectSound(nullptr), m_Window(nullptr), m_Extra(0), Pad14(0), m_Gain(1.0f), m_CoInitialized(0),
      m_ActiveCookie(0), m_ActiveBegin(nullptr), m_ActiveEnd(nullptr), m_ActiveCap(nullptr), m_PendingCookie(0),
      m_PendingBegin(nullptr), m_PendingEnd(nullptr), m_PendingCap(nullptr), Reserved58(0), Reserved5C(0),
      m_WorkerThread(nullptr), m_ThreadFlags(0), m_WakeEvent(nullptr), m_Controlling(nullptr)
{
    Pad1D[0] = 0;
    Pad1D[1] = 0;
    Pad1D[2] = 0;
    InitializeCriticalSection(&m_Lock);
    m_WakeEvent = CreateEventA(nullptr, FALSE, FALSE, nullptr);
    m_Inner.m_Self = this;
    m_Controlling = &m_Inner;
}

CSoundStreamer::~CSoundStreamer()
{
    // FUN_06ef2b50. The CloseHandle is unconditional; DAT_06f010a4 is left to ShutdownDevice.
    ShutdownDevice();
    CloseHandle(m_WakeEvent);
    free(m_PendingBegin);
    m_PendingBegin = nullptr;
    m_PendingEnd = nullptr;
    m_PendingCap = nullptr;
    free(m_ActiveBegin);
    m_ActiveBegin = nullptr;
    m_ActiveEnd = nullptr;
    m_ActiveCap = nullptr;
    DeleteCriticalSection(&m_Lock);
}

void CSoundStreamer::BindOuter(StreamerAggDesc* desc)
{
    // Inline in LAB_06ef3bf0; innerOut is written unchecked when there is an outer.
    m_Inner.m_RefCount = 1;
    m_Inner.m_Self = this;
    if (desc->outer != nullptr)
    {
        m_Controlling = desc->outer;
        *desc->innerOut = &m_Inner;
    }
    else
    {
        m_Controlling = &m_Inner;
    }
}

// LAB_06ef3e10 / 3e20 / 3e30: forward to the controlling unknown at +0x6C. No null check.
Genresult DACOM_API CSoundStreamer::QueryInterface(const char* iid, void** out)
{
    return m_Controlling->QueryInterface(iid, out);
}

unsigned long DACOM_API CSoundStreamer::AddRef()
{
    return m_Controlling->AddRef();
}

unsigned long DACOM_API CSoundStreamer::Release()
{
    return m_Controlling->Release();
}

Genresult DACOM_API CSoundStreamer::Initialize()
{
    m_DirectSound = nullptr;
    m_Window = nullptr;
    m_Extra = 0;
    Pad14 = 0;
    m_Gain = 0.0f;
    m_WorkerThread = nullptr;
    m_ThreadFlags = 0;
    // FUN_06ef1000 on every Initialize (driver DAT_06f010a0, open FUN_06ef3fb0). A previously
    // opened driver is neither checked nor closed.
    g_FraunhoferDriver = OpenFraunhoferDriver();
    if (g_FraunhoferDriver == nullptr)
        Fdump(FDUMP_ERROR, 0x32, "StreamingSound: missing MP3 codec?");
    return GR_OK;
}

bool CSoundStreamer::OpenOwnDirectSound()
{
    const HRESULT hr = CoInitialize(nullptr);
    if (FAILED(hr))
    {
        FdumpStreamer(FDUMP_ERROR, 0x1B2, "SoundStreamer - Failed to CoInitialize."); // 06efe370
        return false;
    }

    const HRESULT createHr =
        CoCreateInstance(CLSID_DIRECT_SOUND, nullptr, CLSCTX_INPROC_SERVER, IID_DIRECT_SOUND_RETAIL,
                         reinterpret_cast<void**>(&m_DirectSound));
    // A failed CoCreateInstance is only reported; Initialize is then called unchecked.
    if (createHr != 0)
        FdumpDsound(0x1BB, createHr);

    if (m_DirectSound->Initialize(nullptr) != 0)
    {
        m_DirectSound->Release();
        m_DirectSound = nullptr;
        CoUninitialize();
        m_CoInitialized = 0;
        FdumpStreamer(FDUMP_ERROR, 0x1C7, "SoundStreamer - Failed to initialize Direct Sound."); // 06efe2d0
        return false;
    }
    const HRESULT coopHr = m_DirectSound->SetCooperativeLevel(m_Window, DSSCL_NORMAL);
    if (coopHr != 0)
        FdumpDsound(0x1CC, coopHr);
    return true;
}

int DACOM_API CSoundStreamer::InitializeDevice(StreamerInitDesc* desc)
{
    if (desc == nullptr || desc->size != sizeof(StreamerInitDesc))
    {
        FdumpStreamer(FDUMP_ERROR, 0x1A5, "SoundStreamer - Invalid parameters."); // 06efe254
        return 0;
    }

    m_Window = desc->window;
    m_Extra = desc->extra;

    if (desc->directSound != nullptr)
    {
        m_DirectSound = desc->directSound;
        m_DirectSound->AddRef();
    }
    else if (!OpenOwnDirectSound())
        return 0;

    m_Gain = desc->gain;
    if (m_Gain == 0.0f)
        m_Gain = 1.0f;

    DWORD threadID = 0;
    m_WorkerThread = CreateThread(nullptr, 0x1000, WorkerThreadProc, this, 0, &threadID);
    if (m_WorkerThread == nullptr)
    {
        FdumpStreamer(FDUMP_ERROR, 0x21A, "SoundStreamer - failed to Create thread."); // 06efe278
        if (m_DirectSound != nullptr)
        {
            m_DirectSound->Release();
            m_DirectSound = nullptr;
        }
        return 0;
    }
    SetThreadPriority(m_WorkerThread, THREAD_PRIORITY_HIGHEST);

    int wait = 500;
    while ((m_ThreadFlags & (STREAMER_THREAD_STARTED | STREAMER_THREAD_EXITED)) == 0)
    {
        Sleep(10);
        --wait;
        if (wait != 0)
            continue;

        FdumpStreamer(FDUMP_ERROR, 0x20F, "SoundStreamer - failed to Activate thread."); // 06efe2a4
        // The handle is closed but +0x60 keeps the stale value.
        CloseHandle(m_WorkerThread);
        if (m_DirectSound != nullptr)
        {
            m_DirectSound->Release();
            m_DirectSound = nullptr;
        }
        return 0;
    }
    return 1;
}

void CSoundStreamer::ShutdownDevice()
{
    if (g_Streamer == nullptr)
        return;
    g_Streamer = nullptr;

    EnterCriticalSection(&m_Lock);
    StreamingSound** scan = m_ActiveBegin;
    while (scan != m_ActiveEnd)
    {
        (*scan)->Stop();
        ++scan;
    }
    LeaveCriticalSection(&m_Lock);

    if (m_WorkerThread != nullptr)
    {
        m_ThreadFlags |= STREAMER_THREAD_STOP;
        WaitForSingleObject(m_WorkerThread, 2000);
        CloseHandle(m_WorkerThread);
        m_WorkerThread = nullptr;
    }

    EnterCriticalSection(&m_Lock);
    scan = m_ActiveBegin;
    while (scan != m_ActiveEnd)
    {
        StreamingSound* stream = *scan;
        if (stream != nullptr)
        {
            stream->ReleaseResources();
            free(stream);
        }
        ++scan;
    }
    m_ActiveEnd = m_ActiveBegin;
    scan = m_PendingBegin;
    while (scan != m_PendingEnd)
    {
        StreamingSound* stream = *scan;
        if (stream != nullptr)
        {
            stream->ReleaseResources();
            free(stream);
        }
        ++scan;
    }
    m_PendingEnd = m_PendingBegin;
    LeaveCriticalSection(&m_Lock);

    if (m_DirectSound != nullptr)
    {
        m_DirectSound->AddRef();
        m_DirectSound->Release();
        m_DirectSound->Release();
        m_DirectSound = nullptr;
    }
    if (m_CoInitialized != 0)
        CoUninitialize();
    m_CoInitialized = 0;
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

void CSoundStreamer::MovePendingActive()
{
    // FUN_06ef3790: no null-handle checks. A moving entry is erased in place and appended to the
    // other vector (FUN_06ef3960).
    EnterCriticalSection(&m_Lock);
    StreamingSound** scan = m_ActiveBegin;
    while (scan != m_ActiveEnd)
    {
        StreamingSound* stream = *scan;
        if (stream->m_State == STREAM_PRIMING || stream->m_State == STREAM_PLAYING || stream->m_State == STREAM_DRAINING)
        {
            ++scan;
            continue;
        }
        memmove(scan, scan + 1, (size_t)(m_ActiveEnd - (scan + 1)) * sizeof(*scan));
        --m_ActiveEnd;
        PtrListPush(&m_PendingBegin, &m_PendingEnd, &m_PendingCap, stream);
    }
    scan = m_PendingBegin;
    while (scan != m_PendingEnd)
    {
        StreamingSound* stream = *scan;
        if (stream->m_State != STREAM_PRIMING && stream->m_State != STREAM_PLAYING && stream->m_State != STREAM_DRAINING)
        {
            ++scan;
            continue;
        }
        memmove(scan, scan + 1, (size_t)(m_PendingEnd - (scan + 1)) * sizeof(*scan));
        --m_PendingEnd;
        PtrListPush(&m_ActiveBegin, &m_ActiveEnd, &m_ActiveCap, stream);
    }
    LeaveCriticalSection(&m_Lock);
}

unsigned long CSoundStreamer::PumpStreams()
{
    m_ThreadFlags |= STREAMER_THREAD_STARTED;
    while ((char)m_ThreadFlags >= 0)
    {
        if (m_ActiveBegin != nullptr && m_ActiveBegin != m_ActiveEnd)
        {
            // The port is x87 (/arch:IA32): double locals are exact widenings of retail's
            // register values, the float locals are retail's float stores (rate, threshold,
            // best), and each multiply / divide is the same single rounding step.
            EnterCriticalSection(&m_Lock);
            StreamingSound* emptiest = nullptr;
            float bestBuffered = 60.0f;
            const float threshold = 3.0f * 0.04f; // DAT_06efc16c * DAT_06efc1e0
            StreamingSound** scan = m_ActiveBegin;
            while (scan != m_ActiveEnd)
            {
                StreamingSound* stream = *scan;
                ++scan;
                if (stream == nullptr)
                    continue;
                stream->Pump();
                if (stream->m_State != STREAM_PLAYING && stream->m_State != STREAM_PRIMING)
                    continue;
                const unsigned long buffered = stream->GetBufferedBytes();
                // A zero rate gives inf/NaN, which fails both '<' tests below, as in retail.
                const float rate = (float)(unsigned long long)stream->m_BytesPerSec;
                const double seconds =
                    (double)(unsigned long long)buffered / (double)rate;
                if (seconds < (double)threshold)
                {
                    unsigned long want = 0;
                    const unsigned long block = stream->m_PcmBlock;
                    if (block != 0)
                    {
                        const unsigned long raw = (unsigned long)(
                            (long long)((double)threshold * (double)rate));
                        want = ((raw + block - 1) / block) * block;
                    }
                    stream->Fill(want);
                }
                else if (seconds < (double)bestBuffered)
                {
                    bestBuffered = (float)seconds;
                    emptiest = stream;
                }
            }
            if (emptiest != nullptr)
            {
                unsigned long count = 0;
                if (m_ActiveBegin != nullptr)
                    count = (unsigned long)(m_ActiveEnd - m_ActiveBegin);
                unsigned long want = 0;
                const unsigned long block = emptiest->m_PcmBlock;
                if (block != 0)
                {
                    // 4.0f is DAT_06efc170; the rate is multiplied as a signed int.
                    const double raw = (double)(int)count * 4.0 *
                                       (double)0.04f *
                                       (double)(int)emptiest->m_BytesPerSec;
                    const unsigned long bytes =
                        (unsigned long)(long long)raw;
                    want = ((bytes + block - 1) / block) * block;
                }
                emptiest->Fill(want);
            }
            LeaveCriticalSection(&m_Lock);
        }
        MovePendingActive();
        Sleep(0x28);
    }
    m_ThreadFlags |= STREAMER_THREAD_EXITED;
    return 1;
}

bool StreamingSound::LoadWav(IDirectSound* directSound, float gain)
{
    // FUN_06ef1560. The caller passes the streamer's DirectSound (+8) and Gain (+0x18).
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

    if (factHdr != nullptr && factHdr->header.cb >= 4)
        m_FactSamples = factHdr->value;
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

    if (trimHdr != nullptr && trimHdr->header.cb == 4)
        m_TrimSamples = trimHdr->value;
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
                  FormatStreamerMessage(msg,
                                        "StreamingSound: Error initializing ACM for WAV file  '%s'\n",
                                        name)); // 06efe14c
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
              FormatStreamerMessage(msg, "StreamingSound: '%s': createsoundbuffer failed, error=#%08X",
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

void* DACOM_API CSoundStreamer::CreateStream(const char* path, IDAComponent* fileSystem,
                                             unsigned long flags)
{
    // FUN_06ef3060.
    if (m_WorkerThread == nullptr)
        return nullptr;

    // OwnedFs is released on every exit after this point. Name is what the handle gets and what
    // the error message prints.
    IDAComponent* ownedFs = nullptr;
    const char* name = nullptr;
    if (fileSystem == nullptr)
    {
        // Create a FileSystem on the file itself. Retail gives the handle a NULL name
        // (06ef3118) and FUN_06ef1200 runs repne scasb on it (06ef123e), a fault; the port gives
        // it the empty name, for which OpenNestedWavFile reads the file system's own file
        // (handle 0).
        if (path == nullptr)
            return nullptr;
        if (CreateFileSystem(path, &ownedFs) != GR_OK)
        {
            if (ownedFs != nullptr)
                ownedFs->Release();
            return nullptr;
        }
        fileSystem = ownedFs;
        name = "";
    }
    else
    {
        // A missing path or a directory returns -1, not null.
        name = path;
        const unsigned long attrs = FileSystemAttributes(fileSystem, path);
        if (attrs == (unsigned long)(-1) || (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0)
            return reinterpret_cast<void*>((uintptr_t)0xFFFFFFFF);
    }

    // operator new(0x110) + FUN_06ef1200; a null allocation is dereferenced unchecked.
    StreamingSound* stream = static_cast<StreamingSound*>(calloc(1, sizeof(StreamingSound)));
    stream->Construct(name, fileSystem);
    stream->m_Loop = (unsigned char)((flags >> 1) & 1);
    if (!stream->LoadWav(m_DirectSound, m_Gain))
    {
        char readMsg[0x2000];
        FdumpStreamer(FDUMP_ERROR, 0x254,
                      FormatStreamerMessage(readMsg, "StreamingSound: Error reading WAV file  '%s'\n",
                                            name));
        stream->ReleaseResources();
        free(stream);
        if (ownedFs != nullptr)
            ownedFs->Release();
        return nullptr;
    }

    if ((flags & 1) != 0)
        stream->Start();

    EnterCriticalSection(&m_Lock);
    PtrListPush(&m_PendingBegin, &m_PendingEnd, &m_PendingCap, stream);
    LeaveCriticalSection(&m_Lock);

    if (ownedFs != nullptr)
        ownedFs->Release();
    return stream;
}

Genresult DACOM_API CSoundStreamer::DestroyStream(void* handle)
{
    StreamingSound* stream = static_cast<StreamingSound*>(handle);
    if (stream == nullptr || m_WorkerThread == nullptr)
        return 0;
    // LAB_06ef3290: the handle is torn down and freed only where it is found (first match in
    // the active vector, then in the pending vector). A handle in neither vector is left alone
    // (retail leaks it).
    StopStream(stream);
    EnterCriticalSection(&m_Lock);
    StreamingSound** scan = m_ActiveBegin;
    while (scan != m_ActiveEnd && *scan != stream)
        ++scan;
    if (scan != m_ActiveEnd)
    {
        if (*scan != nullptr)
        {
            (*scan)->ReleaseResources();
            free(*scan);
        }
        memmove(scan, scan + 1, (size_t)(m_ActiveEnd - (scan + 1)) * sizeof(*scan));
        --m_ActiveEnd;
    }
    scan = m_PendingBegin;
    while (scan != m_PendingEnd && *scan != stream)
        ++scan;
    if (scan != m_PendingEnd)
    {
        if (*scan != nullptr)
        {
            (*scan)->ReleaseResources();
            free(*scan);
        }
        memmove(scan, scan + 1, (size_t)(m_PendingEnd - (scan + 1)) * sizeof(*scan));
        --m_PendingEnd;
    }
    LeaveCriticalSection(&m_Lock);
    return 1;
}

Genresult DACOM_API CSoundStreamer::StopStream(void* handle)
{
    StreamingSound* stream = static_cast<StreamingSound*>(handle);
    if (stream == nullptr || m_WorkerThread == nullptr)
        return 0;
    stream->Stop();
    return 1;
}

Genresult DACOM_API CSoundStreamer::StartStream(void* handle)
{
    StreamingSound* stream = static_cast<StreamingSound*>(handle);
    if (stream == nullptr || m_WorkerThread == nullptr)
        return 0;
    stream->Start();
    EnterCriticalSection(&m_Lock);
    stream->Pump();
    LeaveCriticalSection(&m_Lock);
    return 1;
}

Genresult DACOM_API CSoundStreamer::SetVolume(void* handle, long volume)
{
    StreamingSound* stream = static_cast<StreamingSound*>(handle);
    if (stream == nullptr || m_WorkerThread == nullptr)
        return 0;
    stream->SetVolume(volume);
    return 1;
}

Genresult DACOM_API CSoundStreamer::GetVolume(void* handle, long* out)
{
    StreamingSound* stream = static_cast<StreamingSound*>(handle);
    if (stream == nullptr || m_WorkerThread == nullptr)
        return 0;
    *out = stream->QueryBufferVolume();
    return 1;
}

unsigned long DACOM_API CSoundStreamer::QueryStatus(void* handle)
{
    StreamingSound* stream = static_cast<StreamingSound*>(handle);
    if (stream == nullptr || m_WorkerThread == nullptr)
        return 0;
    switch (stream->m_State - 1)
    {
    case STREAM_READY - 1:
    case STREAM_PRIMING - 1:
    case STREAM_STOPPED - 1:
        return STREAM_STATUS_NOT_PLAYING;
    case STREAM_PLAYING - 1:
    case STREAM_DRAINING - 1:
    case 6:
        return STREAM_STATUS_PLAYING;
    case 4:
        return 3;
    case STREAM_ENDED - 1:
        return STREAM_STATUS_FINISHED;
    default:
        return 0;
    }
}

unsigned long DACOM_API CSoundStreamer::GetReserved58()
{
    return Reserved58;
}

unsigned long DACOM_API CSoundStreamer::GetReserved5C()
{
    return Reserved5C;
}

Genresult DACOM_API CSoundStreamer::SetPan(void* handle, long pan)
{
    StreamingSound* stream = static_cast<StreamingSound*>(handle);
    if (stream == nullptr || m_WorkerThread == nullptr)
        return 0;
    stream->SetPan(pan);
    return 1;
}

Genresult DACOM_API CSoundStreamer::GetPan(void* handle, long* out)
{
    StreamingSound* stream = static_cast<StreamingSound*>(handle);
    if (stream == nullptr || m_WorkerThread == nullptr)
        return 0;
    *out = stream->QueryBufferPan();
    return 1;
}

BOOL WINAPI DllMain(HINSTANCE /*Instance*/, DWORD reason, LPVOID /*Reserved*/)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        // FUN_06ef3890: DACOM_Acquire has no null check. No DisableThreadLibraryCalls.
        CSoundStreamerFactory* factory = new (std::nothrow) CSoundStreamerFactory();
        if (factory == nullptr)
            return TRUE;
        ICOManager* dacom = DACOM_Acquire();
        dacom->RegisterComponent(factory, g_ComponentName, reinterpret_cast<void*>(REGISTER_PRIORITY));
        factory->Release();
    }
    else if (reason == DLL_PROCESS_DETACH)
    {
        if (g_Streamer != nullptr)
        {
            g_Streamer->ShutdownDevice();
            g_Streamer = nullptr;
        }
    }
    return TRUE;
}
