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

// Personality — Common.dll.c 0x7AA30. Exactly these 16 sub-structs back to back, no gaps
// and no top-level scalars: operator= (0x488B0) flat-copies 0xF6 dwords = 0x3D8 bytes.
// Several sub-structs are inlined into the outer ctor; their offsets were matched against
// their standalone ctors. A class in retail (mangled `V`); its nested *Struct members are
// structs. No copy ctor is exported (implicit bitwise copy); operator= is.
class COMMON_API Personality
{
public:
    // Nested in retail: get_toughness_ratio takes `W4TOUGHNESS_TYPE@123@`. Named after the
    // EASIEST..HARDEST tokens Content's [JobBlock] loader maps to 0..4.
    enum ToughnessType  // retail: TOUGHNESS_TYPE
    {
        TOUGHNESS_EASIEST = 0,
        TOUGHNESS_EASY = 1,
        TOUGHNESS_EQUAL = 2,
        TOUGHNESS_HARD = 3,
        TOUGHNESS_HARDEST = 4,
    };

    // Field names of the *UseStruct / *ReactionStruct members are the [<Name>Block] keys
    // Content's pilot-personality loaders (FUN_06f3a2d0 .. FUN_06f3bb00) store at each
    // offset; the second column is the ctor default. Angles are radians (the loader
    // multiplies INI degrees by GDegToRad) unless noted. "*Weight<Dir>" fields are the
    // per-name weights of one "<key>, <NAME>, <weight>" key.

    // EvadeDodgeUseStruct — Common.dll.c 0x7A5B0; [EvadeDodgeBlock] (Content 06f3a2d0)
    // Retail size 0x58.
    struct COMMON_API EvadeDodgeUseStruct
    {
        float   EvadeActivateRange;
        float   EvadeDodgeStyleWeightWaggle;
        float   EvadeDodgeStyleWeightWaggleRandom;
        float   EvadeDodgeStyleWeightSlide;
        float   EvadeDodgeStyleWeightCorkscrew;
        float   EvadeDodgeConeAngle;                     // +0x14  pi/4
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
        // +0x45..+0x47 alignment padding: the ctor never writes it.
        float   EvadeDodgeDirectionWeightLeft;
        float   EvadeDodgeDirectionWeightRight;
        float   EvadeDodgeDirectionWeightUp;
        float   EvadeDodgeDirectionWeightDown;

        EvadeDodgeUseStruct();
        EvadeDodgeUseStruct& operator=(EvadeDodgeUseStruct const& other);
    };

    // EvadeBreakUseStruct — Common.dll.c 0x7A620; also inlined at Personality +0x58;
    // [EvadeBreakBlock] (Content 06f3a690)
    // Retail size 0x3c.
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

    // BuzzHeadTowardUseStruct — Common.dll.c 0x7A670; also inlined at Personality +0x94;
    // [BuzzHeadTowardBlock] (Content 06f3a940)
    // Retail size 0x60.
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
        // +0x25..+0x27 alignment padding
        float   BuzzDodgeDirectionWeightLeft;
        float   BuzzDodgeDirectionWeightRight;
        float   BuzzDodgeDirectionWeightUp;
        float   BuzzDodgeDirectionWeightDown;
        float   BuzzDodgeTurnThrottle;
        float   BuzzDodgeConeAngle;                          // +0x3C  pi/4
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

    // BuzzPassByUseStruct — Common.dll.c 0x7A6E0; also inlined at Personality +0xF4;
    // [BuzzPassByBlock] (Content 06f3ad40)
    // Retail size 0x34.
    struct COMMON_API BuzzPassByUseStruct
    {
        float   BuzzPassByStyleWeightStraightBy;
        float   BuzzPassByStyleWeightBreakAway;
        float   BuzzPassByStyleWeightEngineKill;
        float   BuzzDistanceToPassBy;
        float   BuzzPassByTime;
        uint8_t BuzzDropBombOnPassBy;
        // +0x15..+0x17 alignment padding
        float   BuzzBreakDirectionWeightLeft;
        float   BuzzBreakDirectionWeightRight;
        float   BuzzBreakDirectionWeightUp;
        float   BuzzBreakDirectionWeightDown;
        float   BuzzBreakDirectionConeAngle;       // +0x28  0.0    INI value as is (no GDegToRad)
        float   BuzzBreakTurnThrottle;
        float   BuzzPassByRollThrottle;

        BuzzPassByUseStruct();
        BuzzPassByUseStruct& operator=(BuzzPassByUseStruct const& other);
    };

    // TrailUseStruct — Common.dll.c 0x7A720; also inlined at Personality +0x128;
    // [TrailBlock] (Content 06f3b030)
    // Retail size 0x1c.
    struct COMMON_API TrailUseStruct
    {
        float   TrailLockConeAngle;       // +0x00  pi/6
        float   TrailBreakTime;
        float   TrailMinNoLockTime;
        float   TrailBreakRollThrottle;
        uint8_t TrailBreakAfterburner;
        // +0x11..+0x13 alignment padding
        float   TrailMaxTurnThrottle;
        float   TrailDistance;

