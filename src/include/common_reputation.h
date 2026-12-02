// Reputation and costumes of Common.dll: the Reputation vibe tables (affiliations, relations) and
// CostumeDescriptions (body parts, accessories, costumes).
//
// See docs/re/common.md (reputation, costumes).
//
// Retail: Common.dll.

#pragma once

#include "common_exports.h"

// Common.dll Reputation + CostumeDescriptions (bodyparts / costumes).
// See docs/re/common.md (reputation, costumes).

#include "common_cobjdb.h"
#include "common_id.h"
#include "common_text.h"

#include <cstddef>
#include <cstring>
#include <list>
#include <map>
#include <string>
#include <utility>
#include <vector>

// The Affiliation of a group that has none: VibeValue::Affiliation's default, and what
// Reputation::Vibe::GetAffiliation answers for it.
static const unsigned int NO_AFFILIATION = 0xffffffff;

class INIReader;
// The save writer Reputation::Save writes through. Declared once, in server_savefile.h
// (Server implements it); retail's export spells it `struct ISave` at global scope.
struct ISave;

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
    // (common_costume.cpp) rather than a member of this exported class.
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

// TString<N> (retail length-prefixed fixed string) lives in common_tstring.h.
#include "common_tstring.h"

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

namespace Reputation
{
    struct Relation
    {
        unsigned groupID;
        float feeling;
    };

    struct CRepGroupCB  // retail: RepGroupCB
    {
        virtual char Execute(unsigned const* groupID) = 0;
    };

    COMMON_API bool __cdecl Startup(char const* path);
    COMMON_API void __cdecl Shutdown();
    COMMON_API void __cdecl Save(ISave* writer);
    COMMON_API void __cdecl LoadFeelings(INIReader& reader);
    COMMON_API void __cdecl FreeFeelings();

    COMMON_API unsigned __cdecl GetID(FixedString<16> const& name);  // retail: get_id
    // retail: get_nickname
    COMMON_API int __cdecl GetNickname(FixedString<16>& out, unsigned const& groupID);
    COMMON_API unsigned __cdecl GetName(unsigned groupID);  // retail: get_name
    COMMON_API unsigned __cdecl GetShortName(unsigned groupID);  // retail: get_short_name
    COMMON_API unsigned __cdecl GetInfoCard(unsigned groupID);  // retail: get_info_card
    COMMON_API unsigned __cdecl GroupCount();  // retail: group_count
    COMMON_API void __cdecl Enumerate(CRepGroupCB* callback);  // retail: enumerate
    // retail: get_feelings_towards
    COMMON_API int __cdecl GetFeelingsTowards(unsigned fromID, unsigned toID, float& out);
    // retail: affect_relation
    COMMON_API int __cdecl AffectRelation(unsigned const& fromID, unsigned const& toID, float delta);
    COMMON_API bool __cdecl IsStoryFaction(unsigned groupID);
    // Relation* const: retail mangles the top-level const (Q, not P).
    // retail: set
    COMMON_API void __cdecl Set(FixedString<16> const& name, Relation* const rels, unsigned count);

    // .text:0631e8d0. The changed-affiliation map (DAT_06401900): client id -> that client's
    // previous affiliation, filled by Vibe::SetAffiliation (MP, Notify) and by the
    // auto-affiliation pass after Vibe::Set / Vibe::SetGroupFeelingsTowards (MP). Null while
    // empty. Common never clears it: the consumers do (Server's per-system update, the
    // client's reputation notice).
    COMMON_API std::map<unsigned int, unsigned int>* __cdecl GetChangedAffiliationClientMap();

