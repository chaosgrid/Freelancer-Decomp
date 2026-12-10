// pub::AI::Personality, the AI tuning record read from the personality ini files, with the use
// structs it is made of.
//
// Implemented in AI/Personality.cpp.
//
// Retail: Common.dll, class pub::AI::Personality.

#pragma once

#include "PubTypes.h"

namespace pub { namespace AI {

// ============================================================================
// Personality — AI personality configuration
// ============================================================================

// The sixteen use structs back to back, with no scalars of its own; operator= copies the
// whole record. No copy constructor is exported (the implicit bitwise copy serves);
// operator= is.
class COMMON_API Personality
{
public:
    // The toughness tiers, named after the EASIEST..HARDEST tokens Content's [JobBlock] loader
    // maps to 0..4.
    enum ToughnessType  // retail: TOUGHNESS_TYPE
    {
        TOUGHNESS_EASIEST = 0,
        TOUGHNESS_EASY = 1,
        TOUGHNESS_EQUAL = 2,
        TOUGHNESS_HARD = 3,
        TOUGHNESS_HARDEST = 4,
    };

    // Field names of the *UseStruct / *ReactionStruct members are the [<Name>Block] keys
    // Content's pilot-personality loaders store into them. Angles are radians (the loader
    // multiplies INI degrees by GDegToRad) unless noted. "*Weight<Dir>" fields are the
    // per-name weights of one "<key>, <NAME>, <weight>" key.

    // The [EvadeDodgeBlock] settings.
    struct COMMON_API EvadeDodgeUseStruct
    {
        float   EvadeActivateRange;
        float   EvadeDodgeStyleWeightWaggle;
        float   EvadeDodgeStyleWeightWaggleRandom;
        float   EvadeDodgeStyleWeightSlide;
        float   EvadeDodgeStyleWeightCorkscrew;
        float   EvadeDodgeConeAngle;                     // default pi/4
        float   EvadeDodgeConeAngleVariancePercent;
        float   EvadeDodgeWaggleAxisConeAngle;
        float   EvadeDodgeRollAngle;
        float   EvadeDodgeIntervalTime;
        float   EvadeDodgeIntervalTimeVariancePercent;
        float   EvadeDodgeDistance;
        float   EvadeDodgeTime;
        float   EvadeDodgeSlideThrottle;
        float   EvadeDodgeTurnThrottle;
        float   EvadeDodgeCorkscrewTurnThrottle;
        float   EvadeDodgeCorkscrewRollThrottle;
        uint8_t EvadeDodgeCorkscrewRollFlipDirection;
        // Three bytes of alignment padding follow; the constructor never writes them.
        float   EvadeDodgeDirectionWeightLeft;
        float   EvadeDodgeDirectionWeightRight;
        float   EvadeDodgeDirectionWeightUp;
        float   EvadeDodgeDirectionWeightDown;

        EvadeDodgeUseStruct();
        EvadeDodgeUseStruct& operator=(EvadeDodgeUseStruct const& other);
    };

    // The [EvadeBreakBlock] settings.
    struct COMMON_API EvadeBreakUseStruct
    {
        float EvadeBreakTime;
        float EvadeBreakIntervalTime;
        float EvadeBreakAfterburnerDelay;
        float EvadeBreakAfterburnerDelayVariancePercent;
        float EvadeBreakDirectionWeightLeft;
        float EvadeBreakDirectionWeightRight;
        float EvadeBreakDirectionWeightUp;
        float EvadeBreakDirectionWeightDown;
        float EvadeBreakRollThrottle;
        float EvadeBreakTurnThrottle;
        float EvadeBreakStyleWeightSideways;
        float EvadeBreakStyleWeightOutrun;
        float EvadeBreakStyleWeightReverse;
        float EvadeBreakAttemptReverseTime;
        float EvadeBreakReverseDistance;

        EvadeBreakUseStruct();
        EvadeBreakUseStruct& operator=(EvadeBreakUseStruct const& other);
    };

