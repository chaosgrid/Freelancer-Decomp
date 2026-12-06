// The perf option registry: the table of named float options, lookup by name and by IDS id, the
// loading and saving of PerfOptions.ini, and the application of changed values.
//
// The registry is described in PerfOptions.h.
//
// Retail: freelancer.exe, Client\PerfOptions.cpp.

#include "PerfOptions.h"
#include "GameFlow/Thorn/Script.h" // LAB_004548f0: the skip_transition_scripts option's apply callback.

#include "Space/Environment/CliAsteroid.h"
#include "Space/Environment/NebulaEffect.h"
#include "Common/CliArch.h"
#include "Common/Archetype.h"
#include "Common/INIReader.h"
#include "Common/NewCharDB.h"
#include "Common/RTCSlider.h"
#include "Common/CmnMisc.h"   // GetUserDataPath
#include "Common/Timing.h" // Timing::GetMachineSpeed
#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "Globals.h"
#include "RenderMgr.h" // ApplyGammaRampOption / ApplyDitherControlOption / ApplyMipFilterControlOption
#include "Space/HUD/HUDTarget.h"       // HUDShipOfObjRw (FUN_00543320 chain)
#include "Space/PlayerBehavior.h"  // GetPlayerObjRW (FUN_0054baf0)
#include "Common/Object.h"
#include "Common/IObjInspectImpl.h"     // IBehaviorManager::set_turn_sensitivity
#include "Common/Mouse.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Render/IRenderPipeline.h"
#include "Render/Slots.h"          // Render::PipelineState
#include "Shading/Shading.h"
#include "Space/Environment/SolarWorld.h"
#include "Space/Environment/StarSphere.h"
#include "Space/Environment/StarSys.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

// Types and helpers local to this file.
namespace
{
    // Retail source coordinates for the FDUMP below.
    char const g_PerfOptionsCpp[] = "E:\\FL\\Scratch\\Source\\Client\\PerfOptions.cpp";

    // DAT_0067ed10..DAT_0067ed28 — seven floats read back through FUN_005b3510(index).
    int const PERF_SLOT_COUNT = 7;
    float g_Slots[PERF_SLOT_COUNT] = {};

    bool g_SkipMachineWarnings = false;    // DAT_0067a439

    int   g_MaxSubmittedSounds = 0x20;      // DAT_00615c6c
    bool  g_EnableTooltips = true;         // DAT_00615c68 (.data initial 01h)
    bool  g_EnableRollover = true;         // DAT_00615c69 (.data initial 01h)
    bool  g_Cockpit = false;               // DAT_0067ed44
    bool  g_AutohideManeuverBar = false;   // DAT_0067ed46
    bool  g_AdvancedGraphics = false;      // DAT_0067ed3c
    int   g_GeneralGraphics = -1;           // DAT_00615c64 (.data initial FFFFFFFFh)
    int   g_DefaultGraphics = 0;            // DAT_0067ed40
    float g_SpaceDustDetail = 1.0f;         // DAT_00614080 (.data initial 0x3f800000)
    float g_GenericEffectPerf = 1.0f;       // DAT_006129c8 (.data initial 0x3f800000)

    // ftol() truncates toward zero; retail relies on that everywhere below.
    int Ftol(float value)
    {
        return (int)value;
    }

    // ------------------------------------------------------------------
    // Apply callbacks. Each is one retail function; its address is on the line.
    // ------------------------------------------------------------------

    void ApplyAudioMusic(float value) { SetClientAudioMusicVolume(value); }         // LAB_00428e00
    void ApplyAudioAmbient(float value) { SetClientAudioAmbientVolume(value); }     // LAB_00428e30
    void ApplyAudioSfx(float value) { SetClientAudioSfxVolume(value); }             // LAB_00428e60
    void ApplyAudioInterface(float value) { SetClientAudioInterfaceVolume(value); } // LAB_00428e90
    void ApplyAudioVoice(float value) { SetClientAudioVoiceVolume(value); }         // LAB_00428ec0

    void ApplySoundMaxDistScale(float value)  // LAB_005b6230 — DAT_0067ed18
    {
        // Readers go through FUN_005b3510(2).
        g_Slots[PERF_SLOT_SOUND_MAX_DIST_SCALE] = value;
    }

