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

COMMON_API extern float g_CollisionDamageFactor;
COMMON_API extern float g_LootOwnerSafeTime;
COMMON_API extern float g_LootUnseenLifeTime;
COMMON_API extern float g_LootUnseenRadius;
COMMON_API extern float g_MusicCrossFadeDelay;
COMMON_API extern float g_JettisonedCargoVelocity;
// SND_CARGO_JETTISONED and FIRE_FAILED_SOUND are ?<name>@@3UID_String@@A in retail, not
// unsigned; they are declared with the rest of the ID_String globals in common_misc.h.
COMMON_API extern float g_MuzzleConeAngle;
COMMON_API extern float g_FireFailedDelay;
COMMON_API extern float g_PlayerCollisionGroupHitPtsScale;
COMMON_API extern float g_PlayerAttachedEquipHitPtsScale;
COMMON_API extern int g_MaxPlayerAmmo;
COMMON_API extern float g_CommPlayerFarDist;
COMMON_API extern float g_CommPlayerFarDistAtten;
COMMON_API extern float g_ChatterMaxDist;
COMMON_API extern float g_ChatterMaxDistAtten;
COMMON_API extern float g_ChatterStartAtten;
COMMON_API extern int g_CommConflictPriorityCutoff;
COMMON_API extern float g_WallaMaxDist;
COMMON_API extern float g_WallaMaxDistAtten;
COMMON_API extern float g_WallaStartAtten;
COMMON_API extern int g_WallaPriorityCutoff;

namespace EngineEquipConsts
{
    COMMON_API extern float g_CruisingSpeed;
    COMMON_API extern float g_CruiseAccelTime;
    COMMON_API extern float g_CruiseDrag;
    COMMON_API extern float g_CruiseDisruptTime;
    COMMON_API extern float g_MaxDeltaFXThrottle;
    COMMON_API extern float g_MaxEngineFXThrottle;
    COMMON_API extern float g_ThrottleSteadyTime;
    COMMON_API extern float g_ThrottleAttenModRange;
    COMMON_API extern float g_DeltaThrottleAttenModChanging;
    COMMON_API extern float g_DeltaThrottleAttenModSteady;
    COMMON_API extern float g_CruiseSteadyTime;
    COMMON_API extern float g_DeltaCruiseAttenModSteady;
    COMMON_API extern float g_CruiseAttenModRange;
}

namespace ShieldEquipConsts
{
    COMMON_API extern float g_HullDamageFactor;
}

namespace ThrusterEquipConsts
{
    // ?INTERIOR_SOUND_NAME@ThrusterEquipConsts@@3UID_String@@A -- an ID_String, not a bare id.
    COMMON_API extern IDString g_InteriorSoundName;
    COMMON_API extern IDString g_ExteriorSoundName;
    COMMON_API extern float g_MaxVolumeForce;
    COMMON_API extern float g_MinVolumeForce;
    COMMON_API extern float g_InsideConeAngle;
    COMMON_API extern float g_OutsideConeAngle;
    COMMON_API extern float g_OutsideConeAttenuation;
}

namespace Collision
{
    COMMON_API bool __cdecl Load(INIReader& reader);
}
