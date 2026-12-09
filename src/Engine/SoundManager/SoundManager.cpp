// The sound-effects component: DirectSound mixing of short sounds, the 3D listener, spatial
// sources, EAX reverb and the sound archetypes (decoded sample data shared by playing sources).
//
// CSoundManager implements ISoundManager and its status and parser-bind facets; the instance
// list holds the playing sources, and a DirectSound notification thread wraps looping buffers
// and retires finished one-shots. The WavLib WAV reader (WavLib.cpp) is linked in. The
// classes are declared in SoundManagerInternal.h, the ABI in src/include/SoundManager/SoundManager.h.
//
// Retail: SoundManager.dll, Src\SoundManager\SoundMan.cpp.

#include "SoundManagerInternal.h"
#include "Port/BitCast.h"
#include "Port/MsvcrtCompat.h" // MsvcrtAtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates
#include "ReadFile/ReadFile.h"

#include <cctype>
#include <cstring>
#include <math.h>
#include <mmreg.h>
#include <new>
#include <stdint.h>
#include <stdlib.h>

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "dsound.lib")
#pragma comment(lib, "winmm.lib")

// Types and helpers local to this file.
namespace
{
    // Initialised by every CSoundManager constructor, deleted by every destructor.
    CRITICAL_SECTION g_InstanceLock;
    // The global instance list. The original builds the head node in a static initializer at
    // DLL load and registers the list teardown through _onexit; InstanceListInit below does both.
    SoundInstanceNode g_InstanceSentinel;
    unsigned long g_InstanceCount = 0;
    struct InstanceListInit
    {
        InstanceListInit()
        {
            g_InstanceSentinel.Next = &g_InstanceSentinel;
            g_InstanceSentinel.Prev = &g_InstanceSentinel;
            g_InstanceCount = 0;
        }
        ~InstanceListInit(); // defined after ReleaseInstancePayload
    };
    InstanceListInit g_InstanceListInit;
    HANDLE g_MixerEvent = nullptr;   // created in the constructor, closed in the destructor
    HANDLE g_NotifyThread = nullptr;
    unsigned long g_MixerStopFlag = 0; // set by ShutdownDevice, read by NotifyThreadProc

    unsigned long g_AllowHwToSw = 0;
    unsigned long g_AllowSwToHw = 0;
    unsigned long g_ForceFreqToSw = 1;
    unsigned long g_NeverSetStartPos = 0;
    unsigned long g_DisplayExtraDebug = 0;
    unsigned long g_Ds3DCreateFlags = DSBCAPS_LOCDEFER | DSBCAPS_CTRLVOLUME | DSBCAPS_CTRL3D;

    const char g_DefaultDeviceID[] = "{00000000-0000-0000-0000-000000000000}";
    // 36 characters; the trailing "OX+-" lets "0X1F" reach the hex branch.
    const char g_IntCharset[] = "0123456789truefalsynoxTRUEFALSYNOX+-";
    const char g_FloatCharset[] = "0123456789eE.+-";

    // The original's values: the last four bytes differ from the DirectSound SDK's DS3DALG_* GUIDs.
    const GUID DS3D_ALG_HRTF_FULL = {
        0xC2413340, 0x1C1B, 0x11D2, {0x94, 0xF5, 0x00, 0xC0, 0x4F, 0xC2, 0x8A, 0xCA}};
    const GUID DS3D_ALG_HRTF_LIGHT = {
        0xC2413342, 0x1C1B, 0x11D2, {0x94, 0xF5, 0x00, 0xC0, 0x4F, 0xC2, 0x8A, 0xCA}};
    const GUID DS3D_ALG_NO_VIRTUAL = {
        0xC241333F, 0x1C1B, 0x11D2, {0x94, 0xF5, 0x00, 0xC0, 0x4F, 0xC2, 0x8A, 0xCA}};
    const GUID DS3D_ALG_GUID_NULL = {0, 0, 0, {0, 0, 0, 0, 0, 0, 0, 0}};

    const unsigned long g_SpeakerTable[] = {
        DSSPEAKER_MONO,                             // 0 rejected by SetSpeakerConfig
        DSSPEAKER_HEADPHONE,                        // 1
        DSSPEAKER_STEREO,                           // 2
        DSSPEAKER_COMBINED(DSSPEAKER_STEREO, 5),    // 3
        DSSPEAKER_COMBINED(DSSPEAKER_STEREO, 10),   // 4
        DSSPEAKER_COMBINED(DSSPEAKER_STEREO, 20),   // 5
        DSSPEAKER_COMBINED(DSSPEAKER_STEREO, 180),  // 6
        DSSPEAKER_QUAD,                             // 7
        DSSPEAKER_SURROUND,                         // 8
        DSSPEAKER_5POINT1,                          // 9
        7,                                          // 10 DSSPEAKER_7POINT1
    };

    // The original calls through the DACOM FDUMP hook unconditionally; DACOM sets it to its
    // default handler at load.
    void Fdump(unsigned int flags, int line, const char* message)
    {
        FdumpAt((int)flags, g_SourcePath, line, message);
    }

    void FdumpCouldntCreateArchetype(int line, int archID)
    {
        char buf[0x2000];
        Fdump(FDUMP_WARNING, line,
              FormatFdumpText(buf, "SoundMgr:Couldn't create archetype %d.\n", archID));
    }

    // Signed-char range tests.
    bool IsGUIDHexDigit(char c)
    {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
    }

    // The cursor steps one past the stop character (a NUL included).
    unsigned long ParseGUIDField(const char*& cursor)
    {
        const char* field = cursor;
        while (*cursor != '\0' && IsGUIDHexDigit(*cursor))
            ++cursor;
        ++cursor;
        return strtoul(field, nullptr, 16);
    }

    // Only StartupDevice calls it, with m_DeviceIDString and m_DeviceGUID. The default id zeroes
    // the GUID. Otherwise: skip to '{' and one past it (past the NUL when there is none);
    // strcpy the rest into a 200-byte buffer that is never read again; three hex-run fields
    // (Data1 dword, Data2/Data3 word); then Data4 as eight two-character strtoul pairs, the
    // cursor skipping one extra character after the second pair. No validation and no guards,
    // as in the original.
    // Retail: 0x06ee6fd0
    void ParseGUIDString(const char* text, GUID* out)
    {
        if (strcmp(text, g_DefaultDeviceID) == 0)
        {
            memset(out, 0, sizeof(GUID));
            return;
        }
        const char* cursor = text;
        while (*cursor != '\0' && *cursor != '{')
            ++cursor;
        ++cursor;
        char deadCopy[0xC8];
        strcpy(deadCopy, cursor);
        const unsigned long data1 = ParseGUIDField(cursor);
        const unsigned long data2 = ParseGUIDField(cursor);
        const unsigned long data3 = ParseGUIDField(cursor);
        unsigned char data4[8];
        char pair[3];
        pair[0] = cursor[0];
        pair[1] = cursor[1];
        pair[2] = '\0';
        cursor += 2;
        data4[0] = (unsigned char)strtoul(pair, nullptr, 16);
        pair[0] = cursor[0];
        pair[1] = cursor[1];
        pair[2] = '\0';
        cursor += 3;
        data4[1] = (unsigned char)strtoul(pair, nullptr, 16);
        for (int index = 2; index < 8; ++index)
        {
            pair[0] = cursor[0];
            pair[1] = cursor[1];
            pair[2] = '\0';
            cursor += 2;
            data4[index] = (unsigned char)strtoul(pair, nullptr, 16);
        }
        out->Data1 = data1;
        out->Data2 = (unsigned short)data2;
        out->Data3 = (unsigned short)data3;
        memcpy(out->Data4, data4, sizeof(data4));
    }

    // StartupDevice and ReadProfileInt read every INI value through IProfileParser::GetString
    // (section, key, buffer, 0x400) into one of four global scratch buffers, never cleared first:
    // integers (also ReadProfileInt), reverb floats, deviceID and 3D_SW_Algorithm, and the
    // speakerConfiguration presence probe.
    char g_INIIntBuffer[0x420];
    char g_INIFloatBuffer[0x420];
    char g_INIStringBuffer[0x420];
    char g_INISpeakerBuffer[0x404];

    // Applied after every integer GetString (StartupDevice and ReadProfileInt): strspn against the
    // 36-char set and cut there only when the span is non-zero; then "true"/"yes" -> 1 and
    // "false"/"no" -> 0 (stricmp, one call each), an 'x' or 'X' anywhere -> strtoul(.., 0, 16),
    // else atoi. The original also runs strspn(buf, "0123456789+-") just before atoi and discards
    // the result, so nothing is cut there.
    unsigned long ParseINIUnsigned(char* text)
    {
        const size_t span = strspn(text, g_IntCharset);
        if (span != 0)
            text[span] = '\0';
        if (_stricmp(text, "true") == 0)
            return 1;
        if (_stricmp(text, "yes") == 0)
            return 1;
        if (_stricmp(text, "false") == 0)
            return 0;
        if (_stricmp(text, "no") == 0)
            return 0;
        if (strchr(text, 'x') != nullptr || strchr(text, 'X') != nullptr)
            return strtoul(text, nullptr, 16);
        return (unsigned long)MsvcrtAtoi(text);
    }

    // Applied after every float GetString.
    float ParseINIFloat(char* text)
    {
        const size_t span = strspn(text, g_FloatCharset);
        if (span != 0)
            text[span] = '\0';
        return (float)atof(text);
    }

    // Smart-pointer assignment.
    // Retail: 0x06ee74d0
    IDAComponent* AssignComPtr(IDAComponent** dest, IDAComponent* src)
    {
        if (*dest == src)
            return *dest;

        if (*dest != nullptr)
        {
            (*dest)->Release();
            *dest = nullptr;
        }
        *dest = src;
        if (src != nullptr)
            src->AddRef();
        return *dest;
    }

    // Retail: 0x06ee7600
    void ReleaseComPtr(IDAComponent** ptr)
    {
        if (*ptr != nullptr)
        {
            (*ptr)->Release();
            *ptr = nullptr;
        }
    }

    // StartupDevice's per-key prologue: clear local, AssignComPtr(local, cached parser m_Parser)
    // and, when that leaves nothing, Dacom QueryInterface for "1.11_IProfileParser" into local.
    // True when a parser is held.
    bool AcquireParserLocal(ICOManager* dacom, IProfileParser* cached, IDAComponent** local)
    {
        *local = nullptr;
        if (AssignComPtr(local, cached) != nullptr)
            return true;
        return dacom->QueryInterface(Iids::g_ProfileParser, reinterpret_cast<void**>(local)) == GR_OK;
    }

    // out may be null (then a local holds the value). Parser acquisition as above; when no parser
    // is obtained *out is NOT written and its previous content is returned - StartupDevice passes
    // one stack variable to every call and reads it back, so a failed acquisition keeps the
    // previous key's value. Otherwise *out = default, OpenSection(section, 3) (0 -> skip),
    // GetString(key, g_INIIntBuffer, 0x400) (0 -> keep default), parse, CloseSection; release the
    // parser; return *out.
    // Retail: 0x06ee72f0
    unsigned long ReadProfileInt(ICOManager* dacom, IProfileParser* cached, const char* section,
                                 const char* key, unsigned long defaultValue, unsigned long* out)
    {
        unsigned long fallback = 0;
        if (out == nullptr)
            out = &fallback;
        IDAComponent* local = nullptr;
        if (cached != nullptr)
        {
            local = cached;
            cached->AddRef();
        }
        else if (dacom->QueryInterface(Iids::g_ProfileParser, reinterpret_cast<void**>(&local)) != GR_OK)
            return *out;
        IProfileParser* parser = static_cast<IProfileParser*>(local);
        *out = defaultValue;
        void* handle = parser->OpenSection(section, 3);
        if (handle != nullptr)
        {
            if (parser->GetString(handle, key, g_INIIntBuffer, 0x400) != 0)
                *out = ParseINIUnsigned(g_INIIntBuffer);
            parser->CloseSection(handle);
        }
        const unsigned long value = *out;
        local->Release();
        return value;
    }

    void CopyAlgGUID(unsigned long* dest, const GUID* src)
    {
        memcpy(dest, src, sizeof(GUID));
    }

    // Retail: 0x06ee54e0
    void StoreVec3(Vector* dest, float x, float y, float z)
    {
        *dest = {x, y, z};
    }

    // Each component is rounded to float; Z and Y are computed first.
    // Retail: 0x06ee5500
    void SubVec3(Vector* out, const Vector* a, const Vector* b)
    {
        const float z = (float)((double)a->z - (double)b->z);
        const float y = (float)((double)a->y - (double)b->y);
        const float x = (float)((double)a->x - (double)b->x);
        *out = {x, y, z};
    }

    void NoticeArch(int line, const char* fmt, ISoundSource* playKey)
    {
        if (g_DisplayExtraDebug == 0)
            return;
        // The MixerTick callers do not test the play key.
        char text[0x2000];
        Fdump(FDUMP_NOTICE, line, FormatFdumpText(text, fmt, playKey->GetArchID()));
    }

    // Factory Initialize hook, always 0.
    // Retail: 0x06ee56e0
    unsigned long SoundManagerFactoryInitialize(void* /*Unused*/)
    {
        return 0;
    }

    // Retail: 0x06ee7d80
    AttachedNode* MakeAttachedSentinel()
    {
        // The self-links are stored without a null test, as in the original.
        AttachedNode* node = static_cast<AttachedNode*>(calloc(1, sizeof(AttachedNode)));
        node->Next = node;
        node->Prev = node;
        return node;
    }

    // The WAV sink CSoundArchetype::FillFromWav keeps on the stack.
    class CArchetypeWavSink final : public CWavSink
    {
    public:
        void Init(CSoundArchetype* archetype, IDirectSound* directSound, unsigned long flags)
        {
            m_Archetype = archetype;
            m_DirectSound = directSound;
            m_Flags = flags;
        }

    private:
        CSoundArchetype* m_Archetype;
        IDirectSound* m_DirectSound;
        unsigned long m_Flags;

    public:
        // No zero test on the block size; loop end is the frame count.
        // Retail: 0x06ee12f0
        unsigned char Consume(const unsigned short* fmt8, const void* samples,
                              unsigned long byteCount) override
        {
            const unsigned long frames = byteCount / fmt8[3];
            const Genresult hr =
                m_Archetype->FillFromPcm(fmt8, byteCount, 0, frames, samples, m_DirectSound, m_Flags);
            return hr == GR_OK ? 1 : 0;
        }
    };

    // Used by MixerApplyInstance: the 0x5F3759DF inverse square root, times x. The products are
    // kept in double (x87, /arch:IA32) and rounded to float once at the end.
    float QuakeDistance(float distSq)
    {
        long bits = *reinterpret_cast<long*>(&distSq);
        bits = 0x5F3759DF - (bits >> 1);
        const float y = *reinterpret_cast<float*>(&bits);
        const double YD = y;
        const double XD = distSq;
        const double half = ((YD * YD) * XD) * (double)0.5f;
        return (float)((((double)1.5f - half) * YD) * XD);
    }

    // Used by MixerApplyInstance, only when DistSq > MinDistSq:
    // 10 * log10(minDistance / (minDistance + rolloffFactor * (dist * distanceFactor - minDistance)))
    // + clientAtten. Written as x87 code because FYL2X is not bit-identical to the CRT log10. No
    // guard on the log argument.
    float SoftwareAttenuation(float minDistance, float dist, float distanceFactor,
                              float rolloffFactor, float clientAtten)
    {
        static const double TEN = 10.0;
        float result;
        __asm
        {
            fld minDistance
            fld dist
            fmul distanceFactor
            fsub st(0), st(1)
            fmul rolloffFactor
            fadd st(0), st(1)
            fdivr st(0), st(1)
            fldlg2
            fxch st(1)
            fyl2x
            fmul TEN
            fstp st(1)
            fadd clientAtten
            fstp result
        }
        return result;
    }

    // Clamp to [-100, 100], then pow(2.0, pitch * 0.01f). NaN is clamped by neither test.
    // The product is not rounded to float and _CIpow leaves the result on the FPU stack, so
    // the multiplier is a double.
    // Retail: 0x06ee1670
    double PitchToMultiplier(float pitch)
    {
        if (pitch < -100.0f)
            pitch = -100.0f;
        else if (pitch > 100.0f)
            pitch = 100.0f;
        return pow(2.0, (double)pitch * (double)0.01f);
    }

    // MSVCRT ftol: truncate toward zero into a 64-bit integer; the callers keep the low 32 bits.
    unsigned long Ftol32(double value)
    {
        return (unsigned long)(long long)value;
    }

    // The duration, scaled by pitch when the archetype has SOUND_ARCH_FREQUENCY. A NaN
    // pitch is not "== 0" and goes on to the division. The duration is rounded to float first;
    // the division stays on the FPU. No play-key null check.
    // Retail: 0x06ee16c0
    unsigned long ScaledDurationMs(CSoundArchetype* archetype, ISoundSource* playKey)
    {
        if (archetype == nullptr)
            return 0;
        unsigned long duration = archetype->GetDurationMs();
        if ((archetype->GetFlags() & SOUND_ARCH_FREQUENCY) == 0)
            return duration;
        float pitch = 0.0f;
        if (playKey->GetPitch(&pitch) != 0)
            return duration;
        if (pitch == 0.0f)
            return duration;
        const float durationF = (float)(unsigned long long)duration;
        return Ftol32((double)durationF / PitchToMultiplier(pitch));
    }

