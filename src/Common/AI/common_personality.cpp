// The Personality use structs of the pub::AI interface with their default values, and GSplinePath.
//
// These are the records that scripts and the server hand to the AI. The declarations are in
// common_personality.h and common_pubtypes.h.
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

GSplinePath& GSplinePath::operator=(GSplinePath const& other)
{
    // .text:06274100: 12 dwords, no self-check.
    std::memcpy(this, &other, sizeof(GSplinePath));
    return *this;
}

// ============================================================================
// Personality nested structs
// ============================================================================

// The default values are retail's default ctors (per-struct addresses in common_pubai.h);
// operator= is a raw copy, as retail's dword-copy loops (all plain data, no pointers).

Personality::EvadeDodgeUseStruct::EvadeDodgeUseStruct()
    : evadeActivateRange(500.0f)
    , evadeDodgeStyleWeightWaggle(0.0f)
    , evadeDodgeStyleWeightWaggleRandom(0.0f)
    , evadeDodgeStyleWeightSlide(0.0f)
    , evadeDodgeStyleWeightCorkscrew(0.0f)
    , evadeDodgeConeAngle(0.7853981852531433f)
    , evadeDodgeConeAngleVariancePercent(0.0f)
    , evadeDodgeWaggleAxisConeAngle(0.0f)
    , evadeDodgeRollAngle(0.0f)
    , evadeDodgeIntervalTime(1.0f)
    , evadeDodgeIntervalTimeVariancePercent(0.0f)
    , evadeDodgeDistance(100.0f)
    , evadeDodgeTime(10.0f)
    , evadeDodgeSlideThrottle(0.6f)
    , evadeDodgeTurnThrottle(0.6f)
    , evadeDodgeCorkscrewTurnThrottle(0.15f)
    , evadeDodgeCorkscrewRollThrottle(1.0f)
    , evadeDodgeCorkscrewRollFlipDirection(0)
    , evadeDodgeDirectionWeightLeft(0.0f)
    , evadeDodgeDirectionWeightRight(0.0f)
    , evadeDodgeDirectionWeightUp(0.0f)
    , evadeDodgeDirectionWeightDown(0.0f)
{
}

Personality::EvadeDodgeUseStruct& Personality::EvadeDodgeUseStruct::operator=(EvadeDodgeUseStruct const& other)
{
    std::memcpy(this, &other, sizeof(*this));
    return *this;
}

Personality::EvadeBreakUseStruct::EvadeBreakUseStruct()
    : evadeBreakTime(3.0f)
    , evadeBreakIntervalTime(100000.0f)
    , evadeBreakAfterburnerDelay(0.0f)
    , evadeBreakAfterburnerDelayVariancePercent(0.0f)
    , evadeBreakDirectionWeightLeft(0.0f)
    , evadeBreakDirectionWeightRight(0.0f)
    , evadeBreakDirectionWeightUp(0.0f)
    , evadeBreakDirectionWeightDown(0.0f)
    , evadeBreakRollThrottle(0.0f)
    , evadeBreakTurnThrottle(1.0f)
    , evadeBreakStyleWeightSideways(0.0f)
    , evadeBreakStyleWeightOutrun(0.0f)
    , evadeBreakStyleWeightReverse(0.0f)
    , evadeBreakAttemptReverseTime(4.0f)
    , evadeBreakReverseDistance(150.0f)
{
}

Personality::EvadeBreakUseStruct& Personality::EvadeBreakUseStruct::operator=(EvadeBreakUseStruct const& other)
{
    std::memcpy(this, &other, sizeof(*this));
    return *this;
}

Personality::BuzzHeadTowardUseStruct::BuzzHeadTowardUseStruct()
    : buzzMaxTimeToHeadAway(4.0f)
    , buzzHeadTowardStyleWeightStraightTo(0.0f)
    , buzzHeadTowardStyleWeightSlide(0.0f)
    , buzzHeadTowardStyleWeightWaggle(0.0f)
    , buzzMinDistanceToHeadToward(200.0f)
    , buzzMinDistanceToHeadTowardVariancePercent(1.0f)
    , buzzHeadTowardEngineThrottle(1.0f)
    , buzzHeadTowardTurnThrottle(1.0f)
    , buzzHeadTowardRollThrottle(0.0f)
    , buzzHeadTowardRollFlipDirection(0)
    , buzzDodgeDirectionWeightLeft(0.0f)
    , buzzDodgeDirectionWeightRight(0.0f)
    , buzzDodgeDirectionWeightUp(0.0f)
    , buzzDodgeDirectionWeightDown(0.0f)
    , buzzDodgeTurnThrottle(1.0f)
    , buzzDodgeConeAngle(0.7853981852531433f)
    , buzzDodgeConeAngleVariancePercent(0.0f)
    , buzzDodgeWaggleAxisConeAngle(0.0f)
    , buzzDodgeRollAngle(0.0f)
    , buzzDodgeIntervalTime(2.0f)
    , buzzDodgeIntervalTimeVariancePercent(0.0f)
    , buzzSlideThrottle(1.0f)
    , buzzSlideIntervalTime(2.0f)
    , buzzSlideIntervalTimeVariancePercent(0.4000000059604645f)
{
}

