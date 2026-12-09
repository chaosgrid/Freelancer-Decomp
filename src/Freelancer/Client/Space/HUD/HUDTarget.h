// The target panel (HUD_Target, the [Target] section of hud.ini) and the sub-target flash bracket
// it draws on its 3D view. Includes HUDTargetBase.h, the declarations of HUD_Target_Base.
//
// Retail: freelancer.exe, Client\space\HUD_Target.cpp.

#pragma once

#include "HUDTargetBase.h"
#include "Common/RenderDisplayList.h"

// -------------------------------------------------------------------------------------------
// HUDSubTargetFlash -- HUD_Target m_SubTargetFlash (retail +0x534, 0x24 bytes): the bracket
// drawn round the sub-target on the target view, flashing for Duration seconds after the
// sub-target changes.
// -------------------------------------------------------------------------------------------
struct HUDSubTargetFlash
{
    // Member offsets in the comments are the original's; the port leaves out the unused member noted below.
    unsigned short SubID;     // +0x00
private:
    float m_Timer;              // +0x04  counts down from Duration
    float m_Duration;           // +0x08  0.6f
    float m_BaseSize;           // +0x0c  16.0f
    // The original has a float here (+0x10) that the constructor sets to 32.0f; nothing reads it.
    float m_CornerFrac;         // +0x14  0.227f
    float m_TickFrac;           // +0x18  0.2727f
    float m_TickLenFrac;        // +0x1c  0.3636f
    unsigned char m_Color[4];   // +0x20  {0xff, 0, 0, 0xff}

public:
    // FUN_004dfbd0
    HUDSubTargetFlash();


    // FUN_004dfc40 -- a new SubId restarts the flash (Timer = Duration) and, unless it is
    // SUBOBJ_ID_NONE, plays UI sound slot 0x18; then a positive Timer runs down by
    // DeltaSeconds, clamped at 0.
    void Update(float deltaSeconds, unsigned short newSubID);

    // FUN_004e04f0 -- 2D overlay in Camera's viewport: ScreenPos is rounded in place, then
    // (while flashing) two wider dimmed brackets and finally the Color bracket.
    void Draw(CSpaceCamera* camera, float* screenPos) const;

    // FUN_004dfca0 -- the bracket: 56 GL_LINES vertices round ScreenPos with half-size
    // HalfSize (see .cpp).
    void DrawBracket(float const* screenPos, float halfSize) const;
};

// DAT_00674b00 -- set once a trade request went to the server, cleared when the request is
// withdrawn and by the IClient trade handlers LAB_005a6070 (ClientExports.cpp) and
// FUN_005a6200. Defined in HUDTarget.cpp.
extern unsigned char g_TradeRequested;

// CHUDTarget::Mode -- the view the expanded panel shows, one per switch button; GetMode(false)
// answers TARGET_PANEL_NOT_SHOWN while the panel is collapsed or animating.
enum TargetPanelMode : int
{
    TARGET_PANEL_CONTACT_LIST = 0,  // "SwitchToContactList"
    TARGET_PANEL_TARGET = 1,       // "SwitchToTarget"
    TARGET_PANEL_FORMATION = 2,    // "FormationList"
    TARGET_PANEL_NOT_SHOWN = 3,
};

