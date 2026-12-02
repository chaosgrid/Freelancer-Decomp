// The archetype base: Archetype::Root, the ArchDB id-to-archetype lookup and the typed Get / Enum
// wrappers.
//
// Root is the common part of every archetype record (INI read, copy, mesh and surface load and
// release, companion object). The per-class leaves are in common_archetype_ships.cpp,
// _equipment.cpp, _weapons.cpp and _misc.cpp; the table loaders are in common_archetypeloader.cpp.
// Also holds DecodeType and Archetype::GetId / GetIdCount, which dispatch on the class type.
//
// Retail: Common.dll, Common\Archetype.cpp.

#include "Common/Archetype.h"
#include "Archetypes/common_archetype_internal.h"

#include "Common/Object.h" // CollisionGroupDesc (get_undamaged_collision_group_list)
#include "Common/Fuse.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/PhyArch.h"
#include "Common/Universe.h"
#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "ReadFile/ReadFile.h"

#include <cstddef>
#include <list>
#include <map>
#include <math.h>
#include <memory>
#include <stdlib.h>
#include <string.h>
#include <vector>

namespace Archetype
{
    namespace
    {

        // PTR_s_hp_gun_063eca40 (.data:063eca40..063ecc37, stride 8, 63 entries): name/value
        // pairs for HpAttachmentType 4..0x42. Munition miss -> 4 (hp_gun); Gun hp_gun_type
        // miss -> skip the push (not default 4).
        struct HPTypeEntry
        {
            char const* text;
            unsigned value;
        };

        HPTypeEntry const* HPTypeTable(unsigned* outCount)
        {
            static HPTypeEntry const TABLE[] = {
                {"hp_gun", HP_TYPE_GUN},
                {"hp_shield_generator", HP_TYPE_SHIELD_GENERATOR},
                {"hp_fighter_shield_generator", HP_TYPE_FIGHTER_SHIELD_GENERATOR},
                {"hp_elite_shield_generator", HP_TYPE_ELITE_SHIELD_GENERATOR},
                {"hp_freighter_shield_generator", HP_TYPE_FREIGHTER_SHIELD_GENERATOR},
                {"hp_thruster", HP_TYPE_THRUSTER},
                {"hp_torpedo", HP_TYPE_TORPEDO},
                {"hp_mine_dropper", HP_TYPE_MINE_DROPPER},
                {"hp_turret", HP_TYPE_TURRET},
                {"hp_countermeasure_dropper", HP_TYPE_COUNTERMEASURE_DROPPER},
                {"hp_cargo_pod", HP_TYPE_CARGO_POD},
                {"hp_gun_special_1", HP_TYPE_GUN_SPECIAL1},
                {"hp_gun_special_2", HP_TYPE_GUN_SPECIAL2},
                {"hp_gun_special_3", HP_TYPE_GUN_SPECIAL3},
                {"hp_gun_special_4", HP_TYPE_GUN_SPECIAL4},
                {"hp_gun_special_5", HP_TYPE_GUN_SPECIAL5},
                {"hp_gun_special_6", HP_TYPE_GUN_SPECIAL6},
                {"hp_gun_special_7", HP_TYPE_GUN_SPECIAL7},
                {"hp_gun_special_8", HP_TYPE_GUN_SPECIAL8},
                {"hp_gun_special_9", HP_TYPE_GUN_SPECIAL9},
                {"hp_gun_special_10", HP_TYPE_GUN_SPECIAL10},
                {"hp_turret_special_1", HP_TYPE_TURRET_SPECIAL1},
                {"hp_turret_special_2", HP_TYPE_TURRET_SPECIAL2},
                {"hp_turret_special_3", HP_TYPE_TURRET_SPECIAL3},
                {"hp_turret_special_4", HP_TYPE_TURRET_SPECIAL4},
                {"hp_turret_special_5", HP_TYPE_TURRET_SPECIAL5},
                {"hp_turret_special_6", HP_TYPE_TURRET_SPECIAL6},
                {"hp_turret_special_7", HP_TYPE_TURRET_SPECIAL7},
                {"hp_turret_special_8", HP_TYPE_TURRET_SPECIAL8},
                {"hp_turret_special_9", HP_TYPE_TURRET_SPECIAL9},
                {"hp_turret_special_10", HP_TYPE_TURRET_SPECIAL10},
                {"hp_torpedo_special_1", HP_TYPE_TORPEDO_SPECIAL1},
                {"hp_torpedo_special_2", HP_TYPE_TORPEDO_SPECIAL2},
                {"hp_fighter_shield_special_1", HP_TYPE_FIGHTER_SHIELD_SPECIAL1},
                {"hp_fighter_shield_special_2", HP_TYPE_FIGHTER_SHIELD_SPECIAL2},
                {"hp_fighter_shield_special_3", HP_TYPE_FIGHTER_SHIELD_SPECIAL3},
                {"hp_fighter_shield_special_4", HP_TYPE_FIGHTER_SHIELD_SPECIAL4},
                {"hp_fighter_shield_special_5", HP_TYPE_FIGHTER_SHIELD_SPECIAL5},
                {"hp_fighter_shield_special_6", HP_TYPE_FIGHTER_SHIELD_SPECIAL6},
                {"hp_fighter_shield_special_7", HP_TYPE_FIGHTER_SHIELD_SPECIAL7},
                {"hp_fighter_shield_special_8", HP_TYPE_FIGHTER_SHIELD_SPECIAL8},
                {"hp_fighter_shield_special_9", HP_TYPE_FIGHTER_SHIELD_SPECIAL9},
                {"hp_fighter_shield_special_10", HP_TYPE_FIGHTER_SHIELD_SPECIAL10},
                {"hp_elite_shield_special_1", HP_TYPE_ELITE_SHIELD_SPECIAL1},
                {"hp_elite_shield_special_2", HP_TYPE_ELITE_SHIELD_SPECIAL2},
                {"hp_elite_shield_special_3", HP_TYPE_ELITE_SHIELD_SPECIAL3},
                {"hp_elite_shield_special_4", HP_TYPE_ELITE_SHIELD_SPECIAL4},
                {"hp_elite_shield_special_5", HP_TYPE_ELITE_SHIELD_SPECIAL5},
                {"hp_elite_shield_special_6", HP_TYPE_ELITE_SHIELD_SPECIAL6},
                {"hp_elite_shield_special_7", HP_TYPE_ELITE_SHIELD_SPECIAL7},
                {"hp_elite_shield_special_8", HP_TYPE_ELITE_SHIELD_SPECIAL8},
                {"hp_elite_shield_special_9", HP_TYPE_ELITE_SHIELD_SPECIAL9},
                {"hp_elite_shield_special_10", HP_TYPE_ELITE_SHIELD_SPECIAL10},
                {"hp_freighter_shield_special_1", HP_TYPE_FREIGHTER_SHIELD_SPECIAL1},
                {"hp_freighter_shield_special_2", HP_TYPE_FREIGHTER_SHIELD_SPECIAL2},
                {"hp_freighter_shield_special_3", HP_TYPE_FREIGHTER_SHIELD_SPECIAL3},
                {"hp_freighter_shield_special_4", HP_TYPE_FREIGHTER_SHIELD_SPECIAL4},
                {"hp_freighter_shield_special_5", HP_TYPE_FREIGHTER_SHIELD_SPECIAL5},
                {"hp_freighter_shield_special_6", HP_TYPE_FREIGHTER_SHIELD_SPECIAL6},
                {"hp_freighter_shield_special_7", HP_TYPE_FREIGHTER_SHIELD_SPECIAL7},
                {"hp_freighter_shield_special_8", HP_TYPE_FREIGHTER_SHIELD_SPECIAL8},
                {"hp_freighter_shield_special_9", HP_TYPE_FREIGHTER_SHIELD_SPECIAL9},
                {"hp_freighter_shield_special_10", HP_TYPE_FREIGHTER_SHIELD_SPECIAL10},
            };
            if (outCount != nullptr)
                *outCount = sizeof(TABLE) / sizeof(TABLE[0]);
            return TABLE;
        }
    }

