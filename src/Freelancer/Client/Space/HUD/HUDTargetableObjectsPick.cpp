// HUD_Targetable_Objects' cursor picking: the camera-ray pick, the object under the cursor,
// the ray target and the pickable / hostile contact nearest the cursor. The class is declared
// in HUDTargetableObjects.h.
//
// Retail: freelancer.exe, Client\Space\HUD_Targetable_Objects.cpp, class HUD_Targetable_Objects.

#include "HUDTargetableObjects.h"  // CHUDTargetableObjects, HUDContactRecord, CameraRayPick, CameraRayPickTo, CameraRayHit
#include "Common/Hierarchy.h"  // GetRoot
#include "Common/Solar.h"  // CSolar
#include "Port/BitCast.h"  // BitCopy
#include "Common/Archetype.h"  // OBJ_* classes
#include "Space/Objects/GameObj.h"  // CClientGameobj, ClientGameobjKind
#include "Space/Objects/ClientObjDB.h"  // ClientObjDB_FindObject, ClientObjDB_GetKindHead
#include "Common/IObjInspectImpl.h"  // IObjRW, WatchedObject
#include "Common/CmnMisc.h"  // SUBOBJ_ID_NONE, SUBOBJ_ID_ROOT
#include "Common/PhySys.h"  // PhySys::FindRayCollisions, PhySys::RayHit
#include "Core/RenderMgr.h"  // g_RenderSurfaceWidth / g_RenderSurfaceHeight
#include "HUD_Waypoint.h"  // CHUD_Waypoint::SelectPlayerWaypoint, CHUD_Waypoint::SelectBestPath
#include "Common/Mouse.h"  // GetClientSoftwareCursor
#include "Common/Audio/ClientSoundArch.h"  // GetClientSoundListenerObject
#include "Space/PlayerBehavior.h"  // GetPlayerObjRW
#include "Space/Environment/StarSys.h"  // StarSysGetActiveSystemID, GetAttitudeClass
#include "HUDTargetableObjectsInternal.h"  // CObjectOfObjRW, DEFAULT_RADAR_RANGE, g_HUDHoverRecord, g_HUDPickOverrideID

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
    result.Object = nullptr;
    result.Instance = -1;
    result.Point = {0.0f, 0.0f, 0.0f};
    result.Distance = 0.0f;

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
        if (hit.Object == ignore)
            continue;
        CObject* const hitRoot = GetRoot(hit.Object);
        if (hitRoot == ignore)
            continue;
        if (hit.Object->IsShieldPart(hit.PartID))
            continue;
        if (skipCloaked && hitRoot != nullptr &&
            IsObjectClass(hitRoot, CObject::CLASS_SHIP) &&
            static_cast<CEqObj const*>(hitRoot)->GetCloakPercentage() >= 1.0f)
        {
            continue;
        }

        // -1 (and an unmapped part) falls back to the object's own instance.
        long instance = hit.Object->PartToInst(hit.PartID);
        if (instance == -1)
            instance = hit.Object->GetIndex();

        // The camera position is fetched again; the distance is summed z, y, x.
        result.Object = GetRoot(hit.Object);
        result.Instance = instance;
        Vector const* const cameraPos = camera->GetPosition();
        result.Point = hit.Point;
        double const dx = (double)hit.Point.x - (double)cameraPos->x;
        double const dy = (double)hit.Point.y - (double)cameraPos->y;
        double const dz = (double)hit.Point.z - (double)cameraPos->z;
        result.Distance = (float)std::sqrt(dz * dz + dy * dy + dx * dx);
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
    if (hover == &m_WaypointRecord || (hover != nullptr && hover->IsWaypoint != 0))
    {
        m_PickID = 0;
        m_PickSubObjID = SUBOBJ_ID_NONE;
        if (quiet)
            return false;
        CHUD_Waypoint::SelectPlayerWaypoint(0);   // FUN_004ceeb0
        return true;
    }
    if (hover == &m_BestPathRecord || (hover != nullptr && hover->IsBestPath != 0))
    {
        m_PickID = 0;
        m_PickSubObjID = SUBOBJ_ID_NONE;
        if (quiet)
            return false;
        CHUD_Waypoint::SelectBestPath(0);   // FUN_004cef30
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
    if (m_WaypointRecord.OnScreen != 0 &&
        CursorInBracket(m_WaypointRecord.Screen, m_WaypointRecord.ScreenRadius, cursorX, cursorY))
    {
        record = &m_WaypointRecord;
    }
    else if (m_BestPathRecord.OnScreen != 0 &&
             CursorInBracket(m_BestPathRecord.Screen, m_BestPathRecord.ScreenRadius, cursorX,
                             cursorY))
    {
        record = &m_BestPathRecord;
    }

    // The waypoint wins unless a bracketed contact is there too whose bracket is not larger (only
    // an ordered m_HotScreenRadius > Record->ScreenRadius keeps the waypoint). The result is "not
    // quiet".
    if (record != nullptr && (m_HotIndex < 0 || m_HotScreenRadius > record->ScreenRadius))
    {
        if (record == &m_WaypointRecord)
        {
            if (!quiet)
                CHUD_Waypoint::SelectPlayerWaypoint(0);   // FUN_004ceeb0
        }
        else if (!quiet)
        {
            CHUD_Waypoint::SelectBestPath(0);   // FUN_004cef30
        }
        m_PickID = 0;
        m_PickSubObjID = SUBOBJ_ID_NONE;
        return !quiet;
    }

    // The bracketed contact; a solar with a known parent picks the parent's id.
    if (m_HotIndex >= 0)
    {
        IObjRW* const hot =
            WatchedObject(m_ScanEntries->GetEntries()[m_HotIndex]);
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
                    ClientObjDB_FindObject(solar->GetParentNickname().ID, (int)ClientGameobjKind::SOLAR);   // FUN_005416c0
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

    CObject* const object = hit->Object;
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
        offset.x = center.x - playerShip->GetPosition().x;
        offset.y = center.y - playerShip->GetPosition().y;
        offset.z = center.z - playerShip->GetPosition().z;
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
        unsigned const type = simple->GetType();
        if ((type & (OBJ_NON_TARGETABLE | OBJ_ASTEROID)) == 0)
        {
            if ((type & (OBJ_MOON | OBJ_PLANET | OBJ_SUN)) != 0)
            {
                *outID = simple->GetID();
            }
            else
            {
                Vector center;
                float const radius = object->GetPhysicalRadiusR(center);
                double const dx = (double)center.x -
                                  (double)playerShip->GetPosition().x;
                double const dy = (double)center.y -
                                  (double)playerShip->GetPosition().y;
                double const dz = (double)center.z -
                                  (double)playerShip->GetPosition().z;
                double const ratio =
                    std::sqrt(dz * dz + dy * dy + dx * dx) / (double)radius;
                if (ratio < 45.0)
                    *outID = simple->GetID();
            }
        }
    }

    // The sub-object only for an equipped object (class 0x103) in range.
    CObject* const equipped = hit->Object;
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
                ClientObjDB_FindObject(solar->GetParentNickname().ID, (int)ClientGameobjKind::SOLAR);   // FUN_005416c0
            if (parent != nullptr)
            {
                *outID = static_cast<IObjRW*>(parent)->GetID();
                *outSubObjID = SUBOBJ_ID_NONE;
            }
        }
    }

    // Then the hit instance's sub-object, with the root reported as none. This overwrites the
    // parent's SUBOBJ_ID_NONE above too.
    *outSubObjID = static_cast<CEqObj const*>(equipped)->InstToSubobjID(hit->Instance);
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
         gameobj = gameobj->GetListNext())
    {
        // A simple whose TypeBits low byte has bit 7.
        IObjRW* const object = gameobj;
        CObject const* const target = object->Cobject();
        if (target == nullptr)
            continue;
        if (!IsObjectClass(target, CObject::CLASS_SIMPLE))
            continue;
        if ((static_cast<CSimple const*>(target)->GetType() & OBJ_TRADELANE_RING) == 0)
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
    for (int index = 0; index < m_ScanEntries->GetCount(); ++index)
    {
        IObjRW* const object =
            WatchedObject(m_ScanEntries->GetEntries()[index]);
        if (object == nullptr)
            continue;
        HUDContactRecord const& record = m_Contacts.data()[index];
        if (record.OnScreen == 0)
            continue;
        if ((record.TypeFlags & OBJ_FIGHTER) == 0)
            continue;
        // FUN_0045a490 -- hostile only.
        if (GetAttitudeClass(player, object) != -1)
            continue;

        // The contact's circle, in the same units, holds the cursor (DAT_005d8f20; NaN fails).
        double const dx = (double)cursorFracX -
                          ((double)record.Screen.x - (double)halfWidth) / width;
        double const dy = (double)cursorFracY -
                          ((double)record.Screen.y - (double)halfHeight) / height;
        double const r = (double)record.ScreenRadius / width;
        if (!(r * r + (double)0.003f > dy * dy + dx * dx))
            continue;

        // The nearest (ordered <).
        if (record.Distance < bestDistance)
        {
            best = object;
            bestDistance = record.Distance;
        }
    }
    return best;
}
