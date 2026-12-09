// The client's sound engine: the [Sound] archetype table, the heap of live sound sources, the
// per-frame mixer with its ducking fades, and the engine-thruster sound.
//
// The declarations and their descriptions are in ClientSoundArch.h; the archetype interface is
// in ISound.h and the audio settings it reads are in SoundConfig.h.
//
// Retail: freelancer.exe, Client\cmn\SoundArch.cpp, Sound.cpp and Sound.h.

#include "ClientSoundArch.h"
#include "Port/BitCast.h"
#include "Port/TextOrEmpty.h"
#include "Port/Vc6Sort.h"

#include "Core/PerfOptions.h"

#include "Space/Effects/ClientEquipFX.h"
#include "Common/Heap.h"
#include "Space/Objects/EquippedObj.h"
#include "Common/Equip.h"
#include "Common/Object.h"
#include "Common/Csys.h"
#include "Common/Constants.h"
#include "Space/PlayerSpawn.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "DACOM/DACOM.h"
#include "ReadFile/ReadFile.h"
#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "SoundManager/SoundManager.h"
#include "SoundConfig.h"
#include "SoundStreamer/SoundStreamer.h"
#include "X86Math/X86Math.h"
#include "Common/CmnMisc.h"
#include "Core/GameOptions.h"
#include "ISound.h"

#include <cstdint>
#include <float.h>
#include <math.h>
#include <stddef.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <io.h>
#include <map>
#include <new>
#include <utility>
#include <windows.h>
#include <wrl/client.h>

// Types and helpers local to this file.
namespace
{
    // The source file name the SoundArch.cpp FDUMP messages report.
    char const g_SoundArchCpp[] = "E:\\FL\\Scratch\\Source\\Client\\cmn\\SoundArch.cpp";
    static const float DEFAULT_RANGE_MIN = 50.f;
    static const float DEFAULT_RANGE_MAX = 300.f;
    static const unsigned DEFAULT_FLAGS = 0x10000000;

    // CClientSoundArch::Flags. The low word holds the attenuation byte (dB, signed) and the
    // random pitch range byte; bits 16..19 the source type (SoundSourceType), 20 / 21 the
    // "persistent" key (space / gameflow).
    enum SoundArchFlag : unsigned
    {
        SOUND_ARCH_PERSIST_SPACE = 0x100000,     // persistent = space
        SOUND_ARCH_PERSIST_GAMEFLOW = 0x200000,  // persistent = gameflow
        SOUND_ARCH_PITCH_BENDABLE = 0x1000000,   // IsPitchBendable, ini key pitch_bendable
        SOUND_ARCH_RANDOM_PITCH = 0x2000000,     // GetRandomPitch answers a pitch, set by crv_pitch
        SOUND_ARCH_STREAMER = 0x4000000,        // IsStreamer, ini key streamer
        SOUND_ARCH2D = 0x8000000,              // Is2d, ini key is_2d
        SOUND_ARCH_LOD_RESOLVED = 0x20000000     // ResolveLOD has run
    };

    // A [Sound] archetype. GetSmArchID, Acquire, Release, GetUseCount and GetRandomPitch ask
    // GetLinked for the lod link and, when it is another archetype, hand the call on to that
    // archetype.
    struct CClientSoundArch : Archetype::ISound
    {
        CClientSoundArch();

        int GetSmArchID() override;
        char const* GetFileName() override;
        unsigned GetSourceType() override;
        unsigned char Acquire() override;
        int Release() override;
        int GetUseCount() override;
        int GetAttenuation() override;
        float GetRangeMin() override;
        float GetRangeMax() override;
        unsigned char IsStreamer() override;
        unsigned char Is2d() override;
        float GetRandomPitch() override;
        Archetype::ISound* GetLinked() override;
        unsigned char IsPitchBendable() override;
        // Retail: 0x004b5010
        int GetPriority() override { return 0; }

        void ResolveLOD(int lod);
        bool Redefine(CClientSoundArch* src, bool force);
        bool ParseValue(INIReader& reader);
        static CClientSoundArch* Register(CClientSoundArch* arch, bool force);

        unsigned GetNicknameID() const { return m_NicknameID; }
        char* GetFile() const { return m_File; }
        // The stored range ends (the non-virtual reads of m_RangeMin / m_RangeMax).
        float GetStoredRangeMin() const { return m_RangeMin; }
        float GetStoredRangeMax() const { return m_RangeMax; }

        // Both range ends -1.0 (no range), the far end first.
        void ResetRange()
        {
            m_RangeMax = -1.0f;
            m_RangeMin = -1.0f;
        }

        // The nickname's id and the text kept beside it (truncated to 63 characters).
        void SetNickname(char const* nick)
        {
            m_NicknameID = CreateID(nick);
            strncpy(m_Nickname, nick, sizeof(m_Nickname) - 1);
            m_Nickname[sizeof(m_Nickname) - 1] = '\0';
        }

    private:
        // The field copy of both arms of Redefine.
        void CopyFields(CClientSoundArch* src);
        // The `type =` table walk of ParseValue.
        bool ParseType(char const* value);

        struct LayoutCheck;

        unsigned m_NicknameID;
        char* m_File;
        int m_SmArchID;
        float m_RangeMin;
        float m_RangeMax;
    public:
        unsigned Flags;
    private:
        unsigned m_LOD[2];
        CClientSoundArch* m_Linked;
        unsigned short m_UnlinkedUseCount; // +0x28 uses counted while the lod link resolves to NONE
        unsigned short m_UseCount;
        unsigned m_RefCount;
        char m_Nickname[64];
    };

    struct CClientSoundArch::LayoutCheck
    {
        static_assert(offsetof(CClientSoundArch, m_NicknameID) == 4, "id @ +4");
        static_assert(offsetof(CClientSoundArch, m_File) == 8, "file @ +8");
        static_assert(offsetof(CClientSoundArch, m_SmArchID) == 0xC, "sm @ +0xC");
        static_assert(offsetof(CClientSoundArch, m_RangeMin) == 0x10, "range @ +0x10");
        static_assert(offsetof(CClientSoundArch, Flags) == 0x18, "flags @ +0x18");
        static_assert(offsetof(CClientSoundArch, m_LOD) == 0x1C, "lod @ +0x1C");
        static_assert(offsetof(CClientSoundArch, m_Linked) == 0x24, "linked @ +0x24");
        static_assert(offsetof(CClientSoundArch, m_UseCount) == 0x2A, "use @ +0x2A");
    };

    struct CSoundSource;

    // One node of the playing-source list: {next, prev, value}. A playing source keeps its own
    // node, which is how IsActive answers and how Stop unlinks in O(1).
    struct PlayingSourceNode
    {
        PlayingSourceNode* Next;
        PlayingSourceNode* Prev;
        CSoundSource* Value;
    };

    // Every started source, in a circular doubly linked list around a head node.
    struct PlayingSourceList
    {
        // Walks the nodes from the head's next on; operator* is the node's source. A walk whose
        // body can stop the current source steps past its node before the call.
        class Iterator
        {
        public:
            explicit Iterator(PlayingSourceNode* node) : m_Node(node) {}

            CSoundSource* operator*() const { return m_Node->Value; }
            Iterator& operator++()
            {
                m_Node = m_Node->Next;
                return *this;
            }
            Iterator& operator--()
            {
                m_Node = m_Node->Prev;
                return *this;
            }
            bool operator!=(Iterator other) const { return m_Node != other.m_Node; }

        private:
            PlayingSourceNode* m_Node;
        };

        PlayingSourceList();
        ~PlayingSourceList();

        // The first node (the head's next) and the head itself; each call reads the head.
        Iterator begin() const { return Iterator(m_Head->Next); }
        Iterator end() const { return Iterator(m_Head); }

        PlayingSourceNode* PushBack(CSoundSource* source);
        void Erase(PlayingSourceNode* node);

    private:
        PlayingSourceNode* m_Head;
        unsigned m_Size;
    };

    // CSoundSource::Flags.
    enum SoundSourceFlag : unsigned char
    {
        SOURCE_LOOP = 0x01,
        SOURCE_COCKPIT = 0x02,       // belongs to the cockpit / interior mix
        SOURCE_PLAYED = 0x04,        // played through the g_SoundManager (an archetype reference held)
        SOURCE_STARTED = 0x08,
        SOURCE_TICK_LATCHED = 0x10    // m_StartTick holds a tick count, not an offset
    };

    // A sound source: one playing instance of an archetype. CStreamedSource and CSpatialSource
    // derive from it below. Its size matters: it picks the Heap pool the block comes from and
    // goes back to (SoundSourceAlloc / SoundSourceFree).
    struct CSoundSource : ISoundSource
    {
        // oldFlags is the flag byte the allocation already held: its top three bits are kept,
        // as in the original, and the pools do not clear memory.
        CSoundSource(unsigned char bit2, unsigned char oldFlags);

        // The ISoundSource interface, src/include/SoundManager/SoundManager.h.
        Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
        unsigned long DACOM_API AddRef() override;
        unsigned long DACOM_API Release() override;

        unsigned long DACOM_API MarkStarted() override;
        unsigned long DACOM_API GetStartTick() override;
        unsigned char DACOM_API IsActive() override;
        unsigned char DACOM_API Is3d() override;
        unsigned char DACOM_API IsLooping() override;
        int DACOM_API GetArchID() override;
        Genresult DACOM_API GetAttenuation(float* out) override;
        Genresult DACOM_API GetPitch(float* out) override;
        Genresult DACOM_API GetPan(long* out) override;
        // GetPosition and the cone and velocity getters are the 3D block: plain and streamed
        // sources answer them as unsupported. CSpatialSource overrides all five below.
        Genresult DACOM_API GetPosition(Vector* out) override;
        Genresult DACOM_API GetMinDistance(float* out) override;
        Genresult DACOM_API GetMaxDistance(float* out) override;
        Genresult DACOM_API GetConeAngles(unsigned long* inside,
                                          unsigned long* outside) override;
        Genresult DACOM_API GetConeOrientation(Vector* out) override;
        Genresult DACOM_API GetConeOutsideVolume(float* out) override;
        Genresult DACOM_API GetVelocity(Vector* out) override;
        Genresult DACOM_API GetEaxEnvironment(unsigned long* out) override;
        Genresult DACOM_API GetSoundMode(unsigned long* out) override;
        Genresult DACOM_API GetApplyMode(unsigned long* out) override;

        unsigned char __thiscall Start(void* arch, int extra) override;
        unsigned char __thiscall AltStart(void* arch) override;
        void __thiscall Stop() override;
        void __thiscall SetStartOffset(int offset) override;

        void __thiscall Pause() override;
        void __thiscall Resume() override;
        unsigned long __thiscall IsPaused() override { return m_PauseTick != 0 ? 1u : 0u; }
        unsigned char __thiscall IsFinished() override;
        unsigned long __thiscall GetDurationMs() override;
        void __thiscall ComputeMixerScore(const Vector* listener) override;
        void __thiscall SetAttenuation(float attenuation) override;
        void __thiscall SetPan(float newPan) override;
        void __thiscall SetLooping(unsigned char looping) override
        {
            Flags = (unsigned char)((Flags & ~SOURCE_LOOP) | (looping & 1u));
        }
        // SetPosition, SetVelocity and SetPose do nothing here; only CSpatialSource has
        // bodies.
        unsigned long __thiscall SetPosition(void* /*Arg*/) override { return 0; }
        void __thiscall SetVelocity(const Vector* /*Velocity*/) override {}
        void __thiscall SetPose(int /*AttachHandle*/, const Transform* /*Transform*/) override {}
        void __thiscall SetPitch(float newPitch) override;
        // Not attached.
        // Retail: 0x00450870
        int __thiscall GetAttachHandle() override { return -1; }

        // Retail: 0x0044fd00
        unsigned char __thiscall IsFadedOut() override { return 0; }
        // A source that still plays is stopped, then the live count drops by one.
        ~CSoundSource() override;
        // ComputeMixerScore with the listener, then the negation of IsFinished. The time step
        // is not read.
        // Retail: 0x00429690
        unsigned char __thiscall Update(const Vector* listener, float /*DeltaSeconds*/) override
        {
            ComputeMixerScore(listener);
            return IsFinished() == 0 ? 1u : 0u;
        }

        // The stop path once the source is known to be playing, shared by Stop, the
        // destructor and CStreamedSource::Stop.
        void StopLinked();

        // The block goes back to the pool of its size (0x30, 0x40, 0x64), any other size to
        // free(), matching SoundSourceAlloc.
        static void operator delete(void* block, size_t size);

        // m_Pitch without SetPitch's clamp.
        void StorePitch(float value) { m_Pitch = value; }
        Archetype::ISound* GetArch() const { return m_Arch; }
        // The play key's attenuation copied as bits.
        void SetAttenuationDBBits(float const& bits) { BitCopy(m_AttenuationDB, bits); }
        float GetMixerScale() const { return m_MixerScale; }

        int Type;                     // SoundSourceType, the mixer's volume category

    protected:
        int m_PauseTick;                // 0 = running; Pause stores the tick, Resume clears it
    public:
        unsigned char Flags;          // SoundSourceFlag bits

    private:
        float m_Pitch;
        int m_StartTick;
        Archetype::ISound* m_Arch;      // a CClientSoundArch or CVoiceMsg, used only through Archetype::ISound

    protected:
        float m_AttenuationDB;          // the per-source dB (the play key's, SetAttenuation)
        float m_Pan;

    private:
        int m_RefCount;
        float m_MixerScale;             // the mixer score ComputeMixerScore writes
        PlayingSourceNode* m_ListNode; // this source's node in g_PlayingSources, null when idle
    };

    // The archetype registry, ordered by nickname id. The original holds each archetype by
    // value inside its set node; here it is on the heap under the same key. Entries are only
    // ever removed at shutdown, so the addresses are equally stable, and the in-order walks see
    // the same ascending-id order.
    std::map<unsigned, CClientSoundArch*> g_SoundArchs;

    // --- Sound.cpp: the source family ---

    // Every started source, in start order (Start pushes at the back). Declared before the
    // three pools so it is built first, as in the original.
    PlayingSourceList g_PlayingSources;

    // The three Heap pools of the sources, one per element size. SoundSourceAlloc /
    // SoundSourceFree pick by size; StopAllClientSounds shrinks all three.
    Heap g_SourceHeap(0x30, -1);   // CSoundSource
    Heap g_Source3DHeap(0x64, -1); // CSpatialSource
    Heap g_StreamedHeap(0x40, -1); // CStreamedSource

    // Live CSoundSource count (constructor up, destructor down; StopAllClientSounds warns if
    // not 0).
    int g_AliveSoundSourceCount = 0;

    // The object the mixer reads the listener velocity from (GetVelocity).
    ICamera* g_SoundListenerObject = nullptr;

    // A stream handle of IStreamer2::CreateStream counts only when it is neither 0 nor -1.
    bool IsStreamHandle(void* handle)
    {
        return handle != nullptr && handle != reinterpret_cast<void*>((intptr_t)(-1));
    }

    // A source that plays through IStreamer2 instead of a g_SoundManager buffer.
    struct CStreamedSource : CSoundSource
    {
        explicit CStreamedSource(unsigned char oldFlags);

