// Loader and lookup for the [m_EffectType] and effect LOD ini sections.
//
// EffectTypeIndexFromName / EffectTypeInfoByIndex serve the type table; EffectTypeLODBlend turns
// a distance into a fade amount from the LOD screen-size table. The tables are declared in
// effect_type_info.h.
//
// Retail: freelancer.exe, Client\Space\EffectTypes.cpp and Client\cmn\VisEffectArch.cpp.

#include "Space/Effects/effect_type_info.h"

#include "common_ini.h"
#include "common_misc.h" // ICamera
#include "dacom.h"
#include "Core/perf_options.h" // GetPerfGenericEffectPerf (DAT_006129c8)

#include <string.h>

namespace
{
    char const* const g_EffectLODININames[EFFECT_LOD_TYPE_COUNT] = {
        "none",
        "lod_type_trail",
        "lod_type_weapon",
        "lod_type_small",
        "lod_type_medium",
        "lod_type_large",
        "lod_type_small_distant",
    };

    // Names matched by [m_EffectType] lod_type= (table at .data:006131e8).
    char const* const g_EffectLODTypeNames[EFFECT_LOD_TYPE_COUNT] = {
        "EFT_LOD_NONE",
        "EFT_LOD_TRAIL",
        "EFT_LOD_WEAPON",
        "EFT_LOD_SMALL",
        "EFT_LOD_MEDIUM",
        "EFT_LOD_LARGE",
        "EFT_LOD_SMALL_DISTANT",
    };

}

