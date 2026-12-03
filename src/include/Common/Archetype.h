// The archetype database of Common.dll: ArchDB and the Archetype::Root family (ships, equipment,
// solars, asteroids, ...) that the ini files under DATA are loaded into.
//
// Root's constructor is at 0x8fff0, its vftable at 063a11f0. Linked into freelancer.exe; the port
// does not expose MSVCP60 strings through it. See docs/re/common_archetype.md.
//
// Retail: Common.dll, Common\Archetype.cpp.

#pragma once

#include "Exports.h"

// Common.dll ArchDB + Archetype::Root / EqObj.
// ArchDB: FUN_062fbeb0 insert, FUN_06301640 find. Root: ctor 0x8fff0, vftable 063a11f0.
// Linked into freelancer.exe. Do not expose MSVCP60 strings.
// See docs/re/common_archetype.md.

#include "FLIDMaker.h"
#include "Net.h"     // CommReferrable (second base of Archetype::Ship)
#include "PhyArch.h"

#include <cstddef>

// ?create_instance@Root@Archetype@@QBEJPAUIEngineInstance@@@Z. Defined in common_cobject.h;
// declared here so archetypes do not have to include the object layer.
struct IEngineInstance;
#include <list>
#include <map>
#include <string>
#include <vector>

struct IFileSystem;

// Defined here rather than in common_cobject.h so that PlayerData (server_playerdata.h,
// +0x26c) can hold a std::list<CollisionGroupDesc> without the object layer.
// sizeof 8; GetCollisionGroupDesc writes ushort id + float health.
struct COMMON_API CollisionGroupDesc
{
    // User-declared so that no implicit move members are generated and exported:
    // VC6 had none, and retail exports exactly the copy assignment.
    CollisionGroupDesc& operator=(CollisionGroupDesc const&) = default;

    unsigned short id;            // +0x00
    unsigned short Pad02;
    float health;                 // +0x04 relative

    // The operators compare by id only. Retail: FUN_0626c550 / FUN_0626c570 / FUN_0626c590 /
    // FUN_0626c5b0 (<, >, ==, !=); operator= is ICF-folded with option_spec::operator=
    // (FUN_06280ee0, an 8-byte copy).
    bool operator<(CollisionGroupDesc const& other) const { return id < other.id; }
    bool operator>(CollisionGroupDesc const& other) const { return other.id < id; }
    bool operator==(CollisionGroupDesc const& other) const { return id == other.id; }
    bool operator!=(CollisionGroupDesc const& other) const { return id != other.id; }
};

static_assert(sizeof(CollisionGroupDesc) == 8, "CollisionGroupDesc sizeof 8");

// SubObjectID: ID generation and classification for equipment/shields/collision groups.
namespace SubObjectID
{
    class COMMON_API CollGroupIDMaker  // retail: CollGroupIdMaker
    {
    public:
        // User-declared so that no implicit move members are generated and exported:
        // VC6 had none, and retail exports exactly the copy assignment.
        CollGroupIDMaker& operator=(CollGroupIDMaker const&) = default;

        CollGroupIDMaker();
        unsigned short CreateGroupID();
        void Reset();

    private:
        unsigned short m_NextID;  // +0x00
    };

    class COMMON_API EquipIDMaker  // retail: EquipIdMaker
    {
    public:
        // User-declared so that no implicit move members are generated and exported:
        // VC6 had none, and retail exports exactly the copy assignment.
        EquipIDMaker& operator=(EquipIDMaker const&) = default;

        EquipIDMaker();
        unsigned short CreateEquipID();
        void Reset();

    private:
        unsigned short m_NextID;  // +0x00
    };

    class COMMON_API ShieldIDMaker  // retail: ShieldIdMaker
    {
    public:
        // User-declared so that no implicit move members are generated and exported:
        // VC6 had none, and retail exports exactly the copy assignment.
        ShieldIDMaker& operator=(ShieldIDMaker const&) = default;

        ShieldIDMaker();
        unsigned short CreateShieldID();
        void Reset();

    private:
        unsigned short m_NextID;  // +0x00
    };

    COMMON_API bool IsArchGroupID(unsigned short id);
    COMMON_API bool IsEquipID(unsigned short id);
    COMMON_API bool IsShieldEquipID(unsigned short id);
}

static_assert(sizeof(SubObjectID::CollGroupIDMaker) == 2, "CollGroupIDMaker sizeof 2");
static_assert(sizeof(SubObjectID::EquipIDMaker) == 2, "EquipIdMaker sizeof 2");
static_assert(sizeof(SubObjectID::ShieldIDMaker) == 2, "ShieldIDMaker sizeof 2");

// Retail Common.dll exports every member of this STL instantiation (VC6 std::list, 55
// members, imported by name by FreeLancer.exe, Server.dll and rpclocal.dll). The port
// exports the modern MSVC instantiation instead: the definition is in common_archetype_ships.cpp; other modules
// import it through this declaration. It must precede the first use that would implicitly
// instantiate the class, which is why it sits directly after the element type.
#ifndef COMMON_EXPORTS
extern template class COMMON_API std::list<CollisionGroupDesc>;
#endif

class INIReader;

// 4-byte holder of a StringAlloc'd (StringCache-interned) string. Not MSVCP60 std::string.
// Retail exports only clear() (no class-level export: no operator=). clear (06333e30) stores
// the StringCache pool's shared empty string (DAT_0640a810) -- the pointer StringAlloc(null/"")
// also returns -- so it is defined next to the pool in common_stringcache.cpp.
struct CacheString
{
    char const* m_Value;

    COMMON_API void Clear();  // retail: clear
};

static_assert(sizeof(CacheString) == 4, "CacheString is a single pointer");