        unsigned char __thiscall Start(void* arch, int extra) override;
        unsigned char __thiscall AltStart(void* arch) override;
        void __thiscall Stop() override;
        void __thiscall SetStartOffset(int offset) override;
        void __thiscall Pause() override;
        void __thiscall Resume() override;
        unsigned char __thiscall IsFinished() override;
        void __thiscall SetAttenuation(float attenuation) override;
        void __thiscall SetPan(float newPan) override;
        void __thiscall SetLooping(unsigned char looping) override;
        unsigned char __thiscall IsFadedOut() override;
        unsigned char __thiscall Update(const Vector* listener, float deltaSeconds) override;

        // The stream's volume from the dB terms.
        void ApplyVolume();
        // Start arch on the open stream at offset.
        unsigned char Restart(Archetype::ISound* arch, int offset);

        void SetFadeTargetDB(float value) { m_FadeTargetDB = value; }
        void SetFadeTime(float value) { m_FadeTime = value; }
        // A fade to targetDB over time seconds.
        void SetFade(float targetDB, float time)
        {
            m_FadeTargetDB = targetDB;
            m_FadeTime = time;
        }
        // The background slot lets go of the source: a fade to targetDB over time seconds,
        // marked as fading out.
        void BeginFadeOut(float targetDB, float time)
        {
            m_FadeTargetDB = targetDB;
            m_FadeTime = time;
            m_FadeOut = 1;
        }

    private:
        void* m_StreamHandle;     // IStreamer2 handle (0 / -1 = none)
        float m_FadeTargetDB;     // the dB the fade runs to
        float m_FadeTime;         // seconds left of the fade, -1 = no fade
        unsigned char m_FadeOut; // set when the background slot let go of this source
    };

    // The background music and ambience. WriteBackgroundSource stores its play handle here.
    CStreamedSource* g_BackgroundMusic = nullptr;
    CStreamedSource* g_BackgroundAmbient = nullptr;

    // A positioned source; it may be attached to an engine instance.
    struct CSpatialSource : CSoundSource
    {
        explicit CSpatialSource(unsigned char oldFlags);

        unsigned char DACOM_API Is3d() override { return 1; }

        // The 3D getters CSoundSource answers as unsupported.
        Genresult DACOM_API GetPosition(Vector* out) override;
        Genresult DACOM_API GetConeAngles(unsigned long* inside,
                                          unsigned long* outside) override;
        Genresult DACOM_API GetConeOrientation(Vector* out) override;
        Genresult DACOM_API GetConeOutsideVolume(float* out) override;
        Genresult DACOM_API GetVelocity(Vector* out) override;
        // The world position setter (see the body).
        unsigned long __thiscall SetPosition(void* arg) override;
        void __thiscall SetVelocity(const Vector* velocity) override;
        void __thiscall SetPose(int attachHandle, const Transform* pose) override;
        // Retail: 0x00428810
        int __thiscall GetAttachHandle() override { return m_Source3DID; }

        // Retail: 0x0042a020
        unsigned char __thiscall Update(const Vector* listener, float deltaSeconds) override
        {
            if (m_Source3DID != -1)
            {
                float* const position = m_Spatial;
                // Only the Z product is rounded to float before adding the old position.
                const float zStep = deltaSeconds * position[8];
                const float x = deltaSeconds * position[6] + position[0];
                const float y = deltaSeconds * position[7] + position[1];
                const float z = zStep + position[2];
                m_Spatial[0] = x;
                m_Spatial[1] = y;
                m_Spatial[2] = z;
            }
            ComputeMixerScore(listener);
            return IsFinished() == 0 ? 1u : 0u;
        }

        // The cone gate the cone getters open with.
        bool HasCone() const;

        // The cone's inner and outer angles (m_Spatial [9] and [10]).
        void SetConeAngles(float innerAngle, float outerAngle)
        {
            m_Spatial[9] = innerAngle;
            m_Spatial[10] = outerAngle;
        }
        // The cone's outside volume (m_Spatial [11]).
        void SetConeOutsideVolume(float volume) { m_Spatial[11] = volume; }

    private:
        // Position [0..2], cone direction [3..5] (1.0 at [5]), velocity [6..8], cone inner [9],
        // outer [10] (360), outside volume [11].
        float m_Spatial[12];
        int m_Source3DID;    // attached engine instance, -1 = free
    };

    // --- Sound.cpp globals ---

    // Master volume per source category, in dB. They start at 0 dB (unity), as in the
    // original, and only the audio_* user options write them.
    float g_AudioVoiceDB = 0.f;     // audio_voice
    float g_AudioInterfaceDB = 0.f; // audio_interface
    float g_AudioSfxDB = 0.f;       // audio_sfx
    float g_AudioAmbientDB = 0.f;   // audio_ambient
    float g_AudioMusicDB = 0.f;     // audio_music

    // The current sound level of detail, written by the `sound_level_of_detail` option
    // (SetClientSoundLOD). 0 = "no lod", the start value.
    int g_SoundLOD = 0;
    // CreateID("NONE"): a lod slot naming NONE resolves to no archetype. Set at load time; only
    // ResolveLOD reads it.
    unsigned const SOUND_NONE_ID = CreateID("NONE");

    // TickClientSoundMixer's state.
    float g_DuckTargetDB = 0.f;
    float g_DuckCurrentDB = 0.f;
    int g_DuckRefCount = 0;
    float g_DuckTimer = -1.f;
    Vector g_MixerListener = {0.f, 0.f, 0.f};
    static const unsigned MIXER_MAX_ENTRIES = 0x80;
    CSoundSource* g_MixerRanked[MIXER_MAX_ENTRIES] = {};
    unsigned g_MixerRankedCount = 0;

    // The "no value" answer of the ISoundSource getters.
    static const Genresult GR_NO_VALUE = (Genresult)0xfffffff9;
    // The mixer score of a source that is not ranked.
    static const float MIXER_NO_SCORE = FLT_MAX;
    // The silence floor every dB path clamps to.
    static const float SILENCE_DB = -96.f;

    void ReleaseComponent(void* component);

    // The source file names the Sound.cpp and Sound.h FDUMP messages report.
    char const g_SoundCpp[] = "E:\\FL\\Scratch\\Source\\Client\\cmn\\Sound.cpp";
    char const g_SoundH[] = "E:\\FL\\Scratch\\Source\\Client\\cmn\\Sound.h";

    // The field defaults of a fresh archetype.
    // Retail: 0x0042b7b0
    CClientSoundArch::CClientSoundArch()
        : m_NicknameID(0), m_File(nullptr), m_SmArchID(-1), m_RangeMin(DEFAULT_RANGE_MIN),
          m_RangeMax(DEFAULT_RANGE_MAX), Flags(DEFAULT_FLAGS), m_Linked(nullptr), m_UnlinkedUseCount(0),
          m_UseCount(0), m_RefCount(1)
    {
        m_LOD[0] = 0;
        m_LOD[1] = 0;
        m_Nickname[0] = '\0';
    }

    // Retail: 0x0042bee0
    int CClientSoundArch::GetSmArchID()
    {
        if (GetLinked() == this)
            return m_SmArchID;
        if (m_Linked != nullptr)
            return m_Linked->GetSmArchID();
        return -1;
    }

    // Retail: 0x0042adc0
    char const* CClientSoundArch::GetFileName()
    {
        return m_File;
    }

    // Retail: 0x0042add0
    unsigned CClientSoundArch::GetSourceType()
    {
        return (Flags >> 16) & 0xf;
    }

    // The own count when GetLinked is this, the link's count when linked, else the signed
    // m_UnlinkedUseCount.
    // Retail: 0x0042b910
    int CClientSoundArch::GetUseCount()
    {
        if (GetLinked() == this)
            return (short)m_UseCount;
        if (m_Linked != nullptr)
            return m_Linked->GetUseCount();
        return (short)m_UnlinkedUseCount;
    }

    // A signed byte.
    // Retail: 0x0042ade0
    int CClientSoundArch::GetAttenuation()
    {
        return (signed char)(Flags & 0xff);
    }

    // Retail: 0x0042adf0
    float CClientSoundArch::GetRangeMin()
    {
        return m_RangeMin;
    }

    // Retail: 0x0042ae00
    float CClientSoundArch::GetRangeMax()
    {
        return m_RangeMax;
    }

    // Retail: 0x0042ae10
    unsigned char CClientSoundArch::IsStreamer()
    {
        return (unsigned char)((Flags >> 26) & 1);
    }

    // Retail: 0x0042ae20
    unsigned char CClientSoundArch::Is2d()
    {
        return (unsigned char)((Flags >> 27) & 1);
    }

    // A random pitch offset: with SOUND_ARCH_RANDOM_PITCH set and a positive pitch byte
    // (Flags >> 8) of N, rand() % (2N+1) - N. Lod-linked archetypes delegate to the linked
    // archetype.
    // Retail: 0x0042bf10
    float CClientSoundArch::GetRandomPitch()
    {
        // The pitch byte is signed, and so is the modulo.
        if (GetLinked() != this)
        {
            if (m_Linked == nullptr)
                return 0.f;
            return m_Linked->GetRandomPitch();
        }
        if ((Flags & SOUND_ARCH_RANDOM_PITCH) == 0)
            return 0.f;
        int const pitchRange = (signed char)((Flags >> 8) & 0xff);
        if (pitchRange <= 0)
            return 0.f;
        return (float)(rand() % (2 * pitchRange + 1) - pitchRange);
    }

    // Retail: 0x0042ae30
    unsigned char CClientSoundArch::IsPitchBendable()
    {
        return (unsigned char)((Flags >> 24) & 1);
    }

    // Extra attenuation from the current audio mode. SOURCE_COCKPIT marks a source of the
    // cockpit/interior mix.
    // Retail: 0x00429950
    float SourceModeDB(CSoundSource const* source, int mode)
    {
        if (mode == CLIENT_AUDIO_MODE_HUD && (source->Flags & SOURCE_COCKPIT) == 0)
            return GetClientCockpitAttenuation();
        if (mode == CLIENT_AUDIO_MODE_SPACE && (source->Flags & SOURCE_COCKPIT) != 0)
            return -1e10f;
        return 0.f;
    }

    // The category terms of a source's dB, shared by GetAttenuation and ApplyVolume. Type picks
    // the audio_* master volume; sfx / music / ambient / ducked voice add the ducking offset
    // g_DuckCurrentDB at x87 precision (double here), interface and plain voice do not. The
    // audio-mode term is 0, the cockpit attenuation or -1e10: HUD mode without SOURCE_COCKPIT /
    // space mode with it for sfx and ambient; space mode alone for interface, where it also
    // drops the master volume. Types past SOUND_SOURCE_VOICE_DUCKED contribute nothing.
    void SourceCategoryDB(CSoundSource const* source, double* outBase, double* outMode)
    {
        int const mode = GetClientAudioMode();
        double base = 0.0;
        double modeDB = 0.0;
        bool duck = false;
        switch (source->Type)
        {
        case SOUND_SOURCE_SFX:
            base = g_AudioSfxDB;
            modeDB = SourceModeDB(source, mode);
            duck = true;
            break;
        case SOUND_SOURCE_INTERFACE:
            if (mode == CLIENT_AUDIO_MODE_SPACE)
                modeDB = -1e10f;
            else
                base = g_AudioInterfaceDB;
            break;
        case SOUND_SOURCE_VOICE:
            base = g_AudioVoiceDB;
            break;
        case SOUND_SOURCE_MUSIC:
            base = g_AudioMusicDB;
            duck = true;
            break;
        case SOUND_SOURCE_AMBIENT:
            base = g_AudioAmbientDB;
            modeDB = SourceModeDB(source, mode);
            duck = true;
            break;
        case SOUND_SOURCE_VOICE_DUCKED:
            base = g_AudioVoiceDB;
            duck = true;
            break;
        default:
            break;
        }
        if (duck)
            base = base + (double)g_DuckCurrentDB;
        *outBase = base;
        *outMode = modeDB;
    }

    // The low dword of MSVCRT ftol's 64-bit truncation: a value outside the int64 range (NaN
    // included) is the integer indefinite 0x8000000000000000, whose low dword is 0.
    long FtolLow32(double value)
    {
        if (value >= -9223372036854775808.0 && value < 9223372036854775808.0)
            return (long)(long long)value;
        return 0;
    }

    // A source answers no interface query and writes nothing to the out pointer.
    // Retail: 0x0044fce0
    Genresult DACOM_API CSoundSource::QueryInterface(const char* /*Iid*/, void** /*Out*/)
    {
        return GR_NO_VALUE;
    }

    unsigned long DACOM_API CSoundSource::AddRef()
    {
        ++m_RefCount;
        return (unsigned long)m_RefCount;
    }

    // No floor; at exactly zero the source is deleted. The destructor of a still-playing source
    // releases the list's reference once more and so takes the count below zero; there is no
    // second destroy.
    // Retail: 0x00429c70
    unsigned long DACOM_API CSoundSource::Release()
    {
        --m_RefCount;
        int const remaining = m_RefCount;
        if (remaining == 0)
            delete this;
        return (unsigned long)remaining;
    }

    // MarkStarted, then the tick the sound started on (ISoundManager::OneShotAlreadyExpired
    // reads it).
    // Retail: 0x004298f0
    unsigned long DACOM_API CSoundSource::GetStartTick()
    {
        if ((Flags & SOURCE_TICK_LATCHED) == 0)
            MarkStarted();
        return (unsigned long)m_StartTick;
    }

    // The source has a node in g_PlayingSources.
    // Retail: 0x00429910
    unsigned char DACOM_API CSoundSource::IsActive()
    {
        return m_ListNode != nullptr ? 1u : 0u;
    }

    // Plain and streamed sources are not 3D; CSpatialSource overrides it.
    // Retail: 0x0053f330
    unsigned char DACOM_API CSoundSource::Is3d()
    {
        return 0;
    }

    unsigned char DACOM_API CSoundSource::IsLooping()
    {
        return (unsigned char)(Flags & 1);
    }

    // The archetype's GetSmArchID. No test of the archetype.
    // Retail: 0x00429940
    int DACOM_API CSoundSource::GetArchID()
    {
        return m_Arch->GetSmArchID();
    }

    // The volume the g_SoundManager applies to the instance, in dB. No archetype: *out = 0 and
    // GR_NO_VALUE. Summed on the x87; only "greater" clamps to 0.0 and only "less" to -96, so
    // NaN passes. No test of out.
    // Retail: 0x004299e0
    Genresult DACOM_API CSoundSource::GetAttenuation(float* out)
    {
        if (m_Arch == nullptr)
        {
            *out = 0.f;
            return GR_NO_VALUE;
        }

        double const archAndSource = (double)m_Arch->GetAttenuation() +
                                     (double)m_AttenuationDB;
        double base = 0.0;
        double modeDB = 0.0;
        SourceCategoryDB(this, &base, &modeDB);

        double const total = archAndSource + (base + modeDB);
        if (total > 0.0)
            *out = 0.f;
        else if (total < (double)SILENCE_DB)
            *out = SILENCE_DB;
        else
            *out = (float)total;
        return GR_OK;
    }

