// Loader for audio\SoundCFG.ini and the state it sets: music fade time, the ducking values and
// the dialogue pan range, plus the audio mode and the master audio fade.
//
// The defaults are retail's initialised .data values (docs/re/audio.md); keys the ini omits
// keep them. The declarations are in SoundConfig.h.
//
// Retail: freelancer.exe, Client\cmn\Sound.cpp.

#include "SoundConfig.h"

#include "Common/INIReader.h"
#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "SoundManager/SoundManager.h"

#include <math.h>
#include <string.h>
#include <windows.h>

// Types and helpers local to this file.
namespace
{
    // Defaults are the initialized .data values in retail (see docs/re/audio.md);
    // keys missing from audio\SoundCFG.ini keep them.
    float g_MusicFadeTime = 3.f;             // DAT_006108d0
    float g_CrossFadeSilence = -96.f;        // DAT_006108d4
    float g_DuckingRTCDownBy = -10.f;        // DAT_006108d8
    float g_DuckingRTCDownTime = 0.25f;      // DAT_006108dc
    float g_DuckingRTCUpTime = 1.f;          // DAT_006108e0
    float g_DuckingSpaceDownBy = -6.f;       // DAT_006108e4
    float g_DuckingSpaceDownTime = 0.2f;     // DAT_006108e8
    float g_DuckingSpaceUpTime = 0.75f;      // DAT_006108ec
    float g_DuckingCommDownBy = -6.f;        // DAT_006108f0
    float g_DuckingCommDownTime = 0.25f;     // DAT_006108f4
    float g_DuckingCommUpTime = 0.25f;       // DAT_006108f8
    float g_DialoguePanRange = 90.f;         // DAT_006108fc
    float g_DialoguePanFactor = 20.f;        // DAT_00610900
    float g_CockpitAttenuation = 0.f;        // DAT_00667c9c
    int g_AudioMode = 0;                     // DAT_00667cac

    // DAT_0066d2d0 — retail object fields +0x10 (current), +0x14 (last reported),
    // +0x18 (target), +0x1c (rate per second), +0x20 (dirty).
    struct AudioFade
    {
        float current;
        float last;
        float target;
        float rate;
        unsigned char dirty;
    };

    AudioFade g_AudioFade = {0.f, 0.f, 0.f, 0.f, 0};

} // namespace

void LoadClientSoundCfgINI(char const* fullPath)
{
    // FUN_00427a70 (cdecl path). The path itself is not tested. Only the "CFG" header is read;
    // `[reverb]` blocks in the same file are not.
    INIReader reader;
    if (!reader.Open(fullPath, false) || !reader.ReadHeader())
    {
        return;
    }

    do
    {
        if (!reader.IsHeader("CFG"))
            continue;
        if (!reader.ReadValue())
            continue;
        do
        {
            if (reader.IsValue("COCKPIT_ATTENUATION"))
                g_CockpitAttenuation = reader.GetValueFloat(0);
            else if (reader.IsValue("ducking_rtc_down_by"))
                g_DuckingRTCDownBy = reader.GetValueFloat(0);
            else if (reader.IsValue("ducking_rtc_down_time"))
                g_DuckingRTCDownTime = reader.GetValueFloat(0);
            else if (reader.IsValue("ducking_rtc_up_time"))
                g_DuckingRTCUpTime = reader.GetValueFloat(0);
            else if (reader.IsValue("ducking_spaceflight_down_by"))
                g_DuckingSpaceDownBy = reader.GetValueFloat(0);
            else if (reader.IsValue("ducking_spaceflight_down_time"))
                g_DuckingSpaceDownTime = reader.GetValueFloat(0);
            else if (reader.IsValue("ducking_spaceflight_up_time"))
                g_DuckingSpaceUpTime = reader.GetValueFloat(0);
            else if (reader.IsValue("ducking_comm_down_by"))
                g_DuckingCommDownBy = reader.GetValueFloat(0);
            else if (reader.IsValue("ducking_comm_down_time"))
                g_DuckingCommDownTime = reader.GetValueFloat(0);
            else if (reader.IsValue("ducking_comm_up_time"))
                g_DuckingCommUpTime = reader.GetValueFloat(0);
            else if (reader.IsValue("music_fade_time"))
                g_MusicFadeTime = reader.GetValueFloat(0);
            else if (reader.IsValue("cross_fade_silence"))
                g_CrossFadeSilence = reader.GetValueFloat(0);
            else if (reader.IsValue("spaceflight_dialogue_pan_range"))
                g_DialoguePanRange = reader.GetValueFloat(0);
            else if (reader.IsValue("spaceflight_dialogue_pan_factor"))
                g_DialoguePanFactor = reader.GetValueFloat(0);
            else if (reader.IsValue("ear_doppler_factor"))
            {
                // Retail's own null test comes before the value is read.
                if (DALib::g_Sound != nullptr)
                    DALib::g_Sound->SetDopplerFactor(reader.GetValueFloat(0)); // +0x48
            }
            else if (reader.IsValue("ear_rolloff_factor"))
            {
                if (DALib::g_Sound != nullptr)
                    DALib::g_Sound->SetRolloffFactor(reader.GetValueFloat(0)); // +0x4c
            }
        } while (reader.ReadValue());
    } while (reader.ReadHeader());
}

