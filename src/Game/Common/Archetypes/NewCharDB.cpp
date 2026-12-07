// NewChar::Database: the new-character data (factions, packages, pilots and extras) read from the
// new-character INI.
//
// Load parses the sections inline (faction nickname, rep group, bases, packages, pilots, costume
// parts) and hands each record to the database's insert slots; Shutdown frees them. The class is
// declared in NewCharDB.h.
//
// Retail: Common.dll, Common\NewCharDB.cpp.

#include "Common/NewCharDB.h"
#include "Common/FLIDMaker.h"

#include "Common/INIReader.h"
#include "DACOM/FdumpSeverity.h"

extern "C"
{
    __declspec(dllimport) extern void(__cdecl* g_Fdump)(int flags, const char* fmt, ...);
}

// Helpers local to this file.
namespace
{
    const char g_NewCharSource[] = "E:\\FL\\Scratch\\Source\\Common\\NewCharDB.cpp";

    NewChar::CDatabase g_NewCharDatabase;
} // namespace

NewChar::IDatabase* NewChar::g_TheDB = &g_NewCharDatabase;

NewChar::CDatabase::CDatabase()
{
}

NewChar::CDatabase::~CDatabase()
{
    Shutdown();
}

bool NewChar::CDatabase::Load(char const* path)
{
    // Retail LAB_063149d0 (slot 14). Every section is parsed inline into a stack record that is
    // handed to its insert slot through the vtable (slots 6 / 7 / 8, and slot 9 for each
    // faction base); the insert results are not read.
    INIReader reader;
    if (!reader.Open(path, false))
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: failed to open configuration file (%s)\n",
              g_NewCharSource, 0x1cd, path);
        return false;
    }

    // Retail quirk kept: the [Package] record's StridName / stridDesc / Money stack slots are
    // never initialised, so a [Package] missing those keys keeps the previous [Package]'s
    // values. Deviation: the first one starts from 0 instead of stack garbage.
    int packageStridName = 0;
    int packageStridDesc = 0;
    int packageMoney = 0;

    while (reader.ReadHeader())
    {
        if (reader.IsHeader("Faction"))
        {
            NewCharFaction faction;
            faction.NicknameID = 0;
            while (reader.ReadValue())
            {
                if (reader.IsValue("nickname"))
                {
                    faction.NicknameID = CreateID(reader.GetValueString());
                }
                else if (reader.IsValue("rep_group"))
                {
                    faction.RepGroup.assign(reader.GetValueString());
                }
                else if (reader.IsValue("base"))
                {
                    // A {CreateID(base), base} record through slot 9; Server.dll's FUN_06d4b790
                    // finds it by the base id the client sends and writes its string as
                    // %%Home_Base%%.
                    NewCharExtra extra;
                    extra.ID = CreateID(reader.GetValueString());
                    extra.Value.assign(reader.GetValueString());
                    InsertExtra(extra);
                    faction.Bases.insert(extra.ID);
                }
                else if (reader.IsValue("package"))
                {
                    faction.Packages.insert(CreateID(reader.GetValueString()));
                }
                else if (reader.IsValue("pilot"))
                {
                    faction.Pilots.insert(CreateID(reader.GetValueString()));
                }
            }
            InsertFaction(faction);
        }
        else if (reader.IsHeader("Package"))
        {
            NewCharPackage package;
            package.NicknameID = 0;
            package.StridName = packageStridName;
            package.StridDesc = packageStridDesc;
            package.Money = packageMoney;
            while (reader.ReadValue())
            {
                if (reader.IsValue("nickname"))
                {
                    package.NicknameID = CreateID(reader.GetValueString());
                }
                else if (reader.IsValue("strid_name"))
                {
                    // ftol of the float value.
                    package.StridName = (int)reader.GetValueFloat(0);
                }
                else if (reader.IsValue("strid_desc"))
                {
                    package.StridDesc = (int)reader.GetValueFloat(0);
                }
                else if (reader.IsValue("ship"))
                {
                    package.Ship.assign(reader.GetValueString());
                }
                else if (reader.IsValue("loadout"))
                {
                    package.Loadout.assign(reader.GetValueString());
                }
                else if (reader.IsValue("money"))
                {
                    package.Money = (int)reader.GetValueFloat(0);
                }
            }
            packageStridName = package.StridName;
            packageStridDesc = package.StridDesc;
            packageMoney = package.Money;
            InsertPackage(package);
        }
        else if (reader.IsHeader("Pilot"))
        {
            NewCharPilot pilot;
            pilot.NicknameID = 0;
            while (reader.ReadValue())
            {
                if (reader.IsValue("nickname"))
                {
                    pilot.NicknameID = CreateID(reader.GetValueString());
                }
                else if (reader.IsValue("body"))
                {
                    pilot.Body.assign(reader.GetValueString());
                }
                else if (reader.IsValue("body.anim"))
                {
                    // The vector is emptied, then every parameter up to the first empty one is
                    // appended.
                    pilot.BodyAnims.clear();
                    unsigned paramIndex = 0;
                    while (!reader.IsValueEmpty(paramIndex))
                    {
                        std::string const anim(reader.GetValueString(paramIndex));
                        paramIndex += 1;
                        pilot.BodyAnims.push_back(anim);
                    }
                }
                else if (reader.IsValue("comm"))
                {
                    pilot.Comm.assign(reader.GetValueString());
                }
                else if (reader.IsValue("comm.anim"))
                {
                    // As body.anim.
                    pilot.CommAnims.clear();
                    unsigned paramIndex = 0;
                    while (!reader.IsValueEmpty(paramIndex))
                    {
                        std::string const anim(reader.GetValueString(paramIndex));
                        paramIndex += 1;
                        pilot.CommAnims.push_back(anim);
                    }
                }
                else if (reader.IsValue("voice"))
                {
                    pilot.Voice.assign(reader.GetValueString());
                }
                else if (reader.IsValue("thumb"))
                {
                    pilot.Thumb.assign(reader.GetValueString());
                }
            }
            InsertPilot(pilot);
        }
    }

    return true;
}