// Retail's global enum HpAttachmentType
// (?get_hp_type_by_index@Gun@Archetype@@QBE?AW4HpAttachmentType@@H@Z). Values 4..0x42 come
// from the ship loader's hp_type table (.text:062f2549): 63 {char const* Name; Value} pairs
// at .data:063eca40 ("hp_gun"/4, "hp_shield_generator"/5, ...).
// 0..3 appear in no table entry -- they are the hard-coded returns of the get_hp_type()
// overrides, and their names say only which override returns them: Equipment's base and the
// out-of-range arm of every get_hp_type_by_index 0, Commodity 1, the internally mounted
// family (Power, Engine, Armor, Scanner, Tractor, RepairDroid, RepairKit, ShieldBattery) 2,
// Munition / Mine 3.
enum HPAttachmentType  // retail: HpAttachmentType
{
    HP_TYPE_NONE = 0x00,
    HP_TYPE_COMMODITY = 0x01,
    HP_TYPE_INTERNAL = 0x02,
    HP_TYPE_MUNITION = 0x03,
    HP_TYPE_GUN = 0x04,
    HP_TYPE_SHIELD_GENERATOR = 0x05,
    HP_TYPE_FIGHTER_SHIELD_GENERATOR = 0x06,
    HP_TYPE_ELITE_SHIELD_GENERATOR = 0x07,
    HP_TYPE_FREIGHTER_SHIELD_GENERATOR = 0x08,
    HP_TYPE_THRUSTER = 0x09,
    HP_TYPE_TORPEDO = 0x0a,
    HP_TYPE_MINE_DROPPER = 0x0b,
    HP_TYPE_COUNTERMEASURE_DROPPER = 0x0c,
    HP_TYPE_TURRET = 0x0d,
    HP_TYPE_CARGO_POD = 0x0e,
    HP_TYPE_GUN_SPECIAL1 = 0x0f,
    HP_TYPE_GUN_SPECIAL2 = 0x10,
    HP_TYPE_GUN_SPECIAL3 = 0x11,
    HP_TYPE_GUN_SPECIAL4 = 0x12,
    HP_TYPE_GUN_SPECIAL5 = 0x13,
    HP_TYPE_GUN_SPECIAL6 = 0x14,
    HP_TYPE_GUN_SPECIAL7 = 0x15,
    HP_TYPE_GUN_SPECIAL8 = 0x16,
    HP_TYPE_GUN_SPECIAL9 = 0x17,
    HP_TYPE_GUN_SPECIAL10 = 0x18,
    HP_TYPE_TURRET_SPECIAL1 = 0x19,
    HP_TYPE_TURRET_SPECIAL2 = 0x1a,
    HP_TYPE_TURRET_SPECIAL3 = 0x1b,
    HP_TYPE_TURRET_SPECIAL4 = 0x1c,
    HP_TYPE_TURRET_SPECIAL5 = 0x1d,
    HP_TYPE_TURRET_SPECIAL6 = 0x1e,
    HP_TYPE_TURRET_SPECIAL7 = 0x1f,
    HP_TYPE_TURRET_SPECIAL8 = 0x20,
    HP_TYPE_TURRET_SPECIAL9 = 0x21,
    HP_TYPE_TURRET_SPECIAL10 = 0x22,
    HP_TYPE_TORPEDO_SPECIAL2 = 0x23,
    HP_TYPE_TORPEDO_SPECIAL1 = 0x24,
    HP_TYPE_FIGHTER_SHIELD_SPECIAL1 = 0x25,
    HP_TYPE_FIGHTER_SHIELD_SPECIAL2 = 0x26,
    HP_TYPE_FIGHTER_SHIELD_SPECIAL3 = 0x27,
    HP_TYPE_FIGHTER_SHIELD_SPECIAL4 = 0x28,
    HP_TYPE_FIGHTER_SHIELD_SPECIAL5 = 0x29,
    HP_TYPE_FIGHTER_SHIELD_SPECIAL6 = 0x2a,
    HP_TYPE_FIGHTER_SHIELD_SPECIAL7 = 0x2b,
    HP_TYPE_FIGHTER_SHIELD_SPECIAL8 = 0x2c,
    HP_TYPE_FIGHTER_SHIELD_SPECIAL9 = 0x2d,
    HP_TYPE_FIGHTER_SHIELD_SPECIAL10 = 0x2e,
    HP_TYPE_ELITE_SHIELD_SPECIAL1 = 0x2f,
    HP_TYPE_ELITE_SHIELD_SPECIAL2 = 0x30,
    HP_TYPE_ELITE_SHIELD_SPECIAL3 = 0x31,
    HP_TYPE_ELITE_SHIELD_SPECIAL4 = 0x32,
    HP_TYPE_ELITE_SHIELD_SPECIAL5 = 0x33,
    HP_TYPE_ELITE_SHIELD_SPECIAL6 = 0x34,
    HP_TYPE_ELITE_SHIELD_SPECIAL7 = 0x35,
    HP_TYPE_ELITE_SHIELD_SPECIAL8 = 0x36,
    HP_TYPE_ELITE_SHIELD_SPECIAL9 = 0x37,
    HP_TYPE_ELITE_SHIELD_SPECIAL10 = 0x38,
    HP_TYPE_FREIGHTER_SHIELD_SPECIAL1 = 0x39,
    HP_TYPE_FREIGHTER_SHIELD_SPECIAL2 = 0x3a,
    HP_TYPE_FREIGHTER_SHIELD_SPECIAL3 = 0x3b,
    HP_TYPE_FREIGHTER_SHIELD_SPECIAL4 = 0x3c,
    HP_TYPE_FREIGHTER_SHIELD_SPECIAL5 = 0x3d,
    HP_TYPE_FREIGHTER_SHIELD_SPECIAL6 = 0x3e,
    HP_TYPE_FREIGHTER_SHIELD_SPECIAL7 = 0x3f,
    HP_TYPE_FREIGHTER_SHIELD_SPECIAL8 = 0x40,
    HP_TYPE_FREIGHTER_SHIELD_SPECIAL9 = 0x41,
    HP_TYPE_FREIGHTER_SHIELD_SPECIAL10 = 0x42
};
namespace Archetype
{
    struct ICliObjFactory;

    struct CRootArchetype;
    struct CEqObjArchetype;
    struct CShipArchetype;
    struct CSolarArchetype;
    struct CEquipmentArchetype;
    struct CLootCrateArchetype;
    struct CAttachedEquipmentArchetype;
    struct CLauncherArchetype;
    struct CPowerArchetype;
    struct CEngineArchetype;
    struct CArmorArchetype;
    struct CShieldArchetype;
    struct CShieldGeneratorArchetype;
    struct CThrusterArchetype;
    struct CGunArchetype;
    struct CMineDropperArchetype;
    struct CCounterMeasureDropperArchetype;
    struct CScannerArchetype;
    struct CLightArchetype;
    struct CTractorArchetype;
    struct CCargoPodArchetype;
    struct CAttachedFXEquipArchetype;
    struct CInternalFXEquipArchetype;
    struct CRepairDroidArchetype;
    struct CCloakingDeviceArchetype;
    struct CCommodityArchetype;
    struct CRepairKitArchetype;
    struct CShieldBatteryArchetype;
    struct CTradeLaneEquipArchetype;
    struct CProjectileArchetype;
    struct CMunitionArchetype;
    struct CMineArchetype;
    struct CCounterMeasureArchetype;
    struct CAsteroidArchetype;
    struct CDynamicAsteroidArchetype;
    struct MotorData;
    struct Explosion;

