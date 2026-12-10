// The perf options: named float knobs that the client registers, saves to PerfOptions.ini in the
// user data folder and applies through per-option callbacks.
//
// Retail keeps them in a process-wide registry filled from static initializers. The shared
// slots (PerfSlot) are the values other code reads, such as the maximum submitted sounds.
//
// Retail: freelancer.exe, Client\PerfOptions.cpp.

#pragma once

// Call order in InitializeEngine:
//   LoadPerfOptions("PerfOptions.ini", &display)
//   if (!ok) { CNNPreferences::SeedGraphicsDefaults(); ApplyChangedPerfOptions(); }
//   SavePerfOptions("PerfOptions.ini")

struct RenderMode;

// The original option record holds a vtable, name, IDS name, IDS info, value, applied value and
// callback. Here the vtable is dropped: the original's generic option class forwards its apply
// function to the callback, and every other option's apply function is that option's own apply
// body, so one function pointer covers both. The "value parsed" function is a no-op for every
// option, so that hook is dropped too. See docs/deviations.md, PerfOptions.
struct PerfOption
{
    char const* Name;
    int         IDsName;
    int         IDsInfo;
    float       Value;          // last parsed / assigned
    float       Applied;        // last applied; -1 means "never"
    void        (*Apply)(float);
};

// Exact name match, as in the original (byte compare, not _stricmp).
PerfOption* FindPerfOption(char const* name);
PerfOption* FindPerfOptionByIDs(int idsName);

// The indices of the shared floats GetPerfOptionSlot answers; each is written by the apply
// function of the option it is named after.
enum PerfSlot
{
    PERF_SLOT_USE_ENVIRONMENT_MAPS = 0,
    PERF_SLOT_HIGH_DETAIL_TEXTURES = 1,
    PERF_SLOT_SOUND_MAX_DIST_SCALE = 2,
    PERF_SLOT_SOUND_LEVEL_OF_DETAIL = 3,
    PERF_SLOT_USE3D_SOUNDS = 4,
    PERF_SLOT_DYNAMIC_COMM_HEAD = 5,
    PERF_SLOT_DIFFICULTY_SCALE = 6
};

// The seven shared floats that some applies write into.
float GetPerfOptionSlot(int index);

// Apply every option whose Value drifted from Applied.
void ApplyChangedPerfOptions();

// fileName is a bare name; both prepend GetUserDataPath().
// Load reads [Display] size, color_bpp and depth_bpp into the mode. Save takes only the name and
// always writes [Display] from the options object g_Display.
bool LoadPerfOptions(char const* fileName, RenderMode* display);
void SavePerfOptions(char const* fileName);

// The first-run seed is CNNPreferences::SeedGraphicsDefaults (NNPreferences.h): optlist walk
// on a bare CNNPreferences, this probe, then CNNPreferences::ApplyPercent's row cascade. The
// optlist walk stores Default * 0.01 as each matching option's value (PrefOption::ParseLine);
// the cascade overwrites that in the same call through the Options screen's own setters (toggle
// default > 0.999 is on, the difficulty row is Default * 0.5, a slider is Default * 0.01), so
// nothing reads the seed (rows 0x534 and 0x657 on a device without the matching ability keep
// it, which is right for the stock data). First-run values: cockpit 1.0,
// skip_transition_scripts 1.0, DIFFICULTY_SCALE 1.0.
// The machine's graphics score in {0.25, 0.5, 0.6, 0.75, 1.0}.
float ProbeMachineGraphicsLevel();

bool GetSkipMachineWarnings();
void SetSkipMachineWarnings(bool skip);

// The mixer's voice budget; 32 until a value is applied (the first
// run applies the probe level times 100 through the graphics preset).
int GetMaxSubmittedSounds();

// Simple globals the option callbacks write.
float GetPerfSpaceDustDetail();
float GetPerfGenericEffectPerf();
