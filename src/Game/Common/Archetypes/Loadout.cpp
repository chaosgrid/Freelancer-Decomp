// Loadout: the loadout table read from the loadout INI files.
//
// Load / Free / Get / GetID, and the readers for the equip and cargo lines of a loadout.
//
// Retail: Common.dll, Common\Loadout.cpp.

#include "Common/GoodList.h"
#include "Common/Loadout.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Port/MsvcrtCompat.h" // MsvcrtAtoi: retail MSVCRT.DLL wraps mod 2^32, the UCRT saturates
#include "Core/MsvcrtAtof.h"
#include "DACOM/DACOM.h"
#include "DACOM/CallDacomStricmp.h"

#include <map>
#include <vector>

// Helpers local to this file.
namespace
{
    const char g_LoadoutSource[] = "E:\\FL\\Scratch\\Source\\Common\\Loadout.cpp";

    // ReadEquipLine / ReadCargoLine: MSVCRT atoi of the token; when that is 0, CreateID of it
    // (through the identity Archetype::GetAsteroidID). No null or empty test.
    unsigned ParseArchToken(char const* text)
    {
        unsigned const asInt = MsvcrtAtoi(text);
        if (asInt != 0)
            return asInt;
        return CreateID(text);
    }

    // EquipDescVector::AddEquipmentItem over the vector Loadout::Map keeps where the original
    // has an EquipDescVector. With combinable: find an element with the same arch, mission
    // byte, owner and hardpoint (DACOM stricmp). The original restarts the scan at the start
    // when mission byte, owner or hardpoint differ, so it finds the same element again and
    // never ends; here the scan moves on to the next element with the same arch and appends
    // when none matches all fields. On a full match the health-aware merge
    // (EquipDesc::AddToStack) runs and 1 is returned. Otherwise the item is appended and 0
    // returned.
    int AddEquipmentItem(std::vector<EquipDesc>& items, EquipDesc const& desc, bool combinable)
    {
        if (combinable)
        {
            for (size_t index = 0; index < items.size(); ++index)
            {
                if (!items[index].IsSameStack(desc))
                    continue;
                items[index].AddToStack(desc);
                return 1;
            }
        }

        items.push_back(desc);
        return 0;
    }
} // namespace

// ---------------------------------------------------------------------------
// Loadout
// ---------------------------------------------------------------------------

// Variables local to this file.
namespace
{
    // The loadout table, each Loadout::Map held by value.
    std::map<unsigned, Loadout::Map> g_Loadouts;
} // namespace

// Equipped, count 1, arch, hardpoint (internal when empty), health.
// Retail: 0x06311b70
bool __cdecl Loadout::ReadEquipLine(INIReader& reader, EquipDesc& desc)
{
    desc.SetEquipped(true);
    desc.SetCount(1);
    desc.SetArchID(ParseArchToken(reader.GetValueString(0)));

    if (reader.IsValueEmpty(1))
    {
        desc.MakeInternal();
    }
    else
    {
        CacheString hp;
        hp.Value = StringAlloc(reader.GetValueString(1), false);
        desc.SetHardpoint(hp);
    }

    if (!reader.IsValueEmpty(2))
        desc.SetStatus(reader.GetValueFloat(2));

    return true;
}

// Not equipped; value 1 the count; value 2 the hardpoint -- except that a value 2 whose atof
// is not 0.0 ends the line there, before health and mission.
// Retail: 0x06311c30
bool __cdecl Loadout::ReadCargoLine(INIReader& reader, EquipDesc& desc)
{
    desc.SetEquipped(false);
    desc.SetArchID(ParseArchToken(reader.GetValueString(0)));

    if (!reader.IsValueEmpty(1))
        desc.SetCount(reader.GetValueInt(1));

    if (reader.IsValueEmpty(2))
    {
        desc.MakeInternal();
    }
    else
    {
        if (MsvcrtAtof(reader.GetValueString(2)) != 0.0)
            return true;
        CacheString hp;
        hp.Value = StringAlloc(reader.GetValueString(2), false);
        desc.SetHardpoint(hp);
    }

    if (!reader.IsValueEmpty(3))
        desc.SetStatus(reader.GetValueFloat(3));

    if (!reader.IsValueEmpty(4))
        desc.Mission = reader.GetValueBool(4);

    return true;
}

// The path is opened as given (no GetFileSysPath); the bool argument is never read. Returns
// the growth of the loadout map. A second "nickname" in a block is ignored; an existing entry
// has its items erased and its id maker reset. "equip" and "cargo" use the current loadout
// without a null test (before any nickname that is a null dereference, as in the original).
// "archetype" is tested and ignored. The reader is not closed explicitly.
// Retail: 0x063115e0
int __cdecl Loadout::Load(char const* path, bool reload)
{
    (void)reload;
    size_t const saved = g_Loadouts.size();

    INIReader reader;
    if (reader.Open(path, false))
    {
        while (reader.ReadHeader())
        {
            if (!reader.IsHeader("Loadout"))
                continue;

            Loadout::Map* current = nullptr;
            while (reader.ReadValue())
            {
                if (reader.IsValue("nickname"))
                {
                    if (current != nullptr)
                        continue;

                    unsigned const nicknameID = CreateID(reader.GetValueString());
                    Loadout::Map fresh;
                    fresh.NicknameID = 0;
                    std::pair<std::map<unsigned, Loadout::Map>::iterator, bool> const inserted =
                        g_Loadouts.insert(std::pair<unsigned const, Loadout::Map>(nicknameID, fresh));
                    current = &inserted.first->second;
                    current->NicknameID = nicknameID;
                    if (!inserted.second)
                    {
                        current->Items.clear();
                        current->IDMaker.Reset();
                    }
                }
                else if (reader.IsValue("equip"))
                {
                    current->Items.push_back(EquipDesc());
                    ReadEquipLine(reader, current->Items.back());
                    current->Items.back().SetID(current->IDMaker.CreateEquipID());
                }
                else if (reader.IsValue("cargo"))
                {
                    // A fresh id only when the item was appended.
                    EquipDesc desc;
                    ReadCargoLine(reader, desc);
                    bool const combinable = ArchIsCombinable(desc.ArchID) && desc.IsInternal();
                    if (AddEquipmentItem(current->Items, desc, combinable) == 0)
                        current->Items.back().SetID(current->IDMaker.CreateEquipID());
                }
                else
                {
                    reader.IsValue("archetype");
                }
            }
        }
    }
    else
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: unable to open Loadout file %s", g_LoadoutSource,
              0xb3, path);
    }

    return (int)(g_Loadouts.size() - saved);
}

// Destroys every Map in place.
// Retail: 0x06311ab0
void __cdecl Loadout::Free()
{
    g_Loadouts.clear();
}

// Retail: 0x06311580
Loadout::Map const* __cdecl Loadout::Get(unsigned int id)
{
    std::map<unsigned, Loadout::Map>::iterator found = g_Loadouts.find(id);
    if (found == g_Loadouts.end())
        return nullptr;
    return &found->second;
}

// Retail: 0x063115d0
unsigned int __cdecl Loadout::GetID(char const* name)
{
    return CreateID(name);
}
