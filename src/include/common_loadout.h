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

class INI_Reader;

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

        unsigned NicknameId;
        std::vector<EquipDesc> Items;
        // +0x14: Loadout::Load constructs it with
        // EquipIdMaker() (.text:063116dc), resets it (06311785) and draws every item's id
        // from CreateEquipID (063117d9 / 0631185a).
        SubObjectID::EquipIdMaker IdMaker;
    };

    COMMON_API int __cdecl Load(char const* Path, bool bReload);
    COMMON_API void __cdecl Free();
    COMMON_API Map const* __cdecl Get(unsigned int Id);
    COMMON_API unsigned int __cdecl GetID(char const* Name);

    COMMON_API bool __cdecl ReadEquipLine(INI_Reader& Reader, EquipDesc& Desc);
    COMMON_API bool __cdecl ReadCargoLine(INI_Reader& Reader, EquipDesc& Desc);
}
