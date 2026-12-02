// The per-translation-unit static IDs of Content.dll: 16 CreateID constants ("any",
// "fighters", "freighters", "can_use_berths", ...), a header of internal-linkage globals
// included by every source file.
//
// Every Content translation unit in retail starts with the same 16 dynamic initializers
// (_initterm thunks), e.g. TU0 06ea1000..06ea11e0 writing DAT_06fce960..DAT_06fce924:
// CreateID(<literal>) stored into a TU-private global. Each including TU gets its own copy,
// initialized in this declaration order. ("default", present only in some TUs, is
// ContentDefaultId.h.)
//
// Retail: Content.dll.

#pragma once

#include "Common/FLIDMaker.h"

static unsigned int const ID_ANY = CreateID("any");
static unsigned int const ID_HOUSE_FIGHTERS = CreateID("house_fighters");
static unsigned int const ID_FIGHTERS = CreateID("fighters");
static unsigned int const ID_FREIGHTERS = CreateID("freighters");
static unsigned int const ID_SMALL_SHIPS = CreateID("small_ships");
static unsigned int const ID_CAPITALS = CreateID("capitals");
static unsigned int const ID_TRANSPORTS = CreateID("transports");
static unsigned int const ID_MERCHANTS = CreateID("merchants");
static unsigned int const ID_UTILITY_SHIPS = CreateID("utility_ships");
static unsigned int const ID_LARGE_SHIPS = CreateID("large_ships");
static unsigned int const ID_FIGHTER = CreateID("fighter");
static unsigned int const ID_FREIGHTER = CreateID("freighter");
static unsigned int const ID_CAN_USE_BERTHS = CreateID("can_use_berths");
static unsigned int const ID_CAN_USE_SMALL_MOORS = CreateID("can_use_small_moors");
static unsigned int const ID_CAN_USE_MEDIUM_MOORS = CreateID("can_use_medium_moors");
static unsigned int const ID_CAN_USE_LARGE_MOORS = CreateID("can_use_large_moors");
