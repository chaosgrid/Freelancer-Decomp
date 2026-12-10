// The universe: the load of the universe INI and the Universe:: API over the systems, bases,
// zones and jump gates.
//
// Startup reads the universe file and every system file into the system, base, zone and gate
// maps; Shutdown clears them. The accessors (GetSystem, GetBase, GetZone, FirstZone /
// NextZone, GetFirst* / GetNext*, GetGateSystem, the archetype id lookups) read those maps.
// CSystem is in UniverseSystem.cpp, CBase in UniverseBase.cpp, CZone in
// Zone.cpp.
//
// Retail: Common.dll, Common\Systems.cpp.

#include "Common/Universe.h"
#include "UniverseInternal.h"

#include "Common/Archetype.h"
#include "Common/EqObjArchetype.h"
#include "Common/IObjDB.h"
#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/CmnMisc.h"
#include "Common/Reputation.h"
#include "Zone.h"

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

// Helpers local to this file.
namespace
{
    const char g_SystemsSource[] = "E:\\FL\\Scratch\\Source\\Common\\Systems.cpp";
    const unsigned long PATH_CHARS = 0x104;
    // File-local shorthand for FLIDMaker::ID_VALUE_MASK, the value bits of an id.
    const unsigned ID_VALUE_MASK = FLIDMaker::ID_VALUE_MASK;

    int g_UniverseRefCount = 0;
    IFileSystem* g_UniverseDirFs = nullptr;


    // The universe tables: the system, base and zone maps and the gate map. As in the
    // original, the records sit by value in the map nodes, copied from a stack record through
    // an {id, record} pair (LoadUniverseINI).
    std::map<unsigned, CSystem> g_Systems;
    std::map<unsigned, CBase> g_Bases;
    std::map<unsigned, CZone> g_Zones;
    std::map<unsigned, unsigned> g_GateSystems;

    // The GetFirst/GetNext walks. The original keeps a bare node
    // pointer that starts as 0 and is written only by those four functions, so a GetNext
    // before any GetFirst dereferences it; a value-initialised iterator is the same null node.
    std::map<unsigned, CSystem>::iterator g_SystemWalk;
    std::map<unsigned, CBase>::iterator g_BaseWalk;
} // namespace

namespace CmnUniverse
{
    // The shared [Object] record pool of ISystem::GetObjectCount / GetSystemObject.
    std::vector<Universe::SystemObject> g_SystemObjectPool;
    // The CSystem whose file the pool currently holds. Never reset, as in the original.
    CSystem const* g_SystemObjectPoolOwner = nullptr;
}

// Types and helpers local to this file.
namespace
{
    // Locals of LoadUniverseINI that outlive one INI section, because the original never
    // re-initialises them per section: the stack CSystem's position (a [System] without
    // pos / real_pos keeps the previous block's) and the [Object] nickname (an object without a
    // nickname key uses the previous object's). The original starts them with whatever the
    // stack held; here both start at zero.
    struct UniverseLoadCarry
    {
        Vector SystemPos;
        unsigned ObjectNickname;
    };

    void LoadSystemFile(CSystem& system, char const* relFile, UniverseLoadCarry& carry);

    void ReleaseUniverseDirFs()
    {
        if (g_UniverseDirFs == nullptr)
            return;

        g_UniverseDirFs->Release();
        g_UniverseDirFs = nullptr;
    }

    // The four erases Startup, LoadUniverseINI and Shutdown make, in this order. Strings are
    // StringCache pointers and are never freed. The walk iterators are reset too; the original
    // leaves them pointing into the erased nodes.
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
    // not null-checked. The Desc layout is asserted in ReadFile.h.
    void CreateUniverseDirFs(char const* directory)
    {
        FileSystemDesc desc;
        desc.Init(directory, "FileSystem");
        desc.Implementation = "DOS";

        void* object = nullptr;
        Genresult result = DALib::g_Dacom->CreateInstance(&desc, &object);
        g_UniverseDirFs = (result == GR_OK) ? reinterpret_cast<IFileSystem*>(object) : nullptr;
    }