    // The random pitch latched at play time, but only for archetypes that declared themselves
    // pitch-bendable. Only an exact 0.0 is rejected (a NaN pitch is handed out). No test of out.
    // Retail: 0x00429b80
    Genresult DACOM_API CSoundSource::GetPitch(float* out)
    {
        if (m_Arch != nullptr && m_Arch->IsPitchBendable() != 0 && !(m_Pitch == 0.f))
        {
            *out = m_Pitch;
            return GR_OK;
        }
        *out = 0.f;
        return GR_NO_VALUE;
    }

    // Clamped to -96.0 .. 0.0; NaN passes.
    // Retail: 0x00429330
    void __thiscall CSoundSource::SetAttenuation(float attenuation)
    {
        if (attenuation < -96.f)
            attenuation = -96.f;
        else if (attenuation > 0.f)
            attenuation = 0.f;
        m_AttenuationDB = attenuation;
    }

    Genresult DACOM_API CSoundSource::GetPan(long* out)
    {
        // ftol's low dword of the 64-bit truncation; an invalid conversion has a zero low dword.
        *out = m_Pan >= -0x1p63f && m_Pan < 0x1p63f
            ? (long)(long long)m_Pan : 0;
        return GR_OK;
    }

    void __thiscall CSoundSource::SetPan(float newPan)
    {
        if (newPan < -10000.f)
            m_Pan = -10000.f;
        else if (newPan > 10000.f)
            m_Pan = 10000.f;
        else
            m_Pan = newPan;
    }

    // Unsupported in plain and streamed sources, like the cone and velocity getters below. The
    // mixer guards all five with Is3d(), so a flat source is never asked.
    // Retail: 0x00454190
    Genresult DACOM_API CSoundSource::GetPosition(Vector* /*Out*/)
    {
        return GR_NO_VALUE;
    }

    // Retail: 0x0044fce0
    Genresult DACOM_API CSoundSource::GetConeAngles(unsigned long* /*Inside*/,
                                                    unsigned long* /*Outside*/)
    {
        return GR_NO_VALUE;
    }

    // Retail: 0x00454190
    Genresult DACOM_API CSoundSource::GetConeOrientation(Vector* /*Out*/)
    {
        return GR_NO_VALUE;
    }

    // Retail: 0x00454190
    Genresult DACOM_API CSoundSource::GetConeOutsideVolume(float* /*Out*/)
    {
        return GR_NO_VALUE;
    }

    // Retail: 0x00454190
    Genresult DACOM_API CSoundSource::GetVelocity(Vector* /*Out*/)
    {
        return GR_NO_VALUE;
    }

    // The 3D math engine, acquired on first use; the CSpatialSource getters share it.
    CI3DMathEngine* g_SoundMathEngine = nullptr;

    CI3DMathEngine* AcquireSoundMathEngine()
    {
        if (g_SoundMathEngine == nullptr)
            g_SoundMathEngine = Acquire3DMathEngine();
        return g_SoundMathEngine;
    }

    // Attached: the local position through the instance transform into world space. Else
    // m_Spatial[0..2] as it is.
    // Retail: 0x00429d30
    Genresult DACOM_API CSpatialSource::GetPosition(Vector* out)
    {
        // No test of out, the engine, the transform or the math engine.
        if (m_Source3DID != -1)
        {
            const InstanceIndex instance = m_Source3DID;
            Transform const* const instXform =
                DALib::g_Engine->GetInstanceTransform(instance);
            CI3DMathEngine* const math = AcquireSoundMathEngine();
            Vector const local = {m_Spatial[0], m_Spatial[1], m_Spatial[2]};
            Vector world;
            math->TransformXform(world, *instXform, local);
            *out = world;
            return GR_OK;
        }
        *out = {m_Spatial[0], m_Spatial[1], m_Spatial[2]};
        return GR_OK;
    }

    // Set the world position. Attached: the inverse of the instance transform turns the point
    // into the instance's frame; unattached, the point is stored as it is. No null test on the
    // argument, the engine or the transform. The other source classes do nothing here.
    // Retail: 0x00429ca0
    unsigned long __thiscall CSpatialSource::SetPosition(void* arg)
    {
        Vector const* const worldPos = static_cast<Vector const*>(arg);
        if (m_Source3DID != -1)
        {
            const InstanceIndex instance = m_Source3DID;
            Transform const* const instXform =
                DALib::g_Engine->GetInstanceTransform(instance);
            Vector local;
            AcquireSoundMathEngine()->InverseTransform(local, *instXform, *worldPos);
            m_Spatial[0] = local.x;
            m_Spatial[1] = local.y;
            m_Spatial[2] = local.z;
            return 0;
        }
        m_Spatial[0] = worldPos->x;
        m_Spatial[1] = worldPos->y;
        m_Spatial[2] = worldPos->z;
        return 0;
    }

    Genresult DACOM_API CSoundSource::GetMinDistance(float* out)
    {
        if (m_Arch == nullptr)
            return GR_NO_VALUE;
        *out = m_Arch->GetRangeMin();
        return GR_OK;
    }

    Genresult DACOM_API CSoundSource::GetMaxDistance(float* out)
    {
        if (m_Arch == nullptr)
            return GR_NO_VALUE;
        float const scale = GetPerfOptionSlot(PERF_SLOT_SOUND_MAX_DIST_SCALE);
        *out = m_Arch->GetRangeMax() * scale;
        return GR_OK;
    }

    // ftol() truncates toward zero.
    int Ftol(float value)
    {
        return (int)value;
    }

    // A cone is "set" when inner > 0 or outer < 360.0f, both ordered compares (a NaN fails its
    // test).
    bool CSpatialSource::HasCone() const
    {
        return m_Spatial[9] > 0.f || m_Spatial[10] < 360.f;
    }

    // Both angles truncated into ints. No test of the out pointers.
    // Retail: 0x00429ec0
    Genresult DACOM_API CSpatialSource::GetConeAngles(unsigned long* inside,
                                                      unsigned long* outside)
    {
        if (!HasCone())
            return GR_NO_VALUE;
        *inside = (unsigned long)Ftol(m_Spatial[9]);
        *outside = (unsigned long)Ftol(m_Spatial[10]);
        return GR_OK;
    }

    // The cone gate first; then unattached: m_Spatial[3..5] as it is, else rotated by the
    // instance orientation.
    // Retail: 0x00429f60
    Genresult DACOM_API CSpatialSource::GetConeOrientation(Vector* out)
    {
        // No test of out, the engine, the orientation or the math engine.
        if (!HasCone())
            return GR_NO_VALUE;
        if (m_Source3DID != -1)
        {
            const InstanceIndex instance = m_Source3DID;
            Matrix const* const orient =
                DALib::g_Engine->GetInstanceOrientation(instance);
            CI3DMathEngine* const math = AcquireSoundMathEngine();
            Vector const local = {m_Spatial[3], m_Spatial[4], m_Spatial[5]};
            Vector world;
            math->TransformMatrix(world, *orient, local);
            *out = world;
            return GR_OK;
        }
        *out = {m_Spatial[3], m_Spatial[4], m_Spatial[5]};
        return GR_OK;
    }

    // The cone gate, then m_Spatial[11] to *out; no test of out.
    // Retail: 0x00429f20
    Genresult DACOM_API CSpatialSource::GetConeOutsideVolume(float* out)
    {
        if (!HasCone())
            return GR_NO_VALUE;
        *out = m_Spatial[11];
        return GR_OK;
    }

    // Unattached: m_Spatial[6..8]. Attached: CObject::GetVelocity of the instance's user data;
    // null user data gives a zero vector.
    // Retail: 0x00429de0
    Genresult DACOM_API CSpatialSource::GetVelocity(Vector* out)
    {
        // No test of out or the engine; only the user-data pointer is tested.
        if (m_Source3DID != -1)
        {
            const InstanceIndex instance = m_Source3DID;
            CObject* const user = static_cast<CObject*>(DALib::g_Engine->GetInstanceUserData(instance));
            if (user == nullptr)
            {
                *out = {0.0f, 0.0f, 0.0f};
                return GR_OK;
            }
            Vector const velocity = user->GetVelocity();
            *out = velocity;
            return GR_OK;
        }
        *out = {m_Spatial[6], m_Spatial[7], m_Spatial[8]};
        return GR_OK;
    }

    // GetEaxEnvironment, GetSoundMode and GetApplyMode share one body in the original:
    // "unsupported".
    // Retail: 0x00454190
    Genresult DACOM_API CSoundSource::GetEaxEnvironment(unsigned long* /*Out*/)
    {
        return (Genresult)(-7);
    }

    // Retail: 0x00454190
    Genresult DACOM_API CSoundSource::GetSoundMode(unsigned long* /*Out*/)
    {
        return (Genresult)(-7);
    }

    // Retail: 0x00454190
    Genresult DACOM_API CSoundSource::GetApplyMode(unsigned long* /*Out*/)
    {
        return (Genresult)(-7);
    }

    // The three components to m_Spatial[6..8]. No test of the pointer.
    // Retail: 0x00429dc0
    void __thiscall CSpatialSource::SetVelocity(const Vector* velocity)
    {
        m_Spatial[6] = velocity->x;
        m_Spatial[7] = velocity->y;
        m_Spatial[8] = velocity->z;
    }

    // Only the pose's position is kept; the orientation is fetched from the attached object
    // when it is needed. m_Source3DID first, then the position; no test of the pointer.
    // Retail: 0x00429e70
    void __thiscall CSpatialSource::SetPose(int attachHandle, const Transform* pose)
    {
        m_Source3DID = attachHandle;
        m_Spatial[0] = pose->translation.x;
        m_Spatial[1] = pose->translation.y;
        m_Spatial[2] = pose->translation.z;
    }

    // The pitch percentage, clamped to [-100, 100].
    // Retail: 0x004299a0
    void __thiscall CSoundSource::SetPitch(float newPitch)
    {
        if (newPitch > 100.f)
            m_Pitch = 100.f;
        else if (newPitch < -100.f)
            m_Pitch = -100.f;
        else
            m_Pitch = newPitch;
    }

    // Plain and 3D sources have no second way to start; only CStreamedSource has one.
    // Retail: 0x0053f330
    unsigned char __thiscall CSoundSource::AltStart(void* /*ArchArg*/)
    {
        return 0;
    }

    void __thiscall CSoundSource::SetStartOffset(int offset)
    {
        if ((Flags & SOURCE_TICK_LATCHED) != 0)
        {
            unsigned const now = DALib::g_Sound->GetTickCountSlot();
            m_StartTick = (int)(now - (unsigned)offset);
        }
        else
            m_StartTick = offset;
    }

    void __thiscall CSoundSource::Pause()
    {
        if (DALib::g_Sound == nullptr)
            return;
        m_PauseTick = (int)DALib::g_Sound->GetTickCountSlot();
        DALib::g_Sound->StopInstanceBuffer(this);
    }

    void __thiscall CSoundSource::Resume()
    {
        if (DALib::g_Sound == nullptr)
            return;
        if ((Flags & SOURCE_TICK_LATCHED) != 0)
        {
            unsigned const now = DALib::g_Sound->GetTickCountSlot();
            m_StartTick = (int)((unsigned)m_StartTick +
                now - (unsigned)m_PauseTick);
        }
        DALib::g_Sound->PlayInstanceBuffer(this);
        m_PauseTick = 0;
    }

    // Resolve this archetype's lod link. SOUND_ARCH_LOD_RESOLVED means "already resolved"; it
    // is set first so that the Acquire / Release / GetUseCount calls below re-enter GetLinked
    // harmlessly.
    // Retail: 0x0042bf90
    void CClientSoundArch::ResolveLOD(int lod)
    {
        // No test of `this`.
        Flags |= SOUND_ARCH_LOD_RESOLVED;
        if (m_Linked == nullptr)
            m_Linked = this;

        CClientSoundArch* target = this;
        // Any lod above 0, with no upper bound, picks the id at m_LOD[lod - 1] (lod1, lod2).
        if (lod > 0)
        {
            unsigned const lodID = this->m_LOD[lod - 1];
            if (lodID != 0 && lodID != m_NicknameID)
            {
                if (lodID == SOUND_NONE_ID)
                {
                    target = nullptr;
                }
                else
                {
                    // LookupClientSoundArch emits its own miss warning first. Every registered
                    // archetype is a CClientSoundArch.
                    IDString lodName;
                    lodName.ID = lodID;
                    target = static_cast<CClientSoundArch*>(LookupClientSoundArch(&lodName));
                    if (target == nullptr)
                    {
                        IDString archName;
                        archName.ID = m_NicknameID;
                        g_Fdump(FDUMP_ERROR,
                              "%s(%d) : *** ERROR: [Sound] %s. Specified 'lod%d = %s' not found."
                              "  Sound won't play.",
                              g_SoundArchCpp, 0x3cb, archName.GetString(), lod,
                              lodName.GetString());
                    }
                }
            }
        }

        if (target == m_Linked)
            return;

        // Move the outstanding wav references from the old link to the new one.
        int const uses = GetUseCount();
        for (int index = 0; index < uses; ++index)
        {
            Release();
            if (target != nullptr)
                target->Acquire();
        }
        m_Linked = target;
    }

    // Resolve the lod once, then hand back the link.
    // Retail: 0x0042bf70
    Archetype::ISound* CClientSoundArch::GetLinked()
    {
        // No test of `this`.
        if ((Flags & SOUND_ARCH_LOD_RESOLVED) == 0)
            ResolveLOD(g_SoundLOD);
        return m_Linked;
    }

    // The power-ratio fade step shared by the ducking fade of TickClientSoundMixer and the
    // streamed fade of CStreamedSource::Update, the same arithmetic as ClientSoundFadeDB: both
    // ends to power ratios through exp(dB * ln(10) / 10) (a float constant), moved
    // dt / (remaining + dt) of the way on the x87; at or below 10^-9.6 (a float) -96 dB, above
    // it 10 * log10. The result stays on the FPU for the caller, so it is returned as a double.
    double DBBlend(float fromDB, float toDB, float dt, double remaining)
    {
        double const k = (double)0.230258509516716f;
        double const from = exp((double)fromDB * k);
        double const to = exp((double)toDB * k);
        double const value =
            (to - from) * ((double)dt / (remaining + (double)dt)) + from;
        if (!(value > (double)(2.5118898627773945e-10f)))
            return (double)SILENCE_DB;
        return log10(value) * 10.0;
    }

    // The length of the sound in ms. No archetype, g_SoundManager id -1 or no ISoundArchetype
    // (QueryArchetype) -> 0. Otherwise the ISoundArchetype's duration, and when GetPitch hands
    // out a pitch, that pitch clamped to [-100, 100] divides it by pow(2.0, pitch * 0.01f) (the
    // length loaded as an unsigned qword), truncated by ftol. The archetype reference is
    // released on every path.
    // Retail: 0x00429730
    unsigned long __thiscall CSoundSource::GetDurationMs()
    {
        if (m_Arch == nullptr)
            return 0;
        int const archID = m_Arch->GetSmArchID();
        if (archID == -1)
            return 0;

        Microsoft::WRL::ComPtr<ISoundArchetype> archetype;
        DALib::g_Sound->QueryArchetype(archID, reinterpret_cast<void**>(archetype.GetAddressOf()));
        if (archetype == nullptr)
            return 0;
        unsigned long result = archetype->GetDurationMs();

        float pitch = 0.f;
        if (GetPitch(&pitch) != GR_OK)
            return result;

        if (pitch < -100.f)
            pitch = -100.f;
        else if (pitch > 100.f)
            pitch = 100.f;
        double const adjusted = (double)result /
            pow(2.0, (double)pitch * (double)0.01f);
        // ftol's low dword of a signed 64-bit truncation.
        result = (unsigned long)FtolLow32(adjusted);
        return result;
    }

