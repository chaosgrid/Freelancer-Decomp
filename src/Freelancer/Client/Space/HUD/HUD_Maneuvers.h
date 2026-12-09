// HUD_Maneuvers / [Maneuvers]: the maneuver bar at the top of the screen: four maneuver buttons
// from hud.ini (FreeFlight, Goto, Dock, Formation), the frame behind them, the tab under the
// selected one and the cruise button. Also the handler of the maneuver key commands (strafe,
// brake, cruise, engine kill, throttle, trail distance, cancel).
//
// Retail: freelancer.exe, class HUD_Maneuvers.

#pragma once

// RTTI HUD_Maneuvers : HUDItem @0, WinControl @0x38 (IDataViewOwner @0xb4), Event::Handler
// @0x364, IObjAffect::RequestCB @0x368. Size 0x3ec (HUDFACTORY Create FUN_004d9a00 is
// operator new(0x3ec) + FUN_004d75e0).
// vftables:
//   HUDItem face 0x005d8310 -- only slot 0 overridden (FUN_004d7a50, scalar deleting dtor
//     around FUN_004d7a70).
//   WinControl face 0x005d8344 -- overrides 0 LAB_004da0c0 (thunk, ECX -= 0x38), 4 LAB_004d9820
//     HitTest, 9 FUN_004d7b50 Create, 11 LAB_004d85c0 Update, 12 FUN_004d8570 UpdateInactive,
//     13 LAB_004d8690 Draw, 42 LAB_004d8da0 SetProperty.
//   Event::Handler 0x005d82fc -- slot 0 LAB_004d7f60 OnEvent.
//   IObjAffect::RequestCB 0x005d82f4 -- slot 0 LAB_004d9410 OnResult.
//
// Factory: the static HUDFACTORY<HUD_Maneuvers> DAT_00674a1c ("Maneuvers"; XC entry
// LAB_004d7570, ctor FUN_004d9990, atexit LAB_004d7590 -> FUN_004cf010), vftable 0x005d8470.
//
// DAT_00674a58 is the one instance (set by the ctor, cleared by the dtor). Outside this file it
// is read by NNGroupControl.cpp (RequestManeuver(0x13, 0) when the player's behaviour is 0xa,
// formation) and by FUN_004c7cb0, which passes it to the no-op 0x0053e4a0.

#include "Interface/EventHandler.h"
#include "HUD.h"
#include "Interface/WinControl.h"

#include "Common/IObjInspectImpl.h"   // IObjAffect::RequestCB
#include "Common/FixedString.h"

#include <vector>

class INIReader;
struct ButtonMontageTile; // ButtonMontage.h

// FUN_004d9ca0 (thiscall on the table) -- the first entry of a {name, value} table whose name
// is non-null and stricmp-equal to Name: *OutValue = its value, true; none of the first Count
// entries: false, *OutValue untouched. Callers: the HUD_Maneuvers ctor (table DAT_00612638)
// and NavBar.cpp (the IDS_HOTSPOT table DAT_00610c80).
struct HUDNamedValue
{
    char const* Name;   // +0x00
    int Value;          // +0x04

    bool Lookup(char const* name, int* outValue, unsigned count) const;
};

// One [Maneuvers] "maneuver" line (0x148 bytes, vector element of HUD_Maneuvers +0x37c):
//   maneuver = <behaviour name>, <tooltip ids>, <ids>, <mesh>, <gray mesh>
struct HUDManeuver
{
    FixedString<32> Name;              // +0x000 value 0
    FixedString<128> Mesh;             // +0x024 value 3
    FixedString<128> GrayMesh;         // +0x0a8 value 4 (hovered / selected / unavailable)
    int ToolTipIDs;                // +0x12c value 1 (ftol) -- the button's tooltip
    int IDs2;                      // +0x130 value 2 (ftol) -- not read in this file
    int CommandID;                 // +0x134 key command of the button (Dock 0x79, Goto 0x7a,
                                   //        Formation 0x7f, FreeFlight 0xc6; else 0)
    int BehaviorID;                // +0x138 BehaviorTypes::get_behavior_id(Name)
    unsigned char Selected;       // +0x13c written by UpdateButtons, not read in this file
    ButtonMontageTile* MontageTile;     // +0x140 FUN_0055a360(Mesh)
    ButtonMontageTile* GrayMontageTile; // +0x144 FUN_0055a360(grayMesh)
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
    // FUN_004d75e0 (thiscall, RET 4) -- the "maneuver" lines of the reader's section.
    explicit CHUD_Maneuvers(INIReader& reader);
    // FUN_004d7a70 (scalar deleting FUN_004d7a50; WinControl-face thunk LAB_004da0c0)
    ~CHUD_Maneuvers() override;

