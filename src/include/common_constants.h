// ReadConstants and the global tuning constants it fills (the constants.ini values), with the
// engine, shield and thruster equipment constants and Collision::Load.
//
// Implemented in Core/common_constants.cpp.
//
// Retail: Common.dll.

#pragma once

#include "common_exports.h"
#include "common_id.h" // ID_String

class INIReader;

// ---------------------------------------------------------------------------
// ReadConstants — globals use retail namespace names for mangles.
// ---------------------------------------------------------------------------
COMMON_API bool __cdecl ReadConstants(char const* relPath);

COMMON_API extern float g_CollisionDamageFactor;  // retail: COLLISION_DAMAGE_FACTOR
COMMON_API extern float g_LootOwnerSafeTime;  // retail: LOOT_OWNER_SAFE_TIME
COMMON_API extern float g_LootUnseenLifeTime;  // retail: LOOT_UNSEEN_LIFE_TIME
COMMON_API extern float g_LootUnseenRadius;  // retail: LOOT_UNSEEN_RADIUS
COMMON_API extern float g_MusicCrossFadeDelay;  // retail: MUSIC_CROSS_FADE_DELAY
COMMON_API extern float g_JettisonedCargoVelocity;  // retail: JETTISONED_CARGO_VELOCITY
// SND_CARGO_JETTISONED and FIRE_FAILED_SOUND are ?<name>@@3UID_String@@A in retail, not
// unsigned; they are declared with the rest of the ID_String globals in common_misc.h.
COMMON_API extern float g_MuzzleConeAngle;  // retail: MUZZLE_CONE_ANGLE
COMMON_API extern float g_FireFailedDelay;  // retail: FIRE_FAILED_DELAY
// retail: PLAYER_COLLISION_GROUP_HIT_PTS_SCALE
COMMON_API extern float g_PlayerCollisionGroupHitPtsScale;
// retail: PLAYER_ATTACHED_EQUIP_HIT_PTS_SCALE
COMMON_API extern float g_PlayerAttachedEquipHitPtsScale;
COMMON_API extern int g_MaxPlayerAmmo;  // retail: MAX_PLAYER_AMMO
COMMON_API extern float g_CommPlayerFarDist;  // retail: COMM_PLAYER_FAR_DIST
COMMON_API extern float g_CommPlayerFarDistAtten;  // retail: COMM_PLAYER_FAR_DIST_ATTEN
COMMON_API extern float g_ChatterMaxDist;  // retail: CHATTER_MAX_DIST
COMMON_API extern float g_ChatterMaxDistAtten;  // retail: CHATTER_MAX_DIST_ATTEN
COMMON_API extern float g_ChatterStartAtten;  // retail: CHATTER_START_ATTEN
COMMON_API extern int g_CommConflictPriorityCutoff;  // retail: COMM_CONFLICT_PRIORITY_CUTOFF
COMMON_API extern float g_WallaMaxDist;  // retail: WALLA_MAX_DIST
COMMON_API extern float g_WallaMaxDistAtten;  // retail: WALLA_MAX_DIST_ATTEN
COMMON_API extern float g_WallaStartAtten;  // retail: WALLA_START_ATTEN
COMMON_API extern int g_WallaPriorityCutoff;  // retail: WALLA_PRIORITY_CUTOFF

namespace EngineEquipConsts
{
    COMMON_API extern float g_CruisingSpeed;  // retail: CRUISING_SPEED
    COMMON_API extern float g_CruiseAccelTime;  // retail: CRUISE_ACCEL_TIME
    COMMON_API extern float g_CruiseDrag;  // retail: CRUISE_DRAG
    COMMON_API extern float g_CruiseDisruptTime;  // retail: CRUISE_DISRUPT_TIME
    COMMON_API extern float g_MaxDeltaFXThrottle;  // retail: MAX_DELTA_FX_THROTTLE
    COMMON_API extern float g_MaxEngineFXThrottle;  // retail: MAX_ENGINE_FX_THROTTLE
    COMMON_API extern float g_ThrottleSteadyTime;  // retail: THROTTLE_STEADY_TIME
    COMMON_API extern float g_ThrottleAttenModRange;  // retail: THROTTLE_ATTEN_MOD_RANGE
    // retail: DELTA_THROTTLE_ATTEN_MOD_CHANGING
    COMMON_API extern float g_DeltaThrottleAttenModChanging;
    // retail: DELTA_THROTTLE_ATTEN_MOD_STEADY
    COMMON_API extern float g_DeltaThrottleAttenModSteady;
    COMMON_API extern float g_CruiseSteadyTime;  // retail: CRUISE_STEADY_TIME
    COMMON_API extern float g_DeltaCruiseAttenModSteady;  // retail: DELTA_CRUISE_ATTEN_MOD_STEADY
    COMMON_API extern float g_CruiseAttenModRange;  // retail: CRUISE_ATTEN_MOD_RANGE
}

namespace ShieldEquipConsts
{
    COMMON_API extern float g_HullDamageFactor;  // retail: HULL_DAMAGE_FACTOR
}

namespace ThrusterEquipConsts
{
    // ?INTERIOR_SOUND_NAME@ThrusterEquipConsts@@3UID_String@@A -- an ID_String, not a bare id.
    COMMON_API extern IDString g_InteriorSoundName;  // retail: INTERIOR_SOUND_NAME
    COMMON_API extern IDString g_ExteriorSoundName;  // retail: EXTERIOR_SOUND_NAME
    COMMON_API extern float g_MaxVolumeForce;  // retail: MAX_VOLUME_FORCE
    COMMON_API extern float g_MinVolumeForce;  // retail: MIN_VOLUME_FORCE
    COMMON_API extern float g_InsideConeAngle;  // retail: INSIDE_CONE_ANGLE
    COMMON_API extern float g_OutsideConeAngle;  // retail: OUTSIDE_CONE_ANGLE
    COMMON_API extern float g_OutsideConeAttenuation;  // retail: OUTSIDE_CONE_ATTENUATION
}

namespace Collision
{
    COMMON_API bool __cdecl Load(INIReader& reader);
}
