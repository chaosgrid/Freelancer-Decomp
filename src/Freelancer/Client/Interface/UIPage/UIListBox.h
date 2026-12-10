// CUIListBox: the PAGE_*.txt list widget.
//
// Retail: freelancer.exe, class UIListBox.

#pragma once

#include "Interface/Controls/UIListBoxBase.h"

// A CUIListBoxBase that keeps the payload's unprojected extent, projects it on every transform
// and draws the layout frame while g_UIPageLayoutFrames is set (never in the shipped game).
class CUIListBox : public CUIListBoxBase
{
public:
    CUIListBox();
    ~CUIListBox() override;

    void SetTransform(Transform const* newXform) override;
    bool Create(CWin3D* newParent, void* payload) override;
    void Draw() override;

private:
    float m_LocalWidth;                       // unprojected width (Create's payload)
    float m_LocalHeight;                      // unprojected height (Create's payload)

private:
    CUIListBox(CUIListBox const&) = delete;
    CUIListBox& operator=(CUIListBox const&) = delete;
};
