// UIShipViewControl: the PAGE_*.page ship preview widget, a ShipViewControl whose size comes
// from the page line and whose view box follows the widget's transform.
//
// Retail: freelancer.exe, Client\Interface\UIWin.cpp.

#pragma once

// WINFACTORY<UIShipViewControl> DAT_0067da3c; Create FUN_0059ccf0 (operator new(0x57c)).
// vftable 0x005e59a4 (+0x7c face 0x005e5998) replaces ShipViewControl's slots 0 (FUN_0059bfd0),
// 8 and 9. Past ShipViewControl (0x570 bytes) only the view box's half extent at +0x570.

#include "Interface/Controls/ShipViewControl.h"

class CUIShipViewControl : public CShipViewControl
{
public:
    // Inlined into FUN_0059ccf0; +0x570..+0x578 are written by Create.
    CUIShipViewControl();
    // FUN_0059bff0.
    ~CUIShipViewControl() override;

    // slot 8 (+0x20) -- LAB_0059c100 (RET 4).
    void SetTransform(Transform const* newXform) override;
    // slot 9 (+0x24) -- FUN_0059c010 (RET 8).
    bool Create(CWin3D* newParent, void* payload) override;

private:
    Vector m_HalfExtent; // +0x570

private:
    CUIShipViewControl(CUIShipViewControl const&) = delete;
    CUIShipViewControl& operator=(CUIShipViewControl const&) = delete;
};
