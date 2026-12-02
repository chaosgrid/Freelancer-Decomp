// The universe: the load of the universe INI and the Universe:: API over the systems, bases,
// zones and jump gates.
//
// Startup reads the universe file and every system file into the system, base, zone and gate
// maps; Shutdown clears them. The accessors (get_system, get_base, get_zone, first_zone /
// next_zone, GetFirst* / GetNext*, get_gate_system, the archetype id lookups) read those maps.
// CSystem is in common_universe_system.cpp, BASE in common_universe_base.cpp, ZONE in
// common_zone.cpp.
//
// Retail: Common.dll, Common\Systems.cpp.

#include "Common/Universe.h"
#include "Universe/common_universe_internal.h"

#include "Common/Archetype.h"
#include "Common/IObjDB.h"
#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h" // Geometry::Sphere / Frustum, SphereCull
#include "Common/Net.h"  // CommReferrable (CSystem's second base)
#include "Common/Reputation.h" // Reputation::Vibe static store (FreeStatic / Begin / EndStaticLoad)
#include "Universe/common_zone.h"   // ZONE, the concrete IZone

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "ReadFile/ReadFile.h"

#include <list>
#include <map>
#include <math.h>
#include <new>
#include <stdlib.h>
#include <string.h>
#include <vector>

extern double g_DaysPerSecond;

using CmnUniverse::CBase;
using CmnUniverse::g_SystemObjectPool;
using CmnUniverse::g_SystemObjectPoolOwner;
using CmnUniverse::LoadSystemObjectPool;
using CmnUniverse::CSystem;

namespace
{
    const char g_SystemsSource[] = "E:\\FL\\Scratch\\Source\\Common\\Systems.cpp";
    const unsigned long PATH_CHARS = 0x104;
    const unsigned VALID_ID_MASK = 0x3fffffff;

    int g_UniverseRefCount = 0;
    IFileSystem* g_UniverseDirFs = nullptr;


    // The universe object DAT_0658a828: the system map at +0x00, the base map at +0x14, the
    // zone map at +0x28 and the gate map at +0x3c. Retail keeps the records by value in the
    // map nodes, copied from a stack record through a {id, record} pair (FUN_06337250).
    std::map<unsigned, CSystem> g_Systems;
    std::map<unsigned, CBase> g_Bases;
    std::map<unsigned, CZone> g_Zones;
    std::map<unsigned, unsigned> g_GateSystems;

    // DAT_0658a824 / DAT_0658a820: the GetFirst/GetNext walks. Retail keeps a bare node
    // pointer that starts as 0 and is written only by those four functions, so a GetNext
    // before any GetFirst dereferences it; a value-initialised iterator is the same null node.
    std::map<unsigned, CSystem>::iterator g_SystemWalk;
    std::map<unsigned, CBase>::iterator g_BaseWalk;
}

namespace CmnUniverse
{
    // The shared [Object] record pool of ISystem slots 15/16: DAT_0658a994..DAT_0658a9a0, a
    // VC6 vector of 0x118-byte records. Its static constructor LAB_06336330 and atexit
    // destructor LAB_06336360 are this std::vector's own construction and destruction.
    std::vector<Universe::SystemObject> g_SystemObjectPool;
    // DAT_0658a9b8: the CSystem whose file the pool currently holds. Retail never resets it.
    CSystem const* g_SystemObjectPoolOwner = nullptr;
}

namespace
{
    // Stack slots of FUN_06337250 that outlive one INI section, because retail never
    // re-initialises them per section: the stack CSystem's position (+0x74; a [System] without
    // pos / real_pos keeps the previous block's) and the [Object] nickname (an object without a
    // nickname key uses the previous object's). Their first values are whatever the stack held
    // (undefined behaviour in retail); the port starts both at zero.
    struct UniverseLoadCarry
    {
        Vector systemPos;
        unsigned objectNickname;
    };

    void LoadSystemFile(CSystem& system, char const* relFile, UniverseLoadCarry& carry);

    void ReleaseUniverseDirFs()
    {
        if (g_UniverseDirFs == nullptr)
            return;

        g_UniverseDirFs->Release(); // +0x08
        g_UniverseDirFs = nullptr;
    }

    // The four erases Startup, FUN_06337250 and Shutdown make, in this order. Strings are
    // StringCache pointers and are never freed. Port: the walk iterators are reset too; retail
    // leaves them pointing into the erased nodes (undefined).
    void ClearUniverseTables()
    {
        g_SystemWalk = g_Systems.end();
        g_BaseWalk = g_Bases.end();
        g_Systems.clear();
        g_Bases.clear();
        g_Zones.clear();
        g_GateSystems.clear();
    }

    // Inlined in Startup: a DOS file system rooted at the universe directory. DALib::g_Dacom is
    // not null-checked. The Desc layout is asserted in readfile.h.
    void CreateUniverseDirFs(char const* directory)
    {
        FileSystemDesc desc;
        memset(&desc, 0, sizeof(desc));
        desc.m_Size = offsetof(FileSystemDesc, m_MemBuffer);
        desc.m_ComponentName = "FileSystem";
        desc.m_Implementation = "DOS";
        desc.m_Path = directory;
        desc.m_Access = GENERIC_READ;
        desc.m_ShareMode = FILE_SHARE_READ;
        desc.m_Creation = OPEN_EXISTING;
        desc.m_Flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN;
        desc.m_FindHandle = 0xFFFFFFFF;

        void* object = nullptr;
        Genresult result = DALib::g_Dacom->CreateInstance(reinterpret_cast<Aggdesc*>(&desc), &object);
        g_UniverseDirFs = (result == GR_OK) ? reinterpret_cast<IFileSystem*>(object) : nullptr;
    }

