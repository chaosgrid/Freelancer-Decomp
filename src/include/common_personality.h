// pub::AI::Personality, the AI tuning record read from the personality ini files, with the use
// structs it is made of.
//
// Implemented in AI/common_personality.cpp.
//
// Retail: Common.dll, class pub::AI::Personality.

#pragma once

#include "common_pubtypes.h"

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
    struct COMMON_API EvadeDodgeUseStruct
    {
        float   evadeActivateRange;                      // +0x00  500.0
        float   evadeDodgeStyleWeightWaggle;             // +0x04  0.0
        float   evadeDodgeStyleWeightWaggleRandom;       // +0x08  0.0
        float   evadeDodgeStyleWeightSlide;              // +0x0C  0.0
        float   evadeDodgeStyleWeightCorkscrew;          // +0x10  0.0
        float   evadeDodgeConeAngle;                     // +0x14  pi/4
        float   evadeDodgeConeAngleVariancePercent;      // +0x18  0.0
        float   evadeDodgeWaggleAxisConeAngle;           // +0x1C  0.0
        float   evadeDodgeRollAngle;                     // +0x20  0.0
        float   evadeDodgeIntervalTime;                  // +0x24  1.0
        float   evadeDodgeIntervalTimeVariancePercent;   // +0x28  0.0
        float   evadeDodgeDistance;                      // +0x2C  100.0
        float   evadeDodgeTime;                          // +0x30  10.0
        float   evadeDodgeSlideThrottle;                 // +0x34  0.6
        float   evadeDodgeTurnThrottle;                  // +0x38  0.6
        float   evadeDodgeCorkscrewTurnThrottle;         // +0x3C  0.15
        float   evadeDodgeCorkscrewRollThrottle;         // +0x40  1.0
        uint8_t evadeDodgeCorkscrewRollFlipDirection;   // +0x44  0
        // +0x45..+0x47 alignment padding: the ctor never writes it, operator= copies it.
        float   evadeDodgeDirectionWeightLeft;           // +0x48  0.0
        float   evadeDodgeDirectionWeightRight;          // +0x4C  0.0
        float   evadeDodgeDirectionWeightUp;             // +0x50  0.0
        float   evadeDodgeDirectionWeightDown;           // +0x54  0.0

        EvadeDodgeUseStruct();
        EvadeDodgeUseStruct& operator=(EvadeDodgeUseStruct const& other);
    };

    static_assert(offsetof(EvadeDodgeUseStruct, evadeDodgeCorkscrewRollFlipDirection) == 0x44, "EvadeDodgeUseStruct +0x44");
    static_assert(offsetof(EvadeDodgeUseStruct, evadeDodgeDirectionWeightDown) == 0x54, "EvadeDodgeUseStruct +0x54");
    static_assert(sizeof(EvadeDodgeUseStruct) == 0x58, "EvadeDodgeUseStruct size");

    // EvadeBreakUseStruct — Common.dll.c 0x7A620; also inlined at Personality +0x58;
    // [EvadeBreakBlock] (Content 06f3a690)
    struct COMMON_API EvadeBreakUseStruct
    {
        float evadeBreakTime;                             // +0x00  3.0
        float evadeBreakIntervalTime;                     // +0x04  100000.0
        float evadeBreakAfterburnerDelay;                 // +0x08  0.0
        float evadeBreakAfterburnerDelayVariancePercent;  // +0x0C  0.0
        float evadeBreakDirectionWeightLeft;              // +0x10  0.0
        float evadeBreakDirectionWeightRight;             // +0x14  0.0
        float evadeBreakDirectionWeightUp;                // +0x18  0.0
        float evadeBreakDirectionWeightDown;              // +0x1C  0.0
        float evadeBreakRollThrottle;                     // +0x20  0.0
        float evadeBreakTurnThrottle;                     // +0x24  1.0
        float evadeBreakStyleWeightSideways;              // +0x28  0.0
        float evadeBreakStyleWeightOutrun;                // +0x2C  0.0
        float evadeBreakStyleWeightReverse;               // +0x30  0.0
        float evadeBreakAttemptReverseTime;               // +0x34  4.0
        float evadeBreakReverseDistance;                  // +0x38  150.0

        EvadeBreakUseStruct();
        EvadeBreakUseStruct& operator=(EvadeBreakUseStruct const& other);
    };

    static_assert(sizeof(EvadeBreakUseStruct) == 0x3C, "EvadeBreakUseStruct size");

    // BuzzHeadTowardUseStruct — Common.dll.c 0x7A670; also inlined at Personality +0x94;
    // [BuzzHeadTowardBlock] (Content 06f3a940)
    struct COMMON_API BuzzHeadTowardUseStruct
    {
        float   buzzMaxTimeToHeadAway;                       // +0x00  4.0
        float   buzzHeadTowardStyleWeightStraightTo;         // +0x04  0.0
        float   buzzHeadTowardStyleWeightSlide;              // +0x08  0.0
        float   buzzHeadTowardStyleWeightWaggle;             // +0x0C  0.0
        float   buzzMinDistanceToHeadToward;                 // +0x10  200.0
        float   buzzMinDistanceToHeadTowardVariancePercent;  // +0x14  1.0
        float   buzzHeadTowardEngineThrottle;                // +0x18  1.0
        float   buzzHeadTowardTurnThrottle;                  // +0x1C  1.0
        float   buzzHeadTowardRollThrottle;                  // +0x20  0.0
        uint8_t buzzHeadTowardRollFlipDirection;            // +0x24  0
        // +0x25..+0x27 alignment padding
        float   buzzDodgeDirectionWeightLeft;                // +0x28  0.0
        float   buzzDodgeDirectionWeightRight;               // +0x2C  0.0
        float   buzzDodgeDirectionWeightUp;                  // +0x30  0.0
        float   buzzDodgeDirectionWeightDown;                // +0x34  0.0
        float   buzzDodgeTurnThrottle;                       // +0x38  1.0
        float   buzzDodgeConeAngle;                          // +0x3C  pi/4
        float   buzzDodgeConeAngleVariancePercent;           // +0x40  0.0
        float   buzzDodgeWaggleAxisConeAngle;                // +0x44  0.0
        float   buzzDodgeRollAngle;                          // +0x48  0.0
        float   buzzDodgeIntervalTime;                       // +0x4C  2.0
        float   buzzDodgeIntervalTimeVariancePercent;        // +0x50  0.0
        float   buzzSlideThrottle;                           // +0x54  1.0
        float   buzzSlideIntervalTime;                       // +0x58  2.0
        float   buzzSlideIntervalTimeVariancePercent;        // +0x5C  0.4

        BuzzHeadTowardUseStruct();
        BuzzHeadTowardUseStruct& operator=(BuzzHeadTowardUseStruct const& other);
    };

    static_assert(offsetof(BuzzHeadTowardUseStruct, buzzHeadTowardRollFlipDirection) == 0x24, "BuzzHeadTowardUseStruct +0x24");
    static_assert(sizeof(BuzzHeadTowardUseStruct) == 0x60, "BuzzHeadTowardUseStruct size");

    // BuzzPassByUseStruct — Common.dll.c 0x7A6E0; also inlined at Personality +0xF4;
    // [BuzzPassByBlock] (Content 06f3ad40)
    struct COMMON_API BuzzPassByUseStruct
    {
        float   buzzPassByStyleWeightStraightBy;   // +0x00  0.0
        float   buzzPassByStyleWeightBreakAway;    // +0x04  0.0
        float   buzzPassByStyleWeightEngineKill;   // +0x08  0.0
        float   buzzDistanceToPassBy;              // +0x0C  100.0
        float   buzzPassByTime;                    // +0x10  3.0
        uint8_t buzzDropBombOnPassBy;             // +0x14  0
        // +0x15..+0x17 alignment padding
        float   buzzBreakDirectionWeightLeft;      // +0x18  0.0
        float   buzzBreakDirectionWeightRight;     // +0x1C  0.0
        float   buzzBreakDirectionWeightUp;        // +0x20  0.0
        float   buzzBreakDirectionWeightDown;      // +0x24  0.0
        float   buzzBreakDirectionConeAngle;       // +0x28  0.0    INI value as is (no GDegToRad)
        float   buzzBreakTurnThrottle;             // +0x2C  1.0
        float   buzzPassByRollThrottle;            // +0x30  0.0

        BuzzPassByUseStruct();
        BuzzPassByUseStruct& operator=(BuzzPassByUseStruct const& other);
    };

    static_assert(offsetof(BuzzPassByUseStruct, buzzDropBombOnPassBy) == 0x14, "BuzzPassByUseStruct +0x14");
    static_assert(sizeof(BuzzPassByUseStruct) == 0x34, "BuzzPassByUseStruct size");

    // TrailUseStruct — Common.dll.c 0x7A720; also inlined at Personality +0x128;
    // [TrailBlock] (Content 06f3b030)
    struct COMMON_API TrailUseStruct
    {
        float   trailLockConeAngle;       // +0x00  pi/6
        float   trailBreakTime;           // +0x04  2.5
        float   trailMinNoLockTime;       // +0x08  4.0
        float   trailBreakRollThrottle;   // +0x0C  0.0
        uint8_t trailBreakAfterburner;   // +0x10  0
        // +0x11..+0x13 alignment padding
        float   trailMaxTurnThrottle;     // +0x14  1.0
        float   trailDistance;            // +0x18  150.0

        TrailUseStruct();
        TrailUseStruct& operator=(TrailUseStruct const& other);
    };

    static_assert(offsetof(TrailUseStruct, trailBreakAfterburner) == 0x10, "TrailUseStruct +0x10");
    static_assert(sizeof(TrailUseStruct) == 0x1C, "TrailUseStruct size");

    // StrafeUseStruct — Common.dll.c 0x7A750; also inlined at Personality +0x144;
    // [StrafeBlock] (Content 06f3b190)
    struct COMMON_API StrafeUseStruct
    {
        float strafeRunAwayDistance;   // +0x00  150.0
        float strafeAttackThrottle;    // +0x04  1.0
        float strafeTurnThrottle;      // +0x08  1.0

        StrafeUseStruct();
        StrafeUseStruct& operator=(StrafeUseStruct const& other);
    };

    static_assert(sizeof(StrafeUseStruct) == 0x0C, "StrafeUseStruct size");

    // EngineKillUseStruct — Common.dll.c 0x7A770; also inlined at Personality +0x150;
    // [EngineKillBlock] (Content 06f3b240)
    struct COMMON_API EngineKillUseStruct
    {
        float engineKillSearchTime;          // +0x00  6.0
        float engineKillFaceTime;            // +0x04  3.0
        float engineKillUseAfterburner;      // +0x08  0.0    TRUE/FALSE stored as 1.0f/0.0f (FILD)
        float engineKillAfterburnerTime;     // +0x0C  0.5
        float engineKillMaxTargetDistance;   // +0x10  700.0

        EngineKillUseStruct();
        EngineKillUseStruct& operator=(EngineKillUseStruct const& other);
    };

    static_assert(sizeof(EngineKillUseStruct) == 0x14, "EngineKillUseStruct size");

    // RepairUseStruct — Common.dll.c 0x7A7A0; also inlined at Personality +0x164;
    // [RepairBlock] (Content 06f3b370)
    struct COMMON_API RepairUseStruct
    {
        float useShieldRepairPreDelay;          // +0x00  2.0
        float useShieldRepairAtDamagePercent;   // +0x04  0.5
        float useShieldRepairPostDelay;         // +0x08  3.0
        float useHullRepairPreDelay;            // +0x0C  1.0
        float useHullRepairAtDamagePercent;     // +0x10  0.5
        float useHullRepairPostDelay;           // +0x14  1.0

        RepairUseStruct();
        RepairUseStruct& operator=(RepairUseStruct const& other);
    };

    static_assert(sizeof(RepairUseStruct) == 0x18, "RepairUseStruct size");

    // GunUseStruct — Common.dll.c 0x7A7D0; also inlined at Personality +0x17C;
    // [GunBlock] (Content 06f3b470)
    struct COMMON_API GunUseStruct
    {
        // The values of fireStyle, the "fire_style" keywords.
        enum FireStyle
        {
            FIRE_STYLE_MULTIPLE = 0,
            FIRE_STYLE_SINGLE = 1,
        };
        int32_t fireStyle;                                // +0x00  0    "fire_style": 0 MULTIPLE, 1 anything else
        float   gunFireIntervalTime;                      // +0x04  0.0
        float   gunFireIntervalVariancePercent;           // +0x08  0.5
        float   gunFireBurstIntervalTime;                 // +0x0C  1.5
        float   gunFireBurstIntervalVariancePercent;      // +0x10  0.1
        float   gunFireNoBurstIntervalTime;               // +0x14  0.1
        float   gunFireAccuracyConeAngle;                 // +0x18  0.0
        float   gunFireAccuracyPower;                     // +0x1C  1.0
        float   gunFireAccuracyPowerNpc;                  // +0x20  6.0
        float   gunRangeThreshold;                        // +0x24  1.0
        float   gunRangeThresholdVariancePercent;         // +0x28  0.2
        float   gunTargetPointSwitchTime;                 // +0x2C  1.5
        float   autoTurretIntervalTime;                   // +0x30  0.0
        float   autoTurretBurstIntervalTime;              // +0x34  1.0
        float   autoTurretNoBurstIntervalTime;            // +0x38  0.0
        float   autoTurretBurstIntervalVariancePercent;   // +0x3C  0.1

        GunUseStruct();
        GunUseStruct& operator=(GunUseStruct const& other);
    };

    static_assert(sizeof(GunUseStruct) == 0x40, "GunUseStruct size");

    // MineUseStruct — Common.dll.c 0x7A830; also inlined at Personality +0x1BC;
    // [MineBlock] (Content 06f3b6c0)
    struct COMMON_API MineUseStruct
    {
        float mineLaunchInterval;    // +0x00  0.0
        float mineLaunchConeAngle;   // +0x04  pi/8
        float mineLaunchRange;       // +0x08  400.0

        MineUseStruct();
        MineUseStruct& operator=(MineUseStruct const& other);
    };

    static_assert(sizeof(MineUseStruct) == 0x0C, "MineUseStruct size");

    // MissileUseStruct — Common.dll.c 0x7A850; also inlined at Personality +0x1C8;
    // [MissileBlock] (Content 06f3b770)
    struct COMMON_API MissileUseStruct
    {
        float   missileLaunchRange;                     // +0x00  -1.0
        uint8_t missileLaunchAllowOutOfRange;          // +0x04  0
        // +0x05..+0x07 alignment padding
        float   missileLaunchIntervalTime;              // +0x08  5.0
        float   missileLaunchIntervalVariancePercent;   // +0x0C  0.4
        float   missileLaunchConeAngle;                 // +0x10  pi/8
        float   antiCruiseMissileMinDistance;           // +0x14  150.0
        float   antiCruiseMissileMaxDistance;           // +0x18  2500.0
        float   antiCruiseMissilePreFireDelay;          // +0x1C  2.0
        float   antiCruiseMissileIntervalTime;          // +0x20  5.0

        MissileUseStruct();
        MissileUseStruct& operator=(MissileUseStruct const& other);
    };

    static_assert(offsetof(MissileUseStruct, missileLaunchAllowOutOfRange) == 0x04, "MissileUseStruct +0x04");
    static_assert(sizeof(MissileUseStruct) == 0x24, "MissileUseStruct size");

    // DamageReactionStruct — Common.dll.c 0x7A890; also inlined at Personality +0x1EC;
    // [DamageReactionBlock] (Content 06f3b900). operator= (0x48850) copies 0x11 dwords but
    // the retail ctor writes only the first 15, leaving +0x3C/+0x40 uninitialized; the port
    // zero-initializes them. No loader key writes them (TODO: meaning).
    struct COMMON_API DamageReactionStruct
    {
        float evadeBreakDamageTriggerPercent;       // +0x00  1.0
        float evadeDodgeMoreDamageTriggerPercent;   // +0x04  0.2
        float dropMinesDamageTriggerPercent;        // +0x08  1.0
        float dropMinesDamageTriggerTime;           // +0x0C  1.0
        float engineKillFaceDamageTriggerPercent;   // +0x10  1.0
        float engineKillFaceDamageTriggerTime;      // +0x14  2.0
        float rollDamageTriggerPercent;             // +0x18  1.0
        float rollDamageTriggerTime;                // +0x1C  1.0
        float afterburnerDamageTriggerPercent;      // +0x20  1.0
        float afterburnerDamageTriggerTime;         // +0x24  1.5
        float brakeReverseDamageTriggerPercent;     // +0x28  1.0
        float fireMissilesDamageTriggerPercent;     // +0x2C  1.0
        float fireMissilesDamageTriggerTime;        // +0x30  0.5
        float fireGunsDamageTriggerPercent;         // +0x34  1.0
        float fireGunsDamageTriggerTime;            // +0x38  1.0
        float field3C;   // +0x3C  not written by retail ctor; copied by operator=; no loader key, no reader
        float field40;   // +0x40  not written by retail ctor; copied by operator=; no loader key, no reader

        DamageReactionStruct();
        DamageReactionStruct& operator=(DamageReactionStruct const& other);
    };

    static_assert(sizeof(DamageReactionStruct) == 0x44, "DamageReactionStruct size");

    // MissileReactionStruct — Common.dll.c 0x7A8E0; also inlined at Personality +0x230;
    // [MissileReactionBlock] (Content 06f3bb00)
    struct COMMON_API MissileReactionStruct
    {
        float evadeBreakMissileReactionTime;       // +0x00  0.0
        float evadeSlideMissileReactionTime;       // +0x04  0.0
        float evadeAfterburnMissileReactionTime;   // +0x08  0.0
        float evadeMissileDistance;                // +0x0C  250.0

        MissileReactionStruct();
        MissileReactionStruct& operator=(MissileReactionStruct const& other);
    };

    static_assert(sizeof(MissileReactionStruct) == 0x10, "MissileReactionStruct size");

    // CountermeasureUseStruct — Common.dll.c 0x7A900; also inlined at Personality +0x240;
    // [CountermeasureBlock] (read inline by Content at 06f3db9e / 06f3dbb9)
    struct COMMON_API CountermeasureUseStruct
    {
        float countermeasureActiveTime;     // +0x00  1.0
        float countermeasureUnactiveTime;   // +0x04  0.0

        CountermeasureUseStruct();
        CountermeasureUseStruct& operator=(CountermeasureUseStruct const& other);
    };

    static_assert(sizeof(CountermeasureUseStruct) == 0x08, "CountermeasureUseStruct size");

    // FormationUseStruct — ctor .text:062da910; also constructed at Personality +0x248.
    // [FormationBlock] (Content FUN_06f3bbd0).
    struct COMMON_API FormationUseStruct
    {
        float    forceAttackFormationActiveTime;            // +0x00  1.0
        float    forceAttackFormationUnactiveTime;          // +0x04  0.0
        float    breakFormationDamageTriggerPercent;        // +0x08  1.0
        float    breakFormationDamageTriggerTime;           // +0x0C  4.0
        float    breakApartFormationDamageTriggerPercent;   // +0x10  1.0
        float    breakApartFormationDamageTriggerTime;      // +0x14  4.0
        float    breakFormationMissileReactionTime;         // +0x18  0.0
        float    breakApartFormationMissileReactionTime;    // +0x1C  4.0
        // The bytes between the uint8_t fields and the next float are alignment
        // padding: the ctor never writes them, operator= copies them.
        uint8_t  breakApartFormationOnBuzzHeadToward;      // +0x20  0
        float    breakFormationOnBuzzHeadTowardTime;        // +0x24  4.0
        uint8_t  regroupFormationOnBuzzHeadToward;         // +0x28  0
        uint8_t  breakApartFormationOnBuzzPassBy;          // +0x29  0
        float    breakFormationOnBuzzPassByTime;            // +0x2C  4.0
        uint8_t  regroupFormationOnBuzzPassBy;             // +0x30  0
        uint8_t  breakApartFormationOnEvadeDodge;          // +0x31  0
        float    breakFormationOnEvadeDodgeTime;            // +0x34  4.0
        uint8_t  regroupFormationOnEvadeDodge;             // +0x38  0
        uint8_t  breakApartFormationOnEvadeBreak;          // +0x39  0
        float    breakFormationOnEvadeBreakTime;            // +0x3C  4.0
        uint8_t  regroupFormationOnEvadeBreak;             // +0x40  0
        // 0 BREAK_AWAY_FROM_CENTER, 1 ..._AFTERBURNER, 2 BRAKE_REVERSE, 3 OUTRUN, 5 NOTHING.
        int32_t  formationExitMode;                         // +0x44  5
        float    formationExitTopTurnBreakAwayThrottle;     // +0x48  1.0
        float    formationExitRollOutrunThrottle;           // +0x4C  0
        float    formationExitMaxTime;                      // +0x50  0
        uint8_t  leaderMakesMeTougher;                     // +0x54  0

        FormationUseStruct();
        FormationUseStruct& operator=(FormationUseStruct const& other);
    };

    static_assert(offsetof(FormationUseStruct, formationExitMode) == 0x44, "FormationUseStruct +0x44");
    static_assert(offsetof(FormationUseStruct, leaderMakesMeTougher) == 0x54, "FormationUseStruct +0x54");
    static_assert(sizeof(FormationUseStruct) == 0x58, "FormationUseStruct size");

    // JobStruct — ctor .text:062da980; also constructed at Personality +0x2A0; operator=
    // .text:062a8890 copies 0x4E dwords. [JobBlock] (Content FUN_06f3c190). The toughness
    // fields hold 0..4 (EASIEST..HARDEST, unknown text -> 2).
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

        // AttackPreference::weaponFlags, the weapon keywords of "attack_preference".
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
        // One "attack_preference" / "attack_order" record (Content 06f3c9d8): ship class
        // (11 = ANYTHING; 12 terminates the list), range and weapon-type mask (1 GUNS,
        // 2 GUIDED, 4 UNGUIDED, 8 TORPEDO). The type name is the port's.
        struct AttackPreference
        {
            int32_t  shipClass;   // +0x0
            float    range;       // +0x4
            uint32_t weaponFlags; // +0x8
        };

        // +0x000  0. The selector get_range_threshold_value (062a87e0) maps to a range: 1 ->
        // 3333.33, 2 -> 1666.67, else 5000; TargetManager applies the same 5000 x 2/3 / 1/3
        // tiers to the target proximity limit (Sys+0x1824). No [JobBlock] key writes it.
        int32_t  rangeThreshold;
        int32_t  sceneToughnessThreshold;   // +0x004  2
        int32_t  targetToughnessPreference; // +0x008  2
        // +0x00C: TargetManager fires combat_drift_event once the owner is this far from its
        // attack anchor. Content recognises "combat_drift_distance" in [JobBlock] but never
        // stores it, so the ctor default always applies.
        float    combatDriftDistance;       // +0x00C  10000.0
        // +0x010: 12 records plus the terminator record. The ctor writes record 0 =
        // {11, 5000.0, 0xF} and record 1's class = 12 only; the port zeroes the rest.
        AttackPreference attackPreferences[13]; // +0x010
        // +0x0AC: "attack_subtarget_order" (0 GUNS .. 5 HULL, 6 ANYTHING), terminated by 7.
        // The ctor writes {6, 7}; the port zeroes the rest.
        int32_t  attackSubtargetOrder[8];   // +0x0AC
        uint8_t  waitForLeaderTarget;      // +0x0CC  never written by the ctor; the port zeroes it
        float    maximumLeaderTargetDistance; // +0x0D0  5000.0
        int32_t  fieldTargeting;            // +0x0D4  3   NEVER/LOW_DENSITY/HIGH_DENSITY/ALWAYS
        int32_t  lootPreference;            // +0x0D8  0   LootPreference mask
        int32_t  lootFleeThreshold;         // +0x0DC  2
        // +0x0E0 / +0x0E4: the faction's "scan_for_cargo" archetype ids (Content NpcShip
        // 06f33ae1); LootBehavior matches a commodity's good id against them.
        int32_t  scanForCargoCount;         // +0x0E0  0
        uint32_t scanForCargo[16];          // +0x0E4  never written by the ctor; the port zeroes it
        int32_t  fleeSceneThreatStyle;      // +0x124  3
        float    fleeWhenHullDamagedPercent; // +0x128 0
        uint8_t  fleeWhenLeaderFleesStyle; // +0x12C  1
        uint8_t  fleeNoWeaponsStyle;       // +0x12D  1
        uint8_t  allowPlayerTargeting;     // +0x12E  1
        // +0x130: seeded from SCAN_CHANCE_DEFAULT; Content's PatrolGuides compares it
        // against that sentinel before using it as the scan chance.
        float    scanChance;                // +0x130  -1.0
        uint8_t  forceAttackFormation;     // +0x134  0
        uint8_t  forceAttackFormationSet;  // +0x135  0   set to 1 with the key

        JobStruct();
        JobStruct& operator=(JobStruct const& other);
    };

    static_assert(sizeof(JobStruct::AttackPreference) == 0x0C, "attack preference stride 0xC");
    static_assert(offsetof(JobStruct, attackPreferences) == 0x10, "JobStruct +0x10");
    static_assert(offsetof(JobStruct, attackSubtargetOrder) == 0xAC, "JobStruct +0xAC");
    static_assert(offsetof(JobStruct, waitForLeaderTarget) == 0xCC, "JobStruct +0xCC");
    static_assert(offsetof(JobStruct, maximumLeaderTargetDistance) == 0xD0, "JobStruct +0xD0");
    static_assert(offsetof(JobStruct, scanForCargo) == 0xE4, "JobStruct +0xE4");
    static_assert(offsetof(JobStruct, fleeSceneThreatStyle) == 0x124, "JobStruct +0x124");
    static_assert(offsetof(JobStruct, scanChance) == 0x130, "JobStruct +0x130");
    static_assert(offsetof(JobStruct, forceAttackFormationSet) == 0x135, "JobStruct +0x135");
    static_assert(sizeof(JobStruct) == 0x138, "JobStruct size");

    EvadeDodgeUseStruct     m_EvadeDodgeParams;    // +0x000  size 0x58
    EvadeBreakUseStruct     m_EvadeBreakParams;    // +0x058  size 0x3C
    BuzzHeadTowardUseStruct m_BuzzHeadParams;      // +0x094  size 0x60
    BuzzPassByUseStruct     m_BuzzPassParams;      // +0x0F4  size 0x34
    TrailUseStruct          m_TrailParams;         // +0x128  size 0x1C
    StrafeUseStruct         m_StrafeParams;        // +0x144  size 0x0C
    EngineKillUseStruct     m_EngineKillParams;    // +0x150  size 0x14
    RepairUseStruct         m_RepairParams;        // +0x164  size 0x18
    GunUseStruct            m_GunParams;           // +0x17C  size 0x40
    MineUseStruct           m_MineParams;          // +0x1BC  size 0x0C
    MissileUseStruct        m_MissileParams;       // +0x1C8  size 0x24
    DamageReactionStruct    m_DamageReaction;      // +0x1EC  size 0x44
    MissileReactionStruct   m_MissileReaction;     // +0x230  size 0x10
    CountermeasureUseStruct m_CMParams;            // +0x240  size 0x08
    FormationUseStruct      m_FormationParams;     // +0x248  size 0x58
    JobStruct               m_JobParams;           // +0x2A0  size 0x138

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

