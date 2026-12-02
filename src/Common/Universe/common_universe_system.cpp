// CSystem: the Universe::ISystem implementation, one star system.
//
// Accessors for its identity, position, zones, connections and objects, the zone tree and the
// zone queries by point or sphere (smallest zone, zone properties), plus its visit state, nav
// map scale and space music. Records are created by the loader in common_universe.cpp.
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

// ============================================================================
// CSystem -- Universe::ISystem's implementation (vftable .rdata:063a5144)
// ============================================================================

namespace CmnUniverse
{
    // The zone slots CSystem calls go through Universe::IZone's vtable (common_universe.h):
    //   zone vt+0x10 GetPos, vt+0x1c GetProperties, vt+0x30 GetRadius,
    //   vt+0x34 InZone (CSystem slots 10-12 always pass Margin 0), vt+0x54 HasPhysicalEffect.

    // 0x60ad78ec, the starting "best radius" of slots 10-12.
    float const NO_ZONE_RADIUS = 1.0e20f;

    // Inlined in FUN_06337250 (the stack CSystem, .text:06337376).
    CSystem::CSystem()
        : m_Spatial(nullptr)
        , m_SpaceMusicID(0)
    {
        m_NicknameID = 0;         // +0x4c
        reinterpret_cast<CacheString*>(&m_Nickname)->Clear(); // +0x50
        reinterpret_cast<CacheString*>(&m_File)->Clear();     // +0x70
        m_StridName = 0;          // +0x68
        m_IDsInfo = 0;            // +0x6c
        m_Visit = 0;              // +0x64
        m_NavMapScale = 1.0f;     // +0x90
        // +0x74 (pos) is not written by retail's construction; LoadUniverseINI gives the stack
        // CSystem the previous block's position (UniverseLoadCarry).
    }

    // FUN_0633aee0
    CSystem::~CSystem()
    {
        if (m_Spatial != nullptr)
        {
            FreeSpatial(m_Spatial);
            m_Spatial = nullptr;
        }
    }

    // Slot 0, 062969c0 (ICF-folded getter).
    unsigned CSystem::GetID() const
    {
        return m_NicknameID;
    }

    // Slot 1, 0633afa0: a this-adjusting thunk.
    FixedString<64> const& CSystem::GetMsgIDPrefix() const
    {
        return CCommReferrable::GetMsgIDPrefix();
    }

    // Slot 2, 063390f0 (ICF-folded getter).
    char const* CSystem::GetNickname() const
    {
        return m_Nickname;
    }

    // Slot 3, 0633aff0
    int CSystem::GetStridName() const
    {
        return m_StridName;
    }

    // Slot 4, 0633b000
    int CSystem::GetIDsInfo() const
    {
        return m_IDsInfo;
    }

    // Slot 5, 0629ba60 (ICF-folded getter).
    char const* CSystem::GetFile() const
    {
        return m_File;
    }

    // Slot 6, 0633b020
    std::list<Universe::SystemZone> const* CSystem::GetZones() const
    {
        return &m_Zones;
    }

    ISpatialPartition* CSystem::BuildZoneTree() const
    {
        if (m_Spatial == nullptr)
        {
            m_Spatial = NewSpatial("BSP");
            std::list<Universe::SystemZone>::const_iterator it = m_Zones.begin();
            std::list<Universe::SystemZone>::const_iterator end = m_Zones.end();
            for (; it != end; ++it)
            {
                Universe::IZone const* zone = it->zone;
                SpatialEntry entry;
                entry.radius = zone->GetRadius();               // radius first, as retail
                entry.position = zone->GetPos();
                entry.object = const_cast<Universe::IZone*>(zone);
                SpatialAddObject(m_Spatial, &entry);
            }
        }
        return m_Spatial;
    }

    // Slot 7, 0633b030: build the zone tree on first use and return it.
    ISpatialPartition* CSystem::GetZoneTree() const
    {
        return BuildZoneTree();
    }

