// The maneuver bar: the four maneuver buttons, the cruise button, and the handler of the
// maneuver key commands.
//
// The class is declared in HUD_Maneuvers.h.
//
// Retail: freelancer.exe, class HUD_Maneuvers.

#include "HUD_Maneuvers.h"

#include "Common/Object.h"
#include "Common/DirectiveOps.h"
#include "Common/FLIDMaker.h"
#include "Common/INIReader.h"
#include "Common/PubAI.h"
#include "Server/Pub.h"
#include "Server/IServer.h"
#include "Core/GameOptions.h"
#include "Core/FrameTimer.h"
#include "Interface/EventHandler.h"
#include "HUD_Status.h"
#include "HUD_Core.h"
#include "HUDTarget.h"
#include "Common/Mouse.h"
#include "Network/LoginMgr.h"
#include "Interface/KeyMap.h"
#include "NeuroNet/NNMessaging.h"
#include "NeuroNet/NNModal.h"
#include "Interface/Controls/NNButtonControl.h"   // CNNButtonControl::MontageTile (+0x338)
#include "Interface/Controls/ButtonMontage.h"     // FindButtonMontageTile (FUN_0055a360)
#include "Interface/Controls/NNStaticControl.h"
#include "Interface/Controls/UIPulse.h"
#include "Core/PerfOptions.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/SpaceApp.h"
#include "Space/Letterbox.h"
#include "Interface/Win3D.h"
#include "Interface/Win3DEngineSubmit.h"

#include "DALib/DALib.h"
#include "DACOM/DACOM.h"
#include "EngBase/EngBase.h"
#include "Resources/StringIDs.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

// Helpers local to this file.
namespace
{
    // DAT_00674a58.
    CHUD_Maneuvers* g_HUDManeuvers = nullptr;

    // LAB_004d75a0 / LAB_004d75c0 (static initializers): DAT_00674a18, DAT_00674a14.
    unsigned const MANEUVER_VOICE_CANCELLED = CreateID("cancelled");
    unsigned const MANEUVER_VOICE_TRADE_LANE_DISRUPTED = CreateID("nnvoice_trade_lane_disrupted");

    // DAT_00612638 -- the behaviour name -> button command table (four entries).
    HUDNamedValue const g_ManeuverCommands[4] = {
        {"Dock", USER_MANEUVER_DOCK},
        {"Goto", USER_MANEUVER_GOTO},
        {"Formation", USER_MANEUVER_FORMATION},
        {"FreeFlight", USER_MANEUVER_FREE_FLIGHT},
    };

    // DAT_006125fc -- the four buttons' rest offsets.
    float const g_ButtonHomeOffsets[4][3] = {
        {0.0f, 0.231f, 0.3f},
        {-0.12f, 0.231f, 0.015f},
        {-0.07f, 0.231f, 0.015f},
        {-0.03f, 0.231f, 0.015f},
    };

    // DAT_00612654 -- the frame mesh indexed by the button count (clamped to 9). Entry 0 is the
    // last dword of g_ManeuverCommands (0xc6), which retail would read as a string pointer; the
    // only caller (UpdateButtons) counts every one of the four buttons, so index 0 is never
    // loaded -- the ctor leaves m_FrameButtonCount at 0, which the equality test skips.
    char const* const g_FrameMeshes[10] = {
        nullptr,
        "Interface\\HUD\\HUD_maneuverbox2.cmp",
        "Interface\\HUD\\HUD_maneuverbox3.cmp",
        "Interface\\HUD\\HUD_maneuverbox4.cmp",
        "Interface\\HUD\\HUD_maneuverbox5.cmp",
        "Interface\\HUD\\HUD_maneuverbox6.cmp",
        "Interface\\HUD\\HUD_maneuverbox7.cmp",
        "Interface\\HUD\\HUD_maneuverbox8.cmp",
        "Interface\\HUD\\HUD_maneuverbox9.cmp",
        "Interface\\HUD\\HUD_maneuverbox9.cmp",
    };

    // DAT_0061262c -- the tab mesh UpdateTabAndCruise puts back.
    char const* const g_TabMesh = "Interface\\Baseside\\CITY_maneuvertab1.cmp";

    // DAT_005d8274 (.rdata, a zero dword) -- the second id of the formation request.
    unsigned const FORMATION_REQUEST_SECOND_ID = 0;

    // FUN_00489e80(Id, 0) -- the NN voice queue (NNMessaging.cpp).
    void QueueManeuverVoice(unsigned voiceID)
    {
        NNVoiceEnqueue(voiceID, 0);
    }

    // The IDirectiveInfo words {Kind, 0, BehaviorId} RequestManeuver builds on its stack.
    IDirectiveInfo MakeDirectiveInfo(DirectiveInfoKind kind, int behaviorID)
    {
        IDirectiveInfo info;
        info.m_Kind = kind;
        info.m_Priority = pub::AI::DIR_PRI_NONE;
        info.m_BehaviorID = (unsigned)behaviorID;
        return info;
    }

    // The ship's +0x10 / +0x1c / +0x28 (its orientation's third column) scaled by Scale, plus
    // its position. The x product is stored as a float before the add; y and z are added
    // unrounded.
    void PointAlongShipZ(CShip const* ship, float scale, Vector* out)
    {
        float const cx = ship->GetOrientation().e[0][2];
        float const cy = ship->GetOrientation().e[1][2];
        float const cz = ship->GetOrientation().e[2][2];
        float const scaledX = cx * scale;
        out->x = scaledX + ship->GetPosition().x;
        out->y = (float)((double)cy * scale + ship->GetPosition().y);
        out->z = (float)((double)cz * scale + ship->GetPosition().z);
    }

