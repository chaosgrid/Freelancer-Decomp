// ReadConstants and the constants it fills: the [Constants] tuning values and test entries,
// the engine, shield and thruster equipment constants and the PhySys constants.
//
// ReadConstants parses the constants ini file and warns about unknown keys per block.
//
// Retail: Common.dll, Common\Constants.cpp.

#include "Common/Constants.h"
#include "Archetypes/GoodsInternal.h" // PATH_CHARS
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"   // GetFileSysPath
#include "Common/PhySys.h" // PhySys constants (DEFAULT_LINEAR_DAMPING, etc.)
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"

#include <cstring>

// Static-initialisation order: g_TestString and ThrusterEquipConsts::INTERIOR/EXTERIOR_SOUND_NAME
// are dynamically initialised; this TU follows EquipDesc.cpp and precedes
// Loadout.cpp and GoodList.cpp.

using CmnGoods::PATH_CHARS;

// Types and helpers local to this file.
namespace
{
    const char g_ConstantsSource[] = "E:\\FL\\Scratch\\Source\\Common\\Constants.cpp";

    struct FloatKey
    {
        char const* Name;
        float* Dest;
    };

    struct UintKey
    {
        char const* Name;
        unsigned* Dest;
    };

    struct IntKey
    {
        char const* Name;
        int* Dest;
    };

    struct DoubleKey
    {
        char const* Name;
        double* Dest;
    };

    bool ApplyFloatKey(INIReader& reader, FloatKey const* keys, unsigned count)
    {
        unsigned index = 0;
        for (index = 0; index < count; ++index)
        {
            if (reader.IsValue(keys[index].Name))
            {
                if (keys[index].Dest != nullptr)
                    *keys[index].Dest = reader.GetValueFloat(0);
                return true;
            }
        }
        return false;
    }

    bool ApplyUintCreateID(INIReader& reader, UintKey const* keys, unsigned count)
    {
        unsigned index = 0;
        for (index = 0; index < count; ++index)
        {
            if (reader.IsValue(keys[index].Name))
            {
                if (keys[index].Dest != nullptr)
                    *keys[index].Dest = CreateID(reader.GetValueString());
                return true;
            }
        }
        return false;
    }

    bool ApplyIntFtol(INIReader& reader, IntKey const* keys, unsigned count)
    {
        unsigned index = 0;
        for (index = 0; index < count; ++index)
        {
            if (reader.IsValue(keys[index].Name))
            {
                if (keys[index].Dest != nullptr)
                    // MSVCRT ftol on the unrounded value.
                    *keys[index].Dest = (int)reader.ValueNum(0);
                return true;
            }
        }
        return false;
    }

    bool ApplyDoubleKey(INIReader& reader, DoubleKey const* keys, unsigned count)
    {
        unsigned index = 0;
        for (index = 0; index < count; ++index)
        {
            if (reader.IsValue(keys[index].Name))
            {
                if (keys[index].Dest != nullptr)
                    // The unrounded value stored as a double.
                    *keys[index].Dest = reader.ValueNum(0);
                return true;
            }
        }
        return false;
    }

    // ReadConstants' per-block "unknown key" warning: one FDUMP site per block, each with its
    // own source line (Constants 0x86, EngineEquipConsts 0x9f, ShieldEquipConsts 0xa8,
    // ThrusterEquipConsts 0xb8, PhySysConsts 0xe8, CommConsts 0xfa) and the raw line text.
    void DumpUnknownConstant(INIReader& reader, int line)
    {
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: Unknown Constant definition: %s",
              g_ConstantsSource, line, reader.GetLinePtr());
    }
} // namespace

// ---------------------------------------------------------------------------
// Constants
// ---------------------------------------------------------------------------

// Types and helpers local to this file.
namespace
{
    // [Constants] TestValue: .data:063ed180. Written by ReadConstants, read by nothing.
    float g_TestValue = 3.1415f;

    // [Constants] TestString: a fixed 0x80-byte string -- length at .data:063fce20, text at
    // .data:063fce24 -- seeded with "sample" by the static initializer 063048d0 and refilled
    // by ReadConstants through FUN_06306020 (copy at most size-1 chars, NUL, return the
    // length). Read by nothing else in the module.
    struct FixedString80
    {
        unsigned Length;
        char Text[0x80];
    };