        TrailUseStruct();
        TrailUseStruct& operator=(TrailUseStruct const& other);
    };

    // StrafeUseStruct — Common.dll.c 0x7A750; also inlined at Personality +0x144;
    // [StrafeBlock] (Content 06f3b190)
    // Retail size 0xc.
    struct COMMON_API StrafeUseStruct
    {
        float StrafeRunAwayDistance;
        float StrafeAttackThrottle;
        float StrafeTurnThrottle;

        StrafeUseStruct();
        StrafeUseStruct& operator=(StrafeUseStruct const& other);
    };

    // EngineKillUseStruct — Common.dll.c 0x7A770; also inlined at Personality +0x150;
    // [EngineKillBlock] (Content 06f3b240)
    // Retail size 0x14.
    struct COMMON_API EngineKillUseStruct
    {
        float EngineKillSearchTime;
        float EngineKillFaceTime;
        float EngineKillUseAfterburner;      // +0x08  0.0    TRUE/FALSE stored as 1.0f/0.0f (FILD)
        float EngineKillAfterburnerTime;
        float EngineKillMaxTargetDistance;

        EngineKillUseStruct();
        EngineKillUseStruct& operator=(EngineKillUseStruct const& other);
    };

    // RepairUseStruct — Common.dll.c 0x7A7A0; also inlined at Personality +0x164;
    // [RepairBlock] (Content 06f3b370)
    // Retail size 0x18.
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

    // GunUseStruct — Common.dll.c 0x7A7D0; also inlined at Personality +0x17C;
    // [GunBlock] (Content 06f3b470)
    // Retail size 0x40.
    struct COMMON_API GunUseStruct
    {
        // The values of fireStyle, the "fire_style" keywords.
        enum FireStyle
        {
            FIRE_STYLE_MULTIPLE = 0,
            FIRE_STYLE_SINGLE = 1,
        };
        int32_t GunFireStyle;                                // +0x00  0    "fire_style": 0 MULTIPLE, 1 anything else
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

    // MineUseStruct — Common.dll.c 0x7A830; also inlined at Personality +0x1BC;
    // [MineBlock] (Content 06f3b6c0)
    // Retail size 0xc.
    struct COMMON_API MineUseStruct
    {
        float MineLaunchInterval;
        float MineLaunchConeAngle;   // +0x04  pi/8
        float MineLaunchRange;

        MineUseStruct();
        MineUseStruct& operator=(MineUseStruct const& other);
    };

    // MissileUseStruct — Common.dll.c 0x7A850; also inlined at Personality +0x1C8;
    // [MissileBlock] (Content 06f3b770)
    // Retail size 0x24.
    struct COMMON_API MissileUseStruct
    {
        float   MissileLaunchRange;
        uint8_t MissileLaunchAllowOutOfRange;
        // +0x05..+0x07 alignment padding
        float   MissileLaunchIntervalTime;
        float   MissileLaunchIntervalVariancePercent;
        float   MissileLaunchConeAngle;                 // +0x10  pi/8
        float   AntiCruiseMissileMinDistance;
        float   AntiCruiseMissileMaxDistance;
        float   AntiCruiseMissilePreFireDelay;
        float   AntiCruiseMissileIntervalTime;

        MissileUseStruct();
        MissileUseStruct& operator=(MissileUseStruct const& other);
    };

    // DamageReactionStruct — Common.dll.c 0x7A890; also inlined at Personality +0x1EC;
    // [DamageReactionBlock] (Content 06f3b900). operator= (0x48850) copies 0x11 dwords but
    // the retail ctor writes only the first 15, leaving +0x3C/+0x40 uninitialized; the port
    // zero-initializes them. No loader key writes them (TODO: meaning).
    // Retail size 0x44.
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
        float Field3C;   // +0x3C  not written by retail ctor; copied by operator=; no loader key, no reader
        float Field40;   // +0x40  not written by retail ctor; copied by operator=; no loader key, no reader

        DamageReactionStruct();
        DamageReactionStruct& operator=(DamageReactionStruct const& other);
    };

    // MissileReactionStruct — Common.dll.c 0x7A8E0; also inlined at Personality +0x230;
    // [MissileReactionBlock] (Content 06f3bb00)
    // Retail size 0x10.
    struct COMMON_API MissileReactionStruct
    {
        float EvadeBreakMissileReactionTime;
        float EvadeSlideMissileReactionTime;
        float EvadeAfterburnMissileReactionTime;
        float EvadeMissileDistance;

        MissileReactionStruct();
        MissileReactionStruct& operator=(MissileReactionStruct const& other);
    };

    // CountermeasureUseStruct — Common.dll.c 0x7A900; also inlined at Personality +0x240;
    // [CountermeasureBlock] (read inline by Content at 06f3db9e / 06f3dbb9)
    // Retail size 0x8.
    struct COMMON_API CountermeasureUseStruct
    {
        float CountermeasureActiveTime;
        float CountermeasureUnactiveTime;

        CountermeasureUseStruct();
        CountermeasureUseStruct& operator=(CountermeasureUseStruct const& other);
    };

