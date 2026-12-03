// Declarations private to SoundManager.dll: the sound archetype, instance list nodes, the
// manager object and its factory, and the DirectSound and EAX identifiers it uses.
//
// The ABI that other modules see is src/include/SoundManager/SoundManager.h; the implementation is in
// SoundManager.cpp.
//
// Retail: SoundManager.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "DACOM/DacomComponentFactory.h"   // CDacomComponentFactory
#include "SoundManager/SoundManager.h"
#include "LuaProfile/LuaProfile.h"
#include "SDK/DSound8.h"
#include <mmreg.h>
#include <aviriff.h>
#include <stddef.h>

static const unsigned long AGG_DESC_SIZE = 0x14;
static const unsigned long REGISTER_PRIORITY = 0x40000000;

static const char g_ComponentName[] = "SoundManager";


// s_C:\work\... at .data:06eea070 (21 FDUMP sites in SoundMan.cpp code).
static const char g_RetailSource[] =
    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\SoundManager\\SoundMan.cpp";
// .data:06eeadd4 - the statically linked WavLib (FDUMP sites 06ee867d, 8812, 883f, 88f8).
static const char g_WavLibSource[] =
    "C:\\work\\builds\\dalibs\\dalibs-build\\build\\Src\\WavLib\\wavlib.cpp";
static const char g_FdumpErrorFmt[] = "%s(%d) : ERROR:General:%s";
static const char g_FdumpWarningFmt[] = "%s(%d) : WARNING:General:%s";
static const char g_FdumpNoticeFmt[] = "%s(%d) : NOTICE:General:%s";

// Retail DAT_06ee91cc / 06ee91bc / 06ee91ac — last word E5 60, not SDK A7 70.
static const GUID CLSID_DIRECT_SOUND = {
    0x47D4D946, 0x62E8, 0x11CF, {0x93, 0xBC, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00}};
static const GUID IID_DIRECT_SOUND_RETAIL = {
    0x279AFA83, 0x4981, 0x11CE, {0xA5, 0x21, 0x00, 0x20, 0xAF, 0x0B, 0xE5, 0x60}};
static const GUID IID_DIRECT_SOUND3D_LISTENER_RETAIL = {
    0x279AFA84, 0x4981, 0x11CE, {0xA5, 0x21, 0x00, 0x20, 0xAF, 0x0B, 0xE5, 0x60}};
static const GUID IID_DIRECT_SOUND3D_BUFFER_RETAIL = {
    0x279AFA86, 0x4981, 0x11CE, {0xA5, 0x21, 0x00, 0x20, 0xAF, 0x0B, 0xE5, 0x60}};
// DAT_06ee918c — IID_IDirectSoundNotify (FUN_06ee1a40 QI).
static const GUID IID_DIRECT_SOUND_NOTIFY = {
    0xB0210783, 0x89CD, 0x11D0, {0xAF, 0x08, 0x00, 0xA0, 0xC9, 0x25, 0xCD, 0x16}};

// IKsPropertySet — SDK tail differs; QI fail only disables EAX.
static const GUID IID_KS_PROPERTY_SET = {
    0x31EFAC30, 0x515C, 0x11D0, {0xA9, 0xAA, 0x00, 0xAA, 0x00, 0x61, 0xBE, 0x93}};
static const GUID DS_PROP_SET_EAX20_LISTENER = {
    0x4A4E6FC0, 0xC341, 0x11D1, {0xB7, 0x3A, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00}};
static const GUID DS_PROP_SET_EAX20_BUFFER = {
    0x4A4E6FC1, 0xC341, 0x11D1, {0xB7, 0x3A, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00}};

// A WAVE chunk whose payload is one dword, as the WavLib reader (FUN_06ee8960) reads it:
// 'fact' (the sample count, taken when cb >= 4) and 'trim' (taken when cb == 4).
struct RiffDwordChunk
{
    RIFFCHUNK header;   // +0x00
    DWORD value;        // +0x08
};
static_assert(offsetof(RiffDwordChunk, value) == 8, "dword chunk Value");
static_assert(sizeof(RiffDwordChunk) == 0xC, "dword chunk 0xC");

