// The target panel (CHUDTarget, the [Target] section of hud.ini) and the sub-target flash
// bracket it draws on its 3D view.
//
// Retail: freelancer.exe, Client\space\HUD_Target.cpp.

#pragma once

#include "HUDTargetBase.h"
#include "Common/RenderDisplayList.h"

// The bracket CHUDTarget draws round the sub-target on the target view, flashing for
// m_Duration seconds after the sub-target changes.
struct HUDSubTargetFlash
{
    unsigned short SubID;
private:
    float m_Timer;              // counts down from m_Duration
    float m_Duration;
    float m_BaseSize;
    // The original has a float here that the constructor sets to 32.0f; nothing reads it.
    float m_CornerFrac;
    float m_TickFrac;
    float m_TickLenFrac;
    unsigned char m_Color[4];   // {0xff, 0, 0, 0xff}

public:
    HUDSubTargetFlash();


    // A new newSubID restarts the flash (m_Timer = m_Duration) and, unless it is
    // SUBOBJ_ID_NONE, plays UI_SOUND_HUD_SUBTARGET; then a positive m_Timer runs down by
    // deltaSeconds, clamped at 0.
    void Update(float deltaSeconds, unsigned short newSubID);

    // 2D overlay in the camera's viewport: screenPos is rounded in place, then
    // (while flashing) two wider dimmed brackets and finally the m_Color bracket.
    void Draw(CSpaceCamera* camera, float* screenPos) const;

    // The bracket: 56 GL_LINES vertices round screenPos with half-size
    // halfSize (see .cpp).
    void DrawBracket(float const* screenPos, float halfSize) const;
};

// Set once a trade request went to the server, cleared when the request is withdrawn and by
// the IClient trade handlers (ClientExports.cpp). Defined in HUDTarget.cpp.
extern unsigned char g_TradeRequested;

// CHUDTarget::m_Mode -- the view the expanded panel shows, one per switch button;
// GetMode(false) answers TARGET_PANEL_NOT_SHOWN while the panel is collapsed or animating.
enum TargetPanelMode : int
{
    TARGET_PANEL_CONTACT_LIST = 0,  // "SwitchToContactList"
    TARGET_PANEL_TARGET = 1,       // "SwitchToTarget"
    TARGET_PANEL_FORMATION = 2,    // "FormationList"
    TARGET_PANEL_NOT_SHOWN = 3,
};

// The target panel, the [Target] section of hud.ini: a 3D view of the player's target with its
// name, sub-target and action buttons, and the switches to the contact and formation lists. The
// constructor does not read the INI reader.
// Retail: freelancer.exe, class HUD_Target.
class CHUDTarget : public CHUDTargetBase, public CButtonScaler
{
public:
    explicit CHUDTarget(INIReader& reader);
    ~CHUDTarget() override;

    // --- HUDItem face ---
    // Start the open (mover) or the close (scaler) animation.
    void ToggleExpanded() override;
    // WIN_PROP_HIDE on the expanded-view controls.
    void HideExpandedControls(bool hide) override;
    // The wireframe target view (drawn right after m_ViewPanel).
    void DrawViewObject() override;
    // The target / sub-target name labels.
    void UpdateLabels() override;
    // The view object changed.
    void OnViewObjectChanged() override;

    // --- WinControl face ---
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    bool MouseEvent(Win3DMouseEvent const* event) override;
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // --- CButtonMover / CButtonScaler faces ---
    void OnMoveFinished() override;
    void OnScaleFinished() override;

    // --- Event::Handler ---
    bool OnEvent(unsigned msgID) override;

    // Caller: CHUD_ContactList.
    void SetMode(int newMode);
    // raw: m_Mode; else m_Mode while expanded and neither animation runs,
    // otherwise TARGET_PANEL_NOT_SHOWN. Callers: CHUD_ContactList.
    int GetMode(bool raw);
    // Start a cargo scan of the player's target (see .cpp).
    void OpenScanner();

private:
    void UpdateButtons(bool full);
    void UpdateTradeButton();
    // Keep the player ship's target valid; returns CShip::GetTarget.
    IObjRW* SyncPlayerTarget();
    void SelectNextSubTarget();
    void SelectPreviousSubTarget();
    // Refill map with the view object's live groups and equipment; returns its
    // size. map is always &m_SubTargets.
    int RebuildSubTargets(std::map<unsigned short, long>* map);
    // The name of the flashing sub-target into out (0x80 wide chars).
    void GetSubTargetName(wchar_t* out);
    // The next hardpoint of m_HardpointNames projected to the screen.
    void NextHardpointScreenPos(Vector* outScreen);
    // The scan sweep across the hardpoints while NN_Scanner is up.
    void DrawScanSweep();

public:
    void AddHardpointName(char const* name) { m_HardpointNames.push_back(std::string(name)); }

private:
    CNNTextControl* m_ShipName;               // "TargetShipName"
    CNNTextControl* m_SubtargetName;          // "SubtargetName"
    CWinControl* m_ScanButton;                // "TargetScanButton"
    CWinControl* m_TractorButton;             // "TargetTractorButton"
    CWinControl* m_TradeButton;               // "TargetTradeButton"
    CWinControl* m_PreviousButton;            // "TargetPreviousButton"
    CWinControl* m_NextButton;                // "TargetNextButton"
    CWinControl* m_CommButton;                // "TargetCommButton"
    CWinControl* m_RequestGroupButton;        // "TargetRequestGroupButton"
    CWinControl* m_CloseButton;               // "TargetCloseButton" (the ctor leaves it)
    // One CStyleNode(TEXT_STYLE_NOTICE) and the IDS_TRADE_REQUEST_SENT_TO text (Create): the
    // start of the trade-request chat line.
    RenderDisplayList m_StyleList;
    HUDSubTargetFlash m_SubTargetFlash;
    float m_LabelRefreshTimer;               // counts to 1.0f (UpdateButtons)
    unsigned char m_HadViewObject;
    std::map<unsigned short, long> m_SubTargets; // sub id -> root instance (RebuildSubTargets)
    int m_SubTargetCursor;
    int m_SubTargetCount;
    std::vector<std::string> m_HardpointNames; // OnViewObjectChanged's hardpoint walk
    int m_HardpointCount;
    int m_HardpointCursor;
    unsigned char m_ScannerOpen;
    Vector m_SweepFrom;
    Vector m_SweepTo;
    float m_SweepTime;
    unsigned char m_SweepRestart;
    Vector m_SweepTrail[10];
    int m_SweepTrailCount;
    CWinControl* m_MinimizedFrame;            // "TargetMinimizedFrame"
    CWinControl* m_ContactListButton;         // "SwitchToContactList"
    CWinControl* m_TargetButton;              // "SwitchToTarget"
    CWinControl* m_NextEnemyButton;           // "NextEnemyButton"
    CWinControl* m_FormationButton;           // "FormationList"
    int m_Mode;                              // TargetPanelMode
    int m_ShownMode;
    unsigned char m_FormationAvailable;
    CWinControl* m_RankText;                  // "TargetRankText"
    float m_ShownRank;
    float m_Rank;
    unsigned char m_ClearPlayerTarget;      // set when the new view object is hostile to the player
    IFont* m_SmallFont;                      // "HudSmall"
    IFont* m_PlayerNameFont;                 // "PlayerName"
    unsigned char m_FirstUpdate;

private:
    CHUDTarget(CHUDTarget const&) = delete;
    CHUDTarget& operator=(CHUDTarget const&) = delete;
};
