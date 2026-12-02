// The in-space target overlay: brackets for scanned objects, waypoints, lead-fire markers,
// reticle, alert icons, and the "select target" pick under the cursor.
//
// The class is declared in hud_targetable_objects.h.
//
// Retail: freelancer.exe, Client\Space\HUD_Targetable_Objects.cpp.

#include "Space/HUD/hud_targetable_objects.h"
#include "bit_cast.h"

#include "NeuroNet/Missions/best_path.h"        // BestPathGetWaypointCount / BestPathGetWaypoint / resolvers
#include "Interface/cargo_bar_control.h" // ToolTipHoverInit
#include "common_archetype.h" // Archetype::Munition
#include "dalib_net.h"        // CDPClient::GetPingDelay
#include "Core/game_options.h"     // GetGameOption (FUN_005792b0)
#include "Interface/ui_sounds.h"     // PlayOrRewindUISoundSlot (FUN_005645c0)
#include "NeuroNet/nn_messaging.h"     // NNVoiceEnqueue (FUN_00489e80)
#include "NeuroNet/Controls/nn_tooltip.h"       // NNToolTipWasFedThisFrame (FUN_004be2d0)
#include "Interface/tooltip_hover.h"    // ToolTipHoverInfo, NNToolTipFeedHover (FUN_004be370)
#include "Core/player_state.h" // GetPlayerStarSystemIDRetail (FUN_004c4830)
#include "Space/client_gameobj.h"   // CClientGameobj::IsDead (player slot +0x158)
#include "Common/Graphics/client_mesh_load.h"
#include "Space/client_objdb.h"     // GetClientObjDB (DAT_00678a2c)
#include "common_id.h"        // CreateID
#include "common_universe.h"  // Universe::ISystem
#include "dacom.h"            // FDUMP
#include "DALib.h"            // DALib::g_Pipeline
#include "Common/Graphics/engine_light.h"     // EngineLightClearRegisteredList (FUN_004101e0)
#include "common_cequip.h"
#include "common_csys.h"      // Acquire3DMathEngine
#include "common_iface.h"     // IObjRW, IObjInspect, ObjRwFromWatchable
#include "common_misc.h"      // ICamera, SUBOBJ_ID_NONE, SUBOBJ_ID_ROOT
#include "common_physys.h"    // PhySys::FindRayCollisions, PhySys::RayHit
#include "common_reputation.h" // Reputation::Vibe::GetAffiliation, Reputation::get_short_name
#include "Common/Fonts/font_imp.h"         // FindMenuFontImp (FUN_004177b0)
#include "Core/globals.h"          // g_RenderSurfaceWidth / g_RenderSurfaceHeight
#include "Core/widescreen.h"   // port-only (widescreen)
#include "Space/HUD/hud_comm.h"         // HUDCommIsWatchedObjectID (FUN_004cc880)
#include "Interface/event_handler.h" // HUDCommandRecord, SpaceCommand, SpaceSendCommand
#include "Space/HUD/hud_status_core.h"  // HUDSampleShieldHitPoints (FUN_004d4b50)
#include "Space/HUD/hud_target.h"       // g_HUDObjectsMath, HUDIsMousePickBlocked
#include "Space/HUD/hud_waypoint.h"     // HUDWaypointSelectPlayerWaypoint / HUDWaypointSelectBestPath
#include "Common/Fonts/ids_strings.h"      // GetIDsStringWWithRawFallback (FUN_004347e0)
#include "Common/mouse.h"    // GetClientSoftwareCursor (DAT_00616840 / DAT_00616844)
#include "Common/Audio/sound_arch.h"  // GetClientSoundListenerObject (FUN_0040f130)
#include "NeuroNet/Controls/nn_montage_draw.h"  // FindButtonMontageTile (FUN_0055a360)
#include "NeuroNet/Controls/nn_static_control.h"
#include "NeuroNet/Controls/nn_text_control.h"  // CNNTextControl (+0x334 Font::String, FUN_0058a5d0 / FUN_0058a5e0)
#include "NeuroNet/Controls/nn_ui_pulse.h"      // g_NNPaletteRed
#include "Space/player_behavior.h"  // GetPlayerObjRW, IsMouseFlightHoldThresholdReached, IsMouseFlightLocked
#include "Space/player_spawn.h"     // GetPlayerWaypointCountRetail / GetPlayerWaypointRetail
#include "Space/Cameras/space_camera.h"     // CSpaceCamera, AsCamera
#include "Space/space_letterbox.h"  // IsLetterboxVisible (FUN_0041a3e0)
#include "Space/Environment/star_sphere.h"      // Win3DBindModelview (FUN_00422690)
#include "Space/Environment/star_sys.h"         // StarSysGetActiveSystemID (FUN_00554e90), GetAttitudeClass
#include "Interface/win3d.h"            // Win3DGetHover
#include "Interface/win3d_immediate.h"  // Win3DEnable / Win3DDisable / Win3DSetBlendFunc
#include "Interface/win3d_render.h"     // Win3DApplyCamera (FUN_00422950)
#include "Interface/win3d_renderables.h" // Win3DImmedDrawLine (FUN_005a2940)
#include "x86math.h"
#include "string_ids.h"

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

namespace
{
    // FUN_004ecfd0 constants.
    constexpr float PROJECT_SCALE_MUL = 10.0f;       // DAT_005d49b0
    constexpr float PROJECT_NUMER_FAR = 3000.0f;     // DAT_005d95a8
    constexpr float PROJECT_SCALE_GATE = 100.0f;     // DAT_005ca230
    constexpr double PROJECT_NUMER_NEAR_MUL = 10.0;   // DAT_005c9ce8
    constexpr double PROJECT_NUMER_NEAR_ADD = 2000.0; // DAT_005d95a0
    constexpr float PROJECT_RADIUS_MIN = 10.0f;      // DAT_005d8ee8
    constexpr float PROJECT_RADIUS_MAX = 100.0f;     // DAT_005d8eec

    // The inlined `+0xc (the CBase face) -> +4 (CBase::Object)` chain on an IObjRW / gameobj.
    CObject* CObjectOfObjRW(IObjRW* objRW)
    {
        CBase const* const base = static_cast<IObjInspectImpl*>(objRW);
        return base->Cobject();
    }

    CObject* CObjectOfGameobj(CClientGameobj* gameobj)
    {
        CBase const* const base = static_cast<IObjInspectImpl*>(gameobj);
        return base->Cobject();
    }

    // The ctor's IDS fetch: FUN_004347e0 into a 0x80-wchar stack buffer; a zero result leaves
    // the buffer as the empty string.
    void LoadLabelIDs(unsigned ids, wchar_t* buffer)
    {
        if (GetIDsStringWWithRawFallback(ids, buffer, 0x80) == 0)
            buffer[0] = L'\0';
    }

    // The ctor's alert block: FUN_005a0db0 with a 0.018 square mouse box; the lag alert has no
    // IDS (Ids 0).
    CWinControl* CreateAlert(CWinControl* parent, char const* name, char const* meshPath,
                            Vector const* position, unsigned ids)
    {
        Vector const zero = {0.0f, 0.0f, 0.0f};
        Vector const halfExtents = {0.018f, 0.018f, 0.0f};
        CWinControl* const alert = parent->CreateStaticControl(
            name, meshPath, position, nullptr, &halfExtents, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, &zero);
        uintptr_t const red = reinterpret_cast<uintptr_t>(&g_NNPaletteRed);
        alert->SetProperty(STATIC_PROP_COLOURS, red, red);
        if (ids != 0)
            alert->SetProperty(WIN_PROP_TOOL_TIP, ids, 0);
        alert->Hide();
        return alert;
    }
}

CHUDTargetableObjects* g_HUDTargetableObjects = nullptr;   // DAT_00674b70

CHUDTargetableObjects::CHUDTargetableObjects(INIReader& /*Reader*/)
{
    // FUN_004e8fe0.
    std::memset(&m_WaypointRecord, 0, sizeof(m_WaypointRecord));
    m_WaypointRecord.valid = 1;
    std::memset(&m_BestPathRecord, 0, sizeof(m_BestPathRecord));
    m_BestPathRecord.valid = 1;
    // Port-only: retail's ctor leaves +0x3e8 / +0x3ec unwritten; FUN_004ed180 sets both before
    // any read.
    m_HotIndex = 0;
    m_HotScreenRadius = 0.0f;
    m_RayHit.object = nullptr;
    m_RayHit.instance = -1;
    m_RayHit.point = {0.0f, 0.0f, 0.0f};
    m_RayHit.distance = 0.0f;

    // The 19 holders (FUN_00420d40).
    CClientMeshHolder* const holders[19] = {
        &m_TargetArrow, &m_TargetArrowHat, &m_TargetArrowPlayer, &m_TargetHealth, &m_TargetShields,
        &m_TargetArrowQuotes, &m_NonselectedArrow, &m_NonselectedArrowHat, &m_NonselectedArrowQuotes,
        &m_NonselectedPlayerArrow, &m_LootArrow, &m_Reticle, &m_ReticleQuotes, &m_ReticleArrows,
        &m_ReticleHealth, &m_ReticleShields, &m_WaypointReticle, &m_SelectedWaypoint,
        &m_NonselectedWaypoint,
    };
    for (int index = 0; index < 19; ++index)
        ClientMeshHolderConstruct(holders[index]);

    // Create's body inlined; Win3D::Create(0, 0) is a direct (non-virtual) call.
    g_HUDTargetableObjects = this;
    CHUDItem::m_Name = "Targetable_Objects";
    SetPosition(&m_Position);
    if (CWin3D::Create(nullptr, nullptr))
        RegisterEvent(USER_BUTTON0);
    CWin3D::SetName("Targetable_Objects");
    m_ClassName = "Targetable_Objects";

    m_WaypointRecord.isWaypoint = 1;
    m_BestPathRecord.isBestPath = 1;
    m_Scanner = nullptr;
    m_ScanEntries = nullptr;
    m_RayObject = nullptr;
    m_WaypointRecord.typeFlags = OBJ_WAYPOINT;
    m_BestPathRecord.typeFlags = OBJ_WAYPOINT;
    m_MissileBlinkTimer = 0.1f;         // DAT_005d8ef0
    m_MissileBlinkPeriod = 0.1f;
    m_MissileBlinkOn = 1;
    m_TrailBlinkTimer = 0.5f;           // DAT_005d8ef4
    m_TrailBlinkPeriod = 0.5f;
    m_TrailBlinkOn = 1;
    m_RadiationBlinkTimer = 0.7f;       // DAT_005d8efc
    m_RadiationBlinkOn = 1;
    m_LagTimer = 1.0f;                  // DAT_005d8f00
    m_LagBlinkOn = 0;
    m_PickSubObjID = SUBOBJ_ID_NONE;
    m_PickID = 0;

    // The range read-out under the reticle.
    Vector const rangePos = {0.003f, 0.0f, 0.0f};
    m_ReticleRangeText = CreateTextControl("ReticleRangeText", "HudSmall", &rangePos, nullptr,
                                         0.171f /* DAT_005d8f0c */, 0.03f,
                                         1.0f, IDS_TARGET_RANGE, 1, 0, 0);
    m_ReticleRangeText->Hide();
    unsigned char const white[4] = {0xff, 0xff, 0xff, 0xff};
    m_ReticleRangeText->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(white), 1);

    // The four alert icons.
    Vector const missilePos = {0.126f, 0.213f, -0.6f};
    m_MissileAlert = CreateAlert(this, "MissileAlert", "Interface\\hud\\HUD_missilealert.3db",
                               &missilePos, IDS_INCOMING_MISSILE);
    Vector const trailPos = {-0.126f, 0.213f, -0.6f};
    m_TrailAlert = CreateAlert(this, "TrailAlert", "Interface\\hud\\HUD_trailalert.3db", &trailPos,
                             IDS_TRAIL_ALERT);
    Vector const radiationPos = {0.126f, 0.177f, -0.6f};
    m_RadiationAlert = CreateAlert(this, "RadiationAlert", "Interface\\hud\\HUD_radiationalert.3db",
                                 &radiationPos, IDS_RADIATION_ALERT);
    Vector const lagPos = {-0.126f, 0.177f, -0.6f};
    m_LagAlert = CreateAlert(this, "LagAlert", "Interface\\multiplayer\\MULTI_lag.3db", &lagPos, 0);

    // FUN_0059ec80, in retail's order.
    m_TargetArrow.LoadFromPath("interface\\hud\\hud_targetarrow.3db", 0, true);
    m_TargetArrowHat.LoadFromPath("interface\\hud\\hud_targetarrowhat.3db", 0, true);
    m_TargetArrowPlayer.LoadFromPath("interface\\hud\\hud_targetarrowplayer.3db", 0,
                                   true);
    m_TargetHealth.LoadFromPath("interface\\hud\\hud_targethealth.3db", 0, true);
    m_TargetShields.LoadFromPath("interface\\hud\\hud_targetshields.3db", 0, true);
    m_TargetArrowQuotes.LoadFromPath("interface\\hud\\hud_targetarrowquotes.3db", 0,
                                   true);
    m_NonselectedArrow.LoadFromPath("interface\\hud\\hud_nonselectedarrow.3db", 0, true);
    m_NonselectedArrowHat.LoadFromPath("interface\\hud\\hud_nonselectedarrowhat.3db", 0,
                                     true);
    m_NonselectedPlayerArrow.LoadFromPath("interface\\hud\\hud_nonselectedplayerarrow.3db", 0, true);
    m_LootArrow.LoadFromPath("interface\\hud\\hud_lootarrow.3db", 0, true);
    m_NonselectedArrowQuotes.LoadFromPath("interface\\hud\\hud_nonselectedarrowquotes.3db", 0, true);

    // The bar extents. FUN_0059f0d0 fills {maxX, minX, maxY, minY,
    // maxZ, minZ} into one stack buffer that every query below reuses; a query on a holder with
    // no instance leaves it as the previous query left it.
    ClientMeshAABB extents;
    m_TargetHealth.QueryAABB(&extents);
    m_HealthBarRect.left = extents.values[1];
    m_HealthBarRect.width = extents.values[0] - extents.values[1];
    m_HealthBarRect.top = extents.values[4];
    m_HealthBarRect.bottom = extents.values[5];
    m_TargetShields.QueryAABB(&extents);
    m_ShieldBarRect.width = extents.values[0] - extents.values[1];
    m_ShieldBarRect.bottom = extents.values[5];
    m_ShieldBarRect.left = extents.values[1];
    m_ShieldBarRect.top = extents.values[4];

    m_Reticle.LoadFromPath("interface\\hud\\hud_reticle.3db", 0, true);
    m_ReticleQuotes.LoadFromPath("interface\\hud\\hud_reticle_quotes.3db", 0, true);
    m_ReticleArrows.LoadFromPath("interface\\hud\\hud_reticle_arrows.3db", 0, true);
    m_ReticleHealth.LoadFromPath("interface\\hud\\hud_reticle_health.3db", 0, true);
    m_ReticleShields.LoadFromPath("interface\\hud\\hud_reticle_shields.3db", 0, true);
    m_WaypointReticle.LoadFromPath("interface\\hud\\hud_waypointreticle.3db", 0, true);
    m_SelectedWaypoint.LoadFromPath("interface\\hud\\hud_selectedwaypoint.3db", 0, true);
    m_NonselectedWaypoint.LoadFromPath("interface\\hud\\hud_nonselectedwaypoint.3db", 0,
                                     true);

    m_WaypointReticle.QueryAABB(&extents);
    m_WaypointReticleWidth = extents.values[0] - extents.values[1];
    m_WaypointReticleHeight = extents.values[2] - extents.values[3];
    m_Reticle.QueryAABB(&extents);
    m_ReticleRect.left = extents.values[1];
    m_ReticleRect.top = extents.values[2] - extents.values[3];
    m_ReticleRect.bottom = extents.values[3];
    m_ReticleRect.width = extents.values[0] - extents.values[1];
    m_ReticleHealth.QueryAABB(&extents);
    m_ReticleHealthRect.left = extents.values[1];
    m_ReticleHealthRect.width = extents.values[0] - extents.values[1];
    m_ReticleHealthRect.top = extents.values[2];
    m_ReticleHealthRect.bottom = extents.values[3];
    m_ReticleShields.QueryAABB(&extents);
    m_ReticleShieldsRect.width = extents.values[0] - extents.values[1];
    m_ReticleShieldsRect.left = extents.values[1];
    m_ReticleShieldsRect.bottom = extents.values[3];
    m_ReticleShieldsRect.top = extents.values[2];

    // The ButtonMontage tiles, in retail's order.
    m_MissileWarned = 0;
    m_CurrentTargetCorner = FindButtonMontageTile(std::string("CurrentTargetCorner"));
    m_CurrentTargetHat = FindButtonMontageTile(std::string("CurrentTargetHat"));
    m_WaypointTarget = FindButtonMontageTile(std::string("WaypointTarget"));
    m_WaypointArrow = FindButtonMontageTile(std::string("WaypointArrow"));
    m_LootArrowTile = FindButtonMontageTile(std::string("LootArrow"));
    m_NSTargetArrow = FindButtonMontageTile(std::string("NSTargetArrow"));
    m_NSTargetHat = FindButtonMontageTile(std::string("NSTargetHat"));
    m_PlayerArrow = FindButtonMontageTile(std::string("PlayerArrow"));
    m_CurrentTargetArrow = FindButtonMontageTile(std::string("CurrentTargetArrow"));
    m_CurrentTargetArrowOutline = FindButtonMontageTile(std::string("CurrentTargetArrowOutline"));
    m_CurrentTargetArrowHat = FindButtonMontageTile(std::string("CurrentTargetArrowHat"));
    m_NSArrowBackground = FindButtonMontageTile(std::string("NSArrowBackground"));
    m_LootArrowBackground = FindButtonMontageTile(std::string("LootArrowBackground"));
    m_WaypointArrowBackground = FindButtonMontageTile(std::string("WaypointArrowBackground"));
    m_PlayerArrowBackground = FindButtonMontageTile(std::string("PlayerArrowBackground"));

    m_SmallFont = FindMenuFontImp("HudSmall");
    m_PlayerNameFont = FindMenuFontImp("PlayerName");

    // The two waypoint captions, scaled to twice the reticle width.
    wchar_t caption[0x80];
    LoadLabelIDs(IDS_WAYPOINT, caption);
    m_WaypointLabel.SetFont(m_SmallFont);                 // FUN_004ea670
    m_WaypointLabel.SetScale(m_WaypointReticleWidth + m_WaypointReticleWidth, -1.0f);
    m_WaypointLabel.SetText(caption);                   // FUN_00415860
    LoadLabelIDs(IDS_MISSION_WAYPOINT, caption);
    m_BestPathLabel.SetFont(m_SmallFont);                 // inlined FUN_004ea670
    m_BestPathLabel.SetScale(m_WaypointReticleWidth + m_WaypointReticleWidth, -1.0f);
    m_BestPathLabel.SetText(caption);

    m_NameCacheSimpleID = 0;
    m_NameCacheLootUnits = -1;
    m_NameCacheVisited = -1;
    m_TargetInfoKey = -1;
    m_NameCacheTimer = 0.0f;
    m_AimPoint.z = 0.0f;
    m_AimPoint.y = 0.0f;
    m_AimPoint.x = 0.0f;
    m_FireAttitudeFlag = 0;
    m_FireAttitude = 0;
    m_LastTargetID = 0;
    m_SelectPulse = 0.0f;
    m_PickPending = 0;
}

