// HUDHazardWarning (DAT_00674bcc): the zone hazard voice warnings the HUD camera updates, and
// the radiation-zone warning flag. Declared in HUDTargetableObjects.h.
//
// Retail: freelancer.exe, Client\Space\HUD_Targetable_Objects.cpp (FUN_004f4f50..FUN_004f5340).

#include "HUDTargetableObjects.h"  // HUDHazardWarning, UpdateHUDHazardWarning, IsHUDRadiationZoneWarningOn
#include "Common/Geometry.h"  // Geometry::Sphere
#include "Common/Archetype.h"  // OBJ_JUMP_HOLE
#include "Space/Objects/GameObj.h"  // CClientGameobj
#include "Space/Objects/ClientObjDB.h"  // GetClientObjDB
#include "Common/FLIDMaker.h"  // CreateID
#include "Common/Universe.h"  // Universe::ISystem, ZONE_PROP_DAMAGE / _DRAG / _INTERFERENCE
#include "Common/Equip.h"  // EQUIP_TYPE_SCANNER
#include "Common/IObjInspectImpl.h"  // IObjInspectImpl, IObjRW, ObjRwFromWatchable
#include "Space/PlayerBehavior.h"  // GetPlayerObjRW
#include "HUDTargetableObjectsInternal.h"  // QueueHazardVoiceLine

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
    // DAT_00674bf4..DAT_00674bd8 -- the voice-line ids the static initialisers LAB_004f4e50 ..
    // LAB_004f4f30 hash with CreateID.
    unsigned const VOICE_ANOMALY_DETECTED = CreateID("anomaly_detected");          // DAT_00674bf4

    unsigned const VOICE_DANGER = CreateID("danger");                               // DAT_00674bf0

    unsigned const VOICE_RADIATION_DAMAGE = CreateID("radiation_damage_detected");  // DAT_00674bec

    unsigned const VOICE_MINES_DETECTED = CreateID("mines_detected");               // DAT_00674be8

    unsigned const VOICE_VOLATILE_GASES = CreateID("volatile_gases_detected");      // DAT_00674be4

    unsigned const VOICE_WARNING = CreateID("warning");                             // DAT_00674be0

    unsigned const VOICE_SENSOR_EFFICIENCY = CreateID("sensor_efficiency_reduced"); // DAT_00674bdc

    unsigned const VOICE_INCREASED_DRAG = CreateID("increased_drag_detected");      // DAT_00674bd8

    // DAT_00674bcc, static initialiser LAB_004f5310: {0, 0, 2.0f (DAT_005d97f0)}.
    HUDHazardWarning g_HUDHazardWarning = {0, 0, 2.0f};

    // DAT_00674c08.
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
        if (((unsigned)object->GetObjectClass() & mask) != mask)
            return nullptr;
        return object;
    }
} // namespace

