// Universe: the star-system and zone database of Common.dll, loaded from the universe ini files.
//
// ISystem and IZone describe a system and its zones, and Startup / Shutdown build and free the
// tables. Maps are the port's std::map, not VC6's. The zone implementation is ZONE
// (common_zone.h). See docs/re/common.md (Universe).
//
// Retail: Common.dll, Systems.cpp.

#pragma once

#include "common_exports.h"

// Common.dll Universe::Startup / Shutdown — Systems.cpp. Maps are the port's std::map, not
// VC6's. See docs/re/common.md (Universe).

#include "common_id.h"
#include "common_ini.h"
#include "common_csys.h"          // Matrix / Transform (IZone orientation)
#include "common_weighted_vector.h" // IZone::Population
#include "common_tstring.h"         // TString<N> (ISystem::GetMsgIdPrefix, SystemObject)

#include <list>

namespace Geometry { struct Sphere; struct Frustum; } // common_misc.h
namespace CmnAsteroid { struct LootableZoneEntry; }   // common_casteroid.h
#include "common_spatial.h"                           // ISpatialPartition, NewSpatial / FreeSpatial

// ?DaysPerSecond@@3NA — not nested in Universe. Default 1/60 before [Time].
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

    // listing 0x91250. All six share one body: return Name.Id (ID_String is a uint).
    COMMON_API unsigned __cdecl GetAsteroidID(IDString const& name);
    COMMON_API unsigned __cdecl GetDynamicAsteroidID(IDString const& name);
    COMMON_API unsigned __cdecl GetEquipmentID(IDString const& name);
    COMMON_API unsigned __cdecl GetShipID(IDString const& name);
    COMMON_API unsigned __cdecl GetSimpleID(IDString const& name);
    COMMON_API unsigned __cdecl GetSolarID(IDString const& name);

    // listing 0x911e0 / 0x91260. ArchDB g_SimpleDB.Get — FDUMP Archetype.cpp 0x3c / 0x49.
    COMMON_API CRootArchetype* __cdecl GetSimple(unsigned nicknameID);
    COMMON_API CRootArchetype* __cdecl GetSimpleByName(IDString const& name);

    // listing 0x996c0 / 0x997a0. ArchDB g_AsteroidDB.Get.
    COMMON_API CAsteroidArchetype* __cdecl GetAsteroid(unsigned nicknameID);
    COMMON_API CAsteroidArchetype* __cdecl GetAsteroidByName(IDString const& name);

    // listing 0x93cd0 / 0x93d40. ArchDB g_SolarDB.Get.
    COMMON_API CSolarArchetype* __cdecl GetSolar(unsigned nicknameID);
    COMMON_API CSolarArchetype* __cdecl GetSolarByName(IDString const& name);

    // listing 0x93220 / 0x93290. ArchDB g_ShipDB.Get.
    COMMON_API CShipArchetype* __cdecl GetShip(unsigned nicknameID);
    COMMON_API CShipArchetype* __cdecl GetShipByName(IDString const& name);

    // listing 0x993f0 / 0x99460. ArchDB g_EquipmentDB.Get.
    COMMON_API CEquipmentArchetype* __cdecl GetEquipment(unsigned nicknameID);
    COMMON_API CEquipmentArchetype* __cdecl GetEquipmentByName(IDString const& name);

    // listing 0xabd10. g_ExplosionDB map find — silent miss, no ArchDB::Get FDUMP.
    COMMON_API Explosion* __cdecl GetExplosion(IDString const& name);
}

// The bits of the visit byte of a system, zone or solar ([Object] "visit", the player's visit
// map, Universe::*::GetVisit): what the player knows of it. The client knowledge map ORs the
// object's own byte with the player's map. Bits 0x20 (ZONE::SetVisit) and 0x40 / 0x80 are
// not named.
enum VisitFlag
{
    VISIT_SHOWN = 0x01,        // visited / known: shown on the nav map
    VISIT_EXTRA_INFO = 0x02,    // the base infocard's extra text (Entry->ExtraIds)
    VISIT_COMMODITIES = 0x04,  // the infocard's commodity list
    VISIT_EQUIPMENT = 0x08,    // the infocard's equipment list (for a zone: its info)
    VISIT_SHIPS = 0x10,        // the infocard's ship list
};

