// Universe: the star-system and zone database of Common.dll, loaded from the universe ini files.
//
// ISystem and IZone describe a system and its zones, and Startup / Shutdown build and free the
// tables. Maps are the port's std::map, not VC6's. The zone implementation is CZone
// (Zone.h). See docs/re/common.md (Universe).
//
// Retail: Common.dll, Common\Systems.cpp.

#pragma once

#include "Exports.h"

#include "FLIDMaker.h"
#include "INIReader.h"
#include "Csys.h"
#include "WeightedVector.h"
#include "FixedString.h"
#include "Archetype.h"           // CacheString (IBase / ISystem nickname and file, CZone spacedust)

#include <list>

namespace Geometry { struct Sphere; struct Frustum; } // Geometry.h
namespace CmnAsteroid { struct LootableZoneEntry; }   // AsteroidSystem.h
#include "Spatial.h"

// Not nested in Universe. Default 1/60 before [Time].
COMMON_API extern double g_DaysPerSecond;

namespace Archetype
{
    struct CAsteroidArchetype;
    struct CEquipmentArchetype;
    struct Explosion;
    struct MotorData;
    struct CRootArchetype;
    struct CShipArchetype;
    struct CSolarArchetype;
}

// The bits of the visit byte of a system, zone or solar ([Object] "visit", the player's visit
// map, Universe::*::GetVisit): what the player knows of it. The client knowledge map ORs the
// object's own byte with the player's map. Bits 0x20 (CZone::SetVisit) and 0x40 / 0x80 are
// not named.
enum VisitFlag
{
    VISIT_SHOWN = 0x01,        // visited / known: shown on the nav map
    VISIT_EXTRA_INFO = 0x02,    // the base infocard's extra text (entry->ExtraIDs)
    VISIT_COMMODITIES = 0x04,  // the infocard's commodity list
    VISIT_EQUIPMENT = 0x08,    // the infocard's equipment list (for a zone: its info)
    VISIT_SHIPS = 0x10,        // the infocard's ship list
};

namespace Universe
{
    struct IZone;

    // One jump connection of a system: the record the universe loader adds to the system's
    // connection list after every [Object] carrying a `goto` key.
    // ISystem::GetConnectionCount / GetConnection hand them out;
    // Server.dll pub::System::EnumerateConnections is the only reader.
    struct SystemConnection
    {
        unsigned GotoSystemID;  // CreateID(goto value 0)
        IDString Object;       // the [Object] nickname id
        unsigned ObjectID;      // the same nickname id
        Vector Pos;             // the [Object] pos (default -0.1f each)
        unsigned char Visit;    // the [Object] visit byte
        unsigned GateType;      // SolarGateType of the goto object's solar archetype
    };

    // One [Object] record of a system file as ReadSystemObject reads it (zeroed, then the
    // keys below). ISystem::GetObjectCount / GetSystemObject hand them out from the shared
    // object pool; Server.dll pub::System::EnumerateObjects and pub::GF::GetBasePosition are
    // the readers.
    struct SystemObject
    {
        FixedString<64> Nickname;   // "nickname"
        Vector Pos;             // "pos"
        unsigned ArchetypeID;   // "archetype" (CreateID -> Archetype::GetAsteroidID)
        int IDsName;            // "ids_name"
        int IDsInfo;            // "ids_info" / "ids_info_card" / "infocard_ids"
        FixedString<32> Reputation; // "reputation"
        unsigned DockWith;      // "dock_with"
        unsigned GotoValue;          // "goto"
        unsigned BaseID;        // "base" (0 when the base lookup fails)
        FixedString<64> NextRing;   // "next_ring"
        FixedString<64> PrevRing;   // "prev_ring"
        unsigned char Visit;    // "visit"; forced to 1 by a "star" key
    };

    // One entry of a system's zone list: the INIReader state captured at the zone's [Zone]
    // header and the zone as it sits in the zone map. The universe loader appends it only
    // when the zone map insert succeeded.
    struct SystemZone
    {
        INIReader::State ReaderState;
        IZone const* Zone;
    };

