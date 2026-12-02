// The nav map's system view build: its items, trade lanes, zones and the player and waypoint
// markers. See nn_navmap.h.
//
// Retail: freelancer.exe, Client\Interface\NeuroNet\NavMap.cpp, class NeuroNetNavMap.

#include "NeuroNet/NavMap/nn_navmap.h"
#include "Core/player_state.h" // GetPlayerStarSystemIDRetail, GetPlayerVisitFlagsRetail
#include "Common/client_cliobj.h"          // Archetype::CliSolarShapeName (companion +0x60)
#include "NeuroNet/Controls/nn_ui_pulse.h"            // g_NNPaletteAmber
#include "Common/Archetype.h"       // Archetype::GetSolar, Solar
#include "Common/FLIDMaker.h"              // CreateID
#include "Common/Universe.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace
{
    // DAT_005d3d38 / DAT_005ca23c.
    float const NAV_MAP_RAD_TO_DEG = 57.2957763671875f; // 0x42652ee0
    float const NAV_MAP_FULL_TURN = 360.0f;
    // The system view's map extents.
    float const NAV_MAP_SYSTEM_EXTENT = 112000.0f;
    // A sun's alpha.
    float const NAV_MAP_SUN_ALPHA = 0.99f; // 0x3f7d70a4
    // The waypoint markers' scale.
    float const NAV_MAP_WAYPOINT_SCALE = 0.6f; // 0x3f19999a

    // The 0x118-byte [Object] record, its four TStrings emptied the way every NavMap.cpp
    // caller does before ISystem slot 16 (length 0, first char 0).
    void ClearSystemObject(Universe::SystemObject* object)
    {
        object->nickname.length = 0;
        object->nickname.data[0] = '\0';
        object->reputation.length = 0;
        object->reputation.data[0] = '\0';
        object->nextRing.length = 0;
        object->nextRing.data[0] = '\0';
        object->prevRing.length = 0;
        object->prevRing.data[0] = '\0';
    }
}

bool CNeuroNetNavMap::IsSkippedSystem(Universe::ISystem const* system) const
{
    // Inlined in retail at every use.
    unsigned const id = system->GetID();
    for (int index = 0; index < 4; ++index)
    {
        if (m_SkipSystemIDs[index] == id)
            return true;
    }
    return false;
}

void CNeuroNetNavMap::BuildSystemItems()
{
    // FUN_004917c0.
    m_MapExtentX = NAV_MAP_SYSTEM_EXTENT;
    m_MapExtentZ = NAV_MAP_SYSTEM_EXTENT;
    m_LaneSegments.clear(); // FUN_004a2fd0(first, last)
    m_LaneRings.clear();    // FUN_004a3ab0(last, last, first), then last = first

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
        Archetype::CSolarArchetype const* const arch = Archetype::GetSolar(object.archetypeID);
        if (arch == nullptr)
            continue;

        unsigned type = arch->m_ObjectType;
        if ((type & OBJ_TRADELANE_RING) != 0)
        {
            // A trade lane ring is remembered; one in the middle of a
            // lane (both links set) gets no item of its own.
            NavMapRing ring;
            ring.nickname.length = 0;
            ring.nickname.data[0] = '\0';
            ring.nextRing.length = 0;
            ring.nextRing.data[0] = '\0';
            ring.prevRing.length = 0;
            ring.prevRing.data[0] = '\0';
            ring.nickname = object.nickname.data;
            ring.pos = object.pos;
            ring.archetypeID = object.archetypeID;
            ring.nextRing = object.nextRing.data;
            ring.prevRing = object.prevRing.data; // FUN_00417c50(data, 0x20, prev_ring)
            m_LaneRings.push_back(ring);            // FUN_004a3020(last, 1, &Ring)
            if (object.prevRing.data[0] != '\0' && object.nextRing.data[0] != '\0')
                type = 0;
        }

        if ((m_SolarTypeMask & type) == 0 || type == OBJ_ASTEROID)
            continue;

        // Moons and planets face the system centre.
        float heading = 0.0f;
        Archetype::ICliObj* const companion = arch->m_Companion;
        if ((type & (OBJ_MOON | OBJ_PLANET)) != 0)
        {
            double const a = -(double)object.pos.x;
            double const b = -(double)object.pos.z;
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

        unsigned const id = CreateID(object.nickname.data);
        double const scale = (double)m_SystemScale;
        float const x = (float)((double)object.pos.x * scale);
        float const y = (float)((double)object.pos.y * scale);
        float const z = (float)(scale * (double)object.pos.z);
        NavMapItem* const item = AddItem(
            NAV_MAP_ITEM_SOLAR, (int)type, x, y, z, arch->m_SolarRadius,
            Archetype::CliSolarShapeName(companion), object.idsName, object.idsInfo, heading, id,
            object.visit);

        // The item is used without a null test, as in retail.
        if ((type & OBJ_SUN) != 0)
            item->mesh.m_UserFloats[4] = NAV_MAP_SUN_ALPHA;
        if (object.gotoValue != 0)
            item->system = Universe::GetSystem(object.gotoValue);
    }

    BuildLaneSegments(); // FUN_004981f0
    if (m_CurrentSystem == nullptr || IsSkippedSystem(m_CurrentSystem))
        m_MapZones.clear();
    else
        BuildMapZones(); // FUN_004a0670
    if (!HasVisitedContent()) // FUN_00498a80
        m_LaneSegments.clear(); // FUN_004a3a80(last, last, first), then last = first
}