    // WinControl slot 4 LAB_004d9820 (RET 4) -- WinControl's hit test, else the tab's box.
    bool HitTest(Vector const* ray) override;
    // WinControl slot 9 FUN_004d7b50 (RET 8) -- frame, four buttons, tab, cruise button, the
    // 24 key commands.
    bool Create(CWin3D* newParent, void* data) override;
    // WinControl slot 11 LAB_004d85c0 -- the throttle ramp, then UpdateButtons or hide.
    void Update() override;
    // WinControl slot 12 FUN_004d8570 -- the show half, then the inactive child walk.
    void UpdateInactive() override;
    // WinControl slot 13 LAB_004d8690 -- with "autohide_maneuver_bar" only under the mouse.
    void Draw() override;
    // WinControl slot 42 LAB_004d8da0 (RET 0xc) -- 0x26 (a child button clicked).
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // Event::Handler slot 0 LAB_004d7f60 (RET 4).
    bool OnEvent(unsigned msgID) override;

    // IObjAffect::RequestCB slot 0 LAB_004d9410 (RET 0xc) -- the formation request's answer.
    bool OnResult(int requestType, int response, int arg3) override;

    // FUN_004d8e20 (thiscall, RET 8) -- put the player ship on behaviour BehaviorId (a
    // directive through IBehaviorManager::set_current_directive) and tell the server
    // (IServer::SetManeuver). Callers: OnEvent 0x83 / 0xf, OnResult, ActivateManeuver and
    // NNGroupControl.cpp.
    bool RequestManeuver(int behaviorID, bool flag);
    // FUN_004d9470 (thiscall, RET 4) -- a maneuver button or its key.
    void ActivateManeuver(HUDManeuver* maneuver);
    // FUN_004d88f0 (thiscall) -- mesh, colour, selection and position of the four buttons.
    void UpdateButtons();
    // FUN_004d8bf0 (thiscall, RET 4) -- the tab and the cruise button for BehaviorId.
    void UpdateTabAndCruise(int behaviorID);
    // FUN_004d95b0 (thiscall, RET 4) -- the frame mesh for Count buttons (-1: count them).
    void SetFrameButtonCount(int count);
    // FUN_004d9750 (thiscall; `this` not read) -- the ship's target is a trade-lane ring (type
    // bit 0x80) whose shield is down.
    bool IsTargetTradeLaneDisrupted();

private:
    // Member offsets in the comments are the original's; the port leaves out the unused members noted below.
    CWinControl* m_Buttons[4];              // +0x36c "ManeuverButton0..3"
    std::vector<HUDManeuver> m_Maneuvers; // +0x37c (VC6: +0x380 first, +0x384 last, +0x388 end)
    FormationRequestState m_FormationState; // +0x38c
    BaseWatcher m_FormationTarget;         // +0x390
    // The original has three floats here (+0x398) that the constructor sets to
    // {0.039f, 0.039f, 0.0f}; nothing reads them.
    // The original has two ints here (+0x3a4, +0x3a8) that the constructor and
    // ActivateManeuver() set to -1; nothing reads them.
    float m_TrailDistance;                 // +0x3ac 100; commands 0x81 / 0x82 in [20, 2000]
    float m_TrailField14;                  // +0x3b0 0; DirectiveTrailOp +0x14
    int m_FrameButtonCount;                // +0x3b4 SetFrameButtonCount's last count
    CWinControl* m_Frame;                   // +0x3b8 "ManeuverFrame"
    CWinControl* m_Tab;                     // +0x3bc "ManeuverTab"
    int m_TabMeshReset;                   // +0x3c0 1 once the tab carries CITY_maneuvertab1
    CWinControl* m_CruiseButton;            // +0x3c4 "ManeuverCruiseButton"
    // The original has an int here (+0x3c8) that the constructor sets to 0x13; nothing reads it.
    // The original has two bytes here (+0x3cc, +0x3cd) that the constructor zeroes; nothing reads
    // them.
    Vector m_FrameHalfExtents;             // +0x3d0
    Vector m_TabHalfExtents;               // +0x3dc
    float m_ThrottleRate;                  // +0x3e8 commands 0x43 / 0x44: +1 / -1 / 0

private:
    CHUD_Maneuvers(CHUD_Maneuvers const&) = delete;
    CHUD_Maneuvers& operator=(CHUD_Maneuvers const&) = delete;
};

// DAT_00674a58 -- the live HUD_Maneuvers, or null.
CHUD_Maneuvers* GetHUDManeuvers();
