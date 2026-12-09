// CHUD_DamageIndicator / [DamageIndicator]: four copies of interface\hud\HUD_damagebottom.3db,
// turned 180 / 0 / -90 / 90 degrees about Z, that flash on the side of the screen a hit came
// from and fade over 0.7 s.
//
// Retail: freelancer.exe, Client\Space\HUD_DamageIndicator.cpp.

#pragma once

// The one instance is set by the constructor and cleared by the destructor. Callers, through
// GetHUDDamageIndicator(): FlashFromPosition() and FlashAlongRay() from the client object
// (GameObj.cpp), FlashTowardsPoint() from the explosion spawn (Action_Explode.cpp).

#include "Common/Graphics/MeshHolder.h"
#include "HUD.h"
#include "Interface/WinControl.h"

class INIReader;
class Vector;

// One arrow: the HUD mesh holder and its flash timer.
struct HUDDamageIndicatorPart
{
    // The holder, the mesh (FDUMP when no instance came of it), then the instance's matrix: a
    // rotation of degrees about Z at (0, 0, -1).
    HUDDamageIndicatorPart(char const* path, float degrees);
    ~HUDDamageIndicatorPart();

    CClientMeshHolder Holder;
    float Flash;               // 0..1; +0.7 (or +0.35) per hit, -dt per frame

private:
    HUDDamageIndicatorPart(HUDDamageIndicatorPart const&) = delete;
    HUDDamageIndicatorPart& operator=(HUDDamageIndicatorPart const&) = delete;
};

class CHUD_DamageIndicator : public CHUDItem, public CWinControl  // retail: HUD_DamageIndicator
{
public:
    // The reader is not read.
    explicit CHUD_DamageIndicator(INIReader& reader);
    ~CHUD_DamageIndicator() override;

    // SetOffset(0, 0, -1), SetPosition(), CWin3D::Create().
    bool Create(CWin3D* newParent, void* data) override;
    // Show while the cursor is drawn and there is a player, fade the four timers by the frame
    // time, CWin3D's child walk.
    void Update() override;
    // The show half, the fade, the inactive child walk.
    void UpdateInactive() override;
    // Draw each arrow whose timer is above zero.
    void Draw() override;

    // A hit whose source is worldPos: into the player ship's
    // frame, turned by pi/8 about Z, and +0.7 on the quadrant's arrow.
    void FlashFromPosition(Vector const* worldPos);
    // FlashTowards(origin + direction * -1000).
    void FlashAlongRay(Vector const* origin, Vector const* direction);
    // FlashTowards(point); the second argument is not read.
    void FlashTowardsPoint(Vector const* point, float unused);
    // point in the frame of the ship's physical centre pushed
    // back by its radius: a hit from straight ahead (|z| above |x| and |y|, z >= 0) adds 0.35 to
    // all four arrows first; then +0.7 on the quadrant's arrow as in FlashFromPosition().
    void FlashTowards(Vector const* point);

private:
    HUDDamageIndicatorPart m_PartDeg180;
    HUDDamageIndicatorPart m_PartDeg0;
    HUDDamageIndicatorPart m_PartDegMinus90;
    HUDDamageIndicatorPart m_PartDeg90;

private:
    CHUD_DamageIndicator(CHUD_DamageIndicator const&) = delete;
    CHUD_DamageIndicator& operator=(CHUD_DamageIndicator const&) = delete;
};

// The live CHUD_DamageIndicator, or null.
CHUD_DamageIndicator* GetHUDDamageIndicator();