    // Helpers shared with the other Archetype TUs (common_archetype_ships / _equipment /
    // _weapons / _misc.cpp); declared in common_archetype_internal.h.
    namespace CmnArchetype
    {
        CEquipmentArchetype* LookupLootAppearance(char const* name)
        {
            IDString key;
            key.m_ID = CreateID(name);
            return GetEquipmentByName(key);
        }

        // The linear walk every hp-type key inlines (Ship::read, Gun::read, Munition::read):
        // DACOM.DLL stricmp against each name, first match wins.
        bool TryLookupHPType(char const* name, unsigned* outValue)
        {
            unsigned count = 0;
            HPTypeEntry const* table = HPTypeTable(&count);
            unsigned index = 0;
            for (; index < count; ++index)
            {
                if (CallDacomStricmp(name, table[index].text) == 0)
                {
                    *outValue = table[index].value;
                    return true;
                }
            }
            return false;
        }

        bool ReadLootAppearance(INIReader& reader, CEquipmentArchetype*& out)
        {
            if (!reader.IsValue("loot_appearance"))
                return false;
            out = LookupLootAppearance(reader.GetValueString());
            return true;
        }

        // The hp-type arrays of ShieldGenerator (+0xa8) and Gun (+0xbc) are retail VC6
        // vector<unsigned>s {allocator byte, first, last, end}; the port keeps the three
        // pointers as a malloc'd block (the owners' destructors free it).

