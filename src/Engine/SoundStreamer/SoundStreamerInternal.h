// Declarations private to SoundStreamer.dll: the streaming sound handle, the streamer object and
// its factory, stream states and the DirectSound identifiers it uses.
//
// The ABI that other modules see is src/include/SoundStreamer/SoundStreamer.h; the implementation is in
// SoundStreamer.cpp and StreamingSound.cpp.
//
// Retail: SoundStreamer.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "DACOM/DacomComponentFactory.h"
#include "SoundStreamer/SoundStreamer.h"
#include "SoundManager/AcmMp3Driver.h"
#include "SDK/DSound8.h"
#include <mmreg.h>
#include <msacm.h>
#include <aviriff.h>
#include <stddef.h>

static const unsigned long AGG_DESC_SIZE = 0x14;
static const unsigned long REGISTER_PRIORITY = 0x40000000;

static const char g_ComponentName[] = "SoundStreamer";

// __FILE__ of the StreamingSound handle code.
static const char g_SourcePath[] =
    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\SoundStreamer\\NewStream.cpp";
// __FILE__ of the streamer object code (device start-up, CreateStream).
static const char g_StreamerSource[] =
    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\SoundStreamer\\SoundStreamer.cpp";

static const GUID CLSID_DIRECT_SOUND = {
    0x47D4D946, 0x62E8, 0x11CF, {0x93, 0xBC, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00}};
static const GUID IID_DIRECT_SOUND_RETAIL = {
    0x279AFA83, 0x4981, 0x11CE, {0xA5, 0x21, 0x00, 0x20, 0xAF, 0x0B, 0xE5, 0x60}};

// Defined in SoundStreamer.cpp, used by both files.
extern HACMDRIVER g_FraunhoferDriver;
void Fdump(unsigned int flags, int line, const char* message);

class CSoundStreamer;

class CStreamerInner final : public IDAComponent
{
public:
    CStreamerInner();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    void SetSelf(CSoundStreamer* value) { m_Self = value; }
    void Init(CSoundStreamer* self)
    {
        m_RefCount = 1;
        m_Self = self;
    }

private:
    unsigned long m_RefCount;
    CSoundStreamer* m_Self;
};

// QueryInterface, AddRef and Release are CDacomComponentFactory's.
class CSoundStreamerFactory final : public CDacomComponentFactory
{
public:
    CSoundStreamerFactory();

    Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override;
};

// StreamingSound::State.
enum StreamState
{
    STREAM_IDLE = 0,     // no buffer yet / failed to start / closed
    STREAM_READY = 1,    // buffer created (LoadWav), not started
    STREAM_PRIMING = 2,  // play requested: pre-filling until the threshold is buffered
    STREAM_PLAYING = 3,  // DirectSound buffer playing
    STREAM_UNUSED5 = 5,  // never set; QueryStatus maps it to STREAM_STATUS_UNUSED3
    STREAM_DRAINING = 6, // decoder exhausted: playing out the silence-padded tail
    STREAM_UNUSED7 = 7,  // never set; QueryStatus maps it to STREAM_STATUS_PLAYING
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

// The heap handle of one stream that IStreamer2 hands out: file, ACM decoder and DirectSound
// buffer.
struct StreamingSound
{
    unsigned long GetState() const { return m_State; }
    void SetLoop(unsigned char value) { m_Loop = value; }
    unsigned short GetPcmBlock() const { return m_PcmBlock; }
    unsigned long GetBytesPerSec() const { return m_BytesPerSec; }

private:
    struct LayoutCheck;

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
    ACMSTREAMHEADER m_AcmHeader;       // +0x2C size 0x54, up to +0x80
    unsigned long m_State;             // +0x80
    unsigned char m_BufferReady;      // +0x84
    unsigned char m_Loop;             // +0x85
    unsigned char m_WantPlay;         // +0x86
    unsigned char m_OwnedMap;         // +0x87 the original's owned-map flag; here the file system's view is used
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
    unsigned long m_SilenceBytes;      // +0xFC silence still to write (SilenceLocked)
    void* m_LockPtr1;                  // +0x100
    unsigned long m_LockBytes1;        // +0x104
    void* m_LockPtr2;                  // +0x108
    unsigned long m_LockBytes2;        // +0x10C

public:
    // Defined in StreamingSound.cpp.
    void Construct(const char* name, IDAComponent* fs);          // The constructor body
    bool LoadWav(IDirectSound* directSound, float gain);
    bool OpenAcmStream();
    void ReleaseResources(); // the destructor body with the member destructors
    void Stop();
    void Start();
    void SetVolume(long value);
    void SetPan(long value);
    long QueryBufferVolume();
    long QueryBufferPan();
    unsigned char* PeekMapped(unsigned long offset, unsigned long size);
    unsigned char MapFileView();
    unsigned long GetPlayCursor();
    unsigned long GetBufferedBytes();
    unsigned long ComputeLockFree(unsigned long* lock1, unsigned long* lock2);
    unsigned char LockBufferRegion(unsigned long want);
    unsigned long TrimEncoderDelay(unsigned char* dest, unsigned long count);
    unsigned long UnlockAdvance(unsigned long used1, unsigned long used2);
    void PrepareAcmSource(unsigned long want);
    unsigned char AcmConvertBlock(void* dest, unsigned long destBytes);
    void ReopenAcmStream();
    void SilenceLocked();
    void AdvanceSourceOrDrain(unsigned long used);
    unsigned long FillPcmLocked(unsigned long want);
    void FillAcmBlock(unsigned long want);
    void Fill(unsigned long want);
    void PrefillAndPlay();
    unsigned char Pump();
    // Helpers of the members named.
    unsigned long PcmFrameBytes();          // used by TrimEncoderDelay and AcmConvertBlock
    unsigned char DecodeHeapExhausted();    // used by AdvanceSourceOrDrain and Pump
    void OpenNestedWavFile();               // used by LoadWav
    unsigned long CopyHeapIntoLocks(unsigned long lock1, unsigned long lock2); // twice in FillAcmBlock
};

// The streamer: IStreamer2 and the aggregate facet; owns the worker thread and the active and
// pending stream lists.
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

    void BindOuter(AggregatedComponentDesc* desc);
    void ShutdownDevice();
    unsigned long PumpStreams();
    void MovePendingActive();
    bool OpenOwnDirectSound();

private:
    IDirectSound* m_DirectSound;
    HWND m_Window;
    unsigned long m_Extra;
    // The original has a dword here that Initialize zeroes; nothing reads it.
    float m_Gain;
    unsigned char m_CoInitialized;
    CRITICAL_SECTION m_Lock;
    unsigned long m_ActiveCookie;   // vector allocator slot
    StreamingSound** m_ActiveBegin;
    StreamingSound** m_ActiveEnd;
    StreamingSound** m_ActiveCap;
    unsigned long m_PendingCookie;
    StreamingSound** m_PendingBegin;
    StreamingSound** m_PendingEnd;
    StreamingSound** m_PendingCap;
    unsigned long Reserved58;
    unsigned long Reserved5C;
    HANDLE m_WorkerThread;
    unsigned long m_ThreadFlags;    // StreamerThreadFlag bits
    HANDLE m_WakeEvent;
    IDAComponent* m_Controlling;
    CStreamerInner m_Inner;
};

static_assert(sizeof(ACMSTREAMHEADER) == 0x54, "ACMSTREAMHEADER is 0x54");
static_assert(sizeof(StreamingSound) == 0x110, "StreamingSound is 0x110");
struct StreamingSound::LayoutCheck
{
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
};