void HUDHazardWarning::Update(float deltaSeconds)
{
    // FUN_004f4f50.
    CClientGameobj* const player = static_cast<CClientGameobj*>(GetPlayerObjRW()); // FUN_0054baf0
    // No player, a dead player, or a CSimple at zero relative health (DAT_005c7474) -> reset.
    // No CSimple counts as a reset too (retail does not test it).
    bool reset = (player == nullptr);
    if (!reset && player->IsDead())
        reset = true;
    if (!reset)
    {
        CSimple const* const simple = static_cast<CSimple const*>(HazardObjectOfClass(player, 3));
        // Retail (FUN_004f4f50) calls through the CSimple untested; the port resets when the
        // player's object is no CSimple, as for a dead player.
        if (simple == nullptr || simple->GetRelativeHealth() == 0.0f)
            reset = true;
    }
    if (reset)
    {
        m_MineID = 0;
        m_ZoneFlags = 0;
        m_Timer = 2.0f;
        g_HUDRadiationZoneWarning = false;
        return;
    }

    Vector const& shipPos = player->GetPosition();

    // The ship's scanner, used as the CEScanner it is with no cast check. Any scanned object of
    // type 0x800 closer than 2000 m (DAT_005d97f8) counts; the first new such id is announced.
    bool mineInRange = false;
    CShip* const shipForScan = static_cast<CShip*>(HazardObjectOfClass(player, CObject::CLASS_SHIP));
    // Retail uses the ship here and below (is_using_tradelane) untested; the port stops when the
    // player's object is no ship and keeps the hazard state as it is.
    if (shipForScan == nullptr)
        return;
    CEScanner const* const scanner = static_cast<CEScanner const*>(
        shipForScan->GetEquipManager().FindFirst(EQUIP_TYPE_SCANNER));
    if (scanner != nullptr)
    {
        for (int index = 0; index < scanner->GetScans().GetCount(); ++index)
        {
            CWatchable const* const watched = scanner->GetScans().GetEntries()[index].Target();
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
            mineInRange = true;
            unsigned const id = candidate->GetID();
            if (m_MineID != id)
            {
                m_MineID = id;
                QueueHazardVoiceLine(VOICE_ANOMALY_DETECTED);
            }
        }
    }
    if (!mineInRange)
        m_MineID = 0;

    // Nothing more while the ship rides a trade lane (no reset either).
    CShip* const ship = static_cast<CShip*>(HazardObjectOfClass(player, CObject::CLASS_SHIP));
    if (ship->IsUsingTradelane())
        return;

    // The zone sample runs every 2 seconds (DAT_005d97f0). The rounded sum is stored, the
    // unrounded one compared; only an ordered >= 2.0 goes on.
    double const elapsed = (double)deltaSeconds + (double)m_Timer;
    m_Timer = (float)elapsed;
    if (!(elapsed >= 2.0))
        return;

    // The zone mask of a 25 m sphere (DAT_005d97f4) about the ship, from the client ObjDB's zone
    // database (DAT_00678a2c).
    Universe::ISystem const* const zones =
        static_cast<Universe::ISystem const*>(GetClientObjDB()->GetZoneDB());
    Geometry::Sphere query;
    query.center = shipPos;
    query.radius = 25.0f;
    unsigned const newFlags = zones->GetSphereProperties(&query);

    if (newFlags != m_ZoneFlags)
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
        if (radiation != 0 && (m_ZoneFlags & Universe::ZONE_PROP_DAMAGE) == 0)
        {
            if (shipHullOk)
            {
                QueueHazardVoiceLine(VOICE_DANGER);
                QueueHazardVoiceLine(VOICE_RADIATION_DAMAGE);
            }
        }
        else if ((newFlags & 0x1000) != 0 && (m_ZoneFlags & 0x1000) == 0)
        {
            QueueHazardVoiceLine(VOICE_DANGER);
            QueueHazardVoiceLine(VOICE_MINES_DETECTED);
        }
        else if ((newFlags & 0x4000) != 0 && (m_ZoneFlags & 0x4000) == 0)
        {
            QueueHazardVoiceLine(VOICE_DANGER);
            QueueHazardVoiceLine(VOICE_VOLATILE_GASES);
        }
        else if ((newFlags & Universe::ZONE_PROP_INTERFERENCE) != 0 && (m_ZoneFlags & Universe::ZONE_PROP_INTERFERENCE) == 0)
        {
            QueueHazardVoiceLine(VOICE_WARNING);
            QueueHazardVoiceLine(VOICE_SENSOR_EFFICIENCY);
        }
        else if ((newFlags & Universe::ZONE_PROP_DRAG) != 0 && (m_ZoneFlags & Universe::ZONE_PROP_DRAG) == 0)
        {
            QueueHazardVoiceLine(VOICE_WARNING);
            QueueHazardVoiceLine(VOICE_INCREASED_DRAG);
        }
    }

    m_ZoneFlags = newFlags;
    m_Timer = 0.0f;
}

void UpdateHUDHazardWarning(float deltaSeconds)
{
    // FUN_004f5330.
    g_HUDHazardWarning.Update(deltaSeconds);
}

bool IsHUDRadiationZoneWarningOn()
{
    // FUN_004f5340.
    return g_HUDRadiationZoneWarning;
}