    // The [BuzzHeadTowardBlock] settings.
    struct COMMON_API BuzzHeadTowardUseStruct
    {
        float   BuzzMaxTimeToHeadAway;
        float   BuzzHeadTowardStyleWeightStraightTo;
        float   BuzzHeadTowardStyleWeightSlide;
        float   BuzzHeadTowardStyleWeightWaggle;
        float   BuzzMinDistanceToHeadToward;
        float   BuzzMinDistanceToHeadTowardVariancePercent;
        float   BuzzHeadTowardEngineThrottle;
        float   BuzzHeadTowardTurnThrottle;
        float   BuzzHeadTowardRollThrottle;
        uint8_t BuzzHeadTowardRollFlipDirection;
        // Three bytes of alignment padding follow.
        float   BuzzDodgeDirectionWeightLeft;
        float   BuzzDodgeDirectionWeightRight;
        float   BuzzDodgeDirectionWeightUp;
        float   BuzzDodgeDirectionWeightDown;
        float   BuzzDodgeTurnThrottle;
        float   BuzzDodgeConeAngle;                          // default pi/4
        float   BuzzDodgeConeAngleVariancePercent;
        float   BuzzDodgeWaggleAxisConeAngle;
        float   BuzzDodgeRollAngle;
        float   BuzzDodgeIntervalTime;
        float   BuzzDodgeIntervalTimeVariancePercent;
        float   BuzzSlideThrottle;
        float   BuzzSlideIntervalTime;
        float   BuzzSlideIntervalTimeVariancePercent;

        BuzzHeadTowardUseStruct();
        BuzzHeadTowardUseStruct& operator=(BuzzHeadTowardUseStruct const& other);
    };

    // The [BuzzPassByBlock] settings.
    struct COMMON_API BuzzPassByUseStruct
    {
        float   BuzzPassByStyleWeightStraightBy;
        float   BuzzPassByStyleWeightBreakAway;
        float   BuzzPassByStyleWeightEngineKill;
        float   BuzzDistanceToPassBy;
        float   BuzzPassByTime;
        uint8_t BuzzDropBombOnPassBy;
        // Three bytes of alignment padding follow.
        float   BuzzBreakDirectionWeightLeft;
        float   BuzzBreakDirectionWeightRight;
        float   BuzzBreakDirectionWeightUp;
        float   BuzzBreakDirectionWeightDown;
        float   BuzzBreakDirectionConeAngle;       // the INI value as is (no GDegToRad)
        float   BuzzBreakTurnThrottle;
        float   BuzzPassByRollThrottle;

        BuzzPassByUseStruct();
        BuzzPassByUseStruct& operator=(BuzzPassByUseStruct const& other);
    };

    // The [TrailBlock] settings.
    struct COMMON_API TrailUseStruct
    {
        float   TrailLockConeAngle;       // default pi/6
        float   TrailBreakTime;
        float   TrailMinNoLockTime;
        float   TrailBreakRollThrottle;
        uint8_t TrailBreakAfterburner;
        // Three bytes of alignment padding follow.
        float   TrailMaxTurnThrottle;
        float   TrailDistance;

        TrailUseStruct();
        TrailUseStruct& operator=(TrailUseStruct const& other);
    };

    // The [StrafeBlock] settings.
    struct COMMON_API StrafeUseStruct
    {
        float StrafeRunAwayDistance;
        float StrafeAttackThrottle;
        float StrafeTurnThrottle;

        StrafeUseStruct();
        StrafeUseStruct& operator=(StrafeUseStruct const& other);
    };

    // The [EngineKillBlock] settings.
    struct COMMON_API EngineKillUseStruct
    {
        float EngineKillSearchTime;
        float EngineKillFaceTime;
        float EngineKillUseAfterburner;      // TRUE/FALSE stored as 1.0f/0.0f
        float EngineKillAfterburnerTime;
        float EngineKillMaxTargetDistance;

        EngineKillUseStruct();
        EngineKillUseStruct& operator=(EngineKillUseStruct const& other);
    };

    // The [RepairBlock] settings.
    struct COMMON_API RepairUseStruct
    {
        float UseShieldRepairPreDelay;
        float UseShieldRepairAtDamagePercent;
        float UseShieldRepairPostDelay;
        float UseHullRepairPreDelay;
        float UseHullRepairAtDamagePercent;
        float UseHullRepairPostDelay;

        RepairUseStruct();
        RepairUseStruct& operator=(RepairUseStruct const& other);
    };