    // Root vtable slot 4. Values from leaf get_class_type thunks (Common.dll.c).
    enum AClassType
    {
        A_CLASS_ROOT = 0,
        A_CLASS_EQ_OBJ = 1,
        A_CLASS_SOLAR = 2,             // Archetype::Solar::get_class_type (Common.dll.c 0x71740, "return 2")
        A_CLASS_SHIP = 3,              // Archetype::Ship::get_class_type (Common.dll.c 0xc9a0, "return 3")
        A_CLASS_ASTEROID = 4,          // Archetype::Asteroid::get_class_type (Common.dll.c 0xfd90, "return 4")
        A_CLASS_DYNAMIC_ASTEROID = 5,   // Archetype::DynamicAsteroid::get_class_type (Common.dll.c 0xfe80, "return 5")
        A_CLASS_EQUIPMENT = 6,
        A_CLASS_ATTACHED_EQUIPMENT = 7,
        A_CLASS_LOOT_CRATE = 8,
        A_CLASS_CARGO_POD = 9,
        A_CLASS_COMMODITY = 0xa,
        A_CLASS_POWER = 0xb,
        A_CLASS_ENGINE = 0xc,
        A_CLASS_SHIELD = 0xd,
        A_CLASS_SHIELD_GENERATOR = 0xe,
        A_CLASS_THRUSTER = 0xf,
        A_CLASS_LAUNCHER = 0x10,
        A_CLASS_GUN = 0x11,
        A_CLASS_MINE_DROPPER = 0x12,
        A_CLASS_COUNTER_MEASURE_DROPPER = 0x13,
        A_CLASS_SCANNER = 0x14,
        A_CLASS_LIGHT = 0x15,
        A_CLASS_TRACTOR = 0x16,
        A_CLASS_ATTACHED_FX = 0x17,
        A_CLASS_INTERNAL_FX = 0x18,
        A_CLASS_REPAIR_DROID = 0x19,
        A_CLASS_REPAIR_KIT = 0x1a,
        A_CLASS_SHIELD_BATTERY = 0x1b,
        A_CLASS_CLOAKING_DEVICE = 0x1c,
        A_CLASS_TRADE_LANE = 0x1d,
        A_CLASS_PROJECTILE = 0x1e,
        A_CLASS_MUNITION = 0x1f,
        A_CLASS_MINE = 0x20,
        A_CLASS_COUNTER_MEASURE = 0x21,
        A_CLASS_ARMOR = 0x22
    };

    // Callback for Enum* functions. Return true to continue enumeration.
    // ?EnumShips@Archetype@@YAXPAUArchEnumerator@1@@Z -- retail passes a callback object
    // whose slot 0 (thiscall, record argument) is called per record (062f3329). The slot name
    // is not in the binary; Enumerate is the port's.
    struct CArchEnumeratorArchetype  // retail: ArchEnumerator
    {
        virtual bool Enumerate(CRootArchetype* record) = 0;
    };

    // ICliObj -- client archetype companion (Root+0x04). Retail Client\cmn\CliArch.cpp.
    // Vtable PTR_FUN_005c7734: 14 slots. Names are the port's (no PE strings).
    // See docs/re/freelancer_cliobj.md.
    struct ICliObj
    {
        virtual void AddRef() = 0;                          // 0 +0x00  FUN_00406b50
        virtual void Release() = 0;                         // 1 +0x04  FUN_00406b60
        virtual bool ReadUnknown(INIReader* reader) = 0;   // 2 +0x08
        virtual void LOD(INIReader* reader) = 0;           // 3 +0x0C
        virtual void Redefine(ICliObj* donor) = 0;          // 4 +0x10
        virtual void Bind(CRootArchetype* record) = 0;                // 5 +0x14
        virtual void FreeResources() = 0;                   // 6 +0x18  thunk → Slot11
        virtual void Inherit(ICliObj* donor) = 0;           // 7 +0x1C
        virtual unsigned long Load(int loadMode) = 0;       // 8 +0x20  LAB_00407380
        virtual void* ScalarDeletingDtor(unsigned flags) = 0;           // 9 +0x24  FUN_00406940 scalar dtor
        virtual void RealizeMaterials() = 0;                          // 10 +0x28 FUN_00407320
        virtual void ReleaseResources() = 0;                          // 11 +0x2C FUN_00406d20
        virtual void LoadHitEffects(unsigned arg) = 0;              // 12 +0x30 FUN_004074f0
        virtual void ReleaseHitEffects() = 0;                          // 13 +0x34 LAB_00407530
    };

    // Slot 2 on Root is redefine; these offsets are the *companion* vtable (Load*/Root).
    void CliObjFreeResources(ICliObj* companion);                     // slot 6
    void CliObjInherit(ICliObj* companion, ICliObj* donor);           // slot 7
    unsigned long CliObjLoad(ICliObj* companion, int loadMode);       // slot 8 +0x20

    // sizeof 0x5C. Phy map at +0x48 is VC6 std::map — opaque, not constructed.
    struct COMMON_API CRootArchetype  // retail: Root
    {
    public:
        explicit CRootArchetype(ICliObj* companion = nullptr);
        virtual ~CRootArchetype();

        // 0x062901f0 (??0Root@Archetype@@QAE@ABU01@@Z). User-declared in
        // retail: clears the three string members, builds an empty surfaces map, stamps the
        // vptr and then runs operator=. The leaf copy constructors (Armor 0xdcd0, Equipment
        // 0xd2c0, ...) are the compiler-generated memberwise ones that call it.
        CRootArchetype(CRootArchetype const& other);

