// The target panel (HUD_Target, the [Target] section of hud.ini) and the sub-target flash bracket
// it draws on its 3D view. Includes hud_target_base.h, the declarations of HUD_Target_Base.
//
// Retail: freelancer.exe, Client\Space\HUD_Target.cpp.

#pragma once

#include "Space/HUD/hud_target_base.h"

// -------------------------------------------------------------------------------------------
// FHudSubTargetFlash -- HUD_Target +0x534 (0x24 bytes): the bracket drawn round the sub-target
// on the target view, flashing for Duration seconds after the sub-target changes.
// -------------------------------------------------------------------------------------------
struct FHudSubTargetFlash
{
    unsigned short SubId;     // +0x00
    unsigned char Pad02[2];
    float Timer;              // +0x04  counts down from Duration
    float Duration;           // +0x08  0.6f
    float BaseSize;           // +0x0c  16.0f
    float Field10;            // +0x10  32.0f, never read
    float CornerFrac;         // +0x14  0.227f
    float TickFrac;           // +0x18  0.2727f
    float TickLenFrac;        // +0x1c  0.3636f
    unsigned char Color[4];   // +0x20  {0xff, 0, 0, 0xff}

    // FUN_004dfbd0
    FHudSubTargetFlash();

    // FUN_004dfc40 -- a new SubId restarts the flash (Timer = Duration) and, unless it is
    // SUBOBJ_ID_NONE, plays UI sound slot 0x18; then a positive Timer runs down by
    // DeltaSeconds, clamped at 0.
    void Update(float DeltaSeconds, unsigned short NewSubId);

    // FUN_004e04f0 -- 2D overlay in Camera's viewport: ScreenPos is rounded in place, then
    // (while flashing) two wider dimmed brackets and finally the Color bracket.
    void Draw(FSpaceCamera* Camera, float* ScreenPos) const;

    // FUN_004dfca0 -- the bracket: 56 GL_LINES vertices round ScreenPos with half-size
    // HalfSize (see .cpp).
    void DrawBracket(float const* ScreenPos, float HalfSize) const;
};

// DAT_00674b00 -- set once a trade request went to the server, cleared when the request is
// withdrawn and by the IClient trade handlers LAB_005a6070 (client_exports.cpp) and
// FUN_005a6200. Defined in hud_target.cpp.
extern unsigned char G_bTradeRequested;

// HudTarget::Mode -- the view the expanded panel shows, one per switch button; GetMode(false)
// answers kTargetPanelNotShown while the panel is collapsed or animating.
enum ETargetPanelMode : int
{
    kTargetPanelContactList = 0,  // "SwitchToContactList"
    kTargetPanelTarget = 1,       // "SwitchToTarget"
    kTargetPanelFormation = 2,    // "FormationList"
    kTargetPanelNotShown = 3,
};

// -------------------------------------------------------------------------------------------
// HudTarget -- retail HUD_Target (Client\Space\HUD_Target.cpp), the [Target] section of hud.ini.
//
// RTTI .?AUHUD_Target@@ : HUD_Target_Base @0, ButtonScaler @0x4e0. Size 0x670.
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
class HudTarget : public HudTargetBase, public ButtonScaler
{
public:
    // FUN_004e08b0
    explicit HudTarget(INI_Reader& Reader);
    // FUN_004e0cd0
    ~HudTarget() override;

    // --- HUDItem face ---
    // FUN_004e2fe0 -- start the open (mover) or the close (scaler) animation.
    void ToggleExpanded() override;
    // FUN_004e1930 -- SetProperty(1, bHide, 0) on the expanded-view controls.
    void HideExpandedControls(bool bHide) override;
    // FUN_004e3c90 -- the wireframe target view (drawn right after ViewPanel).
    void DrawViewObject() override;
    // FUN_004e3f80 -- the target / sub-target name labels.
    void UpdateLabels() override;
    // FUN_004e4690 -- the view object changed.
    void OnViewObjectChanged() override;

    // --- WinControl face ---
    // FUN_004e0ee0
    bool Create(Win3D* NewParent, void* Data) override;
    // FUN_004e1c20
    void Update() override;
    // FUN_004e1bb0
    void Draw() override;
    // FUN_004e4af0
    bool MouseEvent(FWin3DMouseEvent const* Event) override;
    // FUN_004e19e0
    intptr_t SetProperty(int Msg, uintptr_t A, uintptr_t B) override;

    // --- ButtonMover / ButtonScaler faces ---
    // FUN_004e3320
    void OnMoveFinished() override;
    // FUN_004e3480
    void OnScaleFinished() override;

    // --- Event::Handler ---
    // FUN_004e2970
    bool OnEvent(unsigned MsgId) override;