CHUDTargetableObjects::~CHUDTargetableObjects()
{
    // FUN_004ea7b0.
    m_WaypointLabel.ClearContents();
    m_BestPathLabel.ClearContents();
    m_TargetNameText.ClearContents();
    m_TargetInfoText.ClearContents();
    m_RangeText.ClearContents();

    // Every name label emptied, then the whole map erased (FUN_004f2c90).
    for (std::map<unsigned, HUDNameLabel>::iterator it = m_NameLabels.begin();
         it != m_NameLabels.end(); ++it)
    {
        it->second.text.ClearContents();
    }
    m_NameLabels.clear();

    // FUN_0059eee0 on each holder, in retail's order.
    m_TargetArrow.ReleaseWithAnim();
    m_TargetArrowHat.ReleaseWithAnim();
    m_TargetArrowPlayer.ReleaseWithAnim();
    m_TargetHealth.ReleaseWithAnim();
    m_TargetShields.ReleaseWithAnim();
    m_TargetArrowQuotes.ReleaseWithAnim();
    m_NonselectedArrow.ReleaseWithAnim();
    m_NonselectedPlayerArrow.ReleaseWithAnim();
    m_LootArrow.ReleaseWithAnim();
    m_NonselectedArrowHat.ReleaseWithAnim();
    m_NonselectedArrowQuotes.ReleaseWithAnim();
    m_Reticle.ReleaseWithAnim();
    m_ReticleQuotes.ReleaseWithAnim();
    m_ReticleArrows.ReleaseWithAnim();
    m_ReticleHealth.ReleaseWithAnim();
    m_ReticleShields.ReleaseWithAnim();
    m_WaypointReticle.ReleaseWithAnim();
    m_SelectedWaypoint.ReleaseWithAnim();
    m_NonselectedWaypoint.ReleaseWithAnim();

    g_HUDTargetableObjects = nullptr;
    m_LeadMarkers.clear();

    // The rest is the member and base destructors: the five strings' ~FontString
    // (FUN_00444e50), last declared first, ahead of the holders' FUN_0059ef20, which repeats
    // the release above and finds nothing bound. The strings were already cleared above, as in
    // retail.
}

void CHUDTargetableObjects::SetTarget(IObjRW* target)
{
    // LAB_004ead20.
    CHUDItem::SetTarget(target);   // FUN_004c81a0
    m_Scanner = nullptr;

    CWatchable const* const watched = CHUDItem::m_Target.Target();
    IObjRW* const objRW = ObjRwFromWatchable(watched);
    if (objRW == nullptr)
        return;

    // A miss anywhere in the CBase -> CObject -> CShip chain leaves Ship null.
    CShip* ship = nullptr;
    CBase const* const base = static_cast<IObjInspectImpl*>(objRW);
    if (base != nullptr)
    {
        CObject* const object = base->Cobject();
        if (object != nullptr &&
            IsObjectClass(object, CObject::CLASS_SHIP))
        {
            ship = static_cast<CShip*>(object);
        }
    }
    // No null test, as retail: a watched object that is not a ship reaches
    // CEquipManager::FindFirst with this = 0xe4. The only broadcaster (FUN_004c7330) hands every
    // HUD item the player's ship.
    CEquip const* const equip = ship->m_EquipManager.FindFirst(EQUIP_TYPE_SCANNER);
    m_Scanner = CEScanner::Cast(const_cast<CEquip*>(equip));
}

bool CHUDTargetableObjects::Create(CWin3D* newParent, void* data)
{
    // FUN_004f17c0 (this = the WinControl face).
    SetPosition(&m_Position);
    if (!CWin3D::Create(newParent, data))   // FUN_004b5060
        return false;
    RegisterEvent(USER_BUTTON0);        // FUN_005760d0
    return true;
}

bool CHUDTargetableObjects::OnEvent(unsigned msgID)
{
    // LAB_004ed910 (this = the Event::Handler face, +0x364).
    if (HUDIsMousePickBlocked())   // FUN_0045a740
        return false;
    if (Win3DGetHover() != nullptr)   // FUN_0059daa0
        return false;
    if (msgID != USER_BUTTON0)
        return false;
    if (IsMouseFlightHoldThresholdReached() && !IsMouseFlightLocked())
        return false;

    // A key-down record re-picks quietly and remembers the result.
    if (HUDCommandRecord()->keyDown != 0)
    {
        m_PickPending = PickUnderCursor(true) ? 1 : 0;
        return false;
    }
    if (HUDCommandRecord()->doubleClick != 0)
        return false;

    if (m_PickID == 0 && m_PickPending == 0)
        PickUnderCursor(false);

    // "Select target" (0x1c) for the picked object.
    m_PickPending = 0;
    if (m_PickID == 0)
        return false;
    SpaceCommand command;
    std::memset(&command, 0, sizeof(command));
    command.id = USER_SET_TARGET;
    command.objectID = m_PickID;
    command.subObjectID = m_PickSubObjID;
    command.postedFlag = 1;
    SpaceSendCommand(&command);   // FUN_0054bcb0
    return true;
}

Vector* CHUDTargetableObjects::GetAimPoint(Vector* out) const
{
    // FUN_004f1da0.
    *out = m_AimPoint;
    return out;
}

void CHUDTargetableObjects::HideAlerts()
{
    // FUN_004ec400's body.
    m_MissileAlert->m_Flags &= ~(WIN3D_ACTIVE | WIN3D_VISIBLE);
    m_TrailAlert->m_Flags &= ~(WIN3D_ACTIVE | WIN3D_VISIBLE);
    m_RadiationAlert->m_Flags &= ~(WIN3D_ACTIVE | WIN3D_VISIBLE);
    m_LagAlert->m_Flags &= ~(WIN3D_ACTIVE | WIN3D_VISIBLE);
}

void HUDTargetableObjectsHideAlertsInLetterbox()
{
    // FUN_004ec400.
    if (g_HUDTargetableObjects == nullptr)
        return;
    if (!IsLetterboxVisible())   // FUN_0041a3e0
        return;
    g_HUDTargetableObjects->HideAlerts();
}

bool CHUDTargetableObjects::ProjectContact(Vector const* world, float radius, Vector* outScreen,
                                          float* outScreenRadius, float* outDistance)
{
    // FUN_004ecfd0. The listener camera (FUN_0040f130).
    ICamera* const camera = GetClientSoundListenerObject();
    const float* const view = (const float*)camera->GetViewTransform();
    if (g_HUDObjectsMath == nullptr)
        g_HUDObjectsMath = Acquire3DMathEngine();           // FUN_005b73e0
    Vector viewLocal;
    Vector const worldPoint = {world->x, world->y, world->z};
    g_HUDObjectsMath->TransformXform(viewLocal, *reinterpret_cast<Transform const*>(view),
                                     worldPoint);

    // Projection is tried only for an ordered ZNear <= -viewZ; NaN skips it.
    float const negViewZ = -viewLocal.z;
    float const zNear = camera->GetZNear();
    bool onScreen = false;
    if (zNear <= negViewZ && camera->ProjectVec(outScreen, world) != 0)
    {
        // Any clamp into the surface means "off screen". z is zeroed either way.
        int const maxX = (int)g_RenderSurfaceWidth - 1;
        int const maxY = (int)g_RenderSurfaceHeight - 1;
        bool clamped = false;
        if (outScreen->x < 0.0f)
        {
            outScreen->x = 0.0f;
            clamped = true;
        }
        else if ((float)maxX < outScreen->x)
        {
            outScreen->x = (float)maxX;
            clamped = true;
        }
        if (outScreen->y < 0.0f)
        {
            outScreen->y = 0.0f;
            clamped = true;
        }
        else if ((float)maxY < outScreen->y)
        {
            outScreen->y = (float)maxY;
            clamped = true;
        }
        onScreen = !clamped;
        outScreen->z = 0.0f;
    }

    // The distance to the player, summed as x*x + z*z + y*y in double and stored every time.
    IObjRW* const player = GetPlayerObjRW();
    Vector const& playerPos = player->GetPosition();
    double const dx = (double)playerPos.x - (double)world->x;
    double const dy = (double)playerPos.y - (double)world->y;
    double const dz = (double)playerPos.z - (double)world->z;
    double const distance = std::sqrt(dx * dx + dz * dz + dy * dy);
    *outDistance = (float)distance;
    if (!onScreen)
        return false;

    // NaN Scale takes the 3000 branch; the radius is stored rounded.
    double const scale = distance / (double)radius * (double)PROJECT_SCALE_MUL;
    double numer = (double)PROJECT_NUMER_FAR;
    if (scale < (double)PROJECT_SCALE_GATE)
        numer = PROJECT_NUMER_NEAR_MUL * scale + PROJECT_NUMER_NEAR_ADD;
    double const screenRadius = numer / scale;
    *outScreenRadius = (float)screenRadius;
    // The unrounded double is what gets compared for the [10, 100] clamp.
    if (screenRadius < (double)PROJECT_RADIUS_MIN)
        *outScreenRadius = PROJECT_RADIUS_MIN;
    else if (screenRadius > (double)PROJECT_RADIUS_MAX)
        *outScreenRadius = PROJECT_RADIUS_MAX;
    return true;
}