        // ??4Root@Archetype@@QAEABU01@ABU01@@Z. Reached from LoadShips/LoadSolar's "inherit="
        // donor copy via EqObj::operator= (19 callers). Returns Root const&, as retail's
        // mangled name does.
        CRootArchetype const& operator=(CRootArchetype const& other);

        // Slot 1. INI_Reader API is the ported text/BINI reader (common_ini.h).
        virtual bool Read(INIReader& reader);  // retail: read

        // Slot 2.
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine

        // Slot 3. Mesh via Archetype::Load(m_DAArchetype) → EngineIndex, then PhyArch::LoadSurfaces
        // unless ext is .sph. Increments m_LoadCount (retail +0x3C).
        virtual bool Load();  // retail: load

        // Slot 4. Ghidra mislabels Root's thunk as RDLNode; map name is get_class_type.
        virtual AClassType GetClassType() const;  // retail: get_class_type

        bool IsLoaded() const;  // retail: is_loaded
        long GetEngineIndex() const { return m_EngineIndex; }  // retail: get_engine_index
        int GetScriptIndex() const { return m_AnimIndex; }  // retail: get_script_index
        unsigned GetID() const { return m_Nickname.m_ID; }  // retail: get_id
        void AddRef();
        int Release();
        int GetRef() const;
        PhyArch::Part const* GetPhyPart(unsigned partID) const;  // retail: get_phy_part
        // Listing 0x905d0. IEngine+0x5C(EngineIndex, IEngineInstance*).
        // Pass EngineObject* (stdcall IEngineInstance); nullptr = CNonPhys owned identity.
        // Mesh not loaded → FDUMP, -1.
        long CreateInstance(IEngineInstance* engineInstance) const;  // retail: create_instance

        ICliObj* m_Companion;                 // +0x04
        IDString m_Nickname;                 // +0x08
        CacheString m_DAArchetype;            // +0x0C
        unsigned m_ObjectType;                // +0x10  OBJECT_TYPE bits
        int m_IDsName;                        // +0x14
        int m_IDsInfo;                        // +0x18
        float m_HitPts;                       // +0x1C  default 100
        float m_Mass;                         // +0x20  default 1
        IDString m_ExplosionArch;            // +0x24
        float m_ExplosionResistance;          // +0x28  default 1
        float m_RotationInertiaX;             // +0x2C
        float m_RotationInertiaY;             // +0x30
        float m_RotationInertiaZ;             // +0x34
        bool m_HasRotationInertia;           // +0x38
        bool m_PhantomPhysics;               // +0x39
        int m_LoadCount;                      // +0x3C  AddRef/Release *and* load attempts
        long m_EngineIndex;                   // +0x40  -1 = not loaded
        int m_AnimIndex;                      // +0x44  -1
        // +0x48: the surfaces map PhyArch::LoadSurfaces fills (retail's export takes it as
        // std::map<unsigned int, PhyArch::Part>&). A modern std::map is smaller than retail's
        // 0x14-byte span here, so the pad keeps every derived archetype's offsets unchanged.
        std::map<unsigned int, PhyArch::Part> m_PhyParts;
        unsigned char m_PhyPartsPad[0x14 - sizeof(std::map<unsigned int, PhyArch::Part>)];

    protected:
        // Retail 0x90be0: distinct from load() -- returns false if not yet loaded (does NOT
        // call Load()/the engine mesh loader itself), otherwise (re)loads the .sur surfaces
        // map, skipped for a .sph mesh path.
        bool InitPhysicalRepresentation();  // retail: init_physical_representation

        // Slot 5.
        virtual void FreeResources();  // retail: free_resources
        // Retail 0x90c90: walks/frees the +0x48 surfaces map directly (does not touch
        // EngineIndex/AnimIndex/Companion like free_resources() does).
        void FreePhysicalRepresentation();  // retail: free_physical_representation
    };

    static_assert(sizeof(CRootArchetype) == 0x5C, "Root sizeof 0x5C");
    static_assert(offsetof(CRootArchetype, m_Companion) == 0x04, "Root+0x04 Companion");
    static_assert(offsetof(CRootArchetype, m_Nickname) == 0x08, "Root+0x08 nickname");
    static_assert(offsetof(CRootArchetype, m_DAArchetype) == 0x0C, "Root+0x0C DA_archetype");
    static_assert(offsetof(CRootArchetype, m_ObjectType) == 0x10, "Root+0x10 type bits");
    static_assert(offsetof(CRootArchetype, m_IDsName) == 0x14, "Root+0x14 ids_name");
    static_assert(offsetof(CRootArchetype, m_IDsInfo) == 0x18, "Root+0x18 ids_info");
    static_assert(offsetof(CRootArchetype, m_HitPts) == 0x1C, "Root+0x1C hit_pts");
    static_assert(offsetof(CRootArchetype, m_Mass) == 0x20, "Root+0x20 mass");
    static_assert(offsetof(CRootArchetype, m_ExplosionArch) == 0x24, "Root+0x24 explosion_arch");
    static_assert(offsetof(CRootArchetype, m_ExplosionResistance) == 0x28, "Root+0x28 explosion_resistance");
    static_assert(offsetof(CRootArchetype, m_LoadCount) == 0x3C, "Root+0x3C load/ref count");
    static_assert(offsetof(CRootArchetype, m_EngineIndex) == 0x40, "Root+0x40 engine index");

    // Archetype::ShieldLink. Listing shield_link element stride 0x1c: ID + EquipId + CacheString +
    // VC6 vector<CacheString>. Port nested generatorHps is MSVC vector (not 0x10 allocator+3ptr).
    // Heap vector* at EqObj+0x68. Retail exports the default ctor (0xc6c0), and the memberwise
    // copy ctor (0xc700), dtor (0xc930) and operator= (0xc780) -- the latter three stay implicit.
    struct COMMON_API ShieldLink
    {
        // 0xc6c0: ShieldArch.clear(), EquipId = SUBOBJ_ID_NONE, Hardpoint.clear(), empty vector.
        ShieldLink();
        ShieldLink& operator=(ShieldLink const&) = default;

        IDString shieldArch;                 // value 0 CreateID
        unsigned short equipID;               // ShieldIdMaker CreateShieldID
        CacheString hardpoint;                 // value 1 -- CEShield::Connect
        std::vector<CacheString> generatorHps; // values 2+ generator hardpoints
    };