namespace Universe
{
    struct IZone;

    // One jump connection of a system: the 0x20-byte record the universe loader pushes onto
    // SYSTEM+0x54's vector after every [Object] carrying a `goto` key (FUN_06337250). ISystem
    // slots 13/14 hand them out;
    // Server.dll pub::System::EnumerateConnections is the only reader.
    struct SystemConnection
    {
        unsigned gotoSystemID;  // +0x00 CreateID(goto value 0)
        IDString object;       // +0x04 the [Object] nickname id (ID_String::clear, then set)
        unsigned objectID;      // +0x08 the same nickname id
        Vector pos;             // +0x0c the [Object] pos (default -0.1f each)
        unsigned char visit;    // +0x18 the [Object] visit byte
        unsigned gateType;      // +0x1c SolarGateType of the goto object's solar archetype
    };
    static_assert(sizeof(SystemConnection) == 0x20, "FSystemConnection size is 0x20");

    // One [Object] record of a system file as FUN_06336380 reads it (memset 0x118, then the
    // keys below). ISystem slots 15/16 hand them out from the shared object pool; Server.dll
    // pub::System::EnumerateObjects and pub::GF::GetBasePosition are the readers.
    struct SystemObject
    {
        FixedString<64> nickname;   // +0x00 "nickname"
        Vector pos;             // +0x44 "pos"
        unsigned archetypeID;   // +0x50 "archetype" (CreateID -> Archetype::GetAsteroidID)
        int idsName;            // +0x54 "ids_name"
        int idsInfo;            // +0x58 "ids_info" / "ids_info_card" / "infocard_ids"
        FixedString<32> reputation; // +0x5c "reputation"
        unsigned dockWith;      // +0x80 "dock_with"
        unsigned gotoValue;          // +0x84 "goto"
        unsigned baseID;        // +0x88 "base" (0 when get_base fails)
        FixedString<64> nextRing;   // +0x8c "next_ring"
        FixedString<64> prevRing;   // +0xd0 "prev_ring"
        unsigned char visit;    // +0x114 "visit"; forced to 1 by a "star" key
    };
    static_assert(sizeof(SystemObject) == 0x118, "FSystemObject size is 0x118");

    // One entry of SYSTEM+0x80's zone list: the INI_Reader state captured at the zone's
    // [Zone] header and the zone as it sits in the zone map. FUN_0633e920 appends it only
    // when the zone map insert succeeded.
    struct SystemZone
    {
        INIReader::State state;
        IZone const* zone;
    };

