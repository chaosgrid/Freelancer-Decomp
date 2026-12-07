// The public ABI of soundstreamer.dll: the streaming sound interface and its initialization
// descriptor.
//
// DALib holds the live streamer and drives the device through it; what is private to the port
// stays in src/Engine/SoundStreamer/SoundStreamerInternal.h. See docs/re/audio.md.
//
// Retail: soundstreamer.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "SDK/DSound8.h"

// soundstreamer.dll public ABI. Source: EXE/Disasm/soundstreamer.dll,
// docs/re/audio.md. DALib holds the live streamer and drives the device through it;
// everything private to the port stays in src/Engine/SoundStreamer/SoundStreamerInternal.h.

struct StreamerInitDesc
{
    unsigned long Size;        // +0x00 must be 0x18
    IDirectSound* DirectSound; // +0x04
    HWND Window;               // +0x08
    unsigned long Extra;       // +0x0C never read after store
    unsigned long Unused10;    // +0x10
    float Gain;                // +0x14; 0 → 1.0f
};

// IStreamer2::QueryStatus results: FSoundStreamer::QueryStatus maps the handle's state onto them.
enum StreamStatus
{
    STREAM_STATUS_INVALID = 0,    // no handle or no worker thread
    STREAM_STATUS_PLAYING = 1,    // playing, or draining its tail
    STREAM_STATUS_NOT_PLAYING = 2, // ready, waiting to start, or stopped
    STREAM_STATUS_FINISHED = 4,   // ran to the end; the client's IsFinished treats it like 0
};

struct IStreamer2 : IDAComponent
{
    virtual int DACOM_API InitializeDevice(StreamerInitDesc* desc) = 0; // +0x0C BOOL
    virtual void* DACOM_API CreateStream(const char* path, IDAComponent* fileSystem,
                                         unsigned long flags) = 0; // +0x10
    virtual Genresult DACOM_API DestroyStream(void* handle) = 0;   // +0x14
    virtual Genresult DACOM_API StopStream(void* handle) = 0;      // +0x18
    virtual Genresult DACOM_API StartStream(void* handle) = 0;     // +0x1C
    virtual Genresult DACOM_API SetVolume(void* handle, long volume) = 0; // +0x20
    virtual Genresult DACOM_API GetVolume(void* handle, long* out) = 0;   // +0x24
    virtual unsigned long DACOM_API QueryStatus(void* handle) = 0;        // +0x28
    virtual unsigned long DACOM_API GetReserved58() = 0;                  // +0x2C
    virtual unsigned long DACOM_API GetReserved5C() = 0;                  // +0x30
    virtual Genresult DACOM_API SetPan(void* handle, long pan) = 0;       // +0x34
    virtual Genresult DACOM_API GetPan(void* handle, long* out) = 0;      // +0x38
};