// The PCM descriptor ISoundManager::CreateArchetypeFromSource reads (LAB_06ee2dc0) and hands
// to CSoundArchetype::FillFromPcm. +0x10 is not read; nothing past +0x1C is.
struct SoundPcmSource
{
    unsigned short format[4];   // +0x00 FillFromPcm's Fmt8: channels, bytes per sample, rate,
                                //       block align
    unsigned long loopStart;    // +0x08
    unsigned long loopEnd;      // +0x0C
    unsigned long Field_0x10;   // +0x10 not read by CreateArchetypeFromSource (LAB_06ee2dc0)
    unsigned long byteCount;    // +0x14
    void* samples;              // +0x18
};
static_assert(offsetof(SoundPcmSource, loopStart) == 0x08, "pcm source LoopStart");
static_assert(offsetof(SoundPcmSource, loopEnd) == 0x0C, "pcm source LoopEnd");
static_assert(offsetof(SoundPcmSource, byteCount) == 0x14, "pcm source ByteCount");
static_assert(offsetof(SoundPcmSource, samples) == 0x18, "pcm source Samples");

// AGGDESC 0x14 for this factory (same layout as SystemContainer children).
struct SoundAggDesc
{
    unsigned long size;
    const char* name;
    IDAComponent* outer;
    IDAComponent** innerOut;
    const char* extra;
};

// Nested vtbl @ object +0x08 — not in the aggregator QI table. Slot 3 binds IProfileParser.
struct ISoundManagerParserBind : IDAComponent
{
    virtual Genresult DACOM_API BindParser() = 0; // +0x0C LAB_06ee56f0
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
    // Retail FUN_06ee1240: the caller opens the file as an IFileSystem and this reads the
    // RIFF straight out of its mapping (WavLib FUN_06ee8960). No path is involved.
    Genresult FillFromWav(IDAComponent* fileSystem, IDirectSound* directSound,
                          unsigned long inFlags);

    unsigned short m_NChannels;      // +0x04
    unsigned short m_BytesPerSample; // +0x06
    unsigned short m_NSamplesPerSec; // +0x08
    unsigned short m_NBlockAlign;    // +0x0A
    unsigned long m_LoopStart;       // +0x0C
    unsigned long m_LoopEnd;         // +0x10
    unsigned long m_NumFrames;       // +0x14
    float m_Gain;                    // +0x18
    unsigned long m_DurationMs;      // +0x1C
    unsigned long m_Flags;           // +0x20
    IDirectSoundBuffer* m_Buffer;    // +0x24
    unsigned char m_SamplesReady;   // +0x28
    unsigned long m_RefCount;        // +0x2C
};

struct ArchMapEntry
{
    int id;
    CSoundArchetype* archetype;
};

// SoundInstanceNode::statusFlags.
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

// Instance list node 0x60 (FUN_06ee7d50). Payload starts at +8.
struct SoundInstanceNode
{
    SoundInstanceNode* next;      // +0x00
    SoundInstanceNode* prev;      // +0x04
    ISoundSource* playKey;         // +0x08
    IDirectSoundBuffer* buffer;    // +0x0C
    IDirectSound3DBuffer* buffer3d;// +0x10
    HANDLE notifyEvent;            // +0x14 payload+0x0C (FUN_06ee1a40)
    unsigned long loopStartBytes;  // +0x18 payload+0x10
    unsigned long loopEndBytes;    // +0x1C payload+0x14 notify offset / loop-end bytes
    unsigned long capsFlags;       // +0x20 → Status +8 via node+0x28
    unsigned long statusFlags;     // +0x24
    unsigned long dsCapsFlags;     // +0x28
    float distSq;                  // +0x2C payload +0x24
    float maxDistance;             // +0x30
    float maxDistSq;               // +0x34
    float minDistance;             // +0x38
    float minDistSq;               // +0x3C
    Vector position;                // +0x40
    Vector direction;               // +0x4C listener→source (payload +0x44)
    unsigned char is3DCache;      // +0x58 payload+0x50
    unsigned long lastStartTick;   // +0x5C payload+0x54
};

