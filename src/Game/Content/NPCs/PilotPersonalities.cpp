// Loader and lookups of the pilot personalities declared in PilotPersonalities.h.
//
// The std::map instantiations retail emits for the seventeen maps (_Insert / _Buynode / _Erase
// / _Lrotate / _Rrotate / iterator steps) and the per-map construct / atexit-destroy thunks
// are the std::map objects themselves.
//
// Retail: Content.dll, TU45.

#include "PilotPersonalities.h"

#include "Core/StaticIDs.h"
#include "Common/INIReader.h"

#include <cstdlib>
#include <cstring>
#include <map>
#include <utility>

// Types and helpers local to this file.
namespace
{
    typedef pub::AI::Personality Personality;

    // Value of a DAT_06fd0aa0 node (node+0x10, 0x11 dwords), filled by
    // FUN_06f3cc10 in the order of its locals local_50..local_10.
    // Retail size 0x44.
    struct PilotRefs
    {
        IDString inherit;           // +0x00 inherit
        IDString evadeDodge;        // +0x04 evade_dodge_id
        IDString evadeBreak;        // +0x08 evade_break_id
        IDString buzzHeadToward;    // +0x0C buzz_head_toward_id
        IDString buzzPassBy;        // +0x10 buzz_pass_by_id
        IDString trail;             // +0x14 trail_id
        IDString strafe;            // +0x18 strafe_id
        IDString engineKill;        // +0x1C engine_kill_id
        IDString repair;            // +0x20 repair_id
        IDString gun;               // +0x24 gun_id
        IDString mine;              // +0x28 mine_id
        IDString missile;           // +0x2C missile_id
        IDString damageReaction;    // +0x30 damage_reaction_id
        IDString missileReaction;   // +0x34 missile_reaction_id
        IDString countermeasure;    // +0x38 countermeasure_id
        IDString formation;         // +0x3C formation_id
        IDString job;               // +0x40 job_id
    };

    // Retail construction order (_initterm 06fcdca0.., one construct/atexit
    // thunk pair per map): pilots first, Job last.
    std::map<unsigned int, PilotRefs> g_Pilots;                                             // DAT_06fd0aa0
    std::map<unsigned int, Personality::EvadeDodgeUseStruct> g_EvadeDodgeBlocks;           // DAT_06fd0a8c
    std::map<unsigned int, Personality::EvadeBreakUseStruct> g_EvadeBreakBlocks;           // DAT_06fd0a78
    std::map<unsigned int, Personality::BuzzHeadTowardUseStruct> g_BuzzHeadTowardBlocks;   // DAT_06fd0a64
    std::map<unsigned int, Personality::BuzzPassByUseStruct> g_BuzzPassByBlocks;           // DAT_06fd0a50
    std::map<unsigned int, Personality::TrailUseStruct> g_TrailBlocks;                     // DAT_06fd0a3c
    std::map<unsigned int, Personality::StrafeUseStruct> g_StrafeBlocks;                   // DAT_06fd0a28
    std::map<unsigned int, Personality::EngineKillUseStruct> g_EngineKillBlocks;           // DAT_06fd0a14
    std::map<unsigned int, Personality::RepairUseStruct> g_RepairBlocks;                   // DAT_06fd0a00
    std::map<unsigned int, Personality::GunUseStruct> g_GunBlocks;                         // DAT_06fd09ec
    std::map<unsigned int, Personality::MineUseStruct> g_MineBlocks;                       // DAT_06fd09d8
    std::map<unsigned int, Personality::MissileUseStruct> g_MissileBlocks;                 // DAT_06fd09c4
    std::map<unsigned int, Personality::DamageReactionStruct> g_DamageReactionBlocks;      // DAT_06fd09b0
    std::map<unsigned int, Personality::MissileReactionStruct> g_MissileReactionBlocks;    // DAT_06fd099c
    std::map<unsigned int, Personality::CountermeasureUseStruct> g_CountermeasureBlocks;   // DAT_06fd0988
    std::map<unsigned int, Personality::FormationUseStruct> g_FormationBlocks;             // DAT_06fd0974
    std::map<unsigned int, Personality::JobStruct> g_JobBlocks;                            // DAT_06fd0960

    // .rdata DAT_06fb6060: degrees -> radians (a float multiply).
    float const DEG_TO_RAD = 0.017453292f;

    // DAT_06fd0ab8: FUN_06f3c9b0 copies the weapon-type parameter here and
    // _strupr's it before the strstr tests.
    char g_AttackPreferenceWeapons[256];

    typedef Personality::JobStruct JobStruct;

    // .rdata 06fb95e8..06fb97b8: 12 records of {char Name[0x20]; int classID;}
    // (stride 0x24), read by attack_order (06f3c190) and FUN_06f3c9b0.
    struct ShipClassName
    {
        char const* name;
        int classID;
    };

    ShipClassName const g_ShipClassNames[12] = {
        { "FIGHTER", JobStruct::ATTACK_CLASS_FIGHTER },
        { "FREIGHTER", JobStruct::ATTACK_CLASS_FREIGHTER },
        { "TRANSPORT", JobStruct::ATTACK_CLASS_TRANSPORT },
        { "GUNBOAT", JobStruct::ATTACK_CLASS_GUNBOAT },
        { "CRUISER", JobStruct::ATTACK_CLASS_CRUISER },
        { "CAPITAL", JobStruct::ATTACK_CLASS_CAPITAL },
        { "TRADELANE", JobStruct::ATTACK_CLASS_TRADELANE },
        { "JUMPGATE", JobStruct::ATTACK_CLASS_JUMPGATE },
        { "WEAPONS_PLATFORM", JobStruct::ATTACK_CLASS_WEAPONS_PLATFORM },
        { "DESTROYABLE_DEPOT", JobStruct::ATTACK_CLASS_DESTROYABLE_DEPOT },
        { "SOLAR", JobStruct::ATTACK_CLASS_SOLAR },
        { "ANYTHING", JobStruct::ATTACK_CLASS_ANYTHING },
    };

    // JobStruct +0x10: attack preference records {class, range, weapon flags},
    // stride 0xC, terminated by class 0xC.
    typedef Personality::JobStruct::AttackPreference AttackPreference;

    // FUN_06f3c970, also inlined at every other TRUE/FALSE key of the block loaders.
    bool ParseTrueFalse(char const* text)
    {
        if (_stricmp(text, "TRUE") == 0)
            return true;
        return _stricmp(text, "FALSE") != 0;
    }

    // JobBlock EASIEST..HARDEST keys (inlined in FUN_06f3c190).
    int ParseToughness(char const* text)
    {
        if (_stricmp(text, "EASIEST") == 0)
            return 0;
        if (_stricmp(text, "EASY") == 0)
            return 1;
        if (_stricmp(text, "EQUAL") == 0)
            return 2;
        if (_stricmp(text, "HARD") == 0)
            return 3;
        return _stricmp(text, "HARDEST") == 0 ? 4 : 2;
    }