    // The [GunBlock] settings.
    struct COMMON_API GunUseStruct
    {
        // The values of GunFireStyle, the "fire_style" keywords.
        enum FireStyle
        {
            FIRE_STYLE_MULTIPLE = 0,
            FIRE_STYLE_SINGLE = 1,
        };
        int32_t GunFireStyle;                                // "fire_style": MULTIPLE, anything else SINGLE
        float   GunFireIntervalTime;
        float   GunFireIntervalVariancePercent;
        float   GunFireBurstIntervalTime;
        float   GunFireBurstIntervalVariancePercent;
        float   GunFireNoBurstIntervalTime;
        float   GunFireAccuracyConeAngle;
        float   GunFireAccuracyPower;
        float   GunFireAccuracyPowerNpc;
        float   GunRangeThreshold;
        float   GunRangeThresholdVariancePercent;
        float   GunTargetPointSwitchTime;
        float   AutoTurretIntervalTime;
        float   AutoTurretBurstIntervalTime;
        float   AutoTurretNoBurstIntervalTime;
        float   AutoTurretBurstIntervalVariancePercent;

        GunUseStruct();
        GunUseStruct& operator=(GunUseStruct const& other);
    };

    // The [MineBlock] settings.
    struct COMMON_API MineUseStruct
    {
        float MineLaunchInterval;
        float MineLaunchConeAngle;   // default pi/8
        float MineLaunchRange;

        MineUseStruct();
        MineUseStruct& operator=(MineUseStruct const& other);
    };

    // The [MissileBlock] settings.
    struct COMMON_API MissileUseStruct
    {
        float   MissileLaunchRange;
        uint8_t MissileLaunchAllowOutOfRange;
        // Three bytes of alignment padding follow.
        float   MissileLaunchIntervalTime;
        float   MissileLaunchIntervalVariancePercent;
        float   MissileLaunchConeAngle;                 // default pi/8
        float   AntiCruiseMissileMinDistance;
        float   AntiCruiseMissileMaxDistance;
        float   AntiCruiseMissilePreFireDelay;
        float   AntiCruiseMissileIntervalTime;

        MissileUseStruct();
        MissileUseStruct& operator=(MissileUseStruct const& other);
    };

    // The [DamageReactionBlock] settings. operator= copies all seventeen floats, but the
    // original constructor writes only the first fifteen and leaves Field3C and Field40 unset;
    // here they start at zero. No loader key writes them and nothing reads them; their purpose
    // is not known.
    struct COMMON_API DamageReactionStruct
    {
        float EvadeBreakDamageTriggerPercent;
        float EvadeDodgeMoreDamageTriggerPercent;
        float DropMinesDamageTriggerPercent;
        float DropMinesDamageTriggerTime;
        float EngineKillFaceDamageTriggerPercent;
        float EngineKillFaceDamageTriggerTime;
        float RollDamageTriggerPercent;
        float RollDamageTriggerTime;
        float AfterburnerDamageTriggerPercent;
        float AfterburnerDamageTriggerTime;
        float BrakeReverseDamageTriggerPercent;
        float FireMissilesDamageTriggerPercent;
        float FireMissilesDamageTriggerTime;
        float FireGunsDamageTriggerPercent;
        float FireGunsDamageTriggerTime;
        float Field3C;
        float Field40;

        DamageReactionStruct();
        DamageReactionStruct& operator=(DamageReactionStruct const& other);
    };

    // The [MissileReactionBlock] settings.
    struct COMMON_API MissileReactionStruct
    {
        float EvadeBreakMissileReactionTime;
        float EvadeSlideMissileReactionTime;
        float EvadeAfterburnMissileReactionTime;
        float EvadeMissileDistance;

        MissileReactionStruct();
        MissileReactionStruct& operator=(MissileReactionStruct const& other);
    };

    // The [CountermeasureBlock] settings (Content reads them inline).
    struct COMMON_API CountermeasureUseStruct
    {
        float CountermeasureActiveTime;
        float CountermeasureUnactiveTime;

        CountermeasureUseStruct();
        CountermeasureUseStruct& operator=(CountermeasureUseStruct const& other);
    };

