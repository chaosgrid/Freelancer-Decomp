// CHUD_CruiseProgress / [CruiseProgress]: the cruise-engine charge caption under the crosshair
// ("<IDS_CRUISE_ENGINE_CHARGING_WEAPONS_OFF> - NN%" while the engine charges,
// "<IDS_CRUISE_DISRUPTED> - N" with the seconds left while the charge timer is still negative).
// CHUDItem::Render() is not overridden: the window draws from the Win3D pass.
//
// Retail: freelancer.exe, class HUD_CruiseProgress.

#pragma once

#include "HUD.h"
#include "Interface/WinControl.h"

class INIReader;
class CNNTextControl;

class CHUD_CruiseProgress : public CHUDItem, public CWinControl  // retail: HUD_CruiseProgress
{
public:
    // The reader is not read.
    explicit CHUD_CruiseProgress(INIReader& reader);
    ~CHUD_CruiseProgress() override;

    // The "CruiseProgressText" label and the two ids captions.
    bool Create(CWin3D* newParent, void* data) override;
    // Shown (and active) while the cursor is drawn and there is a player ship, hidden
    // otherwise; then CWin3D's child walk.
    void Update() override;
    // The show half of Update(), then CWin3D's inactive child walk.
    void UpdateInactive() override;
    // Word and draw the label from the player engine's cruise charge.
    void Draw() override;

private:
    CNNTextControl* m_CruiseProgressText; // "CruiseProgressText"
    wchar_t m_ChargingCaption[0x30];   // IDS_CRUISE_ENGINE_CHARGING_WEAPONS_OFF, while charging
    wchar_t m_CountdownCaption[0x30];  // IDS_CRUISE_DISRUPTED, before the charge
    // Set while the "charging" caption is up; the first frame that sets it invalidates the
    // label's cached draw (SetCachedDraw()'s second argument).
    unsigned char m_Charging;

private:
    CHUD_CruiseProgress(CHUD_CruiseProgress const&) = delete;
    CHUD_CruiseProgress& operator=(CHUD_CruiseProgress const&) = delete;
};
