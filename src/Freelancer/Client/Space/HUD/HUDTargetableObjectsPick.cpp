// HUD_Targetable_Objects' cursor picking: the camera-ray pick, the object under the cursor,
// the ray target and the pickable / hostile contact nearest the cursor. The class is declared
// in HUDTargetableObjects.h.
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
    // The inlined bracket test of FUN_004ed9f0 and FUN_004ee100: the edges are computed in
    // double, and each edge fails when unordered.
    bool CursorInBracket(Vector const& screen, float radius, int cursorX, int cursorY)
    {
        double const mouseX = (double)cursorX;
        double const mouseY = (double)cursorY;
        if (!(mouseX >= (double)screen.x - (double)radius))
            return false;
        if (!(mouseX <= (double)radius + (double)screen.x))
            return false;
        if (!(mouseY >= (double)screen.y - (double)radius))
            return false;
        if (!(mouseY <= (double)radius + (double)screen.y))
            return false;
        return true;
    }
} // namespace

CameraRayHit* CameraRayPickTo(CameraRayHit* out, ICamera* camera, Vector const* to,
                               CObject const* ignore, bool skipCloaked)
{
    // FUN_0051ddd0.
    CameraRayHit result;
    result.object = nullptr;
    result.instance = -1;
    result.point = {0.0f, 0.0f, 0.0f};
    result.distance = 0.0f;

    Vector const* const from = camera->GetPosition();
    unsigned const systemID = StarSysGetActiveSystemID();
    PhySys::RayHit hits[8];
    int const hitCount = PhySys::FindRayCollisions(systemID, *from, *to, hits, 8);

    // The first hit that is not Ignore (itself or through its root), not a shield part, and --
    // with bSkipCloaked -- not on a ship whose m_CloakPercent is at least 1.0 (DAT_005c75dc;
    // NaN keeps the hit).
    for (int index = 0; index < hitCount; ++index)
    {
        PhySys::RayHit const& hit = hits[index];
        if (hit.object == ignore)
            continue;
        CObject* const hitRoot = GetRoot(hit.object);
        if (hitRoot == ignore)
            continue;
        if (hit.object->IsShieldPart(hit.partID))
            continue;
        if (skipCloaked && hitRoot != nullptr &&
            IsObjectClass(hitRoot, CObject::CLASS_SHIP) &&
            static_cast<CEqObj const*>(hitRoot)->m_CloakPercent >= 1.0f)
        {
            continue;
        }

        // -1 (and an unmapped part) falls back to the object's own instance.
        long instance = hit.object->PartToInst(hit.partID);
        if (instance == -1)
            instance = hit.object->m_EngineInstanceID;

        // The camera position is fetched again; the distance is summed z, y, x.
        result.object = GetRoot(hit.object);
        result.instance = instance;
        Vector const* const cameraPos = camera->GetPosition();
        result.point = hit.point;
        double const dx = (double)hit.point.x - (double)cameraPos->x;
        double const dy = (double)hit.point.y - (double)cameraPos->y;
        double const dz = (double)hit.point.z - (double)cameraPos->z;
        result.distance = (float)std::sqrt(dz * dz + dy * dy + dx * dx);
        break;
    }

    *out = result;
    return out;
}

CameraRayHit* CameraRayPick(CameraRayHit* out, ICamera* camera, float screenX, float screenY,
                             CObject const* ignore, bool skipCloaked)
{
    // FUN_0051dd20.
    Vector direction;
    camera->Unproject(&direction, screenX, screenY);

    // Stretched to 1e7 (DAT_005dc130); the length sums y, z, x.
    double const length = std::sqrt((double)direction.y * direction.y +
                                    (double)direction.z * direction.z +
                                    (double)direction.x * direction.x);
    double const scale = 1.0e7 / length;
    direction.x = (float)((double)direction.x * scale);
    direction.y = (float)((double)direction.y * scale);
    direction.z = (float)((double)direction.z * scale);

    const Vector* const from = camera->GetPosition();
    Vector to;
    to.x = direction.x + from->x;
    to.y = direction.y + from->y;
    to.z = direction.z + from->z;
    CameraRayPickTo(out, camera, &to, ignore, skipCloaked);
    return out;
}

