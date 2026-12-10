// The NeuroNet bar of the in-game screens: the row of NeuroNet icons (nav map, inventory, mission
// log, player info, help and, in multiplayer, chat and group) that slide out and open their
// panel window.
//
// One instance at a time: the constructor stores it in g_NNMainButton (NNModal.h), the
// destructor clears it. NNSystemInit makes it through the WinFactory and NNSystemShutdown
// destroys it.
//
// Panel ids are the HUD command ids the buttons post: USER_NAV_MAP, USER_INVENTORY,
// USER_STORY_STAR (mission log), USER_PLAYER_STATS (player info), USER_HELP, USER_CHAT_WINDOW
// and USER_GROUP_WINDOW. Every per-panel table is indexed by a slot: USER_INVENTORY 1,
// USER_STORY_STAR 2, USER_PLAYER_STATS 3, USER_HELP 4, USER_CHAT_WINDOW 5, USER_GROUP_WINDOW 6,
// anything else (the nav map) 0.
//
// Retail: freelancer.exe, Client\nn\NN_MainButton.cpp, class NN_MainButton.

#pragma once

#include "Interface/Controls/ButtonMover.h"
#include "Interface/EventHandler.h"
#include "Interface/WinControl.h"

// CNNMainButton::SetGroupButtonMesh's argument: the group button's icon mesh.
enum GroupButtonMesh
{
    GROUP_BUTTON_MESH_REQUEST = 0,       // NN_request.3db, the plain icon
    GROUP_BUTTON_MESH_TRADE_REQUEST = 1,  // NN_traderequest.3db
    GROUP_BUTTON_MESH_GROUP_REQUEST = 2   // NN_grouprequest.3db
};

// retail: NN_MainButton
class CNNMainButton : public CWinControl, public CEventHandler, public CButtonMover, public CButtonScaler
{
public:
    // Also sets g_NNMainButton.
    CNNMainButton();
    // Clears g_NNMainButton when it is this.
    ~CNNMainButton() override;

    // --- CWinControl / CWin3D overrides ---
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    // WIN_NOTIFY_TOOL_TIP is swallowed (returns 1) while either animation runs; everything else
    // goes to CWinControl's SetProperty.
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // --- CEventHandler ---
    bool OnEvent(unsigned msgID) override;

    // --- CButtonMover / CButtonScaler ---
    // A slide finished.
    void OnMoveFinished() override;
    // A scale finished.
    void OnScaleFinished() override;

    // m_PanelOrigin[slot(panelID)] = origin.
    void SetPanelOrigin(int panelID, Vector const* origin);
    // m_Buttons[slot(panelID)].
    CWinControl* GetPanelButton(int panelID) const;
    // Slide button out and open panel panelID.
    void OpenPanel(CWinControl* button, int panelID);
    // Drop the open button at once (no animation) and snap the mover.
    void ResetPanel();
    // Close the open panel (its window gets WIN_MSG_HIDE, the background shrinks).
    void ClosePanel();
    // Rebuild "m_ScaledBackground" for the open panel at scale.
    void MakeScaledBackground(float scale);
    bool HasActivePanel() const;
    // The group button pair's colour override (red while alert).
    void SetGroupButtonAlert(bool alert);
    // The group button pair's mesh (GroupButtonMesh).
    void SetGroupButtonMesh(int mode);
    // Delete "m_ScaledBackground".
    void FreeScaledBackground();
    void SetInfoCardLayout();
    // Write / read m_ForceMissionLog.
    void SetForceMissionLog(bool force);
    bool GetForceMissionLog() const;

    CWinControl* GetOpenButton() const { return m_OpenButton; }
    CWinControl* GetClosingButton() const { return m_ClosingButton; }

private:
    CWinControl* m_NavmapButton;
    CWinControl* m_InventoryButton;
    CWinControl* m_MissionLogButton;
    CWinControl* m_PlayerInfoButton;
    CWinControl* m_ChatButton;          // multiplayer only
    CWinControl* m_GroupButton;         // multiplayer only
    CWinControl* m_HelpButton;
    CWinControl* m_NavmapRoot;
    CWinControl* m_InventoryRoot;
    CWinControl* m_MissionLogRoot;
    CWinControl* m_PlayerInfoRoot;
    CWinControl* m_ChatRoot;            // multiplayer only
    CWinControl* m_GroupRoot;           // multiplayer only
    CWinControl* m_HelpRoot;
    CWinControl* m_OpenButton;
    int m_OpenPanelID;
    int m_SavedToolTipIDs;
    CWinControl* m_Background;
    CWinControl* m_Buttons[7];
    CWinControl* m_Roots[7];
    Vector m_OpenTarget[7];
    Vector m_PanelOrigin[7];
    float m_PanelScale[7];
    Vector m_BackgroundPosition[7];
    CWinControl* m_ScaledBackground;
    CWinControl* m_ClosingButton;
    int m_ClosingPanelID;
    int m_ClosingToolTipIDs;
    Vector m_ClosingStart;
    CWinControl* m_QueuedButton;
    int m_QueuedPanelID;
    // The panels open onto the inventory info-card layout (SetInfoCardLayout sets it for
    // CNNInventory; the scaler's open branch clears it).
    unsigned char m_InfoCardLayout;
    // Set when the inventory button is clicked while it is open and "NN_Dealer" exists; Update
    // posts USER_INVENTORY once the dealer window is gone and nothing animates.
    unsigned char m_InventoryAfterDealer;
    // Set when a button is clicked while "NN_Dealer" exists and an animation runs; Update posts
    // USER_INVENTORY once the animation settles while the dealer is still there.
    unsigned char m_InventoryWithDealer;
    // Set by the story star through SetForceMissionLog: in multiplayer Update opens the mission
    // log itself while no panel is open; Draw keeps drawing under the letterbox.
    unsigned char m_ForceMissionLog;

private:
    // A root is lit while its button is the open or the closing one.
    void UpdateRootHighlights();

    CNNMainButton(CNNMainButton const&) = delete;
    CNNMainButton& operator=(CNNMainButton const&) = delete;
};

// While set, CNNMainButton's Draw does not auto-close the open panel when the HUD stops picking
// and NN_Exit's Create does not close it. The base room states write it (RoomControl.cpp), and
// the story star sets and clears it.
extern unsigned char g_NNKeepPanelOpen;