    // The [FormationBlock] settings.
    struct COMMON_API FormationUseStruct
    {
        float    ForceAttackFormationActiveTime;
        float    ForceAttackFormationUnactiveTime;
        float    BreakFormationDamageTriggerPercent;
        float    BreakFormationDamageTriggerTime;
        float    BreakApartFormationDamageTriggerPercent;
        float    BreakApartFormationDamageTriggerTime;
        float    BreakFormationMissileReactionTime;
        float    BreakApartFormationMissileReactionTime;
        // The bytes between the uint8_t fields and the next float are alignment
        // padding: the ctor never writes them.
        uint8_t  BreakApartFormationOnBuzzHeadToward;
        float    BreakFormationOnBuzzHeadTowardTime;
        uint8_t  RegroupFormationOnBuzzHeadToward;
        uint8_t  BreakApartFormationOnBuzzPassBy;
        float    BreakFormationOnBuzzPassByTime;
        uint8_t  RegroupFormationOnBuzzPassBy;
        uint8_t  BreakApartFormationOnEvadeDodge;
        float    BreakFormationOnEvadeDodgeTime;
        uint8_t  RegroupFormationOnEvadeDodge;
        uint8_t  BreakApartFormationOnEvadeBreak;
        float    BreakFormationOnEvadeBreakTime;
        uint8_t  RegroupFormationOnEvadeBreak;
        // 0 BREAK_AWAY_FROM_CENTER, 1 ..._AFTERBURNER, 2 BRAKE_REVERSE, 3 OUTRUN, 5 NOTHING.
        int32_t  FormationExitMode;
        float    FormationExitTopTurnBreakAwayThrottle;
        float    FormationExitRollOutrunThrottle;
        float    FormationExitMaxTime;
        uint8_t  LeaderMakesMeTougher;

        FormationUseStruct();
        FormationUseStruct& operator=(FormationUseStruct const& other);
    };

    // The [JobBlock] settings. The toughness fields hold a ToughnessType (unknown text gives
    // TOUGHNESS_EQUAL).
    struct COMMON_API JobStruct
    {
        // The bits of LootPreferenceMask, the "loot_preference" keywords LT_COMMODITIES /
        // LT_EQUIPMENT / LT_POTIONS (LT_ALL sets all three, LT_NONE none).
        enum LootPreference
        {
            LOOT_PREF_COMMODITIES = 1,
            LOOT_PREF_EQUIPMENT = 2,
            LOOT_PREF_POTIONS = 4,
            LOOT_PREF_ALL = 7,
        };

        // The values of AttackPreference::ShipClass, named as the [JobBlock] class keywords
        // (Content's table): ATTACK_CLASS_END ends the record list.
        enum AttackClass
        {
            ATTACK_CLASS_FIGHTER = 0,
            ATTACK_CLASS_FREIGHTER = 1,
            ATTACK_CLASS_TRANSPORT = 2,
            ATTACK_CLASS_GUNBOAT = 3,
            ATTACK_CLASS_CRUISER = 4,
            ATTACK_CLASS_CAPITAL = 5,
            ATTACK_CLASS_TRADELANE = 6,
            ATTACK_CLASS_JUMPGATE = 7,
            ATTACK_CLASS_WEAPONS_PLATFORM = 8,
            ATTACK_CLASS_DESTROYABLE_DEPOT = 9,
            ATTACK_CLASS_SOLAR = 10,
            ATTACK_CLASS_ANYTHING = 11,
            ATTACK_CLASS_END = 12,
        };

        // AttackPreference::WeaponFlags, the weapon keywords of "attack_preference".
        enum AttackWeapon
        {
            ATTACK_WEAPON_GUNS = 1,
            ATTACK_WEAPON_GUIDED = 2,
            ATTACK_WEAPON_UNGUIDED = 4,
            ATTACK_WEAPON_TORPEDO = 8,
        };

        // AttackSubtargetOrder entries, named as the "attack_subtarget_order" keywords;
        // ATTACK_SUBTARGET_END ends the list.
        enum AttackSubtarget
        {
            ATTACK_SUBTARGET_GUNS = 0,
            ATTACK_SUBTARGET_TURRETS = 1,
            ATTACK_SUBTARGET_LAUNCHERS = 2,
            ATTACK_SUBTARGET_TOWERS = 3,
            ATTACK_SUBTARGET_ENGINES = 4,
            ATTACK_SUBTARGET_HULL = 5,
            ATTACK_SUBTARGET_ANYTHING = 6,
            ATTACK_SUBTARGET_END = 7,
        };

