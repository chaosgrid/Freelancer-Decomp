// The target panel (HUD_Target, the [Target] section of hud.ini) and the sub-target flash
// bracket it draws on its 3D view.
//
// Declarations and the retail layout are in hud_target.h; HUD_Target_Base is in
// hud_target_base.cpp.
//
// Retail: freelancer.exe, Client\Space\HUD_Target.cpp.

#include "Space/HUD/hud_target.h"

#include "Core/player_state.h" // GetPlayerStarSystemIDRetail (FUN_004c4830)
#include "NeuroNet/Chat/chat_init.h"              // ChatFindPlayerName (FUN_0046b400), ChatAcquireEntry, ...
#include "NeuroNet/Controls/nn_button_control.h"
#include "Space/client_gameobj.h"         // CClientGameobj
#include "Space/client_objdb.h"           // ClientObjDB_FindObject (FUN_005416c0)
#include "Common/Fonts/font_imp.h"               // FindMenuFontImp (FUN_004177b0)
#include "Core/game_options.h"           // GetGameOption, Test/SetGameSessionFlags
#include "Core/globals.h"                // GetClientFrameTimeCapped (FUN_0042d680)
#include "Interface/event_handler.h"   // HUDPostCommand, SpaceSendCommand, SpaceCommand
#include "Space/HUD/hud_status_core.h"        // g_HUDTargetPanel (DAT_00674b04)
#include "Common/Fonts/ids_rdl.h"                // RdlAppendNode, LoadIDsIntoRdl, RdlRemoveLastParagraph
#include "Common/Fonts/ids_strings.h"            // GetIDsStringWWithRawFallback (FUN_004347e0)
#include "Network/login_mgr.h"              // g_Server (DAT_0067ecd0)
#include "Interface/ui_sounds.h"           // PlayOrRewindUISoundSlot (FUN_005645c0)
#include "Space/player_group.h"        // RetailU32Queue*
#include "NeuroNet/nn_group_control.h"       // NNGroupSendWireMessage (FUN_0045e360)
#include "NeuroNet/nn_help.h"                // CNNHelp::ShowObjectInfo (FUN_004754a0)
#include "NeuroNet/nn_messaging.h"           // NNVoiceEnqueue (FUN_00489e80)
#include "NeuroNet/Controls/nn_text_control.h"        // CNNTextControl::SetFont (FUN_0058a740)
#include "NeuroNet/Controls/nn_text_scratch.h"        // g_NNTextScratchA/B (DAT_0066dc60 / DAT_0066fc60)
#include "NeuroNet/Controls/nn_tooltip.h"             // NNToolTipHideGlobal (FUN_004be390)
#include "NeuroNet/nn_scanner.h"             // OpenNNScanner (FUN_004b6b60)
#include "NeuroNet/Controls/nn_static_control.h"
#include "NeuroNet/Economy/nn_trade.h"               // NNTradeIsOpen (DAT_006724b4 != 0)
#include "NeuroNet/Controls/nn_ui_pulse.h"            // g_HUDChromeColorRGBA (DAT_00679bb4)
#include "Space/player_behavior.h"        // GetPlayerObjRW (FUN_0054baf0)
#include "Space/player_spawn.h"           // GetPlayerConnectionID (DAT_00673344)
#include "Space/Cameras/space_camera.h"           // IsSpaceInitInProgress (FUN_0054bd40), AsCamera
#include "Space/space_letterbox.h"        // IsLetterboxVisible (FUN_0041a3e0)
#include "Space/Environment/star_sys.h"               // GetAttitudeClass (FUN_0045a490)
#include "Interface/win3d.h"
#include "Interface/win3d_immediate.h"
#include "Interface/win3d_render.h"           // Win3DApplyCamera (FUN_00422950)

#include "common_cequip.h"
#include "common_cobject.h"
#include "common_csys.h"            // Acquire3DMathEngine (FUN_005b73e0)
#include "common_goods.h"           // FindHardpoint_OS, HardpointInfo, EquipDescVector
#include "common_id.h"              // CreateID
#include "common_iface.h"
#include "common_misc.h"            // SUBOBJ_ID_NONE, ICamera
#include "server_pub.h"          // IServer
#include "common_text.h"            // StyleNode

#include "DALib.h"
#include "engine/engbase.h"
#include "string_ids.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

// DAT_00674b00 (hud_target.h).
unsigned char g_TradeRequested = 0;

namespace
{
    // DAT_00674ad4 -- static initializer LAB_004e0860. Only reader: OpenScanner, the voice line
    // of a cargo scan.
    unsigned const SCANNING_CARGO_VOICE_ID = CreateID("scanning_cargo");

    // DAT_00674afc -- the 3DMathEngine NextHardpointScreenPos acquires lazily (FUN_005b73e0).
    CI3DMathEngine* g_HUDTargetHardpointMath = nullptr;

    // Retail's shared scratch buffers (nn_text_scratch.h): the rank line (capacity read from
    // DAT_006119f8) and its " %d" suffix.
    wchar_t* const g_RankLine = g_NNTextScratchB;   // DAT_0066fc60
    wchar_t* const g_RankSuffix = g_NNTextScratchA; // DAT_0066dc60

    // .rdata constants.
    float const ONE = 1.0f;                   // DAT_005d8864
    float const ANIM_SECONDS = 0.3f;           // DAT_005d8860
    float const SCALE_SMALL = 0.1f;            // 0x3dcccccd pushed inline
    float const TRADE_RANGE = 1500.0f;         // DAT_005d8d08
    float const SCAN_DEFAULT_DISTANCE = 999999.0f; // 0x497423f0 stored inline
    float const FAR_TARGET_SQUARED = 1.0e8f;    // DAT_005d15b8
    float const RANK_MAX = 10000.0f;           // DAT_005ca218
    float const SWEEP_STEP = 0.3f;             // DAT_005d3e08
    float const SWEEP_RATE = 3.3333333f;       // DAT_005d8d44
    float const SWEEP_ROUND = 0.49999f;        // DAT_005d1910
    float const FLASH_EXPONENT = 7.0f;         // DAT_005d8850

    // The slide targets: the toggle button's expanded spot and the y every bottom-row button
    // drops to while the panel animates.
    Vector const TOGGLE_OPEN = {-0.375f, -0.27f, 0.0f};
    float const ROW_Y = -0.37f;
    float const ROW_LOWERED_Y = -0.4f;

    IObjRW* WatchedObjRw(BaseWatcher const& watcher)
    {
        return WatchedObject(watcher);
    }

    // The inlined chain retail spells out at every use: IObjRW + 0xc (the IObjInspectImpl CBase),
    // then +4 (CBase::Object); null anywhere along it -> null.
    CObject* CObjectOfObjRw(IObjRW* rw)
    {
        if (rw == nullptr)
        {
            return nullptr;
        }
        IObjInspectImpl* const impl = static_cast<IObjInspectImpl*>(rw);
        CBase* const base = impl;
        if (base == nullptr)
        {
            return nullptr;
        }
        return base->Cobject();
    }

    // CClientGameobj +0x44 bit 0 -- the value of the client gameobj's slot +0x158 (a one-byte
    // getter); +0xa8 -- bWatchListed, a byte FUN_004d4c70 and HUD_Target::Update read.
    bool GameobjFlag44(CClientGameobj const* gameobj)
    {
        return (gameobj->m_Flags & 1) != 0;
    }

    unsigned char GameobjByteA8(CClientGameobj const* gameobj)
    {
        return gameobj->m_WatchListed;
    }

    void SetFlagBits(CWinControl* control)
    {
        control->m_Flags |= WIN3D_ACTIVE | WIN3D_VISIBLE;
    }

    void ClearFlagBits(CWinControl* control)
    {
        control->m_Flags &= ~(WIN3D_ACTIVE | WIN3D_VISIBLE);
    }

    void SetPos(CWinControl* control, float x, float y, float z)
    {
        Vector const pos = {x, y, z};
        control->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&pos), 0);
    }

    // Inlined by retail at three sites.
    void ClearTargetOf(IObjRW* rw)
    {
        static_cast<IObjAffect*>(rw)->SetTarget(nullptr, SUBOBJ_ID_NONE,
                                                 (int)GetPlayerConnectionID());
    }

    // The withdrawn trade, inlined by retail in UpdateTradeButton and OnEvent.
    void WithdrawTrade()
    {
        g_Server->StopTradeRequest(GetPlayerConnectionID());
        g_Server->TerminateTrade(GetPlayerConnectionID(), 0);
        g_TradeRequested = 0;
    }

    // |A - B| summed in the retail order.
    float PositionDistance(Vector const& a, Vector const& b)
    {
        float const dx = a.x - b.x;
        float const dy = a.y - b.y;
        float const dz = a.z - b.z;
        return sqrtf(dz * dz + dy * dy + dx * dx);
    }

    // FUN_004e45b0 -- the IHardpoint::EnumerateHardpoints callback of OnViewObjectChanged.
    void __cdecl CollectHardpointName(char const* name, void* context)
    {
        static_cast<CHUDTarget*>(context)->m_HardpointNames.push_back(std::string(name));
    }

    // DAT_00674aa8; see the header for the factory's retail functions.
    CHudfactory<CHUDTarget> g_HUDTargetFactory("Target");
}

// =============================================================================================
// HUDSubTargetFlash
// =============================================================================================

HUDSubTargetFlash::HUDSubTargetFlash()
{
    // FUN_004dfbd0: the colour bytes are zeroed first, as retail.
    m_Color[0] = 0;
    m_Color[1] = 0;
    m_Color[2] = 0;
    m_Color[3] = 0;
    m_SubID = SUBOBJ_ID_NONE;
    m_Timer = 0.0f;
    m_Duration = 0.6f;         // 0x3f19999a
    m_BaseSize = 16.0f;        // 0x41800000
    m_Field10 = 32.0f;         // 0x42000000
    m_CornerFrac = 0.22727273f;  // 0x3e68ba2f
    m_TickFrac = 0.27272728f;    // 0x3e8ba2e9
    m_TickLenFrac = 0.36363637f; // 0x3eba2e8c
    m_Color[0] = 0xff;
    m_Color[1] = 0;
    m_Color[2] = 0;
    m_Color[3] = 0xff;
    // +0x02/+0x03 are never written (padding).
}

void HUDSubTargetFlash::Update(float deltaSeconds, unsigned short newSubID)
{
    // FUN_004dfc40.
    if (newSubID != m_SubID)
    {
        m_SubID = newSubID;
        m_Timer = m_Duration;
        if (newSubID != SUBOBJ_ID_NONE)
        {
            PlayOrRewindUISoundSlot(UI_SOUND_HUD_SUBTARGET);
        }
    }
    if (m_Timer > 0.0f)
    {
        m_Timer = m_Timer - deltaSeconds;
        if (m_Timer < 0.0f)
        {
            m_Timer = 0.0f;
        }
    }
}