    // CapsFlags, MinDistance and MinDistSq are left alone.
    // Retail: 0x06ee1040
    void InitInstancePayload(SoundInstanceNode* node)
    {
        node->PlayKey = nullptr;
        node->Buffer = nullptr;
        node->Buffer3d = nullptr;
        node->NotifyEvent = nullptr;
        node->LoopStartBytes = 0;
        node->LoopEndBytes = 0;
        node->StatusFlags = 0;
        node->DsCapsFlags = 0;
        node->DistSq = 0.0f;
        node->MaxDistance = 0.0f;
        node->MaxDistSq = 0.0f;
        node->Position = {};
        node->Direction = {};
        node->Is3DCache = 0;
        node->LastStartTick = 0;
    }

    // Retail: 0x06ee11a0
    void ReleaseInstancePayload(SoundInstanceNode* node)
    {
        if (node->Buffer3d != nullptr)
        {
            node->Buffer3d->Release();
            node->Buffer3d = nullptr;
        }
        if (node->Buffer != nullptr)
        {
            node->Buffer->Stop();
            node->Buffer->Release();
            node->Buffer = nullptr;
        }
        if (node->PlayKey != nullptr)
        {
            node->PlayKey->Release();
            node->PlayKey = nullptr;
        }
    }

    // Erases every node still on the list, then releases the head; the original runs this
    // through _onexit behind a once-guard. Here the head is the embedded sentinel.
    // Retail: 0x06ee17f0
    InstanceListInit::~InstanceListInit()
    {
        SoundInstanceNode* node = g_InstanceSentinel.Next;
        while (node != &g_InstanceSentinel)
        {
            SoundInstanceNode* next = node->Next;
            node->Prev->Next = node->Next;
            node->Next->Prev = node->Prev;
            ReleaseInstancePayload(node);
            free(node);
            --g_InstanceCount;
            node = next;
        }
        g_InstanceCount = 0;
    }

    // Retail: 0x06ee10a0
    void AssignInstancePayload(SoundInstanceNode* dest, const SoundInstanceNode* src)
    {
        ReleaseInstancePayload(dest);
        dest->PlayKey = src->PlayKey;
        if (dest->PlayKey != nullptr)
            dest->PlayKey->AddRef();
        dest->Buffer = src->Buffer;
        if (dest->Buffer != nullptr)
            dest->Buffer->AddRef();
        dest->Buffer3d = src->Buffer3d;
        if (dest->Buffer3d != nullptr)
            dest->Buffer3d->AddRef();
        dest->NotifyEvent = src->NotifyEvent;
        dest->LoopStartBytes = src->LoopStartBytes;
        dest->LoopEndBytes = src->LoopEndBytes;
        dest->CapsFlags = src->CapsFlags;
        dest->StatusFlags = src->StatusFlags;
        dest->DsCapsFlags = src->DsCapsFlags;
        dest->DistSq = src->DistSq;
        dest->MaxDistance = src->MaxDistance;
        dest->MaxDistSq = src->MaxDistSq;
        dest->MinDistance = src->MinDistance;
        dest->MinDistSq = src->MinDistSq;
        dest->Position = src->Position;
        dest->Direction = src->Direction;
        dest->Is3DCache = src->Is3DCache;
        dest->LastStartTick = src->LastStartTick;
    }

    // Retail: 0x06ee1080
    void CopyConstructInstancePayload(SoundInstanceNode* dest, const SoundInstanceNode* src)
    {
        dest->PlayKey = nullptr;
        dest->Buffer = nullptr;
        dest->Buffer3d = nullptr;
        AssignInstancePayload(dest, src);
    }

    // No null test on the locked pointer; the Unlock result is ignored.
    // Retail: 0x06ee6410
    int UploadSoundBuffer(IDirectSoundBuffer* buffer, const void* samples, unsigned long byteCount)
    {
        void* ptr1 = nullptr;
        DWORD bytes1 = 0;
        if (buffer->Lock(0, 0, &ptr1, &bytes1, nullptr, nullptr, DSBLOCK_ENTIREBUFFER) < 0)
        {
            Fdump(FDUMP_ERROR, 0xD03, "Couldn't lock sound buffer.\n");
            return -1;
        }
        unsigned long copyBytes = byteCount;
        if (byteCount > bytes1)
            copyBytes = bytes1;
        memcpy(ptr1, samples, copyBytes);
        buffer->Unlock(ptr1, bytes1, nullptr, 0);
        return 0;
    }

    // The DirectSound notification thread. Waits on every node's notify event plus g_MixerEvent;
    // a looping sound wraps to LoopStartBytes, a one-shot's event is closed.
    // Retail: 0x06ee18e0
    DWORD WINAPI NotifyThreadProc(void* /*Unused*/)
    {
        HANDLE* handles = nullptr;
        // The play cursor keeps its value across iterations when GetCurrentPosition fails.
        DWORD playPos = 0;
        for (;;)
        {
            EnterCriticalSection(&g_InstanceLock);
            const unsigned long allocBytes = g_InstanceCount * 4 + 4u;
            handles = static_cast<HANDLE*>(operator new(allocBytes));
            memset(handles, 0, allocBytes);
            unsigned long count = 0;
            SoundInstanceNode* node = g_InstanceSentinel.Next;
            while (node != &g_InstanceSentinel)
            {
                if (node->NotifyEvent != nullptr)
                {
                    handles[count] = node->NotifyEvent;
                    ++count;
                }
                node = node->Next;
            }
            LeaveCriticalSection(&g_InstanceLock);
            handles[count] = g_MixerEvent;
            ++count;
            const DWORD wait = WaitForMultipleObjects(count, handles, FALSE, INFINITE);
            if (wait == WAIT_FAILED)
                break;
            HANDLE signaled = handles[wait];
            if (signaled == g_MixerEvent)
            {
                ResetEvent(g_MixerEvent);
            }
            else
            {
                EnterCriticalSection(&g_InstanceLock);
                node = g_InstanceSentinel.Next;
                while (node != &g_InstanceSentinel)
                {
                    if (node->NotifyEvent == signaled)
                    {
                        if (node->PlayKey->IsLooping() != 0)
                        {
                            // The result is not tested.
                            node->Buffer->GetCurrentPosition(&playPos, nullptr);
                            if (playPos > node->LoopEndBytes)
                                node->Buffer->SetCurrentPosition(node->LoopStartBytes);
                            ResetEvent(signaled);
                        }
                        else
                        {
                            CloseHandle(node->NotifyEvent);
                            node->NotifyEvent = nullptr;
                        }
                    }
                    node = node->Next;
                }
                LeaveCriticalSection(&g_InstanceLock);
            }
            operator delete(handles);
            handles = nullptr;
            if (g_MixerStopFlag != 0)
                break;
        }
        if (handles != nullptr)
            operator delete(handles);
        return 0;
    }

    float ClampDsDistance(float value)
    {
        if (value < 1.0f)
            return 1.0f;
        if (value > 1.0e9f)
            return 1.0e9f;
        return value;
    }

    // A buffer and the DSBUFFERDESC that creates it. A stack object: the users call
    // ReleaseBuffer at each exit themselves; there is no destructor.
    struct DsBufferDescWrapper
    {
        // Retail: 0x06ee1000
        explicit DsBufferDescWrapper(WAVEFORMATEX* format)
        {
            Buffer = nullptr;
            memset(&Desc, 0, sizeof(Desc));
            Desc.dwSize = 0x24;
            Desc.lpwfxFormat = format;
            Desc.dwFlags = DSBCAPS_CTRL3D;
            Desc.dwBufferBytes = 4;
        }

        // Retail: 0x06ee7600
        void ReleaseBuffer()
        {
            if (Buffer != nullptr)
            {
                Buffer->Release();
                Buffer = nullptr;
            }
        }

        IDirectSoundBuffer* Buffer;
        DSBUFFERDESC Desc;
    };
} // namespace

// Retail: 0x06ee5f00
unsigned char CSoundManager::MaybeMigrateHwSw(SoundInstanceNode* node, unsigned long hwUsed)
{
    unsigned long flags = node->StatusFlags;
    if ((flags & (INSTANCE_SOFTWARE | INSTANCE_FREQUENCY)) != 0)
        return 0;
    if (node->NotifyEvent != nullptr)
        return 0;
    if ((flags & INSTANCE_STARTED) != 0)
    {
        if (g_AllowHwToSw == 0 && (flags & INSTANCE_HARDWARE) != 0)
            return 0;
        if (g_AllowSwToHw == 0 && (flags & INSTANCE_HARDWARE) == 0)
            return 0;
    }
    flags &= ~INSTANCE_WANT_HARDWARE;
    node->StatusFlags = flags;
    const unsigned char is3d = node->PlayKey->Is3d();
    if (is3d != 0)
    {
        if ((m_CapsFlags & SOUND_FLAG_HW3D) != 0 && node->DistSq < node->MaxDistSq &&
            hwUsed < m_FreeHwMixingBuffers)
            node->StatusFlags |= INSTANCE_WANT_HARDWARE;
    }
    else if ((m_CapsFlags & SOUND_FLAG_ALL2D_IN_SOFTWARE) == 0 && (m_CapsFlags & SOUND_FLAG_HW2D) != 0 &&
             hwUsed < m_FreeHwMixingBuffers)
    {
        node->StatusFlags |= INSTANCE_WANT_HARDWARE;
    }
    flags = node->StatusFlags;
    const unsigned char need = (unsigned char)(((flags >> 3) ^ flags) & 1);
    if (need == 0)
        return 0;
    flags &= ~INSTANCE_HARDWARE;
    node->StatusFlags = flags;
    if (g_DisplayExtraDebug == 0)
        return need;
    char line[0x2000];
    if (hwUsed > m_FreeHwMixingBuffers)
    {
        Fdump(FDUMP_NOTICE, 0xC2B,
              FormatFdumpText(
                  line, "Had to remove HW instance of arch %d with priority %d greater than %d.\n",
                  node->PlayKey->GetArchID(), (int)hwUsed,
                  (int)m_FreeHwMixingBuffers));
        return need;
    }
    // The flags are tested after INSTANCE_HARDWARE was cleared, so this notice never fires, as in
    // the original.
    if ((flags & INSTANCE_HARDWARE) != 0)
    {
        Fdump(FDUMP_NOTICE, 0xC30,
              FormatFdumpText(line, "Had to stop HW instance of arch %d to move to SW.\n",
                                node->PlayKey->GetArchID()));
    }
    return need;
}

// Retail: 0x06ee11f0
CSoundArchetype::CSoundArchetype()
    : m_NChannels(0), m_BytesPerSample(0), m_NSamplesPerSec(0), m_NBlockAlign(0), m_LoopStart(0), m_LoopEnd(0),
      m_NumFrames(0), m_Gain(0.0f), m_DurationMs(0), m_Flags(0), m_Buffer(nullptr), m_SamplesReady(0),
      m_RefCount(1) // in the original the caller stores the 1 after construction
{
}

// Retail: 0x06ee1220
CSoundArchetype::~CSoundArchetype()
{
    if (m_Buffer != nullptr)
    {
        m_Buffer->Release();
        m_Buffer = nullptr;
    }
}

// Retail: 0x06ee8190
Genresult DACOM_API CSoundArchetype::QueryInterface(const char* iid, void** out)
{
    // A one-entry interface table; no null checks on iid or out.
    if (!Iids::EqualNoNullTest(iid, Iids::g_SoundArchetype))
    {
        *out = nullptr; // only after the table walk
        return GR_INTERFACE_UNSUPPORTED;
    }
    AddRef();                                 // before the store
    *out = static_cast<ISoundArchetype*>(this);
    return GR_OK;
}

unsigned long DACOM_API CSoundArchetype::AddRef()
{
    ++m_RefCount;
    return m_RefCount;
}

unsigned long DACOM_API CSoundArchetype::Release()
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

// Retail: 0x06ee1530
Genresult DACOM_API CSoundArchetype::GetFormat(void* out)
{
    // The four format words. No null check. Returns the sample rate and block align as one
    // dword, as the original does; callers ignore the result.
    unsigned short* format = static_cast<unsigned short*>(out);
    format[0] = m_NChannels;
    format[1] = m_BytesPerSample;
    format[2] = m_NSamplesPerSec;
    format[3] = m_NBlockAlign;
    return (Genresult)((unsigned long)m_NSamplesPerSec | ((unsigned long)m_NBlockAlign << 16));
}

// Retail: 0x06ee1550
Genresult DACOM_API CSoundArchetype::GetSamples(void* /*Out*/)
{
    // Not supported in the original either.
    Fdump(FDUMP_ERROR, 0x204, "SoundManager: get_samples() function is not supported.");
    return GR_OK;
}

unsigned long DACOM_API CSoundArchetype::GetNumFrames()
{
    return m_NumFrames;
}

// Retail: 0x06ee1590
float DACOM_API CSoundArchetype::GetGain()
{
    return m_Gain;
}

// Retail: 0x06ee15a0
unsigned long DACOM_API CSoundArchetype::GetChannelCount()
{
    return m_NChannels;
}

// Retail: 0x06ee15b0
unsigned long DACOM_API CSoundArchetype::GetDurationMs()
{
    return m_DurationMs;
}

// Retail: 0x06ee15f0
Genresult DACOM_API CSoundArchetype::SetSamples(void* /*A*/, void* /*B*/)
{
    // Not supported in the original either; the original's result is undefined, here GR_OK.
    Fdump(FDUMP_ERROR, 0x23A, "SoundManager: function set_samples() not supported.\n");
    return GR_OK;
}

// Retail: 0x06ee1620
Genresult DACOM_API CSoundArchetype::SetGain(float inGain)
{
    // Clamp to [-100, 0].
    m_Gain = inGain;
    if (m_Gain > 0.0f)
        m_Gain = 0.0f;
    else if (m_Gain < -100.0f)
        m_Gain = -100.0f;
    m_SamplesReady = 1;
    return GR_OK;
}

// Retail: 0x06ee15c0
unsigned long DACOM_API CSoundArchetype::IsReady()
{
    return 1;
}

// Retail: 0x06ee15d0
Genresult DACOM_API CSoundArchetype::GetLoopRange(unsigned long* start, unsigned long* end)
{
    // No null check. Returns m_LoopEnd, as the original does.
    *start = m_LoopStart;
    *end = m_LoopEnd;
    return (Genresult)m_LoopEnd;
}

// Retail: 0x06ee1330
Genresult CSoundArchetype::FillFromPcm(const unsigned short* fmt8, unsigned long byteCount,
                                       unsigned long inLoopStart, unsigned long inLoopEnd,
                                       const void* samples, IDirectSound* directSound,
                                       unsigned long inFlags)
{
    if (m_Buffer != nullptr)
    {
        m_Buffer->Release();
        m_Buffer = nullptr;
    }
    m_Flags = inFlags;
    m_NChannels = fmt8[0];
    m_BytesPerSample = fmt8[1];
    m_NSamplesPerSec = fmt8[2];
    m_NBlockAlign = fmt8[3];
    m_LoopStart = inLoopStart;
    m_LoopEnd = inLoopEnd;
    // Unsigned divisions with no zero guards, as retail.
    m_NumFrames = byteCount / m_NBlockAlign;
    m_DurationMs = (m_NumFrames * 1000) / m_NSamplesPerSec;

    // The format's block align is NOT the input align but bits * channels * 0.125 through ftol,
    // truncated to a word.
    WAVEFORMATEX wave;
    wave.wFormatTag = WAVE_FORMAT_PCM;
    wave.nChannels = m_NChannels;
    wave.nSamplesPerSec = m_NSamplesPerSec;
    const unsigned short bits =
        (unsigned short)((int)m_NBlockAlign * 8 / (int)m_NChannels);
    wave.wBitsPerSample = bits;
    const unsigned short avgAlign = (unsigned short)(
        Ftol32((double)((int)bits * (int)m_NChannels) * 0.125));
    wave.nBlockAlign = avgAlign;
    wave.nAvgBytesPerSec = (unsigned long)avgAlign * m_NSamplesPerSec;
    wave.cbSize = 0;

    DSBUFFERDESC desc = {};
    desc.dwSize = 0x24;
    desc.dwBufferBytes = byteCount;
    desc.dwFlags = g_Ds3DCreateFlags;
    desc.lpwfxFormat = &wave;

    if ((inFlags & SOUND_ARCH3D) != 0 && (inFlags & SOUND_ARCH_PAN) != 0)
    {
        Fdump(FDUMP_WARNING, 0x1AC, "SoundMgr:Archetype requested 3D and Pan controls, disabling pan.\n");
        m_Flags &= ~SOUND_ARCH_PAN;
    }
    if ((m_Flags & SOUND_ARCH3D) != 0)
        desc.dwFlags = (desc.dwFlags & ~DSBCAPS_CTRLPAN) | DSBCAPS_CTRL3D;
    else if ((m_Flags & SOUND_ARCH_PAN) != 0)
        desc.dwFlags = (desc.dwFlags & ~DSBCAPS_CTRL3D) | DSBCAPS_CTRLPAN;
    if ((m_Flags & SOUND_ARCH_FREQUENCY) != 0)
    {
        desc.dwFlags |= DSBCAPS_CTRLFREQUENCY;
        if (g_ForceFreqToSw != 0)
            m_Flags |= SOUND_ARCH_SOFTWARE;
    }
    if ((m_Flags & SOUND_ARCH_MUTE3D_AT_MAX_DISTANCE) != 0 && (desc.dwFlags & DSBCAPS_CTRL3D) != 0)
        desc.dwFlags |= DSBCAPS_MUTE3DATMAXDISTANCE;
    if ((m_Flags & SOUND_ARCH_LOOP_NOTIFY) != 0 && (m_LoopStart != 0 || m_LoopEnd < m_NumFrames))
        desc.dwFlags |= DSBCAPS_GETCURRENTPOSITION2 | DSBCAPS_CTRLPOSITIONNOTIFY;
    if ((m_Flags & SOUND_ARCH_SOFTWARE) != 0)
        desc.dwFlags = (desc.dwFlags & ~DSBCAPS_LOCDEFER) | DSBCAPS_LOCSOFTWARE;

    if (directSound->CreateSoundBuffer(&desc, &m_Buffer, nullptr) < 0)
    {
        m_Buffer = nullptr;
        return GR_GENERIC;
    }
    // A failed upload keeps Buffer.
    if (UploadSoundBuffer(m_Buffer, samples, byteCount) < 0)
        return GR_GENERIC;
    m_SamplesReady = 1;
    return GR_OK;
}