    void ApplySoundLevelOfDetail(float value)  // LAB_005b4bd0 — DAT_0067ed1c + FUN_0042ac30
    {
        // floor(2 * (1 - v)) in double, as on the x87 stack.
        g_Slots[PERF_SLOT_SOUND_LEVEL_OF_DETAIL] = value;
        SetClientSoundLOD((int)floor(2.0 * (1.0 - (double)value)));
    }

    void ApplyUse3DSounds(float value)  // LAB_005b6240 — DAT_0067ed20
    {
        g_Slots[PERF_SLOT_USE3D_SOUNDS] = value;
    }

    void ApplyDynamicCommHead(float value)  // LAB_005b6250 — DAT_0067ed24
    {
        g_Slots[PERF_SLOT_DYNAMIC_COMM_HEAD] = value;
    }

    void ApplyDifficultyScale(float value)  // LAB_005b6260 — DAT_0067ed28
    {
        g_Slots[PERF_SLOT_DIFFICULTY_SCALE] = value;
    }

    void ApplyMaxSubmittedSounds(float value)  // LAB_005b3870 — DAT_00615c6c
    {
        // DAT_005ca230 / DAT_005c75e0; the product and sum stay on the x87 stack, so they are not
        // rounded to float.
        g_MaxSubmittedSounds = (int)((double)value * 100.0 + 0.5);
    }

    void ApplyEnableTooltips(float value) { g_EnableTooltips = value > 0.5f; }  // LAB_005b37e0
    void ApplyEnableRollover(float value) { g_EnableRollover = value > 0.5f; }  // LAB_005b3800
    void ApplyCockpit(float value) { g_Cockpit = value > 0.5f; }                // LAB_005b3820

    void ApplyAutohideManeuverBar(float value)  // LAB_005b3840
    {
        g_AutohideManeuverBar = value > 0.5f;
    }

    void ApplyGeneralGraphics(float value) { g_GeneralGraphics = Ftol(value); }     // LAB_005b3890
    void ApplyAdvancedGraphics(float value) { g_AdvancedGraphics = value != 0.f; } // LAB_005b38a0
    void ApplyDefaultGraphics(float value) { g_DefaultGraphics = Ftol(value); }     // LAB_005b38c0

    void ApplySpaceDustDetail(float value) { g_SpaceDustDetail = value; }           // LAB_0054c3e0
    // LAB_004f7090 (DAT_005c89b8 is the double 1.0).
    void ApplyGenericEffectPerf(float value)
    {
        g_GenericEffectPerf = (float)(1.0 - (double)value);
    }
    void ApplySunEffect(float value) // LAB_00510bf0 — DAT_0067509c
    {
        // 1.33333 is the double DAT_005db640, not 4/3. Retail stores the float and keeps the
        // unrounded Q on the FPU for the loop.
        double q = (double)value * 1.33333;
        if (q > 1.0)
            q = 1.0;
        g_SunEffectQuality = (float)q;

        // Every star of the list DAT_00675180 (GetStarSphereList): its sun body (+0x14) gets
        // m_LODReduction (+0x2b8) = ftol(m_MaxLOD (+0x2b4) * (1.0f - Q) + 0.5f). No null tests.
        double const keep = 1.0 - q;
        StarSphereListNode* const sentinel = GetStarSphereList()->sentinel;
        for (StarSphereListNode* node = sentinel->next; node != sentinel; node = node->next)
        {
            SunEffectBody* const body = node->sphere->GetSunBody();
            body->SetLODReduction((int)((double)body->GetMaxLOD() * keep + 0.5));
        }
    }

    // LAB_005b42a0 - apply shared by AtmosphereMaterialConfig (option +0x20 = 1) and
    // HUDAnimConfig (+0x20 = 4); vtable PTR_OnAddHost_005e6f80. 0.999 is DAT_005c8b68.
    void ApplyMaterialRecordOption(unsigned long recordIndex, float value)
    {
        if (DALib::g_MaterialLib == nullptr)
            return;
        unsigned long enabled = 1;
        if (!((double)value > 0.999))
            enabled = 0;
        DALib::g_MaterialLib->SetGlobalRecordValue(recordIndex, &enabled);
        DALib::g_MaterialLib->ResolveTexturesGroup(0, 0.0f);
    }

