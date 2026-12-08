// The gauge window (HUD_Core): the power / shield / hull chip bars and the speed and thrust
// read-outs under the crosshair, and the shield hit point helper other HUD elements share.
//
// The class is declared in HUD_Core.h; the player-status panel (HUD_Status) is in HUD_Status.cpp.
//
// Retail: freelancer.exe, Client\Space\HUD_Core.cpp.

#include "HUD_Core.h"
#include "Port/BitCast.h"

#include "Core/Player.h"
#include "Space/Objects/GameObj.h"
#include "Common/EShield.h"
#include "Space/Objects/ClientObjDB.h"
#include "Common/Archetype.h"
#include "Common/Equip.h"
#include "Common/Csys.h"
#include "Common/CmnMisc.h"
#include "Common/Object.h"
#include "Common/FLIDMaker.h"
#include "Common/IObjInspectImpl.h"
#include "DACOM/DACOM.h"
#include "DALib/DALib.h"
#include "Core/GameOptions.h"
#include "Core/RenderMgr.h"
#include "Core/Widescreen.h"   // port-only (widescreen)
#include "Interface/EventHandler.h"
#include "HUDTargetableObjects.h"
#include "WeaponGroups.h"
#include "Common/Fonts/IDsStrings.h"
#include "Network/LoginMgr.h"
#include "Interface/KeyMap.h"
#include "Interface/UISounds.h"
#include "Interface/Controls/NNButtonControl.h"
#include "NeuroNet/Economy/NNInventory.h"
#include "Interface/Controls/NNToolTipControl.h"
#include "Common/Mouse.h"
#include "NeuroNet/NNModal.h"
#include "Interface/Controls/NNStaticControl.h"
#include "Interface/Controls/NNTextControl.h"     // CNNTextControl::SetNumberText (FUN_0058a580)
#include "Interface/Controls/TextScratch.h"     // g_NNTextScratchA/B (DAT_0066dc60 / DAT_0066fc60), DAT_006119f8
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerBehavior.h"
#include "Space/PlayerSpawn.h"
#include "Render/IRenderPipeline.h"
#include "Common/Graphics/ScreenQuadState.h"
#include "Interface/Controls/ShipViewControl.h"
#include "Space/Cameras/SpaceCamera.h"
#include "Space/SpaceApp.h"
#include "Space/Letterbox.h"
#include "Interface/UIPage/UIScroll.h"
#include "Interface/Win3D.h"
#include "X86Math/X86Math.h"
#include "Resources/StringIDs.h"

#include <math.h>
#include <cstdio>
#include <cstring>
#include <new>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "HUD_Status.h"


// ---------------------------------------------------------------------------------------------
// Shield sampler
// ---------------------------------------------------------------------------------------------

// Constants local to this file.
namespace
{
    // DAT_00674950 (static initializer LAB_004d4b30); FUN_004d4b50 is its only reader.
    unsigned const SHIELDLESS_SHIP_ID = CreateID("Ku07_02");
} // namespace

void HUDSampleShieldHitPoints(CEqObj* object, float* outMax, float* outCur, bool* outAnyActive)
{
    // FUN_004d4b50.
    *outMax = 0.0f;
    *outCur = 0.0f;
    if (object->GetID() == SHIELDLESS_SHIP_ID)
    {
        return;
    }

    EquipTraverser walk(EQUIP_TYPE_SHIELD); // 0x100
    CEquip* item = object->GetEquipManager().Traverse(walk);
    while (item != nullptr)
    {
        CEShield* const shield = CEShield::Cast(item);
        if (shield != nullptr)
        {
            // Cap stays on the FPU; the floor goes through ftol and is stored back as a float.
            // The product of two floats is exact in a double.
            float const cap = shield->GetMaxHitPoints();
            int const floorInt = (int)((double)shield->GetOfflineThreshold() *
                                                  (double)cap);
            float const floor = (float)floorInt;

            // A difference that is >= 0 or unordered is kept; anything below 0 becomes 0.
            double spare = (double)cap - (double)floor;
            if (spare < 0.0)
            {
                spare = 0.0;
            }
            *outMax = (float)(spare + (double)(*outMax));

            if (shield->IsActive() && outAnyActive != nullptr)
            {
                *outAnyActive = true;
            }

            if (shield->IsFunctioning())
            {
                double left = (double)shield->GetHitPoints() -
                              (double)floor;
                if (left < 0.0)
                {
                    left = 0.0;
                }
                *outCur = (float)(left + (double)(*outCur));
            }
        }
        item = object->GetEquipManager().Traverse(walk);
    }
}