void HUDSubTargetFlash::DrawBracket(float const* screenPos, float halfSize) const
{
    // FUN_004dfca0: one GL_LINES batch (mode 2) of 56 vertices at z = 0 -- four corner squares
    // of side A, four inward ticks (a vee of half-width B and depth C) at the edge midpoints.
    // Term order follows retail's; retail negates B into its own slot and subtracts it, so
    // "Px - (-B)" is written as Px + B.
    float const s = halfSize;
    float const a = (s * m_CornerFrac) + (s * m_CornerFrac);
    float const b = s * m_TickFrac;
    float const c = (s * m_TickLenFrac) + (s * m_TickLenFrac);
    float const px = screenPos[0];
    float const py = screenPos[1];

    Win3DBegin(WIN3D_LINES);

    // Top-left corner.
    Win3DVertex3f(px - s, py - s, 0.0f);
    Win3DVertex3f((px - s) + a, py - s, 0.0f);
    Win3DVertex3f((px - s) + a, py - s, 0.0f);
    Win3DVertex3f((px - s) + a, (py - s) + a, 0.0f);
    Win3DVertex3f((px - s) + a, (py - s) + a, 0.0f);
    Win3DVertex3f(px - s, (py - s) + a, 0.0f);
    Win3DVertex3f(px - s, (py - s) + a, 0.0f);
    Win3DVertex3f(px - s, py - s, 0.0f);

    // Top tick.
    Win3DVertex3f(px, (py - s) + c, 0.0f);
    Win3DVertex3f(px - b, py - s, 0.0f);
    Win3DVertex3f(px - b, py - s, 0.0f);
    Win3DVertex3f(b + px, py - s, 0.0f);
    Win3DVertex3f(b + px, py - s, 0.0f);
    Win3DVertex3f(px, (py - s) + c, 0.0f);

    // Top-right corner.
    Win3DVertex3f(s + px, py - s, 0.0f);
    Win3DVertex3f((px - a) + s, py - s, 0.0f);
    Win3DVertex3f((px - a) + s, py - s, 0.0f);
    Win3DVertex3f((px - a) + s, (py - s) + a, 0.0f);
    Win3DVertex3f((px - a) + s, (py - s) + a, 0.0f);
    Win3DVertex3f(s + px, (py - s) + a, 0.0f);
    Win3DVertex3f(s + px, (py - s) + a, 0.0f);
    Win3DVertex3f(s + px, py - s, 0.0f);

    // Right tick.
    Win3DVertex3f((s + px) - c, py, 0.0f);
    Win3DVertex3f(((s + px) - c) + c, py - b, 0.0f);
    Win3DVertex3f(((s + px) - c) + c, py - b, 0.0f);
    Win3DVertex3f(((s + px) - c) + c, b + py, 0.0f);
    Win3DVertex3f(((s + px) - c) + c, b + py, 0.0f);
    Win3DVertex3f((s + px) - c, py, 0.0f);

    // Bottom-right corner.
    Win3DVertex3f(s + px, s + py, 0.0f);
    Win3DVertex3f((px - a) + s, s + py, 0.0f);
    Win3DVertex3f((px - a) + s, s + py, 0.0f);
    Win3DVertex3f((px - a) + s, (py - a) + s, 0.0f);
    Win3DVertex3f((px - a) + s, (py - a) + s, 0.0f);
    Win3DVertex3f(s + px, (py - a) + s, 0.0f);
    Win3DVertex3f(s + px, (py - a) + s, 0.0f);
    Win3DVertex3f(s + px, s + py, 0.0f);

    // Bottom tick.
    Win3DVertex3f(px, (s + py) - c, 0.0f);
    Win3DVertex3f(px + b, ((s + py) - c) + c, 0.0f);
    Win3DVertex3f(px + b, ((s + py) - c) + c, 0.0f);
    Win3DVertex3f(px - b, ((s + py) - c) + c, 0.0f);
    Win3DVertex3f(px - b, ((s + py) - c) + c, 0.0f);
    Win3DVertex3f(px, (s + py) - c, 0.0f);

    // Bottom-left corner.
    Win3DVertex3f(px - s, s + py, 0.0f);
    Win3DVertex3f((px - s) + a, s + py, 0.0f);
    Win3DVertex3f((px - s) + a, s + py, 0.0f);
    Win3DVertex3f((px - s) + a, (py - a) + s, 0.0f);
    Win3DVertex3f((px - s) + a, (py - a) + s, 0.0f);
    Win3DVertex3f(px - s, (py - a) + s, 0.0f);
    Win3DVertex3f(px - s, (py - a) + s, 0.0f);
    Win3DVertex3f(px - s, s + py, 0.0f);

    // Left tick.
    Win3DVertex3f((px - s) + c, py, 0.0f);
    Win3DVertex3f(px - s, py + b, 0.0f);
    Win3DVertex3f(px - s, py + b, 0.0f);
    Win3DVertex3f(px - s, py - b, 0.0f);
    Win3DVertex3f(px - s, py - b, 0.0f);
    Win3DVertex3f((px - s) + c, py, 0.0f);

    Win3DEnd();
}

void HUDSubTargetFlash::Draw(CSpaceCamera* camera, float* screenPos) const
{
    // FUN_004e04f0: 2D state for Camera's viewport.
    Win3DDisable(WIN3D_TEXTURE2D); // GL_TEXTURE_2D
    Win3DDisable(WIN3D_DEPTH_TEST); // GL_DEPTH_TEST
    Win3DSetOrtho2DForCamera(camera);
    Win3DEnable(WIN3D_BLEND);  // GL_BLEND
    Win3DSetBlendFunc(WIN3D_BLEND_ONE, D3DBLEND_INVSRCCOLOR);

    // The point rounded in place: ftol(v + 0.5) (DAT_005c75e8, double), back to float.
    screenPos[0] = (float)(int)((double)screenPos[0] + 0.5);
    screenPos[1] = (float)(int)((double)screenPos[1] + 0.5);

    // Size = 2 ^ ((7 / Duration) * Timer) * m_BaseSize (_CIpow, DAT_005ca228 = 2.0).
    float const size = (float)(
        pow(2.0, (double)((FLASH_EXPONENT / m_Duration) * m_Timer)) *
        (double)m_BaseSize);

    // The two wide brackets only while flashing.
    if (m_Timer > 0.0f)
    {
        // Colour * 0.25 (DAT_005c94f8) per byte, clamped. FUN_00421aa0 is the three-byte form:
        // the alpha byte retail computes is never read.
        unsigned char dim[3];
        for (int index = 0; index < 3; ++index)
        {
            int value = (int)((double)m_Color[index] * 0.25);
            if (value < 0)
            {
                value = 0;
            }
            else if (value > 0xff)
            {
                value = 0xff;
            }
            dim[index] = (unsigned char)value;
        }
        Win3DColor3Ub(dim[0], dim[1], dim[2]);
        DrawBracket(screenPos, (float)((double)size * 1.4)); // DAT_005d8848

        // Colour * 0.5 (DAT_005c75e0).
        for (int index = 0; index < 3; ++index)
        {
            int value = (int)((double)m_Color[index] * 0.5);
            if (value < 0)
            {
                value = 0;
            }
            else if (value > 0xff)
            {
                value = 0xff;
            }
            dim[index] = (unsigned char)value;
        }
        Win3DColor3Ub(dim[0], dim[1], dim[2]);
        DrawBracket(screenPos, (float)((double)size * 1.2)); // DAT_005d3ed0
    }

    // The full colour (FUN_00421aa0: three bytes, alpha 0xff).
    Win3DColor3Ub(m_Color[0], m_Color[1], m_Color[2]);
    DrawBracket(screenPos, size);

    Win3DApplyCamera(AsCamera(camera));
}

// =============================================================================================
// CHUDTarget -- construction
// =============================================================================================

CHUDTarget::CHUDTarget(INIReader& /*Reader*/)
    : CHUDTargetBase()
    , CButtonScaler()
    , m_ShipName(nullptr)
    , m_SubtargetName(nullptr)
    , m_ScanButton(nullptr)
    , m_TractorButton(nullptr)
    , m_TradeButton(nullptr)
    , m_PreviousButton(nullptr)
    , m_NextButton(nullptr)
    , m_CommButton(nullptr)
    , m_RequestGroupButton(nullptr)
    , m_LabelRefreshTimer(0.0f)
    , m_HadViewObject(0)
    , m_SubTargetCursor(0)
    , m_SubTargetCount(0)
    , m_HardpointCount(0)
    , m_HardpointCursor(0)
    , m_ScannerOpen(0)
    , m_SweepTime(0.0f)
    , m_SweepRestart(0)
    , m_SweepTrailCount(0)
    , m_MinimizedFrame(nullptr)
    , m_ContactListButton(nullptr)
    , m_TargetButton(nullptr)
    , m_NextEnemyButton(nullptr)
    , m_FormationButton(nullptr)
    , m_Mode(TARGET_PANEL_CONTACT_LIST)
    , m_ShownMode(TARGET_PANEL_CONTACT_LIST)
    , m_FormationAvailable(0)
    , m_RankText(nullptr)
    , m_ShownRank(-1.0f)
    , m_Rank(0.0f)
    , m_ClearPlayerTarget(0)
    , m_SmallFont(nullptr)
    , m_PlayerNameFont(nullptr)
    , m_FirstUpdate(0)
{
    // FUN_004e08b0; publishes this in DAT_00674b04.
    g_HUDTargetPanel = this;

    m_HomePosition.x = -0.296f;  // 0xbe978d50
    m_HomePosition.y = -0.367f;  // 0xbebbe76d
    m_HomePosition.z = 0.0f;
    // m_CloseButton is left alone (Create below sets it). Port-only: retail never writes
    // m_HardpointCount / m_HardpointCursor, the sweep block, the trail count or
    // m_MinimizedFrame..m_FormationButton in the ctor; the init list zeroes them
    // for determinism -- Create, OnViewObjectChanged and DrawScanSweep write each before it is
    // read.

    CHUDItem::m_Name = "Target";
    // Create(0, 0) is a direct (non-virtual) call, before the Win3D name is set.
    CHUDTarget::Create(nullptr, nullptr);
    CWin3D::SetName("HUD_Target");

    m_HitCenter.x = -0.387f;     // 0xbec624dd
    m_HitCenter.y = -0.29f;      // 0xbe947ae1
    m_HitCenter.z = -1.0f;
    m_ClassName = "HUD_Target";
    m_HitHalfWidth = 0.11f;      // 0x3de147ae
    m_HitHalfHeight = 0.11f;

    // Retail's inlined test-and-set_pointer (see CHUDTargetBase::~CHUDTargetBase).
    m_ViewObject.Set(nullptr);

    m_HadViewObject = 0;
    m_LabelRefreshTimer = 0.0f;
    m_SubTargetCursor = 0;
    m_SubTargetCount = 0;
    m_ScannerOpen = 0;
    m_ClearPlayerTarget = 0;
    m_ShownRank = -1.0f;
    m_Rank = 0.0f;
    m_FormationAvailable = 0;
    m_SmallFont = FindMenuFontImp("HudSmall");
    m_PlayerNameFont = FindMenuFontImp("PlayerName");

    // FUN_005760d0 for each id, on the handler at +0x384.
    unsigned const EVENTS[0x10] = {USER_TARGET, USER_NEXT_SUBTARGET, USER_PREV_SUBTARGET, 0xcc,
                                    USER_CONTACT_LIST, USER_SWITCH_TO_TARGET, USER_FORMATION_LIST,
                                    USER_TRACTOR_BEAM, USER_NEXT_ENEMY, USER_PREV_ENEMY,
                                    USER_CLOSEST_ENEMY, USER_FIRE_FORWARD, USER_GROUP_INVITE,
                                    USER_TRADE_REQUEST, USER_CLEAR_TARGET, USER_SCAN_CARGO};
    for (unsigned index = 0; index < 0x10; ++index)
    {
        RegisterEvent(EVENTS[index]);
    }
    m_FirstUpdate = 1;
}

CHUDTarget::~CHUDTarget()
{
    // FUN_004e0cd0: clears DAT_00674b04; the rest is member and base destructors.
    g_HUDTargetPanel = nullptr;
}

