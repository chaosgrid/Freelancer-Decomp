// PetalInterfaceDatabase and the PetalDB_* entry points: the petal records (mesh and extra names
// per nickname) of the room, ship, solar, asteroid, equipment, cart and prop categories.
//
// Implemented in Archetypes/common_petaldb.cpp. See docs/re/common.md (Petal).
//
// Retail: Common.dll, Common\PetalDB.cpp.

#pragma once

#include "common_exports.h"

#include <map>
#include <string>
#include <vector>

// ---------------------------------------------------------------------------
// PetalInterfaceDatabase — DAT_06401768, 7 category maps stride 0x14.
// ObjectTable value names (stricmp): room=0, cart=5, prop=6.
// get_category names are case-sensitive: Room/Spaceship/Solar/Asteroid/
// Equipment/Equipment Cart/Prop.
// ---------------------------------------------------------------------------

enum EPetalCategory
{
    PetalCategoryRoom = 0,
    PetalCategorySpaceship = 1,
    PetalCategorySolar = 2,
    PetalCategoryAsteroid = 3,
    PetalCategoryEquipment = 4,
    PetalCategoryEquipmentCart = 5,
    PetalCategoryProp = 6,
    PetalCategoryCount = 7,
};

class COMMON_API PetalInterfaceDatabase
{
public:
    PetalInterfaceDatabase();
    ~PetalInterfaceDatabase();

    // Retail exports both (06272e00 copy ctor, 06272f90 operator=): each is the compiler's
    // memberwise copy -- a 7-iteration loop (stride 0x14) of inlined std::map copy
    // construction / assignment (clear, then tree copy FUN_06278290). Defaulted members do
    // the same, petal_record::Mesh included (a std::string deep copy, as retail).
    PetalInterfaceDatabase(PetalInterfaceDatabase const&) = default;
    PetalInterfaceDatabase& operator=(PetalInterfaceDatabase const&) = default;

    void load_from_ini(char const* RelPath);
    void destroy();

    static int __cdecl get_category(char const* Name);
    // ?find_record@PetalInterfaceDatabase@@QBEPBUpetal_record@1@HK@Z -- the record type
    // is nested in the database, not a free struct.
    //
    // Retail layout, from the pair copy ctor FUN_0631d440 and find_record (map stride 0x14,
    // key at node+0xc, value at node+0x10). The record is 0x24 bytes:
    //   +0x00 unsigned NicknameId (the map key copied in)
    //   +0x04 std::basic_string<char> Mesh
    //   +0x14 std::vector<char*> Extras
    // There is no separate Nickname string in retail: add_record only feeds the nickname to
    // CreateID (0631c89b) and drops it. Mesh is the record's own std::string copy of the ini
    // value (add_record 0631c8e1-0631c91d: basic_string assign of strlen bytes); readers take
    // c_str() (freelancer.exe FUN_00446160 at 0x004461ed). Extras are StringAlloc(name, true).
    struct petal_record
    {
        unsigned NicknameId;
        std::string Mesh;
        std::vector<char const*> Extras;
    };

    petal_record const* find_record(int Category, unsigned long NicknameId) const;

private:
    // ?add_record@PetalInterfaceDatabase@@AAEXHPBD0PAPADH@Z -- the fourth parameter is
    // PAPAD (char **), not a pointer-to-const array.
    void add_record(int Category, char const* Nickname, char const* Mesh, char** ExtraNames,
                    int ExtraCount);

    std::map<unsigned, petal_record> Categories[PetalCategoryCount];
};

COMMON_API void __cdecl PetalDB_load(char const* RelPath);
COMMON_API void __cdecl PetalDB_destroy();
COMMON_API PetalInterfaceDatabase const* __cdecl PetalDB_get();