        // The VC6 vector copy constructor (inlined in the ShieldGenerator and Gun copy ctors):
        // a block of exactly size() elements -- an empty source still gets a block.
        void CopyConstructHPTypes(unsigned*& begin, unsigned*& end, unsigned*& cap,
                                  unsigned const* srcBegin, unsigned const* srcEnd)
        {
            unsigned const count = srcBegin == nullptr ? 0 : (unsigned)(srcEnd - srcBegin);
            begin = static_cast<unsigned*>(malloc(count * sizeof(unsigned)));
            unsigned index = 0;
            for (; index < count; ++index)
                begin[index] = srcBegin[index];
            end = begin + count;
            cap = end;
        }

        // The VC6 vector operator= (inlined in ShieldGenerator / Gun operator=); the caller skips
        // it for the same vector. Within capacity the elements are overwritten in place (retail's
        // two in-place cases leave the same state); otherwise a block of exactly n is allocated.
        void AssignHPTypes(unsigned*& begin, unsigned*& end, unsigned*& cap,
                           unsigned const* srcBegin, unsigned const* srcEnd)
        {
            unsigned const count = srcBegin == nullptr ? 0 : (unsigned)(srcEnd - srcBegin);
            unsigned const capacity = begin == nullptr ? 0 : (unsigned)(cap - begin);
            if (count > capacity)
            {
                free(begin);
                begin = static_cast<unsigned*>(malloc(count * sizeof(unsigned)));
                cap = begin + count;
            }
            unsigned index = 0;
            for (; index < count; ++index)
                begin[index] = srcBegin[index];
            end = begin + count;
        }

        // Slot 0/1, for Equipment::InheritFrom's companion AddRef/Inherit/Release sequence (the
        // paired calls FUN_062f3ea0 makes around its CliObjInherit call).
        void CliObjAddRef(ICliObj* companion)
        {
            if (companion == nullptr)
                return;

            companion->AddRef();
        }

        void CliObjRelease(ICliObj* companion)
        {
            if (companion == nullptr)
                return;

            companion->Release();
        }
    }

    std::map<unsigned, unsigned short> g_LargeToSmall;
    std::vector<unsigned> g_SmallToLarge;

    void RegisterLargeID(unsigned largeID)
    {
        std::map<unsigned, unsigned short>::iterator existing = g_LargeToSmall.find(largeID);
        if (existing != g_LargeToSmall.end())
            return;

        g_SmallToLarge.push_back(largeID);
        unsigned short smallID = (unsigned short)g_SmallToLarge.size();
        g_LargeToSmall.insert(std::pair<unsigned, unsigned short>(largeID, smallID));
    }

    // ArchDB::Insert's zero-id arm (FUN_062fbeb0 / FUN_062fbbe0).
    void ArchDBDumpNoNickname(char const* kindName)
    {
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Loaded '%s' has no nickname .. not adding to database.\n",
              g_ArchetypeSource, 0x84, kindName);
    }

    // ArchDB::Get(unsigned)'s miss dump.
    void ArchDBDumpMiss(unsigned nicknameID)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: ArchDB::Get(%u) failed",
              g_ArchetypeSource, 0x3c, nicknameID);
    }

    // ArchDB::Get(ID_String const&)'s miss dump.
    void ArchDBDumpMiss(IDString const& name)
    {
        g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: ArchDB::Get(%s) failed. ID=%d",
              g_ArchetypeSource, 0x49, name.GetString(), name.m_ID);
    }

    void ClearAllArchDBs()
    {
        g_SimpleDB.Clear();
        g_ShipDB.Clear();
        g_SolarDB.Clear();
        g_EquipmentDB.Clear();
        g_AsteroidDB.Clear();
        g_DynamicAsteroidDB.Clear();
        g_MotorDB.Clear();
        g_ExplosionDB.clear();
    }

    ArchDB<CRootArchetype> g_SimpleDB(true);
    ArchDB<CShipArchetype> g_ShipDB(true);
    ArchDB<CSolarArchetype> g_SolarDB(true);
    ArchDB<CEquipmentArchetype> g_EquipmentDB(true);  // FUN_062fbbe0 registers small ids too
    ArchDB<CAsteroidArchetype> g_AsteroidDB(true);
    ArchDB<CDynamicAsteroidArchetype> g_DynamicAsteroidDB(true);
    ArchDB<MotorData> g_MotorDB(true);

    unsigned short __cdecl LargeIDToSmallID(unsigned largeID)
    {
        std::map<unsigned, unsigned short>::const_iterator found = g_LargeToSmall.find(largeID);
        if (found == g_LargeToSmall.end())
            return 0;
        return found->second;
    }

    unsigned __cdecl SmallIDToLargeID(unsigned short smallID)
    {
        if (smallID == 0)
            return 0;

        unsigned count = (unsigned)g_SmallToLarge.size();
        if (smallID > count)
            return 0;

        return g_SmallToLarge[smallID - 1];
    }

    namespace
    {
        struct ObjectTypeEntry
        {
            char const* name;
            unsigned bits;
        };

        // PTR_DAT_063ec810, 29 entries, stride 8, loop bound 0xe8 (DecodeType 0x8f3d0).
        ObjectTypeEntry const g_ObjectTypes[] = {
            { "NONE", OBJ_NONE },
            { "MOON", OBJ_MOON },
            { "PLANET", OBJ_PLANET },
            { "SUN", OBJ_SUN },
            { "ASTEROID", OBJ_ASTEROID },
            { "BLACKHOLE", OBJ_BLACKHOLE },
            { "SATELLITE", OBJ_SATELLITE },
            { "DOCKING_RING", OBJ_DOCKING_RING },
            { "JUMP_GATE", OBJ_JUMP_GATE },
            { "JUMP_HOLE", OBJ_JUMP_HOLE },
            { "WEAPONS_PLATFORM", OBJ_WEAPONS_PLATFORM },
            { "DESTROYABLE_DEPOT", OBJ_DESTROYABLE_DEPOT },
            { "NON_TARGETABLE", OBJ_NON_TARGETABLE },
            { "MISSION_SATELLITE", OBJ_MISSION_SATELLITE },
            { "AIRLOCK_GATE", OBJ_AIRLOCK_GATE },
            { "TRADELANE_RING", OBJ_TRADELANE_RING },
            { "STATION", OBJ_STATION },
            { "WAYPOINT", OBJ_WAYPOINT },
            { "FIGHTER", OBJ_FIGHTER },
            { "FREIGHTER", OBJ_FREIGHTER },
            { "GUNBOAT", OBJ_GUNBOAT },
            { "CRUISER", OBJ_CRUISER },
            { "TRANSPORT", OBJ_TRANSPORT },
            { "CAPITAL", OBJ_CAPITAL },
            { "MINING", OBJ_MINING },
            { "GUIDED", OBJ_GUIDED },
            { "MINE", OBJ_MINE },
            { "LOOT", OBJ_LOOT },
            { "BULLET", OBJ_BULLET },
        };

        bool CliObjReadUnknown(ICliObj* companion, INIReader& reader)
        {
            if (companion == nullptr)
                return false;

            return companion->ReadUnknown(&reader);
        }

        void CliObjRedefineCompanion(ICliObj* companion, ICliObj* donor)
        {
            if (companion == nullptr)
                return;

            companion->Redefine(donor);
        }
    }

}  // namespace Archetype

