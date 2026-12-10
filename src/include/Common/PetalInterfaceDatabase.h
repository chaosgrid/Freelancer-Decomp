// PetalInterfaceDatabase and the PetalDB_* entry points: the petal records (mesh and extra names
// per nickname) of the room, ship, solar, asteroid, equipment, cart and prop categories.
//
// Implemented in Archetypes/PetalInterfaceDatabase.cpp. See docs/re/common.md (Petal).
//
// Retail: Common.dll, Common\PetalDB.cpp.

#pragma once

#include "Exports.h"

#include <map>
#include <string>
#include <vector>

// ---------------------------------------------------------------------------
// PetalInterfaceDatabase: seven category maps of petal records.
// ObjectTable value names (stricmp): room=0, cart=5, prop=6.
// GetCategory names are case-sensitive: Room/Spaceship/Solar/Asteroid/
// Equipment/Equipment Cart/Prop.
// ---------------------------------------------------------------------------

enum PetalCategory
{
    PETAL_CATEGORY_ROOM = 0,
    PETAL_CATEGORY_SPACESHIP = 1,
    PETAL_CATEGORY_SOLAR = 2,
    PETAL_CATEGORY_ASTEROID = 3,
    PETAL_CATEGORY_EQUIPMENT = 4,
    PETAL_CATEGORY_EQUIPMENT_CART = 5,
    PETAL_CATEGORY_PROP = 6,
    PETAL_CATEGORY_COUNT = 7,
};

class COMMON_API PetalInterfaceDatabase
{
public:
    PetalInterfaceDatabase();
    ~PetalInterfaceDatabase();

    // Both exported, as in the original: memberwise copies of the seven maps, PetalRecord::Mesh
    // included (a deep std::string copy).
    PetalInterfaceDatabase(PetalInterfaceDatabase const&) = default;
    PetalInterfaceDatabase& operator=(PetalInterfaceDatabase const&) = default;

    void LoadFromINI(char const* relPath);  // retail: load_from_ini
    void Destroy();  // retail: destroy

    static int __cdecl GetCategory(char const* name);  // retail: get_category
    // A petal record, nested in the database. NicknameID is the map key copied in; AddRecord
    // only feeds the nickname to CreateID and drops the text. Mesh is the record's own copy
    // of the ini value; readers take c_str(). Extras are StringAlloc(name, true).
    struct PetalRecord  // retail: petal_record
    {
        unsigned NicknameID;
        std::string Mesh;
        std::vector<char const*> Extras;
    };

    // retail: find_record
    PetalRecord const* FindRecord(int category, unsigned long nicknameID) const;

private:
    // The fourth parameter is char**, not a pointer-to-const array, as in the original.
    // retail: add_record
    void AddRecord(int category, char const* nickname, char const* mesh, char** extraNames,
                    int extraCount);

    std::map<unsigned, PetalRecord> m_Categories[PETAL_CATEGORY_COUNT];
};

COMMON_API void __cdecl PetalDBLoad(char const* relPath);  // retail: PetalDB_load
COMMON_API void __cdecl PetalDBDestroy();  // retail: PetalDB_destroy
COMMON_API PetalInterfaceDatabase const* __cdecl PetalDBGet();  // retail: PetalDB_get
