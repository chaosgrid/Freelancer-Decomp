// The nav map's system view build: its items, trade lanes, zones and the player and waypoint
// markers. See NNNavMap.h.
//
// Retail: freelancer.exe, Client\nn\NN_NavMap.cpp, class NeuroNetNavMap.

#include "NNNavMap.h"
#include "Common/EqObjArchetype.h"
#include "Core/Player.h"
#include "Common/CliArch.h"
#include "Interface/Controls/UIPulse.h"
#include "Common/Archetype.h"
#include "Common/FLIDMaker.h"
#include "Common/Universe.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

// Helpers local to this file.
namespace
{
    float const NAV_MAP_RAD_TO_DEG = 57.2957763671875f;
    float const NAV_MAP_FULL_TURN = 360.0f;
    // The system view's map extents.
    float const NAV_MAP_SYSTEM_EXTENT = 112000.0f;
    // A sun's alpha.
    float const NAV_MAP_SUN_ALPHA = 0.99f;
    // The waypoint markers' scale.
    float const NAV_MAP_WAYPOINT_SCALE = 0.6f;

    // The [Object] record, its four strings emptied the way every caller in the original does
    // before GetSystemObject (length 0, first char 0).
    void ClearSystemObject(Universe::SystemObject* object)
    {
        object->Nickname.Length = 0;
        object->Nickname.Data[0] = '\0';
        object->Reputation.Length = 0;
        object->Reputation.Data[0] = '\0';
        object->NextRing.Length = 0;
        object->NextRing.Data[0] = '\0';
        object->PrevRing.Length = 0;
        object->PrevRing.Data[0] = '\0';
    }
} // namespace

bool CNNNavMap::IsSkippedSystem(Universe::ISystem const* system) const
{
    unsigned const id = system->GetID();
    for (int index = 0; index < 4; ++index)
    {
        if (m_SkipSystemIDs[index] == id)
            return true;
    }
    return false;
}

// Retail: 0x004917c0
void CNNNavMap::BuildSystemItems()
{
    m_MapExtentX = NAV_MAP_SYSTEM_EXTENT;
    m_MapExtentZ = NAV_MAP_SYSTEM_EXTENT;
    m_LaneSegments.clear();
    m_LaneRings.clear();

    Universe::SystemObject object;
    ClearSystemObject(&object);

    // The object count is read before the null test, as in retail.
    unsigned count = (unsigned)m_CurrentSystem->GetObjectCount();
    if (m_CurrentSystem == nullptr || IsSkippedSystem(m_CurrentSystem))
        count = 0;
    m_SystemScale = m_CurrentSystem->GetNavMapScale();

    for (unsigned index = 0; index < count; ++index)
    {
        if (!m_CurrentSystem->GetSystemObject(index, &object))
            continue;
        Archetype::CSolarArchetype const* const arch = Archetype::GetSolar(object.ArchetypeID);
        if (arch == nullptr)
            continue;

        unsigned type = arch->ObjectType;
        if ((type & OBJ_TRADELANE_RING) != 0)
        {
            // A trade lane ring is remembered; one in the middle of a
            // lane (both links set) gets no item of its own.
            NavMapRing ring;
            ring.Nickname.Length = 0;
            ring.Nickname.Data[0] = '\0';
            ring.NextRing.Length = 0;
            ring.NextRing.Data[0] = '\0';
            ring.PrevRing.Length = 0;
            ring.PrevRing.Data[0] = '\0';
            ring.Nickname = object.Nickname.Data;
            ring.Pos = object.Pos;
            ring.ArchetypeID = object.ArchetypeID;
            ring.NextRing = object.NextRing.Data;
            ring.PrevRing = object.PrevRing.Data;
            m_LaneRings.push_back(ring);
            if (object.PrevRing.Data[0] != '\0' && object.NextRing.Data[0] != '\0')
                type = 0;
        }

        if ((m_SolarTypeMask & type) == 0 || type == OBJ_ASTEROID)
            continue;

        // Moons and planets face the system centre.
        float heading = 0.0f;
        Archetype::ICliObj* const companion = arch->Companion;
        if ((type & (OBJ_MOON | OBJ_PLANET)) != 0)
        {
            double const a = -(double)object.Pos.x;
            double const b = -(double)object.Pos.z;
            double const length = sqrt(b * b + a * a);
            // x87: only "greater than 0" computes a heading (unordered does not).
            if (length > 0.0)
            {
                double const inv = 1.0 / length;
                float const cosAngle = (float)(inv * a);
                float const sinAngle = (float)(inv * b);
                heading = (float)(acos((double)cosAngle) *
                                             (double)NAV_MAP_RAD_TO_DEG);
                if (sinAngle > 0.0f)
                    heading = (float)((double)NAV_MAP_FULL_TURN -
                                                 (double)heading);
            }
        }

        unsigned const id = CreateID(object.Nickname.Data);
        double const scale = (double)m_SystemScale;
        float const x = (float)((double)object.Pos.x * scale);
        float const y = (float)((double)object.Pos.y * scale);
        float const z = (float)(scale * (double)object.Pos.z);
        NavMapItem* const item = AddItem(
            NAV_MAP_ITEM_SOLAR, (int)type, x, y, z, arch->SolarRadius,
            Archetype::CliSolarShapeName(companion), object.IDsName, object.IDsInfo, heading, id,
            object.Visit);

        // The item is used without a null test, as in retail.
        if ((type & OBJ_SUN) != 0)
            item->Mesh.SetUserFloat(4, NAV_MAP_SUN_ALPHA);
        if (object.GotoValue != 0)
            item->System = Universe::GetSystem(object.GotoValue);
    }

    BuildLaneSegments();
    if (m_CurrentSystem == nullptr || IsSkippedSystem(m_CurrentSystem))
        m_MapZones.clear();
    else
        BuildMapZones();
    if (!HasVisitedContent())
        m_LaneSegments.clear();
}

