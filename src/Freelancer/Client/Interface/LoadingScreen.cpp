// LoadingScreen and LoadingProgressBar: the loading screen and its progress bar (refresh,
// update, draw, registration with Common.dll). Declared in LoadingScreen.h.
//
// Retail: freelancer.exe, classes LoadingScreen and LoadingProgressBar.

#include "LoadingScreen.h"

#include "Core/FrameTick.h"
#include "Core/RenderMgr.h"   // RenderMgrFrameReadyToDraw, the frame bracket
#include "Common/Fonts/IDsStrings.h"
#include "Interface/Pages/Image.h"
#include "Interface/Controls/NNStaticControl.h"
#include "Interface/Controls/NNTextControl.h"
#include "Interface/Controls/UIPulse.h"
#include "Win3D.h"
#include "Common/Graphics/OpenGL.h"
#include "Win3DRenderables.h"

#include "Common/INIReader.h"
#include "Common/Timing.h"
#include "Resources/StringIDs.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

unsigned char g_LoadingScreenStarted = 0;
int g_LoadingScreenUpdateCount = 0;
int g_LoadingScreenSkipCount = 0;

// Variables local to this file.
namespace
{
    CLoadingScreen g_LoadingScreen;
} // namespace

// ---------------------------------------------------------------------------------------
// LoadingProgressBar
// ---------------------------------------------------------------------------------------

CLoadingProgressBar::CLoadingProgressBar()
{
    Period = 3.0f;
    Bar = nullptr;
    Text = nullptr;
    g_LoadingScreenStarted = 0;
    Flags &= ~WIN3D_ACTIVE;
    Fraction = 0.0f;
}

// Retail: 0x00578e70
CLoadingProgressBar::~CLoadingProgressBar()
{
}

// Retail: 0x00578b70
bool CLoadingProgressBar::Create(CWin3D* newParent, void* data)
{
    Vector textPosition = {-0.095f, 0.0192f, 0.0f};
    Text = CreateTextControl("LoadingProgressText", "PageHeader", &textPosition, nullptr, 0.2f,
                             0.04f, 2.0f, 0, FONT_ALIGN_CENTER, 0, 1);

    Vector barPosition = {0.0f, 0.0f, -1.0f};
    Vector barHalfExtents = {0.0f, 0.0f, 0.0f};
    Vector barVector338 = {0.0f, 0.0f, 0.0f};
    Bar = CreateStaticControl("LoadingProgressBar", "Interface\\Intro\\objects\\FRONT_loadingbar.cmp",
                              &barPosition, nullptr, &barHalfExtents, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0,
                              &barVector338);

    SetOffset(0.0f, 0.0f, -1.0f);

    GetIDsStringWWithRawFallback(IDS_LOADING, Caption, 0x20);
    if (Text != nullptr)
        Text->SetProperty(TEXT_PROP_SET_TEXT, reinterpret_cast<uintptr_t>(Caption), 0);

    return CWin3D::Create(newParent, data);
}

void CLoadingProgressBar::Update()
{
    // LAB_00578cd0: shown (and active) only while the bar runs.
    if (g_LoadingScreenStarted != 0)
    {
        SetHiddenWithChildren(false);
        Flags |= WIN3D_ACTIVE;
    }
    else
    {
        SetHiddenWithChildren(true);
        Flags &= ~WIN3D_ACTIVE;
    }
    CWin3D::Update();
}

void CLoadingProgressBar::UpdateInactive()
{
    // LAB_00578d10: re-activate once the bar runs, then Win3D's (inlined in retail).
    if (g_LoadingScreenStarted != 0)
    {
        SetHiddenWithChildren(false);
        Flags |= WIN3D_ACTIVE;
    }
    CWin3D::UpdateInactive();
}

// Retail: 0x00401e90
void CLoadingProgressBar::Draw()
{
}

// ---------------------------------------------------------------------------------------
// LoadingScreen
// ---------------------------------------------------------------------------------------

// Retail: 0x00579110
CLoadingScreen::CLoadingScreen()
{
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

// Retail: 0x00578e90
void CLoadingScreen::Refresh()
{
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

// Retail: 0x00578f50
void CLoadingScreen::Start()
{
    g_LoadingScreenStarted = 1;
    Update(-1.0f);
}

// Retail: 0x00578f70
void CLoadingScreen::Update(float deltaSeconds)
{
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
            bar->Phase = 0.0f;
            bar->Fraction = 0.0f;
        }
        else
        {
            // The sum stays double; it is stored once, and again after Period is subtracted
            // while it is still above Period.
            double const period = (double)bar->Period;
            double phase = (double)deltaSeconds + (double)bar->Phase;
            bar->Phase = (float)phase;
            if (phase > period)
            {
                do
                {
                    phase -= period;
                } while (phase > period);
                bar->Phase = (float)phase;
            }
            // Unordered gives 1.0.
            bar->Fraction = (deltaSeconds < 1.0f) ? deltaSeconds : 1.0f;
        }

        if (bar->Bar != nullptr)
        {
            TickMaterialAnimationPlayback(bar->Fraction);
            bar->Bar->Draw();
        }
        if (bar->Text != nullptr)
        {
            // Property 0x33 takes a copy of the idle colour DAT_00679bb0.
            unsigned long color = NNUIPulseIdleARGB();
            bar->Text->SetProperty(WIN_PROP_COLOUR, reinterpret_cast<uintptr_t>(&color), 1);
            bar->Text->Draw();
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
    bar->ClassName = "LoadingProgressBar";
}

// Retail: 0x00579170
void LoadingScreenCreateProgressBar()
{
    g_LoadingScreen.CreateProgressBar();
}

// Retail: 0x00579180
void LoadingScreenRegister()
{
    RegisterLoadingScreen(&g_LoadingScreen);
}

// Retail: 0x00579190
void CLoadingScreen::Reset()
{
    g_LoadingScreen.m_ResetTicks = Timing::ReadTicks();
    g_LoadingScreenStarted = 0;
    g_LoadingScreen.m_Clear = 0;
    g_LoadingScreen.m_ShowBar = 1;
}

// Retail: 0x005791c0
void CLoadingScreen::Shutdown()
{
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

// Retail: 0x00579220
bool CLoadingScreen::SetImage(char const* path)
{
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

// Retail: 0x00579260
void CLoadingScreen::ReleaseImage()
{
    if (g_LoadingScreen.m_Screen != nullptr)
    {
        delete g_LoadingScreen.m_Screen;
        g_LoadingScreen.m_Screen = nullptr;
    }
}

// Retail: 0x00579280
void CLoadingScreen::SetClear(unsigned char value)
{
    g_LoadingScreen.m_Clear = value;
}

void LoadingScreenStart()
{
    // FUN_00579290: Update called directly, not through the virtual Start.
    g_LoadingScreenStarted = 1;
    g_LoadingScreen.Update(-1.0f);
}