    // FUN_06306020(dest, size, src): a null source copies nothing and returns 0 (the
    // destination is left as it was); otherwise min(strlen, size - 1) chars, a NUL, that
    // count returned.
    unsigned CopyBounded(char* dest, unsigned size, char const* source)
    {
        if (source == nullptr)
            return 0;
        unsigned length = (unsigned)strlen(source);
        if (length >= size)
            length = size - 1;
        memcpy(dest, source, length);
        dest[length] = '\0';
        return length;
    }

    FixedString80 MakeTestString()
    {
        FixedString80 out;
        out.Text[0] = '\0';
        out.Length = CopyBounded(out.Text, 0x80, "sample");
        return out;
    }

    FixedString80 g_TestString = MakeTestString();
} // namespace

// [Constants] tuning values (declared in Common/Constants.h). The defaults are the original's
// .data values, which follow TestValue without a gap. FIRE_FAILED_SOUND and SND_CARGO_JETTISONED
// are ID_String globals defined in CmnMisc.cpp.
float g_CollisionDamageFactor = 0.25f;          // DAT_063ed184
float g_LootOwnerSafeTime = 1.0f;               // DAT_063ed188
float g_LootUnseenLifeTime = 60.0f;             // DAT_063ed18c
float g_LootUnseenRadius = 2500.0f;             // DAT_063ed190
float g_JettisonedCargoVelocity = 10.0f;        // DAT_063ed194
float g_MusicCrossFadeDelay = 30.0f;            // DAT_063ed198
float g_CommPlayerFarDist = 2000.0f;            // DAT_063ed19c
float g_CommPlayerFarDistAtten = -15.0f;        // DAT_063ed1a0
float g_ChatterMaxDist = 2000.0f;               // DAT_063ed1a4
float g_ChatterStartAtten = -5.0f;              // DAT_063ed1a8
float g_ChatterMaxDistAtten = -20.0f;           // DAT_063ed1ac
int g_CommConflictPriorityCutoff = -2;          // DAT_063ed1b0 (retail default; ini can override)
float g_WallaMaxDist = 2500.0f;                 // DAT_063ed1b4
float g_WallaMaxDistAtten = -26.0f;             // DAT_063ed1b8
float g_WallaStartAtten = -8.0f;                // DAT_063ed1bc
int g_WallaPriorityCutoff = -4;                 // DAT_063ed1c0
float g_MuzzleConeAngle = 90.0f;                // DAT_063ed1c4
float g_FireFailedDelay = 1.0f;                 // DAT_063ed1c8
float g_PlayerCollisionGroupHitPtsScale = 1.0f; // DAT_063ed1cc
float g_PlayerAttachedEquipHitPtsScale = 1.0f;  // DAT_063ed1d0
int g_MaxPlayerAmmo = 50;                       // DAT_063ed1d4

namespace EngineEquipConsts
{
    // .data 0x063eb5cc-0x063eb5dc: the first five have compiled-in nonzero defaults; the rest
    // are zero-initialized .bss. All are INI-overridable by ReadConstants.
    float g_CruisingSpeed = 300.0f;
    float g_CruiseAccelTime = 5.0f;
    float g_CruiseDrag = 3.0f;
    float g_CruiseDisruptTime = 0.0f;
    float g_MaxDeltaFXThrottle = 0.1f;
    float g_MaxEngineFXThrottle = 0.9f;
    float g_ThrottleSteadyTime = 0.0f;
    float g_ThrottleAttenModRange = 0.0f;
    float g_DeltaThrottleAttenModChanging = 0.0f;
    float g_DeltaThrottleAttenModSteady = 0.0f;
    float g_CruiseSteadyTime = 0.0f;
    float g_DeltaCruiseAttenModSteady = 0.0f;
    float g_CruiseAttenModRange = 0.0f;
}

namespace ShieldEquipConsts
{
    float g_HullDamageFactor = 1.0f;
}

