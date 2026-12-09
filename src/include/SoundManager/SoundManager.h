// The public ABI of soundmanager.dll: ISoundManager, ISoundSource, ISoundArchetype, the listener
// pose and the status interface, with their flags.
//
// The IIDs are DACOM strings, not COM GUIDs. DALib holds the live manager in DALib::g_Sound and
// freelancer drives it from ClientSoundArch.cpp. Everything private to the port (the DirectSound
// GUIDs, the instance and attached nodes, the factory) stays in
// src/Engine/SoundManager/SoundManagerInternal.h. See docs/re/audio.md.
//
// Retail: soundmanager.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "Math/Math3D.h"
#include "SDK/DSound8.h"

// The listener/source vectors this interface takes are plain 3-float Vector records.

// ISoundManager::StartupDevice option bits, kept in CSoundManager::m_Flags; the same bits in
// CSoundManager::m_CapsFlags are what the device granted. The [SoundManager] / [AudioProperties]
// ini keys use2DHW, use3DHW, useEAX, rightHandedCoordinates, createAll2DInSoftware,
// 3D_SW_Algorithm (USER / BASIC / LIGHT / FULL / NONE) and useNoHW set and clear them
// (StartupDevice; the "SoundMgr:... requested and ENABLED" notices of DumpDeviceNotices).
enum SoundManagerFlag
{
    SOUND_FLAG_HW2D = 0x1,
    SOUND_FLAG_HW3D = 0x2,
    SOUND_FLAG_EAX = 0x4,
    SOUND_FLAG_RIGHT_HANDED = 0x10,
    SOUND_FLAG_ALL2D_IN_SOFTWARE = 0x20,
    SOUND_FLAG_ALG_USER = 0x40,
    SOUND_FLAG_ALG_BASIC = 0x80,
    SOUND_FLAG_ALG_LIGHT = 0x100,
    SOUND_FLAG_ALG_FULL = 0x200,
    SOUND_FLAG_ALG_MASK = 0x3C0, // User | Basic | Light | Full
    SOUND_FLAG_ALG_NONE = 0x400,
    SOUND_FLAG_NO_HW = 0x800,
};

// ArchFlags of ISoundManager::CreateArchetype* (CSoundArchetype::FillFromPcm builds the
// DSBUFFERDESC from them).
enum SoundArchetypeFlag
{
    SOUND_ARCH_MUTE3D_AT_MAX_DISTANCE = 0x1, // 3D buffer: DSBCAPS_MUTE3DATMAXDISTANCE
    SOUND_ARCH_FREQUENCY = 0x2,           // pitch-bendable: DSBCAPS_CTRLFREQUENCY
    SOUND_ARCH3D = 0x8,                  // DSBCAPS_CTRL3D
    SOUND_ARCH_PAN = 0x10,                // 2D: DSBCAPS_CTRLPAN ("requested 3D and Pan controls, disabling pan")
    SOUND_ARCH_SOFTWARE = 0x20,           // DSBCAPS_LOCSOFTWARE
    SOUND_ARCH_LOOP_NOTIFY = 0x40,         // position notification at the loop end
};

struct ISoundManagerStatus : IDAComponent
{
    virtual Genresult DACOM_API GetInstanceStatus(int index, void* out) = 0;
};

struct ISoundArchetype : IDAComponent
{
    virtual Genresult DACOM_API GetFormat(void* out) = 0;
    virtual Genresult DACOM_API GetSamples(void* out) = 0;         // unsupported, FDUMP only
    virtual unsigned long DACOM_API GetNumFrames() = 0;
    virtual float DACOM_API GetGain() = 0;
    virtual unsigned long DACOM_API GetChannelCount() = 0;
    virtual unsigned long DACOM_API GetDurationMs() = 0;
    virtual Genresult DACOM_API SetSamples(void* a, void* b) = 0;  // unsupported, FDUMP only
    virtual Genresult DACOM_API SetGain(float gain) = 0;
    virtual unsigned long DACOM_API IsReady() = 0;                 // always 1
    virtual Genresult DACOM_API GetLoopRange(unsigned long* start,
                                             unsigned long* end) = 0;
};

