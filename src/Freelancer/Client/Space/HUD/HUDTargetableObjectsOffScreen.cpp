// HUD_Targetable_Objects' off-screen contacts: the edge arrow of a contact outside the view.
// The class is declared in HUDTargetableObjects.h.
//
// Retail: freelancer.exe, Client\Space\HUD_Targetable_Objects.cpp, class HUD_Targetable_Objects.

#include "HUDTargetableObjects.h"  // CHUDTargetableObjects, HUDContactRecord, HUDMeshRect, HUDTargetMarkerColor
#include "Common/Archetype.h"  // OBJ_MOON, OBJ_PLANET, OBJ_SHIP_MASK
#include "Common/Graphics/EngineLight.h"  // CEngineLight::ClearRegisteredList
#include "Common/Csys.h"  // Acquire3DMathEngine, LookMatrix, RotateMatrix
#include "Common/IObjInspectImpl.h"  // IObjRW (and CEqObj, CSimple through it)
#include "Common/Reputation.h"  // Reputation::Vibe::GetAffiliation
#include "HUDComm.h"  // HUDCommIsWatchedObjectID
#include "HUD_Core.h"  // HUDSampleShieldHitPoints (and g_HUDObjectsMath through it)
#include "Common/Mouse.h"  // GetClientSoftwareCursor
#include "Common/Audio/ClientSoundArch.h"  // GetClientSoundListenerObject
#include "Interface/Controls/ButtonMontage.h"  // ButtonMontageTile, NNMontageDrawTileAt
#include "Interface/Controls/UIPulse.h"  // g_NNPaletteRed / Amber / Blue / Violet
#include "Space/PlayerBehavior.h"  // GetPlayerObjRW
#include "Space/Cameras/SpaceCamera.h"  // CSpaceCamera, AsCamera, SpaceCameraHorPlusScale
#include "Interface/Win3D.h"  // Win3DGetCamera
#include "Common/Graphics/OpenGL.h"  // Win3DBegin / Win3DEnd / Win3DVertex3f / Win3DEnable / Win3DSetBlendFunc, WIN3D_*
#include "HUDTargetableObjectsInternal.h"  // g_HUDHoverRecord, g_HUDPickOverrideID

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
    // The cursor test of FUN_004f0900 (inlined twice), the same shape as FUN_004f0620's:
    // ArrowPos through the Win3D camera (a failure is "not under the cursor"), then its distance
    // to the cursor compared with the pick radius (DAT_005c7500, DAT_005d8f10, DAT_0067dc9c,
    // DAT_0067dc70). An unordered or "radius below distance" compare is a miss.
    bool IsCursorOverEdgeArrow(Vector const& arrowPos, float scale)
    {
        float screenX = 0.0f;
        float screenY = 0.0f;
        float screenZ = 0.0f;
        Vector point = arrowPos;
        if ((AsCamera(Win3DGetCamera())->Project(&screenX, &screenY, &screenZ, &point) & 0xff) == 0)
            return false;
        int cursorX = 0;
        int cursorY = 0;
        int cursorZ = 0;
        GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);
        float const screenZCopy = screenZ;
        float const deltaX = (float)((double)screenX - cursorX);
        double const deltaY = (double)screenY - cursorY;
        double const deltaZ = (double)screenZ - (double)screenZCopy;
        double const cursorDistance =
            std::sqrt(deltaZ * deltaZ + deltaY * deltaY +
                      (double)deltaX * (double)deltaX);
        CSpaceCamera const* const ui = Win3DGetCamera();
        double const pickRadius = (double)(-1.0f) / (double)(-1.3f) *
                                  (double)scale / (double)ui->GetStoredZNear() *
                                  (double)ui->GetStoredZNear() * (double)ui->GetXScale();
        return pickRadius >= cursorDistance;
    }

    // One bar of the off-screen target (inlined four times): four vertices Left/Bottom, Right/Bottom, Right/Top, Left/Top at y = 0, Right being
    // Fraction * Width + Left for a fill (bFill), else Left + Width (Fraction not read).
    void EmitBarQuad(HUDMeshRect const& rect, float fraction, bool fill)
    {
        float right;
        if (fill)
            right = (float)((double)fraction * (double)rect.width +
                                       (double)rect.left);
        else
            right = (float)((double)rect.left +
                                       (double)rect.width);
        Win3DVertex3f(rect.left, 0.0f, rect.bottom);   // FUN_00421cc0
        Win3DVertex3f(right, 0.0f, rect.bottom);
        Win3DVertex3f(right, 0.0f, rect.top);
        Win3DVertex3f(rect.left, 0.0f, rect.top);
    }

    // A palette colour at three quarters (each byte * 3 / 4 as a signed division), through
    // FUN_00421a70.
    void SetDimmedPaletteColor(unsigned long argb)
    {
        unsigned char const* const bytes = reinterpret_cast<unsigned char const*>(&argb);
        Win3DColor3Ub((unsigned char)(((int)bytes[0] * 3) / 4),
                      (unsigned char)(((int)bytes[1] * 3) / 4),
                      (unsigned char)(((int)bytes[2] * 3) / 4));
    }

    Vector EdgeArrowPoint(Vector const& local)
    {
        // The arrow point at depth -1.3 (DAT_005d8f10), as FUN_004f0620 but at 0.89 of the side edge
        // (DAT_005d9664) or 0.855 of the top / bottom (DAT_005d9660).
        CSpaceCamera const* const ui = Win3DGetCamera();
        double const absX = std::fabs((double)local.x);
        double const absYAspect =
            std::fabs((double)local.y) * (double)ui->GetStoredAspect();   // DAT_0067dc98
        Vector arrowPos;
        arrowPos.z = -1.3f;
        if (absYAspect < absX)
        {
            double edge = std::tan((double)ui->GetStoredHalfFovXDeg() *
                                   (double)0.0174533f) *   // DAT_0067dc90, DAT_005c77f4
                          (double)(-(-1.3f)) * (double)0.89f;
            // Port-only Hor+: +0x98 is the 4:3 angle; the screen edge is the widened one.
            edge *= SpaceCameraHorPlusScale(ui);
            if (!(local.x > 0.0f))
                edge = -edge;
            arrowPos.y = (float)(
                ((double)local.y / (double)local.x) * edge);
            arrowPos.x = (float)edge;
        }
        else
        {
            double edge = std::tan((double)ui->GetStoredFovYDeg() *
                                   (double)0.0174533f) *   // DAT_0067dc94
                          (double)(-(-1.3f)) * (double)0.855f;
            if (!(local.y > 0.0f))
                edge = -edge;
            arrowPos.y = (float)edge;
            arrowPos.x = (float)(
                (double)arrowPos.y /
                ((double)local.y / (double)local.x));
        }
        return arrowPos;
    }
} // namespace

