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
        IDString Inherit;           // +0x00 inherit
        IDString EvadeDodge;        // +0x04 evade_dodge_id
        IDString EvadeBreak;        // +0x08 evade_break_id
        IDString BuzzHeadToward;    // +0x0C buzz_head_toward_id
        IDString BuzzPassBy;        // +0x10 buzz_pass_by_id
        IDString Trail;             // +0x14 trail_id
        IDString Strafe;            // +0x18 strafe_id
        IDString EngineKill;        // +0x1C engine_kill_id
        IDString Repair;            // +0x20 repair_id
        IDString Gun;               // +0x24 gun_id
        IDString Mine;              // +0x28 mine_id
        IDString Missile;           // +0x2C missile_id
        IDString DamageReaction;    // +0x30 damage_reaction_id
        IDString MissileReaction;   // +0x34 missile_reaction_id
        IDString Countermeasure;    // +0x38 countermeasure_id
        IDString Formation;         // +0x3C formation_id
        IDString Job;               // +0x40 job_id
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
        char const* Name;
        int ClassID;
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
                outNickname->ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("evade_activate_range"))
                out->EvadeActivateRange = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_dodge_cone_angle"))
                out->EvadeDodgeConeAngle = reader->GetValueFloat(0) * DEG_TO_RAD;
            else if (reader->IsValue("evade_dodge_cone_angle_variance_percent"))
                out->EvadeDodgeConeAngleVariancePercent = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_dodge_waggle_axis_cone_angle"))
                out->EvadeDodgeWaggleAxisConeAngle = reader->GetValueFloat(0) * DEG_TO_RAD;
            else if (reader->IsValue("evade_dodge_roll_angle"))
                out->EvadeDodgeRollAngle = reader->GetValueFloat(0) * DEG_TO_RAD;
            else if (reader->IsValue("evade_dodge_interval_time"))
                out->EvadeDodgeIntervalTime = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_dodge_interval_time_variance_percent"))
                out->EvadeDodgeIntervalTimeVariancePercent = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_dodge_distance"))
                out->EvadeDodgeDistance = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_dodge_time"))
                out->EvadeDodgeTime = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_dodge_slide_throttle"))
                out->EvadeDodgeSlideThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_dodge_turn_throttle"))
                out->EvadeDodgeTurnThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_dodge_corkscrew_roll_throttle"))
                out->EvadeDodgeCorkscrewRollThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_dodge_corkscrew_roll_flip_direction"))
                out->EvadeDodgeCorkscrewRollFlipDirection = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("evade_dodge_corkscrew_turn_throttle"))
                out->EvadeDodgeCorkscrewTurnThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_dodge_direction_weight"))
            {
                std::strcpy(name, reader->GetValueString(0));
                float weight = reader->GetValueFloat(1);
                if (_stricmp(name, "RIGHT") == 0)
                    out->EvadeDodgeDirectionWeightRight = weight;
                else if (_stricmp(name, "LEFT") == 0)
                    out->EvadeDodgeDirectionWeightLeft = weight;
                else if (_stricmp(name, "UP") == 0)
                    out->EvadeDodgeDirectionWeightUp = weight;
                else if (_stricmp(name, "DOWN") == 0)
                    out->EvadeDodgeDirectionWeightDown = weight;
            }
            else if (reader->IsValue("evade_dodge_style_weight"))
            {
                std::strcpy(name, reader->GetValueString(0));
                float weight = reader->GetValueFloat(1);
                if (_stricmp(name, "WAGGLE") == 0)
                    out->EvadeDodgeStyleWeightWaggle = weight;
                else if (_stricmp(name, "WAGGLE_RANDOM") == 0)
                    out->EvadeDodgeStyleWeightWaggleRandom = weight;
                else if (_stricmp(name, "SLIDE") == 0)
                    out->EvadeDodgeStyleWeightSlide = weight;
                else if (_stricmp(name, "CORKSCREW") == 0)
                    out->EvadeDodgeStyleWeightCorkscrew = weight;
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
                outNickname->ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("evade_break_time"))
                out->EvadeBreakTime = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_break_interval_time"))
                out->EvadeBreakIntervalTime = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_break_afterburner_delay"))
                out->EvadeBreakAfterburnerDelay = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_break_afterburner_delay_variance_percent"))
                out->EvadeBreakAfterburnerDelayVariancePercent = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_break_direction_weight"))
            {
                std::strcpy(name, reader->GetValueString(0));
                float weight = reader->GetValueFloat(1);
                if (_stricmp(name, "RIGHT") == 0)
                    out->EvadeBreakDirectionWeightRight = weight;
                else if (_stricmp(name, "LEFT") == 0)
                    out->EvadeBreakDirectionWeightLeft = weight;
                else if (_stricmp(name, "UP") == 0)
                    out->EvadeBreakDirectionWeightUp = weight;
                else if (_stricmp(name, "DOWN") == 0)
                    out->EvadeBreakDirectionWeightDown = weight;
            }
            else if (reader->IsValue("evade_break_roll_throttle"))
                out->EvadeBreakRollThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_break_turn_throttle"))
                out->EvadeBreakTurnThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_break_style_weight"))
            {
                std::strcpy(name, reader->GetValueString(0));
                float weight = reader->GetValueFloat(1);
                if (_stricmp(name, "SIDEWAYS") == 0)
                    out->EvadeBreakStyleWeightSideways = weight;
                else if (_stricmp(name, "OUTRUN") == 0)
                    out->EvadeBreakStyleWeightOutrun = weight;
                else if (_stricmp(name, "REVERSE") == 0)
                    out->EvadeBreakStyleWeightReverse = weight;
            }
            else if (reader->IsValue("evade_break_attempt_reverse_time"))
                out->EvadeBreakAttemptReverseTime = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_break_reverse_distance"))
                out->EvadeBreakReverseDistance = reader->GetValueFloat(0);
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
                outNickname->ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("buzz_head_toward_style_weight"))
            {
                std::strcpy(name, reader->GetValueString(0));
                float weight = reader->GetValueFloat(1);
                if (_stricmp(name, "STRAIGHT_TO") == 0)
                    out->BuzzHeadTowardStyleWeightStraightTo = weight;
                else if (_stricmp(name, "SLIDE") == 0)
                    out->BuzzHeadTowardStyleWeightSlide = weight;
                else if (_stricmp(name, "WAGGLE") == 0)
                    out->BuzzHeadTowardStyleWeightWaggle = weight;
            }
            else if (reader->IsValue("buzz_min_distance_to_head_toward"))
                out->BuzzMinDistanceToHeadToward = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_min_distance_to_head_toward_variance_percent"))
                out->BuzzMinDistanceToHeadTowardVariancePercent = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_max_time_to_head_away"))
                out->BuzzMaxTimeToHeadAway = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_head_toward_engine_throttle"))
                out->BuzzHeadTowardEngineThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_head_toward_turn_throttle"))
                out->BuzzHeadTowardTurnThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_head_toward_roll_throttle"))
                out->BuzzHeadTowardRollThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_head_toward_roll_flip_direction"))
                out->BuzzHeadTowardRollFlipDirection = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("buzz_slide_throttle"))
                out->BuzzSlideThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_slide_interval_time"))
                out->BuzzSlideIntervalTime = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_slide_interval_time_variance_percent"))
                out->BuzzSlideIntervalTimeVariancePercent = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_dodge_direction_weight"))
            {
                std::strcpy(name, reader->GetValueString(0));
                float weight = reader->GetValueFloat(1);
                if (_stricmp(name, "RIGHT") == 0)
                    out->BuzzDodgeDirectionWeightRight = weight;
                else if (_stricmp(name, "LEFT") == 0)
                    out->BuzzDodgeDirectionWeightLeft = weight;
                else if (_stricmp(name, "UP") == 0)
                    out->BuzzDodgeDirectionWeightUp = weight;
                else if (_stricmp(name, "DOWN") == 0)
                    out->BuzzDodgeDirectionWeightDown = weight;
            }
            else if (reader->IsValue("buzz_dodge_turn_throttle"))
                out->BuzzDodgeTurnThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_dodge_cone_angle"))
                out->BuzzDodgeConeAngle = reader->GetValueFloat(0) * DEG_TO_RAD;
            else if (reader->IsValue("buzz_dodge_cone_angle_variance_percent"))
                out->BuzzDodgeConeAngleVariancePercent = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_dodge_waggle_axis_cone_angle"))
                out->BuzzDodgeWaggleAxisConeAngle = reader->GetValueFloat(0) * DEG_TO_RAD;
            else if (reader->IsValue("buzz_dodge_roll_angle"))
                out->BuzzDodgeRollAngle = reader->GetValueFloat(0) * DEG_TO_RAD;
            else if (reader->IsValue("buzz_dodge_interval_time"))
                out->BuzzDodgeIntervalTime = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_dodge_interval_time_variance_percent"))
                out->BuzzDodgeIntervalTimeVariancePercent = reader->GetValueFloat(0);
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
                outNickname->ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("buzz_pass_by_style_weight"))
            {
                std::strcpy(name, reader->GetValueString(0));
                float weight = reader->GetValueFloat(1);
                if (_stricmp(name, "BREAK_AWAY") == 0)
                    out->BuzzPassByStyleWeightBreakAway = weight;
                else if (_stricmp(name, "STRAIGHT_BY") == 0)
                    out->BuzzPassByStyleWeightStraightBy = weight;
                else if (_stricmp(name, "ENGINE_KILL") == 0)
                    out->BuzzPassByStyleWeightEngineKill = weight;
            }
            else if (reader->IsValue("buzz_distance_to_pass_by"))
                out->BuzzDistanceToPassBy = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_pass_by_time"))
                out->BuzzPassByTime = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_break_direction_weight"))
            {
                std::strcpy(name, reader->GetValueString(0));
                float weight = reader->GetValueFloat(1);
                if (_stricmp(name, "RIGHT") == 0)
                    out->BuzzBreakDirectionWeightRight = weight;
                else if (_stricmp(name, "LEFT") == 0)
                    out->BuzzBreakDirectionWeightLeft = weight;
                else if (_stricmp(name, "UP") == 0)
                    out->BuzzBreakDirectionWeightUp = weight;
                else if (_stricmp(name, "DOWN") == 0)
                    out->BuzzBreakDirectionWeightDown = weight;
            }
            else if (reader->IsValue("buzz_break_direction_cone_angle"))
                out->BuzzBreakDirectionConeAngle = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_break_turn_throttle"))
                out->BuzzBreakTurnThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_pass_by_roll_throttle"))
                out->BuzzPassByRollThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("buzz_drop_bomb_on_pass_by"))
                out->BuzzDropBombOnPassBy = ParseTrueFalse(reader->GetValueString());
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
                outNickname->ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("trail_lock_cone_angle"))
                out->TrailLockConeAngle = reader->GetValueFloat(0) * DEG_TO_RAD;
            else if (reader->IsValue("trail_break_time"))
                out->TrailBreakTime = reader->GetValueFloat(0);
            else if (reader->IsValue("trail_min_no_lock_time"))
                out->TrailMinNoLockTime = reader->GetValueFloat(0);
            else if (reader->IsValue("trail_break_roll_throttle"))
                out->TrailBreakRollThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("trail_break_afterburner"))
                out->TrailBreakAfterburner = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("trail_max_turn_throttle"))
                out->TrailMaxTurnThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("trail_distance"))
                out->TrailDistance = reader->GetValueFloat(0);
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
                outNickname->ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("strafe_run_away_distance"))
                out->StrafeRunAwayDistance = reader->GetValueFloat(0);
            else if (reader->IsValue("strafe_attack_throttle"))
                out->StrafeAttackThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("strafe_turn_throttle"))
                out->StrafeTurnThrottle = reader->GetValueFloat(0);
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
                outNickname->ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("engine_kill_search_time"))
                out->EngineKillSearchTime = reader->GetValueFloat(0);
            else if (reader->IsValue("engine_kill_face_time"))
                out->EngineKillFaceTime = reader->GetValueFloat(0);
            else if (reader->IsValue("engine_kill_use_afterburner"))
            {
                // The bool is stored as a float.
                out->EngineKillUseAfterburner = (float)(ParseTrueFalse(reader->GetValueString()) ? 1 : 0);
            }
            else if (reader->IsValue("engine_kill_afterburner_time"))
                out->EngineKillAfterburnerTime = reader->GetValueFloat(0);
            else if (reader->IsValue("engine_kill_max_target_distance"))
                out->EngineKillMaxTargetDistance = reader->GetValueFloat(0);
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
                outNickname->ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("use_shield_repair_pre_delay"))
                out->UseShieldRepairPreDelay = reader->GetValueFloat(0);
            else if (reader->IsValue("use_shield_repair_post_delay"))
                out->UseShieldRepairPostDelay = reader->GetValueFloat(0);
            else if (reader->IsValue("use_shield_repair_at_damage_percent"))
                out->UseShieldRepairAtDamagePercent = reader->GetValueFloat(0);
            else if (reader->IsValue("use_hull_repair_pre_delay"))
                out->UseHullRepairPreDelay = reader->GetValueFloat(0);
            else if (reader->IsValue("use_hull_repair_post_delay"))
                out->UseHullRepairPostDelay = reader->GetValueFloat(0);
            else if (reader->IsValue("use_hull_repair_at_damage_percent"))
                out->UseHullRepairAtDamagePercent = reader->GetValueFloat(0);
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
                outNickname->ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("gun_fire_interval_time"))
                out->GunFireIntervalTime = reader->GetValueFloat(0);
            else if (reader->IsValue("gun_fire_interval_variance_percent"))
                out->GunFireIntervalVariancePercent = reader->GetValueFloat(0);
            else if (reader->IsValue("gun_fire_burst_interval_time"))
                out->GunFireBurstIntervalTime = reader->GetValueFloat(0);
            else if (reader->IsValue("gun_fire_burst_interval_variance_percent"))
                out->GunFireBurstIntervalVariancePercent = reader->GetValueFloat(0);
            else if (reader->IsValue("auto_turret_burst_interval_variance_percent"))
                out->AutoTurretBurstIntervalVariancePercent = reader->GetValueFloat(0);
            else if (reader->IsValue("gun_fire_no_burst_interval_time"))
                out->GunFireNoBurstIntervalTime = reader->GetValueFloat(0);
            else if (reader->IsValue("gun_fire_accuracy_cone_angle"))
                out->GunFireAccuracyConeAngle = reader->GetValueFloat(0) * DEG_TO_RAD;
            else if (reader->IsValue("gun_fire_accuracy_power"))
                out->GunFireAccuracyPower = reader->GetValueFloat(0);
            else if (reader->IsValue("gun_fire_accuracy_power_npc"))
                out->GunFireAccuracyPowerNpc = reader->GetValueFloat(0);
            else if (reader->IsValue("gun_target_point_switch_time"))
                out->GunTargetPointSwitchTime = reader->GetValueFloat(0);
            else if (reader->IsValue("gun_range_threshold"))
                out->GunRangeThreshold = reader->GetValueFloat(0);
            else if (reader->IsValue("gun_range_threshold_variance_percent"))
                out->GunRangeThresholdVariancePercent = reader->GetValueFloat(0);
            else if (reader->IsValue("auto_turret_interval_time"))
                out->AutoTurretIntervalTime = reader->GetValueFloat(0);
            else if (reader->IsValue("auto_turret_burst_interval_time"))
                out->AutoTurretBurstIntervalTime = reader->GetValueFloat(0);
            else if (reader->IsValue("auto_turret_no_burst_interval_time"))
                out->AutoTurretNoBurstIntervalTime = reader->GetValueFloat(0);
            else if (reader->IsValue("fire_style"))
            {
                // Retail compares "SINGLE" and discards the result: anything but
                // MULTIPLE stores 1.
                char const* style = reader->GetValueString();
                if (_stricmp(style, "MULTIPLE") == 0)
                    out->GunFireStyle = Personality::GunUseStruct::FIRE_STYLE_MULTIPLE;
                else
                {
                    _stricmp(style, "SINGLE");
                    out->GunFireStyle = Personality::GunUseStruct::FIRE_STYLE_SINGLE;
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
                outNickname->ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("mine_launch_interval"))
                out->MineLaunchInterval = reader->GetValueFloat(0);
            else if (reader->IsValue("mine_launch_cone_angle"))
                out->MineLaunchConeAngle = reader->GetValueFloat(0) * DEG_TO_RAD;
            else if (reader->IsValue("mine_launch_range"))
                out->MineLaunchRange = reader->GetValueFloat(0);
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
                outNickname->ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("missile_launch_range"))
                out->MissileLaunchRange = reader->GetValueFloat(0);
            else if (reader->IsValue("missile_launch_allow_out_of_range"))
                out->MissileLaunchAllowOutOfRange = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("missile_launch_interval_time"))
                out->MissileLaunchIntervalTime = reader->GetValueFloat(0);
            else if (reader->IsValue("missile_launch_interval_variance_percent"))
                out->MissileLaunchIntervalVariancePercent = reader->GetValueFloat(0);
            else if (reader->IsValue("missile_launch_cone_angle"))
                out->MissileLaunchConeAngle = reader->GetValueFloat(0) * DEG_TO_RAD;
            else if (reader->IsValue("anti_cruise_missile_min_distance"))
                out->AntiCruiseMissileMinDistance = reader->GetValueFloat(0);
            else if (reader->IsValue("anti_cruise_missile_max_distance"))
                out->AntiCruiseMissileMaxDistance = reader->GetValueFloat(0);
            else if (reader->IsValue("anti_cruise_missile_pre_fire_delay"))
                out->AntiCruiseMissilePreFireDelay = reader->GetValueFloat(0);
            else if (reader->IsValue("anti_cruise_missile_interval_time"))
                out->AntiCruiseMissileIntervalTime = reader->GetValueFloat(0);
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
                outNickname->ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("evade_break_damage_trigger_percent"))
                out->EvadeBreakDamageTriggerPercent = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_dodge_more_damage_trigger_percent"))
                out->EvadeDodgeMoreDamageTriggerPercent = reader->GetValueFloat(0);
            else if (reader->IsValue("drop_mines_damage_trigger_percent"))
                out->DropMinesDamageTriggerPercent = reader->GetValueFloat(0);
            else if (reader->IsValue("drop_mines_damage_trigger_time"))
                out->DropMinesDamageTriggerTime = reader->GetValueFloat(0);
            else if (reader->IsValue("engine_kill_face_damage_trigger_percent"))
                out->EngineKillFaceDamageTriggerPercent = reader->GetValueFloat(0);
            else if (reader->IsValue("engine_kill_face_damage_trigger_time"))
                out->EngineKillFaceDamageTriggerTime = reader->GetValueFloat(0);
            else if (reader->IsValue("roll_damage_trigger_percent"))
                out->RollDamageTriggerPercent = reader->GetValueFloat(0);
            else if (reader->IsValue("roll_damage_trigger_time"))
                out->RollDamageTriggerTime = reader->GetValueFloat(0);
            else if (reader->IsValue("afterburner_damage_trigger_percent"))
                out->AfterburnerDamageTriggerPercent = reader->GetValueFloat(0);
            else if (reader->IsValue("afterburner_damage_trigger_time"))
                out->AfterburnerDamageTriggerTime = reader->GetValueFloat(0);
            else if (reader->IsValue("brake_reverse_damage_trigger_percent"))
                out->BrakeReverseDamageTriggerPercent = reader->GetValueFloat(0);
            else if (reader->IsValue("fire_guns_damage_trigger_percent"))
                out->FireGunsDamageTriggerPercent = reader->GetValueFloat(0);
            else if (reader->IsValue("fire_guns_damage_trigger_time"))
                out->FireGunsDamageTriggerTime = reader->GetValueFloat(0);
            else if (reader->IsValue("fire_missiles_damage_trigger_percent"))
                out->FireMissilesDamageTriggerPercent = reader->GetValueFloat(0);
            else if (reader->IsValue("fire_missiles_damage_trigger_time"))
                out->FireMissilesDamageTriggerTime = reader->GetValueFloat(0);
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
                outNickname->ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("evade_missile_distance"))
                out->EvadeMissileDistance = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_break_missile_reaction_time"))
                out->EvadeBreakMissileReactionTime = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_slide_missile_reaction_time"))
                out->EvadeSlideMissileReactionTime = reader->GetValueFloat(0);
            else if (reader->IsValue("evade_afterburn_missile_reaction_time"))
                out->EvadeAfterburnMissileReactionTime = reader->GetValueFloat(0);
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
                outNickname->ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("force_attack_formation_active_time"))
                out->ForceAttackFormationActiveTime = reader->GetValueFloat(0);
            else if (reader->IsValue("force_attack_formation_unactive_time"))
                out->ForceAttackFormationUnactiveTime = reader->GetValueFloat(0);
            else if (reader->IsValue("break_formation_damage_trigger_percent"))
                out->BreakFormationDamageTriggerPercent = reader->GetValueFloat(0);
            else if (reader->IsValue("break_formation_damage_trigger_time"))
                out->BreakFormationDamageTriggerTime = reader->GetValueFloat(0);
            else if (reader->IsValue("break_apart_formation_damage_trigger_percent"))
                out->BreakApartFormationDamageTriggerPercent = reader->GetValueFloat(0);
            else if (reader->IsValue("break_apart_formation_damage_trigger_time"))
                out->BreakApartFormationDamageTriggerTime = reader->GetValueFloat(0);
            else if (reader->IsValue("break_formation_missile_reaction_time"))
                out->BreakFormationMissileReactionTime = reader->GetValueFloat(0);
            else if (reader->IsValue("break_apart_formation_missile_reaction_time"))
                out->BreakApartFormationMissileReactionTime = reader->GetValueFloat(0);
            else if (reader->IsValue("break_apart_formation_on_buzz_head_toward"))
                out->BreakApartFormationOnBuzzHeadToward = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("break_formation_on_buzz_head_toward_time"))
                out->BreakFormationOnBuzzHeadTowardTime = reader->GetValueFloat(0);
            else if (reader->IsValue("regroup_formation_on_buzz_head_toward"))
                out->RegroupFormationOnBuzzHeadToward = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("break_apart_formation_on_buzz_pass_by"))
                out->BreakApartFormationOnBuzzPassBy = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("break_formation_on_buzz_pass_by_time"))
                out->BreakFormationOnBuzzPassByTime = reader->GetValueFloat(0);
            else if (reader->IsValue("regroup_formation_on_buzz_pass_by"))
                out->RegroupFormationOnBuzzPassBy = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("break_apart_formation_on_evade_dodge"))
                out->BreakApartFormationOnEvadeDodge = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("break_formation_on_evade_dodge_time"))
                out->BreakFormationOnEvadeDodgeTime = reader->GetValueFloat(0);
            else if (reader->IsValue("regroup_formation_on_evade_dodge"))
                out->RegroupFormationOnEvadeDodge = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("break_apart_formation_on_evade_break"))
                out->BreakApartFormationOnEvadeBreak = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("break_formation_on_evade_break_time"))
                out->BreakFormationOnEvadeBreakTime = reader->GetValueFloat(0);
            else if (reader->IsValue("regroup_formation_on_evade_break"))
                out->RegroupFormationOnEvadeBreak = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("formation_exit_mode"))
            {
                // No match leaves the field as it was.
                if (_stricmp(reader->GetValueString(), "BREAK_AWAY_FROM_CENTER") == 0)
                    out->FormationExitMode = FORMATION_EXIT_BREAK_AWAY_FROM_CENTER;
                else if (_stricmp(reader->GetValueString(), "BREAK_AWAY_FROM_CENTER_AFTERBURNER") == 0)
                    out->FormationExitMode = FORMATION_EXIT_BREAK_AWAY_FROM_CENTER_AFTERBURNER;
                else if (_stricmp(reader->GetValueString(), "BRAKE_REVERSE") == 0)
                    out->FormationExitMode = FORMATION_EXIT_BRAKE_REVERSE;
                else if (_stricmp(reader->GetValueString(), "OUTRUN") == 0)
                    out->FormationExitMode = FORMATION_EXIT_OUTRUN;
                else if (_stricmp(reader->GetValueString(), "NOTHING") == 0)
                    out->FormationExitMode = FORMATION_EXIT_NOTHING;
            }
            else if (reader->IsValue("formation_exit_top_turn_break_away_throttle"))
                out->FormationExitTopTurnBreakAwayThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("formation_exit_roll_outrun_throttle"))
                out->FormationExitRollOutrunThrottle = reader->GetValueFloat(0);
            else if (reader->IsValue("formation_exit_max_time"))
                out->FormationExitMaxTime = reader->GetValueFloat(0);
            else if (reader->IsValue("leader_makes_me_tougher"))
                out->LeaderMakesMeTougher = ParseTrueFalse(reader->GetValueString());
        } while (reader->ReadValue());
    }

    // FUN_06f3c9b0: one attack_preference line "<class>, <range>, <weapon types>"
    // into record Index.
    void LoadAttackPreference(Personality::JobStruct* job, INIReader* reader, int index)
    {
        if (index == 0xC)
            return;

        reader->GetNumParameters();

        AttackPreference* records = job->AttackPreferences;
        for (int classIndex = 0; classIndex < 12; ++classIndex)
        {
            if (_stricmp(reader->GetValueString(0), g_ShipClassNames[classIndex].Name) != 0)
                continue;

            AttackPreference* record = &records[index];
            record->ShipClass = g_ShipClassNames[classIndex].ClassID;
            record->Range = reader->GetValueFloat(1);
            record->WeaponFlags = 0;
            std::strcpy(g_AttackPreferenceWeapons, reader->GetValueString(2));
            _strupr(g_AttackPreferenceWeapons);
            if (std::strstr(g_AttackPreferenceWeapons, "GUNS") != nullptr)
                record->WeaponFlags |= JobStruct::ATTACK_WEAPON_GUNS;
            if (std::strstr(g_AttackPreferenceWeapons, "GUIDED") != nullptr)
                record->WeaponFlags |= JobStruct::ATTACK_WEAPON_GUIDED;
            if (std::strstr(g_AttackPreferenceWeapons, "UNGUIDED") != nullptr)
                record->WeaponFlags |= JobStruct::ATTACK_WEAPON_UNGUIDED;
            if (std::strstr(g_AttackPreferenceWeapons, "TORPEDO") != nullptr)
                record->WeaponFlags |= JobStruct::ATTACK_WEAPON_TORPEDO;
            break;
        }

        // Terminator after this record, matched or not.
        records[index + 1].ShipClass = JobStruct::ATTACK_CLASS_END;
    }

    // FUN_06f3cad0: attack_subtarget_order token list -> JobStruct +0xAC ints,
    // terminated by 7.
    void LoadAttackSubtargetOrder(Personality::JobStruct* job, char* text)
    {
        char delimiters[] = " ,\t\n";
        int32_t* order = job->AttackSubtargetOrder;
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
                outNickname->ID = CreateID(reader->GetValueString());
            else if (reader->IsValue("loot_preference"))
            {
                char const* text = reader->GetValueString();
                out->LootPreferenceMask = 0;
                if (std::strstr(text, "LT_ALL") != nullptr)
                    out->LootPreferenceMask = Personality::JobStruct::LOOT_PREF_ALL;
                else if (std::strstr(text, "LT_NONE") != nullptr)
                    out->LootPreferenceMask = 0;
                else
                {
                    unsigned int flags = std::strstr(text, "LT_COMMODITIES") != nullptr ? Personality::JobStruct::LOOT_PREF_COMMODITIES : 0u;
                    if (std::strstr(text, "LT_EQUIPMENT") != nullptr)
                        flags |= Personality::JobStruct::LOOT_PREF_EQUIPMENT;
                    if (std::strstr(text, "LT_POTIONS") != nullptr)
                        flags |= Personality::JobStruct::LOOT_PREF_POTIONS;
                    out->LootPreferenceMask = (int32_t)flags;
                }
            }
            else if (reader->IsValue("loot_flee_threshold"))
                out->LootFleeThreshold = ParseToughness(reader->GetValueString());
            else if (reader->IsValue("flee_scene_threat_style"))
                out->FleeSceneThreatStyle = ParseToughness(reader->GetValueString());
            else if (reader->IsValue("flee_when_hull_damaged_percent"))
                out->FleeWhenHullDamagedPercent = reader->GetValueFloat(0);
            else if (reader->IsValue("flee_when_leader_flees_style"))
                out->FleeWhenLeaderFleesStyle = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("flee_no_weapons_style"))
                out->FleeNoWeaponsStyle = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("scene_toughness_threshold"))
                out->SceneToughnessThreshold = ParseToughness(reader->GetValueString());
            else if (reader->IsValue("target_toughness_preference"))
                out->TargetToughnessPreference = ParseToughness(reader->GetValueString());
            else if (reader->IsValue("wait_for_leader_target"))
                out->WaitForLeaderTarget = ParseTrueFalse(reader->GetValueString());
            else if (reader->IsValue("maximum_leader_target_distance"))
                out->MaximumLeaderTargetDistance = reader->GetValueFloat(0);
            else if (reader->IsValue("combat_drift_distance"))
            {
                // Key recognised, nothing stored.
            }
            else if (reader->IsValue("attack_order"))
            {
                char delimiters[] = " ,\t\n";
                AttackPreference* records = out->AttackPreferences;
                int count = 0;
                char* token = std::strtok(const_cast<char*>(reader->GetValueString()), delimiters);
                while (token != nullptr)
                {
                    if (_stricmp(token, "ANYTHING") == 0)
                        records[count++].ShipClass = JobStruct::ATTACK_CLASS_ANYTHING;
                    // The table also holds ANYTHING (11): an ANYTHING token takes
                    // two records, as in retail.
                    for (int classIndex = 0; classIndex < 12; ++classIndex)
                    {
                        if (_stricmp(token, g_ShipClassNames[classIndex].Name) != 0)
                            continue;

                        records[count].ShipClass = g_ShipClassNames[classIndex].ClassID;
                        records[count].Range = 5000.0f; // 0x459c4000
                        records[count].WeaponFlags = JobStruct::ATTACK_WEAPON_GUNS | JobStruct::ATTACK_WEAPON_GUIDED | JobStruct::ATTACK_WEAPON_UNGUIDED | JobStruct::ATTACK_WEAPON_TORPEDO;
                        ++count;
                    }
                    token = std::strtok(nullptr, delimiters);
                }
                records[count].ShipClass = JobStruct::ATTACK_CLASS_END;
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
                    out->FieldTargetingMode = JobStruct::FIELD_TARGETING_NEVER;
                else if (_stricmp(text, "LOW_DENSITY") == 0)
                    out->FieldTargetingMode = JobStruct::FIELD_TARGETING_LOW_DENSITY;
                else if (_stricmp(text, "HIGH_DENSITY") == 0)
                    out->FieldTargetingMode = JobStruct::FIELD_TARGETING_HIGH_DENSITY;
                else
                    out->FieldTargetingMode = _stricmp(text, "ALWAYS") == 0
                                              ? JobStruct::FIELD_TARGETING_ALWAYS
                                              : JobStruct::FIELD_TARGETING_LOW_DENSITY;
            }
            else if (reader->IsValue("force_attack_formation"))
            {
                out->ForceAttackFormation = ParseTrueFalse(reader->GetValueString());
                out->ForceAttackFormationSet = 1;
            }
            else if (reader->IsValue("allow_player_targeting"))
                out->AllowPlayerTargeting = ParseTrueFalse(reader->GetValueString());
        } while (reader->ReadValue());
    }

    // FUN_06f3cc10: one [Pilot] section into DAT_06fd0aa0.
    void LoadPilot(INIReader* reader)
    {
        PilotRefs refs;
        IDString nickname;
        refs.Inherit.Clear();
        refs.EvadeDodge.Clear();
        refs.EvadeBreak.Clear();
        refs.BuzzHeadToward.Clear();
        refs.BuzzPassBy.Clear();
        refs.Trail.Clear();
        refs.Strafe.Clear();
        refs.EngineKill.Clear();
        refs.Repair.Clear();
        refs.Gun.Clear();
        refs.Mine.Clear();
        refs.Missile.Clear();
        refs.DamageReaction.Clear();
        refs.MissileReaction.Clear();
        refs.Countermeasure.Clear();
        refs.Formation.Clear();
        refs.Job.Clear();
        nickname.Clear();

        if (reader->ReadValue())
        {
            do
            {
                if (reader->IsValue("nickname"))
                    nickname.ID = CreateID(reader->GetValueString());
                else if (reader->IsValue("inherit"))
                {
                    // Every non-empty reference of the (already loaded) parent
                    // overwrites ours; the parent's own inherit is not copied.
                    refs.Inherit.ID = CreateID(reader->GetValueString());
                    if (!refs.Inherit.IsEmpty())
                    {
                        std::map<unsigned int, PilotRefs>::iterator parent = g_Pilots.find(refs.Inherit.ID);
                        if (!(parent != g_Pilots.end()))
                            continue;

                        PilotRefs from = parent->second;
                        if (!from.EvadeDodge.IsEmpty())
                            refs.EvadeDodge = from.EvadeDodge;
                        if (!from.EvadeBreak.IsEmpty())
                            refs.EvadeBreak = from.EvadeBreak;
                        if (!from.BuzzHeadToward.IsEmpty())
                            refs.BuzzHeadToward = from.BuzzHeadToward;
                        if (!from.BuzzPassBy.IsEmpty())
                            refs.BuzzPassBy = from.BuzzPassBy;
                        if (!from.Trail.IsEmpty())
                            refs.Trail = from.Trail;
                        if (!from.Strafe.IsEmpty())
                            refs.Strafe = from.Strafe;
                        if (!from.EngineKill.IsEmpty())
                            refs.EngineKill = from.EngineKill;
                        if (!from.Repair.IsEmpty())
                            refs.Repair = from.Repair;
                        if (!from.Gun.IsEmpty())
                            refs.Gun = from.Gun;
                        if (!from.Mine.IsEmpty())
                            refs.Mine = from.Mine;
                        if (!from.Missile.IsEmpty())
                            refs.Missile = from.Missile;
                        if (!from.DamageReaction.IsEmpty())
                            refs.DamageReaction = from.DamageReaction;
                        if (!from.MissileReaction.IsEmpty())
                            refs.MissileReaction = from.MissileReaction;
                        if (!from.Countermeasure.IsEmpty())
                            refs.Countermeasure = from.Countermeasure;
                        if (!from.Formation.IsEmpty())
                            refs.Formation = from.Formation;
                        if (!from.Job.IsEmpty())
                            refs.Job = from.Job;
                    }
                }
                else if (reader->IsValue("evade_dodge_id"))
                    refs.EvadeDodge.ID = CreateID(reader->GetValueString());
                else if (reader->IsValue("evade_break_id"))
                    refs.EvadeBreak.ID = CreateID(reader->GetValueString());
                else if (reader->IsValue("buzz_head_toward_id"))
                    refs.BuzzHeadToward.ID = CreateID(reader->GetValueString());
                else if (reader->IsValue("buzz_pass_by_id"))
                    refs.BuzzPassBy.ID = CreateID(reader->GetValueString());
                else if (reader->IsValue("trail_id"))
                    refs.Trail.ID = CreateID(reader->GetValueString());
                else if (reader->IsValue("strafe_id"))
                    refs.Strafe.ID = CreateID(reader->GetValueString());
                else if (reader->IsValue("engine_kill_id"))
                    refs.EngineKill.ID = CreateID(reader->GetValueString());
                else if (reader->IsValue("repair_id"))
                    refs.Repair.ID = CreateID(reader->GetValueString());
                else if (reader->IsValue("gun_id"))
                    refs.Gun.ID = CreateID(reader->GetValueString());
                else if (reader->IsValue("mine_id"))
                    refs.Mine.ID = CreateID(reader->GetValueString());
                else if (reader->IsValue("missile_id"))
                    refs.Missile.ID = CreateID(reader->GetValueString());
                else if (reader->IsValue("damage_reaction_id"))
                    refs.DamageReaction.ID = CreateID(reader->GetValueString());
                else if (reader->IsValue("missile_reaction_id"))
                    refs.MissileReaction.ID = CreateID(reader->GetValueString());
                else if (reader->IsValue("countermeasure_id"))
                    refs.Countermeasure.ID = CreateID(reader->GetValueString());
                else if (reader->IsValue("formation_id"))
                    refs.Formation.ID = CreateID(reader->GetValueString());
                else if (reader->IsValue("job_id"))
                    refs.Job.ID = CreateID(reader->GetValueString());
            } while (reader->ReadValue());
        }

        // Unique insert: a pilot nickname seen before keeps its first definition.
        if (!nickname.IsEmpty())
            g_Pilots.insert(std::make_pair(nickname.ID, refs));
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
                g_EvadeDodgeBlocks.insert(std::make_pair(nickname.ID, block));
        }
        else if (reader->IsHeader("EvadeBreakBlock"))
        {
            Personality::EvadeBreakUseStruct block;
            IDString nickname;
            nickname.Clear();
            LoadEvadeBreakBlock(reader, &block, &nickname);
            if (!nickname.IsEmpty())
                g_EvadeBreakBlocks.insert(std::make_pair(nickname.ID, block));
        }
        else if (reader->IsHeader("BuzzHeadTowardBlock"))
        {
            Personality::BuzzHeadTowardUseStruct block;
            IDString nickname;
            nickname.Clear();
            LoadBuzzHeadTowardBlock(reader, &block, &nickname);
            if (!nickname.IsEmpty())
                g_BuzzHeadTowardBlocks.insert(std::make_pair(nickname.ID, block));
        }
        else if (reader->IsHeader("BuzzPassByBlock"))
        {
            Personality::BuzzPassByUseStruct block;
            IDString nickname;
            nickname.Clear();
            LoadBuzzPassByBlock(reader, &block, &nickname);
            if (!nickname.IsEmpty())
                g_BuzzPassByBlocks.insert(std::make_pair(nickname.ID, block));
        }
        else if (reader->IsHeader("TrailBlock"))
        {
            Personality::TrailUseStruct block;
            IDString nickname;
            nickname.Clear();
            LoadTrailBlock(reader, &block, &nickname);
            if (!nickname.IsEmpty())
                g_TrailBlocks.insert(std::make_pair(nickname.ID, block));
        }
        else if (reader->IsHeader("StrafeBlock"))
        {
            Personality::StrafeUseStruct block;
            IDString nickname;
            nickname.Clear();
            LoadStrafeBlock(reader, &block, &nickname);
            if (!nickname.IsEmpty())
                g_StrafeBlocks.insert(std::make_pair(nickname.ID, block));
        }
        else if (reader->IsHeader("EngineKillBlock"))
        {
            Personality::EngineKillUseStruct block;
            IDString nickname;
            nickname.Clear();
            LoadEngineKillBlock(reader, &block, &nickname);
            if (!nickname.IsEmpty())
                g_EngineKillBlocks.insert(std::make_pair(nickname.ID, block));
        }
        else if (reader->IsHeader("RepairBlock"))
        {
            Personality::RepairUseStruct block;
            IDString nickname;
            nickname.Clear();
            LoadRepairBlock(reader, &block, &nickname);
            if (!nickname.IsEmpty())
                g_RepairBlocks.insert(std::make_pair(nickname.ID, block));
        }
        else if (reader->IsHeader("GunBlock"))
        {
            Personality::GunUseStruct block;
            IDString nickname;
            nickname.Clear();
            LoadGunBlock(reader, &block, &nickname);
            if (!nickname.IsEmpty())
                g_GunBlocks.insert(std::make_pair(nickname.ID, block));
        }
        else if (reader->IsHeader("MineBlock"))
        {
            Personality::MineUseStruct block;
            IDString nickname;
            nickname.Clear();
            LoadMineBlock(reader, &block, &nickname);
            if (!nickname.IsEmpty())
                g_MineBlocks.insert(std::make_pair(nickname.ID, block));
        }
        else if (reader->IsHeader("MissileBlock"))
        {
            Personality::MissileUseStruct block;
            IDString nickname;
            nickname.Clear();
            LoadMissileBlock(reader, &block, &nickname);
            if (!nickname.IsEmpty())
                g_MissileBlocks.insert(std::make_pair(nickname.ID, block));
        }
        else if (reader->IsHeader("DamageReactionBlock"))
        {
            Personality::DamageReactionStruct block;
            IDString nickname;
            nickname.Clear();
            LoadDamageReactionBlock(reader, &block, &nickname);
            if (!nickname.IsEmpty())
                g_DamageReactionBlocks.insert(std::make_pair(nickname.ID, block));
        }
        else if (reader->IsHeader("MissileReactionBlock"))
        {
            Personality::MissileReactionStruct block;
            IDString nickname;
            nickname.Clear();
            LoadMissileReactionBlock(reader, &block, &nickname);
            if (!nickname.IsEmpty())
                g_MissileReactionBlocks.insert(std::make_pair(nickname.ID, block));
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
                        nickname.ID = CreateID(reader->GetValueString());
                    else if (reader->IsValue("countermeasure_active_time"))
                        block.CountermeasureActiveTime = reader->GetValueFloat(0);
                    else if (reader->IsValue("countermeasure_unactive_time"))
                        block.CountermeasureUnactiveTime = reader->GetValueFloat(0);
                } while (reader->ReadValue());
            }
            if (!nickname.IsEmpty())
                g_CountermeasureBlocks.insert(std::make_pair(nickname.ID, block));
        }
        else if (reader->IsHeader("FormationBlock"))
        {
            Personality::FormationUseStruct block;
            IDString nickname;
            nickname.Clear();
            LoadFormationBlock(reader, &block, &nickname);
            if (!nickname.IsEmpty())
                g_FormationBlocks.insert(std::make_pair(nickname.ID, block));
        }
        else if (reader->IsHeader("JobBlock"))
        {
            Personality::JobStruct block;
            IDString nickname;
            nickname.Clear();
            LoadJobBlock(reader, &block, &nickname);
            if (!nickname.IsEmpty())
                g_JobBlocks.insert(std::make_pair(nickname.ID, block));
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

    std::map<unsigned int, Personality::JobStruct>::iterator found = g_JobBlocks.find(jobID->ID);
    if (found == g_JobBlocks.end())
        return false;

    // force_attack_formation (+0x134) only replaces ours when the block set it
    // (+0x135); after a copy with +0x135 set, +0x135 stays 1.
    Personality::JobStruct job = found->second;
    bool forceAttackFormationSet = false;
    unsigned char forceAttackFormation = job.ForceAttackFormation;
    if (job.ForceAttackFormationSet != 0)
        forceAttackFormationSet = true;
    else
        forceAttackFormation = outPersonality->JobParams.ForceAttackFormation;

    outPersonality->JobParams = job;
    outPersonality->JobParams.ForceAttackFormation = forceAttackFormation;
    if (forceAttackFormationSet)
        outPersonality->JobParams.ForceAttackFormationSet = 1;
    return true;
}