// ISoundSource -- the "play key". The sound manager never creates one: freelancer.exe hands it
// in through AttachPlayKey and the mixer then calls back into it every tick to ask where the
// sound is, how loud, how far, whether it is still alive.
//
// THE CALLING CONVENTION IS MIXED, like IMaterial: MarkStarted through GetApplyMode are
// DACOM_API, the methods after them __thiscall. Only freelancer.exe calls the __thiscall
// methods; the sound manager uses only the first group.
//
// THE BASE CLASS DOES NOT IMPLEMENT THE 3D METHODS. In Sound::Source and Sound::StreamedSource
// GetPosition, GetConeAngles, GetConeOrientation, GetConeOutsideVolume and GetVelocity answer
// "unsupported" (0xFFFFFFF9); only Sound::Source3D has real bodies. The mixer guards every one
// of those calls with Is3d(), so this is not a behavioural difference, but the port mirrors it:
// CSoundSource answers "unsupported" and CSpatialSource overrides.
struct ISoundSource : IDAComponent
{
    // GetStartTick runs it first: when the sound has flag 0x4 without 0x10 it asks
    // DALib::g_Sound for the tick (GetTickCountSlot) and restamps the start tick. The mixer
    // never calls this one directly.
    virtual unsigned long DACOM_API MarkStarted() = 0;
    // Unless flag 0x10 is set, calls MarkStarted, then returns the tick the sound started on.
    virtual unsigned long DACOM_API GetStartTick() = 0;
    // True while the source's active field is non-zero.
    virtual unsigned char DACOM_API IsActive() = 0;
    // True only for the spatial (3D) source class; the original answers it by class, not by a
    // flag.
    virtual unsigned char DACOM_API Is3d() = 0;
    // Bit 0 of the source's flag byte.
    virtual unsigned char DACOM_API IsLooping() = 0;
    // Forwards to the archetype's first method; every caller passes nothing but the object.
    virtual int DACOM_API GetArchID() = 0;
    // The per-source attenuation in dB.
    virtual Genresult DACOM_API GetAttenuation(float* out) = 0;
    virtual Genresult DACOM_API GetPitch(float* out) = 0;
    // ftol of the stored pan into the out-param. The mixer clamps it to +/-10000 and hands it
    // to IDirectSoundBuffer::SetPan, so it is a pan.
    virtual Genresult DACOM_API GetPan(long* out) = 0;
    // World position, resolved through DALib::g_Engine when the source is attached (attach
    // handle != -1).
    virtual Genresult DACOM_API GetPosition(Vector* out) = 0;
    // The mixer defaults it to 10.0f before asking.
    virtual Genresult DACOM_API GetMinDistance(float* out) = 0;
    // Default 500.0f; squared into the mixer's range cull.
    virtual Genresult DACOM_API GetMaxDistance(float* out) = 0;
    // The two DS3D cone angles.
    virtual Genresult DACOM_API GetConeAngles(unsigned long* inside,
                                              unsigned long* outside) = 0;
    virtual Genresult DACOM_API GetConeOrientation(Vector* out) = 0;
    virtual Genresult DACOM_API GetConeOutsideVolume(float* out) = 0;
    virtual Genresult DACOM_API GetVelocity(Vector* out) = 0;
    // The mixer forwards the answer straight into EAX 2.0 listener property 1 via
    // IKsPropertySet, so it is an environment id.
    virtual Genresult DACOM_API GetEaxEnvironment(unsigned long* out) = 0;
    // 0 => DS3DMODE_NORMAL, 1 => DS3DMODE_HEADRELATIVE, anything else is a warning and NORMAL.
    virtual Genresult DACOM_API GetSoundMode(unsigned long* out) = 0;
    // The mixer (CSoundManager::MixerApplyInstance) maps 0 => dwApply 1 (DS3D_DEFERRED,
    // committed once per tick by CommitDeferredSettings) and 1 => dwApply 0 (DS3D_IMMEDIATE);
    // anything else is a warning and 1.
    virtual Genresult DACOM_API GetApplyMode(unsigned long* out) = 0;
    // In the original GetEaxEnvironment, GetSoundMode and GetApplyMode share one body that
    // answers "unsupported".

    // Start / alternate start / stop / offset.
    virtual unsigned char __thiscall Start(void* arch, int extra) = 0;
    // Always fails.
    virtual unsigned char __thiscall AltStart(void* arch) = 0;
    virtual void __thiscall Stop() = 0;
    // Stores offset, or clock - offset when flag 0x10 is set.
    virtual void __thiscall SetStartOffset(int offset) = 0;

