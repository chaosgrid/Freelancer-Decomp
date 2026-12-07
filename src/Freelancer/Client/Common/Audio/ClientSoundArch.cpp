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

#include "Core/PerfOptions.h"

#include "Space/Effects/ClientEquipFX.h" // EquipFXListNode / FClientEquip (CliThrusterSound, FUN_0052f110)
#include "Common/Heap.h"
#include "Space/Objects/EquippedObj.h"  // CClientEquippedObj (CliThrusterSound +0x30)
#include "Common/Equip.h"   // CEquip
#include "Common/Object.h"  // CObject
#include "Common/Csys.h"
#include "Common/Constants.h"
#include "Space/PlayerSpawn.h"    // GetPlayerConnectionID (DAT_00673344), GetPlayerCharacterID
#include "Space/Cameras/SpaceCamera.h"    // IsFirstPersonCameraCurrent (FUN_0054bc80)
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
#include "Core/GameOptions.h"   // GetGameOption (FUN_005792b0)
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
    // s_E:\FL\Scratch\Source\Client\cmn\SoundArch.cpp (the FDUMP file of every SoundArch.cpp
    // message).
    char const g_SoundArchCpp[] = "E:\\FL\\Scratch\\Source\\Client\\cmn\\SoundArch.cpp";
    static const float DEFAULT_RANGE_MIN = 50.f;
    static const float DEFAULT_RANGE_MAX = 300.f;
    static const unsigned DEFAULT_FLAGS = 0x10000000;

    // CClientSoundArch::Flags (+0x18). The low word holds the attenuation byte (dB, signed) and
    // the random pitch range byte; bits 16..19 the source type (SoundSourceType), 20 / 21 the
    // "persistent" key (space / gameflow).
    enum SoundArchFlag : unsigned
    {
        SOUND_ARCH_PERSIST_SPACE = 0x100000,     // persistent = space
        SOUND_ARCH_PERSIST_GAMEFLOW = 0x200000,  // persistent = gameflow
        SOUND_ARCH_PITCH_BENDABLE = 0x1000000,   // slot 13, ini key pitch_bendable
        SOUND_ARCH_RANDOM_PITCH = 0x2000000,     // slot 11 returns a random pitch, set by crv_pitch
        SOUND_ARCH_STREAMER = 0x4000000,        // slot 9, ini key streamer
        SOUND_ARCH2D = 0x8000000,              // slot 10, ini key is_2d
        SOUND_ARCH_LOD_RESOLVED = 0x20000000     // ResolveLOD has run
    };

    // Archetype::SoundImpl (vtable 0x005ca36c, 15 slots of Archetype::ISound). Slots 0, 3, 4, 5
    // and 11 ask slot 12 for the lod link and, when it is another archetype, hand the call on to
    // that archetype's same slot; both calls go through the table.
    struct CClientSoundArch : Archetype::ISound
    {
        CClientSoundArch();

        int GetSmArchID() override;               // 0  FUN_0042bee0
        char const* GetFileName() override;       // 1  LAB_0042adc0
        unsigned GetSourceType() override;        // 2  LAB_0042add0
        unsigned char Acquire() override;         // 3  FUN_0042b840
        int Release() override;                   // 4  FUN_0042b8a0
        int GetUseCount() override;               // 5  FUN_0042b910
        int GetAttenuation() override;            // 6  LAB_0042ade0
        float GetRangeMin() override;             // 7  FUN_0042adf0
        float GetRangeMax() override;             // 8  LAB_0042ae00
        unsigned char IsStreamer() override;      // 9  LAB_0042ae10
        unsigned char Is2d() override;            // 10 LAB_0042ae20
        float GetRandomPitch() override;          // 11 LAB_0042bf10
        Archetype::ISound* GetLinked() override;  // 12 FUN_0042bf70
        unsigned char IsPitchBendable() override; // 13 LAB_0042ae30
        // 14 LAB_004b5010.
        int GetPriority() override { return 0; }

        // FUN_0042bf90.
        void ResolveLOD(int lod);
        // FUN_0042bc70.
        bool Redefine(CClientSoundArch* src, bool force);
        // FUN_0042b940.
        bool ParseValue(INIReader& reader);
        static CClientSoundArch* Register(CClientSoundArch* arch, bool force);

        unsigned GetNicknameID() const { return m_NicknameID; }
        char* GetFile() const { return m_File; }
        // The stored range ends (the non-virtual reads of m_RangeMin / m_RangeMax).
        float GetStoredRangeMin() const { return m_RangeMin; }
        float GetStoredRangeMax() const { return m_RangeMax; }
        unsigned GetFlags() const { return m_Flags; }
        void SetFlags(unsigned flags) { m_Flags = flags; }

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
        // The field copy of both arms of FUN_0042bc70 (inlined there).
        void CopyFields(CClientSoundArch* src);
        // The `type =` table walk of FUN_0042b940 (inlined there).
        bool ParseType(char const* value);

        struct LayoutCheck;

        unsigned m_NicknameID;
        char* m_File;
        int m_SmArchID;
        float m_RangeMin;
        float m_RangeMax;
        unsigned m_Flags;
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
        static_assert(offsetof(CClientSoundArch, m_Flags) == 0x18, "flags @ +0x18");
        static_assert(offsetof(CClientSoundArch, m_LOD) == 0x1C, "lod @ +0x1C");
        static_assert(offsetof(CClientSoundArch, m_Linked) == 0x24, "linked @ +0x24");
        static_assert(offsetof(CClientSoundArch, m_UseCount) == 0x2A, "use @ +0x2A");
    };

    struct CSoundSource;

    // One node of Sound.cpp's playing-source list DAT_00667c70: a VC6 std::list<Sound::Source*>
    // node {next, prev, value}, 0xc bytes from operator new (the list's _Buynode FUN_0042a7e0).
    // A playing source keeps its own node at +0x2c, which is how slot 5 (IsActive) answers and
    // how Stop unlinks in O(1).
    struct PlayingSourceNode
    {
        PlayingSourceNode* Next;
        PlayingSourceNode* Prev;
        CSoundSource* Value;
    };

    // DAT_00667c6c (the allocator byte) / DAT_00667c70 (head node) / DAT_00667c74 (size). The
    // constructor is the static initializer LAB_004278a0, the destructor its atexit handler
    // LAB_004278e0.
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

    // CSoundSource::Flags (+0x0C).
    enum SoundSourceFlag : unsigned char
    {
        SOURCE_LOOP = 0x01,
        SOURCE_COCKPIT = 0x02,       // belongs to the cockpit / interior mix
        SOURCE_PLAYED = 0x04,        // played through the g_SoundManager (an archetype reference held)
        SOURCE_STARTED = 0x08,
        SOURCE_TICK_LATCHED = 0x10    // m_StartTick holds a tick count, not an offset
    };

    // Sound::Source (vtable 0x005c9fac), retail sizeof 0x30. The size is behavioural: the Heap
    // pool DAT_00667a44 has that element size and FUN_00428f80 / FUN_00428fc0 dispatch on it.
    // Sound::StreamedSource (0x40) and Sound::Source3D (0x64) derive from it below.
    struct CSoundSource : ISoundSource
    {
        // FUN_00429040(bBit2). OldFlags is the flag byte the allocation already held: retail
        // keeps its top three bits (AND 0xe0) and the pools do not clear memory.
        CSoundSource(unsigned char bit2, unsigned char oldFlags);

        // 43 slots, src/include/SoundManager/SoundManager.h.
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
        // Slots 12 and 15..18 are the 3D block. In retail the base class does NOT implement
        // them: Sound::Source and Sound::StreamedSource carry the shared "unsupported" stubs
        // (LAB_0044fce0 for slot 15, LAB_00454190 for the rest), and only Sound::Source3D has
        // bodies. CSpatialSource overrides all five below.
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
            m_Flags = (unsigned char)((m_Flags & ~SOURCE_LOOP) | (looping & 1u));
        }
        // Slots 35..37 in the Sound::Source and Sound::StreamedSource tables are the imported
        // do-nothings IDPMsgHandler::OnAddHost (RET 4, slots 35 and 36) and
        // IDPMsgHandler::OnReceive (RET 8, slot 37); only Sound::Source3D has bodies.
        unsigned long __thiscall SetPosition(void* /*Arg*/) override { return 0; }
        void __thiscall SetVelocity(const Vector* /*Velocity*/) override {}
        void __thiscall SetPose(int /*AttachHandle*/, const Transform* /*Transform*/) override {}
        void __thiscall SetPitch(float newPitch) override;
        // FUN_00450870: not attached.
        int __thiscall GetAttachHandle() override { return -1; }

        // FUN_0044fd00.
        unsigned char __thiscall IsFadedOut() override { return 0; }
        void* __thiscall ScalarDeletingDestructor(unsigned char deleteFlag) override;
        // FUN_00429690 (RET 8): slot 31 with the listener, then the negation of slot 29. The
        // time step is not read.
        unsigned char __thiscall Update(const Vector* listener, float /*DeltaSeconds*/) override
        {
            ComputeMixerScore(listener);
            return IsFinished() == 0 ? 1u : 0u;
        }

        // The stop path once the source is known to be playing (inlined in FUN_004293e0,
        // FUN_004290a0, FUN_00429140 and FUN_0042a0c0).
        void StopLinked();
        // FUN_00429140 -- the Sound::Source destructor body every slot 41 runs.
        void Teardown();

        int GetType() const { return m_Type; }
        void SetType(int value) { m_Type = value; }
        unsigned char GetFlags() const { return m_Flags; }
        void SetFlags(unsigned char value) { m_Flags = value; }
        // m_Pitch (SetPitch is the slot 38 setter).
        void StorePitch(float value) { m_Pitch = value; }
        Archetype::ISound* GetArch() const { return m_Arch; }
        // The play key's attenuation copied as bits.
        void SetAttenuationDBBits(float const& bits) { BitCopy(m_AttenuationDB, bits); }
        float GetMixerScale() const { return m_MixerScale; }

    private:
        int m_Type;                     // +0x04  category (0 sfx, 1 interface, 2/5 voice, 3 music, 4 ambient)

    protected:
        int m_PauseTick;                // +0x08  0 = running; slot 26 stores the tick, slot 27 clears
        unsigned char m_Flags;          // +0x0C  1 loop, 2 cockpit, 4 g_SoundManager-played, 8 started, 0x10 tick latched

    private:
        float m_Pitch;                  // +0x10
        int m_StartTick;                // +0x14
        Archetype::ISound* m_Arch;      // +0x18  SoundImpl or VoiceMsg -- only ever used through the table

    protected:
        float m_AttenuationDB;          // +0x1C  the per-source dB (play key +0x14, slot 32)
        float m_Pan;                    // +0x20

    private:
        int m_RefCount;                 // +0x24
        float m_MixerScale;             // +0x28  the mixer score slot 31 writes
        PlayingSourceNode* m_ListNode; // +0x2C  this source's node in DAT_00667c70, null when idle
    };

    // DAT_00667cc0 -- SoundArch.cpp's archetype registry: a VC6 std::set<SoundArch> ordered by
    // the nickname id at +0x04 (unsigned compare, FUN_0042c300), head
    // DAT_00667cc4, size DAT_00667cd0. Built by the static initializer FUN_0042aac0, emptied by
    // FUN_0042b4d0 and destroyed through atexit FUN_0042aae0. Retail holds each SoundArch by
    // value inside its node; the port keeps it on the heap under the same key. Entries are only
    // ever removed at shutdown, so the addresses are equally stable, and the in-order walks
    // (FUN_0042ac30 / FUN_0042acb0 / FUN_0042ad30) see the same ascending-id order.
    std::map<unsigned, CClientSoundArch*> g_SoundArchs;

    // --- Sound.cpp: the source family ---

    // DAT_00667c70 -- every started source, in start order (Start pushes at the back).
    // Declared before the three pools so it is built first, as in retail's initializer table
    // (0x0060f144 LAB_004278a0, then the pools).
    PlayingSourceList g_PlayingSources;

    // The three Common.dll Heap pools of Sound.cpp, {element size, 0, -1, 0} each, built by
    // the static initializers LAB_00428ef0 / LAB_00428f20 / LAB_00428f50 (the Heap ctor
    // inlined). FUN_00428f80 / FUN_00428fc0 dispatch on the element size; FUN_004284f0 shrinks
    // all three.
    Heap g_SourceHeap(0x30, -1);   // DAT_00667a44 -- Sound::Source
    Heap g_Source3DHeap(0x64, -1); // DAT_00667a34 -- Sound::Source3D
    Heap g_StreamedHeap(0x40, -1); // DAT_00667a24 -- Sound::StreamedSource

    // DAT_00667cbc — live Sound::Source instance count (ctor INC / dtor DEC; FUN_004284f0 warns if != 0).
    int g_AliveSoundSourceCount = 0;

    // DAT_006164dc — FUN_0040f130 / FUN_0040f140. Mixer uses GetVelocity (+0x48) for SM slot 16.
    ICamera* g_SoundListenerObject = nullptr;

    // A stream handle of IStreamer2::CreateStream counts only when it is neither 0 nor -1
    // (retail tests both everywhere).
    bool IsStreamHandle(void* handle)
    {
        return handle != nullptr && handle != reinterpret_cast<void*>((intptr_t)(-1));
    }

    // Sound::StreamedSource (vtable 0x005ca05c), retail sizeof 0x40 (pool DAT_00667a24): a
    // source that plays through IStreamer2 instead of a g_SoundManager buffer. Against
    // Sound::Source's table it replaces slots 22..27, 29, 32..34, 40, 41 and 42.
    struct CStreamedSource : CSoundSource
    {
        // FUN_00428850.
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
        void* __thiscall ScalarDeletingDestructor(unsigned char deleteFlag) override;
        unsigned char __thiscall Update(const Vector* listener, float deltaSeconds) override;

        // FUN_0042a420 -- the stream's volume from the dB terms.
        void ApplyVolume();
        // FUN_0042a2a0 -- start Arch on the open stream at Offset.
        unsigned char Restart(Archetype::ISound* arch, int offset);

        void SetFadeTargetDB(float value) { m_FadeTargetDB = value; }
        void SetFadeTime(float value) { m_FadeTime = value; }
        // A fade to TargetDB over Time seconds.
        void SetFade(float targetDB, float time)
        {
            m_FadeTargetDB = targetDB;
            m_FadeTime = time;
        }
        // The background slot lets go of the source: a fade to TargetDB over Time seconds,
        // marked as fading out.
        void BeginFadeOut(float targetDB, float time)
        {
            m_FadeTargetDB = targetDB;
            m_FadeTime = time;
            m_FadeOut = 1;
        }

    private:
        void* m_StreamHandle;     // +0x30  IStreamer2 handle (0 / -1 = none)
        float m_FadeTargetDB;     // +0x34  the dB the fade runs to
        float m_FadeTime;         // +0x38  seconds left of the fade, -1 = no fade
        unsigned char m_FadeOut; // +0x3C  set when the background slot let go of this source
    };

    // DAT_00667cb0 / DAT_00667cb4 -- the background music and ambience. FUN_004288e0 stores the
    // __RTDynamicCast of its play handle to Sound::StreamedSource here.
    CStreamedSource* g_BackgroundMusic = nullptr;
    CStreamedSource* g_BackgroundAmbient = nullptr;

    // Sound::Source3D (vtable 0x005c9efc), retail sizeof 0x64 (pool DAT_00667a34). Slot 6 ("is
    // this 3D") is answered by the table the object carries: LAB_0043d8e0 returns true and sits
    // only here.
    struct CSpatialSource : CSoundSource
    {
        // FUN_00428790.
        explicit CSpatialSource(unsigned char oldFlags);

        unsigned char DACOM_API Is3d() override { return 1; }

        // The five slots only Sound::Source3D implements.
        Genresult DACOM_API GetPosition(Vector* out) override;
        Genresult DACOM_API GetConeAngles(unsigned long* inside,
                                          unsigned long* outside) override;
        Genresult DACOM_API GetConeOrientation(Vector* out) override;
        Genresult DACOM_API GetConeOutsideVolume(float* out) override;
        Genresult DACOM_API GetVelocity(Vector* out) override;
        // Slot 35 (+0x8c), LAB_00429ca0: the world position setter (see the body).
        unsigned long __thiscall SetPosition(void* arg) override;
        void __thiscall SetVelocity(const Vector* velocity) override;
        void __thiscall SetPose(int attachHandle, const Transform* pose) override;
        // LAB_00428810 -- slot 39.
        int __thiscall GetAttachHandle() override { return m_Source3DID; }
        void* __thiscall ScalarDeletingDestructor(unsigned char deleteFlag) override;

        // LAB_0042a020 (RET 8).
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

        // The cone gate of the cone getters (inlined in each).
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
        float m_Spatial[12]; // +0x30..+0x5c: pos [0..2], cone direction [3..5] (1.0 at [5]),
                           // velocity [6..8], cone inner [9], outer [10] (360), outside volume [11]
        int m_Source3DID;    // +0x60  attached engine instance, -1 = free
    };

    // --- Sound.cpp globals ---

    // Master volume per source category, in dB. Retail keeps these in zero-initialised .data
    // (= 0 dB = unity) and only the audio_* user options ever write them, through
    // LAB_00428e00 / e30 / e60 / e90 / ec0.
    float g_AudioVoiceDB = 0.f;     // DAT_00667c78 (audio_voice)     — types 2 and 5
    float g_AudioInterfaceDB = 0.f; // DAT_00667c7c (audio_interface) — type 1
    float g_AudioSfxDB = 0.f;       // DAT_00667c80 (audio_sfx)       — type 0
    float g_AudioAmbientDB = 0.f;   // DAT_00667c84 (audio_ambient)   — type 4
    float g_AudioMusicDB = 0.f;     // DAT_00667c88 (audio_music)     — type 3

    // DAT_00667ce4 — the current sound level of detail, written by the `sound_level_of_detail`
    // option (LAB_005b4bd0 → FUN_0042ac30). 0 = "no lod", which is what the port starts from.
    int g_SoundLOD = 0;
    // DAT_00667cd4 = CreateID("NONE"): a lod slot naming NONE resolves to *no* archetype.
    // Static initializer LAB_0042aaa0, so it holds the id from load time; the only reader is
    // FUN_0042bf90.
    unsigned const SOUND_NONE_ID = CreateID("NONE");

    // FUN_00428040 mixer state (Sound.cpp globals).
    float g_DuckTargetDB = 0.f;   // DAT_00667ca0
    float g_DuckCurrentDB = 0.f;  // _DAT_00667ca4
    int g_DuckRefCount = 0;       // DAT_00667ca8
    float g_DuckTimer = -1.f;     // _DAT_00610904
    Vector g_MixerListener = {0.f, 0.f, 0.f};   // _DAT_00667c5c/60/64
    static const unsigned MIXER_MAX_ENTRIES = 0x80;
    CSoundSource* g_MixerRanked[MIXER_MAX_ENTRIES] = {}; // DAT_00667a58
    unsigned g_MixerRankedCount = 0;                    // DAT_00667cb8

    // Retail returns 0xfffffff9 ("no value") from the ISoundSource getters.
    static const Genresult GR_NO_VALUE = (Genresult)0xfffffff9;
    // DAT_00667c58 / DAT_00667a20 (FUN_00429020 writes 0x7f7fffff).
    static const float MIXER_NO_SCORE = FLT_MAX;
    // DAT_005ca16c / DAT_005ca210 — the silence floor every dB path clamps to.
    static const float SILENCE_DB = -96.f;

    void ReleaseComponent(void* component);

    // s_E:\FL\Scratch\Source\Client\cmn\Sound.cpp (0x005c9ec8) and ...\Sound.h (0x005ca108).
    char const g_SoundCpp[] = "E:\\FL\\Scratch\\Source\\Client\\cmn\\Sound.cpp";
    char const g_SoundH[] = "E:\\FL\\Scratch\\Source\\Client\\cmn\\Sound.h";

    // FUN_0042b030's field defaults.
    CClientSoundArch::CClientSoundArch()
        : m_NicknameID(0), m_File(nullptr), m_SmArchID(-1), m_RangeMin(DEFAULT_RANGE_MIN),
          m_RangeMax(DEFAULT_RANGE_MAX), m_Flags(DEFAULT_FLAGS), m_Linked(nullptr), m_UnlinkedUseCount(0),
          m_UseCount(0), m_RefCount(1)
    {
        m_LOD[0] = 0;
        m_LOD[1] = 0;
        m_Nickname[0] = '\0';
    }

    int CClientSoundArch::GetSmArchID()
    {
        // FUN_0042bee0.
        if (GetLinked() == this)
            return m_SmArchID;
        if (m_Linked != nullptr)
            return m_Linked->GetSmArchID();
        return -1;
    }

    char const* CClientSoundArch::GetFileName()
    {
        // LAB_0042adc0.
        return m_File;
    }

    unsigned CClientSoundArch::GetSourceType()
    {
        // LAB_0042add0.
        return (m_Flags >> 16) & 0xf;
    }

    int CClientSoundArch::GetUseCount()
    {
        // FUN_0042b910: own count when slot 12 is this, the link's slot 5 when linked, else the
        // signed word at +0x28.
        if (GetLinked() == this)
            return (short)m_UseCount;
        if (m_Linked != nullptr)
            return m_Linked->GetUseCount();
        return (short)m_UnlinkedUseCount;
    }

    int CClientSoundArch::GetAttenuation()
    {
        // LAB_0042ade0: signed byte.
        return (signed char)(m_Flags & 0xff);
    }

    float CClientSoundArch::GetRangeMin()
    {
        // LAB_0042adf0.
        return m_RangeMin;
    }

    float CClientSoundArch::GetRangeMax()
    {
        // LAB_0042ae00.
        return m_RangeMax;
    }

    unsigned char CClientSoundArch::IsStreamer()
    {
        // LAB_0042ae10.
        return (unsigned char)((m_Flags >> 26) & 1);
    }

    unsigned char CClientSoundArch::Is2d()
    {
        // LAB_0042ae20.
        return (unsigned char)((m_Flags >> 27) & 1);
    }

    // LAB_0042bf10 — arch slot 11 is not a range but a *random pitch* offset: when flag
    // 0x2000000 is set and the pitch byte (Flags >> 8) is positive, retail returns
    // rand() % (2N+1) - N. Lod-linked archetypes delegate to the linked archetype.
    float CClientSoundArch::GetRandomPitch()
    {
        // The pitch byte +0x19 is signed; the modulo is signed IDIV.
        if (GetLinked() != this)
        {
            if (m_Linked == nullptr)
                return 0.f;
            return m_Linked->GetRandomPitch();
        }
        if ((m_Flags & SOUND_ARCH_RANDOM_PITCH) == 0)
            return 0.f;
        int const pitchRange = (signed char)((m_Flags >> 8) & 0xff);
        if (pitchRange <= 0)
            return 0.f;
        return (float)(rand() % (2 * pitchRange + 1) - pitchRange);
    }

    unsigned char CClientSoundArch::IsPitchBendable()
    {
        // LAB_0042ae30.
        return (unsigned char)((m_Flags >> 24) & 1);
    }

    // FUN_00429950 — extra attenuation from the current audio mode (DAT_00667cac). Flag 2 on
    // the source marks it as belonging to the cockpit/interior mix.
    float SourceModeDB(CSoundSource const* source, int mode)
    {
        if (mode == CLIENT_AUDIO_MODE_HUD && (source->GetFlags() & SOURCE_COCKPIT) == 0)
            return GetClientCockpitAttenuation(); // _DAT_00667c9c
        if (mode == CLIENT_AUDIO_MODE_SPACE && (source->GetFlags() & SOURCE_COCKPIT) != 0)
            return -1e10f;
        return 0.f;
    }

    // The category switch FUN_004299e0 and FUN_0042a420 inline, the same one LAB_00429450
    // reaches through FUN_00429950. Source type (+0x4) picks the audio_* master volume;
    // sfx / music / ambient / voice-5 add the ducking offset DAT_00667ca4 at x87 precision
    // (double here), interface and voice-2 do not. The audio-mode term is 0, DAT_00667c9c or -1e10 (DAT_005ca238): HUD mode
    // without flag 2 / space mode with flag 2 for sfx and ambient; space mode alone for interface, where
    // it also drops the master volume. Types above 5 contribute nothing.
    void SourceCategoryDB(CSoundSource const* source, double* outBase, double* outMode)
    {
        int const mode = GetClientAudioMode();
        double base = 0.0;
        double modeDB = 0.0;
        bool duck = false;
        switch (source->GetType())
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
            base = base + (double)g_DuckCurrentDB; // _DAT_00667ca4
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

    // LAB_0044fce0 -- slot 0 of all three source tables: a source answers no interface query
    // and writes nothing to Out.
    Genresult DACOM_API CSoundSource::QueryInterface(const char* /*Iid*/, void** /*Out*/)
    {
        return GR_NO_VALUE;
    }

    unsigned long DACOM_API CSoundSource::AddRef()
    {
        ++m_RefCount;
        return (unsigned long)m_RefCount;
    }

    unsigned long DACOM_API CSoundSource::Release()
    {
        // FUN_00429c70 -- no floor; at exactly zero, slot 41 (the scalar deleting destructor;
        // CliThrusterSound overrides it). The destructor of a still-playing source releases the
        // list's reference once more (FUN_004290a0) and so takes the count below zero -- no
        // second destroy.
        --m_RefCount;
        int const remaining = m_RefCount;
        if (remaining == 0)
            ScalarDeletingDestructor(1);
        return (unsigned long)remaining;
    }

    // FUN_004298f0 -- slot 4. Retail's slot 4 calls slot 3 and then hands back this+0x14, the
    // tick the sound started on (ISoundManager::OneShotAlreadyExpired reads it).
    unsigned long DACOM_API CSoundSource::GetStartTick()
    {
        if ((m_Flags & SOURCE_TICK_LATCHED) == 0)
            MarkStarted();
        return (unsigned long)m_StartTick;
    }

    // FUN_00429910 -- slot 5: the source has a node in DAT_00667c70.
    unsigned char DACOM_API CSoundSource::IsActive()
    {
        return m_ListNode != nullptr ? 1u : 0u;
    }

    // Slot 6: LAB_0043d8e0 ("return true") only sits in the Sound::Source3D vtable; plain and
    // streamed sources get FUN_0053f330 ("return false"). CSpatialSource overrides it.
    unsigned char DACOM_API CSoundSource::Is3d()
    {
        return 0;
    }

    unsigned char DACOM_API CSoundSource::IsLooping()
    {
        return (unsigned char)(m_Flags & 1);
    }

    // LAB_00429940 -- slot 8: the archetype's slot 0. No test of the archetype.
    int DACOM_API CSoundSource::GetArchID()
    {
        return m_Arch->GetSmArchID();
    }

    // FUN_004299e0 (RET 8) — the volume the g_SoundManager applies to the instance, in dB. No
    // archetype: *Out = 0 and 0xfffffff9. Summed on the x87; only "greater" clamps to 0.0 and
    // only "less" to -96 (DAT_005ca16c), so NaN passes. No test of Out.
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

    // FUN_00429b80 (RET 8) — slot 10: the random pitch latched at play time (+0x10), but only
    // for archetypes that declared themselves pitch-bendable (slot 13). Only an exact 0.0 is
    // rejected (a NaN pitch is handed out). No test of Out.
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

    // LAB_00429330 (RET 4) -- slot 32: clamp to -96.0 (double DAT_005ca210) .. 0.0; NaN passes.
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
        // Retail ftol returns low32 of int64 truncation; invalid conversions have low32 zero.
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

    // Slot 12 in the two non-3D vtables is LAB_00454190, "unsupported". Same for 15..18.
    // The mixer guards all five with Is3d(), so a flat source is never asked.
    Genresult DACOM_API CSoundSource::GetPosition(Vector* /*Out*/)
    {
        return GR_NO_VALUE;
    }

    Genresult DACOM_API CSoundSource::GetConeAngles(unsigned long* /*Inside*/,
                                                    unsigned long* /*Outside*/)
    {
        return GR_NO_VALUE;
    }

    Genresult DACOM_API CSoundSource::GetConeOrientation(Vector* /*Out*/)
    {
        return GR_NO_VALUE;
    }

    Genresult DACOM_API CSoundSource::GetConeOutsideVolume(float* /*Out*/)
    {
        return GR_NO_VALUE;
    }

    Genresult DACOM_API CSoundSource::GetVelocity(Vector* /*Out*/)
    {
        return GR_NO_VALUE;
    }

    // DAT_00667c98 — lazy Acquire3DMathEngine (FUN_005b73e0), shared by Source3D getters.
    CI3DMathEngine* g_SoundMathEngine = nullptr;

    CI3DMathEngine* AcquireSoundMathEngine()
    {
        if (g_SoundMathEngine == nullptr)
            g_SoundMathEngine = Acquire3DMathEngine();
        return g_SoundMathEngine;
    }

    // LAB_00429d30 — slot 12. When m_Source3DID != -1: IEngine+0xa0 GetInstanceTransform +
    // CI3DMathEngine+0x28 TransformXform(local +0x30 → world Out). Else copy Spatial[0..2].
    Genresult DACOM_API CSpatialSource::GetPosition(Vector* out)
    {
        // RET 8. No test of Out, the engine, the transform or the math engine.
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

    // LAB_00429ca0 -- slot 35 (+0x8c, RET 4): set the world position. Attached (+0x60 != -1):
    // the instance transform (IEngine+0xa0) and DAT_00667c98's vt+0x3c InverseTransform turn
    // the point into the instance's frame, stored at +0x30; unattached, the point is stored as
    // it is. No null test on the argument, the engine or the transform. The non-3D tables fold
    // this slot onto a no-op.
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

    // The cone gate every Source3D cone getter opens with: a cone is "set" when inner > 0 or
    // outer < 360.0f (DAT_005ca23c), both ordered compares (a NaN fails its test).
    bool CSpatialSource::HasCone() const
    {
        return m_Spatial[9] > 0.f || m_Spatial[10] < 360.f;
    }

    // FUN_00429ec0 — slot 15. Retail ftol()s both angles into ints. No test of the out
    // pointers.
    Genresult DACOM_API CSpatialSource::GetConeAngles(unsigned long* inside,
                                                      unsigned long* outside)
    {
        if (!HasCone())
            return GR_NO_VALUE;
        *inside = (unsigned long)Ftol(m_Spatial[9]);
        *outside = (unsigned long)Ftol(m_Spatial[10]);
        return GR_OK;
    }

    // LAB_00429f60 — slot 16. Cone gate first; then +0x60 == -1 → raw Spatial[3..5], else
    // IEngine+0x98 GetInstanceOrientation + CI3DMathEngine+0x2c TransformMatrix.
    Genresult DACOM_API CSpatialSource::GetConeOrientation(Vector* out)
    {
        // RET 8. No test of Out, the engine, the orientation or the math engine.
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

    // LAB_00429f20 — slot 17 (RET 8): the cone gate, then +0x5c to *Out; no test of Out.
    Genresult DACOM_API CSpatialSource::GetConeOutsideVolume(float* out)
    {
        if (!HasCone())
            return GR_NO_VALUE;
        *out = m_Spatial[11];
        return GR_OK;
    }

    // LAB_00429de0 — slot 18. `+0x60 == -1` → Spatial[6..8]; else IEngine+0x80
    // GetInstanceUserData → CObject::get_velocity (vtable +0x54, Vector by value). Null
    // userdata → zero vector (LAB_00429e2e).
    Genresult DACOM_API CSpatialSource::GetVelocity(Vector* out)
    {
        // RET 8. No test of Out or the engine; only the user-data pointer is tested.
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

    // LAB_00454190 -- slots 19, 20 and 21 share one retail body: "unsupported", one argument
    // (RET 8).
    Genresult DACOM_API CSoundSource::GetEaxEnvironment(unsigned long* /*Out*/)
    {
        return (Genresult)(-7);
    }

    Genresult DACOM_API CSoundSource::GetSoundMode(unsigned long* /*Out*/)
    {
        return (Genresult)(-7);
    }

    Genresult DACOM_API CSoundSource::GetApplyMode(unsigned long* /*Out*/)
    {
        return (Genresult)(-7);
    }

    // LAB_00429dc0 (RET 4) — slot 36: three dwords to +0x48. No test of the pointer.
    void __thiscall CSpatialSource::SetVelocity(const Vector* velocity)
    {
        m_Spatial[6] = velocity->x;
        m_Spatial[7] = velocity->y;
        m_Spatial[8] = velocity->z;
    }

    // FUN_00429e70 (RET 8) — slot 37. The second argument is a Transform: a 3x3 orientation at
    // +0x00 and the world position at +0x24 (as the call site at 0052d9de builds it). Retail
    // keeps only the position; the orientation is re-fetched from the attached object when it needs
    // one. +0x60 first, then the three dwords; no test of the pointer.
    void __thiscall CSpatialSource::SetPose(int attachHandle, const Transform* pose)
    {
        m_Source3DID = attachHandle;
        m_Spatial[0] = pose->translation.x;  // +0x24
        m_Spatial[1] = pose->translation.y; // +0x28
        m_Spatial[2] = pose->translation.z; // +0x2c
    }

    // LAB_004299a0 — slot 38: the pitch percentage, clamped to [-100, 100]
    // (DAT_005ca230 / DAT_005ca234).
    void __thiscall CSoundSource::SetPitch(float newPitch)
    {
        if (newPitch > 100.f)
            m_Pitch = 100.f;
        else if (newPitch < -100.f)
            m_Pitch = -100.f;
        else
            m_Pitch = newPitch;
    }

    // FUN_0053f330 -- slot 23 of Sound::Source and Sound::Source3D returns 0. Only the streamed
    // class has a second way to start (LAB_0042a210).
    unsigned char __thiscall CSoundSource::AltStart(void* /*ArchArg*/)
    {
        return 0;
    }

    void __thiscall CSoundSource::SetStartOffset(int offset)
    {
        if ((m_Flags & SOURCE_TICK_LATCHED) != 0)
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
        if ((m_Flags & SOURCE_TICK_LATCHED) != 0)
        {
            unsigned const now = DALib::g_Sound->GetTickCountSlot();
            m_StartTick = (int)((unsigned)m_StartTick +
                now - (unsigned)m_PauseTick);
        }
        DALib::g_Sound->PlayInstanceBuffer(this);
        m_PauseTick = 0;
    }

    // FUN_004290a0 -- slot 41 of Sound::Source: the destructor body (FUN_00429140's, inlined:
    // Teardown) always, then with bit 0 the block back to the 0x30 pool DAT_00667a44.
    // Returns this.
    void* __thiscall CSoundSource::ScalarDeletingDestructor(unsigned char deleteFlag)
    {
        void* const self = this;
        Teardown();
        if ((deleteFlag & 1) != 0)
            g_SourceHeap.Free(self);
        return self;
    }

    // FUN_00428820 -- slot 41 of Sound::Source3D: FUN_00429140, then with bit 0 Heap::Free on
    // the 0x64 pool DAT_00667a34. Returns this.
    void* __thiscall CSpatialSource::ScalarDeletingDestructor(unsigned char deleteFlag)
    {
        void* const self = this;
        Teardown();
        if ((deleteFlag & 1) != 0)
            g_Source3DHeap.Free(self);
        return self;
    }

    // FUN_004288b0 -- slot 41 of Sound::StreamedSource: FUN_00429140 (the base body -- the
    // stream handle at +0x30 is not touched), then with bit 0 Heap::Free on the 0x40 pool
    // DAT_00667a24. Returns this.
    void* __thiscall CStreamedSource::ScalarDeletingDestructor(unsigned char deleteFlag)
    {
        void* const self = this;
        Teardown();
        if ((deleteFlag & 1) != 0)
            g_StreamedHeap.Free(self);
        return self;
    }

    // FUN_0042bf90 — resolve this archetype's lod link. Flag 0x20000000 means "already
    // resolved"; retail sets it *first* so the slot 3/4/5 calls below re-enter slot 12 harmlessly.
    void CClientSoundArch::ResolveLOD(int lod)
    {
        // No test of `this`.
        m_Flags |= SOUND_ARCH_LOD_RESOLVED;
        if (m_Linked == nullptr)
            m_Linked = this;

        CClientSoundArch* target = this;
        // Any Lod above 0 -- no upper bound -- picks the ID_String at this + 0x18 + Lod * 4
        // (lod1 +0x1c, lod2 +0x20).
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
                    // FUN_0042ae40's body inlined on the lod id -- LookupClientSoundArch emits
                    // the same 0x168 miss warning. Every registered archetype is a SoundImpl.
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

    // FUN_0042bf70 — arch slot 12: resolve the lod once, then hand back the link.
    Archetype::ISound* CClientSoundArch::GetLinked()
    {
        // No test of `this`.
        if ((m_Flags & SOUND_ARCH_LOD_RESOLVED) == 0)
            ResolveLOD(g_SoundLOD);
        return m_Linked;
    }

    // The power-ratio fade step shared by the ducking fade of FUN_00428040 and the streamed fade
    // of LAB_0042a6b0, the same arithmetic as FUN_00427940 (ClientSoundFadeDB): both ends to
    // power ratios through exp(dB * DAT_005c9cf4) (a float constant), moved Dt / (Remaining +
    // Dt) of the way on the x87; at or below DAT_005c9cf0 (float 10^-9.6) -96 dB, above it
    // 10 * log10. The result stays on the FPU for the caller, so it is returned as a double.
    double DBBlend(float fromDB, float toDB, float dt, double remaining)
    {
        double const k = (double)0.230258509516716f; // DAT_005c9cf4
        double const from = exp((double)fromDB * k);
        double const to = exp((double)toDB * k);
        double const value =
            (to - from) * ((double)dt / (remaining + (double)dt)) + from;
        if (!(value > (double)(2.5118898627773945e-10f)))
            return (double)SILENCE_DB;
        return log10(value) * 10.0;
    }

    // LAB_00429730 -- slot 30 (bare RET, SEH frame for the archetype reference): the length of
    // the sound in ms. No archetype, g_SoundManager id -1 (arch slot 0) or no ISoundArchetype
    // (g_SoundManager slot 35) -> 0. Otherwise the archetype's slot 8, and when slot 10 hands out
    // a pitch, that pitch clamped to [-100, 100] (DAT_005ca234 / DAT_005ca230) divides it by
    // pow(2.0, pitch * 0.01f) -- the length loaded as an unsigned qword --, truncated by ftol. The archetype reference is released on every path.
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
        // Retail ftol returns the low dword of a signed 64-bit truncation.
        result = (unsigned long)FtolLow32(adjusted);
        return result;
    }

    // FUN_00429840 (slot 29, bare RET): looping -> not finished. No archetype, or no
    // g_SoundManager for a g_SoundManager-played source (flag 4) -> finished. Not started (flag 8)
    // or not g_SoundManager-played -> not finished. g_SoundManager id -1 -> finished. Otherwise
    // finished once start tick + slot 30 is below the g_SoundManager clock (slot 44, unsigned).
    unsigned char __thiscall CSoundSource::IsFinished()
    {
        if ((m_Flags & SOURCE_LOOP) != 0)
            return 0;
        if (m_Arch == nullptr || (DALib::g_Sound == nullptr && (m_Flags & SOURCE_PLAYED) != 0))
            return 1;

        if ((m_Flags & SOURCE_STARTED) == 0)
            return 0;
        if ((m_Flags & SOURCE_PLAYED) == 0)
            return 0;
        if (m_Arch->GetSmArchID() == -1)
            return 1;

        unsigned const now = DALib::g_Sound->GetTickCountSlot();
        unsigned const duration = GetDurationMs();
        unsigned const end = (unsigned)m_StartTick + duration;
        return end < now ? 1u : 0u;
    }

    // FUN_004298b0 (slot 3, RET 4) — latch the start tick once, then mark the source started.
    // Under flag 4 without 0x10 the tick becomes clock - tick (clock alone for a zero tick,
    // the same value); no test of the source or of DALib::g_Sound.
    unsigned long DACOM_API CSoundSource::MarkStarted()
    {
        if ((m_Flags & SOURCE_STARTED) != 0)
            return 0;
        if ((m_Flags & SOURCE_PLAYED) != 0 && (m_Flags & SOURCE_TICK_LATCHED) == 0)
        {
            unsigned const now = DALib::g_Sound->GetTickCountSlot();
            m_StartTick = (int)(now - (unsigned)m_StartTick);
            m_Flags = (unsigned char)(m_Flags | SOURCE_TICK_LATCHED);
        }
        m_Flags = (unsigned char)(m_Flags | SOURCE_STARTED);
        return 0;
    }

    void __thiscall CSoundSource::ComputeMixerScore(const Vector* listener)
    {
        if (m_Arch != nullptr)
        {
            int const archDB = m_Arch->GetAttenuation();
            float sourceDB = m_AttenuationDB;
            // Retail rounds this sum to float, but keeps the following category sum in x87.
            const float combinedDB = (float)((double)archDB + sourceDB);
            float base = 0.f;
            float modeDB = 0.f;
            bool duck = false;
            switch (m_Type)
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
        // No intermediate float stores: retail adds Z squared, Y squared, then X squared.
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
        // A float inverse-sqrt intermediate or libm log10 changes retail's final rounding.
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

    // FUN_0042a420 (thiscall, no arguments) -- push a streamed source's volume to its stream.
    // Nothing while +0x30 is 0 (only 0 is tested here) or the archetype is null. The sum is
    // GetAttenuation's, computed inline and NOT clamped to [-96, 0]: the category term
    // (master [+ duck]) + mode, + the arch slot 6, + the +0x1c dB (read before the arch call),
    // all on the x87, times 100.0 (double DAT_005ca320) and stored as a float. Below -9600
    // (DAT_005ca31c) -9999, above 0 it is 0, otherwise ftol (NaN takes ftol). Then IStreamer2
    // slot 8 SetVolume with no test of DALib::g_Streamer. Callers: LAB_0042a5d0, LAB_0042a6b0,
    // FUN_0042a2a0.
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

    // LAB_0042a6b0 (slot 42, RET 8): slot 31 with the listener, then slot 29 -- finished
    // answers false. Otherwise the fade: with +0x38 not below zero (NaN runs) the time left
    // drops by Dt (stored as a float, the x87 value kept for the test and the blend). At or
    // below zero it becomes -1 and the dB is the target (+0x34); otherwise (NaN included) the
    // power-ratio blend from the +0x1c dB to the target. The result, clamped to -96.0 (double
    // DAT_005ca210) .. 0.0 (DAT_005c8ba8), goes to +0x1c. Then FUN_0042a420 and true.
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

    // FUN_0042a970 -- the mixer's ranking predicate (VC6 std::sort's less): A goes before B
    // when both are non-null and B's score (+0x28) is below A's (a NaN compares false). The
    // same test is inlined all through FUN_0042a810 / FUN_0042a9a0 / FUN_0042a9e0.
    bool MixerRanksBefore(CSoundSource const* a, CSoundSource const* b)
    {
        return a != nullptr && b != nullptr && b->GetMixerScale() < a->GetMixerScale();
    }

    // FUN_0042a9a0 -- VC6 _Unguarded_insert(Last, Value): every predecessor Value ranks before
    // moves up one place; the first one it does not rank before stops the walk (unguarded:
    // the caller guarantees one), and Value takes the hole.
    void MixerUnguardedInsert(CSoundSource** last, CSoundSource* value)
    {
        CSoundSource** hole = last;
        CSoundSource** prev = last;
        for (;;)
        {
            --prev;
            if (!MixerRanksBefore(value, *prev))
                break;
            *hole = *prev;
            hole = prev;
        }
        *hole = value;
    }

    // FUN_0042a9e0 -- VC6 _Insertion_sort(First, Last): an entry that ranks before the first
    // shifts the whole prefix up (copy_backward) and goes to the front; any other one takes the
    // unguarded insert.
    void MixerInsertionSort(CSoundSource** first, CSoundSource** last)
    {
        if (first == last)
            return;
        for (CSoundSource** mid = first + 1; mid != last; ++mid)
        {
            CSoundSource* const value = *mid;
            if (MixerRanksBefore(value, *first))
            {
                for (CSoundSource** move = mid; move != first; --move)
                    *move = *(move - 1);
                *first = value;
            }
            else
            {
                MixerUnguardedInsert(mid, value);
            }
        }
    }

    // FUN_0042a810 -- VC6 _Sort(First, Last): while more than 16 entries remain, partition
    // around the median of the first, middle (count / 2) and last entries (VC6 _Median, in
    // retail's predicate order) with the unguarded partition, recurse into the part that is not
    // larger -- the distances compared signed -- and loop on the other.
    void MixerIntroSort(CSoundSource** first, CSoundSource** last)
    {
        int count = (int)(last - first);
        while (count > 16)
        {
            CSoundSource* const a = *first;
            CSoundSource* const b = first[count / 2];
            CSoundSource* const c = *(last - 1);
            CSoundSource* pivot = nullptr;
            if (MixerRanksBefore(a, b))
            {
                if (MixerRanksBefore(b, c))
                    pivot = b;
                else if (MixerRanksBefore(a, c))
                    pivot = c;
                else
                    pivot = a;
            }
            else if (MixerRanksBefore(a, c))
            {
                pivot = a;
            }
            else if (MixerRanksBefore(b, c))
            {
                pivot = c;
            }
            else
            {
                pivot = b;
            }

            CSoundSource** lo = first;
            CSoundSource** hi = last;
            for (;;)
            {
                while (MixerRanksBefore(*lo, pivot))
                    ++lo;
                do
                {
                    --hi;
                } while (MixerRanksBefore(pivot, *hi));
                if (hi <= lo)
                    break;
                CSoundSource* const swap = *lo;
                *lo = *hi;
                *hi = swap;
                ++lo;
            }

            CSoundSource** const mid = lo;
            if ((last - mid) > (mid - first))
            {
                MixerIntroSort(first, mid);
                first = mid;
            }
            else
            {
                MixerIntroSort(mid, last);
                last = mid;
            }
            count = (int)(last - first);
        }
    }

    // FUN_00428040's inlined VC6 std::sort over DAT_00667a58[0..count) -- above 16 entries
    // FUN_0042a810, FUN_0042a9e0 on the first 16 and FUN_0042a9a0 for each of the rest;
    // otherwise FUN_0042a9e0 alone.
    void MixerSortRanked(CSoundSource** first, CSoundSource** last)
    {
        if ((last - first) > 16)
        {
            MixerIntroSort(first, last);
            MixerInsertionSort(first, first + 16);
            for (CSoundSource** it = first + 16; it != last; ++it)
                MixerUnguardedInsert(it, *it);
        }
        else
        {
            MixerInsertionSort(first, last);
        }
    }

    // LAB_004278a0 -- the static initializer: the head node from operator new(0xc), linked to
    // itself, size 0 (and LAB_004278e0 registered with atexit -- here the destructor).
    PlayingSourceList::PlayingSourceList()
    {
        m_Head = static_cast<PlayingSourceNode*>(::operator new(sizeof(PlayingSourceNode)));
        m_Head->Next = m_Head;
        m_Head->Prev = m_Head;
        m_Size = 0;
    }

    // LAB_004278e0 -- every node still in the list is unlinked and freed (FUN_005b7e1d), the
    // size counting down with it, then the head; head and size end up zero. The sources the
    // nodes named are not touched.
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

    // The push_back FUN_004291c0 inlines twice: a node made before the head (the list's
    // _Buynode FUN_0042a7e0), linked in, the size + 1. The source's +0x2c then takes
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

    // The erase every stop path inlines (FUN_004293e0, FUN_004290a0, FUN_00429140,
    // FUN_0042a0c0): unlinked, freed, the size - 1.
    void PlayingSourceList::Erase(PlayingSourceNode* node)
    {
        node->Prev->Next = node->Next;
        node->Next->Prev = node->Prev;
        ::operator delete(node);
        --m_Size;
    }

    // What every stop path does once the source is known to be playing: under flag 4 the
    // archetype is released (its slot 4) and, flag 4 re-tested, g_SoundManager slot 37 (+0x94)
    // detaches this play key; then the node goes, +0x2c is cleared and the reference the list
    // held is released (vt+8).
    void CSoundSource::StopLinked()
    {
        if ((m_Flags & SOURCE_PLAYED) != 0)
        {
            m_Arch->Release();
            if ((m_Flags & SOURCE_PLAYED) != 0)
                DALib::g_Sound->DetachPlayKey(this);
        }
        g_PlayingSources.Erase(m_ListNode);
        m_ListNode = nullptr;
        Release();
    }

    // The Sound::Source destructor body FUN_00429140 (inlined again in FUN_004290a0), shared by
    // every slot 41 so a derived class (CliThrusterSound FUN_0052f0a0, the engine emitter
    // FUN_00527b20) can run it and then free its own block: a source that still has a node
    // (FUN_00429910 called through the Sound::Source table) takes the stop body,
    // then DAT_00667cbc drops by one. Retail has reinstalled the Sound::Source table first, so
    // the stop body's vt+8 is always FUN_00429c70; every class here shares that Release, and the
    // count is already at zero on this path, so the call only takes it to -1.
    void CSoundSource::Teardown()
    {
        if (m_ListNode != nullptr)
            StopLinked();
        --g_AliveSoundSourceCount;
    }

    // FUN_004293e0 (slot 24). A Stop on an idle source is a no-op.
    void __thiscall CSoundSource::Stop()
    {
        if (IsActive() == 0)
            return;
        StopLinked();
    }

    // The dword right after the vptr of an Archetype::ISound: CClientSoundArch::NicknameId and
    // CVoiceMsg::Id (Voice.h) both sit at +4. FUN_004291c0 compares the two
    // archetypes by this dword, not by pointer.
    unsigned ArchIdentity(Archetype::ISound* arch)
    {
        return *reinterpret_cast<unsigned const*>(reinterpret_cast<char const*>(arch) + 4);
    }

    // FUN_004291c0 (slot 22, RET 8).
    unsigned char __thiscall CSoundSource::Start(void* archArg, int extra)
    {
        Archetype::ISound* const arch = static_cast<Archetype::ISound*>(archArg);
        if (IsActive() != 0) // vt+0x14
        {
            // Same archetype already playing: only move the start offset (vt+0x64, slot 25).
            if (ArchIdentity(arch) == ArchIdentity(this->m_Arch))
            {
                SetStartOffset(extra);
                return 1;
            }
            // Different archetype: stop (vt+0x60, slot 24), warn, then start the new one.
            Stop();
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: attempted to re-play active sound (%s)",
                  g_SoundCpp, 0x557, arch->GetFileName());
        }
        if (arch == nullptr)
            return 0;
        Archetype::ISound* const linked = arch->GetLinked(); // slot 12
        this->m_Arch = linked;
        if (linked == nullptr)
            return 0;
        m_Type = (int)linked->GetSourceType(); // slot 2
        m_StartTick = extra;
        m_Flags = (unsigned char)(m_Flags & ~(SOURCE_STARTED | SOURCE_TICK_LATCHED));
        // Flag 4 (g_SoundManager-played) first needs DALib::g_Sound and the archetype's slot 3;
        // either failing answers false before anything is linked.
        if ((m_Flags & SOURCE_PLAYED) != 0)
        {
            if (DALib::g_Sound == nullptr)
                return 0;
            if (this->m_Arch->Acquire() == 0)
                return 0;
        }
        // AddRef (vt+4) for the list, then the push_back; +0x2c = the new node. Playing it is
        // the mixer's job (FUN_00428040 hands the ranked sources to g_SoundManager).
        AddRef();
        m_ListNode = g_PlayingSources.PushBack(this);
        return 1;
    }

    // FUN_00429040 (thiscall, RET 4) -- the base Sound::Source constructor: the flag byte's top
    // three bits kept, +0x28 = DAT_00667c58 (FLT_MAX), then DAT_00667cbc counts it.
    CSoundSource::CSoundSource(unsigned char bit2, unsigned char oldFlags)
        : m_Type(0), m_PauseTick(0),
          m_Flags((unsigned char)((oldFlags & 0xe0u) | ((bit2 & 1u) << 2))),
          m_Pitch(0.f), m_StartTick(0), m_Arch(nullptr), m_AttenuationDB(0.f), m_Pan(0.f), m_RefCount(1),
          m_MixerScale(MIXER_NO_SCORE), m_ListNode(nullptr)
    {
        ++g_AliveSoundSourceCount;
    }

    // FUN_00428850 (thiscall) -- FUN_00429040(0), the Sound::StreamedSource table 0x005ca05c.
    CStreamedSource::CStreamedSource(unsigned char oldFlags)
        : CSoundSource(0, oldFlags), m_StreamHandle(nullptr), m_FadeTargetDB(0.f), m_FadeTime(-1.f),
          m_FadeOut(0)
    {
    }

    // FUN_00428790 (thiscall) -- FUN_00429040(1), the Sound::Source3D table 0x005c9efc. The
    // engine emitter's ctor FUN_00527a70 inlines the same stores.
    CSpatialSource::CSpatialSource(unsigned char oldFlags)
        : CSoundSource(1, oldFlags), m_Source3DID(-1)
    {
        for (int index = 0; index < 12; ++index)
            m_Spatial[index] = 0.f;
        m_Spatial[5] = 1.f;
        m_Spatial[10] = 360.f;
    }

    // The flag byte a fresh block already holds (+0x0c): FUN_00429040 keeps its top three
    // bits, and neither the pools nor malloc clear memory.
    unsigned char BlockFlagByte(void const* block)
    {
        return static_cast<unsigned char const*>(block)[0xc];
    }

    // FUN_00428f80 (cdecl) -- the sources' operator new: 0x30 / 0x40 / 0x64 bytes come from
    // their Heap pool (DAT_00667a44 / DAT_00667a24 / DAT_00667a34), any
    // other size from malloc (the 0x50 CliThrusterSound and the 0x68 engine emitter).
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

    // FUN_00428fc0 (cdecl Ptr, Size) -- the matching operator delete: Heap::Free on the pool of
    // that size, free() for any other.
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

    // --- Sound::StreamedSource (vtable 0x005ca05c) ---

    // FUN_0042a2a0 (thiscall Arch, Offset; RET 8). With DALib::g_Streamer and a stream handle
    // (neither 0 nor -1): FUN_004291c0(Arch, Offset) called directly, not through the table; on
    // success FUN_0042a420, StartStream and QueryStatus (zero warns). The answer is only
    // whether +0x30 is a handle.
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

    // LAB_0042a1d0 -- slot 22 (RET 8): slot 23 (open the stream), then FUN_0042a2a0.
    unsigned char __thiscall CStreamedSource::Start(void* archArg, int extra)
    {
        Archetype::ISound* const soundArch = static_cast<Archetype::ISound*>(archArg);
        AltStart(soundArch);
        Restart(soundArch, extra);
        return IsStreamHandle(m_StreamHandle) ? 1u : 0u;
    }

    // LAB_0042a210 -- slot 23 (RET 4), open the stream. No DALib::g_Streamer: true.
    unsigned char __thiscall CStreamedSource::AltStart(void* archArg)
    {
        Archetype::ISound* const soundArch = static_cast<Archetype::ISound*>(archArg);
        if (DALib::g_Streamer == nullptr)
            return 1;
        unsigned long const mode = IsLooping() != 0 ? 2u : 0u;
        char const* const name = soundArch->GetFileName();
        m_StreamHandle = DALib::g_Streamer->CreateStream(name, DALib::g_Data, mode);
        if (!IsStreamHandle(m_StreamHandle))
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Failed to start streamer sound %s", g_SoundCpp,
                  0x8e5, soundArch->GetFileName());
            return 0;
        }
        return 1;
    }

    // FUN_0042a0c0 -- slot 24. Only a 0 handle is skipped (not -1); no test of DALib::g_Streamer.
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

    // LAB_00428880 -- slot 25 (RET 4): a streamed source cannot be moved.
    void __thiscall CStreamedSource::SetStartOffset(int /*Offset*/)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_SoundH, 0x13f,
              "Tried to restart streaming sound");
    }

    // LAB_0042a3a0 -- slot 26: the background music (DAT_00667cb0) is never paused.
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

    // LAB_0042a3e0 -- slot 27.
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

    // FUN_0042a350 -- slot 29; falls through to the base FUN_00429840.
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

    // LAB_0042a5d0 -- slot 32 (RET 4): clamped to -96.0 (DAT_005ca210) .. 0.0 (DAT_005c8ba8),
    // NaN passes; it also becomes the fade target with no fade time.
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

    // LAB_0042a620 -- slot 33 (RET 4): the pan clamped to [-10000, 10000] (DAT_005ca21c /
    // DAT_005ca218); with a non-zero handle slot 11 reads it back as an integer, clamped again,
    // for IStreamer2 SetPan.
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

    // FUN_0042a170 -- slot 34 (RET 4): nothing when slot 7 already answers bLooping (a byte
    // compare). Switching a playing source to looping only warns; the bit is set either way.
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
        m_Flags = (unsigned char)(((m_Flags ^ looping) & 1u) ^ m_Flags);
    }

    // LAB_0042a0a0 -- slot 40: faded out -- +0x3c set and the +0x1c dB at or below the +0x34
    // target (a NaN is false).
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
        // Both candidates are IFileSystem, which derives from IComponentFactory -- slot 3
        // (+0x0C) is plain CreateInstance, the same one DALib::OpenData goes through.
        // Only caller is CreateSoundArchWav, which has already required DALib::g_Data; RelPath
        // goes in untested.
        IComponentFactory* const factory = parentFs != nullptr
            ? static_cast<IComponentFactory*>(parentFs)
            : static_cast<IComponentFactory*>(DALib::g_Data);

        FileSystemDesc desc;
        desc.Init(relPath, "FileSystem");
        desc.Implementation = parentFs != nullptr ? "UTF" : "DOS";

        return factory->CreateInstance(reinterpret_cast<Aggdesc*>(&desc), outFs);
    }

    void ReleaseComponent(void* component)
    {
        if (component == nullptr)
            return;
        static_cast<IDAComponent*>(component)->Release();
    }

    // FUN_0042b5e0 itself is CreateSoundArchWav, at file scope below (VoiceMsg::Acquire in
    // Voice.cpp calls it too).

    // FUN_0042b840 -- SoundImpl slot 3.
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
        // Lod resolved to NONE: the uses are counted in the +0x28 word.
        ++m_UnlinkedUseCount;
        return 1;
    }

    // FUN_0042b8a0 -- SoundImpl slot 4. Returns the remaining count sign-extended from its word,
    // not a flag.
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

    // The field copy both arms of FUN_0042bc70 share: +0x04 .. +0x14 as dwords, the +0x18 flag word bit-field by
    // bit-field except bits 30..31, which stay the target's, the two lod ids, the lod link and
    // the two words at +0x28 / +0x2a. The port's +0x08 file is a malloc'd copy (retail: a
    // StringAlloc'd CacheString, never freed), so it moves from Src instead of being shared.
    // Nickname is the port's own copy of the nickname text and follows the id.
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
        m_Flags = (src->m_Flags & 0x3fffffff) | (m_Flags & 0xc0000000);
        m_LOD[0] = src->m_LOD[0];
        m_LOD[1] = src->m_LOD[1];
        m_Linked = src->m_Linked;
        m_UnlinkedUseCount = src->m_UnlinkedUseCount;
        m_UseCount = src->m_UseCount;
        memcpy(m_Nickname, src->m_Nickname, sizeof(m_Nickname));
    }

    // FUN_0042bc70 (RET 8) -- redefine the registered SoundArch from Src. The
    // same file (case-sensitive compare) without bForce keeps the loaded wav. Otherwise the
    // outstanding uses are released, everything is copied, and the same number of uses is
    // taken again. Always true.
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

    // FUN_0042aef0 (cdecl Id, Arch, bForce; bForce is the loader's own second argument) --
    // register a parsed SoundArch. A non-empty id already present: the
    // same nickname text (stricmp of the two ID_String::get_string results) warns "Redefining"
    // and redefines the registered one through FUN_0042bc70; different texts under one id are a
    // collision ERROR and nothing is registered (null). Otherwise (a new id, or an empty one)
    // the set's insert FUN_0042c0f0 copies Arch in. Returns the registered SoundArch. The port
    // takes Arch's malloc'd file over on success.
    CClientSoundArch* CClientSoundArch::Register(CClientSoundArch* arch, bool force)
    {
        IDString id;
        id.ID = arch->m_NicknameID;
        if (!id.IsEmpty())
        {
            // Retail looks up through the scratch key DAT_0067ede0 with FUN_0042c300.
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
        // Retail table (PTR_s_normal_00610988): id order matches the audio_* category
        // mapping (sfx=0/interface=1/voice=2/music=3/ambient=4) documented above.
        static const char* const TYPES[] = {"normal", "interface", "voice", "music", "ambience"};
        static const unsigned TYPE_IDS[] = {0, 1, 2, 3, 4};
        int index = 0;
        for (index = 0; index < 5; ++index)
        {
            if (_stricmp(value, TYPES[index]) == 0)
            {
                m_Flags = ((TYPE_IDS[index] << 16) ^ m_Flags) & 0xf0000 ^ m_Flags;
                return true;
            }
        }
        return false;
    }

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
            m_Flags = (m_Flags & 0xffffff00) | ((unsigned)atten & 0xff);
            return true;
        }
        if (reader.IsValue("range"))
        {
            m_RangeMin = reader.GetValueFloat(0);
            if (reader.IsValueEmpty(1))
                // _DAT_00610984 = 30.0f.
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
                m_Flags = (m_Flags & 0xff1fffff) | SOUND_ARCH_PERSIST_SPACE;
            else if (_stricmp("gameflow", value) == 0)
                m_Flags = (m_Flags & 0xff2fffff) | SOUND_ARCH_PERSIST_GAMEFLOW;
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
            m_Flags = (bit << 26) ^ (m_Flags & ~SOUND_ARCH_STREAMER);
            return true;
        }
        if (reader.IsValue("is_2d"))
        {
            unsigned const bit = reader.GetValueBool(0) ? 1u : 0u;
            m_Flags = (bit << 27) ^ (m_Flags & ~SOUND_ARCH2D);
            return true;
        }
        if (reader.IsValue("pitch_bendable"))
        {
            unsigned const bit = reader.GetValueBool(0) ? 1u : 0u;
            m_Flags = (bit << 24) ^ (m_Flags & ~SOUND_ARCH_PITCH_BENDABLE);
            return true;
        }
        if (reader.IsValue("crv_pitch"))
        {
            m_Flags = m_Flags | SOUND_ARCH_PITCH_BENDABLE | SOUND_ARCH_RANDOM_PITCH;
            // Retail also reads the curve's random-pitch range and stores it in the
            // Flags byte at bits 8-15 (consumed by GetRandomPitch as `Flags >> 8`).
            float const pitch = reader.GetValueFloat(0);
            unsigned char const pitchByte = (unsigned char)(int)pitch;
            m_Flags = (m_Flags & 0xffff00ff) | ((unsigned)pitchByte << 8);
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

    // FUN_00428ba0 / FUN_00428bc0 body: the caller owns the AddRef'd reference (the StarSys
    // tick releases it). Retail has no null test on OutSource.
    unsigned char BindSource(CStreamedSource* source, ISoundSource** outSource)
    {
        if (source == nullptr)
            return 0;
        *outSource = source;
        source->AddRef();
        return 1;
    }

    // The shared body of FUN_004288e0 (DAT_00667cb0, type 3) / FUN_00428a40 (DAT_00667cb4,
    // type 4); retail's first argument is the ID_String*.
    // The fade time is `music_fade_time` (DAT_006108d0) unless Fade >= 0 (NaN keeps the
    // default); the fade-out target is `cross_fade_silence` (DAT_006108d4). The same archetype
    // already in the slot keeps playing; otherwise the current source fades out and is
    // released. The play key's flag byte bits 3..7 are left over from the stack in retail;
    // zero here. Key bit 2 always yields a Sound::StreamedSource (retail __RTDynamicCast).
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
        source->SetType(sourceType);
        source->SetFade(0.f, fadeTime);
        return 1;
    }

    // The engine equipment's sound emitter (vtable 005dd084, built by FUN_00527a70 into a
    // FUN_00428f80(0x68) block, i.e. malloc): a Sound::Source3D grown by one field, the
    // archetype it holds a reference on at +0x64. Against Source3D's table (005c9efc) it
    // replaces slot 41 only.
    struct CEquipSoundEmitter : CSpatialSource
    {
        // FUN_00527a70 -- Acquire with no null test and its result dropped.
        CEquipSoundEmitter(unsigned char oldFlags, Archetype::ISound* arch)
            : CSpatialSource(oldFlags), m_EmitterArch(arch)
        {
            m_EmitterArch->Acquire();
        }

        // FUN_00527b00 -- slot 41: the body FUN_00527b20, then the 0x68 free (FUN_00428fc0)
        // when bit 0 is set; returns this either way.
        void* __thiscall ScalarDeletingDestructor(unsigned char deleteFlag) override
        {
            // FUN_00527b20 -- the Stop body FUN_004293e0 called directly, the archetype
            // released (no null test), then the Sound::Source destructor FUN_00429140.
            CSoundSource::Stop();
            m_EmitterArch->Release();
            Teardown();
            void* const self = this;
            if ((deleteFlag & 1) != 0)
                SoundSourceFree(self, 0x68);
            return self;
        }

        Archetype::ISound* GetEmitterArch() const { return m_EmitterArch; }

    private:
        Archetype::ISound* m_EmitterArch; // retail +0x64
    };

    // CliThrusterSound (RTTI .?AVCliThrusterSound@@, vtable 005ddbfc): a Sound::Source (base
    // ctor FUN_00429040(1)) grown to 0x50 (Heap FUN_00428f80(0x50) / FUN_00428fc0(this, 0x50)).
    // The ship's thrusters as one sound: exterior (3D, at the thrusters' mean position) or,
    // for the player's own ship in the first-person camera, interior (flat). Against
    // Sound::Source's table (005c9fac) it replaces slots 6, 12, 15, 16, 17, 18 and 41.
    // Retail size 0x50.
    struct CThrusterSoundSource : CSoundSource
    {
        // LAB_0052f3d0 -- slot 6.
        unsigned char DACOM_API Is3d() override { return m_Exterior; }
        // LAB_0052f3e0 -- slot 12.
        Genresult DACOM_API GetPosition(Vector* out) override
        {
            *out = m_ThrusterPosition;
            return GR_OK;
        }
        // LAB_0052f430 -- slot 15.
        Genresult DACOM_API GetConeAngles(unsigned long* inside, unsigned long* outside) override
        {
            *inside = (unsigned long)Ftol(ThrusterEquipConsts::g_InsideConeAngle);
            *outside = (unsigned long)Ftol(ThrusterEquipConsts::g_OutsideConeAngle);
            return GR_OK;
        }
        // LAB_0052f460 -- slot 16: the third column of the ship's rotation.
        Genresult DACOM_API GetConeOrientation(Vector* out) override
        {
            Transform const& xform = m_Ship->GetTransform();
            out->x = xform.rotation.e[0][2];
            out->y = xform.rotation.e[1][2];
            out->z = xform.rotation.e[2][2];
            return GR_OK;
        }
        // LAB_0052f4b0 -- slot 17.
        Genresult DACOM_API GetConeOutsideVolume(float* out) override
        {
            *out = ThrusterEquipConsts::g_OutsideConeAttenuation;
            return GR_OK;
        }
        // LAB_0052f400 -- slot 18.
        Genresult DACOM_API GetVelocity(Vector* out) override
        {
            Vector const velocity = m_Ship->GetVelocity();
            *out = velocity;
            return GR_OK;
        }
        // FUN_0052f080 -- slot 41, body FUN_0052f0a0.
        void* __thiscall ScalarDeletingDestructor(unsigned char deleteFlag) override
        {
            if (m_ExteriorArch != nullptr)
                m_ExteriorArch->Release();
            if (m_InteriorArch != nullptr)
                m_InteriorArch->Release();
            Teardown();
            void* const self = this;
            if ((deleteFlag & 1) != 0)
                SoundSourceFree(self, 0x50);
            return self;
        }

        // The field stores at the head of FUN_0052efb0 (after its FUN_00429040(1)); the
        // archetype lookups that follow are in Create.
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
        CClientEquippedObj* m_Ship;        // retail +0x30  the ship gameobj (ctor argument)
        Vector m_ThrusterPosition;       // retail +0x34  written by FUN_0052f110
        int Field_0x40;                  // retail +0x40  zeroed by the ctor; no other access in
                                         //               005ddbfc's slots or 0052f110
        unsigned char m_Exterior;         // retail +0x44  1 = exterior (3D), 0 = interior
        Archetype::ISound* m_InteriorArch; // retail +0x48  INTERIOR_SOUND_NAME, player ship only
        Archetype::ISound* m_ExteriorArch; // retail +0x4c  EXTERIOR_SOUND_NAME
    };

    // FUN_0042ae40 on one of the ThrusterEquipConsts ID_Strings.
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

