// The global display and debug option table of the client: about 138 call sites in the
// in-flight game read it as a guard ("[EFFECTS] and PARTICLES are on, so draw them").
//
// The table is filled once at start-up and never changed afterwards. The accessor is
// GetGameOption; GameOption names the indices, and the defaults are in game_options.cpp.
//
// Retail: freelancer.exe, the option table.

#pragma once

// The fill loop is at 0x005621c0 (inside FUN_005621a0).

//   * `FUN_005792b0(Index)` is `if (Index < 0x46) return Values[Index]; return 0;` over a
//     70-entry int array at .data 0x00679be8, +0x28 in the options object at 0x00679bc0 (so the
//     writer never names 0x00679be8 directly).
//
//   * The writer is the first loop of `FUN_005621a0` (the options-object init WinMain calls
//     before RegisterClassA):
//         for (Off = 0; Off < 0x470; Off += 0x10)
//             This[*(int*)(0x006143b8 + Off) + 10] = *(int*)(0x006143c0 + Off);
//     It scatters 0x470 / 0x10 = 71 descriptors into the 70 slots.
//
//   * Each descriptor is 16 bytes: {int Index; char const* Name; int Default; int bSelectable}.
//     The names are the in-game debug options menu: category headers in brackets and the
//     toggles under them.
//
// Nothing else in retail ever writes these values: the menu that would have edited them was
// stripped from the shipped build, so every option keeps its default for the life of the
// process. See docs/re/freelancer.md. The port's `option = <name>, <value>` lines of
// freelancer.ini [Developer] overwrite values right after the scatter (developer_switches.h).

// The option indices, in the numeric order the array is indexed by. The bracketed entries are
// the menu's category headers; retail queries those exactly like the toggles under them, and
// several guards test a header AND a toggle together (`[EFFECTS] && SUN && SUN_EFFECTS`).
enum GameOption
{
    GAME_OPT_OUTLINES_GROUP           = 0x00,     // "[OUTLINES]"
    GAME_OPT_PHYS_WIRES               = 0x01,     // "PHYS WIRES"
    GAME_OPT_PHYS_SPHERES             = 0x02,     // "PHYS SPHERES"
    GAME_OPT_SHIELDS                 = 0x03,     // "SHIELDS"
    GAME_OPT_PHANTOMS                = 0x04,     // "PHANTOMS"
    GAME_OPT_HOTSPOTS                = 0x05,     // "HOTSPOTS"

    GAME_OPT_INTERFACE_GROUP          = 0x06,     // "[INTERFACE]"
    GAME_OPT_BUTTONS                 = 0x07,     // "BUTTONS"
    GAME_OPT_TEXT                    = 0x08,     // "TEXT"
    GAME_OPT_NEURONET                = 0x09,     // "NEURONET"
    GAME_OPT_HUD                     = 0x0a,     // "HUD"
    GAME_OPT_SHIP_WIRES               = 0x0b,     // "SHIP WIRES"
    GAME_OPT_TARGET_WINDOW_LOCK        = 0x0c,     // "TARGET WINDOW LOCK"
    GAME_OPT_AUTO_OPEN_TARGET_WINDOW    = 0x0d,     // "AUTO OPEN TARGET WINDOW"
    GAME_OPT_DRAW_MOUSE               = 0x0e,     // "DRAW MOUSE"
    GAME_OPT_DISPLAY_SHIP_IDS          = 0x0f,     // "DISPLAY SHIP IDS"
    GAME_OPT_DISPLAY_INTERFACE_TIMING  = 0x10,     // "DISPLAY INTERFACE TIMING"
    GAME_OPT_DISPLAY_PLAYER_STATS      = 0x11,     // "DISPLAY PLAYER STATS"
    GAME_OPT_SWITCH_TARGET_CLEARS_MAN   = 0x12,     // "SWITCHING TARGETS CLEARS MANEUVER"
    GAME_OPT_DRAW_TEXT_CONTROLS        = 0x13,     // "DRAW TEXT CONTROLS"
    GAME_OPT_DRAW_BUTTON_CONTROLS      = 0x14,     // "DRAW BUTTON CONTROLS"
    GAME_OPT_DRAW_STATIC_CONTROLS      = 0x15,     // "DRAW STATIC CONTROLS"
    GAME_OPT_DRAW_SCROLL_BAR_CONTROLS   = 0x16,     // "DRAW SCROLL BAR CONTROLS"
    GAME_OPT_INVERSE_MOUSE            = 0x17,     // "INVERSE MOUSE"
    GAME_OPT_LIGHTING                = 0x18,     // "LIGHTING"

    GAME_OPT_BACKGROUND_GROUP         = 0x19,     // "[BACKGROUND]"
    GAME_OPT_STARS                   = 0x1a,     // "STARS"

    GAME_OPT_OBJECTS_GROUP            = 0x1b,     // "[OBJECTS]"
    GAME_OPT_CHARACTERS              = 0x1c,     // "CHARACTERS"
    GAME_OPT_SHIPS                   = 0x1d,     // "SHIPS"
    GAME_OPT_PROJECTILES             = 0x1e,     // "PROJECTILES"
    GAME_OPT_DEBRIS                  = 0x1f,     // "DEBRIS"
    GAME_OPT_SOLAR                   = 0x20,     // "SOLAR"
    GAME_OPT_ASTEROIDS               = 0x21,     // "ASTEROIDS"
    GAME_OPT_DYN_ASTEROIDS            = 0x22,     // "DYN_ASTEROIDS"
    GAME_OPT_PLANETS                 = 0x23,     // "PLANETS"
    GAME_OPT_SUN                     = 0x24,     // "SUN"