namespace ThrusterEquipConsts
{
    // Retail's static initializers LAB_0629d3c0 / LAB_0629d3e0 set these before ReadConstants
    // applies any ini override.
    IDString g_InteriorSoundName = {CreateID("interior_thruster_sound")};
    IDString g_ExteriorSoundName = {CreateID("exterior_thruster_sound")};
    float g_MaxVolumeForce = 20000.0f;
    float g_MinVolumeForce = 5000.0f;
    float g_InsideConeAngle = 60.0f;
    float g_OutsideConeAngle = 220.0f;
    float g_OutsideConeAttenuation = -10.0f;
}

namespace PhySys
{
    // Compiled-in retail defaults from .data 0x063eb318-0x063eb35c.
    float g_PhysicalSimRate = 16.0f;
    int g_MaxSpawnedMindistCount = 100;
    float g_AnomLimitsMaxVelocity = 1000.0f;
    float g_AnomLimitsMaxAngularVelocityPerPsi = 0.94247788f;
    double g_MaterialFriction = 0.1;
    double g_MaterialElasticity = 0.9;
    double g_MinTimeBetweenCollisions = 0.5;
    float g_RmgrLookAheadTimeWorld = 1.0f;
    float g_RmgrLookAheadMaxRadiusWorld = 5.0f;
    float g_RmgrLookAheadMinDistanceWorld = 100.0f;
    float g_RmgrLookAheadMaxDistanceWorld = 1000.0f;
    // CRT initializer LAB_06290890: DAT_0639c418 (2.1f) / PHYSICAL_SIM_RATE into DAT_063fc0f8.
    // The PE's zero-filled storage is not the runtime default.
    float g_RmgrLookAheadMinSecondsWorld = (float)((double)2.1f / g_PhysicalSimRate);
    float g_RmgrLookAheadTimeIntra = 0.5f;
    float g_RmgrLookAheadMaxRadiusIntra = 0.89999998f;
    float g_RmgrLookAheadMinDistanceIntra = 5.0f;
    float g_RmgrLookAheadMaxDistanceIntra = 50.0f;
    // CRT initializer LAB_062908b0 performs the same division for DAT_063fc0f4.
    float g_RmgrLookAheadMinSecondsIntra = (float)((double)2.1f / g_PhysicalSimRate);
}