    bool IDIsValid(unsigned nicknameID)
    {
        return (nicknameID & ID_VALUE_MASK) != 0;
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

    // LoadUniverseINI's [System] value loop. The "file" key parses that system's own ini on the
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
                record.NicknameID = CreateID(text);
                record.Nickname.Value = StringAlloc(text, false);
            }
            else if (record.ReadCommINIData(reader))
            {
                // msg_id_prefix -> CCommReferrable::m_MsgIDPrefix.
            }
            else if (reader.IsValue("file"))
            {
                record.File.Value = StringAlloc(reader.GetValueString(), false);
                LoadSystemFile(record, record.File.Value, carry);
            }
            else if (reader.IsValue("strid_name"))
            {
                record.StridName = reader.GetValueInt(0);
            }
            else if (reader.IsValue("ids_info"))
            {
                record.IDsInfo = reader.GetValueInt(0);
            }
            else if (reader.IsValue("visit"))
            {
                record.Visit = (unsigned char)reader.GetValueInt(0);
            }
            else if (reader.IsValue("NavMapScale"))
            {
                record.NavMapScale = reader.GetValueFloat(0);
            }
            else if (reader.IsValue("links"))
            {
                // Recognised; the value is not read.
            }
            else if (reader.IsValue("pos"))
            {
                // z is 0.0 when value 2 is empty.
                record.Pos.x = reader.GetValueFloat(0);
                record.Pos.y = reader.GetValueFloat(1);
                if (reader.IsValueEmpty(2))
                    record.Pos.z = 0.0f;
                else
                    record.Pos.z = reader.GetValueFloat(2);
            }
            else if (reader.IsValue("real_pos"))
            {
                record.Pos.x = reader.GetValueFloat(0);
                record.Pos.y = reader.GetValueFloat(1);
                record.Pos.z = reader.GetValueFloat(2);
            }
        } while (reader.ReadValue());
    }

    // LoadUniverseINI after the [System] value loop. A unique insert (no overwrite);
    // the pair is destroyed before the collision error. The msg_id_prefix check runs either
    // way.
    void InsertSystem(CSystem& record)
    {
        if (!IDIsValid(record.NicknameID))
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Failed to insert system \"%s\" into system DB due to invalid ID.\n",
                  g_SystemsSource, 0xb39, record.Nickname.Value);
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
        // story/tutorial systems (exact, case-sensitive match). "St03" is listed twice, as in
        // the original.
        if (record.GetMsgIDPrefix().Length != 0)
            return;

        static char const* const SYSTEMS_WITHOUT_PREFIX[] = {
            "St01", "St02", "St03", "St02b", "St02c", "St03", "St03b", "Tut", "Ew05",
            "FP7_system", "Ew06",
        };
        char const* name = record.Nickname.Value;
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
        char const* Name;
        unsigned Value;
    };

    // Retail: 0x063362d0
    unsigned ParseZoneShape(char const* text)
    {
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
            if (_stricmp(text, SHAPES[index].Name) == 0)
                return SHAPES[index].Value;
        }

        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: invalid ZoneShape \'%s\'\n", g_SystemsSource, 0x24c,
              text);
        return Universe::ZONE_SHAPE_INVALID;
    }

    // The path copy of LoadUniverseINI / LoadSystemObjectPool without the universe directory
    // file system. The original's copy into the stack buffer is unbounded; here it stops at
    // the end of the buffer.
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

} // namespace

