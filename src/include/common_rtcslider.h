// RtcSlider, the table of slider-controlled settings of the real-time cutscene scripts, and the
// RTCSliderSetting record.
//
// Implemented in Core/common_rtcslider.cpp. See docs/re/common.md (RtcSlider).
//
// Retail: Common.dll, namespace RtcSlider.

#pragma once

#include "common_exports.h"

// ---------------------------------------------------------------------------
// RtcSlider — DAT_063fbbc4 slider float, map at +4 (DAT_063fbbc8).
// set → compareMode 0 (enabled if Threshold <= slider).
// set_less → compareMode 1 (enabled if slider < Threshold).
// ---------------------------------------------------------------------------
struct RTCSliderSetting
{
    unsigned nameID;
    float threshold;
    int compareMode;
};

namespace RtcSlider
{
    COMMON_API void __cdecl Load(char const* path);  // retail: load
    COMMON_API bool __cdecl IsEnabled(char const* name);  // retail: is_enabled
    COMMON_API bool __cdecl IsEnabled(unsigned long nameCRC);  // retail: is_enabled
    COMMON_API void __cdecl SetSlider(float value);  // retail: set_slider
    COMMON_API float __cdecl GetSlider();  // retail: get_slider
    COMMON_API float __cdecl GetFpsCap();  // retail: get_fps_cap
    COMMON_API float __cdecl GetDefaultFpsCap();  // retail: get_default_fps_cap
    // 0x0627a710 ?validate_setting@RtcSlider@@YA_NPBD0@Z: `MOV AL,1; RET` (ICF-folded with
    // AttachedEquipment::is_attached and four Directive*Op::validate). Both arguments are
    // ignored. RoomData's loaders call it on every priority token before CreateID.
    // retail: validate_setting
    COMMON_API bool __cdecl ValidateSetting(char const* name, char const* fileName);
}
