// LoadingScreen and LoadingProgressBar: the loading screen and its progress bar (refresh,
// update, draw, registration with Common.dll). Declared in LoadingScreen.h.
//
// Retail: freelancer.exe, classes LoadingScreen and LoadingProgressBar.

#include "LoadingScreen.h"

#include "Core/FrameTick.h"   // TickMaterialAnimationPlayback
#include "Core/RenderMgr.h"   // RenderMgrFrameReadyToDraw, the frame bracket
#include "Common/Fonts/IDsStrings.h"         // GetIDsStringWWithRawFallback
#include "Interface/Pages/Image.h"
#include "Interface/Controls/NNStaticControl.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/UIPulse.h"         // NNUIPulseIdleARGB
#include "Win3D.h"
#include "Common/Graphics/OpenGL.h"     // Win3DSetPipelineClearColor
#include "Win3DRenderables.h"   // UIOverlayPrepPipeline

#include "Common/INIReader.h"
#include "Common/Timing.h"       // Timing
#include "Resources/StringIDs.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

unsigned char g_LoadingScreenStarted = 0; // DAT_0067c3e0
int g_LoadingScreenUpdateCount = 0;       // DAT_0067c3f4
int g_LoadingScreenSkipCount = 0;         // DAT_0067c3f8

// Variables local to this file.
namespace
{
    // DAT_0067c3b8.
    CLoadingScreen g_LoadingScreen;
} // namespace

// ---------------------------------------------------------------------------------------
// LoadingProgressBar
// ---------------------------------------------------------------------------------------

CLoadingProgressBar::CLoadingProgressBar()
{
    m_Period = 3.0f;
    m_Bar = nullptr;
    m_Text = nullptr;
    g_LoadingScreenStarted = 0;
    ClearFlags(WIN3D_ACTIVE);
    m_Field32c = 0;
    m_Fraction = 0.0f;
}

CLoadingProgressBar::~CLoadingProgressBar()
{
    // FUN_00578e70.
}

bool CLoadingProgressBar::Create(CWin3D* newParent, void* data)
{
    // FUN_00578b70 (RET 8).
    Vector textPosition = {-0.095f, 0.0192f, 0.0f};
    m_Text = CreateTextControl("LoadingProgressText", "PageHeader", &textPosition, nullptr, 0.2f,
                             0.04f, 2.0f, 0, FONT_ALIGN_CENTER, 0, 1);

    Vector barPosition = {0.0f, 0.0f, -1.0f};
    Vector barHalfExtents = {0.0f, 0.0f, 0.0f};
    Vector barVector338 = {0.0f, 0.0f, 0.0f};
    m_Bar = CreateStaticControl("LoadingProgressBar", "Interface\\Intro\\objects\\FRONT_loadingbar.cmp",
                              &barPosition, nullptr, &barHalfExtents, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0,
                              &barVector338);

    SetOffset(0.0f, 0.0f, -1.0f);

    GetIDsStringWWithRawFallback(IDS_LOADING, m_Caption, 0x20);
    if (m_Text != nullptr)
        m_Text->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(m_Caption), 0);

    return CWin3D::Create(newParent, data);
}

void CLoadingProgressBar::Update()
{
    // LAB_00578cd0: shown (and active) only while the bar runs.
    if (g_LoadingScreenStarted != 0)
    {
        SetHiddenWithChildren(false);
        SetFlags(WIN3D_ACTIVE);
    }
    else
    {
        SetHiddenWithChildren(true);
        ClearFlags(WIN3D_ACTIVE);
    }
    CWin3D::Update();
}

void CLoadingProgressBar::UpdateInactive()
{
    // LAB_00578d10: re-activate once the bar runs, then Win3D's (inlined in retail).
    if (g_LoadingScreenStarted != 0)
    {
        SetHiddenWithChildren(false);
        SetFlags(WIN3D_ACTIVE);
    }
    CWin3D::UpdateInactive();
}

void CLoadingProgressBar::Draw()
{
    // FUN_00401e90.
}

// ---------------------------------------------------------------------------------------
// LoadingScreen
// ---------------------------------------------------------------------------------------

CLoadingScreen::CLoadingScreen()
{
    // LAB_00579110.
    m_Screen = nullptr;
    m_BeginEnd = 1;
    g_LoadingScreenStarted = 0;
    m_Clear = 1;
    m_ShowBar = 1;
    m_Disabled = 0;
    m_ProgressBar = nullptr;
}

CLoadingScreen::~CLoadingScreen()
{
    // LAB_00579150: the pointer is not cleared.
    if (m_Screen != nullptr)
        delete m_Screen;
}

void CLoadingScreen::Refresh()
{
    // FUN_00578e90.
    if (m_Disabled != 0)
        return;

    long long const now = Timing::ReadTicks();
    if (g_LoadingScreenStarted == 0)
    {
        // Only more than two seconds since the reset starts the bar (virtually, through Start).
        long long const sinceReset = now - m_ResetTicks;
        if (Timing::Seconds(sinceReset) > 2.0)
            Start();
        return;
    }

    // The time since the last update is rounded to float for Update but compared unrounded
    // against 0.05f (DAT_00615108); an unordered dt counts as skipped.
    long long const sinceUpdate = now - m_LastUpdateTicks;
    double const seconds = Timing::Seconds(sinceUpdate);
    float const deltaSeconds = (float)seconds;
    if ((double)0.05f < fabs(seconds))
    {
        Update(deltaSeconds);
        ++g_LoadingScreenUpdateCount;
    }
    else
    {
        ++g_LoadingScreenSkipCount;
    }
}