Personality::BuzzHeadTowardUseStruct& Personality::BuzzHeadTowardUseStruct::operator=(BuzzHeadTowardUseStruct const& other)
{
    std::memcpy(this, &other, sizeof(*this));
    return *this;
}

Personality::BuzzPassByUseStruct::BuzzPassByUseStruct()
    : buzzPassByStyleWeightStraightBy(0.0f)
    , buzzPassByStyleWeightBreakAway(0.0f)
    , buzzPassByStyleWeightEngineKill(0.0f)
    , buzzDistanceToPassBy(100.0f)
    , buzzPassByTime(3.0f)
    , buzzDropBombOnPassBy(0)
    , buzzBreakDirectionWeightLeft(0.0f)
    , buzzBreakDirectionWeightRight(0.0f)
    , buzzBreakDirectionWeightUp(0.0f)
    , buzzBreakDirectionWeightDown(0.0f)
    , buzzBreakDirectionConeAngle(0.0f)
    , buzzBreakTurnThrottle(1.0f)
    , buzzPassByRollThrottle(0.0f)
{
}

Personality::BuzzPassByUseStruct& Personality::BuzzPassByUseStruct::operator=(BuzzPassByUseStruct const& other)
{
    std::memcpy(this, &other, sizeof(*this));
    return *this;
}

Personality::TrailUseStruct::TrailUseStruct()
    : trailLockConeAngle(0.5235987901687622f)
    , trailBreakTime(2.5f)
    , trailMinNoLockTime(4.0f)
    , trailBreakRollThrottle(0.0f)
    , trailBreakAfterburner(0)
    , trailMaxTurnThrottle(1.0f)
    , trailDistance(150.0f)
{
}

Personality::TrailUseStruct& Personality::TrailUseStruct::operator=(TrailUseStruct const& other)
{
    std::memcpy(this, &other, sizeof(*this));
    return *this;
}

Personality::StrafeUseStruct::StrafeUseStruct()
    : strafeRunAwayDistance(150.0f)
    , strafeAttackThrottle(1.0f)
    , strafeTurnThrottle(1.0f)
{
}

Personality::StrafeUseStruct& Personality::StrafeUseStruct::operator=(StrafeUseStruct const& other)
{
    std::memcpy(this, &other, sizeof(*this));
    return *this;
}

Personality::EngineKillUseStruct::EngineKillUseStruct()
    : engineKillSearchTime(6.0f)
    , engineKillFaceTime(3.0f)
    , engineKillUseAfterburner(0.0f)
    , engineKillAfterburnerTime(0.5f)
    , engineKillMaxTargetDistance(700.0f)
{
}

Personality::EngineKillUseStruct& Personality::EngineKillUseStruct::operator=(EngineKillUseStruct const& other)
{
    std::memcpy(this, &other, sizeof(*this));
    return *this;
}

Personality::RepairUseStruct::RepairUseStruct()
    : useShieldRepairPreDelay(2.0f)
    , useShieldRepairAtDamagePercent(0.5f)
    , useShieldRepairPostDelay(3.0f)
    , useHullRepairPreDelay(1.0f)
    , useHullRepairAtDamagePercent(0.5f)
    , useHullRepairPostDelay(1.0f)
{
}

Personality::RepairUseStruct& Personality::RepairUseStruct::operator=(RepairUseStruct const& other)
{
    // FUN_06263b40 (ICF-shared with MarshalBuffer::operator=), no self test.
    useShieldRepairPreDelay = other.useShieldRepairPreDelay;
    useShieldRepairAtDamagePercent = other.useShieldRepairAtDamagePercent;
    useShieldRepairPostDelay = other.useShieldRepairPostDelay;
    useHullRepairPreDelay = other.useHullRepairPreDelay;
    useHullRepairAtDamagePercent = other.useHullRepairAtDamagePercent;
    useHullRepairPostDelay = other.useHullRepairPostDelay;
    return *this;
}