// ---------------------------------------------------------------------------------------------
// Panel singletons
// ---------------------------------------------------------------------------------------------

CHUDTarget* g_HUDTargetPanel = nullptr;

// ---------------------------------------------------------------------------------------------
// HUD_Core
// ---------------------------------------------------------------------------------------------

// Helpers local to this file.
namespace
{
    // FUN_004d5410 constants (.rdata).
    double const HALF_THICKNESS_PER_LINE = 0.005208333333333333; // 005d7e68 (1/192)
    double const SEGMENT_WIDTH_A = 0.08544921875;               // 005d7e60
    double const SEGMENT_WIDTH_B = 0.125;                        // 005d7e58
    double const FIRST_CHIP_SCALE = 0.8;                         // 005d7e50
    double const HALF = 0.5;                                   // 005c75e8
    double const DESIGN_LINE_TO_SCREEN = 0.0013020833333333333;   // 005d7e38 (1/768)

    // DAT_00674980 -- the screen-quad list key FUN_004d5410 flushes; its static initializer
    // LAB_004d4af0 sets it to -1 and nothing else writes it. -1 equals FUN_00403ea0's "current
    // list" key DAT_0061648c, so the flush takes the container of the current material key, the
    // one the chips were just queued on.
    unsigned long g_HUDCoreListKey = 0xffffffff;
} // namespace

CHUD_Core::CHUD_Core(INIReader& /*Reader*/)
    : m_HealthBar(nullptr)
    , m_ShieldBar(nullptr)
    , m_PowerBar(nullptr)
    , m_VelocityText(nullptr)
    , m_ThrustText(nullptr)
    , m_LastVelocity(0)
    , m_LastThrust(0)
    , m_Background2(nullptr)
{
    // FUN_004d4db0. Create(0, 0) is a direct (non-virtual) call. Retail does not write the six
    // child pointers in the ctor; Create fills them before anything reads them.
    CHUDItem::m_Name = "Core";
    CHUD_Core::Create(nullptr, nullptr);
    CWin3D::SetName("HUD_Core");
    m_ClassName = "HUD_Core";
    m_LastVelocity = -999;
    m_LastThrust = -1;
}

CHUD_Core::~CHUD_Core()
{
    // FUN_004d4f20: only the base destructors.
}

bool CHUD_Core::Create(CWin3D* newParent, void* data)
{
    // FUN_004d4fa0 (this = the WinControl face).
    SetMesh("Interface\\hud\\HUD_guagewindow.cmp", 0);

    Vector const zero = {0.0f, 0.0f, 0.0f};

    Vector const backgroundPos = {0.005f, -0.365f, -1.0f};
    m_Background2 = CreateStaticControl("Background2", "Interface\\hud\\HUD_numberboxes.cmp",
                                      &backgroundPos, nullptr, &zero, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0,
                                      &zero);

    Vector const barHalf = {0.085f, 0.0055f, 0.0f};

    Vector const healthPos = {0.005f, -0.376f, -1.0f};
    m_HealthBar = CreateStaticControl("HealthBar", "Interface\\hud\\HUD_hullgauge.3db", &healthPos,
                                    nullptr, &barHalf, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, &zero);
    m_HealthBar->SetProperty(WIN_PROP_TOOL_TIP, 0x470, 0);

    Vector const shieldPos = {0.005f, -0.366f, -1.0f};
    m_ShieldBar = CreateStaticControl("ShieldBar", "Interface\\hud\\HUD_shieldgauge.3db", &shieldPos,
                                    nullptr, &barHalf, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, &zero);
    m_ShieldBar->SetProperty(WIN_PROP_TOOL_TIP, 0x471, 0);

    Vector const powerPos = {0.005f, -0.355f, -1.0f};
    m_PowerBar = CreateStaticControl("PowerBar", "Interface\\hud\\HUD_energygauge.3db", &powerPos,
                                   nullptr, &barHalf, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, &zero);
    m_PowerBar->SetProperty(WIN_PROP_TOOL_TIP, 0x3f2, 0);

    Vector const velocityPos = {0.108f, 0.008f, 0.0f};
    m_VelocityText = CreateTextControl("VelocityText", "Normal", &velocityPos, nullptr, 0.056f, 0.03f,
                                     1.0f, 0, FONT_ALIGN_CENTER, 0, 1);

    Vector const thrustPos = {-0.16f, 0.008f, 0.0f};
    m_ThrustText = CreateTextControl("ThrustText", "Normal", &thrustPos, nullptr, 0.056f, 0.03f, 1.0f,
                                   0, FONT_ALIGN_CENTER, 0, 1);

    m_HalfExtents = {0.1f, 0.02f, 0.0f};
    m_HitOffset = {0.005f, 0.0f, 0.0f};

    RegisterEvent(USER_MINIMIZE_HUD);

    SetOffset(0.005f, -0.365f, -1.0f);
    SetPosition(&m_Placement.translation);
    return CWin3D::Create(newParent, data);
}

