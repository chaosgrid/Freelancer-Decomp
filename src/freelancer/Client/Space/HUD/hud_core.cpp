// The gauge window (HUD_Core): the power / shield / hull chip bars and the speed and thrust
// read-outs under the crosshair, and the shield hit point helper other HUD elements share.
//
// The class is declared in hud_core.h; the player-status panel (HUD_Status) is in hud_status.cpp.
//
// Retail: freelancer.exe, Client\Space\HUD_Core.cpp.

#include "Space/HUD/hud_core.h"

#include "Core/player_state.h"
#include "Space/client_gameobj.h"
#include "Space/client_objdb.h"
#include "common_archetype.h"
#include "common_cequip.h"
#include "common_csys.h"
#include "common_misc.h"
#include "common_cobject.h"
#include "common_id.h"
#include "common_iface.h"
#include "dacom.h"
#include "DALib.h"
#include "Core/game_options.h"
#include "Core/globals.h"
#include "Core/widescreen.h"   // port-only (FREELANCER_WIDESCREEN_SUPPORT)
#include "Interface/event_handler.h"
#include "Space/HUD/hud_targetable_objects.h"
#include "Space/HUD/hud_weapon_groups.h"
#include "Common/Fonts/ids_strings.h"
#include "Network/login_mgr.h"
#include "Interface/keymap.h"
#include "Interface/ui_sounds.h"
#include "NeuroNet/Controls/nn_button_control.h"
#include "NeuroNet/Economy/nn_inventory.h"
#include "NeuroNet/Controls/nn_tooltip.h"
#include "Common/mouse.h"
#include "NeuroNet/nn_modal.h"
#include "NeuroNet/Controls/nn_static_control.h"
#include "NeuroNet/Controls/nn_text_control.h"     // NnTextControl::SetNumberText (FUN_0058a580)
#include "NeuroNet/Controls/nn_text_scratch.h"     // G_NnTextScratchA/B (DAT_0066dc60 / DAT_0066fc60), DAT_006119f8
#include "NeuroNet/Controls/nn_ui_pulse.h"
#include "Space/player_behavior.h"
#include "Space/player_spawn.h"
#include "render/IRenderPipeline.h"
#include "Common/Graphics/screen_quad_state.h"
#include "Interface/ship_view_control.h"
#include "Space/Cameras/space_camera.h"
#include "Space/space_letterbox.h"
#include "Interface/UIPage/ui_scroll.h"
#include "Interface/win3d.h"
#include "x86math.h"
#include "string_ids.h"

#include <math.h>
#include <cstdio>
#include <cstring>
#include <new>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include "Space/HUD/hud_status_internal.h"


// ---------------------------------------------------------------------------------------------
// Shield sampler
// ---------------------------------------------------------------------------------------------

namespace
{
    // DAT_00674950 (static initializer LAB_004d4b30); FUN_004d4b50 is its only reader.
    unsigned const G_ShieldlessShipId = CreateID("Ku07_02");
}

void HudSampleShieldHitPoints(CEqObj* Object, float* OutMax, float* OutCur, bool* OutAnyActive)
{
    // FUN_004d4b50.
    *OutMax = 0.0f;
    *OutCur = 0.0f;
    if (Object->Id == G_ShieldlessShipId)
    {
        return;
    }

    CEquipTraverser Walk(EquipTypeShield); // 0x100
    CEquip* Item = Object->EquipManager.Traverse(Walk);
    while (Item != nullptr)
    {
        CEShield* const Shield = CEShield::cast(Item);
        if (Shield != nullptr)
        {
            // Cap stays on the FPU; the floor goes through ftol and is stored back as a float.
            // The product of two floats is exact in a double.
            float const Cap = Shield->GetMaxHitPoints();
            int const FloorInt = static_cast<int>(static_cast<double>(Shield->OfflineThreshold) *
                                                  static_cast<double>(Cap));
            float const Floor = static_cast<float>(FloorInt);

            // A difference that is >= 0 or unordered is kept; anything below 0 becomes 0.
            double Spare = static_cast<double>(Cap) - static_cast<double>(Floor);
            if (Spare < 0.0)
            {
                Spare = 0.0;
            }
            *OutMax = static_cast<float>(Spare + static_cast<double>(*OutMax));

            if (Shield->IsActive() && OutAnyActive != nullptr)
            {
                *OutAnyActive = true;
            }

            if (Shield->IsFunctioning())
            {
                double Left = static_cast<double>(Shield->GetHitPoints()) -
                              static_cast<double>(Floor);
                if (Left < 0.0)
                {
                    Left = 0.0;
                }
                *OutCur = static_cast<float>(Left + static_cast<double>(*OutCur));
            }
        }
        Item = Object->EquipManager.Traverse(Walk);
    }
}

