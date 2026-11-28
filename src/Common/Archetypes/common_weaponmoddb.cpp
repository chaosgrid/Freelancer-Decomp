// The weapon modifier database: the damage modifier of each weapon type against each shield
// type, read from the weapon mod INI.
//
// The declarations are in common_weaponmoddb.h.
//
// Retail: Common.dll, Common\WeaponModDB.cpp.

#include "common_weaponmoddb.h"

#include "common_ini.h"
#include "common_id.h" // CreateID
#include "DALib.h"

#include <algorithm>
#include <cstdlib>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <utility>

extern "C"
{
    __declspec(dllimport) extern void(__cdecl* FDUMP)(int flags, const char* fmt, ...);
}

namespace
{
    const char kWeaponModSource[] = "E:\\FL\\Scratch\\Source\\Common\\WeaponModDB.cpp";

    const float kDefaultShieldMod = 1.0f;

    std::map<unsigned, FWeaponType> GWeaponTypes;
}

// FUN_06341790 (called from DataConfig::startup with the resolved path). The path is opened as
// given. Each [WeaponType] starts with no current type;
// "nickname" inserts {id, empty map} (an existing entry is kept) and makes it current;
// "shield_mod" with a current type inserts CreateID(value 0) -> value 1 (first one stays).
void __cdecl WeaponModDB_load(char const* Path)
{
    INI_Reader Reader;
    if (!Reader.open(Path, false))
    {
        FDUMP(kFdumpError, "%s(%d) : *** ERROR: Failed to open WeaponMod file %s.", kWeaponModSource,
              0x48, Path);
        return;
    }

    FWeaponType* Current = nullptr;
    while (Reader.read_header())
    {
        if (!Reader.is_header("WeaponType"))
            continue;
        Current = nullptr;
        if (!Reader.read_value())
            continue;

        do
        {
            if (Reader.is_value("nickname"))
            {
                unsigned NicknameId = CreateID(Reader.get_value_string());
                std::map<unsigned, FWeaponType>::iterator It = GWeaponTypes.find(NicknameId);
                if (It == GWeaponTypes.end())
                {
                    FWeaponType Type;
                    Type.NicknameId = NicknameId;
                    It = GWeaponTypes.insert(std::pair<unsigned, FWeaponType>(NicknameId, Type))
                             .first;
                }
                Current = &It->second;
            }
            else if (Reader.is_value("shield_mod") && Current != nullptr)
            {
                unsigned ShieldId = CreateID(Reader.get_value_string(0));
                float Modifier = Reader.get_value_float(1);
                if (Current->ShieldMods.find(ShieldId) == Current->ShieldMods.end())
                    Current->ShieldMods[ShieldId] = Modifier;
            }
        } while (Reader.read_value());
    }
}

void __cdecl WeaponModDB_destroy()
{
    GWeaponTypes.clear();
}

float __cdecl WeaponModDB_GetShieldMod(unsigned WeaponTypeId, unsigned ShieldTypeId)
{
    std::map<unsigned, FWeaponType>::const_iterator WeaponIt = GWeaponTypes.find(WeaponTypeId);
    if (WeaponIt == GWeaponTypes.end())
        return kDefaultShieldMod;

    std::map<unsigned, float>::const_iterator ModIt = WeaponIt->second.ShieldMods.find(ShieldTypeId);
    if (ModIt == WeaponIt->second.ShieldMods.end())
        return kDefaultShieldMod;
    return ModIt->second;
}