// Retail: 0x00491410
void CNNNavMap::AddPlayerMarker()
{
    Vector pos;
    float heading;
    PlayerMapPosition(&pos, &heading);
    m_PlayerItem = AddItem(NAV_MAP_ITEM_PLAYER, 0, pos.x, pos.y, pos.z, m_ShipMarkerSize, "NNM_SM_INFO_POSITION",
                         0x219a, 0, heading, 0, 0);
    // No null test, as in retail.
    m_PlayerItem->PulsePhase = -1.0f;
    if (m_ViewMode != NAV_MAP_VIEW_UNIVERSE && m_CurrentSystem->GetID() != GetPlayerStarSystemID())
        m_PlayerItem->Shown = 0;

    // The ten waypoint markers, tinted with the pulse palette
    // colour and scaled to 0.6.
    for (int index = 0; index < 10; ++index)
    {
        char path[0x200];
        sprintf(path, "Interface\\NeuroNet\\NavMap\\NewNavMap\\waypoint%d.3db", index);
        CClientMeshHolder* const holder = &m_DigitMeshes[index];
        holder->LoadFromPath(path, 0, true);
        holder->SetColor(reinterpret_cast<unsigned char const*>(&g_NNPaletteAmber));
        NavMapScaleMeshRotation(holder, NAV_MAP_WAYPOINT_SCALE);
    }
}

// Retail: 0x004981f0
void CNNNavMap::BuildLaneSegments()
{
    int const count = (int)m_LaneRings.size();
    for (int chain = 0; chain < count; ++chain)
    {
        // A lane's first ring (no prev_ring, a next_ring) starts a
        // chain; it is marked used by emptying its nickname.
        NavMapRing& first = m_LaneRings[chain];
        if (first.PrevRing.Data[0] != '\0' || first.NextRing.Data[0] == '\0')
            continue;
        first.Nickname.Data[0] = '\0';
        FixedString<32> name = first.NextRing;
        Vector pos = {first.Pos.x, first.Pos.y, first.Pos.z};

        for (;;)
        {
            // The first unused ring named Name. The original restarts the scan when there is
            // none, which never ends on a broken lane chain (a next_ring that names no ring of
            // the system, or a ring already used); here the chain ends at the ring it has
            // reached, keeping the segments built so far.
            NavMapRing* next = nullptr;
            for (int index = 0; index < count; ++index)
            {
                NavMapRing& ring = m_LaneRings[index];
                if (ring.Nickname.Data[0] == '\0')
                    continue;
                if (_stricmp(name.Data, ring.Nickname.Data) == 0)
                {
                    next = &ring;
                    break;
                }
            }
            if (next == nullptr)
                break;

            NavMapSegment segment;
            double const endScale = (double)m_SystemScale;
            float const endX = (float)((double)next->Pos.x * endScale);
            float const endY = (float)((double)next->Pos.y * endScale);
            float const endZ = (float)((double)next->Pos.z * endScale);
            double const startScale = (double)m_SystemScale;
            segment.Start.x = (float)((double)pos.x * startScale);
            segment.Start.y = (float)((double)pos.y * startScale);
            segment.Start.z = (float)((double)pos.z * startScale);
            segment.End = {endX, endY, endZ};
            m_LaneSegments.push_back(segment);

            next->Nickname.Data[0] = '\0';
            pos = next->Pos;
            if (next->NextRing.Data[0] == '\0')
                break;
            name = next->NextRing.Data; // strlen, clamped to 0x1f, copied, NUL
        }
    }

    m_LaneRings.clear();
}

