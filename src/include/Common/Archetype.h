// The archetype database of Common.dll: ArchDB and the CRootArchetype family (ships, equipment,
// solars, asteroids, ...) that the ini files under DATA are loaded into.
//
// Linked into freelancer.exe; no MSVCP60 strings are exposed through it. See
// docs/re/common_archetype.md.
//
// Retail: Common.dll, Common\Archetype.cpp.

#pragma once

#include "Exports.h"

#include "FLIDMaker.h"
#include "PhyArch.h"

#include <cstddef>

// Taken by CRootArchetype::CreateInstance. Defined in Object.h; declared here so archetypes do
// not have to include the object layer.
struct IEngineInstance;
#include <list>
#include <map>
#include <string>
#include <vector>

struct IFileSystem;

// Defined here rather than in Object.h so that PlayerData (PlayerData.h) can hold a
// std::list<CollisionGroupDesc> without the object layer. GetCollisionGroupDesc writes the id
// and the health.
struct COMMON_API CollisionGroupDesc
{
    // User-declared so that no implicit move members are generated and exported:
    // VC6 had none, and retail exports exactly the copy assignment.
    CollisionGroupDesc& operator=(CollisionGroupDesc const&) = default;

    unsigned short ID;            // +0x00
    unsigned short Pad02;
    float Health;                 // +0x04 relative

    // The operators compare by id only.
    bool operator<(CollisionGroupDesc const& other) const { return ID < other.ID; }
    bool operator>(CollisionGroupDesc const& other) const { return other.ID < ID; }
    bool operator==(CollisionGroupDesc const& other) const { return ID == other.ID; }
    bool operator!=(CollisionGroupDesc const& other) const { return ID != other.ID; }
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
        unsigned short m_NextID;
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
        unsigned short m_NextID;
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
        unsigned short m_NextID;
    };

    COMMON_API bool IsArchGroupID(unsigned short id);
    COMMON_API bool IsEquipID(unsigned short id);
    COMMON_API bool IsShieldEquipID(unsigned short id);
}

// Retail Common.dll exports every member of this STL instantiation (VC6 std::list, 55
// members, imported by name by FreeLancer.exe, Server.dll and rpclocal.dll). The port
// exports the modern MSVC instantiation instead: the definition is in ArchetypeShips.cpp; other modules
// import it through this declaration. It must precede the first use that would implicitly
// instantiate the class, which is why it sits directly after the element type.
#ifndef COMMON_EXPORTS
extern template class COMMON_API std::list<CollisionGroupDesc>;
#endif

class INIReader;

// Holder of a StringAlloc'd (StringCache-interned) string. The original exports only Clear() (no
// class-level export, so no operator=). Clear() stores the StringCache pool's shared empty
// string -- the pointer StringAlloc(null or "") also returns -- so it is defined next to the
// pool in StringCache.cpp.
struct CacheString
{
    char const* Value;

    COMMON_API void Clear();  // retail: clear
};

