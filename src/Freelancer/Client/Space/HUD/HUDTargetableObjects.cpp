// The in-space target overlay: brackets for scanned objects, waypoints, lead-fire markers,
// reticle, alert icons, and the "select target" pick under the cursor.
//
// The class is declared in HUDTargetableObjects.h.
//
// Retail: freelancer.exe, Client\Space\HUD_Targetable_Objects.cpp.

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
#include "Common/Graphics/EngineLight.h"     // CEngineLight::ClearRegisteredList (FUN_004101e0)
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
#include "Interface/EventHandler.h" // HUDCommandRecord, RegisterEvent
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
    // FUN_004ecfd0 constants.
    constexpr float PROJECT_SCALE_MUL = 10.0f;       // DAT_005d49b0
    constexpr float PROJECT_NUMER_FAR = 3000.0f;     // DAT_005d95a8
    constexpr float PROJECT_SCALE_GATE = 100.0f;     // DAT_005ca230
    constexpr double PROJECT_NUMER_NEAR_MUL = 10.0;   // DAT_005c9ce8
    constexpr double PROJECT_NUMER_NEAR_ADD = 2000.0; // DAT_005d95a0
    constexpr float PROJECT_RADIUS_MIN = 10.0f;      // DAT_005d8ee8
    constexpr float PROJECT_RADIUS_MAX = 100.0f;     // DAT_005d8eec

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
} // namespace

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
        holders[index]->Construct();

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
                                         1.0f, IDS_TARGET_RANGE, FONT_ALIGN_CENTER, 0, 0);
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
    CEquip const* const equip = ship->GetEquipManager().FindFirst(EQUIP_TYPE_SCANNER);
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
    SpaceSendSetTarget(m_PickID, m_PickSubObjID);   // FUN_0054bcb0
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
    m_MissileAlert->HideAndDeactivate();
    m_TrailAlert->HideAndDeactivate();
    m_RadiationAlert->HideAndDeactivate();
    m_LagAlert->HideAndDeactivate();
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
    m_ScanEntries = &m_Scanner->GetScans();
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
                    radius = object->GetRadius();
                    pos = object->GetPosition();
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
    for (int index = 0; index < m_ScanEntries->GetCount(); ++index)
    {
        CWatchable const* const watched = m_ScanEntries->GetEntries()[index].Target();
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
            static_cast<CShip const*>(target)->IsPlayer())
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
                record.watchListed = gameobj->GetWatchListed();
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
    if ((pick->GetType() & (OBJ_NON_TARGETABLE | OBJ_ASTEROID)) != 0)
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
    unsigned const pickObjectID = pick->GetID();
    for (int index = 0; index < m_ScanEntries->GetCount(); ++index)
    {
        CWatchable const* const watched = m_ScanEntries->GetEntries()[index].Target();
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

// DAT_00674b74 -- an object id the Render tree forces as the pick (written by
// DrawOffScreenContact; cleared by DrawTargetReticle, DrawWaypointArrow and
// DrawOffScreenContact). Read by PickUnderCursor only.
unsigned g_HUDPickOverrideID = 0;

// DAT_00674b78 -- the waypoint record the Render tree found under the cursor (written by
// DrawWaypointArrow and DrawOffScreenContact; cleared by Render and DrawOffScreenContact).
// Read by PickUnderCursor only.
HUDContactRecord const* g_HUDHoverRecord = nullptr;

// Helpers local to this file.
namespace
{
    // DAT_00674b7c / DAT_006127bc -- Render's half-second toggle. The byte is written here and
    // read nowhere else in the PE.
    float g_HUDTargetableBlinkTimer = 0.0f;           // DAT_00674b7c (.bss)
    unsigned char g_HUDTargetableBlinkPhase = 1;     // DAT_006127bc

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
        int const mode = (object->GetOwnerPlayer() == 0) ? CAPTION_NAME_AND_LOCATION : CAPTION_LOCATION;
        if (!HUDBuildObjectCaption(object, reinterpret_cast<HUDWideText*>(&info->m_CaptionW), mode,
                                   true))   // FUN_004e8100
        {
            return;
        }
        info->m_IDs = (int)object->GetID();
        info->m_IDsAlt = (int)GetObjectIDsName(object);   // FUN_005472a0
        NNToolTipFeedHover(info);
    }
} // namespace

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
    if ((static_cast<unsigned>(object->GetObjectClass()) & mask) != mask)
        return nullptr;
    return object;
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
            CClientGameobj* const rayGameobj = ClientObjDB_FindObject(ray->GetID(), 0);   // FUN_005416c0
            if (rayGameobj != nullptr)
            {
                // FUN_0045a490: the object's attitude towards the player, the player passed only
                // when its gameobj sits in ObjDB bucket 1.
                IObjRW* const playerOrNull =
                    (static_cast<CClientGameobj*>(player)->GetManagerKind() == ClientGameobjKind::SHIP) ? player : nullptr;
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
                static_cast<CEqObj const*>(static_cast<CObject const*>(ray))->GetCloakPercentage() >= 1.0f;
            if (!fullyCloaked && !noAttitude)
                useAttitude = true;
        }
    }
    else
    {
        // The bracketed contact (a solar's known parent stands in).
        IObjRW* contact =
            WatchedObject(m_ScanEntries->GetEntries()[m_HotIndex]);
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
                (static_cast<CClientGameobj*>(player)->GetManagerKind() == ClientGameobjKind::SHIP) ? player : nullptr;
            attitude = GetAttitudeClass(playerOrNull, contact);   // FUN_0045a490
            CObject const* const target = contact->Cobject();
            bool const fullyCloaked =
                target != nullptr && IsObjectClass(target, CObject::CLASS_EQ_OBJ) &&
                static_cast<CEqObj const*>(target)->GetCloakPercentage() >= 1.0f;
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
                static_cast<CEqObj const*>(static_cast<CObject const*>(ray))->GetCloakPercentage() >= 1.0f;
            if (!fullyCloaked)
                FeedObjectToolTip(&info, ray, (int)(~ray->GetID()));
        }
    }
    else
    {
        // The bracketed contact (a simple); a solar's known parent stands in, and must itself be
        // a solar; not cloaked; unvisited solars under their id.
        IObjRW* const contact =
            WatchedObject(m_ScanEntries->GetEntries()[m_HotIndex]);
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
                static_cast<CEqObj const*>(target)->GetCloakPercentage() >= 1.0f;
            if (!fullyCloaked)
            {
                CSimple const* const simple = static_cast<CSimple const*>(target);
                FeedObjectToolTip(&info, simple, (int)simple->GetID());
            }
        }
    }
}