// .text:062ef3d0, ?DecodeType@@YAIPBD@Z -- a global export. No match warns and answers 0; no
// null test of Name in retail. Keys Collision::Load's damage-by-object-type map
// (common_physys.cpp) and the archetype `type =` handler.
unsigned __cdecl DecodeType(char const* name)
{
    unsigned count = sizeof(Archetype::g_ObjectTypes) / sizeof(Archetype::g_ObjectTypes[0]);
    for (unsigned index = 0; index < count; ++index)
    {
        if (Archetype::g_ObjectTypes[index].name == nullptr)
            continue;
        // DACOM.DLL stricmp, not the CRT one.
        if (CallDacomStricmp(name, Archetype::g_ObjectTypes[index].name) == 0)
            return Archetype::g_ObjectTypes[index].bits;
    }

    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: unknown OBJECT_TYPE = '%s'\n",
          Archetype::g_ArchetypeSource, 0xe1, name);
    return 0;
}

namespace Archetype
{

    void CliObjFreeResources(ICliObj* companion)
    {
        if (companion == nullptr)
            return;

        companion->FreeResources();
    }

    void CliObjInherit(ICliObj* companion, ICliObj* donor)
    {
        if (companion == nullptr)
            return;

        companion->Inherit(donor);
    }

    unsigned long CliObjLoad(ICliObj* companion, int loadMode)
    {
        if (companion == nullptr)
            return 0;

        return companion->Load(loadMode);
    }

    CRootArchetype::CRootArchetype(ICliObj* inCompanion)
        : m_Companion(inCompanion)
        , m_ObjectType(0)
        , m_IDsName(0)
        , m_IDsInfo(0)
        , m_HitPts(100.0f)
        , m_Mass(1.0f)
        , m_ExplosionResistance(1.0f)
        , m_RotationInertiaX(0.0f)
        , m_RotationInertiaY(0.0f)
        , m_RotationInertiaZ(0.0f)
        , m_HasRotationInertia(false)
        , m_PhantomPhysics(false)
        , m_LoadCount(0)
        , m_EngineIndex(-1)
        , m_AnimIndex(-1)
    {
        m_Nickname.Clear();
        m_DAArchetype.Clear();
        m_ExplosionArch.Clear();
    }

    // FUN_062f01f0: the three string members cleared, an empty surfaces map, then
    // operator=(Other). Deviation: retail never initialises Companion (+0x04), so operator='s
    // Release of the old companion runs on garbage; the port starts it at null. The only
    // callers are the leaf copy constructors, reachable only through the export table.
    CRootArchetype::CRootArchetype(CRootArchetype const& other)
    {
        m_Companion = nullptr;
        m_Nickname.Clear();
        m_DAArchetype.Clear();
        m_ExplosionArch.Clear();
        operator=(other);
    }