    // LAB_004c70b0 (cdecl, the option value) - m_TurnSensitivity: the player IObjRW
    // (FUN_0054baf0), its +0xc CBase, the CObject at +4 of class 0x503 (the inlined
    // FUN_00543320 chain, each step null-tested), CEqObj::get_behavior_interface; a manager gets
    // IBehaviorManager::set_turn_sensitivity(Value).
    void ApplyTurnSensitivity(float value)
    {
        CShip* const ship = HUDShipOfObjRw(GetPlayerObjRW());
        if (ship == nullptr)
            return;
        IBehaviorManager* const behavior = ship->GetBehaviorInterface();
        if (behavior == nullptr)
            return;
        behavior->SetTurnSensitivity(value);
    }

    void ApplyAtmosphereMaterialConfig(float value) { ApplyMaterialRecordOption(1, value); }
    void ApplyHUDAnimConfig(float value) { ApplyMaterialRecordOption(4, value); }

    void ApplyUseEnvironmentMaps(float value)  // LAB_005b4700 - DAT_0067ed10
    {
        // A non-zero device ability 8 keeps the raw value in slot 0, every other path stores 0.
        // The HRESULT is not examined.
        unsigned long ability = 0;
        IRenderPipeline* pipe = DALib::g_Pipeline;
        if (value > 0.f && pipe != nullptr)
        {
            pipe->QueryDeviceAbility(8, &ability);
            if (ability != 0)
            {
                g_Slots[PERF_SLOT_USE_ENVIRONMENT_MAPS] = value;
                return;
            }
        }
        g_Slots[PERF_SLOT_USE_ENVIRONMENT_MAPS] = 0.f;
    }

    void ApplyHighDetailTextures(float value)  // LAB_005b4870 - DAT_0067ed14
    {
        // DALib::g_Pipeline is dereferenced without a null check here.
        unsigned long vidMem = 0;
        int lowVidMem = 0;
        IRenderPipeline* pipe = DALib::g_Pipeline;
        if (pipe->QueryDeviceAbility(3, &vidMem) >= 0)
            lowVidMem = ((vidMem & 0xfff00000) < 0x01100000) ? 1 : 0;

        // Each flag is "v > double constant".
        double const v = (double)value;
        int const highDetail = (v > 0.6 && lowVidMem == 0) ? 1 : 0; // DAT_005d5068
        int const pipelineState4 = (v > 0.5) ? 1 : 0;                // DAT_005c75e8
        unsigned long record0 = (v > 0.4) ? 1 : 0;                    // DAT_005e7028
        unsigned long record2 = (v > 0.3) ? 1 : 0;                    // DAT_005c9858

        if (DALib::g_MaterialLib != nullptr)
        {
            DALib::g_MaterialLib->SetGlobalRecordValue(0, &record0);
            DALib::g_MaterialLib->SetGlobalRecordValue(2, &record2);
            DALib::g_MaterialLib->ResolveTexturesGroup(0, 0.0f);
        }
        if (DALib::g_TextureLib != nullptr)
            DALib::g_TextureLib->SetGenericSlot(TEXTURE_SLOT_LOD_SIZE_LIMIT, highDetail != 0 ? 0u : 0x80u);
        g_Slots[PERF_SLOT_HIGH_DETAIL_TEXTURES] = highDetail != 0 ? 1.f : 0.f;
        pipe = DALib::g_Pipeline;
        if (pipe != nullptr)
            pipe->SetPipelineState(Render::PIPELINE_STATE_TEXTURE_ALLOW32_BIT, pipelineState4);
    }

    // level_of_detail: the retail option object is 0x28 bytes (ctor 005b4430) -- the common
    // 0x1c head, then +0x1c an archetype enumerator (vtable PTR_LAB_005e6fb8, one slot
    // LAB_005b4540), +0x20 a byte and +0x24 a float, both written by the apply below. The
    // port keeps the three tail members as file statics.
    //
    // LAB_005b4540: a record with a companion (Root+0x04) gets FUN_00406c50(companion, 0); every
    // record returns true, so the walk never stops early.
    struct CFLevelOfDetailEnumerator : Archetype::CArchEnumeratorArchetype
    {
        bool Enumerate(Archetype::CRootArchetype* record) override
        {
            if (record->m_Companion != nullptr)
                Archetype::CliObjRecomputeLODPick(record->m_Companion, nullptr);
            return true;
        }
    };

