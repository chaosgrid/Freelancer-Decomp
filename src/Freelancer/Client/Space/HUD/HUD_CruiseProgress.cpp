// The cruise progress element: the cruise-engine charge caption under the crosshair.
//
// The class is declared in HUD_CruiseProgress.h.
//
// Retail: freelancer.exe, class HUD_CruiseProgress.

#include "HUD_CruiseProgress.h"

#include "Common/Archetype.h"
#include "Common/Equip.h"
#include "Common/Object.h"
#include "Common/IObjInspectImpl.h"
#include "Core/GameOptions.h"
#include "Common/Fonts/IDsStrings.h"
#include "Common/Mouse.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerBehavior.h"
#include "Space/Letterbox.h"
#include "Resources/StringIDs.h"

#include <math.h>
#include <stdint.h>
#include <wchar.h>

// Retail: 0x004d5bd0
CHUD_CruiseProgress::CHUD_CruiseProgress(INIReader& /*Reader*/)
    : m_CruiseProgressText(nullptr)
    , m_Charging(0)
{
    // Create(nullptr, nullptr) is a direct (non-virtual) call; m_Charging is written twice, as
    // in the original.
    m_ChargingCaption[0] = 0;
    m_CountdownCaption[0] = 0;
    CHUDItem::m_Name = "HUD_CruiseProgress";
    Create(nullptr, nullptr);
    CWin3D::SetName("HUD_CruiseProgress");
    Flags &= ~WIN3D_ACTIVE;
    ClassName = "HUD_CruiseProgress";
    m_Charging = 0;
}

// Retail: 0x004d5d40
CHUD_CruiseProgress::~CHUD_CruiseProgress()
{
    // Only the base destructors.
}

// Retail: 0x004d5db0
bool CHUD_CruiseProgress::Create(CWin3D* newParent, void* data)
{
    Vector const textPos = {-0.243f, -0.263f, 0.0f};
    m_CruiseProgressText = CreateTextControl("CruiseProgressText", "SubHeader", &textPos, nullptr,
                                           0.485f, 0.04f, 0.9f, 0, FONT_ALIGN_CENTER, 0, 1);

    // The label's FontString goes multi-line (and its layout is dropped) unless it already
    // is. The factory's result is not tested, as in the original.
    FontString* const text = m_CruiseProgressText->GetFontString();
    text->EnableMultiLine();

    SetOffset(0.0f, 0.0f, -1.0f);

    GetIDsStringWWithRawFallback(IDS_CRUISE_ENGINE_CHARGING_WEAPONS_OFF, m_ChargingCaption, 0x30);
    GetIDsStringWWithRawFallback(IDS_CRUISE_DISRUPTED, m_CountdownCaption, 0x30);

    return CWin3D::Create(newParent, data);
}

// Retail: 0x004d6100
void CHUD_CruiseProgress::Update()
{
    if (GetClientMouseCursorDrawFlag() != 0 && GetPlayerObjRW() != nullptr)
    {
        SetHiddenWithChildren(false);
        Flags |= WIN3D_ACTIVE;
    }
    else
    {
        SetHiddenWithChildren(true);
    }
    CWin3D::Update();
}

// Retail: 0x004d6140
void CHUD_CruiseProgress::UpdateInactive()
{
    if (GetClientMouseCursorDrawFlag() != 0 && GetPlayerObjRW() != nullptr)
    {
        SetHiddenWithChildren(false);
    }
    CWin3D::UpdateInactive();
}

// Retail: 0x004d5eb0
void CHUD_CruiseProgress::Draw()
{
    if (GetGameOption(GAME_OPT_INTERFACE_GROUP) == 0)
    {
        return;
    }
    if (GetGameOption(GAME_OPT_HUD) == 0)
    {
        return;
    }
    IObjRW* const player = GetPlayerObjRW();
    if (player == nullptr)
    {
        return;
    }
    if (GetClientMouseCursorDrawFlag() == 0)
    {
        return;
    }
    if (IsLetterboxVisible())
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
    CEqObj* const ship = static_cast<CEqObj*>(object);
    CEEngine* const engine = CEEngine::Cast(ship->GetEquipManager().FindFirst(EQUIP_TYPE_ENGINE));
    if (engine == nullptr)
    {
        return;
    }

    // No cruise -- the latch drops, nothing is drawn.
    if (!engine->IsCruiseEngaged())
    {
        m_Charging = 0;
        return;
    }

    // Leaves only on an exactly-zero charge time (a NaN one goes on).
    float const chargeTime = engine->EngineArch()->CruiseChargeTime;
    if (chargeTime == 0.0f)
    {
        return;
    }
    float const elapsed = engine->GetCruiseChargeTimeElapsed();
    // x87-precision divide, stored as a float.
    float const ratio =
        (float)((double)elapsed / (double)chargeTime);

    CNNTextControl* const text = m_CruiseProgressText;
    wchar_t line[0x3c];

    if (ratio < 0.0f)
    {
        // The countdown before the charge starts.
        m_Charging = 0;
        text->SetCachedDraw(0, 0);
        text->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&g_NNPaletteRed), 1);
        int const seconds = (int)ceil(-(double)elapsed);
        // The original's format is L"%s - %d%", and its runtime prints nothing for the lone
        // trailing '%'. The current CRT rejects an unterminated conversion through the
        // invalid-parameter handler, so the same output is produced here without that '%'.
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
    // Rounded to the nearest percent: x100, +0.5, truncated.
    int const percent = (int)((double)ratio * 100.0 + 0.5);
    swprintf(line, 0x3c, L"%s - %d%%", m_ChargingCaption, percent);
    text->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(line), 0);
    text->Draw();
}

// Variables local to this file.
namespace
{
    CHudfactory<CHUD_CruiseProgress> g_HUDCruiseProgressFactory("CruiseProgress");
} // namespace
