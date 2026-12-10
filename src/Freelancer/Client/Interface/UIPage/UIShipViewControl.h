// CUIShipViewControl: the PAGE_*.page ship preview widget, a CShipViewControl whose size comes
// from the page line and whose view box follows the widget's transform.
//
// Retail: freelancer.exe, Client\Interface\UIWin.cpp.

#pragma once

#include "Interface/Controls/ShipViewControl.h"

class CUIShipViewControl : public CShipViewControl
{
public:
    // m_HalfExtent is written by Create.
    CUIShipViewControl();
    ~CUIShipViewControl() override;

    void SetTransform(Transform const* newXform) override;
    bool Create(CWin3D* newParent, void* payload) override;

private:
    Vector m_HalfExtent;

private:
    CUIShipViewControl(CUIShipViewControl const&) = delete;
    CUIShipViewControl& operator=(CUIShipViewControl const&) = delete;
};