    // Stores the pause tick, then stops the instance buffer.
    virtual void __thiscall Pause() = 0;
    // Adjusts a latched start tick, plays the buffer, then clears the pause tick.
    virtual void __thiscall Resume() = 0;
    // Pause timestamp != 0; pausing at clock zero still reports false.
    virtual unsigned long __thiscall IsPaused() = 0;
    // Returns false when the looping bit is set, which squares with the sound manager handing
    // looping buffers DSBPLAY_LOOPING. Update calls it.
    virtual unsigned char __thiscall IsFinished() = 0;
    virtual unsigned long __thiscall GetDurationMs() = 0;
    // Writes the mixer score, keeping x87 rounding and unordered comparisons.
    virtual void __thiscall ComputeMixerScore(const Vector* listener) = 0;
    // Clamps source attenuation to [-96, 0] dB, keeping NaN bits.
    virtual void __thiscall SetAttenuation(float attenuation) = 0;
    // Clamps pan to [-10000, 10000]; NaN is stored unchanged.
    virtual void __thiscall SetPan(float pan) = 0;
    // Replaces flag bit 0 with the argument's low bit.
    virtual void __thiscall SetLooping(unsigned char looping) = 0;
    // One argument. In the two non-3D source classes it does nothing.
    virtual unsigned long __thiscall SetPosition(void* arg) = 0;

    // Copies three floats into the source's velocity.
    virtual void __thiscall SetVelocity(const Vector* velocity) = 0;
    // Stores the attach handle, then the pose's translation as the position.
    virtual void __thiscall SetPose(int attachHandle, const Transform* pose) = 0;
    // Clamps the pitch into +/-100.0f.
    virtual void __thiscall SetPitch(float pitch) = 0;
    virtual int __thiscall GetAttachHandle() = 0;

    // Always false.
    virtual unsigned char __thiscall IsFadedOut() = 0;
    virtual ~ISoundSource() {}
    // Sound::Source3D integrates the velocity into the position by deltaSeconds, then calls
    // ComputeMixerScore with listener and returns the logical NOT of IsFinished. The base class
    // body is the same minus the integration.
    virtual unsigned char __thiscall Update(const Vector* listener, float deltaSeconds) = 0;
};

// ISoundListenerPose -- the camera pose ISoundManager::MixerTick takes.
// CSoundManager::ApplyListenerFromSource copies orientation, position, velocity and the three
// DirectSound scale factors out of it into the manager's own listener state. Every getter
// answers >= 0 when it has a value, and the mixer keeps its current setting otherwise.
//
// Freelancer.exe never supplies one: both of its MixerTick calls pass 0, and its sound loop
// moves the listener itself through SetOrientationFromMatrix / SetListenerPosition /
// SetListenerVelocity just before. No port class implements it.
struct ISoundListenerPose : IDAComponent
{
    virtual int DACOM_API GetOrientation(Vector* outFront, Vector* outUp) = 0;
    virtual int DACOM_API GetPosition(Vector* out) = 0;
    virtual int DACOM_API GetVelocity(Vector* out) = 0;
    virtual int DACOM_API GetDistanceFactor(float* out) = 0;
    virtual int DACOM_API GetDopplerFactor(float* out) = 0;
    virtual int DACOM_API GetRolloffFactor(float* out) = 0;
};