    // Looping -> not finished. No archetype, or no g_SoundManager for a SOURCE_PLAYED source ->
    // finished. Not started or not SOURCE_PLAYED -> not finished. g_SoundManager id -1 ->
    // finished. Otherwise finished once start tick + GetDurationMs is below the g_SoundManager
    // clock (unsigned).
    // Retail: 0x00429840
    unsigned char __thiscall CSoundSource::IsFinished()
    {
        if ((Flags & SOURCE_LOOP) != 0)
            return 0;
        if (m_Arch == nullptr || (DALib::g_Sound == nullptr && (Flags & SOURCE_PLAYED) != 0))
            return 1;

        if ((Flags & SOURCE_STARTED) == 0)
            return 0;
        if ((Flags & SOURCE_PLAYED) == 0)
            return 0;
        if (m_Arch->GetSmArchID() == -1)
            return 1;

        unsigned const now = DALib::g_Sound->GetTickCountSlot();
        unsigned const duration = GetDurationMs();
        unsigned const end = (unsigned)m_StartTick + duration;
        return end < now ? 1u : 0u;
    }

    // Latch the start tick once, then mark the source started.
    // Under SOURCE_PLAYED without SOURCE_TICK_LATCHED the tick becomes clock - tick (clock alone
    // for a zero tick, the same value); no test of the source or of DALib::g_Sound.
    // Retail: 0x004298b0
    unsigned long DACOM_API CSoundSource::MarkStarted()
    {
        if ((Flags & SOURCE_STARTED) != 0)
            return 0;
        if ((Flags & SOURCE_PLAYED) != 0 && (Flags & SOURCE_TICK_LATCHED) == 0)
        {
            unsigned const now = DALib::g_Sound->GetTickCountSlot();
            m_StartTick = (int)(now - (unsigned)m_StartTick);
            Flags = (unsigned char)(Flags | SOURCE_TICK_LATCHED);
        }
        Flags = (unsigned char)(Flags | SOURCE_STARTED);
        return 0;
    }

    void __thiscall CSoundSource::ComputeMixerScore(const Vector* listener)
    {
        if (m_Arch != nullptr)
        {
            int const archDB = m_Arch->GetAttenuation();
            float sourceDB = m_AttenuationDB;
            // This sum is rounded to float; the following category sum stays in x87.
            const float combinedDB = (float)((double)archDB + sourceDB);
            float base = 0.f;
            float modeDB = 0.f;
            bool duck = false;
            switch (Type)
            {
            case SOUND_SOURCE_SFX:
                modeDB = SourceModeDB(this, GetClientAudioMode());
                base = g_AudioSfxDB;
                duck = true;
                break;
            case SOUND_SOURCE_INTERFACE:
                if (GetClientAudioMode() == CLIENT_AUDIO_MODE_SPACE)
                    modeDB = -1e10f;
                else
                    base = g_AudioInterfaceDB;
                break;
            case SOUND_SOURCE_VOICE:
                base = g_AudioVoiceDB;
                break;
            case SOUND_SOURCE_MUSIC:
                base = g_AudioMusicDB;
                duck = true;
                break;
            case SOUND_SOURCE_AMBIENT:
                modeDB = SourceModeDB(this, GetClientAudioMode());
                base = g_AudioAmbientDB;
                duck = true;
                break;
            case SOUND_SOURCE_VOICE_DUCKED:
                base = g_AudioVoiceDB;
                duck = true;
                break;
            }
            // The sum stays in the x87 register; "<=" is false for NaN.
            bool silent;
            if (duck)
                silent = base + g_DuckCurrentDB + modeDB + combinedDB <= SILENCE_DB;
            else
                silent = base + modeDB + combinedDB <= SILENCE_DB;
            if (silent)
            {
                m_MixerScale = MIXER_NO_SCORE;
                return;
            }
        }

        if (Is3d() == 0)
        {
            m_MixerScale = m_AttenuationDB <= SILENCE_DB ? MIXER_NO_SCORE : 100.f;
            return;
        }

        Vector pos;
        GetPosition(&pos);
        // No intermediate float stores; Z squared, Y squared, then X squared, as in the original.
        const float distSq = (listener->z - pos.z) * (listener->z - pos.z) +
                             (listener->y - pos.y) * (listener->y - pos.y) +
                             (listener->x - pos.x) * (listener->x - pos.x);

        float maxRange;
        if (GetMaxDistance(&maxRange) == GR_OK)
        {
            // The square stays in the x87 register.
            if (maxRange * maxRange < distSq)
            {
                m_MixerScale = MIXER_NO_SCORE;
                return;
            }
        }

        float minRange;
        if (GetMinDistance(&minRange) != GR_OK)
            minRange = 1.f;
        unsigned bits = BitCast<unsigned>(distSq);
        bits = 0x5f3759df - ((bits >> 1) | (bits & 0x80000000));
        float guess = BitCast<float>(bits);
        float const half = 0.5f;
        float const threeHalves = 1.5f;
        double const ten = 10.0;
        float score;
        // A float inverse-sqrt intermediate or libm log10 changes the final rounding.
        __asm
        {
            fld minRange
            fld guess
            fmul guess
            fmul distSq
            fmul half
            fsubr threeHalves
            fmul guess
            fmul st(0), st(1)
            fldlg2
            fxch st(1)
            fyl2x
            fmul ten
            fstp st(1)
            fstp score
        }
        m_MixerScale = score;
    }

    // Push a streamed source's volume to its stream. Nothing while the handle is 0 (only 0 is
    // tested here) or the archetype is null. The sum is GetAttenuation's, computed inline and
    // not clamped to [-96, 0]: the category term (master [+ duck]) + mode, + the archetype's
    // attenuation, + m_AttenuationDB (read before the archetype call), all on the x87, times
    // 100.0 and stored as a float. Below -9600 it is -9999, above 0 it is 0, otherwise ftol (NaN
    // takes ftol). Then IStreamer2::SetVolume with no test of DALib::g_Streamer. Callers:
    // SetAttenuation, Update, Restart.
    // Retail: 0x0042a420
    void CStreamedSource::ApplyVolume()
    {
        if (m_StreamHandle == nullptr)
            return;
        float const sourceDB = m_AttenuationDB;
        if (GetArch() == nullptr)
            return;
        double const archDB = (double)GetArch()->GetAttenuation();
        double base = 0.0;
        double modeDB = 0.0;
        SourceCategoryDB(this, &base, &modeDB);
        double const sum = ((base + modeDB) + archDB) + (double)sourceDB;
        float const hundredths = (float)(sum * 100.0);
        long volume = 0;
        if (hundredths < -9600.f)
            volume = -9999;
        else if (hundredths > 0.f)
            volume = 0;
        else
            volume = FtolLow32(hundredths);
        DALib::g_Streamer->SetVolume(m_StreamHandle, volume);
    }

    // ComputeMixerScore with the listener, then IsFinished; finished answers false. Otherwise
    // the fade: with m_FadeTime not below zero (NaN runs) the time left drops by deltaSeconds
    // (stored as a float, the x87 value kept for the test and the blend). At or below zero it
    // becomes -1 and the dB is the target; otherwise (NaN included) the power-ratio blend from
    // m_AttenuationDB to the target. The result, clamped to -96.0 .. 0.0, goes to
    // m_AttenuationDB. Then ApplyVolume and true.
    // Retail: 0x0042a6b0
    unsigned char __thiscall CStreamedSource::Update(const Vector* listener, float deltaSeconds)
    {
        ComputeMixerScore(listener);
        if (IsFinished() != 0)
            return 0;
        float const fromDB = m_AttenuationDB;
        float const toDB = m_FadeTargetDB;
        if (!(m_FadeTime < 0.f))
        {
            double const newFade =
                (double)m_FadeTime - (double)deltaSeconds;
            m_FadeTime = (float)newFade;
            double result = 0.0;
            if (!(newFade > 0.0))
            {
                m_FadeTime = -1.f;
                result = (double)toDB;
            }
            else
            {
                result = DBBlend(fromDB, toDB, deltaSeconds, newFade);
            }
            if (result < -96.0)
                m_AttenuationDB = SILENCE_DB;
            else if (result > 0.0)
                m_AttenuationDB = 0.f;
            else
                m_AttenuationDB = (float)result;
        }
        ApplyVolume();
        return 1;
    }

    // The mixer's ranking predicate (the less of the sort): a goes before b when both are
    // non-null and b's score is below a's (a NaN compares false).
    struct MixerRanksBefore
    {
        // Retail: 0x0042a970
        bool operator()(CSoundSource const* a, CSoundSource const* b) const
        {
            return a != nullptr && b != nullptr && b->GetMixerScale() < a->GetMixerScale();
        }
    };

    // The head node, linked to itself, size 0.
    // Retail: 0x004278a0
    PlayingSourceList::PlayingSourceList()
    {
        m_Head = static_cast<PlayingSourceNode*>(::operator new(sizeof(PlayingSourceNode)));
        m_Head->Next = m_Head;
        m_Head->Prev = m_Head;
        m_Size = 0;
    }

    // Every node still in the list is unlinked and freed, the size counting down with it, then
    // the head; head and size end up zero. The sources the nodes named are not touched.
    // Retail: 0x004278e0
    PlayingSourceList::~PlayingSourceList()
    {
        PlayingSourceNode* node = m_Head->Next;
        while (node != m_Head)
        {
            PlayingSourceNode* const erased = node;
            node = node->Next;
            Erase(erased);
        }
        ::operator delete(m_Head);
        m_Head = nullptr;
        m_Size = 0;
    }

    // A node made before the head, linked in, the size + 1. The source's m_ListNode then takes
    // head->Prev, which is that node.
    PlayingSourceNode* PlayingSourceList::PushBack(CSoundSource* source)
    {
        PlayingSourceNode* const head = m_Head;
        PlayingSourceNode* const node =
            static_cast<PlayingSourceNode*>(::operator new(sizeof(PlayingSourceNode)));
        node->Next = head;
        node->Prev = head->Prev;
        head->Prev = node;
        node->Prev->Next = node;
        node->Value = source;
        ++m_Size;
        return m_Head->Prev;
    }

    // The erase of every stop path: unlinked, freed, the size - 1.
    void PlayingSourceList::Erase(PlayingSourceNode* node)
    {
        node->Prev->Next = node->Next;
        node->Next->Prev = node->Prev;
        ::operator delete(node);
        --m_Size;
    }

    // What every stop path does once the source is known to be playing: under SOURCE_PLAYED the
    // archetype is released and, the flag re-tested, the g_SoundManager detaches this play key;
    // then the node goes, m_ListNode is cleared and the reference the list held is released.
    void CSoundSource::StopLinked()
    {
        if ((Flags & SOURCE_PLAYED) != 0)
        {
            m_Arch->Release();
            if ((Flags & SOURCE_PLAYED) != 0)
                DALib::g_Sound->DetachPlayKey(this);
        }
        g_PlayingSources.Erase(m_ListNode);
        m_ListNode = nullptr;
        Release();
    }

    // Also run by the derived destructors: a source that still has a node takes the stop body,
    // then g_AliveSoundSourceCount drops by one. The stop body's Release is CSoundSource::Release
    // for every class, and the count is already at zero on this path, so the call only takes it
    // to -1. The stream handle of a streamed source is not touched.
    // Retail: 0x00429140
    CSoundSource::~CSoundSource()
    {
        if (m_ListNode != nullptr)
            StopLinked();
        --g_AliveSoundSourceCount;
    }

    // A Stop on an idle source is a no-op.
    // Retail: 0x004293e0
    void __thiscall CSoundSource::Stop()
    {
        if (IsActive() == 0)
            return;
        StopLinked();
    }

    // The dword right after the vptr of an Archetype::ISound: CClientSoundArch::m_NicknameID and
    // CVoiceMsg::m_ID (Voice.h) both sit there. Start compares the two archetypes by this dword,
    // not by pointer.
    unsigned ArchIdentity(Archetype::ISound* arch)
    {
        return *reinterpret_cast<unsigned const*>(reinterpret_cast<char const*>(arch) + 4);
    }

