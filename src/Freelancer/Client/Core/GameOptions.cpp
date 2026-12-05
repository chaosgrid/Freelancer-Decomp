// The global display and debug option table: the descriptor rows with their defaults and menu
// names, the scatter of them into the options object, the option accessor, and the interface
// state hand-off to the server.
//
// The indices and the retail mechanism are described in GameOptions.h.
//
// Retail: freelancer.exe, the option table.

#include "GameOptions.h"
#include "Globals.h"
#include "Network/LoginMgr.h"    // g_Server (DAT_0067ecd0)
#include "Space/PlayerSpawn.h" // GetPlayerConnectionID (DAT_00673344)

#include "Server/Pub.h"
#include "Server/IServer.h" // IServer::SetInterfaceState (slot 77)

#include <cstring>

// The option-table scatter loop is at 0x005621c0 (inside FUN_005621a0).

// The values themselves live in the options object: DisplaySettings::options (Globals.h), .data
// 0x00679be8 = 0x00679bc0 + 0x28. FUN_005621a0 (DisplaySettings::DisplaySettings::LoadStartupConfig) scatters the table below into
// it before anything reads an option.

// The descriptor table at .data 0x006143b8, row for row. Rows are in menu order, not index
// order; the quirks noted below are retail's and are reproduced deliberately.
const GameOptionDesc g_GameOptionDescs[] =
{
    {0x00, "[OUTLINES]",                        0, 0},
    {0x01, "PHYS WIRES",                        0, 1},
    {0x02, "PHYS SPHERES",                      0, 1},
    {0x03, "SHIELDS",                           0, 1},
    {0x04, "PHANTOMS",                          0, 1},
    {0x05, "HOTSPOTS",                          0, 1},

    {0x06, "[INTERFACE]",                       1, 0},
    {0x07, "BUTTONS",                           0, 1},
    {0x08, "TEXT",                              1, 1},
    {0x09, "NEURONET",                          2, 1},
    {0x0a, "HUD",                               1, 1},
    {0x0c, "TARGET WINDOW LOCK",                0, 1},
    {0x0d, "AUTO OPEN TARGET WINDOW",           1, 1},
    {0x0e, "DRAW MOUSE",                        1, 1},
    {0x0f, "DISPLAY SHIP IDS",                  0, 1},
    {0x10, "DISPLAY INTERFACE TIMING",          0, 1},
    {0x11, "DISPLAY PLAYER STATS",              0, 1},
    {0x12, "SWITCHING TARGETS CLEARS MANEUVER", 1, 1},

    // Out of sequence in retail: index 0x0b sits here, after 0x12, not up with the other
    // interface toggles. Row order is menu order.
    {0x0b, "SHIP WIRES",                        1, 1},

    {0x13, "DRAW TEXT CONTROLS",                1, 1},
    {0x14, "DRAW BUTTON CONTROLS",              1, 1},
    {0x15, "DRAW STATIC CONTROLS",              1, 1},
    {0x16, "DRAW SCROLL BAR CONTROLS",          1, 1},
    {0x17, "INVERSE MOUSE",                     0, 1},

    // Not bracketed, yet flagged like a category header rather than a toggle. Retail's own
    // inconsistency; nothing reads the flag, so it changes nothing.
    {0x18, "LIGHTING",                          2, 0},

    {0x19, "[BACKGROUND]",                      1, 0},
    {0x1a, "STARS",                             1, 1},

    {0x1b, "[OBJECTS]",                         1, 0},
    {0x1c, "CHARACTERS",                        1, 1},
    {0x1d, "SHIPS",                             1, 1},
    {0x1e, "PROJECTILES",                       1, 1},
    {0x1f, "DEBRIS",                            1, 1},
    {0x20, "SOLAR",                             1, 1},
    {0x21, "ASTEROIDS",                         1, 1},
    {0x22, "DYN_ASTEROIDS",                     1, 1},
    {0x23, "PLANETS",                           1, 1},
    {0x24, "SUN",                               1, 1},

    {0x25, "[EFFECTS]",                         1, 0},
    {0x26, "PARTICLES",                         1, 1},
    {0x27, "NEBULA",                            1, 1},
    {0x28, "SUN_EFFECTS",                       1, 1},
    {0x29, "FLASHLIGHTS",                       1, 1},
    {0x2a, "TRADE_LANES",                       1, 1},
    {0x2b, "SHADOWS",                           1, 1},
    {0x2c, "ASTEROID_EXT",                      2, 1},

    {0x2d, "[AUDIO]",                           1, 0},

    // Retail lists index 0x2f twice, with 0x2e between them. Both copies write the same 0, so
    // the duplicate is invisible at runtime; it is why the table has 71 rows for 70 options.
    {0x2f, "VOL_VOICE",                         0, 1},
    {0x2e, "VOL_MUSIC",                         0, 1},
    {0x2f, "VOL_VOICE",                         0, 1},

    {0x30, "VOL_SFX",                           0, 1},
    {0x31, "VOL_INTERFACE",                     0, 1},
    {0x32, "VOL_AMBIENCE",                      0, 1},
    {0x33, "VOICE PROFILE OFFSET",              0, 1},
    {0x34, "PITCH_BEND_SOUNDS",                 1, 1},

    {0x35, "[PLAYER]",                          0, 0},
    {0x36, "AUTO_AIM",                          0, 1},
    {0x37, "DISABLE_COLLIDE",                   0, 1},
    {0x38, "SURFACE_HIT_EFFECTS",               1, 1},
    {0x39, "SPLASH_HIT_EFFECTS",                0, 1},

    {0x3a, "[MISC]",                            0, 0},
    {0x3b, "AMBIENT",                           0, 1},
    {0x3c, "DETAIL_LEVELS",                     0, 1},
    {0x3d, "CHAR_PLACES",                       0, 1},
    {0x3e, "LIKE_PETAL",                        0, 1},
    {0x3f, "LIGHTS_DEBUG",                      0, 1},
    {0x40, "ALCHEMY_LOD",                       1, 1},
    {0x41, "COMM_LOG",                          0, 1},

    {0x42, "[ALCHEMY_DEBUG]",                   1, 0},
    {0x43, "BATCH_PARTICLES",                   0, 1},
    {0x44, "USE_DYN_VB",                        1, 1},
    {0x45, "COPY_TO_DYN_VB",                    1, 1},
};