bool CHUD_Core::OnEvent(unsigned msgID)
{
    // LAB_004d5370.
    if (HUDIsMousePickBlocked())
    {
        return false;
    }
    if (msgID != USER_MINIMIZE_HUD)
    {
        return false;
    }

    CHUD_Status* const status = GetHUDStatus();
    CHUDTargetBase* target = g_HUDTargetPanel;
    unsigned char const statusOpen = status->GetExpanded();
    if (statusOpen == 0 && target->GetExpanded() == 0)
    {
        // Both closed -- both open, the target panel re-read from DAT_00674b04.
        static_cast<CEventHandler*>(status)->OnEvent(USER_MINIMIZE_HUD);
        static_cast<CEventHandler*>(g_HUDTargetPanel)->OnEvent(USER_MINIMIZE_HUD);
        NNMainButtonOnModalOpen();
        return true;
    }

    // Close whichever is open (the target flag read after the status panel has handled the
    // command, from a fresh DAT_00674b04 when the status panel was open).
    if (statusOpen != 0)
    {
        static_cast<CEventHandler*>(status)->OnEvent(USER_MINIMIZE_HUD);
        target = g_HUDTargetPanel;
    }
    if (target->GetExpanded() != 0)
    {
        static_cast<CEventHandler*>(target)->OnEvent(USER_MINIMIZE_HUD);
    }
    NNMainButtonOnModalOpen();
    return true;
}

