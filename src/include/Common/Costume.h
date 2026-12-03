// The costume descriptions: DetailSwitchTable, body parts, accessories and costumes.
//
// Retail: Common.dll, class CostumeDescriptions.

#pragma once

#include "Common/Exports.h"

#include <cstddef>
#include <list>
#include <map>
#include <string>
#include <utility>
#include <vector>

class INIReader;

// Per-bodypart level-of-detail switch-distance curve, read from a "[DetailSwitchTable]" INI
// section in bodyparts.ini. A vector<pair<Key,Value>> of "switch=" entries in file order plus
// two camera constants ("fovx" halved, "sizex") used by adjust_distance. get_switch_distance's
// bracket search assumes the INI lists Key descending.
// CostumeDescriptions::load_bodyparts (0x06300570) builds one per section, keeps it in its own
// std::list and passes the element's address to each following load_bodypart, which stores
// it at bodypart+0x18.
class COMMON_API DetailSwitchTable
{
public:
    // 0x062febf0: zeroed vector, room for 16 pairs, then 20.0f / 1280.0f.
    DetailSwitchTable() : m_FovXHalf(20.0f), m_SizeX(1280.0f) { m_Table.reserve(0x10); }

    // FUN_063011b0, a std::vector<std::pair<float,float>>::reserve instantiation that
    // load_bodyparts calls with Count 0x10. Not a retail member, hence a friend free function
    // (CostumeDescriptions.cpp) rather than a member of this exported class.
    friend void DetailSwitchTableReserve(DetailSwitchTable& target, std::size_t count);
    // Retail hand-inlines a vector-of-pairs copy/assign; defaulted members reproduce it.
    DetailSwitchTable(DetailSwitchTable const&) = default;
    DetailSwitchTable& operator=(DetailSwitchTable const&) = default;
    ~DetailSwitchTable() = default;

    // 0x062fecb0. Interpolates between the entries bracketing X (keys descending);
    // 1.0 when X falls between the end keys without a bracket. Retail reads Table[0] without an
    // empty test. Returns double: retail leaves the value unrounded in ST0 and freelancer.exe
    // 004450d3 compares that ST0.
    double GetSwitchDistance(float x) const;  // retail: get_switch_distance
    // 0x062fed60. tan(AngleDeg in degrees)/tan(m_FovXHalf) * Distance, computed in
    // double (retail x87) and rounded once on return. The third parameter is unused in retail
    // (`RET 0xc`, never read); kept for signature parity.
    // retail: adjust_distance
    float AdjustDistance(float distance, float angleDeg, float unused) const;
    // 0x062fef70. Parses "switch"/"fovx"/"sizex" values until the next header.
    void ReadFromINI(INIReader* reader);  // retail: read_from_ini

private:
    // 0x062fed90. Always appends; relies on the INI order (see the class note).
    void AddTableEntry(float key, float value);  // retail: add_table_entry

    std::vector<std::pair<float, float>> m_Table;
    float m_FovXHalf; // retail +0x10, half of "fovx" in degrees
    float m_SizeX;    // retail +0x14, "sizex" -- stored, never read
};

// TString<N> (retail length-prefixed fixed string) lives in FixedString.h.
#include "FixedString.h"

// bodypart -- one [Head]/[Body]/[LeftHand]/[RightHand] entry of bodyparts.ini. Layout from
// the ctor (0x062ff030) and init (0x062ff060). Id is atol(nickname), else CreateID(nickname);
// retail never stores the nickname text: get_name (0x062ff140) _ultoa's the Id into a static
// buffer. Copy ctor, operator= and the non-virtual dtor are memberwise.
// The values of bodypart::Sex and of the gender get_costume_gender answers: the client picks the
// voice profile prefix "gcs_ml_" / "gcs_fm_" by it, Content the male / female name lists.
enum CostumeGender
{
    GENDER_MALE = 1,
    GENDER_FEMALE = 2,
};

struct COMMON_API Bodypart  // retail: bodypart
{
    Bodypart();                                     // 0x062ff030
    Bodypart(Bodypart const& other) = default;      // 0x062b6640
    ~Bodypart() = default;                          // 0x06315710
    Bodypart& operator=(Bodypart const& other) = default; // 0x062b6790

    // 0x062ff060
    // retail: init
    void Init(char const* nickname, char const* inMesh, int inSex,
              std::list<std::string>* inPetalAnimations, DetailSwitchTable* inSwitch);

    unsigned long GetNameCRC() const;             // 0x06261d90  [+0x00]; retail: get_name_crc
    // retail: get_name
    char const* GetName() const;                   // 0x062ff140  (shared with accessory)
    char const* GetMesh() const;                   // 0x062b68f0  [+0x04].c_str(); retail: get_mesh
    int GetGender() const;                         // 0x06263bb0  [+0x14]; retail: get_gender
    DetailSwitchTable* GetSwitchTable() const;    // 0x062a0160  [+0x18]; retail: get_switch_table
    std::list<std::string>* GetPetalAnims() const; // 0x062629e0 [+0x1c]; retail: get_petal_anims

