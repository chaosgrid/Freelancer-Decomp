// CGameCamera and CHUDCamera: the two intermediate camera classes between the base camera and
// the concrete in-flight cameras.
//
// The header lists every slot with its retail address.
//
// Retail: freelancer.exe, Gamecam.cpp.

#include "Space/Cameras/space_camera_game.h"

#include "Core/player_state.h" // Get/SetPlayerVisitFlagsRetail, GetPlayerStarSystemIDRetail
#include "Space/Effects/cli_launcher.h"  // CliEquipFirePacket, CClientEquippedObj::ShipHandleEquipUpdate (FUN_00544d70)
#include "Space/client_gameobj.h"     // CClientGameobj::m_ManagerKind (+0x1c)
#include "Space/client_objdb.h"       // GetClientObjDB, ClientObjDB_GetKindHead (FUN_00540fc0)
#include "common_misc.h"        // Geometry::Sphere
#include "common_reputation.h"  // Reputation::Vibe::GetAffiliation
#include "common_universe.h"    // Universe::get_system, ISpatialPartition, SpatialFill
#include "Space/cockpit_load.h"       // SetCockpitResourceStringLoading (FUN_004c7290)
#include "common_cequip.h"      // CEGun, CEquipTraverser
#include "common_cobject.h"     // CEqObj
#include "common_iface.h"       // IObjRW
#include "Core/game_options.h"
#include "Core/globals.h"            // GetClientFrameTimeCapped (FUN_0042d680)
#include "Interface/event_handler.h"
#include "Space/HUD/hud_element_list.h"
#include "Space/HUD/hud_target.h"         // HUDIsMousePickBlocked (FUN_0045a740)
#include "Space/HUD/hud_targetable_objects.h" // g_HUDTargetableObjects (DAT_00674b70), FUN_004f1da0
#include "Common/mouse.h"      // MouseIsArrowCursor (FUN_0041ddb0)
#include "Common/Audio/sound_config.h" // EClientAudioMode
#include "Space/Effects/jump_effect.h"        // JumpShipEffect::ShakeAmplitude (FUN_00503e20)
#include "Interface/keymap.h" // (Un)RegisterAcceleratorGroup, KeyMapIsCommandHeld (FUN_005784a0)
#include "NeuroNet/nn_modal.h"          // g_NNScreenUp (DAT_0067dcc8)
#include "Space/player_behavior.h"    // ToggleMouseFlightLock, SetPlayerBehaviorDirectionGated
#include "Space/player_spawn.h"       // GetPlayerConnectionID (DAT_00673344)
#include "Space/space_letterbox.h"
#include "Space/space_scene_obj_draw.h" // SpaceCameraRenderSlot78 (FUN_0051b250)
#include "Interface/win3d_immediate.h"    // Win3DSetViewport (FUN_00422610), Win3DSetPipelineClearColor
#include "Interface/win3d.h"          // Win3DBroadcast (FUN_0059df40)
#include "Interface/win3d_render.h"       // Win3DApplyCamera (FUN_00422950)

#include <cstddef>
#include <math.h>
#include <new>
#include <string.h>
#include <windows.h>            // GetKeyState

#ifdef _MSC_VER
#include <stdlib.h>          // _stricmp
#else
#define _stricmp strcasecmp
#endif

const float GAME_CAMERA_DEFAULT_HALF_FOV_X_DEG = 35.0f;   // the literal 0x420c0000

namespace
{
    // Retail keeps the object as its Watchable subobject, which sits 8 bytes into IObjRW.
    const int WATCHABLE_OFFSET = 8;

    // .rdata 0x005dbfe8, the source path FUN_0051b4b0 / FUN_0051b500 hand FUN_00422610.
    const char g_GamecamCpp[] = "E:\\FL\\Scratch\\Source\\Client\\space\\Gamecam.cpp";

    // The six keyboard steering halves FUN_0051d7f0 writes (1.0 / -1.0 while the key is down,
    // 0.0 otherwise) and FUN_0051d070 sums into one steering vector.
    float g_HUDKeySteerPosX = 0.0f; // DAT_00675278, event 0x2a
    float g_HUDKeySteerNegX = 0.0f; // DAT_0067526c, event 0x2b
    float g_HUDKeySteerPosY = 0.0f; // DAT_0067527c, event 0x2c
    float g_HUDKeySteerNegY = 0.0f; // DAT_00675270, event 0x2d
    float g_HUDKeySteerPosZ = 0.0f; // DAT_00675280, event 0x2e
    float g_HUDKeySteerNegZ = 0.0f; // DAT_00675274, event 0x2f
    // Event 0xc7: the fire key's down state (DAT_0067529c) and the "just changed" latch
    // FUN_0051d070 consumes (DAT_006752a0).
    unsigned char g_HUDFireHeld = 0;
    int g_HUDFireChanged = 0;

    // FUN_0051d070's keyboard-steering ramp (DAT_006752a4): grows by g_HUDSteerRampRate per second
    // while a steering key is held, capped at 1, dropped to 0 when the keys change or let go.
    float g_HUDSteerRamp = 0.0f;
    // .data (not .rdata) 0x00613740 / 0x00613744, both 2.0f and each read only by FUN_0051d070:
    // the ramp rate per second and the exponent of the shift-steer falloff.
    float g_HUDSteerRampRate = 2.0f;
    float g_HUDShiftSteerExponent = 2.0f;

    // DAT_00675294: the cockpit shake amplitude (radians) FUN_0051db00 decays and raises and
    // FUN_0051dbd0 jitters the view with. DAT_0061373c (.data, read only there) is the decay per
    // update.
    float g_CameraShakeAmount = 0.0f;
    float g_CameraShakeDecay = 0.001f;
}

