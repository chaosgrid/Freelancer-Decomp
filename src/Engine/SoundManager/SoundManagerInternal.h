// Declarations private to SoundManager.dll: the sound archetype, instance list nodes, the
// manager object and its factory, and the DirectSound and EAX identifiers it uses.
//
// The ABI that other modules see is src/include/SoundManager/SoundManager.h; the implementation is in
// SoundManager.cpp.
//
// Retail: SoundManager.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "DACOM/DacomComponentFactory.h"
#include "SoundManager/SoundManager.h"
#include "SoundManager/AcmMp3Driver.h"
#include "LuaProfile/LuaProfile.h"
#include "SDK/DSound8.h"
#include <mmreg.h>
#include <aviriff.h>
#include <stddef.h>

static const unsigned long AGG_DESC_SIZE = 0x14;
static const unsigned long REGISTER_PRIORITY = 0x40000000;

static const char g_ComponentName[] = "SoundManager";


// The original's source path, which the FDUMP messages report.
static const char g_SourcePath[] =
    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\SoundManager\\SoundMan.cpp";
// The source path of the statically linked WavLib.
static const char g_WavLibSource[] =
    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\WavLib\\wavlib.cpp";

// The original's values: the IIDs end in E5 60 where the DirectSound SDK has A7 70.
static const GUID CLSID_DIRECT_SOUND = {
    0x47D4D946, 0x62E8, 0x11CF, {0x93, 0xBC, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00}};
static const GUID IID_DIRECT_SOUND_RETAIL = {
    0x279AFA83, 0x4981, 0x11CE, {0xA5, 0x21, 0x00, 0x20, 0xAF, 0x0B, 0xE5, 0x60}};
static const GUID IID_DIRECT_SOUND3D_LISTENER_RETAIL = {
    0x279AFA84, 0x4981, 0x11CE, {0xA5, 0x21, 0x00, 0x20, 0xAF, 0x0B, 0xE5, 0x60}};
static const GUID IID_DIRECT_SOUND3D_BUFFER_RETAIL = {
    0x279AFA86, 0x4981, 0x11CE, {0xA5, 0x21, 0x00, 0x20, 0xAF, 0x0B, 0xE5, 0x60}};
// IID_IDirectSoundNotify (SetupInstanceNotify).
static const GUID IID_DIRECT_SOUND_NOTIFY = {
    0xB0210783, 0x89CD, 0x11D0, {0xAF, 0x08, 0x00, 0xA0, 0xC9, 0x25, 0xCD, 0x16}};

// IKsPropertySet — SDK tail differs; QI fail only disables EAX.
static const GUID IID_KS_PROPERTY_SET = {
    0x31EFAC30, 0x515C, 0x11D0, {0xA9, 0xAA, 0x00, 0xAA, 0x00, 0x61, 0xBE, 0x93}};
static const GUID DS_PROP_SET_EAX20_LISTENER = {
    0x4A4E6FC0, 0xC341, 0x11D1, {0xB7, 0x3A, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00}};
static const GUID DS_PROP_SET_EAX20_BUFFER = {
    0x4A4E6FC1, 0xC341, 0x11D1, {0xB7, 0x3A, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00}};

// The PCM descriptor ISoundManager::CreateArchetypeFromSource reads and hands to
// CSoundArchetype::FillFromPcm. Field_0x10 is not read; nothing past Samples is.
struct SoundPcmSource
{
    // FillFromPcm's fmt8: channels, bytes per sample, rate, block align.
    unsigned short Format[4];
    unsigned long LoopStart;
    unsigned long LoopEnd;
    unsigned long Field_0x10;   // not read by CreateArchetypeFromSource
    unsigned long ByteCount;
    void* Samples;
};

// The parser-bind facet; not in the aggregator's interface table. BindParser binds
// IProfileParser.
struct ISoundManagerParserBind : IDAComponent
{
    virtual Genresult DACOM_API BindParser() = 0;
};

class CSoundArchetype final : public ISoundArchetype
{
public:
    CSoundArchetype();
    ~CSoundArchetype();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;
    Genresult DACOM_API GetFormat(void* out) override;
    Genresult DACOM_API GetSamples(void* out) override;
    unsigned long DACOM_API GetNumFrames() override;
    float DACOM_API GetGain() override;
    unsigned long DACOM_API GetChannelCount() override;
    unsigned long DACOM_API GetDurationMs() override;
    Genresult DACOM_API SetSamples(void* a, void* b) override;
    Genresult DACOM_API SetGain(float inGain) override;
    unsigned long DACOM_API IsReady() override;
    Genresult DACOM_API GetLoopRange(unsigned long* start, unsigned long* end) override;