// Helpers local to this file.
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
} // namespace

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
    CEngineLight::ClearRegisteredList();  // FUN_004101e0
    DALib::g_Pipeline->SetRenderState(D3DRS_AMBIENT, -1);   // white
    DALib::g_Pipeline->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);    // none
    Win3DEnable(WIN3D_BLEND);                    // FUN_00421dd0
    Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);   // FUN_004220c0

    // Every scanner entry with a record (the count re-read each pass).
    for (int index = 0; index < m_ScanEntries->GetCount(); ++index)
    {
        // A watched object, a record with type bits, not the ship's target and not the best-path
        // waypoint's object.
        CWatchable const* const watched = m_ScanEntries->GetEntries()[index].Target();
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
        if (static_cast<CClientGameobj*>(player)->GetManagerKind() == ClientGameobjKind::SHIP)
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

// Helpers local to this file.
namespace
{
    // FUN_004ee260's label point (inlined three times): a screen point onto the Win3D camera's
    // near plane (DAT_0067dbf8; each coordinate rounded to float), then scaled by -1.0 / z
    // (DAT_005d5060) to depth 1. ScreenY arrives as an unrounded double.
    Vector ReticleLabelPoint(double screenX, double screenY)
    {
        CSpaceCamera const* const ui = Win3DGetCamera();
        float const x = (float)(
            (screenX - (double)ui->GetScreenCenterX()) *
            ((double)ui->GetStoredZNear() / (double)ui->GetXScale()));
        float const y = (float)(
            (screenY - (double)ui->GetScreenCenterY()) *
            ((double)ui->GetStoredZNear() / (double)ui->GetYScale()));
        float const z = -ui->GetStoredZNear();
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
        FontString* const saved = text->GetFontString();
        text->SetFontString(label);
        text->SetProperty(WIN_PROP_POSITION, reinterpret_cast<uintptr_t>(&point), 0);
        text->Draw();
        text->SetFontString(saved);
    }

    // All three components equal (ordered; NaN is never equal).
    bool SameWorldPosition(Vector const& a, Vector const& b)
    {
        return a.x == b.x && a.y == b.y && a.z == b.z;
    }
} // namespace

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
    for (int index = 0; index < m_ScanEntries->GetCount(); ++index)
    {
        CWatchable const* const watched = m_ScanEntries->GetEntries()[index].Target();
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
        unsigned const key = ship->GetID();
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
            int const vibe = (int)static_cast<CEqObj const*>(ship)->GetVibe();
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
            targetRecord.watchListed = gameobj->GetWatchListed();
    }
    CObject const* const targetObject = shipTarget->Cobject();
    if (targetObject != nullptr &&
        IsObjectClass(targetObject, CObject::CLASS_SHIP) &&
        static_cast<CShip const*>(targetObject)->IsPlayer())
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
        std::fabs((double)local.y) * (double)ui->GetStoredAspect();   // DAT_0067dc98
    Vector arrowPos;
    arrowPos.z = -1.3f;
    if (absYAspect < absX)
    {
        double edge = std::tan((double)ui->GetStoredHalfFovXDeg() *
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
        double edge = std::tan((double)ui->GetStoredFovYDeg() *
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
        NNMontageDrawTileAt(m_WaypointArrowBackground, &arrowPos.x, backgroundRGBA, 0.06f, MONTAGE_MIRROR_NONE, 0.0f);
        NNMontageDrawTileAt(m_WaypointArrow, &arrowPos.x,
                            reinterpret_cast<unsigned char const*>(&arrowRGBA), 0.06f, MONTAGE_MIRROR_NONE, 0.0f);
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
                              (double)0.02733f / (double)ui->GetStoredZNear() *
                              (double)ui->GetStoredZNear() * (double)ui->GetXScale();
    if (!(pickRadius >= cursorDistance))
        return;
    g_HUDHoverRecord = record;
    g_HUDPickOverrideID = 0;
}

// Helpers local to this file.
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
} // namespace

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
        int const vibe = static_cast<int>(static_cast<CEqObj const*>(shipObject)->GetVibe());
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
            NNMontageDrawTileAt(m_CurrentTargetCorner, &topRight.x, colorRGBA, size, MONTAGE_MIRROR_HORIZONTAL, 0.0f);
            Vector const bottomLeft = MakeVector(p.x - cornerX, p.y - cornerY, p.z - cornerZ);
            NNMontageDrawTileAt(m_CurrentTargetCorner, &bottomLeft.x, colorRGBA, size, MONTAGE_MIRROR_VERTICAL, 0.0f);
            Vector const topLeft = MakeVector(p.x + negCornerX, p.y + cornerY, p.z + cornerZ);
            NNMontageDrawTileAt(m_CurrentTargetCorner, &topLeft.x, colorRGBA, size, MONTAGE_MIRROR_NONE, 0.0f);
            Vector const bottomRight = MakeVector(p.x - negCornerX, p.y - cornerY, p.z - cornerZ);
            NNMontageDrawTileAt(m_CurrentTargetCorner, &bottomRight.x, colorRGBA, size, MONTAGE_MIRROR_BOTH, 0.0f);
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
                            reinterpret_cast<unsigned char const*>(&waypointColor), size, MONTAGE_MIRROR_NONE, 0.0f);
    }

    // The hat for a watch-listed / best-path non-waypoint: P - H plain, H + P mirrored. The tile
    // is not tested here (FUN_00559900 answers false for a null one).
    if (hat && !waypoint)
    {
        Vector const hatLeft = MakeVector(p.x - hatX, p.y - hatY, p.z - hatZ);
        NNMontageDrawTileAt(m_CurrentTargetHat, &hatLeft.x, colorRGBA, 0.04f, MONTAGE_MIRROR_NONE, 0.0f);
        Vector const hatRight = MakeVector(hatX + p.x, hatY + p.y, hatZ + p.z);
        NNMontageDrawTileAt(m_CurrentTargetHat, &hatRight.x, colorRGBA, 0.04f, MONTAGE_MIRROR_HORIZONTAL, 0.0f);
    }

    // The health bar for a CSimple unless it is a solar with a non-destructible archetype or its
    // TypeBits have 1 / 2.
    CObject const* const barObject = object->Cobject();
    bool healthBar = false;
    if (barObject != nullptr && IsObjectClass(barObject, CObject::CLASS_SIMPLE))
    {
        unsigned const classValue = static_cast<unsigned>(barObject->GetObjectClass());
        bool indestructible = false;
        if ((classValue & CObject::CLASS_SOLAR) == CObject::CLASS_SOLAR && barObject->GetArchetype() != nullptr &&
            !static_cast<Archetype::CSolarArchetype const*>(barObject->GetArchetype())->m_Destructible)
        {
            indestructible = true;
        }
        if (!indestructible && (static_cast<CSimple const*>(barObject)->GetType() & (OBJ_MOON | OBJ_PLANET)) == 0)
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

    DrawReticleBars(reticle, healthBar, shieldActive, health, shieldFraction);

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
        ship != nullptr && static_cast<CSimple const*>(ship)->GetOwnerPlayer() != 0;

    if (simple != nullptr)
    {
        DrawTargetCaption(record, simple, ship, playerOwned, caption, p, scale, reticleHeight, waypointObject);
    }

    // A ship's toughness at the reticle's lower left ((0.5 - 0.13) of the width, DAT_005d4ef0;
    // (0.5 - 0.16) of the height, DAT_005d9630). The string is rebuilt when the value changes:
    // "%d" (PTR_DAT_005d0ec4) for 0..9999, otherwise empty and the key left as it was.
    if (ship != nullptr)
    {
        DrawShipToughness(object, p, scale, reticleHeight, reticleWidth);
    }

    // With no type bits in 0xfdff, the lead-fire marker. No null test on the player's ship, as
    // retail. Retail projects into an uninitialised stack vector; the port starts it at zero.
    if ((recordType & OBJ_SOLAR_NO_WAYPOINT_MASK) == 0)
    {
        AddLeadMarker(object, player);
    }

    if (caption.m_Text != nullptr)
        free(caption.m_Text);
}

