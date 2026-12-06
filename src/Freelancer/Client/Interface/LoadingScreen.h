// LoadingScreen and LoadingProgressBar: the loading screen. One static instance, which
// InitializeEngine registers with Common.dll so that every RefreshLoadingProgress lands in its
// slot 0. RTTI .?AVLoadingScreen@@ / .?AVLoadingProgressBar@@.
//
// Retail: freelancer.exe, classes LoadingScreen and LoadingProgressBar.

#pragma once

#include "Common/INIReader.h" // ILoadingScreen
#include "WinControl.h"

struct CUIImage;

// LoadingProgressBar vftable 0x005e44a4.
// 0x384 bytes: a WinControl with a "LoadingProgressText" TextControl and the
// FRONT_loadingbar.cmp StaticControl whose material animation the phase drives.
class CLoadingProgressBar : public CWinControl  // retail: LoadingProgressBar
{
public:
    // Inlined in FUN_00578d50. Also clears DAT_0067c3e0; +0x330 is not written.
    CLoadingProgressBar();
    // FUN_00578e70 (deleting FUN_00578e50).
    ~CLoadingProgressBar() override;

    // slot 9 FUN_00578b70 (RET 8)
    bool Create(CWin3D* newParent, void* data) override;
    // slot 11 LAB_00578cd0
    void Update() override;
    // slot 12 LAB_00578d10
    void UpdateInactive() override;
    // slot 13 FUN_00401e90 (empty): the bar never draws through the Win3D tree; the loading
    // screen's Update draws its two children itself.
    void Draw() override;

    float GetPhase() const { return m_Phase; }
    void SetPhase(float value) { m_Phase = value; }
    float GetFraction() const { return m_Fraction; }
    void SetFraction(float value) { m_Fraction = value; }
    float GetPeriod() const { return m_Period; }
    CWinControl* GetText() const { return m_Text; }
    CWinControl* GetBar() const { return m_Bar; }

private:
    unsigned char m_Field32c;   // +0x32c -- ctor 0; no other reader or writer in the class
    float m_Phase;              // +0x330 -- advanced by dt modulo Period
    float m_Fraction;           // +0x334 -- min(dt, 1.0), the material animation tick
    float m_Period;             // +0x338 -- ctor 3.0f
    CWinControl* m_Text;         // +0x33c -- "LoadingProgressText"
    wchar_t m_Caption[0x20];    // +0x340 -- ids 0x7c
    CWinControl* m_Bar;          // +0x380 -- "LoadingProgressBar" StaticControl

private:
    CLoadingProgressBar(CLoadingProgressBar const&) = delete;
    CLoadingProgressBar& operator=(CLoadingProgressBar const&) = delete;
};

// DAT_0067c3b8.
class CLoadingScreen : public ILoadingScreen  // retail: LoadingScreen
{
public:
    // LAB_00579110 (static init).
    CLoadingScreen();
    // LAB_00579150 (atexit). Not virtual: the vftable 0x005e448c has only the two slots below.
    ~CLoadingScreen();

    // slot 0 FUN_00578e90 -- RefreshLoadingProgress's entry.
    void Refresh() override;
    // slot 1 LAB_00578f50 (retail name unknown) -- the body LoadingScreenStart runs
    // non-virtually.
    void Start() override;

    // FUN_00578f70 (thiscall, RET 4).
    void Update(float deltaSeconds);
    // FUN_00578d50 -- build the progress bar once.
    void CreateProgressBar();

    // The functions below work on the static instance.
    // FUN_00579190.
    static void Reset();
    // FUN_005791c0 -- delete the screen and the bar's tree, then disable. Caller: WinMain shutdown.
    static void Shutdown();
    // FUN_00579220 (cdecl) -- replace the screen with a new Image and Load(Path) it; false when the
    // Image could not be allocated. Caller: InitializeEngine.
    static bool SetImage(char const* path);
    // FUN_00579260. Caller: IntroFocus.
    static void ReleaseImage();
    // FUN_00579280 (cdecl).
    static void SetClear(unsigned char value);

private:
    // The vptr is +0x00.
    CUIImage* m_Screen;                   // +0x04 DAT_0067c3bc
    CLoadingProgressBar* m_ProgressBar; // +0x08 DAT_0067c3c0
    long long m_ResetTicks;            // +0x10 DAT_0067c3c8
    long long m_LastUpdateTicks;       // +0x18 DAT_0067c3d0
    unsigned char m_BeginEnd;         // +0x20 DAT_0067c3d8 -- Update brackets its own scene
    unsigned char m_Clear;            // +0x21 DAT_0067c3d9 -- clear when there is no Screen
    unsigned char m_ShowBar;          // +0x22 DAT_0067c3da
    unsigned char m_Disabled;         // +0x23 DAT_0067c3db -- set at shutdown

private:
    CLoadingScreen(CLoadingScreen const&) = delete;
    CLoadingScreen& operator=(CLoadingScreen const&) = delete;
};

// DAT_0067c3e0 -- the bar is running (Start sets it, Reset and the bar's ctor clear it). A
// separate .data byte, not a field of DAT_0067c3b8.
extern unsigned char g_LoadingScreenStarted;
// DAT_0067c3f4 / DAT_0067c3f8 -- Refresh's counts of updates run / skipped as too soon.
extern int g_LoadingScreenUpdateCount;
extern int g_LoadingScreenSkipCount;

// FUN_00579170. Caller: IntroFocus.
void LoadingScreenCreateProgressBar();
// FUN_00579180. Caller: InitializeEngine.
void LoadingScreenRegister();
// FUN_00579290.
void LoadingScreenStart();