bool NewChar::CDatabase::Slot15(void* arg)
{
    // Retail slot 15 (+0x3c), ICF-folded onto 0x0629ba10: always false, argument ignored. The
    // slot's meaning is unknown (the symbol on that address, CEShield::GetEquipDesc, belongs
    // to an unrelated class).
    // TODO: identify slot 15 from a caller outside Common.dll.
    (void)arg;
    return false;
}

void NewChar::CDatabase::Shutdown()
{
    // Retail LAB_06313fd0, in this order (+0x04, +0x18, +0x2c, +0x40).
    m_Factions.clear();
    m_Packages.clear();
    m_Pilots.clear();
    m_Extras.clear();
}

NewCharPilot const* NewChar::CDatabase::FindPilot(unsigned nicknameID) const
{
    std::map<unsigned, NewCharPilot>::const_iterator it = m_Pilots.find(nicknameID);
    if (it == m_Pilots.end())
        return nullptr;
    return &it->second;
}

NewCharPackage const* NewChar::CDatabase::FindPackage(unsigned nicknameID) const
{
    std::map<unsigned, NewCharPackage>::const_iterator it = m_Packages.find(nicknameID);
    if (it == m_Packages.end())
        return nullptr;
    return &it->second;
}

NewCharFaction const* NewChar::CDatabase::FindFaction(unsigned nicknameID) const
{
    std::map<unsigned, NewCharFaction>::const_iterator it = m_Factions.find(nicknameID);
    if (it == m_Factions.end())
        return nullptr;
    return &it->second;
}

bool NewChar::CDatabase::ForEachFaction(bool(__cdecl* callback)(unsigned, NewCharFaction const*, void*), void* context) const
{
    // Retail LAB_06313f50 (slot 4): in-order walk of the Factions tree (+0x04), ascending key
    // order as retail's RB-tree walk. No null test on Callback, as in retail.
    for (std::map<unsigned, NewCharFaction>::const_iterator it = m_Factions.begin(); it != m_Factions.end(); ++it)
    {
        if (!callback(it->first, &it->second, context))
            return false;
    }
    return true;
}

bool NewChar::CDatabase::RemovePilot(unsigned nicknameID)
{
    // FUN_06314910 (slot 12).
    return m_Pilots.erase(nicknameID) != 0;
}

bool NewChar::CDatabase::RemovePackage(unsigned nicknameID)
{
    // FUN_063148b0 (slot 11).
    return m_Packages.erase(nicknameID) != 0;
}

bool NewChar::CDatabase::RemoveFaction(unsigned nicknameID)
{
    // LAB_06314850 (slot 10).
    return m_Factions.erase(nicknameID) != 0;
}

bool NewChar::CDatabase::InsertExtra(NewCharExtra const& extra)
{
    // LAB_063146c0 (slot 9): false when the key exists, else the node is made (FUN_06316330).
    if (m_Extras.find(extra.ID) != m_Extras.end())
        return false;
    NewCharExtra& record = m_Extras[extra.ID];
    record.ID = extra.ID;
    record.Value = extra.Value;
    return true;
}

bool NewChar::CDatabase::InsertFaction(NewCharFaction const& faction)
{
    // LAB_06314100 (slot 6): false when the key exists.
    if (m_Factions.find(faction.NicknameID) != m_Factions.end())
        return false;
    m_Factions[faction.NicknameID] = faction;
    return true;
}

bool NewChar::CDatabase::InsertPackage(NewCharPackage const& package)
{
    // LAB_06314280 (slot 7): false when the key exists, else FUN_06315f90 makes the node.
    if (m_Packages.find(package.NicknameID) != m_Packages.end())
        return false;
    m_Packages[package.NicknameID] = package;
    return true;
}

bool NewChar::CDatabase::InsertPilot(NewCharPilot const& pilot)
{
    // LAB_063144c0 (slot 8): false when the key exists, else FUN_06316110 makes the node.
    if (m_Pilots.find(pilot.NicknameID) != m_Pilots.end())
        return false;
    m_Pilots[pilot.NicknameID] = pilot;
    return true;
}

bool NewChar::CDatabase::RemoveExtra(unsigned id)
{
    // FUN_06314970 (slot 13).
    return m_Extras.erase(id) != 0;
}

NewCharExtra const* NewChar::CDatabase::FindExtra(unsigned id) const
{
    // LAB_06313f00 (slot 3).
    std::map<unsigned, NewCharExtra>::const_iterator it = m_Extras.find(id);
    if (it == m_Extras.end())
        return nullptr;
    return &it->second;
}