void CGameCamera::Construct()
{
    // FUN_0051b2f0, in retail's order.
    CSpaceCamera::Construct();

    // Retail installs vtable 0x005dbf5c here; a derived ctor overwrites it immediately after.

    m_FieldF0 = 0;                        // +0xf0
    m_FieldEC = 0;                        // +0xec

    // Retail re-tests the watcher it has just zeroed; it is never non-null.
    if (m_Watched.Target() != nullptr)
        m_Watched.Set(nullptr);

    m_Flags = (unsigned char)(m_Flags & ~(GAME_CAMERA_CLEAR_COLOUR | GAME_CAMERA_CLEAR_DEPTH));

    m_FlagF4 = 0;
    m_FlagF5 = 0;
    m_FlagF6 = 0;

    // The resting half-FOV is cached BEFORE it is applied, through the base's non-virtual
    // setter rather than the vtable.
    m_BaseHalfFovXDeg = GAME_CAMERA_DEFAULT_HALF_FOV_X_DEG;
    CSpaceCamera::SetHalfFovX(GAME_CAMERA_DEFAULT_HALF_FOV_X_DEG);

    // Retail clears the two vectors downwards, +0xe4 first.
    for (int i = 0; i < 3; ++i)
    {
        m_Velocity[i] = 0.0f;
        m_LastPosition[i] = 0.0f;
    }

    // +0xcc, the m_ClearColor bytes and +0xf7 are left as they are, as in retail.
}

void CHUDCamera::Construct()
{
    // FUN_0051ca80.
    CGameCamera::Construct();

    // The secondary base's abstract table (0x005cbed8, one _purecall thunk) is installed first
    // and replaced below; it is never callable.
    m_FlagFC = 0;        // +0xfc
    m_FlagFE = 1;        // +0xfe
    // +0xfd and +0xff are not written here (the m_FirstPerson ctor clears +0xfd itself); every
    // HUDCamera lives in g_SpaceApp's zeroed static storage.

    // Retail then swaps the primary vptr to 0x005dc08c (HUDCamera) and the face's to
    // 0x005dc084.
}

const char* GameCameraGetName()
{
    return "GameCamera";     // 0x0051b3b0 -> .rdata 0x005dbfdc
}

const char* HUDCameraGetName()
{
    return "HUDCamera";      // 0x0051cac0 -> .rdata 0x005dc10c
}

void CGameCamera::Update(float deltaSeconds)
{
    // FUN_0051b650 (slot 0x6c). The position comes through the camera's own slot 0x0c.
    CSpaceCamera* const space = SpaceCameraOf(this);
    const Vector* const position =
        space->GetPosition();

    // Only an exact zero dt skips (a NaN does not). The reciprocal is taken once.
    if (!(deltaSeconds == 0.0f))
    {
        const float diffZ = position->z - m_LastPosition[2];
        const float diffX = position->x - m_LastPosition[0];
        const float diffY = position->y - m_LastPosition[1];
        const float invDt = 1.0f / deltaSeconds;
        m_Velocity[0] = invDt * diffX;
        m_Velocity[1] = invDt * diffY;
        m_Velocity[2] = invDt * diffZ;
    }

    m_LastPosition[0] = position->x;
    m_LastPosition[1] = position->y;
    m_LastPosition[2] = position->z;
}

void CGameCamera::BeginFrame()
{
    // FUN_0051b4b0. The letterbox advances and, when it moved, re-cuts this camera's viewport.
    CSpaceCamera* const space = SpaceCameraOf(this);
    const float deltaSeconds = (float)GetClientFrameTimeCapped();
    UpdateLetterbox(space, deltaSeconds);

    if ((m_Flags & (GAME_CAMERA_CLEAR_COLOUR | GAME_CAMERA_CLEAR_DEPTH)) != 0)
        Clear();

    Win3DSetViewport(AsCamera(space), g_GamecamCpp, 0x85);
    Win3DApplyCamera(AsCamera(space));
}

void CGameCamera::Clear()
{
    // FUN_0051b500.
    unsigned clearBits = 0;
    bool barsBlackened = false;
    float red = 0.0f;
    float green = 0.0f;
    float blue = 0.0f;

    if ((m_Flags & GAME_CAMERA_CLEAR_COLOUR) != 0)
    {
        // The colour bytes scaled by 1/255 (double 0x005c89c8).
        red = (float)(m_ClearColor[0] * (1.0 / 255.0));
        green = (float)(m_ClearColor[1] * (1.0 / 255.0));
        blue = (float)(m_ClearColor[2] * (1.0 / 255.0));

        // With the letterbox showing and any colour byte non-zero, the whole surface is cleared
        // black first and the colour goes into the camera's own viewport afterwards.
        if (IsLetterboxVisible() &&
            (m_ClearColor[0] != 0 || m_ClearColor[1] != 0 || m_ClearColor[2] != 0))
        {
            barsBlackened = true;
            Win3DSetPipelineClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        }
        else
        {
            Win3DSetPipelineClearColor(red, green, blue, 1.0f);
        }
        clearBits = WIN3D_CLEAR_COLOUR;
    }

    if ((m_Flags & GAME_CAMERA_CLEAR_DEPTH) != 0)
        clearBits = clearBits | WIN3D_CLEAR_DEPTH;

    if (clearBits == 0)
        return;

    // The whole surface first.
    Win3DSetViewport(nullptr, g_GamecamCpp, 0xb7);
    ClearWin3DBuffers(clearBits);

    // After a black full-surface clear, the camera's own viewport gets the real colour.
    if ((m_Flags & GAME_CAMERA_CLEAR_COLOUR) != 0 && barsBlackened)
    {
        Win3DSetViewport(AsCamera(SpaceCameraOf(this)), g_GamecamCpp, 0xc0);
        Win3DSetPipelineClearColor(red, green, blue, 1.0f);
        ClearWin3DBuffers(WIN3D_CLEAR_COLOUR);
    }
}

void CGameCamera::GetVelocity(Vector* outVelocity)
{
    // 0x0051b700. Replaces the base's zero-vector stub LAB_0040f5d0, so a camera bound to a
    // moving ship reports a velocity while a free camera reports standing still.
    *outVelocity = {m_Velocity[0], m_Velocity[1], m_Velocity[2]};
}