    // Retail: 0x004291c0
    unsigned char __thiscall CSoundSource::Start(void* archArg, int extra)
    {
        Archetype::ISound* const arch = static_cast<Archetype::ISound*>(archArg);
        if (IsActive() != 0)
        {
            // Same archetype already playing: only move the start offset.
            if (ArchIdentity(arch) == ArchIdentity(this->m_Arch))
            {
                SetStartOffset(extra);
                return 1;
            }
            // Different archetype: stop, warn, then start the new one.
            Stop();
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: attempted to re-play active sound (%s)",
                  g_SoundCpp, 0x557, arch->GetFileName());
        }
        if (arch == nullptr)
            return 0;
        Archetype::ISound* const linked = arch->GetLinked();
        this->m_Arch = linked;
        if (linked == nullptr)
            return 0;
        Type = (int)linked->GetSourceType();
        m_StartTick = extra;
        Flags = (unsigned char)(Flags & ~(SOURCE_STARTED | SOURCE_TICK_LATCHED));
        // SOURCE_PLAYED first needs DALib::g_Sound and the archetype's Acquire; either failing
        // answers false before anything is linked.
        if ((Flags & SOURCE_PLAYED) != 0)
        {
            if (DALib::g_Sound == nullptr)
                return 0;
            if (this->m_Arch->Acquire() == 0)
                return 0;
        }
        // AddRef for the list, then the push_back; m_ListNode = the new node. Playing it is the
        // mixer's job (TickClientSoundMixer hands the ranked sources to g_SoundManager).
        AddRef();
        m_ListNode = g_PlayingSources.PushBack(this);
        return 1;
    }

    // The flag byte's top three bits kept, m_MixerScale = MIXER_NO_SCORE, then
    // g_AliveSoundSourceCount counts it.
    // Retail: 0x00429040
    CSoundSource::CSoundSource(unsigned char bit2, unsigned char oldFlags)
        : Type(0), m_PauseTick(0),
          Flags((unsigned char)((oldFlags & 0xe0u) | ((bit2 & 1u) << 2))),
          m_Pitch(0.f), m_StartTick(0), m_Arch(nullptr), m_AttenuationDB(0.f), m_Pan(0.f), m_RefCount(1),
          m_MixerScale(MIXER_NO_SCORE), m_ListNode(nullptr)
    {
        ++g_AliveSoundSourceCount;
    }

    // Retail: 0x00428850
    CStreamedSource::CStreamedSource(unsigned char oldFlags)
        : CSoundSource(0, oldFlags), m_StreamHandle(nullptr), m_FadeTargetDB(0.f), m_FadeTime(-1.f),
          m_FadeOut(0)
    {
    }

    // Retail: 0x00428790
    CSpatialSource::CSpatialSource(unsigned char oldFlags)
        : CSoundSource(1, oldFlags), m_Source3DID(-1)
    {
        for (int index = 0; index < 12; ++index)
            m_Spatial[index] = 0.f;
        m_Spatial[5] = 1.f;
        m_Spatial[10] = 360.f;
    }

    // The flag byte a fresh block already holds: the CSoundSource constructor keeps its top
    // three bits, and neither the pools nor malloc clear memory.
    unsigned char BlockFlagByte(void const* block)
    {
        return static_cast<unsigned char const*>(block)[0xc];
    }

    // The sources' operator new: 0x30 / 0x40 / 0x64 bytes come from their Heap pool, any other
    // size from malloc (the thruster sound and the engine emitter).
    // Retail: 0x00428f80
    void* SoundSourceAlloc(unsigned size)
    {
        if (size == 0x30)
            return g_SourceHeap.Malloc();
        if (size == 0x40)
            return g_StreamedHeap.Malloc();
        if (size == 0x64)
            return g_Source3DHeap.Malloc();
        return malloc(size);
    }

    // The matching operator delete: Heap::Free on the pool of that size, free() for any other.
    // Retail: 0x00428fc0
    void SoundSourceFree(void* ptr, unsigned size)
    {
        if (size == 0x30)
        {
            g_SourceHeap.Free(ptr);
            return;
        }
        if (size == 0x40)
        {
            g_StreamedHeap.Free(ptr);
            return;
        }
        if (size == 0x64)
        {
            g_Source3DHeap.Free(ptr);
            return;
        }
        free(ptr);
    }

    void CSoundSource::operator delete(void* block, size_t size)
    {
        SoundSourceFree(block, (unsigned)size);
    }

    // --- CStreamedSource ---

    // With DALib::g_Streamer and a stream handle (neither 0 nor -1): CSoundSource::Start(arch,
    // offset), called directly, not virtually; on success ApplyVolume, StartStream and
    // QueryStatus (an invalid status warns). The answer is only whether the handle is set.
    // Retail: 0x0042a2a0
    unsigned char CStreamedSource::Restart(Archetype::ISound* arch, int offset)
    {
        if (DALib::g_Streamer != nullptr && IsStreamHandle(m_StreamHandle))
        {
            if (CSoundSource::Start(arch, offset) != 0)
            {
                ApplyVolume();
                DALib::g_Streamer->StartStream(m_StreamHandle);
                if (DALib::g_Streamer->QueryStatus(m_StreamHandle) == STREAM_STATUS_INVALID)
                {
                    g_Fdump(FDUMP_WARNING,
                          "%s(%d) : *** WARNING: Bad streamer status upon starting sound %s",
                          g_SoundCpp, 0x905, arch->GetFileName());
                }
            }
        }
        return IsStreamHandle(m_StreamHandle) ? 1u : 0u;
    }

    // AltStart (open the stream), then Restart.
    // Retail: 0x0042a1d0
    unsigned char __thiscall CStreamedSource::Start(void* archArg, int extra)
    {
        Archetype::ISound* const soundArch = static_cast<Archetype::ISound*>(archArg);
        AltStart(soundArch);
        Restart(soundArch, extra);
        return IsStreamHandle(m_StreamHandle) ? 1u : 0u;
    }

    // Open the stream. No DALib::g_Streamer: true.
    // Retail: 0x0042a210
    unsigned char __thiscall CStreamedSource::AltStart(void* archArg)
    {
        Archetype::ISound* const soundArch = static_cast<Archetype::ISound*>(archArg);
        if (DALib::g_Streamer == nullptr)
            return 1;
        unsigned long const mode = IsLooping() != 0 ? 2u : 0u;
        char const* const name = soundArch->GetFileName();
        m_StreamHandle = DALib::g_Streamer->CreateStream(name, DALib::g_DataFileSystem, mode);
        if (!IsStreamHandle(m_StreamHandle))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Failed to start streamer sound %s", g_SoundCpp,
                  0x8e5, soundArch->GetFileName());
            return 0;
        }
        return 1;
    }

    // Only a 0 handle is skipped (not -1); no test of DALib::g_Streamer.
    // Retail: 0x0042a0c0
    void __thiscall CStreamedSource::Stop()
    {
        if (m_StreamHandle != nullptr)
        {
            DALib::g_Streamer->StopStream(m_StreamHandle);
            DALib::g_Streamer->DestroyStream(m_StreamHandle);
            m_StreamHandle = nullptr;
        }
        m_FadeTargetDB = 0.f;
        m_FadeTime = -1.f;
        if (IsActive() == 0)
            return;
        StopLinked();
    }

    // A streamed source cannot be moved.
    // Retail: 0x00428880
    void __thiscall CStreamedSource::SetStartOffset(int /*Offset*/)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_SoundH, 0x13f,
              "Tried to restart streaming sound");
    }

    // The background music is never paused.
    // Retail: 0x0042a3a0
    void __thiscall CStreamedSource::Pause()
    {
        if (this == g_BackgroundMusic)
            return;
        if (DALib::g_Streamer == nullptr)
            return;
        if (!IsStreamHandle(m_StreamHandle))
            return;
        m_PauseTick = 1;
        DALib::g_Streamer->StopStream(m_StreamHandle);
    }

    // Retail: 0x0042a3e0
    void __thiscall CStreamedSource::Resume()
    {
        if (this == g_BackgroundMusic)
            return;
        if (DALib::g_Streamer == nullptr)
            return;
        if (!IsStreamHandle(m_StreamHandle))
            return;
        DALib::g_Streamer->StartStream(m_StreamHandle);
        m_PauseTick = 0;
    }

    // Falls through to CSoundSource::IsFinished.
    // Retail: 0x0042a350
    unsigned char __thiscall CStreamedSource::IsFinished()
    {
        if (!IsStreamHandle(m_StreamHandle))
            return 1;
        if (IsFadedOut() != 0)
            return 1;
        unsigned long const status = DALib::g_Streamer->QueryStatus(m_StreamHandle);
        if (status == STREAM_STATUS_FINISHED || status == STREAM_STATUS_INVALID)
            return 1;
        return CSoundSource::IsFinished();
    }

    // Clamped to -96.0 .. 0.0, NaN passes; it also becomes the fade target with no fade time.
    // Retail: 0x0042a5d0
    void __thiscall CStreamedSource::SetAttenuation(float attenuation)
    {
        float value = attenuation;
        if (attenuation < -96.f)
            value = SILENCE_DB;
        else if (attenuation > 0.f)
            value = 0.f;
        m_AttenuationDB = value;
        m_FadeTargetDB = value;
        m_FadeTime = 0.f;
        ApplyVolume();
    }

    // The pan clamped to [-10000, 10000]; with a non-zero handle GetPan reads it back as an
    // integer, clamped again, for IStreamer2::SetPan.
    // Retail: 0x0042a620
    void __thiscall CStreamedSource::SetPan(float newPan)
    {
        float value = newPan;
        if (newPan < -10000.f)
            value = -10000.f;
        else if (newPan > 10000.f)
            value = 10000.f;
        m_Pan = value;
        if (m_StreamHandle == nullptr)
            return;
        long panOut = 0;
        GetPan(&panOut);
        if (panOut < -10000)
            panOut = -10000;
        else if (panOut > 10000)
            panOut = 10000;
        DALib::g_Streamer->SetPan(m_StreamHandle, panOut);
    }

    // Nothing when IsLooping already answers looping (a byte compare). Switching a playing
    // source to looping only warns; the bit is set either way.
    // Retail: 0x0042a170
    void __thiscall CStreamedSource::SetLooping(unsigned char looping)
    {
        if (looping == IsLooping())
            return;
        if (IsActive() != 0 && looping != 0)
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: streamed source %s attributes changing _after_ the stream "
                  "was started",
                  g_SoundCpp, 0x8bf, GetArch()->GetFileName());
        }
        Flags = (unsigned char)(((Flags ^ looping) & 1u) ^ Flags);
    }

    // Faded out: m_FadeOut set and m_AttenuationDB at or below m_FadeTargetDB (a NaN is
    // false).
    // Retail: 0x0042a0a0
    unsigned char __thiscall CStreamedSource::IsFadedOut()
    {
        if (m_FadeOut == 0)
            return 0;
        return m_AttenuationDB <= m_FadeTargetDB ? 1u : 0u;
    }

    int OpenWavFileSystem(char const* relPath, IFileSystem* parentFs, void** outFs)
    {
        if (outFs != nullptr)
            *outFs = nullptr;
        // Both candidates are IFileSystem, an IComponentFactory: plain CreateInstance, the same
        // one DALib::OpenData goes through. The only caller, CreateSoundArchWav, has already
        // required DALib::g_DataFileSystem; relPath goes in untested.
        IComponentFactory* const factory = parentFs != nullptr
            ? static_cast<IComponentFactory*>(parentFs)
            : static_cast<IComponentFactory*>(DALib::g_DataFileSystem);

        FileSystemDesc desc;
        desc.Init(relPath, "FileSystem");
        desc.Implementation = parentFs != nullptr ? "UTF" : "DOS";

        return factory->CreateInstance(&desc, outFs);
    }

    void ReleaseComponent(void* component)
    {
        if (component == nullptr)
            return;
        static_cast<IDAComponent*>(component)->Release();
    }

    // CreateSoundArchWav, which creates the wav, is at file scope below (CVoiceMsg::Acquire in
    // Voice.cpp calls it too).

    // Retail: 0x0042b840
    unsigned char CClientSoundArch::Acquire()
    {
        if (GetLinked() == this)
        {
            if (m_SmArchID == -1 && DALib::g_Sound != nullptr)
                m_SmArchID = CreateSoundArchWav(this, nullptr);
            ++m_UseCount;
            return m_SmArchID != -1 ? 1 : 0;
        }
        if (m_Linked != nullptr)
            return m_Linked->Acquire();
        // Lod resolved to NONE: the uses are counted in m_UnlinkedUseCount.
        ++m_UnlinkedUseCount;
        return 1;
    }

    // Returns the remaining count sign-extended from its word, not a flag.
    // Retail: 0x0042b8a0
    int CClientSoundArch::Release()
    {
        if (GetLinked() == this)
        {
            if (m_UseCount != 0)
                --m_UseCount;
            // Signed compare; no test of DALib::g_Sound.
            if ((short)m_UseCount <= 0 && m_SmArchID != -1)
            {
                DALib::g_Sound->DestroyArchetype(m_SmArchID);
                m_SmArchID = -1;
            }
            return (short)m_UseCount;
        }
        if (m_Linked != nullptr)
            return m_Linked->Release();
        if (m_UnlinkedUseCount != 0)
            --m_UnlinkedUseCount;
        return (short)m_UnlinkedUseCount;
    }

    // The field copy both arms of Redefine share: the id, file, archetype id and range ends, the
    // flag word bit-field by bit-field except bits 30..31, which stay the target's, the two lod
    // ids, the lod link and the two use counts. m_File is a malloc'd copy here (the original
    // shares a string it never frees), so it moves from src instead of being shared. m_Nickname
    // is a copy of the nickname text and follows the id.
    void CClientSoundArch::CopyFields(CClientSoundArch* src)
    {
        m_NicknameID = src->m_NicknameID;
        if (m_File != src->m_File)
        {
            if (m_File != nullptr)
                free(m_File);
            m_File = src->m_File;
            src->m_File = nullptr;
        }
        m_SmArchID = src->m_SmArchID;
        m_RangeMin = src->m_RangeMin;
        m_RangeMax = src->m_RangeMax;
        Flags = (src->Flags & 0x3fffffff) | (Flags & 0xc0000000);
        m_LOD[0] = src->m_LOD[0];
        m_LOD[1] = src->m_LOD[1];
        m_Linked = src->m_Linked;
        m_UnlinkedUseCount = src->m_UnlinkedUseCount;
        m_UseCount = src->m_UseCount;
        memcpy(m_Nickname, src->m_Nickname, sizeof(m_Nickname));
    }

    // Redefine the registered archetype from src. The same file (case-sensitive compare) without
    // force keeps the loaded wav. Otherwise the outstanding uses are released, everything is
    // copied, and the same number of uses is taken again. Always true.
    // Retail: 0x0042bc70
    bool CClientSoundArch::Redefine(CClientSoundArch* src, bool force)
    {
        char const* const thisFile = TextOrEmpty(m_File);
        char const* const srcFile = TextOrEmpty(src->m_File);
        if (!force && strcmp(thisFile, srcFile) == 0)
        {
            int const keepSmArchID = m_SmArchID;
            CopyFields(src);
            m_SmArchID = keepSmArchID;
            return true;
        }
        int const uses = GetUseCount();
        for (int index = 0; index < uses; ++index)
            Release();
        CopyFields(src);
        for (int index = 0; index < uses; ++index)
            Acquire();
        return true;
    }

    // Register a parsed archetype; force is the loader's own argument. A non-empty id already
    // present: the same nickname text (stricmp of the two IDString::GetString results) warns
    // "Redefining" and redefines the registered one through Redefine; different texts under one
    // id are a collision ERROR and nothing is registered (null). Otherwise (a new id, or an
    // empty one) arch is copied in. Returns the registered archetype. The copy takes arch's
    // malloc'd file over on success.
    // Retail: 0x0042aef0
    CClientSoundArch* CClientSoundArch::Register(CClientSoundArch* arch, bool force)
    {
        IDString id;
        id.ID = arch->m_NicknameID;
        if (!id.IsEmpty())
        {
            std::map<unsigned, CClientSoundArch*>::iterator found = g_SoundArchs.find(id.ID);
            if (found != g_SoundArchs.end())
            {
                CClientSoundArch* const existing = found->second;
                IDString existingID;
                existingID.ID = existing->m_NicknameID;
                if (_stricmp(existingID.GetString(), id.GetString()) != 0)
                {
                    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Sound nickname collision (%s) and (%s)\n",
                          g_SoundArchCpp, 0x182, existingID.GetString(), id.GetString());
                    return nullptr;
                }
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Redefining sound '%s'.\n", g_SoundArchCpp,
                      0x17a, id.GetString());
                existing->Redefine(arch, force);
                return existing;
            }
        }
        // Insert (a present key keeps its entry).
        CClientSoundArch* const copy = new CClientSoundArch(*arch);
        std::pair<std::map<unsigned, CClientSoundArch*>::iterator, bool> inserted =
            g_SoundArchs.insert(std::pair<unsigned const, CClientSoundArch*>(id.ID, copy));
        if (!inserted.second)
        {
            copy->m_File = nullptr;
            delete copy;
            return inserted.first->second;
        }
        arch->m_File = nullptr;
        return copy;
    }

    bool CClientSoundArch::ParseType(char const* value)
    {
        // The ids follow SoundSourceType: normal is SOUND_SOURCE_SFX, ambience
        // SOUND_SOURCE_AMBIENT.
        static const char* const TYPES[] = {"normal", "interface", "voice", "music", "ambience"};
        static const unsigned TYPE_IDS[] = {0, 1, 2, 3, 4};
        int index = 0;
        for (index = 0; index < 5; ++index)
        {
            if (_stricmp(value, TYPES[index]) == 0)
            {
                Flags = ((TYPE_IDS[index] << 16) ^ Flags) & 0xf0000 ^ Flags;
                return true;
            }
        }
        return false;
    }

    // Retail: 0x0042b940
    bool CClientSoundArch::ParseValue(INIReader& reader)
    {
        if (reader.IsValue("file"))
        {
            char const* path = reader.GetValueString();
            if (m_File != nullptr)
                free(m_File);
            m_File = path != nullptr ? _strdup(path) : nullptr;
            return true;
        }
        if (reader.IsValue("attenuation"))
        {
            int const atten = (int)reader.GetValueFloat(0);
            Flags = (Flags & 0xffffff00) | ((unsigned)atten & 0xff);
            return true;
        }
        if (reader.IsValue("range"))
        {
            m_RangeMin = reader.GetValueFloat(0);
            if (reader.IsValueEmpty(1))
                // One value: the far end is 30 times the near end.
                m_RangeMax = m_RangeMin * 30.f;
            else
                m_RangeMax = reader.GetValueFloat(1);
            return true;
        }
        if (reader.IsValue("persistent"))
        {
            // No test of the value pointer.
            char const* value = reader.GetValueString();
            if (_stricmp("space", value) == 0)
                Flags = (Flags & 0xff1fffff) | SOUND_ARCH_PERSIST_SPACE;
            else if (_stricmp("gameflow", value) == 0)
                Flags = (Flags & 0xff2fffff) | SOUND_ARCH_PERSIST_GAMEFLOW;
            else
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: unknown 'persistent' value %s.\n",
                      g_SoundArchCpp, 0x2fd, value);
            return true;
        }
        if (reader.IsValue("type"))
        {
            // No test of the value.
            char const* value = reader.GetValueString();
            if (!ParseType(value))
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: unknown 'type' value %s.\n",
                      g_SoundArchCpp, 0x30a, value);
            }
            return true;
        }
        if (reader.IsValue("streamer"))
        {
            unsigned const bit = reader.GetValueBool(0) ? 1u : 0u;
            Flags = (bit << 26) ^ (Flags & ~SOUND_ARCH_STREAMER);
            return true;
        }
        if (reader.IsValue("is_2d"))
        {
            unsigned const bit = reader.GetValueBool(0) ? 1u : 0u;
            Flags = (bit << 27) ^ (Flags & ~SOUND_ARCH2D);
            return true;
        }
        if (reader.IsValue("pitch_bendable"))
        {
            unsigned const bit = reader.GetValueBool(0) ? 1u : 0u;
            Flags = (bit << 24) ^ (Flags & ~SOUND_ARCH_PITCH_BENDABLE);
            return true;
        }
        if (reader.IsValue("crv_pitch"))
        {
            Flags = Flags | SOUND_ARCH_PITCH_BENDABLE | SOUND_ARCH_RANDOM_PITCH;
            // Retail also reads the curve's random-pitch range and stores it in the
            // Flags byte at bits 8-15 (consumed by GetRandomPitch as `Flags >> 8`).
            float const pitch = reader.GetValueFloat(0);
            unsigned char const pitchByte = (unsigned char)(int)pitch;
            Flags = (Flags & 0xffff00ff) | ((unsigned)pitchByte << 8);
            return true;
        }
        // "lod1" fills both lod slots, "lod2" only the second.
        int lodIndex = 0;
        if (reader.IsValue("lod1"))
            lodIndex = 0;
        else if (reader.IsValue("lod2"))
            lodIndex = 1;
        else
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: unknown [Sound] parameter %s.\n",
                  g_SoundArchCpp, 0x329,
                  reader.GetNamePtr());
            reader.LogLink("");
            return false;
        }
        unsigned const lodID = CreateID(reader.GetValueString());
        if (lodIndex < 2)
        {
            for (int fill = lodIndex; fill < 2; ++fill)
                m_LOD[fill] = lodID;
        }
        return true;
    }

    // The caller owns the AddRef'd reference (the star system tick releases it). No null test
    // on outSource.
    unsigned char BindSource(CStreamedSource* source, ISoundSource** outSource)
    {
        if (source == nullptr)
            return 0;
        *outSource = source;
        source->AddRef();
        return 1;
    }

    // The shared body of SetClientBackgroundMusic / SetClientBackgroundAmbient. The fade time
    // is `music_fade_time` unless fade >= 0 (NaN keeps the default); the fade-out target is
    // `cross_fade_silence`. The same archetype already in the slot keeps playing; otherwise the
    // current source fades out and is released. The play key's flag byte bits 3..7 are
    // leftover stack bytes in the original; zero here. Key bit 2 always yields a
    // CStreamedSource.
    unsigned char WriteBackgroundSource(CStreamedSource** slot, unsigned nicknameID,
                                        unsigned flags, float fade, int sourceType)
    {
        IDString id;
        id.ID = nicknameID;

        float const silenceFloat = GetClientCrossFadeSilence();
        float fadeTime = GetClientMusicFadeTime();
        if (fade >= 0.f)
            fadeTime = fade;

        if (*slot != nullptr)
        {
            if (!id.IsEmpty())
            {
                Archetype::ISound* const current = LookupClientSoundArch(&id);
                if (static_cast<void*>((*slot)->GetArch()) == current)
                    return 1;
            }
            (*slot)->BeginFadeOut(silenceFloat, fadeTime);
            (*slot)->Release();
            *slot = nullptr;
        }
        if (id.IsEmpty())
            return 0;

        SoundPlayKey playKey = {};
        playKey.Offset = 0;
        playKey.Flags = 4u | (flags & 1);
        playKey.Position = {0.0f, 0.0f, 0.0f};
        playKey.AttenuationDB = silenceFloat;

        ISoundSource* handle = nullptr;
        Archetype::ISound* const arch = LookupClientSoundArch(&id);
        if (PlayClientSoundArch(arch, &playKey, &handle, 0) == 0)
            return 0;
        CStreamedSource* const source =
            static_cast<CStreamedSource*>(handle);
        *slot = source;
        source->Type = sourceType;
        source->SetFade(0.f, fadeTime);
        return 1;
    }

    // The engine equipment's sound emitter: a CSpatialSource that holds a reference on its
    // archetype. Of the virtual functions it replaces only the destructor.
    struct CEquipSoundEmitter : CSpatialSource
    {
        // Acquire with no null test and its result dropped.
        // Retail: 0x00527a70
        CEquipSoundEmitter(unsigned char oldFlags, Archetype::ISound* arch)
            : CSpatialSource(oldFlags), m_EmitterArch(arch)
        {
            m_EmitterArch->Acquire();
        }

        // CSoundSource::Stop called directly, the archetype released (no null test), then the
        // CSoundSource destructor.
        // Retail: 0x00527b20
        ~CEquipSoundEmitter() override
        {
            CSoundSource::Stop();
            m_EmitterArch->Release();
        }

        Archetype::ISound* GetEmitterArch() const { return m_EmitterArch; }

    private:
        Archetype::ISound* m_EmitterArch;
    };

    // The ship's thrusters as one sound: exterior (3D, at the thrusters' mean position) or, for
    // the player's own ship in the first-person camera, interior (flat). It replaces Is3d, the
    // 3D getters and the destructor.
    struct CThrusterSoundSource : CSoundSource
    {
        // Retail: 0x0052f3d0
        unsigned char DACOM_API Is3d() override { return m_Exterior; }
        // Retail: 0x0052f3e0
        Genresult DACOM_API GetPosition(Vector* out) override
        {
            *out = m_ThrusterPosition;
            return GR_OK;
        }
        // Retail: 0x0052f430
        Genresult DACOM_API GetConeAngles(unsigned long* inside, unsigned long* outside) override
        {
            *inside = (unsigned long)Ftol(ThrusterEquipConsts::g_InsideConeAngle);
            *outside = (unsigned long)Ftol(ThrusterEquipConsts::g_OutsideConeAngle);
            return GR_OK;
        }
        // The third column of the ship's rotation.
        // Retail: 0x0052f460
        Genresult DACOM_API GetConeOrientation(Vector* out) override
        {
            Transform const& xform = m_Ship->GetTransform();
            out->x = xform.rotation.e[0][2];
            out->y = xform.rotation.e[1][2];
            out->z = xform.rotation.e[2][2];
            return GR_OK;
        }
        // Retail: 0x0052f4b0
        Genresult DACOM_API GetConeOutsideVolume(float* out) override
        {
            *out = ThrusterEquipConsts::g_OutsideConeAttenuation;
            return GR_OK;
        }
        // Retail: 0x0052f400
        Genresult DACOM_API GetVelocity(Vector* out) override
        {
            Vector const velocity = m_Ship->GetVelocity();
            *out = velocity;
            return GR_OK;
        }
        // Both archetypes released, then the CSoundSource destructor.
        // Retail: 0x0052f0a0
        ~CThrusterSoundSource() override
        {
            if (m_ExteriorArch != nullptr)
                m_ExteriorArch->Release();
            if (m_InteriorArch != nullptr)
                m_InteriorArch->Release();
        }

        // The field stores; the archetype lookups that follow are in Create.
        CThrusterSoundSource(unsigned char oldFlags, CClientEquippedObj* inShip)
            : CSoundSource(1, oldFlags), m_Ship(inShip), Field_0x40(0), m_Exterior(1),
              m_InteriorArch(nullptr), m_ExteriorArch(nullptr)
        {
            m_ThrusterPosition = {0.0f, 0.0f, 0.0f};
        }

        // Exterior prefers the exterior archetype, interior the interior one; either falls back
        // on the other.
        Archetype::ISound* CurrentArch() const;
        // To interior -- the interior archetype is looked up and acquired on first use, with no
        // null test of the lookup, then the sound stopped so the next tick starts the other one.
        void SwitchToInterior();
        // The body of CreateClientThrusterSound.
        static ISoundSource* Create(CClientEquippedObj* ship);
        // The body of TickClientThrusterSound.
        void Tick();

    private:
        CClientEquippedObj* m_Ship;        // the ship (constructor argument)
        Vector m_ThrusterPosition;       // written by Tick
        // Zeroed by the constructor; nothing else reads or writes it.
        int Field_0x40;
        unsigned char m_Exterior;         // 1 = exterior (3D), 0 = interior
        Archetype::ISound* m_InteriorArch; // INTERIOR_SOUND_NAME, player ship only
        Archetype::ISound* m_ExteriorArch; // EXTERIOR_SOUND_NAME
    };

    // LookupClientSoundArch on one of the ThrusterEquipConsts names.
    Archetype::ISound* ThrusterLookupArch(IDString const& name)
    {
        return LookupClientSoundArch(&name);
    }

    Archetype::ISound* CThrusterSoundSource::CurrentArch() const
    {
        if (m_Exterior != 0)
            return m_ExteriorArch != nullptr ? m_ExteriorArch : m_InteriorArch;
        return m_InteriorArch != nullptr ? m_InteriorArch : m_ExteriorArch;
    }

    void CThrusterSoundSource::SwitchToInterior()
    {
        Archetype::ISound* const interior = m_InteriorArch;
        m_Exterior = 0;
        if (interior == nullptr)
        {
            m_InteriorArch = ThrusterLookupArch(ThrusterEquipConsts::g_InteriorSoundName);
            m_InteriorArch->Acquire();
        }
        Stop();
    }
} // namespace