bool CHUDTarget::Create(CWin3D* newParent, void* data)
{
    // FUN_004e0ee0 (this = the WinControl face).
    Vector const zero = {0.0f, 0.0f, 0.0f};

    Vector const backgroundPos = {-0.3405f, -0.243f, -0.91f};
    m_ViewPanel = CreateStaticControl("TargetBackground", "Interface\\hud\\HUD_target.cmp",
                                    &backgroundPos, nullptr, &zero, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0,
                                    &zero);

    Vector const minimizedPos = {-0.4105f, -0.37f, -1.0f};
    m_MinimizedFrame = CreateStaticControl("TargetMinimizedFrame",
                                         "Interface\\hud\\HUD_target_min.cmp", &minimizedPos,
                                         nullptr, &zero, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, &zero);

    // The collapsed hit box.
    m_HalfExtents.x = 0.109f;  // 0x3ddf3b64
    m_HalfExtents.y = 0.02f;   // 0x3ca3d70a
    m_HalfExtents.z = 0.0f;
    m_HitOffset.x = -0.402f;   // 0xbecdd2f2
    m_HitOffset.y = -0.371f;   // 0xbebdf3b6
    m_HitOffset.z = 0.0f;

    Vector const toggleHalf = {0.02f, 0.02f, 0.0f};
    m_ToggleButton = CreateButtonControl("HudTargetOpen", "interface\\hud\\hud_ShipTarget.3db",
                                       nullptr, "ui_window_open", nullptr, &m_HomePosition,
                                       nullptr, &toggleHalf, 0, 1, 0, 0, IDS_TIP_TARGET_STATUS, 0, 0);
    m_ToggleButton->SetProperty(BUTTON_PROP_SPIN, 1, 0);

    Vector const shipNamePos = {-0.488f, -0.2f, 0.0f};
    m_ShipName = CreateTextControl("TargetShipName", "HudSmall", &shipNamePos, nullptr, 0.205f,
                                 0.03f, 1.0f, 0, 1, 0, 1);
    m_ShipName->SetProperty(TEXT_PROP_TYPEWRITER, 1, 0x14);
    m_ShipName->m_HomeOffset = shipNamePos;

    Vector const subNamePos = {-0.488f, -0.218f, 0.0f};
    m_SubtargetName = CreateTextControl("SubtargetName", "HudSmall", &subNamePos, nullptr, 0.205f,
                                      0.03f, 1.0f, 0, 1, 0, 1);
    m_SubtargetName->SetProperty(TEXT_PROP_TYPEWRITER, 1, 0x14);
    m_SubtargetName->m_HomeOffset = subNamePos;

    Vector const smallHalf = {0.014f, 0.014f, 0.0f}; // 0x3c656042

    Vector const previousPos = {-0.262f, -0.237f, 0.0f};
    m_PreviousButton = CreateButtonControl("TargetPreviousButton",
                                         "interface\\hud\\HUD_previoussub.3db", nullptr,
                                         "ui_item_select", nullptr, &previousPos, nullptr,
                                         &smallHalf, 0, 1, 0, 0, IDS_TIP_PREVIOUS_SUB_TARGET, 0, 0);

    Vector const nextPos = {-0.262f, -0.268f, 0.0f};
    m_NextButton = CreateButtonControl("TargetNextButton", "interface\\hud\\HUD_nextsub.3db",
                                     nullptr, "ui_item_select", nullptr, &nextPos, nullptr,
                                     &smallHalf, 0, 1, 0, 0, IDS_TIP_NEXT_SUB_TARGET, 0, 0);

    Vector const scanPos = {-0.411f, -0.37f, 0.0f};
    m_ScanButton = CreateButtonControl("TargetScanButton",
                                     "interface\\hud\\HUD_scanshipinactive.3db", nullptr,
                                     "ui_item_select", nullptr, &scanPos, nullptr, &smallHalf, 0,
                                     1, 0, 0, IDS_TIP_START_SCANNER, 0, USER_SCAN_CARGO);

    m_TractorButton = CreateButtonControl("TargetTractorButton",
                                        "interface\\hud\\HUD_tractorbeam2.3db", nullptr,
                                        "ui_item_select", nullptr, &scanPos, nullptr, &smallHalf,
                                        0, 1, 0, 0, IDS_TIP_TOGGLE_TRACTOR_BEAM, 0, USER_TRACTOR_BEAM);

    Vector const commPos = {-0.445f, -0.37f, 0.0f};
    m_CommButton = CreateButtonControl("TargetCommButton",
                                     "interface\\hud\\HUD_communication.3db", nullptr,
                                     "ui_item_select", nullptr, &commPos, nullptr, &smallHalf, 0,
                                     1, 0, 0, IDS_TIP_HAIL, 0, 0);

    m_RequestGroupButton = CreateButtonControl("TargetRequestGroupButton",
                                             "interface\\hud\\HUD_grouprequest.3db", nullptr,
                                             "ui_item_select", nullptr, &commPos, nullptr,
                                             &smallHalf, 0, 1, 0, 0, IDS_TIP_INVITE_TO_JOIN_GROUP, 0, 0);

    Vector const tradePos = {-0.202f, -0.37f, 0.0f};
    m_TradeButton = CreateButtonControl("TargetTradeButton", "interface\\hud\\HUD_trade.3db",
                                      nullptr, "ui_item_select", nullptr, &tradePos, nullptr,
                                      &smallHalf, 0, 1, 0, 0, IDS_TIP_REQUEST_TO_TRADE, 0, 0);

    Vector const closePos = {-0.386f, -0.308f, -0.5f};
    m_CloseButton = CreateButtonControl("TargetCloseButton",
                                      "interface\\NeuroNet\\Inventory\\x.3db", nullptr,
                                      "ui_select_item", nullptr, &closePos, nullptr, &smallHalf, 0,
                                      1, 0, 0, IDS_TIP_CLOSE, 0, 0);

    Vector const contactListPos = {-0.343f, -0.37f, 0.0f};
    m_ContactListButton = CreateButtonControl("SwitchToContactList",
                                            "interface\\hud\\HUD_contactlist.3db", nullptr,
                                            "ui_select_item", nullptr, &contactListPos, nullptr,
                                            &smallHalf, 0, 1, 0, 0, IDS_TIP_SWITCH_TO_CONTACT_LIST, 0, USER_CONTACT_LIST);

    Vector const targetPos = {-0.377f, -0.37f, 0.0f};
    m_TargetButton = CreateButtonControl("SwitchToTarget",
                                       "interface\\HUD\\HUD_targetedobject.3db", nullptr,
                                       "ui_select_item", nullptr, &targetPos, nullptr, &smallHalf,
                                       0, 1, 0, 0, IDS_TIP_SWITCH_TO_TARGET, 0, USER_SWITCH_TO_TARGET);

    Vector const nextEnemyPos = {-0.479f, -0.37f, 0.0f};
    m_NextEnemyButton = CreateButtonControl("NextEnemyButton",
                                          "interface\\HUD\\HUD_nextenemy.3db", nullptr,
                                          "ui_select_item", nullptr, &nextEnemyPos, nullptr,
                                          &smallHalf, 0, 1, 0, 0, IDS_TIP_CLOSEST_ENEMY, 0, USER_CLOSEST_ENEMY);

    Vector const formationPos = {-0.278f, -0.37f, 0.0f};
    m_FormationButton = CreateButtonControl("FormationList",
                                          "interface\\HUD\\HUD_formation.3db", nullptr,
                                          "ui_select_item", nullptr, &formationPos, nullptr,
                                          &smallHalf, 0, 1, 0, 0, IDS_TIP_FORMATION_MEMBERS, 0, USER_FORMATION_LIST);
    m_FormationButton->Hide();

    Vector const rankPos = {-0.49f, -0.361f, 0.0f};
    m_RankText = CreateTextControl("TargetRankText", "HudSmall", &rankPos, nullptr, 0.228f, 0.03f,
                                 0.9f, 0, 1, IDS_TIP_TOUGHNESS_RATING, 1);

    HideExpandedControls(true);
    m_PreviousButton->Hide();
    m_NextButton->Hide();
    m_TradeButton->Hide();
    m_ContactListButton->SetProperty(WIN_PROP_LIT, m_Mode == TARGET_PANEL_CONTACT_LIST ? 1 : 0, 0);
    m_TargetButton->SetProperty(WIN_PROP_LIT, m_Mode == TARGET_PANEL_TARGET ? 1 : 0, 0);

    // Retail clones the StyleNode twice: the list takes a clone of the clone, and the first
    // clone is deleted.
    {
        CStyleNode style(TEXT_STYLE_NOTICE);
        CRDLNode* const clone = style.Clone();
        RdlAppendNode(m_StyleList, clone->Clone());
        delete clone;
    }
    if (LoadIDsIntoRdl(IDS_TRADE_REQUEST_SENT_TO, m_StyleList))
    {
        RdlRemoveLastParagraph(m_StyleList);
    }

    SetOffset(0.0f, 0.0f, -1.0f);
    SetPosition(&m_Position);
    return CWin3D::Create(newParent, data);
}

// =============================================================================================
// HUDItem face
// =============================================================================================

void CHUDTarget::ToggleExpanded()
{
    // FUN_004e2fe0: nothing while either animation runs.
    if (CButtonMover::IsActive() || CButtonScaler::IsActive())
    {
        return;
    }

    if (m_Expanded == 0)
    {
        // Opening: slide the toggle from its rest spot to the panel corner and drop the bottom
        // row from y -0.37 to -0.4.
        CButtonMover::Start(ANIM_SECONDS);
        CButtonMover::AddButton(m_ToggleButton, &m_HomePosition, &TOGGLE_OPEN);

        CWinControl* const row[8] = {m_NextEnemyButton, m_ScanButton, m_TractorButton,
                                    m_CommButton, m_RequestGroupButton, m_ContactListButton,
                                    m_TargetButton, m_MinimizedFrame};
        float const rowX[8] = {-0.479f, -0.411f, -0.411f, -0.445f,
                               -0.445f, -0.343f, -0.377f, -0.4105f};
        float const rowZ[8] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, -1.0f};
        for (int index = 0; index < 8; ++index)
        {
            Vector const fromPos = {rowX[index], ROW_Y, rowZ[index]};
            Vector const toPos = {rowX[index], ROW_LOWERED_Y, rowZ[index]};
            CButtonMover::AddButton(row[index], &fromPos, &toPos);
        }

        m_LabelRefreshTimer = ONE;
        m_ShipName->SetProperty(TEXT_PROP_TYPEWRITER, 1, 0x14);
        m_SubtargetName->SetProperty(TEXT_PROP_TYPEWRITER, 1, 0x14);
        return;
    }

    // Closing: hide the panel controls, shrink the view panel 1.0 -> 0.1, hide the formation
    // button's flags.
    HideExpandedControls(true);
    CButtonScaler::Start(ANIM_SECONDS);
    CButtonScaler::AddButton(m_ViewPanel, ONE, SCALE_SMALL);
    ClearFlagBits(m_FormationButton);
}

void CHUDTarget::HideExpandedControls(bool hideFlag)
{
    // FUN_004e1930.
    uintptr_t const hide = hideFlag ? 1 : 0;
    m_ViewPanel->SetProperty(WIN_PROP_HIDE, hide, 0);
    m_ShipName->SetProperty(WIN_PROP_HIDE, hide, 0);
    m_SubtargetName->SetProperty(WIN_PROP_HIDE, hide, 0);
    m_CloseButton->SetProperty(WIN_PROP_HIDE, hide, 0);
    m_RankText->SetProperty(WIN_PROP_HIDE, hide, 0);
    m_PreviousButton->SetProperty(WIN_PROP_HIDE, hide, 0);
    m_NextButton->SetProperty(WIN_PROP_HIDE, hide, 0);
    m_TradeButton->SetProperty(WIN_PROP_HIDE, hide, 0);
}

