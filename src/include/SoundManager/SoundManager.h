// The public ABI of soundmanager.dll: ISoundManager, ISoundSource, ISoundArchetype, the listener
// pose and the status interface, with their flags.
//
// Object size 0x14C; the IIDs are DACOM strings, not COM GUIDs. DALib holds the live manager in
// DALib::g_Sound and freelancer drives it from ClientSoundArch.cpp. What is private to the port
// stays in src/Engine/SoundManager/SoundManagerInternal.h. See docs/re/audio.md.
//
// Retail: soundmanager.dll.

#pragma once

#include "DACOM/DACOM.h"
#include "Math/Math3D.h"            // Vector
#include "SDK/DSound8.h"

// soundmanager.dll public ABI. Source: EXE/Disasm/soundmanager.dll, docs/re/audio.md.
// Object size 0x14C; IIDs are DACOM strings, not COM GUIDs. Everything private to the port
// (the DirectSound GUIDs, the instance/attached node layouts, the factory) stays in
// src/Engine/SoundManager/SoundManagerInternal.h.
//
// DALib holds the live manager in DALib::g_Sound and freelancer drives it from
// ClientSoundArch.cpp (docs/cross_dll_protocol.md).

// The listener/source vectors this interface takes are plain 3-float records (X86Math.h's
// Vector).

// ISoundManager::StartupDevice option bits, kept in FSoundManager::Flags; the same bits in
// FSoundManager::CapsFlags are what the device granted. The [g_SoundManager] / [AudioProperties]
// ini keys use2DHW, use3DHW, useEAX, rightHandedCoordinates, createAll2DInSoftware,
// 3D_SW_Algorithm (USER / BASIC / LIGHT / FULL / NONE) and useNoHW set and clear them
// (FUN_06ee3670; the "SoundMgr:... requested and ENABLED" notices of FUN_06ee5b20).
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

// ArchFlags of ISoundManager::CreateArchetype* (FUN_06ee1330 builds the DSBUFFERDESC from them).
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
    virtual Genresult DACOM_API GetInstanceStatus(int index, void* out) = 0; // +0x0C
};

struct ISoundArchetype : IDAComponent
{
    virtual Genresult DACOM_API GetFormat(void* out) = 0;          // +0x0C LAB_06ee1530
    virtual Genresult DACOM_API GetSamples(void* out) = 0;         // +0x10 stub FDUMP
    virtual unsigned long DACOM_API GetNumFrames() = 0;            // +0x14
    virtual float DACOM_API GetGain() = 0;                         // +0x18
    virtual unsigned long DACOM_API GetChannelCount() = 0;         // +0x1C
    virtual unsigned long DACOM_API GetDurationMs() = 0;           // +0x20
    virtual Genresult DACOM_API SetSamples(void* a, void* b) = 0;  // +0x24 stub FDUMP
    virtual Genresult DACOM_API SetGain(float gain) = 0;           // +0x28
    virtual unsigned long DACOM_API IsReady() = 0;                 // +0x2C AL=1
    virtual Genresult DACOM_API GetLoopRange(unsigned long* start,
                                             unsigned long* end) = 0; // +0x30
};

