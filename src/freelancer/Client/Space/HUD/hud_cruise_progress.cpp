// The cruise progress element: the cruise-engine charge caption under the crosshair.
//
// The class is declared in hud_cruise_progress.h.
//
// Retail: freelancer.exe, class HUD_CruiseProgress.

#include "Space/HUD/hud_cruise_progress.h"

#include "common_archetype.h"
#include "common_cequip.h"
#include "common_cobject.h"
#include "common_iface.h"
#include "Core/game_options.h"
#include "Common/Fonts/ids_strings.h"
#include "Common/mouse.h"
#include "NeuroNet/Controls/nn_text_control.h"
#include "NeuroNet/Controls/nn_ui_pulse.h"
#include "Space/player_behavior.h"
#include "Space/space_letterbox.h"
#include "string_ids.h"

#include <math.h>
#include <stdint.h>
#include <wchar.h>

static_assert(sizeof(CHUD_CruiseProgress) == 0x42c, "retail CHUD_CruiseProgress is 0x42c bytes");

CHUD_CruiseProgress::CHUD_CruiseProgress(INIReader& /*Reader*/)
    : m_CruiseProgressText(nullptr)
    , m_Charging(0)
{
    // FUN_004d5bd0. Create(0, 0) is a direct (non-virtual) call; m_Charging is written twice,
    // as in retail.
    m_ChargingCaption[0] = 0;
    m_CountdownCaption[0] = 0;
    CHUDItem::m_Name = "HUD_CruiseProgress";
    CHUD_CruiseProgress::Create(nullptr, nullptr);
    CWin3D::SetName("HUD_CruiseProgress");
    m_Flags = (unsigned char)(m_Flags & ~WIN3D_ACTIVE);
    m_ClassName = "HUD_CruiseProgress";
    m_Charging = 0;
}

CHUD_CruiseProgress::~CHUD_CruiseProgress()
{
    // FUN_004d5d40: only the base destructors.
}

bool CHUD_CruiseProgress::Create(CWin3D* newParent, void* data)
{
    // FUN_004d5db0 (this = the WinControl face).
    Vector const textPos = {-0.243f, -0.263f, 0.0f}; // 0xbe78d4fe, 0xbe86a7f0, 0
    m_CruiseProgressText = CreateTextControl("CruiseProgressText", "SubHeader", &textPos, nullptr,
                                           0.485f, 0.04f, 0.9f, 0, 1, 0, 1);

    // The label's Font::String goes multi-line (and its layout is dropped) unless it already
    // is. The factory's result is not tested, as in retail.
    FontString* const text = m_CruiseProgressText->GetFontString();
    if (text->m_MultiLine != 1)
    {
        text->m_MultiLine = 1;   // +0x30
        text->m_LayoutGen = 0;    // +0x28
    }

    SetOffset(0.0f, 0.0f, -1.0f);

    GetIDsStringWWithRawFallback(IDS_CRUISE_ENGINE_CHARGING_WEAPONS_OFF, m_ChargingCaption, 0x30);
    GetIDsStringWWithRawFallback(IDS_CRUISE_DISRUPTED, m_CountdownCaption, 0x30);

    return CWin3D::Create(newParent, data);
}

void CHUD_CruiseProgress::Update()
{
    // FUN_004d6100 (this = the WinControl face).
    if (GetClientMouseCursorDrawFlag() != 0 && GetPlayerObjRW() != nullptr)
    {
        SetHiddenWithChildren(false);
        m_Flags = (unsigned char)(m_Flags | WIN3D_ACTIVE);
    }
    else
    {
        SetHiddenWithChildren(true);
    }
    CWin3D::Update();
}

void CHUD_CruiseProgress::UpdateInactive()
{
    // FUN_004d6140 (this = the WinControl face).
    if (GetClientMouseCursorDrawFlag() != 0 && GetPlayerObjRW() != nullptr)
    {
        SetHiddenWithChildren(false);
    }
    CWin3D::UpdateInactive();
}

void CHUD_CruiseProgress::Draw()
{
    // LAB_004d5eb0 (this = the WinControl face).
    if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0)     // FUN_005792b0(6)
    {
        return;
    }
    if (GetGameOption(GAME_OPT_HUD) == 0)                // FUN_005792b0(0xa)
    {
        return;
    }
    IObjRW* const player = GetPlayerObjRW(); // FUN_0054baf0
    if (player == nullptr)
    {
        return;
    }
    if (GetClientMouseCursorDrawFlag() == 0)            // FUN_0041dd90
    {
        return;
    }
    if (IsLetterboxVisible())                           // FUN_0041a3e0
    {
        return;
    }
    CObject* const object = const_cast<CObject*>(player->Cobject()); // slot +0x150
    if (object == nullptr)
    {
        return;
    }
    if (!IsObjectClass(object, CObject::CLASS_SHIP))
    {
        return;
    }
    CEqObj* const ship = static_cast<CEqObj*>(object);
    CEEngine* const engine = CEEngine::Cast(ship->m_EquipManager.FindFirst(EQUIP_TYPE_ENGINE)); // +0xe4
    if (engine == nullptr)
    {
        return;
    }

    // No cruise -- the latch drops, nothing is drawn.
    if (engine->m_CruiseActive == 0)
    {
        m_Charging = 0;
        return;
    }

    // Leaves only on an exactly-zero charge time (a NaN one goes on).
    float const chargeTime = engine->EngineArch()->m_CruiseChargeTime;   // Engine +0x80
    if (chargeTime == 0.0f)
    {
        return;
    }
    float const elapsed = engine->m_CruiseChargeTimeElapsed;              // CEEngine +0x50
    // x87-precision divide, stored as a float.
    float const ratio =
        (float)((double)elapsed / (double)chargeTime);

    CNNTextControl* const text = m_CruiseProgressText;
    wchar_t line[0x3c];

    if (ratio < 0.0f)
    {
        // The countdown before the charge starts.
        m_Charging = 0;
        text->SetCachedDraw(0, 0);                                      // FUN_0058ad70
        text->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&g_NNPaletteRed), 1);
        int const seconds = (int)ceil(-(double)elapsed); // ftol
        // Retail's format is u"%s - %d%" (0x005d7fdc). VC6 msvcrt's _woutput leaves its format
        // loop at the terminator right after the lone trailing '%' and prints nothing for it;
        // the current CRT rejects an unterminated conversion through the invalid-parameter
        // handler instead, so the same output is produced here without that '%'.
        swprintf(line, 0x3c, L"%s - %d", m_CountdownCaption, seconds);
        text->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(line), 0);
        text->Draw();
        return;
    }

    // 1.0 or more (or NaN) draws nothing.
    if (!(ratio < 1.0f))
        return;

    // The charge percentage.
    text->SetCachedDraw(1, (unsigned char)(m_Charging == 0));
    m_Charging = 1;
    text->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&g_NNPaletteCyan), 1);
    // 100.0f (0x005ca230), 0.5 (double 0x005c75e8), ftol.
    int const percent = (int)((double)ratio * 100.0 + 0.5);
    swprintf(line, 0x3c, L"%s - %d%%", m_ChargingCaption, percent);   // u"%s - %d%%" 0x005d7fc8
    text->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(line), 0);
    text->Draw();
}

namespace
{
    // DAT_00674998; see the header for the factory's retail functions.
    CHudfactory<CHUD_CruiseProgress> g_HUDCruiseProgressFactory("CruiseProgress");
}