void CHUD_Core::DrawBars(float designY, unsigned long color, float ratio)
{
    // FUN_004d5410. The surface size is read as signed.
    int const surfaceWidth = (int)g_RenderSurfaceWidth;
    int const surfaceHeight = (int)g_RenderSurfaceHeight;

    float const halfThickness =
        (float)((double)surfaceHeight * HALF_THICKNESS_PER_LINE);
    // Port-only Hor+: the bars keep their 4:3 size (height-scaled) and stay centred on the
    // full surface below (retail: the segment width from the surface width itself).
    int const segmentWidth = (int)(WidescreenEquivalentSurfaceWidth() * SEGMENT_WIDTH_A *
                                              SEGMENT_WIDTH_B); // ftol
    int const spanInt = segmentWidth << 4;
    double const segmentWidthD = (double)segmentWidth;
    float const firstChip = (float)(segmentWidthD * FIRST_CHIP_SCALE);
    float const span = (float)spanInt;
    float const halfSpan = (float)((double)spanInt * HALF);

    // DAT_006101d8 is the constant {no texture, UV 0,0,1,1} descriptor (never written).
    ScreenQuadSetMaterialKey(DACOM_CRC::GetCRC32("core_bars"));
    ScreenQuadBeginBatchFrame(g_ScreenQuadDefaultFrame, SCREEN_QUAD_BLEND_OPAQUE, false);

    float left = (float)(
        ((double)(surfaceWidth / 2) - (double)halfSpan) +
        segmentWidthD * HALF);
    float const y0 = (float)((double)designY * DESIGN_LINE_TO_SCREEN *
                                        (double)surfaceHeight);
    float right = (float)((double)left + (double)firstChip);
    float const y1 = (float)((double)halfThickness * 2.0 +
                                        (double)y0);
    float const fillEnd = (float)(
        (double)span * (double)ratio + (double)left);

    if (right > fillEnd)
    {
        right = fillEnd;
    }

    // One record per chip, appended inline into the node FUN_00402e30 returned (growth to
    // count + 1 + 0x20 past the capacity), with no test of its extents: {old left, Y0, right,
    // Y1, 1.0f, 1.0f, 0, 0, 1, 1, the colour dword}.
    float const step = (float)segmentWidth;
    int chip = 0;
    do
    {
        float const chipLeft = left;
        double const nextLeft = (double)step + (double)left;
        left = (float)nextLeft;
        ScreenQuadRecord record;
        record.x0 = chipLeft;
        record.y0 = y0;
        record.x1 = right;
        record.y1 = y1;
        record.DepthA = 1.0f;
        record.DepthB = 1.0f;
        BitCopy(record.u0, g_ScreenQuadDefaultFrame[1]);
        BitCopy(record.v0, g_ScreenQuadDefaultFrame[2]);
        BitCopy(record.u1, g_ScreenQuadDefaultFrame[3]);
        BitCopy(record.v1, g_ScreenQuadDefaultFrame[4]);
        record.ColorBits = color;
        ScreenQuadAppendRecord(record);
        // Only a strictly greater (ordered) next left edge ends the row.
        if (nextLeft > (double)fillEnd)
        {
            break;
        }
        double const nextRight = (double)step + (double)right;
        right = (float)nextRight;
        if (nextRight > (double)fillEnd)
        {
            right = fillEnd;
        }
        ++chip;
    } while (chip < 0x10);

    // ZFUNC saved, forced to 8 around the flush and put back, whatever GetRenderState returned.
    // (Retail reads the saved value even when the call fails; the port starts it at 0 instead of
    // stack garbage.)
    IRenderPipeline* const pipe = DALib::g_Pipeline;
    int saved = 0;
    pipe->GetRenderState(D3DRS_ZFUNC, &saved);
    pipe->SetRenderState(D3DRS_ZFUNC, D3DCMP_ALWAYS);
    ScreenQuadFlush(pipe, g_HUDCoreListKey); // FUN_00403ea0(Pipe, DAT_00674980)
    pipe->SetRenderState(D3DRS_ZFUNC, saved);
}