    CFLevelOfDetailEnumerator g_LevelOfDetailEnumerator; // option +0x1c
    bool g_LevelOfDetailLow = false;                   // option +0x20
    float g_LevelOfDetailScale = 0.f;                   // option +0x24

    void ApplyLevelOfDetail(float value)  // LAB_005b4560 (thiscall on the option, RET 4)
    {
        // 0.75 is DAT_005debf8; a NaN v is not low.
        bool const low = (double)value < 0.75;
        g_LevelOfDetailLow = low;

        // All on the x87 stack, then rounded once to float. Constants: 4/3 DAT_005e6fd8,
        // 0.5 DAT_005c75e8, 4.0 DAT_005db628, 1.0 DAT_005c89b8.
        double scale = 0.0;
        if (low)
            scale = (double)value * (4.0 / 3.0) * 0.5 + 0.5;
        else
            scale = ((double)value - 0.75) * 4.0 + 1.0;
        g_LevelOfDetailScale = (float)scale;

        Archetype::SetArchLODGlobals(low ? 1 : 0, g_LevelOfDetailScale); // FUN_004022b0

        Archetype::EnumSimples(&g_LevelOfDetailEnumerator);
        Archetype::EnumShips(&g_LevelOfDetailEnumerator);
        Archetype::EnumEquipment(&g_LevelOfDetailEnumerator);
        Archetype::EnumSolars(&g_LevelOfDetailEnumerator);

        SolarSpheresApplyDetail(g_LevelOfDetailScale); // FUN_005488a0
    }

