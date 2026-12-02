// The HUD button: WinButton, a WinObject whose mesh spins while the cursor is over it, and
// HUD_Button, the HUD element built on it.
//
// Retail: freelancer.exe, WinButton (RTTI .?AUWinButton@@ : WinObject, vftable 0x005d7024, 0xf4
// bytes) and HUD_Button (RTTI .?AUHUD_Button@@ : WinButton, HUDItem @ +0xf4; vftables 0x005d6fac
// and 0x005d6f78, 0x154 bytes).

#pragma once

// WinButton is a WinObject whose mesh spins about its Y axis while the cursor is over it and
// eases back to rest afterwards; its hit test is the mesh's projected screen rectangle. It has
// no constructor or destructor of its own in the PE: HUD_Button's factory FUN_004c8d40 inlines
// the constructor, and slot 0 is WinObject's FUN_004c9210.
//
// WinButton layout (after WinObject's 0xac):
//   +0xac  Transform rest pose (FUN_004b5150: identity rotation, zero translation). Slot 7
//          snapshots the live orientation + position into it, slot 5 rebuilds the live
//          transform from it; +0xd0 is its translation
//   +0xdc  m_Hover -- slot 14 stores the hit test, slot 16 clears it
//   +0xe0  spin angle in degrees
//   +0xe4  spin speed, 180.0f degrees per second
//   +0xe8  0.85f, +0xec 0.75f -- written by the ctor, read nowhere in the PE
//   +0xf0  byte, cleared by the ctor, read nowhere in the PE
//
// WinButton overrides of WinObject's vftable:
//   4 FUN_0059f2e0 HitTest, 5 LAB_004c9320 SetPosition, 7 LAB_004c92e0 SetOrientation,
//   11 FUN_0059f360 Update, 13 FUN_0059f510 Draw, 14 FUN_004c9380 MouseOver,
//   16 LAB_004c93a0 MouseLeave.
// HUD_Button overrides on top: 0 FUN_004c9490 (dtor FUN_004c94b0), 11 LAB_004c93d0 Update,
// 13 LAB_004c93b0 Draw, 19 LAB_004c9430 MouseEvent. Its HUDItem face overrides only slot 0
// (LAB_004c9680, the this-0xf4 thunk).

#include "Space/HUD/hud_element_list.h"
#include "Interface/win_object.h"
#include "x86math.h"

#include <stddef.h>

struct CWinButton : public CWinObject  // retail: WinButton
{
    // Inlined into FUN_004c8d40.
    CWinButton();

    // slot 4 FUN_0059f2e0 -- the cursor (DAT_00616840 / DAT_00616844) inside the mesh's
    // projected screen rectangle, edges included. The ray is not read.
    bool HitTest(Vector const* ray) override;
    // slot 5 LAB_004c9320 -- position into +0x60 and the rest pose, then the live transform
    // rebuilt from the rest pose
    void SetPosition(Vector const* newPosition) override;
    // slot 7 LAB_004c92e0 -- orientation into +0x3c, then the live transform becomes the rest
    // pose
    void SetOrientation(Matrix const* newOrientation) override;
    // slot 11 FUN_0059f360
    void Update() override;
    // slot 13 FUN_0059f510
    void Draw() override;
    // slot 14 FUN_004c9380 -- m_Hover = slot 4 (Ray)
    void MouseOver(Vector const* ray) override;
    // slot 16 LAB_004c93a0 -- m_Hover = 0
    void MouseLeave(Vector const* ray) override;

    // FUN_004c92b0 -- the twelve dwords into +0x3c, then the holder's
    // instance matrix (FUN_00421050) and FUN_00421070. The rest pose is left alone.
    void SetTransform(Transform const& newTransform);

    Transform m_RestPose;         // +0xac
    unsigned char m_Hover;        // +0xdc
    unsigned char m_PadDD[3];
    float m_SpinAngle;             // +0xe0
    float m_SpinSpeed;             // +0xe4
    float m_FieldE8;               // +0xe8  ctor 0.85f, never read
    float m_FieldEC;               // +0xec  ctor 0.75f, never read
    unsigned char m_ByteF0;        // +0xf0  ctor 0, never read
    unsigned char m_PadF1[3];
};

static_assert(sizeof(CWinButton) == 0xf4, "retail CWinButton is 0xf4 bytes");
static_assert(offsetof(CWinButton, m_RestPose) == 0xac, "CWinButton +0xac rest pose");
static_assert(offsetof(CWinButton, m_Hover) == 0xdc, "CWinButton +0xdc hover");
static_assert(offsetof(CWinButton, m_SpinSpeed) == 0xe4, "CWinButton +0xe4 spin speed");

// FUN_0059f200 -- the instance's projected screen rectangle as four floats
// (left, top, right, bottom): IEngine::GetInstanceExtent (+0x88) gives the bounding sphere
// centre and radius, GetInstancePosition (+0x90) moves the centre, and
// get_projected_bounding_box through the Win3D camera (DAT_0067dbf8) projects it. False without
// an instance or when the projection fails.
bool WinButtonProjectedRect(CClientMeshHolder* holder, float* outRect4);

struct CHUD_Button : public CWinButton, public CHUDItem  // retail: HUD_Button
{
    // FUN_004c8d40 after operator new(0x154) and WinObject's ctor
    explicit CHUD_Button(INIReader& reader);
    // FUN_004c94b0
    ~CHUD_Button() override;

    // slot 11 LAB_004c93d0
    void Update() override;
    // slot 13 LAB_004c93b0
    void Draw() override;
    // slot 19 LAB_004c9430
    bool MouseEvent(Win3DMouseEvent const* event) override;

    FixedString<32> m_Action;          // +0x12c "action"
    int m_CommandID;               // +0x150 the command the action maps to
};

static_assert(offsetof(CHUD_Button, m_Action) == 0x12c, "CHUD_Button +0x12c action");
static_assert(offsetof(CHUD_Button, m_CommandID) == 0x150, "CHUD_Button +0x150 command");
static_assert(sizeof(CHUD_Button) == 0x154, "retail CHUD_Button is 0x154 bytes");

// FUN_004c8ca0 / FUN_004c8d40 -- UHUD_Button::HUDFACTORY, the static object DAT_006733b0 built
// by the XC entry LAB_004c8320 ("Button") and torn down by LAB_004c8340.
class CHUD_ButtonFactory : public CHUDItemFactory
{
public:
    explicit CHUD_ButtonFactory(char const* sectionName) : CHUDItemFactory(sectionName) {}
    // FUN_004c8d40
    CHUDItem* Create(INIReader& reader) override;
};
