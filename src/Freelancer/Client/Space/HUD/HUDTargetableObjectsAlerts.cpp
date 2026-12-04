// HUD_Targetable_Objects' lead markers, aim point and alerts (missile, trail, lag). The class
// is declared in HUDTargetableObjects.h.
//
// Retail: freelancer.exe, Client\Space\HUD_Targetable_Objects.cpp, class HUD_Targetable_Objects.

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
    // DAT_00674b50 / DAT_00674b4c -- the static initialisers LAB_004e8020 / LAB_004e8040.
    unsigned const VOICE_INCOMING_TORPEDO = CreateID("incoming_torpedo");   // DAT_00674b50

    unsigned const VOICE_INCOMING_MISSILE = CreateID("incoming_missile");   // DAT_00674b4c
} // namespace

void CHUDTargetableObjects::CollectLeadMarkers()
{
    // FUN_004f1dd0.
    IObjRW* const player = GetPlayerObjRW();   // FUN_0054baf0
    if (player == nullptr)
        return;
    ICamera* const camera = GetClientSoundListenerObject();   // FUN_0040f130
    int const lastColumn = (int)g_RenderSurfaceWidth - 1;   // DAT_00610850
    int const lastRow = (int)g_RenderSurfaceHeight - 1;     // DAT_00610854

    // Every gameobj of ObjDB bucket 9 (FUN_00540fc0).
    int const kind = (int)ClientGameobjKind::DYNAMIC_ASTEROID;
    for (CClientGameobj* gameobj = ClientObjDB_GetKindHead(&kind); gameobj != nullptr;
         gameobj = gameobj->m_ListNext)
    {
        // Not being reaped, with a collision state (the object is passed only when its class
        // has bit 0).
        if (gameobj->IsDead())
            continue;
        CObject* const object = CObjectOfGameobj(gameobj);
        CObject const* const engine = ObjectCast<CObject>(object, CObject::CLASS_OBJECT);
        if (!PhySys::GetCollisionState(engine))
            continue;

        // Projected and inside the surface on both axes; a point that had to be clamped (below 0
        // ordered, or above the last pixel) is skipped.
        IObjRW* const objRW = gameobj;
        Vector screen;
        screen = {0.0f, 0.0f, 0.0f};
        if ((camera->ProjectVec(&screen, &objRW->GetPosition()) & 0xff) == 0)
            continue;
        bool clamped = false;
        if (screen.x < 0.0f)
        {
            screen.x = 0.0f;
            clamped = true;
        }
        else if ((double)screen.x > (double)lastColumn)
        {
            screen.x = (float)lastColumn;
            clamped = true;
        }
        if (screen.y < 0.0f)
        {
            screen.y = 0.0f;
            clamped = true;
        }
        else if ((double)screen.y > (double)lastRow)
        {
            screen.y = (float)lastRow;
            clamped = true;
        }
        if (clamped)
            continue;

        // No null test on the player's ship, as retail.
        CShip* const playerShip = static_cast<CShip*>(PlayerObjectOfClass(player, CObject::CLASS_SHIP));
        Vector lead;
        if (!playerShip->GetTgtLeadFirePos(objRW, lead))
            continue;

        // The projection's result is not tested.
        m_LeadMarkers.emplace_back();
        HUDLeadMarker& marker = m_LeadMarkers.back();
        marker.target.Set(gameobj);
        marker.leadWorld = lead;
        marker.leadScreen = {0.0f, 0.0f, 0.0f};
        ICamera* const leadCamera = GetClientSoundListenerObject();
        leadCamera->ProjectVec(&marker.leadScreen, &marker.leadWorld);
    }
}

