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

    void StreamingSoundStop(StreamingSound* stream);
    unsigned char PumpHandle(StreamingSound* stream);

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

    // FUN_06ef1990 call sites (StopStream, ShutdownDevice): no handle test of their own.
    void StopHandle(StreamingSound* stream)
    {
        StreamingSoundStop(stream);
    }

    // FUN_06ef1d10. No handle test.
    void StartHandle(StreamingSound* stream)
    {
        if (stream->wantPlay == 0)
            stream->wantPlay = 1;
        if (stream->state == STREAM_READY || stream->state == STREAM_ENDED || stream->state == STREAM_STOPPED)
            stream->state = STREAM_PRIMING;
    }

    // FUN_06ef1d70: the buffer's value when it answers, else the cached +0x88.
    long QueryBufferVolume(StreamingSound* stream)
    {
        if (stream->buffer != nullptr)
        {
            long queried = 0;
            if (stream->buffer->GetVolume(&queried) >= 0)
                return queried;
        }
        return stream->volume;
    }

    long QueryBufferPan(StreamingSound* stream)
    {
        if (stream->buffer != nullptr)
        {
            long queried = 0;
            if (stream->buffer->GetPan(&queried) >= 0)
                return queried;
        }
        return stream->pan;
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

    // FUN_06ef1200: the 0x110 stream handle ctor. No null test on Name. Retail leaves
    // +0xAC..+0xB4 and +0xEA unwritten (operator new memory); the port's calloc gives 0, and
    // none of them is read before LoadWav / the decoder writes it.
    void ConstructStreamHandle(StreamingSound* stream, const char* name, IDAComponent* fileSystem)
    {
        const size_t nameLen = strlen(name);
        stream->path = static_cast<char*>(malloc(nameLen + 1));
        memcpy(stream->path, name, nameLen + 1);
        stream->pathLen = (unsigned long)nameLen;
        stream->pathCap = (unsigned long)(nameLen + 1);
        stream->fileSystem = fileSystem;
        if (fileSystem != nullptr)
            fileSystem->AddRef();
        stream->fileHandle = 0xFFFFFFFF;
        stream->mapHandle = 0xFFFFFFFF;
        stream->factSamples = 0xFFFFFFFF;
        stream->encoderDelayBytes = -1;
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

    void ReopenAcmStream(StreamingSound* stream);
    void AdvanceSourceOrDrain(StreamingSound* stream, unsigned long used);
    void SilenceLocked(StreamingSound* stream);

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

    unsigned long PcmFrameBytes(StreamingSound* stream)
    {
        const unsigned long bits = (unsigned long)stream->pcmBits;
        const unsigned long channels = (unsigned long)stream->pcmChannels;
        const long product = (long)(bits * channels);
        return (unsigned long)((product + (product >> 31 & 7)) >> 3);
    }

    unsigned char DecodeHeapExhausted(StreamingSound* stream)
    {
        if (stream->decodeHeap == nullptr)
            return 1;
        if (stream->decodeRead < stream->decodeFilled)
            return 0;
        return 1;
    }

    // retail FUN_06ef28c0
    unsigned char* PeekMapped(StreamingSound* stream, unsigned long offset, unsigned long size)
    {
        // Unsigned range check; no view test.
        if (stream->mapHandle == 0xFFFFFFFF)
            return nullptr;
        if (offset + size > stream->mappedSize)
            return nullptr;
        return stream->mappedView + offset;
    }

    // retail FUN_06ef2850
    unsigned char MapFileView(StreamingSound* stream)
    {
        if (stream->fileSystem == nullptr)
            return 0;
        IFileSystem* fs = static_cast<IFileSystem*>(stream->fileSystem);
        // +0x3C CreateFileMappingA-like, +0x40 MapViewOfFile-like, +0x28 GetSize
        const unsigned long map =
            (unsigned long)fs->CreateMapping(stream->fileHandle, 0, 2, 0, 0, 0);
        stream->mapHandle = map;
        if (map == 0xFFFFFFFF)
            return 0;
        const unsigned long view = (unsigned long)fs->MapFileView(map, 4, 0, 0, 0);
        stream->mappedView = reinterpret_cast<unsigned char*>(view);
        stream->mappedSize = fs->GetSize(stream->fileHandle, 0);
        stream->readCursor = 0;
        return stream->mappedView != nullptr ? 1 : 0;
    }

    void OpenNestedWavFile(StreamingSound* stream)
    {
        if (stream->path == nullptr || stream->path[0] == 0)
        {
            stream->fileHandle = 0;
            return;
        }
        FileSystemAggDesc desc = {};
        desc.size = offsetof(FileSystemDesc, m_MemBuffer);
        desc.componentName = "FileSystem";
        desc.dataPath = stream->path;
        desc.access = GENERIC_READ;
        desc.shareMode = FILE_SHARE_READ;
        desc.creation = OPEN_EXISTING;
        desc.flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN;
        desc.findHandle = 0xFFFFFFFF;
        stream->fileHandle = static_cast<IFileSystem*>(stream->fileSystem) // +0x7C
                                 ->OpenByDesc(reinterpret_cast<FileSystemDesc*>(&desc));
    }

    // retail FUN_06ef1040 — play cursor, not the buffer pointer
    unsigned long GetPlayCursor(StreamingSound* stream)
    {
        if (stream->state != STREAM_PRIMING && stream->state != STREAM_PLAYING && stream->state != STREAM_DRAINING)
            return 0;
        if (stream->buffer == nullptr)
            return 0;
        DWORD play = 0;
        const HRESULT hr = stream->buffer->GetCurrentPosition(&play, nullptr);
        if (hr < 0)
            return 0;
        return play;
    }

    // retail FUN_06ef1080
    unsigned long GetBufferedBytes(StreamingSound* stream)
    {
        const unsigned long play = GetPlayCursor(stream);
        const unsigned long write = stream->writeCursor;
        if (write >= play)
            return write - play;
        return (stream->bufferBytes - play) + write;
    }

    // retail FUN_06ef10b0
    unsigned long ComputeLockFree(StreamingSound* stream, unsigned long* lock1, unsigned long* lock2)
    {
        *lock1 = 0;
        *lock2 = 0;
        if (stream->state != STREAM_PRIMING && stream->state != STREAM_PLAYING)
            return 0;
        const unsigned long play = GetPlayCursor(stream);
        const unsigned long write = stream->writeCursor;
        if (write < play)
        {
            *lock1 = play - write;
            return *lock1;
        }
        if (write < stream->bufferBytes)
        {
            *lock1 = stream->bufferBytes - write;
            *lock2 = play;
            return *lock1 + *lock2;
        }
        *lock1 = play;
        return *lock1;
    }

    // retail FUN_06ef23c0
    unsigned char LockBufferRegion(StreamingSound* stream, unsigned long want)
    {
        // Want == 0 or a failed Lock (no buffer test) clears only the two pointers; the byte
        // counts are left as they are.
        if (stream->writeCursor >= stream->bufferBytes)
            stream->writeCursor = 0;
        if (want != 0)
        {
            const HRESULT hr = stream->buffer->Lock(stream->writeCursor, want, &stream->lockPtr1,
                                                    &stream->lockBytes1, &stream->lockPtr2,
                                                    &stream->lockBytes2, 0);
            if (hr >= 0)
                return 1;
        }
        stream->lockPtr1 = nullptr;
        stream->lockPtr2 = nullptr;
        return 0;
    }

    // retail FUN_06ef22d0
    unsigned long TrimEncoderDelay(StreamingSound* stream, unsigned char* dest, unsigned long count)
    {
        long delay = stream->encoderDelayBytes;
        if (delay > 0)
        {
            if (delay < (long)count)
            {
                const unsigned long skip = (unsigned long)delay;
                memmove(dest, dest + skip, count - skip);
                stream->encoderDelayBytes = 0;
                count -= skip;
            }
            else
            {
                stream->encoderDelayBytes = delay - (long)count;
                count = 0;
            }
        }
        if (stream->factSamples != 0xFFFFFFFF)
        {
            const unsigned long limit = PcmFrameBytes(stream) * stream->factSamples;
            if ((long)(stream->emittedPcm + count) >= (long)limit)
            {
                count = limit - stream->emittedPcm;
                stream->acmHeader.cbSrcLengthUsed = stream->dataSize - stream->dataCursor;
                if (stream->loop != 0)
                    ReopenAcmStream(stream);
                stream->decodeRead = 0;
                stream->decodeFilled = 0;
                stream->encoderDelayBytes = -1;
            }
        }
        stream->emittedPcm += count;
        return count;
    }

    // retail FUN_06ef2440
    unsigned long UnlockAdvance(StreamingSound* stream, unsigned long used1, unsigned long used2)
    {
        if (stream->lockPtr1 == nullptr)
            return 0;
        unsigned long trimmed1 = 0;
        unsigned long trimmed2 = 0;
        if (used1 != 0)
            trimmed1 = TrimEncoderDelay(stream, static_cast<unsigned char*>(stream->lockPtr1), used1);
        if (used2 != 0)
        {
            if (stream->encoderDelayBytes != -1)
                trimmed2 = TrimEncoderDelay(stream, static_cast<unsigned char*>(stream->lockPtr2), used2);
        }
        // No buffer test.
        stream->buffer->Unlock(stream->lockPtr1, trimmed1, stream->lockPtr2, trimmed2);
        stream->lockPtr1 = nullptr;
        stream->lockPtr2 = nullptr;
        if (trimmed2 == 0)
        {
            stream->writeCursor += trimmed1;
            return trimmed1;
        }
        stream->writeCursor = trimmed2;
        return trimmed1 + trimmed2;
    }

    // retail FUN_06ef1fb0
    void PrepareAcmSource(StreamingSound* stream, unsigned long want)
    {
        if (want < stream->decodeOutSize)
            want = stream->decodeOutSize;
        if (stream->dataCursor >= stream->dataSize)
        {
            stream->dataCursor = 0;
            stream->emittedPcm = 0;
            stream->decodeRead = 0;
            stream->decodeFilled = 0;
        }
        unsigned long remain = stream->dataSize - stream->dataCursor;
        if (remain < want)
            want = remain;
        if (want == 0)
            return;
        stream->acmHeader.pbSrc = stream->dataPtr + stream->dataCursor;
        stream->acmHeader.cbSrcLength = want;
        stream->acmHeader.cbSrcLengthUsed = 0;
    }

    // retail FUN_06ef2190
    unsigned char AcmConvertBlock(StreamingSound* stream, void* dest, unsigned long destBytes)
    {
        stream->acmHeader.cbSrcLengthUsed = 0;
        stream->acmHeader.cbDstLengthUsed = 0;
        if (stream->acmStream == nullptr)
            return 0;
        // -1 passes through; both divisions are unguarded.
        unsigned long srcWant = 0;
        if (destBytes == 0xFFFFFFFF)
            srcWant = 0xFFFFFFFF;
        else
        {
            srcWant = stream->alignedSize * destBytes / stream->bytesPerSec;
            srcWant = AlignDown(srcWant, stream->decodeOutSize);
        }
        PrepareAcmSource(stream, srcWant);
        if (stream->acmHeader.pbSrc == nullptr || stream->acmHeader.cbSrcLength == 0)
            return 0;
        WAVEFORMATEX* fmt = stream->fmtBlob;
        if (fmt->wFormatTag == WAVE_FORMAT_MPEGLAYER3 &&
            stream->acmHeader.pbSrc == stream->dataPtr && stream->encoderDelayBytes == -1)
            stream->encoderDelayBytes = (long)(PcmFrameBytes(stream) * stream->trimSamples);
        stream->acmHeader.cbDstLength = destBytes;
        stream->acmHeader.pbDst = static_cast<LPBYTE>(dest);
        unsigned long flags = 0x24;
        if (stream->acmHeader.pbSrc == stream->dataPtr)
            flags = 0x14;
        const unsigned long srcEnd = stream->dataCursor + stream->acmHeader.cbSrcLength;
        if (srcEnd >= stream->dataSize && stream->acmHeader.cbSrcLength > stream->decodeOutSize)
        {
            unsigned long reduced = stream->acmHeader.cbSrcLength - stream->decodeOutSize;
            if (reduced < stream->decodeOutSize)
                reduced = stream->decodeOutSize;
            stream->acmHeader.cbSrcLength = reduced;
        }
        acmStreamPrepareHeader(stream->acmStream, &stream->acmHeader, 0);
        const MMRESULT convertHr =
            acmStreamConvert(stream->acmStream, &stream->acmHeader, flags);
        const MMRESULT unprepHr =
            acmStreamUnprepareHeader(stream->acmStream, &stream->acmHeader, 0);
        if (convertHr == 0 && unprepHr == 0)
            return 1;
        return 0;
    }

    void ReopenAcmStream(StreamingSound* stream)
    {
        if (stream->acmStream == nullptr)
            return;
        acmStreamClose(stream->acmStream, 0);
        stream->acmStream = nullptr;
        WAVEFORMATEX* src = stream->fmtBlob;
        WAVEFORMATEX* dst = reinterpret_cast<WAVEFORMATEX*>(&stream->pcmTag);
        if (acmStreamOpen(&stream->acmStream, g_FraunhoferDriver, src, dst, nullptr, 0, 0,
                          ACM_STREAMOPENF_NONREALTIME) != 0)
            Fdump(FDUMP_ERROR, 0x3FD, "StreamingSound: unable to re-open stream");
    }

    void SilenceLocked(StreamingSound* stream)
    {
        if (stream->silenceBytes == 0)
            return;
        const unsigned long buffered = GetBufferedBytes(stream);
        if (stream->bufferBytes - buffered < stream->silenceBytes)
            return;
        if (LockBufferRegion(stream, stream->silenceBytes) == 0)
        {
            stream->silenceBytes = 0;
            return;
        }
        ZeroBytes(stream->lockPtr1, stream->lockBytes1);
        ZeroBytes(stream->lockPtr2, stream->lockBytes2);
        // No buffer test.
        stream->buffer->Unlock(stream->lockPtr1, stream->lockBytes1, stream->lockPtr2,
                               stream->lockBytes2);
        stream->lockPtr1 = nullptr;
        stream->lockPtr2 = nullptr;
        stream->silenceBytes = 0;
    }

    void AdvanceSourceOrDrain(StreamingSound* stream, unsigned long used)
    {
        stream->dataCursor += used;
        if (stream->dataCursor < stream->dataSize)
            return;
        if (stream->loop != 0)
        {
            ReopenAcmStream(stream);
            if (DecodeHeapExhausted(stream) == 0)
                return;
            if (stream->encoderDelayBytes != -1)
                stream->encoderDelayBytes = -1;
            stream->dataCursor = 0;
            stream->emittedPcm = 0;
            return;
        }
        if (DecodeHeapExhausted(stream) == 0)
        {
            stream->drainEndCursor = 0xFFFFFFFF;
            return;
        }
        stream->state = STREAM_DRAINING;
        stream->drainStartCursor = GetPlayCursor(stream);
        stream->drainEndCursor = stream->writeCursor;
        stream->silenceBytes = stream->bytesPerSec >> 2;
        SilenceLocked(stream);
        stream->encoderDelayBytes = -1;
    }

    unsigned long CopyHeapIntoLocks(StreamingSound* stream, unsigned long lock1, unsigned long lock2)
    {
        unsigned long copied1 = 0;
        if (stream->decodeHeap != nullptr)
        {
            unsigned long avail = stream->decodeFilled - stream->decodeRead;
            unsigned long take = lock1;
            if (avail < take)
                take = avail;
            if (take != 0)
            {
                CopyBytes(stream->lockPtr1, stream->decodeHeap + stream->decodeRead, take);
                stream->decodeRead += take;
                copied1 = take;
            }
        }
        unsigned long copied2 = 0;
        if (stream->decodeHeap != nullptr)
        {
            unsigned long avail = stream->decodeFilled - stream->decodeRead;
            unsigned long take = lock2;
            if (avail < take)
                take = avail;
            if (take != 0)
            {
                CopyBytes(stream->lockPtr2, stream->decodeHeap + stream->decodeRead, take);
                stream->decodeRead += take;
                copied2 = take;
            }
        }
        stream->lockBytes1 = copied1;
        stream->lockBytes2 = copied2;
        return copied1 + copied2;
    }

    // retail FUN_06ef1df0
    unsigned long FillPcmLocked(StreamingSound* stream, unsigned long want)
    {
        unsigned long copied = 0;
        if (want == 0)
            return 0;
        while (copied < want)
        {
            unsigned long lock1 = 0;
            unsigned long lock2 = 0;
            unsigned long freeValue = ComputeLockFree(stream, &lock1, &lock2);
            unsigned long take = want - copied;
            if (freeValue < take)
                take = freeValue;
            const unsigned long remain = stream->dataSize - stream->dataCursor;
            if (remain < take)
                take = remain;
            if (take == 0)
                return copied;
            if (LockBufferRegion(stream, take) == 0)
                return copied;
            unsigned char* src = stream->dataPtr + stream->dataCursor;
            CopyBytes(stream->lockPtr1, src, stream->lockBytes1);
            if (stream->lockBytes2 != 0)
                CopyBytes(stream->lockPtr2, src + stream->lockBytes1, stream->lockBytes2);
            const unsigned long used =
                UnlockAdvance(stream, stream->lockBytes1, stream->lockBytes2);
            AdvanceSourceOrDrain(stream, used);
            copied += used;
        }
        return copied;
    }

    // retail FUN_06ef24f0
    void FillAcmBlock(StreamingSound* stream, unsigned long want)
    {
        if (stream->acmStream == nullptr || want == 0)
            return;
        if (stream->writeCursor >= stream->bufferBytes)
            stream->writeCursor = 0;
        if (stream->decodeHeap != nullptr && stream->decodeRead < stream->decodeFilled)
        {
            if (LockBufferRegion(stream, want) == 0)
                return;
            CopyHeapIntoLocks(stream, stream->lockBytes1, stream->lockBytes2);
            // The amount written (after the encoder-delay trim) comes off the request, not the
            // bytes copied out of the heap.
            const unsigned long written =
                UnlockAdvance(stream, stream->lockBytes1, stream->lockBytes2);
            if (stream->acmHeader.cbSrcLengthUsed != 0)
            {
                AdvanceSourceOrDrain(stream, stream->acmHeader.cbSrcLengthUsed);
                stream->acmHeader.cbSrcLengthUsed = 0;
            }
            if (stream->decodeHeap != nullptr && stream->decodeRead < stream->decodeFilled)
                return;
            want -= written;
        }
        if (want == 0)
            return;
        if (LockBufferRegion(stream, want) == 0)
            return;
        // A lock smaller than the decode heap converts into the heap and copies out; otherwise
        // the convert goes straight into the first lock region. A failed convert only clears the
        // success byte.
        unsigned char ok = 1;
        if (stream->lockBytes1 < stream->decodeCap)
        {
            if (AcmConvertBlock(stream, stream->decodeHeap, stream->decodeCap) == 0)
                ok = 0;
            const unsigned long produced = stream->acmHeader.cbDstLengthUsed;
            if (produced != 0)
            {
                stream->decodeRead = 0;
                stream->decodeFilled = produced;
                CopyHeapIntoLocks(stream, stream->lockBytes1, stream->lockBytes2);
                stream->acmHeader.cbDstLengthUsed = stream->lockBytes1 + stream->lockBytes2;
            }
            else
            {
                stream->lockBytes1 = 0;
                stream->lockBytes2 = 0;
            }
        }
        else
        {
            if (AcmConvertBlock(stream, stream->lockPtr1, stream->lockBytes1) == 0)
                ok = 0;
            stream->lockBytes1 = stream->acmHeader.cbDstLengthUsed;
            stream->lockBytes2 = 0;
        }
        UnlockAdvance(stream, stream->lockBytes1, stream->lockBytes2);
        if (ok == 0)
            return;

        if (stream->acmHeader.cbSrcLengthUsed != 0)
        {
            AdvanceSourceOrDrain(stream, stream->acmHeader.cbSrcLengthUsed);
            stream->acmHeader.cbSrcLength = 0;
            stream->acmHeader.cbSrcLengthUsed = 0;
        }
        stream->acmHeader.cbDstLength = 0;
        stream->acmHeader.cbDstLengthUsed = 0;
    }

    // retail FUN_06ef27a0
    void FillStreamEntry(StreamingSound* stream, unsigned long want)
    {
        if (stream->state != STREAM_PRIMING && stream->state != STREAM_PLAYING)
            return;
        unsigned long lock1 = 0;
        unsigned long lock2 = 0;
        const unsigned long freeValue = ComputeLockFree(stream, &lock1, &lock2);
        if (freeValue < stream->decodeFilled)
            return;
        if (freeValue < want)
            want = freeValue;
        if (want == 0)
            return;
        if (stream->acmStream != nullptr)
            FillAcmBlock(stream, want);
        else
            FillPcmLocked(stream, want);
    }

    // retail FUN_06ef1990
    void StreamingSoundStop(StreamingSound* stream)
    {
        stream->wantPlay = 0;
        if (stream->state == STREAM_PRIMING || stream->state == STREAM_PLAYING || stream->state == STREAM_DRAINING)
        {
            if (stream->buffer != nullptr)
                stream->buffer->Stop();
            stream->state = STREAM_STOPPED;
        }
    }

    // retail FUN_06ef19d0 (thiscall, no return value). The port is x87 (/arch:IA32): the double
    // operands are exact widenings, the division is the same single rounding step as retail, and
    // the float locals are retail's FSTP float points (see docs/re/audio.md).
    void PrefillAndPlay(StreamingSound* stream)
    {
        stream->state = STREAM_PRIMING;
        stream->wantPlay = 1;
        // Threshold (+0xC4) clamped to 1.0, compared as a double.
        float thresh = stream->threshold;
        if (thresh > 1.0)
            thresh = 1.0f;
        unsigned long buffered = GetBufferedBytes(stream);
        // The rate is rounded to float first. No zero-rate guard: buffered/0 is inf or NaN, and
        // both go on to Play.
        const float rateF = (float)(unsigned long long)stream->bytesPerSec;
        const double seconds =
            (double)(unsigned long long)buffered / (double)rateF;
        if (seconds < (double)thresh)
        {
            const unsigned long block = stream->pcmBlock; // +0xE4
            unsigned long want = 0;
            if (block != 0)
            {
                // The product of two floats is exact in double.
                const unsigned long raw = (unsigned long)(
                    (long long)((double)rateF * (double)thresh));
                want = ((raw + block - 1) / block) * block;
            }
            FillStreamEntry(stream, want);
            // Clamped to 0.25 and kept on the FPU.
            float waitThresh = stream->threshold;
            if (waitThresh > 0.25)
                waitThresh = 0.25f;
            buffered = GetBufferedBytes(stream);
            // This division is by the signed rate. Equal or unordered plays.
            const double seconds2 = (double)(unsigned long long)buffered /
                                    (double)(long)stream->bytesPerSec;
            if ((double)waitThresh > seconds2)
                return;
        }
        if (stream->buffer == nullptr)
        {
            stream->state = STREAM_IDLE;
            Fdump(FDUMP_ERROR, 0x265, "StreamingSound: invalid sound buffer");
            return;
        }
        const HRESULT hr = stream->buffer->Play(0, 0, DSBPLAY_LOOPING);
        if (hr != 0)
        {
            stream->state = STREAM_IDLE;
            Fdump(FDUMP_ERROR, 0x25F, "StreamingSound: failed to play");
            return;
        }
        if (stream->state == STREAM_PRIMING)
            stream->state = STREAM_PLAYING;
    }

    // retail FUN_06ef1b70
    unsigned char PumpHandle(StreamingSound* stream)
    {
        if (stream->state == STREAM_PRIMING)
        {
            if (stream->wantPlay != 0)
                PrefillAndPlay(stream);
        }
        else if (stream->state == STREAM_ENDED || stream->state == STREAM_STOPPED)
            stream->wantPlay = 0;
        else if (stream->state == STREAM_DRAINING)
        {
            if (stream->buffer == nullptr)
            {
                Fdump(FDUMP_ERROR, 0x282, "StreamingSound: missing buffer?");
                stream->state = STREAM_ENDED;
                return 0;
            }
            if (stream->drainEndCursor == 0xFFFFFFFF && DecodeHeapExhausted(stream) != 0)
                stream->drainEndCursor = stream->writeCursor;
            DWORD play = 0;
            const HRESULT hr = stream->buffer->GetCurrentPosition(&play, nullptr);
            unsigned char inside = 0;
            if (hr >= 0)
            {
                const unsigned long startMark = stream->drainStartCursor;
                const unsigned long endMark = stream->drainEndCursor;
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
                if (stream->silenceBytes != 0)
                    SilenceLocked(stream);
            }
            else
            {
                StreamingSoundStop(stream);
                stream->state = STREAM_ENDED;
            }
        }
        // No buffer test.
        if (stream->state == STREAM_PRIMING || stream->state == STREAM_PLAYING || stream->state == STREAM_DRAINING)
        {
            stream->buffer->SetVolume(stream->volume);
            stream->buffer->SetPan(stream->pan);
            return 1;
        }
        return 0;
    }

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
        StopHandle(*scan);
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
            ReleaseStreamResources(stream);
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
            ReleaseStreamResources(stream);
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

void CSoundStreamer::ReleaseStreamResources(StreamingSound* stream)
{
    // The teardown + dtor sequence every retail delete site runs (FUN_06ef1120, FUN_06ef3910,
    // FUN_06ef3ea0, FUN_06ef3ec0); the caller frees the 0x110 block. No null test on the handle.
    stream->bufferReady = 0;
    if (stream->buffer != nullptr)
    {
        stream->buffer->Stop();
        stream->buffer->Release();
        stream->buffer = nullptr;
    }
    stream->dataPtr = nullptr;
    stream->fmtBlob = nullptr;
    if (stream->fileSystem != nullptr)
    {
        IFileSystem* fs = static_cast<IFileSystem*>(stream->fileSystem);
        if (stream->mapHandle != 0xFFFFFFFF)
        {
            fs->CloseFile(stream->mapHandle); // +0x10
            stream->mapHandle = 0xFFFFFFFF;
        }
        if (stream->fileHandle != 0xFFFFFFFF)
        {
            fs->CloseFile(stream->fileHandle); // +0x10
            stream->fileHandle = 0xFFFFFFFF;
        }
        stream->fileSystem->Release();
        stream->fileSystem = nullptr;
    }
    if (stream->acmStream != nullptr)
    {
        free(stream->decodeHeap);
        stream->decodeHeap = nullptr;
        stream->acmHeader.pbSrc = nullptr;
        stream->acmHeader.pbDst = nullptr;
        acmStreamClose(stream->acmStream, 0);
        stream->acmStream = nullptr;
    }
    stream->state = STREAM_IDLE;
    // FUN_06ef3ea0: +0xA8 freed again when still set (no ACM stream but a decode heap).
    if (stream->decodeHeap != nullptr)
    {
        free(stream->decodeHeap);
        stream->decodeHeap = nullptr;
    }
    free(stream->path);
    stream->path = nullptr;
}

bool CSoundStreamer::OpenAcmStream(StreamingSound* stream)
{
    // FUN_06ef13d0. No handle check.
    if (stream->dataPtr == nullptr)
        return false;
    WAVEFORMATEX* src = stream->fmtBlob;
    WAVEFORMATEX* dst = reinterpret_cast<WAVEFORMATEX*>(&stream->pcmTag);
    dst->wFormatTag = WAVE_FORMAT_PCM;
    if (acmFormatSuggest(g_FraunhoferDriver, src, dst, 0x12, ACM_FORMATSUGGESTF_WFORMATTAG) != 0)
        return false;
    if (acmStreamOpen(&stream->acmStream, g_FraunhoferDriver, src, dst, nullptr, 0, 0,
                      ACM_STREAMOPENF_NONREALTIME) != 0)
        return false;
    memset(&stream->acmHeader, 0, sizeof(stream->acmHeader));
    stream->acmHeader.cbStruct = 0x54;
    const unsigned long avg = stream->fmtBlob->nAvgBytesPerSec;
    // Low dword of the int64 truncation.
    const double scaled = (double)(unsigned long long)avg *
                          (double)stream->threshold;
    const unsigned long srcGuess = (unsigned long)(long long)scaled;
    stream->acmHeader.cbSrcLength = srcGuess;
    if (acmStreamSize(stream->acmStream, srcGuess, &stream->acmHeader.cbDstLength,
                      ACM_STREAMSIZEF_SOURCE) != 0)
        return false;
    if (acmStreamSize(stream->acmStream, stream->acmHeader.cbDstLength, &stream->acmHeader.cbSrcLength,
                      ACM_STREAMSIZEF_DESTINATION) != 0)
        return false;
    DWORD block = 0;
    const unsigned short srcAlign = stream->fmtBlob->nBlockAlign;
    if (acmStreamSize(stream->acmStream, srcAlign, &block, ACM_STREAMSIZEF_SOURCE) != 0)
        block = 0x1000;
    stream->sourceBlock = block;
    stream->decodeCap = block * 3;
    stream->decodeHeap = static_cast<unsigned char*>(malloc(stream->decodeCap));
    stream->decodeRead = 0;
    stream->decodeFilled = 0;
    DWORD destGuess = 0;
    if (acmStreamSize(stream->acmStream, stream->sourceBlock, &destGuess, ACM_STREAMSIZEF_DESTINATION) == 0)
        stream->decodeOutSize = destGuess;
    else
        stream->decodeOutSize = srcAlign;
    return true;
}

// Direct calls of FUN_06ef27a0 / FUN_06ef1b70 from the worker and StartStream; retail passes the
// handle straight through.
void CSoundStreamer::FillStreamBlock(StreamingSound* stream, unsigned long want)
{
    FillStreamEntry(stream, want);
}

void CSoundStreamer::PumpOneStream(StreamingSound* stream)
{
    PumpHandle(stream);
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
        if (stream->state == STREAM_PRIMING || stream->state == STREAM_PLAYING || stream->state == STREAM_DRAINING)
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
        if (stream->state != STREAM_PRIMING && stream->state != STREAM_PLAYING && stream->state != STREAM_DRAINING)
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
                PumpOneStream(stream);
                if (stream->state != STREAM_PLAYING && stream->state != STREAM_PRIMING)
                    continue;
                const unsigned long buffered = GetBufferedBytes(stream);
                // A zero rate gives inf/NaN, which fails both '<' tests below, as in retail.
                const float rate = (float)(unsigned long long)stream->bytesPerSec;
                const double seconds =
                    (double)(unsigned long long)buffered / (double)rate;
                if (seconds < (double)threshold)
                {
                    unsigned long want = 0;
                    const unsigned long block = stream->pcmBlock;
                    if (block != 0)
                    {
                        const unsigned long raw = (unsigned long)(
                            (long long)((double)threshold * (double)rate));
                        want = ((raw + block - 1) / block) * block;
                    }
                    FillStreamBlock(stream, want);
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
                const unsigned long block = emptiest->pcmBlock;
                if (block != 0)
                {
                    // 4.0f is DAT_06efc170; the rate is multiplied as a signed int.
                    const double raw = (double)(int)count * 4.0 *
                                       (double)0.04f *
                                       (double)(int)emptiest->bytesPerSec;
                    const unsigned long bytes =
                        (unsigned long)(long long)raw;
                    want = ((bytes + block - 1) / block) * block;
                }
                FillStreamBlock(emptiest, want);
            }
            LeaveCriticalSection(&m_Lock);
        }
        MovePendingActive();
        Sleep(0x28);
    }
    m_ThreadFlags |= STREAMER_THREAD_EXITED;
    return 1;
}

