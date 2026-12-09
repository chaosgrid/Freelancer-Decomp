// Client audio configuration: the audio\SoundCFG.ini [CFG] values (ducking, music fade, dialogue
// pan), the audio mode selector and the master audio fade.
//
// The ini is parsed at the tail of the client's freelancer.ini pass. The ducking triple is
// down_by / down_time / up_time for the RTC, spaceflight and comm cases. The master fade is a
// dB attenuation animated toward a target (-96 silent, 0 full) that the Gf script sounds follow.
//
// Retail: freelancer.exe, Client\cmn\Sound.cpp and the Gf script-sound helpers.

#pragma once

// Defaults stay in place for keys the file omits.
void LoadClientSoundCfgINI(char const* fullPath);

// The audio mode: the space frame sets its camera's GetSoundMode, every other client state
// CLIENT_AUDIO_MODE_RTC.
enum ClientAudioMode : int
{
    CLIENT_AUDIO_MODE_SPACE = 1, // CGameCamera::GetSoundMode
    CLIENT_AUDIO_MODE_HUD = 2,   // CHUDCamera::GetSoundMode
    CLIENT_AUDIO_MODE_RTC = 3,   // the RTC ducking pair (ducking_rtc_*)
};

// CLIENT_AUDIO_MODE_RTC selects the RTC ducking pair.
void SetClientAudioMode(int mode);
int GetClientAudioMode();

// Any out pointer may be null.
void GetClientDuckingConfig(float* outDownBy, float* outDownTime, float* outMusicFadeTime);

// `music_fade_time` / `cross_fade_silence`: the fade time SetClientBackgroundMusic /
// SetClientBackgroundAmbient use when the caller passes a negative fade, and the level the old
// source fades out to.
float GetClientMusicFadeTime();
float GetClientCrossFadeSilence();
// `COCKPIT_ATTENUATION`; read by the sound mixer's audio-mode term (SourceModeDB).
float GetClientCockpitAttenuation();
// `ducking_spaceflight_down_by` / `_down_time`, read directly (whatever the audio mode) by the
// first PushClientSoundDucking.
float GetClientSpaceflightDuckDownBy();
float GetClientSpaceflightDuckDownTime();
// `ducking_spaceflight_up_time`, used by PopClientSoundDucking on the last pop.
float GetClientSpaceflightDuckUpTime();
// `ducking_comm_down_by` / `_down_time` / `_up_time`. The comm HUD's ducking (HUDComm.cpp
// CommVoice::Play and every release path) reads them directly.
float GetClientCommDuckDownBy();
float GetClientCommDuckDownTime();
float GetClientCommDuckUpTime();
// `spaceflight_dialogue_pan_range` / `_pan_factor`, read by the comm pan (HUDComm.cpp
// CommVoice::Pan).
float GetClientDialoguePanRange();
float GetClientDialoguePanFactor();

// Gf audio fade. Value is in dB: -96 = silent, 0 = full.
// Snap current and target, clear the rate, raise the dirty flag.
void SnapClientAudioFade(float value);
// Target + seconds; negative seconds fall back to the ducking down_time, and a zero-length
// fade stores a rate of 1000000.0f.
void SetClientAudioFade(float target, float seconds);
// Advance by deltaSeconds; returns true when the value changed (the caller then re-applies
// the volume of every Gf script sound).
bool TickClientAudioFade(float deltaSeconds);
// The Gf script sequence's direct writes of target and rate: its setup and stop store a fixed
// rate instead of SetClientAudioFade's seconds.
void SetClientAudioFadeTargetRate(float target, float rate);
float GetClientAudioFade();