        // FieldTargetingMode, named as the "field_targeting" keywords (unknown text gives
        // FIELD_TARGETING_LOW_DENSITY): the highest zone density tier in which targeting still runs normally.
        enum FieldTargeting
        {
            FIELD_TARGETING_NEVER = 0,
            FIELD_TARGETING_LOW_DENSITY = 1,
            FIELD_TARGETING_HIGH_DENSITY = 2,
            FIELD_TARGETING_ALWAYS = 3,
        };
        // One "attack_preference" / "attack_order" record: an AttackClass (ATTACK_CLASS_END
        // terminates the list), a range and an AttackWeapon mask. The type name is the port's.
        struct AttackPreference
        {
            int32_t  ShipClass;
            float    Range;
            uint32_t WeaponFlags;
        };

        // The selector GetRangeThresholdValue maps to a range: 1 -> 3333.33, 2 -> 1666.67,
        // else 5000; CTargetManager applies the same 5000 x 2/3 / 1/3 tiers to the target
        // proximity limit. No [JobBlock] key writes it.
        int32_t  RangeThreshold;
        int32_t  SceneToughnessThreshold;
        int32_t  TargetToughnessPreference;
        // CTargetManager fires CombatDriftEvent once the owner is this far from its
        // attack anchor. Content recognises "combat_drift_distance" in [JobBlock] but never
        // stores it, so the ctor default always applies.
        float    CombatDriftDistance;
        // Twelve records plus the terminator record. The original constructor writes record 0 =
        // {ATTACK_CLASS_ANYTHING, 5000.0, all four AttackWeapon bits} and record 1's class =
        // ATTACK_CLASS_END only; here the rest starts at zero.
        AttackPreference AttackPreferences[13];
        // "attack_subtarget_order" entries (AttackSubtarget), terminated by ATTACK_SUBTARGET_END.
        // The original constructor writes {ATTACK_SUBTARGET_ANYTHING, ATTACK_SUBTARGET_END};
        // here the rest starts at zero.
        int32_t  AttackSubtargetOrder[8];
        uint8_t  WaitForLeaderTarget;      // unset by the original constructor; zero here
        float    MaximumLeaderTargetDistance;
        int32_t  FieldTargetingMode;            // FieldTargeting, default FIELD_TARGETING_ALWAYS
        int32_t  LootPreferenceMask;            // LootPreference bits
        int32_t  LootFleeThreshold;
        // ScanForCargoCount / ScanForCargo: the faction's "scan_for_cargo" archetype ids; the
        // loot behavior matches a commodity's good id against them.
        int32_t  ScanForCargoCount;
        uint32_t ScanForCargo[16];          // unset by the original constructor; zero here
        int32_t  FleeSceneThreatStyle;
        float    FleeWhenHullDamagedPercent;
        uint8_t  FleeWhenLeaderFleesStyle;
        uint8_t  FleeNoWeaponsStyle;
        uint8_t  AllowPlayerTargeting;
        // Seeded from SCAN_CHANCE_DEFAULT; Content's PatrolGuides compares it
        // against that sentinel before using it as the scan chance.
        float    ScanChance;
        uint8_t  ForceAttackFormation;
        uint8_t  ForceAttackFormationSet;  // set to 1 with the key

        JobStruct();
        JobStruct& operator=(JobStruct const& other);
    };

    EvadeDodgeUseStruct     EvadeDodgeParams;
    EvadeBreakUseStruct     EvadeBreakParams;
    BuzzHeadTowardUseStruct BuzzHeadParams;
    BuzzPassByUseStruct     BuzzPassParams;
    TrailUseStruct          TrailParams;
    StrafeUseStruct         StrafeParams;
    EngineKillUseStruct     EngineKillParams;
    RepairUseStruct         RepairParams;
    GunUseStruct            GunParams;
    MineUseStruct           MineParams;
    MissileUseStruct        MissileParams;
    DamageReactionStruct    DamageReaction;
    MissileReactionStruct   MissileReaction;
    CountermeasureUseStruct CMParams;
    FormationUseStruct      FormationParams;
    JobStruct               JobParams;

    Personality();
    Personality& operator=(Personality const& other);

    float GetToughnessRatio(ToughnessType type);  // retail: get_toughness_ratio
    // Nothing calls it.
    float GetRangeThresholdValue();  // retail: get_range_threshold_value

    // -1.0f, the "not set" sentinel the JobStruct constructor stores into JobStruct::ScanChance.
    static float const SCAN_CHANCE_DEFAULT;
};

}} // namespace pub::AI