    // Archetype::DamageObjInfo -- CollisionGroup dmg_hp/dmg_obj pair. Listing VC6 list node +8
    // CacheString / +0xc ID.
    struct COMMON_API DamageObjInfo
    {
        // 0xf8a0: Hardpoint (CacheString) clear, then Arch.clear().
        DamageObjInfo();
        // 0x20ee0 (ICF-shared with operator=): copies both dwords. User-provided because retail
        // exports it, and an implicit trivial copy ctor would not be exported.
        DamageObjInfo(DamageObjInfo const& other);
        DamageObjInfo& operator=(DamageObjInfo const&) = default;

        CacheString hardpoint;
        IDString arch;

        // The comparisons look at the Arch id only (unsigned); Hardpoint is not compared.
        bool operator<(DamageObjInfo const& other) const;  // 0xf840
        bool operator==(DamageObjInfo const& other) const; // 0xf820
        bool operator!=(DamageObjInfo const& other) const; // 0xf860
        bool operator>(DamageObjInfo const& other) const;  // 0xf880
    };

    // fuse element = CreateID + two floats. Shared shape for both CollisionGroup's own fuse
    // list (CollisionGroup::Fuses, ReadCollisionGroup) and EqObj's separate +0x74 fuse list
    // (EqObj::Fuses, EqObj::read's "fuse" case); retail parses "fuse" identically in both.
    struct GroupFuse
    {
        IDString fuse;
        float value1;
        float value2;
    };

    // Archetype::DamageObjInfoList -- retail's list of DamageObjInfo (a class, per the mangling:
    // ABVDamageObjInfoList@Archetype@@). Three dwords like a VC6 std::list {allocator byte, head
    // node*, size}; the port keeps a heap vector* where the head node pointer sits. CollisionGroup
    // holds two of them (+0x40 / +0x4c), which CArchGroup::ParentDamageObjs / GroupDamageObjs
    // hand out.
    // Retail's special members are the std::list ones ICF-folded with list<CollisionGroupDesc>:
    // ctor 0xf8f0, copy ctor 0xf920, operator= 0xf9b0, dtor 0x468e0.
    class COMMON_API DamageObjInfoList
    {
    public:
        // 0xf8f0: allocator byte, fresh empty head node at +0x04, size 0.
        DamageObjInfoList();
        // 0xf920: fresh head, then one node appended per element of Other, size counted up.
        DamageObjInfoList(DamageObjInfoList const& other);
        // 0x468e0: frees every node and the head, zeroes head and size.
        ~DamageObjInfoList();
        // 0xf9b0: self-assignment is a no-op; otherwise the existing nodes are overwritten in
        // order, surplus nodes erased, missing ones appended -- i.e. element-wise assignment.
        DamageObjInfoList& operator=(DamageObjInfoList const& other);

        // 0xf8c0 (?IsValid@DamageObjInfoList@Archetype@@QAE_NXZ, non-const). True iff every
        // node's Hardpoint string is non-empty and its Arch id's low 30 bits are nonzero
        // (true for an empty list).
        bool IsValid();

        unsigned char m_Allocator;             // +0x00  VC6 list allocator byte (only copied by the port)
        std::vector<DamageObjInfo>* m_Items;   // +0x04  retail head node*
        unsigned m_Count;                      // +0x08
    };
    static_assert(sizeof(DamageObjInfoList) == 0x0c, "DamageObjInfoList sizeof 0xc");

    // Archetype::FuseIgnitionList -- same embedded-list pattern as DamageObjInfoList, but over
    // GroupFuse: CollisionGroup::Fuses at +0x58 (CArchGroup::FuseIgnitions).
    // A class in retail: ?FuseIgnitions@CArchGroup@@QBEABVFuseIgnitionList@Archetype@@XZ.
    // Retail exports no special members for it; CollisionGroup's own (0x62f9950 ctor, 0xfa70
    // copy ctor, 0xfbc0 operator=) build, copy and assign the list inline exactly as
    // DamageObjInfoList's do, so the port gives it the same four members.
    class FuseIgnitionList
    {
    public:
        FuseIgnitionList();
        FuseIgnitionList(FuseIgnitionList const& other);
        ~FuseIgnitionList();
        FuseIgnitionList& operator=(FuseIgnitionList const& other);

        unsigned char allocator;           // +0x00  VC6 list allocator byte (only copied by the port)
        std::vector<GroupFuse>* items;    // +0x04  retail head node*
        unsigned count;                    // +0x08
    };
    static_assert(sizeof(FuseIgnitionList) == 0x0c, "FuseIgnitionList sizeof 0xc");

    // sizeof 0x6c. operator_new(0x6c) FUN_062f9b10. Next* at +0. The three VC6 lists at
    // +0x40/+0x4c/+0x58 are the list classes above (a heap vector* in each head-node slot).
    struct COMMON_API CollisionGroup
    {
        CollisionGroup();
        CollisionGroup(CollisionGroup const& other);
        ~CollisionGroup();
        CollisionGroup& operator=(CollisionGroup const& other);