// FUN_06f3e020
bool __cdecl GetPilotPersonality(unsigned int* pilotID, pub::AI::Personality* outPersonality)
{
    std::map<unsigned int, PilotRefs>::iterator pilot = g_Pilots.find(*pilotID);
    if (pilot == g_Pilots.end())
        return false;

    PilotRefs refs = pilot->second;

    if (!refs.EvadeDodge.IsEmpty())
    {
        std::map<unsigned int, Personality::EvadeDodgeUseStruct>::iterator found =
            g_EvadeDodgeBlocks.find(refs.EvadeDodge.ID);
        if (found != g_EvadeDodgeBlocks.end())
            outPersonality->EvadeDodgeParams = found->second;
    }
    if (!refs.EvadeBreak.IsEmpty())
    {
        std::map<unsigned int, Personality::EvadeBreakUseStruct>::iterator found =
            g_EvadeBreakBlocks.find(refs.EvadeBreak.ID);
        if (found != g_EvadeBreakBlocks.end())
            outPersonality->EvadeBreakParams = found->second;
    }
    if (!refs.BuzzHeadToward.IsEmpty())
    {
        std::map<unsigned int, Personality::BuzzHeadTowardUseStruct>::iterator found =
            g_BuzzHeadTowardBlocks.find(refs.BuzzHeadToward.ID);
        if (found != g_BuzzHeadTowardBlocks.end())
            outPersonality->BuzzHeadParams = found->second;
    }
    if (!refs.BuzzPassBy.IsEmpty())
    {
        std::map<unsigned int, Personality::BuzzPassByUseStruct>::iterator found =
            g_BuzzPassByBlocks.find(refs.BuzzPassBy.ID);
        if (found != g_BuzzPassByBlocks.end())
            outPersonality->BuzzPassParams = found->second;
    }
    if (!refs.Trail.IsEmpty())
    {
        std::map<unsigned int, Personality::TrailUseStruct>::iterator found = g_TrailBlocks.find(refs.Trail.ID);
        if (found != g_TrailBlocks.end())
            outPersonality->TrailParams = found->second;
    }
    if (!refs.Strafe.IsEmpty())
    {
        std::map<unsigned int, Personality::StrafeUseStruct>::iterator found = g_StrafeBlocks.find(refs.Strafe.ID);
        if (found != g_StrafeBlocks.end())
            outPersonality->StrafeParams = found->second;
    }
    if (!refs.EngineKill.IsEmpty())
    {
        std::map<unsigned int, Personality::EngineKillUseStruct>::iterator found =
            g_EngineKillBlocks.find(refs.EngineKill.ID);
        if (found != g_EngineKillBlocks.end())
            outPersonality->EngineKillParams = found->second;
    }
    if (!refs.Repair.IsEmpty())
    {
        std::map<unsigned int, Personality::RepairUseStruct>::iterator found = g_RepairBlocks.find(refs.Repair.ID);
        if (found != g_RepairBlocks.end())
            outPersonality->RepairParams = found->second;
    }
    if (!refs.Gun.IsEmpty())
    {
        std::map<unsigned int, Personality::GunUseStruct>::iterator found = g_GunBlocks.find(refs.Gun.ID);
        if (found != g_GunBlocks.end())
            outPersonality->GunParams = found->second;
    }
    if (!refs.Mine.IsEmpty())
    {
        std::map<unsigned int, Personality::MineUseStruct>::iterator found = g_MineBlocks.find(refs.Mine.ID);
        if (found != g_MineBlocks.end())
            outPersonality->MineParams = found->second;
    }
    if (!refs.Missile.IsEmpty())
    {
        std::map<unsigned int, Personality::MissileUseStruct>::iterator found =
            g_MissileBlocks.find(refs.Missile.ID);
        if (found != g_MissileBlocks.end())
            outPersonality->MissileParams = found->second;
    }
    if (!refs.DamageReaction.IsEmpty())
    {
        std::map<unsigned int, Personality::DamageReactionStruct>::iterator found =
            g_DamageReactionBlocks.find(refs.DamageReaction.ID);
        if (found != g_DamageReactionBlocks.end())
            outPersonality->DamageReaction = found->second;
    }
    if (!refs.MissileReaction.IsEmpty())
    {
        std::map<unsigned int, Personality::MissileReactionStruct>::iterator found =
            g_MissileReactionBlocks.find(refs.MissileReaction.ID);
        if (found != g_MissileReactionBlocks.end())
            outPersonality->MissileReaction = found->second;
    }
    if (!refs.Countermeasure.IsEmpty())
    {
        std::map<unsigned int, Personality::CountermeasureUseStruct>::iterator found =
            g_CountermeasureBlocks.find(refs.Countermeasure.ID);
        if (found != g_CountermeasureBlocks.end())
            outPersonality->CMParams = found->second;
    }
    if (!refs.Formation.IsEmpty())
    {
        std::map<unsigned int, Personality::FormationUseStruct>::iterator found =
            g_FormationBlocks.find(refs.Formation.ID);
        if (found != g_FormationBlocks.end())
            outPersonality->FormationParams = found->second;
    }

    // With a job_id, the inherited pilot's job is applied first, then our own.
    // Retail also default-constructs an unused local Personality on the inherit path.
    if (refs.Job.IsEmpty())
        return true;

    if (!refs.Inherit.IsEmpty())
    {
        std::map<unsigned int, PilotRefs>::iterator parent = g_Pilots.find(refs.Inherit.ID);
        if (parent != g_Pilots.end())
        {
            PilotRefs parentRefs = parent->second;
            ApplyPilotJob(&parentRefs.Job, outPersonality);
        }
    }
    ApplyPilotJob(&refs.Job, outPersonality);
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
