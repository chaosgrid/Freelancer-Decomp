// Loading of the solar object vibes (reputation entries) from the system INI files.
//
// SolarReps::LoadObjectVibesFromSystemINI runs over each system file before the Zone and Object
// sections are parsed and seeds a Reputation::Vibe for every [Object] nickname, so that the
// Vibe::Verify gate in CSolar::ReadObj can pass; FindSolarRep looks one up. The object database
// itself (IObjDB) is declared in IObjDB.h.
//
// Retail: Common.dll.

#include "Common/IObjDB.h"

#include "Common/Archetype.h"
#include "Common/EqObjArchetype.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/Reputation.h"
#include "Common/Universe.h"

#include <cstring>

// ============================================================================
// SolarReps. LoadUniverseIni runs this pass over each system file before the Zone/Object
// parse; it seeds a Reputation::Vibe for every [Object] nickname so CSolar::ReadObj's
// Vibe::Verify gate can pass.
// ============================================================================

// Helpers local to this file.
namespace
{
    // FUN_062b8ab0 (cdecl). Returns the vibe handle, which is the nickname id; Vibe::Alloc does
    // not write it back.
    int AllocObjectVibe(IDString const* nick, unsigned idsName, FixedString<16> const* group,
                        unsigned infocard, Archetype::CSolarArchetype const* arch)
    {
        int handle = (int)nick->m_ID;
        Reputation::Vibe::Alloc(handle);

        // The false is an EBX push left on the stack after get_id's call.
        Reputation::Vibe::SetAffiliation(handle, Reputation::GetID(*group), false);

        // begin_mad_lib is the folded setter 06309b30, end_mad_lib the empty 062a8920.
        FmtStr name1;
        FmtStr name2;
        name1.BeginMadLib(idsName);
        name1.EndMadLib();
        Reputation::Vibe::SetName(handle, name1, name2, nullptr);

        Reputation::Vibe::SetInfocard(handle, infocard);

        if (arch != nullptr)
            Reputation::Vibe::SetRank(handle, (unsigned)arch->m_Toughness);

        return handle;
    }

    // FUN_062b8c20. One [Object] section.
    int LoadOneObjectSection(INIReader& reader)
    {
        IDString nick;
        nick.Clear();
        FixedString<16> group;
        group.length = 0;
        group.data[0] = '\0';
        unsigned idsName = 0;
        unsigned infocard = 0;
        Archetype::CSolarArchetype const* arch = nullptr;

        if (reader.ReadValue())
        {
            do
            {
                // Retail (062b8c60..062b8c77) stops reading the section once ids_name, nickname
                // and group are known, which skips later infocard and archetype keys. The port
                // reads the whole section.
                if (reader.IsValue("nickname"))
                {
                    nick.m_ID = CreateID(reader.GetValueString());
                }
                else if (reader.IsValue("ids_name"))
                {
                    idsName = (unsigned)reader.GetValueInt(0);
                }
                else if (reader.IsValue("infocard_ids") || reader.IsValue("ids_info"))
                {
                    infocard = (unsigned)reader.GetValueInt(0);
                }
                else if (reader.IsValue("group"))
                {
                    char const* text = reader.GetValueString();
                    if (text == nullptr)
                    {
                        group.length = 0;
                        group.data[0] = '\0';
                    }
                    else
                    {
                        unsigned len = (unsigned)std::strlen(text);
                        if (len >= 16)
                            len = 15;
                        std::memcpy(group.data, text, len);
                        group.data[len] = '\0';
                        group.length = len;
                    }
                }
                else if (reader.IsValue("archetype"))
                {
                    IDString archName;
                    archName.m_ID = CreateID(reader.GetValueString());
                    arch = Archetype::GetSolar(Archetype::GetAsteroidID(archName));
                }
            } while (reader.ReadValue());
        }

        if (nick.IsEmpty())
            return -1;
        return AllocObjectVibe(&nick, idsName, &group, infocard, arch);
    }
} // namespace

int __cdecl SolarReps::FindSolarRep(IDString const& id)
{
    // FUN_062b8a80
    if (Reputation::Vibe::Verify((int)id.m_ID))
        return (int)id.m_ID;
    return -1;
}

void __cdecl Reputation::SolarReps::LoadObjectVibesFromSystemINI(INIReader& reader)
{
    // FUN_062b8de0
    while (reader.ReadHeader())
    {
        if (reader.IsHeader("Object"))
            LoadOneObjectSection(reader);
    }
}