// PTR_s_EFT_NONE_00612a68 .. PTR_s_EFT_NUMTYPES_006131c0: an initialised .data table (0x2f rows
// of 0x28 bytes), no run-time seeding; [m_EffectType] sections overlay it in place. The rows are
// the retail .data values.
EffectTypeInfo g_EffectTypeTable[EFFECT_TYPE_COUNT] = {
        {"EFT_NONE", 0.f, 0.f, 0, 10.f, 0, 0, {0, 0}, 15.f, 5.f, 100.f, 500.f},
        {"EFT_EXPLOSION_SMALL", 1.f, 0.5f, 3, 10.f, 0, 0, {0, 0}, 15.f, 5.f, 100.f, 500.f},
        {"EFT_EXPLOSION_MEDIUM", 1.f, 0.5f, 4, 50.f, 1, 1, {0, 0}, 15.f, 5.f, 100.f, 500.f},
        {"EFT_EXPLOSION_LARGE", 1.f, 0.5f, 5, 100.f, 1, 1, {0, 0}, 15.f, 5.f, 100.f, 500.f},
        {"EFT_EXPLOSION_DEBRIS", 0.f, 0.f, 3, 10.f, 0, 0, {0, 0}, 15.f, 5.f, 100.f, 500.f},
        {"EFT_EXPLOSION_SHIP", 1.f, 0.5f, 4, 50.f, 0, 0, {0, 0}, 15.f, 5.f, 100.f, 500.f},
        {"EFT_EXPLOSION_MISSILE", 0.f, 0.f, 6, 7.5f, 0, 0, {0, 0}, 15.f, 5.f, 100.f, 500.f},
        {"EFT_EXPLOSION_MINE", 0.f, 0.f, 6, 7.5f, 0, 0, {0, 0}, 15.f, 5.f, 100.f, 500.f},
        {"EFT_MUZZLE_FLASH", 0.f, 0.f, 6, 5.f, 0, 0, {0, 0}, 15.f, 5.f, 100.f, 500.f},
        {"EFT_MUZZLE_LARGE_FLASH", 1.f, 0.5f, 6, 7.5f, 0, 0, {0, 0}, 15.f, 5.f, 100.f, 500.f},
        {"EFT_MISSILE_DRIVE", 0.5f, 0.5f, 2, 100.f, 1, 0, {0, 0}, -1.f, 5.f, 100.f, 500.f},
        {"EFT_WEAPON_PROJ", 1.f, 0.5f, 2, 15.f, 1, 0, {0, 0}, -1.f, 5.f, 100.f, 500.f},
        {"EFT_WEAPON_LARGE_PROJ", 1.f, 0.5f, 5, 50.f, 1, 0, {0, 0}, -1.f, 5.f, 100.f, 500.f},
        {"EFT_WEAPON_IMPACT", 0.5f, 0.5f, 6, 7.5f, 0, 0, {0, 0}, 15.f, 5.f, 100.f, 500.f},
        {"EFT_WEAPON_LARGE_IMPACT", 1.f, 0.5f, 4, 20.f, 0, 0, {0, 0}, 15.f, 5.f, 100.f, 500.f},
        {"EFT_WEAPON_COUNTER_MEASURE", 1.f, 0.5f, 6, 7.5f, 0, 0, {0, 0}, 15.f, 5.f, 100.f, 500.f},
        {"EFT_WEAPON_MINE", 1.f, 0.5f, 4, 20.f, 0, 0, {0, 0}, 15.f, 5.f, 100.f, 500.f},
        {"EFT_DAMAGE_HULL", 0.5f, 0.5f, 6, 7.5f, 0, 0, {0, 0}, 15.f, 5.f, 100.f, 500.f},
        {"EFT_DAMAGE_LARGE_SHIELD", 1.f, 0.5f, 5, 100.f, 0, 0, {0, 0}, 15.f, 5.f, 100.f, 500.f},
        {"EFT_DAMAGE_SHIELD", 0.5f, 0.5f, 3, 5.f, 0, 0, {0, 0}, 15.f, 5.f, 100.f, 500.f},
        {"EFT_DAMAGE_CRUISE", 0.5f, 0.5f, 6, 7.5f, 0, 0, {0, 0}, 15.f, 5.f, 100.f, 500.f},
        {"EFT_DAMAGE_SMOKE", 0.5f, 0.5f, 4, 20.f, 1, 0, {0, 0}, -1.f, 5.f, 100.f, 500.f},
        {"EFT_DAMAGE_LARGE_SMOKE", 0.5f, 0.5f, 5, 20.f, 1, 0, {0, 0}, -1.f, 5.f, 100.f, 500.f},
        {"EFT_DEBRIS_TRAIL", 0.5f, 0.5f, 3, 5.f, 1, 0, {0, 0}, -1.f, 5.f, 100.f, 500.f},
        {"EFT_ENGINE_CONTRAIL", 0.f, 0.f, 3, 5.f, 1, 1, {0, 0}, -1.f, 5.f, 100.f, 500.f},
        {"EFT_ENGINE_TRAIL", 1.f, 0.5f, 1, 100.f, 1, 1, {0, 0}, -1.f, 5.f, 100.f, 500.f},
        {"EFT_ENGINE_LARGE_TRAIL", 1.f, 0.5f, 1, 100.f, 1, 1, {0, 0}, -1.f, 5.f, 500.f, 2000.f},
        {"EFT_ENGINE_FIRE", 0.5f, 0.5f, 6, 7.5f, 1, 0, {0, 0}, -1.f, 5.f, 100.f, 500.f},
        {"EFT_ENGINE_LARGE_FIRE", 0.5f, 0.5f, 6, 25.f, 1, 0, {0, 0}, -1.f, 5.f, 250.f, 1000.f},
        {"EFT_ENGINE_THRUSTER", 0.f, 0.f, 6, 7.5f, 1, 0, {0, 0}, -1.f, 5.f, 100.f, 500.f},
        {"EFT_EQUIP_CLOAK", 1.f, 0.5f, 3, 5.f, 0, 0, {0, 0}, -1.f, 5.f, 100.f, 500.f},
        {"EFT_EQUIP_LARGE_CLOAK", 1.f, 0.5f, 4, 100.f, 0, 0, {0, 0}, -1.f, 5.f, 500.f, 1500.f},
        {"EFT_EQUIP_ATTACHED", 1.f, 0.5f, 5, 100.f, 1, 0, {0, 0}, -1.f, 5.f, 100.f, 500.f},
        {"EFT_EQUIP_ATTACHED_LARGE", 1.f, 0.5f, 5, 500.f, 1, 0, {0, 0}, -1.f, 5.f, 1000.f, 5000.f},
        {"EFT_EQUIP_ATTACHED_INSANELY_LARGE", 1.f, 0.5f, 5, 500.f, 1, 0, {0, 0}, -1.f, 5.f, 1000.f, 5000.f},
        {"EFT_MISC_DUST", 0.5f, 0.5f, 0, 500.f, 1, 1, {0, 0}, -1.f, 5.f, 100.f, 500.f},
        {"EFT_MOTION_DUST", 1.f, 1.f, 0, 500.f, 1, 1, {0, 0}, -1.f, 5.f, 100.f, 500.f},
        {"EFT_JUMP_EFFECTS", 1.f, 0.5f, 0, 0.f, 1, 1, {0, 0}, -1.f, 5.f, 100.f, 500.f},
        {"EFT_JUMP_GATE_EFFECTS", 1.f, 0.5f, 0, 0.f, 1, 1, {0, 0}, -1.f, 5.f, 1000.f, 2500.f},
        {"EFT_LANE_ACTIVE", 0.5f, 0.5f, 0, 50.f, 1, 0, {0, 0}, -1.f, 5.f, 100.f, 500.f},
        {"EFT_LANE_TUBE", 1.f, 0.5f, 0, 50.f, 1, 0, {0, 0}, -1.f, 5.f, 100.f, 500.f},
        {"EFT_LANE_SHIP", 0.5f, 0.5f, 4, 50.f, 0, 0, {0, 0}, 15.f, 5.f, 100.f, 500.f},
        {"EFT_LANE_SHIP_TRAVEL", 0.5f, 0.5f, 4, 50.f, 1, 0, {0, 0}, -1.f, 5.f, 100.f, 500.f},
        {"EFT_CUSTOM_EFFECTS", 0.f, 0.f, 5, -1.f, 0, 0, {0, 0}, 15.f, 5.f, 100.f, 500.f},
        {"EFT_CODE_PROJ_EFFECT", 1.f, 0.5f, 2, 15.f, 1, 0, {0, 0}, -1.f, 5.f, 100.f, 500.f},
        {"EFT_TRACTORBEAM", 1.f, 1.f, 0, -1.f, 1, 1, {0, 0}, -1.f, 5.f, 100.f, 500.f},
        {"EFT_FLASHLIGHT", 1.f, 1.f, 0, -1.f, 1, 0, {0, 0}, -1.f, 5.f, 100.f, 500.f},
    };