// A global enum in the original. HP_TYPE_GUN .. HP_TYPE_FREIGHTER_SHIELD_SPECIAL10 come from the
// hp_type name table (63 name/value pairs: "hp_gun" / HP_TYPE_GUN, "hp_shield_generator" /
// HP_TYPE_SHIELD_GENERATOR, ...).
// The first four appear in no table entry: they are the fixed returns of the GetHPType()
// overrides, and their names say only which override returns them: HP_TYPE_NONE from
// CEquipmentArchetype's base and the out-of-range arm of every GetHPTypeByIndex,
// HP_TYPE_COMMODITY from CCommodityArchetype, HP_TYPE_INTERNAL from the internally mounted
// family (power, engine, armor, scanner, tractor, repair droid, repair kit, shield battery),
// HP_TYPE_MUNITION from CMunitionArchetype / CMineArchetype.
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

    // The class type each archetype's GetClassType() answers.
    enum AClassType
    {
        A_CLASS_ROOT = 0,
        A_CLASS_EQ_OBJ = 1,
        A_CLASS_SOLAR = 2,
        A_CLASS_SHIP = 3,
        A_CLASS_ASTEROID = 4,
        A_CLASS_DYNAMIC_ASTEROID = 5,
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

    // Callback for the Enum* functions: Enumerate() is called once per record; return true to
    // continue. The method name is the port's.
    struct CArchEnumeratorArchetype  // retail: ArchEnumerator
    {
        virtual bool Enumerate(CRootArchetype* record) = 0;
    };

    // The client archetype companion a CRootArchetype holds (Companion), implemented in
    // freelancer.exe (Client\cmn\CliArch.cpp in the original). The method names are the port's.
    // See docs/re/freelancer_cliobj.md.
    struct ICliObj
    {
        virtual void AddRef() = 0;
        virtual void Release() = 0;
        virtual bool Read(INIReader* reader) = 0;
        virtual void ReadLODSection(INIReader* reader) = 0;
        virtual void Redefine(ICliObj* donor) = 0;
        virtual void Bind(CRootArchetype* record) = 0;
        virtual void FreeResources() = 0;
        virtual void Inherit(ICliObj* donor) = 0;
        virtual unsigned long Load(int loadMode) = 0;
        virtual ~ICliObj() {}
        virtual void RealizeMaterials() = 0;
        virtual void ReleaseResources() = 0;
        virtual void LoadHitEffects(unsigned arg) = 0;
        virtual void ReleaseHitEffects() = 0;
    };

    // Calls into a CRootArchetype's companion; a null companion is skipped.
    void CliObjFreeResources(ICliObj* companion);
    void CliObjInherit(ICliObj* companion, ICliObj* donor);
    unsigned long CliObjLoad(ICliObj* companion, int loadMode);

    // The common part of every archetype record: INI read, copy, mesh and surface load and
    // release, and the client companion.
    struct COMMON_API CRootArchetype  // retail: Root
    {
    public:
        explicit CRootArchetype(ICliObj* companion = nullptr);
        virtual ~CRootArchetype();

        // User-declared in the original: clears the three string members, builds an empty
        // surfaces map and then runs operator=. The leaf copy constructors are the
        // compiler-generated memberwise ones that call it.
        CRootArchetype(CRootArchetype const& other);

        // Reached from the "inherit=" donor copy of LoadShips / LoadSolar through
        // CEqObjArchetype::operator=. Returns CRootArchetype const&, as the original does.
        CRootArchetype const& operator=(CRootArchetype const& other);

        // Reads one key of the current section; true when the key was taken.
        virtual bool Read(INIReader& reader);  // retail: read

        virtual void Redefine(CRootArchetype const& other);  // retail: redefine

        // Loads the mesh through LoadMesh(DAArchetype) into EngineIndex, then
        // PhyArch::LoadSurfaces unless the extension is .sph. Increments LoadCount.
        virtual bool Load();  // retail: load

        virtual AClassType GetClassType() const;  // retail: get_class_type

        bool IsLoaded() const;  // retail: is_loaded
        long GetEngineIndex() const { return EngineIndex; }  // retail: get_engine_index
        int GetScriptIndex() const { return AnimIndex; }  // retail: get_script_index
        unsigned GetID() const { return Nickname.ID; }  // retail: get_id
        void AddRef();
        int Release();
        int GetRef() const;
        PhyArch::Part const* GetPhyPart(unsigned partID) const;  // retail: get_phy_part
        // Creates an engine instance of the mesh. Pass an EngineObject* as engineInstance;
        // nullptr gives the instance its own identity (CNonPhys). Mesh not loaded: error
        // dump, -1.
        long CreateInstance(IEngineInstance* engineInstance) const;  // retail: create_instance

        ICliObj* Companion;
        IDString Nickname;
        CacheString DAArchetype;
        unsigned ObjectType;                // OBJECT_TYPE bits
        int IDsName;
        int IDsInfo;
        float HitPts;                       // default 100
        float Mass;                         // default 1
        IDString ExplosionArch;
        float ExplosionResistance;          // default 1
        float RotationInertiaX;
        float RotationInertiaY;
        float RotationInertiaZ;
        bool HasRotationInertia;
        bool PhantomPhysics;
        int LoadCount;                      // AddRef/Release and load attempts
        long EngineIndex;                   // -1 = not loaded
        int AnimIndex;
        // The surfaces map PhyArch::LoadSurfaces fills. A modern std::map is smaller than the
        // original's, so the pad keeps the original size and every derived archetype's layout.
        std::map<unsigned int, PhyArch::Part> PhyParts;
        unsigned char PhyPartsPad[0x14 - sizeof(std::map<unsigned int, PhyArch::Part>)];

    protected:
        // Returns false when the mesh is not loaded (it does not load it); otherwise (re)loads
        // the .sur surfaces map, skipped for a .sph mesh path.
        bool InitPhysicalRepresentation();  // retail: init_physical_representation

        virtual void FreeResources();  // retail: free_resources
        // Frees the surfaces map only; EngineIndex, AnimIndex and Companion stay (unlike
        // FreeResources()).
        void FreePhysicalRepresentation();  // retail: free_physical_representation
    };

    // One "shield_link" entry of an eq-obj archetype: the shield archetype, its equip id, the
    // hardpoint and the generator hardpoints. The original exports the default constructor and
    // the memberwise copy constructor, destructor and operator=; the latter three stay implicit.
    struct COMMON_API ShieldLink
    {
        // ShieldArch and Hardpoint cleared, EquipID = SUBOBJ_ID_NONE, empty vector.
        ShieldLink();
        ShieldLink& operator=(ShieldLink const&) = default;

        IDString ShieldArch;                 // value 0
        unsigned short EquipID;               // numbered from CEqObjArchetype::ShieldIDNext
        CacheString Hardpoint;                 // value 1 -- CEShield::Connect
        std::vector<CacheString> GeneratorHps; // values 2+ generator hardpoints
    };

    // One dmg_hp / dmg_obj pair of a CollisionGroup.
    struct COMMON_API DamageObjInfo
    {
        // Clears Hardpoint, then Arch.
        DamageObjInfo();
        // Copies both members. User-provided because the original exports it, and an implicit
        // trivial copy constructor would not be exported.
        DamageObjInfo(DamageObjInfo const& other);
        DamageObjInfo& operator=(DamageObjInfo const&) = default;

        CacheString Hardpoint;
        IDString Arch;

        // The comparisons look at the Arch id only (unsigned); Hardpoint is not compared.
        bool operator<(DamageObjInfo const& other) const;
        bool operator==(DamageObjInfo const& other) const;
        bool operator!=(DamageObjInfo const& other) const;
        bool operator>(DamageObjInfo const& other) const;
    };

    // One "fuse" entry: the fuse id and two floats. Shared by CollisionGroup::Fuses
    // (ReadCollisionGroup) and the separate CEqObjArchetype::Fuses list (CEqObjArchetype::Read);
    // both parse "fuse" the same way.
    struct GroupFuse
    {
        IDString Fuse;
        float StartOffset;       // fuse time the ignition starts at (first number)
        float HitPointThreshold; // hit points at or below which the fuse is lit (second number)
    };

    // The list of DamageObjInfo entries (a class in the original). Shaped like the original's
    // std::list (allocator byte, head, size), with a heap vector where the head sits.
    // CollisionGroup holds two of them, which ArchGroup::ParentDamageObjs / GroupDamageObjs hand
    // out.
    class COMMON_API DamageObjInfoList
    {
    public:
        // An empty list, size 0.
        DamageObjInfoList();
        // Copies every element of other; Count is the number copied.
        DamageObjInfoList(DamageObjInfoList const& other);
        // Frees the elements; Items and Count become null and 0.
        ~DamageObjInfoList();
        // Self-assignment is a no-op; otherwise element-wise assignment.
        DamageObjInfoList& operator=(DamageObjInfoList const& other);

        // Non-const, as in the original. True iff every entry's Hardpoint string is non-empty
        // and its Arch id's low 30 bits are nonzero (true for an empty list).
        bool IsValid();

        unsigned char Allocator;             // the original's list allocator byte; only copied
        std::vector<DamageObjInfo>* Items;   // where the original keeps its head node
        unsigned Count;
    };

    // The same list shape as DamageObjInfoList, over GroupFuse: CollisionGroup::Fuses
    // (ArchGroup::FuseIgnitions). A class in the original, which exports no special members for
    // it; CollisionGroup's own constructor, copy constructor and operator= build, copy and
    // assign the list inline exactly as DamageObjInfoList's do, so it gets the same four members
    // here.
    class FuseIgnitionList
    {
    public:
        FuseIgnitionList();
        FuseIgnitionList(FuseIgnitionList const& other);
        ~FuseIgnitionList();
        FuseIgnitionList& operator=(FuseIgnitionList const& other);

        unsigned char Allocator;           // the original's list allocator byte; only copied
        std::vector<GroupFuse>* Items;    // where the original keeps its head node
        unsigned Count;
    };

    // One [CollisionGroup] section of a ship or solar, chained through Next. The three lists at
    // +0x40 / +0x4c / +0x58 are the list classes above.
    struct COMMON_API CollisionGroup
    {
        CollisionGroup();
        CollisionGroup(CollisionGroup const& other);
        ~CollisionGroup();
        CollisionGroup& operator=(CollisionGroup const& other);

        CollisionGroup* Next;                         // +0x00
        unsigned short ID;                            // +0x04 CollGroupIDMaker
        // +0x06, +0x17 and +0x25..+0x27 are alignment padding: the original's constructor,
        // copy constructor and operator= do not write them and nothing reads them.
        CacheString ObjName;                          // +0x08 obj
        // The "type" values ReadCollisionGroup maps from its name table (named as that table's
        // strings; the default 1 has no name there).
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
        unsigned Type;                                // +0x0C default 1
        int HitPts;                                   // +0x10
        bool Separable;                              // +0x14
        bool DestroyParent;                          // +0x15
        bool RootHealthProxy;                        // +0x16
        float ParentImpulse;                          // +0x18
        float ChildImpulse;                           // +0x1C
        float Mass;                                   // +0x20 default 1
        bool HasRotationInertia;                     // +0x24
        float RotationInertiaX;                       // +0x28
        float RotationInertiaY;                       // +0x2C
        float RotationInertiaZ;                       // +0x30
        IDString SeparationExplosion;                // +0x34
        IDString DebrisType;                         // +0x38
        float ExplosionResistance;                    // +0x3C default 1
        DamageObjInfoList DmgObjs;                    // +0x40 dmg_hp / dmg_obj (ParentDamageObjs)
        DamageObjInfoList GroupDmgObjs;               // +0x4C group_dmg_hp / group_dmg_obj
        FuseIgnitionList Fuses;                       // +0x58 fuse
        unsigned LinkedEquipType;                     // +0x64
        float LinkedEquipHealth;                      // +0x68
    };

    static_assert(sizeof(CollisionGroup) == 0x6c, "CollisionGroup sizeof 0x6c");
    static_assert(offsetof(CollisionGroup, ID) == 0x04, "CollisionGroup+0x04 id");
    static_assert(offsetof(CollisionGroup, ObjName) == 0x08, "CollisionGroup+0x08 obj");
    static_assert(offsetof(CollisionGroup, HitPts) == 0x10, "CollisionGroup+0x10 hit_pts");
    static_assert(offsetof(CollisionGroup, ParentImpulse) == 0x18, "CollisionGroup+0x18 parent_impulse");
    static_assert(offsetof(CollisionGroup, RotationInertiaX) == 0x28, "CollisionGroup+0x28 rotation_inertia");
    static_assert(offsetof(CollisionGroup, DmgObjs) == 0x40, "CollisionGroup+0x40 dmg list");
    static_assert(offsetof(CollisionGroup, GroupDmgObjs) == 0x4c, "CollisionGroup+0x4c group dmg list");
    static_assert(offsetof(CollisionGroup, Fuses) == 0x58, "CollisionGroup+0x58 fuse list");
    static_assert(offsetof(CollisionGroup, LinkedEquipType) == 0x64, "CollisionGroup+0x64 linked_equip");

    // Reads one [CollisionGroup] section and appends it to owner's CollisionGroups chain.
    // LoadShips / LoadSolar only.
    void ReadCollisionGroup(INIReader& reader, CEqObjArchetype* owner, unsigned short groupID);

}