bool CHUDCamera::IsFinished()
{
    // 0x005172f0. Both a null watcher and one holding exactly 8 (an IObjRW at address 0)
    // report "empty".
    const unsigned char* const raw =
        reinterpret_cast<const unsigned char*>(m_Watched.Target());
    if (raw == nullptr)
        return true;
    return (raw - WATCHABLE_OFFSET) == nullptr;
}

IObjRW* GameCameraGetTarget(const CGameCamera* cam)
{
    if (cam->m_Watched.Target() == nullptr)
        return nullptr;
    return reinterpret_cast<IObjRW*>(const_cast<unsigned char*>(
        reinterpret_cast<const unsigned char*>(cam->m_Watched.Target())) - WATCHABLE_OFFSET);
}

CEqObj* GameCameraShipOf(IObjRW* object)
{
    // The CBase sub-object (+0x0c; null stays null), then its CObject (+0x10).
    CBase* const base = static_cast<IObjInspectImpl*>(object);
    if (base == nullptr)
        return nullptr;
    CEqObj* const eqObj = static_cast<CEqObj*>(base->m_Object);
    if (eqObj == nullptr || !IsObjectClass(eqObj, CObject::CLASS_SHIP))
        return nullptr;
    return eqObj;
}

CEqObj* GameCameraWatchedShip(const CGameCamera* cam)
{
    return GameCameraShipOf(GameCameraGetTarget(cam));
}

bool CGameCamera::Activate(int const* viewRect4)
{
    // FUN_0051b450.
    const bool applied = CSpaceCamera::SetViewport(viewRect4);

    // Guarded on that result (always true, see the header). Slot 0x5c is VIRTUAL: a HUDCamera
    // lands in FUN_0051cb90, which also hands the rectangle to every HUD element.
    if (applied)
        ApplyViewport(viewRect4);

    return applied;
}

void CGameCamera::ApplyViewport(int const* viewRect4)
{
    // FUN_0051b490: the viewport setter with the dead flag zero, then the letterbox forgets which
    // camera it last drew on -- this reset has just wiped the bars out of that viewport.
    CSpaceCamera::SetViewportEx(viewRect4, 0);
    ForgetLetterboxCamera();
}

void CHUDCamera::Attach(IObjRW* object)
{
    // FUN_0051cbb0. GameCamera's watcher swap, inlined.
    BaseWatcher& watched = this->m_Watched;
    CWatchable const* const target =
        (object != nullptr) ? static_cast<CWatchable const*>(object) : nullptr;
    if (target != watched.Target())
        watched.Set(target);

    // The HUD is retargeted to the IObjRW when it is a client ship (m_ManagerKind == ClientGameobjKind::Ship), otherwise
    // null. `watched - 8 == 0` also reads as null.
    IObjRW* hudTarget = nullptr;
    const unsigned char* const held = reinterpret_cast<const unsigned char*>(watched.Target());
    if (held != nullptr)
    {
        IObjRW* const object8 =
            reinterpret_cast<IObjRW*>(const_cast<unsigned char*>(held - WATCHABLE_OFFSET));
        if (object8 != nullptr && static_cast<CClientGameobj*>(object8)->m_ManagerKind == ClientGameobjKind::SHIP)
            hudTarget = object8;
    }
    HUDElementListSetTarget(hudTarget);
}

void CHUDCamera::ApplyViewport(int const* viewRect4)
{
    // FUN_0051cb90.
    CGameCamera::ApplyViewport(viewRect4);
    HUDElementListSetViewport(viewRect4);
}

int HUDCameraCommand70(SpaceCommand* command)
{
    // FUN_0051da40 (and LAB_0051ad20, which tail-jumps here). While a NeuroNet window holds the
    // screen nothing is offered to the HUD; otherwise 1 when some element's Slot7 took it.
    if (!g_NNScreenUp && HUDElementListAnySlot7(command))
        return 1;
    return 0;
}

int HUDCameraCommand74(SpaceCommand* command)
{
    // LAB_0051da70: the same gate, then Slot8.
    if (g_NNScreenUp)
        return 0;
    return HUDElementListAnySlot8(command) ? 1 : 0;
}

bool CHUDCamera::Activate(int const* viewRect4)
{
    // FUN_0051cad0.
    SetCockpitResourceStringLoading(true);
    RegisterAcceleratorGroup("IDR_COCKPIT");

    // The nine ids in this order, each registered on the face at +0xf8.
    static const unsigned COCKPIT_EVENTS[9] = {USER_RADIO, USER_X_ROTATE, USER_X_UNROTATE, USER_Y_ROTATE, USER_Y_UNROTATE,
                                               USER_Z_ROTATE, USER_Z_UNROTATE, USER_FIRE_WEAPONS, USER_TURN_SHIP};
    CHUDCmdHandler* const face = AsHUDCmdHandler();
    for (unsigned index = 0; index < 9; ++index)
        face->RegisterEvent(COCKPIT_EVENTS[index]);

    return CGameCamera::Activate(viewRect4);
}

void CHUDCamera::Deactivate()
{
    // FUN_0051cb70. Retail tail-jumps the empty IDPMsgHandler::OnDisconnect.
    UnregisterAcceleratorGroup("IDR_COCKPIT");
    SetCockpitResourceStringLoading(false);
}

void CHUDCamera::DerivedDeactivate()
{
    // FUN_0051b0b0: every command registration of the face at +0xf8 goes, then FUN_0051cb70.
    UnregisterAllEvents();
    CHUDCamera::Deactivate();
}

void CHUDCamera::DrawScene(unsigned layerFlags, unsigned param2)
{
    // FUN_0051daa0. A watched object (and not the degenerate 8).
    const unsigned char* const held =
        reinterpret_cast<const unsigned char*>(m_Watched.Target());
    if (held == nullptr || held - WATCHABLE_OFFSET == nullptr)
        return;

    if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0)
        return;
    if (GetGameOption(GAME_OPT_HUD) == 0)
        return;

    CSpaceCamera* const space = SpaceCameraOf(this);
    Win3DApplyCamera(AsCamera(space));
    const float deltaSeconds = (float)GetClientFrameTimeCapped();
    HUDElementListRender(space, deltaSeconds);
}

