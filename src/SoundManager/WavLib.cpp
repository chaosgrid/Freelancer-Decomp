// The WavLib WAV reader linked into g_SoundManager.dll: RIFF/WAVE parsing of a file mapped through
// an IFileSystem, and whole-file ACM decoding of compressed sounds.
//
// WavLibLoad hands the PCM to an CWavSink while the mapping is still open. Sink and entry point
// are declared in SoundManagerInternal.h; CSoundArchetype::FillFromWav is the caller. FDUMP
// sites report the retail source path of wavlib.cpp.
//
// Retail: g_SoundManager.dll, Src\WavLib\wavlib.cpp.

#include "SoundManagerInternal.h"
#include "ReadFile/ReadFile.h"

#include <cstdlib>
#include <cstring>
#include <mmreg.h>
#include <msacm.h>
#include <stdint.h>

#pragma comment(lib, "msacm32.lib")

namespace
{
    // FDUMP sites inside the statically linked WavLib report wavlib.cpp (06eeadd4).
    void FdumpWavLib(unsigned int flags, int line, const char* message)
    {
        const char* fmt = g_FdumpWarningFmt;
        if (flags == FDUMP_ERROR)
            fmt = g_FdumpErrorFmt;
        g_Fdump((int)flags, fmt, g_WavLibSource, line, message);
    }

    // ---- WavLib (statically linked into g_SoundManager.dll, 06ee8660..06ee8d4d) ----

    HACMDRIVER g_WavLibDriver = nullptr; // DAT_06eeaf7c

    // Instance block handed to acmDriverEnum by FUN_06ee8d00: {name to match, found id}.
    struct AcmDriverSearch
    {
        const char* longName;  // +0
        HACMDRIVERID driverID; // +4
    };

    // LAB_06ee8c60 ACMDRIVERENUMCB: TRUE keeps enumerating, FALSE stops (match stored).
    BOOL CALLBACK WavLibAcmEnum(HACMDRIVERID driverID, DWORD_PTR instance, DWORD /*Support*/)
    {
        AcmDriverSearch* search = reinterpret_cast<AcmDriverSearch*>(instance);
        if (search == nullptr || search->longName == nullptr)
            return TRUE;
        ACMDRIVERDETAILSA details;
        details.cbStruct = 0x398;
        if (acmDriverDetailsA(driverID, &details, 0) != 0)
            return TRUE;
        // SOUND-ACM-DECODE-ONLY (docs/deviations.md): deviation, the decode-only codec is
        // accepted too. Owner-requested; remove only on owner instruction.
        if (strcmp(search->longName, details.szLongName) != 0 &&
            strcmp(details.szLongName, "Fraunhofer IIS MPEG Layer-3 Codec (decode only)") != 0)
            return TRUE;
        search->driverID = driverID;
        return FALSE;
    }

    // FUN_06ee8d00 cdecl: enumerate for LongName, then open whatever id the search left
    // (still 0 when nothing matched - acmDriverOpen then fails).
    HACMDRIVER WavLibOpenAcmDriver(const char* longName)
    {
        AcmDriverSearch search;
        search.longName = longName;
        search.driverID = nullptr;
        if (acmDriverEnum(WavLibAcmEnum, reinterpret_cast<DWORD_PTR>(&search), 0) != 0)
            return nullptr;
        HACMDRIVER driver = nullptr;
        if (acmDriverOpen(&driver, search.driverID, 0) != 0)
            return nullptr;
        return driver;
    }

    // FUN_06ee8660: unconditional (the caller FUN_06ee86c0 tests DAT_06eeaf7c first).
    // The name is .data:06eeae38 - the "(advanced)" codec, same as SoundStreamer's.
    void WavLibInitAcmDriver()
    {
        g_WavLibDriver = WavLibOpenAcmDriver("Fraunhofer IIS MPEG Layer-3 Codec (advanced)");
        if (g_WavLibDriver == nullptr)
            FdumpWavLib(FDUMP_ERROR, 0x20, "StreamingSound: missing MP3 codec?");
    }

    // Stack object of FUN_06ee8960: {file system, map handle, view, mapped size, read cursor}.
    // Its destructor FUN_06ee8c00 is the EH unwind action (LAB_06ee8f88) and is inlined on every
    // normal exit as well.
    struct WavLibMap
    {
        IFileSystem* m_FileSystem;   // +0x00
        int m_Handle;                // +0x04
        const unsigned char* m_View; // +0x08
        unsigned long m_Size;        // +0x0C
        unsigned long m_Cursor;      // +0x10

