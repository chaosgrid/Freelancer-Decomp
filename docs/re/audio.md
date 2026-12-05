# Audio: SoundManager and SoundStreamer

Sound in Freelancer is two DACOM plugins on top of DirectSound and MSACM32. `SoundManager.dll` plays short sounds (effects, spatial sources, EAX). `SoundStreamer.dll` streams music and voice-over (WAV and MP3 through ACM).

This page is meant for anyone who changes the audio code or connects the sound subsystems of the client. The sources are in `src/Engine/SoundManager/` and `src/Engine/SoundStreamer/`. The public interfaces are `src/include/SoundManager/SoundManager.h` and `src/include/SoundStreamer/SoundStreamer.h`. Slots and addresses are in the comments of those headers and of the `.cpp` files (`SoundManager.cpp`, `WavLib.cpp`, `SoundStreamer.cpp`). The differences from the original are in [deviations.md](../deviations.md).

The original uses neither Miles nor `mss32`, and it has no separate wrapper over `dsound.dll`. Both DLLs create `CLSID_DirectSound` through `CoCreateInstance`. The video intro (`movie.dll`, DirectShow) is not part of this stack.

## Loading and registration

`[Libraries]` loads `SoundStreamer.dll`, then `SoundManager.dll`. In `[System]` they are listed as `SoundManager` and `SoundStreamer`. Each `DllMain` registers a factory (`RegisterComponent`, names `"SoundManager"` and `"SoundStreamer"`). `CreateInstance` requires an `AGGDESC` of size `0x14`. `SystemContainer` creates the objects. `DALib::Startup` takes their interfaces into `DALib::g_Sound` (`ISoundManager`) and `DALib::g_Streamer` (`IStreamer2`).

The device is initialised in `DALib::Startup`, not in `IAggregateComponent::Initialize` (the Initialize of SoundManager returns 0 immediately). The steps are:

1. `ISoundManager::StartupDevice(hwnd, 0x113)` reads the INI, creates DirectSound, the primary buffer and the mixer thread, and enables EAX if needed. On failure it calls `ShutdownDevice` and `Release`, and sets `Sound = nullptr`.
2. `ISoundManager::GetDirectSound(&ds)` returns the same `IDirectSound*` with `AddRef`.
3. `IStreamer2::InitializeDevice({size = 0x18, ds, hwnd, 0, 0, gain})` returns BOOL (1 or 0). If `ds` is empty, the Streamer calls `CoInitialize` and `CoCreateInstance` itself. On failure it calls `Release` and sets `Streamer = nullptr`.
4. A failure in step 1 or 3 calls `CriticalWarning(0xD3)`. The answer of the host becomes the result of `DALib::Startup`.

`Shutdown` first releases the Streamer, then calls `ShutdownDevice` of the manager. The Streamer must return the `AddRef` that it took from the manager.

## SoundManager

The object (`0x14C` bytes) provides these interfaces:

- `ISoundManager` (56 slots).
- `ISoundManagerStatus` (4 slots; the client does not use it).
- A nested sub-object at `+0x08` that queries `IProfileParser` when first used and caches it.

Sound archetypes are separate `ISoundArchetype` objects (`0x30` bytes). The manager creates them from WAV (uncompressed PCM, or ACM through WavLib, `src/Engine/SoundManager/WavLib.cpp`). The DACOM factory does not create them.

The built-in parser of DACOM reads these INI sections. If the INI is missing, `StartupDevice` does not stop. The keys are skipped.

- `[SoundManager]`: `deviceID`, `3D_SW_Algorithm` (`BASIC`/`LIGHT`/`FULL`), `useNoHW`, `use2DHW`/`use3DHW`, `createAll2DInSoftware`, `rightHandedCoordinates`, `speakerConfiguration`, `maxSoundChannels`, `max3DPan`, `ALLOW_HW_TO_SW`, `ALLOW_SW_TO_HW`, `FORCE_FREQ_CONTROL_TO_SW`, `NEVER_SET_START_POS`, `DISPLAY_EXTRA_DEBUG_INFO`, `useEAX`.
- `[AudioProperties]`: `useEAX`, `reverbBaseEnvironment`, `reverbMasterVolume`, `reverbDecayTime`, `reverbDamping`, `reverbMix`.

Boolean values accept `true`, `yes`, `false` and `no`. Numbers are decimal or `0x` hexadecimal. `speakerConfiguration` takes a number only. The comment in the INI of the original gives HEADPHONES 1, STEREO 2, QUAD 7, SURROUND 8. The code does not parse text values.

`StartupDevice` runs these steps: `CoInitialize`, `CoCreateInstance(IDirectSound)`, `Initialize` (first the device from `deviceID`, then the default one), `SetCooperativeLevel(DSSCL_PRIORITY)`, `GetCaps` (the channel maximum is chosen from the number of free HW buffers), the primary buffer, a check of the HW capability with a trial buffer of 22050 Hz, 16 bit, stereo, then the 3D listener, the format of the primary buffer and EAX.

The mixer is `MixerTick` (slot 46, `+0xB8`). The client calls it every frame. It does the following:

- Removes instances whose play key is gone.
- Creates buffers for new instances.
- Drops instances that are too far away.
- Computes the distance attenuation (inverse square root and `10*log10` if the buffer has no DS3D).
- Adds the archetype gain, the master gain and the client volume.
- Applies the software pan (`CTRLPAN`) instead of 3D, the frequency, and the EAX tick of the listener.

Lost buffers (`DSERR_BUFFERLOST`) are logged as an error and not restored. Instance Play and Stop are slots 47 and 48. Looping comes from the source object of the client.