// ISoundSource -- the "play key". g_SoundManager never creates one: freelancer.exe hands it in
// through AttachPlayKey and the mixer then calls back into it every tick to ask where the
// sound is, how loud, how far, whether it is still alive.
//
// Slot widths below are read off retail's Source3D vtable, PTR_LAB_005c9efc in
// freelancer.exe. All three source vtables -- PTR_LAB_005c9fac (Sound::Source),
// PTR_LAB_005ca05c (Sound::StreamedSource) and PTR_LAB_005c9efc (Sound::Source3D) -- are
// 0xAC bytes, i.e. 43 entries.
//
// THE CALLING CONVENTION IS MIXED, like IMaterial: slots 3..21 read `this` off the stack
// (DACOM_API); slots 22..42 take it in ECX (__thiscall). Slots 22 and up are called only from
// inside freelancer.exe; g_SoundManager only touches 3..21.
//
// THE BASE CLASS DOES NOT IMPLEMENT THE 3D SLOTS. In Sound::Source and Sound::StreamedSource
// slots 12 and 15..18 (position, cone angles, cone orientation, cone outside volume,
// velocity) are the shared "unsupported" stubs -- LAB_0044fce0 (`MOV EAX,0xFFFFFFF9; RET 0xC`)
// for the three-dword slot 15, LAB_00454190 (`MOV EAX,0xFFFFFFF9; RET 0x8`) for the rest.
// Only Sound::Source3D has real bodies. The mixer guards every one of those calls with
// Is3d(), so this is not a behavioural difference, but the port mirrors it: FSoundSource
// answers "unsupported" and FSpatialSource overrides.
struct ISoundSource : IDAComponent
{
    // 3 +0x0C RET 0x4 -- FUN_004298b0. Refresh pass slot 4 runs first: on flag 0x4 without
    // 0x10 it asks DALib::g_Sound for the tick (slot 44) and restamps this+0x14. The mixer
    // never calls this one directly; it is slot 4's own first instruction.
    virtual unsigned long DACOM_API MarkStarted() = 0;
    // 4 +0x10 RET 0x4 -- FUN_004298f0: unless flag 0x10 is set, call slot 3, then return
    // this+0x14. That field is the tick the sound started on.
    virtual unsigned long DACOM_API GetStartTick() = 0;
    // 5 +0x14 RET 0x4 -- FUN_00429910: `this+0x2C != 0`.
    virtual unsigned char DACOM_API IsActive() = 0;
    // 6 +0x18 RET 0x4 -- LAB_0043d8e0. True only for the spatial (3D) source class; retail
    // answers it by which vtable the object carries, not by a flag.
    virtual unsigned char DACOM_API Is3d() = 0;
    // 7 +0x1C RET 0x4 -- LAB_00429930: bit 0 of the flag byte at this+0x0C.
    virtual unsigned char DACOM_API IsLooping() = 0;
    // 8 +0x20 -- LAB_00429940 is a three-instruction thunk with no RET of its own:
    // `MOV ECX,[ECX+0x18]; MOV EAX,[ECX]; JMP [EAX]` -- forward to the archetype at +0x18,
    // slot 0. Arity is therefore whatever the caller pushes, and every caller pushes nothing
    // but the object.
    virtual int DACOM_API GetArchID() = 0;
    // 9 +0x24 RET 0x8 -- FUN_004299e0, the per-source attenuation in dB.
    virtual Genresult DACOM_API GetAttenuation(float* out) = 0;
    // 10 +0x28 RET 0x8 -- FUN_00429b80.
    virtual Genresult DACOM_API GetPitch(float* out) = 0;
    // 11 +0x2C RET 0x8 -- LAB_00429bd0: `ftol(this+0x20)` into the out-param. The mixer
    // clamps it to +/-10000 and hands it to IDirectSoundBuffer::SetPan, so it is a pan.
    virtual Genresult DACOM_API GetPan(long* out) = 0;
    // 12 +0x30 RET 0x8 -- LAB_00429d30: world position, resolved through DALib::g_Engine when
    // the source is attached (this+0x60 != -1).
    virtual Genresult DACOM_API GetPosition(Vector* out) = 0;
    // 13 +0x34 RET 0x8 -- LAB_00429bf0. The mixer defaults it to 10.0f before asking.
    virtual Genresult DACOM_API GetMinDistance(float* out) = 0;
    // 14 +0x38 RET 0x8 -- FUN_00429c20. Default 500.0f; squared into the mixer's range cull.
    virtual Genresult DACOM_API GetMaxDistance(float* out) = 0;
    // 15 +0x3C RET 0xC -- FUN_00429ec0, the two DS3D cone angles.
    virtual Genresult DACOM_API GetConeAngles(unsigned long* inside,
                                              unsigned long* outside) = 0;
    // 16 +0x40 RET 0x8 -- LAB_00429f60.
    virtual Genresult DACOM_API GetConeOrientation(Vector* out) = 0;
    // 17 +0x44 RET 0x8 -- LAB_00429f20.
    virtual Genresult DACOM_API GetConeOutsideVolume(float* out) = 0;
    // 18 +0x48 RET 0x8 -- LAB_00429de0.
    virtual Genresult DACOM_API GetVelocity(Vector* out) = 0;
    // 19 +0x4C RET 0x8 -- the mixer forwards the answer straight into EAX 2.0 listener
    // property 1 via IKsPropertySet, so it is an environment id.
    virtual Genresult DACOM_API GetEaxEnvironment(unsigned long* out) = 0;
    // 20 +0x50 RET 0x8 -- 0 => DS3DMODE_NORMAL, 1 => DS3DMODE_HEADRELATIVE, anything else is
    // a warning and NORMAL.
    virtual Genresult DACOM_API GetSoundMode(unsigned long* out) = 0;
    // 21 +0x54 RET 0x8 -- the g_SoundManager mixer (FUN_06ee64c0) maps 0 => dwApply 1
    // (DS3D_DEFERRED, committed once per tick by CommitDeferredSettings at 06ee524e) and
    // 1 => dwApply 0 (DS3D_IMMEDIATE); anything else is a warning and 1.
    virtual Genresult DACOM_API GetApplyMode(unsigned long* out) = 0;
    // Slots 19/20/21 all share one retail implementation, LAB_00454190:
    // `MOV EAX,0xFFFFFFF9; RET 0x8` -- "unsupported", one argument.