    // FUN_06f3a2d0: [EvadeDodgeBlock] values.
    void LoadEvadeDodgeBlock(INIReader* reader, Personality::EvadeDodgeUseStruct* out, IDString* outNickname)
    {
        char name[256];
        if (!reader->ReadValue())
            return;
        do
        {
            if (reader->IsValue("nickname"))
                outNickname->m_ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("evade_activate_range"))
                out->evadeActivateRange = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_dodge_cone_angle"))
                out->evadeDodgeConeAngle = reader->GetValueFloat(0) * DEG_TO_RAD;
            else if (reader->IsValue("evade_dodge_cone_angle_variance_percent"))
                out->evadeDodgeConeAngleVariancePercent = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_dodge_waggle_axis_cone_angle"))
                out->evadeDodgeWaggleAxisConeAngle = reader->GetValueFloat(0) * DEG_TO_RAD;
            else if (reader->IsValue("evade_dodge_roll_angle"))
                out->evadeDodgeRollAngle = reader->GetValueFloat(0) * DEG_TO_RAD;
            else if (reader->IsValue("evade_dodge_interval_time"))
                out->evadeDodgeIntervalTime = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_dodge_interval_time_variance_percent"))
                out->evadeDodgeIntervalTimeVariancePercent = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_dodge_distance"))
                out->evadeDodgeDistance = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_dodge_time"))
                out->evadeDodgeTime = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_dodge_slide_throttle"))
                out->evadeDodgeSlideThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_dodge_turn_throttle"))
                out->evadeDodgeTurnThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_dodge_corkscrew_roll_throttle"))
                out->evadeDodgeCorkscrewRollThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_dodge_corkscrew_roll_flip_direction"))
                out->evadeDodgeCorkscrewRollFlipDirection = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("evade_dodge_corkscrew_turn_throttle"))
                out->evadeDodgeCorkscrewTurnThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_dodge_direction_weight"))
            {
                std::strcpy(name, reader->GetValueString(0));
                float weight = reader->GetValueFloat(1);
                if (_stricmp(name, "RIGHT") == 0)
                    out->evadeDodgeDirectionWeightRight = weight;
                else if (_stricmp(name, "LEFT") == 0)
                    out->evadeDodgeDirectionWeightLeft = weight;
                else if (_stricmp(name, "UP") == 0)
                    out->evadeDodgeDirectionWeightUp = weight;
                else if (_stricmp(name, "DOWN") == 0)
                    out->evadeDodgeDirectionWeightDown = weight;
            }
            else if (reader->IsValue("evade_dodge_style_weight"))
            {
                std::strcpy(name, reader->GetValueString(0));
                float weight = reader->GetValueFloat(1);
                if (_stricmp(name, "WAGGLE") == 0)
                    out->evadeDodgeStyleWeightWaggle = weight;
                else if (_stricmp(name, "WAGGLE_RANDOM") == 0)
                    out->evadeDodgeStyleWeightWaggleRandom = weight;
                else if (_stricmp(name, "SLIDE") == 0)
                    out->evadeDodgeStyleWeightSlide = weight;
                else if (_stricmp(name, "CORKSCREW") == 0)
                    out->evadeDodgeStyleWeightCorkscrew = weight;
            }
        } while (reader->ReadValue());
    }

    // FUN_06f3a690: [EvadeBreakBlock] values.
    void LoadEvadeBreakBlock(INIReader* reader, Personality::EvadeBreakUseStruct* out, IDString* outNickname)
    {
        char name[256];
        if (!reader->ReadValue())
            return;
        do
        {
            if (reader->IsValue("nickname"))
                outNickname->m_ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("evade_break_time"))
                out->evadeBreakTime = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_break_interval_time"))
                out->evadeBreakIntervalTime = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_break_afterburner_delay"))
                out->evadeBreakAfterburnerDelay = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_break_afterburner_delay_variance_percent"))
                out->evadeBreakAfterburnerDelayVariancePercent = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_break_direction_weight"))
            {
                std::strcpy(name, reader->GetValueString(0));
                float weight = reader->GetValueFloat(1);
                if (_stricmp(name, "RIGHT") == 0)
                    out->evadeBreakDirectionWeightRight = weight;
                else if (_stricmp(name, "LEFT") == 0)
                    out->evadeBreakDirectionWeightLeft = weight;
                else if (_stricmp(name, "UP") == 0)
                    out->evadeBreakDirectionWeightUp = weight;
                else if (_stricmp(name, "DOWN") == 0)
                    out->evadeBreakDirectionWeightDown = weight;
            }
            else if (reader->IsValue("evade_break_roll_throttle"))
                out->evadeBreakRollThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_break_turn_throttle"))
                out->evadeBreakTurnThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_break_style_weight"))
            {
                std::strcpy(name, reader->GetValueString(0));
                float weight = reader->GetValueFloat(1);
                if (_stricmp(name, "SIDEWAYS") == 0)
                    out->evadeBreakStyleWeightSideways = weight;
                else if (_stricmp(name, "OUTRUN") == 0)
                    out->evadeBreakStyleWeightOutrun = weight;
                else if (_stricmp(name, "REVERSE") == 0)
                    out->evadeBreakStyleWeightReverse = weight;
            }
            else if (reader->IsValue("evade_break_attempt_reverse_time"))
                out->evadeBreakAttemptReverseTime = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_break_reverse_distance"))
                out->evadeBreakReverseDistance = reader->GetValueFloat(0);
        } while (reader->ReadValue());
    }

    // FUN_06f3a940: [BuzzHeadTowardBlock] values.
    void LoadBuzzHeadTowardBlock(INIReader* reader, Personality::BuzzHeadTowardUseStruct* out,
                                 IDString* outNickname)
    {
        char name[256];
        if (!reader->ReadValue())
            return;
        do
        {
            if (reader->IsValue("nickname"))
                outNickname->m_ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("buzz_head_toward_style_weight"))
            {
                std::strcpy(name, reader->GetValueString(0));
                float weight = reader->GetValueFloat(1);
                if (_stricmp(name, "STRAIGHT_TO") == 0)
                    out->buzzHeadTowardStyleWeightStraightTo = weight;
                else if (_stricmp(name, "SLIDE") == 0)
                    out->buzzHeadTowardStyleWeightSlide = weight;
                else if (_stricmp(name, "WAGGLE") == 0)
                    out->buzzHeadTowardStyleWeightWaggle = weight;
            }
            else if (reader->IsValue("buzz_min_distance_to_head_toward"))
                out->buzzMinDistanceToHeadToward = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_min_distance_to_head_toward_variance_percent"))
                out->buzzMinDistanceToHeadTowardVariancePercent = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_max_time_to_head_away"))
                out->buzzMaxTimeToHeadAway = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_head_toward_engine_throttle"))
                out->buzzHeadTowardEngineThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_head_toward_turn_throttle"))
                out->buzzHeadTowardTurnThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_head_toward_roll_throttle"))
                out->buzzHeadTowardRollThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_head_toward_roll_flip_direction"))
                out->buzzHeadTowardRollFlipDirection = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("buzz_slide_throttle"))
                out->buzzSlideThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_slide_interval_time"))
                out->buzzSlideIntervalTime = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_slide_interval_time_variance_percent"))
                out->buzzSlideIntervalTimeVariancePercent = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_dodge_direction_weight"))
            {
                std::strcpy(name, reader->GetValueString(0));
                float weight = reader->GetValueFloat(1);
                if (_stricmp(name, "RIGHT") == 0)
                    out->buzzDodgeDirectionWeightRight = weight;
                else if (_stricmp(name, "LEFT") == 0)
                    out->buzzDodgeDirectionWeightLeft = weight;
                else if (_stricmp(name, "UP") == 0)
                    out->buzzDodgeDirectionWeightUp = weight;
                else if (_stricmp(name, "DOWN") == 0)
                    out->buzzDodgeDirectionWeightDown = weight;
            }
            else if (reader->IsValue("buzz_dodge_turn_throttle"))
                out->buzzDodgeTurnThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_dodge_cone_angle"))
                out->buzzDodgeConeAngle = reader->GetValueFloat(0) * DEG_TO_RAD;
            else if (reader->IsValue("buzz_dodge_cone_angle_variance_percent"))
                out->buzzDodgeConeAngleVariancePercent = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_dodge_waggle_axis_cone_angle"))
                out->buzzDodgeWaggleAxisConeAngle = reader->GetValueFloat(0) * DEG_TO_RAD;
            else if (reader->IsValue("buzz_dodge_roll_angle"))
                out->buzzDodgeRollAngle = reader->GetValueFloat(0) * DEG_TO_RAD;
            else if (reader->IsValue("buzz_dodge_interval_time"))
                out->buzzDodgeIntervalTime = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_dodge_interval_time_variance_percent"))
                out->buzzDodgeIntervalTimeVariancePercent = reader->GetValueFloat(0);
        } while (reader->ReadValue());
    }

    // FUN_06f3ad40: [BuzzPassByBlock] values.
    void LoadBuzzPassByBlock(INIReader* reader, Personality::BuzzPassByUseStruct* out, IDString* outNickname)
    {
        char name[256];
        if (!reader->ReadValue())
            return;
        do
        {
            if (reader->IsValue("nickname"))
                outNickname->m_ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("buzz_pass_by_style_weight"))
            {
                std::strcpy(name, reader->GetValueString(0));
                float weight = reader->GetValueFloat(1);
                if (_stricmp(name, "BREAK_AWAY") == 0)
                    out->buzzPassByStyleWeightBreakAway = weight;
                else if (_stricmp(name, "STRAIGHT_BY") == 0)
                    out->buzzPassByStyleWeightStraightBy = weight;
                else if (_stricmp(name, "ENGINE_KILL") == 0)
                    out->buzzPassByStyleWeightEngineKill = weight;
            }
            else if (reader->IsValue("buzz_distance_to_pass_by"))
                out->buzzDistanceToPassBy = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_pass_by_time"))
                out->buzzPassByTime = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_break_direction_weight"))
            {
                std::strcpy(name, reader->GetValueString(0));
                float weight = reader->GetValueFloat(1);
                if (_stricmp(name, "RIGHT") == 0)
                    out->buzzBreakDirectionWeightRight = weight;
                else if (_stricmp(name, "LEFT") == 0)
                    out->buzzBreakDirectionWeightLeft = weight;
                else if (_stricmp(name, "UP") == 0)
                    out->buzzBreakDirectionWeightUp = weight;
                else if (_stricmp(name, "DOWN") == 0)
                    out->buzzBreakDirectionWeightDown = weight;
            }
            else if (reader->IsValue("buzz_break_direction_cone_angle"))
                out->buzzBreakDirectionConeAngle = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_break_turn_throttle"))
                out->buzzBreakTurnThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_pass_by_roll_throttle"))
                out->buzzPassByRollThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_drop_bomb_on_pass_by"))
                out->buzzDropBombOnPassBy = ParseTrueFalse(reader->GetValueString());
        } while (reader->ReadValue());
    }

    // FUN_06f3b030: [TrailBlock] values.
    void LoadTrailBlock(INIReader* reader, Personality::TrailUseStruct* out, IDString* outNickname)
    {
        if (!reader->ReadValue())
            return;
        do
        {
            if (reader->IsValue("nickname"))
                outNickname->m_ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("trail_lock_cone_angle"))
                out->trailLockConeAngle = reader->GetValueFloat(0) * DEG_TO_RAD;
            else if (reader->IsValue("trail_break_time"))
                out->trailBreakTime = reader->GetValueFloat(0);
            else if (reader->IsValue("trail_min_no_lock_time"))
                out->trailMinNoLockTime = reader->GetValueFloat(0);
            else if (reader->IsValue("trail_break_roll_throttle"))
                out->trailBreakRollThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("trail_break_afterburner"))
                out->trailBreakAfterburner = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("trail_max_turn_throttle"))
                out->trailMaxTurnThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("trail_distance"))
                out->trailDistance = reader->GetValueFloat(0);
        } while (reader->ReadValue());
    }

    // FUN_06f3b190: [StrafeBlock] values.
    void LoadStrafeBlock(INIReader* reader, Personality::StrafeUseStruct* out, IDString* outNickname)
    {
        if (!reader->ReadValue())
            return;
        do
        {
            if (reader->IsValue("nickname"))
                outNickname->m_ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("strafe_run_away_distance"))
                out->strafeRunAwayDistance = reader->GetValueFloat(0);
            else if (reader->IsValue("strafe_attack_throttle"))
                out->strafeAttackThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("strafe_turn_throttle"))
                out->strafeTurnThrottle = reader->GetValueFloat(0);
        } while (reader->ReadValue());
    }

    // FUN_06f3b240: [EngineKillBlock] values.
    void LoadEngineKillBlock(INIReader* reader, Personality::EngineKillUseStruct* out, IDString* outNickname)
    {
        if (!reader->ReadValue())
            return;
        do
        {
            if (reader->IsValue("nickname"))
                outNickname->m_ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("engine_kill_search_time"))
                out->engineKillSearchTime = reader->GetValueFloat(0);
            else if (reader->IsValue("engine_kill_face_time"))
                out->engineKillFaceTime = reader->GetValueFloat(0);
            else if (reader->IsValue("engine_kill_use_afterburner"))
            {
                // The bool is stored as a float.
                out->engineKillUseAfterburner = (float)(ParseTrueFalse(reader->GetValueString()) ? 1 : 0);
            }
            else if (reader->IsValue("engine_kill_afterburner_time"))
                out->engineKillAfterburnerTime = reader->GetValueFloat(0);
            else if (reader->IsValue("engine_kill_max_target_distance"))
                out->engineKillMaxTargetDistance = reader->GetValueFloat(0);
        } while (reader->ReadValue());
    }

    // FUN_06f3b370: [RepairBlock] values.
    void LoadRepairBlock(INIReader* reader, Personality::RepairUseStruct* out, IDString* outNickname)
    {
        if (!reader->ReadValue())
            return;
        do
        {
            if (reader->IsValue("nickname"))
                outNickname->m_ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("use_shield_repair_pre_delay"))
                out->useShieldRepairPreDelay = reader->GetValueFloat(0);
            else if (reader->IsValue("use_shield_repair_post_delay"))
                out->useShieldRepairPostDelay = reader->GetValueFloat(0);
            else if (reader->IsValue("use_shield_repair_at_damage_percent"))
                out->useShieldRepairAtDamagePercent = reader->GetValueFloat(0);
            else if (reader->IsValue("use_hull_repair_pre_delay"))
                out->useHullRepairPreDelay = reader->GetValueFloat(0);
            else if (reader->IsValue("use_hull_repair_post_delay"))
                out->useHullRepairPostDelay = reader->GetValueFloat(0);
            else if (reader->IsValue("use_hull_repair_at_damage_percent"))
                out->useHullRepairAtDamagePercent = reader->GetValueFloat(0);
        } while (reader->ReadValue());
    }

    // FUN_06f3b470: [GunBlock] values.
    void LoadGunBlock(INIReader* reader, Personality::GunUseStruct* out, IDString* outNickname)
    {
        if (!reader->ReadValue())
            return;
        do
        {
            if (reader->IsValue("nickname"))
                outNickname->m_ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("gun_fire_interval_time"))
                out->gunFireIntervalTime = reader->GetValueFloat(0);
            else if (reader->IsValue("gun_fire_interval_variance_percent"))
                out->gunFireIntervalVariancePercent = reader->GetValueFloat(0);
            else if (reader->IsValue("gun_fire_burst_interval_time"))
                out->gunFireBurstIntervalTime = reader->GetValueFloat(0);
            else if (reader->IsValue("gun_fire_burst_interval_variance_percent"))
                out->gunFireBurstIntervalVariancePercent = reader->GetValueFloat(0);
            else if (reader->IsValue("auto_turret_burst_interval_variance_percent"))
                out->autoTurretBurstIntervalVariancePercent = reader->GetValueFloat(0);
            else if (reader->IsValue("gun_fire_no_burst_interval_time"))
                out->gunFireNoBurstIntervalTime = reader->GetValueFloat(0);
            else if (reader->IsValue("gun_fire_accuracy_cone_angle"))
                out->gunFireAccuracyConeAngle = reader->GetValueFloat(0) * DEG_TO_RAD;
            else if (reader->IsValue("gun_fire_accuracy_power"))
                out->gunFireAccuracyPower = reader->GetValueFloat(0);
            else if (reader->IsValue("gun_fire_accuracy_power_npc"))
                out->gunFireAccuracyPowerNpc = reader->GetValueFloat(0);
            else if (reader->IsValue("gun_target_point_switch_time"))
                out->gunTargetPointSwitchTime = reader->GetValueFloat(0);
            else if (reader->IsValue("gun_range_threshold"))
                out->gunRangeThreshold = reader->GetValueFloat(0);
            else if (reader->IsValue("gun_range_threshold_variance_percent"))
                out->gunRangeThresholdVariancePercent = reader->GetValueFloat(0);
            else if (reader->IsValue("auto_turret_interval_time"))
                out->autoTurretIntervalTime = reader->GetValueFloat(0);
            else if (reader->IsValue("auto_turret_burst_interval_time"))
                out->autoTurretBurstIntervalTime = reader->GetValueFloat(0);
            else if (reader->IsValue("auto_turret_no_burst_interval_time"))
                out->autoTurretNoBurstIntervalTime = reader->GetValueFloat(0);
            else if (reader->IsValue("fire_style"))
            {
                // Retail compares "SINGLE" and discards the result: anything but
                // MULTIPLE stores 1.
                char const* style = reader->GetValueString();
                if (_stricmp(style, "MULTIPLE") == 0)
                    out->fireStyle = Personality::GunUseStruct::FIRE_STYLE_MULTIPLE;
                else
                {
                    _stricmp(style, "SINGLE");
                    out->fireStyle = Personality::GunUseStruct::FIRE_STYLE_SINGLE;
                }
            }
        } while (reader->ReadValue());
    }

    // FUN_06f3b6c0: [MineBlock] values.
    void LoadMineBlock(INIReader* reader, Personality::MineUseStruct* out, IDString* outNickname)
    {
        if (!reader->ReadValue())
            return;
        do
        {
            if (reader->IsValue("nickname"))
                outNickname->m_ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("mine_launch_interval"))
                out->mineLaunchInterval = reader->GetValueFloat(0);
            else if (reader->IsValue("mine_launch_cone_angle"))
                out->mineLaunchConeAngle = reader->GetValueFloat(0) * DEG_TO_RAD;
            else if (reader->IsValue("mine_launch_range"))
                out->mineLaunchRange = reader->GetValueFloat(0);
        } while (reader->ReadValue());
    }

    // FUN_06f3b770: [MissileBlock] values.
    void LoadMissileBlock(INIReader* reader, Personality::MissileUseStruct* out, IDString* outNickname)
    {
        if (!reader->ReadValue())
            return;
        do
        {
            if (reader->IsValue("nickname"))
                outNickname->m_ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("missile_launch_range"))
                out->missileLaunchRange = reader->GetValueFloat(0);
            else if (reader->IsValue("missile_launch_allow_out_of_range"))
                out->missileLaunchAllowOutOfRange = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("missile_launch_interval_time"))
                out->missileLaunchIntervalTime = reader->GetValueFloat(0);
            else if (reader->IsValue("missile_launch_interval_variance_percent"))
                out->missileLaunchIntervalVariancePercent = reader->GetValueFloat(0);
            else if (reader->IsValue("missile_launch_cone_angle"))
                out->missileLaunchConeAngle = reader->GetValueFloat(0) * DEG_TO_RAD;
            else if (reader->IsValue("anti_cruise_missile_min_distance"))
                out->antiCruiseMissileMinDistance = reader->GetValueFloat(0);
            else if (reader->IsValue("anti_cruise_missile_max_distance"))
                out->antiCruiseMissileMaxDistance = reader->GetValueFloat(0);
            else if (reader->IsValue("anti_cruise_missile_pre_fire_delay"))
                out->antiCruiseMissilePreFireDelay = reader->GetValueFloat(0);
            else if (reader->IsValue("anti_cruise_missile_interval_time"))
                out->antiCruiseMissileIntervalTime = reader->GetValueFloat(0);
        } while (reader->ReadValue());
    }

    // FUN_06f3b900: [DamageReactionBlock] values.
    void LoadDamageReactionBlock(INIReader* reader, Personality::DamageReactionStruct* out,
                                 IDString* outNickname)
    {
        if (!reader->ReadValue())
            return;
        do
        {
            if (reader->IsValue("nickname"))
                outNickname->m_ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("evade_break_damage_trigger_percent"))
                out->evadeBreakDamageTriggerPercent = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_dodge_more_damage_trigger_percent"))
                out->evadeDodgeMoreDamageTriggerPercent = reader->GetValueFloat(0);
            else if (reader->IsValue("drop_mines_damage_trigger_percent"))
                out->dropMinesDamageTriggerPercent = reader->GetValueFloat(0);
            else if (reader->IsValue("drop_mines_damage_trigger_time"))
                out->dropMinesDamageTriggerTime = reader->GetValueFloat(0);
            else if (reader->IsValue("engine_kill_face_damage_trigger_percent"))
                out->engineKillFaceDamageTriggerPercent = reader->GetValueFloat(0);
            else if (reader->IsValue("engine_kill_face_damage_trigger_time"))
                out->engineKillFaceDamageTriggerTime = reader->GetValueFloat(0);
            else if (reader->IsValue("roll_damage_trigger_percent"))
                out->rollDamageTriggerPercent = reader->GetValueFloat(0);
            else if (reader->IsValue("roll_damage_trigger_time"))
                out->rollDamageTriggerTime = reader->GetValueFloat(0);
            else if (reader->IsValue("afterburner_damage_trigger_percent"))
                out->afterburnerDamageTriggerPercent = reader->GetValueFloat(0);
            else if (reader->IsValue("afterburner_damage_trigger_time"))
                out->afterburnerDamageTriggerTime = reader->GetValueFloat(0);
            else if (reader->IsValue("brake_reverse_damage_trigger_percent"))
                out->brakeReverseDamageTriggerPercent = reader->GetValueFloat(0);
            else if (reader->IsValue("fire_guns_damage_trigger_percent"))
                out->fireGunsDamageTriggerPercent = reader->GetValueFloat(0);
            else if (reader->IsValue("fire_guns_damage_trigger_time"))
                out->fireGunsDamageTriggerTime = reader->GetValueFloat(0);
            else if (reader->IsValue("fire_missiles_damage_trigger_percent"))
                out->fireMissilesDamageTriggerPercent = reader->GetValueFloat(0);
            else if (reader->IsValue("fire_missiles_damage_trigger_time"))
                out->fireMissilesDamageTriggerTime = reader->GetValueFloat(0);
        } while (reader->ReadValue());
    }

    // FUN_06f3bb00: [MissileReactionBlock] values.
    void LoadMissileReactionBlock(INIReader* reader, Personality::MissileReactionStruct* out,
                                  IDString* outNickname)
    {
        if (!reader->ReadValue())
            return;
        do
        {
            if (reader->IsValue("nickname"))
                outNickname->m_ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("evade_missile_distance"))
                out->evadeMissileDistance = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_break_missile_reaction_time"))
                out->evadeBreakMissileReactionTime = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_slide_missile_reaction_time"))
                out->evadeSlideMissileReactionTime = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_afterburn_missile_reaction_time"))
                out->evadeAfterburnMissileReactionTime = reader->GetValueFloat(0);
        } while (reader->ReadValue());
    }

    // FUN_06f3bbd0: [FormationBlock] values.
    void LoadFormationBlock(INIReader* reader, Personality::FormationUseStruct* out, IDString* outNickname)
    {
        if (!reader->ReadValue())
            return;
        do
        {
            if (reader->IsValue("nickname"))
                outNickname->m_ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("force_attack_formation_active_time"))
                out->forceAttackFormationActiveTime = reader->GetValueFloat(0);
            else if (reader->IsValue("force_attack_formation_unactive_time"))
                out->forceAttackFormationUnactiveTime = reader->GetValueFloat(0);
            else if (reader->IsValue("break_formation_damage_trigger_percent"))
                out->breakFormationDamageTriggerPercent = reader->GetValueFloat(0);
            else if (reader->IsValue("break_formation_damage_trigger_time"))
                out->breakFormationDamageTriggerTime = reader->GetValueFloat(0);
            else if (reader->IsValue("break_apart_formation_damage_trigger_percent"))
                out->breakApartFormationDamageTriggerPercent = reader->GetValueFloat(0);
            else if (reader->IsValue("break_apart_formation_damage_trigger_time"))
                out->breakApartFormationDamageTriggerTime = reader->GetValueFloat(0);
            else if (reader->IsValue("break_formation_missile_reaction_time"))
                out->breakFormationMissileReactionTime = reader->GetValueFloat(0);
            else if (reader->IsValue("break_apart_formation_missile_reaction_time"))
                out->breakApartFormationMissileReactionTime = reader->GetValueFloat(0);
            else if (reader->IsValue("break_apart_formation_on_buzz_head_toward"))
                out->breakApartFormationOnBuzzHeadToward = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("break_formation_on_buzz_head_toward_time"))
                out->breakFormationOnBuzzHeadTowardTime = reader->GetValueFloat(0);
            else if (reader->IsValue("regroup_formation_on_buzz_head_toward"))
                out->regroupFormationOnBuzzHeadToward = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("break_apart_formation_on_buzz_pass_by"))
                out->breakApartFormationOnBuzzPassBy = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("break_formation_on_buzz_pass_by_time"))
                out->breakFormationOnBuzzPassByTime = reader->GetValueFloat(0);
            else if (reader->IsValue("regroup_formation_on_buzz_pass_by"))
                out->regroupFormationOnBuzzPassBy = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("break_apart_formation_on_evade_dodge"))
                out->breakApartFormationOnEvadeDodge = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("break_formation_on_evade_dodge_time"))
                out->breakFormationOnEvadeDodgeTime = reader->GetValueFloat(0);
            else if (reader->IsValue("regroup_formation_on_evade_dodge"))
                out->regroupFormationOnEvadeDodge = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("break_apart_formation_on_evade_break"))
                out->breakApartFormationOnEvadeBreak = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("break_formation_on_evade_break_time"))
                out->breakFormationOnEvadeBreakTime = reader->GetValueFloat(0);
            else if (reader->IsValue("regroup_formation_on_evade_break"))
                out->regroupFormationOnEvadeBreak = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("formation_exit_mode"))
            {
                // No match leaves the field as it was.
                if (_stricmp(reader->GetValueString(), "BREAK_AWAY_FROM_CENTER") == 0)
                    out->formationExitMode = FORMATION_EXIT_BREAK_AWAY_FROM_CENTER;
                else if (_stricmp(reader->GetValueString(), "BREAK_AWAY_FROM_CENTER_AFTERBURNER") == 0)
                    out->formationExitMode = FORMATION_EXIT_BREAK_AWAY_FROM_CENTER_AFTERBURNER;
                else if (_stricmp(reader->GetValueString(), "BRAKE_REVERSE") == 0)
                    out->formationExitMode = FORMATION_EXIT_BRAKE_REVERSE;
                else if (_stricmp(reader->GetValueString(), "OUTRUN") == 0)
                    out->formationExitMode = FORMATION_EXIT_OUTRUN;
                else if (_stricmp(reader->GetValueString(), "NOTHING") == 0)
                    out->formationExitMode = FORMATION_EXIT_NOTHING;
            }
            else if (reader->IsValue("formation_exit_top_turn_break_away_throttle"))
                out->formationExitTopTurnBreakAwayThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("formation_exit_roll_outrun_throttle"))
                out->formationExitRollOutrunThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("formation_exit_max_time"))
                out->formationExitMaxTime = reader->GetValueFloat(0);
            else if (reader->IsValue("leader_makes_me_tougher"))
                out->leaderMakesMeTougher = ParseTrueFalse(reader->GetValueString());
        } while (reader->ReadValue());
    }

    // FUN_06f3c9b0: one attack_preference line "<class>, <range>, <weapon types>"
    // into record Index.
    void LoadAttackPreference(Personality::JobStruct* job, INIReader* reader, int index)
    {
        if (index == 0xC)
            return;

        reader->GetNumParameters();

        AttackPreference* records = job->attackPreferences;
        for (int classIndex = 0; classIndex < 12; ++classIndex)
        {
            if (_stricmp(reader->GetValueString(0), g_ShipClassNames[classIndex].name) != 0)
                continue;

            AttackPreference* record = &records[index];
            record->shipClass = g_ShipClassNames[classIndex].classID;
            record->range = reader->GetValueFloat(1);
            record->weaponFlags = 0;
            std::strcpy(g_AttackPreferenceWeapons, reader->GetValueString(2));
            _strupr(g_AttackPreferenceWeapons);
            if (std::strstr(g_AttackPreferenceWeapons, "GUNS") != nullptr)
                record->weaponFlags |= JobStruct::ATTACK_WEAPON_GUNS;
            if (std::strstr(g_AttackPreferenceWeapons, "GUIDED") != nullptr)
                record->weaponFlags |= JobStruct::ATTACK_WEAPON_GUIDED;
            if (std::strstr(g_AttackPreferenceWeapons, "UNGUIDED") != nullptr)
                record->weaponFlags |= JobStruct::ATTACK_WEAPON_UNGUIDED;
            if (std::strstr(g_AttackPreferenceWeapons, "TORPEDO") != nullptr)
                record->weaponFlags |= JobStruct::ATTACK_WEAPON_TORPEDO;
            break;
        }

        // Terminator after this record, matched or not.
        records[index + 1].shipClass = JobStruct::ATTACK_CLASS_END;
    }

    // FUN_06f3cad0: attack_subtarget_order token list -> JobStruct +0xAC ints,
    // terminated by 7.
    void LoadAttackSubtargetOrder(Personality::JobStruct* job, char* text)
    {
        char delimiters[] = " ,\t\n";
        int32_t* order = job->attackSubtargetOrder;
        char* token = std::strtok(text, delimiters);
        int count = 0;
        if (token == nullptr)
        {
            order[0] = JobStruct::ATTACK_SUBTARGET_END;
            return;
        }
        do
        {
            if (_stricmp(token, "ANYTHING") == 0)
                order[count++] = JobStruct::ATTACK_SUBTARGET_ANYTHING;
            if (_stricmp(token, "GUNS") == 0)
                order[count++] = JobStruct::ATTACK_SUBTARGET_GUNS;
            if (_stricmp(token, "TURRETS") == 0)
                order[count++] = JobStruct::ATTACK_SUBTARGET_TURRETS;
            if (_stricmp(token, "LAUNCHERS") == 0)
                order[count++] = JobStruct::ATTACK_SUBTARGET_LAUNCHERS;
            if (_stricmp(token, "TOWERS") == 0)
                order[count++] = JobStruct::ATTACK_SUBTARGET_TOWERS;
            if (_stricmp(token, "ENGINES") == 0)
                order[count++] = JobStruct::ATTACK_SUBTARGET_ENGINES;
            if (_stricmp(token, "HULL") == 0)
                order[count++] = JobStruct::ATTACK_SUBTARGET_HULL;
            token = std::strtok(nullptr, delimiters);
        } while (token != nullptr);
        order[count] = JobStruct::ATTACK_SUBTARGET_END;
    }

    // FUN_06f3c190: [JobBlock] values.
    void LoadJobBlock(INIReader* reader, Personality::JobStruct* out, IDString* outNickname)
    {
        int preferenceIndex = 0;
        if (!reader->ReadValue())
            return;
        do
        {
            if (reader->IsValue("nickname"))
                outNickname->m_ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("loot_preference"))
            {
                char const* text = reader->GetValueString();
                out->lootPreference = 0;
                if (std::strstr(text, "LT_ALL") != nullptr)
                    out->lootPreference = Personality::JobStruct::LOOT_PREF_ALL;
                else if (std::strstr(text, "LT_NONE") != nullptr)
                    out->lootPreference = 0;
                else
                {
                    unsigned int flags = std::strstr(text, "LT_COMMODITIES") != nullptr ? Personality::JobStruct::LOOT_PREF_COMMODITIES : 0u;
                    if (std::strstr(text, "LT_EQUIPMENT") != nullptr)
                        flags |= Personality::JobStruct::LOOT_PREF_EQUIPMENT;
                    if (std::strstr(text, "LT_POTIONS") != nullptr)
                        flags |= Personality::JobStruct::LOOT_PREF_POTIONS;
                    out->lootPreference = (int32_t)flags;
                }
            }
            else if (reader->IsValue("loot_flee_threshold"))
                out->lootFleeThreshold = ParseToughness(reader->GetValueString());
            else if (reader->IsValue("flee_scene_threat_style"))
                out->fleeSceneThreatStyle = ParseToughness(reader->GetValueString());
            else if (reader->IsValue("flee_when_hull_damaged_percent"))
                out->fleeWhenHullDamagedPercent = reader->GetValueFloat(0);
            else if (reader->IsValue("flee_when_leader_flees_style"))
                out->fleeWhenLeaderFleesStyle = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("flee_no_weapons_style"))
                out->fleeNoWeaponsStyle = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("scene_toughness_threshold"))
                out->sceneToughnessThreshold = ParseToughness(reader->GetValueString());
            else if (reader->IsValue("target_toughness_preference"))
                out->targetToughnessPreference = ParseToughness(reader->GetValueString());
            else if (reader->IsValue("wait_for_leader_target"))
                out->waitForLeaderTarget = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("maximum_leader_target_distance"))
                out->maximumLeaderTargetDistance = reader->GetValueFloat(0);
            else if (reader->IsValue("combat_drift_distance"))
            {
                // Key recognised, nothing stored.
            }
            else if (reader->IsValue("attack_order"))
            {
                char delimiters[] = " ,\t\n";
                AttackPreference* records = out->attackPreferences;
                int count = 0;
                char* token = std::strtok(const_cast<char*>(reader->GetValueString()), delimiters);
                while (token != nullptr)
                {
                    if (_stricmp(token, "ANYTHING") == 0)
                        records[count++].shipClass = JobStruct::ATTACK_CLASS_ANYTHING;
                    // The table also holds ANYTHING (11): an ANYTHING token takes
                    // two records, as in retail.
                    for (int classIndex = 0; classIndex < 12; ++classIndex)
                    {
                        if (_stricmp(token, g_ShipClassNames[classIndex].name) != 0)
                            continue;

                        records[count].shipClass = g_ShipClassNames[classIndex].classID;
                        records[count].range = 5000.0f; // 0x459c4000
                        records[count].weaponFlags = JobStruct::ATTACK_WEAPON_GUNS | JobStruct::ATTACK_WEAPON_GUIDED | JobStruct::ATTACK_WEAPON_UNGUIDED | JobStruct::ATTACK_WEAPON_TORPEDO;
                        ++count;
                    }
                    token = std::strtok(nullptr, delimiters);
                }
                records[count].shipClass = JobStruct::ATTACK_CLASS_END;
            }
            else if (reader->IsValue("attack_preference"))
            {
                LoadAttackPreference(out, reader, preferenceIndex);
                ++preferenceIndex;
            }
            else if (reader->IsValue("attack_subtarget_order"))
                LoadAttackSubtargetOrder(out, const_cast<char*>(reader->GetValueString()));
            else if (reader->IsValue("field_targeting"))
            {
                char const* text = reader->GetValueString();
                if (_stricmp(text, "NEVER") == 0)
                    out->fieldTargeting = JobStruct::FIELD_TARGETING_NEVER;
                else if (_stricmp(text, "LOW_DENSITY") == 0)
                    out->fieldTargeting = JobStruct::FIELD_TARGETING_LOW_DENSITY;
                else if (_stricmp(text, "HIGH_DENSITY") == 0)
                    out->fieldTargeting = JobStruct::FIELD_TARGETING_HIGH_DENSITY;
                else
                    out->fieldTargeting = _stricmp(text, "ALWAYS") == 0
                                              ? JobStruct::FIELD_TARGETING_ALWAYS
                                              : JobStruct::FIELD_TARGETING_LOW_DENSITY;
            }
            else if (reader->IsValue("force_attack_formation"))
            {
                out->forceAttackFormation = ParseTrueFalse(reader->GetValueString());
                out->forceAttackFormationSet = 1;
            }
            else if (reader->IsValue("allow_player_targeting"))
                out->allowPlayerTargeting = ParseTrueFalse(reader->GetValueString());
        } while (reader->ReadValue());
    }

    // FUN_06f3cc10: one [Pilot] section into DAT_06fd0aa0.
    void LoadPilot(INIReader* reader)
    {
        PilotRefs refs;
        IDString nickname;
        refs.inherit.Clear();
        refs.evadeDodge.Clear();
        refs.evadeBreak.Clear();
        refs.buzzHeadToward.Clear();
        refs.buzzPassBy.Clear();
        refs.trail.Clear();
        refs.strafe.Clear();
        refs.engineKill.Clear();
        refs.repair.Clear();
        refs.gun.Clear();
        refs.mine.Clear();
        refs.missile.Clear();
        refs.damageReaction.Clear();
        refs.missileReaction.Clear();
        refs.countermeasure.Clear();
        refs.formation.Clear();
        refs.job.Clear();
        nickname.Clear();

        if (reader->ReadValue())
        {
            do
            {
                if (reader->IsValue("nickname"))
                    nickname.m_ID = CreateID(reader->GetValueString());
                else if (reader->IsValue("inherit"))
                {
                    // Every non-empty reference of the (already loaded) parent
                    // overwrites ours; the parent's own inherit is not copied.
                    refs.inherit.m_ID = CreateID(reader->GetValueString());
                    if (!refs.inherit.IsEmpty())
                    {
                        std::map<unsigned int, PilotRefs>::iterator parent = g_Pilots.find(refs.inherit.m_ID);
                        if (!(parent != g_Pilots.end()))
                            continue;

                        PilotRefs from = parent->second;
                        if (!from.evadeDodge.IsEmpty())
                            refs.evadeDodge = from.evadeDodge;
                        if (!from.evadeBreak.IsEmpty())
                            refs.evadeBreak = from.evadeBreak;
                        if (!from.buzzHeadToward.IsEmpty())
                            refs.buzzHeadToward = from.buzzHeadToward;
                        if (!from.buzzPassBy.IsEmpty())
                            refs.buzzPassBy = from.buzzPassBy;
                        if (!from.trail.IsEmpty())
                            refs.trail = from.trail;
                        if (!from.strafe.IsEmpty())
                            refs.strafe = from.strafe;
                        if (!from.engineKill.IsEmpty())
                            refs.engineKill = from.engineKill;
                        if (!from.repair.IsEmpty())
                            refs.repair = from.repair;
                        if (!from.gun.IsEmpty())
                            refs.gun = from.gun;
                        if (!from.mine.IsEmpty())
                            refs.mine = from.mine;
                        if (!from.missile.IsEmpty())
                            refs.missile = from.missile;
                        if (!from.damageReaction.IsEmpty())
                            refs.damageReaction = from.damageReaction;
                        if (!from.missileReaction.IsEmpty())
                            refs.missileReaction = from.missileReaction;
                        if (!from.countermeasure.IsEmpty())
                            refs.countermeasure = from.countermeasure;
                        if (!from.formation.IsEmpty())
                            refs.formation = from.formation;
                        if (!from.job.IsEmpty())
                            refs.job = from.job;
                    }
                }
                else if (reader->IsValue("evade_dodge_id"))
                    refs.evadeDodge.m_ID = CreateID(reader->GetValueString());
                else if (reader->IsValue("evade_break_id"))
                    refs.evadeBreak.m_ID = CreateID(reader->GetValueString());
                else if (reader->IsValue("buzz_head_toward_id"))
                    refs.buzzHeadToward.m_ID = CreateID(reader->GetValueString());
                else if (reader->IsValue("buzz_pass_by_id"))
                    refs.buzzPassBy.m_ID = CreateID(reader->GetValueString());
                else if (reader->IsValue("trail_id"))
                    refs.trail.m_ID = CreateID(reader->GetValueString());
                else if (reader->IsValue("strafe_id"))
                    refs.strafe.m_ID = CreateID(reader->GetValueString());
                else if (reader->IsValue("engine_kill_id"))
                    refs.engineKill.m_ID = CreateID(reader->GetValueString());
                else if (reader->IsValue("repair_id"))
                    refs.repair.m_ID = CreateID(reader->GetValueString());
                else if (reader->IsValue("gun_id"))
                    refs.gun.m_ID = CreateID(reader->GetValueString());
                else if (reader->IsValue("mine_id"))
                    refs.mine.m_ID = CreateID(reader->GetValueString());
                else if (reader->IsValue("missile_id"))
                    refs.missile.m_ID = CreateID(reader->GetValueString());
                else if (reader->IsValue("damage_reaction_id"))
                    refs.damageReaction.m_ID = CreateID(reader->GetValueString());
                else if (reader->IsValue("missile_reaction_id"))
                    refs.missileReaction.m_ID = CreateID(reader->GetValueString());
                else if (reader->IsValue("countermeasure_id"))
                    refs.countermeasure.m_ID = CreateID(reader->GetValueString());
                else if (reader->IsValue("formation_id"))
                    refs.formation.m_ID = CreateID(reader->GetValueString());
                else if (reader->IsValue("job_id"))
                    refs.job.m_ID = CreateID(reader->GetValueString());
            } while (reader->ReadValue());
        }

        // Unique insert: a pilot nickname seen before keeps its first definition.
        if (!nickname.IsEmpty())
            g_Pilots.insert(std::make_pair(nickname.m_ID, refs));
    }
} // namespace

