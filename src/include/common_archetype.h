// The archetype database of Common.dll: ArchDB and the Archetype::Root family (ships, equipment,
// solars, asteroids, ...) that the ini files under DATA are loaded into.
//
// Root's constructor is at 0x8fff0, its vftable at 063a11f0. Linked into freelancer.exe; the port
// does not expose MSVCP60 strings through it. See docs/re/common_archetype.md.
//
// Retail: Common.dll, Common\Archetype.cpp.

#pragma once

#include "common_exports.h"

// Common.dll ArchDB + Archetype::Root / EqObj.
// ArchDB: FUN_062fbeb0 insert, FUN_06301640 find. Root: ctor 0x8fff0, vftable 063a11f0.
// Linked into freelancer.exe. Do not expose MSVCP60 strings.
// See docs/re/common_archetype.md.

#include "common_id.h"
#include "common_net.h"     // CommReferrable (second base of Archetype::Ship)
#include "common_phyarch.h"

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

    // sizeof 0x94. fuse stays swallowed (init does not read). docking_sphere is parsed into
    // m_DockingSpheres (see that struct). CollisionGroup parsed.
    struct COMMON_API CEqObjArchetype : public CRootArchetype  // retail: EqObj
    {
    public:
        explicit CEqObjArchetype(ICliObj* companion = nullptr);
        // 0x06291460 (??0EqObj@Archetype@@QAE@ABU01@@Z): user-declared in retail --
        // default-constructs the base and the containers, then runs operator=.
        CEqObjArchetype(CEqObjArchetype const& other);
        virtual ~CEqObjArchetype();

        // ??4EqObj@Archetype@@QAEABU01@ABU01@@Z, backing Ship/Solar "inherit=" (LoadShips
        // 0x062f2d43 / LoadSolar 0x062f383d). Root::operator= for the base, deep-clones the
        // CollisionGroups chain node by node and assigns m_DockingSpheres. Retail never touches
        // m_ShieldIDNext/m_ShieldLinks/m_Fuses/m_Nomad/m_DockingCamera (+0x60/+0x64/+0x74/+0x80/+0x81),
        // and does not free a non-empty destination chain (both callers assign into fresh
        // objects). Returns EqObj const&, as retail's mangled name does.
        CEqObjArchetype const& operator=(CEqObjArchetype const& other);

        virtual bool Read(INIReader& reader);  // retail: read
        // 0x91c60: a single `JMP Archetype::Root::redefine`.
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type

        // retail: get_group_by_id
        CollisionGroup const* GetGroupByID(unsigned short groupID) const;
        // retail: get_group_by_name
        CollisionGroup const* GetGroupByName(CacheString const& name) const;
        bool TraverseGroups(CollisionGroup const*& cursor) const;  // retail: traverse_groups
        bool DockTerminalValid(int index) const;  // retail: dock_terminal_valid
        // 0x06291f00. Archetype-level (not per-instance) group list: clears
        // OutDescs then appends one CollisionGroupDesc per CollisionGroup in the +0x5C
        // chain, each with Health forced to 1.0f -- the archetype has no damage state, so
        // "undamaged" just means every group at full health. See CEqObj::get_collision_
        // group_description (common_cobject.h) for the per-instance, real-health version.
        // retail: get_undamaged_collision_group_list
        bool GetUndamagedCollisionGroupList(std::list<CollisionGroupDesc>& outDescs) const;

        CollisionGroup* m_CollisionGroups;              // +0x5C linked CollisionGroup*
        unsigned short m_ShieldIDNext;              // +0x60 ShieldIdMaker, ctor 0xfff0
        // +0x64 the shield links, a VC6 std::vector<ShieldLink> in retail (allocator byte +0x64,
        // first/last/end +0x68/+0x6c/+0x70; the ctors 062f1350 / 062f1460 store the allocator
        // byte and zero the three pointers, the dtor frees the elements). Same treatment as
        // m_DockingSpheres below: the vector object stands in place, its first word where
        // retail's allocator word is.
#if defined(_ITERATOR_DEBUG_LEVEL) && _ITERATOR_DEBUG_LEVEL == 0
        unsigned char ShieldLinksPad[4];            // +0x62 (iterator debug level 0 only)
#endif
        std::vector<ShieldLink> m_ShieldLinks;      // +0x64 (+0x68 at iterator debug level 0)
        // +0x74 fuse list. Retail is a VC6 std::list<GroupFuse> (allocator byte +0x74, head
        // +0x78 holding a 0x14-byte sentinel, size +0x7c; the ctors store the byte, allocate the
        // sentinel and zero the size, the dtor erases through +0x74), filled by EqObj::read's
        // "fuse" case. The port keeps a heap std::vector<GroupFuse>* in the allocator slot,
        // which the client and the server iterate as a vector; the two words after it are the
        // rest of retail's list and are not used.
        // Consumers: freelancer.exe FUN_00533e10 (EquippedObjScanFuseIgnitions,
        // client_equip_fx.cpp) compares HitPts against these thresholds and ignites the named
        // fuse; Server.dll's EqObj sweep (server_serverequip.cpp) does the same against
        // ServerFuseDB (FUN_06cfd4b0, server_fuse.cpp).
        std::vector<GroupFuse>* m_Fuses;           // +0x74 heap
        unsigned m_FusesHeadSlot;                  // +0x78 retail: the list's head node*
        unsigned m_FusesSize;                      // +0x7c retail: the list's size
        bool m_Nomad;                              // +0x80
        bool m_DockingCamera;                      // +0x81 default true
        struct DockingSphere
        {
            // Retail layout (0x10-byte element pushed by FUN_062fc710 from the stack record
            // EqObj::read builds at .text:062f1898..062f1938): float Radius (+0x00) = value(2);
            // char* HardpointName (+0x04) = value(1), StringAlloc'd then _strlwr'd (e.g.
            // "dockmount01"); char* animName (+0x08) = optional value(3), StringAlloc'd (the
            // dock animation script, e.g. "Sc_open dock4"; cleared when absent); unsigned
            // Type (+0x0C) = value(0) looked up in the PTR_s_berth_063eca00 8-entry table
            // (berth=1, moor_small=3, moor_medium=4, moor_large=5, ring=6, pad=6, jump=7,
            // airlock=8; no match -> 0).
            // Readers: +0x04 -- CEqObj::launch_pos (HardpointPosition, .text:062aa9d5) and
            // Server pub::SpaceObj::GetDockingTarget (.text:06cf9978); +0x08 --
            // CEqObj::init_docking_points (PlayScript, .text:062aaeb4); +0x0C -- Server.
            float radius;
            std::string hardpointName;
            std::string animName;
            unsigned type;
        };
#if defined(_ITERATOR_DEBUG_LEVEL) && _ITERATOR_DEBUG_LEVEL == 0
        // Release: a modern std::vector is three pointers (0xC), so this dword stands where
        // retail's VC6 allocator word is (+0x84) and the vector's first/last/end land on
        // retail's +0x88/+0x8c/+0x90. With iterator debugging the vector carries its own
        // proxy pointer in that dword and is 0x10 itself. Either way EqObj ends at 0x94 and
        // the Solar / Ship offsets below hold in every configuration.
        unsigned char DockingSpheresPad[4];         // +0x84 (Release only)
#endif
        std::vector<DockingSphere> m_DockingSpheres; // +0x84 (Debug) / +0x88 (Release)
    };

    static_assert(sizeof(CEqObjArchetype) == 0x94, "EqObj sizeof 0x94");
    static_assert(offsetof(CEqObjArchetype, m_CollisionGroups) == 0x5C, "EqObj+0x5C CollisionGroup*");
    static_assert(offsetof(CEqObjArchetype, m_ShieldIDNext) == 0x60, "EqObj+0x60 ShieldIDMaker");
    static_assert(offsetof(CEqObjArchetype, m_ShieldLinks) == 0x64 + 4 * (_ITERATOR_DEBUG_LEVEL == 0),
                  "EqObj+0x64 shield_link (the vector's first/last/end at +0x68)");
    static_assert(offsetof(CEqObjArchetype, m_Fuses) == 0x74, "EqObj+0x74 fuse list");
    static_assert(offsetof(CEqObjArchetype, m_Nomad) == 0x80, "EqObj+0x80 nomad");
    static_assert(offsetof(CEqObjArchetype, m_DockingCamera) == 0x81, "EqObj+0x81 docking_camera");

    // Thin: extra fields from Solar ctor 0x93380 / read 0x93470. sizeof 0xAC.
    struct COMMON_API CSolarArchetype : public CEqObjArchetype  // retail: Solar
    {
    public:
        explicit CSolarArchetype(ICliObj* companion = nullptr);
        virtual ~CSolarArchetype();

        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type


        bool m_Destructible;       // +0x94
        float m_SolarRadius;        // +0x98 default 500
        int m_Toughness;            // +0x9C
        CacheString m_OpenAnim;     // +0xA0
        CacheString m_JumpOutHP;    // +0xA4
        IDString m_Loadout;        // +0xA8
    };

    static_assert(sizeof(CSolarArchetype) == 0xAC, "Solar sizeof 0xAC");
    static_assert(offsetof(CSolarArchetype, m_Destructible) == 0x94, "Solar+0x94 destructible");
    static_assert(offsetof(CSolarArchetype, m_SolarRadius) == 0x98, "Solar+0x98 solar_radius");
    static_assert(offsetof(CSolarArchetype, m_Loadout) == 0xA8, "Solar+0xA8 loadout");

    // One element of retail's Ship+0x130 vector -- 0x14 bytes: the HpAttachmentType at +0x00 and a
    // VC6 std::vector<CacheString> at +0x04 (Common.dll .text:062f29b8 strides by 0x14, .text:062f29c4
    // returns element+0x04). The port keeps the same two members with a modern vector.
    struct LegalHPTypes
    {
        LegalHPTypes() : type(HP_TYPE_NONE) {}

        HPAttachmentType type;              // +0x00
        std::vector<CacheString> hardpoints; // +0x04 (retail: 0x10-byte VC6 vector)
    };

    // EqObj + CommReferrable (at +0x94) + named scalars. Retail exports both tables:
    // ??_7Ship@Archetype@@6BEqObj@1@@ and ??_7Ship@Archetype@@6BCommReferrable@@@ (.rdata:06399828,
    // HasVoiceInfo/GetMsgIdPrefix/read_comm_ini_data). Ship::read reaches msg_id_prefix through the
    // CommReferrable subobject's slot 2 (.text:062f2531), and Server.dll
    // pub::TranslateShipToMsgIdPrefix calls its slot 1 at +0x94 (.text:06d5e0e8).
    // retail: Ship
    struct COMMON_API CShipArchetype : public CEqObjArchetype, public CCommReferrable
    {
    public:
        explicit CShipArchetype(ICliObj* companion = nullptr);
        virtual ~CShipArchetype();

        // .rdata:063a08ac, ?MAX_EXHAUST_NOZZLES@Ship@Archetype@@2HB = 9.
        static int const MAX_EXHAUST_NOZZLES;

        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type


        // 0x929a0 ?get_legal_hps@Ship@Archetype@@QBEPBV?$vector@UCacheString@@V?$allocator@UCacheString@@@std@@@std@@W4HpAttachmentType@@@Z
        // (.text:062f29a0): linear scan of the hp_type table for Type, null when the hull declares
        // no hardpoint of that class. Server.dll imports it (IAT .rdata:06d64954) for the
        // "equipment exceeds ship specs" cheat check and for .text:06d5fa41.
        // retail: get_legal_hps
        std::vector<CacheString> const* GetLegalHps(HPAttachmentType type) const;

        CacheString m_BayDoorAnim;                // +0xDC
        CacheString m_HPBaySurface;               // +0xE0
        CacheString m_HPBayExternal;              // +0xE4
        CacheString m_HPTractorSource;            // +0xE8
        int m_IDsInfo1;                           // +0xEC
        int m_IDsInfo2;                           // +0xF0
        int m_IDsInfo3;                           // +0xF4
        int m_ShipClass;                          // +0xF8
        int m_NumExhaustNozzles;                  // +0xFC
        float m_HoldSize;                         // +0x100
        float m_LinearDrag;                       // +0x104
        float m_AngularDragX;                     // +0x108
        float m_AngularDragY;                     // +0x10C
        float m_AngularDragZ;                     // +0x110
        float m_SteeringTorqueX;                  // +0x114
        float m_SteeringTorqueY;                  // +0x118
        float m_SteeringTorqueZ;                  // +0x11C
        float m_NudgeForce;                       // +0x120
        float m_StrafeForce;                      // +0x124
        float m_StrafePowerUsage;                 // +0x128
        float m_MaxBankAngle;                     // +0x12C radians

        // Retail +0x130: a VC6 std::vector of 0x14-byte LegalHPTypes records, filled by the
        // "hp_type" INI directive (.text:062f2549). No retail ABI: a modern std::vector, whose size
        // differs from VC6's 0x10 and between Debug and Release, so the two members after it
        // are not at retail's +0x140/+0x144 and neither they nor sizeof(Ship) are asserted.
        // Every access is by name.
        std::vector<LegalHPTypes> m_LegalHps;     // retail +0x130
        int m_NanobotLimit;                       // retail +0x140
        int m_ShieldBatteryLimit;                 // retail +0x144
    };

    static_assert(offsetof(CShipArchetype, m_BayDoorAnim) == 0xDC, "Ship+0xDC bay_door_anim");
    static_assert(offsetof(CShipArchetype, m_HoldSize) == 0x100, "Ship+0x100 hold_size");
    static_assert(offsetof(CShipArchetype, m_MaxBankAngle) == 0x12C, "Ship+0x12C max_bank_angle");

    // Thin: Root + equipment scalars. sizeof 0x70. Leaf classes for alloc_equip switch.
    struct COMMON_API CEquipmentArchetype : public CRootArchetype  // retail: Equipment
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CEquipmentArchetype& operator=(CEquipmentArchetype const&) = default;

        explicit CEquipmentArchetype(ICliObj* companion = nullptr);

        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        // Base default 0 (unnamed HpAttachmentType value). Overridden by many leaves.
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type
        // Slots 7-9 of retail's Equipment vftable (.rdata:0639988c..06399894).
        // Slot 7 (+0x1c). Base 0x1260 (ICF body `MOV EAX,ECX; RET`): the item is its own loot.
        virtual CEquipmentArchetype* GetLootAppearance();  // retail: get_loot_appearance
        // Slot 8 (+0x20). Base 0xc5390 (ICF body `XOR EAX,EAX; RET`): no cargo pod.
        virtual CCargoPodArchetype* GetPodAppearance();  // retail: get_pod_appearance
        // Slot 9 (+0x24). Base 0x3ba00 (ICF body `XOR AL,AL; RET`); AttachedEquipment says true.
        virtual bool IsAttached() const;  // retail: is_attached

        float m_Volume;                 // +0x5C
        bool m_UseCount;               // +0x60 default true
        int m_UnitsPerContainer;        // +0x64 default 1
        IDString m_TractoredExplosion; // +0x68 tractored_explosion
        bool m_Lootable;               // +0x6C lootable, default true
    };

    static_assert(sizeof(CEquipmentArchetype) == 0x70, "Equipment sizeof 0x70");
    static_assert(offsetof(CEquipmentArchetype, m_Volume) == 0x5C, "Equipment+0x5C volume");
    static_assert(offsetof(CEquipmentArchetype, m_UseCount) == 0x60, "Equipment+0x60 use_count");
    static_assert(offsetof(CEquipmentArchetype, m_UnitsPerContainer) == 0x64, "Equipment+0x64 units_per_container");
    static_assert(offsetof(CEquipmentArchetype, m_TractoredExplosion) == 0x68, "Equipment+0x68 tractored_explosion");
    static_assert(offsetof(CEquipmentArchetype, m_Lootable) == 0x6C, "Equipment+0x6C lootable");

    // sizeof 0x70 same as Equipment. listing ctor 0x94460 / LoadEquipment 0x97c50:
    // Equipment::Equipment then LootCrate vtable; get_class_type 8. No read/load override.
    struct COMMON_API CLootCrateArchetype : public CEquipmentArchetype  // retail: LootCrate
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CLootCrateArchetype& operator=(CLootCrateArchetype const&) = default;

        explicit CLootCrateArchetype(ICliObj* companion = nullptr);
        virtual AClassType GetClassType() const;  // retail: get_class_type
    };

    static_assert(sizeof(CLootCrateArchetype) == 0x70, "CLootCrateArchetype sizeof 0x70");

    // sizeof 0x88. LoadEquipment operator_new / ctor 0x95310. listing AttachedEquipment::read 0x953b0.
    // retail: AttachedEquipment
    struct COMMON_API CAttachedEquipmentArchetype : public CEquipmentArchetype
    {
    public:
        explicit CAttachedEquipmentArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual bool IsAttached() const;  // retail: is_attached

        // Retail Archetype::AttachedEquipment::operator=, one of the "inherit=" shape-copy
        // family driven by Equipment::InheritFrom (FUN_062f3ea0's dispatch).
        CAttachedEquipmentArchetype& operator=(CAttachedEquipmentArchetype const& other);

        IDString m_SeparationExplosion; // +0x70
        IDString m_DebrisType;          // +0x74
        float m_ChildImpulse;            // +0x78
        float m_ParentImpulse;           // +0x7c
        CacheString m_HPChild;           // +0x80  INI HP_child string; not engine bind
        int m_Toughness;                 // +0x84
    };

    static_assert(sizeof(CAttachedEquipmentArchetype) == 0x88, "CAttachedEquipmentArchetype sizeof 0x88");
    static_assert(offsetof(CAttachedEquipmentArchetype, m_SeparationExplosion) == 0x70,
                  "CAttachedEquipmentArchetype+0x70 separation_explosion");
    static_assert(offsetof(CAttachedEquipmentArchetype, m_HPChild) == 0x80, "CAttachedEquipmentArchetype+0x80 HP_child");
    static_assert(offsetof(CAttachedEquipmentArchetype, m_Toughness) == 0x84, "CAttachedEquipmentArchetype+0x84 toughness");

    // sizeof 0xa0. ctor 0x96010. Parent of Gun / MineDropper / CMDropper. listing read 0x960f0.
    struct COMMON_API CLauncherArchetype : public CAttachedEquipmentArchetype  // retail: Launcher
    {
    public:
        explicit CLauncherArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type

        // Retail Archetype::Launcher::operator=, part of the "inherit=" shape-copy family;
        // see Equipment::InheritFrom.
        CLauncherArchetype& operator=(CLauncherArchetype const& other);

        float m_DamagePerFire;              // +0x88
        float m_PowerUsage;                 // +0x8c
        float m_RefireDelay;                // +0x90
        float m_MuzzleVelocity;             // +0x94
        IDString m_ProjectileArchetype;    // +0x98  CELauncher GetEquipment
        CacheString m_UseAnimation;         // +0x9c
    };

    static_assert(sizeof(CLauncherArchetype) == 0xa0, "Launcher sizeof 0xa0");
    static_assert(offsetof(CLauncherArchetype, m_DamagePerFire) == 0x88, "Launcher+0x88 damage_per_fire");
    static_assert(offsetof(CLauncherArchetype, m_ProjectileArchetype) == 0x98,
                  "Launcher+0x98 projectile_archetype");
    static_assert(offsetof(CLauncherArchetype, m_UseAnimation) == 0x9c, "Launcher+0x9c use_animation");

    // sizeof 0x80. CEPower reads Capacity @ +0x70 / m_ThrustCapacity @ +0x78.
    struct COMMON_API CPowerArchetype : public CEquipmentArchetype  // retail: Power
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CPowerArchetype& operator=(CPowerArchetype const&) = default;

        explicit CPowerArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        float m_Capacity;            // +0x70
        float m_ChargeRate;          // +0x74
        float m_ThrustCapacity;      // +0x78
        float m_ThrustChargeRate;    // +0x7c
    };

    static_assert(sizeof(CPowerArchetype) == 0x80, "Power sizeof 0x80");
    static_assert(offsetof(CPowerArchetype, m_Capacity) == 0x70, "Power+0x70 capacity");
    static_assert(offsetof(CPowerArchetype, m_ThrustCapacity) == 0x78, "Power+0x78 thrust_capacity");

    struct COMMON_API CEngineArchetype : public CEquipmentArchetype  // retail: Engine
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CEngineArchetype& operator=(CEngineArchetype const&) = default;

        explicit CEngineArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        // INI keys from Engine::read (0x062950b0).
        float m_ThrustMultiplier;           // +0x70  max_force; GetThrust multiplies by this
        float m_LinearDrag;                 // +0x74  GetLinearDrag returns this; GetCruiseDrag adds CRUISE_DRAG
        float m_PowerDrawFactor;            // +0x78  power_usage; GetPowerDraw multiplies abs(throttle) by this
        float m_CruisePowerUsage;           // +0x7c  cruise_power_usage; GetCruisePowerDraw returns this
        float m_CruiseChargeTime;           // +0x80  cruise_charge_time; EngageCruise seeds the charge timer
        bool m_Indestructible;             // +0x84  indestructible
        float m_ReverseFraction;            // +0x88  reverse_fraction; GetThrust uses ONLY when throttle < 0
    };

    static_assert(sizeof(CEngineArchetype) == 0x8c, "Engine sizeof 0x8c");
    static_assert(offsetof(CEngineArchetype, m_ThrustMultiplier) == 0x70, "Engine+0x70 max_force");
    static_assert(offsetof(CEngineArchetype, m_LinearDrag) == 0x74, "Engine+0x74 linear_drag");
    static_assert(offsetof(CEngineArchetype, m_PowerDrawFactor) == 0x78, "Engine+0x78 power_usage");
    static_assert(offsetof(CEngineArchetype, m_CruisePowerUsage) == 0x7c, "Engine+0x7c cruise_power_usage");
    static_assert(offsetof(CEngineArchetype, m_CruiseChargeTime) == 0x80, "Engine+0x80 cruise_charge_time");
    static_assert(offsetof(CEngineArchetype, m_Indestructible) == 0x84, "Engine+0x84 indestructible");
    static_assert(offsetof(CEngineArchetype, m_ReverseFraction) == 0x88, "Engine+0x88 reverse_fraction");

    struct COMMON_API CArmorArchetype : public CEquipmentArchetype  // retail: Armor
    {
    public:
        explicit CArmorArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        // Retail Archetype::Armor::operator=, part of the
        // "inherit=" shape-copy family -- reused verbatim for RepairDroid/RepairKit/
        // ShieldBattery too (same Equipment+1-field shape); see Equipment::InheritFrom.
        CArmorArchetype& operator=(CArmorArchetype const& other);

        float m_HitPtsScale;   // +0x70  hit_pts_scale, default 1
    };

    static_assert(sizeof(CArmorArchetype) == 0x74, "Armor sizeof 0x74");
    static_assert(offsetof(CArmorArchetype, m_HitPtsScale) == 0x70, "Armor+0x70 hit_pts_scale");

    struct COMMON_API CShieldArchetype : public CAttachedEquipmentArchetype  // retail: Shield
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CShieldArchetype& operator=(CShieldArchetype const&) = default;

        explicit CShieldArchetype(ICliObj* companion = nullptr);
        virtual AClassType GetClassType() const;  // retail: get_class_type
    };

    static_assert(sizeof(CShieldArchetype) == 0x88, "Shield sizeof 0x88");

    // retail: ShieldGenerator
    struct COMMON_API CShieldGeneratorArchetype : public CAttachedEquipmentArchetype
    {
    public:
        explicit CShieldGeneratorArchetype(ICliObj* companion = nullptr);
        // 0xe240 (??0ShieldGenerator@Archetype@@QAE@ABU01@@Z): memberwise, the hp_shield_type
        // array copied into a block of exactly its size (retail's VC6 vector copy ctor).
        CShieldGeneratorArchetype(CShieldGeneratorArchetype const& other);
        // 0xe3c0: Root::operator= and every scalar inline, then the VC6 vector operator= on
        // the hp_shield_type array (capacity kept when it suffices).
        CShieldGeneratorArchetype& operator=(CShieldGeneratorArchetype const& other);
        virtual ~CShieldGeneratorArchetype();
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        int GetNumberOfHPTypes() const;  // retail: get_number_of_hp_types
        HPAttachmentType GetHPTypeByIndex(int index) const;  // retail: get_hp_type_by_index

        unsigned m_HPType;              // +0x88  hp_type (single), default 5 = HP_TYPE_SHIELD_GENERATOR
        IDString m_ShieldType;         // +0x8c  shield_type
        float m_RegenerationRate;       // +0x90
        float m_MaxCapacity;            // +0x94
        float m_ConstantPowerDraw;      // +0x98
        float m_RebuildPowerDraw;       // +0x9c
        float m_OfflineThreshold;       // +0xa0
        float m_OfflineRebuildTime;     // +0xa4
        // +0xa8 the allocator byte of retail's VC6 vector<unsigned> hp_shield_type (+0xa8..+0xb7):
        // read (062f5bc1) and operator= pass +0xa8 as the vector, the ctor stores the byte from a
        // stack allocator and the copy ctor copies it. Zero in the port.
        unsigned char m_HPShieldTypesAllocator;
        // +0xac/+0xb0/+0xb4: malloc'd [begin,end,cap) array of hp_shield_type ids (retail
        // VC6 vector<unsigned>, doubling growth). ~ShieldGenerator frees m_HPShieldTypesBegin.
        unsigned* m_HPShieldTypesBegin;  // +0xac
        unsigned* m_HPShieldTypesEnd;    // +0xb0
        unsigned* m_HPShieldTypesCap;    // +0xb4
    };

    static_assert(sizeof(CShieldGeneratorArchetype) == 0xb8, "CShieldGeneratorArchetype sizeof 0xb8");
    static_assert(offsetof(CShieldGeneratorArchetype, m_HPType) == 0x88, "CShieldGeneratorArchetype+0x88 hp_type");
    static_assert(offsetof(CShieldGeneratorArchetype, m_ShieldType) == 0x8c, "CShieldGeneratorArchetype+0x8c shield_type");
    static_assert(offsetof(CShieldGeneratorArchetype, m_RegenerationRate) == 0x90,
                  "CShieldGeneratorArchetype+0x90 regeneration_rate");
    static_assert(offsetof(CShieldGeneratorArchetype, m_OfflineRebuildTime) == 0xa4,
                  "CShieldGeneratorArchetype+0xa4 offline_rebuild_time");
    static_assert(offsetof(CShieldGeneratorArchetype, m_HPShieldTypesBegin) == 0xac,
                  "CShieldGeneratorArchetype+0xac hp_shield_type array begin");
    static_assert(offsetof(CShieldGeneratorArchetype, m_HPShieldTypesEnd) == 0xb0,
                  "CShieldGeneratorArchetype+0xb0 hp_shield_type array end");
    static_assert(offsetof(CShieldGeneratorArchetype, m_HPShieldTypesCap) == 0xb4,
                  "CShieldGeneratorArchetype+0xb4 hp_shield_type array cap");

    struct COMMON_API CThrusterArchetype : public CAttachedEquipmentArchetype  // retail: Thruster
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CThrusterArchetype& operator=(CThrusterArchetype const&) = default;

        explicit CThrusterArchetype(ICliObj* companion = nullptr);
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        float m_PowerUsage; // +0x88
        float m_MaxThrust;  // +0x8C
    };

    static_assert(sizeof(CThrusterArchetype) == 0x90, "Thruster sizeof 0x90");
    static_assert(offsetof(CThrusterArchetype, m_PowerUsage) == 0x88, "Thruster+0x88 power");
    static_assert(offsetof(CThrusterArchetype, m_MaxThrust) == 0x8C, "Thruster+0x8C thrust");

    struct COMMON_API CGunArchetype : public CLauncherArchetype  // retail: Gun
    {
    public:
        explicit CGunArchetype(ICliObj* companion = nullptr);
        // 0xea00 (??0Gun@Archetype@@QAE@ABU01@@Z): memberwise, the hp_gun_type array copied
        // into a block of exactly its size (retail's VC6 vector copy ctor).
        CGunArchetype(CGunArchetype const& other);
        // 0xebe0: Root::operator= and every scalar inline, then the VC6 vector operator= on the
        // hp_gun_type array (capacity kept when it suffices), then +0xcc / +0xd0.
        CGunArchetype& operator=(CGunArchetype const& other);
        ~CGunArchetype();
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type

        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        float GetMunitionRange() const;  // retail: get_munition_range
        int GetNumberOfHPTypes() const;  // retail: get_number_of_hp_types

        float m_DispersionAngle;            // +0xa0  degrees * 0.01745329
        float m_TurnRate;                   // +0xa4  ctor 15 deg in rad
        float m_AzimuthMin;                 // +0xa8
        float m_AzimuthMax;                 // +0xac
        float m_ElevationMin;               // +0xb0
        float m_ElevationMax;               // +0xb4
        bool m_AzimuthValid;               // +0xb8
        bool m_ElevationValid;             // +0xb9
        bool m_AutoTurret;                 // +0xba
        // +0xbc the allocator byte of retail's VC6 vector<unsigned> hp_gun_type (+0xbc..+0xcb):
        // read (062f65e6) and operator= pass +0xbc as the vector, the ctor stores the byte from a
        // stack allocator and the copy ctor copies it. Zero in the port. Aligned to 4 like the
        // vector object it stands for, so +0xbb stays alignment padding.
        alignas(4) unsigned char m_HPGunTypesAllocator; // +0xbc
        // +0xc0/+0xc4/+0xc8: malloc'd [begin,end,cap) array of hp_gun_type ids (retail
        // VC6 vector<unsigned>, doubling growth). ~Gun frees m_HPGunTypesBegin.
        unsigned* m_HPGunTypesBegin;              // +0xc0
        unsigned* m_HPGunTypesEnd;                // +0xc4
        unsigned* m_HPGunTypesCap;                // +0xc8
        mutable bool m_RangeCached;              // +0xcc  get_munition_range() memoized-flag
        mutable float m_CachedMunitionRange;      // +0xd0  get_munition_range() cached result

        HPAttachmentType GetHPTypeByIndex(int index) const;  // retail: get_hp_type_by_index
    };

    static_assert(sizeof(CGunArchetype) == 0xd4, "Gun sizeof 0xd4");
    static_assert(offsetof(CGunArchetype, m_DispersionAngle) == 0xa0, "Gun+0xa0 dispersion_angle");
    static_assert(offsetof(CGunArchetype, m_TurnRate) == 0xa4, "Gun+0xa4 turn_rate");
    static_assert(offsetof(CGunArchetype, m_AutoTurret) == 0xba, "Gun+0xba auto_turret");
    static_assert(offsetof(CGunArchetype, m_HPGunTypesAllocator) == 0xbc, "Gun+0xbc hp_gun_type allocator");
    static_assert(offsetof(CGunArchetype, m_HPGunTypesBegin) == 0xc0, "Gun+0xc0 hp_gun_type array begin");
    static_assert(offsetof(CGunArchetype, m_HPGunTypesEnd) == 0xc4, "Gun+0xc4 hp_gun_type array end");
    static_assert(offsetof(CGunArchetype, m_HPGunTypesCap) == 0xc8, "Gun+0xc8 hp_gun_type array cap");
    static_assert(offsetof(CGunArchetype, m_RangeCached) == 0xcc, "Gun+0xcc range cached flag");
    static_assert(offsetof(CGunArchetype, m_CachedMunitionRange) == 0xd0, "Gun+0xd0 cached munition range");

    struct COMMON_API CMineDropperArchetype : public CLauncherArchetype  // retail: MineDropper
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CMineDropperArchetype& operator=(CMineDropperArchetype const&) = default;

        explicit CMineDropperArchetype(ICliObj* companion = nullptr);
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type
    };

    static_assert(sizeof(CMineDropperArchetype) == 0xa0, "CMineDropperArchetype sizeof 0xa0");

    // retail: CounterMeasureDropper
    struct COMMON_API CCounterMeasureDropperArchetype : public CLauncherArchetype
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CCounterMeasureDropperArchetype& operator=(CCounterMeasureDropperArchetype const&) = default;

        explicit CCounterMeasureDropperArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        float m_AIRangeSq;   // +0xa0  ai_range, squared on read; default 0
    };

    static_assert(sizeof(CCounterMeasureDropperArchetype) == 0xa4, "CCounterMeasureDropperArchetype sizeof 0xa4");
    static_assert(offsetof(CCounterMeasureDropperArchetype, m_AIRangeSq) == 0xa0,
                  "CCounterMeasureDropperArchetype+0xa0 ai_range^2");

    struct COMMON_API CScannerArchetype : public CEquipmentArchetype  // retail: Scanner
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CScannerArchetype& operator=(CScannerArchetype const&) = default;

        explicit CScannerArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        float m_PowerThreshold;         // +0x70  power_usage, cargo scan power check
        float m_RadarRange;             // +0x74  range, GetRadarRange scan range multiplier
        float m_CargoScanRange;         // +0x78  cargo_scan_range, GetCargoScanRange
    };

    static_assert(sizeof(CScannerArchetype) == 0x7c, "Scanner sizeof 0x7c");

    struct COMMON_API CLightArchetype : public CEquipmentArchetype  // retail: Light
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CLightArchetype& operator=(CLightArchetype const&) = default;

        explicit CLightArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual AClassType GetClassType() const;  // retail: get_class_type

        bool m_AlwaysOn;       // +0x70  always_on, default true
        bool m_DockingLight;   // +0x71  docking_light, default false
    };

    static_assert(sizeof(CLightArchetype) == 0x74, "Light sizeof 0x74");
    static_assert(offsetof(CLightArchetype, m_AlwaysOn) == 0x70, "Light+0x70 always_on");
    static_assert(offsetof(CLightArchetype, m_DockingLight) == 0x71, "Light+0x71 docking_light");

    struct COMMON_API CTractorArchetype : public CEquipmentArchetype  // retail: Tractor
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CTractorArchetype& operator=(CTractorArchetype const&) = default;

        explicit CTractorArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        float m_MaxLength;   // +0x70  max_length, default 0
        float m_ReachSpeed;  // +0x74  reach_speed, default 100.0
    };

    static_assert(sizeof(CTractorArchetype) == 0x78, "Tractor sizeof 0x78");
    static_assert(offsetof(CTractorArchetype, m_MaxLength) == 0x70, "Tractor+0x70 max_length");
    static_assert(offsetof(CTractorArchetype, m_ReachSpeed) == 0x74, "Tractor+0x74 reach_speed");

    struct COMMON_API CCargoPodArchetype : public CAttachedEquipmentArchetype  // retail: CargoPod
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CCargoPodArchetype& operator=(CCargoPodArchetype const&) = default;

        explicit CCargoPodArchetype(ICliObj* companion = nullptr);
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type
    };

    static_assert(sizeof(CCargoPodArchetype) == 0x88, "CargoPod sizeof 0x88");

    // retail: AttachedFXEquip
    struct COMMON_API CAttachedFXEquipArchetype : public CEquipmentArchetype
    {
    public:
        explicit CAttachedFXEquipArchetype(ICliObj* companion = nullptr);
        virtual AClassType GetClassType() const;  // retail: get_class_type

        // Retail Archetype::AttachedFXEquip::operator=, part of the "inherit=" shape-copy
        // family -- reused verbatim for LootCrate too (same bare-Equipment shape); see
        // Equipment::InheritFrom.
        CAttachedFXEquipArchetype& operator=(CAttachedFXEquipArchetype const& other);
    };

    static_assert(sizeof(CAttachedFXEquipArchetype) == 0x70, "CAttachedFXEquipArchetype sizeof 0x70");

    // retail: InternalFXEquip
    struct COMMON_API CInternalFXEquipArchetype : public CEquipmentArchetype
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CInternalFXEquipArchetype& operator=(CInternalFXEquipArchetype const&) = default;

        explicit CInternalFXEquipArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type

        CacheString m_UseAnimation;   // +0x70  use_animation
    };

    static_assert(sizeof(CInternalFXEquipArchetype) == 0x74, "CInternalFXEquipArchetype sizeof 0x74");
    static_assert(offsetof(CInternalFXEquipArchetype, m_UseAnimation) == 0x70, "CInternalFXEquipArchetype+0x70 use_animation");

    struct COMMON_API CRepairDroidArchetype : public CEquipmentArchetype  // retail: RepairDroid
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CRepairDroidArchetype& operator=(CRepairDroidArchetype const&) = default;

        explicit CRepairDroidArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        float m_RepairRate;   // +0x70  repair_rate, default 0
    };

    static_assert(sizeof(CRepairDroidArchetype) == 0x74, "RepairDroid sizeof 0x74");
    static_assert(offsetof(CRepairDroidArchetype, m_RepairRate) == 0x70, "RepairDroid+0x70 repair_rate");

    // retail: CloakingDevice
    struct COMMON_API CCloakingDeviceArchetype : public CAttachedEquipmentArchetype
    {
    public:
        explicit CCloakingDeviceArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type

        // Retail Archetype::CloakingDevice::operator=, part of the "inherit=" shape-copy
        // family; see Equipment::InheritFrom.
        CCloakingDeviceArchetype& operator=(CCloakingDeviceArchetype const& other);

        float m_PowerUsage;      // +0x88  power_usage
        float m_CloakInTime;     // +0x8c  cloakin_time
        float m_CloakOutTime;    // +0x90  cloakout_time
        unsigned m_CloakInFX;    // +0x94  cloakin_fx, CreateID
        unsigned m_CloakOutFX;   // +0x98  cloakout_fx, CreateID
    };

    static_assert(sizeof(CCloakingDeviceArchetype) == 0x9c, "CCloakingDeviceArchetype sizeof 0x9c");
    static_assert(offsetof(CCloakingDeviceArchetype, m_PowerUsage) == 0x88, "CCloakingDeviceArchetype+0x88 power_usage");
    static_assert(offsetof(CCloakingDeviceArchetype, m_CloakOutFX) == 0x98, "CCloakingDeviceArchetype+0x98 cloakout_fx");

    // sizeof 0x7c. listing read 0x94550. get_class_type 0xa.
    struct COMMON_API CCommodityArchetype : public CEquipmentArchetype  // retail: Commodity
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CCommodityArchetype& operator=(CCommodityArchetype const&) = default;

        explicit CCommodityArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        float GetDecayPerSecond() const;  // retail: get_decay_per_second
        // Slot 7, 0x94720: m_LootAppearance (+0x74), or this when there is none.
        virtual CEquipmentArchetype* GetLootAppearance();  // retail: get_loot_appearance
        // Slot 8, 0x94730: m_PodAppearance (+0x78) as stored.
        virtual CCargoPodArchetype* GetPodAppearance();  // retail: get_pod_appearance

        float m_DecayPerSecond;             // +0x70
        CEquipmentArchetype* m_LootAppearance;        // +0x74  GetEquipmentByName; miss → 0
        CCargoPodArchetype* m_PodAppearance;          // +0x78  only if class 9
    };

    static_assert(sizeof(CCommodityArchetype) == 0x7c, "Commodity sizeof 0x7c");
    static_assert(offsetof(CCommodityArchetype, m_DecayPerSecond) == 0x70, "Commodity+0x70 decay_per_second");
    static_assert(offsetof(CCommodityArchetype, m_LootAppearance) == 0x74, "Commodity+0x74 loot_appearance");
    static_assert(offsetof(CCommodityArchetype, m_PodAppearance) == 0x78, "Commodity+0x78 pod_appearance");

    // sizeof 0x74. listing read 0x94d60 shared with ShieldBattery.
    struct COMMON_API CRepairKitArchetype : public CEquipmentArchetype  // retail: RepairKit
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CRepairKitArchetype& operator=(CRepairKitArchetype const&) = default;

        explicit CRepairKitArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type
        // Slot 7, 0x94e30 (one body for RepairKit and ShieldBattery): m_LootAppearance (+0x70),
        // or this when there is none.
        virtual CEquipmentArchetype* GetLootAppearance();  // retail: get_loot_appearance

        CEquipmentArchetype* m_LootAppearance;        // +0x70
    };

    static_assert(sizeof(CRepairKitArchetype) == 0x74, "RepairKit sizeof 0x74");
    static_assert(offsetof(CRepairKitArchetype, m_LootAppearance) == 0x70, "RepairKit+0x70 loot_appearance");

    struct COMMON_API CShieldBatteryArchetype : public CEquipmentArchetype  // retail: ShieldBattery
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CShieldBatteryArchetype& operator=(CShieldBatteryArchetype const&) = default;

        explicit CShieldBatteryArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type
        // Slot 7, 0x94e30 (one body for RepairKit and ShieldBattery): m_LootAppearance (+0x70),
        // or this when there is none.
        virtual CEquipmentArchetype* GetLootAppearance();  // retail: get_loot_appearance

        CEquipmentArchetype* m_LootAppearance;        // +0x70
    };

    static_assert(sizeof(CShieldBatteryArchetype) == 0x74, "ShieldBattery sizeof 0x74");
    static_assert(offsetof(CShieldBatteryArchetype, m_LootAppearance) == 0x70,
                  "ShieldBattery+0x70 loot_appearance");

    // sizeof 0x70 same as Equipment; get_class_type 0x1d.
    // retail: TradeLaneEquip
    struct COMMON_API CTradeLaneEquipArchetype : public CEquipmentArchetype
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CTradeLaneEquipArchetype& operator=(CTradeLaneEquipArchetype const&) = default;

        explicit CTradeLaneEquipArchetype(ICliObj* companion = nullptr);
        virtual AClassType GetClassType() const;  // retail: get_class_type
    };

    static_assert(sizeof(CTradeLaneEquipArchetype) == 0x70, "CTradeLaneEquipArchetype sizeof 0x70");

    // sizeof 0x80. Base of Munition / Mine / CounterMeasure. listing read 0x96de0.
    struct COMMON_API CProjectileArchetype : public CEquipmentArchetype  // retail: Projectile
    {
    public:
        explicit CProjectileArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        // Slot 7, 0x96f90: m_LootAppearance (+0x7c), or this when there is none.
        virtual CEquipmentArchetype* GetLootAppearance();  // retail: get_loot_appearance

        // Retail Archetype::Projectile::operator=. Not used by FUN_062f3ea0's dispatch
        // (Munition/Mine/CounterMeasure::operator= each inline it), but a real retail symbol.
        CProjectileArchetype& operator=(CProjectileArchetype const& other);

        float m_Lifetime;                   // +0x70
        float m_OwnerSafeTime;              // +0x74  default -1
        bool m_RequiresAmmo;               // +0x78
        bool m_ForceGunOri;                // +0x79
        CEquipmentArchetype* m_LootAppearance;        // +0x7c
    };

    static_assert(sizeof(CProjectileArchetype) == 0x80, "Projectile sizeof 0x80");
    static_assert(offsetof(CProjectileArchetype, m_Lifetime) == 0x70, "Projectile+0x70 lifetime");
    static_assert(offsetof(CProjectileArchetype, m_RequiresAmmo) == 0x78, "Projectile+0x78 requires_ammo");
    static_assert(offsetof(CProjectileArchetype, m_LootAppearance) == 0x7c, "Projectile+0x7c loot_appearance");

    // sizeof 0xb0. listing read 0x97090. load 0x97450 (empty DA_archetype → BEAM_ARCH).
    struct COMMON_API CMunitionArchetype : public CProjectileArchetype  // retail: Munition
    {
    public:
        explicit CMunitionArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual bool Load();  // retail: load
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        // BEAM_ARCH_INDEX (protected, below; export ordinal 1223, .data 0x063ecd20, initially
        // -1) is the lazily-filled, non-const cache of the "BEAM_ARCH" compound archetype
        // handle that these load and free.
        static void LoadBeamArchIdx();
        static void FreeBeamArchIdx();

        // Seeker values, from the "seeker" key's tokens (Munition::read).
        enum : unsigned
        {
            SEEKER_NONE = 0,
            SEEKER_DUMB = 1,
            SEEKER_LOCK = 2,
        };

        bool IsGuided() const { return m_Seeker != SEEKER_NONE; }  // retail: is_guided

        // Retail Archetype::Munition::operator=, part of the "inherit=" shape-copy family;
        // see Equipment::InheritFrom.
        CMunitionArchetype& operator=(CMunitionArchetype const& other);

        float m_HullDamage;                 // +0x80  damage / hull_damage
        float m_EnergyDamage;               // +0x84
        IDString m_WeaponType;             // +0x88
        IDString m_Motor;                  // +0x8c
        unsigned m_Seeker;                  // +0x90  SEEKER_NONE / SEEKER_DUMB / SEEKER_LOCK
        float m_TimeToLock;                 // +0x94
        float m_SeekerRange;                // +0x98
        float m_SeekerFovCos;               // +0x9c  cos(deg * 0.01745329), default 1
        float m_MaxAngularVelocity;         // +0xa0  default 100
        float m_DetonationDistSq;           // +0xa4  dist * dist
        unsigned m_HPType;                  // +0xa8  PTR_s_hp_gun table, default 4
        bool m_CruiseDisruptor;            // +0xac

    protected:
        // Protected in retail: ?free_resources@Munition@Archetype@@MAEXXZ (MAE) and
        // ?BEAM_ARCH_INDEX@Munition@Archetype@@1JA (1 = protected static).
        virtual void FreeResources();  // retail: free_resources
        static long s_BeamArchIndex;  // retail: BEAM_ARCH_INDEX

        // ShieldGenerator::get_hp_type_by_index (062f5e40) reads its default table
        // DAT_063ecc98[0..0x22]; entry 0x22 is one past the 34-dword table and lands on
        // BEAM_ARCH_INDEX (.data 063ecd20), which retail returns as the hp type.
        friend struct CShieldGeneratorArchetype;
    };

    static_assert(sizeof(CMunitionArchetype) == 0xb0, "Munition sizeof 0xb0");
    static_assert(offsetof(CMunitionArchetype, m_HullDamage) == 0x80, "Munition+0x80 hull_damage");
    static_assert(offsetof(CMunitionArchetype, m_Seeker) == 0x90, "Munition+0x90 seeker");
    static_assert(offsetof(CMunitionArchetype, m_HPType) == 0xa8, "Munition+0xa8 hp_type");

    struct COMMON_API CMineArchetype : public CProjectileArchetype  // retail: Mine
    {
    public:
        explicit CMineArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        // Retail Archetype::Mine::operator=, part of the "inherit=" shape-copy family; see
        // Equipment::InheritFrom.
        CMineArchetype& operator=(CMineArchetype const& other);

        float m_LinearDrag;                 // +0x80
        float m_DetonationDist;             // +0x84  not squared
        float m_SeekDist;                   // +0x88
        float m_Acceleration;               // +0x8c  default -1
        float m_TopSpeed;                   // +0x90  default 40
    };

    static_assert(sizeof(CMineArchetype) == 0x94, "Mine sizeof 0x94");
    static_assert(offsetof(CMineArchetype, m_LinearDrag) == 0x80, "Mine+0x80 linear_drag");
    static_assert(offsetof(CMineArchetype, m_TopSpeed) == 0x90, "Mine+0x90 top_speed");

    // retail: CounterMeasure
    struct COMMON_API CCounterMeasureArchetype : public CProjectileArchetype
    {
    public:
        explicit CCounterMeasureArchetype(ICliObj* companion = nullptr);
        virtual bool Read(INIReader& reader);  // retail: read
        virtual void Redefine(CRootArchetype const& other);  // retail: redefine
        virtual AClassType GetClassType() const;  // retail: get_class_type
        virtual HPAttachmentType GetHPType() const;  // retail: get_hp_type

        // Retail Archetype::CounterMeasure::operator=, part of the "inherit=" shape-copy
        // family; see Equipment::InheritFrom.
        CCounterMeasureArchetype& operator=(CCounterMeasureArchetype const& other);

        float m_LinearDrag;                 // +0x80
        float m_Range;                      // +0x84
        int m_DiversionPctg;                // +0x88  _ftol of diversion_pctg
    };

    static_assert(sizeof(CCounterMeasureArchetype) == 0x8c, "CounterMeasure sizeof 0x8c");
    static_assert(offsetof(CCounterMeasureArchetype, m_LinearDrag) == 0x80, "CounterMeasure+0x80 linear_drag");
    static_assert(offsetof(CCounterMeasureArchetype, m_DiversionPctg) == 0x88,
                  "CounterMeasure+0x88 diversion_pctg");

    // Root + 3 floats. listing LoadAsteroids operator_new(0x68). Not Equipment.
    struct COMMON_API CAsteroidArchetype : public CRootArchetype  // retail: Asteroid
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CAsteroidArchetype& operator=(CAsteroidArchetype const&) = default;

        explicit CAsteroidArchetype(ICliObj* companion = nullptr);

        virtual bool Read(INIReader& reader);  // retail: read
        virtual AClassType GetClassType() const;  // retail: get_class_type


        float GetDetectRadius() const { return m_DetectRadius; }  // retail: get_detect_radius
        float GetRechargeTime() const { return m_RechargeTime; }  // retail: get_recharge_time
        float GetOffsetDist() const { return m_ExplosionOffset; }  // retail: get_offset_dist

        float m_DetectRadius;       // +0x5C default 25
        float m_ExplosionOffset;    // +0x60 default 0
        float m_RechargeTime;       // +0x64 default 1000
    };

    static_assert(sizeof(CAsteroidArchetype) == 0x68, "Asteroid sizeof 0x68");
    static_assert(offsetof(CAsteroidArchetype, m_DetectRadius) == 0x5C, "Asteroid+0x5C detect_radius");
    static_assert(offsetof(CAsteroidArchetype, m_ExplosionOffset) == 0x60, "Asteroid+0x60 explosion_offset");
    static_assert(offsetof(CAsteroidArchetype, m_RechargeTime) == 0x64, "Asteroid+0x64 recharge_time");

    // Root only. ctor 0x9a090 sets m_ObjectType 0x40000000. sizeof 0x5C.
    struct COMMON_API CDynamicAsteroidArchetype : public CRootArchetype  // retail: DynamicAsteroid
    {
    public:
        // User-declared so that no implicit move assignment is generated and exported (VC6
        // had none); retail's is the memberwise one, exactly what this defaults to.
        CDynamicAsteroidArchetype& operator=(CDynamicAsteroidArchetype const&) = default;

        explicit CDynamicAsteroidArchetype(ICliObj* companion = nullptr);
        // 0x9a0b0: `return Root::read(Reader) != false`.
        virtual bool Read(INIReader& reader);  // retail: read
        virtual AClassType GetClassType() const;  // retail: get_class_type
    };

    static_assert(sizeof(CDynamicAsteroidArchetype) == 0x5C, "DynamicAsteroid sizeof 0x5C");

    // Not Root. LoadEquipment [Motor] operator_new(0x14). Vtable slot 0 = read, not dtor.
    struct MotorData
    {
    public:
        MotorData();
        // Retail vtable 063a1ecc: slot 0 read (062f7b00), slot 1 redefine (062f7ba0).
        bool Read(INIReader& reader);
        void Redefine(MotorData const& other);

        unsigned m_VtableUnused;    // +0x00
        IDString m_Nickname;       // +0x04
        float m_Delay;              // +0x08 default 0
        float m_Accel;              // +0x0C default 15
        float m_Lifetime;           // +0x10 default 1.5
    };

    // effect = CreateID + optional strength (default -1). Retail VC6 list at Explosion+0x20.
    struct ExplosionEffect
    {
        IDString fx;
        float strength;
    };

    // debris_type = CreateID + optional int stored as float. Retail vector at +0x50, stride 8.
    struct ExplosionDebrisType
    {
        IDString debris;
        float count;
    };

    // Not Root. Retail sizeof 0x60 inline in map node DAT_063fcf40. Port: heap + MSVC vectors.
    // ctor 0xab730 / read 0xab7c0 / reset 0xabb30. process table DAT_063ed218.
    struct COMMON_API Explosion
    {
    public:
        // 0xab730 (??0Explosion@Archetype@@QAE@ABUID_String@@@Z): copies the
        // nickname, then the same defaults reset() stores, with empty containers.
        explicit Explosion(IDString const& inNickname);
        // User-declared so that no implicit move members are generated and exported: VC6 had
        // none, and retail exports exactly the memberwise copy ctor, dtor and this.
        Explosion& operator=(Explosion const&) = default;
        void Reset();  // retail: reset

        // Process values, from the "process" key's tokens (Explosion::read).
        enum : unsigned
        {
            PROCESS_SHATTER = 0,
            PROCESS_DISAPPEAR = 1,
            PROCESS_NONE = 2,
        };
        bool Read(INIReader& reader);  // retail: read

        IDString m_Nickname;                          // +0x00
        float m_Radius;                                // +0x04
        float m_Impulse;                               // +0x08
        float m_HullDamage;                            // +0x0C
        float m_EnergyDamage;                          // +0x10
        unsigned m_Process;                            // +0x14 default PROCESS_DISAPPEAR
        float m_Lifetime;                              // +0x18
        float m_LifetimeMax;                           // +0x1C default 10000
        std::vector<ExplosionEffect> m_Effects;       // retail list +0x20
        int m_NumChildPieces;                          // +0x2C
        float m_DebrisImpulse;                         // +0x30 default 5
        float m_InnardsDebrisStartTime;                // +0x34 default -1
        float m_InnardsDebrisNum;                      // +0x38
        float m_InnardsDebrisRadius;                   // +0x3C
        std::vector<unsigned> m_InnardsDebrisObjects;  // retail vector +0x40 of CreateID
        std::vector<ExplosionDebrisType> m_DebrisTypes; // retail vector +0x50
    };

    static_assert(sizeof(MotorData) == 0x14, "MotorData sizeof 0x14");
    static_assert(offsetof(MotorData, m_Nickname) == 0x04, "Motor+0x04 nickname");
    static_assert(offsetof(MotorData, m_Delay) == 0x08, "Motor+0x08 delay");
    static_assert(offsetof(MotorData, m_Accel) == 0x0C, "Motor+0x0C accel");
    static_assert(offsetof(MotorData, m_Lifetime) == 0x10, "Motor+0x10 lifetime");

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