void CHUDTargetableObjects::DrawLeadMarkers()
{
    // FUN_004f2070. FUN_0040f130's result is not used; the player is not null-tested (Render
    // calls this only for a player ship).
    GetClientSoundListenerObject();
    IObjRW* const player = GetPlayerObjRW();   // FUN_0054baf0
    IObjRW* playerTarget = nullptr;
    player->GetTarget(playerTarget);

    // The red of DAT_00679ba8 as A:R:G:B, once with its alpha and once with alpha 0 for the
    // edges.
    unsigned char const* const red = reinterpret_cast<unsigned char const*>(&g_NNPaletteRed);
    unsigned long const edgeColor = ((unsigned long)red[0] << 16) |
                                    ((unsigned long)red[1] << 8) |
                                    (unsigned long)red[2];
    unsigned long const color = ((unsigned long)red[3] << 24) | edgeColor;

    // A cross on every marker whose object is still there: 6 pixels of the 640-wide unit
    // (DAT_005d966c, DAT_005d4f08) on the player's target, 2 on any object of type 0x55f0000,
    // none otherwise; a zero size draws nothing (NaN draws).
    for (std::list<HUDLeadMarker>::iterator it = m_LeadMarkers.begin(); it != m_LeadMarkers.end();
         ++it)
    {
        HUDLeadMarker const& marker = *it;
        IObjRW* const object = WatchedObject(marker.target);
        if (object == nullptr)
            continue;
        unsigned type = 0;
        object->GetType(type);
        float size = 0.0f;
        // Port-only Hor+: marker size follows the height-scaled interface (retail: the surface
        // width, DAT_00610850).
        double const unit = WidescreenEquivalentSurfaceWidth() * (double)0.0015625f;
        if (object == playerTarget)
            size = (float)(unit * 6.0);
        else if ((type & (OBJ_FIGHTER | OBJ_FREIGHTER | OBJ_GUNBOAT | OBJ_CRUISER | OBJ_TRANSPORT | OBJ_MINING | OBJ_GUIDED | OBJ_MINE)) != 0)
            size = (float)(unit + unit);
        else
            continue;
        if (size == 0.0f)
            continue;

        float const x = marker.leadScreen.x;
        float const y = marker.leadScreen.y;
        Vector const leftEnd = {x - size, y, 0.0f};
        Vector const rightEnd = {size + x, y, 0.0f};
        Win3DImmedDrawLine(&leftEnd, &rightEnd, color, edgeColor, 2.0f);   // FUN_005a2940
        Vector const topEnd = {x, y - size, 0.0f};
        Vector const bottomEnd = {x, size + y, 0.0f};
        Win3DImmedDrawLine(&topEnd, &bottomEnd, color, edgeColor, 2.0f);
    }
}