        CollisionGroup* next;                         // +0x00
        unsigned short id;                            // +0x04 CollGroupIdMaker
        // +0x06, +0x17 and +0x25..+0x27 are alignment padding: no retail ctor, copy or
        // operator= (062f9930 / 0626fa70 / 0626fbc0) writes them and nothing reads them.
        char const* objName;                          // +0x08 obj
        // The "type" values the loader maps from the names of PTR_DAT_063ec968 (named as that
        // table's strings; the default 1 has no name there).
        enum GroupType : unsigned
        {
            GROUP_TYPE_NONE = 0,   // no group: a damage event that is not for a collision group
            GROUP_TYPE_FIN = 0x2,
            GROUP_TYPE_TOP_FIN = 0x4,
            GROUP_TYPE_PORT_FIN = 0x8,
            GROUP_TYPE_STARBOARD_FIN = 0x10,
            GROUP_TYPE_PORT_WING = 0x20,
            GROUP_TYPE_STARBOARD_WING = 0x40,
            GROUP_TYPE_MIDDLE_WING = 0x80,
            GROUP_TYPE_ENGINE = 0x100,
            GROUP_TYPE_PORT_ENGINE = 0x200,
            GROUP_TYPE_MIDDLE_ENGINE = 0x400,
            GROUP_TYPE_STARBOARD_ENGINE = 0x800,
            GROUP_TYPE_TOP_ENGINE = 0x1000,
            GROUP_TYPE_BOTTOM_ENGINE = 0x2000,
            GROUP_TYPE_SPOILER = 0x4000,
            GROUP_TYPE_TAIL = 0x8000,
            GROUP_TYPE_PORT_SIDE_PANEL = 0x10000,
            GROUP_TYPE_STARBOARD_SIDE_PANEL = 0x20000,
            GROUP_TYPE_PORT_ARM = 0x40000,
            GROUP_TYPE_STARBOARD_ARM = 0x80000,
        };
        unsigned type;                                // +0x0C default 1
        int hitPts;                                   // +0x10
        bool separable;                              // +0x14
        bool destroyParent;                          // +0x15
        bool rootHealthProxy;                        // +0x16
        float parentImpulse;                          // +0x18
        float childImpulse;                           // +0x1C
        float mass;                                   // +0x20 default 1
        bool hasRotationInertia;                     // +0x24
        float rotationInertiaX;                       // +0x28
        float rotationInertiaY;                       // +0x2C
        float rotationInertiaZ;                       // +0x30
        IDString separationExplosion;                // +0x34
        IDString debrisType;                         // +0x38
        float explosionResistance;                    // +0x3C default 1
        DamageObjInfoList dmgObjs;                    // +0x40 dmg_hp / dmg_obj (ParentDamageObjs)
        DamageObjInfoList groupDmgObjs;               // +0x4C group_dmg_hp / group_dmg_obj
        FuseIgnitionList fuses;                       // +0x58 fuse
        unsigned linkedEquipType;                     // +0x64
        float linkedEquipHealth;                      // +0x68
    };

    static_assert(sizeof(CollisionGroup) == 0x6c, "CollisionGroup sizeof 0x6c");
    static_assert(offsetof(CollisionGroup, id) == 0x04, "CollisionGroup+0x04 id");
    static_assert(offsetof(CollisionGroup, objName) == 0x08, "CollisionGroup+0x08 obj");
    static_assert(offsetof(CollisionGroup, hitPts) == 0x10, "CollisionGroup+0x10 hit_pts");
    static_assert(offsetof(CollisionGroup, parentImpulse) == 0x18, "CollisionGroup+0x18 parent_impulse");
    static_assert(offsetof(CollisionGroup, rotationInertiaX) == 0x28, "CollisionGroup+0x28 rotation_inertia");
    static_assert(offsetof(CollisionGroup, dmgObjs) == 0x40, "CollisionGroup+0x40 dmg list");
    static_assert(offsetof(CollisionGroup, groupDmgObjs) == 0x4c, "CollisionGroup+0x4c group dmg list");
    static_assert(offsetof(CollisionGroup, fuses) == 0x58, "CollisionGroup+0x58 fuse list");
    static_assert(offsetof(CollisionGroup, linkedEquipType) == 0x64, "CollisionGroup+0x64 linked_equip");

    // FUN_062f9b10. Appends to EqObj+0x5C. LoadShips/LoadSolar [CollisionGroup] only.
    void ReadCollisionGroup(INIReader& reader, CEqObjArchetype* owner, unsigned short groupID);

}

#include "Common/EqObjArchetype.h"

#include "Common/EquipmentArchetype.h"

#include "Common/AsteroidArchetype.h"

#include "Common/Explosion.h"

namespace Archetype
{

    // DAT_063fcafc vector + DAT_063fcb0c map. Listing 0x994e0 / 0x99530.
    // ?LargeIDToSmallID@Archetype@@YAGI@Z
    // ?SmallIDToLargeID@Archetype@@YAIG@Z
    COMMON_API unsigned short __cdecl LargeIDToSmallID(unsigned largeID);
    COMMON_API unsigned __cdecl SmallIDToLargeID(unsigned short smallID);

    // DecodeType (the OBJECT_TYPE name -> bitmask lookup) is a GLOBAL export in retail
    // (?DecodeType@@YAIPBD@Z) -- declared after this namespace, at the end of this header.

    // ------------------------------------------------------------------------
    // No retail ABI: 0x062fabb0-0x062fd410 is the raw VC6 std::_Tree internals of the per-kind
    // maps (0x44-byte nodes: Left/Parent/Right +0/+4/+8, Value +0xc, Color/IsNil +0x40/+0x41):
    // _Tree_nod ctor/dtor FUN_062fb070/FUN_062fb0e0, Nth-element walk FUN_062fb890,
    // lower_bound FUN_062fbad0, subtree copy FUN_062fcf30, red-black insert FUN_062fd060,
    // value destroy FUN_062fd3e0. ArchDB replaces all of it with a std::map; FUN_062fb890 is
    // ArchDB::KeyAt.
    //
    // The per-map teardown (062fabb0 / 062facf0 / 062fae00 and the inline walks in
    // 062fa980) -- release loop, "%s has %d dangling references" FDUMP, scalar deleting
    // dtor -- lives in Archetype::Free's per-record callbacks (common_archetypeloader.cpp);
    // ArchDB::Clear only empties the map.
    //
    // FUN_062fb1e0 / FUN_062fb260 (0x14-byte-element array copy / dtor) are likewise replaced
    // by Loadout::Map's std::vector<EquipDesc> (common_goods.h).
    // ------------------------------------------------------------------------

    // ArchDB's out-of-line pieces (common_archetype.cpp): the three dumps and the small-id
    // registry shared by every map.
    void ArchDBDumpNoNickname(char const* kindName);      // line 0x84
    void ArchDBDumpMiss(unsigned nicknameID);             // line 0x3c
    void ArchDBDumpMiss(IDString const& name);           // line 0x49
    void RegisterLargeID(unsigned largeID);

    // One typed map per record kind. Retail keeps separate std::map instances (DAT_063fca84 …
    // DAT_063fcaf8), each holding pointers of a single archetype class, so the value type is
    // the record class itself.
    template <typename T>
    class ArchDB
    {
    public:
        // m_IndexIDs: every insert that registers small ids into DAT_063fcafc / DAT_063fcb0c --
        // FUN_062fbeb0 (Ship, Solar, Asteroid, DynamicAsteroid), FUN_062fbbe0 (Equipment), the
        // inline Simple (FUN_062f0dc0) and Motor (LoadEquipment 062f7da2) inserts.
        explicit ArchDB(bool indexIDsIn)
            : m_IndexIDs(indexIDsIn)
        {
        }