    // ------------------------------------------------------------------
    // The registry. Retail builds it from static initializers into a heap std::list
    // (DAT_0067ed04, count DAT_0067ed08; FUN_005b3520 pushes each option object). The port holds
    // the same rows in a fixed table, in retail's list order -- the _initterm order of the
    // registrars (XC slots 54, 72..74, 469, 586, 611, 626, 670, 828, 837, then 1107..1131). That
    // order drives FUN_005b40f0 (apply) and FUN_005b3ec0 (save). The [PerfCount] check compares
    // against the full retail count of 36.
    // ------------------------------------------------------------------
    PerfOption g_Options[] = {
        { "mouse_speed",              0x5dd, 0, 0.f, -1.f, ApplyMouseSpeedOption },  // LAB_0041d970
        { "gamma_ramp",               0x534, 0, 0.f, -1.f, ApplyGammaRampOption },  // LAB_004244e0
        { "DitherControl",            0x67f, 0, 0.f, -1.f, ApplyDitherControlOption },  // LAB_00424630
        { "MipFilterControlCallback", 0,     0, 0.f, -1.f, ApplyMipFilterControlOption },  // LAB_004246d0
        // m_TurnSensitivity / Nebula / SunEffect / Asteroids / star_sphere: the ctor leaves +0x08 at
        // 0 and passes the IDS as FUN_005b3520's second argument, which stores it at +0x08 when
        // non-zero.
        { "TurnSensitivity",          0x614, 0, 0.f, -1.f, ApplyTurnSensitivity },  // LAB_004c70b0
        { "generic_effect_perf",      0x5cb, 0, 0.f, -1.f, ApplyGenericEffectPerf },
        { "Nebula",                   0x57d, 0, 0.f, -1.f, NebulaApplyGlobalDetail },  // FUN_00509b80
        { "SunEffect",                0x5ca, 0, 0.f, -1.f, ApplySunEffect },  // LAB_00510bf0
        { "Asteroids",                0x57c, 0, 0.f, -1.f, CliAsteroidApplyGlobalDetail },  // LAB_005267f0
        { "space_dust_detail",        0x57a, 0, 0.f, -1.f, ApplySpaceDustDetail },
        { "star_sphere",              0x57b, 0, 0.f, -1.f, StarSphereApplyDetail },  // LAB_00552cd0
        { "AtmosphereMaterialConfig", 0x5c9, 0, 0.f, -1.f, ApplyAtmosphereMaterialConfig },  // LAB_005b42a0
        { "HUDAnimConfig",            0x65e, 0, 0.f, -1.f, ApplyHUDAnimConfig },  // LAB_005b42a0
        { "level_of_detail",          0x5d5, 0, 0.f, -1.f, ApplyLevelOfDetail },  // LAB_005b4560
        { "use_environment_maps",     0x657, 0, 0.f, -1.f, ApplyUseEnvironmentMaps },  // LAB_005b4700
        { "high_detail_textures",     0x658, 0, 0.f, -1.f, ApplyHighDetailTextures },  // LAB_005b4870
        { "sound_max_dist_scale",     0x77a, 0, 0.f, -1.f, ApplySoundMaxDistScale },
        { "sound_level_of_detail",    0x77b, 0, 0.f, -1.f, ApplySoundLevelOfDetail },
        { "USE_3D_SOUNDS",            0x77e, 0, 0.f, -1.f, ApplyUse3DSounds },
        { "audio_music",              0x539, 0, 0.f, -1.f, ApplyAudioMusic },
        { "audio_ambient",            0x584, 0, 0.f, -1.f, ApplyAudioAmbient },
        { "audio_sfx",                0x538, 0, 0.f, -1.f, ApplyAudioSfx },
        { "audio_interface",          0x583, 0, 0.f, -1.f, ApplyAudioInterface },
        { "audio_voice",              0x581, 0, 0.f, -1.f, ApplyAudioVoice },
        // FUN_005b5380: +0x18 = [PTR_set_slider_005c6ce8] (COMMON.DLL RtcSlider::set_slider) on the
        // base option vtable 005d6d50, whose apply 004c7160 calls it cdecl with the value.
        { "rtc_performance",          0x656, 0, 0.f, -1.f, RtcSlider::SetSlider },
        { "general_graphics",         0,     0, 0.f, -1.f, ApplyGeneralGraphics },
        { "advanced_graphics",        0,     0, 0.f, -1.f, ApplyAdvancedGraphics },
        { "default_graphics",         0,     0, 0.f, -1.f, ApplyDefaultGraphics },
        // 1.0 = transition scripts enabled (the skip latch is set below 0.5), 1.0 on a first run;
        // cockpit (1.0) and DIFFICULTY_SCALE (step * 0.5, 1.0) get their first-run values from
        // CNNPreferences::ApplyPercent, which overwrites the Default * 0.01 seed of PrefOption::ParseLine.
        { "skip_transition_scripts",  0x5d7, 0, 0.f, -1.f, GFScriptSequenceSetSkipOption },
        { "enable_tooltips",          0x578, 0, 0.f, -1.f, ApplyEnableTooltips },
        { "enable_rollover",          0x579, 0, 0.f, -1.f, ApplyEnableRollover },
        { "cockpit",                  0x5da, 0, 0.f, -1.f, ApplyCockpit },
        { "USE_DYNAMIC_COMM_HEAD",    0x631, 0, 0.f, -1.f, ApplyDynamicCommHead },
        { "DIFFICULTY_SCALE",         0x57f, 0, 0.f, -1.f, ApplyDifficultyScale },
        { "autohide_maneuver_bar",    0x613, 0, 0.f, -1.f, ApplyAutohideManeuverBar },
        { "max_submitted_sounds",     0x687, 0, 0.f, -1.f, ApplyMaxSubmittedSounds },
    };

