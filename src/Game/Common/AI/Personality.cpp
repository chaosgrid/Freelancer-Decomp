// The Personality use structs of the pub::AI interface with their default values, and GSplinePath.
//
// These are the records that scripts and the server hand to the AI. The declarations are in
// Personality.h and PubTypes.h.
//
// Retail: Common.dll, class pub::AI::Personality.

#include "Common/Personality.h"
#include "Common/IObjInspectImpl.h" // BehaviorTypes::get_behavior_id
#include <windows.h> // OutputDebugStringA
#include <cstdio>    // snprintf
#include <cstring>   // memcpy

namespace pub { namespace AI {

// ============================================================================
// GSplinePath
// ============================================================================

GSplinePath::GSplinePath()
{
    // .text:06261260: nothing is initialised.
}

// .text:06274100: 12 dwords, no self-check.
GSplinePath& GSplinePath::operator=(GSplinePath const& other) = default;

// ============================================================================
// Personality nested structs
// ============================================================================

// The default values are retail's default ctors (per-struct addresses in PubAI.h);
// operator= is a raw copy, as retail's dword-copy loops (all plain data, no pointers).

Personality::EvadeDodgeUseStruct::EvadeDodgeUseStruct()
    : EvadeActivateRange(500.0f)
    , EvadeDodgeStyleWeightWaggle(0.0f)
    , EvadeDodgeStyleWeightWaggleRandom(0.0f)
    , EvadeDodgeStyleWeightSlide(0.0f)
    , EvadeDodgeStyleWeightCorkscrew(0.0f)
    , EvadeDodgeConeAngle(0.7853981852531433f)
    , EvadeDodgeConeAngleVariancePercent(0.0f)
    , EvadeDodgeWaggleAxisConeAngle(0.0f)
    , EvadeDodgeRollAngle(0.0f)
    , EvadeDodgeIntervalTime(1.0f)
    , EvadeDodgeIntervalTimeVariancePercent(0.0f)
    , EvadeDodgeDistance(100.0f)
    , EvadeDodgeTime(10.0f)
    , EvadeDodgeSlideThrottle(0.6f)
    , EvadeDodgeTurnThrottle(0.6f)
    , EvadeDodgeCorkscrewTurnThrottle(0.15f)
    , EvadeDodgeCorkscrewRollThrottle(1.0f)
    , EvadeDodgeCorkscrewRollFlipDirection(0)
    , EvadeDodgeDirectionWeightLeft(0.0f)
    , EvadeDodgeDirectionWeightRight(0.0f)
    , EvadeDodgeDirectionWeightUp(0.0f)
    , EvadeDodgeDirectionWeightDown(0.0f)
{
}

Personality::EvadeDodgeUseStruct& Personality::EvadeDodgeUseStruct::operator=(EvadeDodgeUseStruct const& other)
{
    std::memcpy(this, &other, sizeof(*this));
    return *this;
}

Personality::EvadeBreakUseStruct::EvadeBreakUseStruct()
    : EvadeBreakTime(3.0f)
    , EvadeBreakIntervalTime(100000.0f)
    , EvadeBreakAfterburnerDelay(0.0f)
    , EvadeBreakAfterburnerDelayVariancePercent(0.0f)
    , EvadeBreakDirectionWeightLeft(0.0f)
    , EvadeBreakDirectionWeightRight(0.0f)
    , EvadeBreakDirectionWeightUp(0.0f)
    , EvadeBreakDirectionWeightDown(0.0f)
    , EvadeBreakRollThrottle(0.0f)
    , EvadeBreakTurnThrottle(1.0f)
    , EvadeBreakStyleWeightSideways(0.0f)
    , EvadeBreakStyleWeightOutrun(0.0f)
    , EvadeBreakStyleWeightReverse(0.0f)
    , EvadeBreakAttemptReverseTime(4.0f)
    , EvadeBreakReverseDistance(150.0f)
{
}

Personality::EvadeBreakUseStruct& Personality::EvadeBreakUseStruct::operator=(EvadeBreakUseStruct const& other)
{
    std::memcpy(this, &other, sizeof(*this));
    return *this;
}

Personality::BuzzHeadTowardUseStruct::BuzzHeadTowardUseStruct()
    : BuzzMaxTimeToHeadAway(4.0f)
    , BuzzHeadTowardStyleWeightStraightTo(0.0f)
    , BuzzHeadTowardStyleWeightSlide(0.0f)
    , BuzzHeadTowardStyleWeightWaggle(0.0f)
    , BuzzMinDistanceToHeadToward(200.0f)
    , BuzzMinDistanceToHeadTowardVariancePercent(1.0f)
    , BuzzHeadTowardEngineThrottle(1.0f)
    , BuzzHeadTowardTurnThrottle(1.0f)
    , BuzzHeadTowardRollThrottle(0.0f)
    , BuzzHeadTowardRollFlipDirection(0)
    , BuzzDodgeDirectionWeightLeft(0.0f)
    , BuzzDodgeDirectionWeightRight(0.0f)
    , BuzzDodgeDirectionWeightUp(0.0f)
    , BuzzDodgeDirectionWeightDown(0.0f)
    , BuzzDodgeTurnThrottle(1.0f)
    , BuzzDodgeConeAngle(0.7853981852531433f)
    , BuzzDodgeConeAngleVariancePercent(0.0f)
    , BuzzDodgeWaggleAxisConeAngle(0.0f)
    , BuzzDodgeRollAngle(0.0f)
    , BuzzDodgeIntervalTime(2.0f)
    , BuzzDodgeIntervalTimeVariancePercent(0.0f)
    , BuzzSlideThrottle(1.0f)
    , BuzzSlideIntervalTime(2.0f)
    , BuzzSlideIntervalTimeVariancePercent(0.4000000059604645f)
{
}

Personality::BuzzHeadTowardUseStruct& Personality::BuzzHeadTowardUseStruct::operator=(BuzzHeadTowardUseStruct const& other)
{
    std::memcpy(this, &other, sizeof(*this));
    return *this;
}

Personality::BuzzPassByUseStruct::BuzzPassByUseStruct()
    : BuzzPassByStyleWeightStraightBy(0.0f)
    , BuzzPassByStyleWeightBreakAway(0.0f)
    , BuzzPassByStyleWeightEngineKill(0.0f)
    , BuzzDistanceToPassBy(100.0f)
    , BuzzPassByTime(3.0f)
    , BuzzDropBombOnPassBy(0)
    , BuzzBreakDirectionWeightLeft(0.0f)
    , BuzzBreakDirectionWeightRight(0.0f)
    , BuzzBreakDirectionWeightUp(0.0f)
    , BuzzBreakDirectionWeightDown(0.0f)
    , BuzzBreakDirectionConeAngle(0.0f)
    , BuzzBreakTurnThrottle(1.0f)
    , BuzzPassByRollThrottle(0.0f)
{
}

Personality::BuzzPassByUseStruct& Personality::BuzzPassByUseStruct::operator=(BuzzPassByUseStruct const& other)
{
    std::memcpy(this, &other, sizeof(*this));
    return *this;
}

Personality::TrailUseStruct::TrailUseStruct()
    : TrailLockConeAngle(0.5235987901687622f)
    , TrailBreakTime(2.5f)
    , TrailMinNoLockTime(4.0f)
    , TrailBreakRollThrottle(0.0f)
    , TrailBreakAfterburner(0)
    , TrailMaxTurnThrottle(1.0f)
    , TrailDistance(150.0f)
{
}

Personality::TrailUseStruct& Personality::TrailUseStruct::operator=(TrailUseStruct const& other)
{
    std::memcpy(this, &other, sizeof(*this));
    return *this;
}

Personality::StrafeUseStruct::StrafeUseStruct()
    : StrafeRunAwayDistance(150.0f)
    , StrafeAttackThrottle(1.0f)
    , StrafeTurnThrottle(1.0f)
{
}

Personality::StrafeUseStruct& Personality::StrafeUseStruct::operator=(StrafeUseStruct const& other)
{
    std::memcpy(this, &other, sizeof(*this));
    return *this;
}

Personality::EngineKillUseStruct::EngineKillUseStruct()
    : EngineKillSearchTime(6.0f)
    , EngineKillFaceTime(3.0f)
    , EngineKillUseAfterburner(0.0f)
    , EngineKillAfterburnerTime(0.5f)
    , EngineKillMaxTargetDistance(700.0f)
{
}

Personality::EngineKillUseStruct& Personality::EngineKillUseStruct::operator=(EngineKillUseStruct const& other)
{
    std::memcpy(this, &other, sizeof(*this));
    return *this;
}

Personality::RepairUseStruct::RepairUseStruct()
    : UseShieldRepairPreDelay(2.0f)
    , UseShieldRepairAtDamagePercent(0.5f)
    , UseShieldRepairPostDelay(3.0f)
    , UseHullRepairPreDelay(1.0f)
    , UseHullRepairAtDamagePercent(0.5f)
    , UseHullRepairPostDelay(1.0f)
{
}

Personality::RepairUseStruct& Personality::RepairUseStruct::operator=(RepairUseStruct const& other)
{
    // FUN_06263b40 (ICF-shared with MarshalBuffer::operator=), no self test.
    UseShieldRepairPreDelay = other.UseShieldRepairPreDelay;
    UseShieldRepairAtDamagePercent = other.UseShieldRepairAtDamagePercent;
    UseShieldRepairPostDelay = other.UseShieldRepairPostDelay;
    UseHullRepairPreDelay = other.UseHullRepairPreDelay;
    UseHullRepairAtDamagePercent = other.UseHullRepairAtDamagePercent;
    UseHullRepairPostDelay = other.UseHullRepairPostDelay;
    return *this;
}

Personality::GunUseStruct::GunUseStruct()
    : GunFireStyle(FIRE_STYLE_MULTIPLE)
    , GunFireIntervalTime(0.0f)
    , GunFireIntervalVariancePercent(0.5f)
    , GunFireBurstIntervalTime(1.5f)
    , GunFireBurstIntervalVariancePercent(0.1f)
    , GunFireNoBurstIntervalTime(0.1f)
    , GunFireAccuracyConeAngle(0.0f)
    , GunFireAccuracyPower(1.0f)
    , GunFireAccuracyPowerNpc(6.0f)
    , GunRangeThreshold(1.0f)
    , GunRangeThresholdVariancePercent(0.20000000298023224f)
    , GunTargetPointSwitchTime(1.5f)
    , AutoTurretIntervalTime(0.0f)
    , AutoTurretBurstIntervalTime(1.0f)
    , AutoTurretNoBurstIntervalTime(0.0f)
    , AutoTurretBurstIntervalVariancePercent(0.1f)
{
}

Personality::GunUseStruct& Personality::GunUseStruct::operator=(GunUseStruct const& other)
{
    std::memcpy(this, &other, sizeof(*this));
    return *this;
}

Personality::MineUseStruct::MineUseStruct()
    : MineLaunchInterval(0.0f)
    , MineLaunchConeAngle(0.39269909262657166f)
    , MineLaunchRange(400.0f)
{
}

Personality::MineUseStruct& Personality::MineUseStruct::operator=(MineUseStruct const& other)
{
    std::memcpy(this, &other, sizeof(*this));
    return *this;
}

Personality::MissileUseStruct::MissileUseStruct()
    : MissileLaunchRange(-1.0f)
    , MissileLaunchAllowOutOfRange(0)
    , MissileLaunchIntervalTime(5.0f)
    , MissileLaunchIntervalVariancePercent(0.4000000059604645f)
    , MissileLaunchConeAngle(0.39269909262657166f)
    , AntiCruiseMissileMinDistance(150.0f)
    , AntiCruiseMissileMaxDistance(2500.0f)
    , AntiCruiseMissilePreFireDelay(2.0f)
    , AntiCruiseMissileIntervalTime(5.0f)
{
}

Personality::MissileUseStruct& Personality::MissileUseStruct::operator=(MissileUseStruct const& other)
{
    std::memcpy(this, &other, sizeof(*this));
    return *this;
}

Personality::DamageReactionStruct::DamageReactionStruct()
    : EvadeBreakDamageTriggerPercent(1.0f)
    , EvadeDodgeMoreDamageTriggerPercent(0.20000000298023224f)
    , DropMinesDamageTriggerPercent(1.0f)
    , DropMinesDamageTriggerTime(1.0f)
    , EngineKillFaceDamageTriggerPercent(1.0f)
    , EngineKillFaceDamageTriggerTime(2.0f)
    , RollDamageTriggerPercent(1.0f)
    , RollDamageTriggerTime(1.0f)
    , AfterburnerDamageTriggerPercent(1.0f)
    , AfterburnerDamageTriggerTime(1.5f)
    , BrakeReverseDamageTriggerPercent(1.0f)
    , FireMissilesDamageTriggerPercent(1.0f)
    , FireMissilesDamageTriggerTime(0.5f)
    , FireGunsDamageTriggerPercent(1.0f)
    , FireGunsDamageTriggerTime(1.0f)
    , Field3C(0.0f) // not written by retail ctor
    , Field40(0.0f) // not written by retail ctor
{
}

Personality::DamageReactionStruct& Personality::DamageReactionStruct::operator=(DamageReactionStruct const& other)
{
    std::memcpy(this, &other, sizeof(*this));
    return *this;
}

Personality::MissileReactionStruct::MissileReactionStruct()
    : EvadeBreakMissileReactionTime(0.0f)
    , EvadeSlideMissileReactionTime(0.0f)
    , EvadeAfterburnMissileReactionTime(0.0f)
    , EvadeMissileDistance(250.0f)
{
}

Personality::MissileReactionStruct& Personality::MissileReactionStruct::operator=(MissileReactionStruct const& other)
{
    std::memcpy(this, &other, sizeof(*this));
    return *this;
}

Personality::CountermeasureUseStruct::CountermeasureUseStruct()
    : CountermeasureActiveTime(1.0f)
    , CountermeasureUnactiveTime(0.0f)
{
}

Personality::CountermeasureUseStruct& Personality::CountermeasureUseStruct::operator=(CountermeasureUseStruct const& other)
{
    std::memcpy(this, &other, sizeof(*this));
    return *this;
}

Personality::FormationUseStruct::FormationUseStruct()
    : ForceAttackFormationActiveTime(1.0f)
    , ForceAttackFormationUnactiveTime(0.0f)
    , BreakFormationDamageTriggerPercent(1.0f)
    , BreakFormationDamageTriggerTime(4.0f)
    , BreakApartFormationDamageTriggerPercent(1.0f)
    , BreakApartFormationDamageTriggerTime(4.0f)
    , BreakFormationMissileReactionTime(0.0f)
    , BreakApartFormationMissileReactionTime(4.0f)
    , BreakApartFormationOnBuzzHeadToward(0)
    , BreakFormationOnBuzzHeadTowardTime(4.0f)
    , RegroupFormationOnBuzzHeadToward(0)
    , BreakApartFormationOnBuzzPassBy(0)
    , BreakFormationOnBuzzPassByTime(4.0f)
    , RegroupFormationOnBuzzPassBy(0)
    , BreakApartFormationOnEvadeDodge(0)
    , BreakFormationOnEvadeDodgeTime(4.0f)
    , RegroupFormationOnEvadeDodge(0)
    , BreakApartFormationOnEvadeBreak(0)
    , BreakFormationOnEvadeBreakTime(4.0f)
    , RegroupFormationOnEvadeBreak(0)
    , FormationExitMode(5)
    , FormationExitTopTurnBreakAwayThrottle(1.0f)
    , FormationExitRollOutrunThrottle(0.0f)
    , FormationExitMaxTime(0.0f)
    , LeaderMakesMeTougher(0)
{
}

Personality::FormationUseStruct& Personality::FormationUseStruct::operator=(FormationUseStruct const& other)
{
    std::memcpy(this, &other, sizeof(*this));
    return *this;
}

// .text:062da980. Retail writes attackPreferences[0], attackPreferences[1].ShipClass and
// attackSubtargetOrder[0..1] only; the rest of both arrays, waitForLeaderTarget and
// ScanForCargo are left as they were. The port zeroes them (over-initialisation).
Personality::JobStruct::JobStruct()
    : RangeThreshold(0)
    , SceneToughnessThreshold(2)
    , TargetToughnessPreference(2)
    , CombatDriftDistance(10000.0f)
    , AttackPreferences()
    , AttackSubtargetOrder()
    , WaitForLeaderTarget(0)
    , MaximumLeaderTargetDistance(5000.0f)
    , FieldTargetingMode(FIELD_TARGETING_ALWAYS)
    , LootPreferenceMask(0)
    , LootFleeThreshold(2)
    , ScanForCargoCount(0)
    , ScanForCargo()
    , FleeSceneThreatStyle(3)
    , FleeWhenHullDamagedPercent(0.0f)
    , FleeWhenLeaderFleesStyle(1)
    , FleeNoWeaponsStyle(1)
    , AllowPlayerTargeting(1)
    , ScanChance(SCAN_CHANCE_DEFAULT)
    , ForceAttackFormation(0)
    , ForceAttackFormationSet(0)
{
    AttackPreferences[0].ShipClass = ATTACK_CLASS_ANYTHING;
    AttackPreferences[0].Range = 5000.0f;
    AttackPreferences[0].WeaponFlags =
        ATTACK_WEAPON_GUNS | ATTACK_WEAPON_GUIDED | ATTACK_WEAPON_UNGUIDED | ATTACK_WEAPON_TORPEDO;
    AttackPreferences[1].ShipClass = ATTACK_CLASS_END;
    AttackSubtargetOrder[0] = ATTACK_SUBTARGET_ANYTHING;
    AttackSubtargetOrder[1] = ATTACK_SUBTARGET_END;
}

Personality::JobStruct& Personality::JobStruct::operator=(JobStruct const& other)
{
    // .text:062a8890: REP MOVSD of 0x4E dwords, no self test.
    std::memcpy(this, &other, sizeof(*this));
    return *this;
}

// ============================================================================
// Personality
// ============================================================================

// Export ordinal 1947, retail .rdata 0x063a05a8 = -1.0f. Seed for JobStruct::ScanChance
// (loaded at 062da9c1 and stored to JobStruct+0x130); see PubAI.h for the write-up.
float const Personality::SCAN_CHANCE_DEFAULT = -1.0f;

Personality::Personality()
    : EvadeDodgeParams()
    , EvadeBreakParams()
    , BuzzHeadParams()
    , BuzzPassParams()
    , TrailParams()
    , StrafeParams()
    , EngineKillParams()
    , RepairParams()
    , GunParams()
    , MineParams()
    , MissileParams()
    , DamageReaction()
    , MissileReaction()
    , CMParams()
    , FormationParams()
    , JobParams()
{
}

// No user copy constructor: retail exports none (see PubAI.h); the implicit one is the
// same bitwise copy.

Personality& Personality::operator=(Personality const& other)
{
    std::memcpy(this, &other, sizeof(*this));
    return *this;
}

float Personality::GetToughnessRatio(ToughnessType type)
{
    // RVA 0x48780: a hardcoded switch, not a table lookup.
    switch (type)
    {
    case TOUGHNESS_EASIEST: return 0.15f;
    case TOUGHNESS_EASY:    return 0.35f;
    case TOUGHNESS_EQUAL:   return 0.65f;
    case TOUGHNESS_HARD:    return 0.85f;
    case TOUGHNESS_HARDEST: return 1.0f;
    default:               return 0.5f;
    }
}

float Personality::GetRangeThresholdValue()
{
    // .text:062a87e0: 5000.0f (DAT_0639e0c8) times the doubles 2/3 (DAT_0639e0f0) / 1/3
    // (DAT_0639e0e8). Retail leaves the product on the x87 stack without rounding it to float;
    // the current compiler rounds it to float on return. No module calls this function.
    double const base = 5000.0f;
    if (JobParams.RangeThreshold == 1)
        return (float)(base * 0.66666666666666663);
    if (JobParams.RangeThreshold == 2)
        return (float)(base * 0.33333333333333331);
    return 5000.0f;
}

}} // namespace pub::AI