namespace Archetype
{

    // The small-id registry the ArchDB inserts fill: small ids count from 1 in insert order;
    // 0 is no id.
    COMMON_API unsigned short __cdecl LargeIDToSmallID(unsigned largeID);
    COMMON_API unsigned __cdecl SmallIDToLargeID(unsigned short smallID);

    // DecodeType (the OBJECT_TYPE name -> bitmask lookup) is a GLOBAL export in retail
    // (?DecodeType@@YAIPBD@Z) -- declared after this namespace, at the end of this header.

    // ------------------------------------------------------------------------
    // ArchDB stands for the original's per-kind map internals, which are not exported.
    // The per-map teardown (release loop, "%s has %d dangling references" dump, delete) lives
    // in Archetype::Free's per-record callbacks (ArchetypeLoader.cpp); ArchDB::Clear only
    // empties the map.
    // ------------------------------------------------------------------------

    // ArchDB's out-of-line pieces (Archetype.cpp): the three dumps and the small-id
    // registry shared by every map.
    void ArchDBDumpNoNickname(char const* kindName);      // line 0x84
    void ArchDBDumpMiss(unsigned nicknameID);             // line 0x3c
    void ArchDBDumpMiss(IDString const& name);           // line 0x49
    void RegisterLargeID(unsigned largeID);

