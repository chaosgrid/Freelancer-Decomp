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

    // EquipDescVector::add_equipment_item (0630a0b0) over the vector Loadout::Map keeps where
    // retail has an EquipDescVector. With bCombinable: find an element with the same arch,
    // mission byte, owner and hardpoint (DACOM stricmp); retail (0630a109..0630a122) restarts
    // the scan at Begin when mission byte, owner or hardpoint differ, so it finds the same
    // element again and never ends; the port moves on to the next element with the same arch
    // and appends when none matches all fields. On a full match the health-aware fold
    // (unordered counts as not below 1.0). Otherwise the item is appended and 0 returned.
    int AddEquipmentItem(std::vector<EquipDesc>& items, EquipDesc const& desc, bool combinable)
    {
        if (combinable)
        {
            for (size_t index = 0; index < items.size(); ++index)
            {
                EquipDesc* const match = &items[index];
                if (match->m_ArchID != desc.m_ArchID)
                    continue;

                if (match->m_Mission != desc.m_Mission || match->m_Owner != desc.m_Owner ||
                    CallDacomStricmp(match->m_Hardpoint, desc.m_Hardpoint) != 0)
                    continue;

                if (!(match->m_Health < 1.0f))
                {
                    match->m_Count += desc.m_Count;
                    match->m_Health = desc.m_Health;
                }
                else if (!(desc.m_Health < 1.0f))
                {
                    match->m_Count += desc.m_Count;
                }
                else
                {
                    // The sum stays on the x87 stack; a sum of two floats is exact in a double.
                    double const sum = (double)match->m_Health + desc.m_Health;
                    int const total = desc.m_Count + match->m_Count;
                    if (!(sum < 1.0))
                    {
                        match->m_Count = total;
                        match->m_Health = (float)(sum - 1.0);
                    }
                    else
                    {
                        match->m_Health = (float)sum;
                        match->m_Count = total - 1;
                    }
                }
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
    // DAT_063fd2a8: the loadout table, each Loadout::Map held by value.
    std::map<unsigned, Loadout::Map> g_Loadouts;
} // namespace

// 06311b70: equipped, count 1, arch, hardpoint (internal when empty), health.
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
        hp.m_Value = StringAlloc(reader.GetValueString(1), false);
        desc.SetHardpoint(hp);
    }

    if (!reader.IsValueEmpty(2))
        desc.SetStatus(reader.GetValueFloat(2));

    return true;
}

// 06311c30. Not equipped; value 1 the count; value 2 the hardpoint -- except that a value 2
// whose atof is not 0.0 (.rdata:0639c430) ends the line there, before health and mission.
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
        hp.m_Value = StringAlloc(reader.GetValueString(2), false);
        desc.SetHardpoint(hp);
    }

    if (!reader.IsValueEmpty(3))
        desc.SetStatus(reader.GetValueFloat(3));

    if (!reader.IsValueEmpty(4))
        desc.m_Mission = reader.GetValueBool(4);

    return true;
}

// 063115e0 ?Load@Loadout@@YAHPBD_N@Z. The path is opened as given (no GetFileSysPath); the
// bool argument is never read. Returns the growth of the loadout map. A second "nickname" in
// a block is ignored; an existing entry has its items erased and its id maker reset. "equip"
// and "cargo" use the current loadout without a null test (before any nickname that is a null
// dereference, as in retail). "archetype" is tested and ignored. The reader is not closed
// explicitly.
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
                    fresh.nicknameID = 0;
                    std::pair<std::map<unsigned, Loadout::Map>::iterator, bool> const inserted =
                        g_Loadouts.insert(std::pair<unsigned const, Loadout::Map>(nicknameID, fresh));
                    current = &inserted.first->second;
                    current->nicknameID = nicknameID;
                    if (!inserted.second)
                    {
                        current->items.clear();
                        current->idMaker.Reset();
                    }
                }
                else if (reader.IsValue("equip"))
                {
                    current->items.push_back(EquipDesc());
                    ReadEquipLine(reader, current->items.back());
                    current->items.back().SetID(current->idMaker.CreateEquipID());
                }
                else if (reader.IsValue("cargo"))
                {
                    // A fresh id only when the item was appended.
                    EquipDesc desc;
                    ReadCargoLine(reader, desc);
                    bool const combinable = ArchIsCombinable(desc.m_ArchID) && desc.IsInternal();
                    if (AddEquipmentItem(current->items, desc, combinable) == 0)
                        current->items.back().SetID(current->idMaker.CreateEquipID());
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

// .text:06311ab0 (FUN_06311a90 destroys each Map in place).
void __cdecl Loadout::Free()
{
    g_Loadouts.clear();
}

Loadout::Map const* __cdecl Loadout::Get(unsigned int id)
{
    std::map<unsigned, Loadout::Map>::iterator found = g_Loadouts.find(id);
    if (found == g_Loadouts.end())
        return nullptr;
    return &found->second;
}

unsigned int __cdecl Loadout::GetID(char const* name)
{
    return CreateID(name);
}
