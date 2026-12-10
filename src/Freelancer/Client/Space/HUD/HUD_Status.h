// Declarations of the player-status panel (CHUD_Status) and the accessors of its one instance.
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

// The one CHUD_Status, set by its constructor and cleared by its destructor. Readers do not
// test it for null.
CHUD_Status* GetHUDStatus();

// The TurretView / RearView bytes of the one CHUD_Status (read by CHUD_Steer::Render and the
// camera code), read without a null test, as in the original.
bool HUDStatusIsTurretView();
bool HUDStatusIsRearView();

// The player-status panel ([Status] section): the weapon list, the repair and battery counts,
// the special-mode captions, the panel's expand / collapse animation and its command handler.

// The heap caption CHUD_Status::m_Caption (the HUDWideText that HUDBuildObjectCaption fills).
// The constructor zeroes both words; the destructor frees the text and zeroes them again.
struct HUDStatusCaption : HUDWideText
{
    HUDStatusCaption();
    ~HUDStatusCaption();

private:
    HUDStatusCaption(HUDStatusCaption const&) = delete;
    HUDStatusCaption& operator=(HUDStatusCaption const&) = delete;
};

// One row of the status panel's weapon list (RebuildWeaponList).
struct HUDStatusWeapon
{
    unsigned short SubID;   // the launcher's equipment id
    int AmmoCount;          // CELauncher::GetAmmoCount
    int IDsName;            // the launcher archetype's IDsName
    unsigned char Active;  // CEquip::IsActive
    std::string Hardpoint;  // the launcher's hardpoint name
    int SortKey;            // FindHardpointRow(Hardpoint): the ShipView hp-type table row
};

// One entry of FindHardpointRow's hardpoint -> hp-type-row cache.
struct HUDStatusHPRow
{
    std::string Hardpoint;
    int Row;
};

class CHUD_Status : public CHUDTargetBase, public CButtonScaler  // retail: HUD_Status
{
public:
    // The reader is not read.
    explicit CHUD_Status(INIReader& reader);
    ~CHUD_Status() override;

    // CHUDItem::SetTarget, then the view object and the weapon groups' ship.
    void SetTarget(IObjRW* newTarget) override;
    // Open (mover, then scaler) or close (scaler, then mover).
    void ToggleExpanded() override;
    // WIN_PROP_HIDE on the weapon rows and the scroll bar (while m_ShowWeaponList), then on
    // m_ViewPanel and m_CloseButton.
    void HideExpandedControls(bool hide) override;

    // A press of WIN3D_MOUSE_LEFT on a sub-target toggles that launcher; every event is
    // consumed.
    bool MouseEvent(Win3DMouseEvent const* event) override;
    // The close button, weapon-row clicks and the scroll bar; everything except the close
    // button goes on to CHUDTargetBase::SetProperty.
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    // The second and the last stage of ToggleExpanded's open / close.
    void OnMoveFinished() override;
    void OnScaleFinished() override;

    // Toggle launcher subID of the target, aim it when it is an active gun, then store the
    // current weapon group.
    void ToggleLauncher(unsigned short subID);

    // Build the panel's controls.
    bool Create(CWin3D* newParent, void* data) override;
    void Draw() override;

    // Rebuild m_Weapons, clamp m_WeaponTopRow and colour the visible
    // rows (the active launcher's colour, pulsed under the cursor). Called by Draw.
    void RefreshWeaponRows();

    // The session-flag and mouse-flight latches, the special-mode captions,
    // CHUDTargetBase::Update, then once a second the ship-state bytes, the repair / battery
    // counts, the loot button and the rows.
    void Update() override;

    // Show / hide and word the two special-mode captions for the
    // turret view, the rear view, mouse flight and the tradelane. Callers: Update, OnEvent.
    void UpdateSpecialModeCaptions();

    // The nanobot and shield-battery counts of the player's equipment list, capped at 999, into
    // m_RepairCountText / m_BatteryCountText. Callers: Update, OnEvent.
    void UpdateRepairBatteryCounts();

    // True when the player ship, out of cruise and of a tradelane and allowed user steering,
    // has loot within 1000 m that it has cargo room for. Called by Update.
    bool IsLootInReach();

    // RebuildWeaponList, clamp m_WeaponTopRow, fill and show up to 10
    // rows from it, size the scroll bar, hide the rest. Callers: Update, OnEvent.
    void ShowWeaponRows();

