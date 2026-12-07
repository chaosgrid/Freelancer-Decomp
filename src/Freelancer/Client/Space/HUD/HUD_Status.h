// Declarations of the player-status panel (HUD_Status) and the accessors of its one instance.
//
// Retail: freelancer.exe, Client\Space\HUD_Status.cpp.

#pragma once

#include "Interface/Controls/ButtonMover.h"
#include "Interface/EventHandler.h"
#include "HUD.h"
#include "HUDTarget.h"
#include "Interface/WinControl.h"

#include <string>
#include <vector>

class CEqObj;
class INIReader;

class CHUD_Status;
class CNNTextControl;

// DAT_00674aa0 -- the one HUD_Status, set by its ctor and cleared by its dtor. Readers do not
// test it for null.
CHUD_Status* GetHUDStatus();

// The bytes m_TurretView / m_RearView (retail +0x5b9 / +0x5ba) of DAT_00674aa0 (HUD_Steer::Render, the camera code at
// 0x00549e30..), read without a null test, as retail does.
bool HUDStatusIsTurretView();
bool HUDStatusIsRearView();

// -------------------------------------------------------------------------------------------
// HUD_Status / [Status] -- Client\Space\HUD_Status.cpp. The player-status panel.
//
// RTTI HUD_Status : HUD_Target_Base (HUDItem @0, WinControl @0x38, ButtonMover @0x364,
// Event::Handler @0x384) + ButtonScaler @0x4e0. Retail size 0x5ec (the port's object is 4
// bytes smaller, see CHUDTargetBase::m_ViewCamera). Create FUN_004de840 = operator new(0x5ec) +
// ctor FUN_004da170.
// vftables: HUDItem face 0x005d85bc (17 slots), WinControl face 0x005d8504 (45 slots),
// IDataViewOwner 0x005d84f4, ButtonMover 0x005d84e8, Handler 0x005d84e0, ButtonScaler
// 0x005d84d4.
//
// Retail overrides:
//   HUDItem   0 FUN_004da610 dtor (FUN_004da740), 5 LAB_004db0d0 SetTarget, 12 LAB_004dccf0,
//             13 LAB_004db120
//   WinControl 9 FUN_004da930 Create, 11 LAB_004db340 Update, 13 FUN_004db2c0 Draw,
//             19 LAB_004db8f0 MouseEvent, 42 FUN_004db1c0 SetProperty
//             (4 HitTest is HUD_Target_Base's LAB_004e7d20, inherited)
//   ButtonMover  0 LAB_004dcf80, ButtonScaler 0 LAB_004dd080
//   Handler   0 LAB_004dba50 OnEvent
// -------------------------------------------------------------------------------------------

// The heap caption at HUD_Status m_Caption (retail +0x5d0) (HUDWideText, the type HUDBuildObjectCaption fills),
// grown by FUN_004142a0. The ctor zeroes both words; the dtor frees the text and zeroes them
// again.
struct HUDStatusCaption : HUDWideText
{
    HUDStatusCaption();
    ~HUDStatusCaption();

private:
    HUDStatusCaption(HUDStatusCaption const&) = delete;
    HUDStatusCaption& operator=(HUDStatusCaption const&) = delete;
};

// One row of the status panel's weapon list (retail element 0x24 bytes, FUN_004dd9e0).
struct HUDStatusWeapon
{
    unsigned short SubID;   // +0x00 CEquip +0x08
    int AmmoCount;          // +0x04 CELauncher::GetAmmoCount (slot +0xa0)
    int IDsName;            // +0x08 the launcher archetype's ids_name (Root +0x14)
    unsigned char Active;  // +0x0c CEquip::IsActive (slot +0x04)
    std::string Hardpoint;  // +0x10 EquipDesc +0x08 (VC6 std::string, 0x10 bytes)
    int SortKey;            // +0x20 FUN_004dd730(Hardpoint): the DAT_00615240 row
};

// One entry of the hardpoint -> hp-type-row cache (retail element 0x14 bytes, FUN_004dd730).
struct HUDStatusHPRow
{
    std::string Hardpoint;  // +0x00 (VC6 std::string)
    int Row;                // +0x10
};

class CHUD_Status : public CHUDTargetBase, public CButtonScaler  // retail: HUD_Status
{
public:
    // FUN_004da170 (thiscall, RET 4) -- the reader is not read.
    explicit CHUD_Status(INIReader& reader);
    // FUN_004da740 (scalar deleting FUN_004da610)
    ~CHUD_Status() override;

    // HUDItem slot 5 LAB_004db0d0 (RET 4) -- HUDItem::SetTarget, the view object, and the
    // weapon groups' ship (DAT_00674c0c).
    void SetTarget(IObjRW* newTarget) override;
    // HUDItem slot 12 LAB_004dccf0 -- open (mover, then scaler) or close (scaler, then mover).
    void ToggleExpanded() override;
    // HUDItem slot 13 LAB_004db120 (RET 4) -- SetProperty(1, bHide, 0) on the weapon rows and
    // the scroll bar (while m_ShowWeaponList), then on m_ViewPanel and m_CloseButton.
    void HideExpandedControls(bool hide) override;