    // Universe::ISystem -- the interface of Common.dll's SYSTEM (RTTI .?AUSYSTEM@@, primary
    // vftable .rdata:063a5144, 22 slots, no destructor slot). Retail ISystem carries no data;
    // SYSTEM (src/Common/common_universe_internal.h, common_universe_system.cpp) is ISystem + CommReferrable + the tables the
    // slots hand out. The data members below are the port's storage for the scalar slots
    // (0, 2, 3, 4, 5, 17, 18/19, 20): they stay on the interface because about seventy
    // readers across Common, Server and freelancer read them directly. SYSTEM's slots return
    // exactly these fields, so both paths agree. Slots are named after the field or behaviour
    // their retail body shows.
    struct ISystem
    {
        virtual unsigned GetID() const = 0;                  // +0x00 062969c0  [+0x4c] id
        // +0x04 0633afa0: thunk to CommReferrable::GetMsgIdPrefix. The same name as
        // CommReferrable's slot 1, so SYSTEM's one override fills both tables, as in retail.
        virtual FixedString<64> const& GetMsgIDPrefix() const = 0;
        virtual char const* GetNickname() const = 0;         // +0x08 063390f0  [+0x50] nickname
        virtual int GetStridName() const = 0;                // +0x0c 0633aff0  [+0x68] strid_name
        virtual int GetIDsInfo() const = 0;                  // +0x10 0633b000  [+0x6c] ids_info
        virtual char const* GetFile() const = 0;             // +0x14 0629ba60  [+0x70] file
        // +0x18 0633b020: the zone list the loader filled (+0x80).
        virtual std::list<SystemZone> const* GetZones() const = 0;
        // +0x1c 0633b030: the zone BSP, built from the zone list on first use.
        virtual ISpatialPartition* GetZoneTree() const = 0;
        // +0x20 0633b0c0: the property flags at a sphere -- the OR of every touched zone whose
        // flags carry none of 0x7fc0, plus the flags of the smallest-radius touched zone that
        // carries some.
        virtual unsigned GetSphereProperties(Geometry::Sphere const* query) const = 0;
        // +0x24 0633b230: the OR of the property flags of every zone the sphere touches;
        // Server's pub::System::GetNestedProperties forwards to it.
        virtual unsigned GetNestedProperties(Geometry::Sphere const* query) const = 0;
        // +0x28 0633b350: the smallest-radius zone containing Point.
        virtual IZone const* GetSmallestZoneAt(Vector const* point) const = 0;
        // +0x2c 0633b4b0: as +0x28, among zones with a physical effect.
        virtual IZone const* GetSmallestPhysicalZoneAt(Vector const* point) const = 0;
        // +0x30 0633b620: as +0x28, among zones whose property flags share a bit with Mask.
        virtual IZone const* GetSmallestZoneWithPropertiesAt(Vector const* point, unsigned mask) const = 0;
        // +0x34 0633b790: the number of SystemConnection records.
        virtual int GetConnectionCount() const = 0;
        // +0x38 0633b7b0: copies connection [Index] when it exists and returns true; false out
        // of range (retail returns false on every path).
        virtual bool GetConnection(unsigned index, SystemConnection* out) const = 0;
        // +0x3c 0633b7f0: loads the shared object pool from this system's file (FUN_06336750)
        // unless it already holds it, then the pool's record count.
        virtual int GetObjectCount() const = 0;
        // +0x40 0633b840: copies object [Index] of the pool; false past either count.
        // Not "GetObject": <wingdi.h> defines that name as a macro.
        virtual bool GetSystemObject(unsigned index, SystemObject* out) const = 0;
        virtual Vector const* GetPos() const = 0;            // +0x44 0633b010  +0x74 pos
        virtual unsigned char GetVisit() const = 0;          // +0x48 0633afb0  byte [+0x64] visit
        virtual void SetVisit(unsigned char newVisit) = 0;   // +0x4c 0633afe0  set [+0x64]
        virtual float GetNavMapScale() const = 0;            // +0x50 0633afc0  [+0x90] m_NavMapScale
        virtual unsigned GetSpaceMusic() const = 0;          // +0x54 0633afd0  [+0x94] [Music] space

        unsigned m_NicknameID;
        char const* m_Nickname;
        char const* m_File;
        int m_StridName;
        int m_IDsInfo;
        unsigned char m_Visit;
        float m_NavMapScale;
        Vector m_Pos;
    };