    Genresult FillFromPcm(const unsigned short* fmt8, unsigned long byteCount,
                          unsigned long loopStart, unsigned long loopEnd, const void* samples,
                          IDirectSound* directSound, unsigned long inFlags);
    // The caller opens the file as an IFileSystem and this reads the RIFF straight out of its
    // mapping (WavLibLoad). No path is involved.
    Genresult FillFromWav(IDAComponent* fileSystem, IDirectSound* directSound,
                          unsigned long inFlags);

    unsigned short GetNSamplesPerSec() const { return m_NSamplesPerSec; }
    unsigned short GetNBlockAlign() const { return m_NBlockAlign; }
    unsigned long GetLoopStart() const { return m_LoopStart; }
    unsigned long GetLoopEnd() const { return m_LoopEnd; }
    unsigned long GetFlags() const { return m_Flags; }
    IDirectSoundBuffer* GetBuffer() const { return m_Buffer; }

private:
    unsigned short m_NChannels;
    unsigned short m_BytesPerSample;
    unsigned short m_NSamplesPerSec;
    unsigned short m_NBlockAlign;
    unsigned long m_LoopStart;
    unsigned long m_LoopEnd;
    unsigned long m_NumFrames;
    float m_Gain;
    unsigned long m_DurationMs;
    unsigned long m_Flags;
    IDirectSoundBuffer* m_Buffer;
    unsigned char m_SamplesReady;
    unsigned long m_RefCount;
};

struct ArchMapEntry
{
    int ID;
    CSoundArchetype* Archetype;
};

// SoundInstanceNode::StatusFlags.
enum InstanceStatus
{
    INSTANCE_HARDWARE = 0x1,      // playing in a hardware buffer
    INSTANCE_NOTIFY = 0x2,        // loop-end notification armed (SetupInstanceNotify)
    INSTANCE_SOFTWARE = 0x4,      // DSBCAPS_LOCSOFTWARE buffer
    INSTANCE_WANT_HARDWARE = 0x8,  // MaybeMigrateHwSw picked hardware
    INSTANCE_INSTANCE3D = 0x10,           // has an IDirectSound3DBuffer
    INSTANCE_FREQUENCY = 0x20,    // frequency control works
    INSTANCE_STARTED = 0x40,      // Play has been issued
};

// QuerySupport result bits of IKsPropertySet (KSPROPERTY_SUPPORT_GET / _SET).
enum KsPropertySupport
{
    KS_PROPERTY_SUPPORT_GET = 0x1,
    KS_PROPERTY_SUPPORT_SET = 0x2,
};

// A node of the global and the pending instance list: the two links, then the payload of one
// playing sound.
struct SoundInstanceNode
{
    SoundInstanceNode* Next;
    SoundInstanceNode* Prev;
    ISoundSource* PlayKey;
    IDirectSoundBuffer* Buffer;
    IDirectSound3DBuffer* Buffer3d;
    HANDLE NotifyEvent;            // armed by SetupInstanceNotify
    unsigned long LoopStartBytes;
    unsigned long LoopEndBytes;    // notify offset / loop-end bytes
    unsigned long AttachedIndex;   // the node's index in the attached list, set by MixerTick
    unsigned long StatusFlags;
    unsigned long DsCapsFlags;
    float DistSq;
    float MaxDistance;
    float MaxDistSq;
    float MinDistance;
    float MinDistSq;
    Vector Position;
    Vector Direction;               // listener -> source
    unsigned char Is3DCache;
    unsigned long LastStartTick;
};

struct AttachedNode
{
    AttachedNode* Next;
    AttachedNode* Prev;
    ISoundSource* PlayKey;
};

class CSoundManager;

class CSoundInner final : public IDAComponent
{
public:
    CSoundInner();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    void SetSelf(CSoundManager* value) { m_Self = value; }
    void Init(CSoundManager* self)
    {
        m_RefCount = 1;
        m_Self = self;
    }

private:
    unsigned long m_RefCount;
    CSoundManager* m_Self;
};

// QueryInterface (no null checks), AddRef and Release are CDacomComponentFactory's.
class CSoundManagerFactory final : public CDacomComponentFactory
{
public:
    CSoundManagerFactory();

    Genresult DACOM_API CreateInstance(ComponentDesc* desc, void** instance) override;
};