    // The box transform the three hover tests share: identity with a zero position; a bound instance supplies its whole transform (Engine
    // +0xa0), otherwise the position is +0x60 + +0xa8; then +0xc0 is added. Unlike
    // WinControl::HitTest there is no +0x2d3 orientation reset.
    void ControlBoxTransform(CWinControl* control, Transform* outXform)
    {
        TransformSetIdentity(*outXform);
        if (control->GetMeshHolder().HasInstance())
        {
            const Transform* const source =
                DALib::g_Engine->GetInstanceTransform(control->GetMeshHolder().GetEngineInstance());
            *outXform = *source;
        }
        else
        {
            outXform->translation.x = control->GetPosition().x + control->GetOffset().x;
            outXform->translation.y = control->GetPosition().y + control->GetOffset().y;
            outXform->translation.z = control->GetPosition().z + control->GetOffset().z;
        }
        outXform->translation.x = outXform->translation.x + control->GetHitOffset().x;
        outXform->translation.y = outXform->translation.y + control->GetHitOffset().y;
        outXform->translation.z = outXform->translation.z + control->GetHitOffset().z;
    }

    // The player IObjRW's ship (FUN_0054baf0, +0xc, CBase::Object, class & 0x503), or null.
    CShip* PlayerShip(IObjRW* player)
    {
        return HUDShipOfObjRw(player);
    }
} // namespace

bool HUDNamedValue::Lookup(char const* name, int* outValue, unsigned count) const
{
    // FUN_004d9ca0.
    for (unsigned i = 0; i < count; ++i)
    {
        if (this[i].m_Name != nullptr && _stricmp(name, this[i].m_Name) == 0)
        {
            *outValue = this[i].m_Value;
            return true;
        }
    }
    return false;
}

CHUD_Maneuvers* GetHUDManeuvers()
{
    return g_HUDManeuvers;
}

CHUD_Maneuvers::CHUD_Maneuvers(INIReader& reader)
{
    // FUN_004d75e0.
    g_HUDManeuvers = this;

    while (reader.ReadValue())
    {
        if (!reader.IsValue("maneuver"))
            continue;

        // Retail (FUN_004d75e0) stores every "maneuver" line, but the panel (Create, OnEvent,
        // the click handler, UpdateButtons, UpdateTabAndCruise) addresses exactly four buttons
        // and four maneuvers, and UpdateButtons reads Buttons[4] past the array for a fifth
        // line; the port stores the first four lines and ignores further ones.
        if (m_Maneuvers.size() >= 4)
            continue;

        // An empty local is appended (FUN_004d9a70 is vector::insert at end); the rest is
        // written on the new element.
        HUDManeuver local;
        memset(&local, 0, sizeof(local));
        m_Maneuvers.push_back(local);
        HUDManeuver& maneuver = m_Maneuvers.back();

        maneuver.name = reader.GetValueString(0);
        maneuver.toolTipIDs = (int)reader.GetValueFloat(1);  // ftol
        maneuver.ids2 = (int)reader.GetValueFloat(2);        // ftol
        maneuver.mesh = reader.GetValueString(3);

        int command = 0;
        bool const found = g_ManeuverCommands->Lookup(maneuver.name.data, &command, 4);
        maneuver.commandID = found ? command : 0;

        maneuver.behaviorID = BehaviorTypes::GetBehaviorID(maneuver.name.data);
        maneuver.grayMesh = reader.GetValueString(4);

        // The first lookup loads the button montage.
        maneuver.montageTile = FindButtonMontageTile(std::string(maneuver.mesh.data));
        maneuver.grayMontageTile = FindButtonMontageTile(std::string(maneuver.grayMesh.data));
    }

    CHUDItem::m_Name = "Maneuvers";
    CHUD_Maneuvers::Create(nullptr, nullptr);   // direct (non-virtual) call
    CWin3D::SetName("HUD_Maneuvers");
    m_ClassName = "HUD_Maneuvers";
    m_FormationState = FORMATION_STATE_IDLE;
    m_FormationTarget.Set(nullptr);
    m_Field398[0] = 0.039f;                      // 0x3d1fbe77
    m_Field398[1] = 0.039f;
    m_Field398[2] = 0.0f;
    m_Field3a4 = -1;
    m_Field3a8 = -1;
    m_TrailField14 = 0.0f;
    m_FrameButtonCount = 0;                      // Create left 9 here
    m_ThrottleRate = 0.0f;
    m_TrailDistance = 100.0f;                    // DAT_005d828c
    m_TabMeshReset = 1;
    m_Field3c8 = 0x13;
    m_Byte3cc = 0;
    m_Byte3cd = 0;
}

CHUD_Maneuvers::~CHUD_Maneuvers()
{
    // FUN_004d7a70: then the member and base destructors.
    g_HUDManeuvers = nullptr;
}