struct AttachedNode
{
    AttachedNode* next;
    AttachedNode* prev;
    ISoundSource* playKey;
};

class CSoundManager;

class CSoundInner final : public IDAComponent
{
public:
    CSoundInner();

    Genresult DACOM_API QueryInterface(const char* iid, void** out) override;
    unsigned long DACOM_API AddRef() override;
    unsigned long DACOM_API Release() override;

    unsigned long m_RefCount;
    CSoundManager* m_Self;
};

// QueryInterface LAB_06ee8290 (no null checks), AddRef and Release are
// CDacomComponentFactory's.
class CSoundManagerFactory final : public CDacomComponentFactory
{
public:
    CSoundManagerFactory();

    Genresult DACOM_API CreateInstance(Aggdesc* desc, void** instance) override;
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

    void BindOuter(SoundAggDesc* desc);
    Genresult CreateDirectSound(); // FUN_06ee5730
    void DumpDeviceNotices();      // FUN_06ee5b20
    void ApplyListener();          // FUN_06ee6d50
    void ReleaseCom();
    CSoundArchetype* LookupArchetype(int id);
    int InsertArchetype(CSoundArchetype* archetype);
    void DestroyAllArchetypes();
    void StopInstancesForArch(int archID); // FUN_06ee4740
    void ClearAttached();
    SoundInstanceNode* FindInstanceByKey(ISoundSource* playKey);
    SoundInstanceNode* CreateInstanceFromKey(ISoundSource* playKey);
    AttachedNode* FindAttached(ISoundSource* playKey);
    void UnlinkInstance(SoundInstanceNode* node);
    unsigned char MixerApplyInstance(SoundInstanceNode* node);  // FUN_06ee64c0
    void MixerApplyEax(SoundInstanceNode* node);
    void RefreshInstancePose(SoundInstanceNode* node);
    unsigned char MixerAllowCreate(ISoundSource* playKey);
    unsigned char MaybeMigrateHwSw(SoundInstanceNode* node, unsigned long hwUsed); // FUN_06ee5f00
    void LinkPendingInstance(SoundInstanceNode* node);          // FUN_06ee7c00
    void SplicePendingInstances();                               // FUN_06ee7c70
    unsigned char MixerSetStartOffset(SoundInstanceNode* node); // FUN_06ee6b70
    void ApplyListenerFromSource(ISoundListenerPose* pose);      // FUN_06ee6e20
    unsigned char OneShotAlreadyExpired(ISoundSource* playKey);  // FUN_06ee6070
    unsigned char SetupInstanceNotify(SoundInstanceNode* node); // FUN_06ee1a40