    unsigned long m_ID;                               // +0x00
    std::string m_Mesh;                               // +0x04
    int m_Sex;                                        // +0x14
    // Borrowed, non-owning pointer into CostumeDescriptions::m_DetailSwitchTables (node-stable
    // std::list, as in retail). Null when no "[DetailSwitchTable]" preceded this bodypart.
    DetailSwitchTable* m_Switch;                      // +0x18
    // Borrowed, non-owning pointer into CostumeDescriptions::m_PetalAnimations (the most
    // recently parsed "[m_PetalAnimations]" block).
    std::list<std::string>* m_PetalAnimations;        // +0x1c
};

// accessory -- one [Accessory] entry of bodyparts.ini. Layout from the ctor (0x062ff160),
// init (0x062ff2f0) and load_accessory. INI keys: "mesh", "hardpoint" (m_AccessoryHardpoint),
// "body_hardpoint" (m_CharacterHardpoint), "material_library" (one Materials entry per line).
struct COMMON_API Accessory  // retail: accessory
{
    Accessory();                                    // 0x062ff160
    Accessory(Accessory const& other) = default;    // 0x062b6920
    ~Accessory() = default;                         // 0x062ff1f0
    Accessory& operator=(Accessory const& other) = default; // 0x062b6a30

    // 0x062ff2f0
    // retail: init
    void Init(char const* nickname, char const* inMesh, char const* inAccessoryHardpoint,
              char const* inCharacterHardpoint, std::list<std::string> const& inMaterials);

    unsigned long GetNameCRC() const;             // 0x06261d90  [+0x00]; retail: get_name_crc
    // retail: get_name
    char const* GetName() const;                   // 0x062ff140  (shared with bodypart)
    char const* GetMesh() const;                   // 0x062b68f0  [+0x04].c_str(); retail: get_mesh
    // retail: get_accessory_hardpoint
    char const* GetAccessoryHardpoint() const;    // 0x062b6900  [+0x14].c_str()
    // retail: get_character_hardpoint
    char const* GetCharacterHardpoint() const;    // 0x062b6910  [+0x24].c_str()
    std::list<std::string> const& GetMaterials() const; // 0x06295a30 [+0x34]; retail: get_materials

    unsigned long m_ID;                               // +0x00
    std::string m_Mesh;                               // +0x04
    std::string m_AccessoryHardpoint;                 // +0x14
    std::string m_CharacterHardpoint;                 // +0x24
    std::list<std::string> m_Materials;               // +0x34
};

// costume -- the 0x3c-byte value of the costume map, as CostumeDescriptions::load_costumes
// builds it and get_costume / get_costume_gender(id) read it. Retail stores no nickname.
struct CostumeEntry  // retail: costume
{
    unsigned id;                        // +0x00
    int gender;                         // +0x04, the first non-zero part sex
    Bodypart const* parts[4];           // +0x08, indexed by body-part type (body/head/lhand/rhand)
    Accessory const* accessories[8];    // +0x18
    unsigned accessoryCount;            // +0x38
};

// Shared runtime costume: head/body/left hand/right hand IDs. Bodypart TypeIds are
// body/head/left hand/right hand, so TypeIds 0/1 must be swapped when converting.
struct Costume
{
    unsigned m_PartIDs[4];
    unsigned m_AccessoryIDs[8];
    unsigned m_AccessoryCount;

    // An inline member in retail; Server.dll's copy is FUN_06d48940. No bound and no zero
    // test: an id of 0 is appended too.
    void AddAccessory(unsigned accessoryID)
    {
        m_AccessoryIDs[m_AccessoryCount] = accessoryID;
        ++m_AccessoryCount;
    }

    // An inline member in retail; Content.dll's copy is FUN_06eb8ef0 (thiscall, one argument).
    // The four parts, the accessory count, then that many accessories.
    bool operator==(Costume const& other) const
    {
        if (m_PartIDs[0] != other.m_PartIDs[0] || m_PartIDs[1] != other.m_PartIDs[1] ||
            m_PartIDs[2] != other.m_PartIDs[2] || m_PartIDs[3] != other.m_PartIDs[3])
            return false;
        if (m_AccessoryCount != other.m_AccessoryCount)
            return false;
        // The count is signed.
        int const count = (int)m_AccessoryCount;
        for (int index = 0; index < count; ++index)
        {
            if (m_AccessoryIDs[index] != other.m_AccessoryIDs[index])
                return false;
        }
        return true;
    }

    // Retail's operator= (it returns this): freelancer.exe FUN_0053c250, inline in Server.dll
    // (.text:06d49df4 .. .text:06d49e7f); the comm inbox and every CharacterInfo copy use it.
    // The four parts, the count, and only the first m_AccessoryCount accessory ids, with a
    // signed count test and no bound; the rest keeps what it had. A named member, so that a
    // plain assignment still copies the whole record.
    void CopyFrom(Costume const* from)
    {
        m_PartIDs[0] = from->m_PartIDs[0];
        m_PartIDs[1] = from->m_PartIDs[1];
        m_PartIDs[2] = from->m_PartIDs[2];
        m_PartIDs[3] = from->m_PartIDs[3];
        m_AccessoryCount = from->m_AccessoryCount;
        for (int index = 0; index < (int)m_AccessoryCount; ++index)
        {
            m_AccessoryIDs[index] = from->m_AccessoryIDs[index];
        }
    }
};

