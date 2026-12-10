// CHUDTargetableObjects' lead markers, aim point and alerts (missile, trail, lag). The class
// is declared in HUDTargetableObjects.h.
//
// Retail: freelancer.exe, Client\Space\HUD_Targetable_Objects.cpp, class HUD_Targetable_Objects.

#include "HUDTargetableObjects.h"
#include "Common/Archetype.h"
#include "DALib/Net.h"
#include "Core/GameOptions.h"
#include "Interface/UISounds.h"
#include "Space/Objects/GameObj.h"
#include "Space/Objects/ClientObjDB.h"
#include "Common/FLIDMaker.h"
#include "Common/IObjInspectImpl.h"
#include "Common/CmnMisc.h"
#include "Common/PhySys.h"
#include "Core/RenderMgr.h"
#include "Core/FrameTimer.h"
#include "Core/Widescreen.h"
#include "Common/Mouse.h"
#include "Common/Audio/ClientSoundArch.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerBehavior.h"
#include "Space/Environment/StarSys.h"
#include "Interface/Win3DRenderables.h"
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

// Constants local to this file.
namespace
{
    // The missile alert's voice lines.
    unsigned const VOICE_INCOMING_TORPEDO = CreateID("incoming_torpedo");

    unsigned const VOICE_INCOMING_MISSILE = CreateID("incoming_missile");

    // The lag alert's ping thresholds in milliseconds: lit above the first, red and blinking
    // above the second.
    constexpr int LAG_ALERT_PING_MS = 600;
    constexpr int LAG_ALERT_SEVERE_PING_MS = 1200;
} // namespace

// Retail: 0x004f1dd0
void CHUDTargetableObjects::CollectLeadMarkers()
{
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
        return;
    ICamera* const camera = GetClientSoundListenerObject();
    int const lastColumn = (int)g_RenderSurfaceWidth - 1;
    int const lastRow = (int)g_RenderSurfaceHeight - 1;

    // Every gameobj of ObjDB bucket 9.
    int const kind = (int)ClientGameobjKind::DYNAMIC_ASTEROID;
    for (CClientGameobj* gameobj = ClientObjDB_GetKindHead(&kind); gameobj != nullptr;
         gameobj = gameobj->GetListNext())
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

        // No null test on the player's ship, as in the original.
        CShip* const playerShip = static_cast<CShip*>(PlayerObjectOfClass(player, CObject::CLASS_SHIP));
        Vector lead;
        if (!playerShip->GetTgtLeadFirePos(objRW, lead))
            continue;

        // The projection's result is not tested.
        m_LeadMarkers.emplace_back();
        HUDLeadMarker& marker = m_LeadMarkers.back();
        marker.Target.Set(gameobj);
        marker.LeadWorld = lead;
        marker.LeadScreen = {0.0f, 0.0f, 0.0f};
        ICamera* const leadCamera = GetClientSoundListenerObject();
        leadCamera->ProjectVec(&marker.LeadScreen, &marker.LeadWorld);
    }
}

// Retail: 0x004f2070
void CHUDTargetableObjects::DrawLeadMarkers()
{
    // GetClientSoundListenerObject's result is not used; the player is not null-tested (Render
    // calls this only for a player ship).
    GetClientSoundListenerObject();
    IObjRW* const player = GetPlayerObjRW();
    IObjRW* playerTarget = nullptr;
    player->GetTarget(playerTarget);

    // The palette red as A:R:G:B, once with its alpha and once with alpha 0 for the edges.
    unsigned char const* const red = reinterpret_cast<unsigned char const*>(&g_NNPaletteRed);
    unsigned long const edgeColor = ((unsigned long)red[0] << 16) |
                                    ((unsigned long)red[1] << 8) |
                                    (unsigned long)red[2];
    unsigned long const color = ((unsigned long)red[3] << 24) | edgeColor;

    // A cross on every marker whose object is still there: 6 pixels of the 640-wide unit on the
    // player's target, 2 on a fighter, freighter, gunboat, cruiser, transport, mining ship,
    // guided munition or mine, none otherwise; a zero size draws nothing (NaN draws).
    for (std::list<HUDLeadMarker>::iterator it = m_LeadMarkers.begin(); it != m_LeadMarkers.end();
         ++it)
    {
        HUDLeadMarker const& marker = *it;
        IObjRW* const object = WatchedObject(marker.Target);
        if (object == nullptr)
            continue;
        unsigned type = 0;
        object->GetType(type);
        float size = 0.0f;
        // Port-only Hor+: marker size follows the height-scaled interface; the original uses the
        // surface width.
        double const unit = WidescreenEquivalentSurfaceWidth() * (double)0.0015625f;
        if (object == playerTarget)
            size = (float)(unit * 6.0);
        else if ((type & (OBJ_FIGHTER | OBJ_FREIGHTER | OBJ_GUNBOAT | OBJ_CRUISER | OBJ_TRANSPORT | OBJ_MINING | OBJ_GUIDED | OBJ_MINE)) != 0)
            size = (float)(unit + unit);
        else
            continue;
        if (size == 0.0f)
            continue;

        float const x = marker.LeadScreen.x;
        float const y = marker.LeadScreen.y;
        Vector const leftEnd = {x - size, y, 0.0f};
        Vector const rightEnd = {size + x, y, 0.0f};
        Win3DImmedDrawLine(&leftEnd, &rightEnd, color, edgeColor, 2.0f);
        Vector const topEnd = {x, y - size, 0.0f};
        Vector const bottomEnd = {x, size + y, 0.0f};
        Win3DImmedDrawLine(&topEnd, &bottomEnd, color, edgeColor, 2.0f);
    }
}