        ArchDB(ArchDB const&) = delete;
        ArchDB& operator=(ArchDB const&) = delete;

        // FUN_062fbeb0 / FUN_062fbbe0 (thiscall, RET 0xC: Record, &Nickname, KindName,
        // 062fbbe0..062fbcbe). Nickname.Id == 0 -> FDUMP(FDUMP_ERROR, "... Loaded '%s' has no
        // nickname ...", line 0x84, KindName), false. Otherwise map insert (FUN_063222f0); only
        // a new key registers its small id (when m_IndexIDs) and returns true; a duplicate
        // returns false without any dump -- the duplicate handling (warning, redefine, delete)
        // belongs to each loader. Does not take ownership.
        bool Insert(T* record, IDString const& nickname, char const* kindName)
        {
            unsigned const nicknameID = nickname.m_ID;
            if (nicknameID == 0)
            {
                ArchDBDumpNoNickname(kindName);
                return false;
            }
            if (!m_Records.insert(std::pair<unsigned const, T*>(nicknameID, record)).second)
                return false;
            if (m_IndexIDs)
                RegisterLargeID(nicknameID);
            return true;
        }

        // Silent map::find (FUN_06301640). Miss → nullptr, no FDUMP.
        T* Find(unsigned nicknameID) const
        {
            typename std::map<unsigned, T*>::const_iterator found = m_Records.find(nicknameID);
            if (found == m_Records.end())
                return nullptr;
            return found->second;
        }
        T* Find(char const* nickname) const { return Find(CreateID(nickname)); }

        // ArchDB::Get — FDUMP ERROR on miss (lines 0x3c / 0x49), then nullptr.
        T* Get(unsigned nicknameID) const
        {
            T* record = Find(nicknameID);
            if (record == nullptr)
                ArchDBDumpMiss(nicknameID);
            return record;
        }
        T* Get(IDString const& name) const
        {
            T* record = Find(name.m_ID);
            if (record == nullptr)
                ArchDBDumpMiss(name);
            return record;
        }

        // Empties the map. Does not Release / delete records (Archetype::Free does that).
        void Clear() { m_Records.clear(); }

        unsigned Size() const { return (unsigned)m_Records.size(); }

        // FUN_062fb890 (thiscall, RET 4): 0 when Index >= size; otherwise the key of the
        // Index-th node in key order (0 if the head is reached). Archetype::GetId uses it.
        unsigned KeyAt(unsigned index) const
        {
            if (index >= Size())
                return 0;
            unsigned count = 0;
            typename std::map<unsigned, T*>::const_iterator it = m_Records.begin();
            for (; it != m_Records.end(); ++it)
            {
                if (count == index)
                    return it->first;
                count += 1;
            }
            return 0;
        }

        // Walks values. Does not Clear. Fn may delete the record; do not Insert/erase during visit.
        void ForEach(void (*fn)(T* record)) const
        {
            if (fn == nullptr)
                return;
            typename std::map<unsigned, T*>::const_iterator it = m_Records.begin();
            for (; it != m_Records.end(); ++it)
                fn(it->second);
        }

        // The Enum* walk (EnumShips 062f3310 and its five siblings): in key order from begin(),
        // Enumerator slot 0 on each record, stop at the first false. No null check on
        // Enumerator -- retail dereferences it as soon as the map is non-empty.
        void Enumerate(CArchEnumeratorArchetype* enumerator) const
        {
            typename std::map<unsigned, T*>::const_iterator it = m_Records.begin();
            for (; it != m_Records.end(); ++it)
            {
                if (!enumerator->Enumerate(it->second))
                    return;
            }
        }

    private:
        std::map<unsigned, T*> m_Records;
        bool m_IndexIDs;
    };

    extern ArchDB<CRootArchetype> g_SimpleDB;
    extern ArchDB<CShipArchetype> g_ShipDB;
    extern ArchDB<CSolarArchetype> g_SolarDB;
    extern ArchDB<CEquipmentArchetype> g_EquipmentDB;
    extern ArchDB<CAsteroidArchetype> g_AsteroidDB;
    extern ArchDB<CDynamicAsteroidArchetype> g_DynamicAsteroidDB;
    extern ArchDB<MotorData> g_MotorDB;

    // Empties every typed map. Does not delete records.
    void ClearAllArchDBs();
    // Retail DAT_063fcf3c: a map that holds each Explosion by value (node value at +0x10,
    // GetExplosion 0630bd10 returns &node->value). Not an ArchDB: LoadExplosion inserts
    // without the nickname / duplicate dumps, and FreeExplosions only clears it.
    extern std::map<unsigned, Explosion> g_ExplosionDB;

    // Typed Get wrappers — FDUMP on miss (ArchDB::Get behavior).
    COMMON_API CShipArchetype* __cdecl GetShip(unsigned nicknameID);
    COMMON_API CShipArchetype* __cdecl GetShipByName(IDString const& name);
    COMMON_API CSolarArchetype* __cdecl GetSolar(unsigned nicknameID);
    COMMON_API CSolarArchetype* __cdecl GetSolarByName(IDString const& name);
    COMMON_API CEquipmentArchetype* __cdecl GetEquipment(unsigned nicknameID);
    COMMON_API CEquipmentArchetype* __cdecl GetEquipmentByName(IDString const& name);
    COMMON_API CRootArchetype* __cdecl GetSimple(unsigned nicknameID);
    COMMON_API CRootArchetype* __cdecl GetSimpleByName(IDString const& name);
    COMMON_API CAsteroidArchetype* __cdecl GetAsteroid(unsigned nicknameID);
    COMMON_API CAsteroidArchetype* __cdecl GetAsteroidByName(IDString const& name);
    COMMON_API CDynamicAsteroidArchetype* __cdecl GetDynamicAsteroid(unsigned nicknameID);
    COMMON_API CDynamicAsteroidArchetype* __cdecl GetDynamicAsteroidByName(IDString const& name);
    COMMON_API MotorData const* __cdecl GetMotor(unsigned nicknameID);
    COMMON_API Explosion* __cdecl GetExplosion(IDString const& name);