        // FUN_06ee8c00
        ~WavLibMap()
        {
            if (m_Handle != -1 && m_FileSystem != nullptr)
            {
                m_FileSystem->CloseFile((unsigned long)m_Handle); // +0x10
                m_Handle = -1;
            }
        }

        // FUN_06ee8c30.
        const unsigned char* Range(unsigned long offset, unsigned long length) const
        {
            if (m_Handle == -1)
                return nullptr;
            if (offset + length > m_Size)
                return nullptr;
            return m_View + offset;
        }
    };

    // FUN_06ee86c0: whole-file ACM decode of a compressed WAV; the PCM goes to the sink
    // and is freed afterwards. Trim (encoder delay) and fact (sample count) are honoured only
    // when positive.
    unsigned char WavLibAcmDecode(const WAVEFORMATEX* src, const unsigned char* data, unsigned long dataSize,
                                  unsigned long trimSamples, unsigned long factSamples, CWavSink* sink)
    {
        if (g_WavLibDriver == nullptr)
            WavLibInitAcmDriver();
        ACMSTREAMHEADER header;
        memset(&header, 0, sizeof(header));
        WAVEFORMATEX dst;                    // retail sets only the tag before the suggest
        dst.wFormatTag = WAVE_FORMAT_PCM;
        unsigned char ok = 0;
        HACMSTREAM acm = nullptr;
        if (acmFormatSuggest(g_WavLibDriver, const_cast<WAVEFORMATEX*>(src), &dst, 0x12,
                             ACM_FORMATSUGGESTF_WFORMATTAG) != 0)
            return 0;
        if (acmStreamOpen(&acm, g_WavLibDriver, const_cast<WAVEFORMATEX*>(src), &dst, nullptr, 0, 0,
                          ACM_STREAMOPENF_NONREALTIME) != 0)
            return 0;
        header.cbStruct = 0x54;
        header.cbSrcLength = dataSize;
        if (dataSize < src->nBlockAlign) // unsigned
            header.cbSrcLength = src->nBlockAlign;
        header.cbSrcLengthUsed = 0;
        header.cbDstLength = 0;
        if (acmStreamSize(acm, header.cbSrcLength, &header.cbDstLength, ACM_STREAMSIZEF_SOURCE) == 0)
        {
            header.cbDstLength += 0x2000;
            header.cbDstLengthUsed = 0;
            header.pbSrc = const_cast<unsigned char*>(data);
            header.pbDst = static_cast<unsigned char*>(malloc(header.cbDstLength));
            if (header.pbDst != nullptr && acmStreamPrepareHeader(acm, &header, 0) == 0)
            {
                if (acmStreamConvert(acm, &header, ACM_STREAMCONVERTF_END) != 0 ||
                    header.cbDstLengthUsed == 0)
                    FdumpWavLib(FDUMP_ERROR, 0x119, "WavLib: failed to decompress sound.\n");
                else if (header.cbSrcLength != header.cbSrcLengthUsed)
                    FdumpWavLib(FDUMP_ERROR, 0x120, "WavLib: did not decode entire sound.\n");
                else
                {
                    unsigned long used = header.cbDstLengthUsed;
                    if (used == header.cbDstLength)
                        FdumpWavLib(FDUMP_WARNING, 0x129, "WavLib: possible incomplete ACM decode.\n");
                    // Signed division by 8.
                    const int frameBytes =
                        ((int)dst.wBitsPerSample * (int)dst.nChannels) / 8;
                    const unsigned char* pcm = header.pbDst;
                    const int trim = (int)trimSamples;
                    if (trim > 0)
                    {
                        const unsigned long skip = (unsigned long)(frameBytes * trim);
                        if (skip < used)
                        {
                            pcm += skip; // the pointer advances; nothing is moved
                            used -= skip;
                        }
                    }
                    const int fact = (int)factSamples;
                    if (fact > 0)
                    {
                        const unsigned long cap = (unsigned long)(frameBytes * fact);
                        if (used > cap)
                            used = cap;
                    }
                    unsigned short fmt8[4];
                    fmt8[0] = dst.nChannels;
                    fmt8[1] = (unsigned short)(dst.wBitsPerSample >> 3);
                    fmt8[2] = (unsigned short)dst.nSamplesPerSec;
                    fmt8[3] = (unsigned short)(fmt8[1] * fmt8[0]);
                    ok = sink->Consume(fmt8, pcm, used);
                }
            }
        }
        // Common exit.
        if (acm == nullptr)
            return ok;

        if (header.cbStruct != 0)
            acmStreamUnprepareHeader(acm, &header, 0);
        if (header.pbDst != nullptr)
        {
            free(header.pbDst);
            header.pbDst = nullptr;
        }
        acmStreamClose(acm, 0);
        return ok;
    }
}

