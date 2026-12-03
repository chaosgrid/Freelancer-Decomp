// Helpers shared by the Archetype translation units; internal to Common.dll, none of it exported.
//
// Defined in Archetype.cpp and used by ArchetypeShips.cpp, ArchetypeEquipment.cpp,
// ArchetypeWeapons.cpp, ArchetypeMisc.cpp and (g_ArchetypeSource only) ArchetypeLoader.cpp. They are
// the hp-type name table lookup, the loot appearance key reader and the hp-type array copies.
//
// Retail: Common.dll, Common\Archetype.cpp (one translation unit there).

#pragma once

#include "Common/Archetype.h"
#include "Common/EquipmentArchetype.h"
#include "Common/INIReader.h"     // INI_Reader
#include "DALib/DALib.h"          // DALib.h must come first, it declares the distinct IEngine2 before EngBase.h is seen
#include "EngBase/EngBase.h"      // EngineName
#include "DACOM/CallDacomStricmp.h"

namespace Archetype
{
    namespace CmnArchetype
    {
        // The 8-byte {const char*, CRC32} record IEngine takes at slots 11/12/17.
        typedef EngineName EngineArchetypeName;

        // Retail __FILE__ of Archetype.cpp, the first argument of every FDUMP here.
        const char g_ArchetypeSource[] = "E:\\FL\\Scratch\\Source\\Common\\Archetype.cpp";

        // GetEquipmentByName(CreateID(Name)).
        CEquipmentArchetype* LookupLootAppearance(char const* name);

        // DACOM stricmp walk over the 63-entry hp-type table at .data:063eca40; first match
        // stores its value and returns true, a miss returns false with OutValue untouched.
        bool TryLookupHPType(char const* name, unsigned* outValue);

        // "loot_appearance" key: Out = LookupLootAppearance(value), true; any other key false.
        bool ReadLootAppearance(INIReader& reader, CEquipmentArchetype*& out);

        // The VC6 vector<unsigned> copy constructor / operator= of the ShieldGenerator (+0xa8)
        // and Gun (+0xbc) hp-type arrays, kept as malloc'd {Begin, End, Cap} blocks.
        void CopyConstructHPTypes(unsigned*& begin, unsigned*& end, unsigned*& cap,
                                  unsigned const* srcBegin, unsigned const* srcEnd);
        void AssignHPTypes(unsigned*& begin, unsigned*& end, unsigned*& cap,
                           unsigned const* srcBegin, unsigned const* srcEnd);

        // ICliObj slot 0 / slot 1 on a companion; null skips.
        void CliObjAddRef(ICliObj* companion);
        void CliObjRelease(ICliObj* companion);
    }

    using namespace CmnArchetype;
}