void CHUDTargetableObjects::RebuildContacts()
{
    // FUN_004ed180. No null test on Scanner, as retail: Render only runs with the player's ship,
    // which always carries a scanner.
    m_ScanEntries = &m_Scanner->m_Scans;
    m_Contacts.clear();

    // The player (kept for the tail) and its ship.
    IObjRW* const player = GetPlayerObjRW();   // FUN_0054baf0
    CShip* playerShip = nullptr;
    if (player != nullptr)
    {
        CObject* const object = CObjectOfObjRW(player);
        if (object != nullptr && IsObjectClass(object, CObject::CLASS_SHIP))
            playerShip = static_cast<CShip*>(object);
    }

    // The nav waypoint -- the player's first waypoint, when it lies in the current system. A waypoint on an object takes that object's position and radius.
    m_WaypointRecord.onScreen = 0;
    m_WaypointRecord.valid = 0;
    m_WaypointRecord.objectID = 0;
    if (GetPlayerWaypointCountRetail() > 0)   // FUN_004c4690
    {
        PlayerWaypointRecord const* const waypoint = GetPlayerWaypointRetail(0);   // FUN_004c46a0
        if (waypoint != nullptr && waypoint->systemID == GetPlayerStarSystemIDRetail())
        {
            Vector pos = waypoint->pos;
            float radius = 40.0f;
            if (waypoint->objectID != 0)
            {
                CClientGameobj* const gameobj = ClientObjDB_FindObject(waypoint->objectID, 0);
                if (gameobj != nullptr)
                {
                    m_WaypointRecord.objectID = waypoint->objectID;
                    CObject const* const object = CObjectOfGameobj(gameobj);
                    radius = object->m_Radius;
                    pos = object->m_WorldPosition;
                }
            }
            m_WaypointRecord.world = pos;
            m_WaypointRecord.valid = 1;
            m_WaypointRecord.onScreen =
                ProjectContact(&pos, radius, &m_WaypointRecord.screen, &m_WaypointRecord.screenRadius,
                               &m_WaypointRecord.distance) ? 1 : 0;
            // Only an ordered < 30.0f (DAT_005d3e40) is raised; NaN stays.
            if (m_WaypointRecord.screenRadius < 30.0f)
                m_WaypointRecord.screenRadius = 30.0f;
        }
    }

    // The best-path waypoint -- the first waypoint of the first route,
    // when it resolves to a position in the current system.
    m_BestPathRecord.onScreen = 0;
    m_BestPathRecord.valid = 0;
    m_BestPathRecord.objectID = 0;
    if (BestPathGetWaypointCount() > 0)   // FUN_004c4fb0
    {
        BestPathWaypoint* const waypoint = BestPathGetWaypoint(0);   // FUN_004c4ff0
        if (waypoint != nullptr)
        {
            Vector pos;
            unsigned system = 0;
            if (waypoint->ResolvePosition(&pos, &system) &&   // FUN_004c52d0
                system == GetPlayerStarSystemIDRetail())
            {
                m_BestPathRecord.world = pos;
                m_BestPathRecord.valid = 1;
                IObjRW* const object = waypoint->ResolveObject();   // FUN_004c5110
                m_BestPathRecord.objectID = (object != nullptr) ? object->GetID() : 0;
                m_BestPathRecord.onScreen =
                    ProjectContact(&pos, 40.0f, &m_BestPathRecord.screen,
                                   &m_BestPathRecord.screenRadius, &m_BestPathRecord.distance) ? 1 : 0;
                if (m_BestPathRecord.screenRadius < 30.0f)
                    m_BestPathRecord.screenRadius = 30.0f;
            }
        }
    }

    IObjRW* hotObject = nullptr;
    float hotDistance = 0.0f;
    m_HotScreenRadius = 1.0e8f;
    m_HotIndex = -1;
    m_RayObject = nullptr;
    GetClientSoundListenerObject();   // FUN_0040f130; the result is not used

    int cursorX = 0;
    int cursorY = 0;
    int cursorZ = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);   // DAT_00616840 / DAT_00616844

    // One record per scan entry: Contacts[i] belongs to m_ScanEntries->Entries[i] here and in every
    // reader, which all index Contacts by the scan index. Retail (0x004ed43b / 0x004ed446) appends
    // nothing for an entry whose watcher is empty, so every later record, and the hot flag the
    // tail writes by scan index, sit one slot early and the last readers read past the end. The
    // port appends an empty record for such an entry (no type bits, off screen); every reader
    // skips the entry before it reads the record.
    for (int index = 0; index < m_ScanEntries->m_Count; ++index)
    {
        CWatchable const* const watched = m_ScanEntries->m_Entries[index].Target();
        IObjRW* const object =
            (watched != nullptr) ? ObjRwFromWatchable(watched) : nullptr;
        if (object == nullptr)
        {
            HUDContactRecord empty;
            std::memset(&empty, 0, sizeof(empty));
            m_Contacts.push_back(empty);
            continue;
        }

        // FUN_004f2da0 inserts at end().
        HUDContactRecord blank;
        std::memset(&blank, 0, sizeof(blank));
        blank.valid = 1;
        m_Contacts.push_back(blank);
        HUDContactRecord& record = m_Contacts.back();
        record.typeFlags = 0;
        record.hot = 0;
        record.watchListed = 0;
        if (playerShip == nullptr)
            continue;

        record.world = object->GetPosition();
        record.isBestPath =
            (m_BestPathRecord.valid != 0 && object->GetID() == m_BestPathRecord.objectID) ? 1 : 0;
        record.isWaypoint =
            (m_WaypointRecord.valid != 0 && object->GetID() == m_WaypointRecord.objectID) ? 1 : 0;
        record.objectID = object->GetID();

        unsigned type = 0;
        if (object->GetType(type) != 0)
            continue;
        CObject const* const target = object->Cobject();
        if (target != nullptr && IsObjectClass(target, CObject::CLASS_SHIP) &&
            static_cast<CShip const*>(target)->m_IsPlayer != 0)
        {
            record.playerShip = 1;
        }
        if ((type & (OBJ_NON_TARGETABLE | OBJ_ASTEROID)) != 0)
            continue;

        // The client gameobj's +0xa8 byte, looked up in the bucket of the type (1 ships, 2 other
        // simples, 7 0x10000000).
        int kind = 0;
        if ((type & OBJ_SHIP_MASK) != 0)
            kind = (int)ClientGameobjKind::SHIP;
        else if ((type & OBJ_SOLAR_NO_WAYPOINT_MASK) != 0)
            kind = (int)ClientGameobjKind::SOLAR;
        else if ((type & OBJ_LOOT) != 0)
            kind = (int)ClientGameobjKind::LOOT;
        if (kind != 0)
        {
            CClientGameobj* const gameobj = ClientObjDB_FindObject(object->GetID(), kind);
            if (gameobj != nullptr)
                record.watchListed = gameobj->m_WatchListed;
        }

        Vector const center = object->GetCenterOfMass();
        Vector partCenter;
        float const radius = object->Cobject()->GetPhysicalRadiusR(partCenter);
        Vector screen;
        float screenRadius = 0.0f;
        float distance = 0.0f;
        if (!ProjectContact(&center, radius, &screen, &screenRadius, &distance))
        {
            record.typeFlags = type;
            record.onScreen = 0;
            record.distance = distance;
            continue;
        }

        record.typeFlags = type;
        record.screen = screen;
        record.screenRadius = screenRadius;
        record.distance = distance;
        record.onScreen = 1;

        // The cursor inside the bracket box, edges included; the edges are computed in double.
        double const mouseX = (double)cursorX;
        double const mouseY = (double)cursorY;
        if (!(mouseX >= (double)screen.x - (double)screenRadius))
            continue;
        if (!(mouseX <= (double)screen.x + (double)screenRadius))
            continue;
        if (!(mouseY >= (double)screen.y - (double)screenRadius))
            continue;
        if (!(mouseY <= (double)screen.y + (double)screenRadius))
            continue;

        // With a candidate, a larger (or unordered) radius takes it; then any radius but an equal
        // one takes it; an equal radius goes to the one not farther away (only an ordered > is
        // skipped).
        bool take = false;
        if (hotObject != nullptr && !(screenRadius < m_HotScreenRadius) &&
            !(screenRadius == m_HotScreenRadius))
        {
            take = true;
        }
        else if (!(screenRadius == m_HotScreenRadius))
        {
            take = true;
        }
        else if (!(distance > hotDistance))
        {
            take = true;
        }
        if (!take)
            continue;

        m_HotIndex = index;
        hotObject = object;
        hotDistance = distance;
        m_HotScreenRadius = screenRadius;
    }

    // The scan index is also the record index (see the loop above).
    if (m_HotIndex >= 0)
    {
        m_Contacts.data()[m_HotIndex].hot = 1;
        return;
    }

    // Nothing bracketed under the cursor -- fall back to the object the camera ray hit, when it
    // is a simple, not of type 0x20004000, and closer than 45 of its radii.
    if (playerShip == nullptr)
        return;
    CObject* const rayTarget = m_RayHit.object;
    if (rayTarget == nullptr)
        return;
    if (!IsObjectClass(rayTarget, CObject::CLASS_SIMPLE))
        return;
    CSimple* pick = static_cast<CSimple*>(rayTarget);
    if ((pick->m_TypeBits & (OBJ_NON_TARGETABLE | OBJ_ASTEROID)) != 0)
        return;
    Vector rayCenter;
    float const rayRadius = rayTarget->GetPhysicalRadiusR(rayCenter);
    Vector const& playerPos = player->GetPosition();
    double const dx = (double)rayCenter.x - (double)playerPos.x;
    double const dy = (double)rayCenter.y - (double)playerPos.y;
    double const dz = (double)rayCenter.z - (double)playerPos.z;
    double const ratio = std::sqrt(dx * dx + dz * dz + dy * dy) / (double)rayRadius;
    // Only an ordered ratio < 45.0f (DAT_005d95ac) goes on; NaN stops.
    if (!(ratio < 45.0))
        return;

    // A solar with a parent picks the parent, when the parent's client object is known; a known
    // parent that is not a solar ends the pick.
    if (IsObjectClass(rayTarget, CObject::CLASS_SOLAR))
    {
        IDString const& parent = static_cast<CSolar*>(rayTarget)->GetParentNickname();
        if (!parent.IsEmpty())
        {
            CClientGameobj* const gameobj = ClientObjDB_FindObject(parent.m_ID, 2);
            if (gameobj != nullptr)
            {
                CObject* const parentObject = CObjectOfGameobj(gameobj);
                if (parentObject == nullptr)
                    return;
                if (!IsObjectClass(parentObject, CObject::CLASS_SOLAR))
                    return;
                pick = static_cast<CSimple*>(parentObject);
            }
        }
    }

    // Remember it, and mark its record hot when it is also scanned.
    m_RayObject = pick;
    unsigned const pickObjectID = pick->m_ID;
    for (int index = 0; index < m_ScanEntries->m_Count; ++index)
    {
        CWatchable const* const watched = m_ScanEntries->m_Entries[index].Target();
        if (watched == nullptr)
            continue;
        IObjRW* const object = ObjRwFromWatchable(watched);
        if (object == nullptr)
            continue;
        if (object->GetID() == pickObjectID)
        {
            m_HotIndex = index;
            m_Contacts.data()[index].hot = 1;
            return;
        }
    }
}

namespace
{
    // .data 0x00612434 -- the radar range assumed without a scanner (only read).
    constexpr float DEFAULT_RADAR_RANGE = 2500.0f;

    // DAT_00674b74 -- an object id the Render tree forces as the pick (written by
    // DrawOffScreenContact; cleared by DrawTargetReticle, DrawWaypointArrow and
    // DrawOffScreenContact). Read by PickUnderCursor only.
    unsigned g_HUDPickOverrideID = 0;
    // DAT_00674b78 -- the waypoint record the Render tree found under the cursor (written by
    // DrawWaypointArrow and DrawOffScreenContact; cleared by Render and DrawOffScreenContact).
    // Read by PickUnderCursor only.
    HUDContactRecord const* g_HUDHoverRecord = nullptr;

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
}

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

namespace
{
    // FUN_00489e80(Id, 0) -- defined with the hazard warning below (NNVoiceEnqueue).
    void QueueHazardVoiceLine(unsigned voiceID);

    // DAT_00674b50 / DAT_00674b4c -- the static initialisers LAB_004e8020 / LAB_004e8040.
    unsigned const VOICE_INCOMING_TORPEDO = CreateID("incoming_torpedo");   // DAT_00674b50
    unsigned const VOICE_INCOMING_MISSILE = CreateID("incoming_missile");   // DAT_00674b4c

    // DAT_00674b7c / DAT_006127bc -- Render's half-second toggle. The byte is written here and
    // read nowhere else in the PE.
    float g_HUDTargetableBlinkTimer = 0.0f;           // DAT_00674b7c (.bss)
    unsigned char g_HUDTargetableBlinkPhase = 1;     // DAT_006127bc

    // The test every alert timer uses: only an ordered "below" stops; above, equal or unordered
    // goes on.
    bool NotBelow(double value, float limit)
    {
        return !(value < (double)limit);
    }

    // The player's CObject, kept only when the class has all of Mask (the inlined player-ship
    // lookups).
    CObject* PlayerObjectOfClass(IObjRW* player, unsigned mask)
    {
        if (player == nullptr)
            return nullptr;
        CObject* const object = CObjectOfObjRW(player);
        if (object == nullptr)
            return nullptr;
        if ((static_cast<unsigned>(object->m_ObjectClass) & mask) != mask)
            return nullptr;
        return object;
    }

    // Render's tooltip feed for one object (inlined twice): an unvisited solar shows its type caption (FUN_004d4d50) under UnvisitedIds; anything else
    // its caption (FUN_004e8100, mode 2 without an owner player at +0xb4, else 1, with the
    // faction short name) under its id, with its ids_name (FUN_005472a0).
    void FeedObjectToolTip(ToolTipHoverInfo* info, CSimple const* object, int unvisitedIDs)
    {
        if (HUDIsUnvisitedSolar(object))   // FUN_004d4c70
        {
            info->m_IDsAlt = (int)HUDObjectTypeIDs(object);   // FUN_004d4d50
            if (info->m_IDsAlt == 0)
                return;
            info->m_IDs = unvisitedIDs;
            NNToolTipFeedHover(info);   // FUN_004be370
            return;
        }
        int const mode = (object->m_OwnerPlayer == 0) ? CAPTION_NAME_AND_LOCATION : CAPTION_LOCATION;
        if (!HUDBuildObjectCaption(object, reinterpret_cast<HUDWideText*>(&info->m_CaptionW), mode,
                                   true))   // FUN_004e8100
        {
            return;
        }
        info->m_IDs = (int)object->m_ID;
        info->m_IDsAlt = (int)GetObjectIDsName(object);   // FUN_005472a0
        NNToolTipFeedHover(info);
    }
}