    bool IDIsValid(unsigned nicknameID)
    {
        return (nicknameID & VALID_ID_MASK) != 0;
    }

    void ReadTimeBlock(INIReader& reader)
    {
        if (!reader.ReadValue())
            return;

        do
        {
            if (reader.IsValue("seconds_per_day"))
            {
                // Divides by the unrounded x87 value.
                g_DaysPerSecond = 1.0 / reader.GetValueFloat(0);
                break;
            }
        } while (reader.ReadValue());
    }

    // FUN_06337250's [System] value loop. The "file" key parses that system's own ini on the
    // spot, so its zones and connections are loaded with whatever nickname the block has set by
    // then as their system id.
    void ReadSystemValues(INIReader& reader, CSystem& record, UniverseLoadCarry& carry)
    {
        if (!reader.ReadValue())
            return;

        do
        {
            if (reader.IsValue("nickname"))
            {
                char const* text = reader.GetValueString();
                record.m_NicknameID = CreateID(text);
                record.m_Nickname = StringAlloc(text, false);
            }
            else if (record.CCommReferrable::ReadCommINIData(reader))
            {
                // msg_id_prefix -> CommReferrable::m_MsgIDPrefix.
            }
            else if (reader.IsValue("file"))
            {
                // +0x70
                record.m_File = StringAlloc(reader.GetValueString(), false);
                LoadSystemFile(record, record.m_File, carry);
            }
            else if (reader.IsValue("strid_name"))
            {
                record.m_StridName = reader.GetValueInt(0);
            }
            else if (reader.IsValue("ids_info"))
            {
                record.m_IDsInfo = reader.GetValueInt(0);
            }
            else if (reader.IsValue("visit"))
            {
                record.m_Visit = (unsigned char)reader.GetValueInt(0);
            }
            else if (reader.IsValue("NavMapScale"))
            {
                record.m_NavMapScale = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("links"))
            {
                // Recognised; the value is not read.
            }
            else if (reader.IsValue("pos"))
            {
                // z is 0.0 (DAT_0639c430) when value 2 is empty.
                record.m_Pos.x = reader.GetValueFloat(0);
                record.m_Pos.y = reader.GetValueFloat(1);
                if (reader.IsValueEmpty(2))
                    record.m_Pos.z = 0.0f;
                else
                    record.m_Pos.z = reader.GetValueFloat(2);
            }
            else if (reader.IsValue("real_pos"))
            {
                record.m_Pos.x = reader.GetValueFloat(0);
                record.m_Pos.y = reader.GetValueFloat(1);
                record.m_Pos.z = reader.GetValueFloat(2);
            }
        } while (reader.ReadValue());
    }

