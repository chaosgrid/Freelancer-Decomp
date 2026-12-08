// The streaming sound component: plays music and voice-over from WAV and MP3 files through ACM
// decoding into a DirectSound buffer that a worker thread keeps filled.
//
// CSoundStreamer implements IStreamer2: the factory, the inner unknown, device start-up and the
// worker thread that pumps the streams; each stream is a StreamingSound (StreamingSound.cpp). If
// no DirectSound object is passed to InitializeDevice the streamer creates its own. The classes
// are in SoundStreamerInternal.h, the ABI in src/include/SoundStreamer/SoundStreamer.h.
//
// Retail: SoundStreamer.dll, Src\SoundStreamer\SoundStreamer.cpp.

#include "SoundStreamerInternal.h"
#include "ReadFile/ReadFile.h"

#include <cstring>
#include <mmsystem.h>
#include <new>
#include <stddef.h>

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "dsound.lib")
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "msacm32.lib")

// Helpers local to this file.
namespace
{
    CSoundStreamer* g_Streamer = nullptr;
    HACMDRIVERID g_FraunhoferDriverID = nullptr;

    // FDUMP sites of the streamer object (06ef2e00 / 06ef3060) report SoundStreamer.cpp.
    void FdumpStreamer(unsigned int flags, int line, const char* message)
    {
        FdumpAt((int)flags, g_StreamerSource, line, message);
    }

    // Retail formats the file and line into the message and then FDUMPs with them again.
    void FdumpDsound(int line, HRESULT hr)
    {
        char inner[0x2000];
        FdumpStreamer(FDUMP_ERROR, line,
                      FormatFdumpText(inner, "%s(%d) : DSound error #%08X", g_StreamerSource,
                                            line, (unsigned int)hr));
    }

    static const char g_FraunhoferName[] = "Fraunhofer IIS MPEG Layer-3 Codec (advanced)";