// DAT_00667d90, seeded to -1.0f by the static initializer LAB_0042dac0.
EffectLODSizes g_EffectLODTable[EFFECT_LOD_TABLE_ROWS] = {
    {-1.0f, -1.0f, -1.0f}, {-1.0f, -1.0f, -1.0f}, {-1.0f, -1.0f, -1.0f}, {-1.0f, -1.0f, -1.0f},
    {-1.0f, -1.0f, -1.0f}, {-1.0f, -1.0f, -1.0f}, {-1.0f, -1.0f, -1.0f}, {-1.0f, -1.0f, -1.0f},
};

int EffectTypeIndexFromName(char const* nickname)
{
    // FUN_004fd500: 0x2f when nothing matched. No null test on either string.
    int index = 0;
    for (index = 0; index < EFFECT_TYPE_COUNT; ++index)
    {
        if (strcmp(g_EffectTypeTable[index].nickname, nickname) == 0)
            break;
    }
    return index;
}

EffectTypeInfo* EffectTypeInfoByIndex(int index)
{
    // FUN_004fd560: no range test.
    return &g_EffectTypeTable[index];
}

bool EffectTypeWithinPerf(int index)
{
    // FUN_004fd570: the row's Priority (no range test) against the perf level DAT_006129c8;
    // true when perf is below or equal, never when unordered.
    float const perf = GetPerfGenericEffectPerf();
    float const priority = g_EffectTypeTable[index].priority;
    return perf < priority || perf == priority;
}

bool LoadEffectTypeSection(INIReader* reader)
{
    // FUN_004fd5a0. An unknown nickname keeps the previous row instead of clearing it. No null
    // test on Reader.
    static char const* const SOURCE_FILE = "E:\\FL\\Scratch\\Source\\Client\\Space\\EffectTypes.cpp";

    EffectTypeInfo* current = nullptr;
    bool haveValue = reader->ReadValue();
    while (haveValue)
    {
        if (reader->IsValue("nickname"))
        {
            // FUN_004fd500 inlined.
            char const* nick = reader->GetValueString();
            int index = EffectTypeIndexFromName(nick);
            if (index >= EFFECT_TYPE_COUNT)
            {
                g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", SOURCE_FILE, 0x4c,
                      "EffectTypes: unknown type");
                reader->LogLink("EffectTypes");
            }
            else
            {
                current = &g_EffectTypeTable[index];
            }
        }
        else if (current != nullptr)
        {
            if (reader->IsValue("priority"))
                current->priority = reader->GetValueFloat(0);
            else if (reader->IsValue("generic_priority"))
                current->genericPriority = reader->GetValueFloat(0);
            else if (reader->IsValue("lod_type"))
            {
                // get_value_string() is re-read every pass.
                int lod = 1;
                for (lod = 1; lod < EFFECT_LOD_TYPE_COUNT; ++lod)
                {
                    if (_stricmp(reader->GetValueString(), g_EffectLODTypeNames[lod]) == 0)
                    {
                        current->lodType = lod;
                        break;
                    }
                }
            }
            else if (reader->IsValue("radius"))
            {
                // Only a strictly negative value is reported and replaced with 1.0; NaN is
                // stored as read.
                float radius = reader->GetValueFloat(0);
                if (radius < 0.0f)
                {
                    g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: effect type (%s) has negative radius",
                          SOURCE_FILE, 0x7c, current->nickname);
                    radius = 1.0f;
                }
                current->radius = radius;
            }
            else if (reader->IsValue("visibility"))
            {
                char const* value = reader->GetValueString();
                current->visibilityOffscreen =
                    (unsigned char)(_stricmp(value, "EXIST_OFFSCREEN") == 0 ? 1 : 0);
            }
            else if (reader->IsValue("update"))
            {
                char const* value = reader->GetValueString();
                current->updateOffscreen =
                    (unsigned char)(_stricmp(value, "UPDATE_OFFSCREEN") == 0 ? 1 : 0);
            }
            else if (reader->IsValue("run_time"))
                current->runTime = reader->GetValueFloat(0);
            else if (reader->IsValue("fps"))
                current->fps = reader->GetValueFloat(0);
            else if (reader->IsValue("pbubble"))
            {
                // Warns only when far is strictly below near.
                current->pbubbleNear = reader->GetValueFloat(0);
                current->pbubbleFar = reader->GetValueFloat(1);
                if (current->pbubbleFar < current->pbubbleNear)
                {
                    g_Fdump(FDUMP_WARNING, "%s(%d) : WARNING:General:%s", SOURCE_FILE, 0xc1,
                          "pbubble ranges backwards");
                    reader->LogLink("EffectTypes");
                }
            }
            else
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: EffectType (%s) has unknown parameter (%s)",
                      SOURCE_FILE, 0xc7, current->nickname, reader->GetFileName());
            }
        }
        haveValue = reader->ReadValue();
    }
    return current != nullptr;
}