void CHUDTargetableObjects::Render(CSpaceCamera* /*Camera*/, float deltaSeconds)
{
    // LAB_004ec450. With the interface group or the HUD option off, the cursor not drawn
    // (FUN_0041dd90) or no player, the four alerts are hidden and nothing else happens.
    if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0 || GetGameOption(GAME_OPT_HUD) == 0 ||
        GetClientMouseCursorDrawFlag() == 0 || GetPlayerObjRW() == nullptr)
    {
        HideAlerts();
        return;
    }

    // The camera ray under the cursor, past the player's object (any class with bit 0), with
    // fully cloaked ships passed over.
    g_HUDHoverRecord = nullptr;
    IObjRW* const player = GetPlayerObjRW();
    CObject* const ignoreObject = PlayerObjectOfClass(player, CObject::CLASS_OBJECT);
    int cursorX = 0;
    int cursorY = 0;
    int cursorZ = 0;
    GetClientSoftwareCursor(&cursorX, &cursorY, &cursorZ);
    ICamera* const listener = GetClientSoundListenerObject();   // FUN_0040f130
    CameraRayPick(&m_RayHit, listener, (float)cursorX, (float)cursorY,
                  ignoreObject, true);

    m_LeadMarkers.clear();   // FUN_004f2d50

    // The half-second toggle (DAT_005d8ee4): only above 0.5 (NaN not) is it wound down, flipping
    // the phase once per 0.5 taken off.
    double blinkTimer =
        (double)g_HUDTargetableBlinkTimer + (double)deltaSeconds;
    g_HUDTargetableBlinkTimer = (float)blinkTimer;
    if (blinkTimer > 0.5)
    {
        unsigned char phase = g_HUDTargetableBlinkPhase;
        do
        {
            blinkTimer -= 0.5;
            phase = (phase == 0) ? 1 : 0;
        } while (blinkTimer > 0.5);
        g_HUDTargetableBlinkTimer = (float)blinkTimer;
        g_HUDTargetableBlinkPhase = phase;
    }

    RebuildContacts();
    DrawContactMarkers();
    DrawTargetReticle();
    CollectLeadMarkers();

    // The lead markers only for a player ship neither in a trade lane nor in cruise.
    CShip* const playerShip = static_cast<CShip*>(PlayerObjectOfClass(player, CObject::CLASS_SHIP));
    if (playerShip != nullptr && !playerShip->IsUsingTradelane() &&
        !playerShip->IsCruiseActive())
    {
        DrawLeadMarkers();
    }

    UpdateAimPoint();
    UpdateMissileAlert();
    UpdateTrailAlert();

    // The radiation alert blinks every 0.7 s (DAT_005d8efc) while the
    // zone warning is on (FUN_004f5340): shown when the warning is on and the phase is off.
    double const radiationTimer =
        GetClientFrameTimeCapped() + (double)m_RadiationBlinkTimer;   // FUN_0042d680
    m_RadiationBlinkTimer = (float)radiationTimer;
    if (NotBelow(radiationTimer, 0.7f))
    {
        m_RadiationBlinkTimer = (float)(radiationTimer - (double)0.7f);
        m_RadiationBlinkOn = (m_RadiationBlinkOn == 0) ? 1 : 0;
        uintptr_t const hide =
            (IsHUDRadiationZoneWarningOn() && m_RadiationBlinkOn == 0) ? 0u : 1u;
        m_RadiationAlert->SetProperty(WIN_PROP_HIDE, hide, 0);
    }

    UpdateLagAlert();

    // The radar range, when it is under 2500, limits the ray object's cursor and tooltip below;
    // otherwise the limit (1e30) is never read.
    float range = DEFAULT_RADAR_RANGE;
    if (m_Scanner != nullptr && player != nullptr)
        range = m_Scanner->GetRadarRange();
    bool rangeLimited = false;
    float rangeLimit = 1.0e30f;
    if (range < DEFAULT_RADAR_RANGE)
    {
        rangeLimit = range;
        rangeLimited = true;
    }

    // The cursor. Over a Win3D control it is the arrow; over the ray object or the bracketed
    // contact it shows the attitude towards it; otherwise the cross -- and with the fire attitude
    // latched the fire cursor of m_FireAttitude instead.
    CWin3D* const hover = Win3DGetHover();   // FUN_0059daa0
    int attitude = 0;
    bool useAttitude = false;
    if (player == nullptr || hover != nullptr)
    {
        if (hover != nullptr)
            MouseSetCursor("Arrow", false);   // FUN_0041dde0
    }
    else if (m_HotIndex < 0)
    {
        // The ray object.
        CSimple* const ray = m_RayObject;
        if (ray != nullptr)
        {
            bool noAttitude = true;
            CClientGameobj* const rayGameobj = ClientObjDB_FindObject(ray->m_ID, 0);   // FUN_005416c0
            if (rayGameobj != nullptr)
            {
                // FUN_0045a490: the object's attitude towards the player, the player passed only
                // when its gameobj sits in ObjDB bucket 1.
                IObjRW* const playerOrNull =
                    (static_cast<CClientGameobj*>(player)->m_ManagerKind == ClientGameobjKind::SHIP) ? player : nullptr;
                attitude = GetAttitudeClass(playerOrNull, rayGameobj);
                noAttitude = false;
            }
            if (rangeLimited)
            {
                // The surface out of radar range (summed x, y, z).
                Vector center;
                float const radius = ray->GetPhysicalRadiusR(center);
                Vector const& playerPos = player->GetPosition();
                Vector offset;
                offset.x = center.x - playerPos.x;
                offset.y = center.y - playerPos.y;
                offset.z = center.z - playerPos.z;
                double const length = std::sqrt((double)offset.x * offset.x +
                                                (double)offset.y * offset.y +
                                                (double)offset.z * offset.z);
                if (std::fabs(length - (double)radius) > (double)rangeLimit)
                    noAttitude = true;
            }
            // A fully cloaked equipped object (>= 1.0, ordered) shows no attitude.
            bool const fullyCloaked =
                IsObjectClass(ray, CObject::CLASS_EQ_OBJ) &&
                static_cast<CEqObj const*>(static_cast<CObject const*>(ray))->m_CloakPercent >= 1.0f;
            if (!fullyCloaked && !noAttitude)
                useAttitude = true;
        }
    }
    else
    {
        // The bracketed contact (a solar's known parent stands in).
        IObjRW* contact =
            WatchedObject(m_ScanEntries->m_Entries[m_HotIndex]);
        if (contact != nullptr)
        {
            CObject const* const contactObject = contact->Cobject();
            if (contactObject != nullptr &&
                IsObjectClass(contactObject, CObject::CLASS_SOLAR))
            {
                CSolar const* const solar = static_cast<CSolar const*>(contactObject);
                if (!solar->GetParentNickname().IsEmpty())
                {
                    CClientGameobj* const parent =
                        ClientObjDB_FindObject(solar->GetParentNickname().m_ID, (int)ClientGameobjKind::SOLAR);
                    if (parent != nullptr)
                        contact = parent;
                }
            }
            // As above, the player only from ObjDB bucket 1.
            IObjRW* const playerOrNull =
                (static_cast<CClientGameobj*>(player)->m_ManagerKind == ClientGameobjKind::SHIP) ? player : nullptr;
            attitude = GetAttitudeClass(playerOrNull, contact);   // FUN_0045a490
            CObject const* const target = contact->Cobject();
            bool const fullyCloaked =
                target != nullptr && IsObjectClass(target, CObject::CLASS_EQ_OBJ) &&
                static_cast<CEqObj const*>(target)->m_CloakPercent >= 1.0f;
            if (!fullyCloaked)
                useAttitude = true;
        }
    }
    if (player != nullptr && hover == nullptr)
    {
        bool fireCursor = false;
        if (useAttitude)
        {
            if (attitude == -1)
                MouseSetCursor("hostile", false);
            else if (attitude == 0)
                MouseSetCursor("neutral", false);
            else if (attitude == 1)
                MouseSetCursor("friendly", false);
            fireCursor = m_FireAttitudeFlag != 0;
        }
        else if (m_FireAttitudeFlag != 0)
        {
            fireCursor = true;
        }
        else
        {
            MouseSetCursor("Cross", false);
        }
        if (fireCursor)
        {
            // DAT_005d9550 is "fire".
            if (m_FireAttitude == -1)
                MouseSetCursor("fire", false);
            else if (m_FireAttitude == 0)
                MouseSetCursor("fire_neutral", false);
            else if (m_FireAttitude == 1)
                MouseSetCursor("fire_friendly", false);
        }
    }
    else if (player == nullptr && hover == nullptr)
    {
        // No player and no control under the cursor.
        if (m_FireAttitudeFlag != 0)
        {
            if (m_FireAttitude == -1)
                MouseSetCursor("fire", false);
            else if (m_FireAttitude == 0)
                MouseSetCursor("fire_neutral", false);
            else if (m_FireAttitude == 1)
                MouseSetCursor("fire_friendly", false);
        }
        else
        {
            MouseSetCursor("Cross", false);
        }
    }

    // The object tooltip -- not over a fed tooltip (FUN_004be2d0) or a
    // control, not while picking is blocked (FUN_0045a740), only with mouse-flight unlocked
    // (FUN_004c7270) and before its hold engages (FUN_004c7c60).
    if (NNToolTipWasFedThisFrame())
        return;
    if (hover != nullptr)
        return;
    if (HUDIsMousePickBlocked())
        return;
    if (!IsMouseFlightUnlocked())
        return;
    if (IsMouseFlightHoldThresholdReached())
        return;

    ToolTipHoverInfo info;
    ToolTipHoverInit(&info);
    if (m_HotIndex < 0)
    {
        // The ray object, within radar range, not cloaked; unvisited solars under ~Id.
        CSimple* const ray = m_RayObject;
        if (ray != nullptr)
        {
            bool show = true;
            if (rangeLimited && player != nullptr)
            {
                Vector center;
                float const radius = ray->GetPhysicalRadiusR(center);
                Vector const& playerPos = player->GetPosition();
                Vector offset;
                offset.x = center.x - playerPos.x;
                offset.y = center.y - playerPos.y;
                offset.z = center.z - playerPos.z;
                double const length = std::sqrt((double)offset.x * offset.x +
                                                (double)offset.y * offset.y +
                                                (double)offset.z * offset.z);
                if (std::fabs(length - (double)radius) > (double)rangeLimit)
                    show = false;
            }
            if (!show)
                return;

            bool const fullyCloaked =
                IsObjectClass(ray, CObject::CLASS_EQ_OBJ) &&
                static_cast<CEqObj const*>(static_cast<CObject const*>(ray))->m_CloakPercent >= 1.0f;
            if (!fullyCloaked)
                FeedObjectToolTip(&info, ray, (int)(~ray->m_ID));
        }
    }
    else
    {
        // The bracketed contact (a simple); a solar's known parent stands in, and must itself be
        // a solar; not cloaked; unvisited solars under their id.
        IObjRW* const contact =
            WatchedObject(m_ScanEntries->m_Entries[m_HotIndex]);
        CObject const* target = (contact != nullptr) ? contact->Cobject() : nullptr;
        bool show = target != nullptr && IsObjectClass(target, CObject::CLASS_SIMPLE);
        if (show && IsObjectClass(target, CObject::CLASS_SOLAR))
        {
            CSolar const* const solar = static_cast<CSolar const*>(target);
            if (!solar->GetParentNickname().IsEmpty())
            {
                CClientGameobj* const parent =
                    ClientObjDB_FindObject(solar->GetParentNickname().m_ID, (int)ClientGameobjKind::SOLAR);
                if (parent != nullptr)
                {
                    CObject* const parentObject = CObjectOfGameobj(parent);
                    if (parentObject == nullptr ||
                        !IsObjectClass(parentObject, CObject::CLASS_SOLAR))
                    {
                        show = false;
                    }
                    else
                    {
                        target = parentObject;
                    }
                }
            }
        }
        if (show)
        {
            bool const fullyCloaked =
                IsObjectClass(target, CObject::CLASS_EQ_OBJ) &&
                static_cast<CEqObj const*>(target)->m_CloakPercent >= 1.0f;
            if (!fullyCloaked)
            {
                CSimple const* const simple = static_cast<CSimple const*>(target);
                FeedObjectToolTip(&info, simple, (int)simple->m_ID);
            }
        }
    }
}

namespace
{
    // FUN_004eada0's corner cut: Corner + (Toward - Corner) * Scale. The difference is rounded to
    // floats; x and y are scaled and added in double with one rounding at the store, z is
    // rounded to float after the scale and then added.
    Vector BracketCutPoint(Vector const& corner, Vector const& toward, float scale)
    {
        float const deltaX = toward.x - corner.x;
        float const deltaY = toward.y - corner.y;
        float const deltaZ = toward.z - corner.z;
        Vector out;
        out.x = (float)((double)corner.x +
                                   (double)deltaX * (double)scale);
        out.y = (float)((double)corner.y +
                                   (double)deltaY * (double)scale);
        float const scaledZ = (float)((double)deltaZ * (double)scale);
        out.z = corner.z + scaledZ;
        return out;
    }

    // The one cut (the hostile bracket's first) that rounds all three scaled components to float
    // and adds the corner afterwards (FUN_004d7270, Vector::operator+=).
    Vector BracketCutPointRounded(Vector const& corner, Vector const& toward, float scale)
    {
        float const deltaX = toward.x - corner.x;
        float const deltaY = toward.y - corner.y;
        float const deltaZ = toward.z - corner.z;
        Vector out;
        out.x = (float)((double)deltaX * (double)scale);
        out.y = (float)((double)deltaY * (double)scale);
        out.z = (float)((double)deltaZ * (double)scale);
        out.x = corner.x + out.x;
        out.y = corner.y + out.y;
        out.z = corner.z + out.z;
        return out;
    }

    Vector MakeVector(float x, float y, float z)
    {
        Vector out;
        out = {x, y, z};
        return out;
    }

    // Every FUN_005a2940 call in FUN_004eada0 passes width 2.0f.
    void DrawBracketLine(Vector const& a, Vector const& b, unsigned long color,
                         unsigned long edgeColor)
    {
        Win3DImmedDrawLine(&a, &b, color, edgeColor, 2.0f);
    }
}