static_assert(offsetof(Personality, m_EvadeBreakParams) == 0x058, "Personality +0x058");
static_assert(offsetof(Personality, m_BuzzHeadParams)   == 0x094, "Personality +0x094");
static_assert(offsetof(Personality, m_BuzzPassParams)   == 0x0F4, "Personality +0x0F4");
static_assert(offsetof(Personality, m_TrailParams)      == 0x128, "Personality +0x128");
static_assert(offsetof(Personality, m_StrafeParams)     == 0x144, "Personality +0x144");
static_assert(offsetof(Personality, m_EngineKillParams) == 0x150, "Personality +0x150");
static_assert(offsetof(Personality, m_RepairParams)     == 0x164, "Personality +0x164");
static_assert(offsetof(Personality, m_GunParams)        == 0x17C, "Personality +0x17C");
static_assert(offsetof(Personality, m_MineParams)       == 0x1BC, "Personality +0x1BC");
static_assert(offsetof(Personality, m_MissileParams)    == 0x1C8, "Personality +0x1C8");
static_assert(offsetof(Personality, m_DamageReaction)   == 0x1EC, "Personality +0x1EC");
static_assert(offsetof(Personality, m_MissileReaction)  == 0x230, "Personality +0x230");
static_assert(offsetof(Personality, m_CMParams)         == 0x240, "Personality +0x240");
static_assert(offsetof(Personality, m_FormationParams)  == 0x248, "Personality +0x248");
static_assert(offsetof(Personality, m_JobParams)        == 0x2A0, "Personality +0x2A0");
static_assert(sizeof(Personality) == 0x3D8, "Personality size");

}} // namespace pub::AI
