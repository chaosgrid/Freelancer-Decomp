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
    COMMON_API void __cdecl Load(char const* path);
    COMMON_API bool __cdecl IsEnabled(char const* name);
    COMMON_API bool __cdecl IsEnabled(unsigned long nameCRC);
    COMMON_API void __cdecl SetSlider(float value);
    COMMON_API float __cdecl GetSlider();
    COMMON_API float __cdecl GetFpsCap();
    COMMON_API float __cdecl GetDefaultFpsCap();
    // 0x0627a710 ?validate_setting@RtcSlider@@YA_NPBD0@Z: `MOV AL,1; RET` (ICF-folded with
    // AttachedEquipment::is_attached and four Directive*Op::validate). Both arguments are
    // ignored. RoomData's loaders call it on every priority token before CreateID.
    COMMON_API bool __cdecl ValidateSetting(char const* name, char const* fileName);
}