    // Slot 8, 0633b0c0: property flags at a sphere. Zones whose flags carry any of 0x7fc0 are
    // exclusive -- only the smallest-radius one of them counts (ties keep the first); all other
    // zones' flags are OR-ed together.
    unsigned CSystem::GetSphereProperties(Geometry::Sphere const* query) const
    {
        ISpatialPartition* tree = BuildZoneTree();
        SpatialQueryResult result;
        result.capacity = 0x800;
        result.count = 0;
        SpatialFill(tree, query, &result);

        unsigned combined = 0;
        unsigned exclusiveFlags = 0;
        float exclusiveRadius = 0.0f;              // only read once ExclusiveFlags != 0
        unsigned index = 0;
        for (; index < result.count; ++index)
        {
            Universe::IZone const* zone = static_cast<Universe::IZone const*>(result.items[index]);
            if (SphereCull(*query, zone))
                continue;
            unsigned flags = zone->GetProperties();
            if ((flags & Universe::ZONE_PROP_OBJECT_ZONE) == 0)
            {
                combined |= flags;
                continue;
            }
            if (exclusiveFlags == 0)
            {
                exclusiveFlags = flags;
                exclusiveRadius = zone->GetRadius();
            }
            else if (zone->GetRadius() < exclusiveRadius)
            {
                exclusiveFlags = flags;
                exclusiveRadius = zone->GetRadius();
            }
        }
        return combined | exclusiveFlags;
    }

    // Slot 9, 0633b230
    unsigned CSystem::GetNestedProperties(Geometry::Sphere const* query) const
    {
        ISpatialPartition* tree = BuildZoneTree();
        SpatialQueryResult result;
        result.capacity = 0x800;
        result.count = 0;
        SpatialFill(tree, query, &result);

        unsigned combined = 0;
        unsigned index = 0;
        for (; index < result.count; ++index)
        {
            Universe::IZone const* zone = static_cast<Universe::IZone const*>(result.items[index]);
            if (!SphereCull(*query, zone))
                combined |= zone->GetProperties();
        }
        return combined;
    }

    // Slot 10, 0633b350: the smallest-radius zone containing Point.
    Universe::IZone const* CSystem::GetSmallestZoneAt(Vector const* point) const
    {
        BuildZoneTree();
        if (m_Spatial == nullptr)
            return nullptr;

        Geometry::Sphere query;
        query.center = *point;
        query.radius = 0.1f;
        SpatialQueryResult result;
        result.capacity = 0x800;
        result.count = 0;
        if (SpatialFill(m_Spatial, &query, &result) == 0)
            return nullptr;

        Universe::IZone const* best = nullptr;
        float bestRadius = NO_ZONE_RADIUS;
        unsigned index = 0;
        for (; index < result.count; ++index)
        {
            Universe::IZone const* zone = static_cast<Universe::IZone const*>(result.items[index]);
            if (!zone->InZone(*point, 0.0f))
                continue;
            float radius = zone->GetRadius();
            if (radius < bestRadius)
            {
                bestRadius = radius;
                best = zone;
            }
        }
        return best;
    }

    // Slot 11, 0633b4b0: as slot 10 for physical zones; the radius test comes before the
    // containment test.
    Universe::IZone const* CSystem::GetSmallestPhysicalZoneAt(Vector const* point) const
    {
        Universe::IZone const* best = nullptr;
        float bestRadius = NO_ZONE_RADIUS;
        BuildZoneTree();
        if (m_Spatial == nullptr)
            return best;

        Geometry::Sphere query;
        query.center = *point;
        query.radius = 0.1f;
        SpatialQueryResult result;
        result.capacity = 0x800;
        result.count = 0;
        if (SpatialFill(m_Spatial, &query, &result) == 0)
            return best;

        unsigned index = 0;
        for (; index < result.count; ++index)
        {
            Universe::IZone const* zone = static_cast<Universe::IZone const*>(result.items[index]);
            if (!zone->HasPhysicalEffect())
                continue;
            float radius = zone->GetRadius();
            if (!(radius < bestRadius))
                continue;
            if (zone->InZone(*point, 0.0f))
            {
                best = zone;
                bestRadius = radius;
            }
        }
        return best;
    }

