// The perf options: named float knobs that the client registers, saves to PerfOptions.ini in the
// user data folder and applies through per-option callbacks.
//
// Retail keeps them in a process-wide registry filled from static initializers. The shared
// slots (PerfSlot) are the values other code reads, such as the maximum submitted sounds.
//
// Retail: freelancer.exe, Client\PerfOptions.cpp.

#pragma once

// Entry points:
//
//   FUN_005b3520  register            FUN_005b36b0  find by name
//   FUN_005b3770  find by IDS id      FUN_005b3510  read one of the 7 shared float slots
//   FUN_005b38d0  load + apply        FUN_005b3ec0  save
//   FUN_005b40f0  apply everything changed since the last apply
//   FUN_005b4050  clear the registry  FUN_005b3860  max_submitted_sounds accessor
//
// Call order in retail InitializeEngine (FUN_005b1300):
//   LoadPerfOptions("PerfOptions.ini", &display)
//   if (!ok) { FUN_004a9380(); ApplyChangedPerfOptions(); }
//   SavePerfOptions("PerfOptions.ini")

struct PerfDisplaySettings
{
    int width;      // retail display struct +0x08
    int height;     // +0x0c
    int colorBpp;   // +0x10
    int depthBpp;   // +0x14
};

// Retail option record is 0x1c bytes: vtable, name, IDS name, IDS info, value, applied,
// callback. The port drops the vtable: retail's generic class (vtable 005d6d50) forwards
// slot 1 to the +0x18 cdecl callback, and every other option's slot 1 is that option's own
// apply body, so one function pointer covers both. Slot 0 is a no-op for every option in
// the PE, so the "value parsed" hook is dropped too. See docs/deviations.md, PerfOptions.
struct PerfOption
{
    char const* name;           // +0x04
    int         idsName;        // +0x08
    int         idsInfo;        // +0x0c
    float       value;          // +0x10  last parsed / assigned
    float       applied;        // +0x14  last applied; -1 means "never" (retail 0xbf800000)
    void        (*apply)(float);
};

// FUN_005b36b0 / FUN_005b3770 — exact name match, as in retail (byte compare, not _stricmp).
PerfOption* FindPerfOption(char const* name);
PerfOption* FindPerfOptionByIDs(int idsName);

// The indices of the shared floats GetPerfOptionSlot answers; each is written by the apply
// function of the option it is named after.
enum PerfSlot
{
    PERF_SLOT_USE_ENVIRONMENT_MAPS = 0,   // LAB_005b4700
    PERF_SLOT_HIGH_DETAIL_TEXTURES = 1,   // LAB_005b4870
    PERF_SLOT_SOUND_MAX_DIST_SCALE = 2,    // LAB_005b6230
    PERF_SLOT_SOUND_LEVEL_OF_DETAIL = 3,   // LAB_005b4bd0
    PERF_SLOT_USE3D_SOUNDS = 4,          // LAB_005b6240
    PERF_SLOT_DYNAMIC_COMM_HEAD = 5,      // LAB_005b6250
    PERF_SLOT_DIFFICULTY_SCALE = 6       // LAB_005b6260
};

// FUN_005b3510 — the seven shared floats at DAT_0067ed10 that some applies write into.
float GetPerfOptionSlot(int index);

// FUN_005b40f0 — apply every option whose Value drifted from Applied.
void ApplyChangedPerfOptions();

// FUN_005b38d0 / FUN_005b3ec0. FileName is a bare name; both prepend GetUserDataPath().
// Save takes only the name and always writes [Display] from the options object g_Display
// (+0x08..+0x14).
bool LoadPerfOptions(char const* fileName, PerfDisplaySettings* display);
void SavePerfOptions(char const* fileName);

// The first-run seed FUN_004a9380 is CNNPreferences::SeedGraphicsDefaults (nn_preferences.h):
// optlist walk on a bare NN_Preferences, this probe, then FUN_004b0370's row cascade. The
// optlist walk stores Default * 0.01 as each matching option's value (FUN_004afd80); the
// cascade overwrites that in the same call through the Options screen's own setters (toggle
// default > 0.999 is on, the difficulty row is Default * 0.5, a slider is Default * 0.01), so
// nothing reads the seed (rows 0x534 and 0x657 on a device without the matching ability keep
// it, which is right for the stock data). First-run values: cockpit 1.0,
// skip_transition_scripts 1.0, DIFFICULTY_SCALE 1.0.
// FUN_004a92a0 -- the machine's graphics score in {0.25, 0.5, 0.6, 0.75, 1.0}.
float ProbeMachineGraphicsLevel();

bool GetSkipMachineWarnings();
void SetSkipMachineWarnings(bool skip);

// FUN_005b3860 (DAT_00615c6c) — the mixer's voice budget; 32 until a value is applied (the first
// run applies the probe level times 100 through the graphics preset).
int GetMaxSubmittedSounds();

// Simple globals the option callbacks write.
float GetPerfSpaceDustDetail();         // DAT_00614080
float GetPerfGenericEffectPerf();       // DAT_006129c8