    // Universe::IBase -- the interface of Common.dll's BASE (vftable .rdata:063a4d5c, 27 slots,
    // no destructor slot; the universe loader FUN_06337250 builds one per [Base] block of
    // universe.ini). Every slot is a one-instruction getter/setter of
    // a BASE field and is named after that field's universe.ini key.
    // As with ISystem and IZone, the data members stay on the interface in retail BASE's offset
    // order because readers across Common, Server and freelancer read them directly; the slots
    // return exactly these fields.
    struct IBase
    {
        // Slots +0x00..+0x54 are the getters of the [Base] keys.
        virtual unsigned GetID() const = 0;                 // +0x00 062d1ad0  [+0x04] nickname id
        virtual char const* GetNickname() const = 0;        // +0x04 062a66a0  [+0x08] nickname
        virtual int GetStridName() const = 0;               // +0x08 0629fb90  [+0x0c] strid_name
        virtual char const* GetFile() const = 0;            // +0x0c 06263a70  [+0x10] file
        virtual unsigned GetSystem() const = 0;             // +0x10 06263bb0  [+0x14] system
        // +0x14 0633ba50: c_str of the BGCS_base_run_by string (its buffer, or the library's
        // shared empty string when it never got one).
        virtual char const* GetBgcsBaseRunBy() const = 0;
        virtual unsigned GetShipSml01() const = 0;          // +0x18 063275a0  [+0x30] ship_sml_01
        virtual unsigned GetShipSml02() const = 0;          // +0x1c 063275c0  [+0x34] ship_sml_02
        virtual unsigned GetShipSml03() const = 0;          // +0x20 063275e0  [+0x38] ship_sml_03
        virtual unsigned GetShipMdm01() const = 0;          // +0x24 0626c6b0  [+0x3c] ship_mdm_01
        virtual unsigned GetShipMdm02() const = 0;          // +0x28 062a6690  [+0x40] ship_mdm_02
        virtual unsigned GetShipMdm03() const = 0;          // +0x2c 062a33b0  [+0x44] ship_mdm_03
        virtual unsigned GetShipLrg01() const = 0;          // +0x30 0633ba60  [+0x48] ship_lrg_01
        virtual unsigned GetShipLrg02() const = 0;          // +0x34 062969c0  [+0x4c] ship_lrg_02
        virtual unsigned GetShipLrg03() const = 0;          // +0x38 063390f0  [+0x50] ship_lrg_03
        virtual unsigned GetTerrainTiny() const = 0;        // +0x3c 0633ba70  [+0x54] terrain_tiny
        virtual unsigned GetTerrainSml() const = 0;         // +0x40 0633ba80  [+0x58] terrain_sml
        virtual unsigned GetTerrainMdm() const = 0;         // +0x44 0633ba90  [+0x5c] terrain_mdm
        virtual unsigned GetTerrainLrg() const = 0;         // +0x48 0633baa0  [+0x60] terrain_lrg
        virtual unsigned GetTerrainDyna01() const = 0;      // +0x4c 0633bab0  [+0x64] terrain_dyna_01
        virtual unsigned GetTerrainDyna02() const = 0;      // +0x50 0633aff0  [+0x68] terrain_dyna_02
        virtual bool IsAutosaveForbidden() const = 0;       // +0x54 0633bac0  byte [+0x6c] autosave_forbidden
        virtual void SetSystem(unsigned newSystemID) = 0;   // +0x58 0633bad0  [+0x14] = arg
        virtual unsigned GetSpaceObjectID() const = 0;      // +0x5c 0633baf0  [+0x28]
        virtual unsigned char GetSpaceObjectVisit() const = 0; // +0x60 0633bb10  byte [+0x2c]
        virtual void SetSpaceObjectID(unsigned newSpaceObjectID) = 0; // +0x64 0633bae0  [+0x28] = arg
        virtual void SetSpaceObjectVisit(unsigned char newVisit) = 0; // +0x68 0633bb00  byte [+0x2c] = arg

        unsigned m_NicknameID;           // +0x04 ID_String "nickname"
        char const* m_Nickname;          // +0x08 CacheString (StringAlloc'd "nickname")
        int m_StridName;                 // +0x0c "strid_name"
        char const* m_File;              // +0x10 CacheString (StringAlloc'd "file")
        unsigned m_SystemID;             // +0x14 ID_String "system"
        std::string m_BgcsBaseRunBy;     // +0x18 "BGCS_base_run_by" (a std::string in retail too)
        // +0x28 / +0x2c: the nickname and the visit byte of the system [Object] that carries
        // this base (base = this base, ids_name == strid_name), stored through slots 25/26 by
        // FUN_06337250. The [Base] reader zeroes both.
        unsigned m_SpaceObjectID;        // +0x28
        unsigned char m_SpaceObjectVisit;// +0x2c
        unsigned m_ShipSml[3];           // +0x30 ship_sml_01..03
        unsigned m_ShipMdm[3];           // +0x3c ship_mdm_01..03
        unsigned m_ShipLrg[3];           // +0x48 ship_lrg_01..03
        unsigned m_TerrainTiny;          // +0x54
        unsigned m_TerrainSml;           // +0x58
        unsigned m_TerrainMdm;           // +0x5c
        unsigned m_TerrainLrg;           // +0x60
        unsigned m_TerrainDyna01;        // +0x64
        unsigned m_TerrainDyna02;        // +0x68
        bool m_AutosaveForbidden;       // +0x6c
    };