    // 22..25 +0x58..+0x64: start / alternate start / stop / offset. All __thiscall.
    // 22 FUN_004291c0 RET 0x8 -- `PUSH ESI; MOV ESI,ECX`, two stack arguments.
    virtual unsigned char __thiscall Start(void* arch, int extra) = 0;
    // 23 FUN_0053f330 RET 0x4 -- `XOR AL,AL; RET 0x4`: one argument, always fails.
    virtual unsigned char __thiscall AltStart(void* arch) = 0;
    // 24 FUN_004293e0 bare RET -- no arguments.
    virtual void __thiscall Stop() = 0;
    // 25 FUN_004293b0 RET 0x4 -- stores Offset, or clock - Offset when flag 0x10 is set.
    virtual void __thiscall SetStartOffset(int offset) = 0;

    // 26..35 +0x68..+0x8C: all __thiscall; unnamed entries retain listing-derived shapes.
    // 26 LAB_004296b0: stores the pause tick, then stops the instance buffer.
    virtual void __thiscall Pause() = 0;
    // 27 LAB_004296e0: adjusts a latched start tick, plays the buffer, then clears the pause tick.
    virtual void __thiscall Resume() = 0;
    // 28 LAB_004287e0: pause timestamp != 0; pausing at clock zero still reports false.
    virtual unsigned long __thiscall IsPaused() = 0;
    // 29 FUN_00429840 bare RET, 0 args. It returns false when the looping bit at +0x0C is set, which squares with
    // g_SoundManager handing looping buffers DSBPLAY_LOOPING. Slot 42 calls it.
    virtual unsigned char __thiscall IsFinished() = 0;
    // 30 LAB_00429730 bare RET, 0 args -- sets up an SEH frame, so it owns a C++ object.
    virtual unsigned long __thiscall GetDurationMs() = 0;
    // 31 LAB_00429450 RET 0x4: write mixer score, preserving x87 rounding and unordered branches.
    virtual void __thiscall ComputeMixerScore(const Vector* listener) = 0;
    // 32 LAB_00429330: clamps source attenuation to [-96, 0] dB, preserving NaN bits.
    virtual void __thiscall SetAttenuation(float attenuation) = 0;
    // 33 LAB_00429370 RET 0x4 -- clamps pan to [-10000, 10000]; NaN is stored unchanged.
    virtual void __thiscall SetPan(float pan) = 0;
    // 34 FUN_004287f0: replaces flag bit 0 with the argument's low bit.
    virtual void __thiscall SetLooping(unsigned char looping) = 0;
    // 35 LAB_00429ca0 RET 0x4, one argument. In the two non-3D vtables this slot is folded
    // onto IDPMsgHandler::OnAddHost (`RET 0x4`), an unrelated do-nothing of the same shape.
    virtual unsigned long __thiscall SetPosition(void* arg) = 0;

    // 36..39: __thiscall, object in ECX -- see the header note above.
    // 36 +0x90 RET 0x4 -- LAB_00429dc0 copies three floats into this+0x48.
    virtual void __thiscall SetVelocity(const Vector* velocity) = 0;
    // 37 +0x94 RET 0x8 -- FUN_00429e70: this+0x60 = handle, then three floats from Pose+0x24
    // into this+0x30.
    virtual void __thiscall SetPose(int attachHandle, const Transform* pose) = 0;
    // 38 +0x98 RET 0x4 -- LAB_004299a0 clamps the pitch into +/-100.0f at this+0x10.
    virtual void __thiscall SetPitch(float pitch) = 0;
    // 39 +0x9C bare RET -- LAB_00428810 is `MOV EAX,[ECX+0x60]; RET`. Zero arguments, and the
    // bare RET is the proof: an explicit this would have to pop 4.
    virtual int __thiscall GetAttachHandle() = 0;