    // FUN_06337250 after the [System] value loop. A unique insert (FUN_0633dea0, no overwrite);
    // the pair is destroyed before the collision error. The msg_id_prefix check runs either
    // way.
    void InsertSystem(CSystem& record)
    {
        if (!IDIsValid(record.m_NicknameID))
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Failed to insert system \"%s\" into system DB due to invalid ID.\n",
                  g_SystemsSource, 0xb39, record.m_Nickname);
        }
        else
        {
            bool inserted = false;
            {
                std::pair<unsigned, CSystem> const pair(record.GetID(), record);
                inserted = g_Systems.insert(pair).second;
            }
            if (!inserted)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_SystemsSource, 0xb34,
                      "Failed to insert new system into system DB due to ID collision.\n");
            }
        }

        // A system without msg_id_prefix is an error unless it is one of the listed
        // story/tutorial systems (exact, case-sensitive match). "St03" is listed twice in
        // retail.
        if (record.CCommReferrable::GetMsgIDPrefix().length != 0)
            return;

        static char const* const SYSTEMS_WITHOUT_PREFIX[] = {
            "St01", "St02", "St03", "St02b", "St02c", "St03", "St03b", "Tut", "Ew05",
            "FP7_system", "Ew06",
        };
        char const* name = record.m_Nickname;
        bool listed = false;
        unsigned index = 0;
        for (; index < sizeof(SYSTEMS_WITHOUT_PREFIX) / sizeof(SYSTEMS_WITHOUT_PREFIX[0]); ++index)
        {
            if (strcmp(name, SYSTEMS_WITHOUT_PREFIX[index]) == 0)
            {
                listed = true;
                break;
            }
        }
        if (listed)
            return;

        g_Fdump(FDUMP_ERROR,
              "%s(%d) : *** ERROR: System \"%s\" has no msg_id_prefix information, which it "
              "will need to be referred to by space GCS - See TAYBRO",
              g_SystemsSource, 0xb49, name);
    }

    struct ZoneShapeName
    {
        char const* name;
        unsigned value;
    };

    unsigned ParseZoneShape(char const* text)
    {
        // 063362d0, table 063edb80.
        static ZoneShapeName const SHAPES[] = {
            {"sphere", Universe::ZONE_SHAPE_SPHERE},
            {"ellipsoid", Universe::ZONE_SHAPE_ELLIPSOID},
            {"BOX", Universe::ZONE_SHAPE_BOX},
            {"CYLINDER", Universe::ZONE_SHAPE_CYLINDER},
            {"RING", Universe::ZONE_SHAPE_RING},
            {"MESH", Universe::ZONE_SHAPE_MESH},
        };

        if (text == nullptr)
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: invalid ZoneShape \'%s\'\n", g_SystemsSource,
                  0x24c, "");
            return Universe::ZONE_SHAPE_INVALID;
        }

        unsigned index = 0;
        for (; index < 6; ++index)
        {
            if (_stricmp(text, SHAPES[index].name) == 0)
                return SHAPES[index].value;
        }

        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: invalid ZoneShape \'%s\'\n", g_SystemsSource, 0x24c,
              text);
        return Universe::ZONE_SHAPE_INVALID;
    }

    // FUN_06337250 / FUN_06336750 without the universe directory file system. Retail's copy
    // into the 0x108-byte stack buffer is unbounded (undefined behaviour for a longer name);
    // the port stops at the buffer.
    void CopyRelPath(char* dest, char const* relFile)
    {
        unsigned index = 0;
        for (;;)
        {
            char copied = relFile[index];
            dest[index] = copied;
            if (copied == '\0')
                return;
            ++index;
            if (index >= PATH_CHARS - 1)
            {
                dest[index] = '\0';
                return;
            }
        }
    }

    // FUN_06337250's [Zone] value loop; the caller sets the system id.
    void ReadZoneValues(INIReader& reader, CZone& zone)
    {
        Universe::IZone* const record = &zone;
        if (!reader.ReadValue())
            return;

        do
        {
            if (reader.IsValue("nickname") || reader.IsValue("name"))
            {
                // Only the id (ZONE +0x04); the text is not kept.
                record->m_NicknameID = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("pos"))
            {
                record->m_Pos.x = reader.GetValueFloat(0);
                record->m_Pos.y = reader.GetValueFloat(1);
                record->m_Pos.z = reader.GetValueFloat(2);
            }
            else if (reader.IsValue("rotate"))
            {
                Vector angles;
                angles.x = reader.GetValueFloat(0);
                angles.y = reader.GetValueFloat(1);
                angles.z = reader.GetValueFloat(2);
                record->m_Orientation = EulerMatrix(angles);
            }
            else if (reader.IsValue("shape"))
            {
                record->m_Shape = ParseZoneShape(reader.GetValueString(0));
            }
            else if (reader.IsValue("size"))
            {
                record->m_Size.x = reader.GetValueFloat(0);
                if (reader.IsValueEmpty(1))
                    record->m_Size.y = 0.0f;
                else
                    record->m_Size.y = reader.GetValueFloat(1);
                if (reader.IsValueEmpty(2))
                    record->m_Size.z = 0.0f;
                else
                    record->m_Size.z = reader.GetValueFloat(2);
            }
            else if (reader.IsValue("mesh"))
            {
                // The result is dropped.
                Archetype::LoadMesh(reader.GetValueString(0), &record->m_MeshHandle, nullptr);
            }
            else if (reader.IsValue("edge_fraction"))
            {
                // Compared unrounded; unordered clamps to 1.0.
                double const value = reader.GetValueFloat(0);
                if (value < 0.0)
                    record->m_EdgeFraction = 0.0f;
                else if (value < 1.0)
                    record->m_EdgeFraction = (float)value;
                else
                    record->m_EdgeFraction = 1.0f;
            }
            else if (reader.IsValue("property_flags"))
            {
                record->m_PropertyFlags |= (unsigned)reader.GetValueInt(0);
            }
            else if (reader.IsValue("property_fog_color"))
            {
                // 1/255 is the double DAT_0639a1b8.
                double const INV255 = 0.00392156862745098;
                record->m_FogColor.x = (float)(reader.GetValueFloat(0) * INV255);
                record->m_FogColor.y = (float)(reader.GetValueFloat(1) * INV255);
                record->m_FogColor.z = (float)(reader.GetValueFloat(2) * INV255);
            }
            else if (reader.IsValue("drag_modifier"))
            {
                // The error test uses the UNROUNDED value (unordered passes); the later tests
                // read the stored float.
                double const unrounded = reader.GetValueFloat(0);
                float const value = (float)unrounded;
                if (unrounded < 1.0)
                {
                    char const* const fileName = reader.GetFileName();
                    IDString zoneID;
                    zoneID.m_ID = record->m_NicknameID;
                    g_Fdump(FDUMP_ERROR,
                          "%s(%d) : *** ERROR: drag modifier should be >= 1.0  in zone (%s) in file (%s)",
                          g_SystemsSource, 0x9cd, zoneID.GetString(), fileName);
                }
                if (value < 1.0f)
                    record->m_DragModifier = 1.0f;
                else
                    record->m_DragModifier = value;
                if (value > 1.0f)
                    record->m_PropertyFlags |= Universe::ZONE_PROP_DRAG;
            }
            else if (reader.IsValue("damage"))
            {
                // The flag test uses the unrounded value.
                double const value = reader.GetValueFloat(0);
                record->m_Damage = (float)value;
                if (value > 0.0)
                    record->m_PropertyFlags |= Universe::ZONE_PROP_DAMAGE;
            }
            else if (reader.IsValue("interference"))
            {
                // The flag test uses the unrounded value; unordered sets it.
                double const value = reader.GetValueFloat(0);
                record->m_Interference = (float)value;
                if (value != 0.0)
                    record->m_PropertyFlags |= Universe::ZONE_PROP_INTERFERENCE;
            }
            else if (reader.IsValue("music"))
            {
                record->m_MusicID = CreateID(reader.GetValueString());
                record->m_PropertyFlags |= Universe::ZONE_PROP_MUSIC;
            }
            else if (reader.IsValue("spacedust"))
            {
                // CacheString at +0x70.
                record->m_Spacedust = StringAlloc(reader.GetValueString(), false);
                record->m_PropertyFlags |= Universe::ZONE_PROP_SPACEDUST;
            }
            else if (reader.IsValue("spacedust_maxparticles"))
            {
                record->m_SpacedustMaxParticles = reader.GetValueInt(0);
            }
            else if (reader.IsValue("faction"))
            {
                unsigned int const factionID = MakeID(reader.GetValueString(0));
                float const weight = reader.GetValueFloat(1);
                record->m_Population.m_Items.push_back(std::pair<unsigned int, float>(factionID, weight));
            }
            else if (reader.IsValue("path_label"))
            {
                record->m_PathLabel = true;
            }
            else if (reader.IsValue("visit"))
            {
                // Through vt+0x90, which ORs in 0x20.
                record->SetVisit((unsigned char)reader.GetValueInt(0));
            }
            else if (reader.IsValue("ids_name"))
            {
                record->m_IDsName = reader.GetValueInt(0);
            }
            else if (reader.IsValue("ids_info"))
            {
                record->m_IDsInfo = reader.GetValueInt(0);
            }
        } while (reader.ReadValue());
    }

    // FUN_06337250 after the [Zone] value loop. Returns the map's zone, or null when it was not
    // inserted (empty id, or a duplicate: no overwrite, no error), which decides whether it goes
    // onto its CSystem's zone list. Retail quirk kept: the pair's destructor (FUN_06339010)
    // releases the mesh handle the map node still holds, and the stack ZONE's destructor does
    // again -- a zone mesh is released twice for the one Archetype::Load.
    Universe::IZone* InsertZone(CZone const& record)
    {
        if (record.m_NicknameID == 0)
            return nullptr;

        std::pair<std::map<unsigned, CZone>::iterator, bool> inserted;
        {
            std::pair<unsigned, CZone> const pair(record.m_NicknameID, record);
            inserted = g_Zones.insert(pair);
        }
        if (!inserted.second)
            return nullptr;
        return &inserted.first->second;
    }

    unsigned LookupObjectBaseID(char const* nickname)
    {
        // 0633bb20 (also inlined at 06336666).
        unsigned nicknameID = CreateID(nickname);
        if (g_Bases.find(nicknameID) == g_Bases.end())
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: get_base(%s) failed.\n", g_SystemsSource, 0xbff,
                  nickname);
            return 0;
        }
        return nicknameID;
    }

    unsigned SolarGateTypeFromObjectType(unsigned objectType)
    {
        // Inlined at 06338131.
        if ((objectType & OBJ_JUMP_GATE) != 0)
            return Universe::SOLAR_GATE_JUMP_GATE;
        if ((objectType & OBJ_JUMP_HOLE) != 0)
            return Universe::SOLAR_GATE_JUMP_HOLE;
        if ((objectType & OBJ_AIRLOCK_GATE) != 0)
            return Universe::SOLAR_GATE_AIRLOCK;
        return Universe::SOLAR_GATE_NONE;
    }

    // FUN_06336380: read one [Object] section of a system file into a pool record. The key
    // order below is retail's is_value order.
    void ReadSystemObject(Universe::SystemObject& record, INIReader& reader)
    {
        memset(&record, 0, sizeof(record));
        record.visit = 0;
        bool star = false;
        if (!reader.ReadValue())
            return;

        do
        {
            if (reader.IsValue("nickname"))
            {
                // TString assignment FUN_06306020 (null -> empty).
                record.nickname = reader.GetValueString();
            }
            else if (reader.IsValue("next_ring"))
            {
                record.nextRing = reader.GetValueString();
            }
            else if (reader.IsValue("prev_ring"))
            {
                record.prevRing = reader.GetValueString();
            }
            else if (reader.IsValue("pos"))
            {
                // Value 1 is read first, then 0, then 2.
                float y = reader.GetValueFloat(1);
                float x = reader.GetValueFloat(0);
                float z = reader.GetValueFloat(2);
                record.pos.x = x;
                record.pos.y = y;
                record.pos.z = z;
            }
            else if (reader.IsValue("archetype"))
            {
                IDString name;
                name.m_ID = CreateID(reader.GetValueString());
                record.archetypeID = Archetype::GetAsteroidID(name);
            }
            else if (reader.IsValue("ids_name"))
            {
                record.idsName = reader.GetValueInt(0);
            }
            else if (reader.IsValue("ids_info") || reader.IsValue("ids_info_card") ||
                     reader.IsValue("infocard_ids"))
            {
                record.idsInfo = reader.GetValueInt(0);
            }
            else if (reader.IsValue("goto"))
            {
                record.gotoValue = CreateID(reader.GetValueString(0));
            }
            else if (reader.IsValue("dock_with"))
            {
                record.dockWith = CreateID(reader.GetValueString(0));
            }
            else if (reader.IsValue("reputation"))
            {
                record.reputation = reader.GetValueString(0);
            }
            else if (reader.IsValue("visit"))
            {
                record.visit = (unsigned char)reader.GetValueInt(0);
            }
            else if (reader.IsValue("base"))
            {
                record.baseID = LookupObjectBaseID(reader.GetValueString());
            }
            else if (reader.IsValue("star"))
            {
                star = true;
            }
        } while (reader.ReadValue());

        if (star)
            record.visit = 1;
    }

    void BuildSystemFilePath(char* fullPath, char const* relFile)
    {
        // Inlined in FUN_06337250 and FUN_06336750. No absolute-path test (unlike
        // GetFileSysPath).
        if (g_UniverseDirFs != nullptr)
        {
            char root[PATH_CHARS];
            g_UniverseDirFs->GetFileSysPath(root, PATH_CHARS);
            _makepath(fullPath, nullptr, root, relFile, nullptr);
        }
        else
        {
            CopyRelPath(fullPath, relFile);
        }
    }

}