void CHUDTargetableObjects::UpdateAimPoint()
{
    // FUN_004f2220.
    IObjRW* const player = GetPlayerObjRW();   // FUN_0054baf0
    if (player == nullptr)
        return;
    m_FireAttitude = 0;
    unsigned playerTargetID = 0;
    IObjRW* playerTarget = nullptr;
    player->GetTarget(playerTarget);
    if (playerTarget != nullptr)
        playerTargetID = playerTarget->GetID();

    // A simple under the camera ray moving slower than 5 (|v|^2 < 25, DAT_005d9670; summed x, y,
    // z) with any of the type bits 0x107ffdff counts; its client object's attitude towards the
    // player becomes the fire attitude.
    bool rayUsed = false;
    CObject* const rayTarget = m_RayHit.object;
    if (rayTarget != nullptr && IsObjectClass(rayTarget, CObject::CLASS_SIMPLE))
    {
        Vector const velocity = rayTarget->GetVelocity();
        double const speedSq = (double)velocity.x * velocity.x +
                               (double)velocity.y * velocity.y +
                               (double)velocity.z * velocity.z;
        CSimple const* const simple = static_cast<CSimple const*>(rayTarget);
        if (speedSq < 25.0 && (simple->m_TypeBits & (OBJ_SHIP_MASK | OBJ_SOLAR_NO_WAYPOINT_MASK | OBJ_LOOT)) != 0)
        {
            rayUsed = true;
            CClientGameobj* const gameobj = ClientObjDB_FindObject(simple->m_ID, 0);   // FUN_005416c0
            if (gameobj != nullptr)
                m_FireAttitude = GetAttitudeClass(player, gameobj);   // FUN_0045a490
        }
    }

    // The cursor as a fraction of the surface from its centre (as FindHostileContactNearCursor),
    // and the depth to beat: FLT_MAX, or the ray hit's distance squared when the ray object
    // counted.
    ICamera* const camera = GetClientSoundListenerObject();   // FUN_0040f130
    int cursorX = 0;
    int cursorY = 0;
    int cursorZ = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);
    double const width = (double)(int)g_RenderSurfaceWidth;
    double const height = (double)(int)g_RenderSurfaceHeight;
    float bestScreenDistSq = FLT_MAX;
    float bestDepthSq = FLT_MAX;
    int bestAttitude = 0;
    float const halfWidth = (float)(width * 0.5);
    float const cursorFracX =
        (float)(((double)cursorX - (double)halfWidth) / width);
    float const halfHeight = (float)(height * 0.5);
    float const cursorFracY =
        (float)(((double)cursorY - (double)halfHeight) / height);
    if (rayUsed)
        bestDepthSq = (float)((double)m_RayHit.distance * m_RayHit.distance);

    // The lead marker nearest the camera among those whose screen position lies within a radius
    // of the cursor (0.003 for the player's target, else 0.002 -- compared against the squared
    // distance, as retail does), nearer than the depth to beat. The marker's watcher is not
    // null-tested before get_id, as retail.
    HUDLeadMarker const* best = nullptr;
    for (std::list<HUDLeadMarker>::iterator it = m_LeadMarkers.begin(); it != m_LeadMarkers.end();
         ++it)
    {
        HUDLeadMarker const& marker = *it;
        IObjRW* const object = WatchedObject(marker.target);
        float const radius = (object->GetID() == playerTargetID) ? 0.003f : 0.002f;
        double const dx = (double)cursorFracX -
                          ((double)marker.leadScreen.x - (double)halfWidth) / width;
        double const dy = (double)cursorFracY -
                          ((double)marker.leadScreen.y - (double)halfHeight) / height;
        double const screenDistSq = dy * dy + dx * dx;
        if (!(screenDistSq < (double)radius))
            continue;
        Vector const* const cameraPos = camera->GetPosition();
        Vector offset;   // rounded to float, as retail's FUN_00422b80
        offset.x = marker.leadWorld.x - cameraPos->x;
        offset.y = marker.leadWorld.y - cameraPos->y;
        offset.z = marker.leadWorld.z - cameraPos->z;
        double const depthSq = (double)offset.z * offset.z +
                               (double)offset.y * offset.y +
                               (double)offset.x * offset.x;
        if (!(depthSq < (double)bestDepthSq))
            continue;
        bestScreenDistSq = (float)screenDistSq;
        bestDepthSq = (float)depthSq;
        best = &marker;
        bestAttitude = GetAttitudeClass(player, object);   // FUN_0045a490
    }

    // A marker latches the fire attitude; unless auto-aim is set to 5
    // (options 0x35 > 0 and 0x36 == 5), a marker within 0.001 (DAT_005d8f14) of the cursor puts
    // the aim point on its lead position.
    m_FireAttitudeFlag = 0;
    if (best != nullptr)
    {
        m_FireAttitudeFlag = 1;
        m_FireAttitude = bestAttitude;
        bool const autoAim5 =
            GetGameOption(GAME_OPT_PLAYER_GROUP) > 0 && GetGameOption(GAME_OPT_AUTO_AIM) == 5;
        if (!autoAim5 && bestScreenDistSq < 0.001f)
        {
            m_AimPoint = best->leadWorld;
            return;
        }

        // Otherwise the cursor ray (normalised: summed y, z, x) out to the marker's distance from
        // the camera (summed z, y, x).
        Vector direction;
        camera->Unproject(&direction, (float)cursorX, (float)cursorY);
        double const invLength = 1.0 / std::sqrt((double)direction.y * direction.y +
                                                 (double)direction.z * direction.z +
                                                 (double)direction.x * direction.x);
        direction.x = (float)(direction.x * invLength);
        direction.y = (float)(direction.y * invLength);
        direction.z = (float)(direction.z * invLength);
        Vector const* const cameraPos = camera->GetPosition();
        double const dx = (double)best->leadWorld.x - (double)cameraPos->x;
        double const dy = (double)best->leadWorld.y - (double)cameraPos->y;
        double const dz = (double)best->leadWorld.z - (double)cameraPos->z;
        double const distance = std::sqrt(dz * dz + dy * dy + dx * dx);
        Vector reach;
        reach.x = (float)(direction.x * distance);
        reach.y = (float)(direction.y * distance);
        reach.z = (float)(direction.z * distance);
        Vector const* const origin = camera->GetPosition();
        m_AimPoint.x = reach.x + origin->x;
        m_AimPoint.y = reach.y + origin->y;
        m_AimPoint.z = reach.z + origin->z;
        return;
    }

    // No marker -- the cursor ray (summed y, z, x) out to the farthest active gun's range (no
    // null test on the player's ship, as retail), or 1e10 when that fails.
    Vector direction;
    camera->Unproject(&direction, (float)cursorX, (float)cursorY);
    double const invLength = 1.0 / std::sqrt((double)direction.y * direction.y +
                                             (double)direction.z * direction.z +
                                             (double)direction.x * direction.x);
    direction.x = (float)(direction.x * invLength);
    direction.y = (float)(direction.y * invLength);
    direction.z = (float)(direction.z * invLength);
    float gunRange = 0.0f;
    CShip* const playerShip = static_cast<CShip*>(PlayerObjectOfClass(player, CObject::CLASS_SHIP));
    if (!playerShip->GetFarthestActiveGunRange(gunRange))
        gunRange = 1.0e10f;

    // A counted ray hit nearer than that range (ordered <) sets the
    // reach instead.
    float reach = gunRange;
    if (rayUsed && m_RayHit.distance < gunRange)
        reach = m_RayHit.distance;
    Vector scaled;
    scaled.x = (float)((double)direction.x * reach);
    scaled.y = (float)((double)direction.y * reach);
    scaled.z = (float)((double)direction.z * reach);
    Vector const* const origin = camera->GetPosition();
    m_AimPoint.x = scaled.x + origin->x;
    m_AimPoint.y = scaled.y + origin->y;
    m_AimPoint.z = scaled.z + origin->z;
}