    // FUN_06ef3fb0 (callback LAB_06ef3f10). Unlike WavLib's, it refuses a search that found
    // nothing and records the driver id.
    HACMDRIVER OpenFraunhoferDriver()
    {
        AcmDriverSearch search;
        search.LongName = g_FraunhoferName;
        search.DriverID = nullptr;
        if (acmDriverEnum(AcmDriverSearchCallback, reinterpret_cast<DWORD_PTR>(&search), 0) != 0)
            return nullptr;
        if (search.DriverID == nullptr)
            return nullptr;
        HACMDRIVER driver = nullptr;
        if (acmDriverOpen(&driver, search.DriverID, 0) != 0)
            return nullptr;
        g_FraunhoferDriverID = search.DriverID;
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

    // Inline in CreateStream. DACOM_Acquire() unchecked; CreateInstance writes straight into the
    // caller's out slot.
    Genresult CreateFileSystem(const char* path, IDAComponent** out)
    {
        FileSystemDesc desc;
        desc.Init(path, "FileSystem");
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
} // namespace

// The handle of the Fraunhofer MP3 codec that InitializeDevice opens (FUN_06ef3fb0); the streams
// open their ACM conversions on it.
HACMDRIVER g_FraunhoferDriver = nullptr;

// FDUMP is DACOM's statically initialised handler (DefaultFdump); retail calls through the import
// with no null test. Reports the StreamingSound source (g_RetailSource).
void Fdump(unsigned int flags, int line, const char* message)
{
    FdumpAt((int)flags, g_RetailSource, line, message);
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

CSoundStreamerFactory::CSoundStreamerFactory() : CDacomComponentFactory(g_ComponentName) {}

Genresult DACOM_API CSoundStreamerFactory::CreateInstance(Aggdesc* desc, void** instance)
{
    // LAB_06ef3bf0. No null checks on Desc, its name or Instance.
    *instance = nullptr;
    AggregatedComponentDesc* streamDesc = static_cast<AggregatedComponentDesc*>(desc);
    if (streamDesc->Size != AGG_DESC_SIZE || strcmp(streamDesc->InterfaceName, Name) != 0)
        return GR_INTERFACE_UNSUPPORTED;

    CSoundStreamer* object = new (std::nothrow) CSoundStreamer();
    if (object == nullptr)
        return GR_OUT_OF_MEMORY;

    object->BindOuter(streamDesc);
    // FUN_06ef2d80: a second streamer is refused with -1.
    if (g_Streamer != nullptr)
    {
        if (streamDesc->InnerOut != nullptr)
            *streamDesc->InnerOut = nullptr;
        delete object;
        return GR_GENERIC;
    }
    g_Streamer = object;
    object->Initialize();
    *instance = static_cast<IStreamer2*>(object);
    return GR_OK;
}

CSoundStreamer::CSoundStreamer()
    : m_DirectSound(nullptr), m_Window(nullptr), m_Extra(0), m_Gain(1.0f), m_CoInitialized(0),
      m_ActiveCookie(0), m_ActiveBegin(nullptr), m_ActiveEnd(nullptr), m_ActiveCap(nullptr), m_PendingCookie(0),
      m_PendingBegin(nullptr), m_PendingEnd(nullptr), m_PendingCap(nullptr), Reserved58(0), Reserved5C(0),
      m_WorkerThread(nullptr), m_ThreadFlags(0), m_WakeEvent(nullptr), m_Controlling(nullptr)
{
    InitializeCriticalSection(&m_Lock);
    m_WakeEvent = CreateEventA(nullptr, FALSE, FALSE, nullptr);
    m_Inner.SetSelf(this);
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

void CSoundStreamer::BindOuter(AggregatedComponentDesc* desc)
{
    // Inline in LAB_06ef3bf0; innerOut is written unchecked when there is an outer.
    m_Inner.Init(this);
    if (desc->Outer != nullptr)
    {
        m_Controlling = desc->Outer;
        *desc->InnerOut = &m_Inner;
    }
    else
    {
        m_Controlling = &m_Inner;
    }
}

// LAB_06ef3e10 / 3e20 / 3e30: forward to the controlling unknown at retail +0x6C. No null check.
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
    if (desc == nullptr || desc->Size != sizeof(StreamerInitDesc))
    {
        FdumpStreamer(FDUMP_ERROR, 0x1A5, "SoundStreamer - Invalid parameters."); // 06efe254
        return 0;
    }

    m_Window = desc->Window;
    m_Extra = desc->Extra;

    if (desc->DirectSound != nullptr)
    {
        m_DirectSound = desc->DirectSound;
        m_DirectSound->AddRef();
    }
    else if (!OpenOwnDirectSound())
        return 0;

    m_Gain = desc->Gain;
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
        // The handle is closed but m_WorkerThread keeps the stale value.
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

void CSoundStreamer::MovePendingActive()
{
    // FUN_06ef3790: no null-handle checks. A moving entry is erased in place and appended to the
    // other vector (FUN_06ef3960).
    EnterCriticalSection(&m_Lock);
    StreamingSound** scan = m_ActiveBegin;
    while (scan != m_ActiveEnd)
    {
        StreamingSound* stream = *scan;
        if (stream->GetState() == STREAM_PRIMING || stream->GetState() == STREAM_PLAYING || stream->GetState() == STREAM_DRAINING)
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
        if (stream->GetState() != STREAM_PRIMING && stream->GetState() != STREAM_PLAYING && stream->GetState() != STREAM_DRAINING)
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
                if (stream->GetState() != STREAM_PLAYING && stream->GetState() != STREAM_PRIMING)
                    continue;
                const unsigned long buffered = stream->GetBufferedBytes();
                // A zero rate gives inf/NaN, which fails both '<' tests below, as in retail.
                const float rate = (float)(unsigned long long)stream->GetBytesPerSec();
                const double seconds =
                    (double)(unsigned long long)buffered / (double)rate;
                if (seconds < (double)threshold)
                {
                    unsigned long want = 0;
                    const unsigned long block = stream->GetPcmBlock();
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
                const unsigned long block = emptiest->GetPcmBlock();
                if (block != 0)
                {
                    // 4.0f is DAT_06efc170; the rate is multiplied as a signed int.
                    const double raw = (double)(int)count * 4.0 *
                                       (double)0.04f *
                                       (double)(int)emptiest->GetBytesPerSec();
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
    stream->SetLoop((unsigned char)((flags >> 1) & 1));
    if (!stream->LoadWav(m_DirectSound, m_Gain))
    {
        char readMsg[0x2000];
        FdumpStreamer(FDUMP_ERROR, 0x254,
                      FormatFdumpText(readMsg, "StreamingSound: Error reading WAV file  '%s'\n",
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
        return STREAM_STATUS_INVALID;
    switch (stream->GetState() - 1)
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