void CHUDTargetableObjects::DrawContactBracket(HUDContactRecord const* record,
                                              unsigned long const* color, bool hostile,
                                              bool watchListed)
{
    // FUN_004eada0. Nothing for a radius that equals 0.0 (DAT_005c8ba8; NaN goes on).
    float const radius = record->screenRadius;
    if ((double)radius == 0.0)
        return;

    // The four corners, Screen + (+-R, +-R, 0), named by the signs of their x and y offsets.
    float const negRadius = -radius;
    Vector const& screen = record->screen;
    Vector const cornerNP = MakeVector(screen.x + negRadius, screen.y + radius, screen.z + 0.0f);
    Vector const cornerPP = MakeVector(screen.x + radius, screen.y + radius, screen.z + 0.0f);
    Vector const cornerPN = MakeVector(screen.x + radius, screen.y + negRadius, screen.z + 0.0f);
    Vector const cornerNN = MakeVector(screen.x + negRadius, screen.y + negRadius, screen.z + 0.0f);

    // The arm fraction, 0.2 at a 10-pixel radius falling by 0.15 over the next 90 (DAT_005d8ee8
    // 10, DAT_005d6edc 0.15, DAT_005d8eec 100, DAT_005d043c 0.2).
    double const falloff = ((double)radius - (double)10.0f) *
                           (double)0.15f /
                           ((double)100.0f - (double)10.0f);
    float scale = (float)((double)0.2f - falloff);

    // The RGBA bytes as A:R:G:B and the same with alpha 0.
    unsigned char const* const rgba = reinterpret_cast<unsigned char const*>(color);
    unsigned long edgeColor = ((unsigned long)rgba[0] << 16) |
                              ((unsigned long)rgba[1] << 8) |
                              (unsigned long)rgba[2];
    unsigned long lineColor = ((unsigned long)rgba[3] << 24) | edgeColor;

    if (hostile)
    {
        // The four corners cut off diagonally.
        Vector const cutA = BracketCutPointRounded(cornerNN, cornerPN, scale);
        Vector const cutB = BracketCutPoint(cornerNN, cornerNP, scale);
        DrawBracketLine(cutA, cutB, lineColor, edgeColor);
        Vector const leftLow = cutB;

        Vector const cutC = BracketCutPoint(cornerPP, cornerNP, scale);
        Vector const cutD = BracketCutPoint(cornerPP, cornerPN, scale);
        DrawBracketLine(cutC, cutD, lineColor, edgeColor);
        Vector const rightHigh = MakeVector(cutD.x, cutD.y + 1.0f, cutD.z);      // DAT_005c75dc

        Vector const cutE = BracketCutPoint(cornerPN, cornerNN, scale);
        Vector const cutF = BracketCutPoint(cornerPN, cornerPP, scale);
        DrawBracketLine(cutE, cutF, lineColor, edgeColor);
        Vector const rightLow = cutF;

        Vector const cutG = BracketCutPoint(cornerNP, cornerNN, scale);
        Vector const cutH = BracketCutPoint(cornerNP, cornerPP, scale);
        Vector const leftHigh = MakeVector(cutG.x, cutG.y + 1.0f, cutG.z);
        DrawBracketLine(cutG, cutH, lineColor, edgeColor);

        // A watch-listed hostile also gets the two side bars between the cuts.
        if (watchListed)
        {
            DrawBracketLine(leftLow, leftHigh, lineColor, edgeColor);
            DrawBracketLine(rightLow, rightHigh, lineColor, edgeColor);
        }
    }
    else
    {
        // An angle at each corner -- the arms run from the cut into the
        // corner or from the corner out to the cut, in retail's order.
        DrawBracketLine(BracketCutPoint(cornerNN, cornerPN, scale), cornerNN, lineColor, edgeColor);
        DrawBracketLine(cornerNN, BracketCutPoint(cornerNN, cornerNP, scale), lineColor, edgeColor);
        DrawBracketLine(BracketCutPoint(cornerPP, cornerNP, scale), cornerPP, lineColor, edgeColor);
        DrawBracketLine(cornerPP, BracketCutPoint(cornerPP, cornerPN, scale), lineColor, edgeColor);
        DrawBracketLine(BracketCutPoint(cornerPN, cornerNN, scale), cornerPN, lineColor, edgeColor);
        DrawBracketLine(cornerPN, BracketCutPoint(cornerPN, cornerPP, scale), lineColor, edgeColor);
        DrawBracketLine(BracketCutPoint(cornerNP, cornerNN, scale), cornerNP, lineColor, edgeColor);
        DrawBracketLine(cornerNP, BracketCutPoint(cornerNP, cornerPP, scale), lineColor, edgeColor);
    }

    // The side marks.
    if (record->playerShip != 0)
    {
        // Watch-listed, they are blue.
        if (watchListed)
        {
            lineColor = ((unsigned long)rgba[3] << 24) | 0xff;
            edgeColor = 0xff;
        }

        // Arm = Scale * R; the mark is 2 * Arm wide and its inner ends close in by a quarter of
        // that (DAT_005cbf58 0.25). Width and Inset come from the unrounded double.
        double const armExact = (double)scale * (double)radius;
        scale = (float)armExact;
        float width = (float)(armExact + armExact);
        float const inset = (float)((armExact + armExact) * 0.25);
        float const negArm = -scale;

        // The left mark, bar then its two slants.
        Vector const leftBottom = MakeVector(screen.x + negRadius, negArm + screen.y, screen.z);
        Vector const leftTop = MakeVector(screen.x + negRadius, screen.y + scale, screen.z);
        DrawBracketLine(leftBottom, leftTop, lineColor, edgeColor);
        DrawBracketLine(leftBottom, MakeVector(leftBottom.x + width, leftBottom.y + inset, screen.z),
                        lineColor, edgeColor);
        float const negInset = -inset;
        DrawBracketLine(leftTop, MakeVector(leftTop.x + width, leftTop.y + negInset, screen.z),
                        lineColor, edgeColor);

        // The right mark, mirrored.
        Vector const rightTop = MakeVector(screen.x + radius, screen.y + scale, screen.z);
        Vector const rightBottom = MakeVector(screen.x + radius, negArm + screen.y, screen.z);
        DrawBracketLine(rightBottom, rightTop, lineColor, edgeColor);
        width = -width;
        DrawBracketLine(rightBottom, MakeVector(width + rightBottom.x, rightBottom.y + inset, screen.z),
                        lineColor, edgeColor);
        DrawBracketLine(rightTop, MakeVector(width + rightTop.x, rightTop.y + negInset, screen.z),
                        lineColor, edgeColor);
    }
    else if (watchListed)
    {
        // A watch-listed object's marks close to a point: the slants end Arm in from each bar
        // end, 2 * Arm across (the colours are rebuilt from Color, the same values as above).
        double const armExact = (double)scale * (double)radius;
        scale = (float)armExact;
        float const width = (float)(armExact + armExact);
        float const negArm = -scale;

        Vector const leftTop = MakeVector(negRadius + screen.x, screen.y + scale, screen.z);
        Vector const leftBottom = MakeVector(negRadius + screen.x, negArm + screen.y, screen.z);
        DrawBracketLine(leftBottom, leftTop, lineColor, edgeColor);
        DrawBracketLine(leftBottom, MakeVector(leftBottom.x + width, leftBottom.y + scale, screen.z),
                        lineColor, edgeColor);
        DrawBracketLine(leftTop, MakeVector(leftTop.x + width, leftTop.y + negArm, screen.z),
                        lineColor, edgeColor);

        Vector const rightTop = MakeVector(screen.x + radius, screen.y + scale, screen.z);
        Vector const rightBottom = MakeVector(screen.x + radius, negArm + screen.y, screen.z);
        DrawBracketLine(rightBottom, rightTop, lineColor, edgeColor);
        float const negWidth = -width;
        DrawBracketLine(rightBottom, MakeVector(negWidth + rightBottom.x, rightBottom.y + scale, screen.z),
                        lineColor, edgeColor);
        DrawBracketLine(rightTop, MakeVector(negWidth + rightTop.x, rightTop.y + negArm, screen.z),
                        lineColor, edgeColor);
    }
}

void CHUDTargetableObjects::DrawContactMarkers()
{
    // FUN_004ebf70.
    IObjRW* const player = GetPlayerObjRW();   // FUN_0054baf0
    if (m_Scanner == nullptr || player == nullptr)
        return;
    CShip* const playerShip = static_cast<CShip*>(PlayerObjectOfClass(player, CObject::CLASS_SHIP));
    if (playerShip == nullptr)
        return;

    unsigned targetID = 0;
    IObjRW* const shipTarget = playerShip->GetTarget();
    if (shipTarget != nullptr)
        targetID = shipTarget->GetID();

    // Flat, unlit, blended 2D state.
    Win3DDisable(WIN3D_LIGHTING_CAP);   // FUN_00421ed0
    Win3DDisable(WIN3D_TEXTURE2D);
    Win3DDisable(WIN3D_CULL_FACE);
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DDisable(WIN3D_FOG);
    EngineLightClearRegisteredList();  // FUN_004101e0
    DALib::g_Pipeline->SetRenderState(D3DRS_AMBIENT, -1);   // white
    DALib::g_Pipeline->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);    // none
    Win3DEnable(WIN3D_BLEND);                    // FUN_00421dd0
    Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);   // FUN_004220c0

    // Every scanner entry with a record (the count re-read each pass).
    for (int index = 0; index < m_ScanEntries->m_Count; ++index)
    {
        // A watched object, a record with type bits, not the ship's target and not the best-path
        // waypoint's object.
        CWatchable const* const watched = m_ScanEntries->m_Entries[index].Target();
        if (watched == nullptr)
            continue;
        IObjRW* const contact = ObjRwFromWatchable(watched);
        if (contact == nullptr)
            continue;
        HUDContactRecord const& record = m_Contacts.data()[index];
        if (record.typeFlags == 0)
            continue;
        if (contact->GetID() == targetID)
            continue;
        if (record.isBestPath != 0)
            continue;

        // The idle cyan; with the player in ObjDB bucket 1 its reputation colour (FUN_0045a4e0)
        // and whether the contact is hostile (FUN_0045a490 == -1).
        unsigned long color = g_NNPaletteCyan;
        bool hostile = false;
        if (static_cast<CClientGameobj*>(player)->m_ManagerKind == ClientGameobjKind::SHIP)
        {
            unsigned long reputation = 0;
            HUDReputationColor(&reputation, player, contact);
            color = reputation;
            if (GetAttitudeClass(player, contact) == -1)
                hostile = true;
        }

        // Type 0x10000000 is white.
        unsigned const typeFlags = record.typeFlags;
        unsigned const whiteTypeBit = typeFlags & OBJ_LOOT;
        if (whiteTypeBit != 0)
            color = 0xffffffff;

        unsigned char* const colorBytes = reinterpret_cast<unsigned char*>(&color);
        if (record.hot != 0)
        {
            // The contact under the mouse pulses, unless picking is blocked (FUN_0045a740).
            if (!HUDIsMousePickBlocked())
            {
                unsigned long pulsed = 0;
                NNUIPulseBlendFromARGB(&pulsed, color);   // FUN_00561f20
                color = pulsed;
            }
        }
        else
        {
            // One of HUD_Comm's watched objects is amber.
            if (HUDCommIsWatchedObjectID(contact->GetID()))   // FUN_004cc880
                color = g_NNPaletteAmber;

            // The alpha fades with distance (DAT_005c9804, DAT_005d954c), halved for type
            // 0x10000000 (DAT_005c75e0), clamped to [0, 1] with NaN left as is, and the alpha
            // byte scaled by it (ftol truncates).
            double fade = (double)1.25f -
                          (double)record.distance * (double)0.0004f;
            if (whiteTypeBit != 0)
                fade *= (double)0.5f;
            if (fade < 0.0)
                fade = 0.0;
            else if (fade > 1.0)
                fade = 1.0;
            colorBytes[3] = (unsigned char)(
                (int)((double)(int)colorBytes[3] * fade));
        }

        // The bracket for types 0x107f0000, the best-path object and watch-listed objects.
        if ((typeFlags & (OBJ_SHIP_MASK | OBJ_LOOT)) != 0 || record.isBestPath != 0 || record.watchListed != 0)
            DrawContactBracket(&record, &color, hostile, record.watchListed != 0);

        // An on-screen contact the ship may lead: of types 0x7f0000 only
        // when hostile; of type 0x1000000 only when its own target is the player; of type
        // 0x4000000 always; and only when CShip::get_tgt_lead_fire_pos finds a position.
        if (record.onScreen == 0)
            continue;
        if ((typeFlags & OBJ_SHIP_MASK) != 0)
        {
            if (!hostile)
                continue;
        }
        else if ((typeFlags & OBJ_GUIDED) != 0)
        {
            IObjRW* contactTarget = nullptr;
            contact->GetTarget(contactTarget);
            if (contactTarget == nullptr)
                continue;
            if (contactTarget->GetID() != player->GetID())
                continue;
        }
        else if ((typeFlags & OBJ_MINE) == 0)
        {
            continue;
        }
        Vector lead;
        if (!playerShip->GetTgtLeadFirePos(contact, lead))
            continue;

        // The marker: a watcher on the contact (retail goes through a stack watcher it then
        // releases), the lead position and its projection through the listener camera. Retail
        // projects into an uninitialised stack vector and does not test the result (a failed
        // Project writes nothing); the port starts it at zero.
        Vector leadScreen;
        leadScreen = {0.0f, 0.0f, 0.0f};
        ICamera* const camera = GetClientSoundListenerObject();   // FUN_0040f130
        camera->ProjectVec(&leadScreen, &lead);
        m_LeadMarkers.emplace_back();
        HUDLeadMarker& marker = m_LeadMarkers.back();
        marker.target.Set(contact);
        marker.leadWorld = lead;
        marker.leadScreen = leadScreen;
    }
}

namespace
{
    // FUN_004ee260's label point (inlined three times): a screen point onto the Win3D camera's
    // near plane (DAT_0067dbf8; each coordinate rounded to float), then scaled by -1.0 / z
    // (DAT_005d5060) to depth 1. ScreenY arrives as an unrounded double.
    Vector ReticleLabelPoint(double screenX, double screenY)
    {
        CSpaceCamera const* const ui = Win3DGetCamera();
        float const x = (float)(
            (screenX - (double)ui->m_ScreenCenterX) *
            ((double)ui->m_ZNear / (double)ui->m_XScale));
        float const y = (float)(
            (screenY - (double)ui->m_ScreenCenterY) *
            ((double)ui->m_ZNear / (double)ui->m_YScale));
        float const z = -ui->m_ZNear;
        double const scale = -1.0 / (double)z;
        Vector out;
        out.x = (float)((double)x * scale);
        out.y = (float)((double)y * scale);
        out.z = (float)(scale * (double)z);
        return out;
    }

    // The label draw FUN_004ee260 inlines three times: the range text control's Font::String
    // (FUN_0058a5d0 / FUN_0058a5e0) is swapped for Label for one draw, then put back.
    void DrawReticleLabel(CWinControl* textControl, FontString* label, Vector const& point)
    {
        CNNTextControl* const text = static_cast<CNNTextControl*>(textControl);
        FontString* const saved = text->m_FontString;
        text->m_FontString = label;
        text->SetProperty(WIN_PROP_POSITION, reinterpret_cast<uintptr_t>(&point), 0);
        text->Draw();
        text->m_FontString = saved;
    }

    // All three components equal (ordered; NaN is never equal).
    bool SameWorldPosition(Vector const& a, Vector const& b)
    {
        return a.x == b.x && a.y == b.y && a.z == b.z;
    }
}

void CHUDTargetableObjects::DrawWaypointMarker(HUDContactRecord const* record,
                                              unsigned long const* color, int /*Unused*/)
{
    // FUN_004ebde0. The midpoints of the four edges.
    float const radius = record->screenRadius;
    Vector const& screen = record->screen;
    float const negRadius = -radius;
    Vector const top = MakeVector(screen.x, screen.y + radius, screen.z);
    Vector const right = MakeVector(screen.x + radius, screen.y, screen.z);
    Vector const bottom = MakeVector(screen.x, negRadius + screen.y, screen.z);
    Vector const left = MakeVector(negRadius + screen.x, screen.y, screen.z);

    // RGBA -> A:R:G:B and R:G:B.
    unsigned char const* const rgba = reinterpret_cast<unsigned char const*>(color);
    unsigned long const edgeColor = ((unsigned long)rgba[0] << 16) |
                                    ((unsigned long)rgba[1] << 8) |
                                    (unsigned long)rgba[2];
    unsigned long const lineColor = ((unsigned long)rgba[3] << 24) | edgeColor;
    DrawBracketLine(top, right, lineColor, edgeColor);
    DrawBracketLine(right, bottom, lineColor, edgeColor);
    DrawBracketLine(bottom, left, lineColor, edgeColor);
    DrawBracketLine(left, top, lineColor, edgeColor);
}

