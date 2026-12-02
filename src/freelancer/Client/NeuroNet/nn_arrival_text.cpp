// The arrival caption window (CNNArrivalText): the "<BASE>, <SYSTEM>" or "<SYSTEM> <region>" text
// that types itself out on arrival, its factory and the entry points that show, hurry or destroy
// it.
//
// The class is declared in nn_arrival_text.h; the NeuroNet system glue is in nn_modal.cpp.
//
// Retail: freelancer.exe, class NN_ArrivalText.

#include "NeuroNet/nn_arrival_text.h"
#include "NeuroNet/nn_modal.h"

#include "Core/player_state.h" // GetPlayerBaseIDRetail (DAT_00673358), GetPlayerStarSystemIDRetail
#include "NeuroNet/Economy/client_base_market.h" // GetClientCurrentLocationBaseData (FUN_0043b630)
#include "Core/globals.h"       // SetClientServerTickPause (FUN_0042d6f0), GetClientFrameTimeCapped
#include "Space/HUD/hud_comm.h"      // HUDCommIsWindowOpen (FUN_004cc8d0)
#include "Common/Fonts/ids_strings.h"   // GetIDsStringWWithRawFallback (FUN_004347e0)
#include "Common/mouse.h" // Get/SetClientMouseCursorDrawFlag (FUN_0041dd90 / FUN_0041dda0)
#include "GameFlow/location_controller.h" // GetClientCurrentBaseStridName (FUN_0043bbe0)
#include "NeuroNet/Economy/infocard_map.h"  // InfocardMapCreate / InfocardMapDestroy (FUN_00458790 / FUN_00458860)
#include "NeuroNet/Missions/knowledge_map.h" // KnowledgeMapCreate / KnowledgeMapDestroy (FUN_00459830 / FUN_00459900)
#include "Interface/cargo_bar_control.h"
#include "Common/Fonts/font_string.h"   // FontString::Construct (FUN_004144b0)
#include "NeuroNet/Controls/nn_rollover.h"   // NNRolloverShowHoverGlobal (FUN_004b62d0)
#include "Interface/tooltip_hover.h" // ToolTipHoverInfo, ToolTipHoverInfo::Reset (FUN_004963a0)
#include "GameFlow/nav_bar.h"       // NavBarHasServiceWindow (FUN_00442720)
#include "NeuroNet/Economy/nn_inventory.h"  // IsPlayerDockedRetail (FUN_004c4810)
#include "NeuroNet/nn_main_button.h"
#include "NeuroNet/nn_messaging.h"  // NNVoiceInit (FUN_00489de0)
#include "NeuroNet/Economy/nn_trade.h"      // g_NNTrade (DAT_006724b4)
#include "NeuroNet/Missions/nn_story_star.h" // g_MissionObjectiveWindow (DAT_00672400), StoryStarReset
#include "NeuroNet/Controls/nn_text_control.h"
#include "NeuroNet/Controls/nn_text_scratch.h" // g_NNTextScratchA/B, g_NNTextScratchCapacity
#include "NeuroNet/Controls/nn_ui_pulse.h"   // g_NNPalettePaleGreen (DAT_00679b90)
#include "Space/player_behavior.h" // OnMouseFlightRawMessage (FUN_004c80f0)
#include "GameFlow/room_control.h"  // CRoomRuntime, GetRoomRuntimeRoomID (runtime +0x38)
#include "Space/space_letterbox.h" // IsLetterboxVisible (FUN_0041a3e0)
#include "Interface/win3d.h"         // Win3DDeleteTree (FUN_0043d2a0)
#include "Interface/win_factory.h"   // WinFactoryCreate (FUN_0059db20)

#include "common_goods.h"  // BaseData::get_base_id
#include "common_id.h"     // CreateID, MakeLocationID
#include "common_universe.h"
#include "string_ids.h"

#include <stdio.h>
#include <wchar.h>
#include <windows.h>

CNNArrivalText* g_NNArrivalText = nullptr; // DAT_0066d398

// Retail DAT_0066d35c -- WINFACTORY<NN_ArrivalText> static (LAB_0045ab60 -> FUN_0045b4c0; Create
// FUN_0045b530; atexit LAB_0045ab80 -> FUN_00579380).
CWinfactory<CNNArrivalText> g_NNArrivalTextFactory("NN_ArrivalText");