namespace CmnUniverse
{
    // FUN_06336750: refill the shared object pool from one system file. Returns false when
    // the file does not open (the pool is left empty).
    bool LoadSystemObjectPool(char const* relFile)
    {
        g_SystemObjectPool.clear();

        char fullPath[PATH_CHARS];
        BuildSystemFilePath(fullPath, relFile);

        INIReader reader;
        if (!reader.Open(fullPath, false))
            return false;

        if (g_SystemObjectPool.capacity() < 300)
            g_SystemObjectPool.reserve(300);

        while (reader.ReadHeader())
        {
            if (!reader.IsHeader("Object"))
                continue;
            // The zero record is the function static DAT_0658a878.
            g_SystemObjectPool.push_back(Universe::SystemObject());
            ReadSystemObject(g_SystemObjectPool.back(), reader);
        }
        return true;
    }
}

namespace
{
    // FUN_06337250: one [Object] section of a system file during the universe load. Only the
    // keys below are read here; the full record is FUN_06336380's job.
    void ReadSystemFileObject(INIReader& reader, CSystem& system, UniverseLoadCarry& carry)
    {
        unsigned nicknameID = 0;
        unsigned baseID = 0;
        int idsName = 0;
        unsigned archetypeID = 0;
        unsigned gotoID = 0;
        unsigned char visit = 0;
        bool sawGoto = false;
        Vector pos;
        pos.x = -0.1f;
        pos.y = -0.1f;
        pos.z = -0.1f;

        // No value at all: the carried nickname is not written back.
        if (!reader.ReadValue())
            return;

        // The nickname the previous [Object] left behind.
        unsigned carriedNickname = carry.objectNickname;
        do
        {
            if (reader.IsValue("nickname"))
            {
                nicknameID = CreateID(reader.GetValueString(0));
                carriedNickname = nicknameID;
            }
            else if (reader.IsValue("base"))
            {
                baseID = LookupObjectBaseID(reader.GetValueString());
            }
            else if (reader.IsValue("ids_name"))
            {
                idsName = reader.GetValueInt(0);
            }
            else if (reader.IsValue("archetype"))
            {
                archetypeID = CreateID(reader.GetValueString(0));
            }
            else if (reader.IsValue("pos"))
            {
                pos.x = reader.GetValueFloat(0);
                pos.y = reader.GetValueFloat(1);
                pos.z = reader.GetValueFloat(2);
            }
            else if (reader.IsValue("visit"))
            {
                visit = (unsigned char)reader.GetValueInt(0);
            }
            else if (reader.IsValue("goto"))
            {
                // Keyed by the nickname read so far in this object, else the carried one;
                // inserted without overwrite (FUN_062fbad0).
                gotoID = CreateID(reader.GetValueString(0));
                g_GateSystems.insert(std::pair<unsigned, unsigned>(carriedNickname, gotoID));
                sawGoto = true;
            }
        } while (reader.ReadValue());

        carry.objectNickname = carriedNickname;

        if (sawGoto)
        {
            // Connection record onto CSystem+0x54 (FUN_0633e770).
            IDString archName;
            archName.m_ID = archetypeID;
            unsigned gateType = Universe::SOLAR_GATE_NONE;
            Archetype::CSolarArchetype* solarArch = Archetype::GetSolarByName(archName);
            if (solarArch != nullptr)
                gateType = SolarGateTypeFromObjectType(solarArch->m_ObjectType);

            Universe::SystemConnection connection;
            connection.gotoSystemID = gotoID;
            connection.object.m_ID = nicknameID;
            connection.objectID = carriedNickname;
            connection.pos = pos;
            connection.visit = visit;
            connection.gateType = gateType;
            system.m_Connections.push_back(connection);
        }

        // An object that names a base updates that base.
        if (baseID == 0 || !IDIsValid(baseID))
            return;
        std::map<unsigned, CBase>::iterator found = g_Bases.find(baseID);
        if (found == g_Bases.end())
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: get_base(%#X) failed.\n", g_SystemsSource, 0xbf3,
                  baseID);
            return;
        }
        // Only when the base's strid_name equals this object's ids_name; slot 25 (+0x64) takes
        // the carried nickname and slot 26 (+0x68) the visit byte.
        Universe::IBase& base = found->second;
        if (base.GetStridName() != idsName)
            return;
        base.SetSpaceObjectID(carriedNickname);
        base.SetSpaceObjectVisit(visit);
    }

    // The system-file half of FUN_06337250: every [Object] vibe is allocated first
    // (FUN_062b8de0), then the file is re-read. A file that does not open is skipped silently.
    void LoadSystemFile(CSystem& system, char const* relFile, UniverseLoadCarry& carry)
    {
        char fullPath[PATH_CHARS];
        BuildSystemFilePath(fullPath, relFile);

        INIReader reader;
        if (!reader.Open(fullPath, false))
            return;

        Reputation::SolarReps::LoadObjectVibesFromSystemINI(reader);
        reader.Reset();

        while (reader.ReadHeader())
        {
            if (reader.IsHeader("Zone"))
            {
                // The reader state is taken at the header, before any value is read.
                Universe::SystemZone entry;
                reader.GetState(entry.state);

                // The system id is the CSystem's nickname id so far (+0x4c).
                CZone stack;
                stack.m_SystemID = system.m_NicknameID;
                ReadZoneValues(reader, stack);
                Universe::IZone* const inserted = InsertZone(stack);
                if (inserted != nullptr)
                {
                    entry.zone = inserted;
                    system.m_Zones.push_back(entry);      // FUN_0633e920
                }
            }
            else if (reader.IsHeader("Music"))
            {
                if (!reader.ReadValue())
                    continue;
                do
                {
                    if (reader.IsValue("space"))
                        system.m_SpaceMusicID = CreateID(reader.GetValueString());
                } while (reader.ReadValue());
            }
            else if (reader.IsHeader("Object"))
            {
                ReadSystemFileObject(reader, system, carry);
            }
        }
    }

    void ReadBaseValues(INIReader& reader, Universe::IBase* record)
    {
        if (!reader.ReadValue())
            return;

        do
        {
            if (reader.IsValue("nickname"))
            {
                char const* text = reader.GetValueString();
                record->m_NicknameID = CreateID(text);
                record->m_Nickname = StringAlloc(text, false);
            }
            else if (reader.IsValue("strid_name"))
            {
                record->m_StridName = reader.GetValueInt(0);
            }
            else if (reader.IsValue("file"))
            {
                record->m_File = StringAlloc(reader.GetValueString(), false);
            }
            else if (reader.IsValue("system"))
            {
                record->m_SystemID = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("BGCS_base_run_by"))
            {
                record->m_BgcsBaseRunBy = reader.GetValueString();
            }
            else if (reader.IsValue("ship_sml_01"))
            {
                record->m_ShipSml[0] = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("ship_sml_02"))
            {
                record->m_ShipSml[1] = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("ship_sml_03"))
            {
                record->m_ShipSml[2] = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("ship_mdm_01"))
            {
                record->m_ShipMdm[0] = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("ship_mdm_02"))
            {
                record->m_ShipMdm[1] = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("ship_mdm_03"))
            {
                record->m_ShipMdm[2] = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("ship_lrg_01"))
            {
                record->m_ShipLrg[0] = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("ship_lrg_02"))
            {
                record->m_ShipLrg[1] = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("ship_lrg_03"))
            {
                record->m_ShipLrg[2] = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("terrain_tiny"))
            {
                record->m_TerrainTiny = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("terrain_sml"))
            {
                record->m_TerrainSml = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("terrain_mdm"))
            {
                record->m_TerrainMdm = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("terrain_lrg"))
            {
                record->m_TerrainLrg = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("terrain_dyna_01"))
            {
                record->m_TerrainDyna01 = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("terrain_dyna_02"))
            {
                record->m_TerrainDyna02 = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("autosave_forbidden"))
            {
                record->m_AutosaveForbidden = reader.GetValueBool(0);
            }
        } while (reader.ReadValue());
    }

    // FUN_06337250 after the [Base] value loop: a unique insert (FUN_0633ead0, no overwrite).
    void InsertBase(CBase const& record)
    {
        if (!IDIsValid(record.m_NicknameID))
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Failed to insert base \"%s\" into system DB due to invalid ID.\n",
                  g_SystemsSource, 0xbc0, record.m_Nickname);
            return;
        }

        bool inserted = false;
        {
            std::pair<unsigned, CBase> const pair(record.GetID(), record);
            inserted = g_Bases.insert(pair).second;
        }
        if (!inserted)
        {
            g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: %s", g_SystemsSource, 0xbbb,
                  "Failed to insert new base into system DB due to ID collision.\n");
        }
    }

    // FUN_06337250 (thiscall on the universe object DAT_0658a828). Returns the system map's
    // size, 0 when the file does not open. It also drives the reputation Vibe static store, so
    // every Vibe allocated while the universe loads is a static entry.
    unsigned LoadUniverseINI(char const* fullPath)
    {
        ClearUniverseTables();
        Reputation::Vibe::FreeStatic();          // thunk_FUN_06320550

        UniverseLoadCarry carry;
        carry.systemPos.x = 0.0f;
        carry.systemPos.y = 0.0f;
        carry.systemPos.z = 0.0f;
        carry.objectNickname = 0;

        INIReader reader;
        if (!reader.Open(fullPath, false))
            return (unsigned)g_Systems.size();

        Reputation::Vibe::BeginStaticLoad();     // FUN_06320430

        while (reader.ReadHeader())
        {
            if (reader.IsHeader("Time"))
            {
                ReadTimeBlock(reader);
            }
            else if (reader.IsHeader("System"))
            {
                // The stack CSystem's +0x74 position still holds the previous block's (see
                // UniverseLoadCarry).
                CSystem stack;
                stack.m_Pos = carry.systemPos;
                ReadSystemValues(reader, stack, carry);
                InsertSystem(stack);
                carry.systemPos = stack.m_Pos;
            }
            else if (reader.IsHeader("Base"))
            {
                CBase stack;
                ReadBaseValues(reader, &stack);
                InsertBase(stack);
            }
        }

        // FUN_06320530, only on the opened path.
        Reputation::Vibe::EndStaticLoad();

        return (unsigned)g_Systems.size();
    }
}