// Retail: 0x0052efb0
ISoundSource* CThrusterSoundSource::Create(CClientEquippedObj* ship)
{
    void* const block = SoundSourceAlloc(sizeof(CThrusterSoundSource));
    if (block == nullptr)
        return nullptr;

    CThrusterSoundSource* const self = new (block) CThrusterSoundSource(BlockFlagByte(block), ship);

    self->m_ExteriorArch = ThrusterLookupArch(ThrusterEquipConsts::g_ExteriorSoundName);
    if (self->m_ExteriorArch != nullptr)
        self->m_ExteriorArch->Acquire();

    // The interior one too when the ship is this client's: its owner player against this
    // client's connection id (an object that is not a CSimple counts as this client's).
    CObject* const obj = ship->GetObject();
    unsigned const owner =
        (obj != nullptr && IsObjectClass(obj, CObject::CLASS_SIMPLE))
            ? static_cast<CSimple const*>(obj)->GetOwnerPlayer()
            : GetPlayerConnectionID();
    if (owner == GetPlayerConnectionID())
    {
        self->m_InteriorArch = ThrusterLookupArch(ThrusterEquipConsts::g_InteriorSoundName);
        if (self->m_InteriorArch != nullptr)
            self->m_InteriorArch->Acquire();
    }

    // Looping.
    self->Flags = (unsigned char)(self->Flags | 1u);
    return self;
}

ISoundSource* CreateClientThrusterSound(CClientEquippedObj* ship)
{
    return CThrusterSoundSource::Create(ship);
}

// Retail: 0x0052f110
void CThrusterSoundSource::Tick()
{
    if (CurrentArch() == nullptr)
        return;

    // Every functioning thruster that could thrust (the ship's equip-FX wrapper list, equipment
    // type exactly EQUIP_TYPE_THRUSTER) adds its thrust and its connection position.
    EquipFXListNode* const head =
        static_cast<EquipFXListNode*>(m_Ship->EquipFX.Head);
    float sumX = 0.0f;
    float sumY = 0.0f;
    float sumZ = 0.0f;
    float sumThrust = 0.0f;
    int count = 0;
    for (EquipFXListNode* node = head->Next; node != head; node = node->Next)
    {
        CEquip* const equip = node->Wrapper->GetEquip();
        if (equip->GetType() != EQUIP_TYPE_THRUSTER)
            continue;
        if (!equip->IsFunctioning())
            continue;
        CEThruster* const thruster = static_cast<CEThruster*>(equip);
        if (!thruster->CouldThrust())
            continue;
        float const thrust = thruster->GetThrust();
        Vector where;
        equip->GetConnectionPosition(&where, nullptr);
        ++count;
        sumX = where.x + sumX;
        sumY = sumY + where.y;
        sumZ = sumZ + where.z;
        sumThrust = thrust + sumThrust;
    }

    // Nothing thrusting (NaN sum included): stop when playing.
    if (count == 0 || !(sumThrust > 0.0f))
    {
        if (IsActive() != 0)
            Stop();
        return;
    }

    // 1/Count stays on the FPU.
    double const invCount = 1.0 / static_cast<double>(count);
    m_ThrusterPosition.x = static_cast<float>(static_cast<double>(sumX) * invCount);
    m_ThrusterPosition.y = static_cast<float>(static_cast<double>(sumY) * invCount);
    m_ThrusterPosition.z = static_cast<float>(static_cast<double>(sumZ) * invCount);

    if (IsActive() == 0)
        Start(CurrentArch(), 0);

    // The level: a linear ramp between MIN_VOLUME_FORCE and MAX_VOLUME_FORCE, then
    // 10*log10(level*0.8 + 0.2) dB.
    double level = 0.0;
    if (sumThrust < ThrusterEquipConsts::g_MinVolumeForce)
        level = 0.0;
    else if (sumThrust > ThrusterEquipConsts::g_MaxVolumeForce)
        level = 1.0;
    else
        level = (static_cast<double>(sumThrust) -
                 static_cast<double>(ThrusterEquipConsts::g_MinVolumeForce)) /
                (static_cast<double>(ThrusterEquipConsts::g_MaxVolumeForce) -
                 static_cast<double>(ThrusterEquipConsts::g_MinVolumeForce));
    SetAttenuation(static_cast<float>(log10(level * 0.8 + 0.2) * 10.0));

    // The player's own character in the first-person camera hears the interior sound.
    if (m_Ship->GetID() == GetPlayerCharacterID() && IsFirstPersonCameraCurrent())
    {
        if (m_Exterior == 0)
            return;
        SwitchToInterior();
        return;
    }

    // Back to exterior (1 stays, 0 flips and stops, any other value takes the interior switch).
    if (m_Exterior == 1)
        return;
    if (m_Exterior == 0)
    {
        m_Exterior = 1;
        Stop();
        return;
    }
    SwitchToInterior();
}