void CHUDTargetableObjects::UpdateMissileAlert()
{
    // FUN_004f18d0. The blink timer (0.1, DAT_005d8ef0) -- below it nothing happens; at or past
    // the period the phase flips and the timer restarts.
    bool toggled = false;
    double const timer =
        GetClientFrameTimeCapped() + (double)m_MissileBlinkTimer;   // FUN_0042d680
    m_MissileBlinkTimer = (float)timer;
    if (!NotBelow(timer, 0.1f))
        return;
    if (!(timer < (double)m_MissileBlinkPeriod))   // NaN does not flip
    {
        m_MissileBlinkOn = (m_MissileBlinkOn == 0) ? 1 : 0;
        m_MissileBlinkTimer = 0.0f;
        toggled = true;
    }

    // The nearest scanned missile (type 0x1000000) targeting the player, by squared distance
    // (summed z, y, x; ordered <). The first one found since the alert went dark queues the
    // voice line: "incoming_torpedo" for a munition of hp type 0xa (hp_torpedo), else
    // "incoming_missile".
    float nearest = 1.0e12f;
    bool any = false;
    IObjRW* const player = GetPlayerObjRW();   // FUN_0054baf0
    if (player != nullptr)
    {
        for (int index = 0; index < m_ScanEntries->m_Count; ++index)
        {
            IObjRW* const missile =
                WatchedObject(m_ScanEntries->m_Entries[index]);
            if (missile == nullptr)
                continue;
            if ((m_Contacts.data()[index].typeFlags & OBJ_GUIDED) == 0)
                continue;
            IObjRW* missileTarget = nullptr;
            if (missile->GetTarget(missileTarget) != 0)
                continue;
            if (missileTarget == nullptr)
                continue;
            if (player->GetID() != missileTarget->GetID())
                continue;
            Vector const& missilePos = missile->GetPosition();
            Vector const& playerPos = player->GetPosition();
            double const dx = (double)playerPos.x - (double)missilePos.x;
            double const dy = (double)playerPos.y - (double)missilePos.y;
            double const dz = (double)playerPos.z - (double)missilePos.z;
            double const distanceSq = dz * dz + dy * dy + dx * dx;
            if (!(distanceSq < (double)nearest))
                continue;
            nearest = (float)distanceSq;
            any = true;
            if (m_MissileWarned != 0)
                continue;
            m_MissileWarned = 1;
            Archetype::CRootArchetype const* const arch = missile->Cobject()->GetArchetype();
            if (arch != nullptr &&
                static_cast<Archetype::CMunitionArchetype const*>(arch)->m_HPType == HP_TYPE_TORPEDO)
            {
                QueueHazardVoiceLine(VOICE_INCOMING_TORPEDO);
            }
            else
            {
                QueueHazardVoiceLine(VOICE_INCOMING_MISSILE);
            }
        }
    }

    // Shown while a missile is there and the phase is off; the warned latch follows "any". With
    // none, the period drops back to 0.1; with one, a flip rings UI sound 0x19
    // ("ui_incoming_missile") and the period becomes sqrt(nearest) * 0.001 (DAT_005c75f8), at
    // least 0.1; the unrounded double is compared.
    uintptr_t const hide = (any && m_MissileBlinkOn == 0) ? 0u : 1u;
    m_MissileAlert->SetProperty(WIN_PROP_HIDE, hide, 0);
    m_MissileWarned = any ? 1 : 0;
    if (!any)
    {
        m_MissileBlinkPeriod = 0.1f;
        return;
    }
    if (toggled)
        PlayOrRewindUISoundSlot(UI_SOUND_INCOMING_MISSILE);   // FUN_005645c0
    double const period = std::sqrt((double)nearest) * 0.001;
    m_MissileBlinkPeriod = (float)period;
    if (period < (double)0.1f)
        m_MissileBlinkPeriod = 0.1f;
}