Personality::GunUseStruct::GunUseStruct()
    : fireStyle(FIRE_STYLE_MULTIPLE)
    , gunFireIntervalTime(0.0f)
    , gunFireIntervalVariancePercent(0.5f)
    , gunFireBurstIntervalTime(1.5f)
    , gunFireBurstIntervalVariancePercent(0.1f)
    , gunFireNoBurstIntervalTime(0.1f)
    , gunFireAccuracyConeAngle(0.0f)
    , gunFireAccuracyPower(1.0f)
    , gunFireAccuracyPowerNpc(6.0f)
    , gunRangeThreshold(1.0f)
    , gunRangeThresholdVariancePercent(0.20000000298023224f)
    , gunTargetPointSwitchTime(1.5f)
    , autoTurretIntervalTime(0.0f)
    , autoTurretBurstIntervalTime(1.0f)
    , autoTurretNoBurstIntervalTime(0.0f)
    , autoTurretBurstIntervalVariancePercent(0.1f)
{
}

Personality::GunUseStruct& Personality::GunUseStruct::operator=(GunUseStruct const& other)
{
    std::memcpy(this, &other, sizeof(*this));
    return *this;
}

Personality::MineUseStruct::MineUseStruct()
    : mineLaunchInterval(0.0f)
    , mineLaunchConeAngle(0.39269909262657166f)
    , mineLaunchRange(400.0f)
{
}

Personality::MineUseStruct& Personality::MineUseStruct::operator=(MineUseStruct const& other)
{
    std::memcpy(this, &other, sizeof(*this));
    return *this;
}

Personality::MissileUseStruct::MissileUseStruct()
    : missileLaunchRange(-1.0f)
    , missileLaunchAllowOutOfRange(0)
    , missileLaunchIntervalTime(5.0f)
    , missileLaunchIntervalVariancePercent(0.4000000059604645f)
    , missileLaunchConeAngle(0.39269909262657166f)
    , antiCruiseMissileMinDistance(150.0f)
    , antiCruiseMissileMaxDistance(2500.0f)
    , antiCruiseMissilePreFireDelay(2.0f)
    , antiCruiseMissileIntervalTime(5.0f)
{
}

Personality::MissileUseStruct& Personality::MissileUseStruct::operator=(MissileUseStruct const& other)
{
    std::memcpy(this, &other, sizeof(*this));
    return *this;
}

Personality::DamageReactionStruct::DamageReactionStruct()
    : evadeBreakDamageTriggerPercent(1.0f)
    , evadeDodgeMoreDamageTriggerPercent(0.20000000298023224f)
    , dropMinesDamageTriggerPercent(1.0f)
    , dropMinesDamageTriggerTime(1.0f)
    , engineKillFaceDamageTriggerPercent(1.0f)
    , engineKillFaceDamageTriggerTime(2.0f)
    , rollDamageTriggerPercent(1.0f)
    , rollDamageTriggerTime(1.0f)
    , afterburnerDamageTriggerPercent(1.0f)
    , afterburnerDamageTriggerTime(1.5f)
    , brakeReverseDamageTriggerPercent(1.0f)
    , fireMissilesDamageTriggerPercent(1.0f)
    , fireMissilesDamageTriggerTime(0.5f)
    , fireGunsDamageTriggerPercent(1.0f)
    , fireGunsDamageTriggerTime(1.0f)
    , field3C(0.0f) // not written by retail ctor
    , field40(0.0f) // not written by retail ctor
{
}

Personality::DamageReactionStruct& Personality::DamageReactionStruct::operator=(DamageReactionStruct const& other)
{
    std::memcpy(this, &other, sizeof(*this));
    return *this;
}

Personality::MissileReactionStruct::MissileReactionStruct()
    : evadeBreakMissileReactionTime(0.0f)
    , evadeSlideMissileReactionTime(0.0f)
    , evadeAfterburnMissileReactionTime(0.0f)
    , evadeMissileDistance(250.0f)
{
}

Personality::MissileReactionStruct& Personality::MissileReactionStruct::operator=(MissileReactionStruct const& other)
{
    std::memcpy(this, &other, sizeof(*this));
    return *this;
}