// -------------------------------------------------------------------------------------------
// CHUDTarget -- retail HUD_Target (Client\Space\HUD_Target.cpp), the [Target] section of hud.ini.
//
// RTTI .?AUHUD_Target@@ : HUD_Target_Base @0, ButtonScaler @0x4e0. Retail size 0x670; the
// port's is 0x660 (its CGameCamera is 4 bytes smaller, see CHUDTargetBase::m_ViewCamera, its
// std::map 8, and its m_SubTargetFlash leaves out an unused float).
//   ctor FUN_004e08b0 (the INI_Reader is not read), dtor FUN_004e0cd0
//   (scalar deleting FUN_004e0bf0). Factory: the static HUDFACTORY<HUD_Target> DAT_00674aa8
//   ("Target"; XC LAB_004e0880 -> FUN_004e5680, atexit LAB_004e08a0), Create FUN_004e56f0.
//   vftables: HUDItem face 0x005d896c (17), WinControl 0x005d88b4 (45), IDataViewOwner
//   0x005d88a4, ButtonMover 0x005d8898, Handler 0x005d8890, ButtonScaler 0x005d89b4.
// Overrides: HUDItem 0 dtor, 12 FUN_004e2fe0, 13 FUN_004e1930, 14 FUN_004e3c90,
//   15 FUN_004e3f80, 16 FUN_004e4690; WinControl 9 FUN_004e0ee0 Create, 11 FUN_004e1c20
//   Update, 13 FUN_004e1bb0 Draw, 19 FUN_004e4af0 MouseEvent, 42 FUN_004e19e0 SetProperty;
//   mover 0 FUN_004e3320; handler FUN_004e2970; scaler 0 FUN_004e3480.
// -------------------------------------------------------------------------------------------
class CHUDTarget : public CHUDTargetBase, public CButtonScaler
{
public:
    // FUN_004e08b0
    explicit CHUDTarget(INIReader& reader);
    // FUN_004e0cd0
    ~CHUDTarget() override;

    // --- HUDItem face ---
    // FUN_004e2fe0 -- start the open (mover) or the close (scaler) animation.
    void ToggleExpanded() override;
    // FUN_004e1930 -- SetProperty(1, bHide, 0) on the expanded-view controls.
    void HideExpandedControls(bool hide) override;
    // FUN_004e3c90 -- the wireframe target view (drawn right after m_ViewPanel).
    void DrawViewObject() override;
    // FUN_004e3f80 -- the target / sub-target name labels.
    void UpdateLabels() override;
    // FUN_004e4690 -- the view object changed.
    void OnViewObjectChanged() override;

    // --- WinControl face ---
    // FUN_004e0ee0
    bool Create(CWin3D* newParent, void* data) override;
    // FUN_004e1c20
    void Update() override;
    // FUN_004e1bb0
    void Draw() override;
    // FUN_004e4af0
    bool MouseEvent(Win3DMouseEvent const* event) override;
    // FUN_004e19e0
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // --- ButtonMover / ButtonScaler faces ---
    // FUN_004e3320
    void OnMoveFinished() override;
    // FUN_004e3480
    void OnScaleFinished() override;

    // --- Event::Handler ---
    // FUN_004e2970
    bool OnEvent(unsigned msgID) override;

