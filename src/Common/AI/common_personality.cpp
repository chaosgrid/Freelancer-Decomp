// The Personality use structs of the pub::AI interface with their default values, and GSplinePath.
//
// These are the records that scripts and the server hand to the AI. The declarations are in
// common_personality.h and common_pubtypes.h.
//
// Retail: Common.dll, class pub::AI::Personality.

#include "common_personality.h"
#include "common_iface.h" // BehaviorTypes::get_behavior_id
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

GSplinePath& GSplinePath::operator=(GSplinePath const& Other)
{
    // .text:06274100: 12 dwords, no self-check.
    std::memcpy(this, &Other, sizeof(GSplinePath));
    return *this;
}

// ============================================================================
// Personality nested structs
// ============================================================================

// The default values are retail's default ctors (per-struct addresses in common_pubai.h);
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
    , bEvadeDodgeCorkscrewRollFlipDirection(0)
    , EvadeDodgeDirectionWeightLeft(0.0f)
    , EvadeDodgeDirectionWeightRight(0.0f)
    , EvadeDodgeDirectionWeightUp(0.0f)
    , EvadeDodgeDirectionWeightDown(0.0f)
{
}

Personality::EvadeDodgeUseStruct& Personality::EvadeDodgeUseStruct::operator=(EvadeDodgeUseStruct const& Other)
{
    std::memcpy(this, &Other, sizeof(*this));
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

Personality::EvadeBreakUseStruct& Personality::EvadeBreakUseStruct::operator=(EvadeBreakUseStruct const& Other)
{
    std::memcpy(this, &Other, sizeof(*this));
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
    , bBuzzHeadTowardRollFlipDirection(0)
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

Personality::BuzzHeadTowardUseStruct& Personality::BuzzHeadTowardUseStruct::operator=(BuzzHeadTowardUseStruct const& Other)
{
    std::memcpy(this, &Other, sizeof(*this));
    return *this;
}

Personality::BuzzPassByUseStruct::BuzzPassByUseStruct()
    : BuzzPassByStyleWeightStraightBy(0.0f)
    , BuzzPassByStyleWeightBreakAway(0.0f)
    , BuzzPassByStyleWeightEngineKill(0.0f)
    , BuzzDistanceToPassBy(100.0f)
    , BuzzPassByTime(3.0f)
    , bBuzzDropBombOnPassBy(0)
    , BuzzBreakDirectionWeightLeft(0.0f)
    , BuzzBreakDirectionWeightRight(0.0f)
    , BuzzBreakDirectionWeightUp(0.0f)
    , BuzzBreakDirectionWeightDown(0.0f)
    , BuzzBreakDirectionConeAngle(0.0f)
    , BuzzBreakTurnThrottle(1.0f)
    , BuzzPassByRollThrottle(0.0f)
{
}

Personality::BuzzPassByUseStruct& Personality::BuzzPassByUseStruct::operator=(BuzzPassByUseStruct const& Other)
{
    std::memcpy(this, &Other, sizeof(*this));
    return *this;
}

Personality::TrailUseStruct::TrailUseStruct()
    : TrailLockConeAngle(0.5235987901687622f)
    , TrailBreakTime(2.5f)
    , TrailMinNoLockTime(4.0f)
    , TrailBreakRollThrottle(0.0f)
    , bTrailBreakAfterburner(0)
    , TrailMaxTurnThrottle(1.0f)
    , TrailDistance(150.0f)
{
}

Personality::TrailUseStruct& Personality::TrailUseStruct::operator=(TrailUseStruct const& Other)
{
    std::memcpy(this, &Other, sizeof(*this));
    return *this;
}

Personality::StrafeUseStruct::StrafeUseStruct()
    : StrafeRunAwayDistance(150.0f)
    , StrafeAttackThrottle(1.0f)
    , StrafeTurnThrottle(1.0f)
{
}

Personality::StrafeUseStruct& Personality::StrafeUseStruct::operator=(StrafeUseStruct const& Other)
{
    std::memcpy(this, &Other, sizeof(*this));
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

Personality::EngineKillUseStruct& Personality::EngineKillUseStruct::operator=(EngineKillUseStruct const& Other)
{
    std::memcpy(this, &Other, sizeof(*this));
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

Personality::RepairUseStruct& Personality::RepairUseStruct::operator=(RepairUseStruct const& Other)
{
    // FUN_06263b40 (ICF-shared with MarshalBuffer::operator=), no self test.
    UseShieldRepairPreDelay = Other.UseShieldRepairPreDelay;
    UseShieldRepairAtDamagePercent = Other.UseShieldRepairAtDamagePercent;
    UseShieldRepairPostDelay = Other.UseShieldRepairPostDelay;
    UseHullRepairPreDelay = Other.UseHullRepairPreDelay;
    UseHullRepairAtDamagePercent = Other.UseHullRepairAtDamagePercent;
    UseHullRepairPostDelay = Other.UseHullRepairPostDelay;
    return *this;
}

Personality::GunUseStruct::GunUseStruct()
    : FireStyle(kFireStyleMultiple)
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

Personality::GunUseStruct& Personality::GunUseStruct::operator=(GunUseStruct const& Other)
{
    std::memcpy(this, &Other, sizeof(*this));
    return *this;
}

Personality::MineUseStruct::MineUseStruct()
    : MineLaunchInterval(0.0f)
    , MineLaunchConeAngle(0.39269909262657166f)
    , MineLaunchRange(400.0f)
{
}

Personality::MineUseStruct& Personality::MineUseStruct::operator=(MineUseStruct const& Other)
{
    std::memcpy(this, &Other, sizeof(*this));
    return *this;
}

Personality::MissileUseStruct::MissileUseStruct()
    : MissileLaunchRange(-1.0f)
    , bMissileLaunchAllowOutOfRange(0)
    , MissileLaunchIntervalTime(5.0f)
    , MissileLaunchIntervalVariancePercent(0.4000000059604645f)
    , MissileLaunchConeAngle(0.39269909262657166f)
    , AntiCruiseMissileMinDistance(150.0f)
    , AntiCruiseMissileMaxDistance(2500.0f)
    , AntiCruiseMissilePreFireDelay(2.0f)
    , AntiCruiseMissileIntervalTime(5.0f)
{
}

Personality::MissileUseStruct& Personality::MissileUseStruct::operator=(MissileUseStruct const& Other)
{
    std::memcpy(this, &Other, sizeof(*this));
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
    , Field_3C(0.0f) // not written by retail ctor
    , Field_40(0.0f) // not written by retail ctor
{
}

Personality::DamageReactionStruct& Personality::DamageReactionStruct::operator=(DamageReactionStruct const& Other)
{
    std::memcpy(this, &Other, sizeof(*this));
    return *this;
}

Personality::MissileReactionStruct::MissileReactionStruct()
    : EvadeBreakMissileReactionTime(0.0f)
    , EvadeSlideMissileReactionTime(0.0f)
    , EvadeAfterburnMissileReactionTime(0.0f)
    , EvadeMissileDistance(250.0f)
{
}

Personality::MissileReactionStruct& Personality::MissileReactionStruct::operator=(MissileReactionStruct const& Other)
{
    std::memcpy(this, &Other, sizeof(*this));
    return *this;
}

Personality::CountermeasureUseStruct::CountermeasureUseStruct()
    : CountermeasureActiveTime(1.0f)
    , CountermeasureUnactiveTime(0.0f)
{
}

Personality::CountermeasureUseStruct& Personality::CountermeasureUseStruct::operator=(CountermeasureUseStruct const& Other)
{
    std::memcpy(this, &Other, sizeof(*this));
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
    , bBreakApartFormationOnBuzzHeadToward(0)
    , BreakFormationOnBuzzHeadTowardTime(4.0f)
    , bRegroupFormationOnBuzzHeadToward(0)
    , bBreakApartFormationOnBuzzPassBy(0)
    , BreakFormationOnBuzzPassByTime(4.0f)
    , bRegroupFormationOnBuzzPassBy(0)
    , bBreakApartFormationOnEvadeDodge(0)
    , BreakFormationOnEvadeDodgeTime(4.0f)
    , bRegroupFormationOnEvadeDodge(0)
    , bBreakApartFormationOnEvadeBreak(0)
    , BreakFormationOnEvadeBreakTime(4.0f)
    , bRegroupFormationOnEvadeBreak(0)
    , FormationExitMode(5)
    , FormationExitTopTurnBreakAwayThrottle(1.0f)
    , FormationExitRollOutrunThrottle(0.0f)
    , FormationExitMaxTime(0.0f)
    , bLeaderMakesMeTougher(0)
{
}

Personality::FormationUseStruct& Personality::FormationUseStruct::operator=(FormationUseStruct const& Other)
{
    std::memcpy(this, &Other, sizeof(*this));
    return *this;
}

// .text:062da980. Retail writes AttackPreferences[0], AttackPreferences[1].ShipClass and
// AttackSubtargetOrder[0..1] only; the rest of both arrays, bWaitForLeaderTarget and
// ScanForCargo are left as they were. The port zeroes them (over-initialisation).
Personality::JobStruct::JobStruct()
    : RangeThreshold(0)
    , SceneToughnessThreshold(2)
    , TargetToughnessPreference(2)
    , CombatDriftDistance(10000.0f)
    , AttackPreferences()
    , AttackSubtargetOrder()
    , bWaitForLeaderTarget(0)
    , MaximumLeaderTargetDistance(5000.0f)
    , FieldTargeting(3)
    , LootPreference(0)
    , LootFleeThreshold(2)
    , ScanForCargoCount(0)
    , ScanForCargo()
    , FleeSceneThreatStyle(3)
    , FleeWhenHullDamagedPercent(0.0f)
    , bFleeWhenLeaderFleesStyle(1)
    , bFleeNoWeaponsStyle(1)
    , bAllowPlayerTargeting(1)
    , ScanChance(SCAN_CHANCE_DEFAULT)
    , bForceAttackFormation(0)
    , bForceAttackFormationSet(0)
{
    AttackPreferences[0].ShipClass = kAttackClassAnything;
    AttackPreferences[0].Range = 5000.0f;
    AttackPreferences[0].WeaponFlags =
        kAttackWeaponGuns | kAttackWeaponGuided | kAttackWeaponUnguided | kAttackWeaponTorpedo;
    AttackPreferences[1].ShipClass = kAttackClassEnd;
    AttackSubtargetOrder[0] = kAttackSubtargetAnything;
    AttackSubtargetOrder[1] = kAttackSubtargetEnd;
}

Personality::JobStruct& Personality::JobStruct::operator=(JobStruct const& Other)
{
    // .text:062a8890: REP MOVSD of 0x4E dwords, no self test.
    std::memcpy(this, &Other, sizeof(*this));
    return *this;
}

// ============================================================================
// Personality
// ============================================================================

// Export ordinal 1947, retail .rdata 0x063a05a8 = -1.0f. Seed for JobStruct::ScanChance
// (loaded at 062da9c1 and stored to JobStruct+0x130); see common_pubai.h for the write-up.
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

// No user copy constructor: retail exports none (see common_pubai.h); the implicit one is the
// same bitwise copy.

Personality& Personality::operator=(Personality const& Other)
{
    std::memcpy(this, &Other, sizeof(*this));
    return *this;
}

float Personality::get_toughness_ratio(TOUGHNESS_TYPE Type)
{
    // RVA 0x48780: a hardcoded switch, not a table lookup.
    switch (Type)
    {
    case ToughnessEasiest: return 0.15f;
    case ToughnessEasy:    return 0.35f;
    case ToughnessEqual:   return 0.65f;
    case ToughnessHard:    return 0.85f;
    case ToughnessHardest: return 1.0f;
    default:               return 0.5f;
    }
}

float Personality::get_range_threshold_value()
{
    // .text:062a87e0: 5000.0f (DAT_0639e0c8) times the doubles 2/3 (DAT_0639e0f0) / 1/3
    // (DAT_0639e0e8). Retail leaves the product on the x87 stack without rounding it to float;
    // the current compiler rounds it to float on return. No module calls this function.
    double const Base = 5000.0f;
    if (JobParams.RangeThreshold == 1)
        return static_cast<float>(Base * 0.66666666666666663);
    if (JobParams.RangeThreshold == 2)
        return static_cast<float>(Base * 0.33333333333333331);
    return 5000.0f;
}

}} // namespace pub::AI