namespace
{
    // Port-only helper for the head every cdecl entry point spells out (0x0045b2d0, 0x0045b310,
    // 0x0045b340, 0x0045b430, 0x0045b490): create the window when DAT_0066d398 is null, then
    // re-read the pointer.
    CNNArrivalText* EnsureNNArrivalText()
    {
        if (g_NNArrivalText == nullptr)
            WinFactoryCreate("NN_ArrivalText", "NN_ArrivalText", nullptr, nullptr);
        return g_NNArrivalText;
    }

    // The strid_name of the player's system, or 0 (inlined at 0x0045aebd, 0x0045b004 and
    // 0x0045b1d4).
    int PlayerSystemStridName()
    {
        Universe::ISystem const* const system =
            Universe::GetSystem(GetPlayerStarSystemIDRetail());
        if (system == nullptr)
            return 0;
        return system->GetStridName();
    }

    // .rdata 0x005ce928: the typing time per character ShowBaseArrival reserves.
    constexpr float ARRIVAL_SECONDS_PER_CHAR = 0.06f;
    // Deviation: each Show* reads its format (ids 0x55c / 0x55d / 0x55e) with a count of 0x80
    // into a stack buffer of 0x80 BYTES (0x40 wchars), a retail overrun for a format of 64
    // characters or more. The port's buffer holds the 0x80 wchars the count allows.
    constexpr int ARRIVAL_FORMAT_CHARS = 0x80;
}

CNNArrivalText::CNNArrivalText()
{
    // Inlined in FUN_0045b530 (0x0045b569).
    g_NNArrivalText = this;
    m_WaitForLetterbox = 0;
}

CNNArrivalText::~CNNArrivalText()
{
    // FUN_0045abb0.
    g_NNArrivalText = nullptr;
}

bool CNNArrivalText::Create(CWin3D* newParent, void* data)
{
    // FUN_0045abd0 (RET 8).
    (void)newParent;

    // (-0.45f, 0.24f, 0), 0.95f x 0.06f, 1.4f.
    Vector const captionPosition = {NNFloatBits(0xbee66666), NNFloatBits(0x3e75c28f), 0.0f};
    m_Caption = CreateTextControl(
        "ArrivalText", "PageHeader", &captionPosition, nullptr, NNFloatBits(0x3f733333),
        NNFloatBits(0x3d75c28f), NNFloatBits(0x3fb33333), 0, 0, 0, 1);

    // The colour override; no null test on the control.
    m_Caption->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&g_NNPalettePaleGreen), 1);
    m_Caption->m_Flags = (unsigned char)(m_Caption->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));

    SetOffset(0.0f, 0.0f, -1.0f);
    SetPosition(&m_Position);

    m_HoldTime = 2.0f;
    m_Delay = 4.0f;

    // FUN_004b5060 with the window's current parent (+0x04), not NewParent.
    return CWin3D::Create(GetParent(), data);
}

void CNNArrivalText::DestroySelf()
{
    Win3DDeleteTree(this); // FUN_0043d2a0, inlined in retail
}

