// The WavLib WAV reader linked into SoundManager.dll: RIFF/WAVE parsing of a file mapped through
// an IFileSystem, and whole-file ACM decoding of compressed sounds.
//
// WavLibLoad hands the PCM to an FWavSink while the mapping is still open. Sink and entry point
// are declared in SoundManagerInternal.h; FSoundArchetype::FillFromWav is the caller. FDUMP
// sites report the retail source path of wavlib.cpp.
//
// Retail: SoundManager.dll, Src\WavLib\wavlib.cpp.

#include "SoundManagerInternal.h"
#include "readfile.h"

#include <cstdlib>
#include <cstring>
#include <mmreg.h>
#include <msacm.h>
#include <stdint.h>

#pragma comment(lib, "msacm32.lib")

namespace
{
    // FDUMP sites inside the statically linked WavLib report wavlib.cpp (06eeadd4).
    void FdumpWavLib(unsigned int Flags, int Line, const char* Message)
    {
        const char* Fmt = kFdumpWarningFmt;
        if (Flags == kFdumpError)
            Fmt = kFdumpErrorFmt;
        FDUMP(static_cast<int>(Flags), Fmt, kWavLibSource, Line, Message);
    }

    // ---- WavLib (statically linked into SoundManager.dll, 06ee8660..06ee8d4d) ----

    HACMDRIVER G_WavLibDriver = nullptr; // DAT_06eeaf7c

    // Instance block handed to acmDriverEnum by FUN_06ee8d00: {name to match, found id}.
    struct FAcmDriverSearch
    {
        const char* LongName;  // +0
        HACMDRIVERID DriverId; // +4
    };

    // LAB_06ee8c60 ACMDRIVERENUMCB: TRUE keeps enumerating, FALSE stops (match stored).
    BOOL CALLBACK WavLibAcmEnum(HACMDRIVERID DriverId, DWORD_PTR Instance, DWORD /*Support*/)
    {
        FAcmDriverSearch* Search = reinterpret_cast<FAcmDriverSearch*>(Instance);
        if (Search == nullptr || Search->LongName == nullptr)
            return TRUE;
        ACMDRIVERDETAILSA Details;
        Details.cbStruct = 0x398;
        if (acmDriverDetailsA(DriverId, &Details, 0) != 0)
            return TRUE;
        // SOUND-ACM-DECODE-ONLY (docs/deviations.md): deviation, the decode-only codec is
        // accepted too. Owner-requested; remove only on owner instruction.
        if (strcmp(Search->LongName, Details.szLongName) != 0 &&
            strcmp(Details.szLongName, "Fraunhofer IIS MPEG Layer-3 Codec (decode only)") != 0)
            return TRUE;
        Search->DriverId = DriverId;
        return FALSE;
    }

    // FUN_06ee8d00 cdecl: enumerate for LongName, then open whatever id the search left
    // (still 0 when nothing matched - acmDriverOpen then fails).
    HACMDRIVER WavLibOpenAcmDriver(const char* LongName)
    {
        FAcmDriverSearch Search;
        Search.LongName = LongName;
        Search.DriverId = nullptr;
        if (acmDriverEnum(WavLibAcmEnum, reinterpret_cast<DWORD_PTR>(&Search), 0) != 0)
            return nullptr;
        HACMDRIVER Driver = nullptr;
        if (acmDriverOpen(&Driver, Search.DriverId, 0) != 0)
            return nullptr;
        return Driver;
    }

    // FUN_06ee8660: unconditional (the caller FUN_06ee86c0 tests DAT_06eeaf7c first).
    // The name is .data:06eeae38 - the "(advanced)" codec, same as SoundStreamer's.
    void WavLibInitAcmDriver()
    {
        G_WavLibDriver = WavLibOpenAcmDriver("Fraunhofer IIS MPEG Layer-3 Codec (advanced)");
        if (G_WavLibDriver == nullptr)
            FdumpWavLib(kFdumpError, 0x20, "StreamingSound: missing MP3 codec?");
    }

    // Stack object of FUN_06ee8960: {file system, map handle, view, mapped size, read cursor}.
    // Its destructor FUN_06ee8c00 is the EH unwind action (LAB_06ee8f88) and is inlined on every
    // normal exit as well.
    struct FWavLibMap
    {
        IFileSystem* FileSystem;   // +0x00
        int Handle;                // +0x04
        const unsigned char* View; // +0x08
        unsigned long Size;        // +0x0C
        unsigned long Cursor;      // +0x10

        // FUN_06ee8c00
        ~FWavLibMap()
        {
            if (Handle != -1 && FileSystem != nullptr)
            {
                FileSystem->CloseFile(static_cast<unsigned long>(Handle)); // +0x10
                Handle = -1;
            }
        }