void CLoadingScreen::Start()
{
    // LAB_00578f50.
    g_LoadingScreenStarted = 1;
    Update(-1.0f);
}

void CLoadingScreen::Update(float deltaSeconds)
{
    // FUN_00578f70 (RET 4).
    if (m_Disabled != 0)
        return;
    m_LastUpdateTicks = Timing::ReadTicks();
    // Retail tests FUN_00424cb0 (RenderMgrFrameReady); the port's variant also draws while an
    // inactive windowed single-player game has [Developer] run_when_inactive on.
    if (!RenderMgrFrameReadyToDraw())
        return;
    if (m_BeginEnd != 0 && !BeginClientRenderFrame())
        return;

    if (m_Screen != nullptr)
    {
        m_Screen->Draw();
    }
    else if (m_Clear != 0)
    {
        Win3DSetPipelineClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        ClearWin3DBuffers(0x4100);
    }

    if (m_ProgressBar != nullptr && m_ShowBar != 0 && g_LoadingScreenStarted != 0)
    {
        Win3DBeginDraw();
        CLoadingProgressBar* const bar = m_ProgressBar;
        // A negative dt resets; zero, positive and unordered advance.
        if (deltaSeconds < 0.0f)
        {
            bar->SetPhase(0.0f);
            bar->SetFraction(0.0f);
        }
        else
        {
            // The sum stays double; it is stored once, and again after Period is subtracted
            // while it is still above Period.
            double const period = (double)bar->GetPeriod();
            double phase = (double)deltaSeconds + (double)bar->GetPhase();
            bar->SetPhase((float)phase);
            if (phase > period)
            {
                do
                {
                    phase -= period;
                } while (phase > period);
                bar->SetPhase((float)phase);
            }
            // Unordered gives 1.0.
            bar->SetFraction((deltaSeconds < 1.0f) ? deltaSeconds : 1.0f);
        }

        if (bar->GetBar() != nullptr)
        {
            TickMaterialAnimationPlayback(bar->GetFraction());
            bar->GetBar()->Draw();
        }
        if (bar->GetText() != nullptr)
        {
            // Property 0x33 takes a copy of the idle colour DAT_00679bb0.
            unsigned long color = NNUIPulseIdleARGB();
            bar->GetText()->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&color), 1);
            bar->GetText()->Draw();
        }
        Win3DEndDraw();
    }

    if (m_BeginEnd != 0)
    {
        UIOverlayPrepPipeline();
        EndClientRenderScene();
        PresentClientRenderFrame();
    }
}

void CLoadingScreen::CreateProgressBar()
{
    // FUN_00578d50: only once. Retail has no failure path for the allocation.
    if (m_ProgressBar != nullptr)
        return;
    CLoadingProgressBar* const bar = new CLoadingProgressBar();
    m_ProgressBar = bar;
    bar->Create(nullptr, nullptr);
    bar->SetName("LoadingProgressBar");
    bar->SetWinClassName("LoadingProgressBar");
}

void LoadingScreenCreateProgressBar()
{
    // FUN_00579170.
    g_LoadingScreen.CreateProgressBar();
}

void LoadingScreenRegister()
{
    // FUN_00579180.
    RegisterLoadingScreen(&g_LoadingScreen);
}

void CLoadingScreen::Reset()
{
    // FUN_00579190.
    g_LoadingScreen.m_ResetTicks = Timing::ReadTicks();
    g_LoadingScreenStarted = 0;
    g_LoadingScreen.m_Clear = 0;
    g_LoadingScreen.m_ShowBar = 1;
}

void CLoadingScreen::Shutdown()
{
    // FUN_005791c0.
    if (g_LoadingScreen.m_Screen != nullptr)
        delete g_LoadingScreen.m_Screen;
    g_LoadingScreen.m_Screen = nullptr;

    CLoadingProgressBar* const bar = g_LoadingScreen.m_ProgressBar;
    if (bar != nullptr)
    {
        // m_ProgressBar keeps the dead pointer (not cleared), as retail.
        CWin3D::DeleteTree(bar);
    }
    g_LoadingScreen.m_Disabled = 1;
}

bool CLoadingScreen::SetImage(char const* path)
{
    // FUN_00579220 (cdecl).
    if (g_LoadingScreen.m_Screen != nullptr)
    {
        delete g_LoadingScreen.m_Screen;
        g_LoadingScreen.m_Screen = nullptr;
    }
    g_LoadingScreen.m_Screen = CreateImage();
    if (g_LoadingScreen.m_Screen != nullptr)
        return g_LoadingScreen.m_Screen->Load(path);
    return false;
}

void CLoadingScreen::ReleaseImage()
{
    // FUN_00579260.
    if (g_LoadingScreen.m_Screen != nullptr)
    {
        delete g_LoadingScreen.m_Screen;
        g_LoadingScreen.m_Screen = nullptr;
    }
}

void CLoadingScreen::SetClear(unsigned char value)
{
    // FUN_00579280.
    g_LoadingScreen.m_Clear = value;
}

void LoadingScreenStart()
{
    // FUN_00579290: Update called directly, not through the virtual Start.
    g_LoadingScreenStarted = 1;
    g_LoadingScreen.Update(-1.0f);
}