void CNNArrivalText::Update()
{
    // LAB_0045acc0.
    if (NNMainButtonHasActivePanel())
    {
        DestroySelf();
        return;
    }

    // Waiting for the letterbox: while it is up the caption stays hidden and nothing else runs;
    // once it is down a delay at or below zero (NaN does not) shows it.
    if (m_WaitForLetterbox != 0)
    {
        if (IsLetterboxVisible())
        {
            m_Caption->m_Flags = (unsigned char)(m_Caption->m_Flags & ~(WIN3D_ACTIVE | WIN3D_VISIBLE));
            return;
        }
        if (m_Delay <= 0.0f)
            m_Caption->m_Flags = (unsigned char)(m_Caption->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
    }

    // The visible bit is sampled here. A caption showing with its delay spent goes away as soon
    // as the mission-objective banner (DAT_00672400) or HUD_Comm's window is up.
    bool const wasVisible = ((m_Caption->m_Flags >> 1) & 1) != 0;
    if (m_Delay <= 0.0f && wasVisible)
    {
        if (g_MissionObjectiveWindow != nullptr || HUDCommIsWindowOpen())
        {
            DestroySelf();
            return;
        }
    }

    CWin3D::Update();

    if ((m_Caption->m_Flags & WIN3D_VISIBLE) == 0)
    {
        // Hidden: unless one of those windows is up, the delay runs down (in double, stored as
        // float) and a negative delay shows the caption.
        if (g_MissionObjectiveWindow == nullptr && !HUDCommIsWindowOpen())
        {
            m_Delay = (float)((double)m_Delay - GetClientFrameTimeCapped());
            if (m_Delay < 0.0f)
                m_Caption->m_Flags = (unsigned char)(m_Caption->m_Flags | WIN3D_ACTIVE | WIN3D_VISIBLE);
        }
    }
    else if (m_Caption->m_Typewriter == 0)
    {
        // Showing and fully typed (+0x362 clear): the hold time runs down the same way.
        m_HoldTime = (float)((double)m_HoldTime - GetClientFrameTimeCapped());
        if (m_HoldTime < 0.0f)
        {
            DestroySelf();
            return;
        }
    }

    // A caption that became visible this frame starts typing (60 ms per character).
    if (!wasVisible && (m_Caption->m_Flags & WIN3D_VISIBLE) != 0)
        m_Caption->SetProperty(TEXT_PROP_TYPEWRITER, 1, 0x3c);
}

void CNNArrivalText::ShowBaseArrival(float arrivalTime)
{
    // FUN_0045ae90 (RET 4).
    if (!IsPlayerDockedRetail())
        return;
    m_WaitForLetterbox = 0;

    int const baseIDs = GetClientCurrentBaseStridName();
    int const systemIDs = PlayerSystemStridName();
    if (baseIDs == 0 || systemIDs == 0)
        return;

    // Base and system names go into the two halves of scratch A.
    wchar_t format[ARRIVAL_FORMAT_CHARS];
    GetIDsStringWWithRawFallback(IDS_BASE_AND_SYSTEM_FORMAT, format, ARRIVAL_FORMAT_CHARS);
    int const half = g_NNTextScratchCapacity / 2;
    wchar_t* const secondHalf = g_NNTextScratchA + half;
    GetIDsStringWWithRawFallback((unsigned)baseIDs, g_NNTextScratchA, half);
    GetIDsStringWWithRawFallback((unsigned)systemIDs, secondHalf, half);
    _swprintf(g_NNTextScratchB, format, g_NNTextScratchA, secondHalf);
    CharUpperW(g_NNTextScratchB);

    m_Caption->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);
    int const length = (int)wcslen(g_NNTextScratchB);

    // Only a positive ArrivalTime (NaN not) sets the delay so typing plus the hold ends with it;
    // a negative result is clamped to 0.
    if (!(arrivalTime > 0.0f))
        return;
    m_Delay = arrivalTime - (static_cast<float>(length) * ARRIVAL_SECONDS_PER_CHAR + m_HoldTime);
    if (m_Delay < 0.0f)
        m_Delay = 0.0f;
}

void CNNArrivalText::ShowSystemArrival(bool resetDelay)
{
    // FUN_0045aff0 (RET 4).
    m_WaitForLetterbox = 1;

    int const systemIDs = PlayerSystemStridName();

    // The region caption by the strid_name's place in 0x30001..0x30018 (byte table 0x0045b1a0
    // over the jump table 0x0045b190).
    unsigned const index = (unsigned)systemIDs - 0x30001;
    unsigned regionIDs = 0;
    if (index <= 4)
        regionIDs = 0x4e1;
    else if (index <= 10)
        regionIDs = 0x4e2;
    else if (index <= 16)
        regionIDs = 0x4e4;
    else if (index <= 0x17)
        regionIDs = 0x4e3;

    if (systemIDs == 0)
        return;

    wchar_t format[ARRIVAL_FORMAT_CHARS];
    if (regionIDs != 0)
    {
        GetIDsStringWWithRawFallback(IDS_SYSTEM_AND_SPACE_FORMAT, format, ARRIVAL_FORMAT_CHARS);
        int const half = g_NNTextScratchCapacity / 2;
        wchar_t* const secondHalf = g_NNTextScratchA + half;
        GetIDsStringWWithRawFallback((unsigned)systemIDs, g_NNTextScratchA, half);
        GetIDsStringWWithRawFallback(regionIDs, secondHalf, half);
        _swprintf(g_NNTextScratchB, format, g_NNTextScratchA, secondHalf);
        CharUpperW(g_NNTextScratchB);
        m_Caption->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);
    }
    else
    {
        GetIDsStringWWithRawFallback(IDS_SYSTEM_SENTENCE_FORMAT, format, ARRIVAL_FORMAT_CHARS);
        GetIDsStringWWithRawFallback((unsigned)systemIDs, g_NNTextScratchA,
                                     g_NNTextScratchCapacity / 2);
        _swprintf(g_NNTextScratchB, format, g_NNTextScratchA);
        CharUpperW(g_NNTextScratchB);
        m_Caption->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);
        m_Delay = 2.0f;
    }

    if (resetDelay)
        m_Delay = 2.0f;
}

