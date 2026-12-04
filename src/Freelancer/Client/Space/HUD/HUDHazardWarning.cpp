// HUDHazardWarning (DAT_00674bcc): the zone hazard voice warnings the HUD camera updates, and
// the radiation-zone warning flag. Declared in HUDTargetableObjects.h.
//
// Retail: freelancer.exe, Client\Space\HUD_Targetable_Objects.cpp (FUN_004f4f50..FUN_004f5340).

#include "HUDTargetableObjects.h"
#include "Common/Geometry.h"
#include "Common/Hierarchy.h"
#include "Common/Loot.h"
#include "Common/Solar.h"
#include "Port/BitCast.h"
#include "NeuroNet/Missions/BestPath.h"        // BestPathGetWaypointCount / BestPathGetWaypoint / resolvers
#include "Interface/Controls/CargoBarControl.h" // ToolTipHoverInit
#include "Common/Archetype.h" // Archetype::Munition
#include "DALib/Net.h"        // CDPClient::GetPingDelay
#include "Core/GameOptions.h"     // GetGameOption (FUN_005792b0)
#include "Interface/UISounds.h"     // PlayOrRewindUISoundSlot (FUN_005645c0)
#include "NeuroNet/NNMessaging.h"     // NNVoiceEnqueue (FUN_00489e80)
#include "Interface/Controls/NNToolTipControl.h"       // NNToolTipWasFedThisFrame (FUN_004be2d0)
#include "Interface/Controls/ToolTipHoverInfo.h"    // ToolTipHoverInfo, NNToolTipFeedHover (FUN_004be370)
#include "Core/Player.h" // GetPlayerStarSystemIDRetail (FUN_004c4830)
#include "Space/Objects/GameObj.h"   // CClientGameobj::IsDead (player slot +0x158)
#include "Common/Graphics/MeshHolder.h"
#include "Space/Objects/ClientObjDB.h"     // GetClientObjDB (DAT_00678a2c)
#include "Common/FLIDMaker.h"        // CreateID
#include "Common/Universe.h"  // Universe::ISystem
#include "DACOM/DACOM.h"            // FDUMP
#include "DALib/DALib.h"            // DALib::g_Pipeline
#include "Render/IRenderPipeline.h"
#include "Common/Graphics/EngineLight.h"     // EngineLightClearRegisteredList (FUN_004101e0)
#include "Common/Equip.h"
#include "Common/Csys.h"      // Acquire3DMathEngine
#include "Common/IObjInspectImpl.h"     // IObjRW, IObjInspect, ObjRwFromWatchable
#include "Common/CmnMisc.h"      // ICamera, SUBOBJ_ID_NONE, SUBOBJ_ID_ROOT
#include "Common/PhySys.h"    // PhySys::FindRayCollisions, PhySys::RayHit
#include "Common/Reputation.h" // Reputation::Vibe::GetAffiliation, Reputation::get_short_name
#include "Common/Fonts/FontImp.h"         // FindMenuFontImp (FUN_004177b0)
#include "Core/RenderMgr.h"        // g_RenderSurfaceWidth / g_RenderSurfaceHeight
#include "Core/FrameTimer.h"
#include "Core/Widescreen.h"   // port-only (widescreen)
#include "HUDComm.h"         // HUDCommIsWatchedObjectID (FUN_004cc880)
#include "Interface/EventHandler.h" // HUDCommandRecord, SpaceCommand, SpaceSendCommand
#include "HUD_Core.h"  // HUDSampleShieldHitPoints (FUN_004d4b50)
#include "HUDTarget.h"       // g_HUDObjectsMath, HUDIsMousePickBlocked
#include "HUD_Waypoint.h"     // HUDWaypointSelectPlayerWaypoint / HUDWaypointSelectBestPath
#include "Common/Fonts/IDsStrings.h"      // GetIDsStringWWithRawFallback (FUN_004347e0)
#include "Common/Mouse.h"    // GetClientSoftwareCursor (DAT_00616840 / DAT_00616844)
#include "Common/Audio/ClientSoundArch.h"  // GetClientSoundListenerObject (FUN_0040f130)
#include "Interface/Controls/ButtonMontage.h"  // FindButtonMontageTile (FUN_0055a360)
#include "Interface/Controls/NNStaticControl.h"
#include "Interface/Controls/NNTextControl.h"  // CNNTextControl (+0x334 Font::String, FUN_0058a5d0 / FUN_0058a5e0)
#include "Interface/Controls/UIPulse.h"      // g_NNPaletteRed
#include "Space/PlayerBehavior.h"  // GetPlayerObjRW, IsMouseFlightHoldThresholdReached, IsMouseFlightLocked
#include "Space/PlayerSpawn.h"     // GetPlayerWaypointCountRetail / GetPlayerWaypointRetail
#include "Space/Cameras/SpaceCamera.h"     // CSpaceCamera, AsCamera
#include "Space/Letterbox.h"  // IsLetterboxVisible (FUN_0041a3e0)
#include "Space/Environment/StarSys.h"         // StarSysGetActiveSystemID (FUN_00554e90), GetAttitudeClass
#include "Interface/Win3D.h"            // Win3DGetHover
#include "Common/Graphics/OpenGL.h"  // Win3DEnable / Win3DDisable / Win3DSetBlendFunc
#include "Interface/Win3DRenderables.h" // Win3DImmedDrawLine (FUN_005a2940)
#include "X86Math/X86Math.h"
#include "Resources/StringIDs.h"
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
        if (((unsigned)object->m_ObjectClass & mask) != mask)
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
        shipForScan->m_EquipManager.FindFirst(EQUIP_TYPE_SCANNER));
    if (scanner != nullptr)
    {
        for (int index = 0; index < scanner->m_Scans.m_Count; ++index)
        {
            CWatchable const* const watched = scanner->m_Scans.m_Entries[index].Target();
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