bool CHUDTargetableObjects::PickUnderCursor(bool quiet)
{
    // FUN_004ed9f0.
    m_PickSubObjID = SUBOBJ_ID_NONE;
    m_PickID = 0;

    IObjRW* const player = GetPlayerObjRW();   // FUN_0054baf0
    if (player == nullptr)
        return false;
    CObject* const playerShip = CObjectOfObjRW(player);
    if (playerShip == nullptr)
        return false;
    if (!IsObjectClass(playerShip, CObject::CLASS_SHIP))
        return false;

    if (g_HUDPickOverrideID != 0)
    {
        m_PickID = g_HUDPickOverrideID;
        m_PickSubObjID = SUBOBJ_ID_NONE;
        return true;
    }

    // The cursor on a waypoint marker -- the record itself, or a contact standing for it.
    HUDContactRecord const* const hover = g_HUDHoverRecord;
    if (hover == &m_WaypointRecord || (hover != nullptr && hover->isWaypoint != 0))
    {
        m_PickID = 0;
        m_PickSubObjID = SUBOBJ_ID_NONE;
        if (quiet)
            return false;
        HUDWaypointSelectPlayerWaypoint(0);   // FUN_004ceeb0
        return true;
    }
    if (hover == &m_BestPathRecord || (hover != nullptr && hover->isBestPath != 0))
    {
        m_PickID = 0;
        m_PickSubObjID = SUBOBJ_ID_NONE;
        if (quiet)
            return false;
        HUDWaypointSelectBestPath(0);   // FUN_004cef30
        return true;
    }

    // Rebuild the contacts, then the nav waypoint's bracket, else the best-path waypoint's, under
    // the cursor.
    RebuildContacts();   // FUN_004ed180
    int cursorX = 0;
    int cursorY = 0;
    int cursorZ = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);
    HUDContactRecord const* record = nullptr;
    if (m_WaypointRecord.onScreen != 0 &&
        CursorInBracket(m_WaypointRecord.screen, m_WaypointRecord.screenRadius, cursorX, cursorY))
    {
        record = &m_WaypointRecord;
    }
    else if (m_BestPathRecord.onScreen != 0 &&
             CursorInBracket(m_BestPathRecord.screen, m_BestPathRecord.screenRadius, cursorX,
                             cursorY))
    {
        record = &m_BestPathRecord;
    }

    // The waypoint wins unless a bracketed contact is there too whose bracket is not larger (only
    // an ordered m_HotScreenRadius > Record->ScreenRadius keeps the waypoint). The result is "not
    // quiet".
    if (record != nullptr && (m_HotIndex < 0 || m_HotScreenRadius > record->screenRadius))
    {
        if (record == &m_WaypointRecord)
        {
            if (!quiet)
                HUDWaypointSelectPlayerWaypoint(0);   // FUN_004ceeb0
        }
        else if (!quiet)
        {
            HUDWaypointSelectBestPath(0);   // FUN_004cef30
        }
        m_PickID = 0;
        m_PickSubObjID = SUBOBJ_ID_NONE;
        return !quiet;
    }

    // The bracketed contact; a solar with a known parent picks the parent's id.
    if (m_HotIndex >= 0)
    {
        IObjRW* const hot =
            WatchedObject(m_ScanEntries->m_Entries[m_HotIndex]);
        if (hot != nullptr)
        {
            m_PickID = hot->GetID();
            m_PickSubObjID = SUBOBJ_ID_NONE;
            CObject const* const hotObject = hot->Cobject();
            if (hotObject == nullptr ||
                !IsObjectClass(hotObject, CObject::CLASS_SOLAR))
                return m_PickID != 0;

            CSolar const* const solar = static_cast<CSolar const*>(hotObject);
            if (!solar->GetParentNickname().IsEmpty())
            {
                CClientGameobj* const parent =
                    ClientObjDB_FindObject(solar->GetParentNickname().m_ID, (int)ClientGameobjKind::SOLAR);   // FUN_005416c0
                if (parent != nullptr)
                    m_PickID = static_cast<IObjRW*>(parent)->GetID();
            }
            return m_PickID != 0;
        }
    }

    // The camera ray from the cursor, past the player's ship and over fully cloaked ships.
    ICamera* const camera = GetClientSoundListenerObject();   // FUN_0040f130
    CameraRayHit hit;
    CameraRayPick(&hit, camera, (float)cursorX, (float)cursorY,
                  playerShip, true);
    PickRayTarget(&hit, &m_PickID, &m_PickSubObjID);

    // The squared distance a hostile contact has to beat; retail keeps it in the argument's own
    // stack slot. With a ray pick it is FLT_MAX squared, which overflows to +inf as a float. With
    // the nearest pickable object it is that object's squared distance from the camera, summed
    // z, x, y. With neither, the slot still holds bQuiet's dword (1 or 0) read as a float: the
    // smallest denormal or +0.
    float hostileLimit = 0.0f;
    if (m_PickID != 0)
    {
        hostileLimit = std::numeric_limits<float>::infinity();
    }
    else
    {
        unsigned const argumentDword = quiet ? 1u : 0u;
        BitCopy(hostileLimit, argumentDword);
        CClientGameobj* const nearGameobj = FindPickableNearCursor();   // FUN_004ee100
        if (nearGameobj != nullptr)
        {
            IObjRW* const nearObject = nearGameobj;
            m_PickID = nearObject->GetID();
            Vector const* const cameraPos = camera->GetPosition();
            Vector const& nearPos = nearObject->GetPosition();
            double const dx = (double)nearPos.x - (double)cameraPos->x;
            double const dy = (double)nearPos.y - (double)cameraPos->y;
            double const dz = (double)nearPos.z - (double)cameraPos->z;
            hostileLimit = (float)(dz * dz + dx * dx + dy * dy);
        }
    }

    // A hostile contact under the cursor takes over when it is nearer the camera (summed z, y, x;
    // only an ordered <).
    IObjRW* const hostile = FindHostileContactNearCursor();   // FUN_004f1c20
    if (hostile == nullptr)
        return m_PickID != 0;

    Vector const* const cameraPos = camera->GetPosition();
    Vector const& hostilePos = hostile->GetPosition();
    double const dx = (double)hostilePos.x - (double)cameraPos->x;
    double const dy = (double)hostilePos.y - (double)cameraPos->y;
    double const dz = (double)hostilePos.z - (double)cameraPos->z;
    if (dz * dz + dy * dy + dx * dx < (double)hostileLimit)
    {
        m_PickID = hostile->GetID();
        g_Fdump(FDUMP_WARNING, "%s(%d) : *** WARNING: %s",
              "E:\\FL\\Scratch\\Source\\Client\\Space\\HUD_Targetable_Objects.cpp", 0x9ae,
              "Used Hostile Pick Assistance!");
    }
    return m_PickID != 0;
}

