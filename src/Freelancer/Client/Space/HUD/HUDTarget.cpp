// The target panel (CHUDTarget, the [Target] section of hud.ini) and the sub-target flash
// bracket it draws on its 3D view.
//
// Declarations are in HUDTarget.h; CHUDTargetBase is in HUDTargetBase.cpp.
//
// Retail: freelancer.exe, Client\space\HUD_Target.cpp.

#include "HUDTarget.h"

#include "Core/Player.h"
#include "NeuroNet/Chat/ChatInit.h"
#include "Interface/Controls/NNButtonControl.h"
#include "Space/Objects/ClientShipGameobj.h"
#include "Space/Objects/ClientObjDB.h"
#include "Common/Fonts/FontImp.h"
#include "Core/GameOptions.h"
#include "Core/FrameTimer.h"
#include "Interface/EventHandler.h"
#include "HUD_Core.h"
#include "Common/Fonts/IDsRdl.h"
#include "Common/Fonts/IDsStrings.h"
#include "Network/LoginMgr.h"
#include "Interface/UISounds.h"
#include "Space/PlayerGroup.h"
#include "NeuroNet/NNGroupControl.h"
#include "NeuroNet/NNHelp.h"
#include "NeuroNet/NNMessaging.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/TextScratch.h"
#include "Interface/Controls/NNToolTipControl.h"
#include "NeuroNet/NNScanner.h"
#include "Interface/Controls/NNStaticControl.h"
#include "NeuroNet/Economy/NNTrade.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/SpaceApp.h"
#include "Space/Letterbox.h"
#include "Space/Environment/StarSys.h"
#include "Interface/Win3D.h"
#include "Common/Graphics/OpenGL.h"

#include "Common/Equip.h"
#include "Common/Object.h"
#include "Common/Csys.h"
#include "Common/FLIDMaker.h"
#include "Common/IObjInspectImpl.h"
#include "Common/CmnMisc.h"
#include "Server/Pub.h"
#include "Server/IServer.h"

#include "DALib/DALib.h"
#include "EngBase/EngBase.h"
#include "Resources/StringIDs.h"
#include "SDK/D3D8Min.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

unsigned char g_TradeRequested = 0;

// Helpers local to this file.
namespace
{
    // The voice line of a cargo scan; only OpenScanner reads it.
    unsigned const SCANNING_CARGO_VOICE_ID = CreateID("scanning_cargo");

    // The 3D math engine NextHardpointScreenPos acquires on first use.
    CI3DMathEngine* g_HUDTargetHardpointMath = nullptr;

    // The shared scratch buffers (TextScratch.h): the rank line (capacity
    // g_NNTextScratchCapacity) and its " %d" suffix.
    wchar_t* const g_RankLine = g_NNTextScratchB;
    wchar_t* const g_RankSuffix = g_NNTextScratchA;

    float const ONE = 1.0f;
    float const ANIM_SECONDS = 0.3f;
    float const SCALE_SMALL = 0.1f;
    float const TRADE_RANGE = 1500.0f;
    float const SCAN_DEFAULT_DISTANCE = 999999.0f;
    float const FAR_TARGET_SQUARED = 1.0e8f;
    float const RANK_MAX = 10000.0f;
    float const SWEEP_STEP = 0.3f;
    float const SWEEP_RATE = 3.3333333f;
    float const SWEEP_ROUND = 0.49999f;
    float const FLASH_EXPONENT = 7.0f;

    // The slide targets: the toggle button's expanded spot and the y every bottom-row button
    // drops to while the panel animates.
    Vector const TOGGLE_OPEN = {-0.375f, -0.27f, 0.0f};
    float const ROW_Y = -0.37f;
    float const ROW_LOWERED_Y = -0.4f;

    // The IObjRW's CObject through its IObjInspectImpl CBase; null anywhere along the chain
    // gives null.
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

    // IsGameobjDead: bit 0 of the client gameobj's flags. GameobjByteA8: its watch-listed byte,
    // which CHUDTarget::Update reads.
    bool IsGameobjDead(CClientGameobj const* gameobj)
    {
        return (gameobj->GetFlags() & 1) != 0;
    }

    unsigned char GameobjByteA8(CClientGameobj const* gameobj)
    {
        return gameobj->GetWatchListed();
    }

    void SetPos(CWinControl* control, float x, float y, float z)
    {
        Vector const pos = {x, y, z};
        control->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&pos), 0);
    }

    void ClearTargetOf(IObjRW* rw)
    {
        static_cast<IObjAffect*>(rw)->SetTarget(nullptr, SUBOBJ_ID_NONE,
                                                 (int)GetPlayerConnectionID());
    }

    // Withdraws the trade request and ends any open trade.
    void WithdrawTrade()
    {
        g_Server->StopTradeRequest(GetPlayerConnectionID());
        g_Server->TerminateTrade(GetPlayerConnectionID(), 0);
        g_TradeRequested = 0;
    }

    // |a - b|, the squares summed z, y, x as in the original.
    float PositionDistance(Vector const& a, Vector const& b)
    {
        float const dx = a.x - b.x;
        float const dy = a.y - b.y;
        float const dz = a.z - b.z;
        return sqrtf(dz * dz + dy * dy + dx * dx);
    }

    // The IHardpoint::EnumerateHardpoints callback of OnViewObjectChanged.
    // Retail: 0x004e45b0
    void __cdecl CollectHardpointName(char const* name, void* context)
    {
        static_cast<CHUDTarget*>(context)->AddHardpointName(name);
    }

    // The factory that builds the panel for the "Target" section.
    CHudfactory<CHUDTarget> g_HUDTargetFactory("Target");
} // namespace

// =============================================================================================
// HUDSubTargetFlash
// =============================================================================================

