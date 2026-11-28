// Declarations of the gauge window (HUD_Core) and the shield hit point helper it shares with other
// HUD elements.
//
// Retail: freelancer.exe, Client\Space\HUD_Core.cpp.

#pragma once

#include "Interface/event_handler.h"
#include "Space/HUD/hud_element_list.h"
#include "Space/HUD/hud_target.h"
#include "Interface/wincontrol_base.h"


class CEqObj;
class INI_Reader;

class NnTextControl;

// -------------------------------------------------------------------------------------------
// FUN_004d4b50 (cdecl) -- the shield hit points of a CEqObj, shared by HUD_Core, HUD_Maneuvers,
// the targetable-objects list and 0x004758c7.
//
// *OutMax = *OutCur = 0. An object whose id is DAT_00674950 (CreateID("Ku07_02"), static
// initializer LAB_004d4b30) has no shield read at all. Otherwise, for every CEShield of the
// equipment manager (traverser mask 0x100):
//   Cap = GetMaxHitPoints(); Floor = float(ftol(OfflineThreshold * Cap));
//   *OutMax += max(Cap - Floor, 0)                 (a NaN difference is added as it is)
//   IsActive() and OutAnyActive -> *OutAnyActive = 1
//   IsFunctioning() -> *OutCur += max(GetHitPoints() - Floor, 0)
// OutAnyActive may be null (HUD_Core passes 0); the other two may not.
// -------------------------------------------------------------------------------------------
void HudSampleShieldHitPoints(CEqObj* Object, float* OutMax, float* OutCur, bool* OutAnyActive);

// DAT_00674b04 -- the one HUD_Target (the target panel). Its ctor FUN_004e08b0 / dtor in
// hud_target.cpp set and clear it; HUD_Core::OnEvent and about ten other sites read it
// without a null test.
extern HudTarget* G_HudTargetPanel;

// -------------------------------------------------------------------------------------------
// HUD_Core / [Core] -- Client\Space\HUD_Core.cpp. The gauge window under the crosshair: the
// power / shield / hull chip bars and the speed and thrust read-outs.
//
// RTTI HUD_Core : HUDItem @0, WinControl @0x38 (IDataViewOwner @0xb4), Event::Handler @0x364.
// Size 0x388. vftables: HUDItem face 0x005d7d0c (11 slots, override 0 FUN_004d4f00), WinControl
// face 0x005d7c54 (45 slots, overrides 0 LAB_004d5b60 thunk, 9 FUN_004d4fa0 Create, 13
// LAB_004d56d0 Draw), IDataViewOwner 0x005d7c44 (inherited), Handler 0x005d7c3c (LAB_004d5370).
// The HUDItem Render slot is not overridden: the window draws from the Win3D pass.
//
// Factory: the static HUDFACTORY<HUD_Core> DAT_00674954 ("Core"; XC LAB_004d4b00, ctor
// FUN_004d5a80, atexit LAB_004d4b20 -> FUN_004cf010), Create FUN_004d5af0.
// -------------------------------------------------------------------------------------------

class HUD_Core : public HUDItem, public WinControl, public EventHandler
{
public:
    // FUN_004d4db0 (thiscall, RET 4) -- the reader is not read.
    explicit HUD_Core(INI_Reader& Reader);
    // FUN_004d4f20 (scalar deleting FUN_004d4f00; WinControl-face thunk LAB_004d5b60)
    ~HUD_Core() override;

    // WinControl slot 9 FUN_004d4fa0 (RET 8) -- build the gauge window's controls.
    bool Create(Win3D* NewParent, void* Data) override;
    // WinControl slot 13 LAB_004d56d0
    void Draw() override;

    // Event::Handler slot 0 LAB_004d5370 (RET 4) -- command 0x6d toggles the status and target
    // panels (see .cpp).
    bool OnEvent(unsigned MsgId) override;

    // FUN_004d5410 (thiscall, RET 0xc; `this` is not read) -- one row of up to 16 chips at
    // design height DesignY, filled to Ratio.
    void DrawBars(float DesignY, unsigned long Color, float Ratio);

    WinControl* HealthBar;     // +0x368 (WinControl +0x330) "HealthBar"
    WinControl* ShieldBar;     // +0x36c (+0x334) "ShieldBar"
    WinControl* PowerBar;      // +0x370 (+0x338) "PowerBar"
    NnTextControl* VelocityText; // +0x374 (+0x33c) "VelocityText"
    NnTextControl* ThrustText; // +0x378 (+0x340) "ThrustText"
    int LastVelocity;          // +0x37c (+0x344) ctor -999
    int LastThrust;            // +0x380 (+0x348) ctor -1
    WinControl* Background2;   // +0x384 (+0x34c) "Background2"

private:
    HUD_Core(HUD_Core const&) = delete;
    HUD_Core& operator=(HUD_Core const&) = delete;
};