void CHUDTargetableObjects::DrawOffScreenContact(IObjRW* object, HUDContactRecord const* record,
                                                bool isTarget)
{
    // FUN_004f0900. A ship-typed record (0x7f0000) needs a ship CObject whose vibe has an
    // affiliation.
    unsigned affiliation = 0;
    if ((record->typeFlags & OBJ_SHIP_MASK) != 0)
    {
        CObject const* const shipObject = object->Cobject();
        if (shipObject == nullptr)
            return;
        if (!IsObjectClass(shipObject, CObject::CLASS_SHIP))
            return;
        int const vibe = (int)static_cast<CEqObj const*>(shipObject)->GetVibe();
        if (Reputation::Vibe::GetAffiliation(vibe, affiliation, false) != 0)
            return;
    }

    // The type bits the arrow depends on.
    unsigned const typeFlags = record->typeFlags;
    bool const loot = ((typeFlags >> 28) & 1) != 0;       // 0x10000000
    bool const dockingRing = ((typeFlags >> 5) & 1) != 0; // 0x20
    bool const jumpGate = ((typeFlags >> 6) & 1) != 0;   // 0x40
    bool const playerShip = record->playerShip != 0;
    bool const planet = ((typeFlags >> 1) & 1) != 0;      // 0x2
    bool const watched = HUDCommIsWatchedObjectID(object->GetID());   // FUN_004cc880
    bool const hat = record->watchListed != 0 || record->isBestPath != 0;
    bool waypoint = ((typeFlags >> 9) & 1) != 0;          // 0x200

    // The contact's attitude towards the player, 0 without one.
    float attitude = 0.0f;
    if (GetPlayerObjRW() != nullptr)
        object->GetAttitudeTowards(attitude, GetPlayerObjRW());

    if (!isTarget)
    {
        // Without the hat or a player ship, only a hostile (attitude <= -0.6, DAT_005d8ed8; NaN
        // leaves) is shown.
        if (!hat && !playerShip && !(attitude <= -0.6f))
            return;
        // Planets, docking rings, jump gates and waypoint records never.
        if (planet || dockingRing || jumpGate || record->isBestPath != 0 ||
            record->isWaypoint != 0)
        {
            return;
        }
    }
    else
    {
        // The target counts as a waypoint when the HUD waypoint points at it; its select pulse
        // restarts.
        if (HUDIsWaypointObjectID(object->GetID()))
            waypoint = true;
        m_SelectPulse = 0.0f;
    }

    // The alpha. A non-target fades from 500 (loot, DAT_005d9668) or 1500 (DAT_005d8d08) out by
    // 0.001 per unit (DAT_005c75f8; NaN keeps 1); clamped to [0, 1], times 255 truncated.
    double fade = 1.0;
    if (!isTarget)
    {
        float const start = loot ? 500.0f : 1500.0f;
        if (record->distance > start)
            fade = 1.0 - ((double)record->distance - (double)start) * 0.001;
    }
    if (fade < 0.0)
        fade = 0.0;
    if (fade > 1.0)
        fade = 1.0;
    int const alpha = (int)(fade * (double)255.0f);
    unsigned char const backgroundRGBA[4] = {0x0c, 0x3e, 0x7a,
                                             (unsigned char)alpha};

    // FUN_0054baf0's result is not used.
    Win3DEnable(WIN3D_BLEND);                                         // FUN_00421dd0
    Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);   // FUN_004220c0
    CEngineLight::ClearRegisteredList();                                 // FUN_004101e0
    GetPlayerObjRW();

    // Violet for a waypoint, else the marker colour; the HUD_Comm speaker amber over either; the
    // alpha byte replaced.
    unsigned long color;
    if (waypoint)
    {
        color = g_NNPaletteViolet;
    }
    else
    {
        unsigned long marker = 0;
        color = *HUDTargetMarkerColor(&marker, object);
    }
    if (watched)
        color = g_NNPaletteAmber;
    reinterpret_cast<unsigned char*>(&color)[3] = (unsigned char)alpha;
    unsigned char const* const colorRGBA = reinterpret_cast<unsigned char const*>(&color);

    // The contact's centre in the listener camera's frame (its orientation read as a transform)
    // through DAT_00674b6c's InverseTransform.
    ICamera* const listener = GetClientSoundListenerObject();
    Vector const center = object->GetCenterOfMass();
    const float* const frame = (const float*)listener->GetOrientation();
    if (g_HUDObjectsMath == nullptr)
        g_HUDObjectsMath = Acquire3DMathEngine();   // FUN_005b73e0
    Vector local;
    g_HUDObjectsMath->InverseTransform(local, *reinterpret_cast<Transform const*>(frame),
                                       center);

    // The arrow's orientation: the rotation of the transform whose position is the arrow point
    // below.
    Vector flat;
    flat.x = local.x;
    flat.y = local.y;
    flat.z = 0.0f;
    Vector spin;
    spin = {0.0f, 0.0f, 180.0f};
    Matrix const rotation = RotateMatrix(spin);
    Matrix const look = LookMatrix(flat);
    if (g_HUDObjectsMath == nullptr)
        g_HUDObjectsMath = Acquire3DMathEngine();
    Transform arrowXform;
    g_HUDObjectsMath->MulMatrix(arrowXform.rotation, look,
                                rotation);

    Vector const arrowPos = EdgeArrowPoint(local);
    arrowXform.translation = arrowPos;

    // The arrow's roll -- 0 for a waypoint, else FUN_0053eb10 of the orientation's third column
    // (rows 0 and 1). Every tile below except the waypoint pair turns by roll + pi - pi/4
    // (DAT_005c8a5c float, DAT_005d9658 double).
    float roll = 0.0f;
    if (!waypoint)
        roll = HUDVectorAngle(arrowXform.rotation.e[0][2], arrowXform.rotation.e[1][2]);
    float const angle = (float)((double)roll +
                                           (double)3.14159265f -
                                           (double)0.7853982f);
    float const* const point = &arrowPos.x;

    // A non-target's arrow at 0.05, mode 0: the background then the arrow in Color -- loot tiles
    // for loot (then the player tiles for a player ship), the player tiles for a player ship,
    // else (and not a waypoint) the NS tiles.
    if (!isTarget)
    {
        bool playerTiles = false;
        if (loot)
        {
            if (m_LootArrowTile != nullptr && m_LootArrowBackground != nullptr)
            {
                NNMontageDrawTileAt(m_LootArrowBackground, point, backgroundRGBA, 0.05f, MONTAGE_MIRROR_NONE, angle);
                NNMontageDrawTileAt(m_LootArrowTile, point, colorRGBA, 0.05f, MONTAGE_MIRROR_NONE, angle);
            }
            playerTiles = playerShip;
        }
        else if (waypoint)
        {
            playerTiles = playerShip;
        }
        else if (playerShip)
        {
            playerTiles = true;
        }
        else if (m_NSTargetArrow != nullptr && m_NSArrowBackground != nullptr)
        {
            NNMontageDrawTileAt(m_NSArrowBackground, point, backgroundRGBA, 0.05f, MONTAGE_MIRROR_NONE, angle);
            NNMontageDrawTileAt(m_NSTargetArrow, point, colorRGBA, 0.05f, MONTAGE_MIRROR_NONE, angle);
        }
        if (playerTiles && m_PlayerArrow != nullptr && m_PlayerArrowBackground != nullptr)
        {
            NNMontageDrawTileAt(m_PlayerArrowBackground, point, backgroundRGBA, 0.05f, MONTAGE_MIRROR_NONE, angle);
            NNMontageDrawTileAt(m_PlayerArrow, point, colorRGBA, 0.05f, MONTAGE_MIRROR_NONE, angle);
        }
    }

    if (waypoint)
    {
        // The waypoint pair, unturned, at 0.1 for the target or 0.05; the cursor over it
        // (DAT_005d9650) makes the record the hover pick. The target stops here.
        if (m_WaypointArrow != nullptr && m_WaypointArrowBackground != nullptr)
        {
            float const size = isTarget ? 0.1f : 0.05f;
            NNMontageDrawTileAt(m_WaypointArrowBackground, point, backgroundRGBA, size, MONTAGE_MIRROR_NONE, 0.0f);
            NNMontageDrawTileAt(m_WaypointArrow, point, colorRGBA, size, MONTAGE_MIRROR_NONE, 0.0f);
            if (IsCursorOverEdgeArrow(arrowPos, 0.02733f))
            {
                g_HUDHoverRecord = record;
                g_HUDPickOverrideID = 0;
            }
        }
        if (isTarget)
            return;
    }
    else if (isTarget)
    {
        // With all four target tiles, the hat when watch-listed or best path, then the
        // background and the arrow at 0.1 -- the player arrow twice for a player ship, else the
        // target arrow and its outline.
        if (m_CurrentTargetArrow != nullptr && m_CurrentTargetArrowOutline != nullptr &&
            m_PlayerArrow != nullptr && m_CurrentTargetArrowHat != nullptr)
        {
            if (hat)
            {
                unsigned long hatColor = color;
                reinterpret_cast<unsigned char*>(&hatColor)[3] = (unsigned char)alpha;
                NNMontageDrawTileAt(m_CurrentTargetArrowHat, point,
                                    reinterpret_cast<unsigned char const*>(&hatColor), 0.1f, MONTAGE_MIRROR_NONE,
                                    angle);
            }
            ButtonMontageTile const* second;
            if (playerShip)
            {
                NNMontageDrawTileAt(m_PlayerArrow, point, backgroundRGBA, 0.1f, MONTAGE_MIRROR_NONE, angle);
                second = m_PlayerArrow;
            }
            else
            {
                NNMontageDrawTileAt(m_CurrentTargetArrow, point, backgroundRGBA, 0.1f, MONTAGE_MIRROR_NONE, angle);
                second = m_CurrentTargetArrowOutline;
            }
            NNMontageDrawTileAt(second, point, colorRGBA, 0.1f, MONTAGE_MIRROR_NONE, angle);
        }

        DrawOffScreenTargetBars(object, arrowXform);
        return;
    }
    else if (hat && m_NSTargetHat != nullptr)
    {
        // A watch-listed / best-path non-target's hat at 0.05.
        unsigned long hatColor = color;
        reinterpret_cast<unsigned char*>(&hatColor)[3] = (unsigned char)alpha;
        NNMontageDrawTileAt(m_NSTargetHat, point, reinterpret_cast<unsigned char const*>(&hatColor),
                            0.05f, MONTAGE_MIRROR_NONE, angle);
    }

    // The cursor over the arrow (DAT_005d011c) makes the object the forced pick and clears the
    // hover record.
    if (IsCursorOverEdgeArrow(arrowPos, 0.03f))
    {
        g_HUDPickOverrideID = record->objectID;
        g_HUDHoverRecord = nullptr;
    }
}