bool CHUDCamera::OnEvent(unsigned msgID)
{
    // FUN_0051d7f0 (slot 0 of the Event::Handler face).
    if (HUDIsMousePickBlocked())
        return false;

    // A zeroed 0x28-byte stack record, byte +0x26 = 1. Only event 0x5c stores its id into
    // +0x00, which is what the send test below reads.
    CliEquipFirePacket record;
    memset(&record, 0, sizeof(record));
    record.Pad24[2] = 1;

    switch (msgID)
    {
    case USER_RADIO:
        record.op = (int)msgID;
        break;
    case USER_X_ROTATE:
        g_HUDKeySteerPosX = (HUDCommandRecord()->keyDown != 0) ? 1.0f : 0.0f;
        break;
    case USER_X_UNROTATE:
        g_HUDKeySteerNegX = (HUDCommandRecord()->keyDown != 0) ? -1.0f : 0.0f;
        break;
    case USER_Y_ROTATE:
        g_HUDKeySteerPosY = (HUDCommandRecord()->keyDown != 0) ? 1.0f : 0.0f;
        break;
    case USER_Y_UNROTATE:
        g_HUDKeySteerNegY = (HUDCommandRecord()->keyDown != 0) ? -1.0f : 0.0f;
        break;
    case USER_Z_ROTATE:
        g_HUDKeySteerPosZ = (HUDCommandRecord()->keyDown != 0) ? 1.0f : 0.0f;
        break;
    case USER_Z_UNROTATE:
        g_HUDKeySteerNegZ = (HUDCommandRecord()->keyDown != 0) ? -1.0f : 0.0f;
        break;
    case USER_FIRE_WEAPONS:
        // Ignored while the arrow cursor is up.
        if (!MouseIsArrowCursor())
        {
            g_HUDFireHeld = (HUDCommandRecord()->keyDown != 0) ? 1 : 0;
            g_HUDFireChanged = 1;
        }
        break;
    case USER_TURN_SHIP:
        ToggleMouseFlightLock();
        break;
    default:
        return false;
    }

    // Nothing to send unless +0x00 was stored (event 0x5c only).
    if (record.op == 0)
        return false;

    // The watched client object when it is a ship (+0x1c == 1), else null -- which retail then
    // dereferences, as the port does.
    CClientGameobj* ship = nullptr;
    const unsigned char* const held =
        reinterpret_cast<const unsigned char*>(m_Watched.Target());
    if (held != nullptr)
    {
        CClientGameobj* const object = reinterpret_cast<CClientGameobj*>(
            const_cast<unsigned char*>(held - WATCHABLE_OFFSET));
        if (object != nullptr && object->m_ManagerKind == ClientGameobjKind::SHIP)
            ship = object;
    }

    // Retail calls the object's slot 0x1cc, which for a ship is FUN_00544d70 (vtable 0x005dfd6c,
    // built by FUN_00543380). No retail ABI: the port calls it directly, since the port's
    // client objects do not carry retail's slot numbering there.
    static_cast<CClientEquippedObj*>(ship)->ShipHandleEquipUpdate(&record);
    return true;
}

namespace
{
    // DAT_00675298 -- FUN_0051cc00's clock: frame time summed, one second taken off per scan.
    float g_HUDVisitScanClock = 0.0f;

    // .data 0x00612434 -- the radar range assumed when the player ship has no scanner (read
    // only; 0x451c4000).
    const float DEFAULT_RADAR_RANGE = 2500.0f;

    // FUN_0051cc00's constants: .rdata 0x005d8850 (solar radius factor), 0x005ca218 (the
    // smallest solar visit range), 0x005db0b4 (the range for a solar whose visit byte carries
    // 0x10), 0x469c4000 and 0x45ea6000 (the two query radii).
    const float SOLAR_VISIT_RADIUS_SCALE = 7.0f;
    const float SOLAR_VISIT_MIN_RANGE = 10000.0f;
    const float SOLAR_VISIT_FLAG10_RANGE = 7000.0f;
    const float SOLAR_QUERY_RADIUS = 20000.0f;
    const float ZONE_QUERY_RADIUS = 7500.0f;