void CHUDTargetableObjects::DrawTargetReticle()
{
    // FUN_004ee260. The range text shown for the draws below, the forced pick cleared, the Win3D
    // camera applied (FUN_00422950).
    m_ReticleRangeText->Show();
    g_HUDPickOverrideID = 0;
    Win3DApplyCamera(AsCamera(Win3DGetCamera()));
    bool targetIsBestPath = false;
    bool targetSeen = false;
    bool targetIsWaypoint = false;   // either waypoint

    // Without a scanner or a player the text is hidden again; without a player ship nothing
    // else happens -- not even that.
    IObjRW* const player = GetPlayerObjRW();   // FUN_0054baf0
    if (m_Scanner == nullptr || player == nullptr)
    {
        m_ReticleRangeText->Hide();
        return;
    }
    CShip* const playerShip = static_cast<CShip*>(PlayerObjectOfClass(player, CObject::CLASS_SHIP));
    if (playerShip == nullptr)
        return;

    // The ship's target (its id restarts the select pulse when it changes), and whether it sits
    // exactly on the nav waypoint or the best-path waypoint.
    unsigned targetID = 0;
    bool waypointDone = false;
    IObjRW* const target = playerShip->GetTarget();
    if (target != nullptr)
    {
        targetID = target->GetID();
        if (m_LastTargetID != targetID)
        {
            m_SelectPulse = 0.0f;
            m_LastTargetID = targetID;
        }
        if (m_WaypointRecord.valid != 0 &&
            SameWorldPosition(target->GetPosition(), m_WaypointRecord.world))
        {
            waypointDone = true;
            targetSeen = true;
            targetIsWaypoint = true;
        }
        if (m_BestPathRecord.valid != 0 &&
            SameWorldPosition(target->GetPosition(), m_BestPathRecord.world))
        {
            targetIsBestPath = true;
            targetSeen = true;
            targetIsWaypoint = true;
        }
    }
    else
    {
        m_LastTargetID = 0;
    }

    // The nav waypoint (unless it is the target): on screen its diamond
    // (DAT_00679b80) and label 1.1 radii above, else its edge arrow.
    if (!waypointDone && m_WaypointRecord.valid != 0)
    {
        if (m_WaypointRecord.onScreen != 0)
        {
            DrawWaypointMarker(&m_WaypointRecord, &g_NNPaletteViolet, 0);
            double const labelY = (double)m_WaypointRecord.screen.y -
                                  (double)m_WaypointRecord.screenRadius * 1.1;   // DAT_005d9618
            Vector const point =
                ReticleLabelPoint((double)m_WaypointRecord.screen.x, labelY);
            DrawReticleLabel(m_ReticleRangeText, &m_WaypointLabel, point);
        }
        else
        {
            DrawWaypointArrow(&m_WaypointRecord);
        }
    }

    // The best-path waypoint the same way (unless it is the target).
    if (!targetIsBestPath && m_BestPathRecord.valid != 0)
    {
        if (m_BestPathRecord.onScreen != 0)
        {
            DrawWaypointMarker(&m_BestPathRecord, &g_NNPaletteViolet, 1);
            double const labelY = (double)m_BestPathRecord.screen.y -
                                  (double)m_BestPathRecord.screenRadius * 1.1;
            Vector const point =
                ReticleLabelPoint((double)m_BestPathRecord.screen.x, labelY);
            DrawReticleLabel(m_ReticleRangeText, &m_BestPathLabel, point);
        }
        else
        {
            DrawWaypointArrow(&m_BestPathRecord);
        }
    }

    // Every scanner entry (the count re-read each pass).
    for (int index = 0; index < m_ScanEntries->m_Count; ++index)
    {
        CWatchable const* const watched = m_ScanEntries->m_Entries[index].Target();
        IObjRW* const contact =
            (watched != nullptr) ? ObjRwFromWatchable(watched) : nullptr;
        HUDContactRecord const& record = m_Contacts.data()[index];
        if (contact == nullptr)
            continue;
        bool const isTarget = contact->GetID() == targetID;
        if (isTarget)
            targetSeen = true;

        // Off screen, its edge arrow (retail compares the id again).
        if (record.onScreen == 0)
        {
            DrawOffScreenContact(contact, &record, contact->GetID() == targetID);
            continue;
        }
        // The target on screen gets its reticle, unless it is a waypoint (drawn after the loop).
        if (isTarget)
        {
            if (!targetIsWaypoint)
                DrawOnScreenTarget(contact, &record);
            continue;
        }

        // A player ship nearer than 3000 (DAT_005d95a8; ordered "below" only) gets its name label
        // 2 pixels above its bracket.
        if (record.playerShip == 0)
            continue;
        if (!(record.distance < 3000.0f))
            continue;
        double const labelY = (double)record.screen.y -
                              (double)record.screenRadius -
                              (double)2.0f;   // DAT_005d55b4
        Vector const point = ReticleLabelPoint((double)record.screen.x, labelY);
        CObject const* const object = contact->Cobject();
        if (object == nullptr || !IsObjectClass(object, CObject::CLASS_SHIP))
            continue;
        CShip const* const ship = static_cast<CShip const*>(object);

        // The label cache, keyed by the ship's id. A new entry gets "<faction short name> <pilot
        // name>" in the PlayerName font at 0.171.
        unsigned const key = ship->m_ID;
        std::map<unsigned, HUDNameLabel>::iterator it = m_NameLabels.find(key);   // FUN_00432240
        if (it == m_NameLabels.end())
        {
            // Retail inserts a copy of a fresh stack Font::String (FUN_004f2910 / FUN_004f2a80)
            // and looks the key up again; the port constructs the node's string fresh.
            m_NameLabels.emplace(std::piecewise_construct, std::forward_as_tuple(key),
                               std::forward_as_tuple());
            it = m_NameLabels.find(key);
            FontString* const label = &it->second.text;

            // The faction short name of the ship's vibe, unless the affiliation query fails or
            // the ids is 0, -1, 0x30386 or 0x303b8; a lone space is dropped, anything else is
            // followed by " - ".
            unsigned shortNameIDs = 0;
            int const vibe = (int)static_cast<CEqObj const*>(ship)->m_VibeID;
            unsigned affiliation = 0;
            if (Reputation::Vibe::GetAffiliation(vibe, affiliation, false) == 0)
                shortNameIDs = Reputation::GetShortName(affiliation);
            wchar_t text[0x100];
            text[0] = 0;
            if (shortNameIDs != 0 && shortNameIDs != 0xffffffff && shortNameIDs != 0x30386 &&
                shortNameIDs != 0x303b8)
            {
                wchar_t faction[0x80];
                if (GetIDsStringWWithRawFallback(shortNameIDs, faction, 0x80) == 0)   // FUN_004347e0
                    faction[0] = 0;
                if (wcslen(faction) > 1 || faction[0] != L' ')
                {
                    wcscat(text, faction);
                    wcscat(text, L" - "); // DAT_005d01f4
                }
            }
            wcscat(text, ship->GetPilotName());

            label->SetFont(m_PlayerNameFont);   // inlined FUN_004ea670
            label->SetScale(0.171f, -1.0f);   // DAT_005d8f0c
            label->SetText(text);
        }

        DrawReticleLabel(m_ReticleRangeText, &it->second.text, point);
    }

    // The target is drawn here unless the scan already drew it (seen and not a waypoint).
    if (targetSeen && !targetIsWaypoint)
    {
        m_ReticleRangeText->Hide();
        return;
    }

    // A fresh record for the ship's target; the watch-list byte only for types 0x107ffdff.
    IObjRW* const shipTarget = playerShip->GetTarget();
    if (shipTarget == nullptr)
    {
        m_ReticleRangeText->Hide();
        return;
    }
    HUDContactRecord targetRecord;
    std::memset(&targetRecord, 0, sizeof(targetRecord));
    targetRecord.valid = 1;
    shipTarget->GetType(targetRecord.typeFlags);
    targetRecord.world = shipTarget->GetPosition();
    if ((targetRecord.typeFlags & (OBJ_SOLAR_NO_WAYPOINT_MASK | OBJ_SHIP_MASK | OBJ_LOOT)) != 0)
    {
        CClientGameobj* const gameobj = ClientObjDB_FindObject(shipTarget->GetID(), 0);   // FUN_005416c0
        if (gameobj != nullptr)
            targetRecord.watchListed = gameobj->m_WatchListed;
    }
    CObject const* const targetObject = shipTarget->Cobject();
    if (targetObject != nullptr &&
        IsObjectClass(targetObject, CObject::CLASS_SHIP) &&
        static_cast<CShip const*>(targetObject)->m_IsPlayer != 0)
    {
        targetRecord.playerShip = 1;
    }

    // The screen radius and distance land in locals that are copied into the record only on the
    // paths below (retail reuses the radius's own stack slot for the screen radius).
    Vector const center = shipTarget->GetCenterOfMass();
    Vector partCenter;
    float projectedRadius = shipTarget->Cobject()->GetPhysicalRadiusR(partCenter);
    float distance = 0.0f;
    Vector screen;
    bool const onScreen =
        ProjectContact(&center, projectedRadius, &screen, &projectedRadius, &distance);

    // On screen the record takes the projection, radius and distance, off screen only the
    // distance.
    if (onScreen)
    {
        targetRecord.screen = screen;
        targetRecord.screenRadius = projectedRadius;
    }
    targetRecord.distance = distance;
    targetRecord.isBestPath = (unsigned char)(
        (m_BestPathRecord.valid != 0 &&
         SameWorldPosition(shipTarget->GetPosition(), m_BestPathRecord.world)) ? 1 : 0);
    targetRecord.isWaypoint = (unsigned char)(
        (m_WaypointRecord.valid != 0 &&
         SameWorldPosition(shipTarget->GetPosition(), m_WaypointRecord.world)) ? 1 : 0);
    if (onScreen)
        DrawOnScreenTarget(shipTarget, &targetRecord);
    else
        DrawOffScreenContact(shipTarget, &targetRecord, true);

    m_ReticleRangeText->Hide();
}

void CHUDTargetableObjects::DrawWaypointArrow(HUDContactRecord const* record)
{
    // FUN_004f0620. FUN_0054baf0's result is not used.
    GetPlayerObjRW();

    // The waypoint in the listener camera's frame: its orientation and position (read as one
    // transform) inverted onto World by DAT_00674b6c.
    ICamera* const listener = GetClientSoundListenerObject();   // FUN_0040f130
    const float* const frame = (const float*)listener->GetOrientation();
    if (g_HUDObjectsMath == nullptr)
        g_HUDObjectsMath = Acquire3DMathEngine();   // FUN_005b73e0
    Vector local;
    g_HUDObjectsMath->InverseTransform(local, *reinterpret_cast<Transform const*>(frame),
                                       record->world);

    // Retail also builds this rotation product and copies it next to the arrow position; nothing
    // reads that copy.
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
    Matrix arrowOrientation;
    g_HUDObjectsMath->MulMatrix(arrowOrientation, look,
                                rotation);

    // The arrow sits where the direction leaves the view, at depth -1.3 (DAT_005d8f04): through
    // a side edge when |y| * aspect is below |x| (ordered), at x = +-tan(HalfFovX deg) * 1.3 *
    // 0.945 (DAT_005c77f4 deg to rad, DAT_005d9654) with y on the line (negative unless x > 0,
    // NaN included); otherwise through the top or bottom at y = +-tan(FovY deg) * 1.3 * 0.945
    // with x on the line.
    CSpaceCamera const* const ui = Win3DGetCamera();
    double const absX = std::fabs((double)local.x);
    double const absYAspect =
        std::fabs((double)local.y) * (double)ui->m_Aspect;   // DAT_0067dc98
    Vector arrowPos;
    arrowPos.z = -1.3f;
    if (absYAspect < absX)
    {
        double edge = std::tan((double)ui->m_HalfFovXDeg *
                               (double)0.0174533f) *   // DAT_0067dc90
                      (double)(-(-1.3f)) * (double)0.945f;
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
        double edge = std::tan((double)ui->m_FovYDeg *
                               (double)0.0174533f) *   // DAT_0067dc94
                      (double)(-(-1.3f)) * (double)0.945f;
        if (!(local.y > 0.0f))
            edge = -edge;
        arrowPos.y = (float)edge;
        arrowPos.x = (float)(
            (double)arrowPos.y /
            ((double)local.y / (double)local.x));
    }

    // With both waypoint tiles, the background and the arrow (FUN_00559900).
    if (m_WaypointArrow != nullptr && m_WaypointArrowBackground != nullptr)
    {
        unsigned char const backgroundRGBA[4] = {0x0c, 0x3e, 0x7a, 0xff};
        unsigned long const arrowRGBA = g_NNPaletteViolet;
        NNMontageDrawTileAt(m_WaypointArrowBackground, &arrowPos.x, backgroundRGBA, 0.06f, 0, 0.0f);
        NNMontageDrawTileAt(m_WaypointArrow, &arrowPos.x,
                            reinterpret_cast<unsigned char const*>(&arrowRGBA), 0.06f, 0, 0.0f);
    }

    // The arrow's point through the Win3D camera; when the cursor lies within the pick radius of
    // it (DAT_005c7500, DAT_005d9650; "farther" or NaN leaves), the record becomes the hover pick
    // and the forced pick is cleared.
    float screenX = 0.0f;
    float screenY = 0.0f;
    float screenZ = 0.0f;
    if ((AsCamera(Win3DGetCamera())->Project(&screenX, &screenY, &screenZ, &arrowPos) & 0xff) == 0)
        return;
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
    double const pickRadius = (double)(-1.0f) / (double)(-1.3f) *
                              (double)0.02733f / (double)ui->m_ZNear *
                              (double)ui->m_ZNear * (double)ui->m_XScale;
    if (!(pickRadius >= cursorDistance))
        return;
    g_HUDHoverRecord = record;
    g_HUDPickOverrideID = 0;
}

namespace
{
    // DAT_00674b54..DAT_00674b5c -- a zero vector (static initialiser LAB_004e8000). Its only
    // readers are FUN_004ef030's two FUN_004eef50 calls, which pass its address as an argument
    // FUN_004eef50 never reads.
    Vector const HUD_ZERO_VECTOR = MakeVector(0.0f, 0.0f, 0.0f);

    // One reticle bar (inlined eight times): four vertices in the
    // reticle's x / y plane at z = 0 -- Left/Bottom, Right/Bottom, Right/Top, Left/Top, Right
    // being Fraction * Width + Left for a fill (bFill), else Left + Width.
    void EmitReticleBarQuad(HUDMeshRect const& rect, float fraction, bool fill)
    {
        float right;
        if (fill)
            right = (float)((double)fraction * (double)rect.width +
                                       (double)rect.left);
        else
            right = (float)((double)rect.left +
                                       (double)rect.width);
        Win3DVertex3f(rect.left, rect.bottom, 0.0f);   // FUN_00421cc0
        Win3DVertex3f(right, rect.bottom, 0.0f);
        Win3DVertex3f(right, rect.top, 0.0f);
        Win3DVertex3f(rect.left, rect.top, 0.0f);
    }

    // FUN_00421b70 with a palette colour's R, G, B bytes (whole, or each * 3 / 4 as a signed
    // division) and alpha 0xff.
    void SetReticleBarColor(unsigned long argb, bool dimmed)
    {
        unsigned char const* const bytes = reinterpret_cast<unsigned char const*>(&argb);
        if (dimmed)
        {
            Win3DColor4Ub(static_cast<unsigned char>((static_cast<int>(bytes[0]) * 3) / 4),
                          static_cast<unsigned char>((static_cast<int>(bytes[1]) * 3) / 4),
                          static_cast<unsigned char>((static_cast<int>(bytes[2]) * 3) / 4), 0xff);
        }
        else
        {
            Win3DColor4Ub(bytes[0], bytes[1], bytes[2], 0xff);
        }
    }

    // A copy of P with its y replaced -- the label points of FUN_004ef030 all keep x / z.
    Vector WithY(Vector const& p, float y)
    {
        return MakeVector(p.x, y, p.z);
    }
}

