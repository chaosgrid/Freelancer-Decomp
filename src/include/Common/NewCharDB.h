// Declarations of the new-character database of Common.dll, NewChar::CDatabase.
//
// See docs/re/common.md (NewChar).
//
// Retail: Common.dll, NewChar::Database.

#pragma once

#include "Exports.h"

#include <map>
#include <set>
#include <string>
#include <vector>

class INIReader;

// ---------------------------------------------------------------------------
// NewChar::CDatabase: the new-character database behind g_TheDB. It holds four collections
// keyed by nickname id: factions, packages, pilots and the home-base table (extras). Load reads
// the [Faction], [Package] and [Pilot] sections and hands each finished record to its insert;
// every [Faction] "base" also inserts a {CreateID(base), base} extra. An insert keeps the first
// record for a key.
//
// Server.dll's CreateNewCharacter handler finds a faction, package, pilot and extra from the
// ids of its request and fills the new-character template from them; the extra's Value becomes
// %%Home_Base%%. freelancer.exe's multiplayer new-character faction picker walks the factions
// through ForEachFaction.
// ---------------------------------------------------------------------------
// The [Pilot] record. The CreateNewCharacter handler reads Body, Comm and Voice.
struct NewCharPilot
{
    unsigned NicknameID;                // "nickname" -> CreateID
    std::string Body;                   // "body"
    std::vector<std::string> BodyAnims; // "body.anim", every parameter
    std::string Comm;                   // "comm"
    std::vector<std::string> CommAnims; // "comm.anim", every parameter
    std::string Voice;                  // "voice"
    std::string Thumb;                  // "thumb"
};

// The [Package] record. The CreateNewCharacter handler reads Ship, Loadout and Money.
struct NewCharPackage
{
    unsigned NicknameID; // "nickname" -> CreateID
    int StridName;       // "strid_name", the float value truncated
    int StridDesc;       // "strid_desc", the float value truncated
    std::string Ship;    // "ship"
    std::string Loadout; // "loadout"
    int Money;           // "money", the float value truncated
};

// The home-base record. Load builds one for every [Faction] "base".
struct NewCharExtra
{
    unsigned ID;       // CreateID(base)
    std::string Value; // the base nickname
};

// The [Faction] record. freelancer.exe copies it into the login manager and reads the first
// key of each set; the CreateNewCharacter handler reads RepGroup for %%Faction%%.
struct NewCharFaction
{
    unsigned NicknameID;          // "nickname" -> CreateID
    std::string RepGroup;         // "rep_group"
    std::set<unsigned> Bases;     // "base" -> CreateID
    std::set<unsigned> Packages;  // "package" -> CreateID
    std::set<unsigned> Pilots;    // "pilot" -> CreateID
};

namespace NewChar
{
    // -----------------------------------------------------------------------
    // The interface of the new-character database: sixteen pure virtuals, in the original
    // order. No virtual destructor: the sole instance is the static singleton, never deleted
    // through the interface.
    // -----------------------------------------------------------------------
    class IDatabase
    {
    public:
        virtual NewCharFaction const* FindFaction(unsigned nicknameID) const = 0;
        virtual NewCharPackage const* FindPackage(unsigned nicknameID) const = 0;
        virtual NewCharPilot const* FindPilot(unsigned nicknameID) const = 0;
        virtual NewCharExtra const* FindExtra(unsigned id) const = 0;
        virtual bool ForEachFaction(bool(__cdecl* callback)(unsigned, NewCharFaction const*, void*),
                                    void* context) const = 0;
        virtual void Shutdown() = 0;
        // The inserts take a finished record and answer true when it was inserted, false when
        // its key is already there (first wins). Load parses each INI section inline and hands
        // the record over through these.
        virtual bool InsertFaction(NewCharFaction const& faction) = 0;
        virtual bool InsertPackage(NewCharPackage const& package) = 0;
        virtual bool InsertPilot(NewCharPilot const& pilot) = 0;
        virtual bool InsertExtra(NewCharExtra const& extra) = 0;
        virtual bool RemoveFaction(unsigned nicknameID) = 0;
        virtual bool RemovePackage(unsigned nicknameID) = 0;
        virtual bool RemovePilot(unsigned nicknameID) = 0;
        virtual bool RemoveExtra(unsigned id) = 0;
        virtual bool Load(char const* path) = 0;

        // Takes one pointer-sized argument and always returns false; its meaning is not known.
        virtual bool Slot15(void* arg) = 0;
    };

    // Not exported: Common.dll exports none of CDatabase's members or its vtable, only the
    // g_TheDB pointer below. Other modules reach it through IDatabase.
    class CDatabase : public IDatabase  // retail: Database
    {
    public:
        CDatabase();
        ~CDatabase();

        CDatabase(CDatabase const&) = delete;
        CDatabase& operator=(CDatabase const&) = delete;

        bool Load(char const* path) override;
        void Shutdown() override;

        bool Slot15(void* arg) override;

        NewCharFaction const* FindFaction(unsigned nicknameID) const override;
        NewCharPackage const* FindPackage(unsigned nicknameID) const override;
        NewCharPilot const* FindPilot(unsigned nicknameID) const override;

        // Walks the factions in ascending NicknameID order, calling callback(NicknameID,
        // &faction, context) per entry and stopping early when it returns false. Returns true
        // when the walk completed; the callers ignore it.
        bool ForEachFaction(bool(__cdecl* callback)(unsigned, NewCharFaction const*, void*), void* context) const override;

        // Per-key erase on the factions, packages and pilots, the same shape as RemoveExtra.
        bool RemoveFaction(unsigned nicknameID) override;
        bool RemovePackage(unsigned nicknameID) override;
        bool RemovePilot(unsigned nicknameID) override;

        // The home-base table, filled by Load from every [Faction] "base".
        bool InsertExtra(NewCharExtra const& extra) override;
        bool RemoveExtra(unsigned id) override;
        // Returns the whole stored record; Server.dll writes its Value as %%Home_Base%%.
        NewCharExtra const* FindExtra(unsigned id) const override;

        // The faction / package / pilot inserts of a finished record: false when the key is
        // present, else a new entry with every member copied and true. Load is their only
        // caller in Common.dll.
        bool InsertFaction(NewCharFaction const& faction) override;
        bool InsertPackage(NewCharPackage const& package) override;
        bool InsertPilot(NewCharPilot const& pilot) override;

    private:
        std::map<unsigned, NewCharPilot> m_Pilots;
        std::map<unsigned, NewCharPackage> m_Packages;
        std::map<unsigned, NewCharFaction> m_Factions;
        std::map<unsigned, NewCharExtra> m_Extras;
    };

    COMMON_API extern IDatabase* g_TheDB;  // retail: TheDB
}
