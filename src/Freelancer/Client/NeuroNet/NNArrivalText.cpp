// The arrival caption window (CNNArrivalText): the "<BASE>, <SYSTEM>" or "<SYSTEM> <region>" text
// that types itself out on arrival, its factory and the entry points that show, hurry or destroy
// it.
//
// The class is declared in NNArrivalText.h; the NeuroNet system glue is in NNModal.cpp.
//
// Retail: freelancer.exe, class NN_ArrivalText.

#include "NNArrivalText.h"
#include "NNModal.h"

#include "Core/Player.h"
#include "NeuroNet/Economy/BaseMarket.h"
#include "Core/FrameTimer.h"
#include "Space/HUD/HUDComm.h"
#include "Common/Fonts/IDsStrings.h"
#include "Common/Mouse.h"
#include "GameFlow/LocationController.h"
#include "NeuroNet/Economy/InfocardMap.h"
#include "NeuroNet/Missions/KnowledgeMap.h"
#include "Interface/Controls/CargoBarControl.h"
#include "Common/Fonts/FontString.h"
#include "Interface/Controls/NNRolloverControl.h"
#include "Interface/Controls/ToolTipHoverInfo.h"
#include "GameFlow/NavBar.h"
#include "NNMainButton.h"
#include "NNMessaging.h"
#include "NeuroNet/Economy/NNTrade.h"
#include "NeuroNet/Missions/NNStoryStar.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/TextScratch.h"
#include "Interface/Controls/UIPulse.h"
#include "Space/PlayerBehavior.h"
#include "GameFlow/RoomControl.h"
#include "Space/Letterbox.h"
#include "Interface/Win3D.h"
#include "Interface/WinFactory.h"

#include "Common/FLIDMaker.h"
#include "Common/Universe.h"
#include "Resources/StringIDs.h"

#include <stdio.h>
#include <wchar.h>
#include <windows.h>

CNNArrivalText* g_NNArrivalText = nullptr;

CWinfactory<CNNArrivalText> g_NNArrivalTextFactory("NN_ArrivalText");

// Helpers local to this file.
namespace
{
    // The head every entry point starts with: create the window when g_NNArrivalText is null,
    // then re-read the pointer.
    CNNArrivalText* EnsureNNArrivalText()
    {
        if (g_NNArrivalText == nullptr)
            WinFactoryCreate("NN_ArrivalText", "NN_ArrivalText", nullptr, nullptr);
        return g_NNArrivalText;
    }

    // The strid_name of the player's system, or 0.
    int PlayerSystemStridName()
    {
        Universe::ISystem const* const system =
            Universe::GetSystem(GetPlayerStarSystemID());
        if (system == nullptr)
            return 0;
        return system->GetStridName();
    }

    // The typing time per character ShowBaseArrival reserves.
    constexpr float ARRIVAL_SECONDS_PER_CHAR = 0.06f;
    // Each Show* reads its format (ids 0x55c / 0x55d / 0x55e) with a count of 0x80. The original
    // reads it into a buffer of only 0x40 wchars and overruns it for a format of 64 characters or
    // more; here the buffer holds the 0x80 wchars the count allows.
    constexpr int ARRIVAL_FORMAT_CHARS = 0x80;
} // namespace

CNNArrivalText::CNNArrivalText()
{
    g_NNArrivalText = this;
    m_WaitForLetterbox = 0;
}

// Retail: 0x0045abb0
CNNArrivalText::~CNNArrivalText()
{
    g_NNArrivalText = nullptr;
}

// Retail: 0x0045abd0
bool CNNArrivalText::Create(CWin3D* newParent, void* data)
{
    (void)newParent;

    // (-0.45f, 0.24f, 0), 0.95f x 0.06f, 1.4f.
    Vector const captionPosition = {-0.45f, 0.24f, 0.0f};
    m_Caption = CreateTextControl(
        "ArrivalText", "PageHeader", &captionPosition, nullptr, 0.95f,
        0.06f, 1.4f, 0, FONT_ALIGN_START, 0, 1);

    // The colour override; no null test on the control.
    m_Caption->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&g_NNPalettePaleGreen), 1);
    m_Caption->HideAndDeactivate();

    SetOffset(0.0f, 0.0f, -1.0f);
    SetPosition(&Placement.translation);

    m_HoldTime = 2.0f;
    Delay = 4.0f;

    // CWin3D::Create with the window's current parent, not newParent.
    return CWin3D::Create(GetParent(), data);
}

void CNNArrivalText::DestroySelf()
{
    CWin3D::DeleteTree(this);
}