// LoadUniverseINI's [Zone] value loop; the caller sets the system id.
void CZone::ReadZoneValues(INIReader& reader)
{
    if (!reader.ReadValue())
        return;

    do
    {
        if (reader.IsValue("nickname") || reader.IsValue("name"))
        {
            // Only the id; the text is not kept.
            m_NicknameID = CreateID(reader.GetValueString());
        }
        else if (reader.IsValue("pos"))
        {
            m_Pos.x = reader.GetValueFloat(0);
            m_Pos.y = reader.GetValueFloat(1);
            m_Pos.z = reader.GetValueFloat(2);
        }
        else if (reader.IsValue("rotate"))
        {
            Vector angles;
            angles.x = reader.GetValueFloat(0);
            angles.y = reader.GetValueFloat(1);
            angles.z = reader.GetValueFloat(2);
            m_Orientation = EulerMatrix(angles);
        }
        else if (reader.IsValue("shape"))
        {
            m_Shape = ParseZoneShape(reader.GetValueString(0));
        }
        else if (reader.IsValue("size"))
        {
            m_Size.x = reader.GetValueFloat(0);
            if (reader.IsValueEmpty(1))
                m_Size.y = 0.0f;
            else
                m_Size.y = reader.GetValueFloat(1);
            if (reader.IsValueEmpty(2))
                m_Size.z = 0.0f;
            else
                m_Size.z = reader.GetValueFloat(2);
        }
        else if (reader.IsValue("mesh"))
        {
            // The result is dropped.
            Archetype::LoadMesh(reader.GetValueString(0), &m_MeshHandle, nullptr);
        }
        else if (reader.IsValue("edge_fraction"))
        {
            // Compared unrounded; unordered clamps to 1.0.
            double const value = reader.GetValueFloat(0);
            if (value < 0.0)
                m_EdgeFraction = 0.0f;
            else if (value < 1.0)
                m_EdgeFraction = (float)value;
            else
                m_EdgeFraction = 1.0f;
        }
        else if (reader.IsValue("property_flags"))
        {
            m_PropertyFlags |= (unsigned)reader.GetValueInt(0);
        }
        else if (reader.IsValue("property_fog_color"))
        {
            double const INV255 = 0.00392156862745098;
            m_FogColor.x = (float)(reader.GetValueFloat(0) * INV255);
            m_FogColor.y = (float)(reader.GetValueFloat(1) * INV255);
            m_FogColor.z = (float)(reader.GetValueFloat(2) * INV255);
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
                zoneID.ID = m_NicknameID;
                g_Fdump(FDUMP_ERROR,
                      "%s(%d) : *** ERROR: drag modifier should be >= 1.0  in zone (%s) in file (%s)",
                      g_SystemsSource, 0x9cd, zoneID.GetString(), fileName);
            }
            if (value < 1.0f)
                m_DragModifier = 1.0f;
            else
                m_DragModifier = value;
            if (value > 1.0f)
                m_PropertyFlags |= Universe::ZONE_PROP_DRAG;
        }
        else if (reader.IsValue("damage"))
        {
            // The flag test uses the unrounded value.
            double const value = reader.GetValueFloat(0);
            m_Damage = (float)value;
            if (value > 0.0)
                m_PropertyFlags |= Universe::ZONE_PROP_DAMAGE;
        }
        else if (reader.IsValue("interference"))
        {
            // The flag test uses the unrounded value; unordered sets it.
            double const value = reader.GetValueFloat(0);
            m_Interference = (float)value;
            if (value != 0.0)
                m_PropertyFlags |= Universe::ZONE_PROP_INTERFERENCE;
        }
        else if (reader.IsValue("music"))
        {
            m_MusicID = CreateID(reader.GetValueString());
            m_PropertyFlags |= Universe::ZONE_PROP_MUSIC;
        }
        else if (reader.IsValue("spacedust"))
        {
            m_Spacedust.Value = StringAlloc(reader.GetValueString(), false);
            m_PropertyFlags |= Universe::ZONE_PROP_SPACEDUST;
        }
        else if (reader.IsValue("spacedust_maxparticles"))
        {
            m_SpacedustMaxParticles = reader.GetValueInt(0);
        }
        else if (reader.IsValue("faction"))
        {
            unsigned int const factionID = MakeID(reader.GetValueString(0));
            float const weight = reader.GetValueFloat(1);
            m_Population.Items.push_back(std::pair<unsigned int, float>(factionID, weight));
        }
        else if (reader.IsValue("path_label"))
        {
            m_PathLabel = true;
        }
        else if (reader.IsValue("visit"))
        {
            // Through SetVisit, which ORs in 0x20.
            SetVisit((unsigned char)reader.GetValueInt(0));
        }
        else if (reader.IsValue("ids_name"))
        {
            m_IDsName = reader.GetValueInt(0);
        }
        else if (reader.IsValue("ids_info"))
        {
            m_IDsInfo = reader.GetValueInt(0);
        }
    } while (reader.ReadValue());
}