ISoundSource* CThrusterSoundSource::Create(CClientEquippedObj* ship)
{
    void* const block = SoundSourceAlloc(0x50);
    if (block == nullptr)
        return nullptr;

    // FUN_0052efb0.
    CThrusterSoundSource* const self = new (block) CThrusterSoundSource(BlockFlagByte(block), ship);

    self->m_ExteriorArch = ThrusterLookupArch(ThrusterEquipConsts::g_ExteriorSoundName);
    if (self->m_ExteriorArch != nullptr)
        self->m_ExteriorArch->Acquire();

    // The interior one too when the ship is this client's: the owner (class & 3 -> +0xb4, else
    // FUN_0054bb00) against DAT_00673344.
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
    self->SetFlags((unsigned char)(self->GetFlags() | 1u));
    return self;
}

ISoundSource* CreateClientThrusterSound(CClientEquippedObj* ship)
{
    return CThrusterSoundSource::Create(ship);
}

// FUN_0052f110 (thiscall, RET 4).
void CThrusterSoundSource::Tick()
{
    if (CurrentArch() == nullptr)
        return;

    // Every functioning thruster that could thrust (equip-FX wrapper list at ship +0xb8,
    // equipment type exactly 0x400) adds its thrust and its connection position.
    EquipFXListNode* const head =
        static_cast<EquipFXListNode*>(m_Ship->GetEquipFX().Head);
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
    // 10*log10(level*0.8 + 0.2) dB (DAT_005d7e50, DAT_005cf100, DAT_005c9ce8).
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
    // Dt is not read.
    static_cast<CThrusterSoundSource*>(sound)->Tick();
}

