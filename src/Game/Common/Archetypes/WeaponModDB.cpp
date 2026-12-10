// The weapon modifier database: the damage modifier of each weapon type against each shield
// type, read from the weapon mod INI.
//
// The declarations are in WeaponModDB.h.
//
// Retail: Common.dll, Common\WeaponModDB.cpp.

#include "Common/WeaponModDB.h"

#include "Common/INIReader.h"
#include "Common/FLIDMaker.h"
#include "DALib/DALib.h"

#include <algorithm>
#include <cstdlib>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <utility>

extern "C"
{
    __declspec(dllimport) extern void(__cdecl* g_Fdump)(int flags, const char* fmt, ...);
}

// Helpers local to this file.
namespace
{
    const char g_WeaponModSource[] = "E:\\FL\\Scratch\\Source\\Common\\WeaponModDB.cpp";

    const float DEFAULT_SHIELD_MOD = 1.0f;

    std::map<unsigned, WeaponType> g_WeaponTypes;
} // namespace

// Called from DataConfig's startup with the resolved path. The path is opened as given. Each
// [WeaponType] starts with no current type; "nickname" inserts {id, empty map} (an existing
// entry is kept) and makes it current; "shield_mod" with a current type inserts
// CreateID(value 0) -> value 1 (first one stays).
// Retail: 0x06341790
void __cdecl WeaponModDBLoad(char const* path)
{
    INIReader reader;
    if (!reader.Open(path, false))
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: Failed to open WeaponMod file %s.", g_WeaponModSource,
              0x48, path);
        return;
    }

    WeaponType* current = nullptr;
    while (reader.ReadHeader())
    {
        if (!reader.IsHeader("WeaponType"))
            continue;
        current = nullptr;
        if (!reader.ReadValue())
            continue;

        do
        {
            if (reader.IsValue("nickname"))
            {
                unsigned nicknameID = CreateID(reader.GetValueString());
                std::map<unsigned, WeaponType>::iterator it = g_WeaponTypes.find(nicknameID);
                if (it == g_WeaponTypes.end())
                {
                    WeaponType type;
                    type.NicknameID = nicknameID;
                    it = g_WeaponTypes.insert(std::pair<unsigned, WeaponType>(nicknameID, type))
                             .first;
                }
                current = &it->second;
            }
            else if (reader.IsValue("shield_mod") && current != nullptr)
            {
                unsigned shieldID = CreateID(reader.GetValueString(0));
                float modifier = reader.GetValueFloat(1);
                if (current->ShieldMods.find(shieldID) == current->ShieldMods.end())
                    current->ShieldMods[shieldID] = modifier;
            }
        } while (reader.ReadValue());
    }
}

// Retail: 0x06341bb0
void __cdecl WeaponModDBDestroy()
{
    g_WeaponTypes.clear();
}

// Retail: 0x06341c70
float __cdecl WeaponModDBGetShieldMod(unsigned weaponTypeID, unsigned shieldTypeID)
{
    std::map<unsigned, WeaponType>::const_iterator weaponIt = g_WeaponTypes.find(weaponTypeID);
    if (weaponIt == g_WeaponTypes.end())
        return DEFAULT_SHIELD_MOD;

    std::map<unsigned, float>::const_iterator modIt = weaponIt->second.ShieldMods.find(shieldTypeID);
    if (modIt == weaponIt->second.ShieldMods.end())
        return DEFAULT_SHIELD_MOD;
    return modIt->second;
}