    // WinControl slot 19 LAB_004db8f0 (RET 4) -- a right click (-1, 2) on a sub-target toggles
    // that launcher.
    bool MouseEvent(Win3DMouseEvent const* event) override;
    // WinControl slot 42 FUN_004db1c0 (RET 0xc) -- close button, weapon-row clicks, the scroll
    // bar; everything goes on to HUD_Target_Base's FUN_004e7950 except the close button.
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // ButtonMover slot 0 LAB_004dcf80 / ButtonScaler slot 0 LAB_004dd080 -- the second and the
    // last stage of ToggleExpanded's open / close.
    void OnMoveFinished() override;
    void OnScaleFinished() override;

    // FUN_004db930 (thiscall, RET 4) -- toggle launcher SubId of the target (command 0x19), aim
    // it when it is an active gun, then store the current weapon group.
    void ToggleLauncher(unsigned short subID);

    // WinControl slot 9 FUN_004da930 (RET 8) -- build the panel's controls.
    bool Create(CWin3D* newParent, void* data) override;
    // WinControl slot 13 FUN_004db2c0
    void Draw() override;

    // FUN_004de0a0 (thiscall) -- rebuild Weapons, clamp m_WeaponTopRow and colour the visible
    // rows (the active launcher's colour, pulsed under the cursor). Called by Draw.
    void RefreshWeaponRows();

    // WinControl slot 11 LAB_004db340 (this = the WinControl face) -- the session-flag and
    // mouse-flight latches, the special-mode captions, HUD_Target_Base's update, then once a
    // second the ship-state bytes, the repair / battery counts, the loot button and the rows.
    void Update() override;

    // FUN_004dca20 (thiscall) -- show / hide and word the two special-mode captions for the
    // turret view, the rear view, mouse flight and the tradelane. Callers: Update, OnEvent.
    void UpdateSpecialModeCaptions();

    // FUN_004de2f0 (thiscall) -- the nanobot and shield-battery counts of the player's
    // DAT_00672960 list, capped at 999, into m_RepairCountText / m_BatteryCountText. Callers:
    // Update, OnEvent.
    void UpdateRepairBatteryCounts();

    // FUN_004de3a0 (thiscall; this is not read) -- true when the player ship, out of cruise
    // and of a tradelane with behaviour byte +0x168 set, has loot (bucket 7) within 1000 m
    // that it has cargo room for. Called by Update.
    bool IsLootInReach();

    // FUN_004ddeb0 (thiscall) -- RebuildWeaponList, clamp m_WeaponTopRow, fill and show up to 10
    // rows from it, size the scroll bar, hide the rest. Callers: Update, OnEvent.
    void ShowWeaponRows();

    // Event::Handler slot 0 LAB_004dba50 (this = the handler face at +0x384) -- the status
    // panel's commands: afterburner, auto-level / avoidance, the panel and list toggles, fire
    // weapon 1..10, select / fire / store weapon groups 1..6, missiles / torpedoes / cruise
    // disruptors, mines, countermeasures, nanobots, batteries and tractor-all. False while
    // there is no server, the HUD may not pick, or the player is not a ship; true otherwise
    // for every id of its switch.
    bool OnEvent(unsigned msgID) override;

    // The Mode of FireSeekerGuns.
    enum SeekerKind
    {
        SEEKER_MISSILE = 0,
        SEEKER_TORPEDO = 1,
        SEEKER_CRUISE_DISRUPTOR = 2
    };
    // FUN_004dd4e0 (thiscall, RET 4) -- fire the player's seeker-munition guns of one kind in a
    // single slot_34 call at the targetable-objects aim point: Mode 0 missiles (neither of the
    // others), 1 torpedoes (mounted on an hp of type 0x0a / 0x23 / 0x24), 2 cruise disruptors.
    // Callers: OnEvent 0xbc / 0xc0 / 0xc1.
    void FireSeekerGuns(int mode);

    // FUN_004dcc60 (thiscall, RET 4) -- fire weapon group Group at the aim point: every active
    // launcher (null id list) when Group is m_ActiveWeaponGroup, else the group's launchers.
    // Callers: OnEvent 0xac..0xb0.
    void FireWeaponGroup(int group);

    // FUN_004de4c0 (thiscall; this is not read) -- every loot within 1000 m, ordered by value
    // (volume 0 first, then nanobots / batteries, then by good price), handed to the ship's
    // tractor. Caller: OnEvent 0x6f.
    void TractorInAllLoot();