    // ============================================================================
    // Reputation::Vibe -- per-GroupId *dynamic/runtime* reputation record: a name override,
    // custom infocard, rank, per-player attitude, and per-other-group feeling overrides, layered
    // on top of the static Relation matrix above (GetGroupFeelingsTowards/AttitudeTowards fall
    // back to Reputation::get_feelings_towards when a group has no override of its own).
    //
    // Retail keeps these records in TWO stores, and so does the port (common_vibe.cpp):
    //  - the static store, a std::vector of {int key; VibeValue} slots (DAT_064018b4), filled
    //    while the universe loads (BeginStaticLoad .. EndStaticLoad: Alloc appends, lookups
    //    scan linearly), then sorted and binary-searched with a one-slot cache (DAT_06401938);
    //    FreeDynamic keeps it, FreeStatic empties it;
    //  - the dynamic store, a std::map<int, VibeValue> (DAT_064018c4) with a last-node cache
    //    (DAT_064018d8); Alloc inserts here outside the universe load, FreeDynamic empties it.
    // Every accessor looks in the dynamic store first and then in the static one, except
    // SetClientID / GetClientID, which only see the dynamic store; Free only frees from the
    // dynamic store.
    namespace Vibe
    {
        // Per-other-group feeling override: the std::vector at VibeValue+0x7c, read by
        // GetGroupFeelingsTowards and grown by SetGroupFeelingsTowards.
        struct GroupFeeling
        {
            unsigned groupID;
            float feeling;
        };

        // Node of the VibeValue+0x88 singly-linked attitude-delta list. AdjustAttitude
        // (0x06321af0) allocates one per distinct target GroupId and prepends it; VibeValue's
        // copy tail (FUN_0631fad0) deep-copies the chain.
        struct AttitudeDelta
        {
            AttitudeDelta* next;
            unsigned groupID;
            float delta;
        };

        // Per-GroupId dynamic reputation record. Offsets from the dtor (FUN_063221f0), the
        // shared copy tail (FUN_0631fad0) and the accessors. Not exported by retail, so not
        // COMMON_API.
        struct VibeValue
        {
            unsigned m_Affiliation;              // +0x00, default 0xffffffff ("no affiliation")
            float m_AttitudeTowardsPlayer;        // +0x04
            unsigned m_ClientID;                   // +0x08, doubles as "is player-owned" (!=0)
            // +0x0c: the Affiliation group's record inside the group registry DAT_064018ec
            // (the port's GGroups value). Written by SetAffiliation and Set, cleared by the
            // auto-affiliation pass FUN_0631fdd0 and SetAffiliation's MP-notify path; the
            // attitude blend FUN_0631ff70 reads its +0x20 (feelings map), null = "no base
            // relation". Opaque because the record type is private to Common
            // (CmnReputation::FGroup, src/Common/Universe/common_reputation_internal.h).
            void const* m_AffiliationGroup;          // +0x0c
            FmtStr m_Name1;                          // +0x10
            FmtStr m_Name2;                           // +0x28
            unsigned m_Infocard;                       // +0x40
            wchar_t m_DisplayName[0x18];                // +0x44, wcsncpy-filled, NUL-terminated
            unsigned m_Rank;                              // +0x74
            unsigned Reserved78;                         // +0x78: in retail the allocator byte of
                                                           // the VC6 std::vector that follows;
                                                           // no data.
            AttitudeDelta* m_Deltas;                          // retail +0x88, head of the delta list
            std::vector<GroupFeeling> m_GroupFeelings;       // retail +0x7c

            VibeValue();
            VibeValue(VibeValue const& other);
            VibeValue& operator=(VibeValue const& other) = delete; // copying goes through CopyFieldsFrom
            ~VibeValue();

            // FUN_0631fad0: retail's shared copy/assign tail (this = destination). Public
            // because Reputation::Vibe::Alloc applies it to an existing entry directly.
            void CopyFieldsFrom(VibeValue const& other);