    // Universe::ISystem -- the interface of a star system. The concrete class is
    // CmnUniverse::CSystem (src/Game/Common/Universe/UniverseInternal.h, UniverseSystem.cpp):
    // ISystem + CCommReferrable + the tables the functions hand out. The original interface
    // carries no data; the data members below are the port's storage for the scalar getters:
    // they stay on the interface because about seventy readers across Common, Server and
    // freelancer read them directly. CSystem's getters return exactly these fields, so both
    // paths agree. Functions are named after the field or behaviour their original body shows.
    struct ISystem
    {
        virtual unsigned GetID() const = 0;
        // Forwards to CCommReferrable::GetMsgIDPrefix. The same name as CCommReferrable's
        // virtual, so CSystem's one override serves both bases, as in the original.
        virtual FixedString<64> const& GetMsgIDPrefix() const = 0;
        virtual char const* GetNickname() const = 0;
        virtual int GetStridName() const = 0;
        virtual int GetIDsInfo() const = 0;
        virtual char const* GetFile() const = 0;
        // The zone list the loader filled.
        virtual std::list<SystemZone> const* GetZones() const = 0;
        // The zone BSP, built from the zone list on first use.
        virtual ISpatialPartition* GetZoneTree() const = 0;
        // The property flags at a sphere -- the OR of every touched zone whose flags carry
        // none of ZONE_PROP_OBJECT_ZONE, plus the flags of the smallest-radius touched zone
        // that carries some.
        virtual unsigned GetSphereProperties(Geometry::Sphere const* query) const = 0;
        // The OR of the property flags of every zone the sphere touches; Server's
        // pub::System::GetNestedProperties forwards to it.
        virtual unsigned GetNestedProperties(Geometry::Sphere const* query) const = 0;
        // The smallest-radius zone containing point.
        virtual IZone const* GetSmallestZoneAt(Vector const* point) const = 0;
        // As GetSmallestZoneAt, among zones with a physical effect.
        virtual IZone const* GetSmallestPhysicalZoneAt(Vector const* point) const = 0;
        // As GetSmallestZoneAt, among zones whose property flags share a bit with mask.
        virtual IZone const* GetSmallestZoneWithPropertiesAt(Vector const* point, unsigned mask) const = 0;
        // The number of SystemConnection records.
        virtual int GetConnectionCount() const = 0;
        // Copies connection [index] when it exists and returns true; false out of range (the
        // original returns false on every path).
        virtual bool GetConnection(unsigned index, SystemConnection* out) const = 0;
        // Loads the shared object pool from this system's file (LoadSystemObjectPool) unless
        // it already holds it, then the pool's record count.
        virtual int GetObjectCount() const = 0;
        // Copies object [index] of the pool; false past either count.
        // Not "GetObject": <wingdi.h> defines that name as a macro.
        virtual bool GetSystemObject(unsigned index, SystemObject* out) const = 0;
        virtual Vector const* GetPos() const = 0;
        virtual unsigned char GetVisit() const = 0;
        virtual void SetVisit(unsigned char newVisit) = 0;
        virtual float GetNavMapScale() const = 0;
        virtual unsigned GetSpaceMusic() const = 0;          // [Music] space

        unsigned NicknameID;
        CacheString Nickname;
        CacheString File;
        int StridName;
        int IDsInfo;
        unsigned char Visit;
        float NavMapScale;
        Vector Pos;
    };

    // Universe::IBase -- the interface of a base of the universe. The concrete class is
    // CmnUniverse::CBase; the universe loader builds one per [Base] block of universe.ini.
    // Every function is a one-instruction getter/setter of a field and is named after that
    // field's universe.ini key. As with ISystem and IZone, the data members stay on the
    // interface because readers across Common, Server and freelancer read them directly; the
    // functions return exactly these fields.
    struct IBase
    {
        // The getters of the [Base] keys.
        virtual unsigned GetID() const = 0;
        virtual char const* GetNickname() const = 0;
        virtual int GetStridName() const = 0;
        virtual char const* GetFile() const = 0;
        virtual unsigned GetSystem() const = 0;
        // c_str of the BGCS_base_run_by string (its buffer, or the library's shared empty
        // string when it never got one).
        virtual char const* GetBgcsBaseRunBy() const = 0;
        virtual unsigned GetShipSml01() const = 0;
        virtual unsigned GetShipSml02() const = 0;
        virtual unsigned GetShipSml03() const = 0;
        virtual unsigned GetShipMdm01() const = 0;
        virtual unsigned GetShipMdm02() const = 0;
        virtual unsigned GetShipMdm03() const = 0;
        virtual unsigned GetShipLrg01() const = 0;
        virtual unsigned GetShipLrg02() const = 0;
        virtual unsigned GetShipLrg03() const = 0;
        virtual unsigned GetTerrainTiny() const = 0;
        virtual unsigned GetTerrainSml() const = 0;
        virtual unsigned GetTerrainMdm() const = 0;
        virtual unsigned GetTerrainLrg() const = 0;
        virtual unsigned GetTerrainDyna01() const = 0;
        virtual unsigned GetTerrainDyna02() const = 0;
        virtual bool IsAutosaveForbidden() const = 0;
        virtual void SetSystem(unsigned newSystemID) = 0;
        virtual unsigned GetSpaceObjectID() const = 0;
        virtual unsigned char GetSpaceObjectVisit() const = 0;
        virtual void SetSpaceObjectID(unsigned newSpaceObjectID) = 0;
        virtual void SetSpaceObjectVisit(unsigned char newVisit) = 0;