// 0x06304990 ?ReadConstants@@YA_NPBD@Z. Path through GetFileSysPath with *DALib::g_DataFileSystem; an
// unopenable file returns false with no message; otherwise every block is read and true is
// returned (the reader is never closed explicitly, its destructor does it). The retail body is
// one long is_value chain per block; the port walks key tables per block, which tests the same
// names against the same destinations -- the order of is_value tests has no side effect.
bool __cdecl ReadConstants(char const* relPath)
{
    char fullPath[PATH_CHARS];
    GetFileSysPath(fullPath, relPath, DALib::g_DataFileSystem);

    INIReader reader;
    if (!reader.Open(fullPath, false))
        return false;

    FloatKey constantsFloats[] = {
        {"TestValue", &g_TestValue},
        {"COLLISION_DAMAGE_FACTOR", &g_CollisionDamageFactor},
        {"LOOT_OWNER_SAFE_TIME", &g_LootOwnerSafeTime},
        {"LOOT_UNSEEN_LIFE_TIME", &g_LootUnseenLifeTime},
        {"LOOT_UNSEEN_RADIUS", &g_LootUnseenRadius},
        {"MUSIC_CROSS_FADE_DELAY", &g_MusicCrossFadeDelay},
        {"JETTISONED_CARGO_VELOCITY", &g_JettisonedCargoVelocity},
        {"MUZZLE_CONE_ANGLE", &g_MuzzleConeAngle},
        {"FIRE_FAILED_DELAY", &g_FireFailedDelay},
        {"PLAYER_COLLISION_GROUP_HIT_PTS_SCALE", &g_PlayerCollisionGroupHitPtsScale},
        {"PLAYER_ATTACHED_EQUIP_HIT_PTS_SCALE", &g_PlayerAttachedEquipHitPtsScale},
    };
    UintKey constantsIDs[] = {
        {"SND_CARGO_JETTISONED", &g_SndCargoJettisoned.ID},
        {"FIRE_FAILED_SOUND", &g_FireFailedSound.ID},
    };
    IntKey constantsInts[] = {
        {"MAX_PLAYER_AMMO", &g_MaxPlayerAmmo},
    };

    FloatKey engineFloats[] = {
        {"CRUISING_SPEED", &EngineEquipConsts::g_CruisingSpeed},
        {"CRUISE_ACCEL_TIME", &EngineEquipConsts::g_CruiseAccelTime},
        {"CRUISE_DRAG", &EngineEquipConsts::g_CruiseDrag},
        {"CRUISE_DISRUPT_TIME", &EngineEquipConsts::g_CruiseDisruptTime},
        {"MAX_DELTA_FX_THROTTLE", &EngineEquipConsts::g_MaxDeltaFXThrottle},
        {"MAX_ENGINE_FX_THROTTLE", &EngineEquipConsts::g_MaxEngineFXThrottle},
        {"THROTTLE_STEADY_TIME", &EngineEquipConsts::g_ThrottleSteadyTime},
        {"THROTTLE_ATTEN_MOD_RANGE", &EngineEquipConsts::g_ThrottleAttenModRange},
        {"DELTA_THROTTLE_ATTEN_MOD_CHANGING", &EngineEquipConsts::g_DeltaThrottleAttenModChanging},
        {"DELTA_THROTTLE_ATTEN_MOD_STEADY", &EngineEquipConsts::g_DeltaThrottleAttenModSteady},
        {"CRUISE_STEADY_TIME", &EngineEquipConsts::g_CruiseSteadyTime},
        {"DELTA_CRUISE_ATTEN_MOD_STEADY", &EngineEquipConsts::g_DeltaCruiseAttenModSteady},
        {"CRUISE_ATTEN_MOD_RANGE", &EngineEquipConsts::g_CruiseAttenModRange},
    };

    FloatKey shieldFloats[] = {
        {"HULL_DAMAGE_FACTOR", &ShieldEquipConsts::g_HullDamageFactor},
    };

    FloatKey thrusterFloats[] = {
        {"MAX_VOLUME_FORCE", &ThrusterEquipConsts::g_MaxVolumeForce},
        {"MIN_VOLUME_FORCE", &ThrusterEquipConsts::g_MinVolumeForce},
        {"INSIDE_CONE_ANGLE", &ThrusterEquipConsts::g_InsideConeAngle},
        {"OUTSIDE_CONE_ANGLE", &ThrusterEquipConsts::g_OutsideConeAngle},
        {"OUTSIDE_CONE_ATTENUATION", &ThrusterEquipConsts::g_OutsideConeAttenuation},
    };
    // The two thruster sound keys are ID_String, so their id field is what the loader fills.
    UintKey thrusterIDs[] = {
        {"INTERIOR_SOUND_NAME", &ThrusterEquipConsts::g_InteriorSoundName.ID},
        {"EXTERIOR_SOUND_NAME", &ThrusterEquipConsts::g_ExteriorSoundName.ID},
    };

    FloatKey phyFloats[] = {
        {"PHYSICAL_SIM_RATE", &PhySys::g_PhysicalSimRate},
        {"ANOM_LIMITS_MAX_VELOCITY", &PhySys::g_AnomLimitsMaxVelocity},
        {"ANOM_LIMITS_MAX_ANGULAR_VELOCITY_PER_PSI", &PhySys::g_AnomLimitsMaxAngularVelocityPerPsi},
        {"RMGR_LOOK_AHEAD_TIME_WORLD", &PhySys::g_RmgrLookAheadTimeWorld},
        {"RMGR_LOOK_AHEAD_MAX_RADIUS_WORLD", &PhySys::g_RmgrLookAheadMaxRadiusWorld},
        {"RMGR_LOOK_AHEAD_MIN_DISTANCE_WORLD", &PhySys::g_RmgrLookAheadMinDistanceWorld},
        {"RMGR_LOOK_AHEAD_MAX_DISTANCE_WORLD", &PhySys::g_RmgrLookAheadMaxDistanceWorld},
        {"RMGR_LOOK_AHEAD_MIN_SECONDS_WORLD", &PhySys::g_RmgrLookAheadMinSecondsWorld},
        {"RMGR_LOOK_AHEAD_TIME_INTRA", &PhySys::g_RmgrLookAheadTimeIntra},
        {"RMGR_LOOK_AHEAD_MAX_RADIUS_INTRA", &PhySys::g_RmgrLookAheadMaxRadiusIntra},
        {"RMGR_LOOK_AHEAD_MIN_DISTANCE_INTRA", &PhySys::g_RmgrLookAheadMinDistanceIntra},
        {"RMGR_LOOK_AHEAD_MAX_DISTANCE_INTRA", &PhySys::g_RmgrLookAheadMaxDistanceIntra},
        {"RMGR_LOOK_AHEAD_MIN_SECONDS_INTRA", &PhySys::g_RmgrLookAheadMinSecondsIntra},
        {"DEFAULT_LINEAR_DAMPING", &PhySys::g_DefaultLinearDamping},
        {"GOLEM_CHILD_MASS", &PhySys::g_GolemChildMass},
        {"GOLEM_CHILD_LINEAR_DAMP", &PhySys::g_GolemChildLinearDamp},
        {"GOLEM_MAX_DELTA_POSITION", &PhySys::g_GolemMaxDeltaPosition},
        {"GOLEM_DELTA_ORIENTATION", &PhySys::g_GolemDeltaOrientation},
        {"GOLEM_MAX_TORQUE", &PhySys::g_GolemMaxTorque},
        {"GOLEM_FORCE_FACTOR", &PhySys::g_GolemForceFactor},
        {"GOLEM_DAMP_FACTOR", &PhySys::g_GolemDampFactor},
        {"GOLEM_TORQUE_FACTOR", &PhySys::g_GolemTorqueFactor},
        {"GOLEM_ANGULAR_DAMP_FACTOR", &PhySys::g_GolemAngularDampFactor},
        {"RC_MAX_DELTA_POSITION", &PhySys::g_RcMaxDeltaPosition},
        {"RC_MAX_DELTA_ORIENTATION", &PhySys::g_RcMaxDeltaOrientation},
    };
    DoubleKey phyDoubles[] = {
        {"MATERIAL_FRICTION", &PhySys::g_MaterialFriction},
        {"MATERIAL_ELASTICITY", &PhySys::g_MaterialElasticity},
        {"MIN_TIME_BETWEEN_COLLISIONS", &PhySys::g_MinTimeBetweenCollisions},
    };
    IntKey phyInts[] = {
        {"MAX_SPAWNED_MINDIST_COUNT", &PhySys::g_MaxSpawnedMindistCount},
    };

    FloatKey commFloats[] = {
        {"COMM_PLAYER_FAR_DIST", &g_CommPlayerFarDist},
        {"COMM_PLAYER_FAR_DIST_ATTEN", &g_CommPlayerFarDistAtten},
        {"CHATTER_MAX_DIST", &g_ChatterMaxDist},
        {"CHATTER_MAX_DIST_ATTEN", &g_ChatterMaxDistAtten},
        {"CHATTER_START_ATTEN", &g_ChatterStartAtten},
        {"WALLA_MAX_DIST", &g_WallaMaxDist},
        {"WALLA_MAX_DIST_ATTEN", &g_WallaMaxDistAtten},
        {"WALLA_START_ATTEN", &g_WallaStartAtten},
    };
    IntKey commInts[] = {
        {"COMM_CONFLICT_PRIORITY_CUTOFF", &g_CommConflictPriorityCutoff},
        {"WALLA_PRIORITY_CUTOFF", &g_WallaPriorityCutoff},
    };

    while (reader.ReadHeader())
    {
        if (reader.IsHeader("Constants"))
        {
            while (reader.ReadValue())
            {
                if (reader.IsValue("TestString"))
                {
                    // A null value empties the string.
                    char const* const text = reader.GetValueString();
                    if (text == nullptr)
                    {
                        g_TestString.Length = 0;
                        g_TestString.Text[0] = '\0';
                    }
                    else
                    {
                        g_TestString.Length = CopyBounded(g_TestString.Text, 0x80, text);
                    }
                    continue;
                }
                if (ApplyFloatKey(reader, constantsFloats, sizeof(constantsFloats) / sizeof(constantsFloats[0])))
                    continue;
                if (ApplyUintCreateID(reader, constantsIDs, sizeof(constantsIDs) / sizeof(constantsIDs[0])))
                    continue;
                if (ApplyIntFtol(reader, constantsInts, sizeof(constantsInts) / sizeof(constantsInts[0])))
                    continue;
                DumpUnknownConstant(reader, 0x86);
            }
        }
        else if (reader.IsHeader("EngineEquipConsts"))
        {
            while (reader.ReadValue())
            {
                if (ApplyFloatKey(reader, engineFloats, sizeof(engineFloats) / sizeof(engineFloats[0])))
                    continue;
                DumpUnknownConstant(reader, 0x9f);
            }
        }
        else if (reader.IsHeader("ShieldEquipConsts"))
        {
            while (reader.ReadValue())
            {
                if (ApplyFloatKey(reader, shieldFloats, sizeof(shieldFloats) / sizeof(shieldFloats[0])))
                    continue;
                DumpUnknownConstant(reader, 0xa8);
            }
        }
        else if (reader.IsHeader("ThrusterEquipConsts"))
        {
            while (reader.ReadValue())
            {
                if (ApplyUintCreateID(reader, thrusterIDs, sizeof(thrusterIDs) / sizeof(thrusterIDs[0])))
                    continue;
                if (ApplyFloatKey(reader, thrusterFloats, sizeof(thrusterFloats) / sizeof(thrusterFloats[0])))
                    continue;
                DumpUnknownConstant(reader, 0xb8);
            }
        }
        else if (reader.IsHeader("PhySysConsts"))
        {
            while (reader.ReadValue())
            {
                if (reader.IsValue("DEFAULT_ANGULAR_DAMPING"))
                {
                    PhySys::g_DefaultAngularDamping.x = reader.GetValueFloat(0);
                    PhySys::g_DefaultAngularDamping.y = reader.GetValueFloat(1);
                    PhySys::g_DefaultAngularDamping.z = reader.GetValueFloat(2);
                    continue;
                }
                if (reader.IsValue("GOLEM_CHILD_ANGULAR_DAMP"))
                {
                    PhySys::g_GolemChildAngularDamp.x = reader.GetValueFloat(0);
                    PhySys::g_GolemChildAngularDamp.y = reader.GetValueFloat(1);
                    PhySys::g_GolemChildAngularDamp.z = reader.GetValueFloat(2);
                    continue;
                }
                if (reader.IsValue("GOLEM_MAX_TRANSLATION_FORCE"))
                {
                    PhySys::g_GolemMaxTranslationForce.x = reader.GetValueFloat(0);
                    PhySys::g_GolemMaxTranslationForce.y = reader.GetValueFloat(1);
                    PhySys::g_GolemMaxTranslationForce.z = reader.GetValueFloat(2);
                    continue;
                }
                if (ApplyFloatKey(reader, phyFloats, sizeof(phyFloats) / sizeof(phyFloats[0])))
                    continue;
                if (ApplyDoubleKey(reader, phyDoubles, sizeof(phyDoubles) / sizeof(phyDoubles[0])))
                    continue;
                if (ApplyIntFtol(reader, phyInts, sizeof(phyInts) / sizeof(phyInts[0])))
                    continue;
                DumpUnknownConstant(reader, 0xe8);
            }
        }
        else if (reader.IsHeader("CommConsts"))
        {
            while (reader.ReadValue())
            {
                if (ApplyFloatKey(reader, commFloats, sizeof(commFloats) / sizeof(commFloats[0])))
                    continue;
                if (ApplyIntFtol(reader, commInts, sizeof(commInts) / sizeof(commInts[0])))
                    continue;
                DumpUnknownConstant(reader, 0xfa);
            }
        }
        else if (reader.IsHeader("CollisionConsts"))
        {
            Collision::Load(reader);
        }
    }

    return true;
}