void CNeuroNetNavMap::AddPlayerMarker()
{
    // FUN_00491410.
    Vector pos;
    float heading;
    PlayerMapPosition(&pos, &heading); // FUN_00491be0
    m_PlayerItem = AddItem(NAV_MAP_ITEM_PLAYER, 0, pos.x, pos.y, pos.z, m_ShipMarkerSize, "NNM_SM_INFO_POSITION",
                         0x219a, 0, heading, 0, 0);
    // No null test, as in retail.
    m_PlayerItem->pulsePhase = -1.0f;
    if (m_ViewMode != NAV_MAP_VIEW_UNIVERSE && m_CurrentSystem->GetID() != GetPlayerStarSystemIDRetail())
        m_PlayerItem->shown = 0;

    // The ten waypoint markers, tinted with the pulse palette
    // colour (the FUN_004a1af0 sequence inline) and scaled to 0.6.
    for (int index = 0; index < 10; ++index)
    {
        char path[0x200];
        sprintf(path, "Interface\\NeuroNet\\NavMap\\NewNavMap\\waypoint%d.3db", index);
        CClientMeshHolder* const holder = &m_DigitMeshes[index];
        holder->LoadFromPath(path, 0, true); // FUN_0059ec80(path, 0, 1)
        holder->SetColor(reinterpret_cast<unsigned char const*>(&g_NNPaletteAmber));
        NavMapScaleMeshRotation(holder, NAV_MAP_WAYPOINT_SCALE);
    }
}

void CNeuroNetNavMap::BuildLaneSegments()
{
    // FUN_004981f0.
    int const count = (int)m_LaneRings.size();
    for (int chain = 0; chain < count; ++chain)
    {
        // A lane's first ring (no prev_ring, a next_ring) starts a
        // chain; it is marked used by emptying its nickname.
        NavMapRing& first = m_LaneRings[chain];
        if (first.prevRing.data[0] != '\0' || first.nextRing.data[0] == '\0')
            continue;
        first.nickname.data[0] = '\0';
        FixedString<32> name = first.nextRing;
        Vector pos = {first.pos.x, first.pos.y, first.pos.z};

        for (;;)
        {
            // The first unused ring named Name. Retail (004982c5 `jmp 00498290`) restarts the
            // scan when there is none, which never ends on a broken lane chain (a next_ring that
            // names no ring of the system, or a ring already used); the port ends the chain at
            // the ring it has reached, keeping the segments built so far.
            NavMapRing* next = nullptr;
            for (int index = 0; index < count; ++index)
            {
                NavMapRing& ring = m_LaneRings[index];
                if (ring.nickname.data[0] == '\0')
                    continue;
                if (_stricmp(name.data, ring.nickname.data) == 0)
                {
                    next = &ring;
                    break;
                }
            }
            if (next == nullptr)
                break;

            NavMapSegment segment;
            double const endScale = (double)m_SystemScale;
            float const endX = (float)((double)next->pos.x * endScale);
            float const endY = (float)((double)next->pos.y * endScale);
            float const endZ = (float)((double)next->pos.z * endScale);
            double const startScale = (double)m_SystemScale;
            segment.start.x = (float)((double)pos.x * startScale);
            segment.start.y = (float)((double)pos.y * startScale);
            segment.start.z = (float)((double)pos.z * startScale);
            segment.end = {endX, endY, endZ};
            m_LaneSegments.push_back(segment); // FUN_004a3680(last, 1, &Segment)

            next->nickname.data[0] = '\0';
            pos = next->pos;
            if (next->nextRing.data[0] == '\0')
                break;
            name = next->nextRing.data; // strlen, clamped to 0x1f, copied, NUL
        }
    }

    m_LaneRings.clear();
}

void CNeuroNetNavMap::BuildMapZones()
{
    // FUN_004a0670.
    m_TerrainZoneCount = 0;
    m_TerrainRecheckTimer = 1.0f; // DAT_005d2ecc
    m_MapZones.clear();   // FUN_005995c0(first, last)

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
            // Retail copies the 0xc0c record to the stack and reads the zone from the copy.
            Universe::IZone const* const zone = it->zone;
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
                m_MapZones.push_back(zone); // FUN_00537260(last, 1, &zone)
        }
    }

    // The second pass's zones bubble-sorted by (properties & 0x7fc0),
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

bool CNeuroNetNavMap::HasVisitedContent()
{
    // FUN_00498a80.
    Universe::SystemObject object;
    ClearSystemObject(&object);

    // An object that is neither a lane ring nor a sun (0x84) -- or
    // has no solar archetype -- and is visited (the visit map's flags OR its own, bit 0).
    unsigned const count = (unsigned)m_CurrentSystem->GetObjectCount();
    for (unsigned index = 0; index < count; ++index)
    {
        if (!m_CurrentSystem->GetSystemObject(index, &object))
            continue;
        Archetype::CSolarArchetype const* const arch = Archetype::GetSolar(object.archetypeID);
        if (arch != nullptr && (arch->m_ObjectType & (OBJ_SUN | OBJ_TRADELANE_RING)) != 0)
            continue;
        unsigned char visit = 0;
        GetPlayerVisitFlagsRetail(CreateID(object.nickname.data), &visit, 0, 0);
        if (((visit | object.visit) & VISIT_SHOWN) != 0)
            return true;
    }

    // A visited map zone (the visit map OR the zone's own byte, IZone slot 32).
    int const zoneCount = (int)m_MapZones.size();
    for (int index = 0; index < zoneCount; ++index)
    {
        Universe::IZone const* const zone = m_MapZones[index];
        unsigned char visit = 0;
        GetPlayerVisitFlagsRetail(zone->GetID(), &visit, 1, 0);
        if (((visit | zone->GetVisit()) & VISIT_SHOWN) != 0)
            return true;
    }
    return false;
}