    // FUN_004e5460. Caller: HUD_ContactList.
    void SetMode(int NewMode);
    // FUN_004e5470 -- bRaw: Mode; else Mode while expanded and neither animation runs,
    // otherwise 3. Callers: HUD_ContactList.
    int GetMode(bool bRaw);
    // FUN_004e54c0 -- start a cargo scan of the player's target (see .cpp).
    void OpenScanner();

private:
    // FUN_004e22b0
    void UpdateButtons(bool bFull);
    // FUN_004e27e0
    void UpdateTradeButton();
    // FUN_004e3bd0 -- keep the player ship's target valid; returns CShip::get_target.
    IObjRW* SyncPlayerTarget();
    // FUN_004e4ba0 / FUN_004e4cc0
    void SelectNextSubTarget();
    void SelectPreviousSubTarget();
    // FUN_004e4dd0 -- refill Map with the view object's live groups and equipment; returns its
    // size. Map is always &SubTargets.
    int RebuildSubTargets(std::map<unsigned short, long>* Map);
    // FUN_004e49c0 -- the name of the flashing sub-target into Out (0x80 wide chars).
    void GetSubTargetName(wchar_t* Out);
    // FUN_004e4f70 -- the next hardpoint of HardpointNames projected to the screen.
    void NextHardpointScreenPos(Vector* OutScreen);
    // FUN_004e50d0 -- the scan sweep across the hardpoints while NN_Scanner is up.
    void DrawScanSweep();

public:
    NnTextControl* ShipName;               // +0x500 "TargetShipName"
    NnTextControl* SubtargetName;          // +0x504 "SubtargetName"
    WinControl* ScanButton;                // +0x508 "TargetScanButton"
    WinControl* TractorButton;             // +0x50c "TargetTractorButton"
    WinControl* TradeButton;               // +0x510 "TargetTradeButton"
    WinControl* PreviousButton;            // +0x514 "TargetPreviousButton"
    WinControl* NextButton;                // +0x518 "TargetNextButton"
    WinControl* CommButton;                // +0x51c "TargetCommButton"
    WinControl* RequestGroupButton;        // +0x520 "TargetRequestGroupButton"
    WinControl* CloseButton;               // +0x524 "TargetCloseButton" (the ctor leaves it)
    // +0x528 one StyleNode(0x3ea8) + ids 0x60070 (Create). Retail builds and frees the list
    // inline; the port uses Common's ctor / dtor, same effect.
    RenderDisplayList StyleList;
    FHudSubTargetFlash SubTargetFlash;     // +0x534
    float LabelRefreshTimer;               // +0x558 counts to 1.0f (FUN_004e22b0)
    unsigned char bHadViewObject;          // +0x55c
    std::map<unsigned short, long> SubTargets; // +0x560 sub id -> root instance (FUN_004e4dd0)
    int SubTargetCursor;                   // +0x574
    int SubTargetCount;                    // +0x578
    std::vector<std::string> HardpointNames; // +0x57c (OnViewObjectChanged's hardpoint walk)
    int HardpointCount;                    // +0x58c
    int HardpointCursor;                   // +0x590
    unsigned char bScannerOpen;            // +0x594
    Vector SweepFrom;                    // +0x598
    Vector SweepTo;                      // +0x5a4
    float SweepTime;                       // +0x5b0
    unsigned char bSweepRestart;           // +0x5b4
    float SweepTrail[10][3];               // +0x5b8
    int SweepTrailCount;                   // +0x630
    WinControl* MinimizedFrame;            // +0x634 "TargetMinimizedFrame"
    WinControl* ContactListButton;         // +0x638 "SwitchToContactList"
    WinControl* TargetButton;              // +0x63c "SwitchToTarget"
    WinControl* NextEnemyButton;           // +0x640 "NextEnemyButton"
    WinControl* FormationButton;           // +0x644 "FormationList"
    int Mode;                              // +0x648 ETargetPanelMode
    int ShownMode;                         // +0x64c
    unsigned char bFormationAvailable;     // +0x650
    WinControl* RankText;                  // +0x654 "TargetRankText"
    float ShownRank;                       // +0x658 -1.0f
    float Rank;                            // +0x65c
    unsigned char bClearPlayerTarget;      // +0x660 set when the new target is not attackable
    IFont* SmallFont;                      // +0x664 "HudSmall"
    IFont* PlayerNameFont;                 // +0x668 "PlayerName"
    unsigned char bFirstUpdate;            // +0x66c

private:
    HudTarget(HudTarget const&) = delete;
    HudTarget& operator=(HudTarget const&) = delete;
};