namespace
{
    // LoadUniverseINI after the [Zone] value loop. Returns the map's zone, or null when it was
    // not inserted (empty id, or a duplicate: no overwrite, no error), which decides whether it
    // goes onto its CSystem's zone list. As in the original, the pair's destructor (~CZone)
    // releases the mesh handle the map node still holds, and the stack zone's destructor does
    // again -- a zone mesh is released twice for the one Archetype::LoadMesh.
    Universe::IZone* InsertZone(CZone const& record)
    {
        if (record.GetNicknameID() == 0)
            return nullptr;

        std::pair<std::map<unsigned, CZone>::iterator, bool> inserted;
        {
            std::pair<unsigned, CZone> const pair(record.GetNicknameID(), record);
            inserted = g_Zones.insert(pair);
        }
        if (!inserted.second)
            return nullptr;
        return &inserted.first->second;
    }

    // Also inlined in ReadSystemObject.
    // Retail: 0x0633bb20
    unsigned LookupObjectBaseID(char const* nickname)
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

    unsigned SolarGateTypeFromObjectType(unsigned objectType)
    {
        // Inlined in LoadUniverseINI.
        if ((objectType & OBJ_JUMP_GATE) != 0)
            return Universe::SOLAR_GATE_JUMP_GATE;
        if ((objectType & OBJ_JUMP_HOLE) != 0)
            return Universe::SOLAR_GATE_JUMP_HOLE;
        if ((objectType & OBJ_AIRLOCK_GATE) != 0)
            return Universe::SOLAR_GATE_AIRLOCK;
        return Universe::SOLAR_GATE_NONE;
    }

    // Read one [Object] section of a system file into a pool record. The key
    // order below is the original's IsValue order.
    // Retail: 0x06336380
    void ReadSystemObject(Universe::SystemObject& record, INIReader& reader)
    {
        memset(&record, 0, sizeof(record));
        record.Visit = 0;
        bool star = false;
        if (!reader.ReadValue())
            return;

        do
        {
            if (reader.IsValue("nickname"))
            {
                // FixedString assignment (null -> empty).
                record.Nickname = reader.GetValueString();
            }
            else if (reader.IsValue("next_ring"))
            {
                record.NextRing = reader.GetValueString();
            }
            else if (reader.IsValue("prev_ring"))
            {
                record.PrevRing = reader.GetValueString();
            }
            else if (reader.IsValue("pos"))
            {
                // Value 1 is read first, then 0, then 2.
                float y = reader.GetValueFloat(1);
                float x = reader.GetValueFloat(0);
                float z = reader.GetValueFloat(2);
                record.Pos.x = x;
                record.Pos.y = y;
                record.Pos.z = z;
            }
            else if (reader.IsValue("archetype"))
            {
                IDString name;
                name.ID = CreateID(reader.GetValueString());
                record.ArchetypeID = Archetype::GetAsteroidID(name);
            }
            else if (reader.IsValue("ids_name"))
            {
                record.IDsName = reader.GetValueInt(0);
            }
            else if (reader.IsValue("ids_info") || reader.IsValue("ids_info_card") ||
                     reader.IsValue("infocard_ids"))
            {
                record.IDsInfo = reader.GetValueInt(0);
            }
            else if (reader.IsValue("goto"))
            {
                record.GotoValue = CreateID(reader.GetValueString(0));
            }
            else if (reader.IsValue("dock_with"))
            {
                record.DockWith = CreateID(reader.GetValueString(0));
            }
            else if (reader.IsValue("reputation"))
            {
                record.Reputation = reader.GetValueString(0);
            }
            else if (reader.IsValue("visit"))
            {
                record.Visit = (unsigned char)reader.GetValueInt(0);
            }
            else if (reader.IsValue("base"))
            {
                record.BaseID = LookupObjectBaseID(reader.GetValueString());
            }
            else if (reader.IsValue("star"))
            {
                star = true;
            }
        } while (reader.ReadValue());

        if (star)
            record.Visit = 1;
    }