void CHUDTarget::DrawViewObject()
{
    // FUN_004e3c90 -- the target view, drawn by CHUDTargetBase::Draw right after m_ViewPanel.
    IObjRW* const view = WatchedObjRw(m_ViewObject);
    if (view == nullptr)
    {
        return;
    }
    if (WatchedObjRw(CHUDItem::m_Target) == nullptr)
    {
        return;
    }
    if (GetGameOption(GAME_OPT_SHIP_WIRES) == 0)
    {
        return;
    }
    if (m_Mode != TARGET_PANEL_TARGET)
    {
        return;
    }

    // The GL viewport saved (FUN_00422390, GL_VIEWPORT), the view camera pointed at the object.
    int savedViewport[4];
    Win3DGetViewport(0xba2, savedViewport);
    SetupViewCamera(GetGameOption(GAME_OPT_TARGET_WINDOW_LOCK) != 0, -0.0125f);

    // A CSimple (class & 3) is drawn -- as a wire sphere when m_TypeBits & 7, else as
    // its coloured part cache -- and the scan sweep over it; anything else draws nothing.
    CSimple* simple = nullptr;
    CObject* const object = CObjectOfObjRw(WatchedObjRw(m_ViewObject));
    if (object != nullptr && IsObjectClass(object, CObject::CLASS_SIMPLE))
    {
        simple = static_cast<CSimple*>(object);
        if ((simple->m_TypeBits & (OBJ_MOON | OBJ_PLANET | OBJ_SUN)) != 0)
        {
            // The chrome colour at 80 % per byte (0.8f is DAT_005d8d40) as the current colour,
            // and a 16 x 16 sphere of the hierarchy radius in the object's transform (slot 4,
            // ICF-folded with get_transform).
            Win3DDisable(WIN3D_DEPTH_TEST);
            m_ViewCamera.SetFovY(45.0f);
            Win3DApplyCameraPerspective(AsCamera(&m_ViewCamera));
            unsigned char const* const chrome = g_HUDChromeColorRGBA; // DAT_00679bb4
            unsigned char colour[4];
            for (int byte = 0; byte < 4; ++byte)
            {
                int const scaled = (int)((double)chrome[byte] *
                                                    (double)0.8f);
                int clamped = scaled;
                if (clamped < 0)
                {
                    clamped = 0;
                }
                else if (clamped > 0xff)
                {
                    clamped = 0xff;
                }
                colour[byte] = (unsigned char)clamped;
            }
            Win3DColor4Ubv(colour);
            Vector center;
            float const radius = simple->GetPhysicalRadiusR(center);
            IObjRW* const viewed = WatchedObjRw(m_ViewObject);
            Win3DDrawWireSphere(&m_ViewCamera, &viewed->GetTransform(), radius, 0x10, 0x10);
        }
        else
        {
            // The part cache (FUN_00406510) in the object's transform (slot 4).
            ColourViewParts();
            IObjRW* const viewed = WatchedObjRw(m_ViewObject);
            m_PartCache.Draw(AsCamera(&m_ViewCamera),
                           &viewed->GetTransform());
        }
        DrawScanSweep();
    }

    // The Win3D camera back and the saved viewport (FUN_00421620).
    Win3DApplyCamera(AsCamera(Win3DGetCamera()));
    Win3DSetViewportRect(savedViewport[0], savedViewport[1], savedViewport[2], savedViewport[3],
                         "E:\\FL\\Scratch\\Source\\Client\\space\\HUD_Target.cpp", 0x642);

    // A flashing sub-target of a CEqObj -- its centre of mass, else the object's position --
    // projected through the view camera gets the bracket.
    if (m_SubTargetFlash.m_SubID == SUBOBJ_ID_NONE)
    {
        return;
    }
    if (simple == nullptr || !IsObjectClass(simple, CObject::CLASS_EQ_OBJ))
    {
        return;
    }
    CEqObj* const eqObj = static_cast<CEqObj*>(static_cast<CObject*>(simple));
    Vector where;
    if (!eqObj->GetSubObjCenterOfMass(m_SubTargetFlash.m_SubID, where))
    {
        where = WatchedObjRw(m_ViewObject)->GetPosition();
    }
    Vector screen;
    if ((unsigned char)AsCamera(&m_ViewCamera)->ProjectVec(&screen, &where) == 0)
    {
        return;
    }
    m_SubTargetFlash.Draw(Win3DGetCamera(), &screen.x);
}

void CHUDTarget::UpdateLabels()
{
    // FUN_004e3f80.
    if (m_ShipName == nullptr || m_SubtargetName == nullptr)
    {
        return;
    }
    m_ShipName->Hide();
    m_SubtargetName->Hide();
    m_ShipName->SetProperty(TEXT_PROP_SET_IDS, 1, 0);
    m_SubtargetName->SetProperty(TEXT_PROP_SET_IDS, 1, 0);

    CObject* const object = CObjectOfObjRw(WatchedObjRw(m_ViewObject));
    if (object == nullptr || !IsObjectClass(object, CObject::CLASS_SIMPLE))
    {
        return;
    }
    CSimple* const simple = static_cast<CSimple*>(object);

    // SetProperty(1, x) takes "hide", so every show below is !bShow.
    bool const show =
        m_Expanded != 0 && !CButtonMover::IsActive() && !CButtonScaler::IsActive();
    uintptr_t const hide = show ? 0 : 1;

    wchar_t idsText[0x80];
    wchar_t subName[0x100];

    // An unvisited solar shows only its type caption.
    if (HUDIsUnvisitedSolar(simple))
    {
        subName[0] = 0;
        if (GetIDsStringWWithRawFallback(HUDObjectTypeIDs(simple), idsText, 0x80) == 0)
        {
            idsText[0] = 0;
        }
        wcscpy(subName, idsText);
        m_ShipName->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(subName), 0);
        m_ShipName->SetProperty(WIN_PROP_HIDE, hide, 0);
        m_SubtargetName->Hide();
        return;
    }

    // CShip retail +0x2bd: a player's ship.
    CShip* const ship = IsObjectClass(object, CObject::CLASS_SHIP) ? static_cast<CShip*>(object) : nullptr;
    bool const playerShip = ship != nullptr && ship->m_IsPlayer != 0;

    // The font and the rest position: the home offset (+0x2d4) copied to the offset (+0xa8),
    // a player ship's y lowered by 0.004 (DAT_005d7bf0, subtracted in double, rounded to float).
    CNNTextControl* const labels[2] = {m_ShipName,
                                      m_SubtargetName};
    for (int index = 0; index < 2; ++index)
    {
        CNNTextControl* const label = labels[index];
        label->SetFont(playerShip ? m_PlayerNameFont : m_SmallFont);
        label->m_Offset = label->m_HomeOffset;
        if (playerShip)
        {
            label->m_Offset.y = (float)((double)label->m_Offset.y - 0.004);
        }
        label->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&label->m_Offset), 0);
    }

    // The name line (Mode 0) with the faction short name.
    HUDWideText caption = {nullptr, 0};
    if (HUDBuildObjectCaption(simple, &caption, CAPTION_NAME, true))
    {
        m_ShipName->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(caption.m_Text), 0);
        m_ShipName->SetProperty(WIN_PROP_HIDE, hide, 0);
        // The flashing sub-target's name, when it has one.
        bool subDone = false;
        if (m_SubTargetFlash.m_SubID != SUBOBJ_ID_NONE)
        {
            GetSubTargetName(subName);
            if (subName[0] != 0)
            {
                m_SubtargetName->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(subName), 0);
                m_SubtargetName->SetProperty(WIN_PROP_HIDE, hide, 0);
                subDone = true;
            }
        }
        if (!subDone)
        {
            // Otherwise the location line (Mode 1) -- the label keeps its old text when that
            // fails, and is shown either way.
            if (HUDBuildObjectCaption(simple, &caption, CAPTION_LOCATION, true))
            {
                m_SubtargetName->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(caption.m_Text), 0);
            }
            m_SubtargetName->SetProperty(WIN_PROP_HIDE, hide, 0);
        }
    }
    else
    {
        // No caption -- the name and sub-name built by hand.
        wchar_t nameText[0x100];
        wchar_t subText[0x100];
        nameText[0] = 0;
        subText[0] = 0;
        if (HUDIsUnvisitedSolar(simple))
        {
            if (GetIDsStringWWithRawFallback(HUDObjectTypeIDs(simple), idsText, 0x80) == 0)
            {
                idsText[0] = 0;
            }
            wcscpy(nameText, idsText);
        }
        else
        {
            // The pilot name, the sub-target or ship group name, and the ids_name when there is
            // no pilot name.
            bool havePilot = false;
            HUDWideText pilot = {nullptr, 0};
            GetShipPilotName(object, &pilot);
            if (pilot.m_Text != nullptr && pilot.m_Text[0] != 0)
            {
                wcscpy(nameText, pilot.m_Text);
                havePilot = true;
            }
            if (m_SubTargetFlash.m_SubID != SUBOBJ_ID_NONE)
            {
                GetSubTargetName(subName);
                if (subName[0] != 0)
                {
                    wcscpy(subText, subName);
                }
            }
            else if (ship != nullptr)
            {
                unsigned const group = ship->GetGroupName();
                if (group != 0)
                {
                    if (GetIDsStringWWithRawFallback(group, idsText, 0x80) == 0)
                    {
                        idsText[0] = 0;
                    }
                    wcscpy(subText, idsText);
                }
            }
            if (!havePilot)
            {
                wchar_t archName[0x80];
                if (GetIDsStringWWithRawFallback(GetObjectIDsName(object), archName, 0x80) == 0)
                {
                    archName[0] = 0;
                }
                wcscpy(nameText, archName);
            }
            if (pilot.m_Text != nullptr)
            {
                free(pilot.m_Text);
            }
        }
        m_ShipName->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(nameText), 0);
        m_ShipName->SetProperty(WIN_PROP_HIDE, hide, 0);
        m_SubtargetName->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(subText), 0);
        m_SubtargetName->SetProperty(WIN_PROP_HIDE, hide, 0);
    }

    if (caption.m_Text != nullptr)
    {
        free(caption.m_Text);
    }
}

void CHUDTarget::OnViewObjectChanged()
{
    // FUN_004e4690.
    m_SubTargetFlash.m_SubID = SUBOBJ_ID_NONE;
    // NN_Scanner is a Win3D window (nn_scanner.h), not a flat MenuUi record.
    CWin3D* const scanner = Win3DFindByName("NN_Scanner");
    if (scanner != nullptr)
    {
        scanner->ProcessMessage(WIN_MSG_HIDE, 0, 0);
    }

    IObjRW* const view = WatchedObjRw(m_ViewObject);
    if (view != nullptr)
    {
        CWin3D* const help = Win3DFindByName("NN_Help");
        if (help != nullptr)
        {
            // The view object into the open info window.
            static_cast<CNNHelp*>(help)->ShowObjectInfo(view);
        }

        // Both label colours from the reputation colour.
        if (WatchedObjRw(CHUDItem::m_Target) != nullptr && WatchedObjRw(m_ViewObject) != nullptr &&
            m_ShipName != nullptr && m_SubtargetName != nullptr)
        {
            unsigned long colour = 0;
            HUDReputationColor(&colour, WatchedObjRw(CHUDItem::m_Target), WatchedObjRw(m_ViewObject));
            m_ShipName->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&colour), 1);
            m_SubtargetName->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&colour), 1);
        }
        m_ShipName->SetProperty(TEXT_PROP_TYPEWRITER, 1, 0x14);
        m_SubtargetName->SetProperty(TEXT_PROP_TYPEWRITER, 1, 0x14);

        m_SubTargetCount = RebuildSubTargets(&m_SubTargets);

        // The root instance's hardpoints and every related instance's. Each archetype handle is
        // released (slot 15) before it is enumerated -- retail's order.
        m_HardpointNames.clear();
        const ArchetypeIndex rootArch =
            DALib::g_Engine->GetInstanceArchetype(view->GetIndex());
        DALib::g_Engine->ReleaseHandle(rootArch);
        DALib::g_Hardpoint->EnumerateHardpoints(&CollectHardpointName, rootArch, this);
        InstanceIndex cursor = INVALID_INSTANCE_INDEX;
        for (;;)
        {
            cursor = DALib::g_Engine->GetRelatedInstance(view->GetIndex(), 0,
                                                       cursor);
            if (cursor == INVALID_INSTANCE_INDEX)
            {
                break;
            }
            const ArchetypeIndex arch = DALib::g_Engine->GetInstanceArchetype(cursor);
            DALib::g_Engine->ReleaseHandle(arch);
            DALib::g_Hardpoint->EnumerateHardpoints(&CollectHardpointName, arch, this);
        }
        m_HardpointCount = (int)m_HardpointNames.size();
        m_HardpointCursor = 0;

        m_ClearPlayerTarget = 0;
        IObjRW* const player = GetPlayerObjRW();
        if (WatchedObjRw(m_ViewObject) != nullptr && player != nullptr)
        {
            // The view's attitude towards the player.
            if (GetAttitudeClass(player, WatchedObjRw(m_ViewObject)) == -1)
            {
                m_ClearPlayerTarget = 1;
            }
        }
        if (scanner != nullptr)
        {
            OpenScanner();
        }
    }

    if (g_TradeRequested != 0 || NNTradeIsOpen())
    {
        WithdrawTrade();
    }
}