    unsigned const OPTION_COUNT = sizeof(g_Options) / sizeof(g_Options[0]);
} // namespace

    // FUN_004a92a0 — hardware graphics score in [0.25, 1.0], through
    // IRenderPipeline::QueryDeviceAbility (vtable+0x20).
    //
    // Ability index 4 = HW T&L flag (RP8 Ability_[4]: DevCaps HWTRANSFORMANDLIGHT &&
    // DRAWPRIMITIVES2EX). Ability index 3 = video memory bytes (Ability_[3] = VidMem_).
    // Timing::GetMachineSpeed thresholds are 1000 / 800 / 700 (retail units).
    float ProbeMachineGraphicsLevel()
    {
        float gfxScore = 1.f;
        unsigned long abilityHwTnL = 0; // out of QueryDeviceAbility(4)
        unsigned long abilityVidMem = 0;

        IRenderPipeline* pipe = DALib::g_Pipeline;
        if (pipe != nullptr)
        {
            // Retail always reaches the first Query with GfxScore already 1.0. Failure or a
            // non-zero HW-T&L flag jumps to the CPU-speed half with that 1.0 intact.
            abilityHwTnL = 0;
            Genresult const hr4 = pipe->QueryDeviceAbility(4, &abilityHwTnL);
            if (hr4 >= 0 && abilityHwTnL == 0)
            {
                // No HW T&L: drop to 0.75, then maybe 0.5 from VRAM.
                gfxScore = 0.75f; // 0x3f400000
                abilityVidMem = 0;
                Genresult const hr3 = pipe->QueryDeviceAbility(3, &abilityVidMem);
                if (hr3 >= 0)
                {
                    // (VidMem & 0xfff00000) < 0x01100000 → under ~17 MiB → 0.5
                    if ((abilityVidMem & 0xfff00000) < 0x01100000)
                        gfxScore = 0.5f; // 0x3f000000
                }
            }
        }

        float cpuScore;
        int const machineSpeed = Timing::GetMachineSpeed();
        if (machineSpeed > 0x3e8) // > 1000
        {
            cpuScore = 1.f;
        }
        else
        {
            // Ability_[4]==0 → 0.6 (DAT_005d2c9c); else 0.75 (DAT_005c8930).
            if (abilityHwTnL == 0)
                cpuScore = 0.6f;
            else
                cpuScore = 0.75f;

            if (machineSpeed < 0x320) // < 800
            {
                if (machineSpeed < 0x2bc) // < 700
                    cpuScore = 0.25f;    // DAT_005c94f8
                else
                    cpuScore = 0.6f;     // DAT_005d2c9c
            }
        }

        if (gfxScore < cpuScore)
            return gfxScore;
        return cpuScore;
    }

PerfOption* FindPerfOption(char const* name)
{
    // FUN_005b36b0 — the first option whose name (+0x04) matches; Name is not null-tested.
    for (unsigned index = 0; index < OPTION_COUNT; ++index)
    {
        if (strcmp(g_Options[index].name, name) == 0)
            return &g_Options[index];
    }
    return nullptr;
}

PerfOption* FindPerfOptionByIDs(int idsName)
{
    // FUN_005b3770 — the first option whose IDS name (+0x08) equals IdsName. Zero is not
    // special-cased: it finds the first option registered without an IDS name.
    for (unsigned index = 0; index < OPTION_COUNT; ++index)
    {
        if (g_Options[index].idsName == idsName)
            return &g_Options[index];
    }
    return nullptr;
}

float GetPerfOptionSlot(int index)
{
    // FUN_005b3510: no bounds check.
    return g_Slots[index];
}

void ApplyChangedPerfOptions()
{
    // FUN_005b40f0.
    for (unsigned index = 0; index < OPTION_COUNT; ++index)
    {
        PerfOption& option = g_Options[index];
        if (option.applied == option.value)
            continue;
        option.applied = option.value;
        if (option.apply != nullptr)
            option.apply(option.value);
    }
}

bool GetSkipMachineWarnings()
{
    return g_SkipMachineWarnings;
}

void SetSkipMachineWarnings(bool skip)
{
    g_SkipMachineWarnings = skip;
}

int GetMaxSubmittedSounds()
{
    // FUN_005b3860.
    return g_MaxSubmittedSounds;
}

float GetPerfSpaceDustDetail() { return g_SpaceDustDetail; }
float GetPerfGenericEffectPerf() { return g_GenericEffectPerf; }