// Retail: 0x004f2220
void CHUDTargetableObjects::UpdateAimPoint()
{
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
        return;
    m_FireAttitude = 0;
    unsigned playerTargetID = 0;
    IObjRW* playerTarget = nullptr;
    player->GetTarget(playerTarget);
    if (playerTarget != nullptr)
        playerTargetID = playerTarget->GetID();

    // A simple under the camera ray moving slower than 5 (|v|^2 < 25, summed x, y, z) that is a
    // ship, a solar or loot counts; its client object's attitude towards the player becomes the
    // fire attitude.
    bool rayUsed = false;
    CObject* const rayTarget = m_RayHit.Object;
    if (rayTarget != nullptr && IsObjectClass(rayTarget, CObject::CLASS_SIMPLE))
    {
        Vector const velocity = rayTarget->GetVelocity();
        double const speedSq = (double)velocity.x * velocity.x +
                               (double)velocity.y * velocity.y +
                               (double)velocity.z * velocity.z;
        CSimple const* const simple = static_cast<CSimple const*>(rayTarget);
        if (speedSq < 25.0 && (simple->GetType() & (OBJ_SHIP_MASK | OBJ_SOLAR_NO_WAYPOINT_MASK | OBJ_LOOT)) != 0)
        {
            rayUsed = true;
            CClientGameobj* const gameobj = ClientObjDB_FindObject(simple->GetID(), 0);
            if (gameobj != nullptr)
                m_FireAttitude = GetAttitudeClass(player, gameobj);
        }
    }

    // The cursor as a fraction of the surface from its centre (as FindHostileContactNearCursor),
    // and the depth to beat: FLT_MAX, or the ray hit's distance squared when the ray object
    // counted.
    ICamera* const camera = GetClientSoundListenerObject();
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
        bestDepthSq = (float)((double)m_RayHit.Distance * m_RayHit.Distance);

    // The lead marker nearest the camera among those whose screen position lies within a radius
    // of the cursor (0.003 for the player's target, else 0.002 -- compared against the squared
    // distance, as in the original), nearer than the depth to beat. The marker's watcher is not
    // null-tested before GetID, as in the original.
    HUDLeadMarker const* best = nullptr;
    for (std::list<HUDLeadMarker>::iterator it = m_LeadMarkers.begin(); it != m_LeadMarkers.end();
         ++it)
    {
        HUDLeadMarker const& marker = *it;
        IObjRW* const object = WatchedObject(marker.Target);
        float const radius = (object->GetID() == playerTargetID) ? 0.003f : 0.002f;
        double const dx = (double)cursorFracX -
                          ((double)marker.LeadScreen.x - (double)halfWidth) / width;
        double const dy = (double)cursorFracY -
                          ((double)marker.LeadScreen.y - (double)halfHeight) / height;
        double const screenDistSq = dy * dy + dx * dx;
        if (!(screenDistSq < (double)radius))
            continue;
        Vector const* const cameraPos = camera->GetPosition();
        Vector offset;   // rounded to float, as in the original
        offset.x = marker.LeadWorld.x - cameraPos->x;
        offset.y = marker.LeadWorld.y - cameraPos->y;
        offset.z = marker.LeadWorld.z - cameraPos->z;
        double const depthSq = (double)offset.z * offset.z +
                               (double)offset.y * offset.y +
                               (double)offset.x * offset.x;
        if (!(depthSq < (double)bestDepthSq))
            continue;
        bestScreenDistSq = (float)screenDistSq;
        bestDepthSq = (float)depthSq;
        best = &marker;
        bestAttitude = GetAttitudeClass(player, object);
    }

    // A marker latches the fire attitude; unless auto-aim is set to 5 (GAME_OPT_PLAYER_GROUP > 0
    // and GAME_OPT_AUTO_AIM == 5), a marker within 0.001 of the cursor puts the aim point on its
    // lead position.
    m_FireAttitudeFlag = 0;
    if (best != nullptr)
    {
        m_FireAttitudeFlag = 1;
        m_FireAttitude = bestAttitude;
        bool const autoAim5 =
            GetGameOption(GAME_OPT_PLAYER_GROUP) > 0 && GetGameOption(GAME_OPT_AUTO_AIM) == 5;
        if (!autoAim5 && bestScreenDistSq < 0.001f)
        {
            m_AimPoint = best->LeadWorld;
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
        double const dx = (double)best->LeadWorld.x - (double)cameraPos->x;
        double const dy = (double)best->LeadWorld.y - (double)cameraPos->y;
        double const dz = (double)best->LeadWorld.z - (double)cameraPos->z;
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
    // null test on the player's ship, as in the original), or 1e10 when that fails.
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
    if (rayUsed && m_RayHit.Distance < gunRange)
        reach = m_RayHit.Distance;
    Vector scaled;
    scaled.x = (float)((double)direction.x * reach);
    scaled.y = (float)((double)direction.y * reach);
    scaled.z = (float)((double)direction.z * reach);
    Vector const* const origin = camera->GetPosition();
    m_AimPoint.x = scaled.x + origin->x;
    m_AimPoint.y = scaled.y + origin->y;
    m_AimPoint.z = scaled.z + origin->z;
}

// Retail: 0x004f18d0
void CHUDTargetableObjects::UpdateMissileAlert()
{
    // The blink timer (0.1) -- below it nothing happens; at or past
    // the period the phase flips and the timer restarts.
    bool toggled = false;
    double const timer =
        GetClientFrameTimeCapped() + (double)m_MissileBlinkTimer;
    m_MissileBlinkTimer = (float)timer;
    if (!NotBelow(timer, 0.1f))
        return;
    if (!(timer < (double)m_MissileBlinkPeriod))   // NaN does not flip
    {
        m_MissileBlinkOn = (m_MissileBlinkOn == 0) ? 1 : 0;
        m_MissileBlinkTimer = 0.0f;
        toggled = true;
    }

    // The nearest scanned missile (OBJ_GUIDED) targeting the player, by squared distance
    // (summed z, y, x; ordered <). The first one found since the alert went dark queues the
    // voice line: "incoming_torpedo" for a munition of HP_TYPE_TORPEDO, else
    // "incoming_missile".
    float nearest = 1.0e12f;
    bool any = false;
    IObjRW* const player = GetPlayerObjRW();
    if (player != nullptr)
    {
        for (int index = 0; index < m_ScanEntries->GetCount(); ++index)
        {
            IObjRW* const missile =
                WatchedObject(m_ScanEntries->GetEntries()[index]);
            if (missile == nullptr)
                continue;
            if ((m_Contacts.data()[index].TypeFlags & OBJ_GUIDED) == 0)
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
                static_cast<Archetype::CMunitionArchetype const*>(arch)->HPType == HP_TYPE_TORPEDO)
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
    // none, the period drops back to 0.1; with one, a flip rings UI_SOUND_INCOMING_MISSILE
    // ("ui_incoming_missile") and the period becomes sqrt(nearest) * 0.001, at least 0.1; the
    // unrounded double is compared.
    uintptr_t const hide = (any && m_MissileBlinkOn == 0) ? 0u : 1u;
    m_MissileAlert->SetProperty(WIN_PROP_HIDE, hide, 0);
    m_MissileWarned = any ? 1 : 0;
    if (!any)
    {
        m_MissileBlinkPeriod = 0.1f;
        return;
    }
    if (toggled)
        PlayOrRewindUISoundSlot(UI_SOUND_INCOMING_MISSILE);
    double const period = std::sqrt((double)nearest) * 0.001;
    m_MissileBlinkPeriod = (float)period;
    if (period < (double)0.1f)
        m_MissileBlinkPeriod = 0.1f;
}

// Retail: 0x004f1800
void CHUDTargetableObjects::UpdateTrailAlert()
{
    // The blink timer (0.5) -- below it nothing happens; at or past
    // the period (NaN not) it restarts with the period 0.5 and the phase flips.
    double const timer =
        GetClientFrameTimeCapped() + (double)m_TrailBlinkTimer;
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
    // closest trailing ship is nearer than 500 (ordered <) and the phase is off.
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

// Retail: 0x004f1b40
void CHUDTargetableObjects::UpdateLagAlert()
{
    // Single player: nothing. Once a second the timer loses a second.
    if (SinglePlayer())
        return;
    double const timer =
        GetClientFrameTimeCapped() + (double)m_LagTimer;
    m_LagTimer = (float)timer;
    if (!NotBelow(timer, 1.0f))
        return;
    m_LagTimer = (float)(timer - 1.0);

    // Lit above 600 ms; above 1200 ms red and blinking, otherwise amber and steady.
    bool const slow = CDPClient::GetPingDelay() > LAG_ALERT_PING_MS;
    if (CDPClient::GetPingDelay() > LAG_ALERT_SEVERE_PING_MS)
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