// =============================================================================================
// WinControl face
// =============================================================================================

intptr_t CHUDTarget::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // FUN_004e19e0.
    if (msg == WIN_NOTIFY_CLICK)
    {
        if (a == reinterpret_cast<uintptr_t>(m_CloseButton))
        {
            ToggleExpanded();
            return 1;
        }
        IObjRW* const view = WatchedObjRw(m_ViewObject);
        if (view != nullptr)
        {
            if (a == reinterpret_cast<uintptr_t>(m_NextButton) ||
                a == reinterpret_cast<uintptr_t>(m_PreviousButton))
            {
                if (a == reinterpret_cast<uintptr_t>(m_NextButton))
                {
                    SelectNextSubTarget();
                }
                else
                {
                    SelectPreviousSubTarget();
                }
                UpdateLabels();
                m_SubtargetName->SetProperty(TEXT_PROP_TYPEWRITER, 1, 0x14);
                return 1;
            }
            if (a == reinterpret_cast<uintptr_t>(m_RequestGroupButton))
            {
                if (GetPlayerObjRW() == nullptr)
                    return 1;

                CObject* const object = CObjectOfObjRw(WatchedObjRw(m_ViewObject));
                if (object != nullptr && IsObjectClass(object, CObject::CLASS_SHIP) &&
                    static_cast<CSimple*>(object)->m_OwnerPlayer != 0)
                {
                    // Only the low byte of the result is returned.
                    return (unsigned char)HUDPostCommand(USER_GROUP_INVITE, 0);
                }
                return 1;
            }
            if (a == reinterpret_cast<uintptr_t>(m_CommButton))
            {
                IObjRW* const player = GetPlayerObjRW();
                if (player == nullptr)
                    return 1;

                // Evaluated in retail's order: the system id first.
                unsigned const systemID = GetPlayerStarSystemIDRetail();
                unsigned const viewID = view->GetID();
                unsigned const playerID = player->GetID();
                g_Server->Hail(playerID, viewID, systemID);
                return 1;
            }
            if (a == reinterpret_cast<uintptr_t>(m_TradeButton))
            {
                return (unsigned char)HUDPostCommand(USER_TRADE_REQUEST, 0);
            }
        }
    }
    return CHUDTargetBase::SetProperty(msg, a, b);
}

void CHUDTarget::Draw()
{
    // FUN_004e1bb0.
    if (IsSpaceInitInProgress())
    {
        return;
    }
    if (IsLetterboxVisible())
    {
        return;
    }
    if ((CButtonMover::IsActive() || CButtonScaler::IsActive()) && m_TradeButton != nullptr &&
        (m_TradeButton->m_Flags & WIN3D_VISIBLE) != 0)
    {
        m_TradeButton->Draw();
    }
    if (CButtonScaler::IsActive())
    {
        m_ViewPanel->Draw();
        return;
    }
    CHUDTargetBase::Draw();
}

void CHUDTarget::Update()
{
    // FUN_004e1c20 (this = the WinControl face).
    if (m_FirstUpdate != 0)
    {
        m_FirstUpdate = 0;
        unsigned char const sessionExpanded = TestGameSessionFlags(SESSION_TARGET_PANEL_EXPANDED) ? 1 : 0;
        if (sessionExpanded != m_Expanded)
        {
            ToggleExpanded();
        }
    }

    // Keep the player's target valid, then drop a target that is cloaked (a ship with +0x140
    // >= 1.0) or -- unless the gameobj byte +0xa8 is set -- more than 10 km away.
    IObjRW* const synced = SyncPlayerTarget();
    if (synced != nullptr && WatchedObjRw(CHUDItem::m_Target) != nullptr)
    {
        CClientGameobj* const gameobj = ClientObjDB_FindObject(synced->GetID(), 1);
        if (gameobj != nullptr)
        {
            CObject const* const object = gameobj->Cobject();
            bool clear = false;
            // A NaN cloak counts as cloaked.
            if (object != nullptr && IsObjectClass(object, CObject::CLASS_SHIP) &&
                !(static_cast<CEqObj const*>(object)->m_CloakPercent < ONE))
            {
                clear = true;
            }
            else if (GameobjByteA8(gameobj) == 0)
            {
                Vector const& from = gameobj->GetPosition();
                Vector const& to = WatchedObjRw(CHUDItem::m_Target)->GetPosition();
                float const dx = to.x - from.x;
                float const dy = to.y - from.y;
                float const dz = to.z - from.z;
                // Summed in retail's order.
                if ((dx * dx + dz * dz) + dy * dy > FAR_TARGET_SQUARED)
                {
                    clear = true;
                }
            }
            if (clear)
            {
                ClearTargetOf(WatchedObjRw(CHUDItem::m_Target));
            }
        }
    }

    if (CButtonMover::IsActive() || CButtonScaler::IsActive())
    {
        // The toggle is hidden while the close (scaler) runs.
        uintptr_t const hide = (m_Expanded != 0 && !CButtonMover::IsActive()) ? 1 : 0;
        m_ToggleButton->SetProperty(WIN_PROP_HIDE, hide, 0);
        CButtonScaler::Update();
        UpdateTradeButton();
        CHUDTargetBase::Update();
        return;
    }

    if (m_Expanded != 0)
    {
        // The formation button -- in formation (behaviour 10), with followers
        // (single player) or in a group of at least two live members that holds the player
        // (multiplayer, when the player leads or is the group's first member).
        unsigned char formation = 0;
        IObjRW* const player = GetPlayerObjRW();
        CObject* const playerObject = CObjectOfObjRw(player);
        if (playerObject != nullptr && IsObjectClass(playerObject, CObject::CLASS_SHIP))
        {
            CShip* const ship = static_cast<CShip*>(playerObject);
            IBehaviorManager* const behavior = ship->GetBehaviorInterface();
            if (behavior != nullptr)
            {
                formation = (behavior->m_CurrentBehaviorIndex == BEHAVIOR_FORMATION) ? 1 : 0;
            }
            if (SinglePlayer())
            {
                if (formation == 0 && !ship->m_FormationFollowers.empty())
                {
                    formation = 1;
                }
            }
            else
            {
                int const members = (int)RetailU32QueueSize();
                // Retail tests the watched pointer (+0x1b8) and the IObjRW 8 below it for null.
                uintptr_t const rawLeader =
                    reinterpret_cast<uintptr_t>(ship->m_FormationLeader.Target());
                bool count = rawLeader != 0 && rawLeader != 8;
                if (!count && members != 0 && RetailU32QueueAt(0) == ship->m_ID)
                {
                    count = true;
                }
                if (count)
                {
                    int live = 0;
                    bool foundPlayer = false;
                    for (int index = 0; index < members; ++index)
                    {
                        unsigned const memberID = RetailU32QueueAt((unsigned)index);
                        if (memberID != 0 && ClientObjDB_FindObject(memberID, 1) != nullptr)
                        {
                            if (memberID == player->GetID())
                            {
                                foundPlayer = true;
                            }
                            ++live;
                        }
                    }
                    if (live > 1 && foundPlayer)
                    {
                        formation = 1;
                    }
                }
            }
        }
        m_FormationButton->SetProperty(WIN_PROP_HIDE, formation == 0 ? 1 : 0, 0);
        if (formation == 0 && m_Mode == TARGET_PANEL_FORMATION)
        {
            m_Mode = TARGET_PANEL_CONTACT_LIST;
        }
        m_FormationAvailable = formation;
    }

    // The player ship's current target becomes the view object.
    CShip* playerShip = nullptr;
    {
        CObject* const targetObject = CObjectOfObjRw(WatchedObjRw(CHUDItem::m_Target));
        if (targetObject != nullptr && IsObjectClass(targetObject, CObject::CLASS_SHIP))
        {
            playerShip = static_cast<CShip*>(targetObject);
            IObjRW* const current = SyncPlayerTarget();
            if (current == nullptr && m_HadViewObject != 0 && m_Expanded != 0)
            {
                m_Mode = TARGET_PANEL_CONTACT_LIST;
            }
            SetViewObject(current);
            m_HadViewObject = (WatchedObjRw(m_ViewObject) != nullptr) ? 1 : 0;
        }
    }

    if (m_Mode != m_ShownMode)
    {
        m_ContactListButton->SetProperty(WIN_PROP_LIT, m_Mode == TARGET_PANEL_CONTACT_LIST ? 1 : 0, 0);
        m_TargetButton->SetProperty(WIN_PROP_LIT, m_Mode == TARGET_PANEL_TARGET ? 1 : 0, 0);
        m_FormationButton->SetProperty(WIN_PROP_LIT, m_Mode == TARGET_PANEL_FORMATION ? 1 : 0, 0);
    }

    // The target was lost while flagged unfriendly -- post 0x26 (next target) and play UI
    // sound 0x23 when that found one.
    if (WatchedObjRw(m_ViewObject) == nullptr && m_ClearPlayerTarget != 0)
    {
        m_ClearPlayerTarget = 0;
        HUDPostCommand(USER_CLOSEST_ENEMY, 0);
        if (SyncPlayerTarget() != nullptr)
        {
            PlayOrRewindUISoundSlot(UI_SOUND_TARGET_CHANGE);
        }
    }

    if (m_Expanded != 0 && m_Mode != TARGET_PANEL_TARGET)
    {
        if (m_ShownMode == TARGET_PANEL_TARGET)
        {
            // Leaving the target view: hide every child, then show this panel, the view panel,
            // the close button and the three switches again.
            SetHiddenWithChildren(true);
            m_Flags |= WIN3D_ACTIVE | WIN3D_VISIBLE;
            SetFlagBits(m_ViewPanel);
            SetFlagBits(m_CloseButton);
            SetFlagBits(m_ContactListButton);
            SetFlagBits(m_NextEnemyButton);
            SetFlagBits(m_TargetButton);
            m_FormationButton->SetProperty(WIN_PROP_HIDE, m_FormationAvailable == 0 ? 1 : 0, 0);
            m_LabelRefreshTimer = ONE;
        }
        m_ShownMode = m_Mode;
        CWin3D::Update();
        CButtonMover::Update();
        CButtonScaler::Update();
        UpdateButtons(false);
        return;
    }

    if (m_Expanded != 0 && m_ShownMode != TARGET_PANEL_TARGET)
    {
        m_ShownMode = m_Mode;
        SetFlagBits(m_ShipName);
        SetFlagBits(m_SubtargetName);
        SetFlagBits(m_RankText);
        SetFlagBits(m_PreviousButton);
        SetFlagBits(m_NextButton);
        SetFlagBits(m_TradeButton);
        ClearFlagBits(m_ToggleButton);
    }

    CHUDTargetBase::Update();

    if (playerShip != nullptr && WatchedObjRw(m_ViewObject) != nullptr)
    {
        unsigned short const sub = playerShip->GetSubTarget();
        bool const changed = sub != m_SubTargetFlash.m_SubID;
        m_SubTargetFlash.Update((float)GetClientFrameTimeCapped(), sub);
        if (m_Expanded != 0 && changed)
        {
            UpdateLabels();
            m_SubtargetName->SetProperty(TEXT_PROP_TYPEWRITER, 1, 0x14);
        }
        UpdateButtons(true);
        return;
    }

    m_ShipName->Hide();
    m_SubtargetName->Hide();
    m_RankText->Hide();
    ClearFlagBits(m_PreviousButton);
    ClearFlagBits(m_NextButton);
    ClearFlagBits(m_TradeButton);
    UpdateButtons(true);
}