void CNNArrivalText::ShowNamedArrival(unsigned nameIDs)
{
    // FUN_0045b1c0 (RET 4).
    m_WaitForLetterbox = 0;

    int const systemIDs = PlayerSystemStridName();
    if (nameIDs == 0 || systemIDs == 0)
        return;

    wchar_t format[ARRIVAL_FORMAT_CHARS];
    GetIDsStringWWithRawFallback(IDS_BASE_AND_SYSTEM_FORMAT, format, ARRIVAL_FORMAT_CHARS);
    int const half = g_NNTextScratchCapacity / 2;
    wchar_t* const secondHalf = g_NNTextScratchA + half;
    GetIDsStringWWithRawFallback(nameIDs, g_NNTextScratchA, half);
    GetIDsStringWWithRawFallback((unsigned)systemIDs, secondHalf, half);
    _swprintf(g_NNTextScratchB, format, g_NNTextScratchA, secondHalf);
    CharUpperW(g_NNTextScratchB);
    m_Caption->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(g_NNTextScratchB), 0);
    m_Delay = 2.0f;
}

bool CNNArrivalText::IsCaptionVisible() const
{
    // FUN_0045b2c0.
    return ((m_Caption->m_Flags >> 1) & 1) != 0;
}

void NNArrivalTextShow()
{
    // FUN_0045b310 (cdecl).
    CNNArrivalText* const self = EnsureNNArrivalText();
    if (self == nullptr)
        return;
    self->ShowSystemArrival(false);
}

void NNArrivalTextShowBase(float arrivalTime)
{
    // FUN_0045b2d0 (cdecl).
    CNNArrivalText* const self = EnsureNNArrivalText();
    if (self == nullptr)
        return;
    self->ShowBaseArrival(arrivalTime);
}

void NNArrivalTextShowNamed(unsigned nameIDs)
{
    // FUN_0045b340 (cdecl).
    CNNArrivalText* const self = EnsureNNArrivalText();
    if (self == nullptr)
        return;
    self->ShowNamedArrival(nameIDs);
}

void NNArrivalTextDestroy()
{
    // FUN_0045b380 (cdecl).
    CNNArrivalText* const self = g_NNArrivalText;
    if (self == nullptr)
        return;
    self->DestroySelf();
}

void NNArrivalTextHurry()
{
    // FUN_0045b3c0 (cdecl). A NaN delay also takes the teardown.
    CNNArrivalText* const self = g_NNArrivalText;
    if (self == nullptr)
        return;
    if (self->m_Delay > 0.0f)
    {
        if (self->m_Delay > 1.0f)
            self->m_Delay = 1.0f;
        return;
    }
    self->DestroySelf();
}

void NNArrivalTextShowRaw(float delay, uintptr_t arg)
{
    // FUN_0045b430 (cdecl).
    CNNArrivalText* const self = EnsureNNArrivalText();
    if (self == nullptr)
        return;
    self->m_Delay = delay;
    self->m_WaitForLetterbox = 0;
    self->m_Caption->SetProperty(TEXT_PROP_SET_IDS, arg, 0);
}

void NNArrivalTextShowSystemNow()
{
    // FUN_0045b490 (cdecl).
    CNNArrivalText* const self = EnsureNNArrivalText();
    if (self == nullptr)
        return;
    self->ShowSystemArrival(true);
}