    // FormationUseStruct — ctor .text:062da910; also constructed at Personality +0x248.
    // [FormationBlock] (Content FUN_06f3bbd0).
    // Retail size 0x58.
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

    // JobStruct — ctor .text:062da980; also constructed at Personality +0x2A0; operator=
    // .text:062a8890 copies 0x4E dwords. [JobBlock] (Content FUN_06f3c190). The toughness
    // fields hold 0..4 (EASIEST..HARDEST, unknown text -> 2).
    // Retail size 0x138.
    struct COMMON_API JobStruct
    {
        // The bits of lootPreference, the "loot_preference" keywords LT_COMMODITIES /
        // LT_EQUIPMENT / LT_POTIONS (LT_ALL sets all three, LT_NONE none).
        enum LootPreference
        {
            LOOT_PREF_COMMODITIES = 1,
            LOOT_PREF_EQUIPMENT = 2,
            LOOT_PREF_POTIONS = 4,
            LOOT_PREF_ALL = 7,
        };

        // The values of AttackPreference::ShipClass, named as the [JobBlock] class keywords
        // (Content's table): 12 ends the record list.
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

        // attackSubtargetOrder entries, named as the "attack_subtarget_order" keywords; 7 ends the
        // list.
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

        // fieldTargeting, named as the "field_targeting" keywords (unknown text gives
        // LOW_DENSITY): the highest zone density tier in which targeting still runs normally.
        enum FieldTargeting
        {
            FIELD_TARGETING_NEVER = 0,
            FIELD_TARGETING_LOW_DENSITY = 1,
            FIELD_TARGETING_HIGH_DENSITY = 2,
            FIELD_TARGETING_ALWAYS = 3,
        };
        // One "attack_preference" / "attack_order" record (Content 06f3c9d8): ship class
        // (11 = ANYTHING; 12 terminates the list), range and weapon-type mask (1 GUNS,
        // 2 GUIDED, 4 UNGUIDED, 8 TORPEDO). The type name is the port's.
        // Retail size 0xc.
        struct AttackPreference
        {
            int32_t  ShipClass;
            float    Range;
            uint32_t WeaponFlags;
        };

        // +0x000  0. The selector get_range_threshold_value (062a87e0) maps to a range: 1 ->
        // 3333.33, 2 -> 1666.67, else 5000; TargetManager applies the same 5000 x 2/3 / 1/3
        // tiers to the target proximity limit (Sys+0x1824). No [JobBlock] key writes it.
        int32_t  RangeThreshold;
        int32_t  SceneToughnessThreshold;
        int32_t  TargetToughnessPreference;
        // +0x00C: TargetManager fires combat_drift_event once the owner is this far from its
        // attack anchor. Content recognises "combat_drift_distance" in [JobBlock] but never
        // stores it, so the ctor default always applies.
        float    CombatDriftDistance;
        // +0x010: 12 records plus the terminator record. The ctor writes record 0 =
        // {11, 5000.0, 0xF} and record 1's class = 12 only; the port zeroes the rest.
        AttackPreference AttackPreferences[13];
        // +0x0AC: "attack_subtarget_order" (0 GUNS .. 5 HULL, 6 ANYTHING), terminated by 7.
        // The ctor writes {6, 7}; the port zeroes the rest.
        int32_t  AttackSubtargetOrder[8];
        uint8_t  WaitForLeaderTarget;      // +0x0CC  never written by the ctor; the port zeroes it
        float    MaximumLeaderTargetDistance;
        int32_t  FieldTargetingMode;            // +0x0D4  FieldTargeting, ctor ALWAYS
        int32_t  LootPreferenceMask;            // +0x0D8  0   LootPreference mask
        int32_t  LootFleeThreshold;
        // +0x0E0 / +0x0E4: the faction's "scan_for_cargo" archetype ids (Content NpcShip
        // 06f33ae1); LootBehavior matches a commodity's good id against them.
        int32_t  ScanForCargoCount;
        uint32_t ScanForCargo[16];          // +0x0E4  never written by the ctor; the port zeroes it
        int32_t  FleeSceneThreatStyle;
        float    FleeWhenHullDamagedPercent;
        uint8_t  FleeWhenLeaderFleesStyle;
        uint8_t  FleeNoWeaponsStyle;
        uint8_t  AllowPlayerTargeting;
        // +0x130: seeded from SCAN_CHANCE_DEFAULT; Content's PatrolGuides compares it
        // against that sentinel before using it as the scan chance.
        float    ScanChance;
        uint8_t  ForceAttackFormation;
        uint8_t  ForceAttackFormationSet;  // +0x135  0   set to 1 with the key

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

    // Common.dll.c 0x48780 / 0x487E0; both are hardcoded switches in retail.
    float GetToughnessRatio(ToughnessType type);  // retail: get_toughness_ratio
    // Exported as ?..@@QAEMXZ (float); no retail module calls it.
    float GetRangeThresholdValue();  // retail: get_range_threshold_value

    // Export ordinal 1947, .rdata 0x063a05a8 = -1.0f: the "not set" sentinel the JobStruct
    // ctor stores into JobStruct::ScanChance.
    static float const SCAN_CHANCE_DEFAULT;
};

}} // namespace pub::AI
