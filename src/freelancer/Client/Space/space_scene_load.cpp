// The head of the space connect: loads the jump effect ini and the solar star archetypes before
// the system enter.
//
// Retail: freelancer.exe, the head of the connect slice FUN_0054ab40.

#include "Space/space_scene_load.h"
#include "Space/Effects/jump_effect.h"
#include "Space/star_sphere.h"

#include "common_ini.h"

// The system INI load itself is StarSys.cpp's (FUN_005545a0 / FUN_00553740, star_sys.cpp).

bool LoadSpaceSceneSlice()
{
    // FUN_005020a0 -- the jump-gate FX INI (JumpGateEffect / JumpShipEffect sections).
    JumpEffectIniLoad();
    ::LoadSolarStarArchIni(); // FUN_00510f90
    RefreshLoadingProgress();
    return true;
}