    // The status panel's commands: afterburner, auto-level / avoidance, the panel and list toggles, fire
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
    // Fire the player's seeker-munition guns of one kind in a single FireWeapons call at the
    // targetable-objects aim point: SEEKER_MISSILE (neither of the others), SEEKER_TORPEDO
    // (mounted on a torpedo hardpoint type), SEEKER_CRUISE_DISRUPTOR. Callers: OnEvent
    // USER_LAUNCH_MISSILES / USER_LAUNCH_TORPEDOS / USER_LAUNCH_CRUISE_DISRUPTORS.
    void FireSeekerGuns(int mode);

    // Fire weapon group `group` at the aim point: every active launcher (null id list) when
    // group is m_ActiveWeaponGroup, else the group's launchers. Callers: OnEvent
    // USER_FIRE_WEAPON_GROUP2..USER_FIRE_WEAPON_GROUP6.
    void FireWeaponGroup(int group);

    // Every loot within 1000 m, ordered by value (volume 0 first, then nanobots / batteries,
    // then by good price), handed to the ship's tractor. Caller: OnEvent USER_COLLECT_LOOT.
    void TractorInAllLoot();

    // Rebuild m_Weapons from the player ship's guns, mine droppers and countermeasure
    // droppers, ordered by SortKey, then by hardpoint name (case-insensitive). Callers: Create,
    // ShowWeaponRows, RefreshWeaponRows.
    void RebuildWeaponList();

    // The ShipView hp-type table row of the highest hp type the player ship's archetype allows
    // on hardpoint; cached per name in m_HPRowCache. 0 when nothing fits.
    int FindHardpointRow(char const* hardpoint);


private:
    unsigned char m_PendingWeaponGroupInit;
    // The weapon group OnEvent USER_WEAPON_GROUP1..USER_WEAPON_GROUP6 selected last. Firing
    // that group (FireWeaponGroup, OnEvent USER_FIRE_WEAPON_GROUP1) fires every active launcher
    // instead of the group's list.
    int m_ActiveWeaponGroup;
    CWinControl* m_WeaponText[10];        // "WeaponText%d" (Create)
    CNNTextControl* m_WeaponNumberText[10]; // "WeaponNumberText%d"
    CNNTextControl* m_AmmoText[10];       // "AmmoText%d"
    CWinControl* m_CloseButton;       // "StatusCloseButton"
    unsigned char m_ThrustersOn;
    unsigned char m_HasThruster;
    unsigned char m_CruiseActive;
    float m_RefreshTimer;
    std::vector<HUDStatusWeapon> m_Weapons;
    CWinControl* m_MinimizedFrame;    // "StatusMinimizedFrame"
    // HideExpandedControls touches the weapon rows while set.
    int m_ShowWeaponList;
    int m_LastShowWeaponList;
    CWinControl* m_RepairButton;      // "HudRepairButton"
    CWinControl* m_RepairCountText;   // "RepairCountText"
    CWinControl* m_UseBatteryButton;  // "UseBatteryButton"
    CWinControl* m_BatteryCountText;  // "BatteryCountText"
    unsigned char m_UsingTradeLane;
public:
    // The turret view is up. Flipped by the space state's command switch, not by OnEvent. Read
    // by CHUD_Steer::Render, ClientShipGameobj.cpp, UpdateSpecialModeCaptions and OnEvent
    // USER_REMAPPABLE_LEFT..USER_REMAPPABLE_DOWN.
    unsigned char TurretView;
    // The rear view is up -- the key-down byte of the USER_REARVIEW_CAMERA_MODE record,
    // cleared by USER_REARVIEW_CAMERA_MODE_OFF (the same switch).
    unsigned char RearView;
private:
    CWinControl* m_SpecialModeText;       // "SpecialModeText"
    CWinControl* m_SpecialModeTextCancel; // "SpecialModeTextCancel"
    CUIScroll* m_WeaponListScroll;    // "WeaponListScroll"
    int m_WeaponTopRow;              // first m_Weapons row shown
    unsigned char m_PendingExpandedSync;
    unsigned char m_DockingOrTradeLaneCaption;
    HUDStatusCaption m_Caption;     // filled by HUDBuildObjectCaption (Update)
    CWinControl* m_LootButton;        // "LootButton"
    std::vector<HUDStatusHPRow> m_HPRowCache;

    CHUD_Status(CHUD_Status const&) = delete;
    CHUD_Status& operator=(CHUD_Status const&) = delete;
};
