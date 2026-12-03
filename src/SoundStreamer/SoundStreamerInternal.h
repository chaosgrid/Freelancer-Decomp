// Declarations private to SoundStreamer.dll: the streaming sound handle, the streamer object and
// its factory, stream states and the DirectSound identifiers it uses.
//
// The ABI that other modules see is src/include/SoundStreamer/SoundStreamer.h; the implementation is in
// SoundStreamer.cpp.
//
// Retail: SoundStreamer.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "SoundStreamer/SoundStreamer.h"
#include "SDK/DSound8.h"
#include <mmreg.h>
#include <msacm.h>
#include <aviriff.h>
#include <stddef.h>

static const unsigned long AGG_DESC_SIZE = 0x14;
static const unsigned long REGISTER_PRIORITY = 0x40000000;

static const char g_ComponentName[] = "SoundStreamer";

// .data:06efe070: __FILE__ of the StreamingSound handle code.
static const char g_RetailSource[] =
    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\SoundStreamer\\NewStream.cpp";
// .data:06efe320: __FILE__ of the streamer object code (device init 06ef2e00, CreateStream
// 06ef3060).
static const char g_StreamerSource[] =
    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\SoundStreamer\\SoundStreamer.cpp";
static const char g_FdumpErrorFmt[] = "%s(%d) : ERROR:General:%s";
static const char g_FdumpWarningFmt[] = "%s(%d) : WARNING:General:%s";
static const char g_FdumpNoticeFmt[] = "%s(%d) : NOTICE:General:%s";

static const GUID CLSID_DIRECT_SOUND = {
    0x47D4D946, 0x62E8, 0x11CF, {0x93, 0xBC, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00}};
static const GUID IID_DIRECT_SOUND_RETAIL = {
    0x279AFA83, 0x4981, 0x11CE, {0xA5, 0x21, 0x00, 0x20, 0xAF, 0x0B, 0xE5, 0x60}};

struct StreamerAggDesc
{
    unsigned long size;
    const char* name;
    IDAComponent* outer;
    IDAComponent** innerOut;
    const char* extra;
};

class CSoundStreamer;

class CStreamerInner final : public IDAComponent
{
public:
    CStreamerInner();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    unsigned long m_RefCount;
    CSoundStreamer* m_Self;
};

class CSoundStreamerFactory final : public IComponentFactory
{
public:
    CSoundStreamerFactory();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    Genresult DACOM_API CreateInstance(Aggdesc* desc, void** instance) override;

    unsigned long m_RefCount;
    const char* m_Name;
};

// StreamingSound::State.
enum StreamState
{
    STREAM_IDLE = 0,     // no buffer yet / failed to start / closed
    STREAM_READY = 1,    // buffer created (LoadWav), not started
    STREAM_PRIMING = 2,  // play requested: pre-filling until the threshold is buffered
    STREAM_PLAYING = 3,  // DirectSound buffer playing
    STREAM_DRAINING = 6, // decoder exhausted: playing out the silence-padded tail
    STREAM_ENDED = 8,    // drained, or the buffer went missing
    STREAM_STOPPED = 9,  // StreamingSound::Stop
};

// CSoundStreamer::m_ThreadFlags.
enum StreamerThreadFlag
{
    STREAMER_THREAD_STARTED = 0x01, // PumpStreams entered
    STREAMER_THREAD_EXITED = 0x02,  // PumpStreams returned
    STREAMER_THREAD_STOP = 0x80,    // stop request from the destructor
};

// A WAVE chunk whose payload is one dword, as LoadWav (FUN_06ef1560) reads it: 'fact' (the
// sample count, taken when cb >= 4) and 'trim' (m_TrimSamples, taken when cb == 4).
struct RiffDwordChunk
{
    RIFFCHUNK header;   // +0x00
    DWORD value;        // +0x08
};
static_assert(offsetof(RiffDwordChunk, value) == 8, "dword chunk Value");
static_assert(sizeof(RiffDwordChunk) == 0xC, "dword chunk 0xC");

