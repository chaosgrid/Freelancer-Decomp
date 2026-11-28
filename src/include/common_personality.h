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
    enum TOUGHNESS_TYPE
    {
        ToughnessEasiest = 0,
        ToughnessEasy = 1,
        ToughnessEqual = 2,
        ToughnessHard = 3,
        ToughnessHardest = 4,
    };

    // Field names of the *UseStruct / *ReactionStruct members are the [<Name>Block] keys
    // Content's pilot-personality loaders (FUN_06f3a2d0 .. FUN_06f3bb00) store at each
    // offset; the second column is the ctor default. Angles are radians (the loader
    // multiplies INI degrees by GDegToRad) unless noted. "*Weight<Dir>" fields are the
    // per-name weights of one "<key>, <NAME>, <weight>" key.

    // EvadeDodgeUseStruct — Common.dll.c 0x7A5B0; [EvadeDodgeBlock] (Content 06f3a2d0)
    struct COMMON_API EvadeDodgeUseStruct
    {
        float   EvadeActivateRange;                      // +0x00  500.0
        float   EvadeDodgeStyleWeightWaggle;             // +0x04  0.0
        float   EvadeDodgeStyleWeightWaggleRandom;       // +0x08  0.0
        float   EvadeDodgeStyleWeightSlide;              // +0x0C  0.0
        float   EvadeDodgeStyleWeightCorkscrew;          // +0x10  0.0
        float   EvadeDodgeConeAngle;                     // +0x14  pi/4
        float   EvadeDodgeConeAngleVariancePercent;      // +0x18  0.0
        float   EvadeDodgeWaggleAxisConeAngle;           // +0x1C  0.0
        float   EvadeDodgeRollAngle;                     // +0x20  0.0
        float   EvadeDodgeIntervalTime;                  // +0x24  1.0
        float   EvadeDodgeIntervalTimeVariancePercent;   // +0x28  0.0
        float   EvadeDodgeDistance;                      // +0x2C  100.0
        float   EvadeDodgeTime;                          // +0x30  10.0
        float   EvadeDodgeSlideThrottle;                 // +0x34  0.6
        float   EvadeDodgeTurnThrottle;                  // +0x38  0.6
        float   EvadeDodgeCorkscrewTurnThrottle;         // +0x3C  0.15
        float   EvadeDodgeCorkscrewRollThrottle;         // +0x40  1.0
        uint8_t bEvadeDodgeCorkscrewRollFlipDirection;   // +0x44  0
        // +0x45..+0x47 alignment padding: the ctor never writes it, operator= copies it.
        float   EvadeDodgeDirectionWeightLeft;           // +0x48  0.0
        float   EvadeDodgeDirectionWeightRight;          // +0x4C  0.0
        float   EvadeDodgeDirectionWeightUp;             // +0x50  0.0
        float   EvadeDodgeDirectionWeightDown;           // +0x54  0.0

        EvadeDodgeUseStruct();
        EvadeDodgeUseStruct& operator=(EvadeDodgeUseStruct const& Other);
    };

    static_assert(offsetof(EvadeDodgeUseStruct, bEvadeDodgeCorkscrewRollFlipDirection) == 0x44, "EvadeDodgeUseStruct +0x44");
    static_assert(offsetof(EvadeDodgeUseStruct, EvadeDodgeDirectionWeightDown) == 0x54, "EvadeDodgeUseStruct +0x54");
    static_assert(sizeof(EvadeDodgeUseStruct) == 0x58, "EvadeDodgeUseStruct size");

    // EvadeBreakUseStruct — Common.dll.c 0x7A620; also inlined at Personality +0x58;
    // [EvadeBreakBlock] (Content 06f3a690)
    struct COMMON_API EvadeBreakUseStruct
    {
        float EvadeBreakTime;                             // +0x00  3.0
        float EvadeBreakIntervalTime;                     // +0x04  100000.0
        float EvadeBreakAfterburnerDelay;                 // +0x08  0.0
        float EvadeBreakAfterburnerDelayVariancePercent;  // +0x0C  0.0
        float EvadeBreakDirectionWeightLeft;              // +0x10  0.0
        float EvadeBreakDirectionWeightRight;             // +0x14  0.0
        float EvadeBreakDirectionWeightUp;                // +0x18  0.0
        float EvadeBreakDirectionWeightDown;              // +0x1C  0.0
        float EvadeBreakRollThrottle;                     // +0x20  0.0
        float EvadeBreakTurnThrottle;                     // +0x24  1.0
        float EvadeBreakStyleWeightSideways;              // +0x28  0.0
        float EvadeBreakStyleWeightOutrun;                // +0x2C  0.0
        float EvadeBreakStyleWeightReverse;               // +0x30  0.0
        float EvadeBreakAttemptReverseTime;               // +0x34  4.0
        float EvadeBreakReverseDistance;                  // +0x38  150.0

        EvadeBreakUseStruct();
        EvadeBreakUseStruct& operator=(EvadeBreakUseStruct const& Other);
    };

    static_assert(sizeof(EvadeBreakUseStruct) == 0x3C, "EvadeBreakUseStruct size");

    // BuzzHeadTowardUseStruct — Common.dll.c 0x7A670; also inlined at Personality +0x94;
    // [BuzzHeadTowardBlock] (Content 06f3a940)
    struct COMMON_API BuzzHeadTowardUseStruct
    {
        float   BuzzMaxTimeToHeadAway;                       // +0x00  4.0
        float   BuzzHeadTowardStyleWeightStraightTo;         // +0x04  0.0
        float   BuzzHeadTowardStyleWeightSlide;              // +0x08  0.0
        float   BuzzHeadTowardStyleWeightWaggle;             // +0x0C  0.0
        float   BuzzMinDistanceToHeadToward;                 // +0x10  200.0
        float   BuzzMinDistanceToHeadTowardVariancePercent;  // +0x14  1.0
        float   BuzzHeadTowardEngineThrottle;                // +0x18  1.0
        float   BuzzHeadTowardTurnThrottle;                  // +0x1C  1.0
        float   BuzzHeadTowardRollThrottle;                  // +0x20  0.0
        uint8_t bBuzzHeadTowardRollFlipDirection;            // +0x24  0
        // +0x25..+0x27 alignment padding
        float   BuzzDodgeDirectionWeightLeft;                // +0x28  0.0
        float   BuzzDodgeDirectionWeightRight;               // +0x2C  0.0
        float   BuzzDodgeDirectionWeightUp;                  // +0x30  0.0
        float   BuzzDodgeDirectionWeightDown;                // +0x34  0.0
        float   BuzzDodgeTurnThrottle;                       // +0x38  1.0
        float   BuzzDodgeConeAngle;                          // +0x3C  pi/4
        float   BuzzDodgeConeAngleVariancePercent;           // +0x40  0.0
        float   BuzzDodgeWaggleAxisConeAngle;                // +0x44  0.0
        float   BuzzDodgeRollAngle;                          // +0x48  0.0
        float   BuzzDodgeIntervalTime;                       // +0x4C  2.0
        float   BuzzDodgeIntervalTimeVariancePercent;        // +0x50  0.0
        float   BuzzSlideThrottle;                           // +0x54  1.0
        float   BuzzSlideIntervalTime;                       // +0x58  2.0
        float   BuzzSlideIntervalTimeVariancePercent;        // +0x5C  0.4

        BuzzHeadTowardUseStruct();
        BuzzHeadTowardUseStruct& operator=(BuzzHeadTowardUseStruct const& Other);
    };

    static_assert(offsetof(BuzzHeadTowardUseStruct, bBuzzHeadTowardRollFlipDirection) == 0x24, "BuzzHeadTowardUseStruct +0x24");
    static_assert(sizeof(BuzzHeadTowardUseStruct) == 0x60, "BuzzHeadTowardUseStruct size");

    // BuzzPassByUseStruct — Common.dll.c 0x7A6E0; also inlined at Personality +0xF4;
    // [BuzzPassByBlock] (Content 06f3ad40)
    struct COMMON_API BuzzPassByUseStruct
    {
        float   BuzzPassByStyleWeightStraightBy;   // +0x00  0.0
        float   BuzzPassByStyleWeightBreakAway;    // +0x04  0.0
        float   BuzzPassByStyleWeightEngineKill;   // +0x08  0.0
        float   BuzzDistanceToPassBy;              // +0x0C  100.0
        float   BuzzPassByTime;                    // +0x10  3.0
        uint8_t bBuzzDropBombOnPassBy;             // +0x14  0
        // +0x15..+0x17 alignment padding
        float   BuzzBreakDirectionWeightLeft;      // +0x18  0.0
        float   BuzzBreakDirectionWeightRight;     // +0x1C  0.0
        float   BuzzBreakDirectionWeightUp;        // +0x20  0.0
        float   BuzzBreakDirectionWeightDown;      // +0x24  0.0
        float   BuzzBreakDirectionConeAngle;       // +0x28  0.0    INI value as is (no GDegToRad)
        float   BuzzBreakTurnThrottle;             // +0x2C  1.0
        float   BuzzPassByRollThrottle;            // +0x30  0.0

        BuzzPassByUseStruct();
        BuzzPassByUseStruct& operator=(BuzzPassByUseStruct const& Other);
    };

    static_assert(offsetof(BuzzPassByUseStruct, bBuzzDropBombOnPassBy) == 0x14, "BuzzPassByUseStruct +0x14");
    static_assert(sizeof(BuzzPassByUseStruct) == 0x34, "BuzzPassByUseStruct size");

    // TrailUseStruct — Common.dll.c 0x7A720; also inlined at Personality +0x128;
    // [TrailBlock] (Content 06f3b030)
    struct COMMON_API TrailUseStruct
    {
        float   TrailLockConeAngle;       // +0x00  pi/6
        float   TrailBreakTime;           // +0x04  2.5
        float   TrailMinNoLockTime;       // +0x08  4.0
        float   TrailBreakRollThrottle;   // +0x0C  0.0
        uint8_t bTrailBreakAfterburner;   // +0x10  0
        // +0x11..+0x13 alignment padding
        float   TrailMaxTurnThrottle;     // +0x14  1.0
        float   TrailDistance;            // +0x18  150.0

        TrailUseStruct();
        TrailUseStruct& operator=(TrailUseStruct const& Other);
    };

    static_assert(offsetof(TrailUseStruct, bTrailBreakAfterburner) == 0x10, "TrailUseStruct +0x10");
    static_assert(sizeof(TrailUseStruct) == 0x1C, "TrailUseStruct size");

    // StrafeUseStruct — Common.dll.c 0x7A750; also inlined at Personality +0x144;
    // [StrafeBlock] (Content 06f3b190)
    struct COMMON_API StrafeUseStruct
    {
        float StrafeRunAwayDistance;   // +0x00  150.0
        float StrafeAttackThrottle;    // +0x04  1.0
        float StrafeTurnThrottle;      // +0x08  1.0

        StrafeUseStruct();
        StrafeUseStruct& operator=(StrafeUseStruct const& Other);
    };

    static_assert(sizeof(StrafeUseStruct) == 0x0C, "StrafeUseStruct size");

    // EngineKillUseStruct — Common.dll.c 0x7A770; also inlined at Personality +0x150;
    // [EngineKillBlock] (Content 06f3b240)
    struct COMMON_API EngineKillUseStruct
    {
        float EngineKillSearchTime;          // +0x00  6.0
        float EngineKillFaceTime;            // +0x04  3.0
        float EngineKillUseAfterburner;      // +0x08  0.0    TRUE/FALSE stored as 1.0f/0.0f (FILD)
        float EngineKillAfterburnerTime;     // +0x0C  0.5
        float EngineKillMaxTargetDistance;   // +0x10  700.0

        EngineKillUseStruct();
        EngineKillUseStruct& operator=(EngineKillUseStruct const& Other);
    };

    static_assert(sizeof(EngineKillUseStruct) == 0x14, "EngineKillUseStruct size");

    // RepairUseStruct — Common.dll.c 0x7A7A0; also inlined at Personality +0x164;
    // [RepairBlock] (Content 06f3b370)
    struct COMMON_API RepairUseStruct
    {
        float UseShieldRepairPreDelay;          // +0x00  2.0
        float UseShieldRepairAtDamagePercent;   // +0x04  0.5
        float UseShieldRepairPostDelay;         // +0x08  3.0
        float UseHullRepairPreDelay;            // +0x0C  1.0
        float UseHullRepairAtDamagePercent;     // +0x10  0.5
        float UseHullRepairPostDelay;           // +0x14  1.0

        RepairUseStruct();
        RepairUseStruct& operator=(RepairUseStruct const& Other);
    };

    static_assert(sizeof(RepairUseStruct) == 0x18, "RepairUseStruct size");

    // GunUseStruct — Common.dll.c 0x7A7D0; also inlined at Personality +0x17C;
    // [GunBlock] (Content 06f3b470)
    struct COMMON_API GunUseStruct
    {
        // The values of FireStyle, the "fire_style" keywords.
        enum EFireStyle
        {
            kFireStyleMultiple = 0,
            kFireStyleSingle = 1,
        };
        int32_t FireStyle;                                // +0x00  0    "fire_style": 0 MULTIPLE, 1 anything else
        float   GunFireIntervalTime;                      // +0x04  0.0
        float   GunFireIntervalVariancePercent;           // +0x08  0.5
        float   GunFireBurstIntervalTime;                 // +0x0C  1.5
        float   GunFireBurstIntervalVariancePercent;      // +0x10  0.1
        float   GunFireNoBurstIntervalTime;               // +0x14  0.1
        float   GunFireAccuracyConeAngle;                 // +0x18  0.0
        float   GunFireAccuracyPower;                     // +0x1C  1.0
        float   GunFireAccuracyPowerNpc;                  // +0x20  6.0
        float   GunRangeThreshold;                        // +0x24  1.0
        float   GunRangeThresholdVariancePercent;         // +0x28  0.2
        float   GunTargetPointSwitchTime;                 // +0x2C  1.5
        float   AutoTurretIntervalTime;                   // +0x30  0.0
        float   AutoTurretBurstIntervalTime;              // +0x34  1.0
        float   AutoTurretNoBurstIntervalTime;            // +0x38  0.0
        float   AutoTurretBurstIntervalVariancePercent;   // +0x3C  0.1

        GunUseStruct();
        GunUseStruct& operator=(GunUseStruct const& Other);
    };

    static_assert(sizeof(GunUseStruct) == 0x40, "GunUseStruct size");

    // MineUseStruct — Common.dll.c 0x7A830; also inlined at Personality +0x1BC;
    // [MineBlock] (Content 06f3b6c0)
    struct COMMON_API MineUseStruct
    {
        float MineLaunchInterval;    // +0x00  0.0
        float MineLaunchConeAngle;   // +0x04  pi/8
        float MineLaunchRange;       // +0x08  400.0

        MineUseStruct();
        MineUseStruct& operator=(MineUseStruct const& Other);
    };

    static_assert(sizeof(MineUseStruct) == 0x0C, "MineUseStruct size");

    // MissileUseStruct — Common.dll.c 0x7A850; also inlined at Personality +0x1C8;
    // [MissileBlock] (Content 06f3b770)
    struct COMMON_API MissileUseStruct
    {
        float   MissileLaunchRange;                     // +0x00  -1.0
        uint8_t bMissileLaunchAllowOutOfRange;          // +0x04  0
        // +0x05..+0x07 alignment padding
        float   MissileLaunchIntervalTime;              // +0x08  5.0
        float   MissileLaunchIntervalVariancePercent;   // +0x0C  0.4
        float   MissileLaunchConeAngle;                 // +0x10  pi/8
        float   AntiCruiseMissileMinDistance;           // +0x14  150.0
        float   AntiCruiseMissileMaxDistance;           // +0x18  2500.0
        float   AntiCruiseMissilePreFireDelay;          // +0x1C  2.0
        float   AntiCruiseMissileIntervalTime;          // +0x20  5.0

        MissileUseStruct();
        MissileUseStruct& operator=(MissileUseStruct const& Other);
    };

    static_assert(offsetof(MissileUseStruct, bMissileLaunchAllowOutOfRange) == 0x04, "MissileUseStruct +0x04");
    static_assert(sizeof(MissileUseStruct) == 0x24, "MissileUseStruct size");

    // DamageReactionStruct — Common.dll.c 0x7A890; also inlined at Personality +0x1EC;
    // [DamageReactionBlock] (Content 06f3b900). operator= (0x48850) copies 0x11 dwords but
    // the retail ctor writes only the first 15, leaving +0x3C/+0x40 uninitialized; the port
    // zero-initializes them. No loader key writes them (TODO: meaning).
    struct COMMON_API DamageReactionStruct
    {
        float EvadeBreakDamageTriggerPercent;       // +0x00  1.0
        float EvadeDodgeMoreDamageTriggerPercent;   // +0x04  0.2
        float DropMinesDamageTriggerPercent;        // +0x08  1.0
        float DropMinesDamageTriggerTime;           // +0x0C  1.0
        float EngineKillFaceDamageTriggerPercent;   // +0x10  1.0
        float EngineKillFaceDamageTriggerTime;      // +0x14  2.0
        float RollDamageTriggerPercent;             // +0x18  1.0
        float RollDamageTriggerTime;                // +0x1C  1.0
        float AfterburnerDamageTriggerPercent;      // +0x20  1.0
        float AfterburnerDamageTriggerTime;         // +0x24  1.5
        float BrakeReverseDamageTriggerPercent;     // +0x28  1.0
        float FireMissilesDamageTriggerPercent;     // +0x2C  1.0
        float FireMissilesDamageTriggerTime;        // +0x30  0.5
        float FireGunsDamageTriggerPercent;         // +0x34  1.0
        float FireGunsDamageTriggerTime;            // +0x38  1.0
        float Field_3C;   // +0x3C  not written by retail ctor; copied by operator=; no loader key, no reader
        float Field_40;   // +0x40  not written by retail ctor; copied by operator=; no loader key, no reader

        DamageReactionStruct();
        DamageReactionStruct& operator=(DamageReactionStruct const& Other);
    };

    static_assert(sizeof(DamageReactionStruct) == 0x44, "DamageReactionStruct size");

    // MissileReactionStruct — Common.dll.c 0x7A8E0; also inlined at Personality +0x230;
    // [MissileReactionBlock] (Content 06f3bb00)
    struct COMMON_API MissileReactionStruct
    {
        float EvadeBreakMissileReactionTime;       // +0x00  0.0
        float EvadeSlideMissileReactionTime;       // +0x04  0.0
        float EvadeAfterburnMissileReactionTime;   // +0x08  0.0
        float EvadeMissileDistance;                // +0x0C  250.0

        MissileReactionStruct();
        MissileReactionStruct& operator=(MissileReactionStruct const& Other);
    };

    static_assert(sizeof(MissileReactionStruct) == 0x10, "MissileReactionStruct size");

    // CountermeasureUseStruct — Common.dll.c 0x7A900; also inlined at Personality +0x240;
    // [CountermeasureBlock] (read inline by Content at 06f3db9e / 06f3dbb9)
    struct COMMON_API CountermeasureUseStruct
    {
        float CountermeasureActiveTime;     // +0x00  1.0
        float CountermeasureUnactiveTime;   // +0x04  0.0

        CountermeasureUseStruct();
        CountermeasureUseStruct& operator=(CountermeasureUseStruct const& Other);
    };

    static_assert(sizeof(CountermeasureUseStruct) == 0x08, "CountermeasureUseStruct size");

    // FormationUseStruct — ctor .text:062da910; also constructed at Personality +0x248.
    // [FormationBlock] (Content FUN_06f3bbd0).
    struct COMMON_API FormationUseStruct
    {
        float    ForceAttackFormationActiveTime;            // +0x00  1.0
        float    ForceAttackFormationUnactiveTime;          // +0x04  0.0
        float    BreakFormationDamageTriggerPercent;        // +0x08  1.0
        float    BreakFormationDamageTriggerTime;           // +0x0C  4.0
        float    BreakApartFormationDamageTriggerPercent;   // +0x10  1.0
        float    BreakApartFormationDamageTriggerTime;      // +0x14  4.0
        float    BreakFormationMissileReactionTime;         // +0x18  0.0
        float    BreakApartFormationMissileReactionTime;    // +0x1C  4.0
        // The bytes between the uint8_t fields and the next float are alignment
        // padding: the ctor never writes them, operator= copies them.
        uint8_t  bBreakApartFormationOnBuzzHeadToward;      // +0x20  0
        float    BreakFormationOnBuzzHeadTowardTime;        // +0x24  4.0
        uint8_t  bRegroupFormationOnBuzzHeadToward;         // +0x28  0
        uint8_t  bBreakApartFormationOnBuzzPassBy;          // +0x29  0
        float    BreakFormationOnBuzzPassByTime;            // +0x2C  4.0
        uint8_t  bRegroupFormationOnBuzzPassBy;             // +0x30  0
        uint8_t  bBreakApartFormationOnEvadeDodge;          // +0x31  0
        float    BreakFormationOnEvadeDodgeTime;            // +0x34  4.0
        uint8_t  bRegroupFormationOnEvadeDodge;             // +0x38  0
        uint8_t  bBreakApartFormationOnEvadeBreak;          // +0x39  0
        float    BreakFormationOnEvadeBreakTime;            // +0x3C  4.0
        uint8_t  bRegroupFormationOnEvadeBreak;             // +0x40  0
        // 0 BREAK_AWAY_FROM_CENTER, 1 ..._AFTERBURNER, 2 BRAKE_REVERSE, 3 OUTRUN, 5 NOTHING.
        int32_t  FormationExitMode;                         // +0x44  5
        float    FormationExitTopTurnBreakAwayThrottle;     // +0x48  1.0
        float    FormationExitRollOutrunThrottle;           // +0x4C  0
        float    FormationExitMaxTime;                      // +0x50  0
        uint8_t  bLeaderMakesMeTougher;                     // +0x54  0

        FormationUseStruct();
        FormationUseStruct& operator=(FormationUseStruct const& Other);
    };

    static_assert(offsetof(FormationUseStruct, FormationExitMode) == 0x44, "FormationUseStruct +0x44");
    static_assert(offsetof(FormationUseStruct, bLeaderMakesMeTougher) == 0x54, "FormationUseStruct +0x54");
    static_assert(sizeof(FormationUseStruct) == 0x58, "FormationUseStruct size");

    // JobStruct — ctor .text:062da980; also constructed at Personality +0x2A0; operator=
    // .text:062a8890 copies 0x4E dwords. [JobBlock] (Content FUN_06f3c190). The toughness
    // fields hold 0..4 (EASIEST..HARDEST, unknown text -> 2).
    struct COMMON_API JobStruct
    {
        // The bits of LootPreference, the "loot_preference" keywords LT_COMMODITIES /
        // LT_EQUIPMENT / LT_POTIONS (LT_ALL sets all three, LT_NONE none).
        enum ELootPreference
        {
            kLootPrefCommodities = 1,
            kLootPrefEquipment = 2,
            kLootPrefPotions = 4,
            kLootPrefAll = 7,
        };

        // The values of FAttackPreference::ShipClass, named as the [JobBlock] class keywords
        // (Content's table): 12 ends the record list.
        enum EAttackClass
        {
            kAttackClassFighter = 0,
            kAttackClassFreighter = 1,
            kAttackClassTransport = 2,
            kAttackClassGunboat = 3,
            kAttackClassCruiser = 4,
            kAttackClassCapital = 5,
            kAttackClassTradelane = 6,
            kAttackClassJumpgate = 7,
            kAttackClassWeaponsPlatform = 8,
            kAttackClassDestroyableDepot = 9,
            kAttackClassSolar = 10,
            kAttackClassAnything = 11,
            kAttackClassEnd = 12,
        };

        // FAttackPreference::WeaponFlags, the weapon keywords of "attack_preference".
        enum EAttackWeapon
        {
            kAttackWeaponGuns = 1,
            kAttackWeaponGuided = 2,
            kAttackWeaponUnguided = 4,
            kAttackWeaponTorpedo = 8,
        };

        // AttackSubtargetOrder entries, named as the "attack_subtarget_order" keywords; 7 ends the
        // list.
        enum EAttackSubtarget
        {
            kAttackSubtargetGuns = 0,
            kAttackSubtargetTurrets = 1,
            kAttackSubtargetLaunchers = 2,
            kAttackSubtargetTowers = 3,
            kAttackSubtargetEngines = 4,
            kAttackSubtargetHull = 5,
            kAttackSubtargetAnything = 6,
            kAttackSubtargetEnd = 7,
        };
        // One "attack_preference" / "attack_order" record (Content 06f3c9d8): ship class
        // (11 = ANYTHING; 12 terminates the list), range and weapon-type mask (1 GUNS,
        // 2 GUIDED, 4 UNGUIDED, 8 TORPEDO). The type name is the port's.
        struct FAttackPreference
        {
            int32_t  ShipClass;   // +0x0
            float    Range;       // +0x4
            uint32_t WeaponFlags; // +0x8
        };

        // +0x000  0. The selector get_range_threshold_value (062a87e0) maps to a range: 1 ->
        // 3333.33, 2 -> 1666.67, else 5000; TargetManager applies the same 5000 x 2/3 / 1/3
        // tiers to the target proximity limit (Sys+0x1824). No [JobBlock] key writes it.
        int32_t  RangeThreshold;
        int32_t  SceneToughnessThreshold;   // +0x004  2
        int32_t  TargetToughnessPreference; // +0x008  2
        // +0x00C: TargetManager fires combat_drift_event once the owner is this far from its
        // attack anchor. Content recognises "combat_drift_distance" in [JobBlock] but never
        // stores it, so the ctor default always applies.
        float    CombatDriftDistance;       // +0x00C  10000.0
        // +0x010: 12 records plus the terminator record. The ctor writes record 0 =
        // {11, 5000.0, 0xF} and record 1's class = 12 only; the port zeroes the rest.
        FAttackPreference AttackPreferences[13]; // +0x010
        // +0x0AC: "attack_subtarget_order" (0 GUNS .. 5 HULL, 6 ANYTHING), terminated by 7.
        // The ctor writes {6, 7}; the port zeroes the rest.
        int32_t  AttackSubtargetOrder[8];   // +0x0AC
        uint8_t  bWaitForLeaderTarget;      // +0x0CC  never written by the ctor; the port zeroes it
        float    MaximumLeaderTargetDistance; // +0x0D0  5000.0
        int32_t  FieldTargeting;            // +0x0D4  3   NEVER/LOW_DENSITY/HIGH_DENSITY/ALWAYS
        int32_t  LootPreference;            // +0x0D8  0   ELootPreference mask
        int32_t  LootFleeThreshold;         // +0x0DC  2
        // +0x0E0 / +0x0E4: the faction's "scan_for_cargo" archetype ids (Content NpcShip
        // 06f33ae1); LootBehavior matches a commodity's good id against them.
        int32_t  ScanForCargoCount;         // +0x0E0  0
        uint32_t ScanForCargo[16];          // +0x0E4  never written by the ctor; the port zeroes it
        int32_t  FleeSceneThreatStyle;      // +0x124  3
        float    FleeWhenHullDamagedPercent; // +0x128 0
        uint8_t  bFleeWhenLeaderFleesStyle; // +0x12C  1
        uint8_t  bFleeNoWeaponsStyle;       // +0x12D  1
        uint8_t  bAllowPlayerTargeting;     // +0x12E  1
        // +0x130: seeded from SCAN_CHANCE_DEFAULT; Content's PatrolGuides compares it
        // against that sentinel before using it as the scan chance.
        float    ScanChance;                // +0x130  -1.0
        uint8_t  bForceAttackFormation;     // +0x134  0
        uint8_t  bForceAttackFormationSet;  // +0x135  0   set to 1 with the key

        JobStruct();
        JobStruct& operator=(JobStruct const& Other);
    };

    static_assert(sizeof(JobStruct::FAttackPreference) == 0x0C, "attack preference stride 0xC");
    static_assert(offsetof(JobStruct, AttackPreferences) == 0x10, "JobStruct +0x10");
    static_assert(offsetof(JobStruct, AttackSubtargetOrder) == 0xAC, "JobStruct +0xAC");
    static_assert(offsetof(JobStruct, bWaitForLeaderTarget) == 0xCC, "JobStruct +0xCC");
    static_assert(offsetof(JobStruct, MaximumLeaderTargetDistance) == 0xD0, "JobStruct +0xD0");
    static_assert(offsetof(JobStruct, ScanForCargo) == 0xE4, "JobStruct +0xE4");
    static_assert(offsetof(JobStruct, FleeSceneThreatStyle) == 0x124, "JobStruct +0x124");
    static_assert(offsetof(JobStruct, ScanChance) == 0x130, "JobStruct +0x130");
    static_assert(offsetof(JobStruct, bForceAttackFormationSet) == 0x135, "JobStruct +0x135");
    static_assert(sizeof(JobStruct) == 0x138, "JobStruct size");

    EvadeDodgeUseStruct     EvadeDodgeParams;    // +0x000  size 0x58
    EvadeBreakUseStruct     EvadeBreakParams;    // +0x058  size 0x3C
    BuzzHeadTowardUseStruct BuzzHeadParams;      // +0x094  size 0x60
    BuzzPassByUseStruct     BuzzPassParams;      // +0x0F4  size 0x34
    TrailUseStruct          TrailParams;         // +0x128  size 0x1C
    StrafeUseStruct         StrafeParams;        // +0x144  size 0x0C
    EngineKillUseStruct     EngineKillParams;    // +0x150  size 0x14
    RepairUseStruct         RepairParams;        // +0x164  size 0x18
    GunUseStruct            GunParams;           // +0x17C  size 0x40
    MineUseStruct           MineParams;          // +0x1BC  size 0x0C
    MissileUseStruct        MissileParams;       // +0x1C8  size 0x24
    DamageReactionStruct    DamageReaction;      // +0x1EC  size 0x44
    MissileReactionStruct   MissileReaction;     // +0x230  size 0x10
    CountermeasureUseStruct CMParams;            // +0x240  size 0x08
    FormationUseStruct      FormationParams;     // +0x248  size 0x58
    JobStruct               JobParams;           // +0x2A0  size 0x138

    Personality();
    Personality& operator=(Personality const& Other);

    // Common.dll.c 0x48780 / 0x487E0; both are hardcoded switches in retail.
    float get_toughness_ratio(TOUGHNESS_TYPE Type);
    // Deviation: returns the unrounded ST0 value as double (retail ?..@@QAEMXZ returns
    // float; no retail module calls it).
    double get_range_threshold_value();

    // Export ordinal 1947, .rdata 0x063a05a8 = -1.0f: the "not set" sentinel the JobStruct
    // ctor stores into JobStruct::ScanChance.
    static float const SCAN_CHANCE_DEFAULT;
};

