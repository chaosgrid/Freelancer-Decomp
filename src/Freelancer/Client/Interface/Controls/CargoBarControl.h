// CargoBarControl: the hold bar of the NeuroNet inventory and dealer windows and the HUD cargo
// gauge. A quad strip filled to Used / Capacity with highlighted head and tail segments, a
// border and a "used/capacity" tooltip. RTTI .?AUCargoBarControl@@ : WinControl.
//
// Retail: freelancer.exe, class CargoBarControl.

#pragma once

// WINFACTORY<CargoBarControl> "CargoBarControl": ctor FUN_0055fcb0, Create FUN_0055fd20
// (operator new(0x350)). Also built directly by WinControl::CreateCargoBarControl.
//
// vftable 0x005e1924 (45 slots) -- WinControl's with the overrides declared below; slot 0 is
// FUN_0055e9f0 (scalar deleting dtor, WinControl's body only), slots 6 and 19 stay Win3D's /
// WinControl's.
//
// "color" (+0x340) and "color_highlight" (+0x344) are RGBA bytes; the ctor sets the highlight
// to 0xff,0xff,0,0xff. +0x34b is set and cleared by properties 0x2c / 0x2d.

#include "Interface/WinControl.h"

#include <stddef.h>
#include <stdint.h>

class CCargoBarControl : public CWinControl  // retail: CargoBarControl
{
public:
    // FUN_0055e930
    CCargoBarControl();

    // FUN_0055ee80 (RET 0x20) -- the argument list of FUN_005a1080 after the name.
    void Init(char const* meshPath, Vector const* newOffset, char const* hardpoint,
              Vector const* newHalfExtents, unsigned char newHorizontal, int newToolTip2IDs,
              unsigned newColor, unsigned newHighlightColor);

    // --- Win3D / WinControl overrides ---
    bool HitTest(Vector const* ray) override;
    void SetPosition(Vector const* newPosition) override;
    void SetOrientation(Matrix const* newOrientation) override;
    bool Create(CWin3D* newParent, void* data) override;
    void Update() override;
    void Draw() override;
    void MouseEnter(Vector const* ray) override;
    void MouseLeave(Vector const* ray) override;
    int GetHitPriority() override;
    void RefreshAttachment() override;
    void GetAttachOrientation(Matrix* outOrientation) override;
    void GetAttachPosition(Vector* outPosition) override;
    intptr_t SetProperty(int msg, uintptr_t a, uintptr_t b) override;

    void SetCapacity(float value) { m_Capacity = value; }
    void SetUsed(float value) { m_Used = value; }
    void SetHorizontal(unsigned char value) { m_Horizontal = value; }
    // The bar colour bytes, RGBA in order.
    void SetColor(unsigned char r, unsigned char g, unsigned char b, unsigned char a)
    {
        m_Color[0] = r;
        m_Color[1] = g;
        m_Color[2] = b;
        m_Color[3] = a;
    }

private:
    int m_ToolTip2IDs;                  // +0x32c -- "tooltip2", the "%s %d/%d" caption prefix
    float m_Capacity;
    float m_Used;
    float m_TailSegment;
    float m_HeadSegment;
    unsigned char m_Color[4];
    unsigned char m_HighlightColor[4];
    unsigned char m_Horizontal;
    unsigned char m_Hovered;
    unsigned char m_ToolTip;
    unsigned char m_Highlighted;        // +0x34b ctor 0; WIN_NOTIFY_HIGHLIGHT 1, UNHIGHLIGHT 0; not read by the class
    unsigned char m_Border;
    unsigned char m_Show;

private:
    CCargoBarControl(CCargoBarControl const&) = delete;
    CCargoBarControl& operator=(CCargoBarControl const&) = delete;
};

// The tooltip hover record (ToolTipHoverInfo.h) set-up retail inlines at each hover site: the
// per-site start values after construction and the caption copy. Construction and teardown
// (FUN_00444ee0) are the record's own ctor / dtor. NN_Inventory's SetProperty 0x4f uses these
// too.
struct ToolTipHoverInfo;
void ToolTipHoverInit(ToolTipHoverInfo* info);
void ToolTipHoverSetCaption(ToolTipHoverInfo* info, wchar_t const* text);