bool CSoundStreamer::LoadWav(StreamingSound* stream, const char* path, IDAComponent* fileSystem)
{
    // FUN_06ef1560: retail's arguments are the streamer's DirectSound (+8) and Gain (+0x18).
    (void)path;
    (void)fileSystem;
    if (stream->bufferReady != 0 || stream->state != STREAM_IDLE)
        return false;
    if (m_DirectSound == nullptr)
        return false;
    // Less or equal fails; greater and NaN go on.
    stream->threshold = m_Gain;
    if (m_Gain < 0.0f || m_Gain == 0.0f)
        return false;
    if (stream->fileSystem == nullptr)
        return false;

    OpenNestedWavFile(stream);
    if (MapFileView(stream) == 0)
        return false;

    const RIFFLIST* riff = reinterpret_cast<const RIFFLIST*>(PeekMapped(stream, stream->readCursor, 0xC));
    if (riff == nullptr)
        return false;
    stream->readCursor += 0xC;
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
        RIFFCHUNK* chunk = reinterpret_cast<RIFFCHUNK*>(PeekMapped(stream, stream->readCursor, 8));
        if (chunk == nullptr)
            break;
        stream->readCursor += 8;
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
        long next = (long)(stream->readCursor + size);
        if (next < 0)
            next = 0;
        if (next > (long)stream->mappedSize)
            next = (long)stream->mappedSize;
        stream->readCursor = (unsigned long)next;
        if (fmtHdr != nullptr && factHdr != nullptr && dataHdr != nullptr)
            break;
    }
    if (fmtHdr == nullptr || dataHdr == nullptr)
        return false;

    if (factHdr != nullptr && factHdr->header.cb >= 4)
        stream->factSamples = factHdr->value;
    else
        stream->factSamples = 0xFFFFFFFF;

    stream->fmtBlob = reinterpret_cast<WAVEFORMATEX*>(fmtHdr + 1);
    const unsigned short tag = stream->fmtBlob->wFormatTag;
    const unsigned long fmtSize = fmtHdr->cb;
    if (tag == 1)
    {
        if (fmtSize < 0x10)
            return false;
    }
    else if (fmtSize < 0x12)
        return false;

    if (trimHdr != nullptr && trimHdr->header.cb == 4)
        stream->trimSamples = trimHdr->value;
    else
        stream->trimSamples = 0;

    stream->dataPtr = reinterpret_cast<unsigned char*>(dataHdr + 1);
    stream->dataSize = dataHdr->cb;
    const unsigned short blockAlign = stream->fmtBlob->nBlockAlign;
    const unsigned long avg = stream->fmtBlob->nAvgBytesPerSec;
    stream->alignedSize = AlignUp(avg, blockAlign);

    unsigned long bufferBytes = 0;
    char msg[0x2000];
    if (tag == 1)
    {
        // Low dword of the int64 truncation.
        CopyBytes(&stream->pcmTag, stream->fmtBlob, 0x12);
        stream->bytesPerSec = stream->pcmAvg;
        const double scaled = (double)(unsigned long long)stream->pcmAvg *
                              (double)stream->threshold;
        bufferBytes = (unsigned long)(long long)scaled;
    }
    else
    {
        if (!OpenAcmStream(stream))
        {
            // "" is DAT_06efc14c.
            const char* name = TextOrEmpty(stream->path);
            Fdump(FDUMP_ERROR, 0x1E7,
                  FormatStreamerMessage(msg,
                                        "StreamingSound: Error initializing ACM for WAV file  '%s'\n",
                                        name)); // 06efe14c
            return false;
        }
        stream->bytesPerSec = stream->pcmAvg;
        bufferBytes = stream->acmHeader.cbDstLength;
    }

    if (stream->buffer != nullptr)
    {
        stream->buffer->Release();
        stream->buffer = nullptr;
    }

    DSBUFFERDESC desc = {};
    desc.dwSize = 0x14;
    desc.dwFlags = 0x100C0;
    desc.dwBufferBytes = bufferBytes;
    desc.lpwfxFormat = reinterpret_cast<WAVEFORMATEX*>(&stream->pcmTag);
    const HRESULT createHr = m_DirectSound->CreateSoundBuffer(&desc, &stream->buffer, nullptr);
    if (createHr < 0)
    {
        const char* name = TextOrEmpty(stream->path);
        Fdump(FDUMP_ERROR, 0x208,
              FormatStreamerMessage(msg, "StreamingSound: '%s': createsoundbuffer failed, error=#%08X",
                                    name, (unsigned int)createHr));
        return false;
    }
    // No buffer checks.
    stream->buffer->GetFormat(reinterpret_cast<WAVEFORMATEX*>(&stream->pcmTag), 0x12, nullptr);
    stream->bufferBytes = desc.dwBufferBytes;
    stream->writeCursor = 0;
    stream->emittedPcm = 0;
    stream->decodeRead = 0;
    stream->decodeFilled = 0;
    stream->buffer->SetVolume(stream->volume);
    stream->buffer->SetPan(stream->pan);
    stream->state = STREAM_READY;
    stream->bufferReady = 1;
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
    ConstructStreamHandle(stream, name, fileSystem);
    stream->loop = (unsigned char)((flags >> 1) & 1);
    if (!LoadWav(stream, name, fileSystem))
    {
        char readMsg[0x2000];
        FdumpStreamer(FDUMP_ERROR, 0x254,
                      FormatStreamerMessage(readMsg, "StreamingSound: Error reading WAV file  '%s'\n",
                                            name));
        ReleaseStreamResources(stream);
        free(stream);
        if (ownedFs != nullptr)
            ownedFs->Release();
        return nullptr;
    }

    if ((flags & 1) != 0)
        StartHandle(stream);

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
            ReleaseStreamResources(*scan);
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
            ReleaseStreamResources(*scan);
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
    StopHandle(stream);
    return 1;
}

