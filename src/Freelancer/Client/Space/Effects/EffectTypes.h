// The effect type table (EffectType and the [EffectType] rows) and the effect LOD screen-size
// table.
//
// The type rows are an initialised table that [EffectType] sections overlay; the LOD table
// starts at -1 and [EffectLOD] sections fill it.
//
// Retail: freelancer.exe, Client\Space\EffectTypes.cpp.

#pragma once

// The [EffectType] rows, in the order of g_EffectTypeTable; the names are the original's
// strings.
enum EffectType
{
    EFT_NONE = 0x0,
    EFT_EXPLOSION_SMALL = 0x1,
    EFT_EXPLOSION_MEDIUM = 0x2,
    EFT_EXPLOSION_LARGE = 0x3,
    EFT_EXPLOSION_DEBRIS = 0x4,
    EFT_EXPLOSION_SHIP = 0x5,
    EFT_EXPLOSION_MISSILE = 0x6,
    EFT_EXPLOSION_MINE = 0x7,
    EFT_MUZZLE_FLASH = 0x8,
    EFT_MUZZLE_LARGE_FLASH = 0x9,
    EFT_MISSILE_DRIVE = 0xa,
    EFT_WEAPON_PROJ = 0xb,
    EFT_WEAPON_LARGE_PROJ = 0xc,
    EFT_WEAPON_IMPACT = 0xd,
    EFT_WEAPON_LARGE_IMPACT = 0xe,
    EFT_WEAPON_COUNTER_MEASURE = 0xf,
    EFT_WEAPON_MINE = 0x10,
    EFT_DAMAGE_HULL = 0x11,
    EFT_DAMAGE_LARGE_SHIELD = 0x12,
    EFT_DAMAGE_SHIELD = 0x13,
    EFT_DAMAGE_CRUISE = 0x14,
    EFT_DAMAGE_SMOKE = 0x15,
    EFT_DAMAGE_LARGE_SMOKE = 0x16,
    EFT_DEBRIS_TRAIL = 0x17,
    EFT_ENGINE_CONTRAIL = 0x18,
    EFT_ENGINE_TRAIL = 0x19,
    EFT_ENGINE_LARGE_TRAIL = 0x1a,
    EFT_ENGINE_FIRE = 0x1b,
    EFT_ENGINE_LARGE_FIRE = 0x1c,
    EFT_ENGINE_THRUSTER = 0x1d,
    EFT_EQUIP_CLOAK = 0x1e,
    EFT_EQUIP_LARGE_CLOAK = 0x1f,
    EFT_EQUIP_ATTACHED = 0x20,
    EFT_EQUIP_ATTACHED_LARGE = 0x21,
    EFT_EQUIP_ATTACHED_INSANELY_LARGE = 0x22,
    EFT_MISC_DUST = 0x23,
    EFT_MOTION_DUST = 0x24,
    EFT_JUMP_EFFECTS = 0x25,
    EFT_JUMP_GATE_EFFECTS = 0x26,
    EFT_LANE_ACTIVE = 0x27,
    EFT_LANE_TUBE = 0x28,
    EFT_LANE_SHIP = 0x29,
    EFT_LANE_SHIP_TRAVEL = 0x2a,
    EFT_CUSTOM_EFFECTS = 0x2b,
    EFT_CODE_PROJ_EFFECT = 0x2c,
    EFT_TRACTORBEAM = 0x2d,
    EFT_FLASHLIGHT = 0x2e,
    EFT_NUMTYPES = 0x2f,
};

constexpr int EFFECT_TYPE_COUNT = EFT_NUMTYPES; // EFT_NONE..EFT_FLASHLIGHT; EFT_NUMTYPES = unknown
constexpr int EFFECT_LOD_TYPE_COUNT = 7; // 0=none .. 6=small_distant (names LoadEffectLODSection matches)
// The LOD table holds 8 rows, all starting at (-1, -1, -1); only rows 1..6 are ever filled by
// LoadEffectLODSection.
constexpr int EFFECT_LOD_TABLE_ROWS = 8;

struct EffectTypeInfo
{
    char const* Nickname;     // "EFT_*"
    float Priority;
    float GenericPriority;
    int LODType;              // index into EFT_LOD_* / EffectLOD row
    float Radius;
    unsigned char VisibilityOffscreen; // EXIST_OFFSCREEN
    unsigned char UpdateOffscreen;     // UPDATE_OFFSCREEN
    float RunTime;            // <0 → EffectArch flags bit0
    float Fps;
    float PbubbleNear;
    float PbubbleFar;
};

struct ICamera;

// One EffectLOD row: max_lod_screen_size / min_lod_screen_size / min_screen_size.
struct EffectLODSizes
{
    float MaxLODScreenSize;
    float MinLODScreenSize;
    float MinScreenSize;

    // Screen size = radius / distance * ZNear * XScaleOverNear; at or below min_screen_size
    // -> *outBlend = 0, false; else the blend (size - min_lod) / (max_lod - min_lod) clamped to
    // [0, 1], true. A distance below 1e-5 (a double) gives 1.0 without asking the camera.
    bool RowBlend(ICamera* cam, float distance, float radius, float* outBlend) const;
};

extern EffectTypeInfo g_EffectTypeTable[EFFECT_TYPE_COUNT];
extern EffectLODSizes g_EffectLODTable[EFFECT_LOD_TABLE_ROWS];

// Name → index; returns EFFECT_TYPE_COUNT if unknown.
int EffectTypeIndexFromName(char const* nickname);

// Index → row, no range test. It never returns null; the null tests at its call sites are the
// original's.
EffectTypeInfo* EffectTypeInfoByIndex(int index);

// The perf level is at or below the type's Priority. No range test on index, as in the
// original. Caller: the splash-hit one-shot.
bool EffectTypeWithinPerf(int index);

// Parse one [EffectType] section into g_EffectTypeTable.
bool LoadEffectTypeSection(class INIReader* reader);

// Parse one [EffectLOD] section into g_EffectLODTable.
bool LoadEffectLODSection(class INIReader* reader);

// The type's lod_type 1..6 selects the g_EffectLODTable row for RowBlend with the type's
// radius; any other type (or no row) gives *outBlend = 1.0, true. Caller: the particle
// visibility test under ALCHEMY_LOD.
bool EffectTypeLODBlend(int typeIndex, ICamera* cam, float distance, float* outBlend);