static_assert(offsetof(Personality, EvadeBreakParams) == 0x058, "Personality +0x058");
static_assert(offsetof(Personality, BuzzHeadParams)   == 0x094, "Personality +0x094");
static_assert(offsetof(Personality, BuzzPassParams)   == 0x0F4, "Personality +0x0F4");
static_assert(offsetof(Personality, TrailParams)      == 0x128, "Personality +0x128");
static_assert(offsetof(Personality, StrafeParams)     == 0x144, "Personality +0x144");
static_assert(offsetof(Personality, EngineKillParams) == 0x150, "Personality +0x150");
static_assert(offsetof(Personality, RepairParams)     == 0x164, "Personality +0x164");
static_assert(offsetof(Personality, GunParams)        == 0x17C, "Personality +0x17C");
static_assert(offsetof(Personality, MineParams)       == 0x1BC, "Personality +0x1BC");
static_assert(offsetof(Personality, MissileParams)    == 0x1C8, "Personality +0x1C8");
static_assert(offsetof(Personality, DamageReaction)   == 0x1EC, "Personality +0x1EC");
static_assert(offsetof(Personality, MissileReaction)  == 0x230, "Personality +0x230");
static_assert(offsetof(Personality, CMParams)         == 0x240, "Personality +0x240");
static_assert(offsetof(Personality, FormationParams)  == 0x248, "Personality +0x248");
static_assert(offsetof(Personality, JobParams)        == 0x2A0, "Personality +0x2A0");
static_assert(sizeof(Personality) == 0x3D8, "Personality size");

}} // namespace pub::AI
