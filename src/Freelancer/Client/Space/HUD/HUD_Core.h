// Declarations of the gauge window (CHUD_Core) and the shield hit point helper it shares with
// other HUD elements.
//
// Retail: freelancer.exe, Client\Space\HUD_Core.cpp.

#pragma once

#include "Interface/EventHandler.h"
#include "HUD.h"
#include "HUDTarget.h"
#include "Interface/WinControl.h"


class CEqObj;
class INIReader;

class CNNTextControl;

// -------------------------------------------------------------------------------------------
// The shield hit points of a CEqObj, shared by CHUD_Core, CHUD_Maneuvers, the
// targetable-objects list and one more caller.
//
// *outMax = *outCur = 0. The object whose id is CreateID("Ku07_02") has no shield read at all.
// Otherwise, for every CEShield of the equipment manager:
//   cap = GetMaxHitPoints(); floor = GetOfflineThreshold() * cap truncated to an integer;
//   *outMax += max(cap - floor, 0)                 (a NaN difference is added as it is)
//   IsActive() and outAnyActive -> *outAnyActive = true
//   IsFunctioning() -> *outCur += max(GetHitPoints() - floor, 0)
// outAnyActive may be null (CHUD_Core passes null); the other two may not.
// -------------------------------------------------------------------------------------------
void HUDSampleShieldHitPoints(CEqObj* object, float* outMax, float* outCur, bool* outAnyActive);

// The one CHUDTarget (the target panel). Its constructor and destructor in HUDTarget.cpp set
// and clear it; CHUD_Core::OnEvent() and about ten other sites read it without a null test.
extern CHUDTarget* g_HUDTargetPanel;

// -------------------------------------------------------------------------------------------
// CHUD_Core / [Core]: the gauge window under the crosshair: the power / shield / hull chip bars
// and the speed and thrust read-outs. CHUDItem::Render() is not overridden: the window draws
// from the Win3D pass.
// -------------------------------------------------------------------------------------------

class CHUD_Core : public CHUDItem, public CWinControl, public CEventHandler  // retail: HUD_Core
{
public:
    // The reader is not read.
    explicit CHUD_Core(INIReader& reader);
    ~CHUD_Core() override;

    // Build the gauge window's controls.
    bool Create(CWin3D* newParent, void* data) override;
    void Draw() override;

    // USER_MINIMIZE_HUD toggles the status and target panels (see .cpp).
    bool OnEvent(unsigned msgID) override;

    // One row of up to 16 chips at design height designY, filled to ratio. `this` is not read.
    void DrawBars(float designY, unsigned long color, float ratio);

private:
    CWinControl* m_HealthBar;     // "HealthBar"
    CWinControl* m_ShieldBar;     // "ShieldBar"
    CWinControl* m_PowerBar;      // "PowerBar"
    CNNTextControl* m_VelocityText; // "VelocityText"
    CNNTextControl* m_ThrustText; // "ThrustText"
    int m_LastVelocity;          // ctor -999
    int m_LastThrust;            // ctor -1
    CWinControl* m_Background2;   // "Background2"

private:
    CHUD_Core(CHUD_Core const&) = delete;
    CHUD_Core& operator=(CHUD_Core const&) = delete;
};