void CHUDTargetableObjects::UpdateTrailAlert()
{
    // FUN_004f1800. The blink timer (0.5, DAT_005d8ef4) -- below it nothing happens; at or past
    // the period (NaN not) it restarts with the period 0.5 and the phase flips.
    double const timer =
        GetClientFrameTimeCapped() + (double)m_TrailBlinkTimer;   // FUN_0042d680
    m_TrailBlinkTimer = (float)timer;
    if (!NotBelow(timer, 0.5f))
        return;
    if (!(timer < (double)m_TrailBlinkPeriod))
    {
        m_TrailBlinkTimer = 0.0f;
        m_TrailBlinkPeriod = 0.5f;
        m_TrailBlinkOn = (m_TrailBlinkOn == 0) ? 1 : 0;
    }

    // Shown while the player's ship has a behaviour manager whose
    // closest trailing ship is nearer than 500 (DAT_005d8ef8; ordered <) and the phase is off.
    uintptr_t hide = 1;
    CEqObj* const playerShip =
        static_cast<CEqObj*>(PlayerObjectOfClass(GetPlayerObjRW(), CObject::CLASS_SHIP));
    if (playerShip != nullptr)
    {
        IBehaviorManager* const behavior = playerShip->GetBehaviorInterface();
        if (behavior != nullptr && behavior->GetClosestTrailingShip() < 500.0f &&
            m_TrailBlinkOn == 0)
        {
            hide = 0;
        }
    }
    m_TrailAlert->SetProperty(WIN_PROP_HIDE, hide, 0);
}

void CHUDTargetableObjects::UpdateLagAlert()
{
    // FUN_004f1b40. Single player: nothing. Once a second (DAT_005d8f00) the timer loses a
    // second.
    if (SinglePlayer())
        return;
    double const timer =
        GetClientFrameTimeCapped() + (double)m_LagTimer;   // FUN_0042d680
    m_LagTimer = (float)timer;
    if (!NotBelow(timer, 1.0f))
        return;
    m_LagTimer = (float)(timer - 1.0);

    // Lit above 600 ms; above 1200 ms red and blinking, otherwise amber and steady.
    bool const slow = CDPClient::GetPingDelay() > 0x258;
    if (CDPClient::GetPingDelay() > 0x4b0)
    {
        m_LagBlinkOn = (m_LagBlinkOn == 0) ? 1 : 0;
        uintptr_t const red = reinterpret_cast<uintptr_t>(&g_NNPaletteRed);
        m_LagAlert->SetProperty(STATIC_PROP_COLOURS, red, red);
    }
    else
    {
        uintptr_t const amber = reinterpret_cast<uintptr_t>(&g_NNPaletteAmber);
        m_LagBlinkOn = 0;
        m_LagAlert->SetProperty(STATIC_PROP_COLOURS, amber, amber);
    }
    uintptr_t const hide = (slow && m_LagBlinkOn == 0) ? 0u : 1u;
    m_LagAlert->SetProperty(WIN_PROP_HIDE, hide, 0);
}
