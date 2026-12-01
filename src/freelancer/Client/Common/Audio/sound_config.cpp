// Loader for audio\SoundCFG.ini and the state it sets: music fade time, the ducking values and
// the dialogue pan range, plus the audio mode and the master audio fade.
//
// The defaults are retail's initialised .data values (docs/re/audio.md); keys the ini omits
// keep them. The declarations are in sound_config.h.
//
// Retail: freelancer.exe, Client\cmn\Sound.cpp.

#include "Common/Audio/sound_config.h"

#include "common_ini.h"
#include "dacom.h"
#include "DALib.h"
#include "soundmanager.h"

#include <math.h>
#include <string.h>
#include <windows.h>

namespace
{
    // Defaults are the initialized .data values in retail (see docs/re/audio.md);
    // keys missing from audio\SoundCFG.ini keep them.
    float GMusicFadeTime = 3.f;             // DAT_006108d0
    float GCrossFadeSilence = -96.f;        // DAT_006108d4
    float GDuckingRtcDownBy = -10.f;        // DAT_006108d8
    float GDuckingRtcDownTime = 0.25f;      // DAT_006108dc
    float GDuckingRtcUpTime = 1.f;          // DAT_006108e0
    float GDuckingSpaceDownBy = -6.f;       // DAT_006108e4
    float GDuckingSpaceDownTime = 0.2f;     // DAT_006108e8
    float GDuckingSpaceUpTime = 0.75f;      // DAT_006108ec
    float GDuckingCommDownBy = -6.f;        // DAT_006108f0
    float GDuckingCommDownTime = 0.25f;     // DAT_006108f4
    float GDuckingCommUpTime = 0.25f;       // DAT_006108f8
    float GDialoguePanRange = 90.f;         // DAT_006108fc
    float GDialoguePanFactor = 20.f;        // DAT_00610900
    float GCockpitAttenuation = 0.f;        // DAT_00667c9c
    int GAudioMode = 0;                     // DAT_00667cac

    // DAT_0066d2d0 — retail object fields +0x10 (current), +0x14 (last reported),
    // +0x18 (target), +0x1c (rate per second), +0x20 (dirty).
    struct FAudioFade
    {
        float Current;
        float Last;
        float Target;
        float Rate;
        unsigned char bDirty;
    };

    FAudioFade GAudioFade = {0.f, 0.f, 0.f, 0.f, 0};

}

void LoadClientSoundCfgIni(char const* FullPath)
{
    // FUN_00427a70 (cdecl path). The path itself is not tested. Only the "CFG" header is read;
    // `[reverb]` blocks in the same file are not.
    INI_Reader Reader;
    if (!Reader.open(FullPath, false) || !Reader.read_header())
    {
        return;
    }

    do
    {
        if (!Reader.is_header("CFG"))
            continue;
        if (!Reader.read_value())
            continue;
        do
        {
            if (Reader.is_value("COCKPIT_ATTENUATION"))
                GCockpitAttenuation = Reader.get_value_float(0);
            else if (Reader.is_value("ducking_rtc_down_by"))
                GDuckingRtcDownBy = Reader.get_value_float(0);
            else if (Reader.is_value("ducking_rtc_down_time"))
                GDuckingRtcDownTime = Reader.get_value_float(0);
            else if (Reader.is_value("ducking_rtc_up_time"))
                GDuckingRtcUpTime = Reader.get_value_float(0);
            else if (Reader.is_value("ducking_spaceflight_down_by"))
                GDuckingSpaceDownBy = Reader.get_value_float(0);
            else if (Reader.is_value("ducking_spaceflight_down_time"))
                GDuckingSpaceDownTime = Reader.get_value_float(0);
            else if (Reader.is_value("ducking_spaceflight_up_time"))
                GDuckingSpaceUpTime = Reader.get_value_float(0);
            else if (Reader.is_value("ducking_comm_down_by"))
                GDuckingCommDownBy = Reader.get_value_float(0);
            else if (Reader.is_value("ducking_comm_down_time"))
                GDuckingCommDownTime = Reader.get_value_float(0);
            else if (Reader.is_value("ducking_comm_up_time"))
                GDuckingCommUpTime = Reader.get_value_float(0);
            else if (Reader.is_value("music_fade_time"))
                GMusicFadeTime = Reader.get_value_float(0);
            else if (Reader.is_value("cross_fade_silence"))
                GCrossFadeSilence = Reader.get_value_float(0);
            else if (Reader.is_value("spaceflight_dialogue_pan_range"))
                GDialoguePanRange = Reader.get_value_float(0);
            else if (Reader.is_value("spaceflight_dialogue_pan_factor"))
                GDialoguePanFactor = Reader.get_value_float(0);
            else if (Reader.is_value("ear_doppler_factor"))
            {
                // Retail's own null test comes before the value is read.
                if (DALib::g_Sound != nullptr)
                    DALib::g_Sound->SetDopplerFactor(Reader.get_value_float(0)); // +0x48
            }
            else if (Reader.is_value("ear_rolloff_factor"))
            {
                if (DALib::g_Sound != nullptr)
                    DALib::g_Sound->SetRolloffFactor(Reader.get_value_float(0)); // +0x4c
            }
        } while (Reader.read_value());
    } while (Reader.read_header());
}