bool CHUD_Maneuvers::Create(CWin3D* newParent, void* data)
{
    // FUN_004d7b50 (this = the WinControl face).
    Vector const zero = {0.0f, 0.0f, 0.0f};

    Vector const framePos = {0.0f, 0.176f, -0.5f};          // 0x3e343958, 0xbf000000
    m_Frame = CreateStaticControl("ManeuverFrame", "Interface\\HUD\\HUD_maneuverbox9.cmp", &framePos,
                                nullptr, &zero, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, &zero);
    m_FrameButtonCount = 9;
    WinControlHalfExtentsFromMesh(&m_FrameHalfExtents, &m_Frame->GetMeshHolder());

    // The first four elements, whatever the vector holds (no size check, as in retail).
    Vector const buttonHalf = {0.014f, 0.014f, 0.0f};        // 0x3c656042
    for (int i = 0; i < 4; ++i)
    {
        char buttonName[0x64];
        sprintf(buttonName, "ManeuverButton%d", i);
        Vector const pos = {g_ButtonHomeOffsets[i][0], g_ButtonHomeOffsets[i][1],
                            g_ButtonHomeOffsets[i][2]};
        HUDManeuver const& maneuver = m_Maneuvers.data()[i];
        CWinControl* const button =
            CreateButtonControl(buttonName, maneuver.mesh.data, nullptr, "ui_select_item", nullptr,
                                &pos, nullptr, &buttonHalf, 0, 1, 0, 0, maneuver.toolTipIDs, 0,
                                maneuver.commandID);
        m_Buttons[i] = button;
        button->SetHomeOffset(pos);
        button->Hide();
    }

    Vector const tabPos = {0.0f, 0.292f, -1.0f};             // 0x3e958106, 0xbf800000
    m_Tab = CreateStaticControl("ManeuverTab", "Interface\\Baseside\\CITY_maneuvertab1.cmp", &tabPos,
                              nullptr, &zero, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, &zero);
    m_Tab->Hide();
    WinControlHalfExtentsFromMesh(&m_TabHalfExtents, &m_Tab->GetMeshHolder());

    Vector const cruisePos = {0.0f, 0.297f, 0.0f};           // 0x3e981062
    m_CruiseButton = CreateButtonControl("ManeuverCruiseButton", "interface\\HUD\\hud_mnvrwarp.3db",
                                       nullptr, "ui_select_item", nullptr, &cruisePos, nullptr,
                                       &buttonHalf, 0, 1, 0, 0, IDS_TIP_CRUISE, 0, USER_CRUISE);
    m_CruiseButton->Hide();

    // Registered in this order.
    unsigned const commands[0x18] = {
        USER_MANEUVER_TRAIL, USER_MANEUVER_EVADE, USER_MANEUVER_DOCK, USER_MANEUVER_GOTO,
        USER_MANEUVER_FACE, USER_MANEUVER_ENGINEKILL, USER_MANEUVER_BRAKE_REVERSE,
        USER_MANEUVER_DRASTIC_EVADE, USER_MANEUVER_FORMATION, USER_MANEUVER_STRAFE,
        USER_MANEUVER_FREE_FLIGHT, USER_CRUISE,
        USER_MANEUVER_TRAIL_CLOSER, USER_MANEUVER_TRAIL_FARTHER, USER_MANEUVER_CORKSCREW_EVADE,
        USER_MANEUVER_SLIDE_EVADE, USER_MANEUVER_SLIDE_EVADE_RIGHT, USER_MANEUVER_SLIDE_EVADE_LEFT,
        USER_MANEUVER_SLIDE_EVADE_UP, USER_MANEUVER_SLIDE_EVADE_DOWN, USER_INC_THROTTLE,
        USER_DEC_THROTTLE, USER_WHEEL, USER_CANCEL,
    };
    for (unsigned i = 0; i < 0x18; ++i)
        RegisterEvent(commands[i]);

    SetOffset(0.0f, 0.0f, -1.0f);
    SetPosition(&m_Position);
    return CWin3D::Create(newParent, data);
}