void CHUDTargetableObjects::PickRayTarget(CameraRayHit const* hit, unsigned* outID,
                                         unsigned short* outSubObjID)
{
    // FUN_004edeb0.
    *outID = 0;
    *outSubObjID = SUBOBJ_ID_NONE;

    IObjRW* const player = GetPlayerObjRW();   // FUN_0054baf0
    if (player == nullptr)
        return;
    CObject* const playerShip = CObjectOfObjRW(player);
    if (playerShip == nullptr)
        return;
    if (!IsObjectClass(playerShip, CObject::CLASS_SHIP))
        return;

    CObject* const object = hit->object;
    if (object == nullptr)
        return;
    if (!IsObjectClass(object, CObject::CLASS_SIMPLE))
        return;
    CSimple const* const simple = static_cast<CSimple const*>(object);

    // With a radar range under 2500 (ordered <), the object's surface -- its centre's distance
    // from the ship (the offset rounded to floats first; summed y, z, x) less its radius, taken
    // absolute -- must lie within it (only an ordered > is out of range).
    float range = DEFAULT_RADAR_RANGE;
    if (m_Scanner != nullptr)
        range = m_Scanner->GetRadarRange();
    bool outOfRange = false;
    if (range < DEFAULT_RADAR_RANGE)
    {
        Vector center;
        float const radius = object->GetPhysicalRadiusR(center);
        Vector offset;
        offset.x = center.x - playerShip->m_WorldPosition.x;
        offset.y = center.y - playerShip->m_WorldPosition.y;
        offset.z = center.z - playerShip->m_WorldPosition.z;
        double const length = std::sqrt((double)offset.y * offset.y +
                                        (double)offset.z * offset.z +
                                        (double)offset.x * offset.x);
        if (std::fabs(length - (double)radius) > (double)range)
            outOfRange = true;
    }

    // In range, the object's id -- at once for one with any of the type bits 7, otherwise only
    // within 45 of its radii (DAT_005d95ac; summed z, y, x; ordered <). Type 0x20004000 is never
    // picked.
    if (!outOfRange)
    {
        unsigned const type = simple->m_TypeBits;
        if ((type & (OBJ_NON_TARGETABLE | OBJ_ASTEROID)) == 0)
        {
            if ((type & (OBJ_MOON | OBJ_PLANET | OBJ_SUN)) != 0)
            {
                *outID = simple->m_ID;
            }
            else
            {
                Vector center;
                float const radius = object->GetPhysicalRadiusR(center);
                double const dx = (double)center.x -
                                  (double)playerShip->m_WorldPosition.x;
                double const dy = (double)center.y -
                                  (double)playerShip->m_WorldPosition.y;
                double const dz = (double)center.z -
                                  (double)playerShip->m_WorldPosition.z;
                double const ratio =
                    std::sqrt(dz * dz + dy * dy + dx * dx) / (double)radius;
                if (ratio < 45.0)
                    *outID = simple->m_ID;
            }
        }
    }

    // The sub-object only for an equipped object (class 0x103) in range.
    CObject* const equipped = hit->object;
    if (equipped == nullptr)
        return;
    if (!IsObjectClass(equipped, CObject::CLASS_EQ_OBJ))
        return;
    if (outOfRange)
        return;

    // A solar with a known parent picks the parent, whole.
    if (IsObjectClass(equipped, CObject::CLASS_SOLAR))
    {
        CSolar const* const solar = static_cast<CSolar const*>(equipped);
        if (!solar->GetParentNickname().IsEmpty())
        {
            CClientGameobj* const parent =
                ClientObjDB_FindObject(solar->GetParentNickname().m_ID, (int)ClientGameobjKind::SOLAR);   // FUN_005416c0
            if (parent != nullptr)
            {
                *outID = static_cast<IObjRW*>(parent)->GetID();
                *outSubObjID = SUBOBJ_ID_NONE;
            }
        }
    }

    // Then the hit instance's sub-object, with the root reported as none. This overwrites the
    // parent's SUBOBJ_ID_NONE above too.
    *outSubObjID = static_cast<CEqObj const*>(equipped)->InstToSubobjID(hit->instance);
    if (*outSubObjID == SUBOBJ_ID_ROOT)
        *outSubObjID = SUBOBJ_ID_NONE;
}