        unsigned NicknameID;           // CreateID("nickname")
        CacheString Nickname;          // StringAlloc'd "nickname"
        int StridName;                 // "strid_name"
        CacheString File;              // StringAlloc'd "file"
        unsigned SystemID;             // CreateID("system")
        std::string BgcsBaseRunBy;     // "BGCS_base_run_by" (a std::string in the original too)
        // The nickname and the visit byte of the system [Object] that carries this base (base
        // = this base, ids_name == strid_name), stored through SetSpaceObjectID /
        // SetSpaceObjectVisit by the universe loader. The [Base] reader zeroes both.
        unsigned SpaceObjectID;
        unsigned char SpaceObjectVisit;
        unsigned ShipSml[3];           // ship_sml_01..03
        unsigned ShipMdm[3];           // ship_mdm_01..03
        unsigned ShipLrg[3];           // ship_lrg_01..03
        unsigned TerrainTiny;
        unsigned TerrainSml;
        unsigned TerrainMdm;
        unsigned TerrainLrg;
        unsigned TerrainDyna01;
        unsigned TerrainDyna02;
        bool AutosaveForbidden;
    };

    // Bits of the zone's property flags (IZone::m_PropertyFlags, IZone::GetProperties). The ini
    // reader sets Damage / Drag / Interference / Music / Spacedust from the keys of that name;
    // the mask names are the zone keywords of the mission condition Cnd_InZone (OBJECT_ZONE,
    // EXCLUSION_ZONE, NEBULA_ZONE, DUST_ZONE).
    enum ZoneProperty : unsigned
    {
        ZONE_PROP_OBJECT_ZONE = 0x7fc0,
        ZONE_PROP_NEBULA = 0x8000,
        ZONE_PROP_EXCLUSION_ZONE = 0x30000,
        ZONE_PROP_DAMAGE = 0x40000,
        ZONE_PROP_DRAG = 0x80000,
        ZONE_PROP_INTERFERENCE = 0x100000,
        ZONE_PROP_SPACEDUST = 0x200000,
        ZONE_PROP_MUSIC = 0x400000,
    };
    // The [Zone] "shape" values, matched by name without case (ParseZoneShape); 0 = invalid
    // or unknown. IZone::GetShape returns it. Read by AsteroidField::Load's
    // "exclude_dynamic_asteroids" key.
    enum ZoneShape
    {
        ZONE_SHAPE_INVALID = 0,
        ZONE_SHAPE_SPHERE = 1,
        ZONE_SHAPE_ELLIPSOID = 2,
        ZONE_SHAPE_BOX = 3,
        ZONE_SHAPE_CYLINDER = 4,
        ZONE_SHAPE_RING = 5,
        ZONE_SHAPE_MESH = 6,
    };

    // Universe::IZoneImmersion / Universe::IZone -- the interface of a zone of a star system.
    // The destructor is not virtual. The concrete class is CZone
    // (src/Game/Common/Universe/Zone.h, src/Game/Common/Universe/Zone.cpp); nothing outside
    // Common.dll constructs one.
    //
    // The original interfaces carry no data. The data members below are the port's storage
    // for the getters: they stay on the interface, protected for CZone and read elsewhere
    // through the non-virtual getters below. Every virtual that returns one of them returns
    // exactly that field, so both paths agree.
    //
    // Function names come from the Server.dll pub::Zone export that forwards to the function
    // (for example pub::Zone::InZone calls InZone and nothing else) or, where no export
    // forwards, from the field or behaviour the original body shows. Slot20 keeps the
    // placeholder (the meaning of its flag bits is unproven).
    struct IZoneImmersion
    {
        // 0.0f when point is outside the bounding sphere (GetRadius) or when ClassifyPoint is
        // >= 1; otherwise 1.0f, or the edge ramp (1 - ClassifyPoint) / m_EdgeFraction inside
        // the outer m_EdgeFraction band.
        //
        // GetImmersion, GetDistance, GetRadiusAlong and ClassifyPoint return double: the
        // original leaves the result on the x87 stack unrounded and its callers consume it
        // there (for example the nebula exclusion check compares GetImmersion against 1.0).
        virtual double GetImmersion(Vector const& point) const = 0;
    };