// ---------------------------------------------------------------------------------------------
// Panel singletons
// ---------------------------------------------------------------------------------------------

HudTarget* G_HudTargetPanel = nullptr;

// ---------------------------------------------------------------------------------------------
// HUD_Core
// ---------------------------------------------------------------------------------------------

namespace
{
    // FUN_004d5410 constants (.rdata).
    double const kHalfThicknessPerLine = 0.005208333333333333; // 005d7e68 (1/192)
    double const kSegmentWidthA = 0.08544921875;               // 005d7e60
    double const kSegmentWidthB = 0.125;                        // 005d7e58
    double const kFirstChipScale = 0.8;                         // 005d7e50
    double const kHalf = 0.5;                                   // 005c75e8
    double const kDesignLineToScreen = 0.0013020833333333333;   // 005d7e38 (1/768)

    // DAT_00674980 -- the screen-quad list key FUN_004d5410 flushes; its static initializer
    // LAB_004d4af0 sets it to -1 and nothing else writes it. -1 equals FUN_00403ea0's "current
    // list" key DAT_0061648c, so the flush takes the container of the current material key, the
    // one the chips were just queued on.
    unsigned long G_HudCoreListKey = 0xffffffffu;
}

HUD_Core::HUD_Core(INI_Reader& /*Reader*/)
    : HealthBar(nullptr)
    , ShieldBar(nullptr)
    , PowerBar(nullptr)
    , VelocityText(nullptr)
    , ThrustText(nullptr)
    , LastVelocity(0)
    , LastThrust(0)
    , Background2(nullptr)
{
    // FUN_004d4db0. Create(0, 0) is a direct (non-virtual) call. Retail does not write the six
    // child pointers in the ctor; Create fills them before anything reads them.
    HUDItem::Name = "Core";
    HUD_Core::Create(nullptr, nullptr);
    Win3D::SetName("HUD_Core");
    ClassName = "HUD_Core";
    LastVelocity = -999;
    LastThrust = -1;
}

HUD_Core::~HUD_Core()
{
    // FUN_004d4f20: only the base destructors.
}

bool HUD_Core::Create(Win3D* NewParent, void* Data)
{
    // FUN_004d4fa0 (this = the WinControl face).
    SetMesh("Interface\\hud\\HUD_guagewindow.cmp", 0);

    Vector const Zero = {0.0f, 0.0f, 0.0f};

    Vector const BackgroundPos = {0.005f, -0.365f, -1.0f};
    Background2 = CreateStaticControl("Background2", "Interface\\hud\\HUD_numberboxes.cmp",
                                      &BackgroundPos, nullptr, &Zero, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0,
                                      &Zero);

    Vector const BarHalf = {0.085f, 0.0055f, 0.0f};

    Vector const HealthPos = {0.005f, -0.376f, -1.0f};
    HealthBar = CreateStaticControl("HealthBar", "Interface\\hud\\HUD_hullgauge.3db", &HealthPos,
                                    nullptr, &BarHalf, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, &Zero);
    HealthBar->SetProperty(kWinPropToolTip, 0x470, 0);

    Vector const ShieldPos = {0.005f, -0.366f, -1.0f};
    ShieldBar = CreateStaticControl("ShieldBar", "Interface\\hud\\HUD_shieldgauge.3db", &ShieldPos,
                                    nullptr, &BarHalf, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, &Zero);
    ShieldBar->SetProperty(kWinPropToolTip, 0x471, 0);

    Vector const PowerPos = {0.005f, -0.355f, -1.0f};
    PowerBar = CreateStaticControl("PowerBar", "Interface\\hud\\HUD_energygauge.3db", &PowerPos,
                                   nullptr, &BarHalf, 0, 0, 0, 1, 0, 0, 1, 0, 0, 0, &Zero);
    PowerBar->SetProperty(kWinPropToolTip, 0x3f2, 0);

    Vector const VelocityPos = {0.108f, 0.008f, 0.0f};
    VelocityText = CreateTextControl("VelocityText", "Normal", &VelocityPos, nullptr, 0.056f, 0.03f,
                                     1.0f, 0, 1, 0, 1);

    Vector const ThrustPos = {-0.16f, 0.008f, 0.0f};
    ThrustText = CreateTextControl("ThrustText", "Normal", &ThrustPos, nullptr, 0.056f, 0.03f, 1.0f,
                                   0, 1, 0, 1);

    HalfExtents.x = 0.1f;
    HalfExtents.y = 0.02f;
    HalfExtents.z = 0.0f;
    HitOffset.x = 0.005f;
    HitOffset.y = 0.0f;
    HitOffset.z = 0.0f;

    RegisterEvent(USER_MINIMIZE_HUD);

    SetOffset(0.005f, -0.365f, -1.0f);
    SetPosition(&Position);
    return Win3D::Create(NewParent, Data);
}