CClientGameobj* CHUDTargetableObjects::FindPickableNearCursor()
{
    // FUN_004ee100. Bucket 2 of the client ObjDB (FUN_00540fc0).
    CClientGameobj* best = nullptr;
    float bestDistance = 1.0e20f;
    int const kind = (int)ClientGameobjKind::SOLAR;
    for (CClientGameobj* gameobj = ClientObjDB_GetKindHead(&kind); gameobj != nullptr;
         gameobj = gameobj->m_ListNext)
    {
        // A simple whose TypeBits low byte has bit 7.
        IObjRW* const object = gameobj;
        CObject const* const target = object->Cobject();
        if (target == nullptr)
            continue;
        if (!IsObjectClass(target, CObject::CLASS_SIMPLE))
            continue;
        if ((static_cast<CSimple const*>(target)->m_TypeBits & OBJ_TRADELANE_RING) == 0)
            continue;

        Vector const center = object->GetCenterOfMass();
        Vector partCenter;
        float const radius = object->Cobject()->GetPhysicalRadiusR(partCenter);
        Vector screen;
        float screenRadius = 0.0f;
        float distance = 0.0f;
        if (!ProjectContact(&center, radius, &screen, &screenRadius, &distance))
            continue;

        // The doubled bracket (rounded to float) holds the cursor.
        screenRadius = screenRadius + screenRadius;
        int cursorX = 0;
        int cursorY = 0;
        int cursorZ = 0;
        GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);
        if (!CursorInBracket(screen, screenRadius, cursorX, cursorY))
            continue;

        // The nearest (ordered <).
        if (distance < bestDistance)
        {
            bestDistance = distance;
            best = gameobj;
        }
    }

    // Only under 11000 (DAT_005d9610; ordered <).
    if (bestDistance < 11000.0f)
        return best;
    return nullptr;
}