void SetClientAudioMode(int mode)
{
    g_AudioMode = mode;
}

int GetClientAudioMode()
{
    return g_AudioMode;
}

void GetClientDuckingConfig(float* outDownBy, float* outDownTime, float* outMusicFadeTime)
{
    // FUN_00428be0.
    float const downBy = g_AudioMode == CLIENT_AUDIO_MODE_RTC ? g_DuckingRTCDownBy : g_DuckingSpaceDownBy;
    float const downTime = g_AudioMode == CLIENT_AUDIO_MODE_RTC ? g_DuckingRTCDownTime : g_DuckingSpaceDownTime;
    if (outDownBy != nullptr)
        *outDownBy = downBy;
    if (outDownTime != nullptr)
        *outDownTime = downTime;
    if (outMusicFadeTime != nullptr)
        *outMusicFadeTime = g_MusicFadeTime;
}

float GetClientMusicFadeTime()
{
    return g_MusicFadeTime;
}

float GetClientCrossFadeSilence()
{
    return g_CrossFadeSilence;
}

float GetClientCockpitAttenuation()
{
    return g_CockpitAttenuation;
}

float GetClientSpaceflightDuckDownBy()
{
    return g_DuckingSpaceDownBy;
}

float GetClientSpaceflightDuckDownTime()
{
    return g_DuckingSpaceDownTime;
}

float GetClientSpaceflightDuckUpTime()
{
    return g_DuckingSpaceUpTime;
}

float GetClientCommDuckDownBy()
{
    return g_DuckingCommDownBy;
}

float GetClientCommDuckDownTime()
{
    return g_DuckingCommDownTime;
}

float GetClientCommDuckUpTime()
{
    return g_DuckingCommUpTime;
}

float GetClientDialoguePanRange()
{
    return g_DialoguePanRange;
}

float GetClientDialoguePanFactor()
{
    return g_DialoguePanFactor;
}

void SnapClientAudioFade(float value)
{
    // FUN_004569b0 — +0x14 (last) is deliberately left alone, as in retail.
    g_AudioFade.current = value;
    g_AudioFade.target = value;
    g_AudioFade.rate = 0.f;
    g_AudioFade.dirty = 1;
}

void SetClientAudioFade(float target, float seconds)
{
    // FUN_004569d0 (thiscall on DAT_0066d2d0, RET 8). A negative Seconds takes the ducking
    // down_time; NaN keeps Seconds.
    if (seconds < 0.f)
        GetClientDuckingConfig(nullptr, &seconds, nullptr);

    g_AudioFade.target = target;
    // At or below 0, or unordered, the rate is 1e6; otherwise computed on the x87 and stored
    // as a float once.
    if (!(seconds > 0.f))
        g_AudioFade.rate = 1000000.f;
    else
        g_AudioFade.rate = (float)(
            fabs((double)target - (double)g_AudioFade.current) /
            (double)seconds);
}

void SetClientAudioFadeTargetRate(float target, float rate)
{
    g_AudioFade.target = target;
    g_AudioFade.rate = rate;
}

bool TickClientAudioFade(float deltaSeconds)
{
    // FUN_00456a40 (thiscall on DAT_0066d2d0, RET 4). Unordered compares go on. Retail compares
    // the extended step with Target -- the same outcome as comparing the stored float, since
    // Target is a float itself.
    if (g_AudioFade.current != g_AudioFade.target && g_AudioFade.rate != 0.f)
    {
        if (g_AudioFade.target < g_AudioFade.current)
        {
            g_AudioFade.current = (float)(
                (double)g_AudioFade.current -
                (double)deltaSeconds * (double)g_AudioFade.rate);
            if (g_AudioFade.current < g_AudioFade.target)
                g_AudioFade.current = g_AudioFade.target;
        }
        else if (g_AudioFade.target > g_AudioFade.current)
        {
            g_AudioFade.current = (float)(
                (double)deltaSeconds * (double)g_AudioFade.rate +
                (double)g_AudioFade.current);
            if (g_AudioFade.target < g_AudioFade.current)
                g_AudioFade.current = g_AudioFade.target;
        }
    }

    bool const changed = g_AudioFade.current != g_AudioFade.last;
    unsigned char const wasDirty = g_AudioFade.dirty;
    g_AudioFade.last = g_AudioFade.current;
    g_AudioFade.dirty = 0;
    return changed || wasDirty != 0;
}

float GetClientAudioFade()
{
    return g_AudioFade.current;
}