    struct IZone : IZoneImmersion
    {
        virtual unsigned GetID() const = 0;
        virtual unsigned GetSystem() const = 0;
        // The orientation and position as one transform.
        virtual Transform const& GetTransform() const = 0;
        virtual Vector const& GetPos() const = 0;
        virtual Matrix const& GetOrientation() const = 0;
        virtual unsigned GetShape() const = 0;
        virtual unsigned long GetProperties() const = 0;
        virtual bool Slot20() const = 0;                        // m_PropertyFlags & 0x18000
        virtual Vector const& GetFogColor() const = 0;          // property_fog_color
        virtual Vector GetSize() const = 0;                     // a copy of m_Size
        virtual long GetMeshHandle() const = 0;
        virtual float GetRadius() const = 0;                    // cached in m_CachedRadius

        // true when point is inside the zone grown by margin.
        virtual bool InZone(Vector const& point, float margin) const = 0;
        // InZone's twin in the zone's XZ plane: the height is ignored.
        virtual bool InZoneXZ(Vector const& point, float margin) const = 0;
        // Signed distance to the surface (negative inside).
        virtual double GetDistance(Vector const& point) const = 0;
        // Distance from the centre to the surface along a world direction.
        virtual double GetRadiusAlong(Vector const& direction) const = 0;
        // The surface point that belongs to point.
        virtual Vector GetSurfacePoint(Vector const& point) const = 0;
        // 1.0 on the surface, below 1 inside, above 1 outside.
        virtual double ClassifyPoint(Vector const& point) const = 0;
        // First point where start->end enters the zone.
        virtual bool Intersect(Vector const& start, Vector const& end, Vector& outHit) const = 0;

        virtual float GetEdgeFraction() const = 0;
        virtual bool HasPhysicalEffect() const = 0;             // computed once, then cached
        virtual float GetDragModifier() const = 0;
        virtual float GetDamage() const = 0;
        virtual float GetInterference() const = 0;
        // The number of `faction` population entries.
        virtual int GetPopulationCount() const = 0;
        // Population entry [index] -> {faction id, weight}; false when out of range.
        virtual bool GetPopulationEntry(int index, unsigned& outID, float& outWeight) const = 0;
        virtual WeightedVector<unsigned int> const& GetPopulation() const = 0;
        virtual bool HasPathLabel() const = 0;                  // path_label
        // The `music` id as an IDString.
        virtual IDString GetMusic() const = 0;
        // The spacedust effect name and spacedust_maxparticles; returns whether the zone has
        // spacedust (ZONE_PROP_SPACEDUST).
        virtual bool GetSpacedust(char const*& outSpacedust, int& outMaxParticles) const = 0;
        virtual CmnAsteroid::LootableZoneEntry* GetLootableInfo() const = 0;
        virtual unsigned char GetVisit() const = 0;             // visit
        virtual int GetName() const = 0;                        // ids_name
        virtual int GetIDsInfo() const = 0;                     // ids_info
        // Frees the owned record, then stores the new one.
        virtual void SetLootableInfo(CmnAsteroid::LootableZoneEntry* lootEntry) = 0;
        virtual void SetVisit(unsigned char newVisit) = 0;      // stores newVisit | 0x20

        // Non-virtual reads of the stored fields (the functions above with the same meaning are
        // virtual; these names follow the members).
        unsigned GetNicknameID() const { return m_NicknameID; }
        Matrix const& GetOrientationMatrix() const { return m_Orientation; }
        Vector const& GetPosition() const { return m_Pos; }
        unsigned GetShapeType() const { return m_Shape; }
        unsigned GetPropertyFlags() const { return m_PropertyFlags; }
        Vector const& GetDimensions() const { return m_Size; }
        WeightedVector<unsigned int> const& GetPopulationWeights() const { return m_Population; }
        int GetIDsName() const { return m_IDsName; }