void TickClientThrusterSound(ISoundSource* sound, float /*Dt*/)
{
    // dt is not read.
    static_cast<CThrusterSoundSource*>(sound)->Tick();
}

// The one caller, the [Data] `sounds =` key, passes the GetFileSysPath result and false.
// Returns how many archetypes the registry grew by.
// Retail: 0x0042b030
int LoadClientSoundArchINI(char const* fullPath, bool force)
{
    size_t const oldCount = g_SoundArchs.size();

    INIReader reader;
    if (reader.Open(fullPath, false))
    {
        while (reader.ReadHeader())
        {
            if (!reader.IsHeader("Sound"))
                continue;

            // A default archetype with both range ends reset to -1.0.
            CClientSoundArch scratch;
            scratch.ResetRange();
            while (reader.ReadValue())
            {
                if (reader.IsValue("nickname"))
                {
                    // The port also keeps the text.
                    char const* const nick = reader.GetValueString();
                    scratch.SetNickname(nick);
                }
                else
                {
                    scratch.ParseValue(reader);
                }
            }

            IDString id;
            id.ID = scratch.GetNicknameID();
            if (id.IsEmpty())
            {
                reader.LogLink("Sound has no nickname!");
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: Sound has no nickname.  Skipping. Filename(%s) "
                      "IniFile(%s).",
                      g_SoundArchCpp, 0x1bb, TextOrEmpty(scratch.GetFile()),
                      fullPath);
            }
            else
            {
                // The attenuation (signed low byte of Flags) clamped to [-96, 0]; an unordered
                // compare keeps the value.
                double const atten =
                    (double)(signed char)(scratch.Flags & 0xff);
                float clamped;
                if (atten > 0.0)
                    clamped = 0.0f;
                else if (atten < -96.0)
                    clamped = -96.0f;
                else
                    clamped = (float)atten;
                if (!((double)clamped == atten))
                {
                    g_Fdump(FDUMP_WARNING,
                          "%s(%d) : *** WARNING: sound \"%s\" has attenuation out of valid range "
                          "(0, -96)\n",
                          g_SoundArchCpp, 0x1c9, TextOrEmpty(scratch.GetFile()));
                }
                int const clampedInt = (int)clamped;
                scratch.Flags = (scratch.Flags & 0xffffff00) |
                                ((unsigned)clampedInt & 0xff);

                if (scratch.GetStoredRangeMin() < 0.0f)
                {
                    scratch.ResetRange();
                }
                // No warning when the compare is unordered.
                else if (!(scratch.GetStoredRangeMin() < scratch.GetStoredRangeMax()) &&
                         !_isnan(scratch.GetStoredRangeMin()) && !_isnan(scratch.GetStoredRangeMax()))
                {
                    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Sound archetype '%s' has invalid range.\n",
                          g_SoundArchCpp, 0x1d5, id.GetString());
                }
                CClientSoundArch::Register(&scratch, force);
            }
            // The scratch's own malloc'd file, when CClientSoundArch::Register did not take it over.
            if (scratch.GetFile() != nullptr)
                free(scratch.GetFile());
        }
    }

    return (int)(g_SoundArchs.size() - oldCount);
}

// Retail: 0x0042ae40
Archetype::ISound* LookupClientSoundArch(IDString const* id)
{
    // An empty id warns too.
    if (!id->IsEmpty())
    {
        std::map<unsigned, CClientSoundArch*>::iterator found = g_SoundArchs.find(id->ID);
        if (found != g_SoundArchs.end())
            return static_cast<Archetype::ISound*>(found->second);
    }
    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: unknown Sound archetype '%s'", g_SoundArchCpp, 0x168,
          id->GetString());
    return nullptr;
}

// Retail: 0x0042acb0
void PreloadClientSoundArchesByCategory(unsigned mask)
{
    // In-order walk of the registry.
    std::map<unsigned, CClientSoundArch*>::iterator it = g_SoundArchs.begin();
    for (; it != g_SoundArchs.end(); ++it)
    {
        CClientSoundArch* const arch = it->second;
        if ((((arch->Flags >> 20) & mask) & 0xf) == 0)
            continue;
        if (arch->GetSmArchID() == -1)
            arch->Acquire();
    }
}

// Retail: 0x0042ad30
void UnloadClientSoundArchesByCategory(unsigned mask)
{
    // The g_SoundManager id is tested against -1 here too, as in the preload and in the
    // original.
    std::map<unsigned, CClientSoundArch*>::iterator it = g_SoundArchs.begin();
    for (; it != g_SoundArchs.end(); ++it)
    {
        CClientSoundArch* const arch = it->second;
        if ((((arch->Flags >> 20) & mask) & 0xf) == 0)
            continue;
        if (arch->GetSmArchID() == -1)
            arch->Release();
    }
}

// Every archetype in id order is released until it answers 0, then the registry is
// emptied. The port also frees each archetype's malloc'd file and heap entry.
// Retail: 0x0042b4d0
void ShutdownClientSoundArch()
{
    std::map<unsigned, CClientSoundArch*>::iterator it = g_SoundArchs.begin();
    for (; it != g_SoundArchs.end(); ++it)
    {
        CClientSoundArch* const arch = it->second;
        while (arch->Release() != 0)
        {
        }
    }
    for (it = g_SoundArchs.begin(); it != g_SoundArchs.end(); ++it)
    {
        free(it->second->GetFile());
        delete it->second;
    }
    g_SoundArchs.clear();
}

unsigned char AcquireClientSoundArch(Archetype::ISound* arch)
{
    // The original calls arch->Acquire() with no null test; here a null arch answers 0.
    if (arch == nullptr)
        return 0;
    return arch->Acquire();
}

unsigned char ReleaseClientSoundArch(Archetype::ISound* arch)
{
    // The original calls arch->Release() with no null test; here a null arch answers 0.
    if (arch == nullptr)
        return 0;
    return (unsigned char)arch->Release();
}

// Retail: 0x00427a10
unsigned char PreloadClientSoundArch(IDString const* id)
{
    // The original takes a second argument (the star system caller passes 1) and never reads
    // it.
    if (id->IsEmpty())
        return 0;
    Archetype::ISound* const arch = LookupClientSoundArch(id);
    if (arch == nullptr)
        return 0;
    return AcquireClientSoundArch(arch);
}

// Retail: 0x00427a40
void UnloadClientSoundArch(IDString const* id)
{
    if (id->IsEmpty())
        return;
    Archetype::ISound* const arch = LookupClientSoundArch(id);
    if (arch == nullptr)
        return;
    ReleaseClientSoundArch(arch);
}

// Retail: 0x00503420
ISoundSource* CreateClientSoundSource3D()
{
    void* const block = SoundSourceAlloc(sizeof(CSpatialSource));
    if (block == nullptr)
        return nullptr;
    return static_cast<ISoundSource*>(new (block) CSpatialSource(BlockFlagByte(block)));
}

// Retail: 0x00513460
ISoundSource* CreateClientSoundSource()
{
    void* const block = SoundSourceAlloc(sizeof(CSoundSource));
    if (block == nullptr)
        return nullptr;
    return static_cast<ISoundSource*>(new (block) CSoundSource(1, BlockFlagByte(block)));
}

ISoundSource* CreateClientEquipSoundEmitter(Archetype::ISound* arch)
{
    // SoundSourceAlloc (malloc for this size) with its null test. Every caller passes a found
    // archetype.
    void* const block = SoundSourceAlloc(sizeof(CEquipSoundEmitter));
    if (block == nullptr)
        return nullptr;
    CEquipSoundEmitter* const emitter = new (block)
        CEquipSoundEmitter(BlockFlagByte(block), arch);
    return emitter;
}

Archetype::ISound* GetClientEquipSoundEmitterArch(ISoundSource* emitter)
{
    // The archetype the emitter holds.
    return static_cast<CEquipSoundEmitter*>(emitter)->GetEmitterArch();
}

// Retail: 0x00428680
unsigned char PlayClientSoundArch(Archetype::ISound* arch, SoundPlayKey const* playKey,
                                  ISoundSource** outHandle, unsigned char altStart)
{
    // arch is a CClientSoundArch or a CVoiceMsg (the comm HUD): Archetype::ISound calls only.
    Archetype::ISound* const soundArch = arch;
    if (soundArch == nullptr)
        return 0;

    // Each pool is Heap::Malloc'd directly with no failure path: a null block faults on the
    // flag byte, as in the original. The key's flags are read as one byte.
    unsigned char const* const keyFlags =
        playKey != nullptr ? reinterpret_cast<unsigned char const*>(&playKey->Flags) : nullptr;
    CSoundSource* source = nullptr;
    if (soundArch->IsStreamer() != 0 || (keyFlags != nullptr && (*keyFlags & 4) != 0))
    {
        void* const block = g_StreamedHeap.Malloc();
        source = new (block) CStreamedSource(BlockFlagByte(block));
    }
    else if (keyFlags != nullptr && (*keyFlags & 2) != 0)
    {
        void* const block = g_Source3DHeap.Malloc();
        source = new (block) CSpatialSource(BlockFlagByte(block));
    }
    else
    {
        void* const block = g_SourceHeap.Malloc();
        source = new (block) CSoundSource(1, BlockFlagByte(block));
    }

    // With a key: flag bit 1 = key bit 3, bit 0 = key bit 0, m_AttenuationDB = the key's
    // attenuation, then SetPosition with the key's position (CSpatialSource: the world
    // position; the other classes: nothing). SetPosition takes a non-const pointer and only
    // reads it.
    if (playKey != nullptr)
    {
        unsigned char bits = source->Flags;
        bits = (unsigned char)((((*keyFlags >> 2) ^ bits) & 2u) ^ bits);
        bits = (unsigned char)(((*keyFlags ^ bits) & 1u) ^ bits);
        source->Flags = bits;
        source->SetAttenuationDBBits(playKey->AttenuationDB);
        source->SetPosition(const_cast<Vector*>(&playKey->Position));
    }
    source->StorePitch(soundArch->GetRandomPitch());

    int const extra = playKey != nullptr ? (int)playKey->Offset : 0;
    unsigned char ok = 0;
    if (altStart == 0)
        ok = source->Start(soundArch, extra);
    else
        ok = source->AltStart(soundArch);

    // The creation reference is released either way.
    if (ok != 0 && outHandle != nullptr)
    {
        source->AddRef();
        *outHandle = source;
    }
    source->Release();
    return ok;
}

unsigned char RestartClientStreamedSound(ISoundSource* handle, Archetype::ISound* arch, int offset)
{
    // CStreamedSource::Restart on a source the Gf script started.
    return static_cast<CStreamedSource*>(handle)->Restart(arch, offset);
}

// Retail: 0x004285f0
unsigned char PlayClientSoundArchIfIdle(Archetype::ISound* arch, SoundPlayKey const* playKey,
                                        ISoundSource** outHandle)
{
    int count = 0;
    for (CSoundSource* const source : g_PlayingSources)
    {
        if (static_cast<void*>(source->GetArch()) == arch)
            ++count;
    }
    if (count != 0)
        return 0;
    return PlayClientSoundArch(arch, playKey, outHandle, 0);
}

// Retail: 0x00428640
void PlayOrRewindClientSoundArch(Archetype::ISound* arch, SoundPlayKey const* playKey, ISoundSource** outHandle)
{
    for (CSoundSource* const source : g_PlayingSources)
    {
        if (static_cast<void*>(source->GetArch()) == arch)
        {
            source->SetStartOffset(0);
            return;
        }
    }
    PlayClientSoundArch(arch, playKey, outHandle, 0);
}

// Retail: 0x004285c0
void StopClientSoundArch(Archetype::ISound* arch)
{
    // The next node is loaded before the match test, so a source that Stop
    // unlinks does not break the walk; the head is re-read after the call.
    for (PlayingSourceList::Iterator it = g_PlayingSources.begin(); it != g_PlayingSources.end();)
    {
        CSoundSource* const source = *it;
        ++it;
        if (static_cast<void*>(source->GetArch()) == arch)
            source->Stop();
    }
}

// Retail: 0x00428000
int CountClientSoundArchSources(Archetype::ISound* arch)
{
    int count = 0;
    for (CSoundSource* const source : g_PlayingSources)
    {
        if (static_cast<void*>(source->GetArch()) == arch)
            count = count + 1;
    }
    return count;
}

// Retail: 0x00428550
void PauseAllClientSounds()
{
    // The next node is read after the call.
    for (PlayingSourceList::Iterator it = g_PlayingSources.begin(); it != g_PlayingSources.end(); ++it)
        (*it)->Pause();
}

// Retail: 0x00428580
void ResumePausedClientSounds()
{
    // The next node is read after the calls.
    for (PlayingSourceList::Iterator it = g_PlayingSources.begin(); it != g_PlayingSources.end(); ++it)
    {
        CSoundSource* const source = *it;
        if (source->IsPaused() != 0)
            source->Resume();
    }
}

// Retail: 0x00428ba0
unsigned char BindClientBackgroundMusic(ISoundSource** outSource)
{
    return BindSource(g_BackgroundMusic, outSource);
}

// Retail: 0x00428bc0
unsigned char BindClientBackgroundAmbient(ISoundSource** outSource)
{
    return BindSource(g_BackgroundAmbient, outSource);
}

// Retail: 0x004288e0
unsigned char SetClientBackgroundMusic(unsigned nicknameID, unsigned flags, float fade)
{
    return WriteBackgroundSource(&g_BackgroundMusic, nicknameID, flags, fade, 3);
}

// Retail: 0x00428a40
unsigned char SetClientBackgroundAmbient(unsigned nicknameID, unsigned flags, float fade)
{
    return WriteBackgroundSource(&g_BackgroundAmbient, nicknameID, flags, fade, 4);
}

// Helpers local to this file.
namespace
{
    // The shared body of FadeClientBackgroundMusic / FadeClientBackgroundAmbient. A target
    // above 1e8 is replaced by the ducking down_by of the audio mode (GetClientDuckingConfig);
    // a rate above 1e8 takes that mode's down_time as the fade time.
    void FadeBackgroundSource(CStreamedSource* source, float targetDB, float rate)
    {
        if (source == nullptr)
            return;
        float downBy = 0.f;
        float downTime = 0.f;
        GetClientDuckingConfig(&downBy, &downTime, nullptr);
        float target = targetDB;
        if ((double)targetDB > 100000000.0)
            target = downBy;
        if ((double)rate > 100000000.0)
        {
            source->SetFadeTime(downTime);
            source->SetFadeTargetDB(target);
            return;
        }
        float current = 0.f;
        source->GetAttenuation(&current);
        source->SetFade(target, (float)fabs((target - current) / rate));
    }
} // namespace