bool LoadEffectLODSection(INIReader* reader)
{
    // FUN_0042dae0. The table's -1.0 defaults are the static initializer's (see above).
    bool haveValue = reader->ReadValue();
    if (!haveValue || !reader->IsValue("type"))
        return false;

    char const* typeName = reader->GetValueString();
    unsigned lod = 1;
    for (lod = 1; lod < (unsigned)EFFECT_LOD_TYPE_COUNT; ++lod)
    {
        if (_stricmp(typeName, g_EffectLODININames[lod]) == 0)
            break;
    }
    if (lod >= (unsigned)EFFECT_LOD_TYPE_COUNT)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: invalid LOD type (%s)",
              "E:\\FL\\Scratch\\Source\\Client\\cmn\\VisEffectArch.cpp", 0x69, typeName);
        reader->LogLink("");
        return false;
    }

    EffectLODSizes* row = &g_EffectLODTable[lod];
    haveValue = reader->ReadValue();
    if (!haveValue)
        return true;
    do
    {
        if (reader->IsValue("max_lod_screen_size"))
            row->m_MaxLODScreenSize = reader->GetValueFloat(0);
        else if (reader->IsValue("min_lod_screen_size"))
            row->m_MinLODScreenSize = reader->GetValueFloat(0);
        else if (reader->IsValue("min_screen_size"))
            row->m_MinScreenSize = reader->GetValueFloat(0);
        haveValue = reader->ReadValue();
    } while (haveValue);
    return true;
}

bool EffectLODSizes::RowBlend(ICamera* cam, float distance, float radius, float* outBlend) const
{
    // FUN_0042da00. Only a distance strictly below the double 1e-5 gives 1.0 straight away.
    if ((double)distance < 1e-05)
    {
        *outBlend = 1.0f;
        return true;
    }

    // Slot +0x2c first (rounded to float), then slot +0x20 times it; the rest unrounded.
    float const xScale = (float)cam->GetXScaleOverNear();
    double const zNear = cam->GetZNear();
    double const screenSize =
        ((double)radius / distance) * (zNear * (double)xScale);

    // At or below min_screen_size (or NaN) the effect is not drawn.
    if (!(screenSize > m_MinScreenSize))
    {
        *outBlend = 0.0f;
        return false;
    }

    // Clamped to [0, 1].
    double blend = (screenSize - m_MinLODScreenSize) /
                   ((double)m_MaxLODScreenSize - m_MinLODScreenSize);
    if (blend > 1.0)
    {
        *outBlend = 1.0f;
        return true;
    }
    if (blend < 0.0)
        blend = 0.0;
    *outBlend = (float)blend;
    return true;
}

bool EffectTypeLODBlend(int typeIndex, ICamera* cam, float distance, float* outBlend)
{
    // FUN_0042dcd0. Retail's own null test; lod_type must be 1..6 (signed).
    EffectTypeInfo const* const info = EffectTypeInfoByIndex(typeIndex);
    if (info != nullptr && info->lodType > 0 && info->lodType < EFFECT_LOD_TYPE_COUNT)
        return g_EffectLODTable[info->lodType].RowBlend(cam, distance, info->radius,
                                                        outBlend);
    *outBlend = 1.0f;
    return true;
}
