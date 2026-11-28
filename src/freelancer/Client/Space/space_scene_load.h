// Declaration of the space scene load step that runs before the system enter.
//
// It covers the head of the connect slice FUN_0054ab40: FUN_005020a0 (JumpEffectIniLoad,
// jump_effect.cpp) and FUN_00510f90. The system enter itself is StarSysEnter (star_sys.h).
//
// Retail: freelancer.exe, the head of the connect slice FUN_0054ab40.

#pragma once

bool LoadSpaceSceneSlice();