    GAME_OPT_EFFECTS_GROUP            = 0x25,     // "[EFFECTS]"
    GAME_OPT_PARTICLES               = 0x26,     // "PARTICLES"
    GAME_OPT_NEBULA                  = 0x27,     // "NEBULA"
    GAME_OPT_SUN_EFFECTS              = 0x28,     // "SUN_EFFECTS"
    GAME_OPT_FLASHLIGHTS             = 0x29,     // "FLASHLIGHTS"
    GAME_OPT_TRADE_LANES              = 0x2a,     // "TRADE_LANES"
    GAME_OPT_SHADOWS                 = 0x2b,     // "SHADOWS"
    GAME_OPT_ASTEROID_EXT             = 0x2c,     // "ASTEROID_EXT"

    GAME_OPT_AUDIO_GROUP              = 0x2d,     // "[AUDIO]"
    GAME_OPT_VOL_MUSIC                = 0x2e,     // "VOL_MUSIC"
    GAME_OPT_VOL_VOICE                = 0x2f,     // "VOL_VOICE"
    GAME_OPT_VOL_SFX                  = 0x30,     // "VOL_SFX"
    GAME_OPT_VOL_INTERFACE            = 0x31,     // "VOL_INTERFACE"
    GAME_OPT_VOL_AMBIENCE             = 0x32,     // "VOL_AMBIENCE"
    GAME_OPT_VOICE_PROFILE_OFFSET      = 0x33,     // "VOICE PROFILE OFFSET"
    GAME_OPT_PITCH_BEND_SOUNDS         = 0x34,     // "PITCH_BEND_SOUNDS"

    GAME_OPT_PLAYER_GROUP             = 0x35,     // "[PLAYER]"
    GAME_OPT_AUTO_AIM                 = 0x36,     // "AUTO_AIM"
    GAME_OPT_DISABLE_COLLIDE          = 0x37,     // "DISABLE_COLLIDE"
    GAME_OPT_SURFACE_HIT_EFFECTS       = 0x38,     // "SURFACE_HIT_EFFECTS"
    GAME_OPT_SPLASH_HIT_EFFECTS        = 0x39,     // "SPLASH_HIT_EFFECTS"

    GAME_OPT_MISC_GROUP               = 0x3a,     // "[MISC]"
    GAME_OPT_AMBIENT                 = 0x3b,     // "AMBIENT"
    GAME_OPT_DETAIL_LEVELS            = 0x3c,     // "DETAIL_LEVELS"
    GAME_OPT_CHAR_PLACES              = 0x3d,     // "CHAR_PLACES"
    GAME_OPT_LIKE_PETAL               = 0x3e,     // "LIKE_PETAL"
    GAME_OPT_LIGHTS_DEBUG             = 0x3f,     // "LIGHTS_DEBUG"
    GAME_OPT_ALCHEMY_LOD              = 0x40,     // "ALCHEMY_LOD"
    GAME_OPT_COMM_LOG                 = 0x41,     // "COMM_LOG"

    GAME_OPT_ALCHEMY_DEBUG_GROUP       = 0x42,     // "[ALCHEMY_DEBUG]"
    GAME_OPT_BATCH_PARTICLES          = 0x43,     // "BATCH_PARTICLES"
    GAME_OPT_USE_DYN_VB                = 0x44,     // "USE_DYN_VB"
    GAME_OPT_COPY_TO_DYN_VB             = 0x45,     // "COPY_TO_DYN_VB"

    GAME_OPT_COUNT                   = 0x46
};

// One row of the descriptor table at .data 0x006143b8, kept in retail's own row order -- which
// is menu order, not index order: "SHIP WIRES" is row 18 but index 0x0b, and index 0x2f appears
// twice.
struct GameOptionDesc
{
    int         index;
    char const* name;
    int         defaultValue;
    int         selectable;    // 0 for the bracketed category headers, 1 for the toggles
};

// The 71 descriptors, in retail's row order.
extern const GameOptionDesc g_GameOptionDescs[];
extern const int GAME_OPTION_DESC_COUNT;

// The first loop of FUN_005621a0 -- the scatter of the descriptor defaults into the value array --
// is DisplaySettings::DisplaySettings::LoadStartupConfig itself (startup_config.cpp); WinMain runs it before the window class is
// registered, so it is in effect before anything queries an option.

// FUN_005792b0. Indices from 0x46 give 0. The compare is signed: a negative index reads the
// options-object fields in front of the array. No caller in the PE passes one.
int GetGameOption(int index);

// -------------------------------------------------------------------------------------------
// Session/game-mode flags word -- .data:00612274. A separate global from the debug option table
// above (mutated at runtime, no descriptor table).

// The bits of the session flags word. The word starts as 3 and is sent to the server (and
// restored from the save by FUN_004c8190) as the player's interface state.
enum SessionFlag
{
    SESSION_TARGET_PANEL_EXPANDED = 0x1,   // the HUD target panel is expanded
    SESSION_STATUS_PANEL_EXPANDED = 0x2,   // the HUD status panel is expanded
    SESSION_WEAPON_LIST = 0x4,            // the status panel shows the weapon list
    SESSION_FIRST_PERSON = 0x8,           // the player prefers the first person camera
};

// FUN_004c8120 -- set or clear the bits in Mask, then send the new word to the server through
// IServer slot 77 SetInterfaceState(DAT_00673344, &word, 4) when DAT_0067ecd0 is set.
void SetGameSessionFlags(unsigned mask, bool set);

// FUN_004c8190 -- raw overwrite, no broadcast in retail either.
void AssignGameSessionFlags(unsigned value);

// FUN_004c8110.
bool TestGameSessionFlags(unsigned mask);