bool CHUD_Maneuvers::OnEvent(unsigned msgID)
{
    // LAB_004d7f60 (this = the handler face at +0x364).
    // Brake key up.
    if (msgID == USER_MANEUVER_BRAKE_REVERSE && HUDCommandRecord()->keyDown == 0)
    {
        SetPlayerBrakeReverse(false);
        return true;
    }

    // With the pick blocked or the letterbox up only the strafe key-ups get through.
    if (HUDIsMousePickBlocked() || IsLetterboxVisible())
    {
        if (msgID != USER_MANEUVER_SLIDE_EVADE_LEFT && msgID != USER_MANEUVER_SLIDE_EVADE_RIGHT &&
            msgID != USER_MANEUVER_SLIDE_EVADE_UP && msgID != USER_MANEUVER_SLIDE_EVADE_DOWN)
            return false;
        if (HUDCommandRecord()->keyDown != 0)
            return false;
        SetPlayerStrafeBurst(STRAFE_NONE);
        return true;
    }

    CShip* const ship = PlayerShip(GetPlayerObjRW());
    if (ship == nullptr)
        return false;
    IBehaviorManager* const behavior = ship->GetBehaviorInterface();
    if (behavior == nullptr)
        return false;
    int const current = behavior->GetCurrentBehaviorIndex();

    switch (msgID)
    {
    case USER_MANEUVER_TRAIL_CLOSER:
        // Trail closer; the unrounded difference is compared.
        if (current == BEHAVIOR_TRAIL)
        {
            double const closer = (double)m_TrailDistance - 20.0;   // DAT_005d8290
            m_TrailDistance = (float)closer;
            if (closer < 20.0)                                                // DAT_005d8284
                m_TrailDistance = 20.0f;
            SetPlayerBehaviorDirectionGated(0.0f, 0.0f, m_TrailDistance);
        }
        return true;

    case USER_MANEUVER_TRAIL_FARTHER:
        // Trail farther; clamped only when above 2000.
        if (current == BEHAVIOR_TRAIL)
        {
            double const farther = 20.0 + (double)m_TrailDistance;
            m_TrailDistance = (float)farther;
            if (farther > 2000.0)                                             // DAT_005d8288
                m_TrailDistance = 2000.0f;
            SetPlayerBehaviorDirectionGated(0.0f, 0.0f, m_TrailDistance);
        }
        return true;

    case USER_MANEUVER_CORKSCREW_EVADE:
        RequestManeuver(BEHAVIOR_EVADE, false);
        return true;

    case USER_MANEUVER_SLIDE_EVADE_LEFT:
    case USER_MANEUVER_SLIDE_EVADE_RIGHT:
    case USER_MANEUVER_SLIDE_EVADE_UP:
    case USER_MANEUVER_SLIDE_EVADE_DOWN:
        // Key down -- the direction of the key; key up -- the first strafe key still held
        // (KeyMap FUN_005784a0), else none.
        if (HUDCommandRecord()->keyDown != 0)
        {
            SetPlayerStrafeBurst((StrafeDir)(msgID - USER_MANEUVER_SLIDE_EVADE));
            return true;
        }
        if (KeyMapIsCommandHeld(USER_MANEUVER_SLIDE_EVADE_LEFT))
        {
            SetPlayerStrafeBurst(STRAFE_LEFT);
            return true;
        }
        if (KeyMapIsCommandHeld(USER_MANEUVER_SLIDE_EVADE_RIGHT))
        {
            SetPlayerStrafeBurst(STRAFE_RIGHT);
            return true;
        }
        if (KeyMapIsCommandHeld(USER_MANEUVER_SLIDE_EVADE_UP))
        {
            SetPlayerStrafeBurst(STRAFE_UP);
            return true;
        }
        if (KeyMapIsCommandHeld(USER_MANEUVER_SLIDE_EVADE_DOWN))
        {
            SetPlayerStrafeBurst(STRAFE_DOWN);
            return true;
        }
        SetPlayerStrafeBurst(STRAFE_NONE);
        return true;

    case USER_CRUISE:
        SetPlayerCruise(!GetPlayerEngineCruiseActive());
        return true;

    case USER_CANCEL:
    {
        if (NNMainButtonHasActivePanel())
            return false;
        if (!HUDStatusIsRearView() && HUDStatusIsTurretView())
        {
            HUDPostCommand(USER_AUTO_TURRET, 0);
            return true;
        }
        IObjRW* const player = GetPlayerObjRW();
        if (player == nullptr)
            return true;
        // A non-ship player object gives a null CShip, which retail hands to is_launching as
        // it is.
        CShip* const playerShipNow = PlayerShip(player);
        if (playerShipNow->IsLaunching())
            return true;
        bool cancelled = false;
        int const now = playerShipNow->GetBehaviorInterface()->GetCurrentBehaviorIndex();
        if (now != -1 && now != BEHAVIOR_FREE_FLIGHT)
        {
            if (!RequestManeuver(BEHAVIOR_FREE_FLIGHT, false))
                return false;
            cancelled = true;
        }
        if (GetPlayerEngineCruiseActive())
        {
            SetPlayerCruise(false);
            QueueManeuverVoice(MANEUVER_VOICE_CANCELLED);
        }
        else if (cancelled)
        {
            QueueManeuverVoice(MANEUVER_VOICE_CANCELLED);
        }
        return true;
    }

    case USER_MANEUVER_ENGINEKILL:
        SetPlayerEngageEngine(!GetPlayerEngineIsActive());
        return true;

    case USER_MANEUVER_BRAKE_REVERSE:
        // Key up was handled above; the record is read again here.
        if (HUDCommandRecord()->keyDown == 0)
        {
            SetPlayerBrakeReverse(false);
            return true;
        }
        SetPlayerBrakeReverse(true);
        return true;

    case USER_INC_THROTTLE:
        m_ThrottleRate = HUDCommandRecord()->keyDown != 0 ? 1.0f : 0.0f;
        return true;

    case USER_DEC_THROTTLE:
        if (GetPlayerEngineCruiseActive())
            SetPlayerCruise(false);
        m_ThrottleRate = HUDCommandRecord()->keyDown != 0 ? -1.0f : 0.0f;
        return true;

    case USER_WHEEL:
    {
        // The mouse wheel steps the throttle by 0.2 (DAT_005d8298); the unrounded value is
        // clamped.
        int const wheel = GetClientMouseWheel();
        if (wheel < 0)
        {
            double const lower = (double)GetLastPlayerThrottle() -
                                 (double)0.2f;
            float throttle = (float)lower;
            if (lower < 0.0)
                throttle = 0.0f;
            SetPlayerThrottle(throttle);
        }
        else if (wheel > 0)
        {
            double const higher = (double)GetLastPlayerThrottle() +
                                  (double)0.2f;
            float throttle = (float)higher;
            if (higher > 1.0)
                throttle = 1.0f;
            SetPlayerThrottle(throttle);
        }
        return true;
    }

    case USER_MANEUVER_TRAIL:
    case USER_MANEUVER_EVADE:
    case USER_MANEUVER_DOCK:
    case USER_MANEUVER_GOTO:
    case USER_MANEUVER_FACE:
    case USER_MANEUVER_DRASTIC_EVADE:
    case USER_MANEUVER_FORMATION:
    case USER_MANEUVER_STRAFE:
    case USER_MANEUVER_FREE_FLIGHT:
    {
        // The first of the first four maneuvers whose command this is.
        HUDManeuver* const first = m_Maneuvers.data();
        for (int i = 0; i < 4; ++i)
        {
            if (first[i].commandID == (int)msgID)
            {
                ActivateManeuver(&first[i]);
                return true;
            }
        }
        return true;
    }

    default:
        // Includes 0x84: registered by Create, but its jump-table byte is the default.
        return false;
    }
}

bool CHUD_Maneuvers::OnResult(int param1, int param2, int param3)
{
    // LAB_004d9410 (this = the RequestCB face at +0x368).
    (void)param3;
    if (param1 != 1)
        return false;
    if (param2 == 0)
    {
        m_FormationState = FORMATION_STATE_ANSWERED;
        RequestManeuver(BEHAVIOR_FORMATION, true);
        return false;
    }
    if (param2 == -1)
    {
        m_FormationState = FORMATION_STATE_ANSWERED;
        return false;
    }
    m_FormationState = FORMATION_STATE_REFUSED;
    RequestManeuver(-1, false);
    return false;
}

