// RtcSlider, the performance slider: loads named settings from an ini file and says which are
// enabled at the current slider value, and gives the frame-rate cap.
//
// A setting is enabled when the slider is above (or below) its threshold. get_fps_cap picks 20,
// 30 or 200 frames per second from the fps_20_cap and fps_30_cap settings. The declarations are
// in common_newchar.h.
//
// Retail: Common.dll, Common\RtcSlider.cpp.

#include "common_newchar.h"

#include "common_ini.h"
#include "fdump_severity.h"

#include <map>

extern "C"
{
    __declspec(dllimport) extern void(__cdecl* FDUMP)(int flags, const char* fmt, ...);
}

namespace
{
    const char kRtcSliderSource[] = "E:\\FL\\Scratch\\Source\\Common\\RtcSlider.cpp";
    const float kDefaultFpsHigh = 200.0f;
    const float kFpsCap30 = 30.0f;
    const float kFpsCap20 = 20.0f;

    float GRtcSliderValue = 0.0f;
    std::map<unsigned, FRtcSliderSetting> GRtcSliderSettings;

    // The setting test inlined in every caller: mode 0 is enabled when the slider is not below
    // the threshold, mode 1 when it is below; NaN and any other mode are false.
    bool SettingIsEnabled(FRtcSliderSetting const& Setting)
    {
        if (Setting.CompareMode == 0)
            return Setting.Threshold <= GRtcSliderValue;
        if (Setting.CompareMode == 1)
            return GRtcSliderValue < Setting.Threshold;
        return false;
    }

    // FUN_06301640 on the map at DAT_063fbbc8.
    FRtcSliderSetting const* FindSliderSetting(unsigned NameId)
    {
        std::map<unsigned, FRtcSliderSetting>::const_iterator It = GRtcSliderSettings.find(NameId);
        if (It == GRtcSliderSettings.end())
            return nullptr;
        return &It->second;
    }

    // FUN_0627a8a0; an id already present keeps its first record.
    void InsertSliderSetting(unsigned NameId, float Threshold, int CompareMode)
    {
        if (GRtcSliderSettings.find(NameId) != GRtcSliderSettings.end())
            return;

        FRtcSliderSetting Setting;
        Setting.NameId = NameId;
        Setting.Threshold = Threshold;
        Setting.CompareMode = CompareMode;
        GRtcSliderSettings[NameId] = Setting;
    }
}

void __cdecl RtcSlider::load(char const* Path)
{
    // FUN_0627a110 (the RtcSlider object at DAT_063fbbc4: the slider value, then the map); the
    // export 0x0627a5b0 only forwards the path.
    INI_Reader Reader;
    if (!Reader.open(Path, false))
    {
        FDUMP(kFdumpError, "%s(%d) : *** ERROR: Cannot open rtc performance slider ini file %s\n",
              kRtcSliderSource, 0xba, Path);
        return;
    }

    while (Reader.read_header())
    {
        if (!Reader.is_header("RtcSlider"))
        {
            FDUMP(kFdumpWarning,
                  "%s(%d) : *** WARNING: Invalid header %s in rtc performance slider ini file %s\n",
                  kRtcSliderSource, 0xb4, Reader.get_header_ptr(), Path);
            continue;
        }

        while (Reader.read_value())
        {
            if (Reader.is_value("set"))
            {
                if (Reader.is_value_empty(0) || Reader.is_value_empty(1))
                {
                    FDUMP(kFdumpWarning,
                          "%s(%d) : *** WARNING: Invalid syntax %s in rtc performance slider ini file %s\n",
                          kRtcSliderSource, 0x8d, Reader.get_line_ptr(), Path);
                    continue;
                }
                unsigned NameId = CreateID(Reader.get_value_string(0));
                InsertSliderSetting(NameId, Reader.get_value_float(1), 0);
            }
            else if (Reader.is_value("set_less"))
            {
                if (Reader.is_value_empty(0) || Reader.is_value_empty(1))
                {
                    FDUMP(kFdumpWarning,
                          "%s(%d) : *** WARNING: Invalid syntax %s in rtc performance slider ini file %s\n",
                          kRtcSliderSource, 0xa7, Reader.get_line_ptr(), Path);
                    continue;
                }
                unsigned NameId = CreateID(Reader.get_value_string(0));
                InsertSliderSetting(NameId, Reader.get_value_float(1), 1);
            }
            else
            {
                // The whole value string.
                FDUMP(kFdumpWarning,
                      "%s(%d) : *** WARNING: Invalid value %s in rtc performance slider ini file %s\n",
                      kRtcSliderSource, 0xad, Reader.get_value_string(), Path);
            }
        }
    }
}

bool __cdecl RtcSlider::is_enabled(char const* Name)
{
    // FUN_0627a5c0: an absent name is reported and enabled.
    FRtcSliderSetting const* Setting = FindSliderSetting(CreateID(Name));
    if (Setting == nullptr)
    {
        FDUMP(kFdumpWarning, "%s(%d) : *** WARNING: Cannot find performance slider setting for name %s\n",
              kRtcSliderSource, 0xe1, Name);
        return true;
    }
    return SettingIsEnabled(*Setting);
}

bool __cdecl RtcSlider::is_enabled(unsigned long NameCrc)
{
    // FUN_0627a660: crc 0 is enabled without a lookup; an absent crc is reported and enabled.
    if (NameCrc == 0)
        return true;
    FRtcSliderSetting const* Setting = FindSliderSetting(NameCrc);
    if (Setting == nullptr)
    {
        FDUMP(kFdumpWarning, "%s(%d) : *** WARNING: Cannot find performance slider setting for name_crc %u\n",
              kRtcSliderSource, 0xd4, NameCrc);
        return true;
    }
    return SettingIsEnabled(*Setting);
}

void __cdecl RtcSlider::set_slider(float Value)
{
    GRtcSliderValue = Value;
}

float __cdecl RtcSlider::get_slider()
{
    return GRtcSliderValue;
}

float __cdecl RtcSlider::get_fps_cap()
{
    // FUN_0627a740: the two is_enabled calls inlined; an absent name is enabled, so it returns
    // that cap. 20.0 is DAT_0639b21c, 30.0 DAT_0639b20c.
    FRtcSliderSetting const* Fps20 = FindSliderSetting(CreateID("fps_20_cap"));
    if (Fps20 == nullptr)
    {
        FDUMP(kFdumpWarning, "%s(%d) : *** WARNING: Cannot find performance slider setting for name %s\n",
              kRtcSliderSource, 0xe1, "fps_20_cap");
        return kFpsCap20;
    }
    if (SettingIsEnabled(*Fps20))
        return kFpsCap20;

    FRtcSliderSetting const* Fps30 = FindSliderSetting(CreateID("fps_30_cap"));
    if (Fps30 == nullptr)
    {
        FDUMP(kFdumpWarning, "%s(%d) : *** WARNING: Cannot find performance slider setting for name %s\n",
              kRtcSliderSource, 0xe1, "fps_30_cap");
        return kFpsCap30;
    }
    if (SettingIsEnabled(*Fps30))
        return kFpsCap30;
    return kDefaultFpsHigh;
}

float __cdecl RtcSlider::get_default_fps_cap()
{
    return kDefaultFpsHigh;
}

bool __cdecl RtcSlider::validate_setting(char const* Name, char const* FileName)
{
    // FUN_0627a710: retail checks nothing.
    (void)Name;
    (void)FileName;
    return true;
}
