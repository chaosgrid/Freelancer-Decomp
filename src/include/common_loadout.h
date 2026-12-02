// The Loadout namespace: the loadout map and the INI readers for equipment and cargo lines.
//
// Implemented in Archetypes/common_loadout.cpp.
//
// Retail: Common.dll.

#pragma once

#include "common_exports.h"
#include "common_archetype.h"
#include "common_equipdesc.h"

#include <vector>

class INIReader;

// ---------------------------------------------------------------------------
// Loadout
// ---------------------------------------------------------------------------
namespace Loadout
{
    struct COMMON_API Map
    {
        // User-declared so that no implicit move members are generated and exported:
        // VC6 had none, and retail exports exactly the copy assignment.
        Map& operator=(Map const&) = default;

        unsigned nicknameID;
        std::vector<EquipDesc> items;
        // +0x14: Loadout::Load constructs it with
        // EquipIdMaker() (.text:063116dc), resets it (06311785) and draws every item's id
        // from CreateEquipID (063117d9 / 0631185a).
        SubObjectID::EquipIDMaker idMaker;
    };

    COMMON_API int __cdecl Load(char const* path, bool reload);
    COMMON_API void __cdecl Free();
    COMMON_API Map const* __cdecl Get(unsigned int id);
    COMMON_API unsigned int __cdecl GetID(char const* name);

    COMMON_API bool __cdecl ReadEquipLine(INIReader& reader, EquipDesc& desc);
    COMMON_API bool __cdecl ReadCargoLine(INIReader& reader, EquipDesc& desc);
}