    // Slot 12, 0633b620: as slot 11 with a property filter and a query radius of 1.0f.
    Universe::IZone const* CSystem::GetSmallestZoneWithPropertiesAt(Vector const* point, unsigned mask) const
    {
        Universe::IZone const* best = nullptr;
        float bestRadius = NO_ZONE_RADIUS;
        BuildZoneTree();
        if (m_Spatial == nullptr)
            return best;

        Geometry::Sphere query;
        query.center = *point;
        query.radius = 1.0f;
        SpatialQueryResult result;
        result.capacity = 0x800;
        result.count = 0;
        if (SpatialFill(m_Spatial, &query, &result) == 0)
            return best;

        unsigned index = 0;
        for (; index < result.count; ++index)
        {
            Universe::IZone const* zone = static_cast<Universe::IZone const*>(result.items[index]);
            if ((mask & zone->GetProperties()) == 0)
                continue;
            float radius = zone->GetRadius();
            if (!(radius < bestRadius))
                continue;
            if (zone->InZone(*point, 0.0f))
            {
                best = zone;
                bestRadius = radius;
            }
        }
        return best;
    }

    // Slot 13, 0633b790
    int CSystem::GetConnectionCount() const
    {
        return (int)m_Connections.size();
    }

    // Slot 14, 0633b7b0. Retail returns false on every path, even after the copy (XOR AL,AL);
    // the port returns true when it copied, as GetSystemObject does. No caller in the game
    // reads the result.
    bool CSystem::GetConnection(unsigned index, Universe::SystemConnection* out) const
    {
        if (index >= m_Connections.size())
            return false;
        *out = m_Connections[index];
        return true;
    }

    // Slot 15, 0633b7f0: reloads the shared object pool unless it already holds this system.
    int CSystem::GetObjectCount() const
    {
        if (this != g_SystemObjectPoolOwner)
        {
            LoadSystemObjectPool(m_File);
            g_SystemObjectPoolOwner = this;
        }
        return (int)g_SystemObjectPool.size();
    }

    // Slot 16, 0633b840. Slot 15 is called through the vtable, so it reloads the pool when
    // needed.
    bool CSystem::GetSystemObject(unsigned index, Universe::SystemObject* out) const
    {
        if (index >= (unsigned)GetObjectCount())
            return false;
        if (index >= g_SystemObjectPool.size())
            return false;

        Universe::SystemObject const& src = g_SystemObjectPool[index];
        out->nickname = src.nickname.data;
        out->pos = src.pos;
        out->archetypeID = src.archetypeID;
        out->idsName = src.idsName;
        out->idsInfo = src.idsInfo;
        out->reputation = src.reputation.data;
        out->dockWith = src.dockWith;
        out->gotoValue = src.gotoValue;
        out->baseID = src.baseID;
        out->nextRing = src.nextRing.data;
        out->prevRing = src.prevRing.data;
        out->visit = src.visit;
        return true;
    }

    // Slot 17, 0633b010
    Vector const* CSystem::GetPos() const
    {
        return &m_Pos;
    }

    // Slot 18, 0633afb0
    unsigned char CSystem::GetVisit() const
    {
        return m_Visit;
    }

    // Slot 19, 0633afe0
    void CSystem::SetVisit(unsigned char newVisit)
    {
        m_Visit = newVisit;
    }

    // Slot 20, 0633afc0
    float CSystem::GetNavMapScale() const
    {
        return m_NavMapScale;
    }

    // Slot 21, 0633afd0
    unsigned CSystem::GetSpaceMusic() const
    {
        return m_SpaceMusicID;
    }
}