    CRootArchetype::~CRootArchetype()
    {
        if (m_Companion != nullptr)
        {
            m_Companion->Release();
            m_Companion = nullptr;
        }
    }

    bool CRootArchetype::Read(INIReader& reader)
    {
        if (reader.IsValue("nickname"))
        {
            m_Nickname.m_ID = CreateID(reader.GetValueString(0));
            return true;
        }

        if (reader.IsValue("DA_archetype") || reader.IsValue("attachment_archetype"))
        {
            m_DAArchetype.m_Value = StringAlloc(reader.GetValueString(0), true);
            return true;
        }

        if (reader.IsValue("type"))
        {
            m_ObjectType = DecodeType(reader.GetValueString(0));
            return true;
        }

        if (reader.IsValue("ids_name"))
        {
            m_IDsName = reader.GetValueInt(0);
            return true;
        }

        if (reader.IsValue("ids_info"))
        {
            m_IDsInfo = reader.GetValueInt(0);
            return true;
        }

        if (reader.IsValue("explosion_arch"))
        {
            m_ExplosionArch.m_ID = CreateID(reader.GetValueString(0));
            return true;
        }

        if (reader.IsValue("explosion_resistance"))
        {
            m_ExplosionResistance = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("hit_pts"))
        {
            m_HitPts = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("mass"))
        {
            m_Mass = reader.GetValueFloat(0);
            return true;
        }

        if (reader.IsValue("rotation_inertia"))
        {
            m_RotationInertiaX = reader.GetValueFloat(0);
            m_RotationInertiaY = reader.GetValueFloat(1);
            m_RotationInertiaZ = reader.GetValueFloat(2);
            m_HasRotationInertia = true;
            return true;
        }

        if (reader.IsValue("phantom_physics"))
        {
            m_PhantomPhysics = reader.GetValueBool(0);
            return true;
        }

        if (reader.IsValue("mission_property"))
            return true;

        return CliObjReadUnknown(m_Companion, reader);
    }

    void CRootArchetype::Redefine(CRootArchetype const& other)
    {
        CliObjRedefineCompanion(m_Companion, other.m_Companion);

        if (other.m_IDsName != m_IDsName)
            m_IDsName = other.m_IDsName;
        if (other.m_IDsInfo != m_IDsInfo)
            m_IDsInfo = other.m_IDsInfo;
        if (other.m_HitPts != m_HitPts)
            m_HitPts = other.m_HitPts;
        if (other.m_ExplosionArch.m_ID != m_ExplosionArch.m_ID)
            m_ExplosionArch.m_ID = other.m_ExplosionArch.m_ID;
        if (other.m_ExplosionResistance != m_ExplosionResistance)
            m_ExplosionResistance = other.m_ExplosionResistance;
        if (other.m_Mass != m_Mass)
            m_Mass = other.m_Mass;
        if (other.m_RotationInertiaX != m_RotationInertiaX
            || other.m_RotationInertiaY != m_RotationInertiaY
            || other.m_RotationInertiaZ != m_RotationInertiaZ)
        {
            m_RotationInertiaX = other.m_RotationInertiaX;
            m_RotationInertiaY = other.m_RotationInertiaY;
            m_RotationInertiaZ = other.m_RotationInertiaZ;
        }
    }

    // Reachable from LoadShips/LoadSolar's "inherit=" donor copy via EqObj::operator=. No
    // self-assignment guard in retail; every step is self-assign-safe. Companion is released,
    // assigned and AddRef'd; m_PhyParts is retail's inlined map operator=; EngineIndex/AnimIndex
    // (+0x40/+0x44) are copied as plain ints (shared lookup indices, not owned handles); the
    // rest is a raw copy.
    CRootArchetype const& CRootArchetype::operator=(CRootArchetype const& other)
    {
        CliObjRelease(m_Companion);
        m_Companion = other.m_Companion;
        CliObjAddRef(m_Companion);

        m_PhyParts = other.m_PhyParts;

        m_Nickname = other.m_Nickname;
        m_DAArchetype = other.m_DAArchetype;
        m_ObjectType = other.m_ObjectType;
        m_IDsName = other.m_IDsName;
        m_IDsInfo = other.m_IDsInfo;
        m_HitPts = other.m_HitPts;
        m_Mass = other.m_Mass;
        m_ExplosionArch = other.m_ExplosionArch;
        m_ExplosionResistance = other.m_ExplosionResistance;
        m_RotationInertiaX = other.m_RotationInertiaX;
        m_RotationInertiaY = other.m_RotationInertiaY;
        m_RotationInertiaZ = other.m_RotationInertiaZ;
        m_HasRotationInertia = other.m_HasRotationInertia;
        m_PhantomPhysics = other.m_PhantomPhysics;
        m_LoadCount = other.m_LoadCount;
        m_EngineIndex = other.m_EngineIndex;
        m_AnimIndex = other.m_AnimIndex;

        return *this;
    }

