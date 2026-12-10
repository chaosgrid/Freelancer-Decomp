// The perf option registry: the table of named float options, lookup by name and by IDS id, the
// loading and saving of PerfOptions.ini, and the application of changed values.
//
// The registry is described in PerfOptions.h.
//
// Retail: freelancer.exe, Client\PerfOptions.cpp.

#include "PerfOptions.h"
#include "GameFlow/Thorn/Script.h" // the skip_transition_scripts option's apply callback

#include "Space/Environment/CliAsteroid.h"
#include "Space/Environment/NebulaEffect.h"
#include "Common/CliArch.h"
#include "Common/Archetype.h"
#include "Common/INIReader.h"
#include "Common/NewCharDB.h"
#include "Common/RTCSlider.h"
#include "Common/CmnMisc.h"
#include "Common/Timing.h"
#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "Globals.h"
#include "RenderMgr.h"
#include "Space/HUD/HUDTarget.h"
#include "Space/PlayerBehavior.h"
#include "Common/Object.h"
#include "Common/IObjInspectImpl.h"
#include "Common/Mouse.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Render/IRenderPipeline.h"
#include "Render/Slots.h"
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

    // Seven floats read back through GetPerfOptionSlot(index).
    int const PERF_SLOT_COUNT = 7;
    float g_Slots[PERF_SLOT_COUNT] = {};

    bool g_SkipMachineWarnings = false;

    int   g_MaxSubmittedSounds = 0x20;
    bool  g_EnableTooltips = true;
    bool  g_EnableRollover = true;
    bool  g_Cockpit = false;
    bool  g_AutohideManeuverBar = false;
    bool  g_AdvancedGraphics = false;
    int   g_GeneralGraphics = -1;
    int   g_DefaultGraphics = 0;
    float g_SpaceDustDetail = 1.0f;
    float g_GenericEffectPerf = 1.0f;

    // ftol() truncates toward zero; retail relies on that everywhere below.
    int Ftol(float value)
    {
        return (int)value;
    }

    // ------------------------------------------------------------------
    // Apply callbacks, one function of the original each.
    // ------------------------------------------------------------------

    // Retail: 0x00428e00
    void ApplyAudioMusic(float value) { SetClientAudioMusicVolume(value); }
    // Retail: 0x00428e30
    void ApplyAudioAmbient(float value) { SetClientAudioAmbientVolume(value); }
    // Retail: 0x00428e60
    void ApplyAudioSfx(float value) { SetClientAudioSfxVolume(value); }
    // Retail: 0x00428e90
    void ApplyAudioInterface(float value) { SetClientAudioInterfaceVolume(value); }
    // Retail: 0x00428ec0
    void ApplyAudioVoice(float value) { SetClientAudioVoiceVolume(value); }

    // Retail: 0x005b6230
    void ApplySoundMaxDistScale(float value)
    {
        // Readers go through GetPerfOptionSlot(PERF_SLOT_SOUND_MAX_DIST_SCALE).
        g_Slots[PERF_SLOT_SOUND_MAX_DIST_SCALE] = value;
    }

    // Retail: 0x005b4bd0
    void ApplySoundLevelOfDetail(float value)
    {
        // floor(2 * (1 - v)) in double, as on the x87 stack.
        g_Slots[PERF_SLOT_SOUND_LEVEL_OF_DETAIL] = value;
        SetClientSoundLOD((int)floor(2.0 * (1.0 - (double)value)));
    }

    // Retail: 0x005b6240
    void ApplyUse3DSounds(float value)
    {
        g_Slots[PERF_SLOT_USE3D_SOUNDS] = value;
    }

    // Retail: 0x005b6250
    void ApplyDynamicCommHead(float value)
    {
        g_Slots[PERF_SLOT_DYNAMIC_COMM_HEAD] = value;
    }

    // Retail: 0x005b6260
    void ApplyDifficultyScale(float value)
    {
        g_Slots[PERF_SLOT_DIFFICULTY_SCALE] = value;
    }

    // Retail: 0x005b3870
    void ApplyMaxSubmittedSounds(float value)
    {
        // The product and sum stay on the x87 stack, so they are not rounded to float.
        g_MaxSubmittedSounds = (int)((double)value * 100.0 + 0.5);
    }

    // Retail: 0x005b37e0
    void ApplyEnableTooltips(float value) { g_EnableTooltips = value > 0.5f; }
    // Retail: 0x005b3800
    void ApplyEnableRollover(float value) { g_EnableRollover = value > 0.5f; }
    // Retail: 0x005b3820
    void ApplyCockpit(float value) { g_Cockpit = value > 0.5f; }

    // Retail: 0x005b3840
    void ApplyAutohideManeuverBar(float value)
    {
        g_AutohideManeuverBar = value > 0.5f;
    }

    // Retail: 0x005b3890
    void ApplyGeneralGraphics(float value) { g_GeneralGraphics = Ftol(value); }
    // Retail: 0x005b38a0
    void ApplyAdvancedGraphics(float value) { g_AdvancedGraphics = value != 0.f; }
    // Retail: 0x005b38c0
    void ApplyDefaultGraphics(float value) { g_DefaultGraphics = Ftol(value); }

    // Retail: 0x0054c3e0
    void ApplySpaceDustDetail(float value) { g_SpaceDustDetail = value; }
    // Subtracted from the double 1.0.
    // Retail: 0x004f7090
    void ApplyGenericEffectPerf(float value)
    {
        g_GenericEffectPerf = (float)(1.0 - (double)value);
    }
    // Retail: 0x00510bf0
    void ApplySunEffect(float value)
    {
        // 1.33333 is a double constant, not 4/3. The original stores the float and keeps the
        // unrounded q on the FPU for the loop.
        double q = (double)value * 1.33333;
        if (q > 1.0)
            q = 1.0;
        g_SunEffectQuality = (float)q;

        // Every star of GetStarSphereList: its sun body's LOD reduction becomes
        // ftol(max LOD * (1.0f - q) + 0.5f). No null tests.
        double const keep = 1.0 - q;
        StarSphereListNode* const sentinel = GetStarSphereList()->Sentinel;
        for (StarSphereListNode* node = sentinel->Next; node != sentinel; node = node->Next)
        {
            SunEffectBody* const body = node->Sphere->GetSunBody();
            body->SetLODReduction((int)((double)body->GetMaxLOD() * keep + 0.5));
        }
    }

    // The apply shared by AtmosphereMaterialConfig (record 1) and HUDAnimConfig (record 4).
    // Retail: 0x005b42a0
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

    // TurnSensitivity: the player's ship (HUDShipOfObjRw on GetPlayerObjRW, each step
    // null-tested), CEqObj::GetBehaviorInterface; a manager gets
    // IBehaviorManager::SetTurnSensitivity(value).
    // Retail: 0x004c70b0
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

    // Retail: 0x005b4700
    void ApplyUseEnvironmentMaps(float value)
    {
        // A non-zero device ability 8 keeps the raw value in PERF_SLOT_USE_ENVIRONMENT_MAPS,
        // every other path stores 0.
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

    // Retail: 0x005b4870
    void ApplyHighDetailTextures(float value)
    {
        // DALib::g_Pipeline is dereferenced without a null check here.
        unsigned long vidMem = 0;
        int lowVidMem = 0;
        IRenderPipeline* pipe = DALib::g_Pipeline;
        if (pipe->QueryDeviceAbility(3, &vidMem) >= 0)
            lowVidMem = ((vidMem & 0xfff00000) < 0x01100000) ? 1 : 0;

        // Each flag is "v > double constant".
        double const v = (double)value;
        int const highDetail = (v > 0.6 && lowVidMem == 0) ? 1 : 0;
        int const pipelineState4 = (v > 0.5) ? 1 : 0;
        unsigned long record0 = (v > 0.4) ? 1 : 0;
        unsigned long record2 = (v > 0.3) ? 1 : 0;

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

    // level_of_detail: the original option object carries, after the common head, an archetype
    // enumerator, a byte and a float, the last two written by the apply below. The port keeps
    // the three tail members as file statics.
    //
    // The enumerator: a record with a companion gets CliObjRecomputeLODPick(companion, 0); every
    // record returns true, so the walk never stops early.
    struct CFLevelOfDetailEnumerator : Archetype::CArchEnumeratorArchetype
    {
        // Retail: 0x005b4540
        bool Enumerate(Archetype::CRootArchetype* record) override
        {
            if (record->Companion != nullptr)
                Archetype::CliObjRecomputeLODPick(record->Companion, nullptr);
            return true;
        }
    };

    CFLevelOfDetailEnumerator g_LevelOfDetailEnumerator;
    bool g_LevelOfDetailLow = false;
    float g_LevelOfDetailScale = 0.f;

    // Retail: 0x005b4560
    void ApplyLevelOfDetail(float value)
    {
        // A NaN v is not low.
        bool const low = (double)value < 0.75;
        g_LevelOfDetailLow = low;

        // All on the x87 stack in double constants, then rounded once to float.
        double scale = 0.0;
        if (low)
            scale = (double)value * (4.0 / 3.0) * 0.5 + 0.5;
        else
            scale = ((double)value - 0.75) * 4.0 + 1.0;
        g_LevelOfDetailScale = (float)scale;

        Archetype::SetArchLODGlobals(low ? 1 : 0, g_LevelOfDetailScale);

        Archetype::EnumSimples(&g_LevelOfDetailEnumerator);
        Archetype::EnumShips(&g_LevelOfDetailEnumerator);
        Archetype::EnumEquipment(&g_LevelOfDetailEnumerator);
        Archetype::EnumSolars(&g_LevelOfDetailEnumerator);

        SolarSpheresApplyDetail(g_LevelOfDetailScale);
    }

    // ------------------------------------------------------------------
    // The registry. The original builds it from static initializers into a heap std::list,
    // one registration call per option object. The port holds the same rows in a fixed table,
    // in the original's list order -- the static-initializer order of the registrars. That
    // order drives ApplyChangedPerfOptions and SavePerfOptions. The [PerfCount] check compares
    // against the full original count of 36.
    // ------------------------------------------------------------------
    PerfOption g_Options[] = {
        { "mouse_speed",              0x5dd, 0, 0.f, -1.f, ApplyMouseSpeedOption },
        { "gamma_ramp",               0x534, 0, 0.f, -1.f, ApplyGammaRampOption },
        { "DitherControl",            0x67f, 0, 0.f, -1.f, ApplyDitherControlOption },
        { "MipFilterControlCallback", 0,     0, 0.f, -1.f, ApplyMipFilterControlOption },
        // TurnSensitivity / Nebula / SunEffect / Asteroids / star_sphere: the constructor leaves
        // the IDS name at 0 and passes the IDS to the registration, which stores it when
        // non-zero.
        { "TurnSensitivity",          0x614, 0, 0.f, -1.f, ApplyTurnSensitivity },
        { "generic_effect_perf",      0x5cb, 0, 0.f, -1.f, ApplyGenericEffectPerf },
        { "Nebula",                   0x57d, 0, 0.f, -1.f, NebulaApplyGlobalDetail },
        { "SunEffect",                0x5ca, 0, 0.f, -1.f, ApplySunEffect },
        { "Asteroids",                0x57c, 0, 0.f, -1.f, CliAsteroidApplyGlobalDetail },
        { "space_dust_detail",        0x57a, 0, 0.f, -1.f, ApplySpaceDustDetail },
        { "star_sphere",              0x57b, 0, 0.f, -1.f, StarSphereApplyDetail },
        { "AtmosphereMaterialConfig", 0x5c9, 0, 0.f, -1.f, ApplyAtmosphereMaterialConfig },
        { "HUDAnimConfig",            0x65e, 0, 0.f, -1.f, ApplyHUDAnimConfig },
        { "level_of_detail",          0x5d5, 0, 0.f, -1.f, ApplyLevelOfDetail },
        { "use_environment_maps",     0x657, 0, 0.f, -1.f, ApplyUseEnvironmentMaps },
        { "high_detail_textures",     0x658, 0, 0.f, -1.f, ApplyHighDetailTextures },
        { "sound_max_dist_scale",     0x77a, 0, 0.f, -1.f, ApplySoundMaxDistScale },
        { "sound_level_of_detail",    0x77b, 0, 0.f, -1.f, ApplySoundLevelOfDetail },
        { "USE_3D_SOUNDS",            0x77e, 0, 0.f, -1.f, ApplyUse3DSounds },
        { "audio_music",              0x539, 0, 0.f, -1.f, ApplyAudioMusic },
        { "audio_ambient",            0x584, 0, 0.f, -1.f, ApplyAudioAmbient },
        { "audio_sfx",                0x538, 0, 0.f, -1.f, ApplyAudioSfx },
        { "audio_interface",          0x583, 0, 0.f, -1.f, ApplyAudioInterface },
        { "audio_voice",              0x581, 0, 0.f, -1.f, ApplyAudioVoice },
        // The callback is COMMON.DLL's RtcSlider::SetSlider on the generic option class, whose
        // apply calls it with the value.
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

    // Hardware graphics score in [0.25, 1.0], through
    // IRenderPipeline::QueryDeviceAbility.
    //
    // Ability index 4 = HW T&L flag (DevCaps HWTRANSFORMANDLIGHT && DRAWPRIMITIVES2EX).
    // Ability index 3 = video memory bytes.
    // Timing::GetMachineSpeed thresholds are 1000 / 800 / 700 (retail units).
    // Retail: 0x004a92a0
    float ProbeMachineGraphicsLevel()
    {
        float gfxScore = 1.f;
        unsigned long abilityHwTnL = 0; // out of QueryDeviceAbility(4)
        unsigned long abilityVidMem = 0;

        IRenderPipeline* pipe = DALib::g_Pipeline;
        if (pipe != nullptr)
        {
            // The original always reaches the first Query with gfxScore already 1.0. Failure or a
            // non-zero HW-T&L flag jumps to the CPU-speed half with that 1.0 intact.
            abilityHwTnL = 0;
            Genresult const hr4 = pipe->QueryDeviceAbility(4, &abilityHwTnL);
            if (hr4 >= 0 && abilityHwTnL == 0)
            {
                // No HW T&L: drop to 0.75, then maybe 0.5 from VRAM.
                gfxScore = 0.75f;
                abilityVidMem = 0;
                Genresult const hr3 = pipe->QueryDeviceAbility(3, &abilityVidMem);
                if (hr3 >= 0)
                {
                    // (VidMem & 0xfff00000) < 0x01100000 → under ~17 MiB → 0.5
                    if ((abilityVidMem & 0xfff00000) < 0x01100000)
                        gfxScore = 0.5f;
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
            // No HW T&L → 0.6; else 0.75.
            if (abilityHwTnL == 0)
                cpuScore = 0.6f;
            else
                cpuScore = 0.75f;

            if (machineSpeed < 0x320) // < 800
            {
                if (machineSpeed < 0x2bc) // < 700
                    cpuScore = 0.25f;
                else
                    cpuScore = 0.6f;
            }
        }

        if (gfxScore < cpuScore)
            return gfxScore;
        return cpuScore;
    }

// Retail: 0x005b36b0
PerfOption* FindPerfOption(char const* name)
{
    // The first option whose name matches; name is not null-tested.
    for (unsigned index = 0; index < OPTION_COUNT; ++index)
    {
        if (strcmp(g_Options[index].Name, name) == 0)
            return &g_Options[index];
    }
    return nullptr;
}

// Retail: 0x005b3770
PerfOption* FindPerfOptionByIDs(int idsName)
{
    // The first option whose IDS name equals idsName. Zero is not special-cased: it finds the
    // first option registered without an IDS name.
    for (unsigned index = 0; index < OPTION_COUNT; ++index)
    {
        if (g_Options[index].IDsName == idsName)
            return &g_Options[index];
    }
    return nullptr;
}

// Retail: 0x005b3510
float GetPerfOptionSlot(int index)
{
    // No bounds check.
    return g_Slots[index];
}

// Retail: 0x005b40f0
void ApplyChangedPerfOptions()
{
    for (unsigned index = 0; index < OPTION_COUNT; ++index)
    {
        PerfOption& option = g_Options[index];
        if (option.Applied == option.Value)
            continue;
        option.Applied = option.Value;
        if (option.Apply != nullptr)
            option.Apply(option.Value);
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

// Retail: 0x005b3860
int GetMaxSubmittedSounds()
{
    return g_MaxSubmittedSounds;
}

float GetPerfSpaceDustDetail() { return g_SpaceDustDetail; }
float GetPerfGenericEffectPerf() { return g_GenericEffectPerf; }

// Retail: 0x005b38d0
bool LoadPerfOptions(char const* fileName, RenderMode* display)
{
    // GetUserDataPath's result is not tested.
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
                    option->Value = value;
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
                        display->Width = ini.GetValueInt(0);
                        display->Height = ini.GetValueInt(1);
                    }
                    else if (ini.IsValue("color_bpp"))
                        display->ColorBpp = ini.GetValueInt(0);
                    else if (ini.IsValue("depth_bpp"))
                        display->DepthBpp = ini.GetValueInt(0);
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

// Retail: 0x005b3ec0
void SavePerfOptions(char const* fileName)
{
    // GetUserDataPath's result is not tested.
    char userPath[MAX_PATH];
    GetUserDataPath(userPath);

    char iniPath[MAX_PATH];
    _makepath(iniPath, nullptr, userPath, fileName, nullptr);

    FILE* file = fopen(iniPath, "w");
    if (file == nullptr)
        return;

    // 5.0f, pushed as a double.
    fprintf(file, "[PerfVersion]\nversion=%g\n", 5.0);
    fprintf(file, "SkipMachineWarnings=%s\n\n", g_SkipMachineWarnings ? "TRUE" : "FALSE");
    fprintf(file, "[PerfCount]\ncount=%g\n\n", (double)OPTION_COUNT);
    fprintf(file, "[PerfOptions]\n");
    for (unsigned index = 0; index < OPTION_COUNT; ++index)
    {
        // Only options applied at least once (Applied >= 0) are written.
        if (g_Options[index].Applied >= 0.f)
            fprintf(file, "%s = %.2f\n", g_Options[index].Name,
                    (double)g_Options[index].Applied);
    }
    // Always written, straight from the options object.
    fprintf(file, "\n[Display]\n");
    fprintf(file, "size= %d, %d\n", g_Display.Width, g_Display.Height);
    fprintf(file, "color_bpp= %d\n", g_Display.ColorBpp);
    fprintf(file, "depth_bpp= %d\n", g_Display.DepthBpp);
    fclose(file);
}
