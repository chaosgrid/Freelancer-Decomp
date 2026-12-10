// HUDHazardWarning: the zone hazard voice warnings the HUD camera updates, and the
// radiation-zone warning flag. Declared in HUDTargetableObjects.h.
//
// Retail: freelancer.exe, Client\Space\HUD_Targetable_Objects.cpp.

#include "HUDTargetableObjects.h"
#include "Common/Geometry.h"
#include "Common/Archetype.h"
#include "Space/Objects/GameObj.h"
#include "Space/Objects/ClientObjDB.h"
#include "Common/FLIDMaker.h"
#include "Common/Universe.h"
#include "Common/Equip.h"
#include "Common/IObjInspectImpl.h"
#include "Space/PlayerBehavior.h"
#include "HUDTargetableObjectsInternal.h"

#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <limits>
#include <string>
#include <tuple>
#include <utility>

// Helpers local to this file.
namespace
{
    // The voice-line ids of the hazard announcements.
    unsigned const VOICE_ANOMALY_DETECTED = CreateID("anomaly_detected");

    unsigned const VOICE_DANGER = CreateID("danger");

    unsigned const VOICE_RADIATION_DAMAGE = CreateID("radiation_damage_detected");

    unsigned const VOICE_MINES_DETECTED = CreateID("mines_detected");

    unsigned const VOICE_VOLATILE_GASES = CreateID("volatile_gases_detected");

    unsigned const VOICE_WARNING = CreateID("warning");

    unsigned const VOICE_SENSOR_EFFICIENCY = CreateID("sensor_efficiency_reduced");

    unsigned const VOICE_INCREASED_DRAG = CreateID("increased_drag_detected");

    // Object-zone bits of the zone property flags (Universe::ZoneProperty) that the hazard
    // announcements react to.
    constexpr unsigned ZONE_PROP_MINES = 0x1000;
    constexpr unsigned ZONE_PROP_VOLATILE_GASES = 0x4000;

    HUDHazardWarning g_HUDHazardWarning = {0, 0, 2.0f};

    bool g_HUDRadiationZoneWarning = false;

    // The gameobj's CObject with a class test; null anywhere -> null.
    CObject* HazardObjectOfClass(CClientGameobj* gameobj, unsigned mask)
    {
        CBase* const base = static_cast<IObjInspectImpl*>(gameobj);
        if (base == nullptr)
            return nullptr;
        CObject* const object = base->Cobject();
        if (object == nullptr)
            return nullptr;
        if (((unsigned)object->ObjectClass & mask) != mask)
            return nullptr;
        return object;
    }
} // namespace

