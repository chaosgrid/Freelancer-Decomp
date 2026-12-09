// RtcSlider, the performance slider: loads named settings from an ini file and says which are
// enabled at the current slider value, and gives the frame-rate cap.
//
// A setting is enabled when the slider is above (or below) its threshold. get_fps_cap picks 20,
// 30 or 200 frames per second from the fps_20_cap and fps_30_cap settings. The declarations are
// in NewCharDB.h.
//
// Retail: Common.dll, Common\RtcSlider.cpp.

#include "Common/NewCharDB.h"
#include "Common/FLIDMaker.h"
#include "Common/RTCSlider.h"

#include "Common/INIReader.h"
#include "DACOM/FdumpSeverity.h"

#include <map>

extern "C"
{
    __declspec(dllimport) extern void(__cdecl* g_Fdump)(int flags, const char* fmt, ...);
}

// Helpers local to this file.
namespace
{
    const char g_RTCSliderSource[] = "E:\\FL\\Scratch\\Source\\Common\\RtcSlider.cpp";
    const float DEFAULT_FPS_HIGH = 200.0f;
    const float FPS_CAP30 = 30.0f;
    const float FPS_CAP20 = 20.0f;

    float g_RTCSliderValue = 0.0f;
    std::map<unsigned, RTCSliderSetting> g_RTCSliderSettings;

    // The setting test inlined in every caller: mode 0 is enabled when the slider is not below
    // the threshold, mode 1 when it is below; NaN and any other mode are false.
    bool SettingIsEnabled(RTCSliderSetting const& setting)
    {
        if (setting.CompareMode == 0)
            return setting.Threshold <= g_RTCSliderValue;
        if (setting.CompareMode == 1)
            return g_RTCSliderValue < setting.Threshold;
        return false;
    }

    // FUN_06301640 on the map at DAT_063fbbc8.
    RTCSliderSetting const* FindSliderSetting(unsigned nameID)
    {
        std::map<unsigned, RTCSliderSetting>::const_iterator it = g_RTCSliderSettings.find(nameID);
        if (it == g_RTCSliderSettings.end())
            return nullptr;
        return &it->second;
    }

    // An id already present keeps its first record.
    // Retail: 0x0627a8a0
    void InsertSliderSetting(unsigned nameID, float threshold, int compareMode)
    {
        if (g_RTCSliderSettings.find(nameID) != g_RTCSliderSettings.end())
            return;

        RTCSliderSetting setting;
        setting.NameID = nameID;
        setting.Threshold = threshold;
        setting.CompareMode = compareMode;
        g_RTCSliderSettings[nameID] = setting;
    }
} // namespace

void __cdecl RtcSlider::Load(char const* path)
{
    // FUN_0627a110 (the RtcSlider object at DAT_063fbbc4: the slider value, then the map); the
    // export 0x0627a5b0 only forwards the path.
    INIReader reader;
    if (!reader.Open(path, false))
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Cannot open rtc performance slider ini file %s\n",
              g_RTCSliderSource, 0xba, path);
        return;
    }

    while (reader.ReadHeader())
    {
        if (!reader.IsHeader("RtcSlider"))
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: Invalid header %s in rtc performance slider ini file %s\n",
                  g_RTCSliderSource, 0xb4, reader.GetHeaderPtr(), path);
            continue;
        }

        while (reader.ReadValue())
        {
            if (reader.IsValue("set"))
            {
                if (reader.IsValueEmpty(0) || reader.IsValueEmpty(1))
                {
                    g_Fdump(FDUMP_WARNING,
                          "%s(%d) : *** WARNING: Invalid syntax %s in rtc performance slider ini file %s\n",
                          g_RTCSliderSource, 0x8d, reader.GetLinePtr(), path);
                    continue;
                }
                unsigned nameID = CreateID(reader.GetValueString(0));
                InsertSliderSetting(nameID, reader.GetValueFloat(1), 0);
            }
            else if (reader.IsValue("set_less"))
            {
                if (reader.IsValueEmpty(0) || reader.IsValueEmpty(1))
                {
                    g_Fdump(FDUMP_WARNING,
                          "%s(%d) : *** WARNING: Invalid syntax %s in rtc performance slider ini file %s\n",
                          g_RTCSliderSource, 0xa7, reader.GetLinePtr(), path);
                    continue;
                }
                unsigned nameID = CreateID(reader.GetValueString(0));
                InsertSliderSetting(nameID, reader.GetValueFloat(1), 1);
            }
            else
            {
                // The whole value string.
                g_Fdump(FDUMP_WARNING,
                      "%s(%d) : *** WARNING: Invalid value %s in rtc performance slider ini file %s\n",
                      g_RTCSliderSource, 0xad, reader.GetValueString(), path);
            }
        }
    }
}

bool __cdecl RtcSlider::IsEnabled(char const* name)
{
    // FUN_0627a5c0: an absent name is reported and enabled.
    RTCSliderSetting const* setting = FindSliderSetting(CreateID(name));
    if (setting == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Cannot find performance slider setting for name %s\n",
              g_RTCSliderSource, 0xe1, name);
        return true;
    }
    return SettingIsEnabled(*setting);
}

bool __cdecl RtcSlider::IsEnabled(unsigned long nameCRC)
{
    // FUN_0627a660: crc 0 is enabled without a lookup; an absent crc is reported and enabled.
    if (nameCRC == 0)
        return true;
    RTCSliderSetting const* setting = FindSliderSetting(nameCRC);
    if (setting == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Cannot find performance slider setting for name_crc %u\n",
              g_RTCSliderSource, 0xd4, nameCRC);
        return true;
    }
    return SettingIsEnabled(*setting);
}

void __cdecl RtcSlider::SetSlider(float value)
{
    g_RTCSliderValue = value;
}

float __cdecl RtcSlider::GetSlider()
{
    return g_RTCSliderValue;
}

float __cdecl RtcSlider::GetFpsCap()
{
    // FUN_0627a740: the two is_enabled calls inlined; an absent name is enabled, so it returns
    // that cap. 20.0 is DAT_0639b21c, 30.0 DAT_0639b20c.
    RTCSliderSetting const* fps20 = FindSliderSetting(CreateID("fps_20_cap"));
    if (fps20 == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Cannot find performance slider setting for name %s\n",
              g_RTCSliderSource, 0xe1, "fps_20_cap");
        return FPS_CAP20;
    }
    if (SettingIsEnabled(*fps20))
        return FPS_CAP20;

    RTCSliderSetting const* fps30 = FindSliderSetting(CreateID("fps_30_cap"));
    if (fps30 == nullptr)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Cannot find performance slider setting for name %s\n",
              g_RTCSliderSource, 0xe1, "fps_30_cap");
        return FPS_CAP30;
    }
    if (SettingIsEnabled(*fps30))
        return FPS_CAP30;
    return DEFAULT_FPS_HIGH;
}

float __cdecl RtcSlider::GetDefaultFpsCap()
{
    return DEFAULT_FPS_HIGH;
}

bool __cdecl RtcSlider::ValidateSetting(char const* name, char const* fileName)
{
    // FUN_0627a710: retail checks nothing.
    (void)name;
    (void)fileName;
    return true;
}