void SetClientAudioMode(int Mode)
{
    GAudioMode = Mode;
}

int GetClientAudioMode()
{
    return GAudioMode;
}

void GetClientDuckingConfig(float* OutDownBy, float* OutDownTime, float* OutMusicFadeTime)
{
    // FUN_00428be0.
    float const DownBy = GAudioMode == kClientAudioModeRtc ? GDuckingRtcDownBy : GDuckingSpaceDownBy;
    float const DownTime = GAudioMode == kClientAudioModeRtc ? GDuckingRtcDownTime : GDuckingSpaceDownTime;
    if (OutDownBy != nullptr)
        *OutDownBy = DownBy;
    if (OutDownTime != nullptr)
        *OutDownTime = DownTime;
    if (OutMusicFadeTime != nullptr)
        *OutMusicFadeTime = GMusicFadeTime;
}

float GetClientMusicFadeTime()
{
    return GMusicFadeTime;
}

float GetClientCrossFadeSilence()
{
    return GCrossFadeSilence;
}

float GetClientCockpitAttenuation()
{
    return GCockpitAttenuation;
}

float GetClientSpaceflightDuckDownBy()
{
    return GDuckingSpaceDownBy;
}

float GetClientSpaceflightDuckDownTime()
{
    return GDuckingSpaceDownTime;
}

float GetClientSpaceflightDuckUpTime()
{
    return GDuckingSpaceUpTime;
}

float GetClientCommDuckDownBy()
{
    return GDuckingCommDownBy;
}

float GetClientCommDuckDownTime()
{
    return GDuckingCommDownTime;
}

float GetClientCommDuckUpTime()
{
    return GDuckingCommUpTime;
}

float GetClientDialoguePanRange()
{
    return GDialoguePanRange;
}

float GetClientDialoguePanFactor()
{
    return GDialoguePanFactor;
}

void SnapClientAudioFade(float Value)
{
    // FUN_004569b0 — +0x14 (last) is deliberately left alone, as in retail.
    GAudioFade.Current = Value;
    GAudioFade.Target = Value;
    GAudioFade.Rate = 0.f;
    GAudioFade.bDirty = 1;
}

void SetClientAudioFade(float Target, float Seconds)
{
    // FUN_004569d0 (thiscall on DAT_0066d2d0, RET 8). A negative Seconds takes the ducking
    // down_time; NaN keeps Seconds.
    if (Seconds < 0.f)
        GetClientDuckingConfig(nullptr, &Seconds, nullptr);

    GAudioFade.Target = Target;
    // At or below 0, or unordered, the rate is 1e6; otherwise computed on the x87 and stored
    // as a float once.
    if (!(Seconds > 0.f))
        GAudioFade.Rate = 1000000.f;
    else
        GAudioFade.Rate = static_cast<float>(
            fabs(static_cast<double>(Target) - static_cast<double>(GAudioFade.Current)) /
            static_cast<double>(Seconds));
}

void SetClientAudioFadeTargetRate(float Target, float Rate)
{
    GAudioFade.Target = Target;
    GAudioFade.Rate = Rate;
}

bool TickClientAudioFade(float DeltaSeconds)
{
    // FUN_00456a40 (thiscall on DAT_0066d2d0, RET 4). Unordered compares go on. Retail compares
    // the extended step with Target -- the same outcome as comparing the stored float, since
    // Target is a float itself.
    if (GAudioFade.Current != GAudioFade.Target && GAudioFade.Rate != 0.f)
    {
        if (GAudioFade.Target < GAudioFade.Current)
        {
            GAudioFade.Current = static_cast<float>(
                static_cast<double>(GAudioFade.Current) -
                static_cast<double>(DeltaSeconds) * static_cast<double>(GAudioFade.Rate));
            if (GAudioFade.Current < GAudioFade.Target)
                GAudioFade.Current = GAudioFade.Target;
        }
        else if (GAudioFade.Target > GAudioFade.Current)
        {
            GAudioFade.Current = static_cast<float>(
                static_cast<double>(DeltaSeconds) * static_cast<double>(GAudioFade.Rate) +
                static_cast<double>(GAudioFade.Current));
            if (GAudioFade.Target < GAudioFade.Current)
                GAudioFade.Current = GAudioFade.Target;
        }
    }

    bool const bChanged = GAudioFade.Current != GAudioFade.Last;
    unsigned char const bWasDirty = GAudioFade.bDirty;
    GAudioFade.Last = GAudioFade.Current;
    GAudioFade.bDirty = 0;
    return bChanged || bWasDirty != 0;
}

float GetClientAudioFade()
{
    return GAudioFade.Current;
}