void CHUD_Maneuvers::UpdateInactive()
{
    // FUN_004d8570 (this = the WinControl face).
    if (GetClientMouseCursorDrawFlag() != 0 && GetPlayerObjRW() != nullptr &&
        !IsLetterboxVisible())
    {
        SetHiddenWithChildren(false);
    }
    CWin3D::UpdateInactive();
}

void CHUD_Maneuvers::Update()
{
    // LAB_004d85c0 (this = the WinControl face).
    // Skipped only when the rate compares equal to 0 (NaN goes on).
    if (!(m_ThrottleRate == 0.0f))
    {
        float const last = GetLastPlayerThrottle();
        double const sum =
            GetClientFrameTimeCapped() * (double)m_ThrottleRate + (double)last;
        float throttle = (float)sum;
        if (sum > 1.0)
            throttle = 1.0f;
        if ((double)throttle < 0.0)
            throttle = 0.0f;
        SetPlayerThrottle(throttle);
    }

    if (GetClientMouseCursorDrawFlag() != 0 && GetGameOption(GAME_OPT_INTERFACE_GROUP) != 0 &&
        GetGameOption(GAME_OPT_HUD) != 0 && GetPlayerObjRW() != nullptr && !IsLetterboxVisible())
    {
        UpdateButtons();
        CWin3D::Update();
        return;
    }
    SetHiddenWithChildren(true);
    CWin3D::Update();
}

void CHUD_Maneuvers::Draw()
{
    // LAB_004d8690 (this = the WinControl face).
    if (CSpaceApp::IsInitInProgress())
        return;

    // Without the auto-hide option (Applied <= 0.999, or NaN) the bar is drawn as it is.
    if (!((double)FindPerfOption("autohide_maneuver_bar")->applied > 0.999))
    {
        CWinControl::Draw();
        return;
    }

    // Otherwise only while the mouse ray is over the frame or the tab.
    Transform xform;
    Vector ray;
    ControlBoxTransform(m_Frame, &xform);
    if (Win3DRayHitsAABBHalfExtents(&m_FrameHalfExtents, &xform, Win3DGetMouseRay(&ray)))
    {
        CWinControl::Draw();
        return;
    }
    ControlBoxTransform(m_Tab, &xform);
    if (Win3DRayHitsAABBHalfExtents(&m_TabHalfExtents, &xform, Win3DGetMouseRay(&ray)))
        CWinControl::Draw();
}

bool CHUD_Maneuvers::HitTest(Vector const* ray)
{
    // LAB_004d9820 (this = the WinControl face).
    if (CWinControl::HitTest(ray))               // FUN_005a0340
        return true;
    Transform xform;
    ControlBoxTransform(m_Tab, &xform);
    return Win3DRayHitsAABBHalfExtents(&m_TabHalfExtents, &xform, ray);
}

intptr_t CHUD_Maneuvers::SetProperty(int msg, uintptr_t a, uintptr_t b)
{
    // LAB_004d8da0 (this = the WinControl face). Only 0x26 is handled; nothing is forwarded to
    // WinControl.
    (void)b;
    if (msg != WIN_NOTIFY_CLICK)
        return 0;
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
        return 0;
    // The behaviour manager is fetched and not used (no null test on the ship).
    CShip* const ship = PlayerShip(player);
    (void)ship->GetBehaviorInterface();

    for (int i = 0; i < 4; ++i)
    {
        if (reinterpret_cast<uintptr_t>(m_Buttons[i]) == a)
        {
            ActivateManeuver(&m_Maneuvers.data()[i]);
            return 0;
        }
    }
    return 0;
}