IObjRW* CHUDTargetableObjects::FindHostileContactNearCursor()
{
    // FUN_004f1c20.
    IObjRW* const player = GetPlayerObjRW();   // FUN_0054baf0
    if (player == nullptr)
        return nullptr;

    // FUN_0040f130's result is not used. The cursor as a fraction of the surface from its
    // centre: (mouse - size * 0.5) / size, the half size (DAT_005c75e0) and the fraction rounded
    // to float.
    IObjRW* best = nullptr;
    float bestDistance = FLT_MAX;
    GetClientSoundListenerObject();
    int cursorX = 0;
    int cursorY = 0;
    int cursorZ = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);
    double const width = (double)(int)g_RenderSurfaceWidth;    // DAT_00610850
    double const height = (double)(int)g_RenderSurfaceHeight;  // DAT_00610854
    float const halfWidth = (float)(width * 0.5);
    float const cursorFracX =
        (float)(((double)cursorX - (double)halfWidth) / width);
    float const halfHeight = (float)(height * 0.5);
    float const cursorFracY =
        (float)(((double)cursorY - (double)halfHeight) / height);

    // The scan list and the contact vector walked by one index.
    for (int index = 0; index < m_ScanEntries->m_Count; ++index)
    {
        IObjRW* const object =
            WatchedObject(m_ScanEntries->m_Entries[index]);
        if (object == nullptr)
            continue;
        HUDContactRecord const& record = m_Contacts.data()[index];
        if (record.onScreen == 0)
            continue;
        if ((record.typeFlags & OBJ_FIGHTER) == 0)
            continue;
        // FUN_0045a490 -- hostile only.
        if (GetAttitudeClass(player, object) != -1)
            continue;

        // The contact's circle, in the same units, holds the cursor (DAT_005d8f20; NaN fails).
        double const dx = (double)cursorFracX -
                          ((double)record.screen.x - (double)halfWidth) / width;
        double const dy = (double)cursorFracY -
                          ((double)record.screen.y - (double)halfHeight) / height;
        double const r = (double)record.screenRadius / width;
        if (!(r * r + (double)0.003f > dy * dy + dx * dx))
            continue;

        // The nearest (ordered <).
        if (record.distance < bestDistance)
        {
            best = object;
            bestDistance = record.distance;
        }
    }
    return best;
}