// FUN_06f3d400
bool __cdecl LoadPilotPersonalities(INIReader* reader)
{
    if (!reader->ReadHeader())
        return true;

    do
    {
        // Each arm: default-construct the block, clear the nickname, read the
        // values, and file the block under its nickname with a unique insert
        // (a nickname already present keeps its first block).
        if (reader->IsHeader("EvadeDodgeBlock"))
        {
            Personality::EvadeDodgeUseStruct block;
            IDString nickname;
            nickname.Clear();
            LoadEvadeDodgeBlock(reader, &block, &nickname);
            if (!nickname.IsEmpty())
                g_EvadeDodgeBlocks.insert(std::make_pair(nickname.m_ID, block));
        }
        else if (reader->IsHeader("EvadeBreakBlock"))
        {
            Personality::EvadeBreakUseStruct block;
            IDString nickname;
            nickname.Clear();
            LoadEvadeBreakBlock(reader, &block, &nickname);
            if (!nickname.IsEmpty())
                g_EvadeBreakBlocks.insert(std::make_pair(nickname.m_ID, block));
        }
        else if (reader->IsHeader("BuzzHeadTowardBlock"))
        {
            Personality::BuzzHeadTowardUseStruct block;
            IDString nickname;
            nickname.Clear();
            LoadBuzzHeadTowardBlock(reader, &block, &nickname);
            if (!nickname.IsEmpty())
                g_BuzzHeadTowardBlocks.insert(std::make_pair(nickname.m_ID, block));
        }
        else if (reader->IsHeader("BuzzPassByBlock"))
        {
            Personality::BuzzPassByUseStruct block;
            IDString nickname;
            nickname.Clear();
            LoadBuzzPassByBlock(reader, &block, &nickname);
            if (!nickname.IsEmpty())
                g_BuzzPassByBlocks.insert(std::make_pair(nickname.m_ID, block));
        }
        else if (reader->IsHeader("TrailBlock"))
        {
            Personality::TrailUseStruct block;
            IDString nickname;
            nickname.Clear();
            LoadTrailBlock(reader, &block, &nickname);
            if (!nickname.IsEmpty())
                g_TrailBlocks.insert(std::make_pair(nickname.m_ID, block));
        }
        else if (reader->IsHeader("StrafeBlock"))
        {
            Personality::StrafeUseStruct block;
            IDString nickname;
            nickname.Clear();
            LoadStrafeBlock(reader, &block, &nickname);
            if (!nickname.IsEmpty())
                g_StrafeBlocks.insert(std::make_pair(nickname.m_ID, block));
        }
        else if (reader->IsHeader("EngineKillBlock"))
        {
            Personality::EngineKillUseStruct block;
            IDString nickname;
            nickname.Clear();
            LoadEngineKillBlock(reader, &block, &nickname);
            if (!nickname.IsEmpty())
                g_EngineKillBlocks.insert(std::make_pair(nickname.m_ID, block));
        }
        else if (reader->IsHeader("RepairBlock"))
        {
            Personality::RepairUseStruct block;
            IDString nickname;
            nickname.Clear();
            LoadRepairBlock(reader, &block, &nickname);
            if (!nickname.IsEmpty())
                g_RepairBlocks.insert(std::make_pair(nickname.m_ID, block));
        }
        else if (reader->IsHeader("GunBlock"))
        {
            Personality::GunUseStruct block;
            IDString nickname;
            nickname.Clear();
            LoadGunBlock(reader, &block, &nickname);
            if (!nickname.IsEmpty())
                g_GunBlocks.insert(std::make_pair(nickname.m_ID, block));
        }
        else if (reader->IsHeader("MineBlock"))
        {
            Personality::MineUseStruct block;
            IDString nickname;
            nickname.Clear();
            LoadMineBlock(reader, &block, &nickname);
            if (!nickname.IsEmpty())
                g_MineBlocks.insert(std::make_pair(nickname.m_ID, block));
        }
        else if (reader->IsHeader("MissileBlock"))
        {
            Personality::MissileUseStruct block;
            IDString nickname;
            nickname.Clear();
            LoadMissileBlock(reader, &block, &nickname);
            if (!nickname.IsEmpty())
                g_MissileBlocks.insert(std::make_pair(nickname.m_ID, block));
        }
        else if (reader->IsHeader("DamageReactionBlock"))
        {
            Personality::DamageReactionStruct block;
            IDString nickname;
            nickname.Clear();
            LoadDamageReactionBlock(reader, &block, &nickname);
            if (!nickname.IsEmpty())
                g_DamageReactionBlocks.insert(std::make_pair(nickname.m_ID, block));
        }
        else if (reader->IsHeader("MissileReactionBlock"))
        {
            Personality::MissileReactionStruct block;
            IDString nickname;
            nickname.Clear();
            LoadMissileReactionBlock(reader, &block, &nickname);
            if (!nickname.IsEmpty())
                g_MissileReactionBlocks.insert(std::make_pair(nickname.m_ID, block));
        }
        else if (reader->IsHeader("CountermeasureBlock"))
        {
            // Values read inline, no separate loader.
            Personality::CountermeasureUseStruct block;
            IDString nickname;
            nickname.Clear();
            if (reader->ReadValue())
            {
                do
                {
                    if (reader->IsValue("nickname"))
                        nickname.m_ID = CreateID(reader->GetValueString());
                    else if (reader->IsValue("countermeasure_active_time"))
                        block.countermeasureActiveTime = reader->GetValueFloat(0);
                    else if (reader->IsValue("countermeasure_unactive_time"))
                        block.countermeasureUnactiveTime = reader->GetValueFloat(0);
                } while (reader->ReadValue());
            }
            if (!nickname.IsEmpty())
                g_CountermeasureBlocks.insert(std::make_pair(nickname.m_ID, block));
        }
        else if (reader->IsHeader("FormationBlock"))
        {
            Personality::FormationUseStruct block;
            IDString nickname;
            nickname.Clear();
            LoadFormationBlock(reader, &block, &nickname);
            if (!nickname.IsEmpty())
                g_FormationBlocks.insert(std::make_pair(nickname.m_ID, block));
        }
        else if (reader->IsHeader("JobBlock"))
        {
            Personality::JobStruct block;
            IDString nickname;
            nickname.Clear();
            LoadJobBlock(reader, &block, &nickname);
            if (!nickname.IsEmpty())
                g_JobBlocks.insert(std::make_pair(nickname.m_ID, block));
        }
        else if (reader->IsHeader("Pilot"))
            LoadPilot(reader);
    } while (reader->ReadHeader());
    return true;
}