    // Bits of the zone's property flags (ZONE::m_PropertyFlags, IZone::GetProperties). The ini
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
    // FUN_063362d0 table PTR_s_sphere_063edb80: name -> int (stricmp); 0 = invalid / miss.
    // IZone slot +0x18 returns it from Shape (+0x3c). Consumer:
    // CmnAsteroid::CAsteroidField::load's "exclude_dynamic_asteroids" key.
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

    // Universe::IZoneImmersion / Universe::IZone -- the interface of Common.dll's ZONE (RTTI
    // .?AUZONE@@ : .?AUIZone@Universe@@ : .?AUIZoneImmersion@Universe@@, single inheritance,
    // one vftable .rdata:063a5094 of 37 slots +0x00..+0x90). There is NO destructor slot:
    // ZONE's destructor FUN_06339010 is non-virtual and is called directly. The concrete class
    // is ZONE (src/include/common_zone.h,
    // src/Common/common_zone.cpp); nothing outside Common.dll constructs one.
    //
    // Retail interfaces carry no data. The data members below are the port's storage for the
    // getter slots: they stay on the interface, in retail ZONE's offset order, because about
    // a hundred and fifty readers across Common, Server and freelancer read them directly
    // (the same arrangement as ISystem above). Every slot that returns one of them returns
    // exactly that field, so both paths agree. The offsets in the comments are retail ZONE's.
    //
    // Slot names come from the Server.dll pub::Zone export that forwards to the slot (for
    // example ?InZone@Zone@pub@@ calls slot +0x34 and nothing else) or, where no export
    // forwards, from the field or behaviour the retail body shows. +0x20 keeps the placeholder
    // (the meaning of its flag bits is unproven).
    struct IZoneImmersion
    {
        // +0x00 LAB_0633ac30. 0.0f when Point is outside the bounding sphere (slot +0x30) or
        // when ClassifyPoint (slot +0x48) is >= 1; otherwise 1.0f, or the edge ramp
        // (1 - ClassifyPoint) / m_EdgeFraction inside the outer m_EdgeFraction band.
        //
        // Slots +0x00, +0x3c, +0x40 and +0x48 return double: retail leaves the result on the
        // x87 stack unrounded and its callers consume it there (for example the nebula
        // exclusion check FCOMPs slot +0x00 against 1.0 at .text:062bcce6).
        virtual double GetImmersion(Vector const& point) const = 0;
    };

    struct IZone : IZoneImmersion
    {
        virtual unsigned GetID() const = 0;                     // +0x04 062d1ad0  [+0x04]
        virtual unsigned GetSystem() const = 0;                 // +0x08 062a66a0  [+0x08]
        // +0x0c 062d1ae0: +0x0c, the orientation and position as one transform.
        virtual Transform const& GetTransform() const = 0;
        virtual Vector const& GetPos() const = 0;               // +0x10 063390a0  LEA +0x30
        virtual Matrix const& GetOrientation() const = 0;       // +0x14 062d1ae0  LEA +0x0c
        virtual unsigned GetShape() const = 0;                  // +0x18 0626c6b0  [+0x3c]
        virtual unsigned long GetProperties() const = 0;        // +0x1c 062a6690  [+0x40]
        virtual bool Slot20() const = 0;                        // +0x20 063390b0  flags & 0x18000
        virtual Vector const& GetFogColor() const = 0;          // +0x24 063390c0  +0x78 property_fog_color
        virtual Vector GetSize() const = 0;                     // +0x28 063390d0  copy of +0x44
        virtual long GetMeshHandle() const = 0;                 // +0x2c 063390f0  [+0x50]
        virtual float GetRadius() const = 0;                    // +0x30 06339100  cached +0x68

