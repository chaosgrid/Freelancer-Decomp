// RtcSlider, the table of slider-controlled settings of the real-time cutscene scripts, and the
// FRtcSliderSetting record.
//
// Implemented in Core/common_rtcslider.cpp. See docs/re/common.md (RtcSlider).
//
// Retail: Common.dll, namespace RtcSlider.

#pragma once

#include "common_exports.h"

// ---------------------------------------------------------------------------
// RtcSlider — DAT_063fbbc4 slider float, map at +4 (DAT_063fbbc8).
// set → CompareMode 0 (enabled if Threshold <= slider).
// set_less → CompareMode 1 (enabled if slider < Threshold).
// ---------------------------------------------------------------------------
struct FRtcSliderSetting
{
    unsigned NameId;
    float Threshold;
    int CompareMode;
};

namespace RtcSlider
{
    COMMON_API void __cdecl load(char const* Path);
    COMMON_API bool __cdecl is_enabled(char const* Name);
    COMMON_API bool __cdecl is_enabled(unsigned long NameCrc);
    COMMON_API void __cdecl set_slider(float Value);
    COMMON_API float __cdecl get_slider();
    COMMON_API float __cdecl get_fps_cap();
    COMMON_API float __cdecl get_default_fps_cap();
    // 0x0627a710 ?validate_setting@RtcSlider@@YA_NPBD0@Z: `MOV AL,1; RET` (ICF-folded with
    // AttachedEquipment::is_attached and four Directive*Op::validate). Both arguments are
    // ignored. RoomData's loaders call it on every priority token before CreateID.
    COMMON_API bool __cdecl validate_setting(char const* Name, char const* FileName);
}