// FUN_06f3a040
void __cdecl ClearPilotPersonalities()
{
    g_EvadeDodgeBlocks.clear();
    g_EvadeBreakBlocks.clear();
    g_BuzzHeadTowardBlocks.clear();
    g_BuzzPassByBlocks.clear();
    g_TrailBlocks.clear();
    g_StrafeBlocks.clear();
    g_EngineKillBlocks.clear();
    g_RepairBlocks.clear();
    g_GunBlocks.clear();
    g_MineBlocks.clear();
    g_MissileBlocks.clear();
    g_DamageReactionBlocks.clear();
    g_MissileReactionBlocks.clear();
    g_CountermeasureBlocks.clear();
    g_FormationBlocks.clear();
    g_JobBlocks.clear();
    g_Pilots.clear();
}

// FUN_06f3df10
bool __cdecl ApplyPilotJob(IDString* jobID, pub::AI::Personality* outPersonality)
{
    if (jobID->IsEmpty())
        return false;

    std::map<unsigned int, Personality::JobStruct>::iterator found = g_JobBlocks.find(jobID->m_ID);
    if (found == g_JobBlocks.end())
        return false;

    // force_attack_formation (+0x134) only replaces ours when the block set it
    // (+0x135); after a copy with +0x135 set, +0x135 stays 1.
    Personality::JobStruct job = found->second;
    bool forceAttackFormationSet = false;
    unsigned char forceAttackFormation = job.forceAttackFormation;
    if (job.forceAttackFormationSet != 0)
        forceAttackFormationSet = true;
    else
        forceAttackFormation = outPersonality->m_JobParams.forceAttackFormation;

    outPersonality->m_JobParams = job;
    outPersonality->m_JobParams.forceAttackFormation = forceAttackFormation;
    if (forceAttackFormationSet)
        outPersonality->m_JobParams.forceAttackFormationSet = 1;
    return true;
}

