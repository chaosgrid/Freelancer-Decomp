// HUD_DamageIndicator / [DamageIndicator]: four copies of interface\hud\HUD_damagebottom.3db,
// turned 180 / 0 / -90 / 90 degrees about Z, that flash on the side of the screen a hit came
// from and fade over 0.7 s.
//
// Retail: freelancer.exe, Client\Space\HUD_DamageIndicator.cpp.

#pragma once

// RTTI HUD_DamageIndicator : HUDItem @0, WinControl @0x38 (IDataViewOwner @0xb4). Size 0x414.
// vftables:
//   HUDItem face 0x005d8104 (11 slots) -- only slot 0 overridden (FUN_004d64a0, scalar deleting
//     dtor around FUN_004d64c0).
//   WinControl face 0x005d804c (45 slots) -- overrides 0 LAB_004d7530 (thunk, ECX -= 0x38),
//     9 LAB_004f3d70 Create (the same body sits in slot 9 of vftable 0x005d96cc), 11
//     FUN_004d6af0 Update, 12 FUN_004d6be0 UpdateInactive, 13 LAB_004d65f0 Draw; every other
//     slot is WinControl's 0x005e5e44 entry.
//
// Factory: the static HUDFACTORY<HUD_DamageIndicator> DAT_006749d4 ("DamageIndicator"; XC
// entry LAB_004d62a0, ctor FUN_004d7450, atexit LAB_004d62c0 -> FUN_004cf010), vftable
// 0x005d81d8 whose Create FUN_004d74c0 is operator new(0x414) + FUN_004d62d0.
//
// DAT_00674a10 is the one instance (set by the ctor, cleared by the dtor). Callers, through
// GetHUDDamageIndicator():
//   FUN_004d6d40 -- client object slot 104 FUN_00545e90 (client_gameobj.cpp)
//   FUN_004d6cd0 -- client object slot 105 FUN_00545ed0 (client_gameobj.cpp)
//   FUN_004d6f00 -- the explosion spawn FUN_005361e0 (client_explosion.cpp)

#include "Common/Graphics/client_mesh_load.h"
#include "Space/HUD/hud_element_list.h"
#include "Interface/wincontrol_base.h"

class INIReader;
class Vector;

// One arrow (0x2c bytes): the HUD mesh holder and its flash timer.
struct HUDDamageIndicatorPart
{
    // FUN_004d72a0 -- the holder, the mesh (FDUMP when no instance came of it), then the
    // instance's matrix: a rotation of Degrees about Z at (0, 0, -1).
    HUDDamageIndicatorPart(char const* path, float degrees);
    // FUN_004d7400 (also inlined in FUN_004d64c0).
    ~HUDDamageIndicatorPart();

    CClientMeshHolder holder;  // +0x00
    float flash;               // +0x28 -- 0..1; +0.7 (or +0.35) per hit, -dt per frame

private:
    HUDDamageIndicatorPart(HUDDamageIndicatorPart const&) = delete;
    HUDDamageIndicatorPart& operator=(HUDDamageIndicatorPart const&) = delete;
};

class CHUD_DamageIndicator : public CHUDItem, public CWinControl  // retail: HUD_DamageIndicator
{
public:
    // FUN_004d62d0 (thiscall, RET 4) -- the reader is not read.
    explicit CHUD_DamageIndicator(INIReader& reader);
    // FUN_004d64c0 (scalar deleting FUN_004d64a0; WinControl-face thunk LAB_004d7530)
    ~CHUD_DamageIndicator() override;

    // WinControl slot 9 LAB_004f3d70 (RET 8) -- SetOffset(0, 0, -1), SetPosition(Position),
    // Win3D::Create.
    bool Create(CWin3D* newParent, void* data) override;
    // WinControl slot 11 FUN_004d6af0 -- show while the cursor is drawn and there is a player,
    // fade the four timers by the frame time, Win3D's child walk.
    void Update() override;
    // WinControl slot 12 FUN_004d6be0 -- the show half, the fade, the inactive child walk.
    void UpdateInactive() override;
    // WinControl slot 13 LAB_004d65f0 -- draw each arrow whose timer is above zero.
    void Draw() override;

    // FUN_004d6d40 (thiscall, RET 4) -- a hit whose source is WorldPos: into the player ship's
    // frame, turned by pi/8 about Z, and +0.7 on the quadrant's arrow.
    void FlashFromPosition(Vector const* worldPos);
    // FUN_004d6cd0 (thiscall, RET 8) -- FlashTowards(Origin + Direction * -1000).
    void FlashAlongRay(Vector const* origin, Vector const* direction);
    // FUN_004d6f00 (thiscall, RET 8) -- FlashTowards(Point); the second argument is not read.
    void FlashTowardsPoint(Vector const* point, float unused);
    // FUN_004d6f10 (thiscall, RET 4) -- Point in the frame of the ship's physical centre pushed
    // back by its radius: a hit from straight ahead (|z| above |x| and |y|, z >= 0) adds 0.35 to
    // all four arrows first; then +0.7 on the quadrant's arrow as in FlashFromPosition.
    void FlashTowards(Vector const* point);

    HUDDamageIndicatorPart m_PartDeg180;     // +0x364 (WinControl +0x32c)
    HUDDamageIndicatorPart m_PartDeg0;       // +0x390 (+0x358)
    HUDDamageIndicatorPart m_PartDegMinus90; // +0x3bc (+0x384)
    HUDDamageIndicatorPart m_PartDeg90;      // +0x3e8 (+0x3b0)

private:
    CHUD_DamageIndicator(CHUD_DamageIndicator const&) = delete;
    CHUD_DamageIndicator& operator=(CHUD_DamageIndicator const&) = delete;
};

// DAT_00674a10 -- the live HUD_DamageIndicator, or null.
CHUD_DamageIndicator* GetHUDDamageIndicator();