void CHUDTargetableObjects::DrawReticleBars(Transform const& reticle, bool healthBar, bool shieldActive, float health,
                                            float shieldFraction)
{
    // The reticle transform times the Win3D camera's (DAT_0067dbfc), copied (FUN_00406880) and
    // bound as the model-view (FUN_00422690); quads, opaque black.
    if (g_HUDObjectsMath == nullptr)
        g_HUDObjectsMath = Acquire3DMathEngine();
    Transform combined;
    g_HUDObjectsMath->MulTransform(
        combined, reticle, Win3DGetCamera()->GetWorldXform());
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
}

void CHUDTargetableObjects::DrawTargetCaption(HUDContactRecord const* record, CSimple const* simple, CShip const* ship,
                                              bool playerOwned, HUDWideText& caption, Vector const& p, float scale,
                                              double reticleHeight, bool waypointObject)
{
    // The name caption (Caption is the caller's buffer), its cache, and the best-path caption.
    FontString* const captionText = playerOwned ? &m_TargetInfoText : &m_TargetNameText;

    // The cache keys -- loot units (1 unless CLoot), visited (0 for an unvisited solar,
    // FUN_004d4c70).
    int lootUnits = 1;
    if (IsObjectClass(simple, CObject::CLASS_LOOT))
        lootUnits = static_cast<int>(static_cast<CLoot const*>(simple)->GetUnits());
    int visited = 1;
    if (HUDIsUnvisitedSolar(simple))
        visited = 0;
    bool const type80 = (simple->GetType() & OBJ_TRADELANE_RING) != 0;
    bool const type40 = (simple->GetType() & OBJ_JUMP_GATE) != 0;

    // Rebuild the caption unless the cache matches.
    if (m_NameCacheSimpleID != simple->GetID() || m_NameCacheLootUnits != lootUnits ||
        m_NameCacheVisited != visited)
    {
        // Mode 1 (with the location line) for a ship, a docked CEqObj, or TypeBits 0x80 /
        // 0x40; FUN_004e8100 without the short name.
        bool const docked = IsObjectClass(simple, CObject::CLASS_EQ_OBJ) &&
                             static_cast<CEqObj const*>(simple)->GetBase() != 0;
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
                int const vibe = static_cast<int>(static_cast<CEqObj const*>(ship)->GetVibe());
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
            m_NameCacheSimpleID = simple->GetID();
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

void CHUDTargetableObjects::DrawShipToughness(IObjRW* object, Vector const& p, float scale, double reticleHeight,
                                              double reticleWidth)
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

void CHUDTargetableObjects::AddLeadMarker(IObjRW* object, IObjRW* player)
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
            if (player != nullptr && static_cast<CClientGameobj*>(player)->GetManagerKind() == ClientGameobjKind::SHIP)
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

// Variables local to this file.
namespace
{
    // See the header for the factory's retail functions.
    CHudfactory<CHUDTargetableObjects> g_TargetableFactory("Targetable_Objects");
} // namespace

// FUN_00489e80(Id, 0).
void QueueHazardVoiceLine(unsigned voiceID)
{
    NNVoiceEnqueue(voiceID, 0);
}