    // FUN_0051cc00: once a second, marks nearby solars, zones and factions as visited.
    void HUDCameraScanVisits()
    {
        if (IsLetterboxVisible())
            return;

        // The unrounded sum is compared with 1.0f; only "below" leaves (a NaN scans). Then one
        // second comes off the stored float.
        const double clock = GetClientFrameTimeCapped() + g_HUDVisitScanClock;
        g_HUDVisitScanClock = (float)clock;
        if (clock < 1.0f)
            return;
        g_HUDVisitScanClock = (float)((double)g_HUDVisitScanClock - 1.0f);

        IObjRW* const player = GetPlayerObjRW();
        if (player == nullptr)
            return;

        const Vector playerPos = player->GetPosition();

        // Pass 1: the object DB's spatial bucket (mask 0xfdff, used unchecked), everything within
        // 20000 of the player.
        {
            ISpatialPartition* const bucket =
                GetClientObjDB()->GetBucket(OBJ_SOLAR_NO_WAYPOINT_MASK);
            Geometry::Sphere query;
            query.center = playerPos;
            query.radius = SOLAR_QUERY_RADIUS;
            SpatialQueryResult result;   // retail: 0x2008 bytes of its 0x4040 stack frame
            result.capacity = 0x800;
            result.count = 0;
            if (SpatialFill(bucket, &query, &result) != 0)
            {
                for (unsigned index = 0; index < result.count; ++index)
                {
                    // The entry's CObject when it is a solar (mask 0x303), else null -- and
                    // GetVisitValue is called either way.
                    CClientGameobj* const entry = static_cast<CClientGameobj*>(result.items[index]);
                    CObject const* const obj = entry->Cobject();
                    CSolar const* solar = nullptr;
                    if (obj != nullptr &&
                        IsObjectClass(obj, CObject::CLASS_SOLAR))
                        solar = static_cast<CSolar const*>(obj);
                    const unsigned char visit = solar->GetVisitValue();

                    // Already visited (bit 0) or never to be (bit 7).
                    if ((visit & 0x81) != 0)
                        continue;

                    // Each component rounded to float; |d| sums y*y + z*z first.
                    const float dx = (float)((double)solar->m_WorldPosition.x - playerPos.x);
                    const float dy = (float)((double)solar->m_WorldPosition.y - playerPos.y);
                    const float dz = (float)((double)solar->m_WorldPosition.z - playerPos.z);
                    double sumSq = (double)dy * dy + (double)dz * dz;
                    sumSq = sumSq + (double)dx * dx;
                    const float radius = solar->m_Radius;
                    const double gap = sqrt(sumSq) - radius;

                    // The visit range: radius * 7, at least 10000, and 7000 outright for bit 0x10.
                    double range = (double)radius * SOLAR_VISIT_RADIUS_SCALE;
                    if (range < SOLAR_VISIT_MIN_RANGE)
                        range = SOLAR_VISIT_MIN_RANGE;
                    if ((visit & 0x10) != 0)
                        range = SOLAR_VISIT_FLAG10_RANGE;

                    // Strictly inside: the object id marked with the visit byte | 1, server told.
                    if (gap < range)
                        SetPlayerVisitFlagsRetail(solar->m_ID,
                                                  (unsigned char)(visit | 0x01u), true);
                }
            }
        }

        // Pass 2: the current system's zone tree (system pointer unchecked), everything within
        // 7500.
        {
            Universe::ISystem const* const system =
                Universe::GetSystem(GetPlayerStarSystemIDRetail());
            ISpatialPartition* const zones = system->GetZoneTree();
            if (zones != nullptr)
            {
                Geometry::Sphere query;
                query.center = playerPos;
                query.radius = ZONE_QUERY_RADIUS;
                SpatialQueryResult result;
                result.capacity = 0x800;
                result.count = 0;
                if (SpatialFill(zones, &query, &result) != 0)
                {
                    for (unsigned index = 0; index < result.count; ++index)
                    {
                        // Unless bit 0 or 7 is set, a player inside the zone grown by 7500 marks
                        // it with the byte | 0x29.
                        Universe::IZone const* const zone =
                            static_cast<Universe::IZone const*>(result.items[index]);
                        const unsigned char visit = zone->GetVisit();
                        if ((visit & 0x81) != 0)
                            continue;
                        if (!zone->InZone(playerPos, ZONE_QUERY_RADIUS))
                            continue;
                        SetPlayerVisitFlagsRetail(zone->GetID(),
                                                  (unsigned char)(visit | 0x29u), true);
                    }
                }
            }
        }

        // Pass 3. The radar range: the player ship's first scanner (ship pointer unchecked) or
        // the .data default.
        CEqObj* const playerShip = GameCameraShipOf(player);
        float radarRange = DEFAULT_RADAR_RANGE;
        CEquip* const scanner = playerShip->m_EquipManager.FindFirst(EQUIP_TYPE_SCANNER);
        if (scanner != nullptr)
            radarRange = static_cast<CEScanner*>(scanner)->GetRadarRange();

        // Every ship Gameobj (m_ManagerKind 1).
        int kind = (int)ClientGameobjKind::SHIP;
        for (CClientGameobj* go = ClientObjDB_GetKindHead(&kind); go != nullptr; go = go->m_ListNext)
        {
            // Already counted (+0xa4), or the player.
            if (go->GetFieldA4() != 0)
                continue;
            if (static_cast<void*>(go) == static_cast<void*>(player))
                continue;

            // Its ship (mask 0x503, else null -- read unchecked); only while not fully cloaked
            // (a NaN passes).
            CEqObj* const ship = GameCameraShipOf(go);
            if (ship->m_CloakPercent >= 1.0f)
                continue;

            // Squared distance in double, strictly inside the squared radar range.
            const double dx = (double)ship->m_WorldPosition.x - playerPos.x;
            const double dy = (double)ship->m_WorldPosition.y - playerPos.y;
            const double dz = (double)ship->m_WorldPosition.z - playerPos.z;
            double distSq = dz * dz + dy * dy;
            distSq = distSq + dx * dx;
            const double rangeSq = (double)radarRange * radarRange;
            if (!(rangeSq > distSq))
                continue;

            go->SetFieldA4(1);

            // A non-zero GetAffiliation answer skips it.
            int vibeID = (int)ship->m_VibeID;
            unsigned affiliation = 0;
            if (Reputation::Vibe::GetAffiliation(vibeID, affiliation, false) != 0)
                continue;

            // The faction's visit byte (zero when absent); unless bit 0 is set, stored as
            // byte | 0x41 and sent.
            unsigned char flags = 0;
            GetPlayerVisitFlagsRetail(affiliation, &flags, 0, 1);
            if ((flags & 0x01) != 0)
                continue;
            SetPlayerVisitFlagsRetail(affiliation, (unsigned char)(flags | 0x41u), true);
        }
    }
}

