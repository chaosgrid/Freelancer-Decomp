// ReadConstants and the global tuning constants it fills (the constants.ini values), with the
// engine, shield and thruster equipment constants and Collision::Load.
//
// Implemented in Core/common_constants.cpp.
//
// Retail: Common.dll.

#pragma once

#include "common_exports.h"
#include "common_id.h" // ID_String

class INI_Reader;

// ---------------------------------------------------------------------------
// ReadConstants — globals use retail namespace names for mangles.
// ---------------------------------------------------------------------------
COMMON_API bool __cdecl ReadConstants(char const* RelPath);

COMMON_API extern float COLLISION_DAMAGE_FACTOR;
COMMON_API extern float LOOT_OWNER_SAFE_TIME;
COMMON_API extern float LOOT_UNSEEN_LIFE_TIME;
COMMON_API extern float LOOT_UNSEEN_RADIUS;
COMMON_API extern float MUSIC_CROSS_FADE_DELAY;
COMMON_API extern float JETTISONED_CARGO_VELOCITY;
// SND_CARGO_JETTISONED and FIRE_FAILED_SOUND are ?<name>@@3UID_String@@A in retail, not
// unsigned; they are declared with the rest of the ID_String globals in common_misc.h.
COMMON_API extern float MUZZLE_CONE_ANGLE;
COMMON_API extern float FIRE_FAILED_DELAY;
COMMON_API extern float PLAYER_COLLISION_GROUP_HIT_PTS_SCALE;
COMMON_API extern float PLAYER_ATTACHED_EQUIP_HIT_PTS_SCALE;
COMMON_API extern int MAX_PLAYER_AMMO;
COMMON_API extern float COMM_PLAYER_FAR_DIST;
COMMON_API extern float COMM_PLAYER_FAR_DIST_ATTEN;
COMMON_API extern float CHATTER_MAX_DIST;
COMMON_API extern float CHATTER_MAX_DIST_ATTEN;
COMMON_API extern float CHATTER_START_ATTEN;
COMMON_API extern int COMM_CONFLICT_PRIORITY_CUTOFF;
COMMON_API extern float WALLA_MAX_DIST;
COMMON_API extern float WALLA_MAX_DIST_ATTEN;
COMMON_API extern float WALLA_START_ATTEN;
COMMON_API extern int WALLA_PRIORITY_CUTOFF;

namespace EngineEquipConsts
{
    COMMON_API extern float CRUISING_SPEED;
    COMMON_API extern float CRUISE_ACCEL_TIME;
    COMMON_API extern float CRUISE_DRAG;
    COMMON_API extern float CRUISE_DISRUPT_TIME;
    COMMON_API extern float MAX_DELTA_FX_THROTTLE;
    COMMON_API extern float MAX_ENGINE_FX_THROTTLE;
    COMMON_API extern float THROTTLE_STEADY_TIME;
    COMMON_API extern float THROTTLE_ATTEN_MOD_RANGE;
    COMMON_API extern float DELTA_THROTTLE_ATTEN_MOD_CHANGING;
    COMMON_API extern float DELTA_THROTTLE_ATTEN_MOD_STEADY;
    COMMON_API extern float CRUISE_STEADY_TIME;
    COMMON_API extern float DELTA_CRUISE_ATTEN_MOD_STEADY;
    COMMON_API extern float CRUISE_ATTEN_MOD_RANGE;
}

namespace ShieldEquipConsts
{
    COMMON_API extern float HULL_DAMAGE_FACTOR;
}

namespace ThrusterEquipConsts
{
    // ?INTERIOR_SOUND_NAME@ThrusterEquipConsts@@3UID_String@@A -- an ID_String, not a bare id.
    COMMON_API extern ID_String INTERIOR_SOUND_NAME;
    COMMON_API extern ID_String EXTERIOR_SOUND_NAME;
    COMMON_API extern float MAX_VOLUME_FORCE;
    COMMON_API extern float MIN_VOLUME_FORCE;
    COMMON_API extern float INSIDE_CONE_ANGLE;
    COMMON_API extern float OUTSIDE_CONE_ANGLE;
    COMMON_API extern float OUTSIDE_CONE_ATTENUATION;
}

namespace Collision
{
    COMMON_API bool __cdecl Load(INI_Reader& Reader);
}