bool HUD_Core::OnEvent(unsigned MsgId)
{
    // LAB_004d5370.
    if (HudIsMousePickBlocked())
    {
        return false;
    }
    if (MsgId != USER_MINIMIZE_HUD)
    {
        return false;
    }

    HUD_Status* const Status = G_HudStatus;
    HudTargetBase* Target = G_HudTargetPanel;
    unsigned char const bStatusOpen = Status->bExpanded;
    if (bStatusOpen == 0 && Target->bExpanded == 0)
    {
        // Both closed -- both open, the target panel re-read from DAT_00674b04.
        static_cast<EventHandler*>(Status)->OnEvent(USER_MINIMIZE_HUD);
        static_cast<EventHandler*>(G_HudTargetPanel)->OnEvent(USER_MINIMIZE_HUD);
        NnMainButtonOnModalOpen();
        return true;
    }

    // Close whichever is open (the target flag read after the status panel has handled the
    // command, from a fresh DAT_00674b04 when the status panel was open).
    if (bStatusOpen != 0)
    {
        static_cast<EventHandler*>(Status)->OnEvent(USER_MINIMIZE_HUD);
        Target = G_HudTargetPanel;
    }
    if (Target->bExpanded != 0)
    {
        static_cast<EventHandler*>(Target)->OnEvent(USER_MINIMIZE_HUD);
    }
    NnMainButtonOnModalOpen();
    return true;
}