void CHUDCamera::Update(float deltaSeconds)
{
    // FUN_0051d070 (slot 0x6c).
    //
    CEqObj* const ship = GameCameraWatchedShip(this);

    // With a ship, control exclusion 4 (cinematic) drives the cursor latch and the letterbox.
    // Excluded: unless the local server tick is held, cursor off and bars in. Not excluded:
    // cursor on and bars out.
    if (ship != nullptr)
    {
        if (ship->IsControlExcluded(4))
        {
            if (!IsClientServerTickPaused())
            {
                SetClientMouseCursorDrawFlag(0);
                if (!IsLetterboxVisible())
                    SetLetterboxTarget(1.0f, 3.0f);
            }
        }
        else
        {
            SetClientMouseCursorDrawFlag(1);
            if (IsLetterboxVisible())
                SetLetterboxTarget(0.0f, 3.0f);
        }
    }

    // The fire latch drops when command 0xc7 is no longer held, the ship is excluded from
    // control 4, or a NeuroNet window is up. Retail asks the exclusion even with no ship.
    if (g_HUDFireHeld != 0)
    {
        if (!KeyMapIsCommandHeld(USER_FIRE_WEAPONS) || ship->IsControlExcluded(4) || g_NNScreenUp)
            g_HUDFireHeld = 0;
    }

    // The aim point of the Targetable_Objects element (no null test).
    Vector aim;
    g_HUDTargetableObjects->GetAimPoint(&aim);

    // Every gun gets that point.
    if (ship != nullptr)
    {
        EquipTraverser walk(EQUIP_TYPE_GUN);
        CEGun* gun = CEGun::Cast(ship->m_EquipManager.Traverse(walk));
        while (gun != nullptr)
        {
            gun->SetTargetPoint(aim);
            gun = CEGun::Cast(ship->m_EquipManager.Traverse(walk));
        }
    }

    // Firing while the latch is up.
    if (g_HUDFireHeld != 0)
    {
        Win3DBroadcast(WIN_MSG_CONFIRM_ANSWER, 0, 0);

        // The watched object's +4 is the adjustor whose slot 0x34 fires (FUN_00534870), called
        // directly here as in cli_launcher.
        unsigned char* const held = const_cast<unsigned char*>(
            reinterpret_cast<const unsigned char*>(m_Watched.Target()));
        unsigned char* const object = (held != nullptr) ? held - WATCHABLE_OFFSET : nullptr;

        if (g_HUDFireChanged != 0)
        {
            // The first frame after the key changed fires with no hardpoint list at all.
            g_HUDFireChanged = 0;
            CliShipFireWeapons(reinterpret_cast<IObjAffect*>(object + 4), nullptr, 0, &aim,
                               (int)GetPlayerConnectionID());   // DAT_00673344
        }
        else if (ship != nullptr)
        {
            // Every active gun whose munition has no seeker goes into a stack list of hardpoint
            // ids; a non-empty list is fired. Retail's list has no bound check.
            unsigned short hardpointIDs[24];
            unsigned count = 0;
            EquipTraverser walk(EQUIP_TYPE_GUN);
            CEGun* gun = CEGun::Cast(ship->m_EquipManager.Traverse(walk));
            while (gun != nullptr)
            {
                if (gun->MunitionArch()->m_Seeker == 0 && gun->IsActive())
                {
                    hardpointIDs[count] = gun->m_ID;
                    ++count;
                }
                gun = CEGun::Cast(ship->m_EquipManager.Traverse(walk));
            }
            if (count != 0)
                CliShipFireWeapons(reinterpret_cast<IObjAffect*>(object + 4), hardpointIDs, count, &aim,
                                   (int)GetPlayerConnectionID());
        }
    }

    // Marks things in range as visited (the player visit map DAT_00673320).
    HUDCameraScanVisits();

    // The HUD's per-frame hazard / proximity warning (FUN_004f5330, on DAT_00674bcc).
    UpdateHUDHazardWarning(deltaSeconds);

    // Function-local statics (guard bits 1 and 2 of DAT_00675268).
    static Vector prevSteer = {0.0f, 0.0f, 0.0f};  // DAT_0067525c..DAT_00675264
    static Vector lastSent = {0.0f, 0.0f, 0.0f};   // DAT_00675250..DAT_00675258

    Vector steer;
    steer.x = g_HUDKeySteerNegX + g_HUDKeySteerPosX;
    steer.y = g_HUDKeySteerNegY + g_HUDKeySteerPosY;
    steer.z = g_HUDKeySteerNegZ + g_HUDKeySteerPosZ;

    // The change since last frame; its length (the 0x5f3759df estimate with one Newton step,
    // times the squared length) over 0.5 drops the ramp.
    {
        Vector delta;
        delta.x = steer.x - prevSteer.x;
        delta.y = steer.y - prevSteer.y;
        delta.z = steer.z - prevSteer.z;
        const double lenSq = (double)delta.z * delta.z +
                             (double)delta.y * delta.y +
                             (double)delta.x * delta.x;
        const float lenSqF = (float)lenSq;
        int bits = *reinterpret_cast<const int*>(&lenSqF);
        bits = 0x5f3759df - (bits >> 1);
        const float seed = *reinterpret_cast<const float*>(&bits);
        const double length =
            ((1.5 - (double)seed * seed * lenSq * 0.5) * seed) * lenSq;
        if (length > 0.5)
            g_HUDSteerRamp = 0.0f;
    }

    // Remembered before the clamp.
    prevSteer = steer;

    // A NaN passes both tests.
    if (steer.x < -1.0)
        steer.x = -1.0f;
    else if (steer.x > 1.0)
        steer.x = 1.0f;
    if (steer.y < -1.0)
        steer.y = -1.0f;
    else if (steer.y > 1.0)
        steer.y = 1.0f;
    if (steer.z < -1.0)
        steer.z = -1.0f;
    else if (steer.z > 1.0)
        steer.z = 1.0f;

    // No steering drops the ramp; otherwise it grows by rate * dt, capped at 1.
    {
        const double lenSq = (double)steer.y * steer.y +
                             (double)steer.x * steer.x +
                             (double)steer.z * steer.z;
        if (lenSq < 0.01)
        {
            g_HUDSteerRamp = 0.0f;
        }
        else
        {
            const double ramp = (double)g_HUDSteerRampRate * deltaSeconds +
                                g_HUDSteerRamp;
            g_HUDSteerRamp = (float)ramp;
            if (ramp > 1.0f)
                g_HUDSteerRamp = 1.0f;
        }
    }

    if ((GetKeyState(VK_SHIFT) & 0x8000) != 0)
    {
        // With a target, steering is scaled by how far the nose is off it:
        // s = 1.5 * (1 - dot^exp), clamped to [0.1, 1], dot = target direction . nose (minus the
        // third orientation column). The ramp is NOT applied on this path.
        unsigned char* const held = const_cast<unsigned char*>(
            reinterpret_cast<const unsigned char*>(m_Watched.Target()));
        IObjRW* const object =
            reinterpret_cast<IObjRW*>((held != nullptr) ? held - WATCHABLE_OFFSET : nullptr);
        IObjRW* target = nullptr;
        object->GetTarget(target);
        if (target != nullptr)
        {
            const Vector targetPos = target->GetPosition();
            const Vector& ownPos = object->GetPosition();
            const double dx = (double)targetPos.x - ownPos.x;
            const double dy = (double)targetPos.y - ownPos.y;
            const double dz = (double)targetPos.z - ownPos.z;
            const float dzF = (float)dz;   // rounded, then multiplied by
            const double lenSq = dz * dzF + dy * dy + dx * dx;
            const float invLen = (float)(1.0 / sqrt(lenSq));
            Vector dir;
            dir.x = (float)(dx * invLen);
            dir.y = (float)(dy * invLen);
            dir.z = dzF * invLen;

            const Matrix& rot = object->GetTransform().rotation;
            Vector nose;
            nose.x = -rot.e[0][2];
            nose.y = -rot.e[1][2];
            nose.z = -rot.e[2][2];
            const double dot = (double)nose.z * dir.z +
                               (double)nose.y * dir.y +
                               (double)nose.x * dir.x;

            double scale = (1.0 - pow(dot, (double)g_HUDShiftSteerExponent)) * 1.5;
            if (scale < 0.1)
                scale = 0.1f;
            if (scale > 1.0)
                scale = 1.0f;
            steer.x = (float)(steer.x * scale);
            steer.y = (float)(steer.y * scale);
            steer.z = (float)(steer.z * scale);
        }
    }
    else
    {
        steer.x = steer.x * g_HUDSteerRamp;
        steer.y = steer.y * g_HUDSteerRamp;
        steer.z = g_HUDSteerRamp * steer.z;
    }

    // Any axis moved by more than 1e-6 squared since the last send (a NaN counts as moved) ->
    // sent as (-y, -x, -z), in that argument order; the unnegated vector is remembered.
    const float SEND_THRESHOLD_SQ = 1.0000001111620804e-06f;   // .rdata 0x005dc124
    const double diffX = (double)steer.x - lastSent.x;
    const double diffY = (double)steer.y - lastSent.y;
    const double diffZ = (double)steer.z - lastSent.z;
    if (!(diffX * diffX <= SEND_THRESHOLD_SQ) || !(diffY * diffY <= SEND_THRESHOLD_SQ) ||
        !(diffZ * diffZ <= SEND_THRESHOLD_SQ))
    {
        SetPlayerBehaviorDirectionGated(-steer.y, -steer.x, -steer.z);
        lastSent = steer;
    }

    CGameCamera::Update(deltaSeconds);
}