    unsigned char m_ParserBound;     // +0x0C
    char m_DeviceIDString[0x28];      // +0x0D
    GUID m_DeviceGUID;                // +0x38
    float m_MasterGain;               // +0x48
    unsigned long m_CurrentTickMs;    // +0x4C GetTickCount() snapshot for MixerTick
    unsigned long m_FreeHwMixingBuffers; // +0x50 DSCAPS::dwFreeHwMixingAllBuffers
    unsigned long m_MaxChannels;      // +0x54
    int m_EaxEnv;                     // +0x58
    float m_EaxVol;                   // +0x5C
    float m_EaxDecay;                 // +0x60
    float m_EaxDamp;                  // +0x64
    unsigned long m_SavedEaxEnv;      // +0x68 cached EAX preset for restore
    unsigned long m_SavedEaxVol;      // +0x6C cached EAX volume bits for restore
    unsigned long m_SavedEaxDecay;    // +0x70 cached EAX decay bits for restore
    unsigned long m_SavedEaxDamp;     // +0x74 cached EAX damping bits for restore
    float m_ReverbMix;                // +0x78
    unsigned long m_Ds3DAlgGUID0;     // +0x7C DS3DALG GUID dword0 (ctor DAT_06ee95e4 = 0)
    unsigned long m_Ds3DAlgGUID1;     // +0x80 DAT_06ee95e8
    unsigned long m_Ds3DAlgGUID2;     // +0x84 DAT_06ee95ec
    unsigned long m_Ds3DAlgGUID3;     // +0x88 DAT_06ee95f0
    unsigned long m_Flags;            // +0x8C
    unsigned long m_CapsFlags;        // +0x90
    unsigned long m_FreeHw3DBuffers;  // +0x94 DSCAPS::dwFreeHw3DAllBuffers
    unsigned long m_SampleRate;       // +0x98
    unsigned long m_Channels;         // +0x9C
    unsigned long m_BitsPerSample;    // +0xA0
    int m_CoordScale;                 // +0xA4
    Vector m_Front;                    // +0xA8
    Vector m_Up;                       // +0xB4
    // Retail has a third Vector at +0xC0..+0xCB here that only its ctor writes (zeros, 06ee1d49)
    // and nothing reads; the port leaves it out, so every member below sits 0xC lower than in
    // retail.
    Vector m_Position;                 // +0xC0 (retail +0xCC)
    Vector m_Velocity;                 // +0xCC (retail +0xD8)
    float m_DistanceFactor;           // +0xD8 (retail +0xE4)
    float m_DopplerFactor;            // +0xDC (retail +0xE8)
    float m_RolloffFactor;            // +0xE0 (retail +0xEC)
    float m_Max3DPan;                 // +0xE4 (retail +0xF0)
    HWND m_Window;                    // +0xE8 (retail +0xF4) not written by FUN_06ee1b40
    ArchMapEntry* m_ArchEntries;     // +0xEC (retail +0xF8, FUN_06ee7620 std::map)
    unsigned long m_ArchCount;        // +0xF0 (retail +0xFC)
    unsigned long m_ArchCap;          // +0xF4 (retail +0x100)
    unsigned char m_ArchEmpty;       // +0xF8 (retail +0x104)
    // +0xFC the _Size of retail's map (retail +0xF8..+0x10B, the size at +0x108, read by
    // DestroyAllArchetypes 06ee485e); the port's array above keeps its own count in m_ArchCount
    // and does not use it.
    unsigned long m_ArchMapSize;
    AttachedNode* m_AttachedListAllocator; // +0x100 VC6 std::list allocator slot; retail passes
                                          // its +0x10C as the list (FUN_06ee7d80 node size 0xC)
    AttachedNode* m_AttachedSentinel;// +0x104 (retail +0x110)
    unsigned long m_AttachedCount;    // +0x108 (retail +0x114)
    SoundInstanceNode* m_InstanceListAllocator; // +0x10C (retail +0x118) likewise (FUN_06ee7d50 node size 0x60)
    SoundInstanceNode* m_InstanceSentinel; // +0x110 (retail +0x11C)
    unsigned long m_InstanceEmbeddedCount;  // +0x114 (retail +0x120) (play count is DAT_06eeaf08)
    unsigned long m_NextArchID;       // +0x118 (retail +0x124)
    IDirectSound3DListener* m_Listener; // +0x11C (retail +0x128)
    IDirectSound* m_DirectSound;      // +0x120 (retail +0x12C)
    IDirectSoundBuffer* m_Primary;    // +0x124 (retail +0x130)
    IProfileParser* m_Parser;         // +0x128 (retail +0x134)
    unsigned char m_CoInitialized;   // +0x12C (retail +0x138)
    IDAComponent* m_Controlling;      // +0x130 (retail +0x13C)
    CSoundInner m_Inner;              // +0x134 (retail +0x140)
};