    bool __cdecl LoadMesh(IFileSystem* filesys, long* engineIndex, int* animIndex)
    {
        // FUN_062efd80. No test of Filesys or of DALib::g_Engine; DALib::g_Anim and both out
        // pointers are tested.
        IAnimation2* anim = DALib::g_Anim;
        if (anim != nullptr && animIndex != nullptr && *animIndex == -1)
        {
            *animIndex = (int)(ptrdiff_t)anim->OpenScript(filesys);
        }

        if (engineIndex == nullptr)
            return true;

        // The file system's own path, named with its CRC.
        char pathBuf[0x100];
        filesys->GetFileSysPath(pathBuf, 0x100);
        EngineArchetypeName name;
        name.text = pathBuf;
        name.crc = DACOM_CRC::GetCRC32(pathBuf);
        *engineIndex = DALib::g_Engine->FindArchetype(&name);
        if (*engineIndex == -1)
        {
            // Retail takes the CRC again.
            name.text = pathBuf;
            name.crc = DACOM_CRC::GetCRC32(pathBuf);
            *engineIndex = DALib::g_Engine->CreateArchetypeHandle(&name, filesys);
        }
        return true;
    }

    bool __cdecl LoadMesh(char const* path, long* engineIndex, int* animIndex)
    {
        // FUN_062efe40. No test of Path.
        if (engineIndex != nullptr && animIndex == nullptr)
        {
            // An engine-only request first tries the already-loaded archetype by its path.
            EngineArchetypeName name;
            name.text = path;
            name.crc = DACOM_CRC::GetCRC32(path);
            *engineIndex = DALib::g_Engine->FindArchetype(&name);
            if (*engineIndex != -1)
                return true;
        }

        // A 0x34-byte "FileSystem" descriptor with no implementation name: GENERIC_READ,
        // FILE_SHARE_READ, OPEN_EXISTING, flags 0x8000080.
        FileSystemDesc desc;
        memset(&desc, 0, sizeof(desc));
        desc.m_Size = offsetof(FileSystemDesc, m_MemBuffer);
        desc.m_ComponentName = "FileSystem";
        desc.m_Path = path;
        desc.m_Access = GENERIC_READ;
        desc.m_ShareMode = FILE_SHARE_READ;
        desc.m_Creation = OPEN_EXISTING;
        desc.m_Flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN;
        desc.m_FindHandle = 0xFFFFFFFF;

        IFileSystem* filesys = nullptr;
        if (DALib::g_Data->CreateInstance(reinterpret_cast<Aggdesc*>(&desc), reinterpret_cast<void**>(&filesys)) != 0)
        {
            g_Fdump(FDUMP_WARNING,
                  "%s(%d) : *** WARNING: failed to open archetype (%s) file system\n",
                  g_ArchetypeSource, 0x1c3, path);
            return false;
        }

        // Retail inlines Load(IFileSystem*, ...) here.
        LoadMesh(filesys, engineIndex, animIndex);

        filesys->Release();
        return true;
    }

    bool CRootArchetype::Load()
    {
        bool loaded = false;
        if (m_EngineIndex == -1)
        {
            const char* path = m_DAArchetype.m_Value;
            if (path[0] != '\0')
            {
                loaded = LoadMesh(path, &m_EngineIndex, &m_AnimIndex);
                if (!loaded)
                {
                    g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: missing Archetype file %s\n",
                          g_ArchetypeSource, 0x2b0, path);
                    m_LoadCount += 1;
                    return false;
                }
                if (m_EngineIndex != -1)
                {
                    char drive[4];
                    char dir[260];
                    char name[256];
                    char ext[256];
                    char surPath[260];
                    drive[0] = '\0';
                    dir[0] = '\0';
                    name[0] = '\0';
                    ext[0] = '\0';
                    surPath[0] = '\0';
                    _splitpath(path, drive, dir, name, ext);
                    // DACOM.DLL stricmp, not the CRT one.
                    if (CallDacomStricmp(ext, ".sph") != 0)
                    {
                        _makepath(surPath, drive, dir, name, "sur");
                        PhyArch::LoadSurfaces(surPath, m_PhyParts);
                    }
                }
                loaded = true;
            }
        }