Genresult DACOM_API CSoundStreamer::StartStream(void* handle)
{
    StreamingSound* stream = static_cast<StreamingSound*>(handle);
    if (stream == nullptr || m_WorkerThread == nullptr)
        return 0;
    StartHandle(stream);
    EnterCriticalSection(&m_Lock);
    PumpOneStream(stream);
    LeaveCriticalSection(&m_Lock);
    return 1;
}

Genresult DACOM_API CSoundStreamer::SetVolume(void* handle, long volume)
{
    StreamingSound* stream = static_cast<StreamingSound*>(handle);
    if (stream == nullptr || m_WorkerThread == nullptr)
        return 0;
    stream->volume = volume;
    if (stream->buffer != nullptr)
        stream->buffer->SetVolume(volume);
    return 1;
}

Genresult DACOM_API CSoundStreamer::GetVolume(void* handle, long* out)
{
    StreamingSound* stream = static_cast<StreamingSound*>(handle);
    if (stream == nullptr || m_WorkerThread == nullptr)
        return 0;
    *out = QueryBufferVolume(stream);
    return 1;
}

unsigned long DACOM_API CSoundStreamer::QueryStatus(void* handle)
{
    StreamingSound* stream = static_cast<StreamingSound*>(handle);
    if (stream == nullptr || m_WorkerThread == nullptr)
        return 0;
    switch (stream->state - 1)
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
    stream->pan = pan;
    if (stream->buffer != nullptr)
        stream->buffer->SetPan(pan);
    return 1;
}

Genresult DACOM_API CSoundStreamer::GetPan(void* handle, long* out)
{
    StreamingSound* stream = static_cast<StreamingSound*>(handle);
    if (stream == nullptr || m_WorkerThread == nullptr)
        return 0;
    *out = QueryBufferPan(stream);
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