    // FUN_004e5460. Caller: HUD_ContactList.
    void SetMode(int newMode);
    // FUN_004e5470 -- bRaw: Mode; else Mode while expanded and neither animation runs,
    // otherwise 3. Callers: HUD_ContactList.
    int GetMode(bool raw);
    // FUN_004e54c0 -- start a cargo scan of the player's target (see .cpp).
    void OpenScanner();

private:
    // FUN_004e22b0
    void UpdateButtons(bool full);
    // FUN_004e27e0
    void UpdateTradeButton();
    // FUN_004e3bd0 -- keep the player ship's target valid; returns CShip::get_target.
    IObjRW* SyncPlayerTarget();
    // FUN_004e4ba0 / FUN_004e4cc0
    void SelectNextSubTarget();
    void SelectPreviousSubTarget();
    // FUN_004e4dd0 -- refill Map with the view object's live groups and equipment; returns its
    // size. Map is always &m_SubTargets.
    int RebuildSubTargets(std::map<unsigned short, long>* map);
    // FUN_004e49c0 -- the name of the flashing sub-target into Out (0x80 wide chars).
    void GetSubTargetName(wchar_t* out);
    // FUN_004e4f70 -- the next hardpoint of m_HardpointNames projected to the screen.
    void NextHardpointScreenPos(Vector* outScreen);
    // FUN_004e50d0 -- the scan sweep across the hardpoints while NN_Scanner is up.
    void DrawScanSweep();

public:
    void AddHardpointName(char const* name) { m_HardpointNames.push_back(std::string(name)); }

private:
    CNNTextControl* m_ShipName;               // +0x4fc (retail +0x500) "TargetShipName"
    CNNTextControl* m_SubtargetName;          // +0x500 (retail +0x504) "m_SubtargetName"
    CWinControl* m_ScanButton;                // +0x504 (retail +0x508) "TargetScanButton"
    CWinControl* m_TractorButton;             // +0x508 (retail +0x50c) "TargetTractorButton"
    CWinControl* m_TradeButton;               // +0x50c (retail +0x510) "TargetTradeButton"
    CWinControl* m_PreviousButton;            // +0x510 (retail +0x514) "TargetPreviousButton"
    CWinControl* m_NextButton;                // +0x514 (retail +0x518) "TargetNextButton"
    CWinControl* m_CommButton;                // +0x518 (retail +0x51c) "TargetCommButton"
    CWinControl* m_RequestGroupButton;        // +0x51c (retail +0x520) "TargetRequestGroupButton"
    CWinControl* m_CloseButton;               // +0x520 (retail +0x524) "TargetCloseButton" (the ctor leaves it)
    // +0x524 (retail +0x528) one StyleNode(0x3ea8) + ids 0x60070 (Create). Retail builds and
    // frees the list inline; the port uses Common's ctor / dtor, same effect.
    RenderDisplayList m_StyleList;
    HUDSubTargetFlash m_SubTargetFlash;     // +0x530 (retail +0x534)
    float m_LabelRefreshTimer;               // +0x550 (retail +0x558) counts to 1.0f (FUN_004e22b0)
    unsigned char m_HadViewObject;          // +0x554 (retail +0x55c)
    std::map<unsigned short, long> m_SubTargets; // +0x558 (retail +0x560) sub id -> root instance (FUN_004e4dd0)
    // The port's std::map is 8 bytes smaller than retail's, so from here on the members sit 16
    // below retail.
    int m_SubTargetCursor;                   // +0x564 (retail +0x574)
    int m_SubTargetCount;                    // +0x568 (retail +0x578)
    std::vector<std::string> m_HardpointNames; // +0x56c (retail +0x57c) (OnViewObjectChanged's hardpoint walk)
    int m_HardpointCount;                    // +0x57c (retail +0x58c)
    int m_HardpointCursor;                   // +0x580 (retail +0x590)
    unsigned char m_ScannerOpen;            // +0x584 (retail +0x594)
    Vector m_SweepFrom;                    // +0x588 (retail +0x598)
    Vector m_SweepTo;                      // +0x594 (retail +0x5a4)
    float m_SweepTime;                       // +0x5a0 (retail +0x5b0)
    unsigned char m_SweepRestart;           // +0x5a4 (retail +0x5b4)
    Vector m_SweepTrail[10];                 // +0x5a8 (retail +0x5b8)
    int m_SweepTrailCount;                   // +0x620 (retail +0x630)
    CWinControl* m_MinimizedFrame;            // +0x624 (retail +0x634) "TargetMinimizedFrame"
    CWinControl* m_ContactListButton;         // +0x628 (retail +0x638) "SwitchToContactList"
    CWinControl* m_TargetButton;              // +0x62c (retail +0x63c) "SwitchToTarget"
    CWinControl* m_NextEnemyButton;           // +0x630 (retail +0x640) "m_NextEnemyButton"
    CWinControl* m_FormationButton;           // +0x634 (retail +0x644) "FormationList"
    int m_Mode;                              // +0x638 (retail +0x648) TargetPanelMode
    int m_ShownMode;                         // +0x63c (retail +0x64c)
    unsigned char m_FormationAvailable;     // +0x640 (retail +0x650)
    CWinControl* m_RankText;                  // +0x644 (retail +0x654) "TargetRankText"
    float m_ShownRank;                       // +0x648 (retail +0x658) -1.0f
    float m_Rank;                            // +0x64c (retail +0x65c)
    unsigned char m_ClearPlayerTarget;      // +0x650 (retail +0x660) set when the new target is not attackable
    IFont* m_SmallFont;                      // +0x654 (retail +0x664) "HudSmall"
    IFont* m_PlayerNameFont;                 // +0x658 (retail +0x668) "PlayerName"
    unsigned char m_FirstUpdate;            // +0x65c (retail +0x66c)

private:
    CHUDTarget(CHUDTarget const&) = delete;
    CHUDTarget& operator=(CHUDTarget const&) = delete;
};