        m_LoadCount += 1;
        return loaded;
    }

    // Retail 0x90be0. Unlike load(), does not call the engine mesh loader (Load()); only
    // (re)loads the .sur surfaces map for an already-loaded mesh.
    bool CRootArchetype::InitPhysicalRepresentation()
    {
        if (m_EngineIndex == -1)
            return false;

        char const* path = m_DAArchetype.m_Value;
        char drive[4] = {0};
        char dir[260] = {0};
        char name[256] = {0};
        char ext[256] = {0};
        char surPath[260] = {0};
        _splitpath(path, drive, dir, name, ext);
        // DACOM.DLL stricmp, not the CRT one.
        if (CallDacomStricmp(ext, ".sph") == 0)
            return true;

        _makepath(surPath, drive, dir, name, "sur");
        return PhyArch::LoadSurfaces(surPath, m_PhyParts);
    }

    // Retail 0x90c90. Frees the +0x48 surfaces map only -- does not touch EngineIndex/
    // AnimIndex/Companion (unlike free_resources()).
    void CRootArchetype::FreePhysicalRepresentation()
    {
        m_PhyParts.clear();
    }

    AClassType CRootArchetype::GetClassType() const
    {
        return A_CLASS_ROOT;
    }

    bool CRootArchetype::IsLoaded() const
    {
        return m_EngineIndex != -1;
    }

    PhyArch::Part const* CRootArchetype::GetPhyPart(unsigned partID) const
    {
        // Retail 0x90d70.
        std::map<unsigned int, PhyArch::Part>::const_iterator it = m_PhyParts.find(partID);
        if (it == m_PhyParts.end())
            return nullptr;
        return &it->second;
    }

    long CRootArchetype::CreateInstance(IEngineInstance* engineInstance) const
    {
        // FUN_062f05d0. No engine or handle test.
        if (m_EngineIndex != -1)
        {
            return DALib::g_Engine->CreateInstance(m_EngineIndex, engineInstance);
        }

        // The CacheString always holds a pointer (clear() hands out the pool's empty string);
        // retail reads its first byte directly.
        char const* path = m_DAArchetype.m_Value;
        if (path[0] == '\0')
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Cannot create_instance(). Archetype (%s) has no file assigned. NOT IGNORABLE!\n",
                  g_ArchetypeSource, 0x218, m_Nickname.GetString());
            return -1;
        }
        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: Cannot create_instance(). Archetype (%s) file isn't loaded/valid: %s.  NOT IGNORABLE!\n",
              g_ArchetypeSource, 0x21e, m_Nickname.GetString(), path);
        return -1;
    }

    void CRootArchetype::AddRef()
    {
        ++m_LoadCount;
    }

    int CRootArchetype::GetRef() const
    {
        return m_LoadCount;
    }

    int CRootArchetype::Release()
    {
        // FUN_062f0d50: returns the decremented count.
        int const count = m_LoadCount - 1;
        m_LoadCount = count;
        if (count == 0)
            FreeResources();
        return count;
    }

    void CRootArchetype::FreeResources()
    {
        // FUN_062f0af0. DALib::g_Anim itself is not tested.
        if (m_AnimIndex != -1)
        {
            DALib::g_Anim->CloseScript((void*)(ptrdiff_t)m_AnimIndex);
            m_AnimIndex = -1;
        }

        if (m_EngineIndex != -1)
            DALib::g_Engine->ReleaseHandle(m_EngineIndex);

        m_PhyParts.clear();

        // The mesh index is reset unconditionally.
        m_EngineIndex = -1;

        CliObjFreeResources(m_Companion);
    }

    // Typed Get wrappers — FDUMP on miss via ArchDB::Get.
    CShipArchetype* __cdecl GetShip(unsigned nicknameID)
    {
        return g_ShipDB.Get(nicknameID);
    }

    CShipArchetype* __cdecl GetShipByName(IDString const& name)
    {
        return g_ShipDB.Get(name);
    }

    CSolarArchetype* __cdecl GetSolar(unsigned nicknameID)
    {
        return g_SolarDB.Get(nicknameID);
    }

    CSolarArchetype* __cdecl GetSolarByName(IDString const& name)
    {
        return g_SolarDB.Get(name);
    }

    CEquipmentArchetype* __cdecl GetEquipment(unsigned nicknameID)
    {
        return g_EquipmentDB.Get(nicknameID);
    }

    CEquipmentArchetype* __cdecl GetEquipmentByName(IDString const& name)
    {
        return g_EquipmentDB.Get(name);
    }

    CRootArchetype* __cdecl GetSimple(unsigned nicknameID)
    {
        return g_SimpleDB.Get(nicknameID);
    }

    CRootArchetype* __cdecl GetSimpleByName(IDString const& name)
    {
        return g_SimpleDB.Get(name);
    }

    CAsteroidArchetype* __cdecl GetAsteroid(unsigned nicknameID)
    {
        return g_AsteroidDB.Get(nicknameID);
    }

    CAsteroidArchetype* __cdecl GetAsteroidByName(IDString const& name)
    {
        return g_AsteroidDB.Get(name);
    }

    CDynamicAsteroidArchetype* __cdecl GetDynamicAsteroid(unsigned nicknameID)
    {
        return g_DynamicAsteroidDB.Get(nicknameID);
    }

    CDynamicAsteroidArchetype* __cdecl GetDynamicAsteroidByName(IDString const& name)
    {
        return g_DynamicAsteroidDB.Get(name);
    }

    MotorData const* __cdecl GetMotor(unsigned nicknameID)
    {
        return g_MotorDB.Get(nicknameID);
    }

    Explosion* __cdecl GetExplosion(IDString const& name)
    {
        // Retail 0630bd10: map find on DAT_063fcf3c; a miss returns null silently, a hit the
        // address of the Explosion held in the node.
        std::map<unsigned, Explosion>::iterator found = g_ExplosionDB.find(name.m_ID);
        if (found == g_ExplosionDB.end())
            return nullptr;
        return &found->second;
    }

    // Enum* (062f3310 Ships, 062f3dc0 Solars, 062f9690 Equipment, 062f12e0 Simples,
    // 062fa8a0 Asteroids, 062fa910 DynamicAsteroids): one body each, differing only in the map.
    void __cdecl EnumShips(CArchEnumeratorArchetype* enumerator)
    {
        g_ShipDB.Enumerate(enumerator);
    }

    void __cdecl EnumSolars(CArchEnumeratorArchetype* enumerator)
    {
        g_SolarDB.Enumerate(enumerator);
    }

    void __cdecl EnumEquipment(CArchEnumeratorArchetype* enumerator)
    {
        g_EquipmentDB.Enumerate(enumerator);
    }

    void __cdecl EnumSimples(CArchEnumeratorArchetype* enumerator)
    {
        g_SimpleDB.Enumerate(enumerator);
    }

    void __cdecl EnumAsteroids(CArchEnumeratorArchetype* enumerator)
    {
        g_AsteroidDB.Enumerate(enumerator);
    }

    void __cdecl EnumDynamicAsteroids(CArchEnumeratorArchetype* enumerator)
    {
        g_DynamicAsteroidDB.Enumerate(enumerator);
    }

    // Archetype::GetId 062efba0: jump table on ClassType (cases 0,2,3,4,5,6). Cases 0/2/3/4/6
    // inline the FUN_062fb890 walk on their map (Simple 063fcae8, Solar 063fcaac, Ship 063fcac0,
    // Asteroid 063fca98, Equipment 063fcad4); case 5 calls 062fb890 on DynamicAsteroid 063fca84.
    // Case 1 and anything above 6 return 0xFFFFFFFF (062efd5b OR EAX,-1).
    unsigned __cdecl GetID(AClassType classType, unsigned index)
    {
        switch (classType)
        {
        case A_CLASS_ROOT:             return g_SimpleDB.KeyAt(index);
        case A_CLASS_SOLAR:            return g_SolarDB.KeyAt(index);
        case A_CLASS_SHIP:             return g_ShipDB.KeyAt(index);
        case A_CLASS_ASTEROID:         return g_AsteroidDB.KeyAt(index);
        case A_CLASS_DYNAMIC_ASTEROID:  return g_DynamicAsteroidDB.KeyAt(index);
        case A_CLASS_EQUIPMENT:        return g_EquipmentDB.KeyAt(index);
        default:                     return 0xFFFFFFFF;
        }
    }

    // Archetype::GetIdCount 062efb40: the map size [map+0x10] for cases 0/2/3/4/5/6 (Simple
    // 063fcaf8, Solar 063fcabc, Ship 063fcad0, Asteroid 063fcaa8, DynamicAsteroid 063fca94,
    // Equipment 063fcae4); case 1 and anything above 6 return 0 (062efb74 XOR EAX,EAX).
    unsigned __cdecl GetIDCount(AClassType classType)
    {
        switch (classType)
        {
        case A_CLASS_ROOT:             return g_SimpleDB.Size();
        case A_CLASS_SOLAR:            return g_SolarDB.Size();
        case A_CLASS_SHIP:             return g_ShipDB.Size();
        case A_CLASS_ASTEROID:         return g_AsteroidDB.Size();
        case A_CLASS_DYNAMIC_ASTEROID:  return g_DynamicAsteroidDB.Size();
        case A_CLASS_EQUIPMENT:        return g_EquipmentDB.Size();
        default:                     return 0;
        }
    }

    int __cdecl GetArchMaxHitPts(unsigned largeID)
    {
        // Common.dll.c 0x99570 (raw asm authoritative -- ftol confirms this
        // truncates the float HitPts to int, not the float-returning signature
        // the .c pseudocode's misleading "int" cast implied at first glance).
        // Retail checks exactly three DBs in this order -- Ship, Solar,
        // Equipment (NOT Asteroid/Simple/DynamicAsteroid) -- each via
        // ArchDB::Get (which FDUMPs an error on its own miss) and falls
        // through to the next DB rather than returning nullptr, and defaults
        // to 1 (not 0) if all three miss or resolve to a null record.
        CRootArchetype* record = g_ShipDB.Get(largeID);
        if (record == nullptr)
            record = g_SolarDB.Get(largeID);
        if (record == nullptr)
            record = g_EquipmentDB.Get(largeID);

        return record != nullptr ? (int)record->m_HitPts : 1;
    }
}

// (ArchetypeLoadFromPath, a client-only port helper that used to be exported from here, now
// lives in freelancer.exe: src/freelancer/Client/client_mesh_load.cpp. Retail Common.dll
// exports no such function.)