void CHUD_Maneuvers::UpdateButtons()
{
    // FUN_004d88f0.
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
        return;
    IBehaviorManager* const behavior = PlayerShip(player)->GetBehaviorInterface();
    int const current = behavior->GetCurrentBehaviorIndex();
    int const maneuverCount = (int)m_Maneuvers.size();

    int const order[4] = {0, 2, 1, 3};
    HUDManeuver* lastShown = nullptr;
    int shown = 0;
    for (int i = 0; i < 4; ++i)
    {
        int const index = order[i];
        HUDManeuver* const maneuver = &m_Maneuvers.data()[index];
        int const id = maneuver->behaviorID;
        maneuver->selected = 0;

        // Available unless (-1 / 0x12 and not the current behaviour), or the manager answers
        // EVAL_SKIP for it -- which a disrupted trade-lane dock and the current behaviour still
        // pass.
        bool available = true;
        if ((id == -1 || id == BEHAVIOR_DRASTIC_EVADE) && current != id)
        {
            available = false;
        }
        else if (behavior->ExternalPlayerEvaluate(id) == EVAL_SKIP)
        {
            if ((maneuver->behaviorID != BEHAVIOR_DOCK || !IsTargetTradeLaneDisrupted()) &&
                current != maneuver->behaviorID)
            {
                available = false;
            }
        }

        CWinControl* const button = m_Buttons[index];
        if (available)
        {
            ++shown;
            button->Show();
            lastShown = maneuver;
            button->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&g_NNPaletteGrey), 0);
            bool const currentFlag = maneuver->behaviorID == current;
            button->SetProperty(WIN_PROP_LIT, currentFlag ? 1u : 0u, 0);

            bool gray = currentFlag;
            if (!gray && !HUDIsMousePickBlocked())
            {
                Vector ray;
                gray = button->HitTest(Win3DGetMouseRay(&ray));
            }
            // The montage tile goes straight into the ButtonControl's +0x338.
            if (gray && maneuver->grayMesh.length != 0)
            {
                button->SetProperty(WIN_PROP_MESH, reinterpret_cast<uintptr_t>(maneuver->grayMesh.data), 0);
                static_cast<CNNButtonControl*>(button)->SetMontageTile(maneuver->grayMontageTile);
            }
            else
            {
                button->SetProperty(WIN_PROP_MESH, reinterpret_cast<uintptr_t>(maneuver->mesh.data), 0);
                static_cast<CNNButtonControl*>(button)->SetMontageTile(maneuver->montageTile);
            }
        }
        else
        {
            // Shown too, gray, and tinted with B = 1.
            button->Show();
            button->SetProperty(WIN_PROP_MESH, reinterpret_cast<uintptr_t>(maneuver->grayMesh.data), 0);
            static_cast<CNNButtonControl*>(button)->SetMontageTile(maneuver->grayMontageTile);
            button->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&g_NNPaletteGrey), 1);
            ++shown;
        }
    }
    if (lastShown != nullptr)
        lastShown->selected = 1;

    SetFrameButtonCount(shown);

    // The visible buttons laid out left to right, 0.04 apart (DAT_005d845c), centred (an even
    // count starts half a step, DAT_005d1fe4, to the right).
    float const start = (shown & 1) != 0 ? 0.0f : 0.02f;
    float x = (float)((double)start -
                                 (double)(shown / 2) * (double)0.04f);
    for (int i = 0; i < maneuverCount; ++i)
    {
        // Retail walks Buttons[] as far as the vector's size (hud.ini has four lines).
        CWinControl* const button = m_Buttons[i];
        if (!button->HasFlag(WIN3D_VISIBLE))
            continue;
        Vector const pos = {x, 0.1777f, 0.5f};    // 0x3e35f6fd, 0x3f000000
        button->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&pos), 0);
        x = x + 0.04f;
    }

    UpdateTabAndCruise(current);
}

void CHUD_Maneuvers::UpdateTabAndCruise(int behaviorID)
{
    // FUN_004d8bf0.
    if (behaviorID != BEHAVIOR_FREE_FLIGHT && behaviorID != BEHAVIOR_GOTO && behaviorID != BEHAVIOR_TRAIL && behaviorID != BEHAVIOR_EVADE &&
        behaviorID != BEHAVIOR_DOCK)
    {
        m_Tab->Hide();
        m_CruiseButton->Hide();
        return;
    }

    m_Tab->Show();

    // The offset of the button the tab sits under (Goto: button 1, Dock: button 2, anything
    // else: button 0), read through property 7.
    Vector offset = {0.0f, 0.0f, 0.0f};
    CWinControl* anchor = m_Buttons[0];
    if (behaviorID == BEHAVIOR_GOTO)
        anchor = m_Buttons[1];
    else if (behaviorID == BEHAVIOR_DOCK)
        anchor = m_Buttons[2];
    anchor->SetProperty(WIN_PROP_GET_OFFSET, reinterpret_cast<uintptr_t>(&offset), 0);

    if (m_TabMeshReset != 1)
    {
        m_TabMeshReset = 1;
        m_Tab->SetProperty(WIN_PROP_MESH, reinterpret_cast<uintptr_t>(g_TabMesh), 0);
        WinControlHalfExtentsFromMesh(&m_TabHalfExtents, &m_Tab->GetMeshHolder());
    }

    offset.x = offset.x + offset.x;
    offset.y = 0.294f;                          // 0x3e966cf5
    offset.z = -1.0f;
    m_Tab->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&offset), 0);

    // The cruise button is shown either way; away from Goto, FreeFlight and Dock it moves left
    // by 0.032 (DAT_005d69c0).
    m_CruiseButton->Show();
    if (behaviorID != BEHAVIOR_GOTO && behaviorID != BEHAVIOR_FREE_FLIGHT && behaviorID != BEHAVIOR_DOCK)
        offset.x = offset.x - 0.032f;

    offset.y = 0.297f;                          // 0x3e981062
    offset.z = 0.0f;
    m_CruiseButton->SetProperty(WIN_PROP_OFFSET, reinterpret_cast<uintptr_t>(&offset), 0);
    m_CruiseButton->SetProperty(WIN_PROP_LIT, GetPlayerEngineCruiseActive() ? 1u : 0u, 0);
}