        // +0x34 06339220. true when Point is inside the zone grown by Margin.
        virtual bool InZone(Vector const& point, float margin) const = 0;
        // +0x38 06339670. InZone's twin in the zone's XZ plane: the height is ignored.
        virtual bool InZoneXZ(Vector const& point, float margin) const = 0;
        // +0x3c 06339b00. Signed distance to the surface (negative inside).
        virtual double GetDistance(Vector const& point) const = 0;
        // +0x40 06339ff0. Distance from the centre to the surface along a world direction.
        virtual double GetRadiusAlong(Vector const& direction) const = 0;
        // +0x44 0633a290. The surface point that belongs to Point.
        virtual Vector GetSurfacePoint(Vector const& point) const = 0;
        // +0x48 0633a6e0. 1.0 on the surface, below 1 inside, above 1 outside.
        virtual double ClassifyPoint(Vector const& point) const = 0;
        // +0x4c 0633aa40. First point where Start->End enters the zone.
        virtual bool Intersect(Vector const& start, Vector const& end, Vector& outHit) const = 0;

        virtual float GetEdgeFraction() const = 0;              // +0x50 0633ac20  [+0x54]
        virtual bool HasPhysicalEffect() const = 0;             // +0x54 0633ad10  lazy [+0x58]
        virtual float GetDragModifier() const = 0;              // +0x58 0633ad70  [+0x5c]
        virtual float GetDamage() const = 0;                    // +0x5c 0633ad80  [+0x60]
        virtual float GetInterference() const = 0;             // +0x60 0633ad90  [+0x64]
        // +0x64 0633add0: the number of `faction` population entries.
        virtual int GetPopulationCount() const = 0;
        // +0x68 0633adf0: population entry [Index] -> {faction id, weight}; false when out of
        // range.
        virtual bool GetPopulationEntry(int index, unsigned& outID, float& outWeight) const = 0;
        virtual WeightedVector<unsigned int> const& GetPopulation() const = 0; // +0x6c 0633ae40
        virtual bool HasPathLabel() const = 0;                  // +0x70 0633ae50  byte [+0x88] path_label
        // +0x74 0633ada0: the `music` id (+0x6c) as an ID_String returned through the hidden
        // result pointer, as slot +0x28 returns its Vector.
        virtual IDString GetMusic() const = 0;
        // +0x78 0633adb0: the spacedust effect name and spacedust_maxparticles; returns whether
        // the zone has spacedust (flag 0x200000).
        virtual bool GetSpacedust(char const*& outSpacedust, int& outMaxParticles) const = 0;
        virtual CmnAsteroid::LootableZoneEntry* GetLootableInfo() const = 0; // +0x7c 06262dd0 [+0x84]
        virtual unsigned char GetVisit() const = 0;             // +0x80 0633ae60  byte [+0x9c] visit
        virtual int GetName() const = 0;                        // +0x84 0633ae80  [+0xa0]
        virtual int GetIDsInfo() const = 0;                     // +0x88 0633ae90  [+0xa4] ids_info
        // +0x8c 0633aea0: free the owned record, set +0x84.
        virtual void SetLootableInfo(CmnAsteroid::LootableZoneEntry* lootEntry) = 0;
        virtual void SetVisit(unsigned char newVisit) = 0;      // +0x90 0633ae70  +0x9c = v | 0x20

