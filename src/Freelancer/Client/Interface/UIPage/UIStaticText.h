// CUIStaticText: the PAGE_*.txt caption widget, a CTextWin.
//
// Retail: freelancer.exe, class UIStaticText.

#pragma once

#include "Interface/Controls/TextWin.h"

#include <stddef.h>

// The original has a StaticText class between this and TextWin that adds nothing; nothing else
// derives from it, so CUIStaticText derives from CTextWin directly. Draw frames the layout while
// g_UIPageLayoutFrames is set (never in the shipped game).
class CUIStaticText : public CTextWin
{
public:
    CUIStaticText();
    ~CUIStaticText() override;

    void SetTransform(Transform const* newXform) override;
    // payload is a UIPayloadText*. Always returns true.
    bool Create(CWin3D* newParent, void* payload) override;
    void Draw() override;

private:
    float m_LocalWidth;             // the payload's Right
    float m_LocalHeight;              // the payload's Bottom
};