bool CHUD_Maneuvers::RequestManeuver(int behaviorID, bool flag)
{
    // FUN_004d8e20.
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
        return false;
    // A non-ship player object gives a null CShip, which retail passes to
    // get_behavior_interface as it is.
    CShip* const ship = PlayerShip(player);
    IBehaviorManager* const behavior = ship->GetBehaviorInterface();

    IDirectiveInfo const info = MakeDirectiveInfo(DIRECTIVE_INFO_BEHAVIOR, behaviorID);
    bool result = false;

    switch (behaviorID)
    {
    case BEHAVIOR_NONE:
    case BEHAVIOR_FREE_FLIGHT:
    {
        // Free flight with no op, then the steering reset.
        IDirectiveInfo const freeFlight = MakeDirectiveInfo(DIRECTIVE_INFO_BEHAVIOR, BEHAVIOR_FREE_FLIGHT);
        result = behavior->SetCurrentDirective(freeFlight, nullptr);
        ResetPlayerBehaviorDirection();
        break;
    }

    case BEHAVIOR_TRAIL:
    {
        // Trail the ship's target.
        pub::AI::CDirectiveTrailOp op;
        IObjRW* const target = ship->GetTarget();
        if (target == nullptr)
            return false;
        op.m_TargetID = target->GetID();
        op.m_TrailDistance = m_TrailDistance;
        op.m_Field14 = m_TrailField14;
        result = behavior->SetCurrentDirective(info, &op);
        break;
    }

    case BEHAVIOR_STRAFE:
    {
        // Strafe past the target.
        pub::AI::CDirectiveStrafeOp op;
        IObjRW* const target = ship->GetTarget();
        if (target == nullptr)
            return false;
        op.m_TargetID = target->GetID();
        result = behavior->SetCurrentDirective(info, &op);
        break;
    }

    case BEHAVIOR_FACE:
    {
        // Face the target (mode 1), or a point 10000 ahead (mode 2, DAT_005ca21c).
        pub::AI::CDirectiveFaceOp op;
        IObjRW* const target = ship->GetTarget();
        if (target != nullptr)
        {
            op.m_TargetID = target->GetID();
            op.m_Mode = FACE_KIND_OBJECT;
            op.m_KillEngine = 1;
        }
        else
        {
            Vector point;
            PointAlongShipZ(ship, -10000.0f, &point);
            op.m_Mode = FACE_KIND_POINT;
            op.m_TargetID = 0;
            op.m_KillEngine = 1;
            op.m_FacePoint = point;
        }
        result = behavior->SetCurrentDirective(info, &op);
        break;
    }

    case BEHAVIOR_GOTO:
    {
        // Go to the target, or to a point 100000 ahead (DAT_005d8460).
        pub::AI::CDirectiveGotoOp op;
        op.m_FlyThrough = 0;
        IObjRW* const target = ship->GetTarget();
        if (target != nullptr)
        {
            op.m_GotoKind = GOTO_KIND_OBJECT;
            op.m_TargetID = (int32_t)target->GetID();
            float radius = 0.0f;
            Vector center;
            target->GetPhysicalRadius(radius, center);
            // get_type's result is not tested; the type word is read either way (retail reads
            // an unwritten stack slot when the call fails; the port starts it at 0).
            unsigned type = 0;
            target->GetType(type);
            float factor = 1.0f;
            if ((type & (OBJ_FIGHTER | OBJ_FREIGHTER)) != 0)
                factor = 5.0f;                                     // DAT_005d8464
            else if ((type & (OBJ_GUNBOAT | OBJ_TRANSPORT)) != 0)
                factor = 2.0f;                                     // DAT_005d55b4
            else if ((type & (OBJ_CRUISER | OBJ_CAPITAL | OBJ_MINING)) != 0)
                factor = 1.0f;                                     // DAT_005c75dc
            else if ((type & (OBJ_MOON | OBJ_PLANET | OBJ_SUN | OBJ_BLACKHOLE)) != 0)
                factor = 0.5f;                                     // DAT_005c75e0
            else if ((type & OBJ_SOLAR_NO_WAYPOINT_MASK) != 0)
                factor = 1.0f;                                     // DAT_005c75dc
            double const range = (double)factor * (double)radius;
            op.m_ArrivalRange = (float)range;
            if (range < 100.0)                                     // DAT_005ca320
                op.m_ArrivalRange = 100.0f;
            if (type == OBJ_WAYPOINT)
                op.m_ArrivalRange = 100.0f;
            else if (type == OBJ_TRADELANE_RING)
                op.m_ArrivalRange = 750.0f;                              // 0x443b8000
        }
        else
        {
            op.m_GotoKind = GOTO_KIND_POINT;
            op.m_ArrivalRange = 500.0f;                                  // 0x43fa0000
            Vector point;
            PointAlongShipZ(ship, -100000.0f, &point);
            op.m_Destination = point;
        }
        result = behavior->SetCurrentDirective(info, &op);
        if (target == nullptr)
            ResetPlayerBehaviorDirection();
        break;
    }

    case BEHAVIOR_FORMATION:
    {
        // Formation.
        if (flag)
        {
            // The accepted request -- the op is set, the result is not kept.
            pub::AI::CDirectiveFormationOp op;
            behavior->SetCurrentDirective(info, &op);
            break;
        }
        if (m_FormationState == FORMATION_STATE_REQUESTED)
            break;

        // Watch the target (or its formation leader), then ask the player's ship for a
        // formation request (IObjAffect slot 23) and return at once.
        IObjRW* const target = ship->GetTarget();
        m_FormationTarget.Set(target != nullptr ? static_cast<CWatchable const*>(target) : nullptr);
        if (m_FormationTarget.Target() == nullptr || WatchedObject(m_FormationTarget) == nullptr)
            return true;
        IObjRW* leader = nullptr;
        WatchedObject(m_FormationTarget)->GetFormationLeader(leader);
        if (leader != nullptr)
            m_FormationTarget.Set(static_cast<CWatchable const*>(leader));
        m_FormationState = FORMATION_STATE_REQUESTED;
        if (behavior->GetCurrentBehaviorIndex() == BEHAVIOR_DOCK)
        {
            IDirectiveInfo const undock = MakeDirectiveInfo(DIRECTIVE_INFO_CANCEL, behaviorID);
            behavior->SetCurrentDirective(undock, nullptr);
        }
        unsigned const targetID = WatchedObject(m_FormationTarget)->GetID();
        IObjRW* const self = WatchedObject(CHUDItem::m_Target);
        static_cast<IObjAffect*>(self)->RequestEvent(REQUEST_EVENT_FORMATION, &targetID, &FORMATION_REQUEST_SECOND_ID, 0,
                                                static_cast<IObjAffect::CRequestCB*>(this));
        return true;
    }

    case BEHAVIOR_DOCK:
    {
        // Dock with the target.
        pub::AI::CDirectiveDockOp op;
        IObjRW* const target = ship->GetTarget();
        if (target == nullptr)
            return false;
        op.m_DockObjectID = target->GetID();
        result = behavior->SetCurrentDirective(info, &op);
        break;
    }

    case BEHAVIOR_CRUISE:
    case BEHAVIOR_LOOT:
        // The directive with no op.
        result = behavior->SetCurrentDirective(info, nullptr);
        break;

    default:
        // Any other id (5 among them, from OnEvent 0x83): no directive, only the server call.
        break;
    }

    // With a target, IServer::SetManeuver (slot 66) on the connection DAT_00673344 with
    // {this panel's object id, the target's id, BehaviorId}.
    IObjRW* const target = ship->GetTarget();
    if (target == nullptr)
        return result;

    SetManeuverInfo maneuver;
    maneuver.shipFrom = WatchedObject(CHUDItem::m_Target)->GetID();
    maneuver.objectID = target->GetID();
    maneuver.flag = (unsigned)behaviorID;
    g_Server->SetManeuver(GetPlayerConnectionID(), maneuver);
    return result;
}