        // FUN_06ee8c30.
        const unsigned char* Range(unsigned long Offset, unsigned long Length) const
        {
            if (Handle == -1)
                return nullptr;
            if (Offset + Length > Size)
                return nullptr;
            return View + Offset;
        }
    };

    // FUN_06ee86c0: whole-file ACM decode of a compressed WAV; the PCM goes to the sink
    // and is freed afterwards. Trim (encoder delay) and fact (sample count) are honoured only
    // when positive.
    unsigned char WavLibAcmDecode(const WAVEFORMATEX* Src, const unsigned char* Data, unsigned long DataSize,
                                  unsigned long TrimSamples, unsigned long FactSamples, FWavSink* Sink)
    {
        if (G_WavLibDriver == nullptr)
            WavLibInitAcmDriver();
        ACMSTREAMHEADER Header;
        memset(&Header, 0, sizeof(Header));
        WAVEFORMATEX Dst;                    // retail sets only the tag before the suggest
        Dst.wFormatTag = WAVE_FORMAT_PCM;
        unsigned char bOk = 0;
        HACMSTREAM Acm = nullptr;
        if (acmFormatSuggest(G_WavLibDriver, const_cast<WAVEFORMATEX*>(Src), &Dst, 0x12,
                             ACM_FORMATSUGGESTF_WFORMATTAG) != 0)
            return 0;
        if (acmStreamOpen(&Acm, G_WavLibDriver, const_cast<WAVEFORMATEX*>(Src), &Dst, nullptr, 0, 0,
                          ACM_STREAMOPENF_NONREALTIME) != 0)
            return 0;
        Header.cbStruct = 0x54;
        Header.cbSrcLength = DataSize;
        if (DataSize < Src->nBlockAlign) // unsigned
            Header.cbSrcLength = Src->nBlockAlign;
        Header.cbSrcLengthUsed = 0;
        Header.cbDstLength = 0;
        if (acmStreamSize(Acm, Header.cbSrcLength, &Header.cbDstLength, ACM_STREAMSIZEF_SOURCE) == 0)
        {
            Header.cbDstLength += 0x2000;
            Header.cbDstLengthUsed = 0;
            Header.pbSrc = const_cast<unsigned char*>(Data);
            Header.pbDst = static_cast<unsigned char*>(malloc(Header.cbDstLength));
            if (Header.pbDst != nullptr && acmStreamPrepareHeader(Acm, &Header, 0) == 0)
            {
                if (acmStreamConvert(Acm, &Header, ACM_STREAMCONVERTF_END) != 0 ||
                    Header.cbDstLengthUsed == 0)
                    FdumpWavLib(kFdumpError, 0x119, "WavLib: failed to decompress sound.\n");
                else if (Header.cbSrcLength != Header.cbSrcLengthUsed)
                    FdumpWavLib(kFdumpError, 0x120, "WavLib: did not decode entire sound.\n");
                else
                {
                    unsigned long Used = Header.cbDstLengthUsed;
                    if (Used == Header.cbDstLength)
                        FdumpWavLib(kFdumpWarning, 0x129, "WavLib: possible incomplete ACM decode.\n");
                    // Signed division by 8.
                    const int FrameBytes =
                        (static_cast<int>(Dst.wBitsPerSample) * static_cast<int>(Dst.nChannels)) / 8;
                    const unsigned char* Pcm = Header.pbDst;
                    const int Trim = static_cast<int>(TrimSamples);
                    if (Trim > 0)
                    {
                        const unsigned long Skip = static_cast<unsigned long>(FrameBytes * Trim);
                        if (Skip < Used)
                        {
                            Pcm += Skip; // the pointer advances; nothing is moved
                            Used -= Skip;
                        }
                    }
                    const int Fact = static_cast<int>(FactSamples);
                    if (Fact > 0)
                    {
                        const unsigned long Cap = static_cast<unsigned long>(FrameBytes * Fact);
                        if (Used > Cap)
                            Used = Cap;
                    }
                    unsigned short Fmt8[4];
                    Fmt8[0] = Dst.nChannels;
                    Fmt8[1] = static_cast<unsigned short>(Dst.wBitsPerSample >> 3);
                    Fmt8[2] = static_cast<unsigned short>(Dst.nSamplesPerSec);
                    Fmt8[3] = static_cast<unsigned short>(Fmt8[1] * Fmt8[0]);
                    bOk = Sink->Consume(Fmt8, Pcm, Used);
                }
            }
        }
        // Common exit.
        if (Acm != nullptr)
        {
            if (Header.cbStruct != 0)
                acmStreamUnprepareHeader(Acm, &Header, 0);
            if (Header.pbDst != nullptr)
            {
                free(Header.pbDst);
                Header.pbDst = nullptr;
            }
            acmStreamClose(Acm, 0);
        }
        return bOk;
    }
}