// DACOM_API methods unless noted.
struct ISoundManager : IDAComponent
{
    virtual Genresult DACOM_API SetPcmFormat(unsigned short* fmt) = 0;
    virtual Genresult DACOM_API GetPcmFormat(unsigned short* fmt) = 0;
    virtual Genresult DACOM_API SetMasterGain(float gain) = 0;
    virtual Genresult DACOM_API SetMaxChannels(unsigned long count) = 0;
    virtual Genresult DACOM_API SetSpeakerConfig(unsigned long index) = 0;
    virtual float DACOM_API GetMasterGain() = 0;
    virtual unsigned long DACOM_API GetMaxChannels() = 0;
    virtual unsigned long DACOM_API GetSpeakerConfig() = 0;
    virtual Genresult DACOM_API SetEaxPreview(int env, float vol, float decay,
                                              float damp) = 0;
    virtual Genresult DACOM_API GetEaxPreview(unsigned long* env, unsigned long* vol,
                                              unsigned long* decay,
                                              unsigned long* damp) = 0;
    virtual Genresult DACOM_API SetOrientation(Vector* front, Vector* up) = 0;
    // Front = column 2 (m[2], m[5], m[8]), Up = column 1 (m[1], m[4], m[7]).
    virtual Genresult DACOM_API SetOrientationFromMatrix(const Matrix* orient) = 0;
    virtual Genresult DACOM_API SetListenerPosition(Vector* pos) = 0;
    virtual Genresult DACOM_API SetListenerVelocity(Vector* vel) = 0;
    virtual Genresult DACOM_API SetDistanceFactor(float value) = 0;
    virtual Genresult DACOM_API SetDopplerFactor(float value) = 0;
    virtual Genresult DACOM_API SetRolloffFactor(float value) = 0;
    // The next four return no status but the (last) out pointer, as the original does.
    // GetOrientationSpace writes (front, up) as SetOrientation took them (the stored front
    // negated back); GetOrientationMatrix writes columns (right, up, front), the inverse of
    // SetOrientationFromMatrix.
    virtual Genresult DACOM_API GetOrientationSpace(Vector* pos, Vector* vel) = 0;
    virtual Genresult DACOM_API GetOrientationMatrix(Matrix* out9) = 0;
    virtual Genresult DACOM_API GetListenerPosition(Vector* out) = 0;
    virtual Genresult DACOM_API GetListenerVelocity(Vector* out) = 0;
    virtual float DACOM_API GetDistanceFactor() = 0;
    virtual float DACOM_API GetDopplerFactor() = 0;
    virtual float DACOM_API GetRolloffFactor() = 0;
    virtual Genresult DACOM_API EaxGetInstance(void* id, GUID* set, unsigned long prop,
                                               void* buf, unsigned long cb,
                                               unsigned long* pcb) = 0;
    virtual Genresult DACOM_API EaxSetInstance(void* id, GUID* set, unsigned long prop,
                                               void* data, unsigned long cb) = 0;
    virtual Genresult DACOM_API EaxGetPrimary(GUID* set, unsigned long prop, void* buf,
                                              unsigned long cb, unsigned long* pcb) = 0;
    virtual Genresult DACOM_API EaxSetPrimary(GUID* set, unsigned long prop, void* data,
                                              unsigned long cb) = 0;
    virtual int DACOM_API CreateArchetypePcm(void* fmt, unsigned long byteCount, unsigned long loopStart,
                                             unsigned long loopEnd, void* samples,
                                             unsigned long archFlags) = 0;
    // source is a plain PCM descriptor (SoundPcmSource), not a COM object, fed to the same
    // CSoundArchetype::FillFromPcm as CreateArchetypePcm.
    virtual int DACOM_API CreateArchetypeFromSource(void* source, unsigned long archFlags) = 0;
    // Freelancer passes the caller's IFileSystem, not a path.
    virtual int DACOM_API CreateArchetypeFromWav(IDAComponent* fileSystem,
                                                 unsigned long archFlags) = 0;
    virtual Genresult DACOM_API DestroyArchetype(int id) = 0;
    virtual Genresult DACOM_API QueryArchetype(int id, void** out) = 0;
    virtual Genresult DACOM_API AttachPlayKey(ISoundSource* playKey,
                                              unsigned long index) = 0;
    virtual Genresult DACOM_API DetachPlayKey(ISoundSource* playKey) = 0;
    virtual Genresult DACOM_API ReplaceAttachedList(void** keys, unsigned long count) = 0;
    virtual unsigned long DACOM_API GetAttachedCount() = 0;
    virtual unsigned long DACOM_API GetPlayingCount() = 0;
    virtual Genresult DACOM_API StartupDevice(HWND hwnd, unsigned long flags) = 0;
    virtual Genresult DACOM_API ShutdownDevice() = 0;
    virtual Genresult DACOM_API GetDirectSound(IDirectSound** out) = 0;
    virtual unsigned long DACOM_API GetTickCountSlot() = 0;
    virtual Genresult GetDeviceSnapshot(void* out) = 0;
    virtual Genresult DACOM_API MixerTick(ISoundListenerPose* listener) = 0;
    virtual Genresult DACOM_API StopInstanceBuffer(ISoundSource* playKey) = 0;
    virtual Genresult DACOM_API PlayInstanceBuffer(ISoundSource* playKey) = 0;
    virtual Genresult DACOM_API GetArchetypeFormat(void* id, void* out) = 0;
    virtual Genresult DACOM_API GetArchetypeSamples(void* id, void* out) = 0;
    virtual unsigned long DACOM_API GetArchetypeFrames(void* id) = 0;
    virtual float DACOM_API GetArchetypeGain(void* id) = 0;
    virtual unsigned long DACOM_API GetArchetypeChannels(void* id) = 0;
    virtual Genresult DACOM_API SetArchetypeSamples(void* a, void* b, void* c) = 0;
    virtual unsigned long DACOM_API GetArchetypeReady(void* id) = 0;
};