// Retail: 0x0045acc0
void CNNArrivalText::Update()
{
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
            m_Caption->HideAndDeactivate();
            return;
        }
        if (Delay <= 0.0f)
            m_Caption->ShowAndActivate();
    }

    // The visible bit is sampled here. A caption showing with its delay spent goes away as soon
    // as the mission-objective banner or the comm HUD's window is up.
    bool const wasVisible = m_Caption->HasFlag(WIN3D_VISIBLE);
    if (Delay <= 0.0f && wasVisible)
    {
        if (g_MissionObjectiveWindow != nullptr || HUDCommIsWindowOpen())
        {
            DestroySelf();
            return;
        }
    }

    CWin3D::Update();

    if (!m_Caption->HasFlag(WIN3D_VISIBLE))
    {
        // Hidden: unless one of those windows is up, the delay runs down (in double, stored as
        // float) and a negative delay shows the caption.
        if (g_MissionObjectiveWindow == nullptr && !HUDCommIsWindowOpen())
        {
            Delay = (float)((double)Delay - GetClientFrameTimeCapped());
            if (Delay < 0.0f)
                m_Caption->ShowAndActivate();
        }
    }
    else if (!m_Caption->IsTypewriter())
    {
        // Showing and fully typed: the hold time runs down the same way.
        m_HoldTime = (float)((double)m_HoldTime - GetClientFrameTimeCapped());
        if (m_HoldTime < 0.0f)
        {
            DestroySelf();
            return;
        }
    }

    // A caption that became visible this frame starts typing (60 ms per character).
    if (!wasVisible && m_Caption->HasFlag(WIN3D_VISIBLE))
        m_Caption->SetProperty(TEXT_PROP_TYPEWRITER, 1, 0x3c);
}

// Retail: 0x0045ae90
void CNNArrivalText::ShowBaseArrival(float arrivalTime)
{
    if (!IsPlayerDocked())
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

    // Only a positive arrivalTime (NaN not) sets the delay so typing plus the hold ends with it;
    // a negative result is clamped to 0.
    if (!(arrivalTime > 0.0f))
        return;
    Delay = arrivalTime - (static_cast<float>(length) * ARRIVAL_SECONDS_PER_CHAR + m_HoldTime);
    if (Delay < 0.0f)
        Delay = 0.0f;
}

// Retail: 0x0045aff0
void CNNArrivalText::ShowSystemArrival(bool resetDelay)
{
    m_WaitForLetterbox = 1;

    int const systemIDs = PlayerSystemStridName();

    // The region caption by the strid_name's place in 0x30001..0x30018.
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
        Delay = 2.0f;
    }

    if (resetDelay)
        Delay = 2.0f;
}

// Retail: 0x0045b1c0
void CNNArrivalText::ShowNamedArrival(unsigned nameIDs)
{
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
    Delay = 2.0f;
}

// Retail: 0x0045b2c0
bool CNNArrivalText::IsCaptionVisible() const
{
    return m_Caption->HasFlag(WIN3D_VISIBLE);
}

// Retail: 0x0045b310
void NNArrivalTextShow()
{
    CNNArrivalText* const self = EnsureNNArrivalText();
    if (self == nullptr)
        return;
    self->ShowSystemArrival(false);
}

// Retail: 0x0045b2d0
void NNArrivalTextShowBase(float arrivalTime)
{
    CNNArrivalText* const self = EnsureNNArrivalText();
    if (self == nullptr)
        return;
    self->ShowBaseArrival(arrivalTime);
}

// Retail: 0x0045b340
void NNArrivalTextShowNamed(unsigned nameIDs)
{
    CNNArrivalText* const self = EnsureNNArrivalText();
    if (self == nullptr)
        return;
    self->ShowNamedArrival(nameIDs);
}

// Retail: 0x0045b380
void NNArrivalTextDestroy()
{
    CNNArrivalText* const self = g_NNArrivalText;
    if (self == nullptr)
        return;
    self->DestroySelf();
}

// Retail: 0x0045b3c0
void NNArrivalTextHurry()
{
    // A NaN delay also takes the teardown.
    CNNArrivalText* const self = g_NNArrivalText;
    if (self == nullptr)
        return;
    if (self->Delay > 0.0f)
    {
        if (self->Delay > 1.0f)
            self->Delay = 1.0f;
        return;
    }
    self->DestroySelf();
}

// Retail: 0x0045b430
void NNArrivalTextShowRaw(float delay, uintptr_t arg)
{
    CNNArrivalText* const self = EnsureNNArrivalText();
    if (self == nullptr)
        return;
    self->Delay = delay;
    self->SetWaitForLetterbox(0);
    self->GetCaption()->SetProperty(TEXT_PROP_SET_IDS, arg, 0);
}

// Retail: 0x0045b490
void NNArrivalTextShowSystemNow()
{
    CNNArrivalText* const self = EnsureNNArrivalText();
    if (self == nullptr)
        return;
    self->ShowSystemArrival(true);
}