// FUN_06ee8960: map the file through the caller's IFileSystem (+0x3C/+0x40/+0x28),
// walk RIFF/WAVE, and hand fmt/data to the sink while the mapping is open. PCM goes to the
// sink as is; anything else through FUN_06ee86c0. Returns the sink's result, 0 on any
// failure. No path and no other file access.
unsigned char WavLibLoad(IFileSystem* FileSystem, FWavSink* Sink)
{
    FWavLibMap Map;
    Map.FileSystem = FileSystem;
    Map.Handle = -1;
    Map.View = nullptr;
    Map.Size = 0;
    Map.Cursor = 0;
    if (FileSystem == nullptr)
        return 0;
    Map.Handle = FileSystem->CreateMapping(0, 0, 2, 0, 0, 0);
    if (Map.Handle == -1)
        return 0;
    Map.View = reinterpret_cast<const unsigned char*>(static_cast<uintptr_t>(static_cast<unsigned int>(
        FileSystem->MapFileView(static_cast<unsigned long>(Map.Handle), 4, 0, 0, 0))));
    Map.Size = FileSystem->GetSize(0, 0);
    Map.Cursor = 0;
    if (Map.View == nullptr)
        return 0;
    const RIFFLIST* Riff = reinterpret_cast<const RIFFLIST*>(Map.Range(0, 0xC));
    if (Riff == nullptr)
        return 0;
    Map.Cursor += 0xC;
    if (Riff->fcc != 0x46464952 || Riff->fccListType != 0x45564157) // "RIFF" / "WAVE"
        return 0;
    // A chunk pointer addresses its 8-byte header; the last chunk of each kind wins.
    const RIFFCHUNK* FmtChunk = nullptr;
    const FRiffDwordChunk* FactChunk = nullptr;
    const FRiffDwordChunk* TrimChunk = nullptr;
    const RIFFCHUNK* DataChunk = nullptr;
    for (;;)
    {
        const RIFFCHUNK* Chunk = reinterpret_cast<const RIFFCHUNK*>(Map.Range(Map.Cursor, 8));
        if (Chunk == nullptr)
            break;
        Map.Cursor += 8;
        const unsigned long Id = Chunk->fcc;
        if (Id == 0x74636166) // "fact"
            FactChunk = reinterpret_cast<const FRiffDwordChunk*>(Chunk);
        else if (Id == 0x6D697274) // "trim"
            TrimChunk = reinterpret_cast<const FRiffDwordChunk*>(Chunk);
        else if (Id == 0x20746D66) // "fmt "
            FmtChunk = Chunk;
        else if (Id == 0x61746164) // "data"
            DataChunk = Chunk;
        // No even-size padding; the signed sum is clamped to [0, mapped size].
        long Next = static_cast<long>(Chunk->cb + Map.Cursor);
        if (Next < 0)
            Next = 0;
        if (Next > static_cast<long>(Map.Size))
            Next = static_cast<long>(Map.Size);
        Map.Cursor = static_cast<unsigned long>(Next);
    }
    if (FmtChunk == nullptr || DataChunk == nullptr)
        return 0;
    const WAVEFORMATEX* Format = reinterpret_cast<const WAVEFORMATEX*>(FmtChunk + 1);
    const unsigned short Tag = Format->wFormatTag;
    if (FmtChunk->cb < (Tag == WAVE_FORMAT_PCM ? 0xEu : 0x12u))
        return 0;
    unsigned long FactSamples = 0xFFFFFFFF;
    if (FactChunk != nullptr && FactChunk->Header.cb >= 4)
        FactSamples = FactChunk->Value;
    unsigned long TrimSamples = 0xFFFFFFFF;
    if (TrimChunk != nullptr && TrimChunk->Header.cb == 4)
        TrimSamples = TrimChunk->Value;
    const unsigned char* Samples = reinterpret_cast<const unsigned char*>(DataChunk + 1);
    if (Tag != WAVE_FORMAT_PCM)
        return WavLibAcmDecode(Format, Samples, DataChunk->cb, TrimSamples, FactSamples, Sink);
    unsigned short Fmt8[4];
    Fmt8[0] = Format->nChannels;
    Fmt8[1] = static_cast<unsigned short>(Format->wBitsPerSample >> 3);
    Fmt8[2] = static_cast<unsigned short>(Format->nSamplesPerSec);
    Fmt8[3] = static_cast<unsigned short>(Fmt8[1] * Fmt8[0]);
    return Sink->Consume(Fmt8, Samples, DataChunk->cb);
}