class COMMON_API CostumeDescriptions
{
public:
    CostumeDescriptions();
    ~CostumeDescriptions();

    // Retail copy ctor (0x062b6d70) and operator= (0x062b6f60) are memberwise. Borrowed
    // pointers inside the copied records (bodypart::Switch/m_PetalAnimations,
    // costume::Parts/Accessories) keep pointing into the source object, as in retail.
    CostumeDescriptions(CostumeDescriptions const&) = default;
    CostumeDescriptions& operator=(CostumeDescriptions const&) = default;

    void LoadBodyparts(char const* path);  // retail: load_bodyparts
    void LoadCostumes(char const* path);  // retail: load_costumes

    // retail: find_bodypart
    Bodypart const* FindBodypart(int typeID, unsigned long nicknameID) const;
    Bodypart const* FindBodypart(int typeID, char const* name) const;  // retail: find_bodypart
    Accessory const* FindAccessory(unsigned long nicknameID) const;  // retail: find_accessory
    Accessory const* FindAccessory(char const* name) const;  // retail: find_accessory
    CostumeEntry const* FindCostume(unsigned long nicknameID) const;  // retail: find_costume
    CostumeEntry const* FindCostume(char const* name) const;  // retail: find_costume
    unsigned long FindCostumeID(char const* name) const;  // retail: find_costume_id
    unsigned long FindAccessoryID(char const* name) const;  // retail: find_accessory_id
    unsigned long FindPartID(int typeID, char const* name) const;  // retail: find_part_id
    char const* GetPartName(int typeID, unsigned long nicknameID) const;  // retail: get_part_name
    char const* GetPartMesh(int typeID, unsigned long nicknameID) const;  // retail: get_part_mesh

    void GetCostume(char const* name, Costume& out) const;  // retail: get_costume
    void GetCostume(int nicknameID, Costume& out) const;  // retail: get_costume
    int GetCostumeGender(Costume const& cost) const;  // retail: get_costume_gender
    // 062b6ca0. Reads the stored Gender off the costume record by id instead
    // of re-deriving it from the bodypart maps.
    int GetCostumeGender(unsigned long nicknameID) const;  // retail: get_costume_gender

private:
    // 0x062ffc50. Switch is the sticky "[DetailSwitchTable]" pointer from load_bodyparts.
    // retail: load_bodypart
    void LoadBodypart(int typeID, int sex, DetailSwitchTable* detailSwitchTable, INIReader* reader);
    void LoadAccessory(INIReader* reader);  // retail: load_accessory
    // 0x062ed730 ?warn@CostumeDescriptions@@AAEXPAVINI_Reader@@@Z: an empty body (RET 4).
    void Warn(INIReader* reader);  // retail: warn

public:
    // freelancer.exe's gf\CharacterInfo.cpp reads the two name lists in place (FUN_00435100,
    // FUN_004355e0); there is no accessor export, so they are public.
    // Retail member order and offsets from load_bodyparts / load_bodypart. Each is a 0x0c-byte
    // MSVCP60 std::list; m_DetailSwitchTables and m_PetalAnimations hand out interior pointers that
    // must survive later insertions.
    //   +0x00 "[Animations]" / "anim="
    std::list<std::string> m_AnimationNames;
    //   +0x0c "[Animations]" / "preload="
    std::list<std::string> m_PreloadNames;

private:
    //   +0x18 one entry per "[m_PetalAnimations]" section
    std::list<std::list<std::string>> m_PetalAnimations;
    //   +0x24 one entry per "[DetailSwitchTable]" section
    std::list<DetailSwitchTable> m_DetailSwitchTables;
    //   +0x30 the four bodypart maps (indexed TypeId*0x14 + 0x30), +0x80 accessories,
    //   +0x94 costumes. Every map holds its record by value (the finds return the mapped
    //   value's address); the dtor (0x062ff600) only runs the member destructors.
    std::map<unsigned, Bodypart> m_Bodyparts[4];
    std::map<unsigned, Accessory> m_Accessories;
    std::map<unsigned, CostumeEntry> m_Costumes;
};

COMMON_API void __cdecl LoadBodypartDescriptions(char const* path);
// 06301030, ?Costume_is_equal@@YA_NABUCostume@@0@Z. Compares the four body
// part ids, the accessory count, and only the accessories the count claims are in use.
// retail: Costume_is_equal
COMMON_API bool __cdecl CostumeIsEqual(Costume const& a, Costume const& b);

COMMON_API void __cdecl LoadCostumeDescriptions(char const* path);
COMMON_API void __cdecl FreeCostumeDescriptions();
COMMON_API CostumeDescriptions const* __cdecl GetCostumeDescriptions();

COMMON_API bool __cdecl CostumeGenderAdjust(int* gender, int adjustment);