// Retail: 0x004f4f50
void HUDHazardWarning::Update(float deltaSeconds)
{
    CClientGameobj* const player = static_cast<CClientGameobj*>(GetPlayerObjRW());
    // No player, a dead player, or a CSimple at zero relative health -> reset.
    // No CSimple counts as a reset too (the original does not test it).
    bool reset = (player == nullptr);
    if (!reset && player->IsDead())
        reset = true;
    if (!reset)
    {
        CSimple const* const simple = static_cast<CSimple const*>(HazardObjectOfClass(player, 3));
        // The original calls through the CSimple untested; here a player object that is no
        // CSimple resets, as for a dead player.
        if (simple == nullptr || simple->GetRelativeHealth() == 0.0f)
            reset = true;
    }
    if (reset)
    {
        AnomalyID = 0;
        ZoneFlags = 0;
        Timer = 2.0f;
        g_HUDRadiationZoneWarning = false;
        return;
    }

    Vector const& shipPos = player->GetPosition();

    // The ship's scanner, used as the CEScanner it is with no cast check. Any scanned object of
    // type OBJ_JUMP_HOLE closer than 2000 m counts; the first new such id is announced as an
    // anomaly.
    bool anomalyInRange = false;
    CShip* const shipForScan = static_cast<CShip*>(HazardObjectOfClass(player, CObject::CLASS_SHIP));
    // The original uses the ship here and below (IsUsingTradelane) untested; here a player
    // object that is no ship ends the update with the hazard state unchanged.
    if (shipForScan == nullptr)
        return;
    CEScanner const* const scanner = static_cast<CEScanner const*>(
        shipForScan->GetEquipManager().FindFirst(EQUIP_TYPE_SCANNER));
    if (scanner != nullptr)
    {
        for (int index = 0; index < scanner->Scans.GetCount(); ++index)
        {
            CWatchable const* const watched = scanner->Scans.GetEntries()[index].Target();
            if (watched == nullptr)
                continue;
            IObjRW* const candidate =
                ObjRwFromWatchable(watched);
            if (candidate == nullptr)
                continue;
            unsigned type = 0;
            if (candidate->GetType(type) != 0 || type != OBJ_JUMP_HOLE)
                continue;
            Vector const& pos = candidate->GetPosition();
            // The differences are rounded to float; the squares are summed z, y, x in double.
            float const dx = pos.x - shipPos.x;
            float const dy = pos.y - shipPos.y;
            float const dz = pos.z - shipPos.z;
            double const lengthSq = (double)dz * dz + (double)dy * dy +
                                    (double)dx * dx;
            if (!(lengthSq < 4000000.0))
                continue;
            anomalyInRange = true;
            unsigned const id = candidate->GetID();
            if (AnomalyID != id)
            {
                AnomalyID = id;
                QueueHazardVoiceLine(VOICE_ANOMALY_DETECTED);
            }
        }
    }
    if (!anomalyInRange)
        AnomalyID = 0;

    // Nothing more while the ship rides a trade lane (no reset either).
    CShip* const ship = static_cast<CShip*>(HazardObjectOfClass(player, CObject::CLASS_SHIP));
    if (ship->IsUsingTradelane())
        return;

    // The zone sample runs every 2 seconds. The rounded sum is stored, the unrounded one
    // compared; only an ordered >= 2.0 goes on.
    double const elapsed = (double)deltaSeconds + (double)Timer;
    Timer = (float)elapsed;
    if (!(elapsed >= 2.0))
        return;

    // The zone mask of a 25 m sphere about the ship, from the client ObjDB's zone database.
    Universe::ISystem const* const zones =
        static_cast<Universe::ISystem const*>(GetClientObjDB()->GetZoneDB());
    Geometry::Sphere query;
    query.center = shipPos;
    query.radius = 25.0f;
    unsigned const newFlags = zones->GetSphereProperties(&query);

    if (newFlags != ZoneFlags)
    {
        // Radiation is only reported outside an atmosphere.
        bool const shipHullOk = (ship != nullptr && ship->GetAtmosphereSolar() == nullptr);
        unsigned const radiation = newFlags & Universe::ZONE_PROP_DAMAGE;
        if (radiation != 0)
        {
            if (shipHullOk)
                g_HUDRadiationZoneWarning = true;
        }
        else
        {
            g_HUDRadiationZoneWarning = false;
        }

        // One announcement per newly entered hazard, first match wins.
        if (radiation != 0 && (ZoneFlags & Universe::ZONE_PROP_DAMAGE) == 0)
        {
            if (shipHullOk)
            {
                QueueHazardVoiceLine(VOICE_DANGER);
                QueueHazardVoiceLine(VOICE_RADIATION_DAMAGE);
            }
        }
        else if ((newFlags & ZONE_PROP_MINES) != 0 && (ZoneFlags & ZONE_PROP_MINES) == 0)
        {
            QueueHazardVoiceLine(VOICE_DANGER);
            QueueHazardVoiceLine(VOICE_MINES_DETECTED);
        }
        else if ((newFlags & ZONE_PROP_VOLATILE_GASES) != 0 &&
                 (ZoneFlags & ZONE_PROP_VOLATILE_GASES) == 0)
        {
            QueueHazardVoiceLine(VOICE_DANGER);
            QueueHazardVoiceLine(VOICE_VOLATILE_GASES);
        }
        else if ((newFlags & Universe::ZONE_PROP_INTERFERENCE) != 0 && (ZoneFlags & Universe::ZONE_PROP_INTERFERENCE) == 0)
        {
            QueueHazardVoiceLine(VOICE_WARNING);
            QueueHazardVoiceLine(VOICE_SENSOR_EFFICIENCY);
        }
        else if ((newFlags & Universe::ZONE_PROP_DRAG) != 0 && (ZoneFlags & Universe::ZONE_PROP_DRAG) == 0)
        {
            QueueHazardVoiceLine(VOICE_WARNING);
            QueueHazardVoiceLine(VOICE_INCREASED_DRAG);
        }
    }

    ZoneFlags = newFlags;
    Timer = 0.0f;
}

// Retail: 0x004f5330
void UpdateHUDHazardWarning(float deltaSeconds)
{
    g_HUDHazardWarning.Update(deltaSeconds);
}

// Retail: 0x004f5340
bool IsHUDRadiationZoneWarningOn()
{
    return g_HUDRadiationZoneWarning;
}