    // FUN_004dd9e0 (thiscall) -- rebuild Weapons from the player ship's launchers (mask 0xe0),
    // ordered by sortKey, then by hardpoint name (DACOM stricmp). Callers: Create,
    // ShowWeaponRows, RefreshWeaponRows.
    void RebuildWeaponList();

    // FUN_004dd730 (thiscall, RET 4) -- the DAT_00615240 row of the highest hp type the player
    // ship's archetype allows on Hardpoint; cached per name in m_HPRowCache. 0 when nothing fits.
    int FindHardpointRow(char const* hardpoint);

    unsigned char GetRearView() const { return m_RearView; }
    void SetRearView(unsigned char value) { m_RearView = value; }
    unsigned char GetTurretView() const { return m_TurretView; }
    void SetTurretView(unsigned char value) { m_TurretView = value; }

private:
    unsigned char m_PendingWeaponGroupInit;         // +0x4fc (retail +0x500) ctor 1
    // +0x500 (retail +0x504) ctor 0: the weapon group OnEvent 0x91..0x96 selected last. Firing
    // that group (FireWeaponGroup, OnEvent 0xab) fires every active launcher instead of the
    // group's list.
    int m_ActiveWeaponGroup;
    CWinControl* m_WeaponText[10];        // +0x504 (retail +0x508) "m_WeaponText%d" (Create)
    CNNTextControl* m_WeaponNumberText[10]; // +0x52c (retail +0x530) "m_WeaponNumberText%d"
    CNNTextControl* m_AmmoText[10];       // +0x554 (retail +0x558) "m_AmmoText%d"
    CWinControl* m_CloseButton;       // +0x57c (retail +0x580) "StatusCloseButton"
    unsigned char m_ThrustersOn;         // +0x580 (retail +0x584) ctor 0
    unsigned char m_HasThruster;         // +0x581 (retail +0x585) ctor 0
    unsigned char m_CruiseActive;         // +0x582 (retail +0x586) ctor 0
    float m_RefreshTimer;                // +0x584 (retail +0x588) ctor 1.0f (DAT_005d8484)
    std::vector<HUDStatusWeapon> m_Weapons; // +0x588 (retail +0x58c, a VC6 vector of 0x10 bytes)
    CWinControl* m_MinimizedFrame;    // +0x598 (retail +0x59c) "StatusMinimizedFrame"
    int m_ShowWeaponList;                  // +0x59c (retail +0x5a0) ctor 1 -- HideExpandedControls touches the weapon rows while set
    int m_LastShowWeaponList;                  // +0x5a0 (retail +0x5a4) ctor 1
    CWinControl* m_RepairButton;      // +0x5a4 (retail +0x5a8) "HudRepairButton"
    CWinControl* m_RepairCountText;   // +0x5a8 (retail +0x5ac) "m_RepairCountText"
    CWinControl* m_UseBatteryButton;  // +0x5ac (retail +0x5b0) "m_UseBatteryButton"
    CWinControl* m_BatteryCountText;  // +0x5b0 (retail +0x5b4) "m_BatteryCountText"
    unsigned char m_UsingTradeLane;         // +0x5b4 (retail +0x5b8) ctor 0
    // +0x5b5 (retail +0x5b9): the turret view is up. Flipped by the space state's command switch
    // (0x0054a655), not by OnEvent. Read by HUD_Steer::Render, ClientShipGameobj.cpp,
    // UpdateSpecialModeCaptions and OnEvent 0xb7..0xba.
    unsigned char m_TurretView;
    // +0x5b6 (retail +0x5ba): the rear view is up -- the key-down byte of the command record,
    // cleared by command 0x39 (the same switch).
    unsigned char m_RearView;
    CWinControl* m_SpecialModeText;       // +0x5b8 (retail +0x5bc) "m_SpecialModeText"
    CWinControl* m_SpecialModeTextCancel; // +0x5bc (retail +0x5c0) "m_SpecialModeTextCancel"
    CUIScroll* m_WeaponListScroll;    // +0x5c0 (retail +0x5c4) "m_WeaponListScroll"
    int m_WeaponTopRow;              // +0x5c4 (retail +0x5c8) ctor 0 -- first Weapons row shown (FUN_004de0a0)
    unsigned char m_PendingExpandedSync;         // +0x5c8 (retail +0x5cc) ctor 1
    unsigned char m_DockingOrTradeLaneCaption;         // +0x5c9 (retail +0x5cd) ctor 0
    HUDStatusCaption m_Caption;     // +0x5cc (retail +0x5d0) filled by HUDBuildObjectCaption (Update)
    CWinControl* m_LootButton;        // +0x5d4 (retail +0x5d8) "m_LootButton"
    std::vector<HUDStatusHPRow> m_HPRowCache; // +0x5d8 (retail +0x5dc, a VC6 vector)

private:
    CHUD_Status(CHUD_Status const&) = delete;
    CHUD_Status& operator=(CHUD_Status const&) = delete;
};