void CHUDTargetableObjects::DrawRangeLabel(void const* /*Unused1*/, float radius,
                                          HUDContactRecord const* /*Unused3*/, int distance,
                                          Vector const* point)
{
    // FUN_004eef50. With Radius > 0 (ordered) the distance to the surface, truncated, a negative
    // one read as 0.
    int range = distance;
    if (radius > 0.0f)
    {
        range = (int)((double)distance - (double)radius);
        if (range < 0)
            range = 0;
    }

    // Metres up to 2000, else kilometres with one decimal (signed divisions).
    char text[0x100];
    if (range <= 2000)
        sprintf(text, "%d M", range);                                // DAT_005d9628
    else
        sprintf(text, "%d.%d K", range / 1000, (range % 1000) / 100); // s_%d.%d_K_005d9620

    // FUN_0058a580: Text goes through a Font::NumberString as a printf format.
    m_ReticleRangeText->SetNumberText(text);

    m_ReticleRangeText->SetProperty(WIN_PROP_POSITION, reinterpret_cast<uintptr_t>(point), 0);
    m_ReticleRangeText->Draw();
}

void CHUDTargetableObjects::DrawOnScreenTarget(IObjRW* object, HUDContactRecord const* record)
{
    // FUN_004ef030. A ship-typed record (0x7f0000) needs a ship CObject whose vibe has an
    // affiliation.
    unsigned typeBits = record->typeFlags;
    if ((typeBits & OBJ_SHIP_MASK) != 0)
    {
        CObject const* const shipObject = object->Cobject();
        if (shipObject == nullptr)
            return;
        if (!IsObjectClass(shipObject, CObject::CLASS_SHIP))
            return;
        int const vibe = static_cast<int>(static_cast<CEqObj const*>(shipObject)->m_VibeID);
        unsigned affiliation = 0;
        if (Reputation::Vibe::GetAffiliation(vibe, affiliation, false) != 0)
            return;
    }

    // The HUD waypoint's object counts as a waypoint (type 0x200).
    bool waypointObject = false;
    if (HUDIsWaypointObjectID(object->GetID()))   // FUN_004d4220
    {
        typeBits = OBJ_WAYPOINT;
        waypointObject = true;
    }
    IObjRW* const player = GetPlayerObjRW();
    bool const watched = HUDCommIsWatchedObjectID(object->GetID());
    bool const hat = record->watchListed != 0 || record->isBestPath != 0;

    // The reticle scale from the bracket size (DAT_005d8eec, DAT_005c89b8, DAT_005cbf58); the
    // corner and hat offsets at rest.
    float scale = (float)(
        1.0 - (1.0 - (double)record->screenRadius / (double)100.0f) * 0.25);
    float cornerX = 0.08f;
    float cornerY = 0.05f;
    float cornerZ = 0.0f;
    float hatX = 0.091f;
    float hatY = 0.0f;
    float hatZ = 0.0f;

    // For 0.3 s after a target change (DAT_005d8f08; ordered "below") the select pulse: the lock
    // sound on its first frame, the pulse advanced by the frame time (FUN_0042d680); while the
    // unrounded fraction is below 1 the scale eases in from 0.25 (only when above it) and both
    // offsets grow with the fraction (DAT_005cb890, DAT_005cb88c, DAT_005d964c; the zero
    // components become 0 * fraction).
    if (m_SelectPulse < 0.3f)
    {
        if (m_SelectPulse == 0.0f)
            PlayOrRewindUISoundSlot(UI_SOUND_TARGET_EXPAND_BRACKETS);
        double const pulse = GetClientFrameTimeCapped() + (double)m_SelectPulse;
        m_SelectPulse = (float)pulse;
        double const fraction = pulse / (double)0.3f;
        if (fraction < 1.0)
        {
            if (scale > 0.25f)
                scale = (float)(((double)scale - (double)0.25f) *
                                               fraction +
                                           (double)0.25f);
            cornerX = (float)((double)0.08f * fraction);
            cornerY = (float)((double)0.05f * fraction);
            float const zero = (float)((double)0.0f * fraction);
            cornerZ = zero;
            hatX = (float)(fraction * (double)0.091f);
            hatY = zero;
            hatZ = zero;
        }
    }

    // The bracket centre on the Win3D camera's near plane, scaled to depth 1.
    Vector const p = ReticleLabelPoint((double)record->screen.x,
                                       (double)record->screen.y);

    // The reticle transform -- the identity scaled by Scale at P.
    Transform reticle;
    for (int row = 0; row < 3; ++row)
    {
        for (int column = 0; column < 3; ++column)
            reticle.rotation.e[row][column] = (row == column) ? 1.0f : 0.0f;
    }
    if (g_HUDObjectsMath == nullptr)
        g_HUDObjectsMath = Acquire3DMathEngine();   // FUN_005b73e0
    g_HUDObjectsMath->Scale(reticle.rotation, reticle.rotation, scale);
    reticle.translation = p;

    // Violet for a waypoint or the best-path object, else the marker colour; the HUD_Comm
    // speaker amber over either.
    bool const waypoint = (typeBits & OBJ_WAYPOINT) != 0;
    unsigned long color;
    if (waypoint || record->isBestPath != 0)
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
    unsigned char const* const colorRGBA = reinterpret_cast<unsigned char const*>(&color);

    if (!waypoint)
    {
        // The four corners at Scale * 0.04 (DAT_005d845c), unturned: +x+y mirrored (mode 1),
        // -x-y flipped (2), -x+y plain (0), +x-y both (3).
        if (m_CurrentTargetCorner != nullptr)
        {
            float const size = (float)((double)scale * (double)0.04f);
            float const negCornerX = -cornerX;
            Vector const topRight = MakeVector(cornerX + p.x, cornerY + p.y, cornerZ + p.z);
            NNMontageDrawTileAt(m_CurrentTargetCorner, &topRight.x, colorRGBA, size, 1, 0.0f);
            Vector const bottomLeft = MakeVector(p.x - cornerX, p.y - cornerY, p.z - cornerZ);
            NNMontageDrawTileAt(m_CurrentTargetCorner, &bottomLeft.x, colorRGBA, size, 2, 0.0f);
            Vector const topLeft = MakeVector(p.x + negCornerX, p.y + cornerY, p.z + cornerZ);
            NNMontageDrawTileAt(m_CurrentTargetCorner, &topLeft.x, colorRGBA, size, 0, 0.0f);
            Vector const bottomRight = MakeVector(p.x - negCornerX, p.y - cornerY, p.z - cornerZ);
            NNMontageDrawTileAt(m_CurrentTargetCorner, &bottomRight.x, colorRGBA, size, 3, 0.0f);
        }
    }
    else if (m_WaypointTarget != nullptr)
    {
        // The waypoint tile at Scale * 0.25, its alpha from the centre distance (DAT_005cfc9c,
        // DAT_005c99c8, DAT_005d9648, DAT_005d9640, DAT_005c75d8); the fade is clamped to [0, 1]
        // with NaN left as is, and the alpha truncated.
        float const size = (float)((double)scale * (double)0.25f);
        double fade = ((double)p.y * (double)p.y +
                       (double)p.x * (double)p.x) *
                          (double)4.0f -
                      (double)0.01f;
        fade = fade * (double)3.44828f;
        if (fade > 1.0)
            fade = 1.0;
        else if (fade < 0.0)
            fade = 0.0;
        int const alpha = (int)((1.0 - fade) * 150.0 + fade * (double)255.0f);
        unsigned long waypointColor = color;
        reinterpret_cast<unsigned char*>(&waypointColor)[3] = static_cast<unsigned char>(alpha);
        NNMontageDrawTileAt(m_WaypointTarget, &p.x,
                            reinterpret_cast<unsigned char const*>(&waypointColor), size, 0, 0.0f);
    }

    // The hat for a watch-listed / best-path non-waypoint: P - H plain, H + P mirrored. The tile
    // is not tested here (FUN_00559900 answers false for a null one).
    if (hat && !waypoint)
    {
        Vector const hatLeft = MakeVector(p.x - hatX, p.y - hatY, p.z - hatZ);
        NNMontageDrawTileAt(m_CurrentTargetHat, &hatLeft.x, colorRGBA, 0.04f, 0, 0.0f);
        Vector const hatRight = MakeVector(hatX + p.x, hatY + p.y, hatZ + p.z);
        NNMontageDrawTileAt(m_CurrentTargetHat, &hatRight.x, colorRGBA, 0.04f, 1, 0.0f);
    }

    // The health bar for a CSimple unless it is a solar with a non-destructible archetype or its
    // TypeBits have 1 / 2.
    CObject const* const barObject = object->Cobject();
    bool healthBar = false;
    if (barObject != nullptr && IsObjectClass(barObject, CObject::CLASS_SIMPLE))
    {
        unsigned const classValue = static_cast<unsigned>(barObject->m_ObjectClass);
        bool indestructible = false;
        if ((classValue & CObject::CLASS_SOLAR) == CObject::CLASS_SOLAR && barObject->m_Archetype != nullptr &&
            !static_cast<Archetype::CSolarArchetype const*>(barObject->m_Archetype)->m_Destructible)
        {
            indestructible = true;
        }
        if (!indestructible && (static_cast<CSimple const*>(barObject)->m_TypeBits & (OBJ_MOON | OBJ_PLANET)) == 0)
            healthBar = true;
    }

    // Relative health, and for a CEqObj the shield (FUN_004d4b50) with its fraction only above a
    // positive maximum (ordered).
    bool shieldActive = false;
    CSimple const* simple = static_cast<CSimple const*>(object->Cobject());
    if (simple != nullptr && !IsObjectClass(simple, CObject::CLASS_SIMPLE))
        simple = nullptr;
    float health = 0.0f;
    float shieldFraction = 0.0f;
    if (simple != nullptr)
    {
        health = simple->GetRelativeHealth();
        if (IsObjectClass(simple, CObject::CLASS_EQ_OBJ))
        {
            float shieldMax = 0.0f;
            float shieldCur = 0.0f;
            HUDSampleShieldHitPoints(const_cast<CEqObj*>(static_cast<CEqObj const*>(simple)),
                                     &shieldMax, &shieldCur, &shieldActive);
            if (shieldMax > 0.0f)
                shieldFraction = (float)((double)shieldCur /
                                                    (double)shieldMax);
        }
    }

    // A waypoint's bars sit 0.003 right (DAT_005d3e90) and 0.04 down.
    if (waypoint)
    {
        reticle.translation.x = (float)((double)reticle.translation.x +
                                                   (double)0.003f);
        reticle.translation.y = (float)((double)reticle.translation.y -
                                                   (double)0.04f);
    }

    // The reticle transform times the Win3D camera's (DAT_0067dbfc), copied (FUN_00406880) and
    // bound as the model-view (FUN_00422690); quads, opaque black.
    if (g_HUDObjectsMath == nullptr)
        g_HUDObjectsMath = Acquire3DMathEngine();
    Transform combined;
    g_HUDObjectsMath->MulTransform(
        combined, reticle, Win3DGetCamera()->m_WorldXform);
    Transform const modelView = combined;
    Win3DBindModelview(nullptr, &modelView);
    Win3DBegin(WIN3D_QUADS);          // FUN_00421670
    Win3DColor4Ub(0, 0, 0, 0xff);     // FUN_00421b70

    // The black backs.
    if (healthBar)
        EmitReticleBarQuad(m_ReticleHealthRect, 0.0f, false);
    if (shieldActive)
        EmitReticleBarQuad(m_ReticleShieldsRect, 0.0f, false);

    // The fills, health red and shield blue, each only above 0 (ordered).
    if (healthBar && health > 0.0f)
    {
        SetReticleBarColor(g_NNPaletteRed, false);
        EmitReticleBarQuad(m_ReticleHealthRect, health, true);
    }
    if (shieldActive && shieldFraction > 0.0f)
    {
        SetReticleBarColor(g_NNPaletteBlue, false);
        EmitReticleBarQuad(m_ReticleShieldsRect, shieldFraction, true);
    }
    Win3DEnd();   // FUN_00421690

    // Each bar's frame, a line loop at 3/4 of its colour.
    if (healthBar)
    {
        Win3DBegin(WIN3D_LINE_LOOP);
        SetReticleBarColor(g_NNPaletteRed, true);
        EmitReticleBarQuad(m_ReticleHealthRect, 0.0f, false);
        Win3DEnd();
    }
    if (shieldActive)
    {
        Win3DBegin(WIN3D_LINE_LOOP);
        SetReticleBarColor(g_NNPaletteBlue, true);
        EmitReticleBarQuad(m_ReticleShieldsRect, 0.0f, false);
        Win3DEnd();
    }

    // A waypoint record (the record's own type 0x200) gets the range at 0.4 of the reticle
    // height (DAT_005d9638) and the waypoint / best-path caption at 0.8 (DAT_005d8d40), both
    // scaled, above P -- and nothing else.
    unsigned const recordType = record->typeFlags;
    double const reticleHeight = (double)m_ReticleRect.top;
    double const reticleWidth = (double)m_ReticleRect.width;
    if ((recordType & OBJ_WAYPOINT) != 0)
    {
        Vector const rangePoint = WithY(
            p, (float)(reticleHeight * (double)0.4f * (double)scale +
                                  (double)p.y));
        DrawRangeLabel(&HUD_ZERO_VECTOR, 0.0f, record, (int)record->distance,
                       &rangePoint);
        Vector const captionPoint = WithY(
            p, (float)(reticleHeight * (double)0.8f * (double)scale +
                                  (double)p.y));
        DrawReticleLabel(m_ReticleRangeText,
                         (record->isWaypoint != 0) ? &m_WaypointLabel : &m_BestPathLabel, captionPoint);
        return;
    }

    // The range at (0.5 - 0.1) of the height (DAT_005c75e0, DAT_005c7720), measured to the
    // surface (radius 0 without a CObject).
    Vector const rangePoint = WithY(
        p, (float)((reticleHeight * (double)0.5f - reticleHeight * 0.1) *
                                  (double)scale +
                              (double)p.y));
    float radius = 0.0f;
    if (object->Cobject() != nullptr)
    {
        Vector radiusCenter;
        radius = object->Cobject()->GetPhysicalRadiusR(radiusCenter);
    }
    DrawRangeLabel(&HUD_ZERO_VECTOR, radius, record, (int)record->distance,
                   &rangePoint);

    // The ship behind the object and whether a player owns it.
    CObject const* const shipObject = object->Cobject();
    CShip const* ship = nullptr;
    if (shipObject != nullptr && IsObjectClass(shipObject, CObject::CLASS_SHIP))
        ship = static_cast<CShip const*>(shipObject);
    HUDWideText caption;   // retail frees the buffer on the way out under SEH
    caption.m_Text = nullptr;
    caption.m_Capacity = 0;
    bool const playerOwned =
        ship != nullptr && static_cast<CSimple const*>(ship)->m_OwnerPlayer != 0;
    FontString* const captionText = playerOwned ? &m_TargetInfoText : &m_TargetNameText;

    if (simple != nullptr)
    {
        // The cache keys -- loot units (1 unless CLoot), visited (0 for an unvisited solar,
        // FUN_004d4c70).
        int lootUnits = 1;
        if (IsObjectClass(simple, CObject::CLASS_LOOT))
            lootUnits = static_cast<int>(static_cast<CLoot const*>(simple)->m_Units);
        int visited = 1;
        if (HUDIsUnvisitedSolar(simple))
            visited = 0;
        bool const type80 = (simple->m_TypeBits & OBJ_TRADELANE_RING) != 0;
        bool const type40 = (simple->m_TypeBits & OBJ_JUMP_GATE) != 0;

        // Rebuild the caption unless the cache matches.
        if (m_NameCacheSimpleID != simple->m_ID || m_NameCacheLootUnits != lootUnits ||
            m_NameCacheVisited != visited)
        {
            // Mode 1 (with the location line) for a ship, a docked CEqObj, or TypeBits 0x80 /
            // 0x40; FUN_004e8100 without the short name.
            bool const docked = IsObjectClass(simple, CObject::CLASS_EQ_OBJ) &&
                                 static_cast<CEqObj const*>(simple)->m_DockingBaseID != 0;
            int const mode =
                (ship != nullptr || docked || type80 || type40) ? CAPTION_LOCATION : CAPTION_NAME;
            if (HUDBuildObjectCaption(simple, &caption, mode, false))
            {
                // An unvisited non-ship shows its type caption (FUN_004d4d50); a visited one its
                // caption; a ship "<faction short name> - " (as DrawTargetReticle's labels) and
                // its caption.
                wchar_t text[0xf8];
                text[0] = 0;
                if (ship == nullptr)
                {
                    if (visited == 0)
                    {
                        wchar_t typeText[0x80];
                        if (GetIDsStringWWithRawFallback(HUDObjectTypeIDs(simple), typeText, 0x80) == 0)
                            typeText[0] = 0;
                        wcscpy(text, typeText);
                    }
                    else
                    {
                        wcscat(text, caption.m_Text);
                    }
                }
                else
                {
                    int const vibe = static_cast<int>(static_cast<CEqObj const*>(ship)->m_VibeID);
                    unsigned affiliation = 0;
                    if (Reputation::Vibe::GetAffiliation(vibe, affiliation, false) == 0)
                    {
                        unsigned const shortNameIDs = Reputation::GetShortName(affiliation);
                        if (shortNameIDs != 0 && shortNameIDs != 0xffffffff &&
                            shortNameIDs != 0x30386 && shortNameIDs != 0x303b8)
                        {
                            wchar_t faction[0x80];
                            if (GetIDsStringWWithRawFallback(shortNameIDs, faction, 0x80) == 0)
                                faction[0] = 0;
                            if (wcslen(faction) > 1 || faction[0] != L' ')
                            {
                                wcscat(text, faction);
                                wcscat(text, L" - "); // DAT_005d01f4
                            }
                        }
                    }
                    wcscat(text, caption.m_Text);
                }

                // The PlayerName font for a player-owned ship, else HudSmall; scale 0.171
                // (DAT_005d8f0c).
                m_NameCacheVisited = visited;
                m_NameCacheSimpleID = simple->m_ID;
                m_NameCacheLootUnits = lootUnits;
                m_NameCacheTimer = 0.0f;
                captionText->SetFont(playerOwned ? m_PlayerNameFont : m_SmallFont);
                captionText->SetScale(0.171f, -1.0f);
                captionText->SetText(text);
            }
            else
            {
                // No caption -- the keys invalidated, the string emptied.
                m_NameCacheLootUnits = -1;
                m_NameCacheVisited = -1;
                m_NameCacheSimpleID = 0;
                m_NameCacheTimer = 0.0f;
                captionText->ClearContents();
            }
        }

        // A TypeBits 0x80 object's cache expires after 10 s (DAT_005d49b0; NaN keeps it) --
        // retail advances the timer twice per frame.
        if (type80)
        {
            for (int pass = 0; pass < 2; ++pass)
            {
                double const timer = GetClientFrameTimeCapped() + (double)m_NameCacheTimer;
                m_NameCacheTimer = (float)timer;
                if (timer > (double)10.0f)
                    m_NameCacheSimpleID = 0;
            }
        }

        // The caption at (0.05 + 0.5) of the height (DAT_005d5b58, DAT_005c75e0), 0.03 higher
        // (DAT_005d011c) for the waypoint's object.
        float captionY = (float)(
            (reticleHeight * 0.05 + reticleHeight * (double)0.5f) *
                (double)scale +
            (double)p.y);
        if (waypointObject)
            captionY = (float)((double)captionY + (double)0.03f);
        DrawReticleLabel(m_ReticleRangeText, captionText, WithY(p, captionY));

        // The best-path object also gets the best-path caption, at (0.2 + 0.5) of the height
        // (DAT_005cf100) or, for the waypoint's object, at the height.
        if (record->isBestPath != 0)
        {
            float bestPathY;
            if (!waypointObject)
                bestPathY = (float)(
                    (reticleHeight * 0.2 + reticleHeight * (double)0.5f) *
                        (double)scale +
                    (double)p.y);
            else
                bestPathY = (float)(reticleHeight * (double)scale +
                                               (double)p.y);
            DrawReticleLabel(m_ReticleRangeText, &m_BestPathLabel, WithY(p, bestPathY));
        }
    }

    // A ship's toughness at the reticle's lower left ((0.5 - 0.13) of the width, DAT_005d4ef0;
    // (0.5 - 0.16) of the height, DAT_005d9630). The string is rebuilt when the value changes:
    // "%d" (PTR_DAT_005d0ec4) for 0..9999, otherwise empty and the key left as it was.
    if (ship != nullptr)
    {
        int const toughness = object->GetToughness();
        if (toughness != m_TargetInfoKey)
        {
            wchar_t toughnessText[0x80];
            toughnessText[0] = 0;
            if (toughness >= 0 && toughness < 10000)
            {
                swprintf(toughnessText, 0x80, L"%d", toughness);
                m_TargetInfoKey = toughness;
            }
            m_RangeText.SetFont(m_SmallFont);
            m_RangeText.SetScale(0.171f, -1.0f);
            m_RangeText.SetText(toughnessText);
        }
        float const toughnessY = (float)(
            (reticleHeight * (double)0.5f - reticleHeight * 0.16) *
                (double)scale +
            (double)p.y);
        float const toughnessX = (float)(
            (reticleWidth * (double)0.5f - reticleWidth * 0.13) *
                (double)scale +
            (double)p.x);
        DrawReticleLabel(m_ReticleRangeText, &m_RangeText, MakeVector(toughnessX, toughnessY, p.z));
    }

    // With no type bits in 0xfdff, the lead-fire marker. No null test on the player's ship, as
    // retail. Retail projects into an uninitialised stack vector; the port starts it at zero.
    if ((recordType & OBJ_SOLAR_NO_WAYPOINT_MASK) == 0)
    {
        CShip* const playerShip = static_cast<CShip*>(PlayerObjectOfClass(player, CObject::CLASS_SHIP));
        Vector lead;
        if (playerShip->GetTgtLeadFirePos(object, lead))
        {
            Vector leadScreen = MakeVector(0.0f, 0.0f, 0.0f);
            ICamera* const camera = GetClientSoundListenerObject();   // FUN_0040f130
            camera->ProjectVec(&leadScreen, &lead);
            m_LeadMarkers.emplace_back();
            HUDLeadMarker& marker = m_LeadMarkers.back();
            marker.target.Set(object);
            marker.leadWorld = lead;
            marker.leadScreen = leadScreen;
        }
    }

    if (caption.m_Text != nullptr)
        free(caption.m_Text);
}