    protected:
        unsigned m_NicknameID;               // CreateID("nickname")
    public:
        unsigned SystemID;
    protected:
        Matrix m_Orientation;                // EulerMatrix("rotate"); identity by default
        Vector m_Pos;                        // "pos" (with m_Orientation: a Transform)
        unsigned m_Shape;                    // ZoneShape
        unsigned m_PropertyFlags;
        Vector m_Size;
        long m_MeshHandle = -1;              // Archetype::LoadMesh("mesh"); -1 when none
        float m_EdgeFraction;                // clamped to [0, 1]
        mutable int m_PhysicalEffect = -1;   // HasPhysicalEffect's cache, -1 until computed
        float m_DragModifier;
        float m_Damage;
        float m_Interference;
        mutable float m_CachedRadius = -1.0f;// GetRadius's cache, -1 until computed
        unsigned m_MusicID;
        CacheString m_Spacedust;
        int m_SpacedustMaxParticles;
        Vector m_FogColor;                   // property_fog_color / 255
        CmnAsteroid::LootableZoneEntry* m_OwnedLootEntry = nullptr; // SetLootableInfo's record (malloc'd)
        bool m_PathLabel;
        // The faction population: one {MakeID(faction), weight} pair per `faction =` line.
        // Freed by the destructor.
        WeightedVector<unsigned int> m_Population;
        unsigned char m_Visit;
        int m_IDsName;
        int m_IDsInfo;

    public:
        // (No nickname text: the original keeps only the id; GetZone(system, name) hashes the
        // name it is given.)
    };

    // The gate kind of a connection's goto object, from the object type bits of its solar
    // archetype (SystemConnection::GateType).
    enum SolarGateType
    {
        SOLAR_GATE_NONE = 0,
        SOLAR_GATE_JUMP_GATE = 1,   // OBJ_JUMP_GATE
        SOLAR_GATE_JUMP_HOLE = 2,   // OBJ_JUMP_HOLE
        SOLAR_GATE_AIRLOCK = 3,    // OBJ_AIRLOCK_GATE
    };

    COMMON_API bool __cdecl Startup(char const* relPath);

    COMMON_API void __cdecl Shutdown();

    COMMON_API unsigned __cdecl NumSystems();  // retail: num_systems
    COMMON_API unsigned __cdecl GetSystemID(char const* nickname);  // retail: get_system_id
    COMMON_API ISystem const* __cdecl GetSystem(unsigned nicknameID);  // retail: get_system
    // relPath joined to the universe directory's path, or relPath alone without that
    // directory.
    COMMON_API void __cdecl GetFilename(char* dest, char const* relPath);  // retail: get_filename
    COMMON_API ISystem* __cdecl GetFirstSystem();
    COMMON_API ISystem* __cdecl GetNextSystem();

    COMMON_API unsigned __cdecl NumBases();  // retail: num_bases
    COMMON_API unsigned __cdecl GetBaseID(char const* nickname);  // retail: get_base_id
    COMMON_API IBase* __cdecl GetBase(unsigned nicknameID);  // retail: get_base
    COMMON_API IBase* __cdecl GetFirstBase();
    COMMON_API IBase* __cdecl GetNextBase();

    // Global map by zone CreateID (system id unused).
    COMMON_API IZone const* __cdecl GetZone(unsigned nicknameID);  // retail: get_zone
    // retail: get_zone
    COMMON_API IZone const* __cdecl GetZone(unsigned systemID, char const* nickname);
    // retail: get_non_const_zone
    COMMON_API IZone* __cdecl GetNonConstZone(unsigned systemID, char const* nickname);
    // retail: get_non_const_zone
    COMMON_API IZone* __cdecl GetNonConstZone(unsigned systemID, unsigned nicknameID);
    COMMON_API IZone const* __cdecl FirstZone(unsigned systemID);  // retail: first_zone
    COMMON_API IZone const* __cdecl NextZone(IZone const* current);  // retail: next_zone

    // Gate map: object CreateID -> goto system CreateID.
    COMMON_API unsigned __cdecl GetGateSystem(unsigned nicknameID);  // retail: get_gate_system
}

// ISpatialPartition, SpatialEntry, SpatialQueryResult, NewSpatial / FreeSpatial and the
// SpatialFill helpers: Spatial.h (included at the top).