// Retail: 0x004a0670
void CNNNavMap::BuildMapZones()
{
    m_TerrainZoneCount = 0;
    m_TerrainRecheckTimer = 1.0f;
    m_MapZones.clear();

    // Three passes over the zone list; each records where it
    // started in m_MapZones.
    int passStart[3];
    for (int pass = 0; pass < 3; ++pass)
    {
        passStart[pass] = (int)m_MapZones.size();
        std::list<Universe::SystemZone> const* const zones = m_CurrentSystem->GetZones();
        for (std::list<Universe::SystemZone>::const_iterator it = zones->begin();
             it != zones->end(); ++it)
        {
            // Retail copies the zone record and reads the zone from the copy.
            Universe::IZone const* const zone = it->Zone;
            unsigned long const props = zone->GetProperties();
            bool add = false;
            if (pass == 0)
                add = (props & Universe::ZONE_PROP_NEBULA) != 0 && (props & Universe::ZONE_PROP_EXCLUSION_ZONE) == 0;
            else if (pass == 1)
                add = (props & (Universe::ZONE_PROP_NEBULA | Universe::ZONE_PROP_EXCLUSION_ZONE)) == 0 &&
                    (props & Universe::ZONE_PROP_OBJECT_ZONE) != 0;
            else
                add = (props & Universe::ZONE_PROP_EXCLUSION_ZONE) != 0;
            if (add)
                m_MapZones.push_back(zone);
        }
    }

    // The second pass's zones bubble-sorted by (properties & ZONE_PROP_OBJECT_ZONE),
    // ascending, until a sweep swaps nothing.
    int const first = passStart[1];
    int const last = passStart[2] - 1;
    for (;;)
    {
        if (first >= last)
            break;
        bool sorted = true;
        for (int index = first; index < last; ++index)
        {
            Universe::IZone const* const right = m_MapZones[index + 1];
            Universe::IZone const* const left = m_MapZones[index];
            unsigned long const rightKey = right->GetProperties() & Universe::ZONE_PROP_OBJECT_ZONE;
            unsigned long const leftKey = left->GetProperties() & Universe::ZONE_PROP_OBJECT_ZONE;
            if (leftKey > rightKey)
            {
                m_MapZones[index] = right;
                m_MapZones[index + 1] = left;
                sorted = false;
            }
        }
        if (sorted)
            break;
    }
}

// Retail: 0x00498a80
bool CNNNavMap::HasVisitedContent()
{
    Universe::SystemObject object;
    ClearSystemObject(&object);

    // An object that is neither a lane ring nor a sun -- or
    // has no solar archetype -- and is visited (the visit map's flags OR its own, bit 0).
    unsigned const count = (unsigned)m_CurrentSystem->GetObjectCount();
    for (unsigned index = 0; index < count; ++index)
    {
        if (!m_CurrentSystem->GetSystemObject(index, &object))
            continue;
        Archetype::CSolarArchetype const* const arch = Archetype::GetSolar(object.ArchetypeID);
        if (arch != nullptr && (arch->ObjectType & (OBJ_SUN | OBJ_TRADELANE_RING)) != 0)
            continue;
        unsigned char visit = 0;
        GetPlayerVisitFlags(CreateID(object.Nickname.Data), &visit, 0, 0);
        if (((visit | object.Visit) & VISIT_SHOWN) != 0)
            return true;
    }

    // A visited map zone (the visit map OR the zone's own byte).
    int const zoneCount = (int)m_MapZones.size();
    for (int index = 0; index < zoneCount; ++index)
    {
        Universe::IZone const* const zone = m_MapZones[index];
        unsigned char visit = 0;
        GetPlayerVisitFlags(zone->GetID(), &visit, 1, 0);
        if (((visit | zone->GetVisit()) & VISIT_SHOWN) != 0)
            return true;
    }
    return false;
}