namespace Archetype
{
    unsigned __cdecl GetAsteroidID(IDString const& name)
    {
        return name.m_ID;
    }

    unsigned __cdecl GetDynamicAsteroidID(IDString const& name)
    {
        return name.m_ID;
    }

    unsigned __cdecl GetEquipmentID(IDString const& name)
    {
        return name.m_ID;
    }

    unsigned __cdecl GetShipID(IDString const& name)
    {
        return name.m_ID;
    }

    unsigned __cdecl GetSimpleID(IDString const& name)
    {
        return name.m_ID;
    }

    unsigned __cdecl GetSolarID(IDString const& name)
    {
        return name.m_ID;
    }

}

namespace Universe
{
    bool __cdecl Startup(char const* relPath)
    {
        // 06337060. Refcount DAT_0658a9bc.
        if (g_UniverseRefCount == 0)
        {
            ClearUniverseTables();
            Reputation::Vibe::FreeStatic();
            ReleaseUniverseDirFs();

            char fullPath[PATH_CHARS];
            GetFileSysPath(fullPath, relPath, DALib::g_Data);

            char drive[PATH_CHARS];
            char dir[PATH_CHARS];
            char directory[PATH_CHARS];
            _splitpath(fullPath, drive, dir, nullptr, nullptr);
            _makepath(directory, drive, dir, nullptr, nullptr);

            CreateUniverseDirFs(directory);

            unsigned systemCount = LoadUniverseINI(fullPath);
            if (systemCount == 0)
            {
                g_Fdump(FDUMP_ERROR, "%s(%d) : *** ERROR: could not create universe '%s'\n",
                      g_SystemsSource, 0xc2d, fullPath);
            }
        }

        g_UniverseRefCount += 1;
        return g_UniverseDirFs != nullptr;
    }