    // Enum* callbacks — walk each DB and call enumerator until it returns false.
    COMMON_API void __cdecl EnumShips(CArchEnumeratorArchetype* enumerator);
    COMMON_API void __cdecl EnumSolars(CArchEnumeratorArchetype* enumerator);
    COMMON_API void __cdecl EnumEquipment(CArchEnumeratorArchetype* enumerator);
    COMMON_API void __cdecl EnumSimples(CArchEnumeratorArchetype* enumerator);
    COMMON_API void __cdecl EnumAsteroids(CArchEnumeratorArchetype* enumerator);
    COMMON_API void __cdecl EnumDynamicAsteroids(CArchEnumeratorArchetype* enumerator);

    // ID allocation helpers.
    COMMON_API unsigned __cdecl GetID(AClassType classType, unsigned index);  // retail: GetId
    COMMON_API unsigned __cdecl GetIDCount(AClassType classType);  // retail: GetIdCount

    // Max hit points for an archetype by large ID. Retail (0x99570) checks only
    // Ship, then Solar, then Equipment (in that order) via ArchDB::Get (FDUMP on
    // miss), truncates the found Root::HitPts float to int (ftol), and defaults
    // to 1 if all three lookups miss or find a null record.
    COMMON_API int __cdecl GetArchMaxHitPts(unsigned largeID);

    // Mesh bind — Common.dll listing 0x8fd80 (IFileSystem*) / 0x8fe40 (path).
    // CRC hit → IEngine+0x44; miss → open FS + IEngine+0x30. PhyArch surfaces not here.
    // retail: Load
    COMMON_API bool __cdecl LoadMesh(char const* path, long* engineIndex, int* animIndex);
    // retail: Load
    COMMON_API bool __cdecl LoadMesh(IFileSystem* filesys, long* engineIndex, int* animIndex);

    // Table loaders (common_archetypeloader.cpp). int = ArchDB insert delta (0 = open fail /
    // nothing added).
    // bool = reload (true → redefine on duplicate nickname). DataConfig passes false.
    COMMON_API int __cdecl LoadEquipment(char const* path, bool reload, ICliObjFactory* factory);
    COMMON_API int __cdecl LoadSolar(char const* path, bool reload, ICliObjFactory* factory);
    COMMON_API int __cdecl LoadShips(char const* path, bool reload, ICliObjFactory* factory);
    COMMON_API int __cdecl LoadAsteroids(char const* path, ICliObjFactory* factory);
    COMMON_API int __cdecl LoadSimples(char const* path, bool reload, ICliObjFactory* factory);
    // No LoadExplosions export: DataConfig [Data] explosions = LoadSimples; fuses = FuseDB.
    // Internal: LoadEquipment / LoadSolar / LoadShips / LoadSimples on header [Explosion].
    COMMON_API bool __cdecl LoadExplosion(INIReader& reader, bool reload);
    COMMON_API void __cdecl Free();
    COMMON_API void __cdecl FreeExplosions();
}

// 0x062ef3d0, ?DecodeType@@YAIPBD@Z (ordinal 1348, global scope). Maps an
// OBJECT_TYPE name (e.g. "FIGHTER", "ASTEROID") to its bitmask via a fixed 29-entry name table
// -- not a CreateID/CRC hash. Unknown name: FDUMP warning, 0.
COMMON_API unsigned __cdecl DecodeType(char const* name);

// The OBJECT_TYPE bits DecodeType returns, named as in its table (PTR_DAT_063ec810,
// Archetype::GObjectTypes; "NONE" is 0). Archetype::Root::m_ObjectType holds them, CSimple::m_TypeBits
// (+0xe0) copies it, and pub::SpaceObj::GetType / pub::GetType / IObjInspect::get_type answer it.
enum ObjectType : unsigned int
{
    OBJ_NONE = 0x0,
    OBJ_MOON = 0x1,
    OBJ_PLANET = 0x2,
    OBJ_SUN = 0x4,
    OBJ_BLACKHOLE = 0x8,
    OBJ_SATELLITE = 0x10,
    OBJ_DOCKING_RING = 0x20,
    OBJ_JUMP_GATE = 0x40,
    OBJ_TRADELANE_RING = 0x80,
    OBJ_STATION = 0x100,
    OBJ_WAYPOINT = 0x200,
    OBJ_AIRLOCK_GATE = 0x400,
    OBJ_JUMP_HOLE = 0x800,
    OBJ_WEAPONS_PLATFORM = 0x1000,
    OBJ_DESTROYABLE_DEPOT = 0x2000,
    OBJ_NON_TARGETABLE = 0x4000,
    OBJ_MISSION_SATELLITE = 0x8000,
    OBJ_FIGHTER = 0x10000,
    OBJ_FREIGHTER = 0x20000,
    OBJ_GUNBOAT = 0x40000,
    OBJ_CRUISER = 0x80000,
    OBJ_TRANSPORT = 0x100000,
    OBJ_CAPITAL = 0x200000,
    OBJ_MINING = 0x400000,
    OBJ_GUIDED = 0x1000000,
    OBJ_BULLET = 0x2000000,
    OBJ_MINE = 0x4000000,
    OBJ_COUNTERMEASURE = 0x8000000,   // CounterMeasure::GetTypeBits (.text:06ce61f0)
    OBJ_LOOT = 0x10000000,
    OBJ_ASTEROID = 0x20000000,
    OBJ_DYNAMIC_ASTEROID = 0x40000000,  // Archetype::DynamicAsteroid::m_ObjectType
    OBJ_DEBRIS = 0x80000000,            // FClientDebrisGameobj::get_type
    // The seven ship types, FIGHTER .. MINING.
    OBJ_SHIP_MASK = 0x7f0000,
    // Every type below FIGHTER (MOON .. MISSION_SATELLITE) except WAYPOINT.
    OBJ_SOLAR_NO_WAYPOINT_MASK = 0xfdff,
};

struct IEngine;

namespace Archetype
{
    // listing 0x91250. All six share one body: return Name.Id (ID_String is a uint).
    COMMON_API unsigned __cdecl GetAsteroidID(IDString const& name);
    COMMON_API unsigned __cdecl GetDynamicAsteroidID(IDString const& name);
    COMMON_API unsigned __cdecl GetEquipmentID(IDString const& name);
    COMMON_API unsigned __cdecl GetShipID(IDString const& name);
    COMMON_API unsigned __cdecl GetSimpleID(IDString const& name);
    COMMON_API unsigned __cdecl GetSolarID(IDString const& name);
}