Personality::CountermeasureUseStruct::CountermeasureUseStruct()
    : countermeasureActiveTime(1.0f)
    , countermeasureUnactiveTime(0.0f)
{
}

Personality::CountermeasureUseStruct& Personality::CountermeasureUseStruct::operator=(CountermeasureUseStruct const& other)
{
    std::memcpy(this, &other, sizeof(*this));
    return *this;
}

Personality::FormationUseStruct::FormationUseStruct()
    : forceAttackFormationActiveTime(1.0f)
    , forceAttackFormationUnactiveTime(0.0f)
    , breakFormationDamageTriggerPercent(1.0f)
    , breakFormationDamageTriggerTime(4.0f)
    , breakApartFormationDamageTriggerPercent(1.0f)
    , breakApartFormationDamageTriggerTime(4.0f)
    , breakFormationMissileReactionTime(0.0f)
    , breakApartFormationMissileReactionTime(4.0f)
    , breakApartFormationOnBuzzHeadToward(0)
    , breakFormationOnBuzzHeadTowardTime(4.0f)
    , regroupFormationOnBuzzHeadToward(0)
    , breakApartFormationOnBuzzPassBy(0)
    , breakFormationOnBuzzPassByTime(4.0f)
    , regroupFormationOnBuzzPassBy(0)
    , breakApartFormationOnEvadeDodge(0)
    , breakFormationOnEvadeDodgeTime(4.0f)
    , regroupFormationOnEvadeDodge(0)
    , breakApartFormationOnEvadeBreak(0)
    , breakFormationOnEvadeBreakTime(4.0f)
    , regroupFormationOnEvadeBreak(0)
    , formationExitMode(5)
    , formationExitTopTurnBreakAwayThrottle(1.0f)
    , formationExitRollOutrunThrottle(0.0f)
    , formationExitMaxTime(0.0f)
    , leaderMakesMeTougher(0)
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
    : rangeThreshold(0)
    , sceneToughnessThreshold(2)
    , targetToughnessPreference(2)
    , combatDriftDistance(10000.0f)
    , attackPreferences()
    , attackSubtargetOrder()
    , waitForLeaderTarget(0)
    , maximumLeaderTargetDistance(5000.0f)
    , fieldTargeting(3)
    , lootPreference(0)
    , lootFleeThreshold(2)
    , scanForCargoCount(0)
    , scanForCargo()
    , fleeSceneThreatStyle(3)
    , fleeWhenHullDamagedPercent(0.0f)
    , fleeWhenLeaderFleesStyle(1)
    , fleeNoWeaponsStyle(1)
    , allowPlayerTargeting(1)
    , scanChance(SCAN_CHANCE_DEFAULT)
    , forceAttackFormation(0)
    , forceAttackFormationSet(0)
{
    attackPreferences[0].shipClass = ATTACK_CLASS_ANYTHING;
    attackPreferences[0].range = 5000.0f;
    attackPreferences[0].weaponFlags =
        ATTACK_WEAPON_GUNS | ATTACK_WEAPON_GUIDED | ATTACK_WEAPON_UNGUIDED | ATTACK_WEAPON_TORPEDO;
    attackPreferences[1].shipClass = ATTACK_CLASS_END;
    attackSubtargetOrder[0] = ATTACK_SUBTARGET_ANYTHING;
    attackSubtargetOrder[1] = ATTACK_SUBTARGET_END;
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
// (loaded at 062da9c1 and stored to JobStruct+0x130); see common_pubai.h for the write-up.
float const Personality::SCAN_CHANCE_DEFAULT = -1.0f;

Personality::Personality()
    : m_EvadeDodgeParams()
    , m_EvadeBreakParams()
    , m_BuzzHeadParams()
    , m_BuzzPassParams()
    , m_TrailParams()
    , m_StrafeParams()
    , m_EngineKillParams()
    , m_RepairParams()
    , m_GunParams()
    , m_MineParams()
    , m_MissileParams()
    , m_DamageReaction()
    , m_MissileReaction()
    , m_CMParams()
    , m_FormationParams()
    , m_JobParams()
{
}

// No user copy constructor: retail exports none (see common_pubai.h); the implicit one is the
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
    if (m_JobParams.rangeThreshold == 1)
        return (float)(base * 0.66666666666666663);
    if (m_JobParams.rangeThreshold == 2)
        return (float)(base * 0.33333333333333331);
    return 5000.0f;
}

}} // namespace pub::AI