// FUN_06f3e020
bool __cdecl GetPilotPersonality(unsigned int* pilotID, pub::AI::Personality* outPersonality)
{
    std::map<unsigned int, PilotRefs>::iterator pilot = g_Pilots.find(*pilotID);
    if (pilot == g_Pilots.end())
        return false;

    PilotRefs refs = pilot->second;

    if (!refs.evadeDodge.IsEmpty())
    {
        std::map<unsigned int, Personality::EvadeDodgeUseStruct>::iterator found =
            g_EvadeDodgeBlocks.find(refs.evadeDodge.m_ID);
        if (found != g_EvadeDodgeBlocks.end())
            outPersonality->m_EvadeDodgeParams = found->second;
    }
    if (!refs.evadeBreak.IsEmpty())
    {
        std::map<unsigned int, Personality::EvadeBreakUseStruct>::iterator found =
            g_EvadeBreakBlocks.find(refs.evadeBreak.m_ID);
        if (found != g_EvadeBreakBlocks.end())
            outPersonality->m_EvadeBreakParams = found->second;
    }
    if (!refs.buzzHeadToward.IsEmpty())
    {
        std::map<unsigned int, Personality::BuzzHeadTowardUseStruct>::iterator found =
            g_BuzzHeadTowardBlocks.find(refs.buzzHeadToward.m_ID);
        if (found != g_BuzzHeadTowardBlocks.end())
            outPersonality->m_BuzzHeadParams = found->second;
    }
    if (!refs.buzzPassBy.IsEmpty())
    {
        std::map<unsigned int, Personality::BuzzPassByUseStruct>::iterator found =
            g_BuzzPassByBlocks.find(refs.buzzPassBy.m_ID);
        if (found != g_BuzzPassByBlocks.end())
            outPersonality->m_BuzzPassParams = found->second;
    }
    if (!refs.trail.IsEmpty())
    {
        std::map<unsigned int, Personality::TrailUseStruct>::iterator found = g_TrailBlocks.find(refs.trail.m_ID);
        if (found != g_TrailBlocks.end())
            outPersonality->m_TrailParams = found->second;
    }
    if (!refs.strafe.IsEmpty())
    {
        std::map<unsigned int, Personality::StrafeUseStruct>::iterator found = g_StrafeBlocks.find(refs.strafe.m_ID);
        if (found != g_StrafeBlocks.end())
            outPersonality->m_StrafeParams = found->second;
    }
    if (!refs.engineKill.IsEmpty())
    {
        std::map<unsigned int, Personality::EngineKillUseStruct>::iterator found =
            g_EngineKillBlocks.find(refs.engineKill.m_ID);
        if (found != g_EngineKillBlocks.end())
            outPersonality->m_EngineKillParams = found->second;
    }
    if (!refs.repair.IsEmpty())
    {
        std::map<unsigned int, Personality::RepairUseStruct>::iterator found = g_RepairBlocks.find(refs.repair.m_ID);
        if (found != g_RepairBlocks.end())
            outPersonality->m_RepairParams = found->second;
    }
    if (!refs.gun.IsEmpty())
    {
        std::map<unsigned int, Personality::GunUseStruct>::iterator found = g_GunBlocks.find(refs.gun.m_ID);
        if (found != g_GunBlocks.end())
            outPersonality->m_GunParams = found->second;
    }
    if (!refs.mine.IsEmpty())
    {
        std::map<unsigned int, Personality::MineUseStruct>::iterator found = g_MineBlocks.find(refs.mine.m_ID);
        if (found != g_MineBlocks.end())
            outPersonality->m_MineParams = found->second;
    }
    if (!refs.missile.IsEmpty())
    {
        std::map<unsigned int, Personality::MissileUseStruct>::iterator found =
            g_MissileBlocks.find(refs.missile.m_ID);
        if (found != g_MissileBlocks.end())
            outPersonality->m_MissileParams = found->second;
    }
    if (!refs.damageReaction.IsEmpty())
    {
        std::map<unsigned int, Personality::DamageReactionStruct>::iterator found =
            g_DamageReactionBlocks.find(refs.damageReaction.m_ID);
        if (found != g_DamageReactionBlocks.end())
            outPersonality->m_DamageReaction = found->second;
    }
    if (!refs.missileReaction.IsEmpty())
    {
        std::map<unsigned int, Personality::MissileReactionStruct>::iterator found =
            g_MissileReactionBlocks.find(refs.missileReaction.m_ID);
        if (found != g_MissileReactionBlocks.end())
            outPersonality->m_MissileReaction = found->second;
    }
    if (!refs.countermeasure.IsEmpty())
    {
        std::map<unsigned int, Personality::CountermeasureUseStruct>::iterator found =
            g_CountermeasureBlocks.find(refs.countermeasure.m_ID);
        if (found != g_CountermeasureBlocks.end())
            outPersonality->m_CMParams = found->second;
    }
    if (!refs.formation.IsEmpty())
    {
        std::map<unsigned int, Personality::FormationUseStruct>::iterator found =
            g_FormationBlocks.find(refs.formation.m_ID);
        if (found != g_FormationBlocks.end())
            outPersonality->m_FormationParams = found->second;
    }

    // With a job_id, the inherited pilot's job is applied first, then our own.
    // Retail also default-constructs an unused local Personality on the inherit path.
    if (refs.job.IsEmpty())
        return true;

    if (!refs.inherit.IsEmpty())
    {
        std::map<unsigned int, PilotRefs>::iterator parent = g_Pilots.find(refs.inherit.m_ID);
        if (parent != g_Pilots.end())
        {
            PilotRefs parentRefs = parent->second;
            ApplyPilotJob(&parentRefs.job, outPersonality);
        }
    }
    ApplyPilotJob(&refs.job, outPersonality);
    return true;
}

// FUN_06f3dfd0
bool __cdecl GetPilotPersonalityWithJob(unsigned int* pilotID, IDString* jobID,
                                        pub::AI::Personality* outPersonality)
{
    if (!GetPilotPersonality(pilotID, outPersonality))
        return false;
    if (jobID->IsEmpty())
        return true;
    return ApplyPilotJob(jobID, outPersonality);
}