**Play key.** The manager does not create sources itself. The client (`src/Freelancer/Client/Common/Audio/ClientSoundArch.cpp`) passes its own `ISoundSource` object (`AttachPlayKey`). The mixer polls it every tick for position, volume, range and whether it is alive. Slot 33 (WAV) takes an `IFileSystem*` and not a path.

**EAX.** EAX is set through `IKsPropertySet`. The four `reverb*` keys go out in a single `Set` (`DSPROPSETID_EAX20_BufferProperties`, `ulId = 0`, 16 bytes). `reverbMix` is read and not used anywhere. Listener parameters are written to `DSPROPSETID_EAX20_ListenerProperties`.

**GUIDs that differ from the SDK.** The last bytes of the IIDs `IDirectSound`, `IDirectSound3DListener` and `IDirectSound3DBuffer` in the original are `E5 60`. The SDK header `dsound.h` has `A7 70`. The CLSID matches the SDK. The port copies the 16 bytes of the original (`SoundManagerInternal.h`, `SDK/DSound8.h`) and does not use the SDK macros. `IKsPropertySet` has the same difference.

## SoundStreamer

The object (`0x7C` bytes) provides `IStreamer2` (15 slots; `IStreamer` is the same vtable) and `IAggregateComponent`. It is a singleton: a second instance is not created. The stream handle is an opaque `StreamingSound*` (`0x110` bytes), not a DACOM interface.

- **Slots.** Device initialisation is slot 3 and `CreateStream(path, IFileSystem*, flags)` is slot 4. Destroy, stop and start are slots 5, 6 and 7. Volume is 8 and 9, status is 10, pan is 13 and 14. Slots 11 and 12 always return 0. In `flags`, only bit 0 (autostart) and bit 1 (loop) have a meaning.
- **CreateStream.** Without an `IFileSystem`, it creates the file system itself (`AGGDESC 0x34`, `"FileSystem"`). With a given one, it checks the file through slot `+0x70` (file attributes: `-1` or a directory is rejected). The file is mapped (`+0x7C`, `+0x3C`, `+0x40`) and parsed as RIFF/WAVE. The chunks `fmt ` and `data` are required. `fact` and `trim` are optional. `trim` is a real MP3 "encoder delay" chunk: on the first decode block, `trim * bytes/sample` of the decoded PCM is discarded. PCM goes into the DirectSound buffer immediately. Other formats go through ACM (`acmFormatSuggest`, `acmStreamOpen`, `Convert`).
- **MP3 codec.** The streamer searches for an ACM driver named `Fraunhofer IIS MPEG Layer-3 Codec (advanced)`. Modern Windows often reports `... (decode only)`, and the port accepts this name as well (in SoundStreamer and in SoundManager). Without a codec, `FDUMP` reports "missing MP3 codec?".
- **Worker thread.** `CreateThread` starts it (4 KB stack, highest priority; `CoInitialize(NULL)`, so it is an STA). Its loop pauses 40 ms per pass. Under a critical section it fills the active streams (state 2 or 3), picking the emptiest, while the buffer holds less than about 0.12 s. Then it moves finished streams to the waiting list. The thread confirms its startup with a bit in the state word (wait of up to 5 s). `Shutdown` sets a stop bit and waits up to 2 s.
- **Handle states** (word `+0x80`):
  - 0: dead or error.
  - 1: ready.
  - 2: start requested.
  - 3: playing.
  - 6: "drain" of a one-shot stream up to the end markers.
  - 8: ended by itself.
  - 9: stopped by the client.
  - 4, 5 and 7 are never assigned in the DLL.
  - A stopped stream (8 or 9) can be started again.
- **`InitializeDevice` descriptor** (`0x18` bytes): `+0` size, `+4` `IDirectSound*`, `+8` `HWND`, `+0x0C` and `+0x10` are not read, `+0x14` gain (0 means 1.0). With another size or `NULL`, `FDUMP` reports "Invalid parameters" and the result is 0.

## Client layer and data

In the original, the client part is `Client/cmn/Sound.cpp`, `Gf/ScriptSound.cpp` and `Voice.cpp`. In the port it is in `src/Freelancer/Client/` (`Common/Audio/ClientSoundArch.cpp`, `Common/Audio/SoundConfig.cpp`, `Common/Audio/Voice.cpp`, `GameFlow/Thorn/ScriptSound.cpp`). It calls interface methods, not slot numbers.

Thorn asks scene objects for `ISoundControl`. The client implements it, not these DLLs.

The catalogs of sounds and voice-over are listed in `freelancer.ini` (`[Startup] sounds = audio\*.ini`, `voices = audio\voices_*.ini`) and are in `DATA\AUDIO\`.

## Known limits

- The archetype storage in SoundManager is a linear array. The original uses a `std::map`. The difference is not visible through the interface.
- The client moves the listener through `SetOrientationFromMatrix`, `SetListenerPosition` and `SetListenerVelocity`, then calls `MixerTick(nullptr)`, as the original does. `ISoundListenerPose` (camera pose, velocity, coefficients) has no implementation in the port or in the original (`ClientSoundArch.cpp`, `SoundManager.h`).
- If the manager did not start, the Streamer creates its own DirectSound, as in the original. Two DirectSound objects then exist on one window.
- The remaining per-function facts are in the comments in `src/Engine/SoundManager/SoundManager.cpp`, `src/Engine/SoundManager/WavLib.cpp`, `src/Engine/SoundStreamer/SoundStreamer.cpp` and `src/Engine/SoundStreamer/StreamingSound.cpp`, and in the SoundManager and SoundStreamer entries of [deviations.md](../deviations.md).