// Retail: 0x06ee1240
Genresult CSoundArchetype::FillFromWav(IDAComponent* fileSystem, IDirectSound* directSound,
                                       unsigned long inFlags)
{
    // The failure message takes the name from the file system's path. Nothing else reads the
    // file.
    CArchetypeWavSink sink;
    sink.Init(this, directSound, inFlags);
    IFileSystem* fs = static_cast<IFileSystem*>(fileSystem);
    if (WavLibLoad(fs, &sink) != 0)
        return GR_OK;
    char named[0x80];
    fs->GetFileSysPath(named, 0x80);
    char message[0x2000];
    Fdump(FDUMP_WARNING, 0x17D,
          FormatFdumpText(message, "SoundMgr:Couldn't load wav file <%s>.\n", named));
    return GR_GENERIC;
}

CSoundInner::CSoundInner() : m_RefCount(1), m_Self(nullptr) {}

// Retail: 0x06ee8460
Genresult DACOM_API CSoundInner::QueryInterface(const char* iid, void** out)
{
    // Two entries, "1.11_ISoundManager" and "1.11_ISoundManagerStatus"; no null checks. The hit
    // is AddRef'd through its own interface, which goes to the controlling unknown.
    if (Iids::EqualNoNullTest(iid, Iids::g_SoundManager))
    {
        ISoundManager* found = m_Self;
        found->AddRef();
        *out = found;
        return GR_OK;
    }
    if (Iids::EqualNoNullTest(iid, Iids::g_SoundManagerStatus))
    {
        ISoundManagerStatus* found = m_Self;
        found->AddRef();
        *out = found;
        return GR_OK;
    }
    *out = nullptr;
    return GR_INTERFACE_UNSUPPORTED;
}

unsigned long DACOM_API CSoundInner::AddRef()
{
    ++m_RefCount;
    return m_RefCount;
}

// Retail: 0x06ee8520
unsigned long DACOM_API CSoundInner::Release()
{
    if (m_RefCount > 0)
        --m_RefCount;
    const unsigned long remaining = m_RefCount;
    if (remaining != 0)
        return remaining;

    // The CSoundManager destructor itself calls ShutdownDevice.
    m_RefCount = 1;
    CSoundManager* owner = m_Self;
    if (owner != nullptr)
    {
        // The object came from calloc.
        owner->~CSoundManager();
        free(owner);
    }
    return 0;
}

CSoundManagerFactory::CSoundManagerFactory() : CDacomComponentFactory(g_ComponentName) {}

// Retail: 0x06ee8310
Genresult DACOM_API CSoundManagerFactory::CreateInstance(ComponentDesc* desc, void** instance)
{
    // No null checks on desc, its name or instance.
    if (desc->Size != AGG_DESC_SIZE || strcmp(desc->InterfaceName, Name) != 0)
    {
        *instance = nullptr;
        return GR_INTERFACE_UNSUPPORTED;
    }
    AggregatedComponentDesc* soundDesc = static_cast<AggregatedComponentDesc*>(desc);

    // calloc: every field the constructor does not store (m_DeviceGUID, m_Window, ...) starts
    // zeroed.
    void* memory = calloc(1, sizeof(CSoundManager));
    if (memory == nullptr)
    {
        *instance = nullptr;
        return GR_OUT_OF_MEMORY;
    }
    CSoundManager* object = new (memory) CSoundManager();

    object->BindOuter(soundDesc);
    // SoundManagerFactoryInitialize always returns 0, so the original's failure path cannot run.
    SoundManagerFactoryInitialize(object);
    *instance = static_cast<ISoundManager*>(object);
    return GR_OK;
}

// Retail: 0x06ee1b40
CSoundManager::CSoundManager()
    : m_ParserBound(0), m_MasterGain(0.0f), m_CurrentTickMs(0), m_FreeHwMixingBuffers(0), m_MaxChannels(0), m_EaxEnv(0),
      m_EaxVol(0.0f), m_EaxDecay(0.0f), m_EaxDamp(0.0f), m_SavedEaxEnv(0), m_SavedEaxVol(0), m_SavedEaxDecay(0), m_SavedEaxDamp(0),
      m_ReverbMix(0.0f), m_Ds3DAlgGUID0(0), m_Ds3DAlgGUID1(0), m_Ds3DAlgGUID2(0), m_Ds3DAlgGUID3(0), m_Flags(SOUND_FLAG_HW2D | SOUND_FLAG_HW3D | SOUND_FLAG_RIGHT_HANDED | SOUND_FLAG_ALG_LIGHT), m_CapsFlags(0),
      m_FreeHw3DBuffers(0), m_SampleRate(0x5622), m_Channels(2), m_BitsPerSample(0x10), m_CoordScale(1),
      m_DistanceFactor(1.0f), m_DopplerFactor(1.0f), m_RolloffFactor(1.0f), m_Max3DPan(10000.0f),
      m_Window(nullptr), m_ArchEntries(nullptr), m_ArchCount(0), m_ArchCap(0), m_ArchEmpty(1), m_ArchMapSize(0),
      m_AttachedListAllocator(nullptr), m_AttachedSentinel(nullptr), m_AttachedCount(0),
      m_InstanceListAllocator(nullptr), m_InstanceSentinel(nullptr), m_InstanceEmbeddedCount(0), m_NextArchID(1),
      m_Listener(nullptr), m_DirectSound(nullptr), m_Primary(nullptr), m_Parser(nullptr),
      m_CoInitialized(0), m_Controlling(nullptr)
{
    // The global critical section and event are created again on every construction.
    m_AttachedSentinel = MakeAttachedSentinel();
    // The head node is self-linked without a null test.
    m_InstanceSentinel = static_cast<SoundInstanceNode*>(calloc(1, sizeof(SoundInstanceNode)));
    m_InstanceSentinel->Next = m_InstanceSentinel;
    m_InstanceSentinel->Prev = m_InstanceSentinel;
    m_InstanceEmbeddedCount = 0;
    InitializeCriticalSection(&g_InstanceLock);
    memset(m_DeviceIDString, 0, sizeof(m_DeviceIDString));
    m_Front = {0.0f, 0.0f, 1.0f};
    m_Up = {0.0f, 1.0f, 0.0f};
    m_Position = {};
    m_Velocity = {};
    m_Inner.SetSelf(this);
    m_Controlling = &m_Inner;
    g_MixerEvent = CreateEventA(nullptr, FALSE, FALSE, nullptr);
}

// Retail: 0x06ee1de0
CSoundManager::~CSoundManager()
{
    // In the original's order; ReleaseCom is the member-container teardown.
    ShutdownDevice();
    DeleteCriticalSection(&g_InstanceLock);
    CloseHandle(g_MixerEvent);
    if (m_Parser != nullptr)
    {
        m_Parser->Release();
        m_Parser = nullptr;
    }
    ReleaseCom();
}