void HUD_Core::DrawBars(float DesignY, unsigned long Color, float Ratio)
{
    // FUN_004d5410. The surface size is read as signed.
    int const SurfaceWidth = static_cast<int>(G_RenderSurfaceWidth);
    int const SurfaceHeight = static_cast<int>(G_RenderSurfaceHeight);

    float const HalfThickness =
        static_cast<float>(static_cast<double>(SurfaceHeight) * kHalfThicknessPerLine);
#ifdef FREELANCER_WIDESCREEN_SUPPORT
    // Port-only Hor+: the bars keep their 4:3 size (height-scaled) and stay centred on the
    // full surface below.
    int const SegmentWidth = static_cast<int>(WidescreenEquivalentSurfaceWidth() * kSegmentWidthA *
                                              kSegmentWidthB); // ftol
#else
    int const SegmentWidth = static_cast<int>(static_cast<double>(SurfaceWidth) * kSegmentWidthA *
                                              kSegmentWidthB); // ftol
#endif
    int const SpanInt = SegmentWidth << 4;
    double const SegmentWidthD = static_cast<double>(SegmentWidth);
    float const FirstChip = static_cast<float>(SegmentWidthD * kFirstChipScale);
    float const Span = static_cast<float>(SpanInt);
    float const HalfSpan = static_cast<float>(static_cast<double>(SpanInt) * kHalf);

    // DAT_006101d8 is the constant {no texture, UV 0,0,1,1} descriptor (never written).
    ScreenQuadSetMaterialKey(DACOM_CRC::GetCRC32("core_bars"));
    ScreenQuadBeginBatchFrame(G_ScreenQuadDefaultFrame, 0, false);

    float Left = static_cast<float>(
        (static_cast<double>(SurfaceWidth / 2) - static_cast<double>(HalfSpan)) +
        SegmentWidthD * kHalf);
    float const Y0 = static_cast<float>(static_cast<double>(DesignY) * kDesignLineToScreen *
                                        static_cast<double>(SurfaceHeight));
    float Right = static_cast<float>(static_cast<double>(Left) + static_cast<double>(FirstChip));
    float const Y1 = static_cast<float>(static_cast<double>(HalfThickness) * 2.0 +
                                        static_cast<double>(Y0));
    float const FillEnd = static_cast<float>(
        static_cast<double>(Span) * static_cast<double>(Ratio) + static_cast<double>(Left));

    if (Right > FillEnd)
    {
        Right = FillEnd;
    }

    // One record per chip, appended inline into the node FUN_00402e30 returned (growth to
    // count + 1 + 0x20 past the capacity), with no test of its extents: {old left, Y0, right,
    // Y1, 1.0f, 1.0f, 0, 0, 1, 1, the colour dword}.
    float const Step = static_cast<float>(SegmentWidth);
    int Chip = 0;
    do
    {
        float const ChipLeft = Left;
        double const NextLeft = static_cast<double>(Step) + static_cast<double>(Left);
        Left = static_cast<float>(NextLeft);
        FScreenQuadRecord Record;
        Record.X0 = ChipLeft;
        Record.Y0 = Y0;
        Record.X1 = Right;
        Record.Y1 = Y1;
        Record.DepthA = 1.0f;
        Record.DepthB = 1.0f;
        std::memcpy(&Record.U0, &G_ScreenQuadDefaultFrame[1], sizeof(float));
        std::memcpy(&Record.V0, &G_ScreenQuadDefaultFrame[2], sizeof(float));
        std::memcpy(&Record.U1, &G_ScreenQuadDefaultFrame[3], sizeof(float));
        std::memcpy(&Record.V1, &G_ScreenQuadDefaultFrame[4], sizeof(float));
        Record.ColorBits = Color;
        ScreenQuadAppendRecord(Record);
        // Only a strictly greater (ordered) next left edge ends the row.
        if (NextLeft > static_cast<double>(FillEnd))
        {
            break;
        }
        double const NextRight = static_cast<double>(Step) + static_cast<double>(Right);
        Right = static_cast<float>(NextRight);
        if (NextRight > static_cast<double>(FillEnd))
        {
            Right = FillEnd;
        }
        ++Chip;
    } while (Chip < 0x10);

    // ZFUNC saved, forced to 8 around the flush and put back, whatever GetRenderState returned.
    // (Retail reads the saved value even when the call fails; the port starts it at 0 instead of
    // stack garbage.)
    IRenderPipeline* const Pipe = DALib::Pipeline;
    int Saved = 0;
    Pipe->GetRenderState(D3DRS_ZFUNC, &Saved);
    Pipe->SetRenderState(D3DRS_ZFUNC, D3DCMP_ALWAYS);
    ScreenQuadFlush(Pipe, G_HudCoreListKey); // FUN_00403ea0(Pipe, DAT_00674980)
    Pipe->SetRenderState(D3DRS_ZFUNC, Saved);
}