    void __cdecl Shutdown()
    {
        // 0633bd80
        g_UniverseRefCount -= 1;
        if (g_UniverseRefCount != 0)
            return;

        ClearUniverseTables();
        Reputation::Vibe::FreeStatic();
        ReleaseUniverseDirFs();
    }

    unsigned __cdecl NumSystems()
    {
        return (unsigned)g_Systems.size();
    }

    unsigned __cdecl GetSystemID(char const* nickname)
    {
        unsigned nicknameID = CreateID(nickname);
        if (g_Systems.find(nicknameID) == g_Systems.end())
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: get_system(%s) failed.\n", g_SystemsSource, 0xbe4,
                  nickname);
            return 0;
        }
        return nicknameID;
    }

    ISystem const* __cdecl GetSystem(unsigned nicknameID)
    {
        if (!IDIsValid(nicknameID))
            return nullptr;

        std::map<unsigned, CSystem>::iterator found = g_Systems.find(nicknameID);
        if (found == g_Systems.end())
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: get_system(%#X) failed.\n", g_SystemsSource, 0xbd8,
                  nicknameID);
            return nullptr;
        }
        return &found->second;
    }

    void __cdecl GetFilename(char* dest, char const* relPath)
    {
        // 0633c650 (directory file system DAT_0658a9b4). No argument checks.
        if (g_UniverseDirFs != nullptr)
        {
            char root[PATH_CHARS];
            g_UniverseDirFs->GetFileSysPath(root, PATH_CHARS);
            _makepath(dest, nullptr, root, relPath, nullptr);
            return;
        }
        strcpy(dest, relPath);
    }

    // 0633c030 / 0633c0a0: post-increment walks -- the element under the walk is returned
    // and the walk moves to its in-order successor before the return.
    ISystem* __cdecl GetFirstSystem()
    {
        g_SystemWalk = g_Systems.begin();
        if (g_SystemWalk == g_Systems.end())
            return nullptr;
        CSystem* const current = &g_SystemWalk->second;
        ++g_SystemWalk;
        return current;
    }

    ISystem* __cdecl GetNextSystem()
    {
        if (g_SystemWalk == g_Systems.end())
            return nullptr;
        CSystem* const current = &g_SystemWalk->second;
        ++g_SystemWalk;
        return current;
    }

    unsigned __cdecl NumBases()
    {
        return (unsigned)g_Bases.size();
    }

    unsigned __cdecl GetBaseID(char const* nickname)
    {
        unsigned nicknameID = CreateID(nickname);
        if (g_Bases.find(nicknameID) == g_Bases.end())
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: get_base(%s) failed.\n", g_SystemsSource, 0xbff,
                  nickname);
            return 0;
        }
        return nicknameID;
    }

    IBase* __cdecl GetBase(unsigned nicknameID)
    {
        if (!IDIsValid(nicknameID))
            return nullptr;

        std::map<unsigned, CBase>::iterator found = g_Bases.find(nicknameID);
        if (found == g_Bases.end())
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: get_base(%#X) failed.\n", g_SystemsSource, 0xbf3,
                  nicknameID);
            return nullptr;
        }
        return &found->second;
    }

    // 0633c230 / 0633c2a0: the same post-increment walks over the base map.
    IBase* __cdecl GetFirstBase()
    {
        g_BaseWalk = g_Bases.begin();
        if (g_BaseWalk == g_Bases.end())
            return nullptr;
        CBase* const current = &g_BaseWalk->second;
        ++g_BaseWalk;
        return current;
    }

    IBase* __cdecl GetNextBase()
    {
        if (g_BaseWalk == g_Bases.end())
            return nullptr;
        CBase* const current = &g_BaseWalk->second;
        ++g_BaseWalk;
        return current;
    }

    IZone const* __cdecl GetZone(unsigned nicknameID)
    {
        // 0633c310. No 0x3fffffff mask test.
        std::map<unsigned, CZone>::iterator found = g_Zones.find(nicknameID);
        if (found == g_Zones.end())
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: get_zone(%d) failed", g_SystemsSource, 0xc8e,
                  nicknameID);
            return nullptr;
        }
        return &found->second;
    }

    IZone const* __cdecl GetZone(unsigned systemID, char const* nickname)
    {
        // 0633c380. SystemId is unused: the lookup is on the global zone map.
        (void)systemID;
        char const* name = nickname;
        unsigned nicknameID = CreateID(nickname);
        std::map<unsigned, CZone>::iterator found = g_Zones.find(nicknameID);
        if (found == g_Zones.end())
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: get_zone(%s) failed", g_SystemsSource, 0xc9c,
                  name);
            return nullptr;
        }
        return &found->second;
    }

    IZone* __cdecl GetNonConstZone(unsigned systemID, char const* nickname)
    {
        (void)systemID;
        char const* name = nickname;
        unsigned nicknameID = CreateID(nickname);
        std::map<unsigned, CZone>::iterator found = g_Zones.find(nicknameID);
        if (found == g_Zones.end())
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: get_non_const_zone(%s) failed", g_SystemsSource,
                  0xcaa, name);
            return nullptr;
        }
        return &found->second;
    }

    IZone* __cdecl GetNonConstZone(unsigned systemID, unsigned nicknameID)
    {
        (void)systemID;
        std::map<unsigned, CZone>::iterator found = g_Zones.find(nicknameID);
        if (found == g_Zones.end())
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: get_non_const_zone(%d) failed", g_SystemsSource,
                  0xcb7, nicknameID);
            return nullptr;
        }
        return &found->second;
    }

    IZone const* __cdecl FirstZone(unsigned systemID)
    {
        // 0633c4f0 (zone list CSystem+0x80).
        std::map<unsigned, CSystem>::iterator found = g_Systems.find(systemID);
        if (found == g_Systems.end())
            return nullptr;
        if (found->second.m_Zones.size() == 0)
            return nullptr;
        return found->second.m_Zones.front().zone;
    }

    IZone const* __cdecl NextZone(IZone const* current)
    {
        // 0633c550. The entry is found by zone id, not by pointer.
        if (current == nullptr)
            return nullptr;

        std::map<unsigned, CSystem>::iterator found = g_Systems.find(current->GetSystem());
        if (found == g_Systems.end())
            return nullptr;

        std::list<SystemZone> const& zones = found->second.m_Zones;
        std::list<SystemZone>::const_iterator it = zones.begin();
        std::list<SystemZone>::const_iterator end = zones.end();
        for (; it != end; ++it)
        {
            if (it->zone == nullptr)
                continue;
            if (it->zone->GetID() != current->GetID())
                continue;
            ++it;
            if (it == end)
                return nullptr;
            return it->zone;
        }
        return nullptr;
    }

    unsigned __cdecl GetGateSystem(unsigned nicknameID)
    {
        // 0633c5e0. Map DAT_0658a868: object id -> goto system.
        std::map<unsigned, unsigned>::iterator found = g_GateSystems.find(nicknameID);
        if (found == g_GateSystems.end())
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: get_gate_system(%d) failed", g_SystemsSource,
                  0xd15, nicknameID);
            return 0;
        }
        return found->second;
    }
}

// NewSpatial / FreeSpatial and the spatial partitions live in common_spatial.cpp.