void CHUD_Maneuvers::ActivateManeuver(HUDManeuver* maneuver)
{
    // FUN_004d9470.
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
        return;
    if (HUDIsMousePickBlocked())
        return;
    m_Field3a4 = -1;
    m_Field3a8 = -1;

    if (maneuver->behaviorID == -1)
    {
        RequestManeuver(-1, false);
        QueueManeuverVoice(MANEUVER_VOICE_CANCELLED);
        return;
    }

    IBehaviorManager* const behavior = PlayerShip(player)->GetBehaviorInterface();
    int const current = behavior->GetCurrentBehaviorIndex();
    int const id = maneuver->behaviorID;
    if (current == id)
    {
        // The running maneuver again -- re-sent unless it is none / free flight.
        if (current == -1 || current == BEHAVIOR_FREE_FLIGHT)
            return;
        RequestManeuver(id, false);
        return;
    }

    if (behavior->ExternalPlayerEvaluate(id) != EVAL_SKIP)
    {
        NNVoiceEnqueueByName(maneuver->name.data);
        RequestManeuver(maneuver->behaviorID, false);
        if (maneuver->behaviorID == BEHAVIOR_TRAIL)
        {
            m_TrailDistance = 100.0f;              // DAT_005d828c
            m_TrailField14 = 0.0f;
        }
        return;
    }

    // Refused -- a dock at a trade-lane ring with its shield down says why.
    if (maneuver->behaviorID == BEHAVIOR_DOCK && IsTargetTradeLaneDisrupted())
        QueueManeuverVoice(MANEUVER_VOICE_TRADE_LANE_DISRUPTED);
}

void CHUD_Maneuvers::SetFrameButtonCount(int count)
{
    // FUN_004d95b0.
    if (count == -1)
    {
        // Count the maneuvers the manager does not refuse.
        count = 0;
        IObjRW* const player = GetPlayerObjRW();
        if (player == nullptr)
            return;
        IBehaviorManager* const behavior = PlayerShip(player)->GetBehaviorInterface();
        int const maneuverCount = (int)m_Maneuvers.size();
        for (int i = 0; i < maneuverCount; ++i)
        {
            int const id = m_Maneuvers[i].behaviorID;
            if (id != -1 && behavior->ExternalPlayerEvaluate(id) != EVAL_SKIP)
                ++count;
        }
    }

    if (m_FrameButtonCount == count)
        return;
    m_FrameButtonCount = count;
    if (count > 9)
        m_FrameButtonCount = 9;
    m_Frame->SetProperty(WIN_PROP_MESH, reinterpret_cast<uintptr_t>(g_FrameMeshes[m_FrameButtonCount]), 0);
    WinControlHalfExtentsFromMesh(&m_FrameHalfExtents, &m_Frame->GetMeshHolder());

    // The frame box grows (x1.1, y2.5); this window's own box and hit offset are fixed.
    m_FrameHalfExtents.y = m_FrameHalfExtents.y * 2.5f;     // DAT_005d74c8
    m_HalfExtents.x = 0.174f;                               // 0x3e322d0e
    m_FrameHalfExtents.x = m_FrameHalfExtents.x * 1.1f;     // DAT_005d8468
    m_HalfExtents.y = 0.036f;                               // 0x3d1374bc
    m_HalfExtents.z = 0.0f;
    m_HitOffset.x = 0.002f;                                 // 0x3b03126f
    m_HitOffset.y = 0.351f;                                 // 0x3eb3b646
    m_HitOffset.z = 0.0f;
}

bool CHUD_Maneuvers::IsTargetTradeLaneDisrupted()
{
    // FUN_004d9750.
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
        return false;
    CShip* const ship = PlayerShip(player);
    if (ship == nullptr)
        return false;
    IObjRW* const target = ship->GetTarget();
    if (target == nullptr)
        return false;
    unsigned type = 0;
    if (target->GetType(type) != 0)
        return false;
    // Type bit 0x80: a trade-lane ring.
    if ((type & OBJ_TRADELANE_RING) == 0)
        return false;
    CObject const* const object = target->Cobject();
    if (object == nullptr || !IsObjectClass(object, CObject::CLASS_EQ_OBJ))
        return false;
    float maxShield = 0.0f;
    float curShield = 0.0f;
    HUDSampleShieldHitPoints(const_cast<CEqObj*>(static_cast<CEqObj const*>(object)), &maxShield,
                             &curShield, nullptr);
    // True when the shield is at or below zero (or NaN).
    return !((double)curShield > 0.0);
}

// Variables local to this file.
namespace
{
    CHudfactory<CHUD_Maneuvers> g_HUDManeuversFactory("Maneuvers");
} // namespace