// Heap handle — retail StreamingSound 0x110 (FUN_06ef1200 / FUN_06ef13d0).
struct StreamingSound
{
    char* m_Path;                      // +0x00
    unsigned long m_PathLen;           // +0x04
    unsigned long m_PathCap;           // +0x08
    unsigned long m_PathPad;           // +0x0C
    IDAComponent* m_FileSystem;        // +0x10
    unsigned long m_FileHandle;        // +0x14
    unsigned long m_MapHandle;         // +0x18
    unsigned char* m_MappedView;       // +0x1C
    unsigned long m_MappedSize;        // +0x20
    unsigned long m_ReadCursor;        // +0x24
    HACMSTREAM m_AcmStream;            // +0x28
    ACMSTREAMHEADER m_AcmHeader;       // +0x2C size 0x54 → +0x80
    unsigned long m_State;             // +0x80
    unsigned char m_BufferReady;      // +0x84
    unsigned char m_Loop;             // +0x85
    unsigned char m_WantPlay;         // +0x86
    unsigned char m_OwnedMap;         // +0x87 retail owned-map flag; port uses FS view
    long m_Volume;                     // +0x88
    long m_Pan;                        // +0x8C
    unsigned long m_FactSamples;       // +0x90
    unsigned long m_DecodeOutSize;     // +0x94
    unsigned long m_SourceBlock;       // +0x98
    unsigned char* m_DataPtr;          // +0x9C
    unsigned long m_DataSize;          // +0xA0
    unsigned long m_DataCursor;        // +0xA4
    unsigned char* m_DecodeHeap;       // +0xA8
    unsigned long m_DecodeCap;         // +0xAC
    unsigned long m_DecodeRead;        // +0xB0
    unsigned long m_DecodeFilled;      // +0xB4
    IDirectSoundBuffer* m_Buffer;      // +0xB8
    unsigned long m_BufferBytes;       // +0xBC
    unsigned long m_WriteCursor;       // +0xC0
    float m_Threshold;                 // +0xC4
    unsigned long m_EmittedPcm;        // +0xC8
    unsigned long m_TrimSamples;       // +0xCC
    long m_EncoderDelayBytes;          // +0xD0
    WAVEFORMATEX* m_FmtBlob;           // +0xD4 the 'fmt ' chunk's payload in the mapped file
    unsigned short m_PcmTag;           // +0xD8
    unsigned short m_PcmChannels;      // +0xDA
    unsigned long m_PcmRate;           // +0xDC
    unsigned long m_PcmAvg;            // +0xE0
    unsigned short m_PcmBlock;         // +0xE4
    unsigned short m_PcmBits;          // +0xE6
    unsigned short m_PcmCbSize;        // +0xE8
    unsigned short m_FmtPad;           // +0xEA
    unsigned long m_AlignedSize;       // +0xEC
    unsigned long m_BytesPerSec;       // +0xF0
    unsigned long m_DrainStartCursor;  // +0xF4 play cursor at EOF
    unsigned long m_DrainEndCursor;    // +0xF8 write cursor at EOF; -1 = not armed
    unsigned long m_SilenceBytes;      // +0xFC FUN_06ef1ee0 remaining silence
    void* m_LockPtr1;                  // +0x100
    unsigned long m_LockBytes1;        // +0x104
    void* m_LockPtr2;                  // +0x108
    unsigned long m_LockBytes2;        // +0x10C