int LoadClientSoundArchINI(char const* fullPath, bool force)
{
    // FUN_0042b030 (cdecl Path, bForce; the one caller, the [Data] sounds = key, passes the
    // GetFileSysPath result and 0). Returns how many SoundArchs the registry grew by.
    size_t const oldCount = g_SoundArchs.size();

    INIReader reader;
    if (reader.Open(fullPath, false))
    {
        while (reader.ReadHeader())
        {
            if (!reader.IsHeader("Sound"))
                continue;

            // A default SoundArch (FUN_0042b7b0) with both range ends reset to -1.0.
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
                    scratch.ParseValue(reader);                                 // FUN_0042b940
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
                // The attenuation (signed low byte of +0x18) clamped to [-96 (DAT_005ca16c), 0];
                // an unordered compare keeps the value.
                double const atten =
                    (double)(signed char)(scratch.GetFlags() & 0xff);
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
                scratch.SetFlags((scratch.GetFlags() & 0xffffff00) |
                                ((unsigned)clampedInt & 0xff));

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

Archetype::ISound* LookupClientSoundArch(IDString const* id)
{
    // FUN_0042ae40 (cdecl). An empty id warns too. Retail looks up through the scratch key
    // DAT_0067ede0 with FUN_0042c300.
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

void PreloadClientSoundArchesByCategory(unsigned mask)
{
    // FUN_0042acb0 (cdecl). In-order walk of DAT_00667cc0.
    std::map<unsigned, CClientSoundArch*>::iterator it = g_SoundArchs.begin();
    for (; it != g_SoundArchs.end(); ++it)
    {
        CClientSoundArch* const arch = it->second;
        if ((((arch->GetFlags() >> 20) & mask) & 0xf) == 0)
            continue;
        if (arch->GetSmArchID() == -1)
            arch->Acquire();
    }
}

void UnloadClientSoundArchesByCategory(unsigned mask)
{
    // FUN_0042ad30 (cdecl). Retail tests SmArchId == -1 here too, as in the preload.
    std::map<unsigned, CClientSoundArch*>::iterator it = g_SoundArchs.begin();
    for (; it != g_SoundArchs.end(); ++it)
    {
        CClientSoundArch* const arch = it->second;
        if ((((arch->GetFlags() >> 20) & mask) & 0xf) == 0)
            continue;
        if (arch->GetSmArchID() == -1)
            arch->Release();
    }
}

// FUN_0042b4d0 -- every SoundArch in id order is released until it answers 0, then the set is
// emptied. The port also frees each archetype's malloc'd file and heap entry.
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
    // Archetype slot 3. Port-side null test.
    if (arch == nullptr)
        return 0;
    return arch->Acquire();
}

unsigned char ReleaseClientSoundArch(Archetype::ISound* arch)
{
    // Archetype slot 4. Port-side null test.
    if (arch == nullptr)
        return 0;
    return (unsigned char)arch->Release();
}

unsigned char PreloadClientSoundArch(IDString const* id)
{
    // FUN_00427a10. The second stack argument (the StarSys caller pushes 1) is never read.
    if (id->IsEmpty())
        return 0;
    Archetype::ISound* const arch = LookupClientSoundArch(id);
    if (arch == nullptr)
        return 0;
    return AcquireClientSoundArch(arch);
}

void UnloadClientSoundArch(IDString const* id)
{
    // FUN_00427a40.
    if (id->IsEmpty())
        return;
    Archetype::ISound* const arch = LookupClientSoundArch(id);
    if (arch == nullptr)
        return;
    ReleaseClientSoundArch(arch);
}

ISoundSource* CreateClientSoundSource3D()
{
    // LAB_00503420: FUN_00428f80(0x64), then FUN_00428790.
    void* const block = SoundSourceAlloc(0x64);
    if (block == nullptr)
        return nullptr;
    return static_cast<ISoundSource*>(new (block) CSpatialSource(BlockFlagByte(block)));
}

ISoundSource* CreateClientSoundSource()
{
    // LAB_00513460: FUN_00428f80(0x30), then FUN_00429040(1).
    void* const block = SoundSourceAlloc(0x30);
    if (block == nullptr)
        return nullptr;
    return static_cast<ISoundSource*>(new (block) CSoundSource(1, BlockFlagByte(block)));
}

ISoundSource* CreateClientEquipSoundEmitter(Archetype::ISound* arch)
{
    // The caller's FUN_00428f80(0x68) (malloc) with its null test. Every caller passes a found
    // archetype.
    void* const block = SoundSourceAlloc(0x68);
    if (block == nullptr)
        return nullptr;
    CEquipSoundEmitter* const emitter = new (block)
        CEquipSoundEmitter(BlockFlagByte(block), arch);
    return emitter;
}

Archetype::ISound* GetClientEquipSoundEmitterArch(ISoundSource* emitter)
{
    // The engine emitter's +0x64, read raw by FUN_00528240.
    return static_cast<CEquipSoundEmitter*>(emitter)->GetEmitterArch();
}

unsigned char PlayClientSoundArch(Archetype::ISound* arch, SoundPlayKey const* playKey,
                                  ISoundSource** outHandle, unsigned char altStart)
{
    // FUN_00428680 (cdecl). Arch is a SoundImpl or a VoiceMsg (HUD_Comm): table calls only.
    Archetype::ISound* const soundArch = arch;
    if (soundArch == nullptr)
        return 0;

    // Each pool is Heap::Malloc'd directly; a null block skips the constructor and retail then
    // faults on the flag byte -- there is no failure path. The key's flags are read as one byte.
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

    // With a key: flag bit 1 = key bit 3, bit 0 = key bit 0, +0x1c = the key's attenuation,
    // then slot 35 with the key's position (Source3D: the world position; the other two
    // tables: a do-nothing). Slot 35 takes a non-const pointer and only reads it.
    if (playKey != nullptr)
    {
        unsigned char bits = source->GetFlags();
        bits = (unsigned char)((((*keyFlags >> 2) ^ bits) & 2u) ^ bits);
        bits = (unsigned char)(((*keyFlags ^ bits) & 1u) ^ bits);
        source->SetFlags(bits);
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
    // FUN_0042a2a0 on a Sound::StreamedSource the Gf script started (FUN_0044f610).
    return static_cast<CStreamedSource*>(handle)->Restart(arch, offset);
}

unsigned char PlayClientSoundArchIfIdle(Archetype::ISound* arch, SoundPlayKey const* playKey,
                                        ISoundSource** outHandle)
{
    // FUN_004285f0.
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

void PlayOrRewindClientSoundArch(Archetype::ISound* arch, SoundPlayKey const* playKey, ISoundSource** outHandle)
{
    // FUN_00428640.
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

void StopClientSoundArch(Archetype::ISound* arch)
{
    // FUN_004285c0: the next node is loaded before the match test, so a source that Stop
    // unlinks does not break the walk; the head is re-read after the call.
    for (PlayingSourceList::Iterator it = g_PlayingSources.begin(); it != g_PlayingSources.end();)
    {
        CSoundSource* const source = *it;
        ++it;
        if (static_cast<void*>(source->GetArch()) == arch)
            source->Stop();
    }
}

int CountClientSoundArchSources(Archetype::ISound* arch)
{
    // FUN_00428000 (cdecl).
    int count = 0;
    for (CSoundSource* const source : g_PlayingSources)
    {
        if (static_cast<void*>(source->GetArch()) == arch)
            count = count + 1;
    }
    return count;
}

void PauseAllClientSounds()
{
    // FUN_00428550 (cdecl): the next node is read after the call.
    for (PlayingSourceList::Iterator it = g_PlayingSources.begin(); it != g_PlayingSources.end(); ++it)
        (*it)->Pause();
}

void ResumePausedClientSounds()
{
    // FUN_00428580 (cdecl): the next node is read after the calls.
    for (PlayingSourceList::Iterator it = g_PlayingSources.begin(); it != g_PlayingSources.end(); ++it)
    {
        CSoundSource* const source = *it;
        if (source->IsPaused() != 0)
            source->Resume();
    }
}

unsigned char BindClientBackgroundMusic(ISoundSource** outSource)
{
    return BindSource(g_BackgroundMusic, outSource);
}

unsigned char BindClientBackgroundAmbient(ISoundSource** outSource)
{
    return BindSource(g_BackgroundAmbient, outSource);
}

unsigned char SetClientBackgroundMusic(unsigned nicknameID, unsigned flags, float fade)
{
    return WriteBackgroundSource(&g_BackgroundMusic, nicknameID, flags, fade, 3);
}

unsigned char SetClientBackgroundAmbient(unsigned nicknameID, unsigned flags, float fade)
{
    return WriteBackgroundSource(&g_BackgroundAmbient, nicknameID, flags, fade, 4);
}

// Helpers local to this file.
namespace
{
    // The shared body of FUN_00428c50 / FUN_00428d00 (they differ only in the global they
    // read). A target above 1e8 (DAT_005ca158) is replaced by the ducking down_by of the audio
    // mode (DAT_006108d8 in mode 3, else DAT_006108e4 -- FUN_00428be0's pair); a rate above 1e8
    // takes that mode's down_time as the fade time.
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

void FadeClientBackgroundMusic(int unused, float targetDB, float rate)
{
    // FUN_00428c50 (cdecl) on DAT_00667cb0. Unused is never read (callers pass 3).
    (void)unused;
    FadeBackgroundSource(g_BackgroundMusic, targetDB, rate);
}

void FadeClientBackgroundAmbient(int unused, float targetDB, float rate)
{
    // FUN_00428d00 (cdecl) on DAT_00667cb4. Unused is never read (callers pass 3).
    (void)unused;
    FadeBackgroundSource(g_BackgroundAmbient, targetDB, rate);
}

void PushClientSoundDucking()
{
    // FUN_00428db0 — the first push arms the spaceflight duck from DAT_006108e8 / DAT_006108e4,
    // read directly -- not through FUN_00428be0, so the RTC pair is never used here whatever
    // the audio mode.
    if (g_DuckRefCount == 0)
    {
        g_DuckTimer = GetClientSpaceflightDuckDownTime();
        g_DuckTargetDB = GetClientSpaceflightDuckDownBy();
    }
    ++g_DuckRefCount;
}

void PopClientSoundDucking()
{
    // FUN_00428de0 — retail always uses `ducking_spaceflight_up_time` here, even in RTC mode.
    --g_DuckRefCount;
    if (g_DuckRefCount == 0)
    {
        g_DuckTargetDB = 0.f;
        g_DuckTimer = GetClientSpaceflightDuckUpTime();
    }
}

void StopAllClientSoundsExceptArch(Archetype::ISound* keepArch)
{
    // FUN_00428430 (cdecl).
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

void StopAllClientSounds()
{
    // FUN_004284f0.
    StopAllClientSoundsExceptArch(nullptr);
    if (g_AliveSoundSourceCount != 0)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: sound reference count leaks detected: %d sounds",
              g_SoundCpp, 0x4da, g_AliveSoundSourceCount);
    }
    // Retail shrink order.
    g_SourceHeap.Shrink();
    g_Source3DHeap.Shrink();
    g_StreamedHeap.Shrink();
}

ICamera* GetClientSoundListenerObject()
{
    // FUN_0040f130.
    return g_SoundListenerObject;
}

void SetClientSoundListenerObject(ICamera* cameraOrNull)
{
    // FUN_0040f140.
    g_SoundListenerObject = cameraOrNull;
}

void TickClientSoundMixer(ICamera* camera, float deltaSeconds)
{
    // FUN_00428040 (cdecl Camera, Dt). DAT_00667cb8 = 0 first.
    g_MixerRankedCount = 0;

    // (1) The global ducking fade. A timer below zero means none (NaN runs). The timer drops by
    // Dt (stored as a float, the x87 value tested); NaN takes the blend, whose remaining time
    // is re-read from the stored float.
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

    // (2) The listener. DAT_00667c5c/60/64 are a function-local static in retail (guard bit
    // DAT_00667c68), zero until first written. The velocity comes from FUN_0040f130's object,
    // not the camera. With no camera the manager's own listener (slot 22) is read back.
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

    // (3) The voice budget: 0x80, or `max_submitted_sounds` (FUN_005b3860) when [AUDIO] is
    // set -- the upper bound compared unsigned, the lower signed.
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

    // (4) The audible sources: DAT_00667c70 walked from the LAST node back to the first. A
    // score equal to DAT_00667c58 (a NaN is ranked) or a full table takes the start latch
    // instead of a place in DAT_00667a58.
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
            unsigned char const flags = source->GetFlags();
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
    // start latch for every ranked source, then the table to ISoundManager slot 38.
    if (DALib::g_Sound != nullptr)
    {
        MixerSortRanked(g_MixerRanked, g_MixerRanked + g_MixerRankedCount);
        if (g_MixerRankedCount > maxVoices)
            g_MixerRankedCount = maxVoices;
        for (unsigned index = 0; index < g_MixerRankedCount; ++index)
        {
            CSoundSource* const source = g_MixerRanked[index];
            if ((source->GetFlags() & SOURCE_STARTED) == 0)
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

int CreateSoundArchWav(Archetype::ISound* arch, IFileSystem* parentFs)
{
    // FUN_0042b5e0 (cdecl). One function for both archetype kinds: the SoundImpl (FUN_0042b840)
    // and the VoiceMsg (FUN_00431220) differ only in what their slots 1/10/13 return.
    if (DALib::g_Sound == nullptr || DALib::g_Data == nullptr)
        return -1;

    char const* const relPath = arch->GetFileName();

    // The wav is opened as its own IFileSystem ("FileSystem", UTF inside ParentFs or DOS
    // through DALib::g_Data) and that component, not a path, goes to ISoundManager slot 33. This
    // is what lets a VoiceMsg read its wav out of the profile .utf.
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
        // FUN_005b3510(4) (USE_3D_SOUNDS) against DAT_005c75dc (1.0f).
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
    // FUN_00431260's tail. The caller has already tested SmArchId against -1.
    DALib::g_Sound->DestroyArchetype(smArchID);
}

// Helpers local to this file.
namespace
{
    // LAB_00428e00 / e30 / e60 / e90 / ec0 — the audio_music / audio_ambient / audio_sfx /
    // audio_interface / audio_voice option callbacks: a 0..1 slider becomes 10*log2(x), floored
    // at -96 dB (the threshold 0.0012886 is exactly 2^-9.6).
    float LinearToOptionDB(float linear)
    {
        // Unordered takes -96 too.
        if (!(linear > 0.0012886f)) // DAT_005ca168
            return -96.f;           // DAT_005ca16c
        // DAT_005ca160 = 10 / ln 2.
        return (float)(log((double)linear) * 14.426950454711914);
    }
} // namespace

void SetClientAudioMusicVolume(float linear)
{
    g_AudioMusicDB = LinearToOptionDB(linear);
}

void SetClientAudioAmbientVolume(float linear)
{
    g_AudioAmbientDB = LinearToOptionDB(linear);
}

void SetClientAudioSfxVolume(float linear)
{
    g_AudioSfxDB = LinearToOptionDB(linear);
}

void SetClientAudioInterfaceVolume(float linear)
{
    g_AudioInterfaceDB = LinearToOptionDB(linear);
}

void SetClientAudioVoiceVolume(float linear)
{
    g_AudioVoiceDB = LinearToOptionDB(linear);
}

Archetype::ISound* GetClientSoundSourceArch(ISoundSource* source)
{
    // Sound::Source +0x18, the archetype Start (FUN_004291c0) stored. No null test.
    return static_cast<CSoundSource*>(source)->GetArch();
}

Archetype::ISound* GetClientSoundArchLinked(Archetype::ISound* arch)
{
    // Archetype slot 12 (+0x30), FUN_0042bf70 for a SoundImpl.
    return arch->GetLinked();
}

float GetClientSoundArchRandomPitch(Archetype::ISound* arch)
{
    // Archetype slot 11 (+0x2c), LAB_0042bf10 for a SoundImpl.
    return arch->GetRandomPitch();
}

unsigned GetClientSoundArchID(Archetype::ISound* arch)
{
    // Archetype +0x04, the nickname id. No null test.
    return static_cast<CClientSoundArch*>(arch)->GetNicknameID();
}

// FUN_0042ac30 — the `sound_level_of_detail` option callback (LAB_005b4bd0): store the new
// level (DAT_00667ce4), then re-resolve the lod link (FUN_0042bf90) of every registered
// archetype in id order.
void SetClientSoundLOD(int lod)
{
    if (lod == g_SoundLOD)
        return;
    g_SoundLOD = lod;
    std::map<unsigned, CClientSoundArch*>::iterator it = g_SoundArchs.begin();
    for (; it != g_SoundArchs.end(); ++it)
        it->second->ResolveLOD(g_SoundLOD);
}

void SetClientSoundSourceCone(ISoundSource* sourcePtr, float innerAngle, float outerAngle)
{
    // FUN_00429ea0 (thiscall, RET 8) — Sound::Source3D, not a vtable slot; retail calls it
    // directly. Writes +0x54 / +0x58; no test of the source.
    CSpatialSource* const source =
        static_cast<CSpatialSource*>(sourcePtr);
    source->SetConeAngles(innerAngle, outerAngle);
}

void SetClientSoundSourceConeOutsideVolume(ISoundSource* sourcePtr, float volume)
{
    // FUN_00429f10 (thiscall, RET 4) — Sound::Source3D: writes +0x5c; no test of the source.
    CSpatialSource* const source =
        static_cast<CSpatialSource*>(sourcePtr);
    source->SetConeOutsideVolume(volume);
}

void SetClientSoundSourceType(ISoundSource* sourcePtr, int type)
{
    // A plain store into the source's +0x04 (HUD_Comm's FUN_004cae10). No null test: the
    // callers only reach it after a successful FUN_00428680.
    static_cast<CSoundSource*>(sourcePtr)->SetType(type);
}

bool ClientSoundFadeDB(float fromDB, float toDB, float dt, float* remaining, float* outDB)
{
    // FUN_00427940 (cdecl).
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

    double const k = (double)0.230258509516716f; // DAT_005c9cf4 (float)
    double const from = exp((double)fromDB * k);
    double const to = exp((double)toDB * k);
    double const linear =
        from + (to - from) * ((double)dt / (newRemaining + (double)dt));

    // DAT_005c9cf0 (float 10^-9.6); NaN takes -96 too.
    if (!(linear > (double)(2.5118898627773945e-10f)))
    {
        *outDB = -96.0f;
        return true;
    }
    // DAT_005c9ce8 (double 10.0).
    *outDB = (float)(log10(linear) * 10.0);
    return true;
}