    void BuildSystemFilePath(char* fullPath, char const* relFile)
    {
        // Inlined in LoadUniverseINI and LoadSystemObjectPool. No absolute-path test (unlike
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

} // namespace

namespace CmnUniverse
{
    // Refill the shared object pool from one system file. Returns false when
    // the file does not open (the pool is left empty).
    // Retail: 0x06336750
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
            g_SystemObjectPool.push_back(Universe::SystemObject());
            ReadSystemObject(g_SystemObjectPool.back(), reader);
        }
        return true;
    }
}

// Helpers local to this file.
namespace
{
    // LoadUniverseINI: one [Object] section of a system file during the universe load. Only
    // the keys below are read here; the full record is ReadSystemObject's job.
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
        unsigned carriedNickname = carry.ObjectNickname;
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
                // inserted without overwrite.
                gotoID = CreateID(reader.GetValueString(0));
                g_GateSystems.insert(std::pair<unsigned, unsigned>(carriedNickname, gotoID));
                sawGoto = true;
            }
        } while (reader.ReadValue());

        carry.ObjectNickname = carriedNickname;

        if (sawGoto)
        {
            // A connection record onto the system's connection list.
            IDString archName;
            archName.ID = archetypeID;
            unsigned gateType = Universe::SOLAR_GATE_NONE;
            Archetype::CSolarArchetype* solarArch = Archetype::GetSolarByName(archName);
            if (solarArch != nullptr)
                gateType = SolarGateTypeFromObjectType(solarArch->ObjectType);

            Universe::SystemConnection connection;
            connection.GotoSystemID = gotoID;
            connection.Object.ID = nicknameID;
            connection.ObjectID = carriedNickname;
            connection.Pos = pos;
            connection.Visit = visit;
            connection.GateType = gateType;
            system.AddConnection(connection);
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
        // Only when the base's strid_name equals this object's ids_name; SetSpaceObjectID takes
        // the carried nickname and SetSpaceObjectVisit the visit byte.
        Universe::IBase& base = found->second;
        if (base.GetStridName() != idsName)
            return;
        base.SetSpaceObjectID(carriedNickname);
        base.SetSpaceObjectVisit(visit);
    }

    // The system-file half of LoadUniverseINI: every [Object] vibe is allocated first, then
    // the file is re-read. A file that does not open is skipped silently.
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
                reader.GetState(entry.ReaderState);

                // The system id is the CSystem's nickname id so far.
                CZone stack;
                stack.SystemID = system.NicknameID;
                stack.ReadZoneValues(reader);
                Universe::IZone* const inserted = InsertZone(stack);
                if (inserted != nullptr)
                {
                    entry.Zone = inserted;
                    system.AddZone(entry);
                }
            }
            else if (reader.IsHeader("Music"))
            {
                if (!reader.ReadValue())
                    continue;
                do
                {
                    if (reader.IsValue("space"))
                        system.SetSpaceMusicID(CreateID(reader.GetValueString()));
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
                record->NicknameID = CreateID(text);
                record->Nickname.Value = StringAlloc(text, false);
            }
            else if (reader.IsValue("strid_name"))
            {
                record->StridName = reader.GetValueInt(0);
            }
            else if (reader.IsValue("file"))
            {
                record->File.Value = StringAlloc(reader.GetValueString(), false);
            }
            else if (reader.IsValue("system"))
            {
                record->SystemID = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("BGCS_base_run_by"))
            {
                record->BgcsBaseRunBy = reader.GetValueString();
            }
            else if (reader.IsValue("ship_sml_01"))
            {
                record->ShipSml[0] = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("ship_sml_02"))
            {
                record->ShipSml[1] = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("ship_sml_03"))
            {
                record->ShipSml[2] = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("ship_mdm_01"))
            {
                record->ShipMdm[0] = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("ship_mdm_02"))
            {
                record->ShipMdm[1] = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("ship_mdm_03"))
            {
                record->ShipMdm[2] = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("ship_lrg_01"))
            {
                record->ShipLrg[0] = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("ship_lrg_02"))
            {
                record->ShipLrg[1] = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("ship_lrg_03"))
            {
                record->ShipLrg[2] = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("terrain_tiny"))
            {
                record->TerrainTiny = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("terrain_sml"))
            {
                record->TerrainSml = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("terrain_mdm"))
            {
                record->TerrainMdm = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("terrain_lrg"))
            {
                record->TerrainLrg = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("terrain_dyna_01"))
            {
                record->TerrainDyna01 = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("terrain_dyna_02"))
            {
                record->TerrainDyna02 = CreateID(reader.GetValueString());
            }
            else if (reader.IsValue("autosave_forbidden"))
            {
                record->AutosaveForbidden = reader.GetValueBool(0);
            }
        } while (reader.ReadValue());
    }

    // LoadUniverseINI after the [Base] value loop: a unique insert (no overwrite).
    void InsertBase(CBase const& record)
    {
        if (!IDIsValid(record.NicknameID))
        {
            g_Fdump(FDUMP_ERROR,
                  "%s(%d) : *** ERROR: Failed to insert base \"%s\" into system DB due to invalid ID.\n",
                  g_SystemsSource, 0xbc0, record.Nickname.Value);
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

    // Returns the system map's size, 0 when the file does not open. It also drives the
    // reputation Vibe static store, so every Vibe allocated while the universe loads is a
    // static entry.
    // Retail: 0x06337250
    unsigned LoadUniverseINI(char const* fullPath)
    {
        ClearUniverseTables();
        Reputation::Vibe::FreeStatic();

        UniverseLoadCarry carry;
        carry.SystemPos.x = 0.0f;
        carry.SystemPos.y = 0.0f;
        carry.SystemPos.z = 0.0f;
        carry.ObjectNickname = 0;

        INIReader reader;
        if (!reader.Open(fullPath, false))
            return (unsigned)g_Systems.size();

        Reputation::Vibe::BeginStaticLoad();

        while (reader.ReadHeader())
        {
            if (reader.IsHeader("Time"))
            {
                ReadTimeBlock(reader);
            }
            else if (reader.IsHeader("System"))
            {
                // The stack CSystem's position still holds the previous block's (see
                // UniverseLoadCarry).
                CSystem stack;
                stack.Pos = carry.SystemPos;
                ReadSystemValues(reader, stack, carry);
                InsertSystem(stack);
                carry.SystemPos = stack.Pos;
            }
            else if (reader.IsHeader("Base"))
            {
                CBase stack;
                ReadBaseValues(reader, &stack);
                InsertBase(stack);
            }
        }

        // Only on the opened path.
        Reputation::Vibe::EndStaticLoad();

        return (unsigned)g_Systems.size();
    }
} // namespace

namespace Archetype
{
    unsigned __cdecl GetAsteroidID(IDString const& name)
    {
        return name.ID;
    }

    unsigned __cdecl GetDynamicAsteroidID(IDString const& name)
    {
        return name.ID;
    }

    unsigned __cdecl GetEquipmentID(IDString const& name)
    {
        return name.ID;
    }

    unsigned __cdecl GetShipID(IDString const& name)
    {
        return name.ID;
    }

    unsigned __cdecl GetSimpleID(IDString const& name)
    {
        return name.ID;
    }

    unsigned __cdecl GetSolarID(IDString const& name)
    {
        return name.ID;
    }

}

namespace Universe
{
    // Retail: 0x06337060
    bool __cdecl Startup(char const* relPath)
    {
        if (g_UniverseRefCount == 0)
        {
            ClearUniverseTables();
            Reputation::Vibe::FreeStatic();
            ReleaseUniverseDirFs();

            char fullPath[PATH_CHARS];
            GetFileSysPath(fullPath, relPath, DALib::g_DataFileSystem);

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

    // Retail: 0x0633bd80
    void __cdecl Shutdown()
    {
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

    // Retail: 0x0633c650
    void __cdecl GetFilename(char* dest, char const* relPath)
    {
        // No argument checks.
        if (g_UniverseDirFs != nullptr)
        {
            char root[PATH_CHARS];
            g_UniverseDirFs->GetFileSysPath(root, PATH_CHARS);
            _makepath(dest, nullptr, root, relPath, nullptr);
            return;
        }
        strcpy(dest, relPath);
    }

    // Post-increment walks -- the element under the walk is returned and the walk moves to
    // its in-order successor before the return.
    // Retail: 0x0633c030
    ISystem* __cdecl GetFirstSystem()
    {
        g_SystemWalk = g_Systems.begin();
        if (g_SystemWalk == g_Systems.end())
            return nullptr;
        CSystem* const current = &g_SystemWalk->second;
        ++g_SystemWalk;
        return current;
    }

    // Retail: 0x0633c0a0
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

    // The same post-increment walks over the base map.
    // Retail: 0x0633c230
    IBase* __cdecl GetFirstBase()
    {
        g_BaseWalk = g_Bases.begin();
        if (g_BaseWalk == g_Bases.end())
            return nullptr;
        CBase* const current = &g_BaseWalk->second;
        ++g_BaseWalk;
        return current;
    }

    // Retail: 0x0633c2a0
    IBase* __cdecl GetNextBase()
    {
        if (g_BaseWalk == g_Bases.end())
            return nullptr;
        CBase* const current = &g_BaseWalk->second;
        ++g_BaseWalk;
        return current;
    }

    // Retail: 0x0633c310
    IZone const* __cdecl GetZone(unsigned nicknameID)
    {
        // No ID_VALUE_MASK test.
        std::map<unsigned, CZone>::iterator found = g_Zones.find(nicknameID);
        if (found == g_Zones.end())
        {
            g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: get_zone(%d) failed", g_SystemsSource, 0xc8e,
                  nicknameID);
            return nullptr;
        }
        return &found->second;
    }

    // Retail: 0x0633c380
    IZone const* __cdecl GetZone(unsigned systemID, char const* nickname)
    {
        // systemID is unused: the lookup is on the global zone map.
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

    // Retail: 0x0633c4f0
    IZone const* __cdecl FirstZone(unsigned systemID)
    {
        std::map<unsigned, CSystem>::iterator found = g_Systems.find(systemID);
        if (found == g_Systems.end())
            return nullptr;
        if (found->second.GetZoneList().size() == 0)
            return nullptr;
        return found->second.GetZoneList().front().Zone;
    }

    // Retail: 0x0633c550
    IZone const* __cdecl NextZone(IZone const* current)
    {
        // The entry is found by zone id, not by pointer.
        if (current == nullptr)
            return nullptr;

        std::map<unsigned, CSystem>::iterator found = g_Systems.find(current->GetSystem());
        if (found == g_Systems.end())
            return nullptr;

        std::list<SystemZone> const& zones = found->second.GetZoneList();
        std::list<SystemZone>::const_iterator it = zones.begin();
        std::list<SystemZone>::const_iterator end = zones.end();
        for (; it != end; ++it)
        {
            if (it->Zone == nullptr)
                continue;
            if (it->Zone->GetID() != current->GetID())
                continue;
            ++it;
            if (it == end)
                return nullptr;
            return it->Zone;
        }
        return nullptr;
    }

    // Retail: 0x0633c5e0
    unsigned __cdecl GetGateSystem(unsigned nicknameID)
    {
        // The gate map: object id -> goto system.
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

// NewSpatial / FreeSpatial and the spatial partitions live in Spatial.cpp.