void CHUDTargetableObjects::DrawOffScreenTargetBars(IObjRW* object, Transform const& arrowXform)
{
    // The health bars, under the same rule as DrawOnScreenTarget's.
    CObject const* const barObject = object->Cobject();
    bool healthBar = false;
    if (barObject != nullptr && IsObjectClass(barObject, CObject::CLASS_SIMPLE))
    {
        unsigned const classValue = (unsigned)barObject->GetObjectClass();
        bool indestructible = false;
        if ((classValue & CObject::CLASS_SOLAR) == CObject::CLASS_SOLAR && barObject->GetArchetype() != nullptr &&
            !static_cast<Archetype::CSolarArchetype const*>(barObject->GetArchetype())->m_Destructible)
        {
            indestructible = true;
        }
        if (!indestructible &&
            (static_cast<CSimple const*>(barObject)->GetType() & (OBJ_MOON | OBJ_PLANET)) == 0)
        {
            healthBar = true;
        }
    }

    // Relative health; for a CEqObj the shield (FUN_004d4b50), its fraction only above a
    // positive maximum (ordered).
    bool shieldActive = false;
    CObject const* healthObject = object->Cobject();
    if (healthObject != nullptr && !IsObjectClass(healthObject, CObject::CLASS_SIMPLE))
        healthObject = nullptr;
    float health = 0.0f;
    float shieldFraction = 0.0f;
    if (healthObject != nullptr)
    {
        health = static_cast<CSimple const*>(healthObject)->GetRelativeHealth();
        if (IsObjectClass(healthObject, CObject::CLASS_EQ_OBJ))
        {
            float shieldMax = 0.0f;
            float shieldCur = 0.0f;
            HUDSampleShieldHitPoints(
                const_cast<CEqObj*>(static_cast<CEqObj const*>(healthObject)), &shieldMax,
                &shieldCur, &shieldActive);
            if (shieldMax > 0.0f)
                shieldFraction = (float)((double)shieldCur /
                                                    (double)shieldMax);
        }
    }

    // The arrow transform times the Win3D camera's (DAT_0067dbfc) as the model-view
    // (FUN_00422690), quads in black.
    if (g_HUDObjectsMath == nullptr)
        g_HUDObjectsMath = Acquire3DMathEngine();
    Transform barXform;
    g_HUDObjectsMath->MulTransform(
        barXform, arrowXform,
        Win3DGetCamera()->GetWorldXform());
    Win3DBindModelview(nullptr, &barXform);
    Win3DBegin(WIN3D_QUADS);   // FUN_00421670
    Win3DColor3Ub(0, 0, 0);    // FUN_00421a70

    // The black backs of both bars.
    if (healthBar)
        EmitBarQuad(m_HealthBarRect, 0.0f, false);
    if (shieldActive)
        EmitBarQuad(m_ShieldBarRect, 0.0f, false);

    // The fills -- health in red, shield in blue -- each only above 0 (ordered).
    if (healthBar && health > 0.0f)
    {
        unsigned char const* const red =
            reinterpret_cast<unsigned char const*>(&g_NNPaletteRed);
        Win3DColor3Ub(red[0], red[1], red[2]);
        EmitBarQuad(m_HealthBarRect, health, true);
    }
    if (shieldActive && shieldFraction > 0.0f)
    {
        unsigned char const* const blue =
            reinterpret_cast<unsigned char const*>(&g_NNPaletteBlue);
        Win3DColor3Ub(blue[0], blue[1], blue[2]);
        EmitBarQuad(m_ShieldBarRect, shieldFraction, true);
    }
    Win3DEnd();   // FUN_00421690

    // Each bar's frame as a line loop in its colour at 3/4.
    if (healthBar)
    {
        Win3DBegin(WIN3D_LINE_LOOP);
        SetDimmedPaletteColor(g_NNPaletteRed);
        EmitBarQuad(m_HealthBarRect, 0.0f, false);
        Win3DEnd();
    }
    if (!shieldActive)
        return;

    Win3DBegin(WIN3D_LINE_LOOP);
    SetDimmedPaletteColor(g_NNPaletteBlue);
    EmitBarQuad(m_ShieldBarRect, 0.0f, false);
    Win3DEnd();
}
