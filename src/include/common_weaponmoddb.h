// The weapon modifier database: the damage modifier of each weapon type against each shield type.
//
// Implemented in Archetypes/common_weaponmoddb.cpp. See docs/re/common.md (WeaponMod).
//
// Retail: Common.dll, Common\WeaponModDB.cpp.

#pragma once

#include "common_exports.h"

#include <map>

// ---------------------------------------------------------------------------
// WeaponModDB — unnamed FUN_06341790 / FUN_06341bb0 / FUN_06341c70.
// [m_WeaponType] nickname + shield_mod = shield_nick, float.
// ---------------------------------------------------------------------------
struct WeaponType
{
    unsigned nicknameID;
    std::map<unsigned, float> shieldMods;
};

// Unexported retail functions (FUN_*): Common.dll-internal, no caller outside Common.dll.
void __cdecl WeaponModDBLoad(char const* path);
void __cdecl WeaponModDBDestroy();
// FUN_06341c70: the weapon's shield map lookup; a miss at either level gives 1.0f
// (.rdata:0639a1d0).
float __cdecl WeaponModDBGetShieldMod(unsigned weaponTypeID, unsigned shieldTypeID);