    // Retail StreamingSound members (thiscall, this = the stream). Defined in SoundStreamer.cpp.
    void Construct(const char* name, IDAComponent* fs);          // FUN_06ef1200, the constructor body
    bool LoadWav(IDirectSound* directSound, float gain);         // FUN_06ef1560
    bool OpenAcmStream();                                         // FUN_06ef13d0
    void ReleaseResources(); // FUN_06ef1120 and the member destructors 06ef3910 / 3ea0 / 3ec0
    void Stop();                                                  // FUN_06ef1990
    void Start();                                                 // FUN_06ef1d10
    void SetVolume(long value);                                   // FUN_06ef1d50
    void SetPan(long value);                                      // FUN_06ef1da0
    long QueryBufferVolume();                                     // FUN_06ef1d70
    long QueryBufferPan();                                        // FUN_06ef1dc0
    unsigned char* PeekMapped(unsigned long offset, unsigned long size); // FUN_06ef28c0
    unsigned char MapFileView();                                  // FUN_06ef2850
    unsigned long GetPlayCursor();                                // FUN_06ef1040
    unsigned long GetBufferedBytes();                             // FUN_06ef1080
    unsigned long ComputeLockFree(unsigned long* lock1, unsigned long* lock2); // FUN_06ef10b0
    unsigned char LockBufferRegion(unsigned long want);           // FUN_06ef23c0
    unsigned long TrimEncoderDelay(unsigned char* dest, unsigned long count); // FUN_06ef22d0
    unsigned long UnlockAdvance(unsigned long used1, unsigned long used2); // FUN_06ef2440
    void PrepareAcmSource(unsigned long want);                    // FUN_06ef1fb0
    unsigned char AcmConvertBlock(void* dest, unsigned long destBytes); // FUN_06ef2190
    void ReopenAcmStream();                                       // FUN_06ef2020
    void SilenceLocked();                                         // FUN_06ef1ee0
    void AdvanceSourceOrDrain(unsigned long used);                // FUN_06ef2090
    unsigned long FillPcmLocked(unsigned long want);              // FUN_06ef1df0
    void FillAcmBlock(unsigned long want);                        // FUN_06ef24f0
    void Fill(unsigned long want);                                // FUN_06ef27a0
    void PrefillAndPlay();                                        // FUN_06ef19d0
    unsigned char Pump();                                         // FUN_06ef1b70
    // Pieces retail inlines into the members named.
    unsigned long PcmFrameBytes();          // in FUN_06ef22d0 and FUN_06ef2190
    unsigned char DecodeHeapExhausted();    // in FUN_06ef2090 and FUN_06ef1b70
    void OpenNestedWavFile();               // in FUN_06ef1560
    unsigned long CopyHeapIntoLocks(unsigned long lock1, unsigned long lock2); // twice in FUN_06ef24f0
};

class CSoundStreamer final : public IStreamer2, public IAggregateComponent
{
public:
    CSoundStreamer();
    ~CSoundStreamer();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    int DACOM_API InitializeDevice(StreamerInitDesc* desc) override;
    void* DACOM_API CreateStream(const char* path, IDAComponent* fileSystem,
                                 unsigned long flags) override;
    Genresult DACOM_API DestroyStream(void* handle) override;
    Genresult DACOM_API StopStream(void* handle) override;
    Genresult DACOM_API StartStream(void* handle) override;
    Genresult DACOM_API SetVolume(void* handle, long volume) override;
    Genresult DACOM_API GetVolume(void* handle, long* out) override;
    unsigned long DACOM_API QueryStatus(void* handle) override;
    unsigned long DACOM_API GetReserved58() override;
    unsigned long DACOM_API GetReserved5C() override;
    Genresult DACOM_API SetPan(void* handle, long pan) override;
    Genresult DACOM_API GetPan(void* handle, long* out) override;

    Genresult DACOM_API Initialize() override;

    void BindOuter(StreamerAggDesc* desc);
    void ShutdownDevice();
    unsigned long PumpStreams();
    void MovePendingActive();
    bool OpenOwnDirectSound();

    IDirectSound* m_DirectSound;    // +0x08
    HWND m_Window;                  // +0x0C
    unsigned long m_Extra;          // +0x10
    // Retail has a dword at +0x14 that Initialize zeroes and nothing reads; the port leaves it
    // out, so the members below sit 4 lower than in retail.
    float m_Gain;                   // +0x14 (retail +0x18)
    unsigned char m_CoInitialized; // +0x18 (retail +0x1C)
    CRITICAL_SECTION m_Lock;        // +0x1C (retail +0x20)
    unsigned long m_ActiveCookie;   // +0x34 (retail +0x38) VC6 vector cookie
    StreamingSound** m_ActiveBegin;// +0x38 (retail +0x3C)
    StreamingSound** m_ActiveEnd;  // +0x3C (retail +0x40)
    StreamingSound** m_ActiveCap;  // +0x40 (retail +0x44)
    unsigned long m_PendingCookie;  // +0x44 (retail +0x48)
    StreamingSound** m_PendingBegin;
    StreamingSound** m_PendingEnd;
    StreamingSound** m_PendingCap;
    unsigned long Reserved58;     // +0x54 (retail +0x58)
    unsigned long Reserved5C;     // +0x58 (retail +0x5C)
    HANDLE m_WorkerThread;          // +0x5C (retail +0x60)
    unsigned long m_ThreadFlags;    // +0x60 (retail +0x64) bit0 started, bit1 exited, bit7 stop
    HANDLE m_WakeEvent;             // +0x64 (retail +0x68)
    IDAComponent* m_Controlling;    // +0x68 (retail +0x6C)
    CStreamerInner m_Inner;         // +0x6C (retail +0x70)
};

