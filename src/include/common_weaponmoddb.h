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
// [WeaponType] nickname + shield_mod = shield_nick, float.
// ---------------------------------------------------------------------------
struct FWeaponType
{
    unsigned NicknameId;
    std::map<unsigned, float> ShieldMods;
};

// Unexported retail functions (FUN_*): Common.dll-internal, no caller outside Common.dll.
void __cdecl WeaponModDB_load(char const* Path);
void __cdecl WeaponModDB_destroy();
// FUN_06341c70: the weapon's shield map lookup; a miss at either level gives 1.0f
// (.rdata:0639a1d0).
float __cdecl WeaponModDB_GetShieldMod(unsigned WeaponTypeId, unsigned ShieldTypeId);