        unsigned m_NicknameID;               // +0x04 ID_String "nickname"
        unsigned m_SystemID;                 // +0x08
        Matrix m_Orientation;                // +0x0c EulerMatrix("rotate"); identity by default
        Vector m_Pos;                        // +0x30 "pos" (with Orientation: a Transform)
        unsigned m_Shape;                    // +0x3c ZoneShape
        unsigned m_PropertyFlags;            // +0x40
        Vector m_Size;                       // +0x44
        long m_MeshHandle = -1;              // +0x50 Archetype::Load("mesh"); -1 when none
        float m_EdgeFraction;                // +0x54 clamped to [0, 1]
        mutable int m_PhysicalEffect = -1;   // +0x58 slot +0x54's cache, -1 until computed
        float m_DragModifier;                // +0x5c
        float m_Damage;                      // +0x60
        float m_Interference;                // +0x64
        mutable float m_CachedRadius = -1.0f;// +0x68 slot +0x30's cache, -1 until computed
        unsigned m_MusicID;                  // +0x6c
        char const* m_Spacedust;             // +0x70
        int m_SpacedustMaxParticles;         // +0x74
        Vector m_FogColor;                   // +0x78 property_fog_color / 255
        CmnAsteroid::LootableZoneEntry* m_OwnedLootEntry = nullptr; // +0x84 slot +0x8c's record (malloc'd)
        bool m_PathLabel;                   // +0x88
        // +0x8c the faction population: one {MakeId(faction), weight} pair per `faction =`
        // line (FUN_06337250). Freed by the destructor.
        WeightedVector<unsigned int> m_Population;
        unsigned char m_Visit;               // +0x9c
        int m_IDsName;                       // +0xa0
        int m_IDsInfo;                       // +0xa4
        // (No nickname text: retail ZONE keeps only the id at +0x04; get_zone(system, name)
        // hashes the name it is given.)
    };

    // listing 06338131: Solar+0x10 m_ObjectType bits after GetSolarByName on goto
    // (SystemConnection::GateType).
    enum SolarGateType
    {
        SOLAR_GATE_NONE = 0,
        SOLAR_GATE_JUMP_GATE = 1,   // JUMP_GATE 0x40
        SOLAR_GATE_JUMP_HOLE = 2,   // JUMP_HOLE 0x800
        SOLAR_GATE_AIRLOCK = 3,    // AIRLOCK_GATE 0x400
    };

    COMMON_API bool __cdecl Startup(char const* relPath);

    COMMON_API void __cdecl Shutdown();

    COMMON_API unsigned __cdecl NumSystems();  // retail: num_systems
    COMMON_API unsigned __cdecl GetSystemID(char const* nickname);  // retail: get_system_id
    COMMON_API ISystem const* __cdecl GetSystem(unsigned nicknameID);  // retail: get_system
    // listing 0xdc650 — IFS GUniverseDirFs +0x84 + _makepath; else memcpy RelPath.
    COMMON_API void __cdecl GetFilename(char* dest, char const* relPath);  // retail: get_filename
    COMMON_API ISystem* __cdecl GetFirstSystem();
    COMMON_API ISystem* __cdecl GetNextSystem();

    COMMON_API unsigned __cdecl NumBases();  // retail: num_bases
    COMMON_API unsigned __cdecl GetBaseID(char const* nickname);  // retail: get_base_id
    COMMON_API IBase* __cdecl GetBase(unsigned nicknameID);  // retail: get_base
    COMMON_API IBase* __cdecl GetFirstBase();
    COMMON_API IBase* __cdecl GetNextBase();

    // listing 0633c310 / 0633c380. Global map by zone CreateID (system id unused).
    COMMON_API IZone const* __cdecl GetZone(unsigned nicknameID);  // retail: get_zone
    // retail: get_zone
    COMMON_API IZone const* __cdecl GetZone(unsigned systemID, char const* nickname);
    // retail: get_non_const_zone
    COMMON_API IZone* __cdecl GetNonConstZone(unsigned systemID, char const* nickname);
    // retail: get_non_const_zone
    COMMON_API IZone* __cdecl GetNonConstZone(unsigned systemID, unsigned nicknameID);
    COMMON_API IZone const* __cdecl FirstZone(unsigned systemID);  // retail: first_zone
    COMMON_API IZone const* __cdecl NextZone(IZone const* current);  // retail: next_zone

    // listing 0633b5e0. Gate map: object CreateID → goto system CreateID.
    COMMON_API unsigned __cdecl GetGateSystem(unsigned nicknameID);  // retail: get_gate_system
}

// ISpatialPartition, SpatialEntry, SpatialQueryResult, NewSpatial / FreeSpatial and the
// SpatialFill helpers: common_spatial.h (included at the top).