class CSoundManager final : public ISoundManager,
                            public ISoundManagerStatus,
                            public ISoundManagerParserBind
{
public:
    CSoundManager();
    ~CSoundManager();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    Genresult DACOM_API SetPcmFormat(unsigned short* fmt) override;
    Genresult DACOM_API GetPcmFormat(unsigned short* fmt) override;
    Genresult DACOM_API SetMasterGain(float gain) override;
    Genresult DACOM_API SetMaxChannels(unsigned long count) override;
    Genresult DACOM_API SetSpeakerConfig(unsigned long index) override;
    float DACOM_API GetMasterGain() override;
    unsigned long DACOM_API GetMaxChannels() override;
    unsigned long DACOM_API GetSpeakerConfig() override;
    Genresult DACOM_API SetEaxPreview(int env, float vol, float decay, float damp) override;
    Genresult DACOM_API GetEaxPreview(unsigned long* env, unsigned long* vol, unsigned long* decay,
                                      unsigned long* damp) override;
    Genresult DACOM_API SetOrientation(Vector* front, Vector* up) override;
    Genresult DACOM_API SetOrientationFromMatrix(const Matrix* orient) override;
    Genresult DACOM_API SetListenerPosition(Vector* pos) override;
    Genresult DACOM_API SetListenerVelocity(Vector* vel) override;
    Genresult DACOM_API SetDistanceFactor(float value) override;
    Genresult DACOM_API SetDopplerFactor(float value) override;
    Genresult DACOM_API SetRolloffFactor(float value) override;
    Genresult DACOM_API GetOrientationSpace(Vector* pos, Vector* vel) override;
    Genresult DACOM_API GetOrientationMatrix(Matrix* out9) override;
    Genresult DACOM_API GetListenerPosition(Vector* out) override;
    Genresult DACOM_API GetListenerVelocity(Vector* out) override;
    float DACOM_API GetDistanceFactor() override;
    float DACOM_API GetDopplerFactor() override;
    float DACOM_API GetRolloffFactor() override;
    Genresult DACOM_API EaxGetInstance(void* id, GUID* set, unsigned long prop, void* buf,
                                       unsigned long cb, unsigned long* pcb) override;
    Genresult DACOM_API EaxSetInstance(void* id, GUID* set, unsigned long prop, void* data,
                                       unsigned long cb) override;
    Genresult DACOM_API EaxGetPrimary(GUID* set, unsigned long prop, void* buf, unsigned long cb,
                                      unsigned long* pcb) override;
    Genresult DACOM_API EaxSetPrimary(GUID* set, unsigned long prop, void* data,
                                      unsigned long cb) override;
    int DACOM_API CreateArchetypePcm(void* fmt, unsigned long byteCount, unsigned long loopStart,
                                     unsigned long loopEnd, void* samples,
                                     unsigned long archFlags) override;
    int DACOM_API CreateArchetypeFromSource(void* source, unsigned long archFlags) override;
    int DACOM_API CreateArchetypeFromWav(IDAComponent* fileSystem, unsigned long archFlags) override;
    Genresult DACOM_API DestroyArchetype(int id) override;
    Genresult DACOM_API QueryArchetype(int id, void** out) override;
    Genresult DACOM_API AttachPlayKey(ISoundSource* playKey, unsigned long index) override;
    Genresult DACOM_API DetachPlayKey(ISoundSource* playKey) override;
    Genresult DACOM_API ReplaceAttachedList(void** keys, unsigned long count) override;
    unsigned long DACOM_API GetAttachedCount() override;
    unsigned long DACOM_API GetPlayingCount() override;
    Genresult DACOM_API StartupDevice(HWND hwnd, unsigned long flags) override;
    Genresult DACOM_API ShutdownDevice() override;
    Genresult DACOM_API GetDirectSound(IDirectSound** out) override;
    unsigned long DACOM_API GetTickCountSlot() override;
    Genresult GetDeviceSnapshot(void* out) override;
    Genresult DACOM_API MixerTick(ISoundListenerPose* listenerPose) override;
    Genresult DACOM_API StopInstanceBuffer(ISoundSource* playKey) override;
    Genresult DACOM_API PlayInstanceBuffer(ISoundSource* playKey) override;
    Genresult DACOM_API GetArchetypeFormat(void* id, void* out) override;
    Genresult DACOM_API GetArchetypeSamples(void* id, void* out) override;
    unsigned long DACOM_API GetArchetypeFrames(void* id) override;
    float DACOM_API GetArchetypeGain(void* id) override;
    unsigned long DACOM_API GetArchetypeChannels(void* id) override;
    Genresult DACOM_API SetArchetypeSamples(void* a, void* b, void* c) override;
    unsigned long DACOM_API GetArchetypeReady(void* id) override;

    Genresult DACOM_API GetInstanceStatus(int index, void* out) override;
    Genresult DACOM_API BindParser() override;

    void BindOuter(AggregatedComponentDesc* desc);
    Genresult CreateDirectSound();
    void DumpDeviceNotices();
    void ApplyListener();
    void ReleaseCom();
    CSoundArchetype* LookupArchetype(int id);
    int InsertArchetype(CSoundArchetype* archetype);
    void DestroyAllArchetypes();
    void StopInstancesForArch(int archID);
    void ClearAttached();
    SoundInstanceNode* FindInstanceByKey(ISoundSource* playKey);
    SoundInstanceNode* CreateInstanceFromKey(ISoundSource* playKey);
    AttachedNode* FindAttached(ISoundSource* playKey);
    void UnlinkInstance(SoundInstanceNode* node);
    unsigned char MixerApplyInstance(SoundInstanceNode* node);
    void MixerApplyEax(SoundInstanceNode* node);
    void RefreshInstancePose(SoundInstanceNode* node);
    unsigned char MixerAllowCreate(ISoundSource* playKey);
    unsigned char MaybeMigrateHwSw(SoundInstanceNode* node, unsigned long hwUsed);
    void LinkPendingInstance(SoundInstanceNode* node);
    void SplicePendingInstances();
    unsigned char MixerSetStartOffset(SoundInstanceNode* node);
    void ApplyListenerFromSource(ISoundListenerPose* pose);
    unsigned char OneShotAlreadyExpired(ISoundSource* playKey);
    unsigned char SetupInstanceNotify(SoundInstanceNode* node);

private:
    unsigned char m_ParserBound;
    char m_DeviceIDString[0x28];
    GUID m_DeviceGUID;
    float m_MasterGain;
    unsigned long m_CurrentTickMs;       // GetTickCount() snapshot for MixerTick
    unsigned long m_FreeHwMixingBuffers; // DSCAPS::dwFreeHwMixingAllBuffers
    unsigned long m_MaxChannels;
    int m_EaxEnv;
    float m_EaxVol;
    float m_EaxDecay;
    float m_EaxDamp;
    unsigned long m_SavedEaxEnv;   // cached EAX preset for restore
    unsigned long m_SavedEaxVol;   // cached EAX volume bits for restore
    unsigned long m_SavedEaxDecay; // cached EAX decay bits for restore
    unsigned long m_SavedEaxDamp;  // cached EAX damping bits for restore
    int m_ReverbMix;               // reverbMix from the ini, truncated; nothing reads it
    unsigned long m_Ds3DAlgGUID0;  // DS3DALG GUID dword 0
    unsigned long m_Ds3DAlgGUID1;
    unsigned long m_Ds3DAlgGUID2;
    unsigned long m_Ds3DAlgGUID3;
    unsigned long m_Flags;
    unsigned long m_CapsFlags;
    unsigned long m_FreeHw3DBuffers; // DSCAPS::dwFreeHw3DAllBuffers
    unsigned long m_SampleRate;
    unsigned long m_Channels;
    unsigned long m_BitsPerSample;
    int m_CoordScale;
    Vector m_Front;
    Vector m_Up;
    // The original has a third Vector here that only its constructor writes (zeros); nothing
    // reads it.
    Vector m_Position;
    Vector m_Velocity;
    float m_DistanceFactor;
    float m_DopplerFactor;
    float m_RolloffFactor;
    float m_Max3DPan;
    HWND m_Window;                // not written by the constructor
    ArchMapEntry* m_ArchEntries;  // the original keeps a std::map here
    unsigned long m_ArchCount;
    unsigned long m_ArchCap;
    unsigned char m_ArchEmpty;
    // The size field of the original's map; the array above keeps its own count in
    // m_ArchCount and does not use it.
    unsigned long m_ArchMapSize;
    AttachedNode* m_AttachedListAllocator; // std::list allocator slot
    AttachedNode* m_AttachedSentinel;
    unsigned long m_AttachedCount;
    SoundInstanceNode* m_InstanceListAllocator; // std::list allocator slot
    SoundInstanceNode* m_InstanceSentinel;
    unsigned long m_InstanceEmbeddedCount; // the play count is g_InstanceCount
    unsigned long m_NextArchID;
    IDirectSound3DListener* m_Listener;
    IDirectSound* m_DirectSound;
    IDirectSoundBuffer* m_Primary;
    IProfileParser* m_Parser;
    unsigned char m_CoInitialized;
    IDAComponent* m_Controlling;
    CSoundInner m_Inner;
};

// A one-method sink WavLib hands the decoded sound to. The only implementation is
// CArchetypeWavSink, which CSoundArchetype::FillFromWav keeps on the stack. It is consumed
// while the file mapping (PCM) or the ACM output buffer is still live.
class CWavSink
{
public:
    virtual unsigned char Consume(const unsigned short* fmt8, const void* samples,
                                  unsigned long byteCount) = 0;
};

struct IFileSystem;

// WavLib.cpp: map the file through the file system, walk RIFF/WAVE and hand the decoded sound
// to the sink. Returns the sink's result, 0 on any failure.
unsigned char WavLibLoad(IFileSystem* fileSystem, CWavSink* sink);