            // FUN_0631fdd0: the player-only auto-affiliation pass that ends Vibe::Set and
            // Vibe::SetGroupFeelingsTowards (common_vibe.cpp).
            void UpdatePlayerAffiliation();
            // FUN_0631ff30: m_GroupFeelings' feeling for sourceAffiliation, 0 when absent or
            // when sourceAffiliation is NO_AFFILIATION. Called only by Vibe::AdjustAttitude.
            float FindGroupFeelingOverride(unsigned sourceAffiliation) const;
        };
        // No retail ABI: retail has m_GroupFeelings at +0x7c and Deltas at +0x88; the port
        // declares them in the reverse order. This build's std::vector is 16 bytes (MSVC Debug iterator proxy)
        // against retail's 12, so the vector goes last and nothing after it is asserted (as
        // for EqObj::m_DockingSpheres). All access is through the named members.
        static_assert(offsetof(VibeValue, m_Affiliation) == 0x00, "VibeValue::Affiliation at +0x00");
        static_assert(offsetof(VibeValue, m_AttitudeTowardsPlayer) == 0x04, "VibeValue::AttitudeTowardsPlayer at +0x04");
        static_assert(offsetof(VibeValue, m_ClientID) == 0x08, "VibeValue::ClientID at +0x08");
        static_assert(offsetof(VibeValue, m_AffiliationGroup) == 0x0c, "VibeValue::AffiliationGroup at +0x0c");
        static_assert(offsetof(VibeValue, m_Name1) == 0x10, "VibeValue::Name1 at +0x10");
        static_assert(offsetof(VibeValue, m_Name2) == 0x28, "VibeValue::Name2 at +0x28");
        static_assert(offsetof(VibeValue, m_Infocard) == 0x40, "VibeValue::Infocard at +0x40");
        static_assert(offsetof(VibeValue, m_DisplayName) == 0x44, "VibeValue::DisplayName at +0x44");
        static_assert(offsetof(VibeValue, m_Rank) == 0x74, "VibeValue::Rank at +0x74");
        static_assert(offsetof(VibeValue, m_Deltas) == 0x7c, "VibeValue::Deltas");

        COMMON_API unsigned __cdecl Count();
        COMMON_API bool __cdecl Verify(int groupID);
        // .text:06320720. Returns -1 for GroupId -1; otherwise makes sure GroupId has an entry
        // and RESETS it to the default record through the copy tail (so an existing entry
        // loses its affiliation, names, rank, feelings and client id -- but keeps its
        // attitude-delta list, which the copy tail only prepends to), and returns 0. During
        // the universe load the entry lives in the static store, otherwise in the dynamic one.
        COMMON_API int __cdecl Alloc(int const& groupID);
        // Calls Alloc only when GroupId has no entry yet. Always returns 0.
        COMMON_API int __cdecl EnsureExists(int const& groupID);
        // .text:06320ae0. Frees GroupId's DYNAMIC entry (-2 when it has none) and drops every
        // other entry's attitude deltas towards it.
        COMMON_API int __cdecl Free(int const& groupID);
        COMMON_API void __cdecl FreeDynamic();

        // Common.dll-internal (not exported by retail), called by the universe load:
        // FUN_06320430 -- static-store loading mode on, capacity at least 0x1000 slots;
        void __cdecl BeginStaticLoad();
        // FUN_06320530 -- loading mode off, the static store sorted by key;
        void __cdecl EndStaticLoad();
        // FUN_06320550 (via the thunk 062b8e20) -- the static store emptied.
        void __cdecl FreeStatic();

        // 0x06321720. With ExcludeIfPlayerOwned and a player-owned entry (ClientID != 0), Out
        // is 0xffffffff instead of the Affiliation. Returns -2 if GroupId has no entry (Out
        // preset to 0xffffffff either way).
        COMMON_API int __cdecl GetAffiliation(int const& groupID, unsigned& out, bool excludeIfPlayerOwned);
        // .text:063213b0. -2 if GroupId has no entry, -3 if Affiliation is not a registered
        // group, 0 otherwise. On a real change outside SinglePlayer() with Notify set, the
        // client's previous affiliation is recorded in the changed-affiliation map (see
        // GetChangedAffiliationClientMap) keyed by the entry's ClientID.
        COMMON_API int __cdecl SetAffiliation(int const& groupID, unsigned affiliation, bool notify);
        // .text:06320ea0 / 06320f10: the DYNAMIC store only -- an entry that lives in the static
        // store is not found (-2 / 0). Returns 0/current ClientID, or -2/0.
        COMMON_API int __cdecl SetClientID(int groupID, unsigned clientID);
        COMMON_API unsigned __cdecl GetClientID(int groupID);
        COMMON_API int __cdecl GetInfocard(int const& groupID, unsigned& out);
        COMMON_API int __cdecl SetInfocard(int const& groupID, unsigned infocard);
        COMMON_API int __cdecl GetRank(int const& groupID, unsigned& out);
        COMMON_API int __cdecl SetRank(int const& groupID, unsigned rank);
        // *DisplayName receives a pointer into the entry's internal buffer, as in retail.
        COMMON_API int __cdecl GetName(int const& groupID, FmtStr& name1Out, FmtStr& name2Out, wchar_t const*& displayNameOut);
        // DisplayName may be null (clears the stored display name); otherwise copied via
        // wcsncpy(..., 0x17) with a forced NUL at DisplayName[0x17].
        COMMON_API int __cdecl SetName(int const& groupID, FmtStr const& name1, FmtStr const& name2, wchar_t const* displayName);
        // .text:06320fc0: -2 if GroupId has no entry, -3 if get_feelings_towards(Other,
        // Affiliation) fails, else 0 with Out = clamp(override + base).
        COMMON_API int __cdecl GetGroupFeelingsTowards(int const& groupID, unsigned const& otherGroupID, float& out);
        COMMON_API int __cdecl SetGroupFeelingsTowards(int const& groupID, unsigned const& otherGroupID, float feeling);
        // Direct field write, no blending.
        COMMON_API int __cdecl SetAttitudeTowardsPlayer(int groupID, float attitude);

