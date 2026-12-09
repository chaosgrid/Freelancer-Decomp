// CHUD_Maneuvers / [Maneuvers]: the maneuver bar at the top of the screen: four maneuver buttons
// from hud.ini (FreeFlight, Goto, Dock, Formation), the frame behind them, the tab under the
// selected one and the cruise button. Also the handler of the maneuver key commands (strafe,
// brake, cruise, engine kill, throttle, trail distance, cancel).
//
// Retail: freelancer.exe, class HUD_Maneuvers.

#pragma once

// The one instance is set by the constructor and cleared by the destructor. Outside this file
// NNGroupControl.cpp reads it (RequestManeuver(BEHAVIOR_FREE_FLIGHT, false) when the player's
// behaviour is BEHAVIOR_FORMATION), and one more site passes it to a no-op.

#include "Interface/EventHandler.h"
#include "HUD.h"
#include "Interface/WinControl.h"

#include "Common/IObjInspectImpl.h"
#include "Common/FixedString.h"

#include <vector>

class INIReader;
struct ButtonMontageTile; // ButtonMontage.h

// Lookup() finds the first entry of a {name, value} table whose name is non-null and
// stricmp-equal to name: *outValue = its value, true; none of the first count entries: false,
// *outValue untouched. Callers: the CHUD_Maneuvers constructor and NavBar.cpp (the IDS_HOTSPOT
// table).
struct HUDNamedValue
{
    char const* Name;
    int Value;

    bool Lookup(char const* name, int* outValue, unsigned count) const;
};

// One [Maneuvers] "maneuver" line (an element of CHUD_Maneuvers::m_Maneuvers):
//   maneuver = <behaviour name>, <tooltip ids>, <ids>, <mesh>, <gray mesh>
struct HUDManeuver
{
    FixedString<32> Name;              // value 0
    FixedString<128> Mesh;             // value 3
    FixedString<128> GrayMesh;         // value 4 (hovered / selected / unavailable)
    int ToolTipIDs;                // value 1 -- the button's tooltip
    int IDs2;                      // value 2 -- not read in this file
    // Key command of the button: USER_MANEUVER_DOCK, USER_MANEUVER_GOTO,
    // USER_MANEUVER_FORMATION or USER_MANEUVER_FREE_FLIGHT; else 0.
    int CommandID;
    int BehaviorID;                // BehaviorTypes::GetBehaviorID(Name)
    unsigned char Selected;       // written by UpdateButtons(), not read in this file
    ButtonMontageTile* MontageTile;     // FindButtonMontageTile(Mesh)
    ButtonMontageTile* GrayMontageTile; // FindButtonMontageTile(GrayMesh)
};

// CHUD_Maneuvers::m_FormationState: the player ship's formation request.
enum FormationRequestState : int
{
    FORMATION_STATE_IDLE = 0,
    FORMATION_STATE_REQUESTED = 1,  // sent, no result yet
    FORMATION_STATE_ANSWERED = 2,   // the result 0 (formation asked again) or -1
    FORMATION_STATE_REFUSED = 3,    // any other result: the maneuver is dropped
};

// retail: HUD_Maneuvers
class CHUD_Maneuvers : public CHUDItem,
                      public CWinControl,
                      public CEventHandler,
                      public IObjAffect::CRequestCB
{
public:
    // The "maneuver" lines of the reader's section.
    explicit CHUD_Maneuvers(INIReader& reader);
    ~CHUD_Maneuvers() override;

    // CWinControl's hit test, else the tab's box.
    bool HitTest(Vector const* ray) override;
    // Frame, four buttons, tab, cruise button, the 24 key commands.
    bool Create(CWin3D* newParent, void* data) override;
    // The throttle ramp, then UpdateButtons() or hide.
    void Update() override;
    // The show half, then the inactive child walk.
    void UpdateInactive() override;
    // With "autohide_maneuver_bar" only under the mouse.
    void Draw() override;
    // WIN_NOTIFY_CLICK (a child button clicked).
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    bool OnEvent(unsigned msgID) override;

    // The formation request's answer.
    bool OnResult(int requestType, int response, int arg3) override;

    // Put the player ship on behaviour behaviorID (a
    // directive through IBehaviorManager::SetCurrentDirective()) and tell the server
    // (IServer::SetManeuver()). Callers: OnEvent() (corkscrew evade, cancel), OnResult(),
    // ActivateManeuver() and NNGroupControl.cpp.
    bool RequestManeuver(int behaviorID, bool flag);
    // A maneuver button or its key.
    void ActivateManeuver(HUDManeuver* maneuver);
    // Mesh, colour, selection and position of the four buttons.
    void UpdateButtons();
    // The tab and the cruise button for behaviorID.
    void UpdateTabAndCruise(int behaviorID);
    // The frame mesh for count buttons (-1: count them).
    void SetFrameButtonCount(int count);
    // The ship's target is a trade-lane ring whose shield is down. `this` is not read.
    bool IsTargetTradeLaneDisrupted();

private:
    // The port leaves out the unused members noted below.
    CWinControl* m_Buttons[4];              // "ManeuverButton0..3"
    std::vector<HUDManeuver> m_Maneuvers;
    FormationRequestState m_FormationState;
    BaseWatcher m_FormationTarget;
    // The original has three floats here that the constructor sets to
    // {0.039f, 0.039f, 0.0f}; nothing reads them.
    // The original has two ints here that the constructor and
    // ActivateManeuver() set to -1; nothing reads them.
    // 100; USER_MANEUVER_TRAIL_CLOSER / USER_MANEUVER_TRAIL_FARTHER keep it in [20, 2000].
    float m_TrailDistance;
    float m_TrailField14;                  // 0; CDirectiveTrailOp::Field14
    int m_FrameButtonCount;                // SetFrameButtonCount()'s last count
    CWinControl* m_Frame;                   // "ManeuverFrame"
    CWinControl* m_Tab;                     // "ManeuverTab"
    int m_TabMeshReset;                   // 1 once the tab carries CITY_maneuvertab1
    CWinControl* m_CruiseButton;            // "ManeuverCruiseButton"
    // The original has an int here that the constructor sets to 0x13; nothing reads it.
    // The original has two bytes here that the constructor zeroes; nothing reads them.
    Vector m_FrameHalfExtents;
    Vector m_TabHalfExtents;
    float m_ThrottleRate;                  // USER_INC_THROTTLE / USER_DEC_THROTTLE: +1 / -1 / 0

private:
    CHUD_Maneuvers(CHUD_Maneuvers const&) = delete;
    CHUD_Maneuvers& operator=(CHUD_Maneuvers const&) = delete;
};

// The live CHUD_Maneuvers, or null.
CHUD_Maneuvers* GetHUDManeuvers();