// Retail: 0x004dfbd0
HUDSubTargetFlash::HUDSubTargetFlash()
{
    // The colour bytes are zeroed first, as in the original.
    m_Color[0] = 0;
    m_Color[1] = 0;
    m_Color[2] = 0;
    m_Color[3] = 0;
    SubID = SUBOBJ_ID_NONE;
    m_Timer = 0.0f;
    m_Duration = 0.6f;
    m_BaseSize = 16.0f;
    m_CornerFrac = 0.22727273f;
    m_TickFrac = 0.27272728f;
    m_TickLenFrac = 0.36363637f;
    m_Color[0] = 0xff;
    m_Color[1] = 0;
    m_Color[2] = 0;
    m_Color[3] = 0xff;
}

// Retail: 0x004dfc40
void HUDSubTargetFlash::Update(float deltaSeconds, unsigned short newSubID)
{
    if (newSubID != SubID)
    {
        SubID = newSubID;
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

// Retail: 0x004dfca0
void HUDSubTargetFlash::DrawBracket(float const* screenPos, float halfSize) const
{
    // One GL_LINES batch of 56 vertices at z = 0 -- four corner squares of side a, four inward
    // ticks (a vee of half-width b and depth c) at the edge midpoints. Term order follows the
    // original's; the original negates b and subtracts it, so "px - (-b)" is written as px + b.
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

// Retail: 0x004e04f0
void HUDSubTargetFlash::Draw(CSpaceCamera* camera, float* screenPos) const
{
    // 2D state for the camera's viewport.
    Win3DDisable(WIN3D_TEXTURE2D); // GL_TEXTURE_2D
    Win3DDisable(WIN3D_DEPTH_TEST); // GL_DEPTH_TEST
    Win3DSetOrtho2DForCamera(camera);
    Win3DEnable(WIN3D_BLEND);  // GL_BLEND
    Win3DSetBlendFunc(WIN3D_BLEND_ONE, D3DBLEND_INVSRCCOLOR);

    // The point rounded in place: v + 0.5 in double, truncated to int, back to float.
    screenPos[0] = (float)(int)((double)screenPos[0] + 0.5);
    screenPos[1] = (float)(int)((double)screenPos[1] + 0.5);

    // size = 2 ^ ((7 / m_Duration) * m_Timer) * m_BaseSize, the power and product in double.
    float const size = (float)(
        pow(2.0, (double)((FLASH_EXPONENT / m_Duration) * m_Timer)) *
        (double)m_BaseSize);

    // The two wide brackets only while flashing.
    if (m_Timer > 0.0f)
    {
        // m_Color * 0.25 per byte, clamped. Only the three colour bytes are used: the alpha byte
        // the original also computes is never read.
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
        DrawBracket(screenPos, (float)((double)size * 1.4));

        // m_Color * 0.5.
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
        DrawBracket(screenPos, (float)((double)size * 1.2));
    }

    // The full colour (three bytes, alpha 0xff).
    Win3DColor3Ub(m_Color[0], m_Color[1], m_Color[2]);
    DrawBracket(screenPos, size);

    Win3DApplyCamera(AsCamera(camera));
}

// =============================================================================================
// CHUDTarget -- construction
// =============================================================================================

// Retail: 0x004e08b0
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
    g_HUDTargetPanel = this;

    m_HomePosition.x = -0.296f;
    m_HomePosition.y = -0.367f;
    m_HomePosition.z = 0.0f;
    // m_CloseButton is left alone (Create below sets it). Port-only: the original leaves
    // m_HardpointCount, m_HardpointCursor, the sweep block, the trail count and
    // m_MinimizedFrame..m_FormationButton unset in the constructor; here the init list zeroes
    // them. Create, OnViewObjectChanged and DrawScanSweep write each before it is read.

    CHUDItem::m_Name = "Target";
    // Create(0, 0) runs before the Win3D name is set.
    Create(nullptr, nullptr);
    CWin3D::SetName("HUD_Target");

    m_HitCenter.x = -0.387f;
    m_HitCenter.y = -0.29f;
    m_HitCenter.z = -1.0f;
    ClassName = "HUD_Target";
    m_HitHalfWidth = 0.11f;
    m_HitHalfHeight = 0.11f;

    // Clears the watched view object (see CHUDTargetBase::~CHUDTargetBase).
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

    // RegisterEvent for each id, on the handler face.
    unsigned const EVENTS[0x10] = {USER_TARGET, USER_NEXT_SUBTARGET, USER_PREV_SUBTARGET, USER_TARGET_CHANGED,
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

// Retail: 0x004e0cd0
CHUDTarget::~CHUDTarget()
{
    // Clears g_HUDTargetPanel; the rest is member and base destructors.
    g_HUDTargetPanel = nullptr;
}

// Retail: 0x004e0ee0
bool CHUDTarget::Create(CWin3D* newParent, void* data)
{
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
    HalfExtents.x = 0.109f;
    HalfExtents.y = 0.02f;
    HalfExtents.z = 0.0f;
    m_HitOffset.x = -0.402f;
    m_HitOffset.y = -0.371f;
    m_HitOffset.z = 0.0f;

    Vector const toggleHalf = {0.02f, 0.02f, 0.0f};
    m_ToggleButton = CreateButtonControl("HudTargetOpen", "interface\\hud\\hud_ShipTarget.3db",
                                       nullptr, "ui_window_open", nullptr, &m_HomePosition,
                                       nullptr, &toggleHalf, 0, 1, 0, 0, IDS_TIP_TARGET_STATUS, 0, 0);
    m_ToggleButton->SetProperty(BUTTON_PROP_SPIN, 1, 0);

    Vector const shipNamePos = {-0.488f, -0.2f, 0.0f};
    m_ShipName = CreateTextControl("TargetShipName", "HudSmall", &shipNamePos, nullptr, 0.205f,
                                 0.03f, 1.0f, 0, FONT_ALIGN_CENTER, 0, 1);
    m_ShipName->SetProperty(TEXT_PROP_TYPEWRITER, 1, 0x14);
    m_ShipName->SetHomeOffset(shipNamePos);

    Vector const subNamePos = {-0.488f, -0.218f, 0.0f};
    m_SubtargetName = CreateTextControl("SubtargetName", "HudSmall", &subNamePos, nullptr, 0.205f,
                                      0.03f, 1.0f, 0, FONT_ALIGN_CENTER, 0, 1);
    m_SubtargetName->SetProperty(TEXT_PROP_TYPEWRITER, 1, 0x14);
    m_SubtargetName->SetHomeOffset(subNamePos);

    Vector const smallHalf = {0.014f, 0.014f, 0.0f};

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
                                 0.9f, 0, FONT_ALIGN_CENTER, IDS_TIP_TOUGHNESS_RATING, 1);

    HideExpandedControls(true);
    m_PreviousButton->Hide();
    m_NextButton->Hide();
    m_TradeButton->Hide();
    m_ContactListButton->SetProperty(WIN_PROP_LIT, m_Mode == TARGET_PANEL_CONTACT_LIST ? 1 : 0, 0);
    m_TargetButton->SetProperty(WIN_PROP_LIT, m_Mode == TARGET_PANEL_TARGET ? 1 : 0, 0);

    // The original clones the CStyleNode twice: the list takes a clone of the clone, and the
    // first clone is deleted.
    {
        CStyleNode style(TEXT_STYLE_NOTICE);
        RdlAppendClone(m_StyleList, style);
    }
    if (LoadIDsIntoRdl(IDS_TRADE_REQUEST_SENT_TO, m_StyleList))
    {
        RdlRemoveLastParagraph(m_StyleList);
    }

    SetOffset(0.0f, 0.0f, -1.0f);
    SetPosition(&Placement.translation);
    return CWin3D::Create(newParent, data);
}

// =============================================================================================
// HUDItem face
// =============================================================================================

// Retail: 0x004e2fe0
void CHUDTarget::ToggleExpanded()
{
    // Nothing while either animation runs.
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
    m_FormationButton->HideAndDeactivate();
}

// Retail: 0x004e1930
void CHUDTarget::HideExpandedControls(bool hideFlag)
{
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

// Retail: 0x004e3c90
void CHUDTarget::DrawViewObject()
{
    // The target view, drawn by CHUDTargetBase::Draw right after m_ViewPanel.
    IObjRW* const view = WatchedObject(m_ViewObject);
    if (view == nullptr)
    {
        return;
    }
    if (WatchedObject(CHUDItem::m_Target) == nullptr)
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

    // The GL viewport saved, the view camera pointed at the object.
    int savedViewport[4];
    Win3DGetViewport(WIN3D_QUERY_VIEWPORT, savedViewport);
    SetupViewCamera(GetGameOption(GAME_OPT_TARGET_WINDOW_LOCK) != 0, -0.0125f);

    // A CSimple is drawn -- as a wire sphere for a moon, planet or sun, else as its coloured
    // part cache -- and the scan sweep over it; anything else draws nothing.
    CSimple* simple = nullptr;
    CObject* const object = CObjectOfObjRw(WatchedObject(m_ViewObject));
    if (object != nullptr && IsObjectClass(object, CObject::CLASS_SIMPLE))
    {
        simple = static_cast<CSimple*>(object);
        if ((simple->GetType() & (OBJ_MOON | OBJ_PLANET | OBJ_SUN)) != 0)
        {
            // The chrome colour at 80 % per byte as the current colour, and a 16 x 16 sphere of
            // the object's radius in the object's transform.
            Win3DDisable(WIN3D_DEPTH_TEST);
            m_ViewCamera.SetFovY(45.0f);
            Win3DApplyCameraPerspective(AsCamera(&m_ViewCamera));
            unsigned char const* const chrome = g_HUDChromeColorRGBA;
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
            IObjRW* const viewed = WatchedObject(m_ViewObject);
            Win3DDrawWireSphere(&m_ViewCamera, &viewed->GetTransform(), radius, 0x10, 0x10);
        }
        else
        {
            // The part cache in the object's transform.
            ColourViewParts();
            IObjRW* const viewed = WatchedObject(m_ViewObject);
            m_PartCache.Draw(AsCamera(&m_ViewCamera),
                           &viewed->GetTransform());
        }
        DrawScanSweep();
    }

    // The Win3D camera back and the saved viewport.
    Win3DApplyCamera(AsCamera(Win3DGetCamera()));
    Win3DSetViewportRect(savedViewport[0], savedViewport[1], savedViewport[2], savedViewport[3],
                         "E:\\FL\\Scratch\\Source\\Client\\space\\HUD_Target.cpp", 0x642);

    // A flashing sub-target of a CEqObj -- its centre of mass, else the object's position --
    // projected through the view camera gets the bracket.
    if (m_SubTargetFlash.SubID == SUBOBJ_ID_NONE)
    {
        return;
    }
    if (simple == nullptr || !IsObjectClass(simple, CObject::CLASS_EQ_OBJ))
    {
        return;
    }
    CEqObj* const eqObj = static_cast<CEqObj*>(static_cast<CObject*>(simple));
    Vector where;
    if (!eqObj->GetSubObjCenterOfMass(m_SubTargetFlash.SubID, where))
    {
        where = WatchedObject(m_ViewObject)->GetPosition();
    }
    Vector screen;
    if ((unsigned char)AsCamera(&m_ViewCamera)->ProjectVec(&screen, &where) == 0)
    {
        return;
    }
    m_SubTargetFlash.Draw(Win3DGetCamera(), &screen.x);
}

// Retail: 0x004e3f80
void CHUDTarget::UpdateLabels()
{
    if (m_ShipName == nullptr || m_SubtargetName == nullptr)
    {
        return;
    }
    m_ShipName->Hide();
    m_SubtargetName->Hide();
    m_ShipName->SetProperty(TEXT_PROP_SET_IDS, 1, 0);
    m_SubtargetName->SetProperty(TEXT_PROP_SET_IDS, 1, 0);

    CObject* const object = CObjectOfObjRw(WatchedObject(m_ViewObject));
    if (object == nullptr || !IsObjectClass(object, CObject::CLASS_SIMPLE))
    {
        return;
    }
    CSimple* const simple = static_cast<CSimple*>(object);

    // WIN_PROP_HIDE takes "hide", so every show below passes !show.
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

    // A player's ship.
    CShip* const ship = IsObjectClass(object, CObject::CLASS_SHIP) ? static_cast<CShip*>(object) : nullptr;
    bool const playerShip = ship != nullptr && ship->IsPlayer();

    // The font and the rest position: the home offset copied to the offset, a player ship's y
    // lowered by 0.004 (subtracted in double, rounded to float).
    CNNTextControl* const labels[2] = {m_ShipName,
                                      m_SubtargetName};
    for (int index = 0; index < 2; ++index)
    {
        CNNTextControl* const label = labels[index];
        label->SetFont(playerShip ? m_PlayerNameFont : m_SmallFont);
        label->RestoreHomeOffset();
        if (playerShip)
        {
            label->Offset.y = (float)((double)label->Offset.y - 0.004);
        }
        label->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&label->Offset), 0);
    }

    // The name line (CAPTION_NAME) with the faction short name.
    HUDWideText caption = {nullptr, 0};
    if (HUDBuildObjectCaption(simple, &caption, CAPTION_NAME, true))
    {
        m_ShipName->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(caption.Text), 0);
        m_ShipName->SetProperty(WIN_PROP_HIDE, hide, 0);
        // The flashing sub-target's name, when it has one.
        bool subDone = false;
        if (m_SubTargetFlash.SubID != SUBOBJ_ID_NONE)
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
            // Otherwise the location line (CAPTION_LOCATION) -- the label keeps its old text when that
            // fails, and is shown either way.
            if (HUDBuildObjectCaption(simple, &caption, CAPTION_LOCATION, true))
            {
                m_SubtargetName->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(caption.Text), 0);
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
            if (pilot.Text != nullptr && pilot.Text[0] != 0)
            {
                wcscpy(nameText, pilot.Text);
                havePilot = true;
            }
            if (m_SubTargetFlash.SubID != SUBOBJ_ID_NONE)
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
            if (pilot.Text != nullptr)
            {
                free(pilot.Text);
            }
        }
        m_ShipName->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(nameText), 0);
        m_ShipName->SetProperty(WIN_PROP_HIDE, hide, 0);
        m_SubtargetName->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(subText), 0);
        m_SubtargetName->SetProperty(WIN_PROP_HIDE, hide, 0);
    }

    if (caption.Text != nullptr)
    {
        free(caption.Text);
    }
}

