// CLoadingScreen and CLoadingProgressBar: the loading screen. One static instance, which
// InitializeEngine registers with Common.dll so that every RefreshLoadingProgress lands in its
// Refresh.
//
// Retail: freelancer.exe, classes LoadingScreen and LoadingProgressBar.

#pragma once

#include "Common/INIReader.h"
#include "WinControl.h"

struct CUIImage;

// A CWinControl with a "LoadingProgressText" text control and the FRONT_loadingbar.cmp static
// control whose material animation the phase drives.
class CLoadingProgressBar : public CWinControl  // retail: LoadingProgressBar
{
public:
    // Also clears g_LoadingScreenStarted; Phase is not written.
    CLoadingProgressBar();
    ~CLoadingProgressBar() override;

    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void UpdateInactive() override;
    // Empty: the bar never draws through the Win3D tree; the loading screen's Update draws its
    // two children itself.
    void Draw() override;

    // The original has a byte here that the constructor zeroes; nothing reads it.
    float Phase;             // advanced by dt modulo Period
    float Fraction;           // min(dt, 1.0), the material animation tick
    float Period;             // ctor 3.0f
    CWinControl* Text;         // "LoadingProgressText"
    wchar_t Caption[0x20];    // IDS_LOADING
    CWinControl* Bar;          // "LoadingProgressBar" static control

private:
    CLoadingProgressBar(CLoadingProgressBar const&) = delete;
    CLoadingProgressBar& operator=(CLoadingProgressBar const&) = delete;
};

class CLoadingScreen : public ILoadingScreen  // retail: LoadingScreen
{
public:
    CLoadingScreen();
    // Not virtual: in the original, Refresh and Start are the only virtual functions.
    ~CLoadingScreen();

    // RefreshLoadingProgress's entry.
    void Refresh() override;
    // The original's name is not known. LoadingScreenStart runs the same body non-virtually.
    void Start() override;

    void Update(float deltaSeconds);
    // Build the progress bar once.
    void CreateProgressBar();

    // The functions below work on the static instance.
    static void Reset();
    // Delete the screen and the bar's tree, then disable. Caller: WinMain shutdown.
    static void Shutdown();
    // Replace the screen with a new image and Load(path) it; false when the
    // image could not be allocated. Caller: InitializeEngine.
    static bool SetImage(char const* path);
    // Caller: CIntroFocus.
    static void ReleaseImage();
    static void SetClear(unsigned char value);

private:
    CUIImage* m_Screen;
    CLoadingProgressBar* m_ProgressBar;
    long long m_ResetTicks;
    long long m_LastUpdateTicks;
    unsigned char m_BeginEnd;         // Update brackets its own scene
    unsigned char m_Clear;            // clear when there is no m_Screen
    unsigned char m_ShowBar;
    unsigned char m_Disabled;         // set at shutdown

private:
    CLoadingScreen(CLoadingScreen const&) = delete;
    CLoadingScreen& operator=(CLoadingScreen const&) = delete;
};

// The bar is running (Start sets it, Reset and the bar's ctor clear it). Kept outside
// CLoadingScreen, as in the original.
extern unsigned char g_LoadingScreenStarted;
// Refresh's counts of updates run / skipped as too soon.
extern int g_LoadingScreenUpdateCount;
extern int g_LoadingScreenSkipCount;

// Caller: CIntroFocus.
void LoadingScreenCreateProgressBar();
// Caller: InitializeEngine.
void LoadingScreenRegister();
void LoadingScreenStart();