bool CHUDTarget::MouseEvent(Win3DMouseEvent const* event)
{
    // FUN_004e4af0: a release (-1) hides the tool tip; with a picked sub-target and button 2 it
    // plays UI sound 0x18 and routes command 0x1c {view id, m_SubTargetID} to the camera.
    if (event->button != WIN3D_MOUSE_LEFT)
        return true;

    NNToolTipHideGlobal();
    IObjRW* const view = WatchedObjRw(m_ViewObject);
    if (m_SubTargetID == SUBOBJ_ID_NONE || event->action != WIN3D_MOUSE_PRESS || view == nullptr)
        return true;

    PlayOrRewindUISoundSlot(UI_SOUND_HUD_SUBTARGET);
    SpaceCommand command = {};
    command.postedFlag = 1;
    command.id = USER_SET_TARGET;
    command.objectID = view->GetID();
    command.subObjectID = m_SubTargetID;
    SpaceSendCommand(&command);
    return true;
}

// =============================================================================================
// Animation faces
// =============================================================================================

void CHUDTarget::OnMoveFinished()
{
    // FUN_004e3320.
    if (m_Expanded == 0)
    {
        // The slide ended: show the panel controls, hide the toggle and the minimized frame,
        // grow the view panel 0.1 -> 1.0.
        HideExpandedControls(false);
        ClearFlagBits(m_ToggleButton);
        ClearFlagBits(m_MinimizedFrame);
        CButtonScaler::Start(ANIM_SECONDS);
        CButtonScaler::AddButton(m_ViewPanel, SCALE_SMALL, ONE);
        CButtonScaler::Update();
        return;
    }

    // The collapse ended.
    m_Expanded = 0;
    SetGameSessionFlags(SESSION_TARGET_PANEL_EXPANDED, false);
    m_ContactListButton->SetProperty(WIN_PROP_LIT, m_Mode == TARGET_PANEL_CONTACT_LIST ? 1 : 0, 0);
    m_TargetButton->SetProperty(WIN_PROP_LIT, m_Mode == TARGET_PANEL_TARGET ? 1 : 0, 0);
    m_FormationButton->SetProperty(WIN_PROP_LIT, m_Mode == TARGET_PANEL_FORMATION ? 1 : 0, 0);
    m_HalfExtents = {0.109f, 0.02f, 0.0f};
    m_HitOffset = {-0.402f, -0.371f, 0.0f};
    m_LabelRefreshTimer = ONE;
}

void CHUDTarget::OnScaleFinished()
{
    // FUN_004e3480.
    if (m_Expanded == 0)
    {
        // The view panel reached full size: the panel is open.
        m_Expanded = 1;
        SetGameSessionFlags(SESSION_TARGET_PANEL_EXPANDED, true);
        float const topY = -0.171f; // 0xbe2f1aa0
        SetPos(m_NextEnemyButton, -0.465f, topY, 0.0f);
        SetPos(m_ScanButton, -0.397f, topY, 0.0f);
        SetPos(m_TractorButton, -0.397f, topY, 0.0f);
        SetPos(m_CommButton, -0.431f, topY, 0.0f);
        SetPos(m_RequestGroupButton, -0.431f, topY, 0.0f);
        SetPos(m_ContactListButton, -0.295f, topY, 0.0f);
        SetPos(m_TargetButton, -0.329f, topY, 0.0f);
        SetPos(m_FormationButton, -0.363f, topY, 0.0f);

        if (m_Mode != TARGET_PANEL_TARGET)
        {
            SetHiddenWithChildren(true);
            m_Flags |= WIN3D_ACTIVE | WIN3D_VISIBLE;
            SetFlagBits(m_ViewPanel);
            SetFlagBits(m_CloseButton);
            ClearFlagBits(m_ShipName);
            ClearFlagBits(m_SubtargetName);
            ClearFlagBits(m_RankText);
            ClearFlagBits(m_PreviousButton);
            ClearFlagBits(m_NextButton);
            ClearFlagBits(m_TradeButton);
        }
        else
        {
            ClearFlagBits(m_ToggleButton);
            ClearFlagBits(m_MinimizedFrame);
            UpdateLabels();
            SetFlagBits(m_RankText);
            SetFlagBits(m_PreviousButton);
            SetFlagBits(m_NextButton);
            SetFlagBits(m_TradeButton);
        }

        m_LabelRefreshTimer = ONE;
        SetFlagBits(m_ContactListButton);
        SetFlagBits(m_TargetButton);
        SetFlagBits(m_NextEnemyButton);
        SetFlagBits(m_TargetButton); // retail sets it (retail +0x63c) twice
        m_FormationButton->SetProperty(WIN_PROP_HIDE, m_FormationAvailable == 0 ? 1 : 0, 0);
        m_ContactListButton->SetProperty(WIN_PROP_LIT, m_Mode == TARGET_PANEL_CONTACT_LIST ? 1 : 0, 0);
        m_TargetButton->SetProperty(WIN_PROP_LIT, m_Mode == TARGET_PANEL_TARGET ? 1 : 0, 0);
        m_FormationButton->SetProperty(WIN_PROP_LIT, m_Mode == TARGET_PANEL_FORMATION ? 1 : 0, 0);
        m_HalfExtents.x = 0.131f;  // 0x3e0624dd
        m_HalfExtents.y = 0.117f;  // 0x3def9db2
        m_HalfExtents.z = 0.0f;
        m_HitOffset.x = -0.379f;   // 0xbec20c4a
        m_HitOffset.y = -0.266f;   // 0xbe883127
        m_HitOffset.z = 0.0f;
        return;
    }

    // The view panel shrank away: slide the toggle home and raise the bottom row back from
    // -0.4 to -0.37 (the buttons are put at -0.4 first, the minimized frame shown there).
    CButtonMover::Start(ANIM_SECONDS);
    CButtonMover::AddButton(m_ToggleButton, &TOGGLE_OPEN, &m_HomePosition);

    SetPos(m_NextEnemyButton, -0.479f, ROW_LOWERED_Y, 0.0f);
    SetPos(m_ScanButton, -0.411f, ROW_LOWERED_Y, 0.0f);
    SetPos(m_TractorButton, -0.411f, ROW_LOWERED_Y, 0.0f);
    SetPos(m_CommButton, -0.445f, ROW_LOWERED_Y, 0.0f);
    SetPos(m_RequestGroupButton, -0.445f, ROW_LOWERED_Y, 0.0f);
    SetPos(m_ContactListButton, -0.343f, ROW_LOWERED_Y, 0.0f);
    SetPos(m_TargetButton, -0.377f, ROW_LOWERED_Y, 0.0f);
    m_MinimizedFrame->Show();
    SetPos(m_MinimizedFrame, -0.4105f, ROW_LOWERED_Y, -1.0f);

    CWinControl* const row[8] = {m_NextEnemyButton, m_ScanButton, m_TractorButton,
                                m_RequestGroupButton, m_CommButton, m_ContactListButton,
                                m_TargetButton, m_MinimizedFrame};
    float const rowX[8] = {-0.479f, -0.411f, -0.411f, -0.445f,
                           -0.445f, -0.343f, -0.377f, -0.4105f};
    float const rowZ[8] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, -1.0f};
    for (int index = 0; index < 8; ++index)
    {
        Vector const fromPos = {rowX[index], ROW_LOWERED_Y, rowZ[index]};
        Vector const toPos = {rowX[index], ROW_Y, rowZ[index]};
        CButtonMover::AddButton(row[index], &fromPos, &toPos);
    }
}

// =============================================================================================
// Event::Handler face
// =============================================================================================

bool CHUDTarget::OnEvent(unsigned msgID)
{
    // FUN_004e2970 (this = the handler face): only with a player ship in space.
    if (HUDIsMousePickBlocked())
    {
        return false;
    }
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
    {
        return false;
    }
    CClientGameobj* const playerGameobj =
        static_cast<CClientGameobj*>(static_cast<IObjInspectImpl*>(player));
    if (playerGameobj->m_ManagerKind != ClientGameobjKind::SHIP)
    {
        return false;
    }
    CObject* const playerObject = CObjectOfObjRw(player);
    if (playerObject == nullptr || !IsObjectClass(playerObject, CObject::CLASS_SHIP))
    {
        return false;
    }
    CShip* const playerShipObject = static_cast<CShip*>(playerObject);
    // The player's gameobj; FUN_005449f0 / 00544b90 / 00544c30 are called on it directly.
    CClientShipGameobj* const playerShip = static_cast<CClientShipGameobj*>(playerGameobj);

    switch (msgID)
    {
    case USER_FIRE_FORWARD:
        static_cast<IObjAffect*>(player)->FireWeapons(nullptr, 0, nullptr,
                                                  (int)GetPlayerConnectionID());
        return true;

    case USER_PREV_ENEMY:
    case USER_NEXT_ENEMY:
    {
        IObjRW* const enemy = (msgID == USER_PREV_ENEMY) ? playerShipObject->PreviousEnemy()
                                              : playerShipObject->NextEnemy();
        if (enemy != nullptr)
        {
            playerShip->SetTargetWithGuns(enemy, SUBOBJ_ID_NONE);
        }
        return true;
    }

    case USER_CLOSEST_ENEMY:
    {
        IObjRW* const next =
            playerShip->PickNextTarget((int)GetPlayerConnectionID());
        if (next != nullptr)
        {
            playerShip->SetTargetWithGuns(next, SUBOBJ_ID_NONE);
        }
        return true;
    }

    case USER_TRACTOR_BEAM:
    {
        // The result is not read. Retail (0x004e2aa5) uses the ship without a test (null when
        // the panel watches no object or not a ship); the port then does nothing.
        CShip* const ship = HUDShipOfObjRw(WatchedObjRw(CHUDItem::m_Target));
        if (ship == nullptr)
            return true;
        playerShip->RequestTractor(ship->GetTarget());
        return true;
    }

    case USER_SCAN_CARGO:
    {
        m_LabelRefreshTimer = ONE;
        CWin3D* const scanner = Win3DFindByName("NN_Scanner");
        if (scanner == nullptr)
        {
            OpenScanner();
            return true;
        }
        scanner->ProcessMessage(WIN_MSG_HIDE, 0, 0);
        return true;
    }

    case 0xcc:
        m_LabelRefreshTimer = ONE;
        if (m_Expanded == 0)
        {
            return false;
        }
        if (m_Mode == TARGET_PANEL_TARGET)
        {
            UpdateLabels();
        }
        m_LabelRefreshTimer = ONE;
        return false;

    case USER_NEXT_SUBTARGET:
        SelectNextSubTarget();
        UpdateLabels();
        m_SubtargetName->SetProperty(TEXT_PROP_TYPEWRITER, 1, 0x14);
        return true;

    case USER_PREV_SUBTARGET:
        SelectPreviousSubTarget();
        UpdateLabels();
        m_SubtargetName->SetProperty(TEXT_PROP_TYPEWRITER, 1, 0x14);
        return true;

    case USER_CONTACT_LIST:
        m_Mode = TARGET_PANEL_CONTACT_LIST;
        if (m_Expanded == 0)
        {
            ToggleExpanded();
        }
        return true;

    case USER_FORMATION_LIST:
        m_Mode = TARGET_PANEL_FORMATION;
        if (m_Expanded == 0)
        {
            ToggleExpanded();
        }
        return true;

    case USER_MINIMIZE_HUD:
    case USER_TARGET:
        // Retail's jump table sends these into the ToggleExpanded calls of 0x54 / 0x59.
        ToggleExpanded();
        return true;

    case USER_SWITCH_TO_TARGET:
        m_Mode = TARGET_PANEL_TARGET;
        if (m_Expanded == 0)
        {
            ToggleExpanded();
        }
        m_LabelRefreshTimer = ONE;
        return true;

    case USER_GROUP_INVITE:
    {
        // Retail (0x004e2c6d) uses the ship without a test; the port then sends no invite.
        CShip* const ship = HUDShipOfObjRw(WatchedObjRw(CHUDItem::m_Target));
        if (ship == nullptr)
            return true;
        IObjRW* const shipTarget = ship->GetTarget();
        if (shipTarget == nullptr)
            return true;

        CObject const* const targetObject = shipTarget->Cobject();
        if (targetObject != nullptr && IsObjectClass(targetObject, CObject::CLASS_SHIP) &&
            static_cast<CSimple const*>(targetObject)->m_OwnerPlayer != 0)
        {
            // The group invite (opcode 0) to the target's owner.
            unsigned const owner =
                (unsigned)static_cast<CSimple const*>(targetObject)->m_OwnerPlayer;
            NNGroupSendWireMessage(0, ChatID(owner & 0xffff));
        }
        return true;
    }

    case USER_TRADE_REQUEST:
    {
        if (g_TradeRequested != 0)
        {
            return true;
        }
        CObject* const viewObjectPtr = CObjectOfObjRw(WatchedObjRw(m_ViewObject));
        if (viewObjectPtr == nullptr || !IsObjectClass(viewObjectPtr, CObject::CLASS_SIMPLE))
        {
            return true;
        }
        CSimple* const simple = static_cast<CSimple*>(viewObjectPtr);
        if (simple->m_OwnerPlayer == 0)
        {
            return true;
        }
        g_Server->RequestTrade(GetPlayerConnectionID(), simple->m_OwnerPlayer);
        g_TradeRequested = 1;
        // The target owner's name RDL in the chat table.
        RenderDisplayList* const ownerName =
            ChatFindPlayerName(simple->GetOwnerPlayer() & 0xffff);
        if (ownerName == nullptr)
        {
            return true;
        }
        // A chat entry (FUN_00468a80: the store's next free one, or the scratch DAT_0066d440)
        // gets m_StyleList then the name, and is committed (FUN_00468c00).
        ChatMessageEntry* const entry = ChatAcquireEntry();
        ChatAppendRdlCopy(entry->body, m_StyleList);
        ChatAppendRdlCopy(entry->body, *ownerName);
        ChatCommitEntries();
        return true;
    }

    case USER_CLEAR_TARGET:
        if (WatchedObjRw(CHUDItem::m_Target) != nullptr)
        {
            ClearTargetOf(WatchedObjRw(CHUDItem::m_Target));
        }
        m_ClearPlayerTarget = 0;
        return false;

    default:
        return false;
    }
}