void ResetCameraShakeAmount()
{
    // Inlined in the space init (0x0054ad78).
    g_CameraShakeAmount = 0.0f;
}

void CHUDCamera::UpdateShake()
{
    // FUN_0051db00. A positive amplitude decays per call and snaps to zero once under 1e-4f
    // (.rdata 0x005db098; compared unrounded).
    if (g_CameraShakeAmount > 0.0f)
    {
        const double decayed = (double)g_CameraShakeAmount - g_CameraShakeDecay;
        g_CameraShakeAmount = (float)decayed;
        if (decayed < 9.999999747378752e-05f)
            g_CameraShakeAmount = 0.0f;
    }

    const unsigned char* const held =
        reinterpret_cast<const unsigned char*>(m_Watched.Target());
    if (held == nullptr)
        return;
    if (held - 8 == nullptr)
        return;
    // Retail reads the Ship Gameobj fields straight off that object at fixed offsets. Port: the
    // watched object is its IObjInspect face, so dynamic_cast gets the object (as
    // GameobjJumpArmState does); the downcast to the Ship class is unchecked, like retail.
    CClientShipGameobj* const ship = static_cast<CClientShipGameobj*>(dynamic_cast<CClientGameobj*>(
        reinterpret_cast<IObjInspect*>(const_cast<unsigned char*>(held - 8))));

    // +0x18c bit 0, a hull hit (set by slot 105 FUN_00545ed0).
    if ((ship->m_ShipFlags & SHIP_FLAG_HULL_HIT) != 0)
    {
        g_CameraShakeAmount = 0.02f;
        ship->m_ShipFlags = (unsigned char)(ship->m_ShipFlags & ~SHIP_FLAG_HULL_HIT);
    }

    // Bit 1, a shield hit: raises the amplitude to 0.005f (.rdata 0x005d3e44) unless already
    // strictly greater.
    if ((ship->m_ShipFlags & SHIP_FLAG_SHIELD_HIT) != 0)
    {
        if (!(g_CameraShakeAmount > 0.005f))
            g_CameraShakeAmount = 0.005f;
        ship->m_ShipFlags = (unsigned char)(ship->m_ShipFlags & ~SHIP_FLAG_SHIELD_HIT);
    }

    // In a jump with a jump effect: the effect's amplitude unless the current one is strictly
    // greater (NaN takes the effect's).
    if (ship->m_JumpState != JUMP_STATE_NONE && ship->m_JumpEffect != nullptr)
    {
        double const jump = ship->m_JumpEffect->ShakeAmplitude();
        if (!((double)g_CameraShakeAmount > jump))
            g_CameraShakeAmount = (float)jump;
    }
}