    // 40 +0xA0 FUN_0044fd00 -- `XOR AL,AL; RET`. Bare RET, no arguments, always false; the
    // same folded stub sits in 20 other vtables.
    virtual unsigned char __thiscall IsFadedOut() = 0;
    // 41 +0xA4 FUN_00428820 RET 0x4 -- MSVC's scalar deleting destructor (the base class uses
    // its own, FUN_004290a0, which reinstalls PTR_LAB_005c9fac first).
    virtual void* __thiscall ScalarDeletingDestructor(unsigned char deleteFlag) = 0;
    // 42 +0xA8 RET 0x8 -- two arguments, and the second is a float. Source3D's LAB_0042a020
    // integrates the velocity triple at +0x48 into the position at +0x30 by that delta, then
    // calls its own slot 31 with the first argument and slot 29 (IsFinished), returning the
    // logical NOT of that. The base class body FUN_00429690 is the same minus the integration.
    virtual unsigned char __thiscall Update(const Vector* listener, float deltaSeconds) = 0;
};

// ISoundListenerPose -- the camera pose ISoundManager::MixerTick takes. FUN_06ee6e20 copies
// orientation, position, velocity and the three DirectSound scale factors out of it into the
// manager's own listener state. Every getter answers >= 0 when it has a value, and the mixer
// keeps its current setting otherwise.
//
// Retail Freelancer.exe never supplies one: both of its MixerTick calls push 0 (004283ce in the
// mixer FUN_00428040, 004284b7 in FUN_00428430), and the mixer moves the listener itself through
// slots 14 / 15 / 16 just before. No port class implements it.
struct ISoundListenerPose : IDAComponent
{
    virtual int DACOM_API GetOrientation(Vector* outFront, Vector* outUp) = 0; // +0x0C
    virtual int DACOM_API GetPosition(Vector* out) = 0;                       // +0x10
    virtual int DACOM_API GetVelocity(Vector* out) = 0;                       // +0x14
    virtual int DACOM_API GetDistanceFactor(float* out) = 0;                 // +0x18
    virtual int DACOM_API GetDopplerFactor(float* out) = 0;                  // +0x1C
    virtual int DACOM_API GetRolloffFactor(float* out) = 0;                  // +0x20
};