bool LoadPerfOptions(char const* fileName, PerfDisplaySettings* display)
{
    // FUN_005b38d0. GetUserDataPath's result is not tested.
    char userPath[MAX_PATH];
    GetUserDataPath(userPath);

    char iniPath[MAX_PATH];
    _makepath(iniPath, nullptr, userPath, fileName, nullptr);

    for (int slot = 0; slot < PERF_SLOT_COUNT; ++slot)
        g_Slots[slot] = 0.f;

    bool ok = false;
    bool versionOk = false;
    int expected = 0;
    int parsed = 0;

    INIReader ini;
    if (!ini.Open(iniPath, false))
        return false;

    if (ini.ReadHeader())
    {
        do
        {
            if (ini.IsHeader("PerfVersion"))
            {
                if (!ini.ReadValue())
                    continue;
                do
                {
                    if (ini.IsValue("version"))
                        ok = ini.GetValueFloat(0) >= 5.f;
                    else if (ini.IsValue("SkipMachineWarnings"))
                        g_SkipMachineWarnings = ini.GetValueBool(0);
                } while (ini.ReadValue());
                // Retail stashes the version verdict here and restores it after every accepted
                // [PerfOptions] entry, so the last entry cannot decide the whole file.
                versionOk = ok;
            }
            else if (ini.IsHeader("PerfCount"))
            {
                if (!ini.ReadValue())
                    continue;
                do
                {
                    if (ini.IsValue("count"))
                        expected = Ftol(ini.GetValueFloat(0));
                } while (ini.ReadValue());
            }
            else if (ini.IsHeader("PerfOptions"))
            {
                if (!ok)
                {
                    g_Fdump(FDUMP_TRACE1, "%s(%d) : TRACE_1:General:%s", g_PerfOptionsCpp, 0x127,
                          "perfoptions out of date -- reverting to defaults");
                    break;
                }
                if (!ini.ReadValue())
                    continue;
                do
                {
                    if (!ok)
                        break;
                    PerfOption* option = FindPerfOption(ini.GetNamePtr());
                    if (option == nullptr)
                        continue;
                    float const value = ini.GetValueFloat(0);
                    parsed += 1;
                    // A value below zero or NaN is rejected.
                    if (!(value >= 0.f))
                    {
                        ok = false;
                        versionOk = false;
                        continue;
                    }
                    option->value = value;
                    ok = versionOk;
                } while (ini.ReadValue());
            }
            else if (ini.IsHeader("Display") && display != nullptr)
            {
                if (!ini.ReadValue())
                    continue;
                do
                {
                    if (ini.IsValue("size"))
                    {
                        display->width = ini.GetValueInt(0);
                        display->height = ini.GetValueInt(1);
                    }
                    else if (ini.IsValue("color_bpp"))
                        display->colorBpp = ini.GetValueInt(0);
                    else if (ini.IsValue("depth_bpp"))
                        display->depthBpp = ini.GetValueInt(0);
                } while (ini.ReadValue());
            }
        } while (ini.ReadHeader());

        // The file is trusted only when it lists exactly as many known options as it claims.
        if (parsed != expected)
            ok = false;
    }

    ini.Close();

    if (ok)
        ApplyChangedPerfOptions();

    return ok;
}

void SavePerfOptions(char const* fileName)
{
    // FUN_005b3ec0. GetUserDataPath's result is not tested.
    char userPath[MAX_PATH];
    GetUserDataPath(userPath);

    char iniPath[MAX_PATH];
    _makepath(iniPath, nullptr, userPath, fileName, nullptr);

    FILE* file = fopen(iniPath, "w");
    if (file == nullptr)
        return;

    // DAT_005e6dfc = 5.0f, pushed as a double.
    fprintf(file, "[PerfVersion]\nversion=%g\n", 5.0);
    fprintf(file, "SkipMachineWarnings=%s\n\n", g_SkipMachineWarnings ? "TRUE" : "FALSE");
    fprintf(file, "[PerfCount]\ncount=%g\n\n", (double)OPTION_COUNT);
    fprintf(file, "[PerfOptions]\n");
    for (unsigned index = 0; index < OPTION_COUNT; ++index)
    {
        // Retail writes only options it has applied at least once (+0x14 >= 0).
        if (g_Options[index].applied >= 0.f)
            fprintf(file, "%s = %.2f\n", g_Options[index].name,
                    (double)g_Options[index].applied);
    }
    // Always written, straight from the options object.
    fprintf(file, "\n[Display]\n");
    fprintf(file, "size= %d, %d\n", g_Display.m_Width, g_Display.m_Height);
    fprintf(file, "color_bpp= %d\n", g_Display.m_ColorBpp);
    fprintf(file, "depth_bpp= %d\n", g_Display.m_DepthBpp);
    fclose(file);
}