unsigned long* HUDTargetMarkerColor(unsigned long* outARGB, IObjRW* object)
{
    // FUN_004eeea0.
    unsigned long color = g_NNPaletteCyan;
    unsigned type = 0;
    if (object->GetType(type) == 0)   // a failure keeps the cyan
    {
        if ((type & OBJ_WAYPOINT) != 0)
        {
            color = g_NNPaletteViolet;
        }
        else if ((type & OBJ_LOOT) != 0)
        {
            color = 0xffffffff;
        }
        else if ((type & (OBJ_GUIDED | OBJ_MINE)) != 0)
        {
            color = g_NNPaletteRed;
        }
        else
        {
            // The player in ObjDB bucket 1 -- its reputation colour of Object (FUN_0045a4e0).
            IObjRW* const player = GetPlayerObjRW();
            if (player != nullptr && static_cast<CClientGameobj*>(player)->m_ManagerKind == ClientGameobjKind::SHIP)
            {
                unsigned long reputation = 0;
                HUDReputationColor(&reputation, player, object);
                color = reputation;
            }
        }
    }
    *outARGB = color;
    return outARGB;
}

bool HUDIsWaypointObjectID(unsigned objectID)
{
    // FUN_004d4220. GetHUDWaypoint() (DAT_00674bc8) is not null-tested, as retail.
    if (GetPlayerWaypointCountRetail() > 0)
    {
        PlayerWaypointRecord* const waypoint = GetPlayerWaypointRetail(0);
        if (GetHUDWaypoint()->IsWaypointAt(&waypoint->pos))
            return true;
        if (waypoint->objectID != 0 && waypoint->objectID == objectID)
            return true;
    }

    // The first best-path point: its resolved position is the live waypoint, or its resolved
    // object has id ObjectId. Retail writes System into ObjectId's stack slot after reading the
    // id.
    if (BestPathGetWaypointCount() <= 0)
        return false;
    BestPathWaypoint* const point = BestPathGetWaypoint(0);
    Vector position;
    unsigned system = 0;
    if (point->ResolvePosition(&position, &system) &&
        GetHUDWaypoint()->IsWaypointAt(&position))
    {
        return true;
    }
    IObjRW* const resolved = point->ResolveObject();
    if (resolved == nullptr)
        return false;
    return resolved->GetID() == objectID;
}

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
                                  (double)scale / (double)ui->m_ZNear *
                                  (double)ui->m_ZNear * (double)ui->m_XScale;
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
}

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
        int const vibe = (int)static_cast<CEqObj const*>(shipObject)->m_VibeID;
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
    EngineLightClearRegisteredList();                                 // FUN_004101e0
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

    // The arrow point at depth -1.3 (DAT_005d8f10), as FUN_004f0620 but at 0.89 of the side edge
    // (DAT_005d9664) or 0.855 of the top / bottom (DAT_005d9660).
    CSpaceCamera const* const ui = Win3DGetCamera();
    double const absX = std::fabs((double)local.x);
    double const absYAspect =
        std::fabs((double)local.y) * (double)ui->m_Aspect;   // DAT_0067dc98
    Vector arrowPos;
    arrowPos.z = -1.3f;
    if (absYAspect < absX)
    {
        double edge = std::tan((double)ui->m_HalfFovXDeg *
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
        double edge = std::tan((double)ui->m_FovYDeg *
                               (double)0.0174533f) *   // DAT_0067dc94
                      (double)(-(-1.3f)) * (double)0.855f;
        if (!(local.y > 0.0f))
            edge = -edge;
        arrowPos.y = (float)edge;
        arrowPos.x = (float)(
            (double)arrowPos.y /
            ((double)local.y / (double)local.x));
    }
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
                NNMontageDrawTileAt(m_LootArrowBackground, point, backgroundRGBA, 0.05f, 0, angle);
                NNMontageDrawTileAt(m_LootArrowTile, point, colorRGBA, 0.05f, 0, angle);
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
            NNMontageDrawTileAt(m_NSArrowBackground, point, backgroundRGBA, 0.05f, 0, angle);
            NNMontageDrawTileAt(m_NSTargetArrow, point, colorRGBA, 0.05f, 0, angle);
        }
        if (playerTiles && m_PlayerArrow != nullptr && m_PlayerArrowBackground != nullptr)
        {
            NNMontageDrawTileAt(m_PlayerArrowBackground, point, backgroundRGBA, 0.05f, 0, angle);
            NNMontageDrawTileAt(m_PlayerArrow, point, colorRGBA, 0.05f, 0, angle);
        }
    }

    if (waypoint)
    {
        // The waypoint pair, unturned, at 0.1 for the target or 0.05; the cursor over it
        // (DAT_005d9650) makes the record the hover pick. The target stops here.
        if (m_WaypointArrow != nullptr && m_WaypointArrowBackground != nullptr)
        {
            float const size = isTarget ? 0.1f : 0.05f;
            NNMontageDrawTileAt(m_WaypointArrowBackground, point, backgroundRGBA, size, 0, 0.0f);
            NNMontageDrawTileAt(m_WaypointArrow, point, colorRGBA, size, 0, 0.0f);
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
                                    reinterpret_cast<unsigned char const*>(&hatColor), 0.1f, 0,
                                    angle);
            }
            ButtonMontageTile const* second;
            if (playerShip)
            {
                NNMontageDrawTileAt(m_PlayerArrow, point, backgroundRGBA, 0.1f, 0, angle);
                second = m_PlayerArrow;
            }
            else
            {
                NNMontageDrawTileAt(m_CurrentTargetArrow, point, backgroundRGBA, 0.1f, 0, angle);
                second = m_CurrentTargetArrowOutline;
            }
            NNMontageDrawTileAt(second, point, colorRGBA, 0.1f, 0, angle);
        }

        // The health bars, under the same rule as DrawOnScreenTarget's.
        CObject const* const barObject = object->Cobject();
        bool healthBar = false;
        if (barObject != nullptr && IsObjectClass(barObject, CObject::CLASS_SIMPLE))
        {
            unsigned const classValue = (unsigned)barObject->m_ObjectClass;
            bool indestructible = false;
            if ((classValue & CObject::CLASS_SOLAR) == CObject::CLASS_SOLAR && barObject->m_Archetype != nullptr &&
                !static_cast<Archetype::CSolarArchetype const*>(barObject->m_Archetype)->m_Destructible)
            {
                indestructible = true;
            }
            if (!indestructible &&
                (static_cast<CSimple const*>(barObject)->m_TypeBits & (OBJ_MOON | OBJ_PLANET)) == 0)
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
            Win3DGetCamera()->m_WorldXform);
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
        return;
    }
    else if (hat && m_NSTargetHat != nullptr)
    {
        // A watch-listed / best-path non-target's hat at 0.05.
        unsigned long hatColor = color;
        reinterpret_cast<unsigned char*>(&hatColor)[3] = (unsigned char)alpha;
        NNMontageDrawTileAt(m_NSTargetHat, point, reinterpret_cast<unsigned char const*>(&hatColor),
                            0.05f, 0, angle);
    }

    // The cursor over the arrow (DAT_005d011c) makes the object the forced pick and clears the
    // hover record.
    if (IsCursorOverEdgeArrow(arrowPos, 0.03f))
    {
        g_HUDPickOverrideID = record->objectID;
        g_HUDHoverRecord = nullptr;
    }
}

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

namespace
{
    // See the header for the factory's retail functions.
    CHudfactory<CHUDTargetableObjects> g_TargetableFactory("Targetable_Objects");
}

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

    // FUN_00489e80(Id, 0).
    void QueueHazardVoiceLine(unsigned voiceID)
    {
        NNVoiceEnqueue(voiceID, 0);
    }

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

}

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
        bool const shipHullOk = (ship != nullptr && ship->m_AtmosphereSolar == nullptr);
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