    // One typed map per record kind. The original keeps a separate std::map per kind, each
    // holding pointers of a single archetype class, so the value type is the record class
    // itself.
    template <typename T>
    class ArchDB
    {
    public:
        // indexIDsIn: whether inserts register small ids (LargeIDToSmallID). The ship, solar,
        // asteroid, dynamic asteroid, equipment, simple and motor maps all do.
        explicit ArchDB(bool indexIDsIn)
            : m_IndexIDs(indexIDsIn)
        {
        }

        ArchDB(ArchDB const&) = delete;
        ArchDB& operator=(ArchDB const&) = delete;

        // A zero nickname id dumps "Loaded '%s' has no nickname" with kindName and returns
        // false. Otherwise the record is inserted; only a new key registers its small id (when
        // m_IndexIDs) and returns true; a duplicate
        // returns false without any dump -- the duplicate handling (warning, redefine, delete)
        // belongs to each loader. Does not take ownership.
        bool Insert(T* record, IDString const& nickname, char const* kindName)
        {
            unsigned const nicknameID = nickname.ID;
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

        // Silent lookup: a miss returns nullptr without a dump.
        T* Find(unsigned nicknameID) const
        {
            typename std::map<unsigned, T*>::const_iterator found = m_Records.find(nicknameID);
            if (found == m_Records.end())
                return nullptr;
            return found->second;
        }
        T* Find(char const* nickname) const { return Find(CreateID(nickname)); }

        // A miss dumps an error, then returns nullptr.
        T* Get(unsigned nicknameID) const
        {
            T* record = Find(nicknameID);
            if (record == nullptr)
                ArchDBDumpMiss(nicknameID);
            return record;
        }
        T* Get(IDString const& name) const
        {
            T* record = Find(name.ID);
            if (record == nullptr)
                ArchDBDumpMiss(name);
            return record;
        }

        // Empties the map. Does not Release / delete records (Archetype::Free does that).
        void Clear() { m_Records.clear(); }

        unsigned Size() const { return (unsigned)m_Records.size(); }

        // 0 when index >= size; otherwise the key of the index-th record in key order.
        // Archetype::GetID uses it.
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

        // Walks values. Does not Clear. fn may delete the record; do not Insert/erase during visit.
        void ForEach(void (*fn)(T* record)) const
        {
            if (fn == nullptr)
                return;
            typename std::map<unsigned, T*>::const_iterator it = m_Records.begin();
            for (; it != m_Records.end(); ++it)
                fn(it->second);
        }

        // The Enum* walk: in key order, enumerator->Enumerate on each record, stopping at the
        // first false. No null check of enumerator, as in the original: it is dereferenced as
        // soon as the map is non-empty.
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
    // Holds each Explosion by value; GetExplosion returns the address of the held value. Not an
    // ArchDB: LoadExplosion inserts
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

    // Max hit points for an archetype by large ID. Checks only the ship, solar and equipment
    // maps, in that order, through ArchDB::Get (error dump on a miss), truncates the found
    // HitPts to int, and answers 1 if all three lookups miss.
    COMMON_API int __cdecl GetArchMaxHitPts(unsigned largeID);

    // Mesh bind: an engine archetype already known under the path's CRC is reused; otherwise
    // the file system is opened and a new engine archetype created. PhyArch surfaces are not
    // loaded here.
    // retail: Load
    COMMON_API bool __cdecl LoadMesh(char const* path, long* engineIndex, int* animIndex);
    // retail: Load
    COMMON_API bool __cdecl LoadMesh(IFileSystem* filesys, long* engineIndex, int* animIndex);

    // Table loaders (ArchetypeLoader.cpp). int = ArchDB insert delta (0 = open fail /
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

// A global export in the original. Maps an OBJECT_TYPE name (e.g. "FIGHTER", "ASTEROID") to its
// bitmask through a fixed 29-entry name table, not a CreateID hash. Unknown name: warning dump,
// 0.
COMMON_API unsigned __cdecl DecodeType(char const* name);

// The OBJECT_TYPE bits DecodeType returns, named as in its table (Archetype::g_ObjectTypes;
// "NONE" is 0). CRootArchetype::ObjectType holds them, CSimple::m_TypeBits copies it, and
// pub::SpaceObj::GetType, pub::GetType and the IObjInspect type query answer it.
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
    OBJ_COUNTERMEASURE = 0x8000000,
    OBJ_LOOT = 0x10000000,
    OBJ_ASTEROID = 0x20000000,
    OBJ_DYNAMIC_ASTEROID = 0x40000000,  // CDynamicAsteroidArchetype::ObjectType
    OBJ_DEBRIS = 0x80000000,            // the type of CClientDebrisGameobj
    // The seven ship types, FIGHTER .. MINING.
    OBJ_SHIP_MASK = 0x7f0000,
    // Every type below FIGHTER (MOON .. MISSION_SATELLITE) except WAYPOINT.
    OBJ_SOLAR_NO_WAYPOINT_MASK = 0xfdff,
};

struct IEngine;

namespace Archetype
{
    // All six share one body in the original: they return name.ID.
    COMMON_API unsigned __cdecl GetAsteroidID(IDString const& name);
    COMMON_API unsigned __cdecl GetDynamicAsteroidID(IDString const& name);
    COMMON_API unsigned __cdecl GetEquipmentID(IDString const& name);
    COMMON_API unsigned __cdecl GetShipID(IDString const& name);
    COMMON_API unsigned __cdecl GetSimpleID(IDString const& name);
    COMMON_API unsigned __cdecl GetSolarID(IDString const& name);
}