static_assert(sizeof(CSoundArchetype) == 0x30, "archetype is 0x30");
static_assert(offsetof(CSoundArchetype, m_NChannels) == 0x04, "arch nChannels +4");
static_assert(offsetof(CSoundArchetype, m_Buffer) == 0x24, "arch Buffer +0x24");
static_assert(offsetof(CSoundArchetype, m_RefCount) == 0x2C, "arch ref +0x2C");
static_assert(sizeof(SoundInstanceNode) == 0x60, "instance node is 0x60");
static_assert(offsetof(SoundInstanceNode, distSq) == 0x2C, "DistSq +0x2C");
static_assert(offsetof(SoundInstanceNode, maxDistance) == 0x30, "MaxDistance +0x30");
static_assert(offsetof(SoundInstanceNode, minDistance) == 0x38, "MinDistance +0x38");
static_assert(offsetof(SoundInstanceNode, position) == 0x40, "Position +0x40");
static_assert(offsetof(SoundInstanceNode, direction) == 0x4C, "Direction +0x4C");
static_assert(sizeof(CSoundManagerFactory) == 0x0C, "factory is 0xC");
static_assert(offsetof(CSoundManager, m_ParserBound) == 0x0C, "bParserBound +0x0C");
static_assert(offsetof(CSoundManager, m_DeviceGUID) == 0x38, "DeviceGuid +0x38");
static_assert(offsetof(CSoundManager, m_MasterGain) == 0x48, "MasterGain +0x48");
static_assert(offsetof(CSoundManager, m_MaxChannels) == 0x54, "MaxChannels +0x54");
static_assert(offsetof(CSoundManager, m_Ds3DAlgGUID0) == 0x7C, "DS3DALG +0x7C");
static_assert(offsetof(CSoundManager, m_Flags) == 0x8C, "Flags +0x8C");
static_assert(offsetof(CSoundManager, m_SampleRate) == 0x98, "SampleRate +0x98");
static_assert(offsetof(CSoundManager, m_Front) == 0xA8, "Front +0xA8");
static_assert(offsetof(CSoundManager, m_Up) == 0xB4, "Up +0xB4");
static_assert(offsetof(CSoundManager, m_Position) == 0xC0, "Position +0xC0");
static_assert(offsetof(CSoundManager, m_Window) == 0xE8, "Window +0xE8");
static_assert(offsetof(CSoundManager, m_AttachedListAllocator) == 0x100, "attached list +0x100");
static_assert(offsetof(CSoundManager, m_InstanceListAllocator) == 0x10C, "instance list +0x10C");
static_assert(offsetof(CSoundManager, m_NextArchID) == 0x118, "NextArchId +0x118");
static_assert(offsetof(CSoundManager, m_DirectSound) == 0x120, "DirectSound +0x120");
static_assert(offsetof(CSoundManager, m_Parser) == 0x128, "Parser +0x128");
static_assert(offsetof(CSoundManager, m_CoInitialized) == 0x12C, "bCoInitialized +0x12C");
static_assert(offsetof(CSoundManager, m_Controlling) == 0x130, "Controlling +0x130");
static_assert(offsetof(CSoundManager, m_Inner) == 0x134, "Inner +0x134");
static_assert(sizeof(CSoundManager) == 0x140, "object is 0x140 (retail 0x14C)");
static_assert(sizeof(CSoundInner) == 0x0C, "inner is 0x0C");

// One-slot sink WavLib hands the decoded sound to (slot 0, thiscall, RET 0xC). The only
// implementation is FUN_06ee1240's stack object (vtable PTR_LAB_06ee9210, CArchetypeWavSink).
// It is consumed while the file mapping (PCM) or the ACM output buffer is still live.
class CWavSink
{
public:
    virtual unsigned char Consume(const unsigned short* fmt8, const void* samples,
                                  unsigned long byteCount) = 0;
};

struct IFileSystem;

// FUN_06ee8960 (WavLib.cpp): map the file through the file system, walk RIFF/WAVE and hand the
// decoded sound to the sink. Returns the sink's result, 0 on any failure.
unsigned char WavLibLoad(IFileSystem* fileSystem, CWavSink* sink);