        // 0x06320bc0. Bulk getter: Affiliation, Rank, m_GroupFeelings (as a
        // Relation[] snapshot), Name1, Name2 and DisplayName. Returns -2 if GroupId has no
        // entry. Retail quirk kept: CountOut is a byte counter, so more than 255 entries wrap
        // and overwrite from the start; retail callers pass a 0xff-entry buffer.
        // *DisplayNameOut aliases the entry's buffer, as in GetName.
        COMMON_API int __cdecl Get(int const& groupID, unsigned& affiliationOut, unsigned& rankOut, unsigned char& countOut, Relation* const relations, FmtStr& name1Out, FmtStr& name2Out, wchar_t const*& displayNameOut);
        // 0x06320cb0. Bulk setter: replaces Affiliation, Rank, m_GroupFeelings
        // (from Relations[0..Count)), Name1, Name2 and DisplayName. Returns -1 if GroupId == -1,
        // -2 if no entry exists (does not create one; callers EnsureExists first).
        //  - an NPC entry (ClientID == 0) caches its new affiliation's group record in
        //    m_AffiliationGroup (null when the group is not registered);
        //  - only Relations entries whose GroupId is a registered group are kept;
        //  - unlike SetName, DisplayName is copied with no null check, as in retail;
        //  - ends with the auto-affiliation pass FUN_0631fdd0, which reads DAT_064018dc, the
        //    story-faction id list shared with IsStoryFaction (fc_*_grp MakeId values truncated
        //    to 16 bits).
        COMMON_API int __cdecl Set(int const& groupID, unsigned affiliation, unsigned rank, unsigned char count, Relation const* const relations, FmtStr const& name1, FmtStr const& name2, wchar_t const* displayName);

        // AttitudeTowards (.text:063217c0) and AttitudeTowardsSymmetrical (.text:06321a70) are
        // both FUN_063217e0 (AttitudeTowardsCore in common_vibe.cpp): -2 if From has no
        // entry, -3 if To has none (Out1 = 0 first; Out2 untouched on failure), otherwise the
        // blend FUN_0631ff70 per direction, clamped to [-1, 1] and rounded to hundredths
        // (DAT_06401918 / DAT_06401920).
        // AdjustAttitude (.text:06321af0): -2 / -3 the same way; stores in From's delta list
        // for To the value `Delta - clamp(override + base)` (or `Delta - base` when the base
        // relation cannot be computed), so Delta acts as a target attitude, not an increment.
        COMMON_API int __cdecl AttitudeTowards(int const& fromGroupID, int const& toGroupID, float& out);
        COMMON_API int __cdecl AttitudeTowardsSymmetrical(int const& fromGroupID, int const& toGroupID, float& out1, float& out2);
        COMMON_API int __cdecl AdjustAttitude(int const& fromGroupID, int const& toGroupID, float delta);
    }
}