// =============================================================================================
// Public helpers
// =============================================================================================

void CHUDTarget::SetMode(int newMode)
{
    // FUN_004e5460.
    m_Mode = newMode;
}

int CHUDTarget::GetMode(bool raw)
{
    // FUN_004e5470.
    if (raw)
    {
        return m_Mode;
    }
    if (m_Expanded != 0 && !CButtonMover::IsActive() && !CButtonScaler::IsActive())
    {
        return m_Mode;
    }
    return TARGET_PANEL_NOT_SHOWN;
}

void CHUDTarget::OpenScanner()
{
    // FUN_004e54c0: scan the player's target when it is a ship-like object (get_type & 0x7f0000).
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
    {
        return;
    }
    IObjRW* scanTarget = nullptr;
    player->GetTarget(scanTarget);
    if (scanTarget == nullptr)
    {
        return;
    }
    unsigned type = 0;
    if (scanTarget->GetType(type) != 0)
    {
        return;
    }
    if ((type & OBJ_SHIP_MASK) == 0)
    {
        return;
    }
    NNVoiceEnqueue(SCANNING_CARGO_VOICE_ID, 0);

    EquipDescVector cargo;
    if (player->ScanCargo(scanTarget, cargo) != 0)
    {
        return;
    }
    unsigned archID = 0;
    CObject const* const targetObject = scanTarget->Cobject();
    if (targetObject != nullptr && ((unsigned)targetObject->m_ObjectClass & CObject::CLASS_OBJECT) != 0)
    {
        archID = targetObject->GetArchetype()->m_Nickname.m_ID;
    }
    // The list dies right after the call.
    EquipDescList const cargoList(cargo);
    OpenNNScanner(&cargoList, archID);
}

// =============================================================================================
// Private helpers
// =============================================================================================

void CHUDTarget::UpdateButtons(bool full)
{
    // FUN_004e22b0: once per second of capped frame time.
    m_LabelRefreshTimer = (float)(GetClientFrameTimeCapped() +
                                           (double)m_LabelRefreshTimer);
    if (!(m_LabelRefreshTimer > ONE))
    {
        return;
    }
    m_LabelRefreshTimer = m_LabelRefreshTimer - ONE;

    if (m_Expanded != 0 && WatchedObjRw(m_ViewObject) != nullptr && full)
    {
        if (WatchedObjRw(CHUDItem::m_Target) != nullptr && WatchedObjRw(m_ViewObject) != nullptr &&
            m_ShipName != nullptr && m_SubtargetName != nullptr)
        {
            unsigned long colour = 0;
            HUDReputationColor(&colour, WatchedObjRw(CHUDItem::m_Target), WatchedObjRw(m_ViewObject));
            m_ShipName->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&colour), 1);
            m_SubtargetName->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&colour), 1);
        }
        UpdateLabels();
    }

    CObject* const viewCObject = CObjectOfObjRw(WatchedObjRw(m_ViewObject));
    CShip* const viewShip =
        (viewCObject != nullptr && IsObjectClass(viewCObject, CObject::CLASS_SHIP)) ? static_cast<CShip*>(viewCObject)
                                                                : nullptr;

    // The sub-target arrows: a view with live sub-targets, and a ship only with type bit
    // 0x200000.
    bool subTargets = WatchedObjRw(m_ViewObject) != nullptr && m_SubTargetCount > 0;
    if (viewShip != nullptr && (viewShip->m_TypeBits & OBJ_CAPITAL) == 0)
    {
        subTargets = false;
    }
    uintptr_t const arrowHide = (subTargets && m_Expanded != 0) ? 0 : 1;
    if (m_PreviousButton != nullptr && full)
    {
        m_PreviousButton->SetProperty(WIN_PROP_HIDE, arrowHide, 0);
    }
    if (m_NextButton != nullptr)
    {
        if (!full)
        {
            goto RankDone;
        }
        m_NextButton->SetProperty(WIN_PROP_HIDE, arrowHide, 0);
    }
    if (!full)
    {
        goto RankDone;
    }

    // The rank line: only for a ship view, while open and not sliding.
    if (viewShip != nullptr)
    {
        if (m_Expanded != 0 && !CButtonMover::IsActive())
        {
            SetFlagBits(m_RankText);
            m_Rank = (float)WatchedObjRw(m_ViewObject)->GetToughness();
            // Out of range keeps the rank shown.
            if (m_Rank < 0.0f || m_Rank > RANK_MAX)
            {
                m_Rank = m_ShownRank;
            }
            if (!(m_Rank == m_ShownRank))
            {
                m_ShownRank = m_Rank;
                GetIDsStringWWithRawFallback(IDS_TARGET_LEVEL, g_RankLine, g_NNTextScratchCapacity);
                swprintf(g_RankSuffix, 0x1000, L" %d", (int)m_Rank);
                wcscat(g_RankLine, g_RankSuffix);
                m_RankText->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_RankLine), 0);
            }
        }
    }
    else
    {
        ClearFlagBits(m_RankText);
    }

RankDone:
    {
        // A loot-like view (class 0x803) takes the tractor button, anything else in
        // cargo scanner range the scan button.
        CObject* const lootObject = CObjectOfObjRw(WatchedObjRw(m_ViewObject));
        bool const loot = lootObject != nullptr && IsObjectClass(lootObject, CObject::CLASS_LOOT);
        float distance = SCAN_DEFAULT_DISTANCE;
        IObjRW* const player = GetPlayerObjRW();
        if (!loot && viewShip != nullptr && player != nullptr)
        {
            distance = PositionDistance(WatchedObjRw(m_ViewObject)->GetPosition(),
                                        player->GetPosition());
        }

        if (m_ScanButton != nullptr)
        {
            unsigned char hideScan = 1;
            if (!loot && viewShip != nullptr && player != nullptr)
            {
                CObject* const playerObject = CObjectOfObjRw(player);
                if (playerObject != nullptr && IsObjectClass(playerObject, CObject::CLASS_SHIP))
                {
                    CEqObj* const playerEq = static_cast<CEqObj*>(playerObject);
                    CEScanner const* const scanner =
                        CEScanner::Cast(playerEq->m_EquipManager.FindFirst(EQUIP_TYPE_SCANNER));
                    // A NaN distance keeps it hidden.
                    if (scanner != nullptr &&
                        distance <= scanner->ScannerArch()->m_CargoScanRange)
                    {
                        hideScan = 0;
                    }
                }
            }
            m_ScanButton->SetProperty(WIN_PROP_HIDE, hideScan, 0);
            CWin3D* const scannerWindow = Win3DFindByName("NN_Scanner");
            m_ScannerOpen = (scannerWindow != nullptr) ? 1 : 0;
            m_ScanButton->SetProperty(WIN_PROP_LIT, m_ScannerOpen, 0);
            if (scannerWindow != nullptr && hideScan != 0)
            {
                scannerWindow->ProcessMessage(WIN_MSG_HIDE, 0, 0);
            }
        }

        if (m_TractorButton != nullptr)
        {
            m_TractorButton->SetProperty(WIN_PROP_HIDE, loot ? 0 : 1, 0);
        }

        if (m_CommButton != nullptr)
        {
            // A player ship: request group, else hail; no ship: neither.
            bool playerShip = false;
            uintptr_t commHide = 1;
            if (viewShip != nullptr)
            {
                if (viewShip->m_IsPlayer != 0)
                {
                    playerShip = true;
                }
                else
                {
                    commHide = 0;
                }
            }
            m_CommButton->SetProperty(WIN_PROP_HIDE, commHide, 0);
            m_RequestGroupButton->SetProperty(WIN_PROP_HIDE, playerShip ? 0 : 1, 0);
        }
    }
    UpdateTradeButton();
}

void CHUDTarget::UpdateTradeButton()
{
    // FUN_004e27e0.
    CObject* const viewCObject = CObjectOfObjRw(WatchedObjRw(m_ViewObject));
    CSimple* const viewShip = (viewCObject != nullptr && IsObjectClass(viewCObject, CObject::CLASS_SHIP))
                                  ? static_cast<CSimple*>(viewCObject)
                                  : nullptr;
    float distance = SCAN_DEFAULT_DISTANCE;
    IObjRW* const player = GetPlayerObjRW();
    bool withdraw = true;
    if (viewShip != nullptr && player != nullptr)
    {
        distance = PositionDistance(WatchedObjRw(m_ViewObject)->GetPosition(),
                                    player->GetPosition());
        // Within range (or NaN) keeps the request.
        withdraw = distance > TRADE_RANGE;
    }
    if (withdraw && (g_TradeRequested != 0 || NNTradeIsOpen()))
    {
        WithdrawTrade();
    }

    if (m_TradeButton == nullptr)
        return;

    // NNTradeIsOpen reads DAT_006724b4, the open NN_Trade window.
    bool enable = false;
    if (!NNTradeIsOpen() && distance <= TRADE_RANGE && viewShip != nullptr &&
        viewShip->m_OwnerPlayer != 0 && viewShip->m_OwnerPlayer != GetPlayerConnectionID())
    {
        enable = true;
    }
    m_TradeButton->SetProperty(WIN_PROP_HIDE, enable ? 0 : 1, 0);
}

IObjRW* CHUDTarget::SyncPlayerTarget()
{
    // FUN_004e3bd0 (this = the HUDItem face).
    IObjRW* const playerRw = WatchedObjRw(CHUDItem::m_Target);
    if (playerRw == nullptr)
    {
        return nullptr;
    }
    // Retail (FUN_004e3bd0) hands FUN_00543320's result to VerifyTarget without a test; the port
    // answers "no target" for a watched object that is not a ship, as for none.
    CShip* const ship = HUDShipOfObjRw(playerRw);
    if (ship == nullptr)
        return nullptr;
    ship->VerifyTarget();
    IObjRW* const view = WatchedObjRw(m_ViewObject);
    if (view != nullptr)
    {
        // The view's client object gone, or its gameobj slot +0x158 (byte +0x44 bit 0) set:
        // clear the player's target.
        CClientGameobj* const gameobj = ClientObjDB_FindObject(view->GetID(), 0);
        if (gameobj == nullptr || GameobjFlag44(gameobj))
        {
            ClearTargetOf(WatchedObjRw(CHUDItem::m_Target));
        }
    }
    return ship->GetTarget();
}

