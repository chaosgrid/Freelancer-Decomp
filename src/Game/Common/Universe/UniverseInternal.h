// Declarations shared by the three translation units of retail's Systems.cpp cluster:
// Universe.cpp (loader, Universe:: API, registries), UniverseSystem.cpp (CSystem)
// and UniverseBase.cpp (BASE). Internal to Common.dll, none of it exported.

#pragma once

#include "Common/Universe.h"
#include "Common/CmnMisc.h"
#include "Common/Geometry.h"  // Geometry::Sphere
#include "Common/Watchable.h"

#include <list>
#include <vector>

namespace CmnUniverse
{
    // Common.dll CSystem (RTTI .?AUSYSTEM@@): Universe::ISystem at +0 (vftable .rdata:063a5144)
    // and CommReferrable at +4 (vftable .rdata:063a5134, msg_id_prefix TString<64> at +8).
    // Retail layout, for reference (the port keeps the scalars on ISystem, see its comment):
    //   +0x4c id  +0x50 nickname  +0x54..+0x60 connection vector  +0x64 visit
    //   +0x68 strid_name  +0x6c ids_info  +0x70 file  +0x74 pos
    //   +0x80 zone list  +0x8c ISpatialPartition* (lazy)  +0x90 m_NavMapScale  +0x94 [Music] space
    // Retail builds one on the stack per [System] block of universe.ini (FUN_06337250) and
    // copies it into the system map by value (FUN_0633e020 / FUN_0633dea0); so does the port.
    struct CSystem : public Universe::ISystem, public CCommReferrable
    {
    private:
        std::vector<Universe::SystemConnection> m_Connections; // +0x54 (begin +0x58)
        std::list<Universe::SystemZone> m_Zones;               // +0x80 (head +0x84, size +0x88)
        mutable ISpatialPartition* m_Spatial;                   // +0x8c
        unsigned m_SpaceMusicID;                                // +0x94

    public:
        CSystem();
        ~CSystem();

        unsigned GetID() const override;
        FixedString<64> const& GetMsgIDPrefix() const override;
        char const* GetNickname() const override;
        int GetStridName() const override;
        int GetIDsInfo() const override;
        char const* GetFile() const override;
        std::list<Universe::SystemZone> const* GetZones() const override;
        ISpatialPartition* GetZoneTree() const override;
        unsigned GetSphereProperties(Geometry::Sphere const* query) const override;
        unsigned GetNestedProperties(Geometry::Sphere const* query) const override;
        Universe::IZone const* GetSmallestZoneAt(Vector const* point) const override;
        Universe::IZone const* GetSmallestPhysicalZoneAt(Vector const* point) const override;
        Universe::IZone const* GetSmallestZoneWithPropertiesAt(Vector const* point, unsigned mask) const override;
        int GetConnectionCount() const override;
        bool GetConnection(unsigned index, Universe::SystemConnection* out) const override;
        int GetObjectCount() const override;
        bool GetSystemObject(unsigned index, Universe::SystemObject* out) const override;
        Vector const* GetPos() const override;
        unsigned char GetVisit() const override;
        void SetVisit(unsigned char newVisit) override;
        float GetNavMapScale() const override;
        unsigned GetSpaceMusic() const override;

        // Non-virtual read of the zone list (GetZones is the virtual slot).
        std::list<Universe::SystemZone> const& GetZoneList() const { return m_Zones; }
        void AddConnection(Universe::SystemConnection const& connection) { m_Connections.push_back(connection); }
        void AddZone(Universe::SystemZone const& zone) { m_Zones.push_back(zone); }
        void SetSpaceMusicID(unsigned value) { m_SpaceMusicID = value; }

    private:
        // The lazy zone-tree build retail inlines at the head of slots 7-12.
        ISpatialPartition* BuildZoneTree() const;
    };

    // Common.dll BASE (vftable .rdata:063a4d5c): Universe::IBase's implementation. Every slot
    // is a single load or store of the field named in Universe.h.
    struct CBase : public Universe::IBase
    {
        CBase();

        unsigned GetID() const override;
        char const* GetNickname() const override;
        int GetStridName() const override;
        char const* GetFile() const override;
        unsigned GetSystem() const override;
        char const* GetBgcsBaseRunBy() const override;
        unsigned GetShipSml01() const override;
        unsigned GetShipSml02() const override;
        unsigned GetShipSml03() const override;
        unsigned GetShipMdm01() const override;
        unsigned GetShipMdm02() const override;
        unsigned GetShipMdm03() const override;
        unsigned GetShipLrg01() const override;
        unsigned GetShipLrg02() const override;
        unsigned GetShipLrg03() const override;
        unsigned GetTerrainTiny() const override;
        unsigned GetTerrainSml() const override;
        unsigned GetTerrainMdm() const override;
        unsigned GetTerrainLrg() const override;
        unsigned GetTerrainDyna01() const override;
        unsigned GetTerrainDyna02() const override;
        bool IsAutosaveForbidden() const override;
        void SetSystem(unsigned newSystemID) override;
        unsigned GetSpaceObjectID() const override;
        unsigned char GetSpaceObjectVisit() const override;
        void SetSpaceObjectID(unsigned newSpaceObjectID) override;
        void SetSpaceObjectVisit(unsigned char newVisit) override;
    };

    // The shared [Object] record pool of ISystem slots 15/16 and the CSystem whose file it
    // holds; with their loader, defined in Universe.cpp.
    extern std::vector<Universe::SystemObject> g_SystemObjectPool;
    extern CSystem const* g_SystemObjectPoolOwner;
    bool LoadSystemObjectPool(char const* relFile);
}