// Retail: 0x004e4690
void CHUDTarget::OnViewObjectChanged()
{
    m_SubTargetFlash.SubID = SUBOBJ_ID_NONE;
    // NN_Scanner is a Win3D window (NNScanner.h).
    CWin3D* const scanner = Win3DFindByName("NN_Scanner");
    if (scanner != nullptr)
    {
        scanner->ProcessMessage(WIN_MSG_HIDE, 0, 0);
    }

    IObjRW* const view = WatchedObject(m_ViewObject);
    if (view != nullptr)
    {
        CWin3D* const help = Win3DFindByName("NN_Help");
        if (help != nullptr)
        {
            // The view object into the open info window.
            static_cast<CNNHelp*>(help)->ShowObjectInfo(view);
        }

        // Both label colours from the reputation colour.
        if (WatchedObject(CHUDItem::m_Target) != nullptr && WatchedObject(m_ViewObject) != nullptr &&
            m_ShipName != nullptr && m_SubtargetName != nullptr)
        {
            unsigned long colour = 0;
            HUDReputationColor(&colour, WatchedObject(CHUDItem::m_Target), WatchedObject(m_ViewObject));
            m_ShipName->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&colour), 1);
            m_SubtargetName->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&colour), 1);
        }
        m_ShipName->SetProperty(TEXT_PROP_TYPEWRITER, 1, 0x14);
        m_SubtargetName->SetProperty(TEXT_PROP_TYPEWRITER, 1, 0x14);

        m_SubTargetCount = RebuildSubTargets(&m_SubTargets);

        // The root instance's hardpoints and every related instance's. Each archetype handle is
        // released before it is enumerated, as in the original.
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
        if (WatchedObject(m_ViewObject) != nullptr && player != nullptr)
        {
            // The view's attitude towards the player.
            if (GetAttitudeClass(player, WatchedObject(m_ViewObject)) == -1)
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

// Retail: 0x004e19e0
intptr_t CHUDTarget::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    if (msg == WIN_NOTIFY_CLICK)
    {
        if (a == reinterpret_cast<uintptr_t>(m_CloseButton))
        {
            ToggleExpanded();
            return 1;
        }
        IObjRW* const view = WatchedObject(m_ViewObject);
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

                CObject* const object = CObjectOfObjRw(WatchedObject(m_ViewObject));
                if (object != nullptr && IsObjectClass(object, CObject::CLASS_SHIP) &&
                    static_cast<CSimple*>(object)->GetOwnerPlayer() != 0)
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

                // Evaluated in the original's order: the system id first.
                unsigned const systemID = GetPlayerStarSystemID();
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

// Retail: 0x004e1bb0
void CHUDTarget::Draw()
{
    if (CSpaceApp::IsInitInProgress())
    {
        return;
    }
    if (IsLetterboxVisible())
    {
        return;
    }
    if ((CButtonMover::IsActive() || CButtonScaler::IsActive()) && m_TradeButton != nullptr &&
        m_TradeButton->HasFlag(WIN3D_VISIBLE))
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

// Retail: 0x004e1c20
void CHUDTarget::Update()
{
    if (m_FirstUpdate != 0)
    {
        m_FirstUpdate = 0;
        unsigned char const sessionExpanded = TestGameSessionFlags(SESSION_TARGET_PANEL_EXPANDED) ? 1 : 0;
        if (sessionExpanded != m_Expanded)
        {
            ToggleExpanded();
        }
    }

    // Keep the player's target valid, then drop a target that is cloaked (a ship with a cloak
    // percentage of at least 1.0) or -- unless the gameobj is watch-listed -- more than 10 km away.
    IObjRW* const synced = SyncPlayerTarget();
    if (synced != nullptr && WatchedObject(CHUDItem::m_Target) != nullptr)
    {
        CClientGameobj* const gameobj = ClientObjDB_FindObject(synced->GetID(), 1);
        if (gameobj != nullptr)
        {
            CObject const* const object = gameobj->Cobject();
            bool clear = false;
            // A NaN cloak counts as cloaked.
            if (object != nullptr && IsObjectClass(object, CObject::CLASS_SHIP) &&
                !(static_cast<CEqObj const*>(object)->GetCloakPercentage() < ONE))
            {
                clear = true;
            }
            else if (GameobjByteA8(gameobj) == 0)
            {
                Vector const& from = gameobj->GetPosition();
                Vector const& to = WatchedObject(CHUDItem::m_Target)->GetPosition();
                float const dx = to.x - from.x;
                float const dy = to.y - from.y;
                float const dz = to.z - from.z;
                // Summed in the original's order.
                if ((dx * dx + dz * dz) + dy * dy > FAR_TARGET_SQUARED)
                {
                    clear = true;
                }
            }
            if (clear)
            {
                ClearTargetOf(WatchedObject(CHUDItem::m_Target));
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
        // The formation button -- in formation (BEHAVIOR_FORMATION), with followers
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
                formation = (behavior->GetCurrentBehaviorIndex() == BEHAVIOR_FORMATION) ? 1 : 0;
            }
            if (SinglePlayer())
            {
                if (formation == 0 && !ship->GetFormationFollowerSlots().empty())
                {
                    formation = 1;
                }
            }
            else
            {
                int const members = (int)GetFormationMemberCount();
                // As in the original, both the watched pointer and the IObjRW 8 bytes below it
                // are tested for null.
                uintptr_t const rawLeader =
                    reinterpret_cast<uintptr_t>(ship->GetFormationLeader().Target());
                bool count = rawLeader != 0 && rawLeader != 8;
                if (!count && members != 0 && GetFormationMemberID(0) == ship->GetID())
                {
                    count = true;
                }
                if (count)
                {
                    int live = 0;
                    bool foundPlayer = false;
                    for (int index = 0; index < members; ++index)
                    {
                        unsigned const memberID = GetFormationMemberID((unsigned)index);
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
        CObject* const targetObject = CObjectOfObjRw(WatchedObject(CHUDItem::m_Target));
        if (targetObject != nullptr && IsObjectClass(targetObject, CObject::CLASS_SHIP))
        {
            playerShip = static_cast<CShip*>(targetObject);
            IObjRW* const current = SyncPlayerTarget();
            if (current == nullptr && m_HadViewObject != 0 && m_Expanded != 0)
            {
                m_Mode = TARGET_PANEL_CONTACT_LIST;
            }
            SetViewObject(current);
            m_HadViewObject = (WatchedObject(m_ViewObject) != nullptr) ? 1 : 0;
        }
    }

    if (m_Mode != m_ShownMode)
    {
        m_ContactListButton->SetProperty(WIN_PROP_LIT, m_Mode == TARGET_PANEL_CONTACT_LIST ? 1 : 0, 0);
        m_TargetButton->SetProperty(WIN_PROP_LIT, m_Mode == TARGET_PANEL_TARGET ? 1 : 0, 0);
        m_FormationButton->SetProperty(WIN_PROP_LIT, m_Mode == TARGET_PANEL_FORMATION ? 1 : 0, 0);
    }

    // The target was lost while flagged hostile -- post USER_CLOSEST_ENEMY and play
    // UI_SOUND_TARGET_CHANGE when that found one.
    if (WatchedObject(m_ViewObject) == nullptr && m_ClearPlayerTarget != 0)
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
            ShowAndActivate();
            m_ViewPanel->ShowAndActivate();
            m_CloseButton->ShowAndActivate();
            m_ContactListButton->ShowAndActivate();
            m_NextEnemyButton->ShowAndActivate();
            m_TargetButton->ShowAndActivate();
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
        m_ShipName->ShowAndActivate();
        m_SubtargetName->ShowAndActivate();
        m_RankText->ShowAndActivate();
        m_PreviousButton->ShowAndActivate();
        m_NextButton->ShowAndActivate();
        m_TradeButton->ShowAndActivate();
        m_ToggleButton->HideAndDeactivate();
    }

    CHUDTargetBase::Update();

    if (playerShip != nullptr && WatchedObject(m_ViewObject) != nullptr)
    {
        unsigned short const sub = playerShip->GetSubTarget();
        bool const changed = sub != m_SubTargetFlash.SubID;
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
    m_PreviousButton->HideAndDeactivate();
    m_NextButton->HideAndDeactivate();
    m_TradeButton->HideAndDeactivate();
    UpdateButtons(true);
}

// Retail: 0x004e4af0
bool CHUDTarget::MouseEvent(Win3DMouseEvent const* event)
{
    // A left-button event hides the tool tip; a press with a picked sub-target plays
    // UI_SOUND_HUD_SUBTARGET and sends the set-target {view id, m_SubTargetID}.
    if (event->Button != WIN3D_MOUSE_LEFT)
        return true;

    NNToolTipHideGlobal();
    IObjRW* const view = WatchedObject(m_ViewObject);
    if (m_SubTargetID == SUBOBJ_ID_NONE || event->Action != WIN3D_MOUSE_PRESS || view == nullptr)
        return true;

    PlayOrRewindUISoundSlot(UI_SOUND_HUD_SUBTARGET);
    SpaceSendSetTarget(view->GetID(), m_SubTargetID);
    return true;
}

// =============================================================================================
// Animation faces
// =============================================================================================

// Retail: 0x004e3320
void CHUDTarget::OnMoveFinished()
{
    if (m_Expanded == 0)
    {
        // The slide ended: show the panel controls, hide the toggle and the minimized frame,
        // grow the view panel 0.1 -> 1.0.
        HideExpandedControls(false);
        m_ToggleButton->HideAndDeactivate();
        m_MinimizedFrame->HideAndDeactivate();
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
    HalfExtents = {0.109f, 0.02f, 0.0f};
    m_HitOffset = {-0.402f, -0.371f, 0.0f};
    m_LabelRefreshTimer = ONE;
}

// Retail: 0x004e3480
void CHUDTarget::OnScaleFinished()
{
    if (m_Expanded == 0)
    {
        // The view panel reached full size: the panel is open.
        m_Expanded = 1;
        SetGameSessionFlags(SESSION_TARGET_PANEL_EXPANDED, true);
        float const topY = -0.171f;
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
            ShowAndActivate();
            m_ViewPanel->ShowAndActivate();
            m_CloseButton->ShowAndActivate();
            m_ShipName->HideAndDeactivate();
            m_SubtargetName->HideAndDeactivate();
            m_RankText->HideAndDeactivate();
            m_PreviousButton->HideAndDeactivate();
            m_NextButton->HideAndDeactivate();
            m_TradeButton->HideAndDeactivate();
        }
        else
        {
            m_ToggleButton->HideAndDeactivate();
            m_MinimizedFrame->HideAndDeactivate();
            UpdateLabels();
            m_RankText->ShowAndActivate();
            m_PreviousButton->ShowAndActivate();
            m_NextButton->ShowAndActivate();
            m_TradeButton->ShowAndActivate();
        }

        m_LabelRefreshTimer = ONE;
        m_ContactListButton->ShowAndActivate();
        m_TargetButton->ShowAndActivate();
        m_NextEnemyButton->ShowAndActivate();
        m_TargetButton->ShowAndActivate(); // shown twice, as in the original
        m_FormationButton->SetProperty(WIN_PROP_HIDE, m_FormationAvailable == 0 ? 1 : 0, 0);
        m_ContactListButton->SetProperty(WIN_PROP_LIT, m_Mode == TARGET_PANEL_CONTACT_LIST ? 1 : 0, 0);
        m_TargetButton->SetProperty(WIN_PROP_LIT, m_Mode == TARGET_PANEL_TARGET ? 1 : 0, 0);
        m_FormationButton->SetProperty(WIN_PROP_LIT, m_Mode == TARGET_PANEL_FORMATION ? 1 : 0, 0);
        HalfExtents.x = 0.131f;
        HalfExtents.y = 0.117f;
        HalfExtents.z = 0.0f;
        m_HitOffset.x = -0.379f;
        m_HitOffset.y = -0.266f;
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

// Retail: 0x004e2970
bool CHUDTarget::OnEvent(unsigned msgID)
{
    // Only with a player ship in space.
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
    if (playerGameobj->GetManagerKind() != ClientGameobjKind::SHIP)
    {
        return false;
    }
    CObject* const playerObject = CObjectOfObjRw(player);
    if (playerObject == nullptr || !IsObjectClass(playerObject, CObject::CLASS_SHIP))
    {
        return false;
    }
    CShip* const playerShipObject = static_cast<CShip*>(playerObject);
    // The player's gameobj as a ship gameobj.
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
        // The result is not read. The original uses the ship without a null test (null when
        // the panel watches no object or not a ship); here that case does nothing.
        CShip* const ship = HUDShipOfObjRw(WatchedObject(CHUDItem::m_Target));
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

    case USER_TARGET_CHANGED:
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
        // Both only toggle the panel.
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
        // The original uses the ship without a null test; here a missing ship sends no invite.
        CShip* const ship = HUDShipOfObjRw(WatchedObject(CHUDItem::m_Target));
        if (ship == nullptr)
            return true;
        IObjRW* const shipTarget = ship->GetTarget();
        if (shipTarget == nullptr)
            return true;

        CObject const* const targetObject = shipTarget->Cobject();
        if (targetObject != nullptr && IsObjectClass(targetObject, CObject::CLASS_SHIP) &&
            static_cast<CSimple const*>(targetObject)->GetOwnerPlayer() != 0)
        {
            // The group invite (opcode 0) to the target's owner.
            unsigned const owner =
                (unsigned)static_cast<CSimple const*>(targetObject)->GetOwnerPlayer();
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
        CObject* const viewObjectPtr = CObjectOfObjRw(WatchedObject(m_ViewObject));
        if (viewObjectPtr == nullptr || !IsObjectClass(viewObjectPtr, CObject::CLASS_SIMPLE))
        {
            return true;
        }
        CSimple* const simple = static_cast<CSimple*>(viewObjectPtr);
        if (simple->GetOwnerPlayer() == 0)
        {
            return true;
        }
        g_Server->RequestTrade(GetPlayerConnectionID(), simple->GetOwnerPlayer());
        g_TradeRequested = 1;
        // The target owner's name RDL in the chat table.
        RenderDisplayList* const ownerName =
            ChatFindPlayerName(simple->GetOwnerPlayer() & 0xffff);
        if (ownerName == nullptr)
        {
            return true;
        }
        // A chat entry (the store's next free one, or the scratch entry) gets m_StyleList then
        // the name, and is committed.
        ChatMessageEntry* const entry = ChatAcquireEntry();
        RdlAppendCopy(entry->Body, m_StyleList);
        RdlAppendCopy(entry->Body, *ownerName);
        ChatCommitEntries();
        return true;
    }

    case USER_CLEAR_TARGET:
        if (WatchedObject(CHUDItem::m_Target) != nullptr)
        {
            ClearTargetOf(WatchedObject(CHUDItem::m_Target));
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

// Retail: 0x004e5460
void CHUDTarget::SetMode(int newMode)
{
    m_Mode = newMode;
}

// Retail: 0x004e5470
int CHUDTarget::GetMode(bool raw)
{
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

// Retail: 0x004e54c0
void CHUDTarget::OpenScanner()
{
    // Scan the player's target when it is a ship-like object (OBJ_SHIP_MASK).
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
    if (targetObject != nullptr && ((unsigned)targetObject->ObjectClass & CObject::CLASS_OBJECT) != 0)
    {
        archID = targetObject->GetArchetype()->Nickname.ID;
    }
    // The list dies right after the call.
    EquipDescList const cargoList(cargo);
    OpenNNScanner(&cargoList, archID);
}

// =============================================================================================
// Private helpers
// =============================================================================================

// Retail: 0x004e22b0
void CHUDTarget::UpdateButtons(bool full)
{
    // Once per second of capped frame time.
    m_LabelRefreshTimer = (float)(GetClientFrameTimeCapped() +
                                           (double)m_LabelRefreshTimer);
    if (!(m_LabelRefreshTimer > ONE))
    {
        return;
    }
    m_LabelRefreshTimer = m_LabelRefreshTimer - ONE;

    if (m_Expanded != 0 && WatchedObject(m_ViewObject) != nullptr && full)
    {
        if (WatchedObject(CHUDItem::m_Target) != nullptr && WatchedObject(m_ViewObject) != nullptr &&
            m_ShipName != nullptr && m_SubtargetName != nullptr)
        {
            unsigned long colour = 0;
            HUDReputationColor(&colour, WatchedObject(CHUDItem::m_Target), WatchedObject(m_ViewObject));
            m_ShipName->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&colour), 1);
            m_SubtargetName->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&colour), 1);
        }
        UpdateLabels();
    }

    CObject* const viewCObject = CObjectOfObjRw(WatchedObject(m_ViewObject));
    CShip* const viewShip =
        (viewCObject != nullptr && IsObjectClass(viewCObject, CObject::CLASS_SHIP)) ? static_cast<CShip*>(viewCObject)
                                                                : nullptr;

    // The sub-target arrows: a view with live sub-targets, and a ship only with OBJ_CAPITAL.
    bool subTargets = WatchedObject(m_ViewObject) != nullptr && m_SubTargetCount > 0;
    if (viewShip != nullptr && (viewShip->GetType() & OBJ_CAPITAL) == 0)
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
            m_RankText->ShowAndActivate();
            m_Rank = (float)WatchedObject(m_ViewObject)->GetToughness();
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
        m_RankText->HideAndDeactivate();
    }

RankDone:
    {
        // A loot view (CLASS_LOOT) takes the tractor button, anything else in
        // cargo scanner range the scan button.
        CObject* const lootObject = CObjectOfObjRw(WatchedObject(m_ViewObject));
        bool const loot = lootObject != nullptr && IsObjectClass(lootObject, CObject::CLASS_LOOT);
        float distance = SCAN_DEFAULT_DISTANCE;
        IObjRW* const player = GetPlayerObjRW();
        if (!loot && viewShip != nullptr && player != nullptr)
        {
            distance = PositionDistance(WatchedObject(m_ViewObject)->GetPosition(),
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
                        CEScanner::Cast(playerEq->GetEquipManager().FindFirst(EQUIP_TYPE_SCANNER));
                    // A NaN distance keeps it hidden.
                    if (scanner != nullptr &&
                        distance <= scanner->ScannerArch()->CargoScanRange)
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
                if (viewShip->IsPlayer())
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

// Retail: 0x004e27e0
void CHUDTarget::UpdateTradeButton()
{
    CObject* const viewCObject = CObjectOfObjRw(WatchedObject(m_ViewObject));
    CSimple* const viewShip = (viewCObject != nullptr && IsObjectClass(viewCObject, CObject::CLASS_SHIP))
                                  ? static_cast<CSimple*>(viewCObject)
                                  : nullptr;
    float distance = SCAN_DEFAULT_DISTANCE;
    IObjRW* const player = GetPlayerObjRW();
    bool withdraw = true;
    if (viewShip != nullptr && player != nullptr)
    {
        distance = PositionDistance(WatchedObject(m_ViewObject)->GetPosition(),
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

    // NNTradeIsOpen tests for an open NN_Trade window.
    bool enable = false;
    if (!NNTradeIsOpen() && distance <= TRADE_RANGE && viewShip != nullptr &&
        viewShip->GetOwnerPlayer() != 0 && viewShip->GetOwnerPlayer() != GetPlayerConnectionID())
    {
        enable = true;
    }
    m_TradeButton->SetProperty(WIN_PROP_HIDE, enable ? 0 : 1, 0);
}

// Retail: 0x004e3bd0
IObjRW* CHUDTarget::SyncPlayerTarget()
{
    IObjRW* const playerRw = WatchedObject(CHUDItem::m_Target);
    if (playerRw == nullptr)
    {
        return nullptr;
    }
    // The original calls VerifyTarget on HUDShipOfObjRw's result without a null test; here a
    // watched object that is not a ship answers "no target", as for none.
    CShip* const ship = HUDShipOfObjRw(playerRw);
    if (ship == nullptr)
        return nullptr;
    ship->VerifyTarget();
    IObjRW* const view = WatchedObject(m_ViewObject);
    if (view != nullptr)
    {
        // The view's client object gone or dead: clear the player's target.
        CClientGameobj* const gameobj = ClientObjDB_FindObject(view->GetID(), 0);
        if (gameobj == nullptr || IsGameobjDead(gameobj))
        {
            ClearTargetOf(WatchedObject(CHUDItem::m_Target));
        }
    }
    return ship->GetTarget();
}

// Retail: 0x004e4ba0
void CHUDTarget::SelectNextSubTarget()
{
    if (m_SubTargetCount != RebuildSubTargets(&m_SubTargets))
    {
        m_SubTargetCount = RebuildSubTargets(&m_SubTargets);
        m_SubTargetCursor = 0;
    }
    if (m_SubTargetCount <= 0 || WatchedObject(m_ViewObject) == nullptr)
    {
        return;
    }
    ++m_SubTargetCursor;
    if (m_SubTargetCursor >= m_SubTargetCount)
    {
        m_SubTargetCursor = 0;
    }
    int const wanted = m_SubTargetCursor;
    RebuildSubTargets(&m_SubTargets); // rebuilt once more before the walk, as in the original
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
    SpaceSendSetTarget(WatchedObject(m_ViewObject)->GetID(), key);
}

// Retail: 0x004e4cc0
void CHUDTarget::SelectPreviousSubTarget()
{
    if (m_SubTargetCount != RebuildSubTargets(&m_SubTargets))
    {
        m_SubTargetCount = RebuildSubTargets(&m_SubTargets);
        m_SubTargetCursor = 0;
    }
    if (m_SubTargetCount <= 0 || WatchedObject(m_ViewObject) == nullptr)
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
    SpaceSendSetTarget(WatchedObject(m_ViewObject)->GetID(), key);
}

// Retail: 0x004e4dd0
int CHUDTarget::RebuildSubTargets(std::map<unsigned short, long>* map)
{
    map->clear();
    CObject* const object = CObjectOfObjRw(WatchedObject(m_ViewObject));
    if (object != nullptr && IsObjectClass(object, CObject::CLASS_EQ_OBJ))
    {
        CEqObj* const eqObj = static_cast<CEqObj*>(object);
        ArchGrpTraverser groupWalk;
        ArchGroup* group = eqObj->GetArchGroups().Traverse(groupWalk);
        while (group != nullptr)
        {
            (*map)[group->GetID()] = group->GetRootIndex();
            group = eqObj->GetArchGroups().Traverse(groupWalk);
        }

        EquipTraverser equipWalk(0x1ee0);
        CEquip* equip = eqObj->GetEquipManager().Traverse(equipWalk);
        while (equip != nullptr)
        {
            CAttachedEquip* const attached = static_cast<CAttachedEquip*>(equip);
            if (attached->IsConnected() && equip->EquipArch()->IDsName != 0)
            {
                (*map)[equip->GetID()] = attached->GetRootIndex();
            }
            equip = eqObj->GetEquipManager().Traverse(equipWalk);
        }
    }
    return (int)map->size();
}

// Retail: 0x004e49c0
void CHUDTarget::GetSubTargetName(wchar_t* out)
{
    out[0] = 0;
    if (m_SubTargetFlash.SubID == SUBOBJ_ID_NONE)
    {
        return;
    }
    CObject* const object = CObjectOfObjRw(WatchedObject(m_ViewObject));
    if (object == nullptr || !IsObjectClass(object, CObject::CLASS_EQ_OBJ))
    {
        return;
    }
    CEqObj* const eqObj = static_cast<CEqObj*>(object);
    wchar_t name[0x80];
    unsigned length = 0;
    ArchGroup* const group = eqObj->GetArchGroups().FindByID(m_SubTargetFlash.SubID);
    if (group != nullptr)
    {
        length = GetIDsStringWWithRawFallback(
            HUDCollisionGroupTypeIDs(group->GetCollisionGroupType()), name, 0x80);
    }
    else
    {
        CAttachedEquip* const attached =
            CAttachedEquip::Cast(eqObj->GetEquipManager().FindByID(m_SubTargetFlash.SubID));
        if (attached == nullptr || !attached->IsConnected())
        {
            return;
        }
        length = GetIDsStringWWithRawFallback(
            (unsigned)attached->EquipArch()->IDsName, name, 0x80);
    }
    if (length == 0)
    {
        name[0] = 0;
    }
    wcscpy(out, name);
}

// Retail: 0x004e4f70
void CHUDTarget::NextHardpointScreenPos(Vector* outScreen)
{
    // The cursor wraps before and after the step.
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

    IObjRW* const view = WatchedObject(m_ViewObject);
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
    local = info.Position;
    Vector world;
    g_HUDTargetHardpointMath->TransformXform(world, *xform, local);

    ICamera* const camera = AsCamera(&m_ViewCamera);
    Vector const worldPoint = {world.x, world.y, world.z};
    if (camera->ProjectVec(outScreen, &worldPoint) == 0)
    {
        // Off screen: the camera's screen centre.
        outScreen->x = m_ViewCamera.ScreenCenterX;
        outScreen->y = m_ViewCamera.ScreenCenterY;
        return;
    }
    int const* const viewport = camera->GetViewport();
    outScreen->x = outScreen->x - (float)viewport[0];
    outScreen->y = outScreen->y - (float)viewport[1];
}

// Retail: 0x004e50d0
void CHUDTarget::DrawScanSweep()
{
    // While NN_Scanner is up, a red crosshair sweeps from hardpoint to hardpoint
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
    // The original loops while !(m_SweepTime < 0.3), which never ends for a NaN time; here the
    // loop runs while m_SweepTime >= 0.3, the same for every other value.
    while (m_SweepTime >= SWEEP_STEP)
    {
        m_SweepTime = m_SweepTime - SWEEP_STEP;
        m_SweepFrom = m_SweepTo;
        NextHardpointScreenPos(&m_SweepTo);
    }
    float const t = m_SweepTime * SWEEP_RATE;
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

    int const* const viewport = m_ViewCamera.Viewport;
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

        Win3DVertex3f(m_SweepTrail[index].x, 0.0f, 0.0f);
        Win3DVertex3f(m_SweepTrail[index].x, height, 0.0f);
        Win3DVertex3f(0.0f, m_SweepTrail[index].y, 0.0f);
        Win3DVertex3f(width, m_SweepTrail[index].y, 0.0f);
    }
    Win3DEnd();

    // Remember this frame's point: appended, or the oldest dropped when ten are held. The
    // original leaves the third float uninitialised; here it is zero, and nothing reads it back.
    if (m_SweepTrailCount < 10)
    {
        m_SweepTrail[m_SweepTrailCount].x = x;
        m_SweepTrail[m_SweepTrailCount].y = y;
        m_SweepTrail[m_SweepTrailCount].z = 0.0f;
        ++m_SweepTrailCount;
        return;
    }
    memmove(&m_SweepTrail[0], &m_SweepTrail[1], 9 * sizeof(Vector));
    m_SweepTrail[9].x = x;
    m_SweepTrail[9].y = y;
    m_SweepTrail[9].z = 0.0f;
}