// 56 stdcall slots unless noted. Unnamed slots keep documented RET sizes; do not invent names.
struct ISoundManager : IDAComponent
{
    virtual Genresult DACOM_API SetPcmFormat(unsigned short* fmt) = 0;                 // 3  +0x0C
    virtual Genresult DACOM_API GetPcmFormat(unsigned short* fmt) = 0;                 // 4
    virtual Genresult DACOM_API SetMasterGain(float gain) = 0;                         // 5
    virtual Genresult DACOM_API SetMaxChannels(unsigned long count) = 0;               // 6
    virtual Genresult DACOM_API SetSpeakerConfig(unsigned long index) = 0;             // 7
    virtual float DACOM_API GetMasterGain() = 0;                                       // 8
    virtual unsigned long DACOM_API GetMaxChannels() = 0;                              // 9
    virtual unsigned long DACOM_API GetSpeakerConfig() = 0;                            // 10
    virtual Genresult DACOM_API SetEaxPreview(int env, float vol, float decay,
                                              float damp) = 0;                         // 11
    virtual Genresult DACOM_API GetEaxPreview(unsigned long* env, unsigned long* vol,
                                              unsigned long* decay,
                                              unsigned long* damp) = 0;                // 12
    virtual Genresult DACOM_API SetOrientation(Vector* front, Vector* up) = 0;           // 13
    // 14: Front = column 2 (m[2], m[5], m[8]), Up = column 1 (m[1], m[4], m[7]) - 06ee2380.
    virtual Genresult DACOM_API SetOrientationFromMatrix(const Matrix* orient) = 0;           // 14
    virtual Genresult DACOM_API SetListenerPosition(Vector* pos) = 0;                   // 15
    virtual Genresult DACOM_API SetListenerVelocity(Vector* vel) = 0;                   // 16
    virtual Genresult DACOM_API SetDistanceFactor(float value) = 0;                    // 17
    virtual Genresult DACOM_API SetDopplerFactor(float value) = 0;                     // 18
    virtual Genresult DACOM_API SetRolloffFactor(float value) = 0;                     // 19
    // 20..23 return no status: retail leaves the (last) out pointer in EAX (06ee2730, 25f0, 27c0,
    // 2810). Slot 20 writes (front, up) as slot 13 took them (stored +0xA8 negated back); slot 21
    // writes columns (right, up, front), the inverse of slot 14.
    virtual Genresult DACOM_API GetOrientationSpace(Vector* pos, Vector* vel) = 0;       // 20
    virtual Genresult DACOM_API GetOrientationMatrix(Matrix* out9) = 0;                 // 21
    virtual Genresult DACOM_API GetListenerPosition(Vector* out) = 0;                   // 22
    virtual Genresult DACOM_API GetListenerVelocity(Vector* out) = 0;                   // 23
    virtual float DACOM_API GetDistanceFactor() = 0;                                   // 24
    virtual float DACOM_API GetDopplerFactor() = 0;                                    // 25
    virtual float DACOM_API GetRolloffFactor() = 0;                                    // 26
    virtual Genresult DACOM_API EaxGetInstance(void* id, GUID* set, unsigned long prop,
                                               void* buf, unsigned long cb,
                                               unsigned long* pcb) = 0;                // 27 RET 0x1C
    virtual Genresult DACOM_API EaxSetInstance(void* id, GUID* set, unsigned long prop,
                                               void* data, unsigned long cb) = 0;      // 28 RET 0x18
    virtual Genresult DACOM_API EaxGetPrimary(GUID* set, unsigned long prop, void* buf,
                                              unsigned long cb, unsigned long* pcb) = 0; // 29
    virtual Genresult DACOM_API EaxSetPrimary(GUID* set, unsigned long prop, void* data,
                                              unsigned long cb) = 0;                   // 30
    virtual int DACOM_API CreateArchetypePcm(void* fmt, unsigned long byteCount, unsigned long loopStart,
                                             unsigned long loopEnd, void* samples,
                                             unsigned long archFlags) = 0;             // 31 +0x7C RET 0x1C
    // 32 +0x80 RET 0xC. LAB_06ee2dc0: Source is a plain PCM descriptor, not a COM object --
    // format 8 bytes at +0, loop start +0x8, loop end +0xC, byte count +0x14, samples +0x18,
    // fed to the same FUN_06ee1330 fill as slot 31.
    virtual int DACOM_API CreateArchetypeFromSource(void* source, unsigned long archFlags) = 0;
    // 33 +0x84 RET 0xC. Retail 0042b72f pushes the caller's IFileSystem, not a path.
    virtual int DACOM_API CreateArchetypeFromWav(IDAComponent* fileSystem,
                                                 unsigned long archFlags) = 0;
    virtual Genresult DACOM_API DestroyArchetype(int id) = 0;                          // 34 +0x88 RET 0x8
    virtual Genresult DACOM_API QueryArchetype(int id, void** out) = 0;                // 35 +0x8C RET 0xC
    virtual Genresult DACOM_API AttachPlayKey(ISoundSource* playKey,
                                              unsigned long index) = 0;                // 36 +0x90 RET 0xC
    virtual Genresult DACOM_API DetachPlayKey(ISoundSource* playKey) = 0;              // 37 +0x94 RET 0x8
    virtual Genresult DACOM_API ReplaceAttachedList(void** keys, unsigned long count) = 0; // 38 +0x98 RET 0xC
    virtual unsigned long DACOM_API GetAttachedCount() = 0;                            // 39 RET 0x4
    virtual unsigned long DACOM_API GetPlayingCount() = 0;                             // 40 RET 0x4
    virtual Genresult DACOM_API StartupDevice(HWND hwnd, unsigned long flags) = 0;     // 41 +0xA4
    virtual Genresult DACOM_API ShutdownDevice() = 0;                                  // 42 +0xA8
    virtual Genresult DACOM_API GetDirectSound(IDirectSound** out) = 0;                // 43 +0xAC
    virtual unsigned long DACOM_API GetTickCountSlot() = 0;                            // 44 +0xB0
    virtual Genresult GetDeviceSnapshot(void* out) = 0;                                // 45 +0xB4 thiscall
    virtual Genresult DACOM_API MixerTick(ISoundListenerPose* listener) = 0;           // 46
    virtual Genresult DACOM_API StopInstanceBuffer(ISoundSource* playKey) = 0;       // 47
    virtual Genresult DACOM_API PlayInstanceBuffer(ISoundSource* playKey) = 0;         // 48
    virtual Genresult DACOM_API GetArchetypeFormat(void* id, void* out) = 0;           // 49
    virtual Genresult DACOM_API GetArchetypeSamples(void* id, void* out) = 0;          // 50
    virtual unsigned long DACOM_API GetArchetypeFrames(void* id) = 0;                  // 51
    virtual float DACOM_API GetArchetypeGain(void* id) = 0;                            // 52
    virtual unsigned long DACOM_API GetArchetypeChannels(void* id) = 0;                // 53
    virtual Genresult DACOM_API SetArchetypeSamples(void* a, void* b, void* c) = 0;    // 54
    virtual unsigned long DACOM_API GetArchetypeReady(void* id) = 0;                   // 55
};