void CHUDTarget::SelectNextSubTarget()
{
    // FUN_004e4ba0.
    if (m_SubTargetCount != RebuildSubTargets(&m_SubTargets))
    {
        m_SubTargetCount = RebuildSubTargets(&m_SubTargets);
        m_SubTargetCursor = 0;
    }
    if (m_SubTargetCount <= 0 || WatchedObjRw(m_ViewObject) == nullptr)
    {
        return;
    }
    ++m_SubTargetCursor;
    if (m_SubTargetCursor >= m_SubTargetCount)
    {
        m_SubTargetCursor = 0;
    }
    int const wanted = m_SubTargetCursor;
    RebuildSubTargets(&m_SubTargets); // rebuilt once more before the walk, as retail
    unsigned short key = SUBOBJ_ID_NONE;
    int index = 0;
    for (std::map<unsigned short, long>::const_iterator it = m_SubTargets.begin();
         it != m_SubTargets.end(); ++it)
    {
        if (index == wanted)
        {
            key = it->first;
            break;
        }
        ++index;
    }
    if (key == SUBOBJ_ID_NONE)
    {
        return;
    }
    SpaceCommand command = {};
    command.postedFlag = 1;
    command.id = USER_SET_TARGET;
    command.objectID = WatchedObjRw(m_ViewObject)->GetID();
    command.subObjectID = key;
    SpaceSendCommand(&command);
}

void CHUDTarget::SelectPreviousSubTarget()
{
    // FUN_004e4cc0.
    if (m_SubTargetCount != RebuildSubTargets(&m_SubTargets))
    {
        m_SubTargetCount = RebuildSubTargets(&m_SubTargets);
        m_SubTargetCursor = 0;
    }
    if (m_SubTargetCount <= 0 || WatchedObjRw(m_ViewObject) == nullptr)
    {
        return;
    }
    --m_SubTargetCursor;
    if (m_SubTargetCursor < 0)
    {
        m_SubTargetCursor = m_SubTargetCount - 1;
    }
    int const wanted = m_SubTargetCursor;
    RebuildSubTargets(&m_SubTargets);
    unsigned short key = SUBOBJ_ID_NONE;
    int index = 0;
    for (std::map<unsigned short, long>::const_iterator it = m_SubTargets.begin();
         it != m_SubTargets.end(); ++it)
    {
        if (index == wanted)
        {
            key = it->first;
            break;
        }
        ++index;
    }
    if (key == SUBOBJ_ID_NONE)
    {
        return;
    }
    SpaceCommand command = {};
    command.postedFlag = 1;
    command.id = USER_SET_TARGET;
    command.objectID = WatchedObjRw(m_ViewObject)->GetID();
    command.subObjectID = key;
    SpaceSendCommand(&command);
}

int CHUDTarget::RebuildSubTargets(std::map<unsigned short, long>* map)
{
    // FUN_004e4dd0; retail inlines CArchGroup::GetID.
    map->clear();
    CObject* const object = CObjectOfObjRw(WatchedObjRw(m_ViewObject));
    if (object != nullptr && IsObjectClass(object, CObject::CLASS_EQ_OBJ))
    {
        CEqObj* const eqObj = static_cast<CEqObj*>(object);
        ArchGrpTraverser groupWalk;
        ArchGroup* group = eqObj->m_ArchGroups.Traverse(groupWalk);
        while (group != nullptr)
        {
            (*map)[group->GetID()] = group->GetRootIndex();
            group = eqObj->m_ArchGroups.Traverse(groupWalk);
        }

        EquipTraverser equipWalk(0x1ee0);
        CEquip* equip = eqObj->m_EquipManager.Traverse(equipWalk);
        while (equip != nullptr)
        {
            CAttachedEquip* const attached = static_cast<CAttachedEquip*>(equip);
            if (attached->IsConnected() && equip->m_Arch->m_IDsName != 0)
            {
                (*map)[equip->m_ID] = attached->GetRootIndex();
            }
            equip = eqObj->m_EquipManager.Traverse(equipWalk);
        }
    }
    return (int)map->size();
}

void CHUDTarget::GetSubTargetName(wchar_t* out)
{
    // FUN_004e49c0.
    out[0] = 0;
    if (m_SubTargetFlash.m_SubID == SUBOBJ_ID_NONE)
    {
        return;
    }
    CObject* const object = CObjectOfObjRw(WatchedObjRw(m_ViewObject));
    if (object == nullptr || !IsObjectClass(object, CObject::CLASS_EQ_OBJ))
    {
        return;
    }
    CEqObj* const eqObj = static_cast<CEqObj*>(object);
    wchar_t name[0x80];
    unsigned length = 0;
    ArchGroup* const group = eqObj->m_ArchGroups.FindByID(m_SubTargetFlash.m_SubID);
    if (group != nullptr)
    {
        length = GetIDsStringWWithRawFallback(
            HUDCollisionGroupTypeIDs(group->GetCollisionGroupType()), name, 0x80);
    }
    else
    {
        CAttachedEquip* const attached =
            CAttachedEquip::Cast(eqObj->m_EquipManager.FindByID(m_SubTargetFlash.m_SubID));
        if (attached == nullptr || !attached->IsConnected())
        {
            return;
        }
        length = GetIDsStringWWithRawFallback(
            (unsigned)attached->m_Arch->m_IDsName, name, 0x80);
    }
    if (length == 0)
    {
        name[0] = 0;
    }
    wcscpy(out, name);
}

void CHUDTarget::NextHardpointScreenPos(Vector* outScreen)
{
    // FUN_004e4f70: the cursor wraps before and after the step.
    if (m_HardpointCursor >= m_HardpointCount)
    {
        m_HardpointCursor = 0;
    }
    int const index = m_HardpointCursor;
    m_HardpointCursor = index + 1;
    if (m_HardpointCursor >= m_HardpointCount)
    {
        m_HardpointCursor = 0;
    }
    char const* const name = m_HardpointNames[(size_t)index].c_str();

    IObjRW* const view = WatchedObjRw(m_ViewObject);
    long instance = -1;
    HardpointInfo info;
    if (!FindHardpointOS(view->GetIndex(), name, instance, info))
    {
        return;
    }
    if (instance == -1)
    {
        return;
    }
    Transform const* const xform = DALib::g_Engine->GetInstanceTransform(instance);
    if (g_HUDTargetHardpointMath == nullptr)
    {
        g_HUDTargetHardpointMath = Acquire3DMathEngine();
    }
    Vector local;
    local = info.position;
    Vector world;
    g_HUDTargetHardpointMath->TransformXform(world, *xform, local);

    ICamera* const camera = AsCamera(&m_ViewCamera);
    float const worldPoint[3] = {world.x, world.y, world.z};
    if (camera->ProjectVec(reinterpret_cast<Vector*>(outScreen), reinterpret_cast<const Vector*>(worldPoint)) == 0)
    {
        // Off screen: the camera's screen centre (+0x68 / +0x6c).
        outScreen->x = m_ViewCamera.m_ScreenCenterX;
        outScreen->y = m_ViewCamera.m_ScreenCenterY;
        return;
    }
    int const* const viewport = camera->GetViewport();
    outScreen->x = outScreen->x - (float)viewport[0];
    outScreen->y = outScreen->y - (float)viewport[1];
}

void CHUDTarget::DrawScanSweep()
{
    // FUN_004e50d0: while NN_Scanner is up, a red crosshair sweeps from hardpoint to hardpoint
    // (0.3 s each) and leaves a fading trail of its last ten positions.
    if (m_ScannerOpen == 0 || m_HardpointCount == 0)
    {
        m_SweepRestart = 1;
        return;
    }
    if (m_SweepRestart != 0)
    {
        m_SweepRestart = 0;
        NextHardpointScreenPos(&m_SweepFrom);
        NextHardpointScreenPos(&m_SweepTo);
        m_SweepTime = 0.0f;
        m_SweepTrailCount = 0;
    }

    m_SweepTime = (float)(GetClientFrameTimeCapped() + (double)m_SweepTime);
    // Retail (0x004e5146 `FCOMP`, 0x004e5157 `JNP`) loops while !(m_SweepTime < 0.3), which never
    // ends for a NaN time; the port loops while m_SweepTime >= 0.3, the same for every other value.
    while (m_SweepTime >= SWEEP_STEP)
    {
        m_SweepTime = m_SweepTime - SWEEP_STEP;
        m_SweepFrom = m_SweepTo;
        NextHardpointScreenPos(&m_SweepTo);
    }
    float const t = m_SweepTime * SWEEP_RATE;
    // FUN_00422b80.
    float const deltaX = m_SweepTo.x - m_SweepFrom.x;
    float const deltaY = m_SweepTo.y - m_SweepFrom.y;
    float const pointX = deltaX * t + m_SweepFrom.x;
    float const pointY = deltaY * t + m_SweepFrom.y;
    float const x = (float)floor((double)pointX + SWEEP_ROUND);
    float const y = (float)floor((double)pointY + SWEEP_ROUND);

    Win3DDisable(WIN3D_TEXTURE2D);
    Win3DDisable(WIN3D_DEPTH_TEST);
    Win3DSetOrtho2DForCamera(&m_ViewCamera);
    Win3DEnable(WIN3D_BLEND);
    Win3DSetBlendFunc(WIN3D_BLEND_SRC_ALPHA, WIN3D_BLEND_INV_SRC_ALPHA);
    unsigned char const red[4] = {0xff, 0, 0, 0x80};
    Win3DColor4Ubv(red);
    Win3DBegin(WIN3D_LINES);

    int const* const viewport = m_ViewCamera.m_Viewport;
    float const height = (float)(viewport[3] - viewport[1] + 1);
    float const width = (float)(viewport[2] - viewport[0] + 1);
    Win3DVertex3f(x, 0.0f, 0.0f);
    Win3DVertex3f(x, height, 0.0f);
    Win3DVertex3f(0.0f, y, 0.0f);
    Win3DVertex3f(width, y, 0.0f);

    // The trail, newest first, alpha 128 - step, 128 - 2 step, ... (step = 128 / (count + 1)).
    int const step = 0x80 / (m_SweepTrailCount + 1);
    float const stepF = (float)step;
    float alpha = 128.0f;
    for (int index = m_SweepTrailCount - 1; index >= 0; --index)
    {
        alpha = alpha - stepF;
        unsigned char const fade[4] = {0xff, 0, 0, (unsigned char)(int)alpha};
        Win3DColor4Ubv(fade);
        if (index >= 10)
            continue;

        Win3DVertex3f(m_SweepTrail[index][0], 0.0f, 0.0f);
        Win3DVertex3f(m_SweepTrail[index][0], height, 0.0f);
        Win3DVertex3f(0.0f, m_SweepTrail[index][1], 0.0f);
        Win3DVertex3f(width, m_SweepTrail[index][1], 0.0f);
    }
    Win3DEnd();

    // Remember this frame's point: appended, or the oldest dropped when ten are held. Retail
    // stores an uninitialised stack value as the third float; nothing reads it back.
    if (m_SweepTrailCount < 10)
    {
        m_SweepTrail[m_SweepTrailCount][0] = x;
        m_SweepTrail[m_SweepTrailCount][1] = y;
        m_SweepTrail[m_SweepTrailCount][2] = 0.0f;
        ++m_SweepTrailCount;
        return;
    }
    memmove(&m_SweepTrail[0][0], &m_SweepTrail[1][0], sizeof(float) * 3 * 9);
    m_SweepTrail[9][0] = x;
    m_SweepTrail[9][1] = y;
    m_SweepTrail[9][2] = 0.0f;
}
