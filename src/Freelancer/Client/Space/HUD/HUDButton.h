// The HUD button: CWinButton, a CWinObject whose mesh spins while the cursor is over it, and
// CHUD_Button, the HUD element built on it.
//
// Retail: freelancer.exe, classes WinButton and HUD_Button.

#pragma once

// CWinButton is a CWinObject whose mesh spins about its Y axis while the cursor is over it and
// eases back to rest afterwards; its hit test is the mesh's projected screen rectangle.

#include "HUD.h"
#include "Interface/Controls/WinObject.h"
#include "X86Math/X86Math.h"

#include <stddef.h>

struct CWinButton : public CWinObject  // retail: WinButton
{
    CWinButton();

    // The cursor inside the mesh's projected screen rectangle, edges included. The ray is not
    // read.
    bool HitTest(Vector const* ray) override;
    // Position into Placement and the rest pose, then the live transform
    // rebuilt from the rest pose
    void SetPosition(Vector const* newPosition) override;
    // Orientation into Placement, then the live transform becomes the rest
    // pose
    void SetOrientation(Matrix const* newOrientation) override;
    void Update() override;
    void Draw() override;
    // m_Hover = HitTest(ray)
    void MouseOver(Vector const* ray) override;
    // m_Hover = 0
    void MouseLeave(Vector const* ray) override;

    // The transform into Placement, then the holder's instance matrix and update. The rest
    // pose is left alone.
    void SetTransform(Transform const& newTransform);

protected:
    Transform m_RestPose;
    unsigned char m_Hover;

private:
    float m_SpinAngle;
    float m_SpinSpeed;
    // The original has a float here that the constructor sets to 0.85f; nothing reads it.
    // The original has a float here that the constructor sets to 0.75f; nothing reads it.
    // The original has a byte here that the constructor zeroes; nothing reads it.
};

// The instance's projected screen rectangle as four floats (left, top, right, bottom):
// IEngine::GetInstanceExtent gives the bounding sphere centre and radius, GetInstancePosition
// moves the centre, and GetProjectedBoundingBox through the Win3D camera projects it. False
// without an instance or when the projection fails.
bool WinButtonProjectedRect(CClientMeshHolder* holder, float* outRect4);

struct CHUD_Button : public CWinButton, public CHUDItem  // retail: HUD_Button
{
    explicit CHUD_Button(INIReader& reader);
    ~CHUD_Button() override;

    void Update() override;
    void Draw() override;
    bool MouseEvent(Win3DMouseEvent const* event) override;

private:
    FixedString<32> m_Action;          // "action"
    int m_CommandID;               // the command the action maps to
};

// The factory of the [Button] section.
class CHUD_ButtonFactory : public CHUDItemFactory
{
public:
    explicit CHUD_ButtonFactory(char const* sectionName) : CHUDItemFactory(sectionName) {}
    CHUDItem* Create(INIReader& reader) override;
};