void CHUD_Core::Draw()
{
    // LAB_004d56d0 (this = the WinControl face).
    if (CSpaceApp::IsInitInProgress())
    {
        return;
    }
    if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0)
    {
        return;
    }
    if (GetGameOption(GAME_OPT_HUD) == 0)
    {
        return;
    }
    if (GetClientMouseCursorDrawFlag() == 0)
    {
        return;
    }
    if (GetPlayerObjRW() == nullptr)
    {
        return;
    }
    if (IsLetterboxVisible())
    {
        return;
    }

    m_Background2->Draw();
    DrawStaticMesh();                                   // FUN_005a06a0

    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
    {
        return;
    }
    CObject* const object = const_cast<CObject*>(player->Cobject());
    if (object == nullptr)
    {
        return;
    }
    if (!IsObjectClass(object, CObject::CLASS_SHIP))
    {
        return;
    }
    CShip* const ship = static_cast<CShip*>(object);

    // Power; divides when m_MaxPower is above 0 or NaN.
    float powerRatio = 0.0f;
    if (!(ship->GetMaxPower() <= 0.0f))
    {
        powerRatio = (float)((double)ship->GetPower() /
                                        (double)ship->GetMaxPower());
    }
    DrawBars(735.0f, 0xffa7a15e, powerRatio);

    // Shield, through the IObjInspectImpl's CBase (+0xc) object.
    CBase* const base = static_cast<CBase*>(static_cast<IObjInspectImpl*>(player));
    float shieldMax = 0.0f;
    float shieldCur = 0.0f;
    if (base != nullptr && base->Cobject() != nullptr &&
        IsObjectClass(base->Cobject(), CObject::CLASS_EQ_OBJ))
    {
        HUDSampleShieldHitPoints(static_cast<CEqObj*>(base->Cobject()), &shieldMax, &shieldCur,
                                 nullptr);
    }
    float shieldRatio = 0.0f;
    if (shieldMax > 0.0f)
    {
        double const quotient = (double)shieldCur / (double)shieldMax;
        shieldRatio = (float)quotient;
        if (quotient > 1.0)
        {
            shieldRatio = 1.0f;
        }
    }
    DrawBars(745.0f, 0xff3e3db5, shieldRatio);

    // Hull.
    if (base == nullptr)
    {
        return;
    }
    CObject* const hullObject = base->Cobject();
    if (hullObject == nullptr)
    {
        return;
    }
    if (!IsObjectClass(hullObject, CObject::CLASS_EQ_OBJ))
    {
        return;
    }
    float const hull = static_cast<CSimple*>(hullObject)->GetRelativeHealth();
    DrawBars(755.0f, 0xff782a33, hull);

    // Speed along the ship's forward axis (orientation column 2), the tradelane speed in a
    // lane, capped at 300 in cruise, then pushed away from 0 to +-1.
    float speed = 0.0f;
    bool skipPositive = false;
    if (ship->IsUsingTradelane())
    {
        speed = ship->GetTradelaneSpeed();
    }
    else
    {
        float const axisX = ship->GetOrientation().e[0][2]; // +0x10
        float const axisY = ship->GetOrientation().e[1][2]; // +0x1c
        float const axisZ = ship->GetOrientation().e[2][2]; // +0x28
        Vector const velocity = ship->GetVelocity();
        double dot = (double)axisZ * (double)velocity.z +
                     (double)axisY * (double)velocity.y;
        dot += (double)axisX * (double)velocity.x;
        speed = (float)(-dot);
        if (ship->IsCruiseActive() && speed > 300.0f)
        {
            speed = 300.0f;
            skipPositive = true;
        }
    }

    bool rounded = false;
    if (!skipPositive && speed > 1.0e-5f && speed < 1.0f)
    {
        speed = 1.0f;
        rounded = true;
    }
    if (!rounded && (double)speed < -1.0e-5 && speed > -1.0f)
    {
        speed = -1.0f;
    }
    int const speedInt = (int)speed; // ftol

    char text[32];
    if (m_LastVelocity != speedInt)
    {
        m_LastVelocity = speedInt;
        if (speedInt > 999)
        {
            m_VelocityText->SetProperty(TEXT_PROP_SET_IDS, 0x526, 0);
        }
        else
        {
            sprintf(text, "%d", speedInt);
            // Text is used as a printf format by the NumberString child (FUN_004159a0).
            m_VelocityText->SetNumberText(text);
        }
    }

    // Thrust percentage (CShip retail +0x2a0 / retail +0x2a4).
    double thrustRatio = 0.0;
    if (!(ship->GetMaxThrustPower() <= 0.0f))
    {
        thrustRatio = (double)ship->GetThrustPower() / (double)ship->GetMaxThrustPower();
    }
    int const thrust = (int)(thrustRatio * 100.0); // ftol
    if (m_LastThrust != thrust)
    {
        m_LastThrust = thrust;
        if (thrust < 25)
        {
            m_ThrustText->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&g_NNPaletteRed), 1);
        }
        else
        {
            m_ThrustText->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&g_NNPaletteCyan), 1);
        }
        sprintf(text, "%d%%%%", thrust);
        // "NN%%" prints as "NN%" through the NumberString's own printf.
        m_ThrustText->SetNumberText(text);
    }

    m_VelocityText->Draw();
    m_ThrustText->Draw();
    PostDraw();
}

// ---------------------------------------------------------------------------------------------
// Factories
// ---------------------------------------------------------------------------------------------

// Variables local to this file.
namespace
{
    // DAT_00674954; Create FUN_004d5af0.
    CHudfactory<CHUD_Core> g_HUDCoreFactory("Core");
} // namespace