void HUD_Core::Draw()
{
    // LAB_004d56d0 (this = the WinControl face).
    if (IsSpaceInitInProgress())
    {
        return;
    }
    if (GetGameOption(kGameOptInterfaceGroup) == 0)
    {
        return;
    }
    if (GetGameOption(kGameOptHud) == 0)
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

    Background2->Draw();
    DrawStaticMesh();                                   // FUN_005a06a0

    IObjRW* const Player = GetPlayerObjRW();
    if (Player == nullptr)
    {
        return;
    }
    CObject* const Object = const_cast<CObject*>(Player->cobject());
    if (Object == nullptr)
    {
        return;
    }
    if ((static_cast<unsigned>(Object->ObjectClass) & CObject::ClassShip) != CObject::ClassShip)
    {
        return;
    }
    CShip* const Ship = static_cast<CShip*>(Object);

    // Power; divides when MaxPower is above 0 or NaN.
    float PowerRatio = 0.0f;
    if (!(Ship->MaxPower <= 0.0f))
    {
        PowerRatio = static_cast<float>(static_cast<double>(Ship->Power) /
                                        static_cast<double>(Ship->MaxPower));
    }
    DrawBars(735.0f, 0xffa7a15eu, PowerRatio);

    // Shield, through the IObjInspectImpl's CBase (+0xc) object.
    CBase* const Base = static_cast<CBase*>(static_cast<IObjInspectImpl*>(Player));
    float ShieldMax = 0.0f;
    float ShieldCur = 0.0f;
    if (Base != nullptr && Base->Object != nullptr &&
        (static_cast<unsigned>(Base->Object->ObjectClass) & CObject::ClassEqObj) == CObject::ClassEqObj)
    {
        HudSampleShieldHitPoints(static_cast<CEqObj*>(Base->Object), &ShieldMax, &ShieldCur,
                                 nullptr);
    }
    float ShieldRatio = 0.0f;
    if (ShieldMax > 0.0f)
    {
        double const Quotient = static_cast<double>(ShieldCur) / static_cast<double>(ShieldMax);
        ShieldRatio = static_cast<float>(Quotient);
        if (Quotient > 1.0)
        {
            ShieldRatio = 1.0f;
        }
    }
    DrawBars(745.0f, 0xff3e3db5u, ShieldRatio);

    // Hull.
    if (Base == nullptr)
    {
        return;
    }
    CObject* const HullObject = Base->Object;
    if (HullObject == nullptr)
    {
        return;
    }
    if ((static_cast<unsigned>(HullObject->ObjectClass) & CObject::ClassEqObj) != CObject::ClassEqObj)
    {
        return;
    }
    float const Hull = static_cast<CSimple*>(HullObject)->get_relative_health();
    DrawBars(755.0f, 0xff782a33u, Hull);

    // Speed along the ship's forward axis (orientation column 2), the tradelane speed in a
    // lane, capped at 300 in cruise, then pushed away from 0 to +-1.
    float Speed = 0.0f;
    bool bSkipPositive = false;
    if (Ship->is_using_tradelane())
    {
        Speed = Ship->get_tradelane_speed();
    }
    else
    {
        float const AxisX = Ship->Orientation.E[0][2]; // +0x10
        float const AxisY = Ship->Orientation.E[1][2]; // +0x1c
        float const AxisZ = Ship->Orientation.E[2][2]; // +0x28
        Vector const Velocity = Ship->get_velocity();
        double Dot = static_cast<double>(AxisZ) * static_cast<double>(Velocity.z) +
                     static_cast<double>(AxisY) * static_cast<double>(Velocity.y);
        Dot += static_cast<double>(AxisX) * static_cast<double>(Velocity.x);
        Speed = static_cast<float>(-Dot);
        if (Ship->is_cruise_active() && Speed > 300.0f)
        {
            Speed = 300.0f;
            bSkipPositive = true;
        }
    }

    bool bRounded = false;
    if (!bSkipPositive && Speed > 1.0e-5f && Speed < 1.0f)
    {
        Speed = 1.0f;
        bRounded = true;
    }
    if (!bRounded && static_cast<double>(Speed) < -1.0e-5 && Speed > -1.0f)
    {
        Speed = -1.0f;
    }
    int const SpeedInt = static_cast<int>(Speed); // ftol

    char Text[32];
    if (LastVelocity != SpeedInt)
    {
        LastVelocity = SpeedInt;
        if (SpeedInt > 999)
        {
            VelocityText->SetProperty(kTextPropSetIds, 0x526, 0);
        }
        else
        {
            sprintf(Text, "%d", SpeedInt);
            // Text is used as a printf format by the NumberString child (FUN_004159a0).
            VelocityText->SetNumberText(Text);
        }
    }

    // Thrust percentage (CShip +0x2a0 / +0x2a4).
    double ThrustRatio = 0.0;
    if (!(Ship->MaxThrustPower <= 0.0f))
    {
        ThrustRatio = (double)Ship->ThrustPower / (double)Ship->MaxThrustPower;
    }
    int const Thrust = static_cast<int>(ThrustRatio * 100.0); // ftol
    if (LastThrust != Thrust)
    {
        LastThrust = Thrust;
        if (Thrust < 25)
        {
            ThrustText->SetProperty(kWinPropColour, reinterpret_cast<uintptr_t>(&G_NnPaletteRed), 1);
        }
        else
        {
            ThrustText->SetProperty(kWinPropColour, reinterpret_cast<uintptr_t>(&G_NnPaletteCyan), 1);
        }
        sprintf(Text, "%d%%%%", Thrust);
        // "NN%%" prints as "NN%" through the NumberString's own printf.
        ThrustText->SetNumberText(Text);
    }

    VelocityText->Draw();
    ThrustText->Draw();
    PostDraw();
}

// ---------------------------------------------------------------------------------------------
// Factories
// ---------------------------------------------------------------------------------------------

namespace
{
    // DAT_00674954; Create FUN_004d5af0.
    HUDFACTORY<HUD_Core> G_HudCoreFactory("Core");
}
