// NewChar::CDatabase: the new-character data (factions, packages, pilots and extras) read from
// the new-character INI.
//
// Load parses the sections inline (faction nickname, rep group, bases, packages, pilots, costume
// parts) and hands each record to the database's inserts; Shutdown frees them. The class is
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

// Retail: 0x06313890
NewChar::CDatabase::CDatabase()
{
}

// Retail: 0x06313c80
NewChar::CDatabase::~CDatabase()
{
    Shutdown();
}

// Retail: 0x063149d0
bool NewChar::CDatabase::Load(char const* path)
{
    // Every section is parsed inline into a stack record that is handed to its insert through
    // the interface (InsertExtra also for each faction base); the insert results are not read.
    INIReader reader;
    if (!reader.Open(path, false))
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: failed to open configuration file (%s)\n",
              g_NewCharSource, 0x1cd, path);
        return false;
    }

    // As in the original, StridName / StridDesc / Money are not reset between [Package]
    // sections, so a [Package] missing those keys keeps the previous [Package]'s values. The
    // first one starts from 0; the original leaves it uninitialised.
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
                    // A {CreateID(base), base} record through InsertExtra; Server.dll's
                    // CreateNewCharacter handler finds it by the base id the client sends and
                    // writes its string as %%Home_Base%%.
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
                    // The float value truncated.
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

// Retail: 0x0629ba10
bool NewChar::CDatabase::Slot15(void* arg)
{
    // Always false, the argument ignored. The function's meaning is not known.
    (void)arg;
    return false;
}

// Retail: 0x06313fd0
void NewChar::CDatabase::Shutdown()
{
    // Factions, packages, pilots, then extras.
    m_Factions.clear();
    m_Packages.clear();
    m_Pilots.clear();
    m_Extras.clear();
}

// Retail: 0x06313eb0
NewCharPilot const* NewChar::CDatabase::FindPilot(unsigned nicknameID) const
{
    std::map<unsigned, NewCharPilot>::const_iterator it = m_Pilots.find(nicknameID);
    if (it == m_Pilots.end())
        return nullptr;
    return &it->second;
}

// Retail: 0x06313e60
NewCharPackage const* NewChar::CDatabase::FindPackage(unsigned nicknameID) const
{
    std::map<unsigned, NewCharPackage>::const_iterator it = m_Packages.find(nicknameID);
    if (it == m_Packages.end())
        return nullptr;
    return &it->second;
}

// Retail: 0x06313e10
NewCharFaction const* NewChar::CDatabase::FindFaction(unsigned nicknameID) const
{
    std::map<unsigned, NewCharFaction>::const_iterator it = m_Factions.find(nicknameID);
    if (it == m_Factions.end())
        return nullptr;
    return &it->second;
}

// Retail: 0x06313f50
bool NewChar::CDatabase::ForEachFaction(bool(__cdecl* callback)(unsigned, NewCharFaction const*, void*), void* context) const
{
    // In ascending key order. No null test of callback, as in the original.
    for (std::map<unsigned, NewCharFaction>::const_iterator it = m_Factions.begin(); it != m_Factions.end(); ++it)
    {
        if (!callback(it->first, &it->second, context))
            return false;
    }
    return true;
}

// Retail: 0x06314910
bool NewChar::CDatabase::RemovePilot(unsigned nicknameID)
{
    return m_Pilots.erase(nicknameID) != 0;
}

// Retail: 0x063148b0
bool NewChar::CDatabase::RemovePackage(unsigned nicknameID)
{
    return m_Packages.erase(nicknameID) != 0;
}

// Retail: 0x06314850
bool NewChar::CDatabase::RemoveFaction(unsigned nicknameID)
{
    return m_Factions.erase(nicknameID) != 0;
}

// Retail: 0x063146c0
bool NewChar::CDatabase::InsertExtra(NewCharExtra const& extra)
{
    // False when the key exists.
    if (m_Extras.find(extra.ID) != m_Extras.end())
        return false;
    NewCharExtra& record = m_Extras[extra.ID];
    record.ID = extra.ID;
    record.Value = extra.Value;
    return true;
}

// Retail: 0x06314100
bool NewChar::CDatabase::InsertFaction(NewCharFaction const& faction)
{
    // False when the key exists.
    if (m_Factions.find(faction.NicknameID) != m_Factions.end())
        return false;
    m_Factions[faction.NicknameID] = faction;
    return true;
}

// Retail: 0x06314280
bool NewChar::CDatabase::InsertPackage(NewCharPackage const& package)
{
    // False when the key exists.
    if (m_Packages.find(package.NicknameID) != m_Packages.end())
        return false;
    m_Packages[package.NicknameID] = package;
    return true;
}

// Retail: 0x063144c0
bool NewChar::CDatabase::InsertPilot(NewCharPilot const& pilot)
{
    // False when the key exists.
    if (m_Pilots.find(pilot.NicknameID) != m_Pilots.end())
        return false;
    m_Pilots[pilot.NicknameID] = pilot;
    return true;
}

// Retail: 0x06314970
bool NewChar::CDatabase::RemoveExtra(unsigned id)
{
    return m_Extras.erase(id) != 0;
}

// Retail: 0x06313f00
NewCharExtra const* NewChar::CDatabase::FindExtra(unsigned id) const
{
    std::map<unsigned, NewCharExtra>::const_iterator it = m_Extras.find(id);
    if (it == m_Extras.end())
        return nullptr;
    return &it->second;
}