static_assert(sizeof(CSoundStreamerFactory) == 0x0C, "factory is 0xC");
static_assert(offsetof(CSoundStreamer, m_DirectSound) == 0x08, "DS +0x08");
static_assert(offsetof(CSoundStreamer, m_Window) == 0x0C, "HWND +0x0C");
static_assert(offsetof(CSoundStreamer, m_Gain) == 0x14, "Gain +0x14");
static_assert(offsetof(CSoundStreamer, m_CoInitialized) == 0x18, "CoInit +0x18");
static_assert(offsetof(CSoundStreamer, m_Lock) == 0x1C, "CS +0x1C");
static_assert(offsetof(CSoundStreamer, m_ActiveCookie) == 0x34, "active cookie +0x34");
static_assert(offsetof(CSoundStreamer, Reserved58) == 0x54, "reserved +0x54");
static_assert(offsetof(CSoundStreamer, m_WorkerThread) == 0x5C, "thread +0x5C");
static_assert(offsetof(CSoundStreamer, m_ThreadFlags) == 0x60, "flags +0x60");
static_assert(offsetof(CSoundStreamer, m_Controlling) == 0x68, "controlling +0x68");
static_assert(offsetof(CSoundStreamer, m_Inner) == 0x6C, "inner +0x6C");
static_assert(sizeof(CStreamerInner) == 0x0C, "inner is 0x0C");
static_assert(sizeof(CSoundStreamer) == 0x78, "object is 0x78 (retail 0x7C)");
static_assert(sizeof(ACMSTREAMHEADER) == 0x54, "ACMSTREAMHEADER is 0x54");
static_assert(sizeof(StreamingSound) == 0x110, "StreamingSound is 0x110");
static_assert(offsetof(StreamingSound, m_FileSystem) == 0x10, "FS +0x10");
static_assert(offsetof(StreamingSound, m_AcmStream) == 0x28, "HACMSTREAM +0x28");
static_assert(offsetof(StreamingSound, m_AcmHeader) == 0x2C, "ACM header +0x2C");
static_assert(offsetof(StreamingSound, m_State) == 0x80, "state +0x80");
static_assert(offsetof(StreamingSound, m_DataPtr) == 0x9C, "data +0x9C");
static_assert(offsetof(StreamingSound, m_DecodeHeap) == 0xA8, "decode heap +0xA8");
static_assert(offsetof(StreamingSound, m_Buffer) == 0xB8, "DS buffer +0xB8");
static_assert(offsetof(StreamingSound, m_TrimSamples) == 0xCC, "trim +0xCC");
static_assert(offsetof(StreamingSound, m_EncoderDelayBytes) == 0xD0, "delay +0xD0");
static_assert(offsetof(StreamingSound, m_FmtBlob) == 0xD4, "fmt +0xD4");
static_assert(offsetof(StreamingSound, m_PcmTag) == 0xD8, "pcm tag +0xD8");
static_assert(offsetof(StreamingSound, m_AlignedSize) == 0xEC, "aligned +0xEC");
static_assert(offsetof(StreamingSound, m_BytesPerSec) == 0xF0, "bytes/sec +0xF0");
static_assert(offsetof(StreamingSound, m_DrainStartCursor) == 0xF4, "drain start +0xF4");
static_assert(offsetof(StreamingSound, m_DrainEndCursor) == 0xF8, "drain end +0xF8");
static_assert(offsetof(StreamingSound, m_SilenceBytes) == 0xFC, "silence +0xFC");