// FUN_06ee8960: map the file through the caller's IFileSystem (+0x3C/+0x40/+0x28),
// walk RIFF/WAVE, and hand fmt/data to the sink while the mapping is open. PCM goes to the
// sink as is; anything else through FUN_06ee86c0. Returns the sink's result, 0 on any
// failure. No path and no other file access.
unsigned char WavLibLoad(IFileSystem* fileSystem, CWavSink* sink)
{
    WavLibMap map;
    map.m_FileSystem = fileSystem;
    map.m_Handle = -1;
    map.m_View = nullptr;
    map.m_Size = 0;
    map.m_Cursor = 0;
    if (fileSystem == nullptr)
        return 0;
    map.m_Handle = fileSystem->CreateMapping(0, 0, 2, 0, 0, 0);
    if (map.m_Handle == -1)
        return 0;
    map.m_View = reinterpret_cast<const unsigned char*>((uintptr_t)(unsigned int)(
        fileSystem->MapFileView((unsigned long)map.m_Handle, 4, 0, 0, 0)));
    map.m_Size = fileSystem->GetSize(0, 0);
    map.m_Cursor = 0;
    if (map.m_View == nullptr)
        return 0;
    const RIFFLIST* riff = reinterpret_cast<const RIFFLIST*>(map.Range(0, 0xC));
    if (riff == nullptr)
        return 0;
    map.m_Cursor += 0xC;
    if (riff->fcc != 0x46464952 || riff->fccListType != 0x45564157) // "RIFF" / "WAVE"
        return 0;
    // A chunk pointer addresses its 8-byte header; the last chunk of each kind wins.
    const RIFFCHUNK* fmtChunk = nullptr;
    const RiffDwordChunk* factChunk = nullptr;
    const RiffDwordChunk* trimChunk = nullptr;
    const RIFFCHUNK* dataChunk = nullptr;
    for (;;)
    {
        const RIFFCHUNK* chunk = reinterpret_cast<const RIFFCHUNK*>(map.Range(map.m_Cursor, 8));
        if (chunk == nullptr)
            break;
        map.m_Cursor += 8;
        const unsigned long id = chunk->fcc;
        if (id == 0x74636166) // "fact"
            factChunk = reinterpret_cast<const RiffDwordChunk*>(chunk);
        else if (id == 0x6D697274) // "trim"
            trimChunk = reinterpret_cast<const RiffDwordChunk*>(chunk);
        else if (id == 0x20746D66) // "fmt "
            fmtChunk = chunk;
        else if (id == 0x61746164) // "data"
            dataChunk = chunk;
        // No even-size padding; the signed sum is clamped to [0, mapped size].
        long next = (long)(chunk->cb + map.m_Cursor);
        if (next < 0)
            next = 0;
        if (next > (long)map.m_Size)
            next = (long)map.m_Size;
        map.m_Cursor = (unsigned long)next;
    }
    if (fmtChunk == nullptr || dataChunk == nullptr)
        return 0;
    const WAVEFORMATEX* format = reinterpret_cast<const WAVEFORMATEX*>(fmtChunk + 1);
    const unsigned short tag = format->wFormatTag;
    if (fmtChunk->cb < (tag == WAVE_FORMAT_PCM ? 0xEu : 0x12u))
        return 0;
    unsigned long factSamples = 0xFFFFFFFF;
    if (factChunk != nullptr && factChunk->header.cb >= 4)
        factSamples = factChunk->value;
    unsigned long trimSamples = 0xFFFFFFFF;
    if (trimChunk != nullptr && trimChunk->header.cb == 4)
        trimSamples = trimChunk->value;
    const unsigned char* samples = reinterpret_cast<const unsigned char*>(dataChunk + 1);
    if (tag != WAVE_FORMAT_PCM)
        return WavLibAcmDecode(format, samples, dataChunk->cb, trimSamples, factSamples, sink);
    unsigned short fmt8[4];
    fmt8[0] = format->nChannels;
    fmt8[1] = (unsigned short)(format->wBitsPerSample >> 3);
    fmt8[2] = (unsigned short)format->nSamplesPerSec;
    fmt8[3] = (unsigned short)(fmt8[1] * fmt8[0]);
    return sink->Consume(fmt8, samples, dataChunk->cb);
}