void CHUDCamera::ApplyShake(Matrix* orientation)
{
    // FUN_0051dbd0 on a 3x3 row-major orientation. The same two-rotation shake as the death
    // camera.
    UpdateShake();

    if (!(g_CameraShakeAmount > 0.0f))
        return;

    // a = rand() * (1/32768) * (amp - -amp) + -amp; cos rounded to float, sin kept unrounded.
    {
        const float amp = g_CameraShakeAmount;
        const float negAmp = -g_CameraShakeAmount;
        const int random = rand();
        const double angle = (double)random * 3.0517578125e-05f *
                                 ((double)amp - negAmp) + negAmp;
        const float cosA = (float)cos(angle);
        const double sinA = sin(angle);

        // Rows 0 and 2.
        for (int column = 0; column < 3; ++column)
        {
            const float row0 = orientation->e[0][column];
            const float row2 = orientation->e[2][column];
            orientation->e[0][column] = (float)(sinA * row2 + (double)row0 * cosA);
            orientation->e[2][column] =
                (float)((double)cosA * row2 - row0 * sinA);
        }
    }

    // A second draw, rows 0 and 1.
    {
        const float amp = g_CameraShakeAmount;
        const float negAmp = -g_CameraShakeAmount;
        const int random = rand();
        const double angle = (double)random * 3.0517578125e-05f *
                                 ((double)amp - negAmp) + negAmp;
        const float cosB = (float)cos(angle);
        const double sinB = sin(angle);

        for (int column = 0; column < 3; ++column)
        {
            const float row0 = orientation->e[0][column];
            const float row1 = orientation->e[1][column];
            orientation->e[0][column] =
                (float)((double)cosB * row0 - sinB * row1);
            orientation->e[1][column] =
                (float)((double)cosB * row1 + row0 * sinB);
        }
    }
}

void CameraOrientFromForwardAndUp(Matrix* out, Matrix const* m, const Vector* up)
{
    // FUN_00516fe0. Forward F = column 2 of M (M[2], M[5], M[8]).
    const double a2 = m->e[0][2];
    const double a5 = m->e[1][2];
    const float a8 = m->e[2][2];   // retail spills it to a float local and reloads it

    // Summed as (a2*u0 + a8*u2) + a5*u1.
    double dot = a2 * up->x + (double)a8 * up->z;
    dot = dot + a5 * up->y;

    float rx;
    float ry;
    float rz;
    // The cross product only when strictly under 0.999 (a NaN takes the fallback).
    if (fabs(dot) < 0.999)
    {
        // R = Up x F, normalised. z is rounded to float once and the square uses z * (float)z;
        // the reciprocal length is rounded to float before use.
        const double x = (double)a8 * up->y - a5 * up->z;
        const double y = a2 * up->z - (double)a8 * up->x;
        const double z = a5 * up->x - a2 * up->y;
        const float zf = (float)z;
        double sumSq = z * zf + y * y;
        sumSq = sumSq + x * x;
        const float inv = (float)(1.0f / sqrt(sumSq));
        rx = (float)(x * inv);
        ry = (float)(y * inv);
        rz = (float)((double)zf * inv);
    }
    else
    {
        // Column 0 of M.
        rx = m->e[0][0];
        ry = m->e[1][0];
        rz = m->e[2][0];
    }

    // C = F x R, each component rounded to float.
    const float c0 = (float)((double)rz * a5 - (double)ry * a8);
    const float c1 = (float)((double)a8 * rx - (double)rz * a2);
    const float c2 = (float)((double)ry * a2 - (double)rx * a5);

    // Columns {R, C, F}.
    out->e[0][0] = rx;
    out->e[0][1] = c0;
    out->e[0][2] = m->e[0][2];
    out->e[1][0] = ry;
    out->e[1][1] = c1;
    out->e[1][2] = m->e[1][2];
    out->e[2][0] = rz;
    out->e[2][1] = c2;
    out->e[2][2] = a8;
}

// Slot 0x4c (0x0051b3f0): forwards to the base setter and, when it accepted a "fovx" or "fovy",
// re-caches the resulting half-angle into +0xc8. Returns 0 without doing anything else when
// the base refused the key.
int CGameCamera::SetProperty(char const* key, char const* value)
{
    // 0x0051b3f0. The base (FUN_0040f5f0, called directly) decides whether the key is known.
    if (CSpaceCamera::SetProperty(key, value) == 0)
        return 0;

    // Only the two fov keys re-cache the resting angle, read back through slot 0x18 (which no
    // concrete class overrides).
    if (_stricmp(key, "fovx") == 0 || _stricmp(key, "fovy") == 0)
    {
        m_BaseHalfFovXDeg = AsCamera(this)->GetHalfFovXDeg();
    }

    return 1;
}

char const* CGameCamera::GetName()
{
    return GameCameraGetName();
}

// Slot 0x58 (0x0051b3c0): binds the camera to an object. Object is an IObjRW*; retail stores it
// PLUS 8 (its Watchable subobject) and skips the work entirely when that is already the value.
// Passing null unbinds.
void CGameCamera::Attach(IObjRW* object)
{
    // 0x0051b3c0. Null unbinds; anything else is stored as its Watchable subobject.
    CWatchable const* const target =
        (object != nullptr) ? static_cast<CWatchable const*>(object) : nullptr;

    // Re-attaching to the same object does not disturb the watcher chain.
    if (target == m_Watched.Target())
        return;

    m_Watched.Set(target);
}

bool CGameCamera::IsFinished()
{
    return false;
}

void CGameCamera::Deactivate()
{
}

int CGameCamera::HandleCommand70(SpaceCommand* command)
{
    return 0;
}

int CGameCamera::HandleCommand74(SpaceCommand* command)
{
    return 0;
}

void CGameCamera::ScaleEnvironmentEffects()
{
    CSpaceCamera::EnvFXBeginCockpitPass();
    CSpaceCamera::EnvFXEndCockpitPass();
}

int CGameCamera::GetSoundMode()
{
    return CLIENT_AUDIO_MODE_SPACE;
}

char const* CHUDCamera::GetName()
{
    return HUDCameraGetName();
}

int CHUDCamera::HandleCommand70(SpaceCommand* command)
{
    return HUDCameraCommand70(command);
}

int CHUDCamera::HandleCommand74(SpaceCommand* command)
{
    return HUDCameraCommand74(command);
}

int CHUDCamera::GetSoundMode()
{
    return CLIENT_AUDIO_MODE_HUD;
}