// Retail: 0x00428c50
void FadeClientBackgroundMusic(int unused, float targetDB, float rate)
{
    // unused is never read (callers pass 3).
    (void)unused;
    FadeBackgroundSource(g_BackgroundMusic, targetDB, rate);
}

// Retail: 0x00428d00
void FadeClientBackgroundAmbient(int unused, float targetDB, float rate)
{
    // unused is never read (callers pass 3).
    (void)unused;
    FadeBackgroundSource(g_BackgroundAmbient, targetDB, rate);
}

// Retail: 0x00428db0
void PushClientSoundDucking()
{
    // The first push arms the spaceflight duck from `ducking_spaceflight_down_time` /
    // `_down_by`, read directly, not through GetClientDuckingConfig, so the RTC pair is never
    // used here whatever the audio mode.
    if (g_DuckRefCount == 0)
    {
        g_DuckTimer = GetClientSpaceflightDuckDownTime();
        g_DuckTargetDB = GetClientSpaceflightDuckDownBy();
    }
    ++g_DuckRefCount;
}

// Retail: 0x00428de0
void PopClientSoundDucking()
{
    // Always `ducking_spaceflight_up_time`, even in RTC mode, as in the original.
    --g_DuckRefCount;
    if (g_DuckRefCount == 0)
    {
        g_DuckTargetDB = 0.f;
        g_DuckTimer = GetClientSpaceflightDuckUpTime();
    }
}

// Retail: 0x00428430
void StopAllClientSoundsExceptArch(Archetype::ISound* keepArch)
{
    if (g_BackgroundMusic != nullptr)
    {
        g_BackgroundMusic->Stop();
        g_BackgroundMusic->Release();
        g_BackgroundMusic = nullptr;
    }
    if (g_BackgroundAmbient != nullptr)
    {
        g_BackgroundAmbient->Stop();
        g_BackgroundAmbient->Release();
        g_BackgroundAmbient = nullptr;
    }
    // The next node is read before the call and the head re-read after it.
    for (PlayingSourceList::Iterator it = g_PlayingSources.begin(); it != g_PlayingSources.end();)
    {
        CSoundSource* const source = *it;
        ++it;
        if (static_cast<void*>(source->GetArch()) != keepArch)
            source->Stop();
    }
    if (DALib::g_Sound != nullptr)
        DALib::g_Sound->MixerTick(nullptr);
    g_DuckTargetDB = 0.f;
    g_DuckCurrentDB = 0.f;
    g_DuckRefCount = 0;
    g_DuckTimer = -1.f;
}

// Retail: 0x004284f0
void StopAllClientSounds()
{
    StopAllClientSoundsExceptArch(nullptr);
    if (g_AliveSoundSourceCount != 0)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: sound reference count leaks detected: %d sounds",
              g_SoundCpp, 0x4da, g_AliveSoundSourceCount);
    }
    // The original's shrink order.
    g_SourceHeap.Shrink();
    g_Source3DHeap.Shrink();
    g_StreamedHeap.Shrink();
}

// Retail: 0x0040f130
ICamera* GetClientSoundListenerObject()
{
    return g_SoundListenerObject;
}

// Retail: 0x0040f140
void SetClientSoundListenerObject(ICamera* cameraOrNull)
{
    g_SoundListenerObject = cameraOrNull;
}

// Retail: 0x00428040
void TickClientSoundMixer(ICamera* camera, float deltaSeconds)
{
    // The ranked count is reset first.
    g_MixerRankedCount = 0;

    // (1) The global ducking fade. A timer below zero means none (NaN runs). The timer drops by
    // deltaSeconds (stored as a float, the x87 value tested); NaN takes the blend, whose
    // remaining time is re-read from the stored float.
    if (!(g_DuckTimer < 0.f))
    {
        double const newTimer = (double)g_DuckTimer - (double)deltaSeconds;
        g_DuckTimer = (float)newTimer;
        if (!(newTimer > 0.0))
        {
            g_DuckTimer = -1.f;
            g_DuckCurrentDB = g_DuckTargetDB;
        }
        else
        {
            g_DuckCurrentDB = (float)DBBlend(g_DuckCurrentDB, g_DuckTargetDB,
                                                         deltaSeconds,
                                                         (double)g_DuckTimer);
        }
    }

    // (2) The listener. g_MixerListener is a function-local static in the original, zero until
    // first written. The velocity comes from g_SoundListenerObject, not the camera. With no
    // camera the manager's own listener position is read back.
    ISoundManager* const sound = DALib::g_Sound;
    if (camera != nullptr)
    {
        ICamera* const cam = camera;
        const Vector* const pos = cam->GetPosition();
        g_MixerListener = *pos;
        if (sound != nullptr)
        {
            sound->SetOrientationFromMatrix(cam->GetOrientation());
            sound->SetListenerPosition(&g_MixerListener);
            ICamera* const velSrc = g_SoundListenerObject;
            if (velSrc != nullptr)
            {
                Vector vel = {};
                velSrc->GetVelocity(&vel);
                sound->SetListenerVelocity(&vel);
            }
        }
    }
    else if (sound != nullptr)
    {
        sound->GetListenerPosition(&g_MixerListener);
    }

    // (3) The voice budget: MIXER_MAX_ENTRIES, or `max_submitted_sounds` when [AUDIO] is set --
    // the upper bound compared unsigned, the lower signed.
    unsigned maxVoices = MIXER_MAX_ENTRIES;
    if (GetGameOption(GAME_OPT_AUDIO_GROUP) != 0)
    {
        unsigned const submitted = (unsigned)GetMaxSubmittedSounds();
        if (submitted >= MIXER_MAX_ENTRIES)
            maxVoices = MIXER_MAX_ENTRIES;
        else if ((int)submitted < 8)
            maxVoices = 8;
        else
            maxVoices = submitted;
    }

    // (4) The audible sources: g_PlayingSources walked from the LAST node back to the first. A
    // score equal to MIXER_NO_SCORE (a NaN is ranked) or a full table takes the start latch
    // instead of a place in g_MixerRanked.
    PlayingSourceList::Iterator walk = g_PlayingSources.end();
    if (g_PlayingSources.begin() != walk)
    {
        do
        {
            --walk;
            CSoundSource* const source = *walk;
            if (source->IsPaused() != 0)
                continue;
            if (source->Update(&g_MixerListener, deltaSeconds) == 0)
                continue;
            unsigned char const flags = source->Flags;
            if ((flags & SOURCE_PLAYED) == 0)
                continue;
            if (!(source->GetMixerScale() == MIXER_NO_SCORE) && g_MixerRankedCount < MIXER_MAX_ENTRIES)
            {
                g_MixerRanked[g_MixerRankedCount] = source;
                ++g_MixerRankedCount;
            }
            else if ((flags & SOURCE_STARTED) == 0)
            {
                source->MarkStarted();
            }
        } while (walk != g_PlayingSources.begin());
    }

    // (5) With a g_SoundManager: VC6 std::sort by score, the count cut to the voice budget, the
    // start latch for every ranked source, then the table to ISoundManager::ReplaceAttachedList.
    if (DALib::g_Sound != nullptr)
    {
        Vc6Sort::Sort(g_MixerRanked, g_MixerRanked + g_MixerRankedCount, MixerRanksBefore());
        if (g_MixerRankedCount > maxVoices)
            g_MixerRankedCount = maxVoices;
        for (unsigned index = 0; index < g_MixerRankedCount; ++index)
        {
            CSoundSource* const source = g_MixerRanked[index];
            if ((source->Flags & SOURCE_STARTED) == 0)
                source->MarkStarted();
        }
        DALib::g_Sound->ReplaceAttachedList(reinterpret_cast<void**>(g_MixerRanked),
                                          g_MixerRankedCount);
        DALib::g_Sound->MixerTick(nullptr);
    }

    // (6) The retirement: finished, unpaused sources are stopped.
    for (PlayingSourceList::Iterator it = g_PlayingSources.begin(); it != g_PlayingSources.end();)
    {
        CSoundSource* const source = *it;
        ++it;
        if (source->IsPaused() == 0 && source->IsFinished() != 0)
            source->Stop();
    }
}

// Retail: 0x0042b5e0
int CreateSoundArchWav(Archetype::ISound* arch, IFileSystem* parentFs)
{
    // One function for both archetype kinds: CClientSoundArch and CVoiceMsg differ only in what
    // GetFileName / Is2d / IsPitchBendable return.
    if (DALib::g_Sound == nullptr || DALib::g_DataFileSystem == nullptr)
        return -1;

    char const* const relPath = arch->GetFileName();

    // The wav is opened as its own IFileSystem ("FileSystem", UTF inside parentFs or DOS
    // through DALib::g_DataFileSystem) and that component, not a path, goes to
    // ISoundManager::CreateArchetypeFromWav. This is what lets a CVoiceMsg read its wav out of
    // the profile .utf.
    void* childFs = nullptr;
    int smID = -1;
    if (OpenWavFileSystem(relPath, parentFs, &childFs) != 0)
    {
        // Falls through to the "failed to create" dump below too.
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Sound filename \"%s\" not found.\n",
              g_SoundArchCpp, 0x227, relPath);
    }
    else
    {
        // A USE_3D_SOUNDS value below 1.0f turns 3D sounds off.
        bool const no3DSounds = GetPerfOptionSlot(PERF_SLOT_USE3D_SOUNDS) < 1.f;
        // Is2d is called even when 3D sounds are off.
        unsigned char const is2d = arch->Is2d();
        unsigned flags = (is2d != 0 || no3DSounds) ? (SOUND_ARCH_MUTE3D_AT_MAX_DISTANCE | SOUND_ARCH_PAN)
                                                      : (SOUND_ARCH_MUTE3D_AT_MAX_DISTANCE | SOUND_ARCH3D);
        bool const pitchBendOn = GetGameOption(GAME_OPT_AUDIO_GROUP) != 0 &&
                                  GetGameOption(GAME_OPT_PITCH_BEND_SOUNDS) != 0;
        // IsPitchBendable is always called.
        unsigned char const bendable = arch->IsPitchBendable();
        if (bendable != 0 && pitchBendOn)
            flags |= SOUND_ARCH_FREQUENCY;
        smID = DALib::g_Sound->CreateArchetypeFromWav(static_cast<IDAComponent*>(childFs), flags);
    }

    if (smID == -1)
    {
        g_Fdump(FDUMP_WARNING,
              "%s(%d) : *** WARNING: Failed to create archetype for sound filename \"%s\"\n",
              g_SoundArchCpp, 0x22b, relPath);
    }

    ReleaseComponent(childFs);
    return smID;
}

void DestroyClientSoundWav(int smArchID)
{
    // The tail of CVoiceMsg::Release, which has already tested m_SmArchID against -1.
    DALib::g_Sound->DestroyArchetype(smArchID);
}

// Helpers local to this file.
namespace
{
    // The shared body of the audio_* option callbacks: a 0..1 slider becomes 10*log2(x),
    // floored at -96 dB (the threshold 0.0012886 is exactly 2^-9.6).
    float LinearToOptionDB(float linear)
    {
        // Unordered takes -96 too.
        if (!(linear > 0.0012886f))
            return -96.f;
        // 10 / ln 2.
        return (float)(log((double)linear) * 14.426950454711914);
    }
} // namespace

// Retail: 0x00428e00
void SetClientAudioMusicVolume(float linear)
{
    g_AudioMusicDB = LinearToOptionDB(linear);
}

// Retail: 0x00428e30
void SetClientAudioAmbientVolume(float linear)
{
    g_AudioAmbientDB = LinearToOptionDB(linear);
}

// Retail: 0x00428e60
void SetClientAudioSfxVolume(float linear)
{
    g_AudioSfxDB = LinearToOptionDB(linear);
}

// Retail: 0x00428e90
void SetClientAudioInterfaceVolume(float linear)
{
    g_AudioInterfaceDB = LinearToOptionDB(linear);
}

// Retail: 0x00428ec0
void SetClientAudioVoiceVolume(float linear)
{
    g_AudioVoiceDB = LinearToOptionDB(linear);
}

Archetype::ISound* GetClientSoundSourceArch(ISoundSource* source)
{
    // The archetype Start stored. No null test.
    return static_cast<CSoundSource*>(source)->GetArch();
}

Archetype::ISound* GetClientSoundArchLinked(Archetype::ISound* arch)
{
    return arch->GetLinked();
}

float GetClientSoundArchRandomPitch(Archetype::ISound* arch)
{
    return arch->GetRandomPitch();
}

unsigned GetClientSoundArchID(Archetype::ISound* arch)
{
    // The nickname id. No null test.
    return static_cast<CClientSoundArch*>(arch)->GetNicknameID();
}

// The `sound_level_of_detail` option callback: store the new level, then re-resolve the lod
// link of every registered archetype in id order.
// Retail: 0x0042ac30
void SetClientSoundLOD(int lod)
{
    if (lod == g_SoundLOD)
        return;
    g_SoundLOD = lod;
    std::map<unsigned, CClientSoundArch*>::iterator it = g_SoundArchs.begin();
    for (; it != g_SoundArchs.end(); ++it)
        it->second->ResolveLOD(g_SoundLOD);
}

// Retail: 0x00429ea0
void SetClientSoundSourceCone(ISoundSource* sourcePtr, float innerAngle, float outerAngle)
{
    // Not virtual; called directly. No test of the source.
    CSpatialSource* const source =
        static_cast<CSpatialSource*>(sourcePtr);
    source->SetConeAngles(innerAngle, outerAngle);
}

// Retail: 0x00429f10
void SetClientSoundSourceConeOutsideVolume(ISoundSource* sourcePtr, float volume)
{
    // No test of the source.
    CSpatialSource* const source =
        static_cast<CSpatialSource*>(sourcePtr);
    source->SetConeOutsideVolume(volume);
}

void SetClientSoundSourceType(ISoundSource* sourcePtr, int type)
{
    // A plain store into the source's Type (the comm HUD). No null test: the callers only
    // reach it after a successful PlayClientSoundArch.
    static_cast<CSoundSource*>(sourcePtr)->Type = type;
}

// Retail: 0x00427940
bool ClientSoundFadeDB(float fromDB, float toDB, float dt, float* remaining, float* outDB)
{
    if (*remaining < 0.0f)
        return false;

    // Stored as a float, the x87 value kept for the test.
    double const newRemaining = (double)(*remaining) - (double)dt;
    *remaining = (float)newRemaining;
    if (!(newRemaining > 0.0))
    {
        *remaining = -1.0f;
        *outDB = toDB;
        return true;
    }

    // ln(10) / 10 as a float.
    double const k = (double)0.230258509516716f;
    double const from = exp((double)fromDB * k);
    double const to = exp((double)toDB * k);
    double const linear =
        from + (to - from) * ((double)dt / (newRemaining + (double)dt));

    // 10^-9.6 as a float; NaN takes -96 too.
    if (!(linear > (double)(2.5118898627773945e-10f)))
    {
        *outDB = -96.0f;
        return true;
    }
    *outDB = (float)(log10(linear) * 10.0);
    return true;
}