const int GAME_OPTION_DESC_COUNT = (int)(sizeof(g_GameOptionDescs) / sizeof(g_GameOptionDescs[0]));

// Retail's loop bound is a byte count: 0x470 over 0x10-byte records, so exactly 71 rows.
static_assert(sizeof(g_GameOptionDescs) / sizeof(g_GameOptionDescs[0]) == 0x470 / 0x10,
              "the option descriptor table must have 71 rows, as retail's 0x470 byte span does");

// FUN_005792b0 (signed compare, see the header).
int GetGameOption(int index)
{
    if (index >= GAME_OPT_COUNT)
        return 0;

    const int* const values = reinterpret_cast<const int*>(&g_Display) + 10;
    return values[index];
}

// Variables local to this file.
namespace
{
    // .data:00612274. Initialised to 3 in the PE; the writers are FUN_004c8120 / FUN_004c8190
    // only.
    unsigned g_SessionFlags = SESSION_TARGET_PANEL_EXPANDED | SESSION_STATUS_PANEL_EXPANDED;
} // namespace

void SetGameSessionFlags(unsigned mask, bool set)
{
    // FUN_004c8120.
    if (!set)
        g_SessionFlags &= ~mask;
    else
        g_SessionFlags |= mask;

    // The new word in the first dword of a 0x80-byte local, sent with IServer slot 77
    // (+0x134). The rest of the local is never written.
    unsigned char buffer[0x80];
    memcpy(buffer, &g_SessionFlags, sizeof(g_SessionFlags));
    if (g_Server != nullptr)
        g_Server->SetInterfaceState(GetPlayerConnectionID(), buffer, 4);
}

void AssignGameSessionFlags(unsigned value)
{
    // FUN_004c8190.
    g_SessionFlags = value;
}

bool TestGameSessionFlags(unsigned mask)
{
    // FUN_004c8110.
    return (g_SessionFlags & mask) != 0;
}
