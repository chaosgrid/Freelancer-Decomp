// The weapon modifier database: the damage modifier of each weapon type against each shield type.
//
// Implemented in Archetypes/WeaponModDB.cpp. See docs/re/common.md (WeaponMod).
//
// Retail: Common.dll, Common\WeaponModDB.cpp.

#pragma once

#include "Exports.h"

#include <map>

// ---------------------------------------------------------------------------
// WeaponModDB: one WeaponType per [WeaponType] section, a nickname plus
// shield_mod = shield nickname, float.
// ---------------------------------------------------------------------------
struct WeaponType
{
    unsigned NicknameID;
    std::map<unsigned, float> ShieldMods;
};

// Not exported: internal to Common.dll, no caller outside it.
void __cdecl WeaponModDBLoad(char const* path);
void __cdecl WeaponModDBDestroy();
// The weapon's shield map lookup; a miss at either level gives 1.0f.
float __cdecl WeaponModDBGetShieldMod(unsigned weaponTypeID, unsigned shieldTypeID);