void CSoundManager::BindOuter(AggregatedComponentDesc* desc)
{
    // Sets up the inner unknown and the controlling unknown. With an outer, *desc->InnerOut is
    // written unconditionally.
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

void CSoundManager::ReleaseCom()
{
    // The member-container part of the destructor, after ShutdownDevice already emptied the
    // global list, the attached list and the archetype map and released the DirectSound objects.
    // The pending list: every node's payload is released and the node freed, then the head.
    SoundInstanceNode* pending = m_InstanceSentinel->Next;
    while (pending != m_InstanceSentinel)
    {
        SoundInstanceNode* next = pending->Next;
        pending->Prev->Next = pending->Next;
        pending->Next->Prev = pending->Prev;
        ReleaseInstancePayload(pending);
        free(pending);
        --m_InstanceEmbeddedCount;
        pending = next;
    }
    free(m_InstanceSentinel);
    m_InstanceSentinel = nullptr;
    m_InstanceEmbeddedCount = 0;
    // The attached list: every node is freed (the play key is not released), then the head.
    AttachedNode* attached = m_AttachedSentinel->Next;
    while (attached != m_AttachedSentinel)
    {
        AttachedNode* next = attached->Next;
        free(attached);
        attached = next;
    }
    free(m_AttachedSentinel);
    m_AttachedSentinel = nullptr;
    m_AttachedCount = 0;
    // The archetype map is already emptied by DestroyAllArchetypes inside ShutdownDevice; only
    // the storage is left.
    free(m_ArchEntries);
    m_ArchEntries = nullptr;
    m_ArchCount = 0;
    m_ArchCap = 0;
    m_ArchEmpty = 1;
}

// QueryInterface, AddRef and Release forward to the controlling unknown. No null check.
// Retail: 0x06ee8560
Genresult DACOM_API CSoundManager::QueryInterface(const char* iid, void** out)
{
    return m_Controlling->QueryInterface(iid, out);
}

// Retail: 0x06ee8580
unsigned long DACOM_API CSoundManager::AddRef()
{
    return m_Controlling->AddRef();
}

// Retail: 0x06ee85a0
unsigned long DACOM_API CSoundManager::Release()
{
    return m_Controlling->Release();
}

Genresult DACOM_API CSoundManager::SetPcmFormat(unsigned short* fmt)
{
    m_SampleRate = fmt[2];
    m_Channels = fmt[0];
    m_BitsPerSample = (unsigned long)fmt[3] << 3;
    return GR_OK;
}

// Retail: 0x06ee1ff0
Genresult DACOM_API CSoundManager::GetPcmFormat(unsigned short* fmt)
{
    // No null check, no zero-channel check.
    fmt[2] = (unsigned short)m_SampleRate;
    fmt[0] = (unsigned short)m_Channels;
    fmt[3] = (unsigned short)(m_BitsPerSample >> 3);
    fmt[1] = (unsigned short)((unsigned long)fmt[3] / m_Channels);
    return GR_OK;
}

Genresult DACOM_API CSoundManager::SetMasterGain(float gain)
{
    m_MasterGain = gain;
    return GR_OK;
}

Genresult DACOM_API CSoundManager::SetMaxChannels(unsigned long count)
{
    m_MaxChannels = count;
    return GR_OK;
}

Genresult DACOM_API CSoundManager::SetSpeakerConfig(unsigned long index)
{
    if (m_DirectSound == nullptr || index < 1 || index >= 0xB)
        return GR_GENERIC;
    m_DirectSound->SetSpeakerConfig(g_SpeakerTable[index]);
    return GR_OK;
}

float DACOM_API CSoundManager::GetMasterGain()
{
    return m_MasterGain;
}

unsigned long DACOM_API CSoundManager::GetMaxChannels()
{
    return m_MaxChannels;
}

unsigned long DACOM_API CSoundManager::GetSpeakerConfig()
{
    if (m_DirectSound == nullptr)
        return 0xC;
    DWORD config = 0;
    if (m_DirectSound->GetSpeakerConfig(&config) < 0)
        return 0xC;
    unsigned long index = 0;
    while (index < 0xB)
    {
        if (g_SpeakerTable[index] == config)
            return index;
        ++index;
    }
    return 0xC;
}

// Retail: 0x06ee2100
Genresult DACOM_API CSoundManager::SetEaxPreview(int env, float vol, float decay, float damp)
{
    // An out-of-range env becomes 0 (not clamped to 0x19). The values are stored before the
    // SOUND_FLAG_EAX test. The probe buffer comes from DsBufferDescWrapper. The success path
    // does not release the property set (a leak in the original, kept).
    if (m_DirectSound == nullptr)
        return GR_GENERIC;

    m_EaxEnv = ((unsigned int)env < 0x1A) ? env : 0;
    // Each clamp compares the float against a double constant; NaN is stored unchanged.
    if ((double)vol < 0.0)
        m_EaxVol = (float)0.0;
    else if ((double)vol > 1.0)
        m_EaxVol = (float)1.0;
    else
        m_EaxVol = vol;
    if ((double)decay < 0.1)
        m_EaxDecay = (float)0.1;
    else if ((double)decay > 100.0)
        m_EaxDecay = (float)100.0;
    else
        m_EaxDecay = decay;
    if ((double)damp < 0.0)
        m_EaxDamp = (float)0.0;
    else if ((double)damp > 2.0)
        m_EaxDamp = (float)2.0;
    else
        m_EaxDamp = damp;

    if ((m_Flags & SOUND_FLAG_EAX) == 0)
        return GR_GENERIC;

    WAVEFORMATEX format;
    format.wFormatTag = 1;
    format.nChannels = 2;
    format.nSamplesPerSec = 0x5622;
    format.nAvgBytesPerSec = 0x15888;
    format.nBlockAlign = 4;
    format.wBitsPerSample = 0x10;
    format.cbSize = 0;

    DsBufferDescWrapper wrapper(&format);
    if (m_DirectSound->CreateSoundBuffer(&wrapper.Desc, &wrapper.Buffer, nullptr) != 0)
    {
        wrapper.ReleaseBuffer();
        return GR_GENERIC;
    }

    IKsPropertySet* propertySet = nullptr;
    if (wrapper.Buffer->QueryInterface(IID_KS_PROPERTY_SET, reinterpret_cast<void**>(&propertySet)) !=
        0)
    {
        wrapper.ReleaseBuffer();
        return GR_GENERIC;
    }

    ULONG support = 0;
    if (propertySet->QuerySupport(DS_PROP_SET_EAX20_BUFFER, 0, &support) != 0 || (support & (KS_PROPERTY_SUPPORT_GET | KS_PROPERTY_SUPPORT_SET)) == 0)
    {
        propertySet->Release();
        wrapper.ReleaseBuffer();
        return GR_GENERIC;
    }

    if ((m_CapsFlags & SOUND_FLAG_EAX) == 0)
    {
        // The buffer is not pre-zeroed and the Get result is ignored; whatever is there lands
        // in the m_SavedEax* fields.
        unsigned long cached[4];
        propertySet->Get(DS_PROP_SET_EAX20_BUFFER, 0, nullptr, 0, cached, 0x10, nullptr);
        m_SavedEaxEnv = cached[0];
        m_SavedEaxVol = cached[1];
        m_SavedEaxDecay = cached[2];
        m_SavedEaxDamp = cached[3];
        m_CapsFlags |= SOUND_FLAG_EAX;
    }

    struct EaxBlob
    {
        unsigned long Env;
        float Vol;
        float Decay;
        float Damp;
    };
    EaxBlob blob;
    blob.Env = (unsigned long)m_EaxEnv;
    blob.Vol = m_EaxVol;
    blob.Decay = m_EaxDecay;
    blob.Damp = m_EaxDamp;
    propertySet->Set(DS_PROP_SET_EAX20_BUFFER, 0, nullptr, 0, &blob, 0x10);
    wrapper.ReleaseBuffer();
    return GR_OK;
}

// Retail: 0x06ee2350
Genresult DACOM_API CSoundManager::GetEaxPreview(unsigned long* env, unsigned long* vol,
                                                unsigned long* decay, unsigned long* damp)
{
    // Raw dword copies of m_EaxEnv..m_EaxDamp. No null checks. Returns the m_EaxDamp bits, as
    // the original does.
    *env = (unsigned long)m_EaxEnv;
    *vol = BitCast<unsigned long>(m_EaxVol);
    *decay = BitCast<unsigned long>(m_EaxDecay);
    const unsigned long dampBits = BitCast<unsigned long>(m_EaxDamp);
    *damp = dampBits;
    return (Genresult)dampBits;
}

// Retail: 0x06ee6d50
void CSoundManager::ApplyListener()
{
    // Pushes the stored listener state as-is. Every listener call here and in the setters below
    // is DS3D_DEFERRED; the mixer commits them.
    if (m_Listener == nullptr)
        return;
    m_Listener->SetOrientation(m_Front.x, m_Front.y, m_Front.z, m_Up.x, m_Up.y, m_Up.z, DS3D_DEFERRED);
    m_Listener->SetPosition(m_Position.x, m_Position.y, m_Position.z, DS3D_DEFERRED);
    m_Listener->SetVelocity(m_Velocity.x, m_Velocity.y, m_Velocity.z, DS3D_DEFERRED);
    m_Listener->SetDistanceFactor(m_DistanceFactor, DS3D_DEFERRED);
    m_Listener->SetDopplerFactor(m_DopplerFactor, DS3D_DEFERRED);
    m_Listener->SetRolloffFactor(m_RolloffFactor, DS3D_DEFERRED);
}

// Retail: 0x06ee23d0
Genresult DACOM_API CSoundManager::SetOrientation(Vector* inFront, Vector* inUp)
{
    // Front is stored negated; both Z components are scaled by m_CoordScale.
    const float scale = (float)m_CoordScale;
    m_Front.x = -inFront->x;
    m_Front.y = -inFront->y;
    m_Front.z = -inFront->z * scale;
    m_Up.x = inUp->x;
    m_Up.y = inUp->y;
    m_Up.z = inUp->z * scale;
    if (m_Listener != nullptr)
    {
        m_Listener->SetOrientation(m_Front.x, m_Front.y, m_Front.z, m_Up.x, m_Up.y, m_Up.z, DS3D_DEFERRED);
    }
    return GR_OK;
}

// Retail: 0x06ee2380
Genresult DACOM_API CSoundManager::SetOrientationFromMatrix(const Matrix* orient)
{
    // Front = column 2, Up = column 1, passed on to SetOrientation.
    Vector inUp;
    Vector inFront;
    inUp = {orient->e[0][1], orient->e[1][1], orient->e[2][1]};
    inFront = {orient->e[0][2], orient->e[1][2], orient->e[2][2]};
    return SetOrientation(&inFront, &inUp);
}

// Retail: 0x06ee24a0
Genresult DACOM_API CSoundManager::SetListenerPosition(Vector* pos)
{
    // The scaled Z is stored back.
    const float scale = (float)m_CoordScale;
    m_Position.x = pos->x;
    m_Position.y = pos->y;
    m_Position.z = pos->z * scale;
    if (m_Listener != nullptr)
        m_Listener->SetPosition(m_Position.x, m_Position.y, m_Position.z, DS3D_DEFERRED);
    return GR_OK;
}

// Retail: 0x06ee2500
Genresult DACOM_API CSoundManager::SetListenerVelocity(Vector* vel)
{
    // The scaled Z is stored back.
    const float scale = (float)m_CoordScale;
    m_Velocity.x = vel->x;
    m_Velocity.y = vel->y;
    m_Velocity.z = vel->z * scale;
    if (m_Listener != nullptr)
        m_Listener->SetVelocity(m_Velocity.x, m_Velocity.y, m_Velocity.z, DS3D_DEFERRED);
    return GR_OK;
}

Genresult DACOM_API CSoundManager::SetDistanceFactor(float value)
{
    m_DistanceFactor = value;
    if (m_Listener != nullptr)
        m_Listener->SetDistanceFactor(value, DS3D_DEFERRED);
    return GR_OK;
}

Genresult DACOM_API CSoundManager::SetDopplerFactor(float value)
{
    m_DopplerFactor = value;
    if (m_Listener != nullptr)
        m_Listener->SetDopplerFactor(value, DS3D_DEFERRED);
    return GR_OK;
}

Genresult DACOM_API CSoundManager::SetRolloffFactor(float value)
{
    m_RolloffFactor = value;
    if (m_Listener != nullptr)
        m_Listener->SetRolloffFactor(value, DS3D_DEFERRED);
    return GR_OK;
}

// Retail: 0x06ee2730
Genresult DACOM_API CSoundManager::GetOrientationSpace(Vector* pos, Vector* vel)
{
    // Undoes SetOrientation's negation of Front.
    const float scale = static_cast<float>(m_CoordScale);
    pos->x = m_Front.x;
    pos->y = m_Front.y;
    pos->z = m_Front.z * scale;
    pos->x = -pos->x;
    pos->y = -pos->y;
    pos->z = -pos->z;
    vel->x = m_Up.x;
    vel->y = m_Up.y;
    vel->z = m_Up.z * scale;
    // Returns the second out pointer, as the original does.
    return (Genresult)reinterpret_cast<uintptr_t>(vel);
}

// Retail: 0x06ee25f0
Genresult DACOM_API CSoundManager::GetOrientationMatrix(Matrix* out9)
{
    // Right comes from the stored m_Front / m_Up; SOUND_FLAG_RIGHT_HANDED picks the operand
    // order. Each term is a product of two floats (exact) and one subtraction, rounded
    // once to float. Column-major out: [0/3/6] Right (Z scaled), [1/4/7] Up, [2/5/8] Front.
    Vector spaceFront;
    Vector spaceUp;
    GetOrientationSpace(&spaceFront, &spaceUp);
    const double fx = m_Front.x;
    const double fy = m_Front.y;
    const double fz = m_Front.z;
    const double ux = m_Up.x;
    const double uy = m_Up.y;
    const double uz = m_Up.z;
    Vector right;
    if ((m_Flags & SOUND_FLAG_RIGHT_HANDED) != 0)
    {
        right = {static_cast<float>(uz * fy - fz * uy), static_cast<float>(fz * ux - uz * fx), static_cast<float>(fx * uy - ux * fy)};
    }
    else
    {
        right = {static_cast<float>(uy * fz - fy * uz), static_cast<float>(fx * uz - fz * ux), static_cast<float>(fy * ux - fx * uy)};
    }
    out9->e[0][0] = right.x;
    out9->e[0][1] = spaceUp.x;
    out9->e[0][2] = spaceFront.x;
    out9->e[1][0] = right.y;
    out9->e[1][1] = spaceUp.y;
    out9->e[1][2] = spaceFront.y;
    out9->e[2][0] = static_cast<float>(static_cast<double>(m_CoordScale) * right.z);
    out9->e[2][1] = spaceUp.z;
    out9->e[2][2] = spaceFront.z;
    // Returns out9, as the original does.
    return (Genresult)reinterpret_cast<uintptr_t>(out9);
}

// Retail: 0x06ee27c0
Genresult DACOM_API CSoundManager::GetListenerPosition(Vector* out)
{
    // Returns out, as the original does (both getters).
    out->x = m_Position.x;
    out->y = m_Position.y;
    out->z = m_Position.z * static_cast<float>(m_CoordScale);
    return (Genresult)reinterpret_cast<uintptr_t>(out);
}

// Retail: 0x06ee2810
Genresult DACOM_API CSoundManager::GetListenerVelocity(Vector* out)
{
    out->x = m_Velocity.x;
    out->y = m_Velocity.y;
    out->z = m_Velocity.z * (float)m_CoordScale;
    return (Genresult)reinterpret_cast<uintptr_t>(out);
}

float DACOM_API CSoundManager::GetDistanceFactor()
{
    return m_DistanceFactor;
}

float DACOM_API CSoundManager::GetDopplerFactor()
{
    return m_DopplerFactor;
}

float DACOM_API CSoundManager::GetRolloffFactor()
{
    return m_RolloffFactor;
}

// Retail: 0x06ee2890
Genresult DACOM_API CSoundManager::EaxGetInstance(void* id, GUID* set, unsigned long prop, void* buf,
                                                 unsigned long cb, unsigned long* pcb)
{
    // The global instance list, matched on the play key. The Get result is ignored.
    Genresult result = GR_GENERIC;
    SoundInstanceNode* node = g_InstanceSentinel.Next;
    while (node != &g_InstanceSentinel)
    {
        if (node->PlayKey == id)
        {
            IDirectSoundBuffer* buffer = node->Buffer;
            IKsPropertySet* propertySet = nullptr;
            if (buffer->QueryInterface(IID_KS_PROPERTY_SET, reinterpret_cast<void**>(&propertySet)) != 0)
                return result;

            ULONG support = 0;
            propertySet->QuerySupport(*set, prop, &support);
            if ((support & KS_PROPERTY_SUPPORT_GET) != 0)
            {
                propertySet->Get(*set, prop, nullptr, 0, buf, cb, pcb);
                result = GR_OK;
            }
            propertySet->Release();
            return result;
        }
        node = node->Next;
    }
    return result;
}

// Retail: 0x06ee2a40
Genresult DACOM_API CSoundManager::EaxSetInstance(void* id, GUID* set, unsigned long prop, void* data,
                                                 unsigned long cb)
{
    // As EaxGetInstance.
    Genresult result = GR_GENERIC;
    SoundInstanceNode* node = g_InstanceSentinel.Next;
    while (node != &g_InstanceSentinel)
    {
        if (node->PlayKey == id)
        {
            IDirectSoundBuffer* buffer = node->Buffer;
            IKsPropertySet* propertySet = nullptr;
            if (buffer->QueryInterface(IID_KS_PROPERTY_SET, reinterpret_cast<void**>(&propertySet)) != 0)
                return result;

            ULONG support = 0;
            propertySet->QuerySupport(*set, prop, &support);
            if ((support & KS_PROPERTY_SUPPORT_SET) != 0)
            {
                propertySet->Set(*set, prop, nullptr, 0, data, cb);
                result = GR_OK;
            }
            propertySet->Release();
            return result;
        }
        node = node->Next;
    }
    return result;
}

// Retail: 0x06ee2940
Genresult DACOM_API CSoundManager::EaxGetPrimary(GUID* set, unsigned long prop, void* buf,
                                                unsigned long cb, unsigned long* pcb)
{
    // A 22050/16/2 probe buffer is created, but the property set is queried on the primary
    // buffer (m_Primary). The Get result is ignored.
    Genresult result = GR_GENERIC;
    if (m_DirectSound == nullptr)
        return result;

    WAVEFORMATEX format;
    format.wFormatTag = 1;
    format.nChannels = 2;
    format.nSamplesPerSec = 0x5622;
    format.nAvgBytesPerSec = 0x15888;
    format.nBlockAlign = 4;
    format.wBitsPerSample = 0x10;
    format.cbSize = 0;

    DsBufferDescWrapper wrapper(&format);
    m_DirectSound->CreateSoundBuffer(&wrapper.Desc, &wrapper.Buffer, nullptr);
    if (wrapper.Buffer != nullptr)
    {
        IKsPropertySet* propertySet = nullptr;
        if (m_Primary->QueryInterface(IID_KS_PROPERTY_SET, reinterpret_cast<void**>(&propertySet)) == 0)
        {
            ULONG support = 0;
            propertySet->QuerySupport(*set, prop, &support);
            if ((support & KS_PROPERTY_SUPPORT_GET) != 0)
            {
                propertySet->Get(*set, prop, nullptr, 0, buf, cb, pcb);
                result = GR_OK;
            }
            propertySet->Release();
        }
    }
    wrapper.ReleaseBuffer();
    return result;
}

// Retail: 0x06ee2af0
Genresult DACOM_API CSoundManager::EaxSetPrimary(GUID* set, unsigned long prop, void* data,
                                                unsigned long cb)
{
    // As EaxGetPrimary.
    Genresult result = GR_GENERIC;
    if (m_DirectSound == nullptr)
        return result;

    WAVEFORMATEX format;
    format.wFormatTag = 1;
    format.nChannels = 2;
    format.nSamplesPerSec = 0x5622;
    format.nAvgBytesPerSec = 0x15888;
    format.nBlockAlign = 4;
    format.wBitsPerSample = 0x10;
    format.cbSize = 0;

    DsBufferDescWrapper wrapper(&format);
    m_DirectSound->CreateSoundBuffer(&wrapper.Desc, &wrapper.Buffer, nullptr);
    if (wrapper.Buffer != nullptr)
    {
        IKsPropertySet* propertySet = nullptr;
        if (m_Primary->QueryInterface(IID_KS_PROPERTY_SET, reinterpret_cast<void**>(&propertySet)) == 0)
        {
            ULONG support = 0;
            propertySet->QuerySupport(*set, prop, &support);
            if ((support & KS_PROPERTY_SUPPORT_SET) != 0)
            {
                propertySet->Set(*set, prop, nullptr, 0, data, cb);
                result = GR_OK;
            }
            propertySet->Release();
        }
    }
    wrapper.ReleaseBuffer();
    return result;
}

// Retail: 0x06ee31d0
CSoundArchetype* CSoundManager::LookupArchetype(int id)
{
    if (id == -1)
        return nullptr;
    for (unsigned long index = 0; index < m_ArchCount; ++index)
    {
        if (m_ArchEntries[index].ID == id)
        {
            m_ArchEntries[index].Archetype->AddRef();
            return m_ArchEntries[index].Archetype;
        }
    }
    return nullptr;
}

int CSoundManager::InsertArchetype(CSoundArchetype* archetype)
{
    if (archetype == nullptr)
        return -1;
    if (m_ArchCount == m_ArchCap)
    {
        const unsigned long newCap = m_ArchCap == 0 ? 8 : m_ArchCap * 2;
        ArchMapEntry* grown =
            static_cast<ArchMapEntry*>(realloc(m_ArchEntries, newCap * sizeof(ArchMapEntry)));
        if (grown == nullptr)
            return -1;
        m_ArchEntries = grown;
        m_ArchCap = newCap;
    }
    const int id = (int)m_NextArchID;
    ++m_NextArchID;
    m_ArchEntries[m_ArchCount].ID = id;
    m_ArchEntries[m_ArchCount].Archetype = archetype;
    ++m_ArchCount;
    m_ArchEmpty = 0;
    return id;
}

// Retail: 0x06ee4740
void CSoundManager::StopInstancesForArch(int archID)
{
    // GetArchID is called unconditionally; the list walk itself is unlocked.
    SoundInstanceNode* node = g_InstanceSentinel.Next;
    while (node != &g_InstanceSentinel)
    {
        SoundInstanceNode* next = node->Next;
        if (node->PlayKey->GetArchID() == archID)
        {
            EnterCriticalSection(&g_InstanceLock);
            UnlinkInstance(node);
            SetEvent(g_MixerEvent);
            LeaveCriticalSection(&g_InstanceLock);
        }
        node = next;
    }
}

// Retail: 0x06ee4800
void CSoundManager::DestroyAllArchetypes()
{
    // In ascending id order. The original walks a std::map; here a linear array sorted by id
    // (insert appends increasing ids, erase shifts down) gives the same order.
    for (unsigned long index = 0; index < m_ArchCount; ++index)
    {
        StopInstancesForArch(m_ArchEntries[index].ID);
        m_ArchEntries[index].Archetype->Release();
    }
    free(m_ArchEntries);
    m_ArchEntries = nullptr;
    m_ArchCount = 0;
    m_ArchCap = 0;
    m_ArchEmpty = 1;
}

void CSoundManager::ClearAttached()
{
    // The start of ReplaceAttachedList: first every attached key is released with the list intact
    // (no null check), then every node is erased.
    AttachedNode* node = m_AttachedSentinel->Next;
    while (node != m_AttachedSentinel)
    {
        node->PlayKey->Release();
        node = node->Next;
    }
    node = m_AttachedSentinel->Next;
    while (node != m_AttachedSentinel)
    {
        AttachedNode* next = node->Next;
        node->Prev->Next = node->Next;
        node->Next->Prev = node->Prev;
        free(node);
        --m_AttachedCount;
        node = next;
    }
}

void CSoundManager::UnlinkInstance(SoundInstanceNode* node)
{
    // Inline erase of the global list. The payload teardown only releases COM pointers: the
    // notify event is not closed. No underflow check.
    node->Prev->Next = node->Next;
    node->Next->Prev = node->Prev;
    ReleaseInstancePayload(node);
    free(node);
    --g_InstanceCount;
}

SoundInstanceNode* CSoundManager::FindInstanceByKey(ISoundSource* playKey)
{
    // Inline walks of the global list comparing the node's play key with the key; no key test.
    SoundInstanceNode* node = g_InstanceSentinel.Next;
    while (node != &g_InstanceSentinel)
    {
        if (node->PlayKey == playKey)
            return node;
        node = node->Next;
    }
    return nullptr;
}

AttachedNode* CSoundManager::FindAttached(ISoundSource* playKey)
{
    // Inline in the mixer: the attached list compared on the play key.
    AttachedNode* node = m_AttachedSentinel->Next;
    while (node != m_AttachedSentinel)
    {
        if (node->PlayKey == playKey)
            return node;
        node = node->Next;
    }
    return nullptr;
}

void CSoundManager::RefreshInstancePose(SoundInstanceNode* node)
{
    // The mixer's existing-instance pose. DistSq stays on the FPU and is rounded once to float.
    // No null checks.
    if (node->PlayKey->Is3d() == 0)
        return;
    node->Position = m_Position;
    node->MinDistance = 10.0f;
    node->MaxDistance = 500.0f;
    node->PlayKey->GetPosition(&node->Position);
    node->PlayKey->GetMaxDistance(&node->MaxDistance);
    node->PlayKey->GetMinDistance(&node->MinDistance);
    node->Position.z *= (float)m_CoordScale;
    node->MaxDistSq = node->MaxDistance * node->MaxDistance;
    node->MinDistSq = node->MinDistance * node->MinDistance;
    Vector delta;
    SubVec3(&delta, &node->Position, &m_Position);
    node->Direction = delta;
    const double dirX = node->Direction.x;
    const double dirY = node->Direction.y;
    const double dirZ = node->Direction.z;
    node->DistSq = (float)((dirX * dirX + dirY * dirY) + dirZ * dirZ);
}

unsigned char CSoundManager::MixerAllowCreate(ISoundSource* playKey)
{
    // Inline in the mixer. A distance-culled archetype (SOUND_ARCH_MUTE3D_AT_MAX_DISTANCE) is
    // allowed only when max^2 > dist^2; equal and NaN deny.
    if (playKey->Is3d() == 0)
        return 1;
    const int archID = playKey->GetArchID();
    CSoundArchetype* archetype = LookupArchetype(archID);
    if (archetype == nullptr)
        return 0;
    unsigned char allow = 1;
    if ((archetype->GetFlags() & SOUND_ARCH_MUTE3D_AT_MAX_DISTANCE) != 0)
    {
        // The position local is not pre-initialised; GetPosition fills it.
        Vector srcPos;
        playKey->GetPosition(&srcPos);
        srcPos.z *= (float)m_CoordScale;
        float maxDist = 3.402823466e+38f;
        playKey->GetMaxDistance(&maxDist);
        // Each difference is rounded to float.
        const float dz = (float)((double)srcPos.z - m_Position.z);
        const float dy = (float)((double)srcPos.y - m_Position.y);
        const float dx = (float)((double)srcPos.x - m_Position.x);
        Vector delta;
        StoreVec3(&delta, dx, dy, dz);
        const double distSq = ((double)delta.z * delta.z +
                               (double)delta.y * delta.y) +
                              (double)delta.x * delta.x;
        const double maxSq = (double)maxDist * maxDist;
        if (!(maxSq > distSq))
            allow = 0;
    }
    archetype->Release();
    return allow;
}

void CSoundManager::LinkPendingInstance(SoundInstanceNode* node)
{
    // The original inserts a new node and copy-constructs the payload; here the already-filled
    // node is linked instead. No checks.
    node->Next = m_InstanceSentinel;
    node->Prev = m_InstanceSentinel->Prev;
    m_InstanceSentinel->Prev->Next = node;
    m_InstanceSentinel->Prev = node;
    ++m_InstanceEmbeddedCount;
}

// Retail: 0x06ee7c70
void CSoundManager::SplicePendingInstances()
{
    // Moves the whole pending chain before the global head and transfers the count. MixerTick
    // already checked m_InstanceEmbeddedCount != 0; the splice itself has no checks.
    SoundInstanceNode* first = m_InstanceSentinel->Next;
    SoundInstanceNode* last = m_InstanceSentinel->Prev;
    m_InstanceSentinel->Next = m_InstanceSentinel;
    m_InstanceSentinel->Prev = m_InstanceSentinel;
    first->Prev = g_InstanceSentinel.Prev;
    last->Next = &g_InstanceSentinel;
    g_InstanceSentinel.Prev->Next = first;
    g_InstanceSentinel.Prev = last;
    g_InstanceCount += m_InstanceEmbeddedCount;
    m_InstanceEmbeddedCount = 0;
}

void CSoundManager::MixerApplyEax(SoundInstanceNode* node)
{
    // The tail of MixerApplyInstance. The QuerySupport result is ignored; only its SET bit is tested.
    if ((m_CapsFlags & SOUND_FLAG_EAX) == 0)
        return;
    unsigned long probe = 0;
    const int probeHr = node->PlayKey->GetEaxEnvironment(&probe);
    if (probeHr != 0)
        return;
    IKsPropertySet* propertySet;
    if (node->Buffer->QueryInterface(IID_KS_PROPERTY_SET, reinterpret_cast<void**>(&propertySet)) != 0)
        return;
    ULONG support = 0;
    propertySet->QuerySupport(DS_PROP_SET_EAX20_LISTENER, 1, &support);
    if ((support & KS_PROPERTY_SUPPORT_SET) != 0)
        propertySet->Set(DS_PROP_SET_EAX20_LISTENER, 1, nullptr, 0, &probe, sizeof(probe));
    propertySet->Release();
}

// Retail: 0x06ee64c0
unsigned char CSoundManager::MixerApplyInstance(SoundInstanceNode* node)
{
    // The mixer ignores the result. The listener pose is set by ApplyListenerFromSource, not
    // here. No null checks on the play key or the buffer.
    ISoundSource* playKey = node->PlayKey;

    // The value is handed to every DS3D setter as dwApply as-is, so mode 0 means
    // DS3D_DEFERRED (the mixer commits) and mode 1 DS3D_IMMEDIATE.
    unsigned long apply = 1;
    unsigned long applyMode = 0;
    const int applyHr = playKey->GetApplyMode(&applyMode);
    if (applyHr >= 0)
    {
        if (applyMode == 0)
            apply = 1;
        else if (applyMode == 1)
            apply = 0;
        else
        {
            Fdump(FDUMP_WARNING, 0xD1A, "Invalid apply mode specified");
            apply = 1;
        }
    }

    float clientAtten = 0.0f;
    playKey->GetAttenuation(&clientAtten);

    const unsigned char was3d = node->Is3DCache;
    const unsigned char is3d = playKey->Is3d();
    node->Is3DCache = is3d;

    // 3D: set when the sound just became 3D; 2D: set when it just stopped being 3D. Any
    // SetPan / SetVolume below sets it too.
    unsigned char changed;
    IDirectSound3DBuffer* buffer3d = node->Buffer3d;
    if (is3d != 0)
    {
        changed = was3d == 0 ? 1 : 0;
        if (buffer3d != nullptr)
        {
            if (was3d == 0)
                buffer3d->SetMode(DS3DMODE_NORMAL, apply);
            if ((m_CapsFlags & SOUND_FLAG_HW3D) != 0)
                node->StatusFlags |= INSTANCE_WANT_HARDWARE;

            unsigned long soundMode = 0;
            if (playKey->GetSoundMode(&soundMode) >= 0)
            {
                unsigned long dsMode = DS3DMODE_NORMAL;
                if (soundMode == 1)
                    dsMode = DS3DMODE_HEADRELATIVE;
                else if (soundMode != 0)
                {
                    Fdump(FDUMP_WARNING, 0xD4C, "Invalid sound mode specified.\n");
                    dsMode = DS3DMODE_NORMAL;
                }
                buffer3d->SetMode(dsMode, apply);
            }

            unsigned long inside = 360;
            unsigned long outside = 360;
            if (playKey->GetConeAngles(&inside, &outside) >= 0)
            {
                if (inside > 360)
                    inside = 360;
                if (outside > 360)
                    outside = 360;
                buffer3d->SetConeAngles(inside, outside, apply);

                // Zeroed vector, result ignored.
                Vector coneDir = {};
                playKey->GetConeOrientation(&coneDir);
                coneDir.z = (float)((double)m_CoordScale *
                                               (double)coneDir.z);
                buffer3d->SetConeOrientation(coneDir.x, coneDir.y, coneDir.z, apply);

                // Zeroed, result ignored; NaN passes both clamps.
                float outsideVol = 0.0f;
                playKey->GetConeOutsideVolume(&outsideVol);
                float scaledVol = outsideVol * 100.0f;
                if (scaledVol < -10000.0f)
                    scaledVol = -10000.0f;
                else if (scaledVol > 0.0f)
                    scaledVol = 0.0f;
                buffer3d->SetConeOutsideVolume((LONG)scaledVol, apply);
            }

            Vector velocity = {};
            if (playKey->GetVelocity(&velocity) >= 0)
            {
                velocity.z = (float)((double)m_CoordScale *
                                                (double)velocity.z);
                buffer3d->SetVelocity(velocity.x, velocity.y, velocity.z, apply);
            }

            // The clamped distances are written back.
            node->MinDistance = ClampDsDistance(node->MinDistance);
            buffer3d->SetMinDistance(node->MinDistance, apply);
            node->MaxDistance = ClampDsDistance(node->MaxDistance);
            buffer3d->SetMaxDistance(node->MaxDistance, apply);
            buffer3d->SetPosition(node->Position.x, node->Position.y, node->Position.z, apply);
        }
        else
        {
            // Software 3D: Dist = DistSq * invsqrt(DistSq) (one Newton step).
            const float dist = QuakeDistance(node->DistSq);
            if (node->DistSq > node->MinDistSq)
                clientAtten = SoftwareAttenuation(node->MinDistance, dist, m_DistanceFactor,
                                                  m_RolloffFactor, clientAtten);

            if ((node->DsCapsFlags & DSBCAPS_CTRLPAN) != 0)
            {
                // Listener right = Up x Front on the FPU; the normalised direction is stored
                // back as floats. No clamp on the pan.
                const double rightX = (double)m_Up.y * m_Front.z -
                                      (double)m_Up.z * m_Front.y;
                const double rightY = (double)m_Front.x * m_Up.z -
                                      (double)m_Front.z * m_Up.x;
                const double rightZ = (double)m_Front.y * m_Up.x -
                                      (double)m_Front.x * m_Up.y;
                const double invDist = 1.0 / (double)dist;
                node->Direction.x = (float)(invDist * node->Direction.x);
                node->Direction.y = (float)(invDist * node->Direction.y);
                node->Direction.z = (float)(invDist * node->Direction.z);
                const double dot = ((double)node->Direction.z * rightZ +
                                    (double)node->Direction.y * rightY) +
                                   (double)node->Direction.x * rightX;
                const long wantPan = (long)Ftol32(dot * m_Max3DPan);
                long currentPan = 0;
                node->Buffer->GetPan(&currentPan);
                if (wantPan != currentPan)
                {
                    node->Buffer->SetPan(wantPan);
                    changed = 1;
                }
            }
        }
    }
    else
    {
        changed = was3d;
        if (buffer3d != nullptr && was3d != 0)
            buffer3d->SetMode(DS3DMODE_DISABLE, apply);
        if ((node->DsCapsFlags & DSBCAPS_CTRLPAN) != 0)
        {
            // Signed clamp.
            long clientPan = 0;
            if (playKey->GetPan(&clientPan) >= 0)
            {
                if (clientPan < -10000)
                    clientPan = -10000;
                else if (clientPan > 10000)
                    clientPan = 10000;
                long currentPan = 0;
                node->Buffer->GetPan(&currentPan);
                if (clientPan != currentPan)
                {
                    node->Buffer->SetPan(clientPan);
                    changed = 1;
                }
            }
        }
    }

    // The lookup result is not tested, as in the original; DestroyArchetype erases every
    // instance node of that archetype under the instance lock, so a node the mixer walks always
    // resolves.
    CSoundArchetype* archetype = LookupArchetype(playKey->GetArchID());
    if ((node->StatusFlags & INSTANCE_FREQUENCY) != 0)
    {
        // Unsigned clamp to [100, 100000].
        const int rate = (int)archetype->GetNSamplesPerSec();
        float pitch;
        if (playKey->GetPitch(&pitch) >= 0)
        {
            unsigned long frequency = Ftol32(PitchToMultiplier(pitch) * (double)rate);
            if (frequency > 100000)
                frequency = 100000;
            else if (frequency < 100)
                frequency = 100;
            if (node->Buffer->SetFrequency(frequency) < 0)
            {
                char message[0x2000];
                Fdump(FDUMP_WARNING, 0xDFD,
                      FormatFdumpText(message, "SoundMgr:Couldn't set freq to %d.\n",
                                        frequency));
            }
        }
    }
    const float archGain = archetype->GetGain();
    archetype->Release();

    // Computed on the FPU; NaN passes both clamps.
    double volume = (((double)archGain + m_MasterGain) + clientAtten) * 100.0;
    if (volume > 0.0)
        volume = 0.0;
    else if (volume < -10000.0)
        volume = -10000.0;
    const long wantVolume = (long)Ftol32(volume);
    long currentVolume = 0;
    node->Buffer->GetVolume(&currentVolume);
    if (wantVolume != currentVolume)
    {
        node->Buffer->SetVolume(wantVolume);
        changed = 1;
    }

    MixerApplyEax(node);
    return changed;
}

// Retail: 0x06ee6070
unsigned char CSoundManager::OneShotAlreadyExpired(ISoundSource* playKey)
{
    // Only MixerTick calls it. Unsigned compare. No play-key null check.
    if (playKey->IsLooping() != 0)
        return 0;
    const int archID = playKey->GetArchID();
    CSoundArchetype* archetype = LookupArchetype(archID);
    if (archetype == nullptr)
        return 1;
    const unsigned long durationMs = ScaledDurationMs(archetype, playKey);
    const unsigned long startTick = playKey->GetStartTick();
    archetype->Release();
    return m_CurrentTickMs > (durationMs + startTick) ? 1 : 0;
}

// Retail: 0x06ee6e20
void CSoundManager::ApplyListenerFromSource(ISoundListenerPose* pose)
{
    // Only MixerTick calls it, and it skips a null pose. The position and velocity
    // calls share one vector and the three factor calls share one float, so a failed getter
    // hands the next setter whatever the previous getter left there.
    Vector inFront;
    Vector inUp;
    inFront = {0.0f, 0.0f, 1.0f};
    inUp = {0.0f, 1.0f, 0.0f};
    Vector inVec = {};
    float inScalar = 1.0f;
    if (pose->GetOrientation(&inFront, &inUp) >= 0)
        SetOrientation(&inFront, &inUp);
    if (pose->GetPosition(&inVec) >= 0)
        SetListenerPosition(&inVec);
    if (pose->GetVelocity(&inVec) >= 0)
        SetListenerVelocity(&inVec);
    if (pose->GetDistanceFactor(&inScalar) >= 0)
        SetDistanceFactor(inScalar);
    if (pose->GetDopplerFactor(&inScalar) >= 0)
        SetDopplerFactor(inScalar);
    if (pose->GetRolloffFactor(&inScalar) >= 0)
        SetRolloffFactor(inScalar);
    ApplyListener();
}

// Retail: 0x06ee6b70
unsigned char CSoundManager::MixerSetStartOffset(SoundInstanceNode* node)
{
    // Only MixerTick calls it. The result gates the mixer's Play. No null checks.
    ISoundSource* playKey = node->PlayKey;
    unsigned long tick;
    if ((node->StatusFlags & INSTANCE_STARTED) == 0)
    {
        playKey->MarkStarted();
        tick = playKey->GetStartTick();
    }
    else
    {
        tick = playKey->GetStartTick();
        if (node->LastStartTick == tick)
            return 0;
    }
    node->LastStartTick = tick;
    if (g_NeverSetStartPos != 0)
        return 1;
    CSoundArchetype* archetype = LookupArchetype(playKey->GetArchID());
    if (archetype == nullptr)
        return 0;
    unsigned long delta = m_CurrentTickMs - tick;
    if ((node->StatusFlags & INSTANCE_FREQUENCY) != 0)
    {
        // A failed GetPitch clears INSTANCE_FREQUENCY.
        float pitch;
        double multiplier = 1.0;
        if (playKey->GetPitch(&pitch) == 0)
            multiplier = PitchToMultiplier(pitch);
        else
            node->StatusFlags &= ~INSTANCE_FREQUENCY;
        delta = Ftol32((double)(unsigned long long)delta * multiplier);
    }
    unsigned long samples =
        Ftol32(((double)(unsigned long long)delta *
                (double)0.001f) *
               (double)(int)archetype->GetNSamplesPerSec());
    // No zero-length loop guard in retail.
    if (playKey->IsLooping() != 0 && samples > archetype->GetLoopEnd())
        samples = ((samples - archetype->GetLoopStart()) % (archetype->GetLoopEnd() - archetype->GetLoopStart())) +
                  archetype->GetLoopStart();
    const unsigned long byteOffset = (unsigned long)archetype->GetNBlockAlign() * samples;
    const unsigned long maxBytes =
        archetype->GetNumFrames() * (unsigned long)archetype->GetNBlockAlign();
    // Returns WITHOUT releasing the archetype the lookup AddRef'd: a retail reference leak,
    // reproduced on purpose.
    if (maxBytes <= byteOffset)
        return 0;
    if (g_DisplayExtraDebug != 0 && playKey->IsLooping() == 0)
    {
        char line[0x2000];
        Fdump(FDUMP_NOTICE, 0xEAC,
              FormatFdumpText(line, "Setting start offset %d for non-looping instance of %d.\n",
                                (int)byteOffset, playKey->GetArchID()));
    }
    node->Buffer->SetCurrentPosition(byteOffset);
    archetype->Release();
    if ((node->StatusFlags & INSTANCE_STARTED) == 0)
        return 1;
    DWORD status = 0;
    node->Buffer->GetStatus(&status);
    return (unsigned char)((~(unsigned char)status) & 1);
}

// Retail: 0x06ee60e0
SoundInstanceNode* CSoundManager::CreateInstanceFromKey(ISoundSource* playKey)
{
    // Only MixerTick calls it. The original fills a payload on the stack that MixerTick freshly
    // zeroed, so its opening releases find nothing; here a freshly zeroed node is filled and
    // returned (nullptr where the original returns -1). No null checks on the key, the device
    // or the archetype buffer.
    char message[0x2000];
    const int archID = playKey->GetArchID();
    CSoundArchetype* archetype = LookupArchetype(archID);
    if (archetype == nullptr)
    {
        if (archID != -1)
            Fdump(FDUMP_WARNING, 0xCE5,
                  FormatFdumpText(message, "SoundMgr:Couldn't create an instance of archetype %d.\n",
                                    archID));
        return nullptr;
    }

    // The original allocates the list node when MixerTick links it; here it is allocated now.
    SoundInstanceNode* node = static_cast<SoundInstanceNode*>(calloc(1, sizeof(SoundInstanceNode)));
    if (node == nullptr)
    {
        archetype->Release();
        return nullptr;
    }
    InitInstancePayload(node);

    // A failed duplicate falls into the lookup-miss tail, so both warnings are emitted.
    if (m_DirectSound->DuplicateSoundBuffer(archetype->GetBuffer(), &node->Buffer) < 0)
    {
        Fdump(FDUMP_WARNING, 0xCDD,
              FormatFdumpText(message, "SoundMgr:Couldn't duplicate archetype buffer %d.\n", archID));
        archetype->Release();
        Fdump(FDUMP_WARNING, 0xCE5,
              FormatFdumpText(message, "SoundMgr:Couldn't create an instance of archetype %d.\n",
                                archID));
        free(node);
        return nullptr;
    }
    IDirectSoundBuffer* dup = node->Buffer;

    node->PlayKey = playKey;
    playKey->AddRef();

    DSBCAPS caps = {};
    caps.dwSize = 0x14;
    dup->GetCaps(&caps);
    node->DsCapsFlags = caps.dwFlags;

    if ((caps.dwFlags & DSBCAPS_CTRL3D) != 0)
    {
        // The result is ignored.
        dup->QueryInterface(IID_DIRECT_SOUND3D_BUFFER_RETAIL, reinterpret_cast<void**>(&node->Buffer3d));
        if (node->Buffer3d != nullptr)
        {
            node->StatusFlags |= INSTANCE_INSTANCE3D;
            node->Is3DCache = 1;
        }
        else
            node->StatusFlags &= ~INSTANCE_INSTANCE3D;
    }

    if ((caps.dwFlags & DSBCAPS_CTRLFREQUENCY) != 0)
    {
        // The notice asks GetArchID again.
        DWORD dummyFreq = 0;
        if (dup->GetFrequency(&dummyFreq) >= 0)
            node->StatusFlags |= INSTANCE_FREQUENCY;
        else if (g_DisplayExtraDebug != 0)
            Fdump(FDUMP_NOTICE, 0xCC1,
                  FormatFdumpText(message, "Failed to get requested freq control for instance of %d.\n",
                                    playKey->GetArchID()));
    }

    if ((caps.dwFlags & DSBCAPS_LOCSOFTWARE) != 0)
        node->StatusFlags = (node->StatusFlags & ~INSTANCE_WANT_HARDWARE) | INSTANCE_SOFTWARE;

    if ((caps.dwFlags & DSBCAPS_CTRLPOSITIONNOTIFY) != 0)
    {
        const unsigned long align = archetype->GetNBlockAlign();
        node->LoopStartBytes = archetype->GetLoopStart() * align;
        node->LoopEndBytes = archetype->GetLoopEnd() * align;
    }

    archetype->Release();

    if (playKey->Is3d() == 0)
        return node;

    node->Position = m_Position;
    node->MinDistance = 10.0f;
    node->MaxDistance = 500.0f;
    playKey->GetPosition(&node->Position);
    playKey->GetMaxDistance(&node->MaxDistance);
    playKey->GetMinDistance(&node->MinDistance);
    node->Position.z = node->Position.z * (float)m_CoordScale;
    node->MaxDistSq = node->MaxDistance * node->MaxDistance;
    node->MinDistSq = node->MinDistance * node->MinDistance;
    // Each difference is rounded to float (Z, Y, X); DistSq stays on the FPU and is
    // rounded once.
    const float diffZ = (float)((double)node->Position.z - m_Position.z);
    const float diffY = (float)((double)node->Position.y - m_Position.y);
    const float diffX = (float)((double)node->Position.x - m_Position.x);
    StoreVec3(&node->Direction, diffX, diffY, diffZ);
    const double dirX = node->Direction.x;
    const double dirY = node->Direction.y;
    const double dirZ = node->Direction.z;
    node->DistSq = (float)((dirX * dirX + dirY * dirY) + dirZ * dirZ);

    // MixerTick links it into the pending list.
    return node;
}

// Retail: 0x06ee2be0
int DACOM_API CSoundManager::CreateArchetypePcm(void* fmt, unsigned long byteCount,
                                                unsigned long loopStart, unsigned long loopEnd,
                                                void* samples, unsigned long archFlags)
{
    // Construct, FillFromPcm, insert into the map. A null operator new result is dereferenced
    // unchecked, as in the original.
    CSoundArchetype* archetype = new (std::nothrow) CSoundArchetype();
    if (m_DirectSound == nullptr ||
        archetype->FillFromPcm(static_cast<unsigned short*>(fmt), byteCount, loopStart, loopEnd,
                               samples, m_DirectSound, archFlags) != GR_OK)
    {
        archetype->Release();
        FdumpCouldntCreateArchetype(0x59D, (int)m_NextArchID);
        return -1;
    }
    return InsertArchetype(archetype);
}

// Retail: 0x06ee2dc0
int DACOM_API CSoundManager::CreateArchetypeFromSource(void* source, unsigned long archFlags)
{
    // CreateArchetypePcm's sequence with the arguments read from a PCM descriptor
    // (SoundPcmSource), read only once the device is known to exist. A null operator new
    // result is dereferenced unchecked.
    CSoundArchetype* archetype = new (std::nothrow) CSoundArchetype();
    const SoundPcmSource* desc = static_cast<const SoundPcmSource*>(source);
    if (m_DirectSound == nullptr ||
        archetype->FillFromPcm(desc->Format,
                               desc->ByteCount,
                               desc->LoopStart,
                               desc->LoopEnd,
                               desc->Samples, m_DirectSound,
                               archFlags) != GR_OK)
    {
        archetype->Release();
        FdumpCouldntCreateArchetype(0x5B3, (int)m_NextArchID);
        return -1;
    }
    return InsertArchetype(archetype);
}

// Retail: 0x06ee2f90
int DACOM_API CSoundManager::CreateArchetypeFromWav(IDAComponent* fileSystem,
                                                    unsigned long archFlags)
{
    // No file-system null test; a null operator new result is dereferenced
    // unchecked.
    CSoundArchetype* archetype = new (std::nothrow) CSoundArchetype();
    if (m_DirectSound == nullptr || archetype->FillFromWav(fileSystem, m_DirectSound, archFlags) != GR_OK)
    {
        archetype->Release();
        FdumpCouldntCreateArchetype(0x5C5, (int)m_NextArchID);
        return -1;
    }
    return InsertArchetype(archetype);
}

// Retail: 0x06ee3150
Genresult DACOM_API CSoundManager::DestroyArchetype(int id)
{
    // Map find, then erase. A null value fails only after the erase. No lookup AddRef/Release pair; the id -1 is never a key.
    unsigned long index = 0;
    while (index < m_ArchCount && m_ArchEntries[index].ID != id)
        ++index;
    if (index == m_ArchCount)
        return GR_GENERIC;
    CSoundArchetype* archetype = m_ArchEntries[index].Archetype;
    // Erase keeping the ascending-id order the retail map iterates in.
    memmove(&m_ArchEntries[index], &m_ArchEntries[index + 1],
            (m_ArchCount - index - 1) * sizeof(ArchMapEntry));
    --m_ArchCount;
    if (m_ArchCount == 0)
        m_ArchEmpty = 1;
    if (archetype == nullptr)
        return GR_GENERIC;
    StopInstancesForArch(id);
    archetype->Release();
    return GR_OK;
}

// Retail: 0x06ee3250
Genresult DACOM_API CSoundManager::QueryArchetype(int id, void** out)
{
    if (out == nullptr)
        return GR_GENERIC;
    CSoundArchetype* archetype = LookupArchetype(id);
    if (archetype == nullptr)
    {
        *out = nullptr;
        return GR_GENERIC;
    }
    const Genresult result = archetype->QueryInterface(Iids::g_SoundArchetype, out);
    if (result != GR_OK)
    {
        Fdump(FDUMP_WARNING, 0x627, "Failed to query the IID_ISoundArchetype.\n");
        archetype->Release();
        return GR_GENERIC;
    }
    archetype->Release();
    return GR_OK;
}

// Retail: 0x06ee32e0
Genresult DACOM_API CSoundManager::AttachPlayKey(ISoundSource* playKey, unsigned long index)
{
    // Insert before the index-th node, or at the end when index >= count (unsigned). The head
    // always exists, so the original does not test it.
    if (playKey == nullptr)
        return GR_GENERIC;
    ISoundSource* key = playKey;
    key->AddRef();
    AttachedNode* insertBefore = m_AttachedSentinel;
    if (index < m_AttachedCount)
    {
        insertBefore = m_AttachedSentinel->Next;
        unsigned long walk = 0;
        while (walk < index && insertBefore != m_AttachedSentinel)
        {
            insertBefore = insertBefore->Next;
            ++walk;
        }
    }
    AttachedNode* node = static_cast<AttachedNode*>(calloc(1, sizeof(AttachedNode)));
    if (node == nullptr)
        return GR_GENERIC;
    node->PlayKey = key;
    node->Next = insertBefore;
    node->Prev = insertBefore->Prev;
    insertBefore->Prev->Next = node;
    insertBefore->Prev = node;
    ++m_AttachedCount;
    return GR_OK;
}

// Retail: 0x06ee34d0
Genresult DACOM_API CSoundManager::DetachPlayKey(ISoundSource* playKey)
{
    // The matching instance first, then the attached list.
    SoundInstanceNode* inst = FindInstanceByKey(playKey);
    if (inst != nullptr)
    {
        EnterCriticalSection(&g_InstanceLock);
        UnlinkInstance(inst);
        SetEvent(g_MixerEvent);
        LeaveCriticalSection(&g_InstanceLock);
    }
    // EVERY attached node whose key matches is removed; the walk continues past each removal.
    AttachedNode* attached = m_AttachedSentinel->Next;
    while (attached != m_AttachedSentinel)
    {
        if (attached->PlayKey == playKey)
        {
            attached->PlayKey->Release();
            AttachedNode* next = attached->Next;
            attached->Prev->Next = attached->Next;
            attached->Next->Prev = attached->Prev;
            free(attached);
            --m_AttachedCount;
            attached = next;
        }
        else
        {
            attached = attached->Next;
        }
    }
    return GR_OK;
}

// Retail: 0x06ee33b0
Genresult DACOM_API CSoundManager::ReplaceAttachedList(void** keys, unsigned long count)
{
    // count == 0 destroys every instance under the lock. A null key returns -1 at
    // once, leaving the keys already appended attached. No test on the key array pointer.
    ClearAttached();
    if (count == 0)
    {
        EnterCriticalSection(&g_InstanceLock);
        SoundInstanceNode* node = g_InstanceSentinel.Next;
        while (node != &g_InstanceSentinel)
        {
            SoundInstanceNode* next = node->Next;
            UnlinkInstance(node);
            node = next;
        }
        SetEvent(g_MixerEvent);
        LeaveCriticalSection(&g_InstanceLock);
        return GR_OK;
    }
    for (unsigned long index = 0; index < count; ++index)
    {
        if (keys[index] == nullptr)
            return GR_GENERIC;
        ISoundSource* key = static_cast<ISoundSource*>(keys[index]);
        AttachedNode* node = static_cast<AttachedNode*>(calloc(1, sizeof(AttachedNode)));
        node->PlayKey = key;
        node->Next = m_AttachedSentinel;
        node->Prev = m_AttachedSentinel->Prev;
        m_AttachedSentinel->Prev->Next = node;
        m_AttachedSentinel->Prev = node;
        ++m_AttachedCount;
        key->AddRef();
    }
    return GR_OK;
}

unsigned long DACOM_API CSoundManager::GetAttachedCount()
{
    return m_AttachedCount;
}

unsigned long DACOM_API CSoundManager::GetPlayingCount()
{
    return g_InstanceCount;
}

// Retail: 0x06ee56f0
Genresult DACOM_API CSoundManager::BindParser()
{
    if (m_Parser != nullptr)
    {
        m_Parser->Release();
        m_Parser = nullptr;
    }
    // DACOM_Acquire() unchecked; the QI result is ignored.
    ICOManager* dacom = DACOM_Acquire();
    dacom->QueryInterface(Iids::g_ProfileParser, reinterpret_cast<void**>(&m_Parser));
    m_ParserBound = 1;
    return GR_OK;
}

// Retail: 0x06ee5b20
void CSoundManager::DumpDeviceNotices()
{
    char line[0x2000];
    const char* enabled = ((m_CapsFlags & SOUND_FLAG_HW2D) != 0) ? "ENABLED" : "DISABLED";
    const char* requested = ((m_Flags & SOUND_FLAG_HW2D) != 0) ? "" : " NOT";
    Fdump(FDUMP_NOTICE, 0xBA0,
          FormatFdumpText(line, "SoundMgr:2D HW%s requested and %s with %d HW buffers available.\n",
                            requested, enabled, m_FreeHwMixingBuffers));

    enabled = ((m_CapsFlags & SOUND_FLAG_HW3D) != 0) ? "ENABLED" : "DISABLED";
    requested = ((m_Flags & SOUND_FLAG_HW3D) != 0) ? "" : " NOT";
    Fdump(FDUMP_NOTICE, 0xBA5,
          FormatFdumpText(line,
                            "SoundMgr:3D HW%s requested and %s with %d 3D HW buffers available.\n",
                            requested, enabled, m_FreeHw3DBuffers));

    if ((m_CapsFlags & (SOUND_FLAG_HW2D | SOUND_FLAG_HW3D)) != 0)
    {
        requested = (g_AllowHwToSw != 0) ? "" : " NOT";
        Fdump(FDUMP_NOTICE, 0xBAA,
              FormatFdumpText(line, "SoundMgr:Transfer of HW buffers to SW while playing%s allowed.\n",
                                requested));
        requested = (g_AllowSwToHw != 0) ? "" : " NOT";
        Fdump(FDUMP_NOTICE, 0xBAC,
              FormatFdumpText(line, "SoundMgr:Transfer of SW buffers to HW while playing%s allowed.\n",
                                requested));
    }

    if ((m_CapsFlags & SOUND_FLAG_ALG_FULL) != 0)
        Fdump(FDUMP_NOTICE, 0xBB1,
              FormatFdumpText(line, "SoundMgr:Using Full Algorithm for DSound3D SW buffers.\n"));
    else if ((m_CapsFlags & SOUND_FLAG_ALG_LIGHT) != 0)
        Fdump(FDUMP_NOTICE, 0xBB5,
              FormatFdumpText(line, "SoundMgr:Using Light Algorithm for DSound3D SW buffers.\n"));
    else if ((m_CapsFlags & SOUND_FLAG_ALG_BASIC) != 0)
        Fdump(FDUMP_NOTICE, 0xBB9,
              FormatFdumpText(line, "SoundMgr:Using Basic Algorithm for DSound3D SW buffers.\n"));
    else if ((m_CapsFlags & SOUND_FLAG_ALG_USER) != 0)
        Fdump(FDUMP_NOTICE, 0xBBD,
              FormatFdumpText(line, "SoundMgr:Using User Default for DSound3D SW buffers.\n"));
    else if ((m_CapsFlags & SOUND_FLAG_ALG_NONE) != 0)
        Fdump(FDUMP_NOTICE, 0xBC1,
              FormatFdumpText(line, "SoundMgr:Disabling DSound3D for SW buffers.\n"));

    if ((m_CapsFlags & SOUND_FLAG_RIGHT_HANDED) != 0)
        Fdump(FDUMP_NOTICE, 0xBC6, FormatFdumpText(line, "SoundMgr:Using Right Handed Coordinates.\n"));
    if ((m_CapsFlags & SOUND_FLAG_ALL2D_IN_SOFTWARE) != 0)
        Fdump(FDUMP_NOTICE, 0xBCA, FormatFdumpText(line, "SoundMgr:Forcing all 2D buffers to SW.\n"));
    if (g_ForceFreqToSw != 0)
        Fdump(FDUMP_NOTICE, 0xBCF,
              FormatFdumpText(line, "SoundMgr:Forcing all frequency controlled buffers to SW.\n"));
    if (g_NeverSetStartPos != 0)
        Fdump(FDUMP_NOTICE, 0xBD4, FormatFdumpText(line, "SoundMgr:Offsetting start times disabled.\n"));
    if (g_DisplayExtraDebug != 0)
        Fdump(FDUMP_NOTICE, 0xBD9, FormatFdumpText(line, "SoundMgr:Extra debug info enabled.\n"));

    enabled = ((m_CapsFlags & SOUND_FLAG_EAX) != 0) ? "ENABLED" : "DISABLED";
    Fdump(FDUMP_NOTICE, 0xBDE, FormatFdumpText(line, "SoundMgr:EAX %s.\n", enabled));
    Fdump(FDUMP_NOTICE, 0xBE0, FormatFdumpText(line, "SoundMgr:Max channels set to %d.\n", m_MaxChannels));
}

// Retail: 0x06ee5730
Genresult CSoundManager::CreateDirectSound()
{
    // An already-created device returns GR_GENERIC.
    if (m_DirectSound != nullptr)
        return GR_GENERIC;

    const HRESULT initHr = CoInitialize(nullptr);
    if (initHr < 0)
        return GR_GENERIC;
    m_CoInitialized = 1;

    if (m_DirectSound == nullptr)
    {
        CoCreateInstance(CLSID_DIRECT_SOUND, nullptr, CLSCTX_INPROC_SERVER, IID_DIRECT_SOUND_RETAIL,
                         reinterpret_cast<void**>(&m_DirectSound));
    }
    if (m_DirectSound == nullptr)
        return GR_GENERIC;

    HRESULT hr = m_DirectSound->Initialize(&m_DeviceGUID);
    if (hr < 0)
    {
        char warn[0x2000];
        Fdump(FDUMP_WARNING, 0xB31,
              FormatFdumpText(warn, "SoundManager:Couldn't create DSound device %s.\n",
                                m_DeviceIDString));
        hr = m_DirectSound->Initialize(nullptr);
        if (hr < 0)
        {
            Fdump(FDUMP_WARNING, 0xB34, "SoundManager:Couldn't initialize default DSound device.\n");
            m_DirectSound->Release();
            m_DirectSound = nullptr;
            return GR_GENERIC;
        }
    }

    m_DirectSound->SetCooperativeLevel(m_Window, DSSCL_PRIORITY);

    DSCAPS caps = {};
    caps.dwSize = 0x60;
    m_DirectSound->GetCaps(&caps);
    m_FreeHw3DBuffers = caps.dwFreeHw3DAllBuffers;
    m_FreeHwMixingBuffers = caps.dwFreeHwMixingAllBuffers;
    if (caps.dwFreeHwMixingAllBuffers + caps.dwFreeHw3DAllBuffers != 0 && m_MaxChannels == 0)
    {
        unsigned long mix = caps.dwFreeHw3DAllBuffers;
        if (mix < caps.dwFreeHwMixingAllBuffers)
            mix = caps.dwFreeHwMixingAllBuffers;
        m_MaxChannels = mix;
        if (m_MaxChannels < 8)
            m_MaxChannels = 8;
    }

    DSBUFFERDESC primaryDesc = {};
    primaryDesc.dwSize = 0x24;
    primaryDesc.dwFlags = DSBCAPS_PRIMARYBUFFER | DSBCAPS_CTRL3D;
    m_DirectSound->CreateSoundBuffer(&primaryDesc, &m_Primary, nullptr);
    if (m_Primary == nullptr)
    {
        Fdump(FDUMP_NOTICE, 0xB8E, "SoundManager: Couldn't create primary sound buffer.\n");
        m_DirectSound->Release();
        m_DirectSound = nullptr;
        return GR_GENERIC;
    }

    m_CapsFlags &= ~(SOUND_FLAG_HW2D | SOUND_FLAG_HW3D);
    if ((caps.dwFlags & DSCAPS_EMULDRIVER) != 0 || caps.dwUnlockTransferRateHwBuffers != 0)
    {
        m_Flags &= ~(SOUND_FLAG_HW2D | SOUND_FLAG_HW3D);
        char isa[0x2000];
        Fdump(FDUMP_NOTICE, 0xB5D,
              FormatFdumpText(isa, "ISA or slow sound card detected. Disabling HW buffers.\n"));
    }
    else
    {
        WAVEFORMATEX fmt = {};
        fmt.wFormatTag = 1;
        fmt.nChannels = 2;
        fmt.nSamplesPerSec = 0x5622;
        fmt.nAvgBytesPerSec = 0x15888;
        fmt.nBlockAlign = 4;
        fmt.wBitsPerSample = 0x10;
        if ((m_Flags & SOUND_FLAG_HW2D) != 0)
        {
            DSBUFFERDESC probe = {};
            probe.dwSize = 0x24;
            probe.dwFlags = DSBCAPS_LOCHARDWARE;
            probe.dwBufferBytes = 4;
            probe.lpwfxFormat = &fmt;
            IDirectSoundBuffer* probeBuf = nullptr;
            if (m_DirectSound->CreateSoundBuffer(&probe, &probeBuf, nullptr) >= 0)
                m_CapsFlags |= SOUND_FLAG_HW2D;
            if (probeBuf != nullptr)
                probeBuf->Release();
        }
        if ((m_Flags & SOUND_FLAG_HW3D) != 0)
        {
            DSBUFFERDESC probe = {};
            probe.dwSize = 0x24;
            probe.dwFlags = DSBCAPS_LOCHARDWARE | DSBCAPS_CTRL3D;
            probe.dwBufferBytes = 4;
            probe.lpwfxFormat = &fmt;
            IDirectSoundBuffer* probeBuf = nullptr;
            if (m_DirectSound->CreateSoundBuffer(&probe, &probeBuf, nullptr) >= 0)
                m_CapsFlags |= SOUND_FLAG_HW3D;
            if (probeBuf != nullptr)
                probeBuf->Release();
        }
    }

    if ((primaryDesc.dwFlags & DSBCAPS_CTRL3D) != 0)
        m_Primary->QueryInterface(IID_DIRECT_SOUND3D_LISTENER_RETAIL, reinterpret_cast<void**>(&m_Listener));

    unsigned long blockAlign = (m_Channels * m_BitsPerSample) >> 3;
    unsigned long avgBytes = m_SampleRate * blockAlign;
    WAVEFORMATEX primaryFmt = {};
    primaryFmt.wFormatTag = 1;
    primaryFmt.nChannels = (WORD)m_Channels;
    primaryFmt.nSamplesPerSec = m_SampleRate;
    primaryFmt.nAvgBytesPerSec = avgBytes;
    primaryFmt.nBlockAlign = (WORD)blockAlign;
    primaryFmt.wBitsPerSample = (WORD)m_BitsPerSample;
    m_Primary->SetFormat(&primaryFmt);

    SetEaxPreview(m_EaxEnv, m_EaxVol, m_EaxDecay, m_EaxDamp);
    m_Primary->Play(0, 0, DSBPLAY_LOOPING);
    DumpDeviceNotices();
    return GR_OK;
}

// Retail: 0x06ee3670
Genresult DACOM_API CSoundManager::StartupDevice(HWND hwnd, unsigned long inFlags)
{
    // The parser bind runs before the flags == 0 reject.
    if (m_ParserBound == 0)
        BindParser();

    m_Window = hwnd;
    if (inFlags == 0)
    {
        Fdump(FDUMP_ERROR, 0x6D5, "SoundManager: startup options must be non-zero.\n");
        return GR_GENERIC;
    }

    m_Flags = inFlags;
    if ((inFlags & SOUND_FLAG_NO_HW) != 0)
        m_Flags &= ~(SOUND_FLAG_HW2D | SOUND_FLAG_HW3D);

    // One integer and one float stack variable carry every value. Each block resets them to its default only once a parser was obtained, so a block
    // whose acquisition fails inherits the previous block's value, exactly as retail does.
    unsigned long value = 0;
    float floatValue = 0.0f;
    ICOManager* dacom = DACOM_Acquire();
    IDAComponent* local = nullptr;

    // useEAX (default = current SOUND_FLAG_EAX). The parser is released inline here.
    if (AcquireParserLocal(dacom, m_Parser, &local))
    {
        IProfileParser* ini = static_cast<IProfileParser*>(local);
        value = m_Flags & SOUND_FLAG_EAX;
        void* audio = ini->OpenSection("AudioProperties", 3);
        if (audio != nullptr)
        {
            if (ini->GetString(audio, "useEAX", g_INIIntBuffer, 0x400) != 0)
                value = ParseINIUnsigned(g_INIIntBuffer);
            ini->CloseSection(audio);
        }
    }
    if (local != nullptr)
        local->Release();
    if (value != 0)
        m_Flags |= SOUND_FLAG_EAX;
    else
        m_Flags &= ~SOUND_FLAG_EAX;

    // reverbBaseEnvironment (default 0) -> m_EaxEnv.
    if (AcquireParserLocal(dacom, m_Parser, &local))
    {
        IProfileParser* ini = static_cast<IProfileParser*>(local);
        value = 0;
        void* audio = ini->OpenSection("AudioProperties", 3);
        if (audio != nullptr)
        {
            if (ini->GetString(audio, "reverbBaseEnvironment", g_INIIntBuffer, 0x400) != 0)
                value = ParseINIUnsigned(g_INIIntBuffer);
            ini->CloseSection(audio);
        }
    }
    ReleaseComPtr(&local);
    m_EaxEnv = (int)value;

    // reverbMasterVolume (default 0.0f) -> m_EaxVol.
    if (AcquireParserLocal(dacom, m_Parser, &local))
    {
        IProfileParser* ini = static_cast<IProfileParser*>(local);
        floatValue = 0.0f;
        void* audio = ini->OpenSection("AudioProperties", 3);
        if (audio != nullptr)
        {
            if (ini->GetString(audio, "reverbMasterVolume", g_INIFloatBuffer, 0x400) != 0)
                floatValue = ParseINIFloat(g_INIFloatBuffer);
            ini->CloseSection(audio);
        }
    }
    ReleaseComPtr(&local);
    m_EaxVol = floatValue;

    // reverbDecayTime (default 0.1f) -> m_EaxDecay.
    if (AcquireParserLocal(dacom, m_Parser, &local))
    {
        IProfileParser* ini = static_cast<IProfileParser*>(local);
        floatValue = 0.1f;
        void* audio = ini->OpenSection("AudioProperties", 3);
        if (audio != nullptr)
        {
            if (ini->GetString(audio, "reverbDecayTime", g_INIFloatBuffer, 0x400) != 0)
                floatValue = ParseINIFloat(g_INIFloatBuffer);
            ini->CloseSection(audio);
        }
    }
    ReleaseComPtr(&local);
    m_EaxDecay = floatValue;

    // reverbDamping (default 1.0f) -> m_EaxDamp.
    if (AcquireParserLocal(dacom, m_Parser, &local))
    {
        IProfileParser* ini = static_cast<IProfileParser*>(local);
        floatValue = 1.0f;
        void* audio = ini->OpenSection("AudioProperties", 3);
        if (audio != nullptr)
        {
            if (ini->GetString(audio, "reverbDamping", g_INIFloatBuffer, 0x400) != 0)
                floatValue = ParseINIFloat(g_INIFloatBuffer);
            ini->CloseSection(audio);
        }
    }
    ReleaseComPtr(&local);
    m_EaxDamp = floatValue;

    // reverbMix (default 0.0f) -> m_ReverbMix, stored as ftol(value) in a float field.
    if (AcquireParserLocal(dacom, m_Parser, &local))
    {
        IProfileParser* ini = static_cast<IProfileParser*>(local);
        floatValue = 0.0f;
        void* audio = ini->OpenSection("AudioProperties", 3);
        if (audio != nullptr)
        {
            if (ini->GetString(audio, "reverbMix", g_INIFloatBuffer, 0x400) != 0)
                floatValue = ParseINIFloat(g_INIFloatBuffer);
            ini->CloseSection(audio);
        }
    }
    ReleaseComPtr(&local);
    *reinterpret_cast<int*>(&m_ReverbMix) = (int)floatValue;

    // deviceID: the default is copied into m_DeviceIDString only once a parser was obtained;
    // without one it keeps the constructor's zeros. Neither strncpy forces a terminator.
    if (AcquireParserLocal(dacom, m_Parser, &local))
    {
        IProfileParser* ini = static_cast<IProfileParser*>(local);
        strncpy(m_DeviceIDString, g_DefaultDeviceID, 0x28);
        void* section = ini->OpenSection("SoundManager", 3);
        if (section != nullptr)
        {
            if (ini->GetString(section, "deviceID", g_INIStringBuffer, 0x400) != 0)
                strncpy(m_DeviceIDString, g_INIStringBuffer, 0x28);
            ini->CloseSection(section);
        }
    }
    ReleaseComPtr(&local);
    ParseGUIDString(m_DeviceIDString, &m_DeviceGUID);

    const unsigned long algBits = m_Flags & SOUND_FLAG_ALG_MASK;
    const char* algName = "USER";
    if (algBits == SOUND_FLAG_ALG_FULL)
        algName = "FULL";
    else if (algBits == SOUND_FLAG_ALG_BASIC)
        algName = "BASIC";
    else if (algBits == SOUND_FLAG_ALG_LIGHT)
        algName = "LIGHT";
    else if (algBits == SOUND_FLAG_ALG_NONE)
        algName = "NONE";
    // The original copies the default name into the buffer only once a parser was obtained, so
    // without one it compares an uninitialised buffer; here it is filled up front so that case
    // stays defined.
    char algBuf[0x20];
    strncpy(algBuf, algName, 0x20);
    if (AcquireParserLocal(dacom, m_Parser, &local))
    {
        IProfileParser* ini = static_cast<IProfileParser*>(local);
        void* section = ini->OpenSection("SoundManager", 3);
        if (section != nullptr)
        {
            if (ini->GetString(section, "3D_SW_Algorithm", g_INIStringBuffer, 0x400) != 0)
                strncpy(algBuf, g_INIStringBuffer, 0x20);
            ini->CloseSection(section);
        }
    }
    ReleaseComPtr(&local);
    m_Flags &= ~SOUND_FLAG_ALG_MASK;
    if (_stricmp(algBuf, "FULL") == 0)
    {
        m_Flags |= SOUND_FLAG_ALG_FULL;
        m_CapsFlags |= SOUND_FLAG_ALG_FULL;
        CopyAlgGUID(&m_Ds3DAlgGUID0, &DS3D_ALG_HRTF_FULL);
    }
    else if (_stricmp(algBuf, "LIGHT") == 0)
    {
        m_Flags |= SOUND_FLAG_ALG_LIGHT;
        m_CapsFlags |= SOUND_FLAG_ALG_LIGHT;
        CopyAlgGUID(&m_Ds3DAlgGUID0, &DS3D_ALG_HRTF_LIGHT);
    }
    else if (_stricmp(algBuf, "BASIC") == 0)
    {
        m_Flags |= SOUND_FLAG_ALG_BASIC;
        m_CapsFlags |= SOUND_FLAG_ALG_BASIC;
        CopyAlgGUID(&m_Ds3DAlgGUID0, &DS3D_ALG_NO_VIRTUAL);
    }
    else if (_stricmp(algBuf, "USER") == 0)
    {
        m_Flags |= SOUND_FLAG_ALG_USER;
        m_CapsFlags |= SOUND_FLAG_ALG_USER;
        CopyAlgGUID(&m_Ds3DAlgGUID0, &DS3D_ALG_GUID_NULL);
    }
    else if (_stricmp(algBuf, "NONE") == 0)
    {
        g_Ds3DCreateFlags = (g_Ds3DCreateFlags & ~DSBCAPS_CTRL3D) | DSBCAPS_CTRLPAN;
        CopyAlgGUID(&m_Ds3DAlgGUID0, &DS3D_ALG_GUID_NULL);
    }

    // useNoHW (default = current SOUND_FLAG_NO_HW): a non-zero value clears SOUND_FLAG_HW2D and
    // SOUND_FLAG_HW3D.
    if (AcquireParserLocal(dacom, m_Parser, &local))
    {
        IProfileParser* ini = static_cast<IProfileParser*>(local);
        value = m_Flags & SOUND_FLAG_NO_HW;
        void* section = ini->OpenSection("SoundManager", 3);
        if (section != nullptr)
        {
            if (ini->GetString(section, "useNoHW", g_INIIntBuffer, 0x400) != 0)
                value = ParseINIUnsigned(g_INIIntBuffer);
            ini->CloseSection(section);
        }
    }
    ReleaseComPtr(&local);
    if (value != 0)
        m_Flags &= ~(SOUND_FLAG_HW2D | SOUND_FLAG_HW3D);

    // From here on ReadProfileInt does the reads; every call writes the shared value and the
    // caller reads it back (not the return), so a failed parser acquisition keeps the previous
    // value.
    IProfileParser* cached = m_Parser;
    ReadProfileInt(dacom, cached, "SoundManager", "rightHandedCoordinates", m_Flags & SOUND_FLAG_RIGHT_HANDED, &value);
    if (value != 0)
    {
        m_Flags |= SOUND_FLAG_RIGHT_HANDED;
        m_CapsFlags |= SOUND_FLAG_RIGHT_HANDED;
        m_CoordScale = -1;
    }
    else
        m_Flags &= ~SOUND_FLAG_RIGHT_HANDED;

    ReadProfileInt(dacom, cached, "SoundManager", "createAll2DInSoftware", m_Flags & SOUND_FLAG_ALL2D_IN_SOFTWARE, &value);
    if (value != 0)
    {
        m_Flags |= SOUND_FLAG_ALL2D_IN_SOFTWARE;
        m_CapsFlags |= SOUND_FLAG_ALL2D_IN_SOFTWARE;
    }
    else
    {
        m_Flags &= ~SOUND_FLAG_ALL2D_IN_SOFTWARE;
        m_CapsFlags &= ~SOUND_FLAG_ALL2D_IN_SOFTWARE;
    }

    // Presence probe of speakerConfiguration into g_INISpeakerBuffer; only when the key exists is
    // it read through ReadProfileInt (default 2) and applied after the device is up.
    unsigned char speakerKey = 0;
    unsigned long speakerValue = 0;
    int speakerFound = -1;
    if (AcquireParserLocal(dacom, m_Parser, &local))
    {
        IProfileParser* ini = static_cast<IProfileParser*>(local);
        void* section = ini->OpenSection("SoundManager", 3);
        if (section != nullptr)
        {
            if (ini->GetString(section, "speakerConfiguration", g_INISpeakerBuffer, 0x400) != 0)
                speakerFound = 0;
            ini->CloseSection(section);
        }
    }
    ReleaseComPtr(&local);
    if (speakerFound >= 0)
    {
        ReadProfileInt(dacom, cached, "SoundManager", "speakerConfiguration", 2, &value);
        speakerKey = 1;
        speakerValue = value;
    }

    ReadProfileInt(dacom, cached, "SoundManager", "maxSoundChannels", m_MaxChannels, &value);
    m_MaxChannels = value;

    ReadProfileInt(dacom, cached, "SoundManager", "use2DHW", m_Flags & SOUND_FLAG_HW2D, &value);
    if (value != 0)
        m_Flags |= SOUND_FLAG_HW2D;
    else
        m_Flags &= ~SOUND_FLAG_HW2D;

    ReadProfileInt(dacom, cached, "SoundManager", "use3DHW", m_Flags & SOUND_FLAG_HW3D, &value);
    if (value != 0)
        m_Flags |= SOUND_FLAG_HW3D;
    else
        m_Flags &= ~SOUND_FLAG_HW3D;

    ReadProfileInt(dacom, cached, "SoundManager", "ALLOW_HW_TO_SW", g_AllowHwToSw, &value);
    if (value != 0 && (m_Flags & (SOUND_FLAG_HW2D | SOUND_FLAG_HW3D)) != 0)
        g_AllowHwToSw = 1;
    else
        g_AllowHwToSw = 0;

    ReadProfileInt(dacom, cached, "SoundManager", "ALLOW_SW_TO_HW", g_AllowSwToHw, &value);
    if (value != 0 && (m_Flags & (SOUND_FLAG_HW2D | SOUND_FLAG_HW3D)) != 0)
        g_AllowSwToHw = 1;
    else
        g_AllowSwToHw = 0;

    ReadProfileInt(dacom, cached, "SoundManager", "FORCE_FREQ_CONTROL_TO_SW", g_ForceFreqToSw, &value);
    g_ForceFreqToSw = value;
    ReadProfileInt(dacom, cached, "SoundManager", "NEVER_SET_START_POS", g_NeverSetStartPos, &value);
    g_NeverSetStartPos = value;
    ReadProfileInt(dacom, cached, "SoundManager", "DISPLAY_EXTRA_DEBUG_INFO", g_DisplayExtraDebug,
                   &value);
    g_DisplayExtraDebug = value;

    // The 32-bit product is converted as unsigned.
    ReadProfileInt(dacom, cached, "SoundManager", "max3DPan", 0x64, &value);
    m_Max3DPan = (float)(unsigned long long)(value * 100);

    if (CreateDirectSound() < 0)
        return GR_GENERIC;
    if (speakerKey != 0)
        SetSpeakerConfig(speakerValue);
    ApplyListener();
    return GR_OK;
}

// Retail: 0x06ee1a40
unsigned char CSoundManager::SetupInstanceNotify(SoundInstanceNode* node)
{
    if (g_NotifyThread == nullptr)
    {
        unsigned long tid = 0;
        g_NotifyThread = CreateThread(nullptr, 0, NotifyThreadProc, nullptr, 0, &tid);
        if (g_NotifyThread == nullptr)
        {
            Fdump(FDUMP_ERROR, 0x347, "SoundManager: couldn't create thread for looping sounds.\n");
            return 0;
        }
    }
    if (node->NotifyEvent != nullptr)
    {
        CloseHandle(node->NotifyEvent);
        node->NotifyEvent = nullptr;
    }
    node->NotifyEvent = CreateEventA(nullptr, FALSE, FALSE, nullptr);
    if (node->NotifyEvent == nullptr)
        return 0;
    IDirectSoundNotify* notify = nullptr;
    if (node->Buffer->QueryInterface(IID_DIRECT_SOUND_NOTIFY, reinterpret_cast<void**>(&notify)) < 0)
    {
        CloseHandle(node->NotifyEvent);
        node->NotifyEvent = nullptr;
        return 0;
    }
    DSBPOSITIONNOTIFY pos;
    pos.dwOffset = node->LoopEndBytes;
    pos.hEventNotify = node->NotifyEvent;
    const HRESULT hr = notify->SetNotificationPositions(1, &pos);
    notify->Release();
    if (hr < 0)
        return 0;
    node->StatusFlags |= INSTANCE_NOTIFY;
    return 1;
}

// Retail: 0x06ee4900
Genresult DACOM_API CSoundManager::ShutdownDevice()
{
    // Does not release the parser cache m_Parser. The notify thread is only
    // flagged and its handle closed: no SetEvent, no wait.
    if (g_NotifyThread != nullptr)
    {
        g_MixerStopFlag = 1;
        CloseHandle(g_NotifyThread);
        g_NotifyThread = nullptr;
    }
    // Drain the global list without taking the instance lock.
    if (g_InstanceCount != 0)
    {
        SoundInstanceNode* node = g_InstanceSentinel.Next;
        while (node != &g_InstanceSentinel)
        {
            SoundInstanceNode* next = node->Next;
            node->Prev->Next = node->Next;
            node->Next->Prev = node->Prev;
            ReleaseInstancePayload(node);
            free(node);
            --g_InstanceCount;
            node = next;
        }
    }
    // Drain the attached list; the play keys are NOT released (AttachPlayKey's AddRef is only
    // undone by DetachPlayKey).
    if (m_AttachedCount != 0)
    {
        AttachedNode* attached = m_AttachedSentinel->Next;
        while (attached != m_AttachedSentinel)
        {
            AttachedNode* next = attached->Next;
            attached->Prev->Next = attached->Next;
            attached->Next->Prev = attached->Prev;
            free(attached);
            --m_AttachedCount;
            attached = next;
        }
    }
    DestroyAllArchetypes();
    if ((m_CapsFlags & SOUND_FLAG_EAX) != 0)
        // As in the original, vol and damp are swapped when the saved EAX state is restored.
        SetEaxPreview((int)m_SavedEaxEnv, *reinterpret_cast<float*>(&m_SavedEaxDamp),
                      *reinterpret_cast<float*>(&m_SavedEaxDecay), *reinterpret_cast<float*>(&m_SavedEaxVol));
    if (m_Primary != nullptr)
    {
        m_Primary->Release();
        m_Primary = nullptr;
    }
    if (m_Listener != nullptr)
    {
        m_Listener->Release();
        m_Listener = nullptr;
    }
    if (m_DirectSound != nullptr)
    {
        m_DirectSound->Release();
        m_DirectSound = nullptr;
    }
    if (m_CoInitialized != 0)
        CoUninitialize();
    m_CoInitialized = 0;
    return GR_OK;
}

// Retail: 0x06ee4a90
Genresult DACOM_API CSoundManager::GetDirectSound(IDirectSound** out)
{
    // No check on out.
    if (m_DirectSound == nullptr)
    {
        *out = nullptr;
        return GR_GENERIC;
    }
    *out = m_DirectSound;
    m_DirectSound->AddRef();
    return GR_OK;
}

unsigned long DACOM_API CSoundManager::GetTickCountSlot()
{
    return GetTickCount();
}

// Retail: 0x06ee4ad0
Genresult CSoundManager::GetDeviceSnapshot(void* out)
{
    // No memset. The caps copies are dwFree*, not dwMax*.
    unsigned char* bytes = static_cast<unsigned char*>(out);
    memcpy(bytes + 4, &m_CapsFlags, sizeof(m_CapsFlags));
    memcpy(bytes + 8, &m_MaxChannels, sizeof(m_MaxChannels));
    memcpy(bytes + 12, &m_FreeHw3DBuffers, sizeof(m_FreeHw3DBuffers));
    if (m_DirectSound == nullptr)
        return GR_OK;

    // Only dwSize is set before GetCaps, whose result is ignored.
    DSCAPS caps;
    caps.dwSize = 0x60;
    m_DirectSound->GetCaps(&caps);
    memcpy(bytes + 0x10, &caps.dwFreeHw3DAllBuffers, sizeof(caps.dwFreeHw3DAllBuffers));
    memcpy(bytes + 0x14, &caps.dwFreeHwMixingAllBuffers, sizeof(caps.dwFreeHwMixingAllBuffers));
    memcpy(bytes + 0x18, &m_DeviceGUID, sizeof(GUID));
    return GR_OK;
}

// Retail: 0x06ee4b50
Genresult DACOM_API CSoundManager::MixerTick(ISoundListenerPose* listenerPose)
{
    // Listener pose, prune detached instances, per attached key (active /
    // expired / start tick, pose and range cull, create into the pending list), splice, apply,
    // commit, play.
    unsigned char dirty = 0;
    m_CurrentTickMs = GetTickCount();
    if (listenerPose != nullptr)
        ApplyListenerFromSource(listenerPose);

    SoundInstanceNode* node = g_InstanceSentinel.Next;
    while (node != &g_InstanceSentinel)
    {
        SoundInstanceNode* next = node->Next;
        if (FindAttached(node->PlayKey) == nullptr)
        {
            EnterCriticalSection(&g_InstanceLock);
            UnlinkInstance(node);
            dirty = 1;
            LeaveCriticalSection(&g_InstanceLock);
        }
        node = next;
    }

    unsigned long created = 0;
    unsigned long attachedIndex = 0;
    {
        // The attached head always exists; the original does not test it.
        AttachedNode* attached = m_AttachedSentinel->Next;
        while (attached != m_AttachedSentinel)
        {
            ISoundSource* playKey = attached->PlayKey;
            unsigned char skip = 0;
            if (created >= m_MaxChannels)
                skip = 1;
            else if (playKey->IsActive() == 0)
                skip = 1;
            else if (OneShotAlreadyExpired(playKey) != 0)
                skip = 1;
            else if (m_CurrentTickMs < playKey->GetStartTick())
                skip = 1;

            if (skip != 0)
            {
                SoundInstanceNode* existing = FindInstanceByKey(playKey);
                if (existing != nullptr)
                {
                    // The notice is emitted inside the lock.
                    EnterCriticalSection(&g_InstanceLock);
                    UnlinkInstance(existing);
                    dirty = 1;
                    if (created >= m_MaxChannels)
                        NoticeArch(0x980,
                                   "Had to stop instance of arch %d because max channels was exceeded.\n",
                                   playKey);
                    else
                        NoticeArch(0x97C,
                                   "Had to stop instance of arch %d because it is no longer playing.\n",
                                   playKey);
                    LeaveCriticalSection(&g_InstanceLock);
                }
                else if (created >= m_MaxChannels)
                    NoticeArch(0x98C,
                               "Ignoring instance of arch %d because max channels was exceeded.\n",
                               playKey);
                else
                    NoticeArch(0x988,
                               "Ignoring instance of arch %d because it is no longer playing.\n",
                               playKey);
            }
            else
            {
                SoundInstanceNode* existing = FindInstanceByKey(playKey);
                if (existing != nullptr)
                {
                    // Equal, greater and NaN all cull.
                    RefreshInstancePose(existing);
                    if (playKey->Is3d() != 0 && (existing->DsCapsFlags & DSBCAPS_MUTE3DATMAXDISTANCE) != 0 &&
                        !(existing->DistSq < existing->MaxDistSq))
                    {
                        EnterCriticalSection(&g_InstanceLock);
                        UnlinkInstance(existing);
                        dirty = 1;
                        LeaveCriticalSection(&g_InstanceLock);
                    }
                    else
                    {
                        ++created;
                        existing->CapsFlags = attachedIndex;
                        if (MaybeMigrateHwSw(existing, attachedIndex) != 0)
                        {
                            existing->Buffer->Stop();
                            existing->StatusFlags &= ~INSTANCE_STARTED;
                        }
                    }
                }
                else if (MixerAllowCreate(playKey) != 0)
                {
                    // The MaybeMigrateHwSw result is unused here.
                    SoundInstanceNode* createdNode = CreateInstanceFromKey(playKey);
                    if (createdNode != nullptr)
                    {
                        ++created;
                        createdNode->CapsFlags = attachedIndex;
                        MaybeMigrateHwSw(createdNode, attachedIndex);
                        LinkPendingInstance(createdNode);
                    }
                }
            }
            ++attachedIndex;
            attached = attached->Next;
        }
    }

    // Dirty is set before the re-check under the lock.
    if (m_InstanceEmbeddedCount != 0)
    {
        EnterCriticalSection(&g_InstanceLock);
        dirty = 1;
        if (m_InstanceEmbeddedCount != 0)
            SplicePendingInstances();
        LeaveCriticalSection(&g_InstanceLock);
    }

    node = g_InstanceSentinel.Next;
    while (node != &g_InstanceSentinel)
    {
        MixerApplyInstance(node);
        node = node->Next;
    }

    if (m_Listener != nullptr)
        m_Listener->CommitDeferredSettings();

    // Play pass. IsLooping is asked before MixerSetStartOffset; no null checks on the key or the
    // buffer.
    node = g_InstanceSentinel.Next;
    while (node != &g_InstanceSentinel)
    {
        SoundInstanceNode* next = node->Next;
        const unsigned char looping = node->PlayKey->IsLooping();
        const DWORD playFlags = looping != 0 ? DSBPLAY_LOOPING : 0;
        if (MixerSetStartOffset(node) == 0)
        {
            node = next;
            continue;
        }
        if (playFlags != 0 && (node->DsCapsFlags & DSBCAPS_CTRLPOSITIONNOTIFY) != 0)
            SetupInstanceNotify(node);
        unsigned long locFlags = 0;
        if ((node->DsCapsFlags & DSBCAPS_LOCDEFER) != 0)
        {
            if ((node->StatusFlags & INSTANCE_WANT_HARDWARE) != 0)
                locFlags = DSBPLAY_LOCHARDWARE;
            else
                locFlags = DSBPLAY_LOCSOFTWARE;
        }
        HRESULT hr = node->Buffer->Play(0, 0, playFlags | locFlags);
        if (hr < 0)
        {
            char line[0x2000];
            if (hr == (HRESULT)0x88780096)
                Fdump(FDUMP_ERROR, 0xA17, "Sound buffer was lost!");
            if (locFlags == DSBPLAY_LOCHARDWARE)
            {
                if (g_DisplayExtraDebug != 0)
                    Fdump(FDUMP_NOTICE, 0xA2C,
                          FormatFdumpText(
                              line, "Trying to restart instance of arch %d in SW because HW not available.\n",
                              node->PlayKey->GetArchID()));
                // A successful retry is therefore not marked HW below.
                locFlags = DSBPLAY_LOCSOFTWARE;
                hr = node->Buffer->Play(0, 0, playFlags | locFlags);
                if (hr >= 0)
                {
                    node->StatusFlags = (node->StatusFlags & ~INSTANCE_HARDWARE) | locFlags;
                    if (g_DisplayExtraDebug != 0)
                        Fdump(FDUMP_NOTICE, 0xA3D, "SUCCEEDED!\n");
                }
                else if (g_DisplayExtraDebug != 0)
                    Fdump(FDUMP_NOTICE, 0xA43, "FAILED!\n");
            }
            else
            {
                if (g_DisplayExtraDebug != 0)
                    Fdump(FDUMP_NOTICE, 0xA4D,
                          FormatFdumpText(
                              line, "Trying to restart instance of arch %d in for some unknown reason.\n",
                              node->PlayKey->GetArchID()));
                hr = node->Buffer->Play(0, 0, playFlags);
                if (hr >= 0)
                {
                    node->StatusFlags = (node->StatusFlags & ~INSTANCE_HARDWARE) | INSTANCE_SOFTWARE;
                    if (g_DisplayExtraDebug != 0)
                        Fdump(FDUMP_NOTICE, 0xA5D, "SUCCEEDED!\n");
                }
                else if (g_DisplayExtraDebug != 0)
                    Fdump(FDUMP_NOTICE, 0xA62, "FAILED!\n");
            }
        }
        if (hr >= 0)
        {
            node->StatusFlags |= INSTANCE_STARTED;
            if (locFlags == DSBPLAY_LOCHARDWARE)
                node->StatusFlags |= INSTANCE_HARDWARE;
        }
        node = next;
    }

    if (dirty != 0)
        SetEvent(g_MixerEvent);

    return GR_OK;
}

Genresult DACOM_API CSoundManager::StopInstanceBuffer(ISoundSource* playKey)
{
    SoundInstanceNode* node = FindInstanceByKey(playKey);
    if (node == nullptr || node->Buffer == nullptr)
        return GR_OK;
    node->Buffer->Stop();
    return GR_OK;
}

// Retail: 0x06ee6f70
Genresult DACOM_API CSoundManager::PlayInstanceBuffer(ISoundSource* playKey)
{
    SoundInstanceNode* node = FindInstanceByKey(playKey);
    if (node == nullptr || node->Buffer == nullptr)
        return GR_OK;
    const unsigned char looping = playKey->IsLooping();
    const DWORD playFlags = looping != 0 ? DSBPLAY_LOOPING : 0;
    node->Buffer->Play(0, 0, playFlags);
    return GR_OK;
}

// Retail: 0x06ee5530
Genresult DACOM_API CSoundManager::GetArchetypeFormat(void* id, void* out)
{
    // A hit returns Release's result.
    CSoundArchetype* archetype = LookupArchetype((int)reinterpret_cast<intptr_t>(id));
    if (archetype == nullptr)
        return GR_OK;
    archetype->GetFormat(out);
    return (Genresult)archetype->Release();
}

// Retail: 0x06ee5570
Genresult DACOM_API CSoundManager::GetArchetypeSamples(void* id, void* out)
{
    // A miss returns 0 without an FDUMP.
    CSoundArchetype* archetype = LookupArchetype((int)reinterpret_cast<intptr_t>(id));
    if (archetype == nullptr)
        return GR_OK;
    const Genresult result = archetype->GetSamples(out);
    archetype->Release();
    return result;
}

unsigned long DACOM_API CSoundManager::GetArchetypeFrames(void* id)
{
    CSoundArchetype* archetype = LookupArchetype((int)reinterpret_cast<intptr_t>(id));
    if (archetype == nullptr)
        return 0;
    const unsigned long frames = archetype->GetNumFrames();
    archetype->Release();
    return frames;
}

// Retail: 0x06ee55f0
float DACOM_API CSoundManager::GetArchetypeGain(void* id)
{
    // The original reads the gain after Release; here it is read before.
    CSoundArchetype* archetype = LookupArchetype((int)reinterpret_cast<intptr_t>(id));
    if (archetype == nullptr)
        return 0.0f;
    const float value = archetype->GetGain();
    archetype->Release();
    return value;
}

// Retail: 0x06ee5630
unsigned long DACOM_API CSoundManager::GetArchetypeChannels(void* id)
{
    CSoundArchetype* archetype = LookupArchetype((int)reinterpret_cast<intptr_t>(id));
    if (archetype == nullptr)
        return 0;
    const unsigned long count = archetype->GetChannelCount();
    archetype->Release();
    return count;
}

// Retail: 0x06ee5670
Genresult DACOM_API CSoundManager::SetArchetypeSamples(void* /*A*/, void* /*B*/, void* /*C*/)
{
    // Not supported in the original; no lookup.
    Fdump(FDUMP_ERROR, 0xAF5, "SoundManager: set_samples() not supported.");
    return GR_OK;
}

// Retail: 0x06ee56a0
unsigned long DACOM_API CSoundManager::GetArchetypeReady(void* id)
{
    CSoundArchetype* archetype = LookupArchetype((int)reinterpret_cast<intptr_t>(id));
    if (archetype == nullptr)
        return 0;
    const unsigned long ready = archetype->IsReady();
    archetype->Release();
    return ready;
}

// Retail: 0x06ee3620
Genresult DACOM_API CSoundManager::GetInstanceStatus(int index, void* out)
{
    // out receives the play key, StatusFlags and DsCapsFlags. No null check on out.
    if (index < 0 || (unsigned long)index >= g_InstanceCount)
        return GR_GENERIC;
    SoundInstanceNode* node = g_InstanceSentinel.Next;
    int remain = index;
    while (remain != 0)
    {
        --remain;
        node = node->Next;
    }
    unsigned long* dwords = static_cast<unsigned long*>(out);
    dwords[0] = reinterpret_cast<unsigned long>(node->PlayKey);
    dwords[1] = node->StatusFlags;
    dwords[2] = node->DsCapsFlags;
    return GR_OK;
}

// Retail: 0x06ee71f0
BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID /*Reserved*/)
{
    if (reason != DLL_PROCESS_ATTACH)
        return TRUE;

    DisableThreadLibraryCalls(instance);
    // DACOM_Acquire is called once for the null test and again for the RegisterComponent call.
    if (DACOM_Acquire() == nullptr)
    {
        Fdump(FDUMP_WARNING, 0x10B4, "SoundManager: DllMain: unable to get DACOM!\n");
        return TRUE;
    }
    CSoundManagerFactory* factory = new (std::nothrow) CSoundManagerFactory();
    if (factory == nullptr)
    {
        Fdump(FDUMP_WARNING, 0x10C0, "SoundManager: DllMain: unable to create component factory!\n");
        return TRUE;
    }
    const Genresult result =
        DACOM_Acquire()->RegisterComponent(factory, g_ComponentName,
                                           reinterpret_cast<void*>(REGISTER_PRIORITY));
    if (result != GR_OK)
        Fdump(FDUMP_WARNING, 0x10BA, "SoundManager: DllMain: unable to register component!\n");
    factory->Release();
    return TRUE;
}
