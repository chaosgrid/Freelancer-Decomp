// Declarations shared by the three translation units of the original's Systems.cpp:
// Universe.cpp (loader, Universe:: API, registries), UniverseSystem.cpp (CSystem)
// and UniverseBase.cpp (CBase). Internal to Common.dll, none of it exported.

#pragma once

#include "Common/Universe.h"
#include "Common/CmnMisc.h"
#include "Common/Geometry.h"
#include "Common/Watchable.h"

#include <list>
#include <vector>

namespace CmnUniverse
{
    // A star system: Universe::ISystem, CCommReferrable (msg_id_prefix) and the connection
    // and zone lists (the port keeps the scalars on ISystem, see its comment). The universe
    // loader builds one on the stack per [System] block of universe.ini and copies it into
    // the system map by value, as the original does.
    // Retail: Common.dll, struct SYSTEM
    struct CSystem : public Universe::ISystem, public CCommReferrable
    {
    private:
        std::vector<Universe::SystemConnection> m_Connections;
        std::list<Universe::SystemZone> m_Zones;
        mutable ISpatialPartition* m_Spatial;
        unsigned m_SpaceMusicID;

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

        // Non-virtual read of the zone list (GetZones is the virtual one).
        std::list<Universe::SystemZone> const& GetZoneList() const { return m_Zones; }
        void AddConnection(Universe::SystemConnection const& connection) { m_Connections.push_back(connection); }
        void AddZone(Universe::SystemZone const& zone) { m_Zones.push_back(zone); }
        void SetSpaceMusicID(unsigned value) { m_SpaceMusicID = value; }

    private:
        // The lazy zone-tree build the original inlines at the head of GetZoneTree and the
        // zone queries.
        ISpatialPartition* BuildZoneTree() const;
    };

    // A base of the universe: Universe::IBase's implementation. Every function is a single
    // load or store of the field named in Universe.h.
    // Retail: Common.dll, struct BASE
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

    // The shared [Object] record pool of ISystem::GetObjectCount / GetSystemObject and the
    // CSystem whose file it holds; with their loader, defined in Universe.cpp.
    extern std::vector<Universe::SystemObject> g_SystemObjectPool;
    extern CSystem const* g_SystemObjectPoolOwner;
    bool LoadSystemObjectPool(char const* relFile);
}
